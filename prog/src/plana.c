/*
 * plana.c - see plana.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "plana.h"
#include "oper.h"
#include "island.h"
#include "json.h"
#include "qr.h"
#include "pinyin.h"
#include "icons.h"
#include "palette.h"
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern int  html_view_rect(const char *sel, int *x, int *y, int *w, int *h);
extern int  html_view_text_width_bold_px(const char *text, int size);
extern void html_view_fill_rect(int x, int y, int w, int h, int r, int g, int b, int a);
extern void html_view_arc(float cx, float cy, float rad, float th, float a0, float a1, int r, int g, int b, int a);
extern void html_view_fill_round_rect(int x, int y, int w, int h, int rad, int r, int g, int b, int a);
extern void html_view_polyline(int x, int y, int w, int h, const int *vals, int n,
                               int vmin, int vmax, int r, int g, int b, int thick, int fill_a);

#define GIB 1073741824.0
#define ARM_MS 4000
#define LEN(a) (sizeof (a) / sizeof (a)[0])

/* ------------------------------------------------------------------ text */

/* snprintf at the end of a buffer; never runs past it */
static void add(char *buf, size_t cap, const char *fmt, ...)
{
    size_t n = strlen(buf);
    va_list ap;
    if (n + 1 >= cap) return;
    va_start(ap, fmt);
    vsnprintf(buf + n, cap - n, fmt, ap);
    va_end(ap);
}

/* HTML text and attribute escaping. Names come from other people's devices. */
static const char *esc(char *dst, size_t cap, const char *s)
{
    size_t o = 0;
    for (; *s; s++) {
        const char *r = *s == '&' ? "&amp;" : *s == '<' ? "&lt;" : *s == '>' ? "&gt;" :
                        *s == '"' ? "&quot;" : *s == '\'' ? "&#39;" : NULL;
        size_t l = r ? strlen(r) : 1;
        if (o + l + 1 > cap) break;
        if (r) memcpy(dst + o, r, l); else dst[o] = (unsigned char)*s < 32 ? ' ' : *s;
        o += l;
    }
    dst[o] = 0;
    return dst;
}

/* Escaped text with a <br> wherever the next character would pass width:
 * the layout engine only breaks at spaces, and a password has none. */
static const char *wrap(char *dst, size_t cap, const char *s, int size, int width)
{
    char line[200];
    size_t l = 0, o = 0;
    line[0] = dst[0] = 0;
    while (*s) {
        char c[5], e[8];
        size_t n = 1;
        while (n < 4 && ((unsigned char)s[n] & 0xC0) == 0x80) n++;
        memcpy(c, s, n);
        c[n] = 0;
        s += n;
        if (l + n + 1 < sizeof line) { memcpy(line + l, c, n + 1); l += n; }
        esc(e, sizeof e, c);
        int brk = html_view_text_width_bold_px(line, size) > width;
        if (brk) { memcpy(line, c, n + 1); l = n; }
        if (o + strlen(e) + 5 > cap) break;
        o += (size_t)snprintf(dst + o, cap - o, "%s%s", brk ? "<br>" : "", e);
    }
    return dst;
}

static const char *jesc(char *dst, size_t cap, const char *s)
{
    size_t o = 0;
    for (; *s; s++) {
        char t[8];
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') snprintf(t, sizeof t, "\\%c", c);
        else if (c < 32) snprintf(t, sizeof t, "\\u%04x", c);
        else { t[0] = (char)c; t[1] = 0; }
        size_t l = strlen(t);
        if (o + l + 1 > cap) break;
        memcpy(dst + o, t, l);
        o += l;
    }
    dst[o] = 0;
    return dst;
}

static void set(char *dst, size_t cap, const char *s) { snprintf(dst, cap, "%s", s ? s : ""); }

/* next {...} of a JSON array; *pp moves past it */
static int next_obj(const char **pp, char *dst, size_t cap)
{
    const char *p = strchr(*pp, '{'), *s = p;
    int depth = 0, str = 0;
    if (!p) return 0;
    for (; *p; p++) {
        if (str) { if (*p == '\\' && p[1]) p++; else if (*p == '"') str = 0; continue; }
        if (*p == '"') str = 1;
        else if (*p == '{') depth++;
        else if (*p == '}' && --depth == 0) {
            size_t l = (size_t)(p - s) + 1;
            *pp = p + 1;
            if (l >= cap) { dst[0] = 0; return 1; }
            memcpy(dst, s, l);
            dst[l] = 0;
            return 1;
        }
    }
    return 0;
}

static int mac_ok(const char *m)
{
    if (strlen(m) != 17) return 0;
    for (int i = 0; i < 17; i++)
        if (i % 3 == 2 ? m[i] != ':' : !isxdigit((unsigned char)m[i])) return 0;
    return 1;
}

static void fmt_gb(char *o, size_t n, double bytes)
{
    double g = bytes / GIB;
    if (g >= 1) {
        snprintf(o, n, "%.1f", g);
        char *d = strstr(o, ".0");
        if (d && !d[2]) *d = 0;
        add(o, n, " GB");
    }
    else snprintf(o, n, "%.0f MB", bytes / 1048576.0);
}

/* ------------------------------------------------- state shared with the worker */

enum { AP_MAIN2, AP_MAIN5, AP_GUEST2, AP_GUEST5, AP_N };
static const char *const AP_SEC[AP_N] = { "main_2g", "main_5g", "guest_2g", "guest_5g" };
typedef struct { char ssid[36], key[68], enc[24]; int have, on, hidden; } ap_t;
typedef struct { char id[68], name[68], apn[132]; } prof_t;
#define PROF_MAX 12
#define CH_MAX 40
typedef struct { int channel, width, pct, ch_n, w_n; short ch[CH_MAX], w[6]; } radio_t;   /* 0/-1: unknown */
#define ES_MAX 16
typedef struct { char iccid[24], name[68], prov[68], nick[68]; int on; } esim_t;
#define ESN_MAX 24
typedef struct { char no[14], op[8], iccid[24], name[68], host[128], why[124]; long at; } esmsg_t;   /* a notification for the operator. no: n and its number on the card, or s and its number among those that went out */
typedef struct {                       /* topflow-linkd's GET /esim */
    int  have;                         /* 0 not asked yet, 1 ok, -1 the service does not answer */
    int  line, jline;                  /* whose card this is, and the job's */
    char card[12], msg[160], eid[36];
    long space, receipts, read_at;
    int  writable, reboot, n;
    esim_t p[ES_MAX];
    int  mn, told, retry;              /* m[] in all; told: this linkd knows notifications; retry: s to the next try of its own */
    esmsg_t m[ESN_MAX];
    int  id, pct, can_cancel, need_code;
    char kind[10], state[12], step[72], err[200], jiccid[24], jname[68], jprov[68];
} esims_t;

#define NETS_MAX 24
typedef struct {                       /* topflow-linkd's GET /dev: what it looks after itself */
    int  have;
    int  on[3], card[3], up[3], bonded, agg_path, data_off;   /* on: the card's data; card: the whole card (its radio). data_off: the mobile data switch is off */
    struct { int known, on, ratio, day; double plan, used; char label[32]; } acc[3];      /* one account per card */
    struct { char ip[48], country[8], city[48], asn[16], org[64]; double at; int n; struct { char name[24]; int ms; } to[6]; } ex;
    int  share, share_port, guest_today, ssh, adb, fota, conf_bad, press;  /* fota: ZTE's updates: -1 not known, 0 let in, 1 blocked, 2 only partly, 3 being installed. press: twice on the power key while dark: 0 nothing, 1 redial, 2 next node */
    int  guard, guarding, sms_left;
    struct { int manual, n; struct { char plmn[8], rat[8], name[48]; int state; } net[NETS_MAX]; } sel[3];    /* network choice, one per card */
    int  id, pct, jon;
    char kind[8], state[12], step[100], err[200], line[6];
    double down, up_, ping, jitter, used, sp_at;
    char stage[8], colo[8], country[8], sp_line[6], node[40];
    int  tlock, tn;                    /* the band picked by the signal tuning, 0 none */
    double tat;
    char tkind[4];
    struct { int band, ok, rsrp, best; double snr, score; } t[10];
} devs_t;

typedef struct { int have, ok, total, unread, max; char why[60], mark[48]; } smscard_t;       /* mark: how far its messages were seen */
typedef struct { int no, run, ok; char step[72], text[300]; } smsclr_t;       /* clearing: the latest one */
#define USE(d, i) ((d).on[i] && (d).card[i])     /* the card is on and so is its data */

typedef struct { int have, n, cn; struct { double t; char text[124]; } e[40];
             struct { char line[6], op[32], band[24]; int pci, rsrp, now; double cid, mbps, last; } c[24]; } logs_t;

typedef struct { char mac[18]; double down, up; int signal; } rate_t;
#define PX_NODES 80
typedef struct {                       /* topflow-linkd's GET /proxy */
    int  have, installed, on, state, kill, shut, strict, cut, dead, conns, n, total, nsub, ndirect, items, verdict, score, leak;   /* state: 0 off, 1 starting, 2 on, 3 down */
    char mode[8], err[200], jerr[200], job[12], step[64], now[96], chosen[96], pair[80], version[24];
    double up, down, checked;
    struct { char name[96], type[16]; int ms; } node[PX_NODES];
    struct { char name[40]; int count; } sub[8];
    char direct[32][18];
    struct { char k[24], v[124]; int l; } item[10];
    int  npin; struct { char mac[18], node[96]; } pin[32];        /* devices kept on one node */
    int  lan, tc, nlan;                                            /* GET /lan: lan 1 ok, -1 no answer */
    int  rules, share;                                             /* how 分流 shares out: by where it goes, or over the cards */
    struct { char mac[18]; int line, down, up, routed, limited; } dl[32];
    int  nvia, via[2], outup[3], outnow, usual;                    /* 节点出站: the cards chosen; the card in use, and without a choice: 0..2, 3 several, -1 none */
} proxy_t;

#define ST_ACTS 48
typedef struct {                       /* topflow-linkd's GET /stats/screen: a page it lays out itself */
    int  have, n, news, fo;            /* have: 1 ok, -1 no answer */
    char page[12];                     /* which one: hub, rank ... */
    char html[30000];
    struct { char path[24], body[160], confirm[64]; } a[ST_ACTS];      /* what its act:x:sa:N links post */
} stpage_t;

typedef struct {
    ap_t ap[AP_N];
    int  wifi;                         /* 0 not read yet, 1 ok, -1 failed */
    int  guest_minutes, guest_clients; /* -1 unknown */
    long guest_left;                   /* seconds, -1 unknown or no limit */
    int  apn, apn_slot, apn_mode;      /* apn: as wifi */
    prof_t autop, prof[PROF_MAX];
    int  prof_n;
    char apn_on[68];
    int  radio;                        /* as wifi */
    radio_t rad[2];                    /* 2.4 GHz, 5 GHz */
    int  charge, charge_off, charge_hold, charge_min;      /* charge: 1 supported, -1 not */
    int  rec, rec_on, rec_boot, rec_redials;               /* rec: 1 ok, -1 failed, -2 no token */
    int  rec_every, rec_fails, rec_cool, rec_max;
    char rec_state[24], rec_urls[900];
    int  nat, nat_level, nat_dev;      /* nat: 1 have a result, -1 failed */
    char nat_type[24], nat_err[20];
    int  sim, sim_src[3];              /* sim: as wifi; per modem 0 the card in the tray, 1 the built-in one, -1 unknown */
    esims_t es;
    devs_t dv;
    logs_t lg;       /* the log and the masts */
    proxy_t px;
    smscard_t sm[3];                   /* the cards' messages; [0] only while their page is open */
    smsclr_t smk;
    stpage_t st;
    struct { int have, n; rate_t c[48]; } sp;        /* speed per device */
    char busy[72];                     /* shown while a job runs */
    char msg[96];                      /* finished job */
    unsigned msg_no;
} shared_t;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv = PTHREAD_COND_INITIALIZER;
static shared_t g_sh = { .guest_minutes = -1, .guest_clients = -1, .guest_left = -1, .apn_slot = 1, .sim_src = { -1, -1, -1 } };
static unsigned g_gen;                 /* bumped with every change of g_sh */
static shared_t S;                     /* the UI thread's copy */

enum { J_CTL, J_WIFI_LOAD, J_WIFI_SAVE, J_APN_LOAD, J_RADIO_LOAD, J_CHARGE_LOAD, J_REC_LOAD, J_REC_SAVE, J_NAT_LOAD, J_NAT_RUN, J_SIM_LOAD, J_SIM_SET, J_ES_LOAD, J_ES_DO, J_DV_LOAD, J_DV_DO, J_LG_LOAD, J_SP_LOAD, J_PX_LOAD, J_PX_DO, J_ST_LOAD, J_ST_DO, J_SMS_LOAD, J_SMS_DO };
typedef struct {
    int  kind, slot, guest, mask;      /* mask: which AP_* sections */
    int  chain;                        /* skip when the job before it failed */
    int  after;                        /* J_* to run next when this worked, -1 none */
    int  wait_ms;
    char action[40], params[1400], ok[72], busy[72];
    char field[8], value[72];
} job_t;
#define JOBS 8
static job_t g_job[JOBS];
static int   g_jhead, g_jn;

static int push(const job_t *j)
{
    int ok = 0;
    pthread_mutex_lock(&g_mu);
    if (g_jn < JOBS) {
        g_job[(g_jhead + g_jn++) % JOBS] = *j;
        if (j->busy[0] && !g_sh.busy[0]) { set(g_sh.busy, sizeof g_sh.busy, j->busy); g_gen++; }
        pthread_cond_signal(&g_cv);
        ok = 1;
    }
    pthread_mutex_unlock(&g_mu);
    return ok;
}

static job_t job(int kind)
{
    job_t j;
    memset(&j, 0, sizeof j);
    j.kind = kind;
    j.after = -1;
    j.wait_ms = 15000;
    return j;
}

static void push_load(int kind, int slot)
{
    job_t j = job(kind);
    j.slot = slot;
    (void)push(&j);
}

static void control(const char *action, const char *ok, const char *busy, int after, const char *fmt, ...)
{
    job_t j = job(J_CTL);
    va_list ap;
    set(j.action, sizeof j.action, action);
    set(j.ok, sizeof j.ok, ok);
    set(j.busy, sizeof j.busy, busy);
    j.after = after;
    va_start(ap, fmt);
    vsnprintf(j.params, sizeof j.params, fmt, ap);
    va_end(ap);
    (void)push(&j);
}

/* ------------------------------------------------------------------ worker */

static char W[65536];                  /* reply buffer, worker thread only */

static void say(const char *m)
{
    pthread_mutex_lock(&g_mu);
    set(g_sh.msg, sizeof g_sh.msg, m);
    g_sh.msg_no++;
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

static void busy(const char *m)
{
    pthread_mutex_lock(&g_mu);
    if (strcmp(g_sh.busy, m)) { set(g_sh.busy, sizeof g_sh.busy, m); g_gen++; }
    pthread_mutex_unlock(&g_mu);
}

/* datad's error reply in plain words */
static const char *why(const char *reply)
{
    static char out[96];
    char err[600], code[48] = "", m[300] = "";
    if (!reply[0]) return "失败：无法连接后端 zwrt-datad";
    if (json_get(reply, "error", err, sizeof err)) {
        (void)json_get(err, "code", code, sizeof code);
        (void)json_get(err, "message", m, sizeof m);
    }
    if (!strcmp(code, "wifi_acl_allow_mode")) return "请先在网页后台关闭白名单";
    if (!strcmp(code, "device_session_expired")) return "后台登录已失效，请用手机重新登录";
    if (!strcmp(code, "operation_busy")) return "设备正忙，请稍后再试";
    if (!strcmp(m, "oem_schedule_enabled")) return "请先在网页后台关闭原厂定时重新启动";
    if (!strcmp(m, "device_clock_unavailable")) return "设备时间未校准，请联网后重试";
    if (strstr(m, "dBm policy")) return "已设置固定功率，请先恢复原厂设置";
    if (strstr(m, "reload failed")) return "已保存，但无线局域网未重新启动，请重新启动设备";
    if (!strcmp(code, "invalid_parameter")) return "未保存：设备拒绝该设置";
    snprintf(out, sizeof out, "操作失败，请重试");
    return out;
}

static int call(const char *action, const char *params, int ms)
{
    W[0] = 0;
    return datad_control(action, params && params[0] ? params : NULL, W, sizeof W, ms);
}

static int ubus(const char *service, const char *method, const char *args, char *res, size_t cap)
{
    char body[300];
    snprintf(body, sizeof body, "{\"service\":\"%s\",\"method\":\"%s\",\"args\":%s}", service, method, args);
    W[0] = 0;
    if (datad_request("POST", "/ubus/call", body, W, sizeof W, 6000) != 200) return 0;
    return json_get(W, "result", res, cap);
}

static void ap_read(ap_t *a, const char *o)
{
    char v[8];
    a->have = json_get(o, "ssid", a->ssid, sizeof a->ssid) && a->ssid[0];
    if (!json_get(o, "key", a->key, sizeof a->key)) a->key[0] = 0;
    if (!json_get(o, "encryption", a->enc, sizeof a->enc)) a->enc[0] = 0;
    if (!strcmp(a->enc, "none")) a->key[0] = 0;
    a->on = !(json_get(o, "disabled", v, sizeof v) && !strcmp(v, "1"));
    a->hidden = json_get(o, "hidden", v, sizeof v) && !strcmp(v, "1");
}

static void wifi_load(void)
{
    static char res[16384], obj[2048];
    ap_t ap[AP_N];
    int minutes = -1, clients = -1, ok;
    long left = -1;

    memset(ap, 0, sizeof ap);
    ok = call("wifi.status", NULL, 4000) && json_get(W, "result", res, sizeof res);
    if (ok)
        for (int i = AP_MAIN2; i <= AP_MAIN5; i++)
            if (json_get(res, AP_SEC[i], obj, sizeof obj)) ap_read(&ap[i], obj);
    /* datad's guest status leaves the password out; the section itself has it */
    for (int i = AP_GUEST2; i <= AP_GUEST5; i++) {
        char args[64];
        snprintf(args, sizeof args, "{\"config\":\"wireless\",\"section\":\"%s\"}", AP_SEC[i]);
        if (ubus("uci", "get", args, res, sizeof res) && json_get(res, "values", obj, sizeof obj))
            ap_read(&ap[i], obj);
    }
    if (call("wifi.guest.status", NULL, 4000) && json_get(W, "result", res, sizeof res)) {
        static char list[8192];
        minutes = (int)json_get_int(res, "active_time_minutes", -1);
        if (json_get(res, "guests", list, sizeof list)) {
            const char *p = list;
            while (next_obj(&p, obj, sizeof obj)) {
                char sec[16], on[8];
                long l = json_get_int(obj, "left_seconds", -1), c = json_get_int(obj, "clients", -1);
                if (!json_get(obj, "section", sec, sizeof sec)) continue;
                for (int i = AP_GUEST2; i <= AP_GUEST5; i++)
                    if (!strcmp(sec, AP_SEC[i]) && json_get(obj, "enabled", on, sizeof on) && strcmp(on, "null"))
                        ap[i].on = !strcmp(on, "true");
                if (l > left) left = l;
                if (c >= 0) clients = (clients < 0 ? 0 : clients) + (int)c;
            }
        }
    }
    pthread_mutex_lock(&g_mu);
    if (ok) memcpy(g_sh.ap, ap, sizeof ap);
    g_sh.wifi = ok ? 1 : g_sh.wifi == 1 ? 1 : -1;
    g_sh.guest_minutes = minutes;
    g_sh.guest_clients = clients;
    g_sh.guest_left = left;
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

static void text_of(const char *obj, const char *key, char *out, size_t cap);
static int yes(const char *obj, const char *key);
/* Card 1's APNs are the vendor's list. The vendor keeps only one for each 4G module, so those are topflow-linkd's */
#define APN_CARD(slot) ((slot) == 201 ? "4G1" : "4G2")
static void apn_load4(int slot)
{
    static char list[16000], obj[600];
    prof_t prof[PROF_MAX], autop;
    char path[32], on[68] = "";
    int n = 0, ok;

    memset(prof, 0, sizeof prof);
    memset(&autop, 0, sizeof autop);
    snprintf(path, sizeof path, "/dev/apn?card=%s", APN_CARD(slot));
    W[0] = 0;
    ok = linkd_request("GET", path, NULL, W, sizeof W, 20000) == 200 && yes(W, "ok");
    if (ok) {
        const char *p = list;
        text_of(W, "on", on, sizeof on);
        text_of(W, "now", autop.apn, sizeof autop.apn);
        if (json_get(W, "list", list, sizeof list)) while (n < PROF_MAX && next_obj(&p, obj, sizeof obj)) {
            text_of(obj, "id", prof[n].id, sizeof prof[n].id);
            text_of(obj, "name", prof[n].name, sizeof prof[n].name);
            text_of(obj, "apn", prof[n].apn, sizeof prof[n].apn);
            n++;
        }
    }
    pthread_mutex_lock(&g_mu);
    if (g_sh.apn_slot == slot) {       /* else another card was picked meanwhile */
        g_sh.apn = ok ? 1 : -1;
        g_sh.apn_mode = on[0] != 0;
        g_sh.autop = autop;
        memcpy(g_sh.prof, prof, sizeof prof);
        g_sh.prof_n = n;
        set(g_sh.apn_on, sizeof g_sh.apn_on, on);
        g_gen++;
    }
    pthread_mutex_unlock(&g_mu);
}

static void apn_load(int slot)
{
    if (slot != 1) { apn_load4(slot); return; }
    static char res[32768], list[32768], obj[2048];
    char args[32], mode[8];
    prof_t prof[PROF_MAX], autop;
    char on[68] = "";
    int n = 0, ok = 1, m = 0;

    memset(prof, 0, sizeof prof);
    memset(&autop, 0, sizeof autop);
    snprintf(args, sizeof args, "{\"slotId\":%d}", slot);
    ok = ubus("zwrt_apn_object", "get_apn_mode", args, res, sizeof res) && json_get(res, "apn_mode", mode, sizeof mode);
    if (ok) m = atoi(mode);
    if (ok && ubus("zwrt_apn_object", "getAutoApnList", args, res, sizeof res) &&
        json_get(res, "apnListArray", list, sizeof list)) {
        const char *p = list;
        if (next_obj(&p, obj, sizeof obj)) (void)json_get(obj, "wanapn", autop.apn, sizeof autop.apn);
    }
    if (ok && ubus("zwrt_apn_object", "getManuApnList", args, res, sizeof res) &&
        json_get(res, "apnListArray", list, sizeof list)) {
        const char *p = list;
        while (n < PROF_MAX && next_obj(&p, obj, sizeof obj)) {
            if (!json_get(obj, "profileId", prof[n].id, sizeof prof[n].id) || !prof[n].id[0]) continue;
            (void)json_get(obj, "profilename", prof[n].name, sizeof prof[n].name);
            (void)json_get(obj, "wanapn", prof[n].apn, sizeof prof[n].apn);
            n++;
        }
    }
    if (ok && ubus("zwrt_apn_object", "get_enabled_manu_apn_id", args, res, sizeof res))
        (void)json_get(res, "profileId", on, sizeof on);
    pthread_mutex_lock(&g_mu);
    g_sh.apn = ok ? 1 : -1;
    g_sh.apn_slot = slot;
    g_sh.apn_mode = m;
    g_sh.autop = autop;
    memcpy(g_sh.prof, prof, sizeof prof);
    g_sh.prof_n = n;
    set(g_sh.apn_on, sizeof g_sh.apn_on, on);
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

/* Which card each modem uses. The vendor numbers them 0 (tray) and 1 (built in); the external
 * modems count the other way round: v3t_2 is 4G1, v3t_1 is 4G2. An empty field means "not known",
 * never the tray. The replies hold card numbers: only the two digits are kept. */
static const char *const SIM_ID[3] = { "5G", "4G1", "4G2" };         /* for the services */
static const char *const SIM_NAME[3] = { "卡 1", "卡 2", "卡 3" };      /* for people */
const char *pa_card_name(const char *id) { for (int i = 0; i < 3; i++) if (!strcmp(id, SIM_ID[i])) return SIM_NAME[i]; return id; }
static const char *const SIM_SRC[2] = { "实体卡", "内置卡" };

static int sim_read(int src[3])
{
    static char res[16384];
    char v[8];
    int ok = 0;

    src[0] = src[1] = src[2] = -1;
    if (ubus("zwrt_zte_mdm.api", "get_sim_info", "{}", res, sizeof res)) {
        ok = 1;
        if (json_get(res, "st_slot", v, sizeof v) && (v[0] == '0' || v[0] == '1') && !v[1]) src[0] = v[0] - '0';
        else if (json_get(res, "current_sim_slot", v, sizeof v) && (v[0] == '1' || v[0] == '2') && !v[1]) src[0] = v[0] - '1';
    }
    if (ubus("zwrt_zte_mdm.api", "get_v3t_sim_info", "{}", res, sizeof res)) {
        ok = 1;
        if (json_get(res, "v3t_2_st_slot", v, sizeof v) && (v[0] == '0' || v[0] == '1') && !v[1]) src[1] = v[0] - '0';
        if (json_get(res, "v3t_1_st_slot", v, sizeof v) && (v[0] == '0' || v[0] == '1') && !v[1]) src[2] = v[0] - '0';
    }
    memset(res, 0, sizeof res);
    memset(W, 0, sizeof W);
    return ok;
}

static void sim_keep(int ok, const int src[3])
{
    pthread_mutex_lock(&g_mu);
    g_sh.sim = ok ? 1 : g_sh.sim == 1 ? 1 : -1;
    if (ok) memcpy(g_sh.sim_src, src, sizeof g_sh.sim_src);
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

static void sim_load(void)
{
    int src[3], ok = sim_read(src);
    sim_keep(ok, src);
}

/* One request, then only the vendor's own answer counts: a reply can fail after the switch went through. */
static void sim_set(int i, int want)
{
    char body[220], msg[96];
    int src[3], rc, done = 0;

    if (i == 0)
        snprintf(body, sizeof body, "{\"service\":\"zwrt_zte_mdm.api\",\"method\":\"sim_switch_slot\",\"args\":{\"slot\":%d}}", want);
    else
        snprintf(body, sizeof body, "{\"service\":\"zwrt_zte_mdm.api\",\"method\":\"sub_modem_switch_slot\",\"args\":{\"sub_modem_num\":%d,\"sub_modem_slot\":%d}}", i == 1 ? 1 : 0, want);
    W[0] = 0;
    rc = datad_request("POST", "/ubus/call", body, W, sizeof W, 12000);
    for (int k = 0; k < (rc == 200 ? 12 : 4) && !done; k++) {
        struct timespec t = { 1, 500000000L };
        nanosleep(&t, NULL);
        if (sim_read(src)) { sim_keep(1, src); done = src[i] == want; }
    }
    if (done) snprintf(msg, sizeof msg, "%s 已切换为%s", SIM_NAME[i], SIM_SRC[want]);
    else if (rc == 200) snprintf(msg, sizeof msg, "%s 切换未完成，请稍后查看", SIM_NAME[i]);
    else snprintf(msg, sizeof msg, rc > 0 ? "%s 切换失败，设备拒绝该设置" : "切换失败：无法连接后端 zwrt-datad", SIM_NAME[i]);
    say(msg);
}

/* ---- eSIM: topflow-linkd does the work, this only asks and shows ---- */

static int yes(const char *o, const char *k)
{
    char v[8];
    return json_get(o, k, v, sizeof v) && !strcmp(v, "true");
}

static void text_of(const char *o, const char *k, char *dst, size_t cap)
{
    if (!json_get(o, k, dst, cap) || !strcmp(dst, "null")) dst[0] = 0;
}

static int line_of(const char *o)
{
    char v[8];
    text_of(o, "line", v, sizeof v);
    return !strcmp(v, SIM_ID[1]) ? 1 : !strcmp(v, SIM_ID[2]) ? 2 : 0;
}

/* path NULL: just look. Returns 1 when the service took it. */
static int esim_ask(int line, const char *path, const char *body)
{
    static esims_t e;
    static char list[24000], o[1400];
    char look[24];
    int rc;

    snprintf(look, sizeof look, "/esim?line=%s", SIM_ID[line]);
    memset(&e, 0, sizeof e);
    W[0] = 0;
    rc = linkd_request(path ? "POST" : "GET", path ? path : look, body, W, sizeof W, 8000);
    if (rc == 200 && json_get(W, "card", e.card, sizeof e.card)) {
        e.have = 1;
        e.line = line_of(W);
        text_of(W, "message", e.msg, sizeof e.msg);
        text_of(W, "eid", e.eid, sizeof e.eid);
        e.space = json_get_int(W, "free", 0);
        e.receipts = json_get_int(W, "receipts", 0);
        e.read_at = json_get_int(W, "read_at", 0);
        e.writable = yes(W, "writable");
        e.reboot = yes(W, "reboot_needed");
        if (json_get(W, "profiles", list, sizeof list)) {
            const char *p = list;
            while (e.n < ES_MAX && next_obj(&p, o, sizeof o)) {
                esim_t *q = &e.p[e.n];
                if (!json_get(o, "iccid", q->iccid, sizeof q->iccid) || strspn(q->iccid, "0123456789ABCDEFabcdef") != strlen(q->iccid) || !q->iccid[0]) continue;
                text_of(o, "name", q->name, sizeof q->name);
                text_of(o, "provider", q->prov, sizeof q->prov);
                text_of(o, "nickname", q->nick, sizeof q->nick);
                q->on = yes(o, "enabled");
                e.n++;
            }
        }
        e.retry = (int)json_get_int(W, "retry_in", 0);
        for (int k = 0; k < 2; k++) {
            const char *p = list;
            if (!json_get(W, k ? "sent" : "notes", list, sizeof list)) continue;
            e.told = 1;
            while (e.mn < (k ? ESN_MAX : ESN_MAX - 8) && next_obj(&p, o, sizeof o)) {
                esmsg_t *q = &e.m[e.mn];
                long no = json_get_int(o, k ? "id" : "seq", 0);
                if (no <= 0) continue;
                snprintf(q->no, sizeof q->no, "%c%ld", k ? 's' : 'n', no);
                text_of(o, "op", q->op, sizeof q->op);
                text_of(o, "iccid", q->iccid, sizeof q->iccid);
                text_of(o, "name", q->name, sizeof q->name);
                text_of(o, "host", q->host, sizeof q->host);
                text_of(o, "why", q->why, sizeof q->why);
                q->at = json_get_int(o, "at", 0);
                e.mn++;
            }
        }
        if (json_get(W, "job", o, sizeof o) && o[0] == '{') {
            e.id = (int)json_get_int(o, "id", 0);
            e.jline = line_of(o);
            e.pct = (int)json_get_int(o, "percent", 0);
            e.can_cancel = yes(o, "can_cancel");
            e.need_code = yes(o, "need_code");
            text_of(o, "kind", e.kind, sizeof e.kind);
            text_of(o, "state", e.state, sizeof e.state);
            text_of(o, "step", e.step, sizeof e.step);
            text_of(o, "error", e.err, sizeof e.err);
            text_of(o, "iccid", e.jiccid, sizeof e.jiccid);
            text_of(o, "name", e.jname, sizeof e.jname);
            text_of(o, "provider", e.jprov, sizeof e.jprov);
        }
    } else if (path) {
        char m[96];
        if (rc > 0 && json_get(W, "error", m, sizeof m) && m[0]) say(m);
        else say("eSIM 服务无响应，请重试");
        return 0;
    }
    pthread_mutex_lock(&g_mu);
    if (rc == 200) { if (memcmp(&g_sh.es, &e, sizeof e)) { g_sh.es = e; g_gen++; } }
    else if (g_sh.es.have != -1) { g_sh.es.have = -1; g_gen++; }
    pthread_mutex_unlock(&g_mu);
    return rc == 200;
}

/* The same for the links, the plan, network search and text messages. ok: said when it was taken at once. */
static void dev_ask(const char *path, const char *body, const char *ok)
{
    static devs_t e;
    static char part[8000], o[400];
    char v[40];
    int rc;

    memset(&e, 0, sizeof e);
    W[0] = 0;
    rc = linkd_request(path ? "POST" : "GET", path ? path : "/dev", body, W, sizeof W, 20000);
    if (rc == 200 && json_get(W, "lines", part, sizeof part)) {
        const char *p = part;
        int i = 0;
        e.have = 1;
        e.bonded = (int)json_get_int(W, "bonded", -1);
        e.data_off = yes(W, "data_off");
        {
            char tp[2400], tr[2000], one[200], tv[32];
            const char *q;
            if (json_get(W, "tune", tp, sizeof tp)) {
            e.tlock = (int)json_get_int(tp, "locked", 0);
            text_of(tp, "kind", e.tkind, sizeof e.tkind);
            if (json_get(tp, "at", tv, sizeof tv)) e.tat = atof(tv);
            if (json_get(tp, "tried", tr, sizeof tr)) for (q = tr; e.tn < 10 && next_obj(&q, one, sizeof one); e.tn++) {
                e.t[e.tn].band = (int)json_get_int(one, "band", 0); e.t[e.tn].ok = yes(one, "ok"); e.t[e.tn].best = yes(one, "best");
                e.t[e.tn].rsrp = (int)json_get_int(one, "rsrp", 0);
                if (json_get(one, "snr", tv, sizeof tv)) e.t[e.tn].snr = atof(tv);
                if (json_get(one, "score", tv, sizeof tv)) e.t[e.tn].score = atof(tv);
            }
            }
        }
        while (i < 3 && next_obj(&p, o, sizeof o)) { char cv[8]; e.on[i] = yes(o, "on"); e.card[i] = !json_get(o, "card", cv, sizeof cv) || !strcmp(cv, "true"); e.up[i++] = (int)json_get_int(o, "up", -1); }
        if (json_get(W, "accounts", part, sizeof part)) for (p = part, i = 0; i < 3 && next_obj(&p, o, sizeof o); i++) {
            e.acc[i].known = yes(o, "known");
            e.acc[i].on = yes(o, "on");
            e.acc[i].ratio = (int)json_get_int(o, "ratio", 80);
            e.acc[i].day = (int)json_get_int(o, "day", 1);
            if (json_get(o, "plan", v, sizeof v)) e.acc[i].plan = atof(v);
            if (json_get(o, "used", v, sizeof v)) e.acc[i].used = atof(v);
            text_of(o, "label", e.acc[i].label, sizeof e.acc[0].label);
        }
        if (json_get(W, "exit", part, sizeof part)) {
            static char list[1400];
            text_of(part, "ip", e.ex.ip, sizeof e.ex.ip);
            text_of(part, "country", e.ex.country, sizeof e.ex.country);
            text_of(part, "city", e.ex.city, sizeof e.ex.city);
            text_of(part, "asn", e.ex.asn, sizeof e.ex.asn);
            text_of(part, "org", e.ex.org, sizeof e.ex.org);
            if (json_get(part, "at", v, sizeof v)) e.ex.at = atof(v);
            if (json_get(part, "to", list, sizeof list)) for (p = list; e.ex.n < 6 && next_obj(&p, o, sizeof o); e.ex.n++) {
                text_of(o, "name", e.ex.to[e.ex.n].name, sizeof e.ex.to[0].name);
                e.ex.to[e.ex.n].ms = (int)json_get_int(o, "ms", -2);
            }
        }
        e.share = yes(W, "share");
        e.share_port = (int)json_get_int(W, "share_port", 18080);
        e.guest_today = yes(W, "guest_today");
        e.ssh = (int)json_get_int(W, "ssh", -1);
        e.adb = (int)json_get_int(W, "adb", -1);
        e.fota = -1;
        if (json_get(W, "fota", o, sizeof o)) e.fota = yes(o, "installing") ? 3 : !yes(o, "block") ? 0 : yes(o, "ok") ? 1 : 2;
        e.conf_bad = yes(W, "config_bad");
        if (json_get(W, "screen", o, sizeof o)) { text_of(o, "sleep_double_press", v, sizeof v); e.press = !strcmp(v, "redial") ? 1 : !strcmp(v, "node") ? 2 : 0; }
        if (json_get(W, "sms", o, sizeof o)) { e.guard = yes(o, "guard"); e.guarding = yes(o, "guarding"); e.sms_left = (int)json_get_int(o, "left", 0); }
        for (i = 0; i < 3; i++) e.sel[i].manual = -1;
        {
            static char all[24000], one[8000], list[7800];
            const char *a = all;
            if (json_get(W, "selects", all, sizeof all)) for (i = 0; i < 3 && next_obj(&a, one, sizeof one); i++) {
                e.sel[i].manual = (int)json_get_int(one, "manual", -1);
                if (json_get(one, "list", list, sizeof list)) for (p = list; e.sel[i].n < NETS_MAX && next_obj(&p, o, sizeof o); e.sel[i].n++) {
                    int k = e.sel[i].n;
                    text_of(o, "plmn", e.sel[i].net[k].plmn, sizeof e.sel[0].net[0].plmn);
                    text_of(o, "rat", e.sel[i].net[k].rat, sizeof e.sel[0].net[0].rat);
                    text_of(o, "name", e.sel[i].net[k].name, sizeof e.sel[0].net[0].name);
                    e.sel[i].net[k].state = (int)json_get_int(o, "state", 0);
                }
            }
        }
        if (json_get(W, "speed", o, sizeof o)) {
            static const char *const K[] = { "down", "up", "ping", "jitter", "used", "at" };
            double *const to[] = { &e.down, &e.up_, &e.ping, &e.jitter, &e.used, &e.sp_at };
            for (size_t k = 0; k < LEN(K); k++) if (json_get(o, K[k], v, sizeof v)) *to[k] = atof(v);
            text_of(o, "stage", e.stage, sizeof e.stage);
            text_of(o, "colo", e.colo, sizeof e.colo);
            text_of(o, "node", e.node, sizeof e.node);
            text_of(o, "country", e.country, sizeof e.country);
            text_of(o, "line", e.sp_line, sizeof e.sp_line);
        }
        if (json_get(W, "job", part, sizeof part)) {
            e.id = (int)json_get_int(part, "id", 0);
            e.pct = (int)json_get_int(part, "percent", 0);
            e.jon = yes(part, "on");
            text_of(part, "kind", e.kind, sizeof e.kind);
            text_of(part, "state", e.state, sizeof e.state);
            text_of(part, "step", e.step, sizeof e.step);
            text_of(part, "error", e.err, sizeof e.err);
            text_of(part, "line", e.line, sizeof e.line);
        }
        if (path && ok && ok[0]) say(ok);
    } else if (path) {
        char m[96];
        if (rc > 0 && json_get(W, "error", m, sizeof m) && m[0]) say(m);
        else say("设备服务无响应，请重试");
        return;
    }
    pthread_mutex_lock(&g_mu);
    if (rc == 200) { if (memcmp(&g_sh.dv, &e, sizeof e)) { g_sh.dv = e; g_gen++; } }
    else if (g_sh.dv.have != -1) { g_sh.dv.have = -1; g_gen++; }
    pthread_mutex_unlock(&g_mu);
}

static void log_load(void)              /* what happened, and the masts seen */
{
    static char list[24000], o[500];
    static logs_t e;
    char v[40];
    const char *p;
    memset(&e, 0, sizeof e);
    W[0] = 0;
    if (linkd_request("GET", "/dev/log", NULL, W, sizeof W, 8000) == 200) {
        e.have = 1;
        if (json_get(W, "log", list, sizeof list)) for (p = list; e.n < (int)LEN(e.e) && next_obj(&p, o, sizeof o); e.n++) {
            if (json_get(o, "t", v, sizeof v)) e.e[e.n].t = atof(v);
            text_of(o, "text", e.e[e.n].text, sizeof e.e[0].text);
        }
        if (json_get(W, "cells", list, sizeof list)) for (p = list; e.cn < (int)LEN(e.c) && next_obj(&p, o, sizeof o); e.cn++) {
            text_of(o, "line", e.c[e.cn].line, sizeof e.c[0].line);
            text_of(o, "op", e.c[e.cn].op, sizeof e.c[0].op);
            text_of(o, "band", e.c[e.cn].band, sizeof e.c[0].band);
            e.c[e.cn].pci = (int)json_get_int(o, "pci", 0);
            e.c[e.cn].rsrp = (int)json_get_int(o, "rsrp", 0);
            e.c[e.cn].now = yes(o, "now");
            if (json_get(o, "cid", v, sizeof v)) e.c[e.cn].cid = atof(v);
            if (json_get(o, "mbps", v, sizeof v)) e.c[e.cn].mbps = atof(v);
            if (json_get(o, "last", v, sizeof v)) e.c[e.cn].last = atof(v);
        }
    } else e.have = -1;
    pthread_mutex_lock(&g_mu);
    if (memcmp(&g_sh.lg, &e, sizeof e)) { g_sh.lg = e; g_gen++; }
    pthread_mutex_unlock(&g_mu);
}

static void lan_parse(proxy_t *e, const char *b)
{
    static char list[8000], o[300];
    const char *p;
    e->lan = 1;
    e->tc = yes(b, "tc");
    if (json_get(b, "balance", o, sizeof o)) e->share = (int)json_get_int(o, "mode", 0);
    if (json_get(b, "devices", list, sizeof list)) for (p = list; e->nlan < 32 && next_obj(&p, o, sizeof o); e->nlan++) {
        text_of(o, "mac", e->dl[e->nlan].mac, sizeof e->dl[0].mac);
        e->dl[e->nlan].line = (int)json_get_int(o, "line", -1);
        e->dl[e->nlan].down = (int)json_get_int(o, "down", 0);
        e->dl[e->nlan].up = (int)json_get_int(o, "up", 0);
        e->dl[e->nlan].routed = yes(o, "routed");
        e->dl[e->nlan].limited = yes(o, "limited");
    }
}
/* 网络数据: the page's html and its actions, as linkd lays them out */
static void st_load(const char *pg)
{
    static stpage_t e;
    static char acts[14000], o[600];
    char q[48];
    const char *p;
    memset(&e, 0, sizeof e);
    set(e.page, sizeof e.page, pg);
    snprintf(q, sizeof q, "/stats/screen?page=%s", pg);
    W[0] = 0;
    if (linkd_request("GET", q, NULL, W, sizeof W, 8000) == 200 && json_get(W, "html", e.html, sizeof e.html)) {
        e.have = 1;
        if (json_get(W, "acts", acts, sizeof acts)) for (p = acts; e.n < ST_ACTS && next_obj(&p, o, sizeof o); e.n++) {
            text_of(o, "path", e.a[e.n].path, sizeof e.a[0].path);
            text_of(o, "body", e.a[e.n].body, sizeof e.a[0].body);
            text_of(o, "confirm", e.a[e.n].confirm, sizeof e.a[0].confirm);
        }
        e.news = (int)json_get_int(W, "news", 0);
        e.fo = (int)json_get_int(W, "fo", -1);
    } else e.have = -1;
    pthread_mutex_lock(&g_mu);
    if (memcmp(&g_sh.st, &e, sizeof e)) { g_sh.st = e; g_gen++; }
    pthread_mutex_unlock(&g_mu);
}

/* The messages of the two 4G cards. on: their page is open, else a short question first and the rest only on news */
static void sms_load(int on)
{
    static char big[262144], last[1800];
    static int had;
    smscard_t e[3];
    smsclr_t k;
    char o[500], c[8];
    const char *p;

    memset(e, 0, sizeof e);
    memset(&k, 0, sizeof k);
    W[0] = 0;
    if (linkd_request("GET", on ? "/sms/state" : "/sms/state?modules=1", NULL, W, sizeof W, 8000) != 200) return;
    if (json_get(W, "cards", big, sizeof big)) for (p = big; next_obj(&p, o, sizeof o); ) {
        int i;
        text_of(o, "card", c, sizeof c);
        i = !strcmp(c, "4G1") ? 1 : !strcmp(c, "4G2") ? 2 : !strcmp(c, "5G") ? 0 : -1;
        if (i < 0) continue;
        e[i].have = 1;
        e[i].ok = yes(o, "ok");
        e[i].total = (int)json_get_int(o, "total", 0);
        e[i].unread = (int)json_get_int(o, "unread", 0);
        e[i].max = (int)json_get_int(o, "max", 0);
        text_of(o, "why", e[i].why, sizeof e[i].why);
        text_of(o, "mark", e[i].mark, sizeof e[i].mark);
    }
    if (json_get(W, "clear", o, sizeof o)) {
        k.no = (int)json_get_int(o, "no", 0);
        k.run = yes(o, "run");
        k.ok = yes(o, "ok");
        text_of(o, "step", k.step, sizeof k.step);
        text_of(o, "text", k.text, sizeof k.text);
    }
    if (on || !had || strcmp(last, W)) {
        set(last, sizeof last, W);
        if (linkd_request("GET", "/sms?modules=1&max=40", NULL, big, sizeof big, 8000) == 200) { had = 1; data_sms_modules(big); }
        else last[0] = 0;
        memset(big, 0, sizeof big);
    }
    pthread_mutex_lock(&g_mu);
    if (memcmp(g_sh.sm, e, sizeof e)) { memcpy(g_sh.sm, e, sizeof e); g_gen++; }
    if (memcmp(&g_sh.smk, &k, sizeof k)) { g_sh.smk = k; g_gen++; }
    pthread_mutex_unlock(&g_mu);
}
static void sms_post(const char *path, const char *body, const char *ok, int ms)
{
    char m[200];
    int rc;
    W[0] = 0;
    rc = linkd_request("POST", path, body, W, sizeof W, ms);
    if (rc == 200) { if (ok[0]) say(ok); }
    else { text_of(W, "error", m, sizeof m); say(m[0] ? m : "操作失败，请重试"); }
    sms_load(1);
}

static void st_post(const char *path, const char *body, const char *ok, const char *pg)
{
    int rc;
    W[0] = 0;
    rc = linkd_request("POST", path, body, W, sizeof W, 12000);
    if (rc != 200) { char m[96]; if (rc > 0 && json_get(W, "error", m, sizeof m) && m[0]) say(m); else say("设备服务无响应，请重试"); }
    else if (ok[0]) say(ok);
    st_load(pg);
}

static void px_ask(const char *path, const char *body, const char *ok)
{
    static proxy_t e;
    static char part[40000], o[600], lanb[9000];
    char v[40];
    const char *p;
    int rc, lan_rc;
    memset(&e, 0, sizeof e);
    W[0] = 0;
    lanb[0] = 0;
    if (path && !strncmp(path, "/split/", 7)) {          /* one device's way out */
        rc = linkd_request("POST", path, body, W, sizeof W, 12000);
        if (rc != 200) { char m[96]; if (rc > 0 && json_get(W, "error", m, sizeof m) && m[0]) say(m); else say("设备服务无响应，请重试"); return; }
        if (ok && ok[0]) say(ok);
        path = NULL; ok = NULL;
    }
    if (path && !strncmp(path, "/lan/", 5)) {            /* its limits: then the rest as usual */
        rc = linkd_request("POST", path, body, W, sizeof W, 12000);
        if (rc != 200) { char m[96]; if (rc > 0 && json_get(W, "error", m, sizeof m) && m[0]) say(m); else say("设备服务无响应，请重试"); return; }
        if (ok && ok[0]) say(ok);
        path = NULL; ok = NULL;
        set(lanb, sizeof lanb, W);
        lan_rc = 200;
    } else {
        lan_rc = linkd_request("GET", "/lan", NULL, W, sizeof W, 5000);
        if (lan_rc == 200) set(lanb, sizeof lanb, W);
    }
    if (lan_rc == 200) lan_parse(&e, lanb); else e.lan = -1;
    W[0] = 0;
    rc = linkd_request(path ? "POST" : "GET", path ? path : "/proxy", body, W, sizeof W, 12000);
    if (rc == 200 && json_get(W, "state", v, sizeof v)) {
        e.have = 1;
        e.state = !strcmp(v, "on") ? 2 : !strcmp(v, "starting") ? 1 : !strcmp(v, "down") ? 3 : 0;
        e.installed = yes(W, "installed"); e.on = yes(W, "on"); e.kill = yes(W, "kill"); e.shut = yes(W, "shut"); e.strict = yes(W, "strict"); e.cut = yes(W, "cut"); e.dead = yes(W, "dead"); e.rules = yes(W, "rp_on");
        text_of(W, "mode", e.mode, sizeof e.mode); text_of(W, "error", e.err, sizeof e.err); text_of(W, "now", e.now, sizeof e.now); text_of(W, "chosen", e.chosen, sizeof e.chosen);
        text_of(W, "pair", e.pair, sizeof e.pair); text_of(W, "version", e.version, sizeof e.version);
        e.conns = (int)json_get_int(W, "conns", 0);
        if (json_get(W, "up", v, sizeof v)) e.up = atof(v);
        if (json_get(W, "down", v, sizeof v)) e.down = atof(v);
        if (json_get(W, "job", o, sizeof o)) { text_of(o, "kind", e.job, sizeof e.job); text_of(o, "step", e.step, sizeof e.step); text_of(o, "error", e.jerr, sizeof e.jerr); }
        if (json_get(W, "nodes", part, sizeof part)) for (p = part; next_obj(&p, o, sizeof o); e.total++) if (e.n < PX_NODES) {
            text_of(o, "name", e.node[e.n].name, sizeof e.node[0].name);
            text_of(o, "type", e.node[e.n].type, sizeof e.node[0].type);
            e.node[e.n++].ms = (int)json_get_int(o, "ms", -1);
        }
        e.outnow = e.usual = -1;
        if (json_get(W, "out", part, sizeof part)) {
            if (json_get(part, "via", o, sizeof o)) for (p = o; e.nvia < 2 && (p = strchr(p, '"')); ) { size_t k = strcspn(++p, "\""); for (int i = 0; i < 3; i++) if (k == strlen(SIM_ID[i]) && !strncmp(p, SIM_ID[i], k)) e.via[e.nvia++] = i; p += k + (p[k] != 0); }
            if (json_get(part, "up", o, sizeof o)) { p = o; for (int i = 0; i < 3; i++) { p += strspn(p, "[, "); e.outup[i] = !strncmp(p, "true", 4); p += strcspn(p, ",]"); } }
            text_of(part, "now", v, sizeof v); for (int i = 0; i < 3; i++) if (!strcmp(v, SIM_ID[i])) e.outnow = i; if (!strcmp(v, "all")) e.outnow = 3;
            text_of(part, "usual", v, sizeof v); for (int i = 0; i < 3; i++) if (!strcmp(v, SIM_ID[i])) e.usual = i; if (!strcmp(v, "all")) e.usual = 3;
        }
        if (json_get(W, "subs", part, sizeof part)) for (p = part; e.nsub < 8 && next_obj(&p, o, sizeof o); e.nsub++) { text_of(o, "name", e.sub[e.nsub].name, sizeof e.sub[0].name); e.sub[e.nsub].count = (int)json_get_int(o, "count", 0); }
        if (json_get(W, "direct", part, sizeof part)) for (p = part; e.ndirect < 32 && (p = strchr(p, '"')); ) { if (strlen(p) < 19) break; snprintf(e.direct[e.ndirect++], 18, "%.17s", p + 1); p += 19; }
        if (json_get(W, "pins", part, sizeof part)) for (p = part; e.npin < 32 && next_obj(&p, o, sizeof o); e.npin++) { text_of(o, "mac", e.pin[e.npin].mac, sizeof e.pin[0].mac); text_of(o, "node", e.pin[e.npin].node, sizeof e.pin[0].node); }
        if (json_get(W, "check", part, sizeof part)) {
            static char list[6000];
            if (json_get(part, "at", v, sizeof v)) e.checked = atof(v);
            e.verdict = (int)json_get_int(part, "verdict", 0); e.score = (int)json_get_int(part, "score", -1); e.leak = (int)json_get_int(part, "leak", 0);
            if (json_get(part, "items", list, sizeof list)) for (p = list; e.items < 10 && next_obj(&p, o, sizeof o); e.items++) { text_of(o, "k", e.item[e.items].k, sizeof e.item[0].k); text_of(o, "v", e.item[e.items].v, sizeof e.item[0].v); e.item[e.items].l = (int)json_get_int(o, "l", 3); }
        }
        if (path && ok && ok[0]) say(ok);
    } else if (path) {
        char m[96];
        if (rc > 0 && json_get(W, "error", m, sizeof m) && m[0]) say(m); else say("设备服务无响应，请重试");
        return;
    } else e.have = -1;
    pthread_mutex_lock(&g_mu);
    if (memcmp(&g_sh.px, &e, sizeof e)) { g_sh.px = e; g_gen++; }
    pthread_mutex_unlock(&g_mu);
}

static void speeds_load(void)
{
    static char list[12000], o[300];
    char v[40];
    const char *p;
    int n = 0;
    W[0] = 0;
    if (linkd_request("GET", "/dev/clients", NULL, W, sizeof W, 5000) != 200 || !json_get(W, "list", list, sizeof list)) list[0] = 0;
    pthread_mutex_lock(&g_mu);
    if (list[0]) for (p = list; n < (int)LEN(g_sh.sp.c) && next_obj(&p, o, sizeof o); n++) {
        text_of(o, "mac", g_sh.sp.c[n].mac, sizeof g_sh.sp.c[0].mac);
        g_sh.sp.c[n].down = json_get(o, "down", v, sizeof v) ? atof(v) : 0;
        g_sh.sp.c[n].up = json_get(o, "up", v, sizeof v) ? atof(v) : 0;
        g_sh.sp.c[n].signal = (int)json_get_int(o, "signal", 0);
    }
    g_sh.sp.n = n;
    g_sh.sp.have = list[0] ? 1 : -1;
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

static int numbers(const char *list, short *out, int max)
{
    int n = 0;
    for (const char *p = list; *p && n < max; ) {
        if (isdigit((unsigned char)*p)) { out[n++] = (short)strtol(p, (char **)&p, 10); continue; }
        p++;
    }
    return n;
}

static void radio_load(void)
{
    static const char *const band[2] = { "2g", "5g" };
    static char res[16384], part[8192], obj[4096], list[1024];
    radio_t r[2];
    int ok;

    memset(r, 0, sizeof r);
    r[0].pct = r[1].pct = -1;
    r[0].channel = r[1].channel = -1;
    ok = call("wireless.config", NULL, 8000) && json_get(W, "result", res, sizeof res) && json_get(res, "radios", part, sizeof part);
    for (int i = 0; ok && i < 2; i++) {
        char v[12];
        if (!json_get(part, band[i], obj, sizeof obj)) continue;
        if (json_get(obj, "channel", v, sizeof v)) r[i].channel = !strcmp(v, "auto") ? 0 : atoi(v);
        if (json_get(obj, "supported_channels", list, sizeof list)) r[i].ch_n = numbers(list, r[i].ch, CH_MAX);
    }
    if (call("wifi.state", NULL, 4000) && json_get(W, "result", res, sizeof res) && json_get(res, "radios", part, sizeof part)) {
        const char *p = part;
        while (next_obj(&p, obj, sizeof obj)) {
            char b[8];
            if (!json_get(obj, "band", b, sizeof b)) continue;
            for (int i = 0; i < 2; i++) {
                if (strcmp(b, band[i])) continue;
                r[i].width = (int)json_get_int(obj, "width", 0);
                if (json_get(obj, "widths", list, sizeof list)) r[i].w_n = numbers(list, r[i].w, 6);
            }
        }
    }
    if (call("wifi.txpower.status", NULL, 4000) && json_get(W, "result", res, sizeof res))
        for (int i = 0; i < 2; i++)
            if (json_get(res, band[i], obj, sizeof obj)) r[i].pct = (int)json_get_int(obj, "percent", -1);
    pthread_mutex_lock(&g_mu);
    if (ok) memcpy(g_sh.rad, r, sizeof r);
    g_sh.radio = ok ? 1 : -1;
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

static void charge_load(void)
{
    char res[600], v[8];
    int ok = call("battery.charge_protection.status", NULL, 4000) && json_get(W, "result", res, sizeof res);
    pthread_mutex_lock(&g_mu);
    g_sh.charge = ok && json_get(res, "supported", v, sizeof v) && !strcmp(v, "true") ? 1 : -1;
    if (g_sh.charge == 1) {
        g_sh.charge_off = json_get(res, "disabled", v, sizeof v) && !strcmp(v, "true");
        g_sh.charge_hold = json_get(res, "active", v, sizeof v) && !strcmp(v, "true");
        g_sh.charge_min = (int)json_get_int(res, "default_threshold_minutes", 960);
    }
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

/* datad asks for its own token on a few routes, also from the device itself.
 * It keeps the token in a root-only file (docs/RUNTIME.md). Never logged. */
static int token(char *out, size_t cap)
{
    const char *env = getenv("ZWRT_DATAD_TOKEN_FILE");
    FILE *f = fopen(env && env[0] ? env : "/data/zwrt-datad/auth.token", "r");
    int ok;
    if (!f) return 0;
    ok = fgets(out, (int)cap, f) != NULL;
    fclose(f);
    if (!ok) return 0;
    out[strcspn(out, " \r\n\t")] = 0;
    for (const char *p = out; *p; p++) if (!isgraph((unsigned char)*p)) return 0;
    return out[0] != 0;
}

/* HTTP status, or -2 without a token */
static int private_call(const char *method, const char *path, const char *body)
{
    char t[160];
    int rc;
    W[0] = 0;
    if (!token(t, sizeof t)) return -2;
    rc = datad_request_auth(method, path, body, t, W, sizeof W, 8000);
    memset(t, 0, sizeof t);
    return rc;
}

static void rec_take(int rc)
{
    static char cfg[2048];
    char v[8];
    int ok = rc == 200 && json_get(W, "config", cfg, sizeof cfg);
    pthread_mutex_lock(&g_mu);
    g_sh.rec = ok ? 1 : rc == -2 ? -2 : -1;
    if (ok) {
        g_sh.rec_on = json_get(cfg, "enabled", v, sizeof v) && !strcmp(v, "true");
        g_sh.rec_boot = json_get(cfg, "reboot_after_failures", v, sizeof v) && !strcmp(v, "true");
        g_sh.rec_every = (int)json_get_int(cfg, "interval_seconds", 60);
        g_sh.rec_fails = (int)json_get_int(cfg, "failure_threshold", 3);
        g_sh.rec_cool = (int)json_get_int(cfg, "cooldown_seconds", 300);
        g_sh.rec_max = (int)json_get_int(cfg, "max_redials", 3);
        if (!json_get(cfg, "probe_urls", g_sh.rec_urls, sizeof g_sh.rec_urls)) g_sh.rec_urls[0] = 0;
        if (!json_get(W, "status", g_sh.rec_state, sizeof g_sh.rec_state)) g_sh.rec_state[0] = 0;
        g_sh.rec_redials = (int)json_get_int(W, "redials", 0);
    }
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}

static void nat_take(int run)
{
    static char res[8192], last[4096];
    char dev[300], v[16];
    int ok = call(run ? "nat.detect" : "nat.status", NULL, run ? 25000 : 4000) && json_get(W, "result", res, sizeof res);
    if (ok && !run) ok = json_get(res, "last", last, sizeof last) && last[0] == '{';
    if (run && !ok) say(why(W));
    pthread_mutex_lock(&g_mu);
    if (ok) {
        const char *o = run ? res : last;
        g_sh.nat = 1;
        if (!json_get(o, "type", g_sh.nat_type, sizeof g_sh.nat_type)) set(g_sh.nat_type, sizeof g_sh.nat_type, "unknown");
        if (!json_get(o, "error", g_sh.nat_err, sizeof g_sh.nat_err) || !strcmp(g_sh.nat_err, "null")) g_sh.nat_err[0] = 0;
        g_sh.nat_level = (int)json_get_int(o, "nat_level", 0);
        g_sh.nat_dev = json_get(o, "device", dev, sizeof dev) && json_get(dev, "nat_level", v, sizeof v) ? atoi(v) : 0;
    } else if (run || !g_sh.nat) g_sh.nat = run ? -1 : 0;
    g_gen++;
    pthread_mutex_unlock(&g_mu);
}


/* The firmware takes up to a minute to bring Wi-Fi back after a change. */
static void wifi_settle(void)
{
    sleep(3);
    for (int i = 0; i < 30; i++) {
        static char res[16384];
        char b[8];
        if (call("wifi.state", NULL, 3000) && json_get(W, "result", res, sizeof res) &&
            json_get(res, "busy", b, sizeof b) && strcmp(b, "true")) return;
        sleep(2);
    }
}

/* One name or password on every section in the mask, one Wi-Fi restart at a time. */
static int wifi_save(const job_t *j)
{
    char v[160], params[400];
    int done = 0, total = 0;
    for (int i = 0; i < AP_N; i++) total += (j->mask >> i) & 1;
    for (int i = 0; i < AP_N; i++) {
        if (!((j->mask >> i) & 1)) continue;
        char b[72], e[24], open[40] = "";
        if (done) wifi_settle();
        snprintf(b, sizeof b, total > 1 ? "正在保存 %d/%d，无线局域网将短暂断开" : "正在保存，无线局域网将短暂断开", done + 1, total);
        busy(b);
        pthread_mutex_lock(&g_mu);
        set(e, sizeof e, g_sh.ap[i].enc);
        pthread_mutex_unlock(&g_mu);
        /* a password on an open network needs an encryption mode with it */
        if (!strcmp(j->field, "key") && (!e[0] || !strcmp(e, "none"))) set(open, sizeof open, ",\"encryption\":\"psk2+ccmp\"");
        snprintf(params, sizeof params, "{\"section\":\"%s\",\"%s\":\"%s\"%s}", AP_SEC[i], j->field, jesc(v, sizeof v, j->value), open);
        if (!call("wifi.configure", params, 30000)) { say(why(W)); return 0; }
        done++;
    }
    say(j->ok);
    busy("无线局域网正在重新启动");
    wifi_settle();
    return 1;
}

static void *worker(void *arg)
{
    static job_t j;
    int last = 1;
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&g_mu);
        while (!g_jn) {
            if (g_sh.busy[0]) { g_sh.busy[0] = 0; g_gen++; }
            pthread_cond_wait(&g_cv, &g_mu);
        }
        j = g_job[g_jhead];
        memset(&g_job[g_jhead], 0, sizeof g_job[0]);
        g_jhead = (g_jhead + 1) % JOBS;
        g_jn--;
        pthread_mutex_unlock(&g_mu);
        if (j.chain && !last) continue;
        if (j.busy[0]) busy(j.busy);
        switch (j.kind) {
        case J_WIFI_LOAD: wifi_load(); break;
        case J_APN_LOAD:  apn_load(j.slot); break;
        case J_WIFI_SAVE: last = wifi_save(&j); wifi_load(); break;
        case J_RADIO_LOAD: radio_load(); break;
        case J_CHARGE_LOAD: charge_load(); break;
        case J_REC_LOAD:  rec_take(private_call("GET", "/network/recovery", NULL)); break;
        case J_REC_SAVE: {
            int rc = private_call("POST", "/network/recovery", j.params);
            last = rc == 200;
            say(last ? j.ok : rc == -2 ? "未保存：无法读取后端令牌" : "保存失败，请重试");
            if (last) rec_take(rc);
            break;
        }
        case J_NAT_LOAD:  nat_take(0); break;
        case J_NAT_RUN:   nat_take(1); break;
        case J_SIM_LOAD:  sim_load(); break;
        case J_SIM_SET:   sim_set(j.slot, j.guest); break;
        case J_ES_LOAD:   (void)esim_ask(j.slot, NULL, NULL); break;
        case J_ES_DO:     (void)esim_ask(j.slot, j.action, j.params); memset(j.params, 0, sizeof j.params); break;   /* activation codes */
        case J_DV_LOAD:   dev_ask(NULL, NULL, NULL); break;
        case J_DV_DO:     dev_ask(j.action, j.params, j.ok); if (!strcmp(j.action, "/dev/clear")) log_load(); if (!strncmp(j.action, "/dev/apn/", 9)) apn_load4(j.slot); break;
        case J_LG_LOAD:   log_load(); break;
        case J_SP_LOAD:   speeds_load(); break;
        case J_PX_LOAD:   px_ask(NULL, NULL, NULL); break;
        case J_PX_DO:     px_ask(j.action, j.params, j.ok); break;
        case J_ST_LOAD:   st_load(j.value); break;
        case J_SMS_LOAD:  sms_load(j.slot); break;
        case J_SMS_DO:    sms_post(j.action, j.params, j.ok, j.wait_ms); break;
        case J_ST_DO:     st_post(j.action, j.params, j.ok, j.value); break;
        default:
            last = call(j.action, j.params, j.wait_ms);
            if (!last) say(why(W));
            else if (j.ok[0]) say(j.ok);
            if (last && j.after == J_WIFI_LOAD) { wifi_settle(); wifi_load(); }
            else if (last && j.after == J_RADIO_LOAD) { wifi_settle(); radio_load(); }
            else if (j.after == J_CHARGE_LOAD) charge_load();
            else if (j.after == J_APN_LOAD) apn_load(j.slot);
        }
        memset(W, 0, sizeof W);        /* replies carry passwords */
    }
    return NULL;
}

void pa_start(void)
{
    static int on;
    pthread_t t;
    if (!on && pthread_create(&t, NULL, worker, NULL) == 0) { pthread_detach(t); on = 1; }
}

/* ------------------------------------------------------------------ UI state */

static struct {                        /* what the open page shows, from the last tokens call */
    struct { char name[40], ip[24], mac[20], band[4]; int guest; } cl[DEVUI_CLIENT_MAX];
    struct { int mcc, mnc; } net[3];   /* the carriers of the three cards */
    int cl_n, data_on, roam, limit_on, limit_type, limit_ratio, st_running;
    long limit, month, day;
    int clear_day;
    int rb_on, rb_h, rb_m, nr_pci, nr_band, lte_pci;
    long nr_ch, lte_ch;
    int sig;                           /* see pa_signal_level */
} D = { .sig = -1 };

int pa_signal_level(void) { return D.sig; }
#define RGB3(c) (int)((c) >> 16 & 255), (int)((c) >> 8 & 255), (int)((c) & 255)
static uint32_t g_rb_hold;
static int g_rband = 1;                /* radio page: 0 2.4 GHz, 1 5 GHz */
static int  g_reveal;                  /* password shown in full, until the page is left */
static int  g_band5 = 1;               /* which band the Wi-Fi page shows when names differ */
static char g_mac[20];                 /* device page */
static char g_ename[120];             /* its name as a page of 分流 wrote it */
static int  g_esl;                      /* eSIM pages: whose card */
static char g_es[24];                  /* which profile */
static char g_esn[14];                 /* and which notification */
static char g_es_code[260];            /* activation code while its confirmation code is typed */
static int  g_es_seen = -1;            /* a job that was seen running: its end is worth a message */
static int  g_es_after = -1;           /* the job id before our last request, for a job done before we saw it run */
static char g_to[24] = "", g_text[264] = "";   /* SMS command */
static int  g_answer;                  /* the page is open to write back, not for the carrier's orders */
static int  g_scard, g_sshow = -1;     /* the card it goes out with; the card whose messages are listed, -1 all */
static int  g_clr_after = -1, g_clr_seen = -1, g_clr_bad;       /* clearing: started here after that one; being watched; went wrong, told on the page */
static char g_armed[24];               /* second tap pending for this action */
static uint32_t g_armed_until;
static char g_page[PA_PAGE_MAX];
static uint32_t g_page_at, g_load_at;

#define FH 60
static struct { int cur, best, worst, n, h[FH], q, qn, qh[FH]; time_t at; } F;      /* q: SINR */

enum { IN_SSID, IN_KEY, IN_GSSID, IN_GKEY, IN_NAME, IN_QUOTA, IN_USED, IN_TO, IN_TEXT, IN_APN, IN_ESCODE, IN_ESCONF, IN_ESANSWER, IN_ESNAME };
static struct {
    int kind, num, max, layer;         /* num: 0 letters, 1 digits, 2 digits and a point */
    char title[40], hint[96], back[PA_PAGE_MAX], val[264], bad[96], id[68];
    int  zhok, zh;                     /* pinyin offered / on */
    char py[25];                       /* letters not turned into characters yet */
    py_cand_t c[60];
    int  cn, page, start[24];          /* candidates; first one of each page shown so far */
} I;

static int armed(const char *what, uint32_t now)
{
    return g_armed[0] && !strcmp(g_armed, what) && (int32_t)(now - g_armed_until) < 0;
}

/* first tap arms, second tap within 4 s returns 1 */
static int twice(const char *what, uint32_t now, pa_out_t *out, const char *hint)   /* "" when the button itself says so */
{
    if (armed(what, now)) { g_armed[0] = 0; return 1; }
    set(g_armed, sizeof g_armed, what);
    g_armed_until = now + ARM_MS;
    set(out->toast, sizeof out->toast, hint);
    return 0;
}

static int same_ap(int a, int b)
{
    return !S.ap[a].have || !S.ap[b].have || (!strcmp(S.ap[a].ssid, S.ap[b].ssid) && !strcmp(S.ap[a].key, S.ap[b].key));
}

/* the section a page shows, and the ones an edit goes to */
static int ap_shown(int guest)
{
    int lo = guest ? AP_GUEST2 : AP_MAIN2, hi = lo + 1;
    if (!S.ap[hi].have) return lo;
    if (!S.ap[lo].have) return hi;
    return same_ap(lo, hi) || g_band5 ? hi : lo;
}

static int ap_mask(int guest)
{
    int lo = guest ? AP_GUEST2 : AP_MAIN2, hi = lo + 1;
    if (!same_ap(lo, hi)) return 1 << ap_shown(guest);
    return (S.ap[lo].have ? 1 << lo : 0) | (S.ap[hi].have ? 1 << hi : 0);
}

static const rate_t *speed_of(const char *mac)
{
    for (int i = 0; i < S.sp.n; i++) if (!strcasecmp(S.sp.c[i].mac, mac)) return &S.sp.c[i];
    return NULL;
}
static void fmt_rate(char *o, size_t cap, double bps)  /* bytes per second, as bits */
{
    double m = bps * 8 / 1e6;
    if (m >= 100) snprintf(o, cap, "%.0f Mbps", m);
    else if (m >= 1) snprintf(o, cap, "%.1f Mbps", m);
    else snprintf(o, cap, "%.0f Kbps", m * 1000);
}

static const char *client_name(const char *mac)
{
    for (int i = 0; i < D.cl_n; i++) if (!strcmp(D.cl[i].mac, mac)) return D.cl[i].name;
    return "";
}

static void compose(void)
{
    I.cn = I.py[0] ? py_lookup(I.py, I.c, (int)LEN(I.c)) : 0;
    I.page = 0;
    I.start[0] = 0;
}

static void ask(int kind, const char *title, const char *hint, const char *val, int max, int num, const char *back, pa_out_t *out)
{
    I.kind = kind; I.num = num; I.max = max; I.layer = 0;
    I.zhok = kind == IN_SSID || kind == IN_GSSID || kind == IN_NAME || kind == IN_TEXT || kind == IN_ESNAME;
    I.zh = kind == IN_NAME || kind == IN_ESNAME;
    I.py[0] = 0;
    compose();
    set(I.title, sizeof I.title, title);
    set(I.hint, sizeof I.hint, hint);
    set(I.back, sizeof I.back, back);
    set(I.val, sizeof I.val, val);
    I.bad[0] = 0;
    set(out->go, sizeof out->go, "input.html");
}

static int g_dv_seen = -1, g_dv_after = -1;     /* after: the job id before our last request, for a job done before we saw it run */
static int es_running(void) { return !strcmp(S.es.state, "running") || !strcmp(S.es.state, "confirm"); }

static const esim_t *es_find(const char *iccid)
{
    if (S.es.line != g_esl) return NULL;
    for (int i = 0; i < S.es.n; i++) if (!strcmp(S.es.p[i].iccid, iccid)) return &S.es.p[i];
    return NULL;
}

static const esmsg_t *esn_find(const char *no)
{
    if (S.es.line != g_esl) return NULL;
    for (int i = 0; i < S.es.mn; i++) if (!strcmp(S.es.m[i].no, no)) return &S.es.m[i];
    return NULL;
}
static const char *esn_op(const esmsg_t *m) { return !strcmp(m->op, "install") ? "下载通知" : !strcmp(m->op, "enable") ? "启用通知" : !strcmp(m->op, "disable") ? "停用通知" : !strcmp(m->op, "delete") ? "删除通知" : "其他通知"; }
static const char *esn_name(const esmsg_t *m, char *o, size_t cap)     /* unknown when another device deleted it */
{
    size_t n = strlen(m->iccid);
    if (m->name[0]) return m->name;
    snprintf(o, cap, n > 4 ? "尾号 %s" : "未知 eSIM", m->iccid + (n > 4 ? n - 4 : 0));
    return o;
}
static const char *esn_when(long at, char *o, size_t cap)
{
    time_t t = at, n = time(NULL);
    struct tm a, b;
    localtime_r(&t, &a);
    localtime_r(&n, &b);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) snprintf(o, cap, "今天 %02d:%02d", a.tm_hour, a.tm_min);
    else snprintf(o, cap, "%d 月 %d 日 %02d:%02d", a.tm_mon + 1, a.tm_mday, a.tm_hour, a.tm_min);
    return o;
}

static const char *es_name(const esim_t *p) { return p->nick[0] ? p->nick : p->name[0] ? p->name : p->prov[0] ? p->prov : "未命名"; }

static int dv_running(void) { return !strcmp(S.dv.state, "running"); }
static int g_sp_line = -1, g_sp_lite, g_sp_srv;     /* srv: 0 Cloudflare, 1 全球网测 */
static int g_want_acc = -1;            /* the next look at the traffic page is for this card */
static int g_want_all;                 /* the next look at the traffic page is for the month */
static int g_acc, g_all;               /* traffic pages: whose account; g_all: the month of all three instead */
static double acc_plan(void) { return g_acc ? S.dv.acc[g_acc].plan : (double)D.limit; }
static double acc_used(void) { return g_acc ? S.dv.acc[g_acc].used : (double)D.month; }
static int acc_on(void) { return g_acc ? S.dv.acc[g_acc].on : D.limit_on; }
static int g_nsel;                     /* the card the network page shows */
static int g_apndel;                   /* the APN page shows 删除 where 编辑 was */
static int acc_day(void) { return g_acc ? S.dv.acc[g_acc].known ? S.dv.acc[g_acc].day : 0 : D.clear_day; }
static int sp_running(void) { return dv_running() && !strcmp(S.dv.kind, "speed"); }
static void dv_do(const char *path, const char *ok, const char *fmt, ...)
{
    job_t j = job(J_DV_DO);
    va_list ap;
    if (S.dv.have == 1) g_dv_after = S.dv.id;
    j.slot = S.apn_slot;               /* only /dev/apn/ looks at it */
    set(j.action, sizeof j.action, path);
    set(j.ok, sizeof j.ok, ok);
    va_start(ap, fmt);
    vsnprintf(j.params, sizeof j.params, fmt, ap);
    va_end(ap);
    (void)push(&j);
}

static void px_do(const char *path, const char *ok, const char *fmt, ...)
{
    job_t j = job(J_PX_DO);
    va_list ap;
    set(j.action, sizeof j.action, path);
    set(j.ok, sizeof j.ok, ok);
    va_start(ap, fmt);
    vsnprintf(j.params, sizeof j.params, fmt, ap);
    va_end(ap);
    (void)push(&j);
}
static const char *no_emoji(char *o, size_t cap, const char *s)         /* the fonts have none: a flag becomes its two letters */
{
    size_t n = 0;
    while (*s && n + 5 < cap) {
        const unsigned char *u = (const unsigned char *)s;
        size_t l = *u < 0x80 ? 1 : *u < 0xE0 ? 2 : *u < 0xF0 ? 3 : 4;
        if (strnlen(s, l) < l) break;
        if (l == 4 && u[1] == 0x9F && u[2] == 0x87 && u[3] >= 0xA6) o[n++] = (char)('A' + u[3] - 0xA6);
        else if (l == 4 || (l == 3 && ((u[0] == 0xE2 && u[1] >= 0x98 && u[1] <= 0x9E) || (u[0] == 0xEF && u[1] == 0xB8) || (u[0] == 0xE2 && u[1] == 0x80 && u[2] == 0x8D)))) { }
        else { memcpy(o + n, s, l); n += l; }
        s += l;
    }
    while (n && o[n - 1] == ' ') n--;
    o[n] = 0;
    for (s = o; *s == ' '; s++) { }
    return s;
}
static int px_direct(const char *mac) { for (int i = 0; i < S.px.ndirect; i++) if (!strcasecmp(S.px.direct[i], mac)) return 1; return 0; }
static const char *px_pin(const char *mac) { for (int i = 0; i < S.px.npin; i++) if (!strcasecmp(S.px.pin[i].mac, mac)) return S.px.pin[i].node; return NULL; }
static int lan_line(const char *mac) { for (int i = 0; i < S.px.nlan; i++) if (!strcasecmp(S.px.dl[i].mac, mac)) return S.px.dl[i].line; return -1; }
static int lan_lim(const char *mac, int up) { for (int i = 0; i < S.px.nlan; i++) if (!strcasecmp(S.px.dl[i].mac, mac)) return up ? S.px.dl[i].up : S.px.dl[i].down; return 0; }
static int lan_ok(const char *mac, int what) { for (int i = 0; i < S.px.nlan; i++) if (!strcasecmp(S.px.dl[i].mac, mac)) return what ? S.px.dl[i].limited : S.px.dl[i].routed; return 0; }

/* ---- night: the screen dim and dark sooner, and back to how it was. In /data/topflow_ui/scene.conf (there were three scenes until 7.15) ---- */
static struct { int night, n_pct, n_auto, n_off, loaded; } SC;
static const char *scene_file(void) { const char *e = getenv("TOPFLOW_SCENE_FILE"); return e && e[0] ? e : "/data/topflow_ui/scene.conf"; }
static void scene_load(void)
{
    FILE *f;
    char l[200];
    if (SC.loaded) return;
    SC.loaded = 1;
    if (!(f = fopen(scene_file(), "re"))) return;
    while (fgets(l, sizeof l, f)) {
        if (!strncmp(l, "night=", 6)) SC.night = atoi(l + 6);
        else if (!strncmp(l, "n_pct=", 6)) SC.n_pct = atoi(l + 6);
        else if (!strncmp(l, "n_auto=", 7)) SC.n_auto = atoi(l + 7);
        else if (!strncmp(l, "n_off=", 6)) SC.n_off = atoi(l + 6);
    }
    fclose(f);
}
static void scene_save(void)
{
    char tmp[300];
    FILE *f;
    snprintf(tmp, sizeof tmp, "%s.new", scene_file());
    if (!(f = fopen(tmp, "we"))) return;
    fprintf(f, "night=%d\nn_pct=%d\nn_auto=%d\nn_off=%d\n", SC.night, SC.n_pct, SC.n_auto, SC.n_off);
    if (fclose(f) == 0) (void)rename(tmp, scene_file()); else unlink(tmp);
}

static void es_do(const char *path, const char *fmt, ...)
{
    job_t j = job(J_ES_DO);
    char b[sizeof j.params - 20];
    va_list ap;
    if (S.es.have == 1 && strcmp(path, "/esim/dismiss") && strcmp(path, "/esim/cancel")) g_es_after = S.es.id;
    set(j.action, sizeof j.action, path);
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    j.slot = g_esl;
    snprintf(j.params, sizeof j.params, "{\"line\":\"%s\"%s%s", SIM_ID[g_esl], b[1] == '}' ? "" : ",", b + 1);
    (void)push(&j);
    memset(&j, 0, sizeof j);
    memset(b, 0, sizeof b);
}

/* "LPA:1$server$id[$oid[$1]]". Returns what is wrong with it, or NULL; *confirm: it asks for a confirmation code */
static const char *es_code_bad(const char *c, int *confirm)
{
    const char *host = strncasecmp(c, "LPA:", 4) ? c : c + 4, *e;
    int parts = 0;
    *confirm = 0;
    if (host[0] != '1' || host[1] != '$') return "须以 LPA:1$ 开头";
    host += 2;
    e = host + strcspn(host, "$");
    if (e == host) return "请填写服务器和激活码";
    if (strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:") < (size_t)(e - host) || !memchr(host, '.', (size_t)(e - host))) return "服务器地址无效";
    if (strchr(c, ' ')) return "不能包含空格";
    for (const char *p = e; *p; p++) if (*p == '$' && ++parts == 3) *confirm = !strcmp(p + 1, "1");
    return NULL;
}

static void save_input(uint32_t now, pa_out_t *out)
{
    size_t n = strlen(I.val);
    char v[560], a[340];
    const char *bad = NULL;
    int next = 0;                      /* another question follows */
    (void)now;
    switch (I.kind) {
    case IN_ESCODE:
        bad = es_code_bad(I.val, &next);
        if (bad) break;
        if (next) {
            set(g_es_code, sizeof g_es_code, I.val);
            ask(IN_ESCONF, "确认码", "需填写运营商提供的确认码", "", 40, 0, "esim.html", out);
            break;
        }
        es_do("/esim/download", "{\"code\":\"%s\"}", jesc(v, sizeof v, I.val));
        break;
    case IN_ESCONF:
        if (!n) { bad = "确认码不能为空"; break; }
        jesc(v, sizeof v, g_es_code);
        es_do("/esim/download", "{\"code\":\"%s\",\"confirm\":\"%s\"}", v, jesc(a, sizeof a, I.val));
        memset(g_es_code, 0, sizeof g_es_code);
        break;
    case IN_ESANSWER:
        if (!n) { bad = "确认码不能为空"; break; }
        es_do("/esim/answer", "{\"accept\":true,\"confirm\":\"%s\"}", jesc(a, sizeof a, I.val));
        break;
    case IN_ESNAME:
        es_do("/esim/rename", "{\"iccid\":\"%s\",\"name\":\"%s\"}", g_es, jesc(v, sizeof v, I.val));
        break;
    case IN_SSID: case IN_GSSID: case IN_KEY: case IN_GKEY: {
        int guest = I.kind == IN_GSSID || I.kind == IN_GKEY, key = I.kind == IN_KEY || I.kind == IN_GKEY;
        if (key && n < 8) { bad = "密码至少 8 位"; break; }
        if (!key && !n) { bad = "名称不能为空"; break; }
        const ap_t *cur = &S.ap[ap_shown(guest)];
        if (!strcmp(key ? cur->key : cur->ssid, I.val)) { set(out->toast, sizeof out->toast, "未作更改"); break; }
        job_t j = job(J_WIFI_SAVE);
        j.mask = ap_mask(guest);
        if (!j.mask) { bad = "无法读取无线局域网设置，请稍后再试"; break; }
        set(j.field, sizeof j.field, key ? "key" : "ssid");
        set(j.value, sizeof j.value, I.val);
        set(j.ok, sizeof j.ok, key ? "密码已保存，设备需重新连接" : "名称已保存，设备需重新连接");
        set(j.busy, sizeof j.busy, "正在保存，无线局域网将短暂断开");
        (void)push(&j);
        break;
    }
    case IN_NAME:
        if (!n) { bad = "备注不能为空"; break; }
        control("client.rename", "备注已保存", "正在保存", -1, "{\"mac\":\"%s\",\"hostname\":\"%s\"}", g_mac, jesc(v, sizeof v, I.val));
        break;
    case IN_QUOTA: case IN_USED: {
        double g = atof(I.val);
        if (I.kind == IN_QUOTA && g <= 0) { bad = "须大于 0"; break; }
        if (g > 99999) { bad = "数值过大"; break; }
        if (I.kind == IN_USED)
            dv_do("/dev/used", "已用流量已校准", "{\"id\":\"%s\",\"bytes\":%.0f}", SIM_ID[g_acc], g * GIB);
        else
            dv_do("/dev/plan", "每月流量已保存", "{\"id\":\"%s\",\"bytes\":%.0f,\"on\":true}", SIM_ID[g_acc], g * GIB);
        break;
    }
    case IN_TO:
        if (n < 3) { bad = "号码至少 3 位"; break; }
        set(g_to, sizeof g_to, I.val);
        break;
    case IN_TEXT:
        if (!n) { bad = "内容不能为空"; break; }
        set(g_text, sizeof g_text, I.val);
        break;
    case IN_APN:
        for (const char *p = I.val; *p; p++)
            if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-' && *p != '_') bad = "仅支持字母、数字、点、短横线";
        if (!n) bad = "APN 不能为空";
        if (bad) break;
        jesc(v, sizeof v, I.val);
        if (S.apn_slot != 1) {         /* name, user name and password stay as they are */
            if (I.id[0]) dv_do("/dev/apn/save", "APN 已保存", "{\"card\":\"%s\",\"id\":\"%s\",\"apn\":\"%s\"}", APN_CARD(S.apn_slot), I.id, v);
            else dv_do("/dev/apn/save", "APN 已添加，轻点启用", "{\"card\":\"%s\",\"name\":\"%s\",\"apn\":\"%s\"}", APN_CARD(S.apn_slot), v, v);
        } else if (I.id[0]) {
            job_t j = job(J_CTL);
            const char *name = v;
            for (int i = 0; i < S.prof_n; i++) if (!strcmp(S.prof[i].id, I.id) && S.prof[i].name[0]) name = jesc(a, sizeof a, S.prof[i].name);
            set(j.action, sizeof j.action, "apn.modify");
            snprintf(j.params, sizeof j.params, "{\"slot_id\":%d,\"profile_id\":\"%.64s\",\"name\":\"%s\",\"apn\":\"%s\"}", S.apn_slot, I.id, name, v);
            set(j.ok, sizeof j.ok, "APN 已保存");
            set(j.busy, sizeof j.busy, "正在保存");
            j.after = J_APN_LOAD; j.slot = S.apn_slot;
            (void)push(&j);
        } else {
            job_t j = job(J_CTL);
            set(j.action, sizeof j.action, "apn.add");
            snprintf(j.params, sizeof j.params, "{\"slot_id\":1,\"name\":\"%s\",\"apn\":\"%s\",\"auth_mode\":0,\"pdp_type\":3}", v, v);
            set(j.ok, sizeof j.ok, "APN 已添加，轻点启用");
            set(j.busy, sizeof j.busy, "正在保存");
            j.after = J_APN_LOAD; j.slot = 1;
            (void)push(&j);
        }
        break;
    }
    if (bad) { set(I.bad, sizeof I.bad, bad); return; }
    if (next) return;
    memset(I.val, 0, sizeof I.val);
    set(out->go, sizeof out->go, I.back);
}

static int add_text(const char *t)
{
    size_t n = strlen(I.val), l = strlen(t);
    I.bad[0] = 0;
    if ((int)(n + l) > I.max) { snprintf(I.bad, sizeof I.bad, l > 1 ? "名称过长，一个汉字占 3 位" : "最多 %d 位", I.max); return 0; }
    memcpy(I.val + n, t, l + 1);
    return 1;
}

/* take candidate i; what it did not use stays in the pinyin line */
static void choose(int i)
{
    if (i < 0 || i >= I.cn || !add_text(I.c[i].text)) return;
    memmove(I.py, I.py + I.c[i].used, strlen(I.py + I.c[i].used) + 1);
    compose();
}

/* space or "pick": the first candidate, or the bare letters when there is none */
static void first_word(void)
{
    if (I.cn) { choose(0); return; }
    if (add_text(I.py)) { I.py[0] = 0; compose(); }
}

static void type_char(unsigned c)
{
    size_t n = strlen(I.val);
    char one[2] = { (char)c, 0 };
    I.bad[0] = 0;
    if (I.zh && c >= 'a' && c <= 'z') {
        size_t k = strlen(I.py);
        if (k + 1 < sizeof I.py) { I.py[k] = (char)c; I.py[k + 1] = 0; compose(); }
        return;
    }
    if (I.py[0]) {                     /* a space picks the first word; anything else keeps the letters */
        if (c == ' ') { first_word(); return; }
        if (!add_text(I.py)) return;
        I.py[0] = 0;
        compose();
        n = strlen(I.val);
    }
    if (I.num && !(c >= '0' && c <= '9')) {
        if (c == '.' && (I.num != 2 || !n || strchr(I.val, '.'))) return;
        if (c == '+' && n) return;
        if (c != '.' && c != '+') return;
    }
    if (!add_text(one)) return;
    if (I.layer == 1) I.layer = 0;     /* one capital, then back */
}

static void del_char(void)
{
    size_t n = strlen(I.val), k = strlen(I.py);
    I.bad[0] = 0;
    if (k) { I.py[k - 1] = 0; compose(); return; }
    while (n > 0) {
        unsigned char c = (unsigned char)I.val[--n];
        I.val[n] = 0;
        if ((c & 0xC0) != 0x80) break;  /* whole UTF-8 characters */
    }
}

static void send_sms(uint32_t now, pa_out_t *out)
{
    char hex[sizeof g_text * 4 + 1];
    size_t o = 0;
    time_t t = time(NULL);
    struct tm tm;
    if (strlen(g_to) < 3 || !g_text[0]) { set(out->toast, sizeof out->toast, "请填写号码和内容"); return; }
    if (!twice("send", now, out, "")) return;
    if (g_scard) {                         /* a 4G card: topflow-linkd talks to its module */
        char a[560];
        job_t j = job(J_SMS_DO);
        set(j.action, sizeof j.action, "/sms/send");
        snprintf(j.params, sizeof j.params, "{\"card\":\"%s\",\"to\":\"%s\",\"text\":\"%s\"}", SIM_ID[g_scard], g_to, jesc(a, sizeof a, g_text));
        set(j.ok, sizeof j.ok, "已发送，回复见“信息”");
        set(j.busy, sizeof j.busy, "正在发送");
        j.wait_ms = 50000;
        (void)push(&j);
        return;
    }
    for (const unsigned char *p = (const unsigned char *)g_text; *p && o + 5 < sizeof hex; ) {   /* UTF-8 to UTF-16 */
        unsigned c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63u) << 6 | (p[1] & 63u); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63u); p++; }
        o += (size_t)snprintf(hex + o, sizeof hex - o, "%04X", c & 0xFFFF);
    }
    localtime_r(&t, &tm);
    job_t j = job(J_CTL);
    set(j.action, sizeof j.action, "sms.send_raw");
    (void)snprintf(j.params, sizeof j.params, "{\"sender\":\"host\",\"number\":\"%s\",\"message_hex\":\"%s\",\"sms_time\":\"%02d;%02d;%02d;%02d;%02d;00;+;0\"}",
             g_to, hex, tm.tm_year % 100, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    snprintf(j.ok, sizeof j.ok, "已发送，回复见“信息”");
    set(j.busy, sizeof j.busy, "正在发送");
    j.wait_ms = 45000;
    (void)push(&j);
}

static void rec_save(int on, int boot, const char *ok)
{
    job_t j = job(J_REC_SAVE);
    snprintf(j.params, sizeof j.params, "{\"enabled\":%s,\"interval_seconds\":%d,\"failure_threshold\":%d,\"cooldown_seconds\":%d,"
             "\"max_redials\":%d,\"reboot_after_failures\":%s%s%s}", on ? "true" : "false", S.rec_every, S.rec_fails, S.rec_cool, S.rec_max,
             boot ? "true" : "false", S.rec_urls[0] ? ",\"probe_urls\":" : "", S.rec_urls);   /* the user's own addresses stay */
    set(j.ok, sizeof j.ok, ok);
    set(j.busy, sizeof j.busy, "正在保存");
    (void)push(&j);
}

static void radio_set(const char *action, const char *key, int v, const char *what, uint32_t now, pa_out_t *out)
{
    char id[24];
    snprintf(id, sizeof id, "%.8s:%d:%d", key, g_rband, v);
    if (S.busy[0]) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
    if (!twice(id, now, out, "无线局域网将断开约 30 秒，再次轻点确认")) return;
    control(action, what, "正在保存，无线局域网将短暂断开", J_RADIO_LOAD, "{\"band\":\"%s\",\"%s\":%d}", g_rband ? "5g" : "2g", key, v);
}

static const struct { const char *label, *to, *text; } CMD[3][3] = {
    { { "剩余流量", "10086", "CXSJLL" }, { "话费余额", "10086", "YE" },   { "上月账单", "10086", "ZD" } },
    { { "剩余流量", "10010", "CXLL" },   { "话费余额", "10010", "KYYE" }, { "上月账单", "10010", "SYZD" } },
    { { "套餐余量", "10001", "108" },    { "话费余额", "10001", "102" },  { "上月账单", "10001", "103" } },
};
static int operator_of(int card)       /* 0 移动 1 联通 2 电信 -1 其他 */
{
    if (D.net[card].mcc != 460) return -1;
    switch (D.net[card].mnc) {
    case 0: case 2: case 4: case 7: case 8: case 13: return 0;
    case 1: case 6: case 9: case 10: return 1;
    case 3: case 5: case 11: case 12: return 2;
    default: return -1;
    }
}

static void sms_card(const char *path, const char *ok, long id)
{
    job_t j = job(J_SMS_DO);
    set(j.action, sizeof j.action, path);
    snprintf(j.params, sizeof j.params, "{\"card\":\"%s\",\"ids\":[%ld]}", SIM_ID[SMS_ID_CARD(id)], SMS_ID_OWN(id));
    set(j.ok, sizeof j.ok, ok);
    j.wait_ms = 30000;
    (void)push(&j);
}
void pa_sms_read(long id) { if (SMS_ID_CARD(id) > 0 && SMS_ID_CARD(id) < 3) sms_card("/sms/read", "", id); }
int  pa_sms_card(void) { return g_sshow; }
int  pa_sms_answer(const char *num, int card, int go)
{
    int op, can;
    size_t n = strlen(num), i = num[0] == '+';
    while (i < n && num[i] >= '0' && num[i] <= '9') i++;
    if (card < 0 || card > 2) card = 0;
    op = operator_of(card);
    can = n >= 3 && i == n && n < sizeof g_to && !(op >= 0 && n == 5 && !strncmp(num, "100", 3));     /* the carrier's own number: 10086, 10010 ... */
    if (go) { g_scard = card; g_answer = can; set(g_to, sizeof g_to, can ? num : ""); g_text[0] = 0; }
    return can;
}
void pa_sms_delete(long id)
{
    if (SMS_ID_CARD(id) > 0) { if (SMS_ID_CARD(id) < 3) sms_card("/sms/delete", "短信已删除", id); return; }
    control("sms.delete", "短信已删除", "", -1, "{\"ids\":\"%ld;\"}", id);
}

static const char *const PRESET[6] = { "我的手机", "家人手机", "工作电脑", "平板", "电视", "相机" };

/* ---- 风格: 经典, or liquid glass over one of our wallpapers (zwrt-devui shows
 * glass whenever wallpaper.jpg sits next to it). topflow-look says which:
 * 0 classic, 1..4 ours, 9 the wallpaper someone set before (kept as wallpaper-own.jpg). */
#define LOOKS 4
static const char *app_file(char *o, size_t cap, const char *name)
{
    char exe[200];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    char *sl;
    if (n <= 0) { snprintf(o, cap, "%s", name); return o; }
    exe[n] = 0;
    sl = strrchr(exe, '/');
    if (sl) *sl = 0;
    snprintf(o, cap, "%s/%s", exe, name);
    return o;
}
static int look_now(void)
{
    char f[240];
    int v = -1;
    FILE *fp = fopen(app_file(f, sizeof f, "topflow-look"), "r");
    if (fp) { if (fscanf(fp, "%d", &v) != 1) v = -1; fclose(fp); }
    if (access(app_file(f, sizeof f, "wallpaper.jpg"), R_OK) != 0) return 0;
    return v >= 1 && v <= LOOKS ? v : 9;
}
static int has_own(void) { char f[240]; return access(app_file(f, sizeof f, "wallpaper-own.jpg"), R_OK) == 0; }
static int look_set(int v)
{
    char wp[240], own[240], lk[240], src[260], tmp[240];
    int cur = look_now(), ok = 1;
    FILE *fp;
    app_file(wp, sizeof wp, "wallpaper.jpg"); app_file(own, sizeof own, "wallpaper-own.jpg"); app_file(lk, sizeof lk, "topflow-look");
    if (cur == 9 && v != 9 && rename(wp, own) != 0) return 0;          /* keep someone's own picture */
    if (v == 0) { if (cur >= 1 && cur <= LOOKS) unlink(wp); }
    else if (v == 9) { if (rename(own, wp) != 0) return 0; }
    else {
        char b[8192];
        size_t n;
        FILE *in, *out;
        snprintf(src, sizeof src, "%s/wallpapers/%d.jpg", app_file(tmp, sizeof tmp, "ui"), v);
        snprintf(tmp, sizeof tmp, "%s.part", wp);
        if (!(in = fopen(src, "rb"))) return 0;
        if (!(out = fopen(tmp, "wb"))) { fclose(in); return 0; }
        while ((n = fread(b, 1, sizeof b, in)) > 0) if (fwrite(b, 1, n, out) != n) ok = 0;
        fclose(in);
        if (fclose(out) != 0) ok = 0;
        if (!ok || rename(tmp, wp) != 0) { unlink(tmp); return 0; }
    }
    if ((fp = fopen(lk, "w"))) { fprintf(fp, "%d\n", v); fclose(fp); }
    return 1;
}
/* glass= in wallpaper.conf (zwrt-devui reads it), the other lines kept */
static int clear_now(void)
{
    char f[240], l[64];
    int v = 50;
    FILE *fp = fopen(app_file(f, sizeof f, "wallpaper.conf"), "r");
    if (fp) { while (fgets(l, sizeof l, fp)) (void)sscanf(l, "glass=%d", &v); fclose(fp); }
    return v;
}
static void clear_set(int v)
{
    char f[240], t[250], l[64], keep[512] = "";
    FILE *fp = fopen(app_file(f, sizeof f, "wallpaper.conf"), "r");
    if (fp) { while (fgets(l, sizeof l, fp)) if (strncmp(l, "glass=", 6) && strlen(keep) + strlen(l) < sizeof keep) strcat(keep, l); fclose(fp); }
    snprintf(t, sizeof t, "%s.part", f);
    if (!(fp = fopen(t, "w"))) return;
    fprintf(fp, "glass=%d\n%s", v, keep);
    if (fclose(fp) == 0) (void)rename(t, f); else unlink(t);
}

static const char *st_key(const char *page)     /* the 网络数据 pages, by what linkd calls them */
{
    static const char *const P[][2] = { { "data.html", "hub" }, { "link.html", "failover" }, { "strank.html", "rank" }, { "stdev.html", "device" },
                                        { "stquality.html", "quality" }, { "stsignal.html", "signal" }, { "stnbr.html", "nbr" }, { "stspeeds.html", "speeds" },
                                        { "sttime.html", "time" }, { "sttimedev.html", "timedev" }, { "stblock.html", "block" }, { "stbackup.html", "backup" },
                                        { "stsplit.html", "split" }, { "stsplitk.html", "splitk" }, { "stsplitto.html", "splitto" }, { "stsplitdev.html", "splitdev" },
                                        { "strp.html", "rp" }, { "strpg.html", "rpg" }, { "strprules.html", "rprules" }, { "strpconns.html", "rpconns" } };
    static const char *const T[] = { "traffic0", "traffic1", "traffic2" };
    if (!strcmp(page, "usage.html")) return g_all ? "month" : T[g_acc];
    for (size_t i = 0; i < LEN(P); i++) if (!strcmp(page, P[i][0])) return P[i][1];
    return NULL;
}

static void st_ask(const char *pg)
{
    job_t j = job(J_ST_LOAD);
    set(j.value, sizeof j.value, pg);
    (void)push(&j);
}

void pa_action(const char *a, uint32_t now, pa_out_t *out)
{
    static const char *const CUTS[] = { "data", "roam", "line:", "card:", "sim:", "redial", "pick:", "dv:", "tune", "routes", "apn", "es:", "press" };
    for (size_t i = 0; i < LEN(CUTS); i++) if (!strncmp(a, CUTS[i], strlen(CUTS[i]))) pa_quiet(now);
    memset(out, 0, sizeof *out);
    const char *arg = strchr(a, ':');
    arg = arg ? arg + 1 : "";
#define IS(s) (!strcmp(a, s))
#define HAS(s) (!strncmp(a, s ":", sizeof(s)))

    /* keyboard */
    if (HAS("k"))            { type_char((unsigned)strtoul(arg, NULL, 16) & 127); return; }
    if (IS("del"))           { del_char(); return; }
    if (IS("clr"))           { I.val[0] = 0; I.bad[0] = 0; I.py[0] = 0; compose(); return; }
    if (HAS("layer"))        { I.layer = atoi(arg) & 3; return; }
    if (IS("ok"))            { if (I.py[0]) first_word(); else save_input(now, out); return; }
    if (IS("zh"))            { I.zh = I.zhok && !I.zh; I.layer = 0; I.py[0] = 0; compose(); return; }
    if (HAS("c"))            { choose(atoi(arg)); return; }
    if (IS("cn"))            { if (I.page + 1 < (int)LEN(I.start) && I.start[I.page + 1] < I.cn) I.page++; return; }
    if (IS("cp"))            { if (I.page) I.page--; return; }
    if (IS("cancel"))        { memset(I.val, 0, sizeof I.val); set(out->go, sizeof out->go, I.back[0] ? I.back : "settings.html"); return; }

    if (HAS("look"))  { int v = atoi(arg); if ((v >= 0 && v <= LOOKS) || (v == 9 && has_own())) { if (v != look_now()) set(out->toast, sizeof out->toast, look_set(v) ? (v ? "切换为玻璃风格" : "切换为经典风格") : "切换失败，存储空间可能不足"); } return; }
    if (HAS("gclear")) { int v = atoi(arg); if (v >= 0 && v <= 100) clear_set(v); return; }

    /* 网络数据: a link on a page linkd laid out */
    if (HAS("sa")) {
        int n = atoi(arg);
        const char *pg = st_key(g_page);
        char go[24] = "";
        job_t j = job(J_ST_DO);
        if (!pg || !arg[0] || n < 0 || n >= S.st.n || S.st.have != 1 || strcmp(S.st.page, pg)) return;
        if (S.st.a[n].confirm[0] && !twice(a, now, out, S.st.a[n].confirm)) return;
        if (json_get(S.st.a[n].body, "go", go, sizeof go) && st_key(go)) { if (!strcmp(go, "usage.html")) g_all = g_want_all = 1; set(out->go, sizeof out->go, go); pg = st_key(go); }
        set(j.action, sizeof j.action, S.st.a[n].path);
        set(j.params, sizeof j.params, S.st.a[n].body);
        set(j.value, sizeof j.value, pg);
        {
            const char *pth = S.st.a[n].path;
            set(j.ok, sizeof j.ok, !strcmp(pth, "/stats/lock") ? "已锁定，正在重新连接" : !strcmp(pth, "/stats/cap") ? "上限已保存" : !strcmp(pth, "/stats/ack") ? "已忽略" :
                !strcmp(pth, "/care/snap") ? "备份完成" : !strcmp(pth, "/care/restore") ? "正在恢复，服务将重新启动" : !strcmp(pth, "/care/snapdel") ? "已删除" :
                !strcmp(pth, "/care/update") ? "正在下载规则" : !strcmp(pth, "/split/to") || !strcmp(pth, "/split/mode") ? "已保存，正在应用设置" : !strcmp(pth, "/proxy/rp/reset") ? "正在恢复默认规则" : !strcmp(pth, "/proxy/rp/pick") ? "已切换" : !strcmp(pth, "/proxy/rp/update") ? "正在更新规则集" : !strcmp(pth, "/proxy/rp/on") || !strcmp(pth, "/proxy/rp/rule") ? "已保存，正在应用设置" : !strcmp(pth, "/care/pause") || !strcmp(pth, "/care/pass") || !strcmp(pth, "/care/bonus") || !strcmp(pth, "/care/time") ? "已保存" : "");
        }
        (void)push(&j);
        return;
    }

    /* Wi-Fi */
    if (IS("reveal"))        { g_reveal = !g_reveal; return; }
    if (HAS("band"))         { g_band5 = arg[0] == '5'; return; }
    if (HAS("edit")) {
        int g = arg[0] == 'g';
        const ap_t *ap = &S.ap[ap_shown(g)];
        const char *back = g ? "guest.html" : "wifi.html";
        if (!strcmp(arg, "ssid") || !strcmp(arg, "gssid"))
            ask(g ? IN_GSSID : IN_SSID, g ? "访客网络名称" : "名称", "最多 32 位，一个汉字占 3 位", ap->ssid, 32, 0, back, out);
        else if (!strcmp(arg, "key") || !strcmp(arg, "gkey"))
            ask(g ? IN_GKEY : IN_KEY, g ? "访客网络密码" : "无线局域网密码", "8 到 63 位，分大小写", ap->key, 63, 0, back, out);
        else if (!strcmp(arg, "name"))
            ask(IN_NAME, "设备备注", "轻点“中”切换拼音和英文", "", 30, 0, "remark.html", out), set(I.back, sizeof I.back, "device.html");
        else if (!strcmp(arg, "quota")) {
            char v[24] = "";
            if (acc_plan() > 0) snprintf(v, sizeof v, "%.10g", (double)(long)(acc_plan() / GIB * 10 + .5) / 10);
            ask(IN_QUOTA, g_acc == 1 ? "卡 2 每月流量" : g_acc ? "卡 3 每月流量" : "卡 1 每月流量", "套餐内通用流量", v, 7, 2, "plan.html", out);
        } else if (!strcmp(arg, "used")) {
            char v[24];
            snprintf(v, sizeof v, "%.10g", (double)(long)(acc_used() / GIB * 10 + .5) / 10);
            ask(IN_USED, g_acc == 1 ? "卡 2 本期用量" : g_acc ? "卡 3 本期用量" : "卡 1 本期用量", "参照运营商短信填写", v, 7, 2, "plan.html", out);
        } else if (!strcmp(arg, "to"))
            ask(IN_TO, "收信号码", "例如 10086", g_to, 20, 1, "ask.html", out);
        else if (!strcmp(arg, "text"))
            ask(IN_TEXT, "信息内容", "轻点“中”使用拼音输入", g_text, 210, 0, "ask.html", out);
        return;
    }
    if (IS("guest")) {
        int on = S.ap[AP_GUEST2].on || S.ap[AP_GUEST5].on;
        if (S.busy[0]) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (on && !twice("guest", now, out, "再次轻点关闭访客网络")) return;
        control("wifi.guest.set", on ? "访客网络已关闭" : "访客网络已打开", "正在切换，无线局域网将短暂断开", J_WIFI_LOAD, "{\"enabled\":%s}", on ? "false" : "true");
        return;
    }
    if (HAS("gtime")) {
        int m = atoi(arg);
        if (m < 0) { dv_do("/dev/guestday", S.dv.guest_today ? "已改为不限时" : "今天 24:00 自动关闭", "{\"on\":%s}", S.dv.guest_today ? "false" : "true"); return; }
        if (S.dv.guest_today) dv_do("/dev/guestday", "", "{\"on\":false}");
        if (m != S.guest_minutes) control("wifi.guest.set", "时限已保存", "正在保存，无线局域网将短暂断开", J_WIFI_LOAD, "{\"active_time\":%d}", m);
        return;
    }

    /* devices */
    if (HAS("dev"))          { if (mac_ok(arg)) { g_ename[0] = 0; set(g_mac, sizeof g_mac, arg); set(out->go, sizeof out->go, "device.html"); } return; }
    if (HAS("egof")) {                  /* from a page of 分流: the device may be away, then only that page has its name */
        char at[40];
        const char *p, *q;
        if (!mac_ok(arg)) return;
        set(g_mac, sizeof g_mac, arg); g_ename[0] = 0;
        snprintf(at, sizeof at, "egof:%s'", arg);
        if ((p = strstr(S.st.html, at)) && (p = strstr(p, "class='lit'>")) && (q = strchr(p += 12, '<'))) snprintf(g_ename, sizeof g_ename, "%.*s", (int)(q - p), p);
        set(out->go, sizeof out->go, "egress.html");
        return;
    }
    if (HAS("preset")) {
        int i = atoi(arg);
        if (i >= 0 && i < (int)LEN(PRESET) && mac_ok(g_mac)) {
            control("client.rename", "备注已保存", "正在保存", -1, "{\"mac\":\"%s\",\"hostname\":\"%s\"}", g_mac, PRESET[i]);
            set(out->go, sizeof out->go, "device.html");
        }
        return;
    }
    if (IS("kick")) {
        if (!mac_ok(g_mac) || !twice("kick", now, out, "")) return;
        control("client.kick", "已断开，设备可能自动重连", "正在断开", -1, "{\"macs\":\"%s\"}", g_mac);
        return;
    }
    if (IS("block")) {
        if (!mac_ok(g_mac) || !twice("block", now, out, "")) return;
        control("client.block", "已屏蔽", "正在屏蔽，无线局域网将短暂断开", -1, "{\"mac\":\"%s\"}", g_mac);
        set(out->go, sizeof out->go, "devices.html");
        return;
    }
    if (HAS("unblock")) {
        char key[24];
        snprintf(key, sizeof key, "u%.17s", arg);
        if (!mac_ok(arg) || !twice(key, now, out, "再次轻点取消屏蔽")) return;
        control("client.unblock", "已取消屏蔽", "正在保存，无线局域网将短暂断开", -1, "{\"mac\":\"%s\"}", arg);
        return;
    }

    /* SMS commands */
    if (HAS("cmd")) {
        int op = operator_of(g_scard), i = atoi(arg);
        if (op >= 0 && i >= 0 && i < 3) { set(g_to, sizeof g_to, CMD[op][i].to); set(g_text, sizeof g_text, CMD[op][i].text); }
        return;
    }
    if (IS("send"))          { send_sms(now, out); return; }
    if (HAS("smsvia"))       { int i = atoi(arg); if (i >= 0 && i < 3) { if (g_scard != i) g_to[0] = g_text[0] = 0; g_scard = i; } return; }
    if (IS("smsclr")) {                 /* what the first tap counted is what the second one deletes */
        static char body[260];
        char key[24];
        int n = 0;
        snprintf(key, sizeof key, "smsclr:%d", g_sshow);
        if (S.smk.run) { set(out->toast, sizeof out->toast, "正在清空短信"); return; }
        if (!armed(key, now)) {
            set(body, sizeof body, "{\"cards\":{");
            for (int i = 0; i < 3; i++) if ((g_sshow < 0 || g_sshow == i) && S.sm[i].total > 0 && S.sm[i].mark[0]) {
                add(body, sizeof body, "%s\"%s\":\"%s\"", n ? "," : "", SIM_ID[i], S.sm[i].mark);
                n += S.sm[i].total;
            }
            add(body, sizeof body, "}}");
            if (!n) return;
            (void)twice(key, now, out, "");
            if (g_sshow < 0) snprintf(out->toast, sizeof out->toast, "将删除全部 %d 条短信，无法撤销", n);
            else snprintf(out->toast, sizeof out->toast, "将删除卡 %d 的 %d 条短信，无法撤销", g_sshow + 1, n);
            return;
        }
        (void)twice(key, now, out, "");
        job_t j = job(J_SMS_DO);
        set(j.action, sizeof j.action, "/sms/clear");
        set(j.params, sizeof j.params, body);
        set(j.busy, sizeof j.busy, "正在清空短信");
        g_clr_after = S.smk.no;
        g_clr_bad = 0;
        (void)push(&j);
        return;
    }
    if (HAS("smscard"))      { int i = atoi(arg); if (i >= -1 && i < 3) g_sshow = i; return; }

    /* eSIM */
    if (HAS("esl")) {
        int i = arg[0] - '0';
        if (i < 0 || i > 2 || i == g_esl) return;
        g_esl = i;
        g_es[0] = g_esn[0] = g_armed[0] = 0;
        push_load(J_ES_LOAD, i);
        return;
    }
    if (HAS("esim"))         { if (es_find(arg)) { set(g_es, sizeof g_es, arg); set(out->go, sizeof out->go, "esimone.html"); } return; }
    if (HAS("esmsg"))        { if (esn_find(arg)) { set(g_esn, sizeof g_esn, arg); set(out->go, sizeof out->go, "esimmsg.html"); } return; }
    if (HAS("es")) {
        const esim_t *p = es_find(g_es);
        const esmsg_t *m = esn_find(g_esn);
        int go_list = 0;
        char off[72], ttl[40];
        snprintf(off, sizeof off, "%s 将断开约 30 秒，再次轻点确认", SIM_NAME[g_esl]);
        snprintf(ttl, sizeof ttl, "%s 的激活码", SIM_NAME[g_esl]);
        if (!strcmp(arg, "cancel"))  { es_do("/esim/cancel", "{}"); return; }
        if (!strcmp(arg, "dismiss")) { es_do("/esim/dismiss", "{}"); return; }
        if (!strcmp(arg, "yes"))     { es_do("/esim/answer", "{\"accept\":true}"); return; }
        if (!strcmp(arg, "no"))      { es_do("/esim/answer", "{\"accept\":false}"); return; }
        if (!strcmp(arg, "code"))    { ask(IN_ESANSWER, "确认码", "由运营商另行提供", "", 40, 0, "esim.html", out); return; }
        if (es_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (!strcmp(arg, "scan"))    { es_do("/esim/scan", "{}"); return; }
        if (!strcmp(arg, "power"))   { if (twice("espower", now, out, off)) es_do("/esim/scan", "{\"power\":true}"); return; }
        if (!strcmp(arg, "add"))     { ask(IN_ESCODE, ttl, "LPA:1$ 开头，分大小写", "LPA:1$", 255, 0, "esim.html", out); return; }
        if (!strcmp(arg, "sendall")) { es_do("/esim/notify", "{}"); return; }
        if (!strcmp(arg, "send") && m) { es_do("/esim/notify", "{\"%s\":%s}", m->no[0] == 's' ? "sent" : "seq", m->no + 1); set(out->go, sizeof out->go, "esimnote.html"); return; }
        if (!strcmp(arg, "forget") && m && m->no[0] == 'n') { if (twice("esforget", now, out, "运营商将无法收到此通知，再次轻点确认")) { es_do("/esim/forget", "{\"seq\":%s}", m->no + 1); set(out->go, sizeof out->go, "esimnote.html"); } return; }
        if (!p) return;
        if (!strcmp(arg, "name"))    { ask(IN_ESNAME, "eSIM 名称", "留空则使用原名称", p->nick, 63, 0, "esim.html", out); return; }
        if (!strcmp(arg, "on") && !p->on && twice("eson", now, out, off)) { es_do("/esim/enable", "{\"iccid\":\"%s\"}", g_es); go_list = 1; }
        if (!strcmp(arg, "del") && !p->on && twice("esdel", now, out, "此操作无法撤销，再次轻点确认")) { es_do("/esim/delete", "{\"iccid\":\"%s\"}", g_es); go_list = 1; }
        if (go_list) set(out->go, sizeof out->go, "esim.html");
        return;
    }

    /* mobile data */
    if (HAS("sim")) {
        int i = arg[0] - '0', want = arg[0] && arg[1] == ':' ? arg[2] - '0' : -1;
        char id[16];
        job_t j = job(J_SIM_SET);
        if (i < 0 || i > 2 || want < 0 || want > 1 || S.sim_src[i] == want) return;
        if (S.busy[0]) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (i == S.es.jline && es_running()) { set(out->toast, sizeof out->toast, "正在操作 eSIM，完成后再切换"); return; }
        snprintf(id, sizeof id, "sim:%d:%d", i, want);
        if (!twice(id, now, out, i ? "该卡将短暂断开，再次轻点确认" : "将短暂断网，再次轻点确认")) return;
        j.slot = i;
        j.guest = want;
        snprintf(j.busy, sizeof j.busy, "正在将%s 切换为%s", SIM_NAME[i], SIM_SRC[want]);
        (void)push(&j);
        return;
    }
    if (HAS("line")) {
        int i = arg[0] - '0';
        char id[12];
        if (i < 0 || i > 2 || S.dv.have != 1) return;
        if (dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        snprintf(id, sizeof id, "line:%d", i);
        if (S.dv.on[i] && !twice(id, now, out, "再次轻点关闭蜂窝数据")) return;
        dv_do("/dev/line", "", "{\"id\":\"%s\",\"on\":%s}", SIM_ID[i], S.dv.on[i] ? "false" : "true");
        return;
    }
    if (HAS("card")) {
        int i = arg[0] - '0';
        char id[12];
        if (i < 0 || i > 2 || S.dv.have != 1) return;
        if (dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (i == S.es.jline && es_running()) { set(out->toast, sizeof out->toast, "正在操作 eSIM，完成后再关闭"); return; }
        snprintf(id, sizeof id, "card:%d", i);
        if (S.dv.card[i] && !twice(id, now, out, "将断网且无法接收短信，再次轻点确认")) return;
        dv_do("/dev/card", "", "{\"id\":\"%s\",\"on\":%s}", SIM_ID[i], S.dv.card[i] ? "false" : "true");
        return;
    }
    if (IS("agg")) {
        if (S.dv.have != 1) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (S.dv.bonded == 1 && !twice("agg", now, out, "再次轻点关闭聚合")) return;
        dv_do("/dev/agg", S.dv.bonded == 1 ? "正在关闭聚合" : "正在打开聚合", "{\"on\":%s}", S.dv.bonded == 1 ? "false" : "true");
        return;
    }
    if (IS("guard")) { dv_do("/dev/guard", S.dv.guard ? "已关闭" : "已打开，漫游时停用 SA", "{\"on\":%s}", S.dv.guard ? "false" : "true"); return; }
    if (HAS("dv")) {
        if (!strcmp(arg, "dismiss")) { dv_do("/dev/dismiss", "", "{}"); return; }
        if (dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (!strcmp(arg, "sms"))  { dv_do("/dev/sms", "", "{\"on\":%s}", S.dv.sms_left > 0 ? "false" : "true"); return; }
        if (!strcmp(arg, "scan")) {
            char t[80];
            snprintf(t, sizeof t, "%s 将断开 1 至 %d 分钟，再次轻点确认", pa_card_name(SIM_ID[g_nsel]), g_nsel ? 3 : 2);
            if (twice("scan", now, out, t)) dv_do("/dev/scan", "", "{\"id\":\"%s\"}", SIM_ID[g_nsel]);
            return;
        }
        if (!strcmp(arg, "auto")) { if (S.dv.sel[g_nsel].manual == 1) dv_do("/dev/pick", "", "{\"id\":\"%s\"}", SIM_ID[g_nsel]); return; }
        return;
    }
    if (HAS("netcard")) { int v = atoi(arg); if (v >= 0 && v < 3 && v != g_nsel) { g_nsel = v; g_armed[0] = 0; } return; }
    if (HAS("pick")) {                 /* the place in the list; its content is sent, so an old list can't pick another one */
        int i = atoi(arg);
        char id[16];
        if (i < 0 || i >= S.dv.sel[g_nsel].n || S.dv.sel[g_nsel].net[i].state == 3) return;
        if (dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        snprintf(id, sizeof id, "pick:%d", i);
        if (!twice(id, now, out, "将短暂断网，再次轻点确认")) return;
        dv_do("/dev/pick", "", "{\"id\":\"%s\",\"plmn\":\"%s\",\"rat\":\"%s\"}", SIM_ID[g_nsel], S.dv.sel[g_nsel].net[i].plmn, S.dv.sel[g_nsel].net[i].rat);
        return;
    }
    if (IS("data")) {                   /* every card that is on, not just 5G: with 5G off the switch is about the 4G cards */
        int five = S.dv.have != 1 || USE(S.dv, 0);
        if (D.data_on && !twice("data", now, out, "再次轻点关闭蜂窝数据")) return;
        if (S.dv.have == 1) dv_do("/dev/data", five ? "" : D.data_on ? "蜂窝数据已关闭" : "正在连接网络", "{\"on\":%s}", D.data_on ? "false" : "true");
        if (five) control(D.data_on ? "cellular.disconnect" : "cellular.connect", D.data_on ? "蜂窝数据已关闭" : "正在连接网络", "正在切换", -1, "{}");
        return;
    }
    if (IS("roam")) {
        if (D.roam != 1 && !twice("roam", now, out, "漫游可能会产生额外费用，再次轻点确认")) return;
        control("cellular.set", D.roam == 1 ? "数据漫游已关闭" : "数据漫游已打开", "正在保存", -1, "{\"roaming\":%d}", D.roam != 1);
        return;
    }

    /* plan */
    if (IS("limit")) {
        if (acc_plan() <= 0) pa_action("edit:quota", now, out);
        else dv_do("/dev/plan", acc_on() ? "已关闭流量提醒" : "已打开流量提醒", "{\"id\":\"%s\",\"bytes\":%.0f,\"on\":%s}", SIM_ID[g_acc], acc_plan(), acc_on() ? "false" : "true");
        return;
    }
    if (HAS("use")) { int v = atoi(arg); if (v >= 0 && v <= 2) { g_want_acc = v; set(out->go, sizeof out->go, "usage.html"); } return; }     /* a card on the home page */
    if (HAS("acc")) { int v = atoi(arg); if (v >= 0 && v <= 2) { g_acc = v; g_all = 0; } else if (v == 3) g_all = 1; if (st_key(g_page)) st_ask(st_key(g_page)); return; }
    if (HAS("day")) {
        int d = atoi(arg);
        if (d >= 1 && d <= 31) {
            char ok[40];
            snprintf(ok, sizeof ok, "每月 %d 日清零", d);
            dv_do("/dev/day", ok, "{\"id\":\"%s\",\"day\":%d}", SIM_ID[g_acc], d);
            set(out->go, sizeof out->go, "plan.html");
        }
        return;
    }

    /* APN */
    if (HAS("apnslot"))      { int s = atoi(arg); if (s == 1 || s == 101 || s == 201) { g_armed[0] = 0; g_apndel = 0; pthread_mutex_lock(&g_mu); g_sh.apn = 0; g_sh.apn_slot = s; g_sh.prof_n = 0; g_gen++; pthread_mutex_unlock(&g_mu); push_load(J_APN_LOAD, s); } return; }
    if (IS("apnauto") || HAS("apnuse")) {
        int i = IS("apnauto") ? -1 : atoi(arg);
        if (i >= S.prof_n) return;
        if (i < 0 ? S.apn_mode == 0 : S.apn_mode == 1 && !strcmp(S.apn_on, S.prof[i].id)) return;
        if (S.apn_slot != 1 && dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (!twice(a, now, out, "切换 APN 将短暂断网，再次轻点确认")) return;
        if (S.apn_slot != 1) { dv_do("/dev/apn/use", "", "{\"card\":\"%s\",\"id\":\"%s\"}", APN_CARD(S.apn_slot), i < 0 ? "" : S.prof[i].id); return; }
        job_t j = job(J_CTL);
        set(j.busy, sizeof j.busy, "正在切换 APN");
        j.slot = S.apn_slot;
        if (i >= 0) {                  /* pick the profile first, then manual mode */
            set(j.action, sizeof j.action, "apn.enable");
            snprintf(j.params, sizeof j.params, "{\"slot_id\":%d,\"profile_id\":\"%.64s\"}", S.apn_slot, S.prof[i].id);
            (void)push(&j);
            j.chain = 1;
        }
        set(j.action, sizeof j.action, "apn.set_mode");
        snprintf(j.params, sizeof j.params, "{\"slot_id\":%d,\"mode\":%d}", S.apn_slot, i >= 0);
        set(j.ok, sizeof j.ok, "APN 已切换");
        j.after = J_APN_LOAD;
        (void)push(&j);
        return;
    }
    if (IS("apndel")) { g_apndel = !g_apndel; g_armed[0] = 0; return; }
    if (HAS("apnrm")) {
        int i = atoi(arg);
        if (S.apn_slot == 1 || i < 0 || i >= S.prof_n) return;
        if (S.apn_mode == 1 && !strcmp(S.apn_on, S.prof[i].id)) { set(out->toast, sizeof out->toast, "正在使用，请先切换到其他 APN"); return; }
        if (!twice(a, now, out, "再次轻点删除此 APN")) return;
        if (S.prof_n < 2) g_apndel = 0;
        dv_do("/dev/apn/delete", "APN 已删除", "{\"card\":\"%s\",\"id\":\"%s\"}", APN_CARD(S.apn_slot), S.prof[i].id);
        return;
    }
    if (IS("apnadd") || HAS("apnedit")) {
        int i = IS("apnadd") ? -1 : atoi(arg);
        if (i >= S.prof_n) return;
        if (S.apn_slot != 1 && dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        ask(IN_APN, i < 0 ? "添加 APN" : "更改 APN", "参照运营商参数填写", i < 0 ? "" : S.prof[i].apn, 64, 0, "apn.html", out);
        set(I.id, sizeof I.id, i < 0 ? "" : S.prof[i].id);
        return;
    }

    /* Wi-Fi radio */
    if (HAS("rband"))        { g_rband = arg[0] == '5'; return; }
    if (HAS("ch"))           { int v = atoi(arg); if (v != S.rad[g_rband].channel) radio_set("wireless.config", "channel", v, "信道已保存", now, out); return; }
    if (HAS("bw"))           { int v = atoi(arg); if (v != S.rad[g_rband].width) radio_set("wifi.bandwidth.set", "width", v, "带宽已保存", now, out); return; }
    if (HAS("pw"))           { int v = atoi(arg); if (v != S.rad[g_rband].pct) radio_set("wifi.txpower.apply", "percent", v, "发射功率已保存", now, out); return; }

    /* battery, maintenance */
    if (IS("charge")) {
        control("battery.charge_protection.set", S.charge_off ? "优化电池充电已打开" : "优化电池充电已关闭", "正在保存", J_CHARGE_LOAD, "{\"disabled\":%s}", S.charge_off ? "false" : "true");
        return;
    }
    if (IS("chargenow"))     { control("battery.charge_protection.release", "本次充电至 100%", "正在保存", J_CHARGE_LOAD, "{}"); return; }
    if (IS("rec") || IS("recboot")) {
        if (S.busy[0]) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (S.rec != 1) { set(out->toast, sizeof out->toast, "无法读取设置，请稍后再试"); return; }
        if (IS("rec")) rec_save(!S.rec_on, S.rec_boot, S.rec_on ? "自动恢复已关闭" : "自动恢复已打开");
        else if (S.rec_boot || twice("recboot", now, out, "长时间断网将自动重新启动，再次轻点确认"))
            rec_save(S.rec_on, !S.rec_boot, S.rec_boot ? "自动重新启动已关闭" : "自动重新启动已打开");
        return;
    }
    if (IS("rb") || HAS("rbh") || HAS("rbm")) {
        int on = D.rb_on, h = D.rb_h, m = D.rb_m;
        char ok[48];
        if (IS("rb")) on = !on; else if (HAS("rbh")) h = atoi(arg); else m = atoi(arg);
        if (h < 0 || h > 23 || m < 0 || m > 59) return;
        D.rb_on = on; D.rb_h = h; D.rb_m = m;
        g_rb_hold = now + 3500;
        snprintf(ok, sizeof ok, on ? "每天 %02d:%02d 重新启动" : IS("rb") ? "定时重新启动已关闭" : "时间已改为 %02d:%02d", h, m);
        control("schedule.reboot.set", ok, "正在保存", -1, "{\"enabled\":%s,\"time\":\"%02d:%02d\"}", on ? "true" : "false", h, m);
        return;
    }

    /* cell lock, NAT */
    if (IS("locknr") || IS("locklte")) {
        int nr = IS("locknr");
        if (nr ? D.nr_pci < 0 || !D.nr_ch || !D.nr_band : D.lte_pci < 0 || !D.lte_ch) return;
        if (!twice(a, now, out, "更换地点后可能无网络，再次轻点确认")) return;
        if (nr) control("cell.lock_nr", "已锁定 5G 小区", "正在锁定", -1, "{\"pci\":\"%d\",\"arfcn\":\"%ld\",\"band\":\"%d\"}", D.nr_pci, D.nr_ch, D.nr_band);
        else    control("cell.lock_lte", "已锁定 4G 小区", "正在锁定", -1, "{\"pci\":\"%d\",\"earfcn\":\"%ld\"}", D.lte_pci, D.lte_ch);
        return;
    }
    if (IS("unlockcell"))    { control("cell.unlock_all", "已解除锁定", "正在解除锁定", -1, "{}"); return; }
    if (IS("nat"))           { job_t j = job(J_NAT_RUN); if (S.busy[0]) return; set(j.busy, sizeof j.busy, "正在检测，最长 20 秒"); (void)push(&j); return; }

    /* speed test, signal finder */
    if (IS("splite")) { if (!sp_running()) g_sp_lite = !g_sp_lite; return; }
    if (HAS("spline")) { int v = atoi(arg); if (v >= -1 && v <= 2 && !sp_running()) g_sp_line = v; return; }
    if (HAS("spsrv")) { int v = atoi(arg); if ((v == 0 || v == 1) && !sp_running()) g_sp_srv = v; return; }
    if (IS("speed")) {
        if (S.dv.have != 1) set(out->toast, sizeof out->toast, "设备服务尚未就绪");
        else if (sp_running()) dv_do("/dev/stop", "", "{}");
        else if (dv_running()) set(out->toast, sizeof out->toast, "上一操作尚未完成");
        else if (g_sp_line < 0) dv_do("/dev/speed", "", "{\"on\":%s,\"server\":\"%s\"}", g_sp_lite ? "true" : "false", g_sp_srv ? "taier" : "cloudflare");
        else dv_do("/dev/speed", "", "{\"id\":\"%s\",\"on\":%s,\"server\":\"%s\"}", SIM_ID[g_sp_line], g_sp_lite ? "true" : "false", g_sp_srv ? "taier" : "cloudflare");
        return;
    }
    if (IS("exit")) {
        if (S.dv.have != 1) set(out->toast, sizeof out->toast, "设备服务尚未就绪");
        else if (dv_running()) { if (strcmp(S.dv.kind, "exit")) set(out->toast, sizeof out->toast, "上一操作尚未完成"); }
        else dv_do("/dev/exit", "", "{}");
        return;
    }
    if (IS("tune") || IS("untune")) {
        if (S.dv.have != 1) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (IS("tune")) { if (!twice(a, now, out, "将断网数分钟，再次轻点确认")) return; dv_do("/dev/tune", "", "{}"); }
        else dv_do("/dev/untune", "已恢复全部频段", "{}");
        return;
    }
    if (IS("redial") || IS("routes") || IS("factory")) {
        if (S.dv.have != 1) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (dv_running()) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
        if (!twice(a, now, out, "")) return;
        if (IS("redial")) dv_do("/dev/redial", "", "{}");
        else if (IS("routes")) dv_do("/dev/routes", "", "{}");
        else dv_do("/dev/factory", "正在恢复原厂界面", "{\"on\":true}");
        return;
    }
    if (HAS("px")) {
        if (S.px.have != 1) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (!strcmp(arg, "on")) {
            if (S.px.state == 1 || S.px.job[0]) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
            if (S.px.on) { if (twice("pxoff", now, out, "关闭后流量直连，再次轻点确认")) px_do("/proxy/on", "", "{\"on\":false}"); }
            else if (!S.px.installed) set(out->toast, sizeof out->toast, "未安装 mihomo");
            else if (!S.px.nsub) set(out->go, sizeof out->go, "subs.html");
            else px_do("/proxy/on", "", "{\"on\":true}");
        }
        else if (!strcmp(arg, "kill")) { if (!S.px.kill || twice("pxkill", now, out, "代理中断后将明文传输，再次轻点确认")) px_do("/proxy/kill", S.px.kill ? "断线保护已关闭" : "断线保护已打开", "{\"on\":%s}", S.px.kill ? "false" : "true"); }
        else if (!strcmp(arg, "test") || !strcmp(arg, "update") || !strcmp(arg, "check")) { char p[24]; snprintf(p, sizeof p, "/proxy/%s", arg); px_do(p, "", "{}"); }
        else if (!strncmp(arg, "out:", 4) || !strncmp(arg, "alt:", 4)) {      /* 节点出站: the card, and the one for when it is down; -1 the usual way */
            int v = atoi(arg + 4), a_ = arg[0] == 'o' ? v : S.px.nvia ? S.px.via[0] : -1, b_ = arg[0] == 'a' ? v : S.px.nvia > 1 ? S.px.via[1] : -1;
            char l[24] = "", ok[60];
            if (v < -1 || v > 2) return;
            if (S.px.job[0] || S.px.state == 1) { set(out->toast, sizeof out->toast, "上一操作尚未完成"); return; }
            if (a_ < 0 || a_ == b_) b_ = -1;
            if (a_ >= 0) snprintf(l, sizeof l, "\"%s\"%s%s%s", SIM_ID[a_], b_ >= 0 ? ",\"" : "", b_ >= 0 ? SIM_ID[b_] : "", b_ >= 0 ? "\"" : "");
            if (a_ < 0) snprintf(ok, sizeof ok, "节点出站已恢复默认"); else snprintf(ok, sizeof ok, "节点出站已改为卡 %d", a_ + 1);
            px_do("/proxy/out", arg[0] == 'a' ? "设置已保存" : ok, "{\"via\":[%s]}", l);
        }
        else if (!strcmp(arg, "auto")) px_do("/proxy/pick", "", "{\"name\":\"自动\"}");
        else if (!strncmp(arg, "node:", 5)) { int v = atoi(arg + 5); char n[200]; if (v >= 0 && v < S.px.n) px_do("/proxy/pick", "", "{\"name\":\"%s\"}", jesc(n, sizeof n, S.px.node[v].name)); }
        else if (!strncmp(arg, "del:", 4)) { if (twice(a, now, out, "再次轻点删除此订阅")) px_do("/proxy/remove", "已删除", "{\"index\":%d}", atoi(arg + 4)); }
        return;
    }
    if (IS("share")) { if (S.dv.have == 1) dv_do("/dev/share", S.dv.share ? "状态接口已关闭" : "状态接口已打开", "{\"on\":%s}", S.dv.share ? "false" : "true"); return; }
    if (IS("ssh")) {
        if (S.dv.ssh < 0) { set(out->toast, sizeof out->toast, "系统未提供 SSH"); return; }
        if (!twice("ssh", now, out, S.dv.ssh ? "再次轻点关闭 SSH" : "再次轻点打开 SSH")) return;
        dv_do("/dev/ssh", S.dv.ssh ? "SSH 已关闭" : "SSH 已打开", "{\"on\":%s}", S.dv.ssh ? "false" : "true");
        return;
    }
    if (IS("fota")) {
        int on = S.dv.fota == 1 || S.dv.fota == 2;
        if (S.dv.have != 1 || S.dv.fota < 0) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (S.dv.fota == 3) { set(out->toast, sizeof out->toast, "正在安装系统更新，请勿断电"); return; }
        if (on && !twice("fota", now, out, "系统更新可能移除 TopFlow。再次轻点允许")) return;
        dv_do("/dev/fota", on ? "已允许系统更新" : "已阻止系统更新", "{\"on\":%s}", on ? "false" : "true");
        return;
    }
    if (HAS("fan")) {
        static const char *const P[] = { "off", "automatic", "custom", "always_on" };
        for (int i = 0; i < 4; i++) if (!strcmp(arg, P[i])) dv_do("/dev/fan", i ? "风扇已设置" : "风扇已关闭", "{\"mode\":\"%s\"}", P[i]);
        return;
    }
    if (HAS("press")) { static const char *const P[] = { "none", "redial", "node" }; int v = atoi(arg); if (S.dv.have == 1 && v >= 0 && v <= 2 && v != S.dv.press) dv_do("/dev/screen", v ? "设置完成" : "已关闭", "{\"sleep_double_press\":\"%s\"}", P[v]); return; }
    if (IS("adb")) {
        if (S.dv.have != 1) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (!twice("adb", now, out, S.dv.adb > 0 ? "电脑将断开连接，重新启动后自动打开。再次轻点确认" : "再次轻点打开 ADB")) return;
        dv_do("/dev/adb", S.dv.adb > 0 ? "ADB 已关闭，重新启动后自动打开" : "ADB 已打开", "{\"on\":%s}", S.dv.adb > 0 ? "false" : "true");
        return;
    }
    if (HAS("eg")) {                    /* a device's own way, ahead of what 分流 and the proxy say */
        char to[104] = "", n[2 * sizeof to];
        const char *ok = "跟随分流";
        if (!mac_ok(g_mac)) return;
        if (S.px.lan != 1) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (!strcmp(arg, "direct")) { set(to, sizeof to, "direct"); ok = "该设备不经分流和代理"; }
        else if (!strncmp(arg, "node:", 5)) {
            int v = atoi(arg + 5);
            if (S.px.state != 2 || !S.px.on) { set(out->toast, sizeof out->toast, "请先打开代理"); return; }
            if (v < 0 || v >= S.px.n) return;
            snprintf(to, sizeof to, "node:%s", S.px.node[v].name); ok = "已固定使用该节点";
        } else if (!strncmp(arg, "sim:", 4)) {
            int v = atoi(arg + 4);
            if (v < 0 || v > 2) return;
            set(to, sizeof to, SIM_ID[v]); ok = v == 0 ? "该设备仅使用卡 1" : v == 1 ? "该设备仅使用卡 2" : "该设备仅使用卡 3";
        } else if (strcmp(arg, "def")) return;
        px_do("/split/device", ok, "{\"mac\":\"%s\",\"to\":\"%s\"}", g_mac, jesc(n, sizeof n, to));
        return;
    }
    if (HAS("lim")) {                   /* device page: limits, "d:<Mbit/s>" or "u:<Mbit/s>" */
        int v = atoi(arg + 2), d = lan_lim(g_mac, 0), u = lan_lim(g_mac, 1);
        if (!mac_ok(g_mac) || (arg[0] != 'd' && arg[0] != 'u') || v < 0 || v > 1000) return;
        if (S.px.lan != 1) { set(out->toast, sizeof out->toast, "设备服务尚未就绪"); return; }
        if (!S.px.tc && v) { set(out->toast, sizeof out->toast, "系统缺少 tc，无法限速"); return; }
        if (arg[0] == 'd') d = v; else u = v;
        px_do("/lan/limit", d || u ? "限速已设置" : "已取消限速", "{\"mac\":\"%s\",\"down\":%d,\"up\":%d}", g_mac, d, u);
        return;
    }
    if (IS("night")) {                  /* dim, dark sooner; off: as it was */
        int pct, au, off;
        scene_load();
        ui_screen_get(&pct, &au, &off);
        if (!SC.night) { SC.n_pct = pct; SC.n_auto = au; SC.n_off = off; ui_screen_set(4, 0, 30000); SC.night = 1; set(out->toast, sizeof out->toast, "夜间静默：最低亮度，30 秒熄屏"); }
        else { ui_screen_set(SC.n_pct > 0 ? SC.n_pct : 60, SC.n_auto, SC.n_off); SC.night = 0; set(out->toast, sizeof out->toast, "夜间静默已关闭"); }
        scene_save();
        return;
    }
    if (HAS("clear")) { if (twice(a, now, out, "再次轻点清除")) dv_do("/dev/clear", "已清除", "{\"what\":\"%s\"}", !strcmp(arg, "cells") ? "cells" : "log"); return; }
    if (IS("findreset"))     { memset(&F, 0, sizeof F); return; }
#undef IS
#undef HAS
}

/* ------------------------------------------------------------------ loop hooks */

int pa_typing(const char *subpage) { return !strcmp(subpage, "input.html"); }

int pa_keep_awake(const char *subpage, uint32_t now)
{
    if (sp_running()) return 1;
    return !strcmp(subpage, "find.html") && now - g_page_at < 5 * 60000u;
}

static int dv_card(void)                /* the card of the job, 0 to 2 */
{
    for (int i = 1; i < 3; i++) if (!strcmp(S.dv.line, SIM_ID[i])) return i;
    return 0;
}
static int on_dev_page(void)
{
    static const char *const P[] = { "tune.html", "lock.html", "sim.html", "link.html", "cool.html", "mobile.html", "nets.html", "apn.html", "sms.html", "plan.html", "day.html", "usage.html", "speed.html", "exit.html", "screen.html", "maint.html", "guest.html" };
    for (size_t i = 0; i < LEN(P); i++) if (!strcmp(g_page, P[i])) return 1;
    return 0;
}
static int on_esim_page(void) { return !strncmp(g_page, "esim", 4) || (!strcmp(g_page, "input.html") && I.kind >= IN_ESCODE && I.kind <= IN_ESNAME); }
static int on_wifi_page(void) { return !strcmp(g_page, "wifi.html") || !strcmp(g_page, "guest.html"); }

int pa_poll(const char *subpage, uint32_t now, pa_out_t *out)
{
    static unsigned seen, msg_seen;
    int need = 0;

    memset(out, 0, sizeof *out);
    if (strcmp(g_page, subpage)) {
        if (!strcmp(subpage, "usage.html") && strcmp(g_page, "plan.html")) {     /* the card that needs a look, else card 1 */
            g_acc = 0; g_all = g_want_all; g_want_all = 0;
            for (int i = 2; i >= 0; i--) if (S.dv.acc[i].on && S.dv.acc[i].plan > 0 && S.dv.acc[i].used * 100 >= S.dv.acc[i].plan * S.dv.acc[i].ratio) g_acc = i;
            if (g_want_acc >= 0) g_acc = g_want_acc;
            g_want_acc = -1;
        }
        set(g_page, sizeof g_page, subpage);
        g_page_at = g_load_at = now;
        g_armed[0] = 0;
        g_reveal = 0;
        if (on_wifi_page()) push_load(J_WIFI_LOAD, 0);
        else if (!strcmp(subpage, "apn.html")) { g_apndel = 0; push_load(J_APN_LOAD, S.apn_slot); }
        else if (!strcmp(subpage, "find.html")) memset(&F, 0, sizeof F);
        else if (!strcmp(subpage, "settings.html") && !S.wifi) push_load(J_WIFI_LOAD, 0);
        else if (!strcmp(subpage, "radio.html")) push_load(J_RADIO_LOAD, 0);
        else if (!strcmp(subpage, "power.html")) push_load(J_CHARGE_LOAD, 0);
        else if (!strcmp(subpage, "auto.html")) push_load(J_REC_LOAD, 0);
        else if (!strcmp(subpage, "nat.html")) push_load(J_NAT_LOAD, 0);
        else if (!strcmp(subpage, "sim.html")) push_load(J_SIM_LOAD, 0);
        if (on_esim_page()) push_load(J_ES_LOAD, g_esl);
        if (on_dev_page()) push_load(J_DV_LOAD, 0);
        if (!strcmp(subpage, "log.html") || !strcmp(subpage, "masts.html")) push_load(J_LG_LOAD, 0);
        if (st_key(subpage)) st_ask(st_key(subpage));
        if (!strcmp(subpage, "exit.html") && S.dv.have == 1 && !dv_running() && (!S.dv.ex.at || difftime(time(NULL), (time_t)S.dv.ex.at) > 600)) dv_do("/dev/exit", "", "{}");
    } else if (on_wifi_page() && now - g_load_at >= 15000) {
        g_load_at = now;
        pthread_mutex_lock(&g_mu);
        int idle = !g_jn && !g_sh.busy[0];
        pthread_mutex_unlock(&g_mu);
        if (idle) push_load(J_WIFI_LOAD, 0);
    } else if (!strcmp(g_page, "auto.html") && now - g_load_at >= 10000) {
        g_load_at = now;
        push_load(J_REC_LOAD, 0);
    }
    else if (!strcmp(g_page, "sim.html") && now - g_load_at >= 10000) {
        g_load_at = now;
        pthread_mutex_lock(&g_mu);
        int idle = !g_jn && !g_sh.busy[0];
        pthread_mutex_unlock(&g_mu);
        if (idle) push_load(J_SIM_LOAD, 0);
    }
    {                                  /* the links, the plan ...: seldom, unless something runs or its page is open */
        static uint32_t at;
        if (!at || now - at >= (sp_running() ? 400u : dv_running() ? 900u : S.dv.have != 1 ? 4000u : on_dev_page() ? 4000u : !g_page[0] ? 10000u : 30000u)) {
            at = now ? now : 1;
            pthread_mutex_lock(&g_mu);
            int idle = !g_jn;
            pthread_mutex_unlock(&g_mu);
            if (idle) push_load(J_DV_LOAD, 0);
        }
    }
    if (!strcmp(g_page, "devices.html") || !strcmp(g_page, "device.html")) {    /* speeds: every two seconds */
        static uint32_t at;
        if (now - at >= 2000) {
            at = now;
            pthread_mutex_lock(&g_mu);
            int idle = !g_jn;
            pthread_mutex_unlock(&g_mu);
            if (idle) push_load(J_SP_LOAD, 0);
        }
    }
    if (st_key(g_page)) {              /* 网络数据: linkd counts every 15 s */
        static uint32_t at;
        if (now - at >= (!strcmp(g_page, "stnbr.html") ? 5000u : 10000u)) {
            at = now;
            pthread_mutex_lock(&g_mu);
            int idle = !g_jn;
            pthread_mutex_unlock(&g_mu);
            if (idle && now - g_page_at >= 2000) st_ask(st_key(g_page));
        }
    }
    {                                  /* the proxy */
        static const char *const P[] = { "proxy.html", "pxout.html", "nodes.html", "subs.html", "purity.html", "device.html", "settings.html", "egress.html", "limit.html" };
        static uint32_t at;
        static char was[PA_PAGE_MAX];
        int here = 0;
        for (size_t i = 0; i < LEN(P); i++) here |= !strcmp(g_page, P[i]);
        if (strcmp(was, g_page)) {
            set(was, sizeof was, g_page);
            if (here) at = 0;
            if (!strcmp(g_page, "subs.html")) px_do("/proxy/pair", "", "{}");
            if (!strcmp(g_page, "purity.html") && S.px.have == 1 && !S.px.job[0] && difftime(time(NULL), (time_t)S.px.checked) > 600) px_do("/proxy/check", "", "{}");
        }
        if (!at || now - at >= (S.px.job[0] || S.px.state == 1 ? 700u : here ? 2500u : 15000u)) {
            at = now ? now : 1;
            pthread_mutex_lock(&g_mu);
            int idle = !g_jn;
            pthread_mutex_unlock(&g_mu);
            if (idle) push_load(J_PX_LOAD, 0);
        }
    }
    {                                  /* the messages of the 4G cards */
        static uint32_t at;
        static char was[PA_PAGE_MAX];
        int here = !strcmp(g_page, "sms.html");
        if (strcmp(was, g_page)) {
            if (here && strcmp(was, "ask.html")) g_sshow = -1;
            set(was, sizeof was, g_page);
            if (here) at = 0;
            else g_clr_bad = 0;
            if (strcmp(g_page, "ask.html") && strcmp(g_page, "input.html")) g_answer = 0;
        }
        if (!at || now - at >= (S.smk.run ? 900u : here ? 4000u : S.sm[1].have ? 20000u : 5000u)) {
            pthread_mutex_lock(&g_mu);
            int idle = !g_jn;
            pthread_mutex_unlock(&g_mu);
            if (idle) { at = now ? now : 1; push_load(J_SMS_LOAD, here); }
        }
    }
    {                                  /* what the card is doing: every second while something runs, also on other pages */
        static uint32_t at;
        static int scanned;
        if ((on_esim_page() || es_running()) && now - at >= (es_running() ? 900u : S.es.have == 1 ? 4000u : 1500u)) {
            at = now;
            pthread_mutex_lock(&g_mu);
            int idle = !g_jn;
            pthread_mutex_unlock(&g_mu);
            if (idle) push_load(J_ES_LOAD, g_esl);
        }
        if (!on_esim_page()) scanned = 0;  /* a card nobody looked at yet is read once when the page opens */
        else if (!(scanned & 1 << g_esl) && S.es.have == 1 && S.es.line == g_esl && !strcmp(g_page, "esim.html") && !strcmp(S.es.card, "unknown") && !es_running() && (strcmp(S.es.state, "failed") || S.es.jline != g_esl)) {
            scanned |= 1 << g_esl;
            es_do("/esim/scan", "{}");
        }
    }
    if (!strcmp(subpage, "find.html") && time(NULL) != F.at) need = 1;   /* a point per second, also while the value stands still */
    if (g_armed[0] && (int32_t)(now - g_armed_until) >= 0) { g_armed[0] = 0; need = 1; }
    pthread_mutex_lock(&g_mu);
    if (seen != g_gen) {
        seen = g_gen;
        S = g_sh;
        need = 1;
    }
    pthread_mutex_unlock(&g_mu);
    if (S.msg_no != msg_seen) {
        msg_seen = S.msg_no;
        set(out->toast, sizeof out->toast, S.msg);
    }
    if (dv_running()) { g_dv_seen = S.dv.id; g_dv_after = -1; }
    else if (g_dv_after >= 0 && S.dv.have == 1 && S.dv.id > g_dv_after) { g_dv_seen = S.dv.id; g_dv_after = -1; }
    if (!dv_running() && S.dv.have == 1 && S.dv.id == g_dv_seen) {
        g_dv_seen = -1;
        if (!strcmp(S.dv.kind, "apn") && !strcmp(g_page, "apn.html") && S.apn_slot != 1) push_load(J_APN_LOAD, S.apn_slot);
        if (!strcmp(S.dv.state, "done")) {
            if (!strcmp(S.dv.kind, "line")) snprintf(out->toast, sizeof out->toast, "%s 蜂窝数据%s", pa_card_name(S.dv.line), S.dv.jon ? "已打开" : "已关闭");
            else if (!strcmp(S.dv.kind, "card")) snprintf(out->toast, sizeof out->toast, "%s 已%s", pa_card_name(S.dv.line), S.dv.jon ? "打开" : "关闭");
            else if (!strcmp(S.dv.kind, "agg")) set(out->toast, sizeof out->toast, S.dv.jon ? "聚合已打开" : "聚合已关闭");
            else if (!strcmp(S.dv.kind, "pick")) set(out->toast, sizeof out->toast, S.dv.sel[dv_card()].manual == 1 ? "已注册到所选网络" : "已恢复自动选网");
            else if (!strcmp(S.dv.kind, "apn")) snprintf(out->toast, sizeof out->toast, "%s 的 APN 已切换", pa_card_name(S.dv.line));
            else if (!strcmp(S.dv.kind, "redial")) set(out->toast, sizeof out->toast, "卡 1 已重新连接");
            else if (!strcmp(S.dv.kind, "routes")) set(out->toast, sizeof out->toast, "线路已修复");
            else if (!strcmp(S.dv.kind, "tune")) snprintf(out->toast, sizeof out->toast, "已锁定最佳频段 %s%d", strcmp(S.dv.tkind, "lte") ? "n" : "B", S.dv.tlock);
            else if (!strcmp(S.dv.kind, "sms")) set(out->toast, sizeof out->toast, S.dv.jon ? "可接收短信" : "已恢复原网络");
        } else if (!strcmp(S.dv.state, "failed") && !on_dev_page()) set(out->toast, sizeof out->toast, S.dv.err);
    }
    if (g_clr_after >= 0 && S.smk.no > g_clr_after) { g_clr_seen = S.smk.no; g_clr_after = -1; }
    if (g_clr_seen >= 0 && !S.smk.run) {
        if (S.smk.no == g_clr_seen) {
            set(out->toast, sizeof out->toast, S.smk.ok || strlen(S.smk.text) < sizeof out->toast ? S.smk.text : "部分短信未删除，原因见“信息”");
            g_clr_bad = !S.smk.ok && !strcmp(g_page, "sms.html");
            need = 1;
        }
        g_clr_seen = -1;
    }
    if (es_running()) { g_es_seen = S.es.id; g_es_after = -1; }
    else if (g_es_after >= 0 && S.es.have == 1 && S.es.id > g_es_after) { g_es_seen = S.es.id; g_es_after = -1; }
    if (!es_running() && S.es.have == 1 && S.es.id == g_es_seen) {
        static const struct { const char *k, *t; } DONE[] = {
            { "scan", "" }, { "enable", "%s 已切换到 %s" }, { "delete", "已删除 %s" }, { "rename", "名称已保存" }, { "download", "已安装 %s，尚未启用" }, { "notify", "通知已发送" }, { "forget", "通知已移除" } };
        g_es_seen = -1;
        if (!strcmp(S.es.state, "done")) {
            char nm[40];
            const esim_t *p = S.es.line == S.es.jline ? es_find(S.es.jiccid) : NULL;
            set(nm, sizeof nm, p ? es_name(p) : S.es.jname);
            for (size_t i = strlen(nm); i == sizeof nm - 1 && i && ((unsigned char)nm[i] & 0xC0) == 0x80; i--) nm[i] = 0;
            for (size_t i = 0; i < LEN(DONE); i++)
                if (!strcmp(DONE[i].k, S.es.kind)) { if (!strcmp(S.es.kind, "enable")) snprintf(out->toast, sizeof out->toast, DONE[i].t, SIM_NAME[S.es.jline], nm); else snprintf(out->toast, sizeof out->toast, DONE[i].t, nm); }
        } else if (!strcmp(S.es.state, "failed") && !on_esim_page()) snprintf(out->toast, sizeof out->toast, "%s 的 eSIM 操作失败，原因见 eSIM 页", SIM_NAME[S.es.jline]);
    }
    return need;
}

/* ------------------------------------------------------------------ QR and chart */

static qr_code_t g_qr;
static char g_qr_text[320];

static void qr_for(const ap_t *a)
{
    char t[320] = "WIFI:T:";
    size_t o;
    add(t, sizeof t, "%s;S:", !a->key[0] ? "nopass" : "WPA");
    for (int f = 0; f < 2; f++) {
        const char *s = f ? a->key : a->ssid;
        if (f) { if (!s[0]) break; add(t, sizeof t, ";P:"); }
        for (o = strlen(t); *s && o + 3 < sizeof t; s++) {
            if (strchr("\\;,:\"", *s)) t[o++] = '\\';
            t[o++] = *s;
            t[o] = 0;
        }
    }
    add(t, sizeof t, "%s;;", a->hidden ? ";H:true" : "");
    if (!a->have) t[0] = 0;
    if (strcmp(t, g_qr_text)) { set(g_qr_text, sizeof g_qr_text, t); (void)qr_encode(&g_qr, t); }
}

void pa_draw(void)
{
    int x, y, w, h;
    if (html_view_rect("#pa-qr", &x, &y, &w, &h) && g_qr.size) {
        int s = w / (g_qr.size + 8);   /* four light modules around it, as the standard asks */
        int ox = x + (w - s * g_qr.size) / 2, oy = y + (h - s * g_qr.size) / 2;
        html_view_fill_round_rect(x, y, w, h, 20, 255, 255, 255, 255);
        for (int r = 0; r < g_qr.size; r++)
            for (int c = 0; c < g_qr.size; ) {
                int e = c;
                while (e < g_qr.size && g_qr.m[r][e]) e++;
                if (e > c) html_view_fill_rect(ox + c * s, oy + r * s, (e - c) * s, s, 0x10, 0x14, 0x2A, 255);
                c = e + 1;
            }
    }
    if (F.n > 1 && html_view_rect("#pa-hist", &x, &y, &w, &h)) {
        int lo = F.worst - 4, hi = F.best + 4;
        html_view_polyline(x, y, w, h, F.h, F.n, lo, hi, RGB3(ui_color(UI_INFO)), 2, 46);
    }
    if (F.qn > 1 && html_view_rect("#pa-sinr", &x, &y, &w, &h)) {
        int lo = -5, hi = 25;
        for (int i = 0; i < F.qn; i++) { if (F.qh[i] < lo) lo = F.qh[i]; if (F.qh[i] > hi) hi = F.qh[i]; }
        html_view_polyline(x, y, w, h, F.qh, F.qn, lo, hi, RGB3(ui_color(UI_INFO)), 2, 46);
    }
    if (D.limit > 0 && html_view_rect("#pa-ring", &x, &y, &w, &h)) {   /* this month of the plan */
        double p = (double)D.month / (double)D.limit;
        float cx = (float)x + (float)w / 2.f, cy = (float)y + (float)h / 2.f, rad = (float)w / 2.f - 5.f;
        unsigned c = p >= 0.9 ? ui_color(UI_BAD) : ui_color(UI_ACC);
        html_view_arc(cx, cy, rad, 8.f, 0.f, 360.f, RGB3(ui_color(UI_CARD2)), 255);
        if (p > 0) html_view_arc(cx, cy, rad, 8.f, 0.f, (float)(p > 1 ? 360 : p < 0.02 ? 7 : p * 360), RGB3(c), 255);
    }
}

/* ------------------------------------------------------------------ tokens */

/* the keys of one keyboard row; c: one key per byte */
static void keys(char *o, size_t cap, const char *c)
{
    for (; *c; c++) {
        char s[2] = { *c, 0 }, e[8];
        add(o, cap, "<a href='act:x:k:%02x'><span>%s</span></a>", (unsigned char)*c, esc(e, sizeof e, s));
    }
}

static void keyboard(char *o, size_t cap)
{
    static const char *const R[4][3] = {
        { "qwertyuiop", "asdfghjkl", "zxcvbnm" },
        { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" },
        { "@#$%&*-_+=", "!?.,:;/\\|", "()[]{}<" },
        { "@#$%&*-_+=", "!?.,:;/\\|", ">\"'~^`" },
    };
    o[0] = 0;
    if (I.num) {
        static const char *const N[3] = { "123", "456", "789" };
        for (int r = 0; r < 3; r++) { add(o, cap, "<div class='kb kn3'>"); keys(o, cap, N[r]); add(o, cap, "</div>"); }
        add(o, cap, "<div class='kb kn3'>");
        keys(o, cap, I.num == 2 ? "." : "+");
        keys(o, cap, "0");
        add(o, cap, "<a href='act:x:del' class='fn'><span>删除</span></a></div>");
        add(o, cap, "<div class='kb'><a href='act:x:ok' class='okw'><span>完成</span></a></div>");
        return;
    }
    const char *const *k = R[I.layer];
    if (I.py[0]) {                     /* one row of candidates above the keys */
        int i = I.start[I.page], x = 0;
        add(o, cap, "<div class='cb'><a href='act:x:cp' class='ca'>%s</a>", I.page ? "&lt;" : "");
        for (; i < I.cn; i++) {
            int w = html_view_text_width_bold_px(I.c[i].text, 18) + 18;
            if (w < 42) w = 42;
            if (x + w > 248) break;
            add(o, cap, "<a href='act:x:c:%d' class='cc' style='width:%dpx'>%s</a>", i, w, I.c[i].text);
            x += w;
        }
        if (I.page + 1 < (int)LEN(I.start)) I.start[I.page + 1] = i;
        if (!I.cn) add(o, cap, "<span class='cz'>无此拼音</span>");
        else add(o, cap, "<span class='cz' style='width:%dpx'></span><a href='act:x:cn' class='ca'>%s</a>", 248 - x, i < I.cn ? "&gt;" : "");
        add(o, cap, "</div>");
    }
    add(o, cap, "<div class='kb'>"); keys(o, cap, "1234567890"); add(o, cap, "</div><div class='kb'>");
    keys(o, cap, k[0]); add(o, cap, "</div><div class='kb'>");
    keys(o, cap, k[1]); add(o, cap, "</div><div class='kb'>");
    if (I.layer < 2) add(o, cap, "<a href='act:x:layer:%d' class='fn%s'><span>大写</span></a>", !I.layer, I.layer ? " on" : "");
    else add(o, cap, "<a href='act:x:layer:%d' class='fn'><span>更多</span></a>", I.layer == 2 ? 3 : 2);
    keys(o, cap, k[2]);
    add(o, cap, "<a href='act:x:del' class='fn'><span>删除</span></a></div><div class='kb'>");
    add(o, cap, "<a href='act:x:layer:%d' class='sym'><span>%s</span></a>", I.layer < 2 ? 2 : 0, I.layer < 2 ? "符号" : "字母");
    if (I.zhok) add(o, cap, "<a href='act:x:zh' class='zh%s'><span>%s</span></a>", I.zh ? " on" : "", I.zh ? "中" : "英");
    add(o, cap, "<a href='act:x:k:20' class='sp%s'><span>%s</span></a><a href='act:x:ok' class='ok'><span>%s</span></a></div>",
        I.zhok ? " sz" : "", !I.py[0] ? "空格" : I.cn ? "选首个" : "直接使用字母", !I.py[0] ? "完成" : I.cn ? "选词" : "使用字母");
}

static const char *band_text(const char *b, int guest)
{
    static char t[40];
    snprintf(t, sizeof t, "%s%s", !strcmp(b, "2g") ? "2.4 GHz" : !strcmp(b, "5g") ? "5 GHz" : !strcmp(b, "6g") ? "6 GHz" : "网线或 USB", guest ? " · 访客" : "");
    return t;
}

/* What a device probably is, from the name it gives itself. */
static const char *device_icon(const char *name, const char *band)
{
    static const struct { const char *k, *ic; } T[] = {
        { "ipad", IC_TABLET }, { "tablet", IC_TABLET }, { "matepad", IC_TABLET }, { "kindle", IC_TABLET }, { "平板", IC_TABLET },
        { "tv", IC_TV }, { "电视", IC_TV }, { "投影", IC_TV }, { "chromecast", IC_TV },
        { "macbook", IC_LAPTOP }, { "imac", IC_LAPTOP }, { "mac-", IC_LAPTOP }, { "laptop", IC_LAPTOP }, { "desktop", IC_LAPTOP }, { "thinkpad", IC_LAPTOP },
        { "matebook", IC_LAPTOP }, { "-pc", IC_LAPTOP }, { "windows", IC_LAPTOP }, { "surface", IC_LAPTOP }, { "电脑", IC_LAPTOP }, { "笔记本", IC_LAPTOP },
        { "phone", IC_PHONE }, { "android", IC_PHONE }, { "redmi", IC_PHONE }, { "xiaomi", IC_PHONE }, { "huawei", IC_PHONE }, { "honor", IC_PHONE }, { "oppo", IC_PHONE },
        { "vivo", IC_PHONE }, { "oneplus", IC_PHONE }, { "pixel", IC_PHONE }, { "galaxy", IC_PHONE }, { "手机", IC_PHONE } };
    char l[48];
    size_t i = 0;
    for (; name[i] && i + 1 < sizeof l; i++) l[i] = (char)tolower((unsigned char)name[i]);
    l[i] = 0;
    for (i = 0; i < LEN(T); i++) if (strstr(l, T[i].k)) return T[i].ic;
    return strcmp(band, "2g") && strcmp(band, "5g") && strcmp(band, "6g") ? IC_LAN : IC_WIFI;
}

static const char *icon_hue(const char *ic)
{
    return !strcmp(ic, IC_LAPTOP) ? " pc" : !strcmp(ic, IC_TV) ? " tv" : !strcmp(ic, IC_LAN) ? " lan" : !strcmp(ic, IC_WIFI) ? " wf" : "";
}

static const char *const LEVEL[4] = { "差", "中", "良", "优" };
static int level_of(int v) { return v >= -80 ? 3 : v >= -90 ? 2 : v >= -105 ? 1 : 0; }
const char *pa_rsrp_class(int v)
{
    static const char *const c[4] = { "lv0", "lv1", "lv2", "lv3" };
    return c[level_of(v)];
}

static void seg(char *o, size_t cap, int n, const char *const *label, const char *act, const int *val, int cur)
{
    add(o, cap, "<div class='seg seg%d'>", n);
    for (int i = 0; i < n; i++)
        add(o, cap, "<a href='act:x:%s:%d' class='segc%s'>%s</a>", act, val[i], val[i] == cur ? " seg-on" : "", label[i]);
    add(o, cap, "</div>");
}

/* ---- alerts: what the home page says when something needs attention ---- */
typedef struct { char text[72]; const char *go; } alert_t;
#define ALERT_MAX 8
#define CHEV "<span class='go'>" IC_CHEV "</span>"

static int dbm(const devui_modem_t *m);
static int has_card(const devui_modem_t *m);

/* There is a signal, but no operator has let the card in: the modem says LIMITED_SERVICE, or the like with the kind of
 * network behind it. */
int pa_unregistered(const char *type) { return strcasestr(type, "limit") != NULL; }
static int no_service(const char *type) { return !strcasecmp(type, "NO_SERVICE"); }
/* Not connected: 无服务 only where the modem says so, or says nothing and hears nothing. */
static const char *offline_word(const char *type, int v) { return no_service(type) || (v >= 0 && !type[0]) ? "无服务" : "未连接"; }

static int alerts(const devui_data_t *d, alert_t *a)
{
    static const char *const USAGE[3] = { "x:use:0", "x:use:1", "x:use:2" };
    int n = 0, ready = 1, v = d->modem_n ? dbm(&d->modem[0]) : d->nr_rsrp ? d->nr_rsrp : d->lte_rsrp;
#define ALERT(page, ...) do { if (n < ALERT_MAX) { a[n].go = page; snprintf(a[n++].text, sizeof a[0].text, __VA_ARGS__); } } while (0)
    if (!d->valid) { ALERT("sub:about.html", "未连接后端 zwrt-datad"); return n; }
    if (d->hot) ALERT("sub:cool.html", d->hot_net ? "设备过热，已停止联网" : "设备过热，已限速");
    if (strstr(d->modem_state, "waitpin") || strstr(d->modem_state, "waitpuk")) { ready = 0; ALERT("sub:mobile.html", "SIM 卡已锁定，请在网页后台解锁"); }
    else if (strstr(d->modem_state, "undetected") || strstr(d->sim_state, "absent") || strstr(d->sim_state, "no_sim")) { ready = 0; ALERT("sub:sim.html", "卡 1 未安装 SIM 卡"); }
    if (ready && !strcasecmp(d->net_type, "NO_SERVICE")) ALERT("sub:find.html", "卡 1 无服务");
    else if (ready && pa_unregistered(d->net_type) && (S.dv.have != 1 || USE(S.dv, 0))) ALERT("sub:nets.html", "卡 1 有信号，但未能注册到网络");
    else if (ready && !(strstr(d->wan_status, "connected") && !strstr(d->wan_status, "dis")) && !strcmp(d->roaming, "Roaming") && d->roaming_allowed == 0 && (S.dv.have != 1 || USE(S.dv, 0))) ALERT("sub:mobile.html", "卡 1 未联网，数据漫游已关闭");
    else if (ready && !D.data_on) ALERT("sub:mobile.html", S.dv.have == 1 && S.dv.data_off ? "蜂窝数据已关闭" : S.dv.have == 1 && !USE(S.dv, 0) ? "卡 2 和卡 3 未联网" : "卡 1 未联网");
    else if (ready && v < 0 && v <= -110) ALERT("sub:find.html", "卡 1 信号弱，建议调整设备位置");
    for (int i = 0; i < 3; i++) {
        double plan = i ? S.dv.acc[i].plan : (double)D.limit, used = i ? S.dv.acc[i].used : (double)D.month;
        int warn = i ? S.dv.acc[i].ratio : D.limit_ratio;
        char g[24];
        if (!(i ? S.dv.acc[i].on : D.limit_on) || plan <= 0) continue;
        if (warn < 1 || warn > 100) warn = 80;
        if (used >= plan) ALERT(USAGE[i], "%s 本期流量已用尽", SIM_NAME[i]);
        else if (used * 100 >= plan * warn) { fmt_gb(g, sizeof g, plan - used); ALERT(USAGE[i], "%s 本期流量剩余 %s", SIM_NAME[i], g); }
    }
    for (int i = 0; i < d->modem_n && i < 3; i++)          /* online, only the reading is missing */
        if (d->modem[i].reach == 1 && !dbm(&d->modem[i]) && has_card(&d->modem[i]) && (S.dv.have != 1 || USE(S.dv, i))) ALERT("sub:sim.html", "%s 信号读取失败，不影响上网", SIM_NAME[i]);
    if (S.px.on && S.px.state == 3) ALERT("sub:proxy.html", S.px.shut ? "代理中断，已断网保护" : "代理中断，当前直连");
    else if (S.px.cut) ALERT("sub:stsplit.html", "分流未运行，已断网");
    else if (S.px.state == 2 && S.px.dead) ALERT("sub:nodes.html", "节点无法连接，建议更换节点");
    if (d->bat_percent > 0 && d->bat_percent <= 15 && !d->charger_connect) ALERT("sub:power.html", "电量剩余 %d%%，请充电", d->bat_percent);
#undef ALERT
    return n;
}

static int dbm(const devui_modem_t *m) { return m->nr_rsrp ? m->nr_rsrp : m->lte_rsrp; }

/* s cut to max px at the given size, with an ellipsis when something had to go */
static void fit_bold(char *o, size_t cap, const char *s, int size, int max)
{
    size_t n;

    set(o, cap, s);
    if (html_view_text_width_bold_px(o, size) <= max) return;
    for (n = strlen(o); n; ) {
        do n--; while (n && ((unsigned char)o[n] & 0xC0) == 0x80);
        while (n && o[n - 1] == ' ') n--;
        if (n + 4 > cap) continue;
        memcpy(o + n, "…", 4);
        if (html_view_text_width_bold_px(o, size) <= max) return;
    }
    o[0] = 0;
}

/* A carrier in a page: its mark, or where there is none its name, cut to max px at the given size. */
static const char *op_html(char *o, size_t cap, const char *logo, const char *name, int size, int max)
{
    char cut[64];
    if (logo) oper_logo_html(o, cap, logo, max - 6);
    else { fit_bold(cut, sizeof cut, name, size, max); esc(o, cap, cut); }
    return o;
}
static int has_card(const devui_modem_t *m) { return m->sim_state[0] && !strstr(m->sim_state, "absent") && !strstr(m->sim_state, "no_sim") && !strstr(m->sim_state, "undetected"); }
const char *pa_card_oper(const devui_data_t *d, int i, const char **logo)
{
    static const char NONE[] = "未知运营商";
    const devui_modem_t *m = i < d->modem_n ? &d->modem[i] : NULL;
    const char *net = !i && d->operator_name[0] ? d->operator_name : m ? m->oper : "", *mark, *name;
    int mcc = !i && d->mcc > 0 ? d->mcc : 0;                       /* the 5G card's code comes with the device's state */

    if (!mcc && m) (void)sscanf(m->plmn, "%3d", &mcc);
    if (m && m->home[0] && has_card(m)) {
        if (oper_home(m->home, logo, &name)) {
            char five[6];
            snprintf(five, sizeof five, "%.5s", m->home);
            return operator_shown(five, *logo ? *logo : name);
        }
        if (strncmp(m->home, "460", 3) && mcc != atoi(m->home) / 1000) { *logo = NULL; return NONE; }
    }
    mark = !net[0] ? NULL : !i && d->mcc > 0 ? oper_logo(d->mcc, d->mnc, net) : oper_logo_plmn(m ? m->plmn : "", net);
    *logo = mark;
    return net;
}

/* One card on the home page. A tap opens its traffic; without a card in the slot, the SIM page. */
static void home_card(char *o, size_t cap, const devui_data_t *d, int i, int v)
{
    static const int lit[4] = { 1, 3, 4, 5 };
    const devui_modem_t *m = i < d->modem_n ? &d->modem[i] : NULL;      /* none: a device with one modem only */
    const char *ss = m ? m->sim_state : d->sim_state, *wan = m && i ? m->wwan : d->wan_status, *st = NULL, *cls = "", *lg, *own;
    char op[320], bd[16] = "", val[40], used[24], plan[24], rest[24];
    int up = strstr(wan, "connected") && !strstr(wan, "dis");
    int none = strstr(ss, "absent") || strstr(ss, "no_sim") || (i ? !ss[0] : !!strstr(d->modem_state, "undetected"));
    int have = i ? S.dv.have == 1 && S.dv.acc[i].known : 1;             /* card 1 is counted by the vendor too */
    double u = i ? S.dv.acc[i].used : (double)D.month, p = i ? S.dv.acc[i].plan : (double)D.limit;

    int bar = !none && have && p > 0;   /* no plan, nothing to measure: no empty bar */

    if (none) st = "未安装 SIM 卡";
    else if (S.dv.have == 1 && !S.dv.card[i]) st = "号码已停用";
    else if (S.dv.have == 1 && !S.dv.on[i]) st = "蜂窝数据已关闭";
    else if (!i && no_service(d->net_type)) st = "无服务", cls = " lv1";
    else if (!i && pa_unregistered(d->net_type)) st = "未注册", cls = " lv1";
    else if (!up) st = offline_word(i ? m->type : d->net_type, v), cls = " lv1";
    else if (v >= 0) st = "在线";       /* connected, only the strength of the signal is not known */
    if (st) set(val, sizeof val, st); else snprintf(val, sizeof val, "−%d", -v);

    if (!none && (v < 0 || up)) {
        const char *b = m ? m->band : d->band;
        if (!i && d->nr_band[0] && ((m ? m->nr_rsrp : d->nr_rsrp) || v >= 0)) snprintf(bd, sizeof bd, "%s", d->nr_band);
        else if (!strncmp(b, "LTE BAND ", 9)) snprintf(bd, sizeof bd, "B%.6s", b + 9);
        else snprintf(bd, sizeof bd, "%.12s", b);
    }
    op[0] = 0;                          /* a name can be left over from the last card */
    if (!none && m && (own = pa_card_oper(d, i, &lg))[0])       /* the reading keeps its place, a long name gives way */
        op_html(op, sizeof op, lg, own, 14, 268 - 15 - 14 - html_view_text_width_bold_px(SIM_NAME[i], 15) - html_view_text_width_bold_px(bd, 12) - (st ? html_view_text_width_bold_px(val, 13) + 10 : 102));
    add(o, cap, "<a href='act:%s' class='hc%s'><span class='hra'><span class='hv%s%s'>", none ? "sub:sim.html" : i == 2 ? "x:use:2" : i ? "x:use:1" : "x:use:0", bar ? "" : " np", st ? " hvs" : "", st ? cls : "");
    if (st) add(o, cap, "%s</span>", val);
    else {
        int l = level_of(v);
        add(o, cap, "<b class='lv%d'>%s</b> dBm</span><span class='hs%d'>", l, val, l);
        for (int k = 0; k < 5; k++) add(o, cap, "<i class='%s' style='left:%dpx;height:%dpx'></i>", k < lit[l] ? "" : "un", k * 6, 5 + k * 3);
        add(o, cap, "</span>");
    }
    add(o, cap, "<span class='cq k%d'></span><b>%s</b><span class='ho'>%s</span><span class='hb2'>%s</span></span>", i + 1, SIM_NAME[i], op, bd);
    if (none) { add(o, cap, "<span class='hrb'>插卡后单独统计流量</span></a>"); return; }
    if (!have) { add(o, cap, "<span class='hrb'>%s</span></a>", S.dv.have == 1 ? "暂未读取到流量" : "正在载入"); return; }
    fmt_gb(used, sizeof used, u); fmt_gb(plan, sizeof plan, p); fmt_gb(rest, sizeof rest, u >= p ? u - p : p - u);
    if (p > 0) {
        int px = (int)(u >= p ? 268 : u * 268 / p);
        add(o, cap, "<span class='hrb'><span class='hrr%s'>%s %s</span>本期 <b>%s</b> / %s</span><span class='tbar'><i class='k%d' style='width:%dpx'></i></span></a>", u >= p ? " over" : "", u >= p ? "已超出" : "剩余", rest, used, plan, i + 1, px < 4 ? 4 : px);
    } else add(o, cap, "<span class='hrb'><span class='hrr'>未设置套餐</span>本期 <b>%s</b></span></a>", used);
}

/* ---- the island: what happened, and what is running ---- */
typedef struct { int seen, v; uint32_t at; } hold_t;               /* a state that counts once it held for a while */
static int held(hold_t *h, int v, uint32_t now, uint32_t ms)        /* 1 when it settled on something new */
{
    static const hold_t none;
    if (!h->seen) { *h = none; h->seen = 1; h->v = v; h->at = 0; return 0; }
    if (v == h->v) { h->at = 0; return 0; }
    if (!h->at) { h->at = now ? now : 1; return 0; }
    if (now - h->at < ms) return 0;
    h->v = v;
    h->at = 0;
    return 1;
}

static void note(uint32_t now, int tone, const char *icon, const char *logo, const char *go, const char *tail, const char *sub, const char *fmt, ...)
{
    island_note_t n;
    va_list ap;
    memset(&n, 0, sizeof n);
    n.tone = tone;
    set(n.icon, sizeof n.icon, icon);
    set(n.logo, sizeof n.logo, logo ? logo : "");
    set(n.go, sizeof n.go, go);
    set(n.tail, sizeof n.tail, tail);
    set(n.sub, sizeof n.sub, sub);
    va_start(ap, fmt);
    vsnprintf(n.text, sizeof n.text, fmt, ap);
    va_end(ap);
    island_push(&n, now);
}

/* Something the user just did takes the cards off the network for a moment. */
static uint32_t g_quiet;
void pa_quiet(uint32_t now) { g_quiet = now ? now : 1; }

/* Compare the state with the last one and say what changed. Called about twice
 * a second while the screen is on; after a gap (the screen was dark, the data
 * service away) what is found is the new normal, not news. */
void pa_events(const devui_data_t *d, uint32_t now)
{
    static uint32_t last;
    static hold_t chg, hot, link[3], card[3], px, cut_;
    static int bat_was, use_was[3];
    static struct { char mac[18]; uint32_t at; } seen[64];
    static int nseen, dev_ok;
    static uint32_t dev_at;
    int fresh = !last || now - last > 8000;
    char t[24], s[96];

    if (!d->valid) return;
    last = now ? now : 1;
    if (fresh) {
        memset(&chg, 0, sizeof chg); memset(&hot, 0, sizeof hot); memset(&px, 0, sizeof px); memset(&cut_, 0, sizeof cut_);
        memset(link, 0, sizeof link); memset(card, 0, sizeof card);
        bat_was = d->bat_percent;
        dev_ok = 0;
    }

    /* power */
    int plug = d->charger_connect || d->charging == 1;
    snprintf(t, sizeof t, "%d%%", d->bat_percent);
    if (held(&chg, plug, now, 900) && d->bat_percent > 0) {
        if (plug) note(now, ISLE_GOOD, IC_BOLT, NULL, "power.html", t, "", d->bat_percent >= 100 ? "已连接电源" : "正在充电");
        else note(now, ISLE_INFO, IC_BATTERY, NULL, "power.html", t, "", "已断开充电器");
    }
    if (d->bat_percent > 0) {
        for (int k = 20; k >= 10 && !plug; k -= 10)
            if (bat_was > k && d->bat_percent <= k) note(now, k == 20 ? ISLE_WARN : ISLE_BAD, IC_BATTERY, NULL, "power.html", t, "请连接充电器", k == 20 ? "电量低" : "电量即将耗尽");
        if (plug && bat_was > 0 && bat_was < 100 && d->bat_percent >= 100) note(now, ISLE_GOOD, IC_BOLT, NULL, "power.html", "100%", "", "电池已充满");
        bat_was = d->bat_percent;
    }
    if (held(&hot, d->hot != 0, now, 1500)) {
        if (d->hot) note(now, ISLE_BAD, IC_ALERT, NULL, "cool.html", "", d->hot_net ? "已停止联网，降温后恢复" : "已限速，降温后恢复", "设备过热");
        else note(now, ISLE_GOOD, IC_SNOW, NULL, "cool.html", "", "", "温度已恢复正常");
    }

    /* the cards. Not while we are the ones switching them, and for a while after */
    if (dv_running() && strcmp(S.dv.kind, "speed") && strcmp(S.dv.kind, "exit")) pa_quiet(now);
    if (es_running()) pa_quiet(now);
    int calm = !g_quiet || now - g_quiet > 15000;
    for (int i = 0; i < d->modem_n && i < 3; i++) {
        const devui_modem_t *m = &d->modem[i];
        int has = m->sim_state[0] && !strstr(m->sim_state, "absent") && !strstr(m->sim_state, "no_sim") && !strstr(m->sim_state, "undetected");
        int up = has && strstr(m->wwan, "connected") && !strstr(m->wwan, "dis"), use = S.dv.have != 1 || USE(S.dv, i), r = dbm(m);
        if (!calm || use != use_was[i]) {          /* as we left it is how it should be */
            memset(&link[i], 0, sizeof link[i]);
            memset(&card[i], 0, sizeof card[i]);
            use_was[i] = use;
        }
        int c = held(&card[i], has, now, 3000), l = held(&link[i], up, now, 4000);
        const char *lg;
        (void)pa_card_oper(d, i, &lg);
        if (c && !has) { note(now, ISLE_WARN, IC_SIM, NULL, "sim.html", "", "", "%s 已移除", SIM_NAME[i]); continue; }
        if (c) note(now, ISLE_GOOD, IC_SIM, lg, "sim.html", "", up ? "" : "正在连接网络", "%s 已识别", SIM_NAME[i]);
        if (!l || !has || !use) continue;
        if (up) {
            if (r < 0) snprintf(s, sizeof s, "%s · −%d dBm", LEVEL[level_of(r)], -r); else s[0] = 0;
            note(now, ISLE_GOOD, IC_BARS, lg, "sim.html", "", s, "%s 已连接", SIM_NAME[i]);
        } else note(now, ISLE_BAD, IC_BARS, lg, "sim.html", "", r < 0 ? "有信号，未联网" : !strcmp(offline_word(m->type, r), "无服务") ? "无服务" : "", "%s 已断开", SIM_NAME[i]);
    }
    /* the proxy: 2 works, 3 down. In between it is starting */
    if (S.px.have == 1 && (S.px.state == 0 || S.px.state == 2 || S.px.state == 3) && !S.px.job[0] && held(&px, S.px.state, now, 700)) {
        if (px.v == 2 && !S.px.on) note(now, ISLE_GOOD, IC_SPLIT, NULL, "stsplit.html", "", "", "分流已打开");
        else if (px.v == 2) { char nm[200]; note(now, ISLE_GOOD, IC_SHIELD, NULL, "proxy.html", "", no_emoji(nm, sizeof nm, S.px.now), "代理已连接"); }
        else if (px.v == 3 && S.px.on) note(now, ISLE_BAD, IC_SHIELD, NULL, "proxy.html", "", S.px.shut ? "已断网保护" : "当前直连", "代理中断");
    }
    if (S.px.have == 1 && !S.px.job[0] && held(&cut_, S.px.cut, now, 700)) note(now, cut_.v ? ISLE_BAD : ISLE_GOOD, IC_SPLIT, NULL, "stsplit.html", "", cut_.v ? "已断网" : "", "%s", cut_.v ? "分流未运行" : "分流已恢复");

    /* data plans: when the warning line is crossed, and when it is used up */
    {
        static int lv[3], ok[3];
        for (int i = 0; i < 3; i++) {
            double plan = i ? S.dv.acc[i].plan : (double)D.limit, used = i ? S.dv.acc[i].used : (double)D.month;
            int warn = i ? S.dv.acc[i].ratio : D.limit_ratio, on = (i ? S.dv.acc[i].on : D.limit_on) && plan > 0;
            if (warn < 1 || warn > 100) warn = 80;
            int k = !on ? 0 : used >= plan ? 2 : used * 100 >= plan * warn;
            if (ok[i] && !fresh && k > lv[i]) {
                if (k == 1) { fmt_gb(t, sizeof t, plan - used); snprintf(s, sizeof s, "剩余 %s", t); }
                note(now, k == 2 ? ISLE_BAD : ISLE_WARN, IC_PIE, NULL, "usage.html", "", k == 2 ? "继续使用可能会产生额外费用" : s, k == 2 ? "%s 本期流量已用尽" : "%s 本期流量即将用尽", SIM_NAME[i]);
            }
            lv[i] = k;
            ok[i] = S.dv.have == 1 || !i;
        }
    }

    /* who came: not those here when we began to look, nor somebody back within half an hour */
    if (!dev_ok) dev_at = now;
    int young = now - dev_at < 6000, came = 0;
    dev_ok = 1;
    const char *nm = "", *bd = "";
    for (int i = 0; i < d->client_n; i++) {
        int k = 0;
        if (!mac_ok(d->client[i].mac)) continue;
        while (k < nseen && strcasecmp(seen[k].mac, d->client[i].mac)) k++;
        if (k == nseen) {
            if (nseen == (int)LEN(seen)) {                       /* full: the one away longest goes */
                k = 0;
                for (int j = 1; j < nseen; j++) if (now - seen[j].at > now - seen[k].at) k = j;
            } else nseen++;
            set(seen[k].mac, sizeof seen[k].mac, d->client[i].mac);
            if (!young) { came++; nm = d->client[i].name[0] ? d->client[i].name : "新设备"; bd = d->client[i].band; }
        } else if (!young && now - seen[k].at > 1800000) { came++; nm = d->client[i].name[0] ? d->client[i].name : "新设备"; bd = d->client[i].band; }
        seen[k].at = now;
    }
    if (came) {
        snprintf(s, sizeof s, "已连接无线局域网，当前 %d 台", d->client_n);
        if (came > 1) note(now, ISLE_INFO, IC_WIFI, NULL, "devices.html", "", s, "%d 台设备", came);
        else {
            const char *ic = device_icon(nm, bd);
            if (!strcmp(ic, IC_LAN)) snprintf(s, sizeof s, "网线已连接，共 %d 台", d->client_n);
            note(now, ISLE_INFO, ic, NULL, "devices.html", "", s, "%s", nm);
        }
    }
}

/* The small pill: a job that runs while its own page is not open. */
void pa_live(void)
{
    static const struct { const char *kind, *label, *page; } JOB[] = {
        { "scan", "搜索网络", "nets.html" }, { "pick", "注册网络", "nets.html" }, { "apn", "切换 APN", "apn.html" }, { "redial", "重新拨号卡 1", "maint.html" }, { "agg", "切换聚合", "link.html" },
        { "line", "切换数据", "sim.html" }, { "card", "切换卡", "sim.html" }, { "tune", "测试频段", "tune.html" }, { "speed", "测速", "speed.html" },
        { "routes", "修复线路", "maint.html" }, { "sms", "等待短信", "sms.html" } };

    if (dv_running())
        for (size_t i = 0; i < LEN(JOB); i++)
            if (!strcmp(S.dv.kind, JOB[i].kind)) {
                if (!strcmp(g_page, JOB[i].page)) break;
                island_live(JOB[i].label, S.dv.pct, JOB[i].page);
                return;
            }
    if (es_running() && !on_esim_page()) { island_live("eSIM", S.es.pct, !strcmp(S.es.kind, "notify") || !strcmp(S.es.kind, "forget") ? "esimnote.html" : "esim.html"); return; }
    if (S.px.have == 1 && S.px.state == 1 && S.px.on && strcmp(g_page, "proxy.html")) { island_live("代理连接中", -1, "proxy.html"); return; }
    if (S.px.have == 1 && S.px.state == 1 && !S.px.on && strncmp(g_page, "stsplit", 7)) { island_live("正在打开分流", -1, "stsplit.html"); return; }
    if (S.px.have == 1 && !strcmp(S.px.job, "rules") && strcmp(g_page, "strp.html")) { island_live("更新规则", -1, "strp.html"); return; }
    island_live("", -1, "");
}

void pa_tokens(const devui_data_t *d, const char *path, uint32_t now,
               void (*put)(void *ctx, const char *key, const char *val), void *ctx)
{
    static char busyt[220], wseg[400], ssid[220], key[420], gssid[220], gkey[420], gcount[48], qcap[120], gtime[700], gstate[96], glist[40];
    static char devs[16000], blk[5600], dname[220], dinfo[700], dbtn[400], presets[900];
    static char month[24], quota[24], left[64], bar[16], resets[40], today[24], avg[64], planq[40], pland[40], planu[40], days[3600];
    static char datast[40], roamst[40], cmds[900], to[48], text[900], apnseg[500], apnlist[5200], apnnote[260];
    static char inval[2200], inhint[200], kb[7200];
    static char find[700], fbest[80], spd[40], spdst[200];
    char e1[220], e2[420];
    const char *file = path ? strrchr(path, '/') : NULL;
    file = file ? file + 1 : "";
#define ON(p) (!strcmp(file, p))

    /* keep what actions need */
    D.cl_n = 0;
    for (int i = 0; i < d->client_n; i++) {
        if (!mac_ok(d->client[i].mac)) continue;
        set(D.cl[D.cl_n].name, sizeof D.cl[0].name, d->client[i].name[0] ? d->client[i].name : d->client[i].mac);
        set(D.cl[D.cl_n].ip, sizeof D.cl[0].ip, d->client[i].ip);
        set(D.cl[D.cl_n].mac, sizeof D.cl[0].mac, d->client[i].mac);
        set(D.cl[D.cl_n].band, sizeof D.cl[0].band, d->client[i].band);
        D.cl[D.cl_n++].guest = d->client[i].guest;
    }
    D.net[0].mcc = d->mcc; D.net[0].mnc = d->mnc;
    for (int i = 1; i < 3; i++) {
        const char *p = i < d->modem_n ? d->modem[i].plmn : "";
        char mc[4] = "";
        if (strlen(p) >= 5) memcpy(mc, p, 3), mc[3] = 0;
        D.net[i].mcc = atoi(mc);
        D.net[i].mnc = mc[0] ? atoi(p + 3) : 0;
        if (!mc[0] && i < d->modem_n) {     /* only the name is known */
            static const struct { const char *cn; int mnc; } CN[] = { { "中国移动", 0 }, { "中国联通", 1 }, { "中国电信", 11 } };
            for (size_t k = 0; k < LEN(CN); k++) if (!strcmp(d->modem[i].oper, CN[k].cn)) { D.net[i].mcc = 460; D.net[i].mnc = CN[k].mnc; }
        }
    }
    for (int i = 0; i < 3 && i < d->modem_n; i++) {        /* the card's own carrier answers its questions, not the network it is on */
        const devui_modem_t *m = &d->modem[i];
        if (m->home[0] && has_card(m)) (void)sscanf(m->home, "%3d%2d", &D.net[i].mcc, &D.net[i].mnc);
    }
    D.data_on = strstr(d->wan_status, "connected") && !strstr(d->wan_status, "disconnected");
    if (S.dv.have == 1) {               /* the switch stands for all the cards that are on */
        if (!USE(S.dv, 0)) D.data_on = 0;
        for (int i = 1; i < 3; i++) if (USE(S.dv, i) && S.dv.up[i] == 1) D.data_on = 1;
        if (S.dv.data_off) D.data_on = 0;
    }
    D.roam = d->roaming_allowed;
    D.limit = d->limit_bytes; D.limit_on = d->limit_on; D.limit_type = d->limit_type; D.limit_ratio = d->limit_ratio;
    D.month = d->month_bytes; D.day = d->day_bytes; D.clear_day = d->clear_day;
    if (S.dv.have == 1 && S.dv.acc[0].known) {     /* our own account of the card goes before what the vendor says */
        D.limit = (long)S.dv.acc[0].plan; D.limit_on = S.dv.acc[0].on; D.limit_ratio = S.dv.acc[0].ratio;
        D.clear_day = S.dv.acc[0].day;
        D.month = (long)S.dv.acc[0].used;
    }
    D.st_running = !strcmp(d->st_state, "running");
    if ((int32_t)(now - g_rb_hold) >= 0) {       /* right after a tap the tapped values count */
        D.rb_on = d->rb_on;
        D.rb_h = D.rb_m = 0;
        (void)sscanf(d->rb_time, "%d:%d", &D.rb_h, &D.rb_m);
    }
    D.nr_pci = d->nr_pci; D.nr_ch = d->nr_rsrp ? d->nr_channel : 0;
    D.nr_band = d->nr_band[0] == 'n' ? atoi(d->nr_band + 1) : 0;
    D.lte_pci = d->lte_pci; D.lte_ch = d->lte_rsrp ? d->lte_channel : 0;

    {
        static char strip[220], list[1400];
        alert_t al[ALERT_MAX];
        int n = alerts(d, al);
        strip[0] = list[0] = 0;
        if (n == 1) snprintf(strip, sizeof strip, "<a href='act:%s' class='alert'><span class='am'>%s</span><span class='ai'>" IC_ALERT "</span>%s</a>", al[0].go, !strcmp(al[0].go, "sub:find.html") ? "信号检测" : "查看", al[0].text);
        else if (n) snprintf(strip, sizeof strip, "<a href='act:sub:alerts.html' class='alert'><span class='am'>共 %d 条</span><span class='ai'>" IC_ALERT "</span>%s</a>", n, al[0].text);
        for (int i = 0; i < n; i++) add(list, sizeof list, "<a href='act:%s' class='li'><span class='liv'>" CHEV "</span><span class='lic'>" IC_ALERT "</span>%s</a>", al[i].go, al[i].text);
        if (!n) add(list, sizeof list, "<div class='blank'><span class='bi'>" IC_CHECK "</span><b>暂无待处理事项</b></div>");
        put(ctx, "XALERT", strip);
        put(ctx, "XROOM", n ? "tight" : "roomy");
        put(ctx, "XALERTS", list);
    }

    {
        static char m[200];
        esc(m, sizeof m, d->market[0] ? d->market : d->model[0] ? d->model : "-");
        put(ctx, "XMODEL", m);
    }
    /* ---- home ---- */
    {
        static char rows[4200];
        int v = d->modem_n ? dbm(&d->modem[0]) : d->nr_rsrp ? d->nr_rsrp : d->lte_rsrp;
        if (!strcasecmp(d->net_type, "NO_SERVICE")) v = 0;      /* an old reading can stay behind */
        D.sig = v < 0 ? level_of(v) : -1;
        {
            static char sc[8];
            if (D.sig >= 0) snprintf(sc, sizeof sc, "q%d", D.sig); else set(sc, sizeof sc, "qx");
            put(ctx, "XSIG", sc);
        }
        /* a row for each card, all alike: its signal, and how much of its plan is used */
        rows[0] = 0;
        if (!d->valid) add(rows, sizeof rows, "<span class='nosig'><span class='bi'>" IC_NOSEEK "</span><b>正在连接后端</b></span>");
        else for (int i = 0; i < 3 && i < (d->modem_n ? d->modem_n : 1); i++) home_card(rows, sizeof rows, d, i, i ? dbm(&d->modem[i]) : v);
        put(ctx, "XCARDS", rows);
        {
            static char un[60];
            if (d->sms_unread > 0) snprintf(un, sizeof un, "<span class='badge%s'>%s</span>", d->sms_unread > 9 ? " b2" : "", d->sms_unread > 99 ? "99" : (snprintf(e1, sizeof e1, "%d", d->sms_unread), e1));
            else un[0] = 0;
            put(ctx, "XUNREAD", un);
            static char cnt[60];
            int nu = d->sms_unread, nt_ = d->sms_total;     /* of the card shown, when one is picked */
            if (g_sshow > 0) { nu = S.sm[g_sshow].unread; nt_ = S.sm[g_sshow].total; }
            else if (!g_sshow) for (int i = 1; i < 3; i++) { nu -= S.sm[i].unread; nt_ -= S.sm[i].total; }
            if (d->sms_n <= 0 || nt_ <= 0) cnt[0] = 0;
            else if (nu > 0) snprintf(cnt, sizeof cnt, "%d 条未读 · 共 %d 条", nu, nt_);
            else snprintf(cnt, sizeof cnt, "共 %d 条", nt_);
            put(ctx, "XSMSCOUNT", cnt);
        }
    }

    busyt[0] = 0;
    if (S.busy[0]) snprintf(busyt, sizeof busyt, "<div class='busy'>%s</div>", S.busy);
    put(ctx, "XBUSY", busyt);
    {
        static char n[12];
        snprintf(n, sizeof n, D.cl_n >= DEVUI_CLIENT_MAX ? "%d+" : "%d", D.cl_n);
        put(ctx, "XCLIENTS", n);
    }

    /* ---- Wi-Fi ---- */
    {
        static const char *const bl[2] = { "2.4 GHz", "5 GHz" };
        static const int bv[2] = { 2, 5 };
        const ap_t *a = &S.ap[ap_shown(0)], *g = &S.ap[ap_shown(1)];
        int gon = S.ap[AP_GUEST2].on || S.ap[AP_GUEST5].on;
        wseg[0] = 0;
        if (!same_ap(AP_MAIN2, AP_MAIN5)) {
            add(wseg, sizeof wseg, "<div class='pad'>");
            seg(wseg, sizeof wseg, 2, bl, "band", bv, ap_shown(0) == AP_MAIN5 ? 5 : 2);
            add(wseg, sizeof wseg, "</div>");
        }
        put(ctx, "XWSEG", wseg);
        put(ctx, "XWREADY", a->have ? "" : "hide");
        snprintf(qcap, sizeof qcap, "%s", S.wifi < 0 ? "无法读取无线局域网设置" : !a->have ? "正在载入" : "使用相机扫描二维码以加入网络");
        put(ctx, "XQRCAP", qcap);
        snprintf(ssid, sizeof ssid, "%s", a->have ? wrap(e1, sizeof e1, a->ssid, 20, 216) : "-");
        put(ctx, "XSSID", ssid);
        if (!a->have) snprintf(key, sizeof key, "-");
        else if (!a->key[0]) snprintf(key, sizeof key, "无密码");
        else if (g_reveal) snprintf(key, sizeof key, "%s", wrap(e2, sizeof e2, a->key, 20, strlen(a->key) > 12 ? 290 : 160));
        else snprintf(key, sizeof key, "••••••••");
        put(ctx, "XKEY", key);
        put(ctx, "XKEYBTN", g_reveal ? "隐藏" : "显示");
        put(ctx, "XGSTATE", (snprintf(gstate, sizeof gstate, "%s", S.wifi != 1 ? "" : gon ? "已打开" : "已关闭"), gstate));
        put(ctx, "XGCLASS", gon ? "on" : "off");
        put(ctx, "XGSHOW", gon && g->have ? "" : "hide");
        put(ctx, "XGHIDE", gon ? "hide" : "");
        if (ON("guest.html")) {
            static const char *const tl[5] = { "不限", "2 时", "4 时", "8 时", "当日" };
            static const int tv[5] = { 0, 120, 240, 480, -1 };
            snprintf(gssid, sizeof gssid, "%s", g->have ? wrap(e1, sizeof e1, g->ssid, 20, 216) : "-");
            snprintf(gkey, sizeof gkey, "%s", g->key[0] ? wrap(e2, sizeof e2, g->key, 20, 216) : "无密码");
            gtime[0] = 0;
            seg(gtime, sizeof gtime, 5, tl, "gtime", tv, S.dv.guest_today ? -1 : S.guest_minutes < 0 ? -2 : S.guest_minutes);
            if (S.dv.guest_today) snprintf(glist, sizeof glist, "至 24:00");
            else if (S.guest_minutes > 0 && S.guest_left > 0)
                snprintf(glist, sizeof glist, "剩余 %ld:%02ld", S.guest_left / 3600, S.guest_left / 60 % 60);
            else glist[0] = 0;
            qr_for(g);
        } else if (ON("wifi.html")) qr_for(a);
        put(ctx, "XGSSID", gssid);
        put(ctx, "XGKEY", gkey);
        put(ctx, "XGTIME", gtime);
        put(ctx, "XGLEFT", glist);
        if (S.guest_clients > 0) snprintf(gcount, sizeof gcount, "%d 位访客在线", S.guest_clients); else gcount[0] = 0;
        put(ctx, "XGCOUNT", gcount);
    }

    /* ---- devices ---- */
    if (ON("devices.html")) {
        devs[0] = blk[0] = 0;
        for (int i = 0; i < D.cl_n; i++) {
            const rate_t *r = speed_of(D.cl[i].mac);
            char sp1[60] = "", r1[20];
            if (r && r->down + r->up >= 1250) { fmt_rate(r1, sizeof r1, r->down); snprintf(sp1, sizeof sp1, "<span class='lv2'>↓ %s</span>", r1); }
            add(devs, sizeof devs, "<a href='act:x:dev:%s' class='dv'><span class='dic%s'>%s</span><span class='dgo'>" IC_CHEV "</span><span class='dn'>%s</span><span class='di'>%s · %s</span></a>",
                D.cl[i].mac, icon_hue(device_icon(D.cl[i].name, D.cl[i].band)), device_icon(D.cl[i].name, D.cl[i].band), esc(e1, sizeof e1, D.cl[i].name), sp1[0] ? sp1 : band_text(D.cl[i].band, D.cl[i].guest), esc(e2, sizeof e2, D.cl[i].ip));
        }
        if (D.cl_n >= DEVUI_CLIENT_MAX) add(devs, sizeof devs, "<div class='note'>仅显示 %d 台，其余见网页后台</div>", DEVUI_CLIENT_MAX);
        if (!D.cl_n) add(devs, sizeof devs, "<div class='blank'><span class='bi'>" IC_PHONE "</span><b>暂无设备连接</b>使用相机扫描二维码以加入网络。</div>");
        if (d->blocked_n) add(blk, sizeof blk, "<div class='group'>屏蔽的设备</div><div class='grp'>");
        for (int i = 0; i < d->blocked_n; i++) {
            char k[24];
            if (!mac_ok(d->blocked[i])) continue;
            snprintf(k, sizeof k, "u%s", d->blocked[i]);
            add(blk, sizeof blk, "<a href='act:x:unblock:%s' class='li'><span class='liv act2'>%s</span><span class='lit'>%s</span></a>",
                d->blocked[i], armed(k, now) ? "再次轻点" : "取消屏蔽", d->blocked[i]);
        }
        if (d->blocked_n) add(blk, sizeof blk, "</div>");
    }
    put(ctx, "XDEVS", devs);
    put(ctx, "XBLOCKED", blk);
    if (ON("device.html") || ON("remark.html")) {
        int i = 0;
        while (i < D.cl_n && strcmp(D.cl[i].mac, g_mac)) i++;
        const char *nm = client_name(g_mac);
        snprintf(dname, sizeof dname, "%s", esc(e1, sizeof e1, nm[0] ? nm : g_mac));
        dinfo[0] = dbtn[0] = 0;
        if (i < D.cl_n) {
            add(dinfo, sizeof dinfo, "<div class='duo'><span class='dc'><span class='ck'>连接方式</span><span class='cvs'>%s</span></span>", band_text(D.cl[i].band, D.cl[i].guest));
            add(dinfo, sizeof dinfo, "<span class='dc'><span class='ck'>IP 地址</span><span class='cvs'>%s</span></span></div>", D.cl[i].ip[0] ? esc(e1, sizeof e1, D.cl[i].ip) : "-");
        } else add(dinfo, sizeof dinfo, "<div class='duo'><span class='dc'><span class='ck'>状态</span><span class='cvs'>已断开</span></span></div>");
        {
            const rate_t *r = speed_of(g_mac);
            char r1[20], r2[20];
            if (r && i < D.cl_n) {
                fmt_rate(r1, sizeof r1, r->down); fmt_rate(r2, sizeof r2, r->up);
                add(dinfo, sizeof dinfo, "<div class='duo'><span class='dc'><span class='ck'>正在下载</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>正在上传</span><span class='cvs'>%s</span></span></div>", r1, r2);
            }
        }
        add(dinfo, sizeof dinfo, "<div class='duo'><span class='dc w2'><span class='ck'>MAC 地址</span><span class='cvs'>%s</span></span></div>", g_mac);
        {
            static char big[400];
            snprintf(big, sizeof big, "<div class='who'><span class='dic%s'>%s</span><span class='wn'>%s</span></div>", icon_hue(device_icon(nm, i < D.cl_n ? D.cl[i].band : "")), device_icon(nm, i < D.cl_n ? D.cl[i].band : ""), dname);
            put(ctx, "XDHEAD", big);
        }
        if (i >= D.cl_n || D.cl[i].band[0])
            snprintf(dbtn, sizeof dbtn, "%s%s%s<a href='act:x:block' class='btn%s'>%s</a>", i < D.cl_n ? armed("kick", now) ? "<a href='act:x:kick' class='btn armed'>" : "<a href='act:x:kick' class='btn'>" : "", i < D.cl_n ? armed("kick", now) ? "再次轻点断开" : "断开连接" : "", i < D.cl_n ? "</a>" : "", armed("block", now) ? " armed" : "", armed("block", now) ? "再次轻点确认" : "屏蔽此设备");
        presets[0] = 0;
        for (int k = 0; k < (int)LEN(PRESET); k++)
            add(presets, sizeof presets, "<a href='act:x:preset:%d' class='tile'><span>%s</span></a>", k, PRESET[k]);
    }
    put(ctx, "XDNAME", dname);
    put(ctx, "XDINFO", dinfo);
    put(ctx, "XDBLOCK", dbtn);
    put(ctx, "XPRESETS", presets);

    /* ---- plan ---- */
    {
        time_t t = time(NULL);
        struct tm tm;
        localtime_r(&t, &tm);
        int one = ON("usage.html") || ON("plan.html") || ON("day.html");        /* elsewhere it is all three together */
        double plan = one ? acc_plan() : (double)D.limit, used = one ? acc_used() : (double)D.month + (S.dv.have == 1 ? S.dv.acc[1].used + S.dv.acc[2].used : 0);
        int cday = one ? acc_day() : D.clear_day;
        fmt_gb(month, sizeof month, used);
        fmt_gb(today, sizeof today, (double)D.day);
        fmt_gb(quota, sizeof quota, plan);
        int pct = plan > 0 ? (int)(used * 100 / plan) : 0;
        snprintf(bar, sizeof bar, "%d", pct > 100 ? 100 : pct);
        if (plan <= 0) snprintf(left, sizeof left, "未设置套餐流量");
        else if (used >= plan) { fmt_gb(e1, 24, used - plan); snprintf(left, sizeof left, "已超出 %.20s", e1); }
        else { fmt_gb(e1, 24, plan - used); snprintf(left, sizeof left, "剩余 %.20s", e1); }
        resets[0] = avg[0] = 0;
        if (cday >= 1 && cday <= 31) {
            int past = tm.tm_mday >= cday;
            struct tm c = tm;
            c.tm_hour = 12; c.tm_min = c.tm_sec = 0; c.tm_isdst = -1; c.tm_mday = 1;
            if (!past) c.tm_mon--;
            (void)mktime(&c);
            int since = 0;
            for (struct tm p = c; since < 62; since++) {      /* days from the last reset to today, today included */
                struct tm q = p;
                q.tm_mday = cday + since; q.tm_isdst = -1;
                (void)mktime(&q);
                if (q.tm_mday == tm.tm_mday && q.tm_mon == tm.tm_mon) break;
            }
            int mon = past ? tm.tm_mon + 1 : tm.tm_mon;
            static const int ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
            int yr = tm.tm_year + 1900 + mon / 12, last = ml[mon % 12] + (mon % 12 == 1 && (yr % 4 == 0 && (yr % 100 || yr % 400 == 0)));
            snprintf(resets, sizeof resets, "%d 月 %d 日清零", mon % 12 + 1, cday < last ? cday : last);
            fmt_gb(e1, 24, used / (since + 1));
            snprintf(avg, sizeof avg, "%.20s", e1);
        }
        snprintf(planq, sizeof planq, "%s", plan > 0 ? quota : "未填写");
        snprintf(pland, sizeof pland, cday ? "每月 %d 日" : "未设置", cday);
        snprintf(planu, sizeof planu, "%s", month);
    }
    put(ctx, "XMONTH", month); put(ctx, "XTODAY", today); put(ctx, "XLEFT", left); put(ctx, "XPCT", bar);
    put(ctx, "XRESET", resets); put(ctx, "XAVG", avg); put(ctx, "XPLANQ", planq); put(ctx, "XPLAND", pland); put(ctx, "XPLANU", planu);
    {
        static char aseg[420], arow[900], acap[80];
        static const int av[4] = { 0, 1, 2, 3 };
        static const char *const an[4] = { "卡 1", "卡 2", "卡 3", "月报" };
        double p = acc_plan() > 0 ? acc_used() / acc_plan() : 0;
        aseg[0] = arow[0] = 0;
        if (ON("usage.html")) seg(aseg, sizeof aseg, 4, an, "acc", av, g_all ? 3 : g_acc);
        else if (ON("plan.html")) seg(aseg, sizeof aseg, 3, SIM_NAME, "acc", av, g_acc);
        put(ctx, "XACCSEG", aseg);
        put(ctx, "XACCID", SIM_NAME[g_acc]); put(ctx, "XACCONE", g_all ? "hide" : "");
        put(ctx, "XACCCLS", p >= .95 ? "over" : p >= .8 ? "near" : "");
        set(acap, sizeof acap, g_acc && !S.dv.acc[g_acc].known ? "未读取此卡" : "本期用量");
        put(ctx, "XACCCAP", acap);
        if (ON("usage.html")) {
            add(arow, sizeof arow, "<div class='li'><span class='liv'>%s</span>日均用量</div>", avg[0] ? avg : "--");
            add(arow, sizeof arow, "<a href='act:sub:plan.html' class='li'><span class='liv'>%s<span class='go'>" IC_CHEV "</span></span>套餐与提醒</a>", planq);
        }
        put(ctx, "XACCROWS", arow);
    }
    put(ctx, "XLIMCLASS", acc_on() ? "on" : "off");
    if (ON("day.html")) {
        days[0] = 0;
        for (int i = 1; i <= 31; i++) {
            if (i % 7 == 1) add(days, sizeof days, "%s<div class='days'>", i > 1 ? "</div>" : "");
            add(days, sizeof days, "<a href='act:x:day:%d'%s><span>%d</span></a>", i, i == acc_day() ? " class='on'" : "", i);
        }
        add(days, sizeof days, "</div>");
    }
    put(ctx, "XDAYS", days);

    /* ---- mobile data ---- */
    snprintf(datast, sizeof datast, "%s", D.data_on ? armed("data", now) ? "再次轻点关闭" : "已连接" : "已断开");
    snprintf(roamst, sizeof roamst, "%s", D.roam < 0 ? "无法读取" : D.roam ? "已打开" : armed("roam", now) ? "再次轻点打开" : "已关闭");
    put(ctx, "XDATACLASS", D.data_on ? "on" : "off"); put(ctx, "XDATASTATE", datast);
    {
        static char ls[40];
        ls[0] = 0;
        if (S.dv.have == 1) for (int i = 0; i < 3; i++) if (USE(S.dv, i)) { add(ls, sizeof ls, "%s%s", ls[0] ? "、" : "", SIM_NAME[i]); }
        put(ctx, "XDATALINES", ls[0] ? ls : "卡 1");
    }
    {                                  /* signal tuning: what was tried, what is kept */
        static char tu[3000];
        const char *pre = strcmp(S.dv.tkind, "lte") ? "n" : "B";
        char e3[300];
        int run = dv_running() && !strcmp(S.dv.kind, "tune");
        tu[0] = 0;
        if (S.dv.have != 1) add(tu, sizeof tu, "<div class='card'><div class='sec'>设备服务尚未就绪</div></div>");
        else if (run) add(tu, sizeof tu, "<div class='card'><div class='srow'><span class='sval'>%d%%</span>正在查找最佳频段</div><div class='bar go2'><span class='f' style='width:%d%%'></span></div><div class='sec'>%s</div></div>", S.dv.pct, S.dv.pct < 3 ? 3 : S.dv.pct, esc(e3, sizeof e3, S.dv.step[0] ? S.dv.step : "正在准备"));
        else {
            if (!strcmp(S.dv.kind, "tune") && !strcmp(S.dv.state, "failed")) add(tu, sizeof tu, "<div class='card'><div class='srow q-bad'>优化失败</div><div class='sec msg'>%s</div></div>", esc(e3, sizeof e3, S.dv.err));
            if (S.dv.tlock) add(tu, sizeof tu, "<div class='card'><div class='srow'><span class='sval'>仅使用 %s%d</span>已锁定</div></div>", pre, S.dv.tlock);
            else add(tu, sizeof tu, "<div class='card'><div class='srow'><span class='sval'>全部频段</span>未锁定</div></div>");
            if (S.dv.tn) {
                add(tu, sizeof tu, "<div class='group'>上次测试结果</div><div class='grp'>");
                for (int i = 0; i < S.dv.tn; i++) {
                    if (S.dv.t[i].ok) add(tu, sizeof tu, "<div class='li'><span class='liv'>%d dBm · SINR %.0f</span>%s%d%s</div>", S.dv.t[i].rsrp, S.dv.t[i].snr, pre, S.dv.t[i].band, S.dv.t[i].best ? " 最佳" : "");
                    else add(tu, sizeof tu, "<div class='li'><span class='liv'>此处无服务</span>%s%d</div>", pre, S.dv.t[i].band);
                }
                add(tu, sizeof tu, "</div>");
            }
        }
        put(ctx, "XTUNE", tu);
        put(ctx, "XTUNEGO", run ? "正在查找，请稍候" : armed("tune", now) ? "再次轻点开始" : S.dv.tn ? "重新查找" : "开始查找");
        {
            static char st[32];
            if (S.dv.tlock) snprintf(st, sizeof st, "已锁定 %s%d", pre, S.dv.tlock); else set(st, sizeof st, "全部频段");
            put(ctx, "XTUNEST", st);
        }
    }
    put(ctx, "XROAMCLASS", D.roam == 1 ? "on" : "off"); put(ctx, "XROAMSTATE", roamst);
    {                                  /* the marks show the card's own carrier: here is the network it uses */
        static char rn[340];
        char cut[64] = "", e[300];
        if (d->operator_name[0]) fit_bold(cut, sizeof cut, d->operator_name, 13, 110);
        if (strcmp(d->roaming, "Roaming")) rn[0] = 0;
        else if (cut[0]) snprintf(rn, sizeof rn, "正在漫游（%s）", esc(e, sizeof e, cut));
        else set(rn, sizeof rn, "正在漫游");
        put(ctx, "XROAMNOW", rn);
    }

    /* ---- SMS commands ---- */
    if (ON("ask.html")) {
        int op = g_answer ? -2 : operator_of(g_scard);
        cmds[0] = 0;
        for (int i = 0; op >= 0 && i < 3; i++)
            add(cmds, sizeof cmds, "<a href='act:x:cmd:%d' class='dv nd'><span class='dgo2'>填入</span><span class='dn'>%s</span><span class='di'>发送 %s 到 %s</span></a>", i, CMD[op][i].label, CMD[op][i].text, CMD[op][i].to);
        if (op == -1) add(cmds, sizeof cmds, "<div class='note'>查询指令以运营商说明为准，在下方填写。</div>");
        snprintf(to, sizeof to, "%s", g_to[0] ? g_to : "未填写");
        if (g_text[0]) wrap(text, sizeof text, g_text, 15, 220); else snprintf(text, sizeof text, "未填写");
    }
    {
        static const char *const L[] = { "卡 1", "卡 2", "卡 3" };
        static const int V[] = { 0, 1, 2 };
        static char sg[600], nt[200], cg[sizeof cmds + 80];
        sg[0] = cg[0] = 0;
        if (ON("ask.html")) {
            if (S.sm[1].have || S.sm[2].have) { add(sg, sizeof sg, "<div class='pad'>"); seg(sg, sizeof sg, 3, L, "smsvia", V, g_scard); add(sg, sizeof sg, "</div>"); }
            if (cmds[0]) snprintf(cg, sizeof cg, "<div class='grp'>%s</div>", cmds);
            snprintf(nt, sizeof nt, "使用卡 %d 发送，按资费计费。回复见“信息”。", g_scard + 1);
        } else nt[0] = 0;
        put(ctx, "XASKSEG", sg); put(ctx, "XCMDS", cg); put(ctx, "XASKNOTE", nt); put(ctx, "XASKT", g_answer ? "回复" : "查询流量与话费");
    }
    put(ctx, "XTO", to); put(ctx, "XTEXT", text);
    {
        static char b[64];
        snprintf(b, sizeof b, armed("send", now) ? "再次轻点发送至 %s" : "发送", g_to);
        put(ctx, "XSEND", b);
    } put(ctx, "XSENDCLS", armed("send", now) ? "armed" : "");

    /* ---- which SIM card each modem uses ---- */
    {
        static char sims[4800];
        sims[0] = 0;
        for (int i = 0; ON("sim.html") && i < (d->modem_n > 1 ? 3 : 1); i++) {
            const devui_modem_t *m = NULL;
            char st[96] = "", o[320] = "";
            for (int k = 0; k < d->modem_n; k++) if (!strcmp(d->modem[k].id, SIM_ID[i])) m = &d->modem[k];
            if (m) {
                int up = strstr(m->wwan, "connected") && !strstr(m->wwan, "dis");
                if (strstr(m->sim_state, "absent") || strstr(m->sim_state, "no_sim") || strstr(m->sim_state, "undetected")) set(st, sizeof st, "未安装 SIM 卡");
                else {
                    const char *lg, *op = pa_card_oper(d, (int)(m - d->modem), &lg);
                    if (op[0]) op_html(o, sizeof o, lg, op, 14, 130);
                    if (S.dv.have == 1 && !S.dv.card[i]) up = -2;
                    else if (S.dv.have == 1 && !S.dv.on[i]) up = -1;
                    snprintf(st, sizeof st, "%s", up == -2 ? "号码已停用" : up < 0 ? "蜂窝数据已关闭" : up ? "在线" : offline_word(m->type, dbm(m)));
                }
            }
            add(sims, sizeof sims, "<div class='card'><div class='srow'><span class='sval'>%s%s%s</span><span class='cq k%d'></span>卡 %d%s</div><div class='seg seg2'>", o, !o[0] ? "" : strstr(o, "opl") ? "&nbsp;" : " · ", st, i + 1, i + 1, i ? i == 1 ? "（4G 模块 1）" : "（4G 模块 2）" : "（5G 主卡）");
            for (int w = 0; w < 2; w++) {
                char id[16];
                snprintf(id, sizeof id, "sim:%d:%d", i, w);
                add(sims, sizeof sims, "<a href='act:x:%s' class='segc%s'>%s</a>", id, S.sim_src[i] == w ? " seg-on" : "", armed(id, now) ? "再次轻点" : SIM_SRC[w]);
            }
            add(sims, sizeof sims, "</div>");
            if (S.dv.have == 1) {
                char id[12], id2[12];
                snprintf(id, sizeof id, "card:%d", i);
                snprintf(id2, sizeof id2, "line:%d", i);
                add(sims, sizeof sims, "<a href='act:x:%s' class='row inrow'><span class='lab'>启用此号码<span class='st'>%s</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a>", id,
                    armed(id, now) ? "将断网且无法接收短信，再次轻点确认" : "", S.dv.card[i] ? "on" : "off");
                add(sims, sizeof sims, "<a href='act:x:%s' class='row inrow'><span class='lab'>蜂窝数据<span class='st'>%s</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a>", id2,
                    armed(id2, now) ? "再次轻点关闭蜂窝数据" : !S.dv.card[i] && S.dv.on[i] ? "启用此号码后恢复" : "", USE(S.dv, i) ? "on" : "off");
            }
            add(sims, sizeof sims, "</div>");
        }
        put(ctx, "XSIMS", sims);
        {
            static char jb[900];
            const char *k = S.dv.kind;
            char what[40];
            int mine = ON("sim.html") ? !strcmp(k, "line") || !strcmp(k, "card") : ON("link.html") ? !strcmp(k, "agg") : ON("apn.html") ? !strcmp(k, "apn") : 0;
            jb[0] = 0;
            snprintf(what, sizeof what, !strcmp(k, "line") ? "%s%s 蜂窝数据" : !strcmp(k, "card") ? "%s%s" : "%s%s", S.dv.jon ? "打开" : "关闭", !strcmp(k, "line") || !strcmp(k, "card") ? pa_card_name(S.dv.line) : "聚合");
            if (!strcmp(k, "apn")) snprintf(what, sizeof what, "切换%s 的 APN ", pa_card_name(S.dv.line));
            if (mine && dv_running())
                add(jb, sizeof jb, "<div class='card'><div class='srow'><span class='sval'>%d%%</span>正在%s</div><div class='bar go2'><span class='f' style='width:%d%%'></span></div><div class='sec'>%s</div></div>", S.dv.pct, what, S.dv.pct < 3 ? 3 : S.dv.pct, esc(e2, sizeof e2, S.dv.step[0] ? S.dv.step : "正在准备"));
            else if (mine && !strcmp(S.dv.state, "failed"))
                add(jb, sizeof jb, "<div class='card'><div class='srow q-bad'>%s%s失败</div><div class='sec msg'>%s</div></div><a href='act:x:dv:dismiss' class='btn'>好</a>", what, !strcmp(k, "line") || !strcmp(k, "card") ? " " : "", esc(e2, sizeof e2, S.dv.err));
            put(ctx, "XDVJOB", jb);
        }
        put(ctx, "XSIMMAIN", S.sim_src[0] >= 0 ? SIM_SRC[S.sim_src[0]] : "");
        put(ctx, "XSIMNOTE", !ON("sim.html") ? "" : S.sim < 0 ? "<div class='note'>无法读取当前使用的 SIM 卡，请检查后端 zwrt-datad。</div>" :
            S.sim == 1 && (S.sim_src[0] < 0 || (d->modem_n > 1 && (S.sim_src[1] < 0 || S.sim_src[2] < 0))) ? "<div class='note'>未高亮的卡未返回卡槽状态，可直接选择。</div>" : "");
    }

    /* ---- eSIM ---- */
    if (ON("esim.html") || ON("esimnote.html")) {
        static const int V[] = { 0, 1, 2 };
        static char es[12600], eid[90];
        int notes = ON("esimnote.html");
        const esims_t *q = &S.es;
        const char *ttl = !strcmp(q->kind, "download") ? "安装" : !strcmp(q->kind, "enable") ? "切换" : !strcmp(q->kind, "delete") ? "删除" : !strcmp(q->kind, "rename") ? "重命名" : !strcmp(q->kind, "notify") ? "发送通知" : !strcmp(q->kind, "forget") ? "移除通知" : "读取";
        const char *not_ = !strcmp(q->kind, "download") ? "安装失败" : !strcmp(q->kind, "enable") ? "切换失败" : !strcmp(q->kind, "delete") ? "删除失败" : !strcmp(q->kind, "rename") ? "重命名失败" : !strcmp(q->kind, "notify") ? "通知发送失败" : !strcmp(q->kind, "forget") ? "移除失败" : "未读取到 SIM 卡";
        int run = !strcmp(q->state, "running"), ask_ = !strcmp(q->state, "confirm"), bad = !strcmp(q->state, "failed");
        char of[80] = "";
        {
            const esim_t *p = q->line == q->jline ? es_find(q->jiccid) : NULL;
            const char *nm = p ? es_name(p) : q->jname;
            if (nm[0] && strcmp(q->kind, "scan")) { char t[68]; fit_bold(t, sizeof t, nm, 15, 170); snprintf(of, sizeof of, " %s", t); }
        }
        es[0] = 0;
#define E(...) add(es, sizeof es, __VA_ARGS__)
        if (d->modem_n > 1 && q->have >= 0) { E("<div class='pad'>"); seg(es, sizeof es, 3, SIM_NAME, "esl", V, g_esl); E("</div>"); }
        if (q->have < 0) E("<div class='blank'><span class='bi'>" IC_ALERT "</span><b>eSIM 服务未运行</b>正在自动重新启动。如持续出现，请重新启动设备。</div>");
        else if (!q->have || q->line != g_esl) E("<div class='empty'>正在载入</div>");
        else {
            if (run) {
                E("<div class='card'><div class='srow'><span class='sval'>%d%%</span>正在%s%s</div><div class='bar go2'><span class='f' style='width:%d%%'></span></div><div class='sec'>%s · %s</div></div>", q->pct, ttl, esc(e1, sizeof e1, of), q->pct < 3 ? 3 : q->pct, SIM_NAME[q->jline], esc(e2, sizeof e2, q->step[0] ? q->step : "正在准备"));
                if (q->can_cancel && strcmp(q->kind, "scan")) E("<a href='act:x:es:cancel' class='btn'>停止</a>");
            } else if (ask_) {
                E("<div class='who'><span class='dic es'>" IC_ESIM "</span><span class='wn two'>%s<i>%s</i></span></div>", esc(e1, sizeof e1, q->jname[0] ? q->jname : "未命名"), esc(e2, sizeof e2, q->jprov));
                E("<a href='act:x:es:%s' class='btn fill'>%s</a><a href='act:x:es:no' class='btn'>取消安装</a><div class='note'>%s安装后不会自动启用。</div>", q->need_code ? "code" : "yes", q->need_code ? "填写确认码并安装" : q->jline == 1 ? "安装到卡 2" : q->jline ? "安装到卡 3" : "安装到卡 1", q->need_code ? "需填写运营商提供的确认码。" : "");
            } else if (bad) {
                E("<div class='card'><div class='srow q-bad'>%s%s</div><div class='sec msg'>%s%s%s</div></div><a href='act:x:es:dismiss' class='btn'>好</a>", not_, strcmp(q->kind, "rename") ? esc(e1, sizeof e1, of) : "", q->jline != g_esl ? SIM_NAME[q->jline] : "", q->jline != g_esl ? "：" : "", esc(e2, sizeof e2, q->err));
            }
            if (ask_) ;
            else if (notes) {
                int wait = 0;
                for (int i = 0; i < q->mn; i++) wait += q->m[i].no[0] == 'n';
                for (int k = 0; k < 2; k++) {
                    if (k ? q->mn > wait : wait > 0) E("<div class='group'>%s</div><div class='grp'>", k ? "已发送" : "待发送");
                    else continue;
                    for (int i = 0; i < q->mn; i++) {
                        const esmsg_t *m = &q->m[i];
                        char t[68], w[60];
                        if ((m->no[0] == 's') != k) continue;
                        fit_bold(t, sizeof t, esn_name(m, w, sizeof w), 12, 130);
                        E("<a href='act:x:esmsg:%s' class='dv nd'><span class='dgo'>" IC_CHEV "</span><span class='dn'>%s</span><span class='di'>%s · ", m->no, esn_op(m), esc(e1, sizeof e1, t));
                        E("%s</span></a>", k ? esn_when(m->at, w, sizeof w) : m->why[0] ? "发送失败" : "等待发送");
                    }
                    E("</div>");
                    if (!k && q->receipts > wait) E("<div class='note'>另有 %ld 条未显示。</div>", q->receipts - wait);
                    if (!k && !run && !bad) E("<a href='act:x:es:sendall' class='btn fill'>全部发送</a>");
                }
                if (!q->mn && !run && !bad) E("<div class='blank'><span class='bi'>" IC_ESIM "</span><b>暂无通知</b>%s</div>", strcmp(q->card, "euicc") ? "返回上一页读取 eSIM 后显示。" : "下载、切换、删除 eSIM 后显示。");
                else E("<div class='note'>下载、切换、删除 eSIM 后自动通知运营商。发送失败的通知保留在 SIM 卡内，联网后自动补发。</div>");
            }
            else if (!strcmp(q->card, "euicc")) {
                if (q->reboot) E("<a href='act:menu' class='alert2'><span class='am'>重新启动</span><span class='ai'>" IC_ALERT "</span>重新启动后启用新的 eSIM</a>");
                else if (!q->writable && !run && q->msg[0]) E("<div class='note'>%s</div>", esc(e1, sizeof e1, q->msg));
                E("<div class='grp'>");
                for (int i = 0; i < q->n; i++) {
                    const esim_t *p = &q->p[i];
                    char t[68];
                    char pv[320];
                    fit_bold(t, sizeof t, es_name(p), 15, p->on ? 130 : 200);
                    E("<a href='act:x:esim:%s' class='dv'><span class='dic es%s'>" IC_ESIM "</span><span class='dgo'>" IC_CHEV "</span><span class='dn'>%s%s</span><span class='di'>%s</span></a>",
                      p->iccid, p->on ? "" : " idle", esc(e1, sizeof e1, t), p->on ? "<span class='rec'>使用中</span>" : "", op_html(pv, sizeof pv, oper_logo(0, 0, p->prov), p->prov[0] ? p->prov : "未知运营商", 12, 200));
                }
                if (!q->n) E("<div class='empty'>此卡暂无 eSIM</div>");
                E("</div>");
                if (q->writable && !run && !bad) E("<a href='act:x:es:add' class='btn fill'>手动输入详细信息</a>");
                E("<div class='note'>有二维码时，建议使用手机 App 扫码。</div>");
                snprintf(eid, sizeof eid, "%s", g_reveal ? wrap(e1, sizeof e1, q->eid, 16, 200) : "••••••••");
                E("<div class='grp'>");
                if (q->space > 0) E("<div class='li'><span class='liv'>%ld KB</span>剩余空间</div>", q->space / 1024);
                if (q->told) {
                    char v[40] = "";
                    if (q->receipts > 0) snprintf(v, sizeof v, "%ld 条待发送", q->receipts);
                    E("<a href='act:sub:esimnote.html' class='li'><span class='liv'>%s" CHEV "</span>eSIM 通知</a>", v);
                } else if (q->receipts > 0) E("<div class='li'><span class='liv'>%ld 条</span>待发送的通知</div>", q->receipts);
                E("<div class='kv'><a href='act:x:reveal' class='act'>%s</a><span class='ck'>EID（卡的编号）</span><span class='cv'>%s</span></div></div>", g_reveal ? "隐藏" : "显示", eid);
            } else if ((run || bad) && q->jline == g_esl) ;
            else if (!strcmp(q->card, "ordinary")) E("<div class='blank'><span class='bi'>" IC_SIM "</span><b>此卡不支持 eSIM</b>将支持 eSIM 的实体卡（如 9eSIM、eSTK）插入%s 卡槽，然后轻点右上角读取。</div>", SIM_NAME[g_esl]);
            else if (!strcmp(q->card, "builtin")) E("<div class='blank'><span class='bi'>" IC_SIM "</span><b>%s 当前使用内置卡</b>请先切换为实体卡。</div><a href='act:sub:sim.html' class='btn fill'>前往切换</a>", SIM_NAME[g_esl]);
            else if (!strcmp(q->card, "full")) E("<div class='blank'><span class='bi'>" IC_SIM "</span><b>需重新上电</b>SIM 卡通道已占满，重新上电后才能读取。%s 将断开约 30 秒。</div><a href='act:x:es:power' class='btn %s'>%s</a>", SIM_NAME[g_esl], armed("espower", now) ? "armed" : "fill", armed("espower", now) ? "再次轻点开始" : "重新上电并读取");
            else if (!strcmp(q->card, "none")) E("<div class='blank'><span class='bi'>" IC_SIM "</span><b>%s 卡槽未插卡</b>插入 SIM 卡后，轻点右上角读取。</div>", SIM_NAME[g_esl]);
            else E("<div class='blank'><span class='bi'>" IC_ESIM "</span><b>未读取</b>%s</div><a href='act:x:es:scan' class='btn fill'>读取</a>", q->msg[0] ? esc(e1, sizeof e1, q->msg) : "读取后显示卡内 eSIM。");
        }
        put(ctx, "XESIM", es);
        put(ctx, "XESSCAN", q->have == 1 && q->line == g_esl && !run && !ask_ ? "<a href='act:x:es:scan'>重新读取</a>" : "");
#undef E
    }
    if (ON("esimone.html")) {
        static char one[2600];
        const esim_t *p = es_find(g_es);
        one[0] = 0;
        if (!p) add(one, sizeof one, "<div class='empty'>此 eSIM 已不在卡内</div>");
        else {
            add(one, sizeof one, "<div class='who'><span class='dic es%s'>" IC_ESIM "</span><span class='wn two'>%s<i>%s</i></span></div>", p->on ? "" : " idle", esc(e1, sizeof e1, es_name(p)), p->on ? "使用中" : "未启用");
            add(one, sizeof one, "<div class='grp'><div class='kv'><a href='act:x:es:name' class='act'>编辑</a><span class='ck'>名称</span><span class='cv'>%s</span></div>", esc(e1, sizeof e1, p->nick[0] ? p->nick : p->name[0] ? p->name : "-"));
            add(one, sizeof one, "<div class='duo'><span class='dc w2'><span class='ck'>运营商</span><span class='cvs'>%s</span></span></div><div class='duo'><span class='dc w2'><span class='ck'>ICCID</span><span class='cvs'>%s</span></span></div><div class='dend'></div></div>", op_html(e1, sizeof e1, oper_logo(0, 0, p->prov), p->prov[0] ? p->prov : "-", 15, 260), p->iccid);
            if (!S.es.writable || es_running()) add(one, sizeof one, "<div class='note'>%s</div>", es_running() ? "正在操作，完成后可更改。" : "当前无法更改，请返回上一页重新读取。");
            else if (p->on) add(one, sizeof one, "<div class='note'>无法删除使用中的 eSIM，请先切换到其他 eSIM。</div>");
            else {
                add(one, sizeof one, "<a href='act:x:es:on' class='btn %s'>%s</a>", armed("eson", now) ? "armed" : "fill", armed("eson", now) ? "再次轻点切换" : "切换到此 eSIM");
                add(one, sizeof one, "<a href='act:x:es:del' class='btn%s'>%s</a>", armed("esdel", now) ? " armed" : "", armed("esdel", now) ? "再次轻点删除" : "删除");
                add(one, sizeof one, "<div class='note'>切换时，%s 将断开约 30 秒。删除后无法撤销，多数激活码只能使用一次。</div>", SIM_NAME[g_esl]);
            }
        }
        put(ctx, "XESONE", one);
    }

    if (ON("esimmsg.html")) {
        static char one[2600];
        const esmsg_t *m = esn_find(g_esn);
        one[0] = 0;
        if (!m) add(one, sizeof one, "<div class='empty'>此通知已不存在</div>");
        else {
            int sent = m->no[0] == 's';
            char w[60];
            add(one, sizeof one, "<div class='who'><span class='dic es%s'>" IC_ESIM "</span><span class='wn two'>%s<i>%s</i></span></div>", sent ? "" : " idle", esn_op(m), sent ? "已发送" : m->why[0] ? "发送失败" : "等待发送");
            add(one, sizeof one, "<div class='grp'><div class='kv'><span class='ck'>eSIM</span><span class='cv'>%s</span></div>", esc(e1, sizeof e1, esn_name(m, w, sizeof w)));
            add(one, sizeof one, "<div class='kv'><span class='ck'>%s</span><span class='cv'>%s</span></div>", sent ? "发送时间" : "失败原因", sent ? esn_when(m->at, w, sizeof w) : m->why[0] ? esc(e1, sizeof e1, m->why) : "尚未发送");
            add(one, sizeof one, "<div class='kv'><span class='ck'>运营商服务器</span><span class='cv'>%s</span></div>", m->host[0] ? wrap(e1, sizeof e1, m->host, 16, 270) : "-");
            add(one, sizeof one, "<div class='kv'><span class='ck'>ICCID</span><span class='cv'>%s</span></div></div>", m->iccid[0] ? m->iccid : "-");
            if (es_running()) add(one, sizeof one, "<div class='note'>正在操作，完成后可更改。</div>");
            else {
                add(one, sizeof one, "<a href='act:x:es:send' class='btn fill'>%s</a>", sent ? "重新发送" : "发送");
                if (!sent) add(one, sizeof one, "<a href='act:x:es:forget' class='btn%s'>%s</a>", armed("esforget", now) ? " armed" : "", armed("esforget", now) ? "再次轻点移除" : "从 SIM 卡移除");
                add(one, sizeof one, "<div class='note'>%s</div>", sent ? "运营商未更新 eSIM 状态时，可重新发送。" : "移除后无法再发送，运营商无法收到此通知。");
            }
        }
        put(ctx, "XESMSG", one);
    }

    /* ---- networks to choose from, text messages while roaming ---- */
    {
        static char nets[9000], fix[700];
        int sa = !strcasecmp(d->net_type, "SA"), away = !strcmp(d->roaming, "Roaming");
        nets[0] = fix[0] = 0;
        put(ctx, "XGUARDCLASS", S.dv.guard ? "on" : "off");
        put(ctx, "XGUARDSTATE", S.dv.have != 1 ? "正在载入" : S.dv.guarding ? "正在漫游，当前未使用 SA" : S.dv.guard ? "已打开" : "已关闭");
        {                              /* the menu says which card is not automatic */
            static char ns[32];
            int man = 0, at = 0;
            for (int i = 0; i < 3; i++) if (S.dv.sel[i].manual == 1) { man++; at = i; }
            if (man == 1) snprintf(ns, sizeof ns, "卡 %d 手动", at + 1);
            else if (man) snprintf(ns, sizeof ns, "%d 张卡手动", man);
            else set(ns, sizeof ns, S.dv.have == 1 ? "自动" : "");
            put(ctx, "XNETSEL", ns);
        }
        if (ON("nets.html")) {
            static const struct { const char *r, *t; } RAT[] = { { "0", "2G" }, { "2", "3G" }, { "7", "4G" }, { "9", "4G" }, { "11", "5G" }, { "12", "5G" }, { "13", "5G" } };
#define T(...) add(nets, sizeof nets, __VA_ARGS__)
            T("%s", "");
            if (S.dv.have < 0) T("<div class='blank'><span class='bi'>" IC_ALERT "</span><b>设备服务未运行</b>正在自动重新启动，请稍候。</div>");
            else {
                static const char *const CL[] = { "卡 1", "卡 2", "卡 3" };
                static const int CV[] = { 0, 1, 2 };
                const __typeof__(S.dv.sel[0]) *c = &S.dv.sel[g_nsel];
                T("<div class='pad'>"); seg(nets, sizeof nets, 3, CL, "netcard", CV, g_nsel); T("</div>");
                if (dv_running() && (!strcmp(S.dv.kind, "scan") || !strcmp(S.dv.kind, "pick")))
                    T("<div class='card'><div class='srow'><span class='sval'>%d%%</span>%s%s</div><div class='bar go2'><span class='f' style='width:%d%%'></span></div><div class='sec'>%s</div></div>", S.dv.pct, !strcmp(S.dv.kind, "scan") ? "正在搜索 " : "正在切换 ", pa_card_name(S.dv.line), S.dv.pct < 3 ? 3 : S.dv.pct, esc(e2, sizeof e2, S.dv.step));
                else if (!strcmp(S.dv.state, "failed") && (!strcmp(S.dv.kind, "scan") || !strcmp(S.dv.kind, "pick")))
                    T("<div class='card'><div class='srow q-bad'>%s %s</div><div class='sec msg'>%s</div></div><a href='act:x:dv:dismiss' class='btn'>好</a>", pa_card_name(S.dv.line), !strcmp(S.dv.kind, "scan") ? "未搜索到网络" : "切换失败", esc(e2, sizeof e2, S.dv.err));
                T("<div class='grp'><a href='act:x:dv:auto' class='pick'><span class='dot2%s'></span><span class='dn'>自动</span><span class='di'>自动选择，建议保持</span></a>", c->manual == 1 ? "" : " on");
                for (int i = 0; i < c->n; i++) {
                    const char *t = "其他制式";
                    char id[16], nm[64], o[160], mk[128] = "";
                    const char *lg = oper_logo_plmn(c->net[i].plmn, c->net[i].name);
                    if (lg) snprintf(mk, sizeof mk, "<span class='opl' style='background-image:url(op-%s)'></span>", lg);      /* one column, whatever their width */
                    for (size_t k = 0; k < LEN(RAT); k++) if (!strcmp(RAT[k].r, c->net[i].rat)) t = RAT[k].t;
                    if (!isdigit((unsigned char)c->net[i].rat[0])) t = c->net[i].rat;
                    snprintf(id, sizeof id, "pick:%d", i);
                    fit_bold(nm, sizeof nm, c->net[i].name[0] ? operator_shown(c->net[i].plmn, c->net[i].name) : c->net[i].plmn, 15, lg ? 150 : 190);
                    T("<a href='act:x:%s' class='pick%s'><span class='dot2%s'></span><span class='dn'>%s%s</span><span class='di'>%s · %s%s</span></a>", id, c->net[i].state == 3 ? " no" : "", c->manual == 1 && c->net[i].state == 2 ? " on" : "",
                      mk, esc(o, sizeof o, nm), t, c->net[i].plmn, armed(id, now) ? " · 再次轻点确认" : c->net[i].state == 3 ? " · 此卡不可用" : c->net[i].state == 2 ? " · 使用中" : "");
                }
                T("</div>");
                if (!dv_running()) T("<a href='act:x:dv:scan' class='btn %s'>%s</a>", armed("scan", now) ? "armed" : c->n ? "" : "fill", armed("scan", now) ? "再次轻点开始" : c->n ? "重新搜索" : "搜索网络");
                T("<div class='note'>仅影响此卡，搜索和切换时断开 1 至 %d 分钟。手动选择后无网络时，请恢复自动。</div>", g_nsel ? 3 : 2);
            }
#undef T
        }
        put(ctx, "XNETS", nets);
        put(ctx, "XNETSCAN", "");
        if (ON("sms.html") && S.dv.have == 1) {
            if (S.dv.sms_left > 0) add(fix, sizeof fix, "<div class='card'><div class='srow'><span class='sval'>剩余 %d 分钟</span>正在等待短信</div><div class='sec msg'>当前可接收短信，到时自动恢复。</div></div><a href='act:x:dv:sms' class='btn'>立即恢复</a>", (S.dv.sms_left + 59) / 60);
            else if (!strcmp(S.dv.kind, "sms") && dv_running()) add(fix, sizeof fix, "<div class='card'><div class='srow'>%s</div></div>", esc(e2, sizeof e2, S.dv.step));
            else if (sa && away) add(fix, sizeof fix, "<div class='card'><div class='srow'>当前可能无法接收短信</div><div class='sec msg'>卡 1 正在使用 SA 漫游，部分运营商无法送达短信。</div></div><a href='act:x:dv:sms' class='btn fill'>切换 5 分钟以接收短信</a>");
        }
        put(ctx, "XSMSFIX", fix);
        {
            static const char *const L[] = { "全部", "卡 1", "卡 2", "卡 3" };
            static const int V[] = { -1, 0, 1, 2 };
            static char sg[1300], nt[600];
            static char cl[400];
            sg[0] = nt[0] = cl[0] = 0;
            if (ON("sms.html")) {
                int n = 0;
                char key[24];
                for (int i = 0; i < 3; i++) if ((g_sshow < 0 || g_sshow == i) && S.sm[i].mark[0]) n += S.sm[i].total;
                snprintf(key, sizeof key, "smsclr:%d", g_sshow);
                if (n && !S.smk.run) {
                    if (armed(key, now)) snprintf(e2, sizeof e2, "再次轻点确认");
                    else if (g_sshow < 0) snprintf(e2, sizeof e2, "全部 · %d 条", n);
                    else snprintf(e2, sizeof e2, "卡 %d · %d 条", g_sshow + 1, n);
                    snprintf(cl, sizeof cl, "<a href='act:x:smsclr' class='li'><span class='liv'>%s</span><span class='tic h-off'>" IC_TRASH "</span>清空短信</a>", e2);
                }
                if (S.smk.run) add(sg, sizeof sg, "<div class='card'><div class='srow'>%s</div></div>", esc(e2, sizeof e2, S.smk.step));
                else if (g_clr_bad) add(sg, sizeof sg, "<div class='note warn'>%s。</div>", esc(e2, sizeof e2, S.smk.text));
            }
            put(ctx, "XSMSCLR", cl);
            if (ON("sms.html") && (S.sm[1].have || S.sm[2].have)) {
                add(sg, sizeof sg, "<div class='pad'>"); seg(sg, sizeof sg, 4, L, "smscard", V, g_sshow); add(sg, sizeof sg, "</div>");
                for (int i = 1; i < 3; i++) {
                    const smscard_t *m = &S.sm[i];
                    if (g_sshow >= 0 && g_sshow != i) continue;
                    if (m->have && !m->ok && !strncmp(m->why, "短信服务", strlen("短信服务"))) add(nt, sizeof nt, "<div class='note warn'>卡 %d 的%s。</div>", i + 1, esc(e2, sizeof e2, m->why));
                    else if (m->have && !m->ok && m->why[0]) add(nt, sizeof nt, "<div class='note'>无法读取卡 %d 的短信：%s。</div>", i + 1, esc(e2, sizeof e2, m->why));
                    else if (m->max && m->total >= m->max - 5) add(nt, sizeof nt, "<div class='note warn'>卡 %d 容量 %d 条，已用 %d 条。存满后无法接收新短信，请清理。</div>", i + 1, m->max, m->total);
                }
            }
            if (ON("sms.html") && g_sshow < 0 && d->sms_total > 60) add(nt, sizeof nt, "<div class='note'>仅显示最近 60 条。更多短信请按卡筛选，或使用手机 App 查看。</div>");
            put(ctx, "XSMSSEG", sg);
            put(ctx, "XSMSNOTE", nt);
        }
    }

    /* ---- APN ---- */
    if (ON("apn.html")) {
        static const char *const ml[3] = { "卡 1", "卡 2", "卡 3" };
        static const int mv[3] = { 1, 201, 101 };
        apnseg[0] = apnlist[0] = apnnote[0] = 0;
        seg(apnseg, sizeof apnseg, 3, ml, "apnslot", mv, S.apn_slot);
        if (S.apn == 0) add(apnlist, sizeof apnlist, "<div class='empty'>正在载入</div>");
        else if (S.apn < 0) add(apnlist, sizeof apnlist, "<div class='empty'>无法读取此卡的 APN</div>");
        else {
            add(apnlist, sizeof apnlist, "<a href='act:x:apnauto' class='pick'><span class='dot2%s'></span><span class='dn'>自动</span><span class='di'>%s</span></a>",
                S.apn_mode == 0 ? " on" : "", armed("apnauto", now) ? "再次轻点切换" : S.autop.apn[0] && !(S.apn_slot != 1 && S.apn_mode) ? esc(e1, sizeof e1, S.autop.apn) : "跟随 SIM 卡");
            for (int i = 0; i < S.prof_n; i++) {
                char k[24];
                snprintf(k, sizeof k, "apnuse:%d", i);
                add(apnlist, sizeof apnlist, "<div class='pickw'><a href='act:x:%s' class='pick'><span class='dot2%s'></span><span class='dn'>%s</span><span class='di'>%s</span></a><a href='act:x:%s:%d' class='pe%s'>%s</a></div>",
                    k, S.apn_mode == 1 && !strcmp(S.apn_on, S.prof[i].id) ? " on" : "",
                    esc(e1, sizeof e1, S.prof[i].name[0] ? S.prof[i].name : S.prof[i].apn), armed(k, now) ? "再次轻点切换" : esc(e2, sizeof e2, S.prof[i].apn), g_apndel ? "apnrm" : "apnedit", i, g_apndel ? " del" : "", g_apndel ? "删除" : "编辑");
            }
            if (!g_apndel) add(apnnote, sizeof apnnote, "<a href='act:x:apnadd' class='btn'>添加 APN</a>");
            if (S.apn_slot != 1 && S.prof_n) add(apnnote, sizeof apnnote, "<a href='act:x:apndel' class='btn'>%s</a>", g_apndel ? "完成" : "删除 APN");
        }
    }
    put(ctx, "XAPNNOTE", S.apn_slot == 1 ? "请使用手机打开" : "请使用手机 App 或网页后台");
    put(ctx, "XAPNAT", S.apn_slot == 1 && d->dhcp_ip[0] ? d->dhcp_ip : "");
    put(ctx, "XAPNSEG", apnseg); put(ctx, "XAPNLIST", apnlist); put(ctx, "XAPNADD", ON("apn.html") ? apnnote : "");

    /* ---- keyboard ---- */
    if (ON("input.html")) {
        char tail[290];
        size_t n = strlen(I.val);
        const char *v = I.val;
        if (n > 78) { v += n - 72; while ((*v & 0xC0) == 0x80) v++; }   /* the end stays in view */
        snprintf(tail, sizeof tail, "%s%s", v == I.val ? "" : "…", v);
        wrap(inval, sizeof inval, tail, 18, I.num ? 220 : 262);
        snprintf(inhint, sizeof inhint, "%s", I.bad[0] ? I.bad : I.py[0] ? I.py : I.hint);
        keyboard(kb, sizeof kb);
    }
    put(ctx, "XITITLE", I.title); put(ctx, "XIVAL", inval); put(ctx, "XIHINT", inhint); put(ctx, "XIBAD", I.bad[0] ? "q-bad" : I.py[0] ? "py" : "");
    put(ctx, "XIUNIT", I.num == 2 ? "GB" : ""); put(ctx, "XIKEYS", kb);
    {
        static char cnt[24];
        snprintf(cnt, sizeof cnt, I.num ? "" : "%d/%d", (int)strlen(I.val), I.max);
        put(ctx, "XICOUNT", cnt);
    }

    /* ---- signal finder: the strongest reading of the main modem, once a second ---- */
    if (ON("find.html")) {
        int v = d->modem_n ? dbm(&d->modem[0]) : d->nr_rsrp ? d->nr_rsrp : d->lte_rsrp;
        time_t t = time(NULL);
        if (v < 0 && t != F.at) {
            F.at = t;
            F.cur = v;
            if (!F.n || v > F.best) F.best = v;
            if (!F.n || v < F.worst) F.worst = v;
            if (F.n == FH) { memmove(F.h, F.h + 1, (FH - 1) * sizeof F.h[0]); F.n--; }
            F.h[F.n++] = v;
            F.q = atoi(d->modem_n ? d->modem[0].nr_rsrp ? d->modem[0].nr_snr : d->modem[0].lte_snr : d->nr_rsrp ? d->nr_snr : d->lte_snr);
            if (F.qn == FH) { memmove(F.qh, F.qh + 1, (FH - 1) * sizeof F.qh[0]); F.qn--; }
            F.qh[F.qn++] = F.q;
        }
        find[0] = 0;
        for (int i = 1; i < d->modem_n; i++) {
            int r = dbm(&d->modem[i]);
            char o[320], val[24];
            if (r < 0) snprintf(val, sizeof val, "−%d dBm", -r); else set(val, sizeof val, strstr(d->modem[i].wwan, "connected") && !strstr(d->modem[i].wwan, "dis") ? "暂无读数" : offline_word(d->modem[i].type, r));
            const char *lg, *op = pa_card_oper(d, i, &lg);
            op_html(o, sizeof o, lg, op, 14, 268 - 35 - html_view_text_width_bold_px(pa_card_name(d->modem[i].id), 15) - html_view_text_width_bold_px(val, 14));
            add(find, sizeof find, "<div class='li'><span class='liv'>%s</span><span class='cq k%d'></span>%s<span class='fop'>%s</span></div>", val, i + 1, pa_card_name(d->modem[i].id), o);
        }
        if (!F.n) snprintf(fbest, sizeof fbest, "暂无读数");
        else if (F.cur >= F.best) snprintf(fbest, sizeof fbest, "当前为最佳位置");
        else snprintf(fbest, sizeof fbest, "比最佳位置低 %d dB", F.best - F.cur);
    }
    {
        static char fv[16], fr[56];
        int lv = !F.n ? -1 : level_of(F.cur);
        if (F.n) snprintf(fv, sizeof fv, "−%d", abs(F.cur)); else snprintf(fv, sizeof fv, "--");
        if (F.n) snprintf(fr, sizeof fr, "最佳 −%d · 最差 −%d", abs(F.best), abs(F.worst)); else fr[0] = 0;
        static char fb[500];
        static const int lit[4] = { 1, 3, 4, 5 };
        fb[0] = 0;
        for (int i = 0; i < 5; i++)
            add(fb, sizeof fb, "<span class='b%d%s' style='left:%dpx;height:%dpx'></span>", i, i < (lv < 0 ? 0 : lit[lv]) ? "" : " un", i * 17, 18 + i * 14);
        put(ctx, "XFBARS", fb);
        static char fq[24];
        if (F.qn) snprintf(fq, sizeof fq, "%s%d dB", F.q < 0 ? "−" : "", abs(F.q)); else fq[0] = 0;
        put(ctx, "XFQ", fq);
        put(ctx, "XFVAL", fv); put(ctx, "XFRANGE", fr); put(ctx, "XFLEVEL", lv < 0 ? "-" : LEVEL[lv]);
        put(ctx, "XF1", lv >= 0 ? "on" : ""); put(ctx, "XF2", lv >= 1 ? "on" : ""); put(ctx, "XF3", lv >= 2 ? "on" : ""); put(ctx, "XF4", lv >= 3 ? "on" : "");
    }
    put(ctx, "XFIND", find); put(ctx, "XFBEST", fbest);

    /* ---- Wi-Fi radio ---- */
    if (ON("radio.html")) {
        static char rseg[300], chs[5200], bws[900], pws[900], now_[96];
        static const char *const bl[2] = { "2.4 GHz", "5 GHz" };
        static const int bv[2] = { 2, 5 };
        static const char *const pl[4] = { "低", "中", "高", "最大" };
        static const int pv[4] = { 20, 50, 80, 100 };
        const radio_t *q = &S.rad[g_rband];
        rseg[0] = chs[0] = bws[0] = pws[0] = 0;
        seg(rseg, sizeof rseg, 2, bl, "rband", bv, g_rband ? 5 : 2);
        if (S.radio == 0) add(chs, sizeof chs, "<div class='empty'>正在载入</div>");
        else if (S.radio < 0) add(chs, sizeof chs, "<div class='empty'>无法读取无线局域网设置</div>");
        else {
            char id[24];
            for (int i = 0; i < q->ch_n; i++) {
                char t[12];
                snprintf(id, sizeof id, "channel:%d:%d", g_rband, q->ch[i]);
                if (q->ch[i]) snprintf(t, sizeof t, "%d", q->ch[i]); else snprintf(t, sizeof t, "自动");
                add(chs, sizeof chs, "<a href='act:x:ch:%d' class='chip2%s'><span>%s</span></a>", q->ch[i], q->ch[i] == q->channel ? " on" : armed(id, now) ? " arm" : "", t);
            }
            if (q->w_n >= 2 && q->w_n <= 4) {
                static char wl[4][8];
                const char *wp[4];
                int wv[4];
                for (int i = 0; i < q->w_n; i++) { snprintf(wl[i], sizeof wl[0], "%d", q->w[i]); wp[i] = wl[i]; wv[i] = q->w[i]; }
                seg(bws, sizeof bws, q->w_n, wp, "bw", wv, q->width);
            } else add(bws, sizeof bws, "<div class='sec'>此频段不支持更改带宽</div>");
            if (q->pct >= 0) seg(pws, sizeof pws, 4, pl, "pw", pv, q->pct);
            else add(pws, sizeof pws, "<div class='sec'>无法读取发射功率</div>");
        }
        if (q->pct >= 0) snprintf(now_, sizeof now_, "%d%%", q->pct); else now_[0] = 0;
        put(ctx, "XRSEG", rseg); put(ctx, "XRCH", chs); put(ctx, "XRBW", bws); put(ctx, "XRPW", pws); put(ctx, "XRPCT", now_);
    }

    /* ---- battery protection ---- */
    {
        static char cst[96];
        int h = S.charge_min > 0 ? S.charge_min / 60 : 16;
        if (S.charge == 0) snprintf(cst, sizeof cst, "正在载入");
        else if (S.charge < 0) snprintf(cst, sizeof cst, "无法读取，可能不支持");
        else if (S.charge_off) snprintf(cst, sizeof cst, "已关闭 · 接通电源时充电至 100%%");
        else if (S.charge_hold || d->charge_hold) snprintf(cst, sizeof cst, "电量保持在约 80%%");
        else snprintf(cst, sizeof cst, "充满后继续接通电源 %d 小时，电量降至 80%%", h);
        put(ctx, "XCHGCLASS", S.charge == 1 && !S.charge_off ? "on" : "off");
        put(ctx, "XCHGSTATE", cst);
        put(ctx, "XCHGNOW", S.charge == 1 && (S.charge_hold || d->charge_hold) ? "<a href='act:x:chargenow' class='btn'>充电至 100%</a>" : "");
    }

    /* ---- maintenance ---- */
    {
        static const struct { const char *k, *t; } RS[] = {
            { "online", "网络正常" }, { "offline", "网络中断，正在恢复" }, { "cooldown", "刚完成重连，稍后检测" }, { "limit_reached", "重连次数已达上限，请稍后再试" },
            { "waiting", "等待首次检测" }, { "waiting_cellular", "等待蜂窝网络就绪" }, { "manual_pause", "蜂窝数据已关闭，检测暂停" }, { "clock_unavailable", "等待设备校准时间" },
            { "storage_failed", "设置保存失败" },
        };
        static char rst[96], rbt[64], hrs[2400], mins[700];
        const char *t = "已打开";
        for (size_t i = 0; i < LEN(RS); i++) if (!strcmp(RS[i].k, S.rec_state)) t = RS[i].t;
        snprintf(rst, sizeof rst, "%s", S.rec == 0 ? "正在载入" : S.rec == -2 ? "无法读取后端访问令牌" : S.rec < 0 ? "需更新后端版本" : S.rec_on ? t : "已关闭");
        put(ctx, "XRECCLASS", S.rec == 1 && S.rec_on ? "on" : "off"); put(ctx, "XRECSTATE", rst);
        {
            static char every[32], fails[8];
            if (S.rec_every == 60 || S.rec_every <= 0) snprintf(every, sizeof every, "每分钟");
            else snprintf(every, sizeof every, "每 %d 秒", S.rec_every);
            snprintf(fails, sizeof fails, "%d", S.rec_fails > 0 ? S.rec_fails : 3);
            put(ctx, "XRECEVERY", every); put(ctx, "XRECFAILS", fails);
        }
        put(ctx, "XRECBOOTCLASS", S.rec == 1 && S.rec_boot ? "on" : "off");
        put(ctx, "XRECBOOTSTATE", armed("recboot", now) ? "再次轻点打开" : "6 小时内最多一次");
        snprintf(rbt, sizeof rbt, d->rb_conflict ? "原厂定时重新启动已打开" : D.rb_on ? "每天 %02d:%02d" : "已关闭 · %02d:%02d", D.rb_h, D.rb_m);
        put(ctx, "XRBCLASS", D.rb_on ? "on" : "off"); put(ctx, "XRBSTATE", rbt);
        if (ON("time.html")) {
            hrs[0] = mins[0] = 0;
            for (int i = 0; i < 24; i++) add(hrs, sizeof hrs, "<a href='act:x:rbh:%d' class='chip2 c6%s'><span>%02d</span></a>", i, i == D.rb_h ? " on" : "", i);
            for (int i = 0; i < 60; i += 10) add(mins, sizeof mins, "<a href='act:x:rbm:%d' class='chip2 c6%s'><span>%02d</span></a>", i, i == D.rb_m ? " on" : "", i);
        }
        put(ctx, "XRBHOURS", hrs); put(ctx, "XRBMINS", mins);
    }

    /* ---- cell lock ---- */
    if (ON("cells.html")) {
        static char cell[1800];
        int ln = strpbrk(d->lock_nr, "123456789") != NULL, ll = strpbrk(d->lock_lte, "123456789") != NULL;
        cell[0] = 0;
        add(cell, sizeof cell, "<div class='group'>5G 当前小区</div>");
        if (D.nr_ch && D.nr_band) {
            add(cell, sizeof cell, "<div class='grp'><div class='duo tri'><span class='dc'><span class='ck'>频段</span><span class='cvs'>n%d</span></span><span class='dc'><span class='ck'>频点</span><span class='cvs'>%ld</span></span><span class='dc'><span class='ck'>PCI</span><span class='cvs'>%d</span></span></div><div class='dend'></div></div>", D.nr_band, D.nr_ch, D.nr_pci);
            add(cell, sizeof cell, "<a href='act:x:locknr' class='btn%s'>%s</a>", armed("locknr", now) ? " armed" : "", armed("locknr", now) ? "再次轻点锁定" : ln ? "改为锁定此小区" : "锁定此小区");
        } else add(cell, sizeof cell, "<div class='empty'>当前未连接 5G</div>");
        if (ln) add(cell, sizeof cell, "<div class='note'>已锁定：%s</div>", esc(e1, sizeof e1, d->lock_nr));
        add(cell, sizeof cell, "<div class='group'>4G 当前小区</div>");
        if (D.lte_ch) {
            add(cell, sizeof cell, "<div class='grp'><div class='duo tri'><span class='dc'><span class='ck'>频点</span><span class='cvs'>%ld</span></span><span class='dc'><span class='ck'>PCI</span><span class='cvs'>%d</span></span></div><div class='dend'></div></div>", D.lte_ch, D.lte_pci);
            add(cell, sizeof cell, "<a href='act:x:locklte' class='btn%s'>%s</a>", armed("locklte", now) ? " armed" : "", armed("locklte", now) ? "再次轻点锁定" : ll ? "改为锁定此小区" : "锁定此小区");
        } else add(cell, sizeof cell, "<div class='empty'>当前未连接 4G</div>");
        if (ll) add(cell, sizeof cell, "<div class='note'>已锁定：%s</div>", esc(e1, sizeof e1, d->lock_lte));
        if (ln || ll) add(cell, sizeof cell, "<a href='act:x:unlockcell' class='btn fill'>全部解除锁定</a>");
        put(ctx, "XCELLS", cell);
    }
    put(ctx, "XCELLSTATE", strpbrk(d->lock_nr, "123456789") || strpbrk(d->lock_lte, "123456789") ? "已锁定" : "未锁定");

    /* ---- NAT ---- */
    {
        static const struct { const char *k, *name, *note; } NT[] = {
            { "full_cone", "NAT1", "全锥形，联机最顺畅。" }, { "restricted_cone", "NAT2", "受限锥形，联机通常正常。" },
            { "port_restricted_cone", "NAT3", "端口受限，可能无法与 NAT4 设备联机。" }, { "symmetric", "NAT4", "对称形，联机常失败。" },
            { "open", "公网地址", "公网地址，无限制。" }, { "firewalled", "公网地址", "公网地址，外来连接被过滤。" },
            { "no_nat", "公网地址", "公网地址。" }, { "udp_blocked", "UDP 不可用", "UDP 可能被拦截，或检测服务器无法连接。" },
        };
        static char nd[48];
        const char *name = S.nat == 1 ? "无法判断" : S.nat < 0 ? "检测失败" : "未检测", *note = S.nat == 1 ? "网络不稳定或服务器无响应，请重新检测。" : "轻点下方按钮开始检测。";
        for (size_t i = 0; S.nat == 1 && i < LEN(NT); i++) if (!strcmp(NT[i].k, S.nat_type)) { name = NT[i].name; note = NT[i].note; }
        if (S.nat == 1 && S.nat_dev > 0) snprintf(nd, sizeof nd, "NAT%d", S.nat_dev); else snprintf(nd, sizeof nd, "-");
        put(ctx, "XNAT", name); put(ctx, "XNATNOTE", note); put(ctx, "XNATDEV", nd);
    }

    /* ---- speed test ---- */
    {
        static char spseg[700];
        static const char *const ml[4] = { "全部", "卡 1", "卡 2", "卡 3" };
        static const int mv[4] = { -1, 0, 1, 2 };
        static const struct { const char *c, *n; } AT[] = { { "HKG", "香港" }, { "SIN", "新加坡" }, { "NRT", "东京" }, { "HND", "东京" }, { "KIX", "大阪" }, { "ICN", "首尔" }, { "TPE", "台北" }, { "KHH", "高雄" }, { "MFM", "澳门" }, { "BKK", "曼谷" }, { "KUL", "吉隆坡" }, { "MNL", "马尼拉" }, { "CGK", "雅加达" },
            { "SGN", "胡志明市" }, { "HAN", "河内" }, { "SYD", "悉尼" }, { "LAX", "洛杉矶" }, { "SJC", "圣何塞" }, { "SEA", "西雅图" }, { "EWR", "纽约" }, { "IAD", "华盛顿" }, { "ORD", "芝加哥" }, { "DFW", "达拉斯" }, { "LHR", "伦敦" }, { "FRA", "法兰克福" }, { "AMS", "阿姆斯特丹" }, { "CDG", "巴黎" }, { "DXB", "迪拜" } };
        const devs_t *v = &S.dv;
        int run = sp_running(), bad = !strcmp(v->kind, "speed") && !strcmp(v->state, "failed"), upl = !strcmp(v->stage, "up"), done = !run && !bad && v->sp_at > 0;
        double big = run && !strcmp(v->stage, "ping") ? v->ping : run && upl ? v->up_ : v->down;
        char t[40], city[40];
#define MBPS(to, x) do { if ((x) >= 100) snprintf(to, sizeof to, "%.0f", (double)(x)); else if ((x) > 0) snprintf(to, sizeof to, "%.1f", (double)(x)); else snprintf(to, sizeof to, "--"); } while (0)
        spseg[0] = 0;
        if (ON("speed.html")) seg(spseg, sizeof spseg, 4, ml, "spline", mv, g_sp_line);
        put(ctx, "XSPSEG", spseg);
        {
            static char srv[500];
            static const char *const sl[2] = { "Cloudflare", "全球网测" };
            static const int sv[2] = { 0, 1 };
            srv[0] = 0;
            if (ON("speed.html")) seg(srv, sizeof srv, 2, sl, "spsrv", sv, g_sp_srv);
            put(ctx, "XSPSRV", srv);
            put(ctx, "XSPSRVT", g_sp_srv ? "适用于境内 SIM 卡：选择本省、本运营商节点" : "适用于境外 SIM 卡：节点位于境外，境内 SIM 卡结果偏低");
        }
        MBPS(spd, big);
        put(ctx, "XSPD", spd);
        put(ctx, "XSPUNIT", run && !strcmp(v->stage, "ping") ? "ms" : "Mbps");
        put(ctx, "XSPKIND", !run ? "下载速度" : !strcmp(v->stage, "ping") ? "延迟" : upl ? "上传速度" : "下载速度");
        snprintf(spdst, sizeof spdst, "%.150s", run ? (v->step[0] ? v->step : "正在准备") : bad ? v->err : done ? "测速完成" : "未检测");
        if (done && v->used > 0) { size_t n = strlen(spdst); snprintf(spdst + n, sizeof spdst - n, "%s%s，消耗 %.0f MB", v->sp_line[0] ? "，" : "", v->sp_line, v->used / 1048576); }
        put(ctx, "XSPDST", spdst);
        put(ctx, "XSPDBTN", run ? "停止" : done ? "重新测速" : "开始");
        static char spp[8], spa[40], spb[40], spc[40], spj[40], spn[60];
        snprintf(spp, sizeof spp, "%d", run ? v->pct : done ? 100 : 0);
        MBPS(t, v->down); snprintf(spa, sizeof spa, "%s%s", t, v->down > 0 ? " Mbps" : "");
        MBPS(t, v->up_);  snprintf(spb, sizeof spb, "%s%s", t, v->up_ > 0 ? " Mbps" : "");
        if (v->ping > 0) { snprintf(spc, sizeof spc, "%.0f ms", v->ping); snprintf(spj, sizeof spj, "%.0f ms", v->jitter); } else { snprintf(spc, sizeof spc, "--"); snprintf(spj, sizeof spj, "--"); }
        set(city, sizeof city, v->colo[0] ? v->colo : "--");
        for (size_t i = 0; i < LEN(AT); i++) if (!strcmp(AT[i].c, v->colo)) set(city, sizeof city, AT[i].n);
        snprintf(spn, sizeof spn, "%s", v->node[0] ? v->node : city);
        put(ctx, "XSPPCT", spp); put(ctx, "XSPDOWN", spa); put(ctx, "XSPUP", spb); put(ctx, "XSPPING", spc); put(ctx, "XSPJIT", spj); put(ctx, "XSPNODE", spn);
        put(ctx, "XSPLITE", g_sp_lite ? "最多消耗 60 MB，高速网络下结果偏低" : "已关闭，最多消耗 240 MB"); put(ctx, "XSPLITECLASS", g_sp_lite ? "on" : "off");
#undef MBPS
    }
    /* ---- where the traffic comes out; upkeep; the log; the masts ---- */
    {
        static char big[200], sub_[240], rows_[2400], rb[160], st[60], lg[9000], ms[9000];
        const devs_t *v = &S.dv;
        int run = dv_running() && !strcmp(v->kind, "exit");
        char a1[200], b1[200];
        big[0] = sub_[0] = rows_[0] = lg[0] = ms[0] = 0;
        if (ON("exit.html")) {
            int fs = strlen(v->ex.ip) > 15 ? 18 : 30;
            snprintf(big, sizeof big, "<span class='v' style='font-size:%dpx'>%s</span>", fs, v->ex.ip[0] ? strlen(v->ex.ip) > 15 ? wrap(a1, sizeof a1, v->ex.ip, 18, 270) : v->ex.ip : run ? "正在查询" : "--");
            if (!v->ex.ip[0]) set(sub_, sizeof sub_, run ? "" : v->have < 0 ? "设备服务未运行" : !strcmp(v->kind, "exit") && !strcmp(v->state, "failed") ? v->err : "");
            else snprintf(sub_, sizeof sub_, "%s%s%s<br>%s %s", v->ex.country, v->ex.city[0] ? " " : "", esc(a1, sizeof a1, v->ex.city), v->ex.asn, esc(b1, sizeof b1, v->ex.org));
            for (int i = 0; i < v->ex.n; i++) {
                int m = v->ex.to[i].ms;
                add(rows_, sizeof rows_, "<div class='li'><span class='liv'>%s</span><span class='lamp %s'></span>%s</div>",
                    m == -2 ? "…" : m < 0 ? "不可用" : (snprintf(b1, sizeof b1, "%d ms", m), b1), m == -2 ? "" : m < 0 || m >= 250 ? "lr" : m >= 100 ? "ly" : "lg", esc(a1, sizeof a1, v->ex.to[i].name));
            }
            if (!v->ex.n) add(rows_, sizeof rows_, "<div class='li'>轻点下方按钮开始</div>");
        }
        put(ctx, "XEXIP", big); put(ctx, "XEXWHO", sub_); put(ctx, "XEXROWS", rows_);
        put(ctx, "XEXBTN", run ? "正在检测" : "重新检测");
        {
            int r = dv_running() && !strcmp(v->kind, "redial"), f = !strcmp(v->kind, "redial") && !strcmp(v->state, "failed");
            snprintf(rb, sizeof rb, "%s", r ? v->step : f ? v->err : "");
            put(ctx, "XRDBTN", r ? "正在重新拨号" : armed("redial", now) ? "将断网约 15 秒，再次轻点确认" : "重新拨号 5G");
            put(ctx, "XRDCLS", armed("redial", now) ? "armed" : "");
            put(ctx, "XRDNOTE", rb[0] ? rb : "适用于信号停滞或网速异常。漫游时将重新选择运营商。");
            r = dv_running() && !strcmp(v->kind, "routes"); f = !strcmp(v->kind, "routes") && !strcmp(v->state, "failed");
            put(ctx, "XRTBTN", r ? "正在修复" : armed("routes", now) ? "将短暂断网，再次轻点确认" : "修复上网线路");
            put(ctx, "XRTCLS", armed("routes", now) ? "armed" : "");
            put(ctx, "XRTNOTE", f ? v->err : "适用于换卡后无法上网。");
            put(ctx, "XFCBTN", armed("factory", now) ? "再次轻点恢复原厂界面" : "恢复原厂界面");
            put(ctx, "XFCCLS", armed("factory", now) ? "armed" : "");
        }
        snprintf(st, sizeof st, v->share ? "http://%.20s:%d/api/status" : "已关闭", d->dhcp_ip[0] ? d->dhcp_ip : "192.168.0.1", v->share_port);
        put(ctx, "XSHARE", st); put(ctx, "XSHARECLASS", v->share ? "on" : "off");
        put(ctx, "XSSH", v->ssh < 0 ? "系统未提供" : v->ssh ? "已打开，同一无线局域网内可登录" : "已关闭"); put(ctx, "XSSHCLASS", v->ssh > 0 ? "on" : "off");
        put(ctx, "XCONFBAD", v->conf_bad ? "<div class='note q-bad'>/data/topflow_ui/config.json 有误，当前使用更改前的设置。</div>" : "");
        {
            static const char *const PL[3] = { "关闭", "重新拨号 5G", "切换节点" };
            static const int PV[3] = { 0, 1, 2 };
            static char ps[600];
            ps[0] = 0;
            seg(ps, sizeof ps, 3, PL, "press", PV, v->press);
            put(ctx, "XPRESSSEG", ps);
            put(ctx, "XPRESS", v->press == 2 ? "熄屏时双击，切换到最快节点" : v->press ? "熄屏时双击，重新拨号 5G" : "熄屏时双击，不执行操作");
        }
        put(ctx, "XADB", v->adb < 0 ? "当前未运行" : v->adb ? "已打开，可通过 USB 连接电脑" : "已关闭，重新启动后自动打开"); put(ctx, "XADBCLASS", v->adb > 0 ? "on" : "off");
        {
            static const char *const FW[] = { "可能移除 TopFlow", "自动更新和手动更新均停用", "部分未生效，稍后自动重试", "正在安装系统更新，请勿断电" };
            static char fo[500];
            fo[0] = 0;
            if (v->fota >= 0) snprintf(fo, sizeof fo, "<div class='rows'><a href='act:x:fota' class='row'><span class='lab'>阻止系统更新<span class='st'>%s</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a></div><div class='note'>系统更新由中兴提供。TopFlow 更新不受影响。</div>", FW[v->fota], v->fota == 1 || v->fota == 2 ? "on" : "off");
            put(ctx, "XFOTA", fo);
        }
        if (ON("log.html")) {
            int last = -1;
            if (S.lg.have == 1) for (int i = 0; i < S.lg.n; i++) {
                time_t t = (time_t)S.lg.e[i].t;
                struct tm tm;
                localtime_r(&t, &tm);
                if (tm.tm_yday != last) { add(lg, sizeof lg, "%s<div class='group'>%d 月 %d 日</div><div class='grp'>", last < 0 ? "" : "</div>", tm.tm_mon + 1, tm.tm_mday); last = tm.tm_yday; }
                add(lg, sizeof lg, "<div class='lgr'><span class='lgt'>%02d:%02d</span>%s</div>", tm.tm_hour, tm.tm_min, wrap(a1, sizeof a1, S.lg.e[i].text, 14, 226));
            }
            if (last >= 0) add(lg, sizeof lg, "</div><a href='act:x:clear:log' class='btn %s'>%s</a>", armed("clear:log", now) ? "armed" : "", armed("clear:log", now) ? "再次轻点清除" : "清除记录");
            else add(lg, sizeof lg, "<div class='blank'><b>%s</b>记录断网、过热、流量不足、换卡和重新拨号。</div>", S.lg.have < 0 ? "设备服务未运行" : S.lg.have ? "暂无记录" : "正在载入");
        }
        put(ctx, "XLOG", lg);
    }
    if (ON("screen.html")) {
        static const char *const LL[6] = { "经典", "夜空", "极光", "晚霞", "石墨", "我的" };
        static const int LV[6] = { 0, 1, 2, 3, 4, 9 };
        static const char *const CL[3] = { "清透", "适中", "着色" };
        static const int CV[3] = { 80, 50, 15 };
        static char ls[1200], cs[600];
        int lk = look_now(), c = clear_now();
        ls[0] = cs[0] = 0;
        seg(ls, sizeof ls, has_own() || lk == 9 ? 6 : 5, LL, "look", LV, lk);
        seg(cs, sizeof cs, 3, CL, "gclear", CV, c >= 65 ? 80 : c >= 30 ? 50 : 15);
        put(ctx, "XLOOKSEG", ls); put(ctx, "XCLEARSEG", cs);
        put(ctx, "XLOOKST", lk ? "玻璃" : "经典");
        put(ctx, "XLOOKNOTE", lk ? "半透明卡片，透出壁纸。" : "选择壁纸后自动切换为玻璃风格。");
        put(ctx, "XCLEARCLS", lk ? "" : "hide");
    }
    /* ---- 网络数据 ---- */
    if (st_key(file)) {
        static char wait[200];
        static char html[sizeof S.st.html + 6000];
        if (S.st.have == 1 && !strcmp(S.st.page, st_key(file))) {
            const char *p = S.st.html, *q;
            size_t n = 0;
            char mk[200], cq[40];
            while ((q = strstr(p, "[[op"))) {          /* where linkd names a card, its colour and its carrier's mark */
                int c = q[4] - '0';
                if (c < 0 || c > 2 || strncmp(q + 5, "]]", 2)) c = -1;
                const char *lg = NULL;
                if (c >= 0) (void)pa_card_oper(d, c, &lg);
                if (lg) oper_logo_html(mk, sizeof mk, lg, 50); else mk[0] = 0;
                if (c >= 0) snprintf(cq, sizeof cq, "<span class='cq k%d'></span>", c + 1); else cq[0] = 0;
                {                                        /* always "colour, 卡 N, mark", as on the pages drawn here */
                    const char *nm = q + (c >= 0 ? 7 : 4);
                    int w = c >= 0 && !strncmp(nm, "卡 ", 4) && nm[4] >= '1' && nm[4] <= '3' ? 5 : 0;
                    n += (size_t)snprintf(html + n, sizeof html - n, "%.*s%s%.*s%s", (int)(q - p), p, cq, w, nm, mk);
                    p = nm + w;
                }
                if (n >= sizeof html) { n = sizeof html - 1; break; }
            }
            snprintf(html + n, sizeof html - n, "%s", p);
            put(ctx, "XST", html);
        }
        else {
            snprintf(wait, sizeof wait, "<div class='blank'><b>%s</b>%s</div>", S.st.have < 0 && !strcmp(S.st.page, st_key(file)) ? "设备服务未运行" : "正在载入", S.st.have < 0 && !strcmp(S.st.page, st_key(file)) ? "请稍后查看。" : "");
            put(ctx, "XST", wait);
        }
    }
    /* ---- the proxy ---- */
    {
        static char top[700], nodes[26000], pick_[24], subs[2600], pair[200], pur[3200], pv[500], pst[40], pdev[500];
        const proxy_t *x = &S.px;
        int m = !strcmp(x->mode, "global"), busy_ = x->state == 1 || x->job[0];
        char n1[100], n2[220], r1[20], r2[20];
        top[0] = nodes[0] = subs[0] = pair[0] = pur[0] = pv[0] = pdev[0] = 0;
        set(pst, sizeof pst, x->have < 0 ? "" : x->state == 2 ? x->dead ? "节点无法连接" : "已打开" : x->state == 3 ? "已断开" : x->state == 1 ? "正在打开" : "已关闭");
        put(ctx, "XPXST", pst);
        put(ctx, "XSPLIT", x->have != 1 ? "" : x->on && m ? "临时全部使用节点" : x->rules ? "按目的地" : x->share ? "多卡均衡" : "不分流");
        if (ON("proxy.html")) {
            int ms = -1;
            for (int i = 0; i < x->n; i++) if (!strcmp(x->node[i].name, x->now)) ms = x->node[i].ms;
            if (x->have < 0) add(top, sizeof top, "<div class='blank'><b>设备服务未运行</b>正在自动重新启动，请稍候。</div>");
            else if (x->state == 2) {
                fit_bold(n1, sizeof n1, x->now[0] ? no_emoji(n2, sizeof n2, x->now) : "尚未选定节点", 24, 280);
                fmt_rate(r1, sizeof r1, x->down); fmt_rate(r2, sizeof r2, x->up);
                add(top, sizeof top, "<div class='big'><span class='k'>%s</span><span class='v pxn'>%s</span><span class='s mut'><span class='r'>%d 个连接</span>↓ %s　↑ %s</span></div>",
                    x->dead ? "<span class='q-bad'>节点无法连接</span>" : !strcmp(x->chosen, "自动") ? ms > 0 ? (snprintf(n2, sizeof n2, "自动选择的节点，%d ms", ms), n2) : "自动选择的节点" : ms > 0 ? (snprintf(n2, sizeof n2, "当前节点，%d ms", ms), n2) : "当前节点", esc(n2 + 110, 110, n1), x->conns, r1, r2);
            } else if (x->state == 3) add(top, sizeof top, "<div class='card'><div class='srow q-bad'>代理中断，正在重新启动</div><div class='sec msg'>%s%s</div></div>", x->shut ? x->kill ? "断线保护已打开，设备暂时无法上网。" : "严格模式已打开，设备暂时无法上网。" : "当前直连，未经代理。", esc(n2, sizeof n2, x->err));
            else if (x->state == 1) add(top, sizeof top, "<div class='card'><div class='srow'>%s</div></div>", x->step[0] ? x->step : "正在打开");
            else if (x->err[0]) add(top, sizeof top, "<div class='card'><div class='srow q-bad'>未打开</div><div class='sec msg'>%s</div></div>", esc(n2, sizeof n2, x->err));
        }
        put(ctx, "XPXTOP", top);
        put(ctx, "XPXCLASS", x->on ? "on" : "off");
        put(ctx, "XPXSUB", !x->installed && x->have == 1 ? "未安装 mihomo" : x->state == 1 ? "正在打开" : x->on ? m ? "国内和国外均使用节点" : x->rules ? "仅分流中指定节点的流量使用代理" : "国内直连，其他使用代理" : x->nsub ? "已关闭，流量直连" : "请先填写订阅链接");
        put(ctx, "XPXKILL", x->kill ? "代理中断时断网，防止明文传输" : "已关闭，代理中断时直连"); put(ctx, "XPXKILLCLASS", x->kill ? "on" : "off");
        snprintf(pick_, sizeof pick_, "%s", x->state == 2 && x->total ? (snprintf(r1, sizeof r1, "%d 个", x->total), r1) : ""); put(ctx, "XPXN", pick_);
        if (ON("nodes.html")) {
#define T(...) add(nodes, sizeof nodes, __VA_ARGS__)
            if (x->state != 2) T("<div class='blank'><b>代理未打开</b>打开后显示全部节点。</div>");
            else {
                T("<div class='grp'><a href='act:x:px:auto' class='pick'><span class='dot2%s'></span><span class='dn'>自动</span><span class='di'>自动选择最快节点，中断后自动切换</span></a>", !strcmp(x->chosen, "自动") ? " on" : "");
                for (int i = 0; i < x->n; i++) {
                    int ms = x->node[i].ms;
                    fit_bold(n1, sizeof n1, no_emoji(n2, sizeof n2, x->node[i].name), 15, 226);
                    T("<a href='act:x:px:node:%d' class='pick'><span class='dot2%s'></span><span class='dn'>%s</span><span class='di'><span class='lamp %s'></span>%s，%s</span></a>", i, !strcmp(x->chosen, x->node[i].name) ? " on" : "", esc(n2, sizeof n2, n1),
                      ms < 0 ? "" : !ms || ms >= 600 ? "lr" : ms >= 250 ? "ly" : "lg", ms < 0 ? "未检测" : !ms ? "无法连接" : (snprintf(r1, sizeof r1, "%d ms", ms), r1), x->node[i].type);
                }
                T("</div>");
                if (x->total > x->n) T("<div class='note'>仅显示 %d 个，共 %d 个。</div>", x->n, x->total);
            }
#undef T
        }
        put(ctx, "XPXNODES", nodes);
        put(ctx, "XPXTEST", x->state != 2 ? "" : !strcmp(x->job, "test") ? "正在测试" : "<a href='act:x:px:test'>测试延迟</a>");
        if (ON("subs.html")) {
            if (x->pair[0]) {
                if (strcmp(x->pair, g_qr_text)) { set(g_qr_text, sizeof g_qr_text, x->pair); (void)qr_encode(&g_qr, x->pair); }
                snprintf(pair, sizeof pair, "%s", wrap(n2, sizeof n2, x->pair, 13, 270));
            } else { g_qr.size = 0; g_qr_text[0] = 0; }
            if (x->nsub) add(subs, sizeof subs, "<div class='group'>已添加</div><div class='grp'>");
            for (int i = 0; i < x->nsub; i++) {
                char k[24];
                snprintf(k, sizeof k, "px:del:%d", i);
                if (x->sub[i].count > 0) snprintf(r1, sizeof r1, "%d 个节点", x->sub[i].count); else r1[0] = 0;
                fit_bold(n1, sizeof n1, x->sub[i].name, 15, 150);
                add(subs, sizeof subs, "<a href='act:x:%s' class='li'><span class='liv act2'>%s</span><span class='lit'>%s</span></a>", k, armed(k, now) ? "再次轻点" : "删除", esc(n2, sizeof n2, n1));
                (void)r1;
            }
            if (x->nsub) add(subs, sizeof subs, "</div>");
            if (x->nsub && x->state == 2) add(subs, sizeof subs, "<a href='act:x:px:update' class='btn'>%s</a>%s", !strcmp(x->job, "update") ? "正在更新" : "更新订阅", x->jerr[0] ? (snprintf(n2, sizeof n2, "<div class='note q-bad'>%.180s</div>", x->jerr), n2) : "");
        }
        put(ctx, "XPXPAIR", pair); put(ctx, "XPXSUBS", subs);
        if (ON("purity.html")) {
            int run = !strcmp(x->job, "check");
            if (run) add(pv, sizeof pv, "<span class='v'>检测中</span><span class='s mut'>%s</span>", x->step);
            else if (x->checked > 0) add(pv, sizeof pv, "<span class='v %s'>%d</span><span class='s mut'>%s。%s</span>", x->score >= 75 ? "lv3" : x->score >= 50 ? "lv1" : "lv0", x->score, x->score >= 75 ? "可信" : x->score >= 50 ? "一般" : x->score >= 25 ? "有风险" : "高危", x->leak ? "部分流量绕过代理，见下方标红项" : x->state == 2 ? "检测代理出口" : "未使用代理，检测运营商出口");
            else add(pv, sizeof pv, "<span class='v'>--</span><span class='s mut'>%s</span>", esc(n2, sizeof n2, x->jerr));
            if (x->items) add(pur, sizeof pur, "<div class='grp'>");
            for (int i = 0; i < x->items; i++) add(pur, sizeof pur, "<div class='prow'><span class='prk'>%s</span><span class='prv'>%s%s</span></div>", x->item[i].k, x->item[i].l == 3 ? "" : x->item[i].l == 2 ? "<span class='lamp lr'></span>" : x->item[i].l == 1 ? "<span class='lamp ly'></span>" : "<span class='lamp lg'></span>", esc(n2, sizeof n2, x->item[i].v));
            if (x->items) add(pur, sizeof pur, "</div>");
        }
        put(ctx, "XPUV", pv); put(ctx, "XPUR", pur); put(ctx, "XPUB", !strcmp(x->job, "check") ? "正在检测" : "重新检测");
        {
            static char eg[12000], lim[1200], lim2[1200];
            const char *pin = px_pin(g_mac);
            int line = lan_line(g_mac), dn = lan_lim(g_mac, 0), upl = lan_lim(g_mac, 1);
            char ev[380], lv[80], mk[3][260];
            for (int i = 0; i < 3; i++) {
                int k = snprintf(mk[i], sizeof mk[i], "<span class='cq k%d'></span>", i + 1);
                const char *lg;
                (void)pa_card_oper(d, i, &lg);
                if (lg) oper_logo_html(mk[i] + k, sizeof mk[i] - (size_t)k, lg, 50);
            }
            eg[0] = lim[0] = lim2[0] = 0;
            if (line >= 0) snprintf(ev, sizeof ev, "<span class='wk'>%s</span>卡 %d%s", mk[line], line + 1, lan_ok(g_mac, 0) ? "" : "（未连接）");
            else if (pin) { fit_bold(n1, sizeof n1, no_emoji(n2, sizeof n2, pin), 13, 150); snprintf(ev, sizeof ev, "节点 %s", esc(n2, sizeof n2, n1)); }
            else if (px_direct(g_mac)) snprintf(ev, sizeof ev, "默认");
            else snprintf(ev, sizeof ev, "跟随分流");
            if (!dn && !upl) snprintf(lv, sizeof lv, "不限");
            else if (dn && upl) snprintf(lv, sizeof lv, "下 %d / 上 %d Mbps", dn, upl);
            else snprintf(lv, sizeof lv, "%s %d Mbps", dn ? "下载" : "上传", dn ? dn : upl);
            if (ON("device.html")) add(pdev, sizeof pdev, "<div class='grp'><a href='act:sub:egress.html' class='li'><span class='liv'>%s" CHEV "</span>出口</a><a href='act:sub:limit.html' class='li'><span class='liv'>%s" CHEV "</span>限速</a></div>", ev, lv);
            if (ON("proxy.html") || ON("pxout.html")) {
                static char po[3600];
                static char ov[340];
                char us[60], in[60];
                ov[0] = 0;
                po[0] = 0;
                if (x->have == 1 && x->outnow == 3) snprintf(ov, sizeof ov, "多张卡"); else if (x->have == 1 && x->outnow >= 0) snprintf(ov, sizeof ov, "<span class='wk'>%s</span>卡 %d", mk[x->outnow], x->outnow + 1); else if (x->have == 1) snprintf(ov, sizeof ov, "未连接");
                if (x->usual == 3) snprintf(us, sizeof us, "由多张卡分担流量"); else if (x->usual >= 0) snprintf(us, sizeof us, "当前为卡 %d", x->usual + 1); else snprintf(us, sizeof us, "当前未连接");
#define PO(act, on, t, d) add(po, sizeof po, "<a href='act:x:px:%s' class='pick'><span class='dot2%s'></span><span class='dn'>%s</span><span class='di'>%s</span></a>", act, (on) ? " on" : "", t, d)
                if (x->have != 1) add(po, sizeof po, "<div class='blank'><b>%s</b></div>", x->have < 0 ? "设备服务未运行" : "正在载入");
                else for (int r = 0; r < (x->nvia ? 2 : 1); r++) {          /* the card; then the one for when it is down */
                    int cur = r ? x->nvia > 1 ? x->via[1] : -1 : x->nvia ? x->via[0] : -1;
                    add(po, sizeof po, "%s<div class='grp'>", r ? "<div class='group'>此卡未连接时</div>" : "");
                    PO(r ? "alt:-1" : "out:-1", cur < 0, "默认", us);
                    for (int i = 0; i < 3; i++) if (!r || i != x->via[0]) {
                        char a2[8], t2[300];
                        snprintf(a2, sizeof a2, "%s:%d", r ? "alt" : "out", i); snprintf(t2, sizeof t2, "%s卡 %d", mk[i], i + 1);
                        PO(a2, cur == i, t2, !x->outup[i] ? !r && cur == i && x->outnow == 3 ? "未连接，暂由多张卡分担" : !r && cur == i && x->outnow >= 0 ? (snprintf(in, sizeof in, "未连接，暂用卡 %d", x->outnow + 1), in) : "未连接" : i ? "已连接" : "主卡");
                    }
                    add(po, sizeof po, "</div>");
                }
#undef PO
                put(ctx, "XPXOUT", ov); put(ctx, "XPXOUTS", po);
            } else { put(ctx, "XPXOUT", ""); put(ctx, "XPXOUTS", ""); }
            if (ON("egress.html")) {
                int def = line < 0 && !pin && !px_direct(g_mac);
#define PK(act, on, t, d) add(eg, sizeof eg, "<a href='act:x:eg:%s' class='pick'><span class='dot2%s'></span><span class='dn'>%s</span><span class='di'>%s</span></a>", act, (on) ? " on" : "", t, d)
                fit_bold(n1, sizeof n1, client_name(g_mac)[0] ? client_name(g_mac) : g_mac, 13, 280);
                add(eg, sizeof eg, "<div class='group'>%s</div><div class='grp'>", !client_name(g_mac)[0] && g_ename[0] ? g_ename : esc(n2, sizeof n2, n1));
                PK("def", def, "跟随分流", x->rules ? "当前按目的地分流" : x->share ? "多卡均衡" : x->on ? "未分流，跟随代理" : "未分流，与其他设备相同");
                PK("direct", line < 0 && px_direct(g_mac), "默认", "不受分流和代理控制");
                add(eg, sizeof eg, "</div><div class='group'>仅使用一张卡</div><div class='grp'>");
                for (int i = 0; i < 3; i++) {
                    char a2[8], t2[300];
                    snprintf(a2, sizeof a2, "sim:%d", i); snprintf(t2, sizeof t2, "%s卡 %d", mk[i], i + 1);
                    PK(a2, line == i, t2, line == i && !lan_ok(g_mac, 0) ? x->strict ? "未连接，已断网" : "未连接，跟随分流" : i ? "已连接" : "主卡");
                }
                add(eg, sizeof eg, "</div><div class='group'>固定使用一个节点</div>");
                if (x->state != 2 || !x->on) add(eg, sizeof eg, "<div class='note'>代理打开后可选择节点。</div>");
                else {
                    add(eg, sizeof eg, "<div class='grp'>");
                    for (int i = 0; i < x->n; i++) {
                        char a2[16];
                        int ms = x->node[i].ms;
                        snprintf(a2, sizeof a2, "node:%d", i);
                        fit_bold(n1, sizeof n1, no_emoji(n2, sizeof n2, x->node[i].name), 15, 226);
                        esc(n2, sizeof n2, n1);
                        PK(a2, line < 0 && pin && !strcmp(pin, x->node[i].name), n2, ms < 0 ? "未检测" : !ms ? "无法连接" : (snprintf(r1, sizeof r1, "%d ms", ms), r1));
                    }
                    add(eg, sizeof eg, "</div>");
                }
#undef PK
            }
            if (ON("limit.html")) {
                static const char *const L[6] = { "不限", "1", "5", "10", "20", "50" };
                static const int VL[6] = { 0, 1, 5, 10, 20, 50 };
                seg(lim, sizeof lim, 6, L, "lim:d", VL, dn);
                seg(lim2, sizeof lim2, 6, L, "lim:u", VL, upl);
            }
            put(ctx, "XEGLIST", eg);
            put(ctx, "XEGNOTE", x->strict ? "指定 SIM 卡后不经代理，仅使用 IPv4。该卡未连接时断网。" : "指定 SIM 卡后不经代理，无断线保护，仅使用 IPv4。该卡未连接时跟随分流。");
            put(ctx, "XLIMD", lim); put(ctx, "XLIMU", lim2);
            put(ctx, "XLIMNOTE", !x->tc && x->lan == 1 ? "<div class='note q-bad'>系统缺少 tc，无法限速。</div>" : (dn || upl) && !lan_ok(g_mac, 1) ? "<div class='note'>该设备未连接，连接后生效。</div>" : "");
            scene_load();
            put(ctx, "XNIGHT", SC.night ? "on" : "off");
        }
        put(ctx, "XDPX", pdev);
        (void)busy_;
    }
#undef ON
}

int pa_press(void) { return S.dv.have == 1 ? S.dv.press : 0; }
int pa_next_node(void)
{
    if (S.px.have != 1 || S.px.state != 2 || S.px.job[0]) return 0;
    px_do("/proxy/next", "", "{}");
    return 1;
}
int pa_redial(void)
{
    if (S.dv.have != 1 || dv_running()) return 0;
    dv_do("/dev/redial", "", "{}");
    return 1;
}
