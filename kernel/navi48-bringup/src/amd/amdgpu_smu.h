// PORTED from lemonade-sdk/mac-amdgpu (MIT) dext/amdgpu/amdgpu_smu.h @ 3bdeed2.
// No longer verbatim — see "Deviations from reference" in src/amd/smu_v14_0.cpp
// and the marked blocks below. Keep the reference's names/semantics.
//
//  amdgpu_smu.h — SMU v14_0_3 mailbox interface.
//
//  Ports the SMU mailbox primitives from upstream Linux:
//      drivers/gpu/drm/amd/pm/swsmu/smu_cmn.c
//        smu_cmn_wait_for_response
//        smu_cmn_send_smc_msg_with_param
//        smu_cmn_send_smc_msg
//
//  Pre-requisites that must be true before SMU mailbox is usable:
//      - PSP SOS loaded (psp_load_sos succeeded)
//      - PSP km_ring created (psp_ring_create succeeded)
//      - PMFW (smu_14_0_3.bin) loaded through the PSP by the PSPFwLoad
//        stage — this module assumes that already happened.
//
//  Until PMFW is loaded the SMU silicon doesn't respond to messages.
//  smu_test_message() returns kIOReturnNotReady if MP1 is unresolved
//  and a timeout if SMU never answers.
//
//  Mailbox registers (MP1 BASE_IDX 1 — NOT 0; base 0 routes the writes
//  to a different physical register and the SMU never answers):
//      msg   = regMP1_SMN_C2PMSG_66  (dword 0x0082)
//      param = regMP1_SMN_C2PMSG_82  (dword 0x0092)
//      resp  = regMP1_SMN_C2PMSG_90  (dword 0x009A)
//  Response codes: 1 OK, 0xFF failed, 0xFE unknown, 0xFD prereq, 0xFC busy
//  (amdgpu::SMUResp in amdgpu_ip.h). Identical to the reference.
//

#pragma once

#include <stdint.h>
#include "smu_clock_capture.h"
#include "smu_board_probe.h"
#include "smu_board_series.h"
#include "smu_zero_rpm_probe.h"
#include "smu_zero_rpm_apply.h"
#include "../Navi48BootCaptureGate.h"
#include "smu_704_boot.h"
#include "smu_tools_boot.h"
#include "amdgpu_regs.h"
#include "smu_boot_dpm.h"
#include "smu_early_dal.h"

#include "../Navi48UserClientABI.h"

uint32_t navi48_nvram_u32(const char *name);   // roadmap-4k160 886: Navi48Bringup.cpp (a small decimal number from NVRAM; anything else = 0)
size_t navi48_nvram_text(const char *name, char *out, size_t cap);   // UNI: Navi48Bringup.cpp (raw NVRAM bytes, 0 = absent or too long)

namespace amdgpu {
const n48board::Report *smu_board_boot_record(); // immutable startup RAM only
const n48boardseries::Report *smu_board_boot_series_record(); // immutable mode 2 RAM only
const n48odprobe::Report *smu_zero_rpm_probe_record(); // optional immutable startup table reads
const n48zero::Report *smu_zero_rpm_override_record(); // bounded boot-only Zero RPM change
// roadmap-4k160 886: NVRAM navi48-zero-rpm=1 KEEPS the firmware's Zero RPM for this boot (the tables are read exactly as before, the
// override is not uploaded). smu_zero_rpm_kept() = that happened. smu_zero_rpm_policy() = what this boot's fan policy is, from the boot's
// own qualified table reads: *zeroOn (the firmware stops the fans below its temperatures) and the SMU epoch the reads belong to.
bool smu_zero_rpm_kept();
bool smu_zero_rpm_policy(bool *zeroOn, uint64_t *epoch);
// UNI (18 Nov): the GENERIC fan settings (n48_fan_pure.h): NVRAM navi48-fan-zero = 0 / 1 and navi48-fan-curve = "t:p,t:p,t:p,t:p,t:p".
// Used when a generic switch is set, or when the exact-board Zero RPM switch (navi48-zero-rpm-off=1) finds another board's tables.
// smu_fan_generic_record(): the upload record (nullptr = not attempted); smu_fan_generic_describe(): one line for the registry.
const n48zero::Report *smu_fan_generic_record();
void smu_fan_generic_describe(char *out, size_t cap);
// Private-start ticket required; never a live user-client operation.
bool smu_capture_at_boot(const DeviceContext &,const n48captureboot::Ticket &);
bool smu_copy_boot_capture(n48capture::Report *);
// Shared DAL/PPSMC provenance; increments immediately before first mailbox
// write, including commands whose response later fails or times out.
bool smu_dp_policy_owned(); // persistent DP policy reservation; PPSMC refuses traffic
// (S3 resume) non-zero while the resume runs the ladder again. The card lost every clock / memory floor in the sleep, so the
// two reservations above (taken for the 160 Hz link of this boot) describe nothing in the hardware: both predicates answer "not owned"
// for the ladder only, exactly as they did when the boot ladder ran. Set by smu_resume_rearm(), cleared by smu_resume_done().
extern uint32_t gSmuResumeLadder;
void smu_resume_done();
bool smu_query_probe_owned(); // runtime probe reservation or legacy =1 query; never =2 table failure
bool smu_early_uclk_attempted(); // preserve one-shot state through normal service termination
// 698: CPU-only stop flag for the separate opt-in early DAL diagnostic.
// It blocks later DAL writes on failure, never owns/blocks the PPSMC mailbox.
bool smu_early_dal_blocked();
// 700: immutable boot evidence and private late-query transport. None grants
// clock/policy authority; the runtime query reservation survives this call.
bool smu_early_dal_copy(n48earlydal::Report *);
bool dal_late_dal_sending();
bool smu_late_dal_reserve(const DeviceContext &, uint64_t epoch);
bool smu_late_dal_current(const DeviceContext &, uint64_t epoch);
bool smu_late_dal_write(const DeviceContext &, uint64_t epoch, uint32_t index,
                        uint32_t word, uint32_t reg, uint32_t value, uint64_t deadline);
void smu_late_dal_stop();
// Private same-load capability snapshot. It is not a live clock measurement
// or a firmware-health receipt. current() is CPU-only and nonblocking, also
// usable by display health checks while the DP transaction owns the mailbox.
bool smu_boot_dpm_enabled();
// Transition-only power-notifier admission under existing SmuSeq; no firmware IO.
bool smu_boot_dpm_prepare_transition(const DeviceContext &);
// 690: UCLK hard min set during SMU setup (MHz), 0 if not held.
uint32_t smu_boot_uclk_floor_mhz();
bool smu_boot_uclk_receipt(const DeviceContext&,n48dpmem::BootFloor*);
// 688: the power-notifier state, for logging only.
void smu_boot_dpm_power_report(uint32_t *changed, uint32_t *message, uint32_t *flags,
                               uint32_t *from, uint32_t *to, uint32_t *ignored);
bool smu_boot_dpm_copy(const DeviceContext &, n48dpmem::BootTables *);
bool smu_boot_dpm_current(const DeviceContext &, uint64_t epoch);
// REVIEW 934-BEGIN
// The same question for the HELD DisplayPort owner (dp_memory_capabilities_current): identical, except that the owner's own
// mode-2 VCN reservation is not a foreign SMU owner. Every other consumer keeps smu_boot_dpm_current / smu_query_probe_owned.
bool smu_boot_dpm_current_held(const DeviceContext &, uint64_t epoch);
// REVIEW 934-END
void smu_boot_dpm_invalidate();
void smu_boot_dpm_set_s3_defer(bool defer);
void smu_boot_dpm_s3_sleep_invalidate(uint32_t message);
void smu_boot_dpm_before_dal(uint32_t message, uint32_t param);
uint64_t smu_traffic_serial();
// PPSMC request of the DP owner (identity or UCLK floor; DISPCLK uses DAL).
kern_return_t smu_dp_ppsmc_send(const DeviceContext &dev, uint32_t msgId, uint32_t param,
                                uint64_t budgetUs, uint32_t *outReturn, bool *sent);
void smu_note_traffic();

// Private fixed-query adapter. The DAL owner and the shared sequence must be
// held by the probe coordinator; this is never a generic user mailbox route.
bool dal_ppsmc_probe_sending();
bool dal_ppsmc_table_sending();
kern_return_t smu_ppsmc_probe_query(const DeviceContext &, uint32_t message,
                                  uint32_t param, uint64_t deadline_us,
                                  Navi48PpsmcProbeMessage *,
                                  const Navi48PpsmcProbeMessage *previous);
// Private fixed COMBO readback helpers, used only under the new coordinator's
// exclusive sequence/owner. Address check and copies never program a register.
kern_return_t smu_ppsmc_table_query(const DeviceContext &, uint32_t message,
                                  uint32_t param, uint64_t deadline_us,
                                  Navi48PpsmcProbeMessage *,
                                  const Navi48PpsmcProbeMessage *previous);
uint32_t smu_ppsmc_table_address(const DeviceContext &, Navi48PpsmcTableProbe *);
uint32_t smu_ppsmc_table_copy(const DeviceContext &, Navi48PpsmcTableProbe *,
                            uint8_t *raw);


kern_return_t smu_read_clock_diag(const DeviceContext &dev, Navi48ClockDiag *out);

//
// smu_send_msg_with_param — port of smu_cmn_send_smc_msg_with_param.
// Synchronous. Returns kIOReturnSuccess if SMU responded with OK
// (0x01), kIOReturnDeviceError for other non-zero responses, and
// kIOReturnTimeout if the SMU never answered.
//
//   msgId      — PPSMC message id (PPSMC::TestMessage, etc.)
//   param      — message parameter; 0 for messages that don't use it
//   outReturn  — out param for SMU's reply payload (read from C2PMSG_82
//                after the response is received); nullable
//
kern_return_t smu_send_msg_with_param(const DeviceContext &dev,
                                      uint32_t msgId,
                                      uint32_t param,
                                      uint32_t *outReturn);

//
// smu_send_msg — convenience wrapper, no parameter, no return read.
//
kern_return_t smu_send_msg(const DeviceContext &dev, uint32_t msgId);

// The ONE lock shared by every PPSMC message (smu_send_msg_with_param takes it itself), the
// DAL sender (smu_dal.cpp) and any caller that needs several messages back to back. Recursive for the owning thread. smu_lock_enter()
// returns false only when the lock could not be allocated (nothing is held then; smu_lock_exit must not be called).
bool smu_lock_enter();
bool smu_lock_try_enter();
void smu_lock_exit();
struct SmuTrySeq {
    bool held;
    SmuTrySeq():held(smu_lock_try_enter()){}
    ~SmuTrySeq(){if(held)smu_lock_exit();}
    SmuTrySeq(const SmuTrySeq&)=delete;
    SmuTrySeq&operator=(const SmuTrySeq&)=delete;
};
struct SmuSeq {
    bool held;
    SmuSeq() : held(smu_lock_enter()) {}
    ~SmuSeq() { if (held) smu_lock_exit(); }
    SmuSeq(const SmuSeq &) = delete;
    SmuSeq &operator=(const SmuSeq &) = delete;
};

//
// smu_test_message — port of the basic ping. PPSMC::TestMessage with
// param=0xABCD0001; SMU echoes back param+1. Used to verify the
// mailbox is live before any other SMU traffic.
//
kern_return_t smu_test_message(const DeviceContext &dev,
                               uint32_t *outEcho);

//
// smu_get_version — read SMU PMFW version number.
//
kern_return_t smu_get_version(const DeviceContext &dev, uint32_t *outVer);

// [ADDED here] smu_get_driver_if_version — PPSMC::GetDriverIfVersion.
// The reference inlines this message inside smu_smc_hw_setup; broken
// out so a caller can sanity-check the SMC interface version without
// touching clocks or power. Same message, same param, same traffic.
kern_return_t smu_get_driver_if_version(const DeviceContext &dev,
                                        uint32_t *outVer);

//
// PPSMC IDs for the driver-table transfer protocol. We use these
// to point SMU at a DRAM-resident copy of the SMU driver table so
// the SMU can DMA tool/config tables in and out of our sysmem.
// Subset of smu_v14_0_2_ppsmc.h — full file is per-ASIC.
//
namespace PPSMCTable {
    constexpr uint32_t SetDriverDramAddrHigh = 0x0E;
    constexpr uint32_t SetDriverDramAddrLow  = 0x0F;
    constexpr uint32_t SetToolsDramAddrHigh  = 0x10;
    constexpr uint32_t SetToolsDramAddrLow   = 0x11;
    constexpr uint32_t TransferTableSmu2Dram = 0x12;
    constexpr uint32_t TransferTableDram2Smu = 0x13;
}

// PSP firmware type id for the pptable blob (GFX_FW_TYPE_PPTABLE).
constexpr uint32_t kPSP_FW_TYPE_PPTABLE = 73;

//
// smu_set_driver_dram_addr — point SMU at a DRAM-resident driver
// table buffer. Caller owns a single buffer (e.g. 64 KB, 16 KB-aligned)
// and passes the address the SMU should use.
//
// On the reference (Apple Silicon / Thunderbolt) that is the bus
// address of a DART-mapped IOBufferMemoryDescriptor. Here it is
// whichever address space the caller chose:
//   * VRAM  — an MC address, dev.vramMC(dev.vramBase + offset)
//   * sysmem — amdgpu::SysMem::bus (== physical; no IOMMU on this box)
// smu_smc_hw_setup() below uses VRAM, exactly like the reference.
//
// This is the equivalent of upstream's amdgpu_table_setup flow for
// smu14: see smu_v14_0.c smu_v14_0_set_tool_table_location +
// the driver_pptable / driver_table allocations in init_smc_tables.
// We don't allocate the upstream zoo of tables; we expose the
// primitive and let a future port chunk decide which tables to
// upload via TransferTableDram2Smu.
//
kern_return_t smu_set_driver_dram_addr(const DeviceContext &dev,
                                       uint64_t bus_addr);

// Same shape for the SMU tool (telemetry) DRAM area.
kern_return_t smu_set_tools_dram_addr(const DeviceContext &dev,
                                      uint64_t bus_addr);

//
// smu_transfer_table_dram_to_smu — instruct SMU to consume the
// driver table at the current DRAM addr. `table_id` is the SMU's
// internal table index (asic-specific subset of `SMU_TABLE_*`).
//
kern_return_t smu_transfer_table_dram_to_smu(const DeviceContext &dev,
                                             uint32_t table_id);

//
// smu_transfer_table_smu_to_dram — opposite direction. SMU writes
// the current table contents into our DRAM buffer (telemetry
// snapshots, OD readback, etc.).
//
kern_return_t smu_transfer_table_smu_to_dram(const DeviceContext &dev,
                                             uint32_t table_id);

// ---------------------------------------------------------------------
// SMU driver_table staging area (VRAM).
//
// The table uses a fixed slot distinct from PSP firmware staging and the
// general allocation arena. Offsets below are relative to dev.vramBase:
//
//   dev.vramBase + 0x0E00000 .. + 0x0E10000   (64 KB, = +14 MiB)
//
// PSP fw_buf occupies +0x1000000 .. +0x1800000 (16..24 MiB), and the
// allocation arena begins at +0x1800000. The table is below both and
// does not overlap them. This is a transfer staging buffer, not proof
// that firmware-internal DPM tables have been populated or are ready.
// ---------------------------------------------------------------------
constexpr uint64_t kSMUDriverTableVRAMOffset = 0x0E00000;   // from dev.vramBase
constexpr uint64_t kSMUDriverTableSize       = 0x10000;     // 64 KB
// Optional PMSTATUSLOG: [+0x0e10000,+0x0e29000), 100 KiB, never part of the
// general VRAM allocator (which begins at +24 MiB). Once handed to firmware,
// this fixed reservation is not freed/reused, even on a partial-address error.
static_assert(n48smutools::Offset == kSMUDriverTableVRAMOffset + kSMUDriverTableSize,
              "tools must start after the driver transfer table");

// MC address of the fixed driver_table slot (0 if the context has no
// VRAM geometry or the slot falls outside the mapped aperture).
uint64_t smu_driver_table_mc(const DeviceContext &dev);

// CPU-only PSP snapshot from the already-existing pre-SMU runtime DB read.
// Linux skips allowed-mask setters for an observed nonzero SCPM status.
// Unknown enum values retain that nonzero predicate; they are not decoded
// as authenticated/enabled successfully, or used as a DPM readiness receipt.
struct SmuScpmPolicy {
    bool entryRead { false };
    uint32_t rawStatus { 0 };
    bool skipAllowedMaskWrites() const { return entryRead && rawStatus != 0u; }
};

//
// smu_smc_hw_setup — metadata preflight for smu_v14_0_3 / Navi 48.
// Requires a responsive PMFW mailbox and a known cached SCPM policy.
// Unknown policy returns NotReady; interface errors propagate and unsupported
// or mismatched interfaces (including 0x33) return Unsupported.
//
// No qualified board COMBO, fan/thermal policy or host shutdown path exists yet.
// After preflight this function returns NotReady BEFORE table lookup/clearing,
// address programming, PPTable/calibration, feature or power-policy commands.
// It invalidates host provenance/telemetry and never publishes online.
// driver_table_mc and the version arguments remain source-compatible metadata;
// an explicit address or acknowledged query does not bypass the refusal.
// This is not a thermal-ready initializer or permission for a live GPU trial.
//
kern_return_t smu_smc_hw_setup(DeviceContext &dev, const SmuScpmPolicy &scpm,
                               uint64_t driver_table_mc = 0,
                               uint32_t pmfwVersion = 0, uint32_t driverIfVersion = 0);

// [ADDED here] smu_hw_init — the SMU IP-block hw_init, i.e. the body of
// `case BringupStage::SMUInit` in the reference's amdgpu_init.cpp:785.
// That file is not ported yet, so the stage lives here:
//     1. smu_test_message()            — mailbox ping (fatal)
//     2. smu_get_version()             — PMFW version (errors propagate)
//     3. smu_get_driver_if_version()   — SMC IF version (errors propagate)
//     4. smu_smc_hw_setup()            — only when runSmcHwSetup
//     5. dev.smuOnline = true          — only after requested work succeeds
//
// Steps 1-3 are read-only as far as the GPU's power state is concerned
// (they only poke the mailbox, exactly like Navi48Bringup::surveySMU).
// Step 4 has a separate private-start IF33/704 compatibility scope.
// Without that scope the generic full-setup path refuses; it is not an enable
// switch. All failures propagate. Basic success means mailbox liveness only,
// not thermal readiness. `runSmcHwSetup` remains an explicit caller choice.
kern_return_t smu_hw_init(DeviceContext &dev, bool runSmcHwSetup,
                         const SmuScpmPolicy &scpm);

// [ADDED here] Feature control + clock clamps. These live in the
// reference's user-client (dext/MacAMDGPU.cpp, selectors 33 and 40)
// rather than in smu_v14_0.cpp; this kext has no user client, so the
// PMFW-facing halves are ported here unchanged.

// PPSMC::DisableAllSmuFeatures — park DPM. The reference uses this to
// drop the fan after EnableAllSmuFeatures pins it to max (no chip-
// specific fan curve is uploaded). Reverse by re-running smc_hw_setup.
kern_return_t smu_disable_all_features(const DeviceContext &dev);

// PPSMC::SetSoftMax/SetSoftMinByFreq on one PPCLK domain.
// param = (clk_id << 16) | freq_mhz, per upstream
// smu_v14_0_set_soft_freq_limited_range (smu_v14_0.c:1099).
// max_mhz == 0 skips the max side (reference semantics: "leave max
// alone"); min is always sent, because 0 there is the meaningful
// "unclamp the lower bound". 0xFFFF means "PMFW picks". Max is sent
// before min, as upstream does.
kern_return_t smu_set_soft_freq_range(const DeviceContext &dev,
                                      uint32_t clk_id,
                                      uint32_t min_mhz,
                                      uint32_t max_mhz);

// Coarse power states, values and GFXCLK clamp pairs copied from the
// reference's kMacAMDGPUPowerState* handler (MacAMDGPU.cpp:1608).
namespace SMUPowerState {
    constexpr uint32_t Auto    = 0;   // min 0,    max PMFW-pick
    constexpr uint32_t Low     = 1;   // min 0,    max 200 MHz
    constexpr uint32_t Nominal = 2;   // same as Auto
    constexpr uint32_t High    = 3;   // min 1500 MHz, max untouched
    constexpr uint32_t Peak    = 4;   // min = max = 2400 MHz
}

// *** DANGER *** moves real GFX clocks. See smu_smc_hw_setup's note.
kern_return_t smu_set_power_state(const DeviceContext &dev, uint32_t state);
// Cached, generation-bound acknowledgement of the private boot-only GFX
// maximum request. Zero means no valid receipt; this is not a measured clock
// or temperature, and performs no hardware IO.
uint32_t smu_boot_idle_clamp_mhz(const DeviceContext &dev);
// roadmap-4k160 891: the boot's GFX maximum request can be WAIVED (NVRAM navi48-gfxmax=1, latched at the start of start()): the private
// setup then sends no SetSoftMaxByFreq(200) and the firmware picks the GFX clock by load, as on every other system. Until 890 the clock
// stayed at the firmware's 500 MHz floor for the whole boot (measured 12 Nov: 497..500 MHz at 100 % activity, 0.64 V) and the desktop ran
// at a fraction of the card's speed. smu_boot_clamp_waive is called once, before the ladder; _waived is the generation-bound record that
// this boot's setup really ran without the request (no hardware IO).
void smu_boot_clamp_waive(bool on);
// 906: a soft MINIMUM for the GFX clock (MHz; 0 = none), set once before the ladder; sent only when the maximum is waived.
void smu_boot_gfx_min(uint32_t mhz);
void smu_boot_fclk_min(uint32_t mhz);   // REVIEW 958: NVRAM navi48-fclkmin (kernel_smu_704_boot.inc)
// 908: power the JPEG and VCN blocks down at boot (NVRAM navi48-mmoff=1), set once before the ladder. acked: bit 0 JPEG, bit 1 VCN.
void smu_boot_mm_off(bool on);
void smu_boot_vcn_on(bool on);            // 912: one PowerUpVcn (instance 0) in the boot sequence, for VCN stage 3
uint32_t smu_boot_vcn_on_acked();
void smu_boot_vcn_hook(void (*fn)(void *),void *ctx);   // 913: runs between the PowerUpVcn and the PowerDownVcn of the boot sequence
uint32_t smu_boot_vcn_off_acked();
uint32_t smu_boot_vcn_on_response();
bool smu_boot_mm_off_requested();
uint32_t smu_boot_mm_off_acked();
uint32_t smu_boot_mm_off_responses();
uint32_t smu_boot_gfx_min_requested();
uint32_t smu_boot_gfx_min_acked();
uint32_t smu_boot_gfx_min_response();
uint32_t smu_boot_fclk_min_requested();
uint32_t smu_boot_fclk_min_acked();
uint32_t smu_boot_fclk_min_response();
// RX 9060 XT only, NVRAM navi48-n44mem (bit 0 UCLK, bit 1 FCLK): hard minimum at the table maximum, set once before the ladder
void smu_boot_n44_mem_floor(uint32_t bits);
uint32_t smu_boot_n44_mem_floor_requested();
uint32_t smu_boot_n44_mem_floor_mhz(uint32_t i);        // i: 0 UCLK, 1 FCLK; acknowledged MHz (0 = not)
uint32_t smu_boot_n44_mem_floor_max(uint32_t i);        // the table maximum the firmware reported
uint32_t smu_boot_n44_mem_floor_response(uint32_t i);
// RX 9060 XT only, NVRAM navi48-n44disp (1 = display clock ranges asked, 2 = and a 600 MHz hard minimum of DISPCLK / DPPCLK)
void smu_boot_n44_disp_trial(uint32_t v);
uint32_t smu_boot_n44_disp_trial_requested();
void smu_boot_n44_disp_want(uint32_t mhz);             // The DAL floor asked, 600 .. 750 MHz (default 600)
uint32_t smu_boot_n44_disp_want_mhz();
uint32_t smu_boot_n44_disp_min(uint32_t i);             // i: 0 DISPCLK, 1 DPPCLK
uint32_t smu_boot_n44_disp_max(uint32_t i);
uint32_t smu_boot_n44_disp_held(uint32_t i);
uint32_t smu_boot_n44_disp_response(uint32_t i);
void smu_boot_n44_dal_report(char *out,size_t size);   // The DAL mailbox half of the trial (kernel_smu_704_boot.inc)
bool smu_boot_idle_clamp_waived(const DeviceContext &dev);
// 892: "this boot's GFX clock policy is the known one": the 200 MHz maximum was acknowledged, or it was waived on purpose. Every check that
// used to require the acknowledgement asks this instead (891 changed only the sample's rule and the 160 Hz operation stopped at its
// baseline: two of those checks still demanded 200).
bool smu_boot_clock_policy_known(const DeviceContext &dev);

//=====================================================================
//  Telemetry — the SMU metrics table
//=====================================================================
//
// PMFW keeps a metrics snapshot internally and DMAs it into the driver
// table on request: TransferTableSmu2Dram with table id TABLE_SMU_METRICS.
// Our driver table already lives in VRAM at kSMUDriverTableVRAMOffset and
// smu_smc_hw_setup has already told the SMU where it is, so reading
// telemetry is one message plus a copy back.
//
// THE LAYOUT BELOW IS A BINARY CONTRACT WITH THE FIRMWARE. It mirrors
// SmuMetrics_t from smu14_driver_if_v14_0.h, which is versioned: the ppt
// driver pins SMU14_DRIVER_IF_VERSION_SMU_V14_0_2 = 0x2E. If the PMFW on
// the card reports a different interface version, compatibility is unknown.
// smu_read_metrics preserves that distinction with layout_verified=false;
// plausible values alone do not establish the layout or authorize clock use.
constexpr uint32_t kSMUTableMetrics        = 5;      // TABLE_SMU_METRICS
constexpr uint32_t kSMUDriverIfVersion_14_0_2 = 0x2E;
constexpr uint32_t kSMUPpClkCount   = 11;   // PPCLK_COUNT
constexpr uint32_t kSMUSviPlaneCount = 4;   // SVI_PLANE_COUNT
constexpr uint32_t kSMUTempCount    = 12;   // TEMP_COUNT
constexpr uint32_t kSMUThrottlerCount = 21; // THROTTLER_COUNT
constexpr uint32_t kSMUD3HotCount   = 4;    // D3HOT_SEQUENCE_COUNT

// PPCLK_e indices into CurrClock[].
namespace SMUClk {
    constexpr uint32_t GFXCLK = 0, SOCCLK = 1, UCLK = 2, FCLK = 3,
                       DCLK_0 = 4, VCLK_0 = 5, DISPCLK = 6, DPPCLK = 7,
                       DPREFCLK = 8, DCFCLK = 9, DTBCLK = 10;
}
// TEMP_e indices into AvgTemperature[].
namespace SMUTemp {
    constexpr uint32_t EDGE = 0, HOTSPOT = 1, HOTSPOT_GFX = 2, HOTSPOT_SOC = 3,
                       MEM = 4, VR_GFX = 5, VR_SOC = 6, VR_MEM0 = 7,
                       VR_MEM1 = 8, LIQUID0 = 9, LIQUID1 = 10, PLX = 11;
}

struct SmuMetrics {
    uint32_t CurrClock[kSMUPpClkCount];
    uint16_t AverageGfxclkFrequencyTarget;
    uint16_t AverageGfxclkFrequencyPreDs;
    uint16_t AverageGfxclkFrequencyPostDs;
    uint16_t AverageFclkFrequencyPreDs;
    uint16_t AverageFclkFrequencyPostDs;
    uint16_t AverageMemclkFrequencyPreDs;
    uint16_t AverageMemclkFrequencyPostDs;
    uint16_t AverageVclk0Frequency;
    uint16_t AverageDclk0Frequency;
    uint16_t AverageVclk1Frequency;
    uint16_t AverageDclk1Frequency;
    uint16_t AveragePCIeBusy;
    uint16_t dGPU_W_MAX;
    uint16_t padding;
    uint16_t MovingAverage[16];        // Target..Padding, see the header
    uint32_t MetricsCounter;
    uint16_t AvgVoltage[kSMUSviPlaneCount];
    uint16_t AvgCurrent[kSMUSviPlaneCount];
    uint16_t AverageGfxActivity;
    uint16_t AverageUclkActivity;
    uint16_t AverageVcn0ActivityPercentage;
    uint16_t Vcn1ActivityPercentage;
    uint32_t EnergyAccumulator;
    uint16_t AverageSocketPower;
    uint16_t AverageTotalBoardPower;
    uint16_t AvgTemperature[kSMUTempCount];
    uint16_t AvgTemperatureFanIntake;
    uint8_t  PcieRate;
    uint8_t  PcieWidth;
    uint8_t  AvgFanPwm;
    uint8_t  Padding[1];
    uint16_t AvgFanRpm;
    uint8_t  ThrottlingPercentage[kSMUThrottlerCount];
    uint8_t  VmaxThrottlingPercentage;
    uint8_t  padding1[2];
    uint32_t D3HotEntryCountPerMode[kSMUD3HotCount];
    uint32_t D3HotExitCountPerMode[kSMUD3HotCount];
    uint32_t ArmMsgReceivedCountPerMode[kSMUD3HotCount];
    uint16_t ApuSTAPMSmartShiftLimit;
    uint16_t ApuSTAPMLimit;
    uint16_t AvgApuSocketPower;
    uint16_t AverageUclkActivity_MAX;
    uint32_t PublicSerialNumberLower;
    uint32_t PublicSerialNumberUpper;
};
static_assert(sizeof(SmuMetrics) == 260, "SmuMetrics must match SmuMetrics_t");

// The PMFW on this card reports driver-interface version 0x33, while upstream
// Linux pins 0x2E for both SMU 14.0.2 and 14.0.3 (smu_v14_0_2_ppt.c handles
// both) in the pinned reference. The struct above matches that 0x2E layout;
// this does not establish compatibility with 0x33. Independently cross-checked
// display clock words do not validate other members or operating bounds.
//
// Unknown layouts are rejected BEFORE table transfer. A known layout still
// requires a nonzero, plausible sample. These flags do not establish sample
// absolute sensor age, board-specific limits or thermal readiness.
struct SmuMetricsResult {
    SmuMetrics metrics;
    uint32_t   if_version;        // what PMFW reported
    bool       layout_verified;   // if_version == kSMUDriverIfVersion_14_0_2
    bool       values_plausible;  // published sample passed plausibility checks
    bool       counter_advanced;  // coherent progress within an active host lifecycle
};

// Serialize a supported-ABI request/copy and reject invalid samples.
// First sample is baseline-only; repeats, regressions/wrap and torn copies fail.
// Counter advancement does not establish absolute sensor age or thermal safety.
kern_return_t smu_read_metrics(const DeviceContext &dev, SmuMetricsResult *out);

// CPU-only lifecycle fence; no lock, hardware operation or automatic recovery.
// Saturation is terminal. Only explicit successful init activates a new epoch.
void smu_metrics_invalidate(DeviceContext &dev);

// Summary into the driver log, including the layout caveat and a raw hex dump
// of the first 128 bytes so the offsets can be checked by eye.
void smu_log_metrics(const SmuMetricsResult &r);

} // namespace amdgpu
