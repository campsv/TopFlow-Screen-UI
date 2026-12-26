/* SPDX-License-Identifier: MIT
 * Can the two 4G modules talk to the chip of an eSIM card? Asks on each module's spare AT port. Nothing on the card is
 * changed: a channel is opened, the card's EID is read, the channel is closed again. */
#define _GNU_SOURCE
#include "probe.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define AID "A0000005591010FFFFFFFF8900000100"
static int fd = -1;

static int put(const char *s, time_t until)     /* the port takes a long command in pieces */
{
    for (size_t l = strlen(s); l; ) {
        struct pollfd p = { fd, POLLOUT, 0 };
        ssize_t r = write(fd, s, l);
        if (r > 0) { s += r; l -= (size_t)r; continue; }
        if ((r < 0 && errno != EAGAIN && errno != EINTR) || time(NULL) > until) return -1;
        (void)poll(&p, 1, 500);
    }
    return 0;
}
static int at(const char *cmd, char *out, size_t cap, int secs)         /* 1 OK, 0 an error, -1 nothing */
{
    size_t n = 0;
    time_t until = time(NULL) + secs;
    char drop[256], *e;
    while (read(fd, drop, sizeof drop) > 0) { }
    out[0] = 0;
    if (put(cmd, until) || put("\r", until)) return -1;
    while (time(NULL) <= until && n + 1 < cap) {
        struct pollfd p = { fd, POLLIN, 0 };
        ssize_t r;
        if (poll(&p, 1, 500) <= 0) continue;
        r = read(fd, out + n, cap - 1 - n);
        if (r <= 0) continue;
        n += (size_t)r;
        for (size_t i = n - (size_t)r; i < n; i++) if (!out[i]) out[i] = ' ';
        out[n] = 0;
        if (strstr(out, "\r\nOK\r\n") || strstr(out, "\nOK")) return 1;
        if ((e = strstr(out, "ERROR")) && strpbrk(e, "\r\n")) return 0;        /* with its number, which may come later */
    }
    return strstr(out, "ERROR") ? 0 : -1;
}
static void show(const char *s)         /* on one line, long numbers cut short */
{
    int run = 0;
    for (; *s; s++) {
        if (isxdigit((unsigned char)*s)) { if (++run > 10) { if (run == 11) printf("…"); continue; } } else run = 0;
        putchar(*s == '\r' || *s == '\n' ? ' ' : *s);
    }
}
static int ask(const char *cmd, char *out, size_t cap, int secs)
{
    int k = at(cmd, out, cap, secs);
    printf("    %-28.28s %s  ", cmd, k == 1 ? "可以" : k ? "没有回答" : "不行");
    show(out);
    printf("\n");
    return k;
}
static int find(const char *front, char *path, size_t cap)
{
    DIR *d = opendir("/dev");
    struct dirent *e;
    int ok = 0;
    while (d && !ok && (e = readdir(d))) if (!strncmp(e->d_name, front, strlen(front))) { snprintf(path, cap, "/dev/%s", e->d_name); ok = 1; }
    if (d) closedir(d);
    return ok;
}
static const char *payload(const char *o, const char *tag)      /* the hex in "+CGLA: 34,…", with or without quotes */
{
    const char *p = strstr(o, tag);
    p = p ? strchr(p, ',') : NULL;
    return p ? p + 1 + strspn(p + 1, " \"") : "";
}

static void module(const char *name, const char *front)
{
    char path[300], o[4096], c[300];
    struct termios t;
    int ch = -1, got = 0;
    printf("\n== %s\n", name);
    if (!find(front, path, sizeof path)) { printf("  没有找到串口 %s*\n", front); return; }
    printf("  串口 %s\n", path);
    fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { printf("  打不开\n"); return; }
    if (!tcgetattr(fd, &t)) { cfmakeraw(&t); t.c_cflag |= CLOCAL | CREAD; tcsetattr(fd, TCSANOW, &t); }
    if (at("ATE0", o, sizeof o, 3) < 0 && at("AT", o, sizeof o, 3) < 0) { printf("  这个串口不回答\n"); close(fd); return; }
    ask("ATI", o, sizeof o, 4);
    ask("AT+CPIN?", o, sizeof o, 5);
    ask("AT+CSIM=?", o, sizeof o, 4);
    ask("AT+CCHO=?", o, sizeof o, 4);
    ask("AT+CGLA=?", o, sizeof o, 4);
    ask("AT+CCHC=?", o, sizeof o, 4);
    printf("  办法 1：让模块开通道\n");
    if (ask("AT+CCHO=\"" AID "\"", o, sizeof o, 10) == 1) {
        const char *p = strpbrk(strstr(o, "CCHO:") ? strstr(o, "CCHO:") + 5 : o, "0123456789");
        ch = p ? atoi(p) : -1;
        if (ch > 0) {
            snprintf(c, sizeof c, "AT+CGLA=%d,22,%02XE2910006BF3E035C015A", ch, ch < 4 ? 0x80 | ch : 0xC0 | (ch - 4));
            if (ask(c, o, sizeof o, 10) == 1) got = !strncasecmp(payload(o, "CGLA:"), "BF3E", 4) || !strncmp(payload(o, "CGLA:"), "61", 2);
            snprintf(c, sizeof c, "AT+CCHC=%d", ch);
            ask(c, o, sizeof o, 5);
        }
    }
    if (!got) {
        printf("  办法 2：自己开通道\n");
        if (ask("AT+CSIM=10,0070000001", o, sizeof o, 8) == 1 && strlen(payload(o, "CSIM:")) >= 6) {
            const char *p = payload(o, "CSIM:");
            char two[3] = { p[0], p[1], 0 };
            ch = !strncmp(p + 2, "9000", 4) ? (int)strtol(two, NULL, 16) : -1;
            if (ch > 0 && ch < 4) {
                snprintf(c, sizeof c, "AT+CSIM=42,%02XA4040010" AID, ch);
                ask(c, o, sizeof o, 8);
                snprintf(c, sizeof c, "AT+CSIM=22,%02XE2910006BF3E035C015A", 0x80 | ch);
                if (ask(c, o, sizeof o, 8) == 1) got = !strncasecmp(payload(o, "CSIM:"), "BF3E", 4) || !strncmp(payload(o, "CSIM:"), "61", 2);
                snprintf(c, sizeof c, "AT+CSIM=10,007080%02X00", ch);
                ask(c, o, sizeof o, 5);
            }
        }
    }
    printf("  结论：%s\n", got ? "能和 eSIM 芯片说话" : "这次没有读到 eSIM 芯片");
    close(fd);
}

/* One AT command on the first /dev/<front>* port, for topflow-linkd's own use: 1 OK, 0 an error, -1 no port or no answer */
int modem_at_port(const char *front, const char *cmd, char *out, size_t cap, int secs)
{
    char path[300];
    struct termios t;
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    int k;
    out[0] = 0;
    if (!find(front, path, sizeof path)) return -1;
    pthread_mutex_lock(&one);
    if ((fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC)) < 0) { fd = -1; pthread_mutex_unlock(&one); return -1; }
    if (!tcgetattr(fd, &t)) { cfmakeraw(&t); t.c_cflag |= CLOCAL | CREAD; tcsetattr(fd, TCSANOW, &t); }
    k = at(cmd, out, cap, secs);
    close(fd);
    fd = -1;
    pthread_mutex_unlock(&one);
    return k;
}

int probe4g(void)
{
    printf("TopFlow 4G 卡检查。只读，卡上的东西不会变\n");
    module("4G1（V3E2）", "V3E2WorkModemttyUSB");
    module("4G2（V3E1）", "V3E1WorkModemttyUSB");
    printf("\n== 完\n");
    return 0;
}
