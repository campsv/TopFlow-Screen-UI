/* Which addresses the app may talk to. Plain C, tested on a PC. SPDX-License-Identifier: MIT */
#pragma once
/* a.b.c.d in private ranges only, written the usual way */
static inline int addr_private(const char *h)
{
    int b[4], n = 0;
    while (n < 4) {
        int v = 0, d = 0;
        while (*h >= '0' && *h <= '9' && d < 4) { v = v * 10 + (*h++ - '0'); d++; }
        if (!d || d > 3 || v > 255) return 0;
        b[n++] = v;
        if (n < 4 && *h++ != '.') return 0;
    }
    if (*h) return 0;
    return b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] < 32) || (b[0] == 192 && b[1] == 168) ||
           (b[0] == 169 && b[1] == 254) || (b[0] == 100 && b[1] >= 64 && b[1] < 128);
}
