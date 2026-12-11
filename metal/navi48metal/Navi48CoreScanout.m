//
//  Navi48CoreScanout.m — display surfaces in video memory, plane binding, classification, write accounting, the lazy acquire, HDMI status and revoke.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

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
    static _Atomic uint64_t next236; static _Atomic int val236 = 1;
    { const uint64_t now_ = n48_now(); uint64_t nx_ = atomic_load_explicit(&next236, memory_order_relaxed);
      if (now_ >= nx_ && atomic_compare_exchange_strong(&next236, &nx_, now_ + 1000000000ull))
          atomic_store_explicit(&val236, access("/private/tmp/n48m-nobtcache236", F_OK) != 0 ? 1 : 0, memory_order_relaxed); }
    const BOOL cache = atomic_load_explicit(&val236, memory_order_relaxed) != 0;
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
void n48_scan_cc_counters(uint64_t *h, uint64_t *m, uint64_t *mm) {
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

BOOL n48s_status_locked(struct n48n_scan_status *st) {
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
    n48rw_poll_tick();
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
        static uint64_t lastWdr;
        if (N48S.st.watchdog_restores != lastWdr) { lastWdr = N48S.st.watchdog_restores; n48s_fmt_reset(); n48s_k10_invalidate(); }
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
BOOL n48s_acquire_locked(void) {
    if (N48S.sm.state != N48DF_UNBOUND) return N48S.sm.state == N48DF_ACTIVE;
    uint64_t cmc = 0, fc = 0;
    int rc = N48S.fa(N48R.dev, &cmc, &fc);
    if (rc) { char m[64]; snprintf(m, sizeof m, "scanout_acquire rc %d", rc); n48s_off_locked(N48DF_R_ERROR, m); return NO; }
    atomic_store(&n48s_fmt_fail, 0); n48s_fmt_reset(); n48s_k10_invalidate(); N48S.dpPollLastNs = 0;   // A new acquisition: the kernel's notes start at ARGB8888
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
BOOL n48x_status_locked(int inst, struct n48n_scan_status *st) {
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
void n48x_revoke_begin_locked(int inst, const char *why) {
    n48xi_t *const X = &N48XI(inst);
    if (X->revoke_pending || X->sm.state == N48DF_UNBOUND) return;
    X->revoke_pending = 1; X->revokes++;
    if (X->sm.state == N48DF_ACTIVE) X->sm.state = N48DF_OFF;            // planned no more (no release: the kernel has already restored A)
    N48LOG("scanout (instance %d, %s): TAKEN BACK by the kernel for a size change (%s); %d slot copy(ies) in flight; revoke #%llu", inst, n48x_desc((uint32_t)inst)->name, why,
           n48df_inflight_count(&X->sm), (unsigned long long)X->revokes);
    n48x_revoke_finish_locked(inst);
}
void n48x_revoke_finish_locked(int inst) {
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
int n48x_revoked_now_locked(int inst) {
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
BOOL n48x_acquire_locked(int inst) {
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
