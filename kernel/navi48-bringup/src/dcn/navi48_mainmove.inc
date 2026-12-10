// roadmap-4k160 877 (H-B): the main display's cable moved to another DisplayPort connector (rules and the reasons: navi48_mainmove_pure.h).
// Included inside n48dcn after navi48_dp2_hotplug.inc. One op of the second link's engine (MAINMOVE<connector>): it runs under that engine's
// single-flight flags - which are also the 4K transition's flag, so no rate change runs beside it - with that engine's firmware-command ring,
// its checked writer and its report. No link training happens here: the watcher then starts the ordinary return to 60 Hz.
namespace dp2e {
// 10 Dec 2026: the trace of a move. 878 withdrew this move because its first hardware trial froze the machine and nothing said where. Every step is
// written BEFORE it is taken. First try (06:08 build): NVRAM with a forced sync - the trial at 06:15 froze the machine (panic: a spinlock timeout,
// some CPU answered no cross-call for 116 ms) and NO trace was in NVRAM at the next boot: either the freeze came before step 1 or the forced sync
// did not reach the flash (docs/SLEEP_S3.md: it is refused at some moments on this machine), and a firmware variable write is itself a candidate
// for the stall. So: no NVRAM write any more. Each step is one line appended to a FILE, written synchronously and flushed (survives a freeze as far
// as the drive does). Thread context only (the hot-plug watcher and its op, the want tick): file I/O sleeps.
constexpr const char *kMmTraceFile = "/Library/Logs/RDNA4/n48-mainmove-trace.txt";
uint32_t gMmCrumbs = 0, gMmCrumbFails = 0;
// n bytes appended to a file: synchronous write, then a flush. Thread context only.
bool mm_file_append(const char *path, const char *bytes, int n, int *orcOut, int *wrcOut, int *residOut, int *frcOut) {
    vfs_context_t ctx = vfs_context_create(nullptr);
    if (!ctx) { *orcOut = -1; return false; }
    vnode_t vp = NULLVP;
    int wrc = -1, frc = -1, resid = 0;
    const int orc = vnode_open(path, FWRITE | O_CREAT | O_APPEND | O_NOFOLLOW, 0644, 0, &vp, ctx);
    if (orc == 0 && vp != NULLVP) {
        wrc = vn_rdwr(UIO_WRITE, vp, (caddr_t)const_cast<char *>(bytes), n, 0, UIO_SYSSPACE, IO_NODELOCKED | IO_UNIT | IO_SYNC | IO_APPEND, vfs_context_ucred(ctx), &resid, vfs_context_proc(ctx));
        frc = VNOP_FSYNC(vp, MNT_WAIT, ctx);
        (void)vnode_close(vp, FWRITE, ctx);
    }
    vfs_context_rele(ctx);
    *orcOut = orc; *wrcOut = wrc; *residOut = resid; *frcOut = frc;
    return orc == 0 && wrc == 0 && frc == 0 && resid == 0;
}
void mm_crumb(const char *text) {
    N48LOG("DP main move trace: %s", text);
    char line[200];
    clock_sec_t sec = 0; clock_usec_t usec = 0; clock_get_calendar_microtime(&sec, &usec);
    const uint64_t ms = ::now_ns() / 1000000ull;
    int n = snprintf(line, sizeof(line), "%llu up %llu.%03llu: %s\n", (unsigned long long)sec, (unsigned long long)(ms / 1000ull), (unsigned long long)(ms % 1000ull), text);
    if (n <= 0) return;
    // Every line has the same length (padded with spaces): if the file system did not honour the append flag, a line would land on the previous one
    // exactly, and the file would still read as the LAST step.
    if (n > (int)sizeof(line) - 1) n = (int)sizeof(line) - 1;
    for (int i = n - 1; i < (int)sizeof(line) - 2; ++i) line[i] = ' ';
    n = (int)sizeof(line) - 1; line[n - 1] = '\n'; line[n] = 0;
    ++gMmCrumbs;
    int orc = 0, wrc = 0, frc = 0, resid = 0;
    if (!mm_file_append(kMmTraceFile, line, n, &orc, &wrc, &resid, &frc)) { ++gMmCrumbFails; N48LOG("DP main move trace: the line did NOT reach %s (open %d, write %d, left %d, flush %d)", kMmTraceFile, orc, wrc, resid, frc); }
}
// The black box (10 Dec 2026, after the 06:35 trial): the trace file showed the machine froze AFTER the dry run had ended, i.e. with no register of
// the move touched - something else reacts to the 4K on another connector, and the driver's log of those seconds died with the machine. From the
// moment the main connector loses its sink, a recorder thread takes every new log line (amd/n48log tap) every 20 ms and appends it to a file,
// written synchronously and flushed.
constexpr const char *kMmBoxFile = "/Library/Logs/RDNA4/n48-mainmove-box.txt";
constexpr uint64_t kMmBoxCap = 48ull * 1024ull * 1024ull;      // the recorder stops after this many bytes in one boot
volatile uint32_t gMmBoxStarted = 0;
char gMmBoxBuf[32u * 1024u];
// One heartbeat line: first a bare "hb n" (so a heartbeat that never comes back from its own register reads is visible), then the values.
// REAL connectors 0..2: the hot-plug status and the hot-plug interrupt control registers, the pin word; the links as the driver sees them.
static int mm_box_hb(char *out, int cap, uint32_t n) {
    uint32_t st[n48port::kDpConnectors], ic[n48port::kDpConnectors];
    const uint32_t seg2 = gDcn.seg[2];
    for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) { const Regs r = regs(conn_virt(i)); st[i] = rd(abs2(r.kHpdStatus)); ic[i] = rd(n48mm::hpd_int_control(seg2, conn_virt(i))); }
    const uint32_t y = rd(abs2(n48port::kHpdY));
    // the frame counters of OTG0 / OTG1 (do the pipes still scan?), the firmware ring's pointers, the display interrupts handled so far
    const uint32_t f0 = rd(abs2(0x1b4du)), f1 = rd(abs2(0x1b4du + 0x80u)), rp = rd(abs2(DCN41_DMCUB_INBOX1_RPTR)), wp = rd(abs2(DCN41_DMCUB_INBOX1_WPTR));
    const uint64_t ms = ::now_ns() / 1000000ull;
    return snprintf(out, (size_t)cap, "%llu.%03llu hb %u: hot-plug status %08x %08x %08x, interrupt control %08x %08x %08x, pins %08x; main %s on %u (exchange %u); second %s%s on %u; video holds display %u; busy %u/%u; frames %u / %u; firmware ring %x/%x; display interrupts %llu\n",
                    (unsigned long long)(ms / 1000ull), (unsigned long long)(ms % 1000ull), n, st[0], st[1], st[2], ic[0], ic[1], ic[2], y, dpWantLinkName(dpWantLink()),
                    main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port), (uint32_t)amdgpu::gPortSwap.on, gUp ? "up" : "down", gLinkLive ? " live" : "", gConnReal, vcnHoldsDisplay() ? 1u : 0u,
                    (uint32_t)__atomic_load_n(&gBusy, __ATOMIC_ACQUIRE), (uint32_t)__atomic_load_n(&gDpLtBusy, __ATOMIC_ACQUIRE), f0, f1, rp, wp, (unsigned long long)gDcn.dceEntries);
}
void mm_box_thread(void *, wait_result_t) {
    uint32_t fails = 0, tick = 0, hb = 0, stuckSaid = 0;
    uint64_t total = 0, last[64] = {};
    char line[640];
    const auto put = [&](const char *bytes, int n) { int a = 0, b = 0, c = 0, d = 0; if (n > 0) { if (!mm_file_append(kMmBoxFile, bytes, n, &a, &b, &c, &d)) ++fails; total += (uint64_t)n; } };
    while (!__atomic_load_n(&gHpStop, __ATOMIC_ACQUIRE) && fails < 5u && total < kMmBoxCap) {
        // 1. a CPU that sits in one register access (the same in-flight note at two looks 20 ms apart)
        for (unsigned c = 0; c < 64u; ++c) {
            const uint64_t v = amdgpu::gN48MmioSlot[c];
            if ((v & 0x80000000ull) && v == last[c] && stuckSaid < 64u) {
                ++stuckSaid;
                const uint64_t ms = ::now_ns() / 1000000ull;
                put(line, snprintf(line, sizeof(line), "%llu.%03llu REGISTER ACCESS STUCK: CPU slot %u has been in one %s of register 0x%x (dword index) for 20 ms or more (access %llu of that slot)\n",
                                   (unsigned long long)(ms / 1000ull), (unsigned long long)(ms % 1000ull), c, (v & 0x40000000ull) ? "WRITE" : "read", (uint32_t)(v & 0x3fffffffull), (unsigned long long)(v >> 32)));
            }
            last[c] = v;
        }
        // 2. the log lines since the last look
        const uint32_t n = amdgpu::n48_log_tap_take(gMmBoxBuf, sizeof(gMmBoxBuf));
        if (n) put(gMmBoxBuf, (int)n);
        // 3. the heartbeat, every 250 ms: the bare line reaches the file BEFORE the heartbeat's own register reads
        if (tick % 12u == 0u && gDcn.dev && __atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) {
            ++hb;
            put(line, snprintf(line, sizeof(line), "hb %u\n", hb));
            put(line, mm_box_hb(line, (int)sizeof(line), hb));
        }
        ++tick;
        IOSleep(20);
    }
    amdgpu::n48_log_tap(false);
    __atomic_store_n(&amdgpu::gN48MmioWatch, 0u, __ATOMIC_RELEASE);
    N48LOG("DP main move: black box OFF (%llu bytes written, %u failed write(s))", (unsigned long long)total, fails);
}
void mm_box_start() {
    if (!gMainMoveBox || __atomic_exchange_n(&gMmBoxStarted, 1u, __ATOMIC_ACQ_REL)) return;      // only with NVRAM navi48-mainmove = 2 (diagnosis)
    amdgpu::n48_log_tap(true);
    __atomic_store_n(&amdgpu::gN48MmioWatch, 1u, __ATOMIC_RELEASE);
    thread_t th = nullptr;
    if (kernel_thread_start(&mm_box_thread, nullptr, &th) != KERN_SUCCESS) { amdgpu::n48_log_tap(false); __atomic_store_n(&amdgpu::gN48MmioWatch, 0u, __ATOMIC_RELEASE); N48LOG("DP main move: the black box thread did not start"); return; }
    thread_deallocate(th);
    N48LOG("DP main move: black box ON: every log line from here goes to %s within 20 ms; a heartbeat every 250 ms; register accesses are watched", kMmBoxFile);
}
// The switch (NVRAM navi48-mainmove = 1, READ only); called once from the watcher's start. The first move of a boot is a DRY RUN (gMainMoveDry).
void mm_trace_boot() {
    bool on = false, box = false;
    if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
        if (OSObject *value = options->copyProperty("navi48-mainmove")) {
            const char *t = nullptr; unsigned n = 0;
            if (OSData *d = OSDynamicCast(OSData, value)) { t = static_cast<const char *>(d->getBytesNoCopy()); n = d->getLength(); }
            else if (OSString *s = OSDynamicCast(OSString, value)) { t = s->getCStringNoCopy(); n = s->getLength(); }
            // 1 = the move; 2 = the move AND the black box (every log line, a heartbeat and the register watch go to a file: diagnosis only)
            on = t && n >= 1u && (t[0] == '1' || t[0] == '2') && (n == 1u || t[1] == 0 || t[1] == ' ');
            box = on && t[0] == '2';
            value->release();
        }
        options->release();
    }
    gMainMoveSwitch = on ? 1u : 0u; gMainHp = on ? 1u : 0u; gMainMoveBox = box ? 1u : 0u;
    // 10 Dec 2026 07:39: the observe-only stage and the dry run answered their questions (neither the op's entry nor the rule freezes the machine;
    // the card stopped answering inside step 4 of the real move, fixed in navi48_mainmove_pure.h). The first event of a boot is the real move again.
    gMainMoveDry = 0u; gMainMoveObserve = 0u;
    N48LOG("DP main move: NVRAM navi48-mainmove %s: the watcher %s; the trace goes to %s", on ? "= 1" : "is not 1",
           on ? "MOVES the main display to another connector (trial)" : "stays off", kMmTraceFile);
    if (gDcn.owner) gDcn.owner->setProperty("Navi48,MainMoveSwitch", box ? "on, with the black box (diagnosis)" : on ? "on" : "off");
}
n48mm::Scratch gMmScratch;      // single flight under the engine's flags; never on the kernel stack
struct MmEnv {
    Ctx &c;
    uint32_t rd(uint32_t a) { return dp2e::rd(a); }
    uint32_t puts = 0;
    bool put(uint32_t a, uint32_t v) {      // one register to its image value; read back (a register that keeps status bits is only noted)
        if (!wr(c, a, v)) return false;
        const uint32_t b = dp2e::rd(a);
        ++puts;
        N48LOG("DP main move: write %u: register 0x%x <- 0x%08x, reads 0x%08x", puts, a, v, b);
        // All ones where another value was written, and the hot-plug pins read all ones too: the card no longer answers (07:39 on 10 Dec 2026).
        // Nothing can be repaired from here; the sequence stops at once so that the trace names the write that did it.
        if (b == 0xffffffffu && v != 0xffffffffu && dp2e::rd(abs2(n48port::kHpdY)) == 0xffffffffu) {
            char t[120]; snprintf(t, sizeof(t), "X THE CARD STOPPED ANSWERING after write %u (register 0x%x <- 0x%08x): the sequence stops", puts, a, v); mm_crumb(t);
            return false;
        }
        if (b != v) soft_note(c, a, b, v);
        return true;
    }
    bool tx(uint32_t real, bool on, uint32_t khz) {      // REAL numbers: the firmware is not behind the accessors' exchange
        mm_crumb(on ? "4 new encoder has its clocks (no root enable yet) and configuration; its transmitter goes ON next" : "2 old encoder's enables are off; its transmitter goes OFF next");
        dcn41_dmub_cmd cmd;
        if (on) dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)real, 1, 0, 4, khz, (uint8_t)(real + 1u), 0, 0, 0xf4, 0);
        else dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)real, 0, 0, 0, 0, (uint8_t)(real + 1u), 0, 0x13, 0xf4, 0);
        const bool sent = send(c, cmd, on ? 250u : 251u);
        if (on) mm_crumb(sent ? "4b transmitter ON was taken by the firmware; the symbol clock's root enable and the enables follow" : "4b the firmware REFUSED transmitter ON");
        return sent;
    }
    void flip(uint32_t newReal) {
        mm_crumb("3 old encoder is idle; the exchange flips to the new connector next");
        // The AUX line follows the transmitter (a regular board: the move is refused on any other, run_main_move)
        if (n48mm::exchange_on(newReal)) { amdgpu::gPortSwap.aux = newReal; amdgpu::gPortSwap.port = newReal; __atomic_store_n(&amdgpu::gPortSwap.on, 1u, __ATOMIC_RELEASE); }
        else { __atomic_store_n(&amdgpu::gPortSwap.on, 0u, __ATOMIC_RELEASE); amdgpu::gPortSwap.port = n48port::kHome; amdgpu::gPortSwap.aux = n48port::kHome; }
        dcn41_dmub_set_port(newReal);
        if (gUp) set_connector(gConnReal);
        ++gMainMoves;
    }
    void sleep_ms(uint32_t ms) { IOSleep(ms); }
};
// The rule alone, readable without the op (the watcher asks it first: a move that the rule refuses must not take the display from the video engine).
n48mm::Why mm_verdict(uint32_t newReal) {
    const bool on = amdgpu::gPortSwap.on != 0u;
    const uint32_t oldReal = main_real(on, amdgpu::gPortSwap.port), seg1 = gDcn.seg[1], seg2 = gDcn.seg[2];
    const bool movable = !gMainMoveDead && !dp2EngineTarget() && !amdgpu::gPortsIrregular && seg2 != 0u && amdgpu::gPortSwap.seg2 == seg2 && amdgpu::gPortSwap.seg1 == seg1 && amdgpu::gPortSwap.hi != 0u;
    const n48dpwant::Link link = dpWantLink();
    const bool live = link == n48dpwant::Link::Live160 || link == n48dpwant::Link::Live144 || link == n48dpwant::Link::Live120;
    const bool sOld = oldReal < n48port::kDpConnectors && hp_sense(oldReal), sNew = newReal < n48port::kDpConnectors && hp_sense(newReal);
    return n48mm::verdict(oldReal, newReal, gUp != 0u, gConnReal, live, sOld, sNew, movable);
}
bool run_main_move(Ctx &c, uint32_t newReal) {
    c.r->stage = 75;
    const bool on = amdgpu::gPortSwap.on != 0u;
    const uint32_t oldReal = main_real(on, amdgpu::gPortSwap.port), seg1 = gDcn.seg[1], seg2 = gDcn.seg[2];
    const n48dpwant::Link link = dpWantLink();
    const bool sOld = oldReal < n48port::kDpConnectors && hp_sense(oldReal), sNew = newReal < n48port::kDpConnectors && hp_sense(newReal);
    const n48mm::Why why = mm_verdict(newReal);
    N48LOG("DP main move: connector %u -> %u; main link %s; hot-plug old %u new %u; second link %s on %u; verdict %u", oldReal, newReal, dpWantLinkName(link), sOld, sNew, gUp ? "up" : "down", gConnReal, (uint32_t)why);
    if (why != n48mm::Why::Ok) return stop(c, N48DP2_LAYOUT, 70u + (uint32_t)why, 0, newReal, oldReal);
    { char t[96]; snprintf(t, sizeof(t), "1 move connector %u -> %u: the op is in, the verdict is ok%s", oldReal, newReal, gMainMoveDry ? " (DRY RUN: it ends here)" : "; the images are read next"); mm_crumb(t); }
    if (gMainMoveDry) {      // the first move of a boot changes nothing: it proves the watcher's rule, the op's entry and the trace on the card
        gMainMoveDry = 0u;
        mm_crumb("1d dry run ended: nothing was read or written; the real move follows after the watcher's pause (10 s)");
        return stop(c, N48DP2_LAYOUT, 78u, 0, newReal, oldReal);
    }
    MmEnv env{ c };
    n48mm::Result res{};
    const bool ok = n48mm::execute(env, seg1, seg2, oldReal, newReal, conn_virt(newReal), 810000u, gMmScratch, res);      // HBR3 x 4, as the live link had
    c.r->stage = 75u + res.stage;
    if (res.flipped && gDcn.owner) gDcn.owner->setProperty("Navi48,DpConnector", (uint64_t)newReal, 32);
    N48LOG("DP main move: %u encoder register(s) differ; sequence stage %u (5 = complete), mutated %u, exchange flipped %u (now %s, connector %u); back end enable 0x%x, video stream 0x%x; %s",
           res.moves, res.stage, res.mutated, res.flipped, amdgpu::gPortSwap.on ? "ON" : "off", main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port), res.be, res.vid,
           ok ? "done: the return to 60 Hz retrains the link" : res.mutated ? "STOPPED after it had changed something (no further move in this boot; restart if the picture does not return)" : "refused, nothing changed");
    if (!ok && res.mutated) gMainMoveDead = 1;
    { char t[80]; snprintf(t, sizeof(t), "5 move ended: %s, stage %u (5 = complete), back end 0x%x", ok ? "ok" : res.mutated ? "STOPPED after a change" : "refused", res.stage, res.be); mm_crumb(t); }
    // The new connector's AUX must pass the transport's boot-proof rules before the return to 60 Hz adopts the link: its guard reads
    // them at every step. In a boot without a sleep the firmware's words are still on every connector and the move passed. After a
    // wake only the then-main connector's words are written back (s3RoundPrep): a move to another connector met the reset words, the
    // return ended rc 3 in its first step and the 4K stayed black for the rest of the boot (10 Dec 2026, connector 0 -> 1 after a wake).
    // The same closing as the role swap's (roleSwapRoundPrep); then all rules are read once and the first failing one is named.
    if (ok && res.flipped) {
        const unsigned wrote = n48dpboot::close_aux_rules([](uint32_t o) { return dplt_rd2(o); }, [](uint32_t o, uint32_t want, uint32_t was) {
            dcn_wreg(&gDcn, gDcn.seg[2] + o, want);
            N48LOG("DP main move: boot-proof seg2+0x%x 0x%08x -> 0x%08x (reads 0x%08x)", o, was, want, dplt_rd2(o)); });
        uint32_t off = 0, val = 0;
        const int bad = n48dpboot::first_failing_rule([](uint32_t o) { return dplt_rd2(o); }, off, val);
        N48LOG("DP main move: boot-proof rules on the new connector: %u AUX word(s) written; %s (rule %d seg2+0x%x = 0x%08x)", wrote, bad < 0 ? "all pass" : "one FAILS", bad, off, val);
        { char t[96]; snprintf(t, sizeof(t), "5a link rules on the new connector: %u AUX word(s) written, %s", wrote, bad < 0 ? "all pass" : "one FAILS"); mm_crumb(t); }
    }
    if (!ok && !c.faulted) return stop(c, N48DP2_STATE, 80u + res.stage, 0, res.moves, res.mutated);
    return ok;
}
}   // namespace dp2e
