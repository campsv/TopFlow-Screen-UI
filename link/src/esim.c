/* SPDX-License-Identifier: MIT
 * Uses libeuicc of lpac (LGPL-2.1-only) for the card's commands and the operator's protocol. */
#define _GNU_SOURCE
#include "esim.h"
#include "jsint.h"
#include "life.h"
#include "net.h"
#include "qmi.h"
#include "dev.h"
#include "sms.h"
#include "uicc4.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <euicc/es10a.h>
#include <euicc/es10b.h>
#include <euicc/es10c.h>
#include <euicc/es10c_ex.h>
#include <euicc/es8p.h>
#include <euicc/base64.h>
#include <euicc/derutil.h>
#include <euicc/es9p.h>
#include <euicc/euicc.h>
#include <euicc/euicc.private.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SLOT 1                  /* card 1: the tray; a soldered card is never touched, see tray() */
#define LINES 3                 /* card 1 in the 5G modem, cards 2 and 3 in the 4G modules */
static const char *const LINE[LINES] = { "5G", "4G1", "4G2" };         /* in the API, as in dev.c */
static const char *const NAME[LINES] = { "卡 1", "卡 2", "卡 3" };
#define PROFILES 32
#define DATAD 9460
#define IDLE_S 180              /* the card gets its channel back after this */
#define NOTES 32                /* notifications shown; the card may hold more */
#define SENT 12                 /* of those that went out, the last ones of each card are kept to be sent once more */
#define GONE 16                 /* names of eSIMs that were deleted */

typedef struct { char iccid[24], name[68], provider[68], nick[68]; int enabled, cls; } prof_t;
enum { C_UNKNOWN, C_EUICC, C_ORDINARY, C_NONE, C_BUILTIN, C_ERROR, C_FULL };
static const char *const CARD[] = { "unknown", "euicc", "ordinary", "none", "builtin", "error", "full" };
typedef struct { unsigned long seq; int op; char iccid[24], host[128], why[120]; } note_t;     /* op: as on the card, 0x80 installed .. 0x10 deleted */
typedef struct {
    int card, n, gen, receipts, trusted, reboot;
    long free_bytes;
    time_t at;
    char eid[40], fw[20], sgp[20], msg[160];
    prof_t p[PROFILES];
    note_t q[NOTES];            /* what the card still has to tell the operators, receipts in all */
} view_t;

enum { J_IDLE, J_SCAN, J_POWER, J_ENABLE, J_DELETE, J_RENAME, J_DOWNLOAD, J_NOTIFY, J_FORGET };     /* J_POWER: re-power the card, then read it */
static const char *const KIND[] = { "", "scan", "scan", "enable", "delete", "rename", "download", "notify", "forget" };
#define READS(k) ((k) == J_SCAN || (k) == J_POWER)
enum { S_NONE, S_RUNNING, S_CONFIRM, S_DONE, S_FAILED, S_CANCELLED };
static const char *const STATE[] = { "", "running", "confirm", "done", "failed", "cancelled" };
typedef struct {
    int id, line, kind, state, pct, cancel, answer, need;
    int fixed;                  /* past the point where it can be cancelled */
    int sent;                   /* J_NOTIFY: once more, from what was kept */
    unsigned long seq;          /* J_NOTIFY, J_FORGET: this one; 0 all of them */
    char iccid[24], name[68], provider[68], step[80], err[200];
    char code[300], confirm[48];
    time_t t0, t1;
} job_t;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static view_t VS[LINES];
static int g_l;                 /* the card at hand. Only the worker changes it, under mu */
#define V (VS[g_l])
static job_t J;
static int g_ids, g_stop;

/* What is kept about notifications, in esim_notes.json. All under mu */
typedef struct { int id, line, op; long long at; char iccid[24], host[128], name[68], *body; } sent_t;
static struct { int waits[LINES], ids, n, gone; sent_t s[SENT * LINES]; struct { char iccid[24], name[68]; } g[GONE]; } N;
static char g_notes[200];
static long g_next[LINES];      /* up(): when what is left is tried again; 0 nothing waits */
static int g_try[LINES];

/* ------------------------------------------------ small things */

static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
static long up(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static int quick(void)          /* the tests don't wait as long */
{
#ifdef LINK_TEST
    return getenv("LINK_QUICK") ? atoi(getenv("LINK_QUICK")) : 0;
#else
    return 0;
#endif
}

static void step(int pct, const char *s)
{
    pthread_mutex_lock(&mu);
    snprintf(J.step, sizeof J.step, "%s", s);
    J.pct = pct;
    pthread_mutex_unlock(&mu);
}

static int cancelled(void)
{
    int c;
    pthread_mutex_lock(&mu);
    c = J.cancel;
    pthread_mutex_unlock(&mu);
    return c;
}

/* text from a card or a server: valid UTF-8 of one line, cut between characters */
static void clean(char *o, size_t cap, const char *s)
{
    size_t n = 0;
    for (s = s ? s : ""; *s; ) {
        const unsigned char *u = (const unsigned char *)s;
        int l = *u < 0x80 ? 1 : (*u & 0xE0) == 0xC0 ? 2 : (*u & 0xF0) == 0xE0 ? 3 : (*u & 0xF8) == 0xF0 ? 4 : 0, ok = l > 0;
        for (int i = 1; i < l; i++) if ((u[i] & 0xC0) != 0x80) ok = 0;
        if (!ok || (l == 1 && (*u < 32 || *u == 127))) { s++; continue; }
        if (n + (size_t)l >= cap) break;
        memcpy(o + n, s, (size_t)l);
        n += (size_t)l;
        s += l;
    }
    while (n && o[n - 1] == ' ') n--;
    o[n] = 0;
}

static int same_card(const char *a, const char *b)      /* ICCIDs; the modem may leave out the check digit or pad */
{
    size_t n, m;
    a += strcspn(a, "0123456789");              /* a 4G module writes a + in front */
    b += strcspn(b, "0123456789");
    n = strspn(a, "0123456789");
    m = strspn(b, "0123456789");
    if (m < n) n = m;
    return n >= 18 && !strncmp(a, b, n < 19 ? n : 19);
}

/* ------------------------------------------------ the rest of the device */

/* A 4G module's own word for the number of its card, "" when it does not say. The vendor's service takes it from there, later */
static void module_card(int l, char *iccid, size_t cap)
{
    cJSON *o = module_ask(l, "cmd=sim_iccid", 5000), *v = cJSON_GetObjectItem(o, "sim_iccid");
    iccid[0] = 0;
    if (cJSON_IsString(v)) snprintf(iccid, cap, "%s", v->valuestring);
    cJSON_Delete(o);
}
static int tray4(int l, char *iccid, size_t cap)
{
    static char b[8192];
    char k[24];
    cJSON *j, *r, *v;
    int src = -1, m = l == 1 ? 2 : 1;           /* the vendor counts its modules the other way round: v3t_2 is card 2 */

    if (cap) iccid[0] = 0;
    if (local_http(DATAD, "POST", "/ubus/call", NULL, "{\"service\":\"zwrt_zte_mdm.api\",\"method\":\"get_v3t_sim_info\",\"args\":{}}", b, sizeof b, 8000) != 200) return -1;
    j = cJSON_Parse(b);
    explicit_bzero(b, sizeof b);
    r = cJSON_GetObjectItem(j, "result");
    snprintf(k, sizeof k, "v3t_%d_st_slot", m);
    v = cJSON_GetObjectItem(r, k);
    if (cJSON_IsString(v) && (!strcmp(v->valuestring, "0") || !strcmp(v->valuestring, "1"))) src = v->valuestring[0] - '0';
    else if (cJSON_IsNumber(v) && (v->valueint == 0 || v->valueint == 1)) src = v->valueint;
    snprintf(k, sizeof k, "v3t_%d_sim_iccid", m);
    v = cJSON_GetObjectItem(r, k);
    if (cap) {
        module_card(l, iccid, cap);
        if (!iccid[0] && cJSON_IsString(v)) snprintf(iccid, cap, "%s", v->valuestring);
    }
    cJSON_Delete(j);
    return src;
}

/* Which card the modem at hand uses: 0 the tray, 1 the built-in one, -1 unknown. Its number in iccid. */
static int tray(char *iccid, size_t cap)
{
    static char b[32768];
    cJSON *j, *r, *v;
    int src = -1;

    if (g_l) return tray4(g_l, iccid, cap);
    if (cap) iccid[0] = 0;
    if (local_http(DATAD, "POST", "/ubus/call", NULL, "{\"service\":\"zwrt_zte_mdm.api\",\"method\":\"get_sim_info\",\"args\":{}}", b, sizeof b, 8000) != 200) return -1;
    j = cJSON_Parse(b);
    memset(b, 0, sizeof b);
    r = cJSON_GetObjectItem(j, "result");
    v = cJSON_GetObjectItem(r, "st_slot");
    if (cJSON_IsString(v) && (!strcmp(v->valuestring, "0") || !strcmp(v->valuestring, "1"))) src = v->valuestring[0] - '0';
    else if (cJSON_IsNumber(v) && (v->valueint == 0 || v->valueint == 1)) src = v->valueint;
    else {
        int s = -1;
        v = cJSON_GetObjectItem(r, "current_sim_slot");
        if (cJSON_IsString(v)) s = atoi(v->valuestring);
        else if (cJSON_IsNumber(v)) s = v->valueint;
        if (s == 1 || s == 2) src = s - 1;
    }
    v = cJSON_GetObjectItem(r, "sim_iccid");
    if (cap && cJSON_IsString(v)) snprintf(iccid, cap, "%s", v->valuestring);
    cJSON_Delete(j);
    return src;
}

static void awake(int on)
{
    int fd = open(on ? "/sys/power/wake_lock" : "/sys/power/wake_unlock", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    (void)!write(fd, "topflow-esim", 12);
    close(fd);
}

/* ------------------------------------------------ the card */

static const struct { uint8_t len, aid[16]; } AIDS[] = {       /* where cards keep the profile manager */
    { 16, { 0xA0,0x00,0x00,0x05,0x59,0x10,0x10,0xFF,0xFF,0xFF,0xFF,0x89,0x00,0x00,0x01,0x00 } },      /* the standard one */
    { 16, { 0xA0,0x65,0x73,0x74,0x6B,0x6D,0x65,0xFF,0xFF,0x49,0x53,0x44,0x2D,0x52,0x20,0x30 } },      /* eSTK.me, its first chip */
    { 16, { 0xA0,0x65,0x73,0x74,0x6B,0x6D,0x65,0xFF,0xFF,0xFF,0xFF,0x49,0x53,0x44,0x2D,0x52 } },      /* eSTK.me, older ones */
    { 16, { 0xA0,0x00,0x00,0x05,0x59,0x10,0x10,0x00,0x00,0x00,0x00,0x89,0x00,0x00,0x03,0x00 } },      /* eSIM.me */
    { 16, { 0xA0,0x00,0x00,0x05,0x59,0x10,0x10,0xFF,0xFF,0xFF,0xFF,0x89,0x00,0x05,0x05,0x00 } },      /* 5ber */
};

static qmi_t Q;
static int g_last;              /* what the last attempt on the card said */
static unsigned g_sw;           /* the card's own last answer */
static int g_steps = 1;

/* The channel to the profile manager. Cards have few of them, so it stays open between two steps
 * and is given back when nobody used it for a while, see worker(). */
static struct { int ch, line; const uint8_t *aid; } H;

static void let_go(void)
{
    if (H.ch <= 0) return;
    if (H.line) uicc4_close(H.line, H.ch);
    else { (void)uim_close_channel(&Q, SLOT, H.ch); qmi_close(&Q); }
    H.ch = 0;
}

static int answers(int ch)      /* is the profile manager still there? Asks for the EID */
{
    static const uint8_t ask[] = { 0x80, 0xE2, 0x91, 0x00, 0x06, 0xBF, 0x3E, 0x03, 0x5C, 0x01, 0x5A };
    uint8_t *rx = NULL;
    uint32_t n = 0;
    int ok = H.line ? !uicc4_apdu(H.line, ch, 0, ask, sizeof ask, &rx, &n) && n >= 2 && (rx[n - 2] == 0x61 || (rx[0] == 0xBF && rx[n - 2] == 0x90))
                    : !uim_apdu(&Q, SLOT, ch, 0, ask, sizeof ask, &rx, &n) && n > 10 && rx[0] == 0xBF && rx[1] == 0x3E && rx[n - 2] == 0x90;
    free(rx);
    return ok;
}

static int ap_connect(struct euicc_ctx *c)
{
    (void)c;
    if (H.ch > 0 && H.line != g_l) let_go();    /* the channel of another card */
    if (H.ch > 0) return 0;
    if (g_l) { g_last = 0; return 0; }
    g_last = qmi_open(&Q, QMI_UIM);
    return g_last ? -1 : 0;
}
static void ap_disconnect(struct euicc_ctx *c) { (void)c; if (H.ch <= 0 && !g_l) qmi_close(&Q); }
static int ap_open(struct euicc_ctx *c, const uint8_t *aid, uint8_t n)
{
    int ch;
    (void)c;
    if (H.ch > 0) {
        if (H.aid == aid && answers(H.ch)) { g_last = 0; return H.ch; }
        let_go();               /* the card was reloaded or changed, or the modem restarted */
        if (!g_l && (g_last = qmi_open(&Q, QMI_UIM))) return -1;
    }
    ch = g_l ? uicc4_open(g_l, aid, n) : uim_open_channel(&Q, SLOT, aid, n);
    g_last = ch > 0 ? 0 : ch;
    if (ch > 0) { H.ch = ch; H.aid = aid; H.line = g_l; }
    return ch > 0 ? ch : -1;
}
static void ap_close(struct euicc_ctx *c, uint8_t ch) { (void)c; (void)ch; }
static int ap_tx(struct euicc_ctx *c, uint8_t **rx, uint32_t *rn, const uint8_t *tx, uint32_t n)
{
    /* Switching makes the modem reload the card, which can swallow an answer fetched in pieces: that one comes whole. */
    int whole = n > 6 && tx[1] == 0xE2 && tx[5] == 0xBF && tx[6] == 0x31;
    g_last = g_l ? uicc4_apdu(g_l, c->apdu._internal.logic_channel, g_steps != 1, tx, n, rx, rn)
                 : uim_apdu(&Q, SLOT, c->apdu._internal.logic_channel, whole ? 0 : g_steps, tx, n, rx, rn);
    if (g_last) return -1;
    if (*rn < 2) { g_last = QMI_E_BAD; return -1; }
    g_sw = (unsigned)((*rx)[*rn - 2] << 8 | (*rx)[*rn - 1]);
    return 0;
}
static const struct euicc_apdu_interface APDU = { .connect = ap_connect, .disconnect = ap_disconnect, .logic_channel_open = ap_open, .logic_channel_close = ap_close, .transmit = ap_tx };

static int g_http_s = 45;
static int ht_tx(struct euicc_ctx *c, const char *url, uint32_t *code, uint8_t **rx, uint32_t *rn, const uint8_t *tx, uint32_t n, const char **h)
{
    (void)c;
    return https_post(url, h, tx, n, code, rx, rn, g_http_s);
}
static const struct euicc_http_interface HTTP = { .transmit = ht_tx };

static int card_open(struct euicc_ctx *c)
{
    static int first;           /* the one that worked last */

    g_sw = 0;
    for (int i = 0; i < (int)(sizeof AIDS / sizeof AIDS[0]); i++) {
        int k = i ? (i <= first ? i - 1 : i) : first;
        memset(c, 0, sizeof *c);
        c->aid = AIDS[k].aid;
        c->aid_len = AIDS[k].len;
        c->apdu.interface = &APDU;
        c->http.interface = &HTTP;
        if (!euicc_init(c)) { first = k; return 0; }
        if (g_last != UIM_NO_APP) return -1;
    }
    return -1;
}
static void card_close(struct euicc_ctx *c) { euicc_http_cleanup(c); euicc_fini(c); }

static void version(char *o, size_t cap, const char *s) { clean(o, cap, s); }

/* The list without the pictures that operators put in: with them it can be too long for the modem. */
static int list_profiles(struct euicc_ctx *c, view_t *n)
{
    static const uint8_t ask[] = { 0xBF, 0x2D, 0x0A, 0x5C, 0x08, 0x5A, 0x4F, 0x9F, 0x70, 0x90, 0x91, 0x92, 0x95 };
    struct euicc_derutil_node all, ok, p, f;
    uint8_t *b = NULL;
    unsigned l = 0;

    n->n = 0;
    if (es10x_command(c, &b, &l, ask, sizeof ask) < 0 || !b
        || euicc_derutil_unpack_find_tag(&all, 0xBF2D, b, l) < 0 || euicc_derutil_unpack_find_tag(&ok, 0xA0, all.value, all.length) < 0) { free(b); return -1; }
    p.self.ptr = ok.value;
    p.self.length = 0;
    while (n->n < PROFILES && !euicc_derutil_unpack_next(&p, &p, ok.value, ok.length)) {
        prof_t *o = &n->p[n->n];
        if (p.tag != 0xE3) continue;
        memset(o, 0, sizeof *o);
        o->cls = ES10C_PROFILE_CLASS_OPERATIONAL;
        f.self.ptr = p.value;
        f.self.length = 0;
        while (!euicc_derutil_unpack_next(&f, &f, p.value, p.length)) {
            char t[200];
            size_t k = f.length < sizeof t - 1 ? f.length : sizeof t - 1;
            if (k) memcpy(t, f.value, k);
            t[k] = 0;
            switch (f.tag) {
            case 0x5A:
                if (f.length <= 10) for (k = 0; k < f.length; k++) {
                    unsigned d[2] = { f.value[k] & 15u, f.value[k] >> 4 };
                    for (int i = 0; i < 2; i++) if (d[i] != 15) { size_t e = strlen(o->iccid); o->iccid[e] = "0123456789ABCDEF"[d[i]]; o->iccid[e + 1] = 0; }
                }
                break;
            case 0x9F70: o->enabled = f.length && f.value[f.length - 1] == 1; break;
            case 0x90: clean(o->nick, sizeof o->nick, t); break;
            case 0x91: clean(o->provider, sizeof o->provider, t); break;
            case 0x92: clean(o->name, sizeof o->name, t); break;
            case 0x95: if (f.length) o->cls = f.value[f.length - 1]; break;
            }
        }
        if (o->iccid[0]) n->n++;
    }
    free(b);
    return 0;
}

static int notes_read(struct euicc_ctx *c, view_t *n)
{
    struct es10b_notification_metadata_list *l = NULL;

    n->receipts = 0;
    if (es10b_list_notification(c, &l)) return -1;
    for (struct es10b_notification_metadata_list *p = l; p; p = p->next) {
        if (n->receipts < NOTES) {
            note_t *o = &n->q[n->receipts];
            memset(o, 0, sizeof *o);
            o->seq = p->seqNumber;
            o->op = (int)p->profileManagementOperation & 0xF0;
            snprintf(o->iccid, sizeof o->iccid, "%s", p->iccid ? p->iccid : "");
            clean(o->host, sizeof o->host, p->notificationAddress);
        }
        n->receipts++;
    }
    es10b_notification_metadata_list_free_all(l);
    return 0;
}

static void keep_why(view_t *n)         /* mu held: what went wrong the last time is not on the card */
{
    int a = n->receipts < NOTES ? n->receipts : NOTES, b = V.receipts < NOTES ? V.receipts : NOTES;
    for (int i = 0; i < a; i++) for (int k = 0; k < b; k++) if (n->q[i].seq == V.q[k].seq && !n->q[i].why[0]) memcpy(n->q[i].why, V.q[k].why, sizeof V.q[k].why);
}

/* Reads everything shown. 0 ok (also: no eUICC there), -1 not readable */
static int card_read(view_t *n)
{
    struct euicc_ctx c;
    struct es10c_ex_euiccinfo2 info;
    char *eid = NULL, modem[40];
    int src = tray(modem, sizeof modem), on = -1, bad;

    memset(n, 0, sizeof *n);
    n->at = time(NULL);
    if (src == 1) { let_go(); n->card = C_BUILTIN; snprintf(n->msg, sizeof n->msg, "请先将%s 切换为实体卡", NAME[g_l]); return 0; }
    if (card_open(&c)) {
        if (g_last == UIM_NO_APP) { n->card = C_ORDINARY; snprintf(n->msg, sizeof n->msg, "普通 SIM 卡，不支持 eSIM"); return 0; }
        n->card = g_last == UIM_FULL ? C_FULL : g_last <= -3000 || g_last == UICC4_NONE ? C_NONE : C_ERROR;
        if (g_last == UICC4_NONE) snprintf(n->msg, sizeof n->msg, "%s 未插卡，或模块未识别到 SIM 卡", NAME[g_l]);
        else if (g_last == UICC4_REFUSED) snprintf(n->msg, sizeof n->msg, "%s 的模块拒绝读取 SIM 卡（%s）", NAME[g_l], uicc4_said());
        else if (g_l && g_last == QMI_E_TIMEOUT) snprintf(n->msg, sizeof n->msg, "%s 的模块无响应，请稍后再试", NAME[g_l]);
        else if (g_last == QMI_E_NONE) snprintf(n->msg, sizeof n->msg, "无法连接基带 SIM 卡服务，可能不支持");
        else if (g_last == QMI_E_TIMEOUT) snprintf(n->msg, sizeof n->msg, "基带无响应，请稍后再试");
        else if (g_last == UIM_FULL) { snprintf(n->msg, sizeof n->msg, "SIM 卡通道已占满，需重新上电。%s 将断开约 30 秒", NAME[g_l]); return 0; }
        else if (g_last <= -3000) snprintf(n->msg, sizeof n->msg, "无法读取 SIM 卡，请检查卡 1 是否插好（基带代码 %d）", -3000 - g_last);
        else snprintf(n->msg, sizeof n->msg, "读卡错误（代码 %d）", g_last);
        return -1;
    }
    bad = es10c_get_eid(&c, &eid) || !eid;
    if (!bad && (bad = list_profiles(&c, n))) {                 /* once more, with long answers collected the other way */
        g_steps = g_steps == 1 ? -1 : 1;
        bad = list_profiles(&c, n);
    }
    if (bad) {
        int q = g_last <= -3000 ? -3000 - g_last : g_last;
        free(eid);
        card_close(&c);
        let_go();
        n->card = C_ERROR;
        n->n = 0;
        if (q) snprintf(n->msg, sizeof n->msg, "SIM 卡响应异常，请重试（基带代码 %d）", q);
        else snprintf(n->msg, sizeof n->msg, "SIM 卡响应异常，请重试（SIM 卡代码 %04X）", g_sw);
        return -1;
    }
    n->card = C_EUICC;
    snprintf(n->eid, sizeof n->eid, "%s", eid);
    free(eid);
    n->free_bytes = -1;
    if (!es10c_ex_get_euiccinfo2(&c, &info)) {
        n->free_bytes = info.extCardResource.freeNonVolatileMemory;
        version(n->fw, sizeof n->fw, info.euiccFirmwareVer);
        version(n->sgp, sizeof n->sgp, info.svn);
        es10c_ex_euiccinfo2_free(&info);
    }
    for (int i = 0; i < n->n; i++) {
        if (n->p[i].enabled) on = i;
    }
    (void)notes_read(&c, n);
    card_close(&c);
    /* The card that answered must be the one the modem uses. Until that was seen once nothing is changed on it. */
    n->trusted = src == 0 && (on >= 0 ? same_card(n->p[on].iccid, modem) || (g_l && !modem[0]) : !modem[0]);    /* a 4G module may not tell; its card is the only one it can reach */
    return 0;
}

static int scan(void)
{
    static view_t n;
    int e = card_read(&n), was, job;

    /* while the modem reloads the card, its profile manager can't be found: that is no ordinary card */
    pthread_mutex_lock(&mu);
    was = V.card == C_EUICC;
    job = J.kind;
    pthread_mutex_unlock(&mu);
    for (int k = 0; was && n.card == C_ORDINARY && k < 6; k++) { nap(quick() ? 30 : 3000); e = card_read(&n); }
    if (n.card == C_FULL && !READS(job)) e = -1;
    if (n.card == C_ORDINARY && !READS(job)) { e = -1; snprintf(n.msg, sizeof n.msg, "SIM 卡正在重新加载，稍后读取"); }
    pthread_mutex_lock(&mu);
    if (n.card == C_EUICC && V.card == C_EUICC && !strcmp(n.eid, V.eid)) {
        n.reboot = V.reboot && !n.trusted;      /* until the modem has followed the last switch */
        n.trusted |= V.trusted;
        keep_why(&n);
    }
    if (e && V.card == C_EUICC && !READS(J.kind)) e = -1;        /* keep the last good list */
    else { n.gen = V.gen + 1; V = n; }
    if (e) snprintf(J.err, sizeof J.err, "%s", n.msg);
    pthread_mutex_unlock(&mu);
    return e;
}

static int host_ok(const char *h);
static int fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int fail(const char *fmt, ...)
{
    va_list a;
    pthread_mutex_lock(&mu);
    va_start(a, fmt);
    vsnprintf(J.err, sizeof J.err, fmt, a);
    va_end(a);
    pthread_mutex_unlock(&mu);
    return -1;
}

/* Before anything is changed: still the tray, still the card that was shown.
 * sure: also the one the modem uses. Notifications go without: they are left after a switch the modem did not follow. */
static int card_open_as(struct euicc_ctx *c, int sure)
{
    char *eid = NULL, want[40];
    int ok, trusted, src = tray(NULL, 0);

    if (src == 1) return fail("请先将%s 切换为实体卡", NAME[g_l]);
    if (src < 0) return fail("未执行：无法读取%s 当前使用的 SIM 卡", NAME[g_l]);
    pthread_mutex_lock(&mu);
    snprintf(want, sizeof want, "%s", V.eid);
    trusted = V.trusted;
    pthread_mutex_unlock(&mu);
    if (sure && !trusted) return fail("未执行：读取的 SIM 卡与基带使用的不一致。请重新启动设备后重试");
    for (int k = 0; card_open(c); k++) {
        if (g_last == UIM_FULL) {
            pthread_mutex_lock(&mu);
            memset(&V.p, 0, sizeof V.p);
            V.n = 0;
            V.gen++;
            V.card = C_FULL;
            snprintf(V.msg, sizeof V.msg, "SIM 卡通道已占满，需重新上电。%s 将断开约 30 秒", NAME[g_l]);
            pthread_mutex_unlock(&mu);
            return fail("SIM 卡通道已占满，请先重新上电");
        }
        if (k >= 4) return fail(g_last == UIM_NO_APP ? "无法打开 SIM 卡的 eSIM 管理功能，请稍后再试" : "无法读取 SIM 卡，请稍后再试");
        nap(quick() ? 100 : 2500);      /* the modem may be reloading the card */
    }
    ok = !es10c_get_eid(c, &eid) && eid && !strcmp(eid, want);
    free(eid);
    if (!ok) { card_close(c); return fail("SIM 卡已更换，请重新读取后重试"); }
    return 0;
}

static int card_open_same(struct euicc_ctx *c) { return card_open_as(c, 1); }

/* ------------------------------------------------ notifications */

static void notes_save(void)            /* mu held. Signed by the card, with its number and the eSIM's: only root reads the file */
{
    cJSON *o = cJSON_CreateObject(), *a;
    char tmp[220], *b;
    int fd;

    if (!g_notes[0]) { cJSON_Delete(o); return; }
    cJSON_AddNumberToObject(o, "waits", N.waits[0]);           /* older versions know card 1 only */
    cJSON_AddNumberToObject(o, "waits2", N.waits[1]);
    cJSON_AddNumberToObject(o, "waits3", N.waits[2]);
    cJSON_AddNumberToObject(o, "ids", N.ids);
    a = cJSON_AddArrayToObject(o, "gone");
    for (int i = 0; i < N.gone; i++) {
        cJSON *q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "iccid", N.g[i].iccid);
        cJSON_AddStringToObject(q, "name", N.g[i].name);
        cJSON_AddItemToArray(a, q);
    }
    a = cJSON_AddArrayToObject(o, "sent");
    for (int i = 0; i < N.n; i++) {
        cJSON *q = cJSON_CreateObject();
        cJSON_AddNumberToObject(q, "id", N.s[i].id);
        cJSON_AddNumberToObject(q, "line", N.s[i].line);
        cJSON_AddNumberToObject(q, "op", N.s[i].op);
        cJSON_AddNumberToObject(q, "at", (double)N.s[i].at);
        cJSON_AddStringToObject(q, "iccid", N.s[i].iccid);
        cJSON_AddStringToObject(q, "host", N.s[i].host);
        cJSON_AddStringToObject(q, "name", N.s[i].name);
        cJSON_AddStringToObject(q, "body", N.s[i].body);
        cJSON_AddItemToArray(a, q);
    }
    b = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    snprintf(tmp, sizeof tmp, "%s.new", g_notes);
    unlink(tmp);
    fd = b ? open(tmp, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600) : -1;
    if (fd >= 0) {
        size_t n = strlen(b);
        int ok = write(fd, b, n) == (ssize_t)n && !fsync(fd);
        close(fd);
        if (!ok || rename(tmp, g_notes)) unlink(tmp);
    }
    free(b);
}

static void notes_load(const char *home)
{
    static char b[786432];
    cJSON *o, *q;
    size_t n = 0;
    FILE *f;

    snprintf(g_notes, sizeof g_notes, "%s/esim_notes.json", home);
    if ((f = fopen(g_notes, "re"))) { n = fread(b, 1, sizeof b - 1, f); fclose(f); }
    b[n] = 0;
    o = cJSON_Parse(b);
    N.waits[0] = js_int(cJSON_GetObjectItem(o, "waits"));
    N.waits[1] = js_int(cJSON_GetObjectItem(o, "waits2"));
    N.waits[2] = js_int(cJSON_GetObjectItem(o, "waits3"));
    N.ids = js_int(cJSON_GetObjectItem(o, "ids"));
#define TXT(d, k) snprintf(d, sizeof d, "%s", cJSON_IsString(cJSON_GetObjectItem(q, k)) ? cJSON_GetObjectItem(q, k)->valuestring : "")
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "gone")) {
        if (N.gone == GONE) break;
        TXT(N.g[N.gone].iccid, "iccid");
        TXT(N.g[N.gone].name, "name");
        N.gone++;
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "sent")) {
        const cJSON *w = cJSON_GetObjectItem(q, "body"), *at = cJSON_GetObjectItem(q, "at");
        sent_t *s = &N.s[N.n];
        if (N.n == SENT * LINES) break;
        if (!cJSON_IsString(w) || !(s->body = strdup(w->valuestring))) continue;
        s->id = js_int(cJSON_GetObjectItem(q, "id"));
        s->line = js_int(cJSON_GetObjectItem(q, "line"));
        if (s->line < 0 || s->line >= LINES) s->line = 0;
        s->op = js_int(cJSON_GetObjectItem(q, "op"));
        s->at = cJSON_IsNumber(at) ? (long long)at->valuedouble : 0;
        TXT(s->iccid, "iccid");
        TXT(s->host, "host");
        TXT(s->name, "name");
        N.n++;
    }
#undef TXT
    cJSON_Delete(o);
    for (int l = 0; l < LINES; l++) if (N.waits[l]) g_next[l] = up() + (quick() ? 1 : 60 + 15 * l);        /* the network needs a while after the start */
}

static const char *name_of(int l, const char *iccid)   /* mu held; "" when never seen */
{
    if (!iccid[0]) return "";
    for (int i = 0; i < VS[l].n; i++) if (!strcmp(VS[l].p[i].iccid, iccid)) return VS[l].p[i].nick[0] ? VS[l].p[i].nick : VS[l].p[i].name[0] ? VS[l].p[i].name : VS[l].p[i].provider;
    if (!strcmp(J.iccid, iccid) && J.name[0]) return J.name;
    for (int i = 0; i < N.gone; i++) if (!strcmp(N.g[i].iccid, iccid)) return N.g[i].name;
    for (int i = 0; i < N.n; i++) if (!strcmp(N.s[i].iccid, iccid)) return N.s[i].name;
    return "";
}

static void went(const char *iccid, const char *name)  /* a deleted eSIM: its name is wanted for its notifications */
{
    pthread_mutex_lock(&mu);
    memmove(&N.g[1], &N.g[0], sizeof N.g[0] * (GONE - 1));
    snprintf(N.g[0].iccid, sizeof N.g[0].iccid, "%s", iccid);
    snprintf(N.g[0].name, sizeof N.g[0].name, "%s", name);
    if (N.gone < GONE) N.gone++;
    notes_save();
    pthread_mutex_unlock(&mu);
}

/* One notification to its server. 0 taken; else why */
static int post_note(const char *host, const char *body, char *why, size_t cap)
{
    struct euicc_ctx h;
    int r;

    if (!host || !host_ok(host) || !body) { snprintf(why, cap, "通知地址无效"); return -1; }
    memset(&h, 0, sizeof h);
    h.http.interface = &HTTP;
    h.http.server_address = host;
    r = es9p_handle_notification(&h, body);
    if (r && net_error()[0]) snprintf(why, cap, "%s", net_error());
    else if (r) snprintf(why, cap, "运营商服务器拒收（%s）", h.http.status.subjectIdentifier);
    h.http.server_address = NULL;
    euicc_http_cleanup(&h);
    return r;
}

static int wanted(void)
{
    int w;
    pthread_mutex_lock(&mu);
    w = J.state == S_RUNNING || g_stop;
    pthread_mutex_unlock(&mu);
    return w;
}

/* Tells the operators' servers what was installed, removed or switched: all of it, or the one with this number.
 * Whatever fails stays on the card. Returns how many were not sent, -1 when the card doesn't answer.
 * bg: nobody waits for it, so it gives way to whoever wants something */
static int notify(struct euicc_ctx *c, unsigned long one, int limit_s, int bg)
{
    struct es10b_notification_metadata_list *l = NULL;
    long until = up() + limit_s;
    char bad[160] = "", bad_why[120] = "";
    int left = 0, all = 0, k = 0;

    if (es10b_list_notification(c, &l)) return -1;
    for (struct es10b_notification_metadata_list *p = l; p; p = p->next) all++;
    g_http_s = 20;
    for (struct es10b_notification_metadata_list *p = l; p; p = p->next) {
        struct es10b_pending_notification n;
        char why[120] = "";

        k++;
        if (one && p->seqNumber != one) continue;
        if (up() >= until || (bg ? wanted() : cancelled())) { left++; continue; }
        if (!bg && !one && all > 1) {
            char t[80];
            snprintf(t, sizeof t, "正在通知运营商，第 %d 条，共 %d 条", k, all);
            pthread_mutex_lock(&mu);
            snprintf(J.step, sizeof J.step, "%s", t);
            if (J.kind == J_NOTIFY) J.pct = 20 + 70 * (k - 1) / all;
            pthread_mutex_unlock(&mu);
        }
        memset(&n, 0, sizeof n);
        if (p->notificationAddress && !strcmp(bad, p->notificationAddress)) snprintf(why, sizeof why, "%s", bad_why);     /* this one doesn't answer now */
        else if (es10b_retrieve_notifications_list(c, &n, p->seqNumber)) { memset(&n, 0, sizeof n); snprintf(why, sizeof why, "SIM 卡无响应"); }
        else if (post_note(n.notificationAddress, n.b64_PendingNotification, why, sizeof why)) {
            snprintf(bad, sizeof bad, "%s", p->notificationAddress ? p->notificationAddress : "");
            snprintf(bad_why, sizeof bad_why, "%s", why);
        }
        if (!why[0]) {
            sent_t *s;
            if (es10b_remove_notification_from_list(c, p->seqNumber)) (void)es10b_remove_notification_from_list(c, p->seqNumber);
            pthread_mutex_lock(&mu);
            {
                int same = 0, last = -1;
                for (int i = 0; i < N.n; i++) if (N.s[i].line == g_l) { same++; last = i; }
                if (same >= SENT) {
                    free(N.s[last].body);
                    N.n--;
                    memmove(&N.s[last], &N.s[last + 1], sizeof N.s[0] * (size_t)(N.n - last));
                }
            }
            memmove(&N.s[1], &N.s[0], sizeof N.s[0] * (size_t)N.n);
            N.n++;
            s = &N.s[0];
            memset(s, 0, sizeof *s);
            s->id = ++N.ids;
            s->line = g_l;
            s->op = (int)p->profileManagementOperation & 0xF0;
            s->at = time(NULL);
            s->body = n.b64_PendingNotification;            /* taken over */
            n.b64_PendingNotification = NULL;
            snprintf(s->iccid, sizeof s->iccid, "%s", p->iccid ? p->iccid : "");
            clean(s->host, sizeof s->host, n.notificationAddress);
            {
                char nm[68];            /* it may come from the list that is being changed */
                snprintf(nm, sizeof nm, "%s", name_of(g_l, s->iccid));
                memcpy(s->name, nm, sizeof nm);
            }
            notes_save();
            pthread_mutex_unlock(&mu);
        } else {
            left++;
            pthread_mutex_lock(&mu);
            for (int i = 0; i < V.receipts && i < NOTES; i++) if (V.q[i].seq == p->seqNumber) snprintf(V.q[i].why, sizeof V.q[i].why, "%s", why);
            pthread_mutex_unlock(&mu);
        }
        es10b_pending_notification_free(&n);
    }
    g_http_s = 45;
    es10b_notification_metadata_list_free_all(l);
    return left;
}

/* The list of what is left, as the card has it now */
static void notes_view(struct euicc_ctx *c)
{
    static view_t n;
    if (notes_read(c, &n)) return;
    pthread_mutex_lock(&mu);
    keep_why(&n);
    memcpy(V.q, n.q, sizeof V.q);
    V.receipts = n.receipts;
    pthread_mutex_unlock(&mu);
}

static void receipts(struct euicc_ctx *c, int limit_s)
{
    notes_view(c);              /* first, so that each can say what went wrong */
    if (notify(c, 0, limit_s, 0) >= 0) notes_view(c);
}

/* After every job and every try: when the next one is due. A switch cuts the network, so the first try often fails */
static void notes_plan(int again)
{
    static const int AFTER[] = { 20, 40, 90, 180, 600, 1800, 3600, 21600 };
    int waits;

    pthread_mutex_lock(&mu);
    if (V.card == C_EUICC) {
        waits = V.receipts > 0;
        if (!waits) g_next[g_l] = 0, g_try[g_l] = 0;
        else if (again || !g_next[g_l]) {
            if (!again) g_try[g_l] = 0;
            g_next[g_l] = up() + (quick() ? 1 : AFTER[g_try[g_l] < 7 ? g_try[g_l] : 7]);
            g_try[g_l]++;
        }
        if (waits != N.waits[g_l]) { N.waits[g_l] = waits; notes_save(); }
    } else if (again) {         /* nothing known about the card: a few more times, then at the next start */
        g_next[g_l] = g_try[g_l] < 5 ? up() + (quick() ? 1 : AFTER[g_try[g_l] + 1]) : 0;
        g_try[g_l]++;
    }
    pthread_mutex_unlock(&mu);
}

static void notes_try(void)
{
    static view_t n;
    struct euicc_ctx c;
    char *eid = NULL, want[40];
    int known, had, ids;

    pthread_mutex_lock(&mu);
    known = V.card == C_EUICC;
    had = V.receipts;
    ids = N.ids;
    snprintf(want, sizeof want, "%s", V.eid);
    pthread_mutex_unlock(&mu);
    awake(1);
    if (tray(NULL, 0) == 0) {
        if (!known && !card_read(&n) && n.card == C_EUICC) {
            pthread_mutex_lock(&mu);
            n.gen = V.gen + 1;
            V = n;
            had = V.receipts;
            snprintf(want, sizeof want, "%s", V.eid);
            pthread_mutex_unlock(&mu);
            known = 1;
        }
        if (known && had && !card_open(&c)) {
            if (!es10c_get_eid(&c, &eid) && eid && !strcmp(eid, want)) {
                (void)notify(&c, 0, 90, 1);
                notes_view(&c);
            }
            free(eid);
            card_close(&c);
        }
    }
    awake(0);
    if (N.ids > ids) life_note("eSIM 通知已补发 %d 条", N.ids - ids);      /* only this thread counts them up */
    notes_plan(1);
}

/* ------------------------------------------------ jobs */

static char g_imsi[20];         /* cards 2 and 3: the subscriber before the switch. The module can go on naming the old card */
static int modem_has(const char *iccid, int seconds)
{
    long until = up() + seconds;
    char now[40];
    do {
        if (tray(now, sizeof now) == 0 && same_card(now, iccid)) return 1;
        if (g_l && g_imsi[0] && !uicc4_imsi(g_l, now, sizeof now) && strcmp(now, g_imsi)) return 1;
        nap(quick() ? 50 : 1500);
    } while (up() < until);
    return 0;
}

/* Switches the card's supply off and on, with the radio quiet meanwhile: for a modem that kept the old card,
 * and for a card whose channels are all taken. The first free channel is ours. */
static void card_power_cycle(void)
{
    struct euicc_ctx c;
    qmi_t d, u;
    long until, plain = 0;
    int mode = -1;

    let_go();
    if (g_l) {                  /* the module starts its card anew with its radio */
        (void)uicc4_power(g_l);
        for (until = up() + (quick() ? 1 : 30); up() < until; nap(quick() ? 20 : 1500)) if (!card_open(&c)) { card_close(&c); break; } else if (g_last == UIM_NO_APP && up() > until - 15) break;
        return;
    }
    if (qmi_open(&u, QMI_UIM)) return;
    if (!qmi_open(&d, QMI_DMS)) mode = dms_mode(&d);
    if (mode == 0) {
        (void)dms_set_mode(&d, 1);
        for (int i = 0; i < 20 && dms_mode(&d) != 1; i++) nap(quick() ? 20 : 1000);
    }
    (void)uim_power(&u, SLOT, 0);
    nap(quick() ? 20 : 2000);
    for (int i = 0; i < 4 && uim_power(&u, SLOT, 1); i++) nap(quick() ? 20 : 1500);
    for (until = up() + (quick() ? 1 : 20); up() < until; nap(quick() ? 20 : 150)) {
        if (!card_open(&c)) { card_close(&c); break; }
        if (g_last != UIM_NO_APP) plain = 0;
        else if (!plain) plain = up();
        else if (up() - plain >= 5) break;      /* really an ordinary card */
    }
    if (mode == 0)
        for (int i = 0; i < 5; i++) {           /* never left offline */
            (void)dms_set_mode(&d, 0);
            nap(quick() ? 20 : 2000);
            if (dms_mode(&d) == 0) break;
        }
    if (d.fd >= 0) qmi_close(&d);
    qmi_close(&u);
}

static int do_power(void)
{
    char had[40], now[40];
    long until;

    if (tray(had, sizeof had) == 1) return scan();      /* says that the built-in card is in use */
    { char t[80]; snprintf(t, sizeof t, "正在重新上电，%s 将断开", NAME[g_l]); step(15, t); }
    card_power_cycle();
    step(60, "等待重新识别 SIM 卡");
    for (until = up() + (quick() ? 1 : 45); up() < until; nap(quick() ? 30 : 1500))
        if (tray(now, sizeof now) == 0 && now[0] && (!had[0] || same_card(now, had))) break;
    step(85, "正在载入 SIM 卡");
    return scan();
}

static int do_enable(const job_t *j)
{
    struct euicc_ctx c;
    int r, tries = quick() ? 6 : 24, on;

    step(5, "正在载入 SIM 卡");
    g_imsi[0] = 0;
    if (g_l) (void)uicc4_imsi(g_l, g_imsi, sizeof g_imsi);
    if (card_open_same(&c)) return -1;
    for (int k = 0; ; k++) {
        step(15, k ? "SIM 卡正忙，正在重试" : "正在切换");
        r = es10c_enable_profile(&c, j->iccid, 1);
        if (r != 5 && r != 127) break;          /* busy with its own menu: it lets go after a minute or two */
        if (k >= tries) break;
        for (int i = 0; i < 10 && !cancelled(); i++) nap(quick() ? quick() * 10 : 1000);
        if (cancelled()) { card_close(&c); return 1; }
    }
    card_close(&c);
    if (r <= 0) let_go();       /* the modem loads the card anew, and with that the channel is gone */
    if (r > 0)
        return fail(r == 1 ? "SIM 卡内无此 eSIM" : r == 2 ? "此 eSIM 已在使用" : r == 3 ? "运营商不允许停用当前 eSIM" : r == 5 || r == 127 ? "切换失败：SIM 卡持续繁忙。请数分钟后重试，或重新启动设备" : "SIM 卡拒绝请求（代码 %d）", r);
    /* r < 0: no answer; the card may have switched all the same, so look */
    pthread_mutex_lock(&mu);
    J.fixed = 1;
    pthread_mutex_unlock(&mu);
    step(40, "等待基带重新读取 SIM 卡");
    on = modem_has(j->iccid, quick() ? 1 : 30);
    if (!on) {
        static view_t n;
        if (!card_read(&n) && n.card == C_EUICC) {
            int ok = 0;
            for (int i = 0; i < n.n; i++) ok |= n.p[i].enabled && !strcmp(n.p[i].iccid, j->iccid);
            if (!ok) { (void)scan(); return fail("切换失败，仍使用原 eSIM"); }
        }
        step(60, "基带未更新，正在重新上电");
        card_power_cycle();
        on = modem_has(j->iccid, quick() ? 1 : 45);
    }
    step(80, "正在重新读取列表");
    for (int k = 0, again = 0; k < (quick() ? 5 : 20); k++) {
        if (!scan()) break;
        if (g_last == UIM_FULL && k >= 2 && !again++) {
            step(80, "SIM 卡通道再次占满，正在重新上电");
            card_power_cycle();
            (void)modem_has(j->iccid, quick() ? 1 : 45);
        }
        nap(quick() ? 30 : 3000);
    }
    pthread_mutex_lock(&mu);
    J.err[0] = 0;
    V.reboot = !on;
    if (on) V.trusted = 1;
    pthread_mutex_unlock(&mu);
    if (!on) return fail("已切换，但基带仍使用原号码，重新启动设备后生效");
    if (g_l) dev_new_esim(g_l);
    step(92, "正在通知运营商");
    if (!card_open(&c)) { receipts(&c, 40); card_close(&c); }
    return 0;
}

static int do_delete(const job_t *j)
{
    struct euicc_ctx c;
    int r;

    step(10, "正在载入 SIM 卡");
    if (card_open_same(&c)) return -1;
    step(40, "正在删除");
    r = es10c_delete_profile(&c, j->iccid);
    if (r) {
        card_close(&c);
        (void)scan();
        return fail(r == 1 ? "SIM 卡内无此 eSIM" : r == 2 ? "使用中的 eSIM 无法删除，请先切换到其他 eSIM" : r == 3 ? "运营商不允许删除此 eSIM" : "删除失败，请重试（代码 %d）", r);
    }
    pthread_mutex_lock(&mu);
    J.fixed = 1;
    pthread_mutex_unlock(&mu);
    went(j->iccid, j->name);
    step(70, "已删除，正在通知运营商");
    receipts(&c, 45);
    card_close(&c);
    (void)scan();
    return 0;
}

static int do_rename(const job_t *j)
{
    struct euicc_ctx c;
    int r;
    step(20, "正在保存名称");
    if (card_open_same(&c)) return -1;
    r = es10c_set_nickname(&c, j->iccid, j->name);
    card_close(&c);
    if (r) return fail("保存失败，请重试");
    (void)scan();
    return 0;
}

static int do_notify(const job_t *j)
{
    struct euicc_ctx c;
    char why[120] = "";
    int left;

    if (j->sent) {              /* once more: the card has nothing to do with it */
        char host[128] = "", *body = NULL;
        pthread_mutex_lock(&mu);
        for (int i = 0; i < N.n; i++) if (N.s[i].id == j->sent) { memcpy(host, N.s[i].host, sizeof host); body = strdup(N.s[i].body); }
        pthread_mutex_unlock(&mu);
        step(30, "正在通知运营商");
        g_http_s = 30;
        left = post_note(host, body, why, sizeof why);
        g_http_s = 45;
        free(body);
        if (left) return fail("%s", why);
        pthread_mutex_lock(&mu);
        for (int i = 0; i < N.n; i++) if (N.s[i].id == j->sent) N.s[i].at = time(NULL);
        notes_save();
        pthread_mutex_unlock(&mu);
        return 0;
    }
    step(10, "正在载入 SIM 卡");
    if (card_open_as(&c, 0)) return -1;
    step(20, "正在通知运营商");
    notes_view(&c);
    left = notify(&c, j->seq, 150, 0);
    if (left >= 0) notes_view(&c);
    card_close(&c);
    if (cancelled()) return 1;
    if (left < 0) return fail("SIM 卡无响应，请重试");
    if (!left) return 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < V.receipts && i < NOTES && !why[0]; i++) if (!j->seq || V.q[i].seq == j->seq) memcpy(why, V.q[i].why, sizeof why);
    pthread_mutex_unlock(&mu);
    return left > 1 ? fail("%d 条未发送：%s", left, why[0] ? why : "请稍后再试") : fail("%s", why[0] ? why : "请稍后再试");
}

static int do_forget(const job_t *j)
{
    struct euicc_ctx c;
    int r;

    step(20, "正在移除");
    if (card_open_as(&c, 0)) return -1;
    r = es10b_remove_notification_from_list(&c, j->seq);
    notes_view(&c);
    card_close(&c);
    if (r) {                    /* gone already is as good */
        int there = 0;
        pthread_mutex_lock(&mu);
        for (int i = 0; i < V.receipts && i < NOTES; i++) there |= V.q[i].seq == j->seq;
        pthread_mutex_unlock(&mu);
        if (there) return fail("SIM 卡拒绝移除，请重试");
    }
    return 0;
}

/* the server's refusal in plain words: SGP.22 subject and reason */
static int refused(struct euicc_ctx *c)
{
    const char *s = c->http.status.subjectCode, *r = c->http.status.reasonCode;
    char m[100];
    if (net_error()[0]) return fail("%s", net_error());
    if (!strcmp(s, "8.2.6") && !strcmp(r, "3.8")) return fail("激活码无效或已使用");
    if (!strcmp(s, "8.2.7")) return fail(!strcmp(r, "2.2") ? "需填写运营商提供的确认码" : !strcmp(r, "6.4") ? "确认码错误次数过多，已被运营商锁定" : "确认码错误");
    if (!strcmp(s, "8.8.5")) return fail(!strcmp(r, "4.10") ? "激活码已过期" : "下载次数已用尽，请向运营商获取新激活码");
    if (!strcmp(s, "8.2") && (!strcmp(r, "1.2") || !strcmp(r, "3.7"))) return fail("运营商返回：已下载过，或尚未就绪");
    if (!strcmp(s, "8.2.5")) return fail("运营商返回：与此卡不兼容");
    if (!strcmp(s, "8.1") || !strcmp(s, "8.1.1")) return fail(!strcmp(r, "4.8") ? "SIM 卡空间不足" : "运营商不支持此 eSIM 卡");
    if (!strcmp(c->http.status.message, "HTTP status code error")) return fail("运营商服务器错误（%s）", c->http.status.subjectIdentifier);
    clean(m, sizeof m, c->http.status.message);
    return fail("运营商拒绝请求：%s（%s-%s）", m, s, r);
}

static int host_ok(const char *h)
{
    size_t n = strspn(h, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:");
    return n == strlen(h) && n >= 4 && n < 200 && strchr(h, '.') && isalnum((unsigned char)h[0]);
}

/* LPA:1$server$id[$oid[$1]] in its parts; 0 ok */
static int parse_code(char *s, char **host, char **id, int *need)
{
    char *f[6] = { 0 };
    int n = 0;
    while (isspace((unsigned char)*s)) s++;
    for (size_t l = strlen(s); l && isspace((unsigned char)s[l - 1]); ) s[--l] = 0;
    if (!strncasecmp(s, "LPA:", 4)) s += 4;
    for (char *t; n < 6 && (t = strsep(&s, "$")); ) f[n++] = t;
    if (n < 2 || strcmp(f[0], "1") || !host_ok(f[1])) return -1;
    if (f[2] && strspn(f[2], "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != strlen(f[2])) return -1;
    *host = f[1];
    *id = f[2] ? f[2] : (char *)"";
    *need = f[4] && !strcmp(f[4], "1");
    return 0;
}

/* does the operator want a confirmation code for this one? */
static int wants_code(struct euicc_ctx *c)
{
    struct es10b_prepare_download_param *p = c->http._internal.prepare_download_param;
    struct euicc_derutil_node n;
    uint8_t *b;
    int l, r = 0;
    if (!p || !p->b64_smdpSigned2 || !(b = malloc((size_t)euicc_base64_decode_len(p->b64_smdpSigned2)))) return 0;
    l = euicc_base64_decode(b, p->b64_smdpSigned2);
    if (l > 0 && !euicc_derutil_unpack_find_tag(&n, 0x30, b, (uint32_t)l) && !euicc_derutil_unpack_find_tag(&n, 0x01, n.value, n.length))
        r = euicc_derutil_convert_bin2long(n.value, n.length) != 0;
    free(b);
    return r;
}

static int do_download(job_t *j)
{
    struct euicc_ctx c;
    struct es10b_load_bound_profile_package_result res;
    struct es8p_metadata *m = NULL;
    char code[300], *host, *id;
    enum es10b_cancel_session_reason why = ES10B_CANCEL_SESSION_REASON_POSTPONED;
    int need, session = 0, rc = -1;

    memset(&res, 0, sizeof res);
    snprintf(code, sizeof code, "%s", j->code);
    if (parse_code(code, &host, &id, &need)) return fail("激活码格式无效");
    step(5, "正在载入 SIM 卡");
    if (card_open_same(&c)) { explicit_bzero(code, sizeof code); return -1; }
    c.http.server_address = host;

    step(12, "正在连接运营商");
    if (es10b_get_euicc_challenge_and_info(&c)) { fail("SIM 卡无响应，请重试"); goto out; }
    if (cancelled()) { rc = 1; goto out; }
    if (es9p_initiate_authentication(&c)) { refused(&c); goto out; }
    session = 1;
    if (cancelled()) { rc = 1; goto out; }
    step(25, "正在双向验证");
    if (es10b_authenticate_server(&c, id[0] ? id : NULL, NULL)) { fail("无法安装：SIM 卡不信任此运营商服务器"); goto out; }
    if (cancelled()) { rc = 1; goto out; }
    if (es9p_authenticate_client(&c)) { refused(&c); session = 2; goto out; }
    if (c.http._internal.prepare_download_param && c.http._internal.prepare_download_param->b64_profileMetadata)
        (void)es8p_metadata_parse(&m, c.http._internal.prepare_download_param->b64_profileMetadata);

    /* show what it is and wait for the answer */
    {
        struct timespec until;
        int a, code_needed = wants_code(&c);
        clock_gettime(CLOCK_MONOTONIC, &until);
        until.tv_sec += quick() ? 3 : 170;
        pthread_mutex_lock(&mu);
        if (m) {
            clean(J.name, sizeof J.name, m->profileName);
            clean(J.provider, sizeof J.provider, m->serviceProviderName);
            snprintf(J.iccid, sizeof J.iccid, "%s", m->iccid);
        }
        J.need = code_needed && !j->confirm[0];
        J.state = S_CONFIRM;
        J.pct = 40;
        snprintf(J.step, sizeof J.step, "等待确认");
        while (!J.answer && !J.cancel) if (pthread_cond_timedwait(&cv, &mu, &until)) break;
        a = J.cancel ? -1 : J.answer;
        if (a > 0) { J.state = S_RUNNING; J.need = 0; if (!j->confirm[0]) snprintf(j->confirm, sizeof j->confirm, "%s", J.confirm); }
        pthread_mutex_unlock(&mu);
        if (a <= 0) {
            if (a < 0) { why = ES10B_CANCEL_SESSION_REASON_ENDUSERREJECTION; rc = 1; }
            else { why = ES10B_CANCEL_SESSION_REASON_TIMEOUT; fail("确认超时，未安装"); }
            goto out;
        }
    }
    step(50, "正在准备安装");
    if (es10b_prepare_download(&c, j->confirm[0] ? j->confirm : NULL)) { fail("SIM 卡拒绝安装"); goto out; }
    if (cancelled()) { rc = 1; goto out; }
    step(60, "正在下载");
    g_http_s = 120;
    if (es9p_get_bound_profile_package(&c)) { g_http_s = 45; refused(&c); session = 2; goto out; }
    g_http_s = 45;
    pthread_mutex_lock(&mu);
    if (J.cancel) { pthread_mutex_unlock(&mu); rc = 1; goto out; }
    J.fixed = 1;
    pthread_mutex_unlock(&mu);
    step(75, "正在写入，请勿拔卡或关机");
    if (es10b_load_bound_profile_package(&c, &res)) {
        switch (res.errorReason) {
        case ES10B_ERROR_REASON_INSTALL_FAILED_DUE_TO_ICCID_ALREADY_EXISTS_ON_EUICC: fail("SIM 卡内已有此 eSIM"); break;
        case ES10B_ERROR_REASON_INSTALL_FAILED_DUE_TO_INSUFFICIENT_MEMORY_FOR_PROFILE: fail("SIM 卡空间不足，请先删除不用的 eSIM"); break;
        case ES10B_ERROR_REASON_INSTALL_FAILED_DUE_TO_INTERRUPTION: fail("写入中断，请重试"); break;
        case ES10B_ERROR_REASON_PPR_NOT_ALLOWED: fail("此 eSIM 包含 SIM 卡不允许的限制"); break;
        case ES10B_ERROR_REASON_UNDEFINED: fail("写入时 SIM 卡无响应。请先确认列表中是否已有此 eSIM，没有时重新安装"); why = ES10B_CANCEL_SESSION_REASON_LOADBPPEXECUTIONERROR; break;
        default: fail("SIM 卡拒绝请求（代码 %d-%d）", (int)res.bppCommandId, (int)res.errorReason);
        }
        if (res.errorReason != ES10B_ERROR_REASON_UNDEFINED) session = 0;       /* the card's own report says it */
        step(90, "正在通知运营商");
        euicc_http_cleanup(&c);
        receipts(&c, 40);
        goto out;
    }
    session = 0;
    rc = 0;
    step(90, "安装完成，正在通知运营商");
    euicc_http_cleanup(&c);
    receipts(&c, 45);
out:
    if (session && c.http._internal.transaction_id_bin) {
        (void)es10b_cancel_session(&c, why);
        if (session == 1 && c.http._internal.b64_cancel_session_response) (void)es9p_cancel_session(&c);
    }
    free(res.iccid);
    if (m) es8p_metadata_free(&m);
    card_close(&c);
    explicit_bzero(code, sizeof code);
    {
        char keep[sizeof J.err];        /* scan() has its own say */
        pthread_mutex_lock(&mu);
        memcpy(keep, J.err, sizeof keep);
        pthread_mutex_unlock(&mu);
        (void)scan();
        pthread_mutex_lock(&mu);
        memcpy(J.err, keep, sizeof keep);
        pthread_mutex_unlock(&mu);
    }
    return rc;
}

static void *worker(void *a)
{
    static job_t j;
    long idle = 0;              /* up(): when the card gets its channel back */
    (void)a;
    for (;;) {
        int r = -1, due;
        pthread_mutex_lock(&mu);
        while (J.state != S_RUNNING) {
            struct timespec until = { 0, 0 };
            if (g_stop) { pthread_mutex_unlock(&mu); let_go(); life_save(); _exit(0); }
            if (H.ch > 0) until.tv_sec = idle;
            due = 0;
            for (int l = 0; l < LINES; l++) if (g_next[l] && (!g_next[due] || g_next[l] < g_next[due])) due = l;
            if (g_next[due] && (!until.tv_sec || g_next[due] < until.tv_sec)) until.tv_sec = g_next[due];
            if (!until.tv_sec) { pthread_cond_wait(&cv, &mu); continue; }
            if (until.tv_sec > up()) { pthread_cond_timedwait(&cv, &mu, &until); continue; }
            if (g_next[due] && g_next[due] <= up()) g_l = due;
            pthread_mutex_unlock(&mu);
            if (g_next[due] && g_next[due] <= up()) { notes_try(); idle = up() + (quick() ? 1 : IDLE_S); }
            else let_go();
            pthread_mutex_lock(&mu);
        }
        j = J;
        g_l = j.line;
        pthread_mutex_unlock(&mu);
        awake(1);
        switch (j.kind) {
        case J_SCAN: step(30, "正在载入 SIM 卡"); r = scan(); break;
        case J_POWER: r = do_power(); break;
        case J_ENABLE: r = do_enable(&j); break;
        case J_DELETE: r = do_delete(&j); break;
        case J_RENAME: r = do_rename(&j); break;
        case J_DOWNLOAD: r = do_download(&j); break;
        case J_NOTIFY: r = do_notify(&j); break;
        case J_FORGET: r = do_forget(&j); break;
        }
        awake(0);
        if (!j.sent) {
            pthread_mutex_lock(&mu);
            if (!READS(j.kind) && j.kind != J_RENAME) g_next[g_l] = 0;           /* something happened: the short waits again */
            pthread_mutex_unlock(&mu);
            notes_plan(0);
        }
        idle = up() + (quick() ? 1 : IDLE_S);
        pthread_mutex_lock(&mu);
        if (r == 0 && j.kind == J_ENABLE) life_note("%s 已切换到 eSIM %s", NAME[g_l], j.name);
        else if (r == 0 && j.kind == J_DELETE) life_note("%s 已删除 eSIM %s", NAME[g_l], j.name);
        else if (r == 0 && j.kind == J_DOWNLOAD) life_note("%s 已安装 eSIM %s", NAME[g_l], J.name);
        else if (r == 0 && j.kind == J_NOTIFY) life_note("eSIM 通知已发送");
        else if (j.kind == J_POWER) life_note("%s 已重新上电", NAME[g_l]);
        J.state = r == 0 ? S_DONE : r > 0 ? S_CANCELLED : S_FAILED;
        if (r >= 0) J.err[0] = 0;
        if (r == 0) J.pct = 100;
        J.t1 = time(NULL);
        explicit_bzero(J.code, sizeof J.code);
        explicit_bzero(J.confirm, sizeof J.confirm);
        pthread_mutex_unlock(&mu);
        explicit_bzero(&j, sizeof j);
    }
    return NULL;
}

void esim_start(const char *home)
{
    pthread_t t;
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &a);
    notes_load(home);
    if (!pthread_create(&t, NULL, worker, NULL)) pthread_detach(t);
}

/* topflow-linkd --probe4g: the cards behind the 4G modules, read the way the service does. Nothing on them is changed */
int esim_probe(void)
{
    static view_t n;
    for (g_l = 1; g_l < LINES; g_l++) {
        char ic[40];
        int src = tray(ic, sizeof ic), r = card_read(&n);
        printf("\n== %s：%s，卡号 %.6s…\n", NAME[g_l], src == 0 ? "实体卡" : src == 1 ? "内置卡" : "卡槽未知", ic[0] ? ic : "（无）");
        printf("  结果 %s（%d，%d）%s\n", CARD[n.card], r, g_last, n.msg);
        if (n.card == C_EUICC) {
            printf("  EID %.8s…，固件 %s，剩余 %ld 字节，%s，待发送通知 %d 条\n", n.eid, n.fw, (long)n.free_bytes, n.trusted ? "可以更改" : "只能看", n.receipts);
            for (int i = 0; i < n.n; i++) printf("  - %.6s… %s / %s%s\n", n.p[i].iccid, n.p[i].name, n.p[i].provider, n.p[i].enabled ? "（使用中）" : "");
        }
        let_go();
    }
    g_l = 0;
    return 0;
}

/* ------------------------------------------------ requests */

void esim_stop(void)            /* ends the program once the channel is given back */
{
    pthread_mutex_lock(&mu);
    g_stop = 1;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    life_save();
    nap(3000);
    _exit(0);
}

int esim_busy(void)
{
    int b;
    pthread_mutex_lock(&mu);
    b = J.state == S_RUNNING || J.state == S_CONFIRM;
    pthread_mutex_unlock(&mu);
    return b;
}

int esim_busy_on(int l)
{
    int b;
    pthread_mutex_lock(&mu);
    b = J.line == l && (J.state == S_RUNNING || J.state == S_CONFIRM);
    pthread_mutex_unlock(&mu);
    return b;
}
int esim_line(const char *t) { for (int l = 0; l < LINES; l++) if (!strcmp(t, LINE[l])) return l; return -1; }

static int begin(int l, int kind, const char *iccid, const char *name, const char *code, const char *confirm, const char **why)
{
    int rc = 0;
    if (l < 0 || l >= LINES) { *why = "SIM 卡不存在"; return 404; }
    if (l && dev_busy()) { *why = "设备正忙，请稍后再试"; return 409; }        /* a search keeps the module busy for minutes */
    pthread_mutex_lock(&mu);
    if (J.state == S_RUNNING || J.state == S_CONFIRM) { *why = "上一操作尚未完成"; rc = 409; }
    else {
        const prof_t *p = NULL;
        if (!READS(kind) && VS[l].card != C_EUICC) { *why = "请先读取 eSIM 卡"; rc = 409; }
        if (!rc && iccid) {
            for (int i = 0; i < VS[l].n; i++) if (!strcmp(VS[l].p[i].iccid, iccid)) p = &VS[l].p[i];
            if (!p) { *why = "SIM 卡内无此 eSIM，请重新读取"; rc = 404; }
            else if (kind == J_ENABLE && p->enabled) { *why = "此 eSIM 已在使用"; rc = 409; }
            else if (kind == J_DELETE && p->enabled) { *why = "使用中的 eSIM 无法删除，请先切换到其他 eSIM"; rc = 409; }
        }
        if (!rc) {
            memset(&J, 0, sizeof J);
            J.id = ++g_ids;
            J.line = l;
            J.kind = kind;
            J.state = S_RUNNING;
            J.t0 = time(NULL);
            if (p) {
                snprintf(J.iccid, sizeof J.iccid, "%s", p->iccid);
                snprintf(J.name, sizeof J.name, "%s", p->nick[0] ? p->nick : p->name[0] ? p->name : p->provider);
                snprintf(J.provider, sizeof J.provider, "%s", p->provider);
            }
            if (name) snprintf(J.name, sizeof J.name, "%s", name);
            if (code) snprintf(J.code, sizeof J.code, "%s", code);
            if (confirm) snprintf(J.confirm, sizeof J.confirm, "%s", confirm);
            pthread_cond_broadcast(&cv);
        }
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

/* a notification: seq one on the card, sent one that went out before; both 0: all on the card */
static int begin_note(int l, int kind, unsigned long seq, int sent, const char **why)
{
    const char *iccid = NULL;
    char name[68] = "", id[24] = "";
    int rc = 0;

    if (l < 0 || l >= LINES) { *why = "SIM 卡不存在"; return 404; }
    if (l && !sent && dev_busy()) { *why = "设备正忙，请稍后再试"; return 409; }
    pthread_mutex_lock(&mu);
    for (int i = 0; seq && i < VS[l].receipts && i < NOTES; i++) if (VS[l].q[i].seq == seq) iccid = VS[l].q[i].iccid;
    for (int i = 0; sent && i < N.n; i++) if (N.s[i].id == sent && N.s[i].line == l) iccid = N.s[i].iccid;
    if (J.state == S_RUNNING || J.state == S_CONFIRM) { *why = "上一操作尚未完成"; rc = 409; }
    else if (!sent && VS[l].card != C_EUICC) { *why = "请先读取 eSIM 卡"; rc = 409; }
    else if ((seq || sent) && !iccid) { *why = "此通知已不存在，请重新读取"; rc = 404; }
    else if (!sent && !VS[l].receipts) { *why = "暂无待发送的通知"; rc = 409; }
    else {
        if (iccid) { snprintf(name, sizeof name, "%s", name_of(l, iccid)); snprintf(id, sizeof id, "%s", iccid); }
        memset(&J, 0, sizeof J);
        J.id = ++g_ids;
        J.line = l;
        J.kind = kind;
        J.state = S_RUNNING;
        J.t0 = time(NULL);
        J.seq = seq;
        J.sent = sent;
        memcpy(J.name, name, sizeof name);
        memcpy(J.iccid, id, sizeof id);
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int esim_notify(int l, int seq, int sent, const char **why)
{
    if (seq < 0 || sent < 0 || (seq && sent)) { *why = "内容不完整"; return 400; }
    return begin_note(l, J_NOTIFY, (unsigned long)seq, sent, why);
}
int esim_forget(int l, int seq, const char **why)
{
    if (seq <= 0) { *why = "内容不完整"; return 400; }
    return begin_note(l, J_FORGET, (unsigned long)seq, 0, why);
}

int esim_scan(int l, int power, const char **why) { return begin(l, power ? J_POWER : J_SCAN, NULL, NULL, NULL, NULL, why); }
int esim_enable(int l, const char *iccid, const char **why) { return begin(l, J_ENABLE, iccid, NULL, NULL, NULL, why); }
int esim_delete(int l, const char *iccid, const char **why) { return begin(l, J_DELETE, iccid, NULL, NULL, NULL, why); }
int esim_rename(int l, const char *iccid, const char *name, const char **why)
{
    char n[65];
    clean(n, sizeof n, name);
    if (strlen(name) > 64 || strcmp(n, name)) { *why = "名称最多 64 字节（约 21 个汉字）"; return 400; }
    return begin(l, J_RENAME, iccid, n, NULL, NULL, why);
}

int esim_download(int l, const char *code, const char *confirm, const char **why)
{
    char t[300], *h, *id;
    int need, bad;
    if (strlen(code) >= sizeof t) { *why = "激活码格式无效"; return 400; }
    snprintf(t, sizeof t, "%s", code);
    bad = parse_code(t, &h, &id, &need);
    explicit_bzero(t, sizeof t);
    if (bad) { *why = "激活码无效，须以 LPA:1$ 开头"; return 400; }
    if (confirm && strlen(confirm) > 40) { *why = "确认码过长"; return 400; }
    if (need && !(confirm && confirm[0])) { *why = "需填写运营商提供的确认码"; return 422; }
    return begin(l, J_DOWNLOAD, NULL, NULL, code, confirm, why);
}

int esim_answer(int accept, const char *confirm, const char **why)
{
    int rc = 0;
    if (confirm && strlen(confirm) > 40) { *why = "确认码过长"; return 400; }
    pthread_mutex_lock(&mu);
    if (accept && J.state == S_CONFIRM && confirm && confirm[0]) snprintf(J.confirm, sizeof J.confirm, "%s", confirm);
    if (J.state != S_CONFIRM) { *why = "当前没有待确认的操作"; rc = 409; }
    else if (accept && J.need && !J.confirm[0]) { *why = "需填写运营商提供的确认码"; rc = 422; }
    else { if (accept) J.answer = 1; else J.cancel = 1; pthread_cond_broadcast(&cv); }
    pthread_mutex_unlock(&mu);
    return rc;
}

int esim_cancel(const char **why)
{
    int rc = 0;
    pthread_mutex_lock(&mu);
    if (J.state != S_RUNNING && J.state != S_CONFIRM) { *why = "当前没有进行中的操作"; rc = 409; }
    else if (J.fixed || (J.kind != J_DOWNLOAD && J.kind != J_ENABLE && J.kind != J_NOTIFY)) { *why = "正在写入 SIM 卡，无法停止"; rc = 409; }
    else { J.cancel = 1; pthread_cond_broadcast(&cv); }
    pthread_mutex_unlock(&mu);
    return rc;
}

int esim_dismiss(const char **why)
{
    int rc = 0;
    pthread_mutex_lock(&mu);
    if (J.state == S_RUNNING || J.state == S_CONFIRM) { *why = "上一操作尚未完成"; rc = 409; }
    else { int id = J.id; memset(&J, 0, sizeof J); J.id = id; }
    pthread_mutex_unlock(&mu);
    return rc;
}

static const char *op_word(int op) { return op == 0x80 ? "install" : op == 0x40 ? "enable" : op == 0x20 ? "disable" : op == 0x10 ? "delete" : "other"; }

cJSON *esim_state(int l)
{
    cJSON *o = cJSON_CreateObject(), *a, *j;
    pthread_mutex_lock(&mu);
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddStringToObject(o, "line", LINE[l]);
    cJSON_AddStringToObject(o, "card", CARD[VS[l].card]);
    cJSON_AddStringToObject(o, "message", VS[l].msg);
    cJSON_AddStringToObject(o, "eid", VS[l].eid);
    cJSON_AddStringToObject(o, "firmware", VS[l].fw);
    cJSON_AddStringToObject(o, "sgp22", VS[l].sgp);
    cJSON_AddNumberToObject(o, "free", (double)VS[l].free_bytes);
    cJSON_AddNumberToObject(o, "receipts", VS[l].receipts);
    cJSON_AddNumberToObject(o, "gen", VS[l].gen);
    cJSON_AddNumberToObject(o, "read_at", (double)VS[l].at);
    cJSON_AddBoolToObject(o, "writable", VS[l].card == C_EUICC && VS[l].trusted);
    cJSON_AddBoolToObject(o, "reboot_needed", VS[l].reboot);
    a = cJSON_AddArrayToObject(o, "profiles");
    for (int i = 0; i < VS[l].n; i++) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "iccid", VS[l].p[i].iccid);
        cJSON_AddStringToObject(p, "name", VS[l].p[i].name);
        cJSON_AddStringToObject(p, "provider", VS[l].p[i].provider);
        cJSON_AddStringToObject(p, "nickname", VS[l].p[i].nick);
        cJSON_AddBoolToObject(p, "enabled", VS[l].p[i].enabled);
        cJSON_AddStringToObject(p, "class", VS[l].p[i].cls == ES10C_PROFILE_CLASS_TEST ? "test" : VS[l].p[i].cls == ES10C_PROFILE_CLASS_PROVISIONING ? "provisioning" : "operational");
        cJSON_AddItemToArray(a, p);
    }
    a = cJSON_AddArrayToObject(o, "notes");         /* on the card, not sent yet */
    for (int i = 0; i < VS[l].receipts && i < NOTES; i++) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddNumberToObject(p, "seq", (double)VS[l].q[i].seq);
        cJSON_AddStringToObject(p, "op", op_word(VS[l].q[i].op));
        cJSON_AddStringToObject(p, "iccid", VS[l].q[i].iccid);
        cJSON_AddStringToObject(p, "name", name_of(l, VS[l].q[i].iccid));
        cJSON_AddStringToObject(p, "host", VS[l].q[i].host);
        cJSON_AddStringToObject(p, "why", VS[l].q[i].why);
        cJSON_AddItemToArray(a, p);
    }
    a = cJSON_AddArrayToObject(o, "sent");          /* went out, the last one first */
    for (int i = 0; i < N.n; i++) if (N.s[i].line == l) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddNumberToObject(p, "id", N.s[i].id);
        cJSON_AddStringToObject(p, "op", op_word(N.s[i].op));
        cJSON_AddStringToObject(p, "iccid", N.s[i].iccid);
        cJSON_AddStringToObject(p, "name", N.s[i].name);
        cJSON_AddStringToObject(p, "host", N.s[i].host);
        cJSON_AddNumberToObject(p, "at", (double)N.s[i].at);
        cJSON_AddItemToArray(a, p);
    }
    cJSON_AddNumberToObject(o, "retry_in", g_next[l] ? (double)(g_next[l] > up() ? g_next[l] - up() : 1) : 0);   /* s; 0: nothing waits */
    a = cJSON_AddArrayToObject(o, "lines");         /* all three in short */
    for (int i = 0; i < LINES; i++) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "line", LINE[i]);
        cJSON_AddStringToObject(p, "card", CARD[VS[i].card]);
        cJSON_AddNumberToObject(p, "receipts", VS[i].receipts);
        cJSON_AddBoolToObject(p, "reboot_needed", VS[i].reboot);
        cJSON_AddItemToArray(a, p);
    }
    j = cJSON_AddObjectToObject(o, "job");
    cJSON_AddNumberToObject(j, "id", J.id);
    cJSON_AddStringToObject(j, "line", LINE[J.line]);
    cJSON_AddStringToObject(j, "kind", KIND[J.kind]);
    cJSON_AddStringToObject(j, "state", STATE[J.state]);
    cJSON_AddStringToObject(j, "step", J.step);
    cJSON_AddNumberToObject(j, "percent", J.pct);
    cJSON_AddStringToObject(j, "error", J.err);
    cJSON_AddBoolToObject(j, "need_code", J.need);
    cJSON_AddStringToObject(j, "iccid", J.iccid);
    cJSON_AddStringToObject(j, "name", J.name);
    cJSON_AddStringToObject(j, "provider", J.provider);
    cJSON_AddNumberToObject(j, "started", (double)J.t0);
    cJSON_AddNumberToObject(j, "finished", (double)J.t1);
    cJSON_AddBoolToObject(j, "can_cancel", (J.state == S_RUNNING || J.state == S_CONFIRM) && !J.fixed && (J.kind == J_DOWNLOAD || J.kind == J_ENABLE || (J.kind == J_NOTIFY && !J.seq && !J.sent)));
    pthread_mutex_unlock(&mu);
    return o;
}
