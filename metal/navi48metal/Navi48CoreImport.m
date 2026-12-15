//
//  Navi48CoreImport.m — the IOSurface import cache, VRAM shadows, frame pacing, the live-import ledger, in-flight waits, one-shot command buffers.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"
#include "n48_shadowtoken.h"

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
void n48_imp_latch(void) {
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
void n48_imp_tick(void) {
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
// Application shared VRAM shadows from 4 MiB (matching WindowServer Metal 273 and kernel kShadowMinBytes = 4 MiB):
// WebKit/Chromium browser tiles (e.g. 2734x1024 = 10.7 MiB, 2734x672 = 7.0 MiB) previously bypassed shadows (< 16 MiB),
// rendering heavy blended passes directly over PCIe into uncached GTT (140-340 ms vs 0.25 ms in VRAM) and bumping the
// IOSurface seed every frame so WindowServer re-uploaded and opted out. Sharing the same 4 MiB VRAM shadow keeps both
// rendering and compositing in the 15 GiB VRAM-only high pool. Kill file: /private/tmp/n48m-noapp273.
static int n48a273_on(void) {
    if (n48_is_ws()) return 0;
    static _Atomic uint64_t next; static _Atomic int val = 1;
    const uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &(uint64_t){ nx }, now + 1000000000ull)) {
        const int v = access("/private/tmp/n48m-noapp273", F_OK) != 0;
        if (atomic_exchange(&val, v) != v || nx == 0) N48LOG("Metal 273-app: application shared VRAM shadows from 4 MiB: %s", v ? "ON" : "OFF (/private/tmp/n48m-noapp273)");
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
uint64_t n48sh_minb(void) { return (n48w273_on() || n48a273_on()) ? N48W273_MIN_BYTES : N48SH_MIN_BYTES; }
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
    // WindowServer announces; a kernel without the selectors refuses. Metal 289: every process asks (op 2 changes nothing for an application): out[2] = 1 is a
    // kernel that attaches a shadow only with its token (0.1.164). An older kernel leaves 0 and gets the 7-word call as before.
    if (N48SH.on) { const uint64_t in[3] = { 2, 0, 0 }; r = n48sh_kcall(49u, in, 3, o); if (r == 0) N48SH.tok = o[2] == 1ull; else if (N48SH.ws) N48SH.on = 0; }
    N48LOG("Metal 132 shadows: %s (RADV call %s, bo handle %s, VRAM-only memory type %d, kill file %s%s%s)%s", N48SH.on ? "ON" : "OFF", N48SH.call ? "yes" : "NO", N48SH.boh ? "yes" : "NO",
           N48SH.memType, N48_SHADOW_KILL, kill ? " PRESENT" : " absent", N48SH.test ? ", TEST creation allowed" : "",
           N48SH.ws ? (r == 0 ? "; WindowServer announced (kernel answered)" : "; WindowServer announce REFUSED by the kernel (older kernel?): off") : "");
    N48LOG("Metal 289 shadows: %s", N48SH.tok ? "a shadow is shared only with the token stored on its IOSurface (kernel 0.1.164 or later)" : "the kernel does not use tokens (before 0.1.164): shadows are found by surface number, as before");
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
    const int ws273 = n48w273_on() || n48a273_on();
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
        if (!e->split && e->sid == sid && e->w == w && e->h == h && e->bpr == bpr && e->pf == pf && e->alloc == alloc) { e->refs++; if (disp) e->disp = 1; pthread_mutex_unlock(&N48SH.mu); return e; }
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
    // Metal 289: the token this process reads ON the surface is its proof that it holds the surface (0 = none there: the kernel creates a new record).
    uint64_t tok = N48SH.tok ? n48sh_surface_token(s) : 0ull;
    uint64_t in[N48SH_BIND_WORDS] = { bo, sid, (uint64_t)w | ((uint64_t)h << 32), bpr, pf, alloc, 1ull | (N48SH.test ? 2ull : 0ull) };
    if (N48SH.tok) { in[6] |= N48SH_FLAG_TOKEN; n48sh_pack_token(tok, &in[3], &in[4]); }
    uint64_t o[4]; const int r = n48sh_kcall(48u, in, N48SH_BIND_WORDS, o);
    if (r == 0 && o[0] == 1 && N48SH.tok) {   // created: fetch the new record's token and store it on the surface at once, so the next holder attaches to THIS record
        const uint64_t tin[3] = { 4, bo, 0 }; uint64_t to[4];
        tok = n48sh_kcall(49u, tin, 3, to) == 0 ? to[0] : 0ull;
        n48sh_publish_token(s, tok);
    }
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
    e->knownSeed = (uint32_t)o[2]; e->knownValid = (int)o[3]; e->created = o[0] == 1; e->refs = 1; e->owner = (IOSurfaceRef)CFRetain(s); e->disp = disp; e->token = tok;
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
    const BOOL ok = o[1] && (uint32_t)o[0] == cur;
    // Metal 289, only on the slow path (an upload follows): if the surface now carries another token, this entry's record is not the one other holders share.
    if (!ok && e->token && !e->split) { const uint64_t t = n48sh_surface_token(e->owner); if (t && t != e->token) { e->split = 1; static _Atomic int sl; if (atomic_fetch_add(&sl, 1) < 8) N48LOG("Metal 289 shadows: IOSurface %u carries another shadow's token: new textures of it bind again (shadow %u stays for the textures that have it)", e->sid, e->rid); } }
    return ok;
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
void n48sh_tick(unsigned tick) {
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
static BOOL n48_webkit_gpu(void) {
    static int v = -1;
    if (v < 0) { const char *pn = getprogname(); v = (pn && !n48_is_ws() && (!strcmp(pn, "com.apple.WebKit.GPU") || !strncmp(pn, "com.apple.WebKit.GPU.", 21))) ? 1 : 0; }
    return v == 1;
}
// An IOSurface texture an Adobe application WRITES (shader write / render target) that gets no VRAM shadow (< 16 MiB, or a plane)
// takes path (b): an optimal VRAM image, uploaded at its first use in a command buffer and written back at the end, instead of path (a), a
// LINEAR image on the surface's system-memory pages. Premiere's export writes each 1080p frame for the hardware encoder into the NV12
// planes of a CVPixelBuffer (R8 / RG8 storage writes over PCIe): PixelFormatConvert_BGRA_4444_32f_To_YUV_420_..._BIPLANAR_8u took 20 ms
// a frame (76 % of the GPU; 17 min of 4K60 -> 37 min estimated). Kill file /private/tmp/n48m-nob199 (read once per process).
// WebKit GPU writable IOSurfaces >= 512 KiB without a shadow (e.g. 2734x48 = 524 KiB strips, < 4 MiB resized tiles, or shadow-table fallback)
// also take path (b) in VRAM instead of uncached GTT (kill file /private/tmp/n48m-nowkb199); < 512 KiB stays on path (a) + linopt.
BOOL n48b199_prefer_b(NSUInteger usage, uint64_t alloc) {
    static int off = -1; if (off < 0) off = access("/private/tmp/n48m-nob199", F_OK) == 0 ? 1 : 0;
    if (off || !(usage & (MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget)) || alloc >= N48SH_MIN_BYTES) return NO;
    if (n48_adobe_media_app()) return YES;
    static int wkOff = -1; if (wkOff < 0) wkOff = access("/private/tmp/n48m-nowkb199", F_OK) == 0 ? 1 : 0;
    return !wkOff && n48_webkit_gpu() && alloc >= (512ull << 10);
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
void n48_imp_report(unsigned tick) {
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
// This process's own in-flight use counts per surface: coalesces overlapping command buffers so only
// 0 -> 1 and 1 -> 0 transitions invoke kernel IOSurfaceIncrementUseCount / IOSurfaceDecrementUseCount.
// Overflow beyond 256 simultaneous distinct surfaces falls back to direct kernel inc/dec without losing balance.
#define N48UCO_CAP 256
static struct { pthread_mutex_t mu; struct { void *s; int n; } e[N48UCO_CAP]; } N48UCO = { .mu = PTHREAD_MUTEX_INITIALIZER };
static int n48_uco_get(void *s) { int n = 0; pthread_mutex_lock(&N48UCO.mu); for (int i = 0; i < N48UCO_CAP; i++) if (N48UCO.e[i].s == s) { n = N48UCO.e[i].n; break; } pthread_mutex_unlock(&N48UCO.mu); return n; }
void n48_uc_inc(void *s, void *c) {
    (void)c; CFRetain(s);
    pthread_mutex_lock(&N48UCO.mu);
    int freeI = -1, needKernel = 1;
    for (int i = 0; i < N48UCO_CAP; i++) {
        if (N48UCO.e[i].s == s) { N48UCO.e[i].n++; needKernel = 0; break; }
        if (freeI < 0 && !N48UCO.e[i].s) freeI = i;
    }
    if (needKernel && freeI >= 0) { N48UCO.e[freeI].s = s; N48UCO.e[freeI].n = 1; }
    if (needKernel) IOSurfaceIncrementUseCount((IOSurfaceRef)s);
    pthread_mutex_unlock(&N48UCO.mu);
    atomic_fetch_add(&N48LED.ucTake, 1);
}
void n48_uc_dec(void *s, void *c) {
    (void)c;
    pthread_mutex_lock(&N48UCO.mu);
    int needKernel = 1;
    for (int i = 0; i < N48UCO_CAP; i++) {
        if (N48UCO.e[i].s == s) {
            if (--N48UCO.e[i].n > 0) needKernel = 0;
            else { N48UCO.e[i].s = NULL; N48UCO.e[i].n = 0; }
            break;
        }
    }
    if (needKernel) IOSurfaceDecrementUseCount((IOSurfaceRef)s);
    pthread_mutex_unlock(&N48UCO.mu);
    CFRelease(s);
    atomic_fetch_add(&N48LED.ucRelease, 1);
}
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
static struct { _Atomic uint64_t next, waits, ranOut, stale, waitedUs, checks; _Atomic int off, latched, on; } N48RW;
void n48rw_poll_tick(void) {
    const int on = access("/private/var/tmp/n48m-readwait", F_OK) == 0 ? 1 : 0;
    atomic_store_explicit(&N48RW.on, on, memory_order_relaxed);
    atomic_store_explicit(&N48RW.off, on ? 0 : 1, memory_order_relaxed);
    atomic_store_explicit(&N48RW.latched, 1, memory_order_release);
}
BOOL n48rw_active(void) {
    if (!atomic_load_explicit(&N48RW.latched, memory_order_acquire)) n48rw_poll_tick();
    return atomic_load_explicit(&N48RW.on, memory_order_relaxed) == 1;
}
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
void n48_led_report(unsigned tick) {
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
