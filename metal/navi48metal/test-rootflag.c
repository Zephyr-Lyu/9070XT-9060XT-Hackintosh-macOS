// test-rootflag.c — recording switches (frame dump, pixel probe, pass timing, cblog, xdump) count only when root made the file,
// and the frames folders are checked like the shader dump area. Runs on any Mac, no GPU.
#include "n48_rootflag.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "n48_test_source.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)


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
    char *src = n48_bundle_source("."); CHECK(src != NULL);
    if (src) {
        CHECK(strstr(src, "n48rf_stat(N48_FD_FLAG") != NULL);
        CHECK(strstr(src, "n48rf_stat(N48_PB_FLAG") != NULL);
        CHECK(strstr(src, "n48rf_stat(N48_PT_FLAG") != NULL);
        CHECK(strstr(src, "n48rf_stat(\"/private/tmp/n48m-passtime-ws\"") != NULL);
        CHECK(strstr(src, "n48rf_on(N48_CBLOG_FLAG)") != NULL);
        CHECK(strstr(src, "n48rf_on(\"/private/tmp/n48m-xdump\")") != NULL);
        // Metal 291: the switches that turn test code on, and the kill file, count only as root's own file
        CHECK(strstr(src, "n48_switch_open_root(files[i])") != NULL);          // n48m-early (both places)
        CHECK(strstr(src, "n48_switch_open_root(N48_CRC_FILE)") != NULL);
        CHECK(strstr(src, "n48_switch_open_root(N48_HOLD_FILE)") != NULL);
        CHECK(strstr(src, "n48_switch_open(N48_CRC_FILE)") == NULL && strstr(src, "n48_switch_open(N48_HOLD_FILE)") == NULL);
        CHECK(strstr(src, "n48rf_on(\"/private/tmp/n48m-metal4\")") != NULL);
        CHECK(strstr(src, "access(\"/private/tmp/n48m-metal4\"") == NULL);     // neither read nor made by whoever loads the bundle
        CHECK(strstr(src, "n48_m4_keep") == NULL);
        CHECK(strstr(src, "n48m-frames\", 0777") == NULL);
        CHECK(strstr(src, "(void)mkdir(dir, 0777)") == NULL);
        free(src);
    }
    if (fails) { fprintf(stderr, "test-rootflag: %d failure(s)\n", fails); return 1; }
    printf("test-rootflag: all passed\n");
    return 0;
}
