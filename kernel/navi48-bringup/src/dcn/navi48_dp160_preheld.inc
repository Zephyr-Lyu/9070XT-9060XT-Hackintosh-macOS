// roadmap-4k160 op 4: desktop 160->60 trial that ADOPTS the op 3 pre-desktop
// hold (Option A single owner). Included after navi48_dp160_prehold.inc.
// Runs n48dp160::Coordinator::run_preheld(): every SMU-bound step (memory
// query/policy, thermal samples, DCF pin, DISP/DPP 720 floors) already ran
// before the native desktop. Parts here send NO SMU/DAL message: only CPU
// receipts, register readbacks, the existing DCN/AUX/producer path and the
// held-floor return (60 Hz with the 720 floors kept for the boot).
namespace {
static uint64_t dp160_preheld_age_us(){
 uint32_t s=0;const bool present=PE_parse_boot_argn("navi48-dp160-prehold-age-s",&s,sizeof(s));
 return n48prehold::policyAgeUs(present,s);
}
struct Dp160Preheld : Dp160Trial {
 n48prehold::Refusal refusal=n48prehold::Refusal::NotHeld;
 bool adopted=false;
 bool admitted(){
  return dp160_armed()&&dp160_prehold_armed()&&!dp160_diag_armed()&&
   gDp160ForwardOwner==static_cast<DpLinkTest*>(this)&&!abort()&&gDcn.dev&&
   amdgpu::smu_boot_dpm_enabled()&&!amdgpu::smu_early_dal_blocked()&&source_precheck();
 }
 // Phase Adopt. Refuses (sending nothing) unless the op 3 receipt is Held and
 // still describes the hardware: same SMU identity, no SMU traffic since the
 // hold, the published owner token is the gate+DAL owner, unchanged 720
 // readback, thermal receipt younger than the user's age policy.
 bool adopt_prehold(uint64_t end){
  if(now_us()>=end||abort()||!gDcn.dev)return false;
  const uint32_t token=hdmiPreholdAdoptable();
  n48prehold::Current c{};
  n48dpmem::BootTables t{};
  if(!amdgpu::smu_boot_dpm_copy(*gDcn.dev,&t)||!t.epoch){refusal=n48prehold::Refusal::Identity;return false;}
  c.owner={t.epoch,__atomic_load_n(&gDcn.dev->smuMetrics.generation,__ATOMIC_ACQUIRE),t.firmware,t.driverIf};
  c.smuOnline=gDcn.dev->smuOnline;
  c.quarantined=amdgpu::smu_704_boot_blocked()||amdgpu::smu_early_dal_blocked()||amdgpu::smu_query_probe_owned();
  c.serial=amdgpu::smu_traffic_serial();
  if(!gPreholdIO.readClocks(c.clocks)){refusal=n48prehold::Refusal::Clocks;return false;}
  c.ownerToken=token;c.dalOwned=token&&amdgpu::dal_hdmi_owned(token);
  refusal=n48prehold::adopt(dp160PreholdReceipt(),c,now_us(),dp160_preheld_age_us());
  if(refusal!=n48prehold::Refusal::None){
   N48LOG("DP160 preheld: adoption refused %u (token %u serial %llu receipt %llu)",(unsigned)refusal,token,
    (unsigned long long)c.serial,(unsigned long long)dp160PreholdReceipt().serialEnd);
   return false;
  }
  // Same owner for the whole boot: no hdmiLeaseReserve, no DAL acquire.
  gen=scanGeneration();lease=token;leaseTaken=true;adopted=true;
  memory=gPreholdIO.memory;thermal=gPreholdIO.thermal;policy=gPreholdIO.policy;
  clockPolicy=n48dpclock::Ready;   // the160 path's own value after memory_acquire
  return amdgpu::dal_dp_memory_held_ready(lease)&&amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,lease)&&
   amdgpu::dal_dp_clock_held(lease)&&now_us()<end&&!abort()&&gen==scanGeneration();
 }
 // Phase ClockHeld, at raise720's position (after Capture/CursorOff).
 bool verify_clock_held(uint64_t end){
  const bool ok=dp160AdoptHeldClocks(producerRef,producerToken,lease,gen,framebuffer,gDpCursor,
    mc,bytes,snapshot,queryProfile,gPreholdIO.shared,dp160PreholdReceipt().owner.bootEpoch,end);
  if(ok)clockPhase=true;
  return ok&&now_us()<end&&!abort()&&clock_held();
 }
 // Phase Return60Held: the existing manual return; the clock connection is in
 // held mode, so its Release step verifies the kept floors (no DAL return).
 bool return_desktop_held(uint64_t end){return gDp160ClockConnection.held&&return_desktop(end);}
 void retain_failure(const n48dp160::Report&r){
  const bool touched=mutationMarked||pauseRequested||holdTaken||begun;
  Dp160Trial::retain_failure(r);
  // Unknown display state: the published owner must never be adopted again.
  if(adopted&&touched)hdmiPreholdRetire();
 }
};
static Dp160Preheld gDp160Preheld;
static n48dp160::Coordinator<Dp160Preheld> gDp160PreheldCoordinator{gDp160Preheld};
}
static uint32_t dp160PreheldRun(){
 gDp160ForwardOwner=static_cast<DpLinkTest*>(&gDp160Preheld);
 const bool ok=gDp160PreheldCoordinator.run_preheld();
 gDp160ForwardOwner=nullptr;
 const auto&s=gDp160PreheldCoordinator.status();
 dp160_fill_from(gDp160Cached,s,gDp160Preheld);
 if(s.first==n48dp160::Phase::Adopt)gDp160Cached.modeStep=static_cast<uint32_t>(gDp160Preheld.refusal);
 return ok?0:3;
}
