#pragma once
int probe(void);
int probe2(void);
int probe4g(void);
#include <stddef.h>
int modem_at_port(const char *front, const char *cmd, char *out, size_t cap, int secs);
