// Fixed, read-only snapshots, separate from a firmware transaction. These
// remain possible after a live-query timeout, but not after power cancellation,
// publication of a startup ticket, teardown, or lost mappings. No retry/ACK.
void smu_observe_mailboxes(const DeviceContext&dev,const n48captureboot::ReadTicket&ticket,
                          Navi48MailboxObservation&out) {
    out={};out.state=N48MailboxRefused;
    const auto thread=reinterpret_cast<uintptr_t>(current_thread());
    if(!ticket.current(&dev,thread))return;
    struct TrySequence {bool held=smu_lock_try_enter();~TrySequence(){if(held)smu_lock_exit();}} lock;
    if(!lock.held){out.state=N48MailboxBusy;return;}
    // mp_14_0_2_offset.h is the upstream dGPU table used for SMU14.0.3:
    // IH_CREDIT=0x140, IH_SW_INT=0x141, IH_SW_INT_CTRL=0x142, BASE_IDX1.
    // This exact board's discovered MP1 segment1 is0x16200. Do not guess a
    // different ASIC's register location or use an indirect SMN write.
    if(!dev.rmmio || !dev.ip.isVersion(IPBlock::MP1,14,0,3) ||
       dev.ip.getBase(IPBlock::MP1,1)!=0x16200u ||
       !dev.ip.isVersion(IPBlock::GC,12,0,1))return;
    constexpr uint32_t regs[]={0x16282,0x16292,0x1629a,0x1628a,0x16273,0x16274,
                               0x16340,0x16341,0x16342};
    for(auto reg:regs)if(uint64_t(reg)*4+4>dev.rmmioSize)return;
    out.started_us=probe_now_us();uint64_t last=out.started_us;
    if(last>UINT64_MAX-10000)return;
    const auto end=last+10000;out.serial=smu_traffic_serial();out.state=N48MailboxPartial;
    auto guard=[&](){
        const auto now=probe_now_us();
        if(now<last || now>=end || !ticket.current(&dev,thread) ||
           __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread() || !gSmuDepth ||
           smu_traffic_serial()!=out.serial)return false;
        last=now;return true;
    };
    for(unsigned pass=0;pass<2;++pass)for(unsigned i=0;i<9;++i){
        if(!guard()){out.completed_us=probe_now_us();return;}
        const auto value=RREG32(dev,regs[i]);
        if(!pass){out.first[i]=value;out.valid_first|=1u<<i;}
        else {out.second[i]=value;out.valid_second|=1u<<i;}
    }
    out.completed_us=probe_now_us();
    if(!guard())return;
    for(unsigned i=0;i<9;++i)if(out.first[i]==out.second[i])out.stable_mask|=1u<<i;
    out.state=N48MailboxComplete;
}
