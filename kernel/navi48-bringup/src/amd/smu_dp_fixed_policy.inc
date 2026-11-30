// Included in amdgpu after DAL/shared-clock definitions. Kernel-only owner;
// the public DAL sender and the legacy620 path do not gain new command rights.
bool dal_dp_fixed_policy_sending(){
 return gDpFixedSendingToken&&
  __atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)==kDpClockWriter&&
  __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)==gDpFixedSendingToken;
}
static bool dp160_memory_transition_policy_ready(const DeviceContext&dev,uint32_t token){
 n48dpmem::BootFloor receipt{};
 const n48thermal::Identity id{gDpMemory.capabilityEpoch,
  __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE),token,gDpMemory.firmware,gDpMemory.driverIf};
 return gDpFixedDevice==&dev&&token&&gDpMemoryDev==&dev&&gDpMemory.token==token&&
  !gDpClockHealthFault&&n48fixed::held(gDpFixedPolicy,id)&&
  smu_boot_uclk_receipt(dev,&receipt)&&receipt.epoch==id.epoch&&receipt.generation==id.generation&&
  gDpMemory.phase==n48dpmem::Phase::Held&&gDpMemory.first==n48dpmem::Fault::None&&
  gDpMemory.receipt>=gDpFixedPolicy.acknowledgedSerial&&smu_traffic_serial()==gDpMemory.receipt&&
  dal_hdmi_owned(token)&&__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==token;
}
bool dal_dp_fixed_policy_held(const DeviceContext&dev,uint32_t token){
 DpClockRead operation;return operation.held&&dp160_memory_transition_policy_ready(dev,token);
}
// roadmap-4k160 E14: log-only breakdown of dal_dp_fixed_policy_held (no state change).
void dal_dp_fixed_policy_explain(const DeviceContext&dev,uint32_t token){
 DpClockRead operation;
 n48dpmem::BootFloor receipt{};const bool boot=smu_boot_uclk_receipt(dev,&receipt);
 const n48thermal::Identity id{gDpMemory.capabilityEpoch,__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE),token,gDpMemory.firmware,gDpMemory.driverIf};
 DAL_LOG("DP fixed policy explain: op-held %u fixed-dev %u mem-dev %u mem-token %u(want %u) health-fault %u fixed-held %u boot %u epoch %llu/%llu gen %llu/%llu mem-phase %u first %u receipt %llu ack %llu serial %llu hdmi-owned %u mem-owner %u",
  operation.held,gDpFixedDevice==&dev,gDpMemoryDev==&dev,gDpMemory.token,token,(unsigned)gDpClockHealthFault,
  n48fixed::held(gDpFixedPolicy,id),boot,(unsigned long long)receipt.epoch,(unsigned long long)id.epoch,
  (unsigned long long)receipt.generation,(unsigned long long)id.generation,(unsigned)gDpMemory.phase,(unsigned)gDpMemory.first,
  (unsigned long long)gDpMemory.receipt,(unsigned long long)gDpFixedPolicy.acknowledgedSerial,(unsigned long long)smu_traffic_serial(),
  dal_hdmi_owned(token),__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE));
}
bool dal_dp_dcf750_armed(){uint32_t v=0;return PE_parse_boot_argn("navi48-dp160-dcf750",&v,sizeof(v))&&v==1;}
bool dal_dp_fixed_policy_acquire(DeviceContext&dev,uint32_t token,n48fixed::State*out,uint64_t end){
 if(!out)return false;*out={};
 DpClockOperation operation(token);if(!operation.held)return false;
 *out=gDpFixedPolicy;
 SmuSeq sequence;
 if(!sequence.held||gDpFixedSendingToken||gDpFixedPolicy.phase!=n48fixed::Phase::Fresh||
    !dal_dp_thermal_owned(dev,token)||!dp_memory_held(token)||now_us()>=end)return false;
 n48dpmem::BootTables caps{};n48dpmem::BootFloor boot{};n48thermal::State thermal{};
 if(!smu_boot_dpm_copy(dev,&caps)||!smu_boot_uclk_receipt(dev,&boot)||
    !smu_dp_thermal_copy(dev,token,&thermal))return false;
 gDpFixedDevice=&dev;gDpFixedSendingToken=token;
 struct Scope{~Scope(){gDpFixedSendingToken=0;}}scope;
 struct IO {
  DeviceContext&dev;uint32_t token;
  uint64_t now(){return now_us();}uint64_t serial(){return smu_traffic_serial();}
  bool owns(const n48thermal::Identity&id){
   return id.token==token&&id.epoch==gDpMemory.capabilityEpoch&&
    id.generation==__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)&&
    dal_dp_thermal_owned(dev,token)&&dp_memory_held(token)&&smu_dp_thermal_current(dev,token);
  }
  n48fixed::Reply message(uint32_t msg,uint32_t param,uint64_t deadline){
   const auto before=serial();DalMsg m{};
   const auto rc=dal_send_checked(dev,msg,param,&m,false,deadline,token);
   const bool attempted=m.refuse==0;
   const bool ok=attempted&&rc==kIOReturnSuccess&&before!=UINT64_MAX&&serial()==before+1;
   if(ok)gDpMemory.receipt=serial();
   return {attempted,ok,m.arg};
  }
  bool pause(uint32_t us,uint64_t deadline){if(us!=1000||now()>=deadline||deadline-now()<=us)return false;IOSleep(1);return now()<deadline;}
  bool dcfKHz(uint32_t&value){
   if(!dev.rmmio||dev.rmmioSize/4<=0x16e72u)return false;
   const auto pll=RREG32(dev,n48dal::kRegPllReq),did=RREG32(dev,0x16e72u);
   if(pll!=RREG32(dev,n48dal::kRegPllReq)||did!=RREG32(dev,0x16e72u)||
      !n48dal::dfs_did_ok(did)||n48dal::vco_khz(pll)!=4500000u)return false;
   value=n48dal::did_khz(4500000u,did);return true;
  }
 }io{dev,token};
 const bool allow750=dal_dp_dcf750_armed();
 const bool ok=n48fixed::acquire(io,gDpFixedPolicy,caps,boot,thermal,end,allow750);*out=gDpFixedPolicy;
 const auto&f=gDpFixedPolicy;
 DAL_LOG("DP fixed DCF policy: ok=%u phase=%u fault=%u messages=%u deep=%u dcf_before=%u hardmin_reply=%u dcf_after=%u readbacks=%u allow750=%u",
  ok,(unsigned)f.phase,(unsigned)f.first,f.messages,f.deepSleepAck,f.dcfBeforeKHz,f.hardMinReply,f.dcfKHz,f.readbacks,allow750);
 if(!ok&&gDpFixedPolicy.attempted)(void)dp_clock_health_fault(n48dpclock::Ownership);
 return ok&&dp160_memory_transition_policy_ready(dev,token);
}
