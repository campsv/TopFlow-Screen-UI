/* SPDX-License-Identifier: MIT
 * The three mobile links (5G, 4G1, 4G2), bonding, choosing a network by hand and the APN of cards 2 and 3 (with modnet.c), text messages while roaming on SA,
 * the monthly plan and the speed test. Everything goes through the vendor's own services; after each step
 * the result is read back, and a step that costs the connection is taken back. */
#define _GNU_SOURCE
#include "dev.h"
#include "stats.h"
#include "cfg.h"
#include "esim.h"
#include "life.h"
#include "modnet.h"
#include "net.h"
#include "sms.h"
#include "qmi.h"
#include "probe.h"
#include "speed.h"
#include "jsint.h"
#include <arpa/inet.h>
#include <errno.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <math.h>

#define DATAD 9460
#define N 3
static const char *const ID[N] = { "5G", "4G1", "4G2" };
static const char *const NAME[N] = { "卡 1", "卡 2", "卡 3" };      /* what people read */
static const char *const IFACE[N] = { "zte_mwan2", "zte_mwan4", "zte_mwan3" };  /* the vendor's numbers run the other way */
#define NETS 24
typedef struct { char plmn[8], name[48], rat[6], sub[4]; int state; } net_t;             /* state as in 3GPP: 1 free, 2 in use, 3 forbidden */

static struct {                 /* kept on the device */
    int off[N];
    int guard;                  /* no SA while roaming */
    char guard_old[20];         /* the network mode to go back to when home again */
    char sms_old[20];           /* ... after receiving messages; also after a restart in between */
    long sms_until;             /* wall clock */
    long long plan, used_add, used_from;        /* bytes; used_add counts from the vendor's counter used_from */
    long guest_off;             /* when the guest Wi-Fi goes off by itself today */
    char fan_old[100];          /* the fan curve from before the fan was turned off: "40:0,50:76" */
    int fota;                   /* 1: ZTE's own system updates are kept away. On unless turned off here */
    int plan_on, plan_ratio, day;               /* day: when the month starts, 0 not set here */
    int data_off;               /* the mobile data switch: every card's data off, the cards themselves stay as they are */
    char tune_kind[4], tune_old[160];   /* a band we locked: "sa", "nsa" or "lte", and the bands to go back to */
    int tune_band;
    int cut[N];                 /* the whole card off: its radio too, as the vendor's own switch does */
    char pick_plmn[8], pick_rat[6];     /* the network picked by hand, to go back to after a search */
    char card[17];              /* which card was in slot 1 last: a hash of its number */
    struct { char card[17], id[32]; } apn1[8];  /* the APN of card 1 set by hand, for each card; the last one used first */
} C;

enum { J_NONE, J_LINE, J_AGG, J_SCAN, J_PICK, J_SMS, J_SPEED, J_EXIT, J_REDIAL, J_ROUTES, J_TUNE, J_CARD, J_APN };
static const char *const KIND[] = { "", "line", "agg", "scan", "pick", "sms", "speed", "exit", "redial", "routes", "tune", "card", "apn" };
enum { S_NONE, S_RUNNING, S_DONE, S_FAILED };
static const char *const STATE[] = { "", "running", "done", "failed" };
typedef struct {
    int id, kind, state, pct, line, on, stop, srv, sched;      /* line: -1 all of them. srv: 1 全球网测. sched: the daily test */
    char step[96], err[200], plmn[8], rat[6], sub[4], name[48], apn[12];     /* apn: which one, empty the automatic one */
} job_t;

static struct {
    struct { net_t net[NETS]; int nets, manual; time_t scanned; } sel[N];       /* the networks found with each card. manual: -1 unknown */
    time_t sp_at;
    int sp_line;
    speed_t sp;
    struct { char ip[48], country[8], city[48], asn[16], org[64]; time_t at; int n; struct { char name[24], host[64]; int ms; } to[8]; } ex;
} V;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static job_t J;
static int g_ids, g_paused, g_look;
static char g_conf[256], g_home[200];
extern char **environ;

/* ------------------------------------------------ small things */

static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
static long up(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static int quick(void)
{
#ifdef LINK_TEST
    return getenv("LINK_QUICK") != NULL;
#else
    return 0;
#endif
}
static int secs(int s) { return quick() ? 1 : s; }
static void beat(void) { nap(quick() ? 40 : 1500); }

static void step(int pct, const char *s)
{
    pthread_mutex_lock(&mu);
    snprintf(J.step, sizeof J.step, "%s", s);
    J.pct = pct;
    pthread_mutex_unlock(&mu);
}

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

static void clean(char *o, size_t cap, const char *s)   /* one line of valid UTF-8, cut between characters */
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
    o[n] = 0;
}

static void save(void)
{
    char tmp[270];
    FILE *f;
    snprintf(tmp, sizeof tmp, "%s.new", g_conf);
    if (!(f = fopen(tmp, "we"))) return;
    fprintf(f, "off=%d%d%d\ncut=%d%d%d\npick=%s,%s\ndata_off=%d\ntune=%s,%d,%s\nguard=%d\nguard_old=%s\nsms_old=%s\nsms_until=%ld\nplan=%lld\nplan_on=%d\nplan_ratio=%d\nused_add=%lld\nused_from=%lld\nday=%d\nguest_off=%ld\nfan_old=%s\nfota=%d\n",
            C.off[0], C.off[1], C.off[2], C.cut[0], C.cut[1], C.cut[2], C.pick_plmn, C.pick_rat, C.data_off, C.tune_kind, C.tune_band, C.tune_old, C.guard, C.guard_old, C.sms_old, C.sms_until, C.plan, C.plan_on, C.plan_ratio, C.used_add, C.used_from, C.day, C.guest_off, C.fan_old, C.fota);
    if (C.card[0]) fprintf(f, "card=%s\n", C.card);
    for (size_t i = 0; i < sizeof C.apn1 / sizeof C.apn1[0]; i++) if (C.apn1[i].card[0]) fprintf(f, "apn1=%s,%s\n", C.apn1[i].card, C.apn1[i].id);
    if (fflush(f) || fsync(fileno(f)) || fclose(f)) { unlink(tmp); return; }
    if (rename(tmp, g_conf)) unlink(tmp);
}

static int mode_ok(const char *m) { return m[0] && strspn(m, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == strlen(m); }

static void load(void)
{
    char l[700];
    FILE *f = fopen(g_conf, "re");
    int had_cut = 0;
    size_t n1 = 0;
    C.plan_ratio = 80;
    C.fota = 1;
    while (f && fgets(l, sizeof l, f)) {
        char *v = strchr(l, '=');
        if (!v) continue;
        *v++ = 0;
        v[strcspn(v, "\r\n")] = 0;
        if (!strcmp(l, "off")) for (int i = 0; i < N && v[i]; i++) C.off[i] = v[i] == '1';
        else if (!strcmp(l, "cut")) { had_cut = 1; for (int i = 0; i < N && v[i]; i++) C.cut[i] = v[i] == '1'; }
        else if (!strcmp(l, "pick")) {
            char a[8] = "", b[6] = "";
            if (sscanf(v, "%7[0-9],%5[0-9A-Za-z_]", a, b) == 2 && strlen(a) >= 5) { memcpy(C.pick_plmn, a, sizeof a); memcpy(C.pick_rat, b, sizeof b); }
        }
        else if (!strcmp(l, "card") && strlen(v) == 16 && strspn(v, "0123456789abcdef") == 16) memcpy(C.card, v, 17);
        else if (!strcmp(l, "apn1")) {
            char a[17] = "", b[32] = "";
            if (n1 < sizeof C.apn1 / sizeof C.apn1[0] && sscanf(v, "%16[0-9a-f],%31[0-9A-Za-z_.-]", a, b) == 2 && strlen(a) == 16) { memcpy(C.apn1[n1].card, a, sizeof a); memcpy(C.apn1[n1++].id, b, sizeof b); }
        }
        else if (!strcmp(l, "data_off")) C.data_off = v[0] == '1';
        else if (!strcmp(l, "tune")) {
            char k[4] = "";
            int b = 0, n = 0;
            if (sscanf(v, "%3[a-z],%d,%n", k, &b, &n) == 2 && n && (!strcmp(k, "sa") || !strcmp(k, "nsa") || !strcmp(k, "lte")) && b > 0 && strspn(v + n, "0123456789,") == strlen(v + n) && strlen(v + n) < sizeof C.tune_old) {
                snprintf(C.tune_kind, sizeof C.tune_kind, "%s", k); C.tune_band = b; snprintf(C.tune_old, sizeof C.tune_old, "%s", v + n);
            }
        }
        else if (!strcmp(l, "guard")) C.guard = v[0] == '1';
        else if (!strcmp(l, "guard_old") && mode_ok(v)) snprintf(C.guard_old, sizeof C.guard_old, "%.19s", v);
        else if (!strcmp(l, "sms_old") && mode_ok(v)) snprintf(C.sms_old, sizeof C.sms_old, "%.19s", v);
        else if (!strcmp(l, "sms_until")) C.sms_until = atol(v);
        else if (!strcmp(l, "plan")) C.plan = atoll(v);
        else if (!strcmp(l, "plan_on")) C.plan_on = v[0] == '1';
        else if (!strcmp(l, "plan_ratio")) C.plan_ratio = atoi(v) > 0 && atoi(v) <= 100 ? atoi(v) : 80;
        else if (!strcmp(l, "used_add")) C.used_add = atoll(v);
        else if (!strcmp(l, "used_from")) C.used_from = atoll(v);
        else if (!strcmp(l, "guest_off")) C.guest_off = atol(v);
        else if (!strcmp(l, "fota")) C.fota = v[0] != '0';
        else if (!strcmp(l, "fan_old") && strspn(v, "0123456789:,") == strlen(v)) snprintf(C.fan_old, sizeof C.fan_old, "%.99s", v);
        else if (!strcmp(l, "day")) C.day = atoi(v) >= 1 && atoi(v) <= 31 ? atoi(v) : 0;
    }
    if (f) fclose(f);
    if (!had_cut) for (int i = 1; i < N; i++) C.cut[i] = C.off[i];        /* 7.3 and 7.4 turned a 4G card's radio off with it */
    if (C.cut[0] && C.cut[1] && C.cut[2]) C.cut[0] = 0;
    if ((C.off[0] || C.cut[0]) && (C.off[1] || C.cut[1]) && (C.off[2] || C.cut[2])) { for (int i = 0; i < N; i++) if (!C.cut[i]) { C.off[i] = 0; break; } }
}

static int usable(int i) { return !C.off[i] && !C.cut[i]; }    /* the card is on and its data too */

/* ------------------------------------------------ the vendor's services */

/* The answer's "result", to be freed with its owner in *own. NULL: the call failed. */
static cJSON *ubus(cJSON **own, const char *service, const char *method, const char *args)
{
    size_t cap = 65536;
    char body[700], *b = malloc(cap);
    cJSON *r = NULL;

    *own = NULL;
    if (!b) return NULL;
    snprintf(body, sizeof body, "{\"service\":\"%s\",\"method\":\"%s\",\"args\":%s}", service, method, args);
    if (local_http(DATAD, "POST", "/ubus/call", NULL, body, b, cap, 15000) == 200 && (*own = cJSON_Parse(b))) {
        r = cJSON_GetObjectItem(*own, "result");
        if (!r) r = *own;
    }
    explicit_bzero(b, cap);
    free(b);
    return r;
}
static int call(const char *service, const char *method, const char *args)
{
    cJSON *own;
    int ok = ubus(&own, service, method, args) != NULL;
    cJSON_Delete(own);
    return ok;
}
static void text(cJSON *o, const char *k, char *out, size_t cap)
{
    cJSON *v = cJSON_GetObjectItem(o, k);
    out[0] = 0;
    if (cJSON_IsString(v)) snprintf(out, cap, "%s", v->valuestring);
    else if (cJSON_IsNumber(v)) snprintf(out, cap, "%.0f", v->valuedouble);
}
static long long number(cJSON *o, const char *k)
{
    char t[40];
    text(o, k, t, sizeof t);
    return t[0] ? atoll(t) : -1;
}

static int link_up(int i)       /* 1 up, 0 down, -1 unknown */
{
    char s[60];
    cJSON *own, *r, *v;
    int up_ = -1;
    snprintf(s, sizeof s, "network.interface.%s", IFACE[i]);
    r = ubus(&own, s, "status", "{}");
    v = cJSON_GetObjectItem(r, "up");
    if (cJSON_IsBool(v)) up_ = cJSON_IsTrue(v) || cJSON_IsTrue(cJSON_GetObjectItem(r, "pending"));
    cJSON_Delete(own);
    return up_;
}
static int bonded(void);
int dev_line_usable(int i) { return i >= 0 && i < N && usable(i) && !C.data_off; }
int dev_data_off(void) { return C.data_off; }
int dev_bonded_now(void) { return bonded(); }
int dev_line_ifname(int i, char *out, size_t cap)   /* the line's IPv4 device when it is up: 0 */
{
    char s[60];
    cJSON *own, *r;
    int ok = 0;
    out[0] = 0;
    if (i < 0 || i >= N) return -1;
    snprintf(s, sizeof s, "network.interface.%s", IFACE[i]);
    r = ubus(&own, s, "status", "{}");
    if (cJSON_IsTrue(cJSON_GetObjectItem(r, "up"))) {
        cJSON *d = cJSON_GetObjectItem(r, "l3_device");
        if (cJSON_IsString(d) && d->valuestring[0] && strlen(d->valuestring) < cap && strspn(d->valuestring, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == strlen(d->valuestring)) { snprintf(out, cap, "%s", d->valuestring); ok = 1; }
    }
    cJSON_Delete(own);
    return ok ? 0 : -1;
}
static void link_set(int i, int on)
{
    char s[60];
    snprintf(s, sizeof s, "network.interface.%s", IFACE[i]);
    (void)call(s, on ? "up" : "down", "{}");
    snprintf(s, sizeof s, "network.interface.%s_6", IFACE[i]);
    (void)call(s, on ? "up" : "down", "{}");
}

/* A 4G card is shut off for good like the vendor's pages do it: its module's radio goes off (AT+CFUN=4), so the vendor's
 * own dialling cannot bring the line back. Asked on the module's spare modem port, as the eSIM check does. */
static const char *const MODEM[N] = { NULL, "V3E2WorkModemttyUSB", "V3E1WorkModemttyUSB" };
static int modem_at_for(int i, const char *cmd, char *out, size_t cap, int s)     /* 1 OK, 0 an error, -1 no port or no answer */
{
    out[0] = 0;
    if (i <= 0 || i >= N || !MODEM[i]) return -1;
#ifdef LINK_TEST
    if (getenv("LINK_DIR")) {           /* the test's modules: a file per module holds its CFUN */
        char f[2100], v[8] = "1";
        FILE *h;
        snprintf(f, sizeof f, "%s/cfun%d", getenv("LINK_DIR"), i);
        if (!strncmp(cmd, "AT+CFUN=", 8)) { if ((h = fopen(f, "we"))) { fprintf(h, "%c\n", cmd[8]); fclose(h); } }        /* and the card hears of it */
        if (strcmp(cmd, "AT+CFUN?")) {
            char q[2000], *w = q;
            for (const char *c = cmd; *c && w < q + sizeof q - 4; c++) w += snprintf(w, 4, isalnum((unsigned char)*c) ? "%c" : "%%%02X", (unsigned char)*c);
            snprintf(f, sizeof f, "/m%d/at?%s", i, q);
            if (local_http(DATAD, "GET", f, NULL, NULL, out, cap, s * 1000) != 200) { out[0] = 0; return -1; }
            return strstr(out, "\nOK") ? 1 : strstr(out, "ERROR") ? 0 : -1;
        }
        if ((h = fopen(f, "re"))) { if (!fgets(v, sizeof v, h)) v[0] = '1'; fclose(h); }
        snprintf(out, cap, "\r\n+CFUN: %c\r\n\r\nOK\r\n", v[0]);
        return 1;
    }
#endif
    return modem_at_port(MODEM[i], cmd, out, cap, s);
}
static int modem_at(int i, const char *cmd, char *out, size_t cap) { return modem_at_for(i, cmd, out, cap, 15); }
static int radio_on(int i)      /* 1 on, 0 off, -1 unknown (the 5G card is never asked) */
{
    char o[200];
    const char *p;
    if (modem_at(i, "AT+CFUN?", o, sizeof o) != 1 || !(p = strstr(o, "+CFUN:"))) return -1;
    return atoi(p + 6) == 1;
}
static int radio_set(int i, int on)
{
    char o[200];
    if (!MODEM[i]) return 0;
    return modem_at(i, on ? "AT+CFUN=1" : "AT+CFUN=4", o, sizeof o) == 1 ? 0 : -1;
}

/* The 5G card's radio: the modem's own low power mode, the same the redial uses. */
static int radio5g(int on)      /* 0 done, -1 not */
{
    qmi_t d;
    int e = -1;
    if (qmi_open(&d, QMI_DMS)) return -1;
    for (int i = 0; i < 6 && e; i++) { (void)dms_set_mode(&d, on ? 0 : 1); if (i) beat(); e = dms_mode(&d) != (on ? 0 : 1); }
    qmi_close(&d);
    return e ? -1 : 0;
}
static int radio5g_on(void)     /* 1 on, 0 low power, -1 unknown */
{
    qmi_t d;
    int m;
    if (qmi_open(&d, QMI_DMS)) return -1;
    m = dms_mode(&d);
    qmi_close(&d);
    return m < 0 ? -1 : m == 0;
}
static int card_radio(int i, int on) { return i ? radio_set(i, on) : radio5g(on); }
static int card_radio_on(int i) { return i ? radio_on(i) : radio5g_on(); }

static int bonded(void)         /* 1 the three links are bonded, 0 not, -1 unknown */
{
    cJSON *own, *r = ubus(&own, "uci", "get", "{\"config\":\"zwrt_router\",\"section\":\"network\",\"option\":\"opms_wan_mode\"}");
    char m[24];
    text(r, "value", m, sizeof m);
    cJSON_Delete(own);
    if (!m[0]) {
        char l[200];
        FILE *f = fopen("/etc/config/zwrt_router", "re");
        while (f && fgets(l, sizeof l, f)) if (strstr(l, "opms_wan_mode")) snprintf(m, sizeof m, "%s", strstr(l, "SMULTIWAN") ? "SMULTIWAN" : "other");
        if (f) fclose(f);
    }
    return !strcmp(m, "SMULTIWAN") ? 1 : m[0] ? 0 : -1;
}

/* a vendor script, waited for until it is through: cut short it leaves the routes half done */
static int script(const char *path, const char *arg, int max_s)
{
    char *argv[] = { (char *)path, (char *)arg, NULL };
    posix_spawn_file_actions_t fa;
    pid_t pid;
    int st = 0, e;
    long until = up() + max_s;
#ifdef LINK_TEST
    if (getenv("LINK_MWAN3")) argv[0] = getenv("LINK_MWAN3");
#endif
    posix_spawn_file_actions_init(&fa);
    for (int i = 0; i < 3; i++) posix_spawn_file_actions_addopen(&fa, i, "/dev/null", O_RDWR, 0);
    e = posix_spawn(&pid, argv[0], &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    if (e) return -1;
    for (;;) {
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        if (r < 0 && errno != EINTR) return -1;
        if (up() > until) { kill(pid, SIGKILL); (void)waitpid(pid, &st, 0); return -1; }
        nap(quick() ? 10 : 200);
    }
}
static void routes_again(void) { (void)script("/etc/init.d/mwan3", "restart", 120); }

/* does anything on the internet answer? */
static int online(void)
{
    static const struct { const char *ip; int port; } TRY[] = { { "223.5.5.5", 53 }, { "1.1.1.1", 443 }, { "119.29.29.29", 53 }, { "8.8.8.8", 53 } };
    struct pollfd p[4];
    int n = 0, ok = 0;
    long until = up() + 4;
#ifdef LINK_TEST
    if (getenv("LINK_QMI_DIR")) { cJSON *own, *r = ubus(&own, "test", "online", "{}"); ok = cJSON_IsTrue(cJSON_GetObjectItem(r, "online")); cJSON_Delete(own); return ok; }
#endif
    for (size_t i = 0; i < 4; i++) {
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)TRY[i].port) };
        int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0) continue;
        inet_pton(AF_INET, TRY[i].ip, &a.sin_addr);
        if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) { close(fd); continue; }
        p[n++] = (struct pollfd){ fd, POLLOUT, 0 };
    }
    while (n && !ok && up() < until && poll(p, (nfds_t)n, 1000) >= 0)
        for (int i = 0; i < n; i++) if (p[i].revents) {
            int e = 0;
            socklen_t l = sizeof e;
            if (!getsockopt(p[i].fd, SOL_SOCKET, SO_ERROR, &e, &l) && !e) ok = 1;
            close(p[i].fd);
            p[i--] = p[--n];
        }
    while (n) close(p[--n].fd);
    return ok;
}
static int online_within(int s)
{
    long until = up() + secs(s);
    do { if (online()) return 1; beat(); } while (up() < until);
    return 0;
}

/* ------------------------------------------------ links and bonding */

static int agg_set(int on)
{
    if (on) {
        if (!call("zwrt_router.api", "router_set_wan_mode", "{\"opms_wan_mode\":\"SMULTIWAN\",\"wan_ippass_device_type\":\"\",\"wan_ippass_device_mac\":\"\"}")) return 0;
        (void)script("/etc/init.d/mwan3", "stop", 60);
        return 1;
    }
    if (!call("zwrt_router.api", "router_stop_agg_mode", "{\"agg_mode_switch\":0}")) return 0;
    if (!call("zwrt_router.api", "router_set_wan_mode", "{\"opms_wan_mode\":\"MULTIWAN\",\"wan_ippass_device_type\":\"\",\"wan_ippass_device_mac\":\"\"}")) return 0;
    routes_again();
    return 1;
}

/* Waits for the internet; helps along with fresh routes and, at last, a fresh 5G link. */
static int settle(int pct)
{
    step(pct, "正在确认网络连接");
    if (online_within(25)) return 1;
    step(pct + 10, "连接未恢复，正在修复线路");
    if (bonded() != 1) routes_again();
    if (online_within(25)) return 1;
    for (int i = 0; i < N; i++) if (usable(i) && !C.data_off) link_set(i, 1);
    return online_within(25);
}

static void keep(int i, int off) { pthread_mutex_lock(&mu); C.off[i] = off; save(); pthread_mutex_unlock(&mu); }
static void keep_cut(int i, int cut) { pthread_mutex_lock(&mu); C.cut[i] = cut; save(); pthread_mutex_unlock(&mu); }
static void mark(int i, int whole, int v) { if (whole) keep_cut(i, v); else keep(i, v); }

/* Takes a card's data away, keeping the others online: whole 1 for the whole card, 0 its data only. */
static int drop(int line, int whole)
{
    int left = 0, had, was = online();
    for (int i = 0; i < N; i++) left += i != line && usable(i);
    had = bonded() == 1;
    if (had && left < 2) {      /* bonding one link with itself only adds the detour over the vendor's server, which that card may not reach */
        step(20, "仅剩一张 SIM 卡，正在关闭聚合");
        if (!agg_set(0)) return fail("聚合关闭失败，%s 未关闭", NAME[line]);
        if (was && !settle(40)) {
            step(80, "网络不可用，正在恢复");
            (void)agg_set(1);
            return fail("关闭聚合后网络不可用，已恢复原设置，%s 未关闭", NAME[line]);
        }
    }
    step(55, "正在断开数据");
    mark(line, whole, 1);
    link_set(line, 0);
    for (int k = 0; k < 8 && link_up(line) == 1; k++) beat();
    if (link_up(line) == 1) { mark(line, whole, 0); return fail("设备拒绝该设置，%s 仍为打开状态", NAME[line]); }
    if (was && !settle(65)) {
        step(90, "网络不可用，正在恢复");
        mark(line, whole, 0);
        link_set(line, 1);
        if (had && left < 2) (void)agg_set(1);
        return fail("关闭 %s 后网络不可用，已重新打开。请检查另一张卡的漫游和 APN", NAME[line]);
    }
    return 0;
}

/* Brings a card's data back once the card and its data are both on. */
static int lift(int line)
{
    if (C.data_off || !usable(line)) return 0;     /* waits for the mobile data switch, or for the other switch */
    if (!line) { char b[2000]; (void)local_http(DATAD, "POST", "/control", NULL, "{\"action\":\"cellular.connect\",\"params\":{}}", b, sizeof b, 40000); }
    link_set(line, 1);
    for (long until = up() + secs(MODEM[line] ? 60 : 30); up() < until && link_up(line) != 1; ) beat();
    if (link_up(line) == 0) return fail("%s 已打开，但未连接。请检查 SIM 卡是否插好", NAME[line]);
    return 0;
}

/* The data switch of one card: the card stays registered, as with the vendor's "数据" switch. */
static int do_line(const job_t *j)
{
    int left = 0;
    for (int i = 0; i < N; i++) left += i != j->line && usable(i);
    if (!j->on && C.off[j->line]) return 0;
    if (!j->on && !left && usable(j->line)) return fail("至少保留一张 SIM 卡联网");
    step(10, j->on ? "正在打开数据" : "正在关闭数据");
    if (j->on) {
        keep(j->line, 0);
        if (C.cut[j->line]) return fail("%s 已关闭，打开后数据自动恢复", NAME[j->line]);
        return lift(j->line);
    }
    if (C.cut[j->line]) { keep(j->line, 1); return 0; }
    return drop(j->line, 0);
}

/* The whole card: its data and its radio, so it leaves the network as the vendor's own switch does. */
static int do_card(const job_t *j)
{
    int left = 0, r;
    for (int i = 0; i < N; i++) left += i != j->line && usable(i);
    if (j->on) {
        step(10, "正在打开此卡");
        keep_cut(j->line, 0);
        if (card_radio_on(j->line) != 1) {
            step(25, "正在打开射频，等待搜索网络");
            if (card_radio(j->line, 1)) { keep_cut(j->line, 1); return fail("%s 模块无响应，未打开", NAME[j->line]); }
            for (long until = up() + secs(j->line ? 20 : 25); up() < until; ) beat();
        }
        step(60, C.off[j->line] ? "号码已启用，蜂窝数据仍为关闭状态" : "正在连接数据");
        return lift(j->line);
    }
    if (!left) return fail("至少保留一张 SIM 卡联网");
    if (esim_busy_on(j->line)) return fail("正在操作 eSIM，请稍后再试");
    step(10, "正在关闭 SIM 卡");
    if (C.cut[j->line]) {
        if (card_radio_on(j->line) == 1 && card_radio(j->line, 0)) return fail("%s 模块无响应，射频仍为打开状态", NAME[j->line]);
        return 0;
    }
    if (!C.off[j->line]) { if ((r = drop(j->line, 1))) return r; }
    else { keep_cut(j->line, 1); link_set(j->line, 0); }
    step(80, "正在关闭射频");
    if (card_radio(j->line, 0)) {
        life_note("%s 模块无响应，仅断开数据", NAME[j->line]);
        return fail("%s 数据已断开，但模块无响应，射频可能仍为打开状态。稍后自动重试", NAME[j->line]);
    }
    return 0;
}

static int do_agg(const job_t *j)
{
    int was = online(), on = 0;
    for (int i = 0; i < N; i++) on += usable(i);
    if (j->on && on < 2) return fail("聚合至少需要两张 SIM 卡，请先打开已关闭的卡");
    step(15, j->on ? "正在打开聚合" : "正在关闭聚合");
    if (!agg_set(j->on)) return fail("设备拒绝该设置，未作更改");
    if (was && !settle(50)) {
        step(90, "网络不可用，正在恢复");
        (void)agg_set(!j->on);
        return fail(j->on ? "打开聚合后网络不可用，已关闭" : "关闭聚合后网络不可用，已重新打开。请检查卡 1 的漫游和 APN");
    }
    return 0;
}

/* ------------------------------------------------ the vendor's network service */

/* zte_topsw_nwinfo reads card 1's signal, searches and registers. It can crash, and after a few times procd leaves it off: seen
 * on the device on 12-24, card 1 online all the while. zwrt-datad then goes on giving the last values as if they were new. So:
 * look whether its interface is there; if not, start it again, three times at most because card 1 loses a few seconds with each,
 * take the readings from the modem itself, and touch nothing on card 1 that needs a reading to be judged. */
static int g_nw = -1;                   /* 1 there, 0 gone, -1 not known */
static int g_own4;                      /* cards 2 and 3 are read by us */
static nas_sig_t g_sig;                 /* the modem's own reading while it is gone. mu */
__attribute__((unused)) static int sh_code(const char *sh)      /* what it ends with, -1 when it does not */
{
    char *argv[] = { "/bin/sh", "-c", (char *)sh, NULL };
    posix_spawn_file_actions_t fa;
    pid_t pid;
    int e, st = 0;
    posix_spawn_file_actions_init(&fa);
    for (int i = 0; i < 3; i++) posix_spawn_file_actions_addopen(&fa, i, "/dev/null", O_RDWR, 0);
    e = posix_spawn(&pid, argv[0], &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    if (e) return -1;
    while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int reaches(int i);
static int nw_there(void)
{
    int r;
#ifdef LINK_TEST
    cJSON *own, *q = ubus(&own, "test", "nw", "{}");
    r = !q ? -1 : cJSON_IsFalse(cJSON_GetObjectItem(q, "nw")) ? 0 : 1;
    cJSON_Delete(own);
#else
    r = sh_code("ubus -t 4 list zwrt_zte_mdm.api | grep -q . || exit 2; ubus -t 4 list zte_nwinfo_api | grep -q . || exit 3");
    r = !r ? 1 : r == 3 ? 0 : -1;       /* another one of the vendor's has to be there, else the bus is what fails */
#endif
    return r;
}
static void nw_script(const char *what)
{
#ifndef LINK_TEST
    char s[400];
    snprintf(s, sizeof s, "TOPFLOW_UI_DIR='%s' sh '%s/scripts/nwinfo.sh' %s", g_home, g_home, what);
    (void)sh_code(s);
#else
    (void)what;
#endif
}
static void nw_start(void)             /* without its questions to the two 4G modules: an answer of 256 bytes or more is what crashes it */
{
#ifdef LINK_TEST
    (void)call("test", "nwstart", "{}");
#else
    nw_script("fix");
#endif
}
static int msim_off(void)               /* 1 it leaves the 4G modules alone, so nobody but us reads cards 2 and 3 */
{
    char v[8];
    cJSON *own, *r = ubus(&own, "uci", "get", "{\"config\":\"zwrt_zte_nwinfo\",\"section\":\"default_msim_feature\",\"option\":\"msim_feature_enable\"}");
    text(r, "value", v, sizeof v);
    cJSON_Delete(own);
    return !strcmp(v, "0");
}

static double num_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : cJSON_IsString(v) ? atof(v->valuestring) : 0; }

/* Cards 2 and 3: what the vendor's service asks its modules, into a buffer that is large enough. KEY=value or KEY:value, a comma
 * or the end of the line in between. */
static void field(const char *o, const char *key, char *out, size_t cap)
{
    size_t l = strlen(key), n = 0;
    out[0] = 0;
    for (const char *p = o; (p = strstr(p, key)); p += l) {
        const char *v = p + l;
        if (p != o && (isalnum((unsigned char)p[-1]) || p[-1] == '_')) continue;
        while (*v == ' ' || *v == '"') v++;
        if (*v != '=' && *v != ':') continue;
        for (v++; *v == ' ' || *v == '"'; v++) { }
        while (*v && !strchr(",;\"\r\n", *v) && n + 1 < cap) out[n++] = *v++;
        while (n && out[n - 1] == ' ') n--;
        out[n] = 0;
        return;
    }
}
typedef struct { long at; char type[16], op[56], plmn[8], roam[16], bw[12]; int band, rsrp, rsrq, rssi, bars, pci; double snr; long long cid, freq; } mnet_t;
static mnet_t g_net4[N];                /* mu */
static long g_asked;                    /* when somebody last wanted to see it */
static int net4_read(int i, mnet_t *m)
{
    char o[2048], v[64];
    const char *b;
    memset(m, 0, sizeof *m);
    if (modem_at_for(i, "AT+ZGETMNWINFO=mdm_1_nwinfo", o, sizeof o, 6) != 1) return 0;     /* the number only comes back as Slot: the port decides which card it is */
    field(o, "NT", m->type, sizeof m->type); field(o, "NP", m->op, sizeof m->op); field(o, "PLMN", m->plmn, sizeof m->plmn); field(o, "ROAM", m->roam, sizeof m->roam); field(o, "BW", m->bw, sizeof m->bw);
    field(o, "BAND", v, sizeof v); for (b = v; *b && !isdigit((unsigned char)*b); b++) { } m->band = atoi(b);
    field(o, "RSRP", v, sizeof v); m->rsrp = atoi(v); if (m->rsrp >= 0 || m->rsrp <= -150) m->rsrp = 0;
    field(o, "RSRQ", v, sizeof v); m->rsrq = atoi(v);
    field(o, "RSSI", v, sizeof v); m->rssi = atoi(v);
    field(o, "SNR", v, sizeof v); m->snr = atof(v);
    field(o, "SIGBAR", v, sizeof v); m->bars = atoi(v);
    field(o, "PCI", v, sizeof v); m->pci = atoi(v);
    field(o, "CI", v, sizeof v); m->cid = atoll(v);
    field(o, "FREQ", v, sizeof v); m->freq = atoll(v);
    if (!m->type[0]) return 0;
    m->at = up();
    return 1;
}
/* The same from the module's web server, without the cell: while the eSIM has the port, or the port does not answer */
static int net4_web(int i, mnet_t *m)
{
    cJSON *o = module_ask(i, "multi_data=1&cmd=network_type,signalbar,lte_rsrp,lte_rsrq,lte_rssi,lte_snr,simcard_roam,wan_active_band,network_provider,rmcc,rmnc", 5000);
    char v[40], c[8];
    const char *b;
    memset(m, 0, sizeof *m);
    text(o, "network_type", m->type, sizeof m->type); text(o, "network_provider", m->op, sizeof m->op); text(o, "simcard_roam", m->roam, sizeof m->roam);
    text(o, "rmcc", c, sizeof c); text(o, "rmnc", v, sizeof v);
    if (strlen(c) == 3 && v[0]) snprintf(m->plmn, sizeof m->plmn, "%s%s%.3s", c, v[1] ? "" : "0", v);
    text(o, "wan_active_band", v, sizeof v); for (b = v; *b && !isdigit((unsigned char)*b); b++) { } m->band = atoi(b);
    m->rsrp = (int)num_of(o, "lte_rsrp"); if (m->rsrp >= 0 || m->rsrp <= -150) m->rsrp = 0;
    m->rsrq = (int)num_of(o, "lte_rsrq"); m->rssi = (int)num_of(o, "lte_rssi"); m->snr = num_of(o, "lte_snr"); m->bars = (int)num_of(o, "signalbar");
    cJSON_Delete(o);
    if (!m->type[0]) return 0;
    m->at = up();
    return 1;
}
static void *reader(void *a)            /* the readings we have to take ourselves. A thread of its own: a module that searches answers late */
{
    long next = 0;
    int msim = 0, k = 0;
    (void)a;
    nw_script("adopt");
    for (;; k++) {
        if (k % 12 == 0) msim = msim_off();
        if (g_nw == 0) {
            qmi_t q;
            nas_sig_t s;
            memset(&s, 0, sizeof s);
            if (!C.cut[0] && !esim_busy() && !qmi_open(&q, QMI_NAS)) { if (nas_signal(&q, &s)) memset(&s, 0, sizeof s); qmi_close(&q); }
            pthread_mutex_lock(&mu);
            g_sig = s;
            pthread_mutex_unlock(&mu);
        }
        if (quick() || up() >= next || up() - g_asked < 10) {
            next = up() + 15;
            for (int i = 1; i < N; i++) {
                mnet_t m;
                int ok = 0;
                if (g_nw && !msim) { g_net4[i].at = 0; continue; }     /* the state has it */
                if (C.cut[i]) continue;
                ok = (!esim_busy_on(i) && net4_read(i, &m)) || net4_web(i, &m);
                pthread_mutex_lock(&mu);
                if (ok) g_net4[i] = m;
                pthread_mutex_unlock(&mu);
            }
            __atomic_store_n(&g_own4, g_nw == 0 || msim, __ATOMIC_SEQ_CST);
        }
        nap(quick() ? 150 : 5000);
    }
    return NULL;
}
/* What replaces the state's "net" of a card, in the same words. NULL: the state is right. */
static cJSON *net_own(int i)
{
    cJSON *o;
    char b[24];
    if (!i) {
        nas_sig_t s;
        if (g_nw) return NULL;
        pthread_mutex_lock(&mu); s = g_sig; pthread_mutex_unlock(&mu);
        o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "nr_rsrp", s.nr); cJSON_AddNumberToObject(o, "lte_rsrp", s.lte);
        cJSON_AddNumberToObject(o, "nr_rsrq", s.nr_rsrq); cJSON_AddNumberToObject(o, "lte_rsrq", s.lte_rsrq);
        snprintf(b, sizeof b, "%.1f", s.nr_snr); cJSON_AddStringToObject(o, "nr_snr", s.nr ? b : "");
        snprintf(b, sizeof b, "%.1f", s.lte_snr); cJSON_AddStringToObject(o, "lte_snr", s.lte ? b : "");
        if (s.nr || s.lte) cJSON_AddStringToObject(o, "type", !s.nr ? "LTE" : s.lte ? "NSA" : "SA");
        if (s.nr_band) { snprintf(b, sizeof b, "n%d", s.nr_band); cJSON_AddStringToObject(o, "nr_band", b); }
        if (s.lte_band) { snprintf(b, sizeof b, "LTE BAND %d", s.lte_band); cJSON_AddStringToObject(o, "band", b); }
        cJSON_AddNumberToObject(o, "nr_pci", 0); cJSON_AddNumberToObject(o, "lte_pci", 0);     /* the cell is not read, and the old one may be left */
        return o;
    } else {
        mnet_t m;
        if (!__atomic_load_n(&g_own4, __ATOMIC_SEQ_CST)) return NULL;
        pthread_mutex_lock(&mu); m = g_net4[i]; pthread_mutex_unlock(&mu);
        if (!m.at || up() - m.at > 90) memset(&m, 0, sizeof m);
        o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "type", m.type); cJSON_AddStringToObject(o, "operator", m.op); cJSON_AddStringToObject(o, "plmn", m.plmn);
        cJSON_AddStringToObject(o, "roaming", m.roam); cJSON_AddStringToObject(o, "bandwidth", m.bw);
        if (m.band) snprintf(b, sizeof b, "LTE BAND %d", m.band); else b[0] = 0;
        cJSON_AddStringToObject(o, "band", b);
        cJSON_AddNumberToObject(o, "lte_rsrp", m.rsrp); cJSON_AddNumberToObject(o, "lte_rsrq", m.rsrq); cJSON_AddNumberToObject(o, "lte_rssi", m.rssi);
        snprintf(b, sizeof b, "%.1f", m.snr); cJSON_AddStringToObject(o, "lte_snr", m.rsrp ? b : "");
        cJSON_AddNumberToObject(o, "bars", m.bars); cJSON_AddNumberToObject(o, "lte_pci", m.pci); cJSON_AddNumberToObject(o, "cell_id", (double)m.cid); cJSON_AddNumberToObject(o, "channel", (double)m.freq);
        return o;
    }
}
static void put_over(cJSON *net, const cJSON *own)
{
    if (!cJSON_IsObject(net)) return;
    for (const cJSON *x = own->child; x; x = x->next) {
        cJSON_DeleteItemFromObjectCaseSensitive(net, x->string);
        cJSON_AddItemToObject(net, x->string, cJSON_Duplicate(x, 1));
    }
}
void dev_state_fix(cJSON *state)        /* zwrt-datad's state with our own readings where its are old or empty */
{
    cJSON *m;
    int i = 0;
    cJSON_ArrayForEach(m, cJSON_GetObjectItem(state, "modems")) {
        cJSON *own = i < N ? net_own(i) : NULL;
        if (own) { put_over(cJSON_GetObjectItem(m, "net"), own); if (!i) put_over(cJSON_GetObjectItem(state, "net"), own); }
        cJSON_Delete(own);
        i++;
    }
}
static void nw_watch(void)              /* with each round */
{
    static const int WAIT[3] = { 2, 40, 240 };          /* rounds it has been gone: half a minute, ten, an hour */
    static int gone, tries, well, told;
    int r = nw_there();
    if (r < 0) return;
    if (r) {
        g_nw = 1;
        gone = 0;
        if (tries && ++well == 8) life_note("系统网络服务已恢复，卡 1 信号读取正常");
        if (well >= 240) tries = well = told = 0;
        return;
    }
    well = 0;
    if (g_nw) life_note("系统网络服务已停止，无法读取卡 1 信号，不影响上网");
    g_nw = 0;
    if (tries >= 3) { if (!told) life_note("系统网络服务多次重新启动后仍停止，不再重试"); told = 1; return; }
    if (++gone < WAIT[tries]) return;
    gone = 0;
    tries++;
    life_note("正在重新启动系统网络服务（第 %d 次，最多 3 次）", tries);
    nw_start();
}
static int nw_need(void)                /* before something only this service can do: 1 it is there */
{
    if (nw_there() != 0) return 1;
    step(5, "正在重新启动系统网络服务");
    nw_start();
    for (long until = up() + secs(20); up() < until; ) { beat(); if (nw_there() == 1) { nap(quick() ? 20 : 5000); if (nw_there() == 1) { g_nw = 1; return 1; } } }
    g_nw = 0;
    return 0;
}
#define NW_GONE "系统网络服务无法启动，请重新启动设备后重试"

/* ------------------------------------------------ network mode: messages while roaming */

static int radio(char *mode, size_t cap, char *type, size_t tcap, int *manual)  /* 1 roaming, 0 at home, -1 not registered */
{
    cJSON *own, *r = ubus(&own, "zte_nwinfo_api", "nwinfo_get_netinfo", "{}");
    char t[24], s[24];
    text(r, "net_select", mode, cap);
    if (!mode_ok(mode)) mode[0] = 0;
    if (type) text(r, "network_type", type, tcap);
    text(r, "net_select_mode", s, sizeof s);
    if (manual) *manual = !s[0] ? -1 : !strncasecmp(s, "manual", 6);
    text(r, "simcard_roam", t, sizeof t);
    cJSON_Delete(own);
    return !strcasecmp(t, "Roaming") || !strcasecmp(t, "International") || !strcasecmp(t, "Internal") ? 1 : !strcasecmp(t, "Home") ? 0 : -1;    /* the device says International abroad and Internal within the country */
}
static int mode_set(const char *mode)
{
    char a[60];
    snprintf(a, sizeof a, "{\"net_select\":\"%s\"}", mode);
    return call("zte_nwinfo_api", "nwinfo_set_netselect", a);
}
static int has_sa(const char *m) { return !strcmp(m, "WL_AND_5G") || !strcmp(m, "4G_AND_5G") || !strcmp(m, "Only_5G") || !strcmp(m, "WL_AND_NSA"); }
#define NO_SA "LTE_AND_5G"      /* 4G with 5G on top: the way messages arrive there works with every operator */

static void sms_end(void)
{
    char old[20];
    pthread_mutex_lock(&mu);
    snprintf(old, sizeof old, "%s", C.sms_old);
    pthread_mutex_unlock(&mu);
    if (!old[0] || !mode_set(old)) return;          /* tried again later */
    pthread_mutex_lock(&mu);
    C.sms_old[0] = 0;
    C.sms_until = 0;
    save();
    pthread_mutex_unlock(&mu);
}

static int do_sms(const job_t *j)
{
    char m[20];
    if (!j->on) { step(50, "正在恢复"); sms_end(); return C.sms_old[0] ? fail("恢复失败，稍后自动重试") : 0; }
    step(30, "正在切换到可接收短信的网络");
    (void)radio(m, sizeof m, NULL, 0, NULL);
    if (!m[0]) return fail("无法读取网络模式，未作更改");
    if (!has_sa(m) && !C.sms_old[0]) return fail("当前未使用 SA，可正常接收短信");
    if (!C.sms_old[0]) {
        pthread_mutex_lock(&mu);
        snprintf(C.sms_old, sizeof C.sms_old, "%s", m);
        save();
        pthread_mutex_unlock(&mu);
    }
    if (!mode_set(NO_SA)) { C.sms_old[0] = 0; save(); return fail("设备拒绝该设置，未作更改"); }
    pthread_mutex_lock(&mu);
    C.sms_until = time(NULL) + (quick() ? 1 : 300);
    save();
    pthread_mutex_unlock(&mu);
    return 0;
}

static void guard(void)
{
    static int home;
    char m[20];
    int r;
    if ((!C.guard && !C.guard_old[0]) || C.sms_old[0]) return;
    r = radio(m, sizeof m, NULL, 0, NULL);
    if (!m[0]) return;
    if (C.guard && r == 1) {
        home = 0;
        if (C.guard_old[0] && has_sa(m)) { g_paused = 1; C.guard_old[0] = 0; save(); }  /* changed by hand since: leave it */
        if (g_paused || !has_sa(m)) return;
        if (!mode_set(NO_SA)) return;
        pthread_mutex_lock(&mu);
        snprintf(C.guard_old, sizeof C.guard_old, "%s", m);
        save();
        pthread_mutex_unlock(&mu);
        return;
    }
    if (r == 0) {
        g_paused = 0;
        if (++home < 3 && C.guard) return;          /* sure to be home */
    } else if (C.guard) return;
    if (!C.guard_old[0]) return;
    if (!strcmp(m, NO_SA) && !mode_set(C.guard_old)) return;
    pthread_mutex_lock(&mu);
    C.guard_old[0] = 0;
    save();
    pthread_mutex_unlock(&mu);
}

/* ------------------------------------------------ choosing a network by hand */

static void nets_read(int l, cJSON *v)
{
    static net_t list[NETS];
    int n = 0;
    if (cJSON_IsString(v)) {                        /* "status,name,code,technology[,subtechnology];..." */
        char *all = strdup(v->valuestring), *s = all, *rec;
        while (s && n < NETS && (rec = strsep(&s, ";"))) {
            char *f[5] = { 0 };
            for (int i = 0; i < 5 && rec; i++) f[i] = strsep(&rec, ",");
            if (!f[3]) continue;
            for (int i = 0; i < 5 && f[i]; i++) { while (*f[i] == '"' || *f[i] == ' ') f[i]++; f[i][strcspn(f[i], "\"")] = 0; }
            if (strspn(f[2], "0123456789") != strlen(f[2]) || strlen(f[2]) < 5 || strlen(f[2]) > 6 || strspn(f[3], "0123456789") != strlen(f[3]) || !f[3][0] || strlen(f[3]) > 3) continue;
            list[n].state = atoi(f[0]);
            clean(list[n].name, sizeof list[n].name, f[1]);
            snprintf(list[n].plmn, sizeof list[n].plmn, "%s", f[2]);
            snprintf(list[n].rat, sizeof list[n].rat, "%s", f[3]);
            snprintf(list[n].sub, sizeof list[n].sub, "%s", f[4] && f[4][0] && strlen(f[4]) < 4 && strspn(f[4], "0123456789") == strlen(f[4]) ? f[4] : "");
            n++;
        }
        free(all);
    } else for (cJSON *o = cJSON_IsArray(v) ? v->child : NULL; o && n < NETS; o = o->next) {
        char st[16];
        text(o, "mcc_mnc", list[n].plmn, sizeof list[n].plmn);
        if (!list[n].plmn[0]) text(o, "plmn", list[n].plmn, sizeof list[n].plmn);
        text(o, "rat", list[n].rat, sizeof list[n].rat);
        text(o, "status", st, sizeof st);
        { cJSON *nm = cJSON_GetObjectItem(o, "name"); clean(list[n].name, sizeof list[n].name, cJSON_IsString(nm) ? nm->valuestring : ""); }
        if (strspn(list[n].plmn, "0123456789") != strlen(list[n].plmn) || strlen(list[n].plmn) < 5 || !mode_ok(list[n].rat)) continue;
        list[n].sub[0] = 0;
        list[n].state = !strcmp(st, "current") ? 2 : !strcmp(st, "forbidden") ? 3 : atoi(st) ? atoi(st) : 1;
        n++;
    }
    pthread_mutex_lock(&mu);
    memcpy(V.sel[l].net, list, sizeof V.sel[l].net);
    V.sel[l].nets = n;
    V.sel[l].scanned = time(NULL);
    pthread_mutex_unlock(&mu);
}

static int automatic(void);
static int registered(void)     /* the 5G modem is on a network */
{
    char m[20], t[24] = "";
    if (g_nw == 0) return link_up(0) == 1;      /* nobody to ask */
    if (radio(m, sizeof m, t, sizeof t, NULL) < 0) return 0;
    return !strcasestr(t, "no") && !strcasestr(t, "limit");
}
static int registered_within(int s)
{
    long until = up() + secs(s);
    do { if (registered()) return 1; beat(); } while (up() < until);
    return 0;
}

static int result_read(char *s, size_t cap)
{
    cJSON *own, *r = ubus(&own, "zte_nwinfo_api", "nwinfo_m_netselect_result", "{}");
    text(r, "m_netselect_result", s, cap);
    cJSON_Delete(own);
    return 0;
}

/* One registration: 1 registered, 0 refused, -1 no answer in time. A result from an earlier try is not taken for this one. */
static int try_register(const char *plmn, const char *rat, int pct, char *last, size_t cap)
{
    char a[120], s0[40] = "", s[40] = "";
    int changed = 0, man = -1;
    long end = up() + (quick() ? 8 : 90);       /* by the clock: the modem can take seconds for each answer */
    (void)result_read(s0, sizeof s0);
    snprintf(a, sizeof a, "{\"m_mcc_mnc\":\"%s\",\"m_rat\":\"%s\"}", plmn, rat);
    if (!call("zte_nwinfo_api", "nwinfo_manual_register", a)) return -2;
    for (int i = 0; i < 60 && up() < end; i++) {
        char m[20];
        beat();
        step(pct + i / 3, "正在注册网络，最长 90 秒");
        (void)result_read(s, sizeof s);
        snprintf(last, cap, "%s", s);
        if (strcmp(s, s0)) changed = 1;
        if (strcasestr(s, "success") && (changed || i >= 4)) return 1;
        if (strcasestr(s, "fail") && changed) return 0;
        if (i >= 8 && !strcasestr(s, "ing") && radio(m, sizeof m, NULL, 0, &man) >= 0 && man == 1 && registered()) return 1;  /* on a network while chosen by hand: that one */
    }
    return -1;
}

/* After a search, or a choice that did not work, the modem may stay off the network until it is told where to go,
 * which the vendor's page does by itself. This tells it, and at last restarts the 5G radio. */
static void reattach(int pct, int had)  /* had: it was on a network before. If not, restarting the radio would only cost minutes */
{
    char m[20], last[40];
    int man = -1;
    qmi_t q;
    if (C.cut[0]) return;
    step(pct, "正在确认重新注册");
    if (registered_within(12) && (C.data_off || !usable(0) || link_up(0) == 1)) return;
    if (registered() || reaches(0)) goto data;
    (void)radio(m, sizeof m, NULL, 0, &man);
    if (C.pick_plmn[0] && man != 0) {
        step(pct + 2, "正在重新注册到手动选择的网络");
        if (try_register(C.pick_plmn, C.pick_rat, pct + 2, last, sizeof last) != 1) { (void)automatic(); life_note("手动选择的网络注册失败，已恢复自动选网"); pthread_mutex_lock(&mu); C.pick_plmn[0] = 0; save(); pthread_mutex_unlock(&mu); }
    } else {
        step(pct + 2, "正在自动注册网络");
        if (m[0]) (void)mode_set(m);
        if (!qmi_open(&q, QMI_NAS)) { (void)nas_automatic(&q); qmi_close(&q); }
    }
    if (!registered_within(30) && had) {
        step(pct + 6, "注册失败，正在重新启动卡 1 射频");
        (void)radio5g(0);
        nap(quick() ? 20 : 3000);
        if (radio5g(1)) life_note("卡 1 射频未能重新打开，请重新启动设备");
        (void)registered_within(40);
    }
data:
    if (!C.data_off && usable(0) && link_up(0) != 1) {
        char b[2000];
        (void)local_http(DATAD, "POST", "/control", NULL, "{\"action\":\"cellular.connect\",\"params\":{}}", b, sizeof b, 40000);
        link_set(0, 1);
        for (long until = up() + secs(30); up() < until && link_up(0) != 1; ) beat();
    }
    life_note(link_up(0) == 1 || C.data_off ? "搜索后卡 1 已重新注册网络" : "搜索后卡 1 未连接，可尝试重新拨号");
}

static int do_scan(void)
{
    cJSON *own, *r;
    char s[40] = "";
    int busy = 0, i, max = quick() ? 60 : 90, late = 0, gone = 0, had, rc;
    long end;

    if (C.cut[0]) return fail("卡 1 已关闭，请先在 SIM 卡页打开");
    if (!nw_need()) return fail(NW_GONE);
    step(5, "正在搜索，约 1 至 2 分钟，期间断网");
    had = registered();
    end = up() + (quick() ? 8 : 150);           /* by the clock: while it searches the modem can take seconds for each answer */
    if (!call("zte_nwinfo_api", "nwinfo_manual_scan", "{}")) return fail("设备拒绝搜索请求");
    for (i = 0; i < max && !late; i++) {
        beat();
        late = up() >= end;
        step(5 + i * 3 / 4, "正在搜索，约 1 至 2 分钟，期间断网");
        r = ubus(&own, "zte_nwinfo_api", "nwinfo_m_netselect_status", "{}");
        text(r, "m_netselect_status", s, sizeof s);
        cJSON_Delete(own);
        if (!s[0] && i % 5 == 4 && !nw_there()) { gone = 1; break; }
        if (strcasestr(s, "fail") || !strcasecmp(s, "error")) break;
        if (!strcasecmp(s, "manual_selecting") || strcasestr(s, "scan") || strcasestr(s, "ing")) { busy = 1; continue; }
        if (s[0] && (busy || i >= 6)) break;        /* right after the start it still shows the last search */
    }
    if (gone) return fail(nw_need() ? "系统网络服务在搜索时停止，已重新启动，请重试" : NW_GONE);
    late = late && (!s[0] || strcasestr(s, "scan") || strcasestr(s, "ing"));      /* the last answer may have been the result */
    if (i < max && !late && !strcasestr(s, "fail") && strcasecmp(s, "error")) {
        r = ubus(&own, "zte_nwinfo_api", "nwinfo_m_netselect_contents", "{}");
        nets_read(0, cJSON_GetObjectItem(r, "m_netselect_contents"));
        cJSON_Delete(own);
    }
    rc = i >= max || late ? 1 : strcasestr(s, "fail") || !strcasecmp(s, "error") ? 2 : !V.sel[0].nets ? 3 : 0;
    reattach(85, had);
    return rc == 1 ? fail(had ? "搜索超时，请重试" : "搜索超时，卡 1 仍未注册到网络。请重新启动设备后重试") : rc == 2 ? fail("未搜索到网络，请重试") : rc == 3 ? fail("未搜索到可用网络") : 0;
}

/* The vendor's method only takes the network mode, so it gets the present one again; the modem itself has an order for it. */
static int automatic(void)              /* 0 done, 1 still by hand, -1 can't tell */
{
    char m[20];
    int man = -1;
    qmi_t q;
    (void)radio(m, sizeof m, NULL, 0, &man);
    if (man == 0) return 0;
    if (m[0]) (void)mode_set(m);
    for (int i = 0; i < 3; i++) { beat(); (void)radio(m, sizeof m, NULL, 0, &man); if (man == 0) return 0; }
    if (!qmi_open(&q, QMI_NAS)) { (void)nas_automatic(&q); qmi_close(&q); }
    for (int i = 0; i < 6; i++) { beat(); (void)radio(m, sizeof m, NULL, 0, &man); if (man == 0) return 0; }
    return man;
}

static void nets_mark(int l, const job_t *j)    /* this one is in use now. mu is held */
{
    for (int i = 0; i < V.sel[l].nets; i++) {
        net_t *n = &V.sel[l].net[i];
        if (!strcmp(n->plmn, j->plmn) && !strcmp(n->rat, j->rat)) n->state = 2;
        else if (n->state == 2) n->state = 1;
    }
}

static int do_pick(const job_t *j)
{
    char last[40] = "";
    int r = -1;

    if (C.cut[0]) return fail("卡 1 已关闭，请先在 SIM 卡页打开");
    if (!nw_need()) return fail(NW_GONE);
    if (!j->plmn[0]) {
        step(40, "正在恢复自动选网");
        V.sel[0].manual = automatic();
        pthread_mutex_lock(&mu); C.pick_plmn[0] = 0; save(); pthread_mutex_unlock(&mu);
        if (V.sel[0].manual == 1) return fail("仍为手动选网，请重试");
        reattach(80, 1);
        return 0;
    }
    for (int t = 0; t < 2 && r != 1; t++) {     /* right after a search the modem often turns the first one down */
        if (t) { step(55, "注册失败，数秒后重试"); for (long until = up() + secs(6); up() < until; ) beat(); }
        r = try_register(j->plmn, j->rat, t ? 58 : 15, last, sizeof last);
        if (r == -2) return fail("设备拒绝该设置，未作更改");
    }
    if (r != 1) {
        step(95, "注册失败，正在恢复自动选网");
        V.sel[0].manual = automatic();
        pthread_mutex_lock(&mu); C.pick_plmn[0] = 0; save(); pthread_mutex_unlock(&mu);
        reattach(96, 1);
        life_note("注册 %s 失败，设备返回：%s", j->plmn, last[0] ? last : "无响应");
        if (r == 0) return fail(V.sel[0].manual == 1 ? "%s 拒绝注册（%s）。自动选网未恢复，请选择“自动”" : "%s 拒绝注册（%s），已恢复自动选网", j->name[0] ? j->name : j->plmn, last);
        return fail("注册超时，已恢复自动选网");
    }
    V.sel[0].manual = 1;
    pthread_mutex_lock(&mu);
    memcpy(C.pick_plmn, j->plmn, sizeof C.pick_plmn);
    memcpy(C.pick_rat, j->rat, sizeof C.pick_rat);
    save();
    nets_mark(0, j);
    pthread_mutex_unlock(&mu);
    if (!C.data_off && usable(0) && link_up(0) != 1) {
        char b[2000];
        step(97, "正在连接数据");
        (void)local_http(DATAD, "POST", "/control", NULL, "{\"action\":\"cellular.connect\",\"params\":{}}", b, sizeof b, 40000);
        link_set(0, 1);
    }
    return 0;
}

/* ------------------------------------------------ cards 2 and 3: the network and the APN, on the module itself */

static int vendor_set(const char *action, const char *params)
{
    char body[1100], b[2000];
    cJSON *o;
    int ok;
    snprintf(body, sizeof body, "{\"action\":\"%s\",\"params\":%s}", action, params);
    if (local_http(DATAD, "POST", "/control", NULL, body, b, sizeof b, 40000) != 200) return 0;
    o = cJSON_Parse(b);
    ok = cJSON_IsTrue(cJSON_GetObjectItem(o, "ok"));
    cJSON_Delete(o);
    return ok;
}

/* Does this card reach the internet? Its link can stay up with a wrong APN. */
static int reaches(int i)
{
    static const char *const TRY[] = { "223.5.5.5", "119.29.29.29", "1.1.1.1" };
    char dev[24];
    struct pollfd p[3];
    int n = 0, ok = 0;
    long until = up() + 4;
    if (link_up(i) != 1) return 0;
#ifdef LINK_TEST
    if (getenv("LINK_QMI_DIR")) return 1;
#endif
    if (dev_line_ifname(i, dev, sizeof dev)) return 0;
    for (int k = 0; k < 3; k++) {
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(k == 2 ? 443 : 53) };
        int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0) continue;
        inet_pton(AF_INET, TRY[k], &a.sin_addr);
        if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, dev, (socklen_t)strlen(dev) + 1) < 0 || (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS)) { close(fd); continue; }
        p[n++] = (struct pollfd){ fd, POLLOUT, 0 };
    }
    while (n && !ok && up() < until && poll(p, (nfds_t)n, 1000) >= 0)
        for (int k = 0; k < n; k++) if (p[k].revents) {
            int e = 0;
            socklen_t l = sizeof e;
            if (!getsockopt(p[k].fd, SOL_SOCKET, SO_ERROR, &e, &l) && !e) ok = 1;
            close(p[k].fd);
            p[k--] = p[--n];
        }
    while (n) close(p[--n].fd);
    return ok;
}
static int reaches_within(int i, int s)
{
    long until = up() + secs(s);
    do { if (reaches(i)) return 1; beat(); } while (up() < until);
    return 0;
}

/* The card's radio off and on again: it registers and connects anew. 0 when the module did not take it */
static int radio_again(int i, int pct)
{
    step(pct, "正在重新启动此卡射频");
    if (radio_set(i, 0)) return 0;
    for (int k = 0; k < 3; k++) beat();
    for (int k = 0; radio_set(i, 1); k++) { if (k == 3) { life_note("%s 射频未能重新打开，请重新启动设备", NAME[i]); return 0; } beat(); }
    step(pct + 5, "正在等待注册网络");
    for (long until = up() + secs(40); up() < until && mod_registered(i) != 1; ) beat();
    return 1;
}

/* After a search or a change of network: the card's data has to come back. 1 it is there, or not wanted */
static int module_back(int i, int pct)
{
    if (C.data_off || !usable(i)) return 1;
    step(pct, "正在连接数据");
    if (reaches_within(i, 25)) return 1;
    mod_dial(i);
    link_set(i, 1);
    if (reaches_within(i, 25)) return 1;
    (void)radio_again(i, pct + 3);
    link_set(i, 1);
    return reaches_within(i, 45);
}
static int module_ready(int i)
{
    if (C.cut[i]) return fail("%s 已关闭，请先在 SIM 卡页打开", NAME[i]);
    if (esim_busy_on(i)) return fail("正在操作 eSIM，请稍后再试");
    if (!mod_sim(i)) return fail("%s 未安装 SIM 卡", NAME[i]);
    return 0;
}

static int do_scan4(const job_t *j)
{
    char *list = calloc(1, 8192);
    int l = j->line, rc, was = -1;
    cJSON *v;
    if (!list) return fail("内存不足");
    if (module_ready(l)) { free(list); return -1; }
    was = reaches(l);
    rc = mod_scan(l, list, 8192);
    if (!rc) {
        v = cJSON_CreateString(list);
        nets_read(l, v);
        cJSON_Delete(v);
        if (!V.sel[l].nets) rc = 3;
    }
    free(list);
    if (was && !module_back(l, 88)) life_note("搜索后 %s 未恢复连接", NAME[l]);
    V.sel[l].manual = mod_manual(l);
    return rc == 1 ? fail("搜索超时，请重试") : rc == 2 ? fail("%s 的模块未完成搜索，请重试", NAME[l]) : rc == 3 ? fail("未搜索到可用网络") : 0;
}

static int do_pick4(const job_t *j)
{
    int l = j->line, r;
    if (module_ready(l)) return -1;
    if (!j->plmn[0]) {
        step(30, "正在恢复自动选网");
        r = mod_auto(l);
        V.sel[l].manual = r;
        if (r == 1) return fail("仍为手动选网，请重试");
        (void)module_back(l, 75);
        return 0;
    }
    r = mod_register(l, j->plmn, j->rat, j->sub);
    if (r != 1) {
        step(75, "注册失败，正在恢复自动选网");
        V.sel[l].manual = mod_auto(l);
        (void)module_back(l, 80);
        life_note("%s 注册 %s 失败", NAME[l], j->plmn);
        if (r == 0) return fail(V.sel[l].manual == 1 ? "%s 拒绝注册。自动选网未恢复，请选择“自动”" : "%s 拒绝注册，已恢复自动选网", j->name[0] ? j->name : j->plmn);
        return fail(V.sel[l].manual == 1 ? "注册超时。自动选网未恢复，请选择“自动”" : "注册超时，已恢复自动选网");
    }
    pthread_mutex_lock(&mu);
    V.sel[l].manual = 1;
    nets_mark(l, j);
    pthread_mutex_unlock(&mu);
    if (!module_back(l, 85)) return fail("已注册到所选网络，但 %s 未连接数据。如需恢复，请选择“自动”", NAME[l]);
    return 0;
}

/* An APN for one card. One that takes away a working connection is taken back. */
static int do_apn(const job_t *j)
{
    apn_t p, old;
    int l = j->line, was, want = !C.data_off && usable(l), rc = 0;
    if (!apn_find(l, j->apn, &p)) return fail("此 APN 不存在");
    if (module_ready(l)) { explicit_bzero(&p, sizeof p); return -1; }
    (void)apn_live(l, &old);
    was = want && reaches(l);
    step(15, "正在写入 APN");
    if (!apn_write(l, &p)) {
        (void)apn_write(l, &old);
        apn_back(l, &old);
        rc = fail("%s 的模块未接受此设置，未作更改", NAME[l]);
    } else if (!want) apn_done(l, &p);          /* used when the data is turned on */
    else {
        (void)radio_again(l, 35);
        step(50, "正在使用新的 APN 连接");
        link_set(l, 1);
        if (reaches_within(l, 60)) apn_done(l, &p);
        else if (!was) { apn_done(l, &p); rc = fail("已切换 APN，%s 仍未连接。请检查 SIM 卡和信号", NAME[l]); }
        else {
            step(75, "无法连接，正在恢复原 APN");
            (void)apn_write(l, &old);
            apn_back(l, &old);
            (void)radio_again(l, 80);
            link_set(l, 1);
            rc = fail(reaches_within(l, 60) ? "使用此 APN 时 %s 无法连接，已恢复原 APN" : "使用此 APN 时 %s 无法连接。已恢复原 APN，正在等待重新连接", NAME[l]);
        }
    }
    explicit_bzero(&p, sizeof p);
    explicit_bzero(&old, sizeof old);
    return rc;
}

/* ------------------------------------------------ the speed test */

static int tell(const speed_t *s)
{
    int stop;
    pthread_mutex_lock(&mu);
    V.sp = *s;
    J.pct = s->pct;
    snprintf(J.step, sizeof J.step, "%s", s->stage[0] == 'p' ? "正在测试延迟" : s->stage[0] == 'd' ? "正在测试下载" : "正在测试上传");
    stop = J.stop;
    pthread_mutex_unlock(&mu);
    return stop;
}

static int do_speed(const job_t *j)
{
    speed_t s;
    const char *why = "";
    char dev[24] = "";
    int r;

    step(1, "正在准备");
    if (j->line >= 0) {         /* just this card: what its link is called right now */
        char o[60];
        cJSON *own, *q;
        if (!usable(j->line)) return fail("%s 已关闭，请先在 SIM 卡页打开", NAME[j->line]);
        snprintf(o, sizeof o, "network.interface.%s", IFACE[j->line]);
        q = ubus(&own, o, "status", "{}");
        if (cJSON_IsTrue(cJSON_GetObjectItem(q, "up"))) { text(q, "l3_device", dev, sizeof dev); if (!dev[0]) text(q, "device", dev, sizeof dev); }
        cJSON_Delete(own);
        if (!dev[0] || strspn(dev, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != strlen(dev)) return fail("%s 当前未联网", NAME[j->line]);
    }
    pthread_mutex_lock(&mu);
    V.sp_line = j->line;
    V.sp_at = 0;
    pthread_mutex_unlock(&mu);
    if (j->srv) {
        char bin[300];
        snprintf(bin, sizeof bin, "%s/bin/speedtaier", getenv("LINK_TAIER_DIR") ? getenv("LINK_TAIER_DIR") : g_home);
        r = taier_run(bin, dev, j->on, &s, tell, &why);
    } else r = speed_run(dev, j->on, &s, tell, &why);
    if (r > 0) return fail("已停止");
    if (r < 0) return fail("%s", why);
    pthread_mutex_lock(&mu);
    V.sp = s;
    V.sp_at = time(NULL);
    pthread_mutex_unlock(&mu);
    if (j->line >= 0) life_speed(j->line, s.down);
    stats_speed(j->line, s.down, s.up, s.ping, s.used, j->sched);
    return 0;
}

/* ------------------------------------------------ where the traffic comes out, and how far things are */

#define PROBES 6
static const char USUAL[] = "[{\"name\":\"Google\",\"host\":\"www.google.com\"},{\"name\":\"YouTube\",\"host\":\"www.youtube.com\"},{\"name\":\"Telegram\",\"host\":\"api.telegram.org\"},"
                            "{\"name\":\"GitHub\",\"host\":\"github.com\"},{\"name\":\"百度\",\"host\":\"www.baidu.com\"},{\"name\":\"哔哩哔哩\",\"host\":\"www.bilibili.com\"}]";
static int host_ok(const char *h) { return strlen(h) < 64 && strchr(h, '.') && strspn(h, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") == strlen(h); }
static cJSON *probes(void) { cJSON *l = cfg_get("probes"); if (cJSON_GetArraySize(l) > 0) return l; cJSON_Delete(l); return cJSON_Parse(USUAL); }
typedef struct { char host[64]; int port, ms; } hop_t;

static void *hop(void *arg)             /* the quicker of two connections */
{
    hop_t *h = arg;
    struct addrinfo hint = { .ai_socktype = SOCK_STREAM }, *a = NULL;
    char port[8];
    h->ms = -1;
    snprintf(port, sizeof port, "%d", h->port);
    if (getaddrinfo(h->host, port, &hint, &a) || !a) return NULL;
    for (int k = 0; k < 2; k++) {
        struct timespec t0, t1;
        struct pollfd p;
        int e = 0, fd = socket(a->ai_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        socklen_t l = sizeof e;
        if (fd < 0) break;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        if (connect(fd, a->ai_addr, a->ai_addrlen) < 0 && errno != EINPROGRESS) { close(fd); break; }
        p = (struct pollfd){ fd, POLLOUT, 0 };
        if (poll(&p, 1, 3000) > 0 && !getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l) && !e) {
            int ms;
            clock_gettime(CLOCK_MONOTONIC, &t1);
            ms = (int)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000);
            if (h->ms < 0 || ms < h->ms) h->ms = ms < 1 ? 1 : ms;
        }
        close(fd);
    }
    freeaddrinfo(a);
    return NULL;
}

static int do_exit(void)
{
    static const char *const FROM[] = { "https://ipinfo.io/json", "https://ipwho.is/", "https://speed.cloudflare.com/cdn-cgi/trace" };
    char b[6000];
    cJSON *list = probes(), *one;
    hop_t h[8];
    pthread_t t[8];
    int n = 0, ok = 0;

    step(10, "正在查询出口地址");
    pthread_mutex_lock(&mu);
    memset(&V.ex, 0, sizeof V.ex);
    cJSON_ArrayForEach(one, list) {
        cJSON *a = cJSON_GetObjectItem(one, "name"), *c = cJSON_GetObjectItem(one, "host"), *p = cJSON_GetObjectItem(one, "port");
        if (n == PROBES) break;
        if (!cJSON_IsString(c) || !host_ok(c->valuestring)) continue;
        h[n].port = cJSON_IsNumber(p) && p->valueint > 0 && p->valueint < 65536 ? p->valueint : 443;
        snprintf(h[n].host, sizeof h[0].host, "%s", c->valuestring);
        clean(V.ex.to[n].name, sizeof V.ex.to[0].name, cJSON_IsString(a) && a->valuestring[0] ? a->valuestring : c->valuestring);
        snprintf(V.ex.to[n].host, sizeof V.ex.to[0].host, "%s", c->valuestring);
        V.ex.to[n].ms = -2;             /* not measured yet */
        V.ex.n = ++n;
    }
    pthread_mutex_unlock(&mu);
    cJSON_Delete(list);
    for (int i = 0; i < n; i++) if (pthread_create(&t[i], NULL, hop, &h[i])) { h[i].ms = -1; t[i] = 0; }
    for (int i = 0; i < 3 && !ok; i++) {
        const char *u = FROM[i];
        cJSON *o;
#ifdef LINK_TEST
        if (getenv("LINK_EXIT_URL")) u = getenv("LINK_EXIT_URL");
#endif
        if (https_get(u, b, sizeof b, 8) <= 0) continue;
        pthread_mutex_lock(&mu);
        if (i == 2 && b[0] != '{') {
            char *p = strstr(b, "\nip="), *q = strstr(b, "\nloc=");
            if (p) { snprintf(V.ex.ip, sizeof V.ex.ip, "%.45s", p + 4); V.ex.ip[strcspn(V.ex.ip, "\r\n")] = 0; ok = 1; }
            if (q) sscanf(q + 5, "%7[A-Z]", V.ex.country);
        } else if ((o = cJSON_Parse(b))) {
            char x[200];
            cJSON *c = cJSON_GetObjectItem(o, "connection");
            text(o, "ip", V.ex.ip, sizeof V.ex.ip);
            text(o, cJSON_GetObjectItem(o, "country_code") ? "country_code" : "country", V.ex.country, sizeof V.ex.country);
            text(o, "city", x, sizeof x);
            clean(V.ex.city, sizeof V.ex.city, x);
            if (cJSON_IsObject(c)) { text(c, "asn", x, sizeof x); if (x[0]) snprintf(V.ex.asn, sizeof V.ex.asn, "AS%.12s", x); text(c, "org", x, sizeof x); clean(V.ex.org, sizeof V.ex.org, x); }
            else { text(o, "org", x, sizeof x); if (!strncmp(x, "AS", 2) && strchr(x, ' ')) { char *g = strchr(x, ' '); *g++ = 0; snprintf(V.ex.asn, sizeof V.ex.asn, "%.15s", x); clean(V.ex.org, sizeof V.ex.org, g); } else clean(V.ex.org, sizeof V.ex.org, x); }
            ok = V.ex.ip[0] && strspn(V.ex.ip, "0123456789abcdefABCDEF.:") == strlen(V.ex.ip);
            if (!ok) V.ex.ip[0] = 0;
            cJSON_Delete(o);
        }
        pthread_mutex_unlock(&mu);
    }
    step(70, "正在测试延迟");
    for (int i = 0; i < n; i++) {
        if (t[i]) pthread_join(t[i], NULL);
        pthread_mutex_lock(&mu);
        V.ex.to[i].ms = h[i].ms;
        if (h[i].ms > 0) ok = 1;
        pthread_mutex_unlock(&mu);
    }
    V.ex.at = time(NULL);
    return ok ? 0 : fail("无法获取出口，可能未联网");
}

static int probes_set(cJSON *list, const char **why)
{
    cJSON *i, *o = cJSON_CreateArray();
    int k = 0;
    cJSON_ArrayForEach(i, list) {
        char name[24];
        cJSON *a = cJSON_GetObjectItem(i, "name"), *h = cJSON_GetObjectItem(i, "host"), *q;
        if (!cJSON_IsString(h) || !host_ok(h->valuestring)) { *why = "网址无效，格式如 www.google.com"; cJSON_Delete(o); return 400; }
        if (++k > PROBES) { *why = "最多 6 个"; cJSON_Delete(o); return 400; }
        clean(name, sizeof name, cJSON_IsString(a) ? a->valuestring : "");
        cJSON_AddItemToArray(o, q = cJSON_CreateObject());
        cJSON_AddStringToObject(q, "name", name[0] ? name : h->valuestring);
        cJSON_AddStringToObject(q, "host", h->valuestring);
    }
    if (cfg_put("probes", o)) { *why = "保存失败，config.json 可能有误"; return 409; }
    return 0;
}

/* what the screen program looks up in config.json by itself */
static int screen_set(cJSON *body, const char **why)
{
    cJSON *s = cfg_get("screen"), *v;
    int ok = 0;
    if (!cJSON_IsObject(s)) { cJSON_Delete(s); s = cJSON_CreateObject(); }
    if (cJSON_IsString(v = cJSON_GetObjectItemCaseSensitive(body, "sleep_double_press")) && (!strcmp(v->valuestring, "redial") || !strcmp(v->valuestring, "node") || !strcmp(v->valuestring, "none"))) {
        cJSON_DeleteItemFromObjectCaseSensitive(s, "sleep_double_press");
        cJSON_AddStringToObject(s, "sleep_double_press", v->valuestring);
        ok = 1;
    }
    if (!ok) { cJSON_Delete(s); *why = "缺少内容"; return 400; }
    if (cfg_put("screen", s)) { *why = "保存失败，config.json 可能有误"; return 409; }
    return 0;
}

/* ------------------------------------------------ the 5G radio off and on: registers anew, on roaming maybe with another operator */

/* ------------------------------------------------ the best band where the device stands
 * Each band the card can use here is tried on its own, the signal read a few times, and the one that should carry the
 * most is kept. Locked bands go back by themselves when the signal is lost, so moving away does not leave the device
 * without service. Only the vendor's own band settings are used: nothing in the baseband beyond what its pages do. */
typedef struct { int band, rsrp, ok; double snr, score; } tune_t;
#define TUNE_MAX 10
static struct { int n, best, kept; time_t at; char kind[4]; tune_t r[TUNE_MAX]; } TU;
static const char *const T_SET[] = { "band.set_nr_sa", "band.set_nr_nsa", "band.set_lte" };
static const char *const T_KIND[] = { "sa", "nsa", "lte" };
static const char *const T_NOW[] = { "sa_bands", "nsa_bands", "lte_bands" };
static const char *const T_ALL[] = { "nr_sa_supported_bands", "nr_nsa_supported_bands", "lte_supported_bands" };

typedef struct { char type[12], bands[3][160], all[3][160]; int nr_band, lte_band, nr_rsrp, lte_rsrp; double nr_snr, lte_snr; } netnow_t;
static int net_now(netnow_t *n)
{
    char *b = malloc(400000);
    cJSON *s, *net;
    int ok = 0;
    memset(n, 0, sizeof *n);
    if (!b) return -1;
    s = local_http(DATAD, "GET", "/state", NULL, NULL, b, 400000, 8000) == 200 ? cJSON_Parse(b) : NULL;
    free(b);
    net = cJSON_GetObjectItemCaseSensitive(s, "net");
    if (cJSON_IsObject(net)) {
        char t[40];
        ok = 1;
        text(net, "type", n->type, sizeof n->type);
        for (int k = 0; k < 3; k++) { text(net, T_NOW[k], n->bands[k], sizeof n->bands[0]); text(net, T_ALL[k], n->all[k], sizeof n->all[0]); }
        text(net, "nr_band", t, sizeof t); n->nr_band = t[0] == 'n' ? atoi(t + 1) : 0;
        text(net, "band", t, sizeof t); n->lte_band = strncmp(t, "LTE BAND ", 9) ? 0 : atoi(t + 9);
        n->nr_rsrp = (int)num_of(net, "nr_rsrp"); n->lte_rsrp = (int)num_of(net, "lte_rsrp");
        n->nr_snr = num_of(net, "nr_snr"); n->lte_snr = num_of(net, "lte_snr");
    }
    cJSON_Delete(s);
    return ok ? 0 : -1;
}
static int ctl(const char *action, const char *params)
{
    char body[400], b[2000];
    cJSON *r;
    int ok;
    snprintf(body, sizeof body, "{\"action\":\"%s\",\"params\":%s}", action, params);
    if (local_http(DATAD, "POST", "/control", NULL, body, b, sizeof b, 40000) != 200) return -1;
    r = cJSON_Parse(b);
    ok = !r || !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(r, "ok"));
    cJSON_Delete(r);
    return ok ? 0 : -1;
}

/* --- the fan ---
 * zwrt-datad knows three ways: automatic (the vendor's steps, from 44 degrees), custom (a curve) and always_on. Off is a
 * curve that stays at zero up to FAN_FROM and then climbs to full speed at 80, where datad goes to full speed whatever the
 * curve says. So datad keeps watching the temperature, and gives the fan back to the vendor when it cannot read it. The
 * pages tell off from custom by the curve: no speed at FAN_FROM or above. */
#define FAN_FROM 75
#define FAN_OFF "20:0,75:0,80:255"
#define FAN_CURVE "40:0,45:0,50:76,60:128,70:255"      /* datad's own */
static struct { char c[100]; long at; } FAN;       /* the curve set last: /state shows it a few seconds later */
static int fan_curve(const char *c)
{
    const char *all = c;
    char p[320] = "{\"points\":[";
    size_t n = strlen(p);
    int t, v, k, i = 0;
    for (; i < 8 && sscanf(c, "%d:%d%n", &t, &v, &k) == 2; i++) {
        n += (size_t)snprintf(p + n, sizeof p - n, "%s{\"temperature\":%d,\"pwm\":%d}", i ? "," : "", t, v);
        if (n > sizeof p - 4) return -1;
        c += k;
        if (*c == ',') c++;
    }
    if (i < 2) return -1;
    memcpy(p + n, "]}", 3);
    if (ctl("cooling.fan.set_curve", p)) return -1;
    snprintf(FAN.c, sizeof FAN.c, "%s", all); FAN.at = up();
    return 0;
}
/* While datad restarts (it updates itself), or misses one reading of the temperature, the kernel has the fan back for a
 * moment. Its first step is at 44 degrees, so a fan that is off would start and stop again. While it is off the kernel's
 * three steps are therefore moved up to where the curve begins; the kernel still cools without datad. Otherwise they are
 * what datad's settings say. Restarting the device brings the vendor's own back. */
static void fan_steps(void)
{
    static const int HOT[3] = { FAN_FROM, FAN_FROM + 3, FAN_FROM + 5 };
    const char *root = getenv("LINK_THERMAL"), *conf = getenv("LINK_COOLING");
    char l[80], k[24], p[300];
    int v, always = 0, mode = 0, n = 0, t[8] = { 0 }, s[8], own[3] = { 44, 48, 53 }, off = 0;
    FILE *f;
    DIR *d;
    struct dirent *e;
    if (!root) root = "/sys/class/thermal";
    if (!(f = fopen(conf ? conf : "/data/zwrt-datad/cooling.conf", "re"))) return;
    for (int i = 0; i < 8; i++) s[i] = -1;
    while (fgets(l, sizeof l, f)) {
        int i;
        if (sscanf(l, "%23[a-z_]%d=%d", k, &i, &v) == 3) {
            if (!strcmp(k, "temperature_") && i >= 1 && i <= 3 && v >= 20 && v <= 80) own[i - 1] = v;
            if (!strcmp(k, "custom_temperature_") && i >= 1 && i <= 8) t[i - 1] = v;
            if (!strcmp(k, "custom_pwm_") && i >= 1 && i <= 8) s[i - 1] = v;
        } else if (sscanf(l, "%23[a-z_]=%d", k, &v) == 2) {
            if (!strcmp(k, "fan_always_on")) always = v;
            if (!strcmp(k, "fan_mode")) mode = v;
            if (!strcmp(k, "custom_curve_count")) n = v;
        }
    }
    fclose(f);
    for (int i = 0; i < n && i < 8; i++) if (!s[i] && t[i] >= FAN_FROM) off = mode == 2 && !always;
    if (!(d = opendir(root))) return;
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "thermal_zone", 12)) continue;
        snprintf(p, sizeof p, "%s/%.60s/type", root, e->d_name);
        if (!(f = fopen(p, "re"))) continue;
        l[0] = 0;
        if (fgets(l, sizeof l, f)) l[strcspn(l, "\n")] = 0;
        fclose(f);
        if (strcmp(l, "sys-therm-4")) continue;
        for (int j = 0; j < 3; j++) {
            int i = off ? 2 - j : j, want = (off ? HOT : own)[i] * 1000;       /* the steps stay in order all the while */
            snprintf(p, sizeof p, "%s/%.60s/trip_point_%d_temp", root, e->d_name, i);
            if (!(f = fopen(p, "re"))) break;
            v = fgets(l, sizeof l, f) ? atoi(l) : want;
            fclose(f);
            if (v == want || (!off && v != HOT[i] * 1000)) continue;            /* somebody else's steps are left alone */
            if ((f = fopen(p, "we"))) { fprintf(f, "%d\n", want); fclose(f); }
        }
        break;
    }
    closedir(d);
}
static int fan_set(const char *mode, const char **why)
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    char *b, now[100] = "";
    cJSON *s, *c, *q;
    size_t n = 0;
    int off = 0, bad = 0, want = !strcmp(mode, "off");
    if (!want && strcmp(mode, "automatic") && strcmp(mode, "custom") && strcmp(mode, "always_on")) { *why = "风扇模式不存在"; return 400; }
    if (!(b = malloc(400000))) { *why = "内存不足"; return 500; }
    pthread_mutex_lock(&one);
    s = local_http(DATAD, "GET", "/state", NULL, NULL, b, 400000, 8000) == 200 ? cJSON_Parse(b) : NULL;
    free(b);
    c = cJSON_GetObjectItemCaseSensitive(s, "cooling");
    if (!cJSON_IsObject(c)) { cJSON_Delete(s); pthread_mutex_unlock(&one); *why = "无法读取风扇"; return 502; }
    cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(c, "custom_curve")) {
        int t = (int)num_of(q, "temperature_celsius"), v = (int)num_of(q, "pwm");
        if (!v && t >= FAN_FROM) off = 1;
        if (n < sizeof now - 12) n += (size_t)snprintf(now + n, sizeof now - n, "%s%d:%d", n ? "," : "", t, v);
    }
    cJSON_Delete(s);
    if (FAN.c[0] && up() - FAN.at < 15) { snprintf(now, sizeof now, "%s", FAN.c); off = !strcmp(now, FAN_OFF); }
    if (want) {
        if (!off && now[0]) { pthread_mutex_lock(&mu); snprintf(C.fan_old, sizeof C.fan_old, "%s", now); save(); pthread_mutex_unlock(&mu); }
        bad = fan_curve(FAN_OFF) || ctl("cooling.fan.set_mode", "{\"mode\":\"custom\"}");     /* a curve alone does not end always_on */
    } else {
        char p[40];
        if (off && !strcmp(mode, "custom")) bad = (!C.fan_old[0] || fan_curve(C.fan_old)) && fan_curve(FAN_CURVE);
        snprintf(p, sizeof p, "{\"mode\":\"%s\"}", mode);
        bad = bad || ctl("cooling.fan.set_mode", p);
    }
    fan_steps();
    pthread_mutex_unlock(&one);
    if (bad) { *why = "设备拒绝该设置"; return 502; }
    if (want) life_note("风扇已关闭，机身高于 %d° 时自动打开", FAN_FROM);
    return 0;
}
static int set_bands(int k, const char *list) { char p[200]; snprintf(p, sizeof p, "{\"bands\":\"%s\"}", list); return ctl(T_SET[k], p); }
static int has_band(const char *list, int b) { for (const char *p = list; *p; ) { if (atoi(p) == b) return 1; p = strchr(p, ','); if (!p) break; p++; } return 0; }
static int band_mhz(int k, int b)       /* the widest carrier the operators here put on it */
{
    if (k < 2) switch (b) { case 41: case 77: case 78: case 79: return 100; case 28: return 30; case 1: return 20; case 3: return 30; case 8: return 10; default: return 20; }
    switch (b) { case 3: case 39: case 41: case 40: case 38: case 34: return 20; case 1: return 20; case 5: case 8: return 10; default: return 15; }
}
static int tune_kind(const netnow_t *n) { return !strcmp(n->type, "SA") ? 0 : !strcmp(n->type, "ENDC") || !strcmp(n->type, "NSA") ? 1 : !strcmp(n->type, "LTE") ? 2 : -1; }
static void tune_undo(void)             /* back to the bands from before */
{
    int k = !strcmp(C.tune_kind, "sa") ? 0 : !strcmp(C.tune_kind, "nsa") ? 1 : !strcmp(C.tune_kind, "lte") ? 2 : -1;
    if (k < 0) return;
    if (!set_bands(k, C.tune_old)) {
        pthread_mutex_lock(&mu);
        C.tune_kind[0] = 0; C.tune_old[0] = 0; C.tune_band = 0; TU.kept = 0;
        save();
        pthread_mutex_unlock(&mu);
    }
}
static int do_tune(void)
{
    static const int PREF[3][10] = { { 78, 41, 79, 77, 28, 1, 3, 8, 0 }, { 78, 41, 79, 77, 28, 1, 3, 8, 0 }, { 3, 1, 39, 40, 41, 38, 34, 8, 5, 0 } };
    netnow_t n;
    tune_t r[TUNE_MAX];
    char old[160], one[8];
    int k, cnt = 0, best = -1, tried = 0;

    if (!usable(0)) return fail("卡 1 已关闭，请先在 SIM 卡页打开");
    if (esim_busy()) return fail("正在操作 eSIM，请稍后再试");
    if (!nw_need()) return fail(NW_GONE);
    step(5, "正在载入当前网络");
    if (net_now(&n) || (k = tune_kind(&n)) < 0) return fail("未连接网络，请移至有信号的位置后重试");
    snprintf(old, sizeof old, "%s", C.tune_kind[0] && !strcmp(C.tune_kind, T_KIND[k]) ? C.tune_old : n.bands[k][0] ? n.bands[k] : n.all[k]);
    if (!old[0]) return fail("无法读取可用频段");
    for (int i = 0; PREF[k][i] && cnt < TUNE_MAX; i++)
        if (has_band(old, PREF[k][i]) && (!n.all[k][0] || has_band(n.all[k], PREF[k][i]))) r[cnt++] = (tune_t){ .band = PREF[k][i] };
    if (cnt < 2) return fail("此处仅一个频段可用");
    for (int i = 0; i < cnt; i++) {
        char m[96];
        int got = 0;
        snprintf(m, sizeof m, "正在测试 %s%d（%d/%d），期间断网", k < 2 ? "n" : "B", r[i].band, i + 1, cnt);
        step(10 + i * 75 / cnt, m);
        snprintf(one, sizeof one, "%d", r[i].band);
        if (set_bands(k, one)) continue;
        tried++;
        for (long until = up() + secs(25); up() < until; beat()) {
            if (net_now(&n)) continue;
            if ((k < 2 ? n.nr_band : n.lte_band) == r[i].band && (k < 2 ? n.nr_rsrp : n.lte_rsrp) < 0) { got = 1; break; }
        }
        if (!got) continue;
        nap(quick() ? 20 : 3000);
        for (int s = 0, m2 = 0; s < 3; s++, beat()) {           /* three readings, the middle one */
            if (net_now(&n) || (k < 2 ? n.nr_band : n.lte_band) != r[i].band) continue;
            r[i].rsrp += k < 2 ? n.nr_rsrp : n.lte_rsrp; r[i].snr += k < 2 ? n.nr_snr : n.lte_snr; m2++;
            if (s == 2 && m2) { r[i].rsrp /= m2; r[i].snr /= m2; r[i].ok = 1; }
            else if (s == 2) r[i].ok = 0;
        }
        if (!r[i].ok) continue;
        {
            double sn = r[i].snr > 30 ? 30 : r[i].snr < -10 ? -10 : r[i].snr, lin = pow(10, sn / 10);
            r[i].score = band_mhz(k, r[i].band) * log2(1 + lin) * (r[i].rsrp < -115 ? .3 : r[i].rsrp < -108 ? .7 : 1);
        }
        if (best < 0 || r[i].score > r[best].score) best = i;
    }
    pthread_mutex_lock(&mu);
    memcpy(TU.r, r, sizeof r); TU.n = cnt; TU.best = best; TU.at = time(NULL); snprintf(TU.kind, sizeof TU.kind, "%s", T_KIND[k]);
    pthread_mutex_unlock(&mu);
    if (best < 0) {
        step(90, "正在恢复原频段");
        (void)set_bands(k, old);
        return fail(tried ? "均未连接成功，已恢复原设置" : "设备拒绝频段设置，未作更改");
    }
    step(88, "正在锁定最佳频段");
    snprintf(one, sizeof one, "%d", r[best].band);
    if (set_bands(k, one)) { (void)set_bands(k, old); return fail("设备拒绝该设置，已恢复原设置"); }
    if (!online_within(40)) {
        step(95, "网络不可用，正在恢复");
        (void)set_bands(k, old);
        return fail("锁定后网络不可用，已恢复原频段");
    }
    pthread_mutex_lock(&mu);
    snprintf(C.tune_kind, sizeof C.tune_kind, "%s", T_KIND[k]); snprintf(C.tune_old, sizeof C.tune_old, "%s", old); C.tune_band = r[best].band; TU.kept = 1;
    save();
    pthread_mutex_unlock(&mu);
    life_note("信号优化：锁定 %s%d", k < 2 ? "n" : "B", r[best].band);
    return 0;
}
static void tune_guard(void)            /* a locked band that has gone: back to all of them */
{
    static int lost;
    netnow_t n;
    int k;
    if (!C.tune_kind[0] || (J.state == S_RUNNING && J.kind == J_TUNE)) { lost = 0; return; }
    if (g_nw == 0) { lost = 0; return; }                /* the readings are old ones */
    k = !strcmp(C.tune_kind, "sa") ? 0 : !strcmp(C.tune_kind, "nsa") ? 1 : 2;
    if (net_now(&n)) return;
    {
        int band = k < 2 ? n.nr_band : n.lte_band, rsrp = k < 2 ? n.nr_rsrp : n.lte_rsrp;
        int none = !strcmp(n.type, "NO_SERVICE") || strcasestr(n.type, "limit") || !n.type[0];
        int five = strstr(n.type, "SA") || strstr(n.type, "NDC") || strstr(n.type, "N-DC") || strstr(n.type, "NR") || strstr(n.type, "5G");
        int blind = none || ((k == 2 || five) && (!band || band == C.tune_band) && (rsrp >= 0 || !band));    /* nothing read, which is not yet nothing there */
        if (!none && rsrp < 0 && band == C.tune_band) lost = 0;
        else if (++lost >= 3 && blind && reaches(0)) lost = 0;          /* taking the lock off would cut a card that is online */
    }
    if (lost >= 3) { lost = 0; tune_undo(); life_note("信号优化：锁定频段无信号，已恢复全部频段"); }
}

static int do_redial(void)
{
    qmi_t d;
    char m[20], op[48];
    cJSON *own, *r;
    int e = -1;

    if (esim_busy()) return fail("正在操作 eSIM，请稍后再试");
    if (!usable(0)) {                   /* 5G is off: the 4G cards in use are dialled again */
        int any = 0;
        step(10, "卡 1 已关闭，正在重新拨号卡 2 和卡 3");
        for (int i = 1; i < N; i++) if (usable(i)) { any = 1; link_set(i, 0); (void)radio_set(i, 0); }
        if (!any) return fail("没有已打开的 SIM 卡");
        nap(quick() ? 20 : 3000);
        step(35, "正在重新打开");
        for (int i = 1; i < N; i++) if (usable(i)) (void)radio_set(i, 1);
        step(50, "正在重新搜索网络");
        for (long until = up() + secs(60), n = 0; up() < until && !n; beat()) {
            for (int i = 1; i < N; i++) if (usable(i) && !C.data_off && link_up(i) != 1) link_set(i, 1);
            for (int i = 1; i < N; i++) n += usable(i) && link_up(i) == 1;
        }
        step(85, "正在确认网络连接");
        if (!online_within(30)) { life_note("卡 2 和卡 3 已重新拨号，未联网"); return fail("已重新拨号，尚未连接，请稍后查看"); }
        life_note("卡 2 和卡 3 已重新拨号");
        return 0;
    }
    step(10, "正在关闭卡 1 射频");
    if (qmi_open(&d, QMI_DMS)) return fail("重新拨号失败：无法连接基带");
    if (dms_set_mode(&d, 1)) { qmi_close(&d); return fail("重新拨号失败：基带拒绝请求"); }
    for (int i = 0; i < 10 && dms_mode(&d) != 1; i++) beat();
    nap(quick() ? 20 : 3000);
    step(35, "正在重新打开");
    for (int i = 0; i < 8 && e; i++) { (void)dms_set_mode(&d, 0); beat(); e = dms_mode(&d) != 0; }
    qmi_close(&d);
    if (e) return fail("射频未能重新打开，请重新启动设备");
    step(50, "正在重新搜索网络");
    (void)registered_within(40);
    if (!C.data_off && link_up(0) != 1) {       /* the vendor dials again by itself, most of the time */
        for (long until = up() + secs(10); up() < until && link_up(0) != 1; ) beat();
        if (link_up(0) != 1) { char b[2000]; (void)local_http(DATAD, "POST", "/control", NULL, "{\"action\":\"cellular.connect\",\"params\":{}}", b, sizeof b, 40000); link_set(0, 1); }
    }
    for (long until = up() + secs(60); up() < until && (radio(m, sizeof m, NULL, 0, NULL) < 0 || (!C.data_off && link_up(0) != 1)); ) beat();
    step(85, "正在确认网络连接");
    if (!registered() && !reaches(0)) { life_note("卡 1 已重新拨号，仍未注册到网络"); return fail("已重新拨号，卡 1 仍未注册到网络"); }     /* the other cards may well be online */
    if (!online_within(30)) { life_note("卡 1 已重新拨号，未联网"); return fail("已重新拨号，尚未连接，请稍后查看"); }
    r = ubus(&own, "zte_nwinfo_api", "nwinfo_get_netinfo", "{}");
    { char x[80]; text(r, "network_provider_fullname", x, sizeof x); clean(op, sizeof op, x); }
    cJSON_Delete(own);
    life_note("卡 1 已重新拨号%s%s", op[0] ? "，当前使用 " : "", op);
    return 0;
}

/* ------------------------------------------------ the factory's own screen; SSH; guests until midnight */

static int detached(const char *sh)
{
    char *argv[] = { "/bin/sh", "-c", (char *)sh, NULL };
    posix_spawnattr_t at;
    posix_spawn_file_actions_t fa;
    pid_t pid;
    int e;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    posix_spawn_file_actions_init(&fa);
    for (int i = 0; i < 3; i++) posix_spawn_file_actions_addopen(&fa, i, "/dev/null", O_RDWR, 0);
    e = posix_spawn(&pid, argv[0], &fa, &at, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (!e) (void)waitpid(pid, NULL, 0);
    return e;
}
static int factory(int on, const char **why)    /* until the next restart; the script also works without this program */
{
    char sh[400], file[300];
    snprintf(file, sizeof file, "%s/scripts/%s.sh", g_home, on ? "restore_stock_ui" : "start_ui");
    if (access(file, R_OK)) { *why = "缺少切换脚本，请重新安装 TopFlow"; return 409; }
    if (on && access("/etc/init.d/zte_topsw_devui", X_OK)) { *why = "缺少原厂界面启动脚本，未切换"; return 409; }
    life_note(on ? "已切换到原厂界面" : "已切换到 TopFlow 界面");
    life_save();
    snprintf(sh, sizeof sh, "(sleep 1; sh '%s') </dev/null >/dev/null 2>&1 &", file);
    if (detached(sh)) { *why = "切换失败，请重试"; return 500; }
    return 0;
}

static int runs(const char *name)       /* a program with this name */
{
    DIR *d = opendir("/proc");
    struct dirent *i;
    int yes = 0;
    while (d && !yes && (i = readdir(d))) {
        char p[280], c[40] = "";
        FILE *f;
        if (i->d_name[0] < '0' || i->d_name[0] > '9') continue;
        snprintf(p, sizeof p, "/proc/%s/comm", i->d_name);
        if (!(f = fopen(p, "re"))) continue;
        if (fgets(c, sizeof c, f)) c[strcspn(c, "\n")] = 0;
        fclose(f);
        yes = !strcmp(c, name);
    }
    if (d) closedir(d);
    return yes;
}
static int ssh_state(void) { return access("/etc/init.d/dropbear", X_OK) ? -1 : runs("dropbear"); }    /* -1 there is none */
static int ssh_set(int on, const char **why)
{
    if (ssh_state() < 0) { *why = "系统未提供 SSH"; return 409; }
    (void)detached(on ? "/etc/init.d/dropbear enable; /etc/init.d/dropbear start" : "/etc/init.d/dropbear stop; /etc/init.d/dropbear disable");
    nap(600);
    if (ssh_state() != on) { *why = on ? "SSH 启动失败" : "SSH 仍在运行"; return 500; }
    life_note(on ? "SSH 已打开" : "SSH 已关闭");
    return 0;
}

/* --- ZTE's system updates over the air ---
 * An update replaces the system, and with it our start-up entries and root. scripts/fota.sh does the work and undoes it, also
 * for restore.sh; here it runs on start, every ten minutes (the vendor's page can turn updates back on) and as soon as a
 * package lies in /cache. FT is what it last said. have 0: not asked yet, no script or no such service */
static struct { int have, ok, installing, package; } FT;
static int fota_run(void)               /* as C.fota says, read once it is our turn. -1: nothing to block here */
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    static int told;
    char s[260], b[600], *argv[] = { "/bin/sh", s, "on", NULL };
    cJSON *r = NULL, *d;
    int have, gone, busy;
    snprintf(s, sizeof s, "%s/scripts/fota.sh", g_home);
    if (access(s, R_OK)) return -1;
    pthread_mutex_lock(&one);
    if (!C.fota) argv[2] = "off";
    if (run_read(argv, b, sizeof b, 40) > 0) r = cJSON_Parse(b);
    d = cJSON_GetObjectItemCaseSensitive(r, "data");
#define YES(k) cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(d, k))
    pthread_mutex_lock(&mu);
    FT.have = have = cJSON_IsObject(d);
    FT.ok = YES("mode") && YES("poll") && YES("hosts");
    FT.installing = busy = YES("installing");
    FT.package = YES("package");
    pthread_mutex_unlock(&mu);
#undef YES
    gone = js_int(cJSON_GetObjectItemCaseSensitive(d, "removed"));
    if (gone > 0) life_note("已删除中兴系统更新包，未安装");
    if (busy && !told) life_note("中兴系统正在安装更新，请勿断电");
    told = busy;
    cJSON_Delete(r);
    pthread_mutex_unlock(&one);
    return have ? 0 : -1;
}
static int fota_package(void)           /* the vendor's service puts delta.package and the like there */
{
    const char *at = getenv("FOTA_CACHE");      /* as the script has it */
    DIR *d = opendir(at ? at : "/cache");
    struct dirent *i;
    int yes = 0;
    while (d && !yes && (i = readdir(d))) yes = !strncmp(i->d_name, "delta", 5);
    if (d) closedir(d);
    return yes;
}
static void fota_watch(void)            /* every quarter of a minute */
{
    static int round;
    if (round++ % 40 == 0 || (C.fota && !FT.installing && fota_package())) (void)fota_run();
}
static int fota_set(int on, const char **why)
{
    if (!FT.have) { *why = "系统未提供更新服务"; return 409; }
    pthread_mutex_lock(&mu);
    C.fota = on;
    save();
    pthread_mutex_unlock(&mu);
    if (fota_run()) { *why = "设置未生效，请重试"; return 500; }
    life_note(on ? "已阻止中兴系统更新" : "已允许中兴系统更新");
    return 0;
}

/* ADB: only stopped until the next restart, never disabled, so that a cable and a restart always bring it back */
static int adb_state(void) { return runs("adbd"); }
static int adb_set(int on, const char **why)
{
    if (on) (void)detached("[ -x /etc/init.d/adbd ] && /etc/init.d/adbd start; pidof adbd >/dev/null || (command -v adbd >/dev/null && adbd >/dev/null 2>&1 &)");
    else (void)detached("[ -x /etc/init.d/adbd ] && /etc/init.d/adbd stop; sleep 1; killall adbd 2>/dev/null");
    for (int i = 0; i < 6 && adb_state() != on; i++) nap(quick() ? 20 : 500);
    if (adb_state() != on) { *why = on ? "ADB 启动失败，重新启动后自动打开" : "ADB 仍在运行"; return 500; }
    life_note(on ? "ADB 已打开" : "ADB 已关闭（重新启动后自动打开）");
    return 0;
}

static long midnight(void)
{
    time_t t = time(NULL);
    struct tm m;
    localtime_r(&t, &m);
    m.tm_mday++; m.tm_hour = m.tm_min = m.tm_sec = 0; m.tm_isdst = -1;
    return (long)mktime(&m);
}

/* ------------------------------------------------ the monthly plan */

static long subid(void)         /* the vendor counts per card: 1 the tray, 2 the built-in one */
{
    cJSON *own, *r = ubus(&own, "zwrt_zte_mdm.api", "get_sim_info", "{}");
    long s = (long)number(r, "current_sim_slot");
    cJSON_Delete(own);
    return s == 1 || s == 2 ? s : 1;
}

static long long month_used(long sub)
{
    char a[100];
    cJSON *own, *r;
    long long d, u;
    snprintf(a, sizeof a, "{\"source_module\":\"web\",\"cid\":1,\"type\":4,\"subid\":%ld}", sub);
    r = ubus(&own, "zwrt_data", "get_wwandst", a);
    d = number(r, "month_rx_bytes");
    u = number(r, "month_tx_bytes");
    cJSON_Delete(own);
    return d < 0 || u < 0 ? -1 : d + u;
}

/* The plan counts as set once it is kept here. The vendor is told too, for its own pages; not every firmware listens. */
static int plan_set(int line, long long bytes, int on, int ratio, const char **why)
{
    char a[260], cut[8];
    cJSON *own, *r;
    long s;
    int e = life_plan(line, bytes, on, ratio, why);
    if (e || line) return e;
    s = subid();                        /* the vendor is told too, for its own pages; whether it cuts the connection at the limit stays as it was */
    snprintf(a, sizeof a, "{\"source_module\":\"web\",\"cid\":1,\"subid\":%ld}", s);
    r = ubus(&own, "zwrt_data", "get_wwandst_monthlimit", a);
    text(r, "overflow_auto_disconn", cut, sizeof cut);
    cJSON_Delete(own);
    snprintf(a, sizeof a, "{\"source_module\":\"web\",\"cid\":1,\"subid\":%ld,\"enable\":%d,\"type\":2,\"value\":\"%lld\",\"ratio\":%d%s}", s, on, bytes, ratio >= 1 && ratio <= 100 ? ratio : 80,
             !strcmp(cut, "1") ? ",\"overflow_auto_disconn\":1" : !strcmp(cut, "0") ? ",\"overflow_auto_disconn\":0" : "");
    (void)call("zwrt_data", "set_wwandst_monthlimit", a);
    return 0;
}

static int used_set(int line, long long bytes, const char **why)
{
    char a[160];
    int e = life_used(line, bytes, why);
    if (e || line) return e;
    snprintf(a, sizeof a, "{\"source_module\":\"web\",\"cid\":1,\"subid\":%ld,\"type\":2,\"value\":\"%lld\"}", subid(), bytes);
    (void)call("zwrt_data", "set_wwandst_calibmonth", a);
    return 0;
}
static int day_set(int line, int day, const char **why)
{
    char a[160];
    int e = life_day(line, day, why);
    if (e || line) return e;
    snprintf(a, sizeof a, "{\"source_module\":\"web\",\"cid\":1,\"subid\":%ld,\"clearday\":%d,\"enable\":1}", subid(), day);
    (void)call("zwrt_data", "set_wwandst_clearday", a);
    return 0;
}

static void seed(void)                  /* what version 6 kept, for the first account */
{
    life_seed_t s = { .plan = C.plan, .on = C.plan_on, .ratio = C.plan_ratio, .day = C.day };
    long sub = subid();
    long long m = month_used(sub);
    cJSON *own, *r;
    char a[120];
    if (m > 0) s.used = C.used_from > 0 && m >= C.used_from && m + C.used_add > 0 ? m + C.used_add : m;
    if (!s.plan) {
        snprintf(a, sizeof a, "{\"source_module\":\"web\",\"cid\":1,\"subid\":%ld}", sub);
        r = ubus(&own, "zwrt_data", "get_wwandst_monthlimit", a);
        s.plan = number(r, "value") > 0 ? number(r, "value") : 0;
        s.on = number(r, "enable") == 1 && s.plan;
        cJSON_Delete(own);
    }
    if (!s.day) { r = ubus(&own, "zwrt_data", "get_wwandst_clearday", "{\"source_module\":\"web\",\"cid\":1}"); s.day = (int)number(r, "clearday"); if (s.day < 1 || s.day > 31) s.day = 0; cJSON_Delete(own); }
    life_seed(&s);
}

/* ------------------------------------------------ work */

static int begin(const job_t *j, const char **why);
static int g_apn_again[N];        /* times the APN was set again since the start */
static int g_sched;               /* the cards the daily speed test has still to do */

/* --- another card in slot 1 ---
 * The network picked by hand, the band kept by 信号优化 and the APN belong to the card they were set for, but the vendor
 * keeps them for the slot: the next card may then find no network that takes it. So with another card (or eSIM) the network
 * is chosen automatically again, all bands are free, and the APN is the one that card had last, else the automatic one.
 * Data roaming is never touched: it costs money. */
static int card1(char *id)              /* 0: read, id is a hash of the card's number */
{
    char n[40];
    unsigned long long h = 14695981039346656037ULL;
    cJSON *own, *r = ubus(&own, "zwrt_zte_mdm.api", "get_sim_info", "{}");
    text(r, "sim_iccid", n, sizeof n);
    cJSON_Delete(own);
    n[strcspn(n, "Ff")] = 0;
    if (strlen(n) < 18 || strspn(n, "0123456789") != strlen(n)) return -1;
    for (const char *p = n; *p; p++) h = (h ^ (unsigned char)*p) * 1099511628211ULL;
    snprintf(id, 17, "%016llx", h);
    return 0;
}
static int apn1_now(char *id, size_t cap)       /* 0: read, id empty with the automatic one */
{
    cJSON *own, *r = ubus(&own, "zwrt_apn_object", "get_apn_mode", "{\"slotId\":1}");
    long long m = number(r, "apn_mode");
    cJSON_Delete(own);
    id[0] = 0;
    if (m < 0) return -1;
    if (!m) return 0;
    r = ubus(&own, "zwrt_apn_object", "get_enabled_manu_apn_id", "{\"slotId\":1}");
    text(r, "profileId", id, cap);
    cJSON_Delete(own);
    return id[0] && strspn(id, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_.-") == strlen(id) ? 0 : -1;
}
static int apn1_set(const char *id)
{
    char p[100];
    if (!id[0]) return ctl("apn.set_mode", "{\"slot_id\":1,\"mode\":0}");
    snprintf(p, sizeof p, "{\"slot_id\":1,\"profile_id\":\"%s\"}", id);
    return ctl("apn.enable", p) || ctl("apn.set_mode", "{\"slot_id\":1,\"mode\":1}");
}
static void apn1_keep(const char *card, const char *id)
{
    size_t n = sizeof C.apn1 / sizeof C.apn1[0], i = 0;
    while (i < n && strcmp(C.apn1[i].card, card)) i++;
    if (i < n ? !strcmp(C.apn1[i].id, id) : !id[0]) return;
    pthread_mutex_lock(&mu);
    if (i == n) i = n - 1;                      /* a new one: the oldest makes room */
    memmove(&C.apn1[1], &C.apn1[0], i * sizeof C.apn1[0]);
    memset(&C.apn1[0], 0, sizeof C.apn1[0]);
    if (id[0]) { snprintf(C.apn1[0].card, sizeof C.apn1[0].card, "%s", card); snprintf(C.apn1[0].id, sizeof C.apn1[0].id, "%s", id); }
    save();
    pthread_mutex_unlock(&mu);
}
/* A signal, but not let into the network (LIMITED_SERVICE), and the modem leaves it at that: seen after changing the card,
 * where only restarting the device helped. The radio is restarted instead, three times at most, further and further apart. */
static int g_stuck_n, g_stuck_t;        /* rounds in that state, tries made */
static void stuck_card(void)
{
    static const int WAIT[3] = { 8, 16, 32 };
    netnow_t n;
    job_t j;
    const char *why = "";
    if (!usable(0) || C.data_off || esim_busy() || g_nw == 0) { g_stuck_n = 0; return; }
    if (net_now(&n)) return;            /* what zwrt-datad has read anyway: no question of our own to the vendor's service */
    if (!strcasestr(n.type, "limit")) { g_stuck_n = 0; if (n.type[0] && strcmp(n.type, "NO_SERVICE")) g_stuck_t = 0; return; }
    if (g_stuck_t >= 3 || ++g_stuck_n < WAIT[g_stuck_t]) return;
    if (reaches(0)) { g_stuck_n = 0; return; }          /* whatever the modem calls it, the card is online: leave it alone */
    memset(&j, 0, sizeof j);
    j.kind = J_REDIAL;
    if (begin(&j, &why)) return;
    g_stuck_n = 0;
    g_stuck_t++;
    life_note("卡 1 有信号，但未能注册到网络，正在重新启动射频（第 %d 次，最多 3 次）", g_stuck_t);
}
static void new_card(void)
{
    static char seen[17];
    static int again;                           /* rounds until the data is looked at */
    char id[17], apn[32], want[32] = "", m[20];
    int manual = -1, tuned = C.tune_kind[0] != 0, have, changed = 0;
    job_t j;
    const char *why = "";
    memset(&j, 0, sizeof j);
    if (C.cut[0] || esim_busy() || card1(id)) { seen[0] = 0; return; }
    if (!strcmp(id, C.card)) {
        seen[0] = 0;
        if (!apn1_now(apn, sizeof apn)) apn1_keep(id, apn);
        if (again && !--again && usable(0) && !C.data_off && link_up(0) == 0) { j.kind = J_REDIAL; (void)begin(&j, &why); }
        return;
    }
    if (C.card[0] && strcmp(seen, id)) { memcpy(seen, id, sizeof seen); return; }       /* seen twice, not in the middle of a change */
    seen[0] = 0;
    if (C.card[0]) {
        for (size_t i = 0; i < sizeof C.apn1 / sizeof C.apn1[0]; i++) if (!strcmp(C.apn1[i].card, id)) memcpy(want, C.apn1[i].id, sizeof want);
        if (tuned) tune_undo();
        have = !apn1_now(apn, sizeof apn);
        if (have && strcmp(apn, want)) { changed = 1; if (apn1_set(want)) { changed = -1; if (want[0]) (void)apn1_set(""); } }
        (void)radio(m, sizeof m, NULL, 0, &manual);
        life_note("卡 1 已更换 SIM 卡%s%s%s", manual == 1 ? "，恢复自动选网" : "", tuned ? "，恢复全部频段" : "", changed < 0 ? "，APN 未能更改" : !changed ? "" : want[0] ? "，恢复此卡的 APN" : "，恢复自动 APN");
        again = 5;
        g_stuck_n = g_stuck_t = 0;
        if (manual == 1) { j.kind = J_PICK; (void)begin(&j, &why); }
    }
    pthread_mutex_lock(&mu);
    memcpy(C.card, id, sizeof C.card);
    save();
    pthread_mutex_unlock(&mu);
}
/* The network and the APN chosen by hand on card 2 or 3 belong to the eSIM used before. They stay as long as the new one gets
 * its data with them; else first the network is chosen automatically again, then the APN. */
static int g_fresh[N];                  /* rounds since another eSIM is in use, 0 not looked at */
static void new_esim(int i)
{
    job_t j;
    apn_t p;
    const char *why = "";
    int r = __atomic_load_n(&g_fresh[i], __ATOMIC_SEQ_CST), own;
    if (!r || esim_busy()) return;
    if (!usable(i) || C.data_off || r > 16) { g_fresh[i] = 0; return; }
    if (reaches(i)) { g_fresh[i] = 0; return; }
    if (r == 3) { mod_dial(i); link_set(i, 1); }
    memset(&j, 0, sizeof j);
    j.line = i;
    if (r == 6 && mod_manual(i) == 1) {
        j.kind = J_PICK;
        if (begin(&j, &why)) return;            /* busy: the next round */
        life_note("%s 已更换 eSIM，恢复自动选网", NAME[i]);
    } else if (r == 10) {
        own = apn_live(i, &p) && p.id[0];
        explicit_bzero(&p, sizeof p);
        j.kind = J_APN;                         /* no id: the automatic one */
        if (own) { if (begin(&j, &why)) return; life_note("%s 已更换 eSIM，恢复自动 APN", NAME[i]); }
    } else if (r == 16) life_note("%s 已更换 eSIM，尚未连接数据", NAME[i]);
    g_fresh[i] = r + 1;
}
static void watch(void)         /* every quarter of a minute */
{
    static int round;
    fan_steps();
    if (stats_sched_due() && !C.data_off) { for (int i = 0; i < N; i++) if (usable(i)) g_sched |= 1 << i; if (g_sched) life_note("开始每天定时测速"); }
    if (g_sched && !esim_busy()) {
        job_t j;
        const char *why = "";
        int i = __builtin_ctz((unsigned)g_sched);
        memset(&j, 0, sizeof j);
        j.kind = J_SPEED; j.line = i; j.on = 1; j.sched = 1;
        if (!usable(i) || !begin(&j, &why)) g_sched &= ~(1 << i);
    }
    fota_watch();
    nw_watch();
    new_card();
    tune_guard();
    stuck_card();
    for (int i = 1; i < N; i++) new_esim(i);
    for (int i = 0; i < N; i++) if ((!usable(i) || C.data_off) && link_up(i) == 1) link_set(i, 0);    /* after a restart or a change of the card */
    if (round % 4 == 1) for (int i = 1; i < N; i++) if (!C.cut[i]) { int m = mod_manual(i); if (m >= 0) V.sel[i].manual = m; }
    if (round >= 6 && round <= 30 && round % 6 == 0) for (int i = 1; i < N; i++) if (usable(i) && !C.data_off && !esim_busy_on(i) && g_apn_again[i] < 2 && link_up(i) >= 0 && apn_lost(i)) {     /* the device's start put its own APN back */
        job_t j;
        apn_t p;
        const char *why = "";
        memset(&j, 0, sizeof j);
        j.kind = J_APN; j.line = i;
        (void)apn_live(i, &p);
        snprintf(j.apn, sizeof j.apn, "%s", p.id);
        explicit_bzero(&p, sizeof p);
        g_apn_again[i]++;
        if (!begin(&j, &why)) { life_note("%s 的 APN 被重置，正在重新设置", NAME[i]); break; }
    }
    if (!round) for (int i = 1; i < N; i++) if (!C.cut[i] && radio_on(i) == 0) (void)radio_set(i, 1);       /* on start: a card that is on gets its radio back */
    if (round++ % 4 == 0) for (int i = 0; i < N; i++) if (C.cut[i] && card_radio_on(i) == 1) (void)card_radio(i, 0);     /* the vendor turned a module back on */
    if (C.sms_old[0] && (!C.sms_until || time(NULL) >= C.sms_until || C.sms_until - time(NULL) > 600)) sms_end();
    guard();
    if (C.guest_off && time(NULL) >= C.guest_off) {
        char b[2000];
        static int tries;               /* it also has to go off when the device was not on at that hour */
        int done = local_http(DATAD, "POST", "/control", NULL, "{\"action\":\"wifi.guest.set\",\"params\":{\"enabled\":false}}", b, sizeof b, 40000) == 200;
        if (done || ++tries >= 240) {
            tries = 0;
            C.guest_off = 0;
            save();
            life_note(done ? "访客网络已到时，自动关闭" : "访客网络自动关闭失败，请手动关闭");
        }
    }
}

static void *worker(void *a)
{
    (void)a;
    for (;;) {
        job_t j;
        int r = -1;
        struct timespec until;
        pthread_mutex_lock(&mu);
        clock_gettime(CLOCK_MONOTONIC, &until);
        until.tv_sec += quick() ? 1 : 15;
        while (J.state != S_RUNNING && !g_look) {
            if (pthread_cond_timedwait(&cv, &mu, &until) == ETIMEDOUT) break;
        }
        g_look = 0;
        if (J.state != S_RUNNING) { pthread_mutex_unlock(&mu); watch(); continue; }
        j = J;
        pthread_mutex_unlock(&mu);
        switch (j.kind) {
        case J_LINE: r = do_line(&j); break;
        case J_CARD: r = do_card(&j); break;
        case J_AGG: r = do_agg(&j); break;
        case J_SCAN: r = j.line ? do_scan4(&j) : do_scan(); break;
        case J_PICK: r = j.line ? do_pick4(&j) : do_pick(&j); break;
        case J_APN: r = do_apn(&j); break;
        case J_SMS: r = do_sms(&j); break;
        case J_SPEED: r = do_speed(&j); break;
        case J_EXIT: r = do_exit(); break;
        case J_REDIAL: r = do_redial(); break;
        case J_TUNE: r = do_tune(); break;
        case J_ROUTES: step(20, "正在修复线路"); routes_again(); r = online_within(40) ? 0 : fail("修复完成，网络仍不可用"); break;
        }
        pthread_mutex_lock(&mu);
        if (j.kind == J_LINE && !r) life_note("%s%s 蜂窝数据", j.on ? "已打开" : "已关闭", NAME[j.line]);
        if (j.kind == J_CARD && !r) life_note("已%s %s", j.on ? "打开" : "关闭", NAME[j.line]);
        else if (j.kind == J_AGG && !r) life_note(j.on ? "聚合已打开" : "聚合已关闭");
        else if (j.kind == J_PICK && !r) life_note(j.plmn[0] ? "%s 手动注册到 %s" : "%s 已恢复自动选网", NAME[j.line], j.name[0] ? j.name : j.plmn);
        else if (j.kind == J_APN && !r) life_note(j.apn[0] ? "%s 已切换 APN" : "%s 已改用自动 APN", NAME[j.line]);
        else if (j.kind == J_ROUTES) life_note(r ? "线路修复失败" : "线路已修复");
        J.state = r ? S_FAILED : S_DONE;
        if (!r) { J.pct = 100; J.err[0] = 0; }
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}

static void bring(const char *old)      /* version 6 kept its settings next to the program */
{
    char b[4096];
    size_t n;
    FILE *f;
    if (!access(g_conf, F_OK) || !(f = fopen(old, "re"))) return;
    n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n && n < sizeof b && (f = fopen(g_conf, "we"))) { (void)!fwrite(b, 1, n, f); fclose(f); }
}

void dev_start(const char *dir, const char *old)
{
    pthread_t t;
    pthread_condattr_t a;
    char was[240];
    (void)mkdir(dir, 0755);
    snprintf(g_home, sizeof g_home, "%s", dir);
    (void)setenv("TOPFLOW_UI_DIR", g_home, 1);        /* for the scripts */
    snprintf(g_conf, sizeof g_conf, "%s/topflow.conf", dir);
    snprintf(was, sizeof was, "%s/topflow.conf", old);
    bring(was);
    cfg_start(dir);
    V.sel[0].manual = V.sel[1].manual = V.sel[2].manual = V.sp_line = -1;
    load();
    modnet_start(dir, &(modnet_t){ .step = step, .beat = beat, .secs = secs, .at = modem_at_for, .ubus = ubus, .control = vendor_set });
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &a);
    life_start(dir, seed);
    if (!pthread_create(&t, NULL, worker, NULL)) pthread_detach(t);
    if (!pthread_create(&t, NULL, reader, NULL)) pthread_detach(t);
}

int dev_modem_at(int line, const char *cmd, char *out, size_t cap, int s) { return modem_at_for(line, cmd, out, cap, s); }
void dev_new_esim(int line) { if (line > 0 && line < N) __atomic_store_n(&g_fresh[line], 1, __ATOMIC_SEQ_CST); }
int dev_busy(void) { int b; pthread_mutex_lock(&mu); b = J.state == S_RUNNING && J.kind != J_SPEED && J.kind != J_EXIT; pthread_mutex_unlock(&mu); return b; }

static int begin(const job_t *j, const char **why)
{
    int rc = 0;
    pthread_mutex_lock(&mu);
    if (J.state == S_RUNNING) { *why = "上一操作尚未完成"; rc = 409; }
    else {
        J = *j;
        J.id = ++g_ids;
        J.state = S_RUNNING;
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int dev_post(const char *path, cJSON *body, const char **why)
{
    job_t j;
    cJSON *on = cJSON_GetObjectItemCaseSensitive(body, "on"), *id = cJSON_GetObjectItemCaseSensitive(body, "id"), *b = cJSON_GetObjectItemCaseSensitive(body, "bytes");
    memset(&j, 0, sizeof j);
    j.on = cJSON_IsTrue(on);
    if ((!strcmp(path, "/dev/line") || !strcmp(path, "/dev/card")) && cJSON_IsBool(on) && cJSON_IsString(id)) {   /* line: its data; card: the whole card */
        j.kind = path[5] == 'l' ? J_LINE : J_CARD;
        for (j.line = 0; j.line < N && strcmp(ID[j.line], id->valuestring); ) j.line++;
        if (j.line == N) { *why = "SIM 卡不存在"; return 404; }
        return begin(&j, why);
    }
    if (!strcmp(path, "/dev/data") && cJSON_IsBool(on)) {     /* the mobile data switch: all the cards that are on */
        int off[N];
        pthread_mutex_lock(&mu);
        C.data_off = !j.on;
        save();
        for (int i = 0; i < N; i++) off[i] = !usable(i);
        g_look = 1;
        pthread_cond_broadcast(&cv);
        pthread_mutex_unlock(&mu);
        for (int i = 0; i < N; i++) if (!j.on || !off[i]) link_set(i, j.on);
        life_note(j.on ? "蜂窝数据已打开" : "蜂窝数据已关闭");
        return 0;
    }
    if (!strcmp(path, "/dev/agg") && cJSON_IsBool(on)) { j.kind = J_AGG; return begin(&j, why); }
    if (!strcmp(path, "/dev/sms") && cJSON_IsBool(on)) { j.kind = J_SMS; return begin(&j, why); }
    if (!strcmp(path, "/dev/guard") && cJSON_IsBool(on)) {
        pthread_mutex_lock(&mu);
        C.guard = j.on;
        g_paused = 0;
        g_look = 1;
        save();
        pthread_cond_broadcast(&cv);
        pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strncmp(path, "/dev/apn/", 9) || ((!strcmp(path, "/dev/scan") || !strcmp(path, "/dev/pick")) && cJSON_IsString(id))) {        /* id: whose card, 5G when left out */
        cJSON *c = path[5] == 'a' ? cJSON_GetObjectItemCaseSensitive(body, "card") : id;
        for (j.line = 0; j.line < N && (!cJSON_IsString(c) || strcmp(ID[j.line], c->valuestring)); ) j.line++;
        if (j.line == N) { *why = "SIM 卡不存在"; return 404; }
    }
    if (!strncmp(path, "/dev/apn/", 9)) {               /* cards 2 and 3; card 1 has the vendor's list */
        const char *a = cJSON_IsString(id) ? id->valuestring : "";
        apn_t p;
        int used = 0, e;
        if (!j.line) { *why = "卡 1 的 APN 由设备管理"; return 400; }
        j.kind = J_APN;
        if (!strcmp(path, "/dev/apn/use")) {
            if (!apn_find(j.line, a, &p)) { *why = "此 APN 不存在"; return 404; }
            explicit_bzero(&p, sizeof p);
            snprintf(j.apn, sizeof j.apn, "%s", a);
            return begin(&j, why);
        }
        pthread_mutex_lock(&mu);
        e = J.state == S_RUNNING && J.kind == J_APN && J.line == j.line;
        pthread_mutex_unlock(&mu);
        if (e) { *why = "正在切换 APN，请稍后再试"; return 409; }
        if (!strcmp(path, "/dev/apn/delete")) return apn_delete(j.line, a, why);
        if (!strcmp(path, "/dev/apn/save")) {
            if ((e = apn_save(j.line, body, &used, why)) || !used) return e;
            snprintf(j.apn, sizeof j.apn, "%s", a);     /* the one in use: the module gets the new content */
            return begin(&j, why);
        }
        *why = "功能不存在或内容不完整";
        return 404;
    }
    if (!strcmp(path, "/dev/scan")) { j.kind = J_SCAN; return begin(&j, why); }
    if (!strcmp(path, "/dev/pick")) {
        cJSON *p = cJSON_GetObjectItemCaseSensitive(body, "plmn"), *r = cJSON_GetObjectItemCaseSensitive(body, "rat");
        j.kind = J_PICK;
        if (cJSON_IsString(p) && p->valuestring[0]) {       /* only what the last search found */
            int hit = 0;
            pthread_mutex_lock(&mu);
            for (int i = 0; i < V.sel[j.line].nets && cJSON_IsString(r); i++) {
                const net_t *n = &V.sel[j.line].net[i];
                if (!strcmp(n->plmn, p->valuestring) && !strcmp(n->rat, r->valuestring)) {
                    hit = 1;
                    memcpy(j.plmn, n->plmn, sizeof j.plmn);
                    memcpy(j.rat, n->rat, sizeof j.rat);
                    memcpy(j.sub, n->sub, sizeof j.sub);
                    memcpy(j.name, n->name, sizeof j.name);
                }
            }
            pthread_mutex_unlock(&mu);
            if (!hit) { *why = "列表中无此网络，请重新搜索"; return 404; }
        }
        return begin(&j, why);
    }
    if (!strcmp(path, "/dev/speed")) {                  /* id: one card, none for all; on: use little data */
        j.kind = J_SPEED;
        j.line = -1;
        { cJSON *sv = cJSON_GetObjectItemCaseSensitive(body, "server"); j.srv = cJSON_IsString(sv) && !strcmp(sv->valuestring, "taier"); }
        if (cJSON_IsString(id)) {
            for (j.line = 0; j.line < N && strcmp(ID[j.line], id->valuestring); ) j.line++;
            if (j.line == N) { *why = "SIM 卡不存在"; return 404; }
        }
        return begin(&j, why);
    }
    if (!strcmp(path, "/dev/stop")) {
        pthread_mutex_lock(&mu);
        if (J.state == S_RUNNING && J.kind == J_SPEED) J.stop = 1;
        pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strcmp(path, "/dev/dismiss")) {
        pthread_mutex_lock(&mu);
        if (J.state != S_RUNNING) { int k = J.id; memset(&J, 0, sizeof J); J.id = k; }
        pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strcmp(path, "/dev/exit")) { j.kind = J_EXIT; return begin(&j, why); }
    if (!strcmp(path, "/dev/redial")) { j.kind = J_REDIAL; return begin(&j, why); }
    if (!strcmp(path, "/dev/tune")) { j.kind = J_TUNE; return begin(&j, why); }
    if (!strcmp(path, "/dev/untune")) {
        pthread_mutex_lock(&mu);
        if (J.state == S_RUNNING && J.kind == J_TUNE) { pthread_mutex_unlock(&mu); *why = "正在优化，稍后更改"; return 409; }
        pthread_mutex_unlock(&mu);
        if (!C.tune_kind[0]) return 0;
        tune_undo();
        if (C.tune_kind[0]) { *why = "设备拒绝该设置，频段仍为锁定状态"; return 500; }
        life_note("信号优化：已恢复全部频段");
        return 0;
    }
    if (!strcmp(path, "/dev/routes")) { j.kind = J_ROUTES; return begin(&j, why); }
    if (!strcmp(path, "/dev/probes") && cJSON_IsArray(cJSON_GetObjectItem(body, "list"))) return probes_set(cJSON_GetObjectItem(body, "list"), why);
    if (!strcmp(path, "/dev/share") && cJSON_IsBool(on)) { if (life_share(j.on)) { *why = "端口被占用，无法打开"; return 409; } return 0; }
    if (!strcmp(path, "/dev/ssh") && cJSON_IsBool(on)) return ssh_set(j.on, why);
    if (!strcmp(path, "/dev/adb") && cJSON_IsBool(on)) return adb_set(j.on, why);
    if (!strcmp(path, "/dev/fota") && cJSON_IsBool(on)) return fota_set(j.on, why);
    if (!strcmp(path, "/dev/factory")) return factory(!cJSON_IsFalse(on), why);
    if (!strcmp(path, "/dev/screen")) return screen_set(body, why);
    if (!strcmp(path, "/dev/fan")) { cJSON *m = cJSON_GetObjectItemCaseSensitive(body, "mode"); return fan_set(cJSON_IsString(m) ? m->valuestring : "", why); }    /* off, automatic, custom, always_on */
    if (!strcmp(path, "/dev/guestday") && cJSON_IsBool(on)) { pthread_mutex_lock(&mu); C.guest_off = j.on ? midnight() : 0; save(); pthread_mutex_unlock(&mu); return 0; }
    if (!strcmp(path, "/dev/clear")) { cJSON *w = cJSON_GetObjectItem(body, "what"); life_clear(cJSON_IsString(w) && !strcmp(w->valuestring, "cells") ? 2 : 1); return 0; }
    if (!strcmp(path, "/dev/plan") || !strcmp(path, "/dev/used") || !strcmp(path, "/dev/day")) {        /* id: whose card, 5G when left out */
        cJSON *r = cJSON_GetObjectItemCaseSensitive(body, "ratio"), *d = cJSON_GetObjectItemCaseSensitive(body, "day");
        int line = 0;
        if (cJSON_IsString(id)) while (line < N && strcmp(ID[line], id->valuestring)) line++;
        if (line == N) { *why = "SIM 卡不存在"; return 404; }
        if (path[5] == 'p' && cJSON_IsNumber(b) && cJSON_IsBool(on)) return plan_set(line, (long long)b->valuedouble, j.on, cJSON_IsNumber(r) ? r->valueint : 0, why);
        if (path[5] == 'u' && cJSON_IsNumber(b)) return used_set(line, (long long)b->valuedouble, why);
        if (path[5] == 'd' && cJSON_IsNumber(d)) return day_set(line, d->valueint, why);
    }
    *why = "功能不存在或内容不完整";
    return 404;
}

static cJSON *select_of(int l)          /* mu is held */
{
    cJSON *q = cJSON_CreateObject(), *a;
    cJSON_AddStringToObject(q, "id", ID[l]);
    cJSON_AddNumberToObject(q, "manual", V.sel[l].manual);
    cJSON_AddNumberToObject(q, "scanned", (double)V.sel[l].scanned);
    a = cJSON_AddArrayToObject(q, "list");
    for (int i = 0; i < V.sel[l].nets; i++) {
        cJSON *n = cJSON_CreateObject();
        cJSON_AddStringToObject(n, "plmn", V.sel[l].net[i].plmn);
        cJSON_AddStringToObject(n, "rat", V.sel[l].net[i].rat);
        cJSON_AddStringToObject(n, "name", V.sel[l].net[i].name);
        cJSON_AddNumberToObject(n, "state", V.sel[l].net[i].state);
        cJSON_AddItemToArray(a, n);
    }
    return q;
}
cJSON *dev_module(const char *path, const char *query)
{
    const char *card = !strncmp(query, "card=", 5) ? query + 5 : !strncmp(path, "/dev/modem/", 11) ? path + 11 : "";      /* /dev/modem/4G1: a ? needs quotes in the Mac's terminal */
    for (int i = 1; i < N; i++) if (!strcmp(card, ID[i])) return !strcmp(path, "/dev/apn") ? apn_state(i) : mod_report(i);
    return NULL;
}

static int card_up(int i)               /* as link_up, from a few seconds ago at most */
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    static int v[N];
    static long at[N] = { -100, -100, -100 };
    int r;
    pthread_mutex_lock(&one);
    if (up() - at[i] >= (quick() ? 0 : 5)) { v[i] = link_up(i); at[i] = up(); }
    r = v[i];
    pthread_mutex_unlock(&one);
    return r;
}
cJSON *dev_nets(void)                   /* asked every few seconds by who shows the signal */
{
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "cards");
    g_asked = up();
    cJSON_AddNumberToObject(o, "nw", g_nw);
    for (int i = 0; i < N; i++) {
        cJSON *q = cJSON_CreateObject(), *n = net_own(i);
        cJSON_AddItemToArray(a, q);
        cJSON_AddNumberToObject(q, "up", card_up(i));
        cJSON_AddNumberToObject(q, "reach", stats_reach(i));
        cJSON_AddItemToObject(q, "net", n ? n : cJSON_CreateNull());
    }
    return o;
}
cJSON *dev_state(void)
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    static int is_up[N] = { -1, -1, -1 }, agg = -1, ssh = -1, adb = -1;
    static long at = -100, seen = -100;
    cJSON *o = cJSON_CreateObject(), *a, *q;

    pthread_mutex_lock(&one);
    if (up() - at >= (quick() ? 0 : 3)) {
        for (int i = 0; i < N; i++) is_up[i] = link_up(i);
        agg = bonded();
        ssh = ssh_state();
        adb = adb_state();
        if (g_nw && (V.sel[0].manual < 0 || up() - seen > 20)) {
            char m[20];
            int man;
            (void)radio(m, sizeof m, NULL, 0, &man);
            if (man >= 0) V.sel[0].manual = man;
            seen = up();
        }
        at = up();
    }
    pthread_mutex_unlock(&one);
    pthread_mutex_lock(&mu);
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddNumberToObject(o, "bonded", agg);
    cJSON_AddBoolToObject(o, "data_off", C.data_off);
    cJSON_AddNumberToObject(o, "nw", g_nw);
    q = cJSON_AddObjectToObject(o, "tune");
    cJSON_AddStringToObject(q, "kind", C.tune_kind[0] ? C.tune_kind : TU.kind);
    cJSON_AddNumberToObject(q, "locked", C.tune_kind[0] ? C.tune_band : 0);
    cJSON_AddNumberToObject(q, "at", (double)TU.at);
    a = cJSON_AddArrayToObject(q, "tried");
    for (int i = 0; i < TU.n; i++) {
        cJSON *x = cJSON_CreateObject();
        cJSON_AddNumberToObject(x, "band", TU.r[i].band); cJSON_AddBoolToObject(x, "ok", TU.r[i].ok); cJSON_AddNumberToObject(x, "rsrp", TU.r[i].rsrp);
        cJSON_AddNumberToObject(x, "snr", round(TU.r[i].snr * 10) / 10); cJSON_AddNumberToObject(x, "score", round(TU.r[i].score)); cJSON_AddBoolToObject(x, "best", i == TU.best);
        cJSON_AddItemToArray(a, x);
    }
    a = cJSON_AddArrayToObject(o, "lines");
    for (int i = 0; i < N; i++) {
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        cJSON_AddStringToObject(q, "id", ID[i]);
        cJSON_AddBoolToObject(q, "on", !C.off[i]);
        cJSON_AddBoolToObject(q, "card", !C.cut[i]);
        cJSON_AddNumberToObject(q, "up", is_up[i]);
        cJSON_AddNumberToObject(q, "reach", stats_reach(i));
    }
    q = cJSON_AddObjectToObject(o, "exit");
    cJSON_AddStringToObject(q, "ip", V.ex.ip);
    cJSON_AddStringToObject(q, "country", V.ex.country);
    cJSON_AddStringToObject(q, "city", V.ex.city);
    cJSON_AddStringToObject(q, "asn", V.ex.asn);
    cJSON_AddStringToObject(q, "org", V.ex.org);
    cJSON_AddNumberToObject(q, "at", (double)V.ex.at);
    a = cJSON_AddArrayToObject(q, "to");
    for (int i = 0; i < V.ex.n; i++) {
        cJSON *n = cJSON_CreateObject();
        cJSON_AddStringToObject(n, "name", V.ex.to[i].name);
        cJSON_AddStringToObject(n, "host", V.ex.to[i].host);
        cJSON_AddNumberToObject(n, "ms", V.ex.to[i].ms);
        cJSON_AddItemToArray(a, n);
    }
    cJSON_AddBoolToObject(o, "config_bad", cfg_bad());
    { cJSON *c = cfg_get("screen"); cJSON_AddItemToObject(o, "screen", c ? c : cJSON_CreateObject()); }
    cJSON_AddItemToObject(o, "probes", probes());
    cJSON_AddBoolToObject(o, "guest_today", C.guest_off > time(NULL));
    cJSON_AddNumberToObject(o, "ssh", ssh);
    cJSON_AddNumberToObject(o, "adb", adb);
    if (FT.have) {
        q = cJSON_AddObjectToObject(o, "fota");       /* left out where there is nothing to block */
        cJSON_AddBoolToObject(q, "block", C.fota); cJSON_AddBoolToObject(q, "ok", FT.ok);
        cJSON_AddBoolToObject(q, "installing", FT.installing); cJSON_AddBoolToObject(q, "package", FT.package);
    }
    q = cJSON_AddObjectToObject(o, "sms");
    cJSON_AddBoolToObject(q, "guard", C.guard);
    cJSON_AddBoolToObject(q, "guarding", C.guard_old[0] != 0);
    cJSON_AddNumberToObject(q, "left", C.sms_old[0] && C.sms_until > time(NULL) ? (double)(C.sms_until - time(NULL)) : 0);
    cJSON_AddItemToObject(o, "select", select_of(0));   /* card 1, for Apps before 2.21 */
    a = cJSON_AddArrayToObject(o, "selects");
    for (int i = 0; i < N; i++) cJSON_AddItemToArray(a, select_of(i));
    q = cJSON_AddObjectToObject(o, "speed");
    cJSON_AddStringToObject(q, "stage", V.sp.stage);
    cJSON_AddStringToObject(q, "colo", V.sp.colo);
    cJSON_AddStringToObject(q, "country", V.sp.place);
    cJSON_AddStringToObject(q, "node", V.sp.node);
    cJSON_AddStringToObject(q, "line", V.sp_line >= 0 && V.sp.stage[0] ? ID[V.sp_line] : "");
    cJSON_AddNumberToObject(q, "down", (double)(long)(V.sp.down * 100 + .5) / 100);
    cJSON_AddNumberToObject(q, "up", (double)(long)(V.sp.up * 100 + .5) / 100);
    cJSON_AddNumberToObject(q, "ping", (double)(long)(V.sp.ping * 10 + .5) / 10);
    cJSON_AddNumberToObject(q, "jitter", (double)(long)(V.sp.jitter * 10 + .5) / 10);
    cJSON_AddNumberToObject(q, "used", (double)V.sp.used);
    cJSON_AddNumberToObject(q, "at", (double)V.sp_at);
    q = cJSON_AddObjectToObject(o, "job");
    cJSON_AddNumberToObject(q, "id", J.id);
    cJSON_AddStringToObject(q, "kind", KIND[J.kind]);
    cJSON_AddStringToObject(q, "state", STATE[J.state]);
    cJSON_AddStringToObject(q, "step", J.step);
    cJSON_AddNumberToObject(q, "percent", J.pct);
    cJSON_AddStringToObject(q, "error", J.err);
    cJSON_AddStringToObject(q, "line", J.kind == J_LINE || J.kind == J_CARD || J.kind == J_SCAN || J.kind == J_PICK || J.kind == J_APN ? ID[J.line] : "");
    cJSON_AddBoolToObject(q, "on", J.on);
    pthread_mutex_unlock(&mu);
    life_add(o);
    return o;
}
