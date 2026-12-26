/* eSIM profiles on a removable card, in the tray of any of the three cards. l: 0 card 1, 1 card 2, 2 card 3. One job at a time. SPDX-License-Identifier: MIT */
#pragma once
#include <cJSON.h>
void   esim_start(const char *home);
void   esim_stop(void) __attribute__((noreturn));
cJSON *esim_state(int l);
int    esim_line(const char *name);      /* "5G", "4G1", "4G2" as everywhere in the API; -1 none of them */
/* each starts one job. 0 ok, else an HTTP status with *why set */
int esim_scan(int l, int power, const char **why);      /* power: switch the card off and on first */
int esim_enable(int l, const char *iccid, const char **why);
int esim_delete(int l, const char *iccid, const char **why);
int esim_rename(int l, const char *iccid, const char *name, const char **why);
int esim_download(int l, const char *code, const char *confirm, const char **why);
int esim_notify(int l, int seq, int sent, const char **why);    /* tell the operator: one on the card, one that went out before, or both 0 for all on the card */
int esim_forget(int l, int seq, const char **why);              /* takes one off the card, unsent */
int esim_answer(int accept, const char *confirm, const char **why);
int esim_cancel(const char **why);
int esim_dismiss(const char **why);
int esim_busy(void);
int esim_probe(void);
int esim_busy_on(int l);
