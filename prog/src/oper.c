/*
 * oper.c - which carrier mark stands for a network.
 *
 * ui/logos/codes.txt has a line per network, "MCC MNC name", sorted. It is
 * read once, the first time somebody asks. names.txt has the names of the networks
 * without a mark, in the same way.
 *
 * SPDX-License-Identifier: MIT
 */
#include "oper.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CODES_MAX 2000
typedef struct { short mcc, mnc; char name[20]; } code_t;
static code_t *g_code;
#define NAMES_MAX 2500
typedef struct { short mcc, mnc; char name[28]; } name_t;
static name_t *g_name;
static int g_nn;
static int g_n = -1;                   /* -1: not read yet */
static char g_dir[200];

void oper_dir(const char *ui_dir)
{
    snprintf(g_dir, sizeof g_dir, "%s", ui_dir);
    free(g_code);
    g_code = NULL;
    free(g_name);
    g_name = NULL;
    g_n = -1;
}

static int by_code(const void *a, const void *b)       /* code_t or name_t: both begin with the code */
{
    const short *p = a, *q = b;
    const struct { short mcc, mnc; } x_ = { p[0], p[1] }, y_ = { q[0], q[1] }, *x = &x_, *y = &y_;
    return x->mcc != y->mcc ? x->mcc - y->mcc : x->mnc - y->mnc;
}

static void load(void)
{
    char path[240], line[80];
    FILE *f;

    g_n = g_nn = 0;
    snprintf(path, sizeof path, "%s/logos/codes.txt", g_dir);
    if (!(f = fopen(path, "r"))) return;
    g_code = malloc(CODES_MAX * sizeof *g_code);
    while (g_code && g_n < CODES_MAX && fgets(line, sizeof line, f)) {
        int a, b;
        code_t *c = &g_code[g_n];
        if (sscanf(line, "%d %d %19s", &a, &b, c->name) != 3) continue;
        c->mcc = (short)a;
        c->mnc = (short)b;
        g_n++;
    }
    fclose(f);
    if (g_n) qsort(g_code, (size_t)g_n, sizeof *g_code, by_code);
    snprintf(path, sizeof path, "%s/logos/names.txt", g_dir);
    if (!(f = fopen(path, "r"))) return;
    g_name = malloc(NAMES_MAX * sizeof *g_name);
    while (g_name && g_nn < NAMES_MAX && fgets(line, sizeof line, f)) {
        int a, b;
        name_t *c = &g_name[g_nn];
        if (sscanf(line, "%d %d %27[^\n]", &a, &b, c->name) != 3) continue;
        c->mcc = (short)a;
        c->mnc = (short)b;
        g_nn++;
    }
    fclose(f);
    if (g_nn) qsort(g_name, (size_t)g_nn, sizeof *g_name, by_code);
}

/* By name, for a list or an eSIM that has no codes: the mainland, Hong Kong and Macau
 * carriers in the spellings modems use ("China Mobile Com", "CHN-UNICOM"). */
static const char *by_name(const char *name)
{
    static const struct { const char *part, *logo; } NAME[] = {
        { "中国移动", "china-mobile" }, { "chinamobile", "china-mobile" }, { "cmcc", "china-mobile" }, { "cmhk", "china-mobile" }, { "chnmobile", "china-mobile" },
        { "中国联通", "china-unicom" }, { "chinaunicom", "china-unicom" }, { "cucc", "china-unicom" }, { "chnunicom", "china-unicom" }, { "chncu", "china-unicom" },
        { "中国电信", "china-telecom" }, { "chinatelecom", "china-telecom" }, { "ctcc", "china-telecom" }, { "chntelecom", "china-telecom" }, { "chnct", "china-telecom" },
        { "中国广电", "china-broadnet" }, { "chinabroadnet", "china-broadnet" }, { "chinabroadcasting", "china-broadnet" }, { "chnbn", "china-broadnet" }, { "chncbn", "china-broadnet" },
        { "smartone", "smartone" }, { "csl", "csl" }, { "3hk", "three" }, { "ctm", "ctm" } };
    char t[64];
    size_t n = 0;

    for (; name && *name && n + 1 < sizeof t; name++)
        if ((unsigned char)*name >= 0x80 || (*name >= '0' && *name <= '9') || (*name >= 'a' && *name <= 'z')) t[n++] = *name;
        else if (*name >= 'A' && *name <= 'Z') t[n++] = (char)(*name + 32);
    t[n] = 0;
    for (size_t i = 0; i < sizeof NAME / sizeof NAME[0]; i++)
        if (strstr(t, NAME[i].part)) return NAME[i].logo;
    for (int i = 0; i < g_n; i++) {                  /* the very name of a mark: "Rogers", "T-Mobile" */
        const char *a = g_code[i].name, *b = t;
        for (; *a && *b; a++) { if (*a == '-') continue; if (*a != *b) break; b++; }
        if (n && !*a && !*b) return g_code[i].name;
    }
    return NULL;
}

const char *oper_logo(int mcc, int mnc, const char *name)
{
    if (g_n < 0) load();
    if (!g_n) return NULL;
    if (mcc > 0) {
        code_t k = { (short)mcc, (short)mnc, "" }, *c = bsearch(&k, g_code, (size_t)g_n, sizeof *g_code, by_code);
        return c ? c->name : NULL;
    }
    return by_name(name);
}

const char *oper_logo_plmn(const char *plmn, const char *name)
{
    int v = 0, n = 0;

    for (; plmn && *plmn; plmn++)
        if (*plmn >= '0' && *plmn <= '9' && n < 6) { v = v * 10 + (*plmn - '0'); n++; }
    return n == 5 ? oper_logo(v / 100, v % 100, name) : n == 6 ? oper_logo(v / 1000, v % 1000, name) : oper_logo(0, 0, name);
}

/* Countries whose network codes have three digits, some or all of them. */
static int three_digits(int mcc)
{
    static const short M[] = { 302, 310, 311, 312, 313, 314, 315, 316, 330, 334, 338, 342, 344, 346, 348, 350, 352, 354, 356, 358, 360,
                               365, 366, 374, 376, 405, 441, 502, 708, 710, 714, 722, 732, 738, 750 };
    for (size_t i = 0; i < sizeof M / sizeof M[0]; i++) if (M[i] == mcc) return 1;
    return 0;
}

int oper_home(const char *imsi, const char **logo, const char **name)
{
    int v = 0, n = 0;

    *logo = *name = NULL;
    for (; n < 6 && imsi[n] >= '0' && imsi[n] <= '9'; n++) v = v * 10 + (imsi[n] - '0');
    if (n < 6) return 0;
    if (g_n < 0) load();
    for (int len = three_digits(v / 1000) ? 3 : 2; len >= 2; len--) {
        name_t k = { (short)(v / 1000), (short)(len == 3 ? v % 1000 : v % 1000 / 10), "" }, *w;
        if ((*logo = oper_logo(k.mcc, k.mnc, NULL))) return 1;
        w = g_nn ? bsearch(&k, g_name, (size_t)g_nn, sizeof *g_name, by_code) : NULL;
        if (w) { *name = w->name; return 1; }
    }
    return 0;
}

int oper_logo_wide(const char *logo)
{
    static struct { char name[20]; int w; } last[8];
    static int at;
    unsigned char h[24] = { 0 };
    char path[260];
    int w = 100;
    FILE *f;

    for (int i = 0; i < 8; i++) if (last[i].w && !strcmp(last[i].name, logo)) return last[i].w;
    snprintf(path, sizeof path, "%s/logos/%s.png", g_dir, logo);
    if ((f = fopen(path, "rb"))) {                     /* a PNG starts with its size */
        if (fread(h, 1, sizeof h, f) == sizeof h && !memcmp(h + 1, "PNG", 3)) {
            int pw = h[18] << 8 | h[19], ph = h[22] << 8 | h[23];
            if (pw > 0 && ph > 0 && pw < 4 * ph) w = 100 * pw / ph;
        }
        fclose(f);
    }
    snprintf(last[at].name, sizeof last[at].name, "%s", logo);
    last[at].w = w;
    at = (at + 1) % 8;
    return w;
}

const char *oper_logo_html(char *o, size_t cap, const char *logo, int max)
{
    char lim[32] = "";
    int w = oper_logo_wide(logo);

    if (max > 0) snprintf(lim, sizeof lim, "max-width:%dpx;", max);
    snprintf(o, cap, "<span class='opl' style='width:%d.%02dem;%sbackground-image:url(op-%s)'></span>", w / 100, w % 100, lim, logo);
    return o;
}
