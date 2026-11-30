// HDMI40 H1 / H2 DESIGN ONLY. No kernel include, register access or hook.
#ifndef N48_HDMI_FUTURE_PURE_H
#define N48_HDMI_FUTURE_PURE_H
#include "../amd/n48_role_pure.h"
#include "navi48_dp2_live_pure.h"
namespace n48hfuture {
// Display index is a stable ABI identity, NOT the physical display count:
// main = 0, HDMI instance 2 = index 1, DP2 instance 1 = index 2.
constexpr uint32_t kHdmiIndex=1u, kHdmiPipe=2u, kDp2Index=2u, kDp2Pipe=1u;
constexpr uint32_t kHdmiPll=0x17u, kHdmiDig=3u, kHpdInstance=3u;
constexpr uint32_t kPoolKb=1280u, kSegmentKb=64u;
enum class H1Why { Ok, PipeOverlap, DetBudget, ThreeStreamModel, ClockOwner, RateOwners };
struct H1 {
    uint32_t mainPipeMask, dp2PipeMask, hdmiPipeMask;
    uint32_t mainDetPerPipeKb, dp2DetKb, hdmiDetKb, compKb;
    bool threeStreamModel, clockOwner, rateOwners;
};
constexpr uint64_t det_total(const H1 &p) {
    // This design specifically describes the main DSC pair (0 + 3).
    return 2ull*p.mainDetPerPipeKb+p.dp2DetKb+p.hdmiDetKb+p.compKb;
}
constexpr H1Why h1(const H1 &p) {
    if (p.mainPipeMask != 9u || p.dp2PipeMask != 2u || p.hdmiPipeMask != 4u ||
        (p.mainPipeMask&p.dp2PipeMask) || (p.mainPipeMask&p.hdmiPipeMask) || (p.dp2PipeMask&p.hdmiPipeMask)) return H1Why::PipeOverlap;
    if (!p.mainDetPerPipeKb || !p.dp2DetKb || !p.hdmiDetKb || !p.compKb ||
        (p.mainDetPerPipeKb%kSegmentKb) || (p.dp2DetKb%kSegmentKb) || (p.hdmiDetKb%kSegmentKb) || (p.compKb%kSegmentKb) ||
        det_total(p)>kPoolKb) return H1Why::DetBudget;
    if (!p.threeStreamModel) return H1Why::ThreeStreamModel;
    if (!p.clockOwner) return H1Why::ClockOwner;
    if (!p.rateOwners) return H1Why::RateOwners;
    return H1Why::Ok;
}
// The currently assumed DET allotment plus the minimum nonzero COMP segment
// does NOT fit: 448*2 + 192 + 192 + 64 = 1344 > 1280 KiB.
constexpr H1 kCurrent={9u,2u,4u,448u,192u,192u,64u,false,false,false};

// HPD4 (one based) = zero-based HPD3, byte 3 of GPIO_HPD_Y.
// dcn41_ih_to_irq: DCE client 4, generic HPD source 9, context 3.
constexpr bool hdmi_irq(uint32_t client,uint32_t source,uint32_t context) { return client==4u && source==9u && context==3u; }
constexpr uint32_t kTickMs=500u, kPlugTicks=3u, kRetryTicks=10u;
enum class Act { None, PrepareLinkPlane, CancelPending, Offline };
struct Live {
    n48dp2l::State connection;
    uint32_t high, backoff, ticket;
    bool pending;
};
constexpr Live kOffline={{1u,0u,0u,0u},0u,0u,0u,false};
// Deferred thread only; IRQ merely schedules it. Unknown HPD must not look
// like an unplug. ABI5 watcher is a prerequisite for all live hardware work.
constexpr Act tick(Live &s,uint32_t hpdY,bool powerOn,bool watched,bool ownerBusy) {
    if (!watched || hpdY==0xffffffffu) { s.high=0u; s.connection.absent=0u; return Act::None; }
    const bool high=n48role::hdmi_plug(hpdY);
    if (!high) {
        s.high=0u;
        if (s.pending) { s.pending=false; s.backoff=kRetryTicks; return Act::CancelPending; }
        if (n48dp2l::tick(s.connection,false,powerOn,true)) return Act::Offline;
        return Act::None;
    }
    s.connection.absent=0u;
    if (s.connection.online) { s.connection.slept=0u; return Act::None; }
    if (!powerOn) { s.high=0u; return Act::None; }
    if (s.backoff) { --s.backoff; s.high=0u; return Act::None; }
    if (s.high<kPlugTicks) ++s.high;
    if (s.high<kPlugTicks || ownerBusy || s.pending || s.ticket==0xffffffffu) return Act::None;
    s.pending=true; ++s.ticket; return Act::PrepareLinkPlane;
}
// Publish online ONLY after the deferred owner has read EDID, planned the
// stream, brought up the link + held plane and independently verified it.
// Another size must never replace an already published plane (ABI5 rule).
constexpr bool complete(Live &s,uint32_t ticket,bool stillPlugged,bool edidOk,bool samePlane,bool verified) {
    if (!s.pending || !ticket || ticket!=s.ticket) return false;
    s.pending=false; s.high=0u;
    if (!stillPlugged || !edidOk || !samePlane || !verified) { s.backoff=kRetryTicks; return false; }
    s.backoff=0u; return n48dp2l::live(s.connection,true);
}
}
#endif
