/* SPDX-License-Identifier: MIT
 * Cards 2 and 3 sit in 4G modules of their own. The vendor's services search for networks on card 1 only and keep a
 * single APN for each module, so both are done here on the module itself, in two ways:
 *   - its web server (goahead, /goform/...), as the vendor's own pages for such modules do: SCAN_NETWORK, SET_NETWORK,
 *     APN_PROC_EX. It passes the order on to other programs of the module, which are not always running
 *   - its AT port: AT+COPS (3GPP TS 27.007). Used when the first way leads nowhere, and to read back what is true
 * The APNs are kept here, in apn.json; the module gets the one in use. */
#define _GNU_SOURCE
#include "modnet.h"
#include "sms.h"
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char *const CARD[3] = { "5G", "4G1", "4G2" };
static const int SLOT[3] = { 1, 201, 101 };             /* the vendor's numbers for zwrt_apn_object */
#define MAX_APN 12
#define SLOTS 20                                        /* APN_config0 to 19 on the module */
#define OURS "TopFlow"

static modnet_t W;
static char g_file[256];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;  /* apn.json and the trace */
static cJSON *K;                                        /* what apn.json holds */

static struct { char line[30][200]; int n; } T[3];      /* the last orders and what came back */
static void trace(int l, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void trace(int l, const char *fmt, ...)
{
    va_list a;
    char t[20];
    time_t now = time(NULL);
    struct tm tm;
    char *p;
    localtime_r(&now, &tm);
    strftime(t, sizeof t, "%m-%d %H:%M:%S", &tm);
    pthread_mutex_lock(&mu);
    p = T[l].line[T[l].n++ % 30];
    snprintf(p, 200, "%s ", t);
    va_start(a, fmt);
    vsnprintf(p + strlen(p), 200 - strlen(p), fmt, a);
    va_end(a);
    for (; *p; p++) if (*p == '\r' || *p == '\n') *p = ' ';
    pthread_mutex_unlock(&mu);
}

static void get(cJSON *o, const char *k, char *out, size_t cap)
{
    cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    out[0] = 0;
    if (cJSON_IsString(v)) snprintf(out, cap, "%s", v->valuestring);
    else if (cJSON_IsNumber(v)) snprintf(out, cap, "%.0f", v->valuedouble);
}
static int ask1(int l, const char *cmd, char *out, size_t cap)          /* one value; 0 when the module did not answer */
{
    char q[80];
    cJSON *o;
    snprintf(q, sizeof q, "cmd=%s", cmd);
    o = module_ask(l, q, 5000);
    get(o, cmd, out, cap);
    cJSON_Delete(o);
    return o != NULL;
}
static int order(int l, const char *form, const char *shown)
{
    int r = module_tell(l, form);
    trace(l, "%s: %s", shown, r == 1 ? "success" : r ? "no answer" : "failure");
    return r;
}
static int at(int l, const char *cmd, char *out, size_t cap, int s)
{
    int r = W.at(l, cmd, out, cap, s);
    trace(l, "%s: %d %.120s", cmd, r, out);
    return r;
}

/* ------------------------------------------------ which network */

/* AT+COPS? -> +COPS: <mode>[,<format>,"<operator>"[,<act>]]. 1 read; on: there is an operator, so it is registered */
static int cops(int l, int *mode, int *on, char *op, size_t cap)
{
    char o[300];
    const char *p, *q, *e;
    *mode = -1; *on = 0;
    if (op) op[0] = 0;
    if (W.at(l, "AT+COPS?", o, sizeof o, 15) != 1 || !(p = strstr(o, "+COPS:")) || !isdigit((unsigned char)*(p += 6 + strspn(p + 6, " ")))) return 0;
    *mode = atoi(p);
    if ((q = strchr(p, '"')) && (e = strchr(q + 1, '"')) && e > q + 1) { *on = 1; if (op) snprintf(op, cap, "%.*s", (int)(e - q - 1), q + 1); }
    return 1;
}
int mod_manual(int l)
{
    int m, on;
    char s[40];
    if (cops(l, &m, &on, NULL, 0) && (m == 0 || m == 1 || m == 4)) return m != 0;
    if (!ask1(l, "net_select_mode", s, sizeof s) || !s[0]) return -1;
    return !strncasecmp(s, "manual", 6);
}
int mod_registered(int l)
{
    int m, on;
    char s[40];
    if (cops(l, &m, &on, NULL, 0)) return on;
    if (!ask1(l, "network_type", s, sizeof s) || !s[0]) return -1;
    return !strcasestr(s, "no") && !strcasestr(s, "limit");
}
int mod_sim(int l)
{
    char o[200];
    int r = W.at(l, "AT+CPIN?", o, sizeof o, 10);
    if (r == 1) return 1;
    return r == 0 && (strstr(o, "NOT INSERTED") || strstr(o, "CME ERROR: 10") || strstr(o, "not inserted")) ? 0 : -1;
}

/* +COPS: (2,"CHINA MOBILE","CMCC","46000",7),(3,...),,(0-4),(0-2) -> as the web server writes it: "2,CHINA MOBILE,46000,7;" */
static int from_cops(const char *s, char *out, size_t cap)
{
    int n = 0;
    out[0] = 0;
    for (s = strstr(s, "+COPS:"); s && (s = strchr(s, '(')); s++) {
        char f[3][64] = { "" }, one[100];
        const char *e = s + 1, *p = s + 1;
        int k, state = isdigit((unsigned char)*p) ? atoi(p) : 0, act = 0;
        if (!(p = strchr(p, ',')) || p[1] != '"') continue;     /* the lists of modes at the end */
        for (k = 0, p++; k < 3 && *p; k++) {
            size_t m = 0;
            if (*p == '"') { for (p++; *p && *p != '"'; p++) if (m + 1 < sizeof f[0] && *p != ',' && *p != ';') f[k][m++] = *p; if (*p) p++; }
            f[k][m] = 0;
            if (*p == ',') p++; else { k++; break; }
        }
        e = p;
        if (isdigit((unsigned char)*e)) act = atoi(e);
        if (k < 3 || !f[2][0]) continue;
        snprintf(one, sizeof one, "%d,%.50s,%.7s,%d;", state, f[0][0] ? f[0] : f[1], f[2], act);
        if (strlen(out) + strlen(one) < cap) { strcat(out, one); n++; }
    }
    return n;
}

static time_t clk(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }    /* limits go by the clock: a busy module answers slowly */
int mod_scan(int l, char *list, size_t cap)
{
    char s[60] = "", *was = calloc(1, 4096), *big;
    int busy = 0, i, max = W.secs(150) < 100 ? 60 : 110, r;

    time_t end = clk() + (W.secs(150) < 100 ? 8 : 165);

    if (!was) return 2;
    list[0] = 0;
    W.step(5, "正在搜索，约 1 至 3 分钟，期间此卡断网");
    (void)ask1(l, "m_netselect_contents", was, 4096);
    if (order(l, "goformId=SCAN_NETWORK", "SCAN_NETWORK") == 1) {
        for (i = 0; i < max; i++) {
            if (clk() >= end) { i = max; break; }
            W.beat();
            W.step(5 + i * 60 / max, "正在搜索，约 1 至 3 分钟，期间此卡断网");
            if (!ask1(l, "m_netselect_status", s, sizeof s)) continue;
            if (strcasestr(s, "fail") || !strcasecmp(s, "error")) break;
            if (strcasestr(s, "ing")) { busy = 1; continue; }
            if (busy || i >= 6) break;                  /* right after the start it still shows the last search */
        }
        trace(l, "m_netselect_status %s, %d", s, i);
        if (busy && i < max && !strcasestr(s, "fail") && strcasecmp(s, "error")) {
            (void)ask1(l, "m_netselect_contents", list, cap);
            trace(l, "m_netselect_contents %.150s", list);
        }
        if (!busy && i < max && was[0] == 0) {          /* too quick to be seen at work, but there is a list where none was */
            (void)ask1(l, "m_netselect_contents", list, cap);
            trace(l, "m_netselect_contents %.150s", list);
        }
    }
    free(was);
    if (strchr(list, ',')) return 0;
    if (!(big = malloc(8192))) return 2;
    W.step(68, "正在使用另一种方式搜索，最长 3 分钟");
    r = at(l, "AT+COPS=?", big, 8192, 190);
    i = r == 1 ? from_cops(big, list, cap) : 0;
    free(big);
    return i ? 0 : r == 1 ? 3 : r ? 1 : 2;
}

static int chosen(int l, const char *plmn)      /* the module says it is on this network, by hand; -1 its AT port does not answer */
{
    int m, on;
    char op[64];
    if (!cops(l, &m, &on, op, sizeof op)) return -1;
    if (!on || (m != 1 && m != 4)) return 0;
    return strspn(op, "0123456789") != strlen(op) || !strcmp(op, plmn);         /* written as a name: taken for it */
}
int mod_register(int l, const char *plmn, const char *rat, const char *sub)
{
    char f[160], s0[60] = "", s[60] = "", o[300];
    int changed = 0, r = -1;
    time_t end = clk() + (W.secs(90) < 60 ? 8 : 60);

    (void)ask1(l, "m_netselect_result", s0, sizeof s0);
    snprintf(f, sizeof f, "goformId=SET_NETWORK&NetworkNumber=%s&Rat=%s%s%s", plmn, rat, sub[0] ? "&nSubrat=" : "", sub);
    W.step(15, "正在注册网络，最长 3 分钟");
    if (order(l, f, f + 9) == 1) {
        for (int i = 0; i < 40 && clk() < end; i++) {
            W.beat();
            W.step(15 + i, "正在注册网络，最长 3 分钟");
            (void)ask1(l, "m_netselect_result", s, sizeof s);
            if (strcmp(s, s0)) changed = 1;
            if (strcasestr(s, "fail") && changed) { r = 0; break; }
            if (strcasestr(s, "success") && changed && chosen(l, plmn)) { r = 1; break; }
            if (i >= 6 && i % 3 == 0 && !strcasestr(s, "ing") && chosen(l, plmn) == 1) { r = 1; break; }
            if (!changed && i >= 20) break;             /* nobody there to do it */
        }
        trace(l, "m_netselect_result %s", s);
        if (r != 1 && chosen(l, plmn) == 1) r = 1;
    }
    if (r == 1) return 1;
    W.step(58, "正在使用另一种方式注册");
    snprintf(f, sizeof f, "AT+COPS=1,2,\"%s\",%s", plmn, rat);
    if ((r = at(l, f, o, sizeof o, 120)) == 0 && !strstr(o, "CME ERROR: 3")) {  /* some take it only without the technology */
        snprintf(f, sizeof f, "AT+COPS=1,2,\"%s\"", plmn);
        r = at(l, f, o, sizeof o, 120);
    }
    for (int i = 0; i < 8; i++) { if (chosen(l, plmn) == 1) return 1; if (r != 1) break; W.beat(); }
    return r < 0 ? -1 : 0;
}

int mod_auto(int l)
{
    char s[40], f[100], o[200];
    int m, on;
    if (cops(l, &m, &on, NULL, 0) && m == 0 && on) {
        if (!ask1(l, "net_select_mode", s, sizeof s) || strncasecmp(s, "manual", 6)) return 0;
    }
    /* the vendor's page goes back to automatic by setting the present mode again, which its settings then remember */
    if (ask1(l, "net_select", s, sizeof s) && s[0] && strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == strlen(s)) {
        snprintf(f, sizeof f, "goformId=SET_BEARER_PREFERENCE&BearerPreference=%s", s);
        (void)order(l, f, f + 9);
        for (int i = 0; i < 5; i++) { W.beat(); if (cops(l, &m, &on, NULL, 0) && m == 0) return 0; }
    }
    (void)at(l, "AT+COPS=0", o, sizeof o, 90);
    for (int i = 0; i < 5; i++) { if (cops(l, &m, &on, NULL, 0) && m == 0) return 0; W.beat(); }
    return mod_manual(l);
}
void mod_dial(int l) { (void)order(l, "goformId=CONNECT_NETWORK&notCallback=true", "CONNECT_NETWORK"); }

/* ------------------------------------------------ the APNs */

static void keep(void)          /* mu is held */
{
    char tmp[270], *b = cJSON_PrintUnformatted(K);
    FILE *f;
    int fine;
    snprintf(tmp, sizeof tmp, "%s.new", g_file);
    if (b && (f = fopen(tmp, "we"))) {
        (void)fchmod(fileno(f), 0600);                  /* it holds passwords */
        fine = fputs(b, f) >= 0 && !fflush(f) && !fsync(fileno(f));
        if (fclose(f) || !fine || rename(tmp, g_file)) unlink(tmp);
    }
    free(b);
}
static cJSON *box(int l)        /* {"on": id, "live": the one the module has, "list": [...]}. mu is held */
{
    cJSON *b = cJSON_GetObjectItemCaseSensitive(K, CARD[l]);
    if (!cJSON_IsObject(b)) { cJSON_DeleteItemFromObjectCaseSensitive(K, CARD[l]); b = cJSON_AddObjectToObject(K, CARD[l]); }
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(b, "list"))) { cJSON_DeleteItemFromObjectCaseSensitive(b, "list"); cJSON_AddArrayToObject(b, "list"); }
    return b;
}
static cJSON *list_of(int l) { return cJSON_GetObjectItemCaseSensitive(box(l), "list"); }
static void put(cJSON *o, const char *k, const char *v) { cJSON_DeleteItemFromObjectCaseSensitive(o, k); cJSON_AddStringToObject(o, k, v); }

static void from_json(cJSON *o, apn_t *p)
{
    char a[8];
    memset(p, 0, sizeof *p);
    get(o, "id", p->id, sizeof p->id); get(o, "name", p->name, sizeof p->name); get(o, "apn", p->apn, sizeof p->apn);
    get(o, "user", p->user, sizeof p->user); get(o, "pass", p->pass, sizeof p->pass); get(o, "auth", a, sizeof a);
    p->auth = atoi(a) == 1 || atoi(a) == 2 ? atoi(a) : 0;
}
static cJSON *to_json(const apn_t *p)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "id", p->id); cJSON_AddStringToObject(o, "name", p->name); cJSON_AddStringToObject(o, "apn", p->apn);
    cJSON_AddStringToObject(o, "user", p->user); cJSON_AddStringToObject(o, "pass", p->pass); cJSON_AddNumberToObject(o, "auth", p->auth);
    return o;
}
static cJSON *entry(int l, const char *id)              /* mu is held */
{
    cJSON *i;
    char t[12];
    cJSON_ArrayForEach(i, list_of(l)) { get(i, "id", t, sizeof t); if (!strcmp(t, id)) return i; }
    return NULL;
}
static void new_id(int l, char *id, size_t cap) { for (int n = 1; ; n++) { snprintf(id, cap, "a%d", n); if (!entry(l, id)) return; } }
static int apn_ok(const char *s) { return s[0] && strlen(s) <= 64 && strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == strlen(s); }

/* The vendor's own store: its mode (0 automatic, 1 by hand, -1 unknown), and the entry it uses by hand or its first one */
static int vendor_apn(int l, char *id, size_t icap, apn_t *p)
{
    char a[40], m[8], on[68], t[68];
    cJSON *own, *r, *i, *hit = NULL, *list;
    snprintf(a, sizeof a, "{\"slotId\":%d}", SLOT[l]);
    r = W.ubus(&own, "zwrt_apn_object", "get_apn_mode", a);
    get(r, "apn_mode", m, sizeof m);
    cJSON_Delete(own);
    if (!m[0]) return -1;
    if (!id) return atoi(m) == 1;
    id[0] = 0;
    r = W.ubus(&own, "zwrt_apn_object", "get_enabled_manu_apn_id", a);
    get(r, "profileId", on, sizeof on);
    cJSON_Delete(own);
    r = W.ubus(&own, "zwrt_apn_object", "getManuApnList", a);
    list = cJSON_GetObjectItemCaseSensitive(r, "apnListArray");
    cJSON_ArrayForEach(i, list) { get(i, "profileId", t, sizeof t); if (t[0] && (!hit || !strcmp(t, on))) hit = i; }
    if (hit) {
        get(hit, "profileId", id, icap);
        if (p) {
            memset(p, 0, sizeof *p);
            get(hit, "profilename", p->name, sizeof p->name); get(hit, "wanapn", p->apn, sizeof p->apn);
            get(hit, "username", p->user, sizeof p->user); if (!p->user[0]) get(hit, "ppp_username", p->user, sizeof p->user);
            get(hit, "password", p->pass, sizeof p->pass); if (!p->pass[0]) get(hit, "ppp_passwd", p->pass, sizeof p->pass);
            if (p->user[0]) p->auth = 1; else p->pass[0] = 0;
        }
    }
    cJSON_Delete(own);
    return atoi(m) == 1;
}

/* The first time: the vendor's own entry becomes the first of the list */
static void seed(int l)
{
    char id[68];
    apn_t p;
    int m, done;
    pthread_mutex_lock(&mu);
    done = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(box(l), "seeded"));
    pthread_mutex_unlock(&mu);
    if (done || (m = vendor_apn(l, id, sizeof id, &p)) < 0) return;
    pthread_mutex_lock(&mu);
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(box(l), "seeded"))) {
        if (id[0] && apn_ok(p.apn)) {
            new_id(l, p.id, sizeof p.id);
            if (!p.name[0] || !strcasecmp(p.name, "default")) snprintf(p.name, sizeof p.name, "%.47s", p.apn);
            cJSON_AddItemToArray(list_of(l), to_json(&p));
            if (m == 1) {               /* "set" is missing: it was not given from here */
                put(box(l), "on", p.id); cJSON_DeleteItemFromObjectCaseSensitive(box(l), "live"); cJSON_AddItemToObject(box(l), "live", to_json(&p));
            }
        }
        cJSON_AddBoolToObject(box(l), "seeded", 1);
        keep();
    }
    pthread_mutex_unlock(&mu);
}

/* What the module uses: 0 when it does not say */
static int in_module(int l, char *mode, size_t mc, char *apn, size_t ac, char *user, size_t uc)
{
    cJSON *o = module_ask(l, "multi_data=1&cmd=apn_mode,wan_apn,ppp_username", 5000);
    get(o, "apn_mode", mode, mc); get(o, "wan_apn", apn, ac); get(o, "ppp_username", user, uc);
    cJSON_Delete(o);
    return o != NULL;
}

/* An older App, or the vendor's page, went back to automatic: that counts */
static void heed_vendor(int l)
{
    char on[12];
    int by_vendor;
    pthread_mutex_lock(&mu);
    get(box(l), "on", on, sizeof on);
    by_vendor = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(box(l), "vendor"));
    pthread_mutex_unlock(&mu);
    if (!on[0] || !by_vendor || vendor_apn(l, NULL, 0, NULL) != 0) return;
    pthread_mutex_lock(&mu);
    put(box(l), "on", "");
    cJSON_DeleteItemFromObjectCaseSensitive(box(l), "live");
    keep();
    pthread_mutex_unlock(&mu);
}

cJSON *apn_state(int l)
{
    cJSON *o = cJSON_CreateObject(), *a, *i;
    char mode[16], apn[68], user[68], on[12];
    int said;
    seed(l);
    heed_vendor(l);
    said = in_module(l, mode, sizeof mode, apn, sizeof apn, user, sizeof user);
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddStringToObject(o, "card", CARD[l]);
    cJSON_AddBoolToObject(o, "answers", said);
    cJSON_AddStringToObject(o, "now", apn);
    pthread_mutex_lock(&mu);
    get(box(l), "on", on, sizeof on);
    cJSON_AddStringToObject(o, "on", on);
    cJSON_AddNumberToObject(o, "max", MAX_APN);
    a = cJSON_AddArrayToObject(o, "list");
    cJSON_ArrayForEach(i, list_of(l)) {
        apn_t p;
        cJSON *x = cJSON_CreateObject();
        from_json(i, &p);
        cJSON_AddStringToObject(x, "id", p.id); cJSON_AddStringToObject(x, "name", p.name); cJSON_AddStringToObject(x, "apn", p.apn);
        cJSON_AddStringToObject(x, "user", p.user); cJSON_AddBoolToObject(x, "has_pass", p.pass[0] != 0); cJSON_AddNumberToObject(x, "auth", p.auth);
        explicit_bzero(&p, sizeof p);
        cJSON_AddItemToArray(a, x);
    }
    pthread_mutex_unlock(&mu);
    return o;
}

static int line_ok(const char *s) { for (; *s; s++) if ((unsigned char)*s < 32 || *s == 127) return 0; return 1; }
static int secret_ok(const char *s) { if (strlen(s) > 64 || strstr(s, "($)")) return 0; for (; *s; s++) if (*s <= 32 || *s > 126) return 0; return 1; }
int apn_save(int l, cJSON *body, int *in_use, const char **why)
{
    cJSON *v, *e;
    const char *id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body, "id")), *s;
    char on[12];
    apn_t p;

    *in_use = 0;
    seed(l);
    memset(&p, 0, sizeof p);
    pthread_mutex_lock(&mu);
    if (id && id[0]) {
        if (!(e = entry(l, id))) { pthread_mutex_unlock(&mu); *why = "此 APN 不存在"; return 404; }
        from_json(e, &p);
    }
    pthread_mutex_unlock(&mu);
#define TAKE(k, to, good, msg) if ((v = cJSON_GetObjectItemCaseSensitive(body, k))) { s = cJSON_GetStringValue(v); if (!s || strlen(s) >= sizeof to || !(good)) { *why = msg; return 400; } snprintf(to, sizeof to, "%s", s); }
    TAKE("apn", p.apn, !s[0] || apn_ok(s), "APN 仅支持字母、数字、点、短横线，最多 64 位")
    TAKE("name", p.name, line_ok(s), "名称过长，一个汉字占 3 位")
    TAKE("user", p.user, secret_ok(s), "用户名仅支持字母、数字和符号，最多 64 位")
    TAKE("pass", p.pass, secret_ok(s), "密码仅支持字母、数字和符号，最多 64 位")
#undef TAKE
    if (!apn_ok(p.apn)) { *why = "APN 不能为空"; return 400; }
    if (!p.name[0]) snprintf(p.name, sizeof p.name, "%.47s", p.apn);
    if ((v = cJSON_GetObjectItemCaseSensitive(body, "auth")) && cJSON_IsNumber(v)) p.auth = v->valuedouble == 2 ? 2 : v->valuedouble == 1 ? 1 : 0;
    if (!p.user[0]) { p.pass[0] = 0; p.auth = 0; }
    else if (!p.auth) p.auth = 1;
    pthread_mutex_lock(&mu);
    e = p.id[0] ? entry(l, p.id) : NULL;
    if (!e && cJSON_GetArraySize(list_of(l)) >= MAX_APN) { pthread_mutex_unlock(&mu); *why = "最多保存 12 个 APN"; return 409; }
    if (!e) { new_id(l, p.id, sizeof p.id); cJSON_AddItemToArray(list_of(l), to_json(&p)); }
    else cJSON_ReplaceItemViaPointer(list_of(l), e, to_json(&p));
    get(box(l), "on", on, sizeof on);
    if (!strcmp(on, p.id)) {            /* only the name was changed: nothing for the module */
        apn_t was;
        from_json(cJSON_GetObjectItemCaseSensitive(box(l), "live"), &was);
        *in_use = strcmp(was.apn, p.apn) || strcmp(was.user, p.user) || strcmp(was.pass, p.pass) || was.auth != p.auth;
        if (!*in_use && was.id[0]) put(cJSON_GetObjectItemCaseSensitive(box(l), "live"), "name", p.name);
        explicit_bzero(&was, sizeof was);
    }
    keep();
    pthread_mutex_unlock(&mu);
    explicit_bzero(&p, sizeof p);
    return 0;
}
int apn_delete(int l, const char *id, const char **why)
{
    char on[12];
    cJSON *e;
    int rc = 0;
    pthread_mutex_lock(&mu);
    get(box(l), "on", on, sizeof on);
    if (!(e = entry(l, id))) { *why = "此 APN 不存在"; rc = 404; }
    else if (!strcmp(on, id)) { *why = "正在使用此 APN，请先切换到其他 APN"; rc = 409; }
    else { cJSON_Delete(cJSON_DetachItemViaPointer(list_of(l), e)); keep(); }
    pthread_mutex_unlock(&mu);
    return rc;
}
int apn_find(int l, const char *id, apn_t *p)
{
    cJSON *e;
    memset(p, 0, sizeof *p);
    if (!id[0]) return 1;
    pthread_mutex_lock(&mu);
    if ((e = entry(l, id))) from_json(e, p);
    pthread_mutex_unlock(&mu);
    return e != NULL;
}
int apn_live(int l, apn_t *p)
{
    cJSON *e;
    pthread_mutex_lock(&mu);
    e = cJSON_GetObjectItemCaseSensitive(box(l), "live");
    from_json(e, p);
    pthread_mutex_unlock(&mu);
    return p->id[0] != 0;
}
void apn_done(int l, const apn_t *p)
{
    pthread_mutex_lock(&mu);
    put(box(l), "on", p->id);
    cJSON_DeleteItemFromObjectCaseSensitive(box(l), "live");
    if (p->id[0]) { cJSON *o = to_json(p); cJSON_AddBoolToObject(o, "set", 1); cJSON_AddItemToObject(box(l), "live", o); }
    keep();
    pthread_mutex_unlock(&mu);
}
void apn_back(int l, const apn_t *p)
{
    cJSON *e;
    pthread_mutex_lock(&mu);
    if (p->id[0] && (e = entry(l, p->id))) { cJSON_ReplaceItemViaPointer(list_of(l), e, to_json(p)); keep(); }
    pthread_mutex_unlock(&mu);
}

/* ---- to the module */

static int holds(int l, const apn_t *p)         /* 1 the module uses it, 0 another one, -1 it does not say */
{
    char mode[16], apn[68], user[68];
    if (!in_module(l, mode, sizeof mode, apn, sizeof apn, user, sizeof user)) return -1;
    if (!p->id[0]) return !mode[0] ? -1 : !strcasecmp(mode, "auto");
    if (!apn[0]) return -1;
    return !strcasecmp(apn, p->apn) && !strcmp(user, p->user) && strcasecmp(mode, "auto");
}
static void form(char *w, size_t cap, const char *k, const char *v)
{
    size_t n = strlen(w);
    if (n < cap) n += (size_t)snprintf(w + n, cap - n, "&%s=", k);
    for (; *v && n + 4 < cap; v++) n += (size_t)snprintf(w + n, cap - n, isalnum((unsigned char)*v) || strchr("-_.", *v) ? "%c" : "%%%02X", (unsigned char)*v);
}

/* The vendor's store on the device: it keeps one entry for each module, which becomes this one */
static int by_vendor(int l, const apn_t *p)
{
    char id[68], b[900], *j;
    cJSON *o;
    int ok;
    if (p->id[0]) {
        if (vendor_apn(l, id, sizeof id, NULL) < 0 || !id[0]) return 0;
        o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "slot_id", SLOT[l]); cJSON_AddStringToObject(o, "profile_id", id); cJSON_AddStringToObject(o, "name", p->name); cJSON_AddStringToObject(o, "apn", p->apn);
        j = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        ok = j && W.control("apn.modify", j);
        free(j);
        trace(l, "apn.modify %s: %d", p->apn, ok);
        o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "slot_id", SLOT[l]); cJSON_AddStringToObject(o, "profile_id", id);
        j = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        ok = ok && j && W.control("apn.enable", j);
        free(j);
        if (!ok) return 0;
    }
    snprintf(b, sizeof b, "{\"slot_id\":%d,\"mode\":%d}", SLOT[l], p->id[0] != 0);
    ok = W.control("apn.set_mode", b);
    trace(l, "apn.set_mode %d: %d", p->id[0] != 0, ok);
    return ok;
}

/* The module's own list of up to 20: ours is the one called TopFlow, or the first free place */
static int by_module(int l, const apn_t *p)
{
    static const char *const AUTH[3] = { "none", "pap", "chap" };
    char q[400] = "multi_data=1&cmd=", f[1500], n[8];
    int at_ = -1;
    cJSON *o;
    if (!p->id[0]) return order(l, "goformId=APN_PROC_EX&apn_mode=auto", "APN_PROC_EX auto") == 1;
    for (int i = 0; i < SLOTS; i++) snprintf(q + strlen(q), sizeof q - strlen(q), "%sAPN_config%d", i ? "," : "", i);
    o = module_ask(l, q, 6000);
    for (int pass = 0; o && pass < 2 && at_ < 0; pass++) for (int i = 0; i < SLOTS && at_ < 0; i++) {
        char k[16], v[400];
        snprintf(k, sizeof k, "APN_config%d", i);
        get(o, k, v, sizeof v);
        if (pass ? !v[0] : !strncmp(v, OURS "($)", strlen(OURS) + 3)) at_ = i;
    }
    cJSON_Delete(o);
    if (!o) { trace(l, "APN_config: no answer"); return 0; }
    if (at_ < 0) at_ = SLOTS - 1;
    snprintf(n, sizeof n, "%d", at_);
    snprintf(f, sizeof f, "goformId=APN_PROC_EX&apn_action=save&apn_mode=manual");
    form(f, sizeof f, "profile_name", OURS); form(f, sizeof f, "wan_dial", "*99#"); form(f, sizeof f, "apn_select", "manual"); form(f, sizeof f, "pdp_type", "IPv4v6"); form(f, sizeof f, "pdp_select", "auto");
    form(f, sizeof f, "pdp_addr", ""); form(f, sizeof f, "index", n); form(f, sizeof f, "wan_apn", p->apn); form(f, sizeof f, "ppp_auth_mode", AUTH[p->auth]); form(f, sizeof f, "ppp_username", p->user); form(f, sizeof f, "ppp_passwd", p->pass);
    form(f, sizeof f, "dns_mode", "auto"); form(f, sizeof f, "prefer_dns_manual", ""); form(f, sizeof f, "standby_dns_manual", "");
    form(f, sizeof f, "ipv6_wan_apn", p->apn); form(f, sizeof f, "ipv6_ppp_auth_mode", AUTH[p->auth]); form(f, sizeof f, "ipv6_ppp_username", p->user); form(f, sizeof f, "ipv6_ppp_passwd", p->pass);
    form(f, sizeof f, "ipv6_dns_mode", "auto"); form(f, sizeof f, "ipv6_prefer_dns_manual", ""); form(f, sizeof f, "ipv6_standby_dns_manual", "");
    at_ = order(l, f, "APN_PROC_EX save") == 1;
    explicit_bzero(f, sizeof f);
    if (!at_) return 0;
    snprintf(f, sizeof f, "goformId=APN_PROC_EX&apn_mode=manual&apn_action=set_default&set_default_flag=1&pdp_type=IPv4v6&index=%s", n);
    return order(l, f, "APN_PROC_EX set_default") == 1;
}

int apn_write(int l, const apn_t *p)
{
    int v, h = -1, m;
    v = by_vendor(l, p);
    pthread_mutex_lock(&mu);
    cJSON_DeleteItemFromObjectCaseSensitive(box(l), "vendor");
    if (v && p->id[0]) cJSON_AddBoolToObject(box(l), "vendor", 1);
    keep();
    pthread_mutex_unlock(&mu);
    for (int i = 0; v && i < 5 && (h = holds(l, p)) != 1; i++) W.beat();
    trace(l, "after the vendor's store: %d", h);
    if (h == 1) return 1;
    m = by_module(l, p);
    for (int i = 0; m && i < 5 && (h = holds(l, p)) != 1; i++) W.beat();
    trace(l, "after the module's own: %d", h);
    return h == 1 || (h < 0 && (m || v));
}
int apn_lost(int l)
{
    apn_t p = { 0 };
    int r;
    pthread_mutex_lock(&mu);
    r = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(box(l), "live"), "set"));
    pthread_mutex_unlock(&mu);
    r = r && apn_live(l, &p) && holds(l, &p) == 0;
    explicit_bzero(&p, sizeof p);
    return r;
}

cJSON *mod_report(int l)
{
    static const char *const AT[] = { "AT+COPS?", "AT+CPIN?", "AT+CEREG?", "AT+CGDCONT?" };
    static const char ASK[] = "multi_data=1&cmd=net_select,net_select_mode,m_netselect_save,m_netselect_status,m_netselect_result,m_netselect_contents,network_type,network_provider,rmcc,rmnc,ppp_status,apn_mode,wan_apn,ppp_auth_mode,pdp_type,m_profile_name,apn_interface_version";
    cJSON *o = cJSON_CreateObject(), *a, *q;
    char b[700];
    cJSON_AddStringToObject(o, "card", CARD[l]);
    q = module_ask(l, ASK, 6000);
    cJSON_AddItemToObject(o, "web", q ? q : cJSON_CreateNull());
    a = cJSON_AddObjectToObject(o, "at");
    for (int i = 0; i < 4; i++) { int r = W.at(l, AT[i], b, sizeof b, 6); char t[720]; snprintf(t, sizeof t, "%d %s", r, b); cJSON_AddStringToObject(a, AT[i], t); }
    cJSON_AddNumberToObject(o, "vendor_apn_mode", vendor_apn(l, NULL, 0, NULL));
    a = cJSON_AddArrayToObject(o, "trace");
    pthread_mutex_lock(&mu);
    for (int i = T[l].n > 30 ? T[l].n - 30 : 0; i < T[l].n; i++) cJSON_AddItemToArray(a, cJSON_CreateString(T[l].line[i % 30]));
    pthread_mutex_unlock(&mu);
    return o;
}

void modnet_start(const char *dir, const modnet_t *w)
{
    char *b;
    long n;
    FILE *f;
    W = *w;
    snprintf(g_file, sizeof g_file, "%s/apn.json", dir);
    if ((f = fopen(g_file, "re"))) {
        if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n < 65536 && !fseek(f, 0, SEEK_SET) && (b = calloc(1, (size_t)n + 1))) { if (fread(b, 1, (size_t)n, f) == (size_t)n) K = cJSON_Parse(b); explicit_bzero(b, (size_t)n); free(b); }
        fclose(f);
    }
    if (!cJSON_IsObject(K)) { cJSON_Delete(K); K = cJSON_CreateObject(); }
}
