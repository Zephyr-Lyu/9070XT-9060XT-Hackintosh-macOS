//
//  Navi48Pipelines.m — shader translation, linked functions, libraries, reflection, render and compute pipeline states.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

static struct {
    pthread_mutex_t mu;
    int gateDone, killed, envDirty;       // read once per process (never in WindowServer)
    int dirState;                         // 0 not set up, 1 ready, -1 unavailable (sticky)
    char dir[N48X_PATH_MAX];
    NSString *dirNS;
    int engineInit; n48x_engine eng; n48g_sync sw;
    int sandboxedDone, sandboxed;
} N48XL = { .mu = PTHREAD_MUTEX_INITIALIZER };
static NSMutableSet<NSString *> *n48x_logged, *n48x_touched, *n48x_timedout;   // guarded by N48XL.mu
static BOOL n48x_test_inproc(void) { const char *e = getenv("N48M_TEST_INPROC"); return n48_allow() && e && !strcmp(e, "1"); }
static void n48x_gate_read(void) {
    pthread_mutex_lock(&N48XL.mu);
    if (!N48XL.gateDone) {
        N48XL.gateDone = 1;
        if (!n48_is_ws()) {   // WindowServer never reads these: it never applies
            struct stat st; const int rc = stat(N48X_KILL_FILE, &st), er = errno;
            N48XL.killed = n48x_killed_from_stat(rc, er);
            N48XL.envDirty = n48x_env_dirty(*_NSGetEnviron());
            if (N48XL.killed) N48LOG("inproc: kill file " N48X_KILL_FILE " %s: in-process translation is OFF for this process", rc == 0 ? "exists" : "could not be read (fail closed)");
            if (N48XL.envDirty) N48LOG("inproc: a " N48X_ENV_PREFIX "* variable is set: in-process translation is OFF for this process");
        }
    }
    pthread_mutex_unlock(&N48XL.mu);
}
// Does this process translate in process? (n48_xlate.h n48x_applies; the admitted flag is set by n48_admit before any pipeline exists.)
BOOL n48x_active(void) {
    n48x_gate_read();
    return n48x_applies(n48_is_ws(), atomic_load(&n48_app_admitted), n48_allow(), n48x_test_inproc(), N48XL.killed, N48XL.envDirty) ? YES : NO;
}
static NSString *n48x_resources(void) { return [[NSBundle bundleForClass:[Navi48Device class]] resourcePath]; }
NSString *n48x_xlib_path(void) { return [n48x_resources() stringByAppendingPathComponent:@N48X_LIB_NAME]; }
// Sets up <user cache dir>/com.navi48.xlate/<K> once, after admission (never inside n48_spv_dirs' dispatch_once). Caller holds N48XL.mu.
static void n48x_setup_locked(void) {
    uint8_t xl[16], rd[16]; memset(rd, 0, sizeof rd);
    if (!n48x_file_uuid(n48x_xlib_path().fileSystemRepresentation, xl)) { N48XL.dirState = -1; N48LOG("inproc: %s is missing or has no LC_UUID: in-process translation is unavailable", N48X_LIB_NAME); return; }
    const char *rl = n48_allow() ? getenv("N48M_TEST_LLVM_LIB") : NULL;
    if (rl && rl[0]) { if (!n48x_file_uuid(rl, rd)) memset(rd, 0, sizeof rd); }
    else { uuid_t cu; if (_dyld_get_shared_cache_uuid(cu)) memcpy(rd, cu, 16); }   // the reader lives in the dyld shared cache (no file, not loaded yet): the cache's UUID pins it
    char osv[64] = ""; size_t osn = sizeof osv; if (sysctlbyname("kern.osversion", osv, &osn, NULL, 0) != 0) osv[0] = 0;
    uint8_t ov[CC_SHA256_DIGEST_LENGTH]; n48x_override_hash(ov);
    char key[17]; n48x_key(key, xl, rd, ov, osv);
    char ucd[1024]; ucd[0] = 0;
    const char *tu = n48_allow() ? getenv("N48M_TEST_USERCACHE") : NULL;
    if (tu && tu[0]) snprintf(ucd, sizeof ucd, "%s", tu);
    else { const size_t cn = confstr(_CS_DARWIN_USER_CACHE_DIR, ucd, sizeof ucd); if (cn == 0 || cn > sizeof ucd) ucd[0] = 0; }
    char parent[N48X_PATH_MAX];
    // An older Chromium GPU process (Electron 12) gets NO user cache directory from confstr (its sandbox blocks the lookup). Every GL
    // pipeline then failed ("GL pipeline translation failed") and WebGL drew magenta. Such a process now takes the same fallbacks as a
    // non-writable one below (TemporaryItems, then memory only). Kill: /private/tmp/n48m-nonoucd269.
    const BOOL noUcd = !n48x_parent_path(parent, sizeof parent, ucd) || !n48x_dir_path(N48XL.dir, sizeof N48XL.dir, ucd, key);
    if (noUcd) {
        struct stat kst;
        if (stat("/private/tmp/n48m-nonoucd269", &kst) == 0) { N48XL.dirState = -1; N48LOG("inproc: no user cache directory: in-process translation is unavailable"); return; }
        snprintf(N48XL.dir, sizeof N48XL.dir, "%s", "(no user cache directory)");
    }
    if (noUcd || n48x_prepare_dirs(parent, N48XL.dir, key) != 0 || !n48x_dir_writable(N48XL.dir)) {
        // roadmap-4k160 Metal 33: a sandboxed GPU process (Chromium's) can read the user cache directory but not write it, so every translation
        // stopped at "cannot create the crash marker". Its sandbox allows <user temp dir>/TemporaryItems: use that instead (same layout, same key).
        char tmpd[N48X_PATH_MAX], base[N48X_PATH_MAX]; const size_t tn = confstr(_CS_DARWIN_USER_TEMP_DIR, tmpd, sizeof tmpd);
        const char *first = N48XL.dir; char firstCopy[N48X_PATH_MAX]; snprintf(firstCopy, sizeof firstCopy, "%s", first);
        if (tn == 0 || tn > sizeof tmpd || !n48x_sandbox_cache_base(base, sizeof base, tmpd) || n48x_mkdir_checked(base) != 0 ||
            !n48x_parent_path(parent, sizeof parent, base) || !n48x_dir_path(N48XL.dir, sizeof N48XL.dir, base, key) ||
            n48x_prepare_dirs(parent, N48XL.dir, key) != 0 || !n48x_dir_writable(N48XL.dir)) {
            // A sandbox with no file-write rule at all (Firefox's GPU process). Translation used to be unavailable there, every
            // pipeline of its OpenGL context failed and Apple's GL layer drew with its software renderer. The results now stay in memory
            // (n48_xmem.h): the "directory" is the name mem:<key>, nothing is written, and each start of the process translates again.
            snprintf(N48XL.dir, sizeof N48XL.dir, N48XM_PREFIX "%s", key);
            N48XL.dirNS = [NSString stringWithUTF8String:N48XL.dir];
            N48XL.dirState = 1;
            N48LOG("inproc: enabled for %s, MEMORY ONLY (neither %s nor a TemporaryItems directory can be written: sandbox without file writes); key %s", getprogname(), firstCopy, key);
            return;
        }
        N48LOG("inproc: the cache directory %s is not writable in this process (sandbox?): using %s", firstCopy, N48XL.dir);
    }
    N48XL.dirNS = [NSString stringWithUTF8String:N48XL.dir];
    N48XL.dirState = 1;
    N48LOG("inproc: enabled for %s (%s); cache %s (key %s); reader: the OS's GPUCompiler libLLVM, loaded on the first miss", getprogname(), n48_is_ws() ? "WindowServer?!" : n48_allow() ? "root test" : "application", N48XL.dir, key);
}
// The user cache directory K, or nil (not applicable, or unavailable).
static NSString *n48x_user_dir(void) {
    if (!n48x_active()) return nil;
    pthread_mutex_lock(&N48XL.mu);
    if (N48XL.dirState == 0) n48x_setup_locked();
    NSString *r = N48XL.dirState == 1 ? N48XL.dirNS : nil;
    pthread_mutex_unlock(&N48XL.mu);
    return r;
}
static BOOL n48x_sandboxed(void) {
    pthread_mutex_lock(&N48XL.mu);
    if (!N48XL.sandboxedDone) { N48XL.sandboxed = sandbox_check(getpid(), NULL, 0) != 0; N48XL.sandboxedDone = 1; }
    const BOOL r = N48XL.sandboxed;
    pthread_mutex_unlock(&N48XL.mu);
    return r;
}
// One cache file's content, from a directory or from the memory-only store ("mem:<key>": the bytes are never freed, so no copy).
static BOOL n48x_dir_is_mem(NSString *dir) { return [dir hasPrefix:@N48XM_PREFIX]; }
static NSData *n48x_dir_read(NSString *dir, NSString *sha, const char *ext) {
    if (n48x_dir_is_mem(dir)) {
        char nm[N48XM_NAME_MAX]; const void *p = NULL; size_t l = 0;
        if (!n48xm_name(nm, sizeof nm, sha.UTF8String, ext) || !n48xm_get(n48xm_shared(), nm, &p, &l) || !l) return nil;
        return [NSData dataWithBytesNoCopy:(void *)p length:l freeWhenDone:NO];
    }
    return [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:[sha stringByAppendingString:@(ext)]]];
}
// A hit in the user cache refreshes the file's modification time once per sha per process (the trim is least-recently-used).
static void n48x_touch_hit(NSString *path, NSString *sha) {
    NSString *u = N48XL.dirNS; if (!u || ![path hasPrefix:u] || n48x_dir_is_mem(u)) return;
    pthread_mutex_lock(&N48XL.mu);
    if (!n48x_touched) n48x_touched = [NSMutableSet set];
    const BOOL first = ![n48x_touched containsObject:sha]; if (first) [n48x_touched addObject:sha];
    pthread_mutex_unlock(&N48XL.mu);
    if (first) { n48x_touch(path.fileSystemRepresentation); if ([path hasSuffix:@".spv"]) { NSString *m = [[path stringByDeletingPathExtension] stringByAppendingString:@".meta.json"]; n48x_touch(m.fileSystemRepresentation); } }
}
@implementation N48LinkCtx @end
static __thread N48LinkCtx * __unsafe_unretained n48_tl_lk[3];   // 0 vertex, 1 fragment, 2 kernel
static __thread void *n48_tl_keep[3];                             // the +1 that keeps n48_tl_lk[i] alive until it is replaced or the scope ends
void n48_lk_install(int slot, N48LinkCtx *c) {
    n48_rt_link_clear(slot); // M72: error follows the existing pipeline-creation scope
    if (n48_tl_keep[slot]) { CFRelease(n48_tl_keep[slot]); n48_tl_keep[slot] = NULL; }
    n48_tl_lk[slot] = nil;
    if (c) { n48_tl_keep[slot] = (void *)CFBridgingRetain(c); n48_tl_lk[slot] = c; }
}
void n48_lk_scope_end(n48_lkscope *sc) { n48v_clear(); (void)sc; for (int i = 0; i < 3; i++) n48_lk_install(i, nil); }
N48LinkCtx *n48_lk_for(id fn) { if (!fn) return nil; for (int i = 0; i < 3; i++) if (n48_tl_lk[i] && n48_tl_lk[i]->fn == fn) return n48_tl_lk[i]; return nil; }

// Translates one function's bitcode in process. YES = a result for it is installed (the caller retries its lookup); NO = not translated (the caller falls through to today's fallback).
// deadlineNs: the caller's wait ends then (the 3 s of n48_gate.h shared by the pipeline's functions); after N48G_SYNC_STRIKES consecutive timeouts the wait is OFF for the process (the job
// still runs and the hot-swap picks the result up).
BOOL n48x_translate_fn(id fn, const char *role, uint64_t deadlineNs) {
    NSString *dir = n48x_user_dir(); if (!dir) return NO;
    SEL sel = NSSelectorFromString(@"bitcodeData");
    NSData *bc = (fn && [fn respondsToSelector:sel]) ? ((NSData *(*)(id, SEL))objc_msgSend)(fn, sel) : nil;
    if (!bc.length) return NO;
    NSString *sha = n48_rsc_key(n48_sha256hex(bc), bc);   // The rsc-specific key when the function asks for the sample count
    uint32_t rsc = (n48_tl_rsc && n48_needs_rsc(bc)) ? n48_tl_rsc : 0;
    N48LinkCtx *lk = n48_lk_for(fn);   // build 18 (P3): a linked stage is translated with its dependencies and cached under the linked key
    if (lk) { sha = lk->lsha; rsc = 0; }
    NSString *name = [fn respondsToSelector:@selector(name)] ? [fn name] : @"";
    char spvp[N48X_PATH_MAX]; struct stat sb;
    if (n48x_dir_is_mem(dir)) { char nm[N48XM_NAME_MAX]; if (n48xm_name(nm, sizeof nm, sha.UTF8String, N48X_EXT_SPV) && n48xm_has(n48xm_shared(), nm)) return YES; }
    else
    if (n48x_file_path(spvp, sizeof spvp, dir.fileSystemRepresentation, sha.UTF8String, N48X_EXT_SPV) && stat(spvp, &sb) == 0 && S_ISREG(sb.st_mode)) return YES;   // installed meanwhile (another thread / process)
    pthread_mutex_lock(&N48XL.mu);
    if (!N48XL.engineInit) {
        const char *rl = n48_allow() ? getenv("N48M_TEST_LLVM_LIB") : NULL;
        n48x_engine_init(&N48XL.eng, NULL, NULL, rl, n48x_xlib_path().fileSystemRepresentation, N48X_WORKER_STACK);
        N48XL.engineInit = 1;
    }
    const int allowed = n48g_sync_allowed(&N48XL.sw) && ![n48x_timedout containsObject:sha];
    pthread_mutex_unlock(&N48XL.mu);
    const uint64_t now = n48_now();
    int waitMs = (allowed && deadlineNs > now) ? (int)((deadlineNs - now) / 1000000ull) : 0;
    if (waitMs > N48G_SYNC_WAIT_MS) waitMs = N48G_SYNC_WAIT_MS;
    char err[256]; const uint64_t t0 = n48_now();
    int rc;
    if (lk) {
        const NSUInteger nd = lk->deps.count; n48x_ldep *ld = (n48x_ldep *)calloc(nd ? nd : 1, sizeof *ld);
        for (NSUInteger i = 0; i < nd && ld; i++) { NSDictionary *dd = lk->deps[i]; ld[i].symbol = [dd[@"name"] UTF8String]; ld[i].air = (const uint8_t *)[dd[@"bc"] bytes]; ld[i].airLen = [dd[@"bc"] length]; }
        rc = ld ? n48x_engine_run_linked(&N48XL.eng, dir.fileSystemRepresentation, sha.UTF8String, name.UTF8String, bc.bytes, bc.length, ld, nd, waitMs, err, sizeof err) : N48X_E_IO;
        free(ld);
    } else
    rc = n48x_engine_run_linked_rsc(&N48XL.eng, dir.fileSystemRepresentation, sha.UTF8String, name.UTF8String, bc.bytes, bc.length, NULL, 0, rsc, waitMs, err, sizeof err);
    const double ms = (double)(n48_now() - t0) / 1e6;
    // M64 (reviewer): with /private/tmp/n48m-xdump present a FAILED in-process translation leaves its exact inputs next to the cache
    // (<cache>/failed-inputs/<key>.<role>.entry.<name>.bc and, for a linked stage, .dep<i>.<symbol>.bc: raw AIR bitcode), so that the
    // failure can be reproduced on the host. Nothing is written without the switch file.
    if (rc != N48X_OK && rc != N48X_E_TIMEOUT && n48rf_on("/private/tmp/n48m-xdump")) {   // root-made file only
        NSString *fd_ = [dir stringByAppendingPathComponent:@"failed-inputs"];
        [[NSFileManager defaultManager] createDirectoryAtPath:fd_ withIntermediateDirectories:YES attributes:nil error:NULL];
        NSString *(^safe_)(NSString *) = ^NSString *(NSString *n) { NSMutableString *m = [NSMutableString string];
            for (NSUInteger i = 0; i < n.length && i < 80; i++) { unichar c = [n characterAtIndex:i]; [m appendFormat:@"%C", (unichar)(isalnum(c) && c < 128 ? c : '_')]; } return m; };
        NSString *base_ = [fd_ stringByAppendingPathComponent:[NSString stringWithFormat:@"%@.%s", sha, role]];
        [bc writeToFile:[base_ stringByAppendingFormat:@".entry.%@.bc", safe_(name)] atomically:YES];
        if (lk) for (NSUInteger i = 0; i < lk->deps.count; i++) { NSDictionary *dd = lk->deps[i];
            [(NSData *)dd[@"bc"] writeToFile:[base_ stringByAppendingFormat:@".dep%lu.%@.bc", (unsigned long)i, safe_(dd[@"name"])] atomically:YES]; }
        [[NSString stringWithFormat:@"%s\n", err] writeToFile:[base_ stringByAppendingString:@".error.txt"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        N48_ONCE("in-process translation failed: inputs dumped under %s (switch /private/tmp/n48m-xdump)", fd_.fileSystemRepresentation);
    }
    pthread_mutex_lock(&N48XL.mu);
    if (rc == N48X_OK) n48g_sync_result(&N48XL.sw, 1);
    else if (rc == N48X_E_TIMEOUT && waitMs > 0) { n48g_sync_result(&N48XL.sw, 0); if (!n48x_timedout) n48x_timedout = [NSMutableSet set]; [n48x_timedout addObject:sha]; }
    const int strikes = N48XL.sw.strikes;
    if (!n48x_logged) n48x_logged = [NSMutableSet set];
    const BOOL firstLog = ![n48x_logged containsObject:sha]; if (firstLog) [n48x_logged addObject:sha];
    pthread_mutex_unlock(&N48XL.mu);
    if (rc == N48X_OK) N48LOG("inproc OK %s '%s' %s: translated in %.0f ms", role, name.UTF8String, sha.UTF8String, ms);
    else if (rc == N48X_E_TIMEOUT) N48LOG("inproc TIMEOUT %s '%s' %s: not ready within %d ms (strike %d of %d%s); the fallback is used and the hot-swap installs the result%s", role, name.UTF8String, sha.UTF8String, waitMs, strikes, N48G_SYNC_STRIKES,
                                          strikes >= N48G_SYNC_STRIKES ? ", waiting is now OFF for this process" : "", waitMs == 0 ? " (not waiting)" : "");
    else if (firstLog) N48LOG("inproc FAIL %s '%s' %s: code %d: %s", role, name.UTF8String, sha.UTF8String, rc, err);
    return rc == N48X_OK;
}
// "LINKAGE IGNORED" (section 3): linked functions / preloaded libraries are not implemented; one line per pipeline when a descriptor carries any.
static BOOL n48x_array_nonempty(id obj, const char *prop) {
    SEL s = sel_registerName(prop);
    if (!obj || ![obj respondsToSelector:s]) return NO;
    id v = ((id (*)(id, SEL))objc_msgSend)(obj, s);
    return [v isKindOfClass:[NSArray class]] && [(NSArray *)v count] > 0;
}
id n48x_prop(id obj, const char *prop) {
    SEL sl = sel_registerName(prop);
    return (obj && [obj respondsToSelector:sl]) ? ((id (*)(id, SEL))objc_msgSend)(obj, sl) : nil;
}
// Collects what a stage links: the dependency list {name, bc, sha} of `functions` + `privateFunctions` + the members of `groups`, de-duplicated by (name, sha). nil + *why when it cannot be used: a function
// without a name or bitcode, the same name with two different bodies, more than N48X_MAX_DEPS functions or more than N48X_MAX_DEP_AIR bytes.
static NSArray<NSDictionary *> *n48x_link_collect(id linked, NSString **why) {
    NSMutableArray<id> *fns = [NSMutableArray array];
    { id v = n48x_prop(linked, "functions"); if ([v isKindOfClass:[NSArray class]]) [fns addObjectsFromArray:v]; v = n48x_prop(linked, "privateFunctions"); if ([v isKindOfClass:[NSArray class]]) [fns addObjectsFromArray:v]; }
    id gr = n48x_prop(linked, "groups");
    if ([gr isKindOfClass:[NSDictionary class]]) for (id k in [(NSDictionary *)gr allKeys]) { id v = ((NSDictionary *)gr)[k]; if ([v isKindOfClass:[NSArray class]]) [fns addObjectsFromArray:v]; }
    NSMutableArray<NSDictionary *> *out = [NSMutableArray array]; NSMutableDictionary<NSString *, NSString *> *byName = [NSMutableDictionary dictionary]; NSUInteger total = 0;
    for (id f in fns) {
        NSString *nm = [n48x_prop(f, "name") isKindOfClass:[NSString class]] ? n48x_prop(f, "name") : nil;
        SEL sel = NSSelectorFromString(@"bitcodeData");
        NSData *bc = (f && [f respondsToSelector:sel]) ? ((NSData *(*)(id, SEL))objc_msgSend)(f, sel) : nil;
        if (!nm.length || !bc.length) { if (why) *why = [NSString stringWithFormat:@"a linked function ('%@') has no name or no bitcodeData", nm ? nm : @"?"]; return nil; }
        NSString *sha = n48_sha256hex(bc);
        NSString *prev = byName[nm];
        if (prev) { if ([prev isEqualToString:sha]) continue; if (why) *why = [NSString stringWithFormat:@"the name '%@' is linked to two different functions", nm]; return nil; }
        byName[nm] = sha; total += bc.length;
        if (out.count >= N48X_MAX_DEPS || total > N48X_MAX_DEP_AIR || !n48x_air_size_ok(bc.length)) { if (why) *why = @"too many linked functions or too much bitcode"; return nil; }
        [out addObject:@{ @"name": nm, @"bc": bc, @"sha": sha }];
    }
    return out;
}
static NSString *n48x_names(id arr, BOOL groups) {   // a short, bounded list of function names for the log
    NSMutableArray<NSString *> *n = [NSMutableArray array];
    if (groups && [arr isKindOfClass:[NSDictionary class]]) { for (id k in [(NSDictionary *)arr allKeys]) { NSMutableArray *m = [NSMutableArray array]; id v = ((NSDictionary *)arr)[k]; if ([v isKindOfClass:[NSArray class]]) for (id f in v) [m addObject:[n48x_prop(f, "name") description] ?: @"?"];
        [n addObject:[NSString stringWithFormat:@"%@=[%@]", k, [m componentsJoinedByString:@","]]]; } }
    else if ([arr isKindOfClass:[NSArray class]]) for (id f in arr) [n addObject:[n48x_prop(f, "name") description] ?: @"?"];
    if (n.count > 12) { NSUInteger tot = n.count; [n removeObjectsInRange:NSMakeRange(12, n.count - 12)]; [n addObject:[NSString stringWithFormat:@"... (%lu in all)", (unsigned long)tot]]; }
    return [n componentsJoinedByString:@" "];
}
// desc: an MTLRenderPipelineDescriptor or MTLComputePipelineDescriptor; the properties are read by selector (they are newer than the bundle's deployment target).
// Build 18 (P3): logs everything the stage links (functions, privateFunctions, groups, binaryFunctions, preloaded libraries, with names) once per distinct linkage; in a process that translates in process it also
// installs the stage's link context (slot 0 vertex, 1 fragment, 2 kernel) when the linkage is usable. REFUSED, with today's behaviour (the entry alone) and the old LINKAGE IGNORED line: binaryFunctions or
// preloaded libraries present (their bodies are not AIR we can see), a function without bitcode, a name linked to two bodies, over the caps.
static void n48x_linkage_check(id desc, const char *role, const char *linkedProp, const char *preloadProp, const char *name, id fn, int slot) {
    n48_lk_install(slot, nil);
    id linked = n48x_prop(desc, linkedProp);
    const BOOL f = n48x_array_nonempty(linked, "functions"), bf = n48x_array_nonempty(linked, "binaryFunctions"), pf = n48x_array_nonempty(linked, "privateFunctions"), pl = n48x_array_nonempty(desc, preloadProp);
    id gr = n48x_prop(linked, "groups"); const BOOL gg = [gr isKindOfClass:[NSDictionary class]] && [(NSDictionary *)gr count] > 0;
    if (!(f || bf || pf || gg || pl)) return;
    NSString *why = nil; N48LinkCtx *ctx = nil; NSArray<NSDictionary *> *deps = nil;
    if (bf || pl) why = @"binaryFunctions or preloaded libraries are present";
    else if (!n48x_active()) why = @"this process does not translate in process";
    else if (!(deps = n48x_link_collect(linked, &why)).count && !why) why = @"nothing to link";
    if (!why && fn) {
        NSData *ebc = ((NSData *(*)(id, SEL))objc_msgSend)(fn, NSSelectorFromString(@"bitcodeData"));
        NSString *esha = ebc.length ? n48_sha256hex(ebc) : nil;
        if (!esha) why = @"the entry function has no bitcodeData";
        else {
            const char *syms[N48X_MAX_DEPS], *shas[N48X_MAX_DEPS]; char key[65];
            for (NSUInteger i = 0; i < deps.count; i++) { syms[i] = [deps[i][@"name"] UTF8String]; shas[i] = [deps[i][@"sha"] UTF8String]; }
            if (n48x_link_sha(key, esha.UTF8String, deps.count, syms, shas) != 0) why = @"cannot form the linked cache key";
            else { ctx = [N48LinkCtx new]; ctx->fn = fn; ctx->lsha = [NSString stringWithUTF8String:key]; ctx->deps = deps; }
        }
    }
    static NSMutableSet<NSString *> *seen; static NSLock *lk; static dispatch_once_t once; dispatch_once(&once, ^{ seen = [NSMutableSet set]; lk = [NSLock new]; });
    NSString *tag = [NSString stringWithFormat:@"%s|%s|%@|%@", role, name ? name : "?", ctx ? ctx->lsha : @"-", why ? why : @""]; BOOL first;
    [lk lock]; first = ![seen containsObject:tag]; if (first && seen.count < 1024) [seen addObject:tag]; [lk unlock];
    if (first) N48LOG("LINKAGE %s '%s': functions[%lu] %s | privateFunctions[%lu] %s | groups %s | binaryFunctions %d | preloadedLibraries %d%s%s",
                      role, name ? name : "?", (unsigned long)[(NSArray *)n48x_prop(linked, "functions") count], n48x_names(n48x_prop(linked, "functions"), NO).UTF8String, (unsigned long)[(NSArray *)n48x_prop(linked, "privateFunctions") count], n48x_names(n48x_prop(linked, "privateFunctions"), NO).UTF8String,
                      n48x_names(gr, YES).length ? n48x_names(gr, YES).UTF8String : "-", bf, pl, ctx ? " -> resolved in process, key " : "", ctx ? ctx->lsha.UTF8String : "");
    if (why) n48_rt_link_failure(slot,fn,why); // M72: ray linkage cannot silently degrade
    if (ctx) n48_lk_install(slot, ctx);
    else if (first) N48LOG("LINKAGE IGNORED %s '%s': %s%s%s%s is set - linked functions / preloaded libraries are not resolved for this pipeline (%s)", role, name ? name : "?", f ? "linkedFunctions.functions " : "", bf ? "linkedFunctions.binaryFunctions " : "", pf ? "linkedFunctions.privateFunctions " : "", pl ? "preloadedLibraries" : "", why.UTF8String);
}
void n48x_linkage_render(id d) {
    id vf = n48x_prop(d, "vertexFunction"), ff = n48x_prop(d, "fragmentFunction");
    n48x_linkage_check(d, "vertex", "vertexLinkedFunctions", "vertexPreloadedLibraries", [[n48x_prop(vf, "name") description] UTF8String], vf, 0);
    n48x_linkage_check(d, "fragment", "fragmentLinkedFunctions", "fragmentPreloadedLibraries", [[n48x_prop(ff, "name") description] UTF8String], ff, 1);
}
void n48x_linkage_compute(id d) {
    n48v_capture(n48x_prop(d,"linkedFunctions"),n48x_prop(d,"preloadedLibraries"));
    id cf = n48x_prop(d, "computeFunction");
    n48x_linkage_check(d, "compute", "linkedFunctions", "preloadedLibraries", [[n48x_prop(cf, "name") description] UTF8String], cf, 2);
}

// ---- spvcache sidecars (<sha>.meta.json, add-air.py) ----
// Hot-swap H2: the lookup directories, in order: the bundle's Resources/spvcache (read-only in practice), then (bundle 14, applications that translate in process) the user cache directory K,
// then the side directory /private/var/tmp/n48m-spv (WindowServer-sandbox readable; the profile allows /private/var/tmp; the translator installs new <sha>.meta.json then
// <sha>.spv there by atomic rename, .spv LAST). A sandboxed application does not look in the side directory (the sandbox denies it and logs every try).
// Test hooks (root + N48M_ALLOW=1): N48M_TEST_SIDE_DIR replaces the side dir, N48M_TEST_HIDE_BUNDLE_SPV=1 drops the bundle dir.
static NSString *n48_side_dir(void) {
    static NSString *d; static dispatch_once_t o;
    dispatch_once(&o, ^{ const char *t = getenv("N48M_TEST_SIDE_DIR"); d = (n48_allow() && t && *t) ? @(t) : @"/private/var/tmp/n48m-spv"; });
    return d;
}
static NSArray<NSString *> *n48_spv_dirs(void) {
    static NSArray *bundleOnly, *a[4]; static dispatch_once_t o; static NSString *userFor;
    dispatch_once(&o, ^{
        const char *h = getenv("N48M_TEST_HIDE_BUNDLE_SPV");
        if (!(n48_allow() && h && !strcmp(h, "1"))) bundleOnly = @[ [[[NSBundle bundleForClass:[Navi48Device class]] resourcePath] stringByAppendingPathComponent:@"spvcache"] ];
        else bundleOnly = @[];
    });
    NSString *u = n48x_user_dir();                                   // nil unless this process translates in process
    const BOOL skipSide = u && n48x_skip_side_dir(n48_is_ws(), n48x_sandboxed());
    const int idx = (u ? 1 : 0) | (skipSide ? 2 : 0);
    @synchronized ([Navi48Device class]) {
        if (!a[idx] || (u && ![userFor isEqualToString:u])) {
            NSMutableArray *m = [bundleOnly mutableCopy];
            if (u) { [m addObject:u]; userFor = u; }
            if (!skipSide) [m addObject:n48_side_dir()];
            a[idx] = m;
        }
        return a[idx];
    }
}
static NSDictionary *n48_meta_for(NSString *sha) {
    NSData *d = nil;
    for (NSString *dir in n48_spv_dirs()) { d = n48x_dir_read(dir, sha, ".meta.json"); if (d.length) break; }   // A directory or the memory-only store
    if (!d.length) return nil;
    id j = [NSJSONSerialization JSONObjectWithData:d options:0 error:NULL];
    return [j isKindOfClass:[NSDictionary class]] ? j : nil;
}
static int n48_idx(id s, const char *const *tbl) {
    if (![s isKindOfClass:[NSString class]]) return -1;
    for (int i = 0; tbl[i]; i++) if (!strcmp(tbl[i], [(NSString *)s UTF8String])) return i;
    return -1;
}
// Static (constexpr) sampler state from a reflection entry -> N48SampCfg (Metal enum values).
// A constexpr coord::pixel sampler is NOT an unnormalized VkSampler for applications. The translator lowers every sample through
// such a sampler itself: texel fetches (nearest, integer, bicubic, the four-fetch linear emulation) or, for a 2D clamp-to-edge linear sample
// without mips, the hardware filter at uv = coord / size (metal2vulkan sample.rs pixel_linear_hw_coord: "the VkSampler behind a
// pixel-coordinate Metal sampler is a normalized VkSampler"). An unnormalized VkSampler divided the coordinate twice: every pixel read the
// top-left texel (lol-test/tgmem smp4: x 0..255 -> 0..1). Premiere's MotionKernel (every clip on a timeline) gave a flat colour.
// WindowServer keeps the old answer. Kill file: /Library/GPUBundles/Navi48Metal.pixunnorm or /private/tmp/n48m-pixunnorm.
static BOOL n48px196_unnorm(void) {
    static int v = -1;
    if (v < 0) v = (n48_is_ws() || access("/Library/GPUBundles/Navi48Metal.pixunnorm", F_OK) == 0 || access("/private/tmp/n48m-pixunnorm", F_OK) == 0) ? 1 : 0;
    return v == 1;
}
static BOOL n48_static_cfg(NSDictionary *ss, N48SampCfg *c, NSError **err) {
    static const char *const filt[] = { "Nearest", "Linear", NULL }, *const mip[] = { "None", "Nearest", "Linear", NULL };
    static const char *const addr[] = { "ClampToEdge", "MirrorClampToEdge", "Repeat", "MirroredRepeat", "ClampToZero", "ClampToBorder", NULL };   // index = MTLSamplerAddressMode
    static const char *const cmpf[] = { "None", "Less", "Equal", "LessEqual", "Greater", "NotEqual", "GreaterEqual", "Always", "Never", NULL };
    static const char *const bord[] = { "TransparentBlack", "OpaqueBlack", "OpaqueWhite", NULL };
    int mf = n48_idx(ss[@"min_filter"], filt), gf = n48_idx(ss[@"mag_filter"], filt), mp = n48_idx(ss[@"mip_filter"], mip), a1 = n48_idx(ss[@"address_mode_s"], addr),
        a2 = n48_idx(ss[@"address_mode_t"], addr), a3 = n48_idx(ss[@"address_mode_r"], addr), cf = n48_idx(ss[@"compare_function"], cmpf), bc = n48_idx(ss[@"border_color"], bord);
    if (mf < 0 || gf < 0 || mp < 0 || a1 < 0 || a2 < 0 || a3 < 0 || cf < 0 || bc < 0) {
        if (err) *err = n48_err(73, [NSString stringWithFormat:@"static sampler state not understood: %@", ss]); return NO; }
    *c = (N48SampCfg){ .minF = mf, .magF = gf, .mipF = mp, .as = a1, .at = a2, .ar = a3, .border = bc,
        .cmp = cf == 8 ? 0 : cf == 0 ? 0 : cf, .unnorm = [ss[@"coordinates"] isEqual:@"Pixel"] && n48px196_unnorm(), .lodMin = [ss[@"lod_min_clamp"] floatValue], .lodMax = [ss[@"lod_max_clamp"] floatValue] };
    // JSON compare index -> MTLCompareFunction: Less 1, Equal 2, LessEqual 3, Greater 4, NotEqual 5, GreaterEqual 6, Always 7 (== table index for 1..7)
    return YES;
}

// Metal 52 BEGIN heap: step E (second design). The translator the bundle ships does not give a texture or sampler stored in an argument
// buffer a binding of its own: the shader masks the handle it reads from buffer memory and indexes ONE device-wide array in descriptor
// set 2 (n48_m3heap.h has the contract). So the device owns one descriptor set for set 2; a texture's / sampler's descriptor is written
// into its slot when the application asks for its gpuResourceID and replaced by the dummy when the object dies. Nothing here runs
// without the Metal 3 switch.

struct N48M3H_s N48M3H = { .mu = PTHREAD_MUTEX_INITIALIZER };
// Like n48_spv_set, but the heap's set keeps its number: every other DescriptorSet decoration becomes `set`.
static NSData *n48_m3_spv_set(NSData *spv, uint32_t set) {
    NSMutableData *m = [spv mutableCopy]; uint32_t *w = m.mutableBytes; size_t nw = m.length / 4, p = 5;
    while (p < nw) {
        uint32_t op = w[p] & 0xffff, wc = w[p] >> 16; if (!wc || p + wc > nw) break;
        if (op == 71 && wc >= 4 && w[p + 2] == 34 && w[p + 3] != N48M3H_SET) w[p + 3] = set;
        p += wc;
    }
    return m;
}
// 1 = the stage reads the heap and it can be served; 0 = it uses nothing above its own set; -1 = refused (logged).
static int n48_m3_heap_stage(const N48sRefl *r, int set, id dev, const char **reason) {
    if (reason) *reason = NULL;
    if (!r || r->maxset <= set) return 0;
    if (n48_m3_status() != N48M3_ENABLED) return -1;
    if (!n48_m3_heap_ensure(dev)) { if (reason) *reason = "resource heap unavailable (sampled-image features or allocation)"; return -1; }
    int between = 0, stray = 0, used[N48M3H_BINDINGS] = { 0 }; uint32_t type[N48M3H_BINDINGS] = { 0 };
    for (int q = set + 1; q < (int)N48M3H_SET && q < N48S_MAXSET; q++) for (int b = 0; b < N48S_MAXBIND; b++) if (r->bind[q][b].used) between = 1;
    for (int b = 0; b < N48S_MAXBIND; b++) {
        const N48sBind *a = &r->bind[N48M3H_SET][b]; if (!a->used) continue;
        if (b < (int)N48M3H_BINDINGS) { used[b] = 1; type[b] = (uint32_t)a->type; } else stray = 1;
    }
    const char *why = NULL; const enum n48m3h_use u = n48m3h_stage(r->maxset, set, between, stray, used, type, N48M3H.storage, &why);
    if (used[2] && type[2] == N48M3H_VK_STORAGE_IMAGE && !N48M3H.storage && why &&
        !strcmp(why, "heap binding 2 is unavailable on this device")) why = N48M3H.storageReason;
    if (reason) *reason = why;
    if (u == N48M3H_REFUSED) N48LOG("Metal 3: a stage's use of descriptor set %d cannot be served: %s", r->maxset, why ? why : "?");
    return (int)u;
}
#include "n48_glrefl_impl.inc"   // Reflection for the OpenGL renderer's pipelines
#include "n48_airrefl_objc.inc"
@implementation N48FnReflection
- (NSArray *)vertexArguments { return _va; }
- (NSArray *)fragmentArguments { return _fa; }
- (NSArray *)vertexBindings { return _vb; }
- (NSArray *)fragmentBindings { return _fb; }
- (NSArray *)tileArguments { return nil; }
- (NSArray *)tileBindings { return @[]; }
- (NSArray *)objectBindings { return @[]; }
- (NSArray *)meshBindings { return @[]; }
- (NSArray *)vertexBuiltInArguments { return @[]; }
- (NSData *)fragmentPluginReturnData { return nil; }
- (NSData *)pluginReturnData { return nil; }
- (NSDictionary *)performanceStatistics { return nil; }
- (uint64_t)usageFlags { return 0; }
- (NSString *)description { return [NSString stringWithFormat:@"<N48FnReflection %p: vertex %@ fragment %@>", self, _vb, _fb]; }
- (NSMethodSignature *)methodSignatureForSelector:(SEL)s { return [super methodSignatureForSelector:s] ?: [NSMethodSignature signatureWithObjCTypes:"@@:"]; }
- (void)forwardInvocation:(NSInvocation *)inv { N48_ONCE("native reflection: unanswered selector %s (nil returned)", sel_getName(inv.selector)); id none = nil; [inv setReturnValue:&none]; }
@end
@implementation N48FnComputeReflection
- (NSArray *)arguments { return _a; }
- (NSArray *)bindings { return _b; }
- (NSArray *)builtInArguments { return @[]; }
- (NSData *)pluginReturnData { return nil; }
- (NSDictionary *)performanceStatistics { return nil; }
- (uint64_t)usageFlags { return 0; }
- (NSString *)description { return [NSString stringWithFormat:@"<N48FnComputeReflection %p: %@>", self, _b]; }
- (NSMethodSignature *)methodSignatureForSelector:(SEL)s { return [super methodSignatureForSelector:s] ?: [NSMethodSignature signatureWithObjCTypes:"@@:"]; }
- (void)forwardInvocation:(NSInvocation *)inv { N48_ONCE("native compute reflection: unanswered selector %s (nil returned)", sel_getName(inv.selector)); id none = nil; [inv setReturnValue:&none]; }
@end
// 1 = this process hands out native reflections (not WindowServer, kill file absent at the first question; latched).
static BOOL n48refl_on(void) {
    static _Atomic int st;   // 0 unknown, 1 on, 2 off
    int v = atomic_load(&st);
    if (!v) { struct stat sb; v = (n48_is_ws() || stat(N48_NOREFL_FILE, &sb) == 0) ? 2 : 1; atomic_store(&st, v);
              N48LOG("Metal 140 native reflection: %s (%s)", v == 1 ? "ON" : "off", n48_is_ws() ? "WindowServer" : v == 1 ? "kill file " N48_NOREFL_FILE " absent" : "kill file present"); }
    return v == 1;
}
// Apple's reflection of ONE function, from the reflection data its library carries. nil = not available (no data, GLIR, classes changed).
static MTLFunctionReflectionInternal *n48refl_function(id dev, id fn) {
    if (!fn || n48glrefl_is_gl(fn)) return nil;
    @try {
        SEL rd = NSSelectorFromString(@"reflectionData");
        Class C = NSClassFromString(@"MTLFunctionReflectionInternal");
        if (!C || ![fn respondsToSelector:rd] || ![fn respondsToSelector:@selector(functionType)] ||
            ![C instancesRespondToSelector:@selector(initWithDevice:libReflectionData:functionType:)] ||
            ![C instancesRespondToSelector:@selector(bindings)] || ![C instancesRespondToSelector:@selector(arguments)]) {
            N48_ONCE("native reflection: Metal.framework's function reflection is not as probed; no reflection is returned");
            return nil;
        }
        id data = ((id (*)(id, SEL))objc_msgSend)(fn, rd);
        if (!data) { N48_ONCE("native reflection: a function without reflection data (a stripped library); no reflection for its pipelines"); return nil; }
        return [(MTLFunctionReflectionInternal *)[C alloc] initWithDevice:dev libReflectionData:data functionType:(NSUInteger)[(id<MTLFunction>)fn functionType]];
    } @catch (NSException *e) {
        N48_ONCE("native reflection: exception %s; no reflection is returned", e.reason.UTF8String ?: "?");
        return nil;
    }
}
// The bindings of a function whose library carries NO reflection data (League of Legends ships stripped
// metallibs and binds everything by name), read from the AIR metadata of its bitcode (n48_airrefl.h). The LLVM text comes from the
// translator library's reader on the translation worker (one job per bitcode, at most 10 s); the result is kept per bitcode sha.
// nil = not known (no bitcode, reader unavailable, no stage entry). Kill file: /Library/GPUBundles/Navi48Metal.noairrefl.
NSArray *n48air_fn_bindings(id fn) {
    static _Atomic int off;   // 0 unknown, 1 on, 2 off
    int o = atomic_load(&off);
    if (!o) { struct stat sb; o = stat("/Library/GPUBundles/Navi48Metal.noairrefl", &sb) == 0 ? 2 : 1; atomic_store(&off, o);
              N48LOG("Metal 177 reflection from AIR metadata (stripped libraries): %s", o == 1 ? "ON" : "off (kill file)"); }
    if (o != 1 || !fn || n48glrefl_is_gl(fn)) return nil;
    SEL sel = NSSelectorFromString(@"bitcodeData");
    NSData *bc = [fn respondsToSelector:sel] ? ((NSData *(*)(id, SEL))objc_msgSend)(fn, sel) : nil;
    if (!bc.length) { N48_ONCE("Metal 177: a stripped function without bitcode; no reflection"); return nil; }
    NSString *sha = n48_sha256hex(bc);
    static NSMutableDictionary *tab; id hit;
    @synchronized ([N48LinkCtx class]) { if (!tab) tab = [NSMutableDictionary dictionary]; hit = tab[sha]; }
    if (hit) return hit == (id)[NSNull null] ? nil : hit;
    pthread_mutex_lock(&N48XL.mu);
    if (!N48XL.engineInit) {
        const char *rl = n48_allow() ? getenv("N48M_TEST_LLVM_LIB") : NULL;
        n48x_engine_init(&N48XL.eng, NULL, NULL, rl, n48x_xlib_path().fileSystemRepresentation, N48X_WORKER_STACK);
        N48XL.engineInit = 1;
    }
    pthread_mutex_unlock(&N48XL.mu);
    char err[256] = "", *text = NULL; size_t tl = 0;
    const int rc = n48x_engine_run_airtext(&N48XL.eng, sha.UTF8String, bc.bytes, bc.length, 10000, &text, &tl, err, sizeof err);
    static _Atomic int told;
    if (rc == N48X_E_TIMEOUT) { if (atomic_fetch_add(&told, 1) < 8) N48LOG("Metal 177: the AIR text of %s was not ready in 10 s; no reflection this time", [[fn name] UTF8String]); free(text); return nil; }
    NSArray *r = nil;
    if (rc == N48X_OK && text) {
        n48air_fn *f = (n48air_fn *)calloc(1, sizeof *f);
        int pr = f ? n48air_parse(text, tl, [[fn name] UTF8String], f) : -9;
        if (pr == -2 && f) pr = n48air_parse(text, tl, NULL, f);   // the module's entry has another name than the function (League: wrapped_main)
        if (pr == 0) r = n48air_objc_bindings(f);
        else if (atomic_fetch_add(&told, 1) < 8) N48LOG("Metal 177: no bindings read for %s (parse code %d)", [[fn name] UTF8String], pr);
        free(f);
    } else if (atomic_fetch_add(&told, 1) < 8) N48LOG("Metal 177: no AIR text for %s (code %d: %s)", [[fn name] UTF8String], rc, err);
    free(text);
    @synchronized ([N48LinkCtx class]) { tab[sha] = r ? (id)r : (id)[NSNull null]; }
    static _Atomic int firsts;
    if (r && atomic_fetch_add(&firsts, 1) < 3) N48LOG("Metal 177: %lu bindings for the stripped function %s, read from its AIR metadata", (unsigned long)r.count, [[fn name] UTF8String]);
    return r;
}
// One stage's bindings and arguments: Apple's reflection when the library carries it, else Metal 177's from the AIR metadata.
static BOOL n48refl_stage(id dev, id fn, NSArray **bindings, NSArray **arguments) {
    MTLFunctionReflectionInternal *a = n48refl_function(dev, fn);
    if (a) {
        @try { *bindings = [a bindings] ?: @[]; *arguments = [a arguments] ?: @[]; return YES; }
        @catch (NSException *e) { N48_ONCE("native reflection: exception %s reading the bindings", e.reason.UTF8String ?: "?"); return NO; }
    }
    NSArray *b = n48air_fn_bindings(fn);
    if (!b) return NO;
    *bindings = b; *arguments = b; return YES;
}
// League of Legends black / broken picture, real cause. Apple's render pipeline reflection lists the buffers of the
// pipeline's VERTEX DESCRIPTOR among the vertex arguments / bindings: "vertexBuffer.<n>" (buffer type, index n, read only), one per buffer the
// descriptor's attributes at the shader's active inputs read. LoL (LeagueofLegends 0x101973570, read offline from the binary) builds a mask
// from exactly those names (bit n for every active "vertexBuffer." argument) when it creates a pipeline with its dummy loading descriptor,
// and at draw time removes every attribute whose bit is not set from the mesh's real descriptor. Our reflection had no such entries: mask 0,
// every attribute removed, the draw-time pipelines had an EMPTY descriptor (Metal 282-284 then borrowed the dummy layouts = blocky picture).
// Kill: /private/tmp/n48m-novbarg285 (no vertexBuffer entries, as before).
static NSArray *n48refl285_vbufs(id vf, MTLVertexDescriptor *vd) {
    if (!vf || !vd || access("/private/tmp/n48m-novbarg285", F_OK) == 0) return nil;
    uint32_t used = 0; NSUInteger stride[31] = { 0 };
    @try {
        for (MTLVertexAttribute *a in [(id<MTLFunction>)vf vertexAttributes]) {
            if (!a.isActive || a.attributeIndex >= 31) continue;
            MTLVertexAttributeDescriptor *x = vd.attributes[a.attributeIndex];
            if (!x || x.format == MTLVertexFormatInvalid || x.bufferIndex >= 31) continue;
            used |= 1u << x.bufferIndex; stride[x.bufferIndex] = vd.layouts[x.bufferIndex].stride;
        }
    } @catch (NSException *e) { N48_ONCE("Metal 285: exception %s reading the vertex attributes; no vertexBuffer entries", e.reason.UTF8String ?: "?"); return nil; }
    if (!used) return nil;
    NSMutableArray *out = [NSMutableArray array];
    for (uint32_t n = 0; n < 31; n++) if (used & (1u << n)) {
        N48ARBinding *b = [[N48ARBinding alloc] init];
        b->_n = [NSString stringWithFormat:@"vertexBuffer.%u", n]; b->_idx = n; b->_len = 1; b->_type = MTLBindingTypeBuffer; b->_acc = MTLBindingAccessReadOnly;
        b->_size = stride[n]; b->_align = 4; b->_bdt = MTLDataTypeNone;
        [out addObject:b];
    }
    static _Atomic int told285; if (atomic_fetch_add(&told285, 1) < 3) N48LOG("Metal 285: reflection lists %lu vertex-descriptor buffer(s) (vertexBuffer.n)", (unsigned long)out.count);
    return out;
}
MTLRenderPipelineReflection *n48refl_render(id dev, id vf, id ff, MTLVertexDescriptor *vd) {
    if (!n48refl_on()) return nil;
    NSArray *vb = nil, *va = nil, *fb = @[], *fa = @[];
    if (!n48refl_stage(dev, vf, &vb, &va) || (ff && !n48refl_stage(dev, ff, &fb, &fa))) return nil;
    NSArray *vbuf285 = n48refl285_vbufs(vf, vd);
    if (vbuf285.count) { va = [va arrayByAddingObjectsFromArray:vbuf285]; vb = [vb arrayByAddingObjectsFromArray:vbuf285]; }
    N48FnReflection *r = [[N48FnReflection alloc] init];
    if (!r) return nil;
    r->_vb = vb; r->_va = va; r->_fb = fb; r->_fa = fa;
    N48_ONCE("Metal 140 native reflection: first pipeline reflection handed out (vertex %lu / fragment %lu bindings)", (unsigned long)r->_vb.count, (unsigned long)r->_fb.count);
    return r;
}
MTLComputePipelineReflection *n48refl_compute(id dev, id fn) {
    if (!n48refl_on()) return nil;
    NSArray *b = nil, *a = nil;
    if (!n48refl_stage(dev, fn, &b, &a)) return nil;
    N48FnComputeReflection *r = [[N48FnComputeReflection alloc] init];
    if (!r) return nil;
    r->_b = b; r->_a = a;
    return r;
}

// Rewrites every `OpDecorate <id> DescriptorSet 0` of a module to `set` (see the binding-model comment above).
static NSData *n48_spv_set(NSData *spv, uint32_t set) {
    NSMutableData *m = [spv mutableCopy]; uint32_t *w = m.mutableBytes; size_t nw = m.length / 4, p = 5;
    while (p < nw) {
        uint32_t op = w[p] & 0xffff, wc = w[p] >> 16; if (!wc || p + wc > nw) break;
        if (op == 71 && wc >= 4 && w[p + 2] == 34) w[p + 3] = set;   // OpDecorate target DescriptorSet <n>
        p += wc;
    }
    return m;
}

// M57: reject coercions (including NSNumber's truncating unsignedIntValue).
static BOOL n48eb_uint(id value, uint64_t *out) {
    if (![value isKindOfClass:[NSNumber class]] || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) return NO;
    const char *type = [value objCType];
    if (!type || !strchr("cCsSiIlLqQ", type[0]) || [value compare:@0] == NSOrderedAscending) return NO;
    *out = [value unsignedLongLongValue]; return YES;
}
static BOOL n48eb_parse(NSDictionary *meta, N48PB *pb, uint32_t n, NSError **err) {
    id bindings = meta[@"bindings"];
    if (!bindings) return YES;
    if (![bindings isKindOfClass:[NSArray class]]) goto bad;
    for (id row in bindings) {
        if (![row isKindOfClass:[NSDictionary class]]) goto bad;
        BOOL texture = [row[@"kind"] isEqual:@"EmbeddedArgBufferTexture"];
        BOOL sampler = [row[@"kind"] isEqual:@"EmbeddedArgBufferSampler"];
        if (!texture && !sampler) continue; // EmbeddedArgBufferBuffer has no descriptor.
        id d = row[@"descriptor"], src = row[@"embedded_source"];
        uint64_t set, binding, count, buffer, offset;
        if (![d isKindOfClass:[NSDictionary class]] || ![src isKindOfClass:[NSDictionary class]] ||
            !n48eb_uint(d[@"set"], &set) || !n48eb_uint(d[@"binding"], &binding) || !n48eb_uint(d[@"count"], &count) ||
            !n48eb_uint(src[@"buffer_index"], &buffer) || !n48eb_uint(src[@"field_offset"], &offset)) goto bad;
        uint32_t kind = sampler ? N48EB_SAMPLER : binding >= 480 ? N48EB_STORAGE : N48EB_TEXTURE;
        n48eb_source source;
        if (!n48eb_metadata(&source, kind, set, binding, count, buffer, offset)) goto bad;
        for (uint32_t i = 0; i < n; i++) if (pb[i].binding == binding) {
            VkDescriptorType expected = sampler ? VK_DESCRIPTOR_TYPE_SAMPLER : kind == N48EB_STORAGE ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            if (pb[i].embedded.kind || pb[i].count != count || pb[i].type != expected) goto bad;
            pb[i].embedded = source;
            pb[i].embedded_next = pb[0].embedded_head; pb[0].embedded_head = i + 1;
        }
        // Reflection may retain a field that the actual shader routes through the heap.
    }
    return YES;
bad:
    if (err) *err = n48_err(57, @"invalid surfaced argument-buffer metadata");
    return NO;
}

// M58: the third binding is visible to all stages, including those using only binding 0/1.
// Count actual reflected stage descriptors with wide arithmetic before creating the pipeline layout.
static BOOL n48_m3_heap_limits(const N48sRefl *a, const N48sRefl *b, NSError **err) {
    if (!N48M3H.storage) return YES;
    const N48sRefl *rs[2] = { a, b };
    const VkPhysicalDeviceDescriptorIndexingProperties *l = &N48R.m3Limits;
    uint64_t sums[3] = {0};
    for (unsigned stage = 0; stage < 2; stage++) {
        uint64_t c[3] = {0}, total = 0; const N48sRefl *r = rs[stage]; if (!r) continue;
        for (int k = 0; k < N48S_MAXBIND; k++) {
            const N48sBind *d = &r->bind[stage][k]; if (!d->used) continue;
            total += d->count;
            if (d->type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) c[0] += d->count;
            if (d->type == VK_DESCRIPTOR_TYPE_SAMPLER) c[1] += d->count;
            if (d->type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) c[2] += d->count;
        }
        if (!n48m3h_limit(l->maxPerStageDescriptorUpdateAfterBindSampledImages, N48M3H_TEX_SLOTS, c[0]) ||
            !n48m3h_limit(l->maxPerStageDescriptorUpdateAfterBindSamplers, N48M3H_SMP_SLOTS, c[1]) ||
            !n48m3h_limit(l->maxPerStageDescriptorUpdateAfterBindStorageImages, N48M3H_TEX_SLOTS, c[2]) ||
            !n48m3h_limit(l->maxPerStageUpdateAfterBindResources, 2u * N48M3H_TEX_SLOTS + N48M3H_SMP_SLOTS, total)) goto fail;
        for (int k = 0; k < 3; k++) sums[k] += c[k];
    }
    if (!n48m3h_limit(l->maxDescriptorSetUpdateAfterBindSampledImages, N48M3H_TEX_SLOTS, sums[0]) ||
        !n48m3h_limit(l->maxDescriptorSetUpdateAfterBindSamplers, N48M3H_SMP_SLOTS, sums[1]) ||
        !n48m3h_limit(l->maxDescriptorSetUpdateAfterBindStorageImages, N48M3H_TEX_SLOTS, sums[2])) goto fail;
    return YES;
fail:
    if (err) *err = n48_err(N48M3H_ERROR, @"Metal 3 heap plus stage descriptors exceed update-after-bind pipeline limits");
    return NO;
}

// One stage's descriptor-set layout for set `set` from its reflection; pb/npb = the stage's binding list (malloc'd). r may be NULL (no stage).
static BOOL n48_stage_dsl(const N48sRefl *r, int set, id dev, VkShaderStageFlags stage, NSDictionary *meta, VkDescriptorSetLayout *dsl, N48PB **pbOut, uint32_t *npb,
                          NSMutableArray *ownedSamplers, NSError **err) {
    *pbOut = NULL; *npb = 0;
    VkDescriptorSetLayoutBinding *bnd = calloc(N48S_MAXBIND, sizeof *bnd); N48PB *pb = calloc(N48S_MAXBIND, sizeof *pb); uint32_t nb = 0;
    if (r) {
        // Metal 52 BEGIN dsl_heap: step E. Set 2 above the stage's own set is the resource heap when the Metal 3 switch can serve it.
        const char *heapWhy = NULL;
        if (n48_m3_heap_stage(r, set, dev, &heapWhy) != 1)
        // Metal 52 END dsl_heap
        if (r->maxset > set) {
            free(bnd); free(pb);
            if (err) *err = n48_m3_status() == N48M3_ENABLED
                ? n48_err(N48M3H_ERROR, [NSString stringWithFormat:@"Metal 3 heap refusal: %s", heapWhy ? heapWhy : "unservable descriptor set"])
                : n48_err(49, [NSString stringWithFormat:@"stage uses descriptor set %d (> %d)", r->maxset, set]);
            return NO;
        }
        for (int b = 0; b < N48S_MAXBIND; b++) {
            const N48sBind *a = &r->bind[set][b]; if (!a->used) continue;
            if(a->type==VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR && (!n48rt_enabled || a->count!=1 || b>=31)) { free(bnd);free(pb);if(err)*err=n48_err(72,@"Metal 72: unavailable or unsupported AS descriptor");return NO; }
            bnd[nb] = (VkDescriptorSetLayoutBinding){ (uint32_t)b, a->type, a->count, stage, NULL };
            pb[nb] = (N48PB){ .binding = (uint32_t)b, .type = a->type, .count = a->count, .ms = a->ms, .wr = a->wr };
            nb++;
        }
    }
    if (n48_m3_status() == N48M3_ENABLED && !n48eb_parse(meta, pb, nb, err)) { free(bnd); free(pb); return NO; }
    if (meta) for (NSDictionary *bd in meta[@"bindings"]) {
        if (![bd[@"kind"] isEqual:@"StaticSampler"] || ![bd[@"static_sampler"] isKindOfClass:[NSDictionary class]]) continue;
        uint32_t bn = (uint32_t)[bd[@"descriptor"][@"binding"] unsignedIntValue];
        for (uint32_t i = 0; i < nb; i++) if (pb[i].binding == bn && pb[i].type == VK_DESCRIPTOR_TYPE_SAMPLER) {
            N48SampCfg c; NSError *e = nil; memset(&c, 0, sizeof c);
            if (!n48_static_cfg(bd[@"static_sampler"], &c, &e)) { free(bnd); free(pb); if (err) *err = e; return NO; }
            VkSampler s = n48_make_sampler(&c, &e);
            if (!s) { free(bnd); free(pb); if (err) *err = e; return NO; }
            pb[i].stat = s; [ownedSamplers addObject:[NSValue valueWithPointer:(void *)s]];
            N48LOG("static sampler at binding %u: min %d mag %d mip %d addr %d/%d/%d %s", bn, c.minF, c.magF, c.mipF, c.as, c.at, c.ar, c.unnorm ? "unnormalized (coord::pixel)" : "normalized");
        }
    }
    VkDescriptorSetLayoutCreateInfo dc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = nb, .pBindings = bnd };
    VkResult vr = vkCreateDescriptorSetLayout(N48R.dev, &dc, NULL, dsl);
    free(bnd);
    if (vr != VK_SUCCESS) { free(pb); if (err) *err = n48_err(50, [NSString stringWithFormat:@"vkCreateDescriptorSetLayout = %d", vr]); return NO; }
    if (nb) { *pbOut = realloc(pb, nb * sizeof *pb); *npb = nb; } else free(pb);
    return YES;
}

// Metal converts a non-normalized integer vertex format (Short2, UChar4, ...) to float when the shader input is a float type
// (ANGLE draws WebGL vertexAttribPointer(SHORT / BYTE, normalized = false) this way: Google Maps' land and water polygons). Vulkan's
// *_SINT / *_UINT formats must feed integer inputs; the float conversion is the *_SSCALED / *_USCALED format of the same layout. 32-bit
// integers have no scaled Vulkan format and stay as they are. Kill file /private/tmp/n48m-noscaled233 (read once per process).
static int n48_vk_is_float(VkFormat f) {
    switch (f) { case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: case VK_FORMAT_R32G32B32_SFLOAT: case VK_FORMAT_R32G32B32A32_SFLOAT:
                 case VK_FORMAT_R16_SFLOAT: case VK_FORMAT_R16G16_SFLOAT: case VK_FORMAT_R16G16B16_SFLOAT: case VK_FORMAT_R16G16B16A16_SFLOAT: return 1;
                 default: return 0; }
}
static VkFormat n48_vk_scaled233_map(VkFormat f);
static VkFormat n48_vk_scaled233(VkFormat f) {
    static int off = -1; if (off < 0) off = access("/private/tmp/n48m-noscaled233", F_OK) == 0;
    if (off) return f;
    const VkFormat sf = n48_vk_scaled233_map(f); if (sf == f) return f;
    VkFormatProperties fp = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd, sf, &fp);   // only where the device fetches the scaled format
    return (fp.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) ? sf : f;
}
static VkFormat n48_vk_scaled233_map(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_UINT: return VK_FORMAT_R8_USCALED; case VK_FORMAT_R8_SINT: return VK_FORMAT_R8_SSCALED;
    case VK_FORMAT_R8G8_UINT: return VK_FORMAT_R8G8_USCALED; case VK_FORMAT_R8G8_SINT: return VK_FORMAT_R8G8_SSCALED;
    case VK_FORMAT_R8G8B8_UINT: return VK_FORMAT_R8G8B8_USCALED; case VK_FORMAT_R8G8B8_SINT: return VK_FORMAT_R8G8B8_SSCALED;
    case VK_FORMAT_R8G8B8A8_UINT: return VK_FORMAT_R8G8B8A8_USCALED; case VK_FORMAT_R8G8B8A8_SINT: return VK_FORMAT_R8G8B8A8_SSCALED;
    case VK_FORMAT_R16_UINT: return VK_FORMAT_R16_USCALED; case VK_FORMAT_R16_SINT: return VK_FORMAT_R16_SSCALED;
    case VK_FORMAT_R16G16_UINT: return VK_FORMAT_R16G16_USCALED; case VK_FORMAT_R16G16_SINT: return VK_FORMAT_R16G16_SSCALED;
    case VK_FORMAT_R16G16B16_UINT: return VK_FORMAT_R16G16B16_USCALED; case VK_FORMAT_R16G16B16_SINT: return VK_FORMAT_R16G16B16_SSCALED;
    case VK_FORMAT_R16G16B16A16_UINT: return VK_FORMAT_R16G16B16A16_USCALED; case VK_FORMAT_R16G16B16A16_SINT: return VK_FORMAT_R16G16B16A16_SSCALED;
    default: return f;
    }
}
// MTLVertexFormat -> VkFormat (0 = unsupported).
VkFormat n48_vkvfmt(MTLVertexFormat f) {
    switch (f) {
    case MTLVertexFormatUChar: return VK_FORMAT_R8_UINT; case MTLVertexFormatUChar2: return VK_FORMAT_R8G8_UINT; case MTLVertexFormatUChar3: return VK_FORMAT_R8G8B8_UINT; case MTLVertexFormatUChar4: return VK_FORMAT_R8G8B8A8_UINT;
    case MTLVertexFormatChar: return VK_FORMAT_R8_SINT; case MTLVertexFormatChar2: return VK_FORMAT_R8G8_SINT; case MTLVertexFormatChar3: return VK_FORMAT_R8G8B8_SINT; case MTLVertexFormatChar4: return VK_FORMAT_R8G8B8A8_SINT;
    case MTLVertexFormatUCharNormalized: return VK_FORMAT_R8_UNORM; case MTLVertexFormatUChar2Normalized: return VK_FORMAT_R8G8_UNORM; case MTLVertexFormatUChar3Normalized: return VK_FORMAT_R8G8B8_UNORM; case MTLVertexFormatUChar4Normalized: return VK_FORMAT_R8G8B8A8_UNORM;
    case MTLVertexFormatCharNormalized: return VK_FORMAT_R8_SNORM; case MTLVertexFormatChar2Normalized: return VK_FORMAT_R8G8_SNORM; case MTLVertexFormatChar3Normalized: return VK_FORMAT_R8G8B8_SNORM; case MTLVertexFormatChar4Normalized: return VK_FORMAT_R8G8B8A8_SNORM;
    case MTLVertexFormatUChar4Normalized_BGRA: return VK_FORMAT_B8G8R8A8_UNORM;
    case MTLVertexFormatUShort: return VK_FORMAT_R16_UINT; case MTLVertexFormatUShort2: return VK_FORMAT_R16G16_UINT; case MTLVertexFormatUShort3: return VK_FORMAT_R16G16B16_UINT; case MTLVertexFormatUShort4: return VK_FORMAT_R16G16B16A16_UINT;
    case MTLVertexFormatShort: return VK_FORMAT_R16_SINT; case MTLVertexFormatShort2: return VK_FORMAT_R16G16_SINT; case MTLVertexFormatShort3: return VK_FORMAT_R16G16B16_SINT; case MTLVertexFormatShort4: return VK_FORMAT_R16G16B16A16_SINT;
    case MTLVertexFormatUShortNormalized: return VK_FORMAT_R16_UNORM; case MTLVertexFormatUShort2Normalized: return VK_FORMAT_R16G16_UNORM; case MTLVertexFormatUShort3Normalized: return VK_FORMAT_R16G16B16_UNORM; case MTLVertexFormatUShort4Normalized: return VK_FORMAT_R16G16B16A16_UNORM;
    case MTLVertexFormatShortNormalized: return VK_FORMAT_R16_SNORM; case MTLVertexFormatShort2Normalized: return VK_FORMAT_R16G16_SNORM; case MTLVertexFormatShort3Normalized: return VK_FORMAT_R16G16B16_SNORM; case MTLVertexFormatShort4Normalized: return VK_FORMAT_R16G16B16A16_SNORM;
    case MTLVertexFormatHalf: return VK_FORMAT_R16_SFLOAT; case MTLVertexFormatHalf2: return VK_FORMAT_R16G16_SFLOAT; case MTLVertexFormatHalf3: return VK_FORMAT_R16G16B16_SFLOAT; case MTLVertexFormatHalf4: return VK_FORMAT_R16G16B16A16_SFLOAT;
    case MTLVertexFormatFloat: return VK_FORMAT_R32_SFLOAT; case MTLVertexFormatFloat2: return VK_FORMAT_R32G32_SFLOAT; case MTLVertexFormatFloat3: return VK_FORMAT_R32G32B32_SFLOAT; case MTLVertexFormatFloat4: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case MTLVertexFormatInt: return VK_FORMAT_R32_SINT; case MTLVertexFormatInt2: return VK_FORMAT_R32G32_SINT; case MTLVertexFormatInt3: return VK_FORMAT_R32G32B32_SINT; case MTLVertexFormatInt4: return VK_FORMAT_R32G32B32A32_SINT;
    case MTLVertexFormatUInt: return VK_FORMAT_R32_UINT; case MTLVertexFormatUInt2: return VK_FORMAT_R32G32_UINT; case MTLVertexFormatUInt3: return VK_FORMAT_R32G32B32_UINT; case MTLVertexFormatUInt4: return VK_FORMAT_R32G32B32A32_UINT;
    case MTLVertexFormatInt1010102Normalized: return VK_FORMAT_A2B10G10R10_SNORM_PACK32; case MTLVertexFormatUInt1010102Normalized: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    default: return VK_FORMAT_UNDEFINED;
    }
}
static VkBlendFactor n48_bf(MTLBlendFactor f, BOOL *bad) {
    switch (f) {
    case MTLBlendFactorZero: return VK_BLEND_FACTOR_ZERO; case MTLBlendFactorOne: return VK_BLEND_FACTOR_ONE;
    case MTLBlendFactorSourceColor: return VK_BLEND_FACTOR_SRC_COLOR; case MTLBlendFactorOneMinusSourceColor: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case MTLBlendFactorSourceAlpha: return VK_BLEND_FACTOR_SRC_ALPHA; case MTLBlendFactorOneMinusSourceAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case MTLBlendFactorDestinationColor: return VK_BLEND_FACTOR_DST_COLOR; case MTLBlendFactorOneMinusDestinationColor: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case MTLBlendFactorDestinationAlpha: return VK_BLEND_FACTOR_DST_ALPHA; case MTLBlendFactorOneMinusDestinationAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case MTLBlendFactorSourceAlphaSaturated: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case MTLBlendFactorBlendColor: return VK_BLEND_FACTOR_CONSTANT_COLOR; case MTLBlendFactorOneMinusBlendColor: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case MTLBlendFactorBlendAlpha: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case MTLBlendFactorOneMinusBlendAlpha: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    // roadmap-4k160 Metal 33: dual-source blending. The fragment's [[color(0), index(1)]] output is translated to Location 0 + Index 1
    // (libn48xlate 33) and the device is created with dualSrcBlend; without the feature these stay refused as before.
    case MTLBlendFactorSource1Color: if (N48R.dualSrc) return VK_BLEND_FACTOR_SRC1_COLOR; break;
    case MTLBlendFactorOneMinusSource1Color: if (N48R.dualSrc) return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR; break;
    case MTLBlendFactorSource1Alpha: if (N48R.dualSrc) return VK_BLEND_FACTOR_SRC1_ALPHA; break;
    case MTLBlendFactorOneMinusSource1Alpha: if (N48R.dualSrc) return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA; break;
    default: break;
    }
    *bad = YES; return VK_BLEND_FACTOR_ZERO;   // an unknown factor, or Source1* without dualSrcBlend
}
static VkBlendOp n48_bo(MTLBlendOperation o, BOOL *bad) {
    switch (o) { case MTLBlendOperationAdd: return VK_BLEND_OP_ADD; case MTLBlendOperationSubtract: return VK_BLEND_OP_SUBTRACT;
        case MTLBlendOperationReverseSubtract: return VK_BLEND_OP_REVERSE_SUBTRACT; case MTLBlendOperationMin: return VK_BLEND_OP_MIN;
        case MTLBlendOperationMax: return VK_BLEND_OP_MAX; default: *bad = YES; return VK_BLEND_OP_ADD; }
}
@implementation N48HSEntry @end
static NSMutableArray<N48HSEntry *> *n48hs_reg;
static NSLock *n48hs_lock;
static dispatch_queue_t n48hs_q;
static dispatch_source_t n48hs_timer;

NSString *n48_fn_sha(id fn) {   // sha256(bitcodeData) of a function, nil when it has none; build 18 (P3): the linked key when the function is a linked stage of the pipeline being created
    N48LinkCtx *lk_ = n48_lk_for(fn); if (lk_) return lk_->lsha;
    SEL sel = NSSelectorFromString(@"bitcodeData");
    NSData *bc = (fn && [fn respondsToSelector:sel]) ? ((NSData *(*)(id, SEL))objc_msgSend)(fn, sel) : nil;
    return bc.length ? n48_rsc_key(n48_sha256hex(bc), bc) : nil;
}
static int64_t n48hs_wall_ns(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (int64_t)t.tv_sec * 1000000000LL + t.tv_nsec; }
// First lookup directory holding a usable file (same order and sanity as the creation-time lookup).
static n48hs_obs n48hs_stat(NSString *sha, const char *ext, BOOL spv) {
    n48hs_obs o = {0};
    for (NSString *dir in n48_spv_dirs()) {
        if (n48x_dir_is_mem(dir)) {   // An entry of the memory-only store never changes: a fixed, old time stamp
            char nm[N48XM_NAME_MAX]; const void *mp = NULL; size_t ml = 0;
            if (!n48xm_name(nm, sizeof nm, sha.UTF8String, ext) || !n48xm_get(n48xm_shared(), nm, &mp, &ml)) continue;
            n48hs_obs mc = { 1, (uint64_t)ml, 1 };
            if (spv && !n48hs_spv_ok(&mc)) continue;
            return mc;
        }
        struct stat sb; NSString *path = [dir stringByAppendingPathComponent:[sha stringByAppendingString:@(ext)]];
        if (stat(path.fileSystemRepresentation, &sb) || !S_ISREG(sb.st_mode)) continue;
        n48hs_obs c = { 1, (uint64_t)sb.st_size, (int64_t)sb.st_mtimespec.tv_sec * 1000000000LL + sb.st_mtimespec.tv_nsec };
        if (spv && !n48hs_spv_ok(&c)) continue;
        return c;
    }
    return o;
}
static void n48hs_drop(N48HSEntry *e) {
    [n48hs_lock lock]; [n48hs_reg removeObjectIdenticalTo:e];
    if (!n48hs_reg.count && n48hs_timer) { dispatch_source_cancel(n48hs_timer); n48hs_timer = nil; }
    [n48hs_lock unlock];
}
static void n48hs_tick_all(void) {
    @autoreleasepool {
        [n48hs_lock lock]; NSArray<N48HSEntry *> *snap = [n48hs_reg copy]; [n48hs_lock unlock];
        for (N48HSEntry *e in snap) {
            id o = e->obj;
            if (!o || e->st.st == N48HS_SWAPPED || e->st.st == N48HS_GAVEUP) { n48hs_drop(e); continue; }
            n48hs_key_obs cur[N48HS_MAXKEY] = {{{0},{0}}};
            for (int k = 0; k < e->st.nkeys; k++) { cur[k].spv = n48hs_stat(e->shas[(NSUInteger)k], ".spv", YES); cur[k].meta = n48hs_stat(e->shas[(NSUInteger)k], ".meta.json", NO); }
            if (n48hs_tick(&e->st, n48hs_wall_ns(), cur) != N48HS_BUILD) continue;
            N48LOG("HOT-SWAP %s: spvcache complete and stable (attempt %d), building the real pipeline off the render thread", e->name.UTF8String, e->st.attempts);
            uint64_t t0 = n48_now(); BOOL ok = e->build(o); double ms = (double)(n48_now() - t0) / 1e6;
            if (n48hs_build_done(&e->st, ok, n48hs_wall_ns())) { N48LOG("HOT-SWAP %s: fallback -> real (built in %.3f ms)", e->name.UTF8String, ms); n48hs_drop(e); }
            else if (e->st.st == N48HS_GAVEUP) { N48LOG("HOT-SWAP %s: GAVE UP after %d failed builds (the fallback stays)", e->name.UTF8String, e->st.attempts); n48hs_drop(e); }
            else N48LOG("HOT-SWAP %s: build failed (attempt %d), will retry", e->name.UTF8String, e->st.attempts);
        }
    }
}
// shas: 2 (vertex, fragment) or 1 (kernel). obj is held weakly; a deallocated object drops out at the next tick.
static void n48hs_register(id obj, NSArray<NSString *> *shas, BOOL metaRequired, NSString *name, BOOL (^build)(id)) {
    if (n48_force_fallback() || !shas.count || shas.count > N48HS_MAXKEY) return;   // forced misses (r1 test) must stay fallbacks
    static dispatch_once_t once;
    dispatch_once(&once, ^{ n48hs_lock = [NSLock new]; n48hs_reg = [NSMutableArray array]; n48hs_q = dispatch_queue_create("navi48.hotswap", DISPATCH_QUEUE_SERIAL); });
    N48HSEntry *e = [N48HSEntry new]; e->obj = obj; e->shas = [shas copy]; e->name = [name copy]; e->build = [build copy];
    n48hs_init(&e->st, (int)shas.count, metaRequired ? 1 : 0);
    [n48hs_lock lock];
    [n48hs_reg addObject:e];
    if (!n48hs_timer) {
        n48hs_timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, n48hs_q);
        dispatch_source_set_timer(n48hs_timer, dispatch_time(DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC), 500 * NSEC_PER_MSEC, 100 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(n48hs_timer, ^{ n48hs_tick_all(); });
        dispatch_resume(n48hs_timer);
    }
    [n48hs_lock unlock];
    N48LOG("HOT-SWAP %s: registered (%lu key(s)%s)", name.UTF8String, (unsigned long)shas.count, metaRequired ? ", meta required" : "");
}

// ---- C1 (bundle build 6): the bounded synchronous wait on a spvcache miss (n48_gate.h n48g_sync_*) ----
// Only for a process the kernel admitted as an application (n48g_syncwait_applies): WindowServer, the root test switches and the force switch never wait. The caller has ALREADY dumped the AIR
// (the daemon cannot translate what it has not been given). Polls the lookup directories every N48G_SYNC_POLL_MS for every <sha>.spv (and, for a kernel, its .meta.json) for up to N48G_SYNC_WAIT_MS;
// N48G_SYNC_STRIKES consecutive timeouts switch the wait off for the process (a daemon that is not running must not cost 3 s per pipeline); a key that timed out once is never waited on again.
static pthread_mutex_t n48_sw_mu = PTHREAD_MUTEX_INITIALIZER;
static n48g_sync n48_sw_state;
static NSMutableSet<NSString *> *n48_sw_timedout;
BOOL n48_sync_wait(const char *what, NSArray<NSString *> *shas, BOOL needMeta) {
    if (!n48g_syncwait_applies(n48_is_ws(), atomic_load(&n48_app_admitted), n48_force_fallback(), n48_test_fb_as_ws()) || !shas.count) return NO;
    NSString *key = [shas componentsJoinedByString:@"+"];
    pthread_mutex_lock(&n48_sw_mu);
    const int allowed = n48g_sync_allowed(&n48_sw_state) && ![n48_sw_timedout containsObject:key];
    pthread_mutex_unlock(&n48_sw_mu);
    if (!allowed) return NO;
    const uint64_t t0 = n48_now(); BOOL found = NO; int step;
    for (;;) {
        BOOL all = YES;
        for (NSString *sha in shas) { if (!n48hs_stat(sha, ".spv", YES).present || (needMeta && !n48hs_stat(sha, ".meta.json", NO).present)) { all = NO; break; } }
        found = all;
        const int el = (int)((n48_now() - t0) / 1000000ull);
        step = n48g_sync_step(el, found);
        if (step <= 0) break;
        usleep((useconds_t)step * 1000u);
    }
    const double ms = (double)(n48_now() - t0) / 1e6;
    pthread_mutex_lock(&n48_sw_mu);
    n48g_sync_result(&n48_sw_state, found ? 1 : 0);
    if (!found) { if (!n48_sw_timedout) n48_sw_timedout = [NSMutableSet set]; [n48_sw_timedout addObject:key]; }
    const int strikes = n48_sw_state.strikes;
    pthread_mutex_unlock(&n48_sw_mu);
    if (found) N48LOG("SYNC-WAIT %s: translation arrived after %.0f ms (no fallback)", what, ms);
    else N48LOG("SYNC-WAIT %s: no translation within %d ms (strike %d of %d); the hot-swap fallback is used%s", what, N48G_SYNC_WAIT_MS, strikes, N48G_SYNC_STRIKES, strikes >= N48G_SYNC_STRIKES ? "; waiting is now OFF for this process" : "");
    return found;
}

// Returns the cached SPIR-V for fn, or nil with *err code 40 (no bitcodeData) / 41 (miss, or N48M_FORCE_FALLBACK).
// *fname gets the function name for logs; *meta the <sha>.meta.json sidecar when present. Reflection reads the entry-point name out of the SPIR-V itself.
// (B2) is this cached module usable? A refused one is logged once per file and treated as a miss (the next lookup
// directory is tried). In this process's OWN cache directory it is also set aside as <sha>.spv.bad (with its .meta.json), so
// the translator runs again instead of finding the broken file "already installed"; the bundle's and the daemon's directories
// are never written.
static BOOL n48_spv_cache_ok(NSData *spv, NSString *path, NSString *sha) {
    char why[200];
    if (n48_spv_valid(spv.bytes, spv.length, why, sizeof why)) return YES;
    static NSMutableSet *told; BOOL first;
    @synchronized ([Navi48Device class]) { if (!told) told = [NSMutableSet set]; first = ![told containsObject:path]; if (first) [told addObject:path]; }
    NSString *u = N48XL.dirNS; const BOOL own = u && [path hasPrefix:u];
    BOOL moved = NO;
    if (own) {
        NSString *bad = [path stringByAppendingString:@".bad"];
        moved = rename(path.fileSystemRepresentation, bad.fileSystemRepresentation) == 0;
        NSString *m = [[path stringByDeletingPathExtension] stringByAppendingString:@".meta.json"];
        (void)rename(m.fileSystemRepresentation, [m stringByAppendingString:@".bad"].fileSystemRepresentation);
    }
    if (first) N48LOG("spvcache REFUSED %s (%s): %s; treated as a miss%s", sha.UTF8String, path.UTF8String, why,
                      moved ? ", set aside as .bad so it is translated again" : own ? " (could not be set aside)" : " (not our directory: left in place)");
    return NO;
}
// Synthetic stages are private, memory-only translator results.
static NSData *n48_spv_lookup_impl(id fn, const char *role, NSError **err, NSString **fname, NSDictionary **meta) {
    BOOL rtHandled=NO; NSData *rtSpv=n48_rt_spv(fn,role,err,fname,meta,&rtHandled); if(rtHandled)return rtSpv; // M72
    if (n48_m3_status() == N48M3_ENABLED) { NSData *m = n48_mesh_spv(fn, fname, meta); if (m) return m; }
    SEL sel = NSSelectorFromString(@"bitcodeData");
    NSData *bc = (fn && [fn respondsToSelector:sel]) ? ((NSData *(*)(id, SEL))objc_msgSend)(fn, sel) : nil;
    if (fname) *fname = (fn && [fn respondsToSelector:@selector(name)]) ? [fn name] : @"?";
    if (!bc.length) {
        N48_ONCE("function '%s' (class %s) has no bitcodeData: a Core Image / stitched library function (or a binary archive function) the translator cannot see; no pipeline is built for it", (fn && [fn respondsToSelector:@selector(name)]) ? [[fn name] UTF8String] : "?", fn ? class_getName(object_getClass(fn)) : "nil");
        if (err) *err = n48_err(40, [NSString stringWithFormat:@"%s function has no bitcodeData", role]); return nil; }
    if (n48_force_fallback()) { if (err) *err = n48_err(41, [NSString stringWithFormat:@"N48M_FORCE_FALLBACK: %s treated as a spvcache miss", role]); return nil; }
    NSString *sha = n48_rsc_key(n48_sha256hex(bc), bc);
    NSString *path = nil; NSData *spv = nil;
    N48LinkCtx *lk = n48_lk_for(fn);   // build 18 (P3): a linked stage looks under the linked key first, then under the entry's own sha (an entry that needs none of its dependencies translates alone)
    for (NSString *cs in (lk ? @[ lk->lsha, sha ] : @[ sha ])) {
        for (NSString *dir in n48_spv_dirs()) {   // H2: bundle spvcache first, then the side directory
            path = [dir stringByAppendingPathComponent:[cs stringByAppendingString:@".spv"]];
            spv = n48x_dir_read(dir, cs, ".spv");   // A directory or the memory-only store
            if (spv.length && n48_spv_cache_ok(spv, path, cs)) break;   // (B2) the whole module is checked, not only its size
            spv = nil;
        }
        if (spv) { sha = cs; break; }
    }
    if (!spv) { if (err) *err = n48_err(41, [NSString stringWithFormat:@"spvcache miss for %s: %@", role, [[n48_spv_dirs().firstObject stringByAppendingPathComponent:sha] stringByAppendingString:@".spv"]]); return nil; }
    if (meta) *meta = n48_meta_for(sha);
    n48x_touch_hit(path, sha);
    N48LOG("spvcache hit %s: %s (%lu bytes%s)", role, path.UTF8String, (unsigned long)spv.length, (meta && *meta) ? ", meta" : ", no meta");
    return spv;
}

NSData *n48_spv_lookup(id fn, const char *role, NSError **err, NSString **fname, NSDictionary **meta) {
    uint64_t t_ = n48_now(); NSData *d = n48_spv_lookup_impl(fn, role, err, fname, meta); n48t_add(&T1.spv, n48_now() - t_); return d;
}

// A render pipeline WITHOUT a fragment function. Metal allows it (rasterization on, depth / stencil tests and writes happen, no
// colour is written): RenderBox draws the edges of large paths into the stencil that way ("path_edges"), and the icon renderer uses it for
// icons above a certain size. This bundle refused such a pipeline ("fragment function has no bitcodeData"), RenderBox logged a
// precondition failure and the icon came out empty (16 Nov 2026: Telegram 512 pt @2x blank, 128 pt drawn). The pipeline code is built
// around two stages, so the missing one becomes this module: a fragment shader with an empty main and no outputs. The existing rule
// "the fragment stage does not write output N: write mask 0" then keeps every colour attachment untouched, as Metal specifies.
//   OpCapability Shader / OpMemoryModel Logical GLSL450 / OpEntryPoint Fragment %4 "main" / OpExecutionMode %4 OriginUpperLeft
//   %2 = OpTypeVoid / %3 = OpTypeFunction %2 / %4 = OpFunction %2 None %3 / %1 = OpLabel / OpReturn / OpFunctionEnd
static const uint32_t n48_nofs_spv[] = {
    0x07230203u, 0x00010000u, 0u, 5u, 0u,
    (2u << 16) | 17u, 1u,
    (3u << 16) | 14u, 0u, 1u,
    (5u << 16) | 15u, 4u, 4u, 0x6e69616du, 0u,
    (3u << 16) | 16u, 4u, 7u,
    (2u << 16) | 19u, 2u,
    (3u << 16) | 33u, 3u, 2u,
    (5u << 16) | 54u, 2u, 4u, 0u, 3u,
    (2u << 16) | 248u, 1u,
    (1u << 16) | 253u,
    (1u << 16) | 56u,
};
// The fragment stage of a render pipeline descriptor: the cached SPIR-V of its function, or the empty module when it has none.
static NSData *n48_fs_lookup(MTLRenderPipelineDescriptor *d, NSError **err, NSString **fname, NSDictionary **meta) {
    id ff = d.fragmentFunction;
    if (!ff) {
        if (fname) *fname = @"(no fragment function)"; if (meta) *meta = nil;
        N48_ONCE("pipeline without a fragment function: built with an empty fragment stage (depth / stencil only, no colour written)");
        return [NSData dataWithBytesNoCopy:(void *)n48_nofs_spv length:sizeof n48_nofs_spv freeWhenDone:NO];
    }
    return n48_spv_lookup(ff, "fragment", err, fname, meta);
}

// The position a vertex shader writes is INVARIANT. A depth pre-pass and the colour pass that follows it (depth
// test Equal / LessEqual) draw the same mesh with two different vertex functions and need bit-identical depths. A Direct3D-style engine
// takes that for granted; here RADV optimised the two functions' position arithmetic differently (fused multiply-adds), the depths differed
// in the last bits and the depth test threw fragments away in patches: Lara's trousers in Rise of the Tomb Raider came out with black,
// hatched-edged blotches (the "leopard" pattern; found with the pixel probe: not even the first instruction of the fragment shader ran
// there). The module gets `Invariant` on its Position built-in (variable or block member), which makes RADV evaluate everything that
// feeds it exactly as written. Applications only; /private/tmp/n48m-noinvariant turns it off. Returns a malloc'd copy, or NULL when the
// module has no Position built-in, already carries the decoration, or does not parse.
static uint32_t *n48_spv_invariant(const uint32_t *w, size_t nw, size_t *outw) {
    if (nw < 6 || w[0] != 0x07230203u) return NULL;
    size_t i = 5, at = 0; uint32_t target = 0, mem = 0; int member = 0;
    while (i < nw) {
        const uint32_t op = w[i] & 0xffffu, n = w[i] >> 16;
        if (!n || i + n > nw) return NULL;
        if (op == 54u) break;   // OpFunction: the annotations are over
        if (op == 71u && n >= 3 && w[i + 2] == 18u) return NULL;                 // OpDecorate ... Invariant: nothing to add
        if (op == 72u && n >= 4 && w[i + 3] == 18u) return NULL;                 // OpMemberDecorate ... Invariant
        if (!at && op == 71u && n >= 4 && w[i + 2] == 11u && w[i + 3] == 0u) { target = w[i + 1]; member = 0; at = i + n; }                    // OpDecorate id BuiltIn Position
        if (!at && op == 72u && n >= 5 && w[i + 3] == 11u && w[i + 4] == 0u) { target = w[i + 1]; mem = w[i + 2]; member = 1; at = i + n; }   // OpMemberDecorate struct member BuiltIn Position
        i += n;
    }
    if (!at) return NULL;
    const size_t add = member ? 4u : 3u; uint32_t *o = (uint32_t *)malloc((nw + add) * 4u);
    if (!o) return NULL;
    memcpy(o, w, at * 4u);
    if (member) { o[at] = (4u << 16) | 72u; o[at + 1] = target; o[at + 2] = mem; o[at + 3] = 18u; }
    else { o[at] = (3u << 16) | 71u; o[at + 1] = target; o[at + 2] = 18u; }
    memcpy(o + at + add, w + at, (nw - at) * 4u);
    *outw = nw + add; return o;
}
VkShaderModule n48_spv_module(const void *code, size_t bytes, const char *role, NSError **err) {
    uint32_t *inv = NULL;
    if (role && !strcmp(role, "vertex") && !n48_is_ws() && !(bytes & 3u)) {
        static _Atomic int off = -1; int o = atomic_load(&off);
        if (o < 0) { o = access("/private/tmp/n48m-noinvariant", F_OK) == 0; atomic_store(&off, o); N48LOG("Metal 172: vertex positions are %s", o ? "NOT marked invariant (/private/tmp/n48m-noinvariant)" : "invariant (/private/tmp/n48m-noinvariant turns it off)"); }
        // The canonicaliser also turns fused multiply-adds into products and sums (a pre-pass written with fma against a colour pass
        // written without: far terrain of Rise of the Tomb Raider) and orders sums independently of the vertex attribute location.
        // First the Position canonicaliser (n48_spvcanon.h): the invariant decoration alone was not enough, the two vertex functions
        // of a pre-pass / colour-pass pair come out of the Metal compiler with their additions in a different order. /private/tmp/n48m-noposorder
        // turns it off.
        static _Atomic int coff = -1; int co = atomic_load(&coff); uint32_t *can = NULL; size_t nwc = 0;
        if (co < 0) { co = access("/private/tmp/n48m-noposorder", F_OK) == 0; atomic_store(&coff, co); N48LOG("Metal 175: vertex position arithmetic is %s", co ? "left as written (/private/tmp/n48m-noposorder)" : "put into one canonical order (/private/tmp/n48m-noposorder turns it off)"); }
        if (!o && !co) {
            unsigned cnt[2] = { 0, 0 }; static _Atomic uint64_t nmod, nch;
            can = n48_spv_canon_position((const uint32_t *)code, bytes / 4u, &nwc, cnt, NULL);
            const uint64_t k = atomic_fetch_add(&nmod, 1) + 1; if (can) atomic_fetch_add(&nch, 1);
            if (k <= 3 || (k & (k - 1)) == 0) N48LOG("Metal 175: vertex module #%llu: %s (%u sums, %u dot products); %llu rewritten so far", (unsigned long long)k, can ? "position arithmetic reordered" : "left as it is", cnt[0], cnt[1], (unsigned long long)atomic_load(&nch));
            if (can) { code = can; bytes = nwc * 4u; }
        }
        size_t nw2 = 0;
        if (!o && (inv = n48_spv_invariant((const uint32_t *)code, bytes / 4u, &nw2)) != NULL) { code = inv; bytes = nw2 * 4u; }
        if (can && inv) { free(can); can = NULL; }   // the decorated copy is the one in use
        if (can) inv = can;                          // freed after the module is created
    }
    VkShaderModuleCreateInfo smc = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = bytes, .pCode = code };
    VkShaderModule m = VK_NULL_HANDLE; uint64_t t_ = n48_now(); VkResult r = vkCreateShaderModule(N48R.dev, &smc, NULL, &m); n48t_add(&T1.shm, n48_now() - t_);
    free(inv);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(42, [NSString stringWithFormat:@"vkCreateShaderModule(%s) = %d", role, r]); return VK_NULL_HANDLE; }
    return m;
}

// ---- Metal 149 (20 Nov 2026): a fragment input is linked to the vertex output of the same NAME ----
// Metal matches the two stages by the attribute name ("user(TEXCOORD1)"), whatever the order and however many of the outputs the fragment
// function reads. The translator numbers each stage on its own (Location 0, 1, ... in declaration order), so a fragment function that reads
// only the second output got the first one. Card, Rise of the Tomb Raider: the last full-screen copy (vertex outputs idxVarying1 + idxVarying2,
// the fragment reads idxVarying2 = the texture coordinate) sampled one corner texel for the whole screen: a black picture. The suite's
// varying_by_name test shows the same with three plain outputs. Applications only (a process that translates in process); OpenGL's generated
// functions and every process without the translator keep the declaration order.
// n48m149_vary: the stage's varyings as @[ @[ @(location), name ], ... ] (empty = none), nil = not known (no remap then). Sources: this
// process's table, <cache>/<plain sha of the bitcode>.vary, else one job on the translation worker (reader + the library's complete
// reflection, 1 - 6 ms for an ordinary shader), whose answer is written to that file.
static NSArray *n48m149_parse(NSData *js) {
    if (!js.length) return nil;
    id o = [NSJSONSerialization JSONObjectWithData:js options:0 error:NULL];
    if (![o isKindOfClass:[NSArray class]]) return nil;
    NSMutableArray *r = [NSMutableArray array];
    for (id v in (NSArray *)o) {
        if (![v isKindOfClass:[NSDictionary class]]) return nil;
        id loc = v[@"location"], sem = v[@"user_semantic"];
        if (![loc isKindOfClass:[NSNumber class]] || ![sem isKindOfClass:[NSString class]] || ![(NSString *)sem length] || [loc unsignedIntValue] >= 32) return nil;   // a varying without a name: the order is all there is
        [r addObject:@[ loc, sem ]];
    }
    return r;
}
static NSArray *n48m149_vary(id fn) {
    NSString *dir = n48x_user_dir(); if (!dir || !fn) return nil;
    SEL sel = NSSelectorFromString(@"bitcodeData");
    NSData *bc = [fn respondsToSelector:sel] ? ((NSData *(*)(id, SEL))objc_msgSend)(fn, sel) : nil;
    if (!bc.length) return nil;
    NSString *sha = n48_rsc_key(n48_sha256hex(bc), bc);   // A get_num_samples function is read per pipeline sample count (its own key)
    const uint32_t rsc233 = (n48_tl_rsc && n48_needs_rsc(bc)) ? n48_tl_rsc : 0;
    static NSMutableDictionary *tab; id hit;
    @synchronized ([N48LinkCtx class]) { if (!tab) tab = [NSMutableDictionary dictionary]; hit = tab[sha]; }
    if (hit) return hit == (id)[NSNull null] ? nil : hit;
    const BOOL mem = n48x_dir_is_mem(dir);
    NSArray *r = nil; BOOL final = NO;
    if (!mem) { NSData *f = n48x_dir_read(dir, sha, N48X_EXT_VARY); if (f.length) { r = n48m149_parse(f); final = YES; } }   // a file that says "null": asked before, not known
    if (!final) {
        pthread_mutex_lock(&N48XL.mu);
        if (!N48XL.engineInit) {
            const char *rl = n48_allow() ? getenv("N48M_TEST_LLVM_LIB") : NULL;
            n48x_engine_init(&N48XL.eng, NULL, NULL, rl, n48x_xlib_path().fileSystemRepresentation, N48X_WORKER_STACK);
            N48XL.engineInit = 1;
        }
        pthread_mutex_unlock(&N48XL.mu);
        char err[256], *out = NULL; size_t ol = 0; const uint64_t t0 = n48_now();
        const int rc = n48x_engine_run_vary(&N48XL.eng, sha.UTF8String, bc.bytes, bc.length, rsc233, 10000, &out, &ol, err, sizeof err);
        static _Atomic int told;
        if (rc == N48X_E_TIMEOUT) {   // the worker is busy: this pipeline keeps the declaration order, the next one asks again
            if (atomic_fetch_add(&told, 1) < 8) N48LOG("Metal 149: the varyings of %s were not ready in 10 s (worker busy); this pipeline keeps the declaration order", [[fn name] UTF8String]);
            free(out); return nil;
        }
        if (rc == N48X_OK && out) r = n48m149_parse([NSData dataWithBytesNoCopy:out length:ol freeWhenDone:NO]);
        else if (atomic_fetch_add(&told, 1) < 8) N48LOG("Metal 149: no varyings for %s (code %d: %s); declaration order kept", [[fn name] UTF8String], rc, err);
        if (!mem) {
            char vp[N48X_PATH_MAX];
            if (n48x_file_path(vp, sizeof vp, dir.fileSystemRepresentation, sha.UTF8String, N48X_EXT_VARY)) (void)n48x_write_atomic(vp, (r && out) ? out : "null", (r && out) ? ol : 4);
        }
        free(out);
        (void)t0;
    }
    @synchronized ([N48LinkCtx class]) { tab[sha] = r ? (id)r : (id)[NSNull null]; }
    return r;
}
// The fragment module with its inputs moved to the locations of the vertex outputs of the same names, or fsd itself (nothing to change / not known).
static NSData *n48m149_link(id vfn, id ffn, NSData *vsd, NSData *fsd, const char *vname, const char *fname) {
    if (!vfn || !ffn || fsd.length < 20 || (fsd.length & 3) || vsd.length < 20) return fsd;
    // the fragment module's Input variables with a Location (and the vertex module's Output locations, for the check below)
    uint32_t inId[32], inLoc[32], nIn = 0, vOut = 0; BOOL odd = NO;
    for (int pass = 0; pass < 2; pass++) {
        NSData *m = pass ? vsd : fsd; const uint32_t *w = m.bytes; const size_t n = m.length / 4;
        uint32_t did[96], dloc[96], nd = 0, vid[96], nv = 0; const uint32_t want = pass ? 3u : 1u;   // storage class Output / Input
        for (size_t i = 5; i < n; ) {
            const uint32_t op = w[i] & 0xffffu, len = w[i] >> 16;
            if (!len || i + len > n) { odd = YES; break; }
            if (op == 71 && len == 4 && w[i + 2] == 30) { if (nd < 96) { did[nd] = w[i + 1]; dloc[nd++] = w[i + 3]; } else odd = YES; }
            else if (op == 72 && len >= 4 && w[i + 3] == 30) odd = YES;                    // a Location on a struct member: an interface block, not handled
            else if (op == 59 && len >= 4 && w[i + 3] == want) { if (nv < 96) vid[nv++] = w[i + 2]; else odd = YES; }
            i += len;
        }
        if (odd) return fsd;
        for (uint32_t a = 0; a < nv; a++) for (uint32_t b = 0; b < nd; b++) if (did[b] == vid[a]) {
            if (dloc[b] >= 32) return fsd;
            if (pass) vOut |= 1u << dloc[b]; else if (nIn < 32) { inId[nIn] = vid[a]; inLoc[nIn++] = dloc[b]; }
        }
    }
    if (!nIn) return fsd;   // the fragment function reads no varying
    NSArray *vv = n48m149_vary(vfn), *fv = n48m149_vary(ffn);
    if (!vv || !fv) return fsd;
    // old fragment location -> new: the vertex output of the same name. A name the vertex stage does not have (Metal refuses such a pipeline):
    // nothing is changed, the pipeline keeps the declaration order it had before Metal 149.
    uint32_t map[32]; BOOL have[32] = { NO }; uint32_t change = 0;
    (void)vOut;
    for (NSArray *f in fv) {
        const uint32_t fl = [f[0] unsignedIntValue]; uint32_t nl = UINT32_MAX;
        for (NSArray *v in vv) if ([v[1] isEqualToString:f[1]]) { nl = [v[0] unsignedIntValue]; break; }
        if (nl == UINT32_MAX) {
            static _Atomic int toldU;
            if (atomic_fetch_add(&toldU, 1) < 8) N48LOG("Metal 149: fragment input %s of %s has no vertex output of that name in %s; declaration order kept", [f[1] UTF8String], fname, vname);
            return fsd;
        }
        if (have[fl]) return fsd;   // two varyings at one location: not the layout this understands
        have[fl] = YES; map[fl] = nl;
    }
    for (uint32_t a = 0; a < nIn; a++) { if (!have[inLoc[a]]) return fsd; if (map[inLoc[a]] != inLoc[a]) change++; }   // every input of the module must be one the reflection names
    if (!change) return fsd;
    for (uint32_t a = 0; a < nIn; a++) for (uint32_t b = a + 1; b < nIn; b++) if (map[inLoc[a]] == map[inLoc[b]]) return fsd;
    NSMutableData *o = [fsd mutableCopy]; uint32_t *w = o.mutableBytes; const size_t n = o.length / 4;
    for (size_t i = 5; i < n; ) {
        const uint32_t op = w[i] & 0xffffu, len = w[i] >> 16;
        if (!len || i + len > n) return fsd;
        if (op == 71 && len == 4 && w[i + 2] == 30) for (uint32_t a = 0; a < nIn; a++) if (inId[a] == w[i + 1]) { w[i + 3] = map[inLoc[a]]; break; }
        i += len;
    }
    static _Atomic int told;
    if (atomic_fetch_add(&told, 1) < 12) {
        NSMutableString *t = [NSMutableString string];
        for (uint32_t a = 0; a < nIn; a++) if (map[inLoc[a]] != inLoc[a]) [t appendFormat:@" %u->%u", inLoc[a], map[inLoc[a]]];
        N48LOG("Metal 149: fragment inputs of %s linked by name to the outputs of %s:%s", fname, vname, t.UTF8String);
    }
    return o;
}

@implementation N48RenderPipelineState
- (BOOL)n48IndirectReady { return n48i_render_contract(_m59PushSize,_fallback); }
- (instancetype)initWithDevice:(id)dev descriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)err { return [self initWithDevice:dev descriptor:d noFallback:NO error:err]; }
- (const char *)n48VName { return _vnm; }
- (const char *)n48FName { return _fnm; }
- (N48RenderPipelineState *)n48Real { uintptr_t p = n48hs_load(&_realp); return p ? (__bridge N48RenderPipelineState *)(void *)p : nil; }
// Runs on the watcher queue. Builds a complete NEW pipeline object from the recorded descriptor (no fallback allowed, no AIR dump) and publishes it.
- (BOOL)n48HotRebuild {
    if (!_hsDesc) return NO;
    NSError *e = nil;
    N48_LK_SCOPE; n48x_linkage_render(_hsDesc);   // build 18 (P3): the rebuild re-reads the descriptor's linkage on the watcher thread, so it looks under the same linked key
    N48RenderPipelineState *r = [[N48RenderPipelineState alloc] initWithDevice:_dev descriptor:_hsDesc noFallback:YES error:&e];
    if (!r) { N48LOG("HOT-SWAP rebuild failed: %s", e.localizedDescription.UTF8String); return NO; }
    r->_lbl = _lbl;
    uintptr_t v = (uintptr_t)CFBridgingRetain(r);
    if (!n48hs_install(&_realp, v)) { CFRelease((CFTypeRef)v); return NO; }   // lost a race (cannot happen: one watcher): keep the first
    return YES;
}
- (instancetype)initWithDevice:(id)dev descriptor:(MTLRenderPipelineDescriptor *)d noFallback:(BOOL)nofb error:(NSError **)err {
    N48_RSC_SCOPE((uint32_t)(d.rasterSampleCount ? d.rasterSampleCount : 1));   // The sample count every stage lookup / translation of this pipeline uses
    self = [super init];
    if (!self) return nil;
    _dev = dev; _lock = [NSLock new]; _variants = [NSMutableDictionary dictionary]; _owned = [NSMutableArray array];
    if (!n48_radv_open(err)) return nil;
    if (!n48v_render(self,dev,&d,err)) return nil;
    if(n48v_has(self))nofb=YES;
    if (d.supportIndirectCommandBuffers) nofb=YES; // M77: requested replay must have real stages
    if (!n48_tess_configure(self,dev,&d,err)) return nil;
    if (n48_tess_flags(self) != VK_SHADER_STAGE_VERTEX_BIT) nofb=YES;
    // 11e: SPIR-V from the cache; on a miss in WindowServer (or N48M_FORCE_FALLBACK with N48M_ALLOW) build BOTH stages
    // from the built-in magenta shaders instead of failing (the AIR is dumped by the caller-side n48_dump_pipeline).
    NSString *vname = nil, *fname = nil; NSError *e1 = nil, *e2 = nil; NSDictionary *mv_ = nil, *mf_ = nil;
    NSData *vsd = n48_spv_lookup(d.vertexFunction, "vertex", &e1, &vname, &mv_);
    NSData *fsd = n48_fs_lookup(d, &e2, &fname, &mf_);
    n48_rt_pipeline(self,mv_,0); n48_rt_pipeline(self,mf_,1); // M72
    if(n48_rt_is_ray(d.vertexFunction) || n48_rt_is_ray(d.fragmentFunction)) nofb=YES;
    strlcpy(_vnm, vname.UTF8String ? vname.UTF8String : "?", sizeof _vnm); strlcpy(_fnm, fname.UTF8String ? fname.UTF8String : "?", sizeof _fnm);
    BOOL fb = NO;
    if (!vsd || !fsd) {
        NSError *e = e1 ? e1 : e2;
        const BOOL inproc = (e.code == 41 && (!nofb || n48v_has(self) || d.supportIndirectCommandBuffers || n48_rt_is_ray(d.vertexFunction) || n48_rt_is_ray(d.fragmentFunction)) && n48x_active()) ? YES : NO;   // The same for a pipeline with a ray stage (card: "spvcache miss" for the plain stage). Metal 76 (reviewer): M77 forbids the PLACEHOLDER for a pipeline that asks for indirect command buffers (engines set that on every pipeline); its shaders must still be translated in process on a cache miss. Metal 73 (reviewer): a table stage forbids the PLACEHOLDER, not the in-process translation of the pipeline's other, ordinary stage (card probe: "spvcache miss for vertex")
        if (inproc) {   // bundle 14: translate in this process first (the AIR dump and the daemon wait below are then skipped); a failure or a timeout falls through to today's fallback + hot-swap
            const uint64_t dl = n48_now() + (uint64_t)N48G_SYNC_WAIT_MS * 1000000ull;
            const BOOL tv = vsd ? YES : n48x_translate_fn(d.vertexFunction, "vertex", dl), tf = fsd ? YES : n48x_translate_fn(d.fragmentFunction, "fragment", dl);
            if (tv && tf) {
                e1 = nil; e2 = nil; mv_ = nil; mf_ = nil;
                vsd = n48_spv_lookup(d.vertexFunction, "vertex", &e1, &vname, &mv_);
                fsd = n48_fs_lookup(d, &e2, &fname, &mf_);
                strlcpy(_vnm, vname.UTF8String ? vname.UTF8String : "?", sizeof _vnm); strlcpy(_fnm, fname.UTF8String ? fname.UTF8String : "?", sizeof _fnm);
            }
        }
    }
    if (!vsd || !fsd) {
        if (atomic_load_explicit(&n48gl_live, memory_order_relaxed) && (n48glrefl_is_gl(d.vertexFunction) || n48glrefl_is_gl(d.fragmentFunction))) {
            if (err) *err=n48_err(194,@"GL pipeline translation failed; no placeholder reflection");
            N48_ONCE("GL pipeline refused: translation failed (renderer may use software processing)"); return nil;
        }
        NSError *e = e1 ? e1 : e2;
        const BOOL inproc = (e.code == 41 && !nofb && n48x_active()) ? YES : NO;
        if (e.code == 41 && n48_fallback_ok() && !nofb) {
            if (!inproc) (void)n48_dump_pipeline(d);   // C1: dump FIRST (the daemon translates what it is given), then (applications only) wait up to 3 s for it; bundle 14: not when this process translates in process
            if (!inproc && n48g_syncwait_applies(n48_is_ws(), atomic_load(&n48_app_admitted), n48_force_fallback(), n48_test_fb_as_ws())) {
                NSMutableArray<NSString *> *want = [NSMutableArray array];
                NSString *sv_ = n48_fn_sha(d.vertexFunction), *sf_ = n48_fn_sha(d.fragmentFunction);
                if (sv_) [want addObject:sv_];
                if (sf_) [want addObject:sf_];
                if (n48_sync_wait("render", want, NO)) {
                    e1 = nil; e2 = nil; mv_ = nil; mf_ = nil;
                    vsd = n48_spv_lookup(d.vertexFunction, "vertex", &e1, &vname, &mv_);
                    fsd = n48_fs_lookup(d, &e2, &fname, &mf_);
                    strlcpy(_vnm, vname.UTF8String ? vname.UTF8String : "?", sizeof _vnm); strlcpy(_fnm, fname.UTF8String ? fname.UTF8String : "?", sizeof _fnm);
                }
            }
            if (!vsd || !fsd) {
                fb = YES; _fallback = YES;
                N48LOG("FALLBACK %s / %s (%s)", vname.UTF8String, fname.UTF8String, e.localizedDescription.UTF8String);
            }
        } else { if (err) *err = e; return nil; }
    }
    if (atomic_load_explicit(&n48gl_live, memory_order_relaxed) && n48glrefl_is_gl(d.vertexFunction)) {
        n48gl108_descriptor(d,"pipeline");
        uint32_t *v=NULL,*f=NULL; size_t nv=0,nf=0;
        // Vulkan PointCoord appears lower-left after GL's viewport convention on this path.
        BOOL flip = !n48gl94_bool(d,@"isPointCoordLowerLeft");
        if (!n48gl94_spv(vsd.bytes,vsd.length/4,1,0,&v,&nv) || !n48gl94_spv(fsd.bytes,fsd.length/4,0,flip,&f,&nf)) {
            free(v);free(f);   // reviewer: a module the post-pass does not understand is used AS TRANSLATED (as until Metal 93), not refused
            N48_ONCE("GL builtin post-pass: unsupported SPIR-V interface; the pipeline keeps the translated modules (no default PointSize / PointCoord flip)");
        } else {
        if (nv*4 > vsd.length) N48_ONCE("GL vertex post-pass: added default PointSize = 1");
        if (nf*4 > fsd.length) N48_ONCE("GL fragment post-pass: inverted PointCoord.y for upper-left origin");
        vsd=[NSData dataWithBytesNoCopy:v length:nv*4 freeWhenDone:YES]; fsd=[NSData dataWithBytesNoCopy:f length:nf*4 freeWhenDone:YES];
        }
        if (!n48gl94_bool(d,@"isPointSizeOutputVS")) N48_ONCE("GL fixed point size: renderer profile does not send setPointSize; dynamic size override remains unavailable");
    }
    N48sRefl *rv = NULL, *rf = NULL; N48sMod mv = {0}, mf = {0}; char vep[128] = "main", fep[128] = "main";
    NSData *fsp = nil;
    if (!fb && d.fragmentFunction && n48x_active() && n48_tess_flags(self) == VK_SHADER_STAGE_VERTEX_BIT && !n48glrefl_is_gl(d.vertexFunction) && !n48glrefl_is_gl(d.fragmentFunction) &&
        !n48_rt_is_ray(d.vertexFunction) && !n48_rt_is_ray(d.fragmentFunction))
        fsd = n48m149_link(d.vertexFunction, d.fragmentFunction, vsd, fsd, _vnm, _fnm);   // Fragment inputs take the locations of the vertex outputs of the same names
    if (!fb) {
        char why[256] = "";
        // Metal 52 BEGIN fs_set: step E. With the switch on the heap's set keeps its number (every other set still becomes set 1).
        if (n48_m3_status() == N48M3_ENABLED) fsp = n48_m3_spv_set(fsd, 1); else
        // Metal 52 END fs_set
        fsp = n48_spv_set(fsd, 1);   // fragment descriptors live in set 1 (binding-model comment above)
        rv = calloc(1, sizeof *rv); rf = calloc(1, sizeof *rf);
        BOOL bad = NO;
        if (n48s_parse(vsd.bytes, vsd.length / 4, &mv, why, sizeof why) || !mv.has_ep || mv.ep_model != 0 || n48s_reflect(&mv, 0, rv)) {
            if (err) *err = n48_err(51, [NSString stringWithFormat:@"vertex SPIR-V reflection: %s", why[0] ? why : rv->why[0] ? rv->why : "no/wrong entry point"]); bad = YES; }
        else if (n48s_parse(fsp.bytes, fsp.length / 4, &mf, why, sizeof why) || !mf.has_ep || mf.ep_model != 4 || n48s_reflect(&mf, 1, rf)) {
            if (err) *err = n48_err(52, [NSString stringWithFormat:@"fragment SPIR-V reflection: %s", why[0] ? why : rf->why[0] ? rf->why : "no/wrong entry point"]); bad = YES; }
        if (!bad) { strlcpy(vep, mv.ep_name, sizeof vep); strlcpy(fep, mf.ep_name, sizeof fep); }
        n48s_free(&mv); n48s_free(&mf);
        if (bad) { free(rv); free(rf); return nil; }
    }
    if (!n48_tess_reflect(self,rv,err)) { free(rv); free(rf); return nil; }
    strlcpy(_vep, vep, sizeof _vep); strlcpy(_fep, fep, sizeof _fep);
    BOOL ok = NO;
    do {
        _vs = fb ? n48_spv_module(n48_fb_vs_spv, sizeof n48_fb_vs_spv, "vertex", err) : n48_spv_module(vsd.bytes, vsd.length, "vertex", err); if (!_vs) break;
        _fs = fb ? n48_spv_module(n48_fb_fs_spv, sizeof n48_fb_fs_spv, "fragment", err) : n48_spv_module(fsp.bytes, fsp.length, "fragment", err); if (!_fs) break;
        ok = YES;
    } while (0);
    if (!ok) { free(rv); free(rf); return nil; }
    VkAttachmentDescription ads[9]; VkAttachmentReference refs[8]; uint32_t na = 0;
    {   // bundle 10: sample count, dynamic states, depth bias: n48pc_config (a colour-only single-sample pipeline gets exactly the old three dynamic states, one sample, no bias)
        const char *pcwhy = NULL;
        if (!n48pc_config(d.depthAttachmentPixelFormat != MTLPixelFormatInvalid, d.stencilAttachmentPixelFormat != MTLPixelFormatInvalid, (unsigned long)d.rasterSampleCount, d.alphaToCoverageEnabled ? 1 : 0, n48_ms_mask(), &_pc, &pcwhy)) {
            N48LOG("pipeline: rasterSampleCount %lu refused: %s (device mask 0x%x)", (unsigned long)d.rasterSampleCount, pcwhy, n48_ms_mask());
            if (err) *err = n48_err(44, [NSString stringWithFormat:@"rasterSampleCount %lu: %s", (unsigned long)d.rasterSampleCount, pcwhy]); free(rv); free(rf); return nil; }
    }
    for (NSUInteger i = 0; i < 8; i++) {
        MTLRenderPipelineColorAttachmentDescriptor *ca = d.colorAttachments[i];
        if (ca.pixelFormat == MTLPixelFormatInvalid) continue;
        const N48Fmt *f = n48_fmt(ca.pixelFormat);
        if (n48bc_bytes(ca.pixelFormat)) { if (err) *err=n48_err(159,@"BC render attachment formats are unsupported"); return nil; }
        if (!f) { N48LOG("pipeline: colour attachment %lu pixel format %lu has no Vulkan mapping in the format table", (unsigned long)i, (unsigned long)ca.pixelFormat);
                  if (err) *err = n48_err(43, [NSString stringWithFormat:@"unsupported colour attachment format %lu", (unsigned long)ca.pixelFormat]); free(rv); free(rf); return nil; }
        if ((f->flags & N48F_A8) && n48a8k_dev) f = &n48_fmt_a8k;   // The attachment is VK_FORMAT_A8_UNORM_KHR (the fragment's alpha is written)
        if (f->flags & N48F_A8) { N48LOG("pipeline: colour attachment %lu is A8Unorm: not supported (the fragment's alpha cannot be written into an R8 attachment)", (unsigned long)i);
                  if (err) *err = n48_err(43, @"unsupported colour attachment format 1 (A8Unorm render targets are not supported)"); free(rv); free(rf); return nil; }
        if (!n48_radv_open(err)) { free(rv); free(rf); return nil; }
        { VkFormatFeatureFlags ff = n48_fmt_feats(f), nd = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | (ca.isBlendingEnabled ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT : 0);
          if ((ff & nd) != nd) { N48LOG("pipeline: colour attachment %lu pixel format %lu (vk %d): RADV features 0x%x lack 0x%x", (unsigned long)i, (unsigned long)ca.pixelFormat, f->vk, ff, nd & ~ff);
              if (err) *err = n48_err(43, [NSString stringWithFormat:@"unsupported colour attachment format %lu (RADV lacks attachment%s support)", (unsigned long)ca.pixelFormat, ca.isBlendingEnabled ? "/blend" : ""]); free(rv); free(rf); return nil; } }
        N48LOG("pipeline: colour attachment %lu pixel format %lu (vk %d)", (unsigned long)i, (unsigned long)ca.pixelFormat, f->vk);
        ads[na] = (VkAttachmentDescription){ .format = f->vk, .samples = (VkSampleCountFlagBits)_pc.samples, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        refs[na] = (VkAttachmentReference){ na, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        VkColorComponentFlags wm = 0; MTLColorWriteMask m = ca.writeMask;
        if (m & MTLColorWriteMaskRed) wm |= VK_COLOR_COMPONENT_R_BIT; if (m & MTLColorWriteMaskGreen) wm |= VK_COLOR_COMPONENT_G_BIT;
        if (m & MTLColorWriteMaskBlue) wm |= VK_COLOR_COMPONENT_B_BIT; if (m & MTLColorWriteMaskAlpha) wm |= VK_COLOR_COMPONENT_A_BIT;
        wm = n48if_write_mask(fb, (f->flags & N48F_INT) != 0, wm);   // bundle 19: the float magenta fallback shader must not write into an integer attachment
        if (rf && !(rf->outmask & (1u << na))) { wm = 0; N48LOG("pipeline: fragment stage does not write output %u: attachment write mask forced to 0 (contents kept)", na); }
        _cba[na] = (VkPipelineColorBlendAttachmentState){ .colorWriteMask = wm };
        if (ca.isBlendingEnabled) {   // 11e: blending from the descriptor (enable, factors, ops, write mask)
            BOOL bad = NO;
            _cba[na].blendEnable = VK_TRUE;
            _cba[na].srcColorBlendFactor = n48_bf(ca.sourceRGBBlendFactor, &bad); _cba[na].dstColorBlendFactor = n48_bf(ca.destinationRGBBlendFactor, &bad);
            _cba[na].srcAlphaBlendFactor = n48_bf(ca.sourceAlphaBlendFactor, &bad); _cba[na].dstAlphaBlendFactor = n48_bf(ca.destinationAlphaBlendFactor, &bad);
            _cba[na].colorBlendOp = n48_bo(ca.rgbBlendOperation, &bad); _cba[na].alphaBlendOp = n48_bo(ca.alphaBlendOperation, &bad);
            if (bad) { if (err) *err = n48_err(56, N48R.dualSrc ? @"blend factor/operation not supported" : @"blend factor/operation not supported (dual-source Source1* factors: the device has no dualSrcBlend)"); free(rv); free(rf); return nil; }
            N48LOG("pipeline: attachment %lu blending rgb %lu/%lu/%lu alpha %lu/%lu/%lu writeMask 0x%lx", (unsigned long)i, (unsigned long)ca.rgbBlendOperation,
                   (unsigned long)ca.sourceRGBBlendFactor, (unsigned long)ca.destinationRGBBlendFactor, (unsigned long)ca.alphaBlendOperation,
                   (unsigned long)ca.sourceAlphaBlendFactor, (unsigned long)ca.destinationAlphaBlendFactor, (unsigned long)m);
        }
        na++;
    }
    _na = na;
    // bundle 10: the depth / stencil attachment.  One Vulkan attachment: the descriptor's depth format and stencil format are the same format (a combined one) or only one of them is set.
    uint32_t nd = 0; VkAttachmentReference dref = { 0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    _dpf = d.depthAttachmentPixelFormat; _spf = d.stencilAttachmentPixelFormat; _dsVk = VK_FORMAT_UNDEFINED; _dsAsp = 0;
    if (_dpf != MTLPixelFormatInvalid || _spf != MTLPixelFormatInvalid) {
        MTLPixelFormat dsp = _dpf != MTLPixelFormatInvalid ? _dpf : _spf; n48dp_fmt_t df; const char *dwhy = NULL;
        if (_dpf != MTLPixelFormatInvalid && _spf != MTLPixelFormatInvalid && _dpf != _spf) dwhy = "separate depth and stencil attachment formats are not supported (use one combined format such as Depth32Float_Stencil8)";
        else if (!n48dp_fmt((unsigned long)dsp, &df)) dwhy = df.why;
        else if (_dpf != MTLPixelFormatInvalid && !(df.aspects & N48DP_ASP_DEPTH)) dwhy = "depthAttachmentPixelFormat is a stencil-only format";
        else if (_spf != MTLPixelFormatInvalid && !(df.aspects & N48DP_ASP_STENCIL)) dwhy = "stencilAttachmentPixelFormat has no stencil aspect";
        const N48Fmt *dsf = dwhy ? NULL : n48_fmt_ds(dsp);
        if (!dwhy && !dsf) dwhy = "no Vulkan mapping";
        if (!dwhy && !(n48_fmt_feats(dsf) & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) dwhy = "the device lacks depth/stencil attachment support for this format";
        if (dwhy) { N48LOG("pipeline: depth/stencil attachment (depth pf %lu stencil pf %lu): %s", (unsigned long)_dpf, (unsigned long)_spf, dwhy);
                    if (err) *err = n48_err(44, [NSString stringWithFormat:@"unsupported depth/stencil attachment (depth pf %lu, stencil pf %lu): %s", (unsigned long)_dpf, (unsigned long)_spf, dwhy]); free(rv); free(rf); return nil; }
        _dsVk = dsf->vk; _dsAsp = df.aspects; nd = 1; dref.attachment = na;
        ads[na] = (VkAttachmentDescription){ .format = dsf->vk, .samples = (VkSampleCountFlagBits)_pc.samples,
            .loadOp = (df.aspects & N48DP_ASP_DEPTH) ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = (df.aspects & N48DP_ASP_DEPTH) ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .stencilLoadOp = (df.aspects & N48DP_ASP_STENCIL) ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = (df.aspects & N48DP_ASP_STENCIL) ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
        N48LOG("pipeline: depth/stencil attachment pixel format %lu (vk %d, aspects 0x%x), %u sample(s)", (unsigned long)dsp, dsf->vk, df.aspects, _pc.samples);
    }
    // 11e-2: a fragment stage with input attachments (ColorInput, binding 192+n, InputAttachmentIndex n) gets the "fetch" render-pass shape:
    // every colour attachment is also an input attachment (same index), layouts GENERAL; the encoder switches to a compatible pass.
    for (int b = 192; rf && b < 200; b++) if (rf->bind[1][b].used && rf->bind[1][b].type == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT) { _fetch = YES; _fetchMax = (uint32_t)(b - 192); }
    if (_fetch && _fetchMax >= na) { if (err) *err = n48_err(59, [NSString stringWithFormat:@"fragment reads [[color(%u)]] but the pipeline has %u colour attachment(s)", _fetchMax, na]); free(rv); free(rf); return nil; }
    if (_fetch && _pc.samples > 1) { if (err) *err = n48_err(59, @"framebuffer fetch ([[color(n)]]) on a multisample pipeline is not supported"); free(rv); free(rf); return nil; }
    VkResult r;
    if (_fetch) {
        for (uint32_t i = 0; i < na; i++) ads[i].initialLayout = ads[i].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
        _rp = n48_mk_rp(ads, na, nd, YES);
        if (!_rp) { if (err) *err = n48_err(45, @"vkCreateRenderPass (framebuffer fetch)"); free(rv); free(rf); return nil; }
    } else {
    VkSubpassDescription sp = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = na, .pColorAttachments = refs, .pDepthStencilAttachment = nd ? &dref : NULL };
    VkRenderPassCreateInfo rpc = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = na + nd, .pAttachments = ads, .subpassCount = 1, .pSubpasses = &sp };
    r = vkCreateRenderPass(N48R.dev, &rpc, NULL, &_rp);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(45, [NSString stringWithFormat:@"vkCreateRenderPass = %d", r]); free(rv); free(rf); return nil; }
    }
    // Layouts: vertex = set 0, fragment = set 1 (both always exist, possibly empty) + push constants when a stage declares a block.
    NSError *le = nil;
    if (!n48_stage_dsl(rv, 0, dev, n48_tess_flags(self), mv_, &_dsl[0], &_pbV, &_npbV, _owned, &le) ||
        !n48_stage_dsl(rf, 1, dev, VK_SHADER_STAGE_FRAGMENT_BIT, mf_, &_dsl[1], &_pbF, &_npbF, _owned, &le)) {
        if (err) *err = le; free(rv); free(rf); return nil; }
    if (atomic_load_explicit(&n48gl_live, memory_order_relaxed)) objc_setAssociatedObject(self, &n48glrefl_key, @[mv_ ?: @{}, mf_ ?: @{}], OBJC_ASSOCIATION_RETAIN_NONATOMIC);   // GL processes only
    if (atomic_load_explicit(&n48gl_live, memory_order_relaxed) && n48glrefl_is_gl(d.vertexFunction)) objc_setAssociatedObject(self, &n48glclip_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    _gl92 = atomic_load_explicit(&n48gl_live, memory_order_relaxed) && n48glrefl_is_gl(d.vertexFunction);
    if (_gl92) {
        _gl92LogicOn = n48gl94_bool(d, @"isLogicOperationEnabled") && n48gl92_features.logicOp;
        _gl92Logic = n48gl92_uint(d, @"logicOperation") & 15;
        _gl92WriteOff = n48gl94_bool(d, @"isDepthStencilWriteDisabled") != 0;
        SEL coverage = NSSelectorFromString(@"sampleCoverage");
        float cv = [d respondsToSelector:coverage] ? ((float (*)(id,SEL))objc_msgSend)(d,coverage) : 1.0f;
        uint32_t mask = [d respondsToSelector:NSSelectorFromString(@"sampleMask")] ? (uint32_t)n48gl92_uint(d,@"sampleMask") : UINT32_MAX;
        _gl92Mask = n48gl92_sample_mask(_pc.samples, cv, n48gl94_bool(d,@"sampleCoverageInvert"), mask);
        _gl92AlphaOne = d.alphaToOneEnabled && n48gl92_features.alphaToOne;
        if (d.alphaToOneEnabled && !n48gl92_features.alphaToOne) N48_ONCE("GL alpha-to-one unavailable on this device");
        if (n48gl92_uint(d,@"twoSideEnabled")) N48_ONCE("GL two-sided lighting: front/back color selection requires shader lowering");
        if (!n48gl92_features.logicOp && n48gl94_bool(d, @"isLogicOperationEnabled")) N48_ONCE("GL logic operations unavailable on this device");
    }
    uint32_t pcs = 0; VkShaderStageFlags pcf = 0;
    if (rv && rv->pc_size) { pcs = rv->pc_size; pcf |= VK_SHADER_STAGE_VERTEX_BIT; }
    if (rf && rf->pc_size) { if (rf->pc_size > pcs) pcs = rf->pc_size; pcf |= VK_SHADER_STAGE_FRAGMENT_BIT; }
    if (n48_tess_flags(self) != VK_SHADER_STAGE_VERTEX_BIT && pcs) { if (err) *err=n48_err(N48T_ERROR,@"Metal 67: patch pipeline push constants unsupported"); free(rv); free(rf); return nil; }
    if (pcs > 256) { if (err) *err = n48_err(48, [NSString stringWithFormat:@"push constant block %u B > 256", pcs]); free(rv); free(rf); return nil; }
    if (!n48_is_ws()) _m59PushSize=pcs;
    VkPushConstantRange pcr = { pcf, 0, pcs };
    VkPipelineLayoutCreateInfo plc = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2, .pSetLayouts = _dsl,
        .pushConstantRangeCount = pcs ? 1 : 0, .pPushConstantRanges = &pcr };
    // Metal 52 BEGIN rpso_layout: step E. A stage that reads the heap gets it as set 2 of the layout (sets 0 and 1 stay the stages' own).
    VkDescriptorSetLayout sl3_[3] = { _dsl[0], _dsl[1], VK_NULL_HANDLE };
    if (n48_m3_heap_stage(rv, 0, dev, NULL) == 1 || n48_m3_heap_stage(rf, 1, dev, NULL) == 1) {
        if (!n48_m3_heap_limits(rv, rf, err)) { free(rv); free(rf); return nil; }
        if (!n48_m3_heap_ensure(dev)) { if (err) *err = n48_err(49, @"a stage reads textures / samplers from argument buffers but the resource heap is unavailable on this device"); free(rv); free(rf); return nil; }
        sl3_[2] = N48M3H.layout; plc.setLayoutCount = 3; plc.pSetLayouts = sl3_; _m3Heap = YES;
    }
    // Metal 52 END rpso_layout
    r = vkCreatePipelineLayout(N48R.dev, &plc, NULL, &_pl);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(46, [NSString stringWithFormat:@"vkCreatePipelineLayout = %d", r]); free(rv); free(rf); return nil; }
    // Vertex input: for every SPIR-V input Location, the descriptor's attribute of that index (format, offset, bufferIndex) and its
    // buffer layout (stride, step function). A Location without a descriptor attribute reads binding 31 (stride 0, a null buffer).
    MTLVertexDescriptor *vd = d.vertexDescriptor; BOOL dummy = NO;
    // LoL black scene. At draw time the game re-creates pipelines whose vertex function has [[stage_in]] inputs
    // WITHOUT a vertex descriptor (newRenderPipelineStateWithDescriptor:error:), after creating the same vertex function with a full descriptor
    // during loading. Those inputs were fed zeros = every vertex at the origin = nothing drawn. Remember the last complete descriptor per vertex
    // function (bitcode sha) and use it when a later pipeline of the same function has none. Kill: /private/tmp/n48m-novd282 (old behaviour).
    // Key by (vertex, fragment) function pair first (LoL builds up to ~200 pipelines per vertex function during loading; "last per
    // vertex function" picked a wrong layout = tangled geometry), vertex function second; log how many distinct layouts each vertex function had.
    if (rv && rv->nva > 0 && access("/private/tmp/n48m-novd282", F_OK) != 0) {
        BOOL complete = vd != nil;
        for (int i = 0; complete && i < rv->nva; i++) { MTLVertexAttributeDescriptor *a = vd.attributes[rv->va[i].location]; if (!a || a.format == MTLVertexFormatInvalid) complete = NO; }
        BOOL none = YES;
        for (int i = 0; vd && none && i < rv->nva; i++) { MTLVertexAttributeDescriptor *a = vd.attributes[rv->va[i].location]; if (a && a.format != MTLVertexFormatInvalid) none = NO; }
        NSString *vsha = n48_fn_sha(d.vertexFunction), *fsha = d.fragmentFunction ? n48_fn_sha(d.fragmentFunction) : @"-";
        static NSMutableDictionary<NSString *, MTLVertexDescriptor *> *vd282, *vdpair283; static NSMutableDictionary<NSString *, NSMutableSet<NSString *> *> *sig283;
        static NSLock *lk282; static dispatch_once_t o282;
        dispatch_once(&o282, ^{ vd282 = [NSMutableDictionary dictionary]; vdpair283 = [NSMutableDictionary dictionary]; sig283 = [NSMutableDictionary dictionary]; lk282 = [NSLock new]; });
        NSString *(^sigOf)(MTLVertexDescriptor *) = ^NSString *(MTLVertexDescriptor *x) {
            NSMutableString *g = [NSMutableString string]; uint32_t used = 0;
            for (int i = 0; i < rv->nva; i++) { MTLVertexAttributeDescriptor *a = x.attributes[rv->va[i].location];
                [g appendFormat:@"L%u:f%lu/b%lu/o%lu ", rv->va[i].location, (unsigned long)a.format, (unsigned long)a.bufferIndex, (unsigned long)a.offset]; if (a.bufferIndex < 31) used |= 1u << a.bufferIndex; }
            for (int q = 0; q < 31; q++) if (used & (1u << q)) [g appendFormat:@"B%d:s%lu/f%lu/r%lu ", q, (unsigned long)x.layouts[q].stride, (unsigned long)x.layouts[q].stepFunction, (unsigned long)x.layouts[q].stepRate];
            return g; };
        NSString *pk = vsha && fsha ? [vsha stringByAppendingFormat:@"|%@", fsha] : nil;
        if (vsha && complete) {
            MTLVertexDescriptor *c = [vd copy]; NSString *g = sigOf(vd);
            [lk282 lock];
            if (vd282.count < 8192) vd282[vsha] = c;
            if (pk && vdpair283.count < 16384) vdpair283[pk] = c;
            NSMutableSet *ss = sig283[vsha]; if (!ss && sig283.count < 8192) { ss = [NSMutableSet set]; sig283[vsha] = ss; } if (ss.count < 64) [ss addObject:g];
            [lk282 unlock];
        } else if (vsha && none) {   // only a pipeline with NO attribute at all borrows: a partial descriptor is the application's own choice
            [lk282 lock]; MTLVertexDescriptor *b = pk ? vdpair283[pk] : nil; const char *how = "pair"; if (!b) { b = vd282[vsha]; how = "vertex"; }
            NSSet *ss = [sig283[vsha] copy]; [lk282 unlock];
            static _Atomic int told282; const int nt = atomic_fetch_add(&told282, 1);
            if (nt < 60) {
                NSMutableString *all = [NSMutableString string]; for (NSString *x in ss) [all appendFormat:@"{%@} ", x];
                N48LOG("Metal 283: %s (%d inputs) no vertex descriptor (desc vd %s %s): %s; borrowed by %s: {%s}; this vertex fn had %lu layout(s): %s",
                       d.vertexFunction.name.UTF8String ?: "?", rv->nva, vd ? "set-empty" : "nil", vd ? object_getClassName(vd) : "-", b ? "BORROW" : "nothing to borrow", b ? how : "-",
                       b ? sigOf(b).UTF8String : "", (unsigned long)ss.count, all.UTF8String);
            }
            if (b) { vd = b; _b284 = YES; }
        }
    }
    for (int i = 0; rv && i < rv->nva; i++) {
        uint32_t loc = rv->va[i].location;
        MTLVertexAttributeDescriptor *a = vd ? vd.attributes[loc] : nil;
        if (a && a.format != MTLVertexFormatInvalid) {
            VkFormat vf = n48_vkvfmt(a.format); NSUInteger bi = a.bufferIndex;
            if (n48_vk_is_float(rv->va[i].format)) {   // Integer data into a float input = Metal's conversion (SCALED)
                const VkFormat sf = n48_vk_scaled233(vf);
                if (sf != vf) { static _Atomic int told233v; if (atomic_fetch_add(&told233v, 1) < 4) N48LOG("Metal 233: vertex attribute %u: integer format %d into a float input -> scaled format %d", loc, vf, sf); vf = sf; }
            }
            if (vf == VK_FORMAT_UNDEFINED || bi >= 31 || a.offset > 2047) {
                if (err) *err = n48_err(57, [NSString stringWithFormat:@"vertex attribute %u: format %lu / bufferIndex %lu / offset %lu not supported", loc, (unsigned long)a.format, (unsigned long)bi, (unsigned long)a.offset]);
                free(rv); free(rf); return nil; }
            MTLVertexBufferLayoutDescriptor *l = vd.layouts[bi]; VkVertexInputRate rate = VK_VERTEX_INPUT_RATE_VERTEX; uint32_t stride = (uint32_t)l.stride;
            if (l.stride == (NSUInteger)-1 || l.stride > 2048 || (l.stepFunction != MTLVertexStepFunctionConstant && l.stepFunction != MTLVertexStepFunctionPerVertex && l.stepFunction != MTLVertexStepFunctionPerInstance) ||
                (l.stepFunction == MTLVertexStepFunctionPerInstance && l.stepRate != 1)) {
                if (err) { *err = n48_err(58, [NSString stringWithFormat:@"vertex buffer layout %lu: stride %lu step function %lu rate %lu not supported (dynamic stride / step rate > 1 / patch)", (unsigned long)bi,
                                             (unsigned long)l.stride, (unsigned long)l.stepFunction, (unsigned long)l.stepRate]); }
                free(rv); free(rf); return nil; }
            if (l.stepFunction == MTLVertexStepFunctionConstant) stride = 0;
            else if (l.stepFunction == MTLVertexStepFunctionPerInstance) rate = VK_VERTEX_INPUT_RATE_INSTANCE;
            uint32_t k = 0; for (; k < _nvib; k++) if (_vib[k].binding == (uint32_t)bi) break;
            if (k == _nvib) { _vib[_nvib++] = (VkVertexInputBindingDescription){ (uint32_t)bi, stride, rate }; _need[_nneed++] = (uint32_t)bi; }
            _via[_nvia++] = (VkVertexInputAttributeDescription){ loc, (uint32_t)bi, vf, (uint32_t)a.offset };
        } else {
            N48LOG("pipeline: WARN shader input location %u has no vertex-descriptor attribute: reads a zero-stride null binding", loc);
            // (diagnostic only) LoL black scene. What the descriptor really holds when a shader input has no attribute.
            if (!dummy) {
                static _Atomic int told281; const int n281 = atomic_fetch_add(&told281, 1);
                if (n281 < 40) {
                    char s281[768]; int o281 = 0;
                    o281 += snprintf(s281 + o281, sizeof s281 - o281, "vd=%s(%s) vfn=%s", vd ? "set" : "nil", vd ? object_getClassName(vd) : "-", d.vertexFunction.name.UTF8String ?: "?");
                    for (int q = 0; vd && q < 31 && o281 < (int)sizeof s281 - 64; q++) {
                        MTLVertexAttributeDescriptor *aq = vd.attributes[q];
                        if (aq && aq.format != MTLVertexFormatInvalid) o281 += snprintf(s281 + o281, sizeof s281 - o281, " a%d=f%lu/b%lu/o%lu", q, (unsigned long)aq.format, (unsigned long)aq.bufferIndex, (unsigned long)aq.offset);
                    }
                    for (int q = 0; vd && q < 31 && o281 < (int)sizeof s281 - 64; q++) {
                        MTLVertexBufferLayoutDescriptor *lq = vd.layouts[q];
                        if (lq && lq.stride) o281 += snprintf(s281 + o281, sizeof s281 - o281, " l%d=s%lu/f%lu/r%lu", q, (unsigned long)lq.stride, (unsigned long)lq.stepFunction, (unsigned long)lq.stepRate);
                    }
                    o281 += snprintf(s281 + o281, sizeof s281 - o281, " inputs:");
                    for (int q = 0; q < rv->nva && o281 < (int)sizeof s281 - 24; q++) o281 += snprintf(s281 + o281, sizeof s281 - o281, " %u/vk%d", rv->va[q].location, rv->va[q].format);
                    N48LOG("Metal 281: missing vertex attribute: %s", s281);
                }
            }
            if (!dummy) { _vib[_nvib++] = (VkVertexInputBindingDescription){ 31, 0, VK_VERTEX_INPUT_RATE_VERTEX }; _need[_nneed++] = 31; dummy = YES; }
            _via[_nvia++] = (VkVertexInputAttributeDescription){ loc, 31, rv->va[i].format, 0 };
        }
    }
    free(rv); free(rf);
    uint32_t dk0 = [self n48DSKey:NULL];   // bundle 10: 0 for a colour-only pipeline (the key below is then exactly the old one)
    NSError *ve = nil; VkPipeline p0 = [self n48Build:VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST cull:VK_CULL_MODE_NONE front:VK_FRONT_FACE_CLOCKWISE ds:dk0 error:&ve];
    if (!p0) { if (err) *err = ve; return nil; }
    _variants[@((uint64_t)VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST | ((uint64_t)VK_CULL_MODE_NONE << 8) | ((uint64_t)VK_FRONT_FACE_CLOCKWISE << 16) | ((uint64_t)dk0 << 24))] = [NSValue valueWithPointer:(void *)p0];
    N48LOG("N48RenderPipelineState %p: pipeline %p (%u colour attachment(s), set0 %u / set1 %u bindings, %u vertex input(s), %u vertex binding(s)%s%s)", (__bridge void *)self, (void *)p0, na,
           _npbV, _npbF, _nvia, _nvib, fb ? ", FALLBACK magenta" : "", _fetch ? ", FRAMEBUFFER FETCH (input attachments)" : "");
    if (fb) {   // hot-swap: remember how to rebuild (descriptor copy: the client may reuse its own) and watch for the .spv files
        NSString *sv = n48_fn_sha(d.vertexFunction), *sf = n48_fn_sha(d.fragmentFunction);
        if (sv && sf) {
            _hsDesc = [d copy];
            n48hs_register(self, @[ sv, sf ], NO, [NSString stringWithFormat:@"%@ / %@", vname, fname], ^BOOL(id o) { return [(N48RenderPipelineState *)o n48HotRebuild]; });
        }
    }
    // Metal 51 BEGIN render_pipeline_capture: opt-in metadata only; legacy GPU creation is unchanged.
    if (n48_m4_status() == N48M4_ENABLED) n48_m4_note_render_pipeline(self, d);
    // Metal 51 END render_pipeline_capture
    if (d.maxVertexAmplificationCount > 1 && n48amp263_on() && !n48_is_ws()) objc_setAssociatedObject(self, &n48amp263_key, [d copy], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return self;
}
- (uint32_t)n48DSKey:(const void *)dsinfo {
    N48DSInfo di = dsinfo ? *(const N48DSInfo *)dsinfo : n48_dsinfo_default();
    return n48ds_key(_dpf != MTLPixelFormatInvalid, _spf != MTLPixelFormatInvalid, di.cmp, di.write, &di.f, &di.b);
}
- (BOOL)n48GL92 { return _gl92; }
- (BOOL)n48HasDS { return _dsVk != VK_FORMAT_UNDEFINED; }
- (BOOL)n48HasDepth { return _dpf != MTLPixelFormatInvalid; }
- (BOOL)n48HasStencil { return _spf != MTLPixelFormatInvalid; }
- (VkFormat)n48DSVk { return _dsVk; }
- (unsigned)n48SampleCount { return _pc.samples; }
- (VkPipeline)n48Build:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front ds:(uint32_t)dk error:(NSError **)err {
    VkPipelineShaderStageCreateInfo st[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = _vs, .pName = _vep },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = _fs, .pName = _fep } };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = _nvib, .pVertexBindingDescriptions = _vib, .vertexAttributeDescriptionCount = _nvia, .pVertexAttributeDescriptions = _via };
    BOOL strip = topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;   // Metal restarts indexed strips at the max index value
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = topo, .primitiveRestartEnable = strip };
    VkPipelineViewportStateCreateInfo vps = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineViewportDepthClipControlCreateInfoEXT glClip = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT, .negativeOneToOne = VK_TRUE };
    if (n48gl_clipctl && atomic_load_explicit(&n48gl_live, memory_order_relaxed) && objc_getAssociatedObject(self, &n48glclip_key)) vps.pNext = &glClip;   // A GL pipeline (z in [-w, w])
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = cull, .frontFace = front, .lineWidth = 1.0f, .depthBiasEnable = _pc.depthBias ? VK_TRUE : VK_FALSE };   // bundle 10: the bias VALUES are dynamic (setDepthBias:), on for depth pipelines only
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = (VkSampleCountFlagBits)_pc.samples, .alphaToCoverageEnable = _pc.alphaToCoverage ? VK_TRUE : VK_FALSE };
    VkSampleLocationEXT spl[16]; VkPipelineSampleLocationsStateCreateInfoEXT spi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SAMPLE_LOCATIONS_STATE_CREATE_INFO_EXT };
    if (n48sp_buildn && n48sp_buildn == _pc.samples && n48sp_buildn <= 8) {   // The pass's programmable sample positions, static in this variant
        for (uint32_t i = 0; i < n48sp_buildn; i++) { spl[i].x = (float)((n48sp_build >> (8 * i)) & 15u) / 16.0f; spl[i].y = (float)((n48sp_build >> (8 * i + 4)) & 15u) / 16.0f; }
        spi.sampleLocationsEnable = VK_TRUE;
        spi.sampleLocationsInfo = (VkSampleLocationsInfoEXT){ .sType = VK_STRUCTURE_TYPE_SAMPLE_LOCATIONS_INFO_EXT, .sampleLocationsPerPixel = (VkSampleCountFlagBits)n48sp_buildn,
            .sampleLocationGridSize = { 1, 1 }, .sampleLocationsCount = n48sp_buildn, .pSampleLocations = spl };
        spi.pNext = ms.pNext; ms.pNext = &spi;
    }
    n48ds_vk_t dv; n48ds_decode(dk, &dv);
    VkPipelineDepthStencilStateCreateInfo dss = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = dv.depthTest ? VK_TRUE : VK_FALSE, .depthWriteEnable = dv.depthWrite ? VK_TRUE : VK_FALSE, .depthCompareOp = (VkCompareOp)dv.depthCompareOp, .stencilTestEnable = dv.stencilTest ? VK_TRUE : VK_FALSE,
        .front = { (VkStencilOp)dv.front.failOp, (VkStencilOp)dv.front.passOp, (VkStencilOp)dv.front.depthFailOp, (VkCompareOp)dv.front.compareOp, 0, 0, 0 },
        .back = { (VkStencilOp)dv.back.failOp, (VkStencilOp)dv.back.passOp, (VkStencilOp)dv.back.depthFailOp, (VkCompareOp)dv.back.compareOp, 0, 0, 0 } };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = _na, .pAttachments = _cba };
    VkDynamicState dyn[9]; for (unsigned i = 0; i < _pc.ndyn && i < 8; i++) dyn[i] = (VkDynamicState)_pc.dyn[i];   // bundle 10: viewport, scissor, blend constants (+ stencil masks / reference and depth bias for a depth/stencil pipeline)
    VkPipelineDynamicStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = _pc.ndyn, .pDynamicStates = dyn };
    #include "n48_gl92_pipeline.inc"
    if (!_gl92 && (cull & ~3u)) {   // A plain Metal pipeline drawn with fill mode Lines and / or depth clip mode Clamp (the encoder's _m145Raster)
        rs.cullMode = cull & 3; rs.polygonMode = (VkPolygonMode)n48gl92_polygon(cull); rs.depthClampEnable = (cull & N48GL_CLAMP) != 0;
    }
    VkGraphicsPipelineCreateInfo gpc = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st, .pVertexInputState = &vi,
        .pInputAssemblyState = &ia, .pViewportState = &vps, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = _pc.hasDS ? &dss : NULL, .pColorBlendState = &cb,
        .pDynamicState = &ds, .layout = _pl, .renderPass = _rp };
    VkPipelineShaderStageCreateInfo ts[4]; VkPipelineTessellationStateCreateInfo tess;
    if (n48_tess_graphics(self,&gpc,ts,&tess)) ia.topology=VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
    VkPipeline p = VK_NULL_HANDLE; uint64_t t_ = n48_now(); VkResult r = vkCreateGraphicsPipelines(N48R.dev, N48R.pc, 1, &gpc, NULL, &p); n48t_add(&T1.gfx, n48_now() - t_); atomic_fetch_add(&n48_pipes_new, 1);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(47, [NSString stringWithFormat:@"vkCreateGraphicsPipelines = %d", r]); return VK_NULL_HANDLE; }
    return p;
}
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front { return [self pipelineForTopology:topo cull:cull front:front ds:[self n48DSKey:NULL]]; }
// A variant for a pass with programmable sample positions (sp = 8 bits per sample: x low nibble, y high nibble, in 1/16 pixel).
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front ds:(uint32_t)dk sp:(uint64_t)sp n:(uint32_t)n {
    if (!n) return [self pipelineForTopology:topo cull:cull front:front ds:dk];
    NSArray *k = @[ @((uint64_t)topo | ((uint64_t)cull << 8) | ((uint64_t)front << 16) | ((uint64_t)dk << 24)), @(sp), @(n) ];
    [_lock lock];
    NSValue *v = _variants[k];
    if (!v) {
        NSError *e = nil; n48sp_build = sp; n48sp_buildn = n;
        VkPipeline p = [self n48Build:topo cull:cull front:front ds:dk error:&e];
        n48sp_build = 0; n48sp_buildn = 0;
        if (!p) N48LOG("Metal 257: pipeline variant with %u sample positions failed: %s", n, e.localizedDescription.UTF8String);
        else { v = [NSValue valueWithPointer:(void *)p]; _variants[k] = v; N48LOG("Metal 257: pipeline variant topology %d with %u programmable sample positions 0x%016llx", topo, n, (unsigned long long)sp); }
    }
    [_lock unlock];
    return v ? (VkPipeline)v.pointerValue : VK_NULL_HANDLE;
}
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front ds:(uint32_t)dk {
    NSNumber *k = @((uint64_t)topo | ((uint64_t)cull << 8) | ((uint64_t)front << 16) | ((uint64_t)dk << 24));
    [_lock lock];
    NSValue *v = _variants[k];
    if (!v) {
        NSError *e = nil; VkPipeline p = [self n48Build:topo cull:cull front:front ds:dk error:&e];
        if (!p) N48LOG("pipeline variant (topology %d cull %d front %d) failed: %s", topo, cull, front, e.localizedDescription.UTF8String);
        else { v = [NSValue valueWithPointer:(void *)p]; _variants[k] = v; N48LOG("pipeline variant topology %d cull %d front %d created", topo, cull, front); }
    }
    [_lock unlock];
    return v ? (VkPipeline)v.pointerValue : VK_NULL_HANDLE;
}
- (void)dealloc {
    if (!n48_is_ws()) {   // (n48_psodiag.h) who releases render pipelines
        static _Atomic uint64_t d193; const uint64_t k = atomic_fetch_add(&d193, 1);
        if (n48pd_take(k, 48, 256)) { char f[820]; n48pd_frames(f, sizeof f, 1, 7);
            N48LOG("Metal 193 PSO-DIAG dealloc #%llu N48RenderPipelineState %p label '%s'; callers: %s", (unsigned long long)k, (__bridge void *)self, _lbl ? _lbl.UTF8String : "", f); }
    }
    if (N48R.ok) {
        for (NSValue *v in _variants.allValues) vkDestroyPipeline(N48R.dev, (VkPipeline)v.pointerValue, NULL);
        if (_pl) vkDestroyPipelineLayout(N48R.dev, _pl, NULL);
        for (int i = 0; i < 2; i++) if (_dsl[i]) vkDestroyDescriptorSetLayout(N48R.dev, _dsl[i], NULL);
        for (NSValue *v in _owned) vkDestroySampler(N48R.dev, (VkSampler)v.pointerValue, NULL);
        if (_rp) vkDestroyRenderPass(N48R.dev, _rp, NULL);
        if (_vs) vkDestroyShaderModule(N48R.dev, _vs, NULL);
        if (_fs) vkDestroyShaderModule(N48R.dev, _fs, NULL);
    }
    free(_pbV); free(_pbF);
    uintptr_t rp = n48hs_load(&_realp); if (rp) CFRelease((CFTypeRef)rp);   // the published real object
}
- (const char *)n48fdFrag { return _fnm; }   // Metal 148 (frame dump); Metal 149: the Metal function's name (the SPIR-V entry point is always "main")
N48_DNR(N48RenderPipelineState)
- (VkPipeline)vkPipeline { return [self pipelineForTopology:VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST cull:VK_CULL_MODE_NONE front:VK_FRONT_FACE_CLOCKWISE]; }
- (VkPipelineLayout)layout { return _pl; }
- (VkDescriptorSetLayout)dsl:(int)i { return _dsl[i]; }
- (BOOL)fetch { return _fetch; } - (uint32_t)fetchMax { return _fetchMax; }
- (BOOL)n48Amp263Fallback { return _fallback; }
- (const N48PB *)pbV { return _pbV; } - (uint32_t)npbV { return _npbV; } - (const N48PB *)pbF { return _pbF; } - (uint32_t)npbF { return _npbF; }
// Metal 52 BEGIN rpso_impl: step E
- (BOOL)n48Heap { return _m3Heap; }
// Metal 52 END rpso_impl
- (const uint32_t *)needBindings { return _need; } - (uint32_t)nNeed { return _nneed; } - (BOOL)n48Borrowed284 { return _b284; }
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)maxTotalThreadsPerThreadgroup { return 0; }
- (NSUInteger)threadgroupSizeMatchesTileSize { return 0; }
- (NSUInteger)imageblockSampleLength { return 0; }
- (BOOL)supportIndirectCommandBuffers { return n48m77_icb_pipeline(1,_fallback); }
@end
id n48eb_object(const N48StageState *st, const N48PB *p, uint32_t element) {
    return st->embedded[@(p->binding)][element];
}

// Fallbacks for slots a shader reads but the client never bound. Metal reads zeros / a black texel there; a garbage descriptor could
// fault the GPU, so a zero-filled buffer, a 1x1 texel and a default sampler stand in (each use is logged as a WARN).
N48Buffer *n48_dummy_buffer(id dev) {
    static N48Buffer *b;
    @synchronized ([Navi48Device class]) {
        if (!b) { NSError *e = nil; b = [[N48Buffer alloc] initWithDevice:dev length:65536 options:MTLResourceStorageModeShared error:&e];
                  if (b) memset([b contents], 0, 65536); else N48LOG("dummy buffer failed: %s", e.localizedDescription.UTF8String); }
    }
    return b;
}
// 16 MiB of zeros for a borrowed vertex layout whose buffer the application did not bind (strided reads stay in range for
// up to 1M vertices at 16 bytes).
N48Buffer *n48_zero284(id dev) {
    static N48Buffer *b; static dispatch_once_t o;
    dispatch_once(&o, ^{ b = (N48Buffer *)[dev newBufferWithLength:16u << 20 options:MTLResourceStorageModeShared]; if (b) memset([b contents], 0, 16u << 20); else N48LOG("Metal 284: zero buffer failed"); });
    return b;
}
N48Texture *n48_dummy_texture(id dev) {
    static N48Texture *t;
    @synchronized ([Navi48Device class]) {
        if (!t) {
            MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:1 height:1 mipmapped:NO];
            td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
            NSError *e = nil; t = [[N48Texture alloc] initWithDevice:dev descriptor:td error:&e];
            if (t) { uint32_t z = 0; [t replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&z bytesPerRow:4]; }
            else N48LOG("dummy texture failed: %s", e.localizedDescription.UTF8String);
        }
    }
    return t;
}
N48SamplerState *n48_dummy_sampler(id dev) {
    static N48SamplerState *s;
    @synchronized ([Navi48Device class]) {
        if (!s) { NSError *e = nil; s = [[N48SamplerState alloc] initWithDevice:dev descriptor:[MTLSamplerDescriptor new] error:&e];
                  if (!s) N48LOG("dummy sampler failed: %s", e.localizedDescription.UTF8String); }
    }
    return s;
}
// Metal 52 BEGIN heap_impl: M58 adds a third array when supported. Every slot has a descriptor.
// Dummy storage writes are NOT guaranteed discarded, nor is the dummy compatible with arbitrary shader image shapes/types.
// Accessing an unsuitable, null or stale storage handle is invalid application usage.
// Update-after-bind: a slot may be written while command buffers that bound the set are pending.
BOOL n48_m3_heap_ensure(id dev) {
    pthread_mutex_lock(&N48M3H.mu);
    if (N48M3H.state == 0) {
        N48M3H.state = -1;
        const struct n48m3_features *e = &N48R.m3.enable;
        static N48Texture *dt; static N48SamplerState *ds;   // kept for the life of the process: every unused slot points at them
        dt = n48_dummy_texture(dev); ds = n48_dummy_sampler(dev);
        if (n48_m3_status() != N48M3_ENABLED || !N48R.m3.bindless || !e->descriptorBindingSampledImageUpdateAfterBind || !dt || !ds || ![dt vkView] || ![ds vkSampler]) {
            N48LOG("Metal 3 heap: unavailable (switch %d, bindless %u, update-after-bind %u, dummies %d/%d)", n48_m3_status() == N48M3_ENABLED, N48R.m3.bindless,
                   e->descriptorBindingSampledImageUpdateAfterBind, dt != nil, ds != nil);
        } else {
            const VkPhysicalDeviceDescriptorIndexingProperties *lim = &N48R.m3Limits;
            N48M3H.storageReason = n48m3h_storage_reason(e->shaderStorageImageArrayNonUniformIndexing, e->descriptorBindingStorageImageUpdateAfterBind,
                N48R.m3ReadFormatless, N48R.m3WriteFormatless, N48R.m3VertexStores, N48R.m3FragmentStores, n48_m3_format_properties != NULL,
                lim->maxPerStageDescriptorUpdateAfterBindStorageImages, lim->maxDescriptorSetUpdateAfterBindStorageImages,
                lim->maxPerStageUpdateAfterBindResources, lim->maxUpdateAfterBindDescriptorsInAllPools);
            static N48Texture *dw;
            if (!N48M3H.storageReason) {
                MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:1 height:1 mipmapped:NO];
                d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
                dw = [[N48Texture alloc] initWithDevice:dev descriptor:d error:NULL];
                VkImageView v = [dw n48M3StorageView];
                if (!v || !vkCmdClearColorImage || !n48_oneshot(NULL, ^(VkCommandBuffer cmd) {
                    n48_tex_to(cmd, dw, VK_IMAGE_LAYOUT_GENERAL);
                    const VkClearColorValue zero = { .uint32 = {0, 0, 0, 0} };
                    const VkImageSubresourceRange rg = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
                    vkCmdClearColorImage(cmd, [dw vkImage], VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rg);
                    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT };
                    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
                })) N48M3H.storageReason = "heap binding 2 storage dummy could not be created/initialized";
                else N48M3H.dummyStorageView = v;
            }
            // A failed third-binding allocation must not take away the existing sampled/sampler heap.
            for (unsigned nb = N48M3H.storageReason ? 2 : 3; nb >= 2; nb--) {
            const VkDescriptorBindingFlags bf = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                (e->descriptorBindingUpdateUnusedWhilePending ? VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT : 0);
            const VkDescriptorBindingFlags fl[3] = { bf, bf, bf };
            const VkShaderStageFlags st = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
            const VkDescriptorSetLayoutBinding b[3] = { { N48M3H_BIND_TEX, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, N48M3H_TEX_SLOTS, st, NULL },
                                                        { N48M3H_BIND_SMP, VK_DESCRIPTOR_TYPE_SAMPLER, N48M3H_SMP_SLOTS, st, NULL },
                                                        { N48M3H_BIND_STORAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, N48M3H_TEX_SLOTS, st, NULL } };
            const VkDescriptorSetLayoutBindingFlagsCreateInfo bfi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, .bindingCount = nb, .pBindingFlags = fl };
            const VkDescriptorSetLayoutCreateInfo lc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .pNext = &bfi,
                .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, .bindingCount = nb, .pBindings = b };
            const VkDescriptorSetLayoutCreateInfo ec = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
            const VkDescriptorPoolSize ps[3] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, N48M3H_TEX_SLOTS }, { VK_DESCRIPTOR_TYPE_SAMPLER, N48M3H_SMP_SLOTS }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, N48M3H_TEX_SLOTS } };
            const VkDescriptorPoolCreateInfo pc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
                .maxSets = 1, .poolSizeCount = nb, .pPoolSizes = ps };
            VkDescriptorImageInfo *ii = calloc(N48M3H_TEX_SLOTS, sizeof *ii);
            uint32_t *gt = calloc(N48M3H_TEX_SLOTS, sizeof *gt), *gs = calloc(N48M3H_SMP_SLOTS, sizeof *gs);
            VkDescriptorSetLayout lay = VK_NULL_HANDLE, emp = VK_NULL_HANDLE; VkDescriptorPool pool = VK_NULL_HANDLE; VkDescriptorSet set = VK_NULL_HANDLE;
            VkResult r = (ii && gt && gs) ? vkCreateDescriptorSetLayout(N48R.dev, &lc, NULL, &lay) : VK_ERROR_OUT_OF_HOST_MEMORY; const char *what = "layout";
            if (r == VK_SUCCESS) { r = vkCreateDescriptorSetLayout(N48R.dev, &ec, NULL, &emp); what = "empty layout"; }
            if (r == VK_SUCCESS) { r = vkCreateDescriptorPool(N48R.dev, &pc, NULL, &pool); what = "pool"; }
            if (r == VK_SUCCESS) { const VkDescriptorSetAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &lay };
                                   r = vkAllocateDescriptorSets(N48R.dev, &ai, &set); what = "set"; }
            if (r == VK_SUCCESS) {
                const VkImageView dv = [dt vkView]; const VkSampler dsm = [ds vkSampler];
                for (uint32_t i = 0; i < N48M3H_TEX_SLOTS; i++) ii[i] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, dv, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
                VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = N48M3H_BIND_TEX, .descriptorCount = N48M3H_TEX_SLOTS,
                    .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = ii };
                vkUpdateDescriptorSets(N48R.dev, 1, &w, 0, NULL);
                if (nb == 3) {
                    for (uint32_t i = 0; i < N48M3H_TEX_SLOTS; i++) ii[i] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, N48M3H.dummyStorageView, VK_IMAGE_LAYOUT_GENERAL };
                    w.dstBinding = N48M3H_BIND_STORAGE; w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                    vkUpdateDescriptorSets(N48R.dev, 1, &w, 0, NULL);
                }
                for (uint32_t i = 0; i < N48M3H_SMP_SLOTS; i++) ii[i] = (VkDescriptorImageInfo){ dsm, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
                w.dstBinding = N48M3H_BIND_SMP; w.descriptorCount = N48M3H_SMP_SLOTS; w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
                vkUpdateDescriptorSets(N48R.dev, 1, &w, 0, NULL);
                N48M3H.layout = lay; N48M3H.empty = emp; N48M3H.pool = pool; N48M3H.set = set; N48M3H.dummyView = dv; N48M3H.dummySampler = dsm;
                N48M3H.tex = (n48m3h_pub){ gt, N48M3H_TEX_SLOTS, 0 }; N48M3H.smp = (n48m3h_pub){ gs, N48M3H_SMP_SLOTS, 1 };
                N48M3H.state = 1; N48M3H.storage = nb == 3;
                N48LOG("Metal 3 heap binding 2: %s", N48M3H.storage ? "ready (storage images, GENERAL)" : N48M3H.storageReason);
                N48LOG("Metal 3 heap: ready (set %u: %u texture slots, %u sampler slots, update-unused-while-pending %u)", N48M3H_SET, N48M3H_TEX_SLOTS, N48M3H_SMP_SLOTS,
                       e->descriptorBindingUpdateUnusedWhilePending);
            } else {
                N48LOG("Metal 3 heap: unavailable (%s: VkResult %d)", what, r);
                if (pool) vkDestroyDescriptorPool(N48R.dev, pool, NULL);
                if (emp) vkDestroyDescriptorSetLayout(N48R.dev, emp, NULL);
                if (lay) vkDestroyDescriptorSetLayout(N48R.dev, lay, NULL);
                free(gt); free(gs);
                if (nb == 3) N48M3H.storageReason = "heap binding 2 layout/pool/set allocation failed; sampled heap retained";
            }
            free(ii);
            if (N48M3H.state == 1) break;
            } // try three bindings, then two
        }
    }
    const BOOL ok = N48M3H.state == 1;
    pthread_mutex_unlock(&N48M3H.mu);
    return ok;
}
// The resource ID an application may store in an argument buffer: the registry's value once the object's descriptor is in its slot.
// 0 (the dummy slot) when the value cannot live in the heap. Without a heap on this device the value is returned as it is (it still names
// the object for the API calls that take it back).
uint64_t n48_m3_heap_publish(id obj, uint64_t handle, int sampler) {
    if (!handle) return 0;
    if (!n48m3h_handle_ok(handle, sampler)) { N48_ONCE("Metal 3 heap: a resource ID does not fit the heap (more than 131071 textures or 2047 samplers alive); such objects answer 0"); return 0; }
    if (!n48_m3_heap_ensure([obj device])) return handle;
    VkImageView storageView = !sampler && N48M3H.storage ? [(N48Texture *)obj n48M3StorageView] : VK_NULL_HANDLE;
    pthread_mutex_lock(&N48M3H.mu);
    n48m3h_pub *p = sampler ? &N48M3H.smp : &N48M3H.tex;
    if (n48m3h_pub_need(p, handle) == 1) {
        const VkDescriptorImageInfo ii = sampler ? (VkDescriptorImageInfo){ [(N48SamplerState *)obj vkSampler], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED }
                                                 : (VkDescriptorImageInfo){ VK_NULL_HANDLE, [(N48Texture *)obj vkView], n48_m3_sample_layout(obj) };
        if (ii.sampler || ii.imageView) {
            const VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = N48M3H.set, .dstBinding = sampler ? N48M3H_BIND_SMP : N48M3H_BIND_TEX,
                .dstArrayElement = n48m3h_slot(handle, sampler), .descriptorCount = 1, .descriptorType = sampler ? VK_DESCRIPTOR_TYPE_SAMPLER : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &ii };
            vkUpdateDescriptorSets(N48R.dev, 1, &w, 0, NULL);
            if (!sampler && N48M3H.storage) {
                const VkDescriptorImageInfo si = { VK_NULL_HANDLE, storageView ? storageView : N48M3H.dummyStorageView, VK_IMAGE_LAYOUT_GENERAL };
                VkWriteDescriptorSet sw = w; sw.dstBinding = N48M3H_BIND_STORAGE; sw.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; sw.pImageInfo = &si;
                vkUpdateDescriptorSets(N48R.dev, 1, &sw, 0, NULL);
            }
            if (!sampler) [(N48Texture *)obj n48M3Published:handle];
            n48m3h_pub_set(p, handle);
        }
    }
    pthread_mutex_unlock(&N48M3H.mu);
    return handle;
}
// The object behind a resource ID is going away: its slot holds the dummy again before the view / sampler is destroyed.
void n48_m3_heap_retire(uint64_t handle, int sampler) {
    pthread_mutex_lock(&N48M3H.mu);
    if (N48M3H.state == 1 && n48m3h_pub_clear(sampler ? &N48M3H.smp : &N48M3H.tex, handle)) {
        const VkDescriptorImageInfo ii = sampler ? (VkDescriptorImageInfo){ N48M3H.dummySampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED }
                                                 : (VkDescriptorImageInfo){ VK_NULL_HANDLE, N48M3H.dummyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        const VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = N48M3H.set, .dstBinding = sampler ? N48M3H_BIND_SMP : N48M3H_BIND_TEX,
            .dstArrayElement = n48m3h_slot(handle, sampler), .descriptorCount = 1, .descriptorType = sampler ? VK_DESCRIPTOR_TYPE_SAMPLER : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &ii };
        vkUpdateDescriptorSets(N48R.dev, 1, &w, 0, NULL);
        if (!sampler && N48M3H.storage) {
            const VkDescriptorImageInfo si = { VK_NULL_HANDLE, N48M3H.dummyStorageView, VK_IMAGE_LAYOUT_GENERAL };
            VkWriteDescriptorSet sw = w; sw.dstBinding = N48M3H_BIND_STORAGE; sw.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; sw.pImageInfo = &si;
            vkUpdateDescriptorSets(N48R.dev, 1, &sw, 0, NULL);
        }
    }
    pthread_mutex_unlock(&N48M3H.mu);
}
// Metal 52 END heap_impl

// Visits every image a stage's bindings will read or write, with the layout the descriptor needs (SHADER_READ_ONLY for sampled images,
// GENERAL for storage images), so the encoder can transition them BEFORE the draw/dispatch (never inside a render pass).
void n48_each_tex(const N48PB *pb, uint32_t n, const N48StageState *st, id dev, void (^fn)(N48Texture *t, VkImageLayout l)) {
    for (uint32_t i = 0; i < n; i++) {
        if (pb[i].type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && pb[i].binding >= 32 && pb[i].binding < 160) {
            for (uint32_t k = 0; k < pb[i].count; k++) { uint32_t ix = pb[i].binding - 32 + k; N48Texture *t = pb[i].embedded.kind ? n48eb_object(st, &pb[i], k) : (ix < 128 ? st->tex[ix] : nil);
                if (!t) t = n48_dummy_texture(dev); if (t) fn(t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); }
        } else if (pb[i].type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && pb[i].binding >= 480 && pb[i].binding < 608) {
            for (uint32_t k = 0; k < pb[i].count; k++) { uint32_t ix = pb[i].binding - 480 + k; N48Texture *t = pb[i].embedded.kind ? n48eb_object(st, &pb[i], k) : (ix < 128 ? st->tex[ix] : nil); if (t) fn(t, VK_IMAGE_LAYOUT_GENERAL); }
        }
    }
}
// KernelDispatchPlan::new (metal2vulkan src/reflect/mod.rs): a dispatchThreads grid becomes <= 8 rectangular regions (full groups + boundary tails).
int n48_plan(const uint32_t threads[3], const uint32_t nom[3], N48Region *out) {
    int n = 0;
    for (int mask = 0; mask < 8; mask++) {
        N48Region r = { { nom[0], nom[1], nom[2] }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } }; BOOL nonempty = YES;
        for (int d = 0; d < 3; d++) {
            uint32_t full = threads[d] / nom[d], tail = threads[d] % nom[d];
            if (!(mask & (1 << d))) r.groups[d] = full;
            else if (tail == 0) nonempty = NO;
            else { r.local[d] = tail; r.groups[d] = 1; r.tbase[d] = full * nom[d]; r.gbase[d] = full; }
            nonempty = nonempty && r.groups[d] != 0;
        }
        if (nonempty) out[n++] = r;
    }
    return n;
}

@implementation N48ComputePipelineState
- (instancetype)initPlaceholderWithDevice:(id)dev function:(id)fn {
    self = [super init]; if (!self) return nil;
    _dev = dev; _lock = [NSLock new]; _variants = [NSMutableDictionary dictionary]; _owned = [NSMutableArray array]; _noop = YES;
    NSString *sha = n48_fn_sha(fn);
    if (sha) {
        _hsFn = fn; _hsLk = n48_lk_for(fn);
        n48hs_register(self, @[ sha ], YES, [NSString stringWithFormat:@"kernel %@", [fn respondsToSelector:@selector(name)] ? [fn name] : @"?"], ^BOOL(id o) { return [(N48ComputePipelineState *)o n48HotRebuild]; });
    }
    return self;
}
- (N48ComputePipelineState *)n48Real { uintptr_t p = n48hs_load(&_realp); return p ? (__bridge N48ComputePipelineState *)(void *)p : nil; }
- (uint32_t)n48ArgKinds:(const uint8_t **)k idx:(const uint8_t **)i texArgs:(uint32_t *)nt { *k = _argKind; *i = _argIdx; *nt = _ntexArgs; return _nargs; }
- (BOOL)n48BufWritable:(uint32_t)i { return !_bufWrKnown || i >= 31 || ((_bufWr >> i) & 1u); }   // Unknown = may write
// Runs on the watcher queue: a NEW pipeline object through the normal init (a miss or an unusable .meta.json fails it, nothing is published).
- (BOOL)n48HotRebuild {
    if (!_hsFn) return NO;
    NSError *e = nil;
    N48_LK_SCOPE; if (_hsLk) n48_lk_install(2, _hsLk);   // build 18 (P3)
    N48ComputePipelineState *r = [[N48ComputePipelineState alloc] initWithDevice:_dev function:_hsFn error:&e];
    if (!r) { N48LOG("HOT-SWAP kernel rebuild failed: %s", e.localizedDescription.UTF8String); return NO; }
    r->_lbl = _lbl;
    uintptr_t v = (uintptr_t)CFBridgingRetain(r);
    if (!n48hs_install(&_realp, v)) { CFRelease((CFTypeRef)v); return NO; }
    return YES;
}
- (BOOL)noop { return _noop; }
- (uint32_t)n48SinMask { return _sinMask; }
- (char)n48SinKind:(uint32_t)a { return a < 31 && _sinKind[a] ? _sinKind[a] : 'f'; }
- (instancetype)initWithDevice:(id)dev function:(id)fn error:(NSError **)err {
    self = [super init]; if (!self) return nil;
    _dev = dev; _lock = [NSLock new]; _variants = [NSMutableDictionary dictionary]; _owned = [NSMutableArray array];
    if (!n48v_compute(self,dev,&fn,err)) return nil;
    // #12 R1: the cache lookup comes first, so a miss (placeholder case) needs no Vulkan device.
    NSString *fname = nil; NSDictionary *meta = nil; NSError *e = nil;
    NSData *spv = n48_spv_lookup(fn, "kernel", &e, &fname, &meta);
    n48_rt_pipeline(self,meta,2); // M72
    if (!spv) { if (err) *err = e; return nil; }
    if (!n48_radv_open(err)) return nil;
    if (!meta || !meta[@"kernel_dispatch"] || ![meta[@"local_size"] isKindOfClass:[NSArray class]] || [meta[@"local_size"] count] != 3) {
        if (err) *err = n48_err(62, [NSString stringWithFormat:@"compute function '%@': spvcache has no .meta.json with kernel_dispatch/local_size (run add-air.py)", fname]); return nil; }
    id kd = meta[@"kernel_dispatch"];
    if ([kd isEqual:@"Workgroups"]) _mode = 0;
    else if ([kd isKindOfClass:[NSDictionary class]] && kd[@"ThreadsDynamic"]) { _mode = 1; _pcOff = (uint32_t)[kd[@"ThreadsDynamic"][@"offset"] unsignedIntValue]; }
    else { if (err) *err = n48_err(63, [NSString stringWithFormat:@"compute function '%@': kernel_dispatch %@ not supported (ThreadsFixed)", fname, kd]); return nil; }
    for (int i = 0; i < 3; i++) _local[i] = (uint32_t)[meta[@"local_size"][i] unsignedIntValue];
    if ([meta[@"bindings"] isKindOfClass:[NSArray class]]) {   // Argument order (see n48_icb_impl.inc: positional kernel buffers of a compute ICB)
        BOOL ok212 = YES, ok213 = YES; uint32_t n212 = 0, t212 = 0, wr213 = 0;
        for (NSDictionary *b_ in meta[@"bindings"]) {
            if (![b_ isKindOfClass:[NSDictionary class]]) { ok212 = NO; break; }
            NSString *kd = [b_[@"kind"] isKindOfClass:[NSString class]] ? b_[@"kind"] : @""; const BOOL isb = [kd isEqualToString:@"Buffer"], ist = [kd isEqualToString:@"Texture"] || [kd isEqualToString:@"StorageImage"];
            if ([kd isEqualToString:@"StaticSampler"]) continue;
            if (!(isb || ist) || ![b_[@"metal_index"] isKindOfClass:[NSNumber class]] || n212 >= 48) { ok212 = NO; break; }
            const uint32_t mi = [b_[@"metal_index"] unsignedIntValue]; if (mi > 127) { ok212 = NO; break; }
            _argKind[n212] = isb ? 'b' : 't'; _argIdx[n212] = (uint8_t)mi; n212++; t212 += ist;
            if (isb && mi < 31) { NSString *ac = [b_[@"access"] isKindOfClass:[NSString class]] ? b_[@"access"] : nil; if (!ac) ok213 = NO; else if (!([ac isEqualToString:@"ReadOnly"] || [ac isEqualToString:@"Unused"])) wr213 |= 1u << mi; }
        }
        _nargs = ok212 ? n212 : 0; _ntexArgs = ok212 ? t212 : 0; _bufWr = wr213; _bufWrKnown = ok212 && ok213;
    }
    if ([meta[@"bindings"] isKindOfClass:[NSArray class]]) for (NSDictionary *b_ in meta[@"bindings"]) {
        if (![b_ isKindOfClass:[NSDictionary class]] || ![b_[@"kind"] isEqual:@"KernelStageInput"] || ![b_[@"metal_index"] isKindOfClass:[NSNumber class]]) continue;
        const uint32_t a_ = [b_[@"metal_index"] unsignedIntValue]; if (a_ >= 31) continue;
        NSString *tn = [b_[@"type_name"] isKindOfClass:[NSString class]] ? b_[@"type_name"] : @"float4";
        _sinMask |= 1u << a_; _sinKind[a_] = ([tn hasPrefix:@"uint"] || [tn hasPrefix:@"ushort"] || [tn hasPrefix:@"uchar"]) ? 'u' : ([tn hasPrefix:@"int"] || [tn hasPrefix:@"short"] || [tn hasPrefix:@"char"]) ? 'i' : 'f';
    }
    N48sRefl *r = calloc(1, sizeof *r); N48sMod m = {0}; char why[256] = "";
    if (n48s_parse(spv.bytes, spv.length / 4, &m, why, sizeof why) || !m.has_ep || m.ep_model != 5 || n48s_reflect(&m, 2, r)) {
        if (err) *err = n48_err(64, [NSString stringWithFormat:@"kernel SPIR-V reflection: %s", why[0] ? why : r->why[0] ? r->why : "no/wrong entry point"]); n48s_free(&m); free(r); return nil; }
    strlcpy(_ep, m.ep_name, sizeof _ep); n48s_free(&m);
    _pcSize = r->pc_size;
    // Metal 52 BEGIN cpso_heap: step E (asked before the reflection is freed)
    _m3Heap = n48_m3_heap_stage(r, 0, dev, NULL) == 1;
    // Metal 52 END cpso_heap
    BOOL ok = n48_stage_dsl(r, 0, dev, VK_SHADER_STAGE_COMPUTE_BIT, meta, &_dsl, &_pb, &_npb, _owned, &e);
    if (ok && _m3Heap) ok = n48_m3_heap_limits(r, NULL, &e);
    free(r);
    if (!ok) { if (err) *err = e; return nil; }
    _sm = n48_spv_module(spv.bytes, spv.length, "kernel", err); if (!_sm) return nil;
    VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, _pcSize };
    VkPipelineLayoutCreateInfo plc = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &_dsl,
        .pushConstantRangeCount = _pcSize ? 1 : 0, .pPushConstantRanges = &pcr };
    // Metal 52 BEGIN cpso_layout: step E. Kernel set 0, an empty set 1, the heap as set 2.
    VkDescriptorSetLayout sl3_[3] = { _dsl, VK_NULL_HANDLE, VK_NULL_HANDLE };
    if (_m3Heap) {
        if (!n48_m3_heap_ensure(dev)) { if (err) *err = n48_err(49, @"the kernel reads textures / samplers from argument buffers but the resource heap is unavailable on this device"); return nil; }
        sl3_[1] = N48M3H.empty; sl3_[2] = N48M3H.layout; plc.setLayoutCount = 3; plc.pSetLayouts = sl3_;
    }
    // Metal 52 END cpso_layout
    VkResult vr = vkCreatePipelineLayout(N48R.dev, &plc, NULL, &_pl);
    if (vr != VK_SUCCESS) { if (err) *err = n48_err(46, [NSString stringWithFormat:@"vkCreatePipelineLayout(compute) = %d", vr]); return nil; }
    VkPipeline p = [self pipelineForLocal:_local];
    if (!p) { if (err) *err = n48_err(65, @"vkCreateComputePipelines failed"); return nil; }
    strlcpy(_fdn, fname.UTF8String ?: "", sizeof _fdn);   // The frame dump names a kernel by its Metal function, not by the SPIR-V entry point ("main")
    N48LOG("N48ComputePipelineState %p '%s': local %u,%u,%u, %s, %u bindings, push constants %u B", (__bridge void *)self, fname.UTF8String, _local[0], _local[1], _local[2],
           _mode ? "ThreadsDynamic" : "Workgroups", _npb, _pcSize);
    return self;
}
- (VkPipeline)pipelineForLocal:(const uint32_t *)l {
    uint64_t key = _mode ? ((uint64_t)l[0] | ((uint64_t)l[1] << 20) | ((uint64_t)l[2] << 40)) : 0;
    NSNumber *k = @(key);
    [_lock lock];
    NSValue *v = _variants[k];
    if (!v) {
        VkSpecializationMapEntry me[3] = { { 0, 0, 4 }, { 1, 4, 4 }, { 2, 8, 4 } }; uint32_t data[3] = { l[0], l[1], l[2] };
        VkSpecializationInfo si = { 3, me, sizeof data, data };
        VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = _pl,
            .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = _sm, .pName = _ep, .pSpecializationInfo = _mode ? &si : NULL } };
        VkPipeline p = VK_NULL_HANDLE; uint64_t t_ = n48_now(); VkResult r = vkCreateComputePipelines(N48R.dev, N48R.pc, 1, &ci, NULL, &p); n48t_add(&T1.cmp, n48_now() - t_); atomic_fetch_add(&n48_pipes_new, 1);
        if (r != VK_SUCCESS) N48LOG("vkCreateComputePipelines(local %u,%u,%u) = %d", l[0], l[1], l[2], r);
        else { v = [NSValue valueWithPointer:(void *)p]; _variants[k] = v; }
    }
    [_lock unlock];
    return v ? (VkPipeline)v.pointerValue : VK_NULL_HANDLE;
}
- (void)dealloc {
    if (N48R.ok) {
        for (NSValue *v in _variants.allValues) vkDestroyPipeline(N48R.dev, (VkPipeline)v.pointerValue, NULL);
        if (_pl) vkDestroyPipelineLayout(N48R.dev, _pl, NULL);
        if (_dsl) vkDestroyDescriptorSetLayout(N48R.dev, _dsl, NULL);
        for (NSValue *v in _owned) vkDestroySampler(N48R.dev, (VkSampler)v.pointerValue, NULL);
        if (_sm) vkDestroyShaderModule(N48R.dev, _sm, NULL);
    }
    free(_pb);
    uintptr_t rp = n48hs_load(&_realp); if (rp) CFRelease((CFTypeRef)rp);
}
// (census) answers instead of "unrecognized selector".
- (uint64_t)gpuResourceID { return 0; }   // MTLResourceID is one 64-bit word, returned in the same register (the type itself is macOS 13+)
- (MTLSize)requiredThreadsPerThreadgroup { return MTLSizeMake(0, 0, 0); }
- (id)reflection { return nil; }
- (NSInteger)shaderValidation { return 0; }
- (NSUInteger)allocatedSize { return 0; }
- (id)functionHandleWithFunction:(id)f { (void)f; return nil; }
- (id)functionHandleWithName:(NSString *)n { (void)n; return nil; }
- (id)functionHandleWithBinaryFunction:(id)f { (void)f; return nil; }
- (id)newComputePipelineStateWithAdditionalBinaryFunctions:(NSArray *)f error:(NSError **)e { (void)f; if (e) *e = n48_err(145, @"additional binary functions are not supported"); return nil; }
- (id)newComputePipelineStateWithBinaryFunctions:(NSArray *)f error:(NSError **)e { (void)f; if (e) *e = n48_err(145, @"binary functions are not supported"); return nil; }
- (const char *)n48fdKernel { return _fdn[0] ? _fdn : _ep; }   // (frame dump) the kernel entry point's name
N48_DNR(N48ComputePipelineState)
- (VkPipelineLayout)layout { return _pl; } - (VkDescriptorSetLayout)dsl { return _dsl; } - (const N48PB *)pb { return _pb; } - (uint32_t)npb { return _npb; }
// Metal 52 BEGIN cpso_impl: step E
- (BOOL)n48Heap { return _m3Heap; }
// Metal 52 END cpso_impl
- (const uint32_t *)nominalLocal { return _local; } - (int)mode { return _mode; } - (uint32_t)pcOffset { return _pcOff; } - (uint32_t)pcSize { return _pcSize; }
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)maxTotalThreadsPerThreadgroup { return 1024; }
- (NSUInteger)threadExecutionWidth { return 32; }
- (NSUInteger)staticThreadgroupMemoryLength { return 0; }
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)d { (void)d; return 0; }
- (BOOL)supportIndirectCommandBuffers { return n48m77_icb_pipeline(1,[self noop]); }
@end
