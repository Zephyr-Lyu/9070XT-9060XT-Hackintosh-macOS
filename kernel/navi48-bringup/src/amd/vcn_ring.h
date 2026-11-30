#pragma once
#include "vcn_firmware.h"
namespace n48vcn {
// Prepared backend contract ONLY. No kernel implementation is installed in 909.
// An owner backend must retain mapping, power, IRQ/doorbell reservations and
// every allocation until proven idle, or quarantine them through reboot.
struct RingResources {
    uint32_t bases[16], numBases;
    uint64_t mmioBytes, tmr, workspace, ring;
    uint32_t cacheBytes, ringBytes, doorbellBaseQword, instance, gbAddrConfig;
    bool staticPG, allocationsPinned, tmrQualified, mmhubQualified, workspaceZeroed;
    bool useDoorbell=true;   // 912: false = no doorbell / IH routing; the write pointer goes to UVD_RB_WPTR (Linux set_wptr, use_doorbell=false)
    uint64_t sram=0;         // 913: one zeroed 4 KiB page for the DPG register table (startDpgAndTest only)
    // 914: after the ring test, the kernel IB test of Linux (decoder session create + destroy message, each with a fence):
    // ibArea = 16 KiB, zeroed, pinned: [0, 8 KiB) message buffer, [8 KiB, 12 KiB) the IB, [12 KiB, 16 KiB) the fence word. 0 = no IB test.
    uint64_t ibArea=0;
// VCN45-BEGIN
// VCN48-BEGIN
    bool keepRunning=false, stopOnly=false; // service holds power; stopOnly executes the identical verified stop
// VCN48-END
    bool strictRuntime=false; // require readback proof for stop, clear reused IB fence
// VCN45-END
};
// VCN46-BEGIN
struct RingResult;
// VCN46-END
struct RingIO {
    void *ctx;
    // Must execute PowerUpVcn through the DISPLAY owner and retain its lease.
    bool (*ownerPowerUp)(void *, unsigned);
    bool (*ownerCurrent)(void *);
    // amdgpu_vcn_ring_begin_use/get_profile: owner must account for the
    // video workload mask and conditional deep-sleep feature changes too.
    bool (*ownerVideoProfile)(void *);
    bool (*routes)(void *, unsigned, uint32_t rangeDword, uint32_t ringDword,
                   uint32_t trapSource, uint32_t poisonSource);
    bool (*read)(void *, uint32_t dword, uint32_t *);
    bool (*write)(void *, uint32_t dword, uint32_t);
    // Entire 4 KiB fw_shared page is zeroed by this callback before boot.
    bool (*sharedInit)(void *, uint64_t mc, const uint8_t *, uint32_t);
    bool (*sharedMode)(void *, uint64_t mc, uint8_t mode);
    bool (*ringWrite)(void *, uint64_t mc, const uint32_t *, uint32_t count);
    bool (*publish)(void *, uint32_t doorbellDword, uint32_t wptr);
    // flush orders shared/ring stores before subsequent register/doorbell writes.
    bool (*flush)(void *);
    void (*delayUs)(void *, unsigned);
    // 913 (startDpgAndTest only): store `dwords` 32-bit words (offset / value pairs) at `mc` and have PSP apply them
    // (amdgpu_vcn_psp_update_sram: LOAD_IP_FW, type GFX_FW_TYPE_VCN0_RAM = 49, size dwords * 4).
    bool (*sramApply)(void *, uint64_t mc, const uint32_t *pairs, uint32_t dwords)=nullptr;
    // 914 (IB test only): plain 32-bit stores / one load in GPU memory the CPU can reach.
    bool (*memWrite)(void *, uint64_t mc, const uint32_t *, uint32_t count)=nullptr;
    bool (*memRead32)(void *, uint64_t mc, uint32_t *)=nullptr;
// VCN46-BEGIN
    // Runtime R5 only; legacy callers leave null. Runs before the mandatory stop.
    bool (*work)(void *,const RingResources&,RingResult&)=nullptr;
// VCN46-END
};
enum class RingError : uint32_t { Ok, Prerequisite, Address, Owner, IO, PowerTimeout, BootTimeout, RingTimeout, Sram /* 913 */, IbTimeout /* 914 */ };
struct RingResult {
    RingError error;
    uint32_t lastRegister, lastValue, rptrBefore, rptrAfter, wptr;
    bool powerRequested, bootReady, quarantine;
    // 913 (DPG path): evidence read after the ring test and after the stop sequence
    uint32_t tableDwords=0, waitedUs=0, powerAfterStart=0, powerAfterTest=0, statusAfterTest=0, powerAfterStop=0, stopRptr=0, stopWptr=0;
    bool sramApplied=false, stopped=false;
    // 914 (IB test): fence word read after each of the two jobs (expected 1, then 2) and how long each took
    uint32_t ibFence[2]={0,0}, ibWaitedUs[2]={0,0}, ibJobs=0;
    bool ibTested=false, ibOk=false;
};
// Bounded one-shot static start and END/pointer-change ring test; no reset retry.
RingResult startAndTest(const RingResources &, const RingIO &);
// 913: what Linux runs on this card (soc24.c: pg_flags VCN | VCN_DPG, firmware loaded by PSP -> indirect_sram):
// vcn_v5_0_0_start_dpg_mode(indirect=true) + the END / read-pointer ring test (amdgpu_vcn_enc_ring_test_ring) +
// vcn_v5_0_0_stop_dpg_mode. The VCPU's cache-window-0 and stack addresses are NOT ours to give: the table carries zeros there and
// PSP fills them (vcn_v5_0_0_mc_resume_dpg_mode). One attempt, every wait bounded, the stop sequence runs after success AND failure.
RingResult startDpgAndTest(const RingResources &, const RingIO &);
// The register table of that start, as (internal offset, value) pairs; returns the number of 32-bit words (<= 128) or 0.
// `bases` / `numBases` are the instance's discovery bases (dword); internal offsets follow SOC24_DPG_MODE_OFFSET.
unsigned dpgTable(const RingResources &, uint32_t out[128]);
// 914: the pieces of amdgpu_vcn_dec_sw_ring_test_ib (amdgpu_vcn.c:665-890) on the unified queue.
// decoderMessage: the 14-dword create (handle, 1920x1088, codec word 7) or the 6-dword destroy message; the rest of `out` is zero.
void decoderMessage(bool destroy, uint32_t handle, uint32_t out[14]);
// testIb: unified-queue header (checksum + engine info, decode) + one decode buffer naming the message; returns length_dw (43),
// `out` is the 72 dwords Linux allocates (the tail is zero).
unsigned testIb(uint64_t messageMc, uint32_t out[72]);
// ibPacket: IB (vmid, address, length) + FENCE (address, seq) + TRAP + END, padded with NO_OP to the ring's 64-dword alignment.
void ibPacket(uint32_t out[64], uint32_t vmid, uint64_t ibMc, uint32_t lengthDw, uint64_t fenceMc, uint32_t seq);
// 5.0 shared offsets: present_flag_0=0, sq.is_enabled=16, sq.queue_mode=17.
// Entire Linux struct is 532 bytes (normal C alignment), mapped as one 4096 B page.
void sharedHeader(uint8_t out[24]);
void ringTestPacket(uint32_t out[64]);
}
