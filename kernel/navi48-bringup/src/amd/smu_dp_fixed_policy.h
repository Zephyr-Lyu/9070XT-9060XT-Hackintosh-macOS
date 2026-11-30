#pragma once
#include "smu_boot_dpm.h"
#include "smu_dp_thermal.h"
// This model supports FCLK p-state changes and AMD's41/54us stutter latencies;
// it does NOT require all memory power management to be disabled. UCLK stays
// at the acknowledged top level; active and deep-sleep DCF receive720MHz floors.
// No late UCLK setter, disable-all-features or synthetic firmware receipt.
namespace n48fixed {
constexpr uint32_t DcfClock=9,DcfMHz=720;
constexpr uint64_t BudgetUs=200000;
// roadmap-4k160 E2: PMFW answered the 720 hard minimum with 750000 (E1). 750 is
// accepted ONLY when the caller opts in (boot-arg navi48-dp160-dcf750=1).
constexpr uint32_t AltDcfKHz=750000;
constexpr unsigned ReadbackPolls=20;   // bounded wait for a stable DID after the deep-sleep ACK
inline bool dcfAccepted(uint32_t khz,bool allow750){return khz==720000u||(allow750&&khz==AltDcfKHz);}
enum class Fault:uint32_t {None,Identity,BootReceipt,Thermal,Capabilities,Owner,Time,Send,Status,Readback};
enum class Phase:uint32_t {Fresh,Pinning,Held,Failed};
struct State {
 Phase phase=Phase::Fresh;Fault first=Fault::None;
 n48thermal::Identity owner{};uint64_t acknowledgedSerial=0;
 uint32_t messages=0;bool attempted=false,deepSleepAck=false;
 uint32_t dcfBeforeKHz=0,dcfKHz=0,readbacks=0,hardMinReply=0;   // E2 evidence
};
inline bool fail(State&s,Fault f){if(s.first==Fault::None)s.first=f;s.phase=Phase::Failed;return false;}
inline Fault qualify(const n48dpmem::BootTables&t,const n48dpmem::BootFloor&b,
                     const n48thermal::State&thermal,uint64_t now){
 if(!n48dpmem::valid_boot_tables(t)||t.f.mhz[0]<n48thermalmodel::FclkMinMHz||
    t.soc.mhz[0]<n48thermalmodel::SocMinMHz||t.dcf.mhz[t.dcf.count-1]<DcfMHz)
  return Fault::Capabilities;
 if(thermal.owner.epoch!=t.epoch||thermal.owner.firmware!=t.firmware||thermal.owner.driverIf!=t.driverIf||
    b.epoch!=t.epoch||b.generation!=thermal.owner.generation||
    b.mhz!=n48thermalmodel::UclkMinMHz||b.mhz!=t.u.mhz[t.u.count-1]||
    !b.serial||b.serial<=t.serial||b.serial>=thermal.serial||
    !b.completedUs||b.completedUs<t.capturedUs||b.completedUs>=thermal.firstUs)
  return Fault::BootReceipt;
 if(!n48thermal::current(thermal,thermal.owner,now)||!n48thermal::memoryReady(thermal.memory))return Fault::Thermal;
 return Fault::None;
}
struct Reply {bool attempted=false,ok=false;uint32_t value=0;};
// IO serializes the real DAL operation and accounts for every owned message.
// Its guard never reacquires display/native/cursor locks.
template<class IO> bool acquire(IO&io,State&s,const n48dpmem::BootTables&t,
 const n48dpmem::BootFloor&b,const n48thermal::State&thermal,uint64_t deadline,bool allow750=false){
 if(s.phase!=Phase::Fresh)return false;
 const auto start=io.now();const auto why=qualify(t,b,thermal,start);
 if(why!=Fault::None)return fail(s,why);
 s.owner=thermal.owner;
 if(start>=deadline||start>UINT64_MAX-BudgetUs)return fail(s,Fault::Time);
 const auto end=deadline<start+BudgetUs?deadline:start+BudgetUs;uint64_t last=start;
 auto guard=[&](){auto now=io.now();if(now<last||now>=end)return fail(s,Fault::Time);last=now;
  if(!io.owns(s.owner))return fail(s,Fault::Owner);return true;};
 auto send=[&](uint32_t msg,uint32_t param,uint32_t&value){
  if(!guard())return false;const auto serial=io.serial();if(serial==UINT64_MAX)return fail(s,Fault::Owner);
  const auto r=io.message(msg,param,end);s.attempted|=r.attempted;s.messages+=r.attempted?1u:0u;
  if(!r.attempted||!r.ok)return fail(s,Fault::Send);
  if(io.serial()!=serial+1)return fail(s,Fault::Owner);
  value=r.value;return guard();};
 uint32_t observed=0;
 // Do not alter an unexpected DCF baseline. Clock bridge/DTO assume720MHz.
 if(!guard()||!io.dcfKHz(observed)||observed!=720000||!guard())return fail(s,Fault::Readback);
 s.dcfBeforeKHz=observed;
 s.phase=Phase::Pinning;
 if(!send(9,(DcfClock<<16)|DcfMHz,observed))return false;
 s.hardMinReply=observed;
 bool completed=false;
 for(unsigned n=0;n<100;++n){
  if(!send(0x15,0,observed))return false;
  if(observed&~0x7ffu)return fail(s,Fault::Status);
  if(observed&(1u<<DcfClock)){completed=true;break;}
  if(!io.pause(1000,end))return fail(s,Fault::Time);
 }
 if(!completed)return fail(s,Fault::Status);
 // Linux dcn401 sets this separately from the active hard minimum. The DAL
 // protocol supplies an ACK, not a dedicated deep-sleep readback/status bit.
 // Pin it to the same baseline720 for this bounded trial; no invented query.
 if(!send(0xdu,DcfMHz,observed))return false;
 s.deepSleepAck=true;
 // E2: a DID that is changing reads unstable; wait (bounded) for a stable value and
 // record it. Strict 720 unless the caller opted into PMFW's 750 rounding.
 bool stable=false;
 for(unsigned n=0;n<ReadbackPolls;++n){
  if(!guard())return false;
  ++s.readbacks;
  if(io.dcfKHz(observed)){stable=true;break;}
  if(!io.pause(1000,end))return fail(s,Fault::Time);
 }
 s.dcfKHz=stable?observed:0u;
 if(!stable||!dcfAccepted(observed,allow750)||!guard())return fail(s,Fault::Readback);
 s.acknowledgedSerial=io.serial();s.phase=Phase::Held;return true;
}
inline bool held(const State&s,const n48thermal::Identity&owner){
 return s.phase==Phase::Held&&s.first==Fault::None&&s.attempted&&s.deepSleepAck&&s.messages>=3&&
  s.acknowledgedSerial&&n48thermal::same(s.owner,owner);
}
}
