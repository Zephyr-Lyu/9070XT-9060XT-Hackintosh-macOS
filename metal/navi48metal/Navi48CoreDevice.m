//
//  Navi48CoreDevice.m — the Vulkan entry points, OpenGL device glue, T1 timing, the pipeline cache, the RADV device and queue, memory pools, descriptor pools, per-draw counters.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

#define X(n) PFN_##n n;
N48_VK_FUNCS(X)
#undef X
// M59 entry points are resolved only by a new indirect selector, never at WS startup.
PFN_vkCmdDrawIndirect n48_DrawIndirect;
PFN_vkCmdDrawIndexedIndirect n48_DrawIndexedIndirect;
PFN_vkCmdDispatchIndirect n48_DispatchIndirect;
BOOL n48_m99_robust_indices;
PFN_vkGetPhysicalDeviceFormatProperties2 n48_m3_format_properties;
static PFN_vkCreateInstance n48_vkCreateInstance;
PFN_vkGetInstanceProcAddr n48_gipa;
PFN_vkGetMemoryHostPointerPropertiesEXT n48_vkGetMHPP;   // 11h.6: VK_EXT_external_memory_host

struct N48R_s N48R;
VkPhysicalDeviceFeatures n48m103_features;   // the one copy; declared in n48_m4render103.h
VkBool32 n48m105_multiview;   // the one copy; declared in n48_m4render103.h
uint32_t n48m105_max_views;   // the one copy; declared in n48_m4render103.h
#include "n48_gl94_descriptor.inc"
VkPhysicalDeviceFeatures n48gl92_features;
BOOL n48m145_aniso;   // The device was created with samplerAnisotropy (applications only)
BOOL n48gl92_provoking;
BOOL n48gl108_border;
PFN_vkCmdSetLineWidth n48gl92_line;
NSUInteger n48gl92_uint(id object, NSString *name) {
    SEL sel = NSSelectorFromString(name);
    return [object respondsToSelector:sel] ? ((NSUInteger (*)(id,SEL))objc_msgSend)(object,sel) : 0;
}
#include "n48_gl108_capture.inc"
BOOL n48ps_dev;       // The device was created with sparseBinding + sparseResidencyBuffer
BOOL n48ps_img;       // + sparseResidencyImage2D / 3D (placement sparse textures)
BOOL n48ps_res;       // + shaderResourceResidency (sparse_sample residency in shaders)
BOOL n48sp_on;        // VK_EXT_sample_locations is enabled on the device (programmable sample positions)
__thread uint64_t n48sp_build;
__thread uint32_t n48sp_buildn;   // The sample positions of the pipeline variant being built (4 bits per coordinate, 1/16 pixel)
BOOL n48rog_on;       // VK_EXT_fragment_shader_interlock (pixel) is enabled on the device ([[raster_order_group]])
BOOL n48bary_on;      // VK_KHR_fragment_shader_barycentric is enabled on the device ([[barycentric_coord]])
BOOL n48gl_clipctl;   // VK_EXT_depth_clip_control is enabled on the device (OpenGL clip space, z in [-w, w])
_Atomic int n48gl_live;   // Tentative declaration of the flag n48_glrefl_impl.inc defines (a process that uses the OpenGL renderer)
#include "n48_gl109_early.inc"
char n48ios_mutable_key;  // Associated @YES on an IOSurface texture whose Vulkan image has MUTABLE_FORMAT (GL processes, PixelFormatView usage)

NSError *n48_err(NSInteger code, NSString *msg) {
    return [NSError errorWithDomain:@"Navi48Metal" code:code userInfo:@{ NSLocalizedDescriptionKey: msg }];
}

BOOL n48_dyncache_on(void) {
    static _Atomic int st; int v = atomic_load(&st);
    if (!v) { v = access("/private/tmp/n48m-nodyncache", F_OK) == 0 ? 2 : 1; atomic_store(&st, v); }
    return v == 1;
}

// ---------------------------------------------------------------------------------------------------------------
// native #12 bundle work (lag investigation).
// T1: cheap always-on timing, aggregated per process and drained every 10 s by one timer (no per-event logging). All values ns.
//   spv   = n48_spv_lookup (sha256 + spvcache file read + meta)       shm  = vkCreateShaderModule
//   gfx   = vkCreateGraphicsPipelines   cmp = vkCreateComputePipelines   imp = IOSurface / NoCopy import (vkGetMemoryHostPointerProperties..vkAllocateMemory)
//   enc   = command buffer CPU time, creation (begin) to submit entry (includes app think time between encoders)
//   gpu   = submit -> fence signalled, seen by the completion thread (a lower bound on queueing: the completion queue is SERIAL, so it also holds
//           the head-of-line wait behind earlier fences)          wake = dispatch_async enqueue -> block start on the serial completion queue
//   qlk   = time blocked acquiring N48R.qlock (every acquisition is timed, contended or not)
//   fgap  = gap between submits of consecutive "frame" command buffers (those that wrote a display surface: the D-copy identification)
//   fgpu  = submit -> fence for frame command buffers
// T2: a VkPipelineCache created at device open from /private/var/tmp (or /private/tmp) and saved there (WindowServer only).
// ---------------------------------------------------------------------------------------------------------------
struct T1_s T1;
_Atomic uint64_t n48_t1_frames, n48_t1_lastframe, n48_pipes_new;
void n48_qlock(void) { uint64_t t_ = n48_now(); pthread_mutex_lock(&(N48R.qlock)); n48t_add(&T1.qlk, n48_now() - t_); }

static struct { char path[300]; uint8_t key[32], uuid[16]; uint32_t vendor, device; BOOL save; uint64_t lastHash, savedPipes; pthread_mutex_t mu; } N48PC = { .mu = PTHREAD_MUTEX_INITIALIZER };

static void n48_pc_derive_key(void) {
    NSBundle *b = [NSBundle bundleForClass:[Navi48Device class]];
    NSString *ver = [b objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"?";
    NSString *lib = [[b resourcePath] stringByAppendingPathComponent:@"libvulkan_radeon.dylib"];
    struct stat st; long long sz = 0, mt = 0; if (stat(lib.UTF8String, &st) == 0) { sz = st.st_size; mt = st.st_mtimespec.tv_sec; }
    NSString *k = [NSString stringWithFormat:@"navi48metal|%@|%s %s|%lld|%lld", ver, __DATE__, __TIME__, sz, mt];
    CC_SHA256(k.UTF8String, (CC_LONG)strlen(k.UTF8String), N48PC.key);
}
// Called from n48_radv_open_once after the device exists (class lock held). Never fails the open: no cache = pipelines compile as before.
static void n48_pc_open(const VkPhysicalDeviceProperties *pp) {
    if (!vkCreatePipelineCache || !vkGetPipelineCacheData) { N48LOG("T2 pipeline cache: entry points not exposed by RADV, running without"); return; }
    if (access("/private/tmp/n48m-nopcache", F_OK) == 0 || (n48_allow() && getenv("N48M_NOPCACHE"))) { N48LOG("T2 pipeline cache: disabled (kill file /private/tmp/n48m-nopcache or N48M_NOPCACHE)"); return; }
    memcpy(N48PC.uuid, pp->pipelineCacheUUID, 16); N48PC.vendor = pp->vendorID; N48PC.device = pp->deviceID; n48_pc_derive_key();
    // GPU-apps G4: WindowServer and N48M_ALLOW root tools use /private/var/tmp/n48m-pipecache.bin as before; any other (admitted application) process uses a file of its OWN under the
    // user's cache directory (confstr _CS_DARWIN_USER_CACHE_DIR, the one cache directory a sandboxed GPU process may write) and has NO cache if that directory is unavailable (n48_gate.h).
    const int pcls = n48g_class(n48_is_ws(), n48_allow());
    char ucd[1024]; ucd[0] = 0;
    if (pcls == N48G_CLASS_OTHER) { const size_t cn = confstr(_CS_DARWIN_USER_CACHE_DIR, ucd, sizeof ucd); if (cn == 0 || cn > sizeof ucd) ucd[0] = 0; }
    // roadmap-4k160 Metal 35 (B3): Chromium's GPU sandbox (gpu.sb) lets the process READ the user cache directory but not write
    // it, so every save failed ("save ... FAILED (errno 1)") and Edge compiled every pipeline again at each start. Same rule as
    // the translation cache (Metal 33/34): when the directory fails the real write probe, use <user temp>/TemporaryItems/
    // (the one place gpu.sb lets a GPU process create, write, rename and unlink files). Unchanged when the directory is writable.
    BOOL pcReadOnly = NO;
    if (pcls == N48G_CLASS_OTHER && ucd[0] && !n48x_dir_writable(ucd)) {
        char tdir[1024], base[1100]; const size_t tn = confstr(_CS_DARWIN_USER_TEMP_DIR, tdir, sizeof tdir);
        if (tn > 0 && tn <= sizeof tdir && n48x_sandbox_cache_base(base, sizeof base, tdir) && n48x_mkdir_checked(base) == 0 && n48x_dir_writable(base) && strlen(base) < sizeof ucd) {
            N48LOG("T2 pipeline cache: the user cache directory %s is not writable in this process (sandbox?): using %s", ucd, base);
            snprintf(ucd, sizeof ucd, "%s", base);
        } else { pcReadOnly = YES; N48LOG("T2 pipeline cache: the user cache directory %s is not writable and there is no TemporaryItems fallback: load only, no save", ucd); }
    }
    const char *envdir = (n48_allow() && getenv("N48M_PCACHE_DIR")) ? getenv("N48M_PCACHE_DIR") : NULL;
    const int vtw = (pcls != N48G_CLASS_OTHER) ? (access("/private/var/tmp", W_OK) == 0) : 0;
    if (!n48g_pcache_path(N48PC.path, sizeof N48PC.path, pcls, envdir, vtw, ucd, getprogname())) { N48LOG("T2 pipeline cache: no cache directory for this process (user cache dir unavailable), running without"); return; }
    N48PC.save = (n48g_pcache_save(pcls, (n48_allow() && getenv("N48M_PCACHE_SAVE")) ? 1 : 0) && !pcReadOnly) ? YES : NO;   // (B3) no repeated failing saves   // WindowServer and an application write (its own file); a root tool only with N48M_PCACHE_SAVE: its file would block WindowServer's rename in the sticky dir
    char marker[sizeof N48PC.path + 16]; snprintf(marker, sizeof marker, "%s.loading", N48PC.path);
    // The WindowServer file lives in /private/var/tmp, where any local user can create files. Only a file this process's own
    // user (or root) made counts, for the marker and for the cache itself: a marker planted by somebody else made WindowServer
    // delete its cache, and a planted cache file with a copied header was handed to RADV as compiled pipelines.
    struct stat mst;
    if (lstat(marker, &mst) == 0) {
        if (S_ISREG(mst.st_mode) && (mst.st_uid == geteuid() || mst.st_uid == 0)) { unlink(N48PC.path); unlink(marker); N48LOG("T2 pipeline cache: a previous load never finished (%s present): cache file discarded", marker); }
        else N48LOG("T2 pipeline cache: %s is not this user's own file (owner %u): ignored", marker, (unsigned)mst.st_uid);
    }
    void *buf = NULL; size_t flen = 0; const void *payload = NULL; size_t plen = 0; int c = -1;
    int fd = open(N48PC.path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        struct stat st;
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && (st.st_uid == geteuid() || st.st_uid == 0) && (st.st_mode & 022) == 0 && st.st_size > 0 && (uint64_t)st.st_size <= N48PC_MAX_PAYLOAD + sizeof(n48pc_hdr) && (buf = malloc((size_t)st.st_size))) {
            size_t got = 0; while (got < (size_t)st.st_size) { ssize_t n = read(fd, (char *)buf + got, (size_t)st.st_size - got); if (n <= 0) break; got += (size_t)n; }
            flen = got;
        }
        close(fd);
        if (buf) { c = n48pc_check(buf, flen, N48PC.key, N48PC.uuid, N48PC.vendor, N48PC.device, &payload, &plen);
                   if (c) { N48LOG("T2 pipeline cache: %s ignored: %s", N48PC.path, n48pc_why(c)); payload = NULL; plen = 0; } }
        else N48LOG("T2 pipeline cache: %s unreadable/empty/oversized, or not this user's own regular file, ignored", N48PC.path);
    } else N48LOG("T2 pipeline cache: no file %s yet (cold start; saving %s)", N48PC.path, N48PC.save ? "ON" : "OFF in this process");
    VkPipelineCacheCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, .initialDataSize = plen, .pInitialData = payload };
    int mk = -1; if (payload) mk = open(marker, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    uint64_t t0 = n48_now();
    VkResult r = vkCreatePipelineCache(N48R.dev, &ci, NULL, &N48R.pc);
    uint64_t dt = n48_now() - t0;
    if (mk >= 0) { close(mk); unlink(marker); }
    if (r != VK_SUCCESS && payload) {   // RADV refused the data: start empty
        N48LOG("T2 pipeline cache: vkCreatePipelineCache(initialData %zu B) = %d, retrying empty", plen, r);
        ci.initialDataSize = 0; ci.pInitialData = NULL; payload = NULL; r = vkCreatePipelineCache(N48R.dev, &ci, NULL, &N48R.pc);
    }
    if (r != VK_SUCCESS) { N48R.pc = VK_NULL_HANDLE; N48LOG("T2 pipeline cache: vkCreatePipelineCache = %d, running without", r); free(buf); return; }
    if (payload) N48PC.lastHash = n48pc_fnv(payload, plen);
    N48LOG("T2 pipeline cache: %p created from %s in %.2f ms (initialData %zu B%s); key %02x%02x%02x%02x uuid %02x%02x%02x%02x", (void *)N48R.pc, N48PC.path, (double)dt / 1e6, plen, payload ? ", ACCEPTED" : ", none",
           N48PC.key[0], N48PC.key[1], N48PC.key[2], N48PC.key[3], N48PC.uuid[0], N48PC.uuid[1], N48PC.uuid[2], N48PC.uuid[3]);
    free(buf);
}
static void n48_pc_save(const char *why) {
    if (!N48R.ok || !N48R.pc || !N48PC.save || !N48PC.path[0]) return;
    uint64_t np = atomic_load(&n48_pipes_new);
    pthread_mutex_lock(&N48PC.mu);
    if (np == N48PC.savedPipes) { pthread_mutex_unlock(&N48PC.mu); return; }
    N48PC.savedPipes = np;   // retried only when another pipeline appears (no log spam on a persistent write failure)
    uint64_t t0 = n48_now(); size_t sz = 0; uint8_t *buf = NULL;
    if (vkGetPipelineCacheData(N48R.dev, N48R.pc, &sz, NULL) == VK_SUCCESS && sz >= 32 && sz <= N48PC_MAX_PAYLOAD && (buf = malloc(sizeof(n48pc_hdr) + sz))) {
        VkResult r = vkGetPipelineCacheData(N48R.dev, N48R.pc, &sz, buf + sizeof(n48pc_hdr));
        if (r == VK_SUCCESS && n48pc_vk_header_ok(buf + sizeof(n48pc_hdr), sz, N48PC.uuid, N48PC.vendor, N48PC.device)) {
            uint64_t h = n48pc_fnv(buf + sizeof(n48pc_hdr), sz);
            if (h == N48PC.lastHash) { free(buf); pthread_mutex_unlock(&N48PC.mu); return; }   // nothing new in the cache
            n48pc_hdr hd; n48pc_fill(&hd, N48PC.key, N48PC.uuid, N48PC.vendor, N48PC.device, buf + sizeof hd, sz); memcpy(buf, &hd, sizeof hd);
            char tmp[sizeof N48PC.path + 24]; snprintf(tmp, sizeof tmp, "%s.tmp.%d", N48PC.path, (int)getpid());
            (void)unlink(tmp);   // our own leftover of an earlier process with this pid; somebody else's file stays and the open below fails
            int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644); BOOL ok = NO; int en = 0;
            if (fd >= 0) {
                size_t put = 0, tot = sizeof hd + sz; while (put < tot) { ssize_t n = write(fd, buf + put, tot - put); if (n <= 0) break; put += (size_t)n; }
                // Safari's GPU process may not call fsync (its sandbox answers EPERM), so its cache was never kept and every launch compiled every page's pipelines again. The header carries a
                // hash of the payload and the loader checks it: a file torn by a power loss is dropped, not used.
                ok = put == tot && (fsync(fd) == 0 || errno == EPERM); en = errno; close(fd);
                if (ok && rename(tmp, N48PC.path) != 0) { ok = NO; en = errno; }
                if (!ok) unlink(tmp);
            } else en = errno;
            if (ok) { N48PC.lastHash = h; N48LOG("T2 pipeline cache: SAVED %zu B to %s (%s; %llu pipelines created so far) in %.2f ms", sizeof hd + sz, N48PC.path, why, (unsigned long long)np, (double)(n48_now() - t0) / 1e6); }
            else N48LOG("T2 pipeline cache: save to %s FAILED (errno %d)", N48PC.path, en);
        } else N48LOG("T2 pipeline cache: vkGetPipelineCacheData = %d / header check failed, not saved", r);
    }
    free(buf);
    pthread_mutex_unlock(&N48PC.mu);
}
static void n48_pc_atexit(void) { n48_pc_save("exit"); }

static void n48_pool_latch(void);
static void n48_pool_tick(void);
static void n48_pool_report(unsigned tick);
static void n48_drawopt_latch(void);
static void n48_drawopt_report(unsigned tick);
static void n48_t1_report(void) {
    static unsigned tick;
    struct { const char *n; n48t_hist *h; n48t_snap s; } m[] = { { "spvcache_read", &T1.spv, {0} }, { "shader_module", &T1.shm, {0} }, { "gfx_pipeline", &T1.gfx, {0} }, { "comp_pipeline", &T1.cmp, {0} }, { "import", &T1.imp, {0} },
        { "cb_encode", &T1.enc, {0} }, { "cb_gpu(submit->done)", &T1.gpu, {0} }, { "completion_wake", &T1.wake, {0} }, { "qlock_wait", &T1.qlk, {0} }, { "frame_gap", &T1.fgap, {0} }, { "frame_gpu", &T1.fgpu, {0} } };
    unsigned any = 0; char line[640];
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) {
        n48t_take(m[i].h, &m[i].s);
        if (n48t_fmt(m[i].n, &m[i].s, line, sizeof line)) { any++; N48LOG("%s [%s pid %d, 10 s window]", line, getprogname(), (int)getpid()); }
    }
    uint64_t fr = atomic_exchange(&n48_t1_frames, 0);
    if (any || fr) N48LOG("T1 counts/10s [%s pid %d]: pipelines gfx=%llu comp=%llu imports=%llu command_buffers=%llu frames=%llu (frame = command buffer that wrote a display surface)", getprogname(), (int)getpid(),
        (unsigned long long)m[2].s.n, (unsigned long long)m[3].s.n, (unsigned long long)m[4].s.n, (unsigned long long)m[5].s.n, (unsigned long long)fr);
    else if (tick % 6 == 5) N48LOG("T1 idle: no pipeline/import/command buffer in the last 60 s [%s pid %d]", getprogname(), (int)getpid());
    n48_pool_report(tick);   // P1: one line when the pool is ON and something happened (nothing when OFF)
    n48_drawopt_report(tick);   // P5b: one line when the drawopt switch is ON and something happened (nothing when OFF)
    n48_m6_report();   // bundle 11: one line when the kernel latch navi48-m6 is ON (nothing when OFF)
    n48_pool_tick();
    n48_imp_report(tick); n48_imp_tick();   // P4
    n48sh_tick(tick);   // Shared VRAM shadows
    n48_led_report(tick);   // build 16 (P5 Step 0): the live-import ledger, one line per tick while any surface texture is alive
    if (++tick % 3 == 0) n48_pc_save("periodic");
}
static void n48_t1_start(void) {
    static dispatch_source_t src;
    if (src) return;
    src = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    dispatch_source_set_timer(src, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC), 10 * NSEC_PER_SEC, 500 * NSEC_PER_MSEC);
    dispatch_source_set_event_handler(src, ^{ n48_t1_report(); });
    dispatch_resume(src);
    atexit(n48_pc_atexit);
    N48LOG("T1 timing: summaries every 10 s (pid %d %s)", (int)getpid(), getprogname());
}
// N48M_TEST_OPEN_REFUSE=<n> (needs N48M_ALLOW): the first n open attempts fail like a refused N48N open, without touching Vulkan.
static BOOL n48_test_refuse(void) {
    static long left = -1;
    if (left < 0) { const char *e = getenv("N48M_TEST_OPEN_REFUSE"); left = (n48_allow() && e) ? atol(e) : 0; }
    if (left > 0) { left--; return YES; }
    return NO;
}
// One open attempt (#12 R4: the retry policy is in n48_radv_open). Returns YES when the RADV device + queue are up; on failure *err
// is set. Called with the class lock held.
static BOOL n48_radv_open_once(NSError **err) {
    {
        NSString *dir = [[NSBundle bundleForClass:[Navi48Device class]] resourcePath];
        NSString *path = [dir stringByAppendingPathComponent:@"libvulkan_radeon.dylib"];
        N48LOG("radv open: dlopen %s", path.UTF8String);
        void *h = dlopen(path.UTF8String, RTLD_NOW | RTLD_LOCAL);
        if (!h) { N48R.err = n48_err(1, [NSString stringWithFormat:@"dlopen %@: %s", path, dlerror()]); goto fail; }
        N48R.lib = h;
        n48_gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
        if (!n48_gipa) { N48R.err = n48_err(2, @"no vk_icdGetInstanceProcAddr in RADV"); goto fail; }
        {   // G6: an admitted APPLICATION opens its native connection on the accelerator (a sandboxed app may open user clients only on an IOAccelerator service); WindowServer and root tools keep Mesa's default and no
            // setter is called. Before vkCreateInstance: the connection is opened when the physical devices are enumerated. Fail closed: a RADV without the setter cannot be used for an application.
            const char *svcCls = n48g_mesa_service_for_class(n48g_class(n48_is_ws(), n48_allow()));
            if (svcCls) {
                int (*setSvc)(const char *) = (int (*)(const char *))dlsym(h, N48G_MESA_SETTER);
                if (!setSvc) { N48R.err = n48_err(7, @"no " N48G_MESA_SETTER " in RADV (an application needs the accelerator route)"); goto fail; }
                const int src = setSvc(svcCls);
                if (src != 0) { N48R.err = n48_err(7, [NSString stringWithFormat:@N48G_MESA_SETTER "(%s) = %d", svcCls, src]); goto fail; }
                N48LOG("radv open: application class: N48N is opened on %s", svcCls);
            }
        }
        n48_vkCreateInstance = (PFN_vkCreateInstance)n48_gipa(NULL, "vkCreateInstance");
        if (!n48_vkCreateInstance) { N48R.err = n48_err(3, @"no vkCreateInstance"); goto fail; }
        VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "navi48metal", .apiVersion = VK_API_VERSION_1_2 };
        VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
        {   // P5a: /private/tmp/n48m-nosam -> RADV_PERFTEST gains "nosam" (read by RADV at instance creation): command buffers and RADV's upload buffer go to GTT
            // (system memory, CPU-cached, GPU-snooped) instead of the BAR, whose uncached stores stalled radv_emit_* during desktop drags (P5 study, ws-p1.txt). Absent = unchanged.
            struct stat sb_;
            if (stat("/private/tmp/n48m-nosam", &sb_) == 0 || stat("/private/tmp/n48m-nosam-off", &sb_) != 0) {   //: DEFAULT ON (60 fps under drag measured); /private/tmp/n48m-nosam-off disables
                const char *pt = getenv("RADV_PERFTEST"); char v[256];
                snprintf(v, sizeof v, "%s%snosam", pt && *pt ? pt : "", pt && *pt ? "," : "");
                setenv("RADV_PERFTEST", v, 1);
                N48LOG("radv open: P5a /private/tmp/n48m-nosam present: RADV_PERFTEST=%s (command buffers in GTT)", v);
            }
        }
        VkResult r = n48_vkCreateInstance(&ici, NULL, &N48R.inst);
        if (r != VK_SUCCESS) { N48R.err = n48_err(4, [NSString stringWithFormat:@"vkCreateInstance = %d", r]); goto fail; }
#define X(n) n = (PFN_##n)n48_gipa(N48R.inst, #n); if (!n) N48LOG("radv: %s not exposed", #n);
        N48_VK_FUNCS(X)
#undef X
        uint32_t cnt = 1;
        r = vkEnumeratePhysicalDevices(N48R.inst, &cnt, &N48R.pd);
        if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || cnt == 0) {
            N48R.err = n48_err(5, [NSString stringWithFormat:@"vkEnumeratePhysicalDevices = %d count %u (N48N refused? root-only, exclusive)", r, cnt]);
            if (vkDestroyInstance && N48R.inst) { vkDestroyInstance(N48R.inst, NULL); N48R.inst = VK_NULL_HANDLE; }   // a retry starts from a fresh instance
            goto fail;
        }
        VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(N48R.pd, &pp);
        N48LOG("radv: physical device %s", pp.deviceName);
        uint32_t nq = 0; vkGetPhysicalDeviceQueueFamilyProperties(N48R.pd, &nq, NULL);
        VkQueueFamilyProperties qf[16]; if (nq > 16) nq = 16;
        vkGetPhysicalDeviceQueueFamilyProperties(N48R.pd, &nq, qf);
        uint32_t qfi = 0; for (; qfi < nq; qfi++) if (qf[qfi].queueFlags & VK_QUEUE_GRAPHICS_BIT) break;
        if (qfi == nq) { N48R.err = n48_err(6, @"no graphics queue family"); goto fail; }
        N48R.qfi = qfi;
        float prio = 1.0f;
        VkDeviceQueueCreateInfo dq = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qfi, .queueCount = 1, .pQueuePriorities = &prio };
        VkPhysicalDeviceFeatures pf; vkGetPhysicalDeviceFeatures(N48R.pd, &pf);
        // translated AIR uses Int64 (10a); 11e: storage images are translated with format Unknown + Read/WriteWithoutFormat (add-air.py)
        VkPhysicalDeviceFeatures ef = { .shaderInt64 = pf.shaderInt64, .fragmentStoresAndAtomics = pf.fragmentStoresAndAtomics, .shaderStorageImageReadWithoutFormat = pf.shaderStorageImageReadWithoutFormat,
                                        .shaderStorageImageWriteWithoutFormat = pf.shaderStorageImageWriteWithoutFormat,
                                        .depthBiasClamp = pf.depthBiasClamp,   // bundle 10: setDepthBias:slopeScale:clamp:
                                        .occlusionQueryPrecise = pf.occlusionQueryPrecise,   // build 18 (P2): Counting visibility mode
                                        .dualSrcBlend = pf.dualSrcBlend };   // roadmap-4k160 Metal 33: Source1* blend factors (Dawn enables DualSourceBlending on every Mac)
        if (n48_m3_status() == N48M3_ENABLED) { ef.tessellationShader = pf.tessellationShader; n48_tess_enabled = ef.tessellationShader && ef.shaderInt64; }
        if (!n48_is_ws()) {
            ef.textureCompressionBC = pf.textureCompressionBC;
            ef.drawIndirectFirstInstance = pf.drawIndirectFirstInstance;
            N48R.bcEnabled = ef.textureCompressionBC;
            N48R.indirectFirstInstance = ef.drawIndirectFirstInstance;
        }
        N48LOG("radv: apiVersion %u.%u shaderInt64 supported %u, storage image read/write without format %u/%u", VK_API_VERSION_MAJOR(pp.apiVersion), VK_API_VERSION_MINOR(pp.apiVersion), pf.shaderInt64,
               pf.shaderStorageImageReadWithoutFormat, pf.shaderStorageImageWriteWithoutFormat);
        N48R.lim = pp.limits; N48R.dbClamp = pf.depthBiasClamp ? YES : NO; N48R.dualSrc = pf.dualSrcBlend ? YES : NO;
        N48R.occPrecise = pf.occlusionQueryPrecise ? YES : NO;
        N48R.occOK = (vkCreateQueryPool && vkDestroyQueryPool && vkCmdResetQueryPool && vkCmdBeginQuery && vkCmdEndQuery && vkGetQueryPoolResults && vkGetFenceStatus) ? YES : NO;   // build 18 (P2)
        {   // bundle 10: what the device offers for depth/stencil and MSAA (each depth texture / pipeline checks these again before it uses a format)
            static const VkFormat dsf[4] = { VK_FORMAT_D16_UNORM, VK_FORMAT_D32_SFLOAT, VK_FORMAT_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT };
            for (int i = 0; i < 4 && vkGetPhysicalDeviceFormatProperties; i++) { VkFormatProperties fp0 = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd, dsf[i], &fp0);
                N48LOG("radv: depth/stencil format %d optimal features 0x%x (sampled %d, depth/stencil attachment %d)%s", (int)dsf[i], fp0.optimalTilingFeatures, (fp0.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0,
                       (fp0.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0, (fp0.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) ? "" : ": depth textures / pipelines of this format are refused"); }
            N48LOG("radv: framebuffer sample counts color 0x%x depth 0x%x stencil 0x%x; depthBiasClamp %d", pp.limits.framebufferColorSampleCounts, pp.limits.framebufferDepthSampleCounts, pp.limits.framebufferStencilSampleCounts, pf.depthBiasClamp);
        }
        BOOL pushOffered = NO;
        // 11e-2: measure what RADV offers for framebuffer fetch (logged once per process; the design choice is recorded in NATIVE-S4-M11.md).
        {
            uint32_t ne = 0; vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &ne, NULL);
            VkExtensionProperties *ex = calloc(ne ? ne : 1, sizeof *ex); vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &ne, ex);
            NSMutableString *all = [NSMutableString string];
            for (uint32_t i = 0; i < ne; i++) [all appendFormat:@"%s ", ex[i].extensionName];
            N48LOG("radv: %u device extensions (listed in chunks):", ne);
            for (NSUInteger o = 0; o < all.length; o += 600) N48LOG("radv: ext[%lu]: %s", (unsigned long)o, [all substringWithRange:NSMakeRange(o, MIN((NSUInteger)600, all.length - o))].UTF8String);
            BOOL hasRO = NO, hasLR = NO, hasFL = NO, hasDR = NO;
            for (uint32_t i = 0; i < ne; i++) {
                if (!strcmp(ex[i].extensionName, VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME)) N48R.hostExt = YES;
                pushOffered |= !strcmp(ex[i].extensionName, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
                hasRO |= !strcmp(ex[i].extensionName, "VK_EXT_rasterization_order_attachment_access") || !strcmp(ex[i].extensionName, "VK_ARM_rasterization_order_attachment_access");
                hasLR |= !strcmp(ex[i].extensionName, "VK_KHR_dynamic_rendering_local_read");
                hasFL |= !strcmp(ex[i].extensionName, "VK_EXT_attachment_feedback_loop_layout");
                hasDR |= !strcmp(ex[i].extensionName, "VK_KHR_dynamic_rendering");
            }
            free(ex);
            VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT fro = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_FEATURES_EXT };
            VkPhysicalDeviceDynamicRenderingLocalReadFeaturesKHR flr = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES_KHR, .pNext = &fro };
            VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &flr };
            if (vkGetPhysicalDeviceFeatures2) vkGetPhysicalDeviceFeatures2(N48R.pd, &f2);
            N48LOG("radv: framebuffer-fetch support: rasterization_order_attachment_access ext %d (color feature %d, depth %d, stencil %d); dynamic_rendering_local_read ext %d (feature %d); attachment_feedback_loop_layout ext %d; dynamic_rendering ext %d; classic render-pass input attachments: core 1.0",
                   hasRO, fro.rasterizationOrderColorAttachmentAccess, fro.rasterizationOrderDepthAttachmentAccess, fro.rasterizationOrderStencilAttachmentAccess, hasLR, flr.dynamicRenderingLocalRead, hasFL, hasDR);
        }
        const char *devExts[32] = { VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME };
        VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dq, .pEnabledFeatures = &ef,
                                   .enabledExtensionCount = N48R.hostExt ? 1 : 0, .ppEnabledExtensionNames = devExts };
        // Metal 52 BEGIN device_features: Metal 3 groundwork, step A. With the switch on (never in WindowServer) the device also gets the
        // Vulkan 1.2 features the translator's argument-buffer lowering needs, each only if RADV offers it (n48_m3.h). Switch off: no
        // chain is attached and the call below is the one Metal 50 makes.
        VkPhysicalDeviceVulkan12Features want12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
        N48R.m3 = n48m3_plan_make(N48M3_DISABLED, NULL);
        if (n48_m3_status() == N48M3_ENABLED && vkGetPhysicalDeviceFeatures2) {
            // M58: leave the core feature request and extension list byte-for-byte equivalent when off.
            ef.vertexPipelineStoresAndAtomics = pf.vertexPipelineStoresAndAtomics;
            N48R.m3ReadFormatless = ef.shaderStorageImageReadWithoutFormat;
            N48R.m3WriteFormatless = ef.shaderStorageImageWriteWithoutFormat;
            N48R.m3VertexStores = ef.vertexPipelineStoresAndAtomics;
            N48R.m3FragmentStores = ef.fragmentStoresAndAtomics;
            uint32_t nx = 0;
            if (vkEnumerateDeviceExtensionProperties && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &nx, NULL) == VK_SUCCESS) {
                VkExtensionProperties *xs = calloc(nx, sizeof *xs);
                if (xs && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &nx, xs) == VK_SUCCESS)
                    for (uint32_t i = 0; i < nx; i++) if (!strcmp(xs[i].extensionName, VK_KHR_FORMAT_FEATURE_FLAGS_2_EXTENSION_NAME)) N48R.m3FormatFlags2 = YES;
                free(xs);
            }
            if (N48R.m3FormatFlags2) {
                devExts[dci.enabledExtensionCount++] = VK_KHR_FORMAT_FEATURE_FLAGS_2_EXTENSION_NAME;
                n48_m3_format_properties = (PFN_vkGetPhysicalDeviceFormatProperties2)n48_gipa(N48R.inst, "vkGetPhysicalDeviceFormatProperties2");
            }
            N48R.m3Limits.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES;
            VkPhysicalDeviceProperties2 ip = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &N48R.m3Limits };
            if (vkGetPhysicalDeviceProperties2) vkGetPhysicalDeviceProperties2(N48R.pd, &ip);
            VkPhysicalDeviceVulkan12Features have12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
            VkPhysicalDeviceFeatures2 q2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &have12 };
            vkGetPhysicalDeviceFeatures2(N48R.pd, &q2);
            const struct n48m3_features offer = { have12.bufferDeviceAddress, have12.runtimeDescriptorArray, have12.shaderSampledImageArrayNonUniformIndexing,
                have12.shaderStorageImageArrayNonUniformIndexing, have12.descriptorBindingPartiallyBound, have12.descriptorBindingVariableDescriptorCount,
                have12.descriptorBindingSampledImageUpdateAfterBind, have12.descriptorBindingStorageImageUpdateAfterBind,
                have12.descriptorBindingUpdateUnusedWhilePending, have12.scalarBlockLayout,
                have12.shaderUniformTexelBufferArrayNonUniformIndexing, have12.descriptorBindingUniformTexelBufferUpdateAfterBind };
            N48R.m3 = n48m3_plan_make(N48M3_ENABLED, &offer);
            const struct n48m3_features *e = &N48R.m3.enable;
            want12.bufferDeviceAddress = e->bufferDeviceAddress; want12.runtimeDescriptorArray = e->runtimeDescriptorArray;
            want12.shaderSampledImageArrayNonUniformIndexing = e->shaderSampledImageArrayNonUniformIndexing;
            want12.shaderStorageImageArrayNonUniformIndexing = e->shaderStorageImageArrayNonUniformIndexing;
            want12.descriptorBindingPartiallyBound = e->descriptorBindingPartiallyBound;
            want12.descriptorBindingVariableDescriptorCount = e->descriptorBindingVariableDescriptorCount;
            want12.descriptorBindingSampledImageUpdateAfterBind = e->descriptorBindingSampledImageUpdateAfterBind;
            want12.descriptorBindingStorageImageUpdateAfterBind = e->descriptorBindingStorageImageUpdateAfterBind;
            want12.descriptorBindingUpdateUnusedWhilePending = e->descriptorBindingUpdateUnusedWhilePending;
            want12.scalarBlockLayout = e->scalarBlockLayout;
            want12.shaderUniformTexelBufferArrayNonUniformIndexing = e->shaderUniformTexelBufferArrayNonUniformIndexing;   // Metal 295
            want12.descriptorBindingUniformTexelBufferUpdateAfterBind = e->descriptorBindingUniformTexelBufferUpdateAfterBind;
            want12.descriptorIndexing = N48R.m3.bindless ? VK_TRUE : VK_FALSE;
            if (!n48_is_ws() && n48amp263_on()) { want12.shaderOutputLayer = have12.shaderOutputLayer; n48amp263_layer = have12.shaderOutputLayer; }
            N48LOG("radv: Metal 3 switch on: device address offered %u, runtime arrays %u, non-uniform sampled %u, partially bound %u, update after bind %u, scalar layout %u -> addresses %d, resource-ID arrays %d",
                   have12.bufferDeviceAddress, have12.runtimeDescriptorArray, have12.shaderSampledImageArrayNonUniformIndexing, have12.descriptorBindingPartiallyBound,
                   have12.descriptorBindingSampledImageUpdateAfterBind, have12.scalarBlockLayout, N48R.m3.addresses, N48R.m3.bindless);
        }
        if (N48R.m3.any) dci.pNext = &want12;
        // Metal 52 END device_features
        // Metal 88 BEGIN gl_clip (reviewer): OpenGL's clip space has z in [-w, w]; pipelines of the OpenGL-on-Metal renderer ask for it
        // through VK_EXT_depth_clip_control (card: gl_FragCoord.z read 0 instead of 0.5 without it). Applications only, and only when RADV
        // offers the extension AND the feature; nothing else about the device changes.
        VkPhysicalDeviceDepthClipControlFeaturesEXT glClipF = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_CONTROL_FEATURES_EXT };
        if (!n48_is_ws() && vkGetPhysicalDeviceFeatures2 && vkEnumerateDeviceExtensionProperties) {
            uint32_t gn = 0; BOOL gHas = NO;
            if (vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &gn, NULL) == VK_SUCCESS && gn && gn <= 4096) {
                VkExtensionProperties *gx = calloc(gn, sizeof *gx);
                if (gx && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &gn, gx) == VK_SUCCESS)
                    for (uint32_t i = 0; i < gn; i++) gHas |= !strcmp(gx[i].extensionName, VK_EXT_DEPTH_CLIP_CONTROL_EXTENSION_NAME);
                free(gx);
            }
            if (gHas) {
                VkPhysicalDeviceFeatures2 gq = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &glClipF };
                vkGetPhysicalDeviceFeatures2(N48R.pd, &gq);
                if (glClipF.depthClipControl) {
                    devExts[dci.enabledExtensionCount++] = VK_EXT_DEPTH_CLIP_CONTROL_EXTENSION_NAME;
                    glClipF.pNext = (void *)dci.pNext; dci.pNext = &glClipF; n48gl_clipctl = YES;
                }
            }
        }
        // Metal 88 END gl_clip
        // Metal 254 BEGIN bary: VK_KHR_fragment_shader_barycentric. The translator already lowers [[barycentric_coord]] (and center_no_perspective) to
        // BaryCoordKHR / BaryCoordNoPerspKHR and the card drew them right (suite m3_barycentric) without the extension enabled; the device now enables it
        // properly and answers supportsShaderBarycentricCoordinates YES. Applications with the Metal 3 switch only, when RADV offers the extension AND the
        // feature; /private/tmp/n48m-nobary254 keeps the old device (and the old NO).
        VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR baryF = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_BARYCENTRIC_FEATURES_KHR };
        if (!n48_is_ws() && n48_m3_status() == N48M3_ENABLED && vkGetPhysicalDeviceFeatures2 && vkEnumerateDeviceExtensionProperties && access("/private/tmp/n48m-nobary254", F_OK) != 0) {
            uint32_t bn = 0; BOOL bHas = NO;
            if (vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &bn, NULL) == VK_SUCCESS && bn && bn <= 4096) {
                VkExtensionProperties *bx = calloc(bn, sizeof *bx);
                if (bx && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &bn, bx) == VK_SUCCESS)
                    for (uint32_t i = 0; i < bn; i++) bHas |= !strcmp(bx[i].extensionName, VK_KHR_FRAGMENT_SHADER_BARYCENTRIC_EXTENSION_NAME);
                free(bx);
            }
            if (bHas) {
                VkPhysicalDeviceFeatures2 bq = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &baryF };
                vkGetPhysicalDeviceFeatures2(N48R.pd, &bq);
                if (baryF.fragmentShaderBarycentric && dci.enabledExtensionCount + 1 <= 32) {
                    devExts[dci.enabledExtensionCount++] = VK_KHR_FRAGMENT_SHADER_BARYCENTRIC_EXTENSION_NAME;
                    baryF.fragmentShaderBarycentric = VK_TRUE; baryF.pNext = (void *)dci.pNext; dci.pNext = &baryF; n48bary_on = YES;
                }
            }
            N48LOG("Metal 254: fragment barycentrics %s (extension offered %d, feature %u)", n48bary_on ? "ON (VK_KHR_fragment_shader_barycentric)" : "off", bHas, baryF.fragmentShaderBarycentric);
        }
        // Metal 254 END bary
        // Metal 256 BEGIN rog: VK_EXT_fragment_shader_interlock. The translator wraps a fragment shader whose texture / buffer carries
        // [[raster_order_group]] in OpBegin/EndInvocationInterlockEXT (PixelInterlockOrderedEXT); the device enables the pixel interlock
        // and answers areRasterOrderGroupsSupported YES. Applications with the Metal 3 switch only; /private/tmp/n48m-norog256 = old device.
        VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT rogF = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT };
        if (!n48_is_ws() && n48_m3_status() == N48M3_ENABLED && vkGetPhysicalDeviceFeatures2 && vkEnumerateDeviceExtensionProperties && access("/private/tmp/n48m-norog256", F_OK) != 0) {
            uint32_t rn = 0; BOOL rHas = NO;
            if (vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &rn, NULL) == VK_SUCCESS && rn && rn <= 4096) {
                VkExtensionProperties *rx = calloc(rn, sizeof *rx);
                if (rx && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &rn, rx) == VK_SUCCESS)
                    for (uint32_t i = 0; i < rn; i++) rHas |= !strcmp(rx[i].extensionName, VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME);
                free(rx);
            }
            if (rHas) {
                VkPhysicalDeviceFeatures2 rq = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &rogF };
                vkGetPhysicalDeviceFeatures2(N48R.pd, &rq);
                if (rogF.fragmentShaderPixelInterlock && dci.enabledExtensionCount + 1 <= 32) {
                    devExts[dci.enabledExtensionCount++] = VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME;
                    rogF.fragmentShaderSampleInterlock = VK_FALSE; rogF.fragmentShaderShadingRateInterlock = VK_FALSE;
                    rogF.pNext = (void *)dci.pNext; dci.pNext = &rogF; n48rog_on = YES;
                }
            }
            N48LOG("Metal 256: raster order groups %s (extension offered %d, pixel interlock %u)", n48rog_on ? "ON (VK_EXT_fragment_shader_interlock)" : "off", rHas, rogF.fragmentShaderPixelInterlock);
        }
        // Metal 256 END rog
        // Metal 257 BEGIN sp: VK_EXT_sample_locations (no feature structure) for programmable sample positions (MTLRenderPassDescriptor
        // setSamplePositions:count:). /private/tmp/n48m-nosp257 = old device (and the old NO).
        if (!n48_is_ws() && n48_m3_status() == N48M3_ENABLED && vkEnumerateDeviceExtensionProperties && access("/private/tmp/n48m-nosp257", F_OK) != 0) {
            uint32_t sn = 0; BOOL sHas = NO;
            if (vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &sn, NULL) == VK_SUCCESS && sn && sn <= 4096) {
                VkExtensionProperties *sx = calloc(sn, sizeof *sx);
                if (sx && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &sn, sx) == VK_SUCCESS)
                    for (uint32_t i = 0; i < sn; i++) sHas |= !strcmp(sx[i].extensionName, VK_EXT_SAMPLE_LOCATIONS_EXTENSION_NAME);
                free(sx);
            }
            if (sHas && dci.enabledExtensionCount + 1 <= 32) { devExts[dci.enabledExtensionCount++] = VK_EXT_SAMPLE_LOCATIONS_EXTENSION_NAME; n48sp_on = YES; }
            N48LOG("Metal 257: programmable sample positions %s (extension offered %d)", n48sp_on ? "ON (VK_EXT_sample_locations)" : "off", sHas);
        }
        // Metal 257 END sp
        // Metal 202 BEGIN a8k: VK_KHR_maintenance5 (+ VK_KHR_dynamic_rendering, its dependency below Vulkan 1.3) for VK_FORMAT_A8_UNORM_KHR. Only the
        // extensions are enabled (no feature structure): nothing else about the device changes. Applications only; /private/tmp/n48m-noa8k keeps the old device.
        if (!n48_is_ws() && vkEnumerateDeviceExtensionProperties && vkGetPhysicalDeviceFormatProperties && access("/private/tmp/n48m-noa8k", F_OK) != 0) {
            uint32_t an = 0; BOOL m5 = NO, dr = NO;
            if (vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &an, NULL) == VK_SUCCESS && an && an <= 4096) {
                VkExtensionProperties *ax = calloc(an, sizeof *ax);
                if (ax && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &an, ax) == VK_SUCCESS)
                    for (uint32_t i = 0; i < an; i++) { m5 |= !strcmp(ax[i].extensionName, "VK_KHR_maintenance5"); dr |= !strcmp(ax[i].extensionName, "VK_KHR_dynamic_rendering"); }
                free(ax);
            }
            VkFormatProperties ap = { 0 }; vkGetPhysicalDeviceFormatProperties(N48R.pd, (VkFormat)1000470001, &ap);
            const VkFormatFeatureFlags an8 = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            if (m5 && (ap.optimalTilingFeatures & an8) == an8 && dci.enabledExtensionCount + 2 <= 32) {
                devExts[dci.enabledExtensionCount++] = "VK_KHR_maintenance5";
                if (dr) devExts[dci.enabledExtensionCount++] = "VK_KHR_dynamic_rendering";
                n48a8k_dev = YES;
            }
            N48LOG("Metal 202: A8Unorm render targets %s (maintenance5 %d, dynamic_rendering %d, A8_UNORM_KHR optimal features 0x%x)", n48a8k_dev ? "ON (VK_FORMAT_A8_UNORM_KHR)" : "off", m5, dr, ap.optimalTilingFeatures);
        }
        // Metal 202 END a8k
        if (!n48_is_ws()) { ef.samplerAnisotropy = pf.samplerAnisotropy; n48m145_aniso = ef.samplerAnisotropy ? YES : NO; }   // Before the blocks below, which copy ef
        if (!n48_is_ws() && access("/private/tmp/n48m-nominlod261", F_OK) != 0) ef.shaderResourceMinLod = pf.shaderResourceMinLod;   // min_lod_clamp (SPIR-V MinLod)
        // Metal 260 BEGIN ps: sparse binding + sparse buffer residency for Metal 4 placement sparse buffers (kernel 0.1.126+ maps PRT ranges).
        // Applications only, only when the queue family binds sparse; kill file /private/tmp/n48m-nops260. One independent retry below.
        if (!n48_is_ws() && access("/private/tmp/n48m-nops260", F_OK) != 0 && pf.sparseBinding && pf.sparseResidencyBuffer) {
            uint32_t qn = 0; VkQueueFamilyProperties qp[16]; vkGetPhysicalDeviceQueueFamilyProperties(N48R.pd, &qn, NULL); if (qn > 16) qn = 16;
            vkGetPhysicalDeviceQueueFamilyProperties(N48R.pd, &qn, qp);
            if (dq.queueFamilyIndex < qn && (qp[dq.queueFamilyIndex].queueFlags & VK_QUEUE_SPARSE_BINDING_BIT)) { ef.sparseBinding = VK_TRUE; ef.sparseResidencyBuffer = VK_TRUE; n48ps_dev = YES; }
            if (n48ps_dev && access("/private/tmp/n48m-nopst261", F_OK) != 0) {   // Textures too
                if (pf.sparseResidencyImage2D) { ef.sparseResidencyImage2D = VK_TRUE; n48ps_img = YES; }
                if (pf.sparseResidencyImage3D) ef.sparseResidencyImage3D = VK_TRUE;
                if (pf.shaderResourceResidency) { ef.shaderResourceResidency = VK_TRUE; n48ps_res = YES; }
            }
            N48LOG("Metal 260: sparse binding %s (queue family %u flags 0x%x)", n48ps_dev ? "requested" : "off", dq.queueFamilyIndex, dq.queueFamilyIndex < qn ? qp[dq.queueFamilyIndex].queueFlags : 0u);
        }
        // Metal 260 END ps
        #include "n48_gl92_device.inc"
        #include "n48_gl108_device.inc"
        #include "n48_gl109_device.inc"
        n48ctr_prepare_device(&dci,devExts); // M77: enumerate calibrated timestamps outside WS
        #include "n48_m4index99_device.inc"
        #include "n48_m4render103_device.inc"
        const void *rtNext0 = dci.pNext; const uint32_t rtExt0 = dci.enabledExtensionCount;   // reviewer: what the device was created with until Metal 74
        n48_rt_prepare(&dci,devExts); // M72: gated native ray-query features
        // Device creation can precede GLD's first call. Append last so a retry restores
        // the exact feature/extension chain the other optional paths negotiated.
        BOOL pushEnabled = pushOffered && !n48_is_ws() && vkGetDeviceProcAddr &&
            dci.enabledExtensionCount < sizeof devExts / sizeof *devExts && access("/private/tmp/n48m-noglpush", F_OK) != 0;
        if (pushEnabled) devExts[dci.enabledExtensionCount++] = VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME;
        n48gl109_chain(&dci,NO,VK_SUCCESS);
        r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        if (r != VK_SUCCESS && pushEnabled) {
            pushEnabled = NO;
            dci.enabledExtensionCount--;
            r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        }
        if (r != VK_SUCCESS && n48rt_enabled) {   // reviewer: the ray-query request must never cost a Metal 3 application its device
            N48LOG("Metal 72: vkCreateDevice = %d with the ray-query extensions; retrying without them (ray tracing stays off in this process)", r);
            n48rt_enabled = NO; dci.pNext = rtNext0; dci.enabledExtensionCount = rtExt0;
            r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        }
        #include "n48_m4index99_retry.inc"
        #include "n48_gl108_retry.inc"
        #include "n48_gl92_retry.inc"
        if (r != VK_SUCCESS && n48ps_dev) {   // The sparse request must never cost a process its device
            N48LOG("Metal 260: vkCreateDevice = %d with sparse binding; retrying without it", r);
            n48ps_dev = NO; ef.sparseBinding = VK_FALSE; ef.sparseResidencyBuffer = VK_FALSE; n48ps_img = NO; n48ps_res = NO; ef.sparseResidencyImage2D = VK_FALSE; ef.sparseResidencyImage3D = VK_FALSE; ef.shaderResourceResidency = VK_FALSE;
            r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        }
        if (r != VK_SUCCESS && n48sp_on) {   // The sample-locations request must never cost a process its device
            N48LOG("Metal 257: vkCreateDevice = %d with VK_EXT_sample_locations; retrying without it", r);
            n48sp_on = NO;
            uint32_t sk = 0;
            for (uint32_t i = 0; i < dci.enabledExtensionCount; i++) if (strcmp(devExts[i], VK_EXT_SAMPLE_LOCATIONS_EXTENSION_NAME)) devExts[sk++] = devExts[i];
            dci.enabledExtensionCount = sk;
            r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        }
        if (r != VK_SUCCESS && n48rog_on) {   // The interlock request must never cost a process its device
            N48LOG("Metal 256: vkCreateDevice = %d with VK_EXT_fragment_shader_interlock; retrying without it", r);
            n48rog_on = NO;
            uint32_t rk = 0;
            for (uint32_t i = 0; i < dci.enabledExtensionCount; i++) if (strcmp(devExts[i], VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME)) devExts[rk++] = devExts[i];
            dci.enabledExtensionCount = rk;
            if (dci.pNext == &rogF) dci.pNext = rogF.pNext;
            else for (VkBaseOutStructure *c = (VkBaseOutStructure *)dci.pNext; c; c = c->pNext) if ((void *)c->pNext == (void *)&rogF) { c->pNext = (VkBaseOutStructure *)rogF.pNext; break; }
            r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        }
        if (r != VK_SUCCESS && n48bary_on) {   // The barycentric request must never cost a process its device
            N48LOG("Metal 254: vkCreateDevice = %d with VK_KHR_fragment_shader_barycentric; retrying without it", r);
            n48bary_on = NO;
            uint32_t bk = 0;
            for (uint32_t i = 0; i < dci.enabledExtensionCount; i++) if (strcmp(devExts[i], VK_KHR_FRAGMENT_SHADER_BARYCENTRIC_EXTENSION_NAME)) devExts[bk++] = devExts[i];
            dci.enabledExtensionCount = bk;
            if (dci.pNext == &baryF) dci.pNext = baryF.pNext;
            else for (VkBaseOutStructure *c = (VkBaseOutStructure *)dci.pNext; c; c = c->pNext) if ((void *)c->pNext == (void *)&baryF) { c->pNext = (VkBaseOutStructure *)baryF.pNext; break; }
            r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        }
        if (r != VK_SUCCESS && n48gl_clipctl) {   // The OpenGL clip-space request must never cost a process its device
            N48LOG("Metal 88: vkCreateDevice = %d with VK_EXT_depth_clip_control; retrying as before Metal 88", r);
            n48gl_clipctl = NO;
            uint32_t gk = 0;   // drop only this extension and unlink only this feature structure
            for (uint32_t i = 0; i < dci.enabledExtensionCount; i++) if (strcmp(devExts[i], VK_EXT_DEPTH_CLIP_CONTROL_EXTENSION_NAME)) devExts[gk++] = devExts[i];
            dci.enabledExtensionCount = gk;
            if (dci.pNext == &glClipF) dci.pNext = glClipF.pNext;
            else for (VkBaseOutStructure *c = (VkBaseOutStructure *)dci.pNext; c; c = c->pNext) if ((void *)c->pNext == (void *)&glClipF) { c->pNext = (VkBaseOutStructure *)glClipF.pNext; break; }
            r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
        }
        n48gl109_chain(&dci,YES,r);
        if (r != VK_SUCCESS) { N48R.err = n48_err(7, [NSString stringWithFormat:@"vkCreateDevice = %d", r]); goto fail; }
        if (atomic_load_explicit(&n48gl_live,memory_order_relaxed) && !n48_is_ws()) fprintf(stderr,"N48GL109 created result=%d borderEnabled=%d\n",r,n48gl108_border);
        #include "n48_m4render103_enabled.inc"
        vkGetDeviceQueue(N48R.dev, qfi, 0, &N48R.q);
        if (pushEnabled) N48DO.glPush = (PFN_vkCmdPushDescriptorSetKHR)vkGetDeviceProcAddr(N48R.dev, "vkCmdPushDescriptorSetKHR");
        if (gl92Attempt) {
            n48gl92_line = (PFN_vkCmdSetLineWidth)vkGetDeviceProcAddr(N48R.dev, "vkCmdSetLineWidth");
            N48LOG("Metal 92 GL features: provoking %d wideLines %u largePoints %u polygon %u depthClamp %u logicOp %u cubeArray %u alphaToOne %u", n48gl92_provoking, n48gl92_features.wideLines, n48gl92_features.largePoints, n48gl92_features.fillModeNonSolid, n48gl92_features.depthClamp, n48gl92_features.logicOp, n48gl92_features.imageCubeArray, n48gl92_features.alphaToOne);
        }
        // Metal 52 BEGIN device_address: step B. Without the entry point no buffer is created for addresses (the feature stays enabled, unused).
        if (N48R.m3.addresses) {
            n48_vkGetBDA = vkGetDeviceProcAddr ? (PFN_vkGetBufferDeviceAddress)vkGetDeviceProcAddr(N48R.dev, "vkGetBufferDeviceAddress") : NULL;
            if (!n48_vkGetBDA) N48R.m3.addresses = 0;
            N48LOG("radv: Metal 3 buffer device addresses %s", N48R.m3.addresses ? "ON (buffers and their memory are created for them)" : "OFF (vkGetBufferDeviceAddress is missing)");
        }
        // Metal 52 END device_address
        n48_rt_load(); // M72
        N48R.hostAlign = 4096;
        if (N48R.hostExt && vkGetDeviceProcAddr && vkGetPhysicalDeviceProperties2) {
            n48_vkGetMHPP = (PFN_vkGetMemoryHostPointerPropertiesEXT)vkGetDeviceProcAddr(N48R.dev, "vkGetMemoryHostPointerPropertiesEXT");
            VkPhysicalDeviceExternalMemoryHostPropertiesEXT emh = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT };
            VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &emh };
            vkGetPhysicalDeviceProperties2(N48R.pd, &p2);
            if (emh.minImportedHostPointerAlignment) N48R.hostAlign = emh.minImportedHostPointerAlignment;
            N48LOG("radv: VK_EXT_external_memory_host enabled, vkGetMemoryHostPointerPropertiesEXT %s, minImportedHostPointerAlignment %llu", n48_vkGetMHPP ? "present" : "MISSING", (unsigned long long)N48R.hostAlign);
        } else N48LOG("radv: VK_EXT_external_memory_host NOT available (IOSurface-backed textures will be refused)");
        vkGetPhysicalDeviceMemoryProperties(N48R.pd, &N48R.mp);
        pthread_mutex_init(&N48R.qlock, NULL);
        VkCommandPoolCreateInfo opc = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qfi, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
        r = vkCreateCommandPool(N48R.dev, &opc, NULL, &N48R.opool);   // one-shot uploads (replaceRegion, getBytes)
        if (r != VK_SUCCESS) { N48R.err = n48_err(8, [NSString stringWithFormat:@"vkCreateCommandPool(one-shot) = %d", r]); goto fail; }
        n48_pc_open(&pp);
        n48_pool_latch();   // P1: reads /private/tmp/n48m-pool ONCE
        n48_imp_latch();    // P4: reads the kill file /private/tmp/n48m-noimpcache ONCE (build 16: the cache is ON by default)
        n48_drawopt_latch();   // P5b: reads /private/tmp/n48m-drawopt ONCE
        n48ks_latch();   // n48_setcache.h: after the pool and the draw caches
        N48R.ok = YES;
        n48_t1_start();
        N48LOG("radv open: OK (queue family %u)", qfi);
        return YES;
    fail:
        N48LOG("radv open: FAILED %s", N48R.err.localizedDescription.UTF8String);
        if (err) *err = N48R.err;
        return NO;
    }
}

// #12 R4: a refused N48N open (code 5: busy / not ready) is transient. The first open of the process retries with backoff
// (0.1, 0.2, 0.4, 0.8, 1.5 s, bounded to 3 s from the first attempt) before giving up, logging every attempt; after that, a later request retries ONCE if the
// last failure is >= 2 s old (so a lazy open that lost a race with a closing client is not lost for the life of the process).
// Any other failure (no dylib, vkCreateDevice, ...) is permanent for the process, as before.
BOOL n48_radv_open(NSError **err) {
    @synchronized ([Navi48Device class]) {
        if (N48R.ok) return YES;
        static uint64_t lastFail;
        BOOL transient = N48R.tried && N48R.err.code == 5;
        if (N48R.tried && !(transient && n48_now() - lastFail >= 2000000000ULL)) { if (err) *err = N48R.err; return NO; }
        static const useconds_t backoff[] = { 100000, 200000, 400000, 800000, 1500000 };
        const uint64_t budget = 3000000000ULL;   // first open of the process: keep trying until 3 s have passed since the first attempt began (an attempt itself can take ~2 s on the PC)
        BOOL first = !N48R.tried; N48R.tried = YES;
        uint64_t t0 = n48_now();
        for (int a = 0; a < (first ? 6 : 1); a++) {
            if (a) {
                uint64_t el = n48_now() - t0;
                if (el >= budget) { N48LOG("radv open: giving up after %.2f s and %d attempt(s)", (double)el / 1e9, a); break; }
                useconds_t d = backoff[a - 1]; if ((uint64_t)d * 1000ULL > budget - el) d = (useconds_t)((budget - el) / 1000ULL);
                N48LOG("radv open: refused (%s); retry %d after %u ms (%.2f s used of 3 s)", N48R.err.localizedDescription.UTF8String, a, d / 1000, (double)el / 1e9); usleep(d);
            }
            N48LOG("radv open: attempt %d%s", a + 1, first ? "" : " (retry after an earlier refusal)");
            if (n48_test_refuse()) { N48R.err = n48_err(5, @"vkEnumeratePhysicalDevices = -3 count 0 (N48M_TEST_OPEN_REFUSE: simulated refusal)"); continue; }
            const int n48se = n48_stderr_mute();
            const BOOL n48opened = n48_radv_open_once(err);
            n48_stderr_unmute(n48se);
            if (n48opened) { if (a || !first) N48LOG("radv open: succeeded on attempt %d", a + 1); return YES; }
            if (N48R.err.code != 5) break;
        }
        lastFail = n48_now();
        if (err) *err = N48R.err;
        return NO;
    }
}

int n48_find_mem(uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < N48R.mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (N48R.mp.memoryTypes[i].propertyFlags & want) == want) return (int)i;
    return -1;
}
// Imported host memory requires its handle type on the resource at creation,
// not only on VkMemoryAllocateInfo. Used by no-copy buffers and IOSurface views.
VkResult n48_create_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *out) {
    VkExternalMemoryBufferCreateInfo external = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
    VkBufferCreateInfo info = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .pNext = &external, .size = size, .usage = usage };
    return vkCreateBuffer(N48R.dev, &info, NULL, out);
}
VkResult n48_bind_host_buffer(VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize allocation, uint32_t memoryType) {
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(N48R.dev, buffer, &req);
    if (!n48hm_binding_fits(req.size, allocation, req.memoryTypeBits, memoryType)) return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    return vkBindBufferMemory(N48R.dev, buffer, memory, 0);
}
struct N48P_s N48P = { .mu = PTHREAD_MUTEX_INITIALIZER };
// Premiere's export allocates and frees one 127.5 MiB optimal image per frame (a 4K RGBA32Float texture over a Managed buffer, path (b)):
// above N48P_REC_MAX, so every frame was a kernel BoCreate + GPU VA map and a free + unmap on Premiere's render thread (21 % of it, measured
// 22 Nov 09:10). Adobe media applications recycle whole allocations up to 256 MiB, keeping up to 3 GiB cleared by the fence (released after
// 2 s unused, as every recycled allocation). Off: /private/tmp/n48m-nobigpool.
// >= 16 GiB VRAM host detection: uses max(VRAM,totalMB, RADV DEVICE_LOCAL heap sum) rounded up to GiB so 16 GB cards
// whose VBIOS/PSP reserves ~80 MiB (16304 MiB total, ~15480 MiB pool) qualify while 8 / 12 GB cards stay on default caps.
static BOOL n48_vram_16g(void) {
    uint64_t b = atomic_load(&n48_card_bytes), devLocal = 0;
    for (uint32_t h = 0; h < N48R.mp.memoryHeapCount; h++)
        if (N48R.mp.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            devLocal += N48R.mp.memoryHeaps[h].size;
    if (devLocal > b) b = devLocal;
    return ((b + (1ULL << 30) - 1ULL) >> 30) >= 16ULL;
}
static BOOL n48_bigpool(void) {
    static _Atomic int v = -1;
    int x = atomic_load_explicit(&v, memory_order_relaxed);
    if (x < 0) {
        const BOOL ok = (n48_adobe_media_app() || n48_is_ws() || n48_vram_16g()) && access("/private/tmp/n48m-nobigpool", F_OK) != 0;
        if (N48R.mp.memoryHeapCount == 0 && !n48_adobe_media_app() && !n48_is_ws()) return ok;
        x = ok ? 1 : 0;
        atomic_store_explicit(&v, x, memory_order_relaxed);
    }
    return x == 1;
}
static void n48_pool_latch(void) {
    static int done; if (done) return; done = 1;
    N48P.on = access(N48_POOL_FILE, F_OK) == 0 || access(N48_POOL_FILE "-off", F_OK) != 0;   //: DEFAULT ON; /private/tmp/n48m-pool-off disables
    n48p_init(&N48P.p, N48P.on);
    if (N48P.on && n48_bigpool()) {
        const BOOL adobe = n48_adobe_media_app();
        N48P.p.recMax = 256ULL << 20;
        N48P.p.recCap = adobe ? (3ULL << 30) : (768ULL << 20);
        N48P.p.deferMax = adobe ? (3ULL << 30) : (768ULL << 20);
        N48LOG("Metal 204: big recycling ON (%s): whole allocations up to %llu MiB, %llu MiB cached / deferred (/private/tmp/n48m-nobigpool turns it off)",
               n48_is_ws() ? "WindowServer" : (adobe ? "Adobe media" : ">=16 GiB VRAM host"), (unsigned long long)(N48P.p.recMax >> 20), (unsigned long long)(N48P.p.recCap >> 20));
    }
    if (!N48P.on) { N48LOG("T1 pool: OFF (no %s at device creation; latched for the life of this process)", N48_POOL_FILE); return; }
    N48P.bmr2 = (PFN_vkGetBufferMemoryRequirements2)vkGetDeviceProcAddr(N48R.dev, "vkGetBufferMemoryRequirements2");
    N48P.imr2 = (PFN_vkGetImageMemoryRequirements2)vkGetDeviceProcAddr(N48R.dev, "vkGetImageMemoryRequirements2");
    N48P.rdp = (PFN_vkResetDescriptorPool)vkGetDeviceProcAddr(N48R.dev, "vkResetDescriptorPool");
    N48P.reqOK = N48P.bmr2 && N48P.imr2;
    if (!N48P.rdp) N48LOG("T1 pool: vkResetDescriptorPool not exposed: descriptor pools will not be reused");
    N48LOG("T1 pool: ON (%s present at device creation): slabs %llu KiB (<= %llu KiB), recycle %llu KiB..%llu MiB cap %llu MiB, idle %llu ms, dedicated query %s, granularity %llu",
           N48_POOL_FILE, (unsigned long long)(N48P_SLAB_SIZE >> 10), (unsigned long long)(N48P_SUB_MAX >> 10), (unsigned long long)(N48P_SUB_MAX >> 10), (unsigned long long)(N48P_REC_MAX >> 20),
           (unsigned long long)(N48P_REC_CAP >> 20), (unsigned long long)(N48P_IDLE_NS / 1000000ULL), N48P.reqOK ? "yes" : "NO (everything own-allocation)", (unsigned long long)N48R.lim.bufferImageGranularity);
}
// Frees what the pool has given up (called with the pool mutex NOT held: vkFreeMemory is the slow kernel call).
static void n48_pool_drain(void) {
    for (;;) {
        n48p_rel o; pthread_mutex_lock(&N48P.mu); int got = n48p_pop_release(&N48P.p, &o); pthread_mutex_unlock(&N48P.mu);
        if (!got) return;
        vkFreeMemory(N48R.dev, (VkDeviceMemory)o.mem, NULL);
    }
}
static void n48_pool_tick(void) {
    n48_tq_drain();
    n48rw_poll_tick();
    n48_fb_drain();
    n48_tq_drain();
    if (!N48P.on) return;
    pthread_mutex_lock(&N48P.mu); n48p_trim(&N48P.p, n48_now()); pthread_mutex_unlock(&N48P.mu);
    n48_pool_drain();
}
static void n48_pool_report(unsigned tick) {
    if (!N48P.on) return;
    char line[640]; uint64_t sig;
    pthread_mutex_lock(&N48P.mu); n48p_fmt(&N48P.p, line, sizeof line); sig = N48P.p.subAlloc + N48P.p.subFree + N48P.p.recHit + N48P.p.recMiss + N48P.p.dpReuse + N48P.p.dpCreate + N48P.p.slabNew + N48P.p.slabRel + N48P.p.directAlloc; pthread_mutex_unlock(&N48P.mu);
    if (sig != N48P.lastSig || tick % 6 == 5) { N48P.lastSig = sig; N48LOG("%s [%s pid %d, cumulative]", line, getprogname(), (int)getpid()); }
}
static BOOL n48_pool_dedicated(VkBuffer b, VkImage i, uint64_t size) {
    if (!N48P.reqOK) return YES;   // cannot ask: keep the old behaviour (own allocation)
    VkMemoryDedicatedRequirements dr = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS };
    VkMemoryRequirements2 r2 = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, .pNext = &dr };
    if (b) { VkBufferMemoryRequirementsInfo2 bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = b }; N48P.bmr2(N48R.dev, &bi, &r2); }
    else { VkImageMemoryRequirementsInfo2 ii = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = i }; N48P.imr2(N48R.dev, &ii, &r2); }
    // A large allocation that RADV only PREFERS dedicated (no dedicated-allocation info is ever chained here anyway) is recycled under big recycling
    if (dr.prefersDedicatedAllocation && !dr.requiresDedicatedAllocation && size > N48P_SUB_MAX && size <= N48P.p.recMax && n48_bigpool()) return NO;
    return dr.prefersDedicatedAllocation || dr.requiresDedicatedAllocation;
}
VkResult n48_pool_vkalloc(uint32_t mt, uint64_t size, BOOL map, VkDeviceMemory *mem, uint8_t **mp) {
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = size, .memoryTypeIndex = mt };
    // Metal 52 BEGIN pool_memory: step B. A device-address buffer may only be bound to memory allocated with this flag.
    if (N48R.m3.addresses) ma.pNext = &n48_m3_bda_flags;
    // Metal 52 END pool_memory
    VkResult r = vkAllocateMemory(N48R.dev, &ma, NULL, mem);
    if (r != VK_SUCCESS) {   // out of kernel BOs / VRAM: give back what the pool is holding that the fence has cleared, once
        pthread_mutex_lock(&N48P.mu); n48p_flush(&N48P.p, n48_now()); pthread_mutex_unlock(&N48P.mu); n48_pool_drain();
        r = vkAllocateMemory(N48R.dev, &ma, NULL, mem);
    }
    if (r != VK_SUCCESS) { *mem = VK_NULL_HANDLE; return r; }
    *mp = NULL;
    if (map) {
        void *m = NULL; r = vkMapMemory(N48R.dev, *mem, 0, VK_WHOLE_SIZE, 0, &m);
        if (r != VK_SUCCESS) { vkFreeMemory(N48R.dev, *mem, NULL); *mem = VK_NULL_HANDLE; return r; }
        *mp = (uint8_t *)m;
    }
    return VK_SUCCESS;
}
// Memory for one resource whose requirements are `mr` (memory type `mt`). Fills *m; the caller binds at m->off and, for a mapped buffer, uses m->map.
VkResult n48_mem_alloc(uint32_t mt, VkMemoryRequirements mr, BOOL map, BOOL zero, VkBuffer b, VkImage i, N48Mem *m) {
    memset(m, 0, sizeof *m);
    uint64_t gran = N48R.lim.bufferImageGranularity ? N48R.lim.bufferImageGranularity : 1;
    uint64_t align = mr.alignment > gran ? mr.alignment : gran, sz = n48p_alup(mr.size, gran), sub = sz;
    uint32_t key = mt * 2u + (map ? 1u : 0u);
    BOOL ded = n48_pool_dedicated(b, i, mr.size), newSlab = NO;
    for (int tries = 0; tries < 4 && !ded; tries++) {
        n48p_res r; pthread_mutex_lock(&N48P.mu); int k = n48p_alloc(&N48P.p, key, sz, align, n48_now(), &r);
        if (k == N48P_R_SUB && newSlab) n48p_note_new_slab_use(&N48P.p);
        pthread_mutex_unlock(&N48P.mu);
        if (k == N48P_R_SUB) {
            *m = (N48Mem){ 1, (VkDeviceMemory)r.mem, r.map ? (uint8_t *)r.map + r.off : NULL, r.slab, r.off, sub, key };
            if (zero && m->map) memset(m->map, 0, mr.size);
            return VK_SUCCESS;
        }
        if (k == N48P_R_REC) {
            *m = (N48Mem){ 2, (VkDeviceMemory)r.mem, (uint8_t *)r.map, 0, 0, mr.size, key };
            if (zero && m->map) memset(m->map, 0, mr.size);
            return VK_SUCCESS;
        }
        if (k == N48P_R_NEED_SLAB) {
            VkDeviceMemory sm; uint8_t *smap; VkResult vr = n48_pool_vkalloc(mt, N48P_SLAB_SIZE, map, &sm, &smap);
            if (vr != VK_SUCCESS) break;   // no room for a slab: try an own allocation of the exact size
            pthread_mutex_lock(&N48P.mu); n48p_add_slab(&N48P.p, key, N48P_SLAB_SIZE, (void *)sm, smap, n48_now()); pthread_mutex_unlock(&N48P.mu);
            newSlab = YES; continue;
        }
        if (k == N48P_R_NEED_WHOLE) {
            VkDeviceMemory wm; uint8_t *wmap; VkResult vr = n48_pool_vkalloc(mt, mr.size, map, &wm, &wmap);
            if (vr != VK_SUCCESS) return vr;
            *m = (N48Mem){ 2, wm, wmap, 0, 0, mr.size, key };   // fresh from the kernel: already zero
            return VK_SUCCESS;
        }
        break;   // DIRECT
    }
    VkDeviceMemory dm; uint8_t *dmap; VkResult vr = n48_pool_vkalloc(mt, mr.size, map, &dm, &dmap);
    if (vr != VK_SUCCESS) return vr;
    *m = (N48Mem){ 0, dm, dmap, 0, 0, mr.size, key };
    return VK_SUCCESS;
}
void n48_mem_free(N48Mem *m) {
    if (!m->mem) return;
    uint64_t now = n48_now(); int own = 0;
    pthread_mutex_lock(&N48P.mu);
    if (m->kind == 1) n48p_free_sub(&N48P.p, m->slab, m->off, m->size, now);
    else if (m->kind == 2) own = !n48p_free_whole(&N48P.p, m->key, m->size, (void *)m->mem, m->map, now);
    else own = 1;
    if (now - N48P.lastTrim > 250000000ULL) { N48P.lastTrim = now; n48p_trim(&N48P.p, now); }
    pthread_mutex_unlock(&N48P.mu);
    if (own) vkFreeMemory(N48R.dev, m->mem, NULL);   // an own allocation, or one the pool declined (over the deferred-bytes bound)
    n48_pool_drain();
    memset(m, 0, sizeof *m);
}
static _Atomic uint64_t n48p_sub_hi;
uint64_t n48_fence_open(void) {
    pthread_mutex_lock(&N48P.mu);
    uint64_t s = n48p_submit(&N48P.p);
    atomic_store_explicit(&n48p_sub_hi, s, memory_order_release);
    pthread_mutex_unlock(&N48P.mu);
    return s;
}
void n48_fence_close(uint64_t s) { if (!s) return; pthread_mutex_lock(&N48P.mu); n48p_done(&N48P.p, s); pthread_mutex_unlock(&N48P.mu); }
// Per-device 64-slot recycled VkFence pool: signaled fences are reset via vkResetFences outside N48FP.mu before reuse.
// Off: /private/tmp/n48m-nofencepool (latched once).
#define N48FP_CAP 64u
static struct {
    pthread_mutex_t mu;
    VkFence f[N48FP_CAP];
    uint32_t n;
    _Atomic int state;   // 0 = unlatched, 1 = ON, 2 = OFF
} N48FP = { .mu = PTHREAD_MUTEX_INITIALIZER };
static BOOL n48_fp_on(void) {
    int s = atomic_load_explicit(&N48FP.state, memory_order_relaxed);
    if (!s) {
        s = (vkResetFences != NULL && access("/private/tmp/n48m-nofencepool", F_OK) != 0) ? 1 : 2;
        atomic_store_explicit(&N48FP.state, s, memory_order_relaxed);
    }
    return s == 1;
}
VkResult n48_fence_take(VkFence *out) {
    *out = VK_NULL_HANDLE;
    if (n48_fp_on()) {
        pthread_mutex_lock(&N48FP.mu);
        if (N48FP.n) *out = N48FP.f[--N48FP.n];
        pthread_mutex_unlock(&N48FP.mu);
        if (*out != VK_NULL_HANDLE) return VK_SUCCESS;
    }
    VkFenceCreateInfo fc = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    return vkCreateFence(N48R.dev, &fc, NULL, out);
}
void n48_fence_give(VkFence f) {
    if (!f || !N48R.ok) return;
    if (!n48_fp_on() || vkResetFences(N48R.dev, 1, &f) != VK_SUCCESS) {
        vkDestroyFence(N48R.dev, f, NULL);
        return;
    }
    pthread_mutex_lock(&N48FP.mu);
    if (N48FP.n < N48FP_CAP) { N48FP.f[N48FP.n++] = f; f = VK_NULL_HANDLE; }
    pthread_mutex_unlock(&N48FP.mu);
    if (f != VK_NULL_HANDLE) vkDestroyFence(N48R.dev, f, NULL);
}
void n48_pool_fence_snap(uint64_t *submitted, uint64_t *completed) {
    pthread_mutex_lock(&N48P.mu);
    if (submitted) *submitted = N48P.p.submitted;
    if (completed) *completed = N48P.p.completed;
    pthread_mutex_unlock(&N48P.mu);
}
// Lifetime-safe, fence-gated 64-entry VkFramebuffer LRU cache (n48_fbcache.h). Leaf mutex N48FB.mu;
// never nests N48P.mu or Vulkan calls. Kill file /private/tmp/n48m-nofbcache (latched once).
static struct { pthread_mutex_t mu; n48fb_cache c; int latched; } N48FB = { .mu = PTHREAD_MUTEX_INITIALIZER };
static void n48_fb_latch_locked(void) {
    if (N48FB.latched) return;
    N48FB.latched = 1;
    const int on = N48P.on && N48DO.on && access("/private/tmp/n48m-nofbcache", F_OK) != 0;
    n48fb_init(&N48FB.c, on);
}
void n48_fb_drain(void) {
    if (!N48R.ok) return;
    uint64_t comp = 0; n48_pool_fence_snap(NULL, &comp);
    uint64_t out[32];
    for (;;) {
        pthread_mutex_lock(&N48FB.mu);
        uint32_t n = N48FB.latched ? n48fb_pop_retired(&N48FB.c, comp, out, 32) : 0;
        pthread_mutex_unlock(&N48FB.mu);
        if (!n) break;
        for (uint32_t i = 0; i < n; i++) vkDestroyFramebuffer(N48R.dev, (VkFramebuffer)(uintptr_t)out[i], NULL);
    }
}
void n48_fb_evict_tex(uint64_t uid) {
    if (!uid || !N48R.ok) return;
    uint64_t out[32];
    for (;;) {
        pthread_mutex_lock(&N48FB.mu);
        uint32_t n = N48FB.latched ? n48fb_evict_tex(&N48FB.c, uid, out, 32) : 0;
        pthread_mutex_unlock(&N48FB.mu);
        if (!n) break;
        for (uint32_t i = 0; i < n; i++) vkDestroyFramebuffer(N48R.dev, (VkFramebuffer)(uintptr_t)out[i], NULL);
    }
}
VkFramebuffer n48_fb_get(VkRenderPass rp, BOOL rpCached, uint32_t w, uint32_t h, uint32_t layers, uint32_t natt, const VkImageView *views, const uint64_t *uids, BOOL *cached, VkResult *errOut) {
    if (cached) *cached = NO;
    if (errOut) *errOut = VK_SUCCESS;
    n48fb_key k;
    BOOL tryCache = rpCached && natt > 0 && natt <= N48FB_MAX_ATT;
    if (tryCache) {
        memset(&k, 0, sizeof k);
        k.rp = (uint64_t)(uintptr_t)rp; k.w = w; k.h = h; k.layers = layers; k.natt = natt;
        for (uint32_t i = 0; i < natt; i++) {
            k.views[i] = (uint64_t)(uintptr_t)views[i];
            k.uids[i] = uids[i];
            if (!uids[i]) tryCache = NO;
        }
    }
    if (tryCache) {
        pthread_mutex_lock(&N48FB.mu);
        n48_fb_latch_locked();
        const int on = N48FB.c.on;
        const uint64_t hit = on ? n48fb_find(&N48FB.c, &k) : 0;
        pthread_mutex_unlock(&N48FB.mu);
        if (hit) { if (cached) *cached = YES; return (VkFramebuffer)(uintptr_t)hit; }
        if (!on) tryCache = NO;
    }
    VkFramebufferCreateInfo fbc = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp, .attachmentCount = natt, .pAttachments = views, .width = w, .height = h, .layers = layers };
    VkFramebuffer fb = VK_NULL_HANDLE;
    VkResult r = vkCreateFramebuffer(N48R.dev, &fbc, NULL, &fb);
    if (r != VK_SUCCESS) { if (errOut) *errOut = r; return VK_NULL_HANDLE; }
    if (!tryCache) return fb;
    uint64_t comp = 0; n48_pool_fence_snap(NULL, &comp);
    uint64_t existing = 0, drain[16]; uint32_t nd = 0;
    pthread_mutex_lock(&N48FB.mu);
    const uint64_t sub = atomic_load_explicit(&n48p_sub_hi, memory_order_acquire);
    const int adopted = n48fb_put(&N48FB.c, &k, (uint64_t)(uintptr_t)fb, sub, &existing);
    if (N48FB.c.nrt) nd = n48fb_pop_retired(&N48FB.c, comp, drain, 16);
    pthread_mutex_unlock(&N48FB.mu);
    for (uint32_t i = 0; i < nd; i++) vkDestroyFramebuffer(N48R.dev, (VkFramebuffer)(uintptr_t)drain[i], NULL);
    if (!adopted) {
        if (existing) { vkDestroyFramebuffer(N48R.dev, fb, NULL); if (cached) *cached = YES; return (VkFramebuffer)(uintptr_t)existing; }
        return fb;
    }
    if (cached) *cached = YES;
    return fb;
}
void n48_fence_timeout(uint64_t s) { if (!s) return; pthread_mutex_lock(&N48P.mu); atomic_store(&N48KS.dead, 1); n48p_timeout_close(&N48P.p, s); pthread_mutex_unlock(&N48P.mu); }   // N48KS: the kept sets it may still use are in pools it does not own
// Descriptor pools: a command buffer's pools go back here at dealloc (after its fence) instead of being destroyed.
BOOL n48_dp_give(VkDescriptorPool dp) {
    if (!N48P.on || !N48P.rdp) return NO;
    // Applications keep up to 4096 pools; WindowServer keeps up to 256 (was 32, which churned pools across multi-monitor/multi-pass frames).
    static size_t cap; if (!cap) cap = n48_is_ws() ? 256 : 4096;
    pthread_mutex_lock(&N48P.mu); int ok = n48p_h_push(&N48P.p, (uint64_t)(uintptr_t)dp, cap); pthread_mutex_unlock(&N48P.mu); return ok ? YES : NO;
}
void n48_dp_created(void) { if (!N48P.on) return; pthread_mutex_lock(&N48P.mu); N48P.p.dpCreate++; pthread_mutex_unlock(&N48P.mu); }
VkDescriptorPool n48_dp_take(void) {   // VK_NULL_HANDLE: none cleared by the fence; the caller creates one
    if (!N48P.on || !N48P.rdp) return VK_NULL_HANDLE;
    pthread_mutex_lock(&N48P.mu); VkDescriptorPool dp = (VkDescriptorPool)(uintptr_t)n48p_h_pop(&N48P.p); pthread_mutex_unlock(&N48P.mu);
    if (!dp) return VK_NULL_HANDLE;
    if (N48P.rdp(N48R.dev, dp, 0) != VK_SUCCESS) { vkDestroyDescriptorPool(N48R.dev, dp, NULL); return VK_NULL_HANDLE; }
    return dp;
}
// ---- n48_setcache.h ----
struct N48KS_s N48KS = { .mu = PTHREAD_MUTEX_INITIALIZER };
VkDescriptorPool n48_set_pool(VkResult *res) {
    VkDescriptorPoolSize sz[10] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1024 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 256 }, { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1024 },
                                   { VK_DESCRIPTOR_TYPE_SAMPLER, 512 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 256 }, { VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 256 }, { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 256 } };
    VkDescriptorPoolCreateInfo pc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 256, .poolSizeCount = n48rt_enabled ? 7 : 6, .pPoolSizes = sz };
    if (!n48_is_ws()) sz[pc.poolSizeCount++] = (VkDescriptorPoolSize){VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER,256};   // Texture buffers for every application
    if (!n48_is_ws()) sz[pc.poolSizeCount++] = (VkDescriptorPoolSize){VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER,256};
    // Pools can be recycled across command buffers, including ones created before GL initialises.
    if (N48DO.glDynamic || N48KS.on) sz[pc.poolSizeCount++] = (VkDescriptorPoolSize){VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC,N48KS.on ? 1024 : 256};
    VkDescriptorPool p = VK_NULL_HANDLE; *res = vkCreateDescriptorPool(N48R.dev, &pc, NULL, &p);
    return *res == VK_SUCCESS ? p : VK_NULL_HANDLE;
}
// The caller's command buffer has opened its fence serial: the free list keeps the pool of any set found here until that buffer is done.
VkDescriptorSet n48ks_find(const n48sc_key *k) {
    if (k->over || atomic_load(&N48KS.dead)) return VK_NULL_HANDLE;
    int old; pthread_mutex_lock(&N48KS.mu); const uint64_t s = n48sc_find(&N48KS.c, k, &old); pthread_mutex_unlock(&N48KS.mu);
    return (VkDescriptorSet)(uintptr_t)s;
}
static int n48ks_give(uint64_t pool, void *ctx) {
    (void)ctx; if (!atomic_load(&N48KS.dead) && n48_dp_give((VkDescriptorPool)(uintptr_t)pool)) return 1;
    atomic_fetch_add_explicit(&N48KS.poolsHeld, 1, memory_order_relaxed); return 0;   // Never destroyed here: a command buffer may still use it
}
VkDescriptorSet n48ks_new(VkDescriptorSetLayout l, uint64_t *gen) {   // An unwritten set of the current generation, VK_NULL_HANDLE = use the command buffer's own pool
    if (atomic_load(&N48KS.dead)) return VK_NULL_HANDLE;
    VkDescriptorSet s = VK_NULL_HANDLE; pthread_mutex_lock(&N48KS.mu); n48sc *c = &N48KS.c;
    if (n48sc_full(c)) { n48sc_turn(c, n48ks_give, NULL); atomic_fetch_add_explicit(&N48KS.turns, 1, memory_order_relaxed); }
    for (int i = 0; i < 2 && !s; i++) {
        n48sc_gen *g = &c->g[c->cur];
        if (!g->open) {
            VkDescriptorPool p = n48_dp_take();
            if (!p) { VkResult r = VK_SUCCESS; p = n48_set_pool(&r); if (!p) break; n48_dp_created(); atomic_fetch_add_explicit(&N48KS.poolsMade, 1, memory_order_relaxed); }
            if (!n48sc_addpool(c, (uint64_t)(uintptr_t)p)) { vkDestroyDescriptorPool(N48R.dev, p, NULL); break; }
        }
        VkDescriptorSetAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = (VkDescriptorPool)(uintptr_t)g->open, .descriptorSetCount = 1, .pSetLayouts = &l };
        if (vkAllocateDescriptorSets(N48R.dev, &ai, &s) != VK_SUCCESS) { s = VK_NULL_HANDLE; g->open = 0; }   // full: the next round opens another pool
    }
    *gen = c->id; pthread_mutex_unlock(&N48KS.mu); return s;
}
void n48ks_keep(const n48sc_key *k, uint64_t gen, VkDescriptorSet s) { pthread_mutex_lock(&N48KS.mu); n48sc_keep(&N48KS.c, k, gen, (uint64_t)(uintptr_t)s); pthread_mutex_unlock(&N48KS.mu); }
void n48ks_latch(void) {   // Once per process, after the memory pool and the draw caches: it needs both
    static int done; if (done) return; done = 1;
    if (n48_is_ws() || !n48sc_app(getprogname()) || !N48DO.on) return;
    N48KS.on = access("/private/tmp/n48m-nosetcache", F_OK) != 0 && N48P.on && N48P.rdp && N48R.lim.maxDescriptorSetStorageBuffersDynamic && n48sc_init(&N48KS.c);
    N48DO.plainDraw = access("/private/tmp/n48m-noplaindraw", F_OK) != 0;
    N48LOG("T1 setcache: %s, plain draws %s (latched at device creation); /private/tmp/n48m-nosetcache and /private/tmp/n48m-noplaindraw disable", N48KS.on ? "ON" : "OFF", N48DO.plainDraw ? "ON" : "OFF");
}
struct N48DO_s N48DO = { .mu = PTHREAD_MUTEX_INITIALIZER };
_Atomic int n48_dw_logged;   // P5b: how many "scanout: display write" lines n48s_disp_account has printed (it prints the pipeline-name list of the first 20 only)
static void n48_drawopt_latch(void) {
    static int done; if (done) return; done = 1;
    N48DO.layerWrite = !n48_is_ws() && access("/private/tmp/n48m-nolayerwrite", F_OK) != 0;
    if (!N48DO.layerWrite && !n48_is_ws()) N48LOG("T1 layerwrite: OFF (/private/tmp/n48m-nolayerwrite): a shader writes only the first layer of a cube / array texture");
    N48DO.on = access(N48_DRAWOPT_FILE, F_OK) == 0 || access(N48_DRAWOPT_FILE "-off", F_OK) != 0;   //: DEFAULT ON; /private/tmp/n48m-drawopt-off disables
    if (N48DO.on) { N48DO.rp = (n48dc_rpcache *)calloc(1, sizeof *N48DO.rp); if (!N48DO.rp) N48DO.on = NO; }
    if (!N48DO.on) { N48LOG("T1 drawopt: OFF (no %s at device creation; latched for the life of this process)", N48_DRAWOPT_FILE); return; }
    N48DO.texMemo = !n48_is_ws() && access("/private/tmp/n48m-notexmemo", F_OK) != 0;
    if (N48DO.texMemo) N48LOG("T1 texmemo: ON (latched at device creation): a draw skips the visit of a plain texture that is already in its layout; /private/tmp/n48m-notexmemo disables");
    N48DO.glDynamic = !n48_is_ws() && N48R.lim.maxDescriptorSetStorageBuffersDynamic && access("/private/tmp/n48m-nogldynamic", F_OK) != 0;
    N48DO.glBlit = !n48_is_ws() && access("/private/tmp/n48m-noglblit", F_OK) != 0;
    N48DO.glCompute = !n48_is_ws() && access("/private/tmp/n48m-noglcompute", F_OK) != 0;
    N48DO.glBindings = !n48_is_ws() && access("/private/tmp/n48m-noglbindings", F_OK) != 0;
    N48DO.glIndexGuard = N48DO.glCompute && N48DO.glPush && access("/private/tmp/n48m-noglindexguard", F_OK) != 0;
    N48DO.glIndexFast = N48DO.glIndexGuard && access("/private/tmp/n48m-noglindexfast", F_OK) != 0;
    N48DO.glDrawFast = N48DO.glBindings && access("/private/tmp/n48m-nogldrawfast", F_OK) != 0;
    N48DO.glIndexBatch = N48DO.glIndexFast && access("/private/tmp/n48m-noglindexbatch", F_OK) != 0;
    N48DO.glRefs = N48DO.glBindings && access("/private/tmp/n48m-noglrefs", F_OK) != 0;
    N48DO.glRecord = N48DO.glDrawFast && access("/private/tmp/n48m-noglrecord", F_OK) != 0;
    N48DO.glStage = N48DO.glRecord && access("/private/tmp/n48m-noglstage", F_OK) != 0;
    N48DO.glPacked = N48DO.glDrawFast && access("/private/tmp/n48m-noglpacked", F_OK) != 0;
    N48DO.glBorrow = N48DO.glBindings && access("/private/tmp/n48m-noglborrow", F_OK) != 0;
    N48DO.glPreprocess = N48DO.glBindings && access("/private/tmp/n48m-noglprep", F_OK) != 0;
    if (!n48_is_ws() && vkGetDeviceProcAddr && access("/private/tmp/n48m-noglupload", F_OK) != 0)
        N48DO.glUpload = (PFN_vkCmdUpdateBuffer)vkGetDeviceProcAddr(N48R.dev, "vkCmdUpdateBuffer");
    N48LOG("T1 GL blit cache %s, GL compute variants %s, GL push descriptors %s", N48DO.glBlit ? "ON" : "OFF", N48DO.glCompute ? "ON" : "OFF", N48DO.glCompute && N48DO.glPush ? "ON" : "OFF");
    N48LOG("T1 drawopt: ON (latched at device creation): descriptor-set reuse, pipeline-bind skip, variant cache, render-pass cache (<= %d), GL dynamic offsets %s", N48DC_RP_CAP, N48DO.glDynamic ? "ON" : "OFF");
}
static void n48_drawopt_report(unsigned tick) {
    if (!N48DO.on) return;
    uint64_t d = atomic_load(&N48DO.draws), sr = atomic_load(&N48DO.setsReused), sa = atomic_load(&N48DO.setsAlloc), ps = atomic_load(&N48DO.pipesSkipped), pb = atomic_load(&N48DO.pipesBound),
             pc = atomic_load(&N48DO.pcHits), rh = atomic_load(&N48DO.rpHits), rc = atomic_load(&N48DO.rpCreated), ru = atomic_load(&N48DO.rpUncached), sig = d + sr + sa + ps + pb + pc + rh + rc + ru;
    if (sig != N48DO.lastSig || tick % 6 == 5) {
        N48DO.lastSig = sig;
        if (atomic_load(&N48DO.stageHits) || atomic_load(&N48DO.packedDraws) || atomic_load(&N48DO.prepScans))
            N48LOG("T1 GL draw: stage hits %llu (unchanged %llu), packed draws %llu (saved slots %llu), index scans %llu, busy buffers %llu [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48DO.stageHits), (unsigned long long)atomic_load(&N48DO.stageClean),
                   (unsigned long long)atomic_load(&N48DO.packedDraws), (unsigned long long)atomic_load(&N48DO.packedSlots),
                   (unsigned long long)atomic_load(&N48DO.prepScans), (unsigned long long)atomic_load(&N48DO.busyBuffers), getprogname(), (int)getpid());
        if (atomic_load(&N48DO.uploadWrites) || atomic_load(&N48DO.uploadFallback))
            N48LOG("T1 GL upload: writes %llu, regions %llu, joined %llu, standalone %llu, fallback %llu [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48DO.uploadWrites), (unsigned long long)atomic_load(&N48DO.uploadRegions),
                   (unsigned long long)atomic_load(&N48DO.uploadJoined), (unsigned long long)atomic_load(&N48DO.uploadAlone),
                   (unsigned long long)atomic_load(&N48DO.uploadFallback), getprogname(), (int)getpid());
        if (atomic_load_explicit(&n48gl_live, memory_order_relaxed))
            N48LOG("T1 GL sync: resource waits %llu (%.3f ms), present waits %llu (%.3f ms) [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48DO.glResourceWaits), atomic_load(&N48DO.glResourceWaitNS) / 1e6,
                   (unsigned long long)atomic_load(&N48DO.glSubmitWaits), atomic_load(&N48DO.glSubmitWaitNS) / 1e6, getprogname(), (int)getpid());
        if (atomic_load(&N48DO.indexPushed) || atomic_load(&N48DO.indexFallback))
            N48LOG("T1 GL index: pushed %llu / fallback %llu, compute barriers on pushed dispatches %llu, merged tails %llu, fast %llu / skipped binds %llu [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48DO.indexPushed), (unsigned long long)atomic_load(&N48DO.indexFallback),
                   (unsigned long long)atomic_load(&N48DO.indexBarriers), (unsigned long long)atomic_load(&N48DO.indexMerged),
                   (unsigned long long)atomic_load(&N48DO.indexFast), (unsigned long long)atomic_load(&N48DO.indexRebindsSkipped), getprogname(), (int)getpid());
        if (atomic_load(&N48DO.indexBatched))
            N48LOG("T1 GL batch: fixups %llu, avoided dispatches %llu, combined binds %llu [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48DO.indexBatched), (unsigned long long)atomic_load(&N48DO.indexSaved),
                   (unsigned long long)atomic_load(&N48DO.combinedBinds), getprogname(), (int)getpid());
        if (atomic_load(&N48DO.layerViews))
            N48LOG("T1 layerwrite: views of every layer of a cube / array texture %llu [%s pid %d, cumulative]", (unsigned long long)atomic_load(&N48DO.layerViews), getprogname(), (int)getpid());
        if (atomic_load(&N48DO.glBlitMisses))
            N48LOG("T1 GL blit: hits %llu / misses %llu [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48DO.glBlitHits), (unsigned long long)atomic_load(&N48DO.glBlitMisses), getprogname(), (int)getpid());
        if (atomic_load(&N48DO.texVisited))
            N48LOG("T1 texmemo: texture visits skipped %llu / done %llu [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48DO.texSkipped), (unsigned long long)atomic_load(&N48DO.texVisited), getprogname(), (int)getpid());
        if (N48KS.on)
            N48LOG("T1 setcache: sets found %llu / built %llu / not kept %llu, generations retired %llu, pools made %llu / held back %llu%s [%s pid %d, cumulative]",
                   (unsigned long long)atomic_load(&N48KS.found), (unsigned long long)atomic_load(&N48KS.built), (unsigned long long)atomic_load(&N48KS.other),
                   (unsigned long long)atomic_load(&N48KS.turns), (unsigned long long)atomic_load(&N48KS.poolsMade), (unsigned long long)atomic_load(&N48KS.poolsHeld),
                   atomic_load(&N48KS.dead) ? ", STOPPED after a timed-out command buffer" : "", getprogname(), (int)getpid());
        N48LOG("T1 drawopt: draws %llu, descriptor sets reused %llu / allocated %llu, pipeline binds skipped %llu / done %llu, pipelineForTopology cache hits %llu, render passes cached(hit) %llu / created %llu / uncached(cap) %llu, GL offset-only rebinds %llu [%s pid %d, cumulative]",
               (unsigned long long)d, (unsigned long long)sr, (unsigned long long)sa, (unsigned long long)ps, (unsigned long long)pb, (unsigned long long)pc, (unsigned long long)rh, (unsigned long long)rc, (unsigned long long)ru,
               (unsigned long long)atomic_load(&N48DO.offsetRebinds), getprogname(), (int)getpid());
    }
}
