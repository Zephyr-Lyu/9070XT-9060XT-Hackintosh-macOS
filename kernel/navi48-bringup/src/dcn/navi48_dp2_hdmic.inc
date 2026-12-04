// 0.1.111 (HDMI rates on the RX 9060 XT, step 3): the HDMI row ADOPTS the HdmiC display (navi48_dp2_hdmic_pure.h says what and why).
// Included after navi48_main_rate.inc (mainClocks, kOtg0Frame), inside n48dcn. Called once, by the native boot, after `disp2c-fbhold` and BEFORE
// `fbpublish-c`: the aux framebuffer asks the nub for its table once, at its start, so the table must exist when the nub is published.
// Reads only, until the commit: the commit writes no register, it only sets the engine's state. Any refusal leaves the HdmiC path as it was.
namespace dp2e {
Edid::DetailedTiming gHdmicMain{};      // the main display as OTG0 scans it at adoption (the model's pipe 0)
uint32_t gHdmicDisp = 0, gHdmicDpp = 0; // the display / DPP clocks then
// The display model's image for a 1920x1080 timing of the HDMI monitor as pipe 1, beside the main display as it scans: two runs, as model_plan's
// first two (the image; then support with the detile buffers the card really has). Thread context only.
bool hdmic_plan(const Edid::DetailedTiming &t, n48dp2r::Image &img) {
    const Edid::DetailedTiming &m = gHdmicMain;
    n48dml_stream s[2]; n48dml_clocks c{};
    s[0] = n48dml_stream{ m.hActive, m.vActive, m.hTotal(), m.vTotal(), m.hSyncOffset, m.vSyncOffset, m.hSyncWidth, m.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    s[1] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    c = n48dml_clocks{ gHdmicDisp, { gHdmicDpp, n48dp2r::kPipe1DppKhz } };
    n48dml_out *o = (n48dml_out *)IOMalloc(sizeof(n48dml_out));
    if (!o) return false;
    const n48dml_mem mem = { dml_alloc, dml_release };
    int rc = n48dml_run(s, 2u, &c, &mem, o);
    ++gModelRuns;
    bool ok = rc == N48DML_OK && n48dp2r::image_from_model(o->stream[1], t, img);
    if (ok) {
        c.det_kb[0] = n48dp2r::kPipe1DetKb; c.det_kb[1] = n48dp2r::kPipe1DetKb;
        rc = n48dml_run(s, 2u, &c, &mem, o);
        ++gModelRuns;
        ok = rc == N48DML_OK && n48dp2r::top_ok(o->stream[1]);
    }
    if (!ok) ++gModelFails;
    IOFree(o, sizeof(n48dml_out));
    return ok;
}
// A pipe's raster fields, read twice (they must not move), and its frame rate over 300 ms.
bool hdmic_raster(uint32_t pipe, uint32_t frameReg, n48dp2r::Image &v, uint32_t &milliHz) {
    n48dp2r::Image a{}, b{};
    for (int pass = 0; pass < 2; ++pass) {
        n48dp2r::Image &x = pass ? b : a;
        for (unsigned i = 0; i < n48dp2r::kFields; ++i) {
            const n48dp2r::Field f = n48dp2r::field_p(pipe, i);
            const uint32_t r = rd(f.reg);
            if (r == 0xffffffffu) return false;
            x.bits[i] = r & f.mask;
        }
        x.valid = true;
    }
    if (memcmp(a.bits, b.bits, sizeof a.bits) != 0) return false;
    const uint64_t t0 = us_now(); const uint32_t f0 = rd(frameReg);
    IOSleep(300);
    const uint64_t t1 = us_now(); const uint32_t f1 = rd(frameReg);
    if (f0 == 0xffffffffu || f1 == 0xffffffffu || t1 <= t0) return false;
    milliHz = n48dp2r::measured_mhz((f1 - f0) & 0xffffffu, t1 - t0);
    v = a;
    return true;
}
}   // namespace dp2e

bool dp2SlotNub() { return dp2e::slot_up(); }
uint32_t hdmicAdopt() {
    using namespace dp2e;
    if (!d2_latched_on() || !gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return n48hdmic::kState;
    if (__atomic_exchange_n(&gBusy, 1u, __ATOMIC_ACQ_REL)) return n48hdmic::kState;
    struct Unbusy { ~Unbusy() { __atomic_store_n(&dp2e::gBusy, 0u, __ATOMIC_RELEASE); } } unbusy;
    if (gUp || gHdmic || gHdmiLive || gLinkLive) return n48hdmic::kState;
    const n48dp2h::Route &rc = n48dp2h::kRouteC;
    const uint32_t otg = rd(abs2(kOtgControl)), be = rd(rc.beEnCntl);
    if (!dp2PlaneActive() || (otg & 0x10001u) != 0x10001u || be == 0xffffffffu || !(be & N48D2_BE_ENABLE_MASK)) {
        N48LOG("HDMI-C rates: not adopted: plane %u, OTG1_CONTROL 0x%08x, DIG2 back end 0x%08x", dp2PlaneActive() ? 1u : 0u, otg, be);
        return n48hdmic::kNotLit;
    }
    if (!n48dp2h::hpd_high(rd(abs2(n48port::kHpdY)), rc)) return n48hdmic::kNoSink;
    n48dp2r::Image v1{}, v0{}; uint32_t hz1 = 0, hz0 = 0;
    if (!hdmic_raster(1u, abs2(kOtgFrame), v1, hz1) || !n48hdmic::boot_raster(v1, hz1)) {
        N48LOG("HDMI-C rates: not adopted: OTG1 does not scan the boot path's 1920x1080@60 (%u mHz measured)", hz1);
        return n48hdmic::kRaster;
    }
    if (!hdmic_raster(0u, abs2(kOtg0Frame), v0, hz0) || !n48hdmic::timing_from_image(v0, hz0, gHdmicMain)) {
        N48LOG("HDMI-C rates: not adopted: OTG0's raster is not readable / not a raster (%u mHz measured)", hz0);
        return n48hdmic::kMain;
    }
    if (!mainClocks(gHdmicDisp, gHdmicDpp)) return n48hdmic::kClocks;
    uint32_t len = 0;
    const uint32_t er = hdmiEdidReadNow(gHdmiEdid, &len, rc.ddcLine);
    if (er != N48DR_OK || len < 128u) { N48LOG("HDMI-C rates: not adopted: the EDID over DDC%u: rc %u, %u bytes", rc.ddcLine, er, len); return n48hdmic::kEdid; }
    gHdmiEdidLen = len;
    const Edid::Hdmi2Caps hc = Edid::hdmi2Caps(gHdmiEdid, len);
    const uint32_t scdc = hc.scdc ? 1u : 0u, limit = n48dp2hr::sink_limit_khz(hc.scdc || hc.maxTmdsKHz != 0u, hc.maxTmdsKHz, hc.scdc);
    const uint32_t lk = n48dp2hr::link_khz_for(limit > n48dp2h::kMaxDviKhz ? limit : n48dp2h::kMaxDviKhz);
    n48dp2r::Table *tb = (n48dp2r::Table *)IOMalloc(sizeof(n48dp2r::Table));
    if (!tb) return n48hdmic::kMemory;
    gModelRuns = 0; gModelFails = 0;
    n48dp2m::build_modes_base(gHdmiEdid, len, n48dp2r::kBootTiming, lk, hdmic_plan, *tb, 0u, true);
    N48LOG("HDMI-C rates: main display on OTG0 %ux%u total %ux%u %u mHz (%u kHz), clocks disp %u / dpp %u kHz; HDMI monitor: EDID %u bytes, SCDC %u, max TMDS %u kHz -> limit %u kHz; %u mode(s), %u model run(s), %u without a plan",
           gHdmicMain.hActive, gHdmicMain.vActive, gHdmicMain.hTotal(), gHdmicMain.vTotal(), hz0, gHdmicMain.pixelClockKHz, gHdmicDisp, gHdmicDpp, len, scdc, hc.maxTmdsKHz, limit, tb->n, gModelRuns, gModelFails);
    for (uint32_t i = 0; i < tb->n; ++i)
        N48LOG("HDMI-C mode %u: %ux%u %u.%03u Hz, %u kHz, total %ux%u", tb->m[i].id, tb->m[i].t.hActive, tb->m[i].t.vActive, tb->m[i].t.refreshMilliHz() / 1000u, tb->m[i].t.refreshMilliHz() % 1000u,
               tb->m[i].t.pixelClockKHz, tb->m[i].t.hTotal(), tb->m[i].t.vTotal());
    if (tb->n < 2u) { IOFree(tb, sizeof(n48dp2r::Table)); return n48hdmic::kTable; }
    // the commit: state only (the picture is the boot path's; mode 1 = its raster, its image is read from the registers before the first change)
    gHdmiRoute = &n48dp2h::kRouteC;
    gModes = *tb; IOFree(tb, sizeof(n48dp2r::Table));
    gRateMode = 1u; gHdmiMode = n48dp2h::kDviMode; gHdmiScdc = scdc; gHdmiLimitKhz = limit;
    gSinkMask = n48dp2m::kMaskAll; gDrawSizes = 0u; gDrawSize = 0u; gSizes = 0u; gHdmiSizes = 0u;
    gHdmiAllowed = 1u; gHdmiLive = 1u;
    __atomic_store_n(&gHdmic, 1u, __ATOMIC_RELEASE);
    N48LOG("HDMI-C rates: ADOPTED: the HDMI row drives %s at mode 1 (1920x1080@60, DVI); %u mode(s) for macOS", n48dp2h::kRouteC.name, gModes.n);
    return n48hdmic::kOk;
}
