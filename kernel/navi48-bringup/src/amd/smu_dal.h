//
//  smu_dal.h - native step S2-DISPCLK (kext 0.0.604): the DAL mailbox sender and the named experiment steps E1b / E2 / E3 / E4 of
//  an internal design note. Default OFF: nothing is sent unless the boot-arg navi48-dalsmc=<1..4> is present AND the boot is a
//  native boot (navi48-native=1 accepted) whose S1b self-test reported POSITIVE PASS, and the only caller is the N48N selector 15
//  (Navi48NativeClient -> n1c_dal_step) on a user-client thread: never the interrupt handler, never under a display lock.
//
#pragma once
#include <stdint.h>
#include "../Navi48NativeABI.h"
#include "../Navi48UserClientABI.h"
#include "amdgpu_regs.h"
#include "smu_dal_pure.h"
#include "smu_dp_clock.h"
#include "smu_dp_memory.h"

namespace amdgpu {

// Selector22 reasons. Zero is success/idle; every refusal remains query-only.
enum class PpsmcProbeReason : uint32_t {
 None=0, OptIn=1, Gate=2, Device=3, Owner=4, ModeBusy=5, NoLock=6,
 Mailbox=7, Deadline=8, Transport=9, Identity=10, Feature=11,
 Descriptor=12, Interference=13
};
IOReturn dal_ppsmc_uclk_probe(const DeviceContext &, uint32_t op,
                            Navi48PpsmcUclkProbe *);
IOReturn dal_ppsmc_table_probe(const DeviceContext &, uint32_t op,
                             Navi48PpsmcTableProbe *);
IOReturn dal_ppsmc_table_chunk(uint32_t offset, void *out, size_t size);
// Selector24: separate once-per-boot six-query diagnostic. Op0 is RAM-only;
// repeated op1 returns its immutable receipt. Never qualifies E1b or DP clocks.
IOReturn dal_late_dal_probe(const DeviceContext &, uint32_t op, Navi48LateDalProbe *);

// One DAL message, as the sender saw it (all filled even on a refusal). rc = the IOReturn the sender returns.
struct DalMsg {
    uint32_t rc;
    uint32_t refuse;     // n48dal::Refuse: non-zero = NOTHING was sent
    uint32_t preResp;    // RESP as found before the send
    uint32_t resp;       // RESP after (0 = timeout)
    uint32_t arg;        // ARG after (the output of the message)
    uint32_t us;         // send-to-reply time
};

// The gate every send needs: native boot + S1b POSITIVE PASS, and the boot-arg level in 1..4 (else 0).
uint32_t dal_gated_level();
IOReturn dal_read_dpm_diag(const DeviceContext &dev, Navi48DpmDiag *out);

// The only DAL sender. Checks the allowlist first (pure, smu_dal_pure.h), refuses when RESP == 0 before sending, takes the shared mailbox
// lock (smu_lock_enter), waits at most 500 ms for the reply with IOSleep, and logs one line. Returns kIOReturnSuccess only for RESP == 1.
kern_return_t smu_dal_send(const DeviceContext &dev, uint32_t msg, uint32_t param, DalMsg *m);

// True while a DAL STEP runs (owner 1; the mode trial refuses to start then; 0.0.605). 0.0.607: a clock hold (owner 2) does NOT count - it belongs to the mode trial that holds it.
bool dal_busy();
// Internal HDMI lease reservation; no command is sent. Excludes DAL and holds.
bool dal_hdmi_acquire(uint32_t token);
bool dal_hdmi_owned(uint32_t token);
bool dal_hdmi_release(uint32_t token);

// Private DP owner only; no public query selector or startup hook. Qualify
// sends fresh identity/status requests with an OPEN HDMI reservation. With
// early-uclk=2 it uses private, generation-valid boot capability tables;
// otherwise the legacy path queries tables in the current transaction. It
// retains that same mailbox token after any sent request, including failure.
// Acquire sends only policy after mutation mark and producer ACK/drain, using
// the fresh same-token/serial/deadline-bound qualification. Boot capabilities
// alone never earn that receipt. No historical files or queries after stopping
// presentation; no automatic restoration.
bool smu_s3_finish_display_notice(const DeviceContext &);
uint32_t dal_dp_memory_owner_raw();   // the token that holds the DP memory policy, 0 = nobody
void smu_s3_dp_policy_reset();      // (S3 resume) memory hold / owner / fixed policy back to a fresh boot
void smu_s3_dp_thermal_reset();     // 0.1.55
bool dal_dp_memory_qualify(DeviceContext &,uint32_t token,n48dpmem::State *report,uint64_t deadlineUs);
bool dal_dp_memory_ready(uint32_t token); // CPU-owned receipt only, no firmware IO
bool dal_dp_memory_held_ready(uint32_t token); // 689: floor held, CPU-only check
bool dal_dp_memory_acquire(DeviceContext &,uint32_t token,n48dpmem::State *report,uint64_t deadlineUs=UINT64_MAX);
n48dpclock::Qualification dal_dp_clock_preflight(DeviceContext &,uint32_t token);
uint32_t dal_dp_clock_raise(DeviceContext &,uint32_t token,bool qualified,n48dpclock::Report *,uint64_t deadlineUs=UINT64_MAX);
uint32_t dal_dp_clock_manual_release(DeviceContext &,uint32_t token,bool verified60,n48dpclock::Report *);
uint32_t dal_dp_clock_manual_release_until(DeviceContext &,uint32_t token,bool verified60,n48dpclock::Report *,uint64_t deadlineUs);
bool dal_dp_clock_held(uint32_t token);

// 0.0.607, P4: the clock hold of the mode trial's row 120. All three sleep and wait on the PMFW: trial thread,
// `dcnmode 0` and the kext stop only - never the watchdog, never under a display lock.
uint32_t dal_hold_pre();                       // n48dal::HoldPre: 0 = a hold may start now (native + S1b, navi48-dalsmc=4, E1b done this boot, latch clear, state IDLE / RELEASED, owner idle)
uint32_t dal_hold_state();                     // n48dal::HoldSt
uint32_t dal_hold_raise(DeviceContext &dev, uint32_t needDispKhz, uint32_t needDppKhz, n48dal::HoldRep *rep, n48dal::Decoded *after);   // n48dal::HoldRc (0 = HELD)
uint32_t dal_hold_release(DeviceContext &dev, bool restoreBad, n48dal::HoldRep *rep);   // n48dal::RelRc (0 = RELEASED); restoreBad never releases

// Run one experiment step (1 E1b, 2 E2, 3 E3, 4 E4). Always fills *out; the return value is Success unless the arguments are malformed.
// Sleeps (up to ~65 s for E4). One step at a time: a second concurrent call answers DENIED.
IOReturn dal_run_step(DeviceContext &dev, uint32_t step, n48n_dal_result *out);

}  // namespace amdgpu
