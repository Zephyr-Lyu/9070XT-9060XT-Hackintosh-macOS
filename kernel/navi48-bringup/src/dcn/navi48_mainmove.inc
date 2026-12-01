// roadmap-4k160 877 (H-B): the main display's cable moved to another DisplayPort connector (rules and the reasons: navi48_mainmove_pure.h).
// Included inside n48dcn after navi48_dp2_hotplug.inc. One op of the second link's engine (MAINMOVE<connector>): it runs under that engine's
// single-flight flags - which are also the 4K transition's flag, so no rate change runs beside it - with that engine's firmware-command ring,
// its checked writer and its report. No link training happens here: the watcher then starts the ordinary return to 60 Hz.
namespace dp2e {
n48mm::Scratch gMmScratch;      // single flight under the engine's flags; never on the kernel stack
struct MmEnv {
    Ctx &c;
    uint32_t rd(uint32_t a) { return dp2e::rd(a); }
    bool put(uint32_t a, uint32_t v) {      // one register to its image value; read back (a register that keeps status bits is only noted)
        if (!wr(c, a, v)) return false;
        const uint32_t b = dp2e::rd(a);
        if (b != v) soft_note(c, a, b, v);
        return true;
    }
    bool tx(uint32_t real, bool on, uint32_t khz) {      // REAL numbers: the firmware is not behind the accessors' exchange
        dcn41_dmub_cmd cmd;
        if (on) dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)real, 1, 0, 4, khz, (uint8_t)(real + 1u), 0, 0, 0xf4, 0);
        else dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)real, 0, 0, 0, 0, (uint8_t)(real + 1u), 0, 0x13, 0xf4, 0);
        return send(c, cmd, on ? 250u : 251u);
    }
    void flip(uint32_t newReal) {
        // 0.1.90: the AUX line follows the transmitter (a regular board: the move is refused on any other, run_main_move)
        if (n48mm::exchange_on(newReal)) { amdgpu::gPortSwap.aux = newReal; amdgpu::gPortSwap.port = newReal; __atomic_store_n(&amdgpu::gPortSwap.on, 1u, __ATOMIC_RELEASE); }
        else { __atomic_store_n(&amdgpu::gPortSwap.on, 0u, __ATOMIC_RELEASE); amdgpu::gPortSwap.port = n48port::kHome; amdgpu::gPortSwap.aux = n48port::kHome; }
        dcn41_dmub_set_port(newReal);
        if (gUp) set_connector(gConnReal);
        ++gMainMoves;
    }
    void sleep_ms(uint32_t ms) { IOSleep(ms); }
};
bool run_main_move(Ctx &c, uint32_t newReal) {
    c.r->stage = 75;
    const bool on = amdgpu::gPortSwap.on != 0u;
    const uint32_t oldReal = main_real(on, amdgpu::gPortSwap.port), seg1 = gDcn.seg[1], seg2 = gDcn.seg[2];
    const bool movable = !gMainMoveDead && !amdgpu::gPortsIrregular && seg2 != 0u && amdgpu::gPortSwap.seg2 == seg2 && amdgpu::gPortSwap.seg1 == seg1 && amdgpu::gPortSwap.hi != 0u;
    const n48dpwant::Link link = dpWantLink();
    const bool live = link == n48dpwant::Link::Live160 || link == n48dpwant::Link::Live144 || link == n48dpwant::Link::Live120;
    const bool sOld = oldReal < n48port::kDpConnectors && hp_sense(oldReal), sNew = newReal < n48port::kDpConnectors && hp_sense(newReal);
    const n48mm::Why why = n48mm::verdict(oldReal, newReal, gUp != 0u, gConnReal, live, sOld, sNew, movable);
    N48LOG("DP main move: connector %u -> %u; main link %s; hot-plug old %u new %u; second link %s on %u; verdict %u", oldReal, newReal, dpWantLinkName(link), sOld, sNew, gUp ? "up" : "down", gConnReal, (uint32_t)why);
    if (why != n48mm::Why::Ok) return stop(c, N48DP2_LAYOUT, 70u + (uint32_t)why, 0, newReal, oldReal);
    MmEnv env{ c };
    n48mm::Result res{};
    const bool ok = n48mm::execute(env, seg1, seg2, oldReal, newReal, conn_virt(newReal), 810000u, gMmScratch, res);      // HBR3 x 4, as the live link had
    c.r->stage = 75u + res.stage;
    if (res.flipped && gDcn.owner) gDcn.owner->setProperty("Navi48,DpConnector", (uint64_t)newReal, 32);
    N48LOG("DP main move: %u encoder register(s) differ; sequence stage %u (5 = complete), mutated %u, exchange flipped %u (now %s, connector %u); back end enable 0x%x, video stream 0x%x; %s",
           res.moves, res.stage, res.mutated, res.flipped, amdgpu::gPortSwap.on ? "ON" : "off", main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port), res.be, res.vid,
           ok ? "done: the return to 60 Hz retrains the link" : res.mutated ? "STOPPED after it had changed something (no further move in this boot; restart if the picture does not return)" : "refused, nothing changed");
    if (!ok && res.mutated) gMainMoveDead = 1;
    if (!ok && !c.faulted) return stop(c, N48DP2_STATE, 80u + res.stage, 0, res.moves, res.mutated);
    return ok;
}
}   // namespace dp2e
