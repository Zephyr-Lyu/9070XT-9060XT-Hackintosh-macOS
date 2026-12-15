// n48_xlate.h - bundle 14: in-process shader translation for sandboxed applications.
// Pure C: no Metal, no Foundation, no IOKit. Host test test-xlate.c compiles this very header and drives the very functions the bundle sources call; test-xlate-corpus.c drives the real
// reader and translator through the real engine over the shader corpus.
//
// What it does. A pipeline whose SPIR-V is in neither the bundle's spvcache nor the cache directories is, in an ADMITTED APPLICATION (or an N48M_ALLOW root tool with N48M_TEST_INPROC=1), translated INSIDE
// the process: the AIR bitcode is turned into LLVM text by the operating system's own LLVM (GPUCompiler.framework's libLLVM, loaded with dlopen on the first miss only, ten functions), the text goes to
// Resources/libn48xlate.dylib (the LGPL translator, a C ABI), and the SPIR-V plus its trimmed meta are installed in the user's cache directory. WindowServer never applies: it keeps the precompiled
// spvcache plus the daemon. Nothing here starts a process, and nothing is written outside the cache directory.
//
// Safety shape (section 1.6/1.7): a gate (n48x_applies), a crash marker per translation (<sha>.inflight, O_EXCL, holding the pid; a leftover marker whose process is dead becomes <sha>.crash and that sha is
// never translated again under this key), a negative cache (<sha>.fail), size caps, one worker thread on a 64 MiB stack, jobs one at a time, and every failure falling back to today's behaviour.
#ifndef N48_XLATE_H
#define N48_XLATE_H

#include <os/log.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <sys/time.h>
#include <sys/stat.h>
#include "n48_spvcheck.h"   // roadmap-4k160 Metal 35 (B2)
#include <sys/types.h>
#include <mach-o/loader.h>
#include <mach-o/dyld.h>
#include <CommonCrypto/CommonDigest.h>
#include "n48_gate.h"
#include "n48_xmem.h"   // The memory-only store for a process that may write no file

// ---- constants ----
#define N48X_KEY_TAG       "n48x-1"
#define N48X_ABI_VERSION   2u   // build 18 (P3): 2 = n48x_translate_linked added (n48x_translate unchanged)
#define N48X_MAX_DEPS      64u   // linked dependencies one pipeline stage may carry (more = no linked translation)
#define N48X_MAX_DEP_AIR   (8u * 1024u * 1024u)   // total bitcode of all dependencies of one stage
#define N48X_MAX_AIR       (4u * 1024u * 1024u)        // bitcode: the daemon's cap
#define N48X_MAX_LL        (64u * 1024u * 1024u)       // LLVM text
#define N48X_MAX_SPV       (16u * 1024u * 1024u)       // SPIR-V
#define N48X_MAX_META      (8u * 1024u * 1024u)        // trimmed meta JSON
// 256 MiB was too small for one game. Rise of the Tomb Raider's translated shaders need more than that, so every
// run trimmed away about a thousand shaders the next run needed again: 300 - 700 translations of 0.3 - 1.5 s each at every start (the game
// stood still for minutes) and no end to it. 4 GiB per application.
#define N48X_CACHE_CAP     (4096ull * 1024ull * 1024ull)   // per application; trimmed to 80% when exceeded
#define N48X_WORKER_STACK  ((size_t)64u * 1024u * 1024u)   // a default secondary thread has 512 KiB; the command-line tool's 8 MiB main stack is the only depth anyone has measured
#define N48X_KILL_FILE     "/private/tmp/n48m-noinproc"
#define N48X_CACHE_SUB     "com.navi48.xlate"
#define N48X_ENV_PREFIX    "METAL2VULKAN_"
#define N48X_LIB_NAME      "libn48xlate.dylib"
#define N48X_GPUC_BASE     "/System/Library/PrivateFrameworks/GPUCompiler.framework/Versions"
#define N48X_PATH_MAX      1024

// ---- result codes of one job ----
#define N48X_OK            0
#define N48X_E_CAP         1    // bitcode empty / too large, LLVM text / SPIR-V / meta over its cap
#define N48X_E_SKIP_CRASH  2    // <sha>.crash exists (or a dead process left <sha>.inflight): never translated again under this key
#define N48X_E_SKIP_FAIL   3    // <sha>.fail exists: refused before, retried only when the key changes
#define N48X_E_SKIP_LIVE   4    // <sha>.inflight belongs to a LIVE process (another instance is translating it right now)
#define N48X_E_READER      5    // the bitcode reader refused the module
#define N48X_E_REFUSED     6    // the translator refused (code 1) or panicked (code 2) or rejected its arguments (code 3)
#define N48X_E_IO          7    // could not create the marker / write the result
#define N48X_E_UNAVAILABLE 8    // the reader or the translator library could not be loaded
#define N48X_E_TIMEOUT     9    // the caller stopped waiting; the worker finishes and installs the result

// ======================================================================================================================================================================
// 1. The gate (section 1.6)
// ======================================================================================================================================================================
// isWs        WindowServer: NEVER (it keeps the precompiled spvcache plus the daemon and never loads either library).
// admitted    the kernel admitted this (class OTHER) process as an allow-listed application.
// rootAllow   an N48M_ALLOW=1 root tool; it applies only with N48M_TEST_INPROC=1 (this retires the add-air.py seeding root probes needed).
// killed      /private/tmp/n48m-noinproc exists or could not be read (fail closed), read once per process.
// envDirty    a METAL2VULKAN_* variable is present: several change the translator's output (RELOOPER_MAX_BLOCKS, WHOLE_PART, TIR_ONLY, ...), and the cache is keyed without them.
static inline int n48x_applies(int isWs, int admitted, int rootAllow, int testInproc, int killed, int envDirty) {
    if (isWs) return 0;
    if (killed) return 0;
    if (envDirty) return 0;
    if (rootAllow) return testInproc ? 1 : 0;
    return admitted ? 1 : 0;
}
// 1 when any variable in envp (NULL-terminated, like environ) starts with METAL2VULKAN_.
static inline int n48x_env_dirty(char *const *envp) {
    if (!envp) return 0;
    for (; *envp; envp++) if (strncmp(*envp, N48X_ENV_PREFIX, sizeof N48X_ENV_PREFIX - 1) == 0) return 1;
    return 0;
}
// The kill file, with n48_gate.h's states: anything but a clean "absent" is killed (fail closed).
static inline int n48x_killed_from_stat(int statRc, int err) { return n48g_kill_state(statRc, err) != N48G_KILL_ABSENT; }
// The side directory /private/var/tmp/n48m-spv is read by WindowServer's sandbox profile and by root tools; a sandboxed application is denied it (deny-log spam), so it is skipped there.
static inline int n48x_skip_side_dir(int isWs, int sandboxed) { return !isWs && sandboxed; }

// ======================================================================================================================================================================
// 2. The --local override table (matches autotranslate/overrides.txt; test-xlate.c compares them)
// ======================================================================================================================================================================
typedef struct { const char *name; uint32_t xyz[3]; } n48x_override;
static const n48x_override n48x_overrides[] = {
    { "sum_rgba_columns", { 32, 1, 1 } },
    { "sum_rgba_rows",    { 32, 1, 1 } },
    { "write_tex",        {  8, 8, 1 } },
};
#define N48X_NOVERRIDES (sizeof n48x_overrides / sizeof n48x_overrides[0])
// The nominal threadgroup size for the kernel named `name`, or NULL (the translator's default 64,1,1).
static inline const uint32_t *n48x_local_for(const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; i < N48X_NOVERRIDES; i++) if (strcmp(n48x_overrides[i].name, name) == 0) return n48x_overrides[i].xyz;
    return NULL;
}

// ======================================================================================================================================================================
// 3. The cache key and the paths (section 1.4)
// ======================================================================================================================================================================
static inline void n48x_hex(char *out, const uint8_t *p, size_t n) {
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) { out[2 * i] = d[p[i] >> 4]; out[2 * i + 1] = d[p[i] & 15]; }
    out[2 * n] = 0;
}
// sha256 over the override table as the lines "name=x,y,z\n" in table order: a change to the table is a new key.
static inline void n48x_override_hash(uint8_t out[CC_SHA256_DIGEST_LENGTH]) {
    CC_SHA256_CTX c; CC_SHA256_Init(&c);
    for (size_t i = 0; i < N48X_NOVERRIDES; i++) {
        char l[160]; const int n = snprintf(l, sizeof l, "%s=%u,%u,%u\n", n48x_overrides[i].name, n48x_overrides[i].xyz[0], n48x_overrides[i].xyz[1], n48x_overrides[i].xyz[2]);
        CC_SHA256_Update(&c, l, (CC_LONG)n);
    }
    CC_SHA256_Final(out, &c);
}
// K: the first 16 hex digits of sha256 over: "n48x-1", the build UUID of libn48xlate, the identity of the reader library, the hash of the override table, kern.osversion.
// readerId is the reader's LC_UUID when it is known from a loaded image, or (a reader in the dyld shared cache has no file and is not loaded at lookup time) the shared cache's UUID, which pins
// every library in it, GPUCompiler's included. out needs 17 bytes.
static inline void n48x_key(char out[17], const uint8_t xlUuid[16], const uint8_t readerId[16], const uint8_t ovHash[32], const char *osversion) {
    CC_SHA256_CTX c; CC_SHA256_Init(&c);
    CC_SHA256_Update(&c, N48X_KEY_TAG, (CC_LONG)(sizeof N48X_KEY_TAG));   // includes the NUL: a fixed delimiter
    CC_SHA256_Update(&c, xlUuid, 16);
    CC_SHA256_Update(&c, readerId, 16);
    CC_SHA256_Update(&c, ovHash, 32);
    const char *os = osversion ? osversion : "";
    CC_SHA256_Update(&c, os, (CC_LONG)strlen(os));
    uint8_t d[CC_SHA256_DIGEST_LENGTH]; CC_SHA256_Final(d, &c);
    n48x_hex(out, d, 8);
}
static inline int n48x_sha_ok(const char *s) {
    if (!s) return 0;
    for (int i = 0; i < 64; i++) { const char c = s[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0; }
    return s[64] == 0;
}
static inline int n48x_key_ok(const char *k) {
    if (!k) return 0;
    for (int i = 0; i < 16; i++) { const char c = k[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0; }
    return k[16] == 0;
}
// ---- build 18 (P3): the cache key of a LINKED translation ----
// The same entry function linked to different functions is a different program (the dependency decides the output: n48xlate/tests/linked.rs), so the key is
//   sha256( "n48x-link-1\n" + entrySha(64 hex) + "\n" + for each dependency, sorted by (symbol, sha) with exact duplicates dropped: symbol + "\0" + sha(64 hex) + "\n" ).
// The order the client listed the functions in, and a function listed twice, do not change the key; a different function, a different name, an added or a removed dependency do. 0 = ok, else out is empty.
typedef struct { const char *sym; const char *sha; } n48x_lkpair;
static inline int n48x_link_cmp(const void *a, const void *b) {
    const n48x_lkpair *x = (const n48x_lkpair *)a, *y = (const n48x_lkpair *)b;
    const int c = strcmp(x->sym, y->sym);
    return c ? c : strcmp(x->sha, y->sha);
}
static inline int n48x_link_sha(char out[65], const char *entrySha, size_t n, const char *const *syms, const char *const *shas) {
    out[0] = 0;
    if (!n48x_sha_ok(entrySha) || n > 4096) return -1;
    n48x_lkpair *v = (n48x_lkpair *)calloc(n ? n : 1, sizeof *v);
    if (!v) return -1;
    for (size_t i = 0; i < n; i++) { if (!syms[i] || !syms[i][0] || !n48x_sha_ok(shas[i])) { free(v); return -1; } v[i].sym = syms[i]; v[i].sha = shas[i]; }
    qsort(v, n, sizeof *v, n48x_link_cmp);
    CC_SHA256_CTX c; CC_SHA256_Init(&c);
    CC_SHA256_Update(&c, "n48x-link-1\n", 12);
    CC_SHA256_Update(&c, entrySha, 64); CC_SHA256_Update(&c, "\n", 1);
    for (size_t i = 0; i < n; i++) {
        if (i && !n48x_link_cmp(&v[i], &v[i - 1])) continue;
        CC_SHA256_Update(&c, v[i].sym, (CC_LONG)strlen(v[i].sym)); CC_SHA256_Update(&c, "\0", 1); CC_SHA256_Update(&c, v[i].sha, 64); CC_SHA256_Update(&c, "\n", 1);
    }
    uint8_t d[CC_SHA256_DIGEST_LENGTH]; CC_SHA256_Final(d, &c);
    n48x_hex(out, d, 32);
    free(v);
    return 0;
}
// <userCacheDir>/com.navi48.xlate  (userCacheDir is confstr(_CS_DARWIN_USER_CACHE_DIR), which ends with '/')
static inline size_t n48x_parent_path(char *out, size_t n, const char *userCacheDir) {
    if (!out || n == 0) return 0;
    out[0] = 0;
    if (!userCacheDir || !userCacheDir[0]) return 0;
    const size_t dl = strlen(userCacheDir);
    const int w = snprintf(out, n, "%s%s" N48X_CACHE_SUB, userCacheDir, userCacheDir[dl - 1] == '/' ? "" : "/");
    if (w <= 0 || (size_t)w >= n) { out[0] = 0; return 0; }
    return (size_t)w;
}
// <userCacheDir>/com.navi48.xlate/<K>
static inline size_t n48x_dir_path(char *out, size_t n, const char *userCacheDir, const char *key) {
    if (!out || n == 0) return 0;
    out[0] = 0;
    if (!n48x_key_ok(key)) return 0;
    char p[N48X_PATH_MAX];
    if (!n48x_parent_path(p, sizeof p, userCacheDir)) return 0;
    const int w = snprintf(out, n, "%s/%s", p, key);
    if (w <= 0 || (size_t)w >= n) { out[0] = 0; return 0; }
    return (size_t)w;
}
// <dir>/<sha><ext>  with ext one of .spv .meta.json .fail .inflight .crash
#define N48X_EXT_SPV      ".spv"
#define N48X_EXT_META     ".meta.json"
#define N48X_EXT_FAIL     ".fail"
#define N48X_EXT_INFLIGHT ".inflight"
#define N48X_EXT_CRASH    ".crash"
#define N48X_EXT_RETRY    ".retry"   // One leftover .inflight marker (the process was quit, killed, or crashed); one more attempt is allowed
#define N48X_EXT_VARY     ".vary"   // The stage's varyings (location + name), under the PLAIN sha of its bitcode
static inline size_t n48x_file_path(char *out, size_t n, const char *dir, const char *sha, const char *ext) {
    if (!out || n == 0) return 0;
    out[0] = 0;
    if (!dir || !n48x_sha_ok(sha) || !ext) return 0;
    const int w = snprintf(out, n, "%s/%s%s", dir, sha, ext);
    if (w <= 0 || (size_t)w >= n) { out[0] = 0; return 0; }
    return (size_t)w;
}

// ---- the cache directory: created 0700, lstat-checked (a real directory owned by the caller, never a symlink), old keys removed (section 1.4) ----
// mkdir (EEXIST is fine), then lstat: only a real directory owned by euid passes. 0 = ok.
static inline int n48x_mkdir_checked(const char *path) {
    if (mkdir(path, 0700) != 0 && errno != EEXIST) return -1;
    struct stat st;
    if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode) || st.st_uid != geteuid()) return -1;
    return 0;
}
// Removes every key directory under parent except `keep`: plain files (lstat) are unlinked, then rmdir. A symlink, or anything that is not a real directory of ours, is left alone and never followed.
// Returns the number of directories removed.
static inline int n48x_remove_old_keys(const char *parent, const char *keep) {
    DIR *d = opendir(parent);
    if (!d) return 0;
    int removed = 0; struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *nm = e->d_name;
        if (!strcmp(nm, ".") || !strcmp(nm, "..") || !strcmp(nm, keep)) continue;
        char sub[N48X_PATH_MAX]; struct stat st;
        if (snprintf(sub, sizeof sub, "%s/%s", parent, nm) >= (int)sizeof sub) continue;
        if (lstat(sub, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode) || st.st_uid != geteuid()) continue;
        DIR *sd = opendir(sub);
        if (!sd) continue;
        struct dirent *f;
        while ((f = readdir(sd)) != NULL) {
            if (!strcmp(f->d_name, ".") || !strcmp(f->d_name, "..")) continue;
            char fp[N48X_PATH_MAX + 300]; struct stat fs;
            if (snprintf(fp, sizeof fp, "%s/%s", sub, f->d_name) >= (int)sizeof fp) continue;
            if (lstat(fp, &fs) == 0 && S_ISREG(fs.st_mode)) (void)unlink(fp);
        }
        closedir(sd);
        if (rmdir(sub) == 0) removed++;
    }
    closedir(d);
    return removed;
}
// parent + parent/<key> exist and pass the checks, and old keys are gone. 0 = ready.
static inline int n48x_prepare_dirs(const char *parent, const char *dir, const char *key) {
    if (n48x_mkdir_checked(parent) != 0) return -1;
    if (n48x_mkdir_checked(dir) != 0) return -1;
    (void)n48x_remove_old_keys(parent, key);
    return 0;
}
// roadmap-4k160 Metal 33: can THIS process create, write and remove a file in dir? A directory can exist, be ours and pass every lstat check
// while the process's sandbox still denies writing into it: Chromium's GPU process may read the user cache directory but not write it, so
// every translation stopped at "cannot create the crash marker" and fell back (Edge 157, 2026-11-10). 1 = writable, 0 = not.
static inline int n48x_dir_writable(const char *dir) {
    char probe[N48X_PATH_MAX];
    const int w = snprintf(probe, sizeof probe, "%s/.n48w.%d", dir ? dir : "", (int)getpid());
    if (!dir || !dir[0] || w <= 0 || (size_t)w >= sizeof probe) return 0;
    // (B1) the probe performs the SAME sequence as n48x_write_atomic (create 0644, write, close, rename over a name, unlink),
    // so a sandbox that allows creating but denies the rename is caught here and the fallback directory is used instead.
    char moved[N48X_PATH_MAX + 4];
    const int w2 = snprintf(moved, sizeof moved, "%s.r", probe);
    if (w2 <= 0 || (size_t)w2 >= sizeof moved) return 0;
    (void)unlink(moved);
    const int fd = open(probe, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (fd < 0) return errno == EEXIST ? (unlink(probe) == 0) : 0;
    const ssize_t n = write(fd, "1", 1);
    const int c = close(fd);
    const int r = rename(probe, moved);
    const int u = unlink(r == 0 ? moved : probe);
    return n == 1 && c == 0 && r == 0 && u == 0;
}
// The second parent for a sandboxed process: <user temp dir>/TemporaryItems/ - the one place Chromium's GPU sandbox (sandbox/policy/mac/gpu.sb)
// lets a GPU process create, write and unlink files. out gets "<temp>/TemporaryItems/" (with the slash); 0 when temp is empty or too long.
static inline size_t n48x_sandbox_cache_base(char *out, size_t n, const char *userTempDir) {
    if (!out || !n || !userTempDir || !userTempDir[0]) return 0;
    const size_t dl = strlen(userTempDir);
    const int w = snprintf(out, n, "%s%sTemporaryItems/", userTempDir, userTempDir[dl - 1] == '/' ? "" : "/");
    return (w > 0 && (size_t)w < n) ? (size_t)w : 0;
}

// ======================================================================================================================================================================
// 4. Size caps (section 1.5)
// ======================================================================================================================================================================
static inline int n48x_air_size_ok(size_t n) { return n >= 4 && n <= N48X_MAX_AIR; }
static inline int n48x_ll_size_ok(size_t n)  { return n >= 1 && n <= N48X_MAX_LL; }
static inline int n48x_spv_size_ok(size_t n) { return n >= 20 && (n & 3u) == 0 && n <= N48X_MAX_SPV; }
static inline int n48x_meta_size_ok(size_t n) { return n >= 2 && n <= N48X_MAX_META; }

// ======================================================================================================================================================================
// 5. The crash-marker state machine (section 1.7)
// ======================================================================================================================================================================
#define N48X_PL_TRANSLATE          0   // nothing is known against this sha: write the marker and translate
#define N48X_PL_SKIP_CRASH         1   // <sha>.crash: a translation of this sha killed a process before; never again under this key
#define N48X_PL_SKIP_FAIL          2   // <sha>.fail: the translator refused it before
#define N48X_PL_SKIP_LIVE          3   // <sha>.inflight of a live process
#define N48X_PL_PROMOTE_THEN_SKIP  4   // <sha>.inflight of a DEAD process: the first one becomes <sha>.retry (translated once more), a second one <sha>.crash (skipped)
static inline int n48x_plan(int hasCrash, int hasFail, int hasInflight, int inflightAlive) {
    if (hasCrash) return N48X_PL_SKIP_CRASH;
    if (hasInflight) return inflightAlive ? N48X_PL_SKIP_LIVE : N48X_PL_PROMOTE_THEN_SKIP;
    if (hasFail) return N48X_PL_SKIP_FAIL;
    return N48X_PL_TRANSLATE;
}
static inline int n48x_pid_alive(long pid) {
    if (pid <= 0) return 0;
    if (kill((pid_t)pid, 0) == 0) return 1;
    return errno == EPERM;   // exists, not ours
}
static inline int n48x_exists(const char *path) { struct stat st; return lstat(path, &st) == 0; }
// Reads the pid out of a marker; -1 when the file is unreadable or holds no number (a marker nobody can vouch for counts as DEAD: the translation that wrote it cannot be known to be running).
static inline long n48x_marker_pid(const char *path) {
    char b[32]; const int fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return -1;
    const ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0) return -1;
    b[n] = 0;
    char *e = NULL; const long v = strtol(b, &e, 10);
    return (e && e != b) ? v : -1;
}
// One sha's state in dir -> plan. Promotes a dead marker to .crash (rename, no link followed: both names are ours in a directory we own).
static inline int n48x_probe(const char *dir, const char *sha) {
    char crash[N48X_PATH_MAX], fail[N48X_PATH_MAX], infl[N48X_PATH_MAX];
    if (!n48x_file_path(crash, sizeof crash, dir, sha, N48X_EXT_CRASH) || !n48x_file_path(fail, sizeof fail, dir, sha, N48X_EXT_FAIL) || !n48x_file_path(infl, sizeof infl, dir, sha, N48X_EXT_INFLIGHT)) return N48X_PL_SKIP_CRASH;   // unusable names: never translate
    const int hasInfl = n48x_exists(infl);
    const int alive = hasInfl ? n48x_pid_alive(n48x_marker_pid(infl)) : 0;
    const int plan = n48x_plan(n48x_exists(crash), n48x_exists(fail), hasInfl, alive);
    if (plan == N48X_PL_PROMOTE_THEN_SKIP) {
        // The FIRST leftover marker of a sha is not proof of a crash: a game that is quit or killed while it translates
        // leaves one too (found in Rise of the Tomb Raider: two shaders stayed on the magenta fallback for good after the game had been killed
        // during loading: coloured rectangles in the picture). It becomes <sha>.retry and the sha is translated once more; a second leftover
        // marker of the same sha becomes <sha>.crash as before.
        char retry[N48X_PATH_MAX];
        if (n48x_file_path(retry, sizeof retry, dir, sha, N48X_EXT_RETRY) && !n48x_exists(retry) && rename(infl, retry) == 0) return N48X_PL_TRANSLATE;
        if (rename(infl, crash) != 0) (void)unlink(infl);
    }
    return plan;
}
// Creates <sha>.inflight with O_EXCL (mode 0600) holding the pid. 0 = created, 1 = already exists, -1 = error.
// If a newer sibling process rotated the shared parent cache directory via n48x_remove_old_keys while this process was already running,
// re-create our own key directory (0700, lstat-checked) on ENOENT instead of stranding new shaders on code 7 / FALLBACK magenta.
static inline int n48x_marker_create(const char *dir, const char *sha) {
    char infl[N48X_PATH_MAX];
    if (!n48x_file_path(infl, sizeof infl, dir, sha, N48X_EXT_INFLIGHT)) return -1;
    int fd = open(infl, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0 && errno == ENOENT && n48x_mkdir_checked(dir) == 0)
        fd = open(infl, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return errno == EEXIST ? 1 : -1;
    char b[32]; const int n = snprintf(b, sizeof b, "%d\n", (int)getpid());
    const ssize_t w = write(fd, b, (size_t)n);
    const int c = close(fd);
    if (w != n || c != 0) { (void)unlink(infl); return -1; }
    return 0;
}
static inline void n48x_marker_remove(const char *dir, const char *sha) {
    char infl[N48X_PATH_MAX];
    if (n48x_file_path(infl, sizeof infl, dir, sha, N48X_EXT_INFLIGHT)) (void)unlink(infl);
}
// The first miss in a process: every leftover marker in dir whose process is dead becomes <sha>.retry (its first) or <sha>.crash (a second one). Returns how many were handled.
static inline int n48x_sweep(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    int n = 0; struct dirent *e;
    const size_t el = sizeof N48X_EXT_INFLIGHT - 1;
    while ((e = readdir(d)) != NULL) {
        const size_t l = strlen(e->d_name);
        if (l != 64 + el || strcmp(e->d_name + 64, N48X_EXT_INFLIGHT) != 0) continue;
        char sha[65]; memcpy(sha, e->d_name, 64); sha[64] = 0;
        if (!n48x_sha_ok(sha)) continue;
        if (n48x_probe(dir, sha) == N48X_PL_PROMOTE_THEN_SKIP) n++;
    }
    closedir(d);
    return n;
}

// ======================================================================================================================================================================
// 6. The size cap and the least-recently-used trim (section 1.4)
// ======================================================================================================================================================================
typedef struct { char sha[65]; int64_t mtime; uint64_t bytes; } n48x_ent;   // one entry per sha: its newest modification time and the bytes of its .meta.json + .spv + .fail
typedef struct { int64_t mtime; size_t idx; } n48x_ord;
static inline int n48x_ord_cmp(const void *a, const void *b) {
    const n48x_ord *x = (const n48x_ord *)a, *y = (const n48x_ord *)b;
    if (x->mtime != y->mtime) return x->mtime < y->mtime ? -1 : 1;
    return x->idx < y->idx ? -1 : (x->idx > y->idx ? 1 : 0);
}
// Fills del[i] = 1 for the entries to remove: nothing while the total is within capBytes, else the oldest entries until the total is at or below 80% of the cap. Returns how many.
static inline size_t n48x_trim_select(const n48x_ent *e, size_t n, uint64_t capBytes, unsigned char *del) {
    uint64_t total = 0;
    for (size_t i = 0; i < n; i++) { del[i] = 0; total += e[i].bytes; }
    if (total <= capBytes) return 0;
    const uint64_t target = capBytes / 10u * 8u;
    n48x_ord *o = (n48x_ord *)malloc((n ? n : 1) * sizeof *o);
    if (!o) return 0;
    for (size_t i = 0; i < n; i++) { o[i].mtime = e[i].mtime; o[i].idx = i; }
    qsort(o, n, sizeof *o, n48x_ord_cmp);
    size_t k = 0;
    for (size_t j = 0; j < n && total > target; j++) { del[o[j].idx] = 1; total -= e[o[j].idx].bytes; k++; }
    free(o);
    return k;
}
// Executes the trim on one cache directory. Plain files only (lstat); .crash / .inflight markers are never counted and never removed. Returns the number of shas removed.
static inline int n48x_ent_cmp(const void *a, const void *b) { return memcmp(((const n48x_ent *)a)->sha, ((const n48x_ent *)b)->sha, 64); }
// One pass over a cache directory: the bytes of its .meta.json / .spv / .fail files (the quantity the cap is about). No grouping.
static inline uint64_t n48x_dir_bytes(const char *dir) {
    DIR *d = opendir(dir); if (!d) return 0;
    uint64_t total = 0; struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *nm = de->d_name; const size_t l = strlen(nm);
        if (l < 65 || nm[64] != '.') continue;
        const char *ext = nm + 64;
        if (strcmp(ext, N48X_EXT_SPV) && strcmp(ext, N48X_EXT_META) && strcmp(ext, N48X_EXT_FAIL)) continue;
        char p[N48X_PATH_MAX]; struct stat st;
        if (snprintf(p, sizeof p, "%s/%s", dir, nm) >= (int)sizeof p || lstat(p, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        total += (uint64_t)st.st_size;
    }
    closedir(d);
    return total;
}
static inline size_t n48x_trim_dir(const char *dir, uint64_t capBytes) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    size_t cap = 256, n = 0; n48x_ent *e = (n48x_ent *)malloc(cap * sizeof *e);
    if (!e) { closedir(d); return 0; }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {   // One entry per FILE first (was a linear search per file: 14000 shaders = 10^8 string compares, a second of CPU per trim)
        const char *nm = de->d_name; const size_t l = strlen(nm);
        if (l < 65 || nm[64] != '.') continue;
        const char *ext = nm + 64;
        if (strcmp(ext, N48X_EXT_SPV) && strcmp(ext, N48X_EXT_META) && strcmp(ext, N48X_EXT_FAIL)) continue;
        char sha[65]; memcpy(sha, nm, 64); sha[64] = 0;
        if (!n48x_sha_ok(sha)) continue;
        char p[N48X_PATH_MAX]; struct stat st;
        if (snprintf(p, sizeof p, "%s/%s", dir, nm) >= (int)sizeof p || lstat(p, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (n == cap) { n48x_ent *g = (n48x_ent *)realloc(e, cap * 2 * sizeof *e); if (!g) break; e = g; cap *= 2; }
        memcpy(e[n].sha, sha, 65); e[n].mtime = (int64_t)st.st_mtimespec.tv_sec; e[n].bytes = (uint64_t)st.st_size; n++;
    }
    closedir(d);
    if (n > 1) {   // then one entry per sha: sorted by name, neighbours merged (newest time, summed bytes)
        qsort(e, n, sizeof *e, n48x_ent_cmp);
        size_t m = 0;
        for (size_t i = 1; i < n; i++) {
            if (!memcmp(e[m].sha, e[i].sha, 64)) { if (e[i].mtime > e[m].mtime) e[m].mtime = e[i].mtime; e[m].bytes += e[i].bytes; }
            else e[++m] = e[i];
        }
        n = m + 1;
    }
    unsigned char *del = (unsigned char *)calloc(n ? n : 1, 1);
    size_t removed = 0;
    if (del && n48x_trim_select(e, n, capBytes, del)) {
        for (size_t i = 0; i < n; i++) if (del[i]) {
            static const char *const exts[] = { N48X_EXT_META, N48X_EXT_SPV, N48X_EXT_FAIL, N48X_EXT_VARY };
            for (size_t x = 0; x < 4; x++) { char p[N48X_PATH_MAX]; struct stat st; if (n48x_file_path(p, sizeof p, dir, e[i].sha, exts[x]) && lstat(p, &st) == 0 && S_ISREG(st.st_mode)) (void)unlink(p); }
            removed++;
        }
    }
    free(del); free(e);
    return removed;
}
// The trim after a translation, without scanning the directory every time. The directory's size is measured once per process
// (and again after a trim), then kept up to date with the bytes each translation adds; the full trim runs only when that total is above
// the cap. Before, every translated shader was followed by a scan of the whole directory (42000 files in Rise of the Tomb Raider's cache,
// about a second on the single translation thread), so in a new scene the shaders waited behind the scans.
static inline size_t n48x_trim_maybe(const char *dir, uint64_t capBytes, uint64_t addedBytes) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static char known[N48X_PATH_MAX]; static uint64_t total; static int valid;
    size_t removed = 0;
    pthread_mutex_lock(&mu);
    if (!valid || strcmp(known, dir) != 0) { total = n48x_dir_bytes(dir); snprintf(known, sizeof known, "%s", dir); valid = 1; }   // includes the files just written
    else total += addedBytes;
    if (total > capBytes) { removed = n48x_trim_dir(dir, capBytes); valid = 0; }
    pthread_mutex_unlock(&mu);
    return removed;
}
// Modification time touched on a cache hit (the caller does it once per sha per process).
static inline void n48x_touch(const char *path) { (void)utimes(path, NULL); }

// ======================================================================================================================================================================
// 7. Mach-O UUID of an image in memory (the translator library is read from its file; a loaded reader through dladdr)
// ======================================================================================================================================================================
static inline int n48x_macho_uuid(const void *mh, size_t avail, uint8_t out[16]) {
    if (!mh || avail < sizeof(struct mach_header_64)) return 0;
    const struct mach_header_64 *h = (const struct mach_header_64 *)mh;
    if (h->magic != MH_MAGIC_64) return 0;
    const uint8_t *p = (const uint8_t *)mh + sizeof *h;
    size_t left = avail - sizeof *h; if (left > h->sizeofcmds) left = h->sizeofcmds;
    for (uint32_t i = 0; i < h->ncmds; i++) {
        if (left < sizeof(struct load_command)) return 0;
        const struct load_command *lc = (const struct load_command *)p;
        if (lc->cmdsize < sizeof *lc || lc->cmdsize > left) return 0;
        if (lc->cmd == LC_UUID && lc->cmdsize >= sizeof(struct uuid_command)) { memcpy(out, ((const struct uuid_command *)lc)->uuid, 16); return 1; }
        p += lc->cmdsize; left -= lc->cmdsize;
    }
    return 0;
}
// LC_UUID of the thin 64-bit Mach-O file at path (reads the first 64 KiB; the load commands of a dylib are far smaller).
static inline int n48x_file_uuid(const char *path, uint8_t out[16]) {
    const int fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return 0;
    uint8_t *b = (uint8_t *)malloc(65536);
    if (!b) { close(fd); return 0; }
    const ssize_t n = pread(fd, b, 65536, 0);
    close(fd);
    const int ok = n > 0 && n48x_macho_uuid(b, (size_t)n, out);
    free(b);
    return ok;
}

// ======================================================================================================================================================================
// 8. The worker thread (section 1.5): created with a 64 MiB stack
// ======================================================================================================================================================================
static inline int n48x_spawn(pthread_t *t, void *(*fn)(void *), void *arg, size_t stackBytes) {
    pthread_attr_t a;
    if (pthread_attr_init(&a) != 0) return -1;
    int rc = pthread_attr_setstacksize(&a, stackBytes);
    if (rc == 0) { (void)pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); rc = pthread_create(t, &a, fn, arg); }
    pthread_attr_destroy(&a);
    return rc;
}

// ======================================================================================================================================================================
// 9. Small file helpers: atomic install, read
// ======================================================================================================================================================================
// <path>.tmp<pid> (created 0644) -> rename. 0 = installed.
// roadmap-4k160 Metal 34 (B1): the file is CREATED with mode 0644 instead of 0600 + fchmod. Chromium's GPU sandbox (gpu.sb) allows
// file-write-create / -data / -unlink in TemporaryItems but NOT file-write-mode, so the fchmod failed and every Edge translation ended
// with "cannot write the meta file" (Metal 33, 179 times). fchmod now runs only when a strict umask changed the mode, and is best
// effort: the cache is read back by the same user, so 0600 is still correct.
static inline int n48x_write_atomic(const char *path, const void *data, size_t n) {
    char tmp[N48X_PATH_MAX + 32];
    if (snprintf(tmp, sizeof tmp, "%s.tmp%d", path, (int)getpid()) >= (int)sizeof tmp) return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
    if (fd < 0 && errno == ENOENT) {
        const char *sl = strrchr(path, '/');
        if (sl && sl > path && (size_t)(sl - path) < N48X_PATH_MAX) {
            char pdir[N48X_PATH_MAX]; memcpy(pdir, path, (size_t)(sl - path)); pdir[sl - path] = 0;
            if (n48x_mkdir_checked(pdir) == 0) fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
        }
    }
    if (fd < 0) return -1;
    const char *p = (const char *)data; size_t left = n; int ok = 1;
    while (left) { const ssize_t w = write(fd, p, left); if (w <= 0) { ok = 0; break; } p += w; left -= (size_t)w; }
    struct stat st_;
    if (ok && fstat(fd, &st_) == 0 && (st_.st_mode & 0777) != 0644) (void)fchmod(fd, 0644);   // best effort (umask only)
    if (close(fd) != 0) ok = 0;
    if (!ok || rename(tmp, path) != 0) { (void)unlink(tmp); return -1; }
    return 0;
}
__attribute__((format(printf, 3, 0))) static inline void n48x_set_err(char *err, size_t n, const char *fmt, const char *a) { if (err && n) snprintf(err, n, fmt, a ? a : ""); }

// ======================================================================================================================================================================
// 10. Dependencies of one translation (the reader and the translator), so tests can inject fakes and the real ones are loaded lazily
// ======================================================================================================================================================================
typedef struct { const char *symbol; const uint8_t *air; size_t airLen; } n48x_ldep;       // a linked dependency as the caller has it: logical name + AIR bitcode
typedef struct { const char *symbol; const char *ll; size_t llLen; } n48x_ldep_ll;           // ... after the reader: name + LLVM text
typedef struct {
    void *ctx;
    // Bitcode -> LLVM text (malloc'ed by the reader; release with free_text). 0 = ok.
    int (*air_to_text)(void *ctx, const uint8_t *air, size_t n, char **text, size_t *len, char *err, size_t errn);
    void (*free_text)(void *ctx, char *text);
    // LLVM text -> SPIR-V + trimmed meta (the library's n48x_translate). 0 ok, 1 refused, 2 panic caught, 3 bad arguments.
    int (*translate)(void *ctx, const char *ll, size_t llLen, const uint32_t *local, uint8_t **spv, size_t *spvLen, uint8_t **meta, size_t *metaLen, char *err, size_t errn);
    void (*release)(void *ctx, uint8_t *p, size_t n);
    // build 18 (P3): LLVM text + the authored dependencies' text -> SPIR-V + meta (the library's n48x_translate_linked). Same codes as translate. NULL = linked translation unavailable.
    int (*translate_linked)(void *ctx, const char *ll, size_t llLen, const uint32_t *local, const n48x_ldep_ll *deps, size_t nd, uint8_t **spv, size_t *spvLen, uint8_t **meta, size_t *metaLen, char *err, size_t errn);
    // The raster sample count for the next translation on the calling (worker) thread, 0 = none. NULL = the library has no such entry.
    void (*set_rsc)(void *ctx, uint32_t rsc);
    // Bitcode -> LLVM text of the module AFTER LLVM's loop-simplify pass (see n48x_spv_flattened). NULL = the reader cannot run passes.
    int (*air_to_text_simplified)(void *ctx, const uint8_t *air, size_t n, char **text, size_t *len, char *err, size_t errn);
    // The same with a pass LEVEL (1 = loop-simplify, 2 = LLVM's CFG structurizer, see N48X_PASSES_2). NULL = level 1 only, through the entry above.
    int (*air_to_text_level)(void *ctx, const uint8_t *air, size_t n, int level, char **text, size_t *len, char *err, size_t errn);
    // LLVM text -> the library's COMPLETE reflection JSON (n48x_translate_reflected_v1; the SPIR-V it also makes is dropped). NULL = the library has no such entry.
    int (*reflect)(void *ctx, const char *ll, size_t llLen, uint8_t **meta, size_t *metaLen, char *err, size_t errn);
} n48x_deps;

// Metal links a vertex output to a fragment input by its NAME ("user(TEXCOORD1)"), the translator numbers each stage's
// varyings on its own, in declaration order (Location 0, 1, ...). A fragment function that reads only SOME of the outputs (every pixel shader
// of an engine that converts HLSL) then reads the wrong ones: Rise of the Tomb Raider's final copy sampled with the first output instead of the
// texture coordinate and the whole picture was the texel at one corner: black. The trimmed .meta.json has no varyings, the complete reflection
// has (location, name, type_name, user_semantic). This returns a malloc'ed copy of the reflection's "varyings" array text ("[...]"), or NULL.
// The array is the one at depth 2: {"schema_version":1,...,"reflection":{...,"varyings":[...]}}.
static inline char *n48x_vary_extract(const uint8_t *js, size_t n, size_t *outLen) {
    static const char key[] = "\"varyings\":[";
    const size_t kl = sizeof key - 1;
    int depth = 0; size_t i = 0;
    while (i < n) {
        const uint8_t c = js[i];
        if (c == '"') {
            if (depth == 2 && n - i >= kl && memcmp(js + i, key, kl) == 0) {
                const size_t a = i + kl - 1; size_t j = a; int d = 0, in = 0;
                for (; j < n; j++) {
                    const uint8_t x = js[j];
                    if (in) { if (x == '\\') j++; else if (x == '"') in = 0; continue; }
                    if (x == '"') in = 1; else if (x == '[' || x == '{') d++; else if (x == ']' || x == '}') { if (--d == 0) break; }
                }
                if (j >= n) return NULL;
                const size_t l = j - a + 1; char *o = (char *)malloc(l + 1);
                if (!o) return NULL;
                memcpy(o, js + a, l); o[l] = 0; if (outLen) *outLen = l;
                return o;
            }
            for (i++; i < n && js[i] != '"'; i++) if (js[i] == '\\') i++;   // skip the string
            i++; continue;
        }
        if (c == '{' || c == '[') depth++; else if (c == '}' || c == ']') depth--;
        i++;
    }
    return NULL;
}
// One function's varyings: reader, complete reflection, the array text. *out is malloc'ed. N48X_OK or a code (the message in err).
static inline int n48x_vary_job(const n48x_deps *dp, const uint8_t *air, size_t airLen, char **out, size_t *outLen, char *err, size_t errn) {
    *out = NULL; if (outLen) *outLen = 0;
    if (!dp || !dp->air_to_text || !dp->free_text || !dp->release || !dp->reflect) { if (err && errn) snprintf(err, errn, "the translator library has no complete reflection"); return N48X_E_UNAVAILABLE; }
    char *text = NULL; size_t tl = 0; char why[200]; why[0] = 0;
    if (dp->air_to_text(dp->ctx, air, airLen, &text, &tl, why, sizeof why) != 0 || !text) { if (err && errn) snprintf(err, errn, "reader: %s", why); return N48X_E_READER; }
    uint8_t *meta = NULL; size_t ml = 0;
    const int tr = dp->reflect(dp->ctx, text, tl, &meta, &ml, why, sizeof why);
    dp->free_text(dp->ctx, text);
    if (tr != 0 || !meta) { if (err && errn) snprintf(err, errn, "translator code %d: %s", tr, why); return N48X_E_REFUSED; }
    *out = n48x_vary_extract(meta, ml, outLen);
    dp->release(dp->ctx, meta, ml);
    if (!*out) { if (err && errn) snprintf(err, errn, "the reflection has no varyings array"); return N48X_E_IO; }
    return N48X_OK;
}

// The module as LLVM text (for the binding reflection of a stripped library, n48_airrefl.h). *out is malloc'ed.
static inline int n48x_airtext_job(const n48x_deps *dp, const uint8_t *air, size_t airLen, char **out, size_t *outLen, char *err, size_t errn) {
    *out = NULL; if (outLen) *outLen = 0;
    if (!dp || !dp->air_to_text || !dp->free_text) { if (err && errn) snprintf(err, errn, "the translator library has no reader"); return N48X_E_UNAVAILABLE; }
    char *text = NULL; size_t tl = 0; char why[200]; why[0] = 0;
    if (dp->air_to_text(dp->ctx, air, airLen, &text, &tl, why, sizeof why) != 0 || !text) { if (err && errn) snprintf(err, errn, "reader: %s", why); return N48X_E_READER; }
    char *copy = (char *)malloc(tl + 1);
    if (copy) { memcpy(copy, text, tl); copy[tl] = 0; }
    dp->free_text(dp->ctx, text);
    if (!copy) return N48X_E_IO;
    *out = copy; if (outLen) *outLen = tl;
    return N48X_OK;
}

// Is this module the translator's FLATTENED control flow? When its structured tier refuses a function (one refused
// shape is enough: a loop left by a break from nested ifs, "selection:nested-exit-bypass"), the translator emits one dispatcher loop with a
// switch over the basic blocks. Every value then lives across that loop; measured on the card with the tiled light-culling kernel of Rise of
// the Tomb Raider: 181 ms for 200x113 threadgroups with NO lights (0.1 ms once structured), which runs into the kernel driver's job
// time limit and loses the context. The signature: at most one OpLoopMerge and an OpSwitch with at least 8 targets.
static inline int n48x_spv_flattened(const uint8_t *spv, size_t bytes) {
    if (!spv || bytes < 20 || (bytes & 3)) return 0;
    const size_t nw = bytes / 4; size_t i = 5; unsigned loops = 0, big = 0;
    while (i < nw) {
        uint32_t w; memcpy(&w, spv + 4 * i, 4);
        const uint32_t op = w & 0xffffu, wc = w >> 16;
        if (!wc || wc > nw - i) return 0;
        if (op == 246u) loops++;
        else if (op == 251u && wc >= 3u + 2u * 8u) big = 1;
        i += wc;
    }
    return big && loops <= 1;
}

// ---- the crash-test hook: compiled in only with -DN48X_TESTHOOKS (test-xlate.c); the shipped bundle has none ----
#ifdef N48X_TESTHOOKS
#define N48X_HOOK_AFTER_MARKER() do { const char *h_ = getenv("N48X_TEST_EXIT_AFTER_MARKER"); if (h_ && h_[0] == '1') _exit(77); } while (0)
#else
#define N48X_HOOK_AFTER_MARKER() do { } while (0)
#endif

// One translation, run on the worker (or directly by a test). Order matters and is pinned by test-xlate.c:
//   caps -> plan against the markers -> write <sha>.inflight (O_EXCL) -> bitcode to text -> text cap -> translate -> caps -> .meta.json -> .spv -> remove the marker -> trim.
// A refusal (reader, translator, a cap) writes <sha>.fail; an I/O problem writes nothing. The marker is removed on every path that returns (a crash leaves it: that is the point).
static inline int n48x_translate_job_x(const n48x_deps *dp, const char *dir, const char *sha, const char *fname, const uint8_t *air, size_t airLen, const n48x_ldep *ld, size_t nld, char *err, size_t errn) {
    if (err && errn) err[0] = 0;
    if (!dp || !dp->air_to_text || !dp->translate || !dp->free_text || !dp->release) return N48X_E_UNAVAILABLE;
    if (!n48x_air_size_ok(airLen) || !air) { n48x_set_err(err, errn, "bitcode size outside 4 bytes .. 4 MiB%s", ""); return N48X_E_CAP; }
    if (!n48x_sha_ok(sha) || !dir || !dir[0]) { n48x_set_err(err, errn, "bad sha or directory%s", ""); return N48X_E_IO; }
    // Dir "mem:<key>" = the memory-only store (n48_xmem.h). Same order and the same refusals; no crash markers (a crash
    // takes the store with it), no trim (a put over the store's cap fails like a write that fails).
    const int mem = n48xm_is(dir);
    char mname[N48XM_NAME_MAX];
    if (mem) {
        if (n48xm_name(mname, sizeof mname, sha, N48X_EXT_SPV) && n48xm_has(n48xm_shared(), mname)) return N48X_OK;
        if (n48xm_name(mname, sizeof mname, sha, N48X_EXT_FAIL) && n48xm_has(n48xm_shared(), mname)) { n48x_set_err(err, errn, "the translator refused this shader before (in this process)%s", ""); return N48X_E_SKIP_FAIL; }
    } else
    {   // P4 (build 16): a repeat of a translation that has already been installed (a caller that missed the running job by a hair) is answered, not run again: the .spv is written LAST, so its presence means the pair is complete
        char done[N48X_PATH_MAX]; struct stat dst;
        if (n48x_file_path(done, sizeof done, dir, sha, N48X_EXT_SPV) && lstat(done, &dst) == 0 && S_ISREG(dst.st_mode)) return N48X_OK;
    }
    if (!mem) switch (n48x_probe(dir, sha)) {
    case N48X_PL_SKIP_CRASH: case N48X_PL_PROMOTE_THEN_SKIP: n48x_set_err(err, errn, "a translation of this shader crashed a process before (.crash)%s", ""); return N48X_E_SKIP_CRASH;
    case N48X_PL_SKIP_FAIL:  n48x_set_err(err, errn, "the translator refused this shader before (.fail)%s", ""); return N48X_E_SKIP_FAIL;
    case N48X_PL_SKIP_LIVE:  n48x_set_err(err, errn, "another process is translating this shader%s", ""); return N48X_E_SKIP_LIVE;
    default: break;
    }
    const int mk = mem ? 0 : n48x_marker_create(dir, sha);
    if (mk == 1) { n48x_set_err(err, errn, "another process is translating this shader%s", ""); return N48X_E_SKIP_LIVE; }
    if (mk != 0) { n48x_set_err(err, errn, "cannot create the crash marker%s", ""); return N48X_E_IO; }
    N48X_HOOK_AFTER_MARKER();
    char path[N48X_PATH_MAX], failPath[N48X_PATH_MAX], why[512]; why[0] = 0;
    (void)n48x_file_path(failPath, sizeof failPath, dir, sha, N48X_EXT_FAIL);
    char *text = NULL; size_t tl = 0; uint8_t *spv = NULL, *meta = NULL; size_t sl = 0, ml = 0; int rc = N48X_OK;
    n48x_ldep_ll *dl = NULL; char **dtext = NULL; size_t ndt = 0;
    if (dp->air_to_text(dp->ctx, air, airLen, &text, &tl, why, sizeof why) != 0 || !text) { rc = N48X_E_READER; goto refused; }
    if (!n48x_ll_size_ok(tl)) { snprintf(why, sizeof why, "LLVM text of %zu bytes is outside the cap", tl); rc = N48X_E_CAP; goto refused; }
    if (nld) {   // build 18 (P3): every dependency goes through the SAME reader as the entry; the library then sanitises each one like the entry
        if (!dp->translate_linked || nld > N48X_MAX_DEPS || !ld) { snprintf(why, sizeof why, "linked translation unavailable or too many dependencies (%zu)", nld); rc = N48X_E_UNAVAILABLE; goto refused; }
        dl = (n48x_ldep_ll *)calloc(nld, sizeof *dl); dtext = (char **)calloc(nld, sizeof *dtext);
        if (!dl || !dtext) { snprintf(why, sizeof why, "out of memory"); rc = N48X_E_IO; goto refused; }
        size_t tot = tl;
        for (size_t i = 0; i < nld; i++) {
            char *t = NULL; size_t l = 0;
            if (!ld[i].symbol || !ld[i].symbol[0] || !n48x_air_size_ok(ld[i].airLen) || !ld[i].air) { snprintf(why, sizeof why, "dependency %zu: bad name or bitcode size", i); rc = N48X_E_CAP; goto refused; }
            if (dp->air_to_text(dp->ctx, ld[i].air, ld[i].airLen, &t, &l, why, sizeof why) != 0 || !t) { rc = N48X_E_READER; goto refused; }
            dtext[ndt++] = t; tot += l;
            if (!n48x_ll_size_ok(l) || tot > N48X_MAX_LL) { snprintf(why, sizeof why, "LLVM text of the dependencies (%zu bytes) is outside the cap", tot); rc = N48X_E_CAP; goto refused; }
            dl[i].symbol = ld[i].symbol; dl[i].ll = t; dl[i].llLen = l;
        }
    }
    {
        const uint32_t *loc = n48x_local_for(fname);
        const int tr = nld ? dp->translate_linked(dp->ctx, text, tl, loc, dl, nld, &spv, &sl, &meta, &ml, why, sizeof why)
                           : dp->translate(dp->ctx, text, tl, loc, &spv, &sl, &meta, &ml, why, sizeof why);
        dp->free_text(dp->ctx, text); text = NULL;
        int tr2 = tr;
        // Metal 144 / 146: a refused shader, or one that came out as the flattened dispatcher loop (correct, but far too slow on the GPU: Rise of
        // the Tomb Raider's kernels took 0.7 - 0.9 s per command buffer), is translated again from the module after LLVM passes, level by level:
        //   1  loop-simplify                                     enough for the light-culling kernels
        //   2  lowerswitch, fix-irreducible, unify-loop-exits, structurizecfg   LLVM's own CFG structurizer (Metal 146: the two kernels level 1 leaves flattened)
        // A level's result is used only when it is a structured module; otherwise the first result stays, so a shader that translated well
        // before is translated exactly as before. Linked translations take part since Metal 146: the passes run on the entry module, the
        // dependencies keep their plain text.
        for (int lvl = 1; lvl <= 2 && (tr2 != 0 || n48x_spv_flattened(spv, sl)); lvl++) {
            if (!(dp->air_to_text_level || (lvl == 1 && dp->air_to_text_simplified))) break;
            char *t2 = NULL; size_t l2 = 0; char why2[512]; why2[0] = 0;
            const int pr = dp->air_to_text_level ? dp->air_to_text_level(dp->ctx, air, airLen, lvl, &t2, &l2, why2, sizeof why2)
                                                 : dp->air_to_text_simplified(dp->ctx, air, airLen, &t2, &l2, why2, sizeof why2);
            if (pr == 0 && t2 && n48x_ll_size_ok(l2)) {
                uint8_t *spv2 = NULL, *meta2 = NULL; size_t sl2 = 0, ml2 = 0;
                const int r2 = nld ? dp->translate_linked(dp->ctx, t2, l2, loc, dl, nld, &spv2, &sl2, &meta2, &ml2, why2, sizeof why2)
                                   : dp->translate(dp->ctx, t2, l2, loc, &spv2, &sl2, &meta2, &ml2, why2, sizeof why2);
                if (r2 == 0 && spv2 && meta2 && !n48x_spv_flattened(spv2, sl2)) {
                    os_log(OS_LOG_DEFAULT, "Navi48Metal: Metal 146 pass level %d USED for %{public}s (first attempt %{public}s; %zu -> %zu bytes of SPIR-V)", lvl, sha, tr != 0 ? "refused" : "flattened", sl, sl2);
                    if (spv) dp->release(dp->ctx, spv, sl);
                    if (meta) dp->release(dp->ctx, meta, ml);
                    spv = spv2; sl = sl2; meta = meta2; ml = ml2; tr2 = 0; why[0] = 0;
                } else {
                    os_log(OS_LOG_DEFAULT, "Navi48Metal: Metal 146 pass level %d not used for %{public}s (%{public}s)", lvl, sha, r2 != 0 ? why2 : "still flattened");
                    if (spv2) dp->release(dp->ctx, spv2, sl2);
                    if (meta2) dp->release(dp->ctx, meta2, ml2);
                }
            } else os_log(OS_LOG_DEFAULT, "Navi48Metal: Metal 146 pass level %d could not run for %{public}s (%{public}s)", lvl, sha, why2);
            if (t2) dp->free_text(dp->ctx, t2);
        }
        for (size_t i = 0; i < ndt; i++) dp->free_text(dp->ctx, dtext[i]);
        ndt = 0; free(dl); free(dtext); dl = NULL; dtext = NULL;
        if (tr2 != 0) { rc = N48X_E_REFUSED; goto refused; }
    }
    if (!n48x_spv_size_ok(sl) || !n48x_meta_size_ok(ml)) { snprintf(why, sizeof why, "SPIR-V %zu bytes / meta %zu bytes outside the caps", sl, ml); rc = N48X_E_CAP; goto refused; }
    {   // (B2) a module that would not pass the reader's check is never installed (a .fail records why instead)
        char bad[200];
        if (!n48_spv_valid(spv, sl, bad, sizeof bad)) { snprintf(why, sizeof why, "the translator produced an invalid module: %s", bad); rc = N48X_E_REFUSED; goto refused; }
    }
    // .meta.json FIRST, .spv LAST: the lookup keys on the .spv, so a reader that sees it always finds the meta.
    if (mem) {
        if (!n48xm_name(mname, sizeof mname, sha, N48X_EXT_META) || n48xm_put(n48xm_shared(), mname, meta, ml) != 0) { rc = N48X_E_IO; snprintf(why, sizeof why, "cannot keep the meta in memory (store full?)"); goto done; }
        if (!n48xm_name(mname, sizeof mname, sha, N48X_EXT_SPV) || n48xm_put(n48xm_shared(), mname, spv, sl) != 0) { rc = N48X_E_IO; snprintf(why, sizeof why, "cannot keep the spv in memory (store full?)"); goto done; }
        goto done;
    }
    if (!n48x_file_path(path, sizeof path, dir, sha, N48X_EXT_META) || n48x_write_atomic(path, meta, ml) != 0) { rc = N48X_E_IO; snprintf(why, sizeof why, "cannot write the meta file"); goto done; }
    if (!n48x_file_path(path, sizeof path, dir, sha, N48X_EXT_SPV) || n48x_write_atomic(path, spv, sl) != 0) { rc = N48X_E_IO; snprintf(why, sizeof why, "cannot write the spv file"); goto done; }
    goto done;
refused:
    if (text) { dp->free_text(dp->ctx, text); text = NULL; }
    for (size_t i = 0; i < ndt; i++) dp->free_text(dp->ctx, dtext[i]);
    free(dl); free(dtext); dl = NULL; dtext = NULL; ndt = 0;
    if (mem) { if (n48xm_name(mname, sizeof mname, sha, N48X_EXT_FAIL)) (void)n48xm_put(n48xm_shared(), mname, why, strlen(why)); }
    else (void)n48x_write_atomic(failPath, why, strlen(why));
done:
    if (spv) dp->release(dp->ctx, spv, sl);
    if (meta) dp->release(dp->ctx, meta, ml);
    if (!mem) n48x_marker_remove(dir, sha);
    if (rc == N48X_OK && !mem) (void)n48x_trim_maybe(dir, N48X_CACHE_CAP, (uint64_t)ml + (uint64_t)sl);
    if (err && errn && why[0]) snprintf(err, errn, "%s", why);
    return rc;
}
// The unlinked job (every caller before build 18).
static inline int n48x_translate_job(const n48x_deps *dp, const char *dir, const char *sha, const char *fname, const uint8_t *air, size_t airLen, char *err, size_t errn) {
    return n48x_translate_job_x(dp, dir, sha, fname, air, airLen, NULL, 0, err, errn);
}

// ======================================================================================================================================================================
// 11. The reader: Apple's LLVM from the OS (section 1.1, option A)
// ======================================================================================================================================================================
typedef struct {
    void *h; char path[N48X_PATH_MAX];
    void *(*ContextCreate)(void);
    void (*ContextDispose)(void *);
    void (*ContextSetDiagnosticHandler)(void *, void (*)(void *, void *), void *);
    void *(*CreateMemoryBufferWithMemoryRangeCopy)(const char *, size_t, const char *);
    void (*DisposeMemoryBuffer)(void *);
    int (*ParseBitcodeInContext2)(void *, void *, void **);
    char *(*PrintModuleToString)(void *);
    void (*DisposeModule)(void *);
    void (*DisposeMessage)(char *);
    char *(*GetDiagInfoDescription)(void *);
    void (*SetOpaquePointers)(void *, int);   // OPTIONAL 11th symbol, llvm::LLVMContext::setOpaquePointers(bool) const (LLVM 15/16's public C++ method, exported by GPUCompiler's libLLVM): see n48x_reader_bind
    // Metal 144, all OPTIONAL: the new pass manager's C entry (LLVMRunPasses) and its options, for the loop-simplify retry.
    void *(*RunPasses)(void *module, const char *passes, void *targetMachine, void *options);
    void *(*CreatePassBuilderOptions)(void);
    void (*DisposePassBuilderOptions)(void *);
    void (*ConsumeError)(void *);
} n48x_reader;

static inline int n48x_reader_bind(n48x_reader *r, void *h) {
#define N48X_SYM(F) do { *(void **)&r->F = dlsym(h, "LLVM" #F); if (!r->F) return 0; } while (0)
    N48X_SYM(ContextCreate); N48X_SYM(ContextDispose); N48X_SYM(ContextSetDiagnosticHandler); N48X_SYM(CreateMemoryBufferWithMemoryRangeCopy); N48X_SYM(DisposeMemoryBuffer);
    N48X_SYM(ParseBitcodeInContext2); N48X_SYM(PrintModuleToString); N48X_SYM(DisposeModule); N48X_SYM(DisposeMessage); N48X_SYM(GetDiagInfoDescription);
#undef N48X_SYM
    // Apple's GPUCompiler LLVM is an older LLVM that prints TYPED pointers (`%struct._sampler_t addrspace(2)*`, `bitcast ... to ...` constants) unless the context is switched to opaque pointers before
    // the module is read; the translator reads LLVM 23's text (`ptr addrspace(2)`). The switch is the public C++ method, found by its mangled name; a library without it (an LLVM 17+, which is
    // opaque-only, or a future OS) simply prints what it prints.
    *(void **)&r->SetOpaquePointers = dlsym(h, "_ZNK4llvm11LLVMContext17setOpaquePointersEb");
    *(void **)&r->RunPasses = dlsym(h, "LLVMRunPasses"); *(void **)&r->CreatePassBuilderOptions = dlsym(h, "LLVMCreatePassBuilderOptions");
    *(void **)&r->DisposePassBuilderOptions = dlsym(h, "LLVMDisposePassBuilderOptions"); *(void **)&r->ConsumeError = dlsym(h, "LLVMConsumeError");
    r->h = h;
    return 1;
}
static inline int n48x_num_desc(const void *a, const void *b) {
    const unsigned long x = strtoul(*(const char *const *)a, NULL, 10), y = strtoul(*(const char *const *)b, NULL, 10);
    return x < y ? 1 : (x > y ? -1 : 0);
}
// Candidate paths, in order: Versions/Current, then every numeric Versions/<n>/ directory (highest first). Returns the count (<= max).
static inline size_t n48x_reader_candidates(const char *base, char out[][N48X_PATH_MAX], size_t max) {
    size_t n = 0;
    if (n < max) snprintf(out[n++], N48X_PATH_MAX, "%s/Current/Libraries/libLLVM.dylib", base);
    DIR *d = opendir(base);
    if (!d) return n;
    char *names[64]; size_t nn = 0; struct dirent *e;
    while ((e = readdir(d)) != NULL && nn < 64) {
        const char *s = e->d_name; size_t i = 0;
        if (!*s) continue;
        while (s[i] >= '0' && s[i] <= '9') i++;
        if (s[i] != 0 || i == 0 || i > 12) continue;
        names[nn++] = strdup(s);
    }
    closedir(d);
    qsort(names, nn, sizeof names[0], n48x_num_desc);
    for (size_t i = 0; i < nn; i++) { if (n < max) snprintf(out[n++], N48X_PATH_MAX, "%s/%s/Libraries/libLLVM.dylib", base, names[i]); free(names[i]); }
    return n;
}
// override != NULL: only that path (tests; the bundle honours it for N48M_ALLOW root tools only). Otherwise the candidates under base. 0 = loaded.
static inline int n48x_reader_load(n48x_reader *r, const char *base, const char *override, char *err, size_t errn) {
    memset(r, 0, sizeof *r);
    char cand[16][N48X_PATH_MAX]; size_t n = 0;
    if (override && override[0]) { snprintf(cand[0], N48X_PATH_MAX, "%s", override); n = 1; }
    else n = n48x_reader_candidates(base, cand, 16);
    for (size_t i = 0; i < n; i++) {
        void *h = dlopen(cand[i], RTLD_NOW | RTLD_LOCAL);
        if (!h) continue;
        if (n48x_reader_bind(r, h)) { snprintf(r->path, sizeof r->path, "%s", cand[i]); return 0; }
        dlclose(h);
    }
    n48x_set_err(err, errn, "no usable LLVM bitcode reader (%s)", override && override[0] ? override : base);
    return -1;
}
typedef struct { const n48x_reader *r; char msg[256]; } n48x_diag;
static inline void n48x_diag_cb(void *info, void *opaque) {
    n48x_diag *d = (n48x_diag *)opaque;
    if (d->msg[0] || !info) return;
    char *s = d->r->GetDiagInfoDescription(info);
    if (s) { snprintf(d->msg, sizeof d->msg, "%s", s); d->r->DisposeMessage(s); }
}
#include "n48_glir_impl.inc"   // M84: loaded only for GLIR, never for ordinary AIR
#define N48X_PASSES_2 "function(lowerswitch,fix-irreducible,unify-loop-exits,structurizecfg)"   /* Metal 146: what LLVM's GPU back ends run to get a structured CFG */
#define N48X_SIMPLIFY_PASSES "function(loop-simplify)"   /* dedicated preheaders, exits and a single latch per loop: what the translator's structured tier accepts */
static inline int n48x_reader_can_simplify(const n48x_reader *r) { return r && r->RunPasses && r->CreatePassBuilderOptions && r->DisposePassBuilderOptions; }
static inline int n48x_reader_print_x(const n48x_reader *r, const uint8_t *air, size_t n, int simplify, char **text, size_t *len, char *err, size_t errn) {
    if (n48glir_is(air, n)) { if (simplify) { *text = NULL; *len = 0; n48x_set_err(err, errn, "no pass runs on GLIR%s", ""); return -1; } return n48glir_to_text(air, n, text, len, err, errn); }
    if (simplify && !n48x_reader_can_simplify(r)) { *text = NULL; *len = 0; n48x_set_err(err, errn, "this LLVM has no LLVMRunPasses%s", ""); return -1; }
    *text = NULL; *len = 0;
    n48x_diag dg; dg.r = r; dg.msg[0] = 0;
    void *ctx = r->ContextCreate();
    if (!ctx) { n48x_set_err(err, errn, "LLVMContextCreate failed%s", ""); return -1; }
    if (r->SetOpaquePointers) r->SetOpaquePointers(ctx, 1);   // before anything is read into the context
    r->ContextSetDiagnosticHandler(ctx, n48x_diag_cb, &dg);
    void *buf = r->CreateMemoryBufferWithMemoryRangeCopy((const char *)air, n, "air");
    void *mod = NULL; int rc = -1;
    int passFailed = 0;
    if (buf && r->ParseBitcodeInContext2(ctx, buf, &mod) == 0 && mod && simplify) {   // Metal 144
        void *opts = r->CreatePassBuilderOptions();
        const char *passes = simplify >= 2 ? N48X_PASSES_2 : N48X_SIMPLIFY_PASSES;   // `simplify` is the pass level
        void *e = opts ? r->RunPasses(mod, passes, NULL, opts) : (void *)1;
        if (e) { passFailed = 1; if (opts && r->ConsumeError) r->ConsumeError(e); n48x_set_err(err, errn, "LLVM refused the passes %s", passes); }
        if (opts) r->DisposePassBuilderOptions(opts);
    }
    if (passFailed) { /* nothing is printed */ }
    else if (buf && mod) {
        char *s = r->PrintModuleToString(mod);
        if (s) {
            const size_t l = strlen(s);
            char *copy = (char *)malloc(l + 1);   // the library's string is released with LLVMDisposeMessage; hand out our own so the caller frees it with free()
            if (copy) { memcpy(copy, s, l + 1); *text = copy; *len = l; rc = 0; }
            r->DisposeMessage(s);
        }
    } else n48x_set_err(err, errn, "bitcode not readable: %s", dg.msg[0] ? dg.msg : "parse failed");
    if (mod) r->DisposeModule(mod);
    if (buf) r->DisposeMemoryBuffer(buf);
    r->ContextDispose(ctx);
    return rc;
}
static inline int n48x_reader_print(const n48x_reader *r, const uint8_t *air, size_t n, char **text, size_t *len, char *err, size_t errn) { return n48x_reader_print_x(r, air, n, 0, text, len, err, errn); }

// ======================================================================================================================================================================
// 12. The translator library (Resources/libn48xlate.dylib)
// ======================================================================================================================================================================
typedef struct {
    void *h;
    uint32_t (*abi_version)(void);
    int (*translate)(const uint8_t *, size_t, const uint32_t *, uint8_t **, size_t *, uint8_t **, size_t *, char *, size_t);
    void (*freep)(uint8_t *, size_t);
    int (*translate_linked)(const uint8_t *, size_t, const uint32_t *, const void *, size_t, uint8_t **, size_t *, uint8_t **, size_t *, char *, size_t);   // build 18 (P3), ABI 2
    void (*set_rsc)(uint32_t);   // Optional (n48x_set_raster_sample_count)
    int (*translate_reflected)(const uint8_t *, size_t, const uint32_t *, uint8_t **, size_t *, uint8_t **, size_t *, char *, size_t);   // Optional (n48x_translate_reflected_v1)
} n48x_xlib;
static inline int n48x_xlib_load(n48x_xlib *x, const char *path, char *err, size_t errn) {
    memset(x, 0, sizeof *x);
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) { n48x_set_err(err, errn, "cannot load the translator library %s", path); return -1; }
    *(void **)&x->abi_version = dlsym(h, "n48x_abi_version");
    *(void **)&x->translate = dlsym(h, "n48x_translate");
    *(void **)&x->freep = dlsym(h, "n48x_free");
    *(void **)&x->translate_linked = dlsym(h, "n48x_translate_linked");
    *(void **)&x->set_rsc = dlsym(h, "n48x_set_raster_sample_count");   // Optional
    *(void **)&x->translate_reflected = dlsym(h, "n48x_translate_reflected_v1");   // Optional
    if (!x->abi_version || !x->translate || !x->freep || !x->translate_linked) { dlclose(h); memset(x, 0, sizeof *x); n48x_set_err(err, errn, "the translator library lacks the n48x_* entry points: %s", path); return -1; }
    if (x->abi_version() != N48X_ABI_VERSION) { dlclose(h); memset(x, 0, sizeof *x); n48x_set_err(err, errn, "the translator library has an unknown ABI version: %s", path); return -1; }
    x->h = h;
    return 0;
}

typedef struct { n48x_reader rd; n48x_xlib xl; } n48x_real;
static inline int n48x_real_air_to_text(void *c, const uint8_t *air, size_t n, char **t, size_t *l, char *e, size_t en) { return n48x_reader_print(&((n48x_real *)c)->rd, air, n, t, l, e, en); }
static inline int n48x_real_air_to_text_simplified(void *c, const uint8_t *air, size_t n, char **t, size_t *l, char *e, size_t en) { return n48x_reader_print_x(&((n48x_real *)c)->rd, air, n, 1, t, l, e, en); }
static inline int n48x_real_air_to_text_level(void *c, const uint8_t *air, size_t n, int level, char **t, size_t *l, char *e, size_t en) { return n48x_reader_print_x(&((n48x_real *)c)->rd, air, n, level < 1 ? 1 : level > 2 ? 2 : level, t, l, e, en); }
static inline void n48x_real_free_text(void *c, char *t) { (void)c; free(t); }
static inline int n48x_real_translate(void *c, const char *ll, size_t ll_len, const uint32_t *local, uint8_t **spv, size_t *sl, uint8_t **meta, size_t *ml, char *e, size_t en) {
    return ((n48x_real *)c)->xl.translate((const uint8_t *)ll, ll_len, local, spv, sl, meta, ml, e, en);
}
static inline void n48x_real_release(void *c, uint8_t *p, size_t n) { ((n48x_real *)c)->xl.freep(p, n); }
static inline int n48x_real_reflect(void *c, const char *ll, size_t ll_len, uint8_t **meta, size_t *ml, char *e, size_t en) {   // Metal 149
    n48x_real *r = (n48x_real *)c; uint8_t *spv = NULL; size_t sl = 0;
    const int rc = r->xl.translate_reflected((const uint8_t *)ll, ll_len, NULL, &spv, &sl, meta, ml, e, en);
    if (spv) r->xl.freep(spv, sl);
    return rc;
}
static inline void n48x_real_set_rsc(void *c, uint32_t rsc) { if (((n48x_real *)c)->xl.set_rsc) ((n48x_real *)c)->xl.set_rsc(rsc); }
// The library's N48xDep: { symbol, symbol_len, ll, ll_len }.
typedef struct { const uint8_t *symbol; size_t symbol_len; const uint8_t *ll; size_t ll_len; } n48x_cdep;
static inline int n48x_real_translate_linked(void *c, const char *ll, size_t ll_len, const uint32_t *local, const n48x_ldep_ll *deps, size_t nd, uint8_t **spv, size_t *sl, uint8_t **meta, size_t *ml, char *e, size_t en) {
    n48x_cdep *cd = (n48x_cdep *)calloc(nd ? nd : 1, sizeof *cd);
    if (!cd) { n48x_set_err(e, en, "out of memory%s", ""); return 3; }
    for (size_t i = 0; i < nd; i++) { cd[i].symbol = (const uint8_t *)deps[i].symbol; cd[i].symbol_len = strlen(deps[i].symbol); cd[i].ll = (const uint8_t *)deps[i].ll; cd[i].ll_len = deps[i].llLen; }
    const int rc = ((n48x_real *)c)->xl.translate_linked((const uint8_t *)ll, ll_len, local, cd, nd, spv, sl, meta, ml, e, en);
    free(cd);
    return rc;
}
// Loads both libraries (reader override only for tests / root tools). 0 = ready; dp is filled.
static inline int n48x_real_open(n48x_real *r, n48x_deps *dp, const char *gpucBase, const char *readerOverride, const char *xlPath, char *err, size_t errn) {
    memset(r, 0, sizeof *r);
    if (n48x_reader_load(&r->rd, gpucBase, readerOverride, err, errn) != 0) return -1;
    if (n48x_xlib_load(&r->xl, xlPath, err, errn) != 0) return -1;
    dp->ctx = r; dp->air_to_text = n48x_real_air_to_text; dp->free_text = n48x_real_free_text; dp->translate = n48x_real_translate; dp->release = n48x_real_release; dp->translate_linked = n48x_real_translate_linked;
    dp->set_rsc = r->xl.set_rsc ? n48x_real_set_rsc : NULL;
    dp->air_to_text_simplified = n48x_reader_can_simplify(&r->rd) ? n48x_real_air_to_text_simplified : NULL;   // Metal 144
    dp->air_to_text_level = n48x_reader_can_simplify(&r->rd) ? n48x_real_air_to_text_level : NULL;   // Metal 146
    dp->reflect = r->xl.translate_reflected ? n48x_real_reflect : NULL;   // Metal 149
    return 0;
}

// ======================================================================================================================================================================
// 13. The engine: one worker thread, jobs one at a time, the caller waits up to a deadline (section 1.5)
// ======================================================================================================================================================================
typedef struct n48x_job {
    struct n48x_job *next;
    char dir[N48X_PATH_MAX], sha[65], name[128];
    uint8_t *air; size_t airLen;
    n48x_ldep *deps; size_t nd;   // build 18 (P3): owned copies (name + bitcode) of the linked dependencies
    uint32_t rsc;                 // Raster sample count for this translation (0 = none); part of the caller's key, so jobs never mix
    int refs, done, rc; char err[256];
    int mode; char *out; size_t outLen;   // Mode 1 = a varyings job (n48x_vary_job): nothing is written, the array text comes back in out
} n48x_job;
typedef struct n48x_engine {
    pthread_mutex_t mu; pthread_cond_t cvWork, cvDone;
    n48x_job *head, *tail, *running;
    int started, tried, ready; size_t stack;
    n48x_deps deps; n48x_real real;
    int useReal; char gpucBase[N48X_PATH_MAX], readerOverride[N48X_PATH_MAX], xlPath[N48X_PATH_MAX];
    char sweptDir[N48X_PATH_MAX];
    char loadErr[256];
} n48x_engine;

// deps != NULL: use those (tests). deps == NULL: load the real reader and translator on the worker thread, on the first job. stack: the worker's stack size (N48X_WORKER_STACK in the bundle).
static inline void n48x_engine_init(n48x_engine *e, const n48x_deps *deps, const char *gpucBase, const char *readerOverride, const char *xlPath, size_t stack) {
    memset(e, 0, sizeof *e);
    pthread_mutex_init(&e->mu, NULL); pthread_cond_init(&e->cvWork, NULL); pthread_cond_init(&e->cvDone, NULL);
    e->stack = stack;
    if (deps) { e->deps = *deps; e->ready = 1; }
    else {
        e->useReal = 1;
        snprintf(e->gpucBase, sizeof e->gpucBase, "%s", gpucBase ? gpucBase : N48X_GPUC_BASE);
        snprintf(e->readerOverride, sizeof e->readerOverride, "%s", readerOverride ? readerOverride : "");
        snprintf(e->xlPath, sizeof e->xlPath, "%s", xlPath ? xlPath : "");
    }
}
static inline void n48x_job_unref(n48x_engine *e, n48x_job *j) {   // caller holds e->mu
    (void)e;
    if (--j->refs == 0) { for (size_t i = 0; i < j->nd; i++) { free((void *)j->deps[i].symbol); free((void *)j->deps[i].air); } free(j->deps); free(j->air); free(j->out); free(j); }
}
static inline void *n48x_worker_main(void *arg) {
    n48x_engine *e = (n48x_engine *)arg;
    pthread_mutex_lock(&e->mu);
    for (;;) {
        while (!e->head) pthread_cond_wait(&e->cvWork, &e->mu);
        n48x_job *j = e->head; e->head = j->next; if (!e->head) e->tail = NULL;
        e->running = j;
        if (!e->ready && !e->tried) {   // first job: load the reader and the translator, here, off the caller's thread
            e->tried = 1;
            pthread_mutex_unlock(&e->mu);
            const int lr = n48x_real_open(&e->real, &e->deps, e->gpucBase, e->readerOverride[0] ? e->readerOverride : NULL, e->xlPath, e->loadErr, sizeof e->loadErr);
            pthread_mutex_lock(&e->mu);
            e->ready = (lr == 0);
        }
        pthread_mutex_unlock(&e->mu);
        int rc;
        if (!e->ready) { rc = N48X_E_UNAVAILABLE; snprintf(j->err, sizeof j->err, "%s", e->loadErr[0] ? e->loadErr : "translator unavailable"); }
        else if (j->mode == 1) {   // Metal 149; Metal 233: a function asking air.get_num_samples is read for the pipeline's sample count (j->rsc)
            if (j->rsc && e->deps.set_rsc) e->deps.set_rsc(e->deps.ctx, j->rsc);
            rc = n48x_vary_job(&e->deps, j->air, j->airLen, &j->out, &j->outLen, j->err, sizeof j->err);
            if (j->rsc && e->deps.set_rsc) e->deps.set_rsc(e->deps.ctx, 0);
        }
        else if (j->mode == 2) rc = n48x_airtext_job(&e->deps, j->air, j->airLen, &j->out, &j->outLen, j->err, sizeof j->err);   // Metal 177
        else {
            if (strcmp(e->sweptDir, j->dir) != 0) { (void)n48x_sweep(j->dir); snprintf(e->sweptDir, sizeof e->sweptDir, "%s", j->dir); }   // the first miss in a directory: dead markers become .retry or .crash
            if (j->rsc && !e->deps.set_rsc) { rc = N48X_E_UNAVAILABLE; snprintf(j->err, sizeof j->err, "the translator library cannot take a raster sample count"); }
            else {
                if (e->deps.set_rsc) e->deps.set_rsc(e->deps.ctx, j->rsc);   // On this (worker) thread, for this job only
                rc = n48x_translate_job_x(&e->deps, j->dir, j->sha, j->name, j->air, j->airLen, j->deps, j->nd, j->err, sizeof j->err);
                if (e->deps.set_rsc && j->rsc) e->deps.set_rsc(e->deps.ctx, 0);
            }
        }
        pthread_mutex_lock(&e->mu);
        j->rc = rc; j->done = 1; e->running = NULL;
        pthread_cond_broadcast(&e->cvDone);
        n48x_job_unref(e, j);
    }
    return NULL;
}
static inline n48x_job *n48x_find_job(n48x_engine *e, const char *dir, const char *sha) {   // caller holds e->mu
    for (n48x_job *j = e->head; j; j = j->next) if (!strcmp(j->sha, sha) && !strcmp(j->dir, dir)) return j;
    if (e->running && !strcmp(e->running->sha, sha) && !strcmp(e->running->dir, dir)) return e->running;
    return NULL;
}
// Submits one translation and waits up to waitMs (0 = do not wait; the worker still finishes it and installs the result). A second request for a sha already queued or running shares that job.
// Returns the job's code, or N48X_E_TIMEOUT when the wait ran out. err (optional) gets a message.
static inline int n48x_engine_run_linked_rsc(n48x_engine *e, const char *dir, const char *sha, const char *fname, const uint8_t *air, size_t airLen, const n48x_ldep *ld, size_t nld, uint32_t rsc, int waitMs, char *err, size_t errn);
static inline int n48x_engine_run_linked(n48x_engine *e, const char *dir, const char *sha, const char *fname, const uint8_t *air, size_t airLen, const n48x_ldep *ld, size_t nld, int waitMs, char *err, size_t errn) {
    return n48x_engine_run_linked_rsc(e, dir, sha, fname, air, airLen, ld, nld, 0, waitMs, err, errn);
}
// The same with a raster sample count (rsc 0 = none). The caller's sha must already include rsc (Navi48Pipelines.m n48_rsc_key).
static inline int n48x_engine_run_linked_rsc(n48x_engine *e, const char *dir, const char *sha, const char *fname, const uint8_t *air, size_t airLen, const n48x_ldep *ld, size_t nld, uint32_t rsc, int waitMs, char *err, size_t errn) {
    if (err && errn) err[0] = 0;
    if (nld > N48X_MAX_DEPS || (nld && !ld)) { n48x_set_err(err, errn, "too many linked dependencies%s", ""); return N48X_E_CAP; }
    { size_t tot = 0; for (size_t i = 0; i < nld; i++) { tot += ld[i].airLen; if (!ld[i].symbol || !ld[i].symbol[0] || !n48x_air_size_ok(ld[i].airLen) || !ld[i].air || tot > N48X_MAX_DEP_AIR) { if (err && errn) snprintf(err, errn, "linked dependency %zu: bad name or bitcode outside the caps", i); return N48X_E_CAP; } } }
    if (!n48x_air_size_ok(airLen) || !air) { n48x_set_err(err, errn, "bitcode size outside 4 bytes .. 4 MiB%s", ""); return N48X_E_CAP; }
    if (!n48x_sha_ok(sha) || !dir || strlen(dir) >= N48X_PATH_MAX) return N48X_E_IO;
    pthread_mutex_lock(&e->mu);
    n48x_job *j = n48x_find_job(e, dir, sha);
    if (j) j->refs++;
    else {
        j = (n48x_job *)calloc(1, sizeof *j);
        uint8_t *copy = (uint8_t *)malloc(airLen);
        if (!j || !copy) { free(j); free(copy); pthread_mutex_unlock(&e->mu); return N48X_E_IO; }
        memcpy(copy, air, airLen);
        j->air = copy; j->airLen = airLen; j->refs = 2;   // the waiter and the worker
        if (nld) {   // build 18 (P3): the worker outlives the caller's arrays
            j->deps = (n48x_ldep *)calloc(nld, sizeof *j->deps);
            int bad = j->deps == NULL;
            for (size_t i = 0; i < nld && !bad; i++) {
                char *sy = strdup(ld[i].symbol); uint8_t *ab = (uint8_t *)malloc(ld[i].airLen);
                if (!sy || !ab) { free(sy); free(ab); bad = 1; break; }
                memcpy(ab, ld[i].air, ld[i].airLen); j->deps[i].symbol = sy; j->deps[i].air = ab; j->deps[i].airLen = ld[i].airLen; j->nd = i + 1;
            }
            if (bad) { j->refs = 1; n48x_job_unref(e, j); pthread_mutex_unlock(&e->mu); return N48X_E_IO; }
        }
        snprintf(j->dir, sizeof j->dir, "%s", dir); memcpy(j->sha, sha, 65); snprintf(j->name, sizeof j->name, "%s", fname ? fname : ""); j->rsc = rsc;
        if (!e->started) {
            pthread_t t;
            if (n48x_spawn(&t, n48x_worker_main, e, e->stack) != 0) { j->refs = 1; n48x_job_unref(e, j); pthread_mutex_unlock(&e->mu); return N48X_E_IO; }
            e->started = 1;
        }
        if (e->tail) e->tail->next = j; else e->head = j;
        e->tail = j;
        pthread_cond_signal(&e->cvWork);
    }
    int rc = N48X_E_TIMEOUT;
    if (waitMs > 0) {
        struct timeval tv; gettimeofday(&tv, NULL);
        struct timespec ts; ts.tv_sec = tv.tv_sec + waitMs / 1000; ts.tv_nsec = (long)tv.tv_usec * 1000 + (long)(waitMs % 1000) * 1000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        while (!j->done) { if (pthread_cond_timedwait(&e->cvDone, &e->mu, &ts) == ETIMEDOUT) break; }
    }
    if (j->done) { rc = j->rc; if (err && errn) snprintf(err, errn, "%s", j->err); }
    n48x_job_unref(e, j);
    pthread_mutex_unlock(&e->mu);
    return rc;
}
// One function's varyings (see n48x_vary_extract). sha: the plain sha-256 of the bitcode. Waits up to waitMs; *out is a malloc'ed copy of the array text.
#define N48X_VARY_DIR "vary:"   // the job's "directory": only a name that keeps these jobs apart from translations of the same sha
static inline int n48x_engine_run_mode(n48x_engine *e, int mode, const char *jobdir, const char *sha, const uint8_t *air, size_t airLen, uint32_t rsc, int waitMs, char **out, size_t *outLen, char *err, size_t errn) {
    if (err && errn) err[0] = 0;
    *out = NULL; if (outLen) *outLen = 0;
    if (!n48x_air_size_ok(airLen) || !air) { n48x_set_err(err, errn, "bitcode size outside 4 bytes .. 4 MiB%s", ""); return N48X_E_CAP; }
    if (!n48x_sha_ok(sha)) return N48X_E_IO;
    pthread_mutex_lock(&e->mu);
    n48x_job *j = n48x_find_job(e, jobdir, sha);
    if (j) j->refs++;
    else {
        j = (n48x_job *)calloc(1, sizeof *j);
        uint8_t *copy = (uint8_t *)malloc(airLen);
        if (!j || !copy) { free(j); free(copy); pthread_mutex_unlock(&e->mu); return N48X_E_IO; }
        memcpy(copy, air, airLen);
        j->air = copy; j->airLen = airLen; j->refs = 2; j->mode = mode; j->rsc = rsc;   // The caller's sha already names rsc
        snprintf(j->dir, sizeof j->dir, "%s", jobdir); memcpy(j->sha, sha, 65);
        if (!e->started) {
            pthread_t t;
            if (n48x_spawn(&t, n48x_worker_main, e, e->stack) != 0) { j->refs = 1; n48x_job_unref(e, j); pthread_mutex_unlock(&e->mu); return N48X_E_IO; }
            e->started = 1;
        }
        if (e->tail) e->tail->next = j; else e->head = j;
        e->tail = j;
        pthread_cond_signal(&e->cvWork);
    }
    int rc = N48X_E_TIMEOUT;
    if (waitMs > 0) {
        struct timeval tv; gettimeofday(&tv, NULL);
        struct timespec ts; ts.tv_sec = tv.tv_sec + waitMs / 1000; ts.tv_nsec = (long)tv.tv_usec * 1000 + (long)(waitMs % 1000) * 1000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        while (!j->done) { if (pthread_cond_timedwait(&e->cvDone, &e->mu, &ts) == ETIMEDOUT) break; }
    }
    if (j->done) {
        rc = j->rc; if (err && errn) snprintf(err, errn, "%s", j->err);
        if (rc == N48X_OK && j->out) { char *o = (char *)malloc(j->outLen + 1); if (o) { memcpy(o, j->out, j->outLen + 1); *out = o; if (outLen) *outLen = j->outLen; } else rc = N48X_E_IO; }
    }
    n48x_job_unref(e, j);
    pthread_mutex_unlock(&e->mu);
    return rc;
}
static inline int n48x_engine_run_vary(n48x_engine *e, const char *sha, const uint8_t *air, size_t airLen, uint32_t rsc, int waitMs, char **out, size_t *outLen, char *err, size_t errn) {
    return n48x_engine_run_mode(e, 1, N48X_VARY_DIR, sha, air, airLen, rsc, waitMs, out, outLen, err, errn);
}
#define N48X_AIRTEXT_DIR "<airtext>"
static inline int n48x_engine_run_airtext(n48x_engine *e, const char *sha, const uint8_t *air, size_t airLen, int waitMs, char **out, size_t *outLen, char *err, size_t errn) {
    return n48x_engine_run_mode(e, 2, N48X_AIRTEXT_DIR, sha, air, airLen, 0, waitMs, out, outLen, err, errn);
}
// The unlinked request (every caller before build 18).
static inline int n48x_engine_run(n48x_engine *e, const char *dir, const char *sha, const char *fname, const uint8_t *air, size_t airLen, int waitMs, char *err, size_t errn) {
    return n48x_engine_run_linked(e, dir, sha, fname, air, airLen, NULL, 0, waitMs, err, errn);
}

#endif /* N48_XLATE_H */
