/* SPDX-License-Identifier: MIT
 * 3GPP TS 27.007. AT+CCHO/CGLA/CCHC: the module opens the channel. Where it can't, AT+CSIM hands every command to the card
 * as it is and the channel is opened and chosen here (ETSI TS 102 221).
 * Seen on the MU5252's modules (V3E): CCHO wants quotes and answers "1", without its name in front; CGLA and CSIM refuse
 * quotes ("command syntax error"); an unknown application is "SIM wrong"; an answer without data to a command with Le 00
 * comes back filled up to 256 bytes with what was there before. */
#define _GNU_SOURCE
#include "uicc4.h"
#include "dev.h"
#include "qmi.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define PIECE 0x70              /* of a long answer, for a module that can't pass on 256 bytes at once */
#define ASK (2 * 262 + 40)
#define BYTES 2050              /* a module may collect a long answer itself */
#define ANSWER 4400             /* that in hex, and what the module reports in between */

static int g_ccho[3];           /* 1: the channel is the module's (AT+CCHO) */
static int g_quoted[3];         /* 1: CGLA and CSIM want quotes, as the standard has them */
static char g_said[80];

const char *uicc4_said(void) { return g_said; }
static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }

static int at(int l, const char *cmd, char *out, size_t cap, int secs)          /* 1 OK, else why */
{
    int r = dev_modem_at(l, cmd, out, cap, secs), code;
    const char *e, *p;
    if (r == 1) return 1;
    if (r < 0) { snprintf(g_said, sizeof g_said, "无响应"); return QMI_E_TIMEOUT; }
    e = strstr(out, "+CME ERROR");
    if (!e) e = strstr(out, "ERROR");
    snprintf(g_said, sizeof g_said, "%.*s", e ? (int)strcspn(e, "\r\n") : 0, e ? e : "");
    p = e ? strchr(e, ':') : NULL;
    code = p ? atoi(p + 1) : -1;
    return code == 10 || strcasestr(g_said, "not inserted") ? UICC4_NONE : UICC4_REFUSED;
}

/* +CSIM: 6,"019000" -> its bytes; the number is not trusted. -1 when there is no answer with a status in it */
static int bytes(const char *o, const char *tag, uint8_t *b, size_t cap)
{
    const char *p = strstr(o, tag);
    int n = 0;
    if (!p || !(p = strchr(p, ','))) return -1;
    p += 1 + strspn(p + 1, " \"");
    for (; isxdigit((unsigned char)p[0]) && isxdigit((unsigned char)p[1]); p += 2) {
        char h[3] = { p[0], p[1], 0 };
        if ((size_t)n == cap) return -1;
        b[n++] = (uint8_t)strtoul(h, NULL, 16);
    }
    return n < 2 || isxdigit((unsigned char)*p) ? -1 : n;
}

/* One command to the card, on the module's channel ch or, ch 0, as it is. The length of the answer with its status, or why not */
static int card(int l, int ch, const uint8_t *tx, size_t n, uint8_t *rx, size_t cap)
{
    char c[ASK + 24], o[ANSWER];
    int r = 0;
    if (n > 262) return -EINVAL;
    for (int turn = 0; turn < 2; turn++) {
        const char *q = g_quoted[l] ? "\"" : "";
        int k = ch ? snprintf(c, sizeof c, "AT+CGLA=%d,%zu,%s", ch, n * 2, q) : snprintf(c, sizeof c, "AT+CSIM=%zu,%s", n * 2, q);
        for (size_t i = 0; i < n; i++) k += snprintf(c + k, sizeof c - (size_t)k, "%02X", tx[i]);
        snprintf(c + k, sizeof c - (size_t)k, "%s", q);
        r = at(l, c, o, sizeof o, 40);
        if (r != UICC4_REFUSED || (!strcasestr(g_said, "syntax") && (g_quoted[l] || strcmp(g_said, "ERROR")))) break;
        g_quoted[l] = !g_quoted[l];             /* it never reached the card: the other way of writing it */
    }
    explicit_bzero(c, sizeof c);
    if (r == 1 && (r = bytes(o, ch ? "+CGLA:" : "+CSIM:", rx, cap)) < 0) { snprintf(g_said, sizeof g_said, "回答不完整"); r = QMI_E_BAD; }
    explicit_bzero(o, sizeof o);
    return r;
}

static uint8_t cla(int ch, uint8_t base) { return (uint8_t)(ch < 4 ? base | ch : base | 0x40 | (ch - 4)); }    /* base 0x00 or 0x80 */

static void shut(int l, int ch)
{
    uint8_t c[5] = { 0, 0x70, 0x80, (uint8_t)ch, 0 }, r[8];
    (void)card(l, 0, c, 5, r, sizeof r);
}

static int own_channel(int l, const uint8_t *aid, size_t n)
{
    static const uint8_t manage[5] = { 0, 0x70, 0, 0, 1 };
    uint8_t c[40], r[262];
    int k = card(l, 0, manage, 5, r, sizeof r), ch;
    unsigned sw;

    if (k < 0) return k;
    sw = (unsigned)(r[k - 2] << 8 | r[k - 1]);
    if (sw == 0x6A81) return UIM_FULL;
    if (sw != 0x9000 || k != 3 || !r[0] || r[0] > 19) { snprintf(g_said, sizeof g_said, "SIM 卡代码 %04X", sw); return UICC4_REFUSED; }
    ch = r[0];
    c[0] = cla(ch, 0); c[1] = 0xA4; c[2] = 4; c[3] = 0; c[4] = (uint8_t)n;
    memcpy(c + 5, aid, n);
    k = card(l, 0, c, 5 + n, r, sizeof r);
    if (k < 0) { shut(l, ch); return k; }
    if (r[k - 2] == 0x90 || r[k - 2] == 0x91 || r[k - 2] == 0x61) return ch;
    shut(l, ch);
    return UIM_NO_APP;
}

int uicc4_open(int l, const uint8_t *aid, size_t n)
{
    char c[80], o[ANSWER];
    const char *p;
    int k, r, own, unknown;

    if (n > 16) return -EINVAL;
    g_ccho[l] = 0;
    k = snprintf(c, sizeof c, "AT+CCHO=\"");
    for (size_t i = 0; i < n; i++) k += snprintf(c + k, sizeof c - (size_t)k, "%02X", aid[i]);
    snprintf(c + k, sizeof c - (size_t)k, "\"");
    if ((r = at(l, c, o, sizeof o, 20)) == 1) {
        p = strstr(o, "+CCHO:");
        if (p) p += 6;
        else { p = strrchr(o, '"'); p = p ? p + 1 : o; }        /* the number alone, maybe after an echo */
        r = atoi(p + strcspn(p, "0123456789"));
        if (r > 0 && r <= 19) { g_ccho[l] = 1; return r; }
        snprintf(g_said, sizeof g_said, "回答不完整");
        r = QMI_E_BAD;
    }
    if (r == UICC4_NONE || r == QMI_E_TIMEOUT) return r;
    unknown = strstr(g_said, ": 22") || strcasestr(g_said, "not found") || strcasestr(g_said, "SIM wrong");
    own = own_channel(l, aid, n);               /* the card itself says why */
    return own == UICC4_REFUSED && unknown ? UIM_NO_APP : own;
}

void uicc4_close(int l, int ch)
{
    char c[40], o[ANSWER];
    if (!g_ccho[l]) { shut(l, ch); return; }
    snprintf(c, sizeof c, "AT+CCHC=%d", ch);
    (void)at(l, c, o, sizeof o, 10);
}

int uicc4_apdu(int l, int ch, int small, const uint8_t *tx, size_t n, uint8_t **rx, uint32_t *rn)
{
    uint8_t c[262], r[BYTES], *all = NULL;
    size_t have = 0;
    int k, want = -1;

    if (n < 4 || n > sizeof c) return -EINVAL;
    memcpy(c, tx, n);
    if (!g_ccho[l]) c[0] = cla(ch, c[0] & 0x80);
    if (small && n == 5 && c[1] == 0xC0) want = c[4] ? c[4] : 256;
    for (;;) {
        uint8_t *q;
        if (want > PIECE) c[4] = PIECE; else if (want > 0) c[4] = (uint8_t)want;
        k = card(l, g_ccho[l] ? ch : 0, c, n, r, sizeof r);
        if (k < 0) { free(all); return k; }
        if (!(q = realloc(all, have + (size_t)k))) { free(all); return -ENOMEM; }
        all = q;
        memcpy(all + have, r, (size_t)k);
        have += (size_t)k;
        if (want < 0) break;
        want -= k - 2;
        if (want <= 0 || k <= 2 || r[k - 2] != 0x61) break;
        have -= 2;                      /* more to come: the status goes to the end */
    }
    *rx = all;
    *rn = (uint32_t)have;
    return 0;
}

int uicc4_power(int l)
{
    char o[ANSWER], c[20];
    const char *p;
    int was = 1;

    if (at(l, "AT+CFUN?", o, sizeof o, 10) == 1 && (p = strstr(o, "+CFUN:")) && atoi(p + 6) == 4) was = 4;      /* switched off by the user: stays so */
    if (at(l, "AT+CFUN=0", o, sizeof o, 20) != 1) return -1;
#ifdef LINK_TEST
    if (!getenv("LINK_QUICK"))
#endif
    nap(3000);
    snprintf(c, sizeof c, "AT+CFUN=%d", was);
    for (int i = 0; i < 6; i++) {               /* never left off */
        if (at(l, c, o, sizeof o, 20) == 1) return 0;
        nap(2000);
    }
    return -1;
}

int uicc4_imsi(int l, char *out, size_t cap)
{
    char o[ANSWER];
    out[0] = 0;
    if (at(l, "AT+CIMI", o, sizeof o, 8) != 1) return -1;
    for (const char *p = o; *p; ) {             /* a line of its own; there may be reports around it */
        size_t d;
        p += strspn(p, "\r\n +CIMI:\"");
        d = strspn(p, "0123456789");
        if (d >= 14 && d <= 15 && d < cap && !isalnum((unsigned char)p[d])) { memcpy(out, p, d); out[d] = 0; return 0; }
        p += strcspn(p, "\r\n");
    }
    return -1;
}
