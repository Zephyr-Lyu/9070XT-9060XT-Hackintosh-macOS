#pragma once
#include <stdint.h>

// Exact-board private-start evidence. IF33 is not rejected just for differing
// from upstream's expected IF2e: smu_cmn_check_fw_version logs both versions.
// A public-layout projection is still only an observation, NOT thermal ready.
namespace n48board {
constexpr uint32_t RawBytes=4096, ExternalBytes=412;
constexpr uint64_t BudgetUs=1000000, QueryUs=100000, SeparationUs=200000;
enum class State:uint32_t {Absent,Collecting,Failed,Captured};
enum class Failure:uint32_t {None,Profile,Owner,Time,Prepare,Transfer,Serial,Copy};
enum class Observation:uint32_t {None,Length,Values,Counter,AdvancingCandidate};
struct Profile {uint32_t firmware{},driverIf{},scpm{},featuresLo{},featuresHi{},reserved{};uint64_t epoch{};};
struct Reply {uint32_t sent{},response{},value{},reserved{};};
struct Sample {uint64_t sentUs{},copiedUs{},serial{};Reply reply{};uint32_t poison{},changedEnd{};uint8_t raw[RawBytes]{};};
struct Values {uint32_t counter{},gfxMHz{},memMHz{},edgeC{},hotspotC{},memoryC{},fanRPM{},pwm{},socketW{},gfxActivity{},uclkActivity{};};
struct Report {
 uint32_t version{1},bytes{sizeof(Report)};State state{State::Absent};Failure failure{Failure::None};
 Observation observation{Observation::None};uint32_t count{},attempted{},reserved{};
 Profile profile{};uint64_t startUs{},endUs{},serialStart{},serialEnd{};
 Sample samples[2]{};Values values[2]{};
};
constexpr uint32_t u16(const uint8_t*p){return uint32_t(p[0])|(uint32_t(p[1])<<8);}
constexpr uint32_t u32(const uint8_t*p){return u16(p)|(u16(p+2)<<16);}
inline Values project(const uint8_t*p){
 return {u32(p+104),u16(p+48),u16(p+56),u16(p+140),u16(p+142),u16(p+148),
         u16(p+170),p[168],u16(p+136),u16(p+124),u16(p+126)};
}
inline bool plausible(const Values&v){
 // Zero RPM is a legitimate firmware policy. Do not force a fan speed or
 // derive temperature limits from these plausibility bounds.
 return v.counter!=UINT32_MAX && v.gfxMHz<=4000 && v.memMHz<=4000 &&
   v.edgeC>0 && v.edgeC<=125 && v.hotspotC>=v.edgeC && v.hotspotC<=125 &&
   v.memoryC>0 && v.memoryC<=125 && v.fanRPM<=10000 && v.pwm<=100 &&
   v.socketW<=1000 && v.gfxActivity<=100 && v.uclkActivity<=100;
}
inline Observation assess(Report&r){
 for(unsigned s=0;s<2;++s){
  if(r.samples[s].changedEnd!=ExternalBytes)return Observation::Length;
  r.values[s]=project(r.samples[s].raw);
  if(!plausible(r.values[s]))return Observation::Values;
 }
 if(r.values[1].counter<=r.values[0].counter)return Observation::Counter;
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
 if(last>UINT64_MAX-BudgetUs || !serial || serial>UINT64_MAX-2)return fail(Failure::Time);
 end=last+BudgetUs;
 auto guard=[&](){
  const auto t=io.now();if(t<last || t>=end)return fail(Failure::Time);last=t;
  if(!io.owns(p.epoch))return fail(Failure::Owner);
  const auto after=io.now();if(after<last || after>=end)return fail(Failure::Time);last=after;
  return true;
 };
 for(unsigned s=0;s<2;++s){
  auto&sample=r.samples[s];sample.poison=s?0x5au:0xa5u;
  if(!guard())return false;
  if(io.serial()!=serial)return fail(Failure::Serial);
  r.attempted=1; // private driver-table write retention, before first fill
  if(!io.prepare(sample.poison))return fail(Failure::Prepare);
  if(!guard())return false;
  if(io.serial()!=serial)return fail(Failure::Serial);
  sample.sentUs=io.now();
  const auto limit=end-sample.sentUs<QueryUs?end:sample.sentUs+QueryUs;
  const bool sent=io.transfer(limit,sample.reply);
  sample.serial=io.serial();
  if(!guard())return false;
  if(!sent || !sample.reply.sent || sample.reply.response!=1)return fail(Failure::Transfer);
  if(sample.serial!=serial+1)return fail(Failure::Serial);serial=sample.serial;
  if(!io.copy(sample.raw,RawBytes))return fail(Failure::Copy);
  if(!guard())return false;
  if(io.serial()!=serial)return fail(Failure::Serial);
  sample.copiedUs=io.now();
  for(uint32_t n=0;n<RawBytes;++n)if(sample.raw[n]!=sample.poison)sample.changedEnd=n+1;
  ++r.count;
  if(s==0){
   if(!io.pause(SeparationUs,end))return fail(Failure::Time);
   if(!guard())return false;
  }
 }
 r.observation=assess(r);
 if(!guard())return false;
 r.serialEnd=serial;r.endUs=io.now();r.state=State::Captured;
 return true; // Completed capture, including empty/stale/unknown-layout data.
}
} // namespace n48board
