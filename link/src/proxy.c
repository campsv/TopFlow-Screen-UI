/* SPDX-License-Identifier: MIT
 * Runs the official mihomo program and sends the devices at home through it.
 *
 * mihomo opens a network interface of its own (TUN "tfproxy"). Policy routing hands it what comes in from br-lan;
 * what the device itself sends, mihomo's own connections included, is left alone and takes the vendor's way out.
 *   80-82  private addresses: as always
 *   85     devices that were set to go direct: past all this
 *   90     everything else from br-lan: table 5252 = tfproxy, and behind it, with the kill switch, "unreachable"
 * When mihomo dies its interface goes and with it the route, so "unreachable" is what is left: nothing gets out
 * in the open, not even for a moment. IPv6 from br-lan is always unreachable while the proxy is on.
 *
 * 分流 (rp.c has the rules): kinds of apps (games, video, downloads ...) known by their names (the community's lists in rules/app-*)
 * go out by a card of their own, by the proxy, or not at all. mihomo does that too, so it also runs with the proxy
 * off, then without nodes and without the kill switch. A card is a "direct" way out bound to that card's interface;
 * ip rule pref 93 "oif <card> lookup 5280+line" gives such a socket its route.
 *
 * 严格模式 is the kill switch for 分流: the same "unreachable" stays while mihomo is not there, whatever the reason, and the
 * rules know no stand-ins (rp.c). scripts/strict_guard.sh does the same from the start of the system until this runs. */
#define _GNU_SOURCE
#include "guard.h"
#include "proxy.h"
#include "lan.h"
#include "kinds.h"
#include "rp.h"
#include "dev.h"
#include "life.h"
#include "net.h"
#include "ipscore.h"
#include "jsint.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <netinet/in.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TUN "tfproxy"
#define TABLE "5252"
#define DNS_PORT "7874"
#define GROUP "节点"
#define AUTO "自动"
#define OUT "节点出站"                          /* the group of cards the nodes connect by */
#define SUBS 8
#define NODES 200
#define DIRECTS 32
#define ITEMS 10
#define CTABLE 5280
static const char *const CARD[3] = { "5G", "4G1", "4G2" };     /* lines 0..2 */
static char LAN[16] = "br-lan";
static int API = 9090, MIXED = 7890;
extern char **environ;

typedef struct { char name[40], url[1200], host[64]; int count; } sub_t;         /* url "" = nodes pasted one by one */
typedef struct { char name[96], type[16]; int ms; } node_t;
enum { Z_OFF, Z_STARTING, Z_ON, Z_DOWN };
static const char *const ST[] = { "off", "starting", "on", "down" };
static struct {
    int on, kill, strict, nsub, ndirect, npin;
    char mode[8], secret[40], direct[DIRECTS][18];
    struct { char mac[18], node[96]; } pin[DIRECTS];   /* a device that always goes out by one node */
    sub_t sub[SUBS];
    char app[NCAT][8];                  /* before 7.14 the ways by kind were set here; brought over to the rules at the start */
} C;                                    /* kept in proxy.json */
static struct {
    int state, nodes, seen_fail, dead;  /* dead: the chosen node doesn't answer */
    char err[200], version[24], now[96], chosen[96], out[8], lan[16], job[12], step[60], jerr[200];
    node_t node[NODES];
    int conns; double up, down;
    time_t since;
    /* the check */
    struct { char k[24], v[120]; int l; } item[ITEMS];        /* l: 0 fine, 1 hm, 2 bad, 3 just so you know */
    int items, verdict, score, leak; time_t checked;
} V;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static struct { char what[12], arg[120]; } Q[4];
static int qn;
static char g_dir[220], g_conf[256];
static pid_t g_pid;
static char g_code[12];
static time_t g_code_till;
static int g_code_wrong;

static const char *probe_url(void)
{
#ifdef LINK_TEST
    if (getenv("PROXY_PROBE")) return getenv("PROXY_PROBE");
#endif
    return "https://www.gstatic.com/generate_204";
}
static long up(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
static const char *s_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static void tell(const char *s) { pthread_mutex_lock(&mu); snprintf(V.step, sizeof V.step, "%s", s); pthread_mutex_unlock(&mu); }
static void cut(char *o, size_t cap, const char *s)     /* whole characters, one line */
{
    size_t n = 0;
    while (*s) {
        const unsigned char *u = (const unsigned char *)s;
        size_t l = *u < 0x80 ? 1 : (*u & 0xE0) == 0xC0 ? 2 : (*u & 0xF0) == 0xE0 ? 3 : (*u & 0xF8) == 0xF0 ? 4 : 0;
        if (!l || strnlen(s, l) < l) { s++; continue; }
        if (n + l >= cap) break;
        if (*u >= 32 && *u != 127) { memcpy(o + n, s, l); n += l; }
        s += l;
    }
    o[n] = 0;
}

/* ------------------------------------------------ kept settings */

static int app_to_ok(const char *t) { return !strcmp(t, "") || !strcmp(t, "5G") || !strcmp(t, "4G1") || !strcmp(t, "4G2") || !strcmp(t, "proxy") || !strcmp(t, "block"); }
static int card_of(const char *t) { for (int l = 0; l < 3; l++) if (!strcmp(t, CARD[l])) return l; return -1; }
static int want_run(void) { return C.on || rp_on(); }
static int shut(void) { return (C.kill && C.on) || (C.strict && rp_on()); }      /* without mihomo: nothing gets out */
static int full(void) { return C.on && C.nsub; }        /* with the nodes; else only the rules */

static void save(void)                  /* mu held. Links are as good as passwords: only root reads the file */
{
    char tmp[270], *b;
    cJSON *o = cJSON_CreateObject(), *a;
    int fd;
    cJSON_AddBoolToObject(o, "on", C.on);
    cJSON_AddBoolToObject(o, "kill_switch", C.kill);
    cJSON_AddBoolToObject(o, "strict", C.strict);
    cJSON_AddStringToObject(o, "mode", C.mode);
    cJSON_AddStringToObject(o, "secret", C.secret);
    a = cJSON_AddArrayToObject(o, "direct");
    for (int i = 0; i < C.ndirect; i++) cJSON_AddItemToArray(a, cJSON_CreateString(C.direct[i]));
    a = cJSON_AddArrayToObject(o, "pins");
    for (int i = 0; i < C.npin; i++) { cJSON *q = cJSON_CreateObject(); cJSON_AddStringToObject(q, "mac", C.pin[i].mac); cJSON_AddStringToObject(q, "node", C.pin[i].node); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "subscriptions");
    for (int i = 0; i < C.nsub; i++) { cJSON *q = cJSON_CreateObject(); cJSON_AddStringToObject(q, "name", C.sub[i].name); cJSON_AddStringToObject(q, "url", C.sub[i].url); cJSON_AddItemToArray(a, q); }
    b = cJSON_Print(o);
    cJSON_Delete(o);
    snprintf(tmp, sizeof tmp, "%s.new", g_conf);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) { size_t n = b ? strlen(b) : 0; int ok = n && write(fd, b, n) == (ssize_t)n && !fsync(fd); close(fd); if (!ok || rename(tmp, g_conf)) unlink(tmp); }
    if (b) { explicit_bzero(b, strlen(b)); free(b); }
}
static void host_of(const char *url, char *o, size_t cap)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    size_t n = strcspn(p, "/?#");
    const char *at = memrchr(p, '@', n);
    if (at) { n -= (size_t)(at + 1 - p); p = at + 1; }
    snprintf(o, cap, "%.*s", (int)(n < cap ? n : cap - 1), p);
}
static char *slurp(const char *path, size_t max, size_t *len)
{
    FILE *f = fopen(path, "re");
    char *b = f ? malloc(max + 1) : NULL;
    size_t n = b ? fread(b, 1, max, f) : 0;
    if (f) fclose(f);
    if (b) b[n] = 0;
    if (len) *len = n;
    return b;
}
static void random_text(char *o, size_t n, const char *from)
{
    unsigned char r[64];
    size_t k = strlen(from);
    if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) _exit(1);
    for (size_t i = 0; i < n; i++) o[i] = from[r[i % sizeof r] % k];
    o[n] = 0;
}
static int g_was_direct;
static void load(void)
{
    char *b = slurp(g_conf, 65536, NULL);
    cJSON *o = b ? cJSON_Parse(b) : NULL, *q;
    C.kill = 1;
    snprintf(C.mode, sizeof C.mode, "rule");
    if (o) {
        C.on = cJSON_IsTrue(cJSON_GetObjectItem(o, "on"));
        C.kill = !cJSON_IsFalse(cJSON_GetObjectItem(o, "kill_switch"));
        C.strict = cJSON_IsTrue(cJSON_GetObjectItem(o, "strict"));
        if (!strcmp(s_of(o, "mode"), "global") && C.on) snprintf(C.mode, sizeof C.mode, "global");
        if (!strcmp(s_of(o, "mode"), "direct") && C.on) { C.on = 0; g_was_direct = 1; }      /* until 7.15 there was a "直连": the same as the proxy off */
        snprintf(C.secret, sizeof C.secret, "%.39s", s_of(o, "secret"));
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "direct")) if (cJSON_IsString(q) && C.ndirect < DIRECTS && strlen(q->valuestring) == 17) snprintf(C.direct[C.ndirect++], 18, "%s", q->valuestring);
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "pins")) if (C.npin < DIRECTS && strlen(s_of(q, "mac")) == 17 && s_of(q, "node")[0] && strlen(s_of(q, "node")) < sizeof C.pin[0].node) {
            snprintf(C.pin[C.npin].mac, 18, "%s", s_of(q, "mac"));
            snprintf(C.pin[C.npin++].node, sizeof C.pin[0].node, "%s", s_of(q, "node"));
        }
        for (int i = 0; i < NCAT; i++) { const char *t = s_of(cJSON_GetObjectItem(o, "apps"), CAT[i].id); if (app_to_ok(t)) snprintf(C.app[i], sizeof C.app[i], "%s", t); }
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "subscriptions")) if (C.nsub < SUBS) {
            sub_t *s = &C.sub[C.nsub++];
            cut(s->name, sizeof s->name, s_of(q, "name"));
            snprintf(s->url, sizeof s->url, "%s", s_of(q, "url"));
            host_of(s->url, s->host, sizeof s->host);
        }
        cJSON_Delete(o);
    }
    if (b) { explicit_bzero(b, strlen(b)); free(b); }
    if (strlen(C.secret) < 24 || strspn(C.secret, "abcdefghijklmnopqrstuvwxyz0123456789") != strlen(C.secret)) { random_text(C.secret, 32, "abcdefghijklmnopqrstuvwxyz0123456789"); save(); }
}

/* ------------------------------------------------ routing */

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
/* "ip rule add ..." without a shell; what it wrote goes to out. 0 ok */
static int sh(char *out, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int sh(char *out, size_t cap, const char *fmt, ...)
{
    char line[400], drop[256], *argv[40], *save_ = NULL;
    int n = 0;
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    for (char *w = strtok_r(line, " ", &save_); w && n < 39; w = strtok_r(NULL, " ", &save_)) argv[n++] = w;
    argv[n] = NULL;
    if (!n || !(argv[0] = (char *)tool(argv[0]))) return -1;
    return run_read(argv, out ? out : drop, out ? cap : sizeof drop, 8) >= 0 ? 0 : -1;
}
#define SH(...) sh(NULL, 0, __VA_ARGS__)

static int leased(const char *mac, char ip[16])         /* the address this device has now */
{
    for (int k = 0; k < 2; k++) {
        char l[300], m[24], a[24];
        FILE *f = fopen(k ? "/proc/net/arp" : "/tmp/dhcp.leases", "re");
        int ok = 0;
        while (f && !ok && fgets(l, sizeof l, f))
            ok = (k ? sscanf(l, "%23s %*s %*s %23s", a, m) : sscanf(l, "%*s %23s %23s", m, a)) == 2 && !strcasecmp(m, mac) && inet_addr(a) != INADDR_NONE;
        if (f) fclose(f);
        if (ok) { snprintf(ip, 16, "%.15s", a); return 1; }
    }
    return 0;
}

static char g_wired[DIRECTS * 17 + 40]; /* what the firewall chain was made for */
static char g_pinned[DIRECTS * 60 + 8]; /* the devices kept on a node, as written into the settings: "ip=group " */
static char g_cards[80], g_cards_wired[80];     /* the cards the kinds of apps go out by, "line=ifname ", as written / as routed */

static void cards_now(char *sig, size_t cap)    /* the cards asked for that are up now */
{
    int used[3] = { 0 };
    char v[3][8];
    sig[0] = 0;
    if (rp_on()) rp_cards(used);
    if (full()) for (int i = rp_via(v) - 1; i >= 0; i--) used[card_of(v[i])] = 1;       /* 节点出站 */
    for (int l = 0; l < 3; l++) {
        char ifn[24];
        if (used[l] && !dev_line_ifname(l, ifn, sizeof ifn)) snprintf(sig + strlen(sig), cap - strlen(sig), "%d=%s ", l, ifn);
    }
}
static void cards_off(void)
{
    for (int i = 0; i < 8 && !SH("ip rule del pref 93"); i++) { }
    for (int l = 0; l < 3; l++) SH("ip route flush table %d", CTABLE + l);
    g_cards_wired[0] = 0;
}
static int cards_on(void)               /* mihomo's sockets bound to a card find their way out of it */
{
    char r[4096];
    int bad = 0;
    if (!strcmp(g_cards, g_cards_wired) && (!g_cards[0] || (!sh(r, sizeof r, "ip rule show") && strstr(r, "\n93:")))) return 0;
    cards_off();
    for (char *w = g_cards; *w; ) {
        int l, k = 0;
        char ifn[24], p[96];
        if (sscanf(w, "%d=%23s%n", &l, ifn, &k) != 2 || !k || l < 0 || l > 2) break;
        bad |= SH("ip route replace default dev %s table %d", ifn, CTABLE + l);
        bad |= SH("ip rule add pref 93 oif %s lookup %d", ifn, CTABLE + l);
        snprintf(p, sizeof p, "/proc/sys/net/ipv4/conf/%s/rp_filter", ifn);       /* the answers come in by that card */
        { int fd = open(p, O_RDWR | O_CLOEXEC); char v[2] = ""; if (fd >= 0) { if (read(fd, v, 1) == 1 && v[0] == '1') { (void)!lseek(fd, 0, SEEK_SET); (void)!write(fd, "2", 1); } close(fd); } }
        w += k; while (*w == ' ') w++;
    }
    snprintf(g_cards_wired, sizeof g_cards_wired, "%s", g_cards);
    return bad ? -1 : 0;
}

/* mihomo connects for the devices at home, and a name can lead anywhere: also to 127.0.0.1, where this service and
 * zwrt-datad ask nobody for a password, or to the 4G modules, whose web servers do not ask the device either. Any web
 * page could send a phone to such a name. So the firewall lets mihomo open nothing to those. It is known by its group: run_it gives it one of its own. (mihomo's own
 * routing-mark would not do: it leaves connections to 127.0.0.1 unmarked.) In place before mihomo starts, and it stays
 * afterwards, when it does no harm. */
static int fence(void)
{
    static const char *const NOT[] = { "127.0.0.0/8", "192.168.56.0/23" };     /* the device; the modules, 56.1 and 57.1 */
    char r[1200];
    int bad = 0, n = 0;
    if (!sh(r, sizeof r, "iptables -S TFSELF")) for (char *p = r; (p = strstr(p, "-j REJECT")); p++) n++;
    if (n != 4) {
        SH("iptables -N TFSELF"); SH("iptables -F TFSELF");
        for (int i = 0; i < 2; i++) {       /* only what is opened: its answers on 7890 and 9090 go over loopback too */
            bad |= SH("iptables -A TFSELF -d %s -p tcp --syn -j REJECT", NOT[i]);
            bad |= SH("iptables -A TFSELF -d %s -p udp -j REJECT", NOT[i]);
        }
    }
    if (SH("iptables -C OUTPUT -m owner --gid-owner %d -j TFSELF", SELF_GID)) bad |= SH("iptables -I OUTPUT 1 -m owner --gid-owner %d -j TFSELF", SELF_GID);
    /* the same over IPv6. mihomo is told to use none (ipv6: false), so this is for good measure and no fault when it cannot be */
    if (tool("ip6tables") && SH("ip6tables -C OUTPUT -d ::1/128 -m owner --gid-owner %d -j TFSELF", SELF_GID)) {
        SH("ip6tables -N TFSELF"); SH("ip6tables -F TFSELF");
        if (!SH("ip6tables -A TFSELF -p tcp --syn -j REJECT") && !SH("ip6tables -A TFSELF -p udp -j REJECT")) SH("ip6tables -I OUTPUT 1 -d ::1/128 -m owner --gid-owner %d -j TFSELF", SELF_GID);
    }
    return bad ? -1 : 0;
}
static int own_group(int pid)           /* one from before this version has none: it is started anew */
{
    char p[40], l[120];
    unsigned e = 0;
    FILE *f;
    snprintf(p, sizeof p, "/proc/%d/status", pid);
    if (!(f = fopen(p, "re"))) return 0;
    while (fgets(l, sizeof l, f)) if (sscanf(l, "Gid: %*u %u", &e) == 1) break;
    fclose(f);
    return e == SELF_GID;
}

static void unwire(void)
{
    static const int P[] = { 90, 85, 80, 81, 82, 95 };
    for (size_t k = 0; k < sizeof P / sizeof P[0]; k++) for (int i = 0; i < 80 && !SH("ip rule del pref %d", P[k]); i++) { }
    while (!SH("ip -6 rule del pref 90")) { }
    SH("ip route flush table " TABLE);
    while (!SH("iptables -t nat -D PREROUTING -i %s -j TFPROXY", LAN)) { }
    SH("iptables -t nat -F TFPROXY"); SH("iptables -t nat -X TFPROXY");
    while (!SH("iptables -D FORWARD -j TFPROXY")) { }
    while (!SH("iptables -D INPUT -j TFPROXY_IN")) { }
    SH("iptables -F TFPROXY"); SH("iptables -X TFPROXY"); SH("iptables -F TFPROXY_IN"); SH("iptables -X TFPROXY_IN");
    while (!SH("ip6tables -D INPUT -j TFPROXY_IN")) { }
    SH("ip6tables -F TFPROXY_IN"); SH("ip6tables -X TFPROXY_IN");
    cards_off();
    g_wired[0] = 0;
}
static void forget_flows(void)          /* connections from before would go on the old way */
{
    int fd = open("/proc/net/nf_conntrack", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) { (void)!write(fd, "f\n", 2); close(fd); }
    SH("conntrack -F");
}

/* Everything in place? Puts back what is missing: the vendor's firewall and mwan3 start anew now and then. 0 ok */
static int wire(void)
{
    char r[16384], want[sizeof g_wired] = "", ip[DIRECTS][16], mac[DIRECTS][18];
    int n = 0, nd, fresh, kill_, bad = 0;

    pthread_mutex_lock(&mu);
    nd = C.ndirect; kill_ = shut();     /* only the kinds of apps, not strictly: when mihomo stops, the usual way */
    memcpy(mac, C.direct, sizeof mac);
    pthread_mutex_unlock(&mu);
    (void)fence();
    for (int i = 0; i < nd; i++) if (leased(mac[i], ip[n])) n++;
    for (int i = 0; i < n; i++) { strcat(want, ip[i]); strcat(want, " "); }
    strcat(want, "|");

    if (sh(r, sizeof r, "ip route show table " TABLE)) r[0] = 0;
    if (!strstr(r, "default dev " TUN)) (void)SH("ip route add default dev " TUN " table " TABLE);
    if (kill_ && !strstr(r, "unreachable default")) bad |= SH("ip route add unreachable default metric 9999 table " TABLE);
    if (!kill_ && strstr(r, "unreachable default")) SH("ip route del unreachable default metric 9999 table " TABLE);

    fresh = strcmp(want, g_wired) != 0;
    if (sh(r, sizeof r, "ip rule show")) return -1;
    if (n && !strstr(r, "\n95:")) bad |= SH("ip rule add pref 95 nop");
    if (!strstr(r, "\n80:")) bad |= SH("ip rule add pref 80 iif %s to 10.0.0.0/8 lookup main", LAN);
    if (!strstr(r, "\n81:")) bad |= SH("ip rule add pref 81 iif %s to 172.16.0.0/12 lookup main", LAN);
    if (!strstr(r, "\n82:")) bad |= SH("ip rule add pref 82 iif %s to 192.168.0.0/16 lookup main", LAN);
    if (fresh) while (!SH("ip rule del pref 85")) { }
    if (fresh || (n && !strstr(r, "\n85:"))) for (int i = 0; i < n; i++) bad |= SH("ip rule add pref 85 from %s iif %s goto 95", ip[i], LAN);
    if (!strstr(r, "\n90:")) bad |= SH("ip rule add pref 90 iif %s lookup " TABLE, LAN);
    if (!access("/proc/net/if_inet6", F_OK)) {
        if (sh(r, sizeof r, "ip -6 rule show")) r[0] = 0;
        if (!strstr(r, "90:")) bad |= SH("ip -6 rule add pref 90 iif %s unreachable", LAN);
    }

    if (sh(r, sizeof r, "iptables -t nat -S PREROUTING")) return -1;
    {
        char first[80], *p = strchr(r, '\n');
        snprintf(first, sizeof first, "-A PREROUTING -i %s -j TFPROXY", LAN);
        if (fresh || !p || strncmp(p + 1, first, strlen(first))) {
            SH("iptables -t nat -N TFPROXY");
            bad |= SH("iptables -t nat -F TFPROXY");
            for (int i = 0; i < n; i++) bad |= SH("iptables -t nat -A TFPROXY -s %s -j RETURN", ip[i]);
            bad |= SH("iptables -t nat -A TFPROXY -p udp --dport 53 -j REDIRECT --to-ports " DNS_PORT);
            bad |= SH("iptables -t nat -A TFPROXY -p tcp --dport 53 -j REDIRECT --to-ports " DNS_PORT);
            SH("iptables -t nat -A TFPROXY -d 10.0.0.0/8 -j RETURN"); SH("iptables -t nat -A TFPROXY -d 172.16.0.0/12 -j RETURN"); SH("iptables -t nat -A TFPROXY -d 192.168.0.0/16 -j RETURN");
            SH("iptables -t nat -A TFPROXY -j ACCEPT");         /* before the vendor's own redirections */
            while (!SH("iptables -t nat -D PREROUTING -i %s -j TFPROXY", LAN)) { }
            bad |= SH("iptables -t nat -I PREROUTING 1 -i %s -j TFPROXY", LAN);
        }
    }
    if (SH("iptables -C FORWARD -j TFPROXY")) {
        SH("iptables -N TFPROXY"); SH("iptables -F TFPROXY");
        bad |= SH("iptables -A TFPROXY -i %s -o " TUN " -j ACCEPT", LAN);
        bad |= SH("iptables -A TFPROXY -i " TUN " -o %s -j ACCEPT", LAN);
        bad |= SH("iptables -I FORWARD 1 -j TFPROXY");
    }
    if (SH("iptables -C INPUT -j TFPROXY_IN")) {
        SH("iptables -N TFPROXY_IN"); SH("iptables -F TFPROXY_IN");
        bad |= SH("iptables -A TFPROXY_IN -i %s -p udp --dport " DNS_PORT " -j ACCEPT", LAN);
        bad |= SH("iptables -A TFPROXY_IN -i %s -p tcp --dport " DNS_PORT " -j ACCEPT", LAN);
        bad |= SH("iptables -I INPUT 1 -j TFPROXY_IN");
    }
    if (tool("ip6tables") && SH("ip6tables -C INPUT -j TFPROXY_IN")) {  /* names are asked over IPv4, where they are caught */
        SH("ip6tables -N TFPROXY_IN"); SH("ip6tables -F TFPROXY_IN");
        SH("ip6tables -A TFPROXY_IN -i %s -p udp --dport 53 -j REJECT", LAN); SH("ip6tables -A TFPROXY_IN -i %s -p tcp --dport 53 -j REJECT", LAN);
        SH("ip6tables -I INPUT 1 -j TFPROXY_IN");
    }
    {   /* answers come in from tfproxy with addresses that live elsewhere: "loose" is enough */
        int fd = open("/proc/sys/net/ipv4/conf/" TUN "/rp_filter", O_WRONLY | O_CLOEXEC);
        if (fd >= 0) { (void)!write(fd, "2", 1); close(fd); }
    }
    bad |= cards_on();
    if (fresh) { snprintf(g_wired, sizeof g_wired, "%s", want); forget_flows(); }
    return bad ? -1 : 0;
}

/* ------------------------------------------------ mihomo */

static char *api(const char *method, const char *path, const char *body, int ms, int *code)   /* to be freed */
{
    size_t cap = 2 * 1024 * 1024;
    char *b = malloc(cap);
    int c = b ? local_http(API, method, path, C.secret, body, b, cap, ms) : -1;
    if (code) *code = c;
    if (!b) return NULL;
    if (c < 200 || c > 299) b[0] = 0;
    return b;
}
static void enc(char *o, size_t cap, const char *s)
{
    size_t n = 0;
    for (; *s && n + 4 < cap; s++) n += (size_t)(isalnum((unsigned char)*s) && (unsigned char)*s < 128 ? snprintf(o + n, cap - n, "%c", *s) : snprintf(o + n, cap - n, "%%%02X", (unsigned char)*s));
    o[n] = 0;
}

static cJSON *strings(const char *const *l) { cJSON *a = cJSON_CreateArray(); for (; *l; l++) cJSON_AddItemToArray(a, cJSON_CreateString(*l)); return a; }
#define LIST(...) strings((const char *const[]){ __VA_ARGS__, NULL })
static void put_s(cJSON *o, const char *k, const char *v) { cJSON_AddStringToObject(o, k, v); }
static void put_b(cJSON *o, const char *k, int v) { cJSON_AddBoolToObject(o, k, v); }
static void put_n(cJSON *o, const char *k, double v) { cJSON_AddNumberToObject(o, k, v); }

static char g_bind[24];
static void pins_now(char *o, size_t cap)       /* the devices kept on a node that have an address: "ip=group " */
{
    o[0] = 0;
    for (int i = 0; i < C.npin; i++) { char ip[16]; if (leased(C.pin[i].mac, ip)) snprintf(o + strlen(o), cap - strlen(o), "%s=设备-%.2s%.2s%.2s ", ip, C.pin[i].mac + 9, C.pin[i].mac + 12, C.pin[i].mac + 15); }
}
/* A list of names or addresses for mihomo: the copy on disk to start with, kept up to date by mihomo itself once a day
 * from the community's lists (our own .txt lists are files only). Fetched the way the rest of abroad goes. */
#define rule_list(rp, name, file, behavior, via) rp_list(rp, name, file, behavior, NULL, via)
static int configure(void)              /* JSON is YAML too, and nothing in a link can break out of a JSON string */
{
    cJSON *o = cJSON_CreateObject(), *q, *p, *use = cJSON_CreateArray(), *r, *rp;
    char path[300], tmp[310], *b, t[160], vcard[3][8];
    int fd, ok = 0, fl, up_[3] = { 0 }, rpm = rp_on(), nvia;
    cJSON *groups = NULL, *dns;
    int strict;
    pthread_mutex_lock(&mu); fl = full(); strict = C.strict && rpm; pthread_mutex_unlock(&mu);
    cards_now(g_cards, sizeof g_cards);
    pins_now(g_pinned, sizeof g_pinned);
    for (char *w = g_cards; *w; ) { int l, k = 0; char ifn[24]; if (sscanf(w, "%d=%23s%n", &l, ifn, &k) != 2 || !k || l < 0 || l > 2) break; up_[l] = 1; w += k; while (*w == ' ') w++; }

    if (fl) {                           /* a door that always goes by the nodes, for the 检测 pages */
        cJSON *a = cJSON_AddArrayToObject(o, "listeners");
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "name", "check"); put_s(q, "type", "mixed"); put_s(q, "listen", "127.0.0.1"); put_n(q, "port", MIXED + 1); put_s(q, "proxy", GROUP);
    }
    put_n(o, "mixed-port", MIXED); put_b(o, "allow-lan", 0); put_s(o, "bind-address", "127.0.0.1");
    put_s(o, "mode", "rule"); put_s(o, "log-level", "warning"); put_b(o, "ipv6", 0);
    put_b(o, "unified-delay", 1); put_b(o, "tcp-concurrent", 1); put_s(o, "find-process-mode", "off"); put_b(o, "geo-auto-update", 0);
    if (g_bind[0]) put_s(o, "interface-name", g_bind);          /* the main card is bad: out by another one (stats.c) */
    snprintf(t, sizeof t, "127.0.0.1:%d", API); put_s(o, "external-controller", t);
    put_s(o, "secret", C.secret);
    q = cJSON_AddObjectToObject(o, "profile"); put_b(q, "store-selected", 1); put_b(q, "store-fake-ip", 1);
    q = cJSON_AddObjectToObject(o, "tun");
    put_b(q, "enable", 1); put_s(q, "device", TUN); put_s(q, "stack", "gvisor"); put_b(q, "auto-route", 0); put_b(q, "auto-detect-interface", 0); put_n(q, "mtu", 1500);
    cJSON_AddItemToObject(q, "dns-hijack", LIST("any:53", "tcp://any:53"));
    q = cJSON_AddObjectToObject(o, "sniffer"); put_b(q, "enable", 1); put_b(q, "parse-pure-ip", 1);
    p = cJSON_AddObjectToObject(q, "sniff");
    { cJSON *x = cJSON_AddObjectToObject(p, "TLS"), *a = cJSON_AddArrayToObject(x, "ports"); cJSON_AddItemToArray(a, cJSON_CreateNumber(443)); cJSON_AddItemToArray(a, cJSON_CreateNumber(8443)); }
    { cJSON *x = cJSON_AddObjectToObject(p, "HTTP"), *a = cJSON_AddArrayToObject(x, "ports"); cJSON_AddItemToArray(a, cJSON_CreateNumber(80)); cJSON_AddItemToArray(a, cJSON_CreateNumber(8080)); }
    { cJSON *x = cJSON_AddObjectToObject(p, "QUIC"), *a = cJSON_AddArrayToObject(x, "ports"); cJSON_AddItemToArray(a, cJSON_CreateNumber(443)); }
    dns = q = cJSON_AddObjectToObject(o, "dns");
    put_b(q, "enable", 1); put_b(q, "ipv6", 0); put_s(q, "enhanced-mode", "fake-ip"); put_s(q, "fake-ip-range", "198.18.0.1/16");
    snprintf(t, sizeof t, "%s:" DNS_PORT, V.lan); put_s(q, "listen", t);
    cJSON_AddItemToObject(q, "fake-ip-filter", LIST("*.lan", "*.local", "*.localdomain", "time.*.com", "ntp.*.com", "+.pool.ntp.org", "+.msftconnecttest.com", "+.msftncsi.com", "captive.apple.com", "connectivitycheck.gstatic.com", "+.stun.*.*", "+.stun.*.*.*"));
    cJSON_AddItemToObject(q, "default-nameserver", LIST("223.5.5.5", "1.1.1.1"));
    if (!rpm)                           /* with the rules on, they say where the names are looked up */
        cJSON_AddItemToObject(q, "nameserver", LIST("https://dns.alidns.com/dns-query", "https://1.1.1.1/dns-query"));      /* for what goes direct; the far end looks up the rest */
    cJSON_AddItemToObject(q, "proxy-server-nameserver", LIST("https://dns.alidns.com/dns-query", "https://1.1.1.1/dns-query", "223.5.5.5"));
#ifdef LINK_TEST
    if (getenv("PROXY_HOSTS")) {        /* "name=address,..." : the lab has no DNS of its own for mihomo */
        char h[400], *sv = NULL;
        cJSON *x = cJSON_AddObjectToObject(o, "hosts");
        put_b(q, "use-hosts", 1);
        snprintf(h, sizeof h, "%s", getenv("PROXY_HOSTS"));
        for (char *w = strtok_r(h, ",", &sv); w; w = strtok_r(NULL, ",", &sv)) if (strchr(w, '=')) { *strchr(w, '=') = 0; put_s(x, w, w + strlen(w) + 1); }
    }
#endif
    p = cJSON_AddArrayToObject(o, "proxies");          /* the cards, for the rules */
    for (char *w = g_cards; *w; ) {
        int l, k = 0;
        char ifn[24], name[16];
        if (sscanf(w, "%d=%23s%n", &l, ifn, &k) != 2 || !k || l < 0 || l > 2) break;
        cJSON_AddItemToArray(p, q = cJSON_CreateObject());
        snprintf(name, sizeof name, "走%s", CARD[l]);
        put_s(q, "name", name); put_s(q, "type", "direct"); put_s(q, "interface-name", ifn); put_b(q, "udp", 1);
        up_[l] = 1;
        w += k; while (*w == ' ') w++;
    }
    if (strict) {                       /* a card or the nodes, not there now: a way out that refuses, so nothing sent there goes elsewhere */
        for (int l = 0; l < 3; l++) if (!up_[l]) { cJSON_AddItemToArray(p, q = cJSON_CreateObject()); snprintf(t, sizeof t, "走%s", CARD[l]); put_s(q, "name", t); put_s(q, "type", "reject"); }
        if (!fl) { cJSON_AddItemToArray(p, q = cJSON_CreateObject()); put_s(q, "name", GROUP); put_s(q, "type", "reject"); }
    }
    nvia = rp_via(vcard);
    if (!fl) { cJSON_Delete(use); use = NULL; goto rules; }
    {   /* 节点出站: the nodes are reached by these cards, the first one connected */
        int any = 0;
        for (int i = 0; i < nvia; i++) any |= up_[card_of(vcard[i])];
        if (!any) nvia = 0;
    }

    p = cJSON_AddObjectToObject(o, "proxy-providers");
    for (int i = 0; i < C.nsub; i++) {
        char name[20];
        cJSON *x;
        snprintf(name, sizeof name, "sub%d", i + 1);
        cJSON_AddItemToArray(use, cJSON_CreateString(name));
        x = cJSON_AddObjectToObject(p, name);
        if (C.sub[i].url[0]) {
            cJSON *h = cJSON_CreateObject();
            put_s(x, "type", "http"); put_s(x, "url", C.sub[i].url); put_s(x, "proxy", "DIRECT"); put_n(x, "interval", 43200);
            { unsigned long v = 5381; for (const char *c = C.sub[i].url; *c; c++) v = v * 33 + (unsigned char)*c; snprintf(t, sizeof t, "./providers/%08lx.yaml", v & 0xffffffffUL); }
            put_s(x, "path", t);
            cJSON_AddItemToObject(h, "User-Agent", LIST("clash.meta"));
            cJSON_AddItemToObject(x, "header", h);
        } else { put_s(x, "type", "file"); put_s(x, "path", "./providers/own.txt"); }
        if (nvia) { cJSON *ov = cJSON_AddObjectToObject(x, "override"); put_s(ov, "dialer-proxy", OUT); }
        x = cJSON_AddObjectToObject(x, "health-check"); put_b(x, "enable", 1); put_s(x, "url", probe_url()); put_n(x, "interval", 300); put_b(x, "lazy", 1);
    }
    groups = p = cJSON_AddArrayToObject(o, "proxy-groups");
    if (nvia) {
        cJSON *a;
        cJSON_AddItemToArray(p, q = cJSON_CreateObject());
        put_s(q, "name", OUT); put_s(q, "type", "fallback"); a = cJSON_AddArrayToObject(q, "proxies");
        for (int i = 0; i < nvia; i++) if (up_[card_of(vcard[i])]) { snprintf(t, sizeof t, "走%s", vcard[i]); cJSON_AddItemToArray(a, cJSON_CreateString(t)); }
        put_s(q, "url", probe_url()); put_n(q, "interval", 120); put_b(q, "lazy", 0);
    }
    cJSON_AddItemToArray(p, q = cJSON_CreateObject());
    put_s(q, "name", GROUP); put_s(q, "type", "select"); cJSON_AddItemToObject(q, "proxies", LIST(AUTO)); cJSON_AddItemToObject(q, "use", cJSON_Duplicate(use, 1)); put_s(q, "exclude-filter", "剩余|到期|过期|官网|套餐|重置|订阅|网址|客服");
    for (char *w = g_pinned; *w; ) {    /* one group of its own for each device kept on a node */
        char ip[16], gname[40];
        int k = 0;
        if (sscanf(w, "%15[^=]=%39s%n", ip, gname, &k) != 2 || !k) break;
        cJSON_AddItemToArray(p, q = cJSON_CreateObject());
        put_s(q, "name", gname); put_s(q, "type", "select"); cJSON_AddItemToObject(q, "proxies", LIST(GROUP)); cJSON_AddItemToObject(q, "use", cJSON_Duplicate(use, 1));
        w += k; while (*w == ' ') w++;
    }
    cJSON_AddItemToArray(p, q = cJSON_CreateObject());
    put_s(q, "name", AUTO); put_s(q, "type", "url-test"); cJSON_AddItemToObject(q, "use", cJSON_Duplicate(use, 1)); put_s(q, "url", probe_url()); put_n(q, "interval", 300); put_n(q, "tolerance", 50); put_b(q, "lazy", 1); put_s(q, "exclude-filter", "剩余|到期|过期|官网|套餐|重置|订阅|网址|客服");

rules:
    rp = cJSON_AddObjectToObject(o, "rule-providers");
    r = cJSON_AddArrayToObject(o, "rules");
#define RULE(x) cJSON_AddItemToArray(r, cJSON_CreateString(x))
    RULE("DOMAIN-SUFFIX,lan,DIRECT"); RULE("DOMAIN-SUFFIX,local,DIRECT");
    RULE("IP-CIDR,10.0.0.0/8,DIRECT,no-resolve"); RULE("IP-CIDR,172.16.0.0/12,DIRECT,no-resolve"); RULE("IP-CIDR,192.168.0.0/16,DIRECT,no-resolve"); RULE("IP-CIDR,127.0.0.0/8,REJECT,no-resolve"); RULE("IP-CIDR,0.0.0.0/8,REJECT,no-resolve");
    if (rpm) {                          /* the devices kept on a node, then the user's own rules */
        if (fl && !strcmp(C.mode, "global")) { RULE("MATCH," GROUP); goto written; }
        for (char *w = fl || strict ? g_pinned : ""; *w; ) {
            char ip[16], g[40], line[80];
            int k = 0;
            if (sscanf(w, "%15[^=]=%39s%n", ip, g, &k) != 2 || !k) break;
            snprintf(line, sizeof line, "SRC-IP-CIDR,%s/32,%s", ip, fl ? g : "REJECT");
            RULE(line);
            w += k; while (*w == ' ') w++;
        }
        {
            rp_ctx_t x = { { up_[0], up_[1], up_[2] }, fl, use, probe_url(), leased };
            if (!groups) groups = cJSON_AddArrayToObject(o, "proxy-groups");
            rp_emit(&x, dns, groups, rp, r);
        }
        goto written;
    }
    if (!fl) RULE("MATCH,DIRECT");
    else {                              /* the proxy alone: China as usual, a device on a node by it, the rest by the nodes */
        snprintf(path, sizeof path, "%s/rules/geosite-cn.mrs", g_dir);
        if (!strcmp(C.mode, "rule") && !access(path, R_OK)) {
            rule_list(rp, "cn-name", "geosite-cn.mrs", "domain", GROUP);
            rule_list(rp, "cn-ip", "geoip-cn.mrs", "ipcidr", GROUP);
            RULE("RULE-SET,cn-name,DIRECT"); RULE("RULE-SET,cn-ip,DIRECT,no-resolve");
        }
        for (char *w = g_pinned; *w; ) {        /* "ip=group ip=group " */
            char ip[16], g[40], line[80];
            int k = 0;
            if (sscanf(w, "%15[^=]=%39s%n", ip, g, &k) != 2 || !k) break;
            snprintf(line, sizeof line, "SRC-IP-CIDR,%s/32,%s", ip, g);
            RULE(line);
            w += k; while (*w == ' ') w++;
        }
        RULE("MATCH," GROUP);
        RULE("MATCH,REJECT");           /* a node without UDP is passed over: without this line it would go out in the open */
    }
written:
#ifdef LINK_TEST
    if (getenv("PROXY_NS")) { cJSON_DeleteItemFromObject(dns, "nameserver"); cJSON_AddItemToObject(dns, "nameserver", LIST(getenv("PROXY_NS"))); }      /* the lab's own name server */
#endif
    cJSON_Delete(use);
    snprintf(path, sizeof path, "%s/config.yaml", g_dir);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    b = cJSON_Print(o);
    cJSON_Delete(o);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) { size_t n = b ? strlen(b) : 0; ok = n && write(fd, b, n) == (ssize_t)n; close(fd); ok = ok && !rename(tmp, path); }
    if (b) { explicit_bzero(b, strlen(b)); free(b); }
    return ok ? 0 : -1;
}

static int alive(void)
{
    char p[40], x[280];
    ssize_t n;
    if (g_pid <= 0 || kill(g_pid, 0)) return 0;
    snprintf(p, sizeof p, "/proc/%d/exe", (int)g_pid);
    n = readlink(p, x, sizeof x - 1);
    if (n <= 0) return 0;
    x[n] = 0;
    return strstr(x, "/mihomo") != NULL;
}
static void pid_keep(void) { char p[260]; FILE *f; snprintf(p, sizeof p, "%s/mihomo.pid", g_dir); if ((f = fopen(p, "we"))) { fprintf(f, "%d\n", (int)g_pid); fclose(f); } }
static void end_it(void)
{
    if (alive()) {
        kill(g_pid, SIGTERM);
        for (int i = 0; i < 50 && alive(); i++) { nap(100); (void)waitpid(g_pid, NULL, WNOHANG); }
        if (alive()) kill(g_pid, SIGKILL);
    }
    if (g_pid > 0) (void)waitpid(g_pid, NULL, WNOHANG);
    g_pid = 0;
    pid_keep();
}

static int say_err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int say_err(const char *fmt, ...)
{
    char t[200];
    va_list a;
    va_start(a, fmt);
    vsnprintf(t, sizeof t, fmt, a);
    va_end(a);
    pthread_mutex_lock(&mu);
    cut(V.jerr, sizeof V.jerr, t);
    cut(V.err, sizeof V.err, t);
    pthread_mutex_unlock(&mu);
    return -1;
}

static int run_it(void)                 /* started and answering: 0 */
{
    char bin[260], cfg[260], *out;
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    struct rlimit lim;
    int e, code = 0;

    snprintf(bin, sizeof bin, "%s/mihomo", g_dir);
    snprintf(cfg, sizeof cfg, "%s/config.yaml", g_dir);
    {
        char *argv[] = { bin, "-t", "-d", g_dir, "-f", cfg, NULL };
        out = malloc(8192);
        if (!out) return -1;
        if (run_read(argv, out, 8192, 60) < 0) {                /* its last line says what is wrong */
            char *m = strstr(out, "msg=\""), *l = NULL;
            while (m) { l = m + 5; m = strstr(l, "msg=\""); }
            if (l) l[strcspn(l, "\"\n")] = 0;
            e = say_err("设置校验失败%s%.120s", l && *l ? "：" : "", l ? l : "");
            free(out);
            return e;
        }
        free(out);
    }
    if (fence()) life_note("防火墙无法隔离分流程序，局域网设备可能绕过登录");
    if (!getrlimit(RLIMIT_NOFILE, &lim) && lim.rlim_cur < 65536) { lim.rlim_cur = lim.rlim_max < 65536 ? lim.rlim_max : 65536; setrlimit(RLIMIT_NOFILE, &lim); }
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/tmp/topflow-mihomo.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID);
    setenv("GOMEMLIMIT", "300MiB", 1);
    {   /* the group is this thread's only, for as long as it takes: libc would change it for all of them */
        char *argv[] = { bin, "-d", g_dir, "-f", cfg, NULL };
        gid_t me = getgid();
        long g = syscall(SYS_setresgid, SELF_GID, SELF_GID, -1);
        e = posix_spawn(&g_pid, bin, &fa, &at, argv, environ);
        if (!g) (void)syscall(SYS_setresgid, me, me, -1);
    }
    posix_spawnattr_destroy(&at);
    posix_spawn_file_actions_destroy(&fa);
    if (e) { g_pid = 0; return say_err("mihomo 启动失败（%d）", e); }
    pid_keep();
    for (int i = 0; i < 120; i++) {     /* a subscription is fetched first when there is none on disk yet */
        char *b;
        nap(500);
        if (waitpid(g_pid, NULL, WNOHANG) == g_pid || !alive()) { g_pid = 0; return say_err("mihomo 启动后立即退出，日志见 /tmp/topflow-mihomo.log"); }
        b = api("GET", "/version", NULL, 2000, &code);
        if (code == 200 && b) { cJSON *o = cJSON_Parse(b); pthread_mutex_lock(&mu); cut(V.version, sizeof V.version, s_of(o, "version")); pthread_mutex_unlock(&mu); cJSON_Delete(o); free(b); return 0; }
        free(b);
    }
    return say_err("mihomo 无响应");
}

static void look(void)                  /* nodes, delays, which one is in use */
{
    static node_t N[NODES];
    char *b = api("GET", "/proxies", NULL, 5000, NULL), *b2 = api("GET", "/providers/proxies", NULL, 5000, NULL), chosen[96] = "", now[96] = "", out[8] = "";
    cJSON *o = b ? cJSON_Parse(b) : NULL, *o2 = b2 ? cJSON_Parse(b2) : NULL, *all = cJSON_GetObjectItem(o, "proxies"), *g = cJSON_GetObjectItem(all, GROUP), *prov = cJSON_GetObjectItem(o2, "providers"), *q;
    int n = 0, count[SUBS] = { 0 }, subs;
    free(b);
    free(b2);
    pthread_mutex_lock(&mu); subs = C.nsub; pthread_mutex_unlock(&mu);
    for (int i = 0; i < subs; i++) { char k[20]; snprintf(k, sizeof k, "sub%d", i + 1); count[i] = cJSON_GetArraySize(cJSON_GetObjectItem(cJSON_GetObjectItem(prov, k), "proxies")); }
    if (g) {
        cut(chosen, sizeof chosen, s_of(g, "now"));
        for (int l = 0; l < 3; l++) { char w[16]; snprintf(w, sizeof w, "走%s", CARD[l]); if (!strcmp(s_of(cJSON_GetObjectItem(all, OUT), "now"), w)) snprintf(out, sizeof out, "%s", CARD[l]); }
        cut(now, sizeof now, !strcmp(chosen, AUTO) ? s_of(cJSON_GetObjectItem(all, AUTO), "now") : chosen);
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(g, "all")) {          /* what the group holds; the details are with the subscription */
            cJSON *p = NULL, *h, *x;
            if (!cJSON_IsString(q) || !strcmp(q->valuestring, AUTO) || !strcmp(q->valuestring, "COMPATIBLE") || strlen(q->valuestring) >= sizeof N[0].name || n == NODES) continue;
            for (int i = 0; i < subs && !p; i++) {
                char k[20];
                snprintf(k, sizeof k, "sub%d", i + 1);
                cJSON_ArrayForEach(x, cJSON_GetObjectItem(cJSON_GetObjectItem(prov, k), "proxies")) if (!strcmp(s_of(x, "name"), q->valuestring)) { p = x; break; }
            }
            if (!p) continue;
            snprintf(N[n].name, sizeof N[0].name, "%s", q->valuestring);
            cut(N[n].type, sizeof N[0].type, s_of(p, "type"));
            h = cJSON_GetObjectItem(p, "history");
            h = cJSON_GetArrayItem(h, cJSON_GetArraySize(h) - 1);
            N[n].ms = h ? js_int(cJSON_GetObjectItem(h, "delay")) : -1;     /* 0 no answer, -1 not measured */
            n++;
        }
        for (char *w = g_pinned; *w; ) {
            char ip[16], gname[40], want[96] = "";
            int k = 0;
            if (sscanf(w, "%15[^=]=%39s%n", ip, gname, &k) != 2 || !k) break;
            w += k; while (*w == ' ') w++;
            pthread_mutex_lock(&mu);
            for (int i = 0; i < C.npin; i++) { char mine[40]; snprintf(mine, sizeof mine, "设备-%.2s%.2s%.2s", C.pin[i].mac + 9, C.pin[i].mac + 12, C.pin[i].mac + 15); if (!strcmp(mine, gname)) snprintf(want, sizeof want, "%s", C.pin[i].node); }
            pthread_mutex_unlock(&mu);
            if (want[0] && strcmp(s_of(cJSON_GetObjectItem(all, gname), "now"), want)) {
                char path[160], e[120], body[300], *pb;
                cJSON *x = cJSON_CreateObject();
                int ok = 0;
                for (int i = 0; i < n; i++) ok |= !strcmp(N[i].name, want);
                if (!ok) { cJSON_Delete(x); continue; }   /* gone from the subscription: the device follows the main choice */
                cJSON_AddStringToObject(x, "name", want);
                pb = cJSON_PrintUnformatted(x); cJSON_Delete(x);
                snprintf(body, sizeof body, "%s", pb ? pb : "{}"); free(pb);
                enc(e, sizeof e, gname);
                snprintf(path, sizeof path, "/proxies/%s", e);
                free(api("PUT", path, body, 5000, NULL));
            }
        }
        pthread_mutex_lock(&mu);
        memcpy(V.node, N, sizeof N);
        V.nodes = n;
        snprintf(V.chosen, sizeof V.chosen, "%s", chosen);
        snprintf(V.now, sizeof V.now, "%s", now);
        snprintf(V.out, sizeof V.out, "%s", out);
        if (subs == C.nsub) for (int i = 0; i < subs; i++) C.sub[i].count = count[i];
        pthread_mutex_unlock(&mu);
    }
    cJSON_Delete(o);
    cJSON_Delete(o2);
    b = api("GET", "/connections", NULL, 5000, NULL);
    if (b && b[0]) {
        static double u0, d0;
        static long at;
        long t = up();
        double u, d;
        o = cJSON_Parse(b);
        u = cJSON_GetNumberValue(cJSON_GetObjectItem(o, "uploadTotal")); d = cJSON_GetNumberValue(cJSON_GetObjectItem(o, "downloadTotal"));
        pthread_mutex_lock(&mu);
        V.conns = cJSON_GetArraySize(cJSON_GetObjectItem(o, "connections"));
        if (at && t > at && u >= u0 && d >= d0) { V.up = (u - u0) / (double)(t - at); V.down = (d - d0) / (double)(t - at); }
        if (t > at) { u0 = u; d0 = d; at = t; }
        pthread_mutex_unlock(&mu);
        cJSON_Delete(o);
    }
    free(b);
}

static void watch(void);
static void state(int s) { pthread_mutex_lock(&mu); V.state = s; if (s == Z_ON) { V.err[0] = 0; V.since = time(NULL); } pthread_mutex_unlock(&mu); }

static int lan_ip(void)
{
    char r[2048], *p;
    if (sh(r, sizeof r, "ip -4 addr show dev %s", LAN) || !(p = strstr(r, "inet "))) return -1;
    pthread_mutex_lock(&mu);
    snprintf(V.lan, sizeof V.lan, "%.*s", (int)strspn(p + 5, "0123456789."), p + 5);
    pthread_mutex_unlock(&mu);
    return V.lan[0] ? 0 : -1;
}

static void picks(void)                 /* the choices made by hand in the groups: mihomo forgets one while its card is away */
{
    char g[64], n[120], e[200], p[230], *b;
    for (int i = 0, r; (r = rp_pick(i, g, sizeof g, n, sizeof n)) != -2; i++) {
        cJSON *x;
        if (r) continue;
        x = cJSON_CreateObject();
        put_s(x, "name", n);
        b = cJSON_PrintUnformatted(x);
        cJSON_Delete(x);
        enc(e, sizeof e, g);
        snprintf(p, sizeof p, "/proxies/%s", e);
        free(api("PUT", p, b ? b : "{}", 3000, NULL));
        free(b);
    }
}
static int go(void)                     /* off -> on */
{
    char p[260];
    snprintf(p, sizeof p, "%s/mihomo", g_dir);
    if (access(p, X_OK)) return say_err("未安装 mihomo");
    if (C.on && !C.nsub) return say_err("暂无节点，请先填写订阅链接");
    if (lan_ip()) return say_err("无法读取设备局域网地址");
    if (shut()) (void)wire();
    tell("正在启动 mihomo");
    if (configure()) return say_err("设置写入失败");
    if (run_it()) return -1;
    picks();
    if (full()) {
        tell("正在载入节点");
        for (int i = 0; i < 40 && alive(); i++) { look(); if (V.nodes) break; nap(500); }
        if (!V.nodes) { end_it(); return say_err("未读取到节点，订阅可能已过期或无法连接"); }
    }
    tell("正在接管流量");
    for (int i = 0; i < 20; i++) { char r[64]; snprintf(r, sizeof r, "/sys/class/net/" TUN); if (!access(r, F_OK)) break; nap(200); }
    if (!shut()) unwire();              /* shut: not open for a moment either */
    if (wire()) { if (!shut()) { unwire(); forget_flows(); } end_it(); return say_err("打开失败：防火墙或路由拒绝设置"); }
    state(Z_ON);
    return 0;
}
static void off(void) { end_it(); unwire(); forget_flows(); pthread_mutex_lock(&mu); V.state = Z_OFF; V.nodes = V.conns = 0; V.up = V.down = 0; V.now[0] = V.chosen[0] = V.out[0] = 0; V.dead = 0; pthread_mutex_unlock(&mu); }

static void give_up(void)               /* could not start. 严格模式: the way stays shut and watch() goes on trying */
{
    if (!(C.strict && rp_on())) { off(); return; }
    end_it();
    (void)wire(); forget_flows();
    state(Z_DOWN);
}

static void cut_all(void) { free(api("DELETE", "/connections", NULL, 5000, NULL)); }      /* what is open stays on the card it began on; the apps connect again, by the new way */
static void cut_nodes(void)             /* open connections stay on the card they began on: end those that go by a node, they come back by the new one */
{
    char *b = api("GET", "/connections", NULL, 5000, NULL), p[120], e[90];
    cJSON *o = b ? cJSON_Parse(b) : NULL, *c;
    free(b);
    cJSON_ArrayForEach(c, cJSON_GetObjectItem(o, "connections")) {
        cJSON *w = cJSON_GetArrayItem(cJSON_GetObjectItem(c, "chains"), 0);         /* the first one is what it really left by */
        const char *by = cJSON_IsString(w) ? w->valuestring : "DIRECT", *id = s_of(c, "id");
        if (!id[0] || !strcmp(by, "DIRECT") || !strncmp(by, "REJECT", 6) || !strncmp(by, "走", strlen("走"))) continue;
        enc(e, sizeof e, id);
        snprintf(p, sizeof p, "/connections/%s", e);
        free(api("DELETE", p, NULL, 3000, NULL));
    }
    cJSON_Delete(o);
}
static int reload(void)                 /* new settings for the running program */
{
    char body[320], *b;
    int code = 0;
    if (configure()) return say_err("设置写入失败");
    if (!alive()) return 0;
    snprintf(body, sizeof body, "{\"path\":\"%s/config.yaml\"}", g_dir);
    b = api("PUT", "/configs?force=true", body, 60000, &code);
    free(b);
    if (code < 200 || code > 299) return say_err("mihomo 拒绝新设置");
    picks();
    for (int i = 0; i < 10 && access("/sys/class/net/" TUN, F_OK); i++) nap(200);
    (void)wire();
    look();
    return 0;
}

/* ------------------------------------------------ how the way out looks from outside */

int proxy_door(int node, char *out, size_t cap)          /* mihomo's own door on this device: by the rules, or by the nodes. 0 it is open */
{
    int ok;
    pthread_mutex_lock(&mu); ok = V.state == Z_ON && (!node || full()); pthread_mutex_unlock(&mu);
    if (ok) snprintf(out, cap, "http://127.0.0.1:%d", MIXED + (node ? 1 : 0)); else if (cap) out[0] = 0;
    return ok ? 0 : -1;
}
static cJSON *fetch(const char *url, int through)       /* as a device at home would get it, or past the proxy */
{
    char px[40], *b = malloc(32768);
#ifdef LINK_TEST
    char alt[400];
#endif
    const char *c = tool("curl");
    cJSON *o;
    char *argv[] = { (char *)c, "-q", "-s", "-L", "--max-redirs", "3", "--connect-timeout", "6", "--max-time", "12", "-A", "curl/8", "--noproxy", through ? "" : "*", "-x", px, (char *)url, NULL };
#ifdef LINK_TEST
    if (getenv("PROXY_FAKE_WEB") && strstr(url, "://")) { snprintf(alt, sizeof alt, "%s/%s", getenv("PROXY_FAKE_WEB"), strstr(url, "://") + 3); argv[16] = alt; }
#endif
    snprintf(px, sizeof px, "http://127.0.0.1:%d", MIXED);
    if (!through) { argv[14] = argv[16]; argv[15] = NULL; }
    if (!b || !c) { free(b); return NULL; }
    o = run_read(argv, b, 32768, 16) > 0 ? cJSON_Parse(b) : NULL;
    free(b);
    return o;
}
static void item(const char *k, int l, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void item(const char *k, int l, const char *fmt, ...)
{
    char t[300];
    va_list a;
    va_start(a, fmt);
    vsnprintf(t, sizeof t, fmt, a);
    va_end(a);
    pthread_mutex_lock(&mu);
    if (V.items < ITEMS) { snprintf(V.item[V.items].k, sizeof V.item[0].k, "%s", k); cut(V.item[V.items].v, sizeof V.item[0].v, t); V.item[V.items++].l = l; }
    pthread_mutex_unlock(&mu);
}
typedef struct { char url[200]; int through; cJSON *r; } ask_t;
static void *ask_one(void *p) { ask_t *q = p; q->r = fetch(q->url, q->through); return NULL; }
static void ask_all(ask_t *q, int n)                    /* at the same time: one that does not answer costs 12 s once, not each */
{
    pthread_t t[4];
    int ok[4];
    for (int i = 0; i < n; i++) ok[i] = !pthread_create(&t[i], NULL, ask_one, &q[i]);
    for (int i = 0; i < n; i++) if (ok[i]) pthread_join(t[i], NULL); else ask_one(&q[i]);
}

static int check(void)
{
    int px = V.state == Z_ON, flagged, hosting, leaks, lib = 0;
    cJSON *a, *b, *c, *d, *p, *n;
    ask_t q1[2] = { { "https://api.ipapi.is/", px, NULL }, { "http://ip-api.com/json/?fields=status,country,countryCode,city,isp,org,as,mobile,proxy,hosting,query", px, NULL } }, q2[4];
    char ip[48] = "", cc[8] = "", r[8192];
    const char *score;
    ipscore_t s;

    pthread_mutex_lock(&mu); V.items = 0; V.checked = 0; pthread_mutex_unlock(&mu);
    tell("正在查询出口地址");
    if (!tool("curl")) return say_err("设备缺少 curl，无法查询");
    ask_all(q1, 2); a = q1[0].r; b = q1[1].r;
    if (!s_of(a, "ip")[0]) { cJSON_Delete(a); a = NULL; }          /* an error message is not an answer */
    if (!s_of(b, "query")[0]) { cJSON_Delete(b); b = NULL; }
    if (!a && !b) return say_err(px ? "无法通过代理获取出口，节点可能无法连接" : "无法获取出口，可能未联网");
    cut(ip, sizeof ip, a ? s_of(a, "ip") : s_of(b, "query"));
    if (strspn(ip, "0123456789abcdefABCDEF.:") != strlen(ip)) { cJSON_Delete(a); cJSON_Delete(b); return say_err("出口地址无效，请稍后再试"); }
    tell("正在查询其他数据库和 DNS");
    memset(q2, 0, sizeof q2);
    snprintf(q2[0].url, sizeof q2[0].url, "https://proxycheck.io/v2/%s?vpn=3&asn=1&risk=1", ip); snprintf(q2[1].url, sizeof q2[1].url, "https://ipwho.is/%s", ip);
    snprintf(q2[2].url, sizeof q2[2].url, "http://edns.ip-api.com/json"); snprintf(q2[3].url, sizeof q2[3].url, "https://ipinfo.io/json");
    q2[0].through = q2[1].through = q2[2].through = px;
    ask_all(q2, px ? 4 : 3);
    p = cJSON_GetObjectItem(q2[0].r, ip); c = q2[1].r; d = q2[2].r;
    if (c && cJSON_IsFalse(cJSON_GetObjectItem(c, "success"))) c = NULL;
    s = ip_score(a, b, p); lib = !!a + !!b + !!p + !!c;
    item("可信分", s.score >= 75 ? 0 : s.score >= 50 ? 1 : 2, "%d 分，%s，%d 个数据库有结果", s.score, ip_word(s.score), lib);
    { cJSON *l = cJSON_GetObjectItem(a, "location"); const char *ct = s_of(l, "city")[0] ? s_of(l, "city") : s_of(b, "city")[0] ? s_of(b, "city") : s_of(c, "city");
      cut(cc, sizeof cc, s_of(l, "country_code")[0] ? s_of(l, "country_code") : s_of(b, "countryCode")); item("出口", 3, "%s  %s %s", ip, cc, ct); }
    hosting = !s.mobile && (s.dc || !strcmp(s_of(cJSON_GetObjectItem(a, "company"), "type"), "hosting"));
    flagged = s.vpn + s.proxy + s.tor;
    item("类型", hosting ? 1 : 0, "%s，%s", hosting ? "机房" : s.mobile ? "移动网络" : "住宅或企业宽带", s_of(cJSON_GetObjectItem(a, "company"), "name")[0] ? s_of(cJSON_GetObjectItem(a, "company"), "name") : s_of(b, "isp"));
    {   /* how many of the libraries say proxy, VPN or Tor */
        int k = (s_of(p, "type")[0] && (!strcmp(s_of(p, "type"), "VPN") || !strcmp(s_of(p, "type"), "TOR"))) || is_yes(p, "vpn") || is_yes(p, "proxy");
        k += is_yes(b, "proxy"); k += is_yes(a, "is_vpn") || is_yes(a, "is_proxy") || is_yes(a, "is_tor");
        if (s.tor) item("代理标记", 2, "标记为 Tor");
        else if (flagged) item("代理标记", k > 1 ? 2 : 1, "%d 个数据库标记为代理或 VPN", k);
        else item("代理标记", 0, "未标记");
    }
    score = s_of(cJSON_GetObjectItem(a, "company"), "abuser_score");
    if (a) item("滥用记录", s.abuser ? 2 : strstr(score, "High") ? 1 : 0, "%s%s%s", s.abuser ? "有记录" : strstr(score, "High") ? "同网段较多" : "无", score[0] ? "，网段评分 " : "", score);
    if (a && b && strcmp(s_of(cJSON_GetObjectItem(a, "location"), "country_code"), s_of(b, "countryCode"))) item("归属地", 1, "两个数据库结果不同：%s、%s", s_of(cJSON_GetObjectItem(a, "location"), "country_code"), s_of(b, "countryCode"));

    leaks = V.items;
    n = cJSON_GetObjectItem(d, "dns");
    if (n) item("DNS", 3, "%s（%s）", s_of(n, "geo"), s_of(n, "ip"));
    else item("DNS", 1, "未查询到");
    if (px) {
        cJSON *e = q2[3].r;
        int same = e && ip[0] && !strcmp(s_of(e, "ip"), ip);
        if (sh(r, sizeof r, "iptables -t nat -S TFPROXY")) r[0] = 0;
        item("DNS 泄露", strstr(r, "--to-ports " DNS_PORT) ? 0 : 2, "%s", strstr(r, "--to-ports " DNS_PORT) ? "无，全部由代理解析" : "存在泄露，查询发送至运营商");
        item("代理生效", same ? 2 : e ? 0 : 1, "%s", same ? "未生效，出口与直连相同" : e ? "已生效，出口与直连不同" : "未获取到直连出口，无法比较");
    }
    if (sh(r, sizeof r, "ip -6 addr show dev %s scope global", LAN)) r[0] = 0;
    {
        int has = strstr(r, "inet6 ") != NULL, shut;
        if (sh(r, sizeof r, "ip -6 rule show")) r[0] = 0;
        shut = strstr(r, "90:") && strstr(r, "unreachable");
        if (!has) item("IPv6", 0, "局域网设备无 IPv6，不会绕过");
        else if (px) item("IPv6", shut ? 0 : 2, "%s", shut ? "已拦截，不会绕过代理" : "未拦截，将绕过代理");
        else item("IPv6", 3, "有，直接经运营商");
    }
    cJSON_Delete(a); cJSON_Delete(b); for (int i = 0; i < 4; i++) cJSON_Delete(q2[i].r);
    pthread_mutex_lock(&mu);
    V.score = s.score; V.leak = 0; V.verdict = V.item[0].l;         /* the score, and worse when something goes round the proxy */
    for (int i = leaks; i < V.items; i++) if (V.item[i].l != 3) { if (V.item[i].l == 2) V.leak = 1; if (V.item[i].l > V.verdict) V.verdict = V.item[i].l; }
    V.checked = time(NULL);
    pthread_mutex_unlock(&mu);
    return 0;
}

/* ------------------------------------------------ the worker */

/* ------------------------------------------------ what each connection did, and why */

#define LOGS 240
typedef struct { time_t t; int udp, ok; char src[48], dst[160], key[200], chain[100], err[100]; } conn_t;
static conn_t L[LOGS];                  /* the newest connections, from mihomo's log */
static int g_ln, g_lat;
static pthread_mutex_t lmu = PTHREAD_MUTEX_INITIALIZER;
static struct { char url[200], rule[220], via[120], err[160]; int idx; time_t at; } T;     /* 网址测试 */

static void span(char *o, size_t cap, const char *a, const char *b) { size_t n = b && b > a ? (size_t)(b - a) : strlen(a); snprintf(o, cap, "%.*s", (int)(n < cap ? n : cap - 1), a); }
static void log_line(const char *p)     /* "[TCP] 192.168.0.101:5123 --> www.google.com:443 match DomainSuffix(google.com) using 国外[走5G]" */
{
    conn_t c;
    const char *arrow, *m;
    memset(&c, 0, sizeof c);
    c.t = time(NULL);
    if (!strncmp(p, "[TCP] ", 6)) c.udp = 0; else if (!strncmp(p, "[UDP] ", 6)) c.udp = 1; else return;
    p += 6;
    if (!(arrow = strstr(p, " --> "))) return;
    if (!strncmp(p, "dial ", 5)) {      /* "dial 国外 (match DomainSuffix/example.com) 127.0.0.1:52558 --> www.example.com:443 error: ..." */
        const char *close = NULL, *e;
        if (!(m = strstr(p, " (match ")) || m > arrow) return;
        for (const char *k = m; k < arrow; k++) if (k[0] == ')' && k[1] == ' ') close = k;
        if (!close) return;
        span(c.chain, sizeof c.chain, p + 5, m);
        {
            char r[200], *sl;
            span(r, sizeof r, m + 8, close);
            if ((sl = strchr(r, '/'))) { *sl = 0; snprintf(c.key, sizeof c.key, "%s(%s)", r, sl + 1); } else snprintf(c.key, sizeof c.key, "%s", r);
        }
        span(c.src, sizeof c.src, close + 2, arrow);
        e = strstr(arrow, " error: ");
        span(c.dst, sizeof c.dst, arrow + 5, e);
        if (e) span(c.err, sizeof c.err, e + 8, NULL);
    } else {
        const char *u, *dm = strstr(arrow, " doesn't match any rule using ");
        span(c.src, sizeof c.src, p, arrow);
        if ((m = strstr(arrow, " match ")) && (u = strstr(m, " using "))) { span(c.dst, sizeof c.dst, arrow + 5, m); span(c.key, sizeof c.key, m + 7, u); span(c.chain, sizeof c.chain, u + 7, NULL); }
        else if (dm) { span(c.dst, sizeof c.dst, arrow + 5, dm); span(c.chain, sizeof c.chain, dm + strlen(" doesn't match any rule using "), NULL); }
        else return;
        c.ok = 1;
    }
    { char *sp = strchr(c.src, ' '); size_t kl = strlen(c.key); if (sp) *sp = 0; if (kl > 2 && !strcmp(c.key + kl - 2, "()")) c.key[kl - 2] = 0; }
    pthread_mutex_lock(&lmu);
    L[g_lat] = c; g_lat = (g_lat + 1) % LOGS; if (g_ln < LOGS) g_ln++;
    pthread_mutex_unlock(&lmu);
}
static void *logs(void *x)              /* mihomo's log, read as it comes */
{
    (void)x;
    for (;;) {
        char req[200], sec[40], buf[8192];
        int fd, n = 0;
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)API), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
        struct timeval tv = { 5, 0 };
        if (!rp_on() || V.state != Z_ON) { nap(2000); continue; }
        pthread_mutex_lock(&mu); snprintf(sec, sizeof sec, "%s", C.secret); pthread_mutex_unlock(&mu);
        if ((fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)) < 0) { nap(2000); continue; }
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        snprintf(req, sizeof req, "GET /logs?level=info HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer %s\r\nConnection: close\r\n\r\n", sec);
        if (connect(fd, (struct sockaddr *)&a, sizeof a) || send(fd, req, strlen(req), MSG_NOSIGNAL) < 0) { close(fd); nap(2000); continue; }
        for (;;) {
            ssize_t k = recv(fd, buf + n, sizeof buf - 1 - (size_t)n, 0);
            char *l, *e;
            if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) { if (!rp_on() || V.state != Z_ON) break; continue; }
            if (k <= 0) break;
            n += (int)k; buf[n] = 0;
            for (l = buf; (e = strchr(l, '\n')); l = e + 1) {
                *e = 0;
                if (*l == '{') { cJSON *o = cJSON_Parse(l); if (o) { log_line(s_of(o, "payload")); cJSON_Delete(o); } }
            }
            n = (int)strlen(l); memmove(buf, l, (size_t)n + 1);
            if (n > (int)sizeof buf - 200) n = 0;
        }
        close(fd);
        nap(1000);
    }
    return NULL;
}
static void way_text(const char *chain, char *o, size_t cap)   /* "AI[走4G1]" -> "AI → 4G1" */
{
    char a[100], b[100] = "", *br;
    snprintf(a, sizeof a, "%s", chain);
    if ((br = strchr(a, '[')) && a[strlen(a) - 1] == ']') { a[strlen(a) - 1] = 0; snprintf(b, sizeof b, "%s", br + 1); *br = 0; }
#define NICE(s) (!strncmp(s, "走", strlen("走")) ? s + strlen("走") : !strcmp(s, "DIRECT") ? "默认" : !strcmp(s, "REJECT") ? "拒绝" : s)
    if (b[0]) snprintf(o, cap, "%s → %s", NICE(a), NICE(b)); else snprintf(o, cap, "%s", NICE(a));
#undef NICE
}
static void rule_text(const char *key, char *o, size_t cap, int *idx)
{
    char t[260];
    int i = key[0] ? rp_rule_of(key, t, sizeof t) : -1;
    if (idx) *idx = i;
    if (i >= 0) snprintf(o, cap, "第 %d 条：%s", i + 1, strcmp(t, "FINAL") ? t : "其余流量");
    else if (!key[0]) snprintf(o, cap, "未命中规则");
    else if (!strncmp(key, "IPCIDR(10.", 10) || !strncmp(key, "IPCIDR(172.16.", 14) || !strncmp(key, "IPCIDR(192.168.", 15) || !strncmp(key, "IPCIDR(127.", 11) || !strncmp(key, "DomainSuffix(lan)", 17) || !strncmp(key, "DomainSuffix(local)", 19)) snprintf(o, cap, "局域网");
    else if (!strncmp(key, "SrcIPCIDR(", 10)) snprintf(o, cap, "该设备固定使用一个节点");
    else snprintf(o, cap, "%s", key);
}
int proxy_rp_of(int port, char *rule, size_t rcap, char *via, size_t vcap)      /* a connection of our own, by its port: 0 found */
{
    char src[32];
    int r = -1;
    snprintf(src, sizeof src, "127.0.0.1:%d", port);
    pthread_mutex_lock(&lmu);
    for (int k = 0; k < g_ln && r; k++) { conn_t *c = &L[(g_lat - 1 - k + LOGS) % LOGS]; if (!strcmp(c->src, src)) { rule_text(c->key, rule, rcap, NULL); way_text(c->chain, via, vcap); r = 0; } }
    pthread_mutex_unlock(&lmu);
    return r;
}
static int rp_test(const char *arg)     /* "host:port": what would happen, by a connection that goes no further than its first step */
{
    char req[400], src[48], got[64], chain[100] = "";
    int fd, port = 0, found = 0;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)MIXED), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) }, me;
    socklen_t ml = sizeof me;
    struct timeval tv = { 8, 0 };
    if (V.state != Z_ON) return say_err("分流未运行");
    tell("正在测试");
    if ((fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)) < 0) return say_err("无法测试");
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) || getsockname(fd, (struct sockaddr *)&me, &ml)) { close(fd); return say_err("无法连接 mihomo"); }
    port = ntohs(me.sin_port);
    snprintf(src, sizeof src, "127.0.0.1:%d", port);
    snprintf(req, sizeof req, "CONNECT %s HTTP/1.1\r\nHost: %s\r\n\r\n", arg, arg);
    (void)!send(fd, req, strlen(req), MSG_NOSIGNAL);
    (void)!recv(fd, got, sizeof got - 1, 0);
    for (int i = 0; i < 40 && !found; i++) {
        pthread_mutex_lock(&lmu);
        for (int k = 0; k < g_ln && !found; k++) {
            conn_t *c = &L[(g_lat - 1 - k + LOGS) % LOGS];
            if (!strcmp(c->src, src)) {
                found = 1;
                pthread_mutex_lock(&mu);
                rule_text(c->key, T.rule, sizeof T.rule, &T.idx);
                way_text(c->chain, T.via, sizeof T.via);
                snprintf(T.err, sizeof T.err, "%s", c->err);
                snprintf(chain, sizeof chain, "%s", c->chain);
                pthread_mutex_unlock(&mu);
            }
        }
        pthread_mutex_unlock(&lmu);
        if (!found) nap(200);
    }
    close(fd);
    if (found && !strchr(chain, '[') && strcmp(chain, "DIRECT") && strcmp(chain, "REJECT") && strncmp(chain, "走", strlen("走"))) {    /* a group that could not connect: which way it took */
        char p[160], e[100], *b, w[200];
        cJSON *o;
        enc(e, sizeof e, chain); snprintf(p, sizeof p, "/proxies/%s", e);
        b = api("GET", p, NULL, 3000, NULL); o = b ? cJSON_Parse(b) : NULL; free(b);
        if (s_of(o, "now")[0]) { snprintf(w, sizeof w, "%s[%s]", chain, s_of(o, "now")); pthread_mutex_lock(&mu); way_text(w, T.via, sizeof T.via); pthread_mutex_unlock(&mu); }
        cJSON_Delete(o);
    }
    pthread_mutex_lock(&mu); T.at = time(NULL); if (!found) { T.rule[0] = T.via[0] = 0; T.idx = -1; snprintf(T.err, sizeof T.err, "等待结果超时，请重试"); } pthread_mutex_unlock(&mu);
    return 0;
}
static void hits_now(void)
{
    char *b = api("GET", "/rules", NULL, 5000, NULL);
    cJSON *o = b ? cJSON_Parse(b) : NULL;
    free(b);
    if (o) rp_hits(cJSON_GetObjectItem(o, "rules"));
    cJSON_Delete(o);
}

static int work(const char *what, const char *arg)
{
    if (!strcmp(what, "on")) {
        if (V.state == Z_ON) {          /* running for the rules only: now with the nodes */
            tell("正在载入节点");
            if (reload()) { pthread_mutex_lock(&mu); C.on = 0; save(); pthread_mutex_unlock(&mu); (void)reload(); return -1; }
            for (int i = 0; i < 40 && alive() && !V.nodes; i++) { nap(500); look(); }
            if (!V.nodes) { pthread_mutex_lock(&mu); C.on = 0; save(); pthread_mutex_unlock(&mu); (void)reload(); return say_err("未读取到节点，订阅可能已过期或无法连接"); }
            (void)wire(); life_note("代理已打开"); return 0;
        }
        state(Z_STARTING);
        if (go()) { give_up(); pthread_mutex_lock(&mu); C.on = 0; save(); pthread_mutex_unlock(&mu); if (V.state == Z_DOWN) { char e[200]; snprintf(e, sizeof e, "%s", V.jerr); (void)configure(); return say_err("%s", e); } if (want_run()) (void)work("rp", ""); return -1; }
        life_note("代理已打开"); return 0;
    }
    if (!strcmp(what, "off")) {
        tell("正在关闭");
        if (rp_on() && (V.state == Z_ON || V.state == Z_DOWN)) {    /* 分流 still wants it: without the nodes */
            pthread_mutex_lock(&mu); V.nodes = 0; V.now[0] = V.chosen[0] = V.out[0] = 0; V.dead = 0; pthread_mutex_unlock(&mu);
            if (V.state == Z_ON) (void)reload(); else (void)configure();
            (void)wire();
        } else off();
        life_note("代理已关闭"); return 0;
    }
    if (!strcmp(what, "rules")) {       /* the lists, now rather than at the day's turn */
        char *b = api("GET", "/providers/rules", NULL, 5000, NULL), p[160], e[120];
        cJSON *o = b ? cJSON_Parse(b) : NULL, *x;
        int bad = 0, n = 0;
        free(b);
        tell("正在更新分流名单");
        cJSON_ArrayForEach(x, cJSON_GetObjectItem(o, "providers")) {
            int code = 0;
            if (strcmp(s_of(x, "vehicleType"), "HTTP")) continue;
            enc(e, sizeof e, x->string);
            snprintf(p, sizeof p, "/providers/rules/%s", e);
            free(api("PUT", p, "{}", 90000, &code));
            bad |= code < 200 || code > 299; n++;
        }
        cJSON_Delete(o);
        if (!n) return say_err("分流未运行，无需更新");
        return bad ? say_err("部分名单下载失败，继续使用原名单") : 0;
    }
    if (!strcmp(what, "rp")) {          /* the rules changed: start, stop or new settings; what mihomo won't take is undone */
        if (rp_on() && V.state != Z_ON && V.state != Z_DOWN) { state(Z_STARTING); tell("正在启动分流"); if (go()) { char e[200]; snprintf(e, sizeof e, "%s", V.jerr); rp_undo(); give_up(); if (want_run() && !go()) return say_err("%s", e); if (want_run()) give_up(); return say_err("%s", e); } hits_now(); return 0; }
        if (!want_run() && V.state != Z_OFF) { tell("正在关闭分流"); off(); return 0; }
        if (V.state == Z_ON) {
            tell("正在应用设置");
            if (reload()) { char e[200]; snprintf(e, sizeof e, "%s", V.jerr); rp_undo(); (void)reload(); return say_err("mihomo 拒绝设置，已恢复原设置%s%.150s", e[0] ? "：" : "", e); }
            if (!strcmp(arg, "out")) cut_nodes(); else if (C.strict || !strcmp(arg, "ways")) cut_all();
            hits_now();
            return 0;
        }
        if (V.state == Z_DOWN) { (void)configure(); if (shut()) (void)wire(); }
        return 0;
    }
    if (!strcmp(what, "strict")) {      /* 严格模式 on or off */
        if (V.state == Z_DOWN) { (void)configure(); if (shut()) (void)wire(); else { unwire(); forget_flows(); } }
        if (V.state != Z_ON) return 0;
        tell("正在应用设置");
        if (reload()) { pthread_mutex_lock(&mu); C.strict = !C.strict; save(); pthread_mutex_unlock(&mu); rp_strict(C.strict); (void)reload(); return say_err("mihomo 拒绝设置，已恢复原设置"); }
        cut_all();
        return 0;
    }
    if (!strcmp(what, "rptest")) return rp_test(arg);
    if (!strcmp(what, "reload")) { if (V.state != Z_ON) return 0; tell("正在应用设置"); return reload(); }
    if (!strcmp(what, "wire")) { if (V.state == Z_ON) return wire() ? say_err("设备拒绝该设置") : 0; return 0; }
    if (!strcmp(what, "pick")) {
        char body[300], *b, p[120], e[60];
        cJSON *o = cJSON_CreateObject();
        int code = 0;
        cJSON_AddStringToObject(o, "name", arg);
        b = cJSON_PrintUnformatted(o);
        snprintf(body, sizeof body, "%s", b ? b : "{}");
        free(b);
        cJSON_Delete(o);
        enc(e, sizeof e, GROUP);
        snprintf(p, sizeof p, "/proxies/%s", e);
        free(api("PUT", p, body, 5000, &code));
        look();
        V.seen_fail = V.dead = 0;
        return code >= 200 && code <= 299 ? 0 : say_err("切换失败");
    }
    if (!strcmp(what, "test")) {
        char p[300], e[60], u[160];
        tell("正在测试延迟");
        enc(e, sizeof e, AUTO);
        enc(u, sizeof u, probe_url());
        snprintf(p, sizeof p, "/group/%s/delay?timeout=5000&url=%s", e, u);
        free(api("GET", p, NULL, 60000, NULL));
        look();
        return 0;
    }
    if (!strcmp(what, "update")) {
        int bad = 0;
        for (int i = 0; i < C.nsub; i++) { char p[60]; int code = 0; if (!C.sub[i].url[0]) continue; tell("正在更新订阅"); snprintf(p, sizeof p, "/providers/proxies/sub%d", i + 1); free(api("PUT", p, "{}", 60000, &code)); bad |= code < 200 || code > 299; }
        look();
        return bad ? say_err("部分订阅更新失败，继续使用原节点") : 0;
    }
    if (!strcmp(what, "check")) return check();
    if (!strcmp(what, "next")) {        /* the fastest node that is not the one in use; unmeasured ones in turn */
        char body[300], *b, p[120], e[60], cur[96];
        int best = -1, at = -1;
        cJSON *o;
        int code = 0;
        tell("正在切换节点");
        pthread_mutex_lock(&mu);
        snprintf(cur, sizeof cur, "%s", V.now);
        for (int i = 0; i < V.nodes; i++) {
            if (!strcmp(V.node[i].name, cur)) { at = i; continue; }
            if (V.node[i].ms > 0 && (best < 0 || V.node[i].ms < V.node[best].ms)) best = i;
        }
        if (best < 0 && V.nodes > 1) best = (at + 1) % V.nodes;
        if (best >= 0) snprintf(cur, sizeof cur, "%s", V.node[best].name);
        pthread_mutex_unlock(&mu);
        if (best < 0) return say_err("没有其他可切换的节点");
        o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "name", cur);
        b = cJSON_PrintUnformatted(o);
        snprintf(body, sizeof body, "%s", b ? b : "{}");
        free(b);
        cJSON_Delete(o);
        enc(e, sizeof e, GROUP);
        snprintf(p, sizeof p, "/proxies/%s", e);
        free(api("PUT", p, body, 5000, &code));
        look();
        V.seen_fail = V.dead = 0;
        if (code >= 200 && code <= 299) { life_note("已切换节点：%s", cur); return 0; }
        return say_err("切换失败");
    }
    return 0;
}

static void watch(void)
{
    static long again, probe;
    static int wait_s = 2;
    if (V.state != Z_ON && V.state != Z_DOWN) return;
    if (!alive()) {
        (void)waitpid(g_pid, NULL, WNOHANG);
        if (V.state == Z_ON) {
            state(Z_DOWN);
            again = up() + wait_s;
            life_note(C.on ? shut() ? "代理意外退出，已断网保护" : "代理意外退出，当前直连" : shut() ? "分流意外停止，已断网" : "分流程序意外退出，当前使用默认线路");
            if (!shut()) { unwire(); forget_flows(); }
        }
        if (shut()) (void)wire();       /* the way stays shut */
        if (up() < again) return;
        if (!run_it()) {
            for (int i = 0; i < 20 && access("/sys/class/net/" TUN, F_OK); i++) nap(200);
            if (!wire()) { state(Z_ON); life_note(C.on ? "代理已恢复" : "分流已恢复"); wait_s = 2; look(); return; }
        }
        if (wait_s < 60) wait_s *= 2;
        again = up() + wait_s;
        return;
    }
    (void)wire();
    {
        char now_[sizeof g_pinned] = "";
        pthread_mutex_lock(&mu);
        pins_now(now_, sizeof now_);
        pthread_mutex_unlock(&mu);
        if (strcmp(now_, g_pinned)) (void)reload();
    }
    {
        char c[sizeof g_cards];
        cards_now(c, sizeof c);
        if (strcmp(c, g_cards)) (void)reload();     /* a card came or went: the rules follow */
    }
    look();
    {
        static long hits_at;
        if (rp_on() && up() >= hits_at) { hits_at = up() + 15; hits_now(); }
    }
    if (up() >= probe && full()) {    /* does the chosen node answer? */
        char p[300], e[60], u[160], *b;
        int code = 0;
        probe = up() + 60;
        enc(e, sizeof e, GROUP);
        enc(u, sizeof u, probe_url());
        snprintf(p, sizeof p, "/proxies/%s/delay?timeout=6000&url=%s", e, u);
        b = api("GET", p, NULL, 9000, &code);
        free(b);
        if (code == 200) { if (V.dead) life_note("代理节点已恢复"); V.seen_fail = V.dead = 0; }
        else { probe = up() + 15; if (++V.seen_fail == 3 && !V.dead) { V.dead = 1; life_note("代理节点无法连接"); } }
    }
}

/* scripts/strict_guard.sh keeps home off the internet from the start of the system until this program has everything in
 * place. It is put into /etc only while 严格模式 has something to keep, and leaves with it. */
static const char *guard_file(const char *f, char *o, size_t cap)
{
    const char *etc = "/etc", *done = "/tmp/topflow-guard.done";
#ifdef LINK_TEST
    if (!(etc = getenv("GUARD_ETC"))) return NULL;
    done = getenv("GUARD_DONE") ? getenv("GUARD_DONE") : "/nowhere/done";
#endif
    if (f) snprintf(o, cap, "%s/%s", etc, f); else snprintf(o, cap, "%s", done);
    return o;
}
int proxy_guarded(void) { char p[280]; return guard_file("rc.d/S21topflow-guard", p, sizeof p) && !access(p, F_OK); }
static void guard(void)                 /* there when it is wanted, and only then */
{
    static long next;
    char p[280], s[280], out[256];
    char *argv[] = { "/bin/sh", s, "on", NULL };
    int want = C.strict && (rp_on() || lan_lined());
    if (!lan_ready() || want == proxy_guarded() || up() < next || !guard_file("", p, sizeof p)) return;
    snprintf(s, sizeof s, "%.*sscripts/strict_guard.sh", (int)(strlen(g_dir) - strlen("proxy")), g_dir);
    argv[2] = want ? "on" : "off";
    (void)run_read(argv, out, sizeof out, 10);
    next = want == proxy_guarded() ? 0 : up() + 600;
}
static void take_over(void)             /* from the script: what it shut is ours to keep or to open now */
{
    char p[280];
    int fd;
    if (!guard_file(NULL, p, sizeof p) || !access(p, F_OK) || (fd = open(p, O_WRONLY | O_CREAT | O_CLOEXEC, 0600)) < 0) return;
    close(fd);
    if (!proxy_guarded() || shut()) return;
    for (int i = 0; i < 40 && !lan_ready(); i++) nap(250);
    nap(1500);                          /* it looks once a second */
    if (!want_run()) unwire(); else (void)wire();
}

static void *worker(void *x)
{
    (void)x;
    if (want_run() && V.state != Z_ON) {      /* after a restart: shut first, then start; watch() goes on trying */
        state(Z_DOWN);
        while (lan_ip()) nap(1000);
        if (shut()) (void)wire();
        take_over();
        (void)configure();
        watch();
    }
    take_over();
    for (;;) {
        guard();
        char what[12] = "", arg[120] = "";
        struct timespec t;
        pthread_mutex_lock(&mu);
        clock_gettime(CLOCK_MONOTONIC, &t);
        t.tv_sec += 4;
        while (!qn) if (pthread_cond_timedwait(&cv, &mu, &t)) break;
        if (qn) { memcpy(what, Q[0].what, sizeof what); memcpy(arg, Q[0].arg, sizeof arg); memmove(&Q[0], &Q[1], sizeof Q[0] * 3); qn--; snprintf(V.job, sizeof V.job, "%s", what); V.jerr[0] = V.step[0] = 0; }
        pthread_mutex_unlock(&mu);
        if (!what[0]) { watch(); continue; }
        (void)work(what, arg);
        pthread_mutex_lock(&mu); V.job[0] = V.step[0] = 0; pthread_mutex_unlock(&mu);
    }
    return NULL;
}
static int ask(const char *what, const char *arg)       /* mu held */
{
    if (qn == 4) return -1;
    snprintf(Q[qn].what, sizeof Q[0].what, "%s", what);
    snprintf(Q[qn].arg, sizeof Q[0].arg, "%s", arg ? arg : "");
    qn++;
    pthread_cond_signal(&cv);
    return 0;
}

/* Until 7.14 there were two settings for the same thing: the ways by kind here, and the rules. What was in force goes on in
 * the rules; rules that were made but switched off are put away in rules-old.json, not lost. 1: something was brought over */
static int bring_over(void)
{
    int any = 0, live = 0, moved = 0;
    const char *to[NCAT], *why;
    for (int i = 0; i < NCAT; i++) { any |= C.app[i][0] != 0; live |= card_of(C.app[i]) >= 0 || !strcmp(C.app[i], "block") || (!strcmp(C.app[i], "proxy") && C.on); to[i] = C.app[i]; }
    if (!any) return 0;
    if (!rp_on() && (live || rp_empty())) {
        if (live && full()) {           /* the rest went by the nodes */
            if (!C.app[K_INTL][0]) strcpy(C.app[K_INTL], "proxy");
            if (!strcmp(C.mode, "global") && !C.app[K_CN][0]) strcpy(C.app[K_CN], "proxy");
            snprintf(C.mode, sizeof C.mode, "rule");
        }
        if (!rp_empty()) rp_put_away();
        rp_template(to, NCAT, C.nsub > 0);
        if (live) { cJSON *b = cJSON_CreateObject(); put_b(b, "on", 1); (void)rp_edit("on", b, C.nsub > 0, &why); cJSON_Delete(b); }
        life_note("分流设置已合并，原设置已保留");
        moved = 1;
    }
    memset(C.app, 0, sizeof C.app);
    save();
    return moved;
}

void proxy_start(const char *home)
{
    pthread_t t;
    pthread_condattr_t a;
    char p[260], *b;
    snprintf(g_dir, sizeof g_dir, "%s/proxy", home);
    snprintf(g_conf, sizeof g_conf, "%s/proxy.json", g_dir);
    (void)mkdir(g_dir, 0700);
    snprintf(p, sizeof p, "%s/providers", g_dir);
    (void)mkdir(p, 0700);
#ifdef LINK_TEST
    if (getenv("PROXY_LAN")) snprintf(LAN, sizeof LAN, "%s", getenv("PROXY_LAN"));
#endif
    load();
    if (g_was_direct) { save(); life_note("直连模式已取消，代理已关闭，上网方式不变"); }
    rp_load(g_dir);
    rp_strict(C.strict);
    (void)bring_over();
    snprintf(p, sizeof p, "%s/mihomo.pid", g_dir);
    if ((b = slurp(p, 20, NULL))) { g_pid = atoi(b); free(b); }
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &a);
    if (alive()) {                      /* it went on while this program was replaced */
        char *v;
        int code = 0;
        v = api("GET", "/version", NULL, 3000, &code);
        free(v);
        if (want_run() && code == 200 && !lan_ip() && own_group((int)g_pid)) {
            char *was, *is;
            snprintf(p, sizeof p, "%s/config.yaml", g_dir);
            was = slurp(p, 4 << 20, NULL);
            (void)configure();
            is = slurp(p, 4 << 20, NULL);
            look(); V.state = Z_ON; V.since = time(NULL); (void)wire();
            if (!was || !is || strcmp(was, is)) { pthread_mutex_lock(&mu); (void)ask("reload", NULL); pthread_mutex_unlock(&mu); }     /* this version writes it differently */
            free(was); free(is);
        }
        else end_it();
    }
    if (pthread_create(&t, NULL, worker, NULL) == 0) pthread_detach(t);
    if (pthread_create(&t, NULL, logs, NULL) == 0) pthread_detach(t);
}

/* ------------------------------------------------ asked from outside */

/* 分流 by where it goes. set: {"intl": "5G", "ai": "4G1"...} or NULL. on: 1 0, -1 as it is. One change for mihomo, undone as one */
int proxy_split(cJSON *set, int on, const char **why)
{
    int busy, nodes, px, rc = 0, was = rp_on();
    cJSON *q;
    pthread_mutex_lock(&mu); busy = V.job[0] || qn; nodes = C.nsub > 0; px = full(); pthread_mutex_unlock(&mu);
    if (busy) { *why = "上一操作尚未完成"; return 409; }
    if (rp_empty() && (on == 1 || set)) {       /* stays made when what follows does not work */
        const char *to[NCAT];
        for (int k = 0; k < NCAT; k++) to[k] = "";
        if (px) to[K_INTL] = "proxy";       /* the proxy is on: abroad has gone by the nodes until now */
        rp_template(to, NCAT, nodes);
    }
    rp_batch(1);
    cJSON_ArrayForEach(q, set) if (!rc) rc = rp_set(q->string, cJSON_IsString(q) ? q->valuestring : "?", nodes, why);
    if (!rc && on >= 0 && on != was) { cJSON *b = cJSON_CreateObject(); put_b(b, "on", on); rc = rp_edit("on", b, nodes, why); cJSON_Delete(b); }
    rp_batch(0);
    if (rc) { rp_undo(); return rc; }
    if (on == 1) (void)lan_share(0);        /* one way of sharing out at a time */
    pthread_mutex_lock(&mu);
    if (on == 1 && strcmp(C.mode, "rule")) { snprintf(C.mode, sizeof C.mode, "rule"); save(); }
    if (was || on == 1) { V.err[0] = 0; (void)ask("rp", "ways"); }
    pthread_mutex_unlock(&mu);
    return 0;
}

static int link_ok(const char *s)       /* ss://... vmess://... */
{
    static const char *const K[] = { "ss://", "ssr://", "vmess://", "vless://", "trojan://", "hysteria://", "hysteria2://", "hy2://", "tuic://", "wireguard://", "wg://", "anytls://", "socks://", "socks5://", "snell://", "mieru://" };
    for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) if (!strncasecmp(s, K[i], strlen(K[i]))) return 1;
    return 0;
}
int proxy_add(const char *text, const char **why)
{
    char own[260], *t, *l, *save_ = NULL;
    int added = 0, odd = 0;
    FILE *f;
    size_t n = strlen(text);

    if (n > 262144) { *why = "内容过长"; return 413; }
    snprintf(own, sizeof own, "%s/providers/own.txt", g_dir);
    t = strdup(text);
    if (!t) return 500;
    pthread_mutex_lock(&mu);
#define OWN() do { int k = 0; while (k < C.nsub && C.sub[k].url[0]) k++; if (k == C.nsub && C.nsub < SUBS) { memset(&C.sub[k], 0, sizeof C.sub[k]); snprintf(C.sub[k].name, sizeof C.sub[k].name, "自定义节点"); C.nsub++; } } while (0)
    if (!strncmp(t, "proxies:", 8) || strstr(t, "\nproxies:")) {        /* a whole configuration: its nodes */
        int fd = open(own, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd >= 0) { added = write(fd, t, n) == (ssize_t)n; close(fd); OWN(); }
    } else for (l = strtok_r(t, "\r\n\t ", &save_); l; l = strtok_r(NULL, "\r\n\t ", &save_)) {
        if (!strncasecmp(l, "https://", 8) || !strncasecmp(l, "http://", 7)) {
            int dup = 0;
            if (strlen(l) >= sizeof C.sub[0].url || C.nsub == SUBS) { odd++; continue; }
            for (int i = 0; i < C.nsub; i++) dup |= !strcmp(C.sub[i].url, l);
            if (!dup) {
                sub_t *s = &C.sub[C.nsub++];
                memset(s, 0, sizeof *s);
                snprintf(s->url, sizeof s->url, "%s", l);
                host_of(l, s->host, sizeof s->host);
                cut(s->name, sizeof s->name, s->host);
            }
            added++;
        } else if (link_ok(l)) {
            int fd = open(own, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
            if (fd >= 0 && (f = fdopen(fd, "a"))) { fprintf(f, "%s\n", l); fclose(f); added++; OWN(); }
        } else odd++;
    }
    if (added) { save(); if (C.on) (void)ask("reload", NULL); }
    pthread_mutex_unlock(&mu);
    explicit_bzero(t, n);
    free(t);
    if (!added) { *why = C.nsub == SUBS ? "最多 8 个订阅，请先删除一个" : odd ? "无法识别为订阅链接或节点" : "尚未填写"; return 400; }
    return 0;
}

int proxy_pair_ok(const char *code)
{
    int ok;
    pthread_mutex_lock(&mu);
    ok = g_code[0] && time(NULL) < g_code_till && !strcmp(code, g_code);
    if (!ok && g_code[0] && ++g_code_wrong >= 10) g_code[0] = 0;
    pthread_mutex_unlock(&mu);
    return ok;
}

int proxy_post(const char *path, cJSON *body, const char **why)
{
    cJSON *on = cJSON_GetObjectItemCaseSensitive(body, "on"), *i = cJSON_GetObjectItemCaseSensitive(body, "index");
    const char *name = s_of(body, "name"), *mode = s_of(body, "mode"), *mac = s_of(body, "mac"), *text = s_of(body, "text");
    int rc = 0, yes_ = cJSON_IsTrue(on);

    if (!strcmp(path, "/proxy/add") && text[0]) return proxy_add(text, why);
    if (!strcmp(path, "/proxy/out")) {      /* 节点出站 {"via": ["4G2", ...]}: the cards the nodes connect by, in turn; none: the usual way */
        int busy;
        pthread_mutex_lock(&mu); busy = V.job[0] || qn; pthread_mutex_unlock(&mu);
        if (busy) { *why = "上一操作尚未完成"; return 409; }
        if (!cJSON_IsArray(cJSON_GetObjectItem(body, "via"))) { *why = "内容不完整"; return 400; }
        if ((rc = rp_edit("via", body, C.nsub > 0, why))) return rc;
        pthread_mutex_lock(&mu); V.err[0] = V.out[0] = 0; if (full()) (void)ask("rp", "out"); pthread_mutex_unlock(&mu);
        return 0;
    }
    if (!strcmp(path, "/proxy/apps")) {     /* {"id": kind, "to": way}: phones with an App from before 7.14. "*": all off (the rescue script) */
        cJSON *q;
        const char *id = s_of(body, "id"), *to = s_of(body, "to");
        if (!strcmp(id, "*") && !to[0]) return rp_on() ? proxy_split(NULL, 0, why) : 0;
        q = cJSON_CreateObject();
        put_s(q, id, to);
        rc = proxy_split(q, to[0] ? 1 : -1, why);
        cJSON_Delete(q);
        return rc;
    }
    pthread_mutex_lock(&mu);
#define JOB(w, a) do { if (V.job[0] || qn) { *why = "上一操作尚未完成"; rc = 409; } else (void)ask(w, a); } while (0)
    if (!strcmp(path, "/proxy/on") && cJSON_IsBool(on)) {
        if (yes_ && !C.nsub) { *why = "暂无节点，请先填写订阅链接"; rc = 409; }
        else { JOB(yes_ ? "on" : "off", NULL); if (!rc) { C.on = yes_; if (!yes_) snprintf(C.mode, sizeof C.mode, "rule"); V.err[0] = 0; save(); } }
    } else if (!strcmp(path, "/proxy/mode") && !strcmp(mode, "direct")) { *why = "直连模式已取消，关闭代理即为直连"; rc = 400; }     /* an App from before 7.16 */
    else if (!strcmp(path, "/proxy/mode") && (!strcmp(mode, "rule") || !strcmp(mode, "global"))) {        /* global: all by the nodes for now, over whatever 分流 says; ends with the proxy */
        if (!strcmp(mode, "global") && !(C.on && C.nsub)) { *why = "请先打开代理"; rc = 409; }
        else JOB("reload", NULL);
        if (!rc) { snprintf(C.mode, sizeof C.mode, "%s", mode); save(); } }
    else if (!strcmp(path, "/proxy/kill") && cJSON_IsBool(on)) { JOB("wire", NULL); if (!rc) { C.kill = yes_; save(); } }
    else if (!strcmp(path, "/proxy/pick") && name[0] && strlen(name) < sizeof Q[0].arg) {
        int ok = !strcmp(name, AUTO);
        for (int k = 0; k < V.nodes; k++) ok |= !strcmp(V.node[k].name, name);
        if (!ok) { *why = "节点不存在"; rc = 404; } else JOB("pick", name);
    } else if (!strcmp(path, "/proxy/next")) { if (V.state != Z_ON) { *why = "请先打开代理"; rc = 409; } else JOB("next", NULL); }
    else if (!strcmp(path, "/proxy/pin") && strlen(mac) == 17 && strspn(mac, "0123456789abcdefABCDEF:") == 17 && strlen(name) < sizeof C.pin[0].node) {     /* name "": back to the main choice */
        int k = 0, ok = !name[0];
        for (int x = 0; x < V.nodes; x++) ok |= !strcmp(V.node[x].name, name);
        while (k < C.npin && strcasecmp(C.pin[k].mac, mac)) k++;
        if (!ok) { *why = "节点不存在"; rc = 404; }
        else if (!name[0]) { if (k < C.npin) { memmove(&C.pin[k], &C.pin[k + 1], sizeof C.pin[0] * (size_t)(C.npin - k - 1)); C.npin--; } }
        else if (k == C.npin && C.npin == DIRECTS) { *why = "最多 32 台"; rc = 409; }
        else {
            if (k == C.npin) { snprintf(C.pin[k].mac, 18, "%s", mac); C.npin++; }
            snprintf(C.pin[k].node, sizeof C.pin[0].node, "%s", name);
            for (int d = 0; d < C.ndirect; d++) if (!strcasecmp(C.direct[d], mac)) { memmove(C.direct[d], C.direct[d + 1], (size_t)(C.ndirect - d - 1) * 18); C.ndirect--; break; }
        }
        if (!rc) { save(); if (C.on) (void)ask("reload", NULL); }
    } else if (!strcmp(path, "/proxy/test") || !strcmp(path, "/proxy/update")) { if (V.state != Z_ON) { *why = "请先打开代理"; rc = 409; } else JOB(path + 7, NULL); }
    else if (!strcmp(path, "/proxy/check")) JOB("check", NULL);
    else if (!strcmp(path, "/proxy/remove") && cJSON_IsNumber(i)) {
        int k = i->valueint;
        if (k < 0 || k >= C.nsub) { *why = "订阅不存在"; rc = 404; }
        else if (C.on && C.nsub == 1) { *why = "仅剩一个订阅，请先关闭代理再删除"; rc = 409; }
        else {
            if (!C.sub[k].url[0]) { char p[260]; snprintf(p, sizeof p, "%s/providers/own.txt", g_dir); unlink(p); }
            memmove(&C.sub[k], &C.sub[k + 1], sizeof C.sub[0] * (size_t)(C.nsub - k - 1));
            C.nsub--;
            memset(&C.sub[C.nsub], 0, sizeof C.sub[0]);
            save();
            if (C.on) (void)ask("reload", NULL);
        }
    } else if (!strcmp(path, "/proxy/device") && strlen(mac) == 17 && strspn(mac, "0123456789abcdefABCDEF:") == 17 && cJSON_IsBool(on)) {       /* on: through the proxy */
        int k = 0;
        while (k < C.ndirect && strcasecmp(C.direct[k], mac)) k++;
        if (yes_ && k < C.ndirect) { memmove(C.direct[k], C.direct[k + 1], (size_t)(C.ndirect - k - 1) * 18); C.ndirect--; }
        else if (!yes_ && k == C.ndirect) { if (C.ndirect == DIRECTS) { *why = "最多 32 台"; rc = 409; } else snprintf(C.direct[C.ndirect++], 18, "%s", mac); }
        if (!rc && !yes_) for (int x = 0; x < C.npin; x++) if (!strcasecmp(C.pin[x].mac, mac)) { memmove(&C.pin[x], &C.pin[x + 1], sizeof C.pin[0] * (size_t)(C.npin - x - 1)); C.npin--; if (C.on) (void)ask("reload", NULL); break; }
        if (!rc) { save(); (void)ask("wire", NULL); }
    } else if (!strcmp(path, "/proxy/pair")) {
        random_text(g_code, 8, "abcdefghjkmnpqrstuvwxyz23456789");
        g_code_till = time(NULL) + 600;
        g_code_wrong = 0;
        pthread_mutex_unlock(&mu);
        (void)lan_ip();
        pthread_mutex_lock(&mu);
    } else if (!strcmp(path, "/proxy/rules")) { if (V.state != Z_ON) { *why = "分流和代理均未打开"; rc = 409; } else JOB("rules", NULL); }
    else if (!strcmp(path, "/proxy/dismiss")) V.err[0] = V.jerr[0] = 0;
    else { *why = "功能不存在或内容不完整"; rc = 404; }
    pthread_mutex_unlock(&mu);
    return rc;
}

/* 节点出站: the cards chosen, and the card whose data the nodes really use now. "all": shared out by the bond, "": none is
 * connected. The questions go to the system; several pages ask at once, so the answer is kept for a moment. */
static int main_line(char ifn[3][24], const int up_[3])    /* the way out when nobody has chosen one */
{
    char l[300], dev[32], best[32] = "", b[24];
    unsigned to, gw, fl, mask;
    int c, metric, low = 0, line = -1, n = 0;
    FILE *f;
    for (int i = 0; i < 3; i++) if (up_[i]) { n++; if (line < 0) line = i; }
    if (n < 2) return line;
    pthread_mutex_lock(&mu); snprintf(b, sizeof b, "%s", g_bind); pthread_mutex_unlock(&mu);
    if (!b[0] && dev_bonded_now() == 1) return 3;
    f = b[0] ? NULL : fopen("/proc/net/route", "re");
    while (f && fgets(l, sizeof l, f))
        if (sscanf(l, "%31s %x %x %x %*d %*d %d %x", dev, &to, &gw, &fl, &metric, &mask) == 6 && !to && !mask && (fl & 1) && (!best[0] || metric < low)) { snprintf(best, sizeof best, "%s", dev); low = metric; }
    if (f) fclose(f);
    for (c = 0; c < 3; c++) if (up_[c] && !strcmp(ifn[c], b[0] ? b : best)) return c;
    return line;
}
static cJSON *out_state(void)
{
    static pthread_mutex_t omu = PTHREAD_MUTEX_INITIALIZER;
    static long at;
    static int up_[3], line;
    char v[3][8], ifn[3][24], live[8];
    int n = rp_via(v), now = -1;
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "via");
    pthread_mutex_lock(&omu);
    if (!at || up() >= at + 3) { for (int i = 0; i < 3; i++) up_[i] = !dev_line_ifname(i, ifn[i], sizeof ifn[i]); line = main_line(ifn, up_); at = up(); }
    pthread_mutex_lock(&mu); snprintf(live, sizeof live, "%s", full() && V.state == Z_ON ? V.out : ""); pthread_mutex_unlock(&mu);
    for (int i = 0; i < n; i++) { cJSON_AddItemToArray(a, cJSON_CreateString(v[i])); if (now < 0 && up_[card_of(v[i])]) now = card_of(v[i]); }
    if (now >= 0) for (int i = 0; i < n; i++) if (!strcmp(live, v[i]) && up_[card_of(live)]) now = card_of(live);      /* the first one is up but has no internet */
    put_s(o, "now", now >= 0 ? CARD[now] : line == 3 ? "all" : line >= 0 ? CARD[line] : "");
    put_s(o, "usual", line == 3 ? "all" : line >= 0 ? CARD[line] : "");
    a = cJSON_AddArrayToObject(o, "up");
    for (int i = 0; i < 3; i++) cJSON_AddItemToArray(a, cJSON_CreateBool(up_[i]));
    pthread_mutex_unlock(&omu);
    return o;
}

cJSON *proxy_state(void)
{
    cJSON *o = cJSON_CreateObject(), *a, *q;
    char p[260], url[80];
    cJSON_AddItemToObject(o, "out", out_state());
    snprintf(p, sizeof p, "%s/mihomo", g_dir);
    put_b(o, "ok", 1);
    put_b(o, "installed", !access(p, X_OK));
    pthread_mutex_lock(&mu);
    put_b(o, "on", C.on); put_s(o, "state", C.on || V.state == Z_OFF ? ST[V.state] : "off"); put_s(o, "error", V.err); put_s(o, "mode", C.mode); put_b(o, "kill", C.kill); put_b(o, "dead", V.dead);
    put_s(o, "version", V.version); put_s(o, "chosen", V.chosen); put_s(o, "now", V.now);
    put_n(o, "conns", V.conns); put_n(o, "up", (double)(long long)V.up); put_n(o, "down", (double)(long long)V.down); put_n(o, "since", (double)V.since);
    q = cJSON_AddObjectToObject(o, "job"); put_s(q, "kind", V.job[0] ? V.job : qn ? Q[0].what : ""); put_s(q, "step", V.step); put_s(q, "error", V.jerr);
    a = cJSON_AddArrayToObject(o, "nodes");
    for (int i = 0; i < V.nodes; i++) { q = cJSON_CreateObject(); put_s(q, "name", V.node[i].name); put_s(q, "type", V.node[i].type); put_n(q, "ms", V.node[i].ms); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "subs");      /* never the link itself */
    for (int i = 0; i < C.nsub; i++) { q = cJSON_CreateObject(); put_s(q, "name", C.sub[i].name); put_s(q, "host", C.sub[i].host); put_n(q, "count", C.sub[i].count); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "direct");
    for (int i = 0; i < C.ndirect; i++) cJSON_AddItemToArray(a, cJSON_CreateString(C.direct[i]));
    a = cJSON_AddArrayToObject(o, "pins");
    for (int i = 0; i < C.npin; i++) { q = cJSON_CreateObject(); put_s(q, "mac", C.pin[i].mac); put_s(q, "node", C.pin[i].node); cJSON_AddItemToArray(a, q); }
    put_b(o, "rp_on", rp_on()); put_b(o, "strict", C.strict); put_b(o, "shut", shut());
    put_b(o, "cut", !C.on && shut() && V.state == Z_DOWN);        /* 分流 without the proxy, strictly, and mihomo is not there */
    q = cJSON_AddObjectToObject(o, "apps");     /* the ways by kind, as an App from before 7.14 reads them */
    put_s(q, "state", rp_on() ? ST[V.state] : "off");
    { struct stat st_; snprintf(p, sizeof p, "%s/rules/geosite-cn.mrs", g_dir); put_n(q, "rules_at", stat(p, &st_) ? 0 : (double)st_.st_mtime); }
    a = cJSON_AddArrayToObject(q, "kinds");
    for (int i = 0; i < NCAT; i++) {
        static const int SHOW[NCAT] = { 8, 9, 4, 5, 6, 3, 2, 1, 0, 7 };     /* games first, as people think of them */
        int k = SHOW[i], l;
        char w[8];
        cJSON *x = cJSON_CreateObject();
        rp_way(CAT[k].id, w);
        l = card_of(w);
        put_s(x, "id", CAT[k].id); put_s(x, "name", CAT[k].name); put_s(x, "to", strcmp(w, "own") ? w : "");
        put_b(x, "waiting", (l >= 0 && !strstr(g_cards, l == 0 ? "0=" : l == 1 ? "1=" : "2=")) || (!strcmp(w, "proxy") && !C.on));
        cJSON_AddItemToArray(a, x);
    }
    url[0] = 0;
    if (g_code[0] && time(NULL) < g_code_till) snprintf(url, sizeof url, "http://%s:9470/p?c=%s", V.lan, g_code);
    put_s(o, "pair", url);
    q = cJSON_AddObjectToObject(o, "check");
    put_n(q, "at", (double)V.checked); put_n(q, "verdict", V.verdict); put_n(q, "score", V.checked ? V.score : -1); put_n(q, "leak", V.leak);
    a = cJSON_AddArrayToObject(q, "items");
    for (int i = 0; i < V.items; i++) { cJSON *x = cJSON_CreateObject(); put_s(x, "k", V.item[i].k); put_s(x, "v", V.item[i].v); put_n(x, "l", V.item[i].l); cJSON_AddItemToArray(a, x); }
    pthread_mutex_unlock(&mu);
    return o;
}

int proxy_strict(void) { return C.strict; }
int proxy_strict_set(int on, const char **why)
{
    pthread_mutex_lock(&mu);
    if (V.job[0] || qn) { pthread_mutex_unlock(&mu); *why = "上一操作尚未完成"; return 409; }
    if (C.strict != on) {
        C.strict = on; save();
        rp_strict(on);
        V.err[0] = 0;
        if (want_run()) (void)ask("strict", NULL);
        life_note(on ? "严格模式已打开" : "严格模式已关闭");
    }
    pthread_mutex_unlock(&mu);
    lan_again();
    return 0;
}
void proxy_bind(const char *ifname)
{
    pthread_mutex_lock(&mu);
    if (strcmp(g_bind, ifname) && strlen(ifname) < sizeof g_bind) {
        snprintf(g_bind, sizeof g_bind, "%s", ifname);
        if (want_run()) (void)ask("reload", NULL);
    }
    pthread_mutex_unlock(&mu);
}

/* ------------------------------------------------ the rules, asked from outside */

cJSON *proxy_rp_state(void)
{
    cJSON *o = rp_state(), *q, *a, *all = NULL, *px = NULL;
    char *b = NULL;
    int nodes;
    if (V.state == Z_ON && rp_on()) b = api("GET", "/proxies", NULL, 4000, NULL);
    px = b ? cJSON_Parse(b) : NULL;
    free(b);
    all = cJSON_GetObjectItem(px, "proxies");
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "groups")) {      /* what each group uses now, and what it could */
        cJSON *g = cJSON_GetObjectItem(all, s_of(q, "name")), *x, *opt = cJSON_AddArrayToObject(q, "options");
        char t[120];
        way_text(s_of(g, "now"), t, sizeof t);
        put_s(q, "now", s_of(g, "now")); put_s(q, "now_text", g ? t : "");
        cJSON_ArrayForEach(x, cJSON_GetObjectItem(g, "all")) if (cJSON_IsString(x) && cJSON_GetArraySize(opt) < 80) cJSON_AddItemToArray(opt, cJSON_CreateString(x->valuestring));
    }
    cJSON_Delete(px);
    a = cJSON_AddArrayToObject(o, "cards");
    for (int l = 0; l < 3; l++) { char ifn[24]; q = cJSON_CreateObject(); put_s(q, "id", CARD[l]); put_b(q, "up", !dev_line_ifname(l, ifn, sizeof ifn)); cJSON_AddItemToArray(a, q); }
    pthread_mutex_lock(&mu);
    nodes = C.nsub > 0;
    put_s(o, "state", rp_on() ? ST[V.state] : "off"); put_s(o, "error", V.err);
    put_b(o, "nodes", nodes); put_b(o, "proxy_on", C.on);
    q = cJSON_AddObjectToObject(o, "job"); put_s(q, "kind", V.job[0] ? V.job : qn ? Q[0].what : ""); put_s(q, "step", V.step); put_s(q, "error", V.jerr);
    q = cJSON_AddObjectToObject(o, "test"); put_s(q, "url", T.url); put_s(q, "rule", T.rule); put_s(q, "via", T.via); put_s(q, "error", T.err); put_n(q, "index", T.at ? T.idx : -1); put_n(q, "at", (double)T.at);
    pthread_mutex_unlock(&mu);
    a = cJSON_AddArrayToObject(o, "policies");     /* where a rule can send things */
    cJSON_AddItemToArray(a, cJSON_CreateString("DIRECT")); cJSON_AddItemToArray(a, cJSON_CreateString("REJECT"));
    for (int l = 0; l < 3; l++) cJSON_AddItemToArray(a, cJSON_CreateString(CARD[l]));
    if (nodes) cJSON_AddItemToArray(a, cJSON_CreateString(GROUP));
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "groups")) cJSON_AddItemToArray(a, cJSON_CreateString(s_of(q, "name")));
    put_b(o, "ok", 1);
    return o;
}

cJSON *proxy_rp_conns(void)             /* the newest connections: which device, where to, which rule, which way */
{
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "conns"), *act = NULL, *q;
    char *b = V.state == Z_ON && rp_on() ? api("GET", "/connections", NULL, 4000, NULL) : NULL;
    struct { char ip[16], mac[18], name[48]; } lease[64];
    int nl = 0;
    FILE *f = fopen("/tmp/dhcp.leases", "re");
    char l[300];
    while (f && nl < 64 && fgets(l, sizeof l, f)) if (sscanf(l, "%*s %17s %15s %47s", lease[nl].mac, lease[nl].ip, lease[nl].name) == 3) { if (!strcmp(lease[nl].name, "*")) lease[nl].name[0] = 0; nl++; }
    if (f) fclose(f);
    act = b ? cJSON_Parse(b) : NULL;
    free(b);
    put_n(o, "active", cJSON_GetArraySize(cJSON_GetObjectItem(act, "connections")));
    pthread_mutex_lock(&lmu);
    for (int k = 0; k < g_ln && k < 150; k++) {
        conn_t *c = &L[(g_lat - 1 - k + LOGS) % LOGS];
        char ip[48], t[260], w[120], *colon;
        int idx;
        double up_ = 0, down = 0;
        int live = 0;
        snprintf(ip, sizeof ip, "%s", c->src);
        if ((colon = strrchr(ip, ':'))) *colon = 0;
        if (!strcmp(ip, "127.0.0.1")) continue;         /* the device's own tests */
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(act, "connections")) {
            cJSON *m = cJSON_GetObjectItem(q, "metadata");
            char s[64];
            snprintf(s, sizeof s, "%s:%s", s_of(m, "sourceIP"), s_of(m, "sourcePort"));
            if (!strcmp(s, c->src)) { up_ = cJSON_GetNumberValue(cJSON_GetObjectItem(q, "upload")); down = cJSON_GetNumberValue(cJSON_GetObjectItem(q, "download")); live = 1; break; }
        }
        q = cJSON_CreateObject();
        put_n(q, "t", (double)c->t); put_s(q, "net", c->udp ? "UDP" : "TCP"); put_s(q, "ip", ip);
        for (int i = 0; i < nl; i++) if (!strcmp(lease[i].ip, ip)) { put_s(q, "mac", lease[i].mac); put_s(q, "device", lease[i].name); break; }
        put_s(q, "dst", c->dst);
        rule_text(c->key, t, sizeof t, &idx); put_s(q, "rule", t); put_n(q, "index", idx);
        way_text(c->chain, w, sizeof w); put_s(q, "via", w);
        put_b(q, "ok", c->ok); put_s(q, "error", c->err);
        put_b(q, "live", live); put_n(q, "up", up_); put_n(q, "down", down);
        cJSON_AddItemToArray(a, q);
    }
    pthread_mutex_unlock(&lmu);
    cJSON_Delete(act);
    put_b(o, "ok", 1); put_b(o, "on", rp_on() && V.state == Z_ON);
    return o;
}

cJSON *proxy_rp_export(void)
{
    cJSON *o = cJSON_CreateObject();
    char *t = rp_export();
    put_b(o, "ok", 1); put_s(o, "text", t ? t : "");
    free(t);
    return o;
}

static char *fetch_text(const char *url)        /* a rule file somewhere on the web, as the device gets it */
{
    const char *c = tool("curl");
    char *b = malloc(1 << 20);
    char *argv[] = { (char *)c, "-q", "-s", "-f", "-L", "--max-redirs", "4", "--connect-timeout", "8", "--max-time", "25", "-A", "Shadowrocket/2070", "--noproxy", "*", (char *)url, NULL };
    if (!b || !c || run_read(argv, b, 1 << 20, 30) <= 0) { free(b); return NULL; }
    return b;
}

cJSON *proxy_rp_post(const char *path, cJSON *body, int *code, const char **why)
{
    const char *what = path + strlen("/proxy/rp/");
    int busy, nodes, rc = 0;
    cJSON *on = cJSON_GetObjectItemCaseSensitive(body, "on");
    *code = 0;
    pthread_mutex_lock(&mu); busy = V.job[0] || qn; nodes = C.nsub > 0; pthread_mutex_unlock(&mu);
    if (!strcmp(what, "pick")) {        /* a select group's choice: straight to mihomo */
        const char *g = s_of(body, "group"), *n = s_of(body, "name");
        char p[160], e[100], bd[300];
        cJSON *x = cJSON_CreateObject();
        char *j;
        int c = 0;
        if (V.state != Z_ON || !rp_on()) { *why = "分流未运行"; *code = 409; cJSON_Delete(x); return NULL; }
        if (!g[0] || !n[0] || strlen(g) > 60 || strlen(n) > 120) { *why = "缺少内容"; *code = 400; cJSON_Delete(x); return NULL; }
        put_s(x, "name", n); j = cJSON_PrintUnformatted(x); cJSON_Delete(x);
        snprintf(bd, sizeof bd, "%s", j ? j : "{}"); free(j);
        enc(e, sizeof e, g); snprintf(p, sizeof p, "/proxies/%s", e);
        free(api("PUT", p, bd, 5000, &c));
        if (c < 200 || c > 299) { *why = "切换失败，仅“手动选择”策略组支持选择"; *code = 409; return NULL; }
        rp_picked(g, n);
        return proxy_rp_state();
    }
    if (!strcmp(what, "import") && !cJSON_IsTrue(cJSON_GetObjectItem(body, "apply"))) {     /* first only what it would be */
        const char *url = s_of(body, "url");
        char *t = NULL;
        cJSON *pv, *o;
        if (url[0]) {
            if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) { *why = "网址须以 http:// 或 https:// 开头"; *code = 400; return NULL; }
            if (!(t = fetch_text(url))) { *why = "此网址无法下载"; *code = 502; return NULL; }
        }
        pv = rp_import(t ? t : s_of(body, "text"), 0, nodes, why);
        free(t);
        if (!pv) { *code = 400; return NULL; }
        o = proxy_rp_state();
        cJSON_AddItemToObject(o, "preview", pv);
        return o;
    }
    if (busy) { *why = "上一操作尚未完成"; *code = 409; return NULL; }
    if (!strcmp(what, "test")) {
        const char *u = s_of(body, "url");
        char host[200], arg[220];
        const char *h = strstr(u, "://") ? strstr(u, "://") + 3 : u;
        int port = !strncmp(u, "http://", 7) ? 80 : 443;
        size_t n = strcspn(h, "/?#");
        snprintf(host, sizeof host, "%.*s", (int)(n < sizeof host ? n : sizeof host - 1), h);
        if (strchr(host, '@')) memmove(host, strchr(host, '@') + 1, strlen(strchr(host, '@') + 1) + 1);
        if (strchr(host, ':') && strspn(strchr(host, ':') + 1, "0123456789") == strlen(strchr(host, ':') + 1) && strchr(host, ':')[1]) { port = atoi(strchr(host, ':') + 1); *strchr(host, ':') = 0; }
        for (char *c = host; *c; c++) *c = (char)tolower((unsigned char)*c);
        if (!host[0] || strspn(host, "abcdefghijklmnopqrstuvwxyz0123456789.-_") != strlen(host) || port < 1 || port > 65535) { *why = "请填写网址，例如 chatgpt.com"; *code = 400; return NULL; }
        if (V.state != Z_ON || !rp_on()) { *why = "请先打开按目的地分流"; *code = 409; return NULL; }
        snprintf(arg, sizeof arg, "%s:%d", host, port);
        pthread_mutex_lock(&mu); snprintf(T.url, sizeof T.url, "%s", arg); T.rule[0] = T.via[0] = T.err[0] = 0; T.at = 0; (void)ask("rptest", arg); pthread_mutex_unlock(&mu);
        return proxy_rp_state();
    }
    if (!strcmp(what, "update")) {
        if (V.state != Z_ON || !rp_on()) { *why = "请先打开按目的地分流"; *code = 409; return NULL; }
        pthread_mutex_lock(&mu); (void)ask("rules", NULL); pthread_mutex_unlock(&mu);
        return proxy_rp_state();
    }
    if (!strcmp(what, "on")) { if ((*code = proxy_split(NULL, cJSON_IsTrue(on), why))) return NULL; return proxy_rp_state(); }
    if (!strcmp(what, "old")) { if (rp_swap_old()) { *why = "没有历史规则"; *code = 404; return NULL; } }
    else if (!strcmp(what, "reset")) {  /* rules and groups as made here, by the ways chosen now */
        char w[NCAT][8];
        const char *to[NCAT];
        for (int k = 0; k < NCAT; k++) { rp_way(CAT[k].id, w[k]); to[k] = strcmp(w[k], "own") ? w[k] : ""; }
        rp_template(to, NCAT, nodes);
    } else if (!strcmp(what, "import")) {
        const char *url = s_of(body, "url");
        char *t = NULL;
        cJSON *pv;
        if (url[0] && !(t = fetch_text(url))) { *why = "此网址无法下载"; *code = 502; return NULL; }
        pv = rp_import(t ? t : s_of(body, "text"), 1, nodes, why);
        free(t);
        if (!pv) { *code = 400; return NULL; }
        cJSON_Delete(pv);
    } else rc = rp_edit(what, body, nodes, why);
    if (rc) { *code = rc; return NULL; }
    pthread_mutex_lock(&mu); V.err[0] = 0; (void)ask("rp", NULL); pthread_mutex_unlock(&mu);
    return proxy_rp_state();
}
