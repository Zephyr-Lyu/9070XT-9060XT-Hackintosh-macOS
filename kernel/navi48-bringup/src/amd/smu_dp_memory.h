#pragma once
#include <stdint.h>
#include "smu_boot_dpm.h"
// DCN401 DAL protocol, NOT the similarly numbered PPSMC mailbox.
// Pinned Linux v6.16 evidence: card-data/dp-memory-linux-evidence.json.
// This controller has no automatic release/downclock, including on failures.
// Adapter must serialize the entire call with both mailbox users and the DP
// lease. A Qualified receipt proves only query provenance; Held additionally
// proves acknowledged policy ownership. Neither measures actual UCLK frequency.
namespace n48dpmem {
constexpr uint32_t Uclk=2,Fclk=3,Dispclk=6,Dppclk=7;
constexpr uint32_t GetVersion=2,GetInterface=3,GetHeader=4,HardMin=9,
 GetDpm=11,Status=21,Active=24,Idle=25,AllowPstate=26;
// 687: PPSMC IDs (smu_v14_0_2_ppsmc.h) for the boot-table owner path.
constexpr uint32_t PpsmcVersion=2,PpsmcInterface=3,PpsmcHardMin=0x1b;
enum class Fault:uint32_t {None,Owner,Deadline,Query,Version,Table,Send,Status,Interference};
enum class Phase:uint32_t {Empty,Querying,Floor,IdleFloor,Pstate,Held,Failed,Qualified};
struct Reply {bool sent=false,ok=false;uint32_t value=0;};
struct State {
 uint32_t token=0,firmware=0,driverIf=0,header=0,step=0;
 Table u{},f{},disp{},dpp{};Phase phase=Phase::Empty;Fault first=Fault::None;
 bool attempted=false,policyAttempted=false,idleDpm=false;
 uint64_t receipt=0,qualifiedUntil=0,policyBudgetUs=0;
 // Zero denotes the legacy same-transaction DAL table-query path.
 uint64_t capabilityEpoch=0;
 // 687: every request of this owner goes to PPSMC; DAL is never used.
 bool ppsmc=false;
};
struct Io {
 void*ctx;
 bool(*owns)(void*,uint32_t);
 // Generation changes for EVERY DAL/PPSMC request, including failed requests.
 uint64_t(*serial)(void*);
 Reply(*message)(void*,uint32_t,uint32_t,uint64_t);
 uint64_t(*now)(void*);
 void(*sleep)(void*,uint32_t);
 // Kernel-owned current-epoch check, not a caller-provided "qualified" bit.
 bool(*capabilitiesCurrent)(void*,uint64_t)=nullptr;
};
inline bool fail(State&s,Fault f){if(s.first==Fault::None)s.first=f;s.phase=Phase::Failed;return false;}
inline bool capabilities_current(const Io&i,const State&s){
 return !s.capabilityEpoch||(i.capabilitiesCurrent&&i.capabilitiesCurrent(i.ctx,s.capabilityEpoch));
}
inline bool guard(const Io&i,State&s,uint64_t begin,uint64_t end){
 if(!i.owns(i.ctx,s.token))return fail(s,Fault::Owner);
 if(!capabilities_current(i,s))return fail(s,Fault::Interference);
 auto t=i.now(i.ctx);if(t<begin||t>=end)return fail(s,Fault::Deadline);
 return true;
}
inline bool send(const Io&i,State&s,uint32_t msg,uint32_t arg,uint64_t b,uint64_t e,uint32_t&v,bool policy){
 if(!guard(i,s,b,e))return false;
 const auto serial=i.serial(i.ctx);if(serial==UINT64_MAX)return fail(s,Fault::Interference);
 ++s.step;const auto r=i.message(i.ctx,msg,arg,e);
 s.attempted|=r.sent;s.policyAttempted|=r.sent&&policy;
 if(!r.ok||!r.sent)return fail(s,policy?Fault::Send:Fault::Query);
 if(i.serial(i.ctx)!=serial+1)return fail(s,Fault::Interference);
 if(!guard(i,s,b,e))return false;
 v=r.value;return true;
}
inline bool table(const Io&i,State&s,Table&t,uint32_t clk,uint64_t b,uint64_t e){
 if(!send(i,s,GetDpm,(clk<<16)|255,b,e,t.descriptor,false))return false;
 // Sweep/forced DPM conflicts with this owner; don't reinterpret its table.
 if((t.descriptor&0x60000000u)||(t.descriptor&~0xf00000ffu))return fail(s,Fault::Table);
 t.count=(t.descriptor&0x80000000u)?2u:t.descriptor&255u;
 if(!t.count||t.count>MaxLevels)return fail(s,Fault::Table);
 for(uint32_t n=0;n<t.count;++n){uint32_t v=0;
  if(!send(i,s,GetDpm,(clk<<16)|n,b,e,v,false))return false;
  t.mhz[n]=v&65535u;
  if(!t.mhz[n]||t.mhz[n]==65535u||(n&&t.mhz[n]<t.mhz[n-1]))return fail(s,Fault::Table);
 }return true;
}
inline bool floor(const Io&i,State&s,uint32_t msg,uint32_t arg,uint64_t b,uint64_t e){
 uint32_t v=0;if(!send(i,s,msg,arg,b,e,v,true))return false;
 // Linux waits for PPCLK_UCLK completion after active AND idle requests.
 for(unsigned n=0;n<1000;++n){
  if(!send(i,s,Status,0,b,e,v,false))return false;
  if(v&~0x7ffu)return fail(s,Fault::Status);
  if(v&(1u<<Uclk))return true;
  i.sleep(i.ctx,1000); // microseconds; deadline is shared across all steps
 }return fail(s,Fault::Status);
}
// Only Navi48 GC12.0.1 is supported. Query versions/tables while presentation
// is still open. The same mailbox token remains reserved until policy acquire;
// no cached JSON, earlier boot's maxima or caller-supplied "qualified" booleans.
inline bool qualify(const Io&i,State&s,uint32_t token,uint32_t gcVersion,uint64_t deadline=UINT64_MAX){
 if(!i.owns||!i.serial||!i.message||!i.now||!i.sleep||!token||gcVersion!=0x0c0001u||
    s.phase!=Phase::Empty||!i.owns(i.ctx,token))return false;
 const auto b=i.now(i.ctx);if(b>UINT64_MAX-2000000u||b>=deadline)return false;
 const auto limit=b+1000000u;const auto e=deadline<limit?deadline:limit;
 s.token=token;s.phase=Phase::Querying;
 if(!send(i,s,GetVersion,0,b,e,s.firmware,false)||!send(i,s,GetInterface,0,b,e,s.driverIf,false)||
    !send(i,s,GetHeader,0,b,e,s.header,false))return false;
 // Same-card DAL replies captured in the approved678 GO: 0x685000/0x33/1.
 // SMU14_DRIVER_IF_VERSION=1 in the stripped Linux header is not what this
 // firmware returns to DAL GetDriverIfVersion. Admit only this observed
 // firmware/interface/header tuple on the GC12.0.1 checked above; this is
 // not permission to transfer PPSMC tables or accept other firmware ABIs.
 // Fresh DPM tables, command acknowledgements and status still qualify policy.
 if(s.firmware!=0x00685000u||s.driverIf!=0x33u||s.header!=1u)return fail(s,Fault::Version);
 s.idleDpm=s.firmware>=0x661300u; // dcn401_is_ppclk_idle_dpm_enabled
 if(!table(i,s,s.u,Uclk,b,e))return false;
 if(s.idleDpm&&!table(i,s,s.f,Fclk,b,e))return false;
 // dcn401's active/idle policy also requires multi-level UCLK AND FCLK.
 // This fixed profile has no qualified single-level fallback.
 if(s.idleDpm&&(s.u.count<2u||s.f.count<2u))return fail(s,Fault::Table);
 // The subsequent DP-only DISPCLK request is bounded by tables earned under
 // this same owner, never the legacy E1b cache from an earlier diagnostic.
 if(!table(i,s,s.disp,Dispclk,b,e)||!table(i,s,s.dpp,Dppclk,b,e))return false;
 const auto u=s.u.mhz[s.u.count-1];
 // Fixed dual4K120/1080p165 plan minimums, MHz. Reporting a valid but
 // insufficient DPM table is not evidence that this display plan fits.
 if(u<1187u||(s.idleDpm&&s.f.mhz[s.f.count-1]<313u)||
    s.disp.mhz[s.disp.count-1]<621u||s.dpp.mhz[s.dpp.count-1]<600u)return fail(s,Fault::Table);
 // Preserve one second TOTAL for query plus policy waiting. The intervening
 // display preflight/quiesce also remains bounded by the outer two seconds.
 const auto done=i.now(i.ctx);
 if(done<b||done>=e)return fail(s,Fault::Deadline);
 s.policyBudgetUs=1000000u-(done-b);
 s.receipt=i.serial(i.ctx);
 s.qualifiedUntil=deadline<b+2000000u?deadline:b+2000000u;
 s.phase=Phase::Qualified;return true;
}
// A separate opt-in source of capabilities. The current boot's private
// snapshot is validated again, but NEVER acts as a fresh firmware-health or
// policy receipt: identity and status are queried under this DP owner while
// presentation is still open. No GetDpm or historical-data fallback here.
inline bool qualify_boot(const Io&i,State&s,uint32_t token,uint32_t gcVersion,
                         const BootTables&caps,uint64_t deadline=UINT64_MAX){
 if(!i.owns||!i.serial||!i.message||!i.now||!i.sleep||!i.capabilitiesCurrent||
    !token||gcVersion!=0x0c0001u||s.phase!=Phase::Empty||!i.owns(i.ctx,token))return false;
 const auto b=i.now(i.ctx);if(b>UINT64_MAX-2000000u||b>=deadline)return false;
 if(!valid_boot_tables(caps)||caps.capturedUs>b||caps.serial>i.serial(i.ctx))return fail(s,Fault::Table);
 if(!i.capabilitiesCurrent(i.ctx,caps.epoch))return fail(s,Fault::Interference);
 const auto limit=b+1000000u;const auto e=deadline<limit?deadline:limit;
 s.token=token;s.capabilityEpoch=caps.epoch;s.phase=Phase::Querying;
 if(!send(i,s,GetVersion,0,b,e,s.firmware,false)||!send(i,s,GetInterface,0,b,e,s.driverIf,false)||
    !send(i,s,GetHeader,0,b,e,s.header,false))return false;
 if(s.firmware!=caps.firmware||s.driverIf!=caps.driverIf||s.header!=1u)return fail(s,Fault::Version);
 uint32_t status=0;
 if(!send(i,s,Status,0,b,e,status,false))return false;
 // This is only a bounded fresh response with a recognized encoding. A
 // completion bit is required by floor() AFTER the corresponding request.
 if(status&~0x7ffu)return fail(s,Fault::Status);
 if(!guard(i,s,b,e))return false;
 s.u=caps.u;s.f=caps.f;s.disp=caps.disp;s.dpp=caps.dpp;
 s.idleDpm=s.firmware>=0x661300u;
 const auto done=i.now(i.ctx);
 if(done<b||done>=e)return fail(s,Fault::Deadline);
 s.policyBudgetUs=1000000u-(done-b);
 s.receipt=i.serial(i.ctx);
 s.qualifiedUntil=deadline<b+2000000u?deadline:b+2000000u;
 s.phase=Phase::Qualified;return true;
}
inline bool acquire(const Io&i,State&s,uint32_t token,uint32_t gcVersion,uint64_t deadline=UINT64_MAX){
 if(!i.owns||!i.serial||!i.message||!i.now||!i.sleep||!token||gcVersion!=0x0c0001u||
    s.phase!=Phase::Qualified||s.first!=Fault::None||s.token!=token||!i.owns(i.ctx,token))return false;
 if(!capabilities_current(i,s))return fail(s,Fault::Interference);
 const auto b=i.now(i.ctx);
 if(b>UINT64_MAX-1000000u||b>=deadline||b>=s.qualifiedUntil)return fail(s,Fault::Deadline);
 if(i.serial(i.ctx)!=s.receipt)return fail(s,Fault::Interference);
 if(!s.policyBudgetUs||s.policyBudgetUs>1000000u)return fail(s,Fault::Deadline);
 const auto limit=b+s.policyBudgetUs;
 const auto bound=deadline<s.qualifiedUntil?deadline:s.qualifiedUntil;
 const auto e=bound<limit?bound:limit;
 // Only policy is sent here, after the producer ACK/drain. Qualify already
 // checked table counts/minima; repeat bounds before indexing retained state.
 if(!s.u.count||s.u.count>MaxLevels||!s.disp.count||s.disp.count>MaxLevels||
    !s.dpp.count||s.dpp.count>MaxLevels||
    (s.idleDpm&&(s.u.count<2u||s.f.count<2u||s.f.count>MaxLevels)))return fail(s,Fault::Table);
 const auto u=s.u.mhz[s.u.count-1];
 if(u<1187u||(s.idleDpm&&s.f.mhz[s.f.count-1]<313u)||
    s.disp.mhz[s.disp.count-1]<621u||s.dpp.mhz[s.dpp.count-1]<600u)return fail(s,Fault::Table);
 s.phase=Phase::Floor;
 if(s.idleDpm){
  // Pin both clock floors at their reported maxima; never lower a floor to
  // the DML bandwidth minimum. FAMS2/SubVP are disabled in this fixed plan.
  const auto f=s.f.mhz[s.f.count-1];
  if(!floor(i,s,Active,(f<<16)|u,b,e))return false;
  s.phase=Phase::IdleFloor;if(!floor(i,s,Idle,(f<<16)|u,b,e))return false;
 }else if(!floor(i,s,HardMin,(Uclk<<16)|u,b,e))return false;
 s.phase=Phase::Pstate;uint32_t v=0;
 if(!send(i,s,AllowPstate,0,b,e,v,true))return false;
 s.receipt=i.serial(i.ctx);s.phase=Phase::Held;return true;
}
// 687: boot-table qualification on PPSMC only. DAL stopped answering
// clock requests (0x0b in 683, 0x15 in 686) while PPSMC answered the same
// boot's tables in ~1 ms. Identity is fresh; tables come from the snapshot.
inline bool qualify_boot_ppsmc(const Io&i,State&s,uint32_t token,uint32_t gcVersion,
                               const BootTables&caps,uint64_t deadline=UINT64_MAX){
 if(!i.owns||!i.serial||!i.message||!i.now||!i.sleep||!i.capabilitiesCurrent||
    !token||gcVersion!=0x0c0001u||s.phase!=Phase::Empty||!i.owns(i.ctx,token))return false;
 const auto b=i.now(i.ctx);if(b>UINT64_MAX-2000000u||b>=deadline)return false;
 if(!valid_boot_tables(caps)||caps.capturedUs>b||caps.serial>i.serial(i.ctx))return fail(s,Fault::Table);
 if(!i.capabilitiesCurrent(i.ctx,caps.epoch))return fail(s,Fault::Interference);
 const auto limit=b+1000000u;const auto e=deadline<limit?deadline:limit;
 s.token=token;s.capabilityEpoch=caps.epoch;s.ppsmc=true;s.phase=Phase::Querying;
 if(!send(i,s,PpsmcVersion,0,b,e,s.firmware,false)||
    !send(i,s,PpsmcInterface,0,b,e,s.driverIf,false))return false;
 if(s.firmware!=caps.firmware||s.driverIf!=caps.driverIf)return fail(s,Fault::Version);
 if(!guard(i,s,b,e))return false;
 s.u=caps.u;s.f=caps.f;s.disp=caps.disp;s.dpp=caps.dpp;
 s.idleDpm=s.firmware>=0x661300u;
 const auto done=i.now(i.ctx);
 if(done<b||done>=e)return fail(s,Fault::Deadline);
 s.policyBudgetUs=1000000u-(done-b);
 s.receipt=i.serial(i.ctx);
 s.qualifiedUntil=deadline<b+2000000u?deadline:b+2000000u;
 s.phase=Phase::Qualified;return true;
}
// 687 legacy path: one PPSMC SetHardMinByFreq requests the UCLK table maximum
// (swsmu smu_v14_0_set_hard_freq_limited_range). Held here records that floor
// ACK only: it does NOT prove DAL active/idle policy or UCLK-switch permission.
// Those requests/status waits are separate on DCN401 idle-DPM firmware. Do not
// infer their state or current DPM liveness from the PPSMC receipt below.
// 690: heldFloorMhz is the UCLK floor already acknowledged during SMU setup;
// when it equals the table maximum no new request is sent.
inline bool acquire_ppsmc(const Io&i,State&s,uint32_t token,uint32_t gcVersion,uint64_t deadline=UINT64_MAX,
                          uint32_t heldFloorMhz=0){
 if(!i.owns||!i.serial||!i.message||!i.now||!i.sleep||!token||gcVersion!=0x0c0001u||!s.ppsmc||
    s.phase!=Phase::Qualified||s.first!=Fault::None||s.token!=token||!i.owns(i.ctx,token))return false;
 if(!capabilities_current(i,s))return fail(s,Fault::Interference);
 const auto b=i.now(i.ctx);
 if(b>UINT64_MAX-1000000u||b>=deadline||b>=s.qualifiedUntil)return fail(s,Fault::Deadline);
 if(i.serial(i.ctx)!=s.receipt)return fail(s,Fault::Interference);
 if(!s.policyBudgetUs||s.policyBudgetUs>1000000u)return fail(s,Fault::Deadline);
 const auto limit=b+s.policyBudgetUs;
 const auto bound=deadline<s.qualifiedUntil?deadline:s.qualifiedUntil;
 const auto e=bound<limit?bound:limit;
 if(!s.u.count||s.u.count>MaxLevels||!s.disp.count||s.disp.count>MaxLevels||
    !s.dpp.count||s.dpp.count>MaxLevels)return fail(s,Fault::Table);
 const auto u=s.u.mhz[s.u.count-1];
 if(u<1187u||s.disp.mhz[s.disp.count-1]<621u||s.dpp.mhz[s.dpp.count-1]<600u)return fail(s,Fault::Table);
 s.phase=Phase::Floor;uint32_t v=0;
 if(heldFloorMhz!=u&&!send(i,s,PpsmcHardMin,(Uclk<<16)|u,b,e,v,true))return false;
 s.receipt=i.serial(i.ctx);s.phase=Phase::Held;return true;
}
// No mailbox traffic in health checks. Adapter accounts for its OWN subsequent
// DISPCLK messages explicitly; an unrelated request invalidates the receipt.
inline bool held(const Io&i,State&s,uint32_t token){
 if(s.phase!=Phase::Held||s.first!=Fault::None||!token||token!=s.token)return false;
 if(!i.owns(i.ctx,token))return fail(s,Fault::Owner);
 if(!capabilities_current(i,s))return fail(s,Fault::Interference);
 if(i.serial(i.ctx)!=s.receipt)return fail(s,Fault::Interference);
 return true;
}
} // namespace n48dpmem
