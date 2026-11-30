// Caller has independently excluded clock/mode/copy mutation. Session->CLI->
// scan is the existing lock order. No register write or resource release here.
static bool scan_dp_abort_owner_locked(uint32_t gen,uint32_t lease){
 return gDcn.armed&&gDcn.dev&&gScan.acquired&&gen&&gen==gScan.gen&&
  gen==gScan.dpHold.generation&&lease&&lease==gScan.dpLeaseToken&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&!gScan.dpHold.faulted&&
  !gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&!gScan.storm.tripped&&
  !gDcn.stormTripped&&!gDcn.flipPrepared&&!gDcn.flipHeld&&!gScan.dpPair.prepared&&
  !gScan.dpPair.live&&!gScan.dpPrivateTable&&!gScan.dpOriginal.returning&&
  amdgpu::dal_hdmi_owned(lease)&&
  (hdmiLeaseReady(lease)||gHdmiLease.presentation_owner(lease));
}
static bool scan_dp_abort_observe_locked(uint32_t gen,uint32_t lease,uint64_t source){
 if(!scan_dp_abort_owner_locked(gen,lease)||
    (!gScan.dpHold.held&&!gScan.dpHold.reserved&&!gScan.dpHold.aborted)||
    gScan.tbl.pendActive||gDcn.d.hubp_power_gated[0])return false;
 ScanGeom geom{};ScanExact exact{};scan_read_geom(&geom);scan_read_exact(&exact);
 uint64_t cur=0,early=0;bool pending=true;
 if(geom.w!=3840||geom.h!=2160||geom.pitchPx!=3840||(geom.fmt!=8&&geom.fmt!=10)||geom.sw||geom.dcc||
    exact.vmid||exact.tmz||exact.vpStart||gScan.width!=3840||gScan.height!=2160||gScan.pitchPx!=3840||
    dcn41_hubp_read_primary_addr(&gDcn.d,0,&cur)!=DCN41_OK||
    dcn41_hubp_is_flip_pending(&gDcn.d,0,&pending,&early)!=DCN41_OK||
    pending||!cur||cur!=early||(source&&source!=cur)||cur==gScan.consoleMc)return false;
 bool known=false;
 for(unsigned i=0;i<n48scan::kMaxSlots;i++)if(gScan.tbl.s[i].used&&gScan.tbl.s[i].mc==cur&&
    gScan.tbl.s[i].bytes>=3840ull*2160*4)known=true;
 if(known)gScan.lastActivityNs=now_ns();return known;
}
bool scanDpAbortObserve(uint32_t gen,uint32_t lease,uint64_t source){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=scan_dp_abort_observe_locked(gen,lease,source);IOLockUnlock(l);return ok;
}
bool scanDpAbortAdmission(uint32_t gen,uint32_t lease,uint64_t source){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=hdmiLeaseReady(lease)&&scan_dp_abort_observe_locked(gen,lease,source)&&
  n48dpscan::cancel_verified(gScan.dpHold,gen);
 IOLockUnlock(l);return ok;
}
bool scanDpAbortedHealthy(uint32_t gen,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=scan_dp_abort_owner_locked(gen,lease)&&gScan.dpHold.aborted&&gScan.dpHold.returned&&
  !gScan.dpHold.held&&!gScan.dpHold.reserved&&gHdmiLease.presentation_owner(lease);
 if(ok)gScan.lastActivityNs=now_ns();IOLockUnlock(l);return ok;
}
