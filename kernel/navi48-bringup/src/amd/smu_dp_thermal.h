#pragma once
#include "smu_board_probe.h"
#include "smu_dp_model_limits.h"

// Exact-board bounded-display-trial admission, NOT a general SMU initializer.
// Linux smu_cmn_check_fw_version logs IF33 vs IF2e without rejecting it.
// The public SMU14 layout is selected only with the known685000/33 tuple,
// exact412-byte coherent export and the retained, byte-checked board PPTable.
// MetricsCounter is not a timestamp: wrap/regression does not reject an export.
namespace n48thermal {
constexpr uint32_t RequiredFeatures=(1u<<3)|(1u<<4)|(1u<<7)|(1u<<23)|(1u<<28)|(1u<<29);
// roadmap-4k160 886: with the firmware's Zero RPM kept (NVRAM navi48-zero-rpm=1) the fans stand still while the card is cool. This
// board's table starts them at a hot spot of 60 C or a memory temperature of 80 C (stop: 50 / 65); under BOTH start temperatures a
// standing fan is the firmware's policy, at or above either one it is a fan that failed to start.
constexpr uint32_t ZeroStartHotspotC=60, ZeroStartMemoryC=80;
inline bool fan_may_stand(bool zeroRpmOff,uint32_t hotspotC,uint32_t memoryC){
    return !zeroRpmOff && hotspotC<ZeroStartHotspotC && memoryC<ZeroStartMemoryC;
}
constexpr uint64_t MaxTransferUs=100000, MinSeparationUs=200000,
    MaxSeparationUs=2000000, MaxAgeUs=1000000, PermitUs=5000000;
// roadmap-4k160 E8 (opt-in navi48-dp160-bootthermal=<s>): the 412-byte metrics of a
// sample may come from the driver's own successful boot TABLE5 export (post-engine
// record) instead of a new export. Live channel/feature queries still run (3 messages).
// The permit then also expires at oldest-boot-copy + the user's age policy.
constexpr uint64_t BootSeedMaxAgeCapUs=120000000;
inline uint64_t bootSeedAgeUs(bool present,uint32_t seconds){
    if(!present||!seconds||uint64_t(seconds)*1000000u>BootSeedMaxAgeCapUs)return 0;
    return uint64_t(seconds)*1000000u;
}
enum class Reason:uint32_t {None,Profile,Policy,Transport,Layout,Time,Features,
    Temperature,Power,Fan,Throttling,Owner,Baseline,Expired,Stopped,Memory};
// Public SMU14 CurrClock values are MHz (not the averaged UCLK field).
// Floors come from this board's fixed160/165 DML calculation. The request
// ACK alone is insufficient: do not send a late UCLK setter to meet them.
struct Clocks {uint32_t socMHz{},uclkMHz{},fclkMHz{},dcfMHz{},channels{};};
inline Clocks clocks(const uint8_t*p,uint32_t channels){
    return {n48board::u32(p+4),n48board::u32(p+8),n48board::u32(p+12),
            n48board::u32(p+36),channels};
}
inline bool memoryReady(const Clocks&c){
    using namespace n48thermalmodel;
    return c.channels==Channels && c.uclkMHz>=UclkMinMHz && c.uclkMHz<=UclkMaxMHz+1u &&
        c.fclkMHz>=FclkMinMHz && c.fclkMHz<=FclkMaxMHz+1u && c.socMHz>=SocMinMHz &&
        c.socMHz<=SocMaxMHz+1u && c.dcfMHz>=DcfMinMHz && c.dcfMHz<=DcfMaxMHz+1u;
}
struct Identity {uint64_t epoch{},generation{};uint32_t token{},firmware{},driverIf{};};
struct Sample {
    Identity owner{};
    uint64_t sentUs{},copiedUs{},serialStart{},serialEnd{};
    uint32_t response{},changedEnd{},featuresLo{},featuresHi{};
    uint32_t idleClampMHz{},umcChannels{};
    bool clampWaived{};   // 891: this boot deliberately requested no GFX maximum (then idleClampMHz is 0)
    bool knownBoardTable{},zeroRpmOff{},automaticFan{},coherent{};
    bool bootSeeded{};uint32_t bootIndex{};uint64_t bootRequestedUs{},bootCopiedUs{};
    uint8_t raw[n48board::ExternalBytes]{};
};
struct State {
    Identity owner{};n48board::Values last{};Clocks memory{};
    uint64_t firstUs{},lastUs{},validUntil{},serial{};
    uint32_t samples{};Reason reason{Reason::Baseline};
    bool qualified{},stopped{};
    bool bootSeeded{};uint64_t bootOldestUs{},bootLastUs{},bootMaxAgeUs{};
};
inline bool same(const Identity&a,const Identity&b){
    return a.epoch==b.epoch&&a.generation==b.generation&&a.token==b.token&&
        a.firmware==b.firmware&&a.driverIf==b.driverIf;
}
inline bool clock_policy_known(uint32_t idleClampMHz,bool waived){return waived?idleClampMHz==0u:idleClampMHz==200u;}
inline Reason inspect(const Sample&s,uint64_t now,uint64_t bootMaxAgeUs=0){
    if(!s.owner.epoch||s.owner.epoch==UINT64_MAX||!s.owner.generation||
       s.owner.generation==UINT64_MAX||!s.owner.token||
       s.owner.firmware!=0x685000||s.owner.driverIf!=0x33)return Reason::Profile;
    // 886: zeroRpmOff is no longer a condition here (it says which fan rule applies below); the table must still be the known one.
    // 891: the clock policy is known in exactly two cases: the 200 MHz maximum was acknowledged, or it was waived on purpose (nothing requested).
    if(!s.knownBoardTable||!s.automaticFan||!clock_policy_known(s.idleClampMHz,s.clampWaived))return Reason::Policy;
    const uint64_t messages=s.bootSeeded?3u:4u;
    if(!s.coherent||s.response!=1||!s.serialStart||s.serialStart>UINT64_MAX-4||
       s.serialEnd!=s.serialStart+messages)return Reason::Transport;
    if(!s.sentUs||s.copiedUs<s.sentUs||s.copiedUs-s.sentUs>=MaxTransferUs||
       now<s.copiedUs||now-s.copiedUs>MaxAgeUs||now>UINT64_MAX-PermitUs)return Reason::Time;
    if(s.bootSeeded&&(!bootMaxAgeUs||bootMaxAgeUs>BootSeedMaxAgeCapUs||s.bootIndex>1||
       !s.bootRequestedUs||s.bootCopiedUs<s.bootRequestedUs||s.bootCopiedUs-s.bootRequestedUs>=MaxTransferUs||
       s.bootCopiedUs>=s.sentUs||now-s.bootCopiedUs>bootMaxAgeUs))return Reason::Time;
    if(s.changedEnd!=n48board::ExternalBytes)return Reason::Layout;
    if((s.featuresLo&RequiredFeatures)!=RequiredFeatures||s.featuresHi==UINT32_MAX)return Reason::Features;
    const auto v=n48board::project(s.raw);
    if(!n48board::plausible(v))return Reason::Layout;
    // Conservative trial-entry bounds, NOT replacement firmware thresholds.
    // Board COMBO thermal limits are110/110/108C; those limits stay untouched.
    if(v.edgeC>=70||v.hotspotC>=85||v.memoryC>=85)return Reason::Temperature;
    // 0.1.79: 120 -> 150 W: right after a system wake the idle desktop reads 127-133 W for many seconds (board TBP ~300 W).
    if(v.socketW>150)return Reason::Power;
    if((v.fanRPM<300||v.pwm<20)&&!fan_may_stand(s.zeroRpmOff,v.hotspotC,v.memoryC))return Reason::Fan;
    for(unsigned i=0;i<21;++i)if(s.raw[172+i])return Reason::Throttling;
    if(!memoryReady(clocks(s.raw,s.umcChannels)))return Reason::Memory;
    return Reason::None;
}
inline bool observe(State&state,const Sample&s,uint64_t now,uint64_t bootMaxAgeUs=0){
    if(state.stopped)return false; // preserve the first refusal
    // Retain the observed values even on a refusal; no stale 'ready' clocks.
    state.last=n48board::project(s.raw);state.memory=clocks(s.raw,s.umcChannels);
    const auto bad=inspect(s,now,bootMaxAgeUs);
    auto stop=[&](Reason r){state.qualified=false;state.validUntil=0;state.stopped=true;state.reason=r;return false;};
    if(bad!=Reason::None)return stop(bad);
    if(state.samples && (!same(state.owner,s.owner)||s.serialStart<state.serial))return stop(Reason::Owner);
    if(state.samples && (s.sentUs<state.lastUs||s.sentUs-state.lastUs<MinSeparationUs))return stop(Reason::Time);
    if(state.samples && state.bootSeeded!=s.bootSeeded)return stop(Reason::Owner);
    if(s.bootSeeded){
        // E8: exactly boot entry 0 then entry 1, separated like live samples.
        if(s.bootIndex!=state.samples||(state.samples&&s.sentUs-state.lastUs>MaxSeparationUs))return stop(Reason::Time);
        if(state.samples&&(s.bootCopiedUs<state.bootLastUs||s.bootCopiedUs-state.bootLastUs<MinSeparationUs||
           s.bootCopiedUs-state.bootLastUs>MaxSeparationUs))return stop(Reason::Time);
        if(!state.samples){state.bootOldestUs=s.bootCopiedUs;state.bootMaxAgeUs=bootMaxAgeUs;}
        else if(state.bootMaxAgeUs!=bootMaxAgeUs)return stop(Reason::Policy);
        state.bootSeeded=true;state.bootLastUs=s.bootCopiedUs;
    }
    if(state.samples && s.sentUs-state.lastUs>MaxSeparationUs){
        // A long pause earns a new baseline, never extends an old permit.
        state.samples=0;state.qualified=false;state.validUntil=0;
    }
    state.owner=s.owner;
    state.serial=s.serialEnd;state.lastUs=s.copiedUs;
    if(!state.samples){state.firstUs=s.copiedUs;state.samples=1;state.reason=Reason::Baseline;return false;}
    if(state.samples!=UINT32_MAX)++state.samples;
    state.qualified=true;state.validUntil=s.copiedUs+PermitUs;state.reason=Reason::None;
    if(state.bootSeeded){
        const auto bootEnd=state.bootOldestUs+state.bootMaxAgeUs;   // both bounded above
        if(bootEnd<state.validUntil)state.validUntil=bootEnd;
        if(state.validUntil<=now){state.qualified=false;state.validUntil=0;state.stopped=true;state.reason=Reason::Expired;return false;}
    }
    return true;
}
inline bool current(const State&s,const Identity&owner,uint64_t now){
    return s.qualified&&!s.stopped&&s.reason==Reason::None&&s.samples>=2&&same(s.owner,owner)&&
        now>=s.lastUs&&now<s.validUntil;
}
} // namespace n48thermal
