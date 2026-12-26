/* SPDX-License-Identifier: MIT */
#pragma once
/* What comes in from the internet side: no new TCP connection to this device, no question to its DNS and the like. */
#include <cJSON.h>
#define SELF_GID 5252                   /* the group mihomo runs in, see fence() in proxy.c */
void guard_start(void);
cJSON *guard_state(void);               /* services of others on this device that the home network can reach */
int  guard_post(const char *path, cJSON *body, const char **why);
int  guard_outside(const char *ifn);    /* 1: this interface leads to an operator or another network, not home */
