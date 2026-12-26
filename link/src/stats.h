/* Network data kept over time: traffic of each card and each device at home, the quality of each card, its signal and
 * masts, the sites devices use, speed tests. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   stats_start(const char *home);
void   stats_save(void);                /* before the program ends */
cJSON *stats_state(const char *query);  /* GET /stats?part=... */
int    stats_post(const char *path, cJSON *body, const char **why);    /* 0 ok, else an HTTP status */
cJSON *stats_screen(const char *query);
cJSON *stats_export(const char *query);  /* GET /stats/export?what=cards|devices|quality|signal|outages|speeds|sites|cells: {"csv":...} */
int    stats_dns(const unsigned char *m, unsigned long n); /* GET /stats/screen?page=...: parts of the screen's pages, ready to show */
/* a speed test that ended well: line 0..2, Mbit/s, ms, bytes */
void   stats_speed(int line, double down, double up, double ping, long long used, int scheduled);
int    stats_sched_due(void);           /* the scheduled speed test should start now: 1 once a day */

/* for the other parts of this program */
typedef struct { char mac[18], name[40], ip[16]; int online, umin; long last; } stats_host_t;
int    stats_hosts(stats_host_t *out, int max);    /* the devices known, those online first */
int    stats_minutes(const char *mac);             /* minutes online today */
long   stats_now(void);                            /* the wall clock (the test's own in a test) */
int    stats_reach(int line);                       /* the last look, a minute ago at most: 1 this card reached the internet, 0 not, -1 not looked */
cJSON *stats_widget(void);                         /* GET /widget */
