/*
 * Copyright 2023 Advanced Micro Devices, Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 */
// Static VCN5 sequence adapted from Linux v6.19 vcn_v5_0_0.c.
// No physical backend in 0.0.909.
#include "vcn_ring.h"
#include "vcn_regs_5_0_0.h"
namespace n48vcn {
void sharedHeader(uint8_t out[24]) {
    for (unsigned i=0;i<24;++i) out[i]=0;
    out[0]=4; out[16]=1; // UNIFIED_QUEUE, sq.is_enabled
}
void ringTestPacket(uint32_t out[64]) {
    out[0]=1; // VCN_ENC_CMD_END, amdgpu_vcn.c:906
    for (unsigned i=1;i<64;++i) out[i]=0; // commit pads to align_mask=0x3f
}
namespace {
struct Reg { uint32_t offset, segment; };
#define REG(x) { reg##x, reg##x##_BASE_IDX }
const Reg regs[]={
 REG(UVD_IPX_DLDO_CONFIG), REG(UVD_IPX_DLDO_STATUS), REG(UVD_POWER_STATUS),
 REG(UVD_STATUS), REG(UVD_VCPU_CNTL), REG(UVD_MASTINT_EN), REG(UVD_LMI_CTRL2),
 REG(UVD_SOFT_RESET), REG(UVD_LMI_CTRL), REG(UVD_LMI_VCPU_CACHE_64BIT_BAR_LOW),
 REG(UVD_LMI_VCPU_CACHE_64BIT_BAR_HIGH), REG(UVD_VCPU_CACHE_OFFSET0), REG(UVD_VCPU_CACHE_SIZE0),
 REG(UVD_LMI_VCPU_CACHE1_64BIT_BAR_LOW), REG(UVD_LMI_VCPU_CACHE1_64BIT_BAR_HIGH),
 REG(UVD_VCPU_CACHE_OFFSET1), REG(UVD_VCPU_CACHE_SIZE1),
 REG(UVD_LMI_VCPU_CACHE2_64BIT_BAR_LOW), REG(UVD_LMI_VCPU_CACHE2_64BIT_BAR_HIGH),
 REG(UVD_VCPU_CACHE_OFFSET2), REG(UVD_VCPU_CACHE_SIZE2),
 REG(UVD_LMI_VCPU_NC0_64BIT_BAR_LOW), REG(UVD_LMI_VCPU_NC0_64BIT_BAR_HIGH),
 REG(UVD_VCPU_NONCACHE_OFFSET0), REG(UVD_VCPU_NONCACHE_SIZE0),
 REG(UVD_GFX10_ADDR_CONFIG), REG(UVD_RB_ARB_CTRL), REG(VCN_RB1_DB_CTRL),
 REG(UVD_RB_BASE_LO), REG(UVD_RB_BASE_HI), REG(UVD_RB_SIZE),
 REG(VCN_RB_ENABLE), REG(UVD_RB_RPTR), REG(UVD_RB_WPTR)
};
#undef REG
enum R { DldoConfig, DldoStatus, Power, Status, Cpu, Master, Lmi2, Reset, Lmi,
 FwLo,FwHi,FwOff,FwSize,StackLo,StackHi,StackOff,StackSize,
 ContextLo,ContextHi,ContextOff,ContextSize,SharedLo,SharedHi,SharedOff,SharedSize,
 AddrConfig,Arb,Doorbell,RingLo,RingHi,RingSize,RingEnable,Rptr,Wptr,Count };
static_assert(sizeof(regs)/sizeof(regs[0])==Count,"register map");
struct Engine {
    const RingIO &io;
    RingResult &out;
    uint32_t a[Count];
// VCN45-BEGIN
    bool failed=false;
// VCN45-END
    bool current() {
        if (io.ownerCurrent(io.ctx)) return true;
// VCN45-BEGIN
        failed=true;
// VCN45-END
        out.error=RingError::Owner; return false;
    }
// VCN45-BEGIN
    bool checkedRead(uint32_t addr,uint32_t *v){bool ok=io.read(io.ctx,addr,v)&&*v!=UINT32_MAX;if(!ok)failed=true;return ok;}
    bool checkedWrite(uint32_t addr,uint32_t v){bool ok=io.write(io.ctx,addr,v);if(!ok)failed=true;return ok;}
// VCN45-END
    bool read(R r,uint32_t &v) {
        if (!current()) return false;
        out.lastRegister=a[r];
// VCN45-BEGIN
        if (!checkedRead(a[r],&v)) {out.error=RingError::IO;return false;}
#if 0
// VCN45-END
        if (!io.read(io.ctx,a[r],&v) || v==UINT32_MAX) {out.error=RingError::IO;return false;}
// VCN45-BEGIN
#endif
// VCN45-END
        out.lastValue=v; return true;
    }
    bool write(R r,uint32_t v) {
        if (!current()) return false;
        out.lastRegister=a[r]; out.lastValue=v;
// VCN45-BEGIN
        if (!checkedWrite(a[r],v)) {out.error=RingError::IO;return false;}
#if 0
// VCN45-END
        if (!io.write(io.ctx,a[r],v)) {out.error=RingError::IO;return false;}
// VCN45-BEGIN
#endif
// VCN45-END
        return true;
    }
    bool rmw(R r,uint32_t clear,uint32_t set) {
        uint32_t v=0; return read(r,v) && write(r,(v&~clear)|set);
    }
    bool poll(R r,uint32_t mask,uint32_t expected,unsigned count,unsigned us,RingError why) {
        for (unsigned i=0;i<count;++i) {
            uint32_t v=0; if (!read(r,v)) return false;
            if ((v&mask)==expected) return true;
            io.delayUs(io.ctx,us);
        }
        out.error=why; return false;
    }
    bool window(R lo,R hi,R off,R size,uint64_t mc,uint32_t bytes) {
        return write(lo,uint32_t(mc)) && write(hi,uint32_t(mc>>32)) && write(off,0) && write(size,bytes);
    }
};
}
RingResult startAndTest(const RingResources &r,const RingIO &io) {
    RingResult o={}; o.error=RingError::Prerequisite;
    if (!io.ownerPowerUp || !io.ownerCurrent || !io.ownerVideoProfile || !io.routes || !io.read || !io.write ||
        !io.sharedInit || !io.sharedMode || !io.ringWrite || !io.publish || !io.flush || !io.delayUs ||
        !r.allocationsPinned || !r.tmrQualified || !r.mmhubQualified || !r.workspaceZeroed || r.instance>1 ||
        r.numBases>16 || !r.cacheBytes || (r.cacheBytes&4095) ||
        r.ringBytes<2048 || (r.ringBytes&(r.ringBytes-1)) || !r.tmr || !r.workspace || !r.ring ||
        ((r.tmr|r.workspace|r.ring)&4095) || r.workspace>UINT64_MAX-0xa1000u ||
        r.tmr>UINT64_MAX-r.cacheBytes || r.ring>UINT64_MAX-r.ringBytes) return o;
    const uint64_t db64=uint64_t(r.doorbellBaseQword)*2+8*r.instance;
    if (db64+2>(VCN_RB1_DB_CTRL__OFFSET_MASK>>VCN_RB1_DB_CTRL__OFFSET__SHIFT)) {
        o.error=RingError::Address;return o;
    }
    auto overlap=[](uint64_t a,uint64_t n,uint64_t b,uint64_t m) { return a<b+m && b<a+n; };
    if (overlap(r.tmr,r.cacheBytes,r.workspace,0xa1000) ||
        overlap(r.tmr,r.cacheBytes,r.ring,r.ringBytes) ||
        overlap(r.workspace,0xa1000,r.ring,r.ringBytes)) {o.error=RingError::Address;return o;}
    const uint32_t range=uint32_t(db64), db=range+2;
    Engine e={io,o,{}};
    for (unsigned i=0;i<Count;++i) {
        if (regs[i].segment>=r.numBases ||
            !registerAddress(r.bases[regs[i].segment],regs[i].offset,r.mmioBytes,e.a[i])) {
            o.error=RingError::Address; return o;
        }
    }
    // Power control goes through a future display-owner implementation, never a raw mailbox call.
    o.powerRequested=true; o.quarantine=true;
    if (!io.ownerPowerUp(io.ctx,r.instance)) {o.error=RingError::Owner;return o;}
    o.error=RingError::IO;
    if (!e.current() || (r.useDoorbell && !io.routes(io.ctx,r.instance,range,db,119,160))) return o;
    uint8_t shared[24]; sharedHeader(shared);
    const uint64_t sharedMC=r.workspace+0xa0000u; // 128 KiB stack + 512 KiB context
    if (!io.sharedInit(io.ctx,sharedMC,shared,sizeof(shared)) || !io.flush(io.ctx)) return o;
    // disable_static_power_gating, vcn_v5_0_0.c:535-596.
    const uint32_t shifts[]={UVD_IPX_DLDO_CONFIG__ONO2_PWR_CONFIG__SHIFT,
        UVD_IPX_DLDO_CONFIG__ONO3_PWR_CONFIG__SHIFT,UVD_IPX_DLDO_CONFIG__ONO4_PWR_CONFIG__SHIFT,
        UVD_IPX_DLDO_CONFIG__ONO5_PWR_CONFIG__SHIFT};
    const uint32_t masks[]={UVD_IPX_DLDO_STATUS__ONO2_PWR_STATUS_MASK,
        UVD_IPX_DLDO_STATUS__ONO3_PWR_STATUS_MASK,UVD_IPX_DLDO_STATUS__ONO4_PWR_STATUS_MASK,
        UVD_IPX_DLDO_STATUS__ONO5_PWR_STATUS_MASK};
    const uint32_t statusShifts[]={UVD_IPX_DLDO_STATUS__ONO2_PWR_STATUS__SHIFT,
        UVD_IPX_DLDO_STATUS__ONO3_PWR_STATUS__SHIFT,UVD_IPX_DLDO_STATUS__ONO4_PWR_STATUS__SHIFT,
        UVD_IPX_DLDO_STATUS__ONO5_PWR_STATUS__SHIFT};
    for (unsigned i=0;i<4;++i) {
        bool off=r.staticPG && i!=0;
        if (!e.write(DldoConfig,(off?2u:1u)<<shifts[i]) ||
            !e.poll(DldoStatus,masks[i],off?1u<<statusShifts[i]:0u,1000,10,RingError::PowerTimeout)) return o;
    }
    if (!e.rmw(Power,0x103u,r.staticPG ? 2u|UVD_POWER_STATUS__UVD_PG_EN_MASK:0u) ||
        !e.rmw(Status,0,4) || !e.rmw(Cpu,0,UVD_VCPU_CNTL__CLK_EN_MASK) ||
        !e.rmw(Master,UVD_MASTINT_EN__VCPU_EN_MASK,0) ||
        !e.rmw(Lmi2,UVD_LMI_CTRL2__STALL_ARB_UMC_MASK,0) ||
        !e.rmw(Reset,UVD_SOFT_RESET__LMI_SOFT_RESET_MASK|UVD_SOFT_RESET__LMI_UMC_SOFT_RESET_MASK,0) ||
        !e.rmw(Lmi,0,UVD_LMI_CTRL__WRITE_CLEAN_TIMER_EN_MASK|UVD_LMI_CTRL__MASK_MC_URGENT_MASK|
            UVD_LMI_CTRL__DATA_COHERENCY_EN_MASK|UVD_LMI_CTRL__VCPU_DATA_COHERENCY_EN_MASK) ||
        !e.window(FwLo,FwHi,FwOff,FwSize,r.tmr,r.cacheBytes) ||
        !e.window(StackLo,StackHi,StackOff,StackSize,r.workspace,0x20000) ||
        !e.window(ContextLo,ContextHi,ContextOff,ContextSize,r.workspace+0x20000,0x80000) ||
        !e.window(SharedLo,SharedHi,SharedOff,SharedSize,sharedMC,0x1000) ||
        !e.write(AddrConfig,r.gbAddrConfig) || !e.rmw(Arb,UVD_RB_ARB_CTRL__VCPU_DIS_MASK,0) ||
        !e.rmw(Cpu,UVD_VCPU_CNTL__BLK_RST_MASK,0) ||
        !e.poll(Status,2,2,100,10000,RingError::BootTimeout)) return o;
    o.bootReady=true;
    if (!e.rmw(Master,0,UVD_MASTINT_EN__VCPU_EN_MASK) ||
        !e.rmw(Status,2u<<UVD_STATUS__VCPU_REPORT__SHIFT,0) ||
        !e.write(Doorbell,r.useDoorbell?(db<<VCN_RB1_DB_CTRL__OFFSET__SHIFT)|VCN_RB1_DB_CTRL__EN_MASK:0u) ||
        !e.write(RingLo,uint32_t(r.ring)) || !e.write(RingHi,uint32_t(r.ring>>32)) ||
        !e.write(RingSize,r.ringBytes/4) || !e.rmw(RingEnable,VCN_RB_ENABLE__RB1_EN_MASK,0) ||
        !io.sharedMode(io.ctx,sharedMC,1) || !io.flush(io.ctx) ||
        !e.write(Rptr,0) || !e.write(Wptr,0)) return o;
    uint32_t p=0;
    if (!e.read(Rptr,p) || !e.write(Wptr,p) || !e.read(Wptr,o.wptr) ||
        !e.rmw(RingEnable,0,VCN_RB_ENABLE__RB1_EN_MASK) ||
        !io.sharedMode(io.ctx,sharedMC,0) || !io.flush(io.ctx) || !e.read(Status,p)) return o;
    if (o.wptr!=0) {o.error=RingError::IO;return o;} // initial queue only
    if (!e.current() || !io.ownerVideoProfile(io.ctx)) {o.error=RingError::Owner;return o;}
    uint32_t packet[64]; ringTestPacket(packet);
    if (!e.read(Rptr,o.rptrBefore) || !io.ringWrite(io.ctx,r.ring,packet,64) ||
        !io.flush(io.ctx) || !e.current() || !(r.useDoorbell?io.publish(io.ctx,db,64):e.write(Wptr,64))) return o;
    o.wptr=64;
    // The upstream test proves rptr movement, not decode, a fence, or IRQ delivery.
    for (unsigned i=0;i<10000;++i) {
        if (!e.read(Rptr,o.rptrAfter)) return o;
        if (o.rptrAfter!=o.rptrBefore) {o.error=RingError::Ok;return o;}
        io.delayUs(io.ctx,1);
    }
    o.error=RingError::RingTimeout; return o;
    // Even success retains resources: pointer movement is not a teardown proof.
}
// ---- 913: the DPG start Linux uses on this card -------------------------------------------------------------------------------
namespace {
// SOC24_DPG_MODE_OFFSET (amdgpu_vcn.h:163-195) with vcn_v5_0_0.h:27-33: VCN_VID_SOC_ADDRESS 0x1FC00 (0x2600 bytes) -> internal 0x0,
// VCN_AON_SOC_ADDRESS 0x1F800 (0x600 bytes) -> internal 0x30000; the result is a dword index. Stricter than Linux: a register of
// instance 0 outside both ranges is refused instead of passed through.
bool dpgOffset(uint32_t dword,uint32_t &internal) {
    if (dword>(0xFFFFFu>>2)) return false;
    const uint32_t addr=dword<<2;
    if (addr>=0x1FC00u && addr<0x1FC00u+0x2600u) {internal=(addr-0x1FC00u)>>2;return true;}
    if (addr>=0x1F800u && addr<0x1F800u+0x600u) {internal=(addr-0x1F800u+0x30000u)>>2;return true;}
    return false;
}
bool mapAll(const RingResources &r,uint32_t a[Count]) {
    for (unsigned i=0;i<Count;++i)
        if (regs[i].segment>=r.numBases || !registerAddress(r.bases[regs[i].segment],regs[i].offset,r.mmioBytes,a[i])) return false;
    return true;
}
}
unsigned dpgTable(const RingResources &r,uint32_t out[128]) {
    uint32_t a[Count];
    if (r.numBases>16 || !mapAll(r,a) || !r.workspace || r.workspace>UINT64_MAX-0xa1000u) return 0;
    unsigned n=0; bool ok=true;
    auto put=[&](R reg,uint32_t v) {
        uint32_t off=0;
        if (n+2>128 || !dpgOffset(a[reg],off)) {ok=false;return;}
        out[n++]=off; out[n++]=v;
    };
    // vcn_v5_0_0_start_dpg_mode, vcn_v5_0_0.c:713-733
    const uint32_t cpu=(0xFFu<<UVD_VCPU_CNTL__PRB_TIMEOUT_VAL__SHIFT)|UVD_VCPU_CNTL__CLK_EN_MASK;
    put(Cpu,cpu|UVD_VCPU_CNTL__BLK_RST_MASK);
    put(Master,0);
    put(Lmi,UVD_LMI_CTRL__WRITE_CLEAN_TIMER_EN_MASK|UVD_LMI_CTRL__REQ_MODE_MASK|UVD_LMI_CTRL__CRC_RESET_MASK|
            UVD_LMI_CTRL__MASK_MC_URGENT_MASK|UVD_LMI_CTRL__DATA_COHERENCY_EN_MASK|UVD_LMI_CTRL__VCPU_DATA_COHERENCY_EN_MASK|
            (8u<<UVD_LMI_CTRL__WRITE_CLEAN_TIMER__SHIFT)|0x00100000u);
    // vcn_v5_0_0_mc_resume_dpg_mode with AMDGPU_FW_LOAD_PSP and indirect, vcn_v5_0_0.c:432-518: firmware window and stack address
    // are zeros (PSP owns them); the stack SIZE, the context window and the shared (non-cache) window are the driver's.
    put(FwLo,0); put(FwHi,0); put(FwOff,0); put(FwSize,0);
    put(StackLo,0); put(StackHi,0); put(StackOff,0); put(StackSize,0x20000u);
    const uint64_t context=r.workspace+0x20000u, shared=r.workspace+0xa0000u;
    put(ContextLo,uint32_t(context)); put(ContextHi,uint32_t(context>>32)); put(ContextOff,0); put(ContextSize,0x80000u);
    put(SharedLo,uint32_t(shared)); put(SharedHi,uint32_t(shared>>32)); put(SharedOff,0); put(SharedSize,0x1000u);
    put(AddrConfig,r.gbAddrConfig);
    // vcn_v5_0_0.c:737-750
    put(Cpu,cpu);
    put(Lmi2,0x1fu<<UVD_LMI_CTRL2__RE_OFLD_MIF_WR_REQ_NUM__SHIFT);
    put(Master,UVD_MASTINT_EN__VCPU_EN_MASK);
    return ok?n:0;
}
void decoderMessage(bool destroy,uint32_t handle,uint32_t out[14]) {
    for (unsigned i=0;i<14;++i) out[i]=0;
    out[0]=0x28; out[4]=handle;
    if (destroy) {out[1]=0x18; out[3]=2; return;}          // amdgpu_vcn_dec_get_destroy_msg
    out[1]=0x38; out[2]=1; out[6]=1; out[7]=0x28; out[8]=0x10; out[10]=7; out[12]=0x780; out[13]=0x440;   // ..._get_create_msg
}
unsigned testIb(uint64_t messageMc,uint32_t out[72]) {
    for (unsigned i=0;i<72;++i) out[i]=0;
    const uint32_t buffer=33;                               // sizeof(struct amdgpu_vcn_decode_buffer) / 4
    const uint32_t pack=buffer+4+2;                         // + engine info + the decode header
    unsigned n=0;
    out[n++]=0x10; out[n++]=0x30000002; const unsigned sum=n++; out[n++]=pack;      // single queue checksum
    out[n++]=0x10; out[n++]=0x30000001; out[n++]=3; out[n++]=pack*4;                // engine info: decode
    out[n++]=buffer*4+8; out[n++]=1;                        // AMDGPU_VCN_IB_FLAG_DECODE_BUFFER
    out[n]=1; out[n+1]=uint32_t(messageMc>>32); out[n+2]=uint32_t(messageMc);       // valid_buf_flag MSG_BUFFER, address hi, lo
    n+=buffer;
    uint32_t c=0; for (unsigned i=0;i<pack;++i) c+=out[sum+2+i];
    out[sum]=c;
    return n;
}
void ibPacket(uint32_t out[64],uint32_t vmid,uint64_t ibMc,uint32_t lengthDw,uint64_t fenceMc,uint32_t seq) {
    for (unsigned i=0;i<64;++i) out[i]=0;                   // VCN_ENC_CMD_NO_OP
    out[0]=2; out[1]=vmid; out[2]=uint32_t(ibMc); out[3]=uint32_t(ibMc>>32); out[4]=lengthDw;   // VCN_ENC_CMD_IB
    out[5]=3; out[6]=uint32_t(fenceMc); out[7]=uint32_t(fenceMc>>32); out[8]=seq; out[9]=4;      // FENCE + TRAP
    out[10]=1;                                              // END
}
RingResult startDpgAndTest(const RingResources &r,const RingIO &io) {
    RingResult o={}; o.error=RingError::Prerequisite;
    if (r.ibArea && (!io.memWrite || !io.memRead32 || (r.ibArea&4095) || r.ibArea>UINT64_MAX-0x4000u || r.ringBytes<4096)) return o;
    if (!io.ownerPowerUp || !io.ownerCurrent || !io.ownerVideoProfile || !io.routes || !io.read || !io.write ||
        !io.sharedInit || !io.sharedMode || !io.ringWrite || !io.publish || !io.flush || !io.delayUs || !io.sramApply ||
        !r.allocationsPinned || !r.tmrQualified || !r.mmhubQualified || !r.workspaceZeroed || r.instance!=0 ||
        r.numBases>16 || r.ringBytes<2048 || (r.ringBytes&(r.ringBytes-1)) || !r.workspace || !r.ring || !r.sram ||
        ((r.workspace|r.ring|r.sram)&4095) || r.workspace>UINT64_MAX-0xa1000u || r.ring>UINT64_MAX-r.ringBytes ||
        r.sram>UINT64_MAX-4096u) return o;
    const uint64_t db64=uint64_t(r.doorbellBaseQword)*2+8*r.instance;
    if (db64+2>(VCN_RB1_DB_CTRL__OFFSET_MASK>>VCN_RB1_DB_CTRL__OFFSET__SHIFT)) {o.error=RingError::Address;return o;}
    auto overlap=[](uint64_t a,uint64_t n,uint64_t b,uint64_t m) { return a<b+m && b<a+n; };
    if (overlap(r.workspace,0xa1000,r.ring,r.ringBytes) || overlap(r.workspace,0xa1000,r.sram,4096) ||
        overlap(r.ring,r.ringBytes,r.sram,4096)) {o.error=RingError::Address;return o;}
    if (r.ibArea && (overlap(r.ibArea,0x4000,r.workspace,0xa1000) || overlap(r.ibArea,0x4000,r.ring,r.ringBytes) ||
        overlap(r.ibArea,0x4000,r.sram,4096))) {o.error=RingError::Address;return o;}
    const uint32_t range=uint32_t(db64), db=range+2;
    Engine e={io,o,{}};
    uint32_t table[128];
    const unsigned words=mapAll(r,e.a)?dpgTable(r,table):0u;
    if (!words) {o.error=RingError::Address;return o;}
    o.tableDwords=words;
    o.powerRequested=true; o.quarantine=true;
    if (!io.ownerPowerUp(io.ctx,r.instance)) {o.error=RingError::Owner;return o;}
    o.error=RingError::IO;
    const uint64_t sharedMC=r.workspace+0xa0000u;
    auto start=[&]()->bool {
        if (!e.current() || (r.useDoorbell && !io.routes(io.ctx,r.instance,range,db,119,160))) return false;
        uint8_t shared[24]; sharedHeader(shared);
        if (!io.sharedInit(io.ctx,sharedMC,shared,sizeof(shared)) || !io.flush(io.ctx)) return false;
        // vcn_v5_0_0.c:700-708: power status 1 (anti-hang off), then dynamic power gating mode on
        if (!e.rmw(Power,UVD_POWER_STATUS__UVD_POWER_STATUS_MASK,1u) ||
            !e.rmw(Power,0,UVD_POWER_STATUS__UVD_PG_MODE_MASK|UVD_POWER_STATUS__UVD_PG_EN_MASK) ||
            !e.read(Power,o.powerAfterStart) || !e.current()) return false;
        // vcn_v5_0_0.c:752-758: the whole register table goes through PSP
        if (!io.sramApply(io.ctx,r.sram,table,words)) {o.error=RingError::Sram;return false;}
        o.sramApplied=true;
        // vcn_v5_0_0.c:760-789
        uint32_t p=0;
        if (!e.write(RingLo,uint32_t(r.ring)) || !e.write(RingHi,uint32_t(r.ring>>32)) || !e.write(RingSize,r.ringBytes/4) ||
            !e.rmw(RingEnable,VCN_RB_ENABLE__RB1_EN_MASK,0) || !io.sharedMode(io.ctx,sharedMC,1) || !io.flush(io.ctx) ||
            !e.write(Rptr,0) || !e.write(Wptr,0) || !e.read(Rptr,p) || !e.write(Wptr,p) || !e.read(Wptr,o.wptr) ||
            !e.rmw(RingEnable,0,VCN_RB_ENABLE__RB1_EN_MASK) || !io.sharedMode(io.ctx,sharedMC,0) || !io.flush(io.ctx) ||
            !e.write(Doorbell,r.useDoorbell?(db<<VCN_RB1_DB_CTRL__OFFSET__SHIFT)|VCN_RB1_DB_CTRL__EN_MASK:0u) ||
            !e.read(Status,p)) return false;
        if (o.wptr!=0) return false;                      // initial queue only
        o.bootReady=true;                                 // here: the start sequence completed (DPG has no ready poll)
        if (!e.current() || !io.ownerVideoProfile(io.ctx)) {o.error=RingError::Owner;return false;}
        // amdgpu_vcn_enc_ring_test_ring: END, padded to the ring's 64-dword alignment; the read pointer must move.
        uint32_t packet[64]; ringTestPacket(packet);
        if (!e.read(Rptr,o.rptrBefore) || !io.ringWrite(io.ctx,r.ring,packet,64) || !io.flush(io.ctx) || !e.current() ||
            !(r.useDoorbell?io.publish(io.ctx,db,64):e.write(Wptr,64))) return false;
        o.wptr=64;
        // Linux waits 100 ms (adev->usec_timeout); 500 ms here, and the time it took is reported.
        for (unsigned i=0;i<5000;++i) {
            if (!e.read(Rptr,o.rptrAfter)) return false;
            if (o.rptrAfter!=o.rptrBefore) {o.waitedUs=i*100u;o.error=RingError::Ok;return true;}
            io.delayUs(io.ctx,100);
        }
        o.waitedUs=500000u; o.error=RingError::RingTimeout; return false;
    };
    // 914: amdgpu_vcn_dec_sw_ring_test_ib in VMID 0: decoder session create, then destroy; each job = IB + fence, one 64-dword
    // ring slot; the fence word must become the job's sequence number (Linux waits 1 s for the second one).
    auto ibTest=[&]()->bool {
        o.ibTested=true; o.error=RingError::IO;
        const uint64_t message=r.ibArea, ib=r.ibArea+0x2000u, fence=r.ibArea+0x3000u;
        uint32_t words[72];
        const unsigned length=testIb(message,words);
// VCN45-BEGIN
        if (r.strictRuntime) {
            const uint32_t zero=0; uint32_t seen=UINT32_MAX;
            if (!io.memWrite(io.ctx,fence,&zero,1) || !io.flush(io.ctx) ||
                !io.memRead32(io.ctx,fence,&seen) || seen) return false;
        }
// VCN45-END
        if (!e.current() || !io.memWrite(io.ctx,ib,words,72)) return false;
        for (uint32_t n=0;n<2;++n) {
            uint32_t m[14], packet[64];
            decoderMessage(n==1,1u,m);
            ibPacket(packet,0u,ib,length,fence,n+1u);
            const uint32_t at=64u*(n+1u);
            if (!io.memWrite(io.ctx,message,m,14) || !io.memWrite(io.ctx,r.ring+uint64_t(at)*4u,packet,64) || !io.flush(io.ctx) ||
                !e.current() || !(r.useDoorbell?io.publish(io.ctx,db,at+64u):e.write(Wptr,at+64u))) return false;
            o.wptr=at+64u; o.ibJobs=n+1u;
            bool done=false;
            for (unsigned i=0;i<10000 && !done;++i) {
                uint32_t v=0;
                if (!io.memRead32(io.ctx,fence,&v)) return false;
                o.ibFence[n]=v;
                if (v==n+1u) {o.ibWaitedUs[n]=i*100u;done=true;} else io.delayUs(io.ctx,100);
            }
            if (!done) {o.ibWaitedUs[n]=1000000u;o.error=RingError::IbTimeout;return false;}
        }
        o.ibOk=true; o.error=RingError::Ok; return true;
    };
// VCN46-BEGIN
// VCN48-BEGIN
    if (r.stopOnly) o.error=RingError::Ok;
    else
// VCN48-END
    if (start()) {
        if (r.ibArea) ibTest();
        else if (io.work && !io.work(io.ctx,r,o)) o.error=RingError::IO;
    }
#if 0
// VCN46-END
    if (start() && r.ibArea) ibTest();
// VCN46-BEGIN
#endif
// VCN46-END
// VCN48-BEGIN
    if(r.keepRunning && !r.stopOnly && o.error==RingError::Ok){o.quarantine=false;return o;}
// VCN48-END
    // Evidence, then vcn_v5_0_0_stop + vcn_v5_0_0_stop_dpg_mode (vcn_v5_0_0.c:958-985, 1005-1011), after success AND failure.
    // The verdict and the failing register of the start are kept; Linux ignores the stop's wait results too.
    const RingError verdict=o.error; const uint32_t lastRegister=o.lastRegister, lastValue=o.lastValue;
    uint32_t v=0;
    if (e.read(Power,v)) o.powerAfterTest=v;
    if (e.read(Status,v)) o.statusAfterTest=v;
    bool quiet=io.sharedMode(io.ctx,sharedMC,2) && io.flush(io.ctx);       // sq.queue_mode |= FW_QUEUE_DPG_HOLD_OFF
    // The pause state never left UNPAUSE, so vcn_v5_0_0_pause_dpg_mode writes nothing.
    auto wait=[&](R reg,uint32_t mask,uint32_t expected) {
        for (unsigned i=0;i<1000;++i) {
            uint32_t x=0; if (!e.read(reg,x)) return false;
            if ((x&mask)==expected) return true;
            io.delayUs(io.ctx,100);
        }
        return false;
    };
    quiet=wait(Power,UVD_POWER_STATUS__UVD_POWER_STATUS_MASK,1u) && quiet;
    uint32_t w=0;
    if (e.read(Wptr,w)) {o.stopWptr=w; quiet=wait(Rptr,UINT32_MAX,w) && quiet;} else quiet=false;
    if (e.read(Rptr,v)) o.stopRptr=v;
    quiet=e.rmw(Power,UVD_POWER_STATUS__UVD_PG_MODE_MASK,0) && quiet;
    if (e.read(Status,v)) {}
    if (e.read(Power,v)) o.powerAfterStop=v;
    o.stopped=quiet;
    o.error=verdict; o.lastRegister=lastRegister; o.lastValue=lastValue;
// VCN45-BEGIN
    if (r.strictRuntime) {
        // Linux's posted-write readback is mandatory here, as is PG_MODE=0.
        uint32_t status=0,power=0,rp=0,wp=0;
        const bool proof=e.read(Status,status) && e.read(Power,power) &&
            e.read(Rptr,rp) && e.read(Wptr,wp);
        o.stopped=o.stopped && proof && !e.failed && !(power&UVD_POWER_STATUS__UVD_PG_MODE_MASK) &&
            (power&UVD_POWER_STATUS__UVD_POWER_STATUS_MASK)==1u && rp==wp && wp==o.stopWptr;
        if(proof){o.powerAfterStop=power;o.stopRptr=rp;o.stopWptr=wp;}
        o.error=verdict; // preserve the first failing phase, even on stop IO failure
        o.quarantine=verdict!=RingError::Ok || !o.stopped;
    }
// VCN45-END
    return o;
}
}
