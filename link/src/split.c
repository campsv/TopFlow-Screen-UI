/* SPDX-License-Identifier: MIT
 * 分流: the one place that says which card traffic from home takes. Three ways to share out, one at a time:
 *   none    不分: everything the usual way (the main card, the bond, or the proxy when that is on)
 *   kind    按去向: 国外, AI, 国内 and kinds of apps each their way (rp.c, run by mihomo)
 *   share   平摊到几张卡: new connections over all the cards by how good each is (lan.c)
 * and single devices with a way of their own, which come before all of that: a card (lan.c), the usual way past the
 * proxy and the rules, or one node (proxy.c). This file keeps nothing itself; it reads and sets those three.
 *   GET  /split
 *   POST /split/mode    {"mode": "none" | "kind" | "share", "by": 1 by connection, 2 by device}
 *   POST /split/all     {"on": bool}: everything by the nodes for now, over all of this; ends when the proxy is turned off
 *   POST /split/strict  {"on": bool}: 严格模式. What has a card (or the nodes) of its own goes by that or not at all: with the card
 *                       down, with mihomo stopped, and from the start of the system until it runs. Off: as set in the rules
 *   POST /split/to      {"id": "intl", "to": "5G"} or {"set": {"intl": "5G", "ai": "4G1", "cn": "4G2"}}
 *   POST /split/device  {"mac": "..", "to": "" | "5G" | "4G1" | "4G2" | "direct" | "node:NAME"} */
#define _GNU_SOURCE
#include "split.h"
#include "lan.h"
#include "life.h"
#include "proxy.h"
#include "rp.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

static const char *const CARD[3] = { "5G", "4G1", "4G2" };
static const char *s_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static int yes(cJSON *o, const char *k) { return cJSON_IsTrue(cJSON_GetObjectItem(o, k)); }
static double num(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static int card_of(const char *t) { for (int l = 0; l < 3; l++) if (!strcmp(t, CARD[l])) return l; return -1; }
static void move(cJSON *to, const char *as, cJSON *from, const char *k) { cJSON *v = cJSON_DetachItemFromObject(from, k); if (v) cJSON_AddItemToObject(to, as, v); }

void split_start(void)
{
    if (rp_on() && lan_share(-1)) {     /* both could be on before 7.14: the rules had the say then too */
        (void)lan_share(0);
        life_note("已启用按目的地分流，多卡均衡已关闭");
    }
}

/* What a group uses at this moment, down to a card, a node or the usual way */
static const char *now_of(cJSON *groups, const char *name)
{
    static const char Z[] = "走";
    cJSON *g;
    for (int depth = 0; depth < 5; depth++) {
        const char *n = NULL;
        cJSON_ArrayForEach(g, groups) if (!strcmp(s_of(g, "name"), name)) n = s_of(g, "now");
        if (!n) break;
        name = n;
    }
    return !strncmp(name, Z, strlen(Z)) ? name + strlen(Z) : !strcmp(name, "DIRECT") ? "direct" : !strcmp(name, "REJECT") ? "block" : !strcmp(name, "节点") ? "proxy" : name;
}
static cJSON *device_in(cJSON *a, const char *mac, const char *to)
{
    cJSON *q;
    cJSON_ArrayForEach(q, a) if (!strcasecmp(s_of(q, "mac"), mac)) return q;       /* the first one has the say */
    cJSON_AddItemToArray(a, q = cJSON_CreateObject());
    cJSON_AddStringToObject(q, "mac", mac);
    cJSON_AddStringToObject(q, "to", to);
    return q;
}
cJSON *split_state(void)
{
    cJSON *r = proxy_rp_state(), *l = lan_state(), *px = proxy_state(), *o = cJSON_CreateObject(), *a, *q, *g = cJSON_GetObjectItem(r, "groups");
    int on = yes(r, "on"), run = on && !strcmp(s_of(r, "state"), "on"), up[3] = { 0 }, i = 0, nodes = yes(px, "on") && cJSON_GetArraySize(cJSON_GetObjectItem(px, "subs")) > 0;
    double hits = 0;
    int strict = proxy_strict(), all = nodes && !strcmp(s_of(px, "mode"), "global");
    const char *over = on && all ? "global" : "";     /* as Apps before 2.12 read it */
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddStringToObject(o, "mode", on ? "kind" : num(cJSON_GetObjectItem(l, "balance"), "mode") > 0 ? "share" : "none");
    cJSON_AddBoolToObject(o, "made", yes(r, "made"));
    cJSON_AddStringToObject(o, "state", s_of(r, "state"));
    cJSON_AddStringToObject(o, "error", s_of(cJSON_GetObjectItem(r, "job"), "error")[0] ? s_of(cJSON_GetObjectItem(r, "job"), "error") : on ? s_of(r, "error") : "");
    move(o, "job", r, "job");
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(r, "cards")) if (i < 3) up[i++] = yes(q, "up");
    move(o, "cards", r, "cards");
    cJSON_AddBoolToObject(o, "nodes", yes(r, "nodes"));             /* there are nodes to choose */
    cJSON_AddBoolToObject(o, "proxy_on", yes(px, "on"));
    cJSON_AddStringToObject(o, "node", s_of(px, "now"));
    cJSON_AddStringToObject(o, "over", over);
    cJSON_AddBoolToObject(o, "all", all);
    cJSON_AddBoolToObject(o, "can_all", nodes);
    cJSON_AddStringToObject(o, "node_card", s_of(cJSON_GetObjectItem(px, "out"), "now"));       /* the card the nodes' data goes on: "all" several, "" none */
    cJSON_AddBoolToObject(o, "installed", yes(px, "installed"));
    cJSON_AddBoolToObject(o, "strict", strict);
    cJSON_AddBoolToObject(o, "guard", proxy_guarded());         /* 严格模式 also covers the time before this program runs */
    cJSON_AddBoolToObject(o, "cut", strict && on && !strcmp(s_of(r, "state"), "down"));      /* nothing gets out now: mihomo is not there */
    a = rp_kinds();
    cJSON_ArrayForEach(q, a) {
        const char *to = s_of(q, "to"), *gr = s_of(q, "group");
        int c = card_of(to), wait = (c >= 0 && !up[c]) || (!strcmp(to, "proxy") && !nodes);
        cJSON_AddBoolToObject(q, "waiting", wait);
        cJSON_AddStringToObject(q, "now", !run || over[0] ? "" : wait && yes(q, "stop") ? "block" : gr[0] ? now_of(g, gr) : !to[0] ? "" : wait ? "" : to);
    }
    cJSON_AddItemToObject(o, "kinds", a);
    move(o, "share", l, "balance");
    a = cJSON_AddArrayToObject(o, "devices");
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(l, "devices")) if (num(q, "line") >= 0) {
        cJSON *d = device_in(a, s_of(q, "mac"), CARD[(int)num(q, "line")]);
        cJSON_AddBoolToObject(d, "waiting", !yes(q, "routed"));
        cJSON_AddBoolToObject(d, "cut", strict && !yes(q, "routed"));
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(px, "direct")) if (cJSON_IsString(q)) (void)device_in(a, q->valuestring, "direct");
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(px, "pins")) {
        char t[110];
        cJSON *d;
        snprintf(t, sizeof t, "node:%s", s_of(q, "node"));
        cJSON_AddBoolToObject(d = device_in(a, s_of(q, "mac"), t), "waiting", !nodes);
        if (!cJSON_GetObjectItem(d, "cut")) cJSON_AddBoolToObject(d, "cut", strict && on && !nodes);
    }
    i = 0;
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(r, "rules")) {        /* and those with a rule of their own */
        if (on && !yes(q, "off") && !strcmp(s_of(q, "type"), "DEVICE")) {
            cJSON *d = device_in(a, s_of(q, "value"), s_of(q, "to"));
            if (!cJSON_GetObjectItem(d, "waiting") && !cJSON_GetObjectItem(d, "rule") && !strcmp(s_of(d, "to"), s_of(q, "to"))) cJSON_AddNumberToObject(d, "rule", i);
        }
        hits += num(q, "hits");
        i++;
    }
    cJSON_AddNumberToObject(o, "rules", i);
    cJSON_AddNumberToObject(o, "groups", cJSON_GetArraySize(g));
    cJSON_AddNumberToObject(o, "sets", cJSON_GetArraySize(cJSON_GetObjectItem(r, "sets")));
    cJSON_AddNumberToObject(o, "hits", hits);
    cJSON_AddNumberToObject(o, "lists_at", num(cJSON_GetArrayItem(cJSON_GetObjectItem(r, "builtin"), 0), "at"));
    cJSON_AddBoolToObject(o, "old", rp_has_old());
    cJSON_Delete(r); cJSON_Delete(l); cJSON_Delete(px);
    return o;
}

static int put(int (*f)(const char *, cJSON *, const char **), const char *path, const char *mac, const char *k, cJSON *v, const char **why)
{
    cJSON *b = cJSON_CreateObject();
    int rc;
    cJSON_AddStringToObject(b, "mac", mac);
    cJSON_AddItemToObject(b, k, v);
    rc = f(path, b, why);
    cJSON_Delete(b);
    return rc;
}
static int device(const char *mac, const char *to, const char **why)
{
    int l = card_of(to), node = !strncmp(to, "node:", 5) && to[5], direct = !strcmp(to, "direct"), rc = 0, was_direct = 0, was_node = 0;
    cJSON *px, *q;
    if (strlen(mac) != 17 || strspn(mac, "0123456789abcdefABCDEF:") != 17) { *why = "缺少设备参数"; return 400; }
    if (to[0] && l < 0 && !node && !direct) { *why = "出口不存在"; return 400; }
    px = proxy_state();
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(px, "direct")) was_direct |= cJSON_IsString(q) && !strcasecmp(q->valuestring, mac);
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(px, "pins")) was_node |= !strcasecmp(s_of(q, "mac"), mac);
    cJSON_Delete(px);
    /* the new way first: when it is refused, the old one stays */
    if (node) rc = put(proxy_post, "/proxy/pin", mac, "name", cJSON_CreateString(to + 5), why);
    else if (direct) rc = put(proxy_post, "/proxy/device", mac, "on", cJSON_CreateFalse(), why);
    else if (l >= 0) rc = put(lan_post, "/lan/line", mac, "line", cJSON_CreateNumber(l), why);
    if (rc) return rc;
    if (l < 0 && lan_line(mac) >= 0) (void)put(lan_post, "/lan/line", mac, "line", cJSON_CreateNumber(-1), why);
    if (was_node && !node && !direct) (void)put(proxy_post, "/proxy/pin", mac, "name", cJSON_CreateString(""), why);
    if (was_direct && !node && !direct) (void)put(proxy_post, "/proxy/device", mac, "on", cJSON_CreateTrue(), why);
    return 0;
}
int split_post(const char *path, cJSON *b, const char **why)
{
    const char *mode = s_of(b, "mode");
    int rc;
    if (!strcmp(path, "/split/mode")) {
        if (!strcmp(mode, "kind")) return proxy_split(NULL, 1, why);
        if (!strcmp(mode, "share") || !strcmp(mode, "none")) {
            int by = (int)num(b, "by");
            if (rp_on() && (rc = proxy_split(NULL, 0, why))) return rc;
            (void)lan_share(!strcmp(mode, "none") ? 0 : by == 2 ? 2 : 1);
            return 0;
        }
        *why = "分流方式不存在";
        return 400;
    }
    if (!strcmp(path, "/split/to")) {
        cJSON *set = cJSON_GetObjectItem(b, "set"), *one = NULL;
        if (!cJSON_IsObject(set)) {
            if (!s_of(b, "id")[0] || !cJSON_IsString(cJSON_GetObjectItem(b, "to"))) { *why = "缺少内容"; return 400; }
            one = cJSON_CreateObject();
            cJSON_AddStringToObject(one, s_of(b, "id"), s_of(b, "to"));
        }
        rc = proxy_split(one ? one : set, -1, why);
        cJSON_Delete(one);
        return rc;
    }
    if (!strcmp(path, "/split/all") && cJSON_IsBool(cJSON_GetObjectItem(b, "on"))) {
        cJSON *q = cJSON_CreateObject();
        cJSON_AddStringToObject(q, "mode", yes(b, "on") ? "global" : "rule");
        rc = proxy_post("/proxy/mode", q, why);
        cJSON_Delete(q);
        return rc;
    }
    if (!strcmp(path, "/split/strict") && cJSON_IsBool(cJSON_GetObjectItem(b, "on"))) return proxy_strict_set(yes(b, "on"), why);
    if (!strcmp(path, "/split/device") && cJSON_IsString(cJSON_GetObjectItem(b, "to"))) return device(s_of(b, "mac"), s_of(b, "to"), why);
    *why = "功能不存在或内容不完整";
    return 404;
}
