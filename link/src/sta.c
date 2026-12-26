/* SPDX-License-Identifier: MIT
 * From the Wi-Fi driver's own counters ("iw dev X station dump"). What the modem hardware forwards by itself is in
 * them too, which the firewall's and the interfaces' counters miss. */
#define _GNU_SOURCE
#include "sta.h"
#include "net.h"
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define MANY 64
typedef struct { char mac[18]; long long rx, tx; double down, up; int signal; double rate; long at, seen; } sta_t;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static sta_t S[MANY];
static int n;

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static void keep(const char *mac, long long rx, long long tx, int sig, double rate, long now)
{
    sta_t *s = NULL;
    for (int i = 0; i < n && !s; i++) if (!strcasecmp(S[i].mac, mac)) s = &S[i];
    if (!s) {
        int o = 0;
        if (n < MANY) s = &S[n++];
        else { for (int i = 1; i < n; i++) if (S[i].seen < S[o].seen) o = i; s = &S[o]; }
        memset(s, 0, sizeof *s);
        snprintf(s->mac, sizeof s->mac, "%.17s", mac);
        s->rx = rx; s->tx = tx; s->at = now;
    } else if (rx < s->rx || tx < s->tx || now - s->at > 30000) {       /* connected anew, or nobody looked for a while */
        s->rx = rx; s->tx = tx; s->at = now; s->down = s->up = 0;
    } else if (now - s->at >= 900) {
        double t = (double)(now - s->at) / 1000;
        s->up = (double)(rx - s->rx) / t;                               /* the access point receives what the device sends */
        s->down = (double)(tx - s->tx) / t;
        s->rx = rx; s->tx = tx; s->at = now;
    }
    s->signal = sig;
    s->rate = rate;
    s->seen = now;
}

static void read_if(const char *iw, const char *dev, long now)
{
    static char b[65536];
    char *argv[] = { (char *)iw, "dev", (char *)dev, "station", "dump", NULL }, mac[18] = "", *save = NULL;
    long long rx = 0, tx = 0;
    int sig = 0;
    double rate = 0;
    if (run_read(argv, b, sizeof b, 3) <= 0) return;
    for (char *l = strtok_r(b, "\n", &save); ; l = strtok_r(NULL, "\n", &save)) {
        if (!l || !strncmp(l, "Station ", 8)) {
            if (mac[0]) keep(mac, rx, tx, sig, rate, now);
            if (!l) break;
            snprintf(mac, sizeof mac, "%.17s", l + 8);
            if (strspn(mac, "0123456789abcdefABCDEF:") != 17) mac[0] = 0;
            rx = tx = sig = 0;
            rate = 0;
            continue;
        }
        while (*l == ' ' || *l == '\t') l++;
        if (!strncmp(l, "rx bytes:", 9)) rx = atoll(l + 9);
        else if (!strncmp(l, "tx bytes:", 9)) tx = atoll(l + 9);
        else if (!strncmp(l, "signal:", 7)) sig = atoi(l + 7);
        else if (!strncmp(l, "tx bitrate:", 11)) rate = atof(l + 11);
    }
}

cJSON *sta_speeds(void)
{
    static const char *const BIN[] = { "/usr/sbin/iw", "/sbin/iw", "/usr/bin/iw" };
    const char *iw = NULL;
    cJSON *o = cJSON_CreateObject(), *a;
    DIR *d;
    struct dirent *e;
    long now = now_ms();
    const char *net = "/sys/class/net";
#ifdef LINK_TEST
    iw = getenv("LINK_IW");
    if (getenv("LINK_NETDIR")) net = getenv("LINK_NETDIR");
#endif
    for (size_t i = 0; !iw && i < sizeof BIN / sizeof BIN[0]; i++) if (!access(BIN[i], X_OK)) iw = BIN[i];
    pthread_mutex_lock(&mu);
    if (iw && (d = opendir(net))) {
        while ((e = readdir(d))) {
            char p[400];
            if (e->d_name[0] == '.' || strlen(e->d_name) > 15) continue;
            snprintf(p, sizeof p, "%s/%s/phy80211", net, e->d_name);
            if (!access(p, F_OK)) read_if(iw, e->d_name, now);
        }
        closedir(d);
    }
    cJSON_AddBoolToObject(o, "ok", 1);
    a = cJSON_AddArrayToObject(o, "list");
    for (int i = 0; i < n; i++) {
        cJSON *q;
        if (S[i].seen != now) continue;
        q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "mac", S[i].mac);
        cJSON_AddNumberToObject(q, "down", (double)(long long)S[i].down);
        cJSON_AddNumberToObject(q, "up", (double)(long long)S[i].up);
        cJSON_AddNumberToObject(q, "total_down", (double)S[i].tx);
        cJSON_AddNumberToObject(q, "total_up", (double)S[i].rx);
        cJSON_AddNumberToObject(q, "signal", S[i].signal);
        cJSON_AddNumberToObject(q, "rate", S[i].rate);
        cJSON_AddItemToArray(a, q);
    }
    pthread_mutex_unlock(&mu);
    return o;
}
