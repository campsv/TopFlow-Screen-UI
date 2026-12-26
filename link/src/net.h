/* SPDX-License-Identifier: MIT */
#pragma once
#include <stddef.h>
#include <stdint.h>
/* A request to a service on this device. Returns the HTTP status, 0 when it cannot be reached. */
int  local_http(int port, const char *method, const char *path, const char *token, const char *body, char *out, size_t cap, int ms);
int  module_http(int line, const char *ip, const char *dev, const char *path, const char *form, char *out, size_t cap, int ms);  /* form: NULL to ask, else to set */
/* HTTPS to an operator's server with the device's own curl. 0 ok (the status in *code), -1 failed (see net_error). */
int  https_post(const char *url, const char *const *headers, const uint8_t *body, size_t n, uint32_t *code, uint8_t **rx, uint32_t *rn, int max_s);
int  run_read(char *const argv[], char *out, size_t cap, int max_s);
int  https_get(const char *url, char *out, size_t cap, int max_s);
int  near_by(int fd, uint32_t ip);    /* a caller from the network at home */
const char *net_error(void);
void net_start(const char *dir);      /* writes the list of trusted roots */
