/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "net.h"
#include "guard.h"
#include "roots.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
static char g_ca[160];
static _Thread_local char g_err[120];

const char *net_error(void) { return g_err; }

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

/* One request, one answer: *head the request's own lines. The status, 0 when there was no answer; the answer's body in out */
static int http_at(const struct sockaddr_in *a, const char *dev, const char *head, const char *body, char *out, size_t cap, int ms)
{
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    size_t n = 0, blen = body ? strlen(body) : 0, h = strlen(head), all = 0;
    long until = now_ms() + ms * 2L;
    char *p;
    int fd, code = 0;

    if (cap) out[0] = 0;
    fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (dev) (void)setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, dev, (socklen_t)strlen(dev) + 1);
    if (connect(fd, (const struct sockaddr *)a, sizeof *a) < 0 || send(fd, head, h, MSG_NOSIGNAL) != (ssize_t)h ||
        (blen && send(fd, body, blen, MSG_NOSIGNAL) != (ssize_t)blen)) { close(fd); return 0; }
    while (n + 1 < cap) {
        ssize_t r = recv(fd, out + n, cap - 1 - n, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        n += (size_t)r;
        out[n] = 0;
        if (!all && (p = strstr(out, "\r\n\r\n"))) {      /* a server that keeps the line open says how long its answer is */
            char *q = out;
            all = cap;
            while ((q = strchr(q, '\n')) && ++q < p) if (!strncasecmp(q, "content-length:", 15)) all = (size_t)(p + 4 - out) + strtoul(q + 15, NULL, 10);
        }
        if ((all && n >= all) || (dev && now_ms() > until)) break;
    }
    close(fd);
    if (cap) out[n] = 0;
    if (n > 12 && !strncmp(out, "HTTP/1.", 7)) code = atoi(out + 9);
    p = strstr(out, "\r\n\r\n");
    if (!p) { if (cap) out[0] = 0; return code; }
    {   /* datad answers with a length or in chunks */
        int chunked = 0;
        char *q;
        *p = 0;
        for (q = out; *q; q++) if (!strncasecmp(q, "transfer-encoding: chunked", 26)) chunked = 1;
        p += 4;
        n -= (size_t)(p - out);
        memmove(out, p, n + 1);
        if (chunked) {
            char *r = out, *w = out;
            for (;;) {
                char *e;
                unsigned long l = strtoul(r, &e, 16);
                if (e == r || !l || strncmp(e, "\r\n", 2) || (size_t)(e + 2 - out) + l > n) break;
                memmove(w, e + 2, l);
                w += l;
                r = e + 2 + l;
                if (!strncmp(r, "\r\n", 2)) r += 2;
            }
            *w = 0;
        }
    }
    return code;
}

int local_http(int port, const char *method, const char *path, const char *token, const char *body, char *out, size_t cap, int ms)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    char head[900];
    int h;

#ifdef LINK_TEST
    if (port == 9460 && getenv("LINK_DATAD")) port = atoi(getenv("LINK_DATAD"));
    if (port == 9461 && getenv("LINK_DATAD_LAN")) port = atoi(getenv("LINK_DATAD_LAN"));
    a.sin_port = htons((uint16_t)port);
#endif
    if (cap) out[0] = 0;
    h = snprintf(head, sizeof head, "%s %s HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n%s%s%sContent-Type: application/json\r\nContent-Length: %zu\r\n\r\n",
                 method, path, token ? strncmp(token, "Basic ", 6) ? "Authorization: Bearer " : "Authorization: " : "", token ? token : "", token ? "\r\n" : "", body ? strlen(body) : 0);
    if (h < 0 || (size_t)h >= sizeof head) return 0;
    return http_at(&a, NULL, head, body, out, cap, ms);
}

/* The web server on a 4G module (line 1, 2), over the network device that leads to it only */
int module_http(int line, const char *ip, const char *dev, const char *path, const char *form, char *out, size_t cap, int ms)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(80) };
    char head[1100];
    int h, code;

    if (cap) out[0] = 0;
    if (inet_pton(AF_INET, ip, &a.sin_addr) != 1) return 0;
    h = snprintf(head, sizeof head, "%s %s HTTP/1.1\r\nHost: %s\r\nReferer: http://%s/index.html\r\nConnection: close\r\n", form ? "POST" : "GET", path, ip, ip);
    if (form && h > 0 && (size_t)h < sizeof head) h += snprintf(head + h, sizeof head - (size_t)h, "Content-Type: application/x-www-form-urlencoded; charset=UTF-8\r\nContent-Length: %zu\r\n", strlen(form));
    if (h < 0 || (size_t)h + 3 > sizeof head) return 0;
    strcpy(head + h, "\r\n");
#ifdef LINK_TEST
    {   /* the stand-in answers for both modules at one place */
        char t[1200], *sp = strchr(head, ' ');
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons((uint16_t)atoi(getenv("LINK_DATAD") ? getenv("LINK_DATAD") : "9"));
        snprintf(t, sizeof t, "%.*s /m%d%s", (int)(sp - head), head, line, sp + 1);
        return http_at(&a, NULL, t, form, out, cap, ms);
    }
#endif
    (void)line;
    code = http_at(&a, dev, head, form, out, cap, ms);
    return code;
}

/* a private address from the same network as the address it talks to: not someone on the mobile side,
 * where addresses can be private too */
int near_by(int fd, uint32_t ip)
{
    struct sockaddr_in me;
    socklen_t l = sizeof me;
    struct ifaddrs *all, *i;
    int ok = 0;
#ifdef LINK_TEST
    if (getenv("LINK_LAN_ALL")) return 1;
#endif
    if (!(ip >> 24 == 10 || ip >> 20 == (172u << 4 | 1) || ip >> 16 == (192u << 8 | 168))) return 0;
    if (getsockname(fd, (struct sockaddr *)&me, &l) < 0 || getifaddrs(&all) < 0) return 0;
    for (i = all; i && !ok; i = i->ifa_next) {
        uint32_t mask;
        if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET) continue;
        if (((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr.s_addr != me.sin_addr.s_addr) continue;
        if (guard_outside(i->ifa_name)) continue;       /* a neighbour in an operator's or a hotel's network is not home */
        mask = ntohl(((struct sockaddr_in *)(void *)i->ifa_netmask)->sin_addr.s_addr);
        ok = (ip & mask) == (ntohl(me.sin_addr.s_addr) & mask);
    }
    freeifaddrs(all);
    return ok;
}

/* What a program writes. The length, or -1 when it could not run or failed */
int run_read(char *const argv[], char *out, size_t cap, int max_s)
{
    int p[2], st = 0, e;
    size_t n = 0;
    pid_t pid;
    long until = now_ms() + max_s * 1000L;
    posix_spawn_file_actions_t fa;

    out[0] = 0;
    if (pipe2(p, O_CLOEXEC)) return -1;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    e = posix_spawn(&pid, argv[0], &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(p[1]);
    if (e) { close(p[0]); return -1; }
    while (n < cap - 1) {
        struct pollfd q = { p[0], POLLIN, 0 };
        long left = until - now_ms();
        ssize_t r;
        if (left <= 0 || poll(&q, 1, (int)left) <= 0) { kill(pid, SIGKILL); break; }
        r = read(p[0], out + n, cap - 1 - n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        n += (size_t)r;
    }
    close(p[0]);
    out[n] = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) ;
    return WIFEXITED(st) && !WEXITSTATUS(st) ? (int)n : -1;
}

/* GET with the device's curl. The length, or -1 */
int https_get(const char *url, char *out, size_t cap, int max_s)
{
    static const char *const BIN[] = { "/usr/bin/curl", "/bin/curl", "/usr/sbin/curl", "/data/bin/curl" };
    char secs[12];
    snprintf(secs, sizeof secs, "%d", max_s);
    for (size_t i = 0; i < sizeof BIN / sizeof BIN[0]; i++) {
        char *argv[] = { (char *)BIN[i], "-q", "-s", "-f", "--noproxy", "*", "--connect-timeout", "5", "--max-time", secs, "-H", "Accept: application/json", (char *)url, NULL };
        if (!access(BIN[i], X_OK)) return run_read(argv, out, cap, max_s + 2);
    }
    out[0] = 0;
    return -1;
}

void net_start(const char *dir)
{
    static const char *const SYS[] = { "/etc/ssl/certs/ca-certificates.crt", "/etc/ssl/cert.pem", "/data/topflow_ui/admin/ca.pem" };     /* the device has no list of its own; some operators use an ordinary website's certificate */
    char tmp[176], buf[8192];
    int fd, in = -1;
    ssize_t r;

    snprintf(g_ca, sizeof g_ca, "%s/topflow-linkd-ca.pem", dir);
    snprintf(tmp, sizeof tmp, "%s.%d", g_ca, (int)getpid());
    unlink(tmp);
    fd = open(tmp, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) { g_ca[0] = 0; return; }
    r = write(fd, GSMA_ROOTS, sizeof GSMA_ROOTS - 1);
    for (int i = 0; i < 3 && in < 0; i++) in = open(SYS[i], O_RDONLY | O_CLOEXEC);
    if (in >= 0) {
        while (r > 0 && (r = read(in, buf, sizeof buf)) > 0) if (write(fd, buf, (size_t)r) != r) r = -1;
        close(in);
    }
    close(fd);
    if (r < 0 || rename(tmp, g_ca)) { unlink(tmp); g_ca[0] = 0; }
}

static void quote(char *o, size_t cap, const char *s)
{
    size_t n = 0;
    for (; *s && n + 3 < cap; s++) {
        if (*s == '"' || *s == '\\') o[n++] = '\\';
        if ((unsigned char)*s >= 32) o[n++] = *s;
    }
    o[n] = 0;
}

int https_post(const char *url, const char *const *headers, const uint8_t *body, size_t n, uint32_t *code, uint8_t **rx, uint32_t *rn, int max_s)
{
    static const char *const BIN[] = { "/usr/bin/curl", "/bin/curl", "/usr/sbin/curl", "/data/bin/curl" };
    const char *bin = NULL;
    char cfg[4096], q[1200], secs[12];
    int in[2] = { -1, -1 }, out[2] = { -1, -1 }, mem = -1, st = 0, rc = -1;
    size_t have = 0, cap = 65536, c = 0;
    uint8_t *buf = NULL;
    long until = now_ms() + (max_s + 5) * 1000L;
    posix_spawn_file_actions_t fa;
    pid_t pid = -1;

    g_err[0] = 0;
    *rx = NULL; *rn = 0; *code = 0;
#ifdef LINK_TEST
    bin = getenv("LINK_CURL");
#endif
    for (size_t i = 0; !bin && i < sizeof BIN / sizeof BIN[0]; i++) if (!access(BIN[i], X_OK)) bin = BIN[i];
    if (!bin) { snprintf(g_err, sizeof g_err, "设备缺少 curl，无法联网下载"); return -1; }
    if (!g_ca[0]) { snprintf(g_err, sizeof g_err, "证书文件写入失败"); return -1; }
    quote(q, sizeof q, url);
    c += (size_t)snprintf(cfg + c, sizeof cfg - c, "url = \"%s\"\n", q);
    for (; headers && *headers; headers++) {
        quote(q, sizeof q, *headers);
        c += (size_t)snprintf(cfg + c, sizeof cfg - c, "header = \"%s\"\n", q);
        if (c >= sizeof cfg) return -1;
    }
    c += (size_t)snprintf(cfg + c, sizeof cfg - c, "header = \"Expect:\"\ndata-binary = \"@/proc/self/fd/3\"\nwrite-out = \"\\n%%{http_code}\"\n");
    if (c >= sizeof cfg) return -1;
    /* the request goes through memory and a pipe: no codes in the process list or on the flash */
    mem = memfd_create("req", MFD_CLOEXEC);
    if (mem < 0 || (n && write(mem, body, n) != (ssize_t)n) || lseek(mem, 0, SEEK_SET) < 0 || pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC) || !(buf = malloc(cap))) goto done;
    if (mem == 3) { int m = fcntl(mem, F_DUPFD_CLOEXEC, 10); close(mem); mem = m; }
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, in[0], 0);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, mem, 3);
    snprintf(secs, sizeof secs, "%d", max_s);
    {
        char *argv[] = { (char *)bin, "-q", "-sS", "--proto", "=https", "--noproxy", "*", "--connect-timeout", "15", "--max-time", secs, "--cacert", g_ca, "-K", "-", NULL };
        st = posix_spawn(&pid, bin, &fa, NULL, argv, environ);
    }
    posix_spawn_file_actions_destroy(&fa);
    if (st) { pid = -1; snprintf(g_err, sizeof g_err, "curl 启动失败"); goto done; }
    close(in[0]); in[0] = -1;
    close(out[1]); out[1] = -1;
    if (write(in[1], cfg, c) != (ssize_t)c) goto done;
    close(in[1]); in[1] = -1;
    for (;;) {
        struct pollfd p = { out[0], POLLIN, 0 };
        long left = until - now_ms();
        ssize_t r;
        if (left <= 0) { kill(pid, SIGKILL); break; }
        r = poll(&p, 1, (int)left);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { kill(pid, SIGKILL); break; }
        if (have + 4096 > cap) {
            uint8_t *b;
            if (cap >= 8u << 20 || !(b = realloc(buf, cap * 2))) { kill(pid, SIGKILL); break; }
            buf = b; cap *= 2;
        }
        r = read(out[0], buf + have, cap - have - 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        have += (size_t)r;
    }
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) ;
    pid = -1;
    if (!WIFEXITED(st) || WEXITSTATUS(st)) {
        int e = WIFEXITED(st) ? WEXITSTATUS(st) : 28;
        snprintf(g_err, sizeof g_err, e == 6 ? "未找到运营商服务器，可能未联网" : e == 7 ? "无法连接运营商服务器" : e == 28 ? "运营商服务器无响应" :
                 e == 35 || e == 51 || e == 60 || e == 77 ? "运营商服务器证书验证失败" : "网络错误（curl %d）", e);
        goto done;
    }
    buf[have] = 0;
    while (have && buf[have - 1] != '\n') have--;
    if (!have) goto done;
    *code = (uint32_t)atoi((char *)buf + have);
    buf[--have] = 0;
    *rx = buf; *rn = (uint32_t)have;
    buf = NULL;
    rc = 0;
done:
    if (rc && !g_err[0]) snprintf(g_err, sizeof g_err, "网络错误");
    if (pid > 0) { kill(pid, SIGKILL); while (waitpid(pid, &st, 0) < 0 && errno == EINTR) ; }
    for (int i = 0; i < 2; i++) { if (in[i] >= 0) close(in[i]); if (out[i] >= 0) close(out[i]); }
    if (mem >= 0) close(mem);
    if (buf) { explicit_bzero(buf, have); free(buf); }
    explicit_bzero(cfg, sizeof cfg);
    return rc;
}
