/*
 * island.c - the black pill at the top of the screen (see island.h).
 *
 * SPDX-License-Identifier: MIT
 */
#include "island.h"
#include "oper.h"
#include "icons.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

extern int  html_view_text_width_bold_px(const char *text, int size);
extern int  html_view_text_width_px(const char *text, int size);
extern void html_view_text_bounds_px(const char *text, int size, int *x0, int *y0, int *x1, int *y1);
extern void html_view_draw_text_px(int x, int y, const char *text, int size, int bold, int r, int g, int b, int a);
extern void html_view_round_rect_aa(float x, float y, float w, float h, float rad, float th, int r, int g, int b, int a);
extern void html_view_arc(float cx, float cy, float rad, float th, float a0, float a1, int r, int g, int b, int a);
extern int  html_view_logo(const char *name, int x, int y, int w, int h, int a, int dark);

#define W 320
#define TOP 4                          /* where it hangs when open */
#define IN_MS 460
#define OUT_MS 300
#define STAY_MS 3600
#define LATE_MS 12000                  /* an event older than this is not news */
#define QN 5
#define COL(c) (int)((c) >> 16 & 255), (int)((c) >> 8 & 255), (int)((c) & 255)

static const unsigned TONE[4] = { 0x3b82f6, 0x30c56b, 0xff9f0a, 0xff453a };

enum { NONE, IN, OUT };
static struct {
    island_note_t n;
    int msg, phase, rest;              /* msg: a message, the caller times it. rest: the last frame of the motion is drawn */
    uint32_t t0, until;                /* t0 0: the motion starts with the next frame */
    float x, y, w, h;                  /* the box drawn last */
    float fx, fy, fw, fh;              /* and where the motion began */
} I;
static struct { island_note_t n; uint32_t at; } Q[QN];
static int g_qn;
static char g_say[96];
static struct { char label[32], go[40]; int pct, x, w; } L;    /* the small pill; w 0: not on the screen */

static void set(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s); }

/* s cut to max px, with an ellipsis when something had to go */
static void fit(char *o, size_t cap, const char *s, int size, int bold, int max)
{
#define WD(t) (bold ? html_view_text_width_bold_px(t, size) : html_view_text_width_px(t, size))
    set(o, cap, s);
    for (size_t n = strlen(o); n && WD(o) > max; ) {
        do n--; while (n && ((unsigned char)o[n] & 0xC0) == 0x80);
        if (n + 4 > cap) continue;
        memcpy(o + n, "…", 4);
    }
#undef WD
}

/* A message says by its words what it is: something to tap again, a failure, or done. */
static void of_message(island_note_t *n, const char *t)
{
    static const char *const ASK[] = { "再次轻点" }, *const BAD[] = { "失败", "无法连接", "失效", "错误", "中断" },
        *const WARN[] = { "未", "无法", "无效", "无法", "不可用", "不支持", "不足", "正忙", "冲突", "稍后", "重试", "请", "须", "过长", "过大", "过多", "缺少", "尚", "最多", "至少", "仅支持" };
    memset(n, 0, sizeof *n);
    set(n->text, sizeof n->text, t);
    n->tone = ISLE_GOOD;
    for (size_t i = 0; i < sizeof WARN / sizeof *WARN; i++) if (strstr(t, WARN[i])) n->tone = ISLE_WARN;
    for (size_t i = 0; i < sizeof ASK / sizeof *ASK; i++) if (strstr(t, ASK[i])) n->tone = ISLE_WARN;
    for (size_t i = 0; i < sizeof BAD / sizeof *BAD; i++) if (strstr(t, BAD[i])) n->tone = ISLE_BAD;
    if (!strncmp(t, "正在", strlen("正在")) || !strncmp(t, "未作更改", strlen("未作更改"))) n->tone = ISLE_INFO;
    set(n->icon, sizeof n->icon, n->tone == ISLE_GOOD ? IC_CHECK : n->tone == ISLE_INFO ? IC_INFO : IC_ALERT);
}

/* The box it comes from and goes back to: the small pill, else just off the top edge. */
static void home_box(float *x, float *y, float *w, float *h)
{
    if (L.w) { *x = (float)L.x; *y = 3.f; *w = (float)L.w; *h = 20.f; }
    else { *x = W / 2.f - 34.f; *y = -24.f; *w = 68.f; *h = 20.f; }
}

static void move(int phase)
{
    if (I.phase) { I.fx = I.x; I.fy = I.y; I.fw = I.w; I.fh = I.h; }
    else home_box(&I.fx, &I.fy, &I.fw, &I.fh);
    I.phase = phase;
    I.t0 = 0;
    I.rest = 0;
}

static void show(const island_note_t *n, int msg, uint32_t now)
{
    move(IN);
    I.n = *n;
    I.msg = msg;
    I.until = now + (uint32_t)(n->ms ? n->ms : STAY_MS);
}

void island_say(const char *text) { if (strcmp(g_say, text)) set(g_say, sizeof g_say, text); }

void island_push(const island_note_t *n, uint32_t now)
{
    if (g_qn == QN) { memmove(Q, Q + 1, (QN - 1) * sizeof Q[0]); g_qn--; }
    Q[g_qn].n = *n;
    Q[g_qn++].at = now;
}

void island_live(const char *label, int pct, const char *go)
{
    set(L.label, sizeof L.label, label);
    set(L.go, sizeof L.go, go);
    L.pct = pct;
    if (!label[0]) L.w = 0;
}

void island_tick(uint32_t now)
{
    if (g_say[0]) {                    /* a message is about what was just tapped: it comes first */
        if (I.phase != IN || !I.msg || strcmp(I.n.text, g_say)) {
            island_note_t n;
            if (I.phase == IN && !I.msg && (int32_t)(I.until - now) > 2200) island_push(&I.n, now);    /* the event was hardly seen */
            of_message(&n, g_say);
            show(&n, 1, now);
        }
        return;
    }
    if (I.phase == IN && (I.msg || (int32_t)(now - I.until) >= 0)) {
        if (g_qn && now - Q[0].at < LATE_MS) goto next;      /* the next one takes its place without closing */
        move(OUT);
    }
    if (I.phase == OUT && I.rest) I.phase = NONE;
    if (I.phase == NONE) {
        while (g_qn && now - Q[0].at >= LATE_MS) { memmove(Q, Q + 1, (size_t)--g_qn * sizeof Q[0]); }
        if (g_qn) goto next;
    }
    return;
next:
    show(&Q[0].n, 0, now);
    memmove(Q, Q + 1, (size_t)--g_qn * sizeof Q[0]);
}

int island_shown(void) { return I.phase != NONE; }
int island_moving(void) { return I.phase != NONE && !I.rest; }

void island_resume(uint32_t now)
{
    if (!I.phase) return;
    if (I.phase == OUT) { I.phase = NONE; return; }
    I.phase = NONE;
    move(IN);
    if ((int32_t)(I.until - now) < 1600) I.until = now + 1600;
}

void island_clear(void) { I.phase = NONE; g_qn = 0; g_say[0] = 0; }

/* a glyph with its ink centred on (cx, cy) */
static void glyph_mid(float cx, float cy, const char *t, int size, int r, int g, int b, int a)
{
    int x0, y0, x1, y1;
    html_view_text_bounds_px(t, size, &x0, &y0, &x1, &y1);
    html_view_draw_text_px((int)lroundf(cx - (float)(x0 + x1) / 2.f), (int)lroundf(cy - (float)(y0 + y1) / 2.f), t, size, 0, r, g, b, a);
}

/* text whose digits and capitals are centred on row cy */
static void text_mid(int x, float cy, const char *t, int size, int bold, unsigned c, int a)
{
    int x0, y0, x1, y1;
    html_view_text_bounds_px("0", size, &x0, &y0, &x1, &y1);
    html_view_draw_text_px(x, (int)lroundf(cy - (float)(y0 + y1) / 2.f), t, size, bold, COL(c), a);
}

void island_draw(uint32_t now)
{
    if (!I.phase) return;
    if (!I.t0) I.t0 = now ? now : 1;

    /* what it holds, and how big that makes it */
    char text[100], sub[100];
    int two = I.n.sub[0] != 0, ic = two ? 34 : 26, size = 15;
    int tail = I.n.tail[0] ? html_view_text_width_bold_px(I.n.tail, 15) + 14 : 0, iw = I.n.logo[0] ? ic * oper_logo_wide(I.n.logo) / 100 : ic, room = 304 - 9 - iw - 10 - 18 - tail;
    while (size > 12 && html_view_text_width_bold_px(I.n.text, size) > room) size--;
    fit(text, sizeof text, I.n.text, size, 1, room);
    fit(sub, sizeof sub, I.n.sub, 12, 0, room);
    int tw = html_view_text_width_bold_px(text, size), sw = two ? html_view_text_width_px(sub, 12) : 0;
    float w = (float)(9 + iw + 10 + (tw > sw ? tw : sw) + 18 + tail), h = two ? 54.f : 44.f;
    if (w < 148.f) w = 148.f;
    float x = (W - w) / 2.f, y = TOP;

    /* where it is on the way */
    float t = (float)(now - I.t0) / 1000.f, a;
    if (I.phase == IN) {
        float s = 1.f - expf(-12.6f * t) * (cosf(13.6f * t) + .926f * sinf(13.6f * t));      /* a spring that passes its end a little */
        if (t * 1000.f >= IN_MS) { s = 1.f; I.rest = 1; }
        a = (t - .13f) / .15f;
        x = I.fx + (x - I.fx) * s; y = I.fy + (y - I.fy) * s; w = I.fw + (w - I.fw) * s; h = I.fh + (h - I.fh) * s;
    } else {
        float hx, hy, hw, hh, s = (t * 1000.f - 50.f) / (OUT_MS - 50.f);
        s = s < 0.f ? 0.f : s > 1.f ? 1.f : s;
        s = s * s * (3.f - 2.f * s);
        if (t * 1000.f >= OUT_MS) I.rest = 1;
        a = 1.f - t / .09f;
        home_box(&hx, &hy, &hw, &hh);
        x = I.fx + (hx - I.fx) * s; y = I.fy + (hy - I.fy) * s; w = I.fw + (hw - I.fw) * s; h = I.fh + (hh - I.fh) * s;
    }
    I.x = x; I.y = y; I.w = w; I.h = h;
    if (I.phase == OUT && I.rest) return;                    /* gone: the small pill is part of the page */
    float rad = h / 2.f < 24.f ? h / 2.f : 24.f;
    html_view_round_rect_aa(x - 2.f, y - 1.f, w + 4.f, h + 4.f, rad + 2.f, 0.f, 0, 0, 0, 46);        /* a soft edge on any ground */
    html_view_round_rect_aa(x, y, w, h, rad, 0.f, 0, 0, 0, 255);
    html_view_round_rect_aa(x, y, w, h, rad, 1.f, 255, 255, 255, 30);
    int al = a <= 0.f ? 0 : a >= 1.f ? 255 : (int)(a * 255.f);
    if (!al) return;
    float cy = y + h / 2.f, ix = x + 9.f;
    unsigned col = TONE[I.n.tone & 3];
    if (!I.n.logo[0] || !html_view_logo(I.n.logo, (int)lroundf(ix), (int)lroundf(cy - (float)ic / 2.f), iw, ic, al, 1)) {
        html_view_round_rect_aa(ix, cy - (float)ic / 2.f, (float)ic, (float)ic, (float)ic / 2.f, 0.f, COL(col), al);
        glyph_mid(ix + (float)ic / 2.f, cy, I.n.icon, two ? 20 : 16, 255, 255, 255, al);
    }
    int tx = (int)lroundf(ix) + iw + 10;
    text_mid(tx, two ? cy - 9.f : cy, text, size, 1, 0xffffff, al);
    if (two) text_mid(tx, cy + 11.f, sub, 12, 0, 0xa8adb8, al);
    if (tail) text_mid((int)lroundf(x + w) - 18 - tail + 14, cy, I.n.tail, 15, 1, col, al);
}

int island_live_on(void) { return L.label[0] != 0; }

void island_draw_live(int x0, int x1)
{
    char val[12] = "";
    const char *lab = L.label;
    int vw = 0, lw;

    L.w = 0;
    if (!lab[0]) return;
    if (L.pct >= 0) { snprintf(val, sizeof val, "%d%%", L.pct > 100 ? 100 : L.pct); vw = html_view_text_width_bold_px(val, 11) + 5; }
    lw = html_view_text_width_bold_px(lab, 11);
    if (24 + lw + vw + 10 > x1 - x0) { if (vw) { lab = ""; lw = -5; } else return; }      /* no room for its name: the number says enough */
    int w = 24 + lw + vw + 10, x = x0 + (x1 - x0 - w) / 2;
    if (w > x1 - x0) return;
    if (x > (W - w) / 2 && (W - w) / 2 >= x0) x = (W - w) / 2;          /* the middle of the screen where that is free */
    if (x < (W - w) / 2 && (W + w) / 2 <= x1) x = (W - w) / 2;
    html_view_round_rect_aa((float)x, 3.f, (float)w, 20.f, 10.f, 0.f, 0, 0, 0, 255);
    html_view_round_rect_aa((float)x, 3.f, (float)w, 20.f, 10.f, 1.f, 255, 255, 255, 30);
    html_view_arc((float)x + 13.f, 13.f, 5.f, 2.2f, 0.f, 360.f, 255, 255, 255, 60);
    if (L.pct != 0) html_view_arc((float)x + 13.f, 13.f, 5.f, 2.2f, 0.f, L.pct < 0 ? 110.f : 3.6f * (float)(L.pct > 100 ? 100 : L.pct), COL(TONE[ISLE_GOOD]), 255);
    text_mid(x + 23, 13.f, lab, 11, 1, 0xffffff, 255);
    if (vw) text_mid(x + w - 10 - vw + 5, 13.f, val, 11, 1, TONE[ISLE_GOOD], 255);
    L.x = x;
    L.w = w;
}

int island_hit(int x, int y, char *go, size_t cap)
{
    go[0] = 0;
    if (I.phase == IN && !I.msg && I.n.go[0] && (float)x >= I.x && (float)x < I.x + I.w && (float)y < I.y + I.h) {
        set(go, cap, I.n.go);
        I.until = I.t0;                /* read: it closes */
        return 1;
    }
    if (!I.phase && L.w && L.go[0] && x >= L.x - 4 && x < L.x + L.w + 4 && y < 30) { set(go, cap, L.go); return 1; }
    return 0;
}

const char *island_text(void) { return I.phase == IN ? I.n.text : ""; }
const char *island_live_text(void) { return L.w ? L.label : ""; }
