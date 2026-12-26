/* SPDX-License-Identifier: MIT
 * Network data over time, all of it kept on the device.
 *
 *   cards     datad's counters for each link, every quarter of a minute: by hour (2 days), by day (400 days), since
 *             the start. The counters begin again after each dial; that is told apart as in life.c.
 *   devices   the kernel's connection table with byte counts (nf_conntrack_acct): what each device at home sent and
 *             got. Traffic that the modem's hardware forwards by itself is not counted there, so devices add up to
 *             less than the cards; the pages say so.
 *   sites     the names devices looked up, read off the DNS answers passing br-lan (a packet socket with a filter
 *             for UDP from port 53), so that a connection's address has a name. Only names and byte counts.
 *   quality   once a minute a TCP connect to two public DNS servers out of each card on its own: delay and loss,
 *             a day of minutes; outages with a guess at why.
 *   signal    RSRP and SINR of each card each minute (a day) and as five-minute means (a week); masts with time,
 *             signal and delay on them, best first.
 *   failover  the main card bad for three minutes and another one good: the devices at home go out by the good one
 *             (lan.c's tables, and mihomo is told which interface to use) until the main card is good for five.
 * Kept in stats.json next to the other settings, every three hours and at the end: the flash wears. */
#define _GNU_SOURCE
#include "stats.h"
#include "dev.h"
#include "lan.h"
#include "life.h"
#include "net.h"
#include "proxy.h"
#include "rp.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <math.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define NC 3
#define HOURS 48
#define DAYS 400
#define HOSTS 64
#define HDAYS 62
#define HSITES 40
#define GSITES 120
#define MINS 1440
#define SIG5 2016
#define CELLS 60
#define OUTS 200
#define SPEEDS 120
#define KNOWN 256
#define NEWS 8
#define DNSN 4096
#define CTN 16384

static const char *const ID[NC] = { "5G", "4G1", "4G2" };
static const char *const NAME[NC] = { "卡 1", "卡 2", "卡 3" };        /* what people read; ID is for the programs */
static const char *lid(int l) { return l >= 0 && l < NC ? NAME[l] : "全部"; }
static const char *name_of(const char *id) { for (int i = 0; i < NC; i++) if (!strcmp(id, ID[i])) return NAME[i]; return id; }
typedef struct { long long rx, tx; } rt_t;          /* rx: to the card or the device, tx: from it */
typedef struct { int key; rt_t b; } bucket_t;       /* key: hours since 1970, or 20261218 */
typedef struct { char name[48]; rt_t b; } site_t;
typedef struct {
    rt_t total; long since;
    bucket_t hr[HOURS], dy[DAYS];
    char sk[24]; long long lrx, ltx; long lsecs; int have;     /* the counters seen last */
    double rate_rx, rate_tx; long rate_at;      /* bytes a second, between the last two looks */
} card_t;
typedef struct {
    char mac[18], name[40], ip[16];
    long first, last;
    rt_t total;
    bucket_t hr[HOURS], dy[HDAYS];
    int sday, smon;                     /* what the site lists below count: 20261218 and 202612 */
    site_t today[HSITES], month[HSITES];
    int cap_kind, capped;               /* 0 none, 1 a day, 2 a month */
    long long cap;
    bucket_t mo[14];                    /* key 202612 */
    int uday, umin; long long ub;       /* minutes online today (a minute with 30 KB or more); bytes this minute */
} host_t;
typedef struct { short rtt; signed char loss, up; short rsrp, sinr; } minute_t;     /* rtt ms, -1 none; loss %; sinr x10 */
typedef struct { short rsrp, sinr; } sig5_t;
typedef struct { int line, pci, band, nr, n; long long cid, arfcn; char op[32]; double rsrp, sinr, rtt; int rttn; long first, last; long long bytes; } cell_t;
typedef struct { int line; long start, end; int rsrp; char why[48]; } out_t;
typedef struct { int line, sched; long at; double down, up, ping; long long used; } sp_t;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static struct {
    card_t c[NC];
    host_t h[HOSTS]; int nh;
    int gday, gmon; site_t gtoday[GSITES], gmonth[GSITES], gtotal[GSITES];
    int gprevmon; site_t gprev[GSITES];     /* the month before, kept for its report */
    int rep_seen, rep_new;              /* the month seen last; a finished month whose report is not looked at yet */
    minute_t m[NC][MINS]; long mat;     /* the minute of m[.][MINS-1] */
    sig5_t s5[NC][SIG5]; long s5at;     /* the five minutes of s5[.][SIG5-1] */
    cell_t cell[CELLS]; int ncell, curcell[NC];
    out_t out[OUTS]; int nout, open[NC];        /* open: index of an outage still going, -1 none */
    sp_t sp[SPEEDS]; int nsp;
    char known[KNOWN][18]; int nknown, learned;
    struct { char mac[18], name[40]; long at; } news[NEWS]; int nnews;
    int fo_on, fo_line, bad[NC], good[NC]; long fo_since; char fo_why[80];
    int sub[NC];                        /* may this card stand in for card 1: -1 as its job says, 0 no, 1 yes */
    int sched_on, sched_hour, sched_lite, sched_last;
    int counting;                       /* 1 the connection table can be read, 0 not, -1 not yet known */
    int dirty; long saved;
    char view_kind[8], view_per[8], view_line[4]; char view_mac[18];
    struct { int on; long at; } nbr;
    char view_month[8];
    int sig_ok[NC], sig_rsrp[NC], sig_nr[NC], sig_up[NC]; double sig_sinr[NC]; char sig_type[NC][12];
    int w[NC]; double wscore[NC]; char wwhy[80];
} S;
static char g_file[256], g_lansub[40];
static uint32_t g_lan_net, g_lan_mask;
static struct { uint32_t ip; char name[64]; } DNS[DNSN];
static pthread_mutex_t dmu = PTHREAD_MUTEX_INITIALIZER;

/* ------------------------------------------------ small things */

static int quick(void)
{
#ifdef LINK_TEST
    return getenv("LINK_QUICK") != NULL;
#else
    return 0;
#endif
}
static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
static long now_s(void)                 /* the wall clock; the test moves it on */
{
    long t = (long)time(NULL);
#ifdef LINK_TEST
    if (getenv("LINK_DIR")) {
        char p[300], v[32];
        FILE *f;
        snprintf(p, sizeof p, "%s/clock", getenv("LINK_DIR"));
        if ((f = fopen(p, "re"))) { if (fgets(v, sizeof v, f)) t += atol(v); fclose(f); }
    }
#endif
    return t;
}
static struct tm loc(long t) { struct tm m; time_t x = (time_t)t; localtime_r(&x, &m); return m; }
static int ymd(long t) { struct tm m = loc(t); return (m.tm_year + 1900) * 10000 + (m.tm_mon + 1) * 100 + m.tm_mday; }
static int ym(long t) { return ymd(t) / 100; }
static int hour_of(long t) { return (int)(t / 3600); }
static double val(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) ? v->valuedouble : cJSON_IsString(v) ? atof(v->valuestring) : 0; }
static int has(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) || (cJSON_IsString(v) && v->valuestring[0] && strcmp(v->valuestring, "null")); }
static void txt(cJSON *o, const char *k, char *out, size_t cap)
{
    cJSON *v = cJSON_GetObjectItem(o, k);
    size_t n = 0;
    out[0] = 0;
    if (!cJSON_IsString(v)) return;
    for (const unsigned char *s = (const unsigned char *)v->valuestring; *s && n + 1 < cap; ) {    /* whole characters, no controls */
        int l = *s < 0x80 ? 1 : (*s & 0xE0) == 0xC0 ? 2 : (*s & 0xF0) == 0xE0 ? 3 : (*s & 0xF8) == 0xF0 ? 4 : 0;
        if (!l) { s++; continue; }
        if (n + (size_t)l >= cap) break;
        if (l == 1 && *s < 32) { s++; continue; }
        memcpy(out + n, s, (size_t)l);
        n += (size_t)l; s += l;
    }
    out[n] = 0;
}
static int mac_ok(const char *m) { if (strlen(m) != 17) return 0; for (int i = 0; i < 17; i++) if (i % 3 == 2 ? m[i] != ':' : !isxdigit((unsigned char)m[i])) return 0; return 1; }
static void lower(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }

/* ring of buckets: the one for key, made when new (the oldest goes) */
static rt_t *bucket(bucket_t *b, int n, int key)
{
    int o = 0;
    for (int i = 0; i < n; i++) { if (b[i].key == key) return &b[i].b; if (b[i].key < b[o].key) o = i; }
    b[o].key = key; b[o].b.rx = b[o].b.tx = 0;
    return &b[o].b;
}
static rt_t sum_from(const bucket_t *b, int n, int from, int to)        /* keys from..to */
{
    rt_t r = { 0, 0 };
    for (int i = 0; i < n; i++) if (b[i].key && b[i].key >= from && b[i].key <= to) { r.rx += b[i].b.rx; r.tx += b[i].b.tx; }
    return r;
}
static void add_site(site_t *l, int n, const char *name, long long rx, long long tx)
{
    int o = 0;
    for (int i = 0; i < n; i++) {
        if (!strcmp(l[i].name, name)) { l[i].b.rx += rx; l[i].b.tx += tx; return; }
        if (!l[i].name[0]) { o = i; break; }
        if (l[i].b.rx + l[i].b.tx < l[o].b.rx + l[o].b.tx) o = i;
    }
    if (l[o].name[0]) { rx += (l[o].b.rx + l[o].b.tx) / 2; }       /* the smallest makes room and leaves some of its count */
    snprintf(l[o].name, sizeof l[o].name, "%s", name);
    l[o].b.rx = rx; l[o].b.tx = tx;
}
static int week_start(long t) { struct tm m = loc(t); return ymd(t - (long)((m.tm_wday + 6) % 7) * 86400); }    /* Monday */

/* ------------------------------------------------ sites: names of addresses */

static const struct { const char *suffix, *app; } APPS[] = {
    { "douyin.com", "抖音" }, { "douyinvod.com", "抖音" }, { "douyinpic.com", "抖音" }, { "amemv.com", "抖音" }, { "snssdk.com", "抖音" }, { "bytecdn.cn", "抖音" }, { "byteimg.com", "字节跳动" }, { "toutiao.com", "今日头条" },
    { "tiktok.com", "TikTok" }, { "tiktokcdn.com", "TikTok" }, { "tiktokv.com", "TikTok" }, { "bilibili.com", "哔哩哔哩" }, { "bilivideo.com", "哔哩哔哩" }, { "bilivideo.cn", "哔哩哔哩" }, { "hdslb.com", "哔哩哔哩" },
    { "weixin.qq.com", "微信" }, { "wechat.com", "微信" }, { "qpic.cn", "微信" }, { "qq.com", "腾讯" }, { "gtimg.com", "腾讯" }, { "kuaishou.com", "快手" }, { "kwimgs.com", "快手" }, { "yximgs.com", "快手" },
    { "xiaohongshu.com", "小红书" }, { "xhscdn.com", "小红书" }, { "taobao.com", "淘宝" }, { "tmall.com", "淘宝" }, { "alicdn.com", "阿里" }, { "aliyuncs.com", "阿里云" }, { "jd.com", "京东" }, { "360buyimg.com", "京东" },
    { "pinduoduo.com", "拼多多" }, { "yangkeduo.com", "拼多多" }, { "iqiyi.com", "爱奇艺" }, { "youku.com", "优酷" }, { "mgtv.com", "芒果 TV" }, { "baidu.com", "百度" }, { "bdstatic.com", "百度" }, { "weibo.com", "微博" }, { "sinaimg.cn", "微博" },
    { "zhihu.com", "知乎" }, { "netease.com", "网易" }, { "163.com", "网易" }, { "126.net", "网易" }, { "music.126.net", "网易云音乐" }, { "kugou.com", "酷狗" }, { "meituan.com", "美团" }, { "dianping.com", "大众点评" },
    { "youtube.com", "YouTube" }, { "googlevideo.com", "YouTube" }, { "ytimg.com", "YouTube" }, { "google.com", "Google" }, { "gstatic.com", "Google" }, { "googleapis.com", "Google" }, { "netflix.com", "Netflix" }, { "nflxvideo.net", "Netflix" },
    { "instagram.com", "Instagram" }, { "cdninstagram.com", "Instagram" }, { "facebook.com", "Facebook" }, { "fbcdn.net", "Facebook" }, { "whatsapp.net", "WhatsApp" }, { "telegram.org", "Telegram" }, { "t.me", "Telegram" },
    { "twitter.com", "X" }, { "x.com", "X" }, { "twimg.com", "X" }, { "apple.com", "Apple" }, { "icloud.com", "iCloud" }, { "mzstatic.com", "App Store" }, { "microsoft.com", "Microsoft" }, { "windowsupdate.com", "Windows 更新" },
    { "steampowered.com", "Steam" }, { "steamcontent.com", "Steam" }, { "spotify.com", "Spotify" }, { "openai.com", "ChatGPT" }, { "chatgpt.com", "ChatGPT" }, { "claude.ai", "Claude" }, { "anthropic.com", "Claude" },
    { "github.com", "GitHub" }, { "githubusercontent.com", "GitHub" }, { "cloudflare.com", "Cloudflare" }, { "akamaized.net", "Akamai" }, { "mi.com", "小米" }, { "xiaomi.com", "小米" }, { "huawei.com", "华为" }, { "hicloud.com", "华为" },
};
static int ends(const char *s, const char *suf) { size_t a = strlen(s), b = strlen(suf); return a >= b && !strcmp(s + a - b, suf) && (a == b || s[a - b - 1] == '.'); }
static void site_of(const char *dom, char *out, size_t cap)    /* an app's name, else the registrable part of the name */
{
    static const char *const TWO[] = { "com.cn", "net.cn", "org.cn", "gov.cn", "com.hk", "com.tw", "co.jp", "co.uk", "com.au", "com.sg" };
    const char *p, *dots[4] = { 0 };
    int n = 0, k = 2;
    for (size_t i = 0; i < sizeof APPS / sizeof APPS[0]; i++) if (ends(dom, APPS[i].suffix)) { snprintf(out, cap, "%s", APPS[i].app); return; }
    for (size_t i = 0; i < sizeof TWO / sizeof TWO[0]; i++) if (ends(dom, TWO[i])) k = 3;
    for (p = dom + strlen(dom); p > dom; p--) if (p[-1] == '.') { dots[n++] = p; if (n == k) break; }
    snprintf(out, cap, "%.47s", n == k ? dots[k - 1] : dom);
}
/* An IPv6 address as the 32 bits the table and the connections go by */
static uint32_t fold6(const uint8_t a[16])
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < 16; i++) h = (h ^ a[i]) * 16777619u;
    return h ? h : 1;
}
static void dns_put(uint32_t ip, const char *name)
{
    uint32_t h = (ip * 2654435761u) % DNSN;
    pthread_mutex_lock(&dmu);
    DNS[h].ip = ip;
    snprintf(DNS[h].name, sizeof DNS[h].name, "%s", name);
    pthread_mutex_unlock(&dmu);
}
static int dns_get(uint32_t ip, char *out, size_t cap)
{
    uint32_t h = (ip * 2654435761u) % DNSN;
    int ok;
    pthread_mutex_lock(&dmu);
    ok = DNS[h].ip == ip && DNS[h].name[0];
    if (ok) snprintf(out, cap, "%s", DNS[h].name);
    pthread_mutex_unlock(&dmu);
    return ok;
}

/* A DNS answer (the UDP payload): the A records go with the name asked for. 0 when it was one. */
static int dns_name(const uint8_t *m, size_t n, size_t *at, char *out, size_t cap)    /* out NULL: skip */
{
    size_t p = *at, o = 0;
    int jumped = 0, hops = 0;
    if (out) out[0] = 0;
    while (p < n) {
        uint8_t l = m[p];
        if (!l) { p++; break; }
        if ((l & 0xC0) == 0xC0) {
            if (p + 1 >= n || ++hops > 16) return -1;
            if (!jumped) *at = p + 2;
            jumped = 1;
            p = (size_t)((l & 0x3F) << 8 | m[p + 1]);
            continue;
        }
        if (l > 63 || p + 1 + l > n) return -1;
        if (out) {
            if (o + l + 2 >= cap) return -1;
            if (o) out[o++] = '.';
            for (int i = 0; i < l; i++) { char c = (char)m[p + 1 + i]; out[o++] = (char)tolower((unsigned char)(isalnum((unsigned char)c) || c == '-' || c == '_' ? c : '-')); }
            out[o] = 0;
        }
        p += 1 + l;
    }
    if (!jumped) *at = p;
    return 0;
}
int stats_dns(const unsigned char *m, unsigned long n)       /* also for the test */
{
    char q[64];
    size_t at = 12;
    int qd, an;
    if (n < 12 || !(m[2] & 0x80) || (m[3] & 0x0F)) return -1;   /* an answer without an error */
    qd = m[4] << 8 | m[5]; an = m[6] << 8 | m[7];
    if (qd != 1 || !an) return -1;
    if (dns_name(m, n, &at, q, sizeof q) || !q[0] || at + 4 > n) return -1;
    at += 4;
    for (int i = 0; i < an && i < 32; i++) {
        uint16_t type, len;
        if (dns_name(m, n, &at, NULL, 0) || at + 10 > n) return -1;
        type = (uint16_t)(m[at] << 8 | m[at + 1]);
        len = (uint16_t)(m[at + 8] << 8 | m[at + 9]);
        at += 10;
        if (at + len > n) return -1;
        if (type == 1 && len == 4) { uint32_t ip; memcpy(&ip, m + at, 4); dns_put(ip, q); }
        if (type == 28 && len == 16) dns_put(fold6(m + at), q);
        at += len;
    }
    return 0;
}

static void *sniff(void *x)
{
    static struct sock_filter F[] = {       /* IPv4, UDP, not a later fragment, from port 53 */
        { 0x30, 0, 0, 9 }, { 0x15, 0, 6, 17 }, { 0x28, 0, 0, 6 }, { 0x45, 4, 0, 0x1fff },
        { 0xb1, 0, 0, 0 }, { 0x48, 0, 0, 0 }, { 0x15, 0, 1, 53 }, { 0x06, 0, 0, 0x40000 }, { 0x06, 0, 0, 0 },
    };
    struct sock_fprog prog = { sizeof F / sizeof F[0], F };
    uint8_t b[2048];
    (void)x;
    for (;;) {
        struct sockaddr_ll a = { .sll_family = AF_PACKET, .sll_protocol = htons(ETH_P_IP) };
        int fd;
#ifdef LINK_TEST
        if (getenv("LINK_DIR")) {           /* the test's answers: files dns*.bin, each one payload */
            char p[300];
            for (int i = 0; i < 20; i++) {
                FILE *f;
                size_t n;
                snprintf(p, sizeof p, "%s/dns%d.bin", getenv("LINK_DIR"), i);
                if (!(f = fopen(p, "re"))) continue;
                n = fread(b, 1, sizeof b, f);
                fclose(f);
                unlink(p);
                (void)stats_dns(b, n);
            }
            nap(100);
            continue;
        }
#endif
        a.sll_ifindex = (int)if_nametoindex("br-lan");
        fd = a.sll_ifindex ? socket(AF_PACKET, SOCK_DGRAM | SOCK_CLOEXEC, htons(ETH_P_IP)) : -1;
        if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_ATTACH_FILTER, &prog, sizeof prog) || bind(fd, (struct sockaddr *)&a, sizeof a)) {
            if (fd >= 0) close(fd);
            nap(60000);
            continue;
        }
        for (;;) {
            ssize_t n = recv(fd, b, sizeof b, 0);
            size_t ihl;
            if (n < 0) { if (errno == EINTR) continue; break; }
            if (n < 28 || (b[0] >> 4) != 4) continue;
            ihl = (size_t)(b[0] & 15) * 4;
            if ((size_t)n < ihl + 8) continue;
            (void)stats_dns(b + ihl + 8, (size_t)n - ihl - 8);
        }
        close(fd);
        nap(5000);
    }
    return NULL;
}

/* ------------------------------------------------ keeping it */

static cJSON *rt_json(rt_t r) { cJSON *a = cJSON_CreateArray(); cJSON_AddItemToArray(a, cJSON_CreateNumber((double)r.rx)); cJSON_AddItemToArray(a, cJSON_CreateNumber((double)r.tx)); return a; }
static rt_t rt_of(cJSON *a) { rt_t r = { 0, 0 }; if (cJSON_GetArraySize(a) == 2) { r.rx = (long long)cJSON_GetArrayItem(a, 0)->valuedouble; r.tx = (long long)cJSON_GetArrayItem(a, 1)->valuedouble; } return r; }
static cJSON *buckets_json(const bucket_t *b, int n)
{
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; i < n; i++) if (b[i].key && (b[i].b.rx || b[i].b.tx)) {
        cJSON *e = cJSON_CreateArray();
        cJSON_AddItemToArray(e, cJSON_CreateNumber(b[i].key)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)b[i].b.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)b[i].b.tx));
        cJSON_AddItemToArray(a, e);
    }
    return a;
}
static void buckets_of(cJSON *a, bucket_t *b, int n)
{
    cJSON *e;
    int i = 0;
    cJSON_ArrayForEach(e, a) {
        if (i == n) break;
        if (cJSON_GetArraySize(e) != 3) continue;
        b[i].key = (int)cJSON_GetArrayItem(e, 0)->valuedouble;
        b[i].b.rx = (long long)cJSON_GetArrayItem(e, 1)->valuedouble;
        b[i].b.tx = (long long)cJSON_GetArrayItem(e, 2)->valuedouble;
        i++;
    }
}
static cJSON *sites_json(const site_t *l, int n)
{
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; i < n; i++) if (l[i].name[0]) {
        cJSON *e = cJSON_CreateArray();
        cJSON_AddItemToArray(e, cJSON_CreateString(l[i].name)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)l[i].b.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)l[i].b.tx));
        cJSON_AddItemToArray(a, e);
    }
    return a;
}
static void sites_of(cJSON *a, site_t *l, int n)
{
    cJSON *e;
    int i = 0;
    cJSON_ArrayForEach(e, a) {
        if (i == n) break;
        if (cJSON_GetArraySize(e) != 3 || !cJSON_IsString(cJSON_GetArrayItem(e, 0))) continue;
        snprintf(l[i].name, sizeof l[i].name, "%s", cJSON_GetArrayItem(e, 0)->valuestring);
        l[i].b.rx = (long long)cJSON_GetArrayItem(e, 1)->valuedouble;
        l[i].b.tx = (long long)cJSON_GetArrayItem(e, 2)->valuedouble;
        i++;
    }
}
#define NUM(o, k, v) cJSON_AddNumberToObject(o, k, (double)(v))
#define STR(o, k, v) cJSON_AddStringToObject(o, k, v)

static void write_out(void)              /* mu held */
{
    cJSON *o = cJSON_CreateObject(), *a, *q;
    char tmp[270], *b;
    FILE *f;
    NUM(o, "v", 1);
    a = cJSON_AddArrayToObject(o, "cards");
    for (int i = 0; i < NC; i++) {
        q = cJSON_CreateObject();
        cJSON_AddItemToObject(q, "total", rt_json(S.c[i].total)); NUM(q, "since", S.c[i].since);
        cJSON_AddItemToObject(q, "hr", buckets_json(S.c[i].hr, HOURS)); cJSON_AddItemToObject(q, "dy", buckets_json(S.c[i].dy, DAYS));
        cJSON_AddItemToArray(a, q);
    }
    a = cJSON_AddArrayToObject(o, "hosts");
    for (int i = 0; i < S.nh; i++) {
        host_t *h = &S.h[i];
        q = cJSON_CreateObject();
        STR(q, "mac", h->mac); STR(q, "name", h->name); STR(q, "ip", h->ip); NUM(q, "first", h->first); NUM(q, "last", h->last);
        cJSON_AddItemToObject(q, "total", rt_json(h->total));
        cJSON_AddItemToObject(q, "hr", buckets_json(h->hr, HOURS)); cJSON_AddItemToObject(q, "dy", buckets_json(h->dy, HDAYS));
        NUM(q, "sday", h->sday); NUM(q, "smon", h->smon);
        cJSON_AddItemToObject(q, "today", sites_json(h->today, HSITES)); cJSON_AddItemToObject(q, "month", sites_json(h->month, HSITES));
        NUM(q, "cap_kind", h->cap_kind); NUM(q, "cap", h->cap); NUM(q, "capped", h->capped);
        cJSON_AddItemToObject(q, "mo", buckets_json(h->mo, 14)); NUM(q, "uday", h->uday); NUM(q, "umin", h->umin);
        cJSON_AddItemToArray(a, q);
    }
    NUM(o, "gday", S.gday); NUM(o, "gmon", S.gmon);
    cJSON_AddItemToObject(o, "gtoday", sites_json(S.gtoday, GSITES)); cJSON_AddItemToObject(o, "gmonth", sites_json(S.gmonth, GSITES)); cJSON_AddItemToObject(o, "gtotal", sites_json(S.gtotal, GSITES));
    NUM(o, "gprevmon", S.gprevmon); cJSON_AddItemToObject(o, "gprev", sites_json(S.gprev, GSITES)); NUM(o, "rep_seen", S.rep_seen); NUM(o, "rep_new", S.rep_new);
    NUM(o, "s5at", S.s5at);
    a = cJSON_AddArrayToObject(o, "s5");
    for (int i = 0; i < NC; i++) {
        cJSON *l = cJSON_CreateArray();
        for (int k = 0; k < SIG5; k++) { cJSON_AddItemToArray(l, cJSON_CreateNumber(S.s5[i][k].rsrp)); cJSON_AddItemToArray(l, cJSON_CreateNumber(S.s5[i][k].sinr)); }
        cJSON_AddItemToArray(a, l);
    }
    a = cJSON_AddArrayToObject(o, "cells");
    for (int i = 0; i < S.ncell; i++) {
        cell_t *c = &S.cell[i];
        q = cJSON_CreateObject();
        NUM(q, "line", c->line); NUM(q, "pci", c->pci); NUM(q, "band", c->band); NUM(q, "nr", c->nr); NUM(q, "n", c->n); NUM(q, "cid", c->cid); NUM(q, "arfcn", c->arfcn);
        STR(q, "op", c->op); NUM(q, "rsrp", c->rsrp); NUM(q, "sinr", c->sinr); NUM(q, "rtt", c->rtt); NUM(q, "rttn", c->rttn); NUM(q, "first", c->first); NUM(q, "last", c->last); NUM(q, "bytes", c->bytes);
        cJSON_AddItemToArray(a, q);
    }
    a = cJSON_AddArrayToObject(o, "outs");
    for (int i = 0; i < S.nout; i++) { q = cJSON_CreateObject(); NUM(q, "line", S.out[i].line); NUM(q, "start", S.out[i].start); NUM(q, "end", S.out[i].end); NUM(q, "rsrp", S.out[i].rsrp); STR(q, "why", S.out[i].why); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "speeds");
    for (int i = 0; i < S.nsp; i++) { sp_t *s = &S.sp[i]; q = cJSON_CreateObject(); NUM(q, "line", s->line); NUM(q, "sched", s->sched); NUM(q, "at", s->at); NUM(q, "down", s->down); NUM(q, "up", s->up); NUM(q, "ping", s->ping); NUM(q, "used", s->used); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "known");
    for (int i = 0; i < S.nknown; i++) cJSON_AddItemToArray(a, cJSON_CreateString(S.known[i]));
    q = cJSON_AddObjectToObject(o, "set");
    NUM(q, "fo_on", S.fo_on); NUM(q, "sub1", S.sub[1] + 1); NUM(q, "sub2", S.sub[2] + 1); NUM(q, "sched_on", S.sched_on); NUM(q, "sched_hour", S.sched_hour); NUM(q, "sched_lite", S.sched_lite); NUM(q, "sched_last", S.sched_last);
    b = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!b) return;
    snprintf(tmp, sizeof tmp, "%s.new", g_file);
    if ((f = fopen(tmp, "we"))) {
        int bad = fputs(b, f) < 0;
        bad |= fflush(f) || fsync(fileno(f));
        bad |= fclose(f);
        if (bad || rename(tmp, g_file)) unlink(tmp);
    }
    free(b);
    S.dirty = 0;
    S.saved = now_s();
}
void stats_save(void) { pthread_mutex_lock(&mu); if (S.dirty) write_out(); pthread_mutex_unlock(&mu); }

static void read_in(void)
{
    FILE *f = fopen(g_file, "re");
    char *b;
    long n;
    cJSON *o, *a, *q;
    int i;
    if (!f) return;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 16 * 1024 * 1024 || !(b = malloc((size_t)n + 1))) { fclose(f); return; }
    b[fread(b, 1, (size_t)n, f)] = 0;
    fclose(f);
    o = cJSON_Parse(b);
    free(b);
    if (!o) return;
    i = 0;
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "cards")) {
        if (i == NC) break;
        S.c[i].total = rt_of(cJSON_GetObjectItem(q, "total")); S.c[i].since = (long)val(q, "since");
        buckets_of(cJSON_GetObjectItem(q, "hr"), S.c[i].hr, HOURS); buckets_of(cJSON_GetObjectItem(q, "dy"), S.c[i].dy, DAYS);
        i++;
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "hosts")) {
        host_t *h;
        char m[24];
        txt(q, "mac", m, sizeof m);
        if (S.nh == HOSTS || !mac_ok(m)) continue;
        h = &S.h[S.nh++];
        memcpy(h->mac, m, 18);
        txt(q, "name", h->name, sizeof h->name); txt(q, "ip", h->ip, sizeof h->ip);
        h->first = (long)val(q, "first"); h->last = (long)val(q, "last");
        h->total = rt_of(cJSON_GetObjectItem(q, "total"));
        buckets_of(cJSON_GetObjectItem(q, "hr"), h->hr, HOURS); buckets_of(cJSON_GetObjectItem(q, "dy"), h->dy, HDAYS);
        h->sday = (int)val(q, "sday"); h->smon = (int)val(q, "smon");
        sites_of(cJSON_GetObjectItem(q, "today"), h->today, HSITES); sites_of(cJSON_GetObjectItem(q, "month"), h->month, HSITES);
        h->cap_kind = (int)val(q, "cap_kind"); h->cap = (long long)val(q, "cap"); h->capped = (int)val(q, "capped");
        buckets_of(cJSON_GetObjectItem(q, "mo"), h->mo, 14); h->uday = (int)val(q, "uday"); h->umin = (int)val(q, "umin");
        if (!cJSON_GetObjectItem(q, "mo")) for (int k = 0; k < HDAYS; k++) if (h->dy[k].key) { rt_t *m = bucket(h->mo, 14, h->dy[k].key / 100); m->rx += h->dy[k].b.rx; m->tx += h->dy[k].b.tx; }    /* from 2.7 */
    }
    S.gday = (int)val(o, "gday"); S.gmon = (int)val(o, "gmon");
    sites_of(cJSON_GetObjectItem(o, "gtoday"), S.gtoday, GSITES); sites_of(cJSON_GetObjectItem(o, "gmonth"), S.gmonth, GSITES); sites_of(cJSON_GetObjectItem(o, "gtotal"), S.gtotal, GSITES);
    S.gprevmon = (int)val(o, "gprevmon"); sites_of(cJSON_GetObjectItem(o, "gprev"), S.gprev, GSITES); S.rep_seen = (int)val(o, "rep_seen"); S.rep_new = (int)val(o, "rep_new");
    S.s5at = (long)val(o, "s5at");
    i = 0;
    cJSON_ArrayForEach(a, cJSON_GetObjectItem(o, "s5")) {
        if (i == NC) break;
        if (cJSON_GetArraySize(a) == SIG5 * 2) for (int k = 0; k < SIG5; k++) { S.s5[i][k].rsrp = (short)cJSON_GetArrayItem(a, 2 * k)->valueint; S.s5[i][k].sinr = (short)cJSON_GetArrayItem(a, 2 * k + 1)->valueint; }
        i++;
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "cells")) {
        cell_t *c;
        if (S.ncell == CELLS) break;
        c = &S.cell[S.ncell++];
        c->line = (int)val(q, "line"); c->pci = (int)val(q, "pci"); c->band = (int)val(q, "band"); c->nr = (int)val(q, "nr"); c->n = (int)val(q, "n");
        c->cid = (long long)val(q, "cid"); c->arfcn = (long long)val(q, "arfcn"); txt(q, "op", c->op, sizeof c->op);
        c->rsrp = val(q, "rsrp"); c->sinr = val(q, "sinr"); c->rtt = val(q, "rtt"); c->rttn = (int)val(q, "rttn"); c->first = (long)val(q, "first"); c->last = (long)val(q, "last"); c->bytes = (long long)val(q, "bytes");
        if (c->line < 0 || c->line >= NC) S.ncell--;
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "outs")) {
        out_t *u;
        if (S.nout == OUTS) break;
        u = &S.out[S.nout++];
        u->line = (int)val(q, "line"); u->start = (long)val(q, "start"); u->end = (long)val(q, "end"); u->rsrp = (int)val(q, "rsrp"); txt(q, "why", u->why, sizeof u->why);
        if (!u->end) u->end = u->start + 60;    /* the program ended during it */
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "speeds")) {
        sp_t *s;
        if (S.nsp == SPEEDS) break;
        s = &S.sp[S.nsp++];
        s->line = (int)val(q, "line"); s->sched = (int)val(q, "sched"); s->at = (long)val(q, "at"); s->down = val(q, "down"); s->up = val(q, "up"); s->ping = val(q, "ping"); s->used = (long long)val(q, "used");
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "known")) if (S.nknown < KNOWN && cJSON_IsString(q) && mac_ok(q->valuestring)) snprintf(S.known[S.nknown++], 18, "%s", q->valuestring);
    S.learned = cJSON_GetObjectItem(o, "known") != NULL;
    q = cJSON_GetObjectItem(o, "set");
    if (q) { S.fo_on = (int)val(q, "fo_on"); S.sub[1] = (int)val(q, "sub1") - 1; S.sub[2] = (int)val(q, "sub2") - 1; S.sched_on = (int)val(q, "sched_on"); S.sched_hour = (int)val(q, "sched_hour"); S.sched_lite = (int)val(q, "sched_lite"); S.sched_last = (int)val(q, "sched_last"); }
    cJSON_Delete(o);
}

/* ------------------------------------------------ the cards */

static void card_count(int i, cJSON *m, long t)
{
    cJSON *tr = cJSON_GetObjectItem(m, "traffic"), *sim = cJSON_GetObjectItem(m, "sim");
    card_t *c = &S.c[i];
    char ic[40], st[40];
    long long rx, tx, drx, dtx;
    long secs;
    static int blank[NC];
    txt(sim, "iccid", ic, sizeof ic);
    txt(sim, "state", st, sizeof st);
    if (!cJSON_IsObject(tr) || !has(tr, "rx_bytes") || strstr(st, "absent") || strstr(st, "undetected")) return;
    rx = (long long)val(tr, "rx_bytes"); tx = (long long)val(tr, "tx_bytes"); secs = (long)val(tr, "session_time");
    if (rx + tx <= 0 && c->have && !strcmp(c->sk, ic)) return;           /* nothing yet, or a look that failed */
    if (ic[0]) blank[i] = 0;
    else if (c->have && c->sk[0] && ++blank[i] < 40) return;    /* the number is missing for a moment: not another card */
    if (c->have) {
        long dt = t - c->rate_at;
        int anew = strcmp(c->sk, ic) || secs < c->lsecs || rx < c->lrx || tx < c->ltx;
        drx = anew ? rx : rx - c->lrx; dtx = anew ? tx : tx - c->ltx;
        if (drx < 0) drx = 0;
        if (dtx < 0) dtx = 0;
        if (drx > 20LL << 30 || dtx > 20LL << 30) drx = dtx = 0;        /* not in a quarter of a minute */
        if (drx || dtx) {
            rt_t *h = bucket(c->hr, HOURS, hour_of(t)), *d = bucket(c->dy, DAYS, ymd(t));
            h->rx += drx; h->tx += dtx; d->rx += drx; d->tx += dtx;
            c->total.rx += drx; c->total.tx += dtx;
            if (!c->since) c->since = t;
            if (S.curcell[i] >= 0) S.cell[S.curcell[i]].bytes += drx + dtx;
            S.dirty = 1;
        }
        if (dt > 0 && dt < 120) { c->rate_rx = (double)drx / dt; c->rate_tx = (double)dtx / dt; } else c->rate_rx = c->rate_tx = 0;
    }
    c->rate_at = t;
    snprintf(c->sk, sizeof c->sk, "%.23s", ic);
    c->lrx = rx; c->ltx = tx; c->lsecs = secs; c->have = 1;
}

typedef struct { int ok, nr, rsrp, pci, band; double sinr; long long cid, arfcn; char op[32], type[12]; int up; } sig_t;
static int there(double rsrp) { return rsrp < 0 && rsrp > -150; }       /* 0, 32767, -32768: no reading */
static int heard(cJSON *n) { return there(val(n, "nr_rsrp")) || there(val(n, "lte_rsrp")); }
static int no_net(const char *type) { return !strcasecmp(type, "NO_SERVICE") || strcasestr(type, "limit"); }
static void signal_of(int i, cJSON *m, cJSON *net, sig_t *s)
{
    cJSON *n = cJSON_GetObjectItem(m, "net");
    char b[24], w[40];
    memset(s, 0, sizeof *s);
    txt(cJSON_GetObjectItem(m, "wwan"), "status", w, sizeof w);
    s->up = strstr(w, "connected") && !strstr(w, "disconnected");
    txt(n, "operator", s->op, sizeof s->op);
    txt(n, "type", s->type, sizeof s->type);
    if (!i && !heard(n) && heard(net)) n = net;         /* the reading can be missing in the one and be there in the other */
    s->nr = there(val(n, "nr_rsrp"));
    s->rsrp = (int)val(n, s->nr ? "nr_rsrp" : "lte_rsrp");
    s->pci = (int)val(n, s->nr ? "nr_pci" : "lte_pci");
    s->sinr = val(n, s->nr ? "nr_snr" : "lte_snr");
    if (!i && !has(n, s->nr ? "nr_snr" : "lte_snr")) s->sinr = val(net, s->nr ? "nr_snr" : "lte_snr");
    s->cid = (long long)val(n, s->nr && val(n, "nr_cell_id") > 0 ? "nr_cell_id" : "cell_id");
    s->arfcn = (long long)(has(n, s->nr ? "nr_channel" : "channel") ? val(n, s->nr ? "nr_channel" : "channel") : !i ? val(net, s->nr ? "nr_channel" : "lte_channel") : 0);
    if (s->nr) { txt(i ? n : net, "nr_band", b, sizeof b); s->band = atoi(b[0] == 'n' ? b + 1 : b); }
    if (!s->band) { txt(n, "band", b, sizeof b); if (strstr(b, "BAND ")) s->band = atoi(strstr(b, "BAND ") + 5); }
    s->ok = there(s->rsrp);
}
static void cell_seen(int i, const sig_t *s, long t)    /* mu held */
{
    int k;
    S.curcell[i] = -1;
    if (!s->ok || s->pci <= 0) return;
    for (k = 0; k < S.ncell; k++) { cell_t *c = &S.cell[k]; if (c->line == i && c->pci == s->pci && c->cid == s->cid && c->band == s->band && c->nr == s->nr) break; }
    if (k == S.ncell) {
        if (S.ncell == CELLS) { int o = 0; for (int x = 1; x < S.ncell; x++) if (S.cell[x].last < S.cell[o].last) o = x; k = o; } else S.ncell++;
        memset(&S.cell[k], 0, sizeof S.cell[k]);
        S.cell[k].line = i; S.cell[k].pci = s->pci; S.cell[k].cid = s->cid; S.cell[k].band = s->band; S.cell[k].nr = s->nr; S.cell[k].first = t;
    }
    S.curcell[i] = k;
    S.cell[k].arfcn = s->arfcn ? s->arfcn : S.cell[k].arfcn;
    if (s->op[0]) snprintf(S.cell[k].op, sizeof S.cell[k].op, "%s", s->op);
    S.cell[k].last = t;
}

/* ------------------------------------------------ devices: the connection table */

typedef struct { uint64_t key; long long ob, rb; uint32_t gen; } ct_t;
static ct_t *CT;
static uint32_t g_gen;
static int lan_of(uint32_t ip_be)        /* a device at home */
{
    uint32_t ip = ntohl(ip_be);
    if (g_lan_mask) return (ip & g_lan_mask) == g_lan_net;
    return (ip >> 24) == 192 ? (ip >> 16 & 255) == 168 : (ip >> 24) == 10 || ((ip >> 24) == 172 && (ip >> 20 & 15) == 1);
}
static host_t *host_by_ip(const char *ip)       /* mu held */
{
    for (int i = 0; i < S.nh; i++) if (!strcmp(S.h[i].ip, ip)) return &S.h[i];
    return NULL;
}
static host_t *host_by_mac(const char *mac)     /* mu held */
{
    for (int i = 0; mac && i < S.nh; i++) if (!strcasecmp(S.h[i].mac, mac)) return &S.h[i];
    return NULL;
}
static void host_add(host_t *h, const char *site, long long down, long long up, long t)     /* mu held */
{
    int d = ymd(t), mo = ym(t);
    rt_t *b;
    if (!down && !up) return;
    b = bucket(h->hr, HOURS, hour_of(t)); b->rx += down; b->tx += up;
    b = bucket(h->dy, HDAYS, d); b->rx += down; b->tx += up;
    b = bucket(h->mo, 14, mo); b->rx += down; b->tx += up;
    h->total.rx += down; h->total.tx += up;
    h->ub += down + up;
    if (h->sday != d) { memset(h->today, 0, sizeof h->today); h->sday = d; }
    if (h->smon != mo) { memset(h->month, 0, sizeof h->month); h->smon = mo; }
    if (S.gday != d) { memset(S.gtoday, 0, sizeof S.gtoday); S.gday = d; }
    if (S.gmon != mo) { if (S.gmon) { memcpy(S.gprev, S.gmonth, sizeof S.gprev); S.gprevmon = S.gmon; } memset(S.gmonth, 0, sizeof S.gmonth); S.gmon = mo; }
    add_site(h->today, HSITES, site, down, up); add_site(h->month, HSITES, site, down, up);
    add_site(S.gtoday, GSITES, site, down, up); add_site(S.gmonth, GSITES, site, down, up); add_site(S.gtotal, GSITES, site, down, up);
    S.dirty = 1;
}
static FILE *ct_open(void)
{
#ifdef LINK_TEST
    if (getenv("LINK_DIR")) { char p[300]; snprintf(p, sizeof p, "%s/conntrack", getenv("LINK_DIR")); return fopen(p, "re"); }
#endif
    return fopen("/proc/net/nf_conntrack", "re");
}
/* Which device at home has an IPv6 address: they make up new ones all the while */
static struct { uint8_t ip[16]; char mac[18]; } N6[128];
static int n_n6, at_n6, g_ask6 = 1;     /* asked again when one is met that is not known */
static const char *mac6(const uint8_t ip[16])
{
    for (int i = 0; i < n_n6; i++) if (!memcmp(N6[i].ip, ip, 16)) return N6[i].mac;
    return NULL;
}
static void near6(void)
{
    static char r[32768];
    char *argv[] = { "/sbin/ip", "-6", "neigh", "show", "dev", "br-lan", NULL };
    if (!g_ask6) return;
    g_ask6 = 0;
    r[0] = 0;
#ifdef LINK_TEST
    if (getenv("LINK_DIR")) {
        char p[300];
        FILE *f;
        snprintf(p, sizeof p, "%s/neigh6", getenv("LINK_DIR"));
        if (!(f = fopen(p, "re"))) return;
        r[fread(r, 1, sizeof r - 1, f)] = 0;
        fclose(f);
    } else
#endif
    {
        if (access(argv[0], X_OK)) argv[0] = "/usr/sbin/ip";
        if (run_read(argv, r, sizeof r, 4) < 0) return;
    }
    for (char *p = r; *p; p += strcspn(p, "\n"), p += *p == '\n') {
        char a[48], mac[24];
        uint8_t ip[16];
        int i;
        if (sscanf(p, "%47s lladdr %23s", a, mac) != 2 || inet_pton(AF_INET6, a, ip) != 1 || (ip[0] & 0xE0) != 0x20 || strlen(mac) != 17) continue;
        lower(mac);
        for (i = 0; i < n_n6 && memcmp(N6[i].ip, ip, 16); i++) { }
        if (i == n_n6) { if (n_n6 < 128) n_n6++; else { i = at_n6; at_n6 = (at_n6 + 1) % 128; } }      /* the oldest makes room */
        memcpy(N6[i].ip, ip, 16);
        snprintf(N6[i].mac, sizeof N6[i].mac, "%s", mac);
    }
}
static void conns(long t)
{
    FILE *f;
    char l[640];
    int first = !g_gen, n = 0;
    if (!CT && !(CT = calloc(CTN, sizeof *CT))) return;
#ifndef LINK_TEST
    { int fd = open("/proc/sys/net/netfilter/nf_conntrack_acct", O_WRONLY | O_CLOEXEC); if (fd >= 0) { (void)!write(fd, "1\n", 2); close(fd); } }
#endif
    if (!(f = ct_open())) { pthread_mutex_lock(&mu); S.counting = 0; pthread_mutex_unlock(&mu); return; }
    g_gen++;
    near6();
    pthread_mutex_lock(&mu);
    S.counting = 1;
    while (fgets(l, sizeof l, f)) {
        char src[48] = "", dst[48] = "", *p, *q;
        long long ob = -1, rb = -1;
        int sport = 0, dport = 0, proto = 0, six = !strncmp(l, "ipv6", 4);
        const char *mac = NULL;
        uint32_t s4, d4;
        uint8_t s6[16], d6[16];
        uint64_t key = 1469598103934665603ULL;
        ct_t *e;
        if (!six && strncmp(l, "ipv4", 4)) continue;
        if (sscanf(l + 4, " %*d %*s %d", &proto) != 1) continue;
        p = strstr(l, "src="); if (!p) continue; sscanf(p + 4, "%47s", src);
        p = strstr(p, "dst="); if (!p) continue; sscanf(p + 4, "%47s", dst);
        if ((q = strstr(p, "sport="))) sport = atoi(q + 6);
        if ((q = strstr(p, "dport="))) dport = atoi(q + 6);
        if (!(q = strstr(p, "bytes="))) continue;
        ob = atoll(q + 6);
        if ((q = strstr(q + 6, "bytes="))) rb = atoll(q + 6);
        if (rb < 0) continue;
        if (six) {                                      /* the same for IPv6: the device is told by its neighbour entry */
            if (inet_pton(AF_INET6, src, s6) != 1 || inet_pton(AF_INET6, dst, d6) != 1 || (s6[0] & 0xE0) != 0x20 || (d6[0] & 0xE0) != 0x20 || mac6(d6)) continue;
            if (!(mac = mac6(s6))) { g_ask6 = 1; if (!first) continue; }
            s4 = fold6(s6); d4 = fold6(d6);
        } else {
            if (inet_pton(AF_INET, src, &s4) != 1 || inet_pton(AF_INET, dst, &d4) != 1) continue;
            if (!lan_of(s4) || lan_of(d4)) continue;    /* from a device at home to the outside */
        }
        if (proto == 17 && dport == 53) continue;       /* names asked for count to nobody */
        key = (key ^ (uint64_t)(unsigned)proto) * 1099511628211ULL;      /* who talks to whom, nothing else: the time left and the state change all the while */
        key = (key ^ (uint64_t)(unsigned)sport << 16 ^ (uint64_t)(unsigned)dport ^ (uint64_t)s4 << 32 ^ d4) * 1099511628211ULL;
        if (!key) key = 1;
        e = NULL;
        for (uint32_t h = (uint32_t)(key % CTN), k = 0; k < 64; k++, h = (h + 1) % CTN) {
            ct_t *c = &CT[h];
            if (c->key == key) { e = c; break; }
            if (!e && (!c->key || c->gen + 2 < g_gen)) e = c;      /* room for a new one, but it may still come further on */
            if (!c->key) break;
        }
        if (e && (e->key != key || e->gen + 2 < g_gen)) { e->key = key; e->ob = first ? ob : 0; e->rb = first ? rb : 0; e->gen = g_gen; }
        if (!e) continue;
        n++;
        if (!first) {
            long long up = ob - e->ob, down = rb - e->rb;
            if (up < 0) up = ob;
            if (down < 0) down = rb;
            if (up || down) {
                host_t *h = six ? host_by_mac(mac) : host_by_ip(src);
                char name[64], site[48];
                if (h) {
                    if (dns_get(d4, name, sizeof name)) site_of(name, site, sizeof site);
                    else snprintf(site, sizeof site, "%s", "未识别的网站");
                    host_add(h, site, down, up, t);
                }
            }
        }
        e->ob = ob; e->rb = rb; e->gen = g_gen;
    }
    pthread_mutex_unlock(&mu);
    fclose(f);
    (void)n;
}

static void lan_net(void)
{
    char r[2048];
    char *argv[] = { "/sbin/ip", "-4", "route", "show", "dev", "br-lan", "scope", "link", NULL };
    if (access(argv[0], X_OK)) argv[0] = "/usr/sbin/ip";
    if (run_read(argv, r, sizeof r, 4) < 0) return;
    for (char *p = r; *p; p += strcspn(p, "\n"), p += *p == '\n') {
        char net[24], *sl;
        if (sscanf(p, "%23s", net) == 1 && (sl = strchr(net, '/'))) {
            struct in_addr a;
            int bits = atoi(sl + 1);
            *sl = 0;
            if (inet_pton(AF_INET, net, &a) == 1 && bits >= 8 && bits <= 30) {
                g_lan_mask = bits ? ~0u << (32 - bits) : 0;
                g_lan_net = ntohl(a.s_addr) & g_lan_mask;
                snprintf(g_lansub, sizeof g_lansub, "%s/%d", net, bits);
                return;
            }
        }
    }
}

static void hosts_seen(cJSON *cl, long t)       /* mu held: datad's list of devices at home */
{
    cJSON *e;
    cJSON_ArrayForEach(e, cJSON_GetObjectItem(cl, "list")) {
        char mac[24], ip[20], name[40];
        host_t *h = NULL;
        struct in_addr a;
        txt(e, "mac", mac, sizeof mac); lower(mac);
        txt(e, "ip", ip, sizeof ip);
        txt(e, "name", name, sizeof name);
        if (!mac_ok(mac)) continue;
        for (int i = 0; i < S.nh; i++) if (!strcmp(S.h[i].mac, mac)) h = &S.h[i];
        if (!h) {
            int o = 0;
            if (S.nh == HOSTS) {                /* the one not seen for longest, of those that used least, makes room */
                for (int i = 1; i < S.nh; i++) if (S.h[i].last < S.h[o].last) o = i;
                h = &S.h[o];
            } else h = &S.h[S.nh++];
            memset(h, 0, sizeof *h);
            snprintf(h->mac, sizeof h->mac, "%s", mac);
            h->first = t;
            S.dirty = 1;
        }
        if (name[0]) snprintf(h->name, sizeof h->name, "%s", name);
        if (inet_pton(AF_INET, ip, &a) == 1) {
            for (int i = 0; i < S.nh; i++) if (&S.h[i] != h && !strcmp(S.h[i].ip, ip)) S.h[i].ip[0] = 0;    /* the address went to another one */
            snprintf(h->ip, sizeof h->ip, "%.15s", ip);
        }
        h->last = t;
        {
            int k;
            for (k = 0; k < S.nknown; k++) if (!strcmp(S.known[k], mac)) break;
            if (k == S.nknown) {
                if (S.nknown == KNOWN) { memmove(S.known[0], S.known[1], sizeof S.known[0] * (KNOWN - 1)); S.nknown--; }
                snprintf(S.known[S.nknown++], 18, "%s", mac);
                S.dirty = 1;
                if (S.learned) {
                    if (S.nnews == NEWS) { memmove(&S.news[0], &S.news[1], sizeof S.news[0] * (NEWS - 1)); S.nnews--; }
                    snprintf(S.news[S.nnews].mac, 18, "%s", mac);
                    snprintf(S.news[S.nnews].name, sizeof S.news[0].name, "%s", name[0] ? name : "未命名设备");
                    S.news[S.nnews++].at = t;
                    life_note("新设备已连接：%s（%s）", name[0] ? name : "未命名", mac);
                }
            }
        }
    }
    S.learned = 1;
}

/* how much a device has used in the time its cap counts */
static long long host_used(const host_t *h, int kind, long t)
{
    rt_t r = kind == 1 ? sum_from(h->dy, HDAYS, ymd(t), ymd(t)) : sum_from(h->dy, HDAYS, ym(t) * 100 + 1, ym(t) * 100 + 31);
    return r.rx + r.tx;
}
static void caps(long t)
{
    char on[HOSTS][18], off[HOSTS][18];
    int non = 0, noff = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < S.nh; i++) {
        host_t *h = &S.h[i];
        int over = h->cap_kind && h->cap > 0 && host_used(h, h->cap_kind, t) >= h->cap;
        if (over && !h->capped) { h->capped = 1; S.dirty = 1; memcpy(on[non++], h->mac, 18); life_note("%s 流量达到上限，限速至 1 Mbps", h->name[0] ? h->name : h->mac); }
        else if (!over && h->capped) { h->capped = 0; S.dirty = 1; memcpy(off[noff++], h->mac, 18); }
        else if (h->capped) memcpy(on[non++], h->mac, 18);     /* after a restart lan.c has to know again */
    }
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < non; i++) lan_cap(on[i], 1);
    for (int i = 0; i < noff; i++) lan_cap(off[i], 0);
}

/* ------------------------------------------------ quality */

static int probe_once(const char *ifn, const char *ip, int port, int ms)   /* ms to connect, -1 none */
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
    struct pollfd p;
    struct timespec t0, t1;
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), e = 0, r = -1;
    socklen_t l = sizeof e;
    if (fd < 0) return -1;
    inet_pton(AF_INET, ip, &a.sin_addr);
    if (ifn[0] && setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ifn, (socklen_t)strlen(ifn) + 1)) { close(fd); return -1; }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) { close(fd); return -1; }
    p.fd = fd; p.events = POLLOUT;
    if (poll(&p, 1, ms) == 1 && !getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l) && !e) {
        clock_gettime(CLOCK_MONOTONIC, &t1);
        r = (int)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000);
        if (r < 1) r = 1;
    }
    close(fd);
    return r;
}
static void probe_card(int i, int *rtt, int *loss)
{
    static const char *const T[] = { "223.5.5.5", "119.29.29.29", "223.6.6.6", "180.76.76.76" };
    char ifn[24];
    int ok = 0, best = -1;
    *rtt = -1; *loss = 100;
#ifdef LINK_TEST
    if (getenv("LINK_DIR")) {
        char p[300]; FILE *f;
        snprintf(p, sizeof p, "%s/q%d", getenv("LINK_DIR"), i);
        if ((f = fopen(p, "re"))) { if (fscanf(f, "%d %d", rtt, loss) != 2) { *rtt = -1; *loss = 100; } fclose(f); }
        else if (!dev_line_ifname(i, ifn, sizeof ifn)) { *rtt = 30 + 10 * i; *loss = 0; }
        return;
    }
#endif
    if (dev_line_ifname(i, ifn, sizeof ifn)) return;
    for (int k = 0; k < 4; k++) { int r = probe_once(ifn, T[k], 53, 2000); if (r >= 0) { ok++; if (best < 0 || r < best) best = r; } }
    *rtt = best; *loss = (4 - ok) * 25;
}

static void outage(int i, int bad, const sig_t *s, long t, int was_cell)       /* mu held, once a minute */
{
    if (bad && S.open[i] < 0) {
        out_t *u;
        if (S.nout == OUTS) {           /* the oldest that is over makes room; one still open is written to later */
            int o = 0;
            while (o < OUTS - 1 && (S.open[0] == o || S.open[1] == o || S.open[2] == o)) o++;
            memmove(&S.out[o], &S.out[o + 1], sizeof S.out[0] * (size_t)(OUTS - 1 - o));
            S.nout--;
            for (int k = 0; k < NC; k++) if (S.open[k] > o) S.open[k]--;
        }
        u = &S.out[S.nout];
        memset(u, 0, sizeof *u);
        u->line = i; u->start = t - 60; u->rsrp = s->ok ? s->rsrp : 0;
        snprintf(u->why, sizeof u->why, "%s", no_net(s->type) || (!s->ok && !s->up) ? "无服务或未注册网络" : !s->up ? "拨号中断" : s->ok && s->rsrp < -115 ? "信号过弱" : "运营商网络不可用");
        S.open[i] = S.nout++;
        S.dirty = 1;
    } else if (!bad && S.open[i] >= 0) {
        out_t *u = &S.out[S.open[i]];
        u->end = t;
        if (was_cell >= 0 && S.curcell[i] >= 0 && was_cell != S.curcell[i] && strlen(u->why) < 30) snprintf(u->why + strlen(u->why), sizeof u->why - strlen(u->why), "，已切换基站");
        S.open[i] = -1;
        S.dirty = 1;
        if (u->end - u->start >= 120) life_note("%s 中断 %ld 分钟：%s", NAME[i], (u->end - u->start) / 60, u->why);
    }
}

/* ------------------------------------------------ failover */

static int only_ai(int i)               /* 分流 keeps this card for AI and nothing else: its address must stay the account's own */
{
    char w[8];
    if (!rp_on()) return 0;
    rp_way("ai", w);
    if (strcmp(w, ID[i])) return 0;
    rp_way("intl", w); if (!strcmp(w, ID[i])) return 0;
    rp_way("cn", w);
    return strcmp(w, ID[i]) != 0;
}
static int stands_in(int i) { return i > 0 && (S.sub[i] < 0 ? !only_ai(i) : S.sub[i]); }       /* mu held */
static int sub_word(int i, char *o, size_t cap)         /* why it does or does not */
{
    int v = stands_in(i);
    if (!i) snprintf(o, cap, "默认上网出口");
    else if (S.sub[i] < 0) snprintf(o, cap, "%s", v ? "无专用用途，默认可作备用" : "AI 专用，默认不作备用");
    else snprintf(o, cap, "%s", v ? only_ai(i) ? "已打开，AI 专用卡将承载其他流量" : "手动打开" : "手动关闭");
    return v;
}
static void when_down(int i, cJSON *kinds, char *o, size_t cap)         /* all that happens when this card is down, in words. mu held */
{
    char w[8];
    size_t n = 0;
    cJSON *k, *t;
    o[0] = 0;
    if (!i) {
        n += (size_t)snprintf(o, cap, "%s", "连续 3 分钟异常时，");
        if (!S.fo_on) n = (size_t)snprintf(o, cap, "自动切换已关闭，等待恢复");
        else if (stands_in(1) || stands_in(2)) snprintf(o + n, cap - n, "切换至%s%s%s", stands_in(1) ? NAME[1] : NAME[2], stands_in(1) && stands_in(2) ? "，异常时继续切换至" : "", stands_in(1) && stands_in(2) ? NAME[2] : "");
        else n = (size_t)snprintf(o, cap, "无备用卡，等待恢复");
        n = strlen(o);
    }
    if (rp_on()) cJSON_ArrayForEach(k, kinds) {
        cJSON *main_ = cJSON_GetObjectItem(k, "main");
        char to[8], nm[40];
        txt(k, "to", to, sizeof to); txt(k, "name", nm, sizeof nm);
        if (strcmp(to, ID[i]) || n + 120 > cap) continue;
        n += (size_t)snprintf(o + n, cap - n, "%s%s", n ? "；" : "", nm);
        if (cJSON_IsTrue(cJSON_GetObjectItem(k, "stop"))) { n += (size_t)snprintf(o + n, cap - n, "停用，不切换"); continue; }
        if (!cJSON_IsTrue(main_)) { n += (size_t)snprintf(o + n, cap - n, "跟随国内和国外"); continue; }
        t = cJSON_GetArrayItem(cJSON_GetObjectItem(k, "then"), 0);
        snprintf(w, sizeof w, "%.7s", cJSON_IsString(t) ? t->valuestring : "");
        n += (size_t)snprintf(o + n, cap - n, "切换至%s", !strcmp(w, "节点") ? "代理节点" : !strcmp(w, "DIRECT") || !w[0] ? i ? "卡 1" : "默认出口" : name_of(w));
    }
    if (!n) snprintf(o, cap, "%s", "无专用流量，不受影响");
}
static void fo_apply(int line)
{
    char ifn[24] = "";
    if (line >= 0 && dev_line_ifname(line, ifn, sizeof ifn)) line = -1;
    lan_failover(line, line >= 0 ? 0 : -1);
    proxy_bind(line >= 0 ? ifn : "");
}
static pthread_mutex_t fomu = PTHREAD_MUTEX_INITIALIZER;        /* one change of card at a time; before mu */
static void failover(long t)            /* once a minute, after the quality is in, and when a stand-in is changed */
{
    int want, was, usable[NC], ok = 1;
    pthread_mutex_lock(&fomu);
    for (int i = 0; i < NC; i++) usable[i] = dev_line_usable(i);
    pthread_mutex_lock(&mu);
    was = want = S.fo_line;
    if (!S.fo_on || dev_bonded_now() == 1 || dev_data_off() || !usable[0]) ok = 0;
    if (!ok) want = -1;
    else if (want < 0) {
        if (S.bad[0] >= 3) for (int i = 1; i < NC; i++) if (usable[i] && S.good[i] >= 2 && stands_in(i)) { want = i; snprintf(S.fo_why, sizeof S.fo_why, "卡 1 连续 %d 分钟%s", S.bad[0], S.m[0][MINS - 1].loss >= 50 ? "丢包" : "延迟过高"); break; }
    } else {
        if (S.good[0] >= 5) want = -1;
        else if (!usable[want] || S.bad[want] >= 2 || !stands_in(want)) {
            int other = -1;
            for (int i = 1; i < NC; i++) if (i != want && usable[i] && S.good[i] >= 2 && stands_in(i)) other = i;
            want = other;
        }
    }
    if (want != was) { S.fo_line = want; S.fo_since = t; }
    pthread_mutex_unlock(&mu);
    if (want != was) {
        fo_apply(want);
        if (want >= 0) life_note("卡 1 网络异常，已切换至%s", NAME[want]);
        else if (was >= 0) life_note("%s", ok ? "卡 1 已恢复，已切回" : "自动切换已停止，已恢复原线路");
    }
    pthread_mutex_unlock(&fomu);
}

/* ------------------------------------------------ looking */

static long g_qmin;                 /* the test's minutes go by with each look */
static long min_of(long t) { return quick() ? 30000000 + g_qmin : t / 60; }
static void minute(long t, const sig_t *sg)
{
    int rtt[NC], loss[NC], usable[NC];
    long m = min_of(t);
    for (int i = 0; i < NC; i++) { usable[i] = dev_line_usable(i); if (usable[i]) probe_card(i, &rtt[i], &loss[i]); else { rtt[i] = -1; loss[i] = -1; } }
    pthread_mutex_lock(&mu);
    if (S.mat && m > S.mat) {
        long sh = m - S.mat;
        for (int i = 0; i < NC; i++) {
            if (sh >= MINS) memset(S.m[i], 0, sizeof S.m[i]);
            else { memmove(&S.m[i][0], &S.m[i][sh], sizeof(minute_t) * (size_t)(MINS - sh)); memset(&S.m[i][MINS - sh], 0, sizeof(minute_t) * (size_t)sh); }
            for (long k = (sh < MINS ? MINS - sh : 0); k < MINS - 1; k++) S.m[i][k].rtt = -2;  /* -2: not looked */
        }
    } else if (!S.mat) for (int i = 0; i < NC; i++) for (int k = 0; k < MINS; k++) S.m[i][k].rtt = -2;
    S.mat = m;
    for (int i = 0; i < NC; i++) {
        minute_t *x = &S.m[i][MINS - 1];
        int was_cell = S.curcell[i];
        x->rtt = (short)(loss[i] < 0 ? -2 : rtt[i]);
        x->loss = (signed char)loss[i];
        x->up = (signed char)(usable[i] ? sg[i].up : -1);
        x->rsrp = (short)(sg[i].ok ? sg[i].rsrp : 0);
        x->sinr = (short)(sg[i].ok ? lround(sg[i].sinr * 10) : 0);
        if (loss[i] < 0) { S.bad[i] = S.good[i] = 0; outage(i, 0, &sg[i], t, was_cell); continue; }
        {
            int bad = loss[i] >= 50 || rtt[i] >= 800, good = loss[i] == 0 && rtt[i] >= 0 && rtt[i] < 600;       /* a foreign card asks from far away: 300 to 500 ms is its usual */
            S.bad[i] = bad ? S.bad[i] + 1 : 0;
            S.good[i] = good ? S.good[i] + 1 : 0;
            if (loss[i] == 100 && S.bad[i] >= 2) outage(i, 1, &sg[i], t, was_cell);
            else if (loss[i] < 100) outage(i, 0, &sg[i], t, was_cell);
        }
        if (S.curcell[i] >= 0 && rtt[i] >= 0) { cell_t *c = &S.cell[S.curcell[i]]; c->rtt = (c->rtt * c->rttn + rtt[i]) / (c->rttn + 1); c->rttn++; }
    }
    pthread_mutex_unlock(&mu);
    failover(t);
}

static void five(long t)                /* mu held: the five-minute means of the signal */
{
    long f = quick() ? min_of(t) / 5 : t / 300;
    if (S.s5at && f > S.s5at) {
        long sh = f - S.s5at;
        for (int i = 0; i < NC; i++) {
            if (sh >= SIG5) memset(S.s5[i], 0, sizeof S.s5[i]);
            else { memmove(&S.s5[i][0], &S.s5[i][sh], sizeof(sig5_t) * (size_t)(SIG5 - sh)); memset(&S.s5[i][SIG5 - sh], 0, sizeof(sig5_t) * (size_t)sh); }
        }
    }
    S.s5at = f;
    for (int i = 0; i < NC; i++) {
        int n = 0, r = 0, q = 0;
        for (int k = MINS - 5; k < MINS; k++) if (S.m[i][k].rsrp) { n++; r += S.m[i][k].rsrp; q += S.m[i][k].sinr; }
        if (n) { S.s5[i][SIG5 - 1].rsrp = (short)(r / n); S.s5[i][SIG5 - 1].sinr = (short)(q / n); S.dirty = 1; }
    }
}

/* ------------------------------------------------ sharing the cards out by how good they are */

/* Each card's part of the new connections, when 平摊 is on and the cards are not bonded: the speed it showed last
 * (a speed test of the past two weeks, else what such a card usually does), less for loss and for delay. */
static void weigh(long t)
{
    int w[NC] = { 0 }, usable[NC], n = 0, sum = 0, big = 0, bonded = dev_bonded_now(), off = dev_data_off();
    double sc[NC] = { 0 }, tot = 0;
    char why[80] = "";
    for (int i = 0; i < NC; i++) usable[i] = dev_line_usable(i);
    pthread_mutex_lock(&mu);
    for (int i = 0; i < NC; i++) {
        int m = 0, rs = 0, rn = 0, ls = 0;
        long newest = 0;
        double base = i ? 80 : 300;
        if (!usable[i]) continue;
        for (int k = MINS - 5; k < MINS; k++) { minute_t *x = &S.m[i][k]; if (x->rtt == -2 || x->loss < 0) continue; m++; ls += x->loss; if (x->rtt > 0) { rs += x->rtt; rn++; } }
        if (!m || !rn || ls / m >= 50) continue;
        for (int k = 0; k < S.nsp; k++) if (S.sp[k].line == i && S.sp[k].down > 0 && S.sp[k].at > newest && t - S.sp[k].at < 14 * 86400) { newest = S.sp[k].at; base = S.sp[k].down; }
        sc[i] = base * pow(1 - ls / (double)m / 100.0, 2) * 100.0 / (100.0 + (double)rs / rn);
        if (sc[i] > 0) { tot += sc[i]; n++; }
    }
    if (n >= 2) {
        for (int i = 0; i < NC; i++) if (sc[i] > 0) { w[i] = (int)lround(sc[i] / tot * 20) * 5; if (w[i] < 5) w[i] = 5; sum += w[i]; if (w[i] > w[big]) big = i; }
        w[big] += 100 - sum;
    }
    if (bonded == 1) snprintf(why, sizeof why, "%s", "聚合已打开，由聚合分配");
    else if (S.fo_line >= 0) snprintf(why, sizeof why, "卡 1 异常，默认流量已切换至%s", NAME[S.fo_line]);
    else if (off) snprintf(why, sizeof why, "%s", "蜂窝数据已关闭");
    else if (n < 2) snprintf(why, sizeof why, "%s", "可用 SIM 卡不足两张");
    memcpy(S.w, w, sizeof w); memcpy(S.wscore, sc, sizeof sc); snprintf(S.wwhy, sizeof S.wwhy, "%s", why);
    pthread_mutex_unlock(&mu);
    if (why[0]) memset(w, 0, sizeof w);
    lan_weights(w, why);
}

static void look(long t, int new_minute)
{
    size_t cap = 512 * 1024;
    char *b = malloc(cap);
    cJSON *s = NULL, *m;
    sig_t sg[NC];
    int i = 0;
    memset(sg, 0, sizeof sg);
    if (b) {
        s = local_http(9460, "GET", "/state", NULL, NULL, b, cap, 8000) == 200 ? cJSON_Parse(b) : NULL;
        dev_state_fix(s);
        explicit_bzero(b, cap);
        free(b);
    }
    pthread_mutex_lock(&mu);
    if (s) {
        cJSON_ArrayForEach(m, cJSON_GetObjectItem(s, "modems")) {
            if (i == NC) break;
            signal_of(i, m, cJSON_GetObjectItem(s, "net"), &sg[i]);
            S.sig_ok[i] = sg[i].ok; S.sig_rsrp[i] = sg[i].rsrp; S.sig_nr[i] = sg[i].nr; S.sig_up[i] = sg[i].up; S.sig_sinr[i] = sg[i].sinr; snprintf(S.sig_type[i], sizeof S.sig_type[i], "%s", sg[i].type);
            cell_seen(i, &sg[i], t);
            card_count(i, m, t);
            if (new_minute && S.curcell[i] >= 0 && sg[i].ok) {
                cell_t *c = &S.cell[S.curcell[i]];
                c->rsrp = (c->rsrp * c->n + sg[i].rsrp) / (c->n + 1);
                c->sinr = (c->sinr * c->n + sg[i].sinr) / (c->n + 1);
                c->n++;
                S.dirty = 1;
            }
            i++;
        }
        hosts_seen(cJSON_GetObjectItem(s, "clients"), t);
    }
    pthread_mutex_unlock(&mu);
    cJSON_Delete(s);
    conns(t);
    if (new_minute) {
        minute(t, sg);
        pthread_mutex_lock(&mu);
        if (min_of(t) % 5 == 0) five(t);
        for (int k = 0; k < S.nh; k++) {
            host_t *h = &S.h[k];
            if (h->uday != ymd(t)) { h->uday = ymd(t); h->umin = 0; }
            if (h->ub >= 30 * 1024) { h->umin++; S.dirty = 1; }
            h->ub = 0;
        }
        if (S.rep_seen != ym(t)) {
            if (S.rep_seen) { S.rep_new = S.rep_seen; life_note("%d 月流量月报已生成", S.rep_seen % 100); }
            S.rep_seen = ym(t); S.dirty = 1;
        }
        pthread_mutex_unlock(&mu);
        caps(t);
        weigh(t);
    }
}

static void *watcher(void *a)
{
    long lastm = 0;
    (void)a;
    lan_net();
    for (int k = 0; ; k++) {
        long t = now_s();
        int nm = t / 60 != lastm || quick();
        if (quick()) g_qmin++;
        look(t, nm);
        if (nm) lastm = t / 60;
        if (k % 40 == 39) lan_net();
        pthread_mutex_lock(&mu);
        if (S.dirty && (t - S.saved >= (quick() ? 1 : 3 * 3600) || t / 86400 != S.saved / 86400)) write_out();
        pthread_mutex_unlock(&mu);
        nap(quick() ? 250 : 15000);
    }
    return NULL;
}

void stats_start(const char *home)
{
    pthread_t t;
    snprintf(g_file, sizeof g_file, "%s/stats.json", home);
    S.fo_on = 1; S.sched_hour = 4; S.sched_lite = 1;
    S.fo_line = -1;
    for (int i = 0; i < NC; i++) S.sub[i] = -1;
    for (int i = 0; i < NC; i++) { S.open[i] = -1; S.curcell[i] = -1; }
    S.counting = -1;
    snprintf(S.view_kind, sizeof S.view_kind, "dev"); snprintf(S.view_month, sizeof S.view_month, "this"); snprintf(S.view_per, sizeof S.view_per, "today"); snprintf(S.view_line, sizeof S.view_line, "0");
    read_in();
    if (S.sched_hour < 0 || S.sched_hour > 23) S.sched_hour = 4;
    S.saved = now_s();
    pthread_create(&t, NULL, watcher, NULL);
    pthread_create(&t, NULL, sniff, NULL);
}

void stats_speed(int line, double down, double up, double ping, long long used, int scheduled)
{
    sp_t *s;
    if (line < -1 || line >= NC) return;
    pthread_mutex_lock(&mu);
    if (S.nsp == SPEEDS) { memmove(&S.sp[0], &S.sp[1], sizeof S.sp[0] * (SPEEDS - 1)); S.nsp--; }
    s = &S.sp[S.nsp++];
    s->line = line; s->sched = scheduled; s->at = now_s(); s->down = down; s->up = up; s->ping = ping; s->used = used;
    S.dirty = 1;
    pthread_mutex_unlock(&mu);
}
int stats_sched_due(void)
{
    long t = now_s();
    struct tm m = loc(t);
    int due = 0;
    pthread_mutex_lock(&mu);
    if (S.sched_on && m.tm_hour == S.sched_hour && S.sched_last != ymd(t)) { S.sched_last = ymd(t); S.dirty = 1; due = 1; }
    pthread_mutex_unlock(&mu);
    return due;
}

/* ------------------------------------------------ answers */

static int per_from(const char *p, long t, int *from, int *to)  /* a day key range; 0 when it is all of it */
{
    *to = ymd(t);
    if (!strcmp(p, "today")) { *from = *to; return 1; }
    if (!strcmp(p, "week")) { *from = week_start(t); return 1; }
    if (!strcmp(p, "month")) { *from = ym(t) * 100 + 1; return 1; }
    if (!strcmp(p, "yday")) { *from = *to = ymd(t - 86400); return 1; }
    *from = 0;
    return 0;
}
static rt_t card_per(int i, const char *p, long t) { int f, to; return per_from(p, t, &f, &to) ? sum_from(S.c[i].dy, DAYS, f, to) : S.c[i].total; }
static rt_t host_per(const host_t *h, const char *p, long t) { int f, to; return per_from(p, t, &f, &to) ? sum_from(h->dy, HDAYS, f, to) : h->total; }

static double forecast(int i, long t, long long *used, long long *plan)       /* bytes by the end of the card's month, -1 unknown */
{
    int day = 1;
    long long u = 0, p = 0;
    rt_t w = { 0, 0 };
    struct tm m = loc(t);
    int left, dim;
    static const int D[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (life_month(i, &u, &p, &day)) return -1;
    *used = u; *plan = p;
    for (int k = 1; k <= 7; k++) { rt_t d = sum_from(S.c[i].dy, DAYS, ymd(t - k * 86400L), ymd(t - k * 86400L)); w.rx += d.rx; w.tx += d.tx; }
    dim = D[m.tm_mon] + (m.tm_mon == 1 && (m.tm_year + 1900) % 4 == 0);
    if (day > dim) day = dim;           /* the 31st in a month without one: its last day */
    left = m.tm_mday < day ? day - m.tm_mday : dim - m.tm_mday + day;
    return (double)u + (double)(w.rx + w.tx) / 7.0 * left;
}

static cJSON *summary(long t)
{
    cJSON *o = cJSON_CreateObject(), *a, *q;
    static const char *const P[] = { "today", "yday", "week", "month", "total" };
    rt_t all[5] = { { 0, 0 } };
    a = cJSON_AddArrayToObject(o, "cards");
    for (int i = 0; i < NC; i++) {
        long long used = 0, plan = 0;
        double fc = forecast(i, t, &used, &plan);
        q = cJSON_CreateObject();
        STR(q, "id", ID[i]);
        for (int k = 0; k < 5; k++) { rt_t r = card_per(i, P[k], t); cJSON_AddItemToObject(q, P[k], rt_json(r)); all[k].rx += r.rx; all[k].tx += r.tx; }
        NUM(q, "since", S.c[i].since);
        if (fc >= 0) { NUM(q, "forecast", fc); NUM(q, "plan", plan); NUM(q, "used", used); cJSON_AddBoolToObject(q, "over", plan > 0 && fc > plan); }
        cJSON_AddItemToArray(a, q);
    }
    q = cJSON_AddObjectToObject(o, "all");
    for (int k = 0; k < 5; k++) cJSON_AddItemToObject(q, P[k], rt_json(all[k]));
    NUM(o, "counting", S.counting);
    {
        rt_t d = { 0, 0 };
        for (int i = 0; i < S.nh; i++) { rt_t r = host_per(&S.h[i], "today", t); d.rx += r.rx; d.tx += r.tx; }
        cJSON_AddItemToObject(o, "hosts_today", rt_json(d));
    }
    q = cJSON_AddObjectToObject(o, "failover");
    cJSON_AddBoolToObject(q, "on", S.fo_on); NUM(q, "line", S.fo_line); STR(q, "id", S.fo_line >= 0 ? ID[S.fo_line] : ""); NUM(q, "since", S.fo_since); STR(q, "why", S.fo_line >= 0 ? S.fo_why : "");
    a = cJSON_AddArrayToObject(q, "cards");
    {
        cJSON *k = rp_kinds(), *c;
        for (int i = 0; i < NC; i++) {
            char w[600];
            cJSON_AddItemToArray(a, c = cJSON_CreateObject());
            STR(c, "id", ID[i]);
            cJSON_AddBoolToObject(c, "use", sub_word(i, w, sizeof w)); STR(c, "why", w);
            cJSON_AddBoolToObject(c, "own", S.sub[i] >= 0); cJSON_AddBoolToObject(c, "ai", only_ai(i));
            when_down(i, k, w, sizeof w); STR(c, "down", w);
        }
        cJSON_Delete(k);
    }
    q = cJSON_AddObjectToObject(o, "sched");
    cJSON_AddBoolToObject(q, "on", S.sched_on); NUM(q, "hour", S.sched_hour); cJSON_AddBoolToObject(q, "lite", S.sched_lite);
    a = cJSON_AddArrayToObject(o, "news");
    for (int i = 0; i < S.nnews; i++) { cJSON *n = cJSON_CreateObject(); STR(n, "mac", S.news[i].mac); STR(n, "name", S.news[i].name); NUM(n, "at", S.news[i].at); cJSON_AddItemToArray(a, n); }
    a = cJSON_AddArrayToObject(o, "quality");
    for (int i = 0; i < NC; i++) {
        int n = 0, ok = 0, rs = 0, rn = 0;
        for (int k = 0; k < MINS; k++) { minute_t *x = &S.m[i][k]; if (x->rtt == -2 || x->loss < 0 || (!x->rtt && !x->loss && !x->up)) continue; n++; if (x->loss < 100) ok++; if (x->rtt > 0) { rs += x->rtt; rn++; } }
        q = cJSON_CreateObject();
        STR(q, "id", ID[i]); NUM(q, "minutes", n); NUM(q, "avail", n ? 100.0 * ok / n : -1); NUM(q, "rtt", rn ? rs / rn : -1);
        NUM(q, "now_rtt", S.m[i][MINS - 1].rtt); NUM(q, "now_loss", S.m[i][MINS - 1].loss);
        cJSON_AddItemToArray(a, q);
    }
    return o;
}

typedef struct { double v; int i; } rank_t;
static int cmp_rank(const void *a, const void *b) { double x = ((const rank_t *)a)->v, y = ((const rank_t *)b)->v; return x < y ? 1 : x > y ? -1 : ((const rank_t *)a)->i - ((const rank_t *)b)->i; }

static cJSON *rank(long t, const char *per, const char *dir)    /* devices and cards, most first */
{
    cJSON *o = cJSON_CreateObject(), *a;
    rank_t r[HOSTS];
    double total = 0;
    int n = 0;
    STR(o, "per", per);
    for (int i = 0; i < S.nh; i++) {
        rt_t x = host_per(&S.h[i], per, t);
        double v = !strcmp(dir, "down") ? (double)x.rx : !strcmp(dir, "up") ? (double)x.tx : (double)(x.rx + x.tx);
        if (v <= 0) continue;
        r[n].v = v; r[n].i = i; n++; total += v;
    }
    qsort(r, (size_t)n, sizeof r[0], cmp_rank);
    a = cJSON_AddArrayToObject(o, "devices");
    for (int k = 0; k < n; k++) {
        host_t *h = &S.h[r[k].i];
        rt_t x = host_per(h, per, t);
        cJSON *q = cJSON_CreateObject();
        STR(q, "mac", h->mac); STR(q, "name", h->name[0] ? h->name : h->mac); STR(q, "ip", h->ip);
        NUM(q, "down", x.rx); NUM(q, "up", x.tx); NUM(q, "share", total > 0 ? 100.0 * r[k].v / total : 0);
        cJSON_AddBoolToObject(q, "online", t - h->last < 120); cJSON_AddBoolToObject(q, "capped", h->capped);
        cJSON_AddItemToArray(a, q);
    }
    {
        rank_t c[NC];
        double ct = 0;
        for (int i = 0; i < NC; i++) { rt_t x = card_per(i, per, t); c[i].v = !strcmp(dir, "down") ? (double)x.rx : !strcmp(dir, "up") ? (double)x.tx : (double)(x.rx + x.tx); c[i].i = i; ct += c[i].v; }
        qsort(c, NC, sizeof c[0], cmp_rank);
        a = cJSON_AddArrayToObject(o, "cards");
        for (int k = 0; k < NC; k++) {
            rt_t x = card_per(c[k].i, per, t);
            cJSON *q = cJSON_CreateObject();
            STR(q, "id", ID[c[k].i]); NUM(q, "down", x.rx); NUM(q, "up", x.tx); NUM(q, "share", ct > 0 ? 100.0 * c[k].v / ct : 0);
            cJSON_AddItemToArray(a, q);
        }
    }
    return o;
}

static cJSON *series_card(int i, long t)
{
    cJSON *o = cJSON_CreateObject(), *a;
    int h0 = hour_of(t) - 23;
    STR(o, "id", ID[i]);
    a = cJSON_AddArrayToObject(o, "hours");     /* the last 24, oldest first: [hour start, rx, tx] */
    for (int h = h0; h <= hour_of(t); h++) {
        rt_t r = sum_from(S.c[i].hr, HOURS, h, h);
        cJSON *e = cJSON_CreateArray();
        cJSON_AddItemToArray(e, cJSON_CreateNumber((double)h * 3600)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.tx));
        cJSON_AddItemToArray(a, e);
    }
    a = cJSON_AddArrayToObject(o, "days");      /* the last 30 */
    for (int k = 29; k >= 0; k--) {
        int d = ymd(t - k * 86400L);
        rt_t r = sum_from(S.c[i].dy, DAYS, d, d);
        cJSON *e = cJSON_CreateArray();
        cJSON_AddItemToArray(e, cJSON_CreateNumber(d)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.tx));
        cJSON_AddItemToArray(a, e);
    }
    a = cJSON_AddArrayToObject(o, "months");    /* the last 12 */
    {
        struct tm m = loc(t);
        int y = m.tm_year + 1900, mo = m.tm_mon + 1;
        for (int k = 11; k >= 0; k--) {
            int yy = y, mm = mo - k;
            while (mm < 1) { mm += 12; yy--; }
            rt_t r = sum_from(S.c[i].dy, DAYS, yy * 10000 + mm * 100 + 1, yy * 10000 + mm * 100 + 31);
            cJSON *e = cJSON_CreateArray();
            cJSON_AddItemToArray(e, cJSON_CreateNumber(yy * 100 + mm)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.tx));
            cJSON_AddItemToArray(a, e);
        }
    }
    return o;
}


static cJSON *sites_out(const site_t *l, int n, int max)
{
    rank_t r[GSITES];
    int k = 0;
    double total = 0;
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; i < n; i++) if (l[i].name[0]) { r[k].v = (double)(l[i].b.rx + l[i].b.tx); r[k].i = i; total += r[k].v; k++; }
    qsort(r, (size_t)k, sizeof r[0], cmp_rank);
    for (int i = 0; i < k && i < max; i++) {
        cJSON *q = cJSON_CreateObject();
        STR(q, "name", l[r[i].i].name); NUM(q, "down", l[r[i].i].b.rx); NUM(q, "up", l[r[i].i].b.tx); NUM(q, "share", total > 0 ? 100 * r[i].v / total : 0);
        cJSON_AddItemToArray(a, q);
    }
    return a;
}

static cJSON *device(const char *mac, long t)
{
    host_t *h = host_by_mac(mac);
    cJSON *o, *a;
    static const char *const P[] = { "today", "yday", "week", "month", "total" };
    if (!h) return NULL;
    o = cJSON_CreateObject();
    STR(o, "mac", h->mac); STR(o, "name", h->name); STR(o, "ip", h->ip); NUM(o, "first", h->first); NUM(o, "last", h->last);
    cJSON_AddBoolToObject(o, "online", t - h->last < 120);
    for (int k = 0; k < 5; k++) cJSON_AddItemToObject(o, P[k], rt_json(host_per(h, P[k], t)));
    a = cJSON_AddArrayToObject(o, "hours");
    for (int x = hour_of(t) - 23; x <= hour_of(t); x++) { rt_t r = sum_from(h->hr, HOURS, x, x); cJSON *e = cJSON_CreateArray(); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)x * 3600)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.tx)); cJSON_AddItemToArray(a, e); }
    a = cJSON_AddArrayToObject(o, "days");
    for (int k = 29; k >= 0; k--) { int d = ymd(t - k * 86400L); rt_t r = sum_from(h->dy, HDAYS, d, d); cJSON *e = cJSON_CreateArray(); cJSON_AddItemToArray(e, cJSON_CreateNumber(d)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)r.tx)); cJSON_AddItemToArray(a, e); }
    cJSON_AddItemToObject(o, "sites_today", sites_out(h->sday == ymd(t) ? h->today : (site_t[HSITES]){ { "", { 0, 0 } } }, h->sday == ymd(t) ? HSITES : 0, 20));
    cJSON_AddItemToObject(o, "sites_month", sites_out(h->month, h->smon == ym(t) ? HSITES : 0, 20));
    a = cJSON_AddObjectToObject(o, "cap");
    STR(a, "per", h->cap_kind == 1 ? "day" : h->cap_kind == 2 ? "month" : ""); NUM(a, "bytes", h->cap); NUM(a, "used", h->cap_kind ? host_used(h, h->cap_kind, t) : 0); cJSON_AddBoolToObject(a, "capped", h->capped);
    return o;
}

static double cell_score(const cell_t *c) { double s = c->sinr > -10 ? c->sinr : -10; return (log2(1 + pow(10, s / 10)) * 10) - (c->rttn ? c->rtt / 20 : 0) + (c->rsrp + 140) / 10; }
static cJSON *cells_out(void)
{
    rank_t r[CELLS];
    cJSON *a = cJSON_CreateArray();
    int n = 0;
    for (int i = 0; i < S.ncell; i++) if (S.cell[i].n >= 1) { r[n].v = cell_score(&S.cell[i]); r[n].i = i; n++; }
    qsort(r, (size_t)n, sizeof r[0], cmp_rank);
    for (int k = 0; k < n; k++) {
        cell_t *c = &S.cell[r[k].i];
        cJSON *q = cJSON_CreateObject();
        STR(q, "id", ID[c->line]); NUM(q, "key", r[k].i); NUM(q, "pci", c->pci); NUM(q, "band", c->band); cJSON_AddBoolToObject(q, "nr", c->nr); NUM(q, "cid", c->cid); NUM(q, "arfcn", c->arfcn);
        STR(q, "op", c->op); NUM(q, "rsrp", lround(c->rsrp)); NUM(q, "sinr", round(c->sinr * 10) / 10); NUM(q, "rtt", c->rttn ? lround(c->rtt) : -1); NUM(q, "minutes", c->n);
        NUM(q, "bytes", c->bytes); NUM(q, "first", c->first); NUM(q, "last", c->last); NUM(q, "score", round(r[k].v * 10) / 10);
        cJSON_AddBoolToObject(q, "now", S.curcell[c->line] == r[k].i); cJSON_AddBoolToObject(q, "lockable", c->line == 0 && c->arfcn > 0 && (!c->nr || c->band > 0));
        cJSON_AddItemToArray(a, q);
    }
    return a;
}

static cJSON *quality(int i)
{
    cJSON *o = cJSON_CreateObject(), *a;
    STR(o, "id", ID[i]);
    NUM(o, "at", S.mat * 60);
    a = cJSON_AddArrayToObject(o, "minutes");   /* the last day, oldest first, five minutes to a point: [rtt, loss, rsrp, sinr] */
    for (int k = 0; k < MINS; k += 5) {
        int n = 0, rs = 0, rn = 0, ls = 0, sr = 0, sq = 0, sn = 0;
        for (int j = k; j < k + 5; j++) { minute_t *x = &S.m[i][j]; if (x->rtt == -2 || x->loss < 0) continue; n++; ls += x->loss; if (x->rtt > 0) { rs += x->rtt; rn++; } if (x->rsrp) { sr += x->rsrp; sq += x->sinr; sn++; } }
        cJSON *e = cJSON_CreateArray();
        cJSON_AddItemToArray(e, cJSON_CreateNumber(rn ? rs / rn : -1)); cJSON_AddItemToArray(e, cJSON_CreateNumber(n ? ls / n : -1));
        cJSON_AddItemToArray(e, cJSON_CreateNumber(sn ? sr / sn : 0)); cJSON_AddItemToArray(e, cJSON_CreateNumber(sn ? sq / sn / 10.0 : 0));
        cJSON_AddItemToArray(a, e);
    }
    a = cJSON_AddArrayToObject(o, "week");      /* the signal over a week, an hour to a point: [rsrp, sinr] */
    for (int k = 0; k < SIG5; k += 12) {
        int n = 0, r = 0, q = 0;
        for (int j = k; j < k + 12; j++) if (S.s5[i][j].rsrp) { n++; r += S.s5[i][j].rsrp; q += S.s5[i][j].sinr; }
        cJSON *e = cJSON_CreateArray();
        cJSON_AddItemToArray(e, cJSON_CreateNumber(n ? r / n : 0)); cJSON_AddItemToArray(e, cJSON_CreateNumber(n ? q / n / 10.0 : 0));
        cJSON_AddItemToArray(a, e);
    }
    return o;
}
static cJSON *outs_out(int max)
{
    cJSON *a = cJSON_CreateArray();
    for (int k = S.nout - 1, n = 0; k >= 0 && n < max; k--, n++) {
        cJSON *q = cJSON_CreateObject();
        STR(q, "id", ID[S.out[k].line]); NUM(q, "start", S.out[k].start); NUM(q, "end", S.out[k].end); NUM(q, "rsrp", S.out[k].rsrp); STR(q, "why", S.out[k].why);
        cJSON_AddBoolToObject(q, "going", S.open[S.out[k].line] == k);
        cJSON_AddItemToArray(a, q);
    }
    return a;
}
static cJSON *speeds_out(void)
{
    cJSON *a = cJSON_CreateArray();
    for (int k = S.nsp - 1; k >= 0; k--) { sp_t *s = &S.sp[k]; cJSON *q = cJSON_CreateObject(); STR(q, "id", s->line >= 0 && s->line < NC ? ID[s->line] : "全部"); NUM(q, "at", s->at); cJSON_AddBoolToObject(q, "sched", s->sched); NUM(q, "down", round(s->down * 10) / 10); NUM(q, "up", round(s->up * 10) / 10); NUM(q, "ping", lround(s->ping)); NUM(q, "used", s->used); cJSON_AddItemToArray(a, q); }
    return a;
}

static void qv(const char *q, const char *k, char *out, size_t cap)    /* a value from the query string */
{
    size_t l = strlen(k);
    out[0] = 0;
    for (const char *p = q; p && *p; p = strchr(p, '&') ? strchr(p, '&') + 1 : NULL)
        if (!strncmp(p, k, l) && p[l] == '=') { size_t n = strcspn(p + l + 1, "&"); if (n >= cap) n = cap - 1; memcpy(out, p + l + 1, n); out[n] = 0; for (char *c = out; *c; c++) if (*c == '%' && c[1] == '3' && (c[2] == 'A' || c[2] == 'a')) { *c = ':'; memmove(c + 1, c + 3, strlen(c + 3) + 1); } return; }
}

static cJSON *nbr(void)
{
    size_t cap = 512 * 1024;
    char *b = malloc(cap);
    cJSON *s = NULL, *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "cells"), *e, *n;
    if (b) { s = local_http(9460, "GET", "/state", NULL, NULL, b, cap, 8000) == 200 ? cJSON_Parse(b) : NULL; free(b); }
    n = cJSON_GetObjectItem(s, "neighbor");
    {
        char st[32]; txt(n, "status", st, sizeof st); STR(o, "status", st);
        cJSON_AddBoolToObject(o, "on", cJSON_IsTrue(cJSON_GetObjectItem(n, "enabled")));
    }
    for (int k = 0; k < 2; k++) cJSON_ArrayForEach(e, cJSON_GetObjectItem(k ? cJSON_GetObjectItem(n, "lte") : n, "cells")) {
        cJSON *q = cJSON_CreateObject();
        char rat[8];
        txt(e, "rat", rat, sizeof rat);
        STR(q, "rat", rat[0] ? rat : k ? "LTE" : "NR");
        NUM(q, "pci", val(e, "pci")); NUM(q, "arfcn", has(e, "arfcn") ? val(e, "arfcn") : val(e, "earfcn")); NUM(q, "band", val(e, "band"));
        NUM(q, "rsrp", has(e, "rsrp_dbm") ? val(e, "rsrp_dbm") : val(e, "rsrp")); NUM(q, "rsrq", has(e, "rsrq_db") ? val(e, "rsrq_db") : val(e, "rsrq"));
        if (cJSON_GetArraySize(a) < 40) cJSON_AddItemToArray(a, q); else cJSON_Delete(q);
    }
    cJSON_Delete(s);
    return o;
}

/* ------------------------------------------------ the month's report */

static int month_add(int key, int k) { int y = key / 100, m = key % 100 + k; while (m < 1) { m += 12; y--; } while (m > 12) { m -= 12; y++; } return y * 100 + m; }
static int days_in(int key) { static const int D[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; int y = key / 100, m = key % 100; return m < 1 || m > 12 ? 31 : D[m - 1] + (m == 2 && y % 4 == 0); }
static cJSON *month(int key, long t)       /* mu held */
{
    cJSON *o = cJSON_CreateObject(), *a, *q;
    int prev = month_add(key, -1), lo = key * 100 + 1, hi = key * 100 + 31, nd = days_in(key), gone = key == ym(t) ? loc(t).tm_mday : nd, peak = 0;
    rt_t all = { 0, 0 };
    long long pall = 0;
    double peakv = 0;
    rank_t r[HOSTS];
    int nr = 0;
    double htot = 0;
    NUM(o, "month", key); NUM(o, "prev", prev); cJSON_AddBoolToObject(o, "current", key == ym(t)); NUM(o, "days", nd); NUM(o, "gone", gone);
    a = cJSON_AddArrayToObject(o, "cards");
    for (int i = 0; i < NC; i++) {
        rt_t x = sum_from(S.c[i].dy, DAYS, lo, hi), p = sum_from(S.c[i].dy, DAYS, prev * 100 + 1, prev * 100 + 31);
        int outs = 0, sn = 0;
        long om = 0;
        double sd = 0, su = 0, sp = 0;
        for (int k = 0; k < S.nout; k++) if (S.out[k].line == i && ym(S.out[k].start) == key) { outs++; om += ((S.out[k].end ? S.out[k].end : t) - S.out[k].start) / 60; }
        for (int k = 0; k < S.nsp; k++) if (S.sp[k].line == i && ym(S.sp[k].at) == key && S.sp[k].down > 0) { sn++; sd += S.sp[k].down; su += S.sp[k].up; sp += S.sp[k].ping; }
        q = cJSON_CreateObject();
        STR(q, "id", ID[i]); NUM(q, "down", x.rx); NUM(q, "up", x.tx); NUM(q, "prev", p.rx + p.tx);
        NUM(q, "outs", outs); NUM(q, "out_min", om); NUM(q, "tests", sn);
        if (sn) { NUM(q, "sp_down", round(sd / sn * 10) / 10); NUM(q, "sp_up", round(su / sn * 10) / 10); NUM(q, "sp_ping", lround(sp / sn)); }
        cJSON_AddItemToArray(a, q);
        all.rx += x.rx; all.tx += x.tx; pall += p.rx + p.tx;
    }
    NUM(o, "down", all.rx); NUM(o, "up", all.tx); NUM(o, "prev_total", pall);
    NUM(o, "avg", gone ? (double)(all.rx + all.tx) / gone : 0);
    a = cJSON_AddArrayToObject(o, "daily");     /* [day, rx, tx] */
    for (int d = 1; d <= nd; d++) {
        rt_t x = { 0, 0 };
        cJSON *e = cJSON_CreateArray();
        for (int i = 0; i < NC; i++) { rt_t y = sum_from(S.c[i].dy, DAYS, key * 100 + d, key * 100 + d); x.rx += y.rx; x.tx += y.tx; }
        if ((double)(x.rx + x.tx) > peakv) { peakv = (double)(x.rx + x.tx); peak = d; }
        cJSON_AddItemToArray(e, cJSON_CreateNumber(d)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)x.rx)); cJSON_AddItemToArray(e, cJSON_CreateNumber((double)x.tx));
        cJSON_AddItemToArray(a, e);
    }
    NUM(o, "peak_day", peak); NUM(o, "peak", peakv);
    for (int i = 0; i < S.nh; i++) { rt_t x = sum_from(S.h[i].mo, 14, key, key); if (x.rx + x.tx > 0) { r[nr].v = (double)(x.rx + x.tx); r[nr].i = i; htot += r[nr].v; nr++; } }
    qsort(r, (size_t)nr, sizeof r[0], cmp_rank);
    a = cJSON_AddArrayToObject(o, "devices");
    for (int k = 0; k < nr && k < 10; k++) {
        host_t *h = &S.h[r[k].i];
        rt_t x = sum_from(h->mo, 14, key, key);
        q = cJSON_CreateObject();
        STR(q, "mac", h->mac); STR(q, "name", h->name[0] ? h->name : h->mac); NUM(q, "down", x.rx); NUM(q, "up", x.tx); NUM(q, "share", htot > 0 ? 100 * r[k].v / htot : 0);
        cJSON_AddItemToArray(a, q);
    }
    cJSON_AddItemToObject(o, "sites", key == S.gmon ? sites_out(S.gmonth, GSITES, 10) : key == S.gprevmon ? sites_out(S.gprev, GSITES, 10) : cJSON_CreateArray());
    a = cJSON_AddArrayToObject(o, "months");    /* the months there is something for, newest first */
    for (int k = 0; k < 12; k++) {
        int m = month_add(ym(t), -k), any = 0;
        for (int i = 0; i < NC && !any; i++) { rt_t x = sum_from(S.c[i].dy, DAYS, m * 100 + 1, m * 100 + 31); any = x.rx + x.tx > 0; }
        if (any || !k) cJSON_AddItemToArray(a, cJSON_CreateNumber(m));
    }
    return o;
}

/* ------------------------------------------------ for the other parts of this program */

int stats_hosts(stats_host_t *out, int max)
{
    long t = now_s();
    int n = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < S.nh && n < max; i++) {
        host_t *h = &S.h[i];
        memset(&out[n], 0, sizeof out[n]);
        snprintf(out[n].mac, sizeof out[n].mac, "%s", h->mac); snprintf(out[n].name, sizeof out[n].name, "%s", h->name); snprintf(out[n].ip, sizeof out[n].ip, "%s", h->ip);
        out[n].online = t - h->last < 120; out[n].last = h->last;
        out[n].umin = h->uday == ymd(t) ? h->umin : 0;
        n++;
    }
    pthread_mutex_unlock(&mu);
    for (int i = 1; i < n; i++) for (int k = i; k > 0 && (out[k].online > out[k - 1].online || (out[k].online == out[k - 1].online && out[k].last > out[k - 1].last)); k--) { stats_host_t x = out[k]; out[k] = out[k - 1]; out[k - 1] = x; }
    return n;
}
int stats_minutes(const char *mac)
{
    long t = now_s();
    int m = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < S.nh; i++) if (!strcasecmp(S.h[i].mac, mac)) m = S.h[i].uday == ymd(t) ? S.h[i].umin : 0;
    pthread_mutex_unlock(&mu);
    return m;
}
long stats_now(void) { return now_s(); }

/* what a widget on the phone's home screen shows */
int stats_reach(int i)
{
    int r;
    pthread_mutex_lock(&mu);
    r = !S.mat || S.m[i][MINS - 1].rtt == -2 || S.m[i][MINS - 1].loss < 0 ? -1 : S.m[i][MINS - 1].loss < 100;
    pthread_mutex_unlock(&mu);
    return r;
}

cJSON *stats_widget(void)
{
    long t = now_s();
    cJSON *o = cJSON_CreateObject(), *a;
    rt_t d = { 0, 0 }, m = { 0, 0 };
    int on = 0;
    pthread_mutex_lock(&mu);
    a = cJSON_AddArrayToObject(o, "cards");
    for (int i = 0; i < NC; i++) {
        cJSON *q = cJSON_CreateObject();
        rt_t x = card_per(i, "today", t), y = card_per(i, "month", t);
        int r = S.sig_rsrp[i];
        STR(q, "id", ID[i]); cJSON_AddBoolToObject(q, "up", S.sig_up[i]); cJSON_AddBoolToObject(q, "nr", S.sig_nr[i]);
        NUM(q, "bars", !S.sig_ok[i] ? 0 : r >= -85 ? 4 : r >= -95 ? 3 : r >= -105 ? 2 : r >= -115 ? 1 : 0);
        NUM(q, "rsrp", S.sig_ok[i] ? r : 0); NUM(q, "sinr", S.sig_ok[i] ? round(S.sig_sinr[i]) : 0);
        NUM(q, "rx_rate", t - S.c[i].rate_at < 60 ? S.c[i].rate_rx : 0); NUM(q, "tx_rate", t - S.c[i].rate_at < 60 ? S.c[i].rate_tx : 0);
        NUM(q, "today", x.rx + x.tx); NUM(q, "rtt", S.m[i][MINS - 1].rtt);
        cJSON_AddItemToArray(a, q);
        d.rx += x.rx; d.tx += x.tx; m.rx += y.rx; m.tx += y.tx;
    }
    for (int i = 0; i < S.nh; i++) on += t - S.h[i].last < 120;
    NUM(o, "today", d.rx + d.tx); NUM(o, "month", m.rx + m.tx); NUM(o, "online", on);
    STR(o, "fo", S.fo_line >= 0 ? ID[S.fo_line] : "");
    NUM(o, "at", t);
    pthread_mutex_unlock(&mu);
    cJSON_AddBoolToObject(o, "ok", 1);
    return o;
}

cJSON *stats_state(const char *query)
{
    char part[16], k[64];
    long t = now_s();
    cJSON *o;
    qv(query ? query : "", "part", part, sizeof part);
    if (!strcmp(part, "nbr")) return nbr();
    pthread_mutex_lock(&mu);
    if (!part[0] || !strcmp(part, "summary")) o = summary(t);
    else if (!strcmp(part, "rank")) { char p[8], d[8]; qv(query, "per", p, sizeof p); qv(query, "dir", d, sizeof d); o = rank(t, p[0] ? p : "today", d); }
    else if (!strcmp(part, "card")) { qv(query, "id", k, sizeof k); int i = !strcmp(k, "4G1") ? 1 : !strcmp(k, "4G2") ? 2 : 0; o = series_card(i, t); }
    else if (!strcmp(part, "device")) { qv(query, "mac", k, sizeof k); lower(k); o = device(k, t); if (!o) { o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "missing", 1); } }
    else if (!strcmp(part, "sites")) {
        o = cJSON_CreateObject();
        cJSON_AddItemToObject(o, "today", sites_out(S.gtoday, S.gday == ymd(t) ? GSITES : 0, 30));
        cJSON_AddItemToObject(o, "month", sites_out(S.gmonth, S.gmon == ym(t) ? GSITES : 0, 30));
        cJSON_AddItemToObject(o, "total", sites_out(S.gtotal, GSITES, 30));
        NUM(o, "counting", S.counting);
    }
    else if (!strcmp(part, "quality")) {
        cJSON *a;
        o = cJSON_CreateObject();
        a = cJSON_AddArrayToObject(o, "cards");
        for (int i = 0; i < NC; i++) cJSON_AddItemToArray(a, quality(i));
        cJSON_AddItemToObject(o, "outages", outs_out(60));
    }
    else if (!strcmp(part, "cells")) { o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "cells", cells_out()); }
    else if (!strcmp(part, "month")) { char m[12]; int key; qv(query, "m", m, sizeof m); key = atoi(m); if (key < 200001 || key > 210012 || key % 100 < 1 || key % 100 > 12) key = ym(t); o = month(key, t); if (S.rep_new == key) { S.rep_new = 0; S.dirty = 1; } }
    else if (!strcmp(part, "speeds")) { o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "list", speeds_out()); cJSON *q = cJSON_AddObjectToObject(o, "sched"); cJSON_AddBoolToObject(q, "on", S.sched_on); NUM(q, "hour", S.sched_hour); cJSON_AddBoolToObject(q, "lite", S.sched_lite); }
    else o = NULL;
    pthread_mutex_unlock(&mu);
    if (!o) { o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "ok", 0); return o; }
    cJSON_AddBoolToObject(o, "ok", 1);
    NUM(o, "now", t);
    return o;
}

/* ------------------------------------------------ CSV for the app's export */

static void csv_add(char **b, size_t *n, size_t *cap, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void csv_add(char **b, size_t *n, size_t *cap, const char *fmt, ...)
{
    va_list a;
    int l;
    va_start(a, fmt); l = vsnprintf(NULL, 0, fmt, a); va_end(a);
    if (l < 0) return;
    if (*n + (size_t)l + 1 > *cap) { size_t c = (*cap + (size_t)l + 1) * 2; char *x = realloc(*b, c); if (!x) return; *b = x; *cap = c; }
    va_start(a, fmt); vsnprintf(*b + *n, *cap - *n, fmt, a); va_end(a);
    *n += (size_t)l;
}
static void csv_text(char *o, size_t cap, const char *s) { size_t n = 0; for (; *s && n + 2 < cap; s++) if (*s != ',' && *s != '"' && *s != '\n' && *s != '\r') o[n++] = *s; o[n] = 0; }
static const char *when(char *o, long at)      /* local time for a spreadsheet */
{
    time_t x = (time_t)at;
    struct tm m;
    localtime_r(&x, &m);
    strftime(o, 20, "%Y-%m-%d %H:%M", &m);
    return o;
}
static char *csv(const char *what, long t)      /* mu held; to be freed */
{
    char w1[20], w2[20];
    char *b = NULL, x[64];
    size_t n = 0, cap = 0;
    csv_add(&b, &n, &cap, "%s", "");
    if (!strcmp(what, "cards")) {
        csv_add(&b, &n, &cap, "date,card,download_bytes,upload_bytes\n");
        for (int k = 399; k >= 0; k--) { int d = ymd(t - k * 86400L); for (int i = 0; i < NC; i++) { rt_t r = sum_from(S.c[i].dy, DAYS, d, d); if (r.rx || r.tx) csv_add(&b, &n, &cap, "%d-%02d-%02d,%s,%lld,%lld\n", d / 10000, d / 100 % 100, d % 100, NAME[i], r.rx, r.tx); } }
    } else if (!strcmp(what, "devices")) {
        csv_add(&b, &n, &cap, "date,device,mac,download_bytes,upload_bytes\n");
        for (int k = HDAYS - 1; k >= 0; k--) { int d = ymd(t - k * 86400L); for (int i = 0; i < S.nh; i++) { rt_t r = sum_from(S.h[i].dy, HDAYS, d, d); if (!r.rx && !r.tx) continue; csv_text(x, sizeof x, S.h[i].name); csv_add(&b, &n, &cap, "%d-%02d-%02d,%s,%s,%lld,%lld\n", d / 10000, d / 100 % 100, d % 100, x, S.h[i].mac, r.rx, r.tx); } }
    } else if (!strcmp(what, "quality")) {
        csv_add(&b, &n, &cap, "time,card,delay_ms,loss_percent,rsrp_dbm,sinr_db\n");
        for (int k = 0; k < MINS; k++) for (int i = 0; i < NC; i++) { minute_t *m = &S.m[i][k]; if (m->rtt == -2 || m->loss < 0) continue; csv_add(&b, &n, &cap, "%s,%s,%d,%d,%d,%.1f\n", when(w1, (S.mat - (MINS - 1 - k)) * 60), NAME[i], m->rtt, m->loss, m->rsrp, m->sinr / 10.0); }
    } else if (!strcmp(what, "signal")) {
        csv_add(&b, &n, &cap, "time,card,rsrp_dbm,sinr_db\n");
        for (int k = 0; k < SIG5; k++) for (int i = 0; i < NC; i++) if (S.s5[i][k].rsrp) csv_add(&b, &n, &cap, "%s,%s,%d,%.1f\n", when(w1, (S.s5at - (SIG5 - 1 - k)) * 300), NAME[i], S.s5[i][k].rsrp, S.s5[i][k].sinr / 10.0);
    } else if (!strcmp(what, "outages")) {
        csv_add(&b, &n, &cap, "card,start,end,minutes,rsrp_dbm,reason\n");
        for (int k = 0; k < S.nout; k++) csv_add(&b, &n, &cap, "%s,%s,%s,%ld,%d,%s\n", NAME[S.out[k].line], when(w1, S.out[k].start), S.out[k].end ? when(w2, S.out[k].end) : "", S.out[k].end ? (S.out[k].end - S.out[k].start) / 60 : -1, S.out[k].rsrp, S.out[k].why);
    } else if (!strcmp(what, "speeds")) {
        csv_add(&b, &n, &cap, "time,card,download_mbps,upload_mbps,ping_ms,used_bytes,scheduled\n");
        for (int k = 0; k < S.nsp; k++) csv_add(&b, &n, &cap, "%s,%s,%.1f,%.1f,%.0f,%lld,%d\n", when(w1, S.sp[k].at), lid(S.sp[k].line), S.sp[k].down, S.sp[k].up, S.sp[k].ping, S.sp[k].used, S.sp[k].sched);
    } else if (!strcmp(what, "sites")) {
        csv_add(&b, &n, &cap, "site,download_bytes,upload_bytes\n");
        for (int k = 0; k < GSITES; k++) if (S.gtotal[k].name[0]) { csv_text(x, sizeof x, S.gtotal[k].name); csv_add(&b, &n, &cap, "%s,%lld,%lld\n", x, S.gtotal[k].b.rx, S.gtotal[k].b.tx); }
    } else if (!strcmp(what, "cells")) {
        csv_add(&b, &n, &cap, "card,band,pci,cell_id,arfcn,operator,minutes,rsrp_dbm,sinr_db,delay_ms,bytes\n");
        for (int k = 0; k < S.ncell; k++) { cell_t *c = &S.cell[k]; csv_text(x, sizeof x, c->op); csv_add(&b, &n, &cap, "%s,%s%d,%d,%lld,%lld,%s,%d,%.0f,%.1f,%.0f,%lld\n", NAME[c->line], c->nr ? "n" : "B", c->band, c->pci, c->cid, c->arfcn, x, c->n, c->rsrp, c->sinr, c->rttn ? c->rtt : -1, c->bytes); }
    } else { free(b); return NULL; }
    return b;
}

/* ------------------------------------------------ changes */

static int lock_cell(int key, const char **why)
{
    char p[160], b[2000];
    cell_t c;
    pthread_mutex_lock(&mu);
    if (key < 0 || key >= S.ncell) { pthread_mutex_unlock(&mu); *why = "基站不存在"; return 404; }
    c = S.cell[key];
    pthread_mutex_unlock(&mu);
    if (c.line || c.arfcn <= 0) { *why = "仅支持锁定卡 1 的基站，且需包含频点"; return 400; }
    if (c.nr) snprintf(p, sizeof p, "{\"action\":\"cell.lock_nr\",\"params\":{\"pci\":\"%d\",\"arfcn\":\"%lld\",\"band\":\"%d\"}}", c.pci, c.arfcn, c.band);
    else snprintf(p, sizeof p, "{\"action\":\"cell.lock_lte\",\"params\":{\"pci\":\"%d\",\"earfcn\":\"%lld\"}}", c.pci, c.arfcn);
    if (local_http(9460, "POST", "/control", NULL, p, b, sizeof b, 40000) != 200 || !strstr(b, "\"ok\":true")) { *why = "未锁定：设备拒绝该设置"; return 502; }
    life_note("已锁定卡 1 基站：%s%d PCI %d", c.nr ? "n" : "B", c.band, c.pci);
    return 0;
}

int stats_post(const char *path, cJSON *body, const char **why)
{
    cJSON *on = cJSON_GetObjectItemCaseSensitive(body, "on");
    long t = now_s();
    if (!strcmp(path, "/stats/failover") && cJSON_GetObjectItem(body, "card")) {        /* may this card stand in for card 1; without "use" as its job says */
        cJSON *c = cJSON_GetObjectItem(body, "card"), *u = cJSON_GetObjectItem(body, "use");
        int i = 1;
        while (i < NC && (!cJSON_IsString(c) || strcmp(c->valuestring, ID[i]))) i++;
        if (i == NC) { *why = "仅卡 2 和卡 3 可作备用"; return 400; }
        if (u && !cJSON_IsBool(u) && !cJSON_IsNull(u)) { *why = "参数无效"; return 400; }
        pthread_mutex_lock(&mu); S.sub[i] = cJSON_IsBool(u) ? cJSON_IsTrue(u) : -1; S.dirty = 1; write_out(); pthread_mutex_unlock(&mu);
        failover(t);                    /* the one in use may just have been taken off the list */
        return 0;
    }
    if (!strcmp(path, "/stats/failover") && cJSON_IsBool(on)) {
        int was;
        pthread_mutex_lock(&fomu);
        pthread_mutex_lock(&mu); S.fo_on = cJSON_IsTrue(on); was = S.fo_line; if (!S.fo_on) S.fo_line = -1; S.dirty = 1; write_out(); pthread_mutex_unlock(&mu);
        if (!cJSON_IsTrue(on) && was >= 0) { fo_apply(-1); life_note("断线切换已关闭，已切回卡 1"); }
        pthread_mutex_unlock(&fomu);
        return 0;
    }
    if (!strcmp(path, "/stats/sched")) {
        cJSON *h = cJSON_GetObjectItemCaseSensitive(body, "hour"), *l = cJSON_GetObjectItemCaseSensitive(body, "lite");
        if (cJSON_IsNumber(h) && (h->valueint < 0 || h->valueint > 23)) { *why = "时间无效"; return 400; }
        pthread_mutex_lock(&mu);
        if (cJSON_IsBool(on)) S.sched_on = cJSON_IsTrue(on);
        if (cJSON_IsNumber(h)) S.sched_hour = h->valueint;
        if (cJSON_IsBool(l)) S.sched_lite = cJSON_IsTrue(l);
        S.dirty = 1; write_out();
        pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strcmp(path, "/stats/cap")) {         /* mac, per "day" | "month" | "", bytes */
        cJSON *m = cJSON_GetObjectItemCaseSensitive(body, "mac"), *p = cJSON_GetObjectItemCaseSensitive(body, "per"), *b = cJSON_GetObjectItemCaseSensitive(body, "bytes");
        char mac[24];
        host_t *h;
        int kind, lift = 0;
        if (!cJSON_IsString(m) || !cJSON_IsString(p)) { *why = "缺少内容"; return 400; }
        snprintf(mac, sizeof mac, "%s", m->valuestring); lower(mac);
        kind = !strcmp(p->valuestring, "day") ? 1 : !strcmp(p->valuestring, "month") ? 2 : 0;
        if (kind && (!cJSON_IsNumber(b) || b->valuedouble < 1048576 || b->valuedouble > 109951162777600.0)) { *why = "上限无效，至少 1 MB"; return 400; }
        pthread_mutex_lock(&mu);
        if (!(h = host_by_mac(mac))) { pthread_mutex_unlock(&mu); *why = "设备不存在"; return 404; }
        h->cap_kind = kind; h->cap = kind ? (long long)b->valuedouble : 0;
        if (h->capped && (!kind || host_used(h, kind, t) < h->cap)) { h->capped = 0; lift = 1; }
        S.dirty = 1; write_out();
        pthread_mutex_unlock(&mu);
        if (lift) lan_cap(mac, 0);
        caps(t);
        return 0;
    }
    if (!strcmp(path, "/stats/ack")) { pthread_mutex_lock(&mu); S.nnews = 0; pthread_mutex_unlock(&mu); return 0; }
    if (!strcmp(path, "/stats/reset")) {      /* what: "cards" | "devices" | "sites" | "outages" | "cells" | "speeds" */
        cJSON *w = cJSON_GetObjectItemCaseSensitive(body, "what");
        const char *x = cJSON_IsString(w) ? w->valuestring : "";
        pthread_mutex_lock(&mu);
        if (!strcmp(x, "cards")) { for (int i = 0; i < NC; i++) { if (S.c[i].total.rx || S.c[i].total.tx) life_note("%s 累计流量已清零，此前 %.2f GB", NAME[i], (double)(S.c[i].total.rx + S.c[i].total.tx) / 1073741824); S.c[i].total.rx = S.c[i].total.tx = 0; S.c[i].since = t; } }
        else if (!strcmp(x, "devices")) { for (int i = 0; i < S.nh; i++) { S.h[i].total.rx = S.h[i].total.tx = 0; } life_note("设备累计流量已清零"); }
        else if (!strcmp(x, "sites")) { memset(S.gtoday, 0, sizeof S.gtoday); memset(S.gmonth, 0, sizeof S.gmonth); memset(S.gtotal, 0, sizeof S.gtotal); for (int i = 0; i < S.nh; i++) { memset(S.h[i].today, 0, sizeof S.h[i].today); memset(S.h[i].month, 0, sizeof S.h[i].month); } }
        else if (!strcmp(x, "outages")) { S.nout = 0; for (int i = 0; i < NC; i++) S.open[i] = -1; }
        else if (!strcmp(x, "cells")) { S.ncell = 0; for (int i = 0; i < NC; i++) S.curcell[i] = -1; }
        else if (!strcmp(x, "speeds")) S.nsp = 0;
        else { pthread_mutex_unlock(&mu); *why = "未指定清除内容"; return 400; }
        S.dirty = 1; write_out();
        pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strcmp(path, "/stats/lock")) {
        cJSON *k = cJSON_GetObjectItemCaseSensitive(body, "key");
        if (!cJSON_IsNumber(k)) { *why = "缺少内容"; return 400; }
        return lock_cell(k->valueint, why);
    }
    if (!strcmp(path, "/stats/nbr") && cJSON_IsBool(on)) {    /* datad looks at the masts around while this is on */
        char b[2000];
        if (local_http(9460, "POST", "/control", NULL, cJSON_IsTrue(on) ? "{\"action\":\"neighbor.set\",\"params\":{\"enabled\":true}}" : "{\"action\":\"neighbor.set\",\"params\":{\"enabled\":false}}", b, sizeof b, 20000) != 200) { *why = "设备拒绝该设置"; return 502; }
        pthread_mutex_lock(&mu); S.nbr.on = cJSON_IsTrue(on); S.nbr.at = t; pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strcmp(path, "/stats/view")) {        /* what the screen shows: kind dev|card, per today|week|month|total, line, mac */
        cJSON *k = cJSON_GetObjectItemCaseSensitive(body, "kind"), *p = cJSON_GetObjectItemCaseSensitive(body, "per"), *l = cJSON_GetObjectItemCaseSensitive(body, "line"), *m = cJSON_GetObjectItemCaseSensitive(body, "mac");
        pthread_mutex_lock(&mu);
        if (cJSON_IsString(k) && (!strcmp(k->valuestring, "dev") || !strcmp(k->valuestring, "card") || !strcmp(k->valuestring, "site"))) snprintf(S.view_kind, sizeof S.view_kind, "%s", k->valuestring);
        if (cJSON_IsString(p) && (!strcmp(p->valuestring, "today") || !strcmp(p->valuestring, "week") || !strcmp(p->valuestring, "month") || !strcmp(p->valuestring, "total"))) snprintf(S.view_per, sizeof S.view_per, "%s", p->valuestring);
        if (cJSON_IsString(l) && (!strcmp(l->valuestring, "0") || !strcmp(l->valuestring, "1") || !strcmp(l->valuestring, "2"))) snprintf(S.view_line, sizeof S.view_line, "%s", l->valuestring);
        if (cJSON_IsString(m) && mac_ok(m->valuestring)) { snprintf(S.view_mac, sizeof S.view_mac, "%s", m->valuestring); lower(S.view_mac); }
        { cJSON *mo = cJSON_GetObjectItemCaseSensitive(body, "month"); if (cJSON_IsString(mo) && (!strcmp(mo->valuestring, "this") || !strcmp(mo->valuestring, "last"))) snprintf(S.view_month, sizeof S.view_month, "%s", mo->valuestring); }
        pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strcmp(path, "/stats/export")) {      /* answered as {"csv": "..."} by the caller through stats_state? no: see main.c */
        *why = "请使用 GET /stats/export";
        return 405;
    }
    *why = "不支持此功能";
    return 404;
}

cJSON *stats_export(const char *query)
{
    char what[16];
    char *b;
    cJSON *o = cJSON_CreateObject();
    qv(query ? query : "", "what", what, sizeof what);
    pthread_mutex_lock(&mu);
    b = csv(what, now_s());
    pthread_mutex_unlock(&mu);
    cJSON_AddBoolToObject(o, "ok", b != NULL);
    cJSON_AddStringToObject(o, "what", what);
    cJSON_AddStringToObject(o, "csv", b ? b : "");
    free(b);
    return o;
}

/* ------------------------------------------------ the screen: its pages ready to show */

static void hb(char *o, size_t cap, double v)    /* bytes, short */
{
    if (v < 1024) snprintf(o, cap, "%.0f B", v);
    else if (v < 1048576) snprintf(o, cap, "%.0f KB", v / 1024);
    else if (v < 1073741824) snprintf(o, cap, "%.1f MB", v / 1048576);
    else if (v < 1099511627776.0) snprintf(o, cap, "%.2f GB", v / 1073741824);
    else snprintf(o, cap, "%.2f TB", v / 1099511627776.0);
}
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
static const char *E(char *o, size_t cap, const char *s)        /* for HTML */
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
static int act(page_t *p, const char *path, const char *confirm, const char *fmt, ...)       /* an action the screen's link act:x:sa:N posts */
{
    char body[400];
    va_list a;
    cJSON *q = cJSON_CreateObject();
    va_start(a, fmt); vsnprintf(body, sizeof body, fmt, a); va_end(a);
    STR(q, "path", path); STR(q, "body", body); STR(q, "confirm", confirm ? confirm : "");
    cJSON_AddItemToArray(p->acts, q);
    return cJSON_GetArraySize(p->acts) - 1;
}
static void seg(page_t *p, const char *const *keys, const char *const *labels, int n, const char *cur, const char *field)
{
    P(p, "<div class='pad'><div class='seg seg%d'>", n);
    for (int i = 0; i < n; i++) P(p, "<a href='act:x:sa:%d' class='segc%s'>%s</a>", act(p, "/stats/view", NULL, "{\"%s\":\"%s\"}", field, keys[i]), !strcmp(cur, keys[i]) ? " seg-on" : "", labels[i]);
    P(p, "</div></div>");
}
static void bars(page_t *p, const double *v, int n, int card, const char *left, const char *right)       /* a small bar chart, CSS only; card 0..2 gives it that card's colour, -1 the main one */
{
    double mx = 0;
    for (int i = 0; i < n; i++) if (v[i] > mx) mx = v[i];
    P(p, "<div class='bars b%d%s'><span class='bar' style='height:52px;width:0px;margin:0'></span>", n, card == 0 ? " k1" : card == 1 ? " k2" : card == 2 ? " k3" : "");         /* the first keeps the line at the bottom when all are 0. heights in px: the screen's renderer has no percent heights */
    for (int i = 0; i < n; i++) P(p, "<span class='bar%s' style='height:%dpx'></span>", v[i] < 0 ? " bar-no" : "", v[i] <= 0 || mx <= 0 ? 2 : (int)(3 + 49 * v[i] / mx));
    P(p, "</div><div class='barx'><span>%s</span><span>%s</span></div>", left, right);
}
static const char *line_word(int i)     /* with the carrier's mark, drawn by the screen */
{
    static const char *const W[NC] = { "[[op0]]卡 1", "[[op1]]卡 2", "[[op2]]卡 3" };
    return W[i];
}
static const char *line_mark(const char *id) { for (int i = 0; i < NC; i++) if (!strcmp(id, ID[i])) return line_word(i); return id; }

static void page_rank(page_t *p, long t)
{
    static const char *const K[] = { "dev", "card", "site" }, *const KL[] = { "设备", "卡", "网站和应用" };
    static const char *const PK[] = { "today", "week", "month", "total" }, *const PL[] = { "今天", "本周", "本月", "累计" };
    char a[24], b[24], e[96];
    seg(p, K, KL, 3, S.view_kind, "kind");
    seg(p, PK, PL, 4, S.view_per, "per");
    if (!strcmp(S.view_kind, "card")) {
        cJSON *r = rank(t, S.view_per, ""), *c;
        double total = 0;
        cJSON_ArrayForEach(c, cJSON_GetObjectItem(r, "cards")) total += val(c, "down") + val(c, "up");
        hb(a, sizeof a, total);
        P(p, "<div class='card'><div class='srow'><span class='sval'>%s</span>三张卡合计</div></div><div class='grp'>", a);
        cJSON_ArrayForEach(c, cJSON_GetObjectItem(r, "cards")) {
            char id[8];
            txt(c, "id", id, sizeof id);
            hb(a, sizeof a, val(c, "down")); hb(b, sizeof b, val(c, "up"));
            P(p, "<div class='li'><span class='lit'>%s<span class='st'>下行 %s · 上行 %s</span></span><span class='liv'>%.0f%%</span></div><div class='meter k%d'><span style='width:%d%%'></span></div>", line_mark(id), a, b, val(c, "share"), !strcmp(id, ID[1]) ? 2 : !strcmp(id, ID[2]) ? 3 : 1, (int)val(c, "share"));
        }
        P(p, "</div>");
        cJSON_Delete(r);
        return;
    }
    if (!strcmp(S.view_kind, "site")) {
        const site_t *l = !strcmp(S.view_per, "today") ? S.gtoday : !strcmp(S.view_per, "month") || !strcmp(S.view_per, "week") ? S.gmonth : S.gtotal;
        int ok = !strcmp(S.view_per, "today") ? S.gday == ymd(t) : !strcmp(S.view_per, "total") ? 1 : S.gmon == ym(t);
        cJSON *s = sites_out(l, ok ? GSITES : 0, 15), *c;
        if (!strcmp(S.view_per, "week")) P(p, "<div class='note'>网站按当月统计。</div>");
        if (!cJSON_GetArraySize(s)) P(p, "<div class='note'>%s</div>", S.counting == 0 ? "无法读取连接表，无法统计网站。" : "暂无数据，请稍后查看。");
        else P(p, "<div class='grp'>");
        cJSON_ArrayForEach(c, s) {
            char n[48];
            txt(c, "name", n, sizeof n);
            hb(a, sizeof a, val(c, "down") + val(c, "up"));
            P(p, "<div class='li'><span class='lit'>%s</span><span class='liv'>%s</span></div><div class='meter'><span style='width:%d%%'></span></div>", E(e, sizeof e, n), a, (int)val(c, "share"));
        }
        if (cJSON_GetArraySize(s)) P(p, "</div><div class='note'>仅统计网址和流量，不记录内容。硬件转发的流量无法计入。</div>");
        cJSON_Delete(s);
        return;
    }
    {
        cJSON *r = rank(t, S.view_per, ""), *c;
        int n = 0;
        cJSON_ArrayForEach(c, cJSON_GetObjectItem(r, "devices")) {
            char nm[48], mac[20];
            if (n == 20) break;
            if (!n) P(p, "<div class='grp'>");
            txt(c, "name", nm, sizeof nm); txt(c, "mac", mac, sizeof mac);
            hb(a, sizeof a, val(c, "down")); hb(b, sizeof b, val(c, "up"));
            P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%d. %s%s<span class='st'>下行 %s · 上行 %s</span></span><span class='liv'>%.0f%%</span></a><div class='meter'><span style='width:%d%%'></span></div>",
                act(p, "/stats/view", NULL, "{\"mac\":\"%s\",\"go\":\"stdev.html\"}", mac), n + 1, E(e, sizeof e, nm), cJSON_IsTrue(cJSON_GetObjectItem(c, "capped")) ? "（已限速）" : "", a, b, val(c, "share"), (int)val(c, "share"));
            n++;
        }
        if (n) P(p, "</div><div class='note'>硬件转发的流量无法计入，设备合计低于 SIM 卡用量。</div>");
        else P(p, "<div class='note'>%s</div>", S.counting == 0 ? "无法读取连接表，无法按设备统计。按卡统计不受影响。" : "暂无数据，请稍后查看。");
        cJSON_Delete(r);
    }
}

static void page_traffic(page_t *p, long t, int i)          /* one card; its plan is laid out above it by the screen */
{
    char a[24], b[24], c[24], d[24], w[24];
    double v[30];
    rt_t r;
    long long used = 0, plan = 0;
    double fc;
    r = card_per(i, "today", t); hb(a, sizeof a, (double)(r.rx + r.tx));
    r = card_per(i, "week", t); hb(w, sizeof w, (double)(r.rx + r.tx));
    r = card_per(i, "yday", t); hb(b, sizeof b, (double)(r.rx + r.tx));
    r = card_per(i, "total", t); hb(c, sizeof c, (double)(r.rx + r.tx));
    P(p, "<div class='grp'><div class='duo tri'><span class='dc'><span class='ck'>今天</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>昨天</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>本周</span><span class='cvs'>%s</span></span></div><div class='dend'></div></div>", a, b, w);
    if (S.c[i].since) { struct tm m = loc(S.c[i].since); P(p, "<div class='li'><span class='lit'>累计<span class='st'>从 %d 月 %d 日起</span></span><span class='liv'>%s</span></div>", m.tm_mon + 1, m.tm_mday, c); }
    for (int k = 0; k < 24; k++) { rt_t x = sum_from(S.c[i].hr, HOURS, hour_of(t) - 23 + k, hour_of(t) - 23 + k); v[k] = (double)(x.rx + x.tx); }
    P(p, "<div class='group'>最近 24 小时</div>");
    bars(p, v, 24, i, "24 小时前", "当前");
    for (int k = 0; k < 30; k++) { int dd = ymd(t - (29 - k) * 86400L); rt_t x = sum_from(S.c[i].dy, DAYS, dd, dd); v[k] = (double)(x.rx + x.tx); }
    P(p, "<div class='group'>最近 30 天</div>");
    bars(p, v, 30, i, "30 天前", "今天");
    P(p, "<div class='group'>最近 7 天</div><div class='grp'>");
    for (int k = 0; k < 7; k++) { struct tm m = loc(t - k * 86400L); hb(a, sizeof a, v[29 - k]); P(p, "<div class='li'><span class='liv'>%s</span>%d 月 %d 日%s</div>", a, m.tm_mon + 1, m.tm_mday, k ? "" : "（至今）"); }
    P(p, "</div>");
    fc = forecast(i, t, &used, &plan);
    if (fc >= 0 && plan > 0) {
        hb(d, sizeof d, fc); hb(a, sizeof a, (double)plan);
        P(p, "<div class='card'><div class='srow%s'><span class='sval'>%s</span>按最近 7 天估算，月底预计用量</div><div class='sec'>套餐 %s%s</div></div>", fc > plan ? " q-bad" : "", d, a, used >= plan ? "，已超出" : fc > plan ? "，将超出，请控制用量" : "，充足");
    }
}

static void page_device(page_t *p, long t)
{
    host_t *h = host_by_mac(S.view_mac);
    char a[24], b[24], c[24], e[96];
    double v[30];
    if (!h) { P(p, "<div class='note'>该设备暂无数据。</div>"); return; }
    hb(a, sizeof a, (double)(host_per(h, "today", t).rx + host_per(h, "today", t).tx));
    hb(b, sizeof b, (double)(host_per(h, "month", t).rx + host_per(h, "month", t).tx));
    hb(c, sizeof c, (double)(h->total.rx + h->total.tx));
    P(p, "<div class='card'><div class='srow'><span class='sval'>%s</span>%s</div><div class='sec'>%s · %s</div></div>", t - h->last < 120 ? "在线" : "离线", E(e, sizeof e, h->name[0] ? h->name : h->mac), h->mac, h->ip[0] ? h->ip : "无地址");
    P(p, "<div class='grp'><div class='duo tri'><span class='dc'><span class='ck'>今天</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>本月</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>累计</span><span class='cvs'>%s</span></span></div><div class='dend'></div></div>", a, b, c);
    for (int k = 0; k < 30; k++) { int dd = ymd(t - (29 - k) * 86400L); rt_t x = sum_from(h->dy, HDAYS, dd, dd); v[k] = (double)(x.rx + x.tx); }
    P(p, "<div class='group'>最近 30 天</div>");
    bars(p, v, 30, -1, "30 天前", "今天");
    {
        cJSON *s = sites_out(h->today, h->sday == ymd(t) ? HSITES : 0, 8), *x;
        if (cJSON_GetArraySize(s)) P(p, "<div class='group'>今天用量排行</div><div class='grp'>");
        cJSON_ArrayForEach(x, s) { char n[48]; txt(x, "name", n, sizeof n); hb(a, sizeof a, val(x, "down") + val(x, "up")); P(p, "<div class='li'><span class='lit'>%s</span><span class='liv'>%s</span></div>", E(e, sizeof e, n), a); }
        if (cJSON_GetArraySize(s)) P(p, "</div>");
        cJSON_Delete(s);
    }
    P(p, "<div class='group'>用量上限（达到后限速至 1 Mbps）</div><div class='grp'>");
    {
        static const long long GB = 1073741824LL;
        static const struct { const char *per; long long b; const char *label; } O[] = { { "", 0, "不限" }, { "day", 2 * 1073741824LL, "每天 2 GB" }, { "day", 5 * 1073741824LL, "每天 5 GB" }, { "month", 30 * 1073741824LL, "每月 30 GB" }, { "month", 100 * 1073741824LL, "每月 100 GB" } };
        for (size_t k = 0; k < sizeof O / sizeof O[0]; k++) {
            int cur = (!O[k].per[0] && !h->cap_kind) || (O[k].per[0] && h->cap_kind == (!strcmp(O[k].per, "day") ? 1 : 2) && h->cap == O[k].b);
            P(p, "<a href='act:x:sa:%d' class='li'><span class='lit'>%s</span><span class='liv'>%s</span></a>", act(p, "/stats/cap", NULL, "{\"mac\":\"%s\",\"per\":\"%s\",\"bytes\":%lld}", h->mac, O[k].per, O[k].b), O[k].label, cur ? "✓" : "");
        }
        (void)GB;
    }
    P(p, "</div>");
    if (h->capped) P(p, "<div class='note'>已达上限，正在限速。提高上限或选择“不限”后恢复。</div>");
}

static void page_failover(page_t *p, long t)          /* on the screen's 聚合与断线切换 page */
{
    char e[640];
    (void)t;
    P(p, "<div class='group'>断线切换</div><div class='rows'><a href='act:x:sa:%d' class='row'><span class='lab'>卡 1 异常时自动切换<span class='st'>%s</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a>",
        act(p, "/stats/failover", S.fo_on ? "再次轻点关闭断线切换" : NULL, "{\"on\":%s}", S.fo_on ? "false" : "true"),
        S.fo_line >= 0 ? (snprintf(e, sizeof e, "当前使用%s：%s", NAME[S.fo_line], S.fo_why), e) : "连续 3 分钟异常时切换，恢复后切回", S.fo_on ? "on" : "off");
    for (int i = 1; S.fo_on && i < NC; i++) {
        int v = sub_word(i, e, sizeof e);
        P(p, "<a href='act:x:sa:%d' class='row'><span class='lab'>%s 可作备用<span class='st'>%s</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a>",
            act(p, "/stats/failover", !v && only_ai(i) ? "AI 专用卡将承载其他流量，再次轻点确认" : NULL, "{\"card\":\"%s\",\"use\":%s}", ID[i], v ? "false" : "true"), line_word(i), e, v ? "on" : "off");
    }
    P(p, "</div><div class='group'>各卡断线后</div><div class='grp'>");
    {
        cJSON *k = rp_kinds();
        for (int i = 0; i < NC; i++) { char w[600]; when_down(i, k, w, sizeof w); P(p, "<div class='li f'><span class='lit'>%s<span class='st'>%s</span></span></div>", line_word(i), E(e, sizeof e, w)); }
        cJSON_Delete(k);
    }
    P(p, "</div>");
}

static void page_quality(page_t *p, long t)
{
    char a[40], e[640];
    (void)t;
    P(p, "<div class='grp'>");
    for (int i = 0; i < NC; i++) {
        int n = 0, ok = 0, rs = 0, rn = 0;
        for (int k = 0; k < MINS; k++) { minute_t *x = &S.m[i][k]; if (x->rtt == -2 || x->loss < 0) continue; n++; if (x->loss < 100) ok++; if (x->rtt > 0) { rs += x->rtt; rn++; } }
        if (!n) { P(p, "<div class='li'><span class='lit'>%s<span class='st'>已关闭或未检测</span></span><span class='liv'>--</span></div>", line_word(i)); continue; }
        snprintf(a, sizeof a, "%.1f%%", 100.0 * ok / n);
        P(p, "<div class='li'><span class='lit'>%s<span class='st'>24 小时可用率 · 平均延迟 %s</span></span><span class='liv'>%s</span></div>", line_word(i), rn ? (snprintf(e, sizeof e, "%d ms", rs / rn), e) : "--", a);
        {
            double v[48];
            for (int k = 0; k < 48; k++) { int s = 0, c = 0; for (int j = k * 30; j < k * 30 + 30; j++) { minute_t *x = &S.m[i][j]; if (x->rtt > 0) { s += x->rtt; c++; } } v[k] = c ? (double)s / c : -1; }
            bars(p, v, 48, i, "延迟 24 小时前", "当前");
        }
    }
    P(p, "</div>");
    P(p, "<div class='group'>断网记录</div>");
    if (!S.nout) P(p, "<div class='note'>近期无断网记录。</div>");
    else {
        cJSON *l = outs_out(15), *x;
        P(p, "<div class='grp'>");
        cJSON_ArrayForEach(x, l) {
            char id[8], why[48];
            long s = (long)val(x, "start"), en = (long)val(x, "end");
            struct tm m = loc(s);
            txt(x, "id", id, sizeof id); txt(x, "why", why, sizeof why);
            snprintf(a, sizeof a, cJSON_IsTrue(cJSON_GetObjectItem(x, "going")) ? "未恢复" : "%ld 分钟", ((en ? en : t) - s + 59) / 60);
            P(p, "<div class='li'><span class='lit'>%s %d/%d %02d:%02d<span class='st'>%s</span></span><span class='liv'>%s</span></div>", line_mark(id), m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min, E(e, sizeof e, why), a);
        }
        P(p, "</div>");
        cJSON_Delete(l);
    }
}

static void page_signal(page_t *p, long t)
{
    static const char *const LK[] = { "0", "1", "2" }, *const LL[] = { "卡 1", "卡 2", "卡 3" };
    int i = atoi(S.view_line);
    double v[48];
    char e[96];
    (void)t;
    seg(p, LK, LL, 3, S.view_line, "line");
    for (int k = 0; k < 48; k++) { int s = 0, c = 0; for (int j = k * 30; j < k * 30 + 30; j++) if (S.m[i][j].rsrp) { s += S.m[i][j].rsrp + 140; c++; } v[k] = c ? (double)s / c : -1; }
    P(p, "<div class='group'>24 小时信号强度</div>");
    bars(p, v, 48, i, "24 小时前", "当前");
    for (int k = 0; k < 42; k++) { int s = 0, c = 0; for (int j = k * 48; j < k * 48 + 48; j++) if (S.s5[i][j].rsrp) { s += S.s5[i][j].rsrp + 140; c++; } v[k] = c ? (double)s / c : -1; }
    P(p, "<div class='group'>信号强度 7 天</div>");
    bars(p, v, 42, i, "7 天前", "当前");
    {
        cJSON *l = cells_out(), *x;
        int n = 0;
        P(p, "<div class='group'>已连接基站，按质量排序</div>");
        cJSON_ArrayForEach(x, l) {
            char id[8], op[32];
            txt(x, "id", id, sizeof id);
            if (strcmp(id, ID[i])) continue;
            if (n == 10) break;
            if (!n) P(p, "<div class='grp'>");
            txt(x, "op", op, sizeof op);
            P(p, "<div class='li'><span class='lit'>%s%d · PCI %d%s<span class='st'>−%.0f dBm · SINR %.1f · %s%s · %d 分钟</span></span>",
                cJSON_IsTrue(cJSON_GetObjectItem(x, "nr")) ? "n" : "B", (int)val(x, "band"), (int)val(x, "pci"), cJSON_IsTrue(cJSON_GetObjectItem(x, "now")) ? "（当前）" : "",
                fabs(val(x, "rsrp")), val(x, "sinr"), val(x, "rtt") >= 0 ? (snprintf(e, sizeof e, "%.0f ms", val(x, "rtt")), e) : "未测延迟", "", (int)val(x, "minutes"));
            if (cJSON_IsTrue(cJSON_GetObjectItem(x, "lockable")) && !cJSON_IsTrue(cJSON_GetObjectItem(x, "now"))) P(p, "<a href='act:x:sa:%d' class='liv act2'>锁定</a>", act(p, "/stats/lock", "将短暂断网，再次轻点锁定", "{\"key\":%d}", (int)val(x, "key")));
            P(p, "</div>");
            n++;
        }
        if (n) P(p, "</div>");
        if (cJSON_GetArraySize(l)) P(p, "<a href='act:x:sa:%d' class='btn'>清除基站记录</a>", act(p, "/stats/reset", "再次轻点清除", "{\"what\":\"cells\"}"));
        if (n) P(p, "<div class='note'>锁定后只连接该基站，更换地点可能无信号。在“网络模式与频段 → 小区锁定”中解除。</div>");
        else P(p, "<div class='note'>暂无记录。</div>");
        cJSON_Delete(l);
    }
}

static void page_nbr(page_t *p)
{
    cJSON *o = nbr(), *x;
    int n = 0;
    P(p, "<div class='rows'><a href='act:x:sa:%d' class='row'><span class='lab'>扫描周边小区<span class='st'>持续扫描周边基站，使用后请关闭</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a></div>",
        act(p, "/stats/nbr", NULL, "{\"on\":%s}", cJSON_IsTrue(cJSON_GetObjectItem(o, "on")) ? "false" : "true"), cJSON_IsTrue(cJSON_GetObjectItem(o, "on")) ? "on" : "off");
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(o, "cells")) {
        char rat[8];
        if (!n) P(p, "<div class='grp'>");
        txt(x, "rat", rat, sizeof rat);
        P(p, "<div class='li'><span class='lit'>%s PCI %d<span class='st'>频点 %.0f%s</span></span><span class='liv'>%.0f dBm</span></div>", !strcmp(rat, "NR") ? "5G" : !strcmp(rat, "LTE") ? "4G" : rat, (int)val(x, "pci"), val(x, "arfcn"), val(x, "band") > 0 ? "" : "", val(x, "rsrp"));
        n++;
    }
    if (n) P(p, "</div>");
    else P(p, "<div class='note'>%s</div>", cJSON_IsTrue(cJSON_GetObjectItem(o, "on")) ? "正在扫描，约 30 秒。" : "打开上方开关后开始扫描。");
    cJSON_Delete(o);
}

static void page_speeds(page_t *p, long t)
{
    char e[64];
    static const int H[] = { 2, 4, 6, 12 };
    (void)t;
    P(p, "<div class='rows'><a href='act:x:sa:%d' class='row'><span class='lab'>每天定时测速<span class='st'>%s</span></span><span class='ctrl'><span class='sw %s'><span class='kn'></span></span></span></a></div>",
        act(p, "/stats/sched", NULL, "{\"on\":%s}", S.sched_on ? "false" : "true"), S.sched_on ? (snprintf(e, sizeof e, "每天 %d:00 测试已启用的 SIM 卡，省流量模式", S.sched_hour), e) : "已关闭", S.sched_on ? "on" : "off");
    if (S.sched_on) {
        P(p, "<div class='pad'><div class='seg seg4'>");
        for (int k = 0; k < 4; k++) P(p, "<a href='act:x:sa:%d' class='segc%s'>%d:00</a>", act(p, "/stats/sched", NULL, "{\"hour\":%d}", H[k]), S.sched_hour == H[k] ? " seg-on" : "", H[k]);
        P(p, "</div></div>");
    }
    P(p, "<div class='group'>测速记录</div>");
    if (!S.nsp) { P(p, "<div class='note'>暂无记录。</div>"); return; }
    P(p, "<div class='grp'>");
    for (int k = S.nsp - 1, n = 0; k >= 0 && n < 15; k--, n++) {
        struct tm m = loc(S.sp[k].at);
        P(p, "<div class='li'><span class='lit'>%s %d/%d %02d:%02d%s<span class='st'>上行 %.0f Mbps · 延迟 %.0f ms</span></span><span class='liv'>%.0f Mbps</span></div>", lid(S.sp[k].line), m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min, S.sp[k].sched ? " 定时" : "", S.sp[k].up, S.sp[k].ping, S.sp[k].down);
    }
    P(p, "</div>");
}

static void page_hub(page_t *p, long t)     /* the top of 网络数据 */
{
    char a[24], b[24], c[24];
    rt_t r = { 0, 0 }, m = { 0, 0 }, tot = { 0, 0 };
    for (int i = 0; i < NC; i++) { rt_t x = card_per(i, "today", t); r.rx += x.rx; r.tx += x.tx; x = card_per(i, "month", t); m.rx += x.rx; m.tx += x.tx; tot.rx += S.c[i].total.rx; tot.tx += S.c[i].total.tx; }
    hb(a, sizeof a, (double)(r.rx + r.tx)); hb(b, sizeof b, (double)(m.rx + m.tx)); hb(c, sizeof c, (double)(tot.rx + tot.tx));
    P(p, "<div class='grp'><div class='duo tri'><span class='dc'><span class='ck'>今天</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>本月</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>累计</span><span class='cvs'>%s</span></span></div><div class='dend'></div></div>", a, b, c);
    if (S.nnews) {
        char e[96];
        P(p, "<div class='card'><div class='srow q-bad'>新设备已连接</div>");
        for (int i = 0; i < S.nnews; i++) { struct tm x = loc(S.news[i].at); P(p, "<div class='sec'>%s · %s · %d/%d %02d:%02d</div>", E(e, sizeof e, S.news[i].name), S.news[i].mac, x.tm_mon + 1, x.tm_mday, x.tm_hour, x.tm_min); }
        P(p, "</div><a href='act:x:sa:%d' class='btn'>好</a>", act(p, "/stats/ack", NULL, "{}"));
    }
    if (S.fo_line >= 0) P(p, "<div class='card'><div class='srow q-bad'>当前使用%s</div><div class='sec'>%s，已自动切换。卡 1 恢复后切回。</div></div>", NAME[S.fo_line], S.fo_why);
    if (S.rep_new) P(p, "<a href='act:x:sa:%d' class='card'><div class='srow'>%d 月流量月报已生成</div><div class='sec'>轻点查看</div></a>", act(p, "/stats/view", NULL, "{\"month\":\"%s\",\"go\":\"usage.html\"}", S.rep_new == month_add(ym(t), -1) ? "last" : "this"), S.rep_new % 100);
}

static void page_month(page_t *p, long t)
{
    static const char *const K[] = { "this", "last" }, *const KL[] = { "本月", "上月" };
    int key = !strcmp(S.view_month, "last") ? month_add(ym(t), -1) : ym(t);
    cJSON *o = month(key, t), *c;
    double tot = val(o, "down") + val(o, "up"), pt = val(o, "prev_total"), v[31];
    int nd = (int)val(o, "days"), k = 0;
    char a[24], b[24], c3[24], e[96], l[24], r[24];
    if (S.rep_new == key) S.rep_new = 0;
    seg(p, K, KL, 2, S.view_month, "month");
    hb(a, sizeof a, tot); hb(b, sizeof b, val(o, "avg"));
    if (pt > 0) snprintf(c3, sizeof c3, "%s%.0f%%", tot >= pt ? "+" : "", (tot - pt) * 100 / pt); else snprintf(c3, sizeof c3, "%s", "—");
    P(p, "<div class='grp'><div class='duo tri'><span class='dc'><span class='ck'>%d 月合计</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>日均</span><span class='cvs'>%s</span></span><span class='dc'><span class='ck'>比上月</span><span class='cvs'>%s</span></span></div><div class='dend'></div></div>", key % 100, a, b, c3);
    cJSON_ArrayForEach(c, cJSON_GetObjectItem(o, "daily")) if (k < 31) { v[k++] = cJSON_GetArrayItem(c, 1)->valuedouble + cJSON_GetArrayItem(c, 2)->valuedouble; }
    snprintf(l, sizeof l, "%d 日", 1); snprintf(r, sizeof r, "%d 日", nd);
    bars(p, v, k, -1, l, r);
    if (val(o, "peak") > 0) { hb(a, sizeof a, val(o, "peak")); P(p, "<div class='note'>用量最高日为 %d 日，%s。</div>", (int)val(o, "peak_day"), a); }
    P(p, "<div class='group'>各卡用量</div><div class='grp'>");
    cJSON_ArrayForEach(c, cJSON_GetObjectItem(o, "cards")) {
        char id[8], st[120] = "";
        txt(c, "id", id, sizeof id);
        hb(a, sizeof a, val(c, "down") + val(c, "up")); hb(b, sizeof b, val(c, "prev"));
        if (val(c, "outs") > 0) snprintf(st, sizeof st, "中断 %d 次，共 %d 分钟", (int)val(c, "outs"), (int)val(c, "out_min")); else snprintf(st, sizeof st, "%s", "无断网记录");
        if (val(c, "tests") > 0) snprintf(st + strlen(st), sizeof st - strlen(st), " · 测速平均 %.0f Mbps", val(c, "sp_down"));
        P(p, "<div class='li'><span class='lit'>%s<span class='st'>%s</span></span><span class='liv'>%s</span></div>", line_mark(id), st, a);
    }
    P(p, "</div>");
    if (cJSON_GetArraySize(cJSON_GetObjectItem(o, "devices"))) {
        P(p, "<div class='group'>设备用量排行</div><div class='grp'>");
        k = 0;
        cJSON_ArrayForEach(c, cJSON_GetObjectItem(o, "devices")) {
            char nm[48];
            if (k++ == 5) break;
            txt(c, "name", nm, sizeof nm);
            hb(a, sizeof a, val(c, "down") + val(c, "up"));
            P(p, "<div class='li'><span class='lit'>%d. %s</span><span class='liv'>%s</span></div><div class='meter'><span style='width:%d%%'></span></div>", k, E(e, sizeof e, nm), a, (int)val(c, "share"));
        }
        P(p, "</div>");
    }
    if (cJSON_GetArraySize(cJSON_GetObjectItem(o, "sites"))) {
        P(p, "<div class='group'>网站和应用用量排行</div><div class='grp'>");
        k = 0;
        cJSON_ArrayForEach(c, cJSON_GetObjectItem(o, "sites")) {
            char nm[48];
            if (k++ == 5) break;
            txt(c, "name", nm, sizeof nm);
            hb(a, sizeof a, val(c, "down") + val(c, "up"));
            P(p, "<div class='li'><span class='lit'>%s</span><span class='liv'>%s</span></div>", E(e, sizeof e, nm), a);
        }
        P(p, "</div>");
    }
    cJSON_Delete(o);
}

cJSON *stats_screen(const char *query)
{
    char pg[16];
    long t = now_s();
    page_t p = { NULL, 0, 0, cJSON_CreateArray() };
    cJSON *o = cJSON_CreateObject();
    qv(query ? query : "", "page", pg, sizeof pg);
    P(&p, "%s", "");
    pthread_mutex_lock(&mu);
    if (!strcmp(pg, "rank")) page_rank(&p, t);
    else if (!strncmp(pg, "traffic", 7) && pg[7] >= '0' && pg[7] < '0' + NC && !pg[8]) page_traffic(&p, t, pg[7] - '0');
    else if (!strcmp(pg, "device")) page_device(&p, t);
    else if (!strcmp(pg, "quality")) page_quality(&p, t);
    else if (!strcmp(pg, "failover")) page_failover(&p, t);
    else if (!strcmp(pg, "signal")) page_signal(&p, t);
    else if (!strcmp(pg, "speeds")) page_speeds(&p, t);
    else if (!strcmp(pg, "hub")) page_hub(&p, t);
    else if (!strcmp(pg, "month")) page_month(&p, t);
    pthread_mutex_unlock(&mu);
    if (!strcmp(pg, "nbr")) page_nbr(&p);
    STR(o, "html", p.b ? p.b : "");
    cJSON_AddItemToObject(o, "acts", p.acts);
    NUM(o, "news", S.nnews);
    NUM(o, "fo", S.fo_line);
    free(p.b);
    return o;
}
