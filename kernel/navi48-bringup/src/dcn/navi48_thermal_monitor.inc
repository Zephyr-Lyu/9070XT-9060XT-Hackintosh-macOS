// roadmap-4k160 885: the temperature / fan reading's entry (amd/n48_thermal_monitor_pure.h). Included after navi48_foreign_clock.inc,
// inside n48dcn. One flight with every DisplayPort operation (gDpLtBusy), and never between a 160 Hz hold and its adoption.
static uint32_t gThermalReads;
uint32_t thermalMonitorRead(Navi48ThermalReading*out){
 if(!out)return 1;
 *out={};out->version=1;out->size=sizeof(*out);
 auto refuse=[&](n48tmon::Refusal r){out->rc=3;out->refusal=static_cast<uint32_t>(r);return 0u;};
 if(!gDcn.dev||!gDcn.armed)return refuse(n48tmon::Refusal::NoDevice);
 if(!dpOperationAcquire()){out->rc=2;out->refusal=static_cast<uint32_t>(n48tmon::Refusal::Busy);return 0;}
 struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
 const uint64_t now=::now_ns()/1000ull;
 const auto&hold=dp160PreholdReceipt();
 if(n48tmon::adopt_pending(__atomic_load_n(&gPreholdRan,__ATOMIC_ACQUIRE)&&hold.result==n48prehold::Result::Held,gDp160Preheld.adopted,
     hold.heldUs,now,n48prehold::MaxPolicyAgeUs))return refuse(n48tmon::Refusal::AdoptPending);
 n48tmon::Reading r{};
 const bool ok=amdgpu::dal_dp_thermal_monitor(*gDcn.dev,&r,now+200000ull,&out->serial,&out->receipt);
 out->count=++gThermalReads;
 out->featuresLo=r.featuresLo;out->featuresHi=r.featuresHi;out->automaticFan=n48tmon::automatic_fan(r);
 out->sentUs=r.sentUs;out->copiedUs=r.copiedUs;out->exportUs=r.exportUs;out->zeroRpmOff=r.zeroRpmOn?0u:1u;
 if(!ok){
  out->rc=r.refusal==static_cast<uint32_t>(n48tmon::Refusal::Busy)?2u:3u;out->refusal=r.refusal?r.refusal:static_cast<uint32_t>(n48tmon::Refusal::Owner);
  if(r.refusal==static_cast<uint32_t>(n48tmon::Refusal::Transport)||r.refusal==static_cast<uint32_t>(n48tmon::Refusal::Layout))
   N48LOG("thermal reading %u: %s (serial %llu receipt %llu)",out->count,n48tmon::refusal_name(static_cast<n48tmon::Refusal>(r.refusal)),
    (unsigned long long)out->serial,(unsigned long long)out->receipt);
  if(r.refusal!=static_cast<uint32_t>(n48tmon::Refusal::Layout))return 0;
 }
 const auto&v=r.values;
 out->edgeC=v.edgeC;out->hotspotC=v.hotspotC;out->memoryC=v.memoryC;out->fanRPM=v.fanRPM;out->pwm=v.pwm;out->socketW=v.socketW;
 out->gfxMHz=v.gfxMHz;out->memMHz=v.memMHz;out->gfxActivity=v.gfxActivity;out->uclkActivity=v.uclkActivity;out->counter=v.counter;
 out->zeroRpmOff=r.zeroRpmOn?0u:1u;   // 886: this boot's fan policy (amdgpu::smu_zero_rpm_policy)
 for(unsigned i=0;i<NAVI48_THERMAL_RAW_BYTES;++i)out->raw[i]=r.raw[i];
 return 0;
}
