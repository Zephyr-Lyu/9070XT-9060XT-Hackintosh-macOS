// Included after snapshot ownership helpers. Same production body is compiled
// by host tests with lock/WB/scan stand-ins. No firmware or memory write path.
static bool dp_abort_owner_locked(Session*s,const n48dp_msg&owner,uint32_t lease,bool resumed){
 if(!s||!lease||!s->ws||scan_foreign(s)||s->dpClosing||!s->dpProvider||
    !s->dpPause.attached||s->dpPause.retained||s->dpPause.m.fault||
    s->dpPause.m.phase!=(resumed?N48DP_RESUMED:N48DP_ACKED)||
    !n48dp_token(&s->dpPause.m,&owner)||owner.session!=s->id||!owner.epoch||!owner.request||
    owner.generation!=n48dcn::scanGeneration()||s->dpDrainRequest!=owner.request||
    !dp_pause_registration_known(s)||dp_pause_cpu_unknown(s)||hung_now()||sess_poisoned(s)||
    __atomic_load_n(&gRecovering,__ATOMIC_ACQUIRE)||
    !gCtx||!gCtx->dev||!gCtx->cp.wb_cpu||
    !n48abort::preparations(s->dpSnapshot.state,s->dpFrames.state,s->dpFrames.busy,
                          s->dpSnapshot.holdToken,s->dpFrames.holdToken)||
    s->dpFrames.busyTicket||s->dpFrames.returnRequested||
    s->dpFrames.lastTicket[0]||s->dpFrames.lastTicket[1]||s->dpFrames.lastTicket[2]||
    gDpCursorStorage.faulted||gDpCursorStorage.uploading)return false;
 if(gDpCursorStorage.held){const auto&c=gDpCursorStorage.info;
  if(c.epoch!=owner.epoch||c.session!=owner.session||c.request!=owner.request||c.generation!=owner.generation)return false;}
 if(s->dpAbort.state){
  if(s->dpAbort.lease!=lease||s->dpAbort.state!=(resumed?2u:1u))return false;
  const auto n=now_ns()/1000u;
  if(!resumed&&(n<s->dpAbort.startUs||n>=s->dpAbort.endUs))return false;
 }else if(resumed)return false;
 sysmem_rmb();const uint64_t retired=*seq_slot();
 if(retired==UINT64_MAX||retired<s->dpDrainSeq||!dp_drain_ok(s,retired)||   // 0.0.810 (C2c): was the sticky flag
    __atomic_load_n(&gRecovering,__ATOMIC_ACQUIRE))return false;
 return resumed?n48dcn::scanDpAbortedHealthy((uint32_t)owner.generation,lease):
  n48dcn::scanDpAbortObserve((uint32_t)owner.generation,lease,s->dpSnapshot.info.sourceMC);
}
bool n1c_dp_abort_begin(const N1cRef&ref,const n48dp_msg&owner,uint32_t lease,uint64_t endUs){
 if(!dp_producer_enabled())return false;
 Session*s=sess_lock(ref,true);if(!s)return false;IOLockLock(gCliLock);
 const auto start=now_ns()/1000u;
 bool ok=!s->dpAbort.state&&endUs>start&&endUs-start<=n48abort::BudgetUs&&
  dp_abort_owner_locked(s,owner,lease,false);
 if(ok){s->dpAbort.state=1;s->dpAbort.lease=lease;s->dpAbort.startUs=start;s->dpAbort.endUs=endUs;}
 IOLockUnlock(gCliLock);sess_unlock(s);return ok;
}
bool n1c_dp_abort_owned(const N1cRef&ref,const n48dp_msg&owner,uint32_t lease){
 if(!dp_producer_enabled())return false;
 Session*s=sess_lock(ref,true);if(!s)return false;IOLockLock(gCliLock);
 const bool ok=s->dpAbort.state==1&&dp_abort_owner_locked(s,owner,lease,false);
 IOLockUnlock(gCliLock);sess_unlock(s);return ok;
}
bool n1c_dp_abort_resume(const N1cRef&ref,const n48dp_msg&owner,uint32_t lease){
 if(!dp_producer_enabled())return false;
 Session*s=sess_lock(ref,true);if(!s)return false;IOLockLock(gCliLock);
 const bool ok=s->dpAbort.state==1&&dp_abort_owner_locked(s,owner,lease,false)&&
  n48dcn::scanDpAbortedHealthy((uint32_t)owner.generation,lease)&&n48dp_gate_resume(&s->dpPause,&owner);
 if(ok)s->dpAbort.state=2;
 // All allocation metadata, snapshot copy receipt, ACK fence, owner and pins
 // remain intact. The one-shot request cannot be repeated in this boot.
 IOLockUnlock(gCliLock);sess_unlock(s);return ok;
}
