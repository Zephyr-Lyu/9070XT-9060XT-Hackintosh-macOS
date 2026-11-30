// Included inside amdgpu, after owner_cas. Retained across the entire bracket.
static uint32_t gVcnrtDalHeld;
bool vcnrtOwnerAcquire() {
// VCN45-BEGIN
 if (!n48psp::allowOuter(n48psp::Outer::Dal)) return false;
// VCN45-END
 if(!n48vcnrt::enabled()||smu_dp_policy_owned()||smu_query_probe_owned()||gDal.latch.stopped||
    !owner_cas(kOwnerIdle,kOwnerDal))return false;
 __atomic_store_n(&gVcnrtDalHeld,1u,__ATOMIC_RELEASE);
 // SC pairing with the mode-trial busy claim and its dal_busy() read.
 if(n48dcn::modeTrialBusy()){vcnrtOwnerRelease();return false;}
 return true;
}
bool vcnrtOwnerHeld() {
// VCN50-BEGIN
 if(n48vcn50::window())return vcn50OwnerHeld();
// VCN50-END
 return __atomic_load_n(&gVcnrtDalHeld,__ATOMIC_ACQUIRE)&&
        __atomic_load_n(&gDalOwner,__ATOMIC_SEQ_CST)==kOwnerDal;
}
void vcnrtOwnerRelease() {
 if(!__atomic_exchange_n(&gVcnrtDalHeld,0u,__ATOMIC_ACQ_REL))return;
 (void)owner_cas(kOwnerDal,kOwnerIdle);
}
