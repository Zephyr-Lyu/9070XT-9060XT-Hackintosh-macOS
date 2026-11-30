// Included inside native_s1c; session -> gCliLock -> scan, no wait under a lock.
// Kernel-internal manual return; no public selector or pin release.
static bool dp_frame_resumable_locked(Session*s,const n48dp_msg&owner);
// roadmap-4k160 833 (live 832, d1b8-072853: the second return of a boot stopped in the desktop handback, DP frozen). During a
// return the frames are "return held" (state 5) in TWO legitimate scan states: first the DP scan hold is still HELD
// (scanDpPrivateReturnOwned), then, from the handback's scan admission until the producer is resumed, it is RETURNED and
// healthy (scanDpReturnedHealthy; dp_frame_resumable_locked). Until 832 this check knew only the first one and FAULTED the
// producer otherwise, so a STATUS call of the Metal producer that landed in the few milliseconds between the scan admission
// and the resume killed the return (about one return in ten). The hold only moves held -> returned, so "held" is tested first
// and "returned" second; only when NEITHER holds is the owner really lost.
static bool dp_frame_return_held_locked(Session *s) {
    const auto&f=s->dpFrames;
    bool ok=f.state==5u&&f.returnRequested&&!f.busy&&!f.busyTicket&&dp_frame_owner_locked(s)&&
        __atomic_load_n(&s->emitted,__ATOMIC_ACQUIRE)==f.returnDrainSeq&&
        n48dcn::scanDpPrivateReturnOwned(f.info.generation,(uint32_t)f.holdToken);
    if(ok){sysmem_rmb();const auto retired=*seq_slot();ok=retired!=UINT64_MAX&&retired>=f.returnDrainSeq;}
    return ok;
}
static bool dp_frame_return_owned_locked(Session *s) {
    const bool ok=dp_frame_return_held_locked(s)||dp_frame_resumable_locked(s,s->dpPause.m);
    if(!ok){
        N1C_LOG("dp frame return: owner lost (frames state %u busy %u/%llu emitted %llu drain %llu; scan held-owned %u returned-healthy %u)",(unsigned)s->dpFrames.state,
            (unsigned)s->dpFrames.busy,(unsigned long long)s->dpFrames.busyTicket,(unsigned long long)__atomic_load_n(&s->emitted,__ATOMIC_ACQUIRE),
            (unsigned long long)s->dpFrames.returnDrainSeq,(unsigned)n48dcn::scanDpPrivateReturnOwned(s->dpFrames.info.generation,(uint32_t)s->dpFrames.holdToken),
            (unsigned)n48dcn::scanDpReturnedHealthy(s->dpFrames.info.generation,(uint32_t)s->dpFrames.holdToken));
        s->dpFrames.state=4u;dp_pause_retain(s,N48DP_F_GPU_UNKNOWN);
    }
    return ok;
}
IOReturn n1c_dp_frame_return_begin(const N1cRef&ref,const n48dp_msg&owner,uint64_t deadlineNs){
    if(!dp_producer_enabled())return kIOReturnUnsupported;
    Session*s=sess_lock(ref,true);if(!s)return kIOReturnNotReady;
    IOLockLock(gCliLock);IOReturn rc=kIOReturnNotReady;
    do{
        auto&f=s->dpFrames;const auto now=now_ns();
        if(!n48dp_token(&s->dpPause.m,&owner))break;
        if(f.state==5u){if(dp_frame_return_owned_locked(s))rc=kIOReturnSuccess;break;}
        if(f.state!=3u||!deadlineNs||now>=deadlineNs||deadlineNs-now>3000000000ull||
           (f.returnRequested&&deadlineNs!=f.returnDeadlineNs))break;
        if(!dp_frame_active_locked(s))break;
        if(!f.returnRequested){
            // Submit owns this same session lock until emitted is published.
            // Close raw IB admission as well as private Presents, then wait
            // for THIS watermark before an old writable slot is scanned again.
            f.returnDrainSeq=__atomic_load_n(&s->emitted,__ATOMIC_ACQUIRE);
            f.returnRequested=true;f.returnDeadlineNs=deadlineNs;
        }
        // An already-admitted copy keeps its reservation and may finish. New
        // user presents are refused below; no cancellation frees its storage.
        if(f.busy||f.busyTicket){rc=kIOReturnBusy;break;}
        sysmem_rmb();const auto retired=*seq_slot();
        if(retired==UINT64_MAX||f.returnDrainSeq==UINT64_MAX||
           __atomic_load_n(&s->emitted,__ATOMIC_ACQUIRE)!=f.returnDrainSeq){
            f.state=4u;dp_pause_retain(s,N48DP_F_GPU_UNKNOWN);break;
        }
        // 0.0.810 (C2c): the watermark must retire OUTSIDE a recovery window (proven here once; state 5 then keeps it).
        if(retired<f.returnDrainSeq||__atomic_load_n(&gRecovering,__ATOMIC_ACQUIRE)||
           !n48late::seq_genuine(dp_amb_window(),f.returnDrainSeq)){rc=kIOReturnBusy;break;}
        bool pending=false;
        if(n48dcn::scanDpPrivateReturnEnd(f.info.generation,(uint32_t)f.holdToken,&pending)){
            f.state=5u;rc=kIOReturnSuccess;
        }else if(pending)rc=kIOReturnBusy;
        else{f.state=4u;dp_pause_retain(s,N48DP_F_GPU_UNKNOWN);}
    }while(false);
    IOLockUnlock(gCliLock);sess_unlock(s);return rc;
}
bool n1c_dp_frame_return_owned(const N1cRef&ref,const n48dp_msg&owner){
    if(!dp_producer_enabled())return false;
    Session*s=sess_lock(ref,true);if(!s)return false;IOLockLock(gCliLock);
    const bool ok=n48dp_token(&s->dpPause.m,&owner)&&dp_frame_return_owned_locked(s);
    IOLockUnlock(gCliLock);sess_unlock(s);return ok;
}
static bool dp_frame_returned_locked(Session*s){
    const auto&f=s->dpFrames;
    return f.state==6u&&f.returnRequested&&!f.busy&&!f.busyTicket&&
        s->dpPause.m.phase==N48DP_RESUMED&&!s->dpPause.m.fault&&!s->dpPause.retained&&
        !scan_foreign(s)&&!s->dpClosing&&s->dpProvider&&dp_pause_registration_known(s)&&
        !dp_pause_cpu_unknown(s)&&!hung_now()&&!sess_poisoned(s)&&
        !__atomic_load_n(&gRecovering,__ATOMIC_ACQUIRE)&&   // 0.0.810 (C2c): the sticky flag is gone
        n48dcn::scanDpReturnedHealthy(f.info.generation,(uint32_t)f.holdToken);
}
static bool dp_frame_resumable_locked(Session*s,const n48dp_msg&owner){
    auto&f=s->dpFrames;
    bool ok=n48dp_token(&s->dpPause.m,&owner)&&f.state==5u&&f.returnRequested&&!f.busy&&!f.busyTicket&&
        dp_frame_owner_locked(s)&&__atomic_load_n(&s->emitted,__ATOMIC_ACQUIRE)==f.returnDrainSeq&&
        n48dcn::scanDpReturnedHealthy(f.info.generation,(uint32_t)f.holdToken);
    if(ok){sysmem_rmb();const auto retired=*seq_slot();ok=retired!=UINT64_MAX&&retired>=f.returnDrainSeq;}
    return ok;
}
bool n1c_dp_frame_return_ready(const N1cRef&ref,const n48dp_msg&owner){
    if(!dp_producer_enabled())return false;
    Session*s=sess_lock(ref,true);if(!s)return false;IOLockLock(gCliLock);
    const bool ok=dp_frame_resumable_locked(s,owner);
    IOLockUnlock(gCliLock);sess_unlock(s);return ok;
}
// roadmap-4k160 827 (D1b-2): ANOTHER 60 -> 160 round in the same boot. Only from the completed return: the frames are
// "returned" and healthy (the single surface is scanned again, the producer RESUMED, no fault, no recovery), the snapshot was
// the active one, all three buffers exist, nothing was cancelled. Then the finished transaction is FORGOTTEN: dpSnapshot and
// dpFrames go back to empty (hold tokens, tickets, return flags and all) and the three buffers move to the spare list, from
// where the next n1c_dp_snapshot_prepare / n1c_dp_frame_prepare take them. No allocation, no free, no hardware access.
// Anything else: NotReady and nothing changes.
IOReturn n1c_dp_round_rearm(const N1cRef&ref){
    if(!dp_producer_enabled())return kIOReturnUnsupported;
    Session*s=sess_lock(ref,true);if(!s)return kIOReturnNotReady;IOLockLock(gCliLock);
    auto&f=s->dpFrames;auto&q=s->dpSnapshot;
    const bool ok=n48rounds::native_rearm_ok(dp_frame_returned_locked(s),q.state,f.state,f.allocation[0].size!=0,f.allocation[1].size!=0,
        f.allocation[2].size!=0,s->dpAbort.state,s->dpSpare.count,f.busy||f.busyTicket!=0)&&
        !gDpCursorStorage.faulted&&!gDpCursorStorage.uploading;
    if(ok){
        if(gDpCursorStorage.held)gDpCursorStorage.spare=true;   // the next n1c_dp_cursor_prepare re-binds the same storage
        for(unsigned i=0;i<3u;++i)s->dpSpare.a[i]=f.allocation[i];
        s->dpSpare.count=3u;++s->dpSpare.rounds;
        bzero(&f,sizeof f);bzero(&q,sizeof q);
        N1C_LOG("dp round re-arm: session %u forgets its finished 160 Hz transaction; 3 private frame buffers kept for round %u",s->id,s->dpSpare.rounds+1u);
    }
    IOLockUnlock(gCliLock);sess_unlock(s);return ok?kIOReturnSuccess:kIOReturnNotReady;
}
IOReturn n1c_dp_frame_return_resume(const N1cRef&ref,const n48dp_msg&owner){
    if(!dp_producer_enabled())return kIOReturnUnsupported;
    Session*s=sess_lock(ref,true);if(!s)return kIOReturnNotReady;IOLockLock(gCliLock);
    bool ok=dp_frame_resumable_locked(s,owner);
    if(ok){ok=n48dp_gate_resume(&s->dpPause,&owner);if(ok)s->dpFrames.state=6u;}
    IOLockUnlock(gCliLock);sess_unlock(s);return ok?kIOReturnSuccess:kIOReturnNotReady;
}
