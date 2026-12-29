// (HDMI rates on the RX 9060 XT, step 3) the HDMI row ADOPTS the HdmiC display (navi48_dp2_hdmic_pure.h says what and why).
// Included after navi48_main_rate.inc (mainClocks, kOtg0Frame), inside n48dcn. Called once, by the native boot, after `disp2c-fbhold` and BEFORE
// `fbpublish-c`: the aux framebuffer asks the nub for its table once, at its start, so the table must exist when the nub is published.
// Reads only, until the commit: the commit writes no register, it only sets the engine's state. Any refusal leaves the HdmiC path as it was.
namespace dp2e {
uint32_t gHdmicSizes = 0;               // The adoption also lists the monitor's other sizes (set before the plane exists; NVRAM navi48-nohdmisizes=1 = off)
Edid::DetailedTiming gHdmicMain{};      // the main display as OTG0 scans it at adoption (the model's pipe 0)
uint32_t gHdmicDisp = 0, gHdmicDpp = 0; // the display / DPP clocks then
uint32_t gHdmicNoClock = 0;             // Timings left out because the running display clock does not carry them
// The display model's image for a 1920x1080 timing of the HDMI monitor as pipe 1, beside the main display as it scans: two runs, as model_plan's
// first two (the image; then support with the detile buffers the card really has). Thread context only.
bool hdmic_plan(const Edid::DetailedTiming &t, n48dp2r::Image &img) {
    const Edid::DetailedTiming &m = gHdmicMain;
    // The model does not judge the clock it is given (it plans 594 MHz at 596 MHz): a row the running display clock does not carry is not listed
    if (!n48dp2hr::disp_carries(t.pixelClockKHz, true, gHdmicDisp)) { ++gHdmicNoClock; return false; }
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
// Determine the live TMDS character clock for the single HDMI encoder driving OTG0 (0 if ambiguous, non-RGB, or unreadable).
uint32_t mainHdmiTmdsKhz(uint32_t pixKhz) {
    if (!pixKhz || !gDcn.dev) return 0u;
    uint32_t matchDig = n48audpath::kDigs, matchCount = 0u;
    for (uint32_t d = 0u; d < n48audpath::kDigs; ++d) {
        const uint32_t en = amdgpu::RREG32_raw(*gDcn.dev, n48audpath::at(d, n48audpath::FeEnable));
        const uint32_t fe = amdgpu::RREG32_raw(*gDcn.dev, n48audpath::at(d, n48audpath::FeClock));
        const uint32_t be = amdgpu::RREG32_raw(*gDcn.dev, n48audpath::at(d, n48audpath::BeClock));
        const uint32_t src = amdgpu::RREG32_raw(*gDcn.dev, n48audpath::at(d, n48audpath::FeSource));
        if (en == 0xffffffffu || fe == 0xffffffffu || be == 0xffffffffu || src == 0xffffffffu) continue;
        if ((en & 1u) && (fe & 7u) == 3u && (be & 7u) == 3u && (src & 7u) == 0u) {
            matchDig = d;
            ++matchCount;
        }
    }
    if (matchCount != 1u) return 0u;
    const uint32_t hc = amdgpu::RREG32_raw(*gDcn.dev, n48audpath::at(matchDig, n48audpath::Control));
    if (hc == 0xffffffffu) return 0u;
    // TMDS_PIXEL_ENCODING (bit 12) or TMDS_COLOR_FORMAT (bits 14:13) non-zero: do not guess TMDS scaling for non-RGB/non-4:4:4.
    if (hc & 0x00007000u) return 0u;
    if (!(hc & 0x01000000u)) return pixKhz;      // HDMI_DEEP_COLOR_ENABLE == 0 -> 8 bpc
    const uint32_t depth = (hc >> 28) & 3u;      // HDMI_DEEP_COLOR_DEPTH: 0=8, 1=10, 2=12, 3=16 bpc
    if (depth == 0u) return pixKhz;
    if (depth == 1u) return n48depth::tmds(pixKhz);
    if (depth == 2u) return (uint32_t)(((uint64_t)pixKhz * 3u + 1u) / 2u);
    if (depth == 3u) return pixKhz * 2u;
    return 0u;
}
}   // namespace dp2e

// #30. Do not infer an HDMI scan rate from DP M/N or from EDID preference.
bool hdmiMainMeasured(const uint8_t *ed, uint32_t len) {
    using namespace dp2e;
    if (!amdgpu::main_hdmi() || !gDcn.dev || !gDcn.armed || !ed || len<128) { audioSetMainHdmiTmds(0u); return false; }
    n48dp2r::Image img{};
    uint32_t hz=0;
    Edid::DetailedTiming live{}, chosen{};
    if (!hdmic_raster(0,abs2(kOtg0Frame),img,hz) || !n48hdmic::timing_from_image(img,hz,live)) { audioSetMainHdmiTmds(0u); return false; }
    bool ambiguous=false;
    n48mainwhy::for_each_size_timing(ed,len,live.hActive,live.vActive,true,[&](const Edid::DetailedTiming &t){
        if (t.interlaced || !n48hdlim::matches(hz,t.refreshMilliHz(),live.hTotal(),live.vTotal(),t.hTotal(),t.vTotal())) return;
        if(chosen.pixelClockKHz && chosen.pixelClockKHz!=t.pixelClockKHz) ambiguous=true;
        chosen=t;
    });
    if(ambiguous || !chosen.pixelClockKHz) { audioSetMainHdmiTmds(0u); return false; }
    audioSetMainHdmiTmds(mainHdmiTmdsKhz(chosen.pixelClockKHz));
    n48mainrates::Msg q{},r{};
    q.op=n48mainrates::OpTable; q.count=1;
    q.rows[0]={1u,chosen.refreshMilliHz(),chosen.pixelClockKHz,chosen.hTotal(),chosen.vTotal(),chosen.hActive,chosen.vActive};
    return n48mainrates::table_ok(q) && main_call(q,r) && r.accepted;
}
// #35. Model a fixed firmware DP primary with its actual raster and clocks.
// The spare index is only for the idle pipe. Keep conn_allowed false for DP.
bool reserveHdmiD(unsigned spare) {
    using namespace dp2e;
    if (!amdgpu::gPortsIrregular || !gDcn.dev || !gDcn.armed || gBusy || gUp || gDedicatedD ||
        spare>=3 || !conn_ok(spare,amdgpu::gPortSwap.on!=0,amdgpu::gPortSwap.port) ||
        spare==amdgpu::main_aux_real() || gHdmiRoute!=&n48dp2h::kRouteD) return false;
    n48dp2r::Image v{}; uint32_t hz=0;
    if (!hdmic_raster(0,abs2(kOtg0Frame),v,hz) || !n48hdmic::timing_from_image(v,hz,gHdmicMain) ||
        !mainClocks(gHdmicDisp,gHdmicDpp) || !n48dp2hr::disp_carries(148500u,true,gHdmicDisp)) return false;
    n48dp2r::Image check{};
    if (!hdmic_plan(n48dp2r::kBootTiming,check)) return false;
    set_connector(spare); gDedicatedD=true;
    return true;
}
bool dp2SlotNub() { return dp2e::slot_up(); }
// Called by the native boot BEFORE `disp2c-plane` (the plane's buffers are allocated there, from the geometry's buf_bytes). Only the
// buffers' size moves: the raster, the plane and every register stay the typed 1920x1080@60 bring-up's (as the idle slot's 4K buffers, 0.1.105).
// false = the geometry is not the boot one or a plane exists: nothing changed, the adoption then lists the plane's own size only.
bool hdmicBigPlane(bool on) {
    dp2e::gHdmicSizes = 0u;
    if (!on) return false;
    // (issue #15 tester, 256 MiB window) on route B the 4K buffers (2 x 35 MiB) and the bundle's 4K slots do not fit a 256 MiB CPU-visible window beside
    // the main display (the main 4K alone filled it: scanout slot-alloc failed). Only with the window OpenCore's ResizeAppleGpuBars = 10 gives (1 GiB).
    if (n48d2_mona_route() == N48D2_ROUTE_B && (!gDcn.dev || gDcn.dev->bar0Size < (1ull << 30))) {
        N48LOG("HDMI-C sizes: route B: the CPU-visible VRAM window is %llu MiB (< 1024): the plane keeps its 1920x1080 buffers (OpenCore Booter ResizeAppleGpuBars = 10 gives 1 GiB)",
               gDcn.dev ? (unsigned long long)(gDcn.dev->bar0Size >> 20) : 0ull);
        return false;
    }
    if (memcmp(&gD1Geom, &n48d1_geom_1080p60, sizeof gD1Geom) != 0) { N48LOG("HDMI-C sizes: instance 1's geometry is not the boot one: the plane keeps its buffers"); return false; }
    dp2e::gBaseScratch = n48d1_geom_1080p60;
    dp2e::gBaseScratch.surf.buf_bytes = (uint32_t)n48hdmic::big_bytes();
    if (!d1GeomSet(dp2e::gBaseScratch)) return false;
    dp2e::gHdmicSizes = 1u;
    N48LOG("HDMI-C sizes: the plane's two buffers are %u bytes each (room for %ux%u); the bring-up stays 1920x1080@60", gD1Geom.surf.buf_bytes, n48hdmic::kBigW, n48hdmic::kBigH);
    return true;
}
// What the display nub publishes as instance 1's aperture length when the HDMI row lists rows of other sizes (0 = the frame)
uint64_t dp2AperBytes() { return (dp2e::gHdmiSizes && n48hdmic::big_plane(gD1Geom.frame_bytes, gD1Geom.surf.buf_bytes)) ? (uint64_t)gD1Geom.surf.buf_bytes : 0ull; }
uint32_t hdmicAdopt() {
    using namespace dp2e;
    if (!d2_latched_on() || !gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return n48hdmic::kState;
    if (__atomic_exchange_n(&gBusy, 1u, __ATOMIC_ACQ_REL)) return n48hdmic::kState;
    struct Unbusy { ~Unbusy() { __atomic_store_n(&dp2e::gBusy, 0u, __ATOMIC_RELEASE); } } unbusy;
    vrrSuspendPipe(1u, "the HdmiC adoption");   // 0.1.149
    if (gUp || gHdmic || gHdmiLive || gLinkLive) return n48hdmic::kState;
    const n48dp2h::Route &rc = n48d2_mona_route() == N48D2_ROUTE_B ? n48dp2h::kRouteB : n48dp2h::kRouteC;      // (issue #15) route B: PHY B through the exchange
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
    gModelRuns = 0; gModelFails = 0; gHdmicNoClock = 0;
    // With the big plane also the monitor's timings of other sizes that fit its buffers (second pass; the 1920x1080 rows keep their ids)
    const uint64_t cap = n48hdmic::size_cap(gHdmicSizes != 0u, gD1Geom.frame_bytes, gD1Geom.surf.buf_bytes);
    n48dp2m::build_modes_base(gHdmiEdid, len, n48dp2r::kBootTiming, lk, hdmic_plan, *tb, cap, true);
    N48LOG("HDMI-C rates: main display on OTG0 %ux%u total %ux%u %u mHz (%u kHz), clocks disp %u / dpp %u kHz; HDMI monitor: EDID %u bytes, SCDC %u, max TMDS %u kHz -> limit %u kHz; %u mode(s), %u model run(s), %u without a plan",
           gHdmicMain.hActive, gHdmicMain.vActive, gHdmicMain.hTotal(), gHdmicMain.vTotal(), hz0, gHdmicMain.pixelClockKHz, gHdmicDisp, gHdmicDpp, len, scdc, hc.maxTmdsKHz, limit, tb->n, gModelRuns, gModelFails);
    N48LOG("HDMI-C rates: other sizes %s (the plane's buffers %u bytes, a 1920x1080 frame %u)", cap ? "listed when they fit the buffers" : gHdmicSizes ? "off: the buffers are the plane's own" : "off", gD1Geom.surf.buf_bytes, gD1Geom.frame_bytes);
    if (gHdmicNoClock) N48LOG("HDMI-C rates: %u timing(s) left out: the display clock that runs (%u kHz) is below 1.015 x their pixel clock", gHdmicNoClock, gHdmicDisp);
    for (uint32_t i = 0; i < tb->n; ++i)
        N48LOG("HDMI-C mode %u: %ux%u %u.%03u Hz, %u kHz, total %ux%u", tb->m[i].id, tb->m[i].t.hActive, tb->m[i].t.vActive, tb->m[i].t.refreshMilliHz() / 1000u, tb->m[i].t.refreshMilliHz() % 1000u,
               tb->m[i].t.pixelClockKHz, tb->m[i].t.hTotal(), tb->m[i].t.vTotal());
    if (!n48hdmic::table_ok(tb->n, gDownSizes != 0u)) { IOFree(tb, sizeof(n48dp2r::Table)); return n48hdmic::kTable; }      // One rate + the smaller sizes is a table
    // the commit: state only (the picture is the boot path's; mode 1 = its raster, its image is read from the registers before the first change)
    gHdmiRoute = &rc;
    gModes = *tb; IOFree(tb, sizeof(n48dp2r::Table));
    gRateMode = 1u; gHdmiMode = n48dp2h::kDviMode; gHdmiScdc = scdc; gHdmiLimitKhz = limit;
    gSinkMask = n48dp2m::kMaskAll; gDrawSizes = 0u; gDrawSize = 0u; gSizes = 0u; gHdmiSizes = cap ? 1u : 0u;      // The HDMI row's size change on route C
    gHdmiAllowed = 1u; gHdmiLive = 1u;
    __atomic_store_n(&gHdmic, 1u, __ATOMIC_RELEASE);
    N48LOG("HDMI-C rates: ADOPTED: the HDMI row drives %s at mode 1 (1920x1080@60, DVI); %u rate(s) for macOS, smaller drawing sizes %s", rc.name, gModes.n, gDownSizes ? "listed" : "off");
    return n48hdmic::kOk;
}
