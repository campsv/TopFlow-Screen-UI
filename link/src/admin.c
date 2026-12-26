/* SPDX-License-Identifier: MIT
 * 管理后台. The pages are files in <home>/admin (installed with everything else); everything they show comes from the
 * same JSON the app and the screen use, and from here:
 *
 *   datad      /admin/state control ubus recovery history: passed on to zwrt-datad on this device with the caller's own
 *              token, because a page from port 9470 may not talk to another port.
 *   looking    /admin/sys routes dns core logs data: read from /proc, ip, iptables, the files here. Nothing changes.
 *   tools      ping, traceroute, a capture, a name asked: one at a time, by a card if wanted.
 *   升级       /admin/update: takes an install package, scripts/update.sh looks at it and installs it. It goes on while this
 *              program is replaced, so how far it is stands in files, and whichever version runs next reads them.
 *   检测       /admin/fetch gets one web page by a chosen way out, /admin/batch many at once with the time each took;
 *              the pages work out what the answers mean. Once a day the address of each way out is noted.
 *
 * Programs are started without a shell, with arguments that were looked at first. */
#define _GNU_SOURCE
#include "admin.h"
#include "care.h"
#include "dev.h"
#include "esim.h"
#include "life.h"
#include "net.h"
#include "proxy.h"
#include "stats.h"
#include "version.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
static char g_home[200], g_www[220];
static const char *const ID[3] = { "5G", "4G1", "4G2" };
enum { BY_NODE = 3, BY_RULES = 4 };     /* ways out: 0..2 the cards */
#define LAN "br-lan"

/* ------------------------------------------------ small things */

static long mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static long mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }
static void nap(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
static void put_s(cJSON *o, const char *k, const char *v) { cJSON_AddStringToObject(o, k, v ? v : ""); }
static void put_n(cJSON *o, const char *k, double v) { cJSON_AddNumberToObject(o, k, v); }
static void put_b(cJSON *o, const char *k, int v) { cJSON_AddBoolToObject(o, k, v); }
static const char *s_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static double n_of(cJSON *o, const char *k, double d) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : d; }
static int only(const char *s, const char *set) { return s[0] && strspn(s, set) == strlen(s); }
#define ALNUM "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
static int host_ok(const char *s) { return strlen(s) < 200 && s[0] != '-' && s[0] != '.' && only(s, ALNUM ".-_:"); }

static const char *tool(const char *name, char *o, size_t cap)
{
    static const char *const D[] = { "/sbin/", "/usr/sbin/", "/bin/", "/usr/bin/", "/data/bin/", "/usr/local/bin/" };
    for (size_t i = 0; i < sizeof D / sizeof D[0]; i++) { snprintf(o, cap, "%s%s", D[i], name); if (!access(o, X_OK)) return o; }
    o[0] = 0;
    return NULL;
}
static char *slurp(const char *path, size_t max, size_t *len)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    size_t n = 0, cap = 4096;
    char *b;
    if (fd < 0 || !(b = malloc(cap + 1))) { if (fd >= 0) close(fd); return NULL; }
    for (;;) {
        ssize_t r;
        if (n == cap) { char *c; if (cap >= max || !(c = realloc(b, cap * 2 + 1))) break; b = c; cap *= 2; }
        r = read(fd, b + n, cap - n);
        if (r <= 0) break;
        n += (size_t)r;
    }
    close(fd);
    b[n] = 0;
    if (len) *len = n;
    return b;
}
static cJSON *read_json(const char *name) { char p[260], *b; cJSON *o; snprintf(p, sizeof p, "%s/%s", g_home, name); b = slurp(p, 1 << 20, NULL); o = b ? cJSON_Parse(b) : NULL; free(b); return o; }
static int write_file(const char *name, const char *text)       /* whole or not at all, root only */
{
    char p[260], t[270];
    int fd, ok;
    size_t n = strlen(text);
    snprintf(p, sizeof p, "%s/%s", g_home, name); snprintf(t, sizeof t, "%s.new", p);
    if ((fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)) < 0) return -1;
    ok = write(fd, text, n) == (ssize_t)n && !fsync(fd);
    close(fd);
    if (!ok || rename(t, p)) { unlink(t); return -1; }
    return 0;
}
static int write_json(const char *name, cJSON *o) { char *b = cJSON_PrintUnformatted(o); int r = b ? write_file(name, b) : -1; free(b); return r; }

/* ------------------------------------------------ answers */

static int send_all(int fd, const char *b, size_t n)
{
    size_t at = 0;
    while (at < n) { ssize_t r = send(fd, b + at, n - at, MSG_NOSIGNAL); if (r <= 0) return -1; at += (size_t)r; }
    return 0;
}
#define SAFE "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n"
/* the pages run only their own scripts. They may talk to the few services that have to be asked by the browser itself
 * (which address and which name servers it shows), and show pictures from elsewhere */
#define CSP "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; font-src 'self'; manifest-src 'self'; img-src 'self' data: blob: https:; " \
            "connect-src 'self' http://edns.ip-api.com http://*.edns.ip-api.com https://bash.ws http://*.bash.ws https://*.bash.ws https://api.ipify.org https://1.1.1.1; form-action 'self'; base-uri 'none'; frame-ancestors 'none'\r\n"
static void reply(int fd, int code, const char *type, const char *extra, const char *b, size_t n)
{
    char h[1400];
    int l = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n%s" SAFE "Connection: close\r\n\r\n",
                     code, code == 200 ? "OK" : code == 304 ? "Not Modified" : code == 302 ? "Found" : code == 401 ? "Unauthorized" : code == 404 ? "Not Found" : code == 409 ? "Conflict" : "Error", type, n, extra);
    if (!send_all(fd, h, (size_t)l)) (void)send_all(fd, b, n);
}
#define JSON_T "application/json; charset=utf-8"
#define NOSTORE "Cache-Control: no-store\r\n"
static void text_json(int fd, int code, const char *b) { reply(fd, code, JSON_T, NOSTORE, b, strlen(b)); }
static void out(int fd, cJSON *o) { char *b = cJSON_PrintUnformatted(o); text_json(fd, b ? 200 : 500, b ? b : "{}"); free(b); cJSON_Delete(o); }
static void bad(int fd, int code, const char *why)
{
    cJSON *o = cJSON_CreateObject(); char *b;
    put_b(o, "ok", 0); put_s(o, "error", why);
    b = cJSON_PrintUnformatted(o); text_json(fd, code, b ? b : "{}"); free(b); cJSON_Delete(o);
}
static void fine(int fd) { text_json(fd, 200, "{\"ok\":true}"); }

/* ------------------------------------------------ the pages */

int admin_path(const char *p) { return !strcmp(p, "/") || !strcmp(p, "/favicon.ico") || (!strncmp(p, "/admin", 6) && (!p[6] || p[6] == '/')); }
static const char *type_of(const char *name)
{
    const char *e = strrchr(name, '.');
    static const char *const T[][2] = { { ".html", "text/html; charset=utf-8" }, { ".js", "application/javascript; charset=utf-8" }, { ".css", "text/css; charset=utf-8" }, { ".svg", "image/svg+xml" },
                                        { ".png", "image/png" }, { ".woff2", "font/woff2" }, { ".webmanifest", "application/manifest+json" }, { ".json", JSON_T } };
    for (size_t i = 0; e && i < sizeof T / sizeof T[0]; i++) if (!strcmp(e, T[i][0])) return T[i][1];
    return NULL;
}
/* /admin -> index.html; /admin/<name>.<a kind we know>. One folder, plain names: nothing else can be reached */
static const char *page_file(const char *path)
{
    const char *n = path + 7;
    if (!strcmp(path, "/admin") || !strcmp(path, "/admin/")) return "index.html";
    if (strncmp(path, "/admin/", 7) || !only(n, ALNUM "-_.") || n[0] == '.' || !type_of(n)) return NULL;
    return n;
}
int admin_open(const char *path) { return !strcmp(path, "/") || !strcmp(path, "/favicon.ico") || !strcmp(path, "/admin/login") || page_file(path) != NULL; }
static void page(int fd, const char *name)
{
    char p[300], ex[1200];
    size_t n = 0;
    char *b;
    snprintf(p, sizeof p, "%s/%s", g_www, name);
    if (!(b = slurp(p, 4 << 20, &n))) {
        const char *t = "<!DOCTYPE html><meta charset=UTF-8><meta name=viewport content=\"width=device-width\"><body style=\"font:16px/1.7 sans-serif;padding:28px\">设备缺少管理后台文件，请重新安装 TopFlow。";
        reply(fd, 404, "text/html; charset=utf-8", NOSTORE, t, strlen(t));
        return;
    }
    snprintf(ex, sizeof ex, "%s%s", "Cache-Control: no-cache\r\n", !strcmp(name, "index.html") ? CSP : "");
    reply(fd, 200, type_of(name), ex, b, n);
    free(b);
}

/* ------------------------------------------------ logging in, and what datad does */

static void b64(const char *s, char *o)
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = strlen(s);
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)(unsigned char)s[i] << 16 | (i + 1 < n ? (unsigned)(unsigned char)s[i + 1] << 8 : 0) | (i + 2 < n ? (unsigned char)s[i + 2] : 0);
        *o++ = A[v >> 18]; *o++ = A[v >> 12 & 63]; *o++ = i + 1 < n ? A[v >> 6 & 63] : '='; *o++ = i + 2 < n ? A[v & 63] : '=';
    }
    *o = 0;
}
static void login(int fd, cJSON *j)
{
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static long tries[6];               /* when the last wrong ones were: datad locks everyone out after more */
    const char *pw = s_of(j, "password");
    char plain[160], tok[260], *b;
    long t = mono();
    int code, n = 0;
    cJSON *r, *o;
    if (!pw[0] || strlen(pw) > 120) { bad(fd, 400, "请输入密码"); return; }
    pthread_mutex_lock(&mu);
    for (int i = 0; i < 6; i++) if (tries[i] && t - tries[i] < 60) n++;
    pthread_mutex_unlock(&mu);
    if (n >= 5) { bad(fd, 429, "密码错误次数过多，请 1 分钟后重试"); return; }
    if (!(b = malloc(16384))) { bad(fd, 500, "内存不足"); return; }
    snprintf(plain, sizeof plain, "admin:%s", pw);
    memcpy(tok, "Basic ", 6); b64(plain, tok + 6);
    code = local_http(9461, "POST", "/auth/login", tok, NULL, b, 16384, 12000);
    explicit_bzero(plain, sizeof plain); explicit_bzero(tok, sizeof tok);
    r = code == 200 ? cJSON_Parse(b) : NULL;
    if (s_of(r, "access_token")[0]) {
        o = cJSON_CreateObject(); put_b(o, "ok", 1); put_s(o, "token", s_of(r, "access_token")); put_n(o, "expires_in", n_of(r, "expires_in", 0)); out(fd, o);
    } else if (code == 401 || code == 403) {
        pthread_mutex_lock(&mu); memmove(tries + 1, tries, sizeof tries - sizeof tries[0]); tries[0] = t; pthread_mutex_unlock(&mu);
        bad(fd, 403, "密码错误。请输入原厂网页后台的登录密码，而非无线局域网密码");
    } else bad(fd, code == 429 ? 429 : 502, code == 429 ? "密码错误次数过多，请数分钟后重试" : code == 404 ? "zwrt-datad 版本过旧，请先更新" : "zwrt-datad 无响应，请稍后再试");
    explicit_bzero(b, 16384); free(b);
    cJSON_Delete(r);
}
static void pass_on(int fd, const char *method, const char *path, const char *token, const char *body, int ms)
{
    size_t cap = 768 * 1024;
    char *b = malloc(cap);
    int code = b ? local_http(9461, method, path, token[0] ? token : NULL, body, b, cap, ms) : 0;
    if (!code) bad(fd, 502, "zwrt-datad 无响应");
    else text_json(fd, code, b[0] ? b : "{}");
    free(b);
}

static void state_on(int fd, const char *token)     /* the state, with our own readings of the signal where its are old or empty */
{
    size_t cap = 768 * 1024;
    char *b = malloc(cap), *t = NULL;
    int code = b ? local_http(9461, "GET", "/state", token[0] ? token : NULL, NULL, b, cap, 8000) : 0;
    cJSON *s = code == 200 ? cJSON_Parse(b) : NULL;
    if (cJSON_IsObject(s)) {
        cJSON *n = dev_nets();
        dev_state_fix(s);
        cJSON_AddItemToObject(s, "cards", cJSON_DetachItemFromObject(n, "cards"));
        cJSON_Delete(n);
        t = cJSON_PrintUnformatted(s);
    }
    cJSON_Delete(s);
    if (!code) bad(fd, 502, "zwrt-datad 无响应");
    else text_json(fd, code, t ? t : b[0] ? b : "{}");
    cJSON_free(t);
    free(b);
}

/* ------------------------------------------------ 系统和服务 */

#define HIST 360                        /* every 10 s: an hour */
static struct { unsigned char cpu[HIST], mem[HIST]; int n, at; double now; } H;
typedef struct { int pid; long rss, start; unsigned long long ticks; float pct; char name[24], what; } proc_t;     /* what: 'm' mihomo, 'l' this, ... see SVC */
#define PROCS 40
static struct { proc_t p[PROCS]; int n, all; long at; } P;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static long g_seen;                     /* someone looks at the pages: the processes are only counted then */
static const struct { char what; const char *id, *name, *about; } SVC[] = {
    { 'l', "linkd", "topflow-linkd", "功能、数据和管理后台" }, { 'm', "mihomo", "mihomo", "分流和代理" }, { 's', "devui", "zwrt-devui", "设备屏幕" },
    { 'd', "datad", "zwrt-datad", "原厂数据转接" }, { 'n', "dnsmasq", "dnsmasq", "分配地址、域名解析" }, { 'b', "block", "dnsmasq 拦截", "广告和恶意网站" }, { 'h', "hostapd", "hostapd", "无线局域网" } };

static long mem_of(const char *key)     /* /proc/meminfo, KB */
{
    char l[120]; long v = 0; size_t k = strlen(key);
    FILE *f = fopen("/proc/meminfo", "re");
    while (f && fgets(l, sizeof l, f)) if (!strncmp(l, key, k) && l[k] == ':') { v = atol(l + k + 1); break; }
    if (f) fclose(f);
    return v;
}
static void sample(void)
{
    static unsigned long long was_all, was_idle;
    unsigned long long v[8] = { 0 }, all = 0, idle;
    long tot = mem_of("MemTotal"), av = mem_of("MemAvailable");
    FILE *f = fopen("/proc/stat", "re");
    if (f) { if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) < 4) v[0] = 0; fclose(f); }
    for (int i = 0; i < 8; i++) all += v[i];
    idle = v[3] + v[4];
    pthread_mutex_lock(&mu);
    if (was_all && all > was_all) {
        H.now = 100.0 * (1 - (double)(idle - was_idle) / (double)(all - was_all));
        if (H.now < 0) H.now = 0;
        H.cpu[H.at] = (unsigned char)(H.now + .5); H.mem[H.at] = (unsigned char)(tot > 0 ? 100 * (tot - av) / tot : 0);
        H.at = (H.at + 1) % HIST; if (H.n < HIST) H.n++;
    }
    pthread_mutex_unlock(&mu);
    was_all = all; was_idle = idle;
}
static char kind_of(int pid, const char *comm)
{
    char p[40], c[300] = "";
    int fd; ssize_t n;
    if (!strncmp(comm, "topflow-linkd", 13) || pid == getpid()) return 'l';
    if (!strncmp(comm, "mihomo", 6)) return 'm';
    if (!strncmp(comm, "zwrt-devui", 10)) return 's';
    if (!strncmp(comm, "zwrt-datad", 10)) return 'd';
    if (!strncmp(comm, "hostapd", 7)) return 'h';
    if (strcmp(comm, "dnsmasq")) return 0;
    snprintf(p, sizeof p, "/proc/%d/cmdline", pid);
    if ((fd = open(p, O_RDONLY | O_CLOEXEC)) >= 0) { n = read(fd, c, sizeof c - 1); close(fd); for (ssize_t i = 0; i < n; i++) if (!c[i]) c[i] = ' '; }
    return strstr(c, "block/dnsmasq.conf") ? 'b' : 'n';
}
static void procs(void)                 /* the ones with the most memory, and the ones we know */
{
    static proc_t was[PROCS];
    static int nwas;
    static long was_ms;
    proc_t cur[PROCS];
    int n = 0, all = 0;
    long ms = mono_ms(), page_kb = sysconf(_SC_PAGESIZE) / 1024, hz = sysconf(_SC_CLK_TCK);
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        char p[40], b[512], *c;
        proc_t x;
        int fd, lo = 0; ssize_t k;
        unsigned long long ut, st, start;
        long rss;
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        memset(&x, 0, sizeof x);
        x.pid = atoi(e->d_name);
        snprintf(p, sizeof p, "/proc/%d/stat", x.pid);
        if ((fd = open(p, O_RDONLY | O_CLOEXEC)) < 0) continue;
        k = read(fd, b, sizeof b - 1); close(fd);
        if (k <= 0) continue;
        b[k] = 0; all++;
        if (!(c = strrchr(b, ')')) || !strchr(b, '(')) continue;
        *c = 0; snprintf(x.name, sizeof x.name, "%.23s", strchr(b, '(') + 1);
        if (sscanf(c + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %*d %*d %*d %*d %llu %*u %ld", &ut, &st, &start, &rss) != 4 || rss <= 0) continue;
        x.rss = rss * page_kb; x.ticks = ut + st; x.start = (long)(start / (unsigned long long)hz); x.what = kind_of(x.pid, x.name);
        if (n < PROCS) { cur[n++] = x; continue; }
        for (int i = 1; i < n; i++) if (!cur[i].what && (cur[lo].what || cur[i].rss < cur[lo].rss)) lo = i;
        if (!cur[lo].what && (x.what || x.rss > cur[lo].rss)) cur[lo] = x;
    }
    if (d) closedir(d);
    for (int i = 0; i < n; i++) for (int k = 0; k < nwas; k++)
        if (was[k].pid == cur[i].pid && was[k].start == cur[i].start && ms > was_ms) cur[i].pct = (float)(100.0 * (double)(cur[i].ticks - was[k].ticks) / (double)hz / ((double)(ms - was_ms) / 1000));
    memcpy(was, cur, sizeof was); nwas = n; was_ms = ms;
    pthread_mutex_lock(&mu); memcpy(P.p, cur, sizeof cur); P.n = n; P.all = all; P.at = mono(); pthread_mutex_unlock(&mu);
}
static double dir_size(const char *path, int depth)
{
    DIR *d = opendir(path); struct dirent *e; double n = 0;
    while (d && (e = readdir(d))) {
        char p[400]; struct stat s;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || snprintf(p, sizeof p, "%s/%s", path, e->d_name) >= (int)sizeof p || lstat(p, &s)) continue;
        if (S_ISDIR(s.st_mode)) { if (depth < 5) n += dir_size(p, depth + 1); } else n += (double)s.st_size;
    }
    if (d) closedir(d);
    return n;
}
static void space(cJSON *a, const char *name, const char *path)
{
    struct statvfs v; cJSON *q;
    if (statvfs(path, &v) || !v.f_blocks) return;
    cJSON_AddItemToArray(a, q = cJSON_CreateObject());
    put_s(q, "name", name); put_n(q, "total", (double)v.f_blocks * (double)v.f_frsize); put_n(q, "free", (double)v.f_bavail * (double)v.f_frsize);
}
static void first_word(const char *path, char *o, size_t cap) { char *b = slurp(path, 4096, NULL); snprintf(o, cap, "%.*s", b ? (int)strcspn(b, "\n") : 0, b ? b : ""); free(b); }
static cJSON *sys(void)
{
    cJSON *o = cJSON_CreateObject(), *a, *b, *q;
    char t[160], ifn[3][24];
    struct utsname u;
    double load[3] = { 0 };
    pthread_mutex_lock(&mu);
    put_n(o, "cpu", H.now);
    a = cJSON_AddArrayToObject(o, "cpu_hist"); b = cJSON_AddArrayToObject(o, "mem_hist");
    for (int i = 0; i < H.n; i++) { int k = (H.at - H.n + i + HIST) % HIST; cJSON_AddItemToArray(a, cJSON_CreateNumber(H.cpu[k])); cJSON_AddItemToArray(b, cJSON_CreateNumber(H.mem[k])); }
    a = cJSON_AddArrayToObject(o, "procs");
    for (int i = 0; i < P.n; i++) { q = cJSON_CreateObject(); put_n(q, "pid", P.p[i].pid); put_s(q, "name", P.p[i].name); put_n(q, "rss", (double)P.p[i].rss * 1024); put_n(q, "cpu", P.p[i].pct); cJSON_AddItemToArray(a, q); }
    put_n(o, "proc_count", P.all);
    a = cJSON_AddArrayToObject(o, "services");
    first_word("/proc/uptime", t, sizeof t);
    for (size_t s = 0; s < sizeof SVC / sizeof SVC[0]; s++) {
        int n = 0; double rss = 0, pct = 0; long first = 0;
        q = cJSON_CreateObject(); put_s(q, "id", SVC[s].id); put_s(q, "name", SVC[s].name); put_s(q, "about", SVC[s].about);
        for (int i = 0; i < P.n; i++) if (P.p[i].what == SVC[s].what) { n++; rss += (double)P.p[i].rss * 1024; pct += P.p[i].pct; if (!first || P.p[i].start < first) first = P.p[i].start; }
        put_n(q, "count", n); put_n(q, "rss", rss); put_n(q, "cpu", pct); put_n(q, "up", n ? atof(t) - (double)first : 0);
        cJSON_AddItemToArray(a, q);
    }
    pthread_mutex_unlock(&mu);
    put_n(o, "uptime", atof(t));
    put_n(o, "cores", (double)sysconf(_SC_NPROCESSORS_ONLN));
    put_n(o, "mem_total", (double)mem_of("MemTotal") * 1024); put_n(o, "mem_avail", (double)mem_of("MemAvailable") * 1024);
    first_word("/proc/sys/net/netfilter/nf_conntrack_count", t, sizeof t); put_n(o, "conns", t[0] ? atof(t) : -1);
    first_word("/proc/sys/net/netfilter/nf_conntrack_max", t, sizeof t); put_n(o, "conns_max", atof(t));
    if (getloadavg(load, 3) == 3) { a = cJSON_AddArrayToObject(o, "load"); for (int i = 0; i < 3; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber(load[i])); }
    if (!uname(&u)) { snprintf(t, sizeof t, "%.40s %.60s", u.sysname, u.release); put_s(o, "kernel", t); put_s(o, "arch", u.machine); }
    a = cJSON_AddArrayToObject(o, "space");
    space(a, "数据分区", g_home); space(a, "临时内存盘", "/tmp");
    put_n(o, "home_size", dir_size(g_home, 0));
    for (int i = 0; i < 3; i++) if (dev_line_ifname(i, ifn[i], sizeof ifn[i])) ifn[i][0] = 0;
    a = cJSON_AddArrayToObject(o, "ifs");
    {
        struct ifaddrs *all = NULL, *i;
        DIR *d = opendir("/sys/class/net"); struct dirent *e;
        (void)getifaddrs(&all);
        while (d && (e = readdir(d))) {
            char p[300], ip[64] = ""; int line = -1;
            if (e->d_name[0] == '.' || !strcmp(e->d_name, "lo") || strlen(e->d_name) > 15) continue;
            for (int k = 0; k < 3; k++) if (!strcmp(ifn[k], e->d_name)) line = k;
            for (i = all; i; i = i->ifa_next) if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, e->d_name)) { inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr, ip, sizeof ip); break; }
            snprintf(p, sizeof p, "/sys/class/net/%s/operstate", e->d_name); first_word(p, t, sizeof t);
            if (!ip[0] && line < 0 && strcmp(t, "up")) continue;
            q = cJSON_CreateObject(); put_s(q, "name", e->d_name); put_n(q, "line", line); put_s(q, "ip", ip); put_s(q, "state", t);
            snprintf(p, sizeof p, "/sys/class/net/%s/statistics/rx_bytes", e->d_name); first_word(p, t, sizeof t); put_n(q, "rx", atof(t));
            snprintf(p, sizeof p, "/sys/class/net/%s/statistics/tx_bytes", e->d_name); first_word(p, t, sizeof t); put_n(q, "tx", atof(t));
            cJSON_AddItemToArray(a, q);
        }
        if (d) closedir(d);
        if (all) freeifaddrs(all);
    }
    put_s(o, "linkd", LINK_VERSION); put_s(o, "admin", ADMIN_VERSION); put_s(o, "app", APP_VERSION);
    put_n(o, "now", (double)time(NULL)); put_n(o, "ms", (double)mono_ms()); put_b(o, "ok", 1);
    return o;
}
static int service(const char *id, const char **why)            /* start one again */
{
    char what = 0, t[60], out_[400];
    int pids[8], n = 0;
    for (size_t i = 0; i < sizeof SVC / sizeof SVC[0]; i++) if (!strcmp(SVC[i].id, id)) what = SVC[i].what;
    if (!what || what == 'h') { *why = "此服务不支持在此重新启动"; return 400; }
    procs();
    pthread_mutex_lock(&mu); for (int i = 0; i < P.n && n < 8; i++) if (P.p[i].what == what) pids[n++] = P.p[i].pid; pthread_mutex_unlock(&mu);
    if (what == 'l') { if (dev_busy()) { *why = "上一操作尚未完成"; return 409; } life_note("通过网页后台重新启动 topflow-linkd"); kill(getpid(), SIGTERM); return 0; }   /* the screen's program starts it again */
    if (what == 'n' || what == 'd') {
        char *argv[] = { t, "restart", NULL };
        snprintf(t, sizeof t, "/etc/init.d/%s", what == 'n' ? "dnsmasq" : "zwrt-datad");
        if (access(t, X_OK)) { *why = "此服务缺少启动脚本"; return 404; }
        (void)run_read(argv, out_, sizeof out_, 20);
    } else {
        if (!n) { *why = "服务当前未运行"; return 409; }
        for (int i = 0; i < n; i++) kill(pids[i], what == 's' ? SIGABRT : SIGTERM);   /* each has someone who starts it again */
    }
    life_note("通过网页后台重新启动 %s", what == 'n' ? "dnsmasq" : what == 'd' ? "zwrt-datad" : what == 's' ? "zwrt-devui" : what == 'm' ? "mihomo" : "拦截服务");
    return 0;
}

/* ------------------------------------------------ 路由和防火墙 */

static char *say(size_t cap, int secs, const char *prog, ...)   /* a program's output, to be freed; "" when it cannot */
{
    char t[60], *b = malloc(cap); char *argv[14]; int n = 1; va_list a;
    if (!b) return NULL;
    b[0] = 0;
    if (!(argv[0] = (char *)tool(prog, t, sizeof t))) return b;
    va_start(a, prog);
    while (n < 13 && (argv[n] = va_arg(a, char *))) n++;
    va_end(a);
    argv[n] = NULL;
    (void)run_read(argv, b, cap, secs);
    return b;
}
static void put_out(cJSON *o, const char *k, char *b) { put_s(o, k, b ? b : ""); free(b); }
static cJSON *routes(void)
{
    static const char *const T[] = { "5252", "5260", "5261", "5262", "5270", "5271", "5272", "5280", "5281", "5282" };
    cJSON *o = cJSON_CreateObject(), *q;
    put_out(o, "rules", say(32768, 5, "ip", "rule", "show", NULL));
    put_out(o, "rules6", say(32768, 5, "ip", "-6", "rule", "show", NULL));
    put_out(o, "main", say(32768, 5, "ip", "route", "show", NULL));
    q = cJSON_AddObjectToObject(o, "tables");
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) put_out(q, T[i], say(8192, 5, "ip", "route", "show", "table", T[i], NULL));
    q = cJSON_AddObjectToObject(o, "chains");           /* "table line", ours only */
    for (int six = 0; six < 2; six++) for (int k = 0; k < 3; k++) {
        static const char *const TB[] = { "filter", "nat", "mangle" };
        char *b = say(131072, 5, six ? "ip6tables" : "iptables", "-t", TB[k], "-S", NULL), *w, *l, *sv = NULL, key[24];
        if (!b) continue;
        w = b;
        {   /* keep what speaks of a TF chain */
            char *keep = strdup(b); size_t n = 0;
            for (l = keep ? strtok_r(keep, "\n", &sv) : NULL; l; l = strtok_r(NULL, "\n", &sv)) if (strstr(l, " TF")) { size_t m = strlen(l); memcpy(w + n, l, m); n += m; w[n++] = '\n'; }
            w[n] = 0; free(keep);
        }
        snprintf(key, sizeof key, "%s%s", six ? "6" : "", TB[k]);
        put_out(q, key, b);
    }
    q = cJSON_AddObjectToObject(o, "rp_filter");
    {
        char n[24], p[90], t[20];
        first_word("/proc/sys/net/ipv4/conf/all/rp_filter", t, sizeof t); put_n(q, "all", atof(t));
        for (int i = 0; i < 3; i++) if (!dev_line_ifname(i, n, sizeof n)) { snprintf(p, sizeof p, "/proc/sys/net/ipv4/conf/%s/rp_filter", n); first_word(p, t, sizeof t); put_n(q, ID[i], t[0] ? atof(t) : -1); }
    }
    put_b(o, "ok", 1);
    return o;
}

/* ------------------------------------------------ names */

typedef struct { int ms, rcode, n; char a[8][48]; } dns_t;      /* ms -1: no answer */
static void ask_name(const char *ip, int port, const char *ifn, const char *name, int type, dns_t *r)
{
    unsigned char q[320], b[1500];
    size_t n = 12;
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
    struct pollfd p;
    long t0;
    ssize_t got;
    int fd, at;
    memset(r, 0, sizeof *r); r->ms = -1;
    if (inet_pton(AF_INET, ip, &to.sin_addr) != 1 || (fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)) < 0) return;
    if (ifn && ifn[0]) (void)setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ifn, (socklen_t)strlen(ifn) + 1);
    memset(q, 0, 12); (void)!getrandom(q, 2, 0); q[2] = 1; q[5] = 1;
    for (const char *s = name; *s && n < 260; ) { size_t l = strcspn(s, "."); if (!l || l > 63) break; q[n++] = (unsigned char)l; memcpy(q + n, s, l); n += l; s += l; if (*s) s++; }
    q[n++] = 0; q[n++] = (unsigned char)(type >> 8); q[n++] = (unsigned char)type; q[n++] = 0; q[n++] = 1;
    t0 = mono_ms();
    if (connect(fd, (struct sockaddr *)&to, sizeof to) || send(fd, q, n, 0) != (ssize_t)n) { close(fd); return; }        /* connected: a closed port answers at once */
    for (;;) {
        int left = (int)(3000 - (mono_ms() - t0));
        p.fd = fd; p.events = POLLIN;
        if (left <= 0 || poll(&p, 1, left) != 1) { close(fd); return; }
        got = recv(fd, b, sizeof b, 0);
        if (got < 0 && errno != EINTR && errno != EAGAIN) { close(fd); return; }
        if (got >= 12 && b[0] == q[0] && b[1] == q[1]) break;
    }
    r->ms = (int)(mono_ms() - t0); r->rcode = b[3] & 15;
    close(fd);
    at = (int)n;                        /* past our question, repeated */
    for (int i = 0, m = b[6] << 8 | b[7]; i < m && at < got; i++) {
        int ty, len;
        while (at < got && b[at] && (b[at] & 0xc0) != 0xc0) at += b[at] + 1;
        at += at < got && b[at] ? 2 : 1;
        if (at + 10 > got) break;
        ty = b[at] << 8 | b[at + 1]; len = b[at + 8] << 8 | b[at + 9]; at += 10;
        if (at + len > got) break;
        if (r->n < 8 && ((ty == 1 && len == 4) || (ty == 28 && len == 16))) { inet_ntop(ty == 1 ? AF_INET : AF_INET6, b + at, r->a[r->n], sizeof r->a[0]); r->n++; }
        else if (r->n < 8 && ty == 16 && len > 1) { int l = b[at] < 47 ? b[at] : 47; memcpy(r->a[r->n], b + at + 1, (size_t)l); r->a[r->n][l] = 0; r->n++; }
        at += len;
    }
}
static cJSON *dns_json(const dns_t *r)
{
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "a");
    put_n(o, "ms", r->ms); put_n(o, "rcode", r->rcode);
    for (int i = 0; i < r->n; i++) cJSON_AddItemToArray(a, cJSON_CreateString(r->a[i]));
    return o;
}
static void lan_ip(char *o, size_t cap)
{
    struct ifaddrs *all, *i;
    snprintf(o, cap, "%s", "127.0.0.1");
    if (getifaddrs(&all)) return;
    for (i = all; i; i = i->ifa_next) if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, LAN)) { inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr, o, (socklen_t)cap); break; }
    freeifaddrs(all);
}
/* at: "system" 53, "block" 5353, "core" 7874, or a server's address; line: by this card */
static cJSON *dns_post(cJSON *j, const char **why)
{
    const char *name = s_of(j, "name"), *at = s_of(j, "at"), *ty = s_of(j, "type");
    char ip[48], ifn[24] = ""; int port = 53, line = (int)n_of(j, "line", -1);
    dns_t r; cJSON *o;
    if (!host_ok(name) || strchr(name, ':')) { *why = "网址无效"; return NULL; }
    lan_ip(ip, sizeof ip);
    if (!strcmp(at, "block")) port = 5353; else if (!strcmp(at, "core")) port = 7874; else if (at[0] && strcmp(at, "system")) snprintf(ip, sizeof ip, "%.47s", at);
    if (line >= 0 && line < 3 && dev_line_ifname(line, ifn, sizeof ifn)) { *why = "此卡未连接"; return NULL; }
    ask_name(ip, port, ifn, name, !strcmp(ty, "AAAA") ? 28 : !strcmp(ty, "TXT") ? 16 : 1, &r);
    o = dns_json(&r); put_b(o, "ok", 1);
    return o;
}

/* the newest names asked, from the blocking dnsmasq's log (care.c reads and empties it) */
#define QS 200
static struct { long t; char name[96], from[16], ans[48], by; } Q[QS];     /* by: 'c' kept, 'x' blocked, 'f' asked further */
static int q_n, q_at; static unsigned q_all, q_kept, q_day;
static pthread_mutex_t qmu = PTHREAD_MUTEX_INITIALIZER;
void admin_dns_line(const char *l)
{
    char w[4][100]; const char *p = strstr(l, "]: ");
    int day = (int)(time(NULL) / 86400);
    if (!p || sscanf(p + 3, "%99s %99s %99s %99s", w[0], w[1], w[2], w[3]) != 4) return;
    pthread_mutex_lock(&qmu);
    if ((unsigned)day != q_day) { q_day = (unsigned)day; q_all = q_kept = 0; }
    if (!strncmp(w[0], "query[", 6)) {
        snprintf(Q[q_at].name, sizeof Q[0].name, "%.95s", w[1]); snprintf(Q[q_at].from, sizeof Q[0].from, "%.15s", w[3]); Q[q_at].ans[0] = 0; Q[q_at].by = 0; Q[q_at].t = time(NULL);
        q_at = (q_at + 1) % QS; if (q_n < QS) q_n++;
        q_all++;
    } else if (!strcmp(w[2], "is") || !strcmp(w[0], "forwarded")) {
        for (int k = 1; k <= q_n && k < 40; k++) {
            int i = (q_at - k + QS) % QS;
            if (strcmp(Q[i].name, w[1])) continue;
            if (!strcmp(w[0], "forwarded")) Q[i].by = 'f';
            else { if (!strcmp(w[0], "cached") && !Q[i].by) { Q[i].by = 'c'; q_kept++; } else if (!strcmp(w[0], "config")) Q[i].by = 'x'; if (!Q[i].ans[0] || Q[i].ans[0] == '<') snprintf(Q[i].ans, sizeof Q[0].ans, "%.47s", w[3]); }
            break;
        }
    }
    pthread_mutex_unlock(&qmu);
}
static cJSON *dns_state(void)
{
    static const struct { const char *id; int port; } S[] = { { "system", 53 }, { "block", 5353 }, { "core", 7874 } };
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "steps"), *q;
    char ip[48]; dns_t r;
    lan_ip(ip, sizeof ip);
    for (int i = 0; i < 3; i++) { ask_name(ip, S[i].port, "", "www.baidu.com", 1, &r); q = dns_json(&r); put_s(q, "id", S[i].id); put_n(q, "port", S[i].port); cJSON_AddItemToArray(a, q); }
    a = cJSON_AddArrayToObject(o, "asked");
    pthread_mutex_lock(&qmu);
    put_n(o, "today", q_all); put_n(o, "kept", q_kept);
    for (int k = 1; k <= q_n; k++) {
        int i = (q_at - k + QS) % QS;
        char by[2] = { Q[i].by, 0 };
        if (!strcmp(Q[i].from, ip)) continue;
        q = cJSON_CreateObject(); put_n(q, "t", (double)Q[i].t); put_s(q, "name", Q[i].name); put_s(q, "ip", Q[i].from); put_s(q, "ans", Q[i].ans); put_s(q, "by", by); cJSON_AddItemToArray(a, q);
    }
    pthread_mutex_unlock(&qmu);
    put_s(o, "lan", ip); put_b(o, "ok", 1);
    return o;
}

/* the user's own names for 拦截: own.json {"block":[...],"allow":[...]} */
static const char *own_path(const char *n) { static _Thread_local char p[260]; snprintf(p, sizeof p, "%s/block/%s", g_home, n); return p; }
long admin_own_mark(void) { struct stat s; return stat(own_path("own.json"), &s) ? 0 : (long)s.st_mtim.tv_sec * 1000 + s.st_mtim.tv_nsec / 1000000; }
const char *admin_own_block(void)
{
    static char conf[] = "/tmp/topflow-own.conf";
    cJSON *o = read_json("block/own.json"), *q; FILE *f; int n = 0;
    if ((f = fopen(conf, "we"))) { cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "block")) if (cJSON_IsString(q) && host_ok(q->valuestring)) { fprintf(f, "address=/%s/\n", q->valuestring); n++; } fclose(f); }
    cJSON_Delete(o);
    return n ? conf : NULL;
}
/* names let through that lie below one that is blocked: dnsmasq goes by the longest match, so the rest of that rule still holds */
const char *admin_own_allow(void)
{
    static char conf[] = "/tmp/topflow-allow.conf";
    cJSON *a = admin_own_allowed(), *q; FILE *f; int n = 0;
    if ((f = fopen(conf, "we"))) { cJSON_ArrayForEach(q, a) if (cJSON_IsString(q) && host_ok(q->valuestring)) { fprintf(f, "server=/%s/#\n", q->valuestring); n++; } fclose(f); }
    cJSON_Delete(a);
    return n ? conf : NULL;
}
cJSON *admin_own_allowed(void)
{
    cJSON *o = read_json("block/own.json"), *a = cJSON_DetachItemFromObject(o, "allow");
    cJSON_Delete(o);
    return cJSON_IsArray(a) ? a : (cJSON_Delete(a), cJSON_CreateArray());
}
const char *admin_own_list(const char *list, char *o_, size_t cap)      /* a list's line is address=/name/ or the like */
{
    cJSON *o = read_json("block/own.json"), *al = cJSON_GetObjectItem(o, "allow"), *q;
    const char *base = strrchr(list, '/'); char l[400]; FILE *f = NULL, *w = NULL;
    snprintf(o_, cap, "/tmp/topflow-%s", base ? base + 1 : list);
    if (cJSON_GetArraySize(al) && (f = fopen(list, "re")) && (w = fopen(o_, "we"))) {
        while (fgets(l, sizeof l, f)) {
            char *a = strchr(l, '/'), *b = a ? strchr(a + 1, '/') : NULL; int drop = 0;
            if (b) cJSON_ArrayForEach(q, al) {          /* the name itself and those below it; one above it: admin_own_allow */
                size_t n = (size_t)(b - a - 1), m = cJSON_IsString(q) ? strlen(q->valuestring) : 0;
                if (m && m == n && !strncasecmp(q->valuestring, a + 1, n)) { drop = 1; break; }
                if (m && n > m && !strncasecmp(b - m, q->valuestring, m) && b[-(long)m - 1] == '.') { drop = 1; break; }
            }
            if (!drop) fputs(l, w);
        }
        fclose(f); fclose(w); cJSON_Delete(o);
        return o_;
    }
    if (f) fclose(f);
    cJSON_Delete(o);
    return list;
}
static int own_post(cJSON *j, const char **why)
{
    static const char *const K[] = { "block", "allow" };
    cJSON *o = cJSON_CreateObject(), *q; char dir[260]; int rc = 0;
    for (int k = 0; k < 2 && !rc; k++) {
        cJSON *a = cJSON_AddArrayToObject(o, K[k]);
        cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(j, K[k])) {
            if (!cJSON_IsString(q) || !host_ok(q->valuestring) || strchr(q->valuestring, ':') || !strchr(q->valuestring, '.')) { *why = "网址无效，格式如 example.com"; rc = 400; break; }
            if (cJSON_GetArraySize(a) >= 200) { *why = "最多 200 条"; rc = 400; break; }
            cJSON_AddItemToArray(a, cJSON_CreateString(q->valuestring));
        }
    }
    snprintf(dir, sizeof dir, "%s/block", g_home); (void)mkdir(dir, 0755);
    if (!rc && write_json("block/own.json", o)) { *why = "保存失败，存储空间可能不足"; rc = 507; }
    cJSON_Delete(o);
    return rc;
}

/* one name let through, or no longer. What the user blocked by hand under the same name goes: the newer wish holds */
int admin_own_let(const char *name, int on, const char **why)
{
    cJSON *o = read_json("block/own.json"), *q; int rc;
    if (!o) o = cJSON_CreateObject();
    for (int k = 0; k < 2; k++) {
        cJSON *a = cJSON_GetObjectItemCaseSensitive(o, k ? "allow" : "block");
        if (!cJSON_IsArray(a)) { cJSON_DeleteItemFromObjectCaseSensitive(o, k ? "allow" : "block"); a = cJSON_AddArrayToObject(o, k ? "allow" : "block"); }
        for (int i = cJSON_GetArraySize(a) - 1; i >= 0 && (k || on); i--) if (cJSON_IsString(q = cJSON_GetArrayItem(a, i)) && !strcasecmp(q->valuestring, name)) cJSON_DeleteItemFromArray(a, i);
        if (k && on) cJSON_AddItemToArray(a, cJSON_CreateString(name));
    }
    rc = own_post(o, why);
    cJSON_Delete(o);
    return rc;
}

/* ------------------------------------------------ 分流核心 */

static cJSON *core(void)
{
    cJSON *o = cJSON_CreateObject(), *c = read_json("proxy/config.yaml"), *q, *a; char p[260]; struct stat s; DIR *d; struct dirent *e;
    if (c) {                            /* what is as good as a password stays here */
        cJSON *x;
        cJSON_DeleteItemFromObjectCaseSensitive(c, "secret");
        cJSON_ArrayForEach(x, cJSON_GetObjectItem(c, "proxy-providers")) if (cJSON_GetObjectItem(x, "url")) cJSON_ReplaceItemInObject(x, "url", cJSON_CreateString("（订阅地址已隐藏）"));
        a = cJSON_GetObjectItem(c, "proxies");
        for (int i = cJSON_GetArraySize(a) - 1; i >= 0; i--) if (strcmp(s_of(cJSON_GetArrayItem(a, i), "type"), "direct")) cJSON_DeleteItemFromArray(a, i);
        cJSON_AddItemToObject(o, "config", c);
        snprintf(p, sizeof p, "%s/proxy/config.yaml", g_home); if (!stat(p, &s)) put_n(o, "config_at", (double)s.st_mtime);
    }
    a = cJSON_AddArrayToObject(o, "files");
    for (int k = 0; k < 2; k++) {
        snprintf(p, sizeof p, "%s/proxy/%s", g_home, k ? "rulesets" : "rules");
        d = opendir(p);
        while (d && (e = readdir(d))) {
            char f[540];
            snprintf(f, sizeof f, "%s/%s", p, e->d_name);
            if (e->d_name[0] == '.' || stat(f, &s) || !S_ISREG(s.st_mode)) continue;
            q = cJSON_CreateObject(); put_s(q, "name", e->d_name); put_n(q, "size", (double)s.st_size); put_n(q, "at", (double)s.st_mtime); cJSON_AddItemToArray(a, q);
        }
        if (d) closedir(d);
    }
    put_b(o, "ok", 1);
    return o;
}

/* ------------------------------------------------ 日志, 数据管理 */

static cJSON *logs(void)
{
    cJSON *o = cJSON_CreateObject();
    char *b = say(262144, 5, "logread", "-l", "300", NULL);     /* the system's */
    put_out(o, "system", b);
    b = say(131072, 5, "dmesg", NULL);
    if (b && strlen(b) > 40000) memmove(b, b + strlen(b) - 40000, 40001);
    put_out(o, "kernel", b);
    put_b(o, "ok", 1);
    return o;
}
static cJSON *data(void)
{
    static const char *const F[] = { "stats.json", "ledger.json", "care.json", "lan.json", "config.json", "admin.json", "admin-ip.json", "proxy/rules.json", "proxy/proxy.json", "logs/events.log", "block", "backups" };
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "files"), *q; char p[300]; struct stat s;
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) {
        snprintf(p, sizeof p, "%s/%s", g_home, F[i]);
        if (stat(p, &s)) continue;
        q = cJSON_CreateObject(); put_s(q, "name", F[i]); put_n(q, "size", S_ISDIR(s.st_mode) ? dir_size(p, 0) : (double)s.st_size); put_n(q, "at", (double)s.st_mtime); cJSON_AddItemToArray(a, q);
    }
    put_n(o, "total", dir_size(g_home, 0));
    a = cJSON_AddArrayToObject(o, "space"); space(a, "数据分区", g_home);
    put_b(o, "ok", 1);
    return o;
}

/* ------------------------------------------------ the web by a chosen way out */

typedef struct { int http, ms, connect, tls, first, err, port, size; char ip[48], ver[8]; char *body; } got_t;     /* err: curl's, -1 not tried */
static int way_ok(int way, char *ifn, size_t cap, char *px, size_t pcap, const char **why)
{
    ifn[0] = px[0] = 0;
    if (way >= 0 && way < 3) { if (dev_line_ifname(way, ifn, cap)) { *why = "此卡未连接"; return -1; } return 0; }
#ifdef LINK_TEST
    if (way == BY_NODE && getenv("ADMIN_CURL")) return 0;
#endif
    if (way == BY_NODE) { if (proxy_door(1, px, pcap)) { *why = "代理未打开，或暂无节点"; return -1; } return 0; }
    if (way == BY_RULES) { (void)proxy_door(0, px, pcap); return 0; }          /* no rules running: the usual way, as for devices at home */
    *why = "出口不存在"; return -1;
}
static int url_ok(const char *u)
{
    const char *h = !strncmp(u, "https://", 8) ? u + 8 : !strncmp(u, "http://", 7) ? u + 7 : NULL;
    size_t n;
    if (!h || strlen(u) > 1500) return 0;
    for (const char *p = u; *p; p++) if ((unsigned char)*p <= 32 || (unsigned char)*p > 126 || strchr("\"'\\`{}[]<>", *p)) return 0;       /* curl's own patterns too */
    n = strcspn(h, "/:?#");
    if (!n || memchr(h, '@', strcspn(h, "/?#"))) return 0;
    if (n == 9 && !strncasecmp(h, "localhost", 9)) return 0;
    {   /* a name ends in letters; a number is a whole public IPv4 address and nothing cleverer (2130706433, 0x7f.1) */
        char t[256], c; const char *dot; unsigned a, b, x, y;
        if (n >= sizeof t) return 0;
        memcpy(t, h, n); t[n] = 0; dot = strrchr(t, '.');
        if (!dot) return 0;
        if (!isalpha((unsigned char)dot[1])) {
            if (strspn(t, "0123456789.") != n || sscanf(t, "%3u.%3u.%3u.%3u%c", &a, &b, &x, &y, &c) != 4 || a > 255 || b > 255 || x > 255 || y > 255) return 0;
            for (const char *p = t; p; p = strchr(p, '.')) { if (*p == '.') p++; if (p[0] == '0' && isdigit((unsigned char)p[1])) return 0; }
            if (!a || a == 10 || a == 127 || a >= 224 || (a == 192 && b == 168) || (a == 169 && b == 254) || (a == 172 && b >= 16 && b < 32) || (a == 100 && b >= 64 && b < 128)) return 0;
        }
    }
    return 1;
}
#define MARK "\n@@tf "
static void get_web(int way, const char *url, const char *post, const char *head, int keep, int secs, got_t *g)
{
    char t[60], ifn[24], px[48], s1[12], hd[300], ca[240], *b; const char *why; char *a[40]; int n = 0; size_t cap = keep ? 640 * 1024 : 4096;
    memset(g, 0, sizeof *g); g->err = -1;
    if (way_ok(way, ifn, sizeof ifn, px, sizeof px, &why)) return;
    a[0] = (char *)tool("curl", t, sizeof t);
#ifdef LINK_TEST
    if (getenv("ADMIN_CURL")) a[0] = getenv("ADMIN_CURL");
#endif
    if (!a[0] || !(b = malloc(cap))) return;
    snprintf(s1, sizeof s1, "%d", secs);
#define A(x) a[n++] = (char *)(x)
    n = 1; A("-q"); A("-s"); A("-4"); A("-L"); A("--max-redirs"); A("4"); A("--proto"); A("=http,https"); A("--connect-timeout"); A(secs > 8 ? "8" : s1); A("--max-time"); A(s1);
    A("-A"); A("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Safari/605.1.15");
    snprintf(ca, sizeof ca, "%s/ca.pem", g_www); if (!access(ca, R_OK)) { A("--cacert"); A(ca); }        /* the device has no list of its own */
    if (ifn[0]) { A("--interface"); A(ifn); }
    if (px[0]) { A("--proxy"); A(px); A("--noproxy"); A(""); } else { A("--noproxy"); A("*"); }
    if (post) { A("-H"); A("Content-Type: application/json"); A("--data-raw"); A(post); }
    if (head && head[0]) { snprintf(hd, sizeof hd, "Accept: %s", head); A("-H"); A(hd); }
    if (!keep) { A("-o"); A("/dev/null"); }
    A("-w"); A(MARK "%{http_code} %{time_connect} %{time_appconnect} %{time_starttransfer} %{time_total} %{exitcode} %{local_port} %{size_download} %{http_version} %{remote_ip}");
#ifdef LINK_TEST
    if (getenv("ADMIN_CURL")) { A("--way"); A(way == 0 ? "0" : way == 1 ? "1" : way == 2 ? "2" : way == 3 ? "3" : "4"); }
#endif
    A("--url"); A(url); a[n] = NULL;
#undef A
    g->err = -2;
    (void)run_read(a, b, cap, secs + 2);
    {
        char *m = NULL, *p = b; double c, l, f, tot, sz;
        while ((p = strstr(p, MARK))) { m = p; p++; }
        if (m) {
            if (sscanf(m + strlen(MARK), "%d %lf %lf %lf %lf %d %d %lf %7s %47s", &g->http, &c, &l, &f, &tot, &g->err, &g->port, &sz, g->ver, g->ip) >= 8) {
                g->connect = (int)(c * 1000 + .5); g->tls = (int)(l * 1000 + .5); g->first = (int)(f * 1000 + .5); g->ms = (int)(tot * 1000 + .5); g->size = (int)sz;
            }
            *m = 0;
        }
    }
    if (keep) g->body = b; else free(b);
}
static const char *curl_why(int e)
{
    switch (e) {
    case 0: return ""; case -1: return "此出口未连接"; case 5: case 6: return "域名解析失败"; case 7: return "无法连接"; case 28: return "响应超时";
    case 35: return "加密连接中断"; case 51: case 60: return "证书无效"; case 52: case 56: return "连接中断"; case 97: return "节点出站失败"; default: return "操作失败";
    }
}
static cJSON *got_json(const got_t *g, int way)
{
    cJSON *o = cJSON_CreateObject(); char rule[220], via[120];
    put_n(o, "way", way); put_n(o, "http", g->http); put_n(o, "ms", g->ms); put_n(o, "connect", g->connect); put_n(o, "tls", g->tls); put_n(o, "first", g->first);
    put_n(o, "err", g->err); put_s(o, "why", curl_why(g->err)); put_s(o, "remote", g->ip); put_s(o, "ver", g->ver); put_n(o, "size", g->size);
    if (way == BY_RULES && g->port && !proxy_rp_of(g->port, rule, sizeof rule, via, sizeof via)) { put_s(o, "rule", rule); put_s(o, "via", via); }
    return o;
}
static cJSON *fetch_post(cJSON *j, const char **why)            /* {way, url, body (JSON to post), accept, secs} */
{
    const char *url = s_of(j, "url"), *ac = s_of(j, "accept"); cJSON *pb = cJSON_GetObjectItemCaseSensitive(j, "body"), *o; char *post = cJSON_IsObject(pb) ? cJSON_PrintUnformatted(pb) : NULL, ifn[24], px[48];
    int way = (int)n_of(j, "way", BY_RULES), secs = (int)n_of(j, "secs", 12); got_t g;
    if (secs < 2) secs = 2;
    if (secs > 25) secs = 25;
    if (!url_ok(url)) { free(post); *why = "网址无效"; return NULL; }
    if (ac[0] && !only(ac, ALNUM " /;,=.*+-")) ac = "";
    if (way_ok(way, ifn, sizeof ifn, px, sizeof px, why)) { free(post); return NULL; }
    get_web(way, url, post, ac, 1, secs, &g);
    free(post);
    o = got_json(&g, way); put_s(o, "body", g.body ? g.body : ""); put_b(o, "ok", 1);
    free(g.body);
    return o;
}

/* many at once: each url by each way. One set at a time; the answers stay until the next */
#define BMAX 320
static struct { int id, n, next, done, running, stop; long at; struct { short way, url; got_t g; char rule[80], via[60]; } r[BMAX]; char *url[90]; int nurl; } B;
static pthread_mutex_t bmu = PTHREAD_MUTEX_INITIALIZER;
static void *batcher(void *x)
{
    int id = (int)(intptr_t)x;
    for (;;) {
        int i; char u[400]; got_t g; char rule[220] = "", via[120] = "";
        pthread_mutex_lock(&bmu);
        if (B.id != id || B.stop || B.next >= B.n) { if (B.id == id && !--B.running) B.at = time(NULL); pthread_mutex_unlock(&bmu); return NULL; }
        i = B.next++; snprintf(u, sizeof u, "%s", B.url[B.r[i].url]);
        pthread_mutex_unlock(&bmu);
        get_web(B.r[i].way, u, NULL, NULL, 0, 7, &g);
        if (B.r[i].way == BY_RULES && g.port) for (int k = 0; k < 5 && proxy_rp_of(g.port, rule, sizeof rule, via, sizeof via); k++) nap(100);
        pthread_mutex_lock(&bmu);
        if (B.id == id) { B.r[i].g = g; snprintf(B.r[i].rule, sizeof B.r[i].rule, "%.79s", rule); snprintf(B.r[i].via, sizeof B.r[i].via, "%.59s", via); B.done++; }
        pthread_mutex_unlock(&bmu);
    }
}
static int batch_post(cJSON *j, const char **why)       /* {ways:[0,1,2,3,4], urls:[...]} */
{
    cJSON *w = cJSON_GetObjectItemCaseSensitive(j, "ways"), *u = cJSON_GetObjectItemCaseSensitive(j, "urls"), *q, *x; int n = 0, started = 0; pthread_attr_t at;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "stop"))) { pthread_mutex_lock(&bmu); B.stop = 1; pthread_mutex_unlock(&bmu); return 0; }
    if (cJSON_GetArraySize(u) < 1 || cJSON_GetArraySize(u) > 90 || cJSON_GetArraySize(w) < 1 || cJSON_GetArraySize(w) > 5) { *why = "没有待测网站"; return 400; }
    cJSON_ArrayForEach(q, u) if (!cJSON_IsString(q) || !url_ok(q->valuestring) || strlen(q->valuestring) > 390) { *why = "包含无效网址"; return 400; }
    cJSON_ArrayForEach(q, w) if (!cJSON_IsNumber(q) || q->valueint < 0 || q->valueint > 4) { *why = "出口不存在"; return 400; }
    pthread_mutex_lock(&bmu);
    if (B.running) { pthread_mutex_unlock(&bmu); *why = "正在测试，请等待完成"; return 409; }
    for (int i = 0; i < B.nurl; i++) free(B.url[i]);
    B.nurl = 0; B.n = B.next = B.done = B.stop = 0; B.id++;
    cJSON_ArrayForEach(q, u) {
        B.url[B.nurl] = strdup(q->valuestring);
        cJSON_ArrayForEach(x, w) if (n < BMAX) { memset(&B.r[n], 0, sizeof B.r[0]); B.r[n].way = (short)x->valueint; B.r[n].url = (short)B.nurl; B.r[n].g.err = -3; n++; }
        B.nurl++;
    }
    B.n = n;
    pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&at, 128 * 1024);
    for (int i = 0; i < 6; i++) { pthread_t t; if (!pthread_create(&t, &at, batcher, (void *)(intptr_t)B.id)) started++; }
    B.running = started;
    pthread_attr_destroy(&at);
    pthread_mutex_unlock(&bmu);
    if (!started) { *why = "系统繁忙，请稍后再试"; return 503; }
    return 0;
}
static cJSON *batch_state(void)
{
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "list"), *q;
    pthread_mutex_lock(&bmu);
    put_n(o, "id", B.id); put_n(o, "total", B.n); put_n(o, "done", B.done); put_b(o, "running", B.running > 0); put_n(o, "at", (double)B.at);
    for (int i = 0; i < B.n; i++) {
        if (B.r[i].g.err == -3) continue;
        q = cJSON_CreateObject(); put_n(q, "w", B.r[i].way); put_s(q, "u", B.url[B.r[i].url]); put_n(q, "http", B.r[i].g.http); put_n(q, "ms", B.r[i].g.connect); put_n(q, "first", B.r[i].g.first); put_n(q, "err", B.r[i].g.err); put_s(q, "why", curl_why(B.r[i].g.err));
        if (B.r[i].rule[0]) { put_s(q, "rule", B.r[i].rule); put_s(q, "via", B.r[i].via); }
        cJSON_AddItemToArray(a, q);
    }
    pthread_mutex_unlock(&bmu);
    put_b(o, "ok", 1);
    return o;
}
static cJSON *whois(cJSON *j, const char **why)         /* the old way, port 43, for what RDAP does not have */
{
    const char *srv = s_of(j, "server"), *q = s_of(j, "q"); struct addrinfo hint = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *r = NULL;
    struct timeval tv = { 8, 0 }; char *b, line[260]; int fd, n = 0; cJSON *o;
    if (!host_ok(srv) || !strchr(srv, '.') || strncmp(srv, "whois.", 6) || !host_ok(q)) { *why = "内容无效"; return NULL; }
    if (getaddrinfo(srv, "43", &hint, &r) || !r) { *why = "未找到此 Whois 服务器"; return NULL; }
    fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd >= 0) { setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv); }
    if (fd < 0 || connect(fd, r->ai_addr, r->ai_addrlen)) { if (fd >= 0) close(fd); freeaddrinfo(r); *why = "无法连接 Whois 服务器"; return NULL; }
    freeaddrinfo(r);
    snprintf(line, sizeof line, "%s\r\n", q);
    b = malloc(65536);
    if (b && send(fd, line, strlen(line), MSG_NOSIGNAL) > 0) { ssize_t k; while (n < 65535 && (k = recv(fd, b + n, (size_t)(65535 - n), 0)) > 0) n += (int)k; }
    close(fd);
    if (!b) return NULL;
    b[n] = 0;
    o = cJSON_CreateObject(); put_b(o, "ok", 1); put_s(o, "text", b); free(b);
    return o;
}

/* once a day, and when asked: which address each way out has. Kept only when it changes */
static int g_ipday; static volatile int g_ipnow;
static void note_ips(void)
{
    cJSON *o = read_json("admin-ip.json"), *l, *last; int ch = 0;
    if (!cJSON_IsObject(o)) { cJSON_Delete(o); o = cJSON_CreateObject(); }
    if (!cJSON_IsArray(l = cJSON_GetObjectItem(o, "list"))) { cJSON_DeleteItemFromObject(o, "list"); l = cJSON_AddArrayToObject(o, "list"); }
    if (!cJSON_IsObject(last = cJSON_GetObjectItem(o, "checked"))) { cJSON_DeleteItemFromObject(o, "checked"); last = cJSON_AddObjectToObject(o, "checked"); }
    for (int w = 0; w < 4; w++) {
        got_t g; char ip[48] = "", loc[8] = "", colo[8] = "", key[4]; const char *p; cJSON *q, *was = NULL;
        get_web(w, "https://www.cloudflare.com/cdn-cgi/trace", NULL, NULL, 1, 12, &g);
        if (g.body) { if ((p = strstr(g.body, "\nip="))) sscanf(p + 4, "%47[0-9a-fA-F.:]", ip); if ((p = strstr(g.body, "\nloc="))) sscanf(p + 5, "%7[A-Z0-9]", loc); if ((p = strstr(g.body, "\ncolo="))) sscanf(p + 6, "%7[A-Z]", colo); }
        free(g.body);
        if (!ip[0]) continue;
        cJSON_ArrayForEach(q, l) if ((int)n_of(q, "way", -1) == w) was = q;
        snprintf(key, sizeof key, "%d", w); cJSON_DeleteItemFromObject(last, key); put_n(last, key, (double)time(NULL));
        ch = 1;
        if (was && !strcmp(s_of(was, "ip"), ip)) continue;
        if (was) life_note("%s 公网地址变更：%s → %s", w == 3 ? "代理节点" : w == 0 ? "卡 1" : w == 1 ? "卡 2" : "卡 3", s_of(was, "ip"), ip);
        q = cJSON_CreateObject(); put_n(q, "t", (double)time(NULL)); put_n(q, "way", w); put_s(q, "ip", ip); put_s(q, "loc", loc); put_s(q, "colo", colo); put_n(q, "ms", g.connect); cJSON_AddItemToArray(l, q);
        while (cJSON_GetArraySize(l) > 300) cJSON_DeleteItemFromArray(l, 0);
    }
    if (ch) (void)write_json("admin-ip.json", o);
    cJSON_Delete(o);
}

/* ------------------------------------------------ tools: one at a time */

static struct { char kind[8], what[200]; char out[16384]; size_t n; int running, code; pid_t pid; long at; } W;
static struct { char *b; size_t n, cap; int running, stop, link, pk; long until; char ifn[16]; struct in_addr ip; } K;
static pthread_mutex_t wmu = PTHREAD_MUTEX_INITIALIZER;
static char *g_argv[16], g_args[16][210];
static void *tool_run(void *x)
{
    int p[2], st = 0, fd = -1; pid_t pid = -1; posix_spawn_file_actions_t fa; long until = mono() + 90;
    (void)x;
    if (!pipe2(p, O_CLOEXEC)) {
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0); posix_spawn_file_actions_adddup2(&fa, p[1], 1); posix_spawn_file_actions_adddup2(&fa, p[1], 2);
        if (posix_spawn(&pid, g_argv[0], &fa, NULL, g_argv, environ)) pid = -1;
        posix_spawn_file_actions_destroy(&fa);
        close(p[1]); fd = p[0];
    }
    pthread_mutex_lock(&wmu); W.pid = pid; pthread_mutex_unlock(&wmu);
    while (pid > 0 && mono() < until) {
        struct pollfd q = { fd, POLLIN, 0 }; char b[1024]; ssize_t r;
        if (poll(&q, 1, 1000) <= 0) continue;
        if ((r = read(fd, b, sizeof b)) <= 0) break;
        pthread_mutex_lock(&wmu);
        if (W.n + (size_t)r < sizeof W.out) { memcpy(W.out + W.n, b, (size_t)r); W.n += (size_t)r; W.out[W.n] = 0; }
        pthread_mutex_unlock(&wmu);
    }
    if (fd >= 0) close(fd);
    if (pid > 0) { kill(pid, SIGKILL); while (waitpid(pid, &st, 0) < 0 && errno == EINTR) { } }
    pthread_mutex_lock(&wmu); W.pid = 0; W.running = 0; W.code = pid > 0 && WIFEXITED(st) ? WEXITSTATUS(st) : -1; W.at = time(NULL); pthread_mutex_unlock(&wmu);
    return NULL;
}
static int start(void *(*f)(void *)) { pthread_t t; if (pthread_create(&t, NULL, f, NULL)) return -1; pthread_detach(t); return 0; }
static int tool_post(cJSON *j, const char **why)        /* {kind: ping|trace, host, line} or {stop:true} */
{
    const char *kind = s_of(j, "kind"), *host = s_of(j, "host"); int line = (int)n_of(j, "line", -1), n = 0, trace = !strcmp(kind, "trace"); char ifn[24] = "", t[60];
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "stop"))) { pthread_mutex_lock(&wmu); if (W.running && W.pid > 0) kill(W.pid, SIGTERM); pthread_mutex_unlock(&wmu); return 0; }
    if (strcmp(kind, "ping") && !trace) { *why = "工具不存在"; return 400; }
    if (!host_ok(host)) { *why = "地址无效"; return 400; }
    if (line >= 0 && line < 3 && dev_line_ifname(line, ifn, sizeof ifn)) { *why = "此卡未连接"; return 409; }
    if (!tool(trace ? "traceroute" : "ping", t, sizeof t)) { *why = trace ? "系统未提供 traceroute" : "系统未提供 ping"; return 501; }
    pthread_mutex_lock(&wmu);
    if (W.running) { pthread_mutex_unlock(&wmu); *why = "上一操作尚未完成"; return 409; }
#define A(x) snprintf(g_args[n], sizeof g_args[0], "%s", x), n++
    A(t);
    if (trace) { A("-n"); A("-w"); A("2"); A("-q"); A("1"); A("-m"); A("20"); if (ifn[0]) { A("-i"); A(ifn); } } else { A("-c"); A("10"); A("-W"); A("2"); if (ifn[0]) { A("-I"); A(ifn); } }
    A(host);
#undef A
    for (int i = 0; i < n; i++) g_argv[i] = g_args[i];
    g_argv[n] = NULL;
    snprintf(W.kind, sizeof W.kind, "%s", kind); snprintf(W.what, sizeof W.what, "%.199s", host); W.n = 0; W.out[0] = 0; W.running = 1;
    if (start(tool_run)) { W.running = 0; pthread_mutex_unlock(&wmu); *why = "启动失败"; return 503; }
    pthread_mutex_unlock(&wmu);
    return 0;
}

/* a capture: into memory, Wireshark's file form */
static void k_put(const void *d, size_t n) { if (K.n + n > K.cap) { char *b; size_t c = K.cap * 2; if (c > 16u << 20 || !(b = realloc(K.b, c))) { K.stop = 1; return; } K.b = b; K.cap = c; } memcpy(K.b + K.n, d, n); K.n += n; }
static void *cap_run(void *x)
{
    int fd = socket(AF_PACKET, (K.link == 1 ? SOCK_RAW : SOCK_DGRAM) | SOCK_CLOEXEC, htons(ETH_P_ALL)); struct sockaddr_ll a; unsigned char *b = malloc(65536);
    (void)x;
    memset(&a, 0, sizeof a); a.sll_family = AF_PACKET; a.sll_protocol = htons(ETH_P_ALL); a.sll_ifindex = (int)if_nametoindex(K.ifn);
    if (fd >= 0 && b && !bind(fd, (struct sockaddr *)&a, sizeof a)) while (!K.stop && mono() < K.until && K.n < 12u << 20) {
        struct pollfd p = { fd, POLLIN, 0 }; ssize_t r; struct timeval t; unsigned h[4]; const unsigned char *ip; size_t l;
        if (poll(&p, 1, 500) <= 0) continue;
        if ((r = recv(fd, b, 65536, MSG_TRUNC)) <= 0) continue;
        l = r > 65536 ? 65536 : (size_t)r;
        ip = b + (K.link == 1 ? 14 : 0);
        if (K.ip.s_addr && (l < (size_t)(ip - b) + 20 || ip[0] >> 4 != 4 || (memcmp(ip + 12, &K.ip, 4) && memcmp(ip + 16, &K.ip, 4)))) continue;
        gettimeofday(&t, NULL);
        h[0] = (unsigned)t.tv_sec; h[1] = (unsigned)t.tv_usec; h[2] = (unsigned)l; h[3] = (unsigned)r;
        pthread_mutex_lock(&wmu); k_put(h, 16); k_put(b, l); K.pk++; pthread_mutex_unlock(&wmu);
    }
    if (fd >= 0) close(fd);
    free(b);
    pthread_mutex_lock(&wmu); K.running = 0; pthread_mutex_unlock(&wmu);
    return NULL;
}
static int cap_post(cJSON *j, const char **why)         /* {on, line: -1 home, 0..2 a card, 9 the core, ip, secs} */
{
    int line = (int)n_of(j, "line", -1), secs = (int)n_of(j, "secs", 30), fd; char ifn[24] = LAN; const char *ip = s_of(j, "ip"); struct ifreq r; struct in_addr a = { 0 };
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "on"))) { K.stop = 1; return 0; }
    if (line >= 0 && line < 3 && dev_line_ifname(line, ifn, sizeof ifn)) { *why = "此卡未连接"; return 409; }
    if (line == 9) snprintf(ifn, sizeof ifn, "tfproxy");
    if (ip[0] && inet_pton(AF_INET, ip, &a) != 1) { *why = "地址无效"; return 400; }
    if (!if_nametoindex(ifn)) { *why = "网卡不存在"; return 404; }
    pthread_mutex_lock(&wmu);
    if (K.running) { pthread_mutex_unlock(&wmu); *why = "正在抓包"; return 409; }
    free(K.b); memset(&K, 0, sizeof K);
    K.cap = 1 << 20;
    if (!(K.b = malloc(K.cap))) { pthread_mutex_unlock(&wmu); *why = "内存不足"; return 507; }
    snprintf(K.ifn, sizeof K.ifn, "%.15s", ifn); K.ip = a; K.link = 101;
    memset(&r, 0, sizeof r); snprintf(r.ifr_name, sizeof r.ifr_name, "%.15s", ifn);
    if ((fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)) >= 0) { if (!ioctl(fd, SIOCGIFHWADDR, &r) && r.ifr_hwaddr.sa_family == ARPHRD_ETHER) K.link = 1; close(fd); }
    { unsigned h[6] = { 0xa1b2c3d4, 2 | 4 << 16, 0, 0, 65535, (unsigned)K.link }; k_put(h, 24); }
    K.until = mono() + (secs < 5 ? 5 : secs > 60 ? 60 : secs); K.running = 1;
    if (start(cap_run)) { K.running = 0; pthread_mutex_unlock(&wmu); *why = "启动失败"; return 503; }
    pthread_mutex_unlock(&wmu);
    return 0;
}
static cJSON *tool_state(void)
{
    cJSON *o = cJSON_CreateObject(), *q;
    pthread_mutex_lock(&wmu);
    put_s(o, "kind", W.kind); put_s(o, "host", W.what); put_s(o, "out", W.out); put_b(o, "running", W.running); put_n(o, "code", W.code);
    q = cJSON_AddObjectToObject(o, "cap"); put_b(q, "running", K.running); put_n(q, "size", K.pk ? (double)K.n : 0); put_n(q, "packets", K.pk); put_n(q, "left", K.running ? (double)(K.until - mono()) : 0);
    pthread_mutex_unlock(&wmu);
    put_b(o, "ok", 1);
    return o;
}

/* ------------------------------------------------ 钥匙 */

#define KEYS 12
static struct { char name[40], key[44]; int ro; long made, used; } KY[KEYS]; static int g_nk, g_kdirty;
static pthread_mutex_t kmu = PTHREAD_MUTEX_INITIALIZER;
static void keys_save(void)             /* kmu held */
{
    cJSON *a = cJSON_CreateArray(), *q;
    for (int i = 0; i < g_nk; i++) { q = cJSON_CreateObject(); put_s(q, "name", KY[i].name); put_s(q, "key", KY[i].key); put_b(q, "ro", KY[i].ro); put_n(q, "made", (double)KY[i].made); put_n(q, "used", (double)KY[i].used); cJSON_AddItemToArray(a, q); }
    (void)write_json("admin-keys.json", a); cJSON_Delete(a); g_kdirty = 0;
}
static void keys_load(void)
{
    cJSON *a = read_json("admin-keys.json"), *q;
    cJSON_ArrayForEach(q, a) if (g_nk < KEYS && strlen(s_of(q, "key")) == 43) { snprintf(KY[g_nk].name, sizeof KY[0].name, "%.39s", s_of(q, "name")); snprintf(KY[g_nk].key, sizeof KY[0].key, "%.43s", s_of(q, "key")); KY[g_nk].ro = cJSON_IsTrue(cJSON_GetObjectItem(q, "ro")); KY[g_nk].made = (long)n_of(q, "made", 0); KY[g_nk].used = (long)n_of(q, "used", 0); g_nk++; }
    cJSON_Delete(a);
}
int admin_key_ok(const char *k, const char *method, const char *path)
{
    static const char *const RO[] = { "/version", "/dev", "/dev/status", "/dev/nets", "/dev/log", "/dev/clients", "/dev/exit", "/dev/accounts", "/dev/job", "/lan", "/stats", "/stats/export", "/care", "/proxy", "/widget" };
    int ok = 0;
    if (strncmp(k, "tf_", 3) || strlen(k) != 43 || admin_path(path)) return 0;
    if (!strcmp(path, "/care/backup") || !strcmp(path, "/care/restore") || !strncmp(path, "/remote", 7)) return 0;
    pthread_mutex_lock(&kmu);
    for (int i = 0; i < g_nk && !ok; i++) {
        unsigned char d = 0;
        for (int c = 0; c < 43; c++) d |= (unsigned char)(k[c] ^ KY[i].key[c]);
        if (d) continue;
        ok = !KY[i].ro;
        if (KY[i].ro && !strcmp(method, "GET")) for (size_t r = 0; r < sizeof RO / sizeof RO[0]; r++) if (!strcmp(path, RO[r])) ok = 1;
        if (ok) { KY[i].used = time(NULL); g_kdirty = 1; }
    }
    pthread_mutex_unlock(&kmu);
    return ok;
}
static cJSON *keys_state(const char *fresh)
{
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "keys"), *q; char t[16];
    pthread_mutex_lock(&kmu);
    for (int i = 0; i < g_nk; i++) { q = cJSON_CreateObject(); snprintf(t, sizeof t, "tf_…%s", KY[i].key + 39); put_s(q, "name", KY[i].name); put_s(q, "tail", t); put_b(q, "ro", KY[i].ro); put_n(q, "made", (double)KY[i].made); put_n(q, "used", (double)KY[i].used); cJSON_AddItemToArray(a, q); }
    pthread_mutex_unlock(&kmu);
    if (fresh) put_s(o, "fresh", fresh);
    put_b(o, "ok", 1);
    return o;
}
static cJSON *keys_post(cJSON *j, const char **why)     /* {name, ro} a new one; {del: index, made} */
{
    static const char A[] = ALNUM; unsigned char r[40]; char k[44] = "tf_"; cJSON *d = cJSON_GetObjectItemCaseSensitive(j, "del"); const char *name = s_of(j, "name"); cJSON *o;
    pthread_mutex_lock(&kmu);
    if (cJSON_IsNumber(d)) {
        int i = d->valueint;
        if (i < 0 || i >= g_nk || KY[i].made != (long)n_of(j, "made", -1)) { pthread_mutex_unlock(&kmu); *why = "密钥不存在"; return NULL; }
        memmove(&KY[i], &KY[i + 1], sizeof KY[0] * (size_t)(g_nk - i - 1)); g_nk--; keys_save(); pthread_mutex_unlock(&kmu);
        return keys_state(NULL);
    }
    if (!name[0] || strlen(name) > 39 || g_nk == KEYS) { *why = g_nk == KEYS ? "最多 12 个密钥" : "请填写名称，最多 13 个字"; pthread_mutex_unlock(&kmu); return NULL; }
    for (int i = 3; i < 43; ) { if (getrandom(r, sizeof r, 0) != sizeof r) { pthread_mutex_unlock(&kmu); *why = "操作失败"; return NULL; } for (size_t c = 0; c < sizeof r && i < 43; c++) if (r[c] < 248) k[i++] = A[r[c] % 62]; }
    k[43] = 0;
    snprintf(KY[g_nk].name, sizeof KY[0].name, "%s", name); memcpy(KY[g_nk].key, k, 44); KY[g_nk].ro = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j, "ro")); KY[g_nk].made = time(NULL); KY[g_nk].used = 0; g_nk++;
    keys_save(); pthread_mutex_unlock(&kmu);
    o = keys_state(k); explicit_bzero(k, sizeof k);
    return o;
}

/* ------------------------------------------------ 升级 */

#define PKG_MAX (200 << 20)             /* a browser may have taken the .gz off already */
static pthread_mutex_t umu = PTHREAD_MUTEX_INITIALIZER;
static int g_upping;                    /* a package is coming in, or a script is just being started */
static const char *up_path(const char *n, char *o, size_t cap) { snprintf(o, cap, "%s/update/%s", g_home, n); return o; }
typedef struct { char what[12], state[12], from[32], to[32], text[300]; int pid; double at; } up_t;
static void up_read(up_t *u)            /* running is only believed while its script is there */
{
    char p[280], l[400], c[300] = ""; FILE *f = fopen(up_path("state", p, sizeof p), "re");
    memset(u, 0, sizeof *u);
    while (f && fgets(l, sizeof l, f)) {
        char *v = strchr(l, '=');
        if (!v) continue;
        *v++ = 0; v[strcspn(v, "\n")] = 0;
        if (!strcmp(l, "what")) snprintf(u->what, sizeof u->what, "%.11s", v); else if (!strcmp(l, "state")) snprintf(u->state, sizeof u->state, "%.11s", v);
        else if (!strcmp(l, "from")) snprintf(u->from, sizeof u->from, "%.31s", v); else if (!strcmp(l, "to")) snprintf(u->to, sizeof u->to, "%.31s", v);
        else if (!strcmp(l, "text")) snprintf(u->text, sizeof u->text, "%.299s", v); else if (!strcmp(l, "pid")) u->pid = atoi(v); else if (!strcmp(l, "at")) u->at = atof(v);
    }
    if (f) fclose(f);
    if (strcmp(u->state, "running")) return;
    snprintf(p, sizeof p, "/proc/%d/cmdline", u->pid);
    if (u->pid > 1 && (f = fopen(p, "re"))) { size_t n = fread(c, 1, sizeof c - 1, f); fclose(f); for (size_t i = 0; i < n; i++) if (!c[i]) c[i] = ' '; }
    if (strstr(c, "update.sh")) { char t[300]; first_word(up_path("step", p, sizeof p), t, sizeof t); if (t[0]) snprintf(u->text, sizeof u->text, "%s", t); return; }
    snprintf(u->state, sizeof u->state, "%s", strcmp(u->what, "look") ? "broken" : "failed");
    snprintf(u->text, sizeof u->text, "%s", strcmp(u->what, "look") ? "操作中断，可能曾断电" : "检查中断，请重新选择安装包");
}
static void up_now(char *o, size_t cap)  /* what the installer wrote; older than the program: an old package was put on after it */
{
    char p[280], exe[280]; struct stat a, b; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[n > 0 ? n : 0] = 0; snprintf(p, sizeof p, "%s/version", g_home); o[0] = 0;
    if (!stat(p, &a) && (stat(exe, &b) || a.st_mtime >= b.st_mtime)) first_word(p, o, cap);
    if (!o[0]) snprintf(o, cap, "%s", ADMIN_VERSION);
}
static cJSON *up_state(void)
{
    cJSON *o = cJSON_CreateObject(), *q; up_t u; char p[280], t[64], *b; struct stat s; struct statvfs v; size_t n = 0;
    up_read(&u);
    up_now(t, sizeof t); put_s(o, "version", t); put_s(o, "app", APP_VERSION);
    q = cJSON_AddObjectToObject(o, "job"); put_s(q, "what", u.what); put_s(q, "state", u.state); put_s(q, "from", u.from); put_s(q, "to", u.to); put_s(q, "text", u.text); put_n(q, "at", u.at);
    if (!stat(up_path("prev/VERSION", p, sizeof p), &s)) { first_word(p, t, sizeof t); q = cJSON_AddObjectToObject(o, "prev"); put_s(q, "version", t); put_n(q, "at", (double)s.st_mtime); put_b(q, "web", !access(up_path("prev/topflow_ui/scripts/update.sh", p, sizeof p), F_OK)); }
    if ((!strcmp(u.state, "failed") || !strcmp(u.state, "undone") || !strcmp(u.state, "broken")) && strcmp(u.what, "look") && (b = slurp(up_path("log", p, sizeof p), 65536, &n))) { put_s(o, "log", b + (n > 6000 ? n - 6000 : 0)); free(b); }
    if (!statvfs(g_home, &v)) put_n(o, "free", (double)v.f_bavail * (double)v.f_frsize);
    put_n(o, "max", PKG_MAX); put_b(o, "ok", 1);
    return o;
}
static void *up_reap(void *x) { int st; while (waitpid((pid_t)(intptr_t)x, &st, 0) < 0 && errno == EINTR) { } return NULL; }      /* if we end first, init has it */
static int up_run(const char *what, const char *arg, const char **why)
{
    char s[280], dir[230], now[64], *argv[] = { "/bin/sh", s, (char *)what, (char *)arg, now, NULL }; posix_spawn_file_actions_t fa; posix_spawnattr_t at; pid_t pid = -1; int r; sigset_t none;
    snprintf(s, sizeof s, "%s/scripts/update.sh", g_home); snprintf(dir, sizeof dir, "%s", g_home);
    up_now(now, sizeof now);
    if (access(s, R_OK)) { *why = "缺少更新脚本，请使用数据线安装一次"; return 404; }
    (void)setenv("TOPFLOW_UI_DIR", dir, 1);
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0); posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0); posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_init(&at); sigemptyset(&none); posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK);        /* on its own: it outlives us */
    r = posix_spawn(&pid, argv[0], &fa, &at, argv, environ);
    posix_spawnattr_destroy(&at); posix_spawn_file_actions_destroy(&fa);
    if (r) { *why = "启动失败，请重试"; return 503; }
    for (int i = 0; i < 30; i++) { up_t u; up_read(&u); if (u.pid == (int)pid) break; nap(100); }        /* until it has said so itself */
    { pthread_t t; if (!pthread_create(&t, NULL, up_reap, (void *)(intptr_t)pid)) pthread_detach(t); }
    return 0;
}
static int up_take(void)                /* one at a time. 1: ours, until up_give */
{
    up_t u; int ok;
    pthread_mutex_lock(&umu);
    up_read(&u);
    ok = !g_upping && strcmp(u.state, "running");
    if (ok) g_upping = 1;
    pthread_mutex_unlock(&umu);
    return ok;
}
static void up_give(void) { pthread_mutex_lock(&umu); g_upping = 0; pthread_mutex_unlock(&umu); }
void admin_drain(int fd, int left)      /* takes the rest of a package that is not wanted: closing on it would throw the answer away too, and the page could not say why */
{
    char b[16384]; long end = mono() + 60;
    while (left > 0 && mono() < end) { ssize_t r = recv(fd, b, left < (int)sizeof b ? (size_t)left : sizeof b, 0); if (r <= 0) break; left -= (int)r; }
}
static void up_receive(int fd, const char *have, int have_n, int body_len)     /* the package itself is the body: onto the disk as it comes */
{
    char part[280], pkg[280], dir[230], *b; const char *why = "传输中断，请重试"; struct statvfs v; int f = -1, at = 0, code = 400, gone = 0; unsigned char m[2] = { 0, 0 };
    struct timeval slow = { 60, 0 };
    if (body_len < 1000000) { bad(fd, 400, "非 TopFlow 安装包"); admin_drain(fd, body_len - have_n); return; }
    if (body_len > PKG_MAX) { bad(fd, 413, "文件过大，非 TopFlow 安装包"); admin_drain(fd, body_len - have_n); return; }
    if (!up_take()) { bad(fd, 409, "正在更新，请稍候"); admin_drain(fd, body_len - have_n); return; }
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &slow, sizeof slow);       /* a phone may stop for a while, or fetch the file from its cloud first */
    b = malloc(65536);
    snprintf(dir, sizeof dir, "%s/update", g_home); (void)mkdir(dir, 0700); (void)chmod(dir, 0700);
    up_path("pkg.part", part, sizeof part); up_path("pkg", pkg, sizeof pkg); (void)unlink(part); (void)unlink(pkg);
    if (!statvfs(dir, &v) && (double)v.f_bavail * (double)v.f_frsize < (double)body_len * 1.2 + (90 << 20)) { why = "存储空间不足，请先清理数据"; code = 507; goto end; }
    if (!b || (f = open(part, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)) < 0) { why = "写入设备失败"; code = 507; goto end; }
    if (have_n > body_len) have_n = body_len;
    for (int i = 0; i < 2 && i < have_n; i++) m[i] = (unsigned char)have[i];
    if (have_n && write(f, have, (size_t)have_n) != have_n) { why = "写入失败，存储空间可能不足"; code = 507; goto end; }
    at = have_n;
    while (at < body_len) {
        ssize_t r = recv(fd, b, body_len - at < 65536 ? (size_t)(body_len - at) : 65536, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { gone = 1; goto end; }
        at += (int)r;
        for (int i = at - (int)r; i < 2 && i < at; i++) m[i] = (unsigned char)b[i - (at - (int)r)];
        if (write(f, b, (size_t)r) != r) { why = "写入失败，存储空间可能不足"; code = 507; goto end; }
    }
    if (fsync(f)) { why = "写入失败，存储空间可能不足"; code = 507; goto end; }
    close(f); f = -1;
    if (rename(part, pkg)) { why = "写入设备失败"; code = 507; goto end; }
    code = up_run("look", m[0] == 0x1f && m[1] == 0x8b ? "tgz" : "tar", &why);
end:
    if (f >= 0) close(f);
    if (code) { (void)unlink(part); (void)unlink(pkg); }
    free(b);
    up_give();
    if (code) { bad(fd, code, why); if (!gone) admin_drain(fd, body_len - (at ? at : have_n)); } else out(fd, up_state());
}
static void rm_tree(const char *path, int depth)
{
    DIR *d = opendir(path); struct dirent *e;
    while (d && depth < 12 && (e = readdir(d))) {
        char p[600]; struct stat s;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || snprintf(p, sizeof p, "%s/%s", path, e->d_name) >= (int)sizeof p || lstat(p, &s)) continue;
        if (S_ISDIR(s.st_mode)) rm_tree(p, depth + 1); else (void)unlink(p);
    }
    if (d) closedir(d);
    (void)rmdir(path);
}
static int up_post(cJSON *j, const char **why)          /* {do: install, to} the one looked at; {do: back, to}; {do: drop} forget it, or the last result */
{
    const char *what = s_of(j, "do"), *to = s_of(j, "to"); up_t u; char p[280], t[64]; int code = 0;
    if (!up_take()) { *why = "正在更新，请稍候"; return 409; }
    up_read(&u);
    if (!strcmp(what, "drop")) { rm_tree(up_path("new", p, sizeof p), 0); (void)unlink(up_path("state", p, sizeof p)); }
    else if (strcmp(what, "install") && strcmp(what, "back")) { *why = "不支持此功能"; code = 404; }
    else if (esim_busy() || dev_busy()) { *why = "设备正忙，稍后更新"; code = 409; }
    else {
        int back = what[0] == 'b'; cJSON *e;
        if (back) first_word(up_path("prev/VERSION", p, sizeof p), t, sizeof t); else snprintf(t, sizeof t, "%s", !strcmp(u.what, "look") && !strcmp(u.state, "ready") ? u.to : "");
        if (!t[0] || strcmp(t, to)) { *why = back ? "此版本未保留" : "尚未上传安装包"; code = 409; }        /* what the person agreed to is what is there */
        else {
            const char *w = ""; e = cJSON_CreateObject(); (void)care_post("/care/snap", e, &w); cJSON_Delete(e);      /* the settings as they are now */
            if (!(code = up_run(what, "-", why))) life_note("通过网页后台%s %s", back ? "回退" : "更新到", t);
        }
    }
    up_give();
    return code;
}
static void up_start(void)              /* the power went half way: the version kept is still under its working name, and is the way out */
{
    char a[280], b[280], c[280]; up_t u; struct stat s;
    up_read(&u);
    if (!strcmp(u.state, "running")) return;
    (void)unlink(up_path("pkg.part", a, sizeof a));
    if (strcmp(u.state, "broken") || !strcmp(u.what, "look")) return;
    up_path("prev", a, sizeof a);
    if (!stat(up_path("run/VERSION", c, sizeof c), &s)) up_path("run", b, sizeof b);
    else if (!stat(up_path("prev.new/VERSION", c, sizeof c), &s) && s.st_size > 0) up_path("prev.new", b, sizeof b);
    else return;
    rm_tree(a, 0); (void)rename(b, a);
}

/* ------------------------------------------------ all the time */

static void *keeper(void *x)
{
    int n = 0;
    (void)x;
    for (;; n++) {
        time_t t = time(NULL); struct tm m;
        sample();
        if (mono() - g_seen < 60) procs();
        localtime_r(&t, &m);
        if (g_ipnow || (m.tm_year > 120 && m.tm_yday != g_ipday && (m.tm_hour >= 5 || n > 30))) {    /* a while after the start, then each morning */
            cJSON *p = read_json("admin.json"); int off = cJSON_IsFalse(cJSON_GetObjectItem(p, "ipwatch"));
            cJSON_Delete(p);
            if (n > 12 || g_ipnow) { if (!off || g_ipnow) note_ips(); g_ipday = m.tm_yday; g_ipnow = 0; }
        }
        if (n % 360 == 359) { pthread_mutex_lock(&kmu); if (g_kdirty) keys_save(); pthread_mutex_unlock(&kmu); }
        for (int i = 0; i < 20 && !g_ipnow; i++) nap(500);
    }
    return NULL;
}
void admin_start(const char *home)
{
    snprintf(g_home, sizeof g_home, "%s", home);
    snprintf(g_www, sizeof g_www, "%s/admin", home);
#ifdef LINK_TEST
    if (getenv("ADMIN_WWW")) snprintf(g_www, sizeof g_www, "%s", getenv("ADMIN_WWW"));
#endif
    g_ipday = -1; g_seen = -1000;
    keys_load();
    up_start();
    (void)start(keeper);
}

/* ------------------------------------------------ one request */

void admin_client(int fd, const char *method, const char *path, const char *query, const char *have, int have_n, int body_len, const char *token)
{
    const char *pg = page_file(path), *why = "不支持此功能", *p = path + 6; int post = !strcmp(method, "POST"), code = 404; char *b = NULL; cJSON *j = NULL, *o = NULL;
    (void)query;
    if (!post && strcmp(method, "GET")) { bad(fd, 405, "请求无效"); return; }
    if (!strcmp(path, "/")) { reply(fd, 302, "text/plain", "Location: /admin/\r\n" NOSTORE, "", 0); return; }
    if (!strcmp(path, "/favicon.ico")) pg = "icon.svg";
    if (!post && pg) { page(fd, pg); return; }
    g_seen = mono();
    if (!post) {
        if (!strcmp(p, "/state")) { state_on(fd, token); return; }
        if (!strcmp(p, "/recovery")) { pass_on(fd, "GET", "/network/recovery", token, NULL, 8000); return; }
        if (!strcmp(p, "/history")) { pass_on(fd, "GET", "/traffic/history", token, NULL, 8000); return; }
        if (!strcmp(p, "/sys")) { if (!P.at || mono() - P.at > 15) procs(); out(fd, sys()); return; }
        if (!strcmp(p, "/routes")) { out(fd, routes()); return; }
        if (!strcmp(p, "/dns")) { out(fd, dns_state()); return; }
        if (!strcmp(p, "/core")) { out(fd, core()); return; }
        if (!strcmp(p, "/logs")) { out(fd, logs()); return; }
        if (!strcmp(p, "/data")) { out(fd, data()); return; }
        if (!strcmp(p, "/batch")) { out(fd, batch_state()); return; }
        if (!strcmp(p, "/tool")) { out(fd, tool_state()); return; }
        if (!strcmp(p, "/keys")) { out(fd, keys_state(NULL)); return; }
        if (!strcmp(p, "/update")) { out(fd, up_state()); return; }
        if (!strcmp(p, "/own")) { o = read_json("block/own.json"); out(fd, o ? o : cJSON_CreateObject()); return; }
        if (!strcmp(p, "/prefs")) { o = read_json("admin.json"); out(fd, o ? o : cJSON_CreateObject()); return; }
        if (!strcmp(p, "/ips")) { o = read_json("admin-ip.json"); if (!o) o = cJSON_CreateObject(); put_b(o, "busy", g_ipnow); out(fd, o); return; }
        if (!strcmp(p, "/pcap")) {
            char *c = NULL; size_t n = 0;
            pthread_mutex_lock(&wmu); if (!K.running && K.pk && (c = malloc(K.n))) { n = K.n; memcpy(c, K.b, n); } pthread_mutex_unlock(&wmu);
            if (!c) { bad(fd, 404, "暂无抓包数据"); return; }
            reply(fd, 200, "application/vnd.tcpdump.pcap", NOSTORE, c, n); free(c); return;
        }
        bad(fd, 404, why); return;
    }
    if (!strcmp(p, "/update/package")) { up_receive(fd, have, have_n, body_len); return; }
    if (body_len < 0 || body_len > 131072) { bad(fd, 413, "内容过长"); return; }
    if (!(b = malloc((size_t)body_len + 1))) { bad(fd, 500, "内存不足"); return; }
    if (have_n > body_len) have_n = body_len;
    memcpy(b, have, (size_t)have_n);
    while (have_n < body_len) { ssize_t r = recv(fd, b + have_n, (size_t)(body_len - have_n), 0); if (r <= 0) break; have_n += (int)r; }
    b[have_n] = 0;
    if (have_n < body_len) { bad(fd, 400, "接收不完整，请重试"); goto done; }
    j = body_len ? cJSON_Parse(b) : cJSON_CreateObject();
    if (!cJSON_IsObject(j)) { bad(fd, 400, "内容非 JSON 格式"); goto done; }
    if (!strcmp(p, "/login")) { login(fd, j); goto done; }
    if (!strcmp(p, "/control")) { pass_on(fd, "POST", "/control", token, b, 60000); goto done; }
    if (!strcmp(p, "/ubus")) { pass_on(fd, "POST", "/ubus/call", token, b, 30000); goto done; }
    if (!strcmp(p, "/recovery")) { pass_on(fd, "POST", "/network/recovery", token, b, 15000); goto done; }
    if (!strcmp(p, "/dns")) { o = dns_post(j, &why); code = 400; }
    else if (!strcmp(p, "/fetch")) { o = fetch_post(j, &why); code = 409; }
    else if (!strcmp(p, "/whois")) { o = whois(j, &why); code = 502; }
    else if (!strcmp(p, "/keys")) { o = keys_post(j, &why); code = 400; }
    else if (!strcmp(p, "/service")) code = service(s_of(j, "id"), &why);
    else if (!strcmp(p, "/own")) code = own_post(j, &why);
    else if (!strcmp(p, "/update")) code = up_post(j, &why);
    else if (!strcmp(p, "/batch")) code = batch_post(j, &why);
    else if (!strcmp(p, "/tool")) code = tool_post(j, &why);
    else if (!strcmp(p, "/pcap")) code = cap_post(j, &why);
    else if (!strcmp(p, "/ips")) { if (cJSON_IsTrue(cJSON_GetObjectItem(j, "clear"))) (void)write_file("admin-ip.json", "{}"); else g_ipnow = 1; code = 0; }
    else if (!strcmp(p, "/prefs")) { code = body_len > 65536 ? 413 : write_json("admin.json", j) ? 507 : 0; why = code == 413 ? "内容过长" : "保存失败，存储空间可能不足"; }
    else if (!strcmp(p, "/rescue")) {           /* 临时关掉全部分流: the script that needs nothing else to work */
        char s[260]; char *argv[] = { "/bin/sh", s, NULL }, r[400];
        snprintf(s, sizeof s, "%s/scripts/proxy_off.sh", g_home);
        if (access(s, R_OK)) { why = "设备缺少恢复脚本"; code = 404; } else { (void)run_read(argv, r, sizeof r, 100); life_note("通过网页后台关闭全部分流"); code = 0; }
    }
    if (o) out(fd, o); else if (code) bad(fd, code, why); else fine(fd);
done:
    cJSON_Delete(j);
    explicit_bzero(b, (size_t)body_len);
    free(b);
}
