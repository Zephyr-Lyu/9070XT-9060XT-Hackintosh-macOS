// Diagnostic reads only. Never clears a flag or changes presentation admission.
namespace {
n48firstfault::Recorder gFirstFault;
uint32_t gFirstFaultLock=0,gFirstFaultActive=0,gFirstFaultFrozen=0,gFirstFaultDumped=0,gFirstFaultSkipped=0,gFirstFaultMode=0;
void firstFaultSample(uint32_t phase,uint32_t inst,uint64_t slot,uint64_t seq,uint32_t rc,uint32_t mode=0){
 if(!__atomic_load_n(&gFirstFaultActive,__ATOMIC_ACQUIRE)||__atomic_load_n(&gFirstFaultFrozen,__ATOMIC_ACQUIRE))return;
 if(__atomic_exchange_n(&gFirstFaultLock,1u,__ATOMIC_ACQ_REL)){__atomic_fetch_add(&gFirstFaultSkipped,1u,__ATOMIC_RELAXED);return;}
 if(!gFirstFault.frozen&&gDcn.dev&&gDcn.armed){
  n48firstfault::Sample s{};s.begin=::now_ns();s.phase=phase;s.instance=inst;s.slot=slot;s.sequence=seq;s.result=rc;s.mode=mode?mode:__atomic_load_n(&gFirstFaultMode,__ATOMIC_ACQUIRE);
  for(unsigned i=0;i<n48firstfault::RegCount;++i)s.reg[i]=dcn_rreg(&gDcn,n48firstfault::Registers[i]);
  s.end=::now_ns();if(gFirstFault.add(s))__atomic_store_n(&gFirstFaultFrozen,1u,__ATOMIC_RELEASE);
 }
 __atomic_store_n(&gFirstFaultLock,0u,__ATOMIC_RELEASE);
}
void firstFaultArm(uint32_t mode,uint32_t phase=n48firstfault::Verified){
 // Acquisition and mode callbacks share the same nonblocking recorder lock.
 if(__atomic_exchange_n(&gFirstFaultLock,1u,__ATOMIC_ACQ_REL)){__atomic_fetch_add(&gFirstFaultSkipped,1u,__ATOMIC_RELAXED);return;}
 if(mode)__atomic_store_n(&gFirstFaultMode,mode,__ATOMIC_RELEASE);
 (void)gFirstFault.arm(::now_ns());
 __atomic_store_n(&gFirstFaultActive,1u,__ATOMIC_RELEASE);
 __atomic_store_n(&gFirstFaultLock,0u,__ATOMIC_RELEASE);
 firstFaultSample(phase,2,0,0,0,mode);
}
void firstFaultDump(){
 // Called by the existing secondary watchdog, outside its engine lock.
 if(!__atomic_load_n(&gFirstFaultFrozen,__ATOMIC_ACQUIRE)||__atomic_exchange_n(&gFirstFaultDumped,1u,__ATOMIC_ACQ_REL))return;
 N48LOG("first-fault: reason %u rows %u skipped %u; sequential reads, first observed only, UCLK unavailable",gFirstFault.reason,gFirstFault.count,__atomic_load_n(&gFirstFaultSkipped,__ATOMIC_RELAXED));
 for(unsigned i=0;i<gFirstFault.count;++i){const auto&s=gFirstFault.at(i);
  N48LOG("first-fault: row %u begin %llu end %llu phase %u inst %u slot %llu seq %llu rc %u mode %u",i,s.begin,s.end,s.phase,s.instance,s.slot,s.sequence,s.result,s.mode);
  for(unsigned j=0;j<n48firstfault::RegCount;j+=5)
   N48LOG("first-fault: row %u regs %u %08x %08x %08x %08x %08x",i,j,s.reg[j],s.reg[j+1],s.reg[j+2],s.reg[j+3],s.reg[j+4]);
 }
}
}
