/* Looking after the devices at home: 上网时间, 拦截, 备份. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   care_start(const char *home, const char *bin);      /* bin: where the screen's program is */
cJSON *care_state(void);                /* GET /care */
int    care_post(const char *path, cJSON *body, const char **why);   /* POST /care/...: 0 ok, else an HTTP status */
cJSON *care_backup(void);               /* GET /care/backup: the settings in one file */
int    care_restore(cJSON *backup, const char **why);     /* puts them back and restarts this program */
int    care_has_page(const char *page);
cJSON *care_screen(const char *page);   /* GET /stats/screen?page=time|timedev|block|backup|split.. rp.. */
void   care_widget(cJSON *o);           /* its part of GET /widget */
