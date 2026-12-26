/* How fast each device on the Wi-Fi is. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
cJSON *sta_speeds(void);        /* {ok, list:[{mac, down, up, rx, tx, signal, rate}]}: bytes per second since the last time asked */
