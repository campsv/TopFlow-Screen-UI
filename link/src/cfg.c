/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "cfg.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static cJSON *g;
static char g_file[256];
static struct timespec g_at;
static off_t g_len;
static int g_bad;

static void read_in(void)               /* mu held */
{
    struct stat s;
    char *b;
    FILE *f;
    cJSON *o;
    size_t n;
    if (stat(g_file, &s)) { if (!g) g = cJSON_CreateObject(); g_bad = 0; g_len = -1; return; }
    if (g && s.st_size == g_len && s.st_mtim.tv_sec == g_at.tv_sec && s.st_mtim.tv_nsec == g_at.tv_nsec) return;
    g_at = s.st_mtim;
    g_len = s.st_size;
    b = s.st_size < 65536 ? malloc((size_t)s.st_size + 1) : NULL;
    f = b ? fopen(g_file, "re") : NULL;
    n = f ? fread(b, 1, (size_t)s.st_size, f) : 0;
    if (f) fclose(f);
    if (b) b[n] = 0;
    o = b ? cJSON_Parse(b) : NULL;
    free(b);
    g_bad = !cJSON_IsObject(o);
    if (g_bad) { cJSON_Delete(o); if (!g) g = cJSON_CreateObject(); return; }
    cJSON_Delete(g);
    g = o;
}

void cfg_start(const char *dir) { pthread_mutex_lock(&mu); snprintf(g_file, sizeof g_file, "%s/config.json", dir); read_in(); pthread_mutex_unlock(&mu); }
cJSON *cfg_get(const char *key)
{
    cJSON *v;
    pthread_mutex_lock(&mu);
    read_in();
    v = cJSON_GetObjectItemCaseSensitive(g, key);
    v = v ? cJSON_Duplicate(v, 1) : NULL;
    pthread_mutex_unlock(&mu);
    return v;
}
int cfg_bad(void) { int b; pthread_mutex_lock(&mu); read_in(); b = g_bad; pthread_mutex_unlock(&mu); return b; }
int cfg_put(const char *key, cJSON *v)
{
    char tmp[270], *b;
    FILE *f;
    struct stat s;
    int ok = 0;
    pthread_mutex_lock(&mu);
    read_in();
    if (g_bad) { pthread_mutex_unlock(&mu); cJSON_Delete(v); return -1; }       /* someone's file with a slip in it: never written over */
    cJSON_DeleteItemFromObjectCaseSensitive(g, key);
    cJSON_AddItemToObject(g, key, v);
    b = cJSON_Print(g);
    snprintf(tmp, sizeof tmp, "%s.new", g_file);
    if (b && (f = fopen(tmp, "we"))) {
        ok = fputs(b, f) >= 0 && fputc('\n', f) != EOF && !fflush(f) && !fsync(fileno(f));
        ok = !fclose(f) && ok && !rename(tmp, g_file);
        if (!ok) unlink(tmp);
    }
    free(b);
    if (ok && !stat(g_file, &s)) { g_at = s.st_mtim; g_len = s.st_size; }
    pthread_mutex_unlock(&mu);
    return ok ? 0 : -1;
}
