/* SPDX-License-Identifier: MIT
 * 分流: rules, groups and lists of one's own, the way Shadowrocket has them, run by mihomo (proxy.c).
 *
 * A rule is a condition and where the connection goes: DIRECT, REJECT, a card (5G 4G1 4G2), the nodes ("节点"),
 * or a group. A group puts several of those together (select, url-test, fallback, load-balance); a card that is
 * not connected drops out of its groups, and a group left with nothing goes the usual way, or with "stop" not at
 * all (AI on a card of its own keeps one address: rather off than on another card). The rules are tried top down;
 * FINAL is last. Lists are the community's (shipped, kept up to date by mihomo) or anyone's on the web.
 * 分流's simple page is these same rules, seen by where the traffic goes (国外, AI, 国内, a kind of app): rp_way reads a
 * kind's way out of the rules and groups, rp_set writes it there. There is no other set of settings.
 * 严格模式 (proxy.c keeps the switch): a card that is not connected stays in the rules and groups, as a way out that refuses;
 * 国外, AI, 国内 and every group chosen by hand have the chosen way only. Groups that switch by themselves, made by the user,
 * go on doing so between their members, and never fall back on the usual way.
 * Kept in proxy/rules.json. */
#define _GNU_SOURCE
#include "rp.h"
#include "kinds.h"
#include "jsint.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define RULES 400
#define GROUPS 20
#define SETS 30
#define USE 12
#define MAP 4096
#define NODES "节点"
static const char *const CARDS[3] = { "5G", "4G1", "4G2" };
static const char *const GTYPE[] = { "select", "url-test", "fallback", "load-balance", NULL };
static const char *const TYPES[] = { "DOMAIN", "DOMAIN-SUFFIX", "DOMAIN-KEYWORD", "DOMAIN-WILDCARD", "DOMAIN-REGEX", "GEOSITE", "IP-CIDR", "IP-CIDR6", "GEOIP",
                                     "SRC-IP-CIDR", "DEVICE", "DST-PORT", "SRC-PORT", "NETWORK", "RULE-SET", "AND", "OR", "NOT", "FINAL", NULL };
#define CN_LIST "国内名单"
#define CN_IP "中国 IP"

typedef struct { char type[16], value[240], to[32], opt[12]; int off; long base, raw, zero; } rule_t;
typedef struct { char name[32], type[14], use[USE][32], nodes[100], pick[96]; int nuse, stop; } group_t;    /* pick: chosen by hand in a select group; a member, or a node's name */
typedef struct { char name[32], url[480], behavior[10], format[6]; int every; } set_t;
typedef struct {
    int on, nrule, ngroup, nset, nvia, made;
    rule_t rule[RULES];
    group_t group[GROUPS];
    set_t set[SETS];
    char via[3][8];
} prof_t;
static prof_t R, U;                     /* the settings; the ones before the last edit */
static prof_t *W = &R;                  /* the ones the checks look at: R, or an import being made */
static int have_undo, dirty, day, g_strict;
static short g_map[MAP];                /* mihomo's rule index -> ours (-1: not one of ours) */
static int g_nmap;
static char *g_key[MAP];                /* "DomainSuffix(google.com)" by mihomo's index, from its last GET /rules */
static int g_nkey;
static char g_path[260];
static pthread_mutex_t rmu = PTHREAD_MUTEX_INITIALIZER;

static const char *s_of(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static void put_s(cJSON *o, const char *k, const char *v) { cJSON_AddStringToObject(o, k, v); }
static int card_of(const char *t) { for (int l = 0; l < 3; l++) if (!strcmp(t, CARDS[l])) return l; return -1; }
static int in(const char *s, const char *const *l) { for (; *l; l++) if (!strcmp(s, *l)) return 1; return 0; }
static void cp(char *o, size_t cap, const char *s) { snprintf(o, cap, "%s", s ? s : ""); }

/* ------------------------------------------------ the lists */

static const char *builtin_files(const char *name)     /* the shipped lists by their names; NULL: not one */
{
    if (!strcmp(name, CN_LIST)) return "geosite-cn.mrs";
    if (!strcmp(name, CN_IP)) return "geoip-cn.mrs";
    for (int k = 0; k < K_CN; k++) if (!strcmp(name, CAT[k].name)) return CAT[k].files;
    return NULL;
}
static void what_of(const char *file, char *o, size_t cap)     /* where in meta-rules-dat the list comes from */
{
    o[0] = 0;
    if (!strcmp(file, "geosite-cn.mrs")) snprintf(o, cap, "geosite/cn.mrs");
    else if (!strcmp(file, "geoip-cn.mrs")) snprintf(o, cap, "geoip/cn.mrs");
    else if (!strcmp(file, "app-category-ai-cn.mrs")) snprintf(o, cap, "geosite/category-ai-%%21cn.mrs");
    else if (!strncmp(file, "app-", 4) && strstr(file, ".mrs")) snprintf(o, cap, "geosite/%.*s.mrs", (int)(strstr(file, ".mrs") - file - 4), file + 4);
}
static int set_at(const char *name) { for (int i = 0; i < W->nset; i++) if (!strcmp(W->set[i].name, name)) return i; return -1; }
static int group_at(const char *name) { for (int i = 0; i < W->ngroup; i++) if (!strcmp(W->group[i].name, name)) return i; return -1; }
static void set_file(const set_t *s, char *o, size_t cap)
{
    unsigned long v = 5381;
    for (const char *c = s->url; *c; c++) v = v * 33 + (unsigned char)*c;
    snprintf(o, cap, "set-%08lx.%s", v & 0xffffffffUL, s->format);
}

void rp_list(cJSON *rp, const char *name, const char *file, const char *behavior, const char *what, const char *via)
{
    cJSON *q;
    char rel[160], url[520], w[120];
    if (cJSON_GetObjectItem(rp, name)) return;
    if (!what) { what_of(file, w, sizeof w); what = w; }
    q = cJSON_AddObjectToObject(rp, name);
    snprintf(rel, sizeof rel, "./rules/%s", file);
    put_s(q, "behavior", behavior);
    put_s(q, "format", strstr(file, ".mrs") ? "mrs" : strstr(file, ".yaml") ? "yaml" : "text");
    put_s(q, "path", rel);
    if (!what || !what[0]) { put_s(q, "type", "file"); return; }
    snprintf(url, sizeof url, "%s/geo/%s", strcmp(via, "DIRECT") ? "https://raw.githubusercontent.com/MetaCubeX/meta-rules-dat/meta" : "https://testingcf.jsdelivr.net/gh/MetaCubeX/meta-rules-dat@meta", what);
#ifdef LINK_TEST
    if (getenv("PROXY_RULES_URL")) snprintf(url, sizeof url, "%s/geo/%s", getenv("PROXY_RULES_URL"), what);
#endif
    put_s(q, "type", "http"); put_s(q, "url", url); cJSON_AddNumberToObject(q, "interval", 86400); put_s(q, "proxy", via);
}

/* ------------------------------------------------ checks */

static int name_ok(const char *s)               /* a group's or a list's name */
{
    size_t n = strlen(s);
    if (!n || n > 30) return 0;
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) if (*c < 0x20 || strchr(",#\"\\=[]{}:", *c)) return 0;
    if (isspace((unsigned char)s[0]) || isspace((unsigned char)s[n - 1])) return 0;
    if (!strcasecmp(s, "DIRECT") || !strcasecmp(s, "REJECT") || !strcmp(s, "PROXY") || !strcasecmp(s, "MATCH") || card_of(s) >= 0 || !strcmp(s, NODES) || !strcmp(s, "自动") || !strcmp(s, "节点出站")) return 0;
    if (!strncmp(s, "走", strlen("走")) || !strncmp(s, "设备-", strlen("设备-")) || !strncmp(s, "内置:", strlen("内置:"))) return 0;
    return 1;
}
static int to_ok(const char *t, int nodes) { return !strcmp(t, "DIRECT") || !strcmp(t, "REJECT") || card_of(t) >= 0 || (!strcmp(t, NODES) && nodes) || group_at(t) >= 0; }
static int chars_ok(const char *s, const char *extra)
{
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) if (!isalnum(*c) && !strchr(extra, *c)) return 0;
    return 1;
}
static int cidr_ok(const char *s, int fam)
{
    char a[64], *sl;
    unsigned char b[16];
    int bits;
    if (strlen(s) >= sizeof a) return 0;
    strcpy(a, s);
    if (!(sl = strchr(a, '/'))) return 0;
    *sl = 0;
    bits = atoi(sl + 1);
    if (!sl[1] || strspn(sl + 1, "0123456789") != strlen(sl + 1) || bits < 0 || bits > (fam == AF_INET ? 32 : 128)) return 0;
    return inet_pton(fam, a, b) == 1;
}
static int logic_ok(const char *s)              /* ((DOMAIN,x),(NETWORK,UDP)) */
{
    int d = 0;
    size_t n = strlen(s);
    if (n < 6 || s[0] != '(' || s[n - 1] != ')') return 0;
    for (const char *c = s; *c; c++) {
        if (*c == '(') d++;
        else if (*c == ')' && --d < 0) return 0;
        else if ((unsigned char)*c < 0x20 || *c == '"' || *c == '\\') return 0;
    }
    return d == 0;
}
static const char *value_why(const char *type, const char *v)       /* NULL: fine */
{
    if (!strcmp(type, "FINAL")) return NULL;
    if (!v[0]) return "内容未填写";
    if (strlen(v) > 230) return "内容过长";
    if (!strcmp(type, "AND") || !strcmp(type, "OR") || !strcmp(type, "NOT")) return logic_ok(v) ? NULL : "组合条件格式：((条件1),(条件2))";
    if (strchr(v, ',')) return "内容不能包含逗号";
    if (!strncmp(type, "DOMAIN", 6) && strcmp(type, "DOMAIN-REGEX")) return chars_ok(v, ".-_*+?") ? NULL : "网址包含不支持的字符";
    if (!strcmp(type, "DOMAIN-REGEX")) { for (const unsigned char *c = (const unsigned char *)v; *c; c++) if (*c < 0x20 || *c == '"') return "正则包含不支持的字符"; return NULL; }
    if (!strcmp(type, "GEOSITE") || !strcmp(type, "GEOIP")) return chars_ok(v, "-_!@.") ? NULL : "名称仅支持字母、数字和 - _ ! @";
    if (!strcmp(type, "IP-CIDR") || !strcmp(type, "SRC-IP-CIDR")) return cidr_ok(v, AF_INET) ? NULL : "格式须为 1.2.3.0/24";
    if (!strcmp(type, "IP-CIDR6")) return cidr_ok(v, AF_INET6) ? NULL : "格式须为 2001:db8::/32";
    if (!strcmp(type, "DST-PORT") || !strcmp(type, "SRC-PORT")) return strspn(v, "0123456789-/") == strlen(v) && isdigit((unsigned char)v[0]) ? NULL : "端口格式：443、3478-3481 或 80/443";
    if (!strcmp(type, "NETWORK")) return !strcasecmp(v, "tcp") || !strcasecmp(v, "udp") ? NULL : "仅支持 TCP 或 UDP";
    if (!strcmp(type, "DEVICE")) return strlen(v) == 17 && strspn(v, "0123456789abcdefABCDEF:") == 17 ? NULL : "设备须填写 MAC 地址";
    if (!strcmp(type, "RULE-SET")) return builtin_files(v) || set_at(v) >= 0 ? NULL : "规则集不存在";
    return "不支持此规则类型";
}
static int refers(const char *name)             /* a rule or group goes to it */
{
    for (int i = 0; i < R.nrule; i++) if (!strcmp(R.rule[i].to, name)) return 1;
    for (int g = 0; g < R.ngroup; g++) for (int k = 0; k < R.group[g].nuse; k++) if (!strcmp(R.group[g].use[k], name)) return 1;
    return 0;
}
static int loops(int g, int depth)              /* a group that leads back to itself */
{
    if (depth > GROUPS) return 1;
    for (int k = 0; k < W->group[g].nuse; k++) { int h = group_at(W->group[g].use[k]); if (h >= 0 && loops(h, depth + 1)) return 1; }
    return 0;
}
static int final_at(void) { for (int i = 0; i < W->nrule; i++) if (!strcmp(W->rule[i].type, "FINAL")) return i; return -1; }
static void keep_final_last(void)
{
    int f = final_at();
    if (f < 0) {
        if (W->nrule == RULES) W->nrule--;
        memset(&W->rule[W->nrule], 0, sizeof W->rule[0]);
        strcpy(W->rule[W->nrule].type, "FINAL"); strcpy(W->rule[W->nrule].to, "DIRECT"); W->nrule++;
    } else if (f != W->nrule - 1) {
        rule_t t = W->rule[f];
        memmove(&W->rule[f], &W->rule[f + 1], sizeof W->rule[0] * (size_t)(W->nrule - f - 1));
        W->rule[W->nrule - 1] = t;
    }
    W->rule[W->nrule - 1].off = 0;
}

/* ------------------------------------------------ on disk */

static void save(void)                  /* rmu held */
{
    cJSON *o = cJSON_CreateObject(), *a, *q, *u;
    char tmp[270], *b;
    int fd;
    cJSON_AddBoolToObject(o, "on", R.on);
    cJSON_AddBoolToObject(o, "made", R.made);
    a = cJSON_AddArrayToObject(o, "via");
    for (int i = 0; i < R.nvia; i++) cJSON_AddItemToArray(a, cJSON_CreateString(R.via[i]));
    a = cJSON_AddArrayToObject(o, "groups");
    for (int g = 0; g < R.ngroup; g++) {
        group_t *x = &R.group[g];
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "name", x->name); put_s(q, "type", x->type); put_s(q, "nodes", x->nodes); cJSON_AddBoolToObject(q, "stop", x->stop);
        if (x->pick[0]) put_s(q, "pick", x->pick);
        u = cJSON_AddArrayToObject(q, "use");
        for (int k = 0; k < x->nuse; k++) cJSON_AddItemToArray(u, cJSON_CreateString(x->use[k]));
    }
    a = cJSON_AddArrayToObject(o, "sets");
    for (int i = 0; i < R.nset; i++) {
        set_t *s = &R.set[i];
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "name", s->name); put_s(q, "url", s->url); put_s(q, "behavior", s->behavior); put_s(q, "format", s->format); cJSON_AddNumberToObject(q, "every", s->every);
    }
    a = cJSON_AddArrayToObject(o, "rules");
    for (int i = 0; i < R.nrule; i++) {
        rule_t *r = &R.rule[i];
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "type", r->type); if (r->value[0]) put_s(q, "value", r->value); put_s(q, "to", r->to);
        if (r->opt[0]) put_s(q, "opt", r->opt);
        if (r->off) cJSON_AddBoolToObject(q, "off", 1);
    }
    b = cJSON_Print(o);
    cJSON_Delete(o);
    snprintf(tmp, sizeof tmp, "%s.new", g_path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) { size_t n = b ? strlen(b) : 0; int ok = n && write(fd, b, n) == (ssize_t)n && !fsync(fd); close(fd); if (!ok || rename(tmp, g_path)) unlink(tmp); }
    free(b);
}
static int take_group(group_t *x, cJSON *q, const char **why)       /* from JSON; names checked later */
{
    cJSON *u;
    memset(x, 0, sizeof *x);
    if (!name_ok(s_of(q, "name"))) { *why = "策略组名称不能为空、不能包含逗号，不能与 SIM 卡、DIRECT、REJECT 重名"; return -1; }
    cp(x->name, sizeof x->name, s_of(q, "name"));
    cp(x->type, sizeof x->type, s_of(q, "type")[0] ? s_of(q, "type") : "select");
    if (!in(x->type, GTYPE)) { *why = "策略组类型不存在"; return -1; }
    if (strlen(s_of(q, "nodes")) >= sizeof x->nodes || strpbrk(s_of(q, "nodes"), "\n\r\"")) { *why = "节点筛选格式无效"; return -1; }
    cp(x->nodes, sizeof x->nodes, s_of(q, "nodes"));
    x->stop = cJSON_IsTrue(cJSON_GetObjectItem(q, "stop"));
    if (!strcmp(x->type, "select") && strlen(s_of(q, "pick")) < sizeof x->pick) cp(x->pick, sizeof x->pick, s_of(q, "pick"));
    cJSON_ArrayForEach(u, cJSON_GetObjectItem(q, "use")) {
        if (!cJSON_IsString(u) || strlen(u->valuestring) >= sizeof x->use[0]) { *why = "成员格式无效"; return -1; }
        if (x->nuse == USE) { *why = "每个策略组最多 12 个成员"; return -1; }
        for (int k = 0; k < x->nuse; k++) if (!strcmp(x->use[k], u->valuestring)) goto dup;
        cp(x->use[x->nuse++], sizeof x->use[0], u->valuestring);
    dup:;
    }
    return 0;
}
static int take_set(set_t *s, cJSON *q, const char **why)
{
    const char *url = s_of(q, "url"), *b = s_of(q, "behavior"), *f = s_of(q, "format");
    int every = js_int(cJSON_GetObjectItem(q, "every"));
    memset(s, 0, sizeof *s);
    if (!name_ok(s_of(q, "name")) || builtin_files(s_of(q, "name"))) { *why = "规则集名称不能为空、不能包含逗号，不能与内置规则集重名"; return -1; }
    if ((strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) || strlen(url) >= sizeof s->url || strpbrk(url, " \n\r\"'\\")) { *why = "规则集网址须以 http:// 或 https:// 开头"; return -1; }
    cp(s->name, sizeof s->name, s_of(q, "name")); cp(s->url, sizeof s->url, url);
    if (!f[0]) f = strstr(url, ".mrs") ? "mrs" : strstr(url, ".yaml") || strstr(url, ".yml") ? "yaml" : "text";
    if (strcmp(f, "mrs") && strcmp(f, "yaml") && strcmp(f, "text")) { *why = "格式仅支持 mrs、yaml 或 text"; return -1; }
    if (!b[0]) b = !strcmp(f, "mrs") ? (strstr(url, "geoip") || strstr(url, "ipcidr") ? "ipcidr" : "domain") : "classical";
    if (strcmp(b, "domain") && strcmp(b, "ipcidr") && strcmp(b, "classical")) { *why = "类型仅支持 domain、ipcidr 或 classical"; return -1; }
    if (!strcmp(f, "mrs") && !strcmp(b, "classical")) { *why = "mrs 格式仅支持 domain 或 ipcidr"; return -1; }
    cp(s->format, sizeof s->format, f); cp(s->behavior, sizeof s->behavior, b);
    s->every = every >= 3600 && every <= 30 * 86400 ? every : 86400;
    return 0;
}
static int take_rule(rule_t *r, cJSON *q, int nodes, const char **why)
{
    const char *t = s_of(q, "type"), *v = s_of(q, "value"), *to = s_of(q, "to"), *opt = s_of(q, "opt");
    char up[16];
    memset(r, 0, sizeof *r);
    cp(up, sizeof up, t);
    for (char *c = up; *c; c++) *c = (char)toupper((unsigned char)*c);
    if (!in(up, TYPES)) { *why = "不支持此规则类型"; return -1; }
    if ((*why = value_why(up, v))) return -1;
    if (!to_ok(to, nodes)) { *why = "策略或策略组不存在"; return -1; }
    if (opt[0] && strcmp(opt, "no-resolve")) { *why = "选项仅支持 no-resolve"; return -1; }
    cp(r->type, sizeof r->type, up); cp(r->value, sizeof r->value, !strcmp(up, "FINAL") ? "" : v); cp(r->to, sizeof r->to, to); cp(r->opt, sizeof r->opt, opt);
    if (!strcmp(up, "NETWORK")) for (char *c = r->value; *c; c++) *c = (char)toupper((unsigned char)*c);
    if (!strcmp(up, "DEVICE")) for (char *c = r->value; *c; c++) *c = (char)tolower((unsigned char)*c);
    r->off = cJSON_IsTrue(cJSON_GetObjectItem(q, "off"));
    return 0;
}

void rp_load(const char *dir)
{
    FILE *f;
    char *b = NULL;
    long n = 0;
    cJSON *o, *q;
    const char *why;
    snprintf(g_path, sizeof g_path, "%s/rules.json", dir);
    pthread_mutex_lock(&rmu);
    memset(&R, 0, sizeof R);
    if ((f = fopen(g_path, "re"))) {
        if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n < 1 << 20 && (b = malloc((size_t)n + 1))) { rewind(f); n = (long)fread(b, 1, (size_t)n, f); b[n] = 0; }
        fclose(f);
    }
    o = b ? cJSON_Parse(b) : NULL;
    free(b);
    if (o) {
        R.on = cJSON_IsTrue(cJSON_GetObjectItem(o, "on"));
        R.made = cJSON_IsTrue(cJSON_GetObjectItem(o, "made"));
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "via")) if (cJSON_IsString(q) && card_of(q->valuestring) >= 0 && R.nvia < 3) cp(R.via[R.nvia++], 8, q->valuestring);
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "sets")) if (R.nset < SETS && !take_set(&R.set[R.nset], q, &why)) R.nset++;
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "groups")) if (R.ngroup < GROUPS && !take_group(&R.group[R.ngroup], q, &why)) R.ngroup++;
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(o, "rules")) if (R.nrule < RULES && !take_rule(&R.rule[R.nrule], q, 1, &why)) R.nrule++;
        cJSON_Delete(o);
    }
    if (R.made) keep_final_last();
    pthread_mutex_unlock(&rmu);
}
int rp_on(void) { int v; pthread_mutex_lock(&rmu); v = R.on; pthread_mutex_unlock(&rmu); return v; }
void rp_strict(int on) { pthread_mutex_lock(&rmu); g_strict = on; pthread_mutex_unlock(&rmu); }
int rp_empty(void) { int v; pthread_mutex_lock(&rmu); v = !R.made; pthread_mutex_unlock(&rmu); return v; }
void rp_cards(int used[3])
{
    pthread_mutex_lock(&rmu);
    if (R.on) {
        for (int i = 0; i < R.nrule; i++) if (!R.rule[i].off && card_of(R.rule[i].to) >= 0) used[card_of(R.rule[i].to)] = 1;
        for (int g = 0; g < R.ngroup; g++) for (int k = 0; k < R.group[g].nuse; k++) if (card_of(R.group[g].use[k]) >= 0) used[card_of(R.group[g].use[k])] = 1;
    }
    pthread_mutex_unlock(&rmu);
}
int rp_via(char out[3][8])
{
    int n;
    pthread_mutex_lock(&rmu);
    n = R.nvia;
    for (int i = 0; i < n; i++) cp(out[i], 8, R.via[i]);
    pthread_mutex_unlock(&rmu);
    return n;
}

/* ------------------------------------------------ for mihomo */

static const char *way(const char *t, const rp_ctx_t *x, int keep_, char *o, size_t cap)  /* the name in mihomo's settings; "" not there now. keep_: also while it is down, it refuses then */
{
    int l = card_of(t);
    o[0] = 0;
    if (l >= 0) { if (x->up[l] || keep_) snprintf(o, cap, "走%s", CARDS[l]); }
    else if (!strcmp(t, NODES)) { if (x->nodes || keep_) snprintf(o, cap, "%s", NODES); }
    else snprintf(o, cap, "%s", t);
    return o;
}
static void lower(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }
static void add_rule(cJSON *rules, int ours, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void add_rule(cJSON *rules, int ours, const char *fmt, ...)
{
    char line[400];
    va_list ap;
    int at = cJSON_GetArraySize(rules);
    va_start(ap, fmt); vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    cJSON_AddItemToArray(rules, cJSON_CreateString(line));
    if (at < MAP) { g_map[at] = (short)ours; if (at + 1 > g_nmap) g_nmap = at + 1; }
}
static void lists_of(cJSON *rp, const char *files, const char *via, char names[][64], int *n, int cap)     /* the shipped files behind a name */
{
    char f[400], *sv = NULL;
    *n = 0;
    cp(f, sizeof f, files);
    for (char *w = strtok_r(f, " ", &sv); w && *n < cap; w = strtok_r(NULL, " ", &sv)) {
        char what[120];
        what_of(w, what, sizeof what);
        snprintf(names[*n], 64, "b-%.58s", w);
        rp_list(rp, names[*n], w, strstr(w, "geoip") ? "ipcidr" : "domain", what, via);
        (*n)++;
    }
}
static const char *chosen(const group_t *g);
static void way_in(int k, char w[8], char *text, size_t cap, group_t **at);
static int kind_rule(int k);
void rp_emit(const rp_ctx_t *x, cJSON *dns, cJSON *groups, cJSON *providers, cJSON *rules)
{
    char fin[40] = "DIRECT", cnto[40] = "", via[40], t[48], ai[40] = "";
    int cn = 0, only[GROUPS] = { 0 }, strict;
    pthread_mutex_lock(&rmu);
    strict = g_strict;
    for (int k = K_AI; k <= K_INTL; k++) {      /* the three that the page sets */
        char w[8], tx[64];
        group_t *at;
        way_in(k, w, tx, sizeof tx, &at);
        if (strict && at && (card_of(w) >= 0 || !strcmp(w, "proxy"))) only[at - R.group] = 1;
        if (k == K_AI && w[0] && strcmp(w, "block")) cp(ai, sizeof ai, way(R.rule[kind_rule(k)].to, x, strict, t, sizeof t));
    }
    for (int i = 0; i < R.nrule; i++) { R.rule[i].base += R.rule[i].raw - R.rule[i].zero; R.rule[i].raw = R.rule[i].zero = 0; }    /* mihomo counts anew */
    g_nmap = 0;
    for (int i = 0; i < cJSON_GetArraySize(rules) && i < MAP; i++) g_map[g_nmap++] = -1;
    {   /* where abroad goes: the lists come by there too */
        int f = final_at();
        if (f >= 0 && way(R.rule[f].to, x, strict, t, sizeof t)[0]) cp(fin, sizeof fin, t);
        cp(via, sizeof via, strcmp(fin, "REJECT") ? fin : "DIRECT");
    }
    for (int g = 0; g < R.ngroup; g++) {
        group_t *G = &R.group[g];
        cJSON *q = cJSON_CreateObject(), *p = cJSON_AddArrayToObject(q, "proxies");
        int n = 0, one = only[g], keep_ = strict && (one || !strcmp(G->type, "select"));
        cJSON_AddItemToArray(groups, q);
        put_s(q, "name", G->name); put_s(q, "type", G->type);
        for (int k = 0; k < G->nuse; k++) if ((!one || !strcmp(G->use[k], chosen(G))) && way(G->use[k], x, keep_, t, sizeof t)[0]) { cJSON_AddItemToArray(p, cJSON_CreateString(t)); n++; }
        if (G->nodes[0] && x->nodes && x->use && !one) {
            cJSON_AddItemToObject(q, "use", cJSON_Duplicate(x->use, 1));
            if (strcmp(G->nodes, "*")) put_s(q, "filter", G->nodes);
            n++;
        }
        if (!n) cJSON_AddItemToArray(p, cJSON_CreateString(G->stop || strict ? "REJECT" : "DIRECT"));    /* nothing of it connected now */
        if (strcmp(G->type, "select")) {
            put_s(q, "url", x->probe); cJSON_AddNumberToObject(q, "interval", 120); cJSON_AddBoolToObject(q, "lazy", 0);
            if (!strcmp(G->type, "url-test")) cJSON_AddNumberToObject(q, "tolerance", 50);
            if (!strcmp(G->type, "load-balance")) put_s(q, "strategy", "consistent-hashing");
        }
    }
    for (int i = 0; i < R.nrule; i++) {
        rule_t *r = &R.rule[i];
        char to[48], v[240], names[8][64], nr[16] = "";
        int n = 0;
        const char *files;
        if (r->off || !strcmp(r->type, "FINAL") || !way(r->to, x, strict, to, sizeof to)[0]) continue;      /* the card is not connected: the next rule decides */
        if (r->opt[0]) snprintf(nr, sizeof nr, ",%s", r->opt);
        if (!strcmp(r->type, "RULE-SET")) {
            int s = set_at(r->value);
            if ((files = builtin_files(r->value))) {
                lists_of(providers, files, via, names, &n, 8);
                if (!strcmp(r->value, CN_LIST) && !cn) { cn = 1; cp(cnto, sizeof cnto, to); }
            } else if (s >= 0) {
                set_t *S = &R.set[s];
                cJSON *q;
                char file[40], rel[60];
                snprintf(names[0], 64, "set-%s", S->name); n = 1;
                set_file(S, file, sizeof file); snprintf(rel, sizeof rel, "./rules/%s", file);
                if (!cJSON_GetObjectItem(providers, names[0])) {
                    q = cJSON_AddObjectToObject(providers, names[0]);
                    put_s(q, "type", "http"); put_s(q, "url", S->url); put_s(q, "path", rel); put_s(q, "behavior", S->behavior); put_s(q, "format", S->format);
                    cJSON_AddNumberToObject(q, "interval", S->every); put_s(q, "proxy", via);
                }
            }
            for (int k = 0; k < n; k++) add_rule(rules, i, "RULE-SET,%s,%s%s", names[k], to, nr);
        } else if (!strcmp(r->type, "GEOSITE") || !strcmp(r->type, "GEOIP")) {
            int site = !strcmp(r->type, "GEOSITE");
            char file[96], what[120], name[96], enc[96] = "";
            cp(v, sizeof v, r->value); lower(v);
            for (char *c = v; *c && strlen(enc) + 4 < sizeof enc; c++) { if (*c == '!') strcat(enc, "%21"); else { size_t e = strlen(enc); enc[e] = *c; enc[e + 1] = 0; } }
            snprintf(file, sizeof file, "%s-%.60s.mrs", site ? "geosite" : "geoip", v);
            snprintf(what, sizeof what, "%s/%.60s.mrs", site ? "geosite" : "geoip", enc);
            snprintf(name, sizeof name, "b-%s", file);
            rp_list(providers, name, file, site ? "domain" : "ipcidr", what, via);
            add_rule(rules, i, "RULE-SET,%s,%s%s", name, to, nr);
            if (site && !strcmp(v, "cn") && !cn) { cn = 1; cp(cnto, sizeof cnto, to); }
        } else if (!strcmp(r->type, "DEVICE")) {
            char ip[16];
            if (x->leased && x->leased(r->value, ip)) add_rule(rules, i, "SRC-IP-CIDR,%s/32,%s", ip, to);
        } else if (!strcmp(r->type, "AND") || !strcmp(r->type, "OR") || !strcmp(r->type, "NOT")) add_rule(rules, i, "%s,%s,%s", r->type, r->value, to);
        else add_rule(rules, i, "%s,%s,%s%s", r->type, r->value, to, nr);
    }
    add_rule(rules, final_at(), "MATCH,%s", fin);
    if (strcmp(fin, "DIRECT") && x->nodes) add_rule(rules, -1, "MATCH,REJECT");     /* a node without UDP is passed over: not out in the open then */
    if (strcmp(fin, "DIRECT") && strcmp(fin, "REJECT")) {         /* abroad's names looked up from where abroad goes, so the answers suit that country */
        char a1[80], a2[80];
        snprintf(a1, sizeof a1, "https://1.1.1.1/dns-query#%s", fin); snprintf(a2, sizeof a2, "https://8.8.8.8/dns-query#%s", fin);
        cJSON_AddItemToObject(dns, "nameserver", cJSON_CreateStringArray((const char *const[]){ a1, a2 }, 2));
    } else cJSON_AddItemToObject(dns, "nameserver", cJSON_CreateStringArray((const char *const[]){ "https://dns.alidns.com/dns-query", "https://1.1.1.1/dns-query" }, 2));
    cJSON *np = NULL;
    if (ai[0] && strcmp(ai, "DIRECT") && strcmp(ai, "REJECT")) {        /* AI's from where AI goes, ahead of China's: the first that fits counts */
        char a1[80], a2[80];
        snprintf(a1, sizeof a1, "https://1.1.1.1/dns-query#%s", ai); snprintf(a2, sizeof a2, "https://8.8.8.8/dns-query#%s", ai);
        np = cJSON_AddObjectToObject(dns, "nameserver-policy");
        cJSON_AddItemToObject(np, "rule-set:b-app-category-ai-cn.mrs", cJSON_CreateStringArray((const char *const[]){ a1, a2 }, 2));
    }
    if (cn && strcmp(cnto, "REJECT")) {                         /* China's from where China goes: the nearby servers */
        char a1[80], a2[80];
        if (!np) np = cJSON_AddObjectToObject(dns, "nameserver-policy");
        if (strcmp(cnto, "DIRECT")) { snprintf(a1, sizeof a1, "https://dns.alidns.com/dns-query#%s", cnto); snprintf(a2, sizeof a2, "223.5.5.5#%s", cnto); }
        else { snprintf(a1, sizeof a1, "https://dns.alidns.com/dns-query"); snprintf(a2, sizeof a2, "223.5.5.5"); }
        cJSON_AddItemToObject(np, "rule-set:b-geosite-cn.mrs", cJSON_CreateStringArray((const char *const[]){ a1, a2 }, 2));
    }
    dirty = 0;
    pthread_mutex_unlock(&rmu);
}

/* ------------------------------------------------ hit counts */

static long hits(const rule_t *r) { return r->base + r->raw - r->zero; }
void rp_hits(cJSON *rules)
{
    long sum[RULES] = { 0 };
    cJSON *q;
    time_t now = time(NULL);
    struct tm m;
    int d, n = 0;
    localtime_r(&now, &m);
    d = m.tm_year * 400 + m.tm_yday;
    pthread_mutex_lock(&rmu);
    for (int i = 0; i < g_nkey; i++) free(g_key[i]);
    g_nkey = 0;
    cJSON_ArrayForEach(q, rules) {
        int at = js_int(cJSON_GetObjectItem(q, "index"));
        char k[300];
        if (at < 0 || at >= MAP) continue;
        if (s_of(q, "payload")[0]) snprintf(k, sizeof k, "%s(%s)", s_of(q, "type"), s_of(q, "payload")); else snprintf(k, sizeof k, "%s", s_of(q, "type"));
        while (g_nkey <= at && g_nkey < MAP) g_key[g_nkey++] = NULL;
        free(g_key[at]); g_key[at] = strdup(k);
        if (!dirty && at < g_nmap && g_map[at] >= 0 && g_map[at] < R.nrule) sum[g_map[at]] += (long)cJSON_GetNumberValue(cJSON_GetObjectItem(cJSON_GetObjectItem(q, "extra"), "hitCount"));
        n++;
    }
    if (!dirty && n) for (int i = 0; i < R.nrule; i++) R.rule[i].raw = sum[i];
    if (d != day) {                     /* a new day: counted from now */
        if (day) for (int i = 0; i < R.nrule; i++) { R.rule[i].base = 0; R.rule[i].zero = R.rule[i].raw; }
        day = d;
    }
    pthread_mutex_unlock(&rmu);
}
/* What kind of condition it is, in words */
const char *rp_type_name(const char *t)
{
    static const char *const T[][2] = { { "DOMAIN", "网址" }, { "DOMAIN-SUFFIX", "后缀" }, { "DOMAIN-KEYWORD", "关键词" }, { "DOMAIN-WILDCARD", "通配" }, { "DOMAIN-REGEX", "正则" }, { "GEOSITE", "分类" },
                                        { "IP-CIDR", "IP" }, { "IP-CIDR6", "IPv6" }, { "GEOIP", "国家" }, { "SRC-IP-CIDR", "来源" }, { "DEVICE", "设备" }, { "DST-PORT", "端口" },
                                        { "SRC-PORT", "来源端口" }, { "NETWORK", "协议" }, { "RULE-SET", "规则集" } };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(t, T[i][0])) return T[i][1];
    return t;
}
int rp_rule_of(const char *key, char *text, size_t cap)
{
    int at = -1;
    text[0] = 0;
    pthread_mutex_lock(&rmu);
    for (int i = 0; i < g_nkey; i++) if (g_key[i] && !strcmp(g_key[i], key)) { at = i; break; }
    at = at >= 0 && at < g_nmap && !dirty ? g_map[at] : -1;
    if (at >= 0 && at < R.nrule) {
        rule_t *r = &R.rule[at];
        if (!strcmp(r->type, "FINAL")) snprintf(text, cap, "FINAL");
        else snprintf(text, cap, "%s %s", rp_type_name(r->type), r->value);
    } else at = -1;
    pthread_mutex_unlock(&rmu);
    return at;
}

/* ------------------------------------------------ edits */

static int batch;                       /* several edits that count as one: undone together */
static void keep(void) { if (!batch) U = R; have_undo = 1; dirty = 1; }
void rp_batch(int on) { pthread_mutex_lock(&rmu); if (on) keep(); batch = on; pthread_mutex_unlock(&rmu); }
void rp_undo(void) { pthread_mutex_lock(&rmu); if (have_undo) { R = U; have_undo = 0; save(); dirty = 1; } pthread_mutex_unlock(&rmu); }
static void rename_refs(const char *was, const char *now)
{
    for (int i = 0; i < R.nrule; i++) if (!strcmp(R.rule[i].to, was)) cp(R.rule[i].to, sizeof R.rule[0].to, now);
    for (int g = 0; g < R.ngroup; g++) for (int k = 0; k < R.group[g].nuse; k++) if (!strcmp(R.group[g].use[k], was)) cp(R.group[g].use[k], sizeof R.group[0].use[0], now);
}
static int members_ok(const group_t *x, int self, int nodes, const char **why)
{
    for (int k = 0; k < x->nuse; k++) {
        const char *m = x->use[k];
        int h = group_at(m);
        if (!strcmp(m, x->name) || (h >= 0 && h == self)) { *why = "策略组不能包含自身"; return -1; }
        if (strcmp(m, "DIRECT") && strcmp(m, "REJECT") && card_of(m) < 0 && strcmp(m, NODES) && h < 0) { *why = "包含无法识别的成员"; return -1; }
        if (!strcmp(m, NODES) && !nodes) { *why = "暂无代理节点，无法选择“节点”"; return -1; }
    }
    if (!x->nuse && !x->nodes[0]) { *why = "至少选择一个成员"; return -1; }
    return 0;
}

int rp_edit(const char *what, cJSON *b, int nodes, const char **why)
{
    int rc = 0;
    pthread_mutex_lock(&rmu);
    if (!strcmp(what, "on")) {
        if (!R.made && cJSON_IsTrue(cJSON_GetObjectItem(b, "on"))) { *why = "暂无规则"; rc = 409; }
        else { keep(); R.on = cJSON_IsTrue(cJSON_GetObjectItem(b, "on")); }
    } else if (!R.made && strcmp(what, "via")) { *why = "请先打开按目的地分流"; rc = 409; }     /* the nodes' card counts without any rule */
    else if (!strcmp(what, "rule")) {
        cJSON *i = cJSON_GetObjectItem(b, "index");
        int k = cJSON_IsNumber(i) ? i->valueint : -1, f = final_at();
        rule_t r;
        if (k >= R.nrule || k < -1) { *why = "规则不存在"; rc = 404; }
        else if (cJSON_IsTrue(cJSON_GetObjectItem(b, "del"))) {
            if (k < 0 || k == f) { *why = "“其余流量”无法删除，仅可更改出口"; rc = 409; }
            else { keep(); memmove(&R.rule[k], &R.rule[k + 1], sizeof R.rule[0] * (size_t)(R.nrule - k - 1)); R.nrule--; }
        } else if (cJSON_IsNumber(cJSON_GetObjectItem(b, "move"))) {
            int d = cJSON_GetObjectItem(b, "move")->valueint, j = k + (d < 0 ? -1 : 1);
            if (k < 0 || k == f || j < 0 || j >= f) { *why = "已到边界"; rc = 409; }
            else { rule_t t = R.rule[k]; keep(); R.rule[k] = R.rule[j]; R.rule[j] = t; }
        } else if (cJSON_IsBool(cJSON_GetObjectItem(b, "off")) && k >= 0) {
            if (k == f) { *why = "“其余流量”无法停用"; rc = 409; }
            else { keep(); R.rule[k].off = cJSON_IsTrue(cJSON_GetObjectItem(b, "off")); }
        } else if (take_rule(&r, cJSON_GetObjectItem(b, "rule"), nodes, why)) rc = 400;
        else if (k < 0 && !strcmp(r.type, "FINAL")) { *why = "已存在“其余流量”规则，请直接更改"; rc = 409; }
        else if (k >= 0 && (k == f) != !strcmp(r.type, "FINAL")) { *why = "“其余流量”仅可更改出口"; rc = 409; }
        else if (k < 0 && R.nrule == RULES) { *why = "最多 400 条规则，更多规则请使用规则集"; rc = 409; }
        else {
            keep();
            if (k >= 0) { r.base = R.rule[k].base; r.raw = R.rule[k].raw; r.zero = R.rule[k].zero; R.rule[k] = r; }
            else {
                cJSON *a = cJSON_GetObjectItem(b, "at");
                int at = cJSON_IsNumber(a) && a->valueint >= 0 && a->valueint < f ? a->valueint : f;   /* new ones: just above FINAL, or where asked */
                memmove(&R.rule[at + 1], &R.rule[at], sizeof R.rule[0] * (size_t)(R.nrule - at));
                R.rule[at] = r; R.nrule++;
            }
        }
    } else if (!strcmp(what, "group")) {
        const char *was = s_of(b, "name");
        int g = was[0] ? group_at(was) : -1;
        group_t x;
        if (was[0] && g < 0) { *why = "策略组不存在"; rc = 404; }
        else if (cJSON_IsTrue(cJSON_GetObjectItem(b, "del"))) {
            if (g < 0) { *why = "策略组不存在"; rc = 404; }
            else if (refers(was)) { *why = "仍被规则或策略组引用，请先更改"; rc = 409; }
            else { keep(); memmove(&R.group[g], &R.group[g + 1], sizeof R.group[0] * (size_t)(R.ngroup - g - 1)); R.ngroup--; }
        } else if (take_group(&x, cJSON_GetObjectItem(b, "group"), why)) rc = 400;
        else if (group_at(x.name) >= 0 && group_at(x.name) != g) { *why = "策略组名称已存在"; rc = 409; }
        else if (set_at(x.name) >= 0) { *why = "与规则集重名"; rc = 409; }
        else if (g < 0 && R.ngroup == GROUPS) { *why = "最多 20 个策略组"; rc = 409; }
        else if (members_ok(&x, g, nodes, why)) rc = 400;
        else {
            keep();
            if (g < 0) R.group[g = R.ngroup++] = x;
            else {
                char old[32];
                int has = !strcmp(x.type, "select") && x.nodes[0];
                cp(old, sizeof old, R.group[g].name);
                for (int k = 0; k < x.nuse && !has; k++) has = !strcmp(x.use[k], R.group[g].pick);
                if (has && !strcmp(x.type, "select") && !x.pick[0]) cp(x.pick, sizeof x.pick, R.group[g].pick);     /* still there: still chosen */
                R.group[g] = x; if (strcmp(old, x.name)) rename_refs(old, x.name); }
            if (loops(g, 0)) { R = U; have_undo = 0; *why = "策略组循环引用"; rc = 409; }
        }
    } else if (!strcmp(what, "set")) {
        const char *was = s_of(b, "name");
        int s = was[0] ? set_at(was) : -1;
        set_t x;
        if (was[0] && s < 0) { *why = "规则集不存在"; rc = 404; }
        else if (cJSON_IsTrue(cJSON_GetObjectItem(b, "del"))) {
            int used = 0;
            for (int i = 0; i < R.nrule; i++) used |= !strcmp(R.rule[i].type, "RULE-SET") && !strcmp(R.rule[i].value, was);
            if (used) { *why = "仍被规则引用，请先删除规则"; rc = 409; }
            else { keep(); memmove(&R.set[s], &R.set[s + 1], sizeof R.set[0] * (size_t)(R.nset - s - 1)); R.nset--; }
        } else if (take_set(&x, cJSON_GetObjectItem(b, "set"), why)) rc = 400;
        else if (set_at(x.name) >= 0 && set_at(x.name) != s) { *why = "规则集名称已存在"; rc = 409; }
        else if (group_at(x.name) >= 0) { *why = "与策略组重名"; rc = 409; }
        else if (s < 0 && R.nset == SETS) { *why = "最多 30 个规则集"; rc = 409; }
        else {
            keep();
            if (s < 0) R.set[R.nset++] = x;
            else {
                char old[32];
                cp(old, sizeof old, R.set[s].name); R.set[s] = x;
                for (int i = 0; i < R.nrule; i++) if (!strcmp(R.rule[i].type, "RULE-SET") && !strcmp(R.rule[i].value, old)) cp(R.rule[i].value, sizeof R.rule[0].value, x.name);
            }
        }
    } else if (!strcmp(what, "via")) {
        cJSON *q;
        char v[3][8] = { { 0 } };
        int n = 0;
        cJSON_ArrayForEach(q, cJSON_GetObjectItem(b, "via")) {
            if (!cJSON_IsString(q) || card_of(q->valuestring) < 0 || n == 3) { *why = "仅支持选择 SIM 卡"; rc = 400; break; }
            for (int i = 0; i < n; i++) if (!strcmp(v[i], q->valuestring)) { *why = "SIM 卡重复"; rc = 400; }
            cp(v[n++], 8, q->valuestring);
        }
        if (!rc) { keep(); R.nvia = n; memcpy(R.via, v, sizeof v); }
    } else { *why = "不支持此功能"; rc = 404; }
    if (!rc) save();
    pthread_mutex_unlock(&rmu);
    return rc;
}

/* ------------------------------------------------ by where it goes: 国外, AI, 国内, a kind of app */

/* A way is "" (the usual way; for AI and the kinds of apps: with 国内 and 国外), 5G 4G1 4G2, proxy, block. 国内, 国外 and AI
 * each have a group; as made here, 国外 falls back to the nodes, China's card and the usual way, and AI stops when its card
 * is down. Groups the user has made different keep what was changed: only the choice in them moves. */
static const char *const GNAME[3] = { "AI", "国内", "国外" };       /* K_AI, K_CN, K_INTL */
static const char *word_of(const char *way) { return !strcmp(way, "proxy") ? NODES : !strcmp(way, "block") ? "REJECT" : card_of(way) >= 0 ? way : "DIRECT"; }
static void use_add(group_t *g, const char *m) { for (int k = 0; k < g->nuse; k++) if (!strcmp(g->use[k], m)) return; if (g->nuse < USE) cp(g->use[g->nuse++], 32, m); }
static void fill(group_t *g, int k, const char w[3][8], const char *intl_group, int nodes)     /* w: AI, 国内, 国外 */
{
    const char *me = word_of(w[k - K_AI]), *cn = word_of(w[1]);
    g->nuse = g->stop = 0; g->nodes[0] = g->pick[0] = 0;
    cp(g->type, sizeof g->type, "select");
    if (k == K_AI) {
        if (!w[0][0]) me = intl_group;
        g->stop = card_of(w[0]) >= 0 || !strcmp(w[0], "proxy");
        use_add(g, me);
    } else {
        use_add(g, me);
        if (k == K_INTL && card_of(me) >= 0) {      /* by the nodes it is them alone: a bad node must not send it out in the open */
            cp(g->type, sizeof g->type, "fallback");
            if (nodes) use_add(g, NODES);
            if (card_of(cn) >= 0) use_add(g, cn);
        }
        if (strcmp(me, "REJECT")) use_add(g, "DIRECT");
    }
    if (!strcmp(g->type, "select")) cp(g->pick, sizeof g->pick, g->use[0]);
}
static int same_group(const group_t *a, const group_t *b)       /* as made: the nodes may have come later */
{
    int i = 0, j = 0;
    if (strcmp(a->type, b->type) || a->stop != b->stop || a->nodes[0] || b->nodes[0]) return 0;
    for (;;) {
        while (i && i < a->nuse && !strcmp(a->use[i], NODES)) i++;
        while (j && j < b->nuse && !strcmp(b->use[j], NODES)) j++;
        if (i == a->nuse || j == b->nuse) return i == a->nuse && j == b->nuse;
        if (strcmp(a->use[i++], b->use[j++])) return 0;
    }
}
static int kind_rule(int k)             /* the rule that sends this kind its way; -1 none */
{
    if (k == K_INTL) return final_at();
    for (int i = 0; i < R.nrule; i++) if (!R.rule[i].off && !strcmp(R.rule[i].type, "RULE-SET") && !strcmp(R.rule[i].value, k == K_CN ? CN_LIST : CAT[k].name)) return i;
    return -1;
}
static int own_group(int k)             /* the group only this kind goes to; -1 none */
{
    int r = kind_rule(k), g = r >= 0 ? group_at(R.rule[r].to) : -1;
    for (int j = K_AI; j <= K_INTL && g >= 0; j++) { int q = j == k ? -1 : kind_rule(j); if (q >= 0 && !strcmp(R.rule[q].to, R.rule[r].to)) g = -1; }
    return g;
}
static const char *chosen(const group_t *g) { return !strcmp(g->type, "select") && g->pick[0] ? g->pick : g->nuse ? g->use[0] : ""; }
static void way_in(int k, char w[8], char *text, size_t cap, group_t **at)       /* what the rules say for a kind. w "own": something the user made */
{
    int r = kind_rule(k), f = final_at(), depth = 0;
    const char *t = r >= 0 ? R.rule[r].to : "";
    group_t *g = NULL;
    w[0] = 0; text[0] = 0;
    if (at) *at = NULL;
    if (r < 0 || (k != K_INTL && k != K_CN && f >= 0 && !strcmp(t, R.rule[f].to))) return;
    while (group_at(t) >= 0 && depth++ < 4) {
        if (g && k == K_AI && f >= 0 && !strcmp(t, R.rule[f].to)) return;       /* AI: with 国外 */
        g = &R.group[group_at(t)];
        if (at && depth == 1) *at = g;
        if (!strcmp(g->type, "url-test") || !strcmp(g->type, "load-balance") || depth > 1) { strcpy(w, "own"); snprintf(text, cap, "%s", g->name); return; }
        t = chosen(g);
        if (!t[0] && g->nodes[0]) { strcpy(w, "own"); snprintf(text, cap, "%s", g->name); return; }
    }
    if (card_of(t) >= 0) cp(w, 8, t);
    else if (!strcmp(t, NODES)) strcpy(w, "proxy");
    else if (!strcmp(t, "REJECT")) strcpy(w, "block");
    else if (strcmp(t, "DIRECT") && t[0]) { strcpy(w, "own"); snprintf(text, cap, "%s", t); }     /* one node by name */
}
static void rule_in(int at, const char *type, const char *value, const char *to)
{
    if (R.nrule == RULES) return;
    memmove(&R.rule[at + 1], &R.rule[at], sizeof R.rule[0] * (size_t)(R.nrule - at));
    memset(&R.rule[at], 0, sizeof R.rule[0]);
    cp(R.rule[at].type, sizeof R.rule[0].type, type); cp(R.rule[at].value, sizeof R.rule[0].value, value); cp(R.rule[at].to, sizeof R.rule[0].to, to);
    R.nrule++;
}
static int kind_place(int k)            /* where a kind's rule goes: after the kinds before it, ahead of 国内 and FINAL */
{
    int at = final_at(), ai = kind_rule(K_AI);
    for (int i = 0; i < R.nrule; i++) if (!strcmp(R.rule[i].type, "RULE-SET") && (!strcmp(R.rule[i].value, CN_LIST) || !strcmp(R.rule[i].value, CN_IP))) { at = i; break; }
    if (k == K_AI) { for (int j = 0; j < K_AI; j++) { int i = kind_rule(j); if (i >= 0 && i < at) at = i; } return at; }
    for (int j = k + 1; j < K_AI; j++) { int i = kind_rule(j); if (i >= 0 && i < at && i > ai) at = i; }
    return at;
}
static int new_group(int k)             /* a group for this kind alone; -1 no room */
{
    char nm[32];
    for (int i = 1; i < 9; i++) {
        int g;
        snprintf(nm, sizeof nm, i > 1 ? "%s %d" : "%s", GNAME[k - K_AI], i);
        if ((g = group_at(nm)) >= 0 && refers(nm)) continue;
        if (g < 0) { if (R.ngroup == GROUPS || set_at(nm) >= 0) return -1; memset(&R.group[g = R.ngroup++], 0, sizeof R.group[0]); cp(R.group[g].name, 32, nm); }
        return g;
    }
    return -1;
}
static int put_way(int k, const char *way, int nodes)       /* rmu held */
{
    char w[3][8], tx[64];
    int plain[3] = { 0 }, g[3];
    if (k < K_AI) {                     /* a kind of app: a rule of its own, or none */
        int i;
        for (i = 0; i < R.nrule && (strcmp(R.rule[i].type, "RULE-SET") || strcmp(R.rule[i].value, CAT[k].name)); i++) { }
        if (!way[0]) { while (i < R.nrule) { if (!strcmp(R.rule[i].type, "RULE-SET") && !strcmp(R.rule[i].value, CAT[k].name)) { memmove(&R.rule[i], &R.rule[i + 1], sizeof R.rule[0] * (size_t)(R.nrule - i - 1)); R.nrule--; } else i++; } }
        else if (i < R.nrule) { cp(R.rule[i].to, 32, word_of(way)); R.rule[i].off = 0; }
        else if (R.nrule == RULES) return -1;
        else rule_in(kind_place(k), "RULE-SET", CAT[k].name, word_of(way));
        return 0;
    }
    for (int j = 0; j < 3; j++) way_in(K_AI + j, w[j], tx, sizeof tx, NULL);
    for (int j = 0; j < 3; j++) {       /* which of the three are still as made here */
        group_t t;
        int f = final_at();
        g[j] = own_group(K_AI + j);
        memset(&t, 0, sizeof t);
        if (g[j] >= 0 && strcmp(w[j], "own")) { fill(&t, K_AI + j, w, f >= 0 ? R.rule[f].to : "DIRECT", nodes); plain[j] = same_group(&t, &R.group[g[j]]); }
    }
    if (g[k - K_AI] < 0) {
        int n, r = kind_rule(k);
        if (k == K_AI && r < 0 && !way[0]) return 0;
        if ((n = new_group(k)) < 0) return -1;
        g[k - K_AI] = n; plain[k - K_AI] = 1;
        if (k == K_INTL) cp(R.rule[r].to, 32, R.group[n].name);
        else if (k == K_AI) { if (r >= 0) cp(R.rule[r].to, 32, R.group[n].name); else if (R.nrule == RULES) return -1; else rule_in(kind_place(k), "RULE-SET", CAT[K_AI].name, R.group[n].name); }
        else {
            char was[32] = "";
            int ip = -1;
            if (r >= 0) { cp(was, sizeof was, R.rule[r].to); cp(R.rule[r].to, 32, R.group[n].name); }
            else if (R.nrule + 2 > RULES) return -1;
            else rule_in(final_at(), "RULE-SET", CN_LIST, R.group[n].name);
            for (int i = 0; i < R.nrule; i++) if (!strcmp(R.rule[i].type, "RULE-SET") && !strcmp(R.rule[i].value, CN_IP)) ip = i;
            if (ip < 0) { if (r < 0) rule_in(final_at(), "RULE-SET", CN_IP, R.group[n].name); }
            else if (r < 0 || !strcmp(R.rule[ip].to, was)) { cp(R.rule[ip].to, 32, R.group[n].name); R.rule[ip].off = 0; }
        }
    }
    cp(w[k - K_AI], 8, way);
    for (int j = 0; j < 3; j++) if (plain[j]) {
        char to[32];
        cp(to, sizeof to, R.rule[final_at()].to);
        if (strcmp(w[j], "own")) fill(&R.group[g[j]], K_AI + j, w, to, nodes);
    } else if (j == k - K_AI) {         /* changed by hand: only the choice moves */
        group_t *G = &R.group[g[j]];
        char m[32];
        int i;
        cp(m, sizeof m, k == K_AI && !way[0] ? R.rule[final_at()].to : word_of(way));
        for (i = 0; i < G->nuse && strcmp(G->use[i], m); i++) { }
        if (!strcmp(G->type, "fallback")) {
            char t[32];
            if (i < G->nuse) { cp(t, 32, G->use[0]); cp(G->use[0], 32, m); if (i) cp(G->use[i], 32, t); }
            else { cp(G->use[0], 32, m); if (!G->nuse) G->nuse = 1; }
        } else {
            cp(G->type, sizeof G->type, "select");
            if (i == G->nuse) { if (G->nuse == USE) G->nuse--; memmove(G->use[1], G->use[0], sizeof G->use[0] * (size_t)G->nuse); cp(G->use[0], 32, m); G->nuse++; }
            cp(G->pick, sizeof G->pick, m);
        }
    }
    return 0;
}
int rp_set(const char *id, const char *way, int nodes, const char **why)
{
    int k = 0, rc = 0;
    while (k < NCAT && strcmp(CAT[k].id, id)) k++;
    if (k == NCAT) { *why = "分类不存在"; return 400; }
    if (way[0] && card_of(way) < 0 && strcmp(way, "proxy") && strcmp(way, "block")) { *why = "出口不存在"; return 400; }
    if (!strcmp(way, "block") && k >= K_CN) { *why = "国内和国外无法整体停用"; return 400; }
    if (!strcmp(way, "proxy") && !nodes) { *why = "暂无代理节点"; return 409; }
    pthread_mutex_lock(&rmu);
    if (!R.made) { *why = "暂无规则"; rc = 409; }
    else { keep(); if (put_way(k, way, nodes)) { R = U; have_undo = 0; *why = "规则或策略组过多，请先删除部分"; rc = 409; } save(); }
    pthread_mutex_unlock(&rmu);
    return rc;
}
void rp_way(const char *id, char way[8])
{
    char t[64];
    int k = 0;
    way[0] = 0;
    while (k < NCAT && strcmp(CAT[k].id, id)) k++;
    pthread_mutex_lock(&rmu);
    if (k < NCAT && R.made) way_in(k, way, t, sizeof t, NULL);
    pthread_mutex_unlock(&rmu);
}
cJSON *rp_kinds(void)                   /* 国外, AI and 国内 first, then the kinds of apps */
{
    static const int SHOW[NCAT] = { K_INTL, K_AI, K_CN, 4, 5, 6, 3, 2, 1, 0 };
    cJSON *a = cJSON_CreateArray(), *q, *l;
    pthread_mutex_lock(&rmu);
    for (int i = 0; i < NCAT; i++) {
        char w[8] = "", t[64] = "";
        group_t *g = NULL;
        int k = SHOW[i], r = -1, fixed;
        if (R.made) { way_in(k, w, t, sizeof t, &g); r = kind_rule(k); }
        fixed = g_strict && (card_of(w) >= 0 || !strcmp(w, "proxy"));
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "id", CAT[k].id); put_s(q, "name", k == K_INTL ? "国外" : k == K_CN ? "国内" : k == K_AI ? "AI" : CAT[k].name); cJSON_AddBoolToObject(q, "main", k >= K_AI);
        put_s(q, "to", w); put_s(q, "text", t); put_s(q, "group", g ? g->name : ""); cJSON_AddBoolToObject(q, "stop", fixed || (g && g->stop));
        cJSON_AddNumberToObject(q, "hits", r >= 0 ? (double)hits(&R.rule[r]) : 0);
        l = cJSON_AddArrayToObject(q, "then");        /* in turn, when the way chosen is down */
        if (g && !g->stop && !fixed && (w[0] || !strcmp(g->type, "fallback"))) for (int m = 0; m < g->nuse; m++) if (strcmp(g->use[m], chosen(g))) cJSON_AddItemToArray(l, cJSON_CreateString(g->use[m]));
    }
    pthread_mutex_unlock(&rmu);
    return a;
}

/* The first rules: China and abroad each a group of its own, AI a group that stops with its card, the kinds that have a way
 * of their own a rule each. to: the ways by kind, in CAT's order */
void rp_template(const char *const to[], int n, int nodes)
{
    char w[3][8] = { "", "", "" };
    for (int j = 0; j < 3; j++) if (K_AI + j < n && (card_of(to[K_AI + j]) >= 0 || (!strcmp(to[K_AI + j], "proxy") && nodes) || (!strcmp(to[K_AI + j], "block") && !j))) cp(w[j], 8, to[K_AI + j]);
    pthread_mutex_lock(&rmu);
    keep();
    memset(R.rule, 0, sizeof R.rule); memset(R.group, 0, sizeof R.group);
    R.nrule = 0; R.ngroup = 3; R.made = 1;
    for (int j = 0; j < 3; j++) { group_t *g = &R.group[2 - j]; cp(g->name, sizeof g->name, GNAME[j]); fill(g, K_AI + j, w, GNAME[2], nodes); }      /* shown 国外, 国内, AI */
    rule_in(0, "FINAL", "", GNAME[2]);
    rule_in(0, "RULE-SET", CN_IP, GNAME[1]); rule_in(0, "RULE-SET", CN_LIST, GNAME[1]);
    rule_in(0, "RULE-SET", CAT[K_AI].name, GNAME[0]);
    for (int k = 0; k < K_AI && k < n; k++) if (to[k][0] && (strcmp(to[k], "proxy") || nodes)) (void)put_way(k, to[k], nodes);
    save();
    pthread_mutex_unlock(&rmu);
}

/* A choice made by hand: kept here, so it is the same after a restart, and told to mihomo after each new setting */
void rp_picked(const char *group, const char *name)
{
    int g;
    pthread_mutex_lock(&rmu);
    if ((g = group_at(group)) >= 0 && !strcmp(R.group[g].type, "select")) {
        cp(R.group[g].pick, sizeof R.group[g].pick, !strncmp(name, "走", strlen("走")) && card_of(name + strlen("走")) >= 0 ? name + strlen("走") : name);
        save();
    }
    pthread_mutex_unlock(&rmu);
}
int rp_pick(int i, char *group, size_t gc, char *name, size_t nc)      /* the i-th group's; 0 there is one, -1 not, -2 no more groups */
{
    int r = -2;
    pthread_mutex_lock(&rmu);
    if (i < R.ngroup) {
        group_t *g = &R.group[i];
        r = R.on && !strcmp(g->type, "select") && g->pick[0] ? 0 : -1;
        cp(group, gc, g->name);
        if (card_of(g->pick) >= 0) snprintf(name, nc, "走%s", g->pick); else cp(name, nc, g->pick);
    }
    pthread_mutex_unlock(&rmu);
    return r;
}

/* The rules of before, kept when 7.14 made the two old settings one: back in their place, those of now kept instead */
static void old_path(char *o, size_t cap) { snprintf(o, cap, "%.*srules-old.json", (int)(strlen(g_path) - strlen("rules.json")), g_path); }
int rp_has_old(void) { char p[270]; old_path(p, sizeof p); return !access(p, R_OK); }
void rp_put_away(void) { char p[270]; old_path(p, sizeof p); (void)rename(g_path, p); }
int rp_swap_old(void)
{
    char p[270], t[270], d[260];
    int on = rp_on();
    old_path(p, sizeof p);
    snprintf(t, sizeof t, "%s.swap", g_path);
    if (access(p, R_OK) || (rename(g_path, t) && !rp_empty())) return -1;
    if (rename(p, g_path)) { (void)rename(t, g_path); return -1; }
    (void)rename(t, p);
    snprintf(d, sizeof d, "%.*s", (int)(strlen(g_path) - strlen("/rules.json")), g_path);
    rp_load(d);
    pthread_mutex_lock(&rmu); have_undo = 0; R.on = on; save(); pthread_mutex_unlock(&rmu);
    return 0;
}

cJSON *rp_state(void)
{
    cJSON *o = cJSON_CreateObject(), *a, *q, *u;
    char dir[260], p[330];
    struct stat st;
    snprintf(dir, sizeof dir, "%s", g_path);
    if (strrchr(dir, '/')) *strrchr(dir, '/') = 0;
    pthread_mutex_lock(&rmu);
    cJSON_AddBoolToObject(o, "on", R.on);
    cJSON_AddBoolToObject(o, "made", R.made);
    a = cJSON_AddArrayToObject(o, "via");
    for (int i = 0; i < R.nvia; i++) cJSON_AddItemToArray(a, cJSON_CreateString(R.via[i]));
    a = cJSON_AddArrayToObject(o, "rules");
    for (int i = 0; i < R.nrule; i++) {
        rule_t *r = &R.rule[i];
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "type", r->type); put_s(q, "value", r->value); put_s(q, "to", r->to); put_s(q, "opt", r->opt);
        cJSON_AddBoolToObject(q, "off", r->off); cJSON_AddNumberToObject(q, "hits", (double)hits(r));
    }
    a = cJSON_AddArrayToObject(o, "groups");
    for (int g = 0; g < R.ngroup; g++) {
        group_t *x = &R.group[g];
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "name", x->name); put_s(q, "type", x->type); put_s(q, "nodes", x->nodes); cJSON_AddBoolToObject(q, "stop", x->stop);
        u = cJSON_AddArrayToObject(q, "use");
        for (int k = 0; k < x->nuse; k++) cJSON_AddItemToArray(u, cJSON_CreateString(x->use[k]));
    }
    a = cJSON_AddArrayToObject(o, "sets");
    for (int i = 0; i < R.nset; i++) {
        set_t *s = &R.set[i];
        char f[40];
        set_file(s, f, sizeof f); snprintf(p, sizeof p, "%s/rules/%s", dir, f);
        cJSON_AddItemToArray(a, q = cJSON_CreateObject());
        put_s(q, "name", s->name); put_s(q, "url", s->url); put_s(q, "behavior", s->behavior); put_s(q, "format", s->format);
        cJSON_AddNumberToObject(q, "every", s->every); cJSON_AddNumberToObject(q, "at", stat(p, &st) ? 0 : (double)st.st_mtime);
    }
    pthread_mutex_unlock(&rmu);
    a = cJSON_AddArrayToObject(o, "builtin");
    {
        const char *names[K_CN + 2];
        int n = 0;
        names[n++] = CN_LIST; names[n++] = CN_IP;
        for (int k = 0; k < K_CN; k++) names[n++] = CAT[k].name;
        for (int i = 0; i < n; i++) {
            char f[400], *sv = NULL;
            time_t at = 0;
            cp(f, sizeof f, builtin_files(names[i]));
            for (char *w = strtok_r(f, " ", &sv); w; w = strtok_r(NULL, " ", &sv)) { snprintf(p, sizeof p, "%s/rules/%s", dir, w); if (!stat(p, &st) && st.st_mtime > at) at = st.st_mtime; }
            cJSON_AddItemToArray(a, q = cJSON_CreateObject());
            put_s(q, "name", names[i]); cJSON_AddNumberToObject(q, "at", (double)at);
        }
    }
    a = cJSON_AddArrayToObject(o, "types");
    for (int i = 0; TYPES[i]; i++) cJSON_AddItemToArray(a, cJSON_CreateString(TYPES[i]));
    return o;
}

/* ------------------------------------------------ export and import */

typedef struct { char *b; size_t n, cap; } buf_t;
static void out(buf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void out(buf_t *b, const char *fmt, ...)
{
    va_list ap;
    int k;
    for (;;) {
        va_start(ap, fmt); k = vsnprintf(b->b ? b->b + b->n : NULL, b->b ? b->cap - b->n : 0, fmt, ap); va_end(ap);
        if (k < 0) return;
        if (b->b && b->n + (size_t)k < b->cap) { b->n += (size_t)k; return; }
        b->cap = (b->cap + (size_t)k) * 2 + 256;
        if (!(b->b = realloc(b->b, b->cap))) { b->n = b->cap = 0; return; }
    }
}
char *rp_export(void)
{
    buf_t b = { NULL, 0, 0 };
    out(&b, "# TopFlow 分流规则，可重新导入。[Rule] 和 [Proxy Group] 的格式与 Shadowrocket 相同\n\n[TopFlow]\n");
    pthread_mutex_lock(&rmu);
    if (R.nvia) { out(&b, "via = "); for (int i = 0; i < R.nvia; i++) out(&b, "%s%s", i ? "," : "", R.via[i]); out(&b, "\n"); }
    for (int i = 0; i < R.nset; i++) out(&b, "set = %s,%s,%s,%s,%d\n", R.set[i].name, R.set[i].url, R.set[i].behavior, R.set[i].format, R.set[i].every);
    out(&b, "\n[Proxy Group]\n");
    for (int g = 0; g < R.ngroup; g++) {
        group_t *x = &R.group[g];
        out(&b, "%s = %s", x->name, x->type);
        for (int k = 0; k < x->nuse; k++) out(&b, ",%s", x->use[k]);
        if (x->nodes[0]) out(&b, ",policy-regex-filter=%s", !strcmp(x->nodes, "*") ? ".*" : x->nodes);
        if (x->stop) out(&b, ",stop=true");
        out(&b, "\n");
    }
    out(&b, "\n[Rule]\n");
    for (int i = 0; i < R.nrule; i++) {
        rule_t *r = &R.rule[i];
        if (!strcmp(r->type, "FINAL")) { out(&b, "FINAL,%s\n", r->to); continue; }
        out(&b, "%s%s,%s,%s%s%s\n", r->off ? "#OFF " : "", r->type, r->value, r->to, r->opt[0] ? "," : "", r->opt);
    }
    pthread_mutex_unlock(&rmu);
    return b.b;
}

/* A little YAML: block mappings and lists, [flow, lists] and {flow: maps}, quoted or plain words; enough for the
 * rules, proxy-groups and rule-providers of a Clash file. Anchors and multi-line flows are not read. */
typedef struct { char **l; int n, i; } yl_t;
static int ind(const char *s) { int k = 0; while (s[k] == ' ') k++; return k; }
static int blank(const char *s) { s += ind(s); return !*s || *s == '#'; }
static void trim(char *s)
{
    size_t n = strlen(s);
    char *h = s;
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    while (*h == ' ' || *h == '\t') h++;
    memmove(s, h, strlen(h) + 1);
}
static void uncomment(char *s)          /* " # ..." outside quotes */
{
    int q = 0;
    for (char *c = s; *c; c++) {
        if ((*c == '"' || *c == '\'') && (!q || q == *c)) q = q ? 0 : *c;
        else if (!q && *c == '#' && (c == s || c[-1] == ' ' || c[-1] == '\t')) { *c = 0; return; }
    }
}
static cJSON *flow(const char **p);
static cJSON *word(const char **p, const char *stop)
{
    char w[1024];
    size_t n = 0;
    while (**p == ' ') (*p)++;
    if (**p == '"' || **p == '\'') {
        char q = *(*p)++;
        while (**p && **p != q && n < sizeof w - 1) { if (q == '"' && **p == '\\' && (*p)[1]) (*p)++; w[n++] = *(*p)++; }
        if (**p == q) (*p)++;
        w[n] = 0;
        while (**p && !strchr(stop, **p)) (*p)++;
        return cJSON_CreateString(w);
    }
    while (**p && !strchr(stop, **p) && n < sizeof w - 1) w[n++] = *(*p)++;
    w[n] = 0;
    trim(w);
    return cJSON_CreateString(w);
}
static cJSON *flow(const char **p)
{
    while (**p == ' ') (*p)++;
    if (**p == '[') {
        cJSON *a = cJSON_CreateArray();
        (*p)++;
        for (;;) {
            while (**p == ' ' || **p == ',') (*p)++;
            if (!**p || **p == ']') { if (**p) (*p)++; return a; }
            cJSON_AddItemToArray(a, **p == '[' || **p == '{' ? flow(p) : word(p, ",]"));
        }
    }
    if (**p == '{') {
        cJSON *o = cJSON_CreateObject();
        (*p)++;
        for (;;) {
            cJSON *k;
            while (**p == ' ' || **p == ',') (*p)++;
            if (!**p || **p == '}') { if (**p) (*p)++; return o; }
            k = word(p, ":,}");
            if (**p == ':') { (*p)++; while (**p == ' ') (*p)++; cJSON_AddItemToObject(o, k->valuestring, **p == '[' || **p == '{' ? flow(p) : word(p, ",}")); }
            cJSON_Delete(k);
        }
    }
    return word(p, "");
}
static cJSON *block(yl_t *y, int at);
static cJSON *value(yl_t *y, const char *rest, int at)     /* after "key:" or "- " */
{
    while (*rest == ' ') rest++;
    if (*rest) return flow(&rest);
    while (y->i < y->n && blank(y->l[y->i])) y->i++;
    if (y->i < y->n && (ind(y->l[y->i]) > at || (ind(y->l[y->i]) == at && y->l[y->i][at] == '-'))) return block(y, ind(y->l[y->i]));
    return cJSON_CreateNull();
}
static int key_at(const char *s, size_t *k)     /* "key: ..." -> the colon */
{
    int q = 0;
    for (size_t i = 0; s[i]; i++) {
        if ((s[i] == '"' || s[i] == '\'') && (!q || q == s[i])) q = q ? 0 : s[i];
        else if (!q && s[i] == ':' && (s[i + 1] == ' ' || !s[i + 1])) { *k = i; return 1; }
        else if (!q && (s[i] == '[' || s[i] == '{')) return 0;
    }
    return 0;
}
static void map_into(yl_t *y, cJSON *o, const char *first, int at)     /* first: a "key: value" already in hand */
{
    for (;;) {
        char line[2048], kname[256];
        const char *s;
        size_t k;
        if (first) { cp(line, sizeof line, first); first = NULL; }
        else {
            while (y->i < y->n && blank(y->l[y->i])) y->i++;
            if (y->i >= y->n || ind(y->l[y->i]) != at || y->l[y->i][at] == '-') return;
            cp(line, sizeof line, y->l[y->i] + at); y->i++;
        }
        uncomment(line);
        if (!key_at(line, &k)) continue;
        snprintf(kname, sizeof kname, "%.*s", (int)k, line);
        trim(kname);
        if ((kname[0] == '"' || kname[0] == '\'') && strlen(kname) > 1) { memmove(kname, kname + 1, strlen(kname)); kname[strlen(kname) - 1] = 0; }
        s = line + k + 1;
        cJSON_AddItemToObject(o, kname, value(y, s, at));
    }
}
static cJSON *block(yl_t *y, int at)
{
    while (y->i < y->n && blank(y->l[y->i])) y->i++;
    if (y->i >= y->n) return cJSON_CreateNull();
    if (y->l[y->i][at] == '-' && (y->l[y->i][at + 1] == ' ' || !y->l[y->i][at + 1])) {
        cJSON *a = cJSON_CreateArray();
        while (y->i < y->n) {
            char line[2048];
            size_t k;
            const char *s;
            while (y->i < y->n && blank(y->l[y->i])) y->i++;
            if (y->i >= y->n || ind(y->l[y->i]) != at || y->l[y->i][at] != '-') break;
            cp(line, sizeof line, y->l[y->i] + at + 1); y->i++;
            uncomment(line);
            s = line; while (*s == ' ') s++;
            if (*s && *s != '[' && *s != '{' && *s != '"' && *s != '\'' && key_at(s, &k)) {    /* - key: value, then the rest of the map below */
                cJSON *o = cJSON_CreateObject();
                map_into(y, o, s, at + 2 + (int)(s - line - 1));
                cJSON_AddItemToArray(a, o);
            } else cJSON_AddItemToArray(a, value(y, s, at));
        }
        return a;
    }
    {
        cJSON *o = cJSON_CreateObject();
        map_into(y, o, NULL, at);
        return o;
    }
}
static cJSON *yaml(char *text)
{
    yl_t y = { NULL, 0, 0 };
    cJSON *o;
    int cap = 0;
    for (char *sv = NULL, *l = strtok_r(text, "\n", &sv); l; l = strtok_r(NULL, "\n", &sv)) {
        size_t n = strlen(l);
        if (n && l[n - 1] == '\r') l[n - 1] = 0;
        for (char *c = l; *c == '\t'; c++) *c = ' ';
        if (y.n == cap && !(y.l = realloc(y.l, sizeof *y.l * (size_t)(cap = cap * 2 + 256)))) return NULL;
        y.l[y.n++] = l;
    }
    o = cJSON_CreateObject();
    while (y.i < y.n) {
        while (y.i < y.n && (blank(y.l[y.i]) || ind(y.l[y.i]))) y.i++;
        if (y.i < y.n) { int before = y.i; map_into(&y, o, NULL, 0); if (y.i == before) y.i++; }
    }
    free(y.l);
    return o;
}

typedef struct {
    prof_t *P;
    cJSON *skipped;
    int nskip;
    char gname[GROUPS][32];
    int ng;
} imp_t;
static void skip(imp_t *m, const char *line, const char *why)
{
    if (m->nskip++ < 60) { cJSON *q = cJSON_CreateObject(); char l[160]; cp(l, sizeof l, line); put_s(q, "line", l); put_s(q, "why", why); cJSON_AddItemToArray(m->skipped, q); }
}
static const char *policy(imp_t *m, const char *p, int nodes)     /* theirs -> ours; NULL not known */
{
    static const char *const REJ[] = { "REJECT", "REJECT-DROP", "REJECT-TINYGIF", "REJECT-DICT", "REJECT-ARRAY", "REJECT-200", "REJECT-IMG", "REJECT-NO-DROP", NULL };
    if (!strcasecmp(p, "DIRECT")) return "DIRECT";
    if (in(p, REJ)) return "REJECT";
    if (card_of(p) >= 0) return p;
    for (int g = 0; g < m->ng; g++) if (!strcmp(m->gname[g], p)) return m->gname[g];
    if (!strcmp(p, "PROXY") || !strcmp(p, NODES)) return nodes ? NODES : NULL;
    return NULL;
}
static int split(char *s, char **part, int cap)  /* commas, but not inside (( )) */
{
    int n = 0, d = 0;
    part[n++] = s;
    for (char *c = s; *c && n < cap; c++) {
        if (*c == '(') d++;
        else if (*c == ')') d--;
        else if (*c == ',' && !d) { *c = 0; part[n++] = c + 1; }
    }
    for (int i = 0; i < n; i++) trim(part[i]);
    return n;
}
static void basename_of(const char *url, char *o, size_t cap)
{
    const char *b = strrchr(url, '/');
    char t[64];
    size_t n;
    b = b ? b + 1 : url;
    n = strcspn(b, ".?#");
    snprintf(t, sizeof t, "%.*s", (int)(n < 40 ? n : 40), b);
    for (char *c = t; *c; c++) if (strchr(",#\"\\=[]{}: ", *c)) *c = '-';
    snprintf(o, cap, "%s", t[0] ? t : "list");
}
static int set_for(imp_t *m, const char *url, const char *behavior, const char *format, const char *want)     /* a list by its web address, made once */
{
    prof_t *P = m->P;
    char name[32];
    for (int i = 0; i < P->nset; i++) if (!strcmp(P->set[i].url, url)) return i;
    if (P->nset == SETS) return -1;
    if (want && want[0] && name_ok(want) && !builtin_files(want)) cp(name, sizeof name, want); else basename_of(url, name, sizeof name);
    for (int k = 2; ; k++) {
        int clash = builtin_files(name) != NULL || !name_ok(name);
        for (int i = 0; i < P->nset; i++) clash |= !strcmp(P->set[i].name, name);
        for (int g = 0; g < m->ng; g++) clash |= !strcmp(m->gname[g], name);
        if (!clash) break;
        { char b[24]; basename_of(url, b, sizeof b); snprintf(name, sizeof name, "%.20s-%d", b, k); }
        if (k > 99) return -1;
    }
    {
        cJSON *q = cJSON_CreateObject();
        const char *why;
        int ok;
        put_s(q, "name", name); put_s(q, "url", url); put_s(q, "behavior", behavior); put_s(q, "format", format);
        ok = !take_set(&P->set[P->nset], q, &why);
        cJSON_Delete(q);
        return ok ? P->nset++ : -1;
    }
}
static void add_imported(imp_t *m, const char *raw, int nodes)     /* one rule line, in Surge/Shadowrocket/Clash form */
{
    char line[1024], *part[8];
    int n, off = 0;
    rule_t *r;
    const char *to, *val, *why;
    cp(line, sizeof line, raw);
    trim(line);
    if (!strncmp(line, "#OFF ", 5)) { off = 1; memmove(line, line + 5, strlen(line + 5) + 1); }
    if (!line[0] || line[0] == '#' || line[0] == ';' || !strncmp(line, "//", 2)) return;
    n = split(line, part, 8);
    for (char *c = part[0]; *c; c++) *c = (char)toupper((unsigned char)*c);
    if (m->P->nrule >= RULES - 1) { skip(m, raw, "规则过多，最多 400 条"); return; }
    if (!strcmp(part[0], "MATCH") || !strcmp(part[0], "FINAL")) {
        if (n < 2 || !(to = policy(m, part[1], nodes))) { skip(m, raw, "无法识别的策略"); return; }
        r = &m->P->rule[m->P->nrule++]; memset(r, 0, sizeof *r); strcpy(r->type, "FINAL"); cp(r->to, sizeof r->to, to);
        return;
    }
    if (n < 3) { skip(m, raw, "缺少内容"); return; }
    if ((!in(part[0], TYPES) && strcmp(part[0], "DOMAIN-SET") && strcmp(part[0], "SRC-IP")) || !strcmp(part[0], "DEVICE")) { skip(m, raw, "不支持此规则类型（路由器无法识别 App 名称和网页内容）"); return; }
    if (!(to = policy(m, part[2], nodes))) { skip(m, raw, "无法识别的策略（单个节点名称请改用策略组）"); return; }
    if (!strcmp(part[0], "SRC-IP")) strcpy(part[0], "SRC-IP-CIDR");
    if (!strcmp(part[0], "IP-CIDR") && strchr(part[1], ':')) strcpy(part[0], "IP-CIDR6");
    val = part[1];
    if (!strcmp(part[0], "RULE-SET") || !strcmp(part[0], "DOMAIN-SET")) {
        int s;
        if (!strncmp(val, "内置:", strlen("内置:"))) val += strlen("内置:");
        if (!strncmp(val, "http://", 7) || !strncmp(val, "https://", 8)) {
            int dom = !strcmp(part[0], "DOMAIN-SET");
            s = set_for(m, val, strstr(val, ".mrs") ? (strstr(val, "geoip") ? "ipcidr" : "domain") : dom ? "domain" : "classical", "", NULL);
            if (s < 0) { skip(m, raw, "规则集过多或网址无效"); return; }
            val = m->P->set[s].name;
        } else {
            int found = builtin_files(val) != NULL;
            for (int i = 0; i < m->P->nset; i++) found |= !strcmp(m->P->set[i].name, val);
            if (!found) { skip(m, raw, "规则集不存在"); return; }
        }
        strcpy(part[0], "RULE-SET");
    }
    if (!in(part[0], TYPES) || !strcmp(part[0], "DEVICE")) { skip(m, raw, "不支持此规则类型（路由器无法识别 App 名称和网页内容）"); return; }
    W = m->P; why = value_why(part[0], val); W = &R;      /* checked against the lists being made */
    if (why) { skip(m, raw, why); return; }
    r = &m->P->rule[m->P->nrule++];
    memset(r, 0, sizeof *r);
    cp(r->type, sizeof r->type, part[0]); cp(r->value, sizeof r->value, val); cp(r->to, sizeof r->to, to); r->off = off;
    if (!strcmp(r->type, "NETWORK")) for (char *c = r->value; *c; c++) *c = (char)toupper((unsigned char)*c);
    for (int i = 3; i < n; i++) if (!strcmp(part[i], "no-resolve")) strcpy(r->opt, "no-resolve");
}
static void add_group(imp_t *m, const char *name, const char *type, char **mem, int nm, const char *filter, int stop, int nodes, const char *raw)
{
    group_t *g;
    int dropped = 0;
    if (m->P->ngroup == GROUPS) { skip(m, raw, "策略组过多，最多 20 个"); return; }
    g = &m->P->group[m->P->ngroup];
    memset(g, 0, sizeof *g);
    cp(g->name, sizeof g->name, name);
    cp(g->type, sizeof g->type, !strcmp(type, "random") ? "load-balance" : type);
    if (!in(g->type, GTYPE)) cp(g->type, sizeof g->type, "select");
    for (int i = 0; i < nm; i++) {
        const char *p = policy(m, mem[i], nodes);
        if (!p) { dropped++; continue; }
        if (!strcmp(p, name) || g->nuse == USE) continue;
        cp(g->use[g->nuse++], 32, p);
    }
    if (filter && filter[0]) cp(g->nodes, sizeof g->nodes, !strcmp(filter, ".*") ? "*" : filter);
    else if (dropped && nodes) cp(g->nodes, sizeof g->nodes, "*");     /* single nodes by name: all nodes instead */
    g->stop = stop;
    if (!g->nuse && !g->nodes[0]) { cp(g->use[g->nuse++], 32, "DIRECT"); skip(m, raw, "策略组成员均无法识别，暂用 DIRECT"); }
    else if (dropped && !nodes) skip(m, raw, "策略组包含无法识别的节点，已移除");
    m->P->ngroup++;
}
static void from_conf(imp_t *m, char *text, int nodes)
{
    char *sec = "", *sv = NULL;
    char **lines = malloc(sizeof *lines * 8192);
    int n = 0;
    if (!lines) return;
    for (char *l = strtok_r(text, "\n", &sv); l && n < 8192; l = strtok_r(NULL, "\n", &sv)) { trim(l); lines[n++] = l; }
    for (int pass = 0; pass < 3; pass++) {      /* group names first, then groups and lists, then rules */
        sec = "";
        for (int i = 0; i < n; i++) {
            char *l = lines[i], *eq;
            if (l[0] == '[') {
                sec = l;
                if (pass == 2 && strcasecmp(sec, "[Rule]") && strcasecmp(sec, "[Proxy Group]") && strcasecmp(sec, "[TopFlow]") && strcasecmp(sec, "[General]") && strcasecmp(sec, "[Proxy]")) skip(m, sec, "不适用于 TopFlow，已跳过");
                continue;
            }
            if (!l[0] || l[0] == '#' || l[0] == ';') { if (strncmp(l, "#OFF ", 5) || pass != 2) continue; }
            if (!strcasecmp(sec, "[Proxy Group]") && (eq = strchr(l, '='))) {
                char name[64];
                snprintf(name, sizeof name, "%.*s", (int)(eq - l), l); trim(name);
                if (pass == 0) { if (name_ok(name) && m->ng < GROUPS) cp(m->gname[m->ng++], 32, name); else skip(m, l, "策略组名称不可用"); continue; }
                if (pass == 1 && name_ok(name)) {
                    char body[1024], *part[40], *mem[40], filter[100] = "";
                    int k, nm = 0, stop = 0;
                    cp(body, sizeof body, eq + 1);
                    k = split(body, part, 40);
                    for (int j = 1; j < k; j++) {
                        char *e = strchr(part[j], '=');
                        if (!e) { mem[nm++] = part[j]; continue; }
                        *e = 0; trim(part[j]);
                        if (!strcmp(part[j], "policy-regex-filter") || !strcmp(part[j], "nodes")) cp(filter, sizeof filter, e + 1);
                        else if (!strcmp(part[j], "policy-path")) cp(filter, sizeof filter, ".*");
                        else if (!strcmp(part[j], "stop")) stop = !strcmp(e + 1, "true") || !strcmp(e + 1, "1");
                    }
                    add_group(m, name, part[0], mem, nm, filter, stop, nodes, l);
                }
            } else if (!strcasecmp(sec, "[TopFlow]") && pass == 1 && (eq = strchr(l, '='))) {
                char k[16], v[600], *part[8];
                snprintf(k, sizeof k, "%.*s", (int)(eq - l < 15 ? eq - l : 15), l); trim(k);
                cp(v, sizeof v, eq + 1); trim(v);
                if (!strcmp(k, "via")) {
                    int c = split(v, part, 4);
                    m->P->nvia = 0;
                    for (int j = 0; j < c && m->P->nvia < 3; j++) if (card_of(part[j]) >= 0) cp(m->P->via[m->P->nvia++], 8, part[j]);
                } else if (!strcmp(k, "set")) {
                    int c = split(v, part, 6);
                    if (c < 2 || set_for(m, part[1], c > 2 ? part[2] : "", c > 3 ? part[3] : "", part[0]) < 0) skip(m, l, "规则集格式无效");
                    else if (c > 4) { for (int j = 0; j < m->P->nset; j++) if (!strcmp(m->P->set[j].url, part[1])) { int e = atoi(part[4]); if (e >= 3600 && e <= 30 * 86400) m->P->set[j].every = e; } }
                }
            } else if (!strcasecmp(sec, "[Rule]") && pass == 2) add_imported(m, l, nodes);
        }
    }
    free(lines);
}
static void from_yaml(imp_t *m, cJSON *y, int nodes)
{
    cJSON *q, *rp = cJSON_GetObjectItem(y, "rule-providers"), *gs = cJSON_GetObjectItem(y, "proxy-groups");
    cJSON_ArrayForEach(q, gs) if (name_ok(s_of(q, "name")) && m->ng < GROUPS) cp(m->gname[m->ng++], 32, s_of(q, "name"));
    cJSON_ArrayForEach(q, rp) {
        const char *url = s_of(q, "url");
        if (!url[0]) { skip(m, q->string, "无法读取本地规则集文件，已跳过"); continue; }
        if (set_for(m, url, s_of(q, "behavior"), s_of(q, "format"), q->string) < 0) skip(m, q->string, "规则集格式无效");
        else {
            int every = (int)strtol(s_of(q, "interval"), NULL, 10);
            for (int j = 0; j < m->P->nset; j++) if (!strcmp(m->P->set[j].url, url) && every >= 3600 && every <= 30 * 86400) m->P->set[j].every = every;
        }
    }
    cJSON_ArrayForEach(q, gs) {
        char *mem[40];
        int nm = 0;
        cJSON *p;
        const char *filter = s_of(q, "filter");
        if (!name_ok(s_of(q, "name"))) { skip(m, s_of(q, "name"), "策略组名称不可用"); continue; }
        cJSON_ArrayForEach(p, cJSON_GetObjectItem(q, "proxies")) if (cJSON_IsString(p) && nm < 40) mem[nm++] = p->valuestring;
        if (!filter[0] && (cJSON_GetArraySize(cJSON_GetObjectItem(q, "use")) || !strcmp(s_of(q, "include-all"), "true") || !strcmp(s_of(q, "include-all-proxies"), "true") || !strcmp(s_of(q, "include-all-providers"), "true"))) filter = ".*";
        add_group(m, s_of(q, "name"), s_of(q, "type"), mem, nm, filter, 0, nodes, s_of(q, "name"));
    }
    cJSON_ArrayForEach(q, cJSON_GetObjectItem(y, "rules")) {
        char line[1024], *part[6];
        int n;
        if (!cJSON_IsString(q)) continue;
        cp(line, sizeof line, q->valuestring);
        n = split(line, part, 6);
        if (n >= 3 && !strcmp(part[0], "RULE-SET")) {   /* by the provider's name: ours under the same or a new name */
            cJSON *pv = cJSON_GetObjectItem(rp, part[1]);
            const char *url = s_of(pv, "url");
            int s = -1;
            for (int j = 0; url[0] && j < m->P->nset; j++) if (!strcmp(m->P->set[j].url, url)) s = j;
            if (s < 0 && !builtin_files(part[1])) { skip(m, q->valuestring, "无法读取规则集"); continue; }
            {
                char again[1024];
                snprintf(again, sizeof again, "RULE-SET,%s,%s%s%s", s >= 0 ? m->P->set[s].name : part[1], part[2], n > 3 ? "," : "", n > 3 ? part[3] : "");
                add_imported(m, again, nodes);
            }
        } else add_imported(m, q->valuestring, nodes);
    }
}
cJSON *rp_import(const char *text, int apply, int nodes, const char **why)
{
    prof_t *P = calloc(1, sizeof *P);
    imp_t m;
    char *t = strdup(text ? text : "");
    cJSON *o = NULL, *y = NULL;
    int f = -1;
    if (!P || !t) { free(P); free(t); *why = "内存不足"; return NULL; }
    memset(&m, 0, sizeof m);
    m.P = P; m.skipped = cJSON_CreateArray();
    pthread_mutex_lock(&rmu);
    P->nvia = R.nvia; memcpy(P->via, R.via, sizeof R.via);
    if (strstr(t, "\nrules:") || !strncmp(t, "rules:", 6) || strstr(t, "\nproxy-groups:") || !strncmp(t, "proxy-groups:", 13)) {
        y = yaml(t);
        if (y) from_yaml(&m, y, nodes);
        cJSON_Delete(y);
    } else from_conf(&m, t, nodes);
    free(t);
    for (int i = 0; i < P->nrule; i++) if (!strcmp(P->rule[i].type, "FINAL")) { if (f < 0) f = i; else P->rule[i].type[0] = 0; }   /* one FINAL, last */
    { int k = 0; for (int i = 0; i < P->nrule; i++) if (P->rule[i].type[0]) P->rule[k++] = P->rule[i]; P->nrule = k; }
    if (!P->nrule) { *why = "未读取到规则。支持 Shadowrocket .conf 和 Clash YAML"; pthread_mutex_unlock(&rmu); cJSON_Delete(m.skipped); free(P); return NULL; }
    W = P;      /* loops are cut; FINAL last */
    for (int g = 0; g < P->ngroup; g++) if (loops(g, 0)) { P->group[g].nuse = 0; cp(P->group[g].use[P->group[g].nuse++], 32, "DIRECT"); skip(&m, P->group[g].name, "策略组循环引用，已改为 DIRECT"); }
    P->made = 1; P->on = R.on;
    keep_final_last();
    W = &R;
    o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "rules", P->nrule); cJSON_AddNumberToObject(o, "groups", P->ngroup); cJSON_AddNumberToObject(o, "sets", P->nset);
    cJSON_AddNumberToObject(o, "skipped_n", m.nskip);
    cJSON_AddItemToObject(o, "skipped", m.skipped);
    put_s(o, "final", P->rule[P->nrule - 1].to);
    if (apply) { keep(); R = *P; save(); }
    pthread_mutex_unlock(&rmu);
    free(P);
    return o;
}
