/* mihomo on this device: the devices at home go through it. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   proxy_start(const char *home);
cJSON *proxy_state(void);
int    proxy_post(const char *path, cJSON *body, const char **why);     /* 0 ok, else an HTTP status */
int    proxy_strict(void);             /* 严格模式: what has a card of its own goes by that card or not at all */
int    proxy_strict_set(int on, const char **why);     /* 0 ok, else an HTTP status */
int    proxy_guarded(void);            /* the way out from home stays shut after a restart until 分流 runs */
void   proxy_bind(const char *ifname);      /* mihomo goes out by this interface, "" the usual way */
/* the page a phone opens from the code on the screen, to paste a subscription */
int    proxy_pair_ok(const char *code);         /* counts wrong tries */
int    proxy_add(const char *text, const char **why);
/* 分流: the rules, and the same by where things go */
int    proxy_split(cJSON *set, int on, const char **why);   /* set: {kind: way} or NULL; on 1 0, -1 as it is. 0 ok, else an HTTP status */
cJSON *proxy_rp_state(void);
cJSON *proxy_rp_conns(void);
cJSON *proxy_rp_export(void);
cJSON *proxy_rp_post(const char *path, cJSON *body, int *code, const char **why);   /* NULL: *code and *why say why */
/* 管理后台 */
int    proxy_door(int node, char *out, size_t cap);     /* 0: an HTTP proxy on this device, by the rules or by the nodes */
int    proxy_rp_of(int port, char *rule, size_t rcap, char *via, size_t vcap);
