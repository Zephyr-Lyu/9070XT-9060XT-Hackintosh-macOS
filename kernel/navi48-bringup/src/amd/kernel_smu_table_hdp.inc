// TABLE5 CPU-write handoff. Included inside amdgpu after the SMU owner helpers.
// This flush completes host writes (including the diagnostic poison); it is
// NOT an HDP read-cache invalidation or proof of fresh firmware measurements.
// Linux smu_cmn_update_table_read_arg flushes host table writes. HDP7 has no
// invalidate_hdp callback. RX4Darwin readSensorsEx also flushes its poison.
// Use the exact remap already established by our NBIF6.3.1 initialization,
// as the working OD upload does. Never program a new remap or guess a target.
static bool smu_table_hdp_available(const DeviceContext&dev) {
    if(!dev.rmmio || dev.rmmioSize<0x7f008u ||
       !dev.ip.isVersion(IPBlock::NBIO,6,3,1) ||
       !dev.ip.isVersion(IPBlock::HDP,7,0,0) ||
       !dev.ip.isResolved(IPBlock::NBIO,2))return false;
    const uint64_t reg=uint64_t(dev.ip.getBase(IPBlock::NBIO,2))+
        NBIORegs::BIF_BX0_REMAP_HDP_MEM_FLUSH_CNTL;
    if(reg!=0xe4du || reg*4u+4u>dev.rmmioSize)return false;
    return RREG32(dev,uint32_t(reg))==0x7f000u;
}
template<class Guard>
static bool smu_table_publish_cpu_writes(const DeviceContext&dev,Guard current) {
    if(!current() || !smu_table_hdp_available(dev) || !current())return false;
    __asm__ __volatile__("sfence" ::: "memory");
    WREG32(dev,0x7f000u/4u,0);
    // Post through NBIF memory-size, not the write-only flush register.
    const uint32_t posted=RREG32(dev,0x0de3u);
    __asm__ __volatile__("mfence" ::: "memory");
    return current() && posted!=0 && posted!=UINT32_MAX &&
        smu_table_hdp_available(dev) && current();
}
