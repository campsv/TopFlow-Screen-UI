/* SPDX-License-Identifier: MIT
 * The messages of all three cards, asked for in one way:
 *   GET  /sms              {"cards": [...], "list": [...]}, the newest first. ?card=4G1 one card, ?modules=1 only cards 2 and 3, &max=40
 *   GET  /sms/state        {"cards": [...]} only: cheap, to be asked often
 *   POST /sms/read         {"card": "4G1", "ids": [12, 13]}
 *   POST /sms/delete       {"card": "4G1", "ids": [12, 13]}
 *   POST /sms/send         {"card": "4G1", "to": "10086", "text": ".."}     answers when it is sent or has failed
 *   POST /sms/clear        {"cards": {"4G1": its "mark"}}     everything up to what was seen; answers at once and goes on by itself
 * A card:    {"card", "ok", "why", "unread", "total", "max", "last": the newest one received, "last_at", "last_unread", "mark": the highest id and time it has}
 * "clear":   {"no", "run", "step", "ok", "text"} in all answers, once something was cleared: what is going on, then how it ended
 * A message: {"card", "id", "num", "text", "at": unix time, "date": "12-22 13:28" as the network wrote it, "unread", "out", "failed"}
 * An id belongs to its card. Card 1 is kept by the device (zwrt-datad reads it). Each 4G module keeps the messages of its
 * own card, behind the vendor's web server on the module (goahead, /goform/...), which this device reaches at
 * 192.168.57.1 (V3E2, card 2) and 192.168.56.1 (V3E1, card 3) over the module's network device. */
#define _GNU_SOURCE
#include "sms.h"
#include "life.h"
#include "net.h"
#include "sha256.h"
#include <ctype.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define DATAD 9460
#define PAGE 100
#define BIG (1 << 20)
static const char *const CARD[3] = { "5G", "4G1", "4G2" };
static const char *const DEV[3] = { NULL, "V3E2net0", "V3E1net0" };
static const char *const ADDR[3] = { NULL, "192.168.57.1", "192.168.56.1" };

static struct {
    pthread_mutex_t io;         /* one talk with the module at a time */
    cJSON *list;                /* NULL until it was read once */
    char why[100], cap[900], ver[2][80];
    int max, sig, have_ver, up; /* up: as clerk() found it */
    long read_at, up_at;        /* CLOCK_MONOTONIC */
} B[3] = { { .io = PTHREAD_MUTEX_INITIALIZER }, { .io = PTHREAD_MUTEX_INITIALIZER }, { .io = PTHREAD_MUTEX_INITIALIZER } };
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;        /* what the answers are made of */
static long g_seen;             /* when somebody last looked at the messages */

static long mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static const char *s_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static long n_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) ? (long)v->valuedouble : cJSON_IsString(v) ? atol(v->valuestring) : 0; }
static int card_of(const char *t) { for (int l = 0; l < 3; l++) if (!strcmp(t, CARD[l])) return l; return -1; }

/* ------------------------------------------------ text and time */

static int hexes(const char *s) { size_t n = strspn(s, "0123456789abcdefABCDEF"); return n && !s[n] && n % 4 == 0; }
static unsigned unit(const char *s) { char q[5] = { s[0], s[1], s[2], s[3], 0 }; return (unsigned)strtoul(q, NULL, 16); }

/* UTF-16 written in hex, as the modules keep a text -> UTF-8. To be freed */
static char *from_hex(const char *s)
{
    char *o = malloc(strlen(s) + 4), *w = o;
    if (!o) return NULL;
    for (; s[0]; s += 4) {
        unsigned c = unit(s);
        if (c >= 0xD800 && c < 0xDC00 && s[4]) { unsigned d = unit(s + 4); if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); s += 4; } }
        if (!c) continue;
        if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        if (c < 0x80) *w++ = (char)c;
        else if (c < 0x800) { *w++ = (char)(0xC0 | c >> 6); *w++ = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { *w++ = (char)(0xE0 | c >> 12); *w++ = (char)(0x80 | (c >> 6 & 63)); *w++ = (char)(0x80 | (c & 63)); }
        else { *w++ = (char)(0xF0 | c >> 18); *w++ = (char)(0x80 | (c >> 12 & 63)); *w++ = (char)(0x80 | (c >> 6 & 63)); *w++ = (char)(0x80 | (c & 63)); }
    }
    *w = 0;
    return o;
}

/* UTF-8 -> UTF-16 in hex. The number of units, -1 when it is not UTF-8 or does not fit */
static int to_hex(const char *t, char *out, size_t cap)
{
    const unsigned char *s = (const unsigned char *)t;
    int n = 0;
    while (*s) {
        unsigned c = *s, more = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : 9;
        if (more == 9) return -1;
        c = more ? c & (0x3Fu >> more) : c;
        for (s++; more; more--, s++) { if ((*s & 0xC0) != 0x80) return -1; c = c << 6 | (*s & 63); }
        if ((size_t)(n + 2) * 4 + 1 > cap || c > 0x10FFFF) return -1;
        if (c >= 0x10000) { n += (sprintf(out + n * 4, "%04X", 0xD800 + ((c - 0x10000) >> 10)), 1); c = 0xDC00 + ((c - 0x10000) & 0x3FF); }
        n += (sprintf(out + n * 4, "%04X", c), 1);
    }
    return n;
}

/* A sender written the same way ("0031003000300038...") -> as it reads. A real number never looks like that */
static void sender(const char *s, char *out, size_t cap)
{
    int wide = hexes(s) && strlen(s) >= 12;
    for (const char *p = s; wide && *p; p += 4) if (p[0] != '0' || p[1] != '0' || unit(p) < 0x20) wide = 0;
    if (wide) { char *t = from_hex(s); snprintf(out, cap, "%s", t ? t : s); free(t); }
    else snprintf(out, cap, "%s", s);
}

static long civil(int y, int m, int d, int h, int mi, int s)
{
    long era, yoe, doy;
    y -= m <= 2;
    era = y / 400; yoe = y - era * 400; doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + h * 3600L + mi * 60 + s;
}

/* "26,12,22,13,28,45,+32": the zone in quarters of an hour; some write hours. The moment, and "12-22 13:28" */
static long when(const char *t, char *date, size_t cap)
{
    int y, mo, d, h, mi, s, z = 0, n = 0;
    char sign = '+';
    time_t now = time(NULL);
    struct tm tm;
    long here, at;

    date[0] = 0;
    if (sscanf(t, "%d%*[,;/]%d%*[,;/]%d%*[,; ]%d%*[,;:]%d%*[,;:]%d%n", &y, &mo, &d, &h, &mi, &s, &n) != 6 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) return 0;
    snprintf(date, cap, "%02d-%02d %02d:%02d", mo, d, h, mi);
    localtime_r(&now, &tm);
    here = tm.tm_gmtoff;
    t += n;
    while (*t == ',' || *t == ';') t++;
    if (*t == '+' || *t == '-') { sign = *t++; while (*t == ',' || *t == ';') t++; }
    if (!isdigit((unsigned char)*t)) z = (int)here;
    else { z = atoi(t) * (sign == '-' ? -1 : 1); z = z * 3600L == here ? z * 3600 : z * 900; }
    at = civil(y < 100 ? y + 2000 : y, mo, d, h, mi, s) - z;
    return at > 0 ? at : 0;
}

/* datad before 0.10.80 gives only "12-22 13:28" */
static long when_short(const char *t)
{
    int mo, d, h, mi;
    time_t now = time(NULL);
    struct tm tm;
    long at;
    if (sscanf(t, "%d-%d %d:%d", &mo, &d, &h, &mi) != 4) return 0;
    localtime_r(&now, &tm);
    at = civil(tm.tm_year + 1900, mo, d, h, mi, 0) - tm.tm_gmtoff;
    return at > now + 86400 ? civil(tm.tm_year + 1899, mo, d, h, mi, 0) - tm.tm_gmtoff : at;
}

/* ------------------------------------------------ the module's web server */

static void md5(const char *m, size_t n, char hex[33])
{
    static const uint8_t R[4][4] = { { 7, 12, 17, 22 }, { 5, 9, 14, 20 }, { 4, 11, 16, 23 }, { 6, 10, 15, 21 } };
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
    uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    for (size_t at = 0, all = (n + 8) / 64 * 64 + 64; at < all; at += 64) {
        uint8_t b[64] = { 0 };
        uint32_t w[16], a = h[0], c = h[1], d = h[2], e = h[3];
        if (at < n) memcpy(b, m + at, n - at < 64 ? n - at : 64);
        if (at <= n && n < at + 64) b[n - at] = 0x80;
        if (at + 64 == all) for (int i = 0; i < 8; i++) b[56 + i] = (uint8_t)((uint64_t)n * 8 >> (8 * i));
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)b[i * 4] | (uint32_t)b[i * 4 + 1] << 8 | (uint32_t)b[i * 4 + 2] << 16 | (uint32_t)b[i * 4 + 3] << 24;
        for (int i = 0; i < 64; i++) {
            int k = i / 16, g = k == 0 ? i : k == 1 ? (5 * i + 1) % 16 : k == 2 ? (3 * i + 5) % 16 : 7 * i % 16;
            uint32_t f = (k == 0 ? (c & d) | (~c & e) : k == 1 ? (e & c) | (~e & d) : k == 2 ? c ^ d ^ e : d ^ (c | ~e)) + a + K[i] + w[g];
            a = e; e = d; d = c; c += f << R[k][i % 4] | f >> (32 - R[k][i % 4]);
        }
        h[0] += a; h[1] += c; h[2] += d; h[3] += e;
    }
    for (int i = 0; i < 16; i++) sprintf(hex + i * 2, "%02x", h[i / 4] >> (i % 4 * 8) & 255);
}
static void sha(const char *m, char hex[65])
{
    uint8_t d[32];
    EUICC_SHA256_CTX c;
    euicc_sha256_init(&c); euicc_sha256_update(&c, (const uint8_t *)m, (uint32_t)strlen(m)); euicc_sha256_final(&c, d);
    for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02X", d[i]);
}

/* The module's own address: the single one the vendor put behind its network device */
static void address(int l, char *out, size_t cap)
{
    char line[300], dev[32];
    unsigned to, gw, fl, mask;
    int a, b, c;
    FILE *f = fopen("/proc/net/route", "re");
    snprintf(out, cap, "%s", ADDR[l]);
    while (f && fgets(line, sizeof line, f))
        if (sscanf(line, "%31s %x %x %x %d %d %d %x", dev, &to, &gw, &fl, &a, &b, &c, &mask) == 8 && !strcmp(dev, DEV[l]) && mask == 0xFFFFFFFFu && (to & 0xFFFF) == (192 | 168 << 8))
            snprintf(out, cap, "%u.%u.%u.%u", to & 255, to >> 8 & 255, to >> 16 & 255, to >> 24);
    if (f) fclose(f);
}

static cJSON *talk(int l, const char *path, const char *form, char *b, size_t cap, int ms)
{
    char ip[20];
    address(l, ip, sizeof ip);
    return module_http(l, ip, DEV[l], path, form, b, cap, ms) == 200 ? cJSON_Parse(b) : NULL;
}
static cJSON *ask(int l, const char *what, char *b, size_t cap, int ms)
{
    char p[500];
    snprintf(p, sizeof p, "/goform/goform_get_cmd_process?isTest=false&%s", what);
    return talk(l, p, NULL, b, cap, ms);
}

/* What the web server hands on, sending, marking and deleting, is done by a program of the module's own
 * (zte_topsw_wms), which also takes in what arrives. On these modules it was found not running: orders were "taken"
 * and nothing happened. Started here when it is missing, over the vendor's adb. 1 running, 0 not, -1 cannot tell */
static int clerk(int l, int max_age)
{
    static const char *const SERIAL[3] = { NULL, "V3E2T12345", "V3E1T12345" };
    static const char look[] = "ps | grep -v grep | grep zte_topsw_wms || { [ -x /bin/zte_topsw_wms ] || exit; trap '' HUP; zte_topsw_wms > /dev/null 2>&1 < /dev/null & sleep 3; echo; echo new; ps | grep -v grep | grep zte_topsw_wms; }; echo; echo end";
    const char *adb = !access("/usr/bin/adb", X_OK) ? "/usr/bin/adb" : !access("/usr/sbin/adb", X_OK) ? "/usr/sbin/adb" : !access("/bin/adb", X_OK) ? "/bin/adb" : "/sbin/adb";
    char b[1500];
    int up;
#ifdef LINK_TEST
    if (!(adb = getenv("LINK_ADB"))) return -1;
#endif
    if (B[l].up_at && mono() - B[l].up_at < max_age) return B[l].up;
    {
        char *const argv[] = { (char *)adb, "-s", (char *)SERIAL[l], "shell", (char *)look, NULL };
        up = run_read(argv, b, sizeof b, 12) < 0 && !strstr(b, "end") ? -1 : strstr(b, "zte_topsw_wms") != NULL;
    }
    if (up == 1 && strstr(b, "new")) life_note("卡 %d 的短信服务已启动", l + 1);
    B[l].up = up;
    B[l].up_at = mono();
    return up;
}

/* Something the module is to do. 1 taken, 0 refused, -1 no answer. Newer firmware wants the request signed: with its
 * version and a number it hands out each time; how exactly differs, and the way that was taken is kept. */
static int tell(int l, const char *form)
{
    int r = -1, taken;
    char *f = malloc(9000), b[1500], rd[140] = "", ad[70], t[300], h[70];
    cJSON *o;
    if (!f) return -1;
    for (int i = 0; i < 3; i++) {
        int k = (B[l].sig + i) % 3;
        o = ask(l, "cmd=RD", b, sizeof b, 5000);
        snprintf(rd, sizeof rd, "%s", s_of(o, "RD"));
        cJSON_Delete(o);
        ad[0] = 0;
        if (rd[0]) {
            if (!B[l].have_ver && (o = ask(l, "multi_data=1&cmd=wa_inner_version,cr_version", b, sizeof b, 5000))) {
                snprintf(B[l].ver[0], 80, "%s", s_of(o, "wa_inner_version"));
                snprintf(B[l].ver[1], 80, "%s", s_of(o, "cr_version"));
                B[l].have_ver = 1;
                cJSON_Delete(o);
            }
            snprintf(t, sizeof t, "%s%s", B[l].ver[k == 1], B[l].ver[k != 1]);
            if (k == 2) { sha(t, h); snprintf(t, sizeof t, "%s%s", h, rd); sha(t, ad); }
            else { md5(t, strlen(t), h); snprintf(t, sizeof t, "%s%s", h, rd); md5(t, strlen(t), ad); }
        }
        snprintf(f, 9000, "isTest=false&%s%s%s", form, ad[0] ? "&AD=" : "", ad);
        o = talk(l, "/goform/goform_set_cmd_process", f, b, sizeof b, 10000);
        taken = o && (!strcmp(s_of(o, "result"), "success") || !strcmp(s_of(o, "result"), "0"));
        r = !o ? -1 : taken;
        cJSON_Delete(o);
        if (taken) B[l].sig = k;
        if (taken || !rd[0] || r < 0) break;
    }
    free(f);
    return r;
}

cJSON *module_ask(int l, const char *what, int ms)
{
    char *b = malloc(16384);
    cJSON *o;
    if (!b) return NULL;
    pthread_mutex_lock(&B[l].io);
    o = ask(l, what, b, 16384, ms);
    pthread_mutex_unlock(&B[l].io);
    explicit_bzero(b, 16384);
    free(b);
    return o;
}
int module_tell(int l, const char *form)
{
    int r;
    pthread_mutex_lock(&B[l].io);
    r = tell(l, form);
    pthread_mutex_unlock(&B[l].io);
    return r;
}

/* How the last order went: 3 done, 2 failed. 0: no word within the time */
static int outcome(int l, int cmd, int max_s)
{
    char q[60], b[600];
    long until = mono() + max_s;
    snprintf(q, sizeof q, "cmd=sms_cmd_status_info&sms_cmd=%d", cmd);
    do {
        cJSON *o;
        long r;
        usleep(700000);
        o = ask(l, q, b, sizeof b, 4000);
        r = n_of(o, "sms_cmd_status_result");
        cJSON_Delete(o);
        if (r == 2 || r == 3) return (int)r;
    } while (mono() < until);
    return 0;
}

/* ------------------------------------------------ reading */

static int newer(cJSON *a, cJSON *b) { long x = n_of(a, "at") - n_of(b, "at"); return (x ? x : n_of(a, "id") - n_of(b, "id")) > 0; }
static int by_time(const void *a, const void *b) { cJSON *x = *(cJSON *const *)a, *y = *(cJSON *const *)b; return newer(x, y) ? -1 : newer(y, x) ? 1 : 0; }
static cJSON *sorted(cJSON *list)
{
    int n = cJSON_GetArraySize(list), i = 0;
    cJSON **v = n > 1 ? malloc((size_t)n * sizeof *v) : NULL;
    if (!v) return list;
    while (i < n) v[i++] = cJSON_DetachItemFromArray(list, 0);
    qsort(v, (size_t)n, sizeof *v, by_time);
    for (i = 0; i < n; i++) cJSON_AddItemToArray(list, v[i]);
    free(v);
    return list;
}
static cJSON *message(cJSON *to, int l, long id, const char *num, const char *text, long at, const char *date, int tag)
{
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "card", CARD[l]);
    cJSON_AddNumberToObject(m, "id", (double)id);
    cJSON_AddStringToObject(m, "num", num);
    cJSON_AddStringToObject(m, "text", text);
    cJSON_AddNumberToObject(m, "at", (double)at);
    cJSON_AddStringToObject(m, "date", date);
    cJSON_AddNumberToObject(m, "unread", tag == 1);
    cJSON_AddNumberToObject(m, "out", tag == 2 || tag == 3);
    if (tag == 3) cJSON_AddBoolToObject(m, "failed", 1);
    cJSON_AddItemToArray(to, m);
    return m;
}
static int has_id(cJSON *list, long id) { cJSON *m; cJSON_ArrayForEach(m, list) if (n_of(m, "id") == id) return 1; return 0; }

static void sorry(int l, const char *why) { pthread_mutex_lock(&g_mu); snprintf(B[l].why, sizeof B[l].why, "%s", why); pthread_mutex_unlock(&g_mu); }

/* The module's messages, when their number changed or it is time to look again. Its io lock is held */
static int read_module(int l, int force)
{
    char small[900], q[160], num[44], date[20], same[900];
    char *b;
    cJSON *o, *list, *m;
    long used;
    int max, bad = 0;

    o = ask(l, "cmd=sms_capacity_info", small, sizeof small, 4000);
    if (!o) { sorry(l, "模块无响应"); return -1; }
    max = (int)n_of(o, "sms_nv_total");
    used = n_of(o, "sms_sim_rev_total") + n_of(o, "sms_sim_send_total") + n_of(o, "sms_sim_draftbox_total");
    cJSON_Delete(o);
    snprintf(same, sizeof same, "%s", small);
    if (!force && B[l].list && !B[l].why[0] && !strcmp(same, B[l].cap) && mono() - B[l].read_at < 60) return 0;
    if (!(b = malloc(BIG))) return -1;
    list = cJSON_CreateArray();
    for (int store = 1; store >= 0 && !bad; store--) {
        if (!store && !used) break;                     /* nothing is kept on the card itself */
        for (int page = 0, fresh = 1; page < 4 && fresh && !bad; page++) {
            int n = 0;
            cJSON *a;
            snprintf(q, sizeof q, "cmd=sms_data_total&page=%d&data_per_page=%d&mem_store=%d&tags=10&order_by=order+by+id+desc", page, PAGE, store);
            o = ask(l, q, b, BIG, 8000);
            a = cJSON_GetObjectItem(o, "messages");
            if (!cJSON_IsArray(a)) { bad = o ? 2 : 1; cJSON_Delete(o); break; }
            fresh = 0;
            cJSON_ArrayForEach(m, a) {
                long id = n_of(m, "id"), at;
                int tag = (int)n_of(m, "tag");
                const char *c = s_of(m, "content");
                char *t;
                n++;
                if (tag == 4 || has_id(list, id)) continue;     /* a draft */
                fresh = 1;
                sender(s_of(m, "number"), num, sizeof num);
                at = when(s_of(m, "date"), date, sizeof date);
                t = hexes(c) ? from_hex(c) : NULL;
                message(list, l, id, num, t ? t : c, at, date, tag);
                free(t);
            }
            cJSON_Delete(o);
            if (n < PAGE) break;
        }
    }
    explicit_bzero(b, BIG);
    free(b);
    if (bad) { cJSON_Delete(list); sorry(l, bad == 1 ? "模块无响应" : "无法读取模块内的短信"); return -1; }
    sorted(list);
    pthread_mutex_lock(&g_mu);
    cJSON_Delete(B[l].list);
    B[l].list = list;
    B[l].max = max;
    B[l].why[0] = 0;
    B[l].read_at = mono();
    snprintf(B[l].cap, sizeof B[l].cap, "%s", same);
    pthread_mutex_unlock(&g_mu);
    return 0;
}

/* Card 1, from datad. NULL: it cannot be read */
static int g_stale;                     /* something was done on card 1: what is kept no longer holds */
static cJSON *host_list(void)
{
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static cJSON *kept;
    static long at;
    cJSON *s, *m, *list = NULL;
    char *b;

    pthread_mutex_lock(&mu);
    if (!__atomic_exchange_n(&g_stale, 0, __ATOMIC_SEQ_CST) && kept && mono() - at < 2) { list = cJSON_Duplicate(kept, 1); pthread_mutex_unlock(&mu); return list; }
    if ((b = malloc(BIG))) {
        s = local_http(DATAD, "GET", "/state", NULL, NULL, b, BIG, 8000) == 200 ? cJSON_Parse(b) : NULL;
        m = cJSON_GetObjectItem(cJSON_GetObjectItem(s, "sms"), "list");
        if (cJSON_IsArray(m)) {
            cJSON *i;
            list = cJSON_CreateArray();
            cJSON_ArrayForEach(i, m) {
                cJSON *tag = cJSON_GetObjectItem(i, "tag");
                long t = n_of(i, "received_at");
                if (!cJSON_HasObjectItem(i, "id") || (tag && n_of(i, "tag") == 4)) continue;
                message(list, 0, n_of(i, "id"), s_of(i, "num"), s_of(i, "text"), t ? t : when_short(s_of(i, "date")), s_of(i, "date"), tag ? (int)n_of(i, "tag") : n_of(i, "unread") ? 1 : 0);
            }
            sorted(list);
            cJSON_Delete(kept);
            kept = cJSON_Duplicate(list, 1);
            at = mono();
        }
        cJSON_Delete(s);
        explicit_bzero(b, BIG);
        free(b);
    }
    pthread_mutex_unlock(&mu);
    return list;
}

/* Clearing: one at a time, of the cards that have a mark. What came in after the mark stays: nobody has seen it.
 * Behind g_mu */
static struct {
    int no, run, ok, card, done, all;
    struct { int on; long id, at; } mark[3];
    char text[300];
} K;

cJSON *sms_state(int with_list, const char *query)
{
    cJSON *o = cJSON_CreateObject(), *cards = cJSON_AddArrayToObject(o, "cards"), *all = with_list ? cJSON_AddArrayToObject(o, "list") : NULL, *m;
    const char *only = query ? strstr(query, "card=") : NULL, *most = query ? strstr(query, "max=") : NULL;
    int modules = query && strstr(query, "modules=1");

    if (with_list) __atomic_store_n(&g_seen, mono(), __ATOMIC_SEQ_CST);
    for (int l = 0; l < 3; l++) {
        cJSON *c, *list;
        int unread = 0, n = 0, fresh = 0, idle;
        long last = 0, last_at = 0, top_id = 0, top_at = 0;
        char mark[48];
        if ((only && strncmp(only + 5, CARD[l], strcspn(only + 5, "&"))) || (modules && !l)) continue;
        list = l ? NULL : host_list();
        cJSON_AddItemToArray(cards, c = cJSON_CreateObject());
        cJSON_AddStringToObject(c, "card", CARD[l]);
        if (l) {
            pthread_mutex_lock(&g_mu);
            list = cJSON_Duplicate(B[l].list, 1);
            idle = !B[l].why[0] && B[l].up_at && B[l].up == 0;     /* what is there can be read, nothing new comes in */
            cJSON_AddBoolToObject(c, "ok", list && !B[l].why[0] && !idle);
            cJSON_AddStringToObject(c, "why", !list && !B[l].why[0] ? "正在载入" : idle ? "短信服务未运行，无法接收新短信" : B[l].why);
            if (B[l].max) cJSON_AddNumberToObject(c, "max", B[l].max);
            pthread_mutex_unlock(&g_mu);
        } else {
            cJSON_AddBoolToObject(c, "ok", list != NULL);
            cJSON_AddStringToObject(c, "why", list ? "" : "读取失败");
        }
        cJSON_ArrayForEach(m, list) {
            n++;
            unread += n_of(m, "unread") == 1;
            if (n_of(m, "id") > top_id) top_id = n_of(m, "id");
            if (n_of(m, "at") > top_at) top_at = n_of(m, "at");
            if (!n_of(m, "out") && !last) { last = n_of(m, "id"); last_at = n_of(m, "at"); fresh = n_of(m, "unread") == 1; }
        }
        cJSON_AddNumberToObject(c, "unread", unread);
        cJSON_AddNumberToObject(c, "total", n);
        cJSON_AddNumberToObject(c, "last", (double)last);
        cJSON_AddNumberToObject(c, "last_at", (double)last_at);
        cJSON_AddBoolToObject(c, "last_unread", fresh);
        snprintf(mark, sizeof mark, "%ld.%ld", top_id, top_at);
        cJSON_AddStringToObject(c, "mark", n ? mark : "");
        while (all && (m = cJSON_DetachItemFromArray(list, 0))) cJSON_AddItemToArray(all, m);
        cJSON_Delete(list);
    }
    pthread_mutex_lock(&g_mu);
    if (K.no) {
        cJSON *k = cJSON_AddObjectToObject(o, "clear");
        char step[100];
        snprintf(step, sizeof step, K.all ? "正在清空卡 %d，已删除 %d / %d 条" : "正在清空卡 %d", K.card + 1, K.done, K.all);
        cJSON_AddNumberToObject(k, "no", K.no);
        cJSON_AddBoolToObject(k, "run", K.run);
        cJSON_AddStringToObject(k, "step", K.run ? step : "");
        cJSON_AddBoolToObject(k, "ok", K.ok);
        cJSON_AddStringToObject(k, "text", K.text);
    }
    pthread_mutex_unlock(&g_mu);
    if (all) sorted(all);
    while (all && most && atoi(most + 4) > 0 && cJSON_GetArraySize(all) > atoi(most + 4)) cJSON_DeleteItemFromArray(all, cJSON_GetArraySize(all) - 1);
    return o;
}

/* ------------------------------------------------ doing */

static int put_form(char *w, size_t cap, const char *name, const char *v)
{
    size_t n = strlen(w);
    n += (size_t)snprintf(w + n, cap - n, "&%s=", name);
    for (; *v && n + 4 < cap; v++) n += (size_t)(isalnum((unsigned char)*v) || strchr("-_.", *v) ? snprintf(w + n, cap - n, "%c", *v) : snprintf(w + n, cap - n, "%%%02X", (unsigned char)*v));
    return !*v;
}
static int control(const char *action, cJSON *params, const char **why, const char *sorry_)
{
    cJSON *o = cJSON_CreateObject(), *r;
    char *p, b[2000];
    int ok;
    cJSON_AddStringToObject(o, "action", action);
    cJSON_AddItemToObject(o, "params", params);
    p = cJSON_PrintUnformatted(o);
    ok = p && local_http(DATAD, "POST", "/control", NULL, p, b, sizeof b, 40000) == 200 && (r = cJSON_Parse(b)) && (ok = cJSON_IsTrue(cJSON_GetObjectItem(r, "ok")), cJSON_Delete(r), ok);
    free(p);
    cJSON_Delete(o);
    __atomic_store_n(&g_stale, 1, __ATOMIC_SEQ_CST);
    if (!ok) *why = sorry_;
    return ok ? 0 : 502;
}

/* only what a message of one part in the simple alphabet can hold; those over 70 letters are cheaper that way */
static int plain(const char *t) { for (; *t; t++) if ((*t < 32 && *t != '\n') || *t > 126 || strchr("[]{}\\^~|`", *t)) return 0; return 1; }

static long highest(int l) { long h = 0; cJSON *m; cJSON_ArrayForEach(m, B[l].list) if (n_of(m, "id") > h) h = n_of(m, "id"); return h; }
/* What became of a message that was not there before: 2 sent, 3 failed, 0 none yet */
static int sent_after(int l, long was) { cJSON *m; cJSON_ArrayForEach(m, B[l].list) if (n_of(m, "id") > was && n_of(m, "out")) return cJSON_IsTrue(cJSON_GetObjectItem(m, "failed")) ? 3 : 2; return 0; }

static int do_send(int l, cJSON *body, const char **why)
{
    const char *to = s_of(body, "to"), *text = s_of(body, "text");
    char hex[4 * 700], stamp[40], *f;
    time_t now = time(NULL);
    struct tm tm;
    int n, r;
    long was;
    size_t d = strlen(to), i = to[0] == '+';

    while (i < d && isdigit((unsigned char)to[i])) i++;
    if (d < 3 || d > 21 || i != d) { *why = "号码无效，仅支持数字，可以 + 开头"; return 400; }
    if (!text[0]) { *why = "请填写短信内容"; return 400; }
    if ((n = to_hex(text, hex, sizeof hex)) < 0 || n > 670) { *why = "内容过长，最多 670 个字"; return 400; }
    localtime_r(&now, &tm);
    snprintf(stamp, sizeof stamp, "%02d;%02d;%02d;%02d;%02d;%02d;%+ld", tm.tm_year % 100, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, tm.tm_gmtoff / 3600);
    if (!l) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "sender", "host");
        cJSON_AddStringToObject(p, "number", to);
        cJSON_AddStringToObject(p, "message_hex", hex);
        cJSON_AddStringToObject(p, "sms_time", stamp);
        return control("sms.send_raw", p, why, "发送失败");
    }
    if (!(f = malloc(8000))) { *why = "内存不足"; return 500; }
    snprintf(f, 8000, "goformId=SEND_SMS&notCallback=true");
    put_form(f, 8000, "Number", to);
    put_form(f, 8000, "sms_time", stamp);
    put_form(f, 8000, "MessageBody", hex);
    put_form(f, 8000, "ID", "-1");
    put_form(f, 8000, "encode_type", n > 70 && plain(text) ? "GSM7_default" : "UNICODE");
    pthread_mutex_lock(&B[l].io);
    if (read_module(l, 1)) { pthread_mutex_unlock(&B[l].io); free(f); *why = "发送失败：模块无响应"; return 502; }
    if (!clerk(l, 60)) { pthread_mutex_unlock(&B[l].io); free(f); *why = "发送失败：模块的短信服务未运行"; return 502; }
    was = highest(l);
    r = tell(l, f);
    free(f);
    if (r != 1) { *why = r < 0 ? "模块无响应，发送结果见短信列表" : "发送失败：模块拒绝请求"; (void)read_module(l, 1); }
    for (long until = mono() + 30; r == 1; ) {      /* its own word, and the message in its list: either will do */
        int w = outcome(l, 4, 3), got = read_module(l, 1) ? 0 : sent_after(l, was);
        if (got == 3 || (w == 2 && got != 2)) { r = 0; *why = "发送失败，请检查信号和话费"; }
        else if (got == 2 || w == 3) break;
        else if (mono() > until) { r = 0; *why = "模块已接收，结果未知。请勿重复发送，请稍后查看列表"; }
    }
    pthread_mutex_unlock(&B[l].io);
    return r == 1 ? 0 : 502;
}

/* Marks or deletes these on one card. For cards 2 and 3 only what the module really did counts. 0 ok, else an HTTP status */
static int order(int l, int del, cJSON *ids, const char **why)
{
    int n = 0, r = -1, up, left = 0;
    cJSON *i, *m;
    char list[2000] = "", f[2600];

    cJSON_ArrayForEach(i, ids) if (cJSON_IsNumber(i) && i->valuedouble >= 0 && i->valuedouble < 1e12 && strlen(list) < sizeof list - 24) { snprintf(list + strlen(list), 24, "%.0f;", i->valuedouble); n++; }
    if (!n || n != cJSON_GetArraySize(ids)) { *why = n ? "单次数量过多" : "未指定短信"; return 400; }
    if (!l) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "ids", list);
        return control(del ? "sms.delete" : "sms.mark_read", p, why, del ? "删除失败" : "保存失败");
    }
    snprintf(f, sizeof f, "goformId=%s", del ? "DELETE_SMS" : "SET_MSG_READ");
    put_form(f, sizeof f, "msg_id", list);
    put_form(f, sizeof f, del ? "notCallback" : "tag", del ? "true" : "0");
    pthread_mutex_lock(&B[l].io);
    up = clerk(l, 60);
    for (int go = 0; go < 2; go++) {
        left = 0;
        r = tell(l, f);
        if (r == 1 && del) (void)outcome(l, 6, 5);
        if (r == 1) {       /* only what the module really did counts */
            r = read_module(l, 1) ? -1 : 1;
            pthread_mutex_lock(&g_mu);
            cJSON_ArrayForEach(i, ids) cJSON_ArrayForEach(m, B[l].list) if (n_of(m, "id") == (long)i->valuedouble && (del || n_of(m, "unread"))) left++;
            pthread_mutex_unlock(&g_mu);
        }
        if ((r == 1 && !left) || go) break;
        up = clerk(l, 0);                       /* it may have gone since; back now, once more */
        if (up == 0) break;
    }
    pthread_mutex_unlock(&B[l].io);
    if (r == 1 && !left) return 0;
    if (r >= 0 && up == 0) { *why = "模块的短信服务未运行，请重新启动设备"; return 502; }
    *why = r < 0 ? "模块无响应，请稍后再试" : del ? "模块删除失败" : "模块保存失败";
    return 502;
}

/* What is left of a card up to its mark, the oldest ids first: a number given out again by the module is never among those
 * still to go. ids: the first `most` of them. -1 when it cannot be read */
static int by_id(const void *a, const void *b) { long x = *(const long *)a, y = *(const long *)b; return x < y ? -1 : x > y; }
static int rest(int l, long *ids, int most)
{
    cJSON *own = l ? NULL : host_list(), *list, *m;
    int n = 0, i = 0;
    long *v;
    if (!l && !own) return -1;
    pthread_mutex_lock(&g_mu);
    list = l ? B[l].list : own;
    v = malloc(((size_t)cJSON_GetArraySize(list) + 1) * sizeof *v);
    if (v) cJSON_ArrayForEach(m, list) if (n_of(m, "id") <= K.mark[l].id && n_of(m, "at") <= K.mark[l].at) v[n++] = n_of(m, "id");
    pthread_mutex_unlock(&g_mu);
    if (n) qsort(v, (size_t)n, sizeof *v, by_id);
    for (; ids && i < n && i < most; i++) ids[i] = v[i];
    cJSON_Delete(own);
    n = v ? n : -1;
    free(v);
    return n;
}

#define LOT 20
/* One card. The number deleted; *left: still there, -1 unknown; *why: what stopped it */
static int clear_card(int l, int *left, const char **why)
{
    long ids[LOT], now[LOT];
    int done = 0, idle = 0, n;

    *why = "";
    if (l) { pthread_mutex_lock(&B[l].io); if (read_module(l, 1)) *why = "模块无响应"; pthread_mutex_unlock(&B[l].io); }
    n = rest(l, ids, LOT);
    if (!n && (*why)[0]) n = -1;                /* never read: not the same as empty */
    pthread_mutex_lock(&g_mu); K.card = l; K.done = 0; K.all = n > 0 ? n : 0; pthread_mutex_unlock(&g_mu);
    while (n > 0 && !(*why)[0] && idle < 2) {
        int lot = n < LOT ? n : LOT, gone = 0, rc, after = n;
        const char *w = "删除失败";
        cJSON *a = cJSON_CreateArray();
        for (int i = 0; i < lot; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber((double)ids[i]));
        rc = order(l, 1, a, &w);
        cJSON_Delete(a);
        for (int t = 0; t < 8; t++) {           /* card 1: the device's list follows a moment later */
            if ((after = rest(l, now, LOT)) < 0) { gone = 0; sleep(1); continue; }
            gone = lot;                         /* the oldest first in both: those of this lot are the first ones still there */
            for (int i = 0; i < lot; i++) for (int k = 0; k < after && k < LOT; k++) if (now[k] == ids[i]) { gone--; break; }
            if (l || rc || gone == lot) break;
            __atomic_store_n(&g_stale, 1, __ATOMIC_SEQ_CST);
            sleep(1);
        }
        done += gone;
        idle = gone ? 0 : idle + 1;
        if (after < 0) { n = -1; *why = "读取失败"; break; }
        n = after;
        memcpy(ids, now, sizeof ids);
        pthread_mutex_lock(&g_mu); K.done = done; if (K.all < done + n) K.all = done + n; pthread_mutex_unlock(&g_mu);
        if (idle == 2 || (rc && strstr(w, "服务未运行"))) *why = w;
    }
    if (n < 0 && !(*why)[0]) *why = "读取失败";
    if (!n) *why = "";
    *left = n;
    return done;
}

static void *clearing(void *a)
{
    char bad[220] = "";
    int sum = 0;
    (void)a;
    for (int l = 0; l < 3; l++) if (K.mark[l].on) {
        const char *why, *more;
        int left, len;
        sum += clear_card(l, &left, &why);
        if (!left) continue;
        more = strstr(why, "，");               /* the reason alone, not the advice after it */
        len = (int)(more ? more - why : (long)strlen(why));
        if (left > 0) snprintf(bad + strlen(bad), sizeof bad - strlen(bad), "，卡 %d 剩余 %d 条：%.*s", l + 1, left, len, why);
        else snprintf(bad + strlen(bad), sizeof bad - strlen(bad), "，卡 %d %.*s", l + 1, len, why);
    }
    pthread_mutex_lock(&g_mu);
    if (sum || !bad[0]) snprintf(K.text, sizeof K.text, "已删除 %d 条短信%s", sum, bad);
    else snprintf(K.text, sizeof K.text, "未删除短信%s", bad);
    K.ok = !bad[0];
    K.run = 0;
    pthread_mutex_unlock(&g_mu);
    return NULL;
}

static int do_clear(cJSON *cards, const char **why)
{
    struct { int on; long id, at; } want[3] = { { 0, 0, 0 } };
    cJSON *c;
    pthread_t t;
    pthread_attr_t at;
    int n = 0, first = 0;

    if (!cJSON_IsObject(cards)) { *why = "未指定 SIM 卡"; return 400; }
    cJSON_ArrayForEach(c, cards) {
        int l = card_of(c->string), end = 0;
        if (l < 0) { *why = "SIM 卡不存在"; return 400; }
        if (!cJSON_IsString(c) || sscanf(c->valuestring, "%ld.%ld%n", &want[l].id, &want[l].at, &end) != 2 || c->valuestring[end] || want[l].id < 0 || want[l].at < 0) { *why = "未指定短信"; return 400; }
        want[l].on = 1;
        if (!n++ || l < first) first = l;
    }
    if (!n) { *why = "未指定 SIM 卡"; return 400; }
    pthread_mutex_lock(&g_mu);
    if (K.run) { pthread_mutex_unlock(&g_mu); *why = "正在清空短信"; return 409; }
    for (int l = 0; l < 3; l++) { K.mark[l].on = want[l].on; K.mark[l].id = want[l].id; K.mark[l].at = want[l].at; }
    K.no++; K.run = 1; K.ok = 0; K.card = first; K.done = K.all = 0; K.text[0] = 0;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 192 * 1024);
    n = pthread_create(&t, &at, clearing, NULL);
    if (n) { K.run = 0; snprintf(K.text, sizeof K.text, "操作失败，请重试"); }
    pthread_mutex_unlock(&g_mu);
    if (n) { *why = "操作失败，请重试"; return 500; }
    return 0;
}

int sms_post(const char *path, cJSON *body, const char **why)
{
    int l = card_of(s_of(body, "card")), del = !strcmp(path, "/sms/delete");

    if (!strcmp(path, "/sms/clear")) return do_clear(cJSON_GetObjectItem(body, "cards"), why);
    if (l < 0) { *why = "SIM 卡不存在"; return 400; }
    if (!strcmp(path, "/sms/send")) return do_send(l, body, why);
    if (!del && strcmp(path, "/sms/read")) { *why = "不支持此功能"; return 404; }
    return order(l, del, cJSON_GetObjectItem(body, "ids"), why);
}

static void *watch(void *a)
{
    (void)a;
    for (;;) {
        int close_by = mono() - __atomic_load_n(&g_seen, __ATOMIC_SEQ_CST) < 40;
        for (int l = 1; l < 3; l++) {
            pthread_mutex_lock(&B[l].io);
            if (!read_module(l, 0)) (void)clerk(l, 600);
            pthread_mutex_unlock(&B[l].io);
        }
#ifdef LINK_TEST
        if (getenv("LINK_QUICK")) { usleep(1000000); continue; }
#endif
        for (int i = 0; i < (close_by ? 6 : 30); i++) {         /* someone opening the page is not kept waiting */
            sleep(1);
            if (!close_by && mono() - __atomic_load_n(&g_seen, __ATOMIC_SEQ_CST) < 2) break;
        }
    }
    return NULL;
}

void sms_start(void)
{
    pthread_t t;
    pthread_attr_t at;
    __atomic_store_n(&g_seen, mono() - 1000, __ATOMIC_SEQ_CST);
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 192 * 1024);
    (void)pthread_create(&t, &at, watch, NULL);
}
