//
//  Navi48CorePresent.m — the DP private-copy path: early slot plan, plan and copy, CRC diagnostic, cross-queue log, luminance probe, completion, statistics.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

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
void n48pe_log_locked(void) {      // with the 10 s counters line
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
void n48s_crc_summary(void) {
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
                else if(rc==-ETIME&&!N48S.dpPause.m.fault&&!f.fault){
                    const uint64_t now_=n48_now();
                    sm->inflight[slot]=0;lateSkip=1;
                    if(n48dl_skip(&N48DL,now_)){
                        // (C2b) kext >= 0.0.810 skipped this frame (its GPU work was late behind another application's job, or
                        // retired only through an automatic recovery). Nothing was copied: the slot is free again, the output stays up.
                        if(n48dl_log_now(&N48DL))N48LOG("scanout: DP frame skipped by the kernel (late GPU work or a recovery), slot %d after %llu us; streak %llu, %llu skipped in all",
                            slot,(unsigned long long)dpfUs,(unsigned long long)N48DL.streak,(unsigned long long)N48DL.total);
                    }else{
                        // Recoverable soft-reset + bounded backoff instead of permanently latching N48DP_F_GPU_UNKNOWN.
                        const uint64_t prevStreak=N48DL.streak;
                        const uint64_t backoffNs=n48dl_soft_reset(&N48DL,now_);
                        sm->head=-1;sm->head_id=0;sm->carry_full=1;
                        N48S.dpBackoffUntilNs=now_+backoffNs;
                        n48s_dp_return_wait_locked("etime-backoff");
                        N48LOG("scanout: DP frames skipped for %llu s (%llu in streak): soft-reset #%llu, backing off %llu ms before resuming",
                            (unsigned long long)(N48DL_CAP_NS/1000000000ull),(unsigned long long)prevStreak,
                            (unsigned long long)N48DL.resets,(unsigned long long)(backoffNs/1000000ull));
                    }}
                else {n48s_dp_fault_locked(N48DP_F_GPU_UNKNOWN);rc=rc?:-EIO;}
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
