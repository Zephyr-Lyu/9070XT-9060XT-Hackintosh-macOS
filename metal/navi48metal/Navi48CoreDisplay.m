//
//  Navi48CoreDisplay.m — display surface rules (hold, 10-bit, HDR, final pass), the HDMI instances' geometry and selectors, the IOSurface -> display table, DP pause and control.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

struct N48H_s N48H;   // switch state (atomics); counters are written by the present queue under N48S.mu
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
int n48s_10bit_on(void) {
    static _Atomic int v; int x = atomic_load(&v);
    if (!x) { char b[16] = ""; x = (access("/private/tmp/n48m-no10bit", F_OK) != 0 && n48s_fb_string(CFSTR("RDNA4,HDRSwitch"), b, sizeof b) && (atoi(b) & 128)) ? 1 : 2; atomic_store(&v, x); }
    return x == 1;
}
// The Metal 227 rule in SDR too (main monitor): a composite presents only into a surface a final pass has targeted (since that id
// was last identified). In a scaled HiDPI mode a WORKING surface (the large composite CoreDisplay scales down) inherited the id of a former
// scanout surface that the kernel's table still maps to the pipe: its unfinished composites (window by window) were presented = glass sidebars
// fading / missing on hover (29 Nov 2026), fixed only by a mode change. Kill file /private/tmp/n48m-nofinalrule235 (looked at once a second).
int n48s_finalrule235(void) {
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
int n48s_hold238(void) { static _Atomic uint64_t next; static _Atomic int val = 1; return n48s_file238("/private/tmp/n48m-nohold238", &next, &val); }
_Atomic uint64_t n48s_dropsup_n, n48s_dropsup_frames, n48s_hold238_n, n48s_hold238_sup;   // Metal 238 counters (10 s line)
int n48s_head239(void) { static _Atomic uint64_t next; static _Atomic int val = 1; return n48s_file238("/private/tmp/n48m-nohead239", &next, &val); }
_Atomic uint64_t n48s_head239_n;   // WindowServer command buffers begun with the full barrier
// Is macOS in HDR mode on the main monitor (asked at most every 300 ms; no lock held).
int n48s_hdr_wanted(void) {
    static _Atomic uint64_t next; static _Atomic int val;
    uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 300000000ull)) {
        char b[8] = ""; const int nw = (n48s_fb_string(CFSTR("RDNA4,HDRWanted"), b, sizeof b) && !strcmp(b, "on")) ? 1 : 0;
        if (atomic_exchange(&val, nw) != nw) n48s_k10_invalidate();
    }
    return atomic_load(&val);
}

struct N48S_s N48S = { .mu = PTHREAD_MUTEX_INITIALIZER, .smu = PTHREAD_MUTEX_INITIALIZER };
struct N48X_s N48X;   // N48X.i[inst]
struct N48XG_s N48XG;   // The instance-geometry table's state (gen counts changes of n48x_descs[]); all under N48S.mu
// Metal 251 switch: /private/tmp/n48m-nomissask251 (looked at once a second) = the behaviour of Metal 250.
int n48x_missask251(void) {
    static _Atomic uint64_t next; static _Atomic int val = 1;
    uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) atomic_store(&val, access("/private/tmp/n48m-nomissask251", F_OK) != 0);
    return atomic_load(&val);
}
// Metal 252 (5 Dec 2026, a tester's RX 9060 XT: the HDMI monitor's 800x600 and 640x480 stayed black). The classifier's cheap prefilter took nothing below 1024 x 600, so a display
// surface of a smaller mode was never a candidate and its monitor kept the cleared console buffer. The kernel builds planes from 640 x 480 up (n48d1_geom_make), and the
// geometry table (n48x_geom_plausible) holds them. In WindowServer the floor is now the kernel's; other processes keep 1024 x 600 (they never own a display).
// Kill file /private/tmp/n48m-nosmall252 = the floor before 252.
int n48s_small252(void) {
    static _Atomic uint64_t next; static _Atomic int val = 1;
    if (!n48_is_ws()) return 0;
    uint64_t now = n48_now(), nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) atomic_store(&val, access("/private/tmp/n48m-nosmall252", F_OK) != 0);
    return atomic_load(&val);
}
// Existing keepalive timer only. Publish even if STATUS is BUSY; no extra driver
// call, timer, allocation or lock. A final snapshot survives timer cancellation.
void n48s_busy_trace_summary_locked(int final) {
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
int n48x_present_result(int inst, n48df_t *sm, int rc) {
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
uint32_t n48x_onmask_locked(void) { uint32_t m = 0; for (int i = 1; i <= 2; i++) if (N48XI(i).enabled && N48XI(i).sm.state != N48DF_OFF) m |= 1u << i; return m; }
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
uint32_t n48x_geom_refresh_locked(uint32_t may_mask, const char *why) {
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
uint32_t n48x_unbound_mask_locked(void) { uint32_t m = 0; for (int i = 1; i <= 2; i++) if (N48XI(i).enabled && N48XI(i).sm.state == N48DF_UNBOUND) m |= 1u << i; return m; }
// the raw selector calls (N48S.mu held by the caller; every one returns 0 or -errno)
int n48x_k_acquire(int inst, uint64_t o[5], uint32_t *nout) {
    const uint64_t in[2] = { (uint64_t)inst, 0 }; uint32_t no = 5; *nout = 0;
    int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_ACQUIRE, in, 2, NULL, 0, o, &no, NULL, NULL);
    if (n48x_acquire_retry4(inst, rc)) { no = 4; rc = N48X.call(N48R.dev, N48N_SEL_SCANX_ACQUIRE, in, 2, NULL, 0, o, &no, NULL, NULL); }   // a 0.0.661 kernel answers four words only (the monitor B may fall back, and ONLY after the five-word shape was refused (-EINVAL), R-S2; the monitor A never)
    if (rc) return rc;
    if (no != 4 && no != 5) return -EIO;
    *nout = no; return 0;
}
int n48x_k_register(int inst, VkDeviceMemory mem, uint32_t pitch, uint32_t w, uint32_t h, uint32_t *slot, uint64_t *mc) {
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
_Atomic uint8_t n48s_kfmt[N48N_SCAN_MAX_SLOTS];
static _Atomic uint64_t n48s_kfmt_ns[N48N_SCAN_MAX_SLOTS];
_Atomic int n48s_fmt_fail;
void n48s_fmt_reset(void) {
    for (unsigned k_ = 0; k_ < N48N_SCAN_MAX_SLOTS; k_++) {
        atomic_store_explicit(&n48s_kfmt[k_], 0, memory_order_relaxed);
        atomic_store_explicit(&n48s_kfmt_ns[k_], 0, memory_order_relaxed);
    }
}
void n48s_fmt_note(int slot, uint64_t sid) {
    if (slot < 0 || slot >= (int)N48N_SCAN_MAX_SLOTS || !N48X.call) return;
    const uint8_t f = atomic_load(&n48s_slotfmt[slot]) == 10 ? 10 : 8;
    const uint8_t prev = atomic_load(&n48s_kfmt[slot]);
    if (f == 8 && prev != 10) return;
    const uint64_t now = n48_now();
    if (f == 10 && prev == 10) {
        const uint64_t last = atomic_load_explicit(&n48s_kfmt_ns[slot], memory_order_relaxed);
        if (last && now >= last && now - last < 1000000000ull) return;   // refresh 10-bit note at most once/s unless reset by acquire/pause/restore
    }
    if (atomic_load(&n48s_fmt_fail) >= 8) return;   // a kernel without the note (<= 0.0.996): stop asking
    const uint64_t in[3] = { 0, sid, 0x100ull | (f == 10 ? 1ull : 0ull) }; uint64_t o[3] = { 0, 0, 0 }; uint32_t no = 3;
    const int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_PRESENT, in, 3, NULL, 0, o, &no, NULL, NULL);
    if (rc == 0) {
        atomic_store(&n48s_fmt_fail, 0);
        atomic_store_explicit(&n48s_kfmt_ns[slot], now, memory_order_relaxed);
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
static _Atomic int n48s_q277_val = -1;
static _Atomic uint64_t n48s_q277_until;
void n48s_k10_invalidate(void) { atomic_store_explicit(&n48s_q277_until, 0, memory_order_release); }
// 1: the kernel lets a 10-bit frame go to the DP plane now; 0: copy ARGB8888 (it said so); -1: no answer (an older kernel, not acquired).
// Cached 100 ms when steady 10-bit OK, 20 ms while held, and invalidated on DP pause/return/resume/acquire/HDR transitions.
int n48s_k10ok_277(void) {
    if (!N48X.call) return -1;
    const uint64_t now = n48_now();
    const uint64_t until = atomic_load_explicit(&n48s_q277_until, memory_order_acquire);
    if (until && now < until) {
        const int cv = atomic_load_explicit(&n48s_q277_val, memory_order_relaxed);
        if (cv >= 0) return cv;
    }
    if (atomic_load(&n48s_q277_fail) >= 8 && now < atomic_load(&n48s_q277_retry)) return -1;   // 8 refusals in a row: ask again only every 10 s
    const uint64_t in[3] = { 0, 0, 0x200 }; uint64_t o[3] = { 0, 0, 0 }; uint32_t no = 3;
    const int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_PRESENT, in, 3, NULL, 0, o, &no, NULL, NULL);
    if (rc || no != 3) {
        atomic_store_explicit(&n48s_q277_until, 0, memory_order_release);
        const int k = atomic_fetch_add(&n48s_q277_fail, 1) + 1;
        if (k >= 8) atomic_store(&n48s_q277_retry, now + 10000000000ull);
        static _Atomic int fl; if (atomic_fetch_add(&fl, 1) < 8) N48LOG("Metal 277: the kernel did not answer the 10-bit question (rc %d, %u words; %d in a row): Metal 229's rule for this frame", rc, no, k);
        return -1;
    }
    atomic_store(&n48s_q277_fail, 0);
    const int ok = o[0] == 10 ? 1 : 0, code = ok ? 0 : (int)(o[2] & 7) + 8;
    atomic_store_explicit(&n48s_q277_val, ok, memory_order_relaxed);
    atomic_store_explicit(&n48s_q277_until, now + (ok ? 100000000ull : 20000000ull), memory_order_release);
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
int n48x_k_present(int inst, uint32_t slot, uint64_t o[3]) { const uint64_t in[3] = { (uint64_t)inst, slot, 0 }; uint32_t no = 3; return N48X.call(N48R.dev, N48N_SEL_SCANX_PRESENT, in, 3, NULL, 0, o, &no, NULL, NULL) ?: (no == 3 ? 0 : -EIO); }
int n48x_k_status(int inst, struct n48n_scan_status *st, uint64_t o[4]) {
    const uint64_t in[1] = { (uint64_t)inst }; uint32_t no = 4; size_t sz = sizeof *st; memset(st, 0, sizeof *st);
    const int rc = N48X.call(N48R.dev, N48N_SEL_SCANX_STATUS, in, 1, NULL, 0, o, &no, st, &sz);
    return rc ?: (sz == sizeof *st && no == 4 ? 0 : -EIO);
}
static int n48x_k_release(int inst, uint64_t o[2]) { const uint64_t in[1] = { (uint64_t)inst }; uint32_t no = 2; return N48X.call(N48R.dev, N48N_SEL_SCANX_RELEASE, in, 1, NULL, 0, o, &no, NULL, NULL) ?: (no == 2 ? 0 : -EIO); }
// Release instance `inst` (the kernel puts A back, polled and verified) and stop presenting to it. Idempotent. N48S.mu held.
void n48x_do_release_locked(int inst) {
    n48xi_t *const x = &N48XI(inst); const n48x_desc_t *const d = n48x_desc((uint32_t)inst);
    if (N48X.call && x->sm.acquired && !x->sm.released) {
        x->sm.released = 1; uint64_t o[2] = { 0, 0 }; const int rc = n48x_k_release(inst, o);
        N48LOG("scanout (instance %d, %s): release rc %d, restore of A verified %llu, plane MC after 0x%llx", inst, d ? d->name : "?", rc, (unsigned long long)o[0], (unsigned long long)o[1]);
    }
    if (x->sm.state == N48DF_ACTIVE) x->sm.state = N48DF_OFF;   // a released instance presents nothing more (the DP failing closed takes the HDMI displays with it)
}
static void n48x_release_all_locked(void) { for (int i = 1; i <= 2; i++) n48x_do_release_locked(i); }
// Fail closed: THAT instance only. The DP and the other display are never touched.
void n48x_off_locked(int inst, int reason, const char *why) {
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
void n48s_m6_refresh_async(void) {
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
void n48s_m6_skip_locked(int slot, uint32_t sid, int plan, n48df_t *sm) {   // bundle 13: the machine of the frame's instance
    const int v = n48m6_final_peek(&N48S.m6, sid);
    (void)n48m6_final_count(&N48S.m6, sid, (plan == N48M6_C_DROP || plan == N48X_C_DROP) ? N48M6_SKIP_UNKNOWN : v);
    n48df_skip_content(sm, slot);
    static int lg; if (lg < 12) { lg++; N48LOG("m6: frame for IOSurface %u NOT presented (%s)", sid, plan == N48M6_C_DROP ? "the kernel has not seen it on any pipe (or the table stayed stale)" : v == N48M6_SKIP_OTHER ? "the kernel maps it to another display" : "the kernel saw it on two pipes: AMBIGUOUS"); }
}
void n48_m6_report(void) {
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

const char *n48s_reason_name(int r) {
    static const char *n[] = { "none/released-on-request", "kill-file", "missing-export", "ENOSYS", "plane-geometry", "scanout-error", "plane-lost", "slot-alloc" };
    return r >= 0 && r < (int)(sizeof n / sizeof n[0]) ? n[r] : "?";
}
BOOL n48s_testmode(void) { const char *e = getenv("N48M_TEST_DISPFLIP"); return n48_allow() && e && !strcmp(e, "1"); }

// DP pause is negotiated only on a kernel advertising the private protocol.
// A kernel without that capability keeps the existing producer/timer path.
static int n48s_dp_call_locked(uint64_t op, const n48dp_msg *in, n48dp_msg *out) {
    if (!N48X.call) return -ENOSYS;
    uint32_t no=0; size_t sz=sizeof *out;
    memset(out,0,sizeof *out);
    int rc=N48X.call(N48R.dev,N48DP_SELECTOR,&op,1,in,sizeof *in,NULL,&no,out,&sz);
    return rc ?: ((no==0 && sz==sizeof *out) ? 0 : -EIO);
}
struct n48dpf_request n48s_dp_frame_request_locked(uint32_t slot,uint64_t ticket){
    const n48dp_msg *m=&N48S.dpPause.m;
    return (struct n48dpf_request){.version=N48DPF_VERSION,.size=sizeof(struct n48dpf_request),
      .epoch=m->epoch,.session=m->session,.generation=m->generation,.request=m->request,.ticket=ticket,.slot=slot};
}
// PRESENT is intentionally called WITHOUT N48S.mu: HDMI planning/completion
// can continue during the bounded native/GFX/SDMA wait.
int n48s_dp_frame_call(uint64_t op,const struct n48dpf_request *in,struct n48dpf_reply *out){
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
void n48s_dp_control_stop_locked(void) {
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
void n48s_dp_return_wait_locked(const char *why) {
    if (!N48S.dpFrameActive || !N48S.dpPause.enabled || N48S.dpPause.m.fault) return;
    if (!N48S.dpReturnWait) N48LOG("scanout: private frames paused by the kernel (%s); waiting, no fault", why);
    N48S.dpReturnWait=1; N48S.dpPause.paused=1; N48S.dpPollLastNs=0;
    n48s_k10_invalidate(); n48s_fmt_reset();
}
BOOL n48s_dp_poll_locked(void) {
    n48dp_producer *p=&N48S.dpPause;
    if (!p->enabled) return YES;
    if (p->m.fault) { n48s_dp_fault_locked(p->m.fault); return NO; }
    const uint64_t now0=n48_now();
    // In steady active private-frame operation, coalesce redundant per-frame polls within 50 ms.
    // Any paused, return-wait, fault, or non-private-frame state always polls the kernel immediately.
    if (N48S.dpFrameActive && !N48S.dpReturnWait && !p->paused && N48S.dpPollLastNs && now0 >= N48S.dpPollLastNs && now0 - N48S.dpPollLastNs < 50000000ull)
        return YES;
    n48dp_msg out;
    if (n48s_dp_call_locked(N48DP_POLL,&p->m,&out)) { N48S.dpPollLastNs=0; n48s_dp_fault_locked(N48DP_F_PROTOCOL); return NO; }
    if (N48S.dpFrameActive) {
        // Kernel ACK remains sticky while the typed private-copy channel is live.
        // RESUMED with the same token is the kernel's completed return to the single surface. Leave the private
        // channel; observe() accepts RESUMED only from a paused, ACKed producer, and a resume starts a full copy.
        if (n48dp_token(&p->m,&out)&&out.phase==N48DP_RESUMED&&!out.fault&&out.flags==N48DP_CAP_PROTOCOL&&!out.reserved) {
            N48S.dpFrameActive=0; N48S.dpReturnWait=0; N48S.dpBackoffUntilNs=0; N48S.dpPollLastNs=0; p->paused=1;
            n48s_k10_invalidate(); n48s_fmt_reset();
            if (n48dp_producer_observe(p,&out,n48_now())) {
                N48S.sm.head=-1; N48S.sm.head_id=0; N48S.sm.carry_full=1;
                N48LOG("scanout: the kernel returned the display to the single surface; legacy presents resume with a full copy");
            }
            if (p->m.fault) n48s_dp_fault_locked(p->m.fault);
            return !p->paused && !p->m.fault;
        }
        if (!n48dp_token(&p->m,&out)||out.phase!=N48DP_ACKED||out.fault||out.flags!=N48DP_CAP_PROTOCOL||out.reserved) {
            N48S.dpPollLastNs=0; n48s_dp_fault_locked(N48DP_F_PROTOCOL);
        } else if (N48S.dpReturnWait) {
            const uint64_t now_=n48_now();
            if (N48S.dpBackoffUntilNs && now_ < N48S.dpBackoffUntilNs) return !p->paused && !p->m.fault;
            N48S.dpBackoffUntilNs=0;
            struct n48dpf_request q=n48s_dp_frame_request_locked(0,0);struct n48dpf_reply f;
            if(n48s_dp_frame_call(N48DPF_STATUS,&q,&f)) n48s_dp_fault_locked(N48DP_F_PROTOCOL);
            else if(f.active){   // the private channel is live again: the refused frame is gone, repaint everything
                N48S.dpReturnWait=0;p->paused=0;N48S.dpPollLastNs=now_;
                N48S.sm.head=-1;N48S.sm.head_id=0;N48S.sm.carry_full=1;
                n48s_k10_invalidate(); n48s_fmt_reset();
            }
        } else {
            N48S.dpPollLastNs=now0;
        }
        return !p->paused && !p->m.fault;
    }
    if (n48dp_producer_observe(p,&out,n48_now())) {
        N48S.sm.head=-1; N48S.sm.head_id=0; N48S.sm.carry_full=1; // resume starts a full copy
        n48s_k10_invalidate(); n48s_fmt_reset();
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
            N48S.dpFrameActive=1;p->paused=0;N48S.dpPollLastNs=n48_now();
            N48S.sm.head=-1;N48S.sm.head_id=0;N48S.sm.carry_full=1;
            n48s_k10_invalidate(); n48s_fmt_reset();
        }
    }
    if (p->m.fault) n48s_dp_fault_locked(p->m.fault);
    return !p->paused && !p->m.fault;
}
void n48s_dp_attach_locked(void) {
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
        // Throttle steady-active background polls to 100 ms; keep 20 ms responsiveness during pause/return/handshake.
        const BOOL steady = N48S.dpFrameActive && !N48S.dpReturnWait && !N48S.dpPause.paused;
        const uint64_t now_ = n48_now();
        if (!steady || !N48S.dpPollLastNs || now_ < N48S.dpPollLastNs || now_ - N48S.dpPollLastNs >= 100000000ull)
            (void)n48s_dp_poll_locked();
    } else n48s_dp_control_stop_locked();
    pthread_mutex_unlock(&N48S.mu);
}
void n48s_dp_control_start_locked(void) {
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
void n48s_do_release_locked(void) {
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
void n48s_off_locked(int reason, const char *why) {
    int rel = n48df_fail(&N48S.sm, reason);
    N48LOG("scanout: FAIL CLOSED / OFF (%s): %s", n48s_reason_name(reason), why);
    if (rel) n48s_do_release_locked();
}
