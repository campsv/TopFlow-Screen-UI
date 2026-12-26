/*
 * pinyin.h - small pinyin to Chinese lookup for the on-screen keyboard.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ZWRT_DEVUI_PINYIN_H
#define ZWRT_DEVUI_PINYIN_H

typedef struct {
    char text[13];        /* 1-4 characters, UTF-8 */
    unsigned char used;   /* letters this choice takes from the front of the input */
    int score;
} py_cand_t;

/* Best choices for lower-case letters, best first. Accepts full pinyin
 * ("keting"), initials ("kt") and an unfinished last syllable ("ketin"). */
int py_lookup(const char *letters, py_cand_t *out, int max);

#endif
