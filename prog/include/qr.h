/*
 * qr.h - small QR Code encoder (byte mode, versions 1-12, ECC M then L).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ZWRT_DEVUI_QR_H
#define ZWRT_DEVUI_QR_H

#define QR_MAX_VERSION 12
#define QR_MAX_SIZE (17 + 4 * QR_MAX_VERSION)

typedef struct {
    int size;                                          /* modules per side, 0 = nothing encoded */
    unsigned char m[QR_MAX_SIZE][QR_MAX_SIZE];         /* [row][col], 1 = dark */
} qr_code_t;

/* Encode text as bytes. Returns 1 on success, 0 when it does not fit. */
int qr_encode(qr_code_t *q, const char *text);

#endif
