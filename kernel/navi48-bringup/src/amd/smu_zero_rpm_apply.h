#pragma once
#include "smu_zero_rpm_probe.h"
#include "smu_zero_rpm_profile.h"

namespace n48zero {
constexpr uint32_t OdBytes=156, ComboBytes=5812, ZeroMask=1u<<11;
constexpr uint64_t BudgetUs=1000000, QueryUs=100000, SeparationUs=200000;
enum class State:uint32_t {Absent,Skipped,Applying,AlreadyOff,Applied,Fault,Rejected};
enum class Reason:uint32_t {None,Capture,Profile,Layout,Owner,Time,Serial,Stage,Upload,Read,Copy,Readback,Unsupported,Coherency};
struct Report {
    uint32_t version{1},bytes{sizeof(Report)};
    State state{State::Absent};Reason reason{Reason::None};
    uint32_t uploadAttempted{},count{},reserved[2]{};
    n48board::Profile profile{};
    uint64_t startUs{},endUs{},serialStart{},serialEnd{};
    n48board::Reply upload{};
    uint8_t baseline[OdBytes]{},payload[OdBytes]{};
    n48odprobe::Sample readbacks[2]{};
};
static_assert(sizeof(Report)==33304,"Zero RPM override report ABI");
inline bool same(const uint8_t*a,const uint8_t*b,uint32_t n) {
    for(uint32_t i=0;i<n;++i)if(a[i]!=b[i])return false;return true;
}
inline bool tail(const uint8_t*a,uint32_t begin,uint8_t poison) {
    for(uint32_t i=begin;i<n48odprobe::RawBytes;++i)if(a[i]!=poison)return false;return true;
}
// These two fields changed between real720 exports without a policy write:
// GfxclkFmaxVmax(u16 at84) and GfxclkFmaxVmaxTemperature(u8 at86).
// They are NOT selected by ZeroMask. Ignore only their stability, retain
// their latest captured bytes verbatim in the upload, and keep range checks.
constexpr bool dynamicReference(uint32_t i) {return i>=84 && i<=86;}
inline bool samePolicy(const uint8_t*a,const uint8_t*b) {
    for(uint32_t i=0;i<OdBytes;++i)if(!dynamicReference(i) && a[i]!=b[i])return false;
    return true;
}
inline bool knownOd(const uint8_t*p) {
    const auto mask=n48board::u32(p);
    if(p[60]>1 || (mask!=0 && !(mask==ZeroMask && p[60]==0)))return false;
    const auto referenceMHz=n48board::u16(p+84);
    if(!referenceMHz || referenceMHz>n48board::u16(KnownOd+72) || p[86]>KnownOd[63])return false;
    for(uint32_t i=4;i<OdBytes;++i)if(i!=60 && !dynamicReference(i) && p[i]!=KnownOd[i])return false;
    return true;
}
inline bool payloadFor(const uint8_t*before,const uint8_t*after) {
    if(!knownOd(before) || before[60]!=1 || after[60]!=0 || n48board::u32(after)!=ZeroMask)return false;
    for(uint32_t i=4;i<OdBytes;++i)if(i!=60 && before[i]!=after[i])return false;
    return true;
}
inline Reason qualification(const n48odprobe::Report&r) {
    if(r.version!=1 || r.bytes!=sizeof(r) || r.state!=n48odprobe::State::Captured ||
       r.reason!=n48odprobe::Reason::None || r.count!=3 || r.attempted!=1 || r.reserved[0] || r.reserved[1])return Reason::Capture;
    const auto&p=r.profile;
    if(p.firmware!=0x685000 || p.driverIf!=0x33 || p.scpm!=0x40000000 || p.reserved ||
       !p.epoch || p.epoch==UINT64_MAX || !(p.featuresLo&(1u<<29)))return Reason::Profile;
    if(!r.startUs || r.startUs>UINT64_MAX-n48odprobe::BudgetUs || r.endUs<r.startUs ||
       r.endUs>=r.startUs+n48odprobe::BudgetUs || !r.serialStart || r.serialStart>UINT64_MAX-3 ||
       r.serialEnd!=r.serialStart+3)return Reason::Capture;
    uint64_t previous=r.startUs;
    for(uint32_t i=0;i<3;++i) {
        const auto&s=r.samples[i];const uint32_t size=i?OdBytes:ComboBytes;
        if(s.table!=(i?8u:1u) || s.poison!=(i==2?0x5au:0xa5u) || s.changedEnd!=size ||
           s.reserved || s.reply.reserved || s.reply.sent!=1 || s.reply.response!=1 || s.reply.value ||
           s.serial!=r.serialStart+i+1 || s.sentUs<previous || s.copiedUs<s.sentUs || s.copiedUs>r.endUs ||
           !tail(s.raw,size,uint8_t(s.poison)))return Reason::Capture;
        if(i==2 && s.sentUs-previous<SeparationUs)return Reason::Capture;
        previous=s.copiedUs;
    }
    if(!same(r.samples[0].raw,KnownCombo,ComboBytes) ||
       !samePolicy(r.samples[1].raw,r.samples[2].raw) || !knownOd(r.samples[1].raw) || !knownOd(r.samples[2].raw))return Reason::Layout;
    return Reason::None;
}
// roadmap-4k160 886: byte 60 of the OverDrive table is FanZeroRpmEnable (what apply() clears). In a qualified read it is 0 or 1 (knownOd).
inline bool kept_on(const uint8_t*od) {return od[60]==1;}
inline bool confirmedOff(const Report&r) {
    return r.state==State::AlreadyOff || (r.state==State::Applied && r.count==2);
}

template<class IO> bool apply(IO&io,Report&r,const n48odprobe::Report&capture) {
    if(r.state!=State::Absent)return false;
    r.profile=capture.profile;
    const auto reason=qualification(capture);
    if(reason!=Reason::None){r.state=State::Skipped;r.reason=reason;return true;}
    r.state=State::Applying;r.startUs=io.now();r.serialStart=io.serial();
    auto fail=[&](Reason why){r.state=State::Fault;r.reason=why;r.endUs=io.now();r.serialEnd=io.serial();return false;};
    if(!r.startUs || r.startUs>UINT64_MAX-BudgetUs || r.startUs<capture.endUs ||
       r.startUs-capture.endUs>=QueryUs)return fail(Reason::Time);
    if(r.serialStart!=capture.serialEnd || r.serialStart>UINT64_MAX-3)return fail(Reason::Serial);
    const auto deadline=r.startUs+BudgetUs;
    uint64_t last=r.startUs,serial=r.serialStart;
    auto guard=[&](){
        const auto now=io.now();if(now<last || now>=deadline)return fail(Reason::Time);last=now;
        if(!io.owns(r.profile.epoch))return fail(Reason::Owner);
        const auto after=io.now();if(after<last || after>=deadline)return fail(Reason::Time);last=after;
        if(io.serial()!=serial)return fail(Reason::Serial);return true;
    };
    auto finish=[&](State state,Reason why){r.endUs=io.now();r.serialEnd=io.serial();r.state=state;r.reason=why;return true;};
    if(!guard())return false;
    for(uint32_t i=0;i<OdBytes;++i)r.baseline[i]=r.payload[i]=capture.samples[2].raw[i];
    if(!r.baseline[60])return finish(State::AlreadyOff,Reason::None);
    const bool available=io.available();if(!guard())return false;
    if(!available)return finish(State::Skipped,Reason::Coherency);
    r.payload[0]=0;r.payload[1]=8;r.payload[2]=r.payload[3]=0;r.payload[60]=0;
    if(!payloadFor(r.baseline,r.payload))return fail(Reason::Stage);
    if(!io.stage(r.payload,OdBytes))return fail(Reason::Stage);
    if(!guard())return false;
    r.uploadAttempted=1;
    const auto start=io.now();if(start<last || start>=deadline)return fail(Reason::Time);last=start;
    const auto until=deadline-start<QueryUs?deadline:start+QueryUs;
    if(!io.upload(until,r.upload))return fail(Reason::Upload);
    if(io.serial()!=serial+1 || r.upload.sent!=1)return fail(Reason::Serial);++serial;
    if(!guard())return false;
    if(r.upload.response==0xfe)return finish(State::Rejected,Reason::Unsupported);
    if(r.upload.response!=1 || r.upload.value || r.upload.reserved)return fail(Reason::Upload);
    for(uint32_t i=0;i<2;++i) {
        auto&s=r.readbacks[i];s.table=8;s.poison=i?0x5a:0xa5;
        if(!guard())return false;
        if(!io.prepare(s.poison,n48odprobe::RawBytes))return fail(Reason::Stage);
        if(!guard())return false;
        s.sentUs=io.now();if(s.sentUs<last || s.sentUs>=deadline)return fail(Reason::Time);last=s.sentUs;
        const auto end=deadline-s.sentUs<QueryUs?deadline:s.sentUs+QueryUs;
        if(!io.transfer(8,end,s.reply))return fail(Reason::Read);
        s.serial=io.serial();if(s.serial!=serial+1 || s.reply.sent!=1)return fail(Reason::Serial);++serial;
        if(!guard())return false;
        if(s.reply.response!=1 || s.reply.value || s.reply.reserved)return fail(Reason::Read);
        if(!io.copy(s.raw,n48odprobe::RawBytes))return fail(Reason::Copy);
        if(!guard())return false;
        s.copiedUs=io.now();
        for(uint32_t n=0;n<n48odprobe::RawBytes;++n)if(s.raw[n]!=s.poison)s.changedEnd=n+1;
        ++r.count;
        if(s.changedEnd!=OdBytes || !knownOd(s.raw) || s.raw[60]!=0 ||
           !tail(s.raw,OdBytes,uint8_t(s.poison)))return fail(Reason::Readback);
        for(uint32_t n=4;n<OdBytes;++n)if(n!=60 && !dynamicReference(n) && s.raw[n]!=r.baseline[n])return fail(Reason::Readback);
        if(!i && !io.pause(SeparationUs,deadline))return fail(Reason::Time);
    }
    if(!samePolicy(r.readbacks[0].raw,r.readbacks[1].raw))return fail(Reason::Readback);
    if(!guard())return false;
    return finish(State::Applied,Reason::None);
}
}
