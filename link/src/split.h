/* 分流: the one place that says which card traffic from home takes. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   split_start(void);               /* after proxy_start and lan_start */
cJSON *split_state(void);               /* GET /split */
int    split_post(const char *path, cJSON *body, const char **why);     /* POST /split/...: 0 ok, else an HTTP status */
