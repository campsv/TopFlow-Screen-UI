/* The way in from outside, over Tailscale, and a word to the phone when a message has come. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
#define REMOTE_PORTS "9470", "9461"     /* all that is let through: this service and datad's door for the App */
void remote_start(const char *home);
cJSON *remote_state(void);
int  remote_post(const char *path, cJSON *body, const char **why);     /* 0 ok, else an HTTP status with *why set */
/* The App asks this before it hands out its token or the password: only this device can answer. "" when it is not a question */
int  remote_hello(const char *query, char hex[65]);
