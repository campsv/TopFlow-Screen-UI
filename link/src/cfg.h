/* /data/topflow_ui/config.json: settings that may also be edited by hand. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
#define TF_HOME "/data/topflow_ui"
void   cfg_start(const char *dir);
cJSON *cfg_get(const char *key);        /* a copy, NULL when not there. The file is read again after a change */
int    cfg_put(const char *key, cJSON *v);      /* takes v; 0 ok */
int    cfg_bad(void);                   /* the file can't be read: the last good settings stay in force */
