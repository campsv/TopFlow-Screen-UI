/*
 * oper.h - which carrier mark (ui/logos/<name>.png) stands for a network.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ZWRT_DEVUI_OPER_H
#define ZWRT_DEVUI_OPER_H

#include <stddef.h>

/* The folder that holds logos/ (codes.txt and the pictures). */
void oper_dir(const char *ui_dir);

/* The mark's name, or NULL when there is none: the caller then writes the
 * name out. The code decides; without one (mcc 0) the Chinese or English name
 * of the mainland and Hong Kong carriers does. */
const char *oper_logo(int mcc, int mnc, const char *name);

/* The carrier a card belongs to, whatever network it is on, from the start of its IMSI (6 digits
 * do). 1: *logo is its mark or, where that is NULL, *name its name. 0: not in our lists. */
int oper_home(const char *imsi, const char **logo, const char **name);

/* How wide a mark is for a height of 100: 100, more for a long one. */
int oper_logo_wide(const char *logo);
/* A mark in a page, as high as its .opl class says and at most max px wide (0: any). */
const char *oper_logo_html(char *o, size_t cap, const char *logo, int max);
/* The same for a code as the modem writes it: "46000", "302720", "460-01". */
const char *oper_logo_plmn(const char *plmn, const char *name);

#endif
