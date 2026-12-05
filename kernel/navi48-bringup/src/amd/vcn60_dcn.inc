// VCN60-BEGIN
// Included after vcn55_dcn.inc: retains its metadata and mutation lease.
bool vcn60Pipe1Generation(uint32_t gen){return vcn55Pipe1Retained()&&gen==gV55ScanGeneration;}
bool vcn60Candidate(){return n48vcn50::mode2()&&dpOneDisplay()&&dpSecondPipe1()&&vcnPairLive();}   // 0.1.129
bool vcn60DisplayOwned(uint32_t t,n48vcn60::Failure&f){
 using namespace n48vcn60;
#define C60(c,id,raw) if(!check((c),id,uint32_t(raw),f))return false
 C60(t&&__atomic_load_n(&gV50DisplayToken,__ATOMIC_ACQUIRE)==t,DisplayToken,gV50DisplayToken);
 C60(__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE),DisplayBusy,gDpLtBusy);
 C60(__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE),DmBusy,gDmBusy);
 C60(gV50Ring,Ring,0);
 C60(gV50Ring->wptr==gV50Wptr,RingWptr,gV50Ring->wptr);
 C60(gV50Ring->rptr==gV50Rptr,RingRptr,gV50Ring->rptr);
 C60(gV50Ring->submitted==gV50Ring->reported,RingIdle,gV50Ring->submitted);
 // The retained owner fields do not change on a flip. Avoid live address,
 // pending, cursor, per-frame counters and transient writer-lock predicates.
 const auto&c=gDp160ClockConnection;auto&t0=gDp160Trial;
 C60(!modeTrialBusy(),MainTrialBusy,modeTrialBusy());
 C60(!gMtHoldAlive,MainHoldAlive,gMtHoldAlive);
 C60(!gMtWdAlive,MainWatchAlive,gMtWdAlive);
 C60(!n48mt::ld(gMt.launching),MainLaunching,n48mt::ld(gMt.launching));
 // The HDMI trial gate is claimed before its lease. A refused attempt can
 // briefly be Busy while this DP lease remains intact (trial144.inc:81).
 C60(n48vcn50::window()||gTrialGate.phase()!=1u,MainTrialPhase,gTrialGate.phase());
 C60(!gDp160ForwardOwner,MainForward,bool(gDp160ForwardOwner));
 C60(gDp160Operation==2u,MainOperation,gDp160Operation);
 C60(gDp160Cached.op==6u,MainCachedOp,gDp160Cached.op);
 C60(!gDp160Cached.rc,MainCachedRc,gDp160Cached.rc);
 C60(gDp160Cached.result==uint32_t(n48dp160::Result::Live),MainCachedResult,gDp160Cached.result);
 C60(t0.live,MainLive,t0.live);
 C60(t0.movingActive,MainMoving,t0.movingActive);
 C60(t0.leaseTaken,MainLeaseTaken,t0.leaseTaken);
 C60(!t0.abort(),MainAbort,t0.abort());
 C60(vcnPairLive(),MainRate,gDpLiveHz);   // 0.1.129
 C60(gDp160ReturnOperation!=1u,MainReturn,gDp160ReturnOperation);
 C60(gDp160ReturnHardwareOperation!=1u,MainHardwareReturn,gDp160ReturnHardwareOperation);
 C60(c.prepared==true,MainPrepared,c.prepared);
 C60(c.failed==false,MainFailed,c.failed);
 C60(c.returning==false,MainReturning,c.returning);
 C60(c.desktopScanOpen==false,MainDesktopScanOpen,c.desktopScanOpen);
 C60(c.desktopHdmiOpen==false,MainDesktopHdmiOpen,c.desktopHdmiOpen);
 C60(c.desktopProviderOpen==false,MainDesktopProviderOpen,c.desktopProviderOpen);
 C60(c.report.state==n48shared::State::Held,MainClockState,c.report.state);
 C60(c.report.first==n48shared::Fault::None,MainClockFault,c.report.first);
 C60(c.lease.token==t,MainLeaseToken,c.lease.token);
 C60(t0.lease==t,MainTrialToken,t0.lease);
 C60(c.lease.generation&&c.lease.generation==t0.gen,MainGeneration,c.lease.generation);
 C60(c.lease.epoch,MainEpoch,c.lease.epoch);
 C60(gScan.gen==c.lease.generation,MainScanGeneration,gScan.gen);
 C60(gScan.dpHold.generation==c.lease.generation,MainHoldGeneration,gScan.dpHold.generation);
 C60(gScan.dpLeaseToken==t,MainScanToken,gScan.dpLeaseToken);
 C60(!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE),MainClosing,gScan.dpClosing);
 C60(gScan.dpHold.held,MainHeld,gScan.dpHold.held);
 C60(gScan.dpPair.live,MainPairLive,gScan.dpPair.live);
 C60(gScan.dpPrivateTable,MainPrivateTable,bool(gScan.dpPrivateTable));
 C60(gHdmiLease.presentation_owner(t),MainPresentationLease,t);
 C60(amdgpu::dal_hdmi_owned(t),MainDalLease,t);
 C60(c.session.id,PresentationSession,c.session.id);
 C60(c.session.id==amdgpu::vcn55ScanOwner(),PresentationScanOwner,amdgpu::vcn55ScanOwner());
 C60(c.session.id==t0.producerRef.id,PresentationProducerSession,t0.producerRef.id);
 C60(c.session.slot==t0.producerRef.slot,PresentationSlot,t0.producerRef.slot);
 C60(c.producer.session==c.session.id,PresentationTokenSession,c.producer.session);
 C60(c.producer.generation==c.lease.generation,PresentationGeneration,c.producer.generation);
 C60(c.producer.epoch,PresentationEpochZero,c.producer.epoch);
 C60(c.producer.request,PresentationRequestZero,c.producer.request);
 C60(c.producer.session==t0.producerToken.session,ProducerSession,t0.producerToken.session);
 C60(c.producer.generation==t0.producerToken.generation,ProducerGeneration,t0.producerToken.generation);
 C60(c.producer.epoch==t0.producerToken.epoch,ProducerEpoch,t0.producerToken.epoch);
 C60(c.producer.request==t0.producerToken.request,PresentationProducerToken,t0.producerToken.request);
 C60(!c.producer.fault,PresentationFault,c.producer.fault);
 C60(c.fb==&t0.framebuffer,PresentationFramebuffer,c.fb==&t0.framebuffer);
 C60(t0.framebuffer.acquired,PresentationAcquired,t0.framebuffer.acquired);
 C60(!t0.framebuffer.released60,PresentationReleased,t0.framebuffer.released60);
 if(!amdgpu::vcn60PresentationOwner(c.session,c.producer,f))return false;
 C60(gDp160ClockConnection.producer.epoch==gV55PresentationEpoch,PresentationEpoch,gDp160ClockConnection.producer.epoch);
 C60(gDp160ClockConnection.producer.request==gV55PresentationRequest,PresentationRequest,gDp160ClockConnection.producer.request);
 C60(vcn55Pipe1Retained(),SecondaryLease,gV55SecondaryToken);
 C60(gV55MutationToken&&gV55Pipe1Mutators.owner60()==gV55MutationToken,SecondaryGateOwner,gV55Pipe1Mutators.owner60());
 C60(gV55Pipe1Mutators.word60()==0x80000000u,SecondaryGateWord,gV55Pipe1Mutators.word60());
 C60(gV55MutationToken==__atomic_load_n(&gV55SecondaryToken,__ATOMIC_ACQUIRE),SecondaryToken,gV55SecondaryToken);
 const auto&x=gSX[1];const auto&p=gD2Pl[0];
 if(gV55Parked){   // v4: parked pipe 1 (vcn55_dcn.inc): the scan stays released, no link, no op; same contender rule as below
  C60(!x.acquired&&!x.restoring&&!x.wantRestore&&!x.watchdogAlive,SecondaryAcquired,
      (x.acquired?1u:0u)|(x.restoring?2u:0u)|(x.wantRestore?4u:0u)|(x.watchdogAlive?8u:0u));
  C60(n48vcn50::window()||!dp2e::gBusy,SecondaryContender,dp2e::gBusy);
  C60(dpOneDisplay()&&dpSecondPipe1(),SecondaryLayout,uint32_t(dpOneDisplay())|(uint32_t(dpSecondPipe1())<<1));
  C60(!__atomic_load_n(&gDp2RateBusy,__ATOMIC_ACQUIRE),SecondaryRateBusy,gDp2RateBusy);
  C60(!__atomic_load_n(&gDp2Resizing,__ATOMIC_ACQUIRE),SecondaryResizing,gDp2Resizing);
  C60(!(__atomic_load_n(&dp2e::gLiveSeq,__ATOMIC_ACQUIRE)&1u),SecondaryLiveSeq,dp2e::gLiveSeq);
  C60(!__atomic_load_n(&dp2e::gLinkLive,__ATOMIC_ACQUIRE),SecondaryLinkLive,dp2e::gLinkLive);
  return true;
 }
 C60(x.acquired,SecondaryAcquired,x.acquired);
 C60(!x.revoked,SecondaryRevoked,x.revoked);
 C60(!x.restoring,SecondaryRestoring,x.restoring);
 C60(!x.wantRestore&&!x.restoreFailed,Pipe1Restore,(x.wantRestore?1u:0u)|(x.restoreFailed?2u:0u));
 C60(x.gen==gV55ScanGeneration,SecondaryGeneration,x.gen);
 C60(x.descInst==1u,SecondaryInstance,x.descInst);
 C60(amdgpu::vcn55ScanOwner()==gV55ScanSession,SecondarySession,amdgpu::vcn55ScanOwner());
 C60(x.bufA==gV55BufA,SecondaryBufA,x.bufA);
 C60(x.bufB==gV55BufB,SecondaryBufB,x.bufB);
 C60(x.width==1920u,SecondaryWidth,x.width);
 C60(x.height==1080u,SecondaryHeight,x.height);
 C60(x.pitchPx==1920u,SecondaryPitch,x.pitchPx);
 C60(p.stage==N48D2_PL_HELD,SecondaryStage,p.stage);
 C60(p.mc[0]==gV55BufA,SecondaryMcA,p.mc[0]);
 C60(p.mc[1]==gV55BufB,SecondaryMcB,p.mc[1]);
 C60(amdgpu::n1c_d2_pinned(1),SecondaryPinned,amdgpu::n1c_d2_pinned(1));
 C60(x.tbl.s[0].used==gV55SlotUsed[0],SecondarySlot0Used,x.tbl.s[0].used);
 C60(x.tbl.s[0].mc==gV55SlotMc[0],SecondarySlot0Mc,x.tbl.s[0].mc);
 C60(x.tbl.s[0].bytes==gV55SlotBytes[0],SecondarySlot0Bytes,x.tbl.s[0].bytes);
 C60(x.tbl.s[1].used==gV55SlotUsed[1],SecondarySlot1Used,x.tbl.s[1].used);
 C60(x.tbl.s[1].mc==gV55SlotMc[1],SecondarySlot1Mc,x.tbl.s[1].mc);
 C60(x.tbl.s[1].bytes==gV55SlotBytes[1],SecondarySlot1Bytes,x.tbl.s[1].bytes);
 C60(x.tbl.s[2].used==gV55SlotUsed[2],SecondarySlot2Used,x.tbl.s[2].used);
 C60(x.tbl.s[2].mc==gV55SlotMc[2],SecondarySlot2Mc,x.tbl.s[2].mc);
 C60(x.tbl.s[2].bytes==gV55SlotBytes[2],SecondarySlot2Bytes,x.tbl.s[2].bytes);
 // gBusy is a *contender* flag: dp2(), dp2RateSet(), live_adopt() set it
 // BEFORE dpOperationAcquire(), then clear it on refusal. Our retained
 // gDpLtBusy excludes every mutation; testing the contender causes false IRQ
 // faults. A steady watcher tick only senses HPD; retries/no-op rate requests
 // can hit this interval. Neither a busy contender nor the HDMI trial gate
 // replaces the retained owner/token or physical clock proof.
 C60(n48vcn50::window()||!dp2e::gBusy,SecondaryContender,dp2e::gBusy);
 C60(dpOneDisplay()&&dpSecondPipe1(),SecondaryLayout,uint32_t(dpOneDisplay())|(uint32_t(dpSecondPipe1())<<1));
 C60(!__atomic_load_n(&gDp2RateBusy,__ATOMIC_ACQUIRE),SecondaryRateBusy,gDp2RateBusy);
 C60(!__atomic_load_n(&gDp2Resizing,__ATOMIC_ACQUIRE),SecondaryResizing,gDp2Resizing);
 C60(!(__atomic_load_n(&dp2e::gLiveSeq,__ATOMIC_ACQUIRE)&1u),SecondaryLiveSeq,dp2e::gLiveSeq);
 C60(dp2e::gUp,SecondaryUp,dp2e::gUp);
 C60(dp2e::gLinkLive||(gV55LinkDown&&vcn55Pipe1LinkDown()),SecondaryLinkLive,dp2e::gLinkLive|(gV55LinkDown?2u:0u));   // v6
 C60(dp2e::gRateMode!=0u,SecondaryRateMode,dp2e::gRateMode);   // 0.0.998: any verified mode
 return true;
#undef C60
}
bool vcn60RegistersHeld(uint32_t reference,n48vcn60::Failure&f){
 using namespace n48vcn60;
 if(!check(gV55Layout==n48vcn55::Pipe1Dp165,Layout,uint32_t(gV55Layout),f))return false;
 const auto a=gDcn.seg[1],b=gDcn.seg[2];
 // DET_SIZE_CURRENT (12:8) is the stable hardware allocation. The low five
 // bits are the request, not the live size. Plane shadow/pending words, raster
 // update words, cursor and surface format/address registers are NOT clocks.
 const uint32_t offsets[]={0x4bbu,0x4bcu,0x4bdu,0x4beu};
 const uint32_t sizes[]={7u,3u,0u,7u};
 for(unsigned i=0;i<4;++i){const auto raw=dcn_rreg(&gDcn,b+offsets[i]);
  if(!check(raw!=UINT32_MAX&&(raw&0x1f00u)==(sizes[i]<<8),Id(Det0+i),raw,f))return false;}
 if(!check(n48vcn55::pipe1Dto(gV55Dto1,reference),Pipe1DtoRatio,gV55Dto1,f))return false;
 const auto phase=dcn_rreg(&gDcn,a+0x85u),modulo=dcn_rreg(&gDcn,a+0x86u);
 return check(phase==gV55P1Phase,PixelPhase,phase,f)&&check(modulo==720000000u,PixelModulo,modulo,f);   // 0.0.998: the captured mode's clock
}
void vcn60Health(){
 // Worker context only. Exercise the actual health consumer during a dry run.
 (void)scanDpPrivateHealthMask(gDp160ClockConnection.lease.generation,gV50DisplayToken);
}
// VCN60-END
