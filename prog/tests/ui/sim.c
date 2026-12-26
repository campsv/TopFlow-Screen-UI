/*
 * sim.c - the whole DevUI main loop on a Linux host: fake panel, backlight and
 * power key, the real touch code fed through a socket, commands on stdin.
 *
 *   tap X Y | hold X Y MS | swipe X0 Y0 X1 Y1 MS | key short|long
 *   rect SELECTOR | shot FILE.ppm | state | quit
 *
 * SPDX-License-Identifier: MIT
 */
#define main devui_main
#include "../../src/htmlmain.c"
#undef main
#include <fcntl.h>
#include <linux/input.h>
#include <sys/socket.h>
#include <sys/resource.h>

static uint16_t s_fb[320 * 480];
static int s_touch[2] = { -1, -1 }, s_on = 1, s_level = 200;

int drm_disp_init(drm_disp_t *d)
{
    memset(d, 0, sizeof *d);
    d->fd = -1; d->fb = s_fb; d->width = 320; d->height = 480; d->pitch = 640; d->pitch_px = 320;
    return 0;
}
void drm_disp_dirty(drm_disp_t *d, int a, int b, int c, int e) { (void)d; (void)a; (void)b; (void)c; (void)e; }
void drm_disp_present(drm_disp_t *d, int a, int b) { (void)d; (void)a; (void)b; }
void drm_disp_close(drm_disp_t *d) { (void)d; }
void backlight_init(void) {}
void backlight_on(void) { s_on = 1; }
void backlight_off(void) { s_on = 0; }
void backlight_toggle(void) { s_on = !s_on; }
int  backlight_is_on(void) { return s_on; }
void backlight_fade_off(void) { s_on = 0; }
void backlight_fade_on(void) { s_on = 1; }
void backlight_predim(void) {}
void backlight_set(int l) { s_level = l; s_on = l > 0; }
int  backlight_get(void) { return s_level; }
int  backlight_max(void) { return 255; }
int  key_input_init(key_input_t *k) { memset(k, 0, sizeof *k); return 0; }
void key_input_close(key_input_t *k) { (void)k; }

int touch_input_init(touch_input_t *t, int w, int h)
{
    memset(t, 0, sizeof *t);
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, s_touch)) return -1;
    t->fd = s_touch[0];
    t->screen_w = w; t->screen_h = h;
    t->raw_max_x = w - 1; t->raw_max_y = h - 1;
    t->use_mt = 1;
    fcntl(0, F_SETFL, O_NONBLOCK);
    return 0;
}

static void ev(int type, int code, int value)
{
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = (unsigned short)type; e.code = (unsigned short)code; e.value = value;
    (void)!write(s_touch[1], &e, sizeof e);
}

static void finger(int x, int y, int down, int edge)
{
    if (edge && down) ev(EV_ABS, ABS_MT_TRACKING_ID, 1);
    if (down) { ev(EV_ABS, ABS_MT_POSITION_X, x); ev(EV_ABS, ABS_MT_POSITION_Y, y); }
    if (edge && !down) ev(EV_ABS, ABS_MT_TRACKING_ID, -1);
    if (edge) ev(EV_KEY, BTN_TOUCH, down);
    ev(EV_SYN, SYN_REPORT, 0);
}

static void save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n320 480\n255\n");
    for (int i = 0; i < 320 * 480; i++) {
        uint16_t p = s_fb[i];
        unsigned char c[3] = { (unsigned char)((p >> 11 & 31) * 255 / 31), (unsigned char)((p >> 5 & 63) * 255 / 63), (unsigned char)((p & 31) * 255 / 31) };
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

/* called once per main-loop pass, on the UI thread */
int key_input_poll(key_input_t *k, uint32_t now)
{
    static char buf[4096];
    static size_t n;
    static struct { int on, x0, y0, x1, y1; uint32_t t0, ms; } g;
    char *nl, a[300];
    int x, y, w, h, x1, y1, ms, h1;

    (void)k;
    if (g.on) {
        uint32_t dt = now - g.t0;
        if (dt >= g.ms) { finger(g.x1, g.y1, 1, 0); finger(g.x1, g.y1, 0, 1); g.on = 0; printf("ok\n"); fflush(stdout); }
        else finger(g.x0 + (g.x1 - g.x0) * (int)dt / (int)g.ms, g.y0 + (g.y1 - g.y0) * (int)dt / (int)g.ms, 1, 0);
        return KEY_EV_NONE;
    }
    ssize_t r = read(0, buf + n, sizeof buf - 1 - n);
    if (r == 0 && !n) { g_run = 0; return KEY_EV_NONE; }
    if (r > 0) n += (size_t)r;
    buf[n] = 0;
    nl = strchr(buf, '\n');
    if (!nl) return KEY_EV_NONE;
    *nl = 0;
    char line[512];
    snprintf(line, sizeof line, "%s", buf);
    n -= (size_t)(nl + 1 - buf);
    memmove(buf, nl + 1, n + 1);

    if (sscanf(line, "tap %d %d", &x, &y) == 2) { finger(x, y, 1, 1); finger(x, y, 0, 1); printf("ok\n"); }
    else if (sscanf(line, "hold %d %d %d", &x, &y, &ms) == 3) { finger(x, y, 1, 1); g.on = 1; g.x0 = g.x1 = x; g.y0 = g.y1 = y; g.t0 = now; g.ms = (uint32_t)ms; return KEY_EV_NONE; }
    else if (sscanf(line, "swipe %d %d %d %d %d", &x, &y, &x1, &y1, &ms) == 5) { finger(x, y, 1, 1); g.on = 1; g.x0 = x; g.y0 = y; g.x1 = x1; g.y1 = y1; g.t0 = now; g.ms = (uint32_t)ms; return KEY_EV_NONE; }
    else if (sscanf(line, "rect %299[^\n]", a) == 1) {
        if (html_view_rect(a, &x, &y, &w, &h)) printf("%d %d %d %d\n", x, y, w, h); else printf("none\n");
    } else if (sscanf(line, "shot %299[^\n]", a) == 1) { save_ppm(a); printf("ok\n"); }
    else if (sscanf(line, "charge %d %299[^\n]", &x, a) == 2) {   /* the switched-off charging screen */
        struct charge_boot_state st = { .pct = x, .charger = 1, .charging = x < 100, .full = x >= 100, .chg_uv = 9000000, .chg_ua = 1800000 };
        draw_charge_boot(&st, 0); save_ppm(a); printf("ok\n");
    }
    else if (sscanf(line, "html %299[^\n]", a) == 1) {          /* the page on screen as HTML, for tools */
        char mp[300];
        snprintf(mp, sizeof mp, "%s/%s", UI_DIR, g_lock_state >= 2 ? "lockscreen.html" : "menu.html");
        const char *ht = g_modal ? modal_html() : g_sms_open >= 0 ? sms_modal_html() : page_html(g_lock_state >= 2 || html_view_rect(".pwr", &x, &y, &w, &h1) ? mp : g_lock_state ? g_pages[0] : active_page_path());
        FILE *f = ht ? fopen(a, "w") : NULL;
        if (f) { fputs(ht, f); fclose(f); }
        printf("%s\n", f ? "ok" : "none");
    }
    else if (!strcmp(line, "state")) {
        struct rusage u;
        getrusage(RUSAGE_SELF, &u);
        printf("{\"page\":\"%s\",\"lock\":%d,\"toast\":\"%s\",\"on\":%d,\"scroll\":%d,\"h\":%d,\"sms\":%ld,\"rss_kb\":%ld,\"island\":\"%s\",\"live\":\"%s\"}\n",
               g_subpage, g_lock_state, g_toast, s_on, g_scroll, g_page_h, g_sms_open, u.ru_maxrss, island_text(), island_live_text());
    } else if (!strcmp(line, "key short")) { printf("ok\n"); fflush(stdout); return KEY_EV_SHORT; }
    else if (!strcmp(line, "key long")) { printf("ok\n"); fflush(stdout); return KEY_EV_LONG; }
    else if (!strcmp(line, "quit")) { g_run = 0; printf("ok\n"); }
    else printf("?\n");
    fflush(stdout);
    return KEY_EV_NONE;
}

int main(int argc, char **argv) { return devui_main(argc, argv); }
