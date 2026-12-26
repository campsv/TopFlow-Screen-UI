/*
 * linkd.c - keeps topflow-linkd (eSIM service, a program of its own next to this one) running.
 *
 * It outlives this program on purpose: a card may be in the middle of something when the
 * screen restarts. A version other than ours is asked to quit, and does so once it is idle.
 *
 * SPDX-License-Identifier: MIT
 */
#include "data.h"
#include "json.h"
#include "../../link/src/version.h"
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static int path_of(char *out, size_t cap)
{
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    char *s;
    if (n <= 0) return 0;
    out[n] = 0;
    s = strrchr(out, '/');
    if (!s || (size_t)(s - out) + sizeof "/topflow-linkd" > cap) return 0;
    memcpy(s, "/topflow-linkd", sizeof "/topflow-linkd");
    return access(out, X_OK) == 0;
}

static pid_t launch(char *path)
{
    char *argv[] = { path, NULL };
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    pid_t pid = -1;

    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID);
    if (posix_spawn(&pid, path, &fa, &at, argv, environ) != 0) pid = -1;
    posix_spawnattr_destroy(&at);
    posix_spawn_file_actions_destroy(&fa);
    return pid;
}

static void *keep(void *arg)
{
    char path[300], b[300], v[24], name[24];
    unsigned wait_s = 2;
    (void)arg;
    for (;;) {
        if (linkd_request("GET", "/version", NULL, b, sizeof b, 3000) == 200 &&
            json_get(b, "name", name, sizeof name) && !strcmp(name, "topflow-linkd")) {
            if (json_get(b, "version", v, sizeof v) && !strcmp(v, LINK_VERSION)) { wait_s = 2; sleep(30); continue; }
            (void)linkd_request("POST", "/quit", "", b, sizeof b, 3000);
            sleep(3);
            continue;
        }
        if (path_of(path, sizeof path)) {
            pid_t p = launch(path);
            int st;
            if (p > 0) (void)waitpid(p, &st, 0);       /* for as long as it runs */
        }
        sleep(wait_s);
        if (wait_s < 300) wait_s *= 2;
    }
    return NULL;
}

void linkd_start(void)
{
    static int on;
    pthread_t t;
    if (!on && pthread_create(&t, NULL, keep, NULL) == 0) { pthread_detach(t); on = 1; }
}
