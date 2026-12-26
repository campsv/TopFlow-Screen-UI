/* SPDX-License-Identifier: MIT
 * Looking after the devices at home, and the settings.
 *
 *   上网时间  each device: hours it may not go online (two windows, by weekday), minutes a day, a pause, a pass.
 *             mangle TFCARE, first in PREROUTING from the LAN, drops what such a device sends out of home (IPv6
 *             too). It keeps its address and its names, so it stays on the Wi-Fi and comes back by itself. The
 *             minutes are counted by stats.c: a minute with 30 KB or more.
 *   拦截      a second dnsmasq on <lan address>:5353 says "no such name" for ads and for harmful sites and asks the
 *             usual dnsmasq for the rest (the proxy's, while that is on). nat TFDNS, first in PREROUTING, sends the
 *             names devices at home ask there; IPv6 names are refused so they ask by IPv4. No dnsmasq answering:
 *             no redirect, so names never stop working because of this.
 *             Many Chinese apps look names up over HTTP with a service of their own ("HTTPDNS"), past any dnsmasq, and
 *             load their opening ads that way. With `http` on, those services are refused at once (nat TFHDNS), and
 *             such an app asks the ordinary way instead: that is what these libraries do when theirs is out of reach.
 *   备份      TopFlow's settings in one file: kept on the device in backups/ (once a week by itself, six at most),
 *             and in the app. Putting one back restarts this program.
 * Settings in care.json. Only what this file adds is taken away again. */
#define _GNU_SOURCE
#include "care.h"
#include "admin.h"
#include "dev.h"
#include "lan.h"
#include "life.h"
#include "net.h"
#include "stats.h"
#include "esim.h"
#include "proxy.h"
#include "rp.h"
#include "split.h"
#include "jsint.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static char g_kind[12];         /* 分流: the kind the screen's page is about */
static char g_rpg[64];          /* 分流: the group the screen's page is about */

extern char **environ;

#define MANY 32
#define DNSPORT 5353
#define KEEP 6
#define RECENT 30
#define NOPORT 5354              /* nobody listens there: what is sent to it is refused at once */
static char LAN[16] = "br-lan";

typedef struct { int on, days, from, to; } win_t;      /* days: bit 0 Monday .. bit 6 Sunday, of the evening it starts; from/to minutes of the day */
typedef struct {
    char mac[18];
    win_t w[2];
    int quota;                          /* minutes a day, 0 no limit */
    long pause, pass;                   /* until then: off / on whatever the rules say */
    int bday, bonus;                    /* extra minutes on that day */
    int noblock;                        /* 拦截 leaves it alone (mode 0) / looks after it (mode 1) */
    int off; char why[64];              /* now */
} rule_t;
static struct {
    int n; rule_t r[MANY];
    struct { int on, ads, bad, http, mode, upd_on; long updated; int count, ads_n, bad_n; } b;
    char view[18];
} C;
static struct {
    char lanip[16], lansub[24];
    int macok;                          /* iptables knows -m mac */
    char cut[MANY][18]; int ncut;       /* devices off now */
    char cutset[MANY * 36 + 8];
    int dns_up; pid_t dns_pid; char dns_up_to[32]; char dnsset[MANY * 20 + 64]; char dns_err[96];
    int updating; char upd_msg[96];
    int bday; long blocked; struct { char ip[16]; long n; } per[MANY]; int nper;
    struct { char name[64]; long n; } top[24]; int ntop;
    struct { char name[64], ip[16]; long t, n; } rec[RECENT]; int nrec;     /* turned away lately, newest first */
} V;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static int poke;
static char g_home[200], g_bin[200], g_conf[240];

/* the ads list that is there before any download: well-known ad and tracking servers only */
static const char *const BASE[] = {
    "doubleclick.net", "googlesyndication.com", "googleadservices.com", "adservice.google.com", "pagead2.googlesyndication.com",
    "ads.yahoo.com", "adnxs.com", "criteo.com", "taboola.com", "outbrain.com", "scorecardresearch.com", "moatads.com",
    "pos.baidu.com", "cpro.baidu.com", "mobads.baidu.com", "mobads-logs.baidu.com", "hm.baidu.com",
    "gdt.qq.com", "mi.gdt.qq.com", "adsmind.gdtimg.com", "pgdt.ugdtimg.com",
    "pangolin-sdk-toutiao.com", "pangolin-sdk-toutiao-b.com", "ad.xiaomi.com", "ad.mi.com", "tracking.miui.com",
    "adsfs.oppomobile.com", "adx.ads.oppomobile.com", "ads.oppomobile.com", "adsfs.heytapimage.com",
    "ads.vivo.com.cn", "adlog.vivo.com.cn", "iadmat.cn", "union.baidu.com", "ulogs.umeng.com", "alog.umeng.com",
    "tanx.com", "mmstat.com", "miaozhen.com", "admaster.com.cn",
    /* the opening screens of apps: ad libraries and the apps' own ad servers */
    "pangolin-sdk-toutiao1.com", "pglstatp-toutiao.com", "pangolin.snssdk.com", "ad.toutiao.com", "dsp.toutiao.com", "e.qq.com", "ugdtimg.com", "pgdt.gtimg.cn", "lives.l.qq.com",
    "e.kuaishou.com", "e.kuaishou.cn", "adkwai.com", "mobads-pre-config.cdn.bcebos.com", "afd.baidu.com", "adx.ads.heytapmobi.com", "adsdk.vivo.com.cn", "adx-drcn.op.dbankcloud.cn",
    "sigmob.cn", "sigmob.com", "beizi.biz", "ad-scope.com.cn", "adn-plus.com.cn", "voiceads.cn", "rayjump.com", "applovin.com", "vungle.com", "unityads.unity3d.com",
    "iyes.youku.com", "ykad-gateway.youku.com", "cupid.iqiyi.com", "adimg.uve.weibo.com", "wbapp.uve.weibo.com", "sdkapp.uve.weibo.com", "bootpreload.uve.weibo.com",
    "adse.ximalaya.com", "adse.wsa.ximalaya.com", "ads.service.kugou.com", "mobilead.kuwo.cn", "rich.kuwo.cn", "iadmat.nosdn.127.net", "iadmusicmat.music.126.net",
    "optimus-ads.amap.com", "adlaunch.moji.com", "ad.api.moji.com", "ad.12306.cn", "ad.cmvideo.cn", "janapi.jd.com", "dsp-x.jd.com", "adashbc.ut.taobao.com",
};
/* The downloaded list holds these too, but people miss them: notifications of apps, signing in with this phone's number, Huawei's directory */
static const char *const SAFE[] = { "jpush.cn", "getui.com", "igexin.com", "msg.umengcloud.com", "id6.me", "opencloud.wostore.cn", "auth.wosms.cn", "grs.hicloud.com" };
/* HTTPDNS, by name and by address. WeChat's and WeCom's are left out on purpose: they have no opening ads, and messages matter more */
static const char *const HTTPDNS[] = {
    "httpdns.alicdn.com", "httpdns-api.aliyuncs.com", "httpdns-sc.aliyuncs.com", "resolvers-cn.httpdns.aliyuncs.com", "amdcopen.m.taobao.com", "httpdns.pro", "httpdns.baidu.com", "httpsdns.baidu.com",
    "httpdns.baidubce.com", "httpdns.bcelive.com", "httpdns.volcengineapi.com", "httpdns.c.cdnhwc2.com", "httpdns.bilivideo.com", "doh.iqiyi.com", "dns.jd.com", "httpdns.kg.qq.com", "httpdns.calorietech.com",
    "httpdns.meituan.com", "httpdnsmultiapi.meituan.com", "httpdnsmultiapivip.meituan.com", "dnspod.meituan.httpdns.qcloud.com", "httpdns.immomo.com", "httpdns.music.163.com", "music.httpdns.c.163.com",
    "lofter.httpdns.c.163.com", "httpdns.n.netease.com", "httpdns-sdk.n.netease.com", "httpdns.ocloud.oppomobile.com", "httpdns.push.oppomobile.com", "dns.weibo.cn",
};
static const char *const HTTPDNS_IP[] = {      /* a command line holds 400 bytes: a few at a time */
    "203.107.1.0/24,119.29.29.98,119.29.29.99,180.76.76.112,180.76.76.200,180.76.76.220",
    "101.124.19.122,103.224.222.208,202.90.108.13,202.90.110.46,59.111.239.61,59.111.239.62",
    "115.236.121.51,115.236.121.195,39.97.128.148,39.97.130.51,118.89.204.198",
};

static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
static long now(void) { return stats_now(); }
static struct tm loc(long t) { struct tm m; time_t x = (time_t)t; localtime_r(&x, &m); return m; }
static int ymd(long t) { struct tm m = loc(t); return (m.tm_year + 1900) * 10000 + (m.tm_mon + 1) * 100 + m.tm_mday; }
static const char *tool(const char *name)
{
    static __thread char p[4][40];
    static __thread int n;
    static const char *const D[] = { "/sbin/", "/usr/sbin/", "/bin/", "/usr/bin/" };
    char t[40];
    for (size_t i = 0; i < 4; i++) {
        snprintf(t, sizeof t, "%s%s", D[i], name);
        if (!access(t, X_OK)) { char *o = p[n++ % 4]; snprintf(o, 40, "%s", t); return o; }
    }
    return NULL;
}
static int sh(char *out, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int sh(char *out, size_t cap, const char *fmt, ...)
{
    char line[400], drop[512], *argv[48], *s_ = NULL;
    int n = 0;
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    for (char *w = strtok_r(line, " ", &s_); w && n < 47; w = strtok_r(NULL, " ", &s_)) argv[n++] = w;
    argv[n] = NULL;
    if (!n || !(argv[0] = (char *)tool(argv[0]))) return -1;
    return run_read(argv, out ? out : drop, out ? cap : sizeof drop, 30) >= 0 ? 0 : -1;
}
#define SH(...) sh(NULL, 0, __VA_ARGS__)
static int mac_ok(const char *m) { if (!m || strlen(m) != 17) return 0; for (int i = 0; i < 17; i++) if (i % 3 == 2 ? m[i] != ':' : !isxdigit((unsigned char)m[i])) return 0; return 1; }
static void lower(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }
static int num(cJSON *o, const char *k, int d) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valueint : cJSON_IsBool(v) ? cJSON_IsTrue(v) : d; }
static char *slurp(const char *p, size_t max, size_t *len)
{
    FILE *f = fopen(p, "re");
    char *b;
    size_t n;
    if (!f) return NULL;
    if (!(b = malloc(max + 1))) { fclose(f); return NULL; }
    n = fread(b, 1, max, f);
    fclose(f);
    b[n] = 0;
    if (len) *len = n;
    return b;
}
static int put(const char *p, const char *b, size_t n)        /* whole or not at all. 0 ok */
{
    char tmp[300];
    int fd, ok;
    snprintf(tmp, sizeof tmp, "%s.new", p);
    if ((fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)) < 0) return -1;
    ok = write(fd, b, n) == (ssize_t)n && !fsync(fd);
    close(fd);
    if (!ok || rename(tmp, p)) { unlink(tmp); return -1; }
    return 0;
}
/* ------------------------------------------------ settings */

static void save(void)                  /* mu held */
{
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "devices"), *q, *w;
    char *b;
    for (int i = 0; i < C.n; i++) {
        rule_t *r = &C.r[i];
        q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "mac", r->mac);
        w = cJSON_AddArrayToObject(q, "win");
        for (int k = 0; k < 2; k++) {
            cJSON *x = cJSON_CreateObject();
            cJSON_AddBoolToObject(x, "on", r->w[k].on); cJSON_AddNumberToObject(x, "days", r->w[k].days);
            cJSON_AddNumberToObject(x, "from", r->w[k].from); cJSON_AddNumberToObject(x, "to", r->w[k].to);
            cJSON_AddItemToArray(w, x);
        }
        cJSON_AddNumberToObject(q, "quota", r->quota);
        cJSON_AddNumberToObject(q, "pause", (double)r->pause); cJSON_AddNumberToObject(q, "pass", (double)r->pass);
        cJSON_AddNumberToObject(q, "bday", r->bday); cJSON_AddNumberToObject(q, "bonus", r->bonus);
        cJSON_AddBoolToObject(q, "noblock", r->noblock);
        cJSON_AddItemToArray(a, q);
    }
    q = cJSON_AddObjectToObject(o, "block");
    cJSON_AddBoolToObject(q, "on", C.b.on); cJSON_AddBoolToObject(q, "ads", C.b.ads); cJSON_AddBoolToObject(q, "bad", C.b.bad); cJSON_AddBoolToObject(q, "http", C.b.http);
    cJSON_AddNumberToObject(q, "mode", C.b.mode); cJSON_AddBoolToObject(q, "auto", C.b.upd_on);
    cJSON_AddNumberToObject(q, "updated", (double)C.b.updated); cJSON_AddNumberToObject(q, "ads_n", C.b.ads_n); cJSON_AddNumberToObject(q, "bad_n", C.b.bad_n);
    b = cJSON_Print(o);
    cJSON_Delete(o);
    if (b) (void)put(g_conf, b, strlen(b));
    free(b);
}
static void load(void)
{
    char *b = slurp(g_conf, 65536, NULL);
    cJSON *o = b ? cJSON_Parse(b) : NULL, *q, *x;
    free(b);
    C.b.ads = C.b.bad = C.b.http = C.b.upd_on = 1;
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "devices")) {
        cJSON *m = cJSON_GetObjectItem(q, "mac");
        rule_t *r;
        int k = 0;
        if (C.n == MANY || !cJSON_IsString(m) || !mac_ok(m->valuestring)) continue;
        r = &C.r[C.n++];
        memset(r, 0, sizeof *r);
        snprintf(r->mac, sizeof r->mac, "%s", m->valuestring); lower(r->mac);
        cJSON_ArrayForEach(x, cJSON_GetObjectItem(q, "win")) if (k < 2) {
            r->w[k].on = num(x, "on", 0); r->w[k].days = num(x, "days", 127) & 127; r->w[k].from = num(x, "from", 0); r->w[k].to = num(x, "to", 0);
            if (r->w[k].from < 0 || r->w[k].from >= 1440 || r->w[k].to < 0 || r->w[k].to >= 1440) r->w[k].on = 0;
            k++;
        }
        r->quota = num(q, "quota", 0); if (r->quota < 0 || r->quota > 1440) r->quota = 0;
        r->pause = (long)cJSON_GetNumberValue(cJSON_GetObjectItem(q, "pause")); r->pass = (long)cJSON_GetNumberValue(cJSON_GetObjectItem(q, "pass"));
        if (r->pause < 0) r->pause = 0;
        if (r->pass < 0) r->pass = 0;
        r->bday = num(q, "bday", 0); r->bonus = num(q, "bonus", 0);
        r->noblock = num(q, "noblock", 0);
    }
    if ((q = cJSON_GetObjectItem(o, "block"))) {
        C.b.on = num(q, "on", 0); C.b.ads = num(q, "ads", 1); C.b.bad = num(q, "bad", 1); C.b.http = num(q, "http", 1); C.b.mode = num(q, "mode", 0) ? 1 : 0; C.b.upd_on = num(q, "auto", 1);
        C.b.updated = (long)cJSON_GetNumberValue(cJSON_GetObjectItem(q, "updated")); C.b.ads_n = num(q, "ads_n", 0); C.b.bad_n = num(q, "bad_n", 0);
    }
    cJSON_Delete(o);
}
static rule_t *find(const char *mac, int make)      /* mu held */
{
    for (int i = 0; i < C.n; i++) if (!strcasecmp(C.r[i].mac, mac)) return &C.r[i];
    if (!make || C.n == MANY) return NULL;
    memset(&C.r[C.n], 0, sizeof C.r[0]);
    snprintf(C.r[C.n].mac, sizeof C.r[0].mac, "%s", mac); lower(C.r[C.n].mac);
    C.r[C.n].w[0].days = C.r[C.n].w[1].days = 127;
    C.r[C.n].w[0].from = 22 * 60; C.r[C.n].w[0].to = 7 * 60;
    return &C.r[C.n++];
}
static void tidy(void)                  /* mu held: a rule that does nothing goes */
{
    long t = now();
    for (int i = 0; i < C.n; ) {
        rule_t *r = &C.r[i];
        if (!r->w[0].on && !r->w[1].on && !r->quota && r->pause <= t && r->pass <= t && !r->noblock && strcmp(C.view, r->mac)) { memmove(r, r + 1, sizeof *r * (size_t)(C.n - i - 1)); C.n--; }
        else i++;
    }
}

/* ------------------------------------------------ 上网时间 */

static int in_win(const win_t *w, struct tm *m)
{
    int at = m->tm_hour * 60 + m->tm_min, today = (m->tm_wday + 6) % 7, yday = (today + 6) % 7;
    if (!w->on || w->from == w->to) return 0;
    if (w->from < w->to) return (w->days >> today & 1) && at >= w->from && at < w->to;
    return ((w->days >> today & 1) && at >= w->from) || ((w->days >> yday & 1) && at < w->to);
}
static void hm(char *o, size_t cap, int m) { snprintf(o, cap, "%02d:%02d", m / 60 % 24, m % 60); }
static int off_now(rule_t *r, long t)    /* mu held; also says why */
{
    struct tm m = loc(t);
    char a[8], b[8];
    r->why[0] = 0;
    if (r->pause > t) { struct tm u = loc(r->pause); snprintf(r->why, sizeof r->why, "暂停至 %02d:%02d", u.tm_hour, u.tm_min); return 1; }
    if (r->pass > t) { struct tm u = loc(r->pass); snprintf(r->why, sizeof r->why, "放行至 %02d:%02d", u.tm_hour, u.tm_min); return 0; }
    for (int k = 0; k < 2; k++) if (in_win(&r->w[k], &m)) { hm(a, sizeof a, r->w[k].from); hm(b, sizeof b, r->w[k].to); snprintf(r->why, sizeof r->why, "时间安排 %s–%s", a, b); return 1; }
    if (r->quota) {
        int used = stats_minutes(r->mac), allow = r->quota + (r->bday == ymd(t) ? r->bonus : 0);
        if (used >= allow) { snprintf(r->why, sizeof r->why, "今天 %d 分钟已用尽", allow); return 1; }
        snprintf(r->why, sizeof r->why, "今天已用 %d 分钟，剩余 %d 分钟", used, allow - used);
    }
    return 0;
}
static void cut_off_all(void)
{
    while (!SH("iptables -t mangle -D PREROUTING -i %s -j TFCARE", LAN)) { }
    SH("iptables -t mangle -F TFCARE"); SH("iptables -t mangle -X TFCARE");
    while (!SH("ip6tables -t mangle -D PREROUTING -i %s -j TFCARE", LAN)) { }
    SH("ip6tables -t mangle -F TFCARE"); SH("ip6tables -t mangle -X TFCARE");
    V.cutset[0] = 0;
}
static void lan_addr(void)
{
    char r[2048], *p;
    if (sh(r, sizeof r, "ip -4 addr show dev %s", LAN)) return;
    if ((p = strstr(r, "inet "))) {
        char a[40], *sl;
        if (sscanf(p + 5, "%39s", a) == 1 && (sl = strchr(a, '/'))) {
            struct in_addr x;
            int bits = atoi(sl + 1);
            *sl = 0;
            if (inet_pton(AF_INET, a, &x) == 1 && bits >= 8 && bits <= 30) {
                uint32_t mask = ~0u << (32 - bits), net = ntohl(x.s_addr) & mask;
                struct in_addr n = { htonl(net) };
                snprintf(V.lanip, sizeof V.lanip, "%s", a);
                snprintf(V.lansub, sizeof V.lansub, "%s/%d", inet_ntoa(n), bits);
            }
        }
    }
}
static void times(void)
{
    char want[sizeof V.cutset] = "", cut[MANY][18], ips[MANY][16], r[4096];
    int n = 0, newly[MANY] = { 0 };
    long t = now();
    stats_host_t h[64];
    int nh = stats_hosts(h, 64);
    pthread_mutex_lock(&mu);
    for (int i = 0; i < C.n; i++) {
        rule_t *x = &C.r[i];
        int was = x->off;
        char nm[48];
        x->off = off_now(x, t);
        if (x->off) {
            ips[n][0] = 0;
            for (int k = 0; k < nh; k++) if (!strcasecmp(h[k].mac, x->mac)) snprintf(ips[n], 16, "%s", h[k].ip);
            memcpy(cut[n], x->mac, 18);
            newly[n] = !was;
            n++;
            snprintf(want + strlen(want), sizeof want - strlen(want), "%s%s ", x->mac, V.macok < 0 ? ips[n - 1] : "");     /* by address: again when it changes */
        }
        if (x->off != was) {
            snprintf(nm, sizeof nm, "%s", x->mac);
            for (int k = 0; k < nh; k++) if (!strcasecmp(h[k].mac, x->mac) && h[k].name[0]) snprintf(nm, sizeof nm, "%s", h[k].name);
            life_note("%s %s：%s", nm, x->off ? "断网" : "恢复上网", x->off ? x->why : "已到时");
        }
    }
    pthread_mutex_unlock(&mu);
    if (!n) { if (V.cutset[0]) cut_off_all(); V.ncut = 0; return; }
    if (!V.lansub[0]) lan_addr();
    if (!strcmp(want, V.cutset) && !sh(r, sizeof r, "iptables -t mangle -S PREROUTING") && strstr(r, "TFCARE")) return;
    cut_off_all();
    SH("iptables -t mangle -N TFCARE"); SH("ip6tables -t mangle -N TFCARE");
    for (int i = 0; i < n; i++) {
        int ok = 0;
        if (V.macok >= 0) {
            ok = !SH("iptables -t mangle -A TFCARE -m mac --mac-source %s ! -d %s -j DROP", cut[i], V.lansub[0] ? V.lansub : "192.168.0.0/16");
            if (!ok && !V.macok) V.macok = -1;
            else if (ok) V.macok = 1;
            if (ok) SH("ip6tables -t mangle -A TFCARE -m mac --mac-source %s -d 2000::/3 -j DROP", cut[i]);
        }
        if (!ok && ips[i][0]) SH("iptables -t mangle -A TFCARE -s %s ! -d %s -j DROP", ips[i], V.lansub[0] ? V.lansub : "192.168.0.0/16");
    }
    SH("iptables -t mangle -I PREROUTING 1 -i %s -j TFCARE", LAN);
    SH("ip6tables -t mangle -I PREROUTING 1 -i %s -j TFCARE", LAN);
    for (int i = 0; i < n; i++) if (newly[i] && ips[i][0] && tool("conntrack")) SH("conntrack -D -s %s", ips[i]);     /* what it had open stops too */
    snprintf(V.cutset, sizeof V.cutset, "%s", want);
    V.ncut = n;
}

/* ------------------------------------------------ 拦截: lists */

static int domain_ok(const char *d)
{
    size_t n = strlen(d);
    if (n < 3 || n > 200 || !strchr(d, '.') || d[0] == '.' || d[n - 1] == '.') return 0;
    for (; *d; d++) if (!isalnum((unsigned char)*d) && *d != '-' && *d != '.' && *d != '_') return 0;
    return 1;
}
static int under(const char *d, const char *top) { size_t n = strlen(d), m = strlen(top); return n >= m && !strcmp(d + n - m, top) && (n == m || d[n - m - 1] == '.'); }
static int safe(const char *d)          /* one of SAFE, below one, or above one: that rule would hold it as well */
{
    for (size_t i = 0; i < sizeof SAFE / sizeof SAFE[0]; i++) if (under(d, SAFE[i]) || under(SAFE[i], d)) return 1;
    return 0;
}
/* A list in any of the usual shapes (address=/x/, server=/x/, hosts lines, bare names) into address=/x/ lines. Count, -1 */
static int normalise(const char *in, const char *out, int most)
{
    FILE *f = fopen(in, "re"), *o;
    char l[600], d[256], tmp[300];
    int n = 0;
    if (!f) return -1;
    snprintf(tmp, sizeof tmp, "%s.new", out);
    if (!(o = fopen(tmp, "we"))) { fclose(f); return -1; }
    while (fgets(l, sizeof l, f) && n < most) {
        char *p = l, *e;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '!' || *p == '\n' || !*p) continue;
        d[0] = 0;
        if (!strncmp(p, "address=/", 9) || !strncmp(p, "server=/", 8) || !strncmp(p, "local=/", 7)) {
            p = strchr(p, '/') + 1;
            if ((e = strchr(p, '/'))) { size_t k = (size_t)(e - p); if (k < sizeof d) { memcpy(d, p, k); d[k] = 0; } }
        } else {
            char a[256], b[256];
            int k = sscanf(p, "%255s %255s", a, b);
            if (k == 2 && (!strcmp(a, "0.0.0.0") || !strcmp(a, "127.0.0.1") || !strcmp(a, "::") || !strcmp(a, "::1"))) snprintf(d, sizeof d, "%s", b);
            else if (k >= 1 && strspn(a, "0123456789.:") != strlen(a)) snprintf(d, sizeof d, "%s", a);
        }
        lower(d);
        if (!domain_ok(d) || !strcmp(d, "localhost") || !strcmp(d, "localhost.localdomain") || safe(d)) continue;
        fprintf(o, "address=/%s/\n", d);
        n++;
    }
    fclose(f);
    if (fflush(o) || fsync(fileno(o)) | fclose(o) || n < 10 || rename(tmp, out)) { unlink(tmp); return -1; }
    return n;
}
/* a list downloaded by a version that did not know SAFE yet: once, before it is used */
static void sift(void)
{
    char p[260], l[300];
    FILE *f;
    int hit = 0, n;
    snprintf(p, sizeof p, "%s/block/ads.conf", g_home);
    if (!(f = fopen(p, "re"))) return;
    while (!hit && fgets(l, sizeof l, f)) if (!strncmp(l, "address=/", 9)) { l[9 + strcspn(l + 9, "/\n")] = 0; hit = safe(l + 9); }
    fclose(f);
    if (hit && (n = normalise(p, p, 200000)) > 0) { pthread_mutex_lock(&mu); C.b.ads_n = n; save(); pthread_mutex_unlock(&mu); }
}
static int fetch(const char *url, const char *to)      /* curl to a file. 0 ok */
{
    const char *c = tool("curl");
    char *argv[] = { (char *)c, "-q", "-s", "-f", "-L", "--connect-timeout", "10", "--max-time", "120", "--max-filesize", "30000000", "-o", (char *)to, (char *)url, NULL };
    char out[256];
    if (!c) return -1;
    unlink(to);
    return run_read(argv, out, sizeof out, 130) >= 0 ? 0 : -1;
}
static int get_list(const char *const *urls, int nu, const char *name, int most)
{
    char tmp[260], out[260];
    int n = -1;
    snprintf(tmp, sizeof tmp, "%s/block/%s.dl", g_home, name);
    snprintf(out, sizeof out, "%s/block/%s.conf", g_home, name);
    for (int i = 0; i < nu && n < 0; i++) if (urls[i] && urls[i][0] && !fetch(urls[i], tmp)) n = normalise(tmp, out, most);
    unlink(tmp);
    return n;
}
static void *updater(void *x)
{
    static const char *ADS[] = { "https://anti-ad.net/adblock-for-dnsmasq.conf", "https://cdn.jsdelivr.net/gh/privacy-protection-tools/anti-AD@master/adblock-for-dnsmasq.conf",
                                 "https://raw.githubusercontent.com/privacy-protection-tools/anti-AD/master/adblock-for-dnsmasq.conf" };
    static const char *BAD[] = { "https://malware-filter.gitlab.io/malware-filter/urlhaus-filter-hosts.txt", "https://curbengh.github.io/malware-filter/urlhaus-filter-hosts.txt", "https://urlhaus.abuse.ch/downloads/hostfile/" };
    static const char *PHISH[] = { "https://malware-filter.gitlab.io/malware-filter/phishing-filter-hosts.txt", "https://curbengh.github.io/phishing-filter/phishing-filter-hosts.txt" };
    int a = -1, b = -1, ph = -1, ads, bad;
    char p[260];
    (void)x;
#ifdef LINK_TEST
    if (getenv("LINK_BLOCK_ADS")) { ADS[0] = getenv("LINK_BLOCK_ADS"); ADS[1] = ADS[2] = ""; }
    if (getenv("LINK_BLOCK_BAD")) { BAD[0] = getenv("LINK_BLOCK_BAD"); BAD[1] = BAD[2] = ""; PHISH[0] = PHISH[1] = ""; }
#endif
    pthread_mutex_lock(&mu); ads = C.b.ads; bad = C.b.bad; pthread_mutex_unlock(&mu);
    snprintf(p, sizeof p, "%s/block", g_home); (void)mkdir(p, 0755);
    if (ads) a = get_list(ADS, 3, "ads", 200000);
    if (bad) { b = get_list(BAD, 3, "bad", 150000); ph = get_list(PHISH, 2, "phish", 100000); }
    pthread_mutex_lock(&mu);
    if (a > 0) C.b.ads_n = a;
    if (b > 0 || ph > 0) C.b.bad_n = (b > 0 ? b : 0) + (ph > 0 ? ph : 0);
    if (a > 0 || b > 0 || ph > 0) { C.b.updated = now(); snprintf(V.upd_msg, sizeof V.upd_msg, "更新完成"); }
    else snprintf(V.upd_msg, sizeof V.upd_msg, "%s", "规则下载失败，使用内置规则，请稍后再试");
    if ((ads && a < 0) || (bad && b < 0 && ph < 0)) life_note("部分拦截规则下载失败");
    V.updating = 0;
    V.dnsset[0] = 0;                    /* dnsmasq reads the lists anew */
    save();
    poke = 1; pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    return NULL;
}
static void update_now(void)            /* mu held */
{
    pthread_t t;
    if (V.updating) return;
    V.updating = 1;
    snprintf(V.upd_msg, sizeof V.upd_msg, "%s", "正在下载规则");
    if (pthread_create(&t, NULL, updater, NULL)) V.updating = 0; else pthread_detach(t);
}

/* ------------------------------------------------ 拦截: the second dnsmasq */

static int dns_ask(const char *ip, int port, const char *name)    /* 1 an answer came */
{
    unsigned char q[300], r[600];
    size_t n = 12;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), got = 0;
    struct pollfd p;
    if (fd < 0) return 0;
    memset(q, 0, 12); q[0] = 0x4a; q[1] = 0x17; q[2] = 1; q[5] = 1;
    for (const char *s = name; *s && n < 250; ) {
        size_t l = strcspn(s, ".");
        q[n++] = (unsigned char)l; memcpy(q + n, s, l); n += l; s += l; if (*s) s++;
    }
    q[n++] = 0; q[n++] = 0; q[n++] = 1; q[n++] = 0; q[n++] = 1;
    inet_pton(AF_INET, ip, &a.sin_addr);
    if (sendto(fd, q, n, 0, (struct sockaddr *)&a, sizeof a) == (ssize_t)n) {
        p.fd = fd; p.events = POLLIN;
        if (poll(&p, 1, 2000) == 1 && recv(fd, r, sizeof r, 0) >= 12 && r[0] == 0x4a && r[1] == 0x17) got = 1;
    }
    close(fd);
    return got;
}
static void dns_stop(void)
{
    while (!SH("iptables -t nat -D PREROUTING -i %s -j TFDNS", LAN)) { }
    SH("iptables -t nat -F TFDNS"); SH("iptables -t nat -X TFDNS"); SH("iptables -t nat -F TFHDNS"); SH("iptables -t nat -X TFHDNS");
    while (!SH("iptables -D INPUT -i %s -j TFDNS_IN", LAN)) { }
    SH("iptables -F TFDNS_IN"); SH("iptables -X TFDNS_IN");
    while (!SH("ip6tables -D INPUT -i %s -j TFDNS6", LAN)) { }
    SH("ip6tables -F TFDNS6"); SH("ip6tables -X TFDNS6");
    if (V.dns_pid > 0) { kill(V.dns_pid, SIGTERM); for (int i = 0; i < 20 && waitpid(V.dns_pid, NULL, WNOHANG) == 0; i++) nap(100); kill(V.dns_pid, SIGKILL); (void)waitpid(V.dns_pid, NULL, WNOHANG); }
    V.dns_pid = 0;
    V.dns_up = 0;
    V.dnsset[0] = 0;
}
static int first_in_nat(void)           /* our redirect comes before anyone else's (the proxy's puts itself first too) */
{
    char r[8192], *p;
    if (sh(r, sizeof r, "iptables -t nat -S PREROUTING")) return 0;
    for (p = r; *p; p += strcspn(p, "\n"), p += *p == '\n') if (!strncmp(p, "-A ", 3)) return strstr(p, "-j TFDNS") && strcspn(p, "\n") > (size_t)(strstr(p, "-j TFDNS") - p);
    return 0;
}
static void dns(void)
{
    char want[sizeof V.dnsset], conf[260], logf[] = "/tmp/topflow-block.log", r[4096], up[32];
    int on, ads, bad, http, mode, n = 0;
    static int sifted;
    char ex[MANY][18];
    pthread_mutex_lock(&mu);
    on = C.b.on; ads = C.b.ads; bad = C.b.bad; http = C.b.ads && C.b.http; mode = C.b.mode;
    for (int i = 0; i < C.n; i++) if (C.r[i].noblock) memcpy(ex[n++], C.r[i].mac, 18);
    pthread_mutex_unlock(&mu);
    if (!on || !tool("dnsmasq")) { if (V.dns_pid || V.dnsset[0]) dns_stop(); if (on) snprintf(V.dns_err, sizeof V.dns_err, "%s", "系统未提供 dnsmasq"); return; }
    lan_addr();
    if (!V.lanip[0]) { snprintf(V.dns_err, sizeof V.dns_err, "%s", "未找到局域网地址"); return; }
    /* the proxy's names, while it takes the names */
    snprintf(up, sizeof up, "%s#53", V.lanip);
    if (!sh(r, sizeof r, "iptables -t nat -S TFPROXY") && strstr(r, "--to-ports 7874")) snprintf(up, sizeof up, "%s#7874", V.lanip);
    snprintf(want, sizeof want, "%s %s a%d b%d h%d m%d o%ld ", V.lanip, up, ads, bad, http, mode, admin_own_mark());
    for (int i = 0; i < n; i++) snprintf(want + strlen(want), sizeof want - strlen(want), "%s ", ex[i]);
    if (V.dns_pid > 0 && waitpid(V.dns_pid, NULL, WNOHANG) != 0) { V.dns_pid = 0; V.dnsset[0] = 0; life_note("拦截服务已停止，正在重新启动"); }
    if (!strcmp(want, V.dnsset)) { if (!first_in_nat()) { while (!SH("iptables -t nat -D PREROUTING -i %s -j TFDNS", LAN)) { } SH("iptables -t nat -I PREROUTING 1 -i %s -j TFDNS", LAN); } return; }
    dns_stop();
    if (!sifted) { sifted = 1; sift(); }
    {
        FILE *f;
        char base[260], own[260], hd[260];
        snprintf(base, sizeof base, "%s/block", g_home); (void)mkdir(base, 0755);
        snprintf(base, sizeof base, "%s/block/base.conf", g_home);
        if ((f = fopen(base, "we"))) { for (size_t i = 0; i < sizeof BASE / sizeof BASE[0]; i++) fprintf(f, "address=/%s/\n", BASE[i]); fclose(f); }
        snprintf(hd, sizeof hd, "%s/block/httpdns.conf", g_home);
        if ((f = fopen(hd, "we"))) { for (size_t i = 0; i < sizeof HTTPDNS / sizeof HTTPDNS[0]; i++) fprintf(f, "address=/%s/\n", HTTPDNS[i]); fclose(f); }
        snprintf(conf, sizeof conf, "%s/block/dnsmasq.conf", g_home);
        if (!(f = fopen(conf, "we"))) { snprintf(V.dns_err, sizeof V.dns_err, "%s", "设置文件写入失败"); return; }
        fprintf(f, "port=%d\nlisten-address=%s\nbind-interfaces\nno-resolv\nno-hosts\nno-poll\nno-negcache\ncache-size=2000\nserver=%s\nlog-queries\nlog-facility=%s\npid-file=/tmp/topflow-block.pid\nuser=root\n", DNSPORT, V.lanip, up, logf);
        if (ads) fprintf(f, "conf-file=%s\n", admin_own_list(base, own, sizeof own));
        if (http) fprintf(f, "conf-file=%s\n", admin_own_list(hd, own, sizeof own));
        if (admin_own_allow()) fprintf(f, "conf-file=%s\n", admin_own_allow());
        if (admin_own_block()) fprintf(f, "conf-file=%s\n", admin_own_block());
        snprintf(base, sizeof base, "%s/block/ads.conf", g_home); if (ads && !access(base, R_OK)) fprintf(f, "conf-file=%s\n", admin_own_list(base, own, sizeof own));
        snprintf(base, sizeof base, "%s/block/bad.conf", g_home); if (bad && !access(base, R_OK)) fprintf(f, "conf-file=%s\n", admin_own_list(base, own, sizeof own));
        snprintf(base, sizeof base, "%s/block/phish.conf", g_home); if (bad && !access(base, R_OK)) fprintf(f, "conf-file=%s\n", admin_own_list(base, own, sizeof own));
        fclose(f);
    }
    {
        char *argv[] = { (char *)tool("dnsmasq"), "-k", "-C", conf, NULL };
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        for (int i = 0; i < 3; i++) posix_spawn_file_actions_addopen(&fa, i, "/dev/null", O_RDWR, 0);
        if (posix_spawn(&V.dns_pid, argv[0], &fa, NULL, argv, environ)) V.dns_pid = 0;
        posix_spawn_file_actions_destroy(&fa);
    }
    for (int i = 0; i < 40 && V.dns_pid > 0 && !V.dns_up; i++) { nap(250); if (waitpid(V.dns_pid, NULL, WNOHANG) != 0) { V.dns_pid = 0; break; } V.dns_up = dns_ask(V.lanip, DNSPORT, "doubleclick.net"); }
    if (!V.dns_up) { snprintf(V.dns_err, sizeof V.dns_err, "%s", "拦截服务启动失败，网络正常，拦截未生效"); dns_stop(); snprintf(V.dnsset, sizeof V.dnsset, "%s", want); return; }
    V.dns_err[0] = 0;
    SH("iptables -N TFDNS_IN");
    SH("iptables -A TFDNS_IN -p udp --dport %d -j ACCEPT", DNSPORT); SH("iptables -A TFDNS_IN -p tcp --dport %d -j ACCEPT", DNSPORT);
    SH("iptables -I INPUT 1 -i %s -j TFDNS_IN", LAN);
    SH("iptables -t nat -N TFDNS"); SH("ip6tables -N TFDNS6");
    SH("iptables -t nat -N TFHDNS");
    if (http) {
        /* let in: the kernel itself refuses a port nobody listens on. Not REJECT: behind a bridge its answer goes out past the NAT, so the phone never knows it and waits */
        SH("iptables -A TFDNS_IN -p tcp --dport %d -j ACCEPT", NOPORT); SH("iptables -A TFDNS_IN -p udp --dport %d -j ACCEPT", NOPORT);
        for (size_t i = 0; i < sizeof HTTPDNS_IP / sizeof HTTPDNS_IP[0]; i++) {
            SH("iptables -t nat -A TFHDNS -p tcp -d %s -j REDIRECT --to-ports %d", HTTPDNS_IP[i], NOPORT);
            SH("iptables -t nat -A TFHDNS -p udp -d %s -j REDIRECT --to-ports %d", HTTPDNS_IP[i], NOPORT);
        }
        SH("iptables -t nat -A TFHDNS -p tcp -d 119.29.29.29 --dport 80 -j REDIRECT --to-ports %d", NOPORT);      /* also an ordinary name server: only its lookups over HTTP */
    }
    if (mode == 0) {                    /* every device but those left alone */
        for (int i = 0; i < n; i++) { SH("iptables -t nat -A TFDNS -m mac --mac-source %s -j RETURN", ex[i]); SH("ip6tables -A TFDNS6 -m mac --mac-source %s -j RETURN", ex[i]); }
        SH("iptables -t nat -A TFDNS -p udp --dport 53 -j DNAT --to-destination %s:%d", V.lanip, DNSPORT);
        SH("iptables -t nat -A TFDNS -p tcp --dport 53 -j DNAT --to-destination %s:%d", V.lanip, DNSPORT);
        SH("iptables -t nat -A TFDNS -j TFHDNS");
        SH("ip6tables -A TFDNS6 -p udp --dport 53 -j REJECT"); SH("ip6tables -A TFDNS6 -p tcp --dport 53 -j REJECT");
    } else for (int i = 0; i < n; i++) {    /* only those chosen */
        SH("iptables -t nat -A TFDNS -m mac --mac-source %s -p udp --dport 53 -j DNAT --to-destination %s:%d", ex[i], V.lanip, DNSPORT);
        SH("iptables -t nat -A TFDNS -m mac --mac-source %s -p tcp --dport 53 -j DNAT --to-destination %s:%d", ex[i], V.lanip, DNSPORT);
        SH("iptables -t nat -A TFDNS -m mac --mac-source %s -j TFHDNS", ex[i]);
        SH("ip6tables -A TFDNS6 -m mac --mac-source %s -p udp --dport 53 -j REJECT", ex[i]);
    }
    SH("iptables -t nat -I PREROUTING 1 -i %s -j TFDNS", LAN);
    SH("ip6tables -I INPUT 1 -i %s -j TFDNS6", LAN);
    if (tool("conntrack")) { SH("conntrack -D -p udp --dport 53"); }     /* names asked a moment ago would go on the old way */
    snprintf(V.dnsset, sizeof V.dnsset, "%s", want);
}

/* what was turned away: dnsmasq's log, read and emptied */
static void tally(void)
{
    static struct { char name[64], ip[16]; } last[64];
    static int nl;
    char l[700];
    int fd = open("/tmp/topflow-block.log", O_RDWR | O_CLOEXEC);
    FILE *f;
    long t = now();
    if (fd < 0) return;
    if (!(f = fdopen(fd, "r"))) { close(fd); return; }
    pthread_mutex_lock(&mu);
    if (V.bday != ymd(t)) { V.bday = ymd(t); V.blocked = 0; V.nper = 0; V.ntop = 0; V.nrec = 0; }
    while (fgets(l, sizeof l, f)) {
        char *p, name[64] = "", ip[16] = "";
        admin_dns_line(l);
        if ((p = strstr(l, " query[")) && (p = strchr(p, ' ')) && (p = strchr(p + 1, ' '))) {
            char *fr;
            if (sscanf(p + 1, "%63s", name) == 1 && (fr = strstr(p, " from ")) && sscanf(fr + 6, "%15s", ip) == 1) { snprintf(last[nl % 64].name, 64, "%s", name); snprintf(last[nl % 64].ip, 16, "%s", ip); nl++; }
            continue;
        }
        if (!(p = strstr(l, " config ")) || !strstr(p, " is ") || !(strstr(p, "NXDOMAIN") || strstr(p, "is 0.0.0.0") || strstr(p, "NODATA"))) continue;
        if (sscanf(p + 8, "%63s", name) != 1) continue;
        for (int k = 1; k <= 64 && k <= nl; k++) if (!strcmp(last[(nl - k) % 64].name, name)) { snprintf(ip, sizeof ip, "%s", last[(nl - k) % 64].ip); break; }
        if (!strcmp(ip, V.lanip)) continue;   /* our own look whether it answers */
        V.blocked++;
        if (domain_ok(name) && strlen(name) < 63) {   /* the newest first; one asked again moves up. A name cut short is no use here */
            int k;
            for (k = 0; k < V.nrec && (strcmp(V.rec[k].name, name) || strcmp(V.rec[k].ip, ip)); k++) { }
            long was = k < V.nrec ? V.rec[k].n : 0;
            if (k == V.nrec) { if (V.nrec < RECENT) V.nrec++; else k--; }
            memmove(V.rec + 1, V.rec, sizeof V.rec[0] * (size_t)k);
            snprintf(V.rec[0].name, sizeof V.rec[0].name, "%s", name); snprintf(V.rec[0].ip, sizeof V.rec[0].ip, "%s", ip); V.rec[0].t = t; V.rec[0].n = was + 1;
        }
        if (ip[0]) {
            int k;
            for (k = 0; k < V.nper && strcmp(V.per[k].ip, ip); k++) { }
            if (k == V.nper && V.nper < MANY) { snprintf(V.per[V.nper].ip, 16, "%s", ip); V.per[V.nper++].n = 0; }
            if (k < V.nper) V.per[k].n++;
        }
        {
            int k, lo = 0;
            for (k = 0; k < V.ntop && strcmp(V.top[k].name, name); k++) if (V.top[k].n < V.top[lo].n) lo = k;
            if (k < V.ntop) V.top[k].n++;
            else if (V.ntop < 24) { snprintf(V.top[V.ntop].name, 64, "%s", name); V.top[V.ntop++].n = 1; }
            else { snprintf(V.top[lo].name, 64, "%s", name); V.top[lo].n = 1; }
        }
    }
    pthread_mutex_unlock(&mu);
    if (ftruncate(fd, 0)) { }
    fclose(f);
}

/* ------------------------------------------------ 备份 */

static const char *const KEPT[][2] = {      /* where (h home, b next to the program), name */
    { "h", "topflow.conf" }, { "h", "config.json" }, { "h", "lan.json" }, { "h", "care.json" }, { "h", "ledger.json" },
    { "h", "proxy/proxy.json" }, { "h", "proxy/rules.json" }, { "h", "admin.json" }, { "h", "block/own.json" }, { "h", "scene.conf" }, { "b", "wallpaper.conf" }, { "b", "topflow-look" },
};
static void kept_path(int i, char *o, size_t cap) { snprintf(o, cap, "%s/%s", KEPT[i][0][0] == 'h' ? g_home : g_bin, KEPT[i][1]); }

cJSON *care_backup(void)
{
    cJSON *o = cJSON_CreateObject(), *f = NULL;
    char p[300], *b;
    long t = now();
    struct tm m = loc(t);
    char at[32];
    cJSON_AddNumberToObject(o, "topflow_backup", 1);
    cJSON_AddNumberToObject(o, "at", (double)t);
    snprintf(at, sizeof at, "%04d-%02d-%02d %02d:%02d", m.tm_year + 1900, m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min);
    cJSON_AddStringToObject(o, "when", at);
    f = cJSON_AddObjectToObject(o, "files");
    for (size_t i = 0; i < sizeof KEPT / sizeof KEPT[0]; i++) {
        size_t n = 0;
        kept_path((int)i, p, sizeof p);
        if ((b = slurp(p, 262144, &n))) { if (strlen(b) == n) cJSON_AddStringToObject(f, KEPT[i][1], b); free(b); }
    }
    return o;
}
static int snap(int by_itself)          /* a backup kept on the device. 0 ok */
{
    cJSON *o = care_backup();
    char p[300], *b;
    struct tm m = loc(now());
    int r;
    DIR *d;
    struct dirent *e;
    char names[64][40];
    int n = 0;
    snprintf(p, sizeof p, "%s/backups", g_home); (void)mkdir(p, 0700);
    cJSON_AddBoolToObject(o, "auto", by_itself);
    b = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    snprintf(p, sizeof p, "%s/backups/%04d%02d%02d-%02d%02d%02d.json", g_home, m.tm_year + 1900, m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec);
    r = b ? put(p, b, strlen(b)) : -1;
    free(b);
    snprintf(p, sizeof p, "%s/backups", g_home);
    if ((d = opendir(p))) {
        while ((e = readdir(d)) && n < 64) if (strlen(e->d_name) == 20 && strstr(e->d_name, ".json")) snprintf(names[n++], 40, "%s", e->d_name);
        closedir(d);
    }
    qsort(names, (size_t)n, sizeof names[0], (int (*)(const void *, const void *))strcmp);
    for (int i = 0; i + KEEP < n; i++) { snprintf(p, sizeof p, "%s/backups/%s", g_home, names[i]); unlink(p); }
    return r;
}
static int snap_name_ok(const char *s) { return s && strlen(s) == 20 && strspn(s, "0123456789-") == 15 && !strcmp(s + 15, ".json"); }
static cJSON *snaps(void)
{
    cJSON *a = cJSON_CreateArray();
    char p[300], names[64][40];
    int n = 0;
    DIR *d;
    struct dirent *e;
    snprintf(p, sizeof p, "%s/backups", g_home);
    if ((d = opendir(p))) { while ((e = readdir(d)) && n < 64) if (snap_name_ok(e->d_name)) snprintf(names[n++], 40, "%s", e->d_name); closedir(d); }
    qsort(names, (size_t)n, sizeof names[0], (int (*)(const void *, const void *))strcmp);
    for (int i = n - 1; i >= 0; i--) {
        cJSON *q = cJSON_CreateObject(), *o;
        char *b;
        snprintf(p, sizeof p, "%s/backups/%s", g_home, names[i]);
        b = slurp(p, 2 << 20, NULL);
        o = b ? cJSON_Parse(b) : NULL;
        free(b);
        cJSON_AddStringToObject(q, "name", names[i]);
        cJSON_AddNumberToObject(q, "at", cJSON_GetNumberValue(cJSON_GetObjectItem(o, "at")));
        cJSON_AddBoolToObject(q, "auto", cJSON_IsTrue(cJSON_GetObjectItem(o, "auto")));
        cJSON_AddNumberToObject(q, "files", cJSON_GetArraySize(cJSON_GetObjectItem(o, "files")));
        cJSON_Delete(o);
        cJSON_AddItemToArray(a, q);
    }
    return a;
}
static long newest_snap(void)
{
    cJSON *a = snaps();
    long t = cJSON_GetArraySize(a) ? (long)cJSON_GetNumberValue(cJSON_GetObjectItem(cJSON_GetArrayItem(a, 0), "at")) : 0;
    cJSON_Delete(a);
    return t;
}
static int json_ok(const char *s) { cJSON *o = cJSON_Parse(s); int ok = o != NULL; cJSON_Delete(o); return ok; }
static void *ender(void *x) { (void)x; nap(800); esim_stop(); return NULL; }
int care_restore(cJSON *o, const char **why)
{
    cJSON *f = cJSON_GetObjectItem(o, "files"), *e;
    char p[300], look[8] = "";
    int n = 0;
    pthread_t t;
    if (!cJSON_IsObject(o) || num(o, "topflow_backup", 0) != 1 || !cJSON_IsObject(f)) { *why = "非 TopFlow 备份文件"; return 400; }
    cJSON_ArrayForEach(e, f) {
        size_t i;
        for (i = 0; i < sizeof KEPT / sizeof KEPT[0] && strcmp(KEPT[i][1], e->string); i++) { }
        if (i == sizeof KEPT / sizeof KEPT[0] || !cJSON_IsString(e)) continue;
        if (KEPT[i][1][strlen(KEPT[i][1]) - 1] == 'n' && !json_ok(e->valuestring)) { *why = "未恢复：备份文件已损坏"; return 400; }
        n++;
    }
    if (!n) { *why = "备份内容为空"; return 400; }
    life_hold();                        /* from here on, the files are the backup's */
    stats_save();
    cJSON_ArrayForEach(e, f) {
        size_t i;
        for (i = 0; i < sizeof KEPT / sizeof KEPT[0] && strcmp(KEPT[i][1], e->string); i++) { }
        if (i == sizeof KEPT / sizeof KEPT[0] || !cJSON_IsString(e)) continue;
        if (!strcmp(KEPT[i][1], "topflow-look")) { snprintf(look, sizeof look, "%.7s", e->valuestring); if (atoi(look) == 9) continue; }
        kept_path((int)i, p, sizeof p);
        if (strchr(KEPT[i][1], '/')) { char d[300]; snprintf(d, sizeof d, "%s", p); *strrchr(d, '/') = 0; (void)mkdir(d, 0700); }
        (void)put(p, e->valuestring, strlen(e->valuestring));
    }
    if (look[0]) {                      /* the glass look needs its wallpaper next to the screen's program */
        int v = atoi(look);
        char wp[300], src[300], *b;
        size_t len = 0;
        snprintf(wp, sizeof wp, "%s/wallpaper.jpg", g_bin);
        if (v >= 1 && v <= 4) { snprintf(src, sizeof src, "%s/ui/wallpapers/%d.jpg", g_bin, v); if ((b = slurp(src, 4 << 20, &len))) { (void)put(wp, b, len); free(b); } }
        else if (v == 0) unlink(wp);
    }
    life_note("已从备份恢复，服务重新启动");
    if (!pthread_create(&t, NULL, ender, NULL)) pthread_detach(t);
    return 0;
}

/* ------------------------------------------------ the loop */

static void *worker(void *x)
{
    (void)x;
    for (int k = 0; ; k++) {
        struct timespec t;
        long w = now();
        times();
        dns();
        tally();
        pthread_mutex_lock(&mu);
        if (C.b.on && C.b.upd_on && !V.updating) {         /* the lists once a week, at night; at once when there are none */
            struct tm m = loc(w);
            if (!C.b.updated ? k % 90 == 1 : w - C.b.updated > 7 * 86400 && m.tm_hour >= 3 && m.tm_hour < 6) update_now();
        }
        pthread_mutex_unlock(&mu);
        if (k % 90 == 5 && w - newest_snap() > 7 * 86400) (void)snap(1);
        pthread_mutex_lock(&mu);
        clock_gettime(CLOCK_MONOTONIC, &t);
        t.tv_sec += getenv("LINK_QUICK") ? 1 : 20;
        while (!poke) if (pthread_cond_timedwait(&cv, &mu, &t)) break;
        poke = 0;
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}

void care_start(const char *home, const char *bin)
{
    pthread_t t;
    pthread_condattr_t a;
#ifdef LINK_TEST
    if (getenv("PROXY_LAN")) snprintf(LAN, sizeof LAN, "%s", getenv("PROXY_LAN"));
#endif
    snprintf(g_home, sizeof g_home, "%s", home);
    snprintf(g_bin, sizeof g_bin, "%s", bin);
    snprintf(g_conf, sizeof g_conf, "%s/care.json", home);
    load();
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &a);
    cut_off_all();                      /* what an older run left */
    while (!SH("iptables -t nat -D PREROUTING -i %s -j TFDNS", LAN)) { }
    SH("iptables -t nat -F TFDNS"); SH("iptables -t nat -X TFDNS"); SH("iptables -t nat -F TFHDNS"); SH("iptables -t nat -X TFHDNS");
    while (!SH("iptables -D INPUT -i %s -j TFDNS_IN", LAN)) { }
    while (!SH("ip6tables -D INPUT -i %s -j TFDNS6", LAN)) { }
    { char p[260]; FILE *f = fopen("/tmp/topflow-block.pid", "re"); int pid = 0; if (f) { if (fscanf(f, "%d", &pid) == 1 && pid > 1) { snprintf(p, sizeof p, "/proc/%d/cmdline", pid); char *c = slurp(p, 400, NULL); if (c && strstr(c, "dnsmasq")) kill(pid, SIGTERM); free(c); } fclose(f); } }
    if (pthread_create(&t, NULL, worker, NULL) == 0) pthread_detach(t);
}

/* ------------------------------------------------ answers */

static cJSON *rule_json(rule_t *r, const stats_host_t *h, long t)
{
    cJSON *q = cJSON_CreateObject(), *w;
    cJSON_AddStringToObject(q, "mac", r ? r->mac : h->mac);
    if (h) { cJSON_AddStringToObject(q, "name", h->name); cJSON_AddStringToObject(q, "ip", h->ip); cJSON_AddBoolToObject(q, "online", h->online); }
    cJSON_AddNumberToObject(q, "used", stats_minutes(r ? r->mac : h->mac));
    if (!r) { cJSON_AddBoolToObject(q, "off", 0); cJSON_AddStringToObject(q, "why", ""); cJSON_AddBoolToObject(q, "set", 0); return q; }
    cJSON_AddBoolToObject(q, "set", r->w[0].on || r->w[1].on || r->quota || r->pause > t || r->pass > t);
    cJSON_AddBoolToObject(q, "off", r->off); cJSON_AddStringToObject(q, "why", r->why);
    w = cJSON_AddArrayToObject(q, "win");
    for (int k = 0; k < 2; k++) {
        cJSON *x = cJSON_CreateObject();
        cJSON_AddBoolToObject(x, "on", r->w[k].on); cJSON_AddNumberToObject(x, "days", r->w[k].days); cJSON_AddNumberToObject(x, "from", r->w[k].from); cJSON_AddNumberToObject(x, "to", r->w[k].to);
        cJSON_AddItemToArray(w, x);
    }
    cJSON_AddNumberToObject(q, "quota", r->quota);
    cJSON_AddNumberToObject(q, "bonus", r->bday == ymd(t) ? r->bonus : 0);
    cJSON_AddNumberToObject(q, "pause", r->pause > t ? (double)r->pause : 0);
    cJSON_AddNumberToObject(q, "pass", r->pass > t ? (double)r->pass : 0);
    cJSON_AddBoolToObject(q, "noblock", r->noblock);
    return q;
}

cJSON *care_state(void)
{
    cJSON *o = cJSON_CreateObject(), *a, *q;
    stats_host_t h[64];
    int nh = stats_hosts(h, 64);
    long t = now();
    pthread_mutex_lock(&mu);
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddNumberToObject(o, "now", (double)t);
    a = cJSON_AddArrayToObject(o, "devices");             /* every device known, those with rules and those without */
    for (int i = 0; i < nh; i++) { rule_t *r = find(h[i].mac, 0); if (r) off_now(r, t); cJSON_AddItemToArray(a, rule_json(r, &h[i], t)); }
    for (int i = 0; i < C.n; i++) {
        int k;
        for (k = 0; k < nh && strcasecmp(h[k].mac, C.r[i].mac); k++) { }
        if (k == nh) { cJSON *x = rule_json(&C.r[i], NULL, t); cJSON_AddStringToObject(x, "name", ""); cJSON_AddItemToArray(a, x); }
    }
    q = cJSON_AddObjectToObject(o, "block");
    cJSON_AddBoolToObject(q, "on", C.b.on); cJSON_AddBoolToObject(q, "ads", C.b.ads); cJSON_AddBoolToObject(q, "bad", C.b.bad); cJSON_AddBoolToObject(q, "http", C.b.http);
    cJSON_AddNumberToObject(q, "mode", C.b.mode); cJSON_AddBoolToObject(q, "auto", C.b.upd_on);
    cJSON_AddBoolToObject(q, "running", V.dns_up); cJSON_AddStringToObject(q, "error", C.b.on ? V.dns_err : "");
    cJSON_AddNumberToObject(q, "updated", (double)C.b.updated); cJSON_AddBoolToObject(q, "updating", V.updating); cJSON_AddStringToObject(q, "message", V.upd_msg);
    cJSON_AddNumberToObject(q, "rules", (double)(sizeof BASE / sizeof BASE[0]) + (C.b.ads ? C.b.ads_n : 0) + (C.b.bad ? C.b.bad_n : 0));
    cJSON_AddNumberToObject(q, "today", V.bday == ymd(t) ? (double)V.blocked : 0);
    a = cJSON_AddArrayToObject(q, "top");
    {
        int idx[24], n = V.bday == ymd(t) ? V.ntop : 0;
        for (int i = 0; i < n; i++) idx[i] = i;
        for (int i = 1; i < n; i++) for (int k = i; k > 0 && V.top[idx[k]].n > V.top[idx[k - 1]].n; k--) { int x = idx[k]; idx[k] = idx[k - 1]; idx[k - 1] = x; }
        for (int i = 0; i < n && i < 10; i++) { cJSON *x = cJSON_CreateObject(); cJSON_AddStringToObject(x, "name", V.top[idx[i]].name); cJSON_AddNumberToObject(x, "n", (double)V.top[idx[i]].n); cJSON_AddItemToArray(a, x); }
    }
    a = cJSON_AddArrayToObject(q, "recent");
    for (int i = 0; i < V.nrec && V.bday == ymd(t); i++) {
        cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "name", V.rec[i].name); cJSON_AddStringToObject(x, "ip", V.rec[i].ip); cJSON_AddNumberToObject(x, "t", (double)V.rec[i].t); cJSON_AddNumberToObject(x, "n", (double)V.rec[i].n);
        for (int k = 0; k < nh; k++) if (!strcmp(h[k].ip, V.rec[i].ip)) { cJSON_AddStringToObject(x, "dev", h[k].name); break; }
        cJSON_AddItemToArray(a, x);
    }
    cJSON_AddItemToObject(q, "allow", admin_own_allowed());
    a = cJSON_AddArrayToObject(q, "devices");
    for (int i = 0; i < V.nper && V.bday == ymd(t); i++) {
        cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "ip", V.per[i].ip); cJSON_AddNumberToObject(x, "n", (double)V.per[i].n);
        for (int k = 0; k < nh; k++) if (!strcmp(h[k].ip, V.per[i].ip)) { cJSON_AddStringToObject(x, "mac", h[k].mac); cJSON_AddStringToObject(x, "name", h[k].name); }
        cJSON_AddItemToArray(a, x);
    }
    pthread_mutex_unlock(&mu);
    cJSON_AddItemToObject(o, "backups", snaps());
    return o;
}

void care_widget(cJSON *o)
{
    long t = now();
    int off = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < C.n; i++) off += C.r[i].off;
    cJSON_AddNumberToObject(o, "blocked", C.b.on && V.bday == ymd(t) ? (double)V.blocked : -1);
    cJSON_AddNumberToObject(o, "paused", off);
    pthread_mutex_unlock(&mu);
}

static int hhmm(cJSON *v) { return cJSON_IsNumber(v) && v->valueint >= 0 && v->valueint < 1440 ? v->valueint : -1; }
int care_post(const char *path, cJSON *body, const char **why)
{
    cJSON *m = cJSON_GetObjectItemCaseSensitive(body, "mac"), *v;
    char mac[24] = "";
    long t = now();
    rule_t *r = NULL;
    int rc = 0;
    if (!strcmp(path, "/care/restore")) {
        cJSON *n = cJSON_GetObjectItemCaseSensitive(body, "name");
        if (cJSON_IsString(n)) {
            char p[300], *b;
            cJSON *o;
            if (!snap_name_ok(n->valuestring)) { *why = "备份不存在"; return 404; }
            snprintf(p, sizeof p, "%s/backups/%s", g_home, n->valuestring);
            if (!(b = slurp(p, 2 << 20, NULL))) { *why = "备份不存在"; return 404; }
            o = cJSON_Parse(b); free(b);
            rc = care_restore(o, why);
            cJSON_Delete(o);
            return rc;
        }
        return care_restore(cJSON_GetObjectItemCaseSensitive(body, "backup"), why);
    }
    if (!strcmp(path, "/care/snap")) { if (snap(0)) { *why = "保存失败，存储空间可能不足"; return 507; } return 0; }
    if (!strcmp(path, "/care/snapdel")) {
        cJSON *n = cJSON_GetObjectItemCaseSensitive(body, "name");
        char p[300];
        if (!cJSON_IsString(n) || !snap_name_ok(n->valuestring)) { *why = "备份不存在"; return 404; }
        snprintf(p, sizeof p, "%s/backups/%s", g_home, n->valuestring);
        if (unlink(p)) { *why = "备份不存在"; return 404; }
        return 0;
    }
    if (!strcmp(path, "/care/rpview")) {            /* 分流 on the screen: which group the next page is about, or just a page to go to */
        cJSON *k = cJSON_GetObjectItemCaseSensitive(body, "g");
        if (cJSON_IsString(k)) { if (strlen(k->valuestring) >= sizeof g_rpg) { *why = "策略组不存在"; return 400; } pthread_mutex_lock(&mu); snprintf(g_rpg, sizeof g_rpg, "%s", k->valuestring); pthread_mutex_unlock(&mu); }
        return 0;
    }
    if (!strcmp(path, "/care/splitview")) {         /* which kind the screen's next page is about */
        cJSON *k = cJSON_GetObjectItemCaseSensitive(body, "id");
        if (!cJSON_IsString(k) || strlen(k->valuestring) >= sizeof g_kind) { *why = "分类不存在"; return 400; }
        pthread_mutex_lock(&mu); snprintf(g_kind, sizeof g_kind, "%s", k->valuestring); pthread_mutex_unlock(&mu);
        return 0;
    }
    if (cJSON_IsString(m)) { snprintf(mac, sizeof mac, "%s", m->valuestring); lower(mac); }
    pthread_mutex_lock(&mu);
    if (!strcmp(path, "/care/block")) {
        int was = C.b.on;
        if ((v = cJSON_GetObjectItemCaseSensitive(body, "on")) && cJSON_IsBool(v)) C.b.on = cJSON_IsTrue(v);
        if ((v = cJSON_GetObjectItemCaseSensitive(body, "ads")) && cJSON_IsBool(v)) C.b.ads = cJSON_IsTrue(v);
        if ((v = cJSON_GetObjectItemCaseSensitive(body, "bad")) && cJSON_IsBool(v)) C.b.bad = cJSON_IsTrue(v);
        if ((v = cJSON_GetObjectItemCaseSensitive(body, "http")) && cJSON_IsBool(v)) C.b.http = cJSON_IsTrue(v);
        if ((v = cJSON_GetObjectItemCaseSensitive(body, "auto")) && cJSON_IsBool(v)) C.b.upd_on = cJSON_IsTrue(v);
        if ((v = cJSON_GetObjectItemCaseSensitive(body, "mode")) && cJSON_IsNumber(v)) {
            if (v->valueint != C.b.mode) for (int i = 0; i < C.n; i++) C.r[i].noblock = 0;     /* the list meant the other thing */
            C.b.mode = v->valueint ? 1 : 0;
        }
        if (C.b.on != was) life_note("广告拦截%s", C.b.on ? "已打开" : "已关闭");
        if (C.b.on && !was && !C.b.updated) update_now();
    } else if (!strcmp(path, "/care/allow")) {     /* name, on: never turned away, whatever a list says */
        cJSON *nm = cJSON_GetObjectItemCaseSensitive(body, "name");
        v = cJSON_GetObjectItemCaseSensitive(body, "on");
        if (!cJSON_IsString(nm) || !cJSON_IsBool(v)) { *why = "缺少内容"; rc = 400; }
        else rc = admin_own_let(nm->valuestring, cJSON_IsTrue(v), why);
    } else if (!strcmp(path, "/care/update")) {
        if (V.updating) { *why = "正在更新"; rc = 409; } else update_now();
    } else if (!mac_ok(mac)) { *why = "缺少设备参数"; rc = 400; }
    else if (!strcmp(path, "/care/view")) snprintf(C.view, sizeof C.view, "%s", mac);
    else if (!(r = find(mac, 1))) { *why = "最多 32 台"; rc = 409; }
    else if (!strcmp(path, "/care/time")) {        /* win [{on, days, from, to}], quota: only what is given changes */
        cJSON *w = cJSON_GetObjectItemCaseSensitive(body, "win"), *x;
        int k = 0;
        rule_t n = *r;
        cJSON_ArrayForEach(x, w) if (k < 2) {
            if ((v = cJSON_GetObjectItemCaseSensitive(x, "on")) && cJSON_IsBool(v)) n.w[k].on = cJSON_IsTrue(v);
            if ((v = cJSON_GetObjectItemCaseSensitive(x, "days")) && cJSON_IsNumber(v)) n.w[k].days = v->valueint & 127;
            if ((v = cJSON_GetObjectItemCaseSensitive(x, "from"))) { if (hhmm(v) < 0) rc = 400; else n.w[k].from = v->valueint; }
            if ((v = cJSON_GetObjectItemCaseSensitive(x, "to"))) { if (hhmm(v) < 0) rc = 400; else n.w[k].to = v->valueint; }
            if (n.w[k].on && (!n.w[k].days || n.w[k].from == n.w[k].to)) rc = 400;
            k++;
        }
        if ((v = cJSON_GetObjectItemCaseSensitive(body, "quota"))) { if (!cJSON_IsNumber(v) || v->valueint < 0 || v->valueint > 1440) rc = 400; else n.quota = v->valueint; }
        if (rc) *why = "时间无效";
        else *r = n;
    } else if (!strcmp(path, "/care/pause")) {     /* min: 0 no more pause, -1 till 7 tomorrow morning */
        v = cJSON_GetObjectItemCaseSensitive(body, "min");
        if (!cJSON_IsNumber(v) || v->valueint < -1 || v->valueint > 10080) { *why = "时间无效"; rc = 400; }
        else if (v->valueint == -1) { struct tm x = loc(t + (loc(t).tm_hour >= 7 ? 86400 : 0)); x.tm_hour = 7; x.tm_min = x.tm_sec = 0; x.tm_isdst = -1; r->pause = (long)mktime(&x); r->pass = 0; }
        else { r->pause = v->valueint ? t + v->valueint * 60L : 0; r->pass = 0; }
    } else if (!strcmp(path, "/care/pass")) {      /* min: on whatever the rules say, for so long; 0 the rules again */
        v = cJSON_GetObjectItemCaseSensitive(body, "min");
        if (!cJSON_IsNumber(v) || v->valueint < 0 || v->valueint > 1440) { *why = "时间无效"; rc = 400; }
        else { r->pass = v->valueint ? t + v->valueint * 60L : 0; r->pause = 0; }
    } else if (!strcmp(path, "/care/bonus")) {     /* min more today */
        v = cJSON_GetObjectItemCaseSensitive(body, "min");
        if (!cJSON_IsNumber(v) || v->valueint < -600 || v->valueint > 600) { *why = "时间无效"; rc = 400; }
        else { if (r->bday != ymd(t)) { r->bday = ymd(t); r->bonus = 0; } r->bonus += v->valueint; if (r->bonus < 0) r->bonus = 0; }
    } else if (!strcmp(path, "/care/blockdev")) {  /* on: this device's names go through 拦截 */
        v = cJSON_GetObjectItemCaseSensitive(body, "on");
        if (!cJSON_IsBool(v)) { *why = "缺少内容"; rc = 400; }
        else r->noblock = C.b.mode ? cJSON_IsTrue(v) : !cJSON_IsTrue(v);
    } else { *why = "不支持此功能"; rc = 404; }
    if (!rc) { tidy(); save(); poke = 1; pthread_cond_signal(&cv); }
    pthread_mutex_unlock(&mu);
    if (!rc && strcmp(path, "/care/view")) for (int i = 0; i < 40; i++) { nap(100); pthread_mutex_lock(&mu); int p = poke; pthread_mutex_unlock(&mu); if (!p) break; }
    if (!rc) nap(150);
    return rc;
}

/* ------------------------------------------------ the screen's pages */

typedef struct { char *b; size_t n, cap; cJSON *acts; } page_t;
static void P(page_t *p, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void P(page_t *p, const char *fmt, ...)
{
    va_list a;
    int l;
    va_start(a, fmt); l = vsnprintf(NULL, 0, fmt, a); va_end(a);
    if (l < 0) return;
    if (p->n + (size_t)l + 1 > p->cap) { size_t c = (p->cap + (size_t)l + 1) * 2; char *x = realloc(p->b, c); if (!x) return; p->b = x; p->cap = c; }
    va_start(a, fmt); vsnprintf(p->b + p->n, p->cap - p->n, fmt, a); va_end(a);
    p->n += (size_t)l;
}
static const char *E(char *o, size_t cap, const char *s)
{
    size_t n = 0;
    for (; *s && n + 7 < cap; s++) {
        const char *r = *s == '<' ? "&lt;" : *s == '>' ? "&gt;" : *s == '&' ? "&amp;" : *s == '\'' ? "&#39;" : *s == '"' ? "&quot;" : NULL;
        if (r) { size_t l = strlen(r); memcpy(o + n, r, l); n += l; } else o[n++] = *s;
    }
    o[n] = 0;
    return o;
}
static int act(page_t *p, const char *path, const char *confirm, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static int act(page_t *p, const char *path, const char *confirm, const char *fmt, ...)
{
    char body[400];
    va_list a;
    cJSON *q = cJSON_CreateObject();
    va_start(a, fmt); vsnprintf(body, sizeof body, fmt, a); va_end(a);
    cJSON_AddStringToObject(q, "path", path); cJSON_AddStringToObject(q, "body", body); cJSON_AddStringToObject(q, "confirm", confirm ? confirm : "");
    cJSON_AddItemToArray(p->acts, q);
    return cJSON_GetArraySize(p->acts) - 1;
}
static void sw(page_t *p, const char *label, const char *sub, int on, int a)
{
    char e[200];
    P(p, "<div class='rows'><a href='act:x:sa:%d' class='row'><span class='lab'>%s%s%s%s</span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a></div>",
      a, label, sub && sub[0] ? "<span class='st'>" : "", sub && sub[0] ? E(e, sizeof e, sub) : "", sub && sub[0] ? "</span>" : "", on ? "on" : "off");
}
static const char *dur(char *o, size_t cap, int m) { if (m >= 60) snprintf(o, cap, m % 60 ? "%d 小时 %d 分" : "%d 小时", m / 60, m % 60); else snprintf(o, cap, "%d 分钟", m); return o; }

static void page_time(page_t *p)
{
    cJSON *s = care_state(), *d;
    char e[120], a[40];
    int n = 0;
    P(p, "<div class='note'>为设备设定时间安排和时间额度。到时仅断开外网，之后自动恢复。</div>");
    cJSON_ArrayForEach(d, cJSON_GetObjectItem(s, "devices")) {
        const char *nm = cJSON_GetStringValue(cJSON_GetObjectItem(d, "name")), *mac = cJSON_GetStringValue(cJSON_GetObjectItem(d, "mac")), *why = cJSON_GetStringValue(cJSON_GetObjectItem(d, "why"));
        int off = cJSON_IsTrue(cJSON_GetObjectItem(d, "off")), set = cJSON_IsTrue(cJSON_GetObjectItem(d, "set")), used = js_int(cJSON_GetObjectItem(d, "used"));
        if (n == 24) break;
        if (!n) P(p, "<div class='grp'>");
        P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%s%s<span class='st'>%s</span></span><span class='liv'>%s</span></a>",
          act(p, "/care/view", NULL, "{\"mac\":\"%s\",\"go\":\"sttimedev.html\"}", mac), E(e, sizeof e, nm && nm[0] ? nm : mac), cJSON_IsTrue(cJSON_GetObjectItem(d, "online")) ? "" : "（离线）",
          off ? why : set ? (why && why[0] ? why : "已设规则，当前可上网") : (used ? (snprintf(a, sizeof a, "今天上网 %s", dur(e + 60, 60, used)), a) : "无限制"),
          off ? "断网中" : set ? "已设置" : "");
        n++;
    }
    if (n) P(p, "</div>");
    else P(p, "<div class='note'>暂无设备，请稍后查看。</div>");
    cJSON_Delete(s);
}
static void page_timedev(page_t *p)
{
    cJSON *s = care_state(), *d = NULL, *x, *w;
    char e[120], mac[20], a[40], b[40];
    int from = -1, to = -1, days = 0, quota, won, off;
    pthread_mutex_lock(&mu); snprintf(mac, sizeof mac, "%s", C.view); pthread_mutex_unlock(&mu);
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "devices")) if (!strcasecmp(cJSON_GetStringValue(cJSON_GetObjectItem(x, "mac")), mac)) d = x;
    if (!d) { P(p, "<div class='note'>未找到该设备。</div>"); cJSON_Delete(s); return; }
    w = cJSON_GetArrayItem(cJSON_GetObjectItem(d, "win"), 0);
    won = cJSON_IsTrue(cJSON_GetObjectItem(w, "on"));
    if (won) { from = js_int(cJSON_GetObjectItem(w, "from")); to = js_int(cJSON_GetObjectItem(w, "to")); days = js_int(cJSON_GetObjectItem(w, "days")); }
    quota = js_int(cJSON_GetObjectItem(d, "quota"));
    off = cJSON_IsTrue(cJSON_GetObjectItem(d, "off"));
    {
        const char *nm = cJSON_GetStringValue(cJSON_GetObjectItem(d, "name")), *why = cJSON_GetStringValue(cJSON_GetObjectItem(d, "why"));
        int used = js_int(cJSON_GetObjectItem(d, "used"));
        P(p, "<div class='card'><div class='srow%s'><span class='sval'>%s</span>%s</div><div class='sec'>%s · 今天上网 %s</div></div>", off ? " q-bad" : "", off ? "断网中" : "可上网", E(e, sizeof e, nm && nm[0] ? nm : mac), why && why[0] ? why : "无限制", dur(a, sizeof a, used));
    }
    {
        static const int F[] = { -1, 21 * 60, 22 * 60, 23 * 60 };
        static const char *const L[] = { "不断网", "21:00", "22:00", "23:00" };
        P(p, "<div class='group'>每晚断网，次日 7:00 恢复</div><div class='pad'><div class='seg seg4'>");
        for (int i = 0; i < 4; i++)
            P(p, "<a href='act:x:sa:%d' class='segc%s'>%s</a>", i ? act(p, "/care/time", NULL, "{\"mac\":\"%s\",\"win\":[{\"on\":true,\"from\":%d,\"to\":420,\"days\":%d}]}", mac, F[i], days ? days : 127) : act(p, "/care/time", NULL, "{\"mac\":\"%s\",\"win\":[{\"on\":false}]}", mac),
              (i ? won && from == F[i] && to == 420 : !won) ? " seg-on" : "", L[i]);
        P(p, "</div></div>");
        if (won && (to != 420 || (from != F[1] && from != F[2] && from != F[3]))) { hm(a, sizeof a, from); hm(b, sizeof b, to); P(p, "<div class='note'>当前为 %s–%s，由手机 App 设置。</div>", a, b); }
        if (won) {                      /* the actions numbered in the order they are shown */
            int a1 = act(p, "/care/time", NULL, "{\"mac\":\"%s\",\"win\":[{\"days\":127}]}", mac), a2 = act(p, "/care/time", NULL, "{\"mac\":\"%s\",\"win\":[{\"days\":79}]}", mac);
            P(p, "<div class='pad'><div class='seg seg2'><a href='act:x:sa:%d' class='segc%s'>每天</a><a href='act:x:sa:%d' class='segc%s'>仅上学日前一晚</a></div></div>", a1, days == 127 ? " seg-on" : "", a2, days == 79 ? " seg-on" : "");
        }
    }
    {
        static const int Q[] = { 0, 60, 120, 180, 240 };
        static const char *const L[] = { "不限", "1 小时", "2 小时", "3 小时", "4 小时" };
        P(p, "<div class='group'>每天上网时长</div><div class='pad'><div class='seg seg5'>");
        for (int i = 0; i < 5; i++) P(p, "<a href='act:x:sa:%d' class='segc%s'>%s</a>", act(p, "/care/time", NULL, "{\"mac\":\"%s\",\"quota\":%d}", mac, Q[i]), quota == Q[i] ? " seg-on" : "", L[i]);
        P(p, "</div></div>");
        if (quota && quota % 60) P(p, "<div class='note'>当前为每天 %s，由手机 App 设置。</div>", dur(a, sizeof a, quota));
    }
    P(p, "<div class='group'>临时</div>");
    if (cJSON_GetNumberValue(cJSON_GetObjectItem(d, "pause")) > 0 || cJSON_GetNumberValue(cJSON_GetObjectItem(d, "pass")) > 0)
        P(p, "<a href='act:x:sa:%d' class='btn'>取消暂停或放行</a>", act(p, "/care/pass", NULL, "{\"mac\":\"%s\",\"min\":0}", mac));
    if (!off) {
        P(p, "<a href='act:x:sa:%d' class='btn'>暂停上网 1 小时</a>", act(p, "/care/pause", NULL, "{\"mac\":\"%s\",\"min\":60}", mac));
        P(p, "<a href='act:x:sa:%d' class='btn'>暂停至次日 7:00</a>", act(p, "/care/pause", NULL, "{\"mac\":\"%s\",\"min\":-1}", mac));
    } else P(p, "<a href='act:x:sa:%d' class='btn'>放行 1 小时</a>", act(p, "/care/pass", NULL, "{\"mac\":\"%s\",\"min\":60}", mac));
    if (quota) P(p, "<a href='act:x:sa:%d' class='btn'>今天延长 30 分钟</a>", act(p, "/care/bonus", NULL, "{\"mac\":\"%s\",\"min\":30}", mac));
    P(p, "<div class='note'>按有流量的分钟计时。第二时间安排和按星期设置见手机 App。</div>");
    cJSON_Delete(s);
}
/* a name too long for one line beside a button: in two, at the dot or dash nearest to its middle */
static const char *two(char *o, size_t cap, const char *name)
{
    size_t n = strlen(name), at = 0;
    if (n > 24) for (size_t i = 1; i + 1 < n; i++) if ((name[i] == '.' || name[i] == '-') && labs((long)(i * 2) - (long)n) < labs((long)(at * 2) - (long)n)) at = i;
    if (at) snprintf(o, cap, "%.*s<br>%s", (int)at, name, name + at); else snprintf(o, cap, "%s", name);
    return o;
}
static void page_block(page_t *p)
{
    cJSON *s = care_state(), *b = cJSON_GetObjectItem(s, "block"), *x;
    char e[160], a[64];
    int on = cJSON_IsTrue(cJSON_GetObjectItem(b, "on")), mode = js_int(cJSON_GetObjectItem(b, "mode")), n = 0;
    long up = (long)cJSON_GetNumberValue(cJSON_GetObjectItem(b, "updated"));
    const char *err = cJSON_GetStringValue(cJSON_GetObjectItem(b, "error"));
    sw(p, "拦截广告和恶意网站", "对所有设备生效", on, act(p, "/care/block", on ? "再次轻点关闭拦截" : NULL, "{\"on\":%s}", on ? "false" : "true"));
    if (on) {
        if (err && err[0]) P(p, "<div class='card'><div class='srow q-bad'>%s</div></div>", E(e, sizeof e, err));
        else P(p, "<div class='grp'><div class='duo'><span class='dc'><span class='ck'>今天拦截</span><span class='cvs'>%.0f 次</span></span><span class='dc'><span class='ck'>规则</span><span class='cvs'>%.0f 条</span></span></div><div class='dend'></div></div>",
               cJSON_GetNumberValue(cJSON_GetObjectItem(b, "today")), cJSON_GetNumberValue(cJSON_GetObjectItem(b, "rules")));
        sw(p, "广告与跟踪", "", cJSON_IsTrue(cJSON_GetObjectItem(b, "ads")), act(p, "/care/block", NULL, "{\"ads\":%s}", cJSON_IsTrue(cJSON_GetObjectItem(b, "ads")) ? "false" : "true"));
        if (cJSON_IsTrue(cJSON_GetObjectItem(b, "ads"))) sw(p, "防止 App 绕过拦截", "减少 App 开屏广告", cJSON_IsTrue(cJSON_GetObjectItem(b, "http")), act(p, "/care/block", NULL, "{\"http\":%s}", cJSON_IsTrue(cJSON_GetObjectItem(b, "http")) ? "false" : "true"));
        sw(p, "恶意软件和诈骗网站", "", cJSON_IsTrue(cJSON_GetObjectItem(b, "bad")), act(p, "/care/block", NULL, "{\"bad\":%s}", cJSON_IsTrue(cJSON_GetObjectItem(b, "bad")) ? "false" : "true"));
        if (cJSON_IsTrue(cJSON_GetObjectItem(b, "updating"))) P(p, "<div class='note'>正在下载最新规则…</div>");
        else {
            struct tm m = loc(up);
            if (up) snprintf(a, sizeof a, "规则更新于 %d/%d %02d:%02d，每周自动更新", m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min); else snprintf(a, sizeof a, "%s", "当前使用内置规则");
            P(p, "<div class='note'>%s。%s</div><a href='act:x:sa:%d' class='btn'>立即更新规则</a>", a, E(e, sizeof e, cJSON_GetStringValue(cJSON_GetObjectItem(b, "message"))), act(p, "/care/update", NULL, "{}"));
        }
        {   /* an app that stopped working: what was turned away just now, and a tap lets it through */
            cJSON *al = cJSON_GetObjectItem(b, "allow"), *y;
            const char *seen[6];
            cJSON_ArrayForEach(x, cJSON_GetObjectItem(b, "recent")) {
                const char *nm = cJSON_GetStringValue(cJSON_GetObjectItem(x, "name")), *dv = cJSON_GetStringValue(cJSON_GetObjectItem(x, "dev"));
                struct tm m = loc((long)cJSON_GetNumberValue(cJSON_GetObjectItem(x, "t")));
                int dup = 0;
                char d[160];
                cJSON_ArrayForEach(y, al) if (cJSON_IsString(y) && under(nm, y->valuestring)) dup = 1;
                for (int i = 0; i < n; i++) dup |= !strcmp(seen[i], nm);
                if (dup) continue;
                if (n == 6) break;
                if (!n) P(p, "<div class='group'>最近拦截</div><div class='grp'>");
                seen[n++] = nm;
                P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%s<span class='st'>%02d:%02d%s%s</span></span><span class='liv'>放行</span></a>", act(p, "/care/allow", "再次轻点放行此网址", "{\"name\":\"%s\",\"on\":true}", nm),
                  two(e, sizeof e, nm), m.tm_hour, m.tm_min, dv && dv[0] ? "，" : "", E(d, sizeof d, dv ? dv : ""));
            }
            if (n) P(p, "</div><div class='note'>App 无法正常使用时，可在此放行。</div>");
            n = 0;
            cJSON_ArrayForEach(y, al) {
                if (!cJSON_IsString(y) || n == 10) continue;
                if (!n++) P(p, "<div class='group'>已放行</div><div class='grp'>");
                P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%s</span><span class='liv'>移除</span></a>", act(p, "/care/allow", "再次轻点移除放行", "{\"name\":\"%s\",\"on\":false}", y->valuestring), two(e, sizeof e, y->valuestring));
            }
            if (n) P(p, "</div>");
        }
        {
            int a1 = act(p, "/care/block", NULL, "{\"mode\":0}"), a2 = act(p, "/care/block", NULL, "{\"mode\":1}");
            P(p, "<div class='group'>适用设备</div><div class='pad'><div class='seg seg2'><a href='act:x:sa:%d' class='segc%s'>全部设备</a><a href='act:x:sa:%d' class='segc%s'>仅已打开的设备</a></div></div>", a1, mode ? "" : " seg-on", a2, mode ? " seg-on" : "");
        }
        n = 0;
        cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "devices")) {
            const char *nm = cJSON_GetStringValue(cJSON_GetObjectItem(x, "name")), *mac = cJSON_GetStringValue(cJSON_GetObjectItem(x, "mac"));
            int nb = cJSON_IsTrue(cJSON_GetObjectItem(x, "noblock")), in = mode ? nb : !nb;
            if (n++ == 16) break;
            sw(p, E(e, sizeof e, nm && nm[0] ? nm : mac), cJSON_IsTrue(cJSON_GetObjectItem(x, "online")) ? "在线" : "离线", in, act(p, "/care/blockdev", NULL, "{\"mac\":\"%s\",\"on\":%s}", mac, in ? "false" : "true"));
        }
        P(p, "<div class='note'>部分开屏广告与 App 内容使用同一网址，或已存入手机，无法拦截。浏览器的“安全 DNS”会绕过拦截。</div>");
    }
    cJSON_Delete(s);
}
static void page_backup(page_t *p)
{
    cJSON *a = snaps(), *x;
    int n = 0;
    P(p, "<div class='note'>包含 TopFlow 全部设置，不含流量记录和原厂无线局域网设置。每周自动备份，最多保留 %d 份。</div>", KEEP);
    P(p, "<a href='act:x:sa:%d' class='btn'>立即备份</a>", act(p, "/care/snap", NULL, "{}"));
    cJSON_ArrayForEach(x, a) {
        long at = (long)cJSON_GetNumberValue(cJSON_GetObjectItem(x, "at"));
        struct tm m = loc(at);
        const char *nm = cJSON_GetStringValue(cJSON_GetObjectItem(x, "name"));
        char c[120];
        if (!n++) P(p, "<div class='group'>设备备份</div><div class='grp'>");
        snprintf(c, sizeof c, "%s", "服务将重新启动，再次轻点恢复");
        {
            int a1 = act(p, "/care/restore", c, "{\"name\":\"%s\"}", nm), a2 = act(p, "/care/snapdel", "再次轻点删除此备份", "{\"name\":\"%s\"}", nm);
            P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%d-%02d-%02d %02d:%02d<span class='st'>%s</span></span><span class='liv'>恢复</span></a><a href='act:x:sa:%d' class='li'><span class='lit'><span class='st'>删除此备份</span></span></a>",
              a1, m.tm_year + 1900, m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min, cJSON_IsTrue(cJSON_GetObjectItem(x, "auto")) ? "自动备份" : "手动备份", a2);
        }
    }
    if (n) P(p, "</div>");
    P(p, "<div class='note'>更换设备或重刷前，请在手机 App“设置 → 备份与恢复”中保存备份。</div>");
    cJSON_Delete(a);
}
/* ---- 分流: how traffic is shared out over the cards, all on one page. [[op0]] is card 1's carrier mark, drawn by the screen */
#define GO "<span class='go'>\xee\x80\x81</span>"     /* the arrow on a row that leads on, one of the screen's icons */
static const char *str(cJSON *o, const char *k) { const char *v = cJSON_GetStringValue(cJSON_GetObjectItem(o, k)); return v ? v : ""; }
static int card_at(const char *t) { return !strcmp(t, "5G") ? 0 : !strcmp(t, "4G1") ? 1 : !strcmp(t, "4G2") ? 2 : -1; }
static const char *way_name(const char *t, char *o, size_t cap)        /* a way in words, safe in a page */
{
    static const char Z[] = "走";
    int l;
    if (!strncmp(t, Z, strlen(Z))) t += strlen(Z);
    if ((l = card_at(t)) >= 0) snprintf(o, cap, "卡 %d", l + 1);
    else if (!t[0] || !strcmp(t, "direct") || !strcmp(t, "DIRECT")) snprintf(o, cap, "默认");
    else if (!strcmp(t, "proxy") || !strcmp(t, "节点")) snprintf(o, cap, "代理节点");
    else if (!strcmp(t, "block") || !strcmp(t, "REJECT")) snprintf(o, cap, "停用");
    else E(o, cap, !strncmp(t, "node:", 5) ? t + 5 : t);
    return o;
}
static const char *way_mark(const char *t, char *o, size_t cap)        /* the same with the carrier's mark ahead */
{
    char n[120];
    int l = card_at(t);
    way_name(t, n, sizeof n);
    if (l >= 0) snprintf(o, cap, "[[op%d]]%s", l, n); else snprintf(o, cap, "%s", n);
    return o;
}
static const char *node_card(const char *t, char *o, size_t cap)       /* whose data a node costs */
{
    int l = card_at(t);
    if (l >= 0) snprintf(o, cap, "流量计入卡 %d", l + 1); else snprintf(o, cap, "%s", !strcmp(t, "all") ? "流量由多张卡分担" : "经代理节点出口");
    return o;
}
static void split_busy(page_t *p, cJSON *s)
{
    char e[260];
    const char *st = str(cJSON_GetObjectItem(s, "job"), "step"), *er = str(s, "error");
    if (st[0]) P(p, "<div class='card'><div class='srow'>%s…</div></div>", E(e, sizeof e, st));
    else if (er[0]) P(p, "<div class='card'><div class='srow q-bad'>操作失败</div><div class='sec'>%s</div></div>", E(e, sizeof e, er));
}
static void kind_when_down(cJSON *k, char *o, size_t cap)       /* what happens when its way is down */
{
    const char *to = str(k, "to");
    cJSON *t;
    int n = 0;
    char w[120];
    o[0] = 0;
    if (cJSON_IsTrue(cJSON_GetObjectItem(k, "stop"))) { snprintf(o, cap, cJSON_IsTrue(cJSON_GetObjectItem(k, "waiting")) ? (!strcmp(to, "proxy") ? "代理未打开，暂时停用" : "SIM 卡未连接，暂时停用") : "断线时停用，不切换出口"); return; }
    if (cJSON_IsTrue(cJSON_GetObjectItem(k, "waiting"))) snprintf(o, cap, !strcmp(to, "proxy") ? "代理未打开，" : "SIM 卡未连接，");
    else if (!to[0] || !strcmp(to, "block") || !strcmp(to, "own")) return;
    else snprintf(o, cap, !strcmp(to, "proxy") ? "代理关闭时" : "断线时");
    if (!cJSON_IsTrue(cJSON_GetObjectItem(k, "main"))) { snprintf(o + strlen(o), cap - strlen(o), "%s", cJSON_IsTrue(cJSON_GetObjectItem(k, "waiting")) ? "暂时跟随国内和国外" : "跟随国内和国外"); return; }
    snprintf(o + strlen(o), cap - strlen(o), "%s", cJSON_IsTrue(cJSON_GetObjectItem(k, "waiting")) ? cJSON_GetArraySize(cJSON_GetObjectItem(k, "then")) ? "优先使用" : "使用" : !strcmp(to, "proxy") ? "使用" : "切换至");
    cJSON_ArrayForEach(t, cJSON_GetObjectItem(k, "then")) if (n++ < 3) snprintf(o + strlen(o), cap - strlen(o), "%s%s", n > 1 ? "，其次" : "", way_name(cJSON_GetStringValue(t) ? cJSON_GetStringValue(t) : "", w, sizeof w));
    if (!n) snprintf(o + strlen(o), cap - strlen(o), "默认");
}
static void kind_row(page_t *p, cJSON *k)
{
    const char *id = str(k, "id"), *to = str(k, "to");
    char d[200], w[160], e[120];
    int main_ = cJSON_IsTrue(cJSON_GetObjectItem(k, "main")), ac = act(p, "/care/splitview", NULL, "{\"id\":\"%s\",\"go\":\"stsplitto.html\"}", id);
    kind_when_down(k, d, sizeof d);
    if (!strcmp(to, "own")) E(w, sizeof w, str(k, "text"));
    else if (!to[0]) snprintf(w, sizeof w, "%s", !strcmp(id, "ai") ? "跟随国外" : main_ ? "默认" : "");
    else way_mark(to, w, sizeof w);
    P(p, "<a href='act:x:sa:%d' class='li w'><span class='lit'>%s%s%s%s</span><span class='liv%s'>%s" GO "</span></a>", ac, E(e, sizeof e, str(k, "name")), d[0] ? "<span class='st'>" : "", d, d[0] ? "</span>" : "", to[0] ? " ink" : "", w);
}
static void split_share(page_t *p, cJSON *b)
{
    cJSON *w = cJSON_GetObjectItem(b, "weights");
    int by = js_int(cJSON_GetObjectItem(b, "mode")), a1 = act(p, "/split/mode", NULL, "{\"mode\":\"share\",\"by\":1}"), a2 = act(p, "/split/mode", NULL, "{\"mode\":\"share\",\"by\":2}");
    char e[200];
    P(p, "<div class='pad'><div class='seg seg2'><a href='act:x:sa:%d' class='segc%s'>按连接</a><a href='act:x:sa:%d' class='segc%s'>按设备</a></div></div>", a1, by == 2 ? "" : " seg-on", a2, by == 2 ? " seg-on" : "");
    if (!cJSON_IsTrue(cJSON_GetObjectItem(b, "on"))) P(p, "<div class='card'><div class='srow'>当前未分流</div><div class='sec'>%s</div></div>", E(e, sizeof e, str(b, "why")[0] ? str(b, "why") : "正在检测各卡质量"));
    else {
        P(p, "<div class='grp'>");
        for (int i = 0; i < 3; i++) { int v = js_int(cJSON_GetArrayItem(w, i)); P(p, "<div class='li'><span class='lit'>[[op%d]]卡 %d</span><span class='liv'>%d%%</span></div><div class='meter k%d'><span style='width:%d%%'></span></div>", i, i + 1, v, i + 1, v); }
        P(p, "</div>");
    }
    if (cJSON_IsTrue(cJSON_GetObjectItem(b, "fell"))) P(p, "<div class='note'>系统不支持按连接分流，当前按设备分流。</div>");
    P(p, "<div class='note'>%s需先关闭聚合。</div>", by == 2 ? "每台设备固定使用一张卡，稳定性最佳。" : "优先使用速度快、稳定的卡。如网银、游戏频繁要求重新登录，请改为按设备。");
}
static const char *device_name(cJSON *cs, const char *mac)
{
    cJSON *d;
    cJSON_ArrayForEach(d, cJSON_GetObjectItem(cs, "devices")) if (!strcasecmp(str(d, "mac"), mac)) return str(d, "name")[0] ? str(d, "name") : mac;
    return mac;
}
static void split_strict(page_t *p, cJSON *s, int kind)
{
    cJSON *k;
    int on = cJSON_IsTrue(cJSON_GetObjectItem(s, "strict")), plain = 0;
    P(p, "<div class='rows'><a href='act:x:sa:%d' class='row'><span class='lab'>严格模式<span class='st'>指定的 SIM 卡断线或分流停止时断网，不切换出口</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a></div>",
        act(p, "/split/strict", NULL, "{\"on\":%s}", on ? "false" : "true"), on ? "on" : "off");
    if (!on) return;
    if (kind) cJSON_ArrayForEach(k, cJSON_GetObjectItem(s, "kinds")) plain |= cJSON_IsTrue(cJSON_GetObjectItem(k, "main")) && strcmp(str(k, "id"), "ai") && !str(k, "to")[0];
    if (plain) P(p, "<div class='note'>设为“默认”的流量跟随主卡，不受严格模式限制。</div>");
    if (!cJSON_IsTrue(cJSON_GetObjectItem(s, "guard")) && !str(cJSON_GetObjectItem(s, "job"), "kind")[0]) P(p, "<div class='note'>开机保护未生效，开机后至分流启动前仍使用默认出口。</div>");
}
static void page_split(page_t *p)
{
    static const char *const M[3][2] = { { "none", "不分流" }, { "kind", "按目的地" }, { "share", "均衡" } };
    cJSON *s = split_state(), *cs = care_state(), *k;
    const char *mode = str(s, "mode");
    char e[200], w[160], t[60];
    int a[3], n = 0, own = 0, cards = 0, kind = !strcmp(mode, "kind"), all = cJSON_IsTrue(cJSON_GetObjectItem(s, "all"));
    for (int i = 0; i < 3; i++) a[i] = act(p, "/split/mode", NULL, "{\"mode\":\"%s\"}", M[i][0]);
    P(p, "<div class='pad'><div class='seg seg3'>");
    for (int i = 0; i < 3; i++) P(p, "<a href='act:x:sa:%d' class='segc%s'>%s</a>", a[i], strcmp(mode, M[i][0]) ? "" : " seg-on", M[i][1]);
    P(p, "</div></div>");
    if (cJSON_IsTrue(cJSON_GetObjectItem(s, "cut"))) { char e[260]; P(p, "<div class='card'><div class='srow q-bad'>分流未运行，已断网</div><div class='sec'>%s</div></div>", str(s, "error")[0] ? E(e, sizeof e, str(s, "error")) : "正在自动重新启动。"); }
    else split_busy(p, s);
    if (cJSON_IsTrue(cJSON_GetObjectItem(s, "can_all")) && strcmp(mode, "share")) {
        int ac = act(p, "/split/all", NULL, "{\"on\":%s}", all ? "false" : "true");
        P(p, "<div class='rows'><a href='act:x:sa:%d' class='row'><span class='lab'>临时全部使用节点<span class='st%s'>%s</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a></div>",
            ac, all ? " q-warn" : "", all ? kind ? "已打开，以下设置暂停生效" : "已打开，国内网站也使用节点" : "国内和国外均使用节点", all ? "on" : "off");
    }
    if (!strcmp(mode, "none")) P(p, "<div class='note'>%s</div><div class='note'>按目的地：国外、AI、国内分别指定出口。<br>多卡均衡：多张卡同时使用，速度快的卡分配更多流量。</div>",
                                 all ? "当前均使用节点。" : cJSON_IsTrue(cJSON_GetObjectItem(s, "proxy_on")) ? "跟随代理：国内直连，国外使用节点。" : "均使用主卡，或聚合后的多张卡。");
    else if (!strcmp(mode, "share")) split_share(p, cJSON_GetObjectItem(s, "share"));
    else {
        P(p, "<div class='grp'>");
        cJSON_ArrayForEach(k, cJSON_GetObjectItem(s, "kinds")) if (cJSON_IsTrue(cJSON_GetObjectItem(k, "main"))) kind_row(p, k); else own += str(k, "to")[0] != 0;
        if (own) snprintf(t, sizeof t, "%d 类", own); else t[0] = 0;
        P(p, "<a href='act:x:sa:%d' class='li w'><span class='lit'>按应用分流<span class='st'>网银、游戏、视频单独指定出口</span></span><span class='liv'>%s" GO "</span></a></div>", act(p, "/care/rpview", NULL, "{\"go\":\"stsplitk.html\"}"), t);
        split_strict(p, s, 1);
    }
    P(p, "<div class='group'>单独设置的设备</div><div class='grp'>");
    cJSON_ArrayForEach(k, cJSON_GetObjectItem(s, "devices")) {
        cards |= card_at(str(k, "to")) >= 0;
        if (n++ >= 8) continue;
        way_mark(str(k, "to"), w, sizeof w);
        P(p, "<a href='act:x:egof:%s' class='li w'><span class='lit'>%s%s</span><span class='liv ink'>%s" GO "</span></a>", str(k, "mac"), E(e, sizeof e, device_name(cs, str(k, "mac"))), cJSON_IsTrue(cJSON_GetObjectItem(k, "cut")) ? "<span class='st'>未连接，已断网</span>" : cJSON_IsTrue(cJSON_GetObjectItem(k, "waiting")) ? "<span class='st'>未连接，跟随分流</span>" : "", w);
    }
    P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%s<span class='st'>为设备指定 SIM 卡，或排除分流</span></span><span class='liv'>" GO "</span></a></div>", act(p, "/care/rpview", NULL, "{\"go\":\"stsplitdev.html\"}"), n ? "选择其他设备" : "选择设备");
    if (!kind && cards) split_strict(p, s, 0);
    if (cJSON_IsTrue(cJSON_GetObjectItem(s, "made"))) {
        P(p, "<div class='group'>高级</div><div class='grp'>");
        P(p, "<a href='act:x:sa:%d' class='li w'><span class='lit'>规则与策略组</span><span class='liv'>%d 条" GO "</span></a>", act(p, "/care/rpview", NULL, "{\"go\":\"strp.html\"}"), js_int(cJSON_GetObjectItem(s, "rules")));
        if (kind) P(p, "<a href='act:x:sa:%d' class='li w'><span class='lit'>连接记录</span><span class='liv'>今天 %d 次" GO "</span></a>", act(p, "/care/rpview", NULL, "{\"go\":\"strpconns.html\"}"), js_int(cJSON_GetObjectItem(s, "hits")));
        P(p, "</div>");
    }
    if (kind) P(p, "<div class='note'>按网址和 IP 识别，无法识别 App。分流时仅使用 IPv4，最高网速可能降低。</div>");
    cJSON_Delete(cs);
    cJSON_Delete(s);
}
static void page_splitk(page_t *p)
{
    cJSON *s = split_state(), *k;
    P(p, "<div class='note'>未设置的应用跟随国内和国外。</div>");
    split_busy(p, s);
    P(p, "<div class='grp'>");
    cJSON_ArrayForEach(k, cJSON_GetObjectItem(s, "kinds")) if (!cJSON_IsTrue(cJSON_GetObjectItem(k, "main"))) kind_row(p, k);
    P(p, "</div>");
    cJSON_Delete(s);
}
static void page_splitto(page_t *p)     /* where one kind goes */
{
    static const char *const TO[] = { "", "5G", "4G1", "4G2", "proxy", "block" }, *const NAME[] = { "5G", "4G1", "4G2" };
    cJSON *s = split_state(), *x, *k = NULL;
    char id[12], e[200], w[160], d[200];
    int i = 0, up[3] = { 0 }, nodes = cJSON_IsTrue(cJSON_GetObjectItem(s, "nodes")), pon = cJSON_IsTrue(cJSON_GetObjectItem(s, "proxy_on")), strict = cJSON_IsTrue(cJSON_GetObjectItem(s, "strict")), ai, whole, main_;
    const char *to;
    pthread_mutex_lock(&mu); snprintf(id, sizeof id, "%s", g_kind); pthread_mutex_unlock(&mu);
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "kinds")) if (!strcmp(str(x, "id"), id)) k = x;
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "cards")) if (i < 3) up[i++] = cJSON_IsTrue(cJSON_GetObjectItem(x, "up"));
    if (!k) { P(p, "<div class='note'>请返回上一页重新选择分类。</div>"); cJSON_Delete(s); return; }
    to = str(k, "to"); ai = !strcmp(id, "ai"); whole = !strcmp(id, "cn") || !strcmp(id, "intl"); main_ = ai || whole;
    kind_when_down(k, d, sizeof d);
    if (str(k, "now")[0]) way_mark(str(k, "now"), w, sizeof w); else w[0] = 0;
    P(p, "<div class='card'><div class='srow'>%s</div><div class='sec'>%s%s%s%s</div></div>", E(e, sizeof e, str(k, "name")), w[0] ? "当前出口 " : "", w, w[0] && d[0] ? "。" : "", d);
    split_busy(p, s);
    P(p, "<div class='grp'>");
    for (i = 0; i < 6; i++) {
        int ac, l = card_at(TO[i]);
        if ((i == 4 && !nodes) || (i == 5 && whole)) continue;
        ac = act(p, "/split/to", NULL, "{\"id\":\"%s\",\"to\":\"%s\",\"go\":\"%s\"}", id, TO[i], main_ ? "stsplit.html" : "stsplitk.html");
        P(p, "<a href='act:x:sa:%d' class='pick'><span class='dot2%s'></span><span class='dn'>%s</span><span class='di'>%s</span></a>", ac, strcmp(to, TO[i]) ? "" : " on",
          i ? way_mark(TO[i], w, sizeof w) : ai ? "跟随国外" : whole ? "默认" : "跟随国内和国外",
          !i ? (ai ? "不单独分流" : whole ? "不单独分流，使用默认出口" : "不单独分流") : l >= 0 ? (up[l] ? NAME[l] : (snprintf(d, sizeof d, "%s，当前未连接", NAME[l]), d)) : i == 4 ? (pon ? node_card(str(s, "node_card"), d, sizeof d) : "代理未打开") : "无法打开");
    }
    P(p, "</div>");
    if (!strcmp(to, "own")) { P(p, "<div class='note'>当前使用自定义设置“%s”，选择上方选项将替换。</div>", E(e, sizeof e, str(k, "text"))); }
    P(p, "<div class='note'>%s</div>", !strcmp(id, "cn") ? "国内：中国的网址和 IP，DNS 经同一出口查询。" : !strcmp(id, "intl") ? strict ? "国外：国内以外的全部流量，DNS 经同一出口查询。" : "国外：国内以外的全部流量，DNS 经同一出口查询。指定 SIM 卡时，断线后先切换至国内出口，再切换至默认出口。" : ai ? "AI：ChatGPT、Claude、Gemini 等。指定 SIM 卡或节点后，断线时停用，不切换出口，地址保持不变。" : strict ? "此卡未连接时停用。" : "此卡未连接时，跟随国内和国外。");
    cJSON_Delete(s);
}
static void page_splitdev(page_t *p)    /* pick a device; what it can be set to is on the screen's own 出口 page */
{
    cJSON *s = split_state(), *cs = care_state(), *x, *d;
    char e[200], w[160];
    int n = 0;
    P(p, "<div class='note'>单独设置的设备不经分流，始终使用指定出口。</div>");
    for (int on = 1; on >= 0; on--) cJSON_ArrayForEach(x, cJSON_GetObjectItem(cs, "devices")) {
        const char *to = NULL;
        if (!!cJSON_IsTrue(cJSON_GetObjectItem(x, "online")) != on || n == 24) continue;
        if (!n++) P(p, "<div class='grp'>");
        cJSON_ArrayForEach(d, cJSON_GetObjectItem(s, "devices")) if (!strcasecmp(str(d, "mac"), str(x, "mac"))) to = str(d, "to");
        P(p, "<a href='act:x:egof:%s' class='li w'><span class='lit'>%s%s</span><span class='liv%s'>%s" GO "</span></a>", str(x, "mac"), E(e, sizeof e, str(x, "name")[0] ? str(x, "name") : str(x, "mac")), on ? "" : "<span class='st'>离线</span>", to ? " ink" : "", to ? way_mark(to, w, sizeof w) : "跟随分流");
    }
    P(p, n ? "</div>" : "<div class='note'>暂无设备，请稍后查看。</div>");
    cJSON_Delete(cs);
    cJSON_Delete(s);
}

/* 高级 on the screen: pick in a group, turn rules on and off, see where connections went. Writing rules is for the phone and the web. */
static const char *rp_to(const char *t, char *o, size_t cap)
{
    if (t && !strcmp(t, "REJECT")) { snprintf(o, cap, "拒绝"); return o; }
    return way_name(t ? t : "", o, cap);
}
static const char *rp_title(cJSON *r, char *o, size_t cap)
{
    const char *t = cJSON_GetStringValue(cJSON_GetObjectItem(r, "type")), *v = cJSON_GetStringValue(cJSON_GetObjectItem(r, "value"));
    if (!t) t = "";
    if (!v) v = "";
    if (!strcmp(t, "FINAL")) { snprintf(o, cap, "其余流量"); return o; }
    snprintf(o, cap, "%s：%s", rp_type_name(t), v);
    return o;
}
static void rp_busy(page_t *p, cJSON *s)
{
    char e[220];
    const char *st = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(s, "job"), "step")), *er = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(s, "job"), "error"));
    if ((!er || !er[0]) && cJSON_IsTrue(cJSON_GetObjectItem(s, "on"))) er = cJSON_GetStringValue(cJSON_GetObjectItem(s, "error"));
    if (st && st[0]) P(p, "<div class='card'><div class='srow'>%s…</div></div>", E(e, sizeof e, st));
    else if (er && er[0]) P(p, "<div class='card'><div class='srow'>操作失败</div><div class='sec'>%s</div></div>", E(e, sizeof e, er));
}
static void page_rp(page_t *p)
{
    cJSON *s = proxy_rp_state(), *x;
    char e[200], f[200], t[80];
    int on = cJSON_IsTrue(cJSON_GetObjectItem(s, "on")), hits = 0, n = 0;
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "rules")) hits += js_int(cJSON_GetObjectItem(x, "hits"));
    if (!on) P(p, "<div class='note'>当前未按目的地分流，规则不生效。</div>");
    rp_busy(p, s);
    if (cJSON_IsTrue(cJSON_GetObjectItem(s, "made"))) {
        P(p, "<div class='group'>策略组</div><div class='grp'>");
        cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "groups")) {
            const char *nm = str(x, "name");
            if (n++ == 12) break;
            P(p, "<a href='act:x:sa:%d' class='li w'><span class='lit'>%s</span><span class='liv'>%s" GO "</span></a>", act(p, "/care/rpview", NULL, "{\"g\":\"%s\",\"go\":\"strpg.html\"}", nm), E(e, sizeof e, nm), on && str(x, "now")[0] ? rp_to(str(x, "now"), f, sizeof f) : "");
        }
        P(p, "</div><div class='group'>规则</div><div class='grp'>");
        snprintf(t, sizeof t, "%d 条", cJSON_GetArraySize(cJSON_GetObjectItem(s, "rules")));
        P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>规则<span class='st'>自上而下匹配，首条命中的规则生效</span></span><span class='liv'>%s" GO "</span></a>", act(p, "/care/rpview", NULL, "{\"go\":\"strprules.html\"}"), t);
        if (on) P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>连接记录<span class='st'>今天命中 %d 次</span></span><span class='liv'>" GO "</span></a>", act(p, "/care/rpview", NULL, "{\"go\":\"strpconns.html\"}"), hits);
        if (on) P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>立即更新规则集<span class='st'>每天自动更新</span></span></a>", act(p, "/proxy/rp/update", NULL, "{}"));
        P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>恢复默认规则<span class='st'>清除自定义规则，国外、AI、国内设置不变</span></span></a></div>", act(p, "/proxy/rp/reset", "再次轻点恢复默认规则", "{}"));
    }
    P(p, "<div class='note'>编写规则、创建策略组、导入 Shadowrocket 配置，请使用手机 App 或网页后台。</div>");
    cJSON_Delete(s);
}
static void page_rpg(page_t *p)
{
    cJSON *s = proxy_rp_state(), *x, *g = NULL;
    char nm[64], e[200], f[120];
    int on = cJSON_IsTrue(cJSON_GetObjectItem(s, "on"));
    pthread_mutex_lock(&mu); snprintf(nm, sizeof nm, "%s", g_rpg); pthread_mutex_unlock(&mu);
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "groups")) if (!strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(x, "name")) ? cJSON_GetStringValue(cJSON_GetObjectItem(x, "name")) : "", nm)) g = x;
    if (!g) { P(p, "<div class='note'>请返回上一页重新选择策略组。</div>"); cJSON_Delete(s); return; }
    {
        const char *ty = cJSON_GetStringValue(cJSON_GetObjectItem(g, "type")), *now = cJSON_GetStringValue(cJSON_GetObjectItem(g, "now"));
        int sel = ty && !strcmp(ty, "select"), n = 0;
        P(p, "<div class='card'><div class='srow'>%s</div><div class='sec'>%s%s%s</div></div>", E(e, sizeof e, nm),
          !ty ? "" : !strcmp(ty, "select") ? "手动选择" : !strcmp(ty, "fallback") ? "故障切换：使用首个可用成员" : !strcmp(ty, "url-test") ? "自动选择最快" : "负载均衡",
          cJSON_IsTrue(cJSON_GetObjectItem(g, "stop")) ? "。均无法连接时停用" : "", "");
        rp_busy(p, s);
        P(p, "<div class='group'>%s</div><div class='grp'>", on ? (sel ? "轻点以使用" : "成员，当前使用的已标记") : "成员");
        cJSON *mem = cJSON_GetObjectItem(g, on ? "options" : "use");
        cJSON_ArrayForEach(x, mem) {
            const char *o = cJSON_GetStringValue(x);
            if (!o || n++ == 14) break;
            if (on && sel) P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%s</span><span class='liv'>%s</span></a>", act(p, "/proxy/rp/pick", NULL, "{\"group\":\"%s\",\"name\":\"%s\"}", nm, o), rp_to(o, f, sizeof f), now && !strcmp(now, o) ? "已选" : "");
            else P(p, "<div class='li'><span class='lit'>%s</span><span class='liv'>%s</span></div>", rp_to(o, f, sizeof f), on && now && !strcmp(now, o) ? "使用中" : "");
        }
        if (!n) P(p, "<div class='li'><span class='lit'>%s</span></div>", cJSON_IsTrue(cJSON_GetObjectItem(g, "stop")) ? "均未连接，当前停用" : "均未连接，当前使用默认出口");
        P(p, "</div><div class='note'>%s未连接的 SIM 卡自动移出策略组。更改成员请使用手机 App 或网页后台。</div>", sel ? "手动选择持续有效，重新启动后保持。" : "");
    }
    cJSON_Delete(s);
}
static void page_rprules(page_t *p)
{
    cJSON *s = proxy_rp_state(), *x;
    char e[200], f[200], h[40], to[120];
    int on = cJSON_IsTrue(cJSON_GetObjectItem(s, "on")), i = 0, n = cJSON_GetArraySize(cJSON_GetObjectItem(s, "rules"));
    P(p, "<div class='note'>自上而下匹配，首条命中的规则生效。轻点规则可停用或启用。</div>");
    rp_busy(p, s);
    P(p, "<div class='grp'>");
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(s, "rules")) {
        int off = cJSON_IsTrue(cJSON_GetObjectItem(x, "off")), fin = i == n - 1;
        snprintf(h, sizeof h, on && !off ? "%d 次" : off ? "已停用" : "", js_int(cJSON_GetObjectItem(x, "hits")));
        rp_title(x, f, sizeof f);
        if (i >= 40 && !fin) { i++; continue; }
        if (fin) P(p, "<div class='li'><span class='lit'>%s<span class='st'>→ %s</span></span><span class='liv'>%s</span></div>", E(e, sizeof e, f), rp_to(cJSON_GetStringValue(cJSON_GetObjectItem(x, "to")), to, sizeof to), h);
        else {
            P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%d. %s<span class='st'>→ %s</span></span><span class='liv'>%s</span></a>", act(p, "/proxy/rp/rule", NULL, "{\"index\":%d,\"off\":%s}", i, off ? "false" : "true"),
              i + 1, E(e, sizeof e, f), rp_to(cJSON_GetStringValue(cJSON_GetObjectItem(x, "to")), to, sizeof to), h);
        }
        i++;
    }
    P(p, "</div>");
    if (n > 41) P(p, "<div class='note'>仅显示前 40 条，全部规则见手机 App 或网页后台。</div>");
    cJSON_Delete(s);
}
/* "AI → 4G1", as the service says it, to "AI → 卡 2" */
static const char *via_text(const char *v, char *o, size_t cap)
{
    static const char ARROW[] = " → ";
    const char *last = v, *q;
    int l;
    while ((q = strstr(last, ARROW))) last = q + strlen(ARROW);
    if ((l = card_at(last)) >= 0) snprintf(o, cap, "%.*s卡 %d", (int)(last - v), v, l + 1);
    else snprintf(o, cap, "%s", v);
    return o;
}
static void page_rpconns(page_t *p)
{
    cJSON *c = proxy_rp_conns(), *x;
    char e[200], f[200], g[300], v[160], t[160];
    int n = 0;
    if (!cJSON_IsTrue(cJSON_GetObjectItem(c, "on"))) { P(p, "<div class='note'>未按目的地分流，暂无记录。</div>"); cJSON_Delete(c); return; }
    P(p, "<div class='note'>最近连接的出口，当前 %d 条。</div><div class='grp'>", js_int(cJSON_GetObjectItem(c, "active")));
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(c, "conns")) {
        const char *d = cJSON_GetStringValue(cJSON_GetObjectItem(x, "dst")), *dv = cJSON_GetStringValue(cJSON_GetObjectItem(x, "device")), *ru = cJSON_GetStringValue(cJSON_GetObjectItem(x, "rule")), *via = cJSON_GetStringValue(cJSON_GetObjectItem(x, "via"));
        char host[160];
        if (n++ == 20) break;
        snprintf(host, sizeof host, "%s", d ? d : "");
        if (strrchr(host, ':') && strchr(host, ':') == strrchr(host, ':')) *strrchr(host, ':') = 0;
        snprintf(g, sizeof g, "%s · %s%s", dv && dv[0] ? dv : cJSON_GetStringValue(cJSON_GetObjectItem(x, "ip")) ? cJSON_GetStringValue(cJSON_GetObjectItem(x, "ip")) : "", ru ? ru : "", cJSON_IsTrue(cJSON_GetObjectItem(x, "ok")) ? "" : " · 未连接");
        P(p, "<div class='li'><span class='lit'>%s<span class='st'>%s</span></span><span class='liv'>%s</span></div>", E(e, sizeof e, host), E(f, sizeof f, g), E(v, sizeof v, via_text(via ? via : "", t, sizeof t)));
    }
    if (!n) P(p, "<div class='li'><span class='lit'>暂无连接</span></div>");
    P(p, "</div><div class='note'>如需添加规则，请在手机 App 或网页后台轻点连接。</div>");
    cJSON_Delete(c);
}

int care_has_page(const char *pg) { return !strcmp(pg, "time") || !strcmp(pg, "timedev") || !strcmp(pg, "block") || !strcmp(pg, "backup") || !strncmp(pg, "split", 5) || !strcmp(pg, "rp") || !strcmp(pg, "rpg") || !strcmp(pg, "rprules") || !strcmp(pg, "rpconns"); }
cJSON *care_screen(const char *pg)
{
    page_t p = { NULL, 0, 0, cJSON_CreateArray() };
    cJSON *o = cJSON_CreateObject();
    P(&p, "%s", "");
    if (!strcmp(pg, "time")) page_time(&p);
    else if (!strcmp(pg, "timedev")) page_timedev(&p);
    else if (!strcmp(pg, "block")) page_block(&p);
    else if (!strcmp(pg, "backup")) page_backup(&p);
    else if (!strcmp(pg, "split")) page_split(&p);
    else if (!strcmp(pg, "splitk")) page_splitk(&p);
    else if (!strcmp(pg, "splitto")) page_splitto(&p);
    else if (!strcmp(pg, "splitdev")) page_splitdev(&p);
    else if (!strcmp(pg, "rp")) page_rp(&p);
    else if (!strcmp(pg, "rpg")) page_rpg(&p);
    else if (!strcmp(pg, "rprules")) page_rprules(&p);
    else if (!strcmp(pg, "rpconns")) page_rpconns(&p);
    cJSON_AddStringToObject(o, "html", p.b ? p.b : "");
    cJSON_AddItemToObject(o, "acts", p.acts);
    cJSON_AddNumberToObject(o, "news", 0);
    cJSON_AddNumberToObject(o, "fo", -1);
    free(p.b);
    return o;
}
