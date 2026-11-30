#pragma once
#include <stdint.h>
// VCN46-BEGIN
#include "vcn_decode.h"
// VCN46-END
// VCN45-BEGIN
#include "vcn_runtime45_types.h"
// VCN45-END
namespace n48vcnrt {
constexpr uint32_t Action=110, Words=13;
// VCN46-BEGIN
// VCN60-BEGIN
enum class Op : uint32_t { Status, Up, Down, Ring, Ib, IdleDown, Decode, Dry };
#if 0
// VCN60-END
enum class Op : uint32_t { Status, Up, Down, Ring, Ib, IdleDown, Decode };
// VCN60-BEGIN
#endif
// VCN60-END
#if 0
// VCN46-END
enum class Op : uint32_t { Status, Up, Down, Ring, Ib, IdleDown };
// VCN46-BEGIN
#endif
// VCN46-END
enum class Code : uint32_t {
 Ok, Disabled, Argument, Busy, Device, Discovery, HighRate, Round, Held,
 Owner, Mailbox, Transport, Divider, Frames, Quarantined, AlreadyUp,
 NotUp, ClosedPhase, Timer, Closing
// VCN45-BEGIN
, Tested, Resources, Firmware, PspBusy, PspUncertain, RingFailed, IbFailed, StopFailed
// VCN46-BEGIN
, DecodeFailed
// VCN46-END
// VCN45-END
// VCN60-BEGIN
, WindowBeforePower
// VCN60-END
};
inline const char *name(Code c) {
 switch(c) {
#define VCN_NAME(x,s) case Code::x:return s
 VCN_NAME(Ok,"OK"); VCN_NAME(Disabled,"switch-off"); VCN_NAME(Argument,"argument");
 VCN_NAME(Busy,"busy"); VCN_NAME(Device,"device"); VCN_NAME(Discovery,"discovery");
 VCN_NAME(HighRate,"main-not-60Hz"); VCN_NAME(Round,"display-round-active");
 VCN_NAME(Held,"160Hz-state-held"); VCN_NAME(Owner,"owner-unavailable");
 VCN_NAME(Mailbox,"mailbox-not-ready"); VCN_NAME(Transport,"SMU-uncertain");
 VCN_NAME(Divider,"DCF-DID-not-25"); VCN_NAME(Frames,"frame-sample-failed");
 VCN_NAME(Quarantined,"quarantined-reboot-required"); VCN_NAME(AlreadyUp,"already-up");
 VCN_NAME(NotUp,"not-powered-by-us"); VCN_NAME(ClosedPhase,"R2-R3-closed-PSP-owner-missing");
 VCN_NAME(Timer,"idle-timer-unavailable"); VCN_NAME(Closing,"closing");
// VCN45-BEGIN
 VCN_NAME(Tested,"already-tested-this-boot"); VCN_NAME(Resources,"resources-retained-failure");
 VCN_NAME(Firmware,"firmware-validation"); VCN_NAME(PspBusy,"PSP-owner-busy");
 VCN_NAME(PspUncertain,"PSP-uncertain"); VCN_NAME(RingFailed,"ring-failed");
 VCN_NAME(IbFailed,"ib-failed"); VCN_NAME(StopFailed,"DPG-stop-unverified");
// VCN45-END
// VCN46-BEGIN
// VCN60-BEGIN
 VCN_NAME(WindowBeforePower,"window-check-failed-before-power");
// VCN60-END
 VCN_NAME(DecodeFailed,"decode-failed");
// VCN46-END
#undef VCN_NAME
 } return "unknown";
}
inline const char *opName(Op op) {
 switch(op){case Op::Status:return "status";case Op::Up:return "up";case Op::Down:return "down";
// VCN46-BEGIN
// VCN60-BEGIN
 case Op::Dry:return "dry";
// VCN60-END
 case Op::Decode:return "decode";
// VCN46-END
 case Op::Ring:return "ring";case Op::Ib:return "ib";case Op::IdleDown:return "idle-down";}return "invalid";
}
struct State { bool enabled, powered, quarantined, reserved; uint64_t lastUs; };
struct Snapshot {
 uint32_t dfsF,dfsD,pll,power,status,vcpu,mainMilliHz,activity,lit;
 uint32_t frames[4],position[4],delta[4],elapsedUs;
};
struct Report {
 Code code; Op op; uint32_t flags, discovery, firmware, response, sent;
 Snapshot before,after;
// VCN45-BEGIN
 TestEvidence test;
// VCN46-BEGIN
 n48vcn46::Evidence decode;
// VCN46-END
// VCN45-END
};
inline uint64_t pair(uint32_t lo,uint32_t hi){return uint64_t(lo)|(uint64_t(hi)<<32);}
// All thirteen extra scalar words; low/high halves are defined explicitly.
inline void pack(const Report&r,uint64_t *w) {
 w[0]=uint64_t(r.code)|(uint64_t(uint32_t(r.op)&0xffffu)<<16)|(uint64_t(r.flags)<<32)|(1ull<<56);
 w[1]=pair(r.discovery,r.firmware); w[2]=pair(r.before.dfsF,r.after.dfsF);
 w[3]=pair(r.before.dfsD,r.after.dfsD); w[4]=pair(r.before.pll,r.after.pll);
 w[5]=pair(r.after.power,r.after.status); w[6]=pair(r.after.vcpu,r.response);
 w[7]=pair(r.after.mainMilliHz,r.after.activity); w[8]=pair(r.before.lit,r.after.lit);
 for(unsigned i=0;i<4;++i)w[9+i]=pair(r.before.delta[i],r.after.delta[i]);
}
// 0.0.975 (card, 18 Nov 2026): the VCN stays powered kIdleUs after its last use (was 10 s). A power-up takes 0.63 - 0.93 s (the frame-rate
// check of the bracket is at least 250 ms, then the PSP firmware load and the start), and a browser ends its decoder when the video's tab is
// hidden: coming back to the tab after more than 10 s showed the picture that much late (the user: "video sekmesine dönünce"); with the VCN
// kept powered by a decode every 6 s the picture came at once. kIdleLateUs: how long after that an idle power-down may still be refused
// (a busy shared lock) before the state machine is quarantined, 1 s as before. tests/vcn_idle_test.cpp.
constexpr uint64_t kIdleUs=120000000ull, kIdleLateUs=1000000ull;
inline bool idleDue(const State&s,uint64_t now) {
 return s.enabled&&s.powered&&!s.quarantined&&now>=s.lastUs&&now-s.lastUs>kIdleUs;
}
// The idle power-down was due and tried, and the VCN is still powered kIdleLateUs past the due time.
inline bool idleOverdue(const State&s,uint64_t now) { return idleDue(s,now)&&now-s.lastUs>kIdleUs+kIdleLateUs; }
// 0.1.9 (video on monitors other than the qualified one; first for the RX 9060 XT testers): activity bit 2 (value 4) = the main display
// is a FOREIGN one (the driver runs it in its firmware mode, no rate engine owns it) AND its pixel clock is at most kForeignMaxPixHz.
// Then any steady refresh rate is admitted, not only 59..61 Hz. Why this is the same case as the proven 60 Hz one: the 60 Hz rule was
// written for the qualified 3840 x 2160 monitor, whose 120 / 144 / 160 Hz modes need more DCFCLK than the idle divider gives (those
// modes have their own bracket, vcn50 / 55 / 60). What the power-up really depends on is the DCF divider, and execute() still demands
// dfsD == 25 before a power-up and after a power-down. Measured 24 Nov 2026 on a tester's RX 9060 XT at 1920 x 1080 @ 144 Hz
// (346.5 MHz, report 20261124-235129 probe.txt): dfsF 0x19, dfsD 0x19 = 25, the idle divider, exactly as on the reference card at
// 3840 x 2160 @ 60 (533.25 MHz). The bound is that proven pixel clock: a foreign mode that asks more of the display clocks stays refused.
constexpr uint64_t kForeignMaxPixHz=533250000ull;
constexpr uint32_t kForeignMinMilliHz=23000u,kForeignMaxMilliHz=250000u;
inline Code displayReason(const Snapshot&s) {
 if(s.activity&2u)return Code::Held;
 if(s.activity&1u)return Code::Round;
 if(s.activity&4u)return s.mainMilliHz>=kForeignMinMilliHz&&s.mainMilliHz<=kForeignMaxMilliHz?Code::Ok:Code::HighRate;
 return s.mainMilliHz>=59000u&&s.mainMilliHz<=61000u?Code::Ok:Code::HighRate;
}
inline void flags(const State&s,Report&r) {
 r.flags=(s.enabled?1u:0u)|(s.powered?2u:0u)|(s.quarantined?4u:0u)|(s.reserved?8u:0u)|(r.sent?16u:0u);
}
// Host and kext execute this same transaction. Env owns the actual exclusion,
// bounded transport and read-only measurements. No IO on off/invalid/closed ops.
template<class E> Code execute(State&s,Op op,E&e,Report&r) {
 r={};r.op=op;
 auto finish=[&](Code c){r.code=c;flags(s,r);return c;};
 if(!s.enabled)return finish(Code::Disabled);
 if(uint32_t(op)>uint32_t(Op::IdleDown))return finish(Code::Argument);
 if(op==Op::Ring||op==Op::Ib)return finish(Code::ClosedPhase);
 if(op==Op::Status){const auto c=e.snapshot(r.after,false);r.before=r.after;
  if(s.powered&&!s.quarantined)s.lastUs=e.now();return finish(c);}
 if(s.quarantined)return finish(Code::Quarantined);
 if(op==Op::Up&&s.powered)return finish(Code::AlreadyUp);
 if(op!=Op::Up&&!s.powered)return finish(Code::NotUp);
 const bool up=op==Op::Up;
 if(up){const auto c=e.acquire();if(c!=Code::Ok)return finish(c);s.reserved=true;}
 auto fail=[&](Code c,bool uncertain){
  if(uncertain)s.quarantined=true;
  if(up&&!uncertain){e.release();s.reserved=false;}
  return finish(c);
 };
 auto c=e.snapshot(r.before,true);
 if(c!=Code::Ok)return fail(c,!up);
 c=displayReason(r.before);if(c!=Code::Ok)return fail(c,!up);
 if(up&&r.before.dfsD!=25u)return fail(Code::Divider,false);
 const auto sentCode=e.send(up,r.response,r.sent);
 // Capture evidence even after an uncertain answer; never send cleanup/retry.
 if(up&&sentCode==Code::Ok)s.powered=true;
 c=e.snapshot(r.after,true);
 if(sentCode!=Code::Ok)return fail(sentCode,r.sent||!up||sentCode==Code::Mailbox);
 if(c!=Code::Ok)return fail(c,true);
 if(displayReason(r.after)!=Code::Ok||r.after.lit!=r.before.lit)return fail(Code::Frames,true);
 if(!up&&r.after.dfsD!=25u)return fail(Code::Divider,true);
 if(!up){s.powered=false;e.release();s.reserved=false;}
 s.lastUs=e.now();return finish(Code::Ok);
}
}
