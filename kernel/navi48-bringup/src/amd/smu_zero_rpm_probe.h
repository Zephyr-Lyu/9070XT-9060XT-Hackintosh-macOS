#pragma once
#include "smu_board_probe.h"

// Optional, private-startup reads needed to qualify the Zero RPM override.
// No overdrive upload or fan setter exists in this recorder.
namespace n48odprobe {
constexpr uint32_t RawBytes=16384, Count=3;
constexpr uint64_t BudgetUs=1000000, QueryUs=100000, SeparationUs=200000;
enum class State:uint32_t {Absent,Capturing,Unavailable,Captured,Fault};
enum class Reason:uint32_t {None,Profile,Owner,Time,Prepare,Transfer,Serial,Copy,Unsupported};
struct Sample {
    uint32_t table{},poison{},changedEnd{},reserved{};
    uint64_t sentUs{},copiedUs{},serial{};
    n48board::Reply reply{};
    uint8_t raw[RawBytes]{};
};
struct Report {
    uint32_t version{1},bytes{sizeof(Report)};
    State state{State::Absent};Reason reason{Reason::None};
    uint32_t count{},attempted{},reserved[2]{};
    n48board::Profile profile{};
    uint64_t startUs{},endUs{},serialStart{},serialEnd{};
    Sample samples[Count]{};
};
static_assert(sizeof(Sample)==16440,"OD sample wire size");
static_assert(sizeof(Report)==49416,"OD report wire size");

template<class IO> bool capture(IO&io,Report&r,const n48board::Profile&p) {
    if(r.state!=State::Absent)return false;
    r.profile=p;
    if(p.firmware!=0x685000 || p.driverIf!=0x33 || p.scpm!=0x40000000 ||
       p.reserved || !p.epoch || p.epoch==UINT64_MAX || !(p.featuresLo&(1u<<29))) {
        r.state=State::Unavailable;r.reason=Reason::Profile;return true;
    }
    r.state=State::Capturing;r.startUs=io.now();r.serialStart=io.serial();
    uint64_t last=r.startUs,serial=r.serialStart;
    auto fail=[&](Reason reason){r.state=State::Fault;r.reason=reason;
        r.endUs=io.now();r.serialEnd=io.serial();return false;};
    if(!last || last>UINT64_MAX-BudgetUs || !serial || serial>UINT64_MAX-Count)
        return fail(Reason::Time);
    const auto deadline=last+BudgetUs;
    auto guard=[&](){
        const auto t=io.now();if(t<last || t>=deadline)return fail(Reason::Time);last=t;
        if(!io.owns(p.epoch))return fail(Reason::Owner);
        const auto after=io.now();if(after<last || after>=deadline)return fail(Reason::Time);
        last=after;return true;
    };
    for(uint32_t i=0;i<Count;++i) {
        auto&s=r.samples[i];s.table=i?8:1;s.poison=i==2?0x5a:0xa5;
        if(!guard())return false;
        if(io.serial()!=serial)return fail(Reason::Serial);
        r.attempted=1;
        if(!io.prepare(s.poison,RawBytes))return fail(Reason::Prepare);
        if(!guard())return false;
        if(io.serial()!=serial)return fail(Reason::Serial);
        s.sentUs=io.now();
        if(s.sentUs<last || s.sentUs>=deadline)return fail(Reason::Time);
        const auto end=deadline-s.sentUs<QueryUs?deadline:s.sentUs+QueryUs;
        if(!io.transfer(s.table,end,s.reply))return fail(Reason::Transfer);
        if(!guard())return false;
        s.serial=io.serial();
        if(s.serial!=serial+1 || !s.reply.sent)return fail(Reason::Serial);
        serial=s.serial;
        // A completed, identity-checked UnknownCmd response makes this
        // optional capture unavailable. It must not be retried or uploaded.
        if(s.reply.response==0xfe) {
            r.state=State::Unavailable;r.reason=Reason::Unsupported;
            r.serialEnd=serial;r.endUs=io.now();return true;
        }
        if(s.reply.response!=1)return fail(Reason::Transfer);
        if(!io.copy(s.raw,RawBytes))return fail(Reason::Copy);
        if(!guard())return false;
        if(io.serial()!=serial)return fail(Reason::Serial);
        s.copiedUs=io.now();
        for(uint32_t n=0;n<RawBytes;++n)if(s.raw[n]!=s.poison)s.changedEnd=n+1;
        ++r.count;
        if(i==1 && !io.pause(SeparationUs,deadline))return fail(Reason::Time);
    }
    if(!guard())return false;
    r.endUs=io.now();r.serialEnd=serial;r.state=State::Captured;return true;
}
}
