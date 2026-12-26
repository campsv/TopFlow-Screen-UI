/* SPDX-License-Identifier: MIT */
#include "qmi.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define AF_QRTR 42
#define CTRL_PORT 0xfffffffeu
typedef struct { uint16_t family; uint32_t node, port; } addr_t;   /* struct sockaddr_qrtr */

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xffff); put16(p + 2, v >> 16); }

static int readable(int fd, long until)
{
    for (;;) {
        long left = until - now_ms();
        struct pollfd p = { fd, POLLIN, 0 };
        int r;
        if (left <= 0) return QMI_E_TIMEOUT;
        r = poll(&p, 1, (int)left);
        if (r > 0) return 0;
        if (r < 0 && errno != EINTR) return -errno;
    }
}

#ifdef LINK_TEST
/* On a PC without QRTR the tests stand in for the modem: datagrams over <dir>/qmi-<service>.sock */
static int open_test(qmi_t *q, const char *dir, uint32_t service)
{
    static unsigned no;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(q->peer, sizeof q->peer, "%s/qmi-%u.sock", dir, service);
    if (access(q->peer, F_OK)) return QMI_E_NONE;
    snprintf(q->own, sizeof q->own, "%s/c%d-%u.sock", dir, (int)getpid(), no++);
    unlink(q->own);
    q->fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (q->fd < 0) return -errno;
    snprintf(a.sun_path, sizeof a.sun_path, "%s", q->own);
    if (bind(q->fd, (struct sockaddr *)&a, sizeof a) < 0) { int e = errno; qmi_close(q); return -e; }
    return 0;
}
#endif

int qmi_open(qmi_t *q, uint32_t service)
{
    uint8_t b[64] = { 0 };
    addr_t a;
    socklen_t al = sizeof a;
    long until = now_ms() + 4000;
    int got = 0;

    memset(q, 0, sizeof *q);
    q->fd = -1;
#ifdef LINK_TEST
    if (getenv("LINK_QMI_DIR")) return open_test(q, getenv("LINK_QMI_DIR"), service);
#endif
    q->fd = socket(AF_QRTR, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (q->fd < 0) return errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT ? QMI_E_NONE : -errno;
    memset(&a, 0, sizeof a);
    if (getsockname(q->fd, (struct sockaddr *)&a, &al) < 0) goto fail;
    /* ask the name service who offers it: NEW_LOOKUP, answered by NEW_SERVER packets, an empty one last */
    put32(b, 10);
    put32(b + 4, service);
    a.family = AF_QRTR;
    a.port = CTRL_PORT;
    if (sendto(q->fd, b, 20, 0, (struct sockaddr *)&a, sizeof a) < 0) goto fail;
    while (!readable(q->fd, until)) {
        ssize_t n;
        al = sizeof a;
        n = recvfrom(q->fd, b, sizeof b, 0, (struct sockaddr *)&a, &al);
        if (n < 20 || a.port != CTRL_PORT || le32(b) != 4) continue;
        if (!le32(b + 4) && !le32(b + 12) && !le32(b + 16)) break;
        if (le32(b + 4) != service) continue;
        if (!got || le32(b + 12) == 3) { q->node = le32(b + 12); q->port = le32(b + 16); got = 1; }   /* node 3: the modem itself */
    }
    if (got) return 0;
    qmi_close(q);
    return QMI_E_NONE;
fail:
    { int e = errno; qmi_close(q); return -e; }
}

void qmi_close(qmi_t *q)
{
    if (q->fd >= 0) close(q->fd);
    if (q->own[0]) unlink(q->own);
    q->fd = -1;
    q->own[0] = 0;
}

static int put(qmi_t *q, const uint8_t *b, size_t n)
{
    ssize_t r;
    if (q->peer[0]) {
        struct sockaddr_un u = { .sun_family = AF_UNIX };
        snprintf(u.sun_path, sizeof u.sun_path, "%s", q->peer);
        r = sendto(q->fd, b, n, 0, (struct sockaddr *)&u, sizeof u);
    } else {
        addr_t a = { AF_QRTR, q->node, q->port };
        r = sendto(q->fd, b, n, 0, (struct sockaddr *)&a, sizeof a);
    }
    return r < 0 ? -errno : 0;
}

const uint8_t *qmi_tlv(const qmi_reply_t *r, uint8_t type, size_t *len)
{
    size_t i = 7;
    while (i + 3 <= r->n) {
        size_t l = le16(r->buf + i + 1);
        if (i + 3 + l > r->n) break;
        if (r->buf[i] == type) { if (len) *len = l; return r->buf + i + 3; }
        i += 3 + l;
    }
    return NULL;
}

int qmi_request(qmi_t *q, uint16_t msg, const uint8_t *tlv, size_t n, qmi_reply_t *r, int ms)
{
    uint8_t h[7 + 2048];
    long until = now_ms() + ms;
    int e;

    r->n = 0;
    if (q->fd < 0) return QMI_E_NONE;
    if (n > sizeof h - 7) return -EMSGSIZE;
    if (!++q->txn) q->txn = 1;
    h[0] = 0;                                   /* request */
    put16(h + 1, q->txn);
    put16(h + 3, msg);
    put16(h + 5, (unsigned)n);
    if (n) memcpy(h + 7, tlv, n);
    if ((e = put(q, h, 7 + n))) return e;
    for (;;) {
        addr_t a;
        socklen_t al = sizeof a;
        const uint8_t *t;
        size_t tl;
        ssize_t got;
        if ((e = readable(q->fd, until))) return e;
        memset(&a, 0, sizeof a);
        got = recvfrom(q->fd, r->buf, sizeof r->buf, 0, q->peer[0] ? NULL : (struct sockaddr *)&a, q->peer[0] ? NULL : &al);
        if (got < 0) { if (errno == EINTR) continue; return -errno; }
        if (!q->peer[0] && (a.node != q->node || a.port != q->port)) {
            /* the name service says that the modem restarted */
            if (a.port == CTRL_PORT && got >= 4 && (le32(r->buf) == 5 || le32(r->buf) == 3)) return QMI_E_NONE;
            continue;
        }
        if (got < 7 || r->buf[0] != 2 || le16(r->buf + 1) != q->txn || le16(r->buf + 3) != msg) continue;   /* indications, late replies */
        r->n = 7 + (size_t)le16(r->buf + 5);
        if (r->n > (size_t)got) { r->n = 0; return QMI_E_BAD; }
        t = qmi_tlv(r, 2, &tl);
        if (!t || tl < 4) return QMI_E_BAD;
        return le16(t) ? (le16(t + 2) ? le16(t + 2) : 1) : 0;
    }
}

/* ---- SIM ---- */

static __thread qmi_reply_t R;

int uim_open_channel(qmi_t *q, int slot, const uint8_t *aid, size_t n)
{
    uint8_t t[64] = { 0x01, 1, 0, (uint8_t)slot, 0x10 };
    const uint8_t *v;
    size_t l;
    unsigned sw = 0x9000;
    int e, ch;

    if (n > 32) return -EINVAL;
    put16(t + 5, (unsigned)n + 1);
    t[7] = (uint8_t)n;
    memcpy(t + 8, aid, n);
    e = qmi_request(q, 0x0042, t, 8 + n, &R, 10000);
    if ((e >= 0) && (v = qmi_tlv(&R, 0x11, &l)) && l >= 2) sw = (unsigned)(v[0] << 8 | v[1]);
    if (e > 0) return sw == 0x6A82 || sw == 0x6A83 || sw == 0x6999 || (sw == 0x9000 && e == 80) ? UIM_NO_APP : -3000 - e;
    if (e < 0) return e;
    if (!(v = qmi_tlv(&R, 0x10, &l)) || l < 1) return QMI_E_BAD;
    ch = v[0];
    if (sw != 0x9000 && sw >> 8 != 0x61) { uim_close_channel(q, slot, ch); return UIM_NO_APP; }
    return ch;
}

int uim_close_channel(qmi_t *q, int slot, int channel)
{
    uint8_t t[] = { 0x01, 1, 0, (uint8_t)slot, 0x11, 1, 0, (uint8_t)channel };
    return qmi_request(q, 0x003F, t, sizeof t, &R, 10000);
}

int uim_apdu(qmi_t *q, int slot, int channel, int steps, const uint8_t *tx, size_t n, uint8_t **rx, uint32_t *rn)
{
    uint8_t t[600] = { 0x01, 1, 0, (uint8_t)slot, 0x02 };
    const uint8_t *v;
    size_t l, size;
    int e;

    if (n > 300) return -EINVAL;
    put16(t + 5, (unsigned)n + 2);
    put16(t + 7, (unsigned)n);
    memcpy(t + 9, tx, n);
    /* without a channel the command goes to the card as it is */
    size = 9 + n;
    if (channel > 0) { t[size] = 0x10; put16(t + size + 1, 1); t[size + 3] = (uint8_t)channel; size += 4; }
    if (steps >= 0) { t[size] = 0x11; put16(t + size + 1, 1); t[size + 3] = steps ? 0 : 1; size += 4; }
    if ((e = qmi_request(q, 0x003B, t, size, &R, 40000))) return e > 0 ? -3000 - e : e;
    v = qmi_tlv(&R, 0x10, &l);
    if (!v || l < 4 || (size_t)le16(v) + 2 > l || le16(v) < 2) return QMI_E_BAD;
    *rn = le16(v);
    if (!(*rx = malloc(*rn))) return -ENOMEM;
    memcpy(*rx, v + 2, *rn);
    return 0;
}

int uim_power(qmi_t *q, int slot, int on)
{
    uint8_t t[] = { 0x01, 1, 0, (uint8_t)slot };
    return qmi_request(q, on ? 0x0031 : 0x0030, t, sizeof t, &R, 10000);
}

int dms_mode(qmi_t *q)
{
    const uint8_t *v;
    size_t l;
    if (qmi_request(q, 0x002D, NULL, 0, &R, 5000)) return -1;
    v = qmi_tlv(&R, 1, &l);
    return v && l ? v[0] : -1;
}

int dms_set_mode(qmi_t *q, int mode)
{
    uint8_t t[] = { 0x01, 1, 0, (uint8_t)mode };
    return qmi_request(q, 0x002E, t, sizeof t, &R, 10000);
}

int nas_automatic(qmi_t *q)             /* "initiate network register", action 1 = automatic */
{
    static const uint8_t t[] = { 0x01, 1, 0, 1 };
    return qmi_request(q, 0x0022, t, sizeof t, &R, 30000);
}

static int s16(const uint8_t *p) { return (int16_t)le16(p); }
static int dbm_ok(int v) { return v < 0 && v > -150 ? v : 0; }          /* -32768 and the like: not measured */
static const short LTE_B[] = { 120, 1,  121, 2,  122, 3,  123, 4,  124, 5,  125, 6,  126, 7,  127, 8,  128, 9,  129, 10,  130, 11,  131, 12,  132, 13,  133, 14,  134, 17,  135, 33,  136, 34,  137, 35,  138, 36,  139, 37,  140, 38,  141, 39,  142, 40,  143, 18,  144, 19,  145, 20,  146, 21,  147, 24,  148, 25,  149, 41,  150, 42,  151, 43,  152, 23,  153, 26,  154, 32,  155, 125,  156, 126,  157, 127,  158, 28,  159, 29,  160, 30,  161, 66,  162, 250,  163, 46,  164, 27,  165, 31,  166, 47,  167, 48,  168, 71 };
int nas_signal(qmi_t *q, nas_sig_t *s)  /* "get signal info", then "get RF band information" */
{
    static const short NR[] = { 250, 1,  251, 2,  252, 3,  253, 5,  254, 7,  255, 8,  256, 20,  257, 28,  258, 38,  259, 41,  260, 50,  261, 51,  262, 66,  263, 70,  264, 71,  265, 74,  266, 75,  267, 76,  268, 77,  269, 78,  270, 79,  271, 80,  272, 81,  273, 82,  274, 83,  275, 84,  276, 85,  282, 12,  283, 25,  284, 34,  285, 39,  286, 40,  287, 65,  288, 86,  289, 48,  290, 14,  291, 13,  292, 18,  293, 26,  294, 30,  295, 29,  296, 53 };
    const uint8_t *v;
    size_t l;
    int e;
    memset(s, 0, sizeof *s);
    if ((e = qmi_request(q, 0x004F, NULL, 0, &R, 3000))) return e;
    if ((v = qmi_tlv(&R, 0x14, &l)) && l >= 6 && (s->lte = dbm_ok(s16(v + 2)))) { s->lte_rsrq = (int8_t)v[1]; s->lte_snr = s16(v + 4) / 10.0; }
    if ((v = qmi_tlv(&R, 0x17, &l)) && l >= 4 && (s->nr = dbm_ok(s16(v)))) s->nr_snr = s16(v + 2) / 10.0;
    if (s->nr && (v = qmi_tlv(&R, 0x18, &l)) && l >= 2 && s16(v) > -100 && s16(v) < 40) s->nr_rsrq = s16(v);
    if (qmi_request(q, 0x0031, NULL, 0, &R, 3000)) return 0;
    if ((v = qmi_tlv(&R, 0x11, &l)) && l) for (size_t i = 0; i < v[0] && 1 + (i + 1) * 7 <= l; i++) {
        const uint8_t *x = v + 1 + i * 7;       /* the radio (8 LTE, 12 5G), the band's number in the modem's own list, the channel */
        int c = (int)le16(x + 1);
        if (x[0] == 12 && !s->nr_band) for (size_t k = 0; k + 1 < sizeof NR / sizeof NR[0]; k += 2) if (NR[k] == c) s->nr_band = NR[k + 1];
        if (x[0] == 8 && !s->lte_band) for (size_t k = 0; k + 1 < sizeof LTE_B / sizeof LTE_B[0]; k += 2) if (LTE_B[k] == c) s->lte_band = LTE_B[k + 1];
    }
    return 0;
}
