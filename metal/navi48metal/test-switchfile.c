// Host test of n48_switchfile.h: a switch file that an unprivileged user can create must never make the reader wait.
// A FIFO, a directory, a symbolic link and a missing file all read as "not there"; only a regular file is opened.
#include "n48_switchfile.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define T(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static void on_alarm(int s) { (void)s; static const char m[] = "FAIL: n48_switch_open waited on a FIFO\n"; (void)write(1, m, sizeof m - 1); _exit(1); }

int main(void) {
    char dir[] = "/tmp/n48-switchfile.XXXXXX"; if (!mkdtemp(dir)) { perror("mkdtemp"); return 2; }
    char reg[256], fifo[256], sub[256], lnk[256], gone[256], b[8] = "";
    snprintf(reg, sizeof reg, "%s/regular", dir); snprintf(fifo, sizeof fifo, "%s/fifo", dir); snprintf(sub, sizeof sub, "%s/dir", dir);
    snprintf(lnk, sizeof lnk, "%s/link", dir); snprintf(gone, sizeof gone, "%s/missing", dir);
    FILE *f = fopen(reg, "w"); T(f != NULL); if (f) { fputs("110", f); fclose(f); }
    T(mkfifo(fifo, 0644) == 0); T(mkdir(sub, 0755) == 0); T(symlink(reg, lnk) == 0);

    signal(SIGALRM, on_alarm); alarm(5);            // the plain open(O_RDONLY) this replaces would sit here for ever
    int fd = n48_switch_open(fifo); T(fd == -1); if (fd >= 0) close(fd);
    alarm(0);
    fd = n48_switch_open(sub);  T(fd == -1); if (fd >= 0) close(fd);
    fd = n48_switch_open(lnk);  T(fd == -1); if (fd >= 0) close(fd);   // a link is not followed, even to a regular file
    fd = n48_switch_open(gone); T(fd == -1 && errno == ENOENT);
    fd = n48_switch_open(reg);  T(fd >= 0);
    if (fd >= 0) { T(read(fd, b, sizeof b - 1) == 3 && !strcmp(b, "110")); T((fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0); close(fd); }

    // the root-only variant: a file this user made does not count (unless the test itself runs as root); root's own file does
    alarm(5); fd = n48_switch_open_root(fifo); T(fd == -1); if (fd >= 0) close(fd); alarm(0);
    fd = n48_switch_open_root(lnk);  T(fd == -1); if (fd >= 0) close(fd);
    fd = n48_switch_open_root(gone); T(fd == -1);
    fd = n48_switch_open_root(reg);  T(getuid() == 0 ? fd >= 0 : fd == -1); if (fd >= 0) close(fd);
    fd = n48_switch_open_root("/private/etc/hosts"); T(fd >= 0); if (fd >= 0) close(fd);
    char rl[256]; snprintf(rl, sizeof rl, "%s/rootlink", dir); T(symlink("/private/etc/hosts", rl) == 0);
    fd = n48_switch_open_root(rl);   T(fd == -1); if (fd >= 0) close(fd);   // a user's link to a root file is not root's file
    unlink(rl);

    unlink(lnk); unlink(fifo); unlink(reg); rmdir(sub); rmdir(dir);
    printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
