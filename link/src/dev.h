/* Device settings that need more than one step, or watching afterwards. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   dev_start(const char *dir, const char *old);     /* dir: where the settings are kept; old: where version 6 kept them */
cJSON *dev_state(void);
cJSON *dev_module(const char *path, const char *query);         /* GET /dev/apn and /dev/modem, ?card=4G1 or 4G2. NULL: no such card */
/* 0 ok, else an HTTP status with *why set */
int dev_post(const char *path, cJSON *body, const char **why);
int dev_busy(void);
int dev_modem_at(int line, const char *cmd, char *out, size_t cap, int secs);    /* line 1, 2: 1 OK, 0 an error, -1 no answer */
void dev_new_esim(int line);             /* 1, 2: another eSIM is in use there: its data is looked after */
int dev_line_ifname(int line, char *out, size_t cap);
cJSON *dev_nets(void);                   /* GET /dev/nets: {"cards":[{"up","reach","net": instead of the state's, or null}]} */
void dev_state_fix(cJSON *state);        /* our own readings of the signal where zwrt-datad's are old or empty */
int dev_line_usable(int line);           /* the card and its data are on, and the mobile data switch too */
int dev_data_off(void);
int dev_bonded_now(void);               /* 1 bonded, 0 not, -1 unknown */    /* 0..2: 5G, 4G1, 4G2. 0 when up, out the IPv4 device */
