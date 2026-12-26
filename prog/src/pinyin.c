/*
 * pinyin.c - see pinyin.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "pinyin.h"
#include "pinyin_data.h"
#include <string.h>

/* Match syllables s[0..n) against in; returns letters used (0: no match) and
 * adds to *cost for every shortened syllable. */
static int match(const char *in, const unsigned short *s, int n, int *cost)
{
    const char *y = PY_SYL[s[0]];
    size_t l = strlen(y), left = strlen(in);
    int best = 0, bc = 0;

    if (!left) return 0;
    /* ways to read this syllable: whole, zh/ch/sh, first letter */
    size_t way[3] = { l, l > 2 && y[1] == 'h' ? 2 : 0, 1 };
    for (int w = 0; w < 3; w++) {
        size_t k = way[w];
        int c = w ? 130 : 0, r = 0, sub = 0;
        if (!k || (w && k >= l) || k > left || strncmp(in, y, k)) continue;
        if (n > 1) { r = match(in + k, s + 1, n - 1, &sub); if (!r) continue; }
        if ((int)k + r > best || ((int)k + r == best && c + sub < bc)) { best = (int)k + r; bc = c + sub; }
    }
    /* the last syllable may still be being typed */
    if (n == 1 && left < l && !strncmp(in, y, left) && ((int)left > best || ((int)left == best && bc > 60))) { best = (int)left; bc = 60; }
    *cost += bc;
    return best;
}

static void utf8(char *o, const unsigned short *c, int n)
{
    for (int i = 0; i < n; i++) {         /* GB2312 characters are all in U+4E00.. */
        *o++ = (char)(0xE0 | c[i] >> 12);
        *o++ = (char)(0x80 | (c[i] >> 6 & 63));
        *o++ = (char)(0x80 | (c[i] & 63));
    }
    *o = 0;
}

int py_lookup(const char *letters, py_cand_t *out, int max)
{
    int n = 0;
    if (letters[0] < 'a' || letters[0] > 'z' || max < 1) return 0;
    for (unsigned p = PY_IDX[letters[0] - 'a'], e = PY_IDX[letters[0] - 'a' + 1]; p < e; ) {
        int len = PY[p] >> 8, w = PY[p] & 255, cost = 0;
        const unsigned short *c = &PY[p + 1];
        p += 1u + 2u * (unsigned)len;
        int used = match(letters, c + len, len, &cost);
        if (!used) continue;
        py_cand_t k;
        k.used = (unsigned char)used;
        k.score = used * 1000 - cost + w;
        if (letters[used] && cost) k.score -= 2500;   /* a guess that also leaves letters over */
        if (n == max && k.score <= out[n - 1].score) continue;
        utf8(k.text, c, len);
        int i = 0, dup = -1;
        for (int j = 0; j < n; j++) if (!strcmp(out[j].text, k.text)) { dup = j; break; }
        if (dup >= 0) {
            if (out[dup].score >= k.score) continue;
            memmove(&out[dup], &out[dup + 1], (size_t)(n - dup - 1) * sizeof *out);
            n--;
        }
        while (i < n && out[i].score >= k.score) i++;
        if (n < max) n++;
        memmove(&out[i + 1], &out[i], (size_t)(n - i - 1) * sizeof *out);
        out[i] = k;
    }
    return n;
}
