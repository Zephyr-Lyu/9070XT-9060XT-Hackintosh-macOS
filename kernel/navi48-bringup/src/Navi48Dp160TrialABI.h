#pragma once
#include <stdint.h>
// Separate root-only, opt-in bounded trial. op0 copies cached CPU state;
// op1 requires the magic and navi48-dp160-trial=1, once per boot.
// op2 uses a distinct magic and navi48-smu-transport-diag=1; ends after thermal
// sampling, before any DCF, cursor or display mutation. Diagnostic boot mode
// refuses op1. Both operations share the same irreversible per-boot claim.
#define NAVI48_DP160_TRIAL_MAGIC UINT64_C(0x4e34384450313630)
#define NAVI48_DP160_THERMAL_MAGIC UINT64_C(0x4e3438534d553732)
// roadmap-4k160: op 3 = pre-desktop hold (boot-arg navi48-dp160-prehold=1). Report reuse:
// result/phase/firstPhase = n48prehold::Result/Phase; thermal/policy/clock fields as for op 1.
// E2: for op 3, dcfMHz = DCF readback after the 720 floor (0 = no stable readback);
// fixedPolicyMessages/dcfDeepSleepAck as for op 1. 750 accepted only with navi48-dp160-dcf750=1.
#define NAVI48_DP160_PREHOLD_MAGIC UINT64_C(0x4e34385048313630)
// roadmap-4k160: op 4 = desktop 160->60 trial ADOPTING the op 3 hold (no SMU/DAL
// message). Needs navi48-dp160-trial=1, navi48-dp160-prehold=1, the user's
// navi48-dp160-prehold-age-s=<1..1800>, a Held op 3 receipt and diag off.
// Same per-boot claim as op 1/2. phase/firstPhase use n48dp160::Phase (Adopt=26,
// ClockHeld=27, Return60Held=28). When firstPhase==Adopt, modeStep carries the
// n48prehold::Refusal (the transport has not begun, so modeStep is otherwise 0).
#define NAVI48_DP160_PREHELD_MAGIC UINT64_C(0x4e34385048454c44)
// Offline candidate: op5 runs the original preflight/quiesce/capture + clock
// raise, then measured inverse and producer handback. No blank/link/modeset.
// Shares the one-use claim with op1/2/4; it never retries or opens160 itself.
#define NAVI48_DP160_CLOCK_MAGIC UINT64_C(0x4e3438434c4b5254)
// roadmap-4k160 789: op 6 = the op 1 forward path (60 -> 160, measured 160/165, paired, producer resumed)
// that then STAYS live at 160 Hz: result 7 (n48dp160::Result::Live), phase 22 (Live), returnedDesktop 0.
// No Return60 (the return engine is HBR3-only; this machine's boot link is HBR2). Same boot opt-in
// (navi48-dp160-trial=1), same one-use per-boot claim as op 1/2/4/5. The way back to 60 Hz is a restart.
#define NAVI48_DP160_LIVE_MAGIC UINT64_C(0x4e34384c49563136)
// roadmap-4k160 799: op 7 = from the live 160 Hz desktop of op 6 back to the saved 60 Hz boot mode (HBR2 or HBR3), without
// a restart. Readiness is checked read-only first (rc 4 = not ready, nothing changed, may be repeated; the report's
// quiesceStep / quiesceRc then carry the pre / facts masks). Once the return engine starts it is one attempt per boot:
// rc 0 = result 4 (Complete), phase 24, returnedDesktop 1; rc 3 = started and failed (ownership retained);
// rc 5 = refused by the engine's own admission (nothing changed, attempt spent); rc 1 = no live 160 from op 6.
#define NAVI48_DP160_RETURN_MAGIC UINT64_C(0x4e34385245543630)
// roadmap-4k160 824 / 825: op 8 = read-only ROUND STATUS (no magic): after a go and a return, which facts a second 60 -> 160 round
// would adopt are in place (quiesceStep = facts, quiesceRc = wanted; dcn/navi48_dp160_rounds.h).
// roadmap-4k160 826: op 9 = DRY ROUND. From a completed return it walks what a second round's admission and preflight need,
// WITHOUT resetting any transaction object and without touching the display: facts, the source pre-check (our own DMUB hold is not
// "busy"), every frontend pre-check row (the two pipe-3 rows the return leaves are tolerated), the receiver's DPCD (AUX reads), the
// producer owner, and one close / drain / recapture / REOPEN of the HDMI presentation gate (what a round's preflight does first).
// rc 0 = every dry step passed; rc 3 = stopped at step modeStage (n48rounds::DryStep); rc 1 refused (magic / not armed); rc 2 busy.
#define NAVI48_DP160_ROUNDDRY_MAGIC UINT64_C(0x4e343852444e4459)
struct Navi48Dp160TrialReport {
 uint32_t version, size, op, rc;
 uint32_t result, phase, firstPhase, registerStage;
 uint32_t displayPossible, returnedDesktop, thermalReason, thermalSamples;
 uint32_t fixedPolicyPhase, fixedPolicyFault, fixedPolicyMessages, memoryFault;
 uint32_t dcfDeepSleepAck;
 uint32_t uclkMHz, fclkMHz, socMHz, dcfMHz;
 uint32_t edgeC, hotspotC, memoryC, fanRPM, socketW;
 uint32_t mainFrames, hdmiFrames, windowUs;
 uint32_t clockState, clockFault, returnResult, returnPhase;
 uint32_t transportFault, modeError, modeStage, modeStep;
 uint32_t quiesceStep, quiesceRc, lease, generation;
 uint64_t thermalLastUs, thermalUntilUs, policySerial;
};

// roadmap-4k160 E13: selector 30, read-only DP transport readiness (no pause, no hold, no AUX,
// no DMUB command, no register write). Runs the same board/sink identity, the boot-proof register
// rules, DCN segment init and the DMUB probe that DpTransport::begin() requires, then reports.
struct Navi48DpReadinessReport {
 uint32_t version,size,rc,stage;      // rc 0 ready, 1 busy/active, 2 no device, 3 refused (stage says where)
 uint32_t fbCount,romIdentity,factsOk,edidOk;
 uint32_t ruleSet,ruleIndex,ruleOffset,ruleExpected,ruleObserved,ruleMask;
 uint32_t devInit,probe,verdict,dalFw,scratch0,ringMap,inboxWptr,inboxSize,writesAttempted,reserved;
 uint64_t ringAddr,fbBase;
};

