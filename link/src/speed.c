/* SPDX-License-Identifier: MIT
 * Measures against speed.cloudflare.com, the service behind Cloudflare's own public speed test page, with the
 * device's curl: the data of several connections at once goes through pipes that are counted here. The first
 * second and a half doesn't count, since a connection only then gets up to speed. */
#define _GNU_SOURCE
#include "speed.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define LINES 4
#define DOWN_PART 50000000L
#define UP_PART 25000000L
#define WARM 1500
extern char **environ;
typedef struct { pid_t pid; int fd; long left; } conn_t;
static char g_base[120] = "https://speed.cloudflare.com";
static const char *g_dev, *g_bin;

static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }

static const char *find_curl(void)
{
    static const char *const BIN[] = { "/usr/bin/curl", "/bin/curl", "/usr/sbin/curl", "/data/bin/curl" };
    for (size_t i = 0; i < sizeof BIN / sizeof BIN[0]; i++) if (!access(BIN[i], X_OK)) return BIN[i];
    return NULL;
}

/* up: curl reads from the returned descriptor's other end; else it writes into it */
static int start(conn_t *c, const char *url, int up, const char *wout, int max_s)
{
    char len[40], secs[12];
    char *a[40];
    int n = 0, p[2], e;
    posix_spawn_file_actions_t fa;

    c->pid = -1;
    c->fd = -1;
    snprintf(len, sizeof len, "Content-Length: %ld", UP_PART);
    snprintf(secs, sizeof secs, "%d", max_s);
    a[n++] = (char *)g_bin; a[n++] = (char *)"-q"; a[n++] = (char *)"-s"; a[n++] = (char *)"--noproxy"; a[n++] = (char *)"*";
    a[n++] = (char *)"--connect-timeout"; a[n++] = (char *)"8"; a[n++] = (char *)"--max-time"; a[n++] = secs;
    if (!strncmp(g_base, "https", 5)) { a[n++] = (char *)"--proto"; a[n++] = (char *)"=https"; }
    if (g_dev[0]) { a[n++] = (char *)"--interface"; a[n++] = (char *)g_dev; }
    if (up) {       /* of known length, though it comes through a pipe */
        a[n++] = (char *)"-X"; a[n++] = (char *)"POST"; a[n++] = (char *)"-T"; a[n++] = (char *)"-";
        a[n++] = (char *)"-H"; a[n++] = (char *)"Transfer-Encoding:"; a[n++] = (char *)"-H"; a[n++] = len; a[n++] = (char *)"-H"; a[n++] = (char *)"Expect:";
        a[n++] = (char *)"-H"; a[n++] = (char *)"Content-Type: application/octet-stream"; a[n++] = (char *)"-o"; a[n++] = (char *)"/dev/null";
    } else a[n++] = (char *)"-f";
    if (wout) { a[n++] = (char *)"-w"; a[n++] = (char *)wout; }
    a[n++] = (char *)url;
    a[n] = NULL;
    if (pipe2(p, O_CLOEXEC)) return -1;
    posix_spawn_file_actions_init(&fa);
    if (up) { posix_spawn_file_actions_adddup2(&fa, p[0], 0); posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0); }
    else { posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0); posix_spawn_file_actions_adddup2(&fa, p[1], 1); }
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    e = posix_spawn(&c->pid, g_bin, &fa, NULL, a, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(p[up ? 0 : 1]);
    c->fd = p[up ? 1 : 0];
    if (e) { c->pid = -1; close(c->fd); c->fd = -1; return -1; }
    fcntl(c->fd, F_SETFL, O_NONBLOCK);
    c->left = up ? UP_PART : 0;
    return 0;
}

static int finish(conn_t *c, int now)   /* curl's own result */
{
    int st = 0;
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
    if (c->pid <= 0) return -1;
    if (now) kill(c->pid, SIGKILL);
    while (waitpid(c->pid, &st, 0) < 0 && errno == EINTR) ;
    c->pid = -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* Moves data for max_ms or cap bytes. Returns Mbps, < 0 failed, with curl's exit code in *err. */
static double move(int up, int max_ms, long long cap, speed_t *s, int (*tell)(const speed_t *), int from, int to, int *err, int *stop)
{
    static char b[65536];
    conn_t c[LINES];
    char url[200];
    long t0 = ms(), shown = t0, warm_at = 0;
    long long all = 0, warm = 0;
    int bad = 0;
    double v = 0;

    snprintf(url, sizeof url, up ? "%s/__up" : "%s/__down?bytes=%ld", g_base, DOWN_PART);
    *err = 0;
    for (int i = 0; i < LINES; i++) if (start(&c[i], url, up, NULL, max_ms / 1000 + 12)) bad++;
    while (bad < LINES * 2) {
        struct pollfd p[LINES];
        long now = ms(), first = warm_at ? 0 : 9000;
        if (all && now - t0 >= max_ms) break;
        if (!all && now - t0 >= first) { *err = 28; break; }
        if (all >= cap) break;
        for (int i = 0; i < LINES; i++) p[i] = (struct pollfd){ c[i].fd, up ? POLLOUT : POLLIN, 0 };
        (void)poll(p, LINES, 100);
        now = ms();
        for (int i = 0; i < LINES; i++) {
            ssize_t r = 0;
            if (c[i].fd < 0 || !p[i].revents) continue;
            for (int k = 0; k < 8; k++) {
                r = up ? (c[i].left ? write(c[i].fd, b, c[i].left < (long)sizeof b ? (size_t)c[i].left : sizeof b) : 0) : read(c[i].fd, b, sizeof b);
                if (r <= 0) break;
                if (!all) t0 = now;             /* connecting isn't speed */
                all += r;
                if (up) c[i].left -= r;
            }
            if ((r < 0 && errno != EAGAIN && errno != EINTR) || (!up && r == 0) || (up && !c[i].left)) {    /* this one is through */
                int e = finish(&c[i], up && c[i].left);
                if (e && !(up && e == -1)) { *err = e; bad++; }
                if (all < cap && now - t0 < max_ms && bad < LINES * 2) (void)start(&c[i], url, up, NULL, max_ms / 1000 + 12);
            }
        }
        if (all && !warm_at && now - t0 >= WARM) { warm_at = now; warm = all; }
        if (now - shown >= 250) {
            long d = warm_at ? now - warm_at : now - t0;
            shown = now;
            if (all && d > 100) v = (double)(warm_at ? all - warm : all) * 8 / 1000 / (double)d;
            if (up) s->up = v; else s->down = v;
            s->pct = from + (int)((double)(to - from) * (all ? (double)(now - t0) / max_ms : 0));
            if (tell(s)) { *stop = 1; break; }
        }
    }
    {
        long now = ms(), d = warm_at ? now - warm_at : now - t0;
        if (all && d > 0 && (!warm_at || d > 300)) v = (double)(warm_at ? all - warm : all) * 8 / 1000 / (double)d;
    }
    for (int i = 0; i < LINES; i++) (void)finish(&c[i], 1);
    s->used += all;
    /* what curl took but never sent out doesn't count as an upload */
    if (!all || (up && bad >= LINES && all < 4 * 1024 * 1024)) return -1;
    return v;
}

/* where it ends up, and the address to measure the delay to */
static int look(speed_t *s, char *ip, size_t cap, int *err)
{
    conn_t c;
    char url[200], b[4096], *p;
    size_t n = 0;
    long until = ms() + 12000;

    snprintf(url, sizeof url, "%s/cdn-cgi/trace", g_base);
    ip[0] = 0;
    if (start(&c, url, 0, "\nremote=%{remote_ip}\n", 10)) { *err = 2; return -1; }
    while (n < sizeof b - 1 && ms() < until) {
        struct pollfd q = { c.fd, POLLIN, 0 };
        ssize_t r;
        if (poll(&q, 1, 500) <= 0) continue;
        r = read(c.fd, b + n, sizeof b - 1 - n);
        if (r < 0 && (errno == EAGAIN || errno == EINTR)) continue;
        if (r <= 0) break;
        n += (size_t)r;
    }
    b[n] = 0;
    *err = finish(&c, ms() >= until);
    if ((p = strstr(b, "\ncolo=")) || (p = !strncmp(b, "colo=", 5) ? b - 1 : NULL)) sscanf(p + 6, "%7[A-Z]", s->colo);
    if ((p = strstr(b, "\nloc="))) sscanf(p + 5, "%7[A-Z]", s->place);
    if ((p = strstr(b, "\nremote="))) { snprintf(ip, cap, "%.45s", p + 8); ip[strcspn(ip, "\r\n")] = 0; }
    return *err || !ip[0] ? -1 : 0;
}

static double knock(const char *ip, int port)       /* one connection there and back, ms */
{
    struct sockaddr_storage a;
    socklen_t l;
    struct timespec t0, t1;
    struct pollfd p;
    int fd, e = 0;
    double r = -1;

    memset(&a, 0, sizeof a);
    if (inet_pton(AF_INET, ip, &((struct sockaddr_in *)(void *)&a)->sin_addr) == 1) { ((struct sockaddr_in *)(void *)&a)->sin_port = htons((uint16_t)port); a.ss_family = AF_INET; l = sizeof(struct sockaddr_in); }
    else if (inet_pton(AF_INET6, ip, &((struct sockaddr_in6 *)(void *)&a)->sin6_addr) == 1) { ((struct sockaddr_in6 *)(void *)&a)->sin6_port = htons((uint16_t)port); a.ss_family = AF_INET6; l = sizeof(struct sockaddr_in6); }
    else return -1;
    fd = socket(a.ss_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return -1;
    if (g_dev[0]) (void)setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, g_dev, (socklen_t)strlen(g_dev) + 1);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (connect(fd, (struct sockaddr *)&a, l) < 0 && errno != EINPROGRESS) { close(fd); return -1; }
    p = (struct pollfd){ fd, POLLOUT, 0 };
    if (poll(&p, 1, 2000) > 0) {
        l = sizeof e;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        if (!getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l) && !e) r = (double)(t1.tv_sec - t0.tv_sec) * 1000 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
    }
    close(fd);
    return r;
}

static const char *reason(int e)
{
    return e == 6 ? "未找到测速服务器，可能未联网" : e == 7 ? "无法连接测速服务器" : e == 28 ? "测速服务器无响应" : e == 22 ? "测速过于频繁，请数分钟后重试"
         : e == 35 || e == 51 || e == 60 || e == 77 ? "测速服务器证书验证失败，请检查设备时间" : e == 45 ? "此卡未联网" : "测速失败，请检查网络后重试";
}

int speed_run(const char *dev, int lite, speed_t *s, int (*tell)(const speed_t *), const char **why)
{
    char ip[48];
    double t[12], sum = 0, top = 0;
    int n = 0, err = 0, stop = 0, port = 443, quick = 0;

    memset(s, 0, sizeof *s);
    g_dev = dev;
#ifdef LINK_TEST
    if (getenv("LINK_SPEED_URL")) { snprintf(g_base, sizeof g_base, "%s", getenv("LINK_SPEED_URL")); if (strrchr(g_base, ':') > g_base + 6) port = atoi(strrchr(g_base, ':') + 1); quick = 1; }
#endif
    if (!(g_bin = find_curl())) { *why = "设备缺少 curl，无法测速"; return -1; }
    snprintf(s->stage, sizeof s->stage, "ping");
    s->pct = 3;
    if (tell(s)) return 1;
    if (look(s, ip, sizeof ip, &err)) { *why = reason(err); return -1; }
    for (int i = 0; i < 12; i++) {
        double v = knock(ip, port);
        if (v >= 0) { t[n++] = v; s->ping = n == 1 || v < s->ping ? v : s->ping; }
        s->pct = 4 + i;
        if (tell(s)) return 1;
    }
    for (int i = 1; i < n; i++) { double d = fabs(t[i] - t[i - 1]); sum += d; if (d > top) top = d; }
    s->jitter = n > 3 ? (sum - top) / (n - 2) : 0;      /* one lost packet isn't jitter */
    snprintf(s->stage, sizeof s->stage, "down");
    s->down = move(0, quick ? 2500 : lite ? 6000 : 10000, lite ? 45000000LL : 180000000LL, s, tell, 16, 58, &err, &stop);
    if (stop) return 1;
    if (s->down < 0) { s->down = 0; *why = reason(err); return -1; }
    snprintf(s->stage, sizeof s->stage, "up");
    s->up = move(1, quick ? 2500 : lite ? 5000 : 8000, lite ? 15000000LL : 60000000LL, s, tell, 58, 99, &err, &stop);
    if (stop) return 1;
    if (s->up < 0) { s->up = 0; *why = reason(err); return -1; }
    s->pct = 100;
    (void)tell(s);
    return 0;
}

/* ------------------------------------------------ 全球网测: the speedtaier-cli program (MIT, cosxs/speedtaier-cli), its JSON on stdout */

#include <cJSON.h>
static double num_at(cJSON *o, const char *a, const char *b)
{
    cJSON *x = cJSON_GetObjectItem(o, a);
    if (b) x = cJSON_GetObjectItem(x, b);
    return cJSON_IsNumber(x) ? x->valuedouble : 0;
}
int taier_run(const char *bin, const char *dev, int lite, speed_t *s, int (*tell)(const speed_t *), const char **why)
{
    static char out[262144], err_[200];
    char *a[32];
    int n = 0, p[2], st = 0, stopped = 0;
    size_t got = 0;
    pid_t pid;
    long t0 = ms(), expect = lite ? 30000 : 50000;
    posix_spawn_file_actions_t fa;
    cJSON *o, *t, *best = NULL;

    memset(s, 0, sizeof *s);
    snprintf(s->stage, sizeof s->stage, "down");
    if (access(bin, X_OK)) { *why = "未安装全球网测程序"; return -1; }
    a[n++] = (char *)bin; a[n++] = "--json"; a[n++] = "--no-update-check"; a[n++] = "--no-progress";
    a[n++] = "--family"; a[n++] = "4"; a[n++] = "--no-single";
    a[n++] = "--threads"; a[n++] = lite ? "2" : "4"; a[n++] = "--seconds"; a[n++] = lite ? "4" : "8"; a[n++] = "--latency-count"; a[n++] = "10";
    a[n++] = "--interface"; a[n++] = dev && dev[0] ? (char *)dev : "auto";
    a[n] = NULL;
    if (pipe2(p, O_CLOEXEC)) { *why = "测速程序启动失败"; return -1; }
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    if (posix_spawn(&pid, bin, &fa, NULL, a, environ)) { posix_spawn_file_actions_destroy(&fa); close(p[0]); close(p[1]); *why = "测速程序启动失败"; return -1; }
    posix_spawn_file_actions_destroy(&fa);
    close(p[1]);
    for (;;) {
        struct pollfd q = { p[0], POLLIN, 0 };
        long el = ms() - t0;
        s->pct = (int)(el * 95 / expect); if (s->pct > 95) s->pct = 95;
        snprintf(s->stage, sizeof s->stage, "%s", el < expect / 6 ? "ping" : el < expect * 3 / 5 ? "down" : "up");
        if (tell(s)) { kill(pid, SIGTERM); stopped = 1; }
        if (el > 180000) { kill(pid, SIGKILL); break; }
        if (poll(&q, 1, 500) > 0) {
            ssize_t r = read(p[0], out + got, sizeof out - 1 - got);
            if (r <= 0) break;
            got += (size_t)r;
            if (got == sizeof out - 1) break;
        }
    }
    close(p[0]);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) { }
    out[got] = 0;
    if (stopped) return 1;
    o = cJSON_Parse(out);
    cJSON_ArrayForEach(t, cJSON_GetObjectItem(o, "Tests")) {
        cJSON *v = cJSON_GetObjectItem(t, "Status");
        if (cJSON_IsString(v) && !strcmp(v->valuestring, "ok")) { best = t; break; }
    }
    if (!best) {
        cJSON *e = cJSON_GetObjectItem(o, "Error");
        cJSON *t0_ = cJSON_GetArrayItem(cJSON_GetObjectItem(o, "Tests"), 0);
        if (!cJSON_IsString(e) || !e->valuestring[0]) e = cJSON_GetObjectItem(t0_, "Error");
        snprintf(err_, sizeof err_, "全球网测失败%s%.140s", cJSON_IsString(e) && e->valuestring[0] ? "：" : "，可能无法连接其服务器", cJSON_IsString(e) ? e->valuestring : "");
        cJSON_Delete(o);
        *why = err_;
        return -1;
    }
    s->down = num_at(best, "Download", "Mbps");
    s->up = num_at(best, "Upload", "Mbps");
    s->ping = num_at(best, "IdleLatency", "MedianMs");
    s->jitter = num_at(best, "IdleLatency", "JitterMs");
    s->used = (long long)num_at(o, "DataUsageBytes", NULL);
    {
        cJSON *nd = cJSON_GetObjectItem(best, "Node"), *c = cJSON_GetObjectItem(nd, "City"), *op = cJSON_GetObjectItem(nd, "Operator");
        snprintf(s->node, sizeof s->node, "%.24s%s%.12s", cJSON_IsString(c) ? c->valuestring : "", cJSON_IsString(op) && op->valuestring[0] ? " " : "", cJSON_IsString(op) ? op->valuestring : "");
    }
    s->pct = 100;
    snprintf(s->stage, sizeof s->stage, "up");
    cJSON_Delete(o);
    return 0;
}
