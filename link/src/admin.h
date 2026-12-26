/* 管理后台: the pages a browser opens at http://<device>:9470/admin, and what they need that nothing else here gives.
 * SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
#include <stddef.h>
#define ADMIN_VERSION "1.0"
void admin_start(const char *home);
int  admin_path(const char *path);      /* one of ours */
int  admin_open(const char *path);      /* the pages themselves and the login: before there is a token */
/* answers and leaves fd open. have/have_n: what has come of the body so far */
void admin_drain(int fd, int left);
void admin_client(int fd, const char *method, const char *path, const char *query, const char *have, int have_n, int body_len, const char *token);
/* a key for other programs (接口 page): good for this request? Never for /admin, backups or anything that shows a password */
int  admin_key_ok(const char *key, const char *method, const char *path);
/* for care.c: one line of the blocking dnsmasq's log; the user's own names, blocked or let through */
void admin_dns_line(const char *line);
long admin_own_mark(void);              /* changes when they change */
const char *admin_own_list(const char *list, char *out, size_t cap);   /* the list without the names let through */
const char *admin_own_block(void);      /* a dnsmasq file, NULL none */
const char *admin_own_allow(void);      /* the same for the names let through */
cJSON *admin_own_allowed(void);         /* those names; the caller frees it */
int  admin_own_let(const char *name, int on, const char **why);     /* 0, or an HTTP status and why */
