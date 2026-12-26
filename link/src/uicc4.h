/* The cards in the two 4G modules, spoken to over the module's AT port. l: 1 card 2, 2 card 3. SPDX-License-Identifier: MIT
 * Returns as in qmi.h: UIM_NO_APP, UIM_FULL, QMI_E_TIMEOUT, or one of these */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define UICC4_NONE (-2101)      /* no card in it */
#define UICC4_REFUSED (-2102)   /* the module lets nobody at the card */

int  uicc4_open(int l, const uint8_t *aid, size_t n);                           /* a channel to that application */
void uicc4_close(int l, int ch);
int  uicc4_apdu(int l, int ch, int small, const uint8_t *tx, size_t n, uint8_t **rx, uint32_t *rn);     /* small: long answers are fetched in small pieces */
int  uicc4_power(int l);                        /* the card starts anew, the radio is as before. 0 done */
int  uicc4_imsi(int l, char *out, size_t cap);  /* 0: the number the module knows its card by */
const char *uicc4_said(void);                   /* the module's last refusal */
