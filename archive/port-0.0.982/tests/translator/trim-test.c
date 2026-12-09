// trim-test.c: the cache trim of n48_xlate.h (Metal 176) on a scratch directory.
//   cc -O1 -Wall -Wextra -I ../../metal-build/src -o /tmp/trim-test trim-test.c && /tmp/trim-test /tmp/n48-trim-test
// Makes <n> fake shaders (.spv 3000 bytes + .meta.json 1000 bytes, shader i one second newer than i-1), then checks: nothing is removed
// under the cap; over the cap the OLDEST go until the total is at or below 80% of the cap; n48x_trim_maybe only trims when the running
// total passes the cap; and how long a trim of 15000 shaders takes.
#include <stdio.h>
#include <sys/time.h>
#include "n48_xlate.h"
static void put(const char *dir, const char *sha, const char *ext, size_t n, long t) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s%s", dir, sha, ext); FILE *f = fopen(p, "wb"); static char z[4096]; fwrite(z, 1, n, f); fclose(f);
    struct timeval tv[2] = { { t, 0 }, { t, 0 } }; utimes(p, tv);
}
static void sha_of(char *o, unsigned i) { snprintf(o, 65, "%064x", (i * 2654435761u) ^ 0x5bd1e995u); o[0] = "0123456789abcdef"[i & 15]; o[1] = "0123456789abcdef"[(i >> 4) & 15]; o[2] = "0123456789abcdef"[(i >> 8) & 15]; o[3] = "0123456789abcdef"[(i >> 12) & 15]; }
static int has(const char *dir, const char *sha, const char *ext) { char p[1024]; struct stat st; snprintf(p, sizeof p, "%s/%s%s", dir, sha, ext); return lstat(p, &st) == 0; }
static double now(void) { struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec + tv.tv_usec / 1e6; }
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    const char *dir = argv[1]; char cmd[1200]; snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s'", dir, dir); if (system(cmd)) return 2;
    int bad = 0; char sha[65]; const unsigned N = 15000; const long T0 = 1700000000;
    for (unsigned i = 0; i < N; i++) { sha_of(sha, i); put(dir, sha, N48X_EXT_SPV, 3000, T0 + i); put(dir, sha, N48X_EXT_META, 1000, T0 + i); }
    const uint64_t total = n48x_dir_bytes(dir);
    printf("%u shaders, %llu bytes\n", N, (unsigned long long)total); if (total != (uint64_t)N * 4000u) { printf("FAIL: total\n"); bad++; }
    double t = now(); size_t r = n48x_trim_dir(dir, total + 1); printf("trim under the cap: removed %zu in %.3f s\n", r, now() - t); if (r) { printf("FAIL: removed under the cap\n"); bad++; }
    r = n48x_trim_maybe(dir, total + 5000, 0); if (r) { printf("FAIL: maybe (first, under)\n"); bad++; }
    sha_of(sha, N); put(dir, sha, N48X_EXT_SPV, 3000, T0 + N); put(dir, sha, N48X_EXT_META, 1000, T0 + N);
    r = n48x_trim_maybe(dir, total + 5000, 4000); if (r) { printf("FAIL: maybe (4000 added, still under)\n"); bad++; }
    sha_of(sha, N + 1); put(dir, sha, N48X_EXT_SPV, 3000, T0 + N + 1); put(dir, sha, N48X_EXT_META, 1000, T0 + N + 1);
    t = now(); r = n48x_trim_maybe(dir, total + 5000, 4000);   // 8000 added > 5000: over
    const uint64_t after = n48x_dir_bytes(dir), target = (total + 5000) / 10u * 8u;
    printf("trim over the cap: removed %zu shaders in %.3f s, %llu bytes left (target %llu)\n", r, now() - t, (unsigned long long)after, (unsigned long long)target);
    if (!r || after > target || after + 4000 <= target) { printf("FAIL: amount removed\n"); bad++; }
    unsigned firstKept = N + 2, gone = 0, wrong = 0;
    for (unsigned i = 0; i < N + 2; i++) { sha_of(sha, i); const int h = has(dir, sha, N48X_EXT_SPV), m = has(dir, sha, N48X_EXT_META); if (h != m) wrong++; if (!h) { gone++; if (firstKept != N + 2) wrong++; } else if (firstKept == N + 2) firstKept = i; }
    printf("oldest %u removed, first kept is shader %u, inconsistencies %u\n", gone, firstKept, wrong);
    if (gone != r || firstKept != gone || wrong) { printf("FAIL: not the oldest\n"); bad++; }
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir); (void)system(cmd);
    printf(bad ? "FAILED\n" : "PASS\n"); return bad ? 1 : 0;
}
