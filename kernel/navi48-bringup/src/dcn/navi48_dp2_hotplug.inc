// roadmap-4k160 866: the hot-plug watcher of the second DisplayPort display. One kernel thread, started after the first `up`; every 500 ms it reads
// the hot-plug sense bit of the three DisplayPort connectors (reads only) and lets navi48_dp2_hotplug_pure.h decide. The two things it can ask for
// are ordinary ops of the link engine (UNLINK, RELINK<connector>), with the engine's own single-flight flags, ring handling and refusals: a 4K rate
// change or another op in flight answers "busy" and the watcher asks again at the next tick.
// A display that was there at boot can therefore be unplugged and plugged again, into the same or another free DisplayPort connector, while macOS
// keeps its display (pipe 1, the plane and the frame clock never stop). Not covered here: the main display, and a display that was not there at boot.
// Off switch: boot-arg navi48-dp2hp=0; pause / resume at run time: ops HPOFF / HPON.
namespace dp2e {
volatile uint32_t gHpStarted = 0, gHpStop = 0, gHpPaused = 0, gHpAlive = 0;
bool hp_sense(uint32_t real) {
    const Regs r = regs(conn_virt(real));
    const uint32_t v = rd(abs2(r.kHpdStatus));
    return v != 0xffffffffu && (v & 2u) != 0u;
}
// hp1: the observation (navi48_hpd_observe_pure.h). READS ONLY: the three DisplayPort hot-plug status registers the watcher reads anyway and the hot-plug pin word
// (DC_GPIO_HPD_Y, byte 3 = HDMI). A recorded change is one ring-log line and the property Navi48,HotplugSeen; nothing acts on it here.
void hp_observe(n48hpo::State &os) {
    bool sense[n48hpo::kLines];
    for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) sense[i] = hp_sense(i);
    const uint32_t y = rd(abs2(n48port::kHpdY));
    sense[n48hpo::kHdmi] = n48dp2h::hpd_high(y, hr());      // 0.1.110: the HDMI route's byte (3 on UNIPHY_D: (y >> 24) & 1 as before)
    const bool first = os.init == 0u;
    const uint32_t mask = n48hpo::tick(os, sense);
    if (!mask && !first) return;
    const uint32_t mainReal = main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
    char last[96]; last[0] = 0;
    for (uint32_t i = 0; i < n48hpo::kLines; ++i) {
        if (!(mask & (1u << i))) continue;
        const uint32_t r = n48hpo::role(i, mainReal, gUp != 0u, gConnReal);
        N48LOG("hot-plug watch: connector %u (%s connector) %s (change %u of this line)%s", i, n48hpo::role_name(r), os.level[i] ? "now HAS a sink" : "LOST its sink", os.changes[i],
               (n48hpo::handled(r) || (r == 3u && gHdmiAllowed)) ? "" : ": nothing acts on this connector yet (observed only)");      // hp4: the HDMI row acts on it
        snprintf(last, sizeof(last), "connector %u (%s) %s", i, n48hpo::role_name(r), os.level[i] ? "plugged" : "unplugged");
    }
    char text[224];
    snprintf(text, sizeof(text), "DP0 %u DP1 %u DP2 %u HDMI %u (main on %u, second on %u%s); changes %u / %u / %u / %u; last: %s", os.level[0], os.level[1], os.level[2], os.level[3], mainReal, gConnReal,
             gLinkLive ? "" : " - no link", os.changes[0], os.changes[1], os.changes[2], os.changes[3], last[0] ? last : "none since the watcher started");
    if (gDcn.owner) gDcn.owner->setProperty("Navi48,HotplugSeen", text);
}
void hp_thread(void *, wait_result_t) {
    n48dp2hp::State st{};
    n48hpo::State os{};
    n48mm::State mst{};
    Navi48Dp2Report *r = IONew(Navi48Dp2Report, 1);
    while (r && !__atomic_load_n(&gHpStop, __ATOMIC_ACQUIRE)) {
        IOSleep(n48dp2hp::kTickMs);
        if (__atomic_load_n(&gHpStop, __ATOMIC_ACQUIRE)) break;
        if (!gUp || !gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) { gHpState = 0u; st = n48dp2hp::State{}; continue; }
        hp_observe(os);      // hp1: reads only; also while the watcher is paused or an op runs
        {   // hp5: an op of the last tick was refused because a VCN bracket held the display lock: ask the bracket to yield (the VCN runtime ends it)
            const bool busyVcn = __atomic_exchange_n(&gOpBusyVcn, 0u, __ATOMIC_ACQ_REL) != 0u;
            const bool want = n48dp2h::yield_tick(gYield, busyVcn);
            if (want != vcnDisplayYieldWanted()) hpYieldSet(want);
        }
        if (n48dp2h::kick_tick(gKick, gSX[1].acquired, gLive.online != 0u && (gLinkLive || gHdmiLive))) {      // hp4 (968): no frame reached the new display: ask macOS to draw it again
            ++gLive.gen;
            live_notify("redraw request: no frame of the display reached the slot within 3 s");
            gKick.ticks = 0u;      // once per online transition
        }
        if (__atomic_load_n(&gHpPaused, __ATOMIC_ACQUIRE)) { gHpState = 3u; st = n48dp2hp::State{}; continue; }
        gHpState = gLinkLive ? 1u : 2u;
        if (__atomic_load_n(&gBusy, __ATOMIC_ACQUIRE)) continue;                       // an op is running: its connector may be changing under us
        // 917 (stage L2): no display on the link for three seconds (and macOS has the display powered): macOS takes the display out of the desktop
        if (gHdmiLive) { gLive.absent = 0u; gLive.slept = 0u; }      // hp2: a display drives the slot over HDMI: present (n48dp2l::tick's linkLive branch)
        else if (n48dp2l::tick(gLive, gLinkLive != 0u, ::n48fb_dp2_power_on(), live_offline_on())) live_notify("no display on the link");
        // 877 (H-B): the MAIN display's connector lost its sink and one free connector has one: move the main encoder there, then the ordinary return to 60 Hz
        // retrains the link (the rate reconciler brings the wanted rate back). Armed by op MAINHPON; one attempt, then a pause; a stopped move ends it for the boot.
        if (gMainHp && !gMainMoveDead) {
            const uint32_t mainReal = main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
            bool msense[n48port::kDpConnectors], mfree[n48port::kDpConnectors];
            for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) { msense[i] = hp_sense(i); mfree[i] = i != mainReal && i != gConnReal; }
            const n48mm::Decision md = n48mm::tick(mst, mainReal < n48port::kDpConnectors && hp_sense(mainReal), msense, mfree);
            if (md.move) {
                N48LOG("DP main move: the main display's connector %u has no sink, connector %u has one -> op %u", mainReal, md.connector, (uint32_t)N48DP2_OP_MAINMOVE0 + md.connector);
                const uint32_t mbad = dp2((uint32_t)N48DP2_OP_MAINMOVE0 + md.connector, N48DP2_MAGIC, r, nullptr);
                const bool mbusy = !mbad && r->rc == N48DP2_BUSY, mdone = !mbad && r->rc == N48DP2_OK;
                if (!mbusy) n48mm::attempted(mst);
                char text[128];
                uint32_t rrc = 99u;
                if (mdone) {
                    for (uint32_t t = 0; t < 12u; ++t) {      // the return to 60 Hz: "busy" / "not ready, nothing changed" are asked again for six seconds
                        Navi48Dp160TrialReport out{};
                        const uint32_t bad7 = dp160TrialRate(7u, NAVI48_DP160_RETURN_MAGIC, 160u, &out);
                        rrc = bad7 ? 1u : out.rc;
                        if (rrc != 2u && rrc != 4u) break;
                        IOSleep(500);
                    }
                    if (rrc == 3u) gMainMoveDead = 1u;
                }
                snprintf(text, sizeof(text), "connector %u -> %u: move rc %u stage %u reason %u; return to 60 Hz rc %u (0 done; the wanted rate follows by itself)", mainReal, md.connector, mbad ? 99u : r->rc, r->stage, r->reason, rrc);
                N48LOG("DP main move: %s", text);
                if (gDcn.owner) gDcn.owner->setProperty("Navi48,MainMove", text);
                continue;
            }
        }
        // 917 (live swap, stage L2): a relink found a display that is not the one macOS knows: its table, its timing, then macOS is told. One try per relink ("busy"
        // asks again); a refusal leaves everything as it was and stage L1's mode change below is what remains.
        if ((gLinkLive || gHdmiLive) && gLiveWant != 0u) {      // hp2: the HDMI row is adopted the same way
            live_adopt(r);
            if (r->rc == N48DP2_BUSY) continue;
            gLiveWant = 0u;
            const bool adopted = r->rc == N48DP2_OK;
            if (!adopted) ++gLiveRefused;
            N48LOG("DP2 live: adoption -> rc %u stage %u reason %u (%s)", r->rc, r->stage, r->reason, adopted ? "done" : "not done: macOS keeps the display it knows");
            // hp1: a refused FIRST adoption (the idle slot) is never told as "online": the stand-in EDID stays offline (n48dp2i::settle; otherwise 917's rule)
            if (n48dp2i::settle(gLive, slot_known(), adopted)) live_notify(adopted ? "another display adopted" : "a display is back on the link (not adopted)");
            else live_publish(adopted ? "another display adopted" : slot_known() ? "adoption refused" : "the idle slot's first display was not adopted: offline");
            continue;
        }
        // 876 (live swap, stage L1): a relink found a display that does not list the mode the pipe scans (or the boot display came back after such a display):
        // the mode change it asked for, through the ordinary rate engine (its own flags, measurement and way back). One try per relink; "busy" asks again.
        if (gLinkLive && gSwapWant != 0u) {
            const uint32_t want = gSwapWant;
            memset(r, 0, sizeof(*r)); r->version = 1; r->connector = gConnReal;
            dp2RateSet(want, 3000u, r);
            if (r->rc != N48DP2_BUSY) gSwapWant = 0u;
            N48LOG("DP2 live swap: mode %u for the display on the link now -> rc %u stage %u reason %u (from %u, now %u; %u mHz measured)%s", want, r->rc, r->stage, r->reason, r->rate_from, r->rate_now, r->rate_mhz,
                   r->rc == N48DP2_BUSY ? "; busy, asked again at the next tick" : "");
            continue;
        }
        // hp2 (stage P3 / H1): the slot's HDMI row. A sink on the HDMI connector while the slot has no DisplayPort link: OTG1 drives it (op HDMIUP), then its EDID
        // is adopted like another DisplayPort display (gLiveWant, next tick). Its sink gone: back to the unlinked DisplayPort slot (op HDMIDOWN); macOS is told
        // "offline" by the ordinary 3 s rule above. While HDMI drives the slot, DisplayPort sinks are not considered.
        if (gHdmiAllowed && gUp) {
            n48dp2h::Act ha = n48dp2h::tick(gHdmiHp, true, !gLinkLive, gHdmiLive != 0u, hdmi_sense());
            // 0.1.114: a slot that never had a display is lit only when macOS can be given it (an aux framebuffer watches); asked again at every tick
            if (ha == n48dp2h::Act::Up && !n48dp2i::first_light_ok(slot_known(), live_swap_on())) {
                if (!gHdmiWaitWatcher) { gHdmiWaitWatcher = 1u; N48LOG("DP2 hot-plug: the HDMI connector has a sink and the idle slot is free: waiting for the aux framebuffer to watch before it is lit"); }
                ha = n48dp2h::Act::None;
            }
            if (ha != n48dp2h::Act::None) {
                const uint32_t hop = ha == n48dp2h::Act::Up ? (uint32_t)N48DP2_OP_HDMIUP : (uint32_t)N48DP2_OP_HDMIDOWN;
                N48LOG("DP2 hot-plug: the HDMI connector %s -> op %u", ha == n48dp2h::Act::Up ? "has a sink and the slot is free" : "lost its sink", hop);
                const uint32_t hbad = dp2(hop, N48DP2_MAGIC, r, nullptr);
                const bool hbusy = !hbad && r->rc == N48DP2_BUSY, hdone = !hbad && r->rc == N48DP2_OK;
                if (ha == n48dp2h::Act::Up) {
                    n48dp2h::up_result(gHdmiHp, hdone, hbusy);
                    if (hdone) {
                        ++gHpEvents;
                        const bool read = gHdmiEdidLen >= 128u;
                        const bool want917 = gEdidPubValid && read && memcmp(gHdmiEdid, gEdidPub, 128u) != 0 && live_swap_on();
                        const n48dp2i::Relinked rl = n48dp2i::relinked(slot_known(), want917, read, live_swap_on());
                        gLiveWant = rl == n48dp2i::Relinked::Adopt ? 1u : 0u;
                        if (!gLiveWant && rl == n48dp2i::Relinked::Known && n48dp2l::live(gLive, false)) live_notify("the HDMI display is back");
                    } else if (!hbusy) ++gHpFails;
                } else if (hbusy) gHdmiHp.low = n48dp2h::kLowTicks - 1u;      // ask again at the next tick
                else ++gHpEvents;
                N48LOG("DP2 hot-plug: op %u -> rc %u stage %u reason %u (%s); HDMI %s", hop, r->rc, r->stage, r->reason, hbusy ? "busy, asked again" : hdone ? "done" : "not done",
                       gHdmiLive ? "drives the slot" : "off");
                continue;
            }
            if (gHdmiLive) continue;
        }
        bool sense[n48dp2hp::kConnectors], allowed[n48dp2hp::kConnectors];
        for (uint32_t i = 0; i < n48dp2hp::kConnectors; ++i) { allowed[i] = conn_allowed(i); sense[i] = hp_sense(i); }
        const n48dp2hp::Decision d = n48dp2hp::tick(st, gLinkLive != 0u, gConnReal, sense, allowed);
        if (d.act == n48dp2hp::Act::None) continue;
        const uint32_t op = d.act == n48dp2hp::Act::Unlink ? (uint32_t)N48DP2_OP_UNLINK : (uint32_t)N48DP2_OP_RELINK0 + d.connector;
        N48LOG("DP2 hot-plug: connector %u %s -> op %u", d.connector, d.act == n48dp2hp::Act::Unlink ? "lost its sink" : "has a sink", op);
        const uint32_t bad = dp2(op, N48DP2_MAGIC, r, nullptr);
        const bool busy = !bad && r->rc == N48DP2_BUSY, done = !bad && r->rc == N48DP2_OK;
        if (d.act == n48dp2hp::Act::Unlink) { if (busy) st.low = n48dp2hp::kLowTicks - 1u; else ++gHpEvents; }      // an unlink that stopped at a step still left the link marked down
        else { n48dp2hp::relink_result(st, d.connector, done, busy); if (done) ++gHpEvents; else if (!busy) ++gHpFails; }
        // 917 (stage L2): the display macOS knows is back on the link (another one is told after its adoption, at the next tick)
        if (d.act == n48dp2hp::Act::Relink && done && !gLiveWant && slot_known() && n48dp2l::live(gLive, false)) live_notify("the display is back on the link");      // hp1: never with the idle slot's stand-in
        N48LOG("DP2 hot-plug: op %u -> rc %u stage %u reason %u (%s); link %s on connector %u; %u event(s), %u failed relink(s)", op, r->rc, r->stage, r->reason, busy ? "busy, asked again at the next tick" : done ? "done" : "not done",
               gLinkLive ? "LIVE" : "down", gConnReal, gHpEvents, gHpFails);
    }
    if (r) IODelete(r, Navi48Dp2Report, 1);
    gHpState = 0u;
    __atomic_store_n(&gHpAlive, 0u, __ATOMIC_RELEASE);
}
}   // namespace dp2e

void dp2HotplugStart() {
    using namespace dp2e;
    uint32_t v = 1;
    if (PE_parse_boot_argn("navi48-dp2hp", &v, sizeof(v)) && v == 0u) { N48LOG("DP2 hot-plug: boot-arg navi48-dp2hp=0: the watcher is OFF for this boot"); return; }
    if (__atomic_exchange_n(&gHpStarted, 1u, __ATOMIC_ACQ_REL)) return;
    __atomic_store_n(&gHpAlive, 1u, __ATOMIC_RELEASE);
    thread_t th = nullptr;
    if (kernel_thread_start(&hp_thread, nullptr, &th) != KERN_SUCCESS) { __atomic_store_n(&gHpAlive, 0u, __ATOMIC_RELEASE); __atomic_store_n(&gHpStarted, 0u, __ATOMIC_RELEASE); N48LOG("DP2 hot-plug: the watcher thread did not start"); return; }
    thread_deallocate(th);
    N48LOG("DP2 hot-plug: watcher started (connector %u carries the second link)", gConnReal);
    live_publish("watcher started");      // 917: "Navi48,SecondLive" exists from the first boot second on (the aux framebuffer registers later; every event rewrites it)
}
void dp2HotplugPause(bool paused) { __atomic_store_n(&dp2e::gHpPaused, paused ? 1u : 0u, __ATOMIC_RELEASE); N48LOG("DP2 hot-plug: watcher %s", paused ? "paused" : "resumed"); }
// Kext stop: the thread ends within one tick (bounded wait: 2 s)
void dp2HotplugStop() {
    __atomic_store_n(&dp2e::gHpStop, 1u, __ATOMIC_RELEASE);
    for (uint32_t i = 0; i < 2000u && __atomic_load_n(&dp2e::gHpAlive, __ATOMIC_ACQUIRE) != 0u; i++) IOSleep(1);
}
