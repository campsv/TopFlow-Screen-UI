/* SPDX-License-Identifier: MIT
 * One device at home at a time: out by one card, and how fast it may go.
 *
 *   by card   ip rule pref 84 "from <its address> iif br-lan lookup 5260+line". The table holds the route to the
 *             LAN and a default route out of that card's own interface. Ahead of the proxy (85, 90): a device sent
 *             out by a card goes direct; the screen also puts it on the proxy's "direct" list, so that its names
 *             are not answered by the proxy. When the card is not connected the rule is taken away and the device
 *             goes the usual way, which the page says. With 严格模式 (proxy.c) the rule stays and its table says
 *             "unreachable"; TFLAN also refuses what such a device sends to any other way out, by its MAC, so that
 *             a new address of its own opens no gap. TFLANH holds them back while the rules are written anew.
 *   limits    tc on br-lan: what goes to the device is shaped (htb, a class each), what comes from it is policed on
 *             the way in. What the modem's hardware forwards by itself passes by tc; the page says so.
 *   平摊      with the cards not bonded, new connections from home are shared out over the cards by how good each is
 *             (stats.c weighs them once a minute). mangle TFBAL marks a new connection for a card (mask 0x0f000000,
 *             the vendor's mwan3 keeps to 0x3f00) and keeps the mark on the connection; ip rule pref 96 sends it by
 *             table 5270+line. After the proxy and the failover, so those go first. By connection (each new one drawn
 *             by weight) or by device (each device keeps to one card).
 * Settings in /data/topflow_ui/lan.json. Only what this file adds is taken away again. */
#define _GNU_SOURCE
#include "lan.h"
#include "dev.h"
#include "life.h"
#include "net.h"
#include "proxy.h"
#include "jsint.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define MANY 32
#define PREF "84"
#define TBASE 5260
static char LAN[16] = "br-lan";
typedef struct { char mac[18]; int line, down, up; } ent_t;     /* line -1: the usual way. down/up: Mbit/s, 0 none */
static struct { int n; ent_t e[MANY]; } C;
static struct {
    char ip[MANY * 2][16], ifn[3][24], lansub[24];
    int applied[MANY * 2];                  /* bit 1 by card, bit 2 limited */
    int tc, shaped;                     /* tc there; our qdiscs on br-lan */
    char err[160];
} V;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static int poke;
static char g_conf[256], g_rules[MANY * 40 + 64], g_tc[MANY * 2 * 48 + 8];
static int g_first = 1;                 /* nothing written since the start */
static int g_fo = -1, g_avoid = -1;      /* failover: every device out by g_fo; devices set to g_avoid go the usual way */
static char g_capped[MANY][18];
static int g_ncapped;
#define BPREF "96"
#define BBASE 5270
#define BMASK 0x0f000000
static int g_w[3];                      /* 平摊: percent for each card, from stats.c */
static char g_wwhy[80] = "正在检测各卡质量", g_bal[MANY * 2 * 24 + 160];
static int g_bmode, g_bon, g_bfell;     /* 0 off, 1 by connection, 2 by device; on now; by connection did not take */
static char g_bdev[MANY * 2][16]; static int g_bline[MANY * 2], g_nb;     /* by device: who goes where */

static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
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
    return run_read(argv, out ? out : drop, out ? cap : sizeof drop, 8) >= 0 ? 0 : -1;
}
#define SH(...) sh(NULL, 0, __VA_ARGS__)

/* The device's address: the leased one, or one seen on the home network. When there are several (one was given up, or
 * set by hand), the one that answers now; ip holds the one used so far and keeps it as long as that is as good */
static int leased(const char *mac, char ip[16])
{
    char c[6][16], was[16], l[300], m[24], a[24], *seen;
    int n = 0, best = 0, top = -1;
    snprintf(was, sizeof was, "%.15s", ip);
    for (int k = 0; k < 2; k++) {
        FILE *f = fopen(k ? "/proc/net/arp" : "/tmp/dhcp.leases", "re");
        while (f && n < 6 && fgets(l, sizeof l, f)) {
            int i = 0;
            if ((k ? sscanf(l, "%23s %*s %*s %23s", a, m) : sscanf(l, "%*s %23s %23s", m, a)) != 2 || strcasecmp(m, mac) || inet_addr(a) == INADDR_NONE) continue;
            while (i < n && strcmp(c[i], a)) i++;
            if (i == n) snprintf(c[n++], 16, "%.15s", a);
        }
        if (f) fclose(f);
    }
    if (!n) return 0;
    if (n > 1 && (seen = calloc(1, 32768))) {
        if (!sh(seen, 32768, "ip -4 neigh show"))
            for (int i = 0; i < n; i++) {
                size_t w = strlen(c[i]);
                int v = 0;
                for (char *q = seen, *e; q && *q; q = e ? e + 1 : NULL) {
                    e = strchr(q, '\n');
                    if (e) *e = 0;
                    if (!strncmp(q, c[i], w) && q[w] == ' ') v = strstr(q, "REACHABLE") || strstr(q, "DELAY") || strstr(q, "PERMANENT") ? 2 : strstr(q, "STALE") ? 1 : 0;
                    if (e) *e = '\n';
                }
                v = v * 2 + !strcmp(c[i], was);
                if (v > top) { top = v; best = i; }
            }
        free(seen);
    }
    snprintf(ip, 16, "%s", c[best]);
    return 1;
}

static void save(void)                  /* mu held */
{
    char tmp[270], *b;
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "devices");
    int fd;
    for (int i = 0; i < C.n; i++) {
        cJSON *q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "mac", C.e[i].mac);
        cJSON_AddNumberToObject(q, "line", C.e[i].line);
        cJSON_AddNumberToObject(q, "down", C.e[i].down);
        cJSON_AddNumberToObject(q, "up", C.e[i].up);
        cJSON_AddItemToArray(a, q);
    }
    cJSON_AddNumberToObject(o, "balance", g_bmode);
    b = cJSON_Print(o);
    cJSON_Delete(o);
    snprintf(tmp, sizeof tmp, "%s.new", g_conf);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) { size_t n = b ? strlen(b) : 0; int ok = n && write(fd, b, n) == (ssize_t)n && !fsync(fd); close(fd); if (!ok || rename(tmp, g_conf)) unlink(tmp); }
    free(b);
}
static void load(void)
{
    FILE *f = fopen(g_conf, "re");
    char b[16384];
    size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0;
    cJSON *o, *q;
    if (f) fclose(f);
    b[n] = 0;
    o = cJSON_Parse(b);
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "devices")) {
        cJSON *m = cJSON_GetObjectItem(q, "mac");
        ent_t *e;
        if (C.n == MANY || !cJSON_IsString(m) || strlen(m->valuestring) != 17) continue;
        e = &C.e[C.n++];
        snprintf(e->mac, 18, "%s", m->valuestring);
        e->line = js_int(cJSON_GetObjectItem(q, "line"));
        e->down = js_int(cJSON_GetObjectItem(q, "down"));
        e->up = js_int(cJSON_GetObjectItem(q, "up"));
        if (e->line < -1 || e->line > 2) e->line = -1;
        if (e->down < 0 || e->down > 1000) e->down = 0;
        if (e->up < 0 || e->up > 1000) e->up = 0;
    }
    { cJSON *b = cJSON_GetObjectItem(o, "balance"); g_bmode = cJSON_IsNumber(b) && b->valueint >= 0 && b->valueint <= 2 ? b->valueint : 0; }
    cJSON_Delete(o);
}

/* ------------------------------------------------ by card */

static void loose(const char *ifn)      /* answers come back by the card they went out by, not the main table's */
{
    char p[96], v[4] = "";
    int fd;
    snprintf(p, sizeof p, "/proc/sys/net/ipv4/conf/%s/rp_filter", ifn);
    if ((fd = open(p, O_RDWR | O_CLOEXEC)) < 0) return;
    if (read(fd, v, 1) == 1 && v[0] == '1') { (void)!lseek(fd, 0, SEEK_SET); (void)!write(fd, "2\n", 2); }
    close(fd);
}
/* IPv6 goes out by the card the modem picked: the cards' own prefixes are not ours to route by. So a device kept to a
 * card, or shared out, is refused IPv6 to the internet, quickly (an ICMP answer, not silence), and its apps go by IPv4. */
static void v6_off(const char *chain)
{
    while (!SH("ip6tables -D FORWARD -j %s", chain)) { }
    SH("ip6tables -F %s", chain); SH("ip6tables -X %s", chain);
}
static void v6_on(const char *chain, const char *const *macs, int n)
{
    SH("ip6tables -N %s", chain);
    if (n < 0) SH("ip6tables -A %s -i %s -d 2000::/3 -j REJECT --reject-with icmp6-adm-prohibited", chain, LAN);
    for (int i = 0; i < n; i++) SH("ip6tables -A %s -i %s -m mac --mac-source %s -d 2000::/3 -j REJECT --reject-with icmp6-adm-prohibited", chain, LAN, macs[i]);
    SH("ip6tables -I FORWARD 1 -j %s", chain);
}

static void rules_off(void)
{
    for (int i = 0; i < 80 && !SH("ip rule del pref " PREF); i++) { }
    for (int i = 0; i < 8 && !SH("ip rule del pref 91"); i++) { }
    for (int i = 0; i < 8 && !SH("ip rule del pref 92"); i++) { }
    for (int l = 0; l < 3; l++) SH("ip route flush table %d", TBASE + l);
    while (!SH("iptables -D FORWARD -j TFLAN")) { }
    SH("iptables -F TFLAN"); SH("iptables -X TFLAN");
    while (!SH("iptables -t nat -D POSTROUTING -j TFLAN")) { }
    SH("iptables -t nat -F TFLAN"); SH("iptables -t nat -X TFLAN");
    v6_off("TFLAN6");
    g_rules[0] = 0;
}
static void lan_subnet(void)
{
    char r[2048], *p;
    V.lansub[0] = 0;
    if (sh(r, sizeof r, "ip -4 route show dev %s scope link", LAN)) return;
    for (p = r; *p; p += strcspn(p, "\n"), p += *p == '\n') {
        char net[24];
        if (sscanf(p, "%23s", net) == 1 && strchr(net, '/') && strspn(net, "0123456789./") == strlen(net)) { snprintf(V.lansub, sizeof V.lansub, "%s", net); return; }
    }
}
static void hold(const ent_t *e, int n)         /* e NULL: no longer */
{
    while (!SH("iptables -D FORWARD -j TFLANH")) { }
    SH("iptables -F TFLANH"); SH("iptables -X TFLANH");
    if (!e) return;
    SH("iptables -N TFLANH");
    SH("iptables -A TFLANH -i %s -o %s -j RETURN", LAN, LAN);
    for (int i = 0; i < n; i++) if (e[i].line >= 0) SH("iptables -A TFLANH -i %s -m mac --mac-source %s -j REJECT", LAN, e[i].mac);
    SH("iptables -I FORWARD 1 -j TFLANH");
}
static int lan_first(void)              /* TFLAN is ahead of the proxy's chain, which lets everything through to it */
{
    char r[8192], *a, *b;
    if (sh(r, sizeof r, "iptables -S FORWARD") || !(a = strstr(r, "-j TFLAN\n"))) return 0;
    return !(b = strstr(r, "-j TFPROXY\n")) || a < b;
}
static void rules(void)
{
    char want[sizeof g_rules] = "", r[8192];
    ent_t e[MANY];
    int n, used[3] = { 0 }, there[MANY] = { 0 }, lined = 0, fo, avoid, strict = proxy_strict();
    pthread_mutex_lock(&mu); n = C.n; memcpy(e, C.e, sizeof e); fo = g_fo; avoid = strict ? -1 : g_avoid; pthread_mutex_unlock(&mu);
    lan_subnet();
    for (int l = 0; l < 3; l++) V.ifn[l][0] = 0;
    for (int i = 0; i < n; i++) {
        V.applied[i] &= ~1;
        if (e[i].line < 0 || e[i].line == avoid) continue;
        lined++;
        if (strict) snprintf(want + strlen(want), sizeof want - strlen(want), "%s>%d ", e[i].mac + 9, e[i].line);
        if (!leased(e[i].mac, V.ip[i])) continue;
        if (!V.ifn[e[i].line][0] && dev_line_ifname(e[i].line, V.ifn[e[i].line], sizeof V.ifn[0])) V.ifn[e[i].line][0] = 0;
        if (!V.ifn[e[i].line][0] && !strict) continue;   /* not connected: the usual way, until it is */
        used[e[i].line] = there[i] = 1;
        if (V.ifn[e[i].line][0]) V.applied[i] |= 1;
        snprintf(want + strlen(want), sizeof want - strlen(want), "%s>%d ", V.ip[i], e[i].line);
    }
    if (fo >= 0 && fo < 3) {
        if (!V.ifn[fo][0] && dev_line_ifname(fo, V.ifn[fo], sizeof V.ifn[0])) V.ifn[fo][0] = 0;
        if (V.ifn[fo][0]) { used[fo] = 1; snprintf(want + strlen(want), sizeof want - strlen(want), "fo>%d ", fo); } else fo = -1;
    }
    for (int l = 0; l < 3; l++) if (used[l]) snprintf(want + strlen(want), sizeof want - strlen(want), "%d=%s ", l, V.ifn[l]);
    if (strict && lined) strcat(want, "strict");
    if (!want[0]) { if (g_rules[0] || g_first) rules_off(); g_first = 0; return; }
    if (!strcmp(want, g_rules) && !sh(r, sizeof r, "ip rule show") && (strstr(r, PREF ":") || strstr(r, "91:") || strict) && (!strict || lan_first())) return;
    if (strict && lined) hold(e, n);
    rules_off();
    for (int l = 0; l < 3; l++) if (used[l]) {
        if (V.lansub[0]) SH("ip route replace %s dev %s table %d", V.lansub, LAN, TBASE + l);
        if (strict) SH("ip route add unreachable default metric 9999 table %d", TBASE + l);
        if (!V.ifn[l][0]) continue;
        SH("ip route add default dev %s table %d", V.ifn[l], TBASE + l);
        loose(V.ifn[l]);                /* answers come in by that card, which the main table does not go by */
    }
    SH("iptables -N TFLAN"); SH("iptables -t nat -N TFLAN");
    if (strict && lined) SH("iptables -A TFLAN -i %s -o %s -j RETURN", LAN, LAN);        /* at home, where the bridge asks the firewall too */
    if (strict) for (int i = 0; i < n; i++) if (e[i].line >= 0) {
        if (V.ifn[e[i].line][0]) SH("iptables -A TFLAN -i %s -m mac --mac-source %s ! -o %s -j REJECT", LAN, e[i].mac, V.ifn[e[i].line]);
        else SH("iptables -A TFLAN -i %s -m mac --mac-source %s -j REJECT", LAN, e[i].mac);
    }
    for (int l = 0; l < 3; l++) if (used[l] && V.ifn[l][0]) {
        SH("iptables -A TFLAN -i %s -o %s -j ACCEPT", LAN, V.ifn[l]);
        SH("iptables -A TFLAN -i %s -o %s -m state --state RELATED,ESTABLISHED -j ACCEPT", V.ifn[l], LAN);
        SH("iptables -t nat -A TFLAN -o %s -j MASQUERADE", V.ifn[l]);
    }
    SH("iptables -I FORWARD 1 -j TFLAN");
    SH("iptables -t nat -I POSTROUTING 1 -j TFLAN");
    {
        const char *m[MANY];
        int k = 0;
        for (int i = 0; i < n; i++) if ((V.applied[i] & 1) || (strict && e[i].line >= 0)) m[k++] = e[i].mac;
        if (k) v6_on("TFLAN6", m, k);
    }
    for (int i = 0; i < n; i++) if (there[i]) {
        SH("ip rule add pref " PREF " from %s iif %s lookup %d", V.ip[i], LAN, TBASE + e[i].line);
        if (tool("conntrack")) SH("conntrack -D -s %s", V.ip[i]);      /* what was open goes on the old way otherwise */
    }
    if (fo >= 0) {                      /* after the devices set to a card, after the proxy (90): the rest; and what mihomo sends out bound to that card */
        SH("ip rule add pref 91 iif %s lookup %d", LAN, TBASE + fo);
        SH("ip rule add pref 92 oif %s lookup %d", V.ifn[fo], TBASE + fo);
        if (tool("conntrack") && V.lansub[0]) SH("conntrack -D -s %s", V.lansub);
    }
    if (strict && lined) hold(NULL, 0);
    snprintf(g_rules, sizeof g_rules, "%s", want);
    g_first = 0;
}

/* ------------------------------------------------ limits */

static void tc_off(void)
{
    while (!SH("iptables -D FORWARD -j TFLIM")) { }
    SH("iptables -F TFLIM"); SH("iptables -X TFLIM");
    v6_off("TFLIM6");
    if (!V.tc) return;
    SH("tc qdisc del dev %s root", LAN);
    SH("tc qdisc del dev %s ingress", LAN);
    unlink("/tmp/topflow-lan-shaped");
    V.shaped = 0;
    g_tc[0] = 0;
}
static void limits(void)
{
    char want[sizeof g_tc] = "", r[4096];
    ent_t e[MANY * 2];
    int n, any = 0;
    V.tc = tool("tc") != NULL;
    pthread_mutex_lock(&mu);
    n = C.n; memcpy(e, C.e, sizeof C.e);
    for (int k = 0; k < g_ncapped; k++) {       /* over the data cap: 1 Mbit/s, or less if set lower */
        int i;
        for (i = 0; i < n && strcasecmp(e[i].mac, g_capped[k]); i++) { }
        if (i == n) { if (n == MANY * 2) continue; memset(&e[n], 0, sizeof e[n]); snprintf(e[n].mac, sizeof e[n].mac, "%.17s", g_capped[k]); e[n].line = -1; n++; }
        if (!e[i].down || e[i].down > 1) e[i].down = 1;
        if (!e[i].up || e[i].up > 1) e[i].up = 1;
    }
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < n; i++) {
        V.applied[i] &= ~2;
        if ((!e[i].down && !e[i].up) || !V.tc || !leased(e[i].mac, V.ip[i])) continue;
        V.applied[i] |= 2; any = 1;
        snprintf(want + strlen(want), sizeof want - strlen(want), "%s:%d:%d ", V.ip[i], e[i].down, e[i].up);
    }
    if (!any) { if (V.shaped || g_tc[0]) tc_off(); return; }
    if (!strcmp(want, g_tc) && !sh(r, sizeof r, "tc qdisc show dev %s", LAN) && strstr(r, "htb 1:")) return;
    tc_off();
    V.shaped = 1;
    { int fd = open("/tmp/topflow-lan-shaped", O_WRONLY | O_CREAT | O_CLOEXEC, 0600); if (fd >= 0) close(fd); }     /* a later run takes it away again */
    SH("tc qdisc add dev %s root handle 1: htb default 999", LAN);
    SH("tc class add dev %s parent 1: classid 1:999 htb rate 10gbit", LAN);
    SH("iptables -N TFLIM");
    SH("iptables -I FORWARD 1 -j TFLIM");
    for (int i = 0; i < n; i++) if (V.applied[i] & 2) {
        if (e[i].down) {
            SH("tc class add dev %s parent 1: classid 1:%d htb rate %dmbit ceil %dmbit", LAN, 10 + i, e[i].down, e[i].down);
            SH("tc qdisc add dev %s parent 1:%d fq_codel", LAN, 10 + i);
            SH("tc filter add dev %s parent 1: protocol ip prio 1 u32 match ip dst %s/32 flowid 1:%d", LAN, V.ip[i], 10 + i);
        }
        if (e[i].up) {                  /* what it sends: dropped above the rate. hashlimit counts bytes */
            int kb = e[i].up * 125;
            if (SH("iptables -A TFLIM -i %s -s %s -m hashlimit --hashlimit-name tfu%d --hashlimit-mode srcip --hashlimit-above %dkb/s --hashlimit-burst %dkb -j DROP", LAN, V.ip[i], i, kb, kb * 2)) {
                SH("tc qdisc add dev %s handle ffff: ingress", LAN);
                if (SH("tc filter add dev %s parent ffff: protocol ip prio 1 u32 match ip src %s/32 police rate %dmbit burst %dk drop flowid :1", LAN, V.ip[i], e[i].up, e[i].up * 16 > 64 ? e[i].up * 16 : 64)) V.applied[i] &= ~2;
            }
        }
    }
    {                                   /* the limits go by the IPv4 address: IPv6 would pass them by */
        const char *m[MANY * 2];
        int k = 0;
        for (int i = 0; i < n; i++) if (V.applied[i] & 2) m[k++] = e[i].mac;
        if (k) v6_on("TFLIM6", m, k);
    }
    snprintf(g_tc, sizeof g_tc, "%s", want);
}

/* ------------------------------------------------ 平摊到几张卡 */

static void bal_off(void)
{
    while (!SH("iptables -t mangle -D PREROUTING -i %s -j TFBAL", LAN)) { }
    SH("iptables -t mangle -F TFBAL"); SH("iptables -t mangle -X TFBAL");
    for (int i = 0; i < 8 && !SH("ip rule del pref " BPREF); i++) { }
    for (int l = 0; l < 3; l++) SH("ip route flush table %d", BBASE + l);
    while (!SH("iptables -D FORWARD -j TFBALF")) { }
    SH("iptables -F TFBALF"); SH("iptables -X TFBALF");
    while (!SH("iptables -t nat -D POSTROUTING -j TFBALN")) { }
    SH("iptables -t nat -F TFBALN"); SH("iptables -t nat -X TFBALN");
    v6_off("TFBAL6");
    g_bal[0] = 0;
    g_bon = 0;
}
static int ip_cmp(const void *a, const void *b) { return (int)(ntohl(inet_addr((const char *)a)) > ntohl(inet_addr((const char *)b))) - (int)(ntohl(inet_addr((const char *)a)) < ntohl(inet_addr((const char *)b))); }
static void bal(void)
{
    char want[sizeof g_bal] = "", ifn[3][24], r[4096], own[MANY][16], ips[MANY * 2][16];
    int w[3], mode, act = 0, last = -1, left = 100, nown = 0, nips = 0;
    pthread_mutex_lock(&mu);
    mode = g_bmode; memcpy(w, g_w, sizeof w);
    for (int i = 0; i < C.n; i++) if (C.e[i].line >= 0 && (V.applied[i] & 1)) snprintf(own[nown++], 16, "%s", V.ip[i]);    /* set to a card: theirs */
    pthread_mutex_unlock(&mu);
    if (mode == 1 && g_bfell) mode = 2;
    if (mode) for (int l = 0; l < 3; l++) { if (w[l] > 0 && !dev_line_ifname(l, ifn[l], sizeof ifn[0]) && ifn[l][0]) { act++; last = l; } else w[l] = 0; }
    if (!mode || act < 2) { if (g_bal[0] || g_bon) bal_off(); g_nb = 0; return; }
    lan_subnet();
    snprintf(want, sizeof want, "m%d %s ", mode, V.lansub);
    for (int l = 0; l < 3; l++) if (w[l]) snprintf(want + strlen(want), sizeof want - strlen(want), "%d:%d:%s ", l, w[l], ifn[l]);
    for (int k = 0; k < nown; k++) snprintf(want + strlen(want), sizeof want - strlen(want), "-%s ", own[k]);
    if (mode == 2) {                    /* the devices at home by address, shared out by weight in turn */
        char l[300], a[24];
        int cnt[3] = { 0 };
        FILE *f = fopen("/tmp/dhcp.leases", "re");
        while (f && nips < MANY * 2 && fgets(l, sizeof l, f)) {
            int k, mine = 0;
            if (sscanf(l, "%*s %*s %23s", a) != 1 || inet_addr(a) == INADDR_NONE) continue;
            for (k = 0; k < nown; k++) mine |= !strcmp(own[k], a);
            for (k = 0; k < nips && strcmp(ips[k], a); k++) { }
            if (!mine && k == nips) snprintf(ips[nips++], 16, "%.15s", a);
        }
        if (f) fclose(f);
        if ((f = fopen("/proc/net/arp", "re"))) {      /* and those with an address of their own */
            char fl[16], dv[24];
            while (nips < MANY * 2 && fgets(l, sizeof l, f)) {
                int k, mine = 0;
                if (sscanf(l, "%23s %*s %15s %*s %*s %23s", a, fl, dv) != 3 || strcmp(dv, LAN) || !strcmp(fl, "0x0") || inet_addr(a) == INADDR_NONE) continue;
                for (k = 0; k < nown; k++) mine |= !strcmp(own[k], a);
                for (k = 0; k < nips && strcmp(ips[k], a); k++) { }
                if (!mine && k == nips) snprintf(ips[nips++], 16, "%.15s", a);
            }
            fclose(f);
        }
        qsort(ips, (size_t)nips, sizeof ips[0], ip_cmp);
        g_nb = 0;
        for (int k = 0; k < nips; k++) {
            int best = -1;
            double bv = -1e9;
            for (int x = 0; x < 3; x++) if (w[x]) { double v = w[x] / 100.0 * (k + 1) - cnt[x]; if (v > bv) { bv = v; best = x; } }
            cnt[best]++;
            snprintf(g_bdev[g_nb], 16, "%.15s", ips[k]); g_bline[g_nb++] = best;
            snprintf(want + strlen(want), sizeof want - strlen(want), "%s>%d ", ips[k], best);
        }
    }
    if (!strcmp(want, g_bal) && !sh(r, sizeof r, "iptables -t mangle -S TFBAL") && strstr(r, "CONNMARK")) return;
    bal_off();
    for (int l = 0; l < 3; l++) if (w[l]) {
        if (V.lansub[0]) SH("ip route replace %s dev %s table %d", V.lansub, LAN, BBASE + l);
        SH("ip route replace default dev %s table %d", ifn[l], BBASE + l);
        SH("ip rule add pref " BPREF " fwmark 0x%x/0x%x lookup %d", (l + 1) << 24, BMASK, BBASE + l);
        loose(ifn[l]);
    }
    SH("iptables -N TFBALF"); SH("iptables -t nat -N TFBALN");
    for (int l = 0; l < 3; l++) if (w[l]) {
        SH("iptables -A TFBALF -i %s -o %s -j ACCEPT", LAN, ifn[l]);
        SH("iptables -A TFBALF -i %s -o %s -m state --state RELATED,ESTABLISHED -j ACCEPT", ifn[l], LAN);
        SH("iptables -t nat -A TFBALN -o %s -j MASQUERADE", ifn[l]);
    }
    SH("iptables -I FORWARD 1 -j TFBALF");
    SH("iptables -t nat -I POSTROUTING 1 -j TFBALN");
    SH("iptables -t mangle -N TFBAL");
    if (V.lansub[0]) SH("iptables -t mangle -A TFBAL -d %s -j RETURN", V.lansub);
    SH("iptables -t mangle -A TFBAL -j CONNMARK --restore-mark --nfmask 0x%x --ctmask 0x%x", BMASK, BMASK);
    SH("iptables -t mangle -A TFBAL -m mark ! --mark 0/0x%x -j RETURN", BMASK);
    SH("iptables -t mangle -A TFBAL -m conntrack ! --ctstate NEW -j RETURN");
    for (int k = 0; k < nown; k++) SH("iptables -t mangle -A TFBAL -s %s -j RETURN", own[k]);
    if (mode == 1) {
        for (int l = 0; l < 3; l++) if (w[l]) {
            if (l == last) { SH("iptables -t mangle -A TFBAL -m mark --mark 0/0x%x -j MARK --set-xmark 0x%x/0x%x", BMASK, (l + 1) << 24, BMASK); break; }
            if (SH("iptables -t mangle -A TFBAL -m mark --mark 0/0x%x -m statistic --mode random --probability %.4f -j MARK --set-xmark 0x%x/0x%x", BMASK, (double)w[l] / left, (l + 1) << 24, BMASK)) {
                g_bfell = 1;            /* no statistic match in this system: by device instead */
                life_note("系统不支持按连接分流，已改为按设备分流");
                bal_off();
                return;
            }
            left -= w[l];
        }
    } else for (int k = 0; k < g_nb; k++) SH("iptables -t mangle -A TFBAL -s %s -j MARK --set-xmark 0x%x/0x%x", g_bdev[k], (g_bline[k] + 1) << 24, BMASK);
    SH("iptables -t mangle -A TFBAL -m mark ! --mark 0/0x%x -j CONNMARK --save-mark --nfmask 0x%x --ctmask 0x%x", BMASK, BMASK, BMASK);
    SH("iptables -t mangle -I PREROUTING 1 -i %s -j TFBAL", LAN);
    v6_on("TFBAL6", NULL, -1);          /* everyone at home by IPv4 while shared out */
    snprintf(g_bal, sizeof g_bal, "%s", want);
    g_bon = 1;
}

static void *worker(void *x)
{
    (void)x;
    for (;;) {
        struct timespec t;
        rules();
        limits();
        bal();
        pthread_mutex_lock(&mu);
        clock_gettime(CLOCK_MONOTONIC, &t);
        t.tv_sec += 10;
        while (!poke) if (pthread_cond_timedwait(&cv, &mu, &t)) break;
        poke = 0;
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}

void lan_start(const char *home)
{
    pthread_t t;
    pthread_condattr_t a;
#ifdef LINK_TEST
    if (getenv("PROXY_LAN")) snprintf(LAN, sizeof LAN, "%s", getenv("PROXY_LAN"));
#endif
    snprintf(g_conf, sizeof g_conf, "%s/lan.json", home);
    load();
    V.tc = tool("tc") != NULL;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &a);
    if (!proxy_strict()) rules_off();   /* what an older run left; strictly it stays until the new ones are written */
    hold(NULL, 0);
    bal_off();
    if (!access("/tmp/topflow-lan-shaped", F_OK)) tc_off(); else { while (!SH("iptables -D FORWARD -j TFLIM")) { } SH("iptables -F TFLIM"); SH("iptables -X TFLIM"); v6_off("TFLIM6"); }
    if (pthread_create(&t, NULL, worker, NULL) == 0) pthread_detach(t);
}

static ent_t *find(const char *mac, int make)   /* mu held */
{
    for (int i = 0; i < C.n; i++) if (!strcasecmp(C.e[i].mac, mac)) return &C.e[i];
    if (!make || C.n == MANY) return NULL;
    memset(&C.e[C.n], 0, sizeof C.e[0]);
    snprintf(C.e[C.n].mac, 18, "%s", mac);
    for (char *c = C.e[C.n].mac; *c; c++) if (*c >= 'A' && *c <= 'F') *c += 32;
    C.e[C.n].line = -1;
    return &C.e[C.n++];
}
static void tidy(void)                  /* mu held: an entry that does nothing goes */
{
    for (int i = 0; i < C.n; ) if (C.e[i].line < 0 && !C.e[i].down && !C.e[i].up) { memmove(&C.e[i], &C.e[i + 1], sizeof C.e[0] * (size_t)(C.n - i - 1)); C.n--; } else i++;
}

int lan_post(const char *path, cJSON *body, const char **why)
{
    cJSON *m = cJSON_GetObjectItemCaseSensitive(body, "mac"), *l = cJSON_GetObjectItemCaseSensitive(body, "line"),
          *d = cJSON_GetObjectItemCaseSensitive(body, "down"), *u = cJSON_GetObjectItemCaseSensitive(body, "up");
    ent_t *e;
    int rc = 0;
    if (strcmp(path, "/lan/balance") && (!cJSON_IsString(m) || strlen(m->valuestring) != 17 || strspn(m->valuestring, "0123456789abcdefABCDEF:") != 17)) { *why = "缺少设备参数"; return 400; }
    pthread_mutex_lock(&mu);
    if (!strcmp(path, "/lan/line") && cJSON_IsNumber(l) && l->valueint >= -1 && l->valueint <= 2) {
        if (!(e = find(m->valuestring, l->valueint >= 0))) { if (l->valueint >= 0) { *why = "最多 32 台"; rc = 409; } }
        else { e->line = l->valueint; life_note(e->line < 0 ? "一台设备已改为跟随分流" : "一台设备已改为仅使用卡 %d", e->line + 1); }
    } else if (!strcmp(path, "/lan/limit") && cJSON_IsNumber(d) && cJSON_IsNumber(u) && d->valueint >= 0 && d->valueint <= 1000 && u->valueint >= 0 && u->valueint <= 1000) {
        if (!tool("tc") && (d->valueint || u->valueint)) { *why = "系统缺少 tc，无法限速"; rc = 409; }
        else if (!(e = find(m->valuestring, d->valueint || u->valueint))) { if (d->valueint || u->valueint) { *why = "最多 32 台"; rc = 409; } }
        else { e->down = d->valueint; e->up = u->valueint; }
    } else if (!strcmp(path, "/lan/balance") && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(body, "mode"))) {
        int v = cJSON_GetObjectItemCaseSensitive(body, "mode")->valueint;
        if (v < 0 || v > 2) { *why = "分流方式不存在"; rc = 400; }
        else { if (v != g_bmode) life_note(v ? "分流：多卡均衡，%s" : "多卡均衡已关闭", v == 1 ? "按连接分" : "按设备分"); g_bmode = v; if (v == 1) g_bfell = 0; }
    } else { *why = "功能不存在或内容不完整"; rc = 404; }
    if (!rc) { tidy(); save(); poke = 1; pthread_cond_signal(&cv); }
    pthread_mutex_unlock(&mu);
    if (!rc) for (int i = 0; i < 30; i++) { nap(100); pthread_mutex_lock(&mu); int p = poke; pthread_mutex_unlock(&mu); if (!p) break; }
    if (!rc) nap(200);                  /* the worker has started on it; the answer shows where it got */
    return rc;
}

int lan_share(int mode)                 /* 平摊: 0 off, 1 by connection, 2 by device, -1 only asks. What it was */
{
    int was;
    pthread_mutex_lock(&mu); was = g_bmode; pthread_mutex_unlock(&mu);
    if (mode >= 0 && mode != was) { const char *why; cJSON *b = cJSON_CreateObject(); cJSON_AddNumberToObject(b, "mode", mode); (void)lan_post("/lan/balance", b, &why); cJSON_Delete(b); }
    return was;
}
int lan_line(const char *mac)
{
    int l;
    pthread_mutex_lock(&mu); { ent_t *e = find(mac, 0); l = e ? e->line : -1; } pthread_mutex_unlock(&mu);
    return l;
}

int lan_lined(void) { int k = 0; pthread_mutex_lock(&mu); for (int i = 0; i < C.n; i++) k += C.e[i].line >= 0; pthread_mutex_unlock(&mu); return k; }
int lan_ready(void) { return !g_first; }
void lan_again(void) { pthread_mutex_lock(&mu); poke = 1; pthread_cond_signal(&cv); pthread_mutex_unlock(&mu); }

cJSON *lan_state(void)
{
    cJSON *o = cJSON_CreateObject(), *a, *q;
    pthread_mutex_lock(&mu);
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddBoolToObject(o, "tc", V.tc);
    a = cJSON_AddArrayToObject(o, "devices");
    for (int i = 0; i < C.n; i++) {
        cJSON *q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "mac", C.e[i].mac);
        cJSON_AddNumberToObject(q, "line", C.e[i].line);
        cJSON_AddNumberToObject(q, "down", C.e[i].down);
        cJSON_AddNumberToObject(q, "up", C.e[i].up);
        cJSON_AddBoolToObject(q, "routed", (V.applied[i] & 1) != 0);
        cJSON_AddBoolToObject(q, "limited", (V.applied[i] & 2) != 0);
        cJSON_AddItemToArray(a, q);
    }
    q = cJSON_AddObjectToObject(o, "balance");
    cJSON_AddNumberToObject(q, "mode", g_bmode);
    cJSON_AddBoolToObject(q, "on", g_bon);
    cJSON_AddBoolToObject(q, "fell", g_bfell);
    cJSON_AddStringToObject(q, "why", g_bmode && !g_bon ? g_wwhy : "");
    a = cJSON_AddArrayToObject(q, "weights");
    for (int l = 0; l < 3; l++) cJSON_AddItemToArray(a, cJSON_CreateNumber(g_w[l]));
    a = cJSON_AddArrayToObject(q, "devices");
    for (int k = 0; g_bon && g_bmode == 2 && k < g_nb; k++) { cJSON *d = cJSON_CreateObject(); cJSON_AddStringToObject(d, "ip", g_bdev[k]); cJSON_AddNumberToObject(d, "line", g_bline[k]); cJSON_AddItemToArray(a, d); }
    pthread_mutex_unlock(&mu);
    return o;
}

void lan_weights(const int w[3], const char *why)
{
    pthread_mutex_lock(&mu);
    if (memcmp(w, g_w, sizeof g_w) || strcmp(why, g_wwhy)) {
        memcpy(g_w, w, sizeof g_w);
        snprintf(g_wwhy, sizeof g_wwhy, "%s", why);
        if (g_bmode) { poke = 1; pthread_cond_signal(&cv); }
    }
    pthread_mutex_unlock(&mu);
}

void lan_failover(int line, int avoid)
{
    pthread_mutex_lock(&mu);
    g_fo = line >= 0 && line < 3 ? line : -1;
    g_avoid = g_fo >= 0 ? avoid : -1;
    poke = 1;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

void lan_cap(const char *mac, int on)
{
    int k;
    pthread_mutex_lock(&mu);
    for (k = 0; k < g_ncapped && strcasecmp(g_capped[k], mac); k++) { }
    if (on && k == g_ncapped && g_ncapped < MANY) { snprintf(g_capped[g_ncapped++], 18, "%s", mac); poke = 1; }
    if (!on && k < g_ncapped) { memmove(g_capped[k], g_capped[k + 1], (size_t)(g_ncapped - k - 1) * 18); g_ncapped--; poke = 1; }
    if (poke) pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}
