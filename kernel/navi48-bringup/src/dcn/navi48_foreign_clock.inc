// roadmap-4k160 880 (route J stage 2a): the display / DPP clock floor beside a FOREIGN main display (amd/n48_foreign_clock_pure.h).
// Included after navi48_dp160_preheld.inc, inside n48dcn. The firmware-facing steps are the prehold's own IO (PreholdIO), unchanged:
// admission, the HDMI / DAL owner, the DP memory policy, two thermal samples, the DCF pin. Then two 720 MHz floors through
// amdgpu::dal_foreign_clock_floor, each verified by the DFS / DENTIST readback and by the running displays' frame counters.
namespace {
struct ForeignClockIO : PreholdIO {
 bool second=false;
 uint32_t refFrames[2]{};uint64_t refUs[2]{};       // the displays' reference windows from the baseline (OTG0, OTG1); 0 = not measured yet
 bool admitted(){n48prehold::Identity id{};return PreholdIO::admitted(id)&&n48prehold::valid(id);}
 bool thermal(bool two,uint64_t end,uint32_t&m){
  n48prehold::Thermal o{};const bool ok=thermalSample(two,end,o,m);
  return two?ok&&o.qualified&&o.samples==2&&(o.featuresLo&n48prehold::ProtectFeatures)==n48prehold::ProtectFeatures
            :ok&&!o.qualified&&o.samples==1;
 }
 bool readClocks(n48fclk::Clocks&o){
  o={};if(!gDcn.dev)return false;
  const n48shared::Registers r{this,gDcn.seg[1],gDcn.dev->rmmioSize/4,regOwned,regRead,nullptr};
  n48shared::Snapshot s{};if(!r.snapshot(s))return false;
  o.ok=s.clock.ok&&s.clock.dentAgree&&s.clock.chgDone;o.vcoKhz=s.clock.vcoKhz;o.dispKhz=s.clock.dispKhz;o.dppKhz=s.clock.dppKhz;
  o.dcfKhz=s.dcfKHz;o.dprefKhz=s.dprefKHz;o.dtbKhz=s.dtbKHz;for(unsigned n=0;n<4;++n)o.dto[n]=s.dto[n];o.enabledMask=s.enabledMask;
  return o.ok;
 }
 // Every running display keeps counting frames at the rate it had at the baseline (n48fclk::frames_ok), over half a second.
 bool framesOk(uint64_t end){
  if(!gDcn.dev)return false;
  const uint32_t addr[2]={gDcn.seg[2]+0x1b4du,gDcn.seg[2]+0x1bcdu};      // OTG0 / OTG1 OTG_STATUS_FRAME_COUNT
  const unsigned count=second?2u:1u;
  uint32_t a0[2]{},a1[2]{};for(unsigned k=0;k<count;++k)a0[k]=dcn_rreg(&gDcn,addr[k]);
  const uint64_t start=now();if(start>=end||end-start<=600000)return false;
  uint64_t t=start;unsigned polls=0;
  do{if(abort()||polls++>=600)return false;IOSleep(1);t=now();}while(t-start<500000);
  for(unsigned k=0;k<count;++k)a1[k]=dcn_rreg(&gDcn,addr[k]);
  const uint64_t us=now()-start;if(!us)return false;
  for(unsigned k=0;k<count;++k){
   if(a0[k]==UINT32_MAX||a1[k]==UINT32_MAX)return false;
   const uint32_t frames=(a1[k]-a0[k])&0xFFFFFFu;
   if(!refUs[k]){if(!n48fclk::rate_plausible(frames,us))return false;refFrames[k]=frames;refUs[k]=us;continue;}      // the baseline's window
   if(!n48fclk::frames_ok(refFrames[k],refUs[k],frames,us)){
    N48LOG("foreign clock: OTG%u counted %u frame(s) in %llu us against the reference %u in %llu us: not its rate",k,frames,(unsigned long long)us,refFrames[k],(unsigned long long)refUs[k]);
    return false;}
  }
  return true;
 }
 bool floor(uint32_t clk,uint64_t end,uint32_t&raw,uint32_t&m,bool&att){
  return gDcn.dev&&amdgpu::dal_foreign_clock_floor(*gDcn.dev,token,epoch,clk,end,&raw,&m,&att);
 }
 void retain(const n48fclk::Receipt&r){
  // No retry, no restore. Nothing sent yet: the owner is given back. Otherwise it is kept for the boot (the memory policy holds it).
  if(!token)return;
  if(!memory.attempted){(void)hdmiLeaseCancel(token);token=0;N48LOG("foreign clock: stopped at %s before any firmware message; owner released",n48fclk::phase_name(r.first));return;}
  N48LOG("foreign clock: stopped at %s after %u firmware message(s) (floor attempted %u); owner %u kept for the boot, nothing restored",
   n48fclk::phase_name(r.first),r.messages,r.floorAttempted,token);
 }
};
static ForeignClockIO gFclkIO;
static n48fclk::Sequencer<ForeignClockIO> gFclkSeq{gFclkIO};
static uint32_t gFclkRan;
}
static bool dpForeignHold(uint32_t*token,n48dpmem::State*memory,n48fixed::State*policy){
 if(gFclkSeq.receipt().result!=n48fclk::Result::Held||!gFclkIO.token)return false;
 if(token)*token=gFclkIO.token;if(memory)*memory=gFclkIO.memory;if(policy)*policy=gFclkIO.policy;
 return true;
}
static void dpForeignHoldRefresh(const n48dpmem::State&memory,const n48fixed::State&policy){
 if(gFclkSeq.receipt().result!=n48fclk::Result::Held||!gFclkIO.token)return;
 gFclkIO.memory=memory;gFclkIO.policy=policy;
}
// Once per boot, from the native boot only (before the Metal nub and the restart window), only beside a foreign main display.
// 0 = held; 1 = not run (not foreign / already ran / another DP operation); 3 = refused or failed (the receipt says where).
uint32_t foreignClockRun(bool second,char*text,uint32_t cap){
 if(text&&cap)text[0]=0;
 if(!dpMainForeign())return 1;
 if(__atomic_exchange_n(&gFclkRan,1u,__ATOMIC_ACQ_REL))return 1;
 if(__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)||__atomic_load_n(&gDpLtRan,__ATOMIC_ACQUIRE)||__atomic_load_n(&gPreholdRan,__ATOMIC_ACQUIRE))return 1;
 gFclkIO.second=second;
 const bool ok=gFclkSeq.run();
 const auto&r=gFclkSeq.receipt();
 if(text&&cap)snprintf(text,cap,"%s at %s (first %s): disp/dpp %u/%u -> %u/%u kHz, dcf %u kHz, replies %u/%u, %u message(s), floor attempted %u",
  n48fclk::result_name(r.result),n48fclk::phase_name(r.phase),n48fclk::phase_name(r.first),r.before.dispKhz,r.before.dppKhz,r.after.dispKhz,r.after.dppKhz,
  r.after.dcfKhz?r.after.dcfKhz:r.before.dcfKhz,r.rawDisp,r.rawDpp,r.messages,r.floorAttempted);
 N48LOG("foreign clock: %s",text?text:"");
 return ok?0u:3u;
}
