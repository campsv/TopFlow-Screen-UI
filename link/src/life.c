/* SPDX-License-Identifier: MIT
 * Looks at datad's state four times a minute. The counters are the vendor's own for each link: traffic that the
 * modem's hardware forwards by itself doesn't show up in the system's network statistics. Accounts belong to a
 * card, not to a slot, so each eSIM has its own; of the card number only a checksum is kept. */
#define _GNU_SOURCE
#include "life.h"
#include "cfg.h"
#include "dev.h"
#include "net.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define ACCOUNTS 16
#define CELLS 40
#define EVENTS 80
#define SHARE_PORT 18080
#define LOG_MAX 65536             /* then events.log becomes events.log.1 */
static const char *const ID[LIFE_N] = { "5G", "4G1", "4G2" };
static const char *const CARD[LIFE_N] = { "卡 1", "卡 2", "卡 3" };      /* as people see them */
typedef struct { char key[20], label[32]; long long plan, used; int on, ratio, day, start; time_t seen; } acc_t;
typedef struct { char op[32], band[24]; int line, pci, rsrp, n; long long cid; double mbps; time_t first, last; } cell_t;
typedef struct { time_t t; char text[120]; } ev_t;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static acc_t A[ACCOUNTS];
static cell_t K[CELLS];
static ev_t E[EVENTS];
static int nA, nK, nE, g_dirty, g_fd = -1, g_fd_port;
static struct { char key[20]; long long bytes; long secs; } L[LIFE_N];      /* the counters seen last */
static struct { int up; time_t since; } U[LIFE_N];
static int g_hot = -1, g_cell[LIFE_N] = { -1, -1, -1 };
static char g_file[256], g_log[256];
static life_seed_t g_seed;
static int g_seeded;
static void (*g_ask)(void);
static cJSON *g_status;

static void share_sync(void);

static int quick(void)
{
#ifdef LINK_TEST
    return getenv("LINK_QUICK") != NULL;
#else
    return 0;
#endif
}
static long mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long)t.tv_sec; }
static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }

/* ------------------------------------------------ keeping it */

static void num(cJSON *o, const char *k, double v) { cJSON_AddNumberToObject(o, k, v); }
static double val(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) ? v->valuedouble : cJSON_IsString(v) ? atof(v->valuestring) : 0; }
static void txt(cJSON *o, const char *k, char *out, size_t cap)
{
    cJSON *v = cJSON_GetObjectItem(o, k);
    size_t n = 0;
    out[0] = 0;
    if (!cJSON_IsString(v)) return;
    for (const unsigned char *s = (const unsigned char *)v->valuestring; *s; ) {    /* whole characters only */
        size_t l = *s < 0x80 ? 1 : (*s & 0xE0) == 0xC0 ? 2 : (*s & 0xF0) == 0xE0 ? 3 : (*s & 0xF8) == 0xF0 ? 4 : 0;
        if (!l || strnlen((const char *)s, l) < l) break;
        if (n + l >= cap) break;
        if (*s >= 32) { memcpy(out + n, s, l); n += l; }
        s += l;
    }
    out[n] = 0;
}

static int g_hold;
void life_hold(void) { pthread_mutex_lock(&mu); g_hold = 1; pthread_mutex_unlock(&mu); }
static void write_out(void)             /* mu held */
{
    if (g_hold) return;                 /* a backup is being put back: its file stays */
    char tmp[270], *b;
    cJSON *o = cJSON_CreateObject(), *a;
    FILE *f;
    a = cJSON_AddArrayToObject(o, "accounts");
    for (int i = 0; i < nA; i++) {
        cJSON *q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "key", A[i].key); cJSON_AddStringToObject(q, "label", A[i].label);
        num(q, "plan", (double)A[i].plan); num(q, "used", (double)A[i].used); num(q, "on", A[i].on); num(q, "ratio", A[i].ratio); num(q, "day", A[i].day); num(q, "start", A[i].start); num(q, "seen", (double)A[i].seen);
        cJSON_AddItemToArray(a, q);
    }
    a = cJSON_AddArrayToObject(o, "counters");
    for (int i = 0; i < LIFE_N; i++) { cJSON *q = cJSON_CreateObject(); cJSON_AddStringToObject(q, "key", L[i].key); num(q, "bytes", (double)L[i].bytes); num(q, "secs", (double)L[i].secs); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "cells");
    for (int i = 0; i < nK; i++) {
        cJSON *q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "op", K[i].op); cJSON_AddStringToObject(q, "band", K[i].band);
        num(q, "line", K[i].line); num(q, "pci", K[i].pci); num(q, "cid", (double)K[i].cid); num(q, "rsrp", K[i].rsrp); num(q, "n", K[i].n); num(q, "mbps", K[i].mbps); num(q, "first", (double)K[i].first); num(q, "last", (double)K[i].last);
        cJSON_AddItemToArray(a, q);
    }
    b = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    snprintf(tmp, sizeof tmp, "%s.new", g_file);
    if (b && (f = fopen(tmp, "we"))) {
        int ok = fputs(b, f) >= 0 && !fflush(f) && !fsync(fileno(f));
        if (fclose(f) || !ok || rename(tmp, g_file)) unlink(tmp);
    }
    free(b);
    g_dirty = 0;
}
void life_save(void) { pthread_mutex_lock(&mu); if (g_dirty && g_file[0]) write_out(); pthread_mutex_unlock(&mu); }

static void read_in(void)
{
    size_t cap = 256 * 1024, n;
    char *b = malloc(cap);
    FILE *f = fopen(g_file, "re");
    cJSON *o, *q;
    int i = 0;
    if (!b || !f) { free(b); if (f) fclose(f); return; }
    n = fread(b, 1, cap - 1, f);
    fclose(f);
    b[n] = 0;
    o = cJSON_Parse(b);
    free(b);
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "accounts")) {
        acc_t *a = &A[nA];
        if (nA == ACCOUNTS) break;
        txt(q, "key", a->key, sizeof a->key); txt(q, "label", a->label, sizeof a->label);
        a->plan = (long long)val(q, "plan"); a->used = (long long)val(q, "used"); a->on = val(q, "on") != 0; a->ratio = (int)val(q, "ratio"); a->day = (int)val(q, "day"); a->start = (int)val(q, "start"); a->seen = (time_t)val(q, "seen");
        if (a->ratio < 1 || a->ratio > 100) a->ratio = 80;
        if (a->day < 1 || a->day > 31) a->day = 1;
        if (a->key[0]) nA++;
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "counters")) { if (i == LIFE_N) break; txt(q, "key", L[i].key, sizeof L[i].key); L[i].bytes = (long long)val(q, "bytes"); L[i++].secs = (long)val(q, "secs"); }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "cells")) {
        cell_t *c = &K[nK];
        if (nK == CELLS) break;
        txt(q, "op", c->op, sizeof c->op); txt(q, "band", c->band, sizeof c->band);
        c->line = (int)val(q, "line"); c->pci = (int)val(q, "pci"); c->cid = (long long)val(q, "cid"); c->rsrp = (int)val(q, "rsrp"); c->n = (int)val(q, "n"); c->mbps = val(q, "mbps"); c->first = (time_t)val(q, "first"); c->last = (time_t)val(q, "last");
        if (c->line >= 0 && c->line < LIFE_N) nK++;
    }
    cJSON_Delete(o);
}

/* ------------------------------------------------ the log */

static void log_in(void)                /* the end of the file: one line each, "2026-12-18 09:12:03 what" */
{
    char l[270];
    FILE *f;
    snprintf(l, sizeof l, "%s.1", g_log);
    for (int k = 0; k < 2; k++) {
        if (!(f = fopen(k ? g_log : l, "re"))) continue;
        while (fgets(l, sizeof l, f)) {
            struct tm m = { .tm_isdst = -1 };
            int at = 0;
            l[strcspn(l, "\r\n")] = 0;
            if (sscanf(l, "%d-%d-%d %d:%d:%d %n", &m.tm_year, &m.tm_mon, &m.tm_mday, &m.tm_hour, &m.tm_min, &m.tm_sec, &at) != 6 || !at || !l[at]) continue;
            m.tm_year -= 1900; m.tm_mon--;
            if (nE == EVENTS) { memmove(&E[0], &E[1], sizeof E[0] * (EVENTS - 1)); nE--; }
            E[nE].t = mktime(&m);
            snprintf(E[nE++].text, sizeof E[0].text, "%.119s", l + at);
        }
        fclose(f);
        l[0] = 0;
    }
}
static void note(const char *fmt, va_list a)    /* mu held */
{
    char when[24], old[270];
    struct tm m;
    FILE *f;
    size_t n;
    if (nE == EVENTS) { memmove(&E[0], &E[1], sizeof E[0] * (EVENTS - 1)); nE--; }
    E[nE].t = time(NULL);
    vsnprintf(E[nE].text, sizeof E[0].text, fmt, a);
    n = strlen(E[nE].text);
    if (n == sizeof E[0].text - 1) {    /* cut between characters */
        while (n && ((unsigned char)E[nE].text[n - 1] & 0xC0) == 0x80) n--;
        if (n && (unsigned char)E[nE].text[n - 1] >= 0xC0) n--;
        E[nE].text[n] = 0;
    }
    if (g_log[0] && (f = fopen(g_log, "ae"))) {
        localtime_r(&E[nE].t, &m);
        strftime(when, sizeof when, "%F %T", &m);
        fprintf(f, "%s %s\n", when, E[nE].text);
        n = (size_t)ftell(f);
        fclose(f);
        if (n > LOG_MAX) { snprintf(old, sizeof old, "%s.1", g_log); rename(g_log, old); }
    }
    nE++;
}
void life_note(const char *fmt, ...) { va_list a; va_start(a, fmt); pthread_mutex_lock(&mu); note(fmt, a); pthread_mutex_unlock(&mu); va_end(a); }
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...) { va_list a; va_start(a, fmt); note(fmt, a); va_end(a); }

/* ------------------------------------------------ accounts */

static int period(int day)              /* the day this month's account began, as 20261218 */
{
    static const int D[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    time_t t = time(NULL);
    struct tm m;
    int y, mo, last;
    localtime_r(&t, &m);
    y = m.tm_year + 1900; mo = m.tm_mon;
    last = D[mo] + (mo == 1 && y % 4 == 0 && (y % 100 || y % 400 == 0));
    if (m.tm_mday < (day < last ? day : last)) {
        if (--mo < 0) { mo = 11; y--; }
        last = D[mo] + (mo == 1 && y % 4 == 0 && (y % 100 || y % 400 == 0));
    }
    return y * 10000 + (mo + 1) * 100 + (day < last ? day : last);
}

static void key_of(const char *iccid, int line, char out[20])
{
    uint64_t h = 1469598103934665603ULL;
    char t[48];
    if (strspn(iccid, "0123456789ABCDEFabcdef") < 18) snprintf(t, sizeof t, "line %d", line);
    else snprintf(t, sizeof t, "%.19s", iccid);
    for (const char *s = t; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ULL;
    snprintf(out, 20, "%016llx", (unsigned long long)h);
}

static acc_t *account(const char *key, int line)
{
    acc_t *a;
    int old = 0;
    for (int i = 0; i < nA; i++) if (!strcmp(A[i].key, key)) return &A[i];
    if (nA == ACCOUNTS) {               /* the one not seen for longest makes room */
        for (int i = 1; i < nA; i++) if (A[i].seen < A[old].seen) old = i;
        A[old] = A[--nA];
    }
    a = &A[nA++];
    memset(a, 0, sizeof *a);
    snprintf(a->key, sizeof a->key, "%s", key);
    a->ratio = 80;
    a->day = 1;
    if (!line && g_seeded == 1) {       /* what was kept before there were accounts belongs to the card in use then */
        g_seeded = 2;
        a->plan = g_seed.plan; a->on = g_seed.on; a->used = g_seed.used;
        if (g_seed.ratio) a->ratio = g_seed.ratio;
        if (g_seed.day) a->day = g_seed.day;
    }
    a->start = period(a->day);
    g_dirty = 1;
    return a;
}
void life_seed(const life_seed_t *s) { pthread_mutex_lock(&mu); if (!g_seeded && !nA) { g_seed = *s; g_seeded = 1; } pthread_mutex_unlock(&mu); }

static acc_t *current(int line)
{
    for (int i = 0; line >= 0 && line < LIFE_N && L[line].key[0] && i < nA; i++) if (!strcmp(A[i].key, L[line].key)) return &A[i];
    return NULL;
}

/* After a start the clock can be behind until the network tells the time; judged by it, a month would begin twice and
 * the use be lost. The counters are kept in the file, so nothing is missed by waiting. Ten minutes at most. */
static time_t g_kept_at;
static int clock_behind(void)
{
    static long since = -1;
    if (!g_kept_at) return 0;
    if (since < 0) since = mono();
    if (time(NULL) < g_kept_at && mono() - since < (quick() ? 6 : 600)) return 1;
    g_kept_at = 0;
    return 0;
}

static void count(int line, cJSON *m)
{
    static int blank[LIFE_N], back[LIFE_N];
    cJSON *t = cJSON_GetObjectItem(m, "traffic"), *sim = cJSON_GetObjectItem(m, "sim");
    char ic[40], st[40], key[20], op[32];
    long long now, d;
    long secs;
    acc_t *a;

    txt(sim, "iccid", ic, sizeof ic);
    txt(sim, "state", st, sizeof st);
    if (!cJSON_IsObject(t) || !cJSON_GetObjectItem(t, "rx_bytes") || strstr(st, "absent") || strstr(st, "undetected")) return;
    key_of(ic, line, key);
    now = (long long)(val(t, "rx_bytes") + val(t, "tx_bytes"));
    if (strspn(ic, "0123456789ABCDEFabcdef") >= 18) blank[line] = 0;
    else if (L[line].key[0] && strcmp(L[line].key, key)) {      /* the number cannot be read: not another card. It counts on when the number is back, or without it after a while */
        if (++blank[line] < 40) return;
        snprintf(key, sizeof key, "%.19s", L[line].key);
    }
    secs = (long)val(t, "session_time");
    a = account(key, line);
    txt(cJSON_GetObjectItem(m, "net"), "operator", op, sizeof op);
    if (op[0]) snprintf(a->label, sizeof a->label, "%s", op);
    a->seen = time(NULL);
    back[line] = a->start > period(a->day) ? back[line] + 1 : 0;
    if (back[line] == 40) { a->start = period(a->day); g_dirty = 1; }   /* the clock was ahead once: the use stays */
    if (a->start < period(a->day)) { if (a->start && a->used) say("%s 新月份开始，上月用量 %.1f GB", CARD[line], (double)a->used / 1073741824); a->used = 0; a->start = period(a->day); g_dirty = 1; }
    if (now <= 0 && !strcmp(L[line].key, key)) return;      /* nothing yet, or a look that failed: the next one tells */
    if (L[line].key[0]) {
        int anew = strcmp(L[line].key, key) || secs < L[line].secs || now < L[line].bytes;  /* connected again: the counter began at nothing */
        d = anew ? now : now - L[line].bytes;
        if (d > 0) {
            long long was = a->used;
            a->used += d;
            g_dirty = 1;
            if (a->on && a->plan > 0) {
                if (was < a->plan && a->used >= a->plan) say("%s 本期流量已用尽", CARD[line]);
                else if (was * 100 < a->plan * a->ratio && a->used * 100 >= a->plan * a->ratio) say("%s 流量已使用 %d%%", CARD[line], a->ratio);
            }
        }
    }
    snprintf(L[line].key, sizeof L[line].key, "%s", key);
    L[line].bytes = now;
    L[line].secs = secs;
}

#define WITH(line) pthread_mutex_lock(&mu); acc_t *a = current(line); if (!a) { pthread_mutex_unlock(&mu); *why = "未读取到 SIM 卡"; return 409; }
#define DONE g_dirty = 1; write_out(); pthread_mutex_unlock(&mu); return 0
#define SANE(b) if ((b) < 0 || (b) > 109951162777600LL) { *why = "流量数值无效"; return 400; }
int life_plan(int line, long long bytes, int on, int ratio, const char **why)
{
    SANE(bytes)
    if (on && !bytes) { *why = "流量数值无效"; return 400; }
    WITH(line)
    a->plan = bytes;
    a->on = on;
    if (ratio >= 1 && ratio <= 100) a->ratio = ratio;
    DONE;
}
int life_used(int line, long long bytes, const char **why) { SANE(bytes) WITH(line) a->used = bytes; DONE; }
int life_day(int line, int day, const char **why)
{
    if (day < 1 || day > 31) { *why = "日期无效"; return 400; }
    WITH(line)
    a->day = day;
    a->start = period(day);             /* the use so far stays until that day comes */
    DONE;
}

/* ------------------------------------------------ masts */

static void mast(int line, cJSON *m, cJSON *net)
{
    cJSON *n = cJSON_GetObjectItem(m, "net"), *t = cJSON_GetObjectItem(m, "traffic");
    int nr = val(n, "nr_rsrp") < 0, rsrp = (int)val(n, nr ? "nr_rsrp" : "lte_rsrp"), pci = (int)val(n, nr ? "nr_pci" : "lte_pci"), i;
    long long cid = (long long)val(n, nr && val(n, "nr_cell_id") > 0 ? "nr_cell_id" : "cell_id");
    double v = val(t, "rx_speed") * 8 / 1e6;
    char band[24], op[32];
    time_t now = time(NULL);

    g_cell[line] = -1;
    if (rsrp >= 0 || rsrp < -150 || pci <= 0) return;
    if (nr && !line) { char b[20]; txt(net, "nr_band", b, sizeof b); snprintf(band, sizeof band, "%s", b[0] ? b : "5G"); }
    else { char b[20]; txt(n, "band", b, sizeof b); snprintf(band, sizeof band, "%s%s", strstr(b, "BAND ") ? "B" : "", strstr(b, "BAND ") ? strstr(b, "BAND ") + 5 : b); }
    txt(n, "operator", op, sizeof op);
    for (i = 0; i < nK; i++) if (K[i].line == line && K[i].pci == pci && K[i].cid == cid && !strcmp(K[i].band, band)) break;
    if (i == nK) {
        if (nK == CELLS) { int o = 0; for (int k = 1; k < nK; k++) if (K[k].last < K[o].last) o = k; i = o; } else nK++;
        memset(&K[i], 0, sizeof K[i]);
        K[i].line = line; K[i].pci = pci; K[i].cid = cid; K[i].first = now; K[i].rsrp = rsrp;
        snprintf(K[i].band, sizeof K[i].band, "%s", band);
        g_dirty = 1;
    }
    if (op[0]) snprintf(K[i].op, sizeof K[i].op, "%s", op);
    if (rsrp > K[i].rsrp) K[i].rsrp = rsrp;
    if (v > K[i].mbps) K[i].mbps = v;
    K[i].last = now;
    K[i].n++;
    g_cell[line] = i;
}
void life_speed(int line, double mbps)
{
    pthread_mutex_lock(&mu);
    if (line >= 0 && line < LIFE_N && g_cell[line] >= 0 && mbps > K[g_cell[line]].mbps) { K[g_cell[line]].mbps = mbps; g_dirty = 1; }
    pthread_mutex_unlock(&mu);
}

/* ------------------------------------------------ looking */

static void ups(int line, cJSON *m)
{
    char s[40];
    int up;
    time_t now = mono();                /* the clock may be put right in between */
    txt(cJSON_GetObjectItem(m, "wwan"), "status", s, sizeof s);
    if (!s[0]) return;
    up = strstr(s, "connected") && !strstr(s, "disconnected") ? 1 : 2;
    if (U[line].up && U[line].up != up) {
        long d = (long)(now - U[line].since);
        if (up == 2) say("%s 已断开", CARD[line]);
        else if (d < 120) say("%s 已恢复，中断 %ld 秒", CARD[line], d);
        else say("%s 已恢复，中断 %ld 分钟", CARD[line], d / 60);
    }
    if (U[line].up != up) U[line].since = now;
    U[line].up = up;
}

static cJSON *brief(cJSON *s)           /* for other devices at home: no numbers of cards or phones, no messages, no names of clients */
{
    cJSON *o = cJSON_CreateObject(), *a, *m, *t = cJSON_GetObjectItem(s, "traffic"), *b = cJSON_GetObjectItem(s, "battery");
    char v[40];
    int i = 0;
    num(o, "ts", (double)time(NULL));
    a = cJSON_AddArrayToObject(o, "links");
    cJSON_ArrayForEach(m, cJSON_GetObjectItem(s, "modems")) {
        cJSON *q = cJSON_CreateObject(), *n = cJSON_GetObjectItem(m, "net"), *mt = cJSON_GetObjectItem(m, "traffic");
        if (i == LIFE_N) { cJSON_Delete(q); break; }
        cJSON_AddStringToObject(q, "id", ID[i]);
        cJSON_AddBoolToObject(q, "online", U[i].up == 1);
        txt(n, "operator", v, sizeof v); cJSON_AddStringToObject(q, "operator", v);
        txt(n, "type", v, sizeof v); cJSON_AddStringToObject(q, "type", v);
        num(q, "rsrp", val(n, "nr_rsrp") < 0 ? val(n, "nr_rsrp") : val(n, "lte_rsrp"));
        num(q, "rx_bytes_per_second", val(mt, "rx_speed")); num(q, "tx_bytes_per_second", val(mt, "tx_speed"));
        { acc_t *ac = current(i); if (ac) { num(q, "month_used_bytes", (double)ac->used); num(q, "month_plan_bytes", (double)ac->plan); } }
        cJSON_AddItemToArray(a, q);
        i++;
    }
    num(o, "rx_bytes_per_second", val(t, "rx_speed"));
    num(o, "tx_bytes_per_second", val(t, "tx_speed"));
    num(o, "battery_percent", val(b, "percent"));
    cJSON_AddBoolToObject(o, "charging", val(b, "charger_connect") != 0);
    num(o, "cpu_celsius", val(cJSON_GetObjectItem(s, "thermal"), "cpu_celsius"));
    num(o, "clients", val(cJSON_GetObjectItem(s, "clients"), "total"));
    num(o, "uptime_seconds", val(cJSON_GetObjectItem(s, "system"), "uptime"));
    return o;
}

static void look(void)
{
    size_t cap = 512 * 1024;
    char *b = malloc(cap);
    cJSON *s, *m, *p;
    int i = 0, behind = clock_behind();
    if (!b) return;
    s = local_http(9460, "GET", "/state", NULL, NULL, b, cap, 8000) == 200 ? cJSON_Parse(b) : NULL;
    explicit_bzero(b, cap);
    free(b);
    if (!s) return;
    dev_state_fix(s);
    if (!nA && !g_seeded && g_ask) g_ask();     /* only this thread opens accounts */
    pthread_mutex_lock(&mu);
    cJSON_ArrayForEach(m, cJSON_GetObjectItem(s, "modems")) {
        if (i == LIFE_N) break;
        ups(i, m);
        if (!behind) count(i, m);
        mast(i, m, cJSON_GetObjectItem(s, "net"));
        i++;
    }
    p = cJSON_GetObjectItem(cJSON_GetObjectItem(s, "thermal"), "protection");
    if (cJSON_IsObject(p)) {
        int l = (int)val(p, "level");
        if (g_hot >= 0 && l != g_hot) say(l == 0 ? "温度已恢复正常" : l >= 3 ? "设备过热，已停止联网" : "设备过热，已限速");
        g_hot = l;
    }
    cJSON_Delete(g_status);
    g_status = brief(s);
    pthread_mutex_unlock(&mu);
    cJSON_Delete(s);
}

static void *watcher(void *a)
{
    (void)a;
    for (int k = 0; ; k++) {
        share_sync();
        look();
        if (k % (quick() ? 2 : 40) == 0) life_save();       /* every ten minutes: the flash wears */
        nap(quick() ? 300 : 15000);
    }
    return NULL;
}

/* ------------------------------------------------ the page for other devices at home */

static void *share(void *arg)
{
    int s = (int)(intptr_t)arg;
    for (;;) {
        struct sockaddr_in a;
        socklen_t l = sizeof a;
        struct timeval tv = { 3, 0 };
        char b[1024], *t = NULL, h[220];
        ssize_t n;
        int c = accept4(s, (struct sockaddr *)&a, &l, SOCK_CLOEXEC), ok;
        uint32_t ip;
        if (c < 0) { if (errno == EMFILE || errno == ENFILE || errno == EINTR || errno == ECONNABORTED) { nap(100); continue; } break; }
        ip = ntohl(a.sin_addr.s_addr);
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        if (ip >> 24 != 127 && !near_by(c, ip)) { close(c); continue; }
        n = recv(c, b, sizeof b - 1, 0);
        b[n > 0 ? n : 0] = 0;
        ok = !strncmp(b, "GET /api/status ", 16);
        if (ok) { cJSON *o = life_status(); t = cJSON_PrintUnformatted(o); cJSON_Delete(o); }
        n = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: application/json; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", ok ? "200 OK" : "404 Not Found", t ? strlen(t) : 0);
        if (send(c, h, (size_t)n, MSG_NOSIGNAL) == n && t) (void)!send(c, t, strlen(t), MSG_NOSIGNAL);
        free(t);
        close(c);
    }
    close(s);
    return NULL;
}
static int share_set(int on, int port)  /* mu held */
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_ANY) };
    int one = 1, s;
    pthread_t t;
#ifdef LINK_TEST
    if (getenv("LINK_SHARE_PORT")) a.sin_port = htons((uint16_t)atoi(getenv("LINK_SHARE_PORT")));
#endif
    if (g_fd >= 0 && (!on || g_fd_port != port)) { shutdown(g_fd, SHUT_RDWR); g_fd = -1; nap(50); }
    if (!on || g_fd >= 0) return 0;
    s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 8) < 0 || pthread_create(&t, NULL, share, (void *)(intptr_t)s)) { close(s); return -1; }
    pthread_detach(t);
    g_fd = s;
    g_fd_port = port;
    return 0;
}
static void share_want(int *on, int *port)
{
    cJSON *c = cfg_get("status_api");
    *on = cJSON_IsTrue(cJSON_GetObjectItem(c, "on"));
    *port = (int)val(c, "port");
    if (*port < 1024 || *port > 65535) *port = SHARE_PORT;
    cJSON_Delete(c);
}
int life_share(int on)
{
    int was, port, e;
    cJSON *c;
    share_want(&was, &port);
    pthread_mutex_lock(&mu);
    e = share_set(on, port);
    pthread_mutex_unlock(&mu);
    if (e) return e;
    c = cJSON_CreateObject();
    cJSON_AddBoolToObject(c, "on", on);
    num(c, "port", port);
    return cfg_put("status_api", c);
}
static void share_sync(void)            /* also after config.json was edited by hand */
{
    int on, port;
    share_want(&on, &port);
    pthread_mutex_lock(&mu);
    (void)share_set(on, port);
    pthread_mutex_unlock(&mu);
}
cJSON *life_status(void)
{
    cJSON *o;
    pthread_mutex_lock(&mu);
    o = g_status ? cJSON_Duplicate(g_status, 1) : cJSON_CreateObject();
    pthread_mutex_unlock(&mu);
    return o;
}

/* ------------------------------------------------ answers */

void life_add(cJSON *o)
{
    cJSON *a = cJSON_AddArrayToObject(o, "accounts"), *q;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < LIFE_N; i++) {
        acc_t *c = current(i);
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        cJSON_AddStringToObject(q, "id", ID[i]);
        cJSON_AddBoolToObject(q, "known", c != NULL);
        if (!c) continue;
        cJSON_AddStringToObject(q, "label", c->label);
        num(q, "plan", (double)c->plan); num(q, "used", (double)c->used); cJSON_AddBoolToObject(q, "on", c->on); num(q, "ratio", c->ratio); num(q, "day", c->day);
    }
    cJSON_AddBoolToObject(o, "share", g_fd >= 0);
    num(o, "share_port", g_fd >= 0 ? g_fd_port : SHARE_PORT);
    num(o, "log_count", nE);
    num(o, "log_at", nE ? (double)E[nE - 1].t : 0);
    pthread_mutex_unlock(&mu);
}

cJSON *life_log(void)
{
    cJSON *o = cJSON_CreateObject(), *a, *q;
    char at[CELLS] = { 0 };
    pthread_mutex_lock(&mu);
    cJSON_AddBoolToObject(o, "ok", 1);
    a = cJSON_AddArrayToObject(o, "log");
    for (int i = nE - 1; i >= 0; i--) { q = cJSON_CreateObject(); num(q, "t", (double)E[i].t); cJSON_AddStringToObject(q, "text", E[i].text); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "cells");
    for (int k = 0; k < nK; k++) {      /* the newest first */
        int b = -1;
        for (int i = 0; i < nK; i++) if (!at[i] && (b < 0 || K[i].last > K[b].last)) b = i;
        at[b] = 1;
        q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "line", ID[K[b].line]); cJSON_AddStringToObject(q, "op", K[b].op); cJSON_AddStringToObject(q, "band", K[b].band);
        num(q, "pci", K[b].pci); num(q, "cid", (double)K[b].cid); num(q, "rsrp", K[b].rsrp); num(q, "mbps", (double)(long)(K[b].mbps * 10 + .5) / 10); num(q, "first", (double)K[b].first); num(q, "last", (double)K[b].last);
        cJSON_AddBoolToObject(q, "now", g_cell[K[b].line] == b);
        cJSON_AddItemToArray(a, q);
    }
    pthread_mutex_unlock(&mu);
    return o;
}
void life_clear(int what)
{
    pthread_mutex_lock(&mu);
    if (what == 1) { char old[270]; nE = 0; snprintf(old, sizeof old, "%s.1", g_log); unlink(old); unlink(g_log); }
    else { nK = 0; for (int i = 0; i < LIFE_N; i++) g_cell[i] = -1; }
    g_dirty = 1;
    write_out();
    pthread_mutex_unlock(&mu);
}

void life_start(const char *dir, void (*seed)(void))
{
    pthread_t t;
    g_ask = seed;
    snprintf(g_file, sizeof g_file, "%s/ledger.json", dir);
    snprintf(g_log, sizeof g_log, "%s/logs", dir);
    (void)mkdir(g_log, 0755);
    snprintf(g_log, sizeof g_log, "%s/logs/events.log", dir);
    { struct stat st; if (!stat(g_file, &st)) g_kept_at = st.st_mtime; }
    pthread_mutex_lock(&mu);
    read_in();
    log_in();
    pthread_mutex_unlock(&mu);
    if (!pthread_create(&t, NULL, watcher, NULL)) pthread_detach(t);
}

int life_month(int line, long long *used, long long *plan, int *day)
{
    acc_t *a;
    int r = -1;
    pthread_mutex_lock(&mu);
    if ((a = current(line))) { *used = a->used; *plan = a->plan; *day = a->day; r = 0; }
    pthread_mutex_unlock(&mu);
    return r;
}
