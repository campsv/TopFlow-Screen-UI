/* 分流: the user's own rules, groups and lists, the way Shadowrocket has them. Kept in proxy/rules.json.
 * proxy.c runs mihomo and asks this file for the groups, lists and rules to give it. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
#include <stddef.h>

typedef struct {
    int up[3];                  /* the card is connected now. Its "走5G" ... exists in the settings then; with 严格模式 always, one that refuses while it is not */
    int nodes;                  /* the proxy is on with nodes: "节点" exists; with 严格模式 always, as with the cards */
    cJSON *use;                 /* the node providers' names */
    const char *probe;          /* a page for the health checks */
    int (*leased)(const char *mac, char ip[16]);
} rp_ctx_t;

void   rp_load(const char *dir);
int    rp_on(void);
void   rp_strict(int on);               /* 严格模式: what is set to go by a card or the nodes goes by that or not at all */
int    rp_empty(void);                  /* never set up */
void   rp_cards(int used[3]);           /* the cards the rules and groups name */
int    rp_via(char out[3][8]);          /* 节点出站: the cards the nodes connect by, in turn, whether the rules are on or not; 0 = the usual way */
/* The groups, lists and rules for mihomo, after what is already in rules (the network at home, devices on a node).
 * dns gets its nameservers: abroad's names from where abroad goes, China's from where China goes. */
void   rp_emit(const rp_ctx_t *x, cJSON *dns, cJSON *groups, cJSON *providers, cJSON *rules);
/* A list for mihomo. what: the path in MetaCubeX's meta-rules-dat ("geosite/cn.mrs"), "" for a file of ours only */
void   rp_list(cJSON *providers, const char *name, const char *file, const char *behavior, const char *what, const char *via);

/* edits; 0 ok, else an HTTP status with *why. Each keeps the settings before it, rp_undo puts them back */
int    rp_edit(const char *what, cJSON *body, int have_nodes, const char **why);
void   rp_undo(void);
void   rp_batch(int on);                /* 1 ... 0: the edits in between are one for rp_undo */
void   rp_template(const char *const to[], int n, int nodes);     /* the first rules, from the way of each kind (CAT order) */

/* 分流 by where it goes. id: a CAT id. way: "" (the usual way; AI and the kinds of apps: with 国内 and 国外) 5G 4G1 4G2 proxy block */
int    rp_set(const char *id, const char *way, int have_nodes, const char **why);     /* 0 ok, else an HTTP status */
void   rp_way(const char *id, char way[8]);        /* "own": something the user made */
cJSON *rp_kinds(void);
void   rp_picked(const char *group, const char *name);     /* a select group's choice, by mihomo's name for it */
int    rp_pick(int i, char *group, size_t gc, char *name, size_t nc);
int    rp_has_old(void);                /* rules put away by the move to 7.14 */
void   rp_put_away(void);
int    rp_swap_old(void);              /* those for the ones in use */
cJSON *rp_state(void);
char  *rp_export(void);                 /* Shadowrocket-like text, to be freed */
/* import: text in Shadowrocket (.conf) or Clash (YAML) form. apply 0: only what it would be */
cJSON *rp_import(const char *text, int apply, int have_nodes, const char **why);

/* hit counts: mihomo's GET /rules after each new setting; and a rule as mihomo prints it, back to ours */
void   rp_hits(cJSON *rules);
int    rp_rule_of(const char *key, char *text, size_t cap);     /* key "DomainSuffix(google.com)"; -1 not one of ours */
const char *rp_type_name(const char *type);      /* what kind of condition it is, in words */
