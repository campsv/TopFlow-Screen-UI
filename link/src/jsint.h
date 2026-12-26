/* A whole number out of JSON, 0 when it is not there: cJSON_GetNumberValue gives NaN, and what (int)NaN is depends on the chip. SPDX-License-Identifier: MIT */
#ifndef JSINT_H
#define JSINT_H
#include "cJSON.h"
static inline int js_int(const cJSON *v) { return cJSON_IsNumber(v) ? v->valueint : 0; }
#endif
