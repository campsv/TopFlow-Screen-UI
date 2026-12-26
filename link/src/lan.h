/* One device at home: out by one card, speed limits. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   lan_start(const char *home);
cJSON *lan_state(void);
int    lan_post(const char *path, cJSON *body, const char **why);     /* 0 ok, else an HTTP status */
/* all the devices at home out by this card (-1: the usual way); devices set to go out by card avoid go the usual way meanwhile */
void   lan_failover(int line, int avoid);
void   lan_cap(const char *mac, int on);    /* a device over its data cap: 1 Mbit/s each way until taken off */
int    lan_share(int mode);     /* 平摊到几张卡: 0 off, 1 by connection, 2 by device, -1 only asks. Returns what it was */
int    lan_line(const char *mac);       /* the card this device is set to, -1 none */
int    lan_lined(void);                 /* how many are set to a card */
int    lan_ready(void);                 /* their rules are in place, for the first time since the start */
void   lan_again(void);                 /* 严格模式 was changed */
/* 平摊: each card's part of the new connections in percent, all 0 when it cannot work now, and why */
void   lan_weights(const int w[3], const char *why);
