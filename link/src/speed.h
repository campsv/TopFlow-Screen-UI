/* Download, upload and delay of this device's own connection. SPDX-License-Identifier: MIT */
#pragma once
typedef struct {
    char stage[8], colo[8], place[8], node[40];   /* node: 全球网测 node, city and operator */
    double down, up, ping, jitter;      /* Mbps, ms */
    long long used;                     /* bytes */
    int  pct;
} speed_t;
/* dev: the network device to use, "" for the normal way. tell is called often and returns 1 to stop.
 * 0 ok, 1 stopped, -1 failed with *why set */
int speed_run(const char *dev, int lite, speed_t *s, int (*tell)(const speed_t *), const char **why);
/* the same with 全球网测 (speedtaier-cli at bin) */
int taier_run(const char *bin, const char *dev, int lite, speed_t *s, int (*tell)(const speed_t *), const char **why);
