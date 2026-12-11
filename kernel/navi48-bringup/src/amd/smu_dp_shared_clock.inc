// Included inside namespace amdgpu, after the existing DAL implementations.
// Uses the actual shared mailbox sender. The private trial requires fresh thermal samples plus the actual post-OD
// UCLK receipt and owned DCF policy. No general-purpose setter is exposed.
namespace {
struct SharedClockAdapter {
    DeviceContext *dev = nullptr;
    uint64_t deadline = 0;
    DpSharedClockBinding binding{};
    n48shared::Controller control{};
    static bool basic(void *p, const n48shared::Lease &l) {
        auto &a = *static_cast<SharedClockAdapter *>(p);
        const auto &b = a.binding;
        const uint32_t needFloor = b.plan.floorMhz >= 782u ? 783u :
                                   b.plan.floorMhz >= 750u ? 750u :
                                   (b.plan.roundedDisplay ? 750u : 720u);
        return a.dev && now_us()<a.deadline && l.token == b.lease.token && l.generation == b.lease.generation &&
            l.epoch == b.lease.epoch && l.epoch == gDpMemory.capabilityEpoch &&
            __atomic_load_n(&gDpClockOperation, __ATOMIC_ACQUIRE) == kDpClockWriter &&
            __atomic_load_n(&gDpClockSendingToken, __ATOMIC_ACQUIRE) == l.token &&
            __atomic_load_n(&gDpMemoryOwner, __ATOMIC_ACQUIRE) == l.token &&
            native_gate_ok() && dal_gated_level() == 1 && !gDal.latch.stopped &&
            dp_memory_held(l.token) && dp_clock_tables(l.token) &&
            (!b.plan.floorMhz || b.plan.floorMhz == 720u || dal_dp4k_tier2_armed()) &&
            gDpMemory.disp.mhz[gDpMemory.disp.count-1] >= needFloor &&
            gDpMemory.dpp.mhz[gDpMemory.dpp.count-1] >= needFloor &&
            gDpMemory.u.count && gDpMemory.u.count <= n48dpmem::MaxLevels &&
            gDpMemory.u.mhz[gDpMemory.u.count-1] >= 1258;
    }
    static bool guard(void *p, const n48shared::Lease &l) {
        auto &a=*static_cast<SharedClockAdapter *>(p);
        return basic(p,l) && a.binding.quiescedOwned &&
            a.binding.quiescedOwned(a.binding.ctx,l) && basic(p,l);
    }
    static bool owns(void *p) { auto &a = *static_cast<SharedClockAdapter *>(p); return guard(p,a.binding.lease); }
    static uint64_t now(void *) { return now_us(); }
    static bool readReg(void *p, uint32_t addr, uint32_t *word) {
        auto &a = *static_cast<SharedClockAdapter *>(p);
        if (!owns(p) || !a.dev->rmmio || uint64_t(addr) >= a.dev->rmmioSize/4) return false;
        *word = RREG32(*a.dev, addr); return owns(p);
    }
    static bool writeReg(void *p, uint32_t addr, uint32_t word) {
        auto &a = *static_cast<SharedClockAdapter *>(p);
        const uint64_t first = uint64_t(a.binding.dcnSegment1) + 0x99u;
        if (!owns(p) || !a.dev->rmmio || addr < first || addr >= first + 4 ||
            uint64_t(addr) >= a.dev->rmmioSize/4) return false;
        WREG32(*a.dev, addr, word); return owns(p);
    }
    n48shared::Registers registers() {
        return {this,binding.dcnSegment1,dev->rmmioSize/4,owns,readReg,writeReg};
    }
    static bool snapshot(void *p, n48shared::Snapshot *out) {
        auto &a = *static_cast<SharedClockAdapter *>(p); return a.registers().snapshot(*out);
    }
    static bool dto(void *p,unsigned n,uint32_t old,uint32_t word,uint64_t end,bool *sent) {
        *sent=false; if(now_us()>=end)return false;
        auto &a = *static_cast<SharedClockAdapter *>(p);
        return a.registers().set(n,old,word,sent) && now_us()<end;
    }
    static bool floor(void *p,n48shared::Domain domain,uint32_t mhz,uint64_t end,n48shared::Write *out) {
        auto &a = *static_cast<SharedClockAdapter *>(p); *out={};
        const bool mhzOk = (mhz==600 || mhz==720) || (dal_dp4k_tier2_armed() && (mhz==750 || mhz==782));
        if (!owns(p) || now_us()>=end || !mhzOk) return false;
        const auto clock = static_cast<uint32_t>(domain);
        if(clock!=kClkDispclk && clock!=kClkDppclk)return false;
        SmuSeq sequence; if(!sequence.held || !owns(p))return false;
        SharedClockSendScope sender(a.binding.lease.token);if(!sender.held)return false;
        const auto before=gDpMemory.receipt;
        if(before==UINT64_MAX)return false;
        DalMsg m{};
        const auto rc=dal_send_checked(*a.dev,kMsgSetHardMinByFreq,param_hardmin(clock,mhz),
                                      &m,false,end,a.binding.lease.token);
        out->attempted=m.refuse==0; out->rawReply=m.arg;
        out->ack=rc==kIOReturnSuccess;
        // The IF33 shared command shape is separate from the legacy620 path.
        // The sender separately checks the current thermal and fixed-policy
        // receipts. Completion and owner/traffic checks remain mandatory.
        if(!out->attempted || !out->ack || smu_traffic_serial()!=before+1)return false;
        gDpMemory.receipt=smu_traffic_serial();
        const auto start=now_us();
        if(start>=end || start>UINT64_MAX-1000000)return false;
        const auto limit=end<start+1000000?end:start+1000000;
        for(unsigned n=0;n<1001;++n){
            if(!owns(p) || now_us()>=limit)return false;
            DalMsg status{};
            const auto serial=gDpMemory.receipt;
            if(serial==UINT64_MAX)return false;
            const auto done=dal_send_checked(*a.dev,kMsgReturnHardMinStatus,0,&status,false,
                                             limit,a.binding.lease.token);
            if(done!=kIOReturnSuccess || smu_traffic_serial()!=serial+1)return false;
            gDpMemory.receipt=smu_traffic_serial();
            if(!owns(p) || now_us()>=limit)return false;
            if(status.arg&(1u<<clock)){out->complete=true;return true;}
            IOSleep(1);
        }
        return false;
    }
    static bool measured(void *p,const n48shared::Lease &l,uint64_t end) {
        auto &a=*static_cast<SharedClockAdapter *>(p);
        return a.binding.measured60_165 && a.binding.measured60_165(a.binding.ctx,l,end);
    }
    static void retain(void *p,n48shared::Fault f) {
        auto &a=*static_cast<SharedClockAdapter *>(p);
        if(a.binding.retainFault)a.binding.retainFault(a.binding.ctx,f);
    }
    static bool preparation(void*p,const n48shared::Lease&l,uint64_t end){
        auto&a=*static_cast<SharedClockAdapter*>(p);
        return guard(p,l)&&a.binding.preparation60_165&&
            a.binding.preparation60_165(a.binding.ctx,l,end)&&guard(p,l);
    }
    n48shared::Io io(){return {this,guard,now,snapshot,floor,dto,measured,retain,
        binding.preparation60_165?preparation:nullptr};}
};
static SharedClockAdapter gSharedClock;
static bool dp_shared_thermal_return(uint32_t token) {
    return token && gSharedClock.binding.lease.token==token &&
        (gSharedClock.control.report().state==n48shared::State::Returning||
         gSharedClock.control.report().state==n48shared::State::Cancelling);
}
static bool dp_shared_thermal_return_param(uint32_t token,uint32_t param) {
    const uint32_t mhz=param&65535u;
    const uint32_t retMhz=gSharedClock.control.external_floor()?720u:600u;
    return mhz==retMhz&&dp_shared_thermal_return(token);
}
static bool dp_shared_clock_applies(uint32_t token) {
    return gSharedClock.dev && token && token==gSharedClock.binding.lease.token &&
        gSharedClock.control.report().state==n48shared::State::Held;
}
// This read path is called by dal_dp_clock_held while its reader reservation
// excludes a clock writer. It MUST NOT enter framebuffer/native/cursor guards:
// scan IRQ and native callers can already hold those locks. Only retained DAL
// metadata and bounded clock/DTO registers are observed here.
static bool dp_shared_read_guard(void*) {
    const auto&a=gSharedClock;const auto&l=a.binding.lease;
    const auto operation=__atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE);
    return a.dev && operation && operation!=kDpClockWriter &&
        !__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE) &&
        dp_shared_clock_applies(l.token) && dal_hdmi_owned(l.token) &&
        __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==l.token &&
        l.epoch==gDpMemory.capabilityEpoch && dp_memory_held(l.token) &&
        dp_clock_tables(l.token) && smu_traffic_serial()==gDpMemory.receipt;
}
static bool dp_shared_read(void*,uint32_t address,uint32_t*out) {
    if(!out||!dp_shared_read_guard(nullptr))return false;
    auto&dev=*gSharedClock.dev;
    if(!dev.rmmio||uint64_t(address)>=dev.rmmioSize/4)return false;
    *out=RREG32(dev,address);return *out!=UINT32_MAX&&dp_shared_read_guard(nullptr);
}
static bool dp_shared_clock_verify_held() {
    if(!dp_shared_read_guard(nullptr))return dp_clock_health_fault(n48dpclock::Ownership);
    n48shared::Registers io{nullptr,gSharedClock.binding.dcnSegment1,
                           gSharedClock.dev->rmmioSize/4,dp_shared_read_guard,dp_shared_read,nullptr};
    n48shared::Snapshot snapshot{};
    if(!io.snapshot(snapshot)||!gSharedClock.control.accepts_held_snapshot(snapshot))
        return dp_clock_health_fault(n48dpclock::Readback);
    return dp_shared_read_guard(nullptr);
}
}
static volatile uint32_t gDp4kTier2 = 0;
void dal_dp4k_set_tier2(bool on) { __atomic_store_n(&gDp4kTier2, on ? 1u : 0u, __ATOMIC_RELEASE); }
bool dal_dp4k_tier2_armed() {
    if (__atomic_load_n(&gDp4kTier2, __ATOMIC_ACQUIRE) != 0u) return true;
    uint32_t v=0, safe=0;
    return !PE_parse_boot_argn("-x",&safe,sizeof(safe)) &&
           PE_parse_boot_argn("navi48-dp4k",&v,sizeof(v)) && v==2u;
}
bool dal_dp_shared_clock_prepare(DeviceContext &dev,const DpSharedClockBinding &b,
                                 n48shared::Report *out,uint64_t end) {
    if(!out)return false;
    *out={};
    if(!b.quiescedOwned || !b.measured60_165 ||
       !b.retainFault || !b.lease.token || !b.lease.epoch || !b.lease.generation ||
       !n48shared::valid(b.plan) || now_us()>=end)return false;
    DpClockOperation op(b.lease.token);if(!op.held)return false;
    *out=gSharedClock.control.report();
    if(out->state!=n48shared::State::Fresh)return false;
    // Excludes the legacy120 controller. The public selectors cannot select
    // this candidate, and this candidate cannot borrow their live clock hold.
    if(gDpClock.state!=n48dpclock::Idle || gDpClock.attempted || gDpClock.live)return false;
    const auto start=now_us();
    if(start>=end || start>UINT64_MAX-n48shared::BudgetUs)return false;
    const auto limit=end<start+n48shared::BudgetUs?end:start+n48shared::BudgetUs;
    gSharedClock.dev=&dev;gSharedClock.binding=b;gSharedClock.deadline=limit;
    if(!SharedClockAdapter::owns(&gSharedClock))return false;
    const bool ok=gSharedClock.control.raise(gSharedClock.io(),b.lease,b.plan,limit);
    *out=gSharedClock.control.report();return ok;
}
// roadmap-4k160 827 (D1b-2): re-arm the shared clock controller for another raise in the same boot. Same owner and device as the
// finished transaction; only from Restored (n48shared::Controller::rearm_after_restored). No SMU message, no register write.
bool dal_dp_shared_clock_rearm(DeviceContext &dev,uint32_t token,n48shared::Report *out) {
    if(!out)return false;
    *out={};
    DpClockOperation op(token);if(!op.held)return false;
    *out=gSharedClock.control.report();
    if(&dev!=gSharedClock.dev || token!=gSharedClock.binding.lease.token)return false;
    const bool ok=gSharedClock.control.rearm_after_restored();
    *out=gSharedClock.control.report();return ok;
}
// A READ-ONLY clock / DTO snapshot that needs no clock-writer ownership (0.1.60: the owned reader refused at Restored, so
// nothing was read). Never writes; the DTO segment is the one the first round bound.
static bool s3RawOwned(void *){return true;}
static bool s3RawRead(void *p,uint32_t addr,uint32_t *w){auto &d=*static_cast<DeviceContext *>(p);
    if(!d.rmmio||uint64_t(addr)>=d.rmmioSize/4)return false;*w=RREG32(d,addr);return true;}
static bool s3RawWrite(void *,uint32_t,uint32_t){return false;}
static bool s3RawSnapshotSeg(DeviceContext &dev,uint32_t seg,n48shared::Snapshot *out,n48shared::Registers::Raw *raw){
    if(!seg)return false;
    const n48shared::Registers r{&dev,seg,dev.rmmioSize/4,s3RawOwned,s3RawRead,s3RawWrite};
    if(!r.valid())return false;
    if(raw)(void)r.sample(*raw);
    return r.snapshot(*out);
}
static bool s3RawSnapshot(DeviceContext &dev,n48shared::Snapshot *out,n48shared::Registers::Raw *raw){
    return s3RawSnapshotSeg(dev,gSharedClock.binding.dcnSegment1,out,raw);
}
static void s3SnapText(const n48shared::Snapshot &s,const n48shared::Registers::Raw &w,char *t,size_t cap){
    const auto&c=s.clock;
    snprintf(t,cap,"ok %u dent %u chg %u vco %u disp %u dpp %u did %u/%u dpref %u dtb %u dcf %u known %x enabled %x dto %08x %08x %08x %08x; raw %08x %08x %08x %08x %08x %08x %08x ctrl %08x db %08x",
        (unsigned)c.ok,(unsigned)c.dentAgree,(unsigned)c.chgDone,c.vcoKhz,c.dispKhz,c.dppKhz,c.dispDid,c.dppDid,s.dprefKHz,s.dtbKHz,s.dcfKHz,
        s.knownMask,s.enabledMask,s.dto[0],s.dto[1],s.dto[2],s.dto[3],w.clock[0],w.clock[1],w.clock[2],w.clock[3],w.clock[4],w.clock[5],w.clock[6],w.ctrl,w.db);
}
// (S3 resume) tell the new PMFW start the REST floors of both display clocks. 0.1.63 showed why a round cannot start from a
// cold PMFW: its first DISP floor made PMFW rewrite DPPCLK from its own (never requested) state: DFS1 0x1e -> 0x64 = 125 MHz, the
// desktop turned blue. At boot the UEFI display init had requested both clocks. DISP first (its request keeps DISPCLK where it
// is), then DPP at once (no status poll in between: DPPCLK may sit at PMFW's cold value only for the one message), then both
// completions are polled. Called with NO DP memory owner (after smu_s3_dp_policy_reset, before the memory hold is acquired again).
// 0 = both floors acknowledged and complete.
uint32_t dal_dp_s3_rest_floors(DeviceContext &dev,char *note,size_t cap) {
    if(note&&cap)note[0]=0;
    SmuSeq sequence;
    if(!sequence.held){if(note)snprintf(note,cap,"mailbox lock unavailable");return 1u;}
    if(__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)){if(note)snprintf(note,cap,"a DP memory owner exists");return 2u;}
    const uint32_t before[4]={RREG32(dev,kRegPllReq),RREG32(dev,kRegDfs0),RREG32(dev,kRegDfs1),RREG32(dev,kRegDentist)};
    __atomic_store_n(&gS3RestSending,1u,__ATOMIC_RELEASE);
    DalMsg d{},p{};uint32_t rc=0,done=0,polls=0;
    const auto r1=dal_send_checked(dev,kMsgSetHardMinByFreq,param_hardmin(kClkDispclk,600),&d,false,0);
    const auto r2=r1==kIOReturnSuccess?dal_send_checked(dev,kMsgSetHardMinByFreq,param_hardmin(kClkDppclk,600),&p,false,0):kIOReturnAborted;
    if(r1!=kIOReturnSuccess)rc=3u;else if(r2!=kIOReturnSuccess)rc=4u;
    for(;!rc&&polls<1000u;++polls){
        DalMsg st{};
        if(dal_send_checked(dev,kMsgReturnHardMinStatus,0,&st,false,0)!=kIOReturnSuccess){rc=5u;break;}
        done=st.arg;
        if((done&((1u<<kClkDispclk)|(1u<<kClkDppclk)))==((1u<<kClkDispclk)|(1u<<kClkDppclk)))break;
        IOSleep(1);
    }
    if(!rc&&polls>=1000u)rc=6u;
    __atomic_store_n(&gS3RestSending,0u,__ATOMIC_RELEASE);
    const uint32_t after[4]={RREG32(dev,kRegPllReq),RREG32(dev,kRegDfs0),RREG32(dev,kRegDfs1),RREG32(dev,kRegDentist)};
    if(note)snprintf(note,cap,"rc %u (0 ok, 3 DISP refused/failed, 4 DPP, 5 status, 6 not complete); DISP reply %u resp %x refuse %u, DPP reply %u resp %x refuse %u; status %x after %u poll(s); PLL/DFS0/DFS1/DENTIST %x/%x/%x/%08x -> %x/%x/%x/%08x",
        rc,d.arg,d.resp,d.refuse,p.arg,p.resp,p.refuse,done,polls,before[0],before[1],before[2],before[3],after[0],after[1],after[2],after[3]);
    return rc;
}
// Role swap: the controller's boot rest clocks = what PMFW gave for the rest floors (n48shared::Controller::boot_rebase). No message.
bool dal_dp_shared_clock_boot_rebase(DeviceContext &dev,uint32_t dcnSegment1,char *note,size_t cap) {
    if(note&&cap)note[0]=0;
    n48shared::Snapshot s{};
    // No round has bound the controller yet (binding.dcnSegment1 is 0): the caller's segment, the same read-only accessors.
    const n48shared::Registers r{&dev,dcnSegment1,dev.rmmioSize/4,s3RawOwned,s3RawRead,s3RawWrite};
    const bool rd=dcnSegment1&&r.valid()&&r.snapshot(s);
    const bool ok=rd&&gSharedClock.control.boot_rebase(s);
    if(note)snprintf(note,cap,"read %u rebased %u: disp %u dpp %u (did %u/%u, dentist agree %u) dcf %u",(unsigned)rd,(unsigned)ok,
        s.clock.dispKhz,s.clock.dppKhz,s.clock.dispDid,s.clock.dppDid,(unsigned)s.clock.dentAgree,s.dcfKHz);
    return ok;
}
// Stage 6 (the 4K as the second display beside a foreign main display): the foreign owner's raised floors are the controller's rest clocks
// (n48shared::Controller::boot_rebase_external). No message, no register write.
bool dal_dp_shared_clock_boot_rebase_external(DeviceContext &dev,uint32_t dcnSegment1,char *note,size_t cap) {
    if(note&&cap)note[0]=0;
    n48shared::Snapshot s{};
    const n48shared::Registers r{&dev,dcnSegment1,dev.rmmioSize/4,s3RawOwned,s3RawRead,s3RawWrite};
    const bool rd=dcnSegment1&&r.valid()&&r.snapshot(s);
    const bool ok=rd&&gSharedClock.control.boot_rebase_external(s,dal_dp_dcf750_armed());
    if(note)snprintf(note,cap,"read %u rebased %u: disp %u dpp %u (did %u/%u, dentist agree %u chg %u, vco %u) dcf %u (750 allowed %u) dpref %u dtb %u known %x enabled %x dto %08x %08x %08x %08x",
        (unsigned)rd,(unsigned)ok,s.clock.dispKhz,s.clock.dppKhz,s.clock.dispDid,s.clock.dppDid,(unsigned)s.clock.dentAgree,(unsigned)s.clock.chgDone,s.clock.vcoKhz,
        s.dcfKHz,(unsigned)dal_dp_dcf750_armed(),s.dprefKHz,s.dtbKHz,s.knownMask,s.enabledMask,s.dto[0],s.dto[1],s.dto[2],s.dto[3]);
    return ok;
}
bool dal_dp_shared_clock_external_floor() {return gSharedClock.control.external_floor();}
bool dal_dp_shared_clock_rest_ok(uint32_t khz) {return gSharedClock.control.rest_ok(khz);}
// Re-apply the 720 MHz DISPCLK / DPPCLK external floors after an S3 resume when the boot ran
// beside a foreign display with raised floors. Called right after fixed-policy re-acquisition
// while the fresh thermal receipt is current, before smu_s3_dp_thermal_reset. 0 = both complete.
uint32_t dal_dp_s3_external_floors(DeviceContext &dev,uint32_t token,uint64_t end,char *note,size_t cap) {
    if(note&&cap)note[0]=0;
    if(!token||now_us()>=end){if(note)snprintf(note,cap,"invalid token or deadline");return 1u;}
    DpClockOperation op(token);
    if(!op.held){if(note)snprintf(note,cap,"clock operation busy");return 2u;}
    auto owns=[&]()->bool{
        return now_us()<end&&dal_hdmi_owned(token)&&
            __atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)==kDpClockWriter&&
            __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)==token&&
            __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==token&&
            native_gate_ok()&&dal_gated_level()==1&&!gDal.latch.stopped&&
            dp_memory_held(token)&&dp_clock_tables(token)&&
            gDpMemory.disp.mhz[gDpMemory.disp.count-1]>=720u&&gDpMemory.dpp.mhz[gDpMemory.dpp.count-1]>=720u;
    };
    if(!owns()){if(note)snprintf(note,cap,"owner or clock tables not ready");return 3u;}
    SmuSeq sequence;
    if(!sequence.held||!owns()){if(note)snprintf(note,cap,"mailbox lock unavailable");return 4u;}
    SharedClockSendScope sender(token);
    if(!sender.held){if(note)snprintf(note,cap,"shared clock sender busy");return 5u;}
    const uint32_t before[4]={RREG32(dev,kRegPllReq),RREG32(dev,kRegDfs0),RREG32(dev,kRegDfs1),RREG32(dev,kRegDentist)};
    DalMsg reply[2]{};
    uint32_t rc=0,polls[2]={0,0},done=0;
    const uint32_t clocks[2]={kClkDispclk,kClkDppclk};
    for(unsigned i=0;i<2&&!rc;++i){
        const auto beforeSer=gDpMemory.receipt;
        if(beforeSer==UINT64_MAX||!owns()){rc=6u+i*2u;break;}
        const auto r=dal_send_checked(dev,kMsgSetHardMinByFreq,param_hardmin(clocks[i],720u),&reply[i],false,end,token);
        if(reply[i].refuse!=0||r!=kIOReturnSuccess||smu_traffic_serial()!=beforeSer+1){rc=6u+i*2u;break;}
        gDpMemory.receipt=smu_traffic_serial();
        const auto start=now_us();
        if(start>=end||start>UINT64_MAX-1000000){rc=7u+i*2u;break;}
        const auto limit=end<start+1000000?end:start+1000000;
        bool completed=false;
        for(;polls[i]<1001u;++polls[i]){
            if(!owns()||now_us()>=limit){rc=7u+i*2u;break;}
            DalMsg st{};
            const auto ser=gDpMemory.receipt;
            if(ser==UINT64_MAX){rc=7u+i*2u;break;}
            const auto drc=dal_send_checked(dev,kMsgReturnHardMinStatus,0,&st,false,limit,token);
            if(drc!=kIOReturnSuccess||smu_traffic_serial()!=ser+1){rc=7u+i*2u;break;}
            gDpMemory.receipt=smu_traffic_serial();
            done=st.arg;
            if(done&(1u<<clocks[i])){completed=true;break;}
            IOSleep(1);
        }
        if(!rc&&!completed)rc=7u+i*2u;
    }
    const uint32_t after[4]={RREG32(dev,kRegPllReq),RREG32(dev,kRegDfs0),RREG32(dev,kRegDfs1),RREG32(dev,kRegDentist)};
    if(note)snprintf(note,cap,"rc %u (0 ok, 6/7 DISP, 8/9 DPP); DISP %u resp %x refuse %u (%u polls), DPP %u resp %x refuse %u (%u polls); status %x; PLL/DFS0/DFS1/DENTIST %x/%x/%x/%08x -> %x/%x/%x/%08x",
        rc,reply[0].arg,reply[0].resp,reply[0].refuse,polls[0],reply[1].arg,reply[1].resp,reply[1].refuse,polls[1],done,
        before[0],before[1],before[2],before[3],after[0],after[1],after[2],after[3]);
    return rc;
}
// The last snapshot the controller read (log only).
void dal_dp_shared_clock_last_text(char *t,size_t cap) {
    if(!t||!cap)return;
    uint32_t ok=0;const auto&s=gSharedClock.control.last_read(&ok);const auto&c=s.clock;
    snprintf(t,cap,"last read %u (1 ok 2 failed): disp %u dpp %u did %u/%u dent %u chg %u dentist %08x (cold W %x/%x, cold rule %u) dcf %u dpref %u dtb %u known %x enabled %x dto %08x %08x",
        ok,c.dispKhz,c.dppKhz,c.dispDid,c.dppDid,(unsigned)c.dentAgree,(unsigned)c.chgDone,s.dentist,gSharedClock.control.cold_disp_w(),
        gSharedClock.control.cold_dpp_w(),(unsigned)gSharedClock.control.s3_cold_dentist(),s.dcfKHz,s.dprefKHz,s.dtbKHz,s.knownMask,s.enabledMask,s.dto[0],s.dto[1]);
}
// 0.1.60/61: at the end of an S3 resume: log the snapshot, and rebase the controller on the rest clocks the new PMFW start gave.
// Also supports sleeping before the first round (State::Fresh, gSharedClock.dev == nullptr) when the caller supplies dcnSegment1.
bool dal_dp_shared_clock_s3_rebase(DeviceContext &dev,uint32_t token,char *note,size_t cap,uint32_t dcnSegment1) {
    if(note&&cap)note[0]=0;
    DpClockOperation op(token);
    if(!op.held){if(note)snprintf(note,cap,"clock operation busy");return false;}
    const bool boundOwner=&dev==gSharedClock.dev && token && token==gSharedClock.binding.lease.token;
    const bool freshBoot=!gSharedClock.dev && gSharedClock.control.report().state==n48shared::State::Fresh &&
        dcnSegment1!=0 && (!token || dal_hdmi_owned(token));
    if(!boundOwner && !freshBoot){if(note)snprintf(note,cap,"not the owner (token %u)",token);return false;}
    const uint32_t seg=boundOwner?gSharedClock.binding.dcnSegment1:dcnSegment1;
    n48shared::Snapshot s{};n48shared::Registers::Raw w{};
    const bool rd=s3RawSnapshotSeg(dev,seg,&s,&w);
    const auto rep=gSharedClock.control.report();
    const uint32_t restBeforeD=gSharedClock.control.rest_disp_khz(), restBeforeP=gSharedClock.control.rest_dpp_khz();
    const uint32_t vcnBefore=gSharedClock.control.vcn57_dcf_khz();
    const bool ok=rd&&gSharedClock.control.s3_rebase(s);
    char t[420];s3SnapText(s,w,t,sizeof(t));
    if(note)snprintf(note,cap,"read %u rebased %u cold-dentist %u; state %u first %u; rest before %u/%u; vcn57 dcf %u -> %u; %s",
        (unsigned)rd,(unsigned)ok,(unsigned)gSharedClock.control.s3_cold_dentist(),(unsigned)rep.state,(unsigned)rep.first,restBeforeD,restBeforeP,vcnBefore,gSharedClock.control.vcn57_dcf_khz(),t);
    return ok;
}
// A round's clock admission BEFORE its mark: the first snapshot the raise will take must pass the raise's own rules now.
// 0 = ok; 10 busy; 11 not the owner; 12 unreadable; 1..3 as round_precheck.
uint32_t dal_dp_shared_clock_round_precheck(DeviceContext &dev,uint32_t token,char *note,size_t cap) {
    if(note&&cap)note[0]=0;
    DpClockOperation op(token);
    if(!op.held){if(note)snprintf(note,cap,"clock operation busy");return 10u;}
    if(&dev!=gSharedClock.dev || !token || token!=gSharedClock.binding.lease.token){if(note)snprintf(note,cap,"not the owner (token %u)",token);return 11u;}
    n48shared::Snapshot s{};n48shared::Registers::Raw w{};
    const bool rd=s3RawSnapshot(dev,&s,&w);
    const uint32_t why=rd?gSharedClock.control.round_precheck(s,dal_dp_dcf750_armed()):12u;
    char t[420];s3SnapText(s,w,t,sizeof(t));
    if(note)snprintf(note,cap,"verdict %u (0 ok, 1 DCF record %u, 2 clocks vs rest %u/%u dcf750 %u, 3 mask, 12 unreadable); %s",why,
        gSharedClock.control.vcn57_dcf_khz(),gSharedClock.control.rest_disp_khz(),gSharedClock.control.rest_dpp_khz(),(unsigned)dal_dp_dcf750_armed(),t);
    return why;
}
uint32_t dal_dp_shared_clock_base_khz(unsigned which) {return which?gSharedClock.control.base_dpp_khz():gSharedClock.control.base_disp_khz();}
bool dal_dp_shared_clock_return60(DeviceContext &dev,uint32_t token,n48shared::Report *out,uint64_t end) {
    if(!out)return false;
    *out={};
    DpClockOperation op(token);if(!op.held)return false;
    *out=gSharedClock.control.report();
    if(&dev!=gSharedClock.dev || token!=gSharedClock.binding.lease.token)return false;
    const auto start=now_us();
    if(start>=end || start>UINT64_MAX-n48shared::BudgetUs)return false;
    const auto limit=end<start+n48shared::BudgetUs?end:start+n48shared::BudgetUs;
    gSharedClock.deadline=limit;
    const bool ok=gSharedClock.control.return60(limit);
    *out=gSharedClock.control.report();return ok;
}
bool dal_dp_shared_clock_cancel_prepare(DeviceContext&dev,uint32_t token,n48shared::Report*out,uint64_t end){
    if(!out)return false;*out={};
    DpClockOperation op(token);if(!op.held)return false;
    *out=gSharedClock.control.report();
    if(&dev!=gSharedClock.dev||token!=gSharedClock.binding.lease.token||
       !gSharedClock.binding.preparation60_165)return false;
    const auto start=now_us();if(start>=end||start>UINT64_MAX-n48shared::BudgetUs)return false;
    const auto limit=end<start+n48shared::BudgetUs?end:start+n48shared::BudgetUs;
    gSharedClock.deadline=limit;
    const bool ok=gSharedClock.control.cancelPrepare(limit);
    *out=gSharedClock.control.report();return ok;
}
// roadmap-4k160 880 (route J stage 2a, amd/n48_foreign_clock_pure.h): ONE DISPCLK or DPPCLK hard minimum of 720 MHz when the firmware lit a
// display the 4K engines are not qualified on. The same owner chain and the same sender as SharedClockAdapter::floor (DpClockOperation,
// the HDMI / DAL owner, the DP memory policy, the shared-clock sending scope, the thermal + fixed-policy receipts the sender checks), but
// without the qualified controller: no DTO is written, nothing is returned. Never while the qualified controllers were used in this boot.
bool dal_foreign_clock_floor(DeviceContext &dev,uint32_t token,uint64_t epoch,uint32_t clock,uint64_t end,uint32_t *raw,uint32_t *messages,bool *attempted) {
    if(!raw||!messages||!attempted)return false;
    *raw=0;*messages=0;*attempted=false;
    if((clock!=kClkDispclk&&clock!=kClkDppclk)||!token||!epoch||now_us()>=end)return false;
    if(gSharedClock.binding.lease.token||gSharedClock.control.report().state!=n48shared::State::Fresh)return false;
    if(gDpClock.state!=n48dpclock::Idle||gDpClock.attempted||gDpClock.live)return false;
    DpClockOperation op(token);if(!op.held)return false;
    auto owns=[&]()->bool{
        return now_us()<end&&dal_hdmi_owned(token)&&epoch==gDpMemory.capabilityEpoch&&
            __atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)==kDpClockWriter&&
            __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)==token&&
            __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==token&&
            native_gate_ok()&&dal_gated_level()==1&&!gDal.latch.stopped&&
            dp_memory_held(token)&&dp_clock_tables(token)&&
            gDpMemory.disp.mhz[gDpMemory.disp.count-1]>=720u&&gDpMemory.dpp.mhz[gDpMemory.dpp.count-1]>=720u;
    };
    if(!owns())return false;
    SmuSeq sequence;if(!sequence.held||!owns())return false;
    SharedClockSendScope sender(token);if(!sender.held)return false;
    const auto before=gDpMemory.receipt;
    if(before==UINT64_MAX)return false;
    DalMsg m{};
    const auto rc=dal_send_checked(dev,kMsgSetHardMinByFreq,param_hardmin(clock,720u),&m,false,end,token);
    if(m.refuse==0){*attempted=true;++*messages;}
    *raw=m.arg;
    if(m.refuse!=0||rc!=kIOReturnSuccess||smu_traffic_serial()!=before+1)return false;
    gDpMemory.receipt=smu_traffic_serial();
    const auto start=now_us();
    if(start>=end||start>UINT64_MAX-1000000)return false;
    const auto limit=end<start+1000000?end:start+1000000;
    for(unsigned n=0;n<1001;++n){
        if(!owns()||now_us()>=limit)return false;
        DalMsg status{};
        const auto serial=gDpMemory.receipt;
        if(serial==UINT64_MAX)return false;
        const auto done=dal_send_checked(dev,kMsgReturnHardMinStatus,0,&status,false,limit,token);
        if(status.refuse==0)++*messages;
        if(done!=kIOReturnSuccess||smu_traffic_serial()!=serial+1)return false;
        gDpMemory.receipt=smu_traffic_serial();
        if(!owns()||now_us()>=limit)return false;
        if(status.arg&(1u<<clock))return true;
        IOSleep(1);
    }
    return false;
}
