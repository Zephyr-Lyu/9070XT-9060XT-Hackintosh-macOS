// n48_rootflag.h — switch files that make the bundle RECORD something (pixels, timings, logs) must be owned by root.
//
// /private/tmp is writable by every local user. A switch file there that only turns a feature back to its older behaviour
// (n48m-no*) is harmless, so any owner may create it. A switch that makes every Metal application dump what it draws
// (frame dump, pixel probe) or write logs must not be armed by another user's process: the dump would show that user
// someone else's screen contents. Those switches count only when the file is a regular file (never a symlink) owned by
// root, i.e. made with `sudo touch`. The folder the frames go to is checked the same way as the shader dump area
// (n48_gate.h): a sticky parent owned by root or the caller, and a per-process folder 0700 owned by the caller.
#ifndef N48_ROOTFLAG_H
#define N48_ROOTFLAG_H
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>

// Pure rule (host-tested in test-rootflag.c): lstat succeeded, a regular file, not a link, owner uid 0.
static inline int n48rf_ok(int lstatRc, int isReg, int isLnk, uint32_t ownerUid) { return lstatRc == 0 && isReg && !isLnk && ownerUid == 0u; }

// stat()-like: 0 and *st filled when the switch file at `path` counts, -1 otherwise (missing, a link, not root's).
static inline int n48rf_stat(const char *path, struct stat *st) {
    struct stat s; memset(&s, 0, sizeof s);
    const int rc = lstat(path, &s);
    if (!n48rf_ok(rc, S_ISREG(s.st_mode), S_ISLNK(s.st_mode), (uint32_t)s.st_uid)) return -1;
    if (st) *st = s;
    return 0;
}
static inline int n48rf_on(const char *path) { return n48rf_stat(path, NULL) == 0; }

// The frames parent: a real directory, sticky 01777, owned by root or by the caller.
#define N48RF_FRAMES_ROOT_MODE 01777u
static inline int n48rf_frames_root_ok(int lstatRc, int isDir, int isLnk, uint32_t ownerUid, uint32_t mode, uint32_t callerUid) {
    return lstatRc == 0 && isDir && !isLnk && (ownerUid == 0u || ownerUid == callerUid) && (mode & 07777u) == N48RF_FRAMES_ROOT_MODE;
}
// The per-process folder: a real directory owned by the caller that nobody else can read.
static inline int n48rf_frames_sub_ok(int lstatRc, int isDir, int isLnk, uint32_t ownerUid, uint32_t mode, uint32_t callerUid) {
    return lstatRc == 0 && isDir && !isLnk && ownerUid == callerUid && (mode & 0077u) == 0u;
}
#endif
