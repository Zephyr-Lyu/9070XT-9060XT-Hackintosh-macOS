// Included at the end of navi48dcn. All hardware accesses here are READS.
static uint32_t gVcnrtDisplayHeld;
// VCN48-BEGIN
bool vcnrtDisplayHeld(){return __atomic_load_n(&gVcnrtDisplayHeld,__ATOMIC_ACQUIRE)!=0;}
// VCN48-END
// 0.1.129 (video at the main's 60 Hz after a 160 / 144 / 120 boot): boot-arg navi48-vcnrates, bit 0 (default on) = a COMPLETED
// return to the saved 60 Hz mode no longer counts as a retained display owner. Before, the first forward round left the HDMI lease
// presentation-only for the whole boot and the returned hold "blocks stop", so every power-up after the user picked 60 Hz was refused
// with 160Hz-state-held. Measured 5 Dec 2026 on kernel 0.1.128: main 3008x1692 @ 60 after a 160 boot, decode refused (VCNRT up
// result=8, activity 0, nothing sampled). In that state the main runs its saved 60 Hz mode: the proven 60 Hz case, and the power-up
// still demands the idle DCF divider (dfsD 25), a 59..61 Hz main and steady frame counters (execute()). A later rate change takes
// dpOperationAcquire and asks the VCN to yield first (0.1.70, dp_want_runtime). Bit 1 (default on): vcn50Candidate (vcn50_dcn.inc).
// Bit 0 is OFF by default (review 5 Dec 2026): this check alone is not enough. Env::acquire() then takes vcnrtOwnerAcquire(), which refuses
// while smu_dp_policy_owned() - gDpMemoryOwner is set by the first round and kept for the whole boot - so the result only changes from
// 8 (160Hz-state-held) to 9 (owner-unavailable). Bit 0 needs the power-up to go through the DP policy owner as the bracket does, and the
// power-down must honour the admission it was given (the IRQ storm guard can fault the hold while the VCN is on). Kept for that work.
static uint32_t vcnRatesMask(){
 static uint32_t m=0xffffffffu;
 uint32_t v=__atomic_load_n(&m,__ATOMIC_ACQUIRE);
 if(v==0xffffffffu){
  uint32_t x=2u;if(!PE_parse_boot_argn("navi48-vcnrates",&x,sizeof(x)))x=2u;   // bit 0 OFF by default: see below
  v=x&3u;__atomic_store_n(&m,v,__ATOMIC_RELEASE);
  N48LOG("vcnrt: 0.1.129 rates: video after a return to 60 Hz %s, video at the 120 / 144 Hz pair rates %s (boot-arg navi48-vcnrates=%u)",
         (v&1u)?"ON":"off",(v&2u)?"ON":"off",v);
 }
 return v;
}
// Which retained owner refuses (bit 0 lease presentation-only, 1 lease closed, 2 hold blocks stop; 8 = allowed by the return rule).
static uint32_t vcnrtRetainedBits(){
 uint32_t b=(gHdmiLease.presentation_only()?1u:0u)|(gHdmiLease.closed()?2u:0u)|(scanDpHoldBlocksStop()?4u:0u);
 if(b&&(vcnRatesMask()&1u)&&!(b&2u)&&__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE)==0u&&!gDp160ForwardOwner&&
    __atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)!=1u&&__atomic_load_n(&gDp160ReturnOperation,__ATOMIC_ACQUIRE)!=1u&&
    __atomic_load_n(&gDp160ReturnHardwareOperation,__ATOMIC_ACQUIRE)!=1u&&(!(b&4u)||scanDpHoldReturnedOnly()))b|=8u;
 return b;
}
static bool vcnrtRetainedBlocks(){
 const uint32_t b=vcnrtRetainedBits();
 static uint32_t last=0xffffffffu;
 if(b!=__atomic_load_n(&last,__ATOMIC_ACQUIRE)){
  __atomic_store_n(&last,b,__ATOMIC_RELEASE);
  if(b)N48LOG("vcnrt: retained display owner bits 0x%x (1 lease presentation-only, 2 lease closed, 4 hold blocks stop, 8 = the completed return to 60 Hz lets the decoder on): %s",
              b,(b&8u)?"admitted":"held");
 }
 return b&&!(b&8u);
}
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
    gTrialGate.phase()==1u||vcnrtRetainedBlocks()||gDp160ForwardOwner||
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
 if(vcnrtRetainedBlocks())s.activity|=2u;   // 0.1.129 (was: hold blocks stop || lease blocked)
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
// Value 3 ran on the tester's card (3 Dec 2026, kernel 0.1.104): 4K60 AV1 decoded by the card at 75 Hz.
// 0.1.105: AUTOMATIC on the RX 9060 XT (NVRAM navi48-n44vcn absent / 0; 1 and 3 as before; 4 = off). Idea from Garnet
// (InSnh-Gd/Garnet, MIT, amd/garnet_vcn_pstate_guard_pure.h: probe_short_vblank): before a VCN power request, every lit OTG's
// vertical blank is measured from its own registers (active height, totals, pixel clock: DP_DTO phase / modulo, else
// HUBPREQ REF_FREQ_TO_PIX_FREQ) and compared with the UCLK p-state watermark the firmware left in the hub
// (ARB_UCLK_PSTATE_WM_A, 50 MHz refclk cycles; at least 350 us). A blank shorter than the watermark = the case 0.1.104's value 3
// fixed on the tester's card (75 Hz: 369 us < 404 us): the signal is forced "allowed" and kept. No short blank (60 Hz: 462 us) =
// nothing is written, as before 0.1.104; a signal this code forced earlier is put back as it was found. Garnet forces the
// opposite value (disallow); here the value proven on a card (allow) is kept. Only with the UCLK floor acknowledged.
static uint32_t gVcnrtPsBits;
static struct { uint32_t calls, forced, before, during, after, refused; } gVcnrtPs;
static struct { uint32_t probes, shortSeen, restored, kept, orig, lastPipe, lastVbUs, lastWmUs, lastMask; } gVcnrtAuto;
void vcnrtPstateTrial(uint32_t bits){gVcnrtPsBits=bits==0u?4u:bits<=3u?bits:0u;}
// the pixel clock of a lit pipe in Hz (0 = not known): its DP DTO when active, else the hub's reference-to-pixel ratio
static uint64_t vcnrtPipePixHz(uint32_t i) {
 if(gDcn.seg[1]){
  const uint32_t ctl=dcn_rreg(&gDcn,gDcn.seg[1]+0x80u+4u*i),div=dcn_rreg(&gDcn,gDcn.seg[1]+0x6fu);
  const uint32_t ph=dcn_rreg(&gDcn,gDcn.seg[1]+0x81u+4u*i),mo=dcn_rreg(&gDcn,gDcn.seg[1]+0x82u+4u*i);
  if(ctl!=UINT32_MAX&&div!=UINT32_MAX&&ph!=UINT32_MAX&&mo!=UINT32_MAX&&(ctl&0x10u)&&mo>=100000000u&&mo<=2000000000u&&ph<mo){
   const uint64_t in=(div>>(i*5u+1u))&0xfu;
   if(in<=4u){const uint64_t hz=in*mo+ph;if(hz>=20000000ull&&hz<=2000000000ull)return hz;}
  }
 }
 const uint32_t raw=dcn_rreg(&gDcn,gDcn.seg[2]+0x0654u+0x00dcu*i);
 if(raw==UINT32_MAX)return 0ull;
 const uint32_t r=raw&0x1fffffu;
 if(r<6554u||r>1048576u)return 0ull;
 return (50000000ull<<19)/r;
}
// true = some lit pipe's vertical blank is shorter than the watermark
static bool vcnrtShortVblank() {
 gVcnrtAuto.probes++;
 const uint32_t wmRaw=dcn_rreg(&gDcn,gDcn.seg[2]+0x050au);
 uint32_t wm=350u;
 if(wmRaw!=UINT32_MAX){const uint32_t hw=(wmRaw&0xffffu)/50u;if(hw>wm&&hw<=1000u)wm=hw;}
 gVcnrtAuto.lastWmUs=wm;gVcnrtAuto.lastVbUs=0u;gVcnrtAuto.lastMask=0u;
 bool shortVb=false;uint32_t minUs=UINT32_MAX;
 for(uint32_t i=0;i<DCN41_NUM_PIPES&&i<4u;++i){
  bool en=false;uint32_t w=0u,h=0u,ht1=0u,vt1=0u;
  if(dcn41_otg_get_active_size(&gLr.d,i,&en,&w,&h)!=DCN41_OK||!en)continue;
  if(dcn41_otg_get_totals(&gLr.d,i,&ht1,&vt1)!=DCN41_OK)continue;
  const uint32_t ht=ht1+1u,vt=vt1+1u;
  if(!h||vt<=h||ht<=w)continue;
  gVcnrtAuto.lastMask|=1u<<i;
  const uint64_t hz=vcnrtPipePixHz(i);
  if(!hz)continue;
  const uint64_t us=uint64_t(vt-h)*ht*1000000ull/hz;
  if(us<minUs){minUs=uint32_t(us>0xffffffffull?0xffffffffull:us);gVcnrtAuto.lastPipe=i;}
  if(us>0u&&us<wm)shortVb=true;
 }
 gVcnrtAuto.lastVbUs=minUs==UINT32_MAX?0u:minUs;
 if(shortVb)gVcnrtAuto.shortSeen++;
 return shortVb;
}
uint32_t vcnrtPstateBegin() {
 const uint32_t bits=gVcnrtPsBits;
 if(!(bits&1u)&&bits!=4u)return 0u;
 if(bits==4u&&!amdgpu::smu_boot_n44_mem_floor_mhz(0u))return 0u;   // auto: a Navi 44 card with the UCLK floor only (never counted elsewhere)
 gVcnrtPs.calls++;
 if(!gDcn.dev||!gDcn.armed||!gDcn.seg[2]||!amdgpu::smu_boot_n44_mem_floor_mhz(0u)){gVcnrtPs.refused=1u;return 0u;}
 const uint32_t reg=gDcn.seg[2]+0x04fcu;
 if(uint64_t(reg)*4+4>gDcn.dev->rmmioSize){gVcnrtPs.refused=2u;return 0u;}
 const uint32_t v=dcn_rreg(&gDcn,reg);
 gVcnrtPs.before=v;
 if(v==UINT32_MAX){gVcnrtPs.refused=3u;return 0u;}
 if(bits==4u){
  if(!vcnrtShortVblank()){
   if(gVcnrtAuto.kept){          // forced here for an earlier request at a short blank: put back what was found
    dcn_wreg(&gDcn,reg,(v&~0x30u)|gVcnrtAuto.orig);gVcnrtAuto.kept=0u;gVcnrtAuto.restored++;
    gVcnrtPs.after=dcn_rreg(&gDcn,reg);
    N48LOG("VCNRT p-state auto: no short blank (min %u us, watermark %u us): ARB_DRAM_STATE_CNTL %#x -> %#x",gVcnrtAuto.lastVbUs,gVcnrtAuto.lastWmUs,v,gVcnrtPs.after);
   }
   gVcnrtPs.refused=0u;return 0u;
  }
  if((v&0x30u)==0x30u){gVcnrtPs.during=v;gVcnrtPs.refused=0u;return 0u;}
  if(!gVcnrtAuto.kept){gVcnrtAuto.orig=v&0x30u;gVcnrtAuto.kept=1u;}
  dcn_wreg(&gDcn,reg,v|0x30u);
  gVcnrtPs.during=dcn_rreg(&gDcn,reg);gVcnrtPs.after=gVcnrtPs.during;gVcnrtPs.forced++;gVcnrtPs.refused=0u;
  N48LOG("VCNRT p-state auto: OTG%u blank %u us < watermark %u us: ARB_DRAM_STATE_CNTL %#x -> %#x (allow forced and kept)",
         gVcnrtAuto.lastPipe,gVcnrtAuto.lastVbUs,gVcnrtAuto.lastWmUs,v,gVcnrtPs.during);
  return 0u;                     // kept: nothing to put back after the request
 }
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
 if(gVcnrtPsBits==4u){
  if(!gVcnrtPs.calls)return;     // no request yet, or not a Navi 44 card with the UCLK floor: nothing to report
  snprintf(out,n,"auto: %u power request(s), %u probe(s), short blank %u time(s), allow forced %u time(s), put back %u, kept %u, refused %u; last: lit %#x, min blank %u us on OTG%u, watermark %u us; ARB_DRAM_STATE_CNTL %#x -> %#x; last request %#x: response %#x after %u us",
           gVcnrtPs.calls,gVcnrtAuto.probes,gVcnrtAuto.shortSeen,gVcnrtPs.forced,gVcnrtAuto.restored,gVcnrtAuto.kept,gVcnrtPs.refused,
           gVcnrtAuto.lastMask,gVcnrtAuto.lastVbUs,gVcnrtAuto.lastPipe,gVcnrtAuto.lastWmUs,gVcnrtPs.before,gVcnrtPs.after,m,rp,us);
  return;
 }
 snprintf(out,n,"trial %u: %u power request(s), allow forced %u time(s), refused %u; ARB_DRAM_STATE_CNTL %#x -> %#x -> %#x; last request %#x: response %#x after %u us",
          gVcnrtPsBits,gVcnrtPs.calls,gVcnrtPs.forced,gVcnrtPs.refused,gVcnrtPs.before,gVcnrtPs.during,gVcnrtPs.after,m,rp,us);
}
