// Included in navi48_dcn.cpp after the primary/secondary scanout implementations.
// Lock order: CPU topology gate, HDMI/DAL reservation, individual engine locks
// (capture admission only), then NO engine locks while holding SmuSeq/waiting.
namespace n48dcn {
bool displayTopologyWriterEnter(){
    if(gDisplayTopology.enter())return true;
    gDisplayTopology.invalidate();return false;
}
void displayTopologyWriterLeave(){gDisplayTopology.leave();}
bool DisplayClockReservation::diagnosticCurrent()const{
    if(!diagnostic&&!boundedSmu)return true;
    const auto now=now_ns()/1000ull;
    const uint64_t start=boundedSmu?clockStart:diagnosticStart;
    const uint64_t budget=boundedSmu?clockBudget:NAVI48_OWNERSHIP_BUDGET_US;
    if(start>UINT64_MAX-budget||now<start||now-start>=budget){
        if(diagnostic)diagnostic->reason=kN48OwnDeadline;return false;
    }
    return true;
}
bool DisplayClockReservation::context()const{
    if(!diagnosticCurrent())return false;
    if(!serial||!token||thread!=(uintptr_t)current_thread()||!device||
       !owner.displayClockResourcesCurrent(device)||gDcn.owner!=&owner||gDcn.dev!=device||
       (uintptr_t)device->rmmio!=mapping||device->rmmioSize!=mappingBytes||
       __atomic_load_n(&device->smuMetrics.generation,__ATOMIC_ACQUIRE)!=observed.scope.boot||
       !__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE)||
       !gDisplayTopology.current(serial,event)||!hdmiLeaseReady(token))return false;
    n48dm::Record r{};
    if(!n48dm::snapshot(r)||!n48topology::streams(r)||!n48dm::same(r.scope,observed.scope)||
       r.generation!=observed.generation||r.activeMask!=observed.activeMask||
       r.preparedMask!=observed.preparedMask)return false;
    for(unsigned i=0;i<3;++i)if(r.stream[i].owner!=observed.stream[i].owner||
        r.stream[i].pipes!=observed.stream[i].pipes)return false;
    return true;
}
bool DisplayClockReservation::collect(n48topology::Census&out,uint32_t&pipes)const{
    if(diagnostic){++diagnostic->sample;diagnostic->rows=0;
        for(auto&row:diagnostic->values)row={};}
    struct IO {
        const DisplayClockReservation&lease;
        bool guard(){return lease.context();}
        bool read(uint32_t segment,uint32_t offset,uint32_t&value){
            if(!guard()||segment>=DCN41_NUM_SEGS)return false;
            const uint64_t absolute=(uint64_t)gDcn.seg[segment]+offset;
            if(absolute>=gDcn.d.mmio_dwords||absolute*4u+4u>lease.device->rmmioSize)return false;
            auto*report=lease.diagnostic;
            if(report&&(report->reads>=NAVI48_OWNERSHIP_MAX_READS||report->rows>=NAVI48_OWNERSHIP_ROWS)){
                report->reason=kN48OwnReadLimit;return false;
            }
            value=amdgpu::RREG32(*lease.device,(uint32_t)absolute);
            if(report){report->values[report->rows++]={segment,offset,value,UINT32_MAX};++report->reads;}
            return guard();
        }
    }io{*this};
    return n48topology::capture(io,observed,out,pipes);
}
bool DisplayClockReservation::acquire(){
    if(attempted)return false;attempted=true;thread=(uintptr_t)current_thread();
    stage(kN48OwnResources);if(!diagnosticCurrent())return false;
    device=owner.deviceContext();
    if(device){mapping=(uintptr_t)device->rmmio;mappingBytes=device->rmmioSize;}
    // 730's board-qualified pin retains service, PCI provider and BAR maps
    // until reboot, including after cancellation. Merely retaining IOService
    // would not prevent stop() from unmapping BAR5.
    if(!owner.displayClockResourcesCurrent(device)||gDcn.owner!=&owner||gDcn.dev!=device||
       !gDcn.armed)return false;
    stage(kN48OwnNative);
    const bool captured=n48dm::snapshot(observed);
    if(!n48nativeadmission::inspect(captured,observed,(uintptr_t)device,
       __atomic_load_n(&device->smuMetrics.generation,__ATOMIC_ACQUIRE),
       diagnostic?diagnostic->reserved:nullptr))return false;
    if(diagnostic)diagnostic->active_mask=observed.activeMask;
    stage(kN48OwnTopology);
    serial=gDisplayTopology.acquire();if(!serial)return false;event=gDisplayTopology.events();
    stage(kN48OwnHdmi);token=hdmiLeaseReserve();
    if(!token||!hdmiLeaseClose(token)||!hdmiLeaseReady(token)){release();return false;}
    stage(kN48OwnEngines);bool stable=true;
    // One engine lock at a time, no wait/SMU call inside these scopes.
    if(observed.activeMask&1u){
        IOLock*l=gScan.lock;if(!l||((diagnostic||boundedSmu)&&!IOLockTryLock(l)))stable=false;else{
            if(!diagnostic&&!boundedSmu)IOLockLock(l);
            stable=gScan.acquired&&gScan.active&&!gScan.restoring&&!gScan.wantRestore&&
                !gScan.restoreFailed&&!gScan.storm.tripped&&!gDcn.stormTripped&&
                !gDcn.flipPrepared&&!gDcn.flipHeld&&!n48dpscan::blocks_stop(gScan.dpHold)&&
                gScan.gen==observed.stream[0].owner;
            IOLockUnlock(l);
        }
    }
    for(unsigned i=1;i<3&&stable;++i)if(observed.activeMask&(1u<<i)){
        IOLock*l=gSXLock[i];if(!l||((diagnostic||boundedSmu)&&!IOLockTryLock(l))){stable=false;break;}
        if(!diagnostic&&!boundedSmu)IOLockLock(l);const auto&x=gSX[i];
        stable=x.acquired&&!x.restoring&&!x.wantRestore&&!x.restoreFailed&&x.gen==observed.stream[i].owner;
        IOLockUnlock(l);
    }
    n48topology::Census second{};uint32_t other=0;
    if(!stable||!context()){release();return false;}
    stage(kN48OwnFirst);if(!collect(census,physical)){release();return false;}
    stage(kN48OwnSecond);if(!collect(second,other)){release();return false;}
    stage(kN48OwnEqual);
    if(physical!=other||!n48topology::same(census,second)||!context()){release();return false;}
    valid=true;return true;
}
bool DisplayClockReservation::snapshot(amdgpu::DisplayClockCoverage&out)const{
    out={};if(!valid||!context())return false;
    out.scope=observed.scope;out.mapping=mapping;out.mappingBytes=mappingBytes;
    out.generation=observed.generation;out.leaseSerial=serial;out.owner=token;out.physical=physical;
    out.deadlineUs=boundedSmu?clockStart+clockBudget:0;
    for(unsigned i=0;i<3;++i)out.pipes[i]=(observed.activeMask&(1u<<i))?observed.stream[i].pipes:0;
    out.allPhysical=true;return context();
}
bool DisplayClockReservation::hardwareCurrent()const{
    if(!valid||!context())return false;
    n48topology::Census current{};uint32_t pipes=0;
    return collect(current,pipes)&&pipes==physical&&n48topology::same(census,current)&&context();
}
bool DisplayClockReservation::refresh(amdgpu::DeviceContext&dev,n48refresh::Capture*out,n48refresh::Report*report,n48refresh::Observation*observation){
    if(out)out->reset();if(report)*report={};if(observation)observation->reset();
    if(diagnostic||refreshing||&dev!=device||!valid||!context()||!hardwareCurrent())return false;
    if(boundedSmu){
        if(!observation||clockStart>UINT64_MAX-NAVI48_OWNED_CLOCK_BUDGET_US)return false;
        clockBudget=NAVI48_OWNED_CLOCK_BUDGET_US;
    }
    refreshing=true;const bool ok=amdgpu::dal_display_clock_refresh(dev,token,*this,out,report,observation);
    refreshing=false;return ok;
}
bool DisplayClockReservation::release(){
    if(refreshing||(serial&&thread!=(uintptr_t)current_thread()))return false;
    valid=false;
    // Only CPU reservations are released. The SMU failure quarantine and old
    // boot epoch remain invalid. No mailbox or display register is written.
    if(token&&!hdmiLeaseCancel(token))return false;
    token=0;
    if(serial&&!gDisplayTopology.release(serial))return false;
    serial=0;return true;
}
}
