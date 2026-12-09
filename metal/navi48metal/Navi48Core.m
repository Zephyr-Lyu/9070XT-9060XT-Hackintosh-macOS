//
//  Navi48Core.m — process setup: logging, quirks, the Metal 4 marker, admission, the load policy.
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
struct n48dl N48DL;   // under N48S.mu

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
int n48_stderr_mute(void) {
    if (n48_stderr_on()) return -1;
    fflush(stderr);
    const int saved = dup(STDERR_FILENO); if (saved < 0) return -1;
    const int nul = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (nul < 0) { close(saved); return -1; }
    if (dup2(nul, STDERR_FILENO) < 0) { close(nul); close(saved); return -1; }
    close(nul);
    return saved;
}
void n48_stderr_unmute(int saved) {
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
kern_return_t n48_nub_entry(io_registry_entry_t port, io_registry_entry_t *nub) {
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
