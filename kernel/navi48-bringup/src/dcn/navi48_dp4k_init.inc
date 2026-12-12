// Generic 4K high-refresh DP 1.4 + FEC + DSC 1.2 + ODM 2:1 boot promotion and initialization.
// Included inside namespace n48dcn right after navi48_main_rate.inc.
namespace {
struct Dp4kAux {
    static bool rd(void *, uint32_t off, uint32_t *v) {
        if (!(off == 0x16ce || off == 0x16cf || off == 0x16d0 || off == 0x16d1 || off == 0x16d2 || off == 0x16d4)) return false;
        *v = dplt_rd2(off);
        return *v != 0xffffffffu;
    }
    static bool wr(void *, uint32_t off, uint32_t v) {
        if (!(off == 0x16cf || off == 0x16d0 || off == 0x16d1 || off == 0x16d4) || !gDcn.dev) return false;
        const uint32_t a = gDcn.seg[2] + off;
        if (!dcn41_allow_write(&gDcn.allow, a, v, "dp4k-aux-probe")) return false;
        return dpvWrite(a, v);
    }
    static bool ok(void *) { return gDcn.dev && gDcn.armed && !__atomic_load_n(&gTrialClosing, __ATOMIC_ACQUIRE); }
    static void wait(void *, uint32_t us) { IODelay(us); }
};

static bool dp4kEnsureAuxPad() {
    if (!gDcn.dev || !gDcn.armed) return false;
    const uint32_t mask = dplt_rd2(n48dpboot::kDdc2Mask), ctl = dplt_rd2(n48dpboot::kAuxCtrl5);
    uint32_t want = 0;
    const auto step = n48dpboot::aux_pad_step(mask, ctl, want);
    if (step == n48dpboot::PadBad) return false;
    if (step == n48dpboot::PadClear) {
        const uint32_t a = gDcn.seg[2] + n48dpboot::kAuxCtrl5;
        if (!dcn41_allow_write(&gDcn.allow, a, want, "dp4k-aux-pad") || !dpvWrite(a, want)) return false;
        if (dplt_rd2(n48dpboot::kAuxCtrl5) != want) return false;
    }
    return true;
}

struct Dp4kSinkCaps {
    uint8_t base[16]{}, ext[16]{}, dsc[16]{}, fec[1]{}, lttpr[4]{};
    uint8_t mst = 0, power = 0;
    bool haveExt = false;
};

static bool dp4kReadSink(Dp4kSinkCaps &out) {
    out = Dp4kSinkCaps{};
    if (!dp4kEnsureAuxPad()) return false;
    const dcn41_aux1_io io{ nullptr, Dp4kAux::rd, Dp4kAux::wr, Dp4kAux::ok, Dp4kAux::wait };
    auto rd = [&](uint32_t addr, uint8_t *p, unsigned n) {
        dcn41_aux1_state st{};
        const auto rc = dcn41_aux1_transfer(&io, &st, true, false, addr, p, n);
        if (rc != DCN41_AUX_OK) {
            if (st.engine_held) {
                uint32_t arb = 0;
                if (Dp4kAux::rd(nullptr, 0x16d0, &arb)) (void)Dp4kAux::wr(nullptr, 0x16d0, (arb & ~0x30000u) | 0x20000u);
            }
            return false;
        }
        return true;
    };
    if (!rd(0x000, out.base, 16)) return false;
    out.haveExt = (out.base[0x0e] & 0x80u) != 0u;
    if (out.haveExt && !rd(0x2200, out.ext, 16)) return false;
    return rd(0x060, out.dsc, 16) && rd(0x090, out.fec, 1) && rd(0x111, &out.mst, 1) &&
           rd(0x600, &out.power, 1) && rd(0xf0000, out.lttpr, 4);
}

static bool dp4kQualifySinkCaps(const Dp4kSinkCaps &s, uint32_t checkPixelKhz, n48dplt::Waits &waits, n48dp4k::RxCheck *whyOut, bool log) {
    const auto chk = n48dp4k::qualify_sink(s.base, s.haveExt ? s.ext : nullptr, s.dsc, s.fec, s.mst, s.power, s.lttpr, checkPixelKhz, waits);
    if (whyOut) *whyOut = chk;
    if (log) {
        N48LOG("dp4k: sink probe (check %u kHz): rc %u; base %02x %02x %02x %02x 0x0e=%02x; ext %02x %02x %02x %02x; dsc %02x %02x sl=%02x bpp=%02x%02x thr=%02x sw=%02x; fec %02x mst %02x pwr %02x lttpr %02x%02x%02x%02x; waits %u/%u us",
               checkPixelKhz, (unsigned)chk, s.base[0], s.base[1], s.base[2], s.base[3], s.base[0x0e],
               s.haveExt ? s.ext[0] : 0u, s.haveExt ? s.ext[1] : 0u, s.haveExt ? s.ext[2] : 0u, s.haveExt ? s.ext[3] : 0u,
               s.dsc[0], s.dsc[1], s.dsc[4], s.dsc[8], s.dsc[7], s.dsc[11], s.dsc[12], s.fec[0], s.mst, s.power,
               s.lttpr[0], s.lttpr[1], s.lttpr[2], s.lttpr[3], waits.cr_us, waits.eq_us);
    }
    return chk == n48dp4k::RxCheck::Ok;
}

static bool dp4kProbeSink(uint32_t checkPixelKhz, n48dplt::Waits &waits, n48dp4k::RxCheck *whyOut, Dp4kSinkCaps *capsOut = nullptr) {
    if (whyOut) *whyOut = n48dp4k::RxCheck::SinkCaps;
    Dp4kSinkCaps s{};
    if (!dp4kReadSink(s)) return false;
    if (capsOut) *capsOut = s;
    return dp4kQualifySinkCaps(s, checkPixelKhz, waits, whyOut, true);
}

static bool dp4kWantQuery(uint32_t *wantId, uint32_t *changes, uint64_t *changedAtNs) {
    if (!wantId || !changes || !changedAtNs) return false;
    auto *q = IONew(n48mainrates::Msg, 1), *r = IONew(n48mainrates::Msg, 1);
    bool ok = false;
    if (q && r) {
        *q = n48mainrates::Msg{};
        q->op = n48mainrates::OpWant;
        if (main_call(*q, *r) && r->wanted >= 1u && r->wanted <= n48mainrates::kMaxRows) {
            *wantId = r->wanted;
            *changes = r->changes;
            *changedAtNs = r->changedAtNs;
            ok = true;
        }
    }
    if (q) IODelete(q, n48mainrates::Msg, 1);
    if (r) IODelete(r, n48mainrates::Msg, 1);
    return ok;
}

static void dp4kOnLive(uint32_t hz) {
    if (!dp4kActive()) return;
    if (hz == 0u) {
        __atomic_store_n(&gDp4k->liveHz, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&gDp4k->liveRateId, 1u, __ATOMIC_RELEASE);
        main_publish_now(1u, gDp4k->modes.rows[0].milliHz);
        return;
    }
    const auto *row = dp4kFindHz(hz);
    const uint32_t id = row ? row->id : 1u;
    const uint32_t mhz = row ? row->milliHz : hz * 1000u;
    __atomic_store_n(&gDp4k->liveHz, hz, __ATOMIC_RELEASE);
    __atomic_store_n(&gDp4k->liveRateId, id, __ATOMIC_RELEASE);
    main_publish_now(id, mhz);
}
}  // namespace

bool dp4kOtgActive4k() {
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return false;
    bool en = false; uint32_t aw = 0, ah = 0;
    return dcn41_otg_get_active_size(&gLr.d, 0u, &en, &aw, &ah) == DCN41_OK && en && aw == 3840u && ah == 2160u;
}

bool dp4kNeedsPromote(const uint8_t *edid, uint32_t len) {
    if (dp4kLevel() < 1u || !dpMainForeign() || !edid || len < 128u) return false;
    if (amdgpu::card_profile_for_device(0x7550) != &amdgpu::card()) return false;
    bool en = false; uint32_t aw = 0, ah = 0;
    if (dcn41_otg_get_active_size(&gLr.d, 0u, &en, &aw, &ah) != DCN41_OK || !en) return false;
    if (aw == 3840u && ah == 2160u) return false;
    Edid::DetailedTiming boot60{};
    return n48dp4k::find_4k60_base(edid, len, boot60);
}

// Query DML 2.1 minimum DISPCLK/DPPCLK for single-pipe 4K60 (8 bpc, HBR2 x4 matching dp2e::plan, 192 KiB DET).
static bool dp4kQueryMinClocks(const Edid::DetailedTiming &boot60, uint32_t &needDisp, uint32_t &needDpp, int *rcOut = nullptr) {
    needDisp = 0u; needDpp = 0u;
    n48dml_out *dmlOut = (n48dml_out *)IOMalloc(sizeof(n48dml_out));
    if (!dmlOut) { if (rcOut) *rcOut = -1; return false; }
    bzero(dmlOut, sizeof(*dmlOut));
    const n48dml_stream s0{ boot60.hActive, boot60.vActive, boot60.hTotal(), boot60.vTotal(),
                            boot60.hSyncOffset, boot60.vSyncOffset, boot60.hSyncWidth, boot60.pixelClockKHz,
                            1u, 0u, 0u, 8u, 2u };
    const n48dml_clocks cMin{ 0u, { 0u, 0u }, { 192u, 0u } };
    const n48dml_mem mem{ dp2e::dml_alloc, dp2e::dml_release };
    const int rc = n48dml_run(&s0, 1u, &cMin, &mem, dmlOut);
    if (rcOut) *rcOut = rc;
    if (rc == N48DML_OK && dmlOut->supported) {
        needDisp = dmlOut->dispclk_khz;
        needDpp = dmlOut->stream[0].dppclk_khz;
    }
    IOFree(dmlOut, sizeof(n48dml_out));
    return needDisp != 0u && needDpp != 0u && needDisp <= 750000u && needDpp <= 750000u;
}

// Build single-pipe 4K60 cold-light overlay against explicit live DISPCLK/DPPCLK (heap-allocated n48dml_out).
static bool dp4kBuildPromote60(const Edid::DetailedTiming &boot60, uint32_t liveDisp, uint32_t liveDpp,
                               dcn41_dp_promote60_overlay *ovOut, int *rcOut = nullptr) {
    if (!ovOut || !liveDisp || !liveDpp) { if (rcOut) *rcOut = -1; return false; }
    n48dml_out *dmlOut = (n48dml_out *)IOMalloc(sizeof(n48dml_out));
    if (!dmlOut) { if (rcOut) *rcOut = -1; return false; }
    bzero(dmlOut, sizeof(*dmlOut));
    bzero(ovOut, sizeof(*ovOut));
    const n48dml_stream s0{ boot60.hActive, boot60.vActive, boot60.hTotal(), boot60.vTotal(),
                            boot60.hSyncOffset, boot60.vSyncOffset, boot60.hSyncWidth, boot60.pixelClockKHz,
                            1u, 0u, 0u, 8u, 2u };
    const n48dml_clocks clk{ liveDisp, { liveDpp, 0u }, { 192u, 0u } };
    const n48dml_mem mem{ dp2e::dml_alloc, dp2e::dml_release };
    const dcn41_dp_dyn_timing dt = n48dp4k::to_dyn_timing(boot60);
    const int dmlRc = n48dml_run(&s0, 1u, &clk, &mem, dmlOut);
    if (rcOut) *rcOut = dmlRc;
    const bool ok = (dmlRc == N48DML_OK) && dcn41_dp_promote60_build(&dt, dmlOut, ovOut);
    IOFree(dmlOut, sizeof(n48dml_out));
    return ok;
}

uint32_t dp4kBootPromote(const uint8_t *edid, uint32_t len, char *note, size_t cap) {
    if (note && cap) note[0] = 0;
    auto say = [&](uint32_t rc, const char *fmt, ...) -> uint32_t {
        if (note && cap) {
            va_list ap; va_start(ap, fmt); vsnprintf(note, cap, fmt, ap); va_end(ap);
            N48LOG("dp4k promote: %s", note);
        }
        return rc;
    };
    if (dp4kLevel() < 1u) return say(1, "navi48-dp4k is off");
    if (!dpMainForeign()) return say(2, "reference monitor active");
    if (amdgpu::card_profile_for_device(0x7550) != &amdgpu::card()) return say(3, "not Navi 48");
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return say(4, "display layer not armed");
    Edid::DetailedTiming boot60{};
    if (!n48dp4k::find_4k60_base(edid, len, boot60)) return say(5, "no 4K60 base timing in EDID");
    n48dplt::Waits waits{}; n48dp4k::RxCheck rxChk = n48dp4k::RxCheck::SinkCaps;
    if (!dp4kProbeSink(1097750u, waits, &rxChk)) return say(6, "sink is not a DP 1.4 HBR3+FEC+DSC 8-slice receiver (rc %u)", (unsigned)rxChk);

    // Ensure DAL DMUB is loaded and running before raising clocks / lighting 4K60.
    if (dmubMode() != n48dmubmode::Dal) {
        Navi48DmubPspReport d2{};
        if (!navi48_dmub_psp_load(1u, NAVI48_DMUB_PSP_LOAD_MAGIC, &d2) || d2.rc != 0u)
            return say(7, "DAL DMUB load failed (rc %u stage %u)", d2.rc, d2.stage);
        Navi48DmubBootReport d3{};
        if (!navi48_dmub_boot(1u, NAVI48_DMUB_BOOT_MAGIC, &d3) || d3.rc != 0u)
            return say(8, "DAL DMUB boot failed (rc %u stage %u)", d3.rc, d3.stage);
    }

    // Query DML 2.1 minimum clocks for single-pipe 4K60 (8 bpc, HBR2 x4 matching dp2e::plan, 192 KiB DET).
    dcn41_dp_promote60_overlay *ov60 = (dcn41_dp_promote60_overlay *)IOMalloc(sizeof(dcn41_dp_promote60_overlay));
    if (!ov60) return say(10, "out of memory");
    bzero(ov60, sizeof(*ov60));
    uint32_t needDisp = 0u, needDpp = 0u;
    int minRc = 0;
    if (!dp4kQueryMinClocks(boot60, needDisp, needDpp, &minRc)) {
        IOFree(ov60, sizeof(dcn41_dp_promote60_overlay));
        return say(11, "DML min clocks unsupported for 4K60 %ux%u @ %u kHz (rc %d disp %u dpp %u)",
                   boot60.hTotal(), boot60.vTotal(), boot60.pixelClockKHz, minRc, needDisp, needDpp);
    }

    // Ensure DISPCLK/DPPCLK meet DML min: try 600 MHz rest floor first (PMFW often rounds to 620.689 MHz);
    // escalate to foreignClockRun (720 -> 750 MHz) if live clocks remain below DML min.
    uint32_t liveDisp = 0u, liveDpp = 0u;
    if (!dpForeignHold(nullptr, nullptr, nullptr)) {
        char cnote[320]; cnote[0] = 0;
        const uint32_t crc = roleSwapClocks(cnote, sizeof(cnote));
        if (crc != 0u) {
            IOFree(ov60, sizeof(dcn41_dp_promote60_overlay));
            return say(9, "600 MHz rest floor failed (rc %u): %s", crc, cnote);
        }
    }
    (void)mainClocks(liveDisp, liveDpp);
    if ((liveDisp < needDisp || liveDpp < needDpp) && !dpForeignHold(nullptr, nullptr, nullptr)) {
        char fc[224]; fc[0] = 0;
        const uint32_t frc = foreignClockRun(false, fc, sizeof(fc));
        N48LOG("dp4k promote: escalating rest clocks (%u/%u < %u/%u kHz) via foreignClockRun rc %u: %s",
               liveDisp, liveDpp, needDisp, needDpp, frc, fc);
        if (frc != 0u) {
            IOFree(ov60, sizeof(dcn41_dp_promote60_overlay));
            return say(9, "foreign clock 720 MHz escalation failed (rc %u): %s", frc, fc);
        }
        (void)mainClocks(liveDisp, liveDpp);
    }
    if (liveDisp < needDisp || liveDpp < needDpp) {
        IOFree(ov60, sizeof(dcn41_dp_promote60_overlay));
        return say(9, "live clocks %u/%u kHz below 4K60 DML min %u/%u kHz", liveDisp, liveDpp, needDisp, needDpp);
    }

    int dmlRc = 0;
    const bool built = dp4kBuildPromote60(boot60, liveDisp, liveDpp, ov60, &dmlRc);
    if (!built) {
        IOFree(ov60, sizeof(dcn41_dp_promote60_overlay));
        return say(11, "DML/overlay failed for 4K60 %ux%u @ %u kHz at %u/%u kHz (dml rc %d)",
                   boot60.hTotal(), boot60.vTotal(), boot60.pixelClockKHz, liveDisp, liveDpp, dmlRc);
    }

    const uint32_t conn = dp2e::main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
    dcn41_dp_set_boot_timing(boot60.hTotal() - 1u, boot60.vTotal() - 1u);
    static char lnote[480]; lnote[0] = 0;
    const uint32_t lrc = promote4kLight(conn, *ov60, lnote, sizeof(lnote));
    IOFree(ov60, sizeof(dcn41_dp_promote60_overlay));
    if (lrc != 0u) {
        dcn41_dp_set_boot_timing(0u, 0u);
        return say(20u + lrc, "promote4kLight failed on connector %u (rc %u): %s", conn, lrc, lnote);
    }
    roleSwapRoundPrep();
    const uint32_t g = coldLightGoldenRetake();
    gDp4kPromoted = 1u;
    return say(0, "promoted connector %u to 4K60 %ux%u @ %u kHz (golden %u): %s", conn, boot60.hTotal(), boot60.vTotal(), boot60.pixelClockKHz, g, lnote);
}

uint32_t dp4kInit(const uint8_t *edid, uint32_t len, uint32_t displays) {
    const uint32_t tier = dp4kLevel();
    if (tier == 0u || !dpMainForeign() || dp4kActive()) return 1u;
    auto note = [&](uint32_t rc, const char *why) -> uint32_t {
        char t[200]; snprintf(t, sizeof(t), "not started (tier %u): %s", tier, why);
        if (gDcn.owner) gDcn.owner->setProperty("Navi48,Dp4k", t);
        N48LOG("dp4k: %s", t);
        return rc;
    };
    if (amdgpu::card_profile_for_device(0x7550) != &amdgpu::card()) return note(2u, "not Navi 48");
    if (displays != 1u && displays != 2u) return note(3u, "unsupported display count");
    if (!gDcn.dev || !gDcn.dev->rmmio || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return note(4u, "display layer not bound");
    if (!edid || len < 128u || !Edid::baseBlockValid(edid, len)) return note(5u, "missing or invalid EDID");

    bool en = false; uint32_t aw = 0, ah = 0, ht1 = 0, vt1 = 0;
    if (dcn41_otg_get_active_size(&gLr.d, 0u, &en, &aw, &ah) != DCN41_OK || !en || aw != 3840u || ah != 2160u)
        return note(6u, "OTG0 is not scanning 3840x2160");
    if (dcn41_otg_get_totals(&gLr.d, 0u, &ht1, &vt1) != DCN41_OK) return note(7u, "OTG0 totals unreadable");

    Edid::DetailedTiming boot60{};
    if (!n48dp4k::find_4k60_base(edid, len, boot60)) return note(8u, "no 4K60 timing in EDID");
    if (ht1 != boot60.hTotal() - 1u || vt1 != boot60.vTotal() - 1u)
        return note(9u, "OTG0 live totals do not match EDID 4K60 base timing");

    // Determine boot stream bpc for HDR VSC SDP while at 4K60 rest.
    uint32_t bootBpc = 8u;
    {
        const n48dp2::Regs R0 = mainRegs();
        const uint32_t fmt = dp2e::rd(dp2e::abs2(R0.kPixelFormat)), col = dp2e::rd(dp2e::abs2(R0.kMsaColorimetry));
        const uint32_t b = (fmt == UINT32_MAX || col == UINT32_MAX) ? n48maindepth::kUnknown : n48maindepth::stream_bpc(fmt, col);
        if (b == 8u || b == 10u || b == 12u) bootBpc = b;
    }

    n48dplt::Waits waits{}; n48dp4k::RxCheck rxChk = n48dp4k::RxCheck::SinkCaps;
    Dp4kSinkCaps sinkCaps{};
    if (!dp4kProbeSink(1097750u, waits, &rxChk, &sinkCaps)) return note(10u, "DPCD sink qualification failed");

    Dp4kState *st = (Dp4kState *)IOMalloc(sizeof(Dp4kState));
    n48dml_out *dmlOut = (n48dml_out *)IOMalloc(sizeof(n48dml_out));
    if (!st || !dmlOut) {
        if (st) IOFree(st, sizeof(Dp4kState));
        if (dmlOut) IOFree(dmlOut, sizeof(n48dml_out));
        return note(11u, "out of memory");
    }
    bzero(st, sizeof(*st)); bzero(dmlOut, sizeof(*dmlOut));
    st->tier = tier; st->promoted = gDp4kPromoted; st->bootBpc = bootBpc; st->liveRateId = 1u;
    memcpy(st->edidBase, edid, 128u);
    st->boot60 = boot60; st->waits = waits;

    const bool withHdmi2 = (displays == 2u && !dpOneDisplay() && !dpSecondPipe1());
    const unsigned streamCount = withHdmi2 ? 2u : 1u;
    const n48dml_stream hdmi165{ 1920u, 1080u, 2080u, 1136u, 48u, 3u, 32u, 389880u, 0u, 0u, 0u, 8u, 0u };
    const n48dml_mem mem{ dp2e::dml_alloc, dp2e::dml_release };

    auto evalDml = [&](const Edid::DetailedTiming &t, uint32_t &minDisp, uint32_t &minDpp) -> bool {
        n48dml_stream s[2]{};
        s[0] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 1u, 1u, 10u, 3u };
        if (withHdmi2) s[1] = hdmi165;
        const n48dml_clocks cMin{ 0u, { 0u, 0u }, { 448u, withHdmi2 ? 320u : 0u } };
        bzero(dmlOut, sizeof(*dmlOut));
        if (n48dml_run(s, streamCount, &cMin, &mem, dmlOut) != N48DML_OK || !dmlOut->supported || !dmlOut->programmed) return false;
        minDisp = dmlOut->dispclk_khz;
        minDpp = dmlOut->stream[0].dppclk_khz;
        return minDisp != 0u && minDpp != 0u;
    };

    n48dp4k::ModeTable rawTable{};
    const bool collected = n48dp4k::collect_4k_modes(edid, len, boot60, tier, evalDml, rawTable);
    if (!collected || rawTable.count < 2u) {
        IOFree(dmlOut, sizeof(n48dml_out)); IOFree(st, sizeof(Dp4kState));
        return note(12u, "no high-refresh 4K DSC modes admitted by DML for this tier");
    }

    // Build exact programmed overlay + stream target for every admitted high-refresh row.
    st->modes.rows[0] = rawTable.rows[0];
    st->modes.count = 1u;
    for (uint32_t i = 1u; i < rawTable.count && st->modes.count < n48dp4k::kMaxModes; ++i) {
        const auto &cand = rawTable.rows[i];
        n48dplt::Waits rowW{}; n48dp4k::RxCheck rowChk = n48dp4k::RxCheck::SinkCaps;
        if (!dp4kQualifySinkCaps(sinkCaps, cand.timing.pixelClockKHz, rowW, &rowChk, false)) {
            N48LOG("dp4k: skipping %u Hz (%u kHz): sink throughput/DSC rejected (rc %u)", cand.hz, cand.timing.pixelClockKHz, (unsigned)rowChk);
            continue;
        }
        n48dml_stream s[2]{};
        s[0] = n48dml_stream{ cand.timing.hActive, cand.timing.vActive, cand.timing.hTotal(), cand.timing.vTotal(),
                              cand.timing.hSyncOffset, cand.timing.vSyncOffset, cand.timing.hSyncWidth, cand.timing.pixelClockKHz,
                              1u, 1u, 1u, 10u, 3u };
        if (withHdmi2) s[1] = hdmi165;
        const uint32_t dispClk = n48dp4k::floor_dml_clock_khz(cand.floorMhz);
        const uint32_t dppClk = cand.minDppKhz > 705882u ? cand.minDppKhz : 705882u;
        const n48dml_clocks cProg{ dispClk, { dppClk, withHdmi2 ? 392470u : 0u }, { 448u, withHdmi2 ? 320u : 0u } };
        bzero(dmlOut, sizeof(*dmlOut));
        if (n48dml_run(s, streamCount, &cProg, &mem, dmlOut) != N48DML_OK) {
            N48LOG("dp4k: skipping %u Hz (%u kHz): programmed DML rejected at disp=%u dpp=%u", cand.hz, cand.timing.pixelClockKHz, dispClk, dppClk);
            continue;
        }
        const uint32_t dst = st->modes.count;
        const dcn41_dp_dyn_timing dt = n48dp4k::to_dyn_timing(cand.timing);
        if (!dcn41_dp_dyn_build(&dt, dmlOut, DCN41_DP_DYN_DTO_REF_HZ, DCN41_DP_DYN_HBR3_KHZ, &st->overlays[dst], &st->targets[dst])) {
            N48LOG("dp4k: skipping %u Hz (%u kHz): dynamic overlay build failed", cand.hz, cand.timing.pixelClockKHz);
            continue;
        }
        st->overlays[dst].boot_htotal_m1 = (uint16_t)(boot60.hTotal() - 1u);
        st->overlays[dst].boot_vtotal_m1 = (uint16_t)(boot60.vTotal() - 1u);
        st->modes.rows[dst] = cand;
        st->modes.rows[dst].id = dst + 1u;
        ++st->modes.count;
        N48LOG("dp4k: admitted row %u: 3840x2160 @ %u Hz (%u mHz), %u kHz (%ux%u), floor %u MHz (DML disp %u dpp %u kHz), DTO int=%u phase=%u, vid_n_interval=%u",
               st->modes.rows[dst].id, cand.hz, cand.milliHz, cand.timing.pixelClockKHz, cand.timing.hTotal(), cand.timing.vTotal(),
               cand.floorMhz, cand.minDispKhz, cand.minDppKhz, (unsigned)st->overlays[dst].dp_dto_int, st->overlays[dst].dp_dto_phase,
               (unsigned)st->targets[dst].vid_n_interval);
    }
    IOFree(dmlOut, sizeof(n48dml_out));

    if (st->modes.count < 2u) {
        IOFree(st, sizeof(Dp4kState));
        return note(13u, "no high-refresh mode passed overlay validation");
    }

    // Publish mode table to RDNA4FB via Navi48MainRatesV1 OpTable.
    auto *q = IONew(n48mainrates::Msg, 1), *r = IONew(n48mainrates::Msg, 1);
    bool accepted = false;
    if (q && r) {
        *q = n48mainrates::Msg{};
        q->op = n48mainrates::OpTable;
        q->count = st->modes.count;
        for (uint32_t i = 0u; i < st->modes.count; ++i) {
            const auto &row = st->modes.rows[i];
            q->rows[i] = n48mainrates::Row{ row.id, row.milliHz, row.timing.pixelClockKHz, row.timing.hTotal(), row.timing.vTotal(),
                                            row.timing.hActive, row.timing.vActive };
        }
        accepted = main_call(*q, *r) && r->accepted == 1u;
    }
    if (q) IODelete(q, n48mainrates::Msg, 1);
    if (r) IODelete(r, n48mainrates::Msg, 1);
    if (!accepted) {
        IOFree(st, sizeof(Dp4kState));
        return note(14u, "RDNA4FB did not accept OpTable");
    }

    dcn41_dp_set_boot_timing(boot60.hTotal() - 1u, boot60.vTotal() - 1u);
    {
        uint32_t liveDisp = 0u, liveDpp = 0u;
        const bool minOk = dp4kQueryMinClocks(boot60, st->bootNeedDispKhz, st->bootNeedDppKhz);
        (void)mainClocks(liveDisp, liveDpp);
        const uint32_t buildDisp = (liveDisp >= st->bootNeedDispKhz) ? liveDisp : st->bootNeedDispKhz;
        const uint32_t buildDpp = (liveDpp >= st->bootNeedDppKhz) ? liveDpp : st->bootNeedDppKhz;
        const bool ovOk = minOk && dp4kBuildPromote60(boot60, buildDisp, buildDpp, &st->promote60);
        N48LOG("dp4k: S3 4K60 overlay %s (min clocks %u/%u kHz, live %u/%u kHz)",
               ovOk ? "ready" : "unavailable", st->bootNeedDispKhz, st->bootNeedDppKhz, liveDisp, liveDpp);
    }
    {
        char rb[200]; rb[0] = 0;
        const bool extHold = dpForeignHold(nullptr, nullptr, nullptr);
        const bool ok = extHold
            ? amdgpu::dal_dp_shared_clock_boot_rebase_external(*gDcn.dev, gDcn.seg[1], rb, sizeof(rb))
            : amdgpu::dal_dp_shared_clock_boot_rebase(*gDcn.dev, gDcn.seg[1], rb, sizeof(rb));
        N48LOG("dp4k: %s clock rebase %s: %s", extHold ? "external" : "boot", ok ? "OK" : "FAILED", rb);
    }

    gDp4k = st;
    __atomic_store_n(&gDp4k->active, 1u, __ATOMIC_RELEASE);
    main_publish_now(1u, st->modes.rows[0].milliHz);

    char rates[96]; size_t pos = 0; rates[0] = 0;
    for (uint32_t i = 0u; i < st->modes.count && pos + 8 < sizeof(rates); ++i)
        pos += (size_t)snprintf(rates + pos, sizeof(rates) - pos, "%s%u", i ? "/" : "", st->modes.rows[i].hz);
    char prop[240];
    snprintf(prop, sizeof(prop), "active (tier %u): %s Hz (%u modes, boot %ux%u @ %u kHz, %u bpc, promoted=%u)",
             tier, rates, st->modes.count, boot60.hTotal(), boot60.vTotal(), boot60.pixelClockKHz, bootBpc, st->promoted);
    if (gDcn.owner) gDcn.owner->setProperty("Navi48,Dp4k", prop);
    N48LOG("dp4k: %s", prop);

    dpWantBootArm(displays);
    return 0u;
}

bool dp4kS3Ready() {
    if (!dp4kActive() || !gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return false;
    if (amdgpu::gPortsIrregular) return false;
    if (!gDp4k->promote60.valid || !gDp4k->bootNeedDispKhz || !gDp4k->bootNeedDppKhz) return false;
    if (!(n48bootcap::gStore.colValid & (1u << n48bootcap::ColArm))) return false;
    const uint32_t conn = dp2e::main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
    return conn < n48port::kDpConnectors;
}

bool dp4kS3NeedClocks(uint32_t &needDispKhz, uint32_t &needDppKhz) {
    if (!dp4kActive() || !gDp4k->bootNeedDispKhz || !gDp4k->bootNeedDppKhz) return false;
    needDispKhz = gDp4k->bootNeedDispKhz;
    needDppKhz = gDp4k->bootNeedDppKhz;
    return true;
}

bool dp4kS3LiveClocks(uint32_t &liveDispKhz, uint32_t &liveDppKhz) {
    return dp4kActive() && mainClocks(liveDispKhz, liveDppKhz);
}

uint32_t dp4kS3PreLightClocks(bool &restFloorsDone, bool &policyDone, char *pnote, size_t pnoteCap) {
    restFloorsDone = false;
    policyDone = false;
    if (pnote && pnoteCap) pnote[0] = 0;
    if (!dp4kActive() || !gDcn.dev) return 1u;
    amdgpu::smu_s3_dp_policy_reset();
    amdgpu::smu_s3_dp_thermal_reset();
    {
        char fn[420]; fn[0] = 0;
        const uint32_t frc = amdgpu::dal_dp_s3_rest_floors(*gDcn.dev, fn, sizeof(fn));
        N48LOG("s3resume: dp4k pre-light rest floors (rc %u): %s", frc, fn);
        restFloorsDone = (frc == 0u);
    }
    uint32_t needDisp = 0u, needDpp = 0u, liveDisp = 0u, liveDpp = 0u;
    if (dp4kS3NeedClocks(needDisp, needDpp) && dp4kS3LiveClocks(liveDisp, liveDpp) &&
        (liveDisp < needDisp || liveDpp < needDpp)) {
        N48LOG("s3resume: dp4k pre-light clocks %u/%u < 4K60 DML min %u/%u kHz: running policy + external floors early",
               liveDisp, liveDpp, needDisp, needDpp);
        const uint32_t prc = s3PolicyReacquire(pnote, pnoteCap, restFloorsDone);
        policyDone = (prc == 0u);
        return prc;
    }
    return 0u;
}

void dp4kS3ResetWake() {
    if (!dp4kActive()) return;
    gDp4k->reconciler.resetWake();
}

uint32_t dp4kS3ColdLight(char *note, size_t cap) {
    if (note && cap) note[0] = 0;
    if (!dp4kActive() || !gDp4k->promote60.valid) {
        if (note && cap) snprintf(note, cap, "dp4k S3 cold light unavailable");
        return 1u;
    }
    const uint32_t conn = dp2e::main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
    uint32_t liveDisp = 0u, liveDpp = 0u;
    const bool haveClocks = mainClocks(liveDisp, liveDpp);
    dcn41_dp_promote60_overlay *liveOv = (dcn41_dp_promote60_overlay *)IOMalloc(sizeof(dcn41_dp_promote60_overlay));
    bool rebuilt = false;
    if (liveOv && haveClocks && liveDisp >= gDp4k->bootNeedDispKhz && liveDpp >= gDp4k->bootNeedDppKhz)
        rebuilt = dp4kBuildPromote60(gDp4k->boot60, liveDisp, liveDpp, liveOv);
    const dcn41_dp_promote60_overlay &useOv = rebuilt ? *liveOv : gDp4k->promote60;
    N48LOG("s3resume: dp4k cold light on connector %u: using %s 4K60 overlay (live clocks %u/%u kHz, min %u/%u kHz)",
           conn, rebuilt ? "rebuilt live-clock" : "cached boot", liveDisp, liveDpp,
           gDp4k->bootNeedDispKhz, gDp4k->bootNeedDppKhz);
    dcn41_dp_set_boot_timing(gDp4k->boot60.hTotal() - 1u, gDp4k->boot60.vTotal() - 1u);
    const uint32_t crc = coldLightDp4kWake(conn, useOv, note, cap);
    if (liveOv) IOFree(liveOv, sizeof(dcn41_dp_promote60_overlay));
    return crc;
}
