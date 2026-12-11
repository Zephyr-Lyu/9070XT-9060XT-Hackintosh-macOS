// Manual-only observation. These results are diagnostic bytes, never policy
// authority. The fresh reservation is destroyed before the caller receives them.
namespace n48dcn {
static uint32_t gOwnedClockState=0;
static Navi48OwnedClockReport gOwnedClockReport{};
static n48refresh::Observation gOwnedClockObservation{};
static amdgpu::DisplayClockCoverage gOwnedClockProof{};
static n48refresh::Capture gOwnedClockReceipt{};
static n48refresh::Report gOwnedClockRefreshReport{};
int ownedClockDiagnostic(Navi48Bringup&owner,uint32_t op,uint64_t magic,Navi48OwnedClockReport*out){
    if(!out||op>1u||(op==1u?magic!=NAVI48_OWNED_CLOCK_MAGIC:magic!=0))return 1;
    *out={};out->version=NAVI48_OWNED_CLOCK_VERSION;out->size=sizeof(*out);
    auto state=__atomic_load_n(&gOwnedClockState,__ATOMIC_ACQUIRE);
    if(state==1u)return 2;
    if(state==2u){*out=gOwnedClockReport;return 0;}
    if(op==0u)return 0;
    uint32_t idle=0;
    if(!__atomic_compare_exchange_n(&gOwnedClockState,&idle,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return 2;
    auto&r=gOwnedClockReport;auto&observed=gOwnedClockObservation;
    auto&proof=gOwnedClockProof;auto&receipt=gOwnedClockReceipt;auto&report=gOwnedClockRefreshReport;
    r={};observed.reset();proof={};receipt.reset();report={};r.version=NAVI48_OWNED_CLOCK_VERSION;r.size=sizeof(r);
    r.status=kN48ClockRunning;r.attempted=1;r.budget_us=NAVI48_OWNED_CLOCK_BUDGET_US;
    const auto started=now_ns()/1000ull;
    {
        DisplayClockReservation lease(owner,SmuObservationAdmission{},started);
        r.stage=kN48ClockLease;bool ok=lease.acquire();
        if(ok){
            r.stage=kN48ClockProof;ok=lease.snapshot(proof);
            if(ok){
                r.physical_mask=proof.physical;r.display_generation=proof.generation;r.lease_serial=proof.leaseSerial;
                for(unsigned i=0;i<3;++i){r.pipes[i]=proof.pipes[i];if(proof.pipes[i])r.active_mask|=1u<<i;}
                r.stage=kN48ClockRefresh;
                auto*dev=owner.deviceContext();
                ok=dev&&lease.refresh(*dev,&receipt,&report,&observed)&&observed.copied;
            }
        }
        r.phase=(uint32_t)report.phase;r.failed_phase=(uint32_t)report.failedAt;r.fault=(uint32_t)report.fault;
        r.messages=report.messages;r.queries=report.queries;r.response=report.response;
        r.last_clock=report.clock;r.last_index=report.index;
        r.notification_sent=report.notificationSent;r.notification_ack=report.notificationAck;
        r.tables_complete=ok&&observed.copied;
        r.epoch_before=observed.epochBefore;r.epoch_after=observed.epochAfter;
        r.serial_before=observed.serialBefore;r.serial_after=observed.serialAfter;
        r.firmware=observed.tables.firmware;r.interface_version=observed.tables.driverIf;
        r.features_lo=observed.tables.featuresLo;r.features_hi=observed.tables.featuresHi;r.captured_us=observed.tables.capturedUs;
        for(unsigned i=0;i<NAVI48_OWNED_CLOCK_MAX_MESSAGES;++i)r.trace[i]=observed.trace[i];
        const n48dpmem::Table*rows[]={&observed.tables.u,&observed.tables.f,&observed.tables.dcf,
            &observed.tables.disp,&observed.tables.dpp,&observed.tables.soc};
        for(unsigned i=0;i<6;++i){r.tables[i].clock=n48dpmreader::Clocks[i];
            r.tables[i].descriptor=rows[i]->descriptor;r.tables[i].count=rows[i]->count;
            for(unsigned j=0;j<16;++j)r.tables[i].mhz[j]=rows[i]->mhz[j];}
        r.quarantined=observed.quarantined||amdgpu::smu_query_probe_owned()||amdgpu::smu_early_dal_blocked();
        const bool released=lease.release();r.released=released;
        if(!released){r.stage=kN48ClockRelease;ok=false;}
        const auto now=now_ns()/1000ull;const uint64_t elapsed=now>=started?now-started:UINT64_MAX;
        r.elapsed_us=elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
        if(elapsed>=NAVI48_OWNED_CLOCK_BUDGET_US)ok=false;
        if(!ok)r.tables_complete=0;
        r.status=ok?kN48ClockCaptured:(r.messages?kN48ClockFailed:kN48ClockRefused);
        if(ok)r.stage=kN48ClockComplete;
    }
    __atomic_store_n(&gOwnedClockState,2u,__ATOMIC_RELEASE);
    *out=gOwnedClockReport;return 0;
}
}
