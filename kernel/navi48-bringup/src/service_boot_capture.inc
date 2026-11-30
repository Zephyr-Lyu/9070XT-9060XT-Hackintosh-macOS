#include "amd/smu_live_telemetry_api.h"
#include "amd/smu_post_engine.h"
#include "amd/smu_dp_thermal_api.h"
#include "amd/smu_board_reference.h"
static Navi48PostEngineReport gPostEngineReport;

void Navi48Bringup::capturePostEngineTelemetry() {
    uint32_t option=0,live=0;
    if(!PE_parse_boot_argn("navi48-post-engine-metrics",&option,sizeof(option)) || option!=1)return;
    if(gPostEngineReport.version)return; // at most once, including refused admission
    n48post::init(gPostEngineReport);
    gPostEngineReport.state=N48PostStopped;gPostEngineReport.reason=N48PostOwner;
    const auto thread=reinterpret_cast<uintptr_t>(current_thread());
    const n48captureboot::ReadTicket ticket(clockCaptureGate,&dev,thread);
    const auto *pre=amdgpu::smu_board_boot_series_record();
    if(PE_parse_boot_argn("navi48-live-metrics",&live,sizeof(live)) && live==1 &&
       !isInactive() && pciDevice && getProvider()==pciDevice && rmmioMap && bar0Map &&
       dev.rmmio==rmmio && dev.rmmioSize==rmmioSize && dev.bar0==bar0 && dev.bar0Size==bar0Size &&
       bar0WriteCombined() && gBringup.dev==&dev && gBringup.lastResult==kIOReturnSuccess &&
       gBringup.reached==amdgpu::BringupStage::ComputeDispatch && ticket.current(&dev,thread) &&
       pre && n48boardref::diagnostic_reference(*pre)) {
        struct IO {
            amdgpu::DeviceContext&dev;const n48captureboot::ReadTicket&ticket;
            uint64_t now(){return clock_now_us();}
            static uint64_t clock_now_us(){
                uint64_t t=0,ns=0;clock_get_uptime(&t);absolutetime_to_nanoseconds(t,&ns);return ns/1000;
            }
            bool current(){return ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread()));}
            void observe(Navi48MailboxObservation&r){amdgpu::smu_observe_mailboxes(dev,ticket,r);}
            void sample(Navi48LiveTelemetry&r){amdgpu::smu_live_telemetry(dev,ticket,r);}
            bool pauseUntil(uint64_t target,uint64_t end){
                uint64_t last=now();if(target>=end || target<last || target-last>1100000)return false;
                for(unsigned i=0;i<1102;++i){
                    const auto t=now();if(t<last || t>=end || !current())return false;last=t;
                    if(t>=target)return true;IOSleep(1);
                }return false;
            }
        } io{dev,ticket};
        gPostEngineReport.state=N48PostAbsent;
        n48post::run(io,gPostEngineReport,pre->values[3].counter);
        amdgpu::smu_dp_thermal_boot_record(gPostEngineReport);   // E8: ignored unless Complete
    }
    const bool exported=setProperty("Navi48,PostEngineRecord",&gPostEngineReport,sizeof(gPostEngineReport));
    setProperty("Navi48,PostEngineStatus",!exported ? "export-failed" :
        gPostEngineReport.state==N48PostComplete ? "two-boot-observations" : "stopped-see-record");
    setProperty("Navi48,PostEngineMeasurementsLive",false);
    setProperty("Navi48,PostEngineThermalReady",false);
}

// Runtime sampling can use only resources retained by this startup gate.
void Navi48Bringup::sampleLiveTelemetry(Navi48LiveTelemetry &out) {
    out={};out.version=NAVI48_LIVE_TELEMETRY_VERSION;out.bytes=sizeof(out);
    out.reference_layout_only=1;
    uint32_t option=0;
    if(!PE_parse_boot_argn("navi48-live-metrics",&option,sizeof(option)) || option!=1){
        out.status=N48LiveDisabled;return;
    }
    out.status=N48LiveNotReady;out.reason=N48LiveOwner;
    if(isInactive() || !pciDevice || getProvider()!=pciDevice || !rmmioMap || !bar0Map ||
       dev.rmmio!=rmmio || dev.rmmioSize!=rmmioSize || dev.bar0!=bar0 || dev.bar0Size!=bar0Size ||
       !bar0WriteCombined() ||
       gBringup.dev!=&dev || gBringup.lastResult!=kIOReturnSuccess ||
       gBringup.reached!=amdgpu::BringupStage::ComputeDispatch)return;
    const n48captureboot::ReadTicket ticket(clockCaptureGate,&dev);
    if(!ticket.current(&dev))return;
    amdgpu::smu_live_telemetry(dev,ticket,out);
}

// Private startup operations, before public clients/accelerator hooks.
// Registry metadata binds this diagnostic to the recorded PowerColor board;
// it does not establish electrical or thermal qualification.
static bool clockCaptureRegistryU32(IORegistryEntry *entry,const char *key,uint32_t &out) {
    auto *data=OSDynamicCast(OSData,entry->getProperty(key));
    if (!data || data->getLength()!=4 || !data->getBytesNoCopy())return false;
    const auto *p=static_cast<const uint8_t*>(data->getBytesNoCopy());
    out=uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
    return true;
}
IOReturn Navi48Bringup::clockCapturePowerNotice(void *target,void *,UInt32 message,
        IOService *,void *argument,vm_size_t size) {
    auto *self=static_cast<Navi48Bringup*>(target);
    if (message==kIOMessageSystemCapabilityChange && argument &&
        size>=sizeof(IOPMSystemCapabilityChangeParameters)) {
        auto *p=static_cast<IOPMSystemCapabilityChangeParameters*>(argument);
        const uint32_t known=kIOPMSystemCapabilityCPU|kIOPMSystemCapabilityGraphics|
            kIOPMSystemCapabilityAudio|kIOPMSystemCapabilityNetwork;
        p->maxWaitForReply=0;
        if (n48dpmem::capability_notice_ignorable(p->changeFlags,p->fromCapabilities,p->toCapabilities,
                kIOPMSystemCapabilityCPU,kIOPMSystemCapabilityGraphics,known))return kIOReturnSuccess;
    }
    switch(message) {
    case kIOMessageCanSystemSleep:case kIOMessageSystemWillSleep:case kIOMessageSystemWillNotSleep:
    case kIOMessageSystemWillPowerOn:case kIOMessageSystemHasPoweredOn:
    case kIOMessageSystemWillPowerOff:case kIOMessageSystemWillRestart:
    case kIOMessageSystemPagingOff:case kIOMessageSystemCapabilityChange:
        self->clockCaptureGate.cancel();break;
    default:return kIOReturnSuccess;
    }
    if (message!=kIOMessageSystemCapabilityChange && argument && size>=sizeof(IOPowerStateChangeNotification))
        static_cast<IOPowerStateChangeNotification*>(argument)->returnValue=0;
    return kIOReturnSuccess;
}
void Navi48Bringup::captureBootClocks() {
    uint32_t option=0;
    if (!PE_parse_boot_argn("navi48-clock-capture",&option,sizeof(option)) || option!=1)return;
    setProperty("Navi48,ClockCaptureStatus","preflight");
    if (!dev.smuOnline || gBringup.lastResult!=kIOReturnSuccess ||
        gBringup.reached<amdgpu::BringupStage::SMUInit || !pinBootSmuResources(false)) {
        setProperty("Navi48,ClockCaptureStatus","refused-before-mailbox");return;
    }
    const auto thread=reinterpret_cast<uintptr_t>(current_thread());
    n48captureboot::Ticket ticket(clockCaptureGate,&dev,thread);
    const bool attempted=amdgpu::smu_capture_at_boot(dev,ticket);
    n48capture::Report report{};
    if (!attempted || !amdgpu::smu_copy_boot_capture(&report)) {
        setProperty("Navi48,ClockCaptureStatus","refused-or-already-attempted");return;
    }
    if (report.mailboxUncertain)clockCaptureGate.quarantine();
    const bool exported=setProperty("Navi48,ClockCaptureRecord",&report,sizeof(report));
    // Historical request receipt, not a measured current memory frequency.
    setProperty("Navi48,ClockCaptureBootUclkFloorRequestMHz",
        static_cast<uint64_t>(amdgpu::smu_boot_uclk_floor_mhz()),32);
    setProperty("Navi48,ClockCaptureStatus",!exported ? "capture-export-failed" :
        report.status==n48capture::Status::Complete ? "captured-capabilities-only" : "capture-incomplete");
}

bool Navi48Bringup::pinBootSmuResources(bool requireBar0) {
    n48captureboot::Board board{};
    if (!pciDevice || getProvider()!=pciDevice || isInactive() || !rmmioMap ||
        dev.rmmio!=rmmio || dev.rmmioSize!=rmmioSize ||
        !IOService::getPMRootDomain() || (requireBar0 && (!bar0Map || !dev.bar0 || !bar0WriteCombined())) ||
        !clockCaptureRegistryU32(pciDevice,"vendor-id",board.vendor) ||
        !clockCaptureRegistryU32(pciDevice,"device-id",board.device) ||
        !clockCaptureRegistryU32(pciDevice,"revision-id",board.revision) ||
        !clockCaptureRegistryU32(pciDevice,"subsystem-vendor-id",board.subvendor) ||
        !clockCaptureRegistryU32(pciDevice,"subsystem-id",board.subdevice) || !board.valid()) {
        return false;
    }
    const auto thread=reinterpret_cast<uintptr_t>(current_thread());
    if (clockCaptureGate.current(thread,&dev)) return true;
    if (!clockCaptureGate.pin(thread,&dev,board)) {
        return false;
    }
    // Diagnostic lifetime intentionally lasts until reboot, including on error.
    // Gate pin and teardown closure race through one atomic phase transition.
    // No forced removal/unplug safety is claimed. Never release these mappings
    // after a pending request merely because a timeout returned to the caller.
    retain();pciDevice->retain();rmmioMap->retain();if (bar0Map) bar0Map->retain();
    clockCapturePowerNotifier=registerPrioritySleepWakeInterest(clockCapturePowerNotice,this,nullptr);
    if (!clockCapturePowerNotifier) {
        clockCaptureGate.cancel();return false;
    }
    return true;
}

bool Navi48Bringup::prepareBootSmuCompatibility() {
    uint32_t option=0;
    const bool asked=PE_parse_boot_argn("navi48-smu-704-compat",&option,sizeof(option)) && option==1;
    // 979 / 981 (rc4i..rc4k, re-created from the binary): an unproven card whose tester step reaches the SMU (navi48-n44 >= 9) runs the
    // same private boot sequence without the boot-arg; smu_704_setup then takes its own identity (Navi 44: PMFW 0x664700).
    const bool tester=!amdgpu::card().proven && gUnprovenStageCap>=9u && gUnprovenStageCap!=~0u;
    if (!asked && !tester) return false;
    const bool ready=pinBootSmuResources(true);
    if (tester) N48LOG("smu: %s tester step %u: SMU boot sequence %s",amdgpu::card().chip,gUnprovenStageCap,
                       ready ? "armed" : "refused before the mailbox (resources / board identity)");
    // 0.1.89: a refusal on a proven card was silent (the XFX report of 1 Dec 2026 showed only the later SMUInit failure)
    else if (!ready) N48LOG("smu: %s: SMU boot sequence refused before the mailbox (resources / board identity): SMUInit will stop the ladder",amdgpu::card().chip);
    setProperty("Navi48,SMU704Compatibility",ready ? "private-start-armed" : "refused-before-mailbox");
    return ready;
}
