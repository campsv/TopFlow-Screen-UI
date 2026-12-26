/* What is watched all the time: data used by each card, masts seen, what went wrong. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
#define LIFE_N 3                        /* 5G, 4G1, 4G2 */
void life_start(const char *dir, void (*seed)(void));   /* seed: asked once, before the first account is opened */
void life_save(void);
void life_hold(void);               /* saves nothing any more: a backup is being put back */
void life_add(cJSON *o);                /* its part of GET /dev */
void life_note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void life_speed(int line, double mbps); /* a speed test was done */
/* one card's account. line 0..2. 0 ok, else an HTTP status with *why set */
int  life_plan(int line, long long bytes, int on, int ratio, const char **why);
int  life_used(int line, long long bytes, const char **why);
int  life_day(int line, int day, const char **why);
int  life_share(int on);                /* the read-only page for other devices at home */
cJSON *life_status(void);               /* what that page shows */
cJSON *life_log(void);
int    life_month(int line, long long *used, long long *plan, int *day);   /* the card's account now: 0 ok */
void life_clear(int what);              /* 1 the log, 2 the masts */
/* for an account that is new: the plan and the use kept until now */
typedef struct { long long plan, used; int on, ratio, day; } life_seed_t;
void life_seed(const life_seed_t *s);
