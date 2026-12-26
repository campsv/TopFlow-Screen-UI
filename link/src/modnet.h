/* The two 4G modules' own network choice and APN. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
#include <stddef.h>
/* What the work needs from its caller: it says how far it is, waits, and reaches the module's AT port. l: 1 card 2, 2 card 3 */
typedef struct {
    void (*step)(int pct, const char *text);
    void (*beat)(void);
    int  (*secs)(int s);
    int  (*at)(int l, const char *cmd, char *out, size_t cap, int secs);        /* 1 OK, 0 an error, -1 no answer */
    cJSON *(*ubus)(cJSON **own, const char *service, const char *method, const char *args);
    int  (*control)(const char *action, const char *params);                    /* the vendor's settings, 1 done */
} modnet_t;
void modnet_start(const char *dir, const modnet_t *w);

int  mod_manual(int l);                 /* 1 chosen by hand, 0 automatic, -1 unknown */
int  mod_registered(int l);             /* 1 on a network, 0 not, -1 unknown */
int  mod_sim(int l);                    /* 0 there is no card in it, 1 there is, -1 unknown */
int  mod_scan(int l, char *list, size_t cap);           /* 0 "state,name,plmn,rat[,sub];...", 1 no end in time, 2 failed, 3 nothing found */
int  mod_register(int l, const char *plmn, const char *rat, const char *sub);   /* 1 done, 0 refused, -1 no answer */
int  mod_auto(int l);                   /* 0 done, 1 still by hand, -1 can't tell */
void mod_dial(int l);                   /* asks the module to connect its data */

typedef struct { char id[12], name[48], apn[68], user[68], pass[68]; int auth; } apn_t;         /* auth: 0 none, 1 PAP, 2 CHAP */
cJSON *apn_state(int l);                                /* GET /dev/apn: never with a password */
int  apn_save(int l, cJSON *body, int *in_use, const char **why);       /* 0 ok, else an HTTP status */
int  apn_delete(int l, const char *id, const char **why);
int  apn_find(int l, const char *id, apn_t *p);         /* 1 there; id "" is automatic, 1 with p->id empty */
int  apn_live(int l, apn_t *p);                         /* the one the module was given last, id empty: automatic */
int  apn_write(int l, const apn_t *p);                  /* to the module: 1 taken, 0 not. It holds after the next connection */
void apn_done(int l, const apn_t *p);                   /* it works: this is the one from now on */
void apn_back(int l, const apn_t *p);                   /* an edited one did not work: its former content again */
int  apn_lost(int l);                                   /* 1: one is chosen here and the module uses another */
cJSON *mod_report(int l);                               /* GET /dev/modem: the module's own words, for finding faults */
