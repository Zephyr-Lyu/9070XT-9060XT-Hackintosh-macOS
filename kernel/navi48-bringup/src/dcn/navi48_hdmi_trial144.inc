// Included inside n48dcn, after private hardware adapters. One-shot opt-in
// experiment; executes only on a set_mode request, never restores60 automatically.
// Defined in navi48_dcn.cpp after the ufclear adapter (dcn/navi48_hdmi_boot_latch.h).
bool hdmiTrialBootLatch(uint32_t token);
namespace {
n48rates::Gate gTrialGate;
uint32_t gTrialClosing=0;
struct Trial144IO {
 uint32_t token;uint32_t fromMode;uint64_t deadline;const n48rx4::Plan&plan;
 uint64_t now_us(){return ::now_ns()/1000ull;}
 bool aborted(){return __atomic_load_n(&gTrialClosing,__ATOMIC_ACQUIRE)!=0;}
 bool guard(){return !aborted()&&now_us()<deadline&&gDcn.dev&&gDcn.armed&&hdmiLeaseReady(token)&&hdmiBuffersValidate(token)&&
  dcn_rreg(&gDcn,N48D2_OTG0_H_TOTAL)==3999&&dcn_rreg(&gDcn,N48D2_OTG0_V_TOTAL)==2221;}
 static uint32_t address(unsigned seg,uint32_t off){return seg==1?N48D2_SEG1+off:seg==2?N48D2_SEG2+off:0xffffffffu;}
 bool owns(unsigned seg,uint32_t off,bool write){
  if(!write&&seg==2&&off==0x1c4d)return true;
  for(unsigned i=0;i<plan.count;++i){const auto&s=plan.steps[i].op;
   if(s.seg!=seg||s.dword!=off)continue;
   using O=ModeSet::Op;
   if(s.op==O::Write||s.op==O::Update)return true;
   if(!write&&(s.op==O::WaitSet||s.op==O::WaitClear||s.op==O::WaitValue||s.op==O::Require))return true;
  }return false;
 }
 bool read(unsigned seg,uint32_t off,uint32_t&v){if(!guard()||!owns(seg,off,false))return false;v=dcn_rreg(&gDcn,address(seg,off));return v!=0xffffffffu;}
 bool write(unsigned seg,uint32_t off,uint32_t value){
  if(!guard()||!owns(seg,off,true)||!dcn41_allow_write(&gDcn.allow,address(seg,off),value,"hdmi144")||!hdmiLeaseMutating(token))return false;
  if(address(seg,off)==0x4faa)N48LOG("HDMI trial transition observation: secondary ODM before %#x write %#x",dcn_rreg(&gDcn,0x4faa),value);
  amdgpu::WREG32(*gDcn.dev,address(seg,off),value);return guard();
 }
 bool preflight(const n48rx4::Plan&p){
  if((hdmiTrialMode()!=5&&p.mode!=hdmiTrialMode())||!guard()||!dm_latched_on()||gHdmiDmState.poisoned)return false;
  for(unsigned c=0;c<4;++c){n48hdmiclock::Packet q{};for(unsigned j=0;j<16;++j)q.dw[j]=p.commands[c][j];if(!(hdmiTrialMode()==5?n48hdmidm::allowedRates(q,fromMode,p.mode):p.mode==4?n48hdmidm::allowed165(q):n48hdmidm::allowed144(q)))return false;}
  for(unsigned i=0;i<p.count;++i){auto&s=p.steps[i].op;
   if(s.op==ModeSet::Op::Write||s.op==ModeSet::Op::Update)
    if(!dcn41_allow_write(&gDcn.allow,address(s.seg,s.dword),s.value,"hdmi144-preflight"))return false;
  }return true;
 }
 bool firmware(const uint32_t*w,uint64_t end){if(!guard())return false;
  const uint64_t now=now_us();const uint64_t bounded=end-now>500000?now+500000:end;
  return hdmiFirmwareSendStaged(token,w,16,bounded,hdmiTrialMode()!=5&&plan.mode==3,hdmiTrialMode()!=5&&plan.mode==4,hdmiTrialMode()==5?fromMode:0,hdmiTrialMode()==5?plan.mode:0)==(uint32_t)n48hdmiclock::Result::Ok&&guard();
 }
 bool scdc(unsigned line,uint32_t value,uint64_t){
  if(line!=3||value!=(plan.mode==4?3u:0u)||!guard()||__atomic_exchange_n(&gDdcBusy,1u,__ATOMIC_ACQ_REL))return false;
  struct Engine:DdcKextEnv {
   Trial144IO&io;explicit Engine(Trial144IO&i):io(i){}
   uint32_t rd(uint32_t seg,uint32_t off){return io.guard()?DdcKextEnv::rd(seg,off):0xffffffffu;}
   void wr2(uint32_t off,uint32_t v){if(!io.guard()){refusedFlag=true;return;}DdcKextEnv::wr2(off,v);}
  } engine(*this);
  struct Lease {Trial144IO&io;bool valid(){return io.guard();}} lease{*this};
  n48scdc::Transport<Engine,Lease> transport(engine,lease);uint8_t back=0xff;
  bool ok=hdmiLeaseMutating(token)&&transport.write(3,0x20,(uint8_t)value)&&transport.read(3,0x20,back)&&back==value;
  __atomic_store_n(&gDdcBusy,0u,__ATOMIC_RELEASE);return ok&&guard();
 }
 void delay_us(uint32_t us){dcn_udelay(nullptr,us);}
};
}
uint32_t hdmiTrialMode(){
// HDMI40-BEGIN
 if(hdmiEdidOn())return 0u; // old UUID service/trial must not bypass the new EDID policy
// HDMI40-END
 uint32_t a=0,b=0,c=0;PE_parse_boot_argn("navi48-hdmi-rates-norestore",&c,sizeof(c));PE_parse_boot_argn("navi48-hdmi144-norestore",&a,sizeof(a));PE_parse_boot_argn("navi48-hdmi165-norestore",&b,sizeof(b));
 return c==1&&a==0&&b==0?5u:c==0&&a==1&&b==0?3u:c==0&&b==1&&a==0?4u:0u; // ambiguous opt-ins fail closed
}
bool hdmiTrial144Enabled(){return hdmiTrialMode()!=0;}
bool hdmiTrialBlocksStop(){return gTrialGate.phase()!=0;}
void hdmiTrialClose(){gTrialGate.close();__atomic_store_n(&gTrialClosing,1u,__ATOMIC_RELEASE);}
int hdmiTrial144State(uint32_t*now,uint32_t*flags){
 if(!now||!flags)return -1;
 const auto state=gTrialGate.snapshot();const auto phase=state&255u;
 *now=phase==3?0u:(state>>8)&255u;*flags=phase==1?N48_MST_BUSY:phase==3?N48_MST_FAILED:0;return 0;
}
int hdmiTrial144Set(uint32_t mode,uint32_t*now){
 if(!now)return N48_SMR_REFUSED;
 uint32_t flags;hdmiTrial144State(now,&flags);
 if(!hdmiTrial144Enabled()||__atomic_load_n(&gTrialClosing,__ATOMIC_ACQUIRE)){N48LOG("HDMI trial refused: disabled-or-closing");return N48_SMR_REFUSED;}
 if(flags&N48_MST_FAILED)return N48_SMR_FAILED;
 if(flags&N48_MST_BUSY)return N48_SMR_BUSY;
 if(mode==*now)return N48_SMR_OK;
 const uint32_t fromMode=*now;const bool repeated=hdmiTrialMode()==5;
 if(mode<2||mode>4||(!repeated&&(mode!=hdmiTrialMode()||fromMode!=1))){N48LOG("HDMI trial refused: mode %u current %u",mode,*now);return N48_SMR_REFUSED;}
 if(!gTrialGate.begin(fromMode,repeated))return N48_SMR_BUSY;
 // Heap-owned plans: never put ~16 KiB on a kernel stack.
 struct Work {ModeSet::Plan scratch;n48rx4::Plan plan;};
 Work*w=static_cast<Work*>(IOMalloc(sizeof(Work)));uint32_t token=0;bool attempted=false,ok=false,adopted=false;
 const char*stage="allocation";uint32_t measurement=0xffffffffu,fe=0xffffffffu,be=0xffffffffu;
 if(w){
  stage="lease-begin";token=hdmiLeaseBeginForTrial(&adopted);const uint64_t end=::now_ns()/1000ull+200000;
  while(token&&!hdmiLeaseReady(token)&&::now_ns()/1000ull<end&&!__atomic_load_n(&gTrialClosing,__ATOMIC_ACQUIRE))IOSleep(1);
  const uint32_t abort=0;
  bool ready=false;
  if(token){
   stage="lease-drain";
   if(hdmiLeaseReady(token)){
    stage="buffer-capture";
    if(hdmiBuffersCapture(token,::now_ns()/1000ull+100000)){
     // Login-window case: the main HUBP0 may still carry only the known
     // sticky boot underflow. Clear it once (ufclear hubp0) before the
     // strict baseline; any other HUBP0 state refuses with no write.
     stage="boot-latch";
     if(hdmiTrialBootLatch(token)){
      stage="baseline-measure";
      const auto *old=n48modeplans::find(fromMode);
      measurement=hdmiMeasure(token,old?old->pix_khz:148500,old?old->htotal:2200,old?old->vtotal:1125,::now_ns()/1000ull+1000000,&abort);
      if(measurement==(uint32_t)n48hdmimeasure::Result::Verified){
       stage="baseline-encoding";fe=dcn_rreg(&gDcn,0x58c0);be=dcn_rreg(&gDcn,0x58e7);
       ready=(fe&7)==(fromMode==1?2u:3u)&&(be&7)==(fromMode==1?2u:3u);
      }
     }
    }
   }
  }
  if(ready){
   stage="plan-build";
   Edid::DetailedTiming from{148500,1920,280,88,44,1080,45,4,5,true,true,false};
   if(const auto *old=n48modeplans::find(fromMode))from={old->pix_khz,(uint16_t)old->hactive,(uint16_t)(old->htotal-old->hactive),(uint16_t)old->hfp,(uint16_t)old->hsync,(uint16_t)old->vactive,(uint16_t)(old->vtotal-old->vactive),(uint16_t)old->vfp,(uint16_t)old->vsync,old->hsync_pos,old->vsync_pos,false};
   if(n48rx4::build(mode,from,true,fromMode!=1,w->scratch,w->plan)){
    stage="executor";Trial144IO io{token,fromMode,::now_ns()/1000ull+2000000,w->plan};
    const auto r=n48rx4::execute(io,w->plan,io.deadline);attempted=r.mutation_attempted;
    ok=r.result==n48rx4::ExecResult::Complete&&
       hdmiMeasure(token,n48modeplans::find(mode)->pix_khz,n48modeplans::find(mode)->htotal,n48modeplans::find(mode)->vtotal,::now_ns()/1000ull+1000000,&gTrialClosing)==(uint32_t)n48hdmimeasure::Result::Verified;
    N48LOG("HDMI trial no-restore: mode %u result %u step %u mutation %u measured %u",mode,(unsigned)r.result,r.step,attempted,ok);
    if(ok){firstFaultArm(mode);stage="lease-finish";ok=adopted?hdmiLeaseEndAdopted(token,true,true):hdmiLeaseFinish(token,true);firstFaultSample(n48firstfault::Released,2,0,0,ok?0u:1u,mode);}
   }
  }
  IOFree(w,sizeof(Work));
 }
 if(!ok)N48LOG("HDMI trial refused: stage %s token %u measurement %u FE %#x BE %#x mutation %u",stage,token,measurement,fe,be,attempted);
 if(!ok&&!attempted&&token&&!(adopted?hdmiLeaseEndAdopted(token,false,false):hdmiLeaseCancel(token)))attempted=true;
 if(!ok&&attempted&&adopted)(void)hdmiLeaseEndAdopted(token,false,true); // Option A: retire the hold, keep barrier
 // No restore, no firmware retry. Uncertain output keeps admission/pins held.
 gTrialGate.finish(mode,ok,attempted);
 *now=ok?mode:attempted?0u:fromMode;
 return ok?N48_SMR_OK:attempted?N48_SMR_FAILED:N48_SMR_REFUSED;
}
