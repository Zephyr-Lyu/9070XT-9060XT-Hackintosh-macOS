#pragma once
#include "smu_board_probe.h"

// Opt-in mode2: four observations at/after0,0.2,1,2 seconds from capture
// start. No claim that a fixed wait establishes thermal readiness. Keep the
// proven mode1 implementation and wire layout unchanged.
namespace n48boardseries {
using n48board::State;using n48board::Failure;using n48board::Observation;
using n48board::Profile;using n48board::Sample;using n48board::Values;
constexpr uint32_t Count=4;
constexpr uint64_t BudgetUs=3000000;
constexpr uint64_t AtUs[Count]={0,200000,1000000,2000000};
struct Report {
 uint32_t version{2},bytes{sizeof(Report)};State state{State::Absent};Failure failure{Failure::None};
 Observation observation{Observation::None};uint32_t count{},attempted{},reserved{};
 Profile profile{};uint64_t startUs{},endUs{},serialStart{},serialEnd{};
 Sample samples[Count]{};Values values[Count]{};
};
inline Observation assess(Report&r){
 for(unsigned s=0;s<Count;++s){
  if(r.samples[s].changedEnd!=n48board::ExternalBytes)return Observation::Length;
  r.values[s]=n48board::project(r.samples[s].raw);
  if(!n48board::plausible(r.values[s]))return Observation::Values;
 }
 for(unsigned s=1;s<Count;++s)
  if(r.values[s].counter<=r.values[s-1].counter)return Observation::Counter;
 return Observation::AdvancingCandidate;
}
template<class IO> bool acquire(IO&io,Report&r,const Profile&p){
 if(r.state!=State::Absent)return false;
 r.profile=p;
 if(p.firmware!=0x685000 || p.driverIf!=0x33 || p.scpm!=0x40000000 || p.reserved || !p.epoch){
  r.state=State::Failed;r.failure=Failure::Profile;return false;
 }
 r.state=State::Collecting;r.startUs=io.now();r.serialStart=io.serial();
 uint64_t last=r.startUs,serial=r.serialStart,end=0;
 auto fail=[&](Failure f){r.failure=f;r.state=State::Failed;r.endUs=io.now();r.serialEnd=io.serial();return false;};
 if(last>UINT64_MAX-BudgetUs || !serial || serial>UINT64_MAX-Count)return fail(Failure::Time);
 end=last+BudgetUs;
 auto guard=[&](){
  const auto t=io.now();if(t<last || t>=end)return fail(Failure::Time);last=t;
  if(!io.owns(p.epoch))return fail(Failure::Owner);
  const auto after=io.now();if(after<last || after>=end)return fail(Failure::Time);last=after;
  return true;
 };
 for(unsigned s=0;s<Count;++s){
  auto&sample=r.samples[s];sample.poison=(s&1u)?0x5au:0xa5u;
  if(!guard())return false;
  if(io.serial()!=serial)return fail(Failure::Serial);
  const auto target=r.startUs+AtUs[s];
  const auto now=io.now();
  if(now<last || now>=end)return fail(Failure::Time);
  if(now<target){
   if(!io.pause(target-now,end))return fail(Failure::Time);
   if(!guard())return false;
   if(io.now()<target)return fail(Failure::Time);
  }
  if(io.serial()!=serial)return fail(Failure::Serial);
  r.attempted=1;
  if(!io.prepare(sample.poison))return fail(Failure::Prepare);
  if(!guard())return false;
  if(io.serial()!=serial)return fail(Failure::Serial);
  sample.sentUs=io.now();
  if(sample.sentUs<last || sample.sentUs>=end)return fail(Failure::Time);
  const auto limit=end-sample.sentUs<n48board::QueryUs?end:sample.sentUs+n48board::QueryUs;
  const bool sent=io.transfer(limit,sample.reply);sample.serial=io.serial();
  if(!guard())return false;
  if(!sent || !sample.reply.sent || sample.reply.response!=1)return fail(Failure::Transfer);
  if(sample.serial!=serial+1)return fail(Failure::Serial);serial=sample.serial;
  if(!io.copy(sample.raw,n48board::RawBytes))return fail(Failure::Copy);
  if(!guard())return false;
  if(io.serial()!=serial)return fail(Failure::Serial);
  sample.copiedUs=io.now();
  for(uint32_t n=0;n<n48board::RawBytes;++n)if(sample.raw[n]!=sample.poison)sample.changedEnd=n+1;
  ++r.count;
 }
 r.observation=assess(r);
 if(!guard())return false;
 r.serialEnd=serial;r.endUs=io.now();r.state=State::Captured;
 return true;
}
} // namespace n48boardseries
