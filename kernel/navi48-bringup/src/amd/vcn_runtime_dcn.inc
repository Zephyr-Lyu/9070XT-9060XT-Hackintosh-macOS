// Included at the end of navi48dcn. All hardware accesses here are READS.
static uint32_t gVcnrtDisplayHeld;
// VCN48-BEGIN
bool vcnrtDisplayHeld(){return __atomic_load_n(&gVcnrtDisplayHeld,__ATOMIC_ACQUIRE)!=0;}
// VCN48-END
n48vcnrt::Code vcnrtDisplayAcquire() {
// VCN45-BEGIN
 if (!n48psp::allowOuter(n48psp::Outer::Display)) return n48vcnrt::Code::Owner;
// VCN45-END
 using n48vcnrt::Code;
 if(!n48vcnrt::enabled()||!gDcn.dev||!gDcn.armed)return Code::Device;
 if(!dpOperationAcquire())return Code::Round;
 if(__atomic_exchange_n(&gDmBusy,1u,__ATOMIC_ACQ_REL)){
  __atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);return Code::Round;
 }
 __atomic_store_n(&gVcnrtDisplayHeld,1u,__ATOMIC_RELEASE);
 // DAL ownership has already excluded HDMI lease acquisition. Refuse all
 // previously retained display owners, including restored-but-held 160 state.
 if(modeTrialBusy()||__atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE)||
    __atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE)||n48mt::ld(gMt.launching)||
    gTrialGate.phase()==1u||gHdmiLease.blocked()||scanDpHoldBlocksStop()||gDp160ForwardOwner||
    __atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)==1u){
  vcnrtDisplayRelease();return Code::Held;
 }
 return Code::Ok;
}
void vcnrtDisplayRelease() {
 if(!__atomic_exchange_n(&gVcnrtDisplayHeld,0u,__ATOMIC_ACQ_REL))return;
 __atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);
 __atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);
}
n48vcnrt::Code vcnrtDisplaySample(n48vcnrt::Snapshot&s,bool measure) {
 using n48vcnrt::Code;
 if(!gDcn.dev||!gDcn.armed)return Code::Device;
 const bool ours=__atomic_load_n(&gVcnrtDisplayHeld,__ATOMIC_ACQUIRE)!=0;
 s.activity=((!ours&&(__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE)||
                __atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE)||amdgpu::dal_busy()))||
                gTrialGate.phase()==1u||modeTrialBusy()||
                __atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE)||
                __atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE)||n48mt::ld(gMt.launching))?1u:0u;
 if(scanDpHoldBlocksStop()||gHdmiLease.blocked())s.activity|=2u;
 uint32_t otg=0,ht=0,vt=0;uint64_t hz=0;
 // Read the live main raster and DTO, not the menu's requested rate.
 if(!modeTrialBusy()&&vbl_raster(&otg,&ht,&vt,&hz)&&otg==0&&ht&&vt){
  s.mainMilliHz=uint32_t(hz*1000ull/(uint64_t(ht)*vt));
  // 0.1.9: a foreign main display within the proven pixel clock: displayReason() admits its own steady rate (vcn_runtime_pure.h)
  if(dpMainForeign()&&hz&&hz<=n48vcnrt::kForeignMaxPixHz)s.activity|=4u;
 }
 for(unsigned i=0;i<4;++i){
  const uint32_t ctl=dcn_rreg(&gDcn,gDcn.seg[2]+DCN41_OTG_OTG_CONTROL(i));
  if(ctl==UINT32_MAX)return Code::Device;
  if(ctl&(N48D2_OTG_MASTER_EN_MASK|N48D2_OTG_CUR_MASTER_EN_MASK))s.lit|=1u<<i;
  if(s.lit&(1u<<i)){
   s.frames[i]=dcn_rreg(&gDcn,gDcn.seg[2]+DCN41_OTG_OTG_STATUS_FRAME_COUNT(i));
   s.position[i]=dcn_rreg(&gDcn,gDcn.seg[2]+DCN41_OTG_OTG_STATUS_POSITION(i));
   if(s.frames[i]==UINT32_MAX||s.position[i]==UINT32_MAX)return Code::Device;
  }
 }
 if(!measure)return Code::Ok;
// VCN48-BEGIN
 if(!amdgpu::vcnrtOwnerHeld())return Code::Owner;
#if 0
// VCN48-END
 if(!ours||!amdgpu::vcnrtOwnerHeld())return Code::Owner;
// VCN48-BEGIN
#endif
// VCN48-END
 const uint64_t start=::now_ns()/1000ull;
 IOSleep(100);
 s.elapsedUs=uint32_t(::now_ns()/1000ull-start);
 bool ok=s.lit&&s.elapsedUs>=90000&&s.elapsedUs<=500000;
 for(unsigned i=0;i<4;++i)if(s.lit&(1u<<i)){
  const uint32_t end=dcn_rreg(&gDcn,gDcn.seg[2]+DCN41_OTG_OTG_STATUS_FRAME_COUNT(i));
  const uint32_t pos=dcn_rreg(&gDcn,gDcn.seg[2]+DCN41_OTG_OTG_STATUS_POSITION(i));
  s.delta[i]=(end-s.frames[i])&0xffffffu;
  ok=ok&&end!=UINT32_MAX&&pos!=UINT32_MAX&&s.delta[i]>0&&s.delta[i]<256;
  N48LOG("VCNRT OTG%u frames=%x->%x delta=%u elapsed_us=%u position=%x->%x measured_mHz=%llu",
         i,s.frames[i],end,s.delta[i],s.elapsedUs,s.position[i],pos,
         s.elapsedUs?(unsigned long long)(uint64_t(s.delta[i])*1000000000ull/s.elapsedUs):0ull);
 }
 return ok?Code::Ok:Code::Frames;
}
