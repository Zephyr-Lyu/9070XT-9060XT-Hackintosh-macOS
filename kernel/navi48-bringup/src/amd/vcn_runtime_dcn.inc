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
// 0.1.104: RX 9060 XT trial, NVRAM navi48-n44vcn (bit 0: the display's "memory clock change allowed" signal is forced to "allowed"
// for the time of a VCN power request; bit 1: it stays forced afterwards). Off unless asked.
// 3 Dec 2026, tester's card, main display at 75 Hz (kernels 0.1.101 .. 0.1.103): the firmware does not answer PowerUpVcn within 6 s,
// at 60 Hz with the same raised display clocks it answers at once. Holding FCLK (navi48-n44mem=3) and the DAL notice
// SetUclkPstateAllow 0 (acknowledged, 0.1.103) change nothing. What differs: at 75 Hz the vertical blank lasts 369 us, the UCLK
// p-state watermark the firmware left is 404 us (ARB_UCLK_PSTATE_WM_A 0x4ee8), so the hardware never raises "allowed"; at 60 Hz
// (462 us) it does every frame. Linux forces the signal in exactly this case when it lets go of the hardware
// (dcn401_hardware_release -> hubbub3_force_pstate_change_control(true, true): "If pstate unsupported ... force it supported by
// dcn"): DCHUBBUB_ARB_DRAM_STATE_CNTL bits 5 (FORCE_ENABLE) and 4 (FORCE_VALUE).
// Only with the UCLK hard minimum acknowledged (the memory clock stays at its top speed, so the firmware has no switch to make in
// the forced window); the two bits only, read back, put back as they were after the request unless bit 1 says to keep them.
// Never run on a card.
static uint32_t gVcnrtPsBits;
static struct { uint32_t calls, forced, before, during, after, refused; } gVcnrtPs;
void vcnrtPstateTrial(uint32_t bits){gVcnrtPsBits=bits<=3u?bits:0u;}
uint32_t vcnrtPstateBegin() {
 const uint32_t bits=gVcnrtPsBits;
 if(!(bits&1u))return 0u;
 gVcnrtPs.calls++;
 if(!gDcn.dev||!gDcn.armed||!gDcn.seg[2]||!amdgpu::smu_boot_n44_mem_floor_mhz(0u)){gVcnrtPs.refused=1u;return 0u;}
 const uint32_t reg=gDcn.seg[2]+0x04fcu;
 if(uint64_t(reg)*4+4>gDcn.dev->rmmioSize){gVcnrtPs.refused=2u;return 0u;}
 const uint32_t v=dcn_rreg(&gDcn,reg);
 gVcnrtPs.before=v;
 if(v==UINT32_MAX){gVcnrtPs.refused=3u;return 0u;}
 if((v&0x30u)==0x30u){gVcnrtPs.during=v;return 0u;}         // already forced (kept from an earlier request)
 dcn_wreg(&gDcn,reg,v|0x30u);
 gVcnrtPs.during=dcn_rreg(&gDcn,reg);gVcnrtPs.forced++;gVcnrtPs.refused=0u;
 N48LOG("VCNRT p-state trial %u: ARB_DRAM_STATE_CNTL %#x -> %#x (allow forced for the power request)",bits,v,gVcnrtPs.during);
 return 1u|((v&0x30u)<<8);
}
void vcnrtPstateEnd(uint32_t token) {
 if(!(token&1u)||!gDcn.dev||!gDcn.seg[2])return;
 const uint32_t reg=gDcn.seg[2]+0x04fcu;
 if(gVcnrtPsBits&2u){gVcnrtPs.after=dcn_rreg(&gDcn,reg);return;}
 const uint32_t v=dcn_rreg(&gDcn,reg);
 if(v!=UINT32_MAX)dcn_wreg(&gDcn,reg,(v&~0x30u)|((token>>8)&0x30u));
 gVcnrtPs.after=dcn_rreg(&gDcn,reg);
 N48LOG("VCNRT p-state trial: ARB_DRAM_STATE_CNTL back to %#x",gVcnrtPs.after);
}
void vcnrtPstateReport(char*out,size_t n) {
 if(!out||!n)return;
 out[0]=0;
 if(!gVcnrtPsBits)return;
 uint32_t m=0,rp=0,us=0;amdgpu::vcnrtSendLast(m,rp,us);
 snprintf(out,n,"trial %u: %u power request(s), allow forced %u time(s), refused %u; ARB_DRAM_STATE_CNTL %#x -> %#x -> %#x; last request %#x: response %#x after %u us",
          gVcnrtPsBits,gVcnrtPs.calls,gVcnrtPs.forced,gVcnrtPs.refused,gVcnrtPs.before,gVcnrtPs.during,gVcnrtPs.after,m,rp,us);
}
