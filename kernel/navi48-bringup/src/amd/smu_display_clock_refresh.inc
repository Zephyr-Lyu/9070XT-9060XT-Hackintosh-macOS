// Included after smu_early_uclk.inc inside namespace amdgpu. Selector28 is the
// explicit owned diagnostic caller; boot, WindowServer and scanout do not call it.
static uint32_t gDisplayClockRefreshAttempted;
struct DisplayClockParts {
    const DeviceContext&dev;uint32_t token;const DisplayClockLease&lease;
    bool view(n48refresh::View&out)const{
        out={};DisplayClockCoverage coverage{};n48dm::Record record{};
        if(!lease.snapshot(coverage)||!n48dm::snapshot(record)||record.lost||
           record.life!=n48dm::Life::Online||
           !n48dm::same(record.scope,coverage.scope)||record.scope.device!=(uintptr_t)&dev||
           record.scope.boot!=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)||
           coverage.mapping!=(uintptr_t)dev.rmmio||coverage.mappingBytes!=dev.rmmioSize||
           coverage.generation!=record.generation||coverage.owner!=token)return false;
        out.scope=record.scope;out.mapping=coverage.mapping;out.mappingBytes=coverage.mappingBytes;
        out.generation=record.generation;out.epoch=__atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE);
        if(record.epoch!=out.epoch)return false;
        out.owner=token;out.leaseSerial=coverage.leaseSerial;out.deadlineUs=coverage.deadlineUs;
        out.active=record.activeMask;out.prepared=record.preparedMask;out.physical=coverage.physical;
        for(unsigned i=0;i<3;++i){
            out.pipes[i]=(record.activeMask&(1u<<i))?record.stream[i].pipes:0u;
            if(out.pipes[i]!=coverage.pipes[i])return false;
        }
        out.completeCoverage=coverage.allPhysical;
        out.exclusive=dal_display_clock_owned(token)&&
            __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)==current_thread();
        out.online=dev.smuOnline;
        out.quarantined=smu_query_probe_owned()||smu_early_dal_blocked()||
            __atomic_load_n(&gBootDpmPowerChanged,__ATOMIC_ACQUIRE)||
            __atomic_load_n(&gPpsmcEarlyPending,__ATOMIC_ACQUIRE);
        // Admission requires the real prior boot capability/floor receipts.
        // They remain invalid after NumOfDisplays; fresh tables never retag them.
        n48dpmem::BootFloor floor{};
        out.qualified=record.phase==n48dm::Phase::ObservedReady&&gBootDpmPowerNotifier&&
            smu_boot_dpm_current(dev,out.epoch)&&smu_boot_uclk_receipt(dev,&floor)&&
            floor.epoch==out.epoch&&floor.generation==out.scope.boot&&
            record.floorSerial==floor.serial&&record.qualificationSerial==smu_traffic_serial();
        out.notification=record.notificationSeen;out.ack=record.notificationAck;
        return true;
    }
    uint64_t serial()const{return smu_traffic_serial();}
    bool hardware_current()const{return lease.hardwareCurrent();}
    uint64_t now()const{return probe_now_us();}
    uint32_t read(uint32_t reg)const{return RREG32(dev,reg);}
    void write(uint32_t reg,uint32_t value){WREG32(dev,reg,value);}
    void note_traffic(){smu_note_traffic();}
    void sleep_ms(){IOSleep(1);}
    void retain_failure(){
        __atomic_store_n(&gClockCaptureBlocked,1u,__ATOMIC_RELEASE);
        smu_boot_dpm_invalidate();
    }
    bool begin_notification(const n48refresh::View&expected,uint32_t count){
        n48refresh::View current{};
        if(!view(current)||!n48refresh::same(expected,current)||!current.qualified)return false;
        smu_boot_dpm_before_dal(0x0eu,count);
        return true; // the next common guard verifies exact new epoch/record
    }
    bool acknowledge(const n48refresh::View&expected){
        return n48dm::observe_acknowledge(expected.scope,expected.generation,expected.epoch);
    }
    bool publish(const n48refresh::View&expected,uint64_t serial){
        n48dm::observe_tables(expected.scope,expected.epoch,serial);
        n48dm::Record r{};
        return n48dm::snapshot(r)&&!r.lost&&n48dm::same(r.scope,expected.scope)&&
            r.generation==expected.generation&&r.epoch==expected.epoch&&
            r.tableEpoch==expected.epoch&&r.tableSerial==serial&&r.notificationAck&&
            r.phase==n48dm::Phase::NeedFloor&&!r.floorEpoch&&!r.floorSerial;
    }
};
bool smu_display_clock_refresh_locked(const DeviceContext&dev,uint32_t token,
    const DisplayClockLease&lease,n48refresh::Capture*out,n48refresh::Report*report,n48refresh::Observation*observation){
    if(out)out->reset();if(report)*report={};
    // No generic sender/allowlist escape hatch: this entry requires the exact
    // DAL operation owner, resolved Navi48 mailbox layout and shared lock.
    if(!out||!report||!dal_display_clock_owned(token)||
       __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread()||
       !dev.ip.isResolved(IPBlock::MP1,1)||
       SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_66)!=n48dal::kPpsmcMsg||
       SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_82)!=n48dal::kPpsmcArg||
       SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_90)!=n48dal::kPpsmcResp)return false;
    DisplayClockParts parts{dev,token,lease};n48refresh::View initial{};
    if(!parts.view(initial)||!n48refresh::usable(initial)||!initial.qualified)return false;
    uint32_t none=0;
    if(!__atomic_compare_exchange_n(&gDisplayClockRefreshAttempted,&none,1u,false,
                                   __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
    if(observation){observation->epochBefore=initial.epoch;observation->serialBefore=parts.serial();}
    // Single-flight guarded by gDisplayClockRefreshAttempted CAS above; keep large structs off the kernel stack.
    static n48refresh::Transition<DisplayClockParts> gDisplayClockTransition{};
    static n48dpmem::BootTables gDisplayClockTablesCopy{};
    gDisplayClockTransition.reset(parts,observation);
    bool ok=gDisplayClockTransition.run();*report=gDisplayClockTransition.report();
    // Export a non-authoritative diagnostic copy only while the SAME display
    // lease, DAL operation and shared SMU lock still own the receipt.
    if(ok&&observation){
        n48refresh::View current{};memset(&gDisplayClockTablesCopy,0,sizeof(gDisplayClockTablesCopy));
        ok=lease.hardwareCurrent()&&parts.view(current)&&
           gDisplayClockTransition.receipt().copy(current,parts.serial(),gDisplayClockTablesCopy);
        if(ok){observation->tables=gDisplayClockTablesCopy;observation->copied=true;}
        else{report->failedAt=report->phase;report->phase=n48refresh::Phase::Failed;
            report->fault=n48refresh::Fault::Context;report->published=false;parts.retain_failure();}
    }
    if(observation){observation->epochAfter=__atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE);
        observation->serialAfter=parts.serial();observation->quarantined=smu_query_probe_owned()||smu_early_dal_blocked();}
    if(ok)*out=gDisplayClockTransition.receipt();return ok;
}
