// retry-marker.c: the crash-marker rule of Metal 165 (n48_xlate.h, n48x_probe): the first marker a dead process leaves behind allows one
// more translation (<sha>.retry); the second one disables the shader (<sha>.crash).
//   cc -O1 -Wall -Wextra -I ../../metal-build/src -o /tmp/retry-marker retry-marker.c && /tmp/retry-marker
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "n48_xlate.h"
static int bad;
#define CHECK(what, cond) do { const int ok_ = (cond) ? 1 : 0; printf("%s %s\n", ok_ ? "ok  " : "FAIL", what); if (!ok_) bad++; } while (0)
static const char *SHA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static int has(const char *dir, const char *ext) { char p[N48X_PATH_MAX]; return n48x_file_path(p, sizeof p, dir, SHA, ext) && n48x_exists(p); }
static void dead_marker(const char *dir) {
    pid_t c = fork(); if (c == 0) _exit(0);
    int st = 0; waitpid(c, &st, 0);
    char p[N48X_PATH_MAX]; n48x_file_path(p, sizeof p, dir, SHA, N48X_EXT_INFLIGHT);
    FILE *f = fopen(p, "w"); fprintf(f, "%d\n", (int)c); fclose(f);
}
int main(void) {
    char dir[] = "/tmp/n48-retry-XXXXXX";
    if (!mkdtemp(dir)) return 2;
    CHECK("nothing known: translate", n48x_probe(dir, SHA) == N48X_PL_TRANSLATE);
    dead_marker(dir);
    CHECK("first marker of a dead process: translate once more", n48x_probe(dir, SHA) == N48X_PL_TRANSLATE);
    CHECK("  it became .retry; no .inflight, no .crash", has(dir, N48X_EXT_RETRY) && !has(dir, N48X_EXT_INFLIGHT) && !has(dir, N48X_EXT_CRASH));
    CHECK("  the marker of the new attempt can be created", n48x_marker_create(dir, SHA) == 0);
    CHECK("  a live attempt is not disturbed", n48x_probe(dir, SHA) == N48X_PL_SKIP_LIVE);
    n48x_marker_remove(dir, SHA);
    CHECK("  after a finished attempt the sha is free", n48x_probe(dir, SHA) == N48X_PL_TRANSLATE);
    dead_marker(dir);
    CHECK("second marker of a dead process: skipped", n48x_probe(dir, SHA) == N48X_PL_PROMOTE_THEN_SKIP);
    CHECK("  it became .crash", has(dir, N48X_EXT_CRASH) && !has(dir, N48X_EXT_INFLIGHT));
    CHECK("  and stays skipped", n48x_probe(dir, SHA) == N48X_PL_SKIP_CRASH);
    dead_marker(dir);
    CHECK("sweep counts only shas that end as .crash", n48x_sweep(dir) == 0);
    char cmd[128]; snprintf(cmd, sizeof cmd, "rm -r %s", dir); if (system(cmd) != 0) bad++;
    printf(bad ? "FAILED (%d)\n" : "all passed\n", bad);
    return bad ? 1 : 0;
}
