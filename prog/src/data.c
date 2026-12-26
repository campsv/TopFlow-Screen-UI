/*
 * data.c - read device state from the zwrt-datad HTTP/SSE backend.
 *
 * SPDX-License-Identifier: MIT
 */
#include "data.h"
#include "json.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef DEVUI_BACKEND_HOST
#define DEVUI_BACKEND_HOST "127.0.0.1"
#endif

#ifndef DEVUI_BACKEND_PORT
#define DEVUI_BACKEND_PORT 9460
#endif

#ifndef DEVUI_LINK_PORT
#define DEVUI_LINK_PORT 9470           /* as in link/src/version.h */
#endif

#ifndef DEVUI_BACKEND_STATE_PATH
#define DEVUI_BACKEND_STATE_PATH "/state"
#endif

#ifndef DEVUI_BACKEND_EVENTS_PATH
#define DEVUI_BACKEND_EVENTS_PATH "/events"
#endif

#ifndef DEVUI_BACKEND_RETRY_MS
#define DEVUI_BACKEND_RETRY_MS 1000
#endif

/* Consecutive SSE snapshot parse failures tolerated before we drop the stream
 * and let the poll loop fall back to HTTP. A live-but-unparseable stream (e.g.
 * an upstream that breaks SSE framing) otherwise freezes the UI silently. */
#ifndef DEVUI_SSE_MAX_PARSE_FAIL
#define DEVUI_SSE_MAX_PARSE_FAIL 5
#endif

#ifndef DEVUI_BACKEND_IO_TIMEOUT_MS
#define DEVUI_BACKEND_IO_TIMEOUT_MS 300
#endif

#ifndef DEVUI_SMS_BUF_MAX
#define DEVUI_SMS_BUF_MAX 1048576
#endif

#ifndef DEVUI_STATE_BUF_MAX
#define DEVUI_STATE_BUF_MAX 1048576
#endif

#ifndef DEVUI_HTTP_BUF_MAX
#define DEVUI_HTTP_BUF_MAX (DEVUI_STATE_BUF_MAX + 8192)
#endif

#ifndef DEVUI_SSE_BUF_MAX
#define DEVUI_SSE_BUF_MAX (DEVUI_STATE_BUF_MAX + 8192)
#endif

/* Keep parser buffers large enough for long UTF-8 SMS payloads. */
#ifndef DEVUI_SMS_OBJECT_MAX
#define DEVUI_SMS_OBJECT_MAX (DEVUI_SMS_TEXT_MAX + 32768)
#endif

struct backend_state {
    int inited;
    int sse_fd;
    unsigned sse_parse_fail_streak;
    unsigned generation;
    uint32_t next_retry_ms;
    char sse_buf[DEVUI_SSE_BUF_MAX];
    size_t sse_len;
    char live_json[DEVUI_STATE_BUF_MAX];
    size_t live_json_len;
    devui_data_t live_data;
    int live_valid;
    unsigned long long live_version;
    unsigned long long committed_live_version;
    devui_data_t current_data;
    int current_valid;
};

static struct backend_state g_backend;

static uint32_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void backend_init_once(void)
{
    if (g_backend.inited) return;
    memset(&g_backend, 0, sizeof g_backend);
    g_backend.sse_fd = -1;
    g_backend.inited = 1;
}

static void getstr(const char *obj, const char *key, char *dst, size_t n)
{
    if (!json_get(obj, key, dst, n)) dst[0] = 0;
}

/* The mainland carriers in Chinese. The network code decides; without one the name
 * does, in any of the spellings modems use ("China Mobile Com", "CHN-CT", "CHINA-UNICOM"). */
static const char *mainland_operator_cn(int mcc, int mnc, const char *raw)
{
    static const struct { const char *part, *cn; } NAME[] = {
        { "chinamobile", "中国移动" }, { "cmcc", "中国移动" }, { "chnmobile", "中国移动" }, { "chncm", "中国移动" },
        { "chinaunicom", "中国联通" }, { "cucc", "中国联通" }, { "chnunicom", "中国联通" }, { "chncu", "中国联通" },
        { "chinatelecom", "中国电信" }, { "ctcc", "中国电信" }, { "chntelecom", "中国电信" }, { "chnct", "中国电信" },
        { "chinabroadnet", "中国广电" }, { "chinabroadcasting", "中国广电" }, { "chnbn", "中国广电" }, { "chncbn", "中国广电" },
    };
    char t[64];
    size_t n = 0;

    if (mcc == 460) {
        if (mnc == 0 || mnc == 2 || mnc == 4 || mnc == 7 || mnc == 8 || mnc == 13) return "中国移动";
        if (mnc == 1 || mnc == 6 || mnc == 9 || mnc == 10) return "中国联通";
        if (mnc == 3 || mnc == 5 || mnc == 11 || mnc == 12) return "中国电信";
        if (mnc == 15) return "中国广电";
    }
    if (!raw) return NULL;
    for (; *raw && n + 1 < sizeof t; raw++)
        if ((*raw >= '0' && *raw <= '9') || (*raw >= 'a' && *raw <= 'z')) t[n++] = *raw;
        else if (*raw >= 'A' && *raw <= 'Z') t[n++] = (char)(*raw + 32);
    t[n] = 0;
    if (strstr(t, "hongkong") || strstr(t, "hk") || strstr(t, "macau")) return NULL;
    for (size_t k = 0; k < sizeof NAME / sizeof NAME[0]; k++)
        if (strstr(t, NAME[k].part)) return NAME[k].cn;
    return NULL;
}

/* The same for a code as the modem writes it; the name as it came when there is no Chinese one. */
const char *operator_shown(const char *plmn, const char *raw)
{
    int n = (int)strlen(plmn), v = atoi(plmn);
    const char *cn = n == 5 ? mainland_operator_cn(v / 100, v % 100, raw) : n == 6 ? mainland_operator_cn(v / 1000, v % 1000, raw) : mainland_operator_cn(0, 0, raw);
    return cn ? cn : raw;
}

static int truthy_value(const char *v)
{
    return v && (!strcmp(v, "1") ||
                 !strcmp(v, "true") || !strcmp(v, "True") || !strcmp(v, "TRUE") ||
                 !strcmp(v, "yes") || !strcmp(v, "YES") ||
                 !strcmp(v, "on") || !strcmp(v, "ON"));
}

static int force_hsr_enabled(void)
{
    if (truthy_value(getenv("DEVUI_FORCE_HSR"))) return 1;
    return access("/tmp/u60-force-hsr", F_OK) == 0;
}

/* p points at '{' — return the matching '}', skipping braces inside strings. */
static char *obj_end(char *p)
{
    int depth = 0, instr = 0;
    for (char *c = p; *c; c++) {
        if (instr) {
            if (*c == '\\' && c[1]) c++;
            else if (*c == '"') instr = 0;
        } else if (*c == '"') instr = 1;
        else if (*c == '{') depth++;
        else if (*c == '}') { if (--depth == 0) return c; }
    }
    return NULL;
}

static char *find_next_object(const char *p)
{
    int instr = 0, esc = 0;
    for (; *p; p++) {
        char c = *p;
        if (instr) {
            if (esc) {
                esc = 0;
            } else if (c == '\\') {
                esc = 1;
            } else if (c == '"') {
                instr = 0;
            }
        } else {
            if (c == '"') instr = 1;
            else if (c == '{') return (char *)p;
        }
    }
    return NULL;
}

/* JSON true/false/0/1 -> 1/0, or def when missing/null/unrecognized. */
static int json_get_bool(const char *obj, const char *key, int def)
{
    char v[16];
    if (!json_get(obj, key, v, sizeof v)) return def;
    if (!strcmp(v, "true") || !strcmp(v, "1")) return 1;
    if (!strcmp(v, "false") || !strcmp(v, "0")) return 0;
    return def;
}

/* Integer field that may be JSON null. Returns 1 and stores it when present. */
static int json_get_opt_long(const char *obj, const char *key, long *out)
{
    char v[32];
    char *end;
    long n;
    if (!json_get(obj, key, v, sizeof v) || !v[0] || !strcmp(v, "null")) return 0;
    n = strtol(v, &end, 10);
    if (end == v) return 0;
    *out = n;
    return 1;
}

static int parse_neighbor_cells(devui_data_t *d, const char *cells)
{
    static char obj[1024];
    const char *p = cells;

    d->neighbor_n = 0;
    while (p && d->neighbor_n < DEVUI_NEIGHBOR_MAX) {
        char *start = find_next_object(p);
        char *end;
        size_t L;
        long v;
        if (!start) break;
        end = obj_end(start);
        if (!end) break;
        p = end + 1;
        L = (size_t)(end - start) + 1;
        if (L >= sizeof obj) continue;
        memcpy(obj, start, L);
        obj[L] = 0;
        {
            devui_neighbor_t *n = &d->neighbor[d->neighbor_n];
            memset(n, 0, sizeof *n);
            if (!json_get_opt_long(obj, "pci", &v)) continue;
            n->pci = (int)v;
            getstr(obj, "rat", n->rat, sizeof n->rat);
            if (json_get_opt_long(obj, "arfcn", &v)) { n->arfcn = v; n->has_arfcn = 1; }
            if (json_get_opt_long(obj, "band", &v))  { n->band = (int)v; n->has_band = 1; }
            if (json_get_opt_long(obj, "rsrp_dbm", &v)) { n->rsrp = (int)v; n->has_rsrp = 1; }
            if (json_get_opt_long(obj, "rsrq_db", &v))  { n->rsrq = (int)v; n->has_rsrq = 1; }
            d->neighbor_n++;
        }
    }
    return d->neighbor_n;
}

/* Copy the next object of a JSON array into dst; *pp advances past it.
 * Objects larger than dst are skipped. Returns 0 at the end of the array. */
static int next_array_object(const char **pp, char *dst, size_t cap)
{
    while (*pp) {
        char *start = find_next_object(*pp);
        char *end;
        size_t L;
        if (!start) return 0;
        end = obj_end(start);
        if (!end) return 0;
        *pp = end + 1;
        L = (size_t)(end - start) + 1;
        if (L >= cap) continue;
        memcpy(dst, start, L);
        dst[L] = 0;
        return 1;
    }
    return 0;
}

static double json_get_double(const char *obj, const char *key, double def)
{
    char v[32];
    if (!json_get(obj, key, v, sizeof v) || !v[0] || !strcmp(v, "null")) return def;
    return atof(v);
}

/* modems[] plus their temperatures from thermal.modems[] */
static void parse_modems(devui_data_t *d, const char *buf)
{
    static char list[DEVUI_STATE_BUF_MAX / 8], obj[32768];
    char sec[2048];
    const char *p;

    d->modem_n = 0;
    if (!json_get(buf, "modems", list, sizeof list)) return;
    for (p = list; d->modem_n < DEVUI_MODEM_MAX && next_array_object(&p, obj, sizeof obj); ) {
        devui_modem_t *m = &d->modem[d->modem_n];
        memset(m, 0, sizeof *m);
        getstr(obj, "id", m->id, sizeof m->id);
        if (!m->id[0]) continue;
        if (json_get(obj, "net", sec, sizeof sec)) {
            getstr(sec, "type", m->type, sizeof m->type);
            getstr(sec, "band", m->band, sizeof m->band);
            getstr(sec, "operator", m->oper, sizeof m->oper);
            {   /* the vendor reports the mainland carriers in English */
                char plmn[16];
                int code = 0, digits = 0;
                const char *cn;
                getstr(sec, "plmn", plmn, sizeof plmn);
                snprintf(m->plmn, sizeof m->plmn, "%.11s", plmn);
                for (const char *c = plmn; *c; c++)
                    if (*c >= '0' && *c <= '9') { code = code * 10 + (*c - '0'); digits++; }
                cn = digits == 5 ? mainland_operator_cn(code / 100, code % 100, m->oper)
                   : digits == 6 ? mainland_operator_cn(code / 1000, code % 1000, m->oper)
                   : mainland_operator_cn(0, 0, m->oper);
                if (cn) snprintf(m->oper, sizeof m->oper, "%s", cn);
            }
            getstr(sec, "lte_snr", m->lte_snr, sizeof m->lte_snr);
            getstr(sec, "nr_snr", m->nr_snr, sizeof m->nr_snr);
            m->bars     = (int)json_get_int(sec, "bars", 0);
            m->lte_rsrp = (int)json_get_int(sec, "lte_rsrp", 0);
            m->nr_rsrp  = (int)json_get_int(sec, "nr_rsrp", 0);
        }
        if (json_get(obj, "sim", sec, sizeof sec)) {
            char imsi[24];
            getstr(sec, "state", m->sim_state, sizeof m->sim_state);
            getstr(sec, "imsi", imsi, sizeof imsi);
            if (strlen(imsi) >= 14 && strspn(imsi, "0123456789") == strlen(imsi)) snprintf(m->home, sizeof m->home, "%.6s", imsi);
        }
        if (json_get(obj, "wwan", sec, sizeof sec))
            getstr(sec, "status", m->wwan, sizeof m->wwan);
        if (json_get(obj, "traffic", sec, sizeof sec)) {
            m->rx_speed = json_get_int(sec, "rx_speed", 0);
            m->tx_speed = json_get_int(sec, "tx_speed", 0);
        }
        d->modem_n++;
    }

    if (json_get(buf, "thermal", obj, sizeof obj) &&
        json_get(obj, "modems", list, sizeof list)) {
        for (p = list; next_array_object(&p, sec, sizeof sec); ) {
            char id[8];
            long c;
            getstr(sec, "id", id, sizeof id);
            if (!json_get_opt_long(sec, "celsius", &c)) continue;
            for (int i = 0; i < d->modem_n; i++)
                if (!strcmp(d->modem[i].id, id)) { d->modem[i].temp = (int)c; d->modem[i].has_temp = 1; }
        }
    }
}

static void parse_aggregation(devui_data_t *d, const char *buf)
{
    static char sec[65536];
    char paths[16384], obj[1024];
    const char *p;

    if (!json_get(buf, "aggregation", sec, sizeof sec)) return;
    d->agg_present = 1;
    d->agg_enabled = json_get_bool(sec, "enabled", 0);
    d->agg_online = json_get_bool(sec, "online", 0);
    d->agg_paths = (int)json_get_int(sec, "path_count", 0);
    d->agg_paths_online = (int)json_get_int(sec, "online_path_count", 0);
    getstr(sec, "state", d->agg_state, sizeof d->agg_state);
    getstr(sec, "transport", d->agg_transport, sizeof d->agg_transport);
    if (!json_get(sec, "paths", paths, sizeof paths)) return;
    for (p = paths; d->agg_path_n < DEVUI_AGG_PATH_MAX && next_array_object(&p, obj, sizeof obj); ) {
        devui_agg_path_t *a = &d->agg_path[d->agg_path_n];
        getstr(obj, "label", a->label, sizeof a->label);
        if (!a->label[0]) getstr(obj, "interface", a->label, sizeof a->label);
        a->online = json_get_bool(obj, "online", 0);
        a->latency_ms = json_get_double(obj, "latency_ms", -1.0);
        a->loss_pct = json_get_double(obj, "packet_loss_percent", -1.0);
        d->agg_path_n++;
    }
}

static void parse_cooling(devui_data_t *d, const char *buf)
{
    static char sec[16384];
    char part[4096];

    if (!json_get(buf, "cooling", sec, sizeof sec)) return;
    d->cool_present = 1;
    if (json_get(sec, "fan", part, sizeof part)) {
        getstr(part, "mode", d->fan_mode, sizeof d->fan_mode);
        if (json_get_bool(part, "always_on", 0)) snprintf(d->fan_mode, sizeof d->fan_mode, "always_on");
        d->fan_pct = (int)json_get_int(part, "speed_percent", 0);
        d->fan_temp = (int)json_get_int(part, "temperature_celsius", 0);
    }
    /* off is a curve that stands still up to 75 degrees (link/src/dev.c, fan_set) */
    if (!strcmp(d->fan_mode, "custom") && json_get(sec, "custom_curve", part, sizeof part))
        for (const char *p = part; (p = strchr(p, '{')); p++)
            if (json_get_int(p, "temperature_celsius", 0) >= 75 && json_get_int(p, "pwm", 1) == 0) snprintf(d->fan_mode, sizeof d->fan_mode, "off");
    if (json_get(sec, "liquid", part, sizeof part)) {
        getstr(part, "mode", d->liquid_mode, sizeof d->liquid_mode);
        d->liquid_active = json_get_bool(part, "active", 0);
        d->liquid_pct = (int)json_get_int(part, "speed_percent", 0);
    }
}

/* drop a character cut in half by a full buffer */
static void utf8_trim(char *t)
{
    size_t n = strlen(t), k = n;
    while (k > 0 && n - k < 4 && ((unsigned char)t[k - 1] & 0xC0) == 0x80) k--;
    if (!k) return;
    unsigned char c = (unsigned char)t[k - 1];
    size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (need > 1 && n - (k - 1) < need) t[k - 1] = 0;
}

/* "12-22 13:28", the year left out: the moment it means, for the order among the cards' messages */
static long sms_when(const char *t)
{
    int mo, da, h, mi;
    time_t now = time(NULL), at;
    struct tm tm;
    if (sscanf(t, "%d-%d %d:%d", &mo, &da, &h, &mi) != 4) return 0;
    localtime_r(&now, &tm);
    tm.tm_mon = mo - 1; tm.tm_mday = da; tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = 0; tm.tm_isdst = -1;
    at = mktime(&tm);
    if (at > now + 86400) { tm.tm_year--; at = mktime(&tm); }
    return (long)at;
}

/* One message into its place. card < 0: the message says which one. */
static void sms_take(devui_data_t *d, const char *obj, int card)
{
    static char text[DEVUI_SMS_TEXT_MAX];      /* the main thread only */
    char v[16], date[sizeof d->sms[0].date];
    long tag = json_get_int(obj, "tag", -1), at;
    int i, out = 0;

    if (card < 0) {
        getstr(obj, "card", v, sizeof v);
        card = !strcmp(v, "4G1") ? 1 : !strcmp(v, "4G2") ? 2 : 0;
        if (!card) return;
        at = json_get_int(obj, "at", 0);
        if (json_get_int(obj, "out", 0)) out = json_get(obj, "failed", v, sizeof v) ? 2 : 1;
    } else {
        if (tag == 4) return;                   /* a draft */
        at = json_get_int(obj, "received_at", 0);
        out = tag == 2 ? 1 : tag == 3 ? 2 : 0;
    }
    getstr(obj, "date", date, sizeof date);
    if (at <= 0) at = sms_when(date);
    d->sms_total++;
    if (card && json_get_int(obj, "unread", 0)) d->sms_unread++;
    for (i = d->sms_n; i > 0 && d->sms[i - 1].at < at; i--) { }
    if (i >= DEVUI_SMS_MAX) return;
    if (d->sms_n < DEVUI_SMS_MAX) d->sms_n++;
    memmove(&d->sms[i + 1], &d->sms[i], (size_t)(d->sms_n - 1 - i) * sizeof d->sms[0]);
    d->sms[i].id = SMS_ID(card, json_get_int(obj, "id", 0));
    d->sms[i].at = at;
    d->sms[i].card = card;
    d->sms[i].out = out;
    d->sms[i].unread = (int)json_get_int(obj, "unread", 0);
    getstr(obj, "num", d->sms[i].num, sizeof d->sms[0].num);
    snprintf(d->sms[i].date, sizeof d->sms[0].date, "%s", date);
    getstr(obj, "text", text, sizeof text);
    utf8_trim(text);
    snprintf(d->sms[i].text, sizeof d->sms[0].text, "%s", text);
}

/* What the 4G cards have: kept as it came, and put among the others when the page asks for its data */
static pthread_mutex_t g_mod_mu = PTHREAD_MUTEX_INITIALIZER;
static char *g_mod_json;
void data_sms_modules(const char *json)
{
    char *c = json ? strdup(json) : NULL, *old;
    pthread_mutex_lock(&g_mod_mu);
    old = g_mod_json;
    g_mod_json = c;
    pthread_mutex_unlock(&g_mod_mu);
    free(old);
}
static void sms_modules_in(devui_data_t *d)
{
    static char obj[DEVUI_SMS_OBJECT_MAX];
    char *p;
    pthread_mutex_lock(&g_mod_mu);
    p = g_mod_json ? strstr(g_mod_json, "\"list\":[") : NULL;
    while (p && (p = find_next_object(p))) {
        char *end = obj_end(p);
        size_t L;
        if (!end) break;
        L = (size_t)(end - p) + 1;
        if (L < sizeof obj) { memcpy(obj, p, L); obj[L] = 0; sms_take(d, obj, -1); }
        p = end + 1;
    }
    pthread_mutex_unlock(&g_mod_mu);
}

static int parse_snapshot(devui_data_t *d, const char *buf)
{
    static char sec[DEVUI_STATE_BUF_MAX];

    memset(d, 0, sizeof *d);
    d->cpu_usage = -1;
    d->dps = -1;
    d->als_enabled = -1;
    d->als_lux = -1;
    d->neighbor_enabled = -1;
    d->valid = 0;
    if (!buf || !buf[0]) return 0;

    if (json_get(buf, "net", sec, sizeof sec)) {
        getstr(sec, "type", d->net_type, sizeof d->net_type);
        getstr(sec, "operator", d->operator_name, sizeof d->operator_name);
        getstr(sec, "band", d->band, sizeof d->band);
        getstr(sec, "nr_band", d->nr_band, sizeof d->nr_band);
        getstr(sec, "nr_snr", d->nr_snr, sizeof d->nr_snr);
        getstr(sec, "wan_status", d->wan_status, sizeof d->wan_status);
        d->roaming_allowed = (int)json_get_int(sec, "roaming_allowed", -1);
        getstr(sec, "roaming", d->roaming, sizeof d->roaming);
        getstr(sec, "lte_snr", d->lte_snr, sizeof d->lte_snr);
        getstr(sec, "nr_bw", d->nr_bw, sizeof d->nr_bw);
        getstr(sec, "nrca", d->nrca, sizeof d->nrca);
        getstr(sec, "lteca", d->lteca, sizeof d->lteca);
        getstr(sec, "ltecasig", d->ltecasig, sizeof d->ltecasig);
        getstr(sec, "net_select", d->net_select, sizeof d->net_select);
        getstr(sec, "sa_bands", d->sa_bands, sizeof d->sa_bands);
        getstr(sec, "nsa_bands", d->nsa_bands, sizeof d->nsa_bands);
        getstr(sec, "lte_bands", d->lte_bands, sizeof d->lte_bands);
        {
            char hsr[16];
            d->hsr = json_get(sec, "HSR", hsr, sizeof hsr) ? truthy_value(hsr) : 0;
        }
        d->bars     = (int)json_get_int(sec, "bars", 0);
        d->nr_rsrp  = (int)json_get_int(sec, "nr_rsrp", 0);
        d->nr_rsrq  = (int)json_get_int(sec, "nr_rsrq", 0);
        d->nr_rssi  = (int)json_get_int(sec, "nr_rssi", 0);
        d->lte_rsrp = (int)json_get_int(sec, "lte_rsrp", 0);
        d->lte_rsrq = (int)json_get_int(sec, "lte_rsrq", 0);
        d->lte_rssi = (int)json_get_int(sec, "lte_rssi", 0);
        d->rssi     = (int)json_get_int(sec, "rssi", 0);
        d->mcc      = (int)json_get_int(sec, "mcc", 0);
        d->mnc      = (int)json_get_int(sec, "mnc", 0);
        d->nr_pci   = (int)json_get_int(sec, "nr_pci", 0);
        d->nr_cell_id = json_get_int(sec, "nr_cell_id", 0);
        d->nr_channel = json_get_int(sec, "nr_channel", 0);
        {
            const char *cn = mainland_operator_cn(d->mcc, d->mnc, d->operator_name);
            if (cn) snprintf(d->operator_name, sizeof d->operator_name, "%s", cn);
        }
    }

    if (json_get(buf, "battery", sec, sizeof sec)) {
        d->bat_percent     = (int)json_get_int(sec, "percent", 0);
        d->bat_temp        = (int)json_get_int(sec, "temp", 0);
        d->charging        = (int)json_get_int(sec, "charging", 0);
        d->charger_connect = (int)json_get_int(sec, "charger_connect", 0);
        d->chg_uv = json_get_int(sec, "chg_uv", 0);
        d->chg_ua = json_get_int(sec, "chg_ua", 0);
        d->bat_uv = json_get_int(sec, "bat_uv", 0);
        d->bat_ua = json_get_int(sec, "bat_ua", 0);
    }

    if (json_get(buf, "clients", sec, sizeof sec)) {
        d->clients_total = (int)json_get_int(sec, "total", 0);
        d->clients_wifi  = (int)json_get_int(sec, "wifi", 0);
        d->clients_lan   = (int)json_get_int(sec, "lan", 0);
        {
            static char list[12288];
            d->client_n = 0;
            if (json_get(sec, "list", list, sizeof list)) {
                char *p = list;
                while (p && d->client_n < DEVUI_CLIENT_MAX) {
                    char *start = find_next_object(p);
                    char *end;
                    if (!start) break;
                    end = obj_end(start);
                    if (!end) break;
                    {
                        char obj[256], g[8];
                        size_t L = (size_t)(end - start) + 1;
                        if (L >= sizeof obj) {
                            p = end + 1;
                            continue;
                        }
                        memcpy(obj, start, L);
                        obj[L] = 0;
                        getstr(obj, "name", d->client[d->client_n].name, sizeof d->client[0].name);
                        getstr(obj, "ip",   d->client[d->client_n].ip,   sizeof d->client[0].ip);
                        getstr(obj, "mac",  d->client[d->client_n].mac,  sizeof d->client[0].mac);
                        getstr(obj, "band", d->client[d->client_n].band, sizeof d->client[0].band);
                        d->client[d->client_n].guest = json_get(obj, "guest", g, sizeof g) && !strcmp(g, "true");
                        d->client_n++;
                    }
                    p = end + 1;
                }
            }
        }
    }

    d->blocked_n = 0;
    if (json_get(buf, "clients", sec, sizeof sec)) {
        static char list[4096];
        if (json_get(sec, "blocked", list, sizeof list))
            for (char *p = strchr(list, '"'); p && d->blocked_n < DEVUI_CLIENT_MAX; ) {
                char *e = strchr(++p, '"');
                if (!e) break;
                if (e - p == 17) {
                    memcpy(d->blocked[d->blocked_n], p, 17);
                    d->blocked[d->blocked_n++][17] = 0;
                }
                p = strchr(e + 1, '"');
            }
    }

    d->sms_unread = 0;
    d->sms_n = 0;
    d->sms_total = 0;
    {
        static char smsbuf[DEVUI_SMS_BUF_MAX];
        static char list[DEVUI_SMS_BUF_MAX];
        if (json_get(buf, "sms", smsbuf, sizeof smsbuf)) {
            d->sms_unread = (int)json_get_int(smsbuf, "unread", 0);
            if (json_get(smsbuf, "list", list, sizeof list)) {
                for (char *p = list; p; ) {
                    static char obj[DEVUI_SMS_OBJECT_MAX];
                    char *end;
                    size_t L;
                    p = find_next_object(p);
                    if (!p || !(end = obj_end(p))) break;
                    L = (size_t)(end - p) + 1;
                    if (L < sizeof obj) {
                        memcpy(obj, p, L);
                        obj[L] = 0;
                        sms_take(d, obj, 0);
                    }
                    p = end + 1;
                }
            }
        }
    }

    if (json_get(buf, "wlan", sec, sizeof sec)) {
        getstr(sec, "ssid", d->wifi_ssid, sizeof d->wifi_ssid);
        getstr(sec, "key",  d->wifi_key,  sizeof d->wifi_key);
        getstr(sec, "enc",  d->wifi_enc,  sizeof d->wifi_enc);
        d->wifi_enabled = (int)json_get_int(sec, "enabled", 1);
    }

    if (json_get(buf, "nfc", sec, sizeof sec))
        d->nfc_switch = (int)json_get_int(sec, "switch", 0);

    if (json_get(buf, "power", sec, sizeof sec)) {
        char ds[256];
        if (json_get(sec, "direct_supply", ds, sizeof ds))
            d->dps = json_get_bool(ds, "enabled", -1);
    }

    if (json_get(buf, "ambient_light", sec, sizeof sec)) {
        d->als_enabled = json_get_bool(sec, "enabled", -1);
        d->als_lux = json_get_int(sec, "lux", -1);   /* null while off */
    }

    if (json_get(buf, "neighbor", sec, sizeof sec)) {
        static char cells[DEVUI_STATE_BUF_MAX / 8];
        char lte[16384];
        d->neighbor_enabled = json_get_bool(sec, "enabled", 0);
        getstr(sec, "status", d->neighbor_status, sizeof d->neighbor_status);
        /* The collector list already merges the vendor LTE scan; without the
         * collector only neighbor.lte carries cells. */
        if (!(json_get(sec, "cells", cells, sizeof cells) && parse_neighbor_cells(d, cells)) &&
            json_get(sec, "lte", lte, sizeof lte) &&
            json_get(lte, "cells", cells, sizeof cells))
            (void)parse_neighbor_cells(d, cells);
    }

    d->sample_interval_ms = (int)json_get_int(buf, "sample_interval_ms", 0);
    if (json_get(buf, "datad", sec, sizeof sec))
        getstr(sec, "version", d->datad_version, sizeof d->datad_version);

    if (json_get(buf, "dhcp", sec, sizeof sec)) {
        getstr(sec, "ip",        d->dhcp_ip,        sizeof d->dhcp_ip);
        getstr(sec, "start",     d->dhcp_start,     sizeof d->dhcp_start);
        getstr(sec, "limit",     d->dhcp_limit,     sizeof d->dhcp_limit);
        getstr(sec, "leasetime", d->dhcp_leasetime, sizeof d->dhcp_leasetime);
    }

    if (json_get(buf, "traffic", sec, sizeof sec)) {
        d->rx_speed = json_get_int(sec, "rx_speed", 0);
        d->tx_speed = json_get_int(sec, "tx_speed", 0);
        d->rx_bytes = json_get_int(sec, "rx_bytes", 0);
        d->tx_bytes = json_get_int(sec, "tx_bytes", 0);
        d->day_bytes = json_get_int(sec, "day_rx_bytes", 0) + json_get_int(sec, "day_tx_bytes", 0);
        d->month_bytes = json_get_int(sec, "month_rx_bytes", 0) + json_get_int(sec, "month_tx_bytes", 0);
        char part[512];
        if (json_get(sec, "limit", part, sizeof part)) {
            d->limit_on = json_get_int(part, "enable", 0) == 1;
            d->limit_type = (int)json_get_int(part, "type", 0);
            d->limit_ratio = (int)json_get_int(part, "ratio", 0);
            d->limit_bytes = json_get_int(part, "value", 0);
        }
        if (json_get(sec, "clear_day", part, sizeof part) && json_get_int(part, "enable", 1) != 0)
            d->clear_day = (int)json_get_int(part, "clearday", 0);
    }

    if (json_get(buf, "sim", sec, sizeof sec)) {
        getstr(sec, "state", d->sim_state, sizeof d->sim_state);
        getstr(sec, "modem_state", d->modem_state, sizeof d->modem_state);
    }
    if (json_get(buf, "thermal", sec, sizeof sec)) {
        char part[256];
        if (json_get(sec, "protection", part, sizeof part)) {
            d->hot = json_get_bool(part, "active", 0);
            d->hot_net = json_get_bool(part, "network_restricted", 0);
        }
    }
    if (json_get(buf, "battery", sec, sizeof sec)) {
        char part[256];
        if (json_get(sec, "charge_protection", part, sizeof part)) d->charge_hold = json_get_bool(part, "active", 0);
    }
    if (json_get(buf, "reboot_schedule", sec, sizeof sec)) {
        d->rb_on = json_get_bool(sec, "enabled", 0);
        d->rb_conflict = json_get_bool(sec, "oem_conflict", 0);
        getstr(sec, "time", d->rb_time, sizeof d->rb_time);
    }
    if (json_get(buf, "net", sec, sizeof sec)) {
        getstr(sec, "lock_nr_cell", d->lock_nr, sizeof d->lock_nr);
        getstr(sec, "lock_lte_cell", d->lock_lte, sizeof d->lock_lte);
        d->lte_pci = (int)json_get_int(sec, "lte_pci", 0);
        d->lte_channel = json_get_int(sec, "lte_action_channel", 0);
        if (!d->lte_channel) d->lte_channel = json_get_int(sec, "lte_channel", 0);
    }

    if (json_get(buf, "speedtest", sec, sizeof sec)) {
        char tmp[32];
        getstr(sec, "state", d->st_state, sizeof d->st_state);
        d->st_bytes = json_get_int(sec, "received_bytes", 0);
        d->st_ms = json_get_int(sec, "elapsed_ms", 0);
        d->st_mbps = json_get(sec, "average_mbps", tmp, sizeof tmp) ? atof(tmp) : 0.0;
    }

    if (json_get(buf, "qos", sec, sizeof sec)) {
        char tmp[32];
        d->qci = (int)json_get_int(sec, "qci", 0);
        d->ambr_dl = json_get(sec, "ambr_dl", tmp, sizeof tmp) ? atof(tmp) : 0.0;
        d->ambr_ul = json_get(sec, "ambr_ul", tmp, sizeof tmp) ? atof(tmp) : 0.0;
        getstr(sec, "usb_mode", d->usb_mode, sizeof d->usb_mode);
    }

    if (json_get(buf, "system", sec, sizeof sec)) {
        d->uptime       = json_get_int(sec, "uptime", 0);
        d->cpu_temp     = json_get_int(sec, "cpu_temp", 0);
        d->cpu_usage    = json_get_int(sec, "cpu_usage", -1);
        d->mem_used_pct = json_get_int(sec, "mem_used_pct", 0);
        d->mem_total    = json_get_int(sec, "mem_total", 0);
        d->mem_avail    = json_get_int(sec, "mem_avail", 0);
        getstr(sec, "model", d->model, sizeof d->model);
        getstr(sec, "fw", d->fw, sizeof d->fw);
        getstr(sec, "sw_version", d->sw_version, sizeof d->sw_version);
        getstr(sec, "imei", d->imei, sizeof d->imei);
    }

    if (json_get(buf, "device", sec, sizeof sec)) {
        getstr(sec, "market_name", d->market, sizeof d->market);
        getstr(sec, "api_template", d->model_tag, sizeof d->model_tag);
        if (!d->model_tag[0]) getstr(sec, "model_name", d->model_tag, sizeof d->model_tag);
    }
    parse_modems(d, buf);
    parse_aggregation(d, buf);
    parse_cooling(d, buf);

    if (force_hsr_enabled()) d->hsr = 1;

    d->valid = 1;
    return 1;
}

static int set_nonblock(int fd, int on)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    if (on) flags |= O_NONBLOCK;
    else    flags &= ~O_NONBLOCK;
    return fcntl(fd, F_SETFL, flags);
}

static int wait_fd_ready(int fd, int want_write, int timeout_ms)
{
    fd_set rfds, wfds;
    struct timeval tv;

    FD_ZERO(&rfds);
    FD_ZERO(&wfds);
    if (want_write) FD_SET(fd, &wfds);
    else            FD_SET(fd, &rfds);
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    for (;;) {
        int rc = select(fd + 1, want_write ? NULL : &rfds, want_write ? &wfds : NULL, NULL, &tv);
        if (rc < 0 && errno == EINTR) continue;
        return rc;
    }
}

static int connect_tcp(const char *addr, int port, int timeout_ms)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa;
    int rc;

    if (fd < 0) return -1;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, addr, &sa.sin_addr) != 1) {
        close(fd);
        return -1;
    }
    if (set_nonblock(fd, 1) < 0) {
        close(fd);
        return -1;
    }
    rc = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    if (rc < 0 && errno != EINPROGRESS) {
        close(fd);
        return -1;
    }
    if (rc < 0) {
        int err = 0;
        socklen_t errlen = sizeof err;
        if (wait_fd_ready(fd, 1, timeout_ms) <= 0 ||
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen) < 0 || err != 0) {
            close(fd);
            if (err) errno = err;
            return -1;
        }
    }
    if (set_nonblock(fd, 0) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int send_all(int fd, const char *buf, size_t len, int timeout_ms)
{
    size_t off = 0;
    while (off < len) {
        /* a peer that already went away fails the send instead of killing us with SIGPIPE */
        ssize_t wr = send(fd, buf + off, len - off, MSG_NOSIGNAL);
        if (wr > 0) {
            off += (size_t)wr;
            continue;
        }
        if (wr < 0 && errno == EINTR) continue;
        if (wr < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (wait_fd_ready(fd, 1, timeout_ms) <= 0) return 0;
            continue;
        }
        return 0;
    }
    return 1;
}

static void close_sse_stream(void)
{
    if (g_backend.sse_fd >= 0) close(g_backend.sse_fd);
    g_backend.sse_fd = -1;
    g_backend.sse_len = 0;
    g_backend.sse_parse_fail_streak = 0;
    g_backend.next_retry_ms = mono_ms() + DEVUI_BACKEND_RETRY_MS;
}

static int trim_json_copy(const char *src, size_t len, char *dst, size_t cap, size_t *outlen)
{
    while (len && (*src == ' ' || *src == '\t' || *src == '\r' || *src == '\n')) {
        src++;
        len--;
    }
    while (len && (src[len - 1] == ' ' || src[len - 1] == '\t' ||
                   src[len - 1] == '\r' || src[len - 1] == '\n'))
        len--;
    if (len == 0 || len >= cap) return 0;
    memcpy(dst, src, len);
    dst[len] = 0;
    if (outlen) *outlen = len;
    return 1;
}

static int apply_snapshot_json(const char *json, size_t len)
{
    static char clean[DEVUI_STATE_BUF_MAX];
    devui_data_t parsed;
    size_t clean_len = 0;

    if (!trim_json_copy(json, len, clean, sizeof clean, &clean_len)) return -1;
    if (clean_len == g_backend.live_json_len &&
        memcmp(g_backend.live_json, clean, clean_len) == 0)
        return 0;
    if (!parse_snapshot(&parsed, clean)) return -1;
    memcpy(g_backend.live_json, clean, clean_len + 1);
    g_backend.live_json_len = clean_len;
    g_backend.live_data = parsed;
    g_backend.live_valid = 1;
    g_backend.live_version++;
    return 1;
}

static int fetch_state_http(void)
{
    static char resp[DEVUI_HTTP_BUF_MAX];
    char req[256];
    char *body;
    size_t n = 0;
    int fd = connect_tcp(DEVUI_BACKEND_HOST, DEVUI_BACKEND_PORT, DEVUI_BACKEND_IO_TIMEOUT_MS);

    if (fd < 0) return -1;
    snprintf(req, sizeof req,
             "GET %s HTTP/1.1\r\n"
             "Host: %s:%d\r\n"
             "Connection: close\r\n"
             "\r\n",
             DEVUI_BACKEND_STATE_PATH, DEVUI_BACKEND_HOST, DEVUI_BACKEND_PORT);
    if (!send_all(fd, req, strlen(req), DEVUI_BACKEND_IO_TIMEOUT_MS)) {
        close(fd);
        return -1;
    }
    for (;;) {
        ssize_t rd;
        if (n + 1 >= sizeof resp) {
            close(fd);
            return -1;
        }
        if (wait_fd_ready(fd, 0, DEVUI_BACKEND_IO_TIMEOUT_MS) <= 0) {
            close(fd);
            return -1;
        }
        rd = read(fd, resp + n, sizeof resp - 1 - n);
        if (rd == 0) break;
        if (rd < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return -1;
        }
        n += (size_t)rd;
    }
    close(fd);
    resp[n] = 0;
    if (strncmp(resp, "HTTP/1.1 200", 12) != 0 &&
        strncmp(resp, "HTTP/1.0 200", 12) != 0)
        return -1;
    body = strstr(resp, "\r\n\r\n");
    if (body) body += 4;
    else {
        body = strstr(resp, "\n\n");
        if (body) body += 2;
    }
    if (!body) return -1;
    return apply_snapshot_json(body, n - (size_t)(body - resp));
}

static size_t next_sse_event_bytes(const char *buf, size_t len)
{
    size_t line_start = 0;
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != '\n') continue;
        {
            size_t line_len = i - line_start;
            if (line_len == 0 || (line_len == 1 && buf[line_start] == '\r'))
                return i + 1;
        }
        line_start = i + 1;
    }
    return 0;
}

static int process_sse_event(const char *buf, size_t len)
{
    static char payload[DEVUI_STATE_BUF_MAX];
    char event_name[32];
    size_t line_start = 0;
    size_t payload_len = 0;

    event_name[0] = 0;
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != '\n') continue;
        {
            size_t line_len = i - line_start;
            const char *line = buf + line_start;
            if (line_len && line[line_len - 1] == '\r') line_len--;
            if (line_len >= 6 && !strncmp(line, "event:", 6)) {
                const char *v = line + 6;
                while ((size_t)(v - line) < line_len && *v == ' ') v++;
                {
                    size_t vn = line_len - (size_t)(v - line);
                    if (vn >= sizeof event_name) vn = sizeof event_name - 1;
                    memcpy(event_name, v, vn);
                    event_name[vn] = 0;
                }
            } else if (line_len >= 5 && !strncmp(line, "data:", 5)) {
                const char *v = line + 5;
                size_t vn;
                while ((size_t)(v - line) < line_len && *v == ' ') v++;
                vn = line_len - (size_t)(v - line);
                if (payload_len && payload_len + 1 < sizeof payload)
                    payload[payload_len++] = '\n';
                if (payload_len + vn >= sizeof payload) return 0;
                memcpy(payload + payload_len, v, vn);
                payload_len += vn;
            }
        }
        line_start = i + 1;
    }
    if (!payload_len) return 0;
    if (event_name[0] && strcmp(event_name, "state") != 0) return 0;
    payload[payload_len] = 0;

    int rc = apply_snapshot_json(payload, payload_len);
    if (rc < 0) {
        g_backend.sse_parse_fail_streak++;
        fprintf(stderr, "devui: SSE snapshot parse failed (%u/%d)\n",
                g_backend.sse_parse_fail_streak, DEVUI_SSE_MAX_PARSE_FAIL);
        return 0;
    }
    g_backend.sse_parse_fail_streak = 0;
    return rc;
}

static int process_sse_buffer(void)
{
    size_t consumed = 0;
    int changed = 0;

    for (;;) {
        size_t ev_len = next_sse_event_bytes(g_backend.sse_buf + consumed, g_backend.sse_len - consumed);
        if (!ev_len) break;
        changed |= process_sse_event(g_backend.sse_buf + consumed, ev_len);
        consumed += ev_len;
    }
    if (consumed) {
        memmove(g_backend.sse_buf, g_backend.sse_buf + consumed, g_backend.sse_len - consumed);
        g_backend.sse_len -= consumed;
    }
    return changed;
}

static int open_sse_stream(void)
{
    char req[256];
    char hdr[16384];
    size_t n = 0;
    int fd = connect_tcp(DEVUI_BACKEND_HOST, DEVUI_BACKEND_PORT, DEVUI_BACKEND_IO_TIMEOUT_MS);

    if (fd < 0) return -1;
    snprintf(req, sizeof req,
             "GET %s HTTP/1.1\r\n"
             "Host: %s:%d\r\n"
             "Accept: text/event-stream\r\n"
             "Cache-Control: no-cache\r\n"
             "Connection: keep-alive\r\n"
             "\r\n",
             DEVUI_BACKEND_EVENTS_PATH, DEVUI_BACKEND_HOST, DEVUI_BACKEND_PORT);
    if (!send_all(fd, req, strlen(req), DEVUI_BACKEND_IO_TIMEOUT_MS)) {
        close(fd);
        return -1;
    }
    for (;;) {
        char *body;
        ssize_t rd;
        if (n + 1 >= sizeof hdr) {
            close(fd);
            return -1;
        }
        if (wait_fd_ready(fd, 0, DEVUI_BACKEND_IO_TIMEOUT_MS) <= 0) {
            close(fd);
            return -1;
        }
        rd = read(fd, hdr + n, sizeof hdr - 1 - n);
        if (rd <= 0) {
            if (rd < 0 && errno == EINTR) continue;
            close(fd);
            return -1;
        }
        n += (size_t)rd;
        hdr[n] = 0;
        body = strstr(hdr, "\r\n\r\n");
        if (body) body += 4;
        else {
            body = strstr(hdr, "\n\n");
            if (body) body += 2;
        }
        if (body) {
            if (strncmp(hdr, "HTTP/1.1 200", 12) != 0 &&
                strncmp(hdr, "HTTP/1.0 200", 12) != 0) {
                close(fd);
                return -1;
            }
            if (set_nonblock(fd, 1) < 0) {
                close(fd);
                return -1;
            }
            g_backend.sse_fd = fd;
            g_backend.sse_len = n - (size_t)(body - hdr);
            if (g_backend.sse_len >= sizeof g_backend.sse_buf) {
                close_sse_stream();
                return -1;
            }
            memcpy(g_backend.sse_buf, body, g_backend.sse_len);
            g_backend.next_retry_ms = 0;
            g_backend.generation++;
            return 0;
        }
    }
}

/* Drop a live-but-unparseable SSE stream so data_backend_poll() reverts to
 * HTTP polling. Returns 1 when the stream was closed. */
static int sse_drop_if_unparseable(void)
{
    if (g_backend.sse_fd < 0 ||
        g_backend.sse_parse_fail_streak < DEVUI_SSE_MAX_PARSE_FAIL)
        return 0;
    fprintf(stderr,
            "devui: dropping SSE after %u consecutive parse failures; "
            "falling back to HTTP polling\n",
            g_backend.sse_parse_fail_streak);
    close_sse_stream();
    return 1;
}

static int drain_sse_stream(void)
{
    int changed = process_sse_buffer();
    if (sse_drop_if_unparseable()) return changed;

    while (g_backend.sse_fd >= 0) {
        ssize_t rd;
        if (g_backend.sse_len + 1 >= sizeof g_backend.sse_buf) {
            close_sse_stream();
            break;
        }
        rd = read(g_backend.sse_fd, g_backend.sse_buf + g_backend.sse_len,
                  sizeof g_backend.sse_buf - 1 - g_backend.sse_len);
        if (rd > 0) {
            g_backend.sse_len += (size_t)rd;
            g_backend.sse_buf[g_backend.sse_len] = 0;
            changed |= process_sse_buffer();
            if (sse_drop_if_unparseable()) break;
            continue;
        }
        if (rd == 0) {
            close_sse_stream();
            break;
        }
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        close_sse_stream();
        break;
    }
    return changed;
}

int data_backend_init(void)
{
    backend_init_once();
    (void)fetch_state_http();
    if (g_backend.live_valid) (void)data_backend_commit_latest();
    if (g_backend.sse_fd < 0 && open_sse_stream() < 0)
        g_backend.next_retry_ms = mono_ms() + DEVUI_BACKEND_RETRY_MS;
    return g_backend.current_valid;
}

int data_backend_poll(uint32_t now_ms)
{
    int changed = 0;

    backend_init_once();
    if (!g_backend.current_valid && !g_backend.live_valid)
        (void)data_backend_init();
    if (g_backend.sse_fd >= 0) {
        changed |= drain_sse_stream();
        /* If drain_sse_stream() gave up on an unparseable stream, pull one
         * HTTP snapshot now instead of waiting a full retry interval. */
        if (g_backend.sse_fd < 0 && fetch_state_http() > 0)
            changed = 1;
    }
    if (g_backend.sse_fd < 0 && now_ms >= g_backend.next_retry_ms) {
        if (open_sse_stream() == 0) {
            changed |= drain_sse_stream();
        } else {
            int http_changed = fetch_state_http();
            if (http_changed > 0) changed = 1;
            g_backend.next_retry_ms = now_ms + DEVUI_BACKEND_RETRY_MS;
        }
    }
    return changed;
}

int data_backend_commit_latest(void)
{
    backend_init_once();
    if (!g_backend.live_valid) return 0;
    if (g_backend.current_valid &&
        g_backend.committed_live_version == g_backend.live_version)
        return 0;
    g_backend.current_data = g_backend.live_data;
    g_backend.current_valid = 1;
    g_backend.committed_live_version = g_backend.live_version;
    return 1;
}

unsigned data_backend_generation(void)
{
    backend_init_once();
    return g_backend.generation;
}

void data_backend_close(void)
{
    backend_init_once();
    if (g_backend.sse_fd >= 0) close(g_backend.sse_fd);
    g_backend.sse_fd = -1;
    g_backend.sse_len = 0;
}

long data_ambient_light(int *enabled)
{
    backend_init_once();
    if (!g_backend.live_valid) {
        if (enabled) *enabled = -1;
        return -1;
    }
    if (enabled) *enabled = g_backend.live_data.als_enabled;
    return g_backend.live_data.als_lux;
}

const char *data_model_tag(void)
{
    backend_init_once();
    return g_backend.live_valid ? g_backend.live_data.model_tag : "";
}

/* ---- our own readings of the signal ----
 * The vendor's network service can be gone (card 1's values in /state are then old) or leave the 4G modules alone (theirs are
 * empty). topflow-linkd reads the modems itself then, and tells whether a card reached the internet at its last look. */
static pthread_mutex_t g_net_mu = PTHREAD_MUTEX_INITIALIZER;
typedef struct { int own[3], reach[3], up[3]; char nr_band[12]; devui_modem_t m[3]; } nets_t;
static nets_t g_net;
static volatile time_t g_net_seen;      /* somebody looks at the data: no questions while the screen is off */

static void *nets_run(void *arg)
{
    (void)arg;
    for (;;) {
        static char b[6000], a[5000], o[1600];
        if (time(NULL) - g_net_seen < 5) {
            nets_t n;
            memset(&n, 0, sizeof n);
            for (int i = 0; i < 3; i++) n.reach[i] = n.up[i] = -1;
            if (linkd_request("GET", "/dev/nets", NULL, b, sizeof b, 5000) == 200) {
                const char *p = a;
                if (json_get(b, "cards", a, sizeof a)) for (int i = 0; i < 3 && next_array_object(&p, o, sizeof o); i++) {
                    devui_modem_t *m = &n.m[i];
                    char net[1200], plmn[12];
                    n.reach[i] = (int)json_get_int(o, "reach", -1);
                    n.up[i] = (int)json_get_int(o, "up", -1);
                    if (!json_get(o, "net", net, sizeof net) || net[0] != '{') continue;
                    n.own[i] = 1;
                    getstr(net, "type", m->type, sizeof m->type);
                    getstr(net, "band", m->band, sizeof m->band);
                    getstr(net, "operator", m->oper, sizeof m->oper);
                    getstr(net, "plmn", plmn, sizeof plmn);
                    snprintf(m->plmn, sizeof m->plmn, "%s", plmn);
                    { char name[32]; snprintf(name, sizeof name, "%s", operator_shown(m->plmn, m->oper)); memcpy(m->oper, name, sizeof name); }
                    getstr(net, "nr_snr", m->nr_snr, sizeof m->nr_snr);
                    getstr(net, "lte_snr", m->lte_snr, sizeof m->lte_snr);
                    m->nr_rsrp = (int)json_get_int(net, "nr_rsrp", 0);
                    m->lte_rsrp = (int)json_get_int(net, "lte_rsrp", 0);
                    m->bars = (int)json_get_int(net, "bars", 0);
                    if (!i) getstr(net, "nr_band", n.nr_band, sizeof n.nr_band);
                }
            }
            pthread_mutex_lock(&g_net_mu);
            g_net = n;
            pthread_mutex_unlock(&g_net_mu);
        }
        usleep(3000 * 1000);
    }
    return NULL;
}

static int rsrp_ok(int v) { return v < 0 && v > -150 ? v : 0; }         /* 0, 32767, -32768: no reading */
static int no_net(const char *type) { return !strcasecmp(type, "NO_SERVICE") || strcasestr(type, "limit"); }
static void nets_in(devui_data_t *d)
{
    static int started;
    devui_modem_t *m0 = d->modem_n ? &d->modem[0] : NULL;
    int stale = 0;

    g_net_seen = time(NULL);
    if (!started) { pthread_t t; started = 1; if (!pthread_create(&t, NULL, nets_run, NULL)) pthread_detach(t); }
    pthread_mutex_lock(&g_net_mu);
    for (int i = 0; i < d->modem_n && i < 3; i++) {
        devui_modem_t *m = &d->modem[i], *n = &g_net.m[i];
        m->reach = m->wwan[0] && (!strstr(m->wwan, "connected") || strstr(m->wwan, "disconnected")) ? 0 : g_net.up[i] == 1 ? g_net.reach[i] : g_net.up[i] == 0 ? 0 : -1;
        if (!g_net.own[i]) continue;
        m->nr_rsrp = n->nr_rsrp; m->lte_rsrp = n->lte_rsrp;
        memcpy(m->nr_snr, n->nr_snr, sizeof m->nr_snr); memcpy(m->lte_snr, n->lte_snr, sizeof m->lte_snr);
        if (i) {
            memcpy(m->type, n->type, sizeof m->type); memcpy(m->band, n->band, sizeof m->band);
            memcpy(m->oper, n->oper, sizeof m->oper); memcpy(m->plmn, n->plmn, sizeof m->plmn); m->bars = n->bars;
        } else {
            stale = 1;
            memcpy(m->type, n->type, sizeof m->type); snprintf(d->net_type, sizeof d->net_type, "%s", n->type);
            if (!n->type[0]) m->band[0] = d->band[0] = d->nr_band[0] = 0;       /* nothing was heard: the old band is no news either */
            if (n->band[0]) { memcpy(m->band, n->band, sizeof m->band); snprintf(d->band, sizeof d->band, "%s", n->band); }
            if (g_net.nr_band[0]) snprintf(d->nr_band, sizeof d->nr_band, "%s", g_net.nr_band);
            d->nr_rsrp = n->nr_rsrp; d->lte_rsrp = n->lte_rsrp;
            snprintf(d->nr_snr, sizeof d->nr_snr, "%s", n->nr_snr); snprintf(d->lte_snr, sizeof d->lte_snr, "%s", n->lte_snr);
            d->nr_rsrq = d->nr_rssi = d->lte_rsrq = d->lte_rssi = d->bars = m->bars = 0;
        }
    }
    pthread_mutex_unlock(&g_net_mu);

    d->nr_rsrp = rsrp_ok(d->nr_rsrp); d->lte_rsrp = rsrp_ok(d->lte_rsrp);
    for (int i = 0; i < d->modem_n; i++) { d->modem[i].nr_rsrp = rsrp_ok(d->modem[i].nr_rsrp); d->modem[i].lte_rsrp = rsrp_ok(d->modem[i].lte_rsrp); }
    if (!strcasecmp(d->roaming, "International") || !strcasecmp(d->roaming, "Internal")) snprintf(d->roaming, sizeof d->roaming, "Roaming");
    if (!m0) return;
    /* the modem goes on saying NO_SERVICE while the card is online: what was reached a moment ago counts */
    if (no_net(d->net_type) && m0->reach == 1 && strstr(d->wan_status, "connected") && !strstr(d->wan_status, "dis"))
        snprintf(d->net_type, sizeof d->net_type, "%s", no_net(m0->type) ? "" : m0->type);
    /* the reading can be missing with the modem and be there with the network */
    if (!stale && strcasecmp(d->net_type, "NO_SERVICE") && !m0->nr_rsrp && !m0->lte_rsrp) {
        m0->nr_rsrp = d->nr_rsrp; m0->lte_rsrp = d->lte_rsrp;
        if (d->nr_rsrp) snprintf(m0->nr_snr, sizeof m0->nr_snr, "%s", d->nr_snr);
        if (d->lte_rsrp) snprintf(m0->lte_snr, sizeof m0->lte_snr, "%s", d->lte_snr);
        if (!m0->band[0]) snprintf(m0->band, sizeof m0->band, "%s", d->band);
    }
}

int data_refresh(devui_data_t *d)
{
    if (!d) return 0;
    backend_init_once();
    if (!g_backend.current_valid) (void)data_backend_init();
    if (!g_backend.current_valid) {
        memset(d, 0, sizeof *d);
        d->cpu_usage = -1;
        return 0;
    }
    *d = g_backend.current_data;
    sms_modules_in(d);
    nets_in(d);
    if (force_hsr_enabled()) d->hsr = 1;
    return 1;
}

int data_refresh_live(devui_data_t *d)
{
    if (!d) return 0;
    backend_init_once();
    if (!g_backend.live_valid) (void)data_backend_init();
    if (!g_backend.live_valid) {
        memset(d, 0, sizeof *d);
        d->cpu_usage = -1;
        return 0;
    }
    *d = g_backend.live_data;
    sms_modules_in(d);
    nets_in(d);
    if (force_hsr_enabled()) d->hsr = 1;
    return 1;
}

/* ---- datad request/control client ---- */

#ifndef DEVUI_CONTROL_TIMEOUT_MS
#define DEVUI_CONTROL_TIMEOUT_MS 30000
#endif

#ifndef DEVUI_RESPONSE_SLACK
#define DEVUI_RESPONSE_SLACK 16384
#endif

/* Decode a chunked transfer body in place; returns the decoded length. */
static size_t dechunk(char *body, size_t len)
{
    size_t in = 0, out = 0;

    while (in < len) {
        char *end;
        char *nl;
        unsigned long n = strtoul(body + in, &end, 16);
        if (end == body + in) break;
        nl = memchr(end, '\n', len - (size_t)(end - body));
        if (!nl) break;
        in = (size_t)(nl - body) + 1;
        if (n == 0) break;
        if (n > len - in) n = len - in;
        memmove(body + out, body + in, n);
        out += n;
        in += n;
        if (in < len && body[in] == '\r') in++;
        if (in < len && body[in] == '\n') in++;
    }
    body[out] = 0;
    return out;
}

static int request_to(int port, const char *method, const char *path, const char *body, const char *token,
                      char *out, size_t cap, int timeout_ms);

int datad_request(const char *method, const char *path, const char *body,
                  char *out, size_t cap, int timeout_ms)
{
    return request_to(DEVUI_BACKEND_PORT, method, path, body, NULL, out, cap, timeout_ms);
}

/* topflow-linkd, the eSIM service on this device */
int linkd_request(const char *method, const char *path, const char *body, char *out, size_t cap, int timeout_ms)
{
    return request_to(DEVUI_LINK_PORT, method, path, body, NULL, out, cap, timeout_ms);
}

/* The same with "Authorization: Bearer token"; some datad routes ask for it
 * even on the loopback address. */
int datad_request_auth(const char *method, const char *path, const char *body, const char *token,
                       char *out, size_t cap, int timeout_ms)
{
    return request_to(DEVUI_BACKEND_PORT, method, path, body, token, out, cap, timeout_ms);
}

static int request_to(int port, const char *method, const char *path, const char *body, const char *token,
                      char *out, size_t cap, int timeout_ms)
{
    size_t body_len = body ? strlen(body) : 0;
    size_t resp_cap = (out ? cap : 0) + DEVUI_RESPONSE_SLACK;
    size_t n = 0;
    char req[768];
    char *resp, *hdr_end, *payload;
    int fd, status = -1, req_len;

    if (out && cap) out[0] = 0;
    if (!method || !path) return -1;
    req_len = snprintf(req, sizeof req,
                       "%s %s HTTP/1.1\r\n"
                       "Host: %s:%d\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: %zu\r\n"
                       "%s%s%s"
                       "Connection: close\r\n"
                       "\r\n",
                       method, path, DEVUI_BACKEND_HOST, port, body_len,
                       token ? "Authorization: Bearer " : "", token ? token : "", token ? "\r\n" : "");
    if (req_len <= 0 || (size_t)req_len >= sizeof req) return -1;
    resp = malloc(resp_cap);
    if (!resp) return -1;
    fd = connect_tcp(DEVUI_BACKEND_HOST, port, DEVUI_BACKEND_IO_TIMEOUT_MS);
    if (fd < 0) {
        free(resp);
        return -1;
    }
    if (!send_all(fd, req, (size_t)req_len, timeout_ms) ||
        (body_len && !send_all(fd, body, body_len, timeout_ms))) {
        close(fd);
        free(resp);
        return -1;
    }
    for (;;) {
        ssize_t rd;
        if (n + 1 >= resp_cap) break;   /* keep what fits; the caller sees a truncated body */
        if (wait_fd_ready(fd, 0, timeout_ms) <= 0) {
            close(fd);
            free(resp);
            return -1;
        }
        rd = read(fd, resp + n, resp_cap - 1 - n);
        if (rd == 0) break;
        if (rd < 0) {
            if (errno == EINTR) continue;
            close(fd);
            free(resp);
            return -1;
        }
        n += (size_t)rd;
    }
    close(fd);
    resp[n] = 0;

    if (strncmp(resp, "HTTP/1.", 7) == 0 && n > 12)
        status = atoi(resp + 9);
    hdr_end = strstr(resp, "\r\n\r\n");
    if (status <= 0 || !hdr_end) {
        free(resp);
        return -1;
    }
    *hdr_end = 0;
    payload = hdr_end + 4;
    {
        size_t plen = n - (size_t)(payload - resp);
        if (strcasestr(resp, "\ntransfer-encoding: chunked"))
            plen = dechunk(payload, plen);
        if (out && cap) {
            if (plen >= cap) plen = cap - 1;
            memcpy(out, payload, plen);
            out[plen] = 0;
        }
    }
    free(resp);
    return status;
}

static int reply_ok(const char *reply)
{
    char ok[8];
    return reply && json_get(reply, "ok", ok, sizeof ok) && !strcmp(ok, "true");
}

/* Returns the HTTP status (-1 unreachable); *ok is set from the reply body. */
static int datad_post_json(const char *path, const char *body,
                           char *out, size_t cap, int timeout_ms, int *ok)
{
    char small[512];
    char *buf = out && cap ? out : small;
    size_t bcap = out && cap ? cap : sizeof small;
    int status = datad_request("POST", path, body, buf, bcap, timeout_ms);

    *ok = status == 200 && reply_ok(buf);
    return status;
}

static char *control_body(const char *action, const char *params_json)
{
    size_t len = strlen(action) + (params_json ? strlen(params_json) : 2) + 32;
    char *body = malloc(len);
    if (body)
        snprintf(body, len, "{\"action\":\"%s\",\"params\":%s}",
                 action, params_json && params_json[0] ? params_json : "{}");
    return body;
}

int datad_control(const char *action, const char *params_json,
                  char *out, size_t cap, int timeout_ms)
{
    char *body;
    int ok = 0;

    if (!action) return 0;
    body = control_body(action, params_json);
    if (!body) return 0;
    (void)datad_post_json("/control", body, out, cap, timeout_ms, &ok);
    free(body);
    return ok;
}

struct datad_job {
    char label[96];
    char *path;
    char *body;
    char *fallback;
};

static void run_fallback(const char *cmd)
{
    if (cmd && system(cmd) != 0)
        fprintf(stderr, "devui: fallback command failed: %s\n", cmd);
}

static void datad_job_free(struct datad_job *job)
{
    free(job->path);
    free(job->body);
    free(job->fallback);
    free(job);
}

static void *datad_job_run(void *arg)
{
    struct datad_job *job = arg;
    int ok = 0;
    int status = datad_post_json(job->path, job->body, NULL, 0,
                                 DEVUI_CONTROL_TIMEOUT_MS, &ok);

    if (!ok) {
        fprintf(stderr, "devui: datad %s failed (HTTP %d)\n", job->label, status);
        /* Only stand in for datad when it is not there to answer (down, or an
         * old build without the route/action). A refusal from a live datad is
         * deliberate, e.g. a Wi-Fi layout the firmware cannot start. */
        if (status < 0 || status == 404)
            run_fallback(job->fallback);
    }
    datad_job_free(job);
    return NULL;
}

static void datad_job_start(const char *label, const char *path, char *body,
                            const char *fallback_cmd)
{
    struct datad_job *job = calloc(1, sizeof *job);
    pthread_attr_t attr;
    pthread_t tid;

    if (!job || !body) {
        free(job);
        free(body);
        run_fallback(fallback_cmd);
        return;
    }
    snprintf(job->label, sizeof job->label, "%s", label);
    job->path = strdup(path);
    job->body = body;
    job->fallback = fallback_cmd ? strdup(fallback_cmd) : NULL;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (!job->path || pthread_create(&tid, &attr, datad_job_run, job) != 0) {
        run_fallback(fallback_cmd);
        datad_job_free(job);
    }
    pthread_attr_destroy(&attr);
}

void datad_control_async(const char *action, const char *params_json,
                         const char *fallback_cmd)
{
    if (!action) return;
    datad_job_start(action, "/control", control_body(action, params_json), fallback_cmd);
}

void datad_ubus_call_async(const char *service, const char *method,
                           const char *args_json, const char *fallback_cmd)
{
    char label[96];
    size_t len;
    char *body;

    if (!service || !method) return;
    len = strlen(service) + strlen(method) + (args_json ? strlen(args_json) : 2) + 48;
    body = malloc(len);
    if (body)
        snprintf(body, len, "{\"service\":\"%s\",\"method\":\"%s\",\"args\":%s}",
                 service, method, args_json && args_json[0] ? args_json : "{}");
    snprintf(label, sizeof label, "ubus %s.%s", service, method);
    datad_job_start(label, "/ubus/call", body, fallback_cmd);
}
