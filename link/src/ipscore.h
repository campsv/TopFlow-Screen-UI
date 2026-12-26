/* 可信分。和网页后台 page-check.js 的 lookIp 是同一个算法，改一边要改另一边（link/tests/test_ipscore.py 会比）。
   a = ipapi.is，b = ip-api.com，p = proxycheck.io 里这个 IP 的那一段；没回答的是 NULL。SPDX-License-Identifier: MIT */
#ifndef IPSCORE_H
#define IPSCORE_H
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
typedef struct { int score, mobile, dc, vpn, proxy, tor, abuser, crawler; } ipscore_t;     /* how many of the libraries say so */
static int is_yes(cJSON *o, const char *k)
{
    cJSON *v = cJSON_GetObjectItem(o, k);
    return cJSON_IsTrue(v) || (cJSON_IsNumber(v) && v->valuedouble == 1) || (cJSON_IsString(v) && !strcmp(v->valuestring, "yes"));
}
static const char *is_text(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static double is_cost(int n, double one, double more) { return n > 1 ? more : n > 0 ? one : 0; }
static ipscore_t ip_score(cJSON *a, cJSON *b, cJSON *p)
{
    ipscore_t s;
    const char *t = is_text(p, "type"), *cr = is_text(a, "is_crawler");
    cJSON *r = cJSON_GetObjectItem(p, "risk");
    double v = 98, x;
    memset(&s, 0, sizeof s);
    s.mobile = is_yes(a, "is_mobile") + is_yes(b, "mobile") + !strcmp(t, "Wireless");
    s.dc = is_yes(a, "is_datacenter") + is_yes(b, "hosting") + !strcmp(t, "Hosting");
    s.vpn = is_yes(a, "is_vpn") + (cJSON_GetObjectItem(p, "vpn") && (is_yes(p, "vpn") || !strcmp(t, "VPN")));
    s.proxy = is_yes(a, "is_proxy") + is_yes(b, "proxy") + is_yes(p, "proxy");
    s.tor = is_yes(a, "is_tor") + !strcmp(t, "TOR");
    s.abuser = is_yes(a, "is_abuser");
    s.crawler = is_yes(a, "is_crawler") || (cr[0] && strcmp(cr, "false"));     /* the name of the crawler, or false */
    v -= is_cost(s.tor, 50, 60) + is_cost(s.vpn, 18, 28) + is_cost(s.proxy, 14, 26) + (s.mobile ? 0 : is_cost(s.dc, 12, 18)) + is_cost(s.abuser, 15, 15) + is_cost(s.crawler, 6, 6);
    x = atof(is_text(cJSON_GetObjectItem(a, "company"), "abuser_score")) * 200; v -= x < 10 ? x : 10;
    x = (cJSON_IsNumber(r) ? r->valuedouble : r && cJSON_IsString(r) ? atof(r->valuestring) : 0) * .2; v -= x < 20 ? x : 20;
    if (a && b && strcmp(is_text(cJSON_GetObjectItem(a, "location"), "country_code"), is_text(b, "countryCode"))) v -= 4;
    s.score = !a && !b && !p ? -1 : v <= 0 ? 0 : (int)(v + .5);
    return s;
}
static const char *ip_word(int n) { return n < 0 ? "未查询到" : n >= 75 ? "可信" : n >= 50 ? "一般" : n >= 25 ? "有风险" : "高危"; }
#endif
