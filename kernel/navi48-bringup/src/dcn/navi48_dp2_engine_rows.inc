// Included in n48dcn after navi48_dp2_rate.inc. Option 4, stage 4b: the 4K's 120 / 144 / 160 Hz rows of the SECOND DisplayPort display
// (rules: navi48_dp2_engine_rows_pure.h). Everything here answers "not the engine's" unless dp2EngineTarget() (navi48-4k2=1 + the engine
// view on): the aux framebuffer then sees exactly the old rows and the old answers.

static bool dp2EngineGate(const struct N48DispSnap *s, n48e2r::Gate *g) {
    if (!s || !g) return false;
    const bool clash = n48dp2r::find(dp2e::gModes, n48e2r::kId120) || n48dp2r::find(dp2e::gModes, n48e2r::kId144) || n48dp2r::find(dp2e::gModes, n48e2r::kId160);
    // 10 Dec 2026 (hot-plug): a relink put the 4K on another connector than the view's: the engine cannot reach it there, no engine row is honoured
    const bool reach = dp2EngineTarget() && dp2e::gConnReal == gDpView.port;
    *g = n48e2r::Gate{ dp2EngineRoute(), reach, clash, s->w, s->h, dp2e::gDrawSizes != 0u, __atomic_load_n(&gDp2EngMaxHz, __ATOMIC_ACQUIRE) };
    return true;
}
bool dp2EngineRow(const struct N48DispSnap *s, uint32_t k, struct N48DispMode4 *out) {
    n48e2r::Gate g{};
    return dp2EngineGate(s, &g) && n48e2r::row(g, k, out);
}
static bool dp2EngineOffered(const struct N48DispSnap *s, uint32_t mode) {
    n48e2r::Gate g{};
    return dp2EngineGate(s, &g) && n48e2r::offered_mode(g, mode);
}
// The mode the link scans, as mode_state answers it (rate id | drawing-size step << 8; an engine row carries a larger drawing size only).
static uint32_t dp2EngineNow(const n48e2r::State &st) {
    return n48dp2m::mode_id(st.now, n48e2r::is_engine(st.now) ? n48e2r::engine_step(dp2DrawSize()) : dp2DrawSize());
}
bool dp2EngineModeState(uint32_t *now, uint32_t *flags) {
    if (!now || !flags || !dp2EngineTarget()) return false;
    const n48e2r::State st = n48e2r::state(dpWantLink(), dp2EngSelGet(), dp2RateMode(), gDpWant.dropped() || gDpWant.ended());
    *now = dp2EngineNow(st); *flags = st.flags | (dp2RateBusy() ? N48_MST_BUSY : 0u);
    return true;
}
// set_mode of the second display while the engine serves it. Nothing is programmed here: the selection is recorded and the want tick runs
// the engine (dpWantTick -> dp160TrialRate). The answer is N48_SMR_OK with the selected id (as RDNA4FB answers macOS for the main
// display); mode_state then says what the link really does (BUSY while the engine runs, RECOVERED when it gave the high rate up).
int dp2EngineSetMode(const struct N48DispSnap *s, uint32_t mode, uint32_t *now) {
    if (!now || !s || !dp2EngineTarget()) return -1;
    const uint32_t rate = n48dp2m::rate_of(mode), step = n48dp2m::size_of(mode);
    const n48dpwant::Link link = dpWantLink();
    const n48e2r::Selection cur = dp2EngSelGet();
    uint32_t fl = 0;
    if (n48e2r::is_engine(rate)) {
        const uint32_t hz = n48e2r::hz_of(rate);
        // The same rate at another drawing size while the link already scans it: nothing to run, the step alone is recorded.
        const bool sizeOnly = cur.milliHz == hz * 1000u && n48e2r::live_at(link, hz);
        if (!dp2EngineOffered(s, mode) || (!sizeOnly && !dp2EngSelect(rate, N48_DISP_MODE_LIVE))) {
            (void)dp2EngineModeState(now, &fl);
            N48LOG("DP2 engine rows: mode %#x REFUSED (the row is not offered)", mode);
            return *now ? N48_SMR_REFUSED : N48_SMR_FAILED;
        }
        dp2SetDrawSize(step);
        *now = mode;
        if (sizeOnly) N48LOG("DP2 engine rows: macOS selected drawing-size step %u at %u Hz (mode %#x); link %s: nothing to run", step, hz, mode, dpWantLinkName(link));
        else { N48LOG("DP2 engine rows: macOS selected %u Hz (mode %#x, drawing-size step %u); link %s: the want tick runs the engine", hz, mode, step, dpWantLinkName(link)); dpWantKick(); }
        return N48_SMR_OK;
    }
    if (n48e2r::table_change_ok(link, cur)) return -1;   // at 60 with 60 wanted: the table's own rows as before
    if (rate == N48_DISP_MODE_LIVE && dp2EngSelect(rate, N48_DISP_MODE_LIVE)) {   // the 4K's own 60 Hz row: back to 60 through the engine
        dp2SetDrawSize(step);
        *now = mode;
        N48LOG("DP2 engine rows: macOS selected the 60 Hz row (mode %#x); link %s: the want tick returns the engine to 60", mode, dpWantLinkName(link));
        dpWantKick();
        return N48_SMR_OK;
    }
    (void)dp2EngineModeState(now, &fl);
    N48LOG("DP2 engine rows: mode %#x refused while the engine is high or busy (link %s): every change goes through the 60 Hz row", mode, dpWantLinkName(link));
    return N48_SMR_BUSY;
}

// Option 4, stage 5: the native boot found the layout of n48e2r::boot (a foreign DisplayPort main display on connector 1 / pipe 0, the
// qualified 4K as the second DisplayPort display on connector `port` / pipe 1). From here on the engine addresses the 4K through the view:
// its connector 1 = `port`, its pipe 0 = the hardware's pipe 1, its "second display on pipe 1" = the main display on the hardware's pipe 0.
// The firmware's transmitter commands of the engine name the same connector (dcn41_dmub_set_port; only the engine's three packets use
// that translation: dcn41_dp_source / _phy / _stop; every other link builds its commands with real numbers). Nothing is written to the
// hardware here. 0 = on; otherwise nothing was changed.
uint32_t dp2EngineViewBoot(uint32_t port){
 if(!gDcn.dev||!gDcn.seg[1]||!gDcn.seg[2]||!gDcn.seg[3])return 1u;
 if(port>2u||port==n48port::kHome||amdgpu::gPortSwap.on||gDpView.on||dcn41_dmub_port()!=n48port::kHome)return 2u;
 if(__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)!=0u||gDpTransport.touched)return 3u;   // the engine already ran in this boot
 // Stage 6: this layout stands on the foreign main display's clock hold (the second display's 4K60 runs on its floors). The engine can only
 // run under that owner and from those floors: without the hold, or when the shared clock controller cannot take the floors as its rest
 // clocks, the view stays off (the boot is then the boot before stage 5; no row is listed that could not be honoured).
 if(!dpMainForeign()||!dpForeignHold(nullptr,nullptr,nullptr)){N48LOG("DP2 engine: view NOT turned on: the boot's foreign clock hold is not held (NVRAM navi48-foreign-clk=1 needed)");return 5u;}
 {char rb[220];const bool ok=amdgpu::dal_dp_shared_clock_boot_rebase_external(*gDcn.dev,gDcn.seg[1],rb,sizeof(rb));
  N48LOG("DP2 engine: shared clock controller on the foreign floors: %s",rb);
  if(!ok)return 6u;}
 n48view::View v{};
 v.pipes=true;v.port=port;v.aux=port;v.seg[1]=gDcn.seg[1];v.seg[2]=gDcn.seg[2];v.seg[3]=gDcn.seg[3];v.on=true;
 gDpView=v;
 dcn41_dmub_set_port(port);
 __atomic_store_n(&gDp2EngRoute,1u,__ATOMIC_RELEASE);
 dpprod::latch(true);   // every producer / scan / owner boundary of the engine is the second display's from here on (the read-only plan too)
 N48LOG("DP2 engine: the 4K engine's view is ON: its connector 1 = connector %u, its pipe 0 = pipe 1 (the 4K), its pipe 1 = pipe 0 (the main display); target %u",
  port,(unsigned)dp2EngineTarget());
 return dp2EngineTarget()?0u:4u;
}
