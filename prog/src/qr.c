/*
 * qr.c - small QR Code encoder, see qr.h. Written from ISO/IEC 18004.
 *
 * Byte mode only. Versions 1-12 hold 287 bytes at level M and 367 at level L,
 * more than the longest Wi-Fi string (32-byte name and 63-byte key, escaped).
 *
 * SPDX-License-Identifier: MIT
 */
#include "qr.h"
#include <string.h>
#include <stdlib.h>

/* per version: total codewords, and for L / M: ecc per block, blocks in group 1,
 * data codewords per block in group 1, blocks in group 2 (one codeword longer) */
static const struct { short total; struct { unsigned char ecc, b1, d1, b2; } lv[2]; } V[QR_MAX_VERSION + 1] = {
    { 0, { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } } },
    { 26,  { { 7, 1, 19, 0 },   { 10, 1, 16, 0 } } },
    { 44,  { { 10, 1, 34, 0 },  { 16, 1, 28, 0 } } },
    { 70,  { { 15, 1, 55, 0 },  { 26, 1, 44, 0 } } },
    { 100, { { 20, 1, 80, 0 },  { 18, 2, 32, 0 } } },
    { 134, { { 26, 1, 108, 0 }, { 24, 2, 43, 0 } } },
    { 172, { { 18, 2, 68, 0 },  { 16, 4, 27, 0 } } },
    { 196, { { 20, 2, 78, 0 },  { 18, 4, 31, 0 } } },
    { 242, { { 24, 2, 97, 0 },  { 22, 2, 38, 2 } } },
    { 292, { { 30, 2, 116, 0 }, { 22, 3, 36, 2 } } },
    { 346, { { 18, 2, 68, 2 },  { 26, 4, 43, 1 } } },
    { 404, { { 20, 4, 81, 0 },  { 30, 1, 50, 4 } } },
    { 466, { { 24, 2, 92, 2 },  { 22, 6, 36, 2 } } },
};
static const unsigned char ALIGN[QR_MAX_VERSION + 1][3] = {
    { 0, 0, 0 }, { 0, 0, 0 }, { 6, 18, 0 }, { 6, 22, 0 }, { 6, 26, 0 }, { 6, 30, 0 }, { 6, 34, 0 },
    { 6, 22, 38 }, { 6, 24, 42 }, { 6, 26, 46 }, { 6, 28, 50 }, { 6, 30, 54 }, { 6, 32, 58 },
};

static unsigned char gf_mul(unsigned char a, unsigned char b)
{
    unsigned r = 0;
    for (int i = 7; i >= 0; i--) {
        r = (r << 1) ^ ((r >> 7) * 0x11Du);
        r ^= ((b >> i) & 1u) * a;
    }
    return (unsigned char)r;
}

static void rs_generator(unsigned char *g, int deg)
{
    unsigned char root = 1;
    memset(g, 0, (size_t)deg);
    g[deg - 1] = 1;
    for (int i = 0; i < deg; i++) {
        for (int j = 0; j < deg; j++) {
            g[j] = gf_mul(g[j], root);
            if (j + 1 < deg) g[j] ^= g[j + 1];
        }
        root = gf_mul(root, 2);
    }
}

static void rs_remainder(const unsigned char *data, int n, const unsigned char *g, int deg, unsigned char *out)
{
    memset(out, 0, (size_t)deg);
    for (int i = 0; i < n; i++) {
        unsigned char f = data[i] ^ out[0];
        memmove(out, out + 1, (size_t)deg - 1);
        out[deg - 1] = 0;
        for (int j = 0; j < deg; j++) out[j] ^= gf_mul(g[j], f);
    }
}

typedef struct { qr_code_t *q; unsigned char fn[QR_MAX_SIZE][QR_MAX_SIZE]; } grid_t;

static void put_fn(grid_t *g, int r, int c, int dark)
{
    if (r < 0 || c < 0 || r >= g->q->size || c >= g->q->size) return;
    g->q->m[r][c] = (unsigned char)!!dark;
    g->fn[r][c] = 1;
}

static void put_format(grid_t *g, int level_m, int mask)
{
    int n = g->q->size;
    unsigned data = (unsigned)((level_m ? 0 : 1) << 3 | mask), rem = data;
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
    unsigned bits = (data << 10 | rem) ^ 0x5412u;
#define BIT(i) (int)((bits >> (i)) & 1u)
    for (int i = 0; i <= 5; i++) put_fn(g, i, 8, BIT(i));
    put_fn(g, 7, 8, BIT(6));
    put_fn(g, 8, 8, BIT(7));
    put_fn(g, 8, 7, BIT(8));
    for (int i = 9; i < 15; i++) put_fn(g, 8, 14 - i, BIT(i));
    for (int i = 0; i < 8; i++) put_fn(g, 8, n - 1 - i, BIT(i));
    for (int i = 8; i < 15; i++) put_fn(g, n - 15 + i, 8, BIT(i));
    put_fn(g, n - 8, 8, 1);
#undef BIT
}

static void put_patterns(grid_t *g, int ver)
{
    int n = g->q->size;
    for (int i = 0; i < n; i++) { put_fn(g, 6, i, i % 2 == 0); put_fn(g, i, 6, i % 2 == 0); }
    const int fr[3] = { 3, 3, n - 4 }, fc[3] = { 3, n - 4, 3 };
    for (int k = 0; k < 3; k++)
        for (int dr = -4; dr <= 4; dr++)
            for (int dc = -4; dc <= 4; dc++) {
                int d = abs(dr) > abs(dc) ? abs(dr) : abs(dc);
                put_fn(g, fr[k] + dr, fc[k] + dc, d != 2 && d != 4);
            }
    int na = ver == 1 ? 0 : ALIGN[ver][2] ? 3 : 2;
    for (int i = 0; i < na; i++)
        for (int j = 0; j < na; j++) {
            if ((i == 0 && j == 0) || (i == 0 && j == na - 1) || (i == na - 1 && j == 0)) continue;
            for (int dr = -2; dr <= 2; dr++)
                for (int dc = -2; dc <= 2; dc++)
                    put_fn(g, ALIGN[ver][i] + dr, ALIGN[ver][j] + dc,
                           (abs(dr) > abs(dc) ? abs(dr) : abs(dc)) != 1);
        }
    if (ver >= 7) {
        unsigned rem = (unsigned)ver;
        for (int i = 0; i < 12; i++) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25u);
        unsigned bits = (unsigned)ver << 12 | rem;
        for (int i = 0; i < 18; i++) {
            int a = n - 11 + i % 3, b = i / 3, v = (int)((bits >> i) & 1u);
            put_fn(g, a, b, v);
            put_fn(g, b, a, v);
        }
    }
}

static int mask_hit(int mask, int r, int c)
{
    switch (mask) {
    case 0: return (r + c) % 2 == 0;
    case 1: return r % 2 == 0;
    case 2: return c % 3 == 0;
    case 3: return (r + c) % 3 == 0;
    case 4: return (r / 2 + c / 3) % 2 == 0;
    case 5: return r * c % 2 + r * c % 3 == 0;
    case 6: return (r * c % 2 + r * c % 3) % 2 == 0;
    default: return ((r + c) % 2 + r * c % 3) % 2 == 0;
    }
}

static void apply_mask(grid_t *g, int mask)
{
    for (int r = 0; r < g->q->size; r++)
        for (int c = 0; c < g->q->size; c++)
            if (!g->fn[r][c] && mask_hit(mask, r, c)) g->q->m[r][c] ^= 1;
}

static int penalty(const qr_code_t *q)
{
    static const unsigned char pa[11] = { 1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0 };
    int n = q->size, p = 0, dark = 0;
    for (int dir = 0; dir < 2; dir++)
        for (int a = 0; a < n; a++) {
            int run = 0, prev = -1;
            for (int b = 0; b < n; b++) {
                int v = dir ? q->m[b][a] : q->m[a][b];
                if (v == prev) { if (++run == 5) p += 3; else if (run > 5) p++; }
                else { run = 1; prev = v; }
                if (b + 11 <= n) {
                    int f = 1, k = 1;
                    for (int i = 0; i < 11 && (f || k); i++) {
                        int w = dir ? q->m[b + i][a] : q->m[a][b + i];
                        if (w != pa[i]) f = 0;
                        if (w != pa[10 - i]) k = 0;
                    }
                    p += 40 * (f + k);
                }
            }
        }
    for (int r = 0; r < n; r++)
        for (int c = 0; c < n; c++) {
            int v = q->m[r][c];
            dark += v;
            if (r + 1 < n && c + 1 < n && v == q->m[r][c + 1] && v == q->m[r + 1][c] && v == q->m[r + 1][c + 1]) p += 3;
        }
    return p + abs(dark * 20 - n * n * 10) / (n * n) * 10;
}

int qr_encode(qr_code_t *q, const char *text)
{
    static grid_t g;
    unsigned char data[480], all[480];
    int len = (int)strlen(text), ver = 0, lm = 0, cap = 0;

    memset(q, 0, sizeof *q);
    if (!len) return 0;
    for (int v = 1; v <= QR_MAX_VERSION && !ver; v++)
        for (int m = 1; m >= 0 && !ver; m--) {          /* the same version at level L only when M is full */
            int d = V[v].lv[m].b1 * V[v].lv[m].d1 + V[v].lv[m].b2 * (V[v].lv[m].d1 + 1);
            if (4 + (v < 10 ? 8 : 16) + len * 8 <= d * 8) { ver = v; lm = m; cap = d; }
        }
    if (!ver) return 0;

    /* header, bytes, terminator, padding */
    int bits = 0;
    memset(data, 0, sizeof data);
#define PUT(val, n) do { for (int i_ = (n) - 1; i_ >= 0; i_--, bits++) \
        data[bits >> 3] |= (unsigned char)((((unsigned)(val) >> i_) & 1u) << (7 - (bits & 7))); } while (0)
    PUT(4, 4);
    PUT(len, ver < 10 ? 8 : 16);
    for (int i = 0; i < len; i++) PUT((unsigned char)text[i], 8);
    int term = cap * 8 - bits;
    bits += term < 4 ? term : 4;
    bits = (bits + 7) & ~7;
    for (int pad = 0xEC; bits < cap * 8; pad ^= 0xEC ^ 0x11) PUT(pad, 8);
#undef PUT

    /* split into blocks, add ECC, interleave */
    int ecc = V[ver].lv[lm].ecc, b1 = V[ver].lv[lm].b1, d1 = V[ver].lv[lm].d1, nb = b1 + V[ver].lv[lm].b2;
    unsigned char gen[32], rem[16][32];
    const unsigned char *blk[16];
    int blen[16], o = 0, k = 0;
    rs_generator(gen, ecc);
    for (int b = 0; b < nb; b++) {
        blk[b] = data + o;
        blen[b] = d1 + (b >= b1);
        rs_remainder(blk[b], blen[b], gen, ecc, rem[b]);
        o += blen[b];
    }
    for (int i = 0; i <= d1; i++)
        for (int b = 0; b < nb; b++) if (i < blen[b]) all[k++] = blk[b][i];
    for (int i = 0; i < ecc; i++)
        for (int b = 0; b < nb; b++) all[k++] = rem[b][i];
    if (k != V[ver].total) return 0;

    q->size = 17 + 4 * ver;
    memset(&g, 0, sizeof g);
    g.q = q;
    put_patterns(&g, ver);
    put_format(&g, lm, 0);
    int n = q->size, bit = 0;
    for (int right = n - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int v = 0; v < n; v++)
            for (int j = 0; j < 2; j++) {
                int c = right - j, up = ((right + 1) & 2) == 0, r = up ? n - 1 - v : v;
                if (g.fn[r][c]) continue;
                if (bit < k * 8) q->m[r][c] = (all[bit >> 3] >> (7 - (bit & 7))) & 1;
                bit++;
            }
    }
    int best = 0, bp = 1 << 30;
    for (int m = 0; m < 8; m++) {
        apply_mask(&g, m);
        put_format(&g, lm, m);
        int p = penalty(q);
        if (p < bp) { bp = p; best = m; }
        apply_mask(&g, m);
    }
    apply_mask(&g, best);
    put_format(&g, lm, best);
    return 1;
}
