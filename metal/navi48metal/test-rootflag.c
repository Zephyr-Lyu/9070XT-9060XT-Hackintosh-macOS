// test-rootflag.c — recording switches (frame dump, pixel probe, pass timing, cblog, xdump) count only when root made the file,
// and the frames folders are checked like the shader dump area. Runs on any Mac, no GPU.
#include "n48_rootflag.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1); if (!b) { fclose(f); return NULL; }
    size_t got = fread(b, 1, (size_t)n, f); b[got] = 0; fclose(f); return b;
}

int main(void) {
    // pure rule
    CHECK(n48rf_ok(0, 1, 0, 0));
    CHECK(!n48rf_ok(-1, 1, 0, 0));      // missing
    CHECK(!n48rf_ok(0, 1, 0, 501));     // made by a user
    CHECK(!n48rf_ok(0, 0, 1, 0));       // a link, even root's
    CHECK(!n48rf_ok(0, 0, 0, 0));       // a directory
    CHECK(n48rf_frames_root_ok(0, 1, 0, 0, 041777, 501));
    CHECK(n48rf_frames_root_ok(0, 1, 0, 501, 041777, 501));
    CHECK(!n48rf_frames_root_ok(0, 1, 0, 502, 041777, 501));   // another user's parent
    CHECK(!n48rf_frames_root_ok(0, 1, 0, 0, 040777, 501));     // not sticky
    CHECK(!n48rf_frames_root_ok(0, 0, 1, 0, 0120777, 501));    // a link
    CHECK(n48rf_frames_sub_ok(0, 1, 0, 501, 040700, 501));
    CHECK(!n48rf_frames_sub_ok(0, 1, 0, 501, 040755, 501));    // readable by others
    CHECK(!n48rf_frames_sub_ok(0, 1, 0, 502, 040700, 501));    // planted by someone else

    // real files: one of ours, a link to a root file, a root file
    char dir[] = "/tmp/n48rf.XXXXXX"; CHECK(mkdtemp(dir) != NULL);
    char mine[64], lnk[64]; snprintf(mine, sizeof mine, "%s/flag", dir); snprintf(lnk, sizeof lnk, "%s/link", dir);
    FILE *f = fopen(mine, "w"); if (f) fclose(f);
    CHECK(symlink("/private/etc/hosts", lnk) == 0);
    struct stat st;
    if (getuid() != 0) CHECK(n48rf_stat(mine, &st) == -1);
    CHECK(n48rf_stat(lnk, &st) == -1);
    CHECK(!n48rf_on("/private/tmp/n48rf-does-not-exist"));
    CHECK(n48rf_stat("/private/etc/hosts", &st) == 0 && st.st_uid == 0);
    unlink(lnk); unlink(mine); rmdir(dir);

    // wiring: every recording switch goes through n48rf_*, and no frames folder is made world-writable
    char *src = slurp("Navi48Device.m"); CHECK(src != NULL);
    if (src) {
        CHECK(strstr(src, "n48rf_stat(N48_FD_FLAG") != NULL);
        CHECK(strstr(src, "n48rf_stat(N48_PB_FLAG") != NULL);
        CHECK(strstr(src, "n48rf_stat(N48_PT_FLAG") != NULL);
        CHECK(strstr(src, "n48rf_stat(\"/private/tmp/n48m-passtime-ws\"") != NULL);
        CHECK(strstr(src, "n48rf_on(N48_CBLOG_FLAG)") != NULL);
        CHECK(strstr(src, "n48rf_on(\"/private/tmp/n48m-xdump\")") != NULL);
        CHECK(strstr(src, "n48m-frames\", 0777") == NULL);
        CHECK(strstr(src, "(void)mkdir(dir, 0777)") == NULL);
        free(src);
    }
    if (fails) { fprintf(stderr, "test-rootflag: %d failure(s)\n", fails); return 1; }
    printf("test-rootflag: all passed\n");
    return 0;
}
