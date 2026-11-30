// One explicit root-only request per loaded boot. No startup caller, timer,
// firmware request, register write, mode setter or automatic retry.
namespace n48dcn {
static uint32_t gOwnershipDiagState=0;
static Navi48OwnershipReport gOwnershipDiagReport{};
int ownershipDiagnostic(Navi48Bringup&owner,uint32_t op,uint64_t magic,Navi48OwnershipReport*out){
    if(!out||op>1u||(op==1u?magic!=NAVI48_OWNERSHIP_MAGIC:magic!=0))return 1;
    *out={};out->version=NAVI48_OWNERSHIP_VERSION;out->size=sizeof(*out);
    auto state=__atomic_load_n(&gOwnershipDiagState,__ATOMIC_ACQUIRE);
    if(state==1u)return 2;
    if(state==2u){*out=gOwnershipDiagReport;return 0;}
    if(op==0u)return 0;
    uint32_t idle=0;
    if(!__atomic_compare_exchange_n(&gOwnershipDiagState,&idle,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return 2;
    // The only writer owns this storage until the release publication below.
    auto&r=gOwnershipDiagReport;r={};r.version=NAVI48_OWNERSHIP_VERSION;r.size=sizeof(r);
    r.status=kN48OwnRunning;r.attempted=1;r.budget_us=NAVI48_OWNERSHIP_BUDGET_US;
    const auto started=now_ns()/1000ull;
    {
        DisplayClockReservation lease(owner,&r,started);
        bool ok=lease.acquire();
        amdgpu::DisplayClockCoverage proof{};
        if(ok){
            r.stage=kN48OwnProof;ok=lease.snapshot(proof);
            if(ok){
                r.stage=kN48OwnFinal;ok=lease.hardwareCurrent()&&lease.snapshot(proof);
                if(ok){r.physical_mask=proof.physical;r.display_generation=proof.generation;
                    r.lease_serial=proof.leaseSerial;for(unsigned i=0;i<3;++i)r.pipes[i]=proof.pipes[i];}
            }
        }
        // Preserve the failure stage. No proof remains usable after release.
        const bool released=lease.release();r.released=released?1u:0u;
        if(!released){r.stage=kN48OwnRelease;ok=false;}
        const auto now=now_ns()/1000ull;
        const uint64_t elapsed=now>=started?now-started:UINT64_MAX;
        r.elapsed_us=elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
        if(elapsed>=r.budget_us){r.reason=kN48OwnDeadline;ok=false;}
        r.status=ok?kN48OwnVerified:kN48OwnRefused;
        if(ok)r.stage=kN48OwnComplete;
    }
    __atomic_store_n(&gOwnershipDiagState,2u,__ATOMIC_RELEASE);
    *out=gOwnershipDiagReport;return 0;
}
}
