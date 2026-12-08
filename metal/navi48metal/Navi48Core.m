//
//  Navi48Core.m — shared helpers and state: logging, switches, the RADV device, queues, pools, caches, the display path.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

n48x_desc_t n48x_descs[3] = {
    { 0, 0, 0, 0, 0, 0, NULL, "DP" },
    { N48X_INST_MONA, 0x10u, 1920u, 1080u, 7680u,  8323072ull,  N48X_NOFLIP1_FILE, "monitor A" },
    { N48X_INST_MONB, 0x20u, 1920u, 1080u, 7680u,  8323072ull, N48X_NOFLIP2_FILE, "monitor B" } };   // the one copy; declared in n48_m6x.h
n48glir_api n48glir_lib;   // the one copy; declared in n48_glir_impl.inc
pthread_once_t n48glir_once = PTHREAD_ONCE_INIT;   // the one copy; declared in n48_glir_impl.inc
pthread_mutex_t n48glir_mu = PTHREAD_MUTEX_INITIALIZER;   // the one copy; declared in n48_glir_impl.inc
uint32_t n48crc_tab[8][256];   // the one copy; declared in n48_crc.h
int n48crc_init;   // the one copy; declared in n48_crc.h
// Gate/registry forward declarations for the existing resource macro.
// Only the private M4 queue carries a pool synchronization lock.
// Metal 263 BEGIN amp_decl: vertex amplification in the classic render encoder by draw replay (n48_amp263.inc). Kill /private/tmp/n48m-noamp263.
const char n48amp263_key;   // a pipeline whose descriptor asked for maxVertexAmplificationCount > 1 keeps a copy of it here
VkBool32 n48amp263_layer;   // shaderOutputLayer was enabled: render-target-array-index offsets can be carried
BOOL n48amp263_on(void) { static int on = -1; if (on < 0) on = access("/private/tmp/n48m-noamp263", F_OK) != 0; return on; }
static struct n48dl N48DL;   // under N48S.mu

// Nothing is written to the process's stderr unless asked (env N48M_STDERR, or the file /private/tmp/n48m-stderr for
// programs whose environment cannot be set). The lines went to the stderr of EVERY program that loads Metal: ASUS DisplayWidget Center
// parses `system_profiler SPDisplaysDataType -json` with both streams together, got these lines in front of the JSON and reported
// "No supported display" (14 Nov 2026). The unified log (os_log) is unchanged. Decided once per process.
int n48_stderr_on(void) {
    static _Atomic int state;   // 0 = not decided, 1 = off, 2 = on
    int v = atomic_load(&state);
    if (!v) { v = (getenv("N48M_STDERR") || access("/private/tmp/n48m-stderr", F_OK) == 0) ? 2 : 1; atomic_store(&state, v); }
    return v == 2;
}
// The RADV library writes its own start-up lines to stderr ("radv-darwin: note: ...", "WARNING: radv is not a conformant
// Vulkan implementation, testing use only."). While it starts, fd 2 points at /dev/null unless stderr output was asked for.
// Another thread's stderr line written in those milliseconds is lost; nothing else changes. Returns the saved descriptor or -1.
static int n48_stderr_mute(void) {
    if (n48_stderr_on()) return -1;
    fflush(stderr);
    const int saved = dup(STDERR_FILENO); if (saved < 0) return -1;
    const int nul = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (nul < 0) { close(saved); return -1; }
    if (dup2(nul, STDERR_FILENO) < 0) { close(nul); close(saved); return -1; }
    close(nul);
    return saved;
}
static void n48_stderr_unmute(int saved) {
    if (saved < 0) return;
    fflush(stderr);
    (void)dup2(saved, STDERR_FILENO); close(saved);
}
// An APPLICATION QUIRK, system_profiler only. ASUS DisplayWidget Center finds its monitors by running
// `/usr/sbin/system_profiler SPDisplaysDataType -json` and gives up ("Get SPDisplaysDataType information failed" -> "No supported
// display") when ANYTHING arrives on the tool's stderr. With Metal 97 the only line left was Apple's own
// "Device PreExisted [regid] <name>" (NSLog in SafeEjectGPU.framework, printed for our Metal device); with stderr at /dev/null the
// application finds the monitor and talks DDC/CI to it (card, 14 Nov 2026, c4/ddc). So in system_profiler, where this bundle is
// loaded before that line is printed, stderr goes to /dev/null: the JSON / XML on stdout is untouched. Not when stderr output was
// asked for (N48M_STDERR / the switch file); kill file /private/tmp/n48m-nosysprofquirk.
__attribute__((constructor)) static void n48_quirk_sysprof(void) {
    if (strcmp(getprogname(), "system_profiler") || n48_stderr_on() || access("/private/tmp/n48m-nosysprofquirk", F_OK) == 0) return;
    const int nul = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (nul < 0) return;
    (void)dup2(nul, STDERR_FILENO); close(nul);
}
// (the user: "Metal 4'ü kalıcı yap") the KEPT Metal 4 layer switch. The layer's own switch is the file
// /private/tmp/n48m-metal4, read by a line that is a recorded source hunk of the older tests (it stays as it is) and gone at every
// restart. When the root-owned file /Library/GPUBundles/Navi48Metal.metal4-on exists, the first process that loads this bundle and
// may write to /private/tmp puts the switch file back: at boot that is WindowServer (which itself never uses the layer), long before
// any application starts; sandboxed processes just find it there. Remove the kept file (root) to stop this.
// (the user: "kullanıcılar bunla uğraşmasın") Euro Truck Simulator 2 / American Truck Simulator choose their renderer
// from the cvar r_device in config.cfg ("" = the game's default, OpenGL; "vk" = Vulkan through the bundled MoltenVK). On this driver the
// Vulkan path is the fast one (ETS2: OpenGL 8-10 FPS, Vulkan 40-50), but it needed the Steam launch option -rdevice vk. The game reads
// config.cfg before this bundle is loaded and writes its values back when it quits, so the change is made at process exit (after the
// game's own save): an EMPTY r_device becomes "vk" and the next start uses Vulkan. A value the user set ("gl", "vk", anything) is never
// touched. The file is replaced atomically (temporary file + rename, same mode). Result line in /private/tmp/n48m-truckvk.log.
// Off: /private/tmp/n48m-notruckvk or /Library/GPUBundles/Navi48Metal.notruckvk.
static char n48tv_path[1024];
static void n48tv_note(const char *what) {
    const int fd = open("/private/tmp/n48m-truckvk.log", O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return;
    char line[1400]; const int n = snprintf(line, sizeof line, "%ld %s pid %d: %s (%s)\n", (long)time(NULL), getprogname(), getpid(), what, n48tv_path);
    if (n > 0) (void)write(fd, line, (size_t)(n < (int)sizeof line ? n : (int)sizeof line - 1));
    close(fd);
}
static void n48tv_atexit(void) {
    if (access("/private/tmp/n48m-notruckvk", F_OK) == 0 || access("/Library/GPUBundles/Navi48Metal.notruckvk", F_OK) == 0) return;
    const int fd = open(n48tv_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) { n48tv_note("no config.cfg"); return; }
    struct stat st; if (fstat(fd, &st) != 0 || st.st_size <= 0 || st.st_size > (1 << 20)) { close(fd); n48tv_note("config.cfg unreadable"); return; }
    char *buf = malloc((size_t)st.st_size + 1); if (!buf) { close(fd); return; }
    ssize_t got = 0; while (got < st.st_size) { ssize_t r = read(fd, buf + got, (size_t)(st.st_size - got)); if (r <= 0) break; got += r; }
    close(fd); buf[got > 0 ? got : 0] = 0;
    static const char key[] = "uset r_device \"\"";
    char *at = strstr(buf, key);
    if (!at || (at != buf && at[-1] != '\n')) { n48tv_note(strstr(buf, "uset r_device") ? "r_device already set: left as it is" : "no r_device line: left as it is"); free(buf); return; }
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.n48tmp", n48tv_path);
    const int wfd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, st.st_mode & 0777);
    if (wfd < 0) { n48tv_note("cannot write a temporary file"); free(buf); return; }
    const size_t pre = (size_t)(at - buf), klen = sizeof key - 1;
    static const char val[] = "uset r_device \"vk\"";
    BOOL ok = write(wfd, buf, pre) == (ssize_t)pre && write(wfd, val, sizeof val - 1) == (ssize_t)(sizeof val - 1);
    const size_t rest = (size_t)got - pre - klen;
    if (ok && rest) ok = write(wfd, at + klen, rest) == (ssize_t)rest;
    if (close(wfd) != 0) ok = NO;
    if (ok && rename(tmp, n48tv_path) == 0) n48tv_note("r_device \"\" -> \"vk\": the next start uses Vulkan");
    else { unlink(tmp); n48tv_note("write failed: left as it is"); }
    free(buf);
}
__attribute__((constructor)) static void n48_truck_vk(void) {
    const char *pn = getprogname(), *dir = NULL;
    if (!strcmp(pn, "eurotrucks2")) dir = "Euro Truck Simulator 2"; else if (!strcmp(pn, "amtrucks")) dir = "American Truck Simulator";
    if (!dir) return;
    const char *home = getenv("HOME"); if (!home || !*home) return;
    snprintf(n48tv_path, sizeof n48tv_path, "%s/Library/Application Support/%s/config.cfg", home, dir);
    atexit(n48tv_atexit);
}
__attribute__((constructor)) static void n48_m4_keep(void) {
    struct stat ks;
    if (lstat("/Library/GPUBundles/Navi48Metal.metal4-on", &ks) != 0 || ks.st_uid != 0) return;
    if (access("/private/tmp/n48m-metal4", F_OK) == 0) return;
    const int fd = open("/private/tmp/n48m-metal4", O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd >= 0) close(fd);
}
void n48_log(const char *fmt, ...) {
    // The texture-creation line (its call site sits inside a recorded source hunk of the older tests, so the limit is
    // applied here by its format): the first 8, then every 1024th. WindowServer wrote ~3750 of them a minute.
    if (fmt[0] == 'N' && fmt[3] == 'T' && !strncmp(fmt, "N48Texture %p: %lux%lu%s pf", 27)) { static _Atomic uint64_t n_; const uint64_t k_ = atomic_fetch_add(&n_, 1); if (k_ >= 8 && (k_ & 1023) != 0) return; }
    char buf[2048]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    os_log(OS_LOG_DEFAULT, "Navi48Metal: %{public}s", buf);
    if (n48_stderr_on()) fprintf(stderr, "Navi48Metal: %s\n", buf);
}

BOOL n48_is_ws(void) {
    static int v = -1;
    if (v < 0) { const char *p = getprogname(); v = (p && !strcmp(p, "WindowServer")) ? 1 : 0; }
    return v == 1;
}
int n48_m3_app_listed_in(const char *path) {   // M65 (reviewer): is this process named in a root-owned list? Read once (the caller latches). Metal 79: the path is a parameter (on-list and off-list).
    int on = 0; const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC); if (fd < 0) return 0;
    struct stat sb;
    if (fstat(fd, &sb) == 0 && n48m3a_file_ok(S_ISREG(sb.st_mode), sb.st_uid, (unsigned)(sb.st_mode & 0777), (long long)sb.st_size)) {
        char *buf = malloc((size_t)sb.st_size); const ssize_t n = buf ? read(fd, buf, (size_t)sb.st_size) : -1;
        if (n > 0) on = n48m3a_text_matches(buf, (size_t)n, getprogname());
        free(buf);
    }
    close(fd);
    return on;
}
static int n48_m3_app_listed(void) { return n48_m3_app_listed_in(N48M3A_PATH); }
enum n48m3_status n48_m3_status(void) {
    static dispatch_once_t once;
    static enum n48m3_status status;
    // M65 (reviewer): besides the boot-wide switch file, a root-owned list next to the bundle switches single applications on by name
    // (n48_m3apps.h). WindowServer stays excluded by n48m3_policy whatever either says.
    // The implementation is ON for every application unless one of the ways out of n48_m3default.h says otherwise;
    // with the root-owned default-off marker the two switches above decide, as until Metal 78.
    dispatch_once(&once, ^{
        struct stat ms; const int defOff = lstat(N48M3D_DEFAULT_OFF_PATH, &ms) == 0 && ms.st_uid == 0;
        status = n48m3_policy(n48m3d_enabled(defOff, access("/private/tmp/n48m-metal3", F_OK) == 0, n48_m3_app_listed(), access(N48M3D_KILL_PATH, F_OK) == 0,
                                             n48_m3_app_listed_in(N48M3D_OFF_LIST_PATH)), n48_is_ws() ? 1 : 0);
    });
    return status;
}
// Step B (real GPU addresses): vkGetBufferDeviceAddress of the created device (NULL = no addresses), the allocation flag every memory
// a device-address buffer may be bound to must carry, and the buffer's own answer (0 = this resource has no device address).
PFN_vkGetBufferDeviceAddress n48_vkGetBDA;
const VkMemoryAllocateFlagsInfo n48_m3_bda_flags = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
// Metal 52 END gate
BOOL n48_allow(void) {
    const char *e = getenv("N48M_ALLOW");
    return e && !strcmp(e, "1") && geteuid() == 0;
}
BOOL n48_force_fallback(void) {
    const char *e = getenv("N48M_FORCE_FALLBACK");
    return n48_allow() && e && !strcmp(e, "1");
}
// Test hook (root + N48M_ALLOW=1): this process takes the WindowServer branch of the fallback rule (a spvcache miss yields a fallback pipeline,
// not an error) while the lookup stays real, so the hot-swap can be exercised from mtlprobe.
BOOL n48_test_fb_as_ws(void) {
    const char *e = getenv("N48M_TEST_FALLBACK_AS_WS");
    return n48_allow() && e && !strcmp(e, "1");
}
// GPU-apps G4: 1 once the kernel admitted this (non-WindowServer, non-N48M_ALLOW) process as an allow-listed application (n48_admit's probe succeeded).
_Atomic int n48_app_admitted;
BOOL n48a8k_dev;   // VK_KHR_maintenance5 enabled at device creation and VK_FORMAT_A8_UNORM_KHR renderable: A8Unorm render targets (applications only)
static _Atomic uint64_t n48_max_buffer = N48L_MAX_BUFFER_LENGTH;   // -maxBufferLength (n48l_max_buffer of the probe's gtt_max_bo; kill /private/tmp/n48m-nobigbuf264)
uint64_t n48_max_buffer_len(void) { return atomic_load(&n48_max_buffer); }
_Atomic uint64_t n48_budget_cap;   // (C4b) the kernel's VRAM budget for this process (QueryInfo reserved[4..5]); 0 = none known
_Atomic uint64_t n48_card_bytes;   // The card's memory size (the IOPCIDevice's "VRAM,totalMB"), read by the application probe; 0 = unknown
// "VRAM,totalMB" of the GPU's IOPCIDevice, looked up from the accelerator through its parents. 0 when absent or filtered by a sandbox.
static uint64_t n48_card_vram_bytes(io_service_t svc) {
    if (!svc) return 0;
    uint64_t mb = 0;
    CFTypeRef v = IORegistryEntrySearchCFProperty(svc, kIOServicePlane, CFSTR("VRAM,totalMB"), kCFAllocatorDefault, kIORegistryIterateRecursively | kIORegistryIterateParents);
    if (v) {
        if (CFGetTypeID(v) == CFNumberGetTypeID()) { long long n = 0; if (CFNumberGetValue((CFNumberRef)v, kCFNumberLongLongType, &n) && n > 0) mb = (uint64_t)n; }
        else if (CFGetTypeID(v) == CFDataGetTypeID() && CFDataGetLength((CFDataRef)v) >= 4) { uint32_t n = 0; memcpy(&n, CFDataGetBytePtr((CFDataRef)v), sizeof n); mb = n; }
        CFRelease(v);
    }
    return mb >= 256u && mb <= (1u << 20) ? mb << 20 : 0;   // 256 MiB .. 1 TiB, anything else is not believed
}
BOOL n48_fallback_ok(void) { return n48g_fallback_ok(n48_is_ws(), n48_force_fallback(), n48_test_fb_as_ws(), atomic_load(&n48_app_admitted)) ? YES : NO; }

// Crash counter (#12 R3): counts only ABNORMAL ends. One line per instance start: "<epoch> <pid>". An instance that committed a
// first successful command buffer appends "<pid> <start epoch> <now>" to N48_OK_FILE (n48_mark_clean) and no longer counts: normal
// logouts, logins and restarts do not trip the rule; >= 3 instances within 300 s that never got clean still decline.
// Old-format lines (no pid) count as before. Paths are N48_STARTS_FILE / N48_OK_FILE, or (test hook, needs N48M_ALLOW)
// N48M_TEST_COUNTER=<path> (ok file <path>.ok), which also enables the counter outside WindowServer.
static char n48_ok_path[1100];
static long long n48_start_epoch;
static _Atomic int n48_counter_on, n48_clean_done;
static BOOL n48_counter_tripped(int *countOut) {
    const char *path = N48_STARTS_FILE;
    const char *tp = getenv("N48M_TEST_COUNTER");
    if (n48_allow() && tp && tp[0]) { path = tp; snprintf(n48_ok_path, sizeof n48_ok_path, "%s.ok", tp); }
    else if (!n48_is_ws()) return NO;
    else snprintf(n48_ok_path, sizeof n48_ok_path, "%s", N48_OK_FILE);
    time_t now = time(NULL); int count = 1, cleaned = 0;
    NSMutableSet *clean = [NSMutableSet set];
    FILE *f = fopen(n48_ok_path, "r");
    if (f) { char line[96]; while (fgets(line, sizeof line, f)) { long long pid = 0, st = 0; if (sscanf(line, "%lld %lld", &pid, &st) == 2) [clean addObject:[NSString stringWithFormat:@"%lld/%lld", pid, st]]; } fclose(f); }
    f = fopen(path, "r");
    if (f) { char line[64]; while (fgets(line, sizeof line, f)) {
        long long t = 0, pid = 0; int n = sscanf(line, "%lld %lld", &t, &pid);
        if (n < 1 || t <= 0 || now - t < 0 || now - t > 300) continue;
        if (n == 2 && [clean containsObject:[NSString stringWithFormat:@"%lld/%lld", pid, t]]) { cleaned++; continue; }
        count++; }
        fclose(f); }
    n48_start_epoch = (long long)now;
    int fd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0644);
    if (fd >= 0) { char b[48]; int n = snprintf(b, sizeof b, "%lld %d\n", (long long)now, (int)getpid()); (void)!write(fd, b, (size_t)n); close(fd); }
    else N48LOG("counter: cannot append to %s (errno %d)", path, errno);
    atomic_store(&n48_counter_on, 1);
    N48LOG("counter: %d abnormal start(s) in the last 300 s including this one (%d earlier instance(s) reached clean and are not counted)", count, cleaned);
    if (countOut) *countOut = count;
    return count >= 3;
}
// Called after the first successfully completed command buffer of an admitted instance that is counted.
void n48_mark_clean(void) {
    if (!atomic_load(&n48_counter_on) || atomic_exchange(&n48_clean_done, 1)) return;
    int fd = open(n48_ok_path, O_WRONLY | O_APPEND | O_CREAT, 0644);
    if (fd < 0) { N48LOG("clean marker: cannot append to %s (errno %d)", n48_ok_path, errno); return; }
    char b[96]; int n = snprintf(b, sizeof b, "%d %lld %lld\n", (int)getpid(), n48_start_epoch, (long long)time(NULL)); (void)!write(fd, b, (size_t)n); close(fd);
    N48LOG("clean marker written to %s (first completed command buffer)", n48_ok_path);
}

// The Metal nub among the accelerator's IOService-plane parents. Navi48Accel 0.0.15 makes the GPU's IOPCIDevice the
// accelerator's FIRST parent (DaVinci Resolve's GPU detection matches the first parent with the PCI device) and the nub the second one, so
// "the first parent" is no longer the nub. Returns the nub (+1 reference, release it) or, when no parent is a Navi48MetalNub (an older
// accel kext: the nub IS the only parent), the first parent exactly as before. KERN_SUCCESS / failure as IORegistryEntryGetParentEntry.
static kern_return_t n48_nub_entry(io_registry_entry_t port, io_registry_entry_t *nub) {
    *nub = 0;
    io_iterator_t it = 0;
    if (IORegistryEntryGetParentIterator(port, kIOServicePlane, &it) == KERN_SUCCESS && it) {
        io_registry_entry_t p;
        while ((p = IOIteratorNext(it))) {
            if (!*nub && IOObjectConformsTo(p, "Navi48MetalNub")) { *nub = p; continue; }
            IOObjectRelease(p);
        }
        IOObjectRelease(it);
        if (*nub) return KERN_SUCCESS;
    }
    return IORegistryEntryGetParentEntry(port, kIOServicePlane, nub);
}

// N48G_FLAG_ABSENT (-1) = property absent (or filtered by a sandbox: the registry cannot tell), N48G_FLAG_NONUB (-2) = the nub could not be reached, 0 = false/zero, 1 = true.
// Reads a numeric/boolean property from the accelerator's parent (the nub). WindowServer treats -1 and -2 alike (proceed); everything else declines on them (n48_gate.h).
static int n48_nub_flag(uint32_t port, CFStringRef name) {
    io_registry_entry_t parent = 0;
    if (n48_nub_entry((io_registry_entry_t)port, &parent) != KERN_SUCCESS || !parent) return N48G_FLAG_NONUB;
    CFTypeRef v = IORegistryEntryCreateCFProperty(parent, name, kCFAllocatorDefault, 0);
    IOObjectRelease(parent);
    if (!v) return N48G_FLAG_ABSENT;
    int r = N48G_FLAG_ABSENT;
    if (CFGetTypeID(v) == CFNumberGetTypeID()) { int x = 0; CFNumberGetValue((CFNumberRef)v, kCFNumberIntType, &x); r = x ? 1 : 0; }
    else if (CFGetTypeID(v) == CFBooleanGetTypeID()) r = CFBooleanGetValue((CFBooleanRef)v) ? 1 : 0;
    CFRelease(v);
    return r;
}
// "Navi48,Ready": absent (old kexts) -> proceed. N48M_TEST_READY overrides.
static int n48_nub_ready(uint32_t port) {
    const char *th = getenv("N48M_TEST_READY");
    if (n48_allow() && th && th[0]) return atoi(th) ? 1 : 0;
    return n48_nub_flag(port, CFSTR("Navi48,Ready"));
}
// #12 R3: "Navi48,AutoDisarmed" = 1 (kernel disarmed the display pipe after a fault) -> decline; absent -> ignore. N48M_TEST_AUTODISARMED overrides.
static int n48_nub_autodisarmed(uint32_t port) {
    const char *th = getenv("N48M_TEST_AUTODISARMED");
    if (n48_allow() && th && th[0]) return atoi(th) ? 1 : 0;
    return n48_nub_flag(port, CFSTR("Navi48,AutoDisarmed"));
}
static long long n48_exe_age_s(void) {
    struct stat st; if (stat(N48_LATE_OFF_FILE, &st) == 0) return -1;
    char path[PATH_MAX]; uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0 || stat(path, &st) != 0) return -1;
    return (long long)time(NULL) - (long long)st.st_ctime;
}
// What the card is, for -productName (below): the graphics core version of QueryInfo (n48n_info.gc_version at 20: major << 16 | minor << 8 | rev;
// 12.0.0 = Navi 44, 12.0.1 = Navi 48) as the probe read it, and the accelerator port of this process.
_Atomic uint32_t n48_card_gc, n48_name_port;
static const char *n48_app_probe(uint32_t port) {
    io_service_t svc = (io_service_t)port;   // G6: the accelerator port (0 = none); never released here
    io_connect_t conn = 0; kern_return_t kr = KERN_FAILURE, hk = KERN_FAILURE, ik = KERN_FAILURE; uint32_t infoFlags = 0, budgetFlags = 0, capLo = 0, capHi = 0; uint64_t gttMaxBo = 0;
    int v = N48G_PROBE_NOSVC; const long long age = n48_exe_age_s(); const int lateMax = n48g_late_tries(age);
    for (int round = 0;; round++) {   // One pass, repeated only for a freshly installed program the kernel refused (n48g_late_retry)
    conn = 0; kr = hk = ik = KERN_FAILURE; infoFlags = budgetFlags = capLo = capHi = 0; gttMaxBo = 0;
    if (svc) {
        for (int tries = 0;; tries++) {
            kr = IOServiceOpen(svc, mach_task_self(), N48G_UC_TYPE, &conn);
            if (!n48g_probe_retry((uint32_t)kr, tries)) break;
            usleep(10000);
        }
        if (kr == KERN_SUCCESS) {
            uint64_t in[2] = { 1ull, N48G_HELLO_F_MINOR }, out[4] = { 0 }; uint32_t outCnt = 4;
            hk = IOConnectCallScalarMethod(conn, N48G_SEL_HELLO, in, 2, out, &outCnt);
            if (hk == KERN_SUCCESS) {
                uint8_t info[N48G_INFO_SIZE]; size_t isz = sizeof info; memset(info, 0, sizeof info);
                ik = IOConnectCallStructMethod(conn, N48G_SEL_QUERYINFO, NULL, 0, info, &isz);
                if (ik == KERN_SUCCESS && isz == sizeof info) { uint32_t gcv = 0; memcpy(&gcv, info + 20, sizeof gcv); if (gcv) atomic_store(&n48_card_gc, gcv); memcpy(&infoFlags, info + N48G_INFO_FLAGS_OFF, sizeof infoFlags); memcpy(&budgetFlags, info + N48G_INFO_BUDGET_OFF, sizeof budgetFlags); memcpy(&gttMaxBo, info + N48L_INFO_GTT_MAX_BO_OFF, sizeof gttMaxBo); memcpy(&capLo, info + N48L_INFO_BUDGET_CAP_OFF, sizeof capLo); memcpy(&capHi, info + N48L_INFO_BUDGET_CAP_OFF + 4u, sizeof capHi); } else if (ik == KERN_SUCCESS) ik = KERN_FAILURE;
            }
            IOServiceClose(conn);   // the session is released at once; Mesa opens its own later
        }
    }
    v = n48g_probe_verdict(svc != 0, (uint32_t)kr, (uint32_t)hk, (uint32_t)ik, infoFlags, budgetFlags);
    if (!n48g_late_retry(v, round, lateMax)) {
        if (round > 0) N48LOG("APP probe: late admission: %s after %d ms (program installed %lld s ago)", v == N48G_PROBE_OK ? "ADMITTED" : "still refused", round * N48G_LATE_STEP_MS, age);
        break;
    }
    if (round == 0) N48LOG("APP probe: refused, but this program was installed %lld s ago: asking the kernel again for up to %d ms (the allow-list service adds new applications)", age, N48G_LATE_TRIES * N48G_LATE_STEP_MS);
    usleep(N48G_LATE_STEP_MS * 1000);
    }
    if (v != N48G_PROBE_OK) N48LOG("APP probe: declined (%s): open 0x%x hello 0x%x info 0x%x flags 0x%x budget 0x%x", n48g_probe_text(v), (unsigned)kr, (unsigned)hk, (unsigned)ik, infoFlags, budgetFlags);
    else {
        atomic_store(&n48_budget_cap, n48l_budget_cap(budgetFlags, capLo, capHi));
        if (access("/private/tmp/n48m-nobigbuf264", F_OK) != 0) atomic_store(&n48_max_buffer, n48l_max_buffer(gttMaxBo));
        if (access("/private/tmp/n48m-bigbuf264-force", F_OK) == 0) atomic_store(&n48_max_buffer, N48L_MAX_BUFFER_CEIL);   // TEST ONLY (Private path above 1 GiB on an older kernel)
        atomic_store(&n48_card_bytes, n48_card_vram_bytes(svc));
        N48LOG("APP probe: the kernel admitted this process (allow-listed application): GPU path enabled for %s; VRAM budget %llu MiB, card %llu MiB (recommendedMaxWorkingSetSize %llu MiB, maxBufferLength %llu MiB)", getprogname(),
               (unsigned long long)(atomic_load(&n48_budget_cap) >> 20), (unsigned long long)(atomic_load(&n48_card_bytes) >> 20),
               (unsigned long long)(n48l_reported_set(atomic_load(&n48_budget_cap), atomic_load(&n48_card_bytes)) >> 20), (unsigned long long)(n48_max_buffer_len() >> 20));
    }
    return v == N48G_PROBE_OK ? NULL : n48g_probe_text(v);
}

// NULL = admit, else the reason for declining (static string).
const char *n48_admit(uint32_t port) {
    const int cls = n48g_class(n48_is_ws(), n48_allow());
    const int isWs = cls == N48G_CLASS_WS;
    // (G4 review HIGH 2) root and daemons (euid < 501) that are neither WindowServer nor an N48M_ALLOW tool are declined BY CLASS, first of all, exactly as in 0.0.632: no kernel open for them.
    if (n48g_declined_by_class(cls, (uint32_t)geteuid())) return N48G_DECLINE_BY_CLASS_TEXT;
    // The kill file. Outside WindowServer a stat that fails for any reason but "no such file" (a sandbox answers EPERM) declines: fail CLOSED (n48_gate.h).
    struct stat st;
    const int srcRc = stat(N48_KILL_FILE, &st), srcErr = errno;
    const int ks = n48g_kill_state(srcRc, srcErr);
    int killIgnored = 0;
    if (ks == N48G_KILL_PRESENT) {
        // S5.2b root test path: ignored ONLY by a non-WindowServer root process with N48M_ALLOW=1 and N48M_TEST_IGNORE_KILL=1 (WindowServer never is).
        killIgnored = n48df_off_file_ignored((int)geteuid(), getenv("N48M_ALLOW"), getenv("N48M_TEST_IGNORE_KILL"), n48_is_ws());
        if (!killIgnored) return "kill file " N48_KILL_FILE " exists";
        N48LOG("admit: kill file " N48_KILL_FILE " exists but is IGNORED (root test bypass N48M_ALLOW=1 + N48M_TEST_IGNORE_KILL=1, not WindowServer)");
    }
    if (n48g_kill_declines(isWs, ks, killIgnored)) {
        N48LOG("admit: kill file " N48_KILL_FILE " could not be checked (stat errno %d): declining outside WindowServer (fail closed)", srcErr);
        return "kill file " N48_KILL_FILE " could not be read (fail closed outside WindowServer)";
    }
    const int rdy = n48_nub_ready(port);
    if (n48g_ready_declines_cls(cls, rdy)) return rdy == 0 ? "nub property Navi48,Ready is 0" : "nub property Navi48,Ready is absent or unreadable (fail closed for a root tool)";   // An application with a filtered property goes on to the kernel probe
    if (n48g_autodisarm_declines(isWs, n48_nub_autodisarmed(port))) return "nub property Navi48,AutoDisarmed is 1";
    int count = 0;
    if (n48_counter_tripped(&count)) return "crash counter: >= 3 starts within 300 s";
    if (cls == N48G_CLASS_OTHER) {   // not WindowServer, not an N48M_ALLOW root tool: only the kernel can admit it
        const char *why = n48_app_probe(port);
        if (why) return why;
        atomic_store(&n48_app_admitted, 1);
    }
    return NULL;
}
BOOL n48_headless(void) {
    static BOOL v; static dispatch_once_t once;
    dispatch_once(&once, ^{ struct stat st; v = stat(N48_HEADLESS_NO, &st) != 0; });
    return v;
}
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
    if (access(marker, F_OK) == 0) { unlink(N48PC.path); unlink(marker); N48LOG("T2 pipeline cache: a previous load never finished (%s present): cache file discarded", marker); }
    void *buf = NULL; size_t flen = 0; const void *payload = NULL; size_t plen = 0; int c = -1;
    int fd = open(N48PC.path, O_RDONLY);
    if (fd >= 0) {
        struct stat st;
        if (fstat(fd, &st) == 0 && st.st_size > 0 && (uint64_t)st.st_size <= N48PC_MAX_PAYLOAD + sizeof(n48pc_hdr) && (buf = malloc((size_t)st.st_size))) {
            size_t got = 0; while (got < (size_t)st.st_size) { ssize_t n = read(fd, (char *)buf + got, (size_t)st.st_size - got); if (n <= 0) break; got += (size_t)n; }
            flen = got;
        }
        close(fd);
        if (buf) { c = n48pc_check(buf, flen, N48PC.key, N48PC.uuid, N48PC.vendor, N48PC.device, &payload, &plen);
                   if (c) { N48LOG("T2 pipeline cache: %s ignored: %s", N48PC.path, n48pc_why(c)); payload = NULL; plen = 0; } }
        else N48LOG("T2 pipeline cache: %s unreadable/empty/oversized, ignored", N48PC.path);
    } else N48LOG("T2 pipeline cache: no file %s yet (cold start; saving %s)", N48PC.path, N48PC.save ? "ON" : "OFF in this process");
    VkPipelineCacheCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, .initialDataSize = plen, .pInitialData = payload };
    int mk = -1; if (payload) mk = open(marker, O_WRONLY | O_CREAT, 0644);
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
            int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644); BOOL ok = NO; int en = 0;
            if (fd >= 0) {
                size_t put = 0, tot = sizeof hd + sz; while (put < tot) { ssize_t n = write(fd, buf + put, tot - put); if (n <= 0) break; put += (size_t)n; }
                ok = put == tot && fsync(fd) == 0; en = errno; close(fd);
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
static void n48_m6_report(void);
static void n48_imp_latch(void);
static void n48_imp_tick(void);
static void n48_imp_report(unsigned tick);
static void n48_led_report(unsigned tick);
static void n48sh_tick(unsigned tick);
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
                have12.descriptorBindingUpdateUnusedWhilePending, have12.scalarBlockLayout };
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
        n48gl109_chain(&dci,NO,VK_SUCCESS);
        r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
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
static BOOL n48_bigpool(void) { static int v = -1; if (v < 0) v = (n48_adobe_media_app() && access("/private/tmp/n48m-nobigpool", F_OK) != 0) ? 1 : 0; return v == 1; }
static void n48_pool_latch(void) {
    static int done; if (done) return; done = 1;
    N48P.on = access(N48_POOL_FILE, F_OK) == 0 || access(N48_POOL_FILE "-off", F_OK) != 0;   //: DEFAULT ON; /private/tmp/n48m-pool-off disables
    n48p_init(&N48P.p, N48P.on);
    if (N48P.on && n48_bigpool()) { N48P.p.recMax = 256ULL << 20; N48P.p.recCap = 3ULL << 30; N48P.p.deferMax = 3ULL << 30;
        N48LOG("Metal 204: big recycling ON for this Adobe application: whole allocations up to %llu MiB, %llu MiB cached / deferred (/private/tmp/n48m-nobigpool turns it off)",
               (unsigned long long)(N48P.p.recMax >> 20), (unsigned long long)(N48P.p.recCap >> 20)); }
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
uint64_t n48_fence_open(void) { pthread_mutex_lock(&N48P.mu); uint64_t s = n48p_submit(&N48P.p); pthread_mutex_unlock(&N48P.mu); return s; }
void n48_fence_close(uint64_t s) { if (!s) return; pthread_mutex_lock(&N48P.mu); n48p_done(&N48P.p, s); pthread_mutex_unlock(&N48P.mu); }
// Descriptor pools: a command buffer's pools go back here at dealloc (after its fence) instead of being destroyed.
BOOL n48_dp_give(VkDescriptorPool dp) {
    if (!N48P.on || !N48P.rdp) return NO;
    // Applications keep up to 4096 pools (was 32, still 32 in WindowServer). A game with thousands of draws a frame uses hundreds of
    // pools (256 sets each) across the command buffers in flight; beyond 32 each one was destroyed at -dealloc and created again at the next draw
    // that needed one, a kernel buffer create + map and a destroy + unmap every time: measured (sample, Rise of the Tomb Raider's benchmark) at
    // 50 - 67 % of both render threads in vkCreateDescriptorPool and 87 - 90 % of the completion queue in vkDestroyDescriptorPool.
    static size_t cap; if (!cap) cap = n48_is_ws() ? 32 : 4096;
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
struct N48DO_s N48DO = { .mu = PTHREAD_MUTEX_INITIALIZER };
_Atomic int n48_dw_logged;   // P5b: how many "scanout: display write" lines n48s_disp_account has printed (it prints the pipeline-name list of the first 20 only)
static void n48_drawopt_latch(void) {
    static int done; if (done) return; done = 1;
    N48DO.on = access(N48_DRAWOPT_FILE, F_OK) == 0 || access(N48_DRAWOPT_FILE "-off", F_OK) != 0;   //: DEFAULT ON; /private/tmp/n48m-drawopt-off disables
    if (N48DO.on) { N48DO.rp = (n48dc_rpcache *)calloc(1, sizeof *N48DO.rp); if (!N48DO.rp) N48DO.on = NO; }
    if (!N48DO.on) { N48LOG("T1 drawopt: OFF (no %s at device creation; latched for the life of this process)", N48_DRAWOPT_FILE); return; }
    N48LOG("T1 drawopt: ON (%s present at device creation; latched for the life of this process): descriptor-set reuse, pipeline-bind skip, variant cache, render-pass cache (<= %d)", N48_DRAWOPT_FILE, N48DC_RP_CAP);
}
static void n48_drawopt_report(unsigned tick) {
    if (!N48DO.on) return;
    uint64_t d = atomic_load(&N48DO.draws), sr = atomic_load(&N48DO.setsReused), sa = atomic_load(&N48DO.setsAlloc), ps = atomic_load(&N48DO.pipesSkipped), pb = atomic_load(&N48DO.pipesBound),
             pc = atomic_load(&N48DO.pcHits), rh = atomic_load(&N48DO.rpHits), rc = atomic_load(&N48DO.rpCreated), ru = atomic_load(&N48DO.rpUncached), sig = d + sr + sa + ps + pb + pc + rh + rc + ru;
    if (sig != N48DO.lastSig || tick % 6 == 5) {
        N48DO.lastSig = sig;
        N48LOG("T1 drawopt: draws %llu, descriptor sets reused %llu / allocated %llu, pipeline binds skipped %llu / done %llu, pipelineForTopology cache hits %llu, render passes cached(hit) %llu / created %llu / uncached(cap) %llu [%s pid %d, cumulative]",
               (unsigned long long)d, (unsigned long long)sr, (unsigned long long)sa, (unsigned long long)ps, (unsigned long long)pb, (unsigned long long)pc, (unsigned long long)rh, (unsigned long long)rc, (unsigned long long)ru, getprogname(), (int)getpid());
    }
}

// ---------------------------------------------------------------------------------------------------------------
// P4 import cache (n48_impcache.h decides, this block does the Vulkan / CF calls). ON by default since build 16 (F2); the kill file /private/tmp/n48m-noimpcache switches it OFF, latched ONCE at device creation;
// OFF = -initWithDevice:descriptor:iosurface:plane: and -dealloc run the per-texture import exactly as before (`_impShared` stays NO).
//  * One VkDeviceMemory import per live IOSurface (key id + base + import size), shared by all its textures; kept 2 s after the last texture died, <= 128 MiB unused.
//  * The cache holds its own CFRetain on the IOSurface for as long as it keeps the import (NOT IOSurfaceIncrementUseCount: that stays per texture).
//  * An import given up is vkFreeMemory'd only once the P1 fence has cleared the serial taken when it was given up (stamp 0 / completed 0 when the pool is OFF = as today).
// ---------------------------------------------------------------------------------------------------------------
static int n48s_noquick246(void) {   // 1 = the kill file /private/tmp/n48m-noquick246 is there (looked at once a second)
    static _Atomic uint64_t next; static _Atomic int val;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) atomic_store(&val, access("/private/tmp/n48m-noquick246", F_OK) == 0);
    return atomic_load(&val);
}
struct N48IC_s N48IC = { .mu = PTHREAD_MUTEX_INITIALIZER };
static void n48_imp_latch(void) {
    static int done; if (done) return; done = 1;
    N48IC.on = n48ic_default_on(access(N48_IMPCACHE_KILL_FILE, F_OK) == 0) ? YES : NO;   // build 16 (F2): default ON
    n48ic_init(&N48IC.c, N48IC.on);
    // Two classes of unused imports (n48_impcache.h) in every process except WindowServer; kill file /private/tmp/n48m-imp-oneclass.
    N48IC.c.twoClass = N48IC.on && !n48_is_ws() && access("/private/tmp/n48m-imp-oneclass", F_OK) != 0;
    {   // Adobe video / image applications keep a pool of big window and monitor surfaces (Premiere Pro 2026: 9 - 36 RGBA16F
        // surfaces of 75 MB) that come round after seconds (a hover on the Export page menus). Under the two-class rule none was ever
        // "proven" (0 of 100), every one was given up after 1 s and imported again (20 - 140 ms each: the Export page stuttered).
        // Here: ONE class, unused imports kept 30 s (still inside N48IC_CAP). Kill file /private/tmp/n48m-imp-adobe-off.
        const char *pn = getprogname();
        if (N48IC.on && pn && !n48_is_ws() && (!strncmp(pn, "Adobe Premiere Pro", 18) || !strncmp(pn, "Adobe Media Encoder", 19) || !strncmp(pn, "Adobe Photoshop", 15) ||
            !strncmp(pn, "Adobe After Effects", 19)) && access("/private/tmp/n48m-imp-adobe-off", F_OK) != 0) {
            N48IC.c.twoClass = 0; N48IC.c.idleNs = 30000000000ULL;
            N48LOG("Metal 198 impcache: %s keeps unused imports %llu ms (one class)", pn, (unsigned long long)(N48IC.c.idleNs / 1000000ULL));
        }
    }
    if (N48IC.c.twoClass) N48LOG("P4 impcache: two classes: an import never taken again is kept %llu ms and <= %llu MiB of such; one taken again after being unused keeps the values below",
        (unsigned long long)(N48IC_LOW_IDLE_NS / 1000000ULL), (unsigned long long)(N48IC_LOW_CAP >> 20));
    if (N48IC.on) N48LOG("P4 impcache: ON (default since build 16; kill file %s absent at device creation; latched for the life of this process): one shared import per IOSurface, kept %llu ms after its last texture, <= %llu MiB unused, frees fence-gated (%s)",
        N48_IMPCACHE_KILL_FILE, (unsigned long long)(N48IC_IDLE_NS / 1000000ULL), (unsigned long long)(N48IC_CAP >> 20), N48P.on ? "P1 fence" : "pool OFF: kernel idle wait as today");
    else N48LOG("P4 impcache: OFF (kill file %s present at device creation; latched for the life of this process)", N48_IMPCACHE_KILL_FILE);
}
static void n48_imp_fence(uint64_t *stamp, uint64_t *completed) {
    *stamp = 0; *completed = 0;
    if (!N48P.on) return;
    pthread_mutex_lock(&N48P.mu); *stamp = N48P.p.submitted; *completed = N48P.p.completed; pthread_mutex_unlock(&N48P.mu);
}
// Frees released imports the fence allows (vkFreeMemory is the slow kernel call: no mutex held), at most `max` of them (0 = all), on the
// caller's thread. Returns how many were freed.
static unsigned n48_imp_drain_some(unsigned max) {
    if (!N48IC.on) return 0;
    uint64_t st, comp; n48_imp_fence(&st, &comp); unsigned n = 0;
    while (!max || n < max) {
        n48ic_rel o; pthread_mutex_lock(&N48IC.mu); int got = n48ic_pop(&N48IC.c, comp, &o); pthread_mutex_unlock(&N48IC.mu);
        if (!got) break;
        vkFreeMemory(N48R.dev, (VkDeviceMemory)o.mem, NULL);
        @synchronized ([Navi48Device class]) { N48R.impTotal -= o.size; }
        if (o.owner) CFRelease((IOSurfaceRef)o.owner);
        n++;
    }
    return n;
}
static void n48_imp_drain_now(void) { (void)n48_imp_drain_some(0); }
// Frees released imports until at least `want` bytes are back (or nothing more may be freed). Returns the bytes freed.
static uint64_t n48_imp_drain_bytes(uint64_t want) {
    if (!N48IC.on) return 0;
    uint64_t st, comp; n48_imp_fence(&st, &comp); uint64_t freed = 0;
    while (freed < want) {
        n48ic_rel o; pthread_mutex_lock(&N48IC.mu); int got = n48ic_pop(&N48IC.c, comp, &o); pthread_mutex_unlock(&N48IC.mu);
        if (!got) break;
        vkFreeMemory(N48R.dev, (VkDeviceMemory)o.mem, NULL);
        @synchronized ([Navi48Device class]) { N48R.impTotal -= o.size; }
        if (o.owner) CFRelease((IOSurfaceRef)o.owner);
        freed += o.size;
    }
    return freed;
}
// Before a new import of `ialloc` bytes, make room under the kernel's per-client cap (n48_impcache.h n48ic_room_needed).
static void n48_imp_make_room(size_t ialloc, uint64_t st) {
    if (!N48IC.on) return;
    uint64_t held; @synchronized ([Navi48Device class]) { held = N48R.impTotal; }
    const uint64_t need = n48ic_room_needed(held, (uint64_t)ialloc);
    if (!need) return;
    pthread_mutex_lock(&N48IC.mu);
    const uint64_t queued = n48ic_queued_bytes(&N48IC.c);
    const size_t k = queued < need ? n48ic_flush_some(&N48IC.c, st, need - queued) : 0;   // what is already queued counts first
    pthread_mutex_unlock(&N48IC.mu);
    const uint64_t freed = n48_imp_drain_bytes(need);
    N48LOGR("P4 impcache: room: %llu MiB held + %zu KiB asked is past the line (%llu MiB): gave back %zu unused import(s), freed %llu MiB of %llu MiB wanted",
            (unsigned long long)(held >> 20), ialloc >> 10, (unsigned long long)((N48IC_KERNEL_CAP - N48IC_HEADROOM) >> 20), k, (unsigned long long)(freed >> 20), (unsigned long long)(need >> 20));
}
static void n48_imp_drain(void) { (void)n48_imp_drain_some(N48_IMP_DRAIN_BATCH); }
static void n48_imp_tick(void) {
    if (!N48IC.on) return;
    uint64_t st, comp; n48_imp_fence(&st, &comp);
    pthread_mutex_lock(&N48IC.mu); n48ic_trim(&N48IC.c, n48_now(), st); pthread_mutex_unlock(&N48IC.mu);
    (void)n48_imp_drain_some(16u);   // The 10 s tick thread takes a larger bite (nothing waits on it)
}
// Every import allocation goes through here so the F1 test hook can refuse it: N48M_TEST_IMPORT_FAIL_EVERY=<n> (root + N48M_ALLOW=1) fails every n-th attempt like a kernel that is out of import budget.
static unsigned long n48f1_ctr;
static unsigned n48f1_every = (unsigned)-1;
VkResult n48_import_alloc(const VkMemoryAllocateInfo *ma, VkDeviceMemory *out) {
    if (n48f1_every == (unsigned)-1) { const char *e = getenv("N48M_TEST_IMPORT_FAIL_EVERY"); n48f1_every = (n48_allow() && e) ? (unsigned)atoi(e) : 0; }
    if (n48f1_inject(n48f1_every, &n48f1_ctr)) { *out = VK_NULL_HANDLE; return VK_ERROR_OUT_OF_DEVICE_MEMORY; }
    return vkAllocateMemory(N48R.dev, ma, NULL, out);
}
// The shared import of `s` (ma = the import allocate info). *hit YES = an existing import was reused.
VkResult n48_imp_get(IOSurfaceRef s, void *base, size_t ialloc, const VkMemoryAllocateInfo *ma, VkDeviceMemory *out, BOOL *hit) {
    uint64_t st, comp; n48_imp_fence(&st, &comp); *hit = NO;
    uint32_t id = IOSurfaceGetID(s); void *m = NULL;
    pthread_mutex_lock(&N48IC.mu); int h = n48ic_acquire(&N48IC.c, id, (uint64_t)(uintptr_t)base, ialloc, n48_now(), st, &m); pthread_mutex_unlock(&N48IC.mu);
    if (h) { *out = (VkDeviceMemory)m; *hit = YES; return VK_SUCCESS; }
    n48_imp_make_room(ialloc, st);   // Stay under the kernel's per-client cap instead of running into it
    VkDeviceMemory mem = VK_NULL_HANDLE; VkResult r = n48_import_alloc(ma, &mem);
    if (r != VK_SUCCESS) {   // out of kernel imports (256 MiB per client): give back the unused cached ones the fence has cleared, once (F1: the caller then falls back to a GPU-only texture, never nil)
        // The oldest unused ones first (four times what is asked, at least 256 MiB); everything only if that was not enough.
        const uint64_t want = (uint64_t)ialloc * 4u > (256ull << 20) ? (uint64_t)ialloc * 4u : (256ull << 20);
        pthread_mutex_lock(&N48IC.mu); size_t k = n48ic_flush_some(&N48IC.c, st, want); pthread_mutex_unlock(&N48IC.mu);
        if (k) { n48_imp_drain_now(); r = n48_import_alloc(ma, &mem); }   // Synchronous here (the room is needed now)
        if (r != VK_SUCCESS) {
            pthread_mutex_lock(&N48IC.mu); k = n48ic_flush(&N48IC.c, st); pthread_mutex_unlock(&N48IC.mu);
            if (k) { n48_imp_drain_now(); r = n48_import_alloc(ma, &mem); }
            N48LOG("P4 impcache: an import of %zu bytes was refused twice (VkResult %d after giving back every unused import)", ialloc, (int)r);
        }
    }
    if (r != VK_SUCCESS) { *out = VK_NULL_HANDLE; return r; }
    // In WindowServer a single-plane surface's import is "quick": until it is taken again after being unused it is
    // kept 1 s and inside the unproven budget (N48IC_LOW_IDLE_NS / N48IC_LOW_CAP) instead of 5 s inside 2 GiB. Edge playing a video
    // (OpenAnime, 3 Dec) made a new 3776x1984 window surface ~15 times a second; WindowServer kept ~2 GiB of those it would never see
    // again, each held its VRAM shadow, the kernel's 64-entry shadow table stayed full and every new surface was drawn and composited
    // through system memory (GPU busy ~95 %). Surfaces that come round (display surfaces, swap chains) are proven at their first reuse
    // and keep the old rule; planar surfaces (decoder pictures) are never quick. Off: /private/tmp/n48m-noquick246 (looked at once a second).
    const int quick246 = n48_is_ws() && IOSurfaceGetPlaneCount(s) == 0 && !n48s_noquick246();
    pthread_mutex_lock(&N48IC.mu); n48ic_add(&N48IC.c, id, (uint64_t)(uintptr_t)base, ialloc, (void *)mem, (void *)CFRetain(s)); if (quick246 && N48IC.c.n) N48IC.c.e[N48IC.c.n - 1].quick = 1; pthread_mutex_unlock(&N48IC.mu);
    *out = mem; return VK_SUCCESS;
}
void n48_imp_put(VkDeviceMemory mem) {
    uint64_t st, comp; n48_imp_fence(&st, &comp);
    pthread_mutex_lock(&N48IC.mu); n48ic_unref(&N48IC.c, (void *)mem, n48_now(), st); pthread_mutex_unlock(&N48IC.mu);
    n48_imp_drain();
}
static int n48w273_on(void) {
    if (!n48_is_ws()) return 0;
    static _Atomic uint64_t next; static _Atomic int val = 1;
    const uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &(uint64_t){ nx }, now + 1000000000ull)) {
        const int v = access("/private/tmp/n48m-nows273", F_OK) != 0;
        if (atomic_exchange(&val, v) != v || nx == 0) N48LOG("Metal 273: WindowServer shadows from 4 MiB, opt-out only for surfaces changed on most touches (30 s): %s", v ? "ON" : "OFF (/private/tmp/n48m-nows273)");
    }
    return atomic_load(&val);
}
// Frame pacing in WindowServer. The emulated VBL of RDNA4FB does not hold WindowServer back: with the pointer moving over
// Photoshop on the 4K it composited 400-650 frames a second (the display shows 160), each with the full-window glass rim passes (3-4 ms GPU), and the
// GPU queue backed up (10-20 ms). A frame that is about to be presented waits until 6 ms have passed since the previous present attempt on the same
// display (at most ~166 a second per display, as a real vsync would). Off: /private/tmp/n48m-nopace274 (looked at once a second).
static int n48p274_on(void) {
    if (!n48_is_ws()) return 0;
    static _Atomic uint64_t next; static _Atomic int val = 0;
    const uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &(uint64_t){ nx }, now + 1000000000ull)) {
        // OFF by default. The 6 ms wait before a commit broke context menus (desktop / Finder right click) and did not fix the Photoshop lag
        // (the hardware cursor did). On only when /private/tmp/n48m-pace274 exists.
        const int v = access("/private/tmp/n48m-pace274", F_OK) == 0;
        if (atomic_exchange(&val, v) != v || nx == 0) N48LOG("Metal 274: WindowServer frame pacing (6 ms between presents per display): %s", v ? "ON (/private/tmp/n48m-pace274)" : "OFF (default since Metal 276)");
    }
    return atomic_load(&val);
}
void n48p274_pace(int inst) {
    if (!n48p274_on()) return;
    static _Atomic uint64_t last[4], frames, paced, sleptNs;
    const unsigned i = (unsigned)inst & 3u; const uint64_t period = 6000000ull;
    uint64_t now = n48_now(); const uint64_t l = atomic_load(&last[i]);
    if (l && now >= l && now - l < period) {
        const uint64_t d = period - (now - l); const struct timespec ts = { 0, (long)d };
        (void)nanosleep(&ts, NULL); now = n48_now(); atomic_fetch_add(&paced, 1); atomic_fetch_add(&sleptNs, d);
    }
    atomic_store(&last[i], now);
    const uint64_t f = atomic_fetch_add(&frames, 1) + 1;
    if (f % 5000 == 0) N48LOG("Metal 274 pacing: %llu present attempts, %llu waited (%.1f ms in all)", (unsigned long long)f, (unsigned long long)atomic_load(&paced), (double)atomic_load(&sleptNs) / 1e6);
}
uint64_t n48sh_minb(void) { return n48w273_on() ? N48W273_MIN_BYTES : N48SH_MIN_BYTES; }
struct N48SH_s N48SH = { .mu = PTHREAD_MUTEX_INITIALIZER, .memType = -1 };
static int n48sh_kcall(uint32_t sel, const uint64_t *in, uint32_t nin, uint64_t out[4]) {
    uint32_t nout = 4; memset(out, 0, 4 * sizeof(uint64_t));
    return N48SH.call ? N48SH.call(N48R.dev, sel, in, nin, NULL, 0, out, &nout, NULL, NULL) : -1;
}
void n48sh_latch(void) {
    if (N48SH.latched) return;
    N48SH.latched = 1;
    N48SH.call = (n48sh_call_t)dlsym(N48R.lib, "radv_darwin_n48n_call"); N48SH.boh = (n48sh_boh_t)dlsym(N48R.lib, "radv_darwin_n48n_bo_handle");
    N48SH.ws = n48_is_ws() ? 1 : 0;
    const char *te = getenv("N48M_SHADOW_TEST"); N48SH.test = (te && te[0] == '1' && !strcmp(getprogname(), "mtl")) ? 1 : 0;
    for (uint32_t i = 0; i < N48R.mp.memoryTypeCount; i++) {
        const VkMemoryPropertyFlags f = N48R.mp.memoryTypes[i].propertyFlags;
        if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && !(f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { N48SH.memType = (int)i; break; }
    }
    const int kill = access(N48_SHADOW_KILL, F_OK) == 0;
    N48SH.on = N48SH.call && N48SH.boh && N48SH.memType >= 0 && !kill;
    uint64_t o[4] = {0}; int r = -1;
    if (N48SH.on && N48SH.ws) { const uint64_t in[3] = { 2, 0, 0 }; r = n48sh_kcall(49u, in, 3, o); if (r) N48SH.on = 0; }   // WindowServer announces; a kernel without the selectors refuses
    N48LOG("Metal 132 shadows: %s (RADV call %s, bo handle %s, VRAM-only memory type %d, kill file %s%s%s)%s", N48SH.on ? "ON" : "OFF", N48SH.call ? "yes" : "NO", N48SH.boh ? "yes" : "NO",
           N48SH.memType, N48_SHADOW_KILL, kill ? " PRESENT" : " absent", N48SH.test ? ", TEST creation allowed" : "",
           N48SH.ws ? (r == 0 ? "; WindowServer announced (kernel answered)" : "; WindowServer announce REFUSED by the kernel (older kernel?): off") : "");
}
static BOOL n48sh_killed(void) {
    const uint64_t now = n48_now();
    if (now - N48SH.killAt > 1000000000ull) { N48SH.killAt = now; N48SH.killed = access(N48_SHADOW_KILL, F_OK) == 0; }
    return N48SH.killed ? YES : NO;
}
static n48shs_t N48SHS[64];
static _Atomic uint64_t n48sh_optouts;
static n48shs_t *n48shs_find(uint32_t sid, uint64_t alloc, int make) {   // caller holds N48SH.mu; Metal 136: keyed by id AND allocation size (ids are reused)
    n48shs_t *free_ = NULL, *old = NULL;
    for (int i = 0; i < 64; i++) {
        if (N48SHS[i].sid == sid && N48SHS[i].alloc == alloc) return &N48SHS[i];
        if (!N48SHS[i].sid && !free_) free_ = &N48SHS[i];
        if (!old || N48SHS[i].winNs < old->winNs) old = &N48SHS[i];
    }
    if (!make) return NULL;
    n48shs_t *x = free_ ? free_ : old; memset(x, 0, sizeof *x); x->sid = sid; x->alloc = alloc; x->winNs = n48_now(); return x;
}
void n48sh_note(uint32_t sid, uint64_t alloc, int upload, int partial) {
    const uint64_t now = n48_now(); int out = 0; uint32_t t = 0, u = 0, pa = 0, outs = 0;
    const int ws273 = n48w273_on();
    pthread_mutex_lock(&N48SH.mu);
    n48shs_t *x = n48shs_find(sid, alloc, 1);
    if (now - x->winNs > 10000000000ull) { x->winNs = now; x->touches = x->uploads = x->partials = 0; }
    x->touches++; x->uploads += upload ? 1 : 0; x->partials += partial ? 1 : 0;
    if (x->outUntil < now && (ws273 ? (x->uploads >= 3 && x->uploads * 2 > x->touches) : (x->uploads >= 3 || (x->touches >= 8 && x->partials >= 4 && x->partials * 2 > x->touches)))) {   // 3 refreshes from changed pages in 10 s = CPU-written: the
        // whole-surface upload costs more than the old path's damaged-region reads (a ratio let windows touched at 160 Hz keep 10 - 20 uploads a second)
        x->outs++; x->outUntil = now + (ws273 ? 30000000000ull : x->outs > 1 ? 600000000000ull : 120000000000ull); out = 1; t = x->touches; u = x->uploads; pa = x->partials; outs = x->outs; x->touches = x->uploads = x->partials = 0; x->winNs = now;   // Metal 134/137: 120 s, a second time 10 min (Metal 137: this statement had ended up inside the comment since 134)
    }
    pthread_mutex_unlock(&N48SH.mu);
    if (out) { const uint64_t n = atomic_fetch_add(&n48sh_optouts, 1); if (n < 16 || (n & 255) == 0) N48LOG("Metal 132 shadows: IOSurface %u OPTED OUT for %s in this process (%u touches: %u found the pages changed, %u loaded + wrote): the pages as before for new textures (opt-out %llu)", sid, ws273 ? "30 s (Metal 273)" : outs > 1 ? "10 min" : "120 s", t, u, pa, (unsigned long long)n + 1); }
}
static BOOL n48sh_opted_out(uint32_t sid, uint64_t alloc) {
    pthread_mutex_lock(&N48SH.mu); n48shs_t *x = n48shs_find(sid, alloc, 0); const BOOL o = x && x->outUntil > n48_now(); pthread_mutex_unlock(&N48SH.mu);
    return o;
}
// Frees released entries the fence allows (2 s after their last texture; vkFreeMemory = the kernel BoFree that drops this process's hold on the shadow).
static void n48sh_drain(unsigned max) {
    uint64_t st, comp; n48_imp_fence(&st, &comp); const uint64_t now = n48_now(); unsigned n = 0;
    while (!max || n < max) {
        n48sh_e *x = NULL;
        pthread_mutex_lock(&N48SH.mu);
        for (n48sh_e **pp = &N48SH.list; *pp; pp = &(*pp)->next) {
            n48sh_e *e = *pp;
            if (e->refs == 0 && now - e->relNs >= N48SH_IDLE_NS && (!N48P.on || comp >= e->relStamp)) { *pp = e->next; x = e; break; }
        }
        pthread_mutex_unlock(&N48SH.mu);
        if (!x) break;
        if (x->buf) vkDestroyBuffer(N48R.dev, x->buf, NULL);
        if (x->mem) vkFreeMemory(N48R.dev, x->mem, NULL);
        if (x->owner) CFRelease(x->owner);
        atomic_fetch_sub(&N48SH.live, 1);
        free(x); n++;
    }
}
_Atomic uint64_t n48d272_wbSkips, n48d272_wbDone, n48d272_made;
int n48d272_on(void) {
    if (!n48_is_ws()) return 0;
    static _Atomic uint64_t next; static _Atomic int val = 1;
    const uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &(uint64_t){ nx }, now + 1000000000ull)) atomic_store(&val, access("/private/tmp/n48m-nodisp272", F_OK) != 0);
    return atomic_load(&val);
}
n48sh_e *n48sh_get(IOSurfaceRef s, uint32_t w, uint32_t h, uint32_t bpr, uint32_t pf, uint64_t alloc, uint32_t imgBits, uint64_t imgSize, int disp) {
    n48sh_latch();
    const uint32_t sid = IOSurfaceGetID(s);
    if (!N48SH.on || alloc < (disp ? N48D272_MIN_BYTES : n48sh_minb()) || imgSize > alloc || !(imgBits & (1u << N48SH.memType))) {   // Say which (a first-capture-session miss had no counter)
        static _Atomic int el; if (atomic_fetch_add(&el, 1) < 16) N48LOG("Metal 136 shadows: IOSurface %u %ux%u: no shadow: %s (on %d, alloc %llu, image size %llu, image memory types 0x%x, shadow type %d)", sid, w, h,
            !N48SH.on ? "shadows off" : alloc < n48sh_minb() ? "too small" : imgSize > alloc ? "image larger than the surface" : "the linear image cannot live in VRAM-only memory",
            N48SH.on, (unsigned long long)alloc, (unsigned long long)imgSize, imgBits, N48SH.memType);
        atomic_fetch_add(&N48SH.early, 1); return NULL;
    }
    pthread_mutex_lock(&N48SH.mu);
    for (n48sh_e *e = N48SH.list; e; e = e->next)
        if (e->sid == sid && e->w == w && e->h == h && e->bpr == bpr && e->pf == pf && e->alloc == alloc) { e->refs++; if (disp) e->disp = 1; pthread_mutex_unlock(&N48SH.mu); return e; }
    pthread_mutex_unlock(&N48SH.mu);
    if (n48sh_killed() || (!disp && n48sh_opted_out(sid, alloc))) {   // A display surface is never opted out
        atomic_fetch_add(&N48SH.early, 1);
        static _Atomic int ol; if (atomic_fetch_add(&ol, 1) < 16) N48LOG("Metal 136 shadows: IOSurface %u %ux%u: no shadow: %s", sid, w, h, N48SH.killed ? "kill file present" : "opted out in this process");
        return NULL;
    }
    n48sh_drain(1);
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = alloc, .memoryTypeIndex = (uint32_t)N48SH.memType };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if (vkAllocateMemory(N48R.dev, &ma, NULL, &mem) != VK_SUCCESS) { atomic_fetch_add(&N48SH.failed, 1); return NULL; }
    uint32_t bo = 0;
    if (N48SH.boh(N48R.dev, mem, &bo) != 0 || !bo) { vkFreeMemory(N48R.dev, mem, NULL); atomic_fetch_add(&N48SH.failed, 1); return NULL; }
    const uint64_t in[7] = { bo, sid, (uint64_t)w | ((uint64_t)h << 32), bpr, pf, alloc, 1ull | (N48SH.test ? 2ull : 0ull) };
    uint64_t o[4]; const int r = n48sh_kcall(48u, in, 7, o);
    if (r != 0 || o[0] > 1) {
        vkFreeMemory(N48R.dev, mem, NULL);
        if (r == 0 && o[0] == 2) atomic_fetch_add(&N48SH.none, 1); else atomic_fetch_add(r ? &N48SH.failed : &N48SH.refused, 1);
        static _Atomic int lg; if (atomic_fetch_add(&lg, 1) < 6) N48LOG("Metal 132 shadows: IOSurface %u %ux%u: no shadow (%s, call %d status %llu)", sid, w, h, r ? "kernel call failed" : o[0] == 2 ? "none yet: this process may not create one" : "refused", r, (unsigned long long)o[0]);
        return NULL;
    }
    VkBuffer buf = VK_NULL_HANDLE;
    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = alloc, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    if (vkCreateBuffer(N48R.dev, &bi, NULL, &buf) != VK_SUCCESS || vkBindBufferMemory(N48R.dev, buf, mem, 0) != VK_SUCCESS) {
        if (buf) vkDestroyBuffer(N48R.dev, buf, NULL);
        vkFreeMemory(N48R.dev, mem, NULL); atomic_fetch_add(&N48SH.failed, 1); return NULL;
    }
    n48sh_e *e = calloc(1, sizeof *e);
    if (!e) { vkDestroyBuffer(N48R.dev, buf, NULL); vkFreeMemory(N48R.dev, mem, NULL); return NULL; }
    e->sid = sid; e->w = w; e->h = h; e->bpr = bpr; e->pf = pf; e->alloc = alloc; e->mem = mem; e->buf = buf; e->bo = bo; e->rid = (uint32_t)o[1];
    e->knownSeed = (uint32_t)o[2]; e->knownValid = (int)o[3]; e->created = o[0] == 1; e->refs = 1; e->owner = (IOSurfaceRef)CFRetain(s); e->disp = disp;
    if (disp) { const uint64_t k = atomic_fetch_add(&n48d272_made, 1) + 1; if (k <= 12 || k % 500 == 0) N48LOG("Metal 272: display surface %u %ux%u (%llu KiB) is drawn in VRAM (shadow %u, #%llu)", sid, w, h, (unsigned long long)(alloc >> 10), (unsigned)o[1], (unsigned long long)k); }
    pthread_mutex_lock(&N48SH.mu); e->next = N48SH.list; N48SH.list = e; pthread_mutex_unlock(&N48SH.mu);
    atomic_fetch_add(&N48SH.live, 1); atomic_fetch_add(o[0] == 1 ? &N48SH.created : &N48SH.attached, 1);
    static _Atomic int lg2; if (atomic_fetch_add(&lg2, 1) < 12) N48LOG("Metal 132 shadows: IOSurface %u %ux%u (%llu KiB): %s shadow %u (seed %u %s)", sid, w, h, (unsigned long long)(alloc >> 10),
        o[0] == 1 ? "CREATED" : "ATTACHED to", e->rid, e->knownSeed, e->knownValid ? "valid" : "not valid yet");
    return e;
}
void n48sh_put(n48sh_e *e) {
    if (!e) return;
    uint64_t st, comp; n48_imp_fence(&st, &comp);
    pthread_mutex_lock(&N48SH.mu); if (--e->refs == 0) { e->relNs = n48_now(); e->relStamp = st; } pthread_mutex_unlock(&N48SH.mu);
    n48sh_drain(1);
}
// The kernel record's seed (op 0); YES = the shadow equals the surface's pages now.
BOOL n48sh_current(n48sh_e *e, uint32_t *seedOut) {
    const uint32_t cur = IOSurfaceGetSeed(e->owner); *seedOut = cur;
    const uint64_t in[3] = { 0, e->bo, 0 }; uint64_t o[4];
    if (n48sh_kcall(49u, in, 3, o) != 0) return NO;
    e->knownSeed = (uint32_t)o[0]; e->knownValid = (int)o[1];
    return o[1] && (uint32_t)o[0] == cur;
}
void n48sh_set_seed(n48sh_e *e, uint32_t seed) {
    if (e->knownValid && e->knownSeed == seed) return;
    const uint64_t in[3] = { 1, e->bo, seed }; uint64_t o[4];
    if (n48sh_kcall(49u, in, 3, o) == 0) { e->knownSeed = seed; e->knownValid = 1; }
}
void n48sh_invalidate(n48sh_e *e) {
    const uint64_t in[3] = { 3, e->bo, 0 }; uint64_t o[4];
    if (n48sh_kcall(49u, in, 3, o) == 0) e->knownValid = 0;
    atomic_fetch_add(&N48SH.invalid, 1);
}
static void n48sh_tick(unsigned tick) {
    if (!N48SH.latched) return;
    n48sh_drain(0);
    if (atomic_load(&n48d272_made) && tick % 6 == 5) N48LOG("T1 Metal 272 display surfaces in VRAM: %llu shadow(s) made, write-backs to the pages %llu done / %llu skipped (switch %s)", (unsigned long long)atomic_load(&n48d272_made), (unsigned long long)atomic_load(&n48d272_wbDone), (unsigned long long)atomic_load(&n48d272_wbSkips), n48d272_on() ? "ON" : "OFF");
    const uint64_t c = atomic_load(&N48SH.created), a = atomic_load(&N48SH.attached), u = atomic_load(&N48SH.uploads), k = atomic_load(&N48SH.skips), wb = atomic_load(&N48SH.writebacks), b = atomic_load(&N48SH.bumps);
    static uint64_t lastSig; const uint64_t sig = c * 7 + a * 13 + u * 17 + k * 19 + wb * 23 + b * 29;
    if (sig != lastSig || (tick % 6 == 5 && atomic_load(&N48SH.live))) {
        lastSig = sig;
        N48LOG("T1 shadows %s: early-no=%llu live=%llu created=%llu attached=%llu none=%llu refused=%llu failed=%llu | uploads=%llu (re=%llu) skipped(seed equal)=%llu write-backs=%llu (row bands %llu; whole: draws %llu clear %llu untracked %llu no-entry %llu) seed-bumps=%llu invalidated=%llu opt-outs=%llu [%s pid %d, cumulative]",
               N48SH.on ? "ON" : "OFF", (unsigned long long)atomic_load(&N48SH.early), (unsigned long long)atomic_load(&N48SH.live), (unsigned long long)c, (unsigned long long)a, (unsigned long long)atomic_load(&N48SH.none),
               (unsigned long long)atomic_load(&N48SH.refused), (unsigned long long)atomic_load(&N48SH.failed), (unsigned long long)u, (unsigned long long)atomic_load(&N48SH.reuploads),
               (unsigned long long)k, (unsigned long long)wb, (unsigned long long)atomic_load(&N48SH.partwb), (unsigned long long)atomic_load(&N48SH.wbDrawFull), (unsigned long long)atomic_load(&N48SH.wbClear), (unsigned long long)atomic_load(&N48SH.wbUntracked), (unsigned long long)atomic_load(&N48SH.wbNoEntry), (unsigned long long)b, (unsigned long long)atomic_load(&N48SH.invalid), (unsigned long long)atomic_load(&n48sh_optouts), getprogname(), (int)getpid());
    }
}
// An eligible surface size (single plane, 4 bytes per pixel, >= 16 MiB): GPU writes to it that bypass a shadow bump its seed after completion.
// 8 bytes per pixel too (RGBA16Float EDR windows). Premiere Pro 2026's Program monitor / Export preview surfaces (4072x2290 RGBA16F,
// 75 MB) and its 6008x3082 window were drawn over PCIe into system memory: an OpaqueAlpha pass took 35 ms, the display pass 8.4 ms (the
// Export page stuttered). Nothing in the shadow path depends on the pixel size (row bands, write-backs and uploads are bytesPerRow x rows).
// Kill file /private/var/tmp/n48m-noshadow8 (read once per process): 4 bytes only, as before.
BOOL n48sh_bpp_ok(size_t bpp) {
    static int no8 = -1; if (no8 < 0) no8 = access("/private/var/tmp/n48m-noshadow8", F_OK) == 0 ? 1 : 0;
    return bpp == 4 || (bpp == 8 && !no8);
}
// Adobe video / image applications (Premiere Pro, Media Encoder, Photoshop, After Effects).
BOOL n48_adobe_media_app(void) {
    static int v = -1;
    if (v < 0) { const char *pn = getprogname(); v = (pn && !n48_is_ws() && (!strncmp(pn, "Adobe Premiere Pro", 18) || !strncmp(pn, "Adobe Media Encoder", 19) ||
        !strncmp(pn, "Adobe Photoshop", 15) || !strncmp(pn, "Adobe After Effects", 19))) ? 1 : 0; }
    return v == 1;
}
// An IOSurface texture an Adobe application WRITES (shader write / render target) that gets no VRAM shadow (< 16 MiB, or a plane)
// takes path (b): an optimal VRAM image, uploaded at its first use in a command buffer and written back at the end, instead of path (a), a
// LINEAR image on the surface's system-memory pages. Premiere's export writes each 1080p frame for the hardware encoder into the NV12
// planes of a CVPixelBuffer (R8 / RG8 storage writes over PCIe): PixelFormatConvert_BGRA_4444_32f_To_YUV_420_..._BIPLANAR_8u took 20 ms
// a frame (76 % of the GPU; 17 min of 4K60 -> 37 min estimated). Kill file /private/tmp/n48m-nob199 (read once per process).
BOOL n48b199_prefer_b(NSUInteger usage, uint64_t alloc) {
    static int off = -1; if (off < 0) off = access("/private/tmp/n48m-nob199", F_OK) == 0 ? 1 : 0;
    return !off && n48_adobe_media_app() && (usage & (MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget)) && alloc < N48SH_MIN_BYTES;
}
static BOOL n48sh_eligible_size(IOSurfaceRef s) { return s && IOSurfaceGetPlaneCount(s) <= 1 && n48sh_bpp_ok(IOSurfaceGetBytesPerElement(s)) && IOSurfaceGetAllocSize(s) >= n48sh_minb(); }
// THE SEED BUMP MUST COVER EVERY SIZE ANY PROCESS SHADOWS. Since Metal 273 WindowServer gives surfaces from 4 MiB a VRAM
// shadow and trusts it while the surface's seed is unchanged, but an application bumped the seed after its GPU writes only from 16 MiB
// (n48sh_eligible_size uses this process's own minimum). Chrome / Edge 158 (Skia Graphite) hand WindowServer their tiles and layers as
// IOSurfaces of 4 - 16 MiB (2560x448, 3616x608, 4032x672 BGRA) written by the GPU on their pages: WindowServer kept compositing its first copy
// (the YouTube progress bar doubled, hover previews and the chapter heat map stayed where they had been, parts of the page black).
// Measured with a test Chrome (hover over the bar, capture the window): 4 of 9 runs broken; with the 273 rule off 0 of 4, shadows off 0 of 4.
// Every process now bumps the seed after a GPU write that bypassed a shadow whenever the surface is >= 4 MiB (the smallest shadow WindowServer
// makes; Metal 272 display surfaces are WindowServer's own). Off: /private/tmp/n48m-nobump275 (read once per process): the 16 MiB rule as before.
BOOL n48b275_on(void) {
    static _Atomic int v = -1; int x = atomic_load(&v);
    if (x < 0) { x = access("/private/tmp/n48m-nobump275", F_OK) != 0; atomic_store(&v, x); N48LOG("Metal 275: GPU writes to IOSurfaces from 4 MiB bump the seed (WindowServer's shadows see them): %s", x ? "ON" : "OFF (/private/tmp/n48m-nobump275)"); }
    return x;
}
BOOL n48sh_bump_size(IOSurfaceRef s) {
    if (!n48b275_on()) return n48sh_eligible_size(s);
    const uint64_t m = N48W273_MIN_BYTES < N48D272_MIN_BYTES ? N48W273_MIN_BYTES : N48D272_MIN_BYTES;
    return s && IOSurfaceGetPlaneCount(s) <= 1 && n48sh_bpp_ok(IOSurfaceGetBytesPerElement(s)) && IOSurfaceGetAllocSize(s) >= m;
}
void n48sh_bump(IOSurfaceRef s) {
    if (IOSurfaceLock(s, kIOSurfaceLockAvoidSync, NULL) == kIOReturnSuccess) { IOSurfaceUnlock(s, kIOSurfaceLockAvoidSync, NULL); atomic_fetch_add(&N48SH.bumps, 1); }
}
// Base-less (protected) IOSurfaces: log once per id (a ring of the last 64 ids), count every texture.
void n48_baseless_note(uint32_t id) {
    static uint32_t ring[64]; static unsigned pos; BOOL seen = NO;
    atomic_fetch_add(&N48IC.baseless, 1);
    @synchronized ([Navi48Device class]) {
        for (unsigned i = 0; i < 64; i++) if (ring[i] == id) { seen = YES; break; }
        if (!seen) { ring[pos++ & 63] = id; }
    }
    if (!seen) N48LOG("IOSurface %u has no CPU mapping (protected): GPU-only texture; its contents are not shared with other users of the surface", id);
}
// One line per 10 s tick when something changed (and every 60 s): import cache, base-less textures, classify cache.
static void n48_scan_cc_counters(uint64_t *h, uint64_t *m, uint64_t *mm);
static void n48_imp_report(unsigned tick) {
    uint64_t ch, cm, cmm; n48_scan_cc_counters(&ch, &cm, &cmm);
    uint64_t bl = atomic_load(&N48IC.baseless), sig;
    pthread_mutex_lock(&N48IC.mu);
    n48ic_cache *c = &N48IC.c; sig = c->created + c->reused + c->evIdle + c->evCap + c->evStale + c->evFlush + bl + ch + cm;
    if (sig != N48IC.lastSig || tick % 6 == 5) {
        N48IC.lastSig = sig;
        if (N48IC.on && c->twoClass) N48LOG("T1 impcache classes: proven %llu of %llu imports; unproven unused now %llu KiB; evicted unproven by cap / idle %llu / %llu; waiting to be freed %zu import(s) / %llu KiB [%s pid %d, cumulative]",
            (unsigned long long)c->proved, (unsigned long long)c->created, (unsigned long long)(c->cachedUnproven >> 10), (unsigned long long)c->evUnprovenCap, (unsigned long long)c->evUnprovenIdle,
            c->nrl, (unsigned long long)(n48ic_queued_bytes(c) >> 10), getprogname(), (int)getpid());
        if (N48IC.on) N48LOG("T1 impcache ON: imports created=%llu reused=%llu live=%llu KiB (%zu entries) cached_unused=%llu KiB (%zu) evicted idle/cap/stale/flush=%llu/%llu/%llu/%llu id_mismatch=%llu; baseless_textures=%llu; classify cache hit/miss/mismatch=%llu/%llu/%llu [%s pid %d, cumulative]",
            (unsigned long long)c->created, (unsigned long long)c->reused, (unsigned long long)(c->liveBytes >> 10), c->n, (unsigned long long)(c->cachedBytes >> 10), n48ic_unused(c), (unsigned long long)c->evIdle, (unsigned long long)c->evCap,
            (unsigned long long)c->evStale, (unsigned long long)c->evFlush, (unsigned long long)c->mismatches, (unsigned long long)bl, (unsigned long long)ch, (unsigned long long)cm, (unsigned long long)cmm, getprogname(), (int)getpid());
        else if (bl || ch || cm) N48LOG("T1 impcache OFF; baseless_textures=%llu; classify cache hit/miss/mismatch=%llu/%llu/%llu [%s pid %d, cumulative]", (unsigned long long)bl, (unsigned long long)ch, (unsigned long long)cm, (unsigned long long)cmm, getprogname(), (int)getpid());
    }
    pthread_mutex_unlock(&N48IC.mu);
}
struct N48LED_s N48LED = { .mu = PTHREAD_MUTEX_INITIALIZER };
void n48_led_latch(void) {
    static dispatch_once_t o;
    dispatch_once(&o, ^{
        n48l_init(&N48LED.L);
        N48LED.ucMode = n48uc_mode(access(N48_NOUSECOUNT_FILE, F_OK) == 0);   // The in-flight rule for everyone again (Metal 111 made applications NONE on a measurement taken too early: the ring of Edge was 7 only because Edge was 30 s old; it is 26 with either rule)
        N48LED.iaActs = n48ia_enabled(n48_is_ws() ? 1 : 0, access(N48_NOIOALIAS_FILE, F_OK) == 0);
        N48LOG("build 16: use-count policy %s (kill file " N48_NOUSECOUNT_FILE " %s); IOSurface wrapper aliasing (P1) %s (%s%s)", N48LED.ucMode == N48UC_INFLIGHT ? "IN-FLIGHT ONLY (a surface is use-counted while a command buffer that touched a texture of it is in flight)" : "NONE (Apple-identical)",
               N48LED.ucMode == N48UC_INFLIGHT ? "absent" : "PRESENT", N48LED.iaActs ? "ACTS" : "OFF", n48_is_ws() ? "WindowServer: counted only" : "application", n48_is_ws() ? "" : N48LED.iaActs ? "" : ", kill file " N48_NOIOALIAS_FILE " present");
    });
}
void n48_led_add(id t, IOSurfaceRef s, uint64_t bytes, uint32_t pf, uint32_t planes, BOOL nobase) {
    n48_led_latch();
    pthread_mutex_lock(&N48LED.mu); n48l_add(&N48LED.L, (uintptr_t)(__bridge void *)t, (uint32_t)IOSurfaceGetID(s), bytes, pf, planes, nobase ? 1 : 0, n48_now()); pthread_mutex_unlock(&N48LED.mu);
}
void n48_led_del(id t) { pthread_mutex_lock(&N48LED.mu); n48l_del(&N48LED.L, (uintptr_t)(__bridge void *)t); pthread_mutex_unlock(&N48LED.mu); }
void n48_led_touch(id t, int delta) {   // +1: a command buffer touched it for the first time; -1: that command buffer is finished
    pthread_mutex_lock(&N48LED.mu);
    if (delta > 0) n48l_touch(&N48LED.L, (uintptr_t)(__bridge void *)t); else n48l_untouch(&N48LED.L, (uintptr_t)(__bridge void *)t);
    pthread_mutex_unlock(&N48LED.mu);
}
// This process's own in-flight use counts per surface (a table of the surfaces currently held; 64 is far above what a process holds at once).
static struct { pthread_mutex_t mu; struct { void *s; int n; } e[64]; } N48UCO = { .mu = PTHREAD_MUTEX_INITIALIZER };
static void n48_uco_add(void *s, int d) {
    pthread_mutex_lock(&N48UCO.mu); int freeI = -1;
    for (int i = 0; i < 64; i++) { if (N48UCO.e[i].s == s) { N48UCO.e[i].n += d; if (N48UCO.e[i].n <= 0) { N48UCO.e[i].s = NULL; N48UCO.e[i].n = 0; } pthread_mutex_unlock(&N48UCO.mu); return; } if (freeI < 0 && !N48UCO.e[i].s) freeI = i; }
    if (d > 0 && freeI >= 0) { N48UCO.e[freeI].s = s; N48UCO.e[freeI].n = d; }
    pthread_mutex_unlock(&N48UCO.mu);
}
static int n48_uco_get(void *s) { int n = 0; pthread_mutex_lock(&N48UCO.mu); for (int i = 0; i < 64; i++) if (N48UCO.e[i].s == s) { n = N48UCO.e[i].n; break; } pthread_mutex_unlock(&N48UCO.mu); return n; }
void n48_uc_inc(void *s, void *c) { (void)c; CFRetain(s); IOSurfaceIncrementUseCount((IOSurfaceRef)s); n48_uco_add(s, 1); atomic_fetch_add(&N48LED.ucTake, 1); }
void n48_uc_dec(void *s, void *c) { (void)c; n48_uco_add(s, -1); IOSurfaceDecrementUseCount((IOSurfaceRef)s); CFRelease(s); atomic_fetch_add(&N48LED.ucRelease, 1); }
static struct { pthread_mutex_t mu; struct { void *s; int n; } e[64]; _Atomic int state; _Atomic uint64_t sets; } N48PW = { .mu = PTHREAD_MUTEX_INITIALIZER };
BOOL n48pw_writer_on(void) {
    int v = atomic_load(&N48PW.state);
    // OFF unless /private/var/tmp/n48m-readwait exists (see n48rw_wait).
    if (!v) { v = (!n48_is_ws() && access("/private/var/tmp/n48m-readwait", F_OK) == 0) ? 1 : 2; atomic_store(&N48PW.state, v); if (v == 1) N48LOG("Metal 158: pending GPU writes are marked on their IOSurface for WindowServer (switch file present)"); }
    return v == 1;
}
void n48pw_add(IOSurfaceRef s, int d) {   // +1: a committed command buffer writes s; -1: it is finished
    int n = 0, found = 0, freeI = -1;
    pthread_mutex_lock(&N48PW.mu);
    for (int i = 0; i < 64; i++) { if (N48PW.e[i].s == (void *)s) { N48PW.e[i].n += d; n = N48PW.e[i].n; if (n <= 0) { N48PW.e[i].s = NULL; N48PW.e[i].n = 0; n = 0; } found = 1; break; } if (freeI < 0 && !N48PW.e[i].s) freeI = i; }
    if (!found && d > 0 && freeI >= 0) { N48PW.e[freeI].s = (void *)s; N48PW.e[freeI].n = d; n = d; found = 1; }
    pthread_mutex_unlock(&N48PW.mu);
    if (d > 0) { int64_t ts = (int64_t)n48_now(); CFNumberRef v = CFNumberCreate(NULL, kCFNumberSInt64Type, &ts); if (v) { IOSurfaceSetValue(s, N48PW_KEY, v); CFRelease(v); atomic_fetch_add(&N48PW.sets, 1); } }
    else if (n == 0) IOSurfaceRemoveValue(s, N48PW_KEY);
}
static struct { _Atomic uint64_t next, waits, ranOut, stale, waitedUs, checks; _Atomic int off; } N48RW;
// WindowServer: returns the microseconds waited (the caller charges them to its command buffer's budget). leftUs: what the command buffer may still wait.
uint32_t n48rw_wait(IOSurfaceRef s, uint32_t leftUs) {
    if (!s || !leftUs) return 0;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&N48RW.next);
    // OFF unless /private/var/tmp/n48m-readwait exists (looked at once a second). Card, Unigine Heaven: WindowServer
    // waited 4000 times in two minutes, 1866 of them the full 10 ms (32 s of waiting in all) and the picture still jumped back: the OpenGL
    // layer keeps writing its window surfaces without a pause, so there is no moment without a pending write. The mechanism stays for
    // experiments; it must not cost the desktop 10 ms a frame by default.
    if (now >= nx && atomic_compare_exchange_strong(&N48RW.next, &nx, now + 1000000000ull)) atomic_store(&N48RW.off, access("/private/var/tmp/n48m-readwait", F_OK) == 0 ? 0 : 1);
    if (atomic_load(&N48RW.off) || !nx) return 0;
    atomic_fetch_add(&N48RW.checks, 1);
    uint64_t t0 = 0; int out = 0;
    for (;;) {
        CFTypeRef v = IOSurfaceCopyValue(s, N48PW_KEY);
        if (!v) break;
        int64_t ts = 0; if (CFGetTypeID(v) == CFNumberGetTypeID()) (void)CFNumberGetValue((CFNumberRef)v, kCFNumberSInt64Type, &ts);
        CFRelease(v);
        const uint64_t n = n48_now();
        if (ts <= 0 || n < (uint64_t)ts || n - (uint64_t)ts > 100000000ull) { atomic_fetch_add(&N48RW.stale, 1); break; }   // not ours, or a writer that never finished
        // The surface is use-counted for the length of the wait: a writer that asks before it starts (Apple's OpenGL layer waits for
        // IOSurfaceIsInUse to clear before it commits a draw into its window surface; Metal 154's write wait) then starts nothing new, the
        // writes already pending drain, and the marker goes. Without it a fast writer keeps the marker up for good.
        if (!t0) { t0 = n; IOSurfaceIncrementUseCount(s); }
        if (n - t0 >= (uint64_t)leftUs * 1000ull) { out = 1; break; }
        usleep(200);
    }
    if (!t0) return 0;
    IOSurfaceDecrementUseCount(s);
    const uint32_t us = (uint32_t)((n48_now() - t0) / 1000ull); const uint64_t k = atomic_fetch_add(&N48RW.waits, 1) + 1; atomic_fetch_add(&N48RW.waitedUs, us); if (out) atomic_fetch_add(&N48RW.ranOut, 1);
    if (k <= 10 || k % 2000 == 0) N48LOG("Metal 158: read wait #%llu on surface %u: %u us%s (total %llu ms, %llu ran out, %llu stale markers, %llu checks)", (unsigned long long)k, (unsigned)IOSurfaceGetID(s), us, out ? " RAN OUT" : "",
        (unsigned long long)(atomic_load(&N48RW.waitedUs) / 1000ull), (unsigned long long)atomic_load(&N48RW.ranOut), (unsigned long long)atomic_load(&N48RW.stale), (unsigned long long)atomic_load(&N48RW.checks));
    return us ? us : 1;
}
// The rule is now about WORK, not age. With the age rule a committing thread waited until every buffer older than
// 8 ms had completed; both of the game's encoder threads then stood still, nothing new was submitted, and the GPU ran dry before they had
// encoded the next buffers (Rise of the Tomb Raider at 160 Hz: 62 - 69 FPS with the GPU busy 70% of the time, the encoder threads 24% of
// theirs inside this wait). Now: the average GPU time of a command buffer is measured at every completion (the time from the previous
// completion, or from its own submission if the queue was empty, to its completion), and -commit waits only while
// (buffers on the GPU) x (that average) is more than the cap. The queue therefore always holds up to 8 ms of work and never empties while
// the application is ahead; WindowServer's composite is still at most about that far behind. /private/tmp/n48m-agecap brings the old rule back.
static struct { pthread_mutex_t mu; pthread_cond_t cv; uint64_t t[512]; uint32_t head, n; uint64_t lastPop, avgNs; _Atomic int state, age; _Atomic uint64_t waits, waitedUs, ranOut; } N48BK = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER };
BOOL n48bk_on(void) {
    int v = atomic_load(&N48BK.state);
    if (!v) { v = (n48_is_ws() || access("/private/tmp/n48m-nobacklogcap", F_OK) == 0) ? 2 : 1; atomic_store(&N48BK.state, v); atomic_store(&N48BK.age, access("/private/tmp/n48m-agecap", F_OK) == 0);
        if (v == 1) N48LOG("Metal 176: at most %d ms of this process's work waits on the GPU, measured as %s (/private/tmp/n48m-nobacklogcap turns it off, /private/tmp/n48m-agecap = the rule of Metal 161)", (int)(N48BK_CAP_NS / 1000000ull), atomic_load(&N48BK.age) ? "the age of the oldest buffer" : "buffers x average GPU time"); }
    return v == 1;
}
void n48bk_push(void) { pthread_mutex_lock(&N48BK.mu); if (N48BK.n < 512) { N48BK.t[(N48BK.head + N48BK.n) & 511] = n48_now(); N48BK.n++; } pthread_mutex_unlock(&N48BK.mu); }
void n48bk_pop(void) {
    pthread_mutex_lock(&N48BK.mu);
    if (N48BK.n) {
        const uint64_t now = n48_now(), sub = N48BK.t[N48BK.head & 511], from = N48BK.lastPop > sub ? N48BK.lastPop : sub;   // completions arrive in submission order
        uint64_t svc = now > from ? now - from : 0; if (svc > 50000000ull) svc = 50000000ull;
        N48BK.avgNs = N48BK.avgNs ? (N48BK.avgNs * 7u + svc) / 8u : svc; N48BK.lastPop = now;
        N48BK.head = (N48BK.head + 1) & 511; N48BK.n--;
    }
    pthread_cond_broadcast(&N48BK.cv); pthread_mutex_unlock(&N48BK.mu);
}
__thread int n48bk_tl_completion;   // 1 on the completion queue's thread while it finishes a command buffer: a -commit from a completion handler must not wait for completions that only this thread delivers
void n48bk_tl_clear(int *x) { (void)x; n48bk_tl_completion = 0; }
void n48bk_wait(void) {
    if (n48bk_tl_completion) return;
    const uint64_t t0 = n48_now(); int waited = 0, out = 0;
    pthread_mutex_lock(&N48BK.mu);
    const int age = atomic_load(&N48BK.age);
    while (N48BK.n) {
        const uint64_t now = n48_now(), oldest = N48BK.t[N48BK.head & 511];
        if (age) { if (now < oldest || now - oldest <= N48BK_CAP_NS) break; }
        else if (N48BK.n < 2u || (uint64_t)N48BK.n * N48BK.avgNs <= N48BK_CAP_NS) break;   // Up to the cap's worth of work stays queued
        if (now - t0 >= 50000000ull) { out = 1; break; }
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 2000000; if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        pthread_cond_timedwait(&N48BK.cv, &N48BK.mu, &ts); waited = 1;
    }
    const uint32_t depth = N48BK.n;
    pthread_mutex_unlock(&N48BK.mu);
    if (waited) {
        const uint64_t us = (n48_now() - t0) / 1000ull, k = atomic_fetch_add(&N48BK.waits, 1) + 1; atomic_fetch_add(&N48BK.waitedUs, us); if (out) atomic_fetch_add(&N48BK.ranOut, 1);
        if (k <= 6 || k % 5000 == 0) N48LOG("Metal 176: backlog wait #%llu: %llu us%s, %u buffers still on the GPU (total %llu ms, %llu ran out)", (unsigned long long)k, (unsigned long long)us, out ? " RAN OUT" : "", depth,
            (unsigned long long)(atomic_load(&N48BK.waitedUs) / 1000ull), (unsigned long long)atomic_load(&N48BK.ranOut));
    }
}
struct N48WW_s N48WW;
void n48ww_wait(IOSurfaceRef s) {
    int st = atomic_load(&N48WW.state);
    if (!st) { st = (n48_is_ws() || access("/private/tmp/n48m-nowritewait", F_OK) == 0) ? 2 : 1; atomic_store(&N48WW.state, st); if (st == 1) N48LOG("Metal 153: a surface is not written while another process's GPU work uses it (/private/tmp/n48m-nowritewait turns it off)"); }
    if (st != 1 || !s) return;
    // IOSurfaceGetUseCount is the count of THIS process only (153 compared it with itself and never waited). IOSurfaceIsInUse is the
    // system-wide answer; it includes this process's own counts, so the surface is "used by someone else" when it is in use while this process
    // holds none. While this process holds one itself (an earlier command buffer of its own still in flight) nothing can be told: no wait.
    if (n48_uco_get((void *)s) > 0 || !IOSurfaceIsInUse(s)) { atomic_fetch_add(&N48WW.clean, 1); return; }
    const uint64_t t0 = n48_now(); int others = 1;
    while (n48_now() - t0 < 40000000ull) { usleep(200); others = (n48_uco_get((void *)s) == 0 && IOSurfaceIsInUse(s)) ? 1 : 0; if (others <= 0) break; }
    const uint64_t us = (n48_now() - t0) / 1000ull; const uint64_t n = atomic_fetch_add(&N48WW.waits, 1) + 1; atomic_fetch_add(&N48WW.waitedUs, us);
    if (others > 0) { atomic_fetch_add(&N48WW.timeouts, 1); if (atomic_fetch_add(&N48WW.streak, 1) + 1 >= 12) { atomic_store(&N48WW.state, 2); N48LOG("Metal 153: 12 waits in a row ran out (surface %u is still in use elsewhere, %d): the write wait is OFF for this process", (unsigned)IOSurfaceGetID(s), others); } }
    else atomic_store(&N48WW.streak, 0);
    if (n <= 12 || n % 500 == 0) N48LOG("Metal 153: write wait #%llu on surface %u: %llu us%s (total %llu waits, %llu ran out, %llu ms waited, %llu writes found it free)", (unsigned long long)n, (unsigned)IOSurfaceGetID(s), (unsigned long long)us,
        others > 0 ? " RAN OUT" : "", (unsigned long long)n, (unsigned long long)atomic_load(&N48WW.timeouts), (unsigned long long)(atomic_load(&N48WW.waitedUs) / 1000ull), (unsigned long long)atomic_load(&N48WW.clean));
}
BOOL n48_ioalias_acts(void) { n48_led_latch(); return N48LED.iaActs ? YES : NO; }
static void n48_led_report(unsigned tick) {
    n48_led_latch();
    n48l_snap sn; char line[1400]; uint64_t imp; unsigned long long tk = atomic_load(&N48LED.ucTake), rl = atomic_load(&N48LED.ucRelease);
    @synchronized ([Navi48Device class]) { imp = N48R.impTotal; }
    pthread_mutex_lock(&N48LED.mu);
    n48l_snapshot(&N48LED.L, n48_now(), &sn);
    const uint64_t sig = sn.live * 1000003ULL + N48LED.L.added + N48LED.L.removed * 31 + sn.texBytes + tk + rl + atomic_load(&N48LED.f1Fallbacks);
    const BOOL emit = sn.live > 0 || sig != N48LED.lastSig || tick % 6 == 5;
    if (emit && (sn.live > 0 || N48LED.L.added > 0)) {
        N48LED.lastSig = sig;
        int n = n48l_fmt(&sn, imp, &N48LED.L, line, sizeof line);
        if (n > 0 && (size_t)n < sizeof line) snprintf(line + n, sizeof line - (size_t)n, " | usecount %s takes=%llu releases=%llu held_now=%lld | ioalias %s acted flush/reupload=%llu/%llu ws_would flush/reupload=%llu/%llu | f1_fallbacks=%llu [%s pid %d, 10 s tick]",
            N48LED.ucMode == N48UC_INFLIGHT ? "IN-FLIGHT" : "NONE", tk, rl, (long long)(tk - rl), N48LED.iaActs ? "ON" : "OFF", (unsigned long long)atomic_load(&N48LED.iaFlush), (unsigned long long)atomic_load(&N48LED.iaReup),
            (unsigned long long)atomic_load(&N48LED.iaWsFlush), (unsigned long long)atomic_load(&N48LED.iaWsReup), (unsigned long long)atomic_load(&N48LED.f1Fallbacks), getprogname(), (int)getpid());
        pthread_mutex_unlock(&N48LED.mu);
        N48LOG("%s", line);
        return;
    }
    pthread_mutex_unlock(&N48LED.mu);
}

// One-shot command buffer on the device queue, waited to completion (11e: replaceRegion:, getBytes:). The pool and the queue are
// externally synchronised by N48R.qlock. Returns NO with *err set on failure (a wait that times out leaks the command buffer).
// A one-shot that is NOT waited for (applications, texture uploads). Measured in Rise of the Tomb Raider's benchmark
// (sample, 20 Nov): the game's submitting thread spent 45 - 66 % of its time in -replaceRegion: -> n48_oneshot -> vkWaitForFences, one kernel
// wait per uploaded mip level, while the GPU was busy a third of the time. The upload does not have to be finished when the call returns:
// it is on the queue BEFORE every command buffer submitted afterwards (one VkQueue, one order), a later CPU read goes through the same
// queue, and `keep` (the staging buffer and the texture) lives until the fence has signalled; a serial queue then frees the fence and the
// command buffer. More than 256 uploads in flight, WindowServer, and every other caller wait as before. Off: /private/tmp/n48m-syncupload.
static pthread_mutex_t n48os_mu = PTHREAD_MUTEX_INITIALIZER;   // the one-shot command pool: allocating, recording and freeing its command buffers (a VkCommandPool is not thread-safe)
static _Atomic int n48os_pending;
static _Atomic uint64_t n48os_async_total;
BOOL n48os_async(void) {
    static _Atomic int st;   // 0 unknown, 1 on, 2 off
    int v = atomic_load(&st);
    if (!v) { v = (n48_is_ws() || access("/private/tmp/n48m-syncupload", F_OK) == 0) ? 2 : 1; atomic_store(&st, v); if (v == 1) N48LOG("Metal 151: texture uploads are not waited for (asynchronous one-shot; /private/tmp/n48m-syncupload turns it off)"); }
    return v == 1;
}
BOOL n48_oneshot_x(NSError **err, id keep, BOOL async, void (^rec)(VkCommandBuffer cmd)) {
    if (!n48_radv_open(err)) return NO;
    VkCommandBuffer c = VK_NULL_HANDLE; VkFence f = VK_NULL_HANDLE; VkResult r;
    VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = N48R.opool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    pthread_mutex_lock(&n48os_mu);
    n48_qlock();
    r = vkAllocateCommandBuffers(N48R.dev, &ai, &c);
    pthread_mutex_unlock(&N48R.qlock);
    if (r != VK_SUCCESS) { pthread_mutex_unlock(&n48os_mu); if (err) *err = n48_err(60, [NSString stringWithFormat:@"one-shot vkAllocateCommandBuffers = %d", r]); return NO; }
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    r = vkBeginCommandBuffer(c, &bi);
    if (r == VK_SUCCESS) { rec(c); r = vkEndCommandBuffer(c); }
    pthread_mutex_unlock(&n48os_mu);
    VkFenceCreateInfo fc = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    if (r == VK_SUCCESS) r = vkCreateFence(N48R.dev, &fc, NULL, &f);
    if (r == VK_SUCCESS) {
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c };
        n48_qlock();
        r = vkQueueSubmit(N48R.q, 1, &si, f);
        pthread_mutex_unlock(&N48R.qlock);
    }
    if (r == VK_SUCCESS && async && atomic_load(&n48os_pending) < 256) {
        static dispatch_queue_t q; static dispatch_once_t once;
        dispatch_once(&once, ^{ q = dispatch_queue_create("navi48.upload", DISPATCH_QUEUE_SERIAL); });
        atomic_fetch_add(&n48os_pending, 1); atomic_fetch_add(&n48os_async_total, 1);
        dispatch_async(q, ^{
            int slices = 0; VkResult w = VK_TIMEOUT; VkFence ff = f; VkCommandBuffer cc = c;
            while (w == VK_TIMEOUT && slices++ < 30) w = vkWaitForFences(N48R.dev, 1, &ff, VK_TRUE, 2000000000ULL);
            if (w != VK_SUCCESS) N48LOG("Metal 151: an asynchronous upload ended with %d%s", w, w == VK_TIMEOUT ? " (TIMEOUT: HUNG?)" : "");
            vkDestroyFence(N48R.dev, ff, NULL);
            pthread_mutex_lock(&n48os_mu); n48_qlock(); vkFreeCommandBuffers(N48R.dev, N48R.opool, 1, &cc); pthread_mutex_unlock(&N48R.qlock); pthread_mutex_unlock(&n48os_mu);
            (void)keep;   // the staging buffer and the texture were alive until here
            atomic_fetch_sub(&n48os_pending, 1);
        });
        return YES;
    }
    if (r == VK_SUCCESS) {
        int slices = 0; r = VK_TIMEOUT;
        while (r == VK_TIMEOUT && slices++ < 30) r = vkWaitForFences(N48R.dev, 1, &f, VK_TRUE, 2000000000ULL);
    }
    if (r != VK_SUCCESS) { if (err) *err = n48_err(61, [NSString stringWithFormat:@"one-shot submit/wait = %d%s", r, r == VK_ERROR_DEVICE_LOST ? " (DEVICE_LOST)" : r == VK_TIMEOUT ? " (TIMEOUT: HUNG?)" : ""]); return NO; }
    vkDestroyFence(N48R.dev, f, NULL);
    pthread_mutex_lock(&n48os_mu); n48_qlock(); vkFreeCommandBuffers(N48R.dev, N48R.opool, 1, &c); pthread_mutex_unlock(&N48R.qlock); pthread_mutex_unlock(&n48os_mu);
    return YES;
}
BOOL n48_oneshot(NSError **err, void (^rec)(VkCommandBuffer cmd)) { return n48_oneshot_x(err, nil, NO, rec); }
static struct { _Atomic int on, ms; uint64_t held, held_sup, held_pres, hold_ns; } N48H;   // switch state (atomics); counters are written by the present queue under N48S.mu
// The format of what the DP's slot k holds (8 = ARGB8888, 10 = ARGB2101010), written when the copy into it is recorded and read
// when it is presented (n48s_fmt_note, Metal 226): the kernel switches the DP plane(s) to the slot's format right before the flip.
// The kill file /private/tmp/n48m-no10bit: 10-bit display surfaces are not classified (only for a kernel that does not advertise them).
_Atomic uint8_t n48s_slotfmt[N48N_SCAN_MAX_SLOTS];
// RDNA4FB's registry strings (WindowServer only). "RDNA4,HDRSwitch" bit 128 = the 10-bit desktop is enabled (the kernel lists
// 'l10r'); "RDNA4,HDRWanted" = "on" while macOS has an HDR10 mode selected on the main DisplayPort monitor.
static int n48s_fb_string(CFStringRef key, char *out, size_t n) {
    static io_service_t fb; static _Atomic int tried;
    if (!fb && atomic_fetch_add(&tried, 1) < 50) fb = IOServiceGetMatchingService(0, IOServiceMatching("RDNA4FB"));
    if (!fb) return 0;
    int ok = 0; CFTypeRef p = IORegistryEntryCreateCFProperty(fb, key, kCFAllocatorDefault, 0);
    if (p) { if (CFGetTypeID(p) == CFStringGetTypeID()) ok = CFStringGetCString((CFStringRef)p, out, (CFIndex)n, kCFStringEncodingUTF8) ? 1 : 0; CFRelease(p); }
    return ok;
}
// 'l10r' display surfaces are classified only when the 10-bit desktop is switched on (bit 128). Without it CoreDisplay still makes
// 'l10r' DisplaySurfaces in HDR mode (its working surface before the final pass): Metal 224 never looked at them, and neither does this.
static int n48s_10bit_on(void) {
    static _Atomic int v; int x = atomic_load(&v);
    if (!x) { char b[16] = ""; x = (access("/private/tmp/n48m-no10bit", F_OK) != 0 && n48s_fb_string(CFSTR("RDNA4,HDRSwitch"), b, sizeof b) && (atoi(b) & 128)) ? 1 : 2; atomic_store(&v, x); }
    return x == 1;
}
// The Metal 227 rule in SDR too (main monitor): a composite presents only into a surface a final pass has targeted (since that id
// was last identified). In a scaled HiDPI mode a WORKING surface (the large composite CoreDisplay scales down) inherited the id of a former
// scanout surface that the kernel's table still maps to the pipe: its unfinished composites (window by window) were presented = glass sidebars
// fading / missing on hover (29 Nov 2026), fixed only by a mode change. Kill file /private/tmp/n48m-nofinalrule235 (looked at once a second).
static int n48s_finalrule235(void) {
    static _Atomic uint64_t next; static _Atomic int val = 1;
    uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) atomic_store(&val, access("/private/tmp/n48m-nofinalrule235", F_OK) != 0);
    return atomic_load(&val);
}
// The two rules against an UNFINISHED frame on the screen (CoreDisplay's GPUPass image shown without the composite that follows it in
// the next command buffer ~0.25 ms later: glass strips dark for one refresh). Each has a kill file, looked at once a second:
//   /private/tmp/n48m-nodropsup238  a later frame of the same surface that got NO slot no longer supersedes the earlier one in flight
//   /private/tmp/n48m-nohold238     a FINAL frame of the main monitor (ordinary present path) is no longer held until its commit + 1 ms
// (diagnosis of the browser video cost) the in-flight use count can be switched off WHILE the process runs.
// WindowServer: /private/tmp/n48m-nouc245-ws. Applications: /private/tmp/n48m-nouc245 or <their temporary folder>/n48m-nouc245 (a sandboxed
// Chromium GPU process may not see /private/tmp). Looked at once a second. Lead: Chromium reuses a window surface only when IOSurfaceIsInUse
// says no; with Edge playing a video its ring was ~19 surfaces of 29 MiB, every frame a new surface for WindowServer to import.
int n48uc245_off(void) {
    static _Atomic uint64_t next; static _Atomic int val;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) {
        int v;
        if (n48_is_ws()) v = access("/private/tmp/n48m-nouc245-ws", F_OK) == 0;
        else {
            v = access("/private/tmp/n48m-nouc245", F_OK) == 0;
            if (!v) { char td[300], p[400]; td[0] = 0; if (confstr(_CS_DARWIN_USER_TEMP_DIR, td, sizeof td) && td[0]) { snprintf(p, sizeof p, "%sn48m-nouc245", td); v = access(p, F_OK) == 0; } }
        }
        if (atomic_exchange(&val, v) != v) N48LOG("Metal 245: in-flight IOSurface use count %s", v ? "OFF (switch file present)" : "back ON");
    }
    return atomic_load(&val);
}
static int n48s_file238(const char *path, _Atomic uint64_t *next, _Atomic int *val) {
    uint64_t now = n48_now(), nx = atomic_load(next);
    if (now >= nx && atomic_compare_exchange_strong(next, &nx, now + 1000000000ull)) atomic_store(val, access(path, F_OK) != 0);
    return atomic_load(val);
}
int n48s_dropsup238(void) { static _Atomic uint64_t next; static _Atomic int val = 1; return n48s_file238("/private/tmp/n48m-nodropsup238", &next, &val); }
static int n48s_hold238(void) { static _Atomic uint64_t next; static _Atomic int val = 1; return n48s_file238("/private/tmp/n48m-nohold238", &next, &val); }
_Atomic uint64_t n48s_dropsup_n, n48s_dropsup_frames, n48s_hold238_n, n48s_hold238_sup;   // Metal 238 counters (10 s line)
int n48s_head239(void) { static _Atomic uint64_t next; static _Atomic int val = 1; return n48s_file238("/private/tmp/n48m-nohead239", &next, &val); }
_Atomic uint64_t n48s_head239_n;   // WindowServer command buffers begun with the full barrier
// Is macOS in HDR mode on the main monitor (asked at most every 300 ms; no lock held).
int n48s_hdr_wanted(void) {
    static _Atomic uint64_t next; static _Atomic int val;
    uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 300000000ull)) { char b[8] = ""; atomic_store(&val, n48s_fb_string(CFSTR("RDNA4,HDRWanted"), b, sizeof b) && !strcmp(b, "on")); }
    return atomic_load(&val);
}

struct N48S_s N48S = { .mu = PTHREAD_MUTEX_INITIALIZER, .smu = PTHREAD_MUTEX_INITIALIZER };
struct N48X_s N48X;   // N48X.i[inst]
static struct { uint32_t gen; int okLogged; uint64_t readNs, reads, fails, changes, pendUntilNs, pendStarts; } N48XG;   // The instance-geometry table's state (gen counts changes of n48x_descs[]); all under N48S.mu
static const char *n48s_reason_name(int r);
static BOOL n48x_status_locked(int inst, struct n48n_scan_status *st);
static void n48x_revoke_begin_locked(int inst, const char *why);
static void n48x_revoke_finish_locked(int inst);
static int n48x_revoked_now_locked(int inst);
// Metal 251 switch: /private/tmp/n48m-nomissask251 (looked at once a second) = the behaviour of Metal 250.
static int n48x_missask251(void) {
    static _Atomic uint64_t next; static _Atomic int val = 1;
    uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) atomic_store(&val, access("/private/tmp/n48m-nomissask251", F_OK) != 0);
    return atomic_load(&val);
}
// Metal 252 (5 Dec 2026, a tester's RX 9060 XT: the HDMI monitor's 800x600 and 640x480 stayed black). The classifier's cheap prefilter took nothing below 1024 x 600, so a display
// surface of a smaller mode was never a candidate and its monitor kept the cleared console buffer. The kernel builds planes from 640 x 480 up (n48d1_geom_make), and the
// geometry table (n48x_geom_plausible) holds them. In WindowServer the floor is now the kernel's; other processes keep 1024 x 600 (they never own a display).
// Kill file /private/tmp/n48m-nosmall252 = the floor before 252.
static int n48s_small252(void) {
    static _Atomic uint64_t next; static _Atomic int val = 1;
    if (!n48_is_ws()) return 0;
    uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) atomic_store(&val, access("/private/tmp/n48m-nosmall252", F_OK) != 0);
    return atomic_load(&val);
}
// Existing keepalive timer only. Publish even if STATUS is BUSY; no extra driver
// call, timer, allocation or lock. A final snapshot survives timer cancellation.
static void n48s_busy_trace_summary_locked(int final) {
    n48bt_t *const t = &N48S.busy_trace;
    const int observing = !final && !N48S.dpPause.enabled && !N48S.dpFrameActive && N48S.sm.state == N48DF_ACTIVE;
    const uint64_t now = n48_now();
    n48bt_scope(t, observing);
    if (!n48bt_publish_due(t, now) && !final) return;
    t->last_publish_ns = now; t->have_publish = 1;
    N48LOG("scanout dp-busy v1 metal=31 instance=0 sample_ns=%llu final=%d observing=%d state=%d phase=%u flags=%u status_calls=%llu present_calls=%llu status_busy=%llu present_busy=%llu status_ok=%llu present_ok=%llu other_errors=%llu episodes=%llu accepted_episodes=%llu progress_episodes=%llu aborted=%llu invalid_status=%llu counter_resets=%llu first_busy_ns=%llu last_busy_ns=%llu accepted_ns=%llu progress_ns=%llu baseline_presents=%llu baseline_latched=%llu last_presents=%llu last_latched=%llu accepted_episode=%llu progress_episode=%llu",
        (unsigned long long)now, final, observing, N48S.sm.state, t->phase, t->flags,
        (unsigned long long)t->status_calls, (unsigned long long)t->present_calls,
        (unsigned long long)t->status_busy, (unsigned long long)t->present_busy,
        (unsigned long long)t->status_ok, (unsigned long long)t->present_ok,
        (unsigned long long)t->other_errors, (unsigned long long)t->episodes,
        (unsigned long long)t->accepted_episodes, (unsigned long long)t->progress_episodes,
        (unsigned long long)t->aborted, (unsigned long long)t->invalid_status, (unsigned long long)t->counter_resets,
        (unsigned long long)t->first_busy_ns, (unsigned long long)t->last_busy_ns,
        (unsigned long long)t->accepted_ns, (unsigned long long)t->progress_ns,
        (unsigned long long)t->baseline_presents, (unsigned long long)t->baseline_latched,
        (unsigned long long)t->last_presents, (unsigned long long)t->last_latched,
        (unsigned long long)t->accepted_episode, (unsigned long long)t->progress_episode);
}
static int n48x_present_result(int inst, n48df_t *sm, int rc) {
    n48mb_t *const busy = inst == 0 ? &N48S.mode_busy : inst == 2 ? &N48XI(inst).mode_busy : NULL;
    if (!busy) return n48df_present_result(sm, rc); // monitor A unchanged
    const int ordinary_dp = !N48S.dpPause.enabled && !N48S.dpFrameActive;
    const int trace_eligible = ordinary_dp && sm->state == N48DF_ACTIVE;
    const uint64_t now = n48_now();
    const int release = n48mb_display_present_result(busy, sm, inst, ordinary_dp, rc, now);
    if (inst == 0) {
        n48bt_response(&N48S.busy_trace, trace_eligible, N48BT_PRESENT, rc, now);
        n48bt_scope(&N48S.busy_trace, ordinary_dp && sm->state == N48DF_ACTIVE);
    }
    if (rc == -EBUSY && !release && sm->state == N48DF_ACTIVE) N48LOGR("scanout (instance %d): present deferred by mode lease; next full frame will repaint", inst);
    return release;
}

// the enable MASK the routing decisions take: bit i = instance i is enabled and not OFF. N48S.mu held.
static uint32_t n48x_onmask_locked(void) { uint32_t m = 0; for (int i = 1; i <= 2; i++) if (N48XI(i).enabled && N48XI(i).sm.state != N48DF_OFF) m |= 1u << i; return m; }
uint32_t n48_acc_port;   // (defined with the M6 table reader below)
// (roadmap S3c step 2) the plane geometry of the HDMI-class instances comes from the kernel: the Metal nub's "Navi48,XGeom" (n48_m6x.h). Absent (an older kext) = the built-in 1920x1080 table stays.
// Returns the number of entries, -1 = unreadable / refused, -2 = absent.
static int n48x_geom_read(n48x_geom_ent_t out[2]) {
    const uint32_t port = n48_acc_port;
    if (!port) return -1;
    io_registry_entry_t parent = 0;
    if (n48_nub_entry((io_registry_entry_t)port, &parent) != KERN_SUCCESS || !parent) return -1;
    CFTypeRef v = IORegistryEntryCreateCFProperty(parent, CFSTR(N48X_PROP_GEOM), kCFAllocatorDefault, 0);
    IOObjectRelease(parent);
    if (!v) return -2;
    int rc = -1;
    if (CFGetTypeID(v) == CFDataGetTypeID()) rc = n48x_geom_parse(CFDataGetBytePtr((CFDataRef)v), (size_t)CFDataGetLength((CFDataRef)v), out);
    CFRelease(v);
    return rc;
}
// N48S.mu held (the read is one registry IPC: it runs at bind, before an acquire, and at most twice a second on a classification miss while an enabled instance was never acquired).
// may_mask: the instances whose table row may change. Returns the mask of instances whose geometry CHANGED (the generation moved: a frame gated before it takes no slot).
static uint32_t n48x_geom_refresh_locked(uint32_t may_mask, const char *why) {
    n48x_geom_ent_t e[2]; memset(e, 0, sizeof e);
    const int n = n48x_geom_read(e);
    N48XG.readNs = n48_now(); N48XG.reads++;
    if (n < 0) { if (N48XG.fails++ < 3) N48LOG("scanout: instance geometry (%s): the kernel's %s %s; the table stays (instance 1 %ux%u pitch %u B, instance 2 %ux%u pitch %u B)", why, N48X_PROP_GEOM, n == -2 ? "is absent (an older kext)" : "could not be read or parsed",
                                                  n48x_descs[1].w, n48x_descs[1].h, n48x_descs[1].pitch_bytes, n48x_descs[2].w, n48x_descs[2].h, n48x_descs[2].pitch_bytes); return 0u; }
    const uint32_t r = n48x_geom_apply(e, n, may_mask), ch = r & 6u;
    if (ch) { N48XG.gen++; N48XG.changes++; }
    N48XG.pendUntilNs = n48x_geom_pend_next(N48XG.pendUntilNs, 0, ch != 0u, N48XG.readNs);      // The table moved, nothing is pending
    static uint32_t lastR_;      // An unchanged "frozen-and-different" verdict is written once, not at every read (it filled the log)
    const int newR_ = r != lastR_; lastR_ = r;
    if (ch || ((r & ~6u) && newR_) || !N48XG.okLogged) { N48XG.okLogged = 1; N48LOG("scanout: instance geometry (%s): %d entr%s from the kernel's %s; changed mask %#x, implausible mask %#x, frozen-and-different mask %#x; table now: instance 1 %ux%u pitch %u B slot %llu B, instance 2 %ux%u pitch %u B slot %llu B (generation %u)",
                                                 why, n, n == 1 ? "y" : "ies", N48X_PROP_GEOM, ch, (r >> 8) & 6u, (r >> 16) & 6u, n48x_descs[1].w, n48x_descs[1].h, n48x_descs[1].pitch_bytes, (unsigned long long)n48x_descs[1].slot_bytes,
                                                 n48x_descs[2].w, n48x_descs[2].h, n48x_descs[2].pitch_bytes, (unsigned long long)n48x_descs[2].slot_bytes, N48XG.gen); }
    return ch;
}
static uint32_t n48x_unbound_mask_locked(void) { uint32_t m = 0; for (int i = 1; i <= 2; i++) if (N48XI(i).enabled && N48XI(i).sm.state == N48DF_UNBOUND) m |= 1u << i; return m; }
// the raw selector calls (N48S.mu held by the caller; every one returns 0 or -errno)
static int n48x_k_acquire(int inst, uint64_t o[5], uint32_t *nout) {
    const uint64_t in[2] = { (uint64_t)inst, 0 }; uint32_t no = 5; *nout = 0;
    int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_ACQUIRE, in, 2, NULL, 0, o, &no, NULL, NULL);
    if (n48x_acquire_retry4(inst, rc)) { no = 4; rc = N48X.call(N48R.dev, N48N_SEL_SCANX_ACQUIRE, in, 2, NULL, 0, o, &no, NULL, NULL); }   // a 0.0.661 kernel answers four words only (the monitor B may fall back, and ONLY after the five-word shape was refused (-EINVAL), R-S2; the monitor A never)
    if (rc) return rc;
    if (no != 4 && no != 5) return -EIO;
    *nout = no; return 0;
}
static int n48x_k_register(int inst, VkDeviceMemory mem, uint32_t pitch, uint32_t w, uint32_t h, uint32_t *slot, uint64_t *mc) {
    uint32_t handle = 0; int rc = N48X.bohandle(N48R.dev, mem, &handle); if (rc) return rc;
    const struct n48n_scan_reg reg = { .handle = handle, .offset = 0, .pitch_bytes = pitch, .height = h, .width = w, .format = N48N_SCAN_FMT_ARGB8888 };
    const uint64_t in[1] = { (uint64_t)inst }; uint64_t o[2] = { 0, 0 }; uint32_t no = 2;
    rc = N48X.call(N48R.dev, N48N_SEL_SCANX_REGISTER, in, 1, &reg, sizeof reg, o, &no, NULL, NULL);
    if (rc) return rc;
    if (no != 2) return -EIO;
    *slot = (uint32_t)o[0]; *mc = o[1]; return 0;
}
// (HDR stage 3b) how the kernel learns that a DP slot holds ARGB2101010. The Vulkan library's exports refuse every way a present
// could carry it (radv_darwin_n48n_call answers -1 for selector 12 and -EINVAL for a DP frame request with reserved0 set, both WITHOUT
// calling the kernel: that was Metal 225's failed present -> FAIL CLOSED -> no desktop). Selectors 22..26 pass through unchanged, so the
// format is a NOTE of its own (kext 0.0.997: selector 24, instance 0, flags 0x100 | 1) sent before the present. A 10-bit slot is noted
// before EVERY present (the kernel forgets its notes at each console restore, and one call per frame is noise); an 8-bit slot only when
// the kernel was last told 10. A note that fails is never a present failure: the frame is presented as before (wrong colours at worst).
static _Atomic uint8_t n48s_kfmt[N48N_SCAN_MAX_SLOTS];
static _Atomic int n48s_fmt_fail;
static void n48s_fmt_note(int slot, uint64_t sid) {
    if (slot < 0 || slot >= (int)N48N_SCAN_MAX_SLOTS || !N48X.call) return;
    const uint8_t f = atomic_load(&n48s_slotfmt[slot]) == 10 ? 10 : 8;
    if (f == 8 && atomic_load(&n48s_kfmt[slot]) != 10) return;
    if (atomic_load(&n48s_fmt_fail) >= 8) return;   // a kernel without the note (<= 0.0.996): stop asking
    const uint64_t in[3] = { 0, sid, 0x100ull | (f == 10 ? 1ull : 0ull) }; uint64_t o[3] = { 0, 0, 0 }; uint32_t no = 3;
    const int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_PRESENT, in, 3, NULL, 0, o, &no, NULL, NULL);
    if (rc == 0) {
        atomic_store(&n48s_fmt_fail, 0);
        if (atomic_exchange(&n48s_kfmt[slot], f) != f) { static _Atomic int n; if (atomic_fetch_add(&n, 1) < 16) N48LOG("scanout: kernel noted DP slot %d as %s; it scans %llu bpc%s", slot, f == 10 ? "ARGB2101010" : "ARGB8888", (unsigned long long)o[0], o[2] ? " (10-bit latched OFF in the kernel for this boot)" : ""); }
    } else { const int k = atomic_fetch_add(&n48s_fmt_fail, 1); N48LOG("scanout: the kernel refused the format note for DP slot %d (%s) rc %d (%d of 8): the frame is presented anyway", slot, f == 10 ? "ARGB2101010" : "ARGB8888", rc, k + 1); }
}
// (10-bit desktop in SDR) RDNA4FB 0.0.55 offers a 30-bit depth, so WindowServer draws the main monitor into 'l10r' surfaces
// also without HDR. Metal 229 copied those as ARGB8888 outside HDR mode, because the kernel scans the DP plane as 8 during every rate operation
// (false colours at login). Kernel 0.1.138 answers a question (selector 24, word 0x200) before each 10-bit DP copy: 10 = the frame may go to
// the plane as ARGB2101010, 8 = copy it as ARGB8888 (a rate operation, its pre-hold, the boot transition, the 10-bit latch-off). An older kernel
// refuses the question: then Metal 229's rule stays (ARGB8888 outside HDR). Kill file /private/tmp/n48m-nosdr10277 (looked at once a second).
int n48s_sdr10_277(void) {
    static _Atomic uint64_t next; static _Atomic int val = 1;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) {
        const int v = access("/private/tmp/n48m-nosdr10277", F_OK) != 0;
        if (atomic_exchange(&val, v) != v || nx == 0) N48LOG("Metal 277: 10-bit desktop frames outside HDR: %s", v ? "ON (when the kernel answers)" : "OFF (/private/tmp/n48m-nosdr10277)");
    }
    return atomic_load(&val);
}
static _Atomic int n48s_q277_fail;
static _Atomic uint64_t n48s_q277_retry;
static _Atomic int n48s_q277_last = -1;
// 1: the kernel lets a 10-bit frame go to the DP plane now; 0: copy ARGB8888 (it said so); -1: no answer (an older kernel, not acquired).
// No lock held (one call to the kernel).
int n48s_k10ok_277(void) {
    if (!N48X.call) return -1;
    const uint64_t now = n48_now();
    if (atomic_load(&n48s_q277_fail) >= 8 && now < atomic_load(&n48s_q277_retry)) return -1;   // 8 refusals in a row: ask again only every 10 s
    const uint64_t in[3] = { 0, 0, 0x200 }; uint64_t o[3] = { 0, 0, 0 }; uint32_t no = 3;
    const int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_PRESENT, in, 3, NULL, 0, o, &no, NULL, NULL);
    if (rc || no != 3) {
        const int k = atomic_fetch_add(&n48s_q277_fail, 1) + 1;
        if (k >= 8) atomic_store(&n48s_q277_retry, now + 10000000000ull);
        static _Atomic int fl; if (atomic_fetch_add(&fl, 1) < 8) N48LOG("Metal 277: the kernel did not answer the 10-bit question (rc %d, %u words; %d in a row): Metal 229's rule for this frame", rc, no, k);
        return -1;
    }
    atomic_store(&n48s_q277_fail, 0);
    const int ok = o[0] == 10 ? 1 : 0, code = ok ? 0 : (int)(o[2] & 7) + 8;
    if (atomic_exchange(&n48s_q277_last, code) != code) { static _Atomic int cl; if (atomic_fetch_add(&cl, 1) < 32) N48LOG("Metal 277: 10-bit DP frames %s%s%s%s", ok ? "go to the plane as ARGB2101010" : "are copied as ARGB8888:", (!ok && (o[2] & 1)) ? " 10-bit latched off" : "", (!ok && (o[2] & 2)) ? " format hold (rate operation / boot transition)" : "", (!ok && (o[2] & 4)) ? " a rate operation is about to start" : ""); }
    return ok;
}
// ---- Metal 278 (6 Dec 2026): HDR vividness level for the kernel (0.1.139 programs a saturation matrix while the HDR packet is on) ----
// Plus a brightness gain (kernel 0.1.140, word 0x20000 | gain: the PQ code times gain/100, SDR white higher).
// /Users/Shared/RDNA4/hdr-vivid holds "saturation [gain]" in percent (saturation 50..200, gain 70..200; 100 = the picture as macOS draws it).
// Looked at every 2 s from the DP present path; each value sent (selector 24 word 0x10000 | saturation, 0x20000 | gain) when it changes.
// /private/tmp/n48m-nohdrvivid278 = 100 100. No file and nothing sent before: nothing is sent; a file removed after a send sends 100 100.
static _Atomic uint64_t n48v278_next;
static _Atomic int n48v278_sent[2] = { -1, -1 };
static _Atomic int n48v278_lg;
static int n48v278_send(int which, int lv, uint64_t now) {
    const uint64_t in[3] = { 0, 0, ((uint64_t)(which + 1) << 16) | (uint64_t)lv }; uint64_t o[3] = { 0, 0, 0 }; uint32_t no = 3;
    const int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_PRESENT, in, 3, NULL, 0, o, &no, NULL, NULL);
    const int k = atomic_fetch_add(&n48v278_lg, 1);
    if (rc || no != 3) { if (k < 8) N48LOG("Metal 279: the kernel did not take HDR %s %d%% (rc %d, %u words): kernel older than %s?", which ? "brightness gain" : "saturation", lv, rc, no, which ? "0.1.140" : "0.1.139"); atomic_store(&n48v278_next, now + 30000000000ull); return -1; }
    atomic_store(&n48v278_sent[which], lv);
    if (k < 48) N48LOG("Metal 279: HDR %s %d%% sent to the kernel (was %llu)", which ? "brightness gain" : "saturation", lv, (unsigned long long)o[1]);
    return 0;
}
void n48s_vivid278(void) {
    if (!N48X.call) return;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&n48v278_next);
    if (now < nx || !atomic_compare_exchange_strong(&n48v278_next, &nx, now + 2000000000ull)) return;
    int v[2] = { 0, 0 }; struct stat st;
    if (stat("/private/tmp/n48m-nohdrvivid278", &st) == 0) v[0] = v[1] = 100;
    else {
        char b[32] = ""; const int fd = open("/Users/Shared/RDNA4/hdr-vivid", O_RDONLY);
        if (fd >= 0) { const ssize_t n = read(fd, b, sizeof b - 1); if (n > 0) b[n] = 0; close(fd); if (sscanf(b, "%d %d", &v[0], &v[1]) < 1) v[0] = v[1] = 0; }
    }
    for (int w = 0; w < 2; ++w) {
        const int sent = atomic_load(&n48v278_sent[w]); int lv = v[w];
        if (lv == 0) { if (sent <= 0 || sent == 100) continue; lv = 100; }
        lv = lv < (w ? 70 : 50) ? (w ? 70 : 50) : lv > 200 ? 200 : lv;
        if (lv != sent && n48v278_send(w, lv, now) != 0) return;
    }
}
static int n48x_k_present(int inst, uint32_t slot, uint64_t o[3]) { const uint64_t in[3] = { (uint64_t)inst, slot, 0 }; uint32_t no = 3; return N48X.call(N48R.dev, N48N_SEL_SCANX_PRESENT, in, 3, NULL, 0, o, &no, NULL, NULL) ?: (no == 3 ? 0 : -EIO); }
static int n48x_k_status(int inst, struct n48n_scan_status *st, uint64_t o[4]) {
    const uint64_t in[1] = { (uint64_t)inst }; uint32_t no = 4; size_t sz = sizeof *st; memset(st, 0, sizeof *st);
    const int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_STATUS, in, 1, NULL, 0, o, &no, st, &sz);
    return rc ?: (sz == sizeof *st && no == 4 ? 0 : -EIO);
}
static int n48x_k_release(int inst, uint64_t o[2]) { const uint64_t in[1] = { (uint64_t)inst }; uint32_t no = 2; return N48X.call(N48R.dev, N48N_SEL_SCANX_RELEASE, in, 1, NULL, 0, o, &no, NULL, NULL) ?: (no == 2 ? 0 : -EIO); }
// Release instance `inst` (the kernel puts A back, polled and verified) and stop presenting to it. Idempotent. N48S.mu held.
static void n48x_do_release_locked(int inst) {
    n48xi_t *const x = &N48XI(inst); const n48x_desc_t *const d = n48x_desc((uint32_t)inst);
    if (N48X.call && x->sm.acquired && !x->sm.released) {
        x->sm.released = 1; uint64_t o[2] = { 0, 0 }; const int rc = n48x_k_release(inst, o);
        N48LOG("scanout (instance %d, %s): release rc %d, restore of A verified %llu, plane MC after 0x%llx", inst, d ? d->name : "?", rc, (unsigned long long)o[0], (unsigned long long)o[1]);
    }
    if (x->sm.state == N48DF_ACTIVE) x->sm.state = N48DF_OFF;   // a released instance presents nothing more (the DP failing closed takes the HDMI displays with it)
}
static void n48x_release_all_locked(void) { for (int i = 1; i <= 2; i++) n48x_do_release_locked(i); }
// Fail closed: THAT instance only. The DP and the other display are never touched.
static void n48x_off_locked(int inst, int reason, const char *why) {
    n48xi_t *const x = &N48XI(inst); const n48x_desc_t *const d = n48x_desc((uint32_t)inst);
    const int rel = n48df_fail(&x->sm, reason);
    N48LOG("scanout (instance %d, %s): FAIL CLOSED / OFF (%s): %s", inst, d ? d->name : "?", n48s_reason_name(reason), why);
    if (rel) { x->sm.released = 0; n48x_do_release_locked(inst); }
}

uint32_t n48_acc_port;   // bundle 11: the accelerator port WindowServer's admitted device was created with (the table is a property of its parent, the Metal nub); set once, never released here

// ---- bundle 11 (M6 Stage 1a): the kernel's IOSurface ID -> display table (decisions: n48_m6route.h) --------------------------------------------------------------------------------------------------
// The table is the registry property "Navi48,M6Surf" of the Metal nub (the accelerator's parent: the channel Navi48,Ready already uses in WindowServer). Read OUTSIDE N48S.mu (a registry read is an IPC), stored under it.
static int n48s_m6_read(n48m6_t *tmp) {
    const uint32_t port = n48_acc_port;
    if (!port) return -1;
    io_registry_entry_t parent = 0;
    if (n48_nub_entry((io_registry_entry_t)port, &parent) != KERN_SUCCESS || !parent) return -1;
    CFTypeRef v = IORegistryEntryCreateCFProperty(parent, CFSTR(N48M6_PROP_SURF), kCFAllocatorDefault, 0);
    IOObjectRelease(parent);
    if (!v) return -2;
    int rc = -2;
    if (CFGetTypeID(v) == CFDataGetTypeID()) rc = n48m6_parse(tmp, CFDataGetBytePtr((CFDataRef)v), (size_t)CFDataGetLength((CFDataRef)v));
    CFRelease(v);
    return rc;
}
// Caller holds N48S.mu; it is dropped around the registry read and held again on return.
static void n48s_m6_refresh_locked(void) {
    pthread_mutex_unlock(&N48S.mu);
    n48m6_t tmp; memset(&tmp, 0, sizeof tmp);
    const int rc = n48s_m6_read(&tmp);
    pthread_mutex_lock(&N48S.mu);
    N48S.m6.refreshes++;
    if (rc == 0) { if (n48m6_store(&N48S.m6, &tmp) != 0 && N48S.m6.store_refused <= 3) N48LOG("m6: an OLDER table read (generation %u < cached %u) was not stored (out-of-order refresh)", tmp.gen, N48S.m6.gen); }   // bundle 13 (R2): never store an older generation over a newer one
    else { N48S.m6.refresh_fail++; if (N48S.m6.refresh_fail <= 3) N48LOG("m6: the kernel's surface table could not be read (rc %d, accelerator port 0x%x)", rc, n48_acc_port); }
}
// bundle 12 (queue 290 S3): an unknown ID is refreshed ASYNCHRONOUSLY - the registry read is an IPC, and it must never run (or sleep) on the serial present queue. At most one read is in flight; the result is stored
// under N48S.mu like every refresh. The completion that asked is not blocked: it is queued again N48M6_RETRY_NS later (n48s_complete_run).
static _Atomic int n48s_m6_refreshing;
static void n48s_m6_refresh_async(void) {
    if (atomic_exchange(&n48s_m6_refreshing, 1)) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        n48m6_t tmp; memset(&tmp, 0, sizeof tmp);
        const int rc = n48s_m6_read(&tmp);
        pthread_mutex_lock(&N48S.mu);
        N48S.m6.refreshes++;
        if (rc == 0) { if (n48m6_store(&N48S.m6, &tmp) != 0 && N48S.m6.store_refused <= 3) N48LOG("m6: an OLDER table read (generation %u < cached %u) was not stored (out-of-order refresh)", tmp.gen, N48S.m6.gen); }   // bundle 13 (R2)
        else { N48S.m6.refresh_fail++; if (N48S.m6.refresh_fail <= 3) N48LOG("m6: the kernel's surface table could not be read (rc %d, accelerator port 0x%x)", rc, n48_acc_port); }
        pthread_mutex_unlock(&N48S.mu);
        atomic_store(&n48s_m6_refreshing, 0);
    });
}
// N48S.mu held: a frame that will not be presented because of the table (SKIP / DROP): counted once, logged (the first 12), the slot released without touching last_seq (n48df_skip_content).
static void n48s_m6_skip_locked(int slot, uint32_t sid, int plan, n48df_t *sm) {   // bundle 13: the machine of the frame's instance
    const int v = n48m6_final_peek(&N48S.m6, sid);
    (void)n48m6_final_count(&N48S.m6, sid, (plan == N48M6_C_DROP || plan == N48X_C_DROP) ? N48M6_SKIP_UNKNOWN : v);
    n48df_skip_content(sm, slot);
    static int lg; if (lg < 12) { lg++; N48LOG("m6: frame for IOSurface %u NOT presented (%s)", sid, plan == N48M6_C_DROP ? "the kernel has not seen it on any pipe (or the table stayed stale)" : v == N48M6_SKIP_OTHER ? "the kernel maps it to another display" : "the kernel saw it on two pipes: AMBIGUOUS"); }
}
static void n48_m6_report(void) {
    pthread_mutex_lock(&N48S.mu);
    const int on = N48S.m6.latch;
    if (on) n48s_m6_refresh_locked();
    n48m6_t c = N48S.m6;
    pthread_mutex_unlock(&N48S.mu);
    if (!on) return;
    N48LOG("m6: surfaces for instance 1/2: %u/%u (kernel table %u IDs: instance 0 %u, ambiguous %u; refreshes %llu failed %llu); frames completed without a present: at the gate instance 1 %llu instance 2 %llu ambiguous %llu, at the present instance 1 %llu instance 2 %llu ambiguous %llu unknown %llu; tentative at the gate %llu; presented to instance 0 %llu",
           n48m6_count_inst(&c, N48M6_INST_MONA), n48m6_count_inst(&c, N48M6_INST_MONB), c.n, n48m6_count_inst(&c, N48M6_INST_DP), n48m6_count_ambig(&c), (unsigned long long)c.refreshes, (unsigned long long)c.refresh_fail,
           (unsigned long long)c.gate_skip[N48M6_INST_MONA], (unsigned long long)c.gate_skip[N48M6_INST_MONB], (unsigned long long)c.gate_ambig, (unsigned long long)c.fin_skip[N48M6_INST_MONA], (unsigned long long)c.fin_skip[N48M6_INST_MONB],
           (unsigned long long)c.fin_ambig, (unsigned long long)c.fin_unknown, (unsigned long long)c.gate_tentative, (unsigned long long)c.fin_ok);
}

static const char *n48s_reason_name(int r) {
    static const char *n[] = { "none/released-on-request", "kill-file", "missing-export", "ENOSYS", "plane-geometry", "scanout-error", "plane-lost", "slot-alloc" };
    return r >= 0 && r < (int)(sizeof n / sizeof n[0]) ? n[r] : "?";
}
static BOOL n48s_testmode(void) { const char *e = getenv("N48M_TEST_DISPFLIP"); return n48_allow() && e && !strcmp(e, "1"); }

// DP pause is negotiated only on a kernel advertising the private protocol.
// A kernel without that capability keeps the existing producer/timer path.
static int n48s_dp_call_locked(uint64_t op, const n48dp_msg *in, n48dp_msg *out) {
    if (!N48X.call) return -ENOSYS;
    uint32_t no=0; size_t sz=sizeof *out;
    memset(out,0,sizeof *out);
    int rc=N48X.call(N48R.dev,N48DP_SELECTOR,&op,1,in,sizeof *in,NULL,&no,out,&sz);
    return rc ?: ((no==0 && sz==sizeof *out) ? 0 : -EIO);
}
static struct n48dpf_request n48s_dp_frame_request_locked(uint32_t slot,uint64_t ticket){
    const n48dp_msg *m=&N48S.dpPause.m;
    return (struct n48dpf_request){.version=N48DPF_VERSION,.size=sizeof(struct n48dpf_request),
      .epoch=m->epoch,.session=m->session,.generation=m->generation,.request=m->request,.ticket=ticket,.slot=slot};
}
// PRESENT is intentionally called WITHOUT N48S.mu: HDMI planning/completion
// can continue during the bounded native/GFX/SDMA wait.
static int n48s_dp_frame_call(uint64_t op,const struct n48dpf_request *in,struct n48dpf_reply *out){
    if(!N48X.call)return -ENOSYS;
    uint32_t no=0;size_t size=sizeof *out;memset(out,0,sizeof *out);
    int rc=N48X.call(N48R.dev,N48DPF_SELECTOR,&op,1,in,sizeof *in,NULL,&no,out,&size);
    if(rc)return rc;
    if(no||size!=sizeof *out||out->version!=N48DPF_VERSION||out->size!=sizeof *out||out->caps!=N48DPF_CAP_COPY)return -EIO;
    if(op!=N48DPF_CAPS&&(out->epoch!=in->epoch||out->session!=in->session||out->generation!=in->generation||out->request!=in->request||out->fault))return -EIO;
    return 0;
}
// N48S.mu owns creation, cancellation and every handler admission. Cancellation
// does not wait for a queued handler; that handler checks the cleared pointer
// under the same mutex before doing any work. Neither timer owns a scan buffer.
static void n48s_dp_control_stop_locked(void) {
    if (N48S.dpControlTimer) {
        dispatch_source_cancel(N48S.dpControlTimer);
        N48S.dpControlTimer=nil;
    }
}
void n48s_dp_fault_locked(uint32_t why) {
    n48dp_producer_fault(&N48S.dpPause,why);
    n48s_dp_control_stop_locked(); // sticky fault: no further fast control polling
    if (N48S.dpPause.enabled && !N48S.dpFaultSent) {
        n48dp_msg out;
        if (!n48s_dp_call_locked(N48DP_FAULT,&N48S.dpPause.m,&out)) N48S.dpFaultSent=1;
    }
    // Preserve all buffers, base pins and the shared timer. HDMI keeps its own status/present path.
}
// While the private-copy channel is live the kernel may take the frames back: STATUS then answers active=0 and
// PRESENT answers Busy (the kernel's manual return from 160 Hz to the single 60 Hz surface; it started no copy for a refused
// present). That is not a fault: stop planning frames and wait. n48s_dp_poll_locked resolves the wait: RESUMED = the kernel
// finished the return (legacy presents resume with a full copy); ACKED with STATUS active again = the Busy was transient.
static void n48s_dp_return_wait_locked(const char *why) {
    if (!N48S.dpFrameActive || !N48S.dpPause.enabled || N48S.dpPause.m.fault) return;
    if (!N48S.dpReturnWait) N48LOG("scanout: private frames paused by the kernel (%s); waiting, no fault", why);
    N48S.dpReturnWait=1; N48S.dpPause.paused=1;
}
static BOOL n48s_dp_poll_locked(void) {
    n48dp_producer *p=&N48S.dpPause;
    if (!p->enabled) return YES;
    if (p->m.fault) { n48s_dp_fault_locked(p->m.fault); return NO; }
    n48dp_msg out;
    if (n48s_dp_call_locked(N48DP_POLL,&p->m,&out)) { n48s_dp_fault_locked(N48DP_F_PROTOCOL); return NO; }
    if (N48S.dpFrameActive) {
        // Kernel ACK remains sticky while the typed private-copy channel is live.
        // RESUMED with the same token is the kernel's completed return to the single surface. Leave the private
        // channel; observe() accepts RESUMED only from a paused, ACKed producer, and a resume starts a full copy.
        if (n48dp_token(&p->m,&out)&&out.phase==N48DP_RESUMED&&!out.fault&&out.flags==N48DP_CAP_PROTOCOL&&!out.reserved) {
            N48S.dpFrameActive=0; N48S.dpReturnWait=0; p->paused=1;
            if (n48dp_producer_observe(p,&out,n48_now())) {
                N48S.sm.head=-1; N48S.sm.head_id=0; N48S.sm.carry_full=1;
                N48LOG("scanout: the kernel returned the display to the single surface; legacy presents resume with a full copy");
            }
            if (p->m.fault) n48s_dp_fault_locked(p->m.fault);
            return !p->paused && !p->m.fault;
        }
        if (!n48dp_token(&p->m,&out)||out.phase!=N48DP_ACKED||out.fault||out.flags!=N48DP_CAP_PROTOCOL||out.reserved)
            n48s_dp_fault_locked(N48DP_F_PROTOCOL);
        else if (N48S.dpReturnWait) {
            struct n48dpf_request q=n48s_dp_frame_request_locked(0,0);struct n48dpf_reply f;
            if(n48s_dp_frame_call(N48DPF_STATUS,&q,&f)) n48s_dp_fault_locked(N48DP_F_PROTOCOL);
            else if(f.active){   // the private channel is live again: the refused frame is gone, repaint everything
                N48S.dpReturnWait=0;p->paused=0;
                N48S.sm.head=-1;N48S.sm.head_id=0;N48S.sm.carry_full=1;
            }
        }
        return !p->paused && !p->m.fault;
    }
    if (n48dp_producer_observe(p,&out,n48_now())) {
        N48S.sm.head=-1; N48S.sm.head_id=0; N48S.sm.carry_full=1; // resume starts a full copy
    }
    n48dp_msg ack;
    if (n48dp_producer_ack(p,n48_now(),&ack)) {
        if (n48s_dp_call_locked(N48DP_ACK,&ack,&out) || !n48dp_token(&ack,&out) || out.phase!=N48DP_ACKED || out.fault)
            n48s_dp_fault_locked(N48DP_F_PROTOCOL);
        else p->ack_sent=1;
    }
    if (N48S.dpFrameCap && p->paused && p->ack_sent && !p->m.fault && out.phase==N48DP_ACKED) {
        struct n48dpf_request q=n48s_dp_frame_request_locked(0,0);struct n48dpf_reply f;
        if(n48s_dp_frame_call(N48DPF_STATUS,&q,&f)) n48s_dp_fault_locked(N48DP_F_PROTOCOL);
        else if(f.active){
            N48S.dpFrameActive=1;p->paused=0;
            N48S.sm.head=-1;N48S.sm.head_id=0;N48S.sm.carry_full=1;
        }
    }
    if (p->m.fault) n48s_dp_fault_locked(p->m.fault);
    return !p->paused && !p->m.fault;
}
static void n48s_dp_attach_locked(void) {
    n48dp_msg in={0}, out;
    if (n48s_dp_call_locked(N48DP_CAPS,&in,&out) || out.flags!=N48DP_CAP_PROTOCOL) return;
    struct n48dpf_request q={.version=N48DPF_VERSION,.size=sizeof q};struct n48dpf_reply f;
    N48S.dpFrameCap=n48s_dp_frame_call(N48DPF_CAPS,&q,&f)==0;
    // This is before any slot has been planned. Never attach an untracked producer mid-flight.
    const int rc=n48s_dp_call_locked(N48DP_ATTACH,&in,&out);
    if (rc || !n48dp_producer_attach(&N48S.dpPause,&out)) {
        // After advertised capability, an attempted ATTACH can succeed in the kernel
        // with a lost/malformed reply. Never fall back to legacy Release-all.
        N48S.dpPause.enabled=1; N48S.dpPause.m=out;
        n48s_dp_fault_locked(N48DP_F_PROTOCOL);
    }
}

// Poll only the negotiated CPU control protocol. In REQUESTED the existing
// writer tickets still decide when ACK is legal. In ACKED, selector28 STATUS
// may advertise the private producer; pending is active=0, not a GPU failure.
// This never calls legacy scan Status/Present, submits work, or runs HDMI/file
// maintenance. The unchanged one-second timer remains responsible for those.
static void n48s_dp_control_tick(void) {
    pthread_mutex_lock(&N48S.mu);
    if (N48S.dpControlTimer && N48S.dpPause.enabled &&
        !N48S.dpPause.m.fault && N48S.sm.state==N48DF_ACTIVE &&
        N48S.sm.acquired && !N48S.sm.released) {
        (void)n48s_dp_poll_locked();
    } else n48s_dp_control_stop_locked();
    pthread_mutex_unlock(&N48S.mu);
}
static void n48s_dp_control_start_locked(void) {
    // Called only after the device, all registered slots, successful ATTACH
    // and the ordinary keepalive have been initialized, before any copy plan.
    if (!N48S.dpPause.enabled || N48S.dpPause.m.fault || N48S.dpControlTimer ||
        N48S.sm.state!=N48DF_ACTIVE || !N48S.sm.acquired || N48S.sm.released) return;
    dispatch_source_t t=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,
        dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0));
    if (!t) {
        N48LOG("scanout: DP control timer creation failed; retain negotiated producer");
        n48s_dp_fault_locked(N48DP_F_PROTOCOL);
        return;
    }
    const uint64_t period=20ull*NSEC_PER_MSEC;
    dispatch_source_set_timer(t,dispatch_time(DISPATCH_TIME_NOW,(int64_t)period),period,NSEC_PER_MSEC);
    dispatch_source_set_event_handler(t, ^{ n48s_dp_control_tick(); });
    N48S.dpControlTimer=t;
    dispatch_resume(t);
}

// Release the plane (idempotent in the kernel) and stop the keep-alive. Called with the mutex held, at most once per process by the state machine's rule.
static void n48s_do_release_locked(void) {
    n48s_busy_trace_summary_locked(1);
    n48s_dp_control_stop_locked();
    if (N48S.dpPause.enabled) {
        n48s_dp_fault_locked(N48DP_F_RELEASE);
        n48dp_msg out; (void)n48s_dp_call_locked(N48DP_RELEASE,&N48S.dpPause.m,&out);
        return; // DP-only retention; no HDMI release and no shared timer cancellation
    }
    n48x_release_all_locked();   // bundle 13/15: the HDMI instances' A go back with the DP's console (the keep-alive ends with the timer below: a monitor B left acquired would be restored by the kernel's 5 s watchdog anyway)
    if (N48S.fr) { uint64_t o[2] = { 0, 0 }; int rc = N48S.fr(N48R.dev, o);
        N48LOG("scanout: release rc %d, console restore verified %llu, plane MC after 0x%llx", rc, (unsigned long long)o[0], (unsigned long long)o[1]); }
    if (N48S.timer) { dispatch_source_cancel(N48S.timer); N48S.timer = nil; }
}
// Fail closed: disable D-copy for the process and release the plane if it was taken.
static void n48s_off_locked(int reason, const char *why) {
    int rel = n48df_fail(&N48S.sm, reason);
    N48LOG("scanout: FAIL CLOSED / OFF (%s): %s", n48s_reason_name(reason), why);
    if (rel) n48s_do_release_locked();
}

// Metal 55 BEGIN dispvram_fn: the switch of "display surfaces in video memory" (WindowServer only, latched once per process).
_Atomic uint64_t n48_dispvram_n;
BOOL n48_dispvram_on(void) {
    static int on; static dispatch_once_t once;
    dispatch_once(&once, ^{
        on = n48_is_ws() && access("/private/var/tmp/n48m-dispvram-off", F_OK) != 0;
        N48LOG("scanout: display surfaces in video memory: %s", on ? "ON" : (n48_is_ws() ? "OFF (/private/var/tmp/n48m-dispvram-off exists)" : "off (not WindowServer)"));
    });
    return on != 0;
}
// Metal 55 END dispvram_fn
// First display-surface candidate: kill switch, dlsym of the six exports, query, visible-pool memory type. Never retried.
static void n48s_bind_locked(void) {
    if (N48S.bound) return;
    N48S.bound = 1; N48S.tStart = n48_now();
    struct stat sb;
    BOOL killed = stat(N48_NOFLIP_FILE, &sb) == 0;
    n48df_init(&N48S.sm, killed);
    N48S.sm.presentall = stat(N48_PRESENTALL_FILE, &sb) == 0;
    if (N48S.sm.presentall) N48LOG("scanout: final-pass rule DISABLED at bind: " N48_PRESENTALL_FILE " exists (every display write is copied and presented)");
    if (killed) { N48LOG("scanout: D-copy OFF: kill switch " N48_NOFLIP_FILE " exists (read once per process)"); return; }
    #define SYM(f, n) do { N48S.f = (void *)dlsym(N48R.lib, "radv_darwin_scanout_" n); if (!N48S.f) { miss = YES; N48LOG("scanout: export radv_darwin_scanout_" n " NOT found in the loaded RADV"); } } while (0)
    BOOL miss = NO;
    SYM(fq, "query"); SYM(fa, "acquire"); SYM(fg, "register"); SYM(fp, "present"); SYM(fs, "status"); SYM(fr, "release");
    #undef SYM
    if (miss) { N48S.fr = NULL; n48s_off_locked(N48DF_R_NOSYM, "D-copy needs all six radv_darwin_scanout_* exports; the kernel v1 copy continues"); return; }
    struct n48n_scan_query q; memset(&q, 0, sizeof q);
    int rc = N48S.fq(N48R.dev, &q);
    if (rc) { char m[96]; snprintf(m, sizeof m, "scanout_query rc %d (-ENOSYS %d = not a native kext / ABI minor < 1)", rc, -ENOSYS); n48s_off_locked(rc == -ENOSYS ? N48DF_R_NOSYS : N48DF_R_ERROR, m); return; }
    N48S.m6.latch = (q.flags & N48N_SCANQ_M6) != 0;
    if (N48S.m6.latch) N48LOG("scanout: the kernel latch navi48-m6 is ON (scan_query flag N48N_SCANQ_M6): only surfaces the kernel maps to instance 0 are presented; the table is the Metal nub's property %s (accelerator port 0x%x)", N48M6_PROP_SURF, n48_acc_port);
    N48LOG("scanout: query: %ux%u plane, pitch %u px, hubp_format %u sw_mode %u, refresh %u mHz, flags 0x%x (LIT %d NATIVE %d ACQUIRED %d GEOM_OK %d), console MC 0x%llx",
           q.plane_w, q.plane_h, q.pitch_px, q.hubp_format, q.sw_mode, q.refresh_mhz, q.flags, !!(q.flags & N48N_SCANQ_LIT), !!(q.flags & N48N_SCANQ_NATIVE), !!(q.flags & N48N_SCANQ_ACQUIRED),
           !!(q.flags & N48N_SCANQ_GEOM_OK), (unsigned long long)q.console_mc);
    if (!(q.flags & N48N_SCANQ_GEOM_OK) || !q.plane_w || !q.plane_h || q.pitch_px < q.plane_w) { n48s_off_locked(N48DF_R_GEOM, "the live plane is not linear ARGB8888 with a plausible pitch (GEOM_OK clear)"); return; }
    N48S.pw = q.plane_w; N48S.ph = q.plane_h; N48S.pitch = q.pitch_px * 4;
    N48S.slotBytes = ((uint64_t)N48S.pitch * N48S.ph + 65535) & ~(uint64_t)65535;
    N48S.scaleOn = stat(N48X_NOSCALE_FILE, &sb) != 0;
    N48LOG("scanout: scaled display surfaces (a DP surface larger than the %ux%u plane, same aspect, at most 2x): %s", N48S.pw, N48S.ph, N48S.scaleOn ? "ACCEPTED (downsized into the slot with one linear blit)" : "OFF: kill file " N48X_NOSCALE_FILE " exists");
    {   // bundle 13/15 (M6 Stage 1b/2): is HDMI instance 1 (the monitor A) / 2 (the monitor B) enabled? ALL of: the kernel latches (both Stage-1b ones; the monitor A also navi48-m6flip1), both Mesa exports, THAT instance's kill file absent. The plane geometry is the
        // descriptor's (cross-checked by the Acquire), NOT the DP's scan query. Anything missing = that instance OFF, the DP and the other display are unaffected.
        N48X.call = (n48x_call_t)dlsym(N48R.lib, "radv_darwin_n48n_call"); N48X.bohandle = (n48x_bohandle_t)dlsym(N48R.lib, "radv_darwin_n48n_bo_handle");
        (void)n48x_geom_refresh_locked(6u, "bind");   // Nothing is acquired yet: both rows may take the kernel's geometry
        for (int xi = 1; xi <= 2; xi++) {
            const n48x_desc_t *const d = n48x_desc((uint32_t)xi); struct stat xs_;
            const n48x_enable_t xe = { .inst = (uint32_t)xi, .kernel_m6 = (q.flags & N48N_SCANQ_M6) != 0, .kernel_m6flip = (q.flags & N48X_SCANQ_M6FLIP) != 0, .kernel_m6flip1 = (q.flags & N48X_SCANQ_M6FLIP1) != 0,
                                       .have_call = N48X.call != NULL, .have_handle = N48X.bohandle != NULL, .killfile = stat(d->killfile, &xs_) == 0 };
            N48XI(xi).enabled = n48x_enabled(&xe);
            n48df_init(&N48XI(xi).sm, 0);
            if (xe.kernel_m6flip) N48LOG("scanout: instance %d (the %s): %s (kernel latches m6 %d m6flip %d m6flip1 %d, exports call %d bo_handle %d, kill file %s; geometry %ux%u pitch %u B from the table (Metal 49: the kernel's, or the built-in one), slot %llu B)", xi, d->name, N48XI(xi).enabled ? "ENABLED (acquired lazily at the first frame the table maps to it)" : "OFF",
                   xe.kernel_m6, xe.kernel_m6flip, xe.kernel_m6flip1, xe.have_call, xe.have_handle, xe.killfile ? "PRESENT" : "absent", d->w, d->h, d->pitch_bytes, (unsigned long long)d->slot_bytes);
        }
    }
    N48S.vtype = n48_find_mem(0xFFFFFFFFu, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    for (uint32_t i = 0; i < N48R.mp.memoryTypeCount; i++)
        N48LOG("scanout: RADV memory type %u: flags 0x%x heap %u (%llu MiB)%s", i, N48R.mp.memoryTypes[i].propertyFlags, N48R.mp.memoryTypes[i].heapIndex,
               (unsigned long long)(N48R.mp.memoryHeaps[N48R.mp.memoryTypes[i].heapIndex].size >> 20), (int)i == N48S.vtype ? "  <- visible-pool VRAM (DEVICE_LOCAL|HOST_VISIBLE|HOST_COHERENT), used for the scanout slots" : "");
    if (N48S.vtype < 0) { n48s_off_locked(N48DF_R_ALLOC, "no DEVICE_LOCAL|HOST_VISIBLE|HOST_COHERENT memory type in RADV's list"); return; }
    N48LOG("scanout: bound: plane %ux%u pitch %u B, slot %llu B (rounded to 64 KiB), visible-pool memory type %d; visible-pool free space is NOT queryable here (VK_EXT_memory_budget not used): SUSPECTED unknown, the first slot allocation reports it by succeeding or failing", N48S.pw, N48S.ph, N48S.pitch, (unsigned long long)N48S.slotBytes, N48S.vtype);
}
static uintptr_t n48bt_addr[N48BT_SLOTS];   // 0 = empty
static uint8_t   n48bt_hit[N48BT_SLOTS];    // 1 = the frame resolves to DisplaySurface::GetMTLTexture
static int n48bt_lookup(uintptr_t a, BOOL *hit) {   // 1 = known (verdict in *hit), 0 = not known, -1 = table full
    for (unsigned k = 0, i = (unsigned)((a >> 4) * 2654435761u) % N48BT_SLOTS; k < N48BT_SLOTS; k++, i = (i + 1u) % N48BT_SLOTS) {
        if (n48bt_addr[i] == a) { *hit = n48bt_hit[i] != 0; return 1; }
        if (n48bt_addr[i] == 0) return 0;
    }
    return -1;
}
static void n48bt_store(uintptr_t a, BOOL hit) {
    for (unsigned k = 0, i = (unsigned)((a >> 4) * 2654435761u) % N48BT_SLOTS; k < N48BT_SLOTS; k++, i = (i + 1u) % N48BT_SLOTS)
        if (n48bt_addr[i] == 0 || n48bt_addr[i] == a) { n48bt_addr[i] = a; n48bt_hit[i] = hit ? 1 : 0; return; }
}
static BOOL n48s_bt_signal(BOOL logframes) {
    void *fr[64]; const int n = backtrace(fr, 64);
    const BOOL cache = access("/private/tmp/n48m-nobtcache236", F_OK) != 0;
    BOOL hit = NO; char line[1600]; size_t o = 0; line[0] = 0;
    for (int i = 0; i < n; i++) {
        const uintptr_t a = (uintptr_t)fr[i];
        BOOL h = NO;
        if (!logframes && cache && n48bt_lookup(a, &h) == 1) { if (h) hit = YES; continue; }
        Dl_info di;
        if (!dladdr(fr[i], &di)) { if (cache) n48bt_store(a, NO); continue; }
        const char *sn = di.dli_sname ? di.dli_sname : "";
        h = strstr(sn, "DisplaySurface") && strstr(sn, "GetMTLTexture");
        if (h) hit = YES;
        if (cache) n48bt_store(a, h);
        if (logframes && i < 16 && o + 200 < sizeof line) { const char *im = di.dli_fname ? strrchr(di.dli_fname, '/') : NULL; o += (size_t)snprintf(line + o, sizeof line - o, " [%d]%s:%.70s", i, im ? im + 1 : "?", sn); }
    }
    if (logframes) N48LOG("scanout: caller backtrace:%s", line);
    return hit;
}

// Called at the end of -initWithDevice:descriptor:iosurface:plane: (RADV is open). YES = this texture is one of CoreDisplay's display surfaces.
// P4: the verdict (positive and negative) is cached per IOSurface id (key id + base + size + pitch + alloc, 64 entries, LRU) so the backtrace test (dladdr per frame) runs once per surface.
static void n48_scan_cc_counters(uint64_t *h, uint64_t *m, uint64_t *mm) {
    pthread_mutex_lock(&N48S.mu); *h = N48S.cc.hits; *m = N48S.cc.misses; *mm = N48S.cc.mismatches; pthread_mutex_unlock(&N48S.mu);
}
static uint32_t n48x_miss_ask_locked(void) {
    static uint64_t last[3], asked, found;
    if (!n48x_missask251()) return 0u;
    uint32_t m = 0u; const uint64_t now = n48_now();
    for (int i = 1; i <= 2; i++) {
        n48xi_t *const X = &N48XI(i);
        if (!X->enabled || X->sm.state != N48DF_ACTIVE || X->revoke_pending) continue;
        if (last[i] && now - last[i] < N48X_MISS_ASK_NS) continue;
        last[i] = now; asked++;
        // the bare call: only the revoke verdict is acted on here (an error or any other answer is left to the keep-alive and to the next frame's own Status, as before)
        struct n48n_scan_status st; uint64_t so[4] = { 0, 0, 0, 0 };
        if (n48x_k_status(i, &st, so) != 0 || st.acquired || !(st.flags & N48N_SCANST_REVOKED)) continue;
        const uint64_t r0 = X->revokes;
        n48x_revoke_begin_locked(i, "a surface of no known display size");
        if (X->revokes != r0) { m |= 1u << i; found++;
            if (found <= 16u || !(found & 63u)) N48LOG("scanout (instance %d): the size change was noticed at a surface of no known display size, not at the next tick (Metal 251; #%llu of %llu asks)", i, (unsigned long long)found, (unsigned long long)asked); }
    }
    return m;
}
BOOL n48s_classify(size_t w, size_t h, uint32_t spf, NSUInteger usage, size_t bpr, size_t alloc, unsigned sid, const void *base) {
    if ((spf != N48S_FOURCC_BGRA && !(spf == N48S_FOURCC_L10R && n48s_10bit_on())) || !(usage & MTLTextureUsageRenderTarget) || w < 640 || h < 480 || ((w < 1024 || h < 600) && !n48s_small252())) return NO;   // cheap prefilter: no lock, no log (Metal 225: 'l10r' too; Metal 252: the kernel's own floor in WindowServer)
    BOOL ok = NO;
    pthread_mutex_lock(&N48S.mu);
    n48s_bind_locked();
    if (N48S.sm.state != N48DF_OFF) {
        int cv = 0;
        if (n48cc_lookup(&N48S.cc, sid, (uint64_t)(uintptr_t)base, w, h, bpr, alloc, &cv)) ok = cv != 0;
        else {
            // bundle 15: the surface is a candidate when its size is the DP's plane OR an ENABLED HDMI instance's own geometry (the monitor A's 1920x1080 never matches the DP's plane)
            uint32_t cmask = n48x_classify_mask_s(N48S.scaleOn, N48S.pw, N48S.ph, N48S.pitch, n48x_onmask_locked(), (uint32_t)w, (uint32_t)h, (uint32_t)bpr);   // Also a larger DP surface (scaled)
            // No display has this size, but an ACQUIRED HDMI-class instance may have been taken back for a size change a moment ago: ask, and judge again against the table read after it.
            if (cmask == 0u && n48x_miss_ask_locked() != 0u)
                cmask = n48x_classify_mask_s(N48S.scaleOn, N48S.pw, N48S.ph, N48S.pitch, n48x_onmask_locked(), (uint32_t)w, (uint32_t)h, (uint32_t)bpr);
            // No display has this size. If an enabled HDMI-class instance was never acquired its geometry may be newer in the kernel than in the table (its display came up after the bind): re-read it (rate-limited) and judge again.
            if (cmask == 0u && n48x_geom_refresh_due_p(n48x_unbound_mask_locked(), n48_now(), N48XG.readNs, N48XG.pendUntilNs) && n48x_geom_refresh_locked(n48x_unbound_mask_locked(), "a surface of no known display size") != 0u)
                cmask = n48x_classify_mask_s(N48S.scaleOn, N48S.pw, N48S.ph, N48S.pitch, n48x_onmask_locked(), (uint32_t)w, (uint32_t)h, (uint32_t)bpr);
            // The size of an enabled HDMI-class instance with another row length is said once in a while (a mode whose width is not a multiple of 64 pixels has a plane pitch above width x 4)
            if (cmask == 0u) for (uint32_t i_ = 1; i_ <= 2; i_++) { const n48x_desc_t *d_ = n48x_desc(i_);
                if (d_ && ((n48x_onmask_locked() >> i_) & 1u) && d_->w == (uint32_t)w && d_->h == (uint32_t)h && d_->pitch_bytes != (uint32_t)bpr) { static uint32_t n_;
                    if (n_++ < 8u) N48LOG("scanout (instance %u): a %zux%zu surface (IOSurface id %u) has %zu bytes per row, the plane's pitch is %u: not taken as this display's surface", i_, w, h, sid, bpr, d_->pitch_bytes); } }
            BOOL size = cmask != 0u, pitch = size && alloc >= (size_t)bpr * h;
            // Reviewer: the backtrace only when the geometry can match, and only POSITIVE verdicts are cached: a display surface whose first texture came from
            // another caller must still be found when CoreDisplay's GetMTLTexture asks for it later (a cached NO would freeze the screen on that surface).
            BOOL bt = (size && pitch) ? n48s_bt_signal(N48S.ncand++ < 3) : NO, test = n48s_testmode();
            if (size && pitch) N48LOGR("scanout: display-surface candidate: IOSurface id %u %zux%zu bpr %zu, signals: format_BGRA=1 size_eq_plane=%d usage_RenderTarget=1 pitch_eq_plane=%d caller_DisplaySurface_GetMTLTexture=%d%s",
                   sid, w, h, bpr, size, pitch, bt, test ? " (N48M_TEST_DISPFLIP: backtrace signal waived)" : "");
            ok = size && pitch && (bt || test);
            if (ok) n48cc_put(&N48S.cc, sid, (uint64_t)(uintptr_t)base, w, h, bpr, alloc, 1);
            if (ok && (N48S.hdrWas || n48s_finalrule235())) { n48df_t *m_ = &N48S.sm; for (int i_ = 0; i_ < m_->nscan; i_++) if (m_->scan_id[i_] == sid) { memmove(&m_->scan_id[i_], &m_->scan_id[i_ + 1], sizeof m_->scan_id[0] * (size_t)(m_->nscan - i_ - 1)); m_->nscan--; break; } }   // A new surface under an old id: its role is learnt again
            if (ok) { N48S.ndisp++; N48LOG("scanout: display surface #%d identified: IOSurface id %u (expect 3 per WindowServer; counted once per surface id, later textures of the same surface hit the classify cache)", N48S.ndisp, sid); }
        }
    }
    if (ok) {   // bundle 15: remember the surface's geometry for the size gate (a cache hit records it too)
        unsigned k = 0; for (; k < 64u; k++) if (N48S.sg[k].sid == sid) break;
        if (k == 64u) { k = N48S.sgi++ % 64u; }
        N48S.sg[k].sid = sid; N48S.sg[k].w = (uint32_t)w; N48S.sg[k].h = (uint32_t)h; N48S.sg[k].bpr = (uint32_t)bpr;
    }
    pthread_mutex_unlock(&N48S.mu);
    return ok;
}

static BOOL n48s_status_locked(struct n48n_scan_status *st) {
    if (!n48s_dp_poll_locked()) { n48bt_scope(&N48S.busy_trace, 0); return NO; }
    int rc;
    if(N48S.dpFrameActive){
        struct n48dpf_request q=n48s_dp_frame_request_locked(0,0);struct n48dpf_reply f;
        rc=n48s_dp_frame_call(N48DPF_STATUS,&q,&f);
        if(!rc&&!f.active){ n48s_dp_return_wait_locked("status"); n48bt_scope(&N48S.busy_trace, 0); return NO; }   // was -EIO
        if(!rc)*st=f.scan;
    }else rc=N48S.fs(N48R.dev,st);
    const int ordinary_dp = !N48S.dpPause.enabled && !N48S.dpFrameActive;
    const int trace_eligible = ordinary_dp && N48S.sm.state == N48DF_ACTIVE;
    const uint64_t now = n48_now();
    n48bt_response(&N48S.busy_trace, trace_eligible, N48BT_STATUS, rc, now);
    if (n48mb_display_defer(&N48S.mode_busy, &N48S.sm, 0, ordinary_dp, rc, now)) {
        N48LOGR("scanout (instance 0): mode lease busy; keep buffers, defer frame");
        return NO; // no copy plan may use stale status flags
    }
    if (rc) { n48bt_scope(&N48S.busy_trace, 0); char m[64]; snprintf(m, sizeof m, "scanout_status rc %d", rc); n48s_off_locked(N48DF_R_ERROR, m); return NO; }
    if (!st->acquired || (st->flags & (N48N_SCANST_RESTORING | N48N_SCANST_STORM))) {
        n48bt_status(&N48S.busy_trace, trace_eligible, 0, 0, 0, now);
        char m[96]; snprintf(m, sizeof m, "the kernel ended the acquisition (acquired %u flags 0x%x watchdog_restores %llu)", st->acquired, st->flags, (unsigned long long)st->watchdog_restores);
        n48s_off_locked(N48DF_R_PLANELOST, m); return NO; }
    n48bt_status(&N48S.busy_trace, trace_eligible, 1, st->presents, st->latched, now);
    return YES;
}
_Atomic uint64_t n48s_imgcopies;   // P6: display copies recorded from an image source (a display surface with no CPU mapping)
static void n48pe_log_locked(void);       // defined with the early-plan state, before n48s_plan
static void n48s_log_counters_locked(const struct n48n_scan_status *st) {
    {
        const uint64_t a = atomic_load(&n48s_dropsup_n), b = atomic_load(&n48s_dropsup_frames), c = atomic_load(&n48s_hold238_n), d = atomic_load(&n48s_hold238_sup);
        { const int on239 = n48s_head239(); { N48LOG("scanout: Metal 239 command-buffer head barrier %s (%llu WindowServer command buffers begun with it) [off: /private/tmp/n48m-nohead239]", on239 ? "ON" : "OFF", (unsigned long long)atomic_load(&n48s_head239_n)); } }
        if (a || c) N48LOG("scanout: unfinished-frame rules (238): later frame without a slot superseded an earlier one %llu times (%llu frames kept off the screen, shown again by a forced catch-up); final frames held until commit + 1 ms %llu, of those superseded by the composite that followed %llu [off: /private/tmp/n48m-nodropsup238, /private/tmp/n48m-nohold238]",
                           (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)d);
    }
    N48LOG("scanout: counters: presents %llu (kernel presents %llu) latched %llu replaced %llu repeats %llu refused %llu watchdog_restores %llu drops %llu gpu_fail %llu stale_skipped %llu superseded_skipped %llu multi_disp_cbs %llu inflight %d display_surfaces %d hold %s H %d held %llu held_superseded %llu held_presented %llu hold_total_ms %.1f hold_mean_ms %.3f image_source_copies %llu",
           (unsigned long long)N48S.sm.presents, (unsigned long long)st->presents, (unsigned long long)st->latched, (unsigned long long)st->replaced, (unsigned long long)st->repeats,
           (unsigned long long)st->refused, (unsigned long long)st->watchdog_restores, (unsigned long long)N48S.sm.drops, (unsigned long long)N48S.sm.gpu_fail, (unsigned long long)N48S.sm.stale, (unsigned long long)N48S.sm.superseded, (unsigned long long)atomic_load(&N48S.multi), n48df_inflight_count(&N48S.sm), N48S.ndisp,
           atomic_load(&N48H.on) ? "ON" : "off", atomic_load(&N48H.ms), (unsigned long long)N48H.held, (unsigned long long)N48H.held_sup, (unsigned long long)N48H.held_pres, (double)N48H.hold_ns / 1e6, N48H.held ? (double)N48H.hold_ns / 1e6 / (double)N48H.held : 0.0, (unsigned long long)atomic_load(&n48s_imgcopies));
}
static void n48s_crc_summary(void);
// native #12 P1: write-class summary of the last 10 s (interval = cumulative minus the previous snapshot), plus the cumulative nonfinal_skipped. Called with the mutex held.
static void n48s_class_summary_locked(void) {
    static uint64_t pc[N48DF_NCLS], pn[N48DF_NCLS];
    char l[512]; size_t o = 0; uint64_t tn = 0;
    for (int i = 0; i < N48DF_NCLS; i++) { o += (size_t)snprintf(l + o, sizeof l - o, " %s %llu(skipped %llu)", n48df_cls_name[i], (unsigned long long)(N48S.sm.cls[i] - pc[i]), (unsigned long long)(N48S.sm.nonfinal[i] - pn[i])); pc[i] = N48S.sm.cls[i]; pn[i] = N48S.sm.nonfinal[i]; tn += N48S.sm.nonfinal[i]; }
    N48LOG("scanout: display writes by class (10 s):%s; nonfinal_skipped total %llu; nonscanout_skipped %llu; presentall %d", l, (unsigned long long)tn, (unsigned long long)N48S.sm.nonscan_total, N48S.sm.presentall);
    for (int i = 0; i < N48DF_MAX_SURF; i++) if (N48S.sm.nonscan_skip[i]) N48LOG("scanout: nonscanout_skipped sid %u: %llu", N48S.sm.nonscan_sid[i], (unsigned long long)N48S.sm.nonscan_skip[i]);
}
// native #12 P1/P2 + D1: called from -n48Finish for the command buffer's chosen display write. Counts its class and its extents, logs the first 20 with the pipeline names and the
// first 30 extent samples, and returns whether it may take a slot.
BOOL n48s_disp_account(uint32_t mask, uint32_t sid, const char *fns, uint64_t cbno, const n48df_wr_t *wr, int *pinst, int *ptent, uint32_t *pgen) {
    const int hdr_ = n48s_hdr_wanted();   // Read before the lock
    const int fr235 = n48s_finalrule235();   // The same rule in SDR
    pthread_mutex_lock(&N48S.mu);
    if (pgen) *pgen = N48XG.gen;   // The table generation this frame's size gate is judged under (n48s_plan refuses the slot if it moved)
    int pi = N48X_PLAN_DP, tent = 0;
    if (N48S.m6.latch) {   // bundle 11: a surface the kernel maps to another display (or saw on two pipes) takes no slot and is never copied; an unknown one is let through TENTATIVELY (the completion path decides)
        // bundle 13: a surface the table maps to the monitor B plans INSTANCE 2 (when enabled and not OFF); an UNKNOWN one only ever goes tentatively to instance 0, NEVER to instance 2
        const uint32_t xon = n48x_onmask_locked();
        pi = n48x_plan_inst(&N48S.m6, sid, xon, &tent);
        if (pi == N48X_PLAN_DP || pi == N48X_PLAN_MONA || pi == N48X_PLAN_MONB) {
            // bundle 15 / 17 (R-B1): THE SIZE GATE. A surface planned for an instance (a TENTATIVE DP plan included) whose size is not that instance's geometry takes no slot (the copy rectangle and the slot are the descriptor's).
            uint32_t gw = 0, gh = 0, gb = 0; int have = 0;
            for (unsigned k = 0; k < 64u; k++) if (N48S.sg[k].sid == sid && sid != 0u) { gw = N48S.sg[k].w; gh = N48S.sg[k].h; gb = N48S.sg[k].bpr; have = 1; break; }
            if (!have || !n48x_plan_geom_ok_s(N48S.scaleOn, pi, gw, gh, gb, N48S.pw, N48S.ph, N48S.pitch)) { N48XI(pi).xs.inst_geom_mismatch++; pthread_mutex_unlock(&N48S.mu); return NO; }
            if (pi == N48X_PLAN_DP && gw != N48S.pw) wr = NULL;   // A scaled frame's draw rectangles are in the drawing size, not the plane's: no damage accounting (it is always a full copy)
            if (pi != N48X_PLAN_DP && n48x_desc((uint32_t)pi) && gw != n48x_desc((uint32_t)pi)->w) wr = NULL;   // The same for a scaled frame of an HDMI-class instance
            if (pi != N48X_PLAN_DP) N48XI(pi).plan_count++;
        } else { const int gv = n48m6_gate(&N48S.m6, sid);   // counts (gate_ok / gate_tentative / gate_skip / gate_ambig); the verdict is pi's
               (void)gv; }
        if (pi == N48X_PLAN_SKIP) { pthread_mutex_unlock(&N48S.mu); return NO; }
        if (tent) N48XI(0).xs.tentative_frames++;
    }
    if (pinst) *pinst = pi;
    if (ptent) *ptent = tent;
    const int apx = n48x_desc((uint32_t)pi) != NULL;
    n48df_t *const am = apx ? &N48XI(pi).sm : &N48S.sm;   // the machine of the planned instance accounts the frame (an HDMI machine is a full-copy machine)
    if (apx) am->presentall = N48S.sm.presentall;
    // (HDR) in HDR mode every picture for the main monitor comes out of CoreDisplay's final pass (the PQ encoding); the composite
    // before it goes into a WORKING display surface. The kernel's surface table and the old flags know surfaces by IOSurface id only, and
    // the ids are reused when the surfaces are made again at the HDR switch: a working surface with the id of a former scanout surface was
    // presented (un-encoded picture between the encoded ones = the brightness pumping). So in HDR mode a composite presents only into a
    // surface a final pass has targeted SINCE HDR came on (and since that id was last identified, n48s_classify); the table says nothing.
    int known_ = N48S.m6.latch && !tent;
    if (!apx && (hdr_ || fr235)) {
        if (hdr_ && !N48S.hdrWas) { N48S.hdrWas = 1; am->nscan = 0; N48LOG("scanout: HDR mode ON: composite frames now present only into surfaces a final pass has targeted since (the scanout flags start empty)"); }
        if (!hdr_ && N48S.hdrWas) { N48S.hdrWas = 0; N48LOG("scanout: HDR mode OFF: the final-pass rule stays on (Metal 235)"); }
        { static int told235; if (!hdr_ && !told235) { told235 = 1; N48LOG("Metal 235: SDR composite frames present only into surfaces a final pass has targeted (kill file /private/tmp/n48m-nofinalrule235)"); } }
        if ((mask & N48DF_W_DRAW_FINAL) && sid && !n48df_is_scan(am, sid) && am->nscan >= N48DF_MAX_SURF) { memmove(&am->scan_id[0], &am->scan_id[1], sizeof am->scan_id[0] * (N48DF_MAX_SURF - 1)); am->nscan = N48DF_MAX_SURF - 1; }   // the oldest id leaves: the table never refuses a final target
        known_ = 0;
    } else if (!apx && N48S.hdrWas) { N48S.hdrWas = 0; N48LOG("scanout: HDR mode OFF: the kernel's surface table decides again"); }
    int nf0 = am->nflag_log, ok = n48df_account_sid(am, mask, sid, known_), c = n48df_class(mask);   // bundle 20 (F1): latch on + planned NON-tentatively = the kernel's table maps the surface to this pipe: a scanout surface (no table entry needed)
    if (am->nflag_log > nf0) N48LOG("scanout: scanout-surface flag set #%d: surface %u (a final-GPUPass draw targeted it)", am->nflag_log, sid);
    uint32_t W = N48S.pw, H = N48S.ph;
    if (wr && !apx) n48df_dmg_account(&N48S.sm, c, wr, W, H);
    static int logged; 
    if (logged < 20) { logged++; N48LOG("scanout: display write #%d: cb %llu surface %u class %s mask 0x%x -> %s; pipelines (vertex/fragment): %s", logged, (unsigned long long)cbno, sid, n48df_cls_name[c], mask, ok ? (c == N48DF_C_FINAL ? "FINAL: copy+present" : "scanout composite/presentall: copy+present") : "NON-FINAL: no copy, no present", fns && fns[0] ? fns : "(none)"); atomic_store(&n48_dw_logged, logged); }
    static int dlog;
    if (wr && dlog < 30 && W && H) {
        dlog++; n48df_rect_t ra, rp; int ka = n48df_dmg_resolve(&wr->all, W, H, &ra), kp = n48df_dmg_resolve(&wr->pres, W, H, &rp);
        static const char *kn[3] = { "none", "FULL", "partial" };
        N48LOG("scanout: DIRTY #%d: cb %llu surface %u class %s: all draws %u (full %u, partial %u) -> %s [%d,%d)-[%d,%d) (%lld px = %.1f%%)%s; presentable -> %s [%d,%d)-[%d,%d); first draw viewport %.0f,%.0f %.0fx%.0f scissor %lld,%lld %lldx%lld; sampled source: %s%s id %u %ux%u",
            dlog, (unsigned long long)cbno, sid, n48df_cls_name[c], wr->all.draws, wr->all.full_draws, wr->all.part_draws, kn[ka], ra.x0, ra.y0, ra.x1, ra.y1, (long long)n48df_rect_area(ra), 100.0 * (double)n48df_rect_area(ra) / ((double)W * H),
            wr->all.full ? " (a clear/blit/compute wrote the whole surface)" : "", kn[kp], rp.x0, rp.y0, rp.x1, rp.y1, wr->vp[0], wr->vp[1], wr->vp[2], wr->vp[3], (long long)wr->sc[0], (long long)wr->sc[1], (long long)wr->sc[2], (long long)wr->sc[3],
            wr->src_kind == 0 ? "none" : wr->src_kind == 1 ? "other IOSurface (not a display surface)" : wr->src_kind == 2 ? "ANOTHER display surface" : "THE TARGET ITSELF", "", wr->src_sid, wr->src_w, wr->src_h);
    }
    pthread_mutex_unlock(&N48S.mu);
    return ok != 0;
}
// D1 summary of the last 10 s: per class the cb extent kinds, plus the GPUPass source-texture kinds and the D2 counters. Mutex held.
static void n48s_dirty_summary_locked(void) {
    static uint64_t pk[N48DF_NCLS][3], pa[N48DF_NCLS], pdf[N48DF_NCLS], pdp[N48DF_NCLS], ps[4], ppc[N48DF_NCLS];
    char l[900]; size_t o = 0; double scr = (double)N48S.pw * N48S.ph;
    for (int i = 0; i < N48DF_NCLS; i++) {
        uint64_t n0 = N48S.sm.dk[i][0] - pk[i][0], n1 = N48S.sm.dk[i][1] - pk[i][1], n2 = N48S.sm.dk[i][2] - pk[i][2], ar = N48S.sm.dk_area[i] - pa[i];
        uint64_t df = N48S.sm.dd_full[i] - pdf[i], dp = N48S.sm.dd_part[i] - pdp[i], pr = N48S.sm.pres_cls[i] - ppc[i];
        if (n0 + n1 + n2 + pr) o += (size_t)snprintf(l + o, sizeof l - o, " [%s: cbs full %llu partial %llu none %llu, avg partial area %.1f%%, draws full %llu partial %llu, presented %llu]", n48df_cls_name[i], (unsigned long long)n1, (unsigned long long)n2, (unsigned long long)n0,
            n2 && scr > 0 ? 100.0 * (double)ar / (double)n2 / scr : 0.0, (unsigned long long)df, (unsigned long long)dp, (unsigned long long)pr);
        for (int k = 0; k < 3; k++) pk[i][k] = N48S.sm.dk[i][k];
        pa[i] = N48S.sm.dk_area[i]; pdf[i] = N48S.sm.dd_full[i]; pdp[i] = N48S.sm.dd_part[i]; ppc[i] = N48S.sm.pres_cls[i];
    }
    N48LOG("scanout: display extents (10 s):%s; GPUPass samples: none %llu other-IOSurface %llu another-display-surface %llu the-target-itself %llu", o ? l : " (no display writes)",
        (unsigned long long)(N48S.sm.srck[0] - ps[0]), (unsigned long long)(N48S.sm.srck[1] - ps[1]), (unsigned long long)(N48S.sm.srck[2] - ps[2]), (unsigned long long)(N48S.sm.srck[3] - ps[3]));
    for (int k = 0; k < 4; k++) ps[k] = N48S.sm.srck[k];
    if (N48S.sm.damage || N48S.sm.dm_part || N48S.sm.dm_full || N48S.sm.dm_carry)
        N48LOG("scanout: damage mode %s: partial frames %llu (empty rect %llu) full-copy frames %llu chain restarts %llu carried drops %llu poisoned %llu; region copies %llu, surface rows copied %llu px; chain head slot %d",
            N48S.sm.damage ? "ON" : "off", (unsigned long long)N48S.sm.dm_part, (unsigned long long)N48S.sm.dm_empty, (unsigned long long)N48S.sm.dm_full, (unsigned long long)N48S.sm.dm_restart, (unsigned long long)N48S.sm.dm_carry,
            (unsigned long long)N48S.sm.chain_invalid, (unsigned long long)N48S.sm.dm_regions, (unsigned long long)N48S.sm.dm_copy_px, N48S.sm.head);
}
// bundle 20 (F4): per HDMI instance, every 10 s: the write classes (interval) with the non-final skips, the table occupancy (scan flags of 8, nonscan entries of 8, slots carrying a supersede mark of 3) and the cumulative
// scan_full_refused / surf_untracked. A refused composite write is "skipped" under render-composite; occupancy 8/8 with scan_full_refused rising is the pre-bundle-20 saturation. Mutex held.
static void n48x_rubber_summary_locked(int xi) {
    static uint64_t pc[3][N48DF_NCLS], pn[3][N48DF_NCLS];
    n48xi_t *const X = &N48XI(xi); char l[512]; size_t o = 0;
    for (int i = 0; i < N48DF_NCLS; i++) {
        uint64_t c = X->sm.cls[i] - pc[xi][i], n = X->sm.nonfinal[i] - pn[xi][i]; pc[xi][i] = X->sm.cls[i]; pn[xi][i] = X->sm.nonfinal[i];
        if (c || n) o += (size_t)snprintf(l + o, sizeof l - o, " %s %llu(skipped %llu)", n48df_cls_name[i], (unsigned long long)c, (unsigned long long)n);
    }
    N48LOG("scanout (instance %d, %s): display writes by class (10 s):%s; tables: scan flags %d/%d nonscan %d/%d superseded-marked slots %d/%d; scan_full_refused %llu surf_untracked %llu",
           xi, n48x_desc((uint32_t)xi)->name, o ? l : " (none)", X->sm.nscan, N48DF_MAX_SURF, n48df_nonscan_used(&X->sm), N48DF_MAX_SURF, n48df_marked_count(&X->sm), N48DF_MAX_SLOTS,
           (unsigned long long)X->sm.scan_full_refused, (unsigned long long)X->sm.surf_untracked);
}
// bundle 13 (review R3, bundle half): a TENTATIVE frame (unknown surface, planned to instance 0) whose completion says the surface is the MONB's was dropped; its damage must not be lost. The surface was noted
// (n48x_recopy_note); here, at the next 1 s keep-alive tick, the surface's CURRENT content (the IOSurface memory: the bundle writes every GPU frame back into it before the completion) is copied to a free slot of THAT instance and presented
// through its own machine. N48S.mu is held on entry and on return, DROPPED around the copy. A present of the instance that completes first repaints the whole surface and cancels it (complete_run). Counted; never blocks.
static void n48x_recopy_locked(int inst) {
    n48xi_t *const X = &N48XI(inst); const n48x_desc_t *const d = n48x_desc((uint32_t)inst);
    n48x_stats_t *const x = &X->xs;
    const uint32_t sid = x->recopy_sid;
    if (X->sm.state != N48DF_ACTIVE || !n48x_status_locked(inst, &X->st)) { n48x_recopy_done(x, 0); return; }
    uint32_t fl[N48DF_MAX_SLOTS];
    for (int i = 0; i < N48DF_MAX_SLOTS; i++) fl[i] = X->st.slot[X->sid[i] - d->tag].flags;
    const int slot = n48df_pick(&X->sm, fl);
    if (slot < 0) return;                                  // no free slot this tick: still pending, the next tick tries again
    const uint64_t seq = x->recopy_seq;                    // bundle 20 (F3): the NOTED frame's own sequence, not a fresh (newest) one: if any later frame of this display was presented since, this one is stale and is not shown (no backward jump)
    pthread_mutex_unlock(&N48S.mu);
    int ok = 0, shown = 0;
    IOSurfaceRef ios = sid ? IOSurfaceLookup(sid) : NULL;
    if (ios && IOSurfaceGetWidth(ios) == d->w && IOSurfaceGetHeight(ios) == d->h && IOSurfaceGetBytesPerRow(ios) == d->pitch_bytes && IOSurfaceLock(ios, kIOSurfaceLockReadOnly, NULL) == kIOReturnSuccess) {   // the INSTANCE'S geometry
        void *dst = NULL;
        if (vkMapMemory(N48R.dev, X->mem[slot], 0, VK_WHOLE_SIZE, 0, &dst) == VK_SUCCESS && dst) { memcpy(dst, IOSurfaceGetBaseAddress(ios), (size_t)n48x_frame_bytes(d)); vkUnmapMemory(N48R.dev, X->mem[slot]); ok = 1; }
        IOSurfaceUnlock(ios, kIOSurfaceLockReadOnly, NULL);
    }
    if (ios) CFRelease(ios);
    pthread_mutex_lock(&N48S.mu);
    if (ok && n48df_complete_seq(&X->sm, slot, 0, seq)) {
        uint64_t o[3] = { 0, 0, 0 };
        const int rc = n48x_k_present(inst, X->sid[slot], o);
        if (rc == 0) { X->presents_seen++; shown = 1; }
        if (rc == -ENOENT && n48x_revoked_now_locked(inst)) n48x_revoke_finish_locked(inst);
        else if (n48x_present_result(inst, &X->sm, rc)) { N48LOG("scanout (instance %d): FAIL CLOSED / OFF (scanout-error): re-copy present rc %d", inst, rc); n48x_do_release_locked(inst); }
    } else (void)n48df_complete_seq(&X->sm, slot, 1, seq);      // not copied (or stale): the slot is released without a present
    n48x_recopy_done(x, ok);
    N48LOG("scanout (instance %d, %s): re-copy of IOSurface %u (a tentative DP-planned frame turned out to be this display's): %s", inst, d->name, sid, shown ? "presented" : ok ? "copied but NOT shown (stale: a newer frame of this display was presented since)" : "FAILED (the next present of this display repaints the whole surface)");
}
static void n48s_tick(void) {   // 1 s keep-alive (a status call counts as activity: no 5 s idle restore); counters every 10 s
    (void)n48s_crc_on();   // keeps the 2 s file poll alive on an idle screen
    {   // P3 present hold switch (1 s tick): absent = off; present = on, H from the content (decimal 1..8 ms, else 3); a log line on every change
        int on = 0, ms = N48DF_HOLD_DEFAULT_MS; int fd = open(N48_HOLD_FILE, O_RDONLY);
        if (fd >= 0) { char b[32]; ssize_t n = read(fd, b, sizeof b); close(fd); on = 1; ms = n48df_hold_parse(b, n > 0 ? (int)n : 0); }
        int pon = atomic_load(&N48H.on), pms = atomic_load(&N48H.ms);
        if (on != pon || (on && ms != pms)) {
            if (on) atomic_store(&N48H.ms, ms);
            atomic_store(&N48H.on, on);
            N48LOG("scanout: present hold %s (" N48_HOLD_FILE " %s)%s%d%s", on ? "ENABLED" : "DISABLED", on ? "exists" : "removed", on ? ": a display present waits until its commit + " : "", on ? ms : 0, on ? " ms so a later command buffer for the same surface supersedes it" : "");
        }
    }
    pthread_mutex_lock(&N48S.mu);
    { struct stat sb; int pa = stat(N48_PRESENTALL_FILE, &sb) == 0; if (pa != N48S.sm.presentall) { N48S.sm.presentall = pa; N48LOG("scanout: final-pass rule %s (" N48_PRESENTALL_FILE " %s)", pa ? "DISABLED: every display write is copied and presented" : "ENABLED: only GPUPass frames are presented", pa ? "exists" : "removed"); } }
    { struct stat sb; int dm = stat(N48_DAMAGE_FILE, &sb) == 0; if (dm != N48S.sm.damage) { N48S.sm.damage = dm; N48S.sm.head = -1; N48LOG("scanout: partial-update emulation %s (" N48_DAMAGE_FILE " %s)", dm ? "ENABLED: SkyLight composite passes count as frames; each frame = previous frame + its dirty rectangle" : "DISABLED: full-surface copies", dm ? "exists" : "removed"); } }
    if (N48S.sm.state == N48DF_ACTIVE && n48s_status_locked(&N48S.st)) {
        uint64_t now = n48_now();
        if (now - N48S.tLog >= 10ull * 1000000000ull) { N48S.tLog = now; n48s_log_counters_locked(&N48S.st); n48pe_log_locked(); n48s_class_summary_locked(); n48s_dirty_summary_locked(); n48s_crc_summary();
            for (int xi = 1; xi <= 2; xi++) { n48xi_t *const X = &N48XI(xi); if (X->sm.state != N48DF_ACTIVE) continue;
                N48LOG("scanout (instance %d, %s): counters: presents %llu (kernel presents %llu latched %llu replaced %llu refused %llu watchdog_restores %llu) drops %llu gpu_fail %llu stale_skipped %llu superseded %llu; planned %llu inst_mismatch %llu inst_geom_mismatch %llu stale_retry %llu stale_drop %llu tentative %llu re-copy noted %llu done %llu failed %llu; status calls %llu (keep-alive %llu); table gen %u (cached %u, refused out-of-order %llu)", xi, n48x_descs[xi].name,
                (unsigned long long)X->sm.presents, (unsigned long long)X->st.presents, (unsigned long long)X->st.latched, (unsigned long long)X->st.replaced, (unsigned long long)X->st.refused, (unsigned long long)X->st.watchdog_restores,
                (unsigned long long)X->sm.drops, (unsigned long long)X->sm.gpu_fail, (unsigned long long)X->sm.stale, (unsigned long long)X->sm.superseded, (unsigned long long)X->plan_count, (unsigned long long)X->xs.inst_mismatch, (unsigned long long)X->xs.inst_geom_mismatch, (unsigned long long)X->xs.stale_retry, (unsigned long long)X->xs.stale_drop,
                (unsigned long long)X->xs.tentative_frames, (unsigned long long)X->xs.recopy_noted, (unsigned long long)X->xs.recopy_done, (unsigned long long)X->xs.recopy_fail, (unsigned long long)X->xs.status_calls, (unsigned long long)X->xs.keepalive_calls, X->gen, N48S.m6.gen, (unsigned long long)N48S.m6.store_refused);
                n48x_rubber_summary_locked(xi); } }
    }
    for (int xi = 1; xi <= 2; xi++) {   // bundle 13/15: each HDMI instance's 1 s duties (n48x_tick_plan, host-tested). The KEEP-ALIVE comes first: a display pipe idles when nothing changes (queue 292), so a STATIC display is a static plane, and the kernel's 5 s
        // idle watchdog would put it back on the bars unless a call counts as activity - Status is that call, once per ACTIVE instance. Then the kill file (this instance's own), a table refresh when the kernel has published a newer table than the cache, and a pending re-copy.
        n48xi_t *const X = &N48XI(xi); const n48x_desc_t *const d = n48x_desc((uint32_t)xi);
        if (X->revoke_pending) n48x_revoke_finish_locked(xi);      // The slots are freed once no copy is in flight
        struct stat kb; const int kill = stat(d->killfile, &kb) == 0;
        if (kill && X->enabled) { X->enabled = 0; X->xs.killed++; N48LOG("scanout (instance %d, %s): kill switch %s exists: this instance %s and stays OFF for this process", xi, d->name, d->killfile, X->sm.state == N48DF_ACTIVE ? "is being released (the kernel puts A back)" : "is disabled");
            if (X->sm.state == N48DF_ACTIVE) n48x_off_locked(xi, N48DF_R_KILL, "kill switch file present"); }
        n48x_tick_t tk = { .x_active = X->sm.state == N48DF_ACTIVE, .killfile = 0, .status_gen_known = X->gen_known, .status_gen = X->gen, .recopy_pending = X->xs.recopy_pending };
        uint32_t act = n48x_tick_plan(&tk, &N48S.m6);
        if (act & N48X_T_STATUS) {
            X->xs.keepalive_calls++;
            (void)n48x_status_locked(xi, &X->st);
            tk.x_active = X->sm.state == N48DF_ACTIVE; tk.status_gen = X->gen; tk.status_gen_known = X->gen_known;
            act = n48x_tick_plan(&tk, &N48S.m6);
            if (act & N48X_T_REFRESH) n48s_m6_refresh_async();
            if (act & N48X_T_RECOPY) n48x_recopy_locked(xi);
        }
    }
    n48s_busy_trace_summary_locked(0);
    pthread_mutex_unlock(&N48S.mu);
}
static void n48s_atexit(void) {   // best effort; N48N close restores the console FIRST anyway
    if (pthread_mutex_trylock(&N48S.mu)) return;
    if (N48S.sm.acquired && !N48S.sm.released) { N48S.sm.released = 1; n48s_do_release_locked(); }
    pthread_mutex_unlock(&N48S.mu);
}
static void n48s_free_slots(void) {
    for (int i = 0; i < N48DF_MAX_SLOTS; i++) {
        if (N48S.buf[i]) { vkDestroyBuffer(N48R.dev, N48S.buf[i], NULL); N48S.buf[i] = VK_NULL_HANDLE; }
        if (N48S.mem[i]) { vkFreeMemory(N48R.dev, N48S.mem[i], NULL); N48S.mem[i] = VK_NULL_HANDLE; }
        N48S.map[i] = NULL;
    }
}
// Lazy acquire at the first write of a display surface: acquire the plane, 3 slots in visible VRAM, register them. Mutex held.
static BOOL n48s_acquire_locked(void) {
    if (N48S.sm.state != N48DF_UNBOUND) return N48S.sm.state == N48DF_ACTIVE;
    uint64_t cmc = 0, fc = 0;
    int rc = N48S.fa(N48R.dev, &cmc, &fc);
    if (rc) { char m[64]; snprintf(m, sizeof m, "scanout_acquire rc %d", rc); n48s_off_locked(N48DF_R_ERROR, m); return NO; }
    atomic_store(&n48s_fmt_fail, 0); for (unsigned k_ = 0; k_ < N48N_SCAN_MAX_SLOTS; k_++) atomic_store(&n48s_kfmt[k_], 0);   // A new acquisition: the kernel's notes start at ARGB8888
    n48df_mark_acquired(&N48S.sm);
    int i = 0; char why[160] = "";
    for (; i < N48DF_MAX_SLOTS; i++) {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = N48S.slotBytes, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        VkResult r = vkCreateBuffer(N48R.dev, &bc, NULL, &N48S.buf[i]);
        if (r != VK_SUCCESS) { N48S.buf[i] = VK_NULL_HANDLE; snprintf(why, sizeof why, "slot %d vkCreateBuffer = %d", i, r); break; }
        VkMemoryRequirements mr; vkGetBufferMemoryRequirements(N48R.dev, N48S.buf[i], &mr);
        int mt = n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (mt < 0) { snprintf(why, sizeof why, "slot %d: no visible-VRAM type in the buffer's bits 0x%x", i, mr.memoryTypeBits); break; }
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = (mr.size + 65535) & ~(VkDeviceSize)65535, .memoryTypeIndex = (uint32_t)mt };
        r = vkAllocateMemory(N48R.dev, &ma, NULL, &N48S.mem[i]);
        if (r != VK_SUCCESS) { N48S.mem[i] = VK_NULL_HANDLE; snprintf(why, sizeof why, "slot %d vkAllocateMemory(%llu B, type %d) = %d (visible pool full?)", i, (unsigned long long)ma.allocationSize, mt, r); break; }
        r = vkBindBufferMemory(N48R.dev, N48S.buf[i], N48S.mem[i], 0);
        if (r != VK_SUCCESS) { snprintf(why, sizeof why, "slot %d vkBindBufferMemory = %d", i, r); break; }
        uint64_t mc = 0; uint32_t sl = 0;
        rc = N48S.fg(N48R.dev, N48S.mem[i], 0, N48S.pitch, N48S.pw, N48S.ph, &sl, &mc);
        if (rc) { snprintf(why, sizeof why, "slot %d scanout_register rc %d", i, rc); break; }
        if (sl >= N48N_SCAN_MAX_SLOTS) { snprintf(why, sizeof why, "slot %d: kernel slot id %u out of range", i, sl); break; }
        N48S.sid[i] = sl;
        N48LOG("scanout: slot %d: memory type %d, %llu B (buffer req %llu align %llu), kernel slot id %u, MC 0x%llx (64 KiB aligned: %d)", i, mt, (unsigned long long)ma.allocationSize,
               (unsigned long long)mr.size, (unsigned long long)mr.alignment, sl, (unsigned long long)mc, (mc & 0xFFFF) == 0);
    }
    if (i < N48DF_MAX_SLOTS) { n48s_off_locked(N48DF_R_ALLOC, why); n48s_free_slots(); return NO; }   // released first: nothing was submitted, so freeing is safe
    n48df_activate(&N48S.sm, N48DF_MAX_SLOTS);
    n48s_dp_attach_locked();
    N48S.tLog = n48_now();
    dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), NSEC_PER_SEC, NSEC_PER_SEC / 10);
    dispatch_source_set_event_handler(t, ^{ n48s_tick(); });
    N48S.timer = t; dispatch_resume(t);
    n48s_dp_control_start_locked();
    if (!N48S.exitSet) { N48S.exitSet = 1; atexit(n48s_atexit); }
    N48LOG("scanout ACQUIRED, %d slots (console MC 0x%llx, frame count %llu, %ux%u pitch %u)", N48DF_MAX_SLOTS, (unsigned long long)cmc, (unsigned long long)fc, N48S.pw, N48S.ph, N48S.pitch);
    return YES;
}
// bundle 13/15: Status of HDMI instance `inst` (the keep-alive: a call counts as activity for the kernel's 5 s idle watchdog). N48S.mu held. Stores the table generation (what the cached table is compared with).
static BOOL n48x_status_locked(int inst, struct n48n_scan_status *st) {
    n48xi_t *const X = &N48XI(inst);
    uint64_t so[4] = { 0, 0, 0, 0 };
    const int rc = n48x_k_status(inst, st, so);
    X->xs.status_calls++;
    if (n48mb_defer(&X->mode_busy, inst, X->sm.state == N48DF_ACTIVE, rc, n48_now())) {
        N48LOGR("scanout (instance %d): mode lease busy; keep buffers, defer frame", inst);
        return NO; // no fresh status: do not plan from stale slot flags
    }
    if (rc) { char m[64]; snprintf(m, sizeof m, "scanout status (instance %d) rc %d", inst, rc); n48x_off_locked(inst, N48DF_R_ERROR, m); return NO; }
    X->gen = (uint32_t)so[0]; X->gen_known = 1;
    if (X->revoke_pending) return NO;                                                                       // Being taken back: nothing is planned
    if (!st->acquired && (st->flags & N48N_SCANST_REVOKED)) { n48x_revoke_begin_locked(inst, "status"); return NO; }   // A size change, not a lost plane
    if (!st->acquired || (st->flags & (N48N_SCANST_RESTORING | N48N_SCANST_STORM))) {
        char m[120]; snprintf(m, sizeof m, "the kernel ended instance %d's acquisition (acquired %u flags 0x%x watchdog_restores %llu)", inst, st->acquired, st->flags, (unsigned long long)st->watchdog_restores);
        n48x_off_locked(inst, N48DF_R_PLANELOST, m); return NO; }
    return YES;
}
static void n48x_free_slots(int inst) {
    n48xi_t *const X = &N48XI(inst);
    for (int i = 0; i < N48DF_MAX_SLOTS; i++) {
        if (X->buf[i]) { vkDestroyBuffer(N48R.dev, X->buf[i], NULL); X->buf[i] = VK_NULL_HANDLE; }
        if (X->mem[i]) { vkFreeMemory(N48R.dev, X->mem[i], NULL); X->mem[i] = VK_NULL_HANDLE; }
    }
}
// (resolution change) the kernel released instance `inst` because its plane changes size; its Present answers -ENOENT and its Status carries
// N48N_SCANST_REVOKED. N48S.mu held. Nothing more is planned for the instance; the slots are freed only when no copy into them is in flight (the GPU may still be
// writing them), then the machine is UNBOUND and the next frame of the display re-reads the geometry and acquires again.
static void n48x_revoke_begin_locked(int inst, const char *why) {
    n48xi_t *const X = &N48XI(inst);
    if (X->revoke_pending || X->sm.state == N48DF_UNBOUND) return;
    X->revoke_pending = 1; X->revokes++;
    if (X->sm.state == N48DF_ACTIVE) X->sm.state = N48DF_OFF;            // planned no more (no release: the kernel has already restored A)
    N48LOG("scanout (instance %d, %s): TAKEN BACK by the kernel for a size change (%s); %d slot copy(ies) in flight; revoke #%llu", inst, n48x_desc((uint32_t)inst)->name, why,
           n48df_inflight_count(&X->sm), (unsigned long long)X->revokes);
    n48x_revoke_finish_locked(inst);
}
static void n48x_revoke_finish_locked(int inst) {
    n48xi_t *const X = &N48XI(inst);
    if (!X->revoke_pending || n48df_inflight_count(&X->sm) != 0) return;
    n48x_free_slots(inst);
    for (int i = 0; i < N48DF_MAX_SLOTS; i++) X->sid[i] = 0;
    const int pa = X->sm.presentall;
    n48df_init(&X->sm, 0); X->sm.presentall = pa;
    X->revoke_pending = 0; X->retry_ns = n48_now() + 200ull * 1000000ull;
    const uint32_t ch = n48x_geom_refresh_locked(1u << inst, "after a size change");
    if (!(ch & (1u << inst))) { N48XG.pendUntilNs = n48x_geom_pend_next(N48XG.pendUntilNs, 1, 0, n48_now()); N48XG.pendStarts++; }      // The kernel's table follows the revoke: re-read at the next unknown surface, not half a second later
    N48LOG("scanout (instance %d): slots freed after the size change; UNBOUND again (geometry %s, now %ux%u pitch %u B); the next frame acquires", inst, (ch & (1u << inst)) ? "changed" : "not changed yet: the table is read again at the next surface of no known display size (Metal 249)",
           n48x_descs[inst].w, n48x_descs[inst].h, n48x_descs[inst].pitch_bytes);
}
// A Present answered -ENOENT: is it the kernel's revoke? (one Status call; N48S.mu held)
static int n48x_revoked_now_locked(int inst) {
    struct n48n_scan_status st; uint64_t so[4] = { 0, 0, 0, 0 };
    if (n48x_k_status(inst, &st, so) != 0) return 0;
    if (st.acquired || !(st.flags & N48N_SCANST_REVOKED)) return 0;
    n48x_revoke_begin_locked(inst, "present");
    return 1;
}
static int n48x_op_pool(void *c) {
    const n48x_acq_t *a = c; n48xi_t *const X = &N48XI(a->inst); const n48x_desc_t *const d = n48x_desc((uint32_t)a->inst);
    const n48x_pool_t pool = { .free_bytes = a->ao[3], .slot_bytes = d->slot_bytes, .slots = N48DF_MAX_SLOTS, .margin_bytes = N48X_MARGIN_BYTES };   // the kernel's FREE visible-VRAM figure (out[3]) - NOT RADV's heap size (review S4)
    const int pv = n48x_pool_verdict(&pool);
    if (pv != N48X_POOL_OK) { N48LOG("scanout (instance %d, %s): the free visible VRAM (%llu MiB, the kernel's figure) does not cover this display's %u slots + the %llu MiB margin (need %llu MiB: verdict %d)", a->inst, d->name, (unsigned long long)(pool.free_bytes >> 20), N48DF_MAX_SLOTS, (unsigned long long)(N48X_MARGIN_BYTES >> 20), (unsigned long long)(n48x_pool_need(&pool) >> 20), pv); X->xs.alloc_fail++; }
    else N48LOG("scanout (instance %d, %s): free visible VRAM %llu MiB covers this display's %u slots + margin (need %llu MiB)", a->inst, d->name, (unsigned long long)(pool.free_bytes >> 20), N48DF_MAX_SLOTS, (unsigned long long)(n48x_pool_need(&pool) >> 20));
    return pv;
}
static int n48x_op_acquire(void *c) { n48x_acq_t *a = c; n48xi_t *const X = &N48XI(a->inst); const int rc = n48x_k_acquire(a->inst, a->ao, &a->nout); a->rc = rc; if (rc) { N48LOG("scanout (instance %d): SCANX_ACQUIRE rc %d", a->inst, rc); X->xs.acquire_fail++; } else { X->gen = (uint32_t)a->ao[2]; X->gen_known = 1; } return rc; }
static int n48x_op_geom(void *c) {
    const n48x_acq_t *a = c; const n48x_desc_t *const d = n48x_desc((uint32_t)a->inst);
    const int ok = n48x_acq_geom_ok(d, a->nout, a->ao[4]);
    if (!ok) N48LOG("scanout (instance %d, %s): the kernel's plane geometry word 0x%llx (%u output words) is NOT %ux%u pitch %u B: instance OFF", a->inst, d->name, (unsigned long long)a->ao[4], a->nout, d->w, d->h, d->pitch_bytes);
    return ok ? 0 : -1;
}
static void n48x_op_mark(void *c) { const n48x_acq_t *a = c; n48df_mark_acquired(&N48XI(a->inst).sm); }
static int n48x_op_alloc(void *c, int i) {
    n48x_acq_t *a = c; n48xi_t *const X = &N48XI(a->inst); const n48x_desc_t *const d = n48x_desc((uint32_t)a->inst);
    VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = d->slot_bytes, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    VkResult r = vkCreateBuffer(N48R.dev, &bc, NULL, &X->buf[i]);
    if (r != VK_SUCCESS) { X->buf[i] = VK_NULL_HANDLE; snprintf(a->why, sizeof a->why, "%s slot %d vkCreateBuffer = %d", d->name, i, r); X->xs.alloc_fail++; return -1; }
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(N48R.dev, X->buf[i], &mr);
    int mt = n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt < 0) { snprintf(a->why, sizeof a->why, "%s slot %d: no visible-VRAM type in the buffer's bits 0x%x", d->name, i, mr.memoryTypeBits); X->xs.alloc_fail++; return -1; }
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = (mr.size + 65535) & ~(VkDeviceSize)65535, .memoryTypeIndex = (uint32_t)mt };
    r = vkAllocateMemory(N48R.dev, &ma, NULL, &X->mem[i]);
    if (r != VK_SUCCESS) { X->mem[i] = VK_NULL_HANDLE; snprintf(a->why, sizeof a->why, "%s slot %d vkAllocateMemory(%llu B, type %d) = %d (visible pool full?)", d->name, i, (unsigned long long)ma.allocationSize, mt, r); X->xs.alloc_fail++; return -1; }
    r = vkBindBufferMemory(N48R.dev, X->buf[i], X->mem[i], 0);
    if (r != VK_SUCCESS) { snprintf(a->why, sizeof a->why, "%s slot %d vkBindBufferMemory = %d", d->name, i, r); X->xs.alloc_fail++; return -1; }
    return 0;
}
static int n48x_op_register(void *c, int i) {
    n48x_acq_t *a = c; n48xi_t *const X = &N48XI(a->inst); const n48x_desc_t *const d = n48x_desc((uint32_t)a->inst); uint64_t mc = 0; uint32_t sl = 0;
    const int rc = n48x_k_register(a->inst, X->mem[i], d->pitch_bytes, d->w, d->h, &sl, &mc);   // the registered rectangle is the INSTANCE'S
    if (rc) { snprintf(a->why, sizeof a->why, "%s slot %d SCANX_REGISTER rc %d", d->name, i, rc); X->xs.alloc_fail++; return -1; }
    if (!n48x_id_ok((uint32_t)a->inst, sl)) { snprintf(a->why, sizeof a->why, "%s slot %d: kernel slot id %#x is not a tagged instance-%d id", d->name, i, sl, a->inst); X->xs.alloc_fail++; return -1; }
    X->sid[i] = sl;
    N48LOG("scanout (instance %d, %s): slot %d: %llu B, kernel slot id %#x, MC 0x%llx (64 KiB aligned: %d)", a->inst, d->name, i, (unsigned long long)d->slot_bytes, sl, (unsigned long long)mc, (mc & 0xFFFF) == 0);
    return 0;
}
static void n48x_op_off(void *c, int reason, const char *why) {
    n48x_acq_t *a = c; n48xi_t *const X = &N48XI(a->inst);
    // The plane is still changing size: ask again shortly (no OFF). Metal 251: also when this process has not seen a revoke yet (the first acquire of a display can
    // fall into a size change just as well; nothing was taken, so asking again costs nothing), and the line is not written 5 times a second for ever.
    if (a->rc == -EBUSY && (X->revokes || n48x_missask251()) && X->sm.state == N48DF_UNBOUND && !X->sm.acquired) {
        X->retry_ns = n48_now() + 200ull * 1000000ull; X->revoke_busy++;
        if (X->revoke_busy <= 8u || !(X->revoke_busy & 63u)) N48LOG("scanout (instance %d): the kernel is still changing the plane's size (acquire busy #%llu): asked again in 200 ms", a->inst, (unsigned long long)X->revoke_busy);
        return; }
    // The Acquire succeeded, then a size change took the plane back before the slots were registered (the Register answers an error). Not a failure of the
    // display: nothing is kept (the runner frees the slots made so far), the machine is UNBOUND again and the next frame acquires against the new geometry.
    if (a->rc == 0 && X->sm.acquired && X->sm.state == N48DF_UNBOUND && n48x_missask251()) {
        struct n48n_scan_status st; uint64_t so[4] = { 0, 0, 0, 0 };
        if (n48x_k_status(a->inst, &st, so) == 0 && !st.acquired && (st.flags & N48N_SCANST_REVOKED)) {
            const int pa = X->sm.presentall;
            n48df_init(&X->sm, 0); X->sm.presentall = pa;
            X->retry_ns = n48_now() + 200ull * 1000000ull; X->revokes++;
            N48LOG("scanout (instance %d): a size change overtook the acquire (%s): nothing is kept, the next frame acquires again (Metal 251; revoke #%llu)", a->inst, a->why[0] ? a->why : why, (unsigned long long)X->revokes);
            return; }
    }
    n48x_off_locked(a->inst, reason, a->why[0] ? a->why : why); }
static void n48x_op_free(void *c) { const n48x_acq_t *a = c; n48x_free_slots(a->inst); }
static void n48x_op_activate(void *c) {
    n48x_acq_t *a = c; n48xi_t *const X = &N48XI(a->inst);
    n48df_activate(&X->sm, N48DF_MAX_SLOTS);
    X->sm.presentall = N48S.sm.presentall;
    N48LOG("scanout (instance %d, %s) ACQUIRED, %d slots (console A 0x%llx, frame count %llu, M6 table generation %u)", a->inst, n48x_desc((uint32_t)a->inst)->name, N48DF_MAX_SLOTS, (unsigned long long)a->ao[0], (unsigned long long)a->ao[1], X->gen);
}
static BOOL n48x_acquire_locked(int inst) {
    n48xi_t *const X = &N48XI(inst);
    if (X->sm.state != N48DF_UNBOUND) return X->sm.state == N48DF_ACTIVE;
    if (!X->enabled) { n48df_fail(&X->sm, N48DF_R_NOSYS); return NO; }
    if (X->retry_ns && n48_now() < X->retry_ns) return NO;      // Right after a size change (the kernel answers busy until the plane is final)
    if (N48S.sm.state == N48DF_UNBOUND) n48s_acquire_locked();
    if (N48S.sm.state != N48DF_ACTIVE) { n48x_off_locked(inst, N48DF_R_ERROR, "instance 0 (the DP) is not active: the kernel requires the session to hold it first"); return NO; }
    // The kernel's geometry for this instance, read once more right before the acquire (the instance was never acquired: its row may change). A change means the frame that asked was gated
    // against the old size: nothing is acquired for it (the instance stays UNBOUND and enabled; the next frame is gated against the new table).
    if (n48x_geom_refresh_locked(1u << inst, "before the acquire") & (1u << inst)) { N48LOG("scanout (instance %d): the instance geometry changed right before its acquire: this frame takes no slot", inst); return NO; }
    n48x_acq_t acq; memset(&acq, 0, sizeof acq); acq.inst = inst;
    const n48x_ops_t ops = { .ctx = &acq, .pool_verdict = n48x_op_pool, .k_acquire = n48x_op_acquire, .mark_acquired = n48x_op_mark, .geom_verdict = n48x_op_geom, .alloc_slot = n48x_op_alloc, .register_slot = n48x_op_register, .off = n48x_op_off, .free_slots = n48x_op_free, .activate = n48x_op_activate };
    return n48x_acquire_run(&ops) == 0;
}
int n48s_damage_on(void) { pthread_mutex_lock(&N48S.mu); int d = N48S.sm.damage; pthread_mutex_unlock(&N48S.mu); return d; }
// The DP private-copy path's EARLY slot plan and bounded PLAN WAIT (rules, reasons and the measured numbers: n48_early.h; host test tests/test-m125-early.c).
// OFF unless a switch file exists: N48PE_FILE_TRIAL (/private/tmp: gone at every boot, so a boot always starts on the old rule) or N48PE_FILE_KEEP (/private/var/tmp);
// content "L" or "L W" (level 0..2, wait 0..4 ms), looked at once a second at most, from the plan itself. Level 0 = the code path of Metal 124 exactly.
static pthread_cond_t n48pe_cv = PTHREAD_COND_INITIALIZER;   // broadcast under N48S.mu by the present queue after every completion: a slot may have been released
static struct { n48pe_mode_t m; uint64_t readAt; int waiters; n48pw_t w; uint64_t plans, refused; } N48PE;   // everything under N48S.mu
__thread uint64_t n48pe_tl_waited;                    // how long this thread's last n48s_plan waited (ns); the caller writes it to the cblog
static void n48pe_mode_locked(uint64_t now) {
    if (N48PE.readAt && now - N48PE.readAt < 1000000000ull) return;
    N48PE.readAt = now ? now : 1;
    n48pe_mode_t m = { 0, 0 }; const char *src = "none";
    static const char *const files[2] = { N48PE_FILE_TRIAL, N48PE_FILE_KEEP };
    for (int i = 0; i < 2; i++) {      // the trial file wins; a file that cannot be read or parsed is OFF
        int fd = open(files[i], O_RDONLY | O_CLOEXEC | O_NONBLOCK); if (fd < 0) continue;
        char b[16]; ssize_t n = read(fd, b, sizeof b); close(fd);
        m = n48pe_parse(b, n > 0 ? (int)n : 0); src = files[i]; break;
    }
    if (m.level != N48PE.m.level || m.wait_ms != N48PE.m.wait_ms) {
        N48PE.m = m;
        N48LOG("scanout: early slot plan level %d, plan wait %d ms (switch file: %s)%s", m.level, m.wait_ms, src, m.level ? "" : ": OFF, the kernel's slot flags decide as before Metal 125");
    }
}
// fl[] = the flags the slot plan may use, fk[] = the kernel's own (N48S.st, read just now). Returns the local index of the kernel's front slot (-1 none, -2 unknown / rule not applied).
// Only the private-copy path (the slots are staging buffers the display never scans) and only without the partial-update emulation; everything else keeps the kernel's flags.
static int n48pe_fill_locked(uint32_t fl[N48DF_MAX_SLOTS], uint32_t fk[N48DF_MAX_SLOTS]) {
    for (int i = 0; i < N48DF_MAX_SLOTS; i++) fk[i] = fl[i] = N48S.st.slot[N48S.sid[i]].flags;
    n48pe_mode_locked(n48_now());
    if (N48PE.m.level < 1 || !N48S.dpFrameActive || N48S.sm.damage) return -2;
    const int fr = n48pe_local(N48S.sid, N48S.sm.nslots, N48S.st.front_slot, N48N_SCAN_NO_SLOT), pe = n48pe_local(N48S.sid, N48S.sm.nslots, N48S.st.pending_slot, N48N_SCAN_NO_SLOT);
    n48pe_flags(N48PE.m.level, N48S.sm.nslots, fr, pe, fk, fl);
    return fr;
}
// No slot can be planned now. With the plan wait on (level 2 + W ms) and a slot in flight, wait for the present queue to release one, W ms at most; N48S.mu is dropped while waiting,
// so completions, presents and other plans go on. Every wake-up reads a fresh kernel status. Returns NO when the display left the plannable state meanwhile (the caller plans nothing,
// exactly as when its own status read fails). n48pw_result's guard stops the waiting for a second after N48PW_TRIP fruitless waits in a row.
static BOOL n48pe_wait_locked(uint32_t fl[N48DF_MAX_SLOTS], uint32_t fk[N48DF_MAX_SLOTS], int *front) {
    uint64_t now = n48_now();
    if (!N48S.dpFrameActive || N48S.sm.damage) return YES;
    const uint64_t budget = n48pw_budget(&N48PE.w, N48PE.m, n48df_inflight_count(&N48S.sm), now);
    if (!budget) return YES;
    const uint64_t t0 = now, deadline = now + budget; int got = 0; BOOL live = YES;
    N48PE.waiters++;
    while (now < deadline) {
        const struct timespec ts = { 0, (long)(deadline - now) };      // at most N48PE_WAIT_MAX_MS
        (void)pthread_cond_timedwait_relative_np(&n48pe_cv, &N48S.mu, &ts);
        now = n48_now();
        if (N48S.sm.state != N48DF_ACTIVE || !n48s_status_locked(&N48S.st)) { live = NO; break; }
        *front = n48pe_fill_locked(fl, fk);
        if (n48pe_any(&N48S.sm, fl, -1)) { got = 1; break; }
    }
    N48PE.waiters--;
    n48pw_result(&N48PE.w, got, now - t0, now);
    n48pe_tl_waited = now - t0;
    return live;
}
static void n48pe_log_locked(void) {      // with the 10 s counters line
    static uint64_t pp, pr, pe, pf, pw, pg, pt, pn;
    if (!N48PE.m.level && !N48PE.w.early_picks && !N48PE.w.waits) return;
    N48LOG("scanout: early plan (10 s): level %d wait %d ms; plans %llu refused %llu; early picks %llu (the front slot %llu); plan waits %llu got a slot %llu timed out %llu, waited %.1f ms in all (longest since start %.2f ms); guard trips since start %llu",
           N48PE.m.level, N48PE.m.wait_ms, (unsigned long long)(N48PE.plans - pp), (unsigned long long)(N48PE.refused - pr), (unsigned long long)(N48PE.w.early_picks - pe), (unsigned long long)(N48PE.w.early_front - pf),
           (unsigned long long)(N48PE.w.waits - pw), (unsigned long long)(N48PE.w.got - pg), (unsigned long long)(N48PE.w.timeouts - pt), (double)(N48PE.w.wait_ns - pn) / 1e6, (double)N48PE.w.max_ns / 1e6, (unsigned long long)N48PE.w.trips);
    pp = N48PE.plans; pr = N48PE.refused; pe = N48PE.w.early_picks; pf = N48PE.w.early_front; pw = N48PE.w.waits; pg = N48PE.w.got; pt = N48PE.w.timeouts; pn = N48PE.w.wait_ns;
}
// Metal 125 END early_state
// At command-buffer encode: a free slot (fresh kernel status says REUSABLE, none in flight, not pinned, not the chain head while damage is on) or -1 (drop counted, or D-copy off).
// `wr` = what this cb wrote to the display surface (for the D2 rectangle). The plan says full copy or base slot + region.
// Forcefull = a scaled frame: like a tentative one it is a FULL copy and never the chain head (the next frame restarts with a full copy), but it is NOT tentative for the routing.
int n48s_plan(const n48df_wr_t *wr, int inst, int tent, int forcefull, uint32_t ggen, n48df_plan_t *pl, uint64_t *ticket) {
    *ticket=0;
    n48pe_tl_waited = 0;
    int slot = -1; pl->slot = -1; pl->base = -1; pl->id = pl->baseid = 0; pl->kind = N48DF_K_FULL; pl->inst = (inst == N48X_PLAN_MONA || inst == N48X_PLAN_MONB) ? inst : 0; pl->tent = tent ? 1 : 0;
    pthread_mutex_lock(&N48S.mu);
    if (inst == N48X_PLAN_MONA || inst == N48X_PLAN_MONB) {   // bundle 13/15: an HDMI display: its own machine, its own slots, always a FULL copy of the whole surface, in THE INSTANCE'S geometry
        n48xi_t *const X = &N48XI(inst); const n48x_desc_t *const d = n48x_desc((uint32_t)inst);
        // The frame's size gate ran under table generation ggen. If the instance's geometry changed since (only possible while it was never acquired), the copy rectangle is no longer the one the
        // surface was checked against: no slot (counted). The acquire below re-reads the kernel's geometry first and, if THAT moves the table, also takes nothing for this frame.
        if (!n48x_geom_gen_ok(ggen, N48XG.gen)) { X->xs.inst_geom_mismatch++; pthread_mutex_unlock(&N48S.mu); return -1; }
        if (X->sm.state == N48DF_UNBOUND) n48x_acquire_locked(inst);
        if (X->sm.state == N48DF_ACTIVE && n48x_geom_gen_ok(ggen, N48XG.gen) && n48x_status_locked(inst, &X->st)) {
            uint32_t fl[N48DF_MAX_SLOTS];
            for (int i = 0; i < N48DF_MAX_SLOTS; i++) fl[i] = X->st.slot[X->sid[i] - d->tag].flags;
            if (N48S.m6.latch && n48m6_table_stale(&N48S.m6, X->gen)) n48s_m6_refresh_async();   // the kernel published a newer table than the cache holds: re-read it now (the completion also checks)
            const n48df_rect_t r = { 0, 0, (int32_t)d->w, (int32_t)d->h };
            slot = n48df_plan_ex(&X->sm, fl, N48DF_K_FULL, r, 0, pl);
            pl->inst = inst;
        }
        pthread_mutex_unlock(&N48S.mu);
        return slot;
    }
    if (N48S.sm.state == N48DF_UNBOUND) n48s_acquire_locked();
    if (N48S.sm.state == N48DF_ACTIVE && n48s_status_locked(&N48S.st)) {
        uint32_t fl[N48DF_MAX_SLOTS];
        // Metal 125 BEGIN early_plan: fl[] is the kernel's flags (level 0: nothing else happens here), or with the early rule the slots that are certain to be free at their present
        uint32_t fk[N48DF_MAX_SLOTS]; int pefront = n48pe_fill_locked(fl, fk); BOOL pelive = YES;
        if (!n48pe_any(&N48S.sm, fl, -1)) pelive = n48pe_wait_locked(fl, fk, &pefront);      // returns at once unless the plan wait is on
        if (pelive) {
        // Metal 125 END early_plan
        n48df_rect_t r = { 0, 0, (int32_t)N48S.pw, (int32_t)N48S.ph }; int k = wr ? n48df_dmg_resolve(&wr->pres, N48S.pw, N48S.ph, &r) : N48DF_K_FULL;
        if (k == N48DF_K_NONE) k = N48DF_K_FULL;   // a presentable cb with no recorded draw rectangle: unknown, copy it all
        k = n48x_kind_for(tent || forcefull, N48DF_K_FULL, k);   // bundle 13 (R6): a TENTATIVE frame is a full copy
        if (forcefull) r = (n48df_rect_t){ 0, 0, (int32_t)N48S.pw, (int32_t)N48S.ph };
        slot = n48df_plan_ex(&N48S.sm, fl, k, r, tent || forcefull, pl);   // ... and never becomes the chain head
        N48PE.plans++; if (slot < 0) N48PE.refused++; else if (!(fk[slot] & N48DF_SLOT_REUSABLE)) { N48PE.w.early_picks++; if (slot == pefront) N48PE.w.early_front++; }   // Counters only
        pl->inst = 0; pl->tent = tent ? 1 : 0;
        if (slot>=0 && N48S.dpPause.enabled) {
            *ticket=n48dp_writer_plan(&N48S.dpPause,(unsigned)slot);
            if (!*ticket) { n48df_skip_content(&N48S.sm,slot); slot=pl->slot=-1; n48s_dp_fault_locked(N48DP_F_PROTOCOL); }
        }
        if (slot >= 0 && pl->base >= 0) { N48S.sm.dm_copy_px += (uint64_t)n48df_rect_area(pl->rect); }
        }   // Pelive
    }
    pthread_mutex_unlock(&N48S.mu);
    return slot;
}
void n48s_record_copy(VkCommandBuffer cmd, VkBuffer src, const n48df_plan_t *pl) {
    int slot = pl->slot;
    const n48x_desc_t *const xd = n48x_desc((uint32_t)pl->inst);   // bundle 15: an HDMI plan copies the INSTANCE'S rectangle (its pitch x height), never the DP's
    VkDeviceSize all = xd ? (VkDeviceSize)n48x_frame_bytes(xd) : (VkDeviceSize)N48S.pitch * N48S.ph;
    VkBuffer *const dstv = xd ? N48XI(pl->inst).buf : N48S.buf;   // the planned instance's slot buffers
    if (pl->base < 0) { VkBufferCopy bc = { .srcOffset = 0, .dstOffset = 0, .size = all }; vkCmdCopyBuffer(cmd, src, dstv[slot], 1, &bc); return; }
    // D2: the slot first gets the previous frame (VRAM -> VRAM), then the dirty rows of the surface on top of it.
    VkBufferCopy bc = { .srcOffset = 0, .dstOffset = 0, .size = all }; vkCmdCopyBuffer(cmd, N48S.buf[pl->base], N48S.buf[slot], 1, &bc);
    static n48df_region_t rg[2048]; static VkBufferCopy vc[2048]; static pthread_mutex_t rmu = PTHREAD_MUTEX_INITIALIZER;   // recording is concurrent across command buffers: one scratch under a lock
    pthread_mutex_lock(&rmu);
    uint32_t n = n48df_regions(pl->rect, N48S.pw, N48S.ph, N48S.pitch, 4, rg, 2048);
    if (n == UINT32_MAX) { n = 1; vc[0] = (VkBufferCopy){ 0, 0, all }; }   // cannot happen with 1440 rows; fail towards the whole frame
    else for (uint32_t i = 0; i < n; i++) vc[i] = (VkBufferCopy){ rg[i].src, rg[i].dst, rg[i].size };
    if (n) { VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);   // WAW: the region copy must land after the base copy
        vkCmdCopyBuffer(cmd, src, N48S.buf[slot], n, vc); }
    N48S.sm.dm_regions += n;   // statistic only (a racy increment is acceptable)
    pthread_mutex_unlock(&rmu);
}
struct N48C_s N48C = { .mu = PTHREAD_MUTEX_INITIALIZER };
BOOL n48s_crc_on(void) {
    if (!n48_is_ws()) return NO;
    uint64_t now = n48_now(), nx = atomic_load(&N48C.next);
    if (now >= nx && atomic_compare_exchange_strong(&N48C.next, &nx, now + 2000000000ull)) {
        int fd = open(N48_CRC_FILE, O_RDONLY | O_CLOEXEC), was = atomic_load(&N48C.on);
        if (fd >= 0) {
            char b[48] = { 0 }; ssize_t n = read(fd, b, sizeof b - 1); close(fd); long v = n > 0 ? atol(b) : 0;
            atomic_store(&N48C.noslot, n > 0 && strstr(b, "noslot") != NULL);
            atomic_store(&N48C.step, (v >= 1 && v <= 1440) ? (uint32_t)v : N48CRC_DEFAULT_STEP);
            if (!was) { pthread_mutex_lock(&N48C.mu); if (!N48C.warmed) { N48C.warmed = 1; (void)n48crc32(0, "", 0); } memset(&N48C.st, 0, sizeof N48C.st); atomic_store(&N48C.logged_p, 0); pthread_mutex_unlock(&N48C.mu);
                atomic_store(&N48C.on, 1); N48LOG("scanout: CRC diagnostic ENABLED (" N48_CRC_FILE " exists; row step %u%s; first 20 mismatches per kind are logged, summary every 10 s)", atomic_load(&N48C.step), atomic_load(&N48C.noslot) ? ", slot read OFF (noslot)" : ""); }
        } else if (was) { atomic_store(&N48C.on, 0); N48LOG("scanout: CRC diagnostic DISABLED (" N48_CRC_FILE " removed)"); }
    }
    return atomic_load(&N48C.on) != 0;
}
// Called from the 10 s counters line: one summary line, then the interval counters restart.
static void n48s_crc_summary(void) {
    pthread_mutex_lock(&N48C.mu);
    if (N48C.st.checked || N48C.st.present_checked || atomic_load(&N48C.on)) { char l[400]; n48crc_summary(&N48C.st, l, sizeof l); N48LOG("scanout: CRC summary (10 s): %s", l); }
    uint64_t lg = N48C.st.logged; memset(&N48C.st, 0, sizeof N48C.st); N48C.st.logged = lg;
    pthread_mutex_unlock(&N48C.mu);
}
// Per display surface: the highest submission sequence of any command buffer that wrote it (called under the submit lock).. A frame is "later-overwritten" when this holds a higher sequence than its own.
void n48s_crc_note(uint32_t sid, uint64_t seq) {
    pthread_mutex_lock(&N48C.mu); int k = -1;
    for (int i = 0; i < 8; i++) if (N48C.surf[i].sid == sid) { k = i; break; }
    if (k < 0) for (int i = 0; i < 8; i++) if (!N48C.surf[i].sid) { k = i; N48C.surf[i].sid = sid; break; }
    if (k >= 0 && seq > N48C.surf[k].seq) N48C.surf[k].seq = seq;
    pthread_mutex_unlock(&N48C.mu);
}
// C: immediately before scanout_present (the present block holds the scanout mutex).
static void n48s_crc_present(const n48crc_rec_t *r) {
    uint8_t scratch[16384]; if (r->rowbytes > sizeof scratch) return;
    n48crc_samp_t c; uint64_t t0 = n48_now(); n48crc_sample(&c, r->base, r->pitch, r->rowbytes, r->h, r->step, scratch); uint64_t dt = n48_now() - t0;
    pthread_mutex_lock(&N48C.mu);
    int later = 0; for (int i = 0; i < 8; i++) if (N48C.surf[i].sid == r->sid) { later = N48C.surf[i].seq > r->seq; break; }
    int chg = n48crc_account_present(&N48C.st, &r->a1, &c, dt, r->unst, later);
    pthread_mutex_unlock(&N48C.mu);
    if (chg && atomic_fetch_add(&N48C.logged_p, 1) < 20) {
        uint32_t d[8]; int nd = n48crc_diff(&r->a1, &c, d, 8);
        N48LOG("scanout: CRC MISMATCH src-changed-before-present: seq %llu surface %u slot %d (%s), %d sampled rows differ (step %u), first y: %u %u %u %u", (unsigned long long)r->seq, r->sid, r->slot, later ? "a LATER command buffer for this surface was submitted" : "NO later command buffer: written outside our command buffers", nd, r->step, d[0], nd > 1 ? d[1] : 0, nd > 2 ? d[2] : 0, nd > 3 ? d[3] : 0);
    }
}
static void n48s_crc_free(n48crc_rec_t *r) { if (!r) return; if (r->ios) CFRelease(r->ios); free(r); }
struct N48CB_s N48CB = { .fd = -1, .mu = PTHREAD_MUTEX_INITIALIZER };
_Atomic uint64_t n48cb_ids;
void n48cbl_line_locked(const char *fmt, ...) {
    if (N48CB.fd < 0) return;
    char b[1024]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b - 1, fmt, ap); va_end(ap);
    if (n <= 0) return;
    if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
    b[n++] = '\n';
    if (N48CB.bytes + (uint64_t)n > N48_CBLOG_CAP) {
        const char *m = "E reason=cap\n"; (void)!write(N48CB.fd, m, strlen(m));
        N48CB.capped = 1; atomic_store(&N48CB.on, 0); close(N48CB.fd); N48CB.fd = -1;
        N48LOG("cblog: 50 MB cap reached, logging stopped (remove " N48_CBLOG_FLAG " and recreate it to start a new file)");
        return;
    }
    ssize_t w = write(N48CB.fd, b, (size_t)n); if (w > 0) N48CB.bytes += (uint64_t)w;
}
void n48cbl_sids(char *o, size_t cap, const uint32_t *a, uint32_t k) {
    size_t l = 0; o[0] = 0;
    if (!k) { snprintf(o, cap, "-"); return; }
    for (uint32_t i = 0; i < k && l + 12 < cap; i++) l += (size_t)snprintf(o + l, cap - l, i ? ",%u" : "%u", a[i]);
}
static uint64_t n48cbl_wall(void) { return clock_gettime_nsec_np(CLOCK_REALTIME); }
static void n48cbl_poll(void) {   // 1 s timer
    const int want = n48rf_on(N48_CBLOG_FLAG);   // root-made file only (n48_rootflag.h)
    pthread_mutex_lock(&N48CB.mu);
    if (want && !atomic_load(&N48CB.on) && !N48CB.capped) {
        char path[96]; snprintf(path, sizeof path, "/private/var/tmp/n48m-cblog.%d.txt", (int)getpid());
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0) { static int warned; if (!warned) { warned = 1; N48LOG("cblog: cannot open %s: errno %d", path, errno); } }
        else {
            N48CB.fd = fd; N48CB.bytes = 0; N48CB.inv_logged = 0; N48CB.tick = 0; n48cb_init(&N48CB.trk);
            n48cbl_line_locked("H pid=%d up=%llu wall=%llu cap=%llu fmt=1", (int)getpid(), (unsigned long long)n48_now(), (unsigned long long)n48cbl_wall(), (unsigned long long)N48_CBLOG_CAP);
            atomic_store(&N48CB.on, 1);
            N48LOG("cblog: ENABLED (" N48_CBLOG_FLAG " exists) -> %s", path);
        }
    } else if (!want && (atomic_load(&N48CB.on) || N48CB.capped)) {
        if (atomic_load(&N48CB.on)) { n48cbl_line_locked("E reason=flag-removed"); atomic_store(&N48CB.on, 0); close(N48CB.fd); N48CB.fd = -1; N48LOG("cblog: DISABLED (flag removed), %llu bytes written", (unsigned long long)N48CB.bytes); }
        N48CB.capped = 0;
    } else if (atomic_load(&N48CB.on)) {
        n48cbl_line_locked("K up=%llu wall=%llu", (unsigned long long)n48_now(), (unsigned long long)n48cbl_wall());
        if (++N48CB.tick % 10 == 0) {
            uint64_t sub, inv; n48cb_take_interval(&N48CB.trk, &sub, &inv);
            n48cbl_line_locked("K10 submits=%llu inversions=%llu inv_total=%llu inv_cbs=%llu commits=%llu evicted=%llu no_commit=%llu bytes=%llu", (unsigned long long)sub, (unsigned long long)inv,
                (unsigned long long)N48CB.trk.inv_total, (unsigned long long)N48CB.trk.inv_cbs, (unsigned long long)N48CB.trk.commits, (unsigned long long)N48CB.trk.evicted, (unsigned long long)N48CB.trk.no_commit, (unsigned long long)N48CB.bytes);
            N48LOG("cblog (10 s): submits %llu cross-queue RAW inversions %llu (total %llu in %llu submits; evicted %llu, submitted-without-commit %llu); file %llu bytes",
                (unsigned long long)sub, (unsigned long long)inv, (unsigned long long)N48CB.trk.inv_total, (unsigned long long)N48CB.trk.inv_cbs, (unsigned long long)N48CB.trk.evicted, (unsigned long long)N48CB.trk.no_commit, (unsigned long long)N48CB.bytes);
        }
    }
    pthread_mutex_unlock(&N48CB.mu);
}
static dispatch_source_t n48cbl_timer;   // kept alive for the process (a local would be released by ARC and the timer would never fire)
void n48cbl_start(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
        dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), NSEC_PER_SEC, NSEC_PER_SEC / 10);
        dispatch_source_set_event_handler(t, ^{ n48cbl_poll(); });
        n48cbl_timer = t;
        dispatch_resume(t);
    });
}
int n48cbl_on(void) { return atomic_load_explicit(&N48CB.on, memory_order_relaxed); }
// Metal 240/241 (diagnostic, only while /private/tmp/n48m-cblog exists): the brightness of what the main monitor is about to show. Metal 240 read
// the scanout slot (BAR memory) with the CPU: black screen on the RX 9060 XT (3 Dec 2026). Metal 241: the command buffer that fills a DP slot
// also copies nine of its rows into a small SYSTEM-memory buffer of that slot (GPU copy, then a host barrier); the CPU reads only that buffer.
// Bands of a 2560x1440 desktop: a = rows 4..22 (menu bar), b = rows 40..88 (tab strip / toolbar), c = rows 400, 700 (reference).
static const uint32_t n48lum_rows[9] = { 4u, 13u, 22u, 40u, 56u, 72u, 88u, 400u, 700u };
static struct { pthread_mutex_t mu; int tried, ok; VkBuffer buf[N48DF_MAX_SLOTS]; VkDeviceMemory mem[N48DF_MAX_SLOTS]; void *map[N48DF_MAX_SLOTS]; uint32_t pitch; _Atomic int armed[N48DF_MAX_SLOTS]; } N48LP = { .mu = PTHREAD_MUTEX_INITIALIZER };
static int n48lum_sysmem_type(uint32_t bits) {   // host-visible + coherent, NOT device-local (system memory); cached preferred
    int best = -1;
    for (uint32_t i = 0; i < N48R.mp.memoryTypeCount; i++) {
        const VkMemoryPropertyFlags f = N48R.mp.memoryTypes[i].propertyFlags;
        if (!(bits & (1u << i)) || (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) || (f & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) != (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) continue;
        if (best < 0 || (f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) best = (int)i;
    }
    return best;
}
static BOOL n48lum_ready(uint32_t pitch) {
    pthread_mutex_lock(&N48LP.mu);
    if (!N48LP.tried) {
        N48LP.tried = 1; N48LP.pitch = pitch; int ok = pitch > 0;
        for (int s = 0; ok && s < N48DF_MAX_SLOTS; s++) {
            VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)pitch * 9u, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
            if (vkCreateBuffer(N48R.dev, &bc, NULL, &N48LP.buf[s]) != VK_SUCCESS) { ok = 0; break; }
            VkMemoryRequirements mr; vkGetBufferMemoryRequirements(N48R.dev, N48LP.buf[s], &mr);
            const int mt = n48lum_sysmem_type(mr.memoryTypeBits); if (mt < 0) { ok = 0; break; }
            VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = (uint32_t)mt };
            if (vkAllocateMemory(N48R.dev, &ma, NULL, &N48LP.mem[s]) != VK_SUCCESS || vkBindBufferMemory(N48R.dev, N48LP.buf[s], N48LP.mem[s], 0) != VK_SUCCESS
                || vkMapMemory(N48R.dev, N48LP.mem[s], 0, VK_WHOLE_SIZE, 0, &N48LP.map[s]) != VK_SUCCESS || !N48LP.map[s]) { ok = 0; break; }
        }
        N48LP.ok = ok;
        N48LOG("scanout: Metal 241 brightness probe: %s (system-memory copies of 9 rows per DP slot, pitch %u)", ok ? "ready" : "NOT available (no system-memory type / allocation failed): no L lines", pitch);
    }
    const BOOL r = N48LP.ok && N48LP.pitch == pitch;
    pthread_mutex_unlock(&N48LP.mu);
    return r;
}
// Recorded right after the copy into DP slot `sl` (inside that command buffer).
void n48lum_record(VkCommandBuffer cmd, int sl) {
    if (sl < 0 || sl >= N48DF_MAX_SLOTS || !N48S.buf[sl] || N48S.ph < 720u || !n48lum_ready(N48S.pitch)) return;
    VkBufferCopy rg[9];
    for (unsigned i = 0; i < 9u; i++) rg[i] = (VkBufferCopy){ .srcOffset = (VkDeviceSize)n48lum_rows[i] * N48S.pitch, .dstOffset = (VkDeviceSize)i * N48S.pitch, .size = N48S.pitch };
    vkCmdCopyBuffer(cmd, N48S.buf[sl], N48LP.buf[sl], 9, rg);
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    atomic_store(&N48LP.armed[sl], 1);
}
static void n48s_lum_probe(int slot, uint32_t sid, uint64_t seq) {
    if (slot < 0 || slot >= N48DF_MAX_SLOTS || !atomic_exchange(&N48LP.armed[slot], 0) || !N48LP.ok || !N48LP.map[slot]) return;
    const uint8_t *base = (const uint8_t *)N48LP.map[slot]; const uint32_t pitch = N48LP.pitch, w = pitch / 4u, step = 16u;
    unsigned v[3] = { 0, 0, 0 }; static const unsigned band[9] = { 0, 0, 0, 1, 1, 1, 1, 2, 2 }; uint64_t s[3] = { 0, 0, 0 }, n[3] = { 0, 0, 0 };
    for (unsigned i = 0; i < 9u; i++) { const uint8_t *row = base + (size_t)i * pitch;
        for (uint32_t x = step / 2u; x < w; x += step) { uint32_t px; memcpy(&px, row + (size_t)x * 4u, 4); s[band[i]] += (px & 0xffu) + ((px >> 8) & 0xffu) + ((px >> 16) & 0xffu); n[band[i]] += 3u; } }
    for (int k = 0; k < 3; k++) v[k] = n[k] ? (unsigned)((s[k] * 10u) / n[k]) : 0u;
    pthread_mutex_lock(&N48CB.mu);
    n48cbl_line_locked("L seq=%llu sid=%u slot=%d a=%u b=%u c=%u us=0", (unsigned long long)seq, sid, slot, v[0], v[1], v[2]);
    pthread_mutex_unlock(&N48CB.mu);
}
static void n48cbl_present(uint64_t t0, uint64_t t1, uint32_t sid, uint64_t seq, int slot, int rc) {   // caller: the present queue, around scanout_present
    if (!n48cbl_on()) return;
    pthread_mutex_lock(&N48CB.mu);
    n48cbl_line_locked("P t0=%llu t1=%llu sid=%u seq=%llu slot=%d rc=%d", (unsigned long long)t0, (unsigned long long)t1, sid, (unsigned long long)seq, slot, rc);
    pthread_mutex_unlock(&N48CB.mu);
}
void n48cbl_wait(uint64_t cb, uint64_t ns, int slot) {   // A slot plan that waited (W line): how long, and the slot it got (-1 none)
    if (!n48cbl_on()) return;
    pthread_mutex_lock(&N48CB.mu);
    n48cbl_line_locked("W t=%llu cb=%llu waited=%llu slot=%d", (unsigned long long)n48_now(), (unsigned long long)cb, (unsigned long long)ns, slot);
    pthread_mutex_unlock(&N48CB.mu);
}
static void n48cbl_skip(uint32_t sid, uint64_t seq, int slot, const char *why, int vr) {
    if (!n48cbl_on()) return;
    pthread_mutex_lock(&N48CB.mu);
    n48cbl_line_locked("X t=%llu sid=%u seq=%llu slot=%d why=%s vk=%d", (unsigned long long)n48_now(), sid, (unsigned long long)seq, slot, why, vr);
    pthread_mutex_unlock(&N48CB.mu);
}
static void n48h_wait(void *c, uint64_t ns) {   // runs on the present queue with N48S.mu held: drop it for the sleep so the submit path (n48DispSeq) and the tick never block on the hold
    uint64_t t0 = n48_now();
    pthread_mutex_unlock(&N48S.mu);
    struct timespec ts = { (time_t)(ns / 1000000000ull), (long)(ns % 1000000000ull) }; nanosleep(&ts, NULL);
    pthread_mutex_lock(&N48S.mu);
    ((n48h_ctx *)c)->slept = n48_now() - t0;
}
static void n48s_complete_run(int inst, int slot, VkResult r, uint64_t seq, uint32_t sid, n48crc_rec_t *rec, int cls, uint64_t tcommit, uint64_t ticket, unsigned proof, int tries);
void n48s_complete(int inst, int slot, VkResult r, uint64_t seq, uint32_t sid, n48crc_rec_t *rec, int cls, uint64_t tcommit, uint64_t ticket, unsigned proof) {
    // All presents go through ONE serial queue (completions arrive from one serial queue PER Metal command queue, so across queues their order is arbitrary);
    // the sequence check under the mutex then makes the present order equal the submission order: an older frame is skipped, never shown after a newer one.
    static dispatch_once_t once; dispatch_once(&once, ^{
        N48S.pq=dispatch_queue_create("navi48.present",DISPATCH_QUEUE_SERIAL);
        N48S.dpq=dispatch_queue_create("navi48.dp-private-present",DISPATCH_QUEUE_SERIAL);
    });
    pthread_mutex_lock(&N48S.mu);const int privateDP=inst==0&&N48S.dpFrameCap;pthread_mutex_unlock(&N48S.mu);
    dispatch_async(privateDP?N48S.dpq:N48S.pq, ^{ n48s_complete_run(inst, slot, r, seq, sid, rec, cls, tcommit, ticket, proof, 0); });
}
// Metal 125 BEGIN early_signal: the completion itself is n48s_complete_run_m124 (unchanged); afterwards the plans that wait for a slot (n48pe_wait_locked) are woken.
static void n48s_complete_run_m124(int inst, int slot, VkResult r, uint64_t seq, uint32_t sid, n48crc_rec_t *rec, int cls, uint64_t tcommit, uint64_t ticket, unsigned proof, int tries);
static void n48s_complete_run(int inst, int slot, VkResult r, uint64_t seq, uint32_t sid, n48crc_rec_t *rec, int cls, uint64_t tcommit, uint64_t ticket, unsigned proof, int tries) {
    n48s_complete_run_m124(inst, slot, r, seq, sid, rec, cls, tcommit, ticket, proof, tries);
    pthread_mutex_lock(&N48S.mu);
    if (N48PE.waiters) pthread_cond_broadcast(&n48pe_cv);
    pthread_mutex_unlock(&N48S.mu);
}
// Metal 125 END early_signal
// Runs ON the present queue. `tries` = how many times this frame was already queued again because the kernel had not yet seen its surface (bundle 12).
static void n48s_complete_run_m124(int inst, int slot, VkResult r, uint64_t seq, uint32_t sid, n48crc_rec_t *rec, int cls, uint64_t tcommit, uint64_t ticket, unsigned proof, int tries) {
    {
        pthread_mutex_lock(&N48S.mu);
        const int xinst = n48x_desc((uint32_t)inst) != NULL;                      // bundle 13/15: an HDMI frame (instance 1 = the monitor A, 2 = the monitor B); 0 = the DP
        n48df_t *const sm = xinst ? &N48XI(inst).sm : &N48S.sm;                     // the frame's own instance machine
        const uint32_t *const sids = xinst ? N48XI(inst).sid : N48S.sid;
        if (!xinst && N48S.dpPause.enabled) {
            (void)n48s_dp_poll_locked();
            if (N48S.dpPause.paused || r!=VK_SUCCESS) {
                const int proven=n48dp_writer_complete(&N48S.dpPause,(unsigned)slot,ticket,proof);
                if (proven) n48df_skip_content(sm,slot); // only known GPU-done/never-submitted copies release their pins
                if (N48S.dpPause.m.fault) n48s_dp_fault_locked(N48S.dpPause.m.fault);
                else (void)n48s_dp_poll_locked(); // ACK only after this queued completion was consumed
                pthread_mutex_unlock(&N48S.mu); n48s_crc_free(rec); return;
            }
        }
        // bundle 12 (queue 290 S3): THE M6 VERDICT IS DECIDED FIRST, before n48df_complete_held releases the slot and moves last_seq. Bundle 11 asked after the release and, for an unknown ID, dropped the lock and slept
        // up to 8 x 3 ms with the slot already free (another thread could pick it) on the one present queue. Now: no sleep, no registry read here. A frame whose surface is another display's (or still unknown after the
        // last try) is skipped with its slot released as a failed chain frame would be (n48df_skip_content); an unknown one is queued again after N48M6_RETRY_NS while the table is refreshed in the background.
        if (N48S.m6.latch && r == VK_SUCCESS && slot >= 0 && slot < N48DF_MAX_SLOTS && sm->inflight[slot]) {
            // bundle 13: PRESENT ONLY IF THE FINAL INSTANCE EQUALS THE SLOT'S INSTANCE. A table older than the kernel's last published generation (Status2) is refreshed first (async) and the frame retried, then dropped: a stale
            // cache can never send a DP frame to the monitor B. A mismatch is dropped and counted (inst_mismatch); a tentative instance-0 frame whose surface is the monitor B's also notes the surface for a re-copy (R3).
            const uint32_t xon = n48x_onmask_locked();
            int stale = 0; for (int xi = 1; xi <= 2; xi++) if (N48XI(xi).sm.state == N48DF_ACTIVE && n48m6_table_stale(&N48S.m6, N48XI(xi).gen_known ? N48XI(xi).gen : 0u)) stale = 1;   // any ACTIVE HDMI instance has seen a newer table than the cache
            int plan = n48x_complete_plan(&N48S.m6, sid, inst, tries, stale, xon);
            const n48m6_ent_t *const fe = n48m6_find(&N48S.m6, sid);                  // the final entry (if any): which HDMI instance a mismatch / re-copy concerns
            // A FINAL frame for the main monitor whose surface the kernel's table does not know YET is presented when no other active
            // display has the main monitor's size. After a system wake WindowServer sometimes makes new display surfaces (ids 65 / 53 on 30 Nov
            // 2026) and the kernel never learns them (its table is fed by the display pipe's transactions): every frame of the 4K was retried
            // 8 x 3 ms and DROPPED ("why=m6"), the monitor kept its last picture - no pointer, no app switcher, "frozen" - until a restart. The
            // table exists so that a frame of the other monitor never reaches this one: with different sizes the plan's geometry gate already
            // rules that out (this frame was planned for the main monitor by its size). Kill file /private/tmp/n48m-nounknowndp237.
            if ((plan == N48X_C_RETRY || plan == N48X_C_DROP) && !xinst && !fe && !stale && cls == N48DF_C_FINAL && N48S.pw && N48S.ph) {
                int same = 0;
                for (int xi = 1; xi <= 2; xi++) { const n48x_desc_t *d = n48x_desc((uint32_t)xi); if (d && N48XI(xi).sm.state == N48DF_ACTIVE && d->w == N48S.pw && d->h == N48S.ph) same = 1; }
                static _Atomic uint64_t next237; static _Atomic int on237 = 1; static _Atomic uint64_t n237;
                { uint64_t now = n48_now(), nx = atomic_load(&next237); if (now >= nx && atomic_compare_exchange_strong(&next237, &nx, now + 1000000000ull)) atomic_store(&on237, access("/private/tmp/n48m-nounknowndp237", F_OK) != 0); }
                if (!same && atomic_load(&on237)) {
                    const uint64_t k = atomic_fetch_add(&n237, 1) + 1;
                    if (k <= 5 || (k & 0x3fffull) == 0) N48LOG("Metal 237: final frame #%llu for the main monitor into surface %u that the kernel's table does not know: presented (no other active display is %ux%u)", (unsigned long long)k, sid, N48S.pw, N48S.ph);
                    plan = N48X_C_PRESENT;
                }
            }
            n48xi_t *const cx = xinst ? &N48XI(inst) : (fe && n48x_desc(fe->inst) ? &N48XI(fe->inst) : &N48XI(2));   // the counters go to the frame's instance, else to the display the surface turned out to belong to
            if (plan == N48X_C_RETRY) {
                if (stale) cx->xs.stale_retry++;
                n48s_m6_refresh_async();
                pthread_mutex_unlock(&N48S.mu);
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)N48M6_RETRY_NS), (!xinst&&N48S.dpFrameCap)?N48S.dpq:N48S.pq, ^{ n48s_complete_run(inst, slot, r, seq, sid, rec, cls, tcommit, ticket, proof, tries + 1); });
                return;                                    // the slot stays in flight, `rec` is carried by the queued completion
            }
            if (plan != N48X_C_PRESENT) {
                if (plan == N48X_C_MISMATCH || plan == N48X_C_RECOPY) cx->xs.inst_mismatch++;
                if (plan == N48X_C_RECOPY) n48x_recopy_note(&cx->xs, sid, seq);
                if (plan == N48X_C_DROP && stale) cx->xs.stale_drop++;
                if (!xinst && N48S.dpPause.enabled && !n48dp_writer_complete(&N48S.dpPause,(unsigned)slot,ticket,proof)) {
                    n48s_dp_fault_locked(N48S.dpPause.m.fault);
                    pthread_mutex_unlock(&N48S.mu); n48s_crc_free(rec); return;
                }
                n48s_m6_skip_locked(slot, sid, plan, sm);
                if (!xinst && N48S.dpPause.enabled) (void)n48s_dp_poll_locked();
                n48cbl_skip(sid, seq, slot, plan == N48X_C_MISMATCH || plan == N48X_C_RECOPY ? "inst-mismatch" : "m6", (int)r);
                pthread_mutex_unlock(&N48S.mu);
                n48s_crc_free(rec);
                return;
            }
        }
        if (!xinst && N48S.dpPause.enabled && !n48dp_writer_complete(&N48S.dpPause,(unsigned)slot,ticket,proof)) {
            n48s_dp_fault_locked(N48S.dpPause.m.fault);
            pthread_mutex_unlock(&N48S.mu); n48s_crc_free(rec); return;
        }
        uint64_t stale0 = sm->stale, sup0 = sm->superseded, inv0 = sm->chain_invalid;
        n48h_ctx hc = { 0 }; uint64_t hw = 0;
        int hon_ = (!xinst && N48S.dpPause.enabled) ? 0 : atomic_load_explicit(&N48H.on, memory_order_relaxed), hms_ = atomic_load_explicit(&N48H.ms, memory_order_relaxed), h238 = 0;
        // Without the switch file, a FINAL frame of the main monitor on the ordinary present path waits until its commit + 1 ms: the composite
        // that CoreDisplay commits ~0.25 ms after its GPUPass (same surface) is then submitted before the decision and supersedes it by the existing rule.
        if (!hon_ && !xinst && !N48S.dpPause.enabled && cls == N48DF_C_FINAL && n48s_hold238()) { hon_ = 1; hms_ = 1; h238 = 1; }
        int hok = n48df_complete_held(sm, slot, r == VK_SUCCESS ? 0 : 1, seq, sid, hon_, hms_, tcommit, n48_now(), n48h_wait, &hc, &hw);   // P3: switch OFF = exactly n48df_complete_surf
        if (hw) { N48H.held++; N48H.hold_ns += hc.slept; if (sm->superseded != sup0) N48H.held_sup++; else if (hok) N48H.held_pres++; }
        if (hw && h238) { atomic_fetch_add(&n48s_hold238_n, 1); if (sm->superseded != sup0) atomic_fetch_add(&n48s_hold238_sup, 1); }
        if (hok && N48S.m6.latch) (void)n48m6_final_count(&N48S.m6, sid, N48M6_PRESENT);   // bundle 12: the verdict was decided above (a presented frame is counted once, at its present)
        if (hok) {
            uint64_t o[3] = { 0, 0, 0 };
            if (rec) n48s_crc_present(rec);
            uint64_t tp0_ = n48_now();
            int rc, returnBusy=0, lateSkip=0;   // This present was refused because the kernel is taking the frames back; Metal 42: the kernel skipped it
            long long dpfFault=-1, dpfActive=-1; uint64_t dpfUs=0;   // (A1/M1) the kernel's reply to a failed DP present, for the FAIL CLOSED line
            if(!xinst)n48s_fmt_note(slot,sids[slot]);   // The kernel learns the slot's format BEFORE its present; the present calls are Metal 224's, unchanged
            if(!xinst&&N48S.dpFrameActive){
                // complete_held has consumed metadata; reserve the completed
                // staging bytes again BEFORE dropping the producer mutex.
                // No new plan may overwrite them until SDMA proves completion.
                sm->inflight[slot]=1;
                struct n48dpf_request q=n48s_dp_frame_request_locked(sids[slot],ticket);
                struct n48dpf_reply f;
                pthread_mutex_unlock(&N48S.mu);
                const uint64_t tq0=n48_now();
                rc=n48s_dp_frame_call(N48DPF_PRESENT,&q,&f);
                dpfUs=(n48_now()-tq0)/1000ull; dpfFault=(long long)f.fault; dpfActive=(long long)f.active;
                pthread_mutex_lock(&N48S.mu);
                // A present the kernel admitted just before it began the return still completes (ticket and
                // present id prove it) while the reply already says active=0; Busy means the kernel started no copy.
                if(!rc&&(f.ticket!=ticket||!f.present_id))rc=-EIO;
                if(!rc&&!N48S.dpPause.m.fault){sm->inflight[slot]=0;o[0]=f.present_id;o[1]=f.target_frame;
                    if(!f.active)n48s_dp_return_wait_locked("last present");
                    const uint64_t ended=n48dl_presented(&N48DL);   // A skip streak ends with this present
                    if(ended)N48LOG("scanout: DP frames resumed after %llu skipped frame(s) (%llu skipped in all, %llu streaks, longest %llu)",
                        (unsigned long long)ended,(unsigned long long)N48DL.total,(unsigned long long)N48DL.streaks,(unsigned long long)N48DL.longest);}
                else if(rc==-EBUSY&&!N48S.dpPause.m.fault){sm->inflight[slot]=0;returnBusy=1;n48s_dp_return_wait_locked("present");}
                else if(rc==-ETIME&&!N48S.dpPause.m.fault&&n48dl_skip(&N48DL,n48_now())){
                    // (C2b) kext >= 0.0.810 skipped this frame (its GPU work was late behind another application's job, or
                    // retired only through an automatic recovery). Nothing was copied: the slot is free again, the output stays up.
                    sm->inflight[slot]=0;lateSkip=1;
                    if(n48dl_log_now(&N48DL))N48LOG("scanout: DP frame skipped by the kernel (late GPU work or a recovery), slot %d after %llu us; streak %llu, %llu skipped in all",
                        slot,(unsigned long long)dpfUs,(unsigned long long)N48DL.streak,(unsigned long long)N48DL.total);}
                else {if(rc==-ETIME)N48LOG("scanout: DP frames skipped for %llu s without a present (%llu in this streak): giving up as before",
                        (unsigned long long)(N48DL_CAP_NS/1000000000ull),(unsigned long long)N48DL.streak);
                    n48s_dp_fault_locked(N48DP_F_GPU_UNKNOWN);rc=rc?:-EIO;}
            }else rc=xinst?n48x_k_present(inst,sids[slot],o):N48S.fp(N48R.dev,sids[slot],o);
            if (!xinst && n48cbl_on()) n48s_lum_probe(slot, sid, seq);   // Metal 240 diagnostic: after the present call (the slot is the one now queued for the screen)
            n48cbl_present(tp0_, n48_now(), sid, seq, slot, rc);   // Stage 0b (no-op unless /private/tmp/n48m-cblog exists)
            if (rc == 0) n48df_count_present_cls(sm, cls);
            if (xinst && rc == 0) { N48XI(inst).presents_seen++; N48XI(inst).xs.recopy_pending = 0; }   // a present of an HDMI display repaints the whole surface: a pending re-copy is moot
            if (!xinst && N48S.dpPause.enabled && rc==-EBUSY) (void)n48s_dp_poll_locked();
            const int pauseBusy=!xinst && N48S.dpPause.enabled && N48S.dpPause.paused && !N48S.dpPause.m.fault && rc==-EBUSY;
            const int revoked = xinst && rc == -ENOENT && n48x_revoked_now_locked(inst);      // The kernel took the display back for a size change: not a failure
            if (revoked) n48x_revoke_finish_locked(inst);
            else if (!pauseBusy && !returnBusy && !lateSkip && n48x_present_result(inst, sm, rc)) {
                N48LOG("scanout: FAIL CLOSED / OFF (scanout-error): scanout_present(slot %d) rc %d; dp reply fault %lld active %lld after %llu us (Metal 34: see the kernel's 'dp frame PRESENT NotReady' line)",
                       slot, rc, dpfFault, dpfActive, (unsigned long long)dpfUs);
                if (xinst) n48x_do_release_locked(inst); else n48s_do_release_locked();   // a failed HDMI present fails THAT instance closed only
            } else if (rc == 0) N48LOGR("scanout: present slot %d seq %llu id %llu target frame %llu vupdates %llu", slot, (unsigned long long)seq, (unsigned long long)o[0], (unsigned long long)o[1], (unsigned long long)o[2]);
        } else if (n48cbl_skip(sid, seq, slot, sm->superseded != sup0 ? "superseded" : sm->chain_invalid != inv0 ? "chain-order" : sm->stale != stale0 ? "stale" : r != VK_SUCCESS ? "gpu-error" : "other", (int)r), sm->superseded != sup0) N48LOGR("scanout: superseded frame skipped (slot %d seq %llu: a later command buffer for the same surface was submitted)", slot, (unsigned long long)seq);
        else if (sm->chain_invalid != inv0) N48LOGR("scanout: frame NOT presented (slot %d seq %llu): submitted out of chain order, its base slot was not written yet", slot, (unsigned long long)seq);
        else if (sm->stale != stale0) N48LOGR("scanout: stale frame skipped (slot %d seq %llu, last presented %llu)", slot, (unsigned long long)seq, (unsigned long long)sm->last_seq);
        else if (r != VK_SUCCESS) N48LOGR("scanout: command buffer for slot %d ended with %d: not presented", slot, r);
        if (!xinst && N48S.dpPause.enabled) (void)n48s_dp_poll_locked();
        if (xinst && N48XI(inst).revoke_pending) n48x_revoke_finish_locked(inst);      // The last copy in flight has ended
        pthread_mutex_unlock(&N48S.mu);
        n48s_crc_free(rec);
    }
}
// Device selectors for mtlprobe dispflip (root test path; the stats read is one status call).
NSDictionary *n48s_stats(void) {
    pthread_mutex_lock(&N48S.mu);
    struct n48n_scan_status st; memset(&st, 0, sizeof st); BOOL fresh = NO;
    if (N48S.sm.state == N48DF_ACTIVE) fresh = n48s_status_locked(&st);
    NSDictionary *d = @{ @"state": N48S.sm.state == N48DF_ACTIVE ? @"active" : N48S.sm.state == N48DF_OFF ? @"off" : (N48S.bound ? @"unbound" : @"unbound-never-seen-a-candidate"),
        @"reason": @(n48s_reason_name(N48S.sm.reason)), @"fresh": @(fresh), @"presents": @(N48S.sm.presents), @"drops": @(N48S.sm.drops), @"gpu_fail": @(N48S.sm.gpu_fail), @"stale": @(N48S.sm.stale), @"superseded": @(N48S.sm.superseded), @"multi_disp": @(atomic_load(&N48S.multi)),
        @"present_fail": @(N48S.sm.present_fail), @"latched": @(st.latched), @"replaced": @(st.replaced), @"repeats": @(st.repeats), @"refused": @(st.refused),
        @"watchdog_restores": @(st.watchdog_restores), @"frame_count": @(st.frame_count), @"vupdates": @(st.vupdates), @"disp_surfaces": @(N48S.ndisp), @"nonfinal_skipped": @(N48S.sm.nonfinal[1] + N48S.sm.nonfinal[2] + N48S.sm.nonfinal[3] + N48S.sm.nonfinal[4] + N48S.sm.nonfinal[5] + N48S.sm.nonfinal[6]), @"final_writes": @(N48S.sm.cls[0]) };
    NSMutableDictionary *md = [d mutableCopy];   // bundle 13/15: the HDMI instances' counters (x_* = the monitor B as in bundle 13; a_* = the monitor A)
    for (int xi = 1; xi <= 2; xi++) {
        n48xi_t *const X = &N48XI(xi); const char *pre = xi == 2 ? "x_" : "a_";
        #define XK(n) [NSString stringWithFormat:@"%s%s", pre, n]
        md[XK("enabled")] = @(X->enabled); md[XK("state")] = X->sm.state == N48DF_ACTIVE ? @"active" : X->sm.state == N48DF_OFF ? @"off" : @"unbound"; md[XK("reason")] = @(n48s_reason_name(X->sm.reason));
        md[XK("presents")] = @(X->sm.presents); md[XK("plan")] = @(X->plan_count); md[XK("inst_mismatch")] = @(X->xs.inst_mismatch); md[XK("inst_geom_mismatch")] = @(X->xs.inst_geom_mismatch); md[XK("recopy_noted")] = @(X->xs.recopy_noted); md[XK("recopy_done")] = @(X->xs.recopy_done);
        md[XK("keepalive_calls")] = @(X->xs.keepalive_calls); md[XK("stale_retry")] = @(X->xs.stale_retry); md[XK("gen")] = @(X->gen);
        #undef XK
    }
    md[@"x_plan_monb"] = @(N48XI(2).plan_count); md[@"m6_gen"] = @(N48S.m6.gen); md[@"m6_store_refused"] = @(N48S.m6.store_refused);
    pthread_mutex_unlock(&N48S.mu);
    return md;
}
NSDictionary *n48s_release_request(void) {
    pthread_mutex_lock(&N48S.mu);
    n48s_dp_control_stop_locked();
    uint64_t o[2] = { 0, 0 }; int rc = -1;
    for (int xi = 1; xi <= 2; xi++) if (N48XI(xi).sm.acquired) { N48XI(xi).sm.state = N48DF_OFF; n48x_do_release_locked(xi); }   // bundle 13/15: the HDMI instances' A go back first
    if (N48S.sm.acquired && N48S.fr) { if (!N48S.sm.released) { N48S.sm.released = 1; N48S.sm.state = N48DF_OFF; }
        if (N48S.timer) { dispatch_source_cancel(N48S.timer); N48S.timer = nil; }
        rc = N48S.fr(N48R.dev, o); N48LOG("scanout: release (requested) rc %d, verified %llu, plane MC after 0x%llx", rc, (unsigned long long)o[0], (unsigned long long)o[1]); }
    NSDictionary *d = @{ @"rc": @(rc), @"verified": @(o[0]), @"plane_mc": @(o[1]) };
    pthread_mutex_unlock(&N48S.mu);
    return d;
}

// ---------------------------------------------------------------------------------------------------------------
// AIR dump for the pipeline-creation overrides (NATIVE-S4-M10 "Shaders": cache miss -> /tmp/n48m/<sha256>.air).
// ---------------------------------------------------------------------------------------------------------------
NSString *n48_sha256hex(NSData *d) {
    unsigned char h[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(d.bytes, (CC_LONG)d.length, h);
    NSMutableString *s = [NSMutableString string];
    for (int i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) [s appendFormat:@"%02x", h[i]];
    return s;
}
// roadmap-4k160 Metal 40: a function that asks for the pipeline's sample count (air.get_num_samples; ANGLE's WebGL shaders do) is
// translated for that count, so its cache key is sha256("<sha>|rsc=<n>") while a render pipeline with rasterSampleCount n is being
// created (n48_tl_rsc, set by its initializer). Every other function keeps its plain sha (no cache change for anything else).
__thread uint32_t n48_tl_rsc;
void n48_rsc_scope_end(n48_rsc_scope *sc) { n48_tl_rsc = sc->prev; }
BOOL n48_needs_rsc(NSData *bc) { return bc.length && memmem(bc.bytes, bc.length, "air.get_num_samples", 19) != NULL; }
NSString *n48_rsc_key(NSString *sha, NSData *bc) {
    if (!sha || !n48_tl_rsc || !n48_needs_rsc(bc)) return sha;
    return n48_sha256hex([[NSString stringWithFormat:@"%@|rsc=%u", sha, n48_tl_rsc] dataUsingEncoding:NSUTF8StringEncoding]);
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
    n48b_flush(5);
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
