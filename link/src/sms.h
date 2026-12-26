/* The messages of all three cards. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   sms_start(void);
cJSON *sms_state(int with_list, const char *query);     /* GET /sms, and GET /sms/state without the messages */
int    sms_post(const char *path, cJSON *body, const char **why);      /* 0 ok, else an HTTP status */
/* The web server of a 4G module, l 1 card 2 or 2 card 3, for the other work with it (modnet.c): one talk at a time */
cJSON *module_ask(int l, const char *what, int ms);     /* "cmd=..." or "multi_data=1&cmd=a,b". NULL: no answer */
int    module_tell(int l, const char *form);            /* "goformId=...". 1 taken, 0 refused, -1 no answer */
