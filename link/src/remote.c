/* SPDX-License-Identifier: MIT
 * The way in from outside, and a word to the phone when a message has come.
 *
 *   GET  /remote           {"installed", "on", "state": off|starting|login|approve|on|down, "url", "ip", "name", "user", "expires", "why",
 *                           "lan", "key", "alert": {"on", "kind": bark|ntfy, "to", "sent_at", "error"}}
 *   POST /remote/set       {"on": true}
 *   POST /remote/logout    {}                     this device leaves the account; the way in stays on and waits for a new login
 *   POST /remote/alert     {"on": true, "to": "https://api.day.app/KEY"}   or "https://ntfy.sh/TOPIC", "kind" when it is neither
 *   POST /remote/test      {}                     sends one now
 *   GET  /remote/hello?n=  {"proof"}              without a token, see below
 *
 * The way in is a program of its own, topflow-remote (Tailscale's tsnet; its source is in remote/). It runs while it
 * is wanted, reports its state in lines of JSON and ends with this service, because its input ends then. It lets in
 * two ports only, and knocks at the LAN address with them, so everybody coming that way is asked for the token.
 *
 * The proof: away from home "192.168.0.1" is somebody else's router, and the App would hand it the token. So the App
 * learns a key here once, over a connection it has logged in on, and later asks every address for
 * HMAC-SHA256(key, "topflow " + its number of the moment) before it says anything else.
 *
 * The word to the phone names the card and nothing more: neither who wrote nor what. It goes through the servers of
 * Bark or ntfy, which are not ours. */
#define _GNU_SOURCE
#include "remote.h"
#include "life.h"
#include "net.h"
#include "sha256.h"
#include "sms.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
static const char *const CARD[3] = { "5G", "4G1", "4G2" };
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char g_home[200], g_bin[260], g_dir[260];
static struct {
    int on, alert, ntfy;
    char key[65], to[300];
    struct { long at, id; } seen[3];    /* the newest message the phone was told of, by card */
} C;                                    /* kept in remote.json; mu */
static struct {
    char state[12], url[200], ip[20], name[160], user[120], why[160], err[160];
    long long expires;
    time_t sent_at;
    int again, leave;                   /* start anew; leave the account */
} V = { .state = "off" };               /* mu */

static long mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static const char *s_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static double n_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static int yes(cJSON *o, const char *k) { return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, k)); }
static int installed(void) { return !access(g_bin, X_OK); }

/* ------------------------------------------------ kept settings */

static int save(void)                   /* mu held. The key is as good as a password: only root reads the file */
{
    char p[240], tmp[250], *b;
    cJSON *o = cJSON_CreateObject(), *a;
    int fd, ok = 0;
    cJSON_AddBoolToObject(o, "on", C.on);
    cJSON_AddStringToObject(o, "key", C.key);
    cJSON_AddBoolToObject(o, "alert", C.alert);
    cJSON_AddBoolToObject(o, "ntfy", C.ntfy);
    cJSON_AddStringToObject(o, "to", C.to);
    a = cJSON_AddArrayToObject(o, "seen");
    for (int l = 0; l < 3; l++) { cJSON *q = cJSON_CreateObject(); cJSON_AddNumberToObject(q, "at", (double)C.seen[l].at); cJSON_AddNumberToObject(q, "id", (double)C.seen[l].id); cJSON_AddItemToArray(a, q); }
    b = cJSON_Print(o);
    cJSON_Delete(o);
    snprintf(p, sizeof p, "%s/remote.json", g_home);
    snprintf(tmp, sizeof tmp, "%s.new", p);
    if (b && (fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)) >= 0) {
        ok = write(fd, b, strlen(b)) == (ssize_t)strlen(b) && !fsync(fd);
        close(fd);
        if (!ok || rename(tmp, p)) { unlink(tmp); ok = 0; }
    }
    free(b);
    return ok ? 0 : -1;
}
static void read_kept(void)
{
    char p[240], b[4096];
    FILE *f;
    size_t n;
    cJSON *o, *a;
    snprintf(p, sizeof p, "%s/remote.json", g_home);
    if (!(f = fopen(p, "re"))) return;
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    if (!(o = cJSON_Parse(b))) return;
    C.on = yes(o, "on");
    C.alert = yes(o, "alert");
    C.ntfy = yes(o, "ntfy");
    if (strlen(s_of(o, "key")) == 64) snprintf(C.key, sizeof C.key, "%s", s_of(o, "key"));
    if (strlen(s_of(o, "to")) < sizeof C.to) snprintf(C.to, sizeof C.to, "%s", s_of(o, "to"));
    a = cJSON_GetObjectItem(o, "seen");
    for (int l = 0; l < 3; l++) { cJSON *q = cJSON_GetArrayItem(a, l); C.seen[l].at = (long)n_of(q, "at"); C.seen[l].id = (long)n_of(q, "id"); }
    cJSON_Delete(o);
}

/* ------------------------------------------------ the proof */

static void hex_of(const unsigned char *d, char out[65]) { for (int i = 0; i < 32; i++) sprintf(out + i * 2, "%02x", d[i]); }
int remote_hello(const char *query, char hex[65])
{
    unsigned char k[64] = { 0 }, d[32];
    char m[80];
    EUICC_SHA256_CTX c;
    if (strncmp(query, "n=", 2) || strlen(query) != 34 || strspn(query + 2, "0123456789abcdef") != 32) return -1;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < 32; i++) { unsigned v = 0; (void)sscanf(C.key + i * 2, "%2x", &v); k[i] = (unsigned char)v; }
    pthread_mutex_unlock(&mu);
    snprintf(m, sizeof m, "topflow %s", query + 2);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36;
    euicc_sha256_init(&c); euicc_sha256_update(&c, k, 64); euicc_sha256_update(&c, (const uint8_t *)m, strlen(m)); euicc_sha256_final(&c, d);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36 ^ 0x5c;
    euicc_sha256_init(&c); euicc_sha256_update(&c, k, 64); euicc_sha256_update(&c, d, 32); euicc_sha256_final(&c, d);
    explicit_bzero(k, sizeof k);
    hex_of(d, hex);
    return 0;
}

/* ------------------------------------------------ the program */

static int lan_ip(char *o, size_t cap)
{
    struct ifaddrs *all, *i;
    o[0] = 0;
#ifdef LINK_TEST
    if (getenv("REMOTE_LAN")) { snprintf(o, cap, "%s", getenv("REMOTE_LAN")); return 0; }
#endif
    if (getifaddrs(&all)) return -1;
    for (i = all; i && !o[0]; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, "br-lan")) inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr, o, (socklen_t)cap);
    freeifaddrs(all);
    return o[0] ? 0 : -1;
}

static void now_is(const char *state, const char *why)
{
    pthread_mutex_lock(&mu);
    snprintf(V.state, sizeof V.state, "%s", state);
    snprintf(V.why, sizeof V.why, "%s", why);
    V.url[0] = V.ip[0] = V.user[0] = V.name[0] = 0;
    V.expires = 0;
    pthread_mutex_unlock(&mu);
}

static void line(const char *s)         /* one report */
{
    static const char *const OK[] = { "starting", "login", "approve", "on", "off" };
    cJSON *o = cJSON_Parse(s);
    const char *st = s_of(o, "state");
    for (size_t i = 0; i < sizeof OK / sizeof OK[0]; i++) if (!strcmp(st, OK[i])) {
        int was;
        pthread_mutex_lock(&mu);
        was = !strcmp(V.state, "on");
        /* stopped by the account's owner, not by our switch */
        snprintf(V.state, sizeof V.state, "%s", strcmp(st, "off") ? st : "down");
        snprintf(V.why, sizeof V.why, "%s", !strcmp(st, "off") ? "已停用" : !strcmp(s_of(o, "why"), "offline") ? "Tailscale 显示设备离线" : "");
        snprintf(V.url, sizeof V.url, "%.199s", s_of(o, "url"));
        snprintf(V.ip, sizeof V.ip, "%.19s", s_of(o, "ip"));
        snprintf(V.name, sizeof V.name, "%.159s", s_of(o, "name"));
        snprintf(V.user, sizeof V.user, "%.119s", s_of(o, "user"));
        V.expires = (long long)n_of(o, "expires");
        pthread_mutex_unlock(&mu);
        if (!strcmp(st, "on") && !was) life_note("远程访问已连接");
        if (!strcmp(st, "login") && was) life_note("远程访问登录已过期，请重新登录");
    }
    cJSON_Delete(o);
}

/* One run of it, from start to end. 0 ended because it was asked to, else it fell over */
static int run_once(const char *ip)
{
    static const char *const PASS[] = { "PATH=", "HOME=", "TZ=",
#ifdef LINK_TEST
        "FAKE_REMOTE=", "TOPFLOW_REMOTE_",
#endif
    };
    int in[2], out[2], e, st = 0, asked = 0;
    size_t n = 0;
    char b[2048];
    pid_t pid;
    long until = 0;
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    char *argv[] = { g_bin, g_dir, "topflow", (char *)ip, REMOTE_PORTS, NULL }, *env[16];
    int ne = 0;

    for (char **p = environ; *p && ne < 12; p++)         /* nothing else: some words there would change what the program does */
        for (size_t i = 0; i < sizeof PASS / sizeof PASS[0]; i++) if (!strncmp(*p, PASS[i], strlen(PASS[i]))) { env[ne++] = *p; break; }
    env[ne++] = "GOMEMLIMIT=64MiB"; env[ne++] = "GOGC=50"; env[ne] = NULL;
    if (mkdir(g_dir, 0700) && errno != EEXIST) return -1;
    if (pipe2(in, O_CLOEXEC)) return -1;
    if (pipe2(out, O_CLOEXEC)) { close(in[0]); close(in[1]); return -1; }
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, in[0], 0);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/tmp/topflow-remote.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID);
    e = posix_spawn(&pid, g_bin, &fa, &at, argv, env);
    posix_spawnattr_destroy(&at);
    posix_spawn_file_actions_destroy(&fa);
    close(in[0]); close(out[1]);
    if (e) { close(in[1]); close(out[0]); return -1; }
    for (;;) {
        struct pollfd q = { out[0], POLLIN, 0 };
        int r = poll(&q, 1, 1000), stop;
        if (r > 0) {
            ssize_t g = read(out[0], b + n, sizeof b - 1 - n);
            char *nl;
            if (g < 0 && errno == EINTR) continue;
            if (g <= 0) break;
            n += (size_t)g;
            b[n] = 0;
            while ((nl = strchr(b, '\n'))) { *nl = 0; if (!asked) line(b); n -= (size_t)(nl + 1 - b); memmove(b, nl + 1, n + 1); }
            if (n == sizeof b - 1) n = 0;
        }
        if (asked) { if (mono() > until) { kill(pid, SIGKILL); until = mono() + 5; } continue; }
        {
            char here[20];
            pthread_mutex_lock(&mu);
            stop = !C.on || V.again;
            e = V.leave;
            V.again = V.leave = 0;
            pthread_mutex_unlock(&mu);
            if (!stop && !e && !lan_ip(here, sizeof here) && strcmp(here, ip)) stop = 1;        /* the device got another address */
        }
        if (e) { asked = 1; until = mono() + 25; (void)!write(in[1], "logout\n", 7); }
        else if (stop) { asked = 1; until = mono() + 12; close(in[1]); in[1] = -1; }
    }
    if (in[1] >= 0) close(in[1]);
    close(out[0]);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) ;
    return asked ? 0 : -1;
}

static void *keeper(void *x)
{
    int falls = 0;
    (void)x;
    sleep(2);                           /* one left over from the service before this one sees its input end */
    for (;;) {
        char ip[20];
        int on;
        long from = mono();
        pthread_mutex_lock(&mu);
        on = C.on;
        if (!on && V.leave) V.leave = 0;
        V.again = 0;
        pthread_mutex_unlock(&mu);
        if (!on) { now_is("off", ""); falls = 0; usleep(300000); continue; }
        if (!installed()) { now_is("down", "缺少远程访问程序，请重新安装 TopFlow"); sleep(2); continue; }
        if (lan_ip(ip, sizeof ip)) { now_is("starting", "正在等待局域网就绪"); sleep(1); continue; }
        now_is("starting", "");
        if (!run_once(ip)) { falls = 0; continue; }
        if (mono() - from > 300) falls = 0;
        falls++;
        now_is("down", falls < 3 ? "程序已停止，正在重新启动" : "程序启动后立即停止，日志见 /tmp/topflow-remote.log");
        for (int i = 0; i < (falls > 6 ? 60 : falls * 5); i++) {
            pthread_mutex_lock(&mu); on = C.on && !V.again; pthread_mutex_unlock(&mu);
            if (!on) break;
            sleep(1);
        }
    }
    return NULL;
}

/* ------------------------------------------------ a word to the phone */

/* https://host/.../LAST -> the server and the last part, which is the key of Bark or the topic of ntfy */
static int target(const char *to, char *base, size_t cap, char *last, size_t lcap)
{
    const char *h = to + 8, *e;
    size_t n = strlen(to);
    if (strncmp(to, "https://", 8) || n >= 280) return -1;
    for (const char *p = to; *p; p++) if ((unsigned char)*p <= 32 || (unsigned char)*p > 126 || strchr("\"'\\`{}[]<>@?#", *p)) return -1;
    while (n && to[n - 1] == '/') n--;
    e = memrchr(to, '/', n);
    if (!e || e < h || e == h || !strchr(h, '.') || (size_t)(to + n - e - 1) >= lcap || to + n - e < 5) return -1;
    snprintf(last, lcap, "%.*s", (int)(to + n - e - 1), e + 1);
    snprintf(base, cap, "%.*s", (int)(e - to), to);
    return strspn(last, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_") == strlen(last) ? 0 : -1;
}
static int kind_of(const char *to, const char *said)    /* 1 ntfy, 0 Bark, -1 it has to be said */
{
    if (!strcmp(said, "ntfy")) return 1;
    if (!strcmp(said, "bark")) return 0;
    return !strncmp(to, "https://ntfy.sh/", 16) ? 1 : !strncmp(to, "https://api.day.app/", 20) ? 0 : -1;
}

static int push(const char *text)       /* 0 the server took it */
{
    static const char *const H[] = { "Content-Type: application/json; charset=utf-8", NULL };
    char to[300], base[300], last[80], url[320], *b;
    int ntfy, r;
    uint32_t code = 0, n = 0;
    uint8_t *rx = NULL;
    cJSON *o;

    pthread_mutex_lock(&mu);
    snprintf(to, sizeof to, "%s", C.to);
    ntfy = C.ntfy;
    pthread_mutex_unlock(&mu);
    if (target(to, base, sizeof base, last, sizeof last)) return -1;
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, ntfy ? "topic" : "device_key", last);
    cJSON_AddStringToObject(o, "title", "TopFlow");
    cJSON_AddStringToObject(o, ntfy ? "message" : "body", text);
    if (!ntfy) cJSON_AddStringToObject(o, "group", "TopFlow");
    b = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    snprintf(url, sizeof url, ntfy ? "%s/" : "%s/push", base);
    r = b ? https_post(url, H, (const uint8_t *)b, strlen(b), &code, &rx, &n, 20) : -1;
    free(b);
    free(rx);
    pthread_mutex_lock(&mu);
    if (r) snprintf(V.err, sizeof V.err, "发送失败，设备未联网或无法连接服务器");
    else if (code < 200 || code > 299) snprintf(V.err, sizeof V.err, code == 400 || code == 404 ? "服务器无法识别此地址，请重新复制（%u）" : code == 429 ? "发送过于频繁，服务器暂停接收（%u）" : "服务器拒绝接收（%u）", code);
    else { V.err[0] = 0; V.sent_at = time(NULL); r = 0; }
    pthread_mutex_unlock(&mu);
    return r || code < 200 || code > 299 ? -1 : 0;
}

/* The newest message of each card now. told: these are known already. Returns the cards with a new one, bit by bit */
static int look(int told)
{
    cJSON *s = sms_state(0, NULL), *c;
    int fresh = 0, dirty = 0;
    pthread_mutex_lock(&mu);
    cJSON_ArrayForEach(c, cJSON_GetObjectItem(s, "cards")) for (int l = 0; l < 3; l++) if (!strcmp(s_of(c, "card"), CARD[l]) && yes(c, "ok")) {
        long at = (long)n_of(c, "last_at"), id = (long)n_of(c, "last");
        if (at < C.seen[l].at || (at == C.seen[l].at && id <= C.seen[l].id)) continue;
        if (!told && yes(c, "last_unread")) fresh |= 1 << l;       /* read already, on the screen or in the App: no need */
        C.seen[l].at = at; C.seen[l].id = id;
        dirty = 1;
    }
    if (dirty) (void)save();
    pthread_mutex_unlock(&mu);
    cJSON_Delete(s);
    return fresh;
}

static void *herald(void *x)
{
    int owed = 0, tries = 0;
    long next = 0;
    (void)x;
    for (;;) {
        int on, quick = 0;
#ifdef LINK_TEST
        quick = getenv("LINK_QUICK") != NULL;
#endif
        for (int i = 0; i < (quick ? 1 : 20); i++) sleep(1);
        pthread_mutex_lock(&mu); on = C.alert && C.to[0]; pthread_mutex_unlock(&mu);
        if (!on) { owed = tries = 0; continue; }
        {
            int f = look(0);
            if (f & ~owed) next = 0;
            owed |= f;
        }
        if (owed && mono() >= next) {
            char t[80] = "";
            for (int l = 0; l < 3; l++) if (owed >> l & 1) snprintf(t + strlen(t), sizeof t - strlen(t), "%s卡 %d", t[0] ? "、" : "", l + 1);
            snprintf(t + strlen(t), sizeof t - strlen(t), " 有新短信");
            if (!push(t)) owed = tries = 0;
            else if (++tries > 8) { life_note("新短信提醒发送失败"); owed = tries = 0; }
            else next = mono() + (quick ? 1 : 30L << (tries < 5 ? tries : 5));
        }
    }
    return NULL;
}

/* ------------------------------------------------ asked for */

cJSON *remote_state(void)
{
    cJSON *o = cJSON_CreateObject(), *a;
    char lan[20];
    (void)lan_ip(lan, sizeof lan);
    pthread_mutex_lock(&mu);
    cJSON_AddBoolToObject(o, "installed", installed());
    cJSON_AddBoolToObject(o, "on", C.on);
    cJSON_AddStringToObject(o, "state", V.state);
    cJSON_AddStringToObject(o, "url", V.url);
    cJSON_AddStringToObject(o, "ip", V.ip);
    cJSON_AddStringToObject(o, "name", V.name);
    cJSON_AddStringToObject(o, "user", V.user);
    cJSON_AddNumberToObject(o, "expires", (double)V.expires);
    cJSON_AddStringToObject(o, "why", V.why);
    cJSON_AddStringToObject(o, "lan", lan);
    cJSON_AddStringToObject(o, "key", C.key);
    a = cJSON_AddObjectToObject(o, "alert");
    cJSON_AddBoolToObject(a, "on", C.alert);
    cJSON_AddStringToObject(a, "kind", !C.to[0] ? "" : C.ntfy ? "ntfy" : "bark");
    cJSON_AddStringToObject(a, "to", C.to);
    cJSON_AddNumberToObject(a, "sent_at", (double)V.sent_at);
    cJSON_AddStringToObject(a, "error", V.err);
    pthread_mutex_unlock(&mu);
    return o;
}

int remote_post(const char *path, cJSON *j, const char **why)
{
    static _Thread_local char err[160];
    cJSON *on = cJSON_GetObjectItemCaseSensitive(j, "on");
    int bad = 0;

    if (!strcmp(path, "/remote/set")) {
        if (!cJSON_IsBool(on)) { *why = "缺少开关参数"; return 400; }
        if (cJSON_IsTrue(on) && !installed()) { *why = "缺少远程访问程序，请重新安装 TopFlow"; return 409; }
        pthread_mutex_lock(&mu);
        if (C.on != cJSON_IsTrue(on)) { C.on = cJSON_IsTrue(on); snprintf(V.state, sizeof V.state, "%s", C.on ? "starting" : "off"); V.ip[0] = V.url[0] = 0; bad = save(); }
        pthread_mutex_unlock(&mu);
    } else if (!strcmp(path, "/remote/logout")) {
        pthread_mutex_lock(&mu);
        if (!C.on || strcmp(V.state, "on")) { pthread_mutex_unlock(&mu); *why = "当前未登录"; return 409; }
        V.leave = 1;
        snprintf(V.state, sizeof V.state, "starting"); V.ip[0] = V.url[0] = V.user[0] = V.name[0] = 0;
        pthread_mutex_unlock(&mu);
    } else if (!strcmp(path, "/remote/alert")) {
        const char *to = cJSON_HasObjectItem(j, "to") ? s_of(j, "to") : NULL;
        char base[300], last[80];
        int kind = 0;
        if (to && to[0]) {
            if (target(to, base, sizeof base, last, sizeof last)) { *why = "地址无效，须从 Bark 或 ntfy 复制，以 https:// 开头"; return 400; }
            if ((kind = kind_of(to, s_of(j, "kind"))) < 0) { *why = "自建服务器，请选择 Bark 或 ntfy"; return 400; }
        }
        if (cJSON_IsTrue(on)) (void)look(1);            /* what is there already is not new */
        pthread_mutex_lock(&mu);
        if (to) { snprintf(C.to, sizeof C.to, "%s", to); C.ntfy = kind; V.err[0] = 0; V.sent_at = 0; }
        if (cJSON_IsBool(on)) C.alert = cJSON_IsTrue(on);
        if (C.alert && !C.to[0]) { C.alert = 0; *why = "请先填写推送地址"; (void)save(); pthread_mutex_unlock(&mu); return 400; }
        bad = save();
        pthread_mutex_unlock(&mu);
    } else if (!strcmp(path, "/remote/test")) {
        pthread_mutex_lock(&mu); bad = !C.to[0]; pthread_mutex_unlock(&mu);
        if (bad) { *why = "请先填写推送地址"; return 400; }
        if (push("测试消息。收到新短信时以此方式提醒，仅注明 SIM 卡")) { pthread_mutex_lock(&mu); snprintf(err, sizeof err, "%s", V.err); pthread_mutex_unlock(&mu); *why = err; return 502; }
        return 0;
    } else { *why = "不支持此功能"; return 404; }
    if (bad) { *why = "保存失败，存储空间可能不足"; return 500; }
    return 0;
}

void remote_start(const char *home)
{
    pthread_t t;
    pthread_attr_t at;
    snprintf(g_home, sizeof g_home, "%s", home);
    snprintf(g_bin, sizeof g_bin, "%s/bin/topflow-remote", home);
    snprintf(g_dir, sizeof g_dir, "%s/remote", home);
    read_kept();
    if (!C.key[0]) {
        unsigned char r[32];
        if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) return;
        hex_of(r, C.key);
        (void)save();
    }
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 192 * 1024);
    (void)pthread_create(&t, &at, keeper, NULL);
    (void)pthread_create(&t, &at, herald, NULL);
}
