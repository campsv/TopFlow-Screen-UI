/* QMI requests to the modem's own services over QRTR (AF_QIPCRTR).
 * Message numbers and fields as in libqmi's service descriptions. SPDX-License-Identifier: MIT */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define QMI_DMS 2
#define QMI_NAS 3
#define QMI_UIM 11
#define QMI_E_NONE (-1001)      /* no QRTR, or nobody offers the service */
#define QMI_E_TIMEOUT (-1002)
#define QMI_E_BAD (-1003)       /* unreadable reply */

typedef struct { int fd; uint32_t node, port; uint16_t txn; char own[108], peer[108]; } qmi_t;
typedef struct { uint8_t buf[65536]; size_t n; } qmi_reply_t;

int  qmi_open(qmi_t *q, uint32_t service);
void qmi_close(qmi_t *q);
/* 0 ok, >0 the service's error number (the reply is kept), <0 QMI_E_* or -errno */
int  qmi_request(qmi_t *q, uint16_t msg, const uint8_t *tlv, size_t n, qmi_reply_t *r, int ms);
const uint8_t *qmi_tlv(const qmi_reply_t *r, uint8_t type, size_t *len);

/* SIM access; slot counts from 1 */
#define UIM_NO_APP (-2001)      /* the card has no such application: no eUICC */
int uim_open_channel(qmi_t *q, int slot, const uint8_t *aid, size_t n);          /* channel, or <= 0 as above / UIM_NO_APP */
int uim_close_channel(qmi_t *q, int slot, int channel);
#define UIM_FULL (-3068)        /* all channels of the card are taken */
/* steps: 0 the modem collects a long answer itself and gives up with "insufficient resources" when it gets big,
 *        1 it hands over each piece (61xx) and the caller asks the card for more, -1 the modem's own choice */
int uim_apdu(qmi_t *q, int slot, int channel, int steps, const uint8_t *tx, size_t n, uint8_t **rx, uint32_t *rn);
int uim_power(qmi_t *q, int slot, int on);
int dms_mode(qmi_t *q);                                                          /* 0 online, 1 low power, ... */
int dms_set_mode(qmi_t *q, int mode);
typedef struct { int nr, lte, nr_rsrq, lte_rsrq, nr_band, lte_band; double nr_snr, lte_snr; } nas_sig_t;    /* dBm, dB; 0 not known */
int nas_signal(qmi_t *q, nas_sig_t *s);                                          /* asks only, changes nothing; 0 ok */
int nas_automatic(qmi_t *q);                                                     /* choose the network by itself again */
