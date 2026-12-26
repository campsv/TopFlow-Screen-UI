/* topflow-linkd: the eSIM service of the TopFlow screen, also for the phone app.
 *   http://127.0.0.1:9470   for programs on the device
 *   http://<device>:9470    from the LAN, with the token that zwrt-datad gives out at its own login
 * SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "guard.h"
#include "admin.h"
#include "care.h"
#include "cfg.h"
#include "dev.h"
#include "esim.h"
#include "jsint.h"
#include "life.h"
#include "net.h"
#include "page.h"
#include "probe.h"
#include "proxy.h"
#include "qmi.h"
#include "lan.h"
#include "sms.h"
#include "remote.h"
#include "split.h"
#include "stats.h"
#include "sta.h"
#include "version.h"
#include <ctype.h>
#include <arpa/inet.h>
#include <cJSON.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define MAX_BODY 4096
#define MAX_CLIENTS 24
static int g_port = LINK_PORT;
#define MAX_FAR 18                      /* of them not from this device: the screen always gets through */
#define HEAD_S 15                       /* for a whole request with its small body: a trickle does not hold a place */
static int g_clients, g_far;

static int token_ok(const char *t)
{
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static char good[200];
    static time_t until;
    static char b[65536];
    struct timespec now;
    int ok;

    if (!t[0] || strlen(t) >= sizeof good || strspn(t, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_.~+/=") != strlen(t)) return 0;
    clock_gettime(CLOCK_MONOTONIC, &now);
    pthread_mutex_lock(&mu);
    ok = now.tv_sec < until && !strcmp(good, t);
    if (!ok) {              /* datad decides, and the answer holds for a few seconds */
        ok = local_http(9461, "GET", "/version", t, NULL, b, sizeof b, 4000) == 200;
        if (ok) { snprintf(good, sizeof good, "%s", t); until = now.tv_sec + 10; }
    }
    pthread_mutex_unlock(&mu);
    return ok;
}

static void answer(int fd, int code, cJSON *o)
{
    const char *text = code == 200 ? "OK" : code == 401 ? "Unauthorized" : code == 404 ? "Not Found" : code == 409 ? "Conflict" : "Error";
    char *b = cJSON_PrintUnformatted(o), h[220];
    size_t n = b ? strlen(b) : 0, at = 0;
    int l = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", code, text, n);
    if (send(fd, h, (size_t)l, MSG_NOSIGNAL) == l)
        while (at < n) {
            ssize_t r = send(fd, b + at, n - at, MSG_NOSIGNAL);
            if (r <= 0) break;
            at += (size_t)r;
        }
    free(b);
    cJSON_Delete(o);
}

static void problem(int fd, int code, const char *what)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", 0);
    cJSON_AddStringToObject(o, "error", what);
    answer(fd, code, o);
}

static const char *str(cJSON *j, const char *k)
{
    cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

/* The Host line: 1 this device itself, 0 an address or a name of a home network, -1 somebody's name on the internet.
 * 127.0.0.1 is asked for no password, and a web page can have a name that leads there (by mihomo, see fence() in
 * proxy.c) or to 192.168.0.1. The browser then still says that name here, and cannot say another. */
static int host_kind(const char *h)
{
    static const char *const HOME[] = { ".ts.net", ".lan", ".local", ".home", ".localdomain", ".ztedevice.com" };
    char t[128], c;
    unsigned a, b, x, y;
    size_t n;
    snprintf(t, sizeof t, "%s", h);
    t[strcspn(t, ":")] = 0;
    n = strlen(t);
    if (!n) return -1;
    if (!strcasecmp(t, "localhost")) return 1;
    if (sscanf(t, "%3u.%3u.%3u.%3u%c", &a, &b, &x, &y, &c) == 4) return a == 127;
    if (!strchr(t, '.')) return 0;
    for (size_t i = 0; i < sizeof HOME / sizeof HOME[0]; i++) if (n > strlen(HOME[i]) && !strcasecmp(t + n - strlen(HOME[i]), HOME[i])) return 0;
    return -1;
}
static long mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

static void *client(void *arg)
{
    int far = (int)((intptr_t)arg & 1), kind = -1;
    long until = mono() + HEAD_S;
    int fd = (int)((intptr_t)arg >> 1), n = 0, got, code = 0, el = 0, local, body_len = 0;
    char b[8192 + MAX_BODY], method[8] = "", path[64] = "", query[64] = "", token[200] = "", *end = NULL, *p;
    const char *why = "";
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    struct timeval tv = { 10, 0 };
    cJSON *j = NULL;

    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (getpeername(fd, (struct sockaddr *)&a, &al) < 0) goto done;
    local = ntohl(a.sin_addr.s_addr) >> 24 == 127;
    if (!local && !near_by(fd, ntohl(a.sin_addr.s_addr))) goto done;
    while (!end) {
        if (n >= 8192) { problem(fd, 431, "请求过长"); goto done; }
        if (mono() > until) goto done;
        got = (int)recv(fd, b + n, (size_t)(8192 - n), 0);
        if (got <= 0) goto done;
        n += got;
        b[n] = 0;
        end = strstr(b, "\r\n\r\n");
    }
    *end = 0;
    end += 4;
    if (sscanf(b, "%7s %63s", method, path) != 2) { problem(fd, 400, "请求无效"); goto done; }
    if ((p = strchr(path, '?'))) { *p = 0; snprintf(query, sizeof query, "%s", p + 1); }
    for (p = strstr(b, "\r\n"); p; p = strstr(p, "\r\n")) {
        p += 2;
        if (!strncasecmp(p, "content-length:", 15)) body_len = atoi(p + 15);
        else if (!strncasecmp(p, "authorization: bearer ", 22)) sscanf(p + 22, "%199[^\r\n ]", token);
        else if (!strncasecmp(p, "transfer-encoding:", 18)) { problem(fd, 400, "请求无效"); goto done; }
        else if (!strncasecmp(p, "host:", 5)) { char h[128] = ""; sscanf(p + 5, " %127[^\r\n ]", h); kind = host_kind(h); }
    }
    if (local && kind != 1) local = 0;      /* not a program of this device: like anybody else, with a password */
    if (kind < 0 && !strcmp(path, "/admin/login")) { problem(fd, 403, "请使用设备地址打开管理后台"); goto done; }        /* no guessing from a web page either */
    if (!strcmp(path, "/p") && body_len >= 0 && body_len <= 262144) {       /* from the code on the screen: the code is the key */
        int good = !strncmp(query, "c=", 2) && proxy_pair_ok(query + 2);
        if (!strcmp(method, "GET")) {
            const char *t = good ? PAIR_PAGE : "<!DOCTYPE html><meta charset=UTF-8><meta name=viewport content=\"width=device-width\"><body style=\"font:18px/1.6 sans-serif;padding:28px\">二维码已过期，请在屏幕上重新打开。";
            char h[300];
            int l = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\nConnection: close\r\n\r\n", good ? "200 OK" : "403 Forbidden", strlen(t));
            if (send(fd, h, (size_t)l, MSG_NOSIGNAL) == l) (void)!send(fd, t, strlen(t), MSG_NOSIGNAL);
        } else if (!good) problem(fd, 403, "二维码已过期，请在屏幕上重新打开");
        else {
            char *big = malloc((size_t)body_len + 1);
            int at = n - (int)(end - b);
            if (!big) goto done;
            if (at > body_len) at = body_len;
            memcpy(big, end, (size_t)at);
            while (at < body_len && (got = (int)recv(fd, big + at, (size_t)(body_len - at), 0)) > 0) at += got;
            big[at] = 0;
            code = strlen(big) == (size_t)body_len ? proxy_add(big, &why) : 400;
            if (code) problem(fd, code, why[0] ? why : "接收不完整，请重试");
            else { cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "ok", 1); answer(fd, 200, o); }
            explicit_bzero(big, (size_t)body_len);
            free(big);
        }
        goto done;
    }
    if (admin_path(path) && (local || admin_open(path) || token_ok(token))) { admin_client(fd, method, path, query, end, n - (int)(end - b), body_len, token); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/remote/hello")) {         /* asked before the token is handed out */
        char h[65];
        cJSON *o;
        if (remote_hello(query, h)) { problem(fd, 400, "请求无效"); goto done; }
        cJSON_AddStringToObject(o = cJSON_CreateObject(), "proof", h);
        answer(fd, 200, o);
        goto done;
    }
    if (!local && !token_ok(token) && !admin_key_ok(token, method, path)) { problem(fd, 401, "请重新登录"); if (!strcmp(path, "/admin/update/package") && body_len > 0) admin_drain(fd, body_len - (n - (int)(end - b))); goto done; }
    if (!strcmp(method, "POST") && (!strcmp(path, "/care/restore") || !strcmp(path, "/proxy/rp/import")) && body_len > MAX_BODY && body_len <= 2 << 20) {     /* a backup, or rules, from the app */
        char *big = malloc((size_t)body_len + 1);
        int at = n - (int)(end - b);
        cJSON *o;
        if (!big) goto done;
        if (at > body_len) at = body_len;
        memcpy(big, end, (size_t)at);
        while (at < body_len && (got = (int)recv(fd, big + at, (size_t)(body_len - at), 0)) > 0) at += got;
        big[at] = 0;
        o = at == body_len ? cJSON_Parse(big) : NULL;
        free(big);
        if (!strcmp(path, "/proxy/rp/import")) {
            cJSON *r = o ? proxy_rp_post(path, o, &code, &why) : NULL;
            cJSON_Delete(o);
            if (!r) problem(fd, code ? code : 400, why && why[0] ? why : "接收不完整，请重试");
            else answer(fd, 200, r);
            goto done;
        }
        code = o ? care_restore(cJSON_GetObjectItemCaseSensitive(o, "backup"), &why) : 400;
        cJSON_Delete(o);
        if (code) problem(fd, code, why[0] ? why : "接收不完整，请重试");
        else { cJSON *r = cJSON_CreateObject(); cJSON_AddBoolToObject(r, "ok", 1); answer(fd, 200, r); }
        goto done;
    }
    if (body_len < 0 || body_len > MAX_BODY) { problem(fd, 413, "内容过长"); goto done; }
    while (n - (end - b) < body_len) {
        if (mono() > until) goto done;
        got = (int)recv(fd, b + n, sizeof b - 1 - (size_t)n, 0);
        if (got <= 0) goto done;
        n += got;
        b[n] = 0;
    }
    end[body_len] = 0;

    if (!strcmp(method, "GET") && !strcmp(path, "/version")) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", 1);
        cJSON_AddStringToObject(o, "name", "topflow-linkd");
        cJSON_AddStringToObject(o, "version", LINK_VERSION);
        cJSON_AddStringToObject(o, "device", ADMIN_VERSION);
        cJSON_AddStringToObject(o, "app", APP_VERSION);
        answer(fd, 200, o);
        goto done;
    }
    if (!strcmp(method, "GET") && !strcmp(path, "/esim")) {       /* ?line=4G1; card 1 when left out, as Apps before 2.25 do */
        int l = 0;
        if (!strncmp(query, "line=", 5)) { char t[8]; snprintf(t, sizeof t, "%.*s", (int)strcspn(query + 5, "&"), query + 5); l = esim_line(t); }
        if (l < 0) problem(fd, 404, "SIM 卡不存在"); else answer(fd, 200, esim_state(l));
        goto done;
    }
    if (!strcmp(method, "GET") && !strcmp(path, "/dev/nets")) { answer(fd, 200, dev_nets()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/dev/log")) { answer(fd, 200, life_log()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/dev/clients")) { answer(fd, 200, sta_speeds()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/dev/status")) { answer(fd, 200, life_status()); goto done; }
    if (!strcmp(method, "GET") && (!strcmp(path, "/dev/exit") || !strcmp(path, "/dev/accounts") || !strcmp(path, "/dev/job"))) {       /* one part, for the scripts */
        cJSON *o = dev_state();
        answer(fd, 200, cJSON_DetachItemFromObject(o, path + 5));
        cJSON_Delete(o);
        goto done;
    }
    if (!strcmp(method, "GET") && (!strcmp(path, "/dev/apn") || !strcmp(path, "/dev/modem") || !strncmp(path, "/dev/modem/", 11))) {
        cJSON *o = dev_module(path, query);
        if (o) answer(fd, 200, o); else problem(fd, 404, "SIM 卡不存在");
        goto done;
    }
    if (!strcmp(method, "GET") && !strcmp(path, "/dev")) { answer(fd, 200, dev_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/proxy")) { answer(fd, 200, proxy_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/proxy/rp")) { answer(fd, 200, proxy_rp_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/proxy/rp/conns")) { answer(fd, 200, proxy_rp_conns()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/proxy/rp/export")) { answer(fd, 200, proxy_rp_export()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/split")) { answer(fd, 200, split_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/sms")) { answer(fd, 200, sms_state(1, query)); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/sms/state")) { answer(fd, 200, sms_state(0, query)); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/remote")) { answer(fd, 200, remote_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/guard")) { answer(fd, 200, guard_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/lan")) { answer(fd, 200, lan_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/stats")) { answer(fd, 200, stats_state(query)); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/stats/screen")) {
        char pg[16] = "";
        if (!strncmp(query, "page=", 5)) snprintf(pg, sizeof pg, "%.*s", (int)strcspn(query + 5, "&"), query + 5);
        answer(fd, 200, care_has_page(pg) ? care_screen(pg) : stats_screen(query));
        goto done;
    }
    if (!strcmp(method, "GET") && !strcmp(path, "/care")) { answer(fd, 200, care_state()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/care/backup")) { answer(fd, 200, care_backup()); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/widget")) { cJSON *o = stats_widget(); care_widget(o); answer(fd, 200, o); goto done; }
    if (!strcmp(method, "GET") && !strcmp(path, "/stats/export")) { answer(fd, 200, stats_export(query)); goto done; }
    if (strcmp(method, "POST")) { problem(fd, 404, "不支持此功能"); goto done; }
    if (!strcmp(path, "/quit") && local) {
        if (esim_busy() || dev_busy()) { problem(fd, 409, "上一操作尚未完成"); goto done; }
        problem(fd, 200, "");
        close(fd);
        esim_stop();
    }
    j = body_len ? cJSON_Parse(end) : cJSON_CreateObject();
    if (!cJSON_IsObject(j)) { problem(fd, 400, "内容非 JSON 格式"); goto done; }
    if (!strncmp(path, "/proxy/rp/", 10)) {
        cJSON *o = proxy_rp_post(path, j, &code, &why);
        if (!o) problem(fd, code ? code : 500, why ? why : "操作失败");
        else answer(fd, 200, o);
        goto done;
    }
    if (!strncmp(path, "/proxy/", 7)) {
        code = proxy_post(path, j, &why);
        if (code) problem(fd, code, why);
        else answer(fd, 200, proxy_state());
        goto done;
    }
    if (!strncmp(path, "/stats/", 7)) {
        code = stats_post(path, j, &why);
        if (code) problem(fd, code, why);
        else { cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "ok", 1); answer(fd, 200, o); }
        goto done;
    }
    if (!strncmp(path, "/care/", 6)) {
        code = care_post(path, j, &why);
        if (code) problem(fd, code, why);
        else { cJSON *o = care_state(); answer(fd, 200, o); }
        goto done;
    }
    if (!strncmp(path, "/split/", 7)) {
        code = split_post(path, j, &why);
        if (code) problem(fd, code, why);
        else answer(fd, 200, split_state());
        goto done;
    }
    if (!strncmp(path, "/sms/", 5)) {
        code = sms_post(path, j, &why);
        if (code) problem(fd, code, why);
        else answer(fd, 200, sms_state(0, NULL));
        goto done;
    }
    if (!strncmp(path, "/remote/", 8)) {
        code = remote_post(path, j, &why);
        if (code) problem(fd, code, why);
        else answer(fd, 200, remote_state());
        goto done;
    }
    if (!strncmp(path, "/guard/", 7)) {
        code = guard_post(path, j, &why);
        if (code) problem(fd, code, why);
        else answer(fd, 200, guard_state());
        goto done;
    }
    if (!strncmp(path, "/lan/", 5)) {
        if (!strcmp(path, "/lan/balance") && cJSON_GetNumberValue(cJSON_GetObjectItem(j, "mode")) > 0) {      /* an App from before 7.14: one way of sharing out at a time */
            cJSON *q = cJSON_CreateObject();
            cJSON_AddStringToObject(q, "mode", "share"); cJSON_AddNumberToObject(q, "by", cJSON_GetNumberValue(cJSON_GetObjectItem(j, "mode")));
            code = split_post("/split/mode", q, &why);
            cJSON_Delete(q);
            if (code) { problem(fd, code, why); goto done; }
        }
        code = lan_post(path, j, &why);
        if (code) problem(fd, code, why);
        else answer(fd, 200, lan_state());
        goto done;
    }
    if (!strncmp(path, "/dev/", 5)) {
        code = dev_post(path, j, &why);
        if (code) problem(fd, code, why);
        else answer(fd, 200, dev_state());
        goto done;
    }
    {
        const char *iccid = str(j, "iccid"), *name = str(j, "name"), *act = str(j, "code"), *conf = str(j, "confirm");
        const char *line = str(j, "line");
        cJSON *yes = cJSON_GetObjectItemCaseSensitive(j, "accept"), *pw = cJSON_GetObjectItemCaseSensitive(j, "power");
        if (line) el = esim_line(line);
        if (el < 0) { code = 404; why = "SIM 卡不存在"; el = 0; }
        else if (!strcmp(path, "/esim/scan")) code = esim_scan(el, cJSON_IsTrue(pw), &why);
        else if (!strcmp(path, "/esim/enable") && iccid) code = esim_enable(el, iccid, &why);
        else if (!strcmp(path, "/esim/delete") && iccid) code = esim_delete(el, iccid, &why);
        else if (!strcmp(path, "/esim/rename") && iccid && name) code = esim_rename(el, iccid, name, &why);
        else if (!strcmp(path, "/esim/download") && act) code = esim_download(el, act, conf, &why);
        else if (!strcmp(path, "/esim/answer") && cJSON_IsBool(yes)) code = esim_answer(cJSON_IsTrue(yes), conf, &why);
        else if (!strcmp(path, "/esim/notify")) code = esim_notify(el, js_int(cJSON_GetObjectItemCaseSensitive(j, "seq")), js_int(cJSON_GetObjectItemCaseSensitive(j, "sent")), &why);
        else if (!strcmp(path, "/esim/forget")) code = esim_forget(el, js_int(cJSON_GetObjectItemCaseSensitive(j, "seq")), &why);
        else if (!strcmp(path, "/esim/cancel")) code = esim_cancel(&why);
        else if (!strcmp(path, "/esim/dismiss")) code = esim_dismiss(&why);
        else { code = 404; why = "功能不存在或内容不完整"; }
    }
    if (code) problem(fd, code, why);
    else answer(fd, 200, esim_state(el));
done:
    cJSON_Delete(j);
    explicit_bzero(b, sizeof b);            /* codes and the token */
    close(fd);
    if (far) __atomic_sub_fetch(&g_far, 1, __ATOMIC_SEQ_CST);
    __atomic_sub_fetch(&g_clients, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static int probe_signal(void)           /* card 1's signal from the modem itself; asks only */
{
    qmi_t q;
    nas_sig_t s;
    int e = qmi_open(&q, QMI_NAS);
    static const char *const PORT[2] = { "V3E2WorkModemttyUSB", "V3E1WorkModemttyUSB" }, *const CMD[2] = { "mdm_1_nwinfo", "mdm_2_nwinfo" };
    for (int i = 0; i < 2; i++) for (int k = 0; k < 2; k++) {
        char c[60], o[2048];
        int r;
        snprintf(c, sizeof c, "AT+ZGETMNWINFO=%s", CMD[k]);
        r = modem_at_port(PORT[i], c, o, sizeof o, 6);
        for (char *p = o; *p; p++) {    /* where the cell is stays out of it */
            if (*p == '\r') *p = ' ';
            if ((!strncasecmp(p, "CI", 2) || !strncasecmp(p, "LAC", 3)) && (p == o || !isalnum((unsigned char)p[-1]))) for (p += 2; *p && !strchr(",;\n", *p); p++) if (isxdigit((unsigned char)*p)) *p = 'x';
            if (!*p) break;
        }
        printf("card %d %s: %d, %zu bytes\n%s\n", i + 2, CMD[k], r, strlen(o), o);
    }
    if (e) { printf("no NAS service: %d\n", e); return 1; }
    for (int i = 0; i < 3; i++) {
        e = nas_signal(&q, &s);
        printf("%d: nr %d dBm, snr %.1f, rsrq %d, n%d; lte %d dBm, snr %.1f, rsrq %d, B%d\n", e, s.nr, s.nr_snr, s.nr_rsrq, s.nr_band, s.lte, s.lte_snr, s.lte_rsrq, s.lte_band);
        sleep(1);
    }
    qmi_close(&q);
    return 0;
}

/* asked to end: the card gets its channel back first */
static sem_t g_end;
static void on_term(int s) { (void)s; sem_post(&g_end); }
static void *ender(void *a) { (void)a; while (sem_wait(&g_end)) { }
    stats_save();
    esim_stop(); }

int main(int argc, char **argv)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_ANY) };
    struct rlimit core = { 0, 0 };
    pthread_attr_t at;
    int s, one = 1;

    if (argc > 1 && !strcmp(argv[1], "--version")) { puts("topflow-linkd " LINK_VERSION); return 0; }
    if (argc > 1 && !strcmp(argv[1], "--probe")) return probe();
    if (argc > 1 && !strcmp(argv[1], "--probe2")) return probe2();
    if (argc > 1 && !strcmp(argv[1], "--probe4g")) return probe4g() + esim_probe();
    if (argc > 1 && !strcmp(argv[1], "--signal")) return probe_signal();
    if (argc > 1) g_port = atoi(argv[1]);
#ifdef LINK_TEST
    if (getenv("LINK_PORT")) g_port = atoi(getenv("LINK_PORT"));
#endif
    for (int i = 3; i < 1024; i++) close(i);        /* the screen and touch devices of the program that started this one */
    signal(SIGPIPE, SIG_IGN);
    sem_init(&g_end, 0, 0);
    setrlimit(RLIMIT_CORE, &core);
    a.sin_port = htons((uint16_t)g_port);
    s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 8) < 0) return 2;    /* one is running already */
    net_start(getenv("LINK_DIR") ? getenv("LINK_DIR") : "/tmp");
    esim_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME);
    {
        char dir[200];
        ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1);
        dir[n > 0 ? n : 0] = 0;
        if (strrchr(dir, '/')) *strrchr(dir, '/') = 0;
        dev_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME, dir);
        proxy_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME);
        lan_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME);
        split_start();
        sms_start();
        remote_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME);
        guard_start();
        stats_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME);
        care_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME, dir);
        admin_start(getenv("LINK_HOME") ? getenv("LINK_HOME") : TF_HOME);
    }
    { pthread_t t; if (!pthread_create(&t, NULL, ender, NULL)) signal(SIGTERM, on_term); }
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 128 * 1024);
    for (;;) {
        struct sockaddr_in from = { 0 };
        socklen_t fl = sizeof from;
        int c = accept4(s, (struct sockaddr *)&from, &fl, SOCK_CLOEXEC), far;
        pthread_t t;
        if (c < 0) { if (errno == EMFILE || errno == ENFILE) usleep(100000); continue; }
        far = ntohl(from.sin_addr.s_addr) >> 24 != 127;
        if (far) __atomic_add_fetch(&g_far, 1, __ATOMIC_SEQ_CST);
        if (__atomic_add_fetch(&g_clients, 1, __ATOMIC_SEQ_CST) > MAX_CLIENTS || (far && __atomic_load_n(&g_far, __ATOMIC_SEQ_CST) > MAX_FAR) ||
            pthread_create(&t, &at, client, (void *)((intptr_t)c << 1 | far))) {
            if (far) __atomic_sub_fetch(&g_far, 1, __ATOMIC_SEQ_CST);
            __atomic_sub_fetch(&g_clients, 1, __ATOMIC_SEQ_CST);
            close(c);
        }
    }
}
