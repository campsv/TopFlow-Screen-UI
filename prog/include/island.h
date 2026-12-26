/*
 * island.h - the black pill at the top of the screen: messages and events
 * spring out of it, and what is running shows small in the status bar.
 *
 * This file decides what it shows and draws it; htmlmain.c keeps the pixels
 * underneath and sends the frames.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ZWRT_DEVUI_ISLAND_H
#define ZWRT_DEVUI_ISLAND_H

#include <stddef.h>
#include <stdint.h>

#define ISLAND_H 72                    /* rows from the top it may cover */

enum { ISLE_INFO, ISLE_GOOD, ISLE_WARN, ISLE_BAD };
typedef struct {
    char icon[8];                      /* an IC_* glyph */
    char logo[24];                     /* or a carrier's mark (oper.c) */
    char text[96], sub[96], tail[12];  /* tail: a short value at the right */
    char go[40];                       /* the page a tap opens, "" none */
    int  tone, ms;                     /* ms: how long it stays, 0 the usual */
} island_note_t;

/* The message being shown ("" none), given each loop: it stays as long as the caller keeps it. */
void island_say(const char *text);
/* An event: shown when nothing else is, dropped when that takes too long. */
void island_push(const island_note_t *n, uint32_t now);
/* What is running, for the small pill: label "" none, pct -1 unknown, go: its page. */
void island_live(const char *label, int pct, const char *go);

void island_tick(uint32_t now);
int  island_shown(void);               /* there is something to draw over the page */
int  island_moving(void);              /* and the next frame differs */
void island_resume(uint32_t now);      /* it was hidden for a while: come out again */
void island_clear(void);
void island_draw(uint32_t now);        /* over the page, rows 0..ISLAND_H-1 */
int  island_live_on(void);             /* something is running */
void island_draw_live(int x0, int x1); /* the small pill, between these columns of the status bar */
/* Whether (x, y) is on the island or the small pill, and the page that opens. */
int  island_hit(int x, int y, char *go, size_t cap);

const char *island_text(void);         /* what is on it, for tests: "" when closed */
const char *island_live_text(void);

#endif
