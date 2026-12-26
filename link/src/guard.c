/* SPDX-License-Identifier: MIT
 * The door to the internet side. SSH, ADB over the network, the vendor's web page and services and our own port listen
 * on every address, IPv6 too; whether a card's network can reach them was up to the vendor's firewall alone. This is a
 * second one that does not depend on it: chain TFWAN, on INPUT, for every interface that has a default route (any table,
 * both families), so a hotel's Wi-Fi or cable counts as well. Answers, forwarded traffic, port forwarding (those go by
 * FORWARD), ping, DHCP and IPv6 neighbour discovery are not touched. The 4G modules' own addresses may still call.
 * Looked at every 20 seconds: interfaces come and go, and the vendor's firewall may be loaded anew.
 *
 * Services of others: a rooted device collects programs (a download manager, a web panel) that run as root and listen
 * for the whole home network, some without a password; a web page opened at home can reach those too. They are found by
 * where their program or script lies, told in the log once, listed in GET /guard, and shut to all but this device when
 * the user says so: chain TFSVC, on INPUT for what does not come over lo, on OUTPUT for mihomo, which connects for
 * others. None is shut or stopped unasked. */
#define _GNU_SOURCE
#include "guard.h"
#include "cfg.h"
#include "jsint.h"
#include "life.h"
#include "net.h"
#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MANY 16
#define MODULES "192.168.56.0/23"
#define UDP "53,69,137:138,161,1900,5351,5353"
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char OUT[MANY][16], LAN[16] = "br-lan";
static int n_out;
static pthread_mutex_t rl = PTHREAD_MUTEX_INITIALIZER;     /* writing TFSVC */

static const char *tool(const char *n)
{
    static const char *const DIR[] = { "/usr/sbin", "/sbin", "/usr/bin", "/bin" };
    static __thread char p[64];
    for (size_t i = 0; i < sizeof DIR / sizeof DIR[0]; i++) { snprintf(p, sizeof p, "%s/%s", DIR[i], n); if (!access(p, X_OK)) return p; }
    return NULL;
}
static int sh(char *out, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int sh(char *out, size_t cap, const char *fmt, ...)
{
    char line[300], drop[512], *argv[32], *s_ = NULL;
    int n = 0;
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    for (char *w = strtok_r(line, " ", &s_); w && n < 31; w = strtok_r(NULL, " ", &s_)) argv[n++] = w;
    argv[n] = NULL;
    if (!n || !(argv[0] = (char *)tool(argv[0]))) return -1;
    return run_read(argv, out ? out : drop, out ? cap : sizeof drop, 8) >= 0 ? 0 : -1;
}
#define SH(...) sh(NULL, 0, __VA_ARGS__)

static int home(const char *d) { return !strcmp(d, "lo") || !strcmp(d, LAN) || !strncmp(d, "br-lan", 6) || !strncmp(d, "br-guest", 8) || !strncmp(d, "tfproxy", 7); }

/* The interfaces with a default route; the order does not matter to who compares: they are kept sorted */
static int look(char o[MANY][16])
{
    static char r[65536];               /* the worker's alone */
    int n = 0;
    for (int six = 0; six < 2; six++) {
        if (sh(r, sizeof r, six ? "ip -6 route show table all" : "ip route show table all")) { if (!six) return -1; continue; }
        for (char *p = r, *e; *p; p = e) {
            char d[16] = "", *q;
            int k;
            e = p + strcspn(p, "\n");
            if (*e) *e++ = 0;
            if (strncmp(p, "default ", 8) || !(q = strstr(p, " dev ")) || sscanf(q, " dev %15s", d) != 1 || home(d) || strspn(d, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != strlen(d)) continue;
            for (k = 0; k < n && strcmp(o[k], d) < 0; k++) { }
            if (n == MANY || (k < n && !strcmp(o[k], d))) continue;
            memmove(o[k + 1], o[k], 16 * (size_t)(n - k));
            memcpy(o[k], d, 16);
            n++;
        }
    }
    return n;
}

int guard_outside(const char *ifn)
{
    int yes = !strncmp(ifn, "rmnet", 5) || !strncmp(ifn, "V3E", 3);     /* the cards, also before the first look */
    pthread_mutex_lock(&mu);
    for (int i = 0; i < n_out; i++) yes |= !strcmp(OUT[i], ifn);
    pthread_mutex_unlock(&mu);
    return yes;
}

static int rules(const char *t, char o[MANY][16], int n)
{
    int bad = 0;
    SH("%s -N TFWAN", t);
    bad |= SH("%s -F TFWAN", t);
    if (!strcmp(t, "iptables")) SH("%s -A TFWAN -i V3E+ -s " MODULES " -j RETURN", t);
    for (int i = 0; i < n; i++) {
        bad |= SH("%s -A TFWAN -i %s -p tcp --syn -j DROP", t, o[i]);
        if (SH("%s -A TFWAN -i %s -p udp -m multiport --dports " UDP " -j DROP", t, o[i])) bad |= SH("%s -A TFWAN -i %s -p udp --dport 53 -j DROP", t, o[i]);
    }
    return bad;
}
/* First on INPUT: whatever the vendor lets in below it does not count. Ours that are put before it are all for LAN */
static int hooked(const char *t) { return !SH("%s -C INPUT -j TFWAN", t); }

/* ------------------------------------------------ services of others */

#define SVC 24
typedef struct { int port, uid, open; char name[32], file[128]; } svc_t;       /* open: it answers without a password, as far as is known */
typedef struct { unsigned long inode; int port; } sock_t;
static svc_t SV[SVC];
static int n_sv, g_seen_once, BLOCK[SVC], n_block;
static const char *const OURS[] = { "/data/topflow_ui/", "/data/plugins/zwrt-devui/", "/data/zwrt-datad/" };
static const char *const PLACES[] = { "/data/", "/tmp/", "/mnt/", "/home/", "/root/", "/opt/", "/media/", "/cache/", "/overlay/", "/var/tmp/" };
static const char *const KNOWN[] = { "aria2c", "ttyd", "ufi-tools", "frpc", "frps", "filebrowser", "alist", "socat", "transmission-daemon", "smbd" };

static int among(const char *p, const char *const *l, size_t n) { for (size_t i = 0; i < n; i++) if (!strncmp(p, l[i], strlen(l[i]))) return 1; return 0; }
static int is_ours(const char *p)
{
#ifdef LINK_TEST
    if (getenv("GUARD_OURS") && !strncmp(p, getenv("GUARD_OURS"), strlen(getenv("GUARD_OURS")))) return 1;
#endif
    return among(p, OURS, sizeof OURS / sizeof OURS[0]);
}
static int elsewhere(const char *p) { return !is_ours(p) && among(p, PLACES, sizeof PLACES / sizeof PLACES[0]); }

static int listening(sock_t *o, int cap)        /* TCP, on more than loopback */
{
    int n = 0;
    for (int six = 0; six < 2; six++) {
        FILE *f = fopen(six ? "/proc/net/tcp6" : "/proc/net/tcp", "re");
        char l[400], a[40];
        unsigned port, st;
        unsigned long ino;
        if (!f) continue;
        while (n < cap && fgets(l, sizeof l, f)) {
            if (sscanf(l, " %*d: %39[0-9A-Fa-f]:%x %*[0-9A-Fa-f]:%*x %x %*s %*s %*s %*s %*s %lu", a, &port, &st, &ino) != 4 || st != 10) continue;
            if (six ? !strcasecmp(a, "00000000000000000000000001000000") || (!strncasecmp(a, "0000000000000000FFFF0000", 24) && !strcasecmp(a + 30, "7F")) : !strcasecmp(a + 6, "7F")) continue;
            o[n].inode = ino; o[n++].port = (int)port;
        }
        fclose(f);
    }
    return n;
}

/* Whose program is this? 1 somebody else's: the file, or for an interpreter its script, lies where the system has nothing */
static int foreign(const char *pid, char name[32], char file[128])
{
    static const char *const RUNS[] = { "sh", "ash", "bash", "dash", "busybox", "lua", "python", "node", "perl", "php", "ruby", "java", "app_process", "uhttpd" };
    char p[300], exe[256], cmd[1024], cwd[256], *b;
    ssize_t n;
    FILE *f;
    size_t got = 0;
    int runs = 0;
    snprintf(p, sizeof p, "/proc/%s/exe", pid);
    if ((n = readlink(p, exe, sizeof exe - 1)) <= 0) return 0;
    exe[n] = 0;
    if ((b = strstr(exe, " (deleted)"))) *b = 0;
    if (is_ours(exe)) return 0;
    b = strrchr(exe, '/') ? strrchr(exe, '/') + 1 : exe;
    snprintf(name, 32, "%.31s", b); snprintf(file, 128, "%.127s", exe);
    for (size_t i = 0; i < sizeof RUNS / sizeof RUNS[0]; i++) { size_t k = strlen(RUNS[i]); runs |= !strncmp(b, RUNS[i], k) && (!b[k] || isdigit((unsigned char)b[k]) || b[k] == '.'); }
    if (runs) {
        snprintf(p, sizeof p, "/proc/%s/cmdline", pid);
        if ((f = fopen(p, "re"))) { got = fread(cmd, 1, sizeof cmd - 1, f); fclose(f); }
        cmd[got] = 0;
        snprintf(p, sizeof p, "/proc/%s/cwd", pid);
        n = readlink(p, cwd, sizeof cwd - 1); cwd[n > 0 ? n : 0] = 0;
        for (size_t i = strlen(cmd) + 1; i < got; i += strlen(cmd + i) + 1) {
            char full[600];
            const char *w = cmd + i;
            if (*w == '-' || !*w) continue;
            snprintf(full, sizeof full, "%s%s%s", *w == '/' ? "" : cwd, *w == '/' ? "" : "/", w);
            if (is_ours(full)) return 0;
            if (!elsewhere(full) || access(full, F_OK)) continue;
            snprintf(name, 32, "%.31s", strrchr(full, '/') + 1); snprintf(file, 128, "%.127s", full);
            return 1;
        }
    }
    if (elsewhere(exe)) return 1;
    snprintf(p, sizeof p, "/overlay/upper%s", exe);         /* put into the system later */
    if (!access(p, F_OK)) return 1;
    for (size_t i = 0; i < sizeof KNOWN / sizeof KNOWN[0]; i++) if (!strcmp(b, KNOWN[i])) return 1;
    return 0;
}

static void find(void)                  /* the worker's alone; the list is swapped under mu */
{
    static sock_t so[256];
    svc_t v[SVC], t;
    int n = 0, ns = listening(so, 256);
    DIR *d = opendir("/proc"), *fd;
    struct dirent *e, *q;
    if (!d) return;
    memset(v, 0, sizeof v);
    while ((e = readdir(d))) {
        char p[300], l[64];
        unsigned long ino;
        if (!isdigit((unsigned char)e->d_name[0]) || !foreign(e->d_name, t.name, t.file)) continue;
        snprintf(p, sizeof p, "/proc/%.20s/fd", e->d_name);
        if (!(fd = opendir(p))) continue;
        while ((q = readdir(fd))) {
            ssize_t k;
            int i, at;
            snprintf(p, sizeof p, "/proc/%.20s/fd/%.20s", e->d_name, q->d_name);
            if ((k = readlink(p, l, sizeof l - 1)) <= 0) continue;
            l[k] = 0;
            if (sscanf(l, "socket:[%lu]", &ino) != 1) continue;
            for (i = 0; i < ns && so[i].inode != ino; i++) { }
            if (i == ns) continue;
            for (at = 0; at < n && v[at].port < so[i].port; at++) { }
            if (n == SVC || (at < n && v[at].port == so[i].port)) continue;
            memmove(v + at + 1, v + at, sizeof v[0] * (size_t)(n - at));
            v[at] = t; v[at].port = so[i].port; v[at].open = v[at].uid = 0;
            snprintf(p, sizeof p, "/proc/%.20s", e->d_name);
            { struct stat s; if (!stat(p, &s)) v[at].uid = (int)s.st_uid; }
            n++;
        }
        closedir(fd);
    }
    closedir(d);
    for (int i = 0; i < n; i++) if (!strcmp(v[i].name, "aria2c")) {     /* the one that can be asked, and does harm: it writes any file */
        char r[2048];
        v[i].open = local_http(v[i].port, "POST", "/jsonrpc", NULL, "{\"jsonrpc\":\"2.0\",\"id\":\"t\",\"method\":\"aria2.getVersion\"}", r, sizeof r, 1500) == 200 && strstr(r, "\"version\"");
    }
    {
        cJSON *seen = cfg_get("guard_seen");
        int more = 0;
        if (!cJSON_IsArray(seen)) { cJSON_Delete(seen); seen = cJSON_CreateArray(); }
        for (int i = 0; i < n; i++) {
            char k[48];
            cJSON *x;
            int had = 0;
            snprintf(k, sizeof k, "%s:%d", v[i].name, v[i].port);
            cJSON_ArrayForEach(x, seen) had |= cJSON_IsString(x) && !strcmp(x->valuestring, k);
            if (had) continue;
            while (cJSON_GetArraySize(seen) >= 40) cJSON_DeleteItemFromArray(seen, 0);
            cJSON_AddItemToArray(seen, cJSON_CreateString(k)); more = 1;
            life_note(v[i].open ? "发现第三方服务 %s（端口 %d），局域网设备无需密码即可使用" : "发现第三方服务 %s（端口 %d），局域网设备可访问", v[i].name, v[i].port);
        }
        if (more) (void)cfg_put("guard_seen", seen); else cJSON_Delete(seen);
    }
    pthread_mutex_lock(&mu); memcpy(SV, v, sizeof SV); n_sv = n; g_seen_once = 1; pthread_mutex_unlock(&mu);
}

static int vital(int port) { return port == 53 || port == 80 || port == 443 || port == 9460 || port == 9461 || port == 9470; }
static void blocks_in(void)             /* what the file says; it may be edited by hand or come from a backup */
{
    cJSON *a = cfg_get("guard_block"), *x;
    pthread_mutex_lock(&mu);
    n_block = 0;
    if (cJSON_IsArray(a)) cJSON_ArrayForEach(x, a) { int p = js_int(x); if (p > 0 && p < 65536 && !vital(p) && n_block < SVC) BLOCK[n_block++] = p; }
    pthread_mutex_unlock(&mu);
    cJSON_Delete(a);
}
static int shut(const char *t)          /* TFSVC as BLOCK says; nothing at all while there is none */
{
    int b[SVC], n, bad = 0, same = 0;
    char r[4096], want[4096] = "";
    pthread_mutex_lock(&mu); n = n_block; memcpy(b, BLOCK, sizeof b); pthread_mutex_unlock(&mu);
    if (sh(r, sizeof r, "%s -S TFSVC", t)) r[0] = 0;
    if (!n) {
        if (!r[0]) return 0;
        while (!SH("%s -D INPUT ! -i lo -j TFSVC", t)) { }
        while (!SH("%s -D OUTPUT -m owner --gid-owner %d -j TFSVC", t, SELF_GID)) { }
        SH("%s -F TFSVC", t); SH("%s -X TFSVC", t);
        return 0;
    }
    for (int i = 0; i < n; i++) { snprintf(want, sizeof want, "--dport %d ", b[i]); same += strstr(r, want) != NULL; }
    { int have = 0; for (char *p = r; (p = strstr(p, "--dport ")); p++) have++; same = same == n && have == n; }
    if (!same) {
        SH("%s -N TFSVC", t); bad |= SH("%s -F TFSVC", t);
        for (int i = 0; i < n; i++) bad |= SH("%s -A TFSVC -p tcp --dport %d -j REJECT --reject-with tcp-reset", t, b[i]);
    }
    if (SH("%s -C INPUT ! -i lo -j TFSVC", t)) bad |= SH("%s -I INPUT 1 ! -i lo -j TFSVC", t);
    if (SH("%s -C OUTPUT -m owner --gid-owner %d -j TFSVC", t, SELF_GID)) bad |= SH("%s -I OUTPUT 1 -m owner --gid-owner %d -j TFSVC", t, SELF_GID);
    return bad;
}

cJSON *guard_state(void)
{
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "services"), *q;
    pthread_mutex_lock(&mu);
    cJSON_AddBoolToObject(o, "ready", g_seen_once);
    for (int k = 0; k < n_sv + n_block; k++) {
        int port = k < n_sv ? SV[k].port : BLOCK[k - n_sv], cut = 0, known = 0;
        if (k >= n_sv) { for (int i = 0; i < n_sv; i++) known |= SV[i].port == port; if (known) continue; }      /* shut, and not running now: it can still be let in again */
        for (int i = 0; i < n_block; i++) cut |= BLOCK[i] == port;
        q = cJSON_CreateObject();
        cJSON_AddNumberToObject(q, "port", port);
        cJSON_AddStringToObject(q, "name", k < n_sv ? SV[k].name : "");
        cJSON_AddStringToObject(q, "file", k < n_sv ? SV[k].file : "");
        cJSON_AddBoolToObject(q, "running", k < n_sv);
        cJSON_AddBoolToObject(q, "root", k < n_sv && !SV[k].uid);
        cJSON_AddBoolToObject(q, "open", k < n_sv && SV[k].open);
        cJSON_AddBoolToObject(q, "blocked", cut);
        cJSON_AddItemToArray(a, q);
    }
    pthread_mutex_unlock(&mu);
    return o;
}

int guard_post(const char *path, cJSON *body, const char **why)
{
    cJSON *on = cJSON_GetObjectItemCaseSensitive(body, "block"), *a;
    int port = js_int(cJSON_GetObjectItemCaseSensitive(body, "port")), known = 0, n = 0, l[SVC + 1];
    static const char *const T[2] = { "iptables", "ip6tables" };
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    int bad = 0;
    if (strcmp(path, "/guard/service") || port < 1 || port > 65535 || !cJSON_IsBool(on)) { *why = "参数无效"; return 400; }
    pthread_mutex_lock(&one);
    pthread_mutex_lock(&mu);
    for (int i = 0; i < n_sv; i++) known |= SV[i].port == port;
    for (int i = 0; i < n_block; i++) if (BLOCK[i] != port) l[n++] = BLOCK[i];
    pthread_mutex_unlock(&mu);
    if (cJSON_IsTrue(on) && (!known || vital(port))) { pthread_mutex_unlock(&one); *why = "无法阻止此端口"; return 409; }
    if (cJSON_IsTrue(on)) { if (n == SVC) { pthread_mutex_unlock(&one); *why = "数量已达上限"; return 409; } l[n++] = port; }
    a = cJSON_CreateIntArray(l, n);
    if (cfg_put("guard_block", a)) { pthread_mutex_unlock(&one); *why = "保存失败，config.json 可能有误"; return 409; }
    blocks_in();
    pthread_mutex_lock(&rl);
    for (int k = 0; k < 2; k++) if (tool(T[k])) bad |= shut(T[k]) && !k;
    pthread_mutex_unlock(&rl);
    pthread_mutex_unlock(&one);
    if (bad) { *why = "防火墙规则写入失败，未生效"; return 500; }
    life_note(cJSON_IsTrue(on) ? "已阻止局域网访问端口 %d" : "已允许局域网访问端口 %d", port);
    return 0;
}

static void *worker(void *arg)
{
    static const char *const T[2] = { "iptables", "ip6tables" };
    static char now[MANY][16], had[2][MANY][16];
    int had_n[2] = { -1, -1 }, told = 0, turn = 0;
    (void)arg;
    for (;; sleep(20)) {
        if (turn++ % 3 == 0) find();
        blocks_in();
        pthread_mutex_lock(&rl); for (int k = 0; k < 2; k++) if (tool(T[k])) (void)shut(T[k]); pthread_mutex_unlock(&rl);
        int n = (memset(now, 0, sizeof now), look(now)), bad = 0;
        if (n < 0) continue;
        pthread_mutex_lock(&mu); memcpy(OUT, now, sizeof OUT); n_out = n; pthread_mutex_unlock(&mu);
        for (int k = 0; k < 2; k++) {
            char r[600];
            if (!tool(T[k])) { bad |= !k; continue; }
            if (had_n[k] != n || memcmp(had[k], now, sizeof now) || sh(r, sizeof r, "%s -S TFWAN 1", T[k]) || (n && !strstr(r, "-A"))) {
                if (rules(T[k], now, n)) { bad = 1; had_n[k] = -1; } else { had_n[k] = n; memcpy(had[k], now, sizeof now); }
            }
            if (!hooked(T[k])) bad |= SH("%s -I INPUT 1 -j TFWAN", T[k]);
        }
        if (bad && !told) { told = 1; life_note("防火墙规则写入失败，外网防护仅依赖原厂防火墙"); }
        if (!bad) told = 0;
    }
    return NULL;
}

void guard_start(void)
{
    pthread_t t;
#ifdef LINK_TEST
    if (getenv("PROXY_LAN")) snprintf(LAN, sizeof LAN, "%s", getenv("PROXY_LAN"));
    if (!getenv("GUARD_ON")) return;    /* the suites run in the computer's own network */
#endif
    if (!pthread_create(&t, NULL, worker, NULL)) pthread_detach(t);
}
