//
//  Navi48CoreResources.m — AIR dump and cache keys, the Core Image environment, resource completion for OpenGL clients, Managed-buffer twins.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

// ---------------------------------------------------------------------------------------------------------------
// AIR dump for the pipeline-creation overrides (NATIVE-S4-M10 "Shaders": cache miss -> /tmp/n48m/<sha256>.air).
// ---------------------------------------------------------------------------------------------------------------
NSString *n48_sha256hex(NSData *d) {
    char hex[65];
    n48x_sha256_hex(d.bytes, d.length, hex);
    return [NSString stringWithUTF8String:hex];
}
// roadmap-4k160 Metal 40: a function that asks for the pipeline's sample count (air.get_num_samples; ANGLE's WebGL shaders do) is
// translated for that count, so its cache key is sha256("<sha>|rsc=<n>") while a render pipeline with rasterSampleCount n is being
// created (n48_tl_rsc, set by its initializer). Every other function keeps its plain sha (no cache change for anything else).
// Uses the shared pure-C helpers in n48_xlate.h so runtime and n48-reverify-one derive bit-identical keys.
__thread uint32_t n48_tl_rsc;
void n48_rsc_scope_end(n48_rsc_scope *sc) { n48_tl_rsc = sc->prev; }
BOOL n48_needs_rsc(NSData *bc) { return n48x_air_needs_rsc((const uint8_t *)bc.bytes, bc.length) ? YES : NO; }
NSString *n48_rsc_key(NSString *sha, NSData *bc) {
    if (!sha || !n48_tl_rsc || !n48_needs_rsc(bc)) return sha;
    char out[65];
    if (n48x_compute_key_rsc(sha.UTF8String, (const uint8_t *)bc.bytes, bc.length, n48_tl_rsc, out, NULL) != 0) return sha;
    return [NSString stringWithUTF8String:out];
}
// Bundle 9 (app crash study item 1): runs when Metal loads this bundle.  Core Image reflects a CIKL string kernel through [device newLibraryWithSource:] and asks the stitchable function
// for its arguments; that goes to -[_MTLDevice compiler] (nil here), the argument list stays empty and CIKernelReflection::consolidate faults (Preview, Adjust Color).  With the variable
// at 0 Core Image uses its own kernel-language parser instead.  An existing value (even "1") is never overwritten.  A process that calls kernelWithString before any Metal device exists
// has already read the flag: the arm script's `launchctl setenv` is the backstop for that.
__attribute__((constructor)) static void n48_cienv_ctor(void) {
    int r = n48ce_apply((n48ce_getenv_fn)getenv, setenv);
    if (r == N48CE_SET) N48_ONCE("cienv: set " N48CE_VAR "=" N48CE_VALUE " (Core Image takes its kernel-language parser, not the nil [device compiler])");
    else if (r == N48CE_ALREADY_SET) N48_ONCE("cienv: " N48CE_VAR " is already set in this process (=%s); left alone", getenv(N48CE_VAR));
    else N48_ONCE("cienv: setenv " N48CE_VAR " failed (errno %d)", errno);
}
// 0.0.641 (G4 review LOW) kept, bundle build 6 (C1 finding A): the dump area is /tmp/n48m (sticky 01777 parent, n48g_dumproot_ok) and every uid dumps into ITS OWN subdirectory /tmp/n48m/<euid> (0700, a
// real directory owned by the caller, n48g_dumpdir_ok). No chmod ever follows a symlink; any failed check skips the dump (and says so once per reason in the log). The translate daemon's
// account is granted list+search on the subdirectory by an ACL entry on the open directory descriptor (n48_dumpacl.h); a failed grant is logged and the dump still happens.
static int n48_dump_dir_ready(char *sub, size_t subn) {
    (void)mkdir(N48G_DUMP_DIR, N48G_DUMP_ROOT_MODE);
    struct stat rs; memset(&rs, 0, sizeof rs);
    int rrc = lstat(N48G_DUMP_DIR, &rs);
    if (rrc == 0 && n48g_dumproot_needs_fix((uint32_t)rs.st_uid, (uint32_t)geteuid(), (uint32_t)rs.st_mode) && S_ISDIR(rs.st_mode) && !S_ISLNK(rs.st_mode)) {
        (void)fchmodat(AT_FDCWD, N48G_DUMP_DIR, N48G_DUMP_ROOT_MODE, AT_SYMLINK_NOFOLLOW);   // ours but not sticky-1777 (the parent a pre-build-6 WindowServer made 0700): repaired, never through a link
        rrc = lstat(N48G_DUMP_DIR, &rs);
    }
    if (!n48g_dumproot_ok(rrc, S_ISDIR(rs.st_mode), S_ISLNK(rs.st_mode), (uint32_t)rs.st_uid, (uint32_t)rs.st_mode, (uint32_t)geteuid())) {
        N48_ONCE("dump: " N48G_DUMP_DIR " is not usable as the dump parent (lstat rc %d, owner %u, mode %o, caller %u): skipped", rrc, (unsigned)rs.st_uid, (unsigned)(rs.st_mode & 07777), (unsigned)geteuid());
        return 0;
    }
    if (!n48g_dumpsub_path(sub, subn, (uint32_t)geteuid())) return 0;
    (void)mkdir(sub, 0700);
    struct stat st; memset(&st, 0, sizeof st);
    const int rc = lstat(sub, &st);
    if (!n48g_dumpdir_ok(rc, S_ISDIR(st.st_mode), S_ISLNK(st.st_mode), (uint32_t)st.st_uid, (uint32_t)geteuid())) {
        N48_ONCE("dump: %s is not usable (lstat rc %d, owner %u, caller %u): skipped", sub, rc, (unsigned)st.st_uid, (unsigned)geteuid());
        return 0;
    }
    static _Atomic int aclDone;   // once per process: narrow + grant on a descriptor that is the directory lstat just described
    if (!atomic_load(&aclDone)) {
        const int fd = open(sub, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        struct stat fs; memset(&fs, 0, sizeof fs);
        if (fd < 0 || fstat(fd, &fs) != 0 || fs.st_ino != st.st_ino || fs.st_dev != st.st_dev || (uint32_t)fs.st_uid != (uint32_t)geteuid()) {
            N48LOG("dump: %s changed between the check and the open: skipped", sub);
            if (fd >= 0) close(fd);
            return 0;
        }
        if (n48g_dumpdir_needs_narrow((uint32_t)fs.st_mode)) (void)fchmod(fd, 0700);
        const int g = n48da_grant_list(fd, (uid_t)N48G_DAEMON_UID);
        N48LOG("dump: per-user directory %s ready (daemon list grant: %s)", sub, g == 1 ? "added" : g == 0 ? "already present" : "FAILED, the translate daemon may not see this directory");
        close(fd);
        atomic_store(&aclDone, 1);
    }
    return 1;
}

// A dump file appears under its final name only when complete and world-readable: written to a ".tmp" name (the daemon only looks at *.air), fchmod'ed 0644, renamed. 1 = written (or already there with this size).
static int n48_dump_write(const char *path, NSData *data) {
    struct stat ex;
    if (lstat(path, &ex) == 0 && S_ISREG(ex.st_mode) && (uint64_t)ex.st_size == (uint64_t)data.length) return 1;
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp%d", path, (int)getpid());
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0) return 0;
    const char *p = data.bytes; size_t left = data.length; int ok = 1;
    while (left) { const ssize_t w = write(fd, p, left); if (w <= 0) { ok = 0; break; } p += w; left -= (size_t)w; }
    if (ok && fchmod(fd, 0644) != 0) ok = 0;
    if (close(fd) != 0) ok = 0;
    if (!ok || rename(tmp, path) != 0) { (void)unlink(tmp); return 0; }
    return 1;
}

// Dumps one function's bitcodeData; appends the .air path to paths, or a problem note to notes.
void n48_dump_function(id fn, const char *role, NSMutableArray *paths, NSMutableArray *notes) {
    if (!fn) { [notes addObject:[NSString stringWithFormat:@"%s function is nil", role]]; return; }
    SEL sel = NSSelectorFromString(@"bitcodeData");
    NSData *bc = nil;
    if ([fn respondsToSelector:sel]) bc = ((NSData *(*)(id, SEL))objc_msgSend)(fn, sel);
    NSString *name = [fn respondsToSelector:@selector(name)] ? [fn name] : @"?";
    NSInteger stage = [fn respondsToSelector:@selector(functionType)] ? (NSInteger)[fn functionType] : -1;
    N48LOG("dump %s function '%s' class %s stage %ld bitcodeData %lu bytes", role,
           name.UTF8String, class_getName(object_getClass(fn)), (long)stage, (unsigned long)bc.length);
    if (!bc.length) { [notes addObject:[NSString stringWithFormat:@"%s '%@': no bitcodeData", role, name]]; return; }
    NSString *sha = n48_sha256hex(bc);
    char sub[64];
    if (!n48_dump_dir_ready(sub, sizeof sub)) { [notes addObject:[NSString stringWithFormat:@"%s function: " N48G_DUMP_DIR " or its per-user subdirectory is not usable (a symlink, or owned by someone else): not dumped", role]]; return; }
    NSString *air = [NSString stringWithFormat:@"%s/%@.air", sub, sha];
    NSString *side = [NSString stringWithFormat:@"%s/%@.%s.json", sub, sha, role];
    NSDictionary *meta = @{ @"sha256": sha, @"function": name, @"role": @(role), @"stage": @(stage),
                            @"stageName": stage == 1 ? @"vertex" : stage == 2 ? @"fragment" : stage == 3 ? @"kernel" : @"other",
                            @"bytes": @(bc.length), @"air": air };
    NSData *js = [NSJSONSerialization dataWithJSONObject:meta options:NSJSONWritingPrettyPrinted error:NULL];
    BOOL ok = n48_dump_write(side.UTF8String, js) && n48_dump_write(air.UTF8String, bc);   // the sidecar FIRST: the daemon starts on the .air, so it always finds the sidecar
    if (!ok) { [notes addObject:[NSString stringWithFormat:@"%s '%@': write to %@ failed", role, name, air]]; return; }
    [paths addObject:[NSString stringWithFormat:@"%@ (%s '%@' stage %ld, sidecar %@)", air, role, name, (long)stage, side]];
}

NSError *n48_dump_pipeline(MTLRenderPipelineDescriptor *d) {
    NSMutableArray *paths = [NSMutableArray array], *notes = [NSMutableArray array];
    n48_dump_function(d.vertexFunction, "vertex", paths, notes);
    n48_dump_function(d.fragmentFunction, "fragment", paths, notes);
    NSString *msg = [NSString stringWithFormat:@"Navi48Metal: pipeline not in spvcache; AIR dumped for offline translation: %@%@",
                     [paths componentsJoinedByString:@"; "],
                     notes.count ? [@" | problems: " stringByAppendingString:[notes componentsJoinedByString:@"; "]] : @""];
    N48LOG("%s", msg.UTF8String);
    return n48_err(100, msg);
}


// ---------------------------------------------------------------------------------------------------------------
// Metal API gap census fixes. Shared pieces:
//   N48_ONCE          one log line per call site per process (no-op stubs are called thousands of times a second by the compositor)
//   N48_RES_IVARS /   state + the public/SPI MTLResource surface that QuartzCore / SkyLight send to every texture and buffer
//   N48_RESOURCE_SPI  (census: -setResponsibleProcess: 7450, -protectionOptions 6741, -heap 1397, -virtualAddress 1092 in 45 s)
// ---------------------------------------------------------------------------------------------------------------
_Atomic uint64_t n48_uid_ctr;
_Atomic uint64_t n48_alloc_total;   // bytes of VkDeviceMemory held by live buffers and textures (-[MTLDevice currentAllocatedSize])
// RESOURCE COMPLETION FOR APPLE'S OPENGL LAYER. AppleMetalOpenGLRenderer asks a resource whether the GPU is done with
// it (-isComplete / -waitUntilComplete, Metal SPI) before it writes its staging buffers again: it keeps a ring of staging buffers per texture upload
// and rewrites them after the command buffer that reads them was committed. These answered YES / returned at once, so the CPU overwrote a staging
// buffer before the GPU copied it: a texture got the pixels of a LATER upload (League of Legends client: every title-bar icon showed its
// neighbour's; lol-test/glatlas: 74 of 300 cells wrong). Now -commit stamps every resource the command buffer uses with its fence serial (T1 pool),
// and a GL client's resource is complete when that serial has completed; -waitUntilComplete flushes the batch and waits (<= 2 s, then gives up
// with a log line). Other processes (WindowServer, QuartzCore) keep the old answers. Off: /private/tmp/n48m-noreswait230.
BOOL n48res230_on(void) {
    static _Atomic int st; int v = atomic_load(&st);
    if (!v) { v = (n48_is_gl_client() && !n48_is_ws() && access("/private/tmp/n48m-noreswait230", F_OK) != 0) ? 1 : 2; atomic_store(&st, v);
        if (v == 1) N48LOG("Metal 230: resource completion is real for this OpenGL client (-isComplete / -waitUntilComplete follow the GPU; /private/tmp/n48m-noreswait230 turns it off)"); }
    return v == 1;
}
BOOL n48res230_done(uint64_t s) {
    if (!s || !N48P.on || !n48res230_on()) return YES;
    BOOL done = YES;
    pthread_mutex_lock(&N48P.mu);
    for (size_t i = 0; i < N48P.p.npend; i++) if (N48P.p.pend[i] == s) { done = NO; break; }
    pthread_mutex_unlock(&N48P.mu);
    return done;
}
void n48res230_wait(uint64_t s) {
    if (n48res230_done(s)) return;
    n48b_flush(N48B_WAIT);   // Was 5: one past the end of n48b_why[5], so each such flush added 1 to n48b_q (Dubler2 crash)
    const uint64_t t0 = n48_now();
    while (!n48res230_done(s)) {
        if (n48_now() - t0 > 2000000000ull) { N48_ONCE("Metal 230: -waitUntilComplete gave up after 2 s (the command buffer never completed)"); return; }
        usleep(50);
    }
}
// TWINS FOR EVERY APPLICATION THAT KEEPS THE MANAGED CONTRACT. A Managed buffer without a twin is host memory,
// and every GPU access goes over PCIe: Geekbench 7's Fluid Simulation (2600 kernel dispatches a run on 1216x896 Managed buffers) spent
// 1188 ms of GPU time a run, 0.46 ms a dispatch; the same kernel on Private or twin buffers takes 0.013 ms (lol-test/tgshape: Managed 0.437
// ms, twin 0.015 ms; Photo Filter likewise). A twin needs the application to call -didModifyRange: after CPU writes and to synchronize
// before CPU reads, as on every Mac with a discrete GPU. So: the first -didModifyRange: an application itself sends to a Managed buffer
// (not the bundle's own calls from newBufferWithBytes / replaceRegion) marks the process; from then on its new Managed buffers of at least
// 1 MiB get a video-memory copy. A process that never calls it keeps coherent host memory exactly as before. Adobe's media applications
// keep twins from the start. WindowServer and the system's own programs (/System, /usr) never. Kill files /private/tmp/n48m-notwin (all twins), /private/tmp/n48m-notwin214
// (this rule only); /private/tmp/n48m-twinall makes every application a twin user from the start (read once).
static _Atomic int n48tw214_mark;
BOOL n48tw214_rule(void) {
    static int v = -1;   // 0 off, 1 by the first didModifyRange, 2 from the start
    if (v < 0) {
        char path[4096]; uint32_t size = sizeof path; const BOOL sys = _NSGetExecutablePath(path, &size) == 0 && (!strncmp(path, "/System/", 8) || !strncmp(path, "/usr/", 5));
        v = (n48_is_ws() || sys || access("/private/tmp/n48m-notwin", F_OK) == 0 || access("/private/tmp/n48m-notwin214", F_OK) == 0) ? 0 : access("/private/tmp/n48m-twinall", F_OK) == 0 ? 2 : 1;
    }
    return v;
}
void n48tw214_note(void) {   // the application keeps the Managed contract
    if (n48tw214_rule() != 1 || atomic_exchange(&n48tw214_mark, 1)) return;
    N48LOG("Metal 214: the application calls -didModifyRange: on Managed buffers: its new Managed buffers of at least 1 MiB get a video-memory copy (twin)");
}
BOOL n48tw_on(void) {
    static int v = -1;
    if (v < 0) v = (n48_adobe_media_app() && access("/private/tmp/n48m-notwin", F_OK) != 0) ? 1 : 0;
    if (v == 1) return YES;
    const int r = n48tw214_rule();
    return r == 2 || (r == 1 && atomic_load_explicit(&n48tw214_mark, memory_order_relaxed));
}
// Apple's OpenCL (AppleMetalOpenGLRenderer) backs every cl_mem with its own page-aligned memory wrapped by
// -newBufferWithBytesNoCopy:length:options:0x100010 (Managed + its private bit 20). The bundle imported that memory as host memory, so
// every kernel read it over PCIe: a 512 MiB copy kernel ran at 43 GB/s, Geekbench OpenCL scored 7684. Managed lets the GPU keep its own
// copy, and GLD keeps the contract (clEnqueueRead/WriteBuffer are blits; it synchronizes like on every Mac with a discrete GPU), so such
// a buffer becomes a twin: video memory for the GPU, the client's memory as the CPU copy. Prototype (lol-test/ocl/twin220.m):
// 517 GB/s, Geekbench OpenCL 55462, 11 of 11 validate. Also for the no-copy Managed buffers of processes that keep the Managed contract
// (Metal 214 mark). Never WindowServer / system programs. >= 1 MiB only. Kill file /private/tmp/n48m-notwin220 (read once).
// The caller is Apple's OpenGL / OpenCL renderer (AppleMetalOpenGLRenderer). Neither API promises the contents of a new
// buffer, and it wraps a caller's memory for every clEnqueueRead/WriteBuffer (see below).
BOOL n48gld220_caller(void *ra) {
    static uintptr_t lo, hi; static _Atomic int state;   // 0 unknown, 1 known
    if (!ra) return NO;
    if (atomic_load(&state) == 1) return (uintptr_t)ra >= lo && (uintptr_t)ra < hi;
    Dl_info i; if (!dladdr(ra, &i) || !i.dli_fname || !strstr(i.dli_fname, "AppleMetalOpenGLRenderer")) return NO;
    const struct mach_header_64 *mh = (const struct mach_header_64 *)i.dli_fbase; uintptr_t slide = 0, top = 0;
    const struct load_command *lc = (const struct load_command *)(mh + 1);
    for (uint32_t k = 0; k < mh->ncmds; k++, lc = (const struct load_command *)((const char *)lc + lc->cmdsize))
        if (lc->cmd == LC_SEGMENT_64) { const struct segment_command_64 *sg = (const void *)lc; if (!strcmp(sg->segname, "__TEXT")) { slide = (uintptr_t)mh - (uintptr_t)sg->vmaddr; top = (uintptr_t)sg->vmaddr + sg->vmsize; } }
    if (top) { lo = (uintptr_t)mh; hi = top + slide; atomic_store(&state, 1); }
    return YES;
}
// An OpenCL process (OpenCL.framework loaded when the device opens): whole allocations up to 256 MiB are recycled as for
// Adobe: GLD makes a new staging buffer for every clEnqueueRead/WriteBuffer, 128 MiB took 67 ms (fresh allocation) each time.
// "OpenCL process" = a process that has made an OpenCL-mode compute pipeline (n48cl219_mark). Metal 220/221 asked whether
// OpenCL.framework was loaded, but every Metal process has it, so big recycling, unbatched submission and fence polling reached
// every application (games included).
_Atomic int n48cl222_seen;
BOOL n48cl220_process(void) { return atomic_load_explicit(&n48cl222_seen, memory_order_relaxed) != 0 && !n48_is_ws(); }
// Set around -newBufferWithLength: of a Managed buffer made by AppleMetalOpenGLRenderer, which keeps the Managed contract
// (Geekbench OpenCL's 547 MiB Feature Matching buffer, refused as a no-copy import before 223, came back here as Managed and stayed host
// memory because the process was never marked by Metal 214). Off: /private/tmp/n48m-noglmanaged223.
__thread int n48tw223_force;
@implementation N48DeallocBox223
- (void)dealloc { if (armed && d) d(p, len); }
@end
BOOL n48tw220_want(NSUInteger opts, NSUInteger len) {
    static int off = -1; if (off < 0) off = access("/private/tmp/n48m-notwin220", F_OK) == 0;
    if (off || ((opts >> 4) & 0xF) != 1 || (uint64_t)len < N48TW_MIN_BYTES || n48tw214_rule() == 0) return NO;
    return ((opts & (1ull << 20)) != 0 && n48cl220_process()) || n48tw_on();   // The renderer's buffers in OpenCL processes only (games through its OpenGL path keep host memory as before 220)
}
