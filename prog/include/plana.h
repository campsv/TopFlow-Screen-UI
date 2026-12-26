/*
 * plana.h - the "plan A" pages: Wi-Fi name/password and QR code, guest Wi-Fi,
 * device names and black list, SMS commands, APN, data plan, signal finder and
 * the on-screen keyboard they share.
 *
 * htmlmain.c owns rendering and touch. This module fills tokens, answers the
 * "act:x:..." links and talks to datad on one worker thread, so a slow vendor
 * call never blocks the screen.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ZWRT_DEVUI_PLANA_H
#define ZWRT_DEVUI_PLANA_H

#include <stddef.h>
#include <stdint.h>
#include "data.h"

#define PA_PAGE_MAX 40

/* What the caller does after an action: open a page, show a toast. */
typedef struct {
    char go[PA_PAGE_MAX];
    char toast[96];
} pa_out_t;

/* the screen's own settings, for the night scene (htmlmain.c): brightness in %, auto brightness, dark after ms (0 never) */
void ui_screen_get(int *pct, int *autob, int *off_ms);
void ui_screen_set(int pct, int autob, int off_ms);
int  pa_next_node(void);          /* the double press: next proxy node. 0 when it can't now */

void pa_start(void);

/* Emit every token as (key, value); values stay valid until the next call. */
void pa_tokens(const devui_data_t *d, const char *path, uint32_t now,
               void (*put)(void *ctx, const char *key, const char *val), void *ctx);

/* What happened since the last call goes to the island (island.h); call it while the screen is on. */
void pa_events(const devui_data_t *d, uint32_t now);
void pa_quiet(uint32_t now);           /* the cards are about to go off and on because of a tap: no news in that */
/* Tell the island what is running. */
void pa_live(void);

/* a: the part after "act:x:". */
void pa_action(const char *a, uint32_t now, pa_out_t *out);

/* Call once per loop with the open subpage ("" = none). Returns 1 when the
 * screen needs a new frame; *out carries a finished job's message. */
int  pa_poll(const char *subpage, uint32_t now, pa_out_t *out);

/* 1 while the keyboard page is open: the caller then feeds every queued tap. */
int  pa_typing(const char *subpage);

/* 1 while the signal finder is open: keeps the screen awake. */
int  pa_keep_awake(const char *subpage, uint32_t now);
const char *pa_card_name(const char *id);       /* "5G" -> "卡 1", for people */
/* The carrier the card itself belongs to, not the network it is on: its name, "" when unknown, and its mark or NULL. */
const char *pa_card_oper(const devui_data_t *d, int i, const char **logo);

/* Native drawing into #pa-qr and #pa-hist after the page is laid out. */
void pa_draw(void);

/* Delete one SMS; the list refreshes with the next datad state. Read: for the 4G cards, card 1 goes through datad. */
void pa_sms_delete(long id);
void pa_sms_read(long id);
int  pa_sms_card(void);             /* the card whose messages the list shows, -1 all of them */
/* 1 when one can write back to this sender. go: fill in the page for it, or empty it for the carrier's own orders */
int  pa_sms_answer(const char *num, int card, int go);

/* 0 poor, 1 fair, 2 good, 3 excellent, -1 no reading: the main modem as last shown */
int pa_signal_level(void);
/* the style class ("lv0".."lv3") for a reading in dBm, the same four steps everywhere */
const char *pa_rsrp_class(int dbm);
int pa_unregistered(const char *type);      /* a signal, but the card is not let into any network */

/* settings kept in /data/topflow_ui/config.json, through topflow-linkd */
int pa_press(void);     /* power key twice while the screen is dark: 1 redials the 5G card */
int pa_redial(void);    /* 1 started */

#endif
