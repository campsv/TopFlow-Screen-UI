/* topflow-linkd --probe: what the modem says about the card, for finding out why it can't be read.
 * Reads only; every channel it opens is closed again. Card numbers are cut short. SPDX-License-Identifier: MIT */
#include "probe.h"
#include "qmi.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>

static qmi_t q;
static qmi_reply_t r;

static const char *err(int e)
{
    static char s[40];
    static const struct { int c; const char *t; } N[] = { { 0, "成功" }, { 3, "内部错误" }, { 16, "没有配置" }, { 17, "缺少参数" }, { 26, "没有卡" }, { 37, "卡还没准备好" }, { 46, "一般错误" }, { 48, "参数不对" }, { 52, "没准备好" }, { 68, "通道用完" },
        { 70, "不能这样做" }, { 71, "不认识的命令" }, { 80, "找不到应用" }, { 82, "不允许" }, { 94, "不支持" } };
    for (size_t i = 0; i < sizeof N / sizeof N[0]; i++) if (N[i].c == e) { snprintf(s, sizeof s, "%d %s", e, N[i].t); return s; }
    snprintf(s, sizeof s, "%d", e);
    return s;
}

static void hex(const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) printf("%02X", b[i]); }

static void iccid(const uint8_t *b, size_t n)           /* country and operator only */
{
    for (size_t i = 0; i < n && i < 4; i++) printf("%X%X", b[i] & 15, b[i] >> 4);
    printf(n ? "…" : "无");
}

static int ask(int msg, const uint8_t *t, size_t n) { return qmi_request(&q, (uint16_t)msg, t, n, &r, 8000); }

static void slots(void)
{
    size_t l, i = 1;
    const uint8_t *v;
    int e = ask(0x0047, NULL, 0);
    printf("卡槽状态：%s\n", err(e));
    if (!e && (v = qmi_tlv(&r, 0x10, &l)) && l)
        for (int k = 1; k <= v[0] && i + 10 <= l; k++) {
            size_t n = v[i + 9];
            printf("  物理槽 %d：卡 %u  启用 %u  逻辑槽 %u  卡号 ", k, v[i], v[i + 4], v[i + 8]);
            if (i + 10 + n > l) break;
            iccid(v + i + 10, n);
            printf("\n");
            i += 10 + n;
        }
    if (!e && (v = qmi_tlv(&r, 0x11, &l)) && l) {
        i = 1;
        for (int k = 1; k <= v[0] && i + 6 <= l; k++) {     /* protocol(4) applications(1) atr_len(1) atr euicc(1) */
            size_t n = v[i + 5];
            if (i + 6 + n + 1 > l) break;
            printf("  物理槽 %d：应用 %u 个  eSIM 卡：%s  ATR ", k, v[i + 4], v[i + 6 + n] ? "是" : "否");
            hex(v + i + 6, n);
            printf("\n");
            i += 7 + n;
        }
    }
    if (!e && (v = qmi_tlv(&r, 0x12, &l))) { printf("  EID 长度表："); for (i = 0; i < l && i < 4; i++) printf("%u ", v[i]); printf("\n"); }
}

static void card(void)
{
    static const uint8_t slot[] = { 0x01, 1, 0, 1 };
    size_t l;
    const uint8_t *v;
    int e = ask(0x002F, NULL, 0);
    printf("应用状态：%s\n", err(e));
    if (!e && (v = qmi_tlv(&r, 0x10, &l)) && l > 9) {
        size_t i = 9;                                          /* four provisioning indexes, then the cards */
        for (int k = 1; k <= v[8] && i + 6 <= l; k++) {
            unsigned apps = v[i + 5];
            printf("  卡 %d：状态 %u  错误 %u  应用 %u 个\n", k, v[i], v[i + 4], apps);
            i += 6;
            for (unsigned a = 0; a < apps && i + 7 < l; a++) {
                size_t n = v[i + 6];
                if (i + 7 + n + 7 > l) return;
                printf("    类型 %u  状态 %u  ", v[i], v[i + 1]);
                hex(v + i + 7, n);
                printf("\n");
                i += 7 + n + 7;
            }
        }
    }
    e = ask(0x0041, slot, sizeof slot);
    printf("ATR：%s ", err(e));
    if (!e && (v = qmi_tlv(&r, 0x10, &l)) && l) hex(v + 1, v[0] < l ? v[0] : l - 1);
    printf("\n");
}

static int open_plain(const char *when)
{
    static const uint8_t slot[] = { 0x01, 1, 0, 1 };
    size_t l;
    const uint8_t *v;
    int e = ask(0x0042, slot, sizeof slot), ch = 0;
    if (!e && (v = qmi_tlv(&r, 0x10, &l)) && l) ch = v[0];
    printf("开空通道（%s）：%s  通道 %d\n", when, err(e), ch);
    return ch;
}

static void open_aid(const char *name, const uint8_t *aid, size_t n)
{
    uint8_t t[40] = { 0x01, 1, 0, 1, 0x10, (uint8_t)(n + 1), 0, (uint8_t)n };
    size_t l;
    const uint8_t *v;
    int e, ch = 0;
    memcpy(t + 8, aid, n);
    e = ask(0x0042, t, 8 + n);
    if ((v = qmi_tlv(&r, 0x10, &l)) && l) ch = v[0];
    printf("选 %s：%s  通道 %d", name, err(e), ch);
    if ((v = qmi_tlv(&r, 0x11, &l)) && l >= 2) printf("  卡回答 %02X%02X", v[0], v[1]);
    printf("\n");
    if (ch) uim_close_channel(&q, 1, ch);
}

static void manage(void)        /* asks the card itself for one more channel, and gives it back */
{
    static const uint8_t more[] = { 0x00, 0x70, 0x00, 0x00, 0x01 };
    uint8_t *x = NULL, back[] = { 0x00, 0x70, 0x80, 0, 0x00 };
    uint32_t n = 0;
    int e = uim_apdu(&q, 1, 0, -1, more, sizeof more, &x, &n);
    printf("直接向卡要通道：%s  ", e <= -3000 ? err(-3000 - e) : e ? "没有回应" : "有回应");
    if (!e) hex(x, n);
    printf("\n");
    if (!e && n == 3 && x[1] == 0x90 && x[0] > 0 && x[0] < 4) {
        uint8_t *y = NULL;
        back[3] = x[0];
        e = uim_apdu(&q, 1, 0, -1, back, sizeof back, &y, &n);
        printf("  还回去：%s\n", e ? "没有回应" : "好了");
        free(y);
    }
    free(x);
}

/* ---- second check: the channels are all taken. Three ways around that, the gentle ones first ---- */

static const struct { const char *n; uint8_t l, a[16]; } ENTRY[] = {
    { "标准", 16, { 0xA0,0x00,0x00,0x05,0x59,0x10,0x10,0xFF,0xFF,0xFF,0xFF,0x89,0x00,0x00,0x01,0x00 } },
    { "eSTK 芯片 0", 16, { 0xA0,0x65,0x73,0x74,0x6B,0x6D,0x65,0xFF,0xFF,0x49,0x53,0x44,0x2D,0x52,0x20,0x30 } },
    { "eSTK 芯片 1", 16, { 0xA0,0x65,0x73,0x74,0x6B,0x6D,0x65,0xFF,0xFF,0x49,0x53,0x44,0x2D,0x52,0x20,0x31 } },
    { "eSTK 旧", 16, { 0xA0,0x65,0x73,0x74,0x6B,0x6D,0x65,0xFF,0xFF,0xFF,0xFF,0x49,0x53,0x44,0x2D,0x52 } },
};
static int g_ch = -1;           /* the channel that the modem knows about, -1: raw, the number goes into the class byte */

static int cla(int base, int ch) { return ch < 4 ? base | ch : base | 0x40 | (ch - 4); }

/* one command on card channel ch, long answers collected. Returns the status word, or -1 and prints why */
static int apdu(int ch, uint8_t *c, size_t n, uint8_t *out, size_t cap, size_t *got)
{
    uint8_t *x = NULL;
    uint32_t m = 0;
    int e, sw;
    *got = 0;
    for (;;) {
        e = uim_apdu(&q, 1, g_ch, -1, c, n, &x, &m);
        if (e) { printf("基带 %s ", e <= -3000 ? err(-3000 - e) : "没有回应"); return -1; }
        if (m < 2) { free(x); return -1; }
        sw = x[m - 2] << 8 | x[m - 1];
        for (size_t i = 0; i + 2 < m && *got < cap; i++) out[(*got)++] = x[i];
        free(x);
        x = NULL;
        if (sw >> 8 != 0x61) return sw;
        { static uint8_t more[5]; more[0] = (uint8_t)cla(0, ch); more[1] = 0xC0; more[2] = more[3] = 0; more[4] = (uint8_t)sw; c = more; n = 5; }
    }
}

/* tries every entry on an open channel; 1 when one answered with its EID */
static int talk(int ch)
{
    uint8_t out[300];
    size_t got;
    int hit = 0;
    for (size_t i = 0; i < sizeof ENTRY / sizeof ENTRY[0]; i++) {
        uint8_t s[24] = { (uint8_t)cla(0, ch), 0xA4, 0x04, 0x00, 16 }, e[] = { (uint8_t)cla(0x80, ch), 0xE2, 0x91, 0x00, 6, 0xBF, 0x3E, 0x03, 0x5C, 0x01, 0x5A };
        int sw;
        memcpy(s + 5, ENTRY[i].a, 16);
        printf("    入口 %s：", ENTRY[i].n);
        sw = apdu(ch, s, 21, out, sizeof out, &got);
        if (sw < 0) { printf("\n"); continue; }
        printf("%04X", sw);
        if (sw == 0x9000) {
            sw = apdu(ch, e, sizeof e, out, sizeof out, &got);
            printf("  读 EID：%04X  ", sw);
            if (got > 9) { hex(out, 9); printf("…"); hit = 1; }
        }
        printf("\n");
    }
    return hit;
}

static int raw_way(void)
{
    uint8_t more[] = { 0x00, 0x70, 0x00, 0x00, 0x01 }, out[300];
    size_t got;
    int sw, ch, hit;
    printf("[办法 1] 绕过基带，直接向卡要通道：");
    g_ch = -1;
    sw = apdu(0, more, sizeof more, out, sizeof out, &got);
    if (sw < 0) { printf("\n"); return 0; }
    printf("%04X", sw);
    if (sw != 0x9000 || got < 1) { printf("\n"); return 0; }
    ch = out[0];
    printf("  得到通道 %d\n", ch);
    hit = talk(ch);
    { uint8_t back[] = { 0x00, 0x70, 0x80, (uint8_t)ch }; sw = apdu(0, back, sizeof back, out, sizeof out, &got); printf("    还回去：%04X\n", sw); }
    return hit;
}

static int plain_way(void)
{
    static const uint8_t slot[] = { 0x01, 1, 0, 1 };
    size_t l;
    const uint8_t *v;
    int e = ask(0x0042, slot, sizeof slot), hit;
    if (e || !(v = qmi_tlv(&r, 0x10, &l)) || !l) return -1;
    g_ch = v[0];
    printf("  开到通道 %d\n", g_ch);
    hit = talk(g_ch);
    uim_close_channel(&q, 1, g_ch);
    g_ch = -1;
    return hit;
}

static int close_way(void)
{
    int any = 0, h;
    printf("[办法 2] 把占着的通道关掉：");
    for (int c = 1; c <= 8; c++) { int e = uim_close_channel(&q, 1, c); printf("%d→%d ", c, e); any |= !e; }
    printf("\n");
    h = plain_way();
    if (h < 0) printf("  还是开不了%s\n", any ? "" : "，一个也关不掉");
    return h > 0;
}

static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }

static int power_way(void)
{
    static const uint8_t slot[] = { 0x01, 1, 0, 1 };
    qmi_t d;
    long t0;
    int last = -1, hit = 0, seen = 0, e;
    printf("[办法 3] 给卡重新上电，5G 会断半分钟左右\n");
    if (qmi_open(&d, QMI_DMS)) d.fd = -1;
    if (d.fd >= 0) { printf("  射频关：%d\n", dms_set_mode(&d, 1)); sleep(2); }
    printf("  断电：%d\n", uim_power(&q, 1, 0));
    sleep(2);
    for (int i = 0; i < 4 && (e = uim_power(&q, 1, 1)); i++) sleep(1);
    printf("  上电：%d\n", e);
    t0 = ms();
    while (ms() - t0 < 25000) {                     /* who is first? */
        size_t l;
        const uint8_t *v;
        e = ask(0x0042, slot, sizeof slot);
        if (e != last) { printf("  %ld 毫秒：%s\n", ms() - t0, err(e)); last = e; }
        if (!e && (v = qmi_tlv(&r, 0x10, &l)) && l) {
            g_ch = v[0];
            printf("  开到通道 %d\n", g_ch);
            hit = talk(g_ch);
            uim_close_channel(&q, 1, g_ch);
            g_ch = -1;
            if (hit || ++seen >= 6) break;
            sleep(1);
            last = -1;
        }
        usleep(150000);
    }
    if (d.fd >= 0) {
        for (int i = 0; i < 5; i++) { dms_set_mode(&d, 0); sleep(1); if (dms_mode(&d) == 0) break; }
        printf("  射频恢复：%d\n", dms_mode(&d));
        qmi_close(&d);
    }
    t0 = ms();
    last = -1;
    while (ms() - t0 < 20000) {                     /* and does it stay that way once the radio is back? */
        size_t l;
        const uint8_t *v;
        e = ask(0x0042, slot, sizeof slot);
        if (e != last) { printf("  恢复后 %ld 毫秒：%s\n", ms() - t0, err(e)); last = e; }
        if (!e && (v = qmi_tlv(&r, 0x10, &l)) && l) uim_close_channel(&q, 1, v[0]);
        sleep(1);
    }
    return hit;
}

static void programs(void)
{
    DIR *d = opendir("/proc");
    struct dirent *i;
    printf("可能在用卡的程序：");
    while (d && (i = readdir(d))) {
        char p[280], c[200] = "";
        FILE *f;
        size_t n;
        if (i->d_name[0] < '0' || i->d_name[0] > '9') continue;
        snprintf(p, sizeof p, "/proc/%s/cmdline", i->d_name);
        if (!(f = fopen(p, "r"))) continue;
        n = fread(c, 1, sizeof c - 1, f);
        fclose(f);
        c[n] = 0;
        if (strstr(c, "sim") || strstr(c, "SIM") || strstr(c, "lpa") || strstr(c, "euicc") || strstr(c, "uim") || strstr(c, "qmi") || strstr(c, "ril") || strstr(c, "mdm") || strstr(c, "stk") || strstr(c, "mcm") || strstr(c, "modem"))
            printf("%s  ", strrchr(c, '/') ? strrchr(c, '/') + 1 : c);
    }
    printf("\n");
    if (d) closedir(d);
}

int probe2(void)
{
    int e;
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("==== TopFlow eSIM 检查 2 ====\n");
    if ((e = qmi_open(&q, QMI_UIM))) { printf("连不上基带的 SIM 卡服务（%d）\n", e); return 1; }
    programs();
    e = raw_way();
    e = close_way() || e;
    if (!e) e = power_way();
    qmi_close(&q);
    printf(e ? "结果：能读到 eSIM 了\n" : "结果：还是读不到\n");
    printf("==== 完 ====\n");
    return 0;
}

int probe(void)
{
    static const uint8_t isdr[] = { 0xA0,0x00,0x00,0x05,0x59,0x10,0x10,0xFF,0xFF,0xFF,0xFF,0x89,0x00,0x00,0x01,0x00 },
        estk[] = { 0xA0,0x65,0x73,0x74,0x6B,0x6D,0x65,0xFF,0xFF,0xFF,0xFF,0x49,0x53,0x44,0x2D,0x52 },
        ber5[] = { 0xA0,0x00,0x00,0x05,0x59,0x10,0x10,0xFF,0xFF,0xFF,0xFF,0x89,0x00,0x05,0x05,0x00 };
    int e, held[24], n = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("==== TopFlow eSIM 检查 ====\n");
    if ((e = qmi_open(&q, QMI_UIM))) { printf("连不上基带的 SIM 卡服务（%d）\n", e); return 1; }
    printf("基带节点 %u\n", q.node);
    slots();
    card();
    /* how many are free: take them all, then give all back */
    while (n < 4 && (held[n] = open_plain(n ? "再来一个" : "第一次"))) n++;
    printf("能同时开 %d 个%s\n", n, n == 4 ? "以上" : "");
    while (n) uim_close_channel(&q, 1, held[--n]);
    open_aid("eSIM 标准入口", isdr, sizeof isdr);
    open_aid("eSTK 入口", estk, sizeof estk);
    open_aid("5ber 入口", ber5, sizeof ber5);
    if ((n = open_plain("试过以后"))) uim_close_channel(&q, 1, n);
    manage();
    qmi_close(&q);
    if (!qmi_open(&q, QMI_DMS)) { printf("射频模式 %d\n", dms_mode(&q)); qmi_close(&q); }
    printf("==== 完 ====\n");
    return 0;
}
