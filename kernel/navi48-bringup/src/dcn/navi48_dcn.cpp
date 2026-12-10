// DP51-BEGIN
#include "dp51_policy.h"
// DP51-END
// VCN50-BEGIN
#include "../amd/vcn50.h"
// VCN50-END
// VCN45-BEGIN
#include "amd/psp_owner.h"
// VCN45-END
//
//  navi48_dcn.cpp — the kext side of Track D stage 1: our own DCN 4.1 display control.
//
//  Three jobs, and nothing else:
//    1. arm the DCN 4.1 layer (src/dcn41) against the DMU segment bases THIS card's IP
//       discovery table reports, with the write allowlist armed against the same bases;
//    2. classify, acknowledge and count DCE interrupts out of our IH ring (T2-VBL);
//    3. answer the two read-mostly verbs `dcnstate` and `dcnvbl`.
//
//  SAFETY. The only path from this file to a register write is dcn_wreg(), and dcn_wreg()
//  calls dcn41_allow_write() first and returns without touching hardware on false. There
//  is no second path: the dcn41 layer holds no pointer to the card, only this callback.
//  The allowlist refuses everything outside the explicit DCN 4.1 display ranges, and
//  refuses the SMN indirect windows and the named SMU/PSP/SMUIO blocks before it even
//  consults those ranges (src/dcn41/dcn41_allow.h). Nothing in this file reaches power,
//  voltage, clock-limit or firmware-ROM state, and T2 writes exactly one field:
//  OTG_GLOBAL_SYNC_STATUS's interrupt enable/ack bits on the lit OTG.
//
// VCN43-BEGIN
#include "../amd/vcn_runtime.h"
#include "../amd/card_profile.h"   // Amdgpu::tester_desktop()
// VCN43-END
// HDMI47-BEGIN
#include "navi48_hdmiretime.h"
// HDMI47-END
#include "navi48_dcn.hpp"
#include "../Navi48MainRates.h"
// HDMI40-BEGIN
#include "navi48_hdmiedid.hpp"
#include "navi48_hdmiedid_flow.h"
// HDMI40-END
#include "navi48_first_fault.h"
#include "navi48_topology_gate.h"
#include "navi48_display_ownership.h"
#include "../amd/display_memory_observer.h"
#include "navi48_hdmi_fw_stage.h"
#include "navi48_rx4_executor.hpp"
#include "navi48_hdmi_trial_gate.h"
#include "navi48_hdmi_rate_gate.h"
#include "navi48_scdc_transport.h"
#include "Navi48Bringup.hpp"
#include "Navi48DpSnapshotCopy.h"
#include "ipdiscovery.hpp"
#include "amd/amdgpu_regs.h"
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceTreeSupport.h>   // gIODTPlane: the NVRAM switch of a main move (navi48_mainmove.inc)
#include <sys/vnode.h>                   // the main move's trace file (navi48_mainmove.inc)
#include <sys/fcntl.h>
#include <sys/mount.h>
#include <kern/clock.h>
#include <IOKit/graphics/IOFramebuffer.h> // read-only same-PCI boot cursor prerequisite
#include <kern/clock.h>
#include <kern/thread.h>            // kernel_thread_start, the scanout watchdog (the kext's established out-of-lock deferral)
#include <libkern/OSAtomic.h>
#include <pexpert/pexpert.h>         // PE_parse_boot_argn (navi48-row120)
#include "amd/navi48_dp_shared_clock_binding.h"
#include "amd/navi48_dp_dto_io.hpp"
#include "navi48_dp_abort.h"
#include "amd/smu_dp_thermal_api.h"
#include "navi48_dp160_coordinator.h"
#include "amd/smu_dal.h"            // Amdgpu::dal_busy() - the mode trial and the DAL step refuse each other
#include "amd/native_s1b.h"         // native_s1b_state() - the scanout path exists on native boots only
#include "amd/native_s1c.h"         // (M4c) amdgpu::n1c_d2_alloc / n1c_d2_free - the two monitor B scanout buffers, allocated and freed under the native client lock
#include "Navi48NativeABI.h"        // N48n_scan_query / n48n_scan_status (filled here)
#include "navi48_dp_scan_hold.h"
#include "navi48_dp160_rounds.h"   // (D1b-2) the round re-arm rules (pure)
#include "navi48_engine_view_pure.h"   // option 4: the engine view (connector + pipe exchange)
#include "navi48_dp2_engine_rows_pure.h"   // option 4 (4b): the 4K's high rates as rows of the second display
#include "navi48_dp2_engine_producer_pure.h"   // option 4 (4c): instance 1 as the engine's producer
#include "navi48_dp_pair_runtime.h"
#include "navi48_dp_scan_return.h"
#include "../Navi48FbWriters.h"
#include "../Navi48DpCursor.h"
#include "../Navi48DpMode.h"
#include "../Navi48DpMode2.h"
#include "../Navi48DpWant.h"         // (A1b) the mode macOS selected -> return / round
#include <kern/thread_call.h>
#include <libkern/c++/OSIterator.h>
#include <libkern/c++/OSSymbol.h>
extern bool navi48_legacy_scanout_mapping_issued();
#include "navi48_hdmi_vbl_clock.h"       // roadmap-4k160 794
#include "../Navi48DpTimingKeys.h"         // roadmap-4k160 795
#include "navi48_dp_linktest_pure.h"     // The DP 4K120 link test (navi48_dp_linktest.inc)
#include "navi48_dp120_coordinator.h"
#include "navi48_dp_clock_probe.h" // 699: isolated pre-pause clock-only diagnostic
#include "navi48_dp_dsc_preflight.h"
#include "dcn41_dp_profile60.h"
#include "dcn41_dp_hdr.h"          // HDR static metadata SDP
#include "Navi48DpHdr.h"           // RDNA4FB's HDR answer
#include "Navi48DpVrr.h"           // RDNA4FB's Variable-mode answer
#include "../Navi48UserClientABI.h"
#include "../Navi48DmubPsp.h"    // 851 (N3): the boot transition calls D2 / D3 itself
#include "../Navi48DmubBoot.h"
extern "C" {
#include "dcn41_dp_secondary.h"   // 852 (H2): the mode-switch profiles' second-display rows
}
// 869: the headers below are C++ (namespaces, templates); 853 .. 868 had them inside the block above by accident (harmless then: inline functions only)
#include "navi48_dp2_pure.h"   // (C3, M-A) the pure half of the second DisplayPort link (+ ../Navi48Dp2ABI.h)
#include "navi48_dp2_rate_pure.h"   // (C3 S2b) the step list of a refresh-rate change of the second DisplayPort display
#include "navi48_main_depth_pure.h"   // What the main display's link carries at the stream's real depth
#include "navi48_dp2_hotplug_pure.h"   // The hot-plug watcher's decisions
#include "navi48_dp2_modes_pure.h"   // (S3b) the second display's mode table from its EDID
#include "navi48_mainmove_pure.h"   // H-B
#include "navi48_dp2_live_pure.h"   // live swap, stage L2
#include "navi48_dp2_idle_pure.h"      // hp1: the second display's slot without a display at boot
#include "navi48_dp2_hdmi_pure.h"     // hp2: the slot's HDMI row
#include "navi48_dp2_hdmi_rate_pure.h" // hp3: its rate change
#include "navi48_dp2_hdmic_pure.h"     // The HdmiC adoption
#include "navi48_hpd_observe_pure.h"   // hp1: the hot-plug lines of all four connectors, observed (ring log + Navi48,HotplugSeen)
#include "n48dml.h"   // (S3a) the display model (../dml), plain C behind extern "C"
#include "../Navi48AuxOwner.h"
#include "edidaux.hpp"          // (C3 S2) RDNA4FB's E-DDC session over DP AUX (pure), used for the second link's EDID
#include "navi48_coldplan_table.h"   // The recorded cold plan (navi48_coldlight.inc)
#include "navi48_bootcap.h"          // The boot capture the cold light reads
#include "navi48_roleswap_pure.h"     // The role swap: the DIG2 cold plan and its decision (navi48_coldlight.inc)
#include "navi48_scanout_pure.h"    // The decisions (host-tested)
#include "amd/native_disp_pure.h"     // (V1) vbl_period_ns / vbl_delay_ns (the vblank timing sample)
#include "amd/native_disp.h"          // N48m6_latched_on (the scan_query flag)
#include "navi48_modetrial_pure.h"   // (native S2d) the timed mode trial - decisions AND sequences, host-tested through a Hw interface
#include "Navi48DisplayOps.h"          // The monitor B's mode constants (fbEdid reads blocks 0 and 1 over DDC line 3)

extern "C" {
#include "dcn41.h"
#include "dcn41_allow.h"
#include "dcn41_otg_timing.h"
#include "dcn41_modes.h"      // build 0.0.514 B2: the sink's EDID timings (pixel clock, porches) for liveRaster
}
#include "navi48_liveraster.h"   // The read-only raster device (no bind dependency)
#include "navi48_dispread_flow.h"   // The sequences of ddcread / dmubring / dispcensus (host-tested over fake engines)
#include "navi48_dmubcmd_flow.h"     // (M2/M3) the sequences of dmubsend / dmubmode / dmubctx (host-tested over a fake DMUB)
#include "navi48_scanx_flow.h"       // (M6 Stage 1b) the sequences of instance 2's scanout (host-tested over a fake HUBP2)
#include "navi48_hdmi_lease.h"
#include "navi48_hdmi_dmub.h"
#include "navi48_hdmi_measure.h"
#include "navi48_hdmi_buffers.h"
#include "navi48_hdmi_fifo.h"
#include "navi48_hdmi_packet_state.h"
#include "navi48_hdmi_route.h"
#include "navi48_hdmi_registers.h"
#include "navi48_hdmi_boot_latch.h"   // login-window HDMI trial: known HUBP0 boot latch policy
#include "navi48_prehold_owner.h"      // roadmap-4k160 Option A: single HDMI/DAL owner
#include "navi48_dp160_prehold.h"       // roadmap-4k160: pre-desktop hold sequencer + receipt
#include "../amd/n48_foreign_clock_pure.h"   // roadmap-4k160 880
#include "../Navi48ThermalABI.h"   // roadmap-4k160 885: the temperature / fan reading (selector 35)
#include "navi48_pstate_watch.h"        // roadmap-4k160 E5: read-only p-state/DMUB/mailbox watch
#include "navi48_dp_dto_io.hpp"         // roadmap-4k160: n48shared::Registers readback
#include "navi48_ufclear_pure.h"      // Verb 109 `ufclear` (the OPTC underflow clear strobe, ODM0 / ODM2 only)
#include "navi48_disp2_flow.h"       // (M4d) the sequence of `disp2 timing|connect|off|status` (host-tested over a register-file model with the real allowlist)
extern "C" {
#include "dcn41_dmub.h"             // Dcn41_dmub_probe (reads only)
}

IOService *navi48_bringup_service(void);   // Navi48Bringup.cpp (cursorCmRoundBegin publishes Navi48,CursorCmHold)
namespace {
// Admission only: no engine lock is held by this barrier. Never exposed to user selectors.
n48hdmilease::Gate gHdmiLease;
// VCN55-BEGIN
// Pipe-1 structural operations drain before VCN; presents stay open.
// This is a real independent mutation lease, bound to native owner + scan gen.
n48hdmilease::Gate gV55Pipe1Mutators;
static uint32_t gV55SecondaryToken=0;
// VCN55-END
n48topology::Gate gDisplayTopology;

// How many DCE IH entries we log verbatim per enable. Counting is not witnessing, so the
// first few are kept in full; after that only the counters move (a 60 Hz source would
// otherwise write 60 lines a second into a 2 MiB ring).
constexpr uint32_t kDceLogBudget = 12;

// Storm guard. A source we enabled must never be able to spin the work loop indefinitely:
// past this many entries since the enable, the handler disables it itself and says so. At
// the expected 60 Hz this is 55 minutes; at any storm rate it trips in well under a second.
constexpr uint64_t kDceStormCap = 200000;

// The first REAL timing change: how many lines to add to OTG_V_TOTAL. Compiled in, not caller-chosen.
// 1481 -> 1501 lines takes the lit output from 59.951 Hz to 59.152 Hz. Chosen because:
//   * only v_total moves, so h_total and the pixel clock are untouched and the HORIZONTAL line rate
//     stays 88.79 kHz - the DP link, its symbol clock and the PHY see no change whatsoever;
//   * the active area is untouched (the guard in dcn41_otg_timing_adjust_v_total refuses anything
//     that would collide with the vertical blank start);
//   * 59.152 Hz is well inside the SINK-A's OWN advertised vertical range of 48..180 Hz, read
//     from its EDID range descriptor (edid-capture.txt, descriptor 0xfd:
//     0x30 = 48, 0xb4 = 180);
//   * it is 8 frames in 10 seconds away from the old rate, so the frame counter can prove it.
constexpr int32_t kVTotalDeltaLines = 20;

struct DcnState {
	Navi48Bringup       *owner      { nullptr };
	amdgpu::DeviceContext *dev      { nullptr };
	bool                 armed      { false };
	uint32_t             initStatus { 0xFFFFFFFFu };
	uint32_t             seg[DCN41_NUM_SEGS] { 0, 0, 0, 0, 0 };
	struct dcn41_dev     d          {};
	struct dcn41_allow_state allow  {};
	const char          *tag        { "?" };

	// what we enabled, so `dcnvbl 0` and the storm guard can undo exactly that
	bool     srcEnabled { false };
	uint8_t  srcKind    { 0 };            // enum dcn41_irq_kind
	uint8_t  srcInst    { 0 };
	uint64_t enabledAtNs { 0 };
	uint64_t entriesAtEnable { 0 };
	bool     stormTripped { false };

	// IH counters
	uint64_t dceEntries { 0 };
	uint64_t dceByKind[DCN41_IRQ_KIND_COUNT] { };
	uint64_t dceVupdate[DCN41_NUM_PIPES] { };
	uint64_t dceVstartup[DCN41_NUM_PIPES] { };
	uint64_t dceUnclassified { 0 };
	uint64_t ackFailures { 0 };
	uint64_t firstEntryNs { 0 }, lastEntryNs { 0 };
	uint32_t logBudget { 0 };

	// ---- T3-FLIP state ----
	bool     flipPrepared { false };
	uint64_t origMc       { 0 };      // the console plane address, saved before the first flip
	uint64_t testMc       { 0 };      // our test buffer, MC space
	uint64_t testVramOff  { 0 };      // the same buffer as a VRAM byte offset (for the BAR0 fill)
	uint64_t testBytes    { 0 };
	uint32_t fbWidth      { 0 };      // ALL FOUR read from the HUBP's own registers, never assumed
	uint32_t fbHeight     { 0 };
	uint32_t fbPitchPx    { 0 };
	uint32_t fbPixFmt     { 0 };
	uint32_t fbSwMode     { 0xFFFFFFFFu };
	uint32_t flipHubp     { 0 };
	uint32_t flipOtg      { 0 };
	bool     flipHeld     { false };  // our buffer is on screen RIGHT NOW
	uint32_t heldFrames   { 0 };
	uint32_t heldFrameCap { 0 };
	uint64_t flipsIn      { 0 }, flipsOut { 0 }, watchdogRestores { 0 };

	// ---- the same-mode re-timing ----
	bool     goldenValid  { false };    // the timing as it was BEFORE we ever wrote it, this boot
	struct dcn41_otg_timing golden {};
	uint64_t retimings    { 0 }, retimingStalls { 0 }, goldenRestores { 0 };
};

DcnState gDcn;

// ---- build 0.0.603 (native S2a): the native scanout state. Everything below is inert unless a native N48N client Acquires. ----
// LOCK ORDER (kext-wide, pinned by tests/native_s2a_test.cpp): the native client's lock (amd/native_s1c.cpp) -> gScan.lock, never the other way. The
// interrupt handler takes ONLY gScan.lock; nothing sleeps while holding it (the restore drops it around every wait), so ihEntry can
// never wait on a sleeper. One field is read WITHOUT the lock: `active` (ihEntry's cheap test).
struct ScanState {
    n48dm::Scope observationScope{}; // lifecycle captured by the acquisition
	IOLock  *lock        { nullptr };
	volatile uint32_t active { 0 };     // 1 from Acquire until the restore completes
	bool     acquired    { false };
	bool     restoring   { false };
	bool     haveConsole { false };     // the console MC was learned at a first Acquire this boot (kept across releases for `dcnflip 0`)
	bool     geomWarned  { false };
	bool     wantRestore { false };     // set by the IRQ handler (which may not sleep): the watchdog thread does the restore
	const char *wantWhy  { nullptr };
	uint64_t consoleMc   { 0 };
	uint64_t consoleBytes { 0 };
	uint32_t width { 0 }, height { 0 }, pitchPx { 0 };
	uint32_t gen         { 0 };         // bumped at every Acquire; a pin recorded under an older one is stale
	n48scan::Table tbl   {};
	bool dpPrivateTable=false;
	n48dpscanreturn::Original dpOriginal{};
	n48dppair::Runtime dpPair {}; // populated only by the private, qualified DP LIVE handoff
	n48dpscan::Hold dpHold {}; // dormant: only the private DP transaction APIs can claim this
	uint32_t dpLeaseToken { 0 }; // existing shared admission gate; retained across faults
	uint32_t dpClosing { 0 }; // atomic, sticky once service termination is requested
	n48scan::FcExt fc    {};
	n48scan::Storm storm {};
	uint64_t presentSeq { 0 }, vupdates { 0 }, latchIrq { 0 }, latchPoll { 0 }, refused { 0 }, geomRefused { 0 };
	uint64_t wdRestores { 0 }, stormTrips { 0 }, acquires { 0 }, restores { 0 }, restoreFailures { 0 };
	bool     restoreFailed { false };   // the last restore was NOT verified: the plane may still be scanning a client buffer, so pinned BOs must be LEAKED, never freed
	volatile uint32_t watchdogAlive { 0 };   // watchdog threads not yet finished (Navi48Bringup::stop waits for 0 before it unmaps the registers)
	uint64_t firstLatchNs { 0 }, lastLatchNs { 0 }, lastActivityNs { 0 };
};
ScanState gScan;
// 0.0.996 (HDR stage 3, 10-bit desktop). The rate engines require the DP plane(s) at format 8 (their pre-checks read
// DCSURF_SURFACE_CONFIG == 8 and their profiles write 8). While gScanFmtHold > 0 (a counted hold: a running dp160TrialRate operation, after
// its own quick refusals) or gScanFmtBootHold (the boot's first transition may start) every Present is ACCEPTED but scanned as format 8; a
// 10-bit frame then shows wrong colours for that time, nothing is refused (a refusal after the copy fails the producer closed). When the
// holds end, the plane(s) take the format of the last Present again (gScanFmtLast), so a static desktop is right again without a new frame.
uint32_t gScanFmtHold = 0, gScanFmtBootHold = 1, gScanFmtLast = 8;   // The boot hold starts ON (see scanFmtBootHold)
// (10-bit desktop in SDR) gScanFmtPreHold = a rate operation is about to take the format hold while a 10-bit frame is on the screen; the
// bundle asks before every 10-bit DP copy (scanSlotFormat word 0x200) and copies ARGB8888 while any hold or the pre-hold is up, so
// the plane goes to 8 under an 8-bit frame (no wrong colours). gScanFmtBootQueryNs = the first such question of the boot (the boot hold's limit).
uint32_t gScanFmtPreHold = 0;
// HDR vividness level (percent, 100 = identity) the bundle sent with selector 24 word 0x10000 | level; 0 = none (built-in default)
uint32_t gHdrVividWant = 0;
// HDR brightness gain (percent of the PQ code value, 100 = none) from selector 24 word 0x20000 | gain; 0 = none (100)
uint32_t gHdrVividGain = 0;
uint64_t gScanFmtBootQueryNs = 0;
// The format the bundle NOTED for each DP slot (scanSlotFormat: the Vulkan library's present calls cannot carry a flag, so the
// bundle says it in a call of its own before the Present; scan lock). gScanFmtDead: a plane did not take ARGB2101010 - 8 for the boot.
uint8_t gScanSlotFmt[3] = { 8, 8, 8 };
uint32_t gScanFmtDead = 0, gScanFmtMiss = 0, gScanFmtEver10 = 0;   // Ever10: a 10-bit Present was asked for in this boot (before it, 0.0.996's compare-only writes)
uint64_t gScanFmtNotes = 0;
uint64_t gHdrHoldUntil = 0;
uint64_t gScanFmtSwitches = 0;

// ---- build 0.0.605 (native S2d): the timed mode trial. State only; the Hw callbacks and the selector are at the end of this file. ----
// LOCK RANK: gMtLock is a LEAF (nothing that takes another lock is called under it: only register I/O, the clock, the log, IOSleep / IODelay). 0.0.606: the trial's hardware sequences (the DP1 resync,
// the OTG update lock, the restore) HOLD it across their bounded waits (IODelay of a few microseconds, IOSleep(60) in the blank), so the watchdog's restore and the trial thread can never interleave; the
// longest hold is one resync with its retry (~1 s). Everything that can contend for it (the watchdog, `dcnmode 0`, request_abort, the kext stop) only ever blocks briefly on it, in a context that may sleep.
// The scanout lock is taken WITHOUT it (mt_plane_acquired);
// scanAcquire reads gMt.busy with a plain atomic load under the scanout lock, so it never waits on gMtLock. The interrupt handler never touches either.
// (HELD mode, row 120) LOCK ORDER, all four of them (pinned by tests/native_s2d_test.cpp): the native client lock -> scan lock -> [nothing]; gMtLock is a LEAF and is never held together with the scan lock
// (in either order) nor with the client lock; SmuSeq (the PMFW mailbox, taken by the clock hold's raise / release inside the amd layer) is never held with any of them, and the hold's raise / release run with NO lock held.
// The hold runs on ONE kernel thread that is the trial thread (mt_hold_runner); its end goes through THE restore (restore_run), whose FIRST step (hold_begin_end -> mt_scan_release -> scan_restore) takes the scan
// lock with no other lock held; only THEN does it take gMtLock for the timing restore. scanAcquire (scan lock held) reads the hold's atomic words only. The client's close takes the client lock -> scan lock (its own
// plane restore), drops the scan lock, and then only stores atomic words (modeHoldSessionClosed): no DAL call, no sleep and no gMtLock anywhere under the client lock. No DAL / PMFW call is made under any of the locks.
n48mt::State gMt;
IOLock *gMtLock = nullptr;
volatile uint32_t gMtHoldAlive = 0;   // Hold runner threads not yet finished (scanShutdown waits for 0 before the registers are unmapped)
volatile uint32_t gMtWdAlive = 0;   // watchdog threads not yet finished (scanShutdown waits for 0 before the registers are unmapped)

// The read-only raster device (navi48_liveraster.h), built by attach() at start().
n48lr_ro gLr {};
// Its read callback: a plain BAR5 read through the device context, no allowlist bookkeeping (it is not the armed layer).
uint32_t lr_rreg(void *cookie, uint32_t abs_dword) {
	return amdgpu::RREG32(*static_cast<amdgpu::DeviceContext *>(cookie), abs_dword);
}

uint64_t now_ns() {
	uint64_t abs = mach_absolute_time();
	uint64_t ns = 0;
	absolutetime_to_nanoseconds(abs, &ns);
	return ns;
}

// Boot-arg navi48-dmubcmd=1 (default OFF) latches the three DMUB command verbs (95 / 96 / 97). Read and latched ONCE (attach() at start() reads it; the first verb call reads it if attach did not); first writer wins.
volatile uint32_t gDmLatch = N48DM_LATCH_UNSET;
bool dm_latched_on() {
	uint32_t l = __atomic_load_n(&gDmLatch, __ATOMIC_ACQUIRE);
	if (l == N48DM_LATCH_UNSET) {
		uint32_t v = 0;
		bool present = PE_parse_boot_argn("navi48-dmubcmd", &v, sizeof(v));
		if (amdgpu::tester_desktop()) { present = true; v = 1u; }   // The RX 9060 XT desktop step (its HDMI second display needs the firmware commands)
		uint32_t unset = N48DM_LATCH_UNSET;
		__atomic_compare_exchange_n(&gDmLatch, &unset, n48dm_latch_value(present ? 1 : 0, v), false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
		l = __atomic_load_n(&gDmLatch, __ATOMIC_ACQUIRE);
		N48LOG("dmubcmd: boot-arg navi48-dmubcmd %s: the DMUB command verbs (95 dmubsend, 96 dmubmode, 97 dmubctx) are %s for this boot", present ? (v == 1u ? "=1" : "present but not 1") : "absent", n48dm_latch_is_on(l) ? "ENABLED" : "OFF");
	}
	return n48dm_latch_is_on(l);
}

// Boot-arg navi48-disp2=1 (default OFF) latches verb 98 `disp2` (the second-display test pattern, stage M4d). Same shape as the dmubcmd latch: read once, first writer wins.
volatile uint32_t gD2Latch = N48D2_LATCH_UNSET;
bool d2_latched_on() {
	uint32_t l = __atomic_load_n(&gD2Latch, __ATOMIC_ACQUIRE);
	if (l == N48D2_LATCH_UNSET) {
		uint32_t v = 0;
		bool present = PE_parse_boot_argn("navi48-disp2", &v, sizeof(v));
		if (amdgpu::tester_desktop()) { present = true; v = 1u; }   // The RX 9060 XT desktop step (verb 98 brings its HDMI second display up)
		uint32_t unset = N48D2_LATCH_UNSET;
		__atomic_compare_exchange_n(&gD2Latch, &unset, n48d2_latch_value(present ? 1 : 0, v), false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
		l = __atomic_load_n(&gD2Latch, __ATOMIC_ACQUIRE);
		N48LOG("disp2: boot-arg navi48-disp2 %s: verb 98 (disp2 timing|connect|off|status: OTG1 -> DIG2 test pattern) is %s for this boot", present ? (v == 1u ? "=1" : "present but not 1") : "absent", n48d2_latch_is_on(l) ? "ENABLED" : "OFF");
	}
	return n48d2_latch_is_on(l);
}

// ---- the dcn41 device callbacks -------------------------------------------------------
// rreg is ungated (a read cannot change the card) but counted; wreg is the allowlist gate.

uint32_t dcn_rreg(void *cookie, uint32_t abs_dword) {
	auto *s = static_cast<DcnState *>(cookie);
	if (!s || !s->dev || !s->dev->rmmio) return 0xFFFFFFFFu;   // The display layer is not bound (bind() never ran): no register, never a fault
	dcn41_allow_note_read(&s->allow);
	return amdgpu::RREG32(*s->dev, abs_dword);
}

// roadmap-4k160 E5: READ-ONLY snapshot of the dwords in n48psw::kRegs. Logs only what
// changed since the previous snapshot. No write, no SMU message, no lock besides a
// try-flag (a concurrent caller simply skips its snapshot).
static n48psw::State gPsw;
static uint32_t gPswBusy;
void pstateWatch(const char *tag, uint64_t arg) {
	if (!gDcn.dev || !gDcn.dev->rmmio) return;
	if (__atomic_exchange_n(&gPswBusy, 1u, __ATOMIC_ACQ_REL)) return;
	static uint32_t now[n48psw::N], prev[n48psw::N];
	const bool first = !gPsw.have;
	const uint64_t mask = n48psw::take(gPsw, gDcn.seg[2], gDcn.dev->rmmioSize / 4,
		[](uint32_t a, uint32_t &v) { v = dcn_rreg(&gDcn, a); return true; }, now, prev);
	const unsigned long long t = (unsigned long long)(::now_ns() / 1000ull);
	if (!mask) {
		N48LOG("pswatch #%u %s %#llx t=%llu: no change", gPsw.seq, tag, (unsigned long long)arg, t);
	} else {
		char line[400]; unsigned len = 0, part = 0;
		for (unsigned i = 0; i <= n48psw::N; ++i) {
			const bool flush = i == n48psw::N || len > 300;
			if (flush && len) {
				line[len] = 0;
				N48LOG("pswatch #%u %s %#llx t=%llu%s.%u: %s", gPsw.seq, tag, (unsigned long long)arg, t, first ? " FULL" : "", part++, line);
				len = 0;
			}
			if (i == n48psw::N) break;
			if (!(mask & (1ull << i))) continue;
			const int n = first ? snprintf(line + len, sizeof(line) - len, "%s=%#x; ", n48psw::kRegs[i].name, now[i])
			                    : snprintf(line + len, sizeof(line) - len, "%s %#x->%#x; ", n48psw::kRegs[i].name, prev[i], now[i]);
			if (n > 0 && unsigned(n) < sizeof(line) - len) len += unsigned(n);
		}
	}
	__atomic_store_n(&gPswBusy, 0u, __ATOMIC_RELEASE);
}

void dcn_wreg(void *cookie, uint32_t abs_dword, uint32_t value) {
	auto *s = static_cast<DcnState *>(cookie);
	if (!s || !s->dev || !s->dev->rmmio) return;   // Not bound: nothing is written
	if (!dcn41_allow_write(&s->allow, abs_dword, value, s->tag)) {
		const char *why = nullptr;
		const int reason = dcn41_allow_classify(abs_dword, s->allow.mmio_dwords, nullptr, &why);
		N48LOG("dcn: REFUSED write %#010x = %#010x (tag %s) — allowlist says %s: %s",
		       abs_dword, value, s->tag, dcn41_allow_reason_name(reason), why ? why : "(no text)");
		return;
	}
	amdgpu::WREG32(*s->dev, abs_dword, value);
}

void dcn_udelay(void *cookie, uint32_t us) {
	(void)cookie;
	IODelay(us);
}

// ---- which OTG is lit -----------------------------------------------------------------
// Read, never assumed: T1 found OTG0, but the census is a measurement of one
// boot and the GOP is free to pick another pipe. -1 when none is master-enabled.
int lit_otg() {
	if (!gDcn.armed) return -1;
	for (uint32_t i = 0; i < DCN41_NUM_PIPES; i++) {
		bool enabled = false;
		uint32_t w = 0, h = 0;
		if (dcn41_otg_get_active_size(&gDcn.d, i, &enabled, &w, &h) == DCN41_OK && enabled)
			return (int)i;
	}
	return -1;
}

}  // namespace

namespace n48dcn {
#include "navi48_vrr.inc"   // Selector 37, variable refresh experiment on OTG0
#include "navi48_first_fault.inc"

// NO bind dependency. 0.0.514 went through lit_otg(), which answers -1 unless
// gDcn.armed (set only by bind, i.e. only after a DCN verb 74-77 ran), so a native-1440p boot's first LINKCFG reply used the CEA
// fallback. The raster now comes from the READ-ONLY device attach() built at start() (navi48_liveraster.h: its write callback
// writes nothing; the two readers read OTG_CONTROL, OTG_H/V_BLANK_START_END and OTG_H/V_TOTAL only). Same reads, same answers.
uint32_t liveRaster(uint32_t *hAct, uint32_t *vAct, uint32_t *hTot, uint32_t *vTot, uint32_t *hFront, uint32_t *hSync,
                    uint32_t *vFront, uint32_t *vSync, uint64_t *pixelClockHz) {
	return n48lr_live(&gLr, hAct, vAct, hTot, vTot, hFront, hSync, vFront, vSync, pixelClockHz);
}

// `accel scanout full`'s display read - the read-only device only (never gDcn, never a write).
uint32_t roScanSurface(n48_sf_dcn *s) { return n48lr_scan_surface(&gLr, s); }

// The read-only raster device, built ONCE at start() - no register I/O (dcn41_dev_init only checks its
// arguments) - from the same device context and IP-discovery DMU bases bind() uses. Nothing here arms the display layer.
void attach(Navi48Bringup *owner) {
	(void)dm_latched_on();                                   // Latch navi48-dmubcmd at start (no register, no memory touched)
	(void)d2_latched_on();                                   // Latch navi48-disp2 at start (no register, no memory touched)
	if (!owner || gLr.state != N48LR_NONE) return;
	amdgpu::DeviceContext *dev = owner->deviceContext();
	if (!dev || !dev->rmmio || dev->rmmioSize == 0) {
		N48LOG("dcn: read-only raster path NOT BUILT - no mapped BAR5 in the device context (the LINKCFG reply keeps the CEA fallback)");
		return;
	}
	const IpDiscovery &disc = owner->ipDisc();
	IpDiscovery::IpEntry e {};
	if (!disc.isValid() || !disc.findIp(IpDiscovery::HwDmu, 0, e) || e.numBases < DCN41_NUM_SEGS) {
		N48LOG("dcn: read-only raster path NOT BUILT - no DMU (hwId 271) entry with %u segments in discovery", DCN41_NUM_SEGS);
		return;
	}
	uint32_t seg[DCN41_NUM_SEGS];
	for (uint32_t i = 0; i < DCN41_NUM_SEGS; i++) seg[i] = e.bases[i];
	const uint32_t ok = n48lr_ro_build(&gLr, dev, lr_rreg, seg, (uint32_t)(dev->rmmioSize / 4));
	N48LOG("dcn: read-only raster path %s (dcn41_dev_init %d; segs %08x %08x %08x %08x %08x; no register read or written here)",
	       ok ? "BUILT" : "NOT BUILT", gLr.init_rc, seg[0], seg[1], seg[2], seg[3], seg[4]);
}

static uint32_t bind_locked(Navi48Bringup *owner);
static void mt_golden_at_bind();                       // Defined with the mode-trial glue at the end of this file
static bool mt_emergency_restore(const char *why);     // ditto: `dcnmode 0` on a native boot restores the FULL golden set
// bind() is serialised - the N48N selectors and the legacy accel verbs can both reach it concurrently on a native boot.
uint32_t bind(Navi48Bringup *owner) {
	if (__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return 0;
	static IOLock *bindLock = nullptr;
	if (bindLock == nullptr) {
		IOLock *nl = IOLockAlloc();
		if (nl != nullptr && !OSCompareAndSwapPtr(nullptr, nl, (void *volatile *)&bindLock)) IOLockFree(nl);
	}
	if (bindLock == nullptr) return 1;
	IOLockLock(bindLock);
	const uint32_t r = bind_locked(owner);
	IOLockUnlock(bindLock);
	return r;
}
static uint32_t bind_locked(Navi48Bringup *owner) {
	if (gDcn.armed) return 0;
	if (!owner) return 1;

	gDcn.owner = owner;
	gDcn.dev = owner->deviceContext();
	if (!gDcn.dev || !gDcn.dev->rmmio || gDcn.dev->rmmioSize == 0) {
		N48LOG("dcn: no mapped BAR5 — display layer stays INERT");
		return 2;
	}

	// The segment bases come from the card, not from a constant: IP discovery hwId 271
	// (DMU) instance 0, the same entry Navi48Ttl::dumpIpTable prints.
	const IpDiscovery &disc = owner->ipDisc();
	if (!disc.isValid()) {
		N48LOG("dcn: IP discovery is not valid — display layer stays INERT (no segment bases)");
		return 3;
	}
	IpDiscovery::IpEntry e {};
	if (!disc.findIp(IpDiscovery::HwDmu, 0, e) || e.numBases < DCN41_NUM_SEGS) {
		N48LOG("dcn: no DMU (hwId 271) entry with %u segments in discovery — display layer stays INERT",
		       DCN41_NUM_SEGS);
		return 4;
	}
	for (uint32_t i = 0; i < DCN41_NUM_SEGS; i++) gDcn.seg[i] = e.bases[i];

	const uint32_t mmioDwords = (uint32_t)(gDcn.dev->rmmioSize / 4);

	// Arm the allowlist FIRST. If it refuses the bases, nothing else is armed and every
	// write stays refused — deny by default, all the way up.
	const int ar = dcn41_allow_init(&gDcn.allow, gDcn.seg, mmioDwords);
	if (ar != DCN41_ALLOW_OK) {
		N48LOG("dcn: the write allowlist REFUSED to arm (%s) for segs %08x %08x %08x %08x %08x, "
		       "BAR5 %u dwords — display layer stays INERT",
		       dcn41_allow_reason_name(ar), gDcn.seg[0], gDcn.seg[1], gDcn.seg[2], gDcn.seg[3],
		       gDcn.seg[4], mmioDwords);
		gDcn.initStatus = 5;
		return 5;
	}

	const int dr = dcn41_dev_init(&gDcn.d, &gDcn, dcn_rreg, dcn_wreg, dcn_udelay, gDcn.seg,
	                              mmioDwords, 0);
	if (dr != DCN41_OK) {
		N48LOG("dcn: dcn41_dev_init failed %d — display layer stays INERT", dr);
		gDcn.initStatus = 6;
		return 6;
	}
	// Flip addresses are confined to the display's own frame-buffer window as the hardware
	// reports it (T1: BASE 0x8000, TOP 0x83fb -> MC 0x80_0000_0000..0x83_ffff_ffff).
	{
		const uint32_t fbBase = amdgpu::RREG32(*gDcn.dev, gDcn.seg[2] + 0x475u);
		const uint32_t fbTop  = amdgpu::RREG32(*gDcn.dev, gDcn.seg[2] + 0x476u);
		if (fbTop > fbBase)
			(void)dcn41_dev_set_scanout_window(&gDcn.d, (uint64_t)fbBase << 24,
			                                   ((uint64_t)fbTop + 1u) << 24);
	}

	gDcn.armed = true;
	gDcn.initStatus = 0;
	N48LOG("dcn: display layer ARMED — segs %08x %08x %08x %08x %08x, BAR5 %u dwords, "
	       "allowlist %u ranges / %u writable dwords (deny by default)",
	       gDcn.seg[0], gDcn.seg[1], gDcn.seg[2], gDcn.seg[3], gDcn.seg[4], mmioDwords,
	       dcn41_allow_range_count(), dcn41_allow_total_dwords());
	// (S2a review MUST-FIX) on a NATIVE boot the golden timing copy is taken HERE, at bind - before any native
	// call can write a display register - so `dcnmode 0` (exempt from the native refusal) always restores the boot capture, not whatever
	// the first dcnmode call happened to find. Reads only; a non-native boot takes it lazily in mode(), exactly as before.
	if (!gDcn.goldenValid && amdgpu::native_s1b_state().gate == n48native::kGateOn) {
		const int gOtg = lit_otg();
		if (gOtg >= 0 && dcn41_otg_read_timing(&gDcn.d, (uint32_t)gOtg, &gDcn.golden) == DCN41_OK) {
			gDcn.goldenValid = true;
			N48LOG("dcn: GOLDEN timing capture taken at bind on a native boot (OTG %d)", gOtg);
		}
	}
	// (S2d review MUST-FIX) the FULL golden copy - every register a mode trial can write - is taken here on a native boot, read-only, before any native
	// call can write a display register. `dcnmode 0` and the trial's restore both put THIS copy back.
	mt_golden_at_bind();
	return 0;
}

// ---- T3-FLIP ---------------------------------------------------------------------------
//
// GEOMETRY IS READ, NOT ASSUMED. This matters more here than anywhere else: the lit RASTER is
// 2560x1440 (T1) but the PLANE the HUBP fetches is 1920x1080 at pitch 1920, ARGB8888,
// SW_MODE 0 (linear), and the DPP scaler (DSCL_MODE 1) upscales it. A buffer shaped like the raster
// would be read as 1920x1080 at pitch 1920 anyway, because those registers are the HUBP's and we do
// not touch them. So the buffer is sized and strided from HUBP0's OWN viewport, pitch and format
// registers, every one of them re-read on each prepare.
//
// THE RESTORE IS GUARANTEED ON EVERY PATH:
//   1. one exit path - every failure inside flip() goes to the same restore;
//   2. `flipHeld` persists in module state, and dcnstate, dcnvbl AND dcnflip all restore first if it
//      is set, so the very next call of any of the three puts the console back;
//   3. the hold is IOSleep in <= 250 ms slices under a hard cap, so no argument can hold longer;
//   4. an INDEPENDENT INTERRUPT WATCHDOG: the flip enables VUPDATE_NO_LOCK (proven on hardware in
//     ) and counts frames while held; past heldFrameCap the IH handler itself reprograms the
//      console address and says so. That is a real watchdog on the work loop, not a promise;
//   5. `dcnflip 0` restores unconditionally and is idempotent, callable at any time.
// A panic is the one thing none of these survive, and a panic reboots, after which the GOP relights.

/* Absolute address of an OTG-instanced register from its instance-0 offset. OTG stride is 0x80
 * (regOTG0_OTG_CRC_CNTL 0x1b65, regOTG1_OTG_CRC_CNTL 0x1be5, dcn_4_1_0_offset.h). */
uint32_t otg_reg(uint32_t off0, uint32_t otg) { return gDcn.seg[2] + off0 + 0x80u * otg; }
/* HUBP/HUBPREQ stride is 0xdc (regHUBP0_DCSURF_SURFACE_CONFIG 0x5e5, HUBP1 0x6c1). */
uint32_t hubp_reg(uint32_t off0, uint32_t hubp) { return gDcn.seg[2] + off0 + 0xdcu * hubp; }

/* dcn_4_1_0_offset.h, instance 0, BASE_IDX 2 (absolutes for OTG0/HUBP0 in the comments). */
enum : uint32_t {
    kOffCrcCntl      = 0x1b65,   /* 0x5025 */
    kOffCrcWinAX     = 0x1b66,   /* 0x5026 */
    kOffCrcWinAY     = 0x1b67,   /* 0x5027 */
    kOffCrcWinBX     = 0x1b68,   /* 0x5028 */
    kOffCrcWinBY     = 0x1b69,   /* 0x5029 */
    kOffCrcDataRG    = 0x1b6a,   /* 0x502a */
    kOffCrcDataB     = 0x1b6b,   /* 0x502b */
    kOffSurfConfig   = 0x05e5,   /* HUBP0_DCSURF_SURFACE_CONFIG        0x3aa5 */
    kOffTilingConfig = 0x05e7,   /* HUBP0_DCSURF_TILING_CONFIG         0x3aa7 */
    kOffViewportDim  = 0x05eb,   /* HUBP0_DCSURF_PRI_VIEWPORT_DIMENSION 0x3aab */
    kOffSurfPitch    = 0x0607,   /* HUBPREQ0_DCSURF_SURFACE_PITCH      0x3ac7 */
    kOffVmidSettings = 0x0609,   /* HUBPREQ0_VMID_SETTINGS_0 (VMID bits 3:0) - build 0.0.603 */
    kOffViewportStart = 0x05e9,  /* HUBP0_DCSURF_PRI_VIEWPORT_START - build 0.0.603 */
    kOffFlipControl  = 0x0613,   /* HUBPREQ0_DCSURF_FLIP_CONTROL       (SURFACE_FLIP_PENDING bit 8) - build 0.0.603 */
    kOffSurfControl  = 0x0612,   /* HUBPREQ0_DCSURF_SURFACE_CONTROL    (PRIMARY_SURFACE_DCC_EN bit 1) - build 0.0.603 */
};

void crc_enable(uint32_t otg, uint32_t w, uint32_t h) {
    gDcn.tag = "crcset";
    /* optc1_configure_crc order: the four windows, then CONT_EN + SELECT + EN in one update. */
    dcn_wreg(&gDcn, otg_reg(kOffCrcWinAX, otg), (0u & 0x7FFFu) | ((w & 0x7FFFu) << 16));
    dcn_wreg(&gDcn, otg_reg(kOffCrcWinAY, otg), (0u & 0x7FFFu) | ((h & 0x7FFFu) << 16));
    dcn_wreg(&gDcn, otg_reg(kOffCrcWinBX, otg), (0u & 0x7FFFu) | ((w & 0x7FFFu) << 16));
    dcn_wreg(&gDcn, otg_reg(kOffCrcWinBY, otg), (0u & 0x7FFFu) | ((h & 0x7FFFu) << 16));
    uint32_t v = dcn_rreg(&gDcn, otg_reg(kOffCrcCntl, otg));
    v &= ~(0x00000001u | 0x00000010u | 0x00700000u);
    v |= 0x00000010u;                   /* OTG_CRC_CONT_EN  (mask 0x10,  shift 4)  */
    v |= (0u << 20) & 0x00700000u;      /* OTG_CRC0_SELECT = 0                      */
    v |= 0x00000001u;                   /* OTG_CRC_EN       (mask 0x1,   shift 0)  */
    dcn_wreg(&gDcn, otg_reg(kOffCrcCntl, otg), v);
}

void crc_disable(uint32_t otg) {
    gDcn.tag = "crcoff";
    uint32_t v = dcn_rreg(&gDcn, otg_reg(kOffCrcCntl, otg));
    v &= ~(0x00000001u | 0x00000010u);
    dcn_wreg(&gDcn, otg_reg(kOffCrcCntl, otg), v);
}

void crc_read(uint32_t otg, uint32_t *rg, uint32_t *b) {
    if (rg) *rg = dcn_rreg(&gDcn, otg_reg(kOffCrcDataRG, otg));
    if (b)  *b  = dcn_rreg(&gDcn, otg_reg(kOffCrcDataB, otg));
}

/* Wait n frames on the lit OTG by watching its own frame counter; bounded, never an open loop. */
void wait_frames(uint32_t otg, uint32_t n) {
    uint32_t start = 0, cur = 0;
    if (dcn41_otg_get_frame_count(&gDcn.d, otg, &start) != DCN41_OK) { IOSleep(20 * n); return; }
    for (uint32_t i = 0; i < 40u * n; i++) {          /* 40 x 1 ms per frame is ~2.4x a 60 Hz frame */
        IOSleep(1);
        if (dcn41_otg_get_frame_count(&gDcn.d, otg, &cur) != DCN41_OK) return;
        if (dcn41_frame_delta(start, cur) >= n) return;
    }
}

/* Measure the refresh over `ms` by the OTG's own frame counter and a monotonic clock. Returns
 * millihertz; 0 if anything went wrong. This is the witness that a timing change is REAL. */
uint64_t measure_refresh_mhz(uint32_t otg, uint32_t ms, uint32_t *frames_out) {
    uint32_t f0 = 0, f1 = 0;
    if (frames_out) *frames_out = 0;
    if (dcn41_otg_get_frame_count(&gDcn.d, otg, &f0) != DCN41_OK) return 0;
    const uint64_t t0 = now_ns();
    IOSleep(ms);
    if (dcn41_otg_get_frame_count(&gDcn.d, otg, &f1) != DCN41_OK) return 0;
    const uint64_t t1 = now_ns();
    const uint32_t frames = dcn41_frame_delta(f0, f1);
    if (frames_out) *frames_out = frames;
    if (t1 <= t0) return 0;
    return dcn41_refresh_mhz(f0, f1, t1 - t0);
}

/* Program the plane address. Returns the dcn41 status. */
int flip_program(uint64_t mc, const char *tag) {
    gDcn.tag = tag;
    return dcn41_hubp_program_flip(&gDcn.d, gDcn.flipHubp, mc, 0u, false, false);
}

/* THE restore. Unconditional, idempotent, and the only way the console address is put back. */
void flip_restore(const char *why) {
    if (!gDcn.flipPrepared || gDcn.origMc == 0) return;
    const int r = flip_program(gDcn.origMc, "flipback");
    gDcn.flipHeld = false;
    gDcn.heldFrames = 0;
    gDcn.flipsOut++;
    N48LOG("dcn-flip: RESTORE (%s) -> console plane %#llx, status %d",
           why, (unsigned long long)gDcn.origMc, r);
}

void flip_restore_if_held(const char *why) {
    if (gDcn.flipHeld) {
        gDcn.watchdogRestores++;
        flip_restore(why);
    }
}

/* Read the plane geometry off the hardware and build the test buffer. Idempotent. */
uint32_t flip_prepare() {
    if (gDcn.flipPrepared) return 0;
    if (!gDcn.armed) return 1;

    const int otg = lit_otg();
    if (otg < 0) { N48LOG("dcn-flip: no OTG is master-enabled — REFUSING"); return 2; }
    gDcn.flipOtg = (uint32_t)otg;
    gDcn.flipHubp = (uint32_t)otg;      /* T1: OTG0 + HUBP0; HUBP_VTG_SEL ties HUBPn to OTGn */

    uint64_t cur = 0;
    if (dcn41_hubp_read_primary_addr(&gDcn.d, gDcn.flipHubp, &cur) != DCN41_OK || cur == 0) {
        N48LOG("dcn-flip: could not read HUBP%u's primary address (got %#llx) — REFUSING",
               gDcn.flipHubp, (unsigned long long)cur);
        return 3;
    }
    gDcn.origMc = cur;

    const uint32_t dim   = dcn_rreg(&gDcn, hubp_reg(kOffViewportDim,  gDcn.flipHubp));
    const uint32_t pitch = dcn_rreg(&gDcn, hubp_reg(kOffSurfPitch,    gDcn.flipHubp));
    const uint32_t cfg   = dcn_rreg(&gDcn, hubp_reg(kOffSurfConfig,   gDcn.flipHubp));
    const uint32_t tile  = dcn_rreg(&gDcn, hubp_reg(kOffTilingConfig, gDcn.flipHubp));
    gDcn.fbWidth   = dim & 0xFFFFu;             /* PRI_VIEWPORT_WIDTH  */
    gDcn.fbHeight  = (dim >> 16) & 0xFFFFu;     /* PRI_VIEWPORT_HEIGHT */
    gDcn.fbPitchPx = (pitch & 0xFFFFu) + 1u;    /* hubp401 writes surface_pitch - 1 */
    gDcn.fbPixFmt  = cfg & 0x7Fu;               /* SURFACE_PIXEL_FORMAT */
    gDcn.fbSwMode  = (tile >> 0) & 0x1Fu;       /* SW_MODE */

    if (gDcn.fbWidth == 0 || gDcn.fbHeight == 0 || gDcn.fbPitchPx < gDcn.fbWidth ||
        gDcn.fbWidth > 8192u || gDcn.fbHeight > 8192u || gDcn.fbPitchPx > 16384u) {
        N48LOG("dcn-flip: implausible geometry %ux%u pitch %u — REFUSING",
               gDcn.fbWidth, gDcn.fbHeight, gDcn.fbPitchPx);
        return 4;
    }
    if (gDcn.fbPixFmt != 8u && gDcn.fbPixFmt != 10u) {
        N48LOG("dcn-flip: SURFACE_PIXEL_FORMAT %u is not a 32-bit ARGB/ABGR format — REFUSING "
               "(the pattern writer only knows 8888)", gDcn.fbPixFmt);
        return 5;
    }

    amdgpu::BringupContext *bc = gDcn.owner ? gDcn.owner->bringupContext() : nullptr;
    if (!bc || !bc->gmc.vram_alloc.is_inited()) { N48LOG("dcn-flip: no VRAM allocator"); return 6; }
    const uint64_t bytes = (uint64_t)gDcn.fbPitchPx * gDcn.fbHeight * 4ull;
    amdgpu::VRAMAllocation a {};
    if (!bc->gmc.vram_alloc.alloc(bytes, 65536, &a)) {
        N48LOG("dcn-flip: could not allocate %llu bytes for the test plane", (unsigned long long)bytes);
        return 7;
    }
    gDcn.testMc = a.gpu_va;
    gDcn.testBytes = bytes;
    // gmc_vram_alloc_init: alloc_base_mc = gmc.vram_start + vram byte offset, and
    // "gpu_va - vram_start = BAR0 offset". Use the allocator's OWN base, and refuse if the two
    // records of where VRAM starts disagree rather than filling the wrong memory.
    if (bc->gmc.vram_start != gDcn.dev->vramMcBase || a.gpu_va < bc->gmc.vram_start) {
        N48LOG("dcn-flip: gmc.vram_start %#llx vs dev.vramMcBase %#llx vs gpu_va %#llx disagree — REFUSING",
               (unsigned long long)bc->gmc.vram_start, (unsigned long long)gDcn.dev->vramMcBase,
               (unsigned long long)a.gpu_va);
        bc->gmc.vram_alloc.free(a);
        return 10;
    }
    gDcn.testVramOff = a.gpu_va - bc->gmc.vram_start;

    /* The buffer must be inside the frame-buffer window the hardware reports, and inside the BAR0
     * aperture we are about to write it through. Both checked before a single byte is written. */
    if (gDcn.testVramOff + bytes > gDcn.dev->bar0Size || !gDcn.dev->bar0) {
        N48LOG("dcn-flip: the allocation (vram+%#llx, %llu bytes) is outside the %zu-byte BAR0 "
               "aperture — REFUSING", (unsigned long long)gDcn.testVramOff,
               (unsigned long long)bytes, gDcn.dev->bar0Size);
        return 8;
    }
    if (gDcn.testMc == gDcn.origMc) { N48LOG("dcn-flip: allocation aliases the console — REFUSING"); return 9; }

    /* The pattern. Linear ARGB8888 (SW_MODE 0 confirmed above), so a row is fbPitchPx dwords and
     * memory order is the screen order: four full-width horizontal bands, top to bottom
     * RED, GREEN, BLUE, WHITE, each a quarter of the plane's height. The scaler stretches the
     * 1920x1080 plane over the 2560x1440 raster, so the user sees four bands filling the screen. */
    static const uint32_t kBand[4] = { 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu };
    volatile uint32_t *px = (volatile uint32_t *)(gDcn.dev->bar0 + gDcn.testVramOff);
    for (uint32_t y = 0; y < gDcn.fbHeight; y++) {
        const uint32_t c = kBand[(y * 4u) / gDcn.fbHeight > 3u ? 3u : (y * 4u) / gDcn.fbHeight];
        volatile uint32_t *row = px + (uint64_t)y * gDcn.fbPitchPx;
        for (uint32_t x = 0; x < gDcn.fbPitchPx; x++) row[x] = c;
    }
    amdgpu::storeFence();

    gDcn.flipPrepared = true;
    N48LOG("dcn-flip: PREPARED — plane read from HUBP%u: %ux%u pitch %u px, SURFACE_PIXEL_FORMAT %u, "
           "SW_MODE %u; console plane %#llx; test plane %#llx (vram+%#llx, %llu bytes) filled with "
       "4 bands R/G/B/W; OTG %u",
       gDcn.flipHubp, gDcn.fbWidth, gDcn.fbHeight, gDcn.fbPitchPx, gDcn.fbPixFmt, gDcn.fbSwMode,
       (unsigned long long)gDcn.origMc, (unsigned long long)gDcn.testMc,
       (unsigned long long)gDcn.testVramOff, (unsigned long long)bytes, gDcn.flipOtg);
    return 0;
}

// ---- the IH path ----------------------------------------------------------------------

// Defined with the rest of the scanout code at the end of this file. Called with scan.active set; takes the scanout
// lock, acknowledges the interrupt inside it, does the latch / storm bookkeeping. Returns true when it acknowledged (*ar = the status).
static bool scanIrq(const struct dcn41_irq &irq, uint64_t nowNs, int *ar);
void scanEscape(const char *why);     // the public functions below are declared in navi48_dcn.hpp; repeated here because ihEntry precedes them
void scanLogState();

bool ihEntry(uint32_t clientId, uint32_t srcId, uint32_t srcData0) {
	if (clientId != DCN41_IH_CLIENT_DCE) return false;
	if (!gDcn.armed) {
		// Still ours: report it as handled so the caller does not double-count, but we
		// cannot acknowledge it without the register layer.
		gDcn.dceEntries++;
		gDcn.dceUnclassified++;
		return true;
	}

	const struct dcn41_irq irq = dcn41_ih_to_irq(clientId, srcId, srcData0);
	if(irq.kind==DCN41_IRQ_HPD||irq.kind==DCN41_IRQ_HPD_RX)gDisplayTopology.invalidate();
	const uint64_t t = now_ns();
	gDcn.dceEntries++;
	if (gDcn.firstEntryNs == 0) gDcn.firstEntryNs = t;
	gDcn.lastEntryNs = t;

	if (irq.kind == DCN41_IRQ_NONE) {
		gDcn.dceUnclassified++;
		if (gDcn.logBudget > 0) {
			gDcn.logBudget--;
			N48LOG("dcn-irq: DCE entry src %u data %08x did not classify", srcId, srcData0);
		}
		return true;
	}

	if (irq.kind < DCN41_IRQ_KIND_COUNT) gDcn.dceByKind[irq.kind]++;
	if (irq.kind == DCN41_IRQ_VUPDATE_NO_LOCK && irq.inst < DCN41_NUM_PIPES)
		gDcn.dceVupdate[irq.inst]++;
	if (irq.kind == DCN41_IRQ_VSTARTUP && irq.inst < DCN41_NUM_PIPES)
		gDcn.dceVstartup[irq.inst]++;

	// T3-FLIP's INDEPENDENT WATCHDOG. While our test plane is on screen the flip enables
	// VUPDATE_NO_LOCK, so this runs once per frame on the work loop: past the cap the handler
	// reprograms the console address itself, without any userspace call. This is the answer to
	// "a wedged step still restores the original plane address".
	if (gDcn.flipHeld && irq.kind == DCN41_IRQ_VUPDATE_NO_LOCK) {
		gDcn.heldFrames++;
		if (gDcn.heldFrames > gDcn.heldFrameCap) {
			gDcn.watchdogRestores++;
			N48LOG("dcn-flip: WATCHDOG — held %u frames, cap %u; restoring the console plane from "
			       "the interrupt handler", gDcn.heldFrames, gDcn.heldFrameCap);
			flip_restore("interrupt watchdog");
		}
	}

	// Acknowledge BEFORE anything else, as amdgpu_dm_irq_handler does (it calls
	// dc_interrupt_ack first for every DCN source). The ack is a register write and goes
	// through the allowlist like every other.
	// While a native client holds the plane, the ack AND the scanout bookkeeping run under the scanout lock (the
	// ack is a read-modify-write of OTG_GLOBAL_SYNC_STATUS, which Acquire / restore also modify); otherwise exactly the old two lines.
	int ar = 0;
	if (__atomic_load_n(&gScan.active, __ATOMIC_ACQUIRE) == 0u || !scanIrq(irq, t, &ar)) {
		gDcn.tag = "irqack";
		ar = dcn41_irq_ack(&gDcn.d, irq);
	}
	if (ar != DCN41_OK) gDcn.ackFailures++;

	if (gDcn.logBudget > 0) {
		gDcn.logBudget--;
		N48LOG("dcn-irq: kind %u inst %u (src %u data %08x) ack %d — entry %llu at %llu ns",
		       irq.kind, irq.inst, srcId, srcData0, ar,
		       (unsigned long long)gDcn.dceEntries, (unsigned long long)t);
	}

	// Storm guard: disable what we enabled rather than let it spin the work loop.
	// Not while a native client holds the plane - that path has the RATE guard (scanIrq), because the cumulative
	// cap trips after ~28 minutes at 120 Hz.
	if (gDcn.srcEnabled && !gDcn.stormTripped && __atomic_load_n(&gScan.active, __ATOMIC_ACQUIRE) == 0u &&
	    gDcn.dceEntries - gDcn.entriesAtEnable > kDceStormCap) {
		struct dcn41_irq off { gDcn.srcKind, gDcn.srcInst };
		gDcn.tag = "stormoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
		gDcn.stormTripped = true;
		N48LOG("dcn-irq: STORM GUARD — %llu entries since the enable exceeded the cap %llu; "
		       "kind %u inst %u DISABLED by the handler",
		       (unsigned long long)(gDcn.dceEntries - gDcn.entriesAtEnable),
		       (unsigned long long)kDceStormCap, off.kind, off.inst);
	}
	return true;
}

// ---- the verbs ------------------------------------------------------------------------

// `accel dcnstate` — read-only.
//
// arg 1 additionally runs the allowlist's ON-HARDWARE self-test. It uses a SEPARATE
// allowlist state so the live counters stay clean, and it is genuinely harmless: a refused
// write touches nothing, and the one legal address it exercises is classified, not written.
uint32_t state(uint64_t arg, uint64_t *out, unsigned outCount) {
	n48hdmilease::Admission admission(gHdmiLease);
	if (!admission) { if(out){for(unsigned i=0;i<outCount;++i)out[i]=0;if(outCount)out[0]=n48scan::kBusy;} return n48scan::kBusy; }
	if (gDcn.initStatus == 0xFFFFFFFFu && gDcn.owner) (void)bind(gDcn.owner);
	flip_restore_if_held("entry to dcnstate");

	const int otg = lit_otg();
	uint32_t frameCount = 0, gss = 0, pos = 0;
	if (otg >= 0) {
		(void)dcn41_otg_get_frame_count(&gDcn.d, (uint32_t)otg, &frameCount);
		struct dcn41_otg_irq_status st {};
		if (dcn41_otg_irq_status(&gDcn.d, (uint32_t)otg, &st) == DCN41_OK) gss = st.raw;
		struct dcn41_otg_position p {};
		if (dcn41_otg_get_position(&gDcn.d, (uint32_t)otg, &p) == DCN41_OK)
			pos = (p.vertical_count << 16) | (p.horizontal_count & 0xFFFFu);
	}

	N48LOG("dcn-state: armed %d (init status %u) lit OTG %d, frame count %u, "
	       "GLOBAL_SYNC_STATUS %#010x, position %#010x",
	       gDcn.armed ? 1 : 0, gDcn.initStatus, otg, frameCount, gss, pos);
	N48LOG("dcn-state: allowlist %u ranges, writes %llu (allowed %llu refused %llu), reads %llu; "
	       "refusal reasons unarmed %llu window %llu indirect %llu block %llu range %llu; "
	       "last refused %#010x (%s)",
	       dcn41_allow_range_count(), (unsigned long long)gDcn.allow.writes_seen,
	       (unsigned long long)gDcn.allow.allowed, (unsigned long long)gDcn.allow.refused,
	       (unsigned long long)gDcn.allow.reads_seen,
	       (unsigned long long)gDcn.allow.by_reason[DCN41_ALLOW_UNARMED],
	       (unsigned long long)gDcn.allow.by_reason[DCN41_ALLOW_WINDOW],
	       (unsigned long long)gDcn.allow.by_reason[DCN41_ALLOW_INDIRECT],
	       (unsigned long long)gDcn.allow.by_reason[DCN41_ALLOW_BLOCK],
	       (unsigned long long)gDcn.allow.by_reason[DCN41_ALLOW_RANGE],
	       gDcn.allow.last_refused_abs,
	       dcn41_allow_reason_name((int)gDcn.allow.last_refused_reason));
	for (uint32_t i = 0; i < gDcn.allow.n_allow_samples; i++)
		N48LOG("dcn-state:   allowed sample %u: seq %u %#010x = %#010x tag %s",
		       i, gDcn.allow.allow[i].seq, gDcn.allow.allow[i].abs_dword,
		       gDcn.allow.allow[i].value, gDcn.allow.allow[i].tag);
	for (uint32_t i = 0; i < gDcn.allow.n_refuse_samples; i++)
		N48LOG("dcn-state:   REFUSED sample %u: seq %u %#010x = %#010x tag %s reason %s",
		       i, gDcn.allow.refuse[i].seq, gDcn.allow.refuse[i].abs_dword,
		       gDcn.allow.refuse[i].value, gDcn.allow.refuse[i].tag,
		       dcn41_allow_reason_name((int)gDcn.allow.refuse[i].reason));

	const uint64_t spanNs = (gDcn.lastEntryNs > gDcn.firstEntryNs)
	                      ? gDcn.lastEntryNs - gDcn.firstEntryNs : 0;
	N48LOG("dcn-state: DCE IH entries %llu (unclassified %llu, ack failures %llu) over %llu ns; "
	       "VSTARTUP %llu VUPDATE_NO_LOCK %llu PFLIP %llu HPD %llu HPD_RX %llu VLINE0 %llu OUTBOX %llu",
	       (unsigned long long)gDcn.dceEntries, (unsigned long long)gDcn.dceUnclassified,
	       (unsigned long long)gDcn.ackFailures, (unsigned long long)spanNs,
	       (unsigned long long)gDcn.dceByKind[DCN41_IRQ_VSTARTUP],
	       (unsigned long long)gDcn.dceByKind[DCN41_IRQ_VUPDATE_NO_LOCK],
	       (unsigned long long)gDcn.dceByKind[DCN41_IRQ_PFLIP],
	       (unsigned long long)gDcn.dceByKind[DCN41_IRQ_HPD],
	       (unsigned long long)gDcn.dceByKind[DCN41_IRQ_HPD_RX],
	       (unsigned long long)gDcn.dceByKind[DCN41_IRQ_VLINE0],
	       (unsigned long long)gDcn.dceByKind[DCN41_IRQ_DMCUB_OUTBOX]);
	N48LOG("dcn-state: per-OTG VUPDATE %llu %llu %llu %llu; VSTARTUP %llu %llu %llu %llu; "
	       "source %s (kind %u inst %u), storm guard %s",
	       (unsigned long long)gDcn.dceVupdate[0], (unsigned long long)gDcn.dceVupdate[1],
	       (unsigned long long)gDcn.dceVupdate[2], (unsigned long long)gDcn.dceVupdate[3],
	       (unsigned long long)gDcn.dceVstartup[0], (unsigned long long)gDcn.dceVstartup[1],
	       (unsigned long long)gDcn.dceVstartup[2], (unsigned long long)gDcn.dceVstartup[3],
	       gDcn.srcEnabled ? "ENABLED" : "off", gDcn.srcKind, gDcn.srcInst,
	       gDcn.stormTripped ? "TRIPPED" : "clear");

	scanLogState();   // One line, and only when a native client has ever taken the plane

	if (arg == 1) {
		// The allowlist, exercised against this card's own addresses, in the kernel.
		struct dcn41_allow_state probe {};
		const int pr = dcn41_allow_init(&probe, gDcn.seg, (uint32_t)(gDcn.dev ? gDcn.dev->rmmioSize / 4 : 0));
		const uint32_t legal   = gDcn.seg[2] + 0x1b88u;   // OTG0_OTG_GLOBAL_SYNC_STATUS
		const uint32_t smu     = 0x00016282u;             // regMP1_SMN_C2PMSG_66, the SMU mailbox
		const uint32_t indirect = 0x0000000eu;            // BIF_BX1_PCIE_INDEX2
		const uint32_t stray   = 0x0000a000u;             // GC BASE_IDX 1, one past the top range
		const bool okLegal = dcn41_allow_write(&probe, legal, 0u, "selftest");
		const bool okSmu   = dcn41_allow_write(&probe, smu, 0u, "selftest");
		const bool okInd   = dcn41_allow_write(&probe, indirect, 0u, "selftest");
		const bool okStray = dcn41_allow_write(&probe, stray, 0u, "selftest");
		N48LOG("dcn-selftest: init %s; legal %#010x -> %s; SMU %#010x -> %s; indirect %#010x -> %s; "
		       "stray %#010x -> %s; allowed %llu refused %llu (indirect %llu block %llu range %llu)",
		       dcn41_allow_reason_name(pr), legal, okLegal ? "ALLOWED" : "refused",
		       smu, okSmu ? "*** ALLOWED — BUG ***" : "refused",
		       indirect, okInd ? "*** ALLOWED — BUG ***" : "refused",
		       stray, okStray ? "*** ALLOWED — BUG ***" : "refused",
		       (unsigned long long)probe.allowed, (unsigned long long)probe.refused,
		       (unsigned long long)probe.by_reason[DCN41_ALLOW_INDIRECT],
		       (unsigned long long)probe.by_reason[DCN41_ALLOW_BLOCK],
		       (unsigned long long)probe.by_reason[DCN41_ALLOW_RANGE]);
		// NOTE: the legal address was classified, not written — dcn41_allow_write only decides.
		if (out && outCount > 12)
			out[12] = (uint64_t)((okLegal ? 1u : 0u) | (okSmu ? 2u : 0u) | (okInd ? 4u : 0u) |
			                     (okStray ? 8u : 0u));
	}

	if (out) {
		if (outCount > 0)  out[0]  = gDcn.armed ? 1u : 0u;
		if (outCount > 1)  out[1]  = gDcn.initStatus;
		if (outCount > 2)  out[2]  = (uint64_t)(int64_t)otg;
		if (outCount > 3)  out[3]  = frameCount;
		if (outCount > 4)  out[4]  = gss;
		if (outCount > 5)  out[5]  = gDcn.dceEntries;
		if (outCount > 6)  out[6]  = gDcn.dceByKind[DCN41_IRQ_VSTARTUP];
		if (outCount > 7)  out[7]  = gDcn.dceByKind[DCN41_IRQ_VUPDATE_NO_LOCK];
		if (outCount > 8)  out[8]  = spanNs;
		if (outCount > 9)  out[9]  = gDcn.allow.allowed;
		if (outCount > 10) out[10] = gDcn.allow.refused;
		if (outCount > 11) out[11] = (uint64_t)gDcn.srcEnabled << 8 |
		                             (uint64_t)gDcn.srcKind << 4 | (uint64_t)gDcn.srcInst;
	}
	return gDcn.armed ? 0u : (gDcn.initStatus == 0xFFFFFFFFu ? 1u : gDcn.initStatus);
}

// `accel dcnvbl <n>` — T2-VBL.
//   0  disable whatever we enabled (idempotent, safe to call when nothing is enabled)
//   1  enable VUPDATE_NO_LOCK on the lit OTG
//   2  enable VSTARTUP on the lit OTG
// One source at a time, by construction: an enable disables the previous one first.
uint32_t vbl(uint64_t arg, uint64_t *out, unsigned outCount) {
	n48hdmilease::Admission admission(gHdmiLease);
	if (!admission) { if(out){for(unsigned i=0;i<outCount;++i)out[i]=0;if(outCount)out[0]=n48scan::kBusy;} return n48scan::kBusy; }
	if (gDcn.initStatus == 0xFFFFFFFFu && gDcn.owner) (void)bind(gDcn.owner);
	flip_restore_if_held("entry to dcnvbl");
	if (!gDcn.armed) {
		N48LOG("dcn-vbl: display layer is not armed (status %u) — REFUSING", gDcn.initStatus);
		if (out && outCount > 0) out[0] = 0;
		return gDcn.initStatus;
	}
	if (arg > 2) {
		N48LOG("dcn-vbl: unknown argument %llu (0 off, 1 VUPDATE_NO_LOCK, 2 VSTARTUP) — REFUSING",
		       (unsigned long long)arg);
		return 2;
	}

	// Always disable what is currently on first: one source at a time is the whole point of
	// T2, and it also makes `dcnvbl 0` the unconditional escape hatch.
	if (gDcn.srcEnabled) {
		struct dcn41_irq off { gDcn.srcKind, gDcn.srcInst };
		gDcn.tag = "irqoff";
		const int r = dcn41_irq_set(&gDcn.d, off, false);
		N48LOG("dcn-vbl: disabled kind %u inst %u -> %d", off.kind, off.inst, r);
		gDcn.srcEnabled = false;
	}

	const int otg = lit_otg();
	uint32_t gssBefore = 0, gssAfter = 0, frameCount = 0;
	int rc = 0;
	if (otg >= 0) {
		struct dcn41_otg_irq_status st {};
		if (dcn41_otg_irq_status(&gDcn.d, (uint32_t)otg, &st) == DCN41_OK) gssBefore = st.raw;
		(void)dcn41_otg_get_frame_count(&gDcn.d, (uint32_t)otg, &frameCount);
	}

	if (arg == 0) {
		gDcn.stormTripped = false;
		N48LOG("dcn-vbl: all DCN interrupt sources are off (lit OTG %d, GLOBAL_SYNC_STATUS %#010x, "
		       "frame count %u); DCE entries so far %llu",
		       otg, gssBefore, frameCount, (unsigned long long)gDcn.dceEntries);
	} else {
		if (otg < 0) {
			N48LOG("dcn-vbl: no OTG is master-enabled — REFUSING to enable a source with no lit pipe");
			return 3;
		}
		struct dcn41_irq on {
			(uint8_t)(arg == 1 ? DCN41_IRQ_VUPDATE_NO_LOCK : DCN41_IRQ_VSTARTUP),
			(uint8_t)otg
		};
		// Reset the measurement window so a rate can be computed from this enable alone.
		gDcn.firstEntryNs = 0;
		gDcn.lastEntryNs = 0;
		gDcn.entriesAtEnable = gDcn.dceEntries;
		gDcn.logBudget = kDceLogBudget;
		gDcn.tag = "irqset";
		rc = dcn41_irq_set(&gDcn.d, on, true);
		struct dcn41_otg_irq_status st {};
		if (dcn41_otg_irq_status(&gDcn.d, (uint32_t)otg, &st) == DCN41_OK) gssAfter = st.raw;
		if (rc == DCN41_OK) {
			gDcn.srcEnabled = true;
			gDcn.srcKind = on.kind;
			gDcn.srcInst = on.inst;
			gDcn.enabledAtNs = now_ns();
			gDcn.stormTripped = false;
		}
		N48LOG("dcn-vbl: ENABLE kind %u (%s) on OTG %d -> %d; GLOBAL_SYNC_STATUS %#010x -> %#010x "
		       "(VSTARTUP_INT_EN %u, VUPDATE_NO_LOCK_INT_EN %u); frame count %u; "
		       "entries at enable %llu",
		       on.kind, arg == 1 ? "VUPDATE_NO_LOCK" : "VSTARTUP", otg, rc, gssBefore, gssAfter,
		       st.vstartup_int_en, st.vupdate_no_lock_int_en, frameCount,
		       (unsigned long long)gDcn.entriesAtEnable);
		// The enable is a read-modify-write of ONE register; if the allowlist refused it, the
		// read-back above shows the enable bit still clear and the refusal is already logged
		// and counted. That distinction is exactly what T2's falsifier needs.
	}

	if (out) {
		if (outCount > 0)  out[0]  = gDcn.armed ? 1u : 0u;
		if (outCount > 1)  out[1]  = (uint64_t)(int64_t)rc;
		if (outCount > 2)  out[2]  = (uint64_t)(int64_t)otg;
		if (outCount > 3)  out[3]  = frameCount;
		if (outCount > 4)  out[4]  = gssBefore;
		if (outCount > 5)  out[5]  = gssAfter;
		if (outCount > 6)  out[6]  = gDcn.dceEntries;
		if (outCount > 7)  out[7]  = gDcn.entriesAtEnable;
		if (outCount > 8)  out[8]  = gDcn.allow.allowed;
		if (outCount > 9)  out[9]  = gDcn.allow.refused;
		if (outCount > 10) out[10] = gDcn.allow.last_refused_abs;
		if (outCount > 11) out[11] = (uint64_t)gDcn.srcEnabled << 8 |
		                             (uint64_t)gDcn.srcKind << 4 | (uint64_t)gDcn.srcInst;
		if (outCount > 12) out[12] = gDcn.srcEnabled ? gDcn.enabledAtNs : 0;
	}
	return (rc == DCN41_OK) ? 0u : (uint32_t)(0x80u | ((uint32_t)-rc & 0x7fu));
}


// `accel dcnflip <n>` — T3-FLIP.
//   0        restore the console plane unconditionally and report. Idempotent, allocates nothing,
//            safe to run at any time from any state. THE EMERGENCY COMMAND.
//   1        phase (a): flip in, one frame, machine witnesses, flip back immediately.
//   2..30     phase (b): the same, holding the test pattern for that many SECONDS so a person can
//            see it, then the same unconditional restore.
//
// Everything between the flip in and the restore runs INSIDE THIS KERNEL CALL, so a dropped ssh
// session cannot strand the display: the caller dying does not stop a kernel call that has already
// begun. On top of that the interrupt watchdog (see ihEntry) restores from the work loop if the hold
// overruns its frame cap, and `flipHeld` makes the next dcnstate/dcnvbl/dcnflip restore as well.
uint32_t flip(uint64_t arg, uint64_t *out, unsigned outCount) {
	n48hdmilease::Admission admission(gHdmiLease);
	if (!admission) { if(out){for(unsigned i=0;i<outCount;++i)out[i]=0;if(outCount)out[0]=n48scan::kBusy;} return n48scan::kBusy; }
	if (gDcn.initStatus == 0xFFFFFFFFu && gDcn.owner) (void)bind(gDcn.owner);
	flip_restore_if_held("entry to dcnflip");

	uint64_t addrBack = 0;
	uint32_t st = 0;
	uint32_t c0rg = 0, c0b = 0, c1rg = 0, c1b = 0, t0rg = 0, t0b = 0, t1rg = 0, t1b = 0;
	uint32_t r0rg = 0, r0b = 0;
	uint32_t aw = 0, ah = 0, witness = 0, holdMs = 0, framesHeld = 0;
	bool pendNow = false, pendAfter = false, otgEnabled = false;
	uint64_t earliest = 0;
	clock_sec_t s0 = 0, s1 = 0; clock_nsec_t n0 = 0, n1 = 0;

	if (!gDcn.armed) {
		N48LOG("dcn-flip: display layer is not armed (status %u) — REFUSING", gDcn.initStatus);
		st = gDcn.initStatus ? gDcn.initStatus : 1u;
		goto report;
	}

	if (arg == 0) {
		// Restore only. If we never prepared, there is nothing of ours on screen; still read the
		// plane back so the caller can verify it.
		if (gDcn.flipPrepared) flip_restore("explicit dcnflip 0");
		// On a native boot the plane may belong to the N48N scanout path (which never sets flipPrepared): the same
		// shared restore the client's Release / close / death and the watchdog run. A no-op unless a native client took the plane.
		scanEscape("explicit dcnflip 0");
		(void)dcn41_hubp_read_primary_addr(&gDcn.d, gDcn.flipHubp, &addrBack);
		N48LOG("dcn-flip: dcnflip 0 — plane address now %#llx (console was %#llx); held %d, "
		       "flips in %llu out %llu, watchdog restores %llu",
		       (unsigned long long)addrBack, (unsigned long long)gDcn.origMc,
		       gDcn.flipHeld ? 1 : 0, (unsigned long long)gDcn.flipsIn,
		       (unsigned long long)gDcn.flipsOut, (unsigned long long)gDcn.watchdogRestores);
		goto report;
	}
	if (arg > 30u) {
		N48LOG("dcn-flip: hold %llu is above the 30 s cap — REFUSING", (unsigned long long)arg);
		st = 0x20u;
		goto report;
	}
	holdMs = (arg == 1u) ? 0u : (uint32_t)arg * 1000u;

	st = flip_prepare();
	if (st) goto report;

	// The CRC window is the OTG's own active raster (2560x1440 on this machine) — the CRC is taken
	// at the timing generator, AFTER the DPP scaler, so it is in raster space, not plane space.
	(void)dcn41_otg_get_active_size(&gDcn.d, gDcn.flipOtg, &otgEnabled, &aw, &ah);
	if (!otgEnabled || aw == 0 || ah == 0) {
		N48LOG("dcn-flip: OTG %u reports no active size — REFUSING", gDcn.flipOtg);
		st = 0x21u;
		goto report;
	}
	crc_enable(gDcn.flipOtg, aw, ah);
	wait_frames(gDcn.flipOtg, 3);
	crc_read(gDcn.flipOtg, &c0rg, &c0b);
	wait_frames(gDcn.flipOtg, 2);
	crc_read(gDcn.flipOtg, &c1rg, &c1b);

	// The completion witness AND the watchdog: VUPDATE_NO_LOCK, proven on hardware in.
	gDcn.heldFrames = 0;
	gDcn.heldFrameCap = (holdMs + 4000u) / 16u;
	{
		struct dcn41_irq on { (uint8_t)DCN41_IRQ_VUPDATE_NO_LOCK, (uint8_t)gDcn.flipOtg };
		gDcn.tag = "irqset";
		(void)dcn41_irq_set(&gDcn.d, on, true);
		gDcn.srcEnabled = true; gDcn.srcKind = on.kind; gDcn.srcInst = on.inst;
	}

	// ---- THE FLIP. flipHeld is set BEFORE the write, so every restore path already knows. ----
	gDcn.flipHeld = true;
	clock_get_calendar_nanotime(&s0, &n0);
	st = (uint32_t)(int32_t)(-flip_program(gDcn.testMc, "flipin"));
	gDcn.flipsIn++;
	(void)dcn41_hubp_is_flip_pending(&gDcn.d, gDcn.flipHubp, &pendNow, &earliest);
	N48LOG("dcn-flip: FLIP IN to %#llx at wall %llu.%09u — status %u, flip pending now %d, "
	       "hold %u ms, watchdog cap %u frames",
	       (unsigned long long)gDcn.testMc, (unsigned long long)s0, (unsigned)n0, st,
	       pendNow ? 1 : 0, holdMs, gDcn.heldFrameCap);

	wait_frames(gDcn.flipOtg, 2);
	(void)dcn41_hubp_is_flip_pending(&gDcn.d, gDcn.flipHubp, &pendAfter, &earliest);
	crc_read(gDcn.flipOtg, &t0rg, &t0b);
	wait_frames(gDcn.flipOtg, 2);
	crc_read(gDcn.flipOtg, &t1rg, &t1b);

	// ---- the hold, in slices, abortable by the watchdog ----
	for (uint32_t done = 0; done < holdMs && gDcn.flipHeld; done += 250u) IOSleep(250);

	// ---- THE RESTORE. Unconditional. ----
	//: read the watchdog counter BEFORE the restore zeroes it, or the log reports 0 frames
	// after a fifteen-second hold and reads as if the watchdog never counted.
	framesHeld = gDcn.heldFrames;
	flip_restore(arg == 1u ? "phase (a), one frame" : "end of the visible hold");
	clock_get_calendar_nanotime(&s1, &n1);
	wait_frames(gDcn.flipOtg, 3);
	crc_read(gDcn.flipOtg, &r0rg, &r0b);
	(void)dcn41_hubp_read_primary_addr(&gDcn.d, gDcn.flipHubp, &addrBack);

	{
		struct dcn41_irq off { gDcn.srcKind, gDcn.srcInst };
		gDcn.tag = "irqoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
	}
	crc_disable(gDcn.flipOtg);

	witness = (pendNow ? 1u : 0u) | (pendAfter ? 0u : 2u)
	        | ((earliest == gDcn.testMc) ? 4u : 0u)
	        | ((addrBack == gDcn.origMc) ? 8u : 0u)
	        | (((c0rg != t0rg) || (c0b != t0b)) ? 16u : 0u)
	        | (((r0rg == c0rg) && (r0b == c0b)) ? 32u : 0u)
	        | ((c0rg == c1rg && c0b == c1b) ? 64u : 0u);
	N48LOG("dcn-flip: VISIBLE WINDOW wall %llu.%09u -> %llu.%09u (%u ms requested); held frames %u",
	       (unsigned long long)s0, (unsigned)n0, (unsigned long long)s1, (unsigned)n1, holdMs,
	       framesHeld);
	N48LOG("dcn-flip: CRC console %08x/%08x and %08x/%08x; test %08x/%08x and %08x/%08x; "
	       "restored %08x/%08x", c0rg, c0b, c1rg, c1b, t0rg, t0b, t1rg, t1b, r0rg, r0b);
	N48LOG("dcn-flip: WITNESS %#x — pending-now %d, pending-cleared %d, earliest-inuse==test %d, "
	       "address-restored %d, CRC-changed %d, CRC-returned %d, console-CRC-stable %d; "
	       "plane now %#llx (console %#llx); allowlist allowed %llu refused %llu",
	       witness, (witness & 1) ? 1 : 0, (witness & 2) ? 1 : 0, (witness & 4) ? 1 : 0,
	       (witness & 8) ? 1 : 0, (witness & 16) ? 1 : 0, (witness & 32) ? 1 : 0,
	       (witness & 64) ? 1 : 0, (unsigned long long)addrBack, (unsigned long long)gDcn.origMc,
	       (unsigned long long)gDcn.allow.allowed, (unsigned long long)gDcn.allow.refused);
	if (addrBack != gDcn.origMc) {
		N48LOG("dcn-flip: *** THE PLANE DID NOT RESTORE *** reprogramming once more");
		flip_restore("restore verification failed");
		(void)dcn41_hubp_read_primary_addr(&gDcn.d, gDcn.flipHubp, &addrBack);
		N48LOG("dcn-flip: after the second restore the plane reads %#llx", (unsigned long long)addrBack);
	}

report:
	if (out) {
		if (outCount > 0)  out[0]  = gDcn.armed ? 1u : 0u;
		if (outCount > 1)  out[1]  = st;
		if (outCount > 2)  out[2]  = (uint64_t)gDcn.flipOtg | ((uint64_t)gDcn.flipHubp << 8);
		if (outCount > 3)  out[3]  = gDcn.origMc;
		if (outCount > 4)  out[4]  = gDcn.testMc;
		if (outCount > 5)  out[5]  = witness;
		if (outCount > 6)  out[6]  = (uint64_t)c0rg | ((uint64_t)c0b << 32);
		if (outCount > 7)  out[7]  = (uint64_t)t0rg | ((uint64_t)t0b << 32);
		if (outCount > 8)  out[8]  = (uint64_t)r0rg | ((uint64_t)r0b << 32);
		if (outCount > 9)  out[9]  = gDcn.allow.allowed;
		if (outCount > 10) out[10] = gDcn.allow.refused;
		if (outCount > 11) out[11] = (uint64_t)gDcn.fbWidth | ((uint64_t)gDcn.fbHeight << 16)
		                           | ((uint64_t)gDcn.fbPitchPx << 32) | ((uint64_t)gDcn.fbPixFmt << 48);
		if (outCount > 12) out[12] = addrBack;
	}
	return st;
}


// ---- the same-mode re-timing: the first mode-set -----------------------------------------------
//
// `accel dcnmode <n>`:
//   0       READ-ONLY report, plus the emergency: if the live timing has drifted from the capture
//           taken before we ever wrote anything this boot, write that capture back and say so.
//   1       capture, write the identical values back, re-capture, require every dword to match.
//   2..30   the same with that many seconds of dwell between the write and the verification, so a
//           person can watch for a flicker and so the frame counter can be sampled across a window.
//
// WHY THIS IS THE SAFEST POSSIBLE FIRST MODE-SET. Nothing is computed. The values written are the
// values read one instruction earlier, so the raster cannot change: the failure mode "we computed a
// timing the monitor cannot show" does not exist here. What it does exercise is everything else a
// real mode-set needs - the register set, Linux's write order, the double buffering and the latch -
// on a live, lit, already-link-trained DisplayPort output. src/dcn41/dcn41_otg_timing.c holds the
// register table; its host tests prove that writing a capture back leaves a register model
// byte-identical, that each write carries the value read from that address, that the order is
// Linux's optc1_program_timing order, and that the write set never touches OTG_CONTROL, the update
// lock, the interrupt enables, the CRC or the flip registers.
//
// NOT DONE HERE, deliberately: the OTG update lock is NOT taken. Linux takes it when values change,
// to make them latch together; identical values have nothing to tear, and a lock left set would
// freeze the pipe. Taking it is a separate, later, opt-in step.
uint32_t mode(uint64_t arg, uint64_t *out, unsigned outCount) {
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) {
		if(out){for(unsigned i=0;i<outCount;++i)out[i]=0;if(outCount)out[0]=n48scan::kBusy;}
		return n48scan::kBusy;
	}
	if (gDcn.initStatus == 0xFFFFFFFFu && gDcn.owner) (void)bind(gDcn.owner);
	flip_restore_if_held("entry to dcnmode");

	struct dcn41_otg_timing before {}, after {};
	struct dcn41_timing_decoded db {}, da {};
	struct dcn41_otg_timing toWrite {};
	uint32_t st = 0, diffs = 0xFFFFFFFFu, fw = 0, fr = 0, dwellMs = 0;
	uint32_t f0 = 0, f1 = 0, stalls = 0, frames0 = 0, frames1 = 0, frames2 = 0;
	uint64_t rate0 = 0, rate1 = 0, rate2 = 0;
	bool realChange = false;
	int otg = -1, rcW = 0;

	if (!gDcn.armed) {
		N48LOG("dcn-mode: display layer is not armed (status %u) — REFUSING", gDcn.initStatus);
		st = gDcn.initStatus ? gDcn.initStatus : 1u;
		goto report;
	}
	// 0 read-only; 1..30 the same-mode re-timing with (arg) seconds of dwell; 101..130 the REAL
	// change (v_total + kVTotalDeltaLines) with (arg - 100) seconds of dwell. Anything else refused.
	realChange = (arg >= 101u && arg <= 130u);
	if (arg > 30u && !realChange) {
		N48LOG("dcn-mode: argument %llu is not 0, 1..30 or 101..130 — REFUSING",
		       (unsigned long long)arg);
		st = 0x20u;
		goto report;
	}
	otg = lit_otg();
	if (otg < 0) {
		N48LOG("dcn-mode: no OTG is master-enabled — REFUSING");
		st = 2u;
		goto report;
	}
	dwellMs = realChange ? (uint32_t)(arg - 100u) * 1000u
	                     : ((arg <= 1u) ? 0u : (uint32_t)arg * 1000u);

	if (dcn41_otg_read_timing(&gDcn.d, (uint32_t)otg, &before) != DCN41_OK) {
		N48LOG("dcn-mode: could not read OTG %d's timing — REFUSING", otg);
		st = 3u;
		goto report;
	}
	dcn41_otg_timing_decode(&before, &db);

	// The golden capture: the timing as it was BEFORE this kext ever wrote a timing register this
	// boot. Taken once, on the first dcnmode call of any kind, and never overwritten.
	if (!gDcn.goldenValid) {
		gDcn.golden = before;
		gDcn.goldenValid = true;
		N48LOG("dcn-mode: GOLDEN capture taken (OTG %d, before any timing write this boot)", otg);
	}

	N48LOG("dcn-mode: OTG %d timing — %ux%u active, h_total %u v_total %u, h sync %u v sync %u, "
	       "blank h %u..%u v %u..%u, vstartup %u vupdate %u/%u vready %u, master_en %u, lock held %u, "
	       "frame count %u",
	       otg, db.h_active, db.v_active, db.h_total, db.v_total, db.h_sync_width, db.v_sync_width,
	       db.h_blank_start, db.h_blank_end, db.v_blank_start, db.v_blank_end, db.vstartup,
	       db.vupdate_offset, db.vupdate_width, db.vready_offset, db.master_en, db.update_lock_held,
	       before.frame_count);
	for (uint32_t i = 0; i < DCN41_TIMING_W_COUNT; i++)
		N48LOG("dcn-mode:   W %-24s %#010x = %#010x", dcn41_timing_w_name(i),
		       gDcn.seg[2] + dcn41_timing_w_offset(i) + 0x80u * (uint32_t)otg, before.w[i]);
	for (uint32_t i = 0; i < DCN41_TIMING_R_COUNT; i++)
		N48LOG("dcn-mode:   R %-24s %#010x = %#010x", dcn41_timing_r_name(i),
		       gDcn.seg[2] + dcn41_timing_r_offset(i) + 0x80u * (uint32_t)otg, before.r[i]);

	if (arg == 0u) {
		// On a native boot the FULL golden set (every register a mode trial writes, taken at bind) is restored first - it also ends a running trial, which
		// restores and answers ABORT. Then the timing capture is re-read, so the drift check below judges the machine as it is now. A non-native boot skips all of this.
		if (mt_emergency_restore("dcnmode 0")) {
			(void)dcn41_otg_read_timing(&gDcn.d, (uint32_t)otg, &before);
			dcn41_otg_timing_decode(&before, &db);
		}
		// Read-only, plus the emergency restore if the live timing has drifted from the golden one.
		uint32_t gw = 0, gr = 0;
		const uint32_t drift = dcn41_otg_timing_diff(&gDcn.golden, &before, &gw, &gr);
		if (drift != 0 && gDcn.goldenValid && gDcn.golden.otg == (uint32_t)otg) {
			N48LOG("dcn-mode: *** the live timing differs from the golden capture in %u dword(s) "
			       "(first writable %s, first read-only %s) — RESTORING the golden capture ***",
			       drift, dcn41_timing_w_name(gw), dcn41_timing_r_name(gr));
			gDcn.tag = "modegold";
			rcW = dcn41_otg_write_timing(&gDcn.d, (uint32_t)otg, &gDcn.golden);
			gDcn.goldenRestores++;
			N48LOG("dcn-mode: golden restore status %d", rcW);
		} else {
			N48LOG("dcn-mode: dcnmode 0 — read-only; the live timing matches the golden capture "
			       "(%u dwords differ)", drift);
		}
		diffs = drift;
		goto report;
	}

	// ---- THE WRITE ----
	// Either the identical set (the proven same-mode re-timing) or, for arg 101..130, the same set
	// with ONE field changed: OTG_V_TOTAL, plus kVTotalDeltaLines lines. See the header comment.
	f0 = before.frame_count;
	toWrite = before;
	if (realChange) {
		const int adj = dcn41_otg_timing_adjust_v_total(&toWrite, kVTotalDeltaLines);
		if (adj != DCN41_OK) {
			N48LOG("dcn-mode: the v_total adjustment (%d lines) was REFUSED by the guard (%d) — "
			       "nothing written", kVTotalDeltaLines, adj);
			st = 0x50u;
			goto report;
		}
		// Measure the refresh we are about to change, so the claim is a comparison and not an assertion.
		rate0 = measure_refresh_mhz((uint32_t)otg, 2000, &frames0);
		N48LOG("dcn-mode: BEFORE the change — measured %llu mHz over %u frames in 2 s; "
		       "OTG_V_TOTAL %#010x -> %#010x (v_total %u -> %u)",
		       (unsigned long long)rate0, frames0, before.w[DCN41_TW_V_TOTAL],
		       toWrite.w[DCN41_TW_V_TOTAL], (before.w[DCN41_TW_V_TOTAL] & 0x7FFFu) + 1u,
		       (toWrite.w[DCN41_TW_V_TOTAL] & 0x7FFFu) + 1u);
	}
	gDcn.tag = realChange ? "modereal" : "modeset";
	rcW = dcn41_otg_write_timing(&gDcn.d, (uint32_t)otg, &toWrite);
	gDcn.retimings++;
	N48LOG("dcn-mode: WROTE %s timing set to OTG %d (%u registers) -> status %d; dwell %u ms",
	       realChange ? "a CHANGED" : "the identical", otg, DCN41_TIMING_W_COUNT, rcW, dwellMs);
	if (rcW != DCN41_OK) {
		st = 0x30u;
		// fall through to the unconditional restore below
	}

	wait_frames((uint32_t)otg, 2);

	// With the change in, measure again: this is the whole proof that the hardware really changed.
	if (realChange) {
		rate1 = measure_refresh_mhz((uint32_t)otg, 2000, &frames1);
		N48LOG("dcn-mode: WITH the change — measured %llu mHz over %u frames in 2 s (was %llu mHz)",
		       (unsigned long long)rate1, frames1, (unsigned long long)rate0);
	}

	// ---- the dwell, with a frame-counter STALL WATCHDOG ----
	// The values are identical, so there is no bad state to restore from; the real hazard is the OTG
	// stopping. That is what this watches for, and its answer is to write the capture back at once
	// and say so, rather than sit through the rest of the dwell.
	if (dwellMs) {
		uint32_t last = 0;
		(void)dcn41_otg_get_frame_count(&gDcn.d, (uint32_t)otg, &last);
		for (uint32_t done = 0; done < dwellMs; done += 250u) {
			IOSleep(250);
			uint32_t now = 0;
			if (dcn41_otg_get_frame_count(&gDcn.d, (uint32_t)otg, &now) != DCN41_OK) break;
			if (dcn41_frame_delta(last, now) == 0) {
				stalls++;
				gDcn.retimingStalls++;
				N48LOG("dcn-mode: *** STALL WATCHDOG — the frame counter did not advance in 250 ms "
				       "(stuck at %u) — writing the capture back NOW ***", now);
				gDcn.tag = "modestall";
				(void)dcn41_otg_write_timing(&gDcn.d, (uint32_t)otg, &before);   /* the ORIGINAL */
				break;
			}
			last = now;
		}
	}

	// ---- THE UNCONDITIONAL RESTORE: write the saved capture back on every path ----
	gDcn.tag = "moderestore";
	(void)dcn41_otg_write_timing(&gDcn.d, (uint32_t)otg, &before);
	wait_frames((uint32_t)otg, 2);

	if (dcn41_otg_read_timing(&gDcn.d, (uint32_t)otg, &after) != DCN41_OK) {
		N48LOG("dcn-mode: could not re-read OTG %d's timing", otg);
		st = st ? st : 4u;
		goto report;
	}
	dcn41_otg_timing_decode(&after, &da);
	diffs = dcn41_otg_timing_diff(&before, &after, &fw, &fr);
	f1 = after.frame_count;
	N48LOG("dcn-mode: VERIFY — %u dword(s) differ after the write-back (first writable %s, first "
	       "read-only %s); active %ux%u -> %ux%u; frame count %u -> %u (delta %u); stalls %u; "
	       "allowlist allowed %llu refused %llu",
	       diffs, diffs ? dcn41_timing_w_name(fw) : "none", diffs ? dcn41_timing_r_name(fr) : "none",
	       db.h_active, db.v_active, da.h_active, da.v_active, f0, f1,
	       dcn41_frame_delta(f0, f1), stalls,
	       (unsigned long long)gDcn.allow.allowed, (unsigned long long)gDcn.allow.refused);
	if (diffs != 0) {
		for (uint32_t i = 0; i < DCN41_TIMING_W_COUNT; i++)
			if (before.w[i] != after.w[i])
				N48LOG("dcn-mode:   DIFFERS %-24s %#010x -> %#010x", dcn41_timing_w_name(i),
				       before.w[i], after.w[i]);
		for (uint32_t i = 0; i < DCN41_TIMING_R_COUNT; i++)
			if (before.r[i] != after.r[i])
				N48LOG("dcn-mode:   DIFFERS(ro) %-24s %#010x -> %#010x", dcn41_timing_r_name(i),
				       before.r[i], after.r[i]);
		if (st == 0) st = 0x40u;
	}
	if (realChange) {
		rate2 = measure_refresh_mhz((uint32_t)otg, 2000, &frames2);
		N48LOG("dcn-mode: AFTER the restore — measured %llu mHz over %u frames in 2 s "
		       "(before %llu, with the change %llu)", (unsigned long long)rate2, frames2,
		       (unsigned long long)rate0, (unsigned long long)rate1);
	}
	if (dcn41_frame_delta(f0, f1) == 0) {
		N48LOG("dcn-mode: *** the frame counter did not advance across the whole operation — the OTG "
		       "may have stopped ***");
		if (st == 0) st = 0x41u;
	}

report:
	if (out) {
		if (outCount > 0)  out[0]  = gDcn.armed ? 1u : 0u;
		if (outCount > 1)  out[1]  = st;
		if (outCount > 2)  out[2]  = (uint64_t)(int64_t)otg;
		if (outCount > 3)  out[3]  = diffs;
		if (outCount > 4)  out[4]  = (uint64_t)db.h_active | ((uint64_t)db.v_active << 16)
		                           | ((uint64_t)db.h_total << 32) | ((uint64_t)db.v_total << 48);
		if (outCount > 5)  out[5]  = (uint64_t)da.h_active | ((uint64_t)da.v_active << 16)
		                           | ((uint64_t)da.h_total << 32) | ((uint64_t)da.v_total << 48);
		if (outCount > 6)  out[6]  = f0;
		if (outCount > 7)  out[7]  = f1;
		if (outCount > 8)  out[8]  = dcn41_frame_delta(f0, f1);
		if (outCount > 9)  out[9]  = gDcn.allow.allowed;
		if (outCount > 10) out[10] = gDcn.allow.refused;
		if (outCount > 11) out[11] = (uint64_t)stalls | ((uint64_t)gDcn.retimings << 16)
		                           | ((uint64_t)gDcn.goldenRestores << 32);
		if (outCount > 12) out[12] = (uint64_t)(rate0 & 0xFFFFFu) | ((uint64_t)(rate1 & 0xFFFFFu) << 20)
		                           | ((uint64_t)(rate2 & 0xFFFFFu) << 40)
		                           | ((uint64_t)(db.update_lock_held ? 1u : 0u) << 60)
		                           | ((uint64_t)(da.master_en ? 1u : 0u) << 61)
		                           | ((uint64_t)(realChange ? 1u : 0u) << 62);
	}
	return st;
}

// ---- build 0.0.518: flip mode (switch 74) and its unarmed A/B test ------------------------------
//
// Every access below goes through gDcn.d, the BOUND device (bind() above: allowlist armed first, then dcn41_dev_init with
// dcn_wreg as the only writer). The 0.0.515 read-only raster device (gLr) is never used here. HUBP0 only (T1: OTG0 + HUBP0);
// fmHubpGeom refuses unless OTG0 is the lit one. The one register-writing call is fmFlip ->
// dcn41_hubp_program_flip(HUBP0, mc, vmid 0, tmz 0, immediate false), whose writes are the ones dcnflip's 975 allowlisted
// writes already exercised, and which dcn41 refuses for any address outside the exact set {A, B} while flip mode holds it.

uint32_t fmArmed() { return gDcn.armed ? 1u : 0u; }

uint32_t fmTestFlipHeld() { return gDcn.flipHeld ? 1u : 0u; }

FmAdmission::FmAdmission() : admitted_(false) {
    if(gDisplayTopology.enter()){
        admitted_=gHdmiLease.enter();
        if(!admitted_)gDisplayTopology.leave();
    }
}
FmAdmission::~FmAdmission() {
    if(admitted_){gHdmiLease.leave();gDisplayTopology.leave();}
}

int fmHubpGeom(uint32_t *vpW, uint32_t *vpH, uint32_t *pitchPx, uint32_t *fmt, uint32_t *swMode) {
	if (!gDcn.armed) return DCN41_E_UNINIT;
	if (lit_otg() != 0) return DCN41_E_INST;
	const uint32_t dim   = dcn_rreg(&gDcn, hubp_reg(kOffViewportDim,  0u));
	const uint32_t pitch = dcn_rreg(&gDcn, hubp_reg(kOffSurfPitch,    0u));
	const uint32_t cfg   = dcn_rreg(&gDcn, hubp_reg(kOffSurfConfig,   0u));
	const uint32_t tile  = dcn_rreg(&gDcn, hubp_reg(kOffTilingConfig, 0u));
	*vpW = dim & 0xFFFFu; *vpH = (dim >> 16) & 0xFFFFu;
	*pitchPx = (pitch & 0xFFFFu) + 1u;          /* hubp401 writes surface_pitch - 1 */
	*fmt = cfg & 0x7Fu; *swMode = tile & 0x1Fu;
	return DCN41_OK;
}

int fmReadFront(uint32_t *pending, uint64_t *earliest) {
	if (!gDcn.armed) return DCN41_E_UNINIT;
	bool p = true;
	const int rc = dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &p, earliest);
	*pending = p ? 1u : 0u;
	return rc;
}

int fmReadPrimary(uint64_t *mc) {
	if (!gDcn.armed) return DCN41_E_UNINIT;
	return dcn41_hubp_read_primary_addr(&gDcn.d, 0u, mc);
}

int fmFlip(const FmAdmission &admission, uint64_t mc, const char *tag) {
	if (!admission) return DCN41_E_UNINIT;
	if (!gDcn.armed) return DCN41_E_UNINIT;
	gDcn.tag = tag;
	return dcn41_hubp_program_flip(&gDcn.d, 0u, mc, 0u, false, false);
}

// The exact flip set {A, B} (n 2) or none (n 0). Also seeds the device's request record from the programmed address when no
// flip was ever requested this boot (a software field only: Linux's hubp->request_address), so the pending test compares
// EARLIEST_INUSE against what the hardware was last told, not against 0.
int fmSetExact(const FmAdmission &admission, uint64_t a, uint64_t b, uint32_t n) {
	if (!admission) return DCN41_E_UNINIT;
	if (!gDcn.armed) return DCN41_E_UNINIT;
	if (n != 0u && !gDcn.d.hubp_request_valid[0]) {
		uint64_t cur = 0;
		const int r = dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur);
		if (r != DCN41_OK || cur == 0) return r != DCN41_OK ? r : DCN41_E_ADDR;
		gDcn.d.hubp_request_addr[0] = cur;
		gDcn.d.hubp_request_valid[0] = 1;
	}
	const uint64_t ab[2] = { a, b };
	return dcn41_dev_set_flip_exact(&gDcn.d, n ? ab : nullptr, n);
}

int fmFrameCount(uint32_t *fc) {
	if (!gDcn.armed) return DCN41_E_UNINIT;
	return dcn41_otg_get_frame_count(&gDcn.d, 0u, fc);
}

uint64_t fmAllowCounts(uint64_t *refused) {
	if (refused) *refused = gDcn.allow.refused;
	return gDcn.allow.allowed;
}

// The A/B test's CRC witness. OTG0 only (fmFlip and fmFrameCount are HUBP0/OTG0), the
// same crc_enable/crc_read/crc_disable dcnflip uses (: the CRC is taken at the timing generator over the active raster).
int fmCrcBegin(const FmAdmission &admission) {
	if (!admission) return DCN41_E_UNINIT;
	if (!gDcn.armed) return DCN41_E_UNINIT;
	if (lit_otg() != 0) return DCN41_E_INST;
	bool en = false;
	uint32_t aw = 0, ah = 0;
	if (dcn41_otg_get_active_size(&gDcn.d, 0u, &en, &aw, &ah) != DCN41_OK || !en || aw == 0 || ah == 0) return DCN41_E_INST;
	crc_enable(0u, aw, ah);
	wait_frames(0u, 3u);
	return DCN41_OK;
}

int fmCrcRead(uint32_t frames, uint32_t *rg, uint32_t *b) {
	if (!gDcn.armed) return DCN41_E_UNINIT;
	if (frames) wait_frames(0u, frames);
	crc_read(0u, rg, b);
	return DCN41_OK;
}

void fmCrcEnd(const FmAdmission &admission) {
	if (!admission) return;
	if (!gDcn.armed) return;
	crc_disable(0u);
}

// ---- build 0.0.603: native scanout (S2a). The plane is taken only while a native N48N client holds it ------------------------------
//
// WHAT THIS WRITES: HUBP0's flip registers through dcn41_hubp_program_flip (the sequence proven at, addresses confined to
// the console and the registered slots by n48scan::flip_target_ok on top of dcn41's window), and the VUPDATE_NO_LOCK enable/ack bits of the
// lit OTG through dcn41_irq_set / dcn41_irq_ack (the allowlist gates all of it). Nothing else.
//
// THE CONSOLE IS RESTORED BY ONE FUNCTION, scanRestore, shared by: ScanoutRelease, the N48N close / clientDied / stop path, a BoFree of a
// buffer the hardware is showing, `dcnflip 0` (scanEscape), and the watchdog thread (5 s idle, a rate-guard trip requested from the IRQ
// handler). It programs the console address, waits for the latch by POLLING (no interrupt needed), verifies, and only then drops the state.
//
// LOCKS: see ScanState. Every function here that takes gScan.lock does register I/O only under it; the waits are outside it.
static IOLock *scan_lock() {
	if (gScan.lock == nullptr) {
		IOLock *l = IOLockAlloc();
		if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gScan.lock)) IOLockFree(l);
	}
	return gScan.lock;
}

// (HDR stage 3) the scanned format of the DP desktop plane(s). HUBPn DCSURF_SURFACE_CONFIG.SURFACE_PIXEL_FORMAT and the
// DPPn CNVC_SURFACE_PIXEL_FORMAT (Linux hubp2_program_pixel_format / dpp3_cnv_setup: ARGB8888 = 8, ARGB2101010 = 10; FORMAT_CONTROL is the
// same for both). `pair`: pipes 0 and 3 (the 120/144/160 Hz ODM pair), else pipe 0 only (pipe 3's clock is off at 4K60). Caller holds the
// scan lock. Returns true when every pipe reads back `want`.
// `force` writes even when the registers already read `want` (they may show the value in use while another one is pending).
static bool scan_fmt_sync_locked(uint32_t want, bool pair, const char *why, bool force = false) {
	if ((want != 8u && want != 10u) || !gDcn.armed) return false;
	const uint32_t pipes[2] = { 0u, 3u };
	bool ok = true, changed = false;
	for (uint32_t i = 0; i < (pair ? 2u : 1u); ++i) {
		const uint32_t p = pipes[i];
		const uint32_t ha = hubp_reg(kOffSurfConfig, p);
		const uint32_t ca = gDcn.seg[2] + 0x0ccfu + 0x16bu * p;     // CNVC_CFGn_CNVC_SURFACE_PIXEL_FORMAT, DPP stride 0x16b
		const uint32_t h = dcn_rreg(&gDcn, ha), c = dcn_rreg(&gDcn, ca);
		if (h == UINT32_MAX || c == UINT32_MAX) { ok = false; continue; }
		const bool same = (h & 0x7Fu) == want && (c & 0x7Fu) == want;
		if (same && !(force && gScanFmtEver10)) continue;
		const char *saved = gDcn.tag; gDcn.tag = "scanfmt";
		if (same || (c & 0x7Fu) != want) dcn_wreg(&gDcn, ca, (c & ~0x7Fu) | want);
		if (same || (h & 0x7Fu) != want) dcn_wreg(&gDcn, ha, (h & ~0x7Fu) | want);
		gDcn.tag = saved;
		if (!same) changed = true;
		ok = ok && (dcn_rreg(&gDcn, ha) & 0x7Fu) == want && (dcn_rreg(&gDcn, ca) & 0x7Fu) == want;
	}
	if (changed) {
		const uint64_t n = ++gScanFmtSwitches;
		if (n <= 16u || (n & 255u) == 0u)
			N48LOG("n48scan: desktop plane now %s (%s, %s pipe%s); switch %llu%s", want == 10u ? "ARGB2101010 (10 bpc)" : "ARGB8888 (8 bpc)", why,
			       pair ? "both" : "one", pair ? "s" : "", (unsigned long long)n, ok ? "" : " - READ-BACK DIFFERS");
	}
	return ok;
}
// The format a Present of `want` scans now (scan lock held): 8 while a hold is up. The caller records `want` in gScanFmtLast
// only after its flip / submit succeeded (the resume must describe the buffer really on screen).
static uint32_t scan_fmt_effective_locked(uint32_t want) {
	if (__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE)) return 8u;
	return (__atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) || __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE)) ? 8u : want;
}
// What a Present of `slot` asks for: 10 when the call itself says so (flags bit 0 / reserved0 bit 0, root tools) or the bundle
// noted the slot as ARGB2101010; 8 otherwise and after the 10-bit path latched off.
static uint32_t scan_slot_fmt_locked(uint32_t slot, bool flag10) {
	if (__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE)) return 8u;
	return (flag10 || (slot < 3u && gScanSlotFmt[slot] == 10u)) ? 10u : 8u;
}
// A Present is NEVER refused for the format (a refused Present makes the bundle fail closed and the desktop is gone). A plane
// that does not take ARGB2101010 latches the 10-bit path off for the boot and goes back to 8: wrong colours at worst, never no picture.
// The verdict is taken over kFmtMissMax Presents in a row, not one read-back: should these double-buffered registers show the value in
// use until the next VUPDATE, the first read-back after a write differs and the next Present finds 10.
static void scan_fmt_apply_locked(uint32_t want, bool pair, const char *why) {
	constexpr uint32_t kFmtMissMax = 8u;
	if (want == 10u) gScanFmtEver10 = 1u;
	if (scan_fmt_sync_locked(want, pair, why)) { if (want == 10u) gScanFmtMiss = 0u; return; }
	if (want != 10u || ++gScanFmtMiss < kFmtMissMax) return;
	if (!__atomic_exchange_n(&gScanFmtDead, 1u, __ATOMIC_ACQ_REL))
		N48LOG("n48scan: the desktop plane did not take ARGB2101010 in %u Presents (%s): 10-bit scanout is OFF for this boot, the plane stays ARGB8888", kFmtMissMax, why);
	(void)scan_fmt_sync_locked(8u, pair, "10-bit latched off", true);
}
struct ScanGeom { uint32_t w, h, pitchPx, fmt, sw; bool dcc; };
// HUBP0's plane geometry, read from the hardware (5 register reads). Caller holds the lock or is single-threaded.
static void scan_read_geom(ScanGeom *g) {
	const uint32_t dim   = dcn_rreg(&gDcn, hubp_reg(kOffViewportDim,  0u));
	const uint32_t pitch = dcn_rreg(&gDcn, hubp_reg(kOffSurfPitch,    0u));
	const uint32_t cfg   = dcn_rreg(&gDcn, hubp_reg(kOffSurfConfig,   0u));
	const uint32_t tile  = dcn_rreg(&gDcn, hubp_reg(kOffTilingConfig, 0u));
	const uint32_t ctl   = dcn_rreg(&gDcn, hubp_reg(kOffSurfControl,  0u));
	g->w = dim & 0xFFFFu; g->h = (dim >> 16) & 0xFFFFu;
	g->pitchPx = (pitch & 0xFFFFu) + 1u;        /* hubp401 writes surface_pitch - 1 */
	g->fmt = cfg & 0x7Fu; g->sw = tile & 0x1Fu;
	g->dcc = (ctl & 0x2u) != 0u;                /* HUBPREQ0_DCSURF_SURFACE_CONTROL.PRIMARY_SURFACE_DCC_EN */
}

// The four fields that make the restore exact (n48scan::restore_exact). Acquire only.
struct ScanExact { uint32_t vmid; bool tmz; uint32_t flipType; uint32_t vpStart; };
static void scan_read_exact(ScanExact *x) {
	x->vmid     = dcn_rreg(&gDcn, hubp_reg(kOffVmidSettings, 0u)) & 0xFu;                 /* HUBPREQ0_VMID_SETTINGS_0.VMID */
	x->tmz      = (dcn_rreg(&gDcn, hubp_reg(kOffSurfControl, 0u)) & 0x1u) != 0u;          /* DCSURF_SURFACE_CONTROL.PRIMARY_SURFACE_TMZ */
	x->flipType = (dcn_rreg(&gDcn, hubp_reg(kOffFlipControl, 0u)) >> 1) & 0x1u;           /* DCSURF_FLIP_CONTROL.SURFACE_FLIP_TYPE */
	x->vpStart  = dcn_rreg(&gDcn, hubp_reg(kOffViewportStart, 0u));                       /* HUBP0_DCSURF_PRI_VIEWPORT_START (x and y) */
}

// The paired path preserves logical3840 width while each physical viewport is1920.
// No allocation geometry is inferred from the half-width HUBP registers.
static bool scan_pair_geometry_locked() {
    if(gScan.width!=3840 || gScan.height!=2160 || gScan.pitchPx<3840)return false;
    for(uint32_t k=0;k<2;++k) {
        const uint32_t pipe=k?3u:0u;
        const uint32_t dim=dcn_rreg(&gDcn,hubp_reg(kOffViewportDim,pipe));
        const uint32_t pitch=dcn_rreg(&gDcn,hubp_reg(kOffSurfPitch,pipe));
        const uint32_t cfg=dcn_rreg(&gDcn,hubp_reg(kOffSurfConfig,pipe));
        const uint32_t tile=dcn_rreg(&gDcn,hubp_reg(kOffTilingConfig,pipe));
        const uint32_t ctl=dcn_rreg(&gDcn,hubp_reg(kOffSurfControl,pipe));
        const uint32_t vmid=dcn_rreg(&gDcn,hubp_reg(kOffVmidSettings,pipe));
        const uint32_t flip=dcn_rreg(&gDcn,hubp_reg(kOffFlipControl,pipe));
        const uint32_t start=dcn_rreg(&gDcn,hubp_reg(kOffViewportStart,pipe));
        if(dim!=((2160u<<16)|1920u) || (pitch&0xffffu)+1u!=gScan.pitchPx ||
            ((cfg&0x7fu)!=8u&&(cfg&0x7fu)!=10u) || (tile&0x1fu)!=0 || (ctl&3u)!=0 ||   /* 0.0.996: 8 or 10 bpc ARGB */
            (vmid&0xfu)!=0 || (flip&2u)!=0 || start!=(pipe==3u?1920u:0u))return false;
    }
    return true;
}
static void scan_pair_fault_locked(n48dppair::Fault why) {
    n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,true);
    n48dppair::fail(gScan.dpPair,why);
    n48dpscan::fault(gScan.dpHold,n48dpscan::Transition);
    gScan.restoreFailed=true;
}
static bool scan_pair_poll_locked(bool byIrq) {
// VCN50-BEGIN
    // dal_dp_clock_held validates the entire VCN50 window, including during
    // its writer. No thermal-style blanket skip is used for a VCN bracket.
// VCN50-END
    if(!gScan.dpPair.live || gScan.dpHold.faulted)return false;
    if(gScan.dpPrivateTable){
        // roadmap-4k160 886: a temperature reading holds the clock lock and moves the traffic serial for a few milliseconds; a "not held"
        // that overlaps one says nothing about the clock (n48tmon::reading_overlaps). 885 took it for a fault and froze the 4K display.
        const uint32_t e1=amdgpu::dal_dp_thermal_monitor_epoch();
        const bool held=amdgpu::dal_dp_clock_held(gScan.dpLeaseToken);
        const uint32_t e2=amdgpu::dal_dp_thermal_monitor_epoch();
// VCN50-BEGIN
        if(!held&&n48vcn50::window()){
            n48vcn50::requestFault(uint32_t(n48dpclock::Readback));
            scan_pair_fault_locked(n48dppair::Fault::Readback);return false;
        }
// VCN50-END
        if(!held&&!n48tmon::reading_overlaps(e1,e2)){
            scan_pair_fault_locked(n48dppair::Fault::Readback);return false;
        }
    }
    if(!gHdmiLease.presentation_owner(gScan.dpLeaseToken) ||
        !amdgpu::dal_hdmi_owned(gScan.dpLeaseToken) || !scan_pair_geometry_locked()) {
        scan_pair_fault_locked(n48dppair::Fault::Mismatch);return false;
    }
    const bool latched=n48dppair::poll(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,now_ns());
    if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
    if(latched) {
        n48dm::observe_latch(gScan.observationScope,0,gScan.gen,9u); // one logical DP, HUBP0+3
        const uint64_t t=now_ns();if(!gScan.firstLatchNs)gScan.firstLatchNs=t;
        gScan.lastLatchNs=t;if(byIrq)++gScan.latchIrq;else ++gScan.latchPoll;
    }
    return latched;
}

// One observation of HUBP0: resolves a pending Present into a latch. Caller holds gScan.lock. The latch is the RAW DCSURF_FLIP_CONTROL.SURFACE_FLIP_PENDING
// bit clearing (a VUPDATE accepted the address); EARLIEST_INUSE is read too but only feeds the reuse rule (see n48scan::latch_observe).
static bool scan_poll_locked(bool byIrq) {
	if (gScan.dpPair.live) return scan_pair_poll_locked(byIrq);
	if (n48dpscan::blocks(gScan.dpHold)) return false; // never infer a two-pipe latch from HUBP0
	uint32_t raw = 0;
	const uint64_t fcNow = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK ? n48scan::fc_extend(gScan.fc, raw) : gScan.fc.v;
	if (!gScan.tbl.pendActive) return false;
	const uint32_t fcr = dcn_rreg(&gDcn, hubp_reg(kOffFlipControl, 0u));
	if (fcr == 0xFFFFFFFFu) return false;                               // a dead read is "still pending", never a latch
	if (!n48scan::latch_observe(gScan.tbl, (fcr & 0x100u) != 0u, fcNow)) return false;
	const uint64_t t = now_ns();
	if (gScan.firstLatchNs == 0) gScan.firstLatchNs = t;
	gScan.lastLatchNs = t;
	if (byIrq) gScan.latchIrq++; else gScan.latchPoll++;
	n48dm::observe_latch(gScan.observationScope,0,gScan.gen,1u);
	return true;
}

// The interrupt path (see the declaration before ihEntry). VUPDATE_NO_LOCK: one per frame; here it is the latch witness and the rate guard's input.
static bool scanIrq(const struct dcn41_irq &irq, uint64_t nowNs, int *ar) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return false;}

	IOLock *l = gScan.lock;
	if (l == nullptr) return false;
	IOLockLock(l);
	if (!gScan.acquired) { IOLockUnlock(l); return false; }        // released between the caller's test and the lock: the caller acks
	gDcn.tag = "irqack";
	*ar = dcn41_irq_ack(&gDcn.d, irq);
	if (n48scan::storm_note(gScan.storm, nowNs)) {
		// Disable what we enabled; the restore itself sleeps, so the WATCHDOG THREAD performs it (never this handler).
		struct dcn41_irq off { gDcn.srcKind, gDcn.srcInst };
		gDcn.tag = "stormoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
		gDcn.stormTripped = true;
		gScan.stormTrips++;
        n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,true);
		if (n48dpscan::blocks_stop(gScan.dpHold)) {
			n48dpscan::fault(gScan.dpHold, n48dpscan::IrqStorm);
			gScan.restoreFailed = true;
		}
		gScan.wantRestore = true; gScan.wantWhy = "IRQ storm guard (rate)";
		N48LOG("n48scan: STORM GUARD - more than %u DCE interrupts in %llu ms; source disabled by the handler, console restore requested from the watchdog",
		       n48scan::kStormLimit, (unsigned long long)(n48scan::kStormWindowNs / 1000000ull));
	}
	if (irq.kind == DCN41_IRQ_VUPDATE_NO_LOCK && irq.inst == 0u) {
		gScan.vupdates++;
		vrr_vupdate_locked();
		if (!gScan.restoring && !scan_poll_locked(true)) n48scan::note_vupdate_no_latch(gScan.tbl);
	}
	IOLockUnlock(l);
	return true;
}

// Restore the console plane. Idempotent. `force`: also act when nothing is acquired but HUBP0 is not on the console recorded earlier
// (the `dcnflip 0` escape after a restore that failed). `expectGen` nonzero: only if that acquisition is still the current one.
// out[0] = verified (1/0), out[1] = HUBP0's programmed address after. Returns 0.
static uint32_t scan_restore(const char *why, bool force, uint32_t expectGen, uint64_t *out) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return n48scan::kBusy;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr) { if (out) { out[0] = 1; out[1] = 0; } return 0; }
	IOLockLock(l);
	if (expectGen != 0u && gScan.gen != expectGen) { IOLockUnlock(l); if (out) { out[0] = 1; out[1] = 0; } return 0; }
    n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,true);
	if (n48dpscan::blocks_stop(gScan.dpHold)) {
		n48dpscan::fault(gScan.dpHold, n48dpscan::OwnerRelease);
		gScan.restoreFailed = true;
		IOLockUnlock(l);
		if (out) { out[0] = 0; out[1] = 0; }
		return n48scan::kNotReady; // no automatic flip/teardown; native owner retains allocation
	}
	if (gScan.restoring) {
		// Another thread is restoring: wait for it (the lock is dropped around every wait), bounded at 2 s.
		for (uint32_t i = 0; i < 2000u && gScan.restoring; i++) { IOLockUnlock(l); IOSleep(1); IOLockLock(l); }
		uint64_t cur = 0;
		const bool ok = !gScan.restoring && gDcn.armed && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK && cur == gScan.consoleMc;
		IOLockUnlock(l);
		if (out) { out[0] = ok ? 1u : 0u; out[1] = cur; }
		return 0;
	}
	uint64_t plane = 0;
	const bool planeOk = gDcn.armed && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &plane) == DCN41_OK;
	const bool need = gScan.acquired || (force && gScan.haveConsole && planeOk && plane != gScan.consoleMc);
	if (!need) {
		// Nothing to do. The verdict is still honest: a console learned earlier that the plane is NOT on (a failed restore, or a stray
		// flip) reads as NOT verified, so an idempotent second Release never turns a failure into a success.
		const bool ok = !gScan.haveConsole || (planeOk && plane == gScan.consoleMc);
		if (gScan.haveConsole && planeOk) gScan.restoreFailed = !ok;
		IOLockUnlock(l);
		if (out) { out[0] = ok ? 1u : 0u; out[1] = planeOk ? plane : 0; }
		return 0;
	}
	gScan.restoring = true;
	(void)scan_fmt_sync_locked(8u, gScan.dpPair.live, "console restore", true);   // The console buffer is ARGB8888
	gScanFmtLast = 8u;
	gScanSlotFmt[0] = gScanSlotFmt[1] = gScanSlotFmt[2] = 8u;   // The bundle notes a 10-bit slot again before each of its Presents
	const uint64_t consoleMc = gScan.consoleMc;
	const uint64_t t0 = now_ns();
	uint64_t pres = gScan.tbl.presents, lat = gScan.tbl.latched, rep = gScan.tbl.replaced, rpt = gScan.tbl.repeats;
	bool verified = false;
	// The machine (n48scan::restore_next) decides every step; this loop only performs them. The lock is held for register I/O only and is
	// dropped around every sleep, so the interrupt handler can never wait on a sleeper.
	RestoreSm sm;
	restore_begin(sm, consoleMc);
	RestoreAct act = restore_next(sm, false, 0ull, 0ull, true);
	while (act != kActDone) {
		if (act == kActProgram) {
			gDcn.tag = "scanback";
			const int pr = dcn41_hubp_program_flip(&gDcn.d, 0u, consoleMc, 0u, false, false);
			if (pr != DCN41_OK) N48LOG("n48scan: RESTORE attempt %u: programming the console %#llx returned %d", sm.attempts, (unsigned long long)consoleMc, pr);
			act = kActPoll;
			continue;
		}
		IOLockUnlock(l);
		IOSleep(1);                       // a VUPDATE latches within one frame; polled, never waited for by interrupt
		IOLockLock(l);
		bool pend = true; uint64_t early = 0, cur = 0;
		const bool rd = dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) == DCN41_OK && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK;
		act = restore_next(sm, rd, cur, early, pend);
	}
	const uint32_t attempts = sm.attempts;
	// (3) verification read and the state teardown, under the lock
	bool pend = true; uint64_t early = 0, cur = 0;
	const bool rd = dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) == DCN41_OK && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK;
	verified = rd && restore_verified(cur, early, pend, consoleMc);
	if (gDcn.srcEnabled && gDcn.srcKind == (uint8_t)DCN41_IRQ_VUPDATE_NO_LOCK && gDcn.srcInst == 0u) {
		struct dcn41_irq off { gDcn.srcKind, gDcn.srcInst };
		gDcn.tag = "scanirqoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
	}
	table_init(gScan.tbl, consoleMc, gScan.consoleBytes);
	gScan.acquired = false;
	gScan.wantRestore = false; gScan.wantWhy = nullptr;
	gScan.restores++;
	if (!verified) gScan.restoreFailures++;
	gScan.restoreFailed = !verified;
	__atomic_store_n(&gScan.active, 0u, __ATOMIC_RELEASE);
	gScan.restoring = false;
	N48LOG("n48scan: RESTORE (%s) -> console %#llx: plane reads %#llx, EARLIEST_INUSE %#llx, pending %d -> %s after %u attempt(s) in %llu us; "
	       "this session: presents %llu latched %llu replaced %llu repeats %llu",
	       why, (unsigned long long)consoleMc, (unsigned long long)cur, (unsigned long long)early, pend ? 1 : 0,
	       verified ? "VERIFIED" : "*** NOT VERIFIED - run `dcnflip 0` again, then reboot if it persists ***", attempts,
	       (unsigned long long)((now_ns() - t0) / 1000ull), (unsigned long long)pres, (unsigned long long)lat, (unsigned long long)rep, (unsigned long long)rpt);
	IOLockUnlock(l);
	if (out) { out[0] = verified ? 1u : 0u; out[1] = cur; }
	return 0;
}

// The watchdog thread: started by Acquire, one per acquisition. IRQ-INDEPENDENT: it polls the plane itself every 50 ms (which also keeps the
// Status counters honest when no interrupt arrives), restores after 5 s without a scanout call, and performs the restores the IRQ handler
// requests. It ends when its acquisition ends. (The pattern is the kext's other pollers: kernel_thread_start, IOSleep, fall off the end.)
static bool dpCursorPoll(uint32_t generation); // paired cursor consumer; runs without gScan.lock
// (S3 resume) the scan watchdogs stand still from the sleep notice to the end of the resume. Their polls read registers that are
// fenced or reset meanwhile (a live pair would be declared faulted: sticky), and their 5 s idle rule would hand the display back to the
// console while the sessions wait at the door. scanS3Hold(false) stamps every activity clock before the polls run again.
static volatile uint32_t gScanS3Hold;
static void scan_watchdog_loop(uint32_t myGen) {
	uint32_t sleepMs=50;
	for (;;) {
		IOSleep(sleepMs);
		if (__atomic_load_n(&gScanS3Hold, __ATOMIC_ACQUIRE)) continue;
		n48topology::Admission topologyAdmission(gDisplayTopology);
		if(!topologyAdmission)continue;
		IOLock *l = gScan.lock;
		if (l == nullptr) break;
		IOLockLock(l);
		if (!gScan.acquired || gScan.gen != myGen) { IOLockUnlock(l); break; }
		if (n48dpscan::blocks_stop(gScan.dpHold)) {
			if (gScan.dpHold.faulted) { IOLockUnlock(l); break; }
			if(gScan.dpHold.reserved)(void)scan_poll_locked(false);
			else if(gScan.dpPair.live)(void)scan_pair_poll_locked(false);
			if (gScan.dpHold.faulted) { IOLockUnlock(l); break; }
			bool drainGeometryBad=false;
			if(gScan.dpHold.reserved) {
				ScanGeom g{};scan_read_geom(&g);
				drainGeometryBad=n48scan::geom_check(g.w,g.h,g.pitchPx,g.fmt,g.sw,g.dcc)!=n48scan::kGeomOk ||
					g.w!=gScan.width || g.h!=gScan.height || g.pitchPx!=gScan.pitchPx;
			}
			// A static private desktop need not submit another frame. Pair polling
			// already requires a progressing OTG and retires pending flips within
			// their deadline; provider/session closure is separately sticky.
			const bool movingPrivate=gScan.dpPrivateTable&&gScan.dpPair.live;
			if (gScan.wantRestore || drainGeometryBad || (!movingPrivate&&n48scan::idle_expired(now_ns(), gScan.lastActivityNs))) {
				n48dpscan::fault(gScan.dpHold, n48dpscan::Watchdog);
				gScan.restoreFailed = true; IOLockUnlock(l); break;
			}
			IOLockUnlock(l);
			// Cursor-only moves must reach both halves on an otherwise static
			// desktop. The consumer owns its lock and takes gScan only for the
			// short, common OTG latch sequence shared with paired plane flips.
			sleepMs=movingPrivate?8u:50u;
			if(movingPrivate&&!dpCursorPoll(myGen))break;
			continue;
		}
		if (gScan.restoring) { IOLockUnlock(l); continue; }
		(void)scan_poll_locked(false);
		// The live plane must still be the one acquired (covers --hold, where no Present would notice): every 50 ms.
		ScanGeom g {};
		scan_read_geom(&g);
		const bool geomBad = n48scan::geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) != n48scan::kGeomOk || g.w != gScan.width || g.h != gScan.height || g.pitchPx != gScan.pitchPx;
		const char *why = nullptr;
		if (gScan.wantRestore) why = gScan.wantWhy ? gScan.wantWhy : "requested";
		else if (geomBad) why = "live plane geometry changed";
		else if (n48scan::idle_expired(now_ns(), gScan.lastActivityNs)) why = "idle watchdog: 5 s without a scanout call";
		if (why) gScan.wdRestores++;
		IOLockUnlock(l);
		if (why) { N48LOG("n48scan: WATCHDOG restoring the console: %s", why); (void)scan_restore(why, false, myGen, nullptr); break; }
	}
}
static void scan_watchdog(void *arg, wait_result_t) {
	scan_watchdog_loop((uint32_t)(uintptr_t)arg);
	__atomic_fetch_sub(&gScan.watchdogAlive, 1u, __ATOMIC_RELEASE);   // the thread touches nothing of ours after this
}

uint32_t scanGeneration() { return gScan.gen; }
bool scanActive() { return __atomic_load_n(&gScan.active, __ATOMIC_ACQUIRE) != 0u; }

// Retain the acquisition before REQUESTED. Healthy legacy completion/status
// remains usable until ACK; restore/unpin/stop is already forbidden. The caller
// owns the closed, drained and mutation-marked shared lease throughout.
bool scanDpPauseReserve(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l||!gDcn.armed||!hdmiLeaseReady(leaseToken))return false;
    IOLockLock(l);
    const bool ok=!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&hdmiLeaseReady(leaseToken)&&
        !n48dpscan::blocks_stop(gScan.dpHold)&&gScan.acquired&&!gScan.restoring&&
        generation==gScan.gen&&!gScan.wantRestore&&!gScan.restoreFailed&&!gScan.storm.tripped&&
        !gDcn.stormTripped&&!gDcn.flipPrepared&&!gDcn.flipHeld&&!gScan.dpPair.prepared&&!gScan.dpPair.live&&
        n48dpscan::reserve(gScan.dpHold,generation,gScan.gen,gScan.acquired,gScan.restoring,gScan.width,gScan.height);
    if(ok){gScan.dpLeaseToken=leaseToken;gScan.lastActivityNs=now_ns();}
    IOLockUnlock(l);return ok;
}
// Promote after ACK + native WB drain, before any clock/register/AUX operation.
// A coherent pending flip may settle during the caller's bounded wait. All
// other refusal causes stay hard failures; no restore or automatic retry here.
bool scanDpHoldBegin(uint32_t generation, uint32_t leaseToken,bool *pendingOnly,bool round) {
    if(pendingOnly)*pendingOnly=false;
    IOLock *l = gScan.lock; if (!l || !gDcn.armed) return false;
    if(!hdmiLeaseReady(leaseToken))return false; // caller closed and drained shared admission before the scan lock
    IOLockLock(l);
    if(__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)||!hdmiLeaseReady(leaseToken)||n48dpscan::blocks(gScan.dpHold)||
       (gScan.dpHold.reserved&&(gScan.dpHold.generation!=generation||gScan.dpLeaseToken!=leaseToken))||
       !gScan.acquired||gScan.restoring||generation!=gScan.gen||gDcn.flipPrepared||gDcn.flipHeld||
       gScan.storm.tripped||gDcn.stormTripped) { IOLockUnlock(l);return false; }
    // roadmap-4k160 827 (D1b-2): a ROUND takes the hold again from the completed return of the same owner (the table and every
    // pin never left); it has no reservation step, so for the settle logic below "returned" stands where "reserved" stood.
    const bool reround=round&&n48rounds::scan_rehold_ok(gScan.dpOriginal.matches(generation,leaseToken),gScan.dpOriginal.restored,gScan.dpPrivateTable,
        gScan.dpPair.live,gScan.dpPair.prepared,gScan.dpLeaseToken==leaseToken)&&gScan.dpHold.returned;
    if(round&&!reround){IOLockUnlock(l);return false;}
    if(gScan.dpHold.reserved||reround)(void)scan_poll_locked(false); // software retirement only, from real flip/frame reads
    ScanGeom geom {}; scan_read_geom(&geom);
    uint64_t cur=0, early=0; bool pending=true;
    const bool observed = !gScan.wantRestore && !gScan.restoreFailed &&
        __atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST)==0u &&
        n48scan::geom_check(geom.w,geom.h,geom.pitchPx,geom.fmt,geom.sw,geom.dcc)==n48scan::kGeomOk &&
        geom.w==gScan.width && geom.h==gScan.height && geom.pitchPx==gScan.pitchPx &&
        dcn41_hubp_read_primary_addr(&gDcn.d,0,&cur)==DCN41_OK &&
        dcn41_hubp_is_flip_pending(&gDcn.d,0,&pending,&early)==DCN41_OK && cur!=0 && early!=0;
    const uint64_t requiredBytes=(uint64_t)gScan.pitchPx*4ull*gScan.height;
    bool knownAllocation=cur==gScan.consoleMc && gScan.consoleBytes>=requiredBytes;
    bool knownEarliest=early==gScan.consoleMc && gScan.consoleBytes>=requiredBytes;
    for(uint32_t i=0;i<n48scan::kMaxSlots;++i)
        if(gScan.tbl.s[i].used && gScan.tbl.s[i].bytes>=requiredBytes) {
            if(gScan.tbl.s[i].mc==cur)knownAllocation=true;
            if(gScan.tbl.s[i].mc==early)knownEarliest=true;
        }
    const bool settling=pending||gScan.tbl.pendActive;
    if(pendingOnly&&(gScan.dpHold.reserved||reround)&&observed&&knownAllocation&&knownEarliest&&settling)
        *pendingOnly=true;
    const bool ok = observed && knownAllocation && knownEarliest && !pending && cur==early && !gScan.tbl.pendActive &&
        (reround ? n48dpscan::rehold_returned(gScan.dpHold,generation)
                 : n48dpscan::begin(gScan.dpHold,generation,gScan.gen,gScan.acquired,gScan.restoring,gScan.tbl.pendActive,gScan.width,gScan.height));
    if(ok&&reround){gScan.dpOriginal=n48dpscanreturn::Original{};gScan.dpPair=n48dppair::Runtime{};}   // 827: the finished round's return record and pair are forgotten WITH the re-hold
    if(ok) { gScan.dpLeaseToken=leaseToken;gScan.lastActivityNs=now_ns();
        n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,false); }
    IOLockUnlock(l);return ok;
}
bool scanDpHoldMarkMutation(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool ok=hdmiLeaseReady(gScan.dpLeaseToken) &&
        n48dpscan::mark_mutation(gScan.dpHold,generation);
    if(ok && !gHdmiLease.mark_mutating(gScan.dpLeaseToken)) {
        n48dpscan::fault(gScan.dpHold,n48dpscan::Transition);gScan.restoreFailed=true;IOLockUnlock(l);return false;
    }
    IOLockUnlock(l);return ok;
}
bool scanDpHoldHealthy(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool lease=hdmiLeaseReady(gScan.dpLeaseToken) ||
        ((gScan.dpPair.live||gScan.dpOriginal.returning) && gHdmiLease.presentation_owner(gScan.dpLeaseToken) && amdgpu::dal_hdmi_owned(gScan.dpLeaseToken));
    const bool ok=lease && gScan.dpHold.held && !gScan.dpHold.faulted && gScan.dpHold.generation==generation && !gScan.wantRestore;
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
bool scanDpSnapshotCurrent(uint32_t generation,uint64_t leaseToken,uint64_t mc,
                           uint32_t pitch,uint32_t width,uint32_t height) {
    if(!leaseToken||leaseToken>UINT32_MAX||!mc||mc>=(1ull<<48)||(mc&0xffffu)||
       pitch!=15360u||width!=3840u||height!=2160u)return false;
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    const uint32_t lease=(uint32_t)leaseToken;
    bool ok=gDcn.armed&&!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&
        generation==gScan.gen&&generation==gScan.dpHold.generation&&
        lease==gScan.dpLeaseToken&&gScan.dpHold.held&&gScan.dpHold.touched&&
        !gScan.dpHold.faulted&&!gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
        gScan.pitchPx==width&&gScan.width==width&&gScan.height==height&&
        (hdmiLeaseReady(lease)||gHdmiLease.presentation_owner(lease))&&
        amdgpu::dal_hdmi_owned(lease)&&scan_pair_geometry_locked();
    const unsigned halves[2]={0,3};
    for(unsigned i=0;ok&&i<2;++i){
        const unsigned p=halves[i];uint64_t current=0,early=0;bool pending=true;
        if(gDcn.d.hubp_power_gated[p]){ok=false;break;}
        // Tell the pending reader the expected address after the modeset's
        // direct writes. This bookkeeping is NOT evidence: both register
        // addresses and hardware pending must independently agree below.
        gDcn.d.hubp_request_addr[p]=mc;gDcn.d.hubp_request_valid[p]=true;
        ok=dcn41_hubp_read_primary_addr(&gDcn.d,p,&current)==DCN41_OK&&
           dcn41_hubp_is_flip_pending(&gDcn.d,p,&pending,&early)==DCN41_OK&&
           !pending&&current==mc&&early==mc;
    }
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
// Internal only: producer/CPU/cursor owner must be quiesced, full mode writes
// verified, and the common OTG0 group latch independently qualified by caller.
// No public selector or mode hook invokes Prepare/Activate.
bool scanDpPairPrepare(uint32_t generation,uint32_t leaseToken,uint64_t mc,bool groupQualified) {
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    bool ok=!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE) && groupQualified &&
        generation==gScan.gen && generation==gScan.dpHold.generation &&
        gScan.dpHold.held && gScan.dpHold.touched && !gScan.dpHold.faulted &&
        leaseToken==gScan.dpLeaseToken && hdmiLeaseReady(leaseToken) &&
        !gScan.restoring && !gScan.wantRestore && !gScan.restoreFailed && scan_pair_geometry_locked();
    if(ok)ok=n48dppair::prepare(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,mc,gScan.pitchPx,groupQualified);
    if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
bool scanDpPairActivate(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    bool ok=!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE) &&
        generation==gScan.gen && generation==gScan.dpHold.generation &&
        gScan.dpHold.held && gScan.dpHold.touched && !gScan.dpHold.faulted &&
        leaseToken==gScan.dpLeaseToken && hdmiLeaseReady(leaseToken) &&
        !gScan.wantRestore && !gScan.restoreFailed && scan_pair_geometry_locked();
    if(ok)ok=n48dppair::activate(gScan.dpPair,gDcn.d,gScan.fc);
    if(ok && !gHdmiLease.open_present_again(leaseToken)) {scan_pair_fault_locked(n48dppair::Fault::Closed);ok=false;}   // 827: a round reopens
    if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
    if(ok)gScan.lastActivityNs=now_ns();
    // Keeps DP hold, provider/BO pins and DAL reservation; only Present/Status
    // and read-only watchdog polls regain admission. Never hdmiLeaseFinish().
    IOLockUnlock(l);return ok;
}
bool scanDpPairHealthy(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    bool ok=generation==gScan.gen && generation==gScan.dpHold.generation &&
        leaseToken==gScan.dpLeaseToken && gScan.dpPair.live &&
        gScan.dpHold.held && !gScan.dpHold.faulted && !gScan.wantRestore &&
        gHdmiLease.presentation_owner(leaseToken) && amdgpu::dal_hdmi_owned(leaseToken);
    if(ok){(void)scan_pair_poll_locked(false);ok=!gScan.dpHold.faulted;}
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
// Caller has proven the native three-allocation ownership and group route.
// Switch only table metadata: actual paired addresses were programmed and
// checked by the mode executor. Retain this table on any later failure.
bool scanDpPrivatePrepare(uint32_t generation,uint32_t lease,const uint64_t mc[3],uint32_t initialSlot){
 if(!mc||initialSlot>=3)return false;
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=gDcn.armed&&gScan.acquired&&!gScan.dpPrivateTable&&!gScan.dpPair.prepared&&!gScan.dpPair.live&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&generation==gScan.gen&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&hdmiLeaseReady(lease)&&
  gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&!gScan.tbl.pendActive&&
  !gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&scan_pair_geometry_locked();
 const uint64_t bytes=3840ull*2160*4;
 for(unsigned i=0;ok&&i<3;++i){
  ok=gScan.tbl.s[i].used&&mc[i]&&!(mc[i]&65535u)&&mc[i]<(1ull<<48)-bytes;
  for(unsigned j=0;ok&&j<i;++j)ok=mc[i]+bytes<=mc[j]||mc[j]+bytes<=mc[i];
 }
 if(ok){
  n48scan::Table table=gScan.tbl; n48scan::FcExt fc=gScan.fc; n48dppair::Runtime pair=gScan.dpPair;
  for(unsigned i=0;i<3;++i){table.s[i].mc=mc[i];table.s[i].bytes=bytes;}
  // roadmap-4k160 788: the mode executor restarted OTG0; re-anchor the frame extension on the new counter (read only).
  {uint32_t raw=0;if(dcn41_otg_get_frame_count(&gDcn.d,0u,&raw)==DCN41_OK)(void)n48scan::fc_rebase(fc,raw);else ok=false;}
  if(ok)ok=n48dppair::prepare(pair,gDcn.d,fc,table,mc[initialSlot],gScan.pitchPx,true);
  // Publish metadata only after the actual current/EARLIEST reads agree on
  // both halves. An ambiguous read retains the old table and faults the hold.
  if(ok)ok=gScan.dpOriginal.capture(gScan.tbl,generation,lease,gScan.pitchPx);
  if(ok){gScan.tbl=table;gScan.fc=fc;gScan.dpPair=pair;gScan.dpPrivateTable=true;}
  else scan_pair_fault_locked(n48dppair::failed(pair)?pair.first:n48dppair::Fault::Mismatch);
 }
 IOLockUnlock(l);return ok;
}
bool scanDpPrivateActivate(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ready=gScan.dpPrivateTable&&!gScan.dpOriginal.returning&&gScan.dpPair.prepared&&!gScan.dpHold.faulted&&
  generation==gScan.gen&&generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken;
 IOLockUnlock(l);
 return ready&&scanDpPairActivate(generation,lease); // rechecks owner/close under the same scan lock
}
bool scanDpPrivateHealthy(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=gDcn.armed&&gScan.acquired&&gScan.dpPrivateTable&&gScan.dpPair.live&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&generation==gScan.gen&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&
  gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&
  !gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
  gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
 if(ok){(void)scan_pair_poll_locked(false);ok=!gScan.dpHold.faulted;}
 if(ok)gScan.lastActivityNs=now_ns();
 IOLockUnlock(l);return ok;
}
// roadmap-4k160 804 (A1/K1): WHICH health condition failed, read only (no poll, no fault, no write). Called by the native
// side only after a private-frame request already failed, to name the reason in the log. Bits: see N48DPH_* in the header;
// bits 24..31 carry the pair's first recorded fault (n48dppair::Fault, 0 = none).
uint32_t scanDpPrivateHealthMask(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return 1u<<23;IOLockLock(l);
 uint32_t m=0;
 if(!gDcn.armed)m|=1u<<0; if(!gScan.acquired)m|=1u<<1; if(!gScan.dpPrivateTable)m|=1u<<2; if(!gScan.dpPair.live)m|=1u<<3;
 if(__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE))m|=1u<<4; if(generation!=gScan.gen)m|=1u<<5;
 if(generation!=gScan.dpHold.generation)m|=1u<<6; if(lease!=gScan.dpLeaseToken)m|=1u<<7;
 if(!gScan.dpHold.held)m|=1u<<8; if(!gScan.dpHold.touched)m|=1u<<9; if(gScan.dpHold.faulted)m|=1u<<10;
 if(gScan.restoring)m|=1u<<11; if(gScan.wantRestore)m|=1u<<12; if(gScan.restoreFailed)m|=1u<<13;
 if(!gHdmiLease.presentation_owner(lease))m|=1u<<14; if(!amdgpu::dal_hdmi_owned(lease))m|=1u<<15;
 if(gScan.dpOriginal.returning)m|=1u<<16; if(n48dppair::failed(gScan.dpPair))m|=1u<<17;
// VCN50-BEGIN
 // VCN50: the diagnostic uses the same complete clock check as IRQ/watchdog.
// VCN50-END
 if(gScan.dpPrivateTable&&!amdgpu::dal_dp_clock_held(gScan.dpLeaseToken))m|=1u<<18;
 if(gScan.presentSeq==UINT64_MAX)m|=1u<<19;
 m|=((uint32_t)gScan.dpPair.first&0xffu)<<24;
 IOLockUnlock(l);return m;
}
uint32_t scanDpPrivatePresent(uint32_t generation,uint32_t lease,uint32_t slot,uint64_t out[3],uint32_t fmt){
 if(!out||slot>=3||(fmt!=0u&&fmt!=8u&&fmt!=10u))return n48scan::kBadArg;
 IOLock*l=gScan.lock;if(!l)return n48scan::kNotReady;IOLockLock(l);
 const uint32_t reqFmt=scan_slot_fmt_locked(slot,fmt==10u);fmt=scan_fmt_effective_locked(reqFmt);   // The slot's noted format   // 0.0.996: 8 while a rate-engine hold is up (accepted, never refused)
 uint32_t rc=n48scan::kNotReady;
 if(gDcn.armed&&gScan.acquired&&gScan.dpPrivateTable&&!gScan.dpOriginal.returning&&generation==gScan.gen&&generation==gScan.dpHold.generation&&
    lease==gScan.dpLeaseToken&&gScan.dpPair.live&&gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&
    !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&!gScan.wantRestore&&!gScan.restoring&&!gScan.restoreFailed&&
    gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease)){
  (void)scan_pair_poll_locked(false);
  if(!gScan.dpHold.faulted&&gScan.presentSeq!=UINT64_MAX){
   scan_fmt_apply_locked(fmt,true,"DP frame");   // Both pipes take the slot's format first; 0.0.997: never a refusal
   uint64_t target=0;const uint64_t id=gScan.presentSeq+1;
   rc=n48dppair::submit(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,slot,gScan.pitchPx,id,now_ns(),target);
   if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
   if(rc==n48scan::kOk){vrr_frame_locked();gScan.presentSeq=id;gScan.lastActivityNs=now_ns();out[0]=id;out[1]=target;out[2]=gScan.vupdates;gScanFmtLast=reqFmt;}
   else if(fmt!=scan_fmt_effective_locked(gScanFmtLast))(void)scan_fmt_sync_locked(scan_fmt_effective_locked(gScanFmtLast),true,"DP frame not submitted",true);   // The buffer on screen keeps its format
  }
 }
 IOLockUnlock(l);return rc;
}
// The ownership half of scanDpPrivateHealthy WITHOUT its register poll (same conditions, same lock, no IO).
static bool scan_dp_private_owner(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=gDcn.armed&&gScan.acquired&&gScan.dpPrivateTable&&gScan.dpPair.live&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&generation==gScan.gen&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&
  gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&
  !gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
  gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
 IOLockUnlock(l);return ok;
}
// 0.0.951 (card, 16 Nov 2026, root spindump of WindowServer: 206 of 339 on-CPU samples inside this kext were the DP frame call,
// 8 % of a core, and a STATUS call was on the CPU for its whole length): this function ran the pair's register poll THREE times
// (scanDpPrivateHealthy before, scanStatus's own poll, scanDpPrivateHealthy after); each poll verifies the DP clock, the lease,
// the geometry of both pipes and their flip state through register reads. A PRESENT calls this at least three times and then
// presents (one more poll): ten polls a frame, up to 160 frames a second. Now ONE poll per call: the ownership conditions are
// checked before and after without IO, and scanStatus's poll is the health check (a failed poll faults the hold under the same
// lock, which both scanStatus and the second ownership check see).
uint32_t scanDpPrivateStatus(uint32_t generation,uint32_t lease,struct n48n_scan_status*out){
 if(!out)return n48scan::kBadArg;
 bzero(out,sizeof *out);
 if(!scan_dp_private_owner(generation,lease))return n48scan::kNotReady;
 // The private table is sticky, but close/owner loss may race the independent
 // status lock. Revalidate before returning any usable allocation flags.
 const uint32_t rc=scanStatus(out);
 if(rc!=n48scan::kOk||!scan_dp_private_owner(generation,lease)){
  bzero(out,sizeof *out);return n48scan::kNotReady;
 }
 return n48scan::kOk;
}
// Native caller closes copy/present admission and drains its busy reservation
// BEFORE End. Every wait happens outside all native/scan locks. No mode IO,
// provider handback or pin release is performed by these internal adapters.
static bool scan_dp_return_owner_locked(uint32_t generation,uint32_t lease){
 return gDcn.armed&&gDcn.dev&&gScan.acquired&&gScan.dpOriginal.matches(generation,lease)&&
  generation==gScan.gen&&generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&gScan.dpHold.held&&gScan.dpHold.touched&&
  !gScan.dpHold.faulted&&!gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
  !n48dppair::failed(gScan.dpPair)&&gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
}
bool scanDpPrivateReturnEnd(uint32_t generation,uint32_t lease,bool*pending){
 if(!pending)return false;*pending=false;
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=scan_dp_return_owner_locked(generation,lease)&&gScan.dpPrivateTable;
 if(ok&&gScan.dpPair.live){(void)scan_pair_poll_locked(false);ok=!gScan.dpHold.faulted;}
 if(ok){
  ok=gScan.dpOriginal.end(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,generation,lease);
  if(!ok&&n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
  else if(!ok&&gScan.dpPair.live)*pending=true;
 }
 if(ok)gScan.lastActivityNs=now_ns();
 IOLockUnlock(l);return ok;
}
bool scanDpPrivateReturnOwned(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=scan_dp_return_owner_locked(generation,lease)&&gScan.dpOriginal.returning&&
  !gScan.dpPair.live&&!gScan.tbl.pendActive&&(gScan.dpPair.ended||gScan.dpOriginal.restored);
 if(ok)gScan.lastActivityNs=now_ns();
 IOLockUnlock(l);return ok;
}
bool scanDpPrivateResumeSingle(uint32_t generation,uint32_t lease,uint64_t mc,uint32_t pitchBytes){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=pitchBytes==15360u&&scan_dp_return_owner_locked(generation,lease)&&gScan.dpPrivateTable;
 if(ok)(void)scan_fmt_sync_locked(8u,false,"return to 60 Hz",true);   // The restored single pipe scans the 8-bit plane the engine expects
 if(ok){
  ScanGeom geom{};ScanExact exact{};scan_read_geom(&geom);scan_read_exact(&exact);
  ok=geom.w==3840u&&geom.h==2160u&&geom.pitchPx==3840u&&geom.fmt==8u&&geom.sw==0u&&!geom.dcc&&
   exact.vmid==0u&&!exact.tmz&&exact.flipType==0u&&exact.vpStart==0u;
 }
 if(ok){
  ok=gScan.dpOriginal.resume(gScan.dpPair,gDcn.d,gScan.tbl,generation,lease,mc,pitchBytes/4u);
  if(ok){
   gScan.dpPrivateTable=false;gScan.lastActivityNs=now_ns();
   // roadmap-4k160 788: the 60 Hz restore restarted OTG0 again; same re-anchoring for the single-pipe path.
   uint32_t raw=0;if(dcn41_otg_get_frame_count(&gDcn.d,0u,&raw)==DCN41_OK)(void)n48scan::fc_rebase(gScan.fc,raw);
  }
  else if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
 }
 IOLockUnlock(l);return ok;
}
// Opening single-pipe Presents does not release stop/BO reservations. The
// original producer remains ACKed until the outer provider handback completes.
bool scanDpReturnAdmission(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=scan_dp_return_owner_locked(generation,lease)&&gScan.dpOriginal.restored&&
  !gScan.dpPrivateTable&&!gScan.dpPair.live&&!gScan.tbl.pendActive&&hdmiLeaseReady(lease);
 if(ok){ok=n48dpscan::return_single(gScan.dpHold,generation);if(ok)gScan.lastActivityNs=now_ns();}
 IOLockUnlock(l);return ok;
}
bool scanDpReturnedHealthy(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=gDcn.armed&&gDcn.dev&&gScan.acquired&&generation==gScan.gen&&
  gScan.dpOriginal.matches(generation,lease)&&gScan.dpOriginal.restored&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&gScan.dpHold.returned&&
  !gScan.dpHold.held&&!gScan.dpHold.faulted&&!gScan.dpPrivateTable&&!gScan.dpPair.live&&
  !gScan.wantRestore&&!gScan.restoring&&!gScan.restoreFailed&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&
  gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
 if(ok)gScan.lastActivityNs=now_ns();IOLockUnlock(l);return ok;
}
// roadmap-4k160 787: read-only scan/pair evidence for the pair_live diagnostic.
// out: [0] flags (1 armed,2 acquired,4 privateTable,8 prepared,16 live,32 holdHeld,64 holdTouched,128 holdFaulted,
//      256 returning,512 closing,1024 restoring,2048 wantRestore,4096 restoreFailed,8192 pendActive,
//      16384 gen ok,32768 lease ok,65536 hdmiLeaseReady,131072 presentation owner,262144 dal hdmi owned,524288 geometry)
//      [1] pair.first [2] pair.stage [3] pair.qualified|haveProgress<<1|ended<<2 [4] vupdates
void scanDpPairDiag(uint32_t generation,uint32_t lease,uint32_t out[5]){
 for(unsigned i=0;i<5;++i)out[i]=0xffffffffu;
 IOLock*l=gScan.lock;if(!l)return;IOLockLock(l);
 uint32_t f=0;
 f|=gDcn.armed?1u:0u;f|=gScan.acquired?2u:0u;f|=gScan.dpPrivateTable?4u:0u;f|=gScan.dpPair.prepared?8u:0u;
 f|=gScan.dpPair.live?16u:0u;f|=gScan.dpHold.held?32u:0u;f|=gScan.dpHold.touched?64u:0u;f|=gScan.dpHold.faulted?128u:0u;
 f|=gScan.dpOriginal.returning?256u:0u;f|=__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)?512u:0u;
 f|=gScan.restoring?1024u:0u;f|=gScan.wantRestore?2048u:0u;f|=gScan.restoreFailed?4096u:0u;f|=gScan.tbl.pendActive?8192u:0u;
 f|=(generation==gScan.gen&&generation==gScan.dpHold.generation)?16384u:0u;f|=(lease==gScan.dpLeaseToken)?32768u:0u;
 f|=hdmiLeaseReady(lease)?65536u:0u;f|=gHdmiLease.presentation_owner(lease)?131072u:0u;
 f|=amdgpu::dal_hdmi_owned(lease)?262144u:0u;f|=scan_pair_geometry_locked()?524288u:0u;
 out[0]=f;out[1]=(uint32_t)gScan.dpPair.first;out[2]=gScan.dpPair.stage;
 out[3]=(gScan.dpPair.qualified?1u:0u)|(gScan.dpPair.haveProgress?2u:0u)|(gScan.dpPair.ended?4u:0u);
 out[4]=(uint32_t)gScan.vupdates;
 IOLockUnlock(l);
}
uint32_t scanDpPairState(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l)return 0;IOLockLock(l);
    uint32_t state=0;
    if(generation==gScan.gen && generation==gScan.dpHold.generation &&
       leaseToken==gScan.dpLeaseToken && gScan.dpHold.held && gHdmiLease.owns(leaseToken))
        state=gScan.dpHold.faulted || n48dppair::failed(gScan.dpPair)?4u:
              gScan.dpPair.live?3u:gScan.dpPair.prepared?2u:1u;
    IOLockUnlock(l);return state;
}
bool scanDpHoldCancelUnwritten(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool ok=n48dpscan::cancel_unwritten(gScan.dpHold,generation);
    if(ok){gScan.dpLeaseToken=0;gScan.lastActivityNs=now_ns();}
    IOLockUnlock(l);return ok;
}
// roadmap-4k160 852 (H2, "160 Hz with ONE display"). The 60 <-> 160 Hz transition engines were written for two displays: the
// DisplayPort monitor on pipes 0 (+3) and a second display (HDMI) on pipe 2 that keeps running through the transition. With no second
// display (the native boot activated ONE display: Navi48Bringup::nativeBoot, 850) the parts that only exist FOR that second display
// have nothing to act on. They are made vacuous in ONE place each instead of at their ~170 call sites:
//   * the plan's second-display rows (OTG2 raster, HDMI mode): reported as the qualified values (dplt_live)
//   * the second display's presentation-buffer snapshot (hdmiBuffers*): nothing to snapshot, the owner's lease is still checked
//   * the second OTG's frame counter, which the engines measure at 165 Hz before / after each step: a counter derived from the clock
//     at exactly that rate (dpSecondaryFrames), so every rate check holds and the framebuffer driver's publication gets its 165
//   * the mode-switch profile's pipe-2 rows and the SECONDARY_SYNC stage: skipped (work/dcn41/dcn41_dp_secondary.h)
//   * the shared clock plan: no HDMI pipe (Plan::noSecondary)
// The owner's lease, the DAL / SMU ownership, the producer pause, the link, the clocks of the DisplayPort pipes and every check on
// them are unchanged. With two displays (the default) nothing here is taken.
static uint32_t gDpOneDisplay=0;
bool dpOneDisplay(){return __atomic_load_n(&gDpOneDisplay,__ATOMIC_ACQUIRE)!=0u;}
// 859 (C3 M-D): the second display runs on pipe 1 over the second DisplayPort link (set by the native boot's DisplayPort layout before any
// transition): the profiles' three "pipe 1 is unused" rows are vacuous (dcn41_dp_secondary.h) and the rounds no longer refuse under its plane.
static uint32_t gDpSecondPipe1=0;
bool dpSecondPipe1(){return __atomic_load_n(&gDpSecondPipe1,__ATOMIC_ACQUIRE)!=0u;}
// DP51-BEGIN
static const char *dp51Variant() {
 if(dpOneDisplay())return n48dp51::name(n48dp51::layout(true,dpSecondPipe1(),0,0));
 if(!gDcn.dev||!__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE))return n48dp51::name(n48dp51::Unknown);
 const uint32_t h=dcn_rreg(&gDcn,gDcn.seg[2]+0x1c2au),v=dcn_rreg(&gDcn,gDcn.seg[2]+0x1c2fu);
 if(h==UINT32_MAX||v==UINT32_MAX)return n48dp51::name(n48dp51::Unknown);
 return n48dp51::name(n48dp51::layout(false,dpSecondPipe1(),h&0x7fffu,v&0x7fffu));
}
// DP51-END
// 861: ONE source for the clock plan's owner mask (the clock connection builds its plan from it) and a read-only look at the DPP pipes that are
// enabled right now (DPPCLK_CTRL, segment 1 + 0xa8, bit 3n = pipe n; the same bits the clock snapshot uses). The shared clock controller refuses
// a raise when an enabled pipe is not one of the plan's owners; 860 found that out AFTER the 4K's presentation had been paused (the 4K froze).
// Asked before anything is paused, an unknown enabled pipe is a harmless "not ready".
uint32_t dpClockPlanOwners(){return dpOneDisplay()?(dpSecondPipe1()?11u:9u):15u;}
bool dpClockOwnersOk(uint32_t*enabledOut){
 if(!gDcn.dev||!__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE))return false;
 const uint32_t c=dcn_rreg(&gDcn,gDcn.seg[1]+0xa8u);uint32_t m=0;
 for(unsigned n=0;n<4u;++n)if(c&(1u<<(3u*n)))m|=1u<<n;
 if(enabledOut)*enabledOut=m;
 return c!=0xffffffffu&&!(m&~dpClockPlanOwners());
}
void dpSetSecondPipe1(bool on){__atomic_store_n(&gDpSecondPipe1,on?1u:0u,__ATOMIC_RELEASE);dcn41_dp_set_pipe1_secondary(on);
 N48LOG("DP transitions: second display on pipe 1 (DisplayPort): %s",on?"yes: pipe 1 keeps its buffer share and plane through every transition":"no");}
// 879: the display on pipe 0 is NOT the one the rate engines are qualified on (amd/n48_role_pure.h): no transition of theirs may start.
static uint32_t gDpMainForeign=0;
bool dpMainForeign(){return __atomic_load_n(&gDpMainForeign,__ATOMIC_ACQUIRE)!=0u;}
void dpSetMainForeign(bool on){__atomic_store_n(&gDpMainForeign,on?1u:0u,__ATOMIC_RELEASE);
 N48LOG("DP transitions: main display %s",on?"FOREIGN (not the qualified raster): every rate operation is refused in this boot":"qualified");}
void dpSetOneDisplay(bool one){
    __atomic_store_n(&gDpOneDisplay,one?1u:0u,__ATOMIC_RELEASE);
    dcn41_dp_set_no_secondary(one);
    N48LOG("DP transitions: %s",one?"ONE display: the second display's rows, buffers, frame counter and sync stage are vacuous":"two displays (the qualified layout)");
}
// The second (HDMI) OTG's frame counter as the engines read it: the register with two displays, a 165 Hz clock-derived count with one.
uint32_t dpSecondaryFrames(uint32_t raw){
    if(!dpOneDisplay())return raw;
    return static_cast<uint32_t>((::now_ns()/1000ull)*165ull/1000000ull)&0xffffffu;
}
#include "navi48_dp_scan_abort.inc"
void scanDpHoldFault(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return;IOLockLock(l);
    if(n48dpscan::blocks_stop(gScan.dpHold) && gScan.dpHold.generation==generation) { n48dpscan::fault(gScan.dpHold,n48dpscan::Transition);gScan.restoreFailed=true; }
    IOLockUnlock(l);
}
void scanDpHoldClose() {
    // Set before taking the scan lock in BlocksStop: a concurrent Begin either
    // observes this and refuses, or completes under that lock and is detected.
    // A refused/cancelled termination deliberately does not reopen admission.
    __atomic_store_n(&gScan.dpClosing,1u,__ATOMIC_RELEASE);
}
bool scanDpHoldBlocksStop() {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool held=n48dpscan::blocks_stop(gScan.dpHold);
    IOLockUnlock(l);return held;
}
// The DP160 hold after a COMPLETED return to the saved 60 Hz mode and nothing else: the table and pins are kept for a later
// forward round (rehold_returned), no hold, reservation, fault or cancellation, no restore wanted or running, no termination.
bool scanDpHoldReturnedOnly() {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const auto &h=gScan.dpHold;
    const bool r=h.returned&&!h.held&&!h.reserved&&!h.faulted&&!h.aborted&&!gScan.restoring&&!gScan.wantRestore&&
                 !gScan.restoreFailed&&!gScan.dpOriginal.returning&&!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE);
    IOLockUnlock(l);return r;
}


// (V1) the vblank timing sample (see navi48_dcn.hpp). Reads only: OTG_CONTROL / H,V_TOTAL / OTG_STATUS_POSITION / OTG_V_BLANK_START_END / DP_DTO0, through gLr (its write callback writes nothing).
// The raster constants are cached for 250 ms (a mode change shows within that, and an incoherent position - outside the cached raster - refuses the sample on its own). The cache words are
// plain 32/64-bit stores: perform runs on one thread at a time and a torn cache can only fail the coherence checks.
namespace {
// roadmap-4k160 797: the DP vblank-clock fix; selector 33 (op 3 / op 4) switches it on / off by hand. Off, the sampler behaves
// exactly as in 796. 798: it is ON by default (797 live: macOS DP frame clock 30 -> 60 Hz at boot raster, 160 Hz after op 6, no
// freeze). It changes how macOS paces the DP desktop, so the boot can still start with it off: boot-arg navi48-dpvbl=0, or a
// safe boot (-x). The default is resolved once, on first use (2 = not resolved yet); op 3 / op 4 override it until restart.
uint32_t gDpVblClockFix = 2u;
inline bool dp_vbl_clock_fix() {
	uint32_t v = __atomic_load_n(&gDpVblClockFix, __ATOMIC_ACQUIRE);
	if (v == 2u) {
		uint32_t arg = 1u, safe = 0u;
		const bool argPresent = PE_parse_boot_argn("navi48-dpvbl", &arg, sizeof(arg));
		const bool safeBoot = PE_parse_boot_argn("-x", &safe, sizeof(safe));
		const uint32_t def = n48timingkeys::fix_default(argPresent, arg, safeBoot) ? 1u : 0u;
		uint32_t expect = 2u;   // a switch (op 3 / op 4) that got in first wins
		__atomic_compare_exchange_n(&gDpVblClockFix, &expect, def, false, __ATOMIC_RELEASE, __ATOMIC_ACQUIRE);
		v = __atomic_load_n(&gDpVblClockFix, __ATOMIC_ACQUIRE);
	}
	return v != 0u;
}
struct VblCache { uint64_t atNs; uint64_t periodNs; uint32_t otg, hTot, vTot, valid; };
VblCache gVbl {};
constexpr uint64_t kVblCacheNs = 250ull * 1000000ull;
// The paired CTA120 mode uses DTO integer1 plus a468MHz remainder. The old
// phase-only fallback would report47Hz. Accept the full clock only from the
// live private-pair owner and the actual target DTO fields, never from a menu.
bool vbl_private_pair_clock(uint32_t hTot,uint32_t vTot,bool&held,uint64_t&pixelHz) {
    held=false;
    IOLock*l=gScan.lock;if(!l)return true;
    IOLockLock(l);
    held=n48dpscan::blocks(gScan.dpHold);
    bool ok=true;
    if(held) {
        ok=gScan.acquired&&gScan.dpPrivateTable&&gScan.dpPair.live&&
            !gScan.dpHold.faulted&&!gScan.wantRestore&&!gScan.restoreFailed&&
            !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&
            ((hTot==4400u&&vTot==2250u)||(dp_vbl_clock_fix()&&n48timingkeys::pair_phase(hTot,vTot)!=0u));   // roadmap-4k160 797: with the fix on, the 4K160 raster too
        if(ok) {
            const uint32_t ctl=dcn_rreg(&gDcn,gDcn.seg[1]+0x80u);
            const uint32_t phase=dcn_rreg(&gDcn,gDcn.seg[1]+0x81u);
            const uint32_t modulo=dcn_rreg(&gDcn,gDcn.seg[1]+0x82u);
            const uint32_t div=dcn_rreg(&gDcn,gDcn.seg[1]+0x6fu);
            ok=ctl!=UINT32_MAX&&div!=UINT32_MAX&&(ctl&0x1010u)==0x1010u&&
                (div&0x1eu)==2u&&phase==n48timingkeys::pair_phase(hTot,vTot)&&modulo==720000000u;
            if(ok)pixelHz=uint64_t((div>>1)&0xfu)*modulo+phase;
        }
    }
    IOLockUnlock(l);return ok;
}
// roadmap-4k160 795: the raster read (register READS only) split from the cache update, so selector 33 can read the same
// totals and pixel clock without touching the vblank sampler's cache. The body is the previous vbl_refresh, unchanged.
bool vbl_raster(uint32_t *otgOut, uint32_t *hTotOut, uint32_t *vTotOut, uint64_t *pixHzOut) {
	struct dcn41_dev *d = &gLr.d;
	int otg = -1;
	for (uint32_t i = 0; i < DCN41_NUM_PIPES; i++) {
		bool en = false; uint32_t w = 0u, h = 0u;
		if (dcn41_otg_get_active_size(d, i, &en, &w, &h) != DCN41_OK) return false;
		if (en) { otg = (int)i; break; }
	}
	if (otg < 0) return false;
	uint32_t ht1 = 0u, vt1 = 0u;
	if (dcn41_otg_get_totals(d, (uint32_t)otg, &ht1, &vt1) != DCN41_OK) return false;
	const uint32_t hTot = ht1 + 1u, vTot = vt1 + 1u;
	// The pixel clock: the EDID row whose totals equal the OTG's (liveRaster's rule) first; else DP_DTO0's phase (scanQuery's rule: OTG0 only, enable bit 4).
	uint64_t pixHz = 0ull;
	bool privateHeld=false;
	if(!vbl_private_pair_clock(hTot,vTot,privateHeld,pixHz))return false;
	uint32_t ha, va, ht, vt, hf, hs, vf, vs; uint64_t pc = 0;
	if (!privateHeld && n48lr_live(&gLr, &ha, &va, &ht, &vt, &hf, &hs, &vf, &vs, &pc) != 0u && ht == hTot && vt == vTot) pixHz = pc;
	// roadmap-4k160 797: this fallback went through dcn41_abs, which refuses BASE_IDX 1 (DCCG) since 0.0.628, so it never
	// produced a clock: every DP vblank sample at the 4K60 boot raster (which matches no EDID row) failed ("no coherent OTG
	// timing sample"), and macOS got no vblank stamps for the DP. Read the DTO directly (register READS, the accessor
	// vbl_private_pair_clock uses) and take it only when it is a plausible timing for this raster.
	if (pixHz == 0ull && otg == 0 && !privateHeld && dp_vbl_clock_fix()) {
		const uint64_t hz = n48timingkeys::dto_pixel_hz(dcn_rreg(&gDcn, gDcn.seg[1] + 0x80u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x6fu),
		                                               dcn_rreg(&gDcn, gDcn.seg[1] + 0x81u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x82u));
		if (n48timingkeys::acceptable(hTot, vTot, hz)) pixHz = hz;
	}
	*otgOut = (uint32_t)otg; *hTotOut = hTot; *vTotOut = vTot; *pixHzOut = pixHz;
	return true;
}
bool vbl_refresh(uint64_t nowNs) {
	gVbl.valid = 0u;
	uint32_t otg = 0u, hTot = 0u, vTot = 0u; uint64_t pixHz = 0ull;
	if (!vbl_raster(&otg, &hTot, &vTot, &pixHz)) return false;
	const uint64_t p = n48disp::vbl_period_ns(hTot, vTot, pixHz);
	if (p == 0ull) return false;
	gVbl.otg = otg; gVbl.hTot = hTot; gVbl.vTot = vTot; gVbl.periodNs = p; gVbl.atNs = nowNs; gVbl.valid = 1u;
	return true;
}
}  // namespace

// roadmap-4k160 795 (selector 33, Navi48DpTimingKeys.h): report / set / remove IOFBCurrentPixelClock and IOFBCurrentPixelCount
// on the RDNA4FB service from the live main raster. IORegistry properties only; register reads only.
namespace {
uint32_t timing_keys_read(IOService *fb, uint64_t *clock, uint64_t *count) {
	uint32_t present = 0u; *clock = 0ull; *count = 0ull;
	if (OSObject *o = fb->copyProperty("IOFBCurrentPixelClock")) { if (auto *n = OSDynamicCast(OSNumber, o)) { *clock = n->unsigned64BitValue(); present |= 1u; } o->release(); }
	if (OSObject *o = fb->copyProperty("IOFBCurrentPixelCount")) { if (auto *n = OSDynamicCast(OSNumber, o)) { *count = n->unsigned64BitValue(); present |= 2u; } o->release(); }
	return present;
}
}
uint32_t dpTimingKeys(uint32_t op, uint64_t magic, Navi48DpTimingKeysReport *out) {
	if (!out || op > 4u) return 1;
	*out = {}; out->version = 1; out->size = sizeof(*out); out->op = op;
	if (op && magic != NAVI48_DP_TIMING_KEYS_MAGIC) { out->rc = 1; return 0; }
	if (!gDcn.dev || !gDcn.armed || !gDcn.owner || !gDcn.owner->getProvider()) { out->rc = 2; return 0; }
	IOService *fb = nullptr;
	if (auto *it = gDcn.owner->getProvider()->getChildIterator(gIOServicePlane)) {
		while (auto *o = it->getNextObject()) if (auto *sv = OSDynamicCast(IOService, o)) if (sv->metaCast("RDNA4FB")) { ++out->fbCount; if (!fb) { fb = sv; fb->retain(); } }
		it->release();
	}
	if (out->fbCount != 1u || !fb) { if (fb) fb->release(); out->rc = 3; return 0; }
	out->beforePresent = timing_keys_read(fb, &out->beforeClock, &out->beforeCount) | (dp_vbl_clock_fix() ? 4u : 0u);
	const bool rasterOk = gLr.state == N48LR_READY && !modeTrialBusy() && vbl_raster(&out->otg, &out->hTot, &out->vTot, &out->pixHz);
	// roadmap-4k160 796: live 795 read the raster but a pixel clock of 0: vbl_raster's DP_DTO0 fallback goes through dcn41_abs,
	// which refuses BASE_IDX 1 (DCCG), and the boot raster matches no EDID row. Read the DTO here directly (four register READS,
	// the same accessor vbl_private_pair_clock uses). vbl_raster and the vblank sampler stay as they were.
	if (rasterOk && out->pixHz == 0ull && out->otg == 0u)
		out->pixHz = n48timingkeys::dto_pixel_hz(dcn_rreg(&gDcn, gDcn.seg[1] + 0x80u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x6fu),
		                                         dcn_rreg(&gDcn, gDcn.seg[1] + 0x81u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x82u));
	if (rasterOk) { out->pixelCount = n48timingkeys::pixel_count(out->hTot, out->vTot); out->periodNs = n48disp::vbl_period_ns(out->hTot, out->vTot, out->pixHz); }
	if (op == 1u) {
		if (!rasterOk) out->rc = 2;
		else if (!n48timingkeys::acceptable(out->hTot, out->vTot, out->pixHz) || !out->periodNs) out->rc = 4;
		else if (!fb->setProperty("IOFBCurrentPixelClock", out->pixHz, 64) || !fb->setProperty("IOFBCurrentPixelCountReal", out->pixelCount, 64) ||
		         !fb->setProperty("IOFBCurrentPixelCount", out->pixelCount, 64)) out->rc = 5;
	} else if (op == 2u) {
		fb->removeProperty("IOFBCurrentPixelClock"); fb->removeProperty("IOFBCurrentPixelCountReal"); fb->removeProperty("IOFBCurrentPixelCount");
	}
	if (op == 3u || op == 4u) {   // 797: the DP vblank-clock fix switch; the sampler's cache is dropped so the next sample re-reads the raster
		__atomic_store_n(&gDpVblClockFix, op == 3u ? 1u : 0u, __ATOMIC_RELEASE);
		gVbl.valid = 0u;
	}
	out->afterPresent = timing_keys_read(fb, &out->afterClock, &out->afterCount) | (dp_vbl_clock_fix() ? 4u : 0u);
	N48LOG("DP timing keys op %u rc %u: fb %u otg %u raster %ux%u clock %llu Hz count %llu period %llu ns; before %u (%llu / %llu) after %u (%llu / %llu)",
	       op, out->rc, out->fbCount, out->otg, out->hTot, out->vTot, (unsigned long long)out->pixHz, (unsigned long long)out->pixelCount, (unsigned long long)out->periodNs,
	       out->beforePresent, (unsigned long long)out->beforeClock, (unsigned long long)out->beforeCount, out->afterPresent, (unsigned long long)out->afterClock, (unsigned long long)out->afterCount);
	fb->release();
	return 0;
}

bool vblSample(uint64_t *periodNs, uint64_t *delayNs, uint64_t *nowAbs) {
	if (!periodNs || !delayNs || !nowAbs || gLr.state != N48LR_READY) return false;
	if (modeTrialBusy()) return false;                                  // the raster is being reprogrammed: nothing coherent to read
	if (mainRateBusy()) return false;                                    // The foreign main display's rate is being changed (navi48_main_rate.inc)
	const uint64_t nowNs = now_ns();
	// During a DP hold do not reuse the pre-transition60Hz cache, or serve a
	// timing sample until the paired scanout is actually active.
	if (scanDpHoldBlocksStop() || !gVbl.valid || nowNs - gVbl.atNs > kVblCacheNs || nowNs < gVbl.atNs) { if (!vbl_refresh(nowNs)) return false; }
	uint32_t vbs = 0, vbe = 0, h = 0, v = 0;
	const uint64_t abs0 = mach_absolute_time();
	if (dcn41_otg_get_scanoutpos(&gLr.d, gVbl.otg, &vbs, &vbe, &h, &v) != DCN41_OK) return false;
	uint64_t delay = 0;
	if (!n48disp::vbl_delay_ns(v, h, vbs, gVbl.hTot, gVbl.vTot, gVbl.periodNs, &delay)) { gVbl.valid = 0u; return false; }   // incoherent (a mode change?): re-read the raster next time
	*periodNs = gVbl.periodNs; *delayNs = delay; *nowAbs = abs0;
	return true;
}   // (K6) lock-free

// (M6 Stage 1a) the vblank sample of ONE non-DP display, from THAT display's own OTG (inst 1 = the monitor A = OTG1, inst 2 = the monitor B = OTG2; n48m6::otg_of_inst), with its own cache (gVbl per instance).
// The raster must be lit with exactly the display's active size (the geometry table's w x h); the period comes from the OTG's totals and the table's pixel clock. Reads only (the same registers as vblSample).
// The DP's sample stays vblSample above, byte for byte.
namespace {
VblCache gVblX[2] {};          // [inst - 1]
}
uint64_t dp2PixHzForRaster(uint32_t hTot, uint32_t vTot);   // navi48_dp2_rate.inc (869)
namespace {
volatile uint32_t gDp2Resizing = 0;   // 919: instance 1's plane changes size (navi48_dp2_rate.inc): its Acquire answers busy
volatile uint32_t gDp2RateBusy = 0;   // 864: the second DisplayPort display's raster is being reprogrammed (navi48_dp2_rate.inc): no vblank sample of instance 1
// (T1) the acceptance rule (lit, and EXACTLY the display's active size) is n48m6::raster_flow, host-tested over a fake of these two accessors.
struct InstRasterEnv {
	bool active_size(uint32_t otg, bool *en, uint32_t *aw, uint32_t *ah) { return dcn41_otg_get_active_size(&gLr.d, otg, en, aw, ah) == DCN41_OK; }
	bool totals(uint32_t otg, uint32_t *ht1, uint32_t *vt1) { return dcn41_otg_get_totals(&gLr.d, otg, ht1, vt1) == DCN41_OK; }
};
bool vbl_refresh_inst(VblCache &c, uint32_t otg, uint32_t w, uint32_t h, uint64_t pixHz, uint64_t nowNs) {
	c.valid = 0u;
	InstRasterEnv renv; uint32_t hTot = 0u, vTot = 0u;
	if (!n48m6::raster_flow(renv, otg, w, h, &hTot, &vTot)) return false;
	// roadmap-4k160 794: a high-refresh plan's own pixel clock when the live raster is that plan (navi48_hdmi_vbl_clock.h).
	// 869: the second DisplayPort display's own modes first (its run-time table), then the fixed plan table, then the geometry table's clock
	const uint64_t dp2Hz = otg == 1u ? dp2PixHzForRaster(hTot, vTot) : 0ull;
	const uint64_t p = n48disp::vbl_period_ns(hTot, vTot, dp2Hz ? dp2Hz : n48vblclock::pix_hz_for_raster(w, h, hTot, vTot, pixHz));
	if (p == 0ull) return false;
	c.otg = otg; c.hTot = hTot; c.vTot = vTot; c.periodNs = p; c.atNs = nowNs; c.valid = 1u;
	return true;
}
}  // namespace

bool vblSampleInst(uint32_t inst, uint32_t w, uint32_t h, uint64_t pixHz, uint64_t *periodNs, uint64_t *delayNs, uint64_t *nowAbs) {
	if ((inst != n48m6::kInstMonA && inst != n48m6::kInstMonB) || !periodNs || !delayNs || !nowAbs || gLr.state != N48LR_READY) return false;
	if (modeTrialBusy()) return false;
	if (inst == n48m6::kInstMonA && __atomic_load_n(&gDp2RateBusy, __ATOMIC_ACQUIRE) != 0u) return false;   // 864
	VblCache &c = gVblX[inst - 1u];
	const uint32_t otg = n48m6::otg_of_inst(inst);
	const uint64_t nowNs = now_ns();
	if (!c.valid || c.otg != otg || nowNs - c.atNs > kVblCacheNs || nowNs < c.atNs) { if (!vbl_refresh_inst(c, otg, w, h, pixHz, nowNs)) return false; }
	uint32_t vbs = 0, vbe = 0, hh = 0, v = 0;
	const uint64_t abs0 = mach_absolute_time();
	if (dcn41_otg_get_scanoutpos(&gLr.d, c.otg, &vbs, &vbe, &hh, &v) != DCN41_OK) return false;
	uint64_t delay = 0;
	if (!n48disp::vbl_delay_ns(v, hh, vbs, c.hTot, c.vTot, c.periodNs, &delay)) { c.valid = 0u; return false; }
	*periodNs = c.periodNs; *delayNs = delay; *nowAbs = abs0;
	return true;
}

void scanEscape(const char *why) {
	if (gScan.lock == nullptr) return;
	(void)scan_restore(why, true, 0u, nullptr);
}

void scanLogState() {
	if (gScan.acquires == 0) return;
	N48LOG("dcn-state: n48scan acquires %llu restores %llu (failed %llu) acquired %d gen %u console %#llx; this session presents %llu latched %llu replaced %llu "
	       "repeats %llu vupdates %llu (latched by irq %llu poll %llu) refused %llu geom-refused %llu watchdog restores %llu storm trips %llu",
	       (unsigned long long)gScan.acquires, (unsigned long long)gScan.restores, (unsigned long long)gScan.restoreFailures, gScan.acquired ? 1 : 0, gScan.gen,
	       (unsigned long long)gScan.consoleMc, (unsigned long long)gScan.tbl.presents, (unsigned long long)gScan.tbl.latched, (unsigned long long)gScan.tbl.replaced,
	       (unsigned long long)gScan.tbl.repeats, (unsigned long long)gScan.vupdates, (unsigned long long)gScan.latchIrq, (unsigned long long)gScan.latchPoll,
	       (unsigned long long)gScan.refused, (unsigned long long)gScan.geomRefused, (unsigned long long)gScan.wdRestores, (unsigned long long)gScan.stormTrips);
}

// ScanoutQuery: read-only, valid before Acquire. 0 or an IOReturn.
uint32_t scanQuery(struct n48n_scan_query *o) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	if (!gDcn.armed) return kNotReady;
	IOLock *l = scan_lock();
	if (l == nullptr) return kNoResources;
	IOLockLock(l);
	bzero(o, sizeof(*o));
	const int otg = lit_otg();
	ScanGeom g {};
	scan_read_geom(&g);
	uint32_t flags = 0;
	if (otg >= 0) flags |= N48N_SCANQ_LIT;
	if (amdgpu::native_s1b_state().gate == n48native::kGateOn) flags |= N48N_SCANQ_NATIVE;
	if (gScan.acquired) flags |= N48N_SCANQ_ACQUIRED;
	if (otg == 0 && geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) == kGeomOk) flags |= N48N_SCANQ_GEOM_OK;
	struct dcn41_otg_timing tm {};
	struct dcn41_timing_decoded td {};
	if (otg >= 0 && dcn41_otg_read_timing(&gDcn.d, (uint32_t)otg, &tm) == DCN41_OK) {
		dcn41_otg_timing_decode(&tm, &td);
		o->h_active = td.h_active; o->v_active = td.v_active; o->h_total = td.h_total; o->v_total = td.v_total;
	}
	// The pixel clock: DP_DTO0 (OTG0_PIXEL_RATE_CNTL.DP_DTO0_ENABLE and DP_DTO0_PHASE, dcn_4_1_0_offset.h BASE_IDX 1: 0x80 / 0x81; the
	// census read 0x00011090 and phase 241,500,000). The DPDTO0_INT term of the dcn401 formula is taken as 0 (the review's reading of this
	// card); the check against the EDID row below is what says whether that held.
	const uint32_t prc = dcn_rreg(&gDcn, gDcn.seg[1] + 0x80u);
	const uint32_t phase = dcn_rreg(&gDcn, gDcn.seg[1] + 0x81u);
	uint64_t pixHz = ((prc & 0x10u) != 0u && otg == 0) ? phase : 0ull;
	if (pixHz != 0ull) flags |= N48N_SCANQ_DTO_VALID;
	else {
		uint32_t ha, va, ht, vt, hf, hs, vf, vs; uint64_t pc = 0;
		if (otg >= 0 && liveRaster(&ha, &va, &ht, &vt, &hf, &hs, &vf, &vs, &pc) != 0u) pixHz = pc;
	}
	if (n48m6_latched_on()) flags |= N48N_SCANQ_M6;       // The bundle's second channel for the latch (the nub property is the first)
	if (n48m6_latched_on() && n48m6flip_latched_on() && n48m6flip1_latched_on()) flags |= N48N_SCANQ_M6FLIP1;   // (Stage 2) navi48-m6flip1=1 as well: ABI 1.12's instance 1 (the monitor A) is live
	if (n48m6_latched_on() && n48m6flip_latched_on()) flags |= N48N_SCANQ_M6FLIP;   // (M6 Stage 1b) navi48-m6flip=1 (with navi48-m6=1) is latched ON: ABI 1.11's selectors 22..26 (instance 2) are live
	o->pix_clk_khz = (uint32_t)(pixHz / 1000ull);
	o->refresh_mhz = (uint32_t)refresh_mhz(pixHz, td.h_total, td.v_total);
	o->pitch_px = g.pitchPx; o->hubp_format = g.fmt; o->sw_mode = g.sw; o->otg = otg >= 0 ? (uint32_t)otg : 0xFFFFFFFFu;
	o->dcc_en = g.dcc ? 1u : 0u;
	o->flags = flags;
	uint32_t raw = 0;
	const bool haveFc = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK;
	o->frame_count = gScan.acquired ? (haveFc ? fc_extend(gScan.fc, raw) : gScan.fc.v) : (uint64_t)raw;
	uint64_t plane = 0, early = 0; bool pend = false;
	(void)dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &plane);
	(void)dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early);
	o->console_mc = gScan.haveConsole ? gScan.consoleMc : plane;
	o->plane_mc = plane; o->earliest_mc = early;
	o->acquired = gScan.acquired ? 1u : 0u;
	o->plane_w = g.w; o->plane_h = g.h;
    if(gScan.dpPair.live) {
        if(gScan.dpHold.faulted || !scan_pair_geometry_locked()){IOLockUnlock(l);return kNotReady;}
        (void)scan_pair_poll_locked(false);
        if(gScan.dpHold.faulted){IOLockUnlock(l);return kNotReady;}
        o->plane_w=gScan.width;o->plane_h=gScan.height;o->pitch_px=gScan.pitchPx;
        o->flags|=N48N_SCANQ_GEOM_OK;
        // Actual mode coordinator verifies full DTO INT/phase/modulo before handoff.
        // The legacy phase-only formula above cannot represent this INT=1 mode.
        o->pix_clk_khz=1188000u;o->refresh_mhz=120000u;
        o->plane_mc=gScan.dpPair.observed.address0;o->earliest_mc=gScan.dpPair.observed.earliest0;
        o->frame_count=gScan.dpPair.observed.frame;
    }
	IOLockUnlock(l);
	return kOk;
}

uint32_t scanAcquire(uint64_t out[2], uint32_t sess) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	if (!gDcn.armed) return kNotReady;
	if (amdgpu::native_s1b_state().gate != n48native::kGateOn) return kNotReady;      // native boots only
	IOLock *l = scan_lock();
	if (l == nullptr) return kNoResources;
	IOLockLock(l);
	uint32_t rc = kOk;
	bool irqOn = false;
	do {
		if (n48dpscan::blocks_stop(gScan.dpHold) || gScan.acquired || gScan.restoring) { rc = kBusy; break; }
		if (__atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST) != 0u && !n48mt::hold_allows_acquire(gMt, sess)) { N48LOG("n48scan: Acquire refused: a mode trial is running"); rc = kBusy; break; }   // 0.0.605; 0.0.609: except while a row-120 hold is UP and this session may take it (atomic words only, never the trial engine lock)
		if (gDcn.flipHeld || gDcn.srcEnabled) { N48LOG("n48scan: Acquire refused: dcnflip's pattern or a DCN interrupt source is already in use"); rc = kBusy; break; }
		if (lit_otg() != 0) { N48LOG("n48scan: Acquire refused: OTG0 is not the lit OTG"); rc = kNotReady; break; }
		ScanGeom g {};
		scan_read_geom(&g);
		const uint32_t gw = geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc);
		if (gw != kGeomOk) {
			N48LOG("n48scan: Acquire refused: plane %ux%u pitch %u px fmt %u SW_MODE %u DCC_EN %d fails the geometry check (reason %u: 1 dims 2 format 3 tiling 4 DCC 5 pitch)",
			       g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc ? 1 : 0, gw);
			rc = kUnsupported; break;
		}
		ScanExact ex {};
		scan_read_exact(&ex);
		if (!restore_exact(ex.vmid, ex.tmz, ex.flipType, ex.vpStart)) {
			N48LOG("n48scan: Acquire refused: the console plane is not restorable exactly (VMID %u, TMZ %d, FLIP_TYPE %u, PRI_VIEWPORT_START %#x; all must be 0)", ex.vmid, ex.tmz ? 1 : 0, ex.flipType, ex.vpStart);
			rc = kUnsupported; break;
		}
		if (gDcn.d.scanout_hi == 0ull) { N48LOG("n48scan: Acquire refused: no frame-buffer window was read at bind (fail closed)"); rc = kNotReady; break; }
		uint64_t cur = 0;
		if (dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) != DCN41_OK || cur == 0ull) { N48LOG("n48scan: Acquire refused: HUBP0's primary address is unreadable (%#llx)", (unsigned long long)cur); rc = kNotReady; break; }
		if (cur < gDcn.d.scanout_lo || cur >= gDcn.d.scanout_hi) { N48LOG("n48scan: Acquire refused: the console %#llx is outside the flip window, so it could not be restored", (unsigned long long)cur); rc = kNotReady; break; }
		if (gScan.haveConsole && cur != gScan.consoleMc) {
			N48LOG("n48scan: Acquire refused: HUBP0 reads %#llx, not the console %#llx learned earlier - run `dcnflip 0` first", (unsigned long long)cur, (unsigned long long)gScan.consoleMc);
			rc = kBusy; break;
		}
		// HUBP0 must be showing what it was last told, with nothing pending: seed the request record from the programmed address (as fmSetExact).
		gDcn.d.hubp_request_addr[0] = cur; gDcn.d.hubp_request_valid[0] = 1;
		bool pend = true; uint64_t early = 0;
		if (dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) != DCN41_OK || pend || early != cur) {
			N48LOG("n48scan: Acquire refused: a flip is pending or HUBP0 is not fetching its programmed address (pending %d, EARLIEST_INUSE %#llx, programmed %#llx)",
			       pend ? 1 : 0, (unsigned long long)early, (unsigned long long)cur);
			rc = kBusy; break;
		}
		// The VUPDATE source (the latch witness). One source at a time, as dcnvbl.
		struct dcn41_irq on { (uint8_t)DCN41_IRQ_VUPDATE_NO_LOCK, 0u };
		gDcn.tag = "scanirq";
		if (dcn41_irq_set(&gDcn.d, on, true) != DCN41_OK) { N48LOG("n48scan: Acquire refused: enabling VUPDATE_NO_LOCK on OTG0 failed"); rc = kNotReady; break; }
		irqOn = true;
		gDcn.srcEnabled = true; gDcn.srcKind = on.kind; gDcn.srcInst = on.inst;
		gDcn.enabledAtNs = now_ns(); gDcn.entriesAtEnable = gDcn.dceEntries; gDcn.stormTripped = false;
		gDcn.firstEntryNs = 0; gDcn.lastEntryNs = 0; gDcn.logBudget = kDceLogBudget;

		gScan.haveConsole = true;
		gScan.consoleMc = cur;
		gScan.consoleBytes = (uint64_t)g.pitchPx * 4ull * g.h;
		gScan.width = g.w; gScan.height = g.h; gScan.pitchPx = g.pitchPx;
		table_init(gScan.tbl, cur, gScan.consoleBytes);
		gScan.fc = FcExt{ 0, false, 0 };
		gScan.storm = Storm{ 0, 0, false };
		gScan.presentSeq = 0; gScan.vupdates = 0; gScan.latchIrq = 0; gScan.latchPoll = 0; gScan.refused = 0; gScan.geomRefused = 0;
		gScanSlotFmt[0] = gScanSlotFmt[1] = gScanSlotFmt[2] = 8u; gScanFmtLast = 8u; gScanFmtMiss = 0u;   // A new acquisition starts at ARGB8888
		if (!gScanFmtBootQueryNs) gScanFmtBootQueryNs = now_ns();   // The boot hold's 90 s limit counts from the first acquisition
		gScan.wdRestores = 0; gScan.stormTrips = 0;
		gScan.firstLatchNs = 0; gScan.lastLatchNs = 0; gScan.geomWarned = false;
		gScan.wantRestore = false; gScan.wantWhy = nullptr;
		uint32_t raw = 0;
		if (dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK) (void)fc_extend(gScan.fc, raw);
		gScan.lastActivityNs = now_ns();
		gScan.restoreFailed = false;
		gScan.gen++;
		gScan.acquires++;
		gScan.acquired = true;
		__atomic_store_n(&gScan.active, 1u, __ATOMIC_RELEASE);
		thread_t th = nullptr;
		__atomic_fetch_add(&gScan.watchdogAlive, 1u, __ATOMIC_ACQ_REL);
		const kern_return_t kr = kernel_thread_start(&scan_watchdog, (void *)(uintptr_t)gScan.gen, &th);
		if (kr != KERN_SUCCESS) {
			__atomic_fetch_sub(&gScan.watchdogAlive, 1u, __ATOMIC_ACQ_REL);
			N48LOG("n48scan: Acquire refused: the watchdog thread did not start (kr %#x)", kr);
			gScan.acquired = false;
			__atomic_store_n(&gScan.active, 0u, __ATOMIC_RELEASE);
			rc = kNotReady; break;
		}
		thread_deallocate(th);
        gScan.observationScope={reinterpret_cast<uintptr_t>(gDcn.dev),__atomic_load_n(&gDcn.dev->smuMetrics.generation,__ATOMIC_ACQUIRE)};
        n48dm::observe_prepare(gScan.observationScope,0,gScan.gen,1u);
		irqOn = false;   // owned by the acquisition now
		n48mt::hold_take_owner(gMt, sess);   // A HANDOFF hold with no owner passes to this session (atomic words only); a no-op when no hold is up
		out[0] = cur; out[1] = gScan.fc.v;
		N48LOG("n48scan: ACQUIRED gen %u: plane %ux%u pitch %u px ARGB8888 linear, console %#llx (%llu bytes), window [%#llx, %#llx), VUPDATE_NO_LOCK enabled on OTG0, frame %llu",
		       gScan.gen, g.w, g.h, g.pitchPx, (unsigned long long)cur, (unsigned long long)gScan.consoleBytes,
		       (unsigned long long)gDcn.d.scanout_lo, (unsigned long long)gDcn.d.scanout_hi, (unsigned long long)gScan.fc.v);
	} while (false);
	if (rc != kOk && irqOn) {
		struct dcn41_irq off { (uint8_t)DCN41_IRQ_VUPDATE_NO_LOCK, 0u };
		gDcn.tag = "scanirqoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
	}
	IOLockUnlock(l);
	return rc;
}

uint32_t scanRegister(bool boVis, uint64_t boMc, uint64_t boSize, uint64_t offset, uint32_t pitchBytes, uint32_t width, uint32_t height,
                      uint32_t format, uint64_t out[2]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr) return kNotReady;
	IOLockLock(l);
	uint32_t rc = kOk;
	do {
		if (n48dpscan::blocks_stop(gScan.dpHold) || !gScan.acquired || gScan.restoring || gScan.wantRestore) { rc = kNotReady; break; }
		gScan.lastActivityNs = now_ns();
		ScanGeom g {};
		scan_read_geom(&g);
		if (geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) != kGeomOk || g.w != gScan.width || g.h != gScan.height || g.pitchPx != gScan.pitchPx) { rc = kNotReady; break; }
		if (width != g.w || format != kFmtArgb8888) { rc = kBadArg; break; }
		const Fb fb { gDcn.d.scanout_lo, gDcn.d.scanout_hi, gScan.consoleMc, gScan.consoleBytes };
		uint64_t mc = 0, bytes = 0;
		rc = reg_bounds(BoRef{ boVis, boMc, boSize }, offset, pitchBytes, height, g.pitchPx * 4u, g.h, fb, &mc, &bytes);
		if (rc != kOk) break;
		if (n48m6_latched_on() && n48m6flip_latched_on() && scanXClash(mc, bytes)) { N48LOG("n48scan: REGISTER refused: MC %#llx overlaps an HDMI display's buffers or slots (0.0.661 the monitor B's; 0.0.662 also the monitor A's with navi48-m6flip1)", (unsigned long long)mc); rc = kBadArg; break; }   // An instance-0 slot never aliases the monitor B's memory (with the latches OFF this line is not reached: 0.0.660's path)
		uint32_t slot = kNoSlot;
		rc = slot_register(gScan.tbl, mc, bytes, &slot);
		if (rc != kOk) break;
		out[0] = slot; out[1] = mc;
		N48LOG("n48scan: REGISTER slot %u = MC %#llx (%llu bytes, BO offset %#llx)", slot, (unsigned long long)mc, (unsigned long long)bytes, (unsigned long long)offset);
	} while (false);
	IOLockUnlock(l);
	return rc;
}

// The refusals of scanPresent that count nowhere (30 Nov: after a wake WindowServer keeps calling, presents stand still, "refused 0").
// why: 1 topology busy, 2 private table, 3 pair not ready, 4 hold blocks, 5 not acquired, 6 restoring, 7 geometry, 8 slot unused, 9 flip target, 10 flip layer
static uint64_t gScanWhy[11]; static uint64_t gScanWhyLogNs;
static uint64_t gScanPresentCalls;   // every scanPresent entry
static void scanPresentWhy(uint32_t why, uint32_t rc) {
	if (why < 11u) gScanWhy[why]++;
	const uint64_t now = ::now_ns();
	if (now - gScanWhyLogNs < 2000000000ull) return;
	gScanWhyLogNs = now;
	N48LOG("n48scan: Present NOT taken: why %u rc %u (1 topology 2 private-table 3 pair 4 hold 5 not-acquired 6 restoring 7 geometry 8 slot 9 target 10 flip); totals %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu; hold held %u faulted %u reserved %u returned %u touched %u gen %u first %u; acquired %u restoring %u wantRestore %u pair live %u private %u",
	       why, rc, (unsigned long long)gScanWhy[1], (unsigned long long)gScanWhy[2], (unsigned long long)gScanWhy[3], (unsigned long long)gScanWhy[4], (unsigned long long)gScanWhy[5],
	       (unsigned long long)gScanWhy[6], (unsigned long long)gScanWhy[7], (unsigned long long)gScanWhy[8], (unsigned long long)gScanWhy[9], (unsigned long long)gScanWhy[10],
	       (unsigned)gScan.dpHold.held, (unsigned)gScan.dpHold.faulted, (unsigned)gScan.dpHold.reserved, (unsigned)gScan.dpHold.returned, (unsigned)gScan.dpHold.touched, gScan.dpHold.generation, (unsigned)gScan.dpHold.first,
	       (unsigned)gScan.acquired, (unsigned)gScan.restoring, (unsigned)gScan.wantRestore, (unsigned)gScan.dpPair.live, (unsigned)gScan.dpPrivateTable);
}
uint32_t scanPresent(uint64_t slotIn, uint64_t flags, uint64_t out[3]) {
    gScanPresentCalls++;
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){scanPresentWhy(1u,n48scan::kBusy);return n48scan::kBusy;}

 firstFaultSample(n48firstfault::BeforePresent,0,slotIn,0,0);
	using namespace n48scan;
	// (HDR stage 3) flags bit 0 = the slot holds ARGB2101010 (the bundle's 10-bit display surface); the plane(s) are switched
	// to the slot's format right before its flip (format 8 while a rate-engine hold is up: never refused for it).
	if ((flags & ~1ull) != 0ull || slotIn >= kMaxSlots) return kBadArg;
	IOLock *l = gScan.lock;
	if (l == nullptr) return kNotReady;
	IOLockLock(l);
	uint32_t rc = kOk;
	const uint32_t reqFmt = scan_slot_fmt_locked((uint32_t)slotIn, (flags & 1ull) != 0ull);   // The slot's noted format
	const uint32_t wantFmt = scan_fmt_effective_locked(reqFmt);
	do {
        if(gScan.dpPrivateTable){rc=kNotReady;scanPresentWhy(2u,rc);break;} // typed final-copy is the only private Present authority
        if(gScan.dpPair.live) {
            n48hdmilease::Admission presentAdmission(gHdmiLease,true,true);
            if(!presentAdmission || gScan.dpHold.faulted || !gScan.acquired || gScan.wantRestore){rc=kNotReady;scanPresentWhy(3u,rc);break;}
            (void)scan_pair_poll_locked(false);
            if(gScan.dpHold.faulted){rc=kNotReady;break;}
            uint64_t target=0;const uint64_t id=gScan.presentSeq+1;
            scan_fmt_apply_locked(wantFmt,true,"pair present");   // 0.0.996; 0.0.997: never a refusal
            gDcn.tag="dp-pair-flip";
            rc=n48dppair::submit(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,(uint32_t)slotIn,gScan.pitchPx,id,now_ns(),target);
            if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
            if(rc==kOk){vrr_frame(0u);gScan.presentSeq=id;gScan.lastActivityNs=now_ns();out[0]=id;out[1]=target;out[2]=gScan.vupdates;gScanFmtLast=reqFmt;}
            else{++gScan.refused;if(wantFmt!=scan_fmt_effective_locked(gScanFmtLast))(void)scan_fmt_sync_locked(scan_fmt_effective_locked(gScanFmtLast),true,"pair present not submitted",true);}
            break;
        }
		if (n48dpscan::blocks(gScan.dpHold) || !gScan.acquired) { rc = kNotReady; scanPresentWhy(n48dpscan::blocks(gScan.dpHold) ? 4u : 5u, rc); break; }
		if (gScan.restoring || gScan.wantRestore) { gScan.refused++; rc = kNotReady; scanPresentWhy(6u, rc); break; }
		gScan.lastActivityNs = now_ns();
		ScanGeom g {};
		scan_read_geom(&g);
		if (geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) != kGeomOk || g.w != gScan.width || g.h != gScan.height || g.pitchPx != gScan.pitchPx) {
			gScan.geomRefused++; gScan.refused++;
			if (!gScan.geomWarned) { gScan.geomWarned = true; N48LOG("n48scan: Present refused: the live plane %ux%u pitch %u fmt %u SW_MODE %u DCC %d is no longer the acquired geometry", g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc ? 1 : 0); }
			rc = kNotReady; break;
		}
		(void)scan_poll_locked(false);                      // resolve the previous Present first: a latch that the IRQ has not delivered yet is not "replaced"
		if (!gScan.tbl.s[slotIn].used) { rc = kNotFound; scanPresentWhy(8u, rc); break; }
		const Table saved = gScan.tbl;
		uint32_t raw = 0;
		const uint64_t fcNow = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK ? fc_extend(gScan.fc, raw) : gScan.fc.v;
		const uint64_t id = gScan.presentSeq + 1ull;
		const uint64_t target = fcNow + 1ull;
		const uint64_t mc = present_begin(gScan.tbl, (uint32_t)slotIn, id, target);
		if (mc == 0ull || !flip_target_ok(gScan.tbl, mc)) { gScan.tbl = saved; gScan.refused++; rc = kBadArg; break; }
		scan_fmt_apply_locked(wantFmt, false, "present");   // 0.0.996; 0.0.997: never a refusal
		gDcn.tag = "scanflip";
		const int fr = dcn41_hubp_program_flip(&gDcn.d, 0u, mc, 0u, false, false);
		if (fr != DCN41_OK) { gScan.tbl = saved; gScan.refused++; N48LOG("n48scan: Present of slot %llu refused by the flip layer (%d)", (unsigned long long)slotIn, fr);
			if (wantFmt != scan_fmt_effective_locked(gScanFmtLast)) (void)scan_fmt_sync_locked(scan_fmt_effective_locked(gScanFmtLast), false, "present not flipped", true);   // The buffer on screen keeps its format
			rc = kNotReady; break; }
		vrr_frame(0u);   // A variable range ends its stretched blank here too (a foreign main monitor's frames)
		gScan.presentSeq = id;
		gScanFmtLast = reqFmt;   // What is on screen from now
		out[0] = id; out[1] = target; out[2] = gScan.vupdates;
	} while (false);
	IOLockUnlock(l);
	firstFaultSample(n48firstfault::AfterPresent,0,slotIn,rc==0?out[0]:0,rc);
	return rc;
}

// The bundle's note "DP slot `slot` holds ARGB2101010 / ARGB8888" (word = 0x100 | 1 for 10 bpc). Changes nothing on the
// hardware: the next Present of that slot programs the plane(s). Reset to 8 by the console restore. out: [0] the format a Present of the
// slot scans from now (8 after the latch-off) [1] notes that changed an entry [2] 1 = 10-bit latched off for this boot.
uint32_t scanSlotFormat(uint64_t slot, uint64_t word, uint64_t out[3]) {
	using namespace n48scan;
	// Word 0x200 = a QUESTION only (nothing is noted): may a 10-bit frame go to the DP plane now? out[0] 10 = yes, 8 = copy ARGB8888;
	// out[2] bits: 1 latched off, 2 a format hold (rate operation / boot), 4 the pre-hold of a rate operation. A note keeps its 0.0.997 answer.
	const bool query = word == 0x200ull;
	if (out && ((word >> 16) == 1ull || (word >> 16) == 2ull)) {   // 0.1.139 saturation / 0.1.140 brightness gain (navi48_dp_hdr.inc); applied by the DP-want tick
		const bool gain = (word >> 16) == 2ull;
		const uint32_t lv = uint32_t(word & 0xffffull);
		if (lv < (gain ? 70u : 50u) || lv > 200u) return kBadArg;
		const uint32_t was = __atomic_exchange_n(gain ? &gHdrVividGain : &gHdrVividWant, lv, __ATOMIC_ACQ_REL);
		if (was != lv) N48LOG("HDR vivid: the bundle asks for %s %u%% (was %u)", gain ? "brightness gain" : "saturation", lv, was);
		out[0] = lv; out[1] = was; out[2] = 0; return kOk;
	}
	if (!out || slot >= kMaxSlots || (!query && (word & ~1ull) != 0x100ull)) return kBadArg;
	IOLock *l = gScan.lock;
	if (l == nullptr) return kNotReady;
	bool bootExpired = false;
	IOLockLock(l);
	uint32_t rc = kOk;
	if (!gScan.acquired || gScan.restoring) rc = kNotReady;
	else if (query) {
		// the boot hold ends with the boot's first rate transition (navi48_dp_want_runtime.inc); should that never be decided, 90 s after the
		// first scan acquisition at the latest (checked here and at every note)
		const uint64_t t = now_ns();
		if (!gScanFmtBootQueryNs) gScanFmtBootQueryNs = t;
		bootExpired = __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) && t - gScanFmtBootQueryNs > 90000000000ull;
		const uint32_t dead = __atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE);
		const uint32_t hold = (__atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) || (__atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) && !bootExpired)) ? 1u : 0u;
		const uint32_t pre = __atomic_load_n(&gScanFmtPreHold, __ATOMIC_ACQUIRE);
		out[0] = (dead || hold || pre) ? 8u : 10u; out[1] = gScanFmtNotes; out[2] = (dead ? 1u : 0u) | (hold ? 2u : 0u) | (pre ? 4u : 0u);
	} else {
		const uint64_t t = now_ns();
		if (!gScanFmtBootQueryNs) gScanFmtBootQueryNs = t;
		bootExpired = __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) && t - gScanFmtBootQueryNs > 90000000000ull;
		const uint8_t f = (word & 1ull) ? 10u : 8u;
		if (gScanSlotFmt[slot] != f) {
			gScanSlotFmt[slot] = f;
			const uint64_t n = ++gScanFmtNotes;
			if (n <= 12u) N48LOG("n48scan: slot %llu noted as %s (note %llu)", (unsigned long long)slot, f == 10u ? "ARGB2101010 (10 bpc)" : "ARGB8888", (unsigned long long)n);
		}
		const uint32_t dead = __atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE);
		out[0] = dead ? 8u : f; out[1] = gScanFmtNotes; out[2] = dead;
	}
	IOLockUnlock(l);
	if (bootExpired) scanFmtBootHold(false, "90 s after the first scan acquisition without a decided boot transition");
	return rc;
}

uint32_t scanStatus(struct n48n_scan_status *o) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr || !gDcn.armed) return kNotReady;
	IOLockLock(l);
	bzero(o, sizeof(*o));
    const bool paired=gScan.dpPair.live;
    if(n48dpscan::blocks(gScan.dpHold) && !paired){IOLockUnlock(l);return kNotReady;}
    // Under gScan.lock no transition can switch the pair mode during this call.
    if(paired && (gScan.dpHold.faulted || !gHdmiLease.presentation_owner(gScan.dpLeaseToken))){IOLockUnlock(l);return kNotReady;}
    if (gScan.acquired && !gScan.restoring) { gScan.lastActivityNs = now_ns(); (void)scan_poll_locked(false); }
    if(paired && gScan.dpHold.faulted){IOLockUnlock(l);return kNotReady;}
    uint64_t plane=0,early=0;bool pend=false,earlyOk=false;uint32_t raw=0;bool haveFc=false;
    if(paired){
        const n48dppair::Sample&ps=gScan.dpPair.observed;
        plane=ps.address0;early=ps.earliest0;pend=ps.pending0||ps.pending3;
        earlyOk=ps.valid; // per-slot reuse below checks BOTH current/EARLIEST values
    }else{
        earlyOk=dcn41_hubp_is_flip_pending(&gDcn.d,0u,&pend,&early)==DCN41_OK;
        (void)dcn41_hubp_read_primary_addr(&gDcn.d,0u,&plane);
        haveFc=dcn41_otg_get_frame_count(&gDcn.d,0u,&raw)==DCN41_OK;
    }
	o->acquired = gScan.acquired ? 1u : 0u;
	o->flags = (gScan.restoring ? N48N_SCANST_RESTORING : 0u) | (gScan.storm.tripped ? N48N_SCANST_STORM : 0u) | (gScan.wantRestore ? N48N_SCANST_WANT_RESTORE : 0u);
	o->front_slot = gScan.tbl.front;
	o->pending_slot = gScan.tbl.pendActive ? gScan.tbl.pendSlot : kNoSlot;
	o->frame_count = gScan.acquired ? (haveFc ? fc_extend(gScan.fc, raw) : gScan.fc.v) : (uint64_t)raw;
	o->console_mc = gScan.haveConsole ? gScan.consoleMc : plane; o->plane_mc = plane; o->earliest_mc = early;
	o->presents = gScan.tbl.presents; o->latched = gScan.tbl.latched; o->replaced = gScan.tbl.replaced; o->repeats = gScan.tbl.repeats;
	o->vupdates = gScan.vupdates; o->latch_irq = gScan.latchIrq; o->latch_poll = gScan.latchPoll; o->refused = gScan.refused;
	o->first_latch_ns = gScan.firstLatchNs; o->last_latch_ns = gScan.lastLatchNs;
	const uint64_t t = now_ns();
	o->idle_ms = (gScan.acquired && t >= gScan.lastActivityNs) ? (t - gScan.lastActivityNs) / 1000000ull : 0ull;
	o->watchdog_restores = gScan.wdRestores; o->storm_trips = gScan.stormTrips; o->geom_refused = gScan.geomRefused;
	for (uint32_t i = 0; i < kMaxSlots; i++) {
		const Slot &s = gScan.tbl.s[i];
		n48n_scan_slot &d = o->slot[i];
		d.mc = s.mc; d.latched_frame = s.latchedFrame; d.used = s.used ? 1u : 0u; d.presents = s.presents; d.latches = s.latches;
		if (!s.used) continue;
		d.flags = ((gScan.tbl.pendActive && gScan.tbl.pendSlot == i) ? N48N_SCANSLOT_PENDING : 0u) | ((earlyOk && (early == s.mc || (paired && gScan.dpPair.observed.earliest3==s.mc))) ? N48N_SCANSLOT_INUSE : 0u) |
		          ((paired ? n48dppair::reusable(gScan.tbl,i,gScan.dpPair.observed,gScan.dpHold.faulted) : slot_reusable(gScan.tbl,i,early,earlyOk)) ? N48N_SCANSLOT_REUSABLE : 0u);
	}
	IOLockUnlock(l);
	return kOk;
}

uint32_t scanRelease(const char *why, uint64_t out[2]) { return scan_restore(why, false, 0u, out); }
// (HDR stage 3) the rate-engine format hold. Begin: counted, then the DP plane(s) to ARGB8888 under the scan lock (a Present that
// took the lock first is overwritten here; every later one sees the hold). End: when the last hold is gone, the plane(s) take the format of
// the last Present again.
static void scan_fmt_resume(const char *why) {
	IOLock *l = gScan.lock;
	if (l == nullptr || !gDcn.armed) return;
	IOLockLock(l);
	if (!__atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) && !__atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) &&
	    gScan.acquired && !gScan.restoring && !gScan.restoreFailed && !gScan.dpHold.faulted && gScanFmtLast == 10u && !__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE))
		(void)scan_fmt_sync_locked(10u, gScan.dpPair.live, why);
	IOLockUnlock(l);
}
static void scan_fmt_to8(const char *why) {
	IOLock *l = gScan.lock;
	if (l == nullptr || !gDcn.armed) return;
	IOLockLock(l);
	if (gScan.acquired && !gScan.restoring) (void)scan_fmt_sync_locked(8u, gScan.dpPair.live, why, true);   // Written, not compared (a 10 may be pending)
	IOLockUnlock(l);
}
void scanFmtHoldBegin(const char *why) { __atomic_add_fetch(&gScanFmtHold, 1u, __ATOMIC_ACQ_REL); __atomic_store_n(&gScanFmtPreHold, 0u, __ATOMIC_RELEASE); scan_fmt_to8(why); }
// Before a rate operation takes the hold: when the frame on the screen is 10-bit, ask the bundle for ARGB8888 frames (scanSlotFormat
// answers 8 with bit 4) and wait up to 300 ms for one to be presented, so the plane goes to 8 under an 8-bit frame. No new frame in that time
// (a still screen): the operation goes on as before (wrong colours until the next frame or the end of the operation). Called without locks.
void scanFmtPreHold(const char *why) {
	if (__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE) || __atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) || __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE)) return;
	if (__atomic_load_n(&gScanFmtLast, __ATOMIC_ACQUIRE) != 10u) return;
	static uint64_t lastMissNs = 0;   // a wait that saw no frame: callers that retry (busy / not ready, the sleep return) do not wait again for 10 s
	const uint64_t t0 = now_ns(), miss = __atomic_load_n(&lastMissNs, __ATOMIC_ACQUIRE);
	if (miss && t0 - miss < 10000000000ull) return;
	__atomic_store_n(&gScanFmtPreHold, 1u, __ATOMIC_RELEASE);
	while (__atomic_load_n(&gScanFmtLast, __ATOMIC_ACQUIRE) == 10u && now_ns() - t0 < 300000000ull) IOSleep(5);
	const bool ok = __atomic_load_n(&gScanFmtLast, __ATOMIC_ACQUIRE) != 10u;
	__atomic_store_n(&lastMissNs, ok ? 0ull : now_ns(), __ATOMIC_RELEASE);
	static uint32_t logged = 0;
	if (logged++ < 16u) N48LOG("n48scan: %s: %s after %llu ms", why, ok ? "an ARGB8888 frame is on the screen before the format hold" :
	                       "no ARGB8888 frame came (a still screen): the 10-bit frame is scanned as 8 until the next frame", (unsigned long long)((now_ns() - t0) / 1000000ull));
}
void scanFmtHoldEnd(const char *why) {
	__atomic_store_n(&gScanFmtPreHold, 0u, __ATOMIC_RELEASE);
	uint32_t v = __atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE);
	while (v && !__atomic_compare_exchange_n(&gScanFmtHold, &v, v - 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
	if (v == 1u) scan_fmt_resume(why);
}
void scanFmtBootHold(bool on, const char *why) {
	// The boot hold starts ON (gScanFmtBootHold = 1) and, once ended, never comes back in this boot: "on" changes nothing (no race
	// between the tick and the 90 s limit), "off" ends it exactly once.
	if (on) return;
	const uint32_t was = __atomic_exchange_n(&gScanFmtBootHold, 0u, __ATOMIC_ACQ_REL);
	if (was) { N48LOG("n48scan: boot format hold off (%s)", why); scan_fmt_resume(why); }
}

// A BO hosting scanout slots is going away (BoFree, the HUNG leak, the close of the session). n48scan::unpin_plan decides: alwaysFull (leak / close)
// or ANY slot that is shown (EARLIEST_INUSE) or pending forces the full restore FIRST, otherwise the slots are just dropped. pinGen is the
// scanGeneration() the pins were recorded under; a stale pin (an earlier acquisition) is a no-op. Returns 1 when the console was restored here.
// out (may be null) receives the restore's [verified, plane] when it ran.
uint32_t scanBoGone(uint32_t pinMask, uint32_t pinGen, bool alwaysFull, uint64_t *out) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return 2u;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr) return 0u;
	IOLockLock(l);
	if (n48dpscan::blocks_stop(gScan.dpHold)) {
		n48dpscan::fault(gScan.dpHold, n48dpscan::BufferRelease);
		gScan.restoreFailed = true; IOLockUnlock(l);
		if (out) { out[0] = 0; out[1] = 0; }
		return 2u; // native_s1c scan_unpin retains/leaks instead of freeing any possibly scanned BO
	}
	bool full = false;
	uint32_t rc = 0u;
	if (!gScan.acquired && gScan.gen == pinGen && gScan.restoreFailed) rc = 2u;   // an earlier restore did not verify: the plane may still scan this BO
	if (gScan.acquired && gScan.gen == pinGen) {
		uint64_t early = 0; bool pend = false;
		const bool ok = !gScan.restoring && dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) == DCN41_OK;
		const UnpinPlan plan = unpin_plan(gScan.tbl, (uint8_t)pinMask, alwaysFull || gScan.restoring, early, ok);
		full = plan.fullRelease;
		if (!full) {
			for (uint32_t i = 0; i < kMaxSlots; i++) {
				if (((plan.dropMask >> i) & 1u) == 0u) continue;
				(void)slot_unregister(gScan.tbl, i, early, ok);
				if (i < 3u) gScanSlotFmt[i] = 8u;
				N48LOG("n48scan: slot %u unregistered (its BO was freed while neither shown nor pending)", i);
			}
		}
	}
	IOLockUnlock(l);
	if (!full) return rc;
	uint64_t r[2] = { 1, 0 };
	(void)scan_restore("a BO with a scanout slot is being released", false, pinGen, r);
	if (out) { out[0] = r[0]; out[1] = r[1]; }
	return r[0] != 0ull ? 1u : 2u;
}

// ---- build 0.0.605 (native S2d): the timed mode trial - the kext half ------------------------------------------------------------------------------
//
// WHAT THIS WRITES: through n48mt::Hw.wr = mt_wr = dcn41_allow_write + WREG32, i.e. THROUGH THE DCN ALLOWLIST, exactly the registers of navi48_modetrial_tables.h (kCap): the DP DTO
// trio, the OTG timing + global sync set, the DP1 MSA timing, and for row 120 the HUBP0 DLG/TTU/prefetch set. Nothing else, and never a clock: the clocks are only READ (DFS / DENTIST,
// decoded with the C1 DID table), and a row whose DML needs more than the readback says is DENIED. Every decision and every sequence (deny gate, plan, Linux write order, dwell, THE
// restore, the watchdog body, the latch) is in dcn/navi48_modetrial_pure.h and is driven by tests/native_s2d_test.cpp; this block only supplies the hardware.
static bool mt_ensure_lock() {
	if (gMtLock == nullptr) {
		IOLock *l = IOLockAlloc();
		if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gMtLock)) IOLockFree(l);
	}
	return gMtLock != nullptr;
}
static void mt_lock(void *) { IOLockLock(gMtLock); }
static void mt_unlock(void *) { IOLockUnlock(gMtLock); }
static uint32_t mt_rd(void *, uint32_t abs) {
	if (!gDcn.armed || gDcn.dev == nullptr) return 0xFFFFFFFFu;
	return dcn_rreg(&gDcn, abs);
}
// The allowlisted write, with the answer dcn_wreg does not give: false = the allowlist refused it (nothing reached the hardware).
static bool mt_wr(void *, uint32_t abs, uint32_t v) {
	if (!gDcn.armed || gDcn.dev == nullptr) return false;
	gDcn.tag = "modetrial";
	if (!dcn41_allow_write(&gDcn.allow, abs, v, gDcn.tag)) {
		const char *why = nullptr;
		const int reason = dcn41_allow_classify(abs, gDcn.allow.mmio_dwords, nullptr, &why);
		N48LOG("mode-trial: REFUSED write %#010x = %#010x - allowlist says %s: %s", abs, v, dcn41_allow_reason_name(reason), why ? why : "(no text)");
		return false;
	}
	amdgpu::WREG32(*gDcn.dev, abs, v);
	return true;
}
static void mt_sleep(void *, uint32_t ms) { /*nolock*/ IOSleep(ms); }   // never called with the scanout lock held; 0.0.606: the resync's msleep(60) runs under gMtLock (see the lock rank above)
static void mt_delay_us(void *, uint32_t us) { IODelay(us); }         // The polls of the sequences (a few us to 200 us each)
static uint64_t mt_now_us(void *) { return now_ns() / 1000ull; }
static bool mt_frame(void *, uint32_t *fc) { return gDcn.armed && dcn41_otg_get_frame_count(&gDcn.d, 0u, fc) == DCN41_OK; }
static bool mt_gate_ok(void *) {
	const amdgpu::NativeS1bState &s = amdgpu::native_s1b_state();
	return s.gate == n48native::kGateOn && s.positivePass;
}
static bool mt_armed(void *) { return gDcn.armed && gDcn.dev != nullptr; }
static bool mt_plane_acquired(void *) {
	IOLock *l = scan_lock();
	if (l == nullptr) return true;    // fail closed
	IOLockLock(l);
	const bool a = gScan.acquired || gScan.restoring;
	IOLockUnlock(l);
	return a;
}
static bool mt_in_use(void *) { return gDcn.flipHeld || gDcn.srcEnabled || amdgpu::dal_busy(); }   // A running DAL step counts as "in use"
// OTG0 is the ONLY lit OTG, and HUBP0 scans the 2560x1440 linear ARGB8888 plane the DML goldens were computed for.
static bool mt_otg_ok(void *) {
	if (!gDcn.armed) return false;
	uint32_t lit = 0, mask = 0;
	for (uint32_t i = 0; i < DCN41_NUM_PIPES; i++) {
		bool en = false; uint32_t w = 0, h = 0;
		if (dcn41_otg_get_active_size(&gDcn.d, i, &en, &w, &h) == DCN41_OK && en) { lit++; mask |= 1u << i; }
	}
	if (lit != 1u || mask != 1u) return false;
	ScanGeom g {};
	scan_read_geom(&g);
	return g.w == 2560u && g.h == 1440u && g.pitchPx == 2560u && n48scan::geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) == n48scan::kGeomOk;
}
static bool mt_clocks(void *, n48dal::Decoded *d) {
	if (gDcn.dev == nullptr) return false;
	*d = n48dal::decode_clocks(amdgpu::RREG32(*gDcn.dev, n48dal::kRegPllReq), amdgpu::RREG32(*gDcn.dev, n48dal::kRegDfs0),
	                           amdgpu::RREG32(*gDcn.dev, n48dal::kRegDfs1), amdgpu::RREG32(*gDcn.dev, n48dal::kRegDentist));
	return true;
}
static void mt_log(void *, uint32_t code, uint64_t a, uint64_t b, uint64_t c, uint64_t d);
static bool mt_start_watchdog(void *, uint32_t trialId);
// 0.0.607, P4: the clock hold. These four talk to the PMFW through the amd/ layer and SLEEP: they are called by the trial thread, `dcnmode 0` and the kext stop with NO lock held (not gMtLock, not the scanout
// lock), never by the watchdog. They take no lock of this file and reference neither (the host test pins that).
static uint32_t mt_hold_pre(void *) { return amdgpu::dal_hold_pre(); }
static uint32_t mt_hold_raise(void *, uint32_t needDispKhz, uint32_t needDppKhz, n48dal::HoldRep *rep, n48dal::Decoded *after) {
	if (gDcn.dev == nullptr) return n48dal::kHrNoIo;
	return amdgpu::dal_hold_raise(*gDcn.dev, needDispKhz, needDppKhz, rep, after);
}
static uint32_t mt_hold_release(void *, bool restoreBad, n48dal::HoldRep *rep) {
	if (gDcn.dev == nullptr) return n48dal::kRlNotHeld;
	return amdgpu::dal_hold_release(*gDcn.dev, restoreBad, rep);
}
static uint32_t mt_hold_state(void *) { return amdgpu::dal_hold_state(); }
// The scanout plane back to the console before a hold's timing is restored. scan_restore takes the scan lock itself and sleeps with it dropped; called with NO lock held (the pure engine guarantees it).
// 0 = nothing was acquired and the console is on the plane, 1 = acquired and the console is back and VERIFIED, 2 = the console is NOT verified back (this put-back, or an earlier one that failed).
static uint32_t mt_scan_release(void *) {
	const bool acq = mt_plane_acquired(nullptr);
	uint64_t o[2] = { 1, 0 };
	(void)scan_restore("row-120 hold ending", true, 0u, o);   // force: also acts when an EARLIER put-back (owner close, idle watchdog) failed and left acquired false with the plane off the console
	return o[0] != 1ull ? 2u : (acq ? 1u : 0u);
}
static const n48mt::Hw kMtHw = { nullptr, mt_rd, mt_wr, mt_sleep, mt_now_us, mt_frame, mt_lock, mt_unlock, mt_gate_ok, mt_armed, mt_plane_acquired, mt_in_use, mt_otg_ok, mt_clocks,
                                 mt_start_watchdog, mt_log, mt_delay_us, mt_hold_pre, mt_hold_raise, mt_hold_release, mt_hold_state, mt_scan_release };
// The timing table. Row 120 stays DENIED (kProd.row120 = false) unless the boot-arg navi48-row120=1 is present.
static n48mt::Timing mt_timing() {
	n48mt::Timing t = n48mt::kProd;
	uint32_t v = 0;
	t.row120 = PE_parse_boot_argn("navi48-row120", &v, sizeof(v)) && v == 1u;
	return t;
}
static void mt_watchdog(void *arg, wait_result_t) {
	n48mt::watchdog_body(kMtHw, gMt, mt_timing(), (uint32_t)(uintptr_t)arg);
	__atomic_fetch_sub(&gMtWdAlive, 1u, __ATOMIC_RELEASE);      // the thread touches nothing of ours after this
}
static bool mt_start_watchdog(void *, uint32_t trialId) {
	thread_t th = nullptr;
	__atomic_fetch_add(&gMtWdAlive, 1u, __ATOMIC_ACQ_REL);
	const kern_return_t kr = kernel_thread_start(&mt_watchdog, (void *)(uintptr_t)trialId, &th);
	if (kr != KERN_SUCCESS) {
		__atomic_fetch_sub(&gMtWdAlive, 1u, __ATOMIC_ACQ_REL);
		N48LOG("mode-trial: the watchdog thread did not start (kr %#x): the trial is refused", kr);
		return false;
	}
	thread_deallocate(th);
	return true;
}
static void mt_log(void *, uint32_t code, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
	using namespace n48mt;
	switch (code) {
	case kLogWrite:    N48LOG("mode-trial: WRITE   %#010x %#010x -> %#010x %s", (uint32_t)a, (uint32_t)b, (uint32_t)c, d ? "ok" : "*** REFUSED ***"); break;
	case kLogRestore:  N48LOG("mode-trial: RESTORE %#010x %#010x -> %#010x %s", (uint32_t)a, (uint32_t)b, (uint32_t)c, d ? "ok" : "*** REFUSED ***"); break;
	case kLogDeny:     N48LOG("mode-trial: DENIED row %llu, reason %llu (nothing written)", (unsigned long long)b, (unsigned long long)a); break;
	case kLogWatchdog: N48LOG("mode-trial: *** WATCHDOG restored %llu registers (mismatch %llu, %llu pass(es)) ***", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c); break;
	case kLogVerdict:  N48LOG("mode-trial: verdict %llu flags %#llx mismatch %llu trial rate %llu mHz", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)d); break;
	case kLogSeq:      N48LOG("mode-trial: SEQ     %#010x %#010x -> %#010x %s", (uint32_t)a, (uint32_t)b, (uint32_t)c, d ? "ok" : "*** REFUSED ***"); break;
	case kLogSeqEnd: {  // which: 1 blank 2 unblank 3 lock 4 unlock 5 pending 6 latch 7 drr 8 uf-clear 9 stuck-lock 10 resync
		static const char *const kSeqName[] = { "?", "blank", "unblank", "lock", "unlock", "pending", "latch", "drr", "uf-clear", "stuck-lock", "resync" };
		N48LOG("mode-trial: %s: rc %llu in %llu us (%llu)", a < 11ull ? kSeqName[a] : "?", (unsigned long long)b, (unsigned long long)c, (unsigned long long)d);
		break;
	}
	default: break;
	}
}

// Bind time (native boots only): the full golden copy. Read-only. Never after a write (golden_take refuses), never over an earlier copy.
static void mt_golden_at_bind() {
	if (amdgpu::native_s1b_state().gate != n48native::kGateOn || !mt_ensure_lock()) return;
	if (n48mt::golden_take(kMtHw, gMt, true)) N48LOG("dcn: GOLDEN mode-trial register copy taken at bind on a native boot (%u registers, before any native write)", n48mt::kCapN);
	else N48LOG("dcn: the mode-trial golden copy was NOT taken at bind (a register read as all-ones, or a write already happened); the first trial retries it read-only");
	pstateWatch("bind", 0);   // roadmap-4k160 E5: reference snapshot (TABLE5 still works at this time)
}
// (S3 cold light level 6) bind ran on a dark display core (late start after S3), so its golden copies hold the dark
// registers; after our cold light re-created pipe 0 they are taken again, read-only, from the lit state (only when no mode trial
// ever wrote: golden_take refuses then). Without this a later `dcnmode 0` or a trial's restore would put the dark words back.
uint32_t coldLightGoldenRetake() {
	uint32_t r = 0;
	const int otg = lit_otg();
	if (otg >= 0 && dcn41_otg_read_timing(&gDcn.d, (uint32_t)otg, &gDcn.golden) == DCN41_OK) { gDcn.goldenValid = true; r |= 1u; }
	if (mt_ensure_lock()) {
		bool again = false;
		kMtHw.lock(kMtHw.ctx);
		if (!gMt.everWrote) { gMt.goldenValid = false; again = true; }
		kMtHw.unlock(kMtHw.ctx);
		if (again && n48mt::golden_take(kMtHw, gMt, true)) r |= 2u;
	}
	N48LOG("dcn: cold light: golden copies taken again from the re-created pipe: timing %s (OTG %d), mode-trial copy %s", (r & 1u) ? "yes" : "NO", otg, (r & 2u) ? "yes" : "NO");
	return r;
}
// (S3 resume) after the cold light pipe 0 scans the console surface with a restarted timing generator. The scan owner's frame
// counter extension is re-anchored (as after every OTG restart, roadmap-4k160 788) and its request record is seeded from the programmed
// address (as Acquire does), so the next present is an ordinary flip. Reports what pipe 0 shows next to what the owner believed.
// Every display register of segments 2 and 3, once in the WORKING returned-60 state right before the sleep and once after the
// resume while WindowServer presents again; the difference is the list of what the cold light + replay did not put back (0.1.44: frames
// are presented and latch after the resume, the monitor shows one flat blue).
// NOT every address of the two segments (0.1.45 did that: the read of the stretches between the display blocks stalled the
// machine during the save, IPI timeout panic 28 Nov 04:58). Only the display blocks of pipe 0's picture path, by their absolute BAR5
// dword ranges from the write allowlist table (dcn41_allow_ranges.h), and the snapshot gives up at the first slow read.
static const struct { uint32_t lo, hi; const char *name; } kS3DcnRanges[] = {
	{ 0x0000392fu, 0x00003de1u, "DCHUBBUB..CURSOR0" }, { 0x00004185u, 0x00004288u, "DPP..CM0" }, { 0x00004cfcu, 0x00004e63u, "FMT0..OPP" },
	{ 0x00004f8au, 0x000051e1u, "ODM0..OTG3" }, { 0x00009000u, 0x000091efu, "MPCC0..MPCC" }, { 0x000092b2u, 0x0000935cu, "MPC..MPC" },
	{ 0x00009453u, 0x0000970bu, "MPCC" },
};
static const uint32_t kS3DcnMax = 4096u;
static uint32_t gS3DcnSnap[2][kS3DcnMax];
static uint32_t gS3DcnCount[2];
static bool gS3DcnHave[2];
void s3DcnSnapshot(uint32_t which) {
	if (which > 1u || !gDcn.dev) return;
	const uint64_t t0 = ::now_ns();
	uint32_t n = 0, slowAt = 0; uint64_t slowNs = 0;
	for (const auto &r : kS3DcnRanges) {
		for (uint32_t a = r.lo; a <= r.hi && n < kS3DcnMax; a++) {
			const uint64_t t = ::now_ns();
			gS3DcnSnap[which][n++] = dcn_rreg(&gDcn, a);
			const uint64_t d = ::now_ns() - t;
			if (d > 200000ull) { slowAt = a; slowNs = d; break; }
		}
		if (slowAt) break;
	}
	gS3DcnCount[which] = n;
	gS3DcnHave[which] = !slowAt;
	if (slowAt) N48LOG("s3resume: dcn: snapshot %u GIVEN UP at absolute dword %#x: that read took %llu us (%u registers read)", which, slowAt, (unsigned long long)(slowNs / 1000ull), n);
	else N48LOG("s3resume: dcn: snapshot %u (%s) of %u display registers in %llu us", which, which ? "after the resume" : "before the sleep, returned 60 Hz", n, (unsigned long long)((::now_ns() - t0) / 1000ull));
}
void s3DcnDiff() {
	if (!gS3DcnHave[0] || !gS3DcnHave[1] || gS3DcnCount[0] != gS3DcnCount[1]) { N48LOG("s3resume: dcn: no difference list (snapshots %u %u)", gS3DcnHave[0] ? 1u : 0u, gS3DcnHave[1] ? 1u : 0u); return; }
	uint32_t n = 0; for (uint32_t i = 0; i < gS3DcnCount[0]; i++) if (gS3DcnSnap[0][i] != gS3DcnSnap[1][i]) n++;
	N48LOG("s3resume: dcn: %u of %u display registers differ between the working state before the sleep and the state after the resume (absolute dword:before>after; segment 2 base 0x34c0, segment 3 base 0x9000)", n, gS3DcnCount[0]);
	static char line[400]; size_t at = 0; uint32_t onLine = 0, i = 0;
	for (const auto &r : kS3DcnRanges) {
		for (uint32_t a = r.lo; a <= r.hi && i < gS3DcnCount[0]; a++, i++) {
			if (gS3DcnSnap[0][i] == gS3DcnSnap[1][i]) continue;
			at += (size_t)snprintf(line + at, sizeof line - at, " %04x:%08x>%08x", a, gS3DcnSnap[0][i], gS3DcnSnap[1][i]);
			if (++onLine == 8u) { N48LOG("s3resume: dcndiff:%s", line); at = 0; onLine = 0; line[0] = 0; }
		}
	}
	if (onLine) N48LOG("s3resume: dcndiff:%s", line);
}
// Pipe 0's DPP (format converter, scaler, colour management) and its FMT output format back to the values of the working
// 60 Hz desktop before the sleep. 0.1.46 measured the difference: the cold plan leaves DSCL0_SCL_HORZ/VERT_FILTER_SCALE_RATIO = 0
// (was 0x01000000 = 1.0) and INIT = 1.0, so the scaler stretches ONE source pixel over the whole screen: the user's flat light blue
// is exactly the top-left pixel of WindowServer's surface (ff6e96b2), the earlier black the top-left of the console. Also
// CNVC_CFG0_FORMAT_CONTROL (alpha / expansion), FMT0 clamp / dither / expansion. Only registers that differ are written, each through
// the display allowlist, and read back.
uint32_t s3DcnRestorePipe0() {
	if (!gS3DcnHave[0] || !gDcn.dev) { N48LOG("s3resume: dcn: pipe 0 restore SKIPPED: no snapshot of the working state (return before the sleep failed?)"); return 0u; }
	static const struct { uint32_t lo, hi; } kRestore[] = { { 0x00004185u, 0x00004288u }, { 0x00004cfcu + (0x183fu - 0x183cu), 0x00004cfcu + (0x1845u - 0x183cu) } };
	uint32_t written = 0, held = 0, i = 0;
	const char *savedTag = gDcn.tag; gDcn.tag = "s3dpp0";
	for (const auto &r : kS3DcnRanges) {
		for (uint32_t a = r.lo; a <= r.hi && i < gS3DcnCount[0]; a++, i++) {
			bool want = false;
			for (const auto &w : kRestore) if (a >= w.lo && a <= w.hi) want = true;
			if (!want) continue;
			const uint32_t now = dcn_rreg(&gDcn, a), before = gS3DcnSnap[0][i];
			if (now == before) continue;
			dcn_wreg(&gDcn, a, before);
			written++;
			const uint32_t back = dcn_rreg(&gDcn, a);
			if (back == before) held++;
			N48LOG("s3resume: dcn: pipe 0 restore %04x (seg2 %04x): %08x -> %08x, reads %08x", a, a - 0x34c0u, now, before, back);
		}
	}
	gDcn.tag = savedTag;
	N48LOG("s3resume: dcn: pipe 0 restore: %u register(s) written back from the working state, %u read back as written", written, held);
	return written;
}

// The main display's hardware cursor (HUBP0 CURSOR0 seg2 0x679..0x682, DPP0 CNVC cursor seg2 0xcf0..0xcff) back from the working
// state before the sleep. 0.1.58: at +5 s after the resume these read 0 (address high, size, enable), and RDNA4FB refuses a round's
// Begin unless the legacy cursor is programmed as before (address = its cursor buffer, size = its frame, CNVC mode 0x20). The cursor
// buffer itself is in VRAM (restored) at the same MC address. Controls (0x679, 0xcf1) are written after the address / size words.
uint32_t s3DcnRestoreCursor0(char *note, size_t cap) {
	if (note && cap) note[0] = 0;
	if (!gS3DcnHave[0] || !gDcn.dev) { if (note) snprintf(note, cap, "no snapshot of the working state"); return 0u; }
	static const struct { uint32_t lo, hi; } kRestore[] = { { 0x34c0u + 0x679u, 0x34c0u + 0x682u }, { 0x34c0u + 0xcf0u, 0x34c0u + 0xcffu } };
	const uint32_t ctl[2] = { 0x34c0u + 0x679u, 0x34c0u + 0xcf1u };
	uint32_t written = 0, held = 0;
	const char *savedTag = gDcn.tag; gDcn.tag = "s3cur0";
	for (unsigned pass = 0; pass < 2u; pass++) {
		uint32_t i = 0;
		for (const auto &r : kS3DcnRanges) {
			for (uint32_t a = r.lo; a <= r.hi && i < gS3DcnCount[0]; a++, i++) {
				bool want = false;
				for (const auto &w : kRestore) if (a >= w.lo && a <= w.hi) want = true;
				if (!want) continue;
				const bool isCtl = a == ctl[0] || a == ctl[1];
				if ((pass == 0u) == isCtl) continue;   // pass 0: data words, pass 1: the two controls
				// The two controls come back ENABLED (bit 0: CURSOR0_CONTROL.CURSOR_ENABLE, CNVC_CUR0_CONTROL.CUR0_ENABLE). The working
				// state before the sleep is taken right after the return to 60 Hz, with the cursor off (03010204 / a4), but RDNA4FB's cached
				// visibility (hwCursorVisible) is not updated while the 160 Hz engine holds its writers, so after the wake it still believes
				// the cursor is shown and never writes the enable again: no pointer on the 4K until macOS hides and shows it (30 Nov 15:10,
				// also at 60 Hz). macOS hiding it later still works: RDNA4FB writes the disable on the next visibility change.
				const uint32_t now = dcn_rreg(&gDcn, a), before = gS3DcnSnap[0][i] | (isCtl ? 1u : 0u);
				if (now == before) continue;
				dcn_wreg(&gDcn, a, before);
				written++;
				const uint32_t back = dcn_rreg(&gDcn, a);
				if (back == before) held++;
				N48LOG("s3resume: dcn: cursor 0 restore %04x (seg2 %04x): %08x -> %08x, reads %08x", a, a - 0x34c0u, now, before, back);
			}
		}
	}
	gDcn.tag = savedTag;
	const uint32_t lo = dcn_rreg(&gDcn, 0x34c0u + 0x67au), hi = dcn_rreg(&gDcn, 0x34c0u + 0x67bu), sz = dcn_rreg(&gDcn, 0x34c0u + 0x67cu), cm = dcn_rreg(&gDcn, 0x34c0u + 0xcf1u);
	if (note) snprintf(note, cap, "%u register(s) written, %u read back; now address %x:%08x size %08x CNVC %08x (mode bits %x, want 20)", written, held, hi, lo, sz, cm, cm & 0x10070u);
	N48LOG("s3resume: dcn: cursor 0 restore: %s", note ? note : "");
	return written;
}

// What the scan owner counts, for the minute after a resume (does WindowServer present, do the frames latch, do interrupts come?)
void s3ScanTrace(const char *when) {
	IOLock *l = scan_lock(); if (!l) return;
	IOLockLock(l);
	uint64_t cur = 0; (void)dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur);
	uint32_t raw = 0; (void)dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw);
	const uint64_t now = ::now_ns();
	uint32_t px[3] = { 0, 0, 0 };
	if (gDcn.dev && cur >= gDcn.dev->vramMcBase && (cur - gDcn.dev->vramMcBase) + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size) {
		const uint64_t o = cur - gDcn.dev->vramMcBase, mid = 3840ull * 4ull * 1080ull + 1920ull * 4ull;
		px[0] = amdgpu::RBAR0_32(*gDcn.dev, o + 64u); px[1] = amdgpu::RBAR0_32(*gDcn.dev, o + mid); px[2] = amdgpu::RBAR0_32(*gDcn.dev, o + 40ull * 3840ull * 4ull + 3000ull * 4ull);
	}
	N48LOG("s3resume: scan trace [%s]: pixels of the surface on pipe 0: top-left %08x centre %08x menu-bar right %08x; plane format last %u, slots %u %u %u",
	       when, px[0], px[1], px[2], (unsigned)gScanFmtLast, (unsigned)gScanSlotFmt[0], (unsigned)gScanSlotFmt[1], (unsigned)gScanSlotFmt[2]);
	N48LOG("s3resume: scan trace [%s]: CNVC_CFG0_FORMAT_CONTROL %08x, HUBP0_DCHUBP_CNTL %08x, HUBP1_DCHUBP_CNTL %08x, DOMAIN16_PG_STATUS %08x",
	       when, dcn_rreg(&gDcn, gDcn.seg[2] + 0xcd0u), dcn_rreg(&gDcn, gDcn.seg[2] + 0x5f4u), dcn_rreg(&gDcn, gDcn.seg[2] + 0x6d0u), dcn_rreg(&gDcn, gDcn.seg[2] + 0x8au));
	N48LOG("s3resume: scan trace [%s]: present calls %llu, not taken by reason 1..10: %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu; hold held %u faulted %u reserved %u returned %u",
	       when, (unsigned long long)gScanPresentCalls, (unsigned long long)gScanWhy[1], (unsigned long long)gScanWhy[2], (unsigned long long)gScanWhy[3], (unsigned long long)gScanWhy[4], (unsigned long long)gScanWhy[5],
	       (unsigned long long)gScanWhy[6], (unsigned long long)gScanWhy[7], (unsigned long long)gScanWhy[8], (unsigned long long)gScanWhy[9], (unsigned long long)gScanWhy[10],
	       (unsigned)gScan.dpHold.held, (unsigned)gScan.dpHold.faulted, (unsigned)gScan.dpHold.reserved, (unsigned)gScan.dpHold.returned);
	N48LOG("s3resume: scan trace [%s]: acquired %u pair %u; presents %llu vupdates %llu latches irq %llu poll %llu refused %llu; last scanout call %llu ms ago; interrupt entries %llu; pipe 0 at %#llx, OTG0 frame %u",
	       when, gScan.acquired ? 1u : 0u, gScan.dpPair.live ? 1u : 0u, (unsigned long long)gScan.presentSeq, (unsigned long long)gScan.vupdates,
	       (unsigned long long)gScan.latchIrq, (unsigned long long)gScan.latchPoll, (unsigned long long)gScan.refused,
	       (unsigned long long)(now >= gScan.lastActivityNs ? (now - gScan.lastActivityNs) / 1000000ull : 0ull),
	       (unsigned long long)gDcn.dceEntries, (unsigned long long)cur, raw);
	IOLockUnlock(l);
}
uint32_t s3ScanReplay(char *note, size_t cap, bool flipLast) {
	(void)s3DcnRestorePipe0();
	IOLock *l = scan_lock();
	if (!l) { if (note) snprintf(note, cap, "no scan lock"); return 1u; }
	// (test of this stage) is there LIGHT on the monitor after the cold light at all? Eight colour bars, 400 rows high, written by
	// the CPU into the middle of the surface pipe 0 shows now (the firmware's console, all black so far) and left there for 4 s before the
	// flip below. Bars seen = link, stream and plane work and only the content was missing; no bars = the output itself is dark.
	if (gDcn.dev) {
		uint64_t c = 0;
		if (!dpMainForeign() &&      // The bars assume the reference monitor's 3840-pixel rows
		    dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &c) == DCN41_OK && c >= gDcn.dev->vramMcBase &&
		    (c - gDcn.dev->vramMcBase) + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size) {
			static const uint32_t kBars[8] = { 0xffffffffu, 0xffffff00u, 0xff00ffffu, 0xff00ff00u, 0xffff00ffu, 0xffff0000u, 0xff0000ffu, 0xff404040u };
			const uint64_t off = c - gDcn.dev->vramMcBase;
			for (uint32_t y = 880u; y < 1280u; y++) {
				const uint64_t row = off + (uint64_t)y * 3840ull * 4ull;
				for (uint32_t x = 0; x < 3840u; x++) amdgpu::WBAR0_32(*gDcn.dev, row + (uint64_t)x * 4ull, kBars[x / 480u]);
			}
			const uint32_t back = amdgpu::RBAR0_32(*gDcn.dev, off + 1080ull * 3840ull * 4ull + 100ull * 4ull);
			N48LOG("s3resume: scan: TEST PATTERN: 8 colour bars in rows 880..1279 of the surface on pipe 0 (%#llx), reads back 0x%08x; %s", (unsigned long long)c, back,
			       flipLast ? "shown for 2 s, then the desktop's surface" : "LEFT ON (the return before the sleep failed: nobody presents on this pipe)");
			if (flipLast) IOSleep(2000);
		} else N48LOG("s3resume: scan: test pattern not drawn (pipe 0 surface %#llx not readable or outside BAR0)", (unsigned long long)c);
	}
	IOLockLock(l);
	ScanGeom g {}; scan_read_geom(&g);
	uint64_t cur = 0; const bool rd = dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK;
	uint32_t raw = 0; const bool fc = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK;
	if (fc) (void)n48scan::fc_rebase(gScan.fc, raw);
	const uint64_t believed = gDcn.d.hubp_request_addr[0]; const bool valid = gDcn.d.hubp_request_valid[0];
	if (rd && cur) { gDcn.d.hubp_request_addr[0] = cur; gDcn.d.hubp_request_valid[0] = 1; }
	// The scan owner's interrupt source again. Acquire enabled VUPDATE_NO_LOCK on OTG0 (the latch witness and the frame clock
	// WindowServer's presents are paced by); that enable is a display register, gone with the sleep, and the cold light replays the
	// firmware's plan, which has no interrupt in it (0.1.43: the picture of the last frame stood, no new frame ever followed it).
	if (gScan.acquired && gDcn.srcEnabled) {
		struct dcn41_irq on { (uint8_t)gDcn.srcKind, (uint8_t)gDcn.srcInst };
		const char *savedTag = gDcn.tag; gDcn.tag = "s3irq";
		const int irqRc = dcn41_irq_set(&gDcn.d, on, true);
		gDcn.tag = savedTag;
		N48LOG("s3resume: scan: interrupt source kind %u on OTG%u enabled again: rc %d (interrupt entries so far %llu, vupdates %llu)",
		       (unsigned)on.kind, (unsigned)on.inst, irqRc, (unsigned long long)gDcn.dceEntries, (unsigned long long)gScan.vupdates);
	} else N48LOG("s3resume: scan: no interrupt source to enable again (acquired %u, source enabled %u)", gScan.acquired ? 1u : 0u, gDcn.srcEnabled ? 1u : 0u);
	// The picture of the last present before the sleep instead of the (empty) console: the surface the owner had asked for is in
	// the restored video memory, has the cold light's geometry (3840 x 2160, pitch 3840) and lies in the flip window. One ordinary flip.
	int flipRc = -1;
	if (flipLast && rd && valid && believed != 0ull && believed != cur && believed >= gDcn.d.scanout_lo && believed < gDcn.d.scanout_hi &&
	    g.w == 3840u && g.h == 2160u && g.pitchPx == 3840u) {
		const char *savedTag = gDcn.tag; gDcn.tag = "s3resume";
		flipRc = dcn41_hubp_program_flip(&gDcn.d, 0u, believed, 0u, false, false);
		gDcn.tag = savedTag;
		N48LOG("s3resume: scan: pipe 0 flipped to the last surface before the sleep %#llx: rc %d", (unsigned long long)believed, flipRc);
	}
	const bool acquired = gScan.acquired, pair = gScan.dpPair.live;
	IOLockUnlock(l);
	if (flipRc == 0) {      // Did the flip land, and is there a picture in that surface? (three pixels each of the console and the surface)
		IOSleep(50);
		uint64_t now = 0, early = 0; bool pend = true;
		(void)dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &now);
		(void)dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early);
		uint32_t px[6] = { 0, 0, 0, 0, 0, 0 };
		if (gDcn.dev) {
			const uint64_t c0 = cur - gDcn.dev->vramMcBase, s0 = believed - gDcn.dev->vramMcBase, mid = 3840ull * 4ull * 1080ull + 1920ull * 4ull;
			if (s0 + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size && c0 + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size) {
				px[0] = amdgpu::RBAR0_32(*gDcn.dev, c0 + 64u); px[1] = amdgpu::RBAR0_32(*gDcn.dev, c0 + mid); px[2] = amdgpu::RBAR0_32(*gDcn.dev, c0 + mid * 2u - 64u);
				px[3] = amdgpu::RBAR0_32(*gDcn.dev, s0 + 64u); px[4] = amdgpu::RBAR0_32(*gDcn.dev, s0 + mid); px[5] = amdgpu::RBAR0_32(*gDcn.dev, s0 + mid * 2u - 64u);
			}
		}
		N48LOG("s3resume: scan: 50 ms after the flip: programmed %#llx, in use %#llx, pending %u; pixels console %08x %08x %08x, surface %08x %08x %08x",
		       (unsigned long long)now, (unsigned long long)early, pend ? 1u : 0u, px[0], px[1], px[2], px[3], px[4], px[5]);
	}
	if (note) snprintf(note, cap, "pipe 0 shows %#llx (%ux%u, pitch %u px, %u-bit, read %u); the scan owner (acquired %u, pair live %u) had asked for %#llx (valid %u); frame counter %s (raw %u)",
	                   (unsigned long long)cur, g.w, g.h, g.pitchPx, g.fmt, rd ? 1u : 0u, acquired ? 1u : 0u, pair ? 1u : 0u, (unsigned long long)believed, valid ? 1u : 0u, fc ? "re-anchored" : "NOT read", raw);
	N48LOG("s3resume: scan: pipe 0 shows %#llx (%ux%u, pitch %u px, %u-bit); owner acquired %u, pair live %u, last request %#llx (valid %u); frame counter %s (raw %u)",
	       (unsigned long long)cur, g.w, g.h, g.pitchPx, g.fmt, acquired ? 1u : 0u, pair ? 1u : 0u, (unsigned long long)believed, valid ? 1u : 0u, fc ? "re-anchored" : "NOT read", raw);
	return rd && fc ? 0u : 2u;
}

// `dcnmode 0` on a native boot: end a running trial (it restores and answers ABORT), then put every register of the golden set that differs back. True when it acted (a golden copy exists).
static bool mt_emergency_restore(const char *why) {
	if (amdgpu::native_s1b_state().gate != n48native::kGateOn || !mt_ensure_lock() || !gDcn.armed) return false;
	n48mt::request_abort(kMtHw, gMt);
	n48mt::hold_abort_scan(kMtHw, gMt);    // A running hold's scanout plane goes back FIRST (no lock held here)
	const bool idle = n48mt::wait_idle(kMtHw, gMt, 20000u, 50u);
	if (!gMt.everWrote) {                  // 0.0.605 review: no trial ever wrote anything this boot, so there is nothing of ours to put back (as mt_shutdown)
		// But a hold raised by a trial that died before its first write is still HELD: nothing was written, the display is at 60 Hz, so it comes off after 3 s of the 60 Hz rate reads back.
		uint32_t prc0 = 0u;
		const bool healthy0 = n48mt::health_now(kMtHw, &prc0);
		const uint32_t rel0 = n48mt::emergency_release(kMtHw, gMt, mt_timing(), idle, 0u, healthy0, 3000u);
		if (rel0 != n48dal::kRlNotHeld) N48LOG("mode-trial: %s: clock hold release (nothing written) -> %u; hold state %s", why, rel0, n48dal::hold_state_name(amdgpu::dal_hold_state()));
		return false;
	}
	n48mt::Recover rc {};
	n48mt::emergency_recover(kMtHw, gMt, &rc);   // The golden restore, then the DP1 resync when the display back end is unhealthy
	N48LOG("mode-trial: %s: full golden restore - %s, %u register(s) written, %u still differ, trial %s", why, rc.have ? "copy present" : "NO COPY (nothing touched)", rc.restored, rc.bad, idle ? "idle" : "STILL RUNNING");
	// (P4 caller `dcnmode 0`) a clock hold a dead trial left HELD is released after the golden restore + resync VERIFIED, including 3 s of the 60 Hz rate. A restore that did not verify never releases.
	if (rc.have) {
		const uint32_t rel = n48mt::emergency_release(kMtHw, gMt, mt_timing(), idle, rc.bad, rc.healthyAfter, 3000u);
		if (rel != n48dal::kRlNotHeld) N48LOG("mode-trial: %s: clock hold release -> %u (%s); hold state %s", why, rel, rel == n48dal::kRlOk ? "released" : rel == n48dal::kRlBadRestore ? "NOT released: the restore did not verify" : "FAILED", n48dal::hold_state_name(amdgpu::dal_hold_state()));
	}
	if (rc.have) N48LOG("mode-trial: %s: display back end %s before; resync %s (rc %u); %s after, DIO_ERROR_COUNT growth %u since", why, rc.healthyBefore ? "healthy" : "UNHEALTHY", rc.resynced ? "ran" : "not needed", rc.rc, rc.healthyAfter ? "healthy" : "STILL UNHEALTHY", rc.dioGrowth);
	return rc.have;
}

// The selector body (n1c_mode_trial). Success unless the arguments are malformed; the verdict is inside *o.
uint32_t modeTrial(uint64_t row, uint64_t dwellMs, uint64_t flags, struct n48n_mode_result *o) {
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { if(o)n48mt::detail::zero(o); return n48scan::kBusy; }
	if (o == nullptr || !mt_ensure_lock()) return n48scan::kNoResources;
	n48mt::run_trial(kMtHw, gMt, mt_timing(), row > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)row, dwellMs > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)dwellMs, flags > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)flags, o);
	N48LOG("mode-trial: row %u dwell %u ms -> %s (verdict %u, deny %u, flags %#x): wrote %u, skipped %u; watchdog %u; latched %u",
	       o->row, o->dwell_req_ms, o->verdict == N48N_MODE_V_PASS ? "PASS" : o->verdict == N48N_MODE_V_DENIED ? "DENIED" : "FAILED", o->verdict, o->deny, o->flags, o->nwrite, o->nskip, o->wd_fired, o->latched);
	N48LOG("mode-trial: OTG %u -> %u mHz (expected %u), after %u mHz; DIO fifo %u -> %u count %u -> %u; registers still differing %u",
	       o->rate_before_mhz, o->rate_trial_mhz, o->rate_expect_mhz, o->rate_after_mhz, o->fifo_before, o->fifo_after, o->errcnt_before, o->errcnt_after, o->mismatch);
	N48LOG("mode-trial: underflow HUBP %#x/%#x/%#x OPTC %#x/%#x/%#x (before/settle/after), max status %u timeout %u, %u samples, %u clears, first at %u ms",
	       o->ext.uf_hubp_before, o->ext.uf_hubp_settle, o->ext.uf_hubp_after, o->ext.uf_optc_before, o->ext.uf_optc_settle, o->ext.uf_optc_after, o->ext.uf_hubp_max, o->ext.uf_timeout_max, o->ext.uf_samples, o->ext.uf_clears, o->ext.uf_first_ms);
	N48LOG("mode-trial: resync runs %u attempts %u rc %u/%u blank %u us unblank %u us DIO growth %u restore rc %u / %u; lock rc %u wait %u us pending %#x vert max %u db %#x/%#x/%#x drr %u/%u/%u",
	       o->ext.rs_runs, o->ext.rs_attempts, o->ext.rs_rc_first, o->ext.rs_rc_last, o->ext.rs_blank_us, o->ext.rs_unblank_us, o->ext.rs_dio_errs, o->ext.rs_restore_rc, o->ext.rs_restore_dio_errs,
	       o->ext.lk_rc, o->ext.lk_wait_us, o->ext.lk_pending_seen, o->ext.lk_vert_max, o->ext.lk_db_before, o->ext.lk_db_during, o->ext.lk_db_after, o->ext.lk_drr_before, o->ext.lk_drr_during, o->ext.lk_drr_after);
	if (o->row == N48N_MODE_ROW_120 || o->ext.hold_state != 0u || o->ext.hold_pre != 0u)
		N48LOG("mode-trial: clock hold %s: raise rc %u (pre %u) in %u ms, DFS %u/%u kHz; release rc %u in %u ms, DFS %u/%u kHz; %u DAL msgs; sampled %u (lost %u), lowest %u/%u kHz; flags %#x",
		       n48dal::hold_state_name(o->ext.hold_state), o->ext.hold_rc, o->ext.hold_pre, o->ext.hold_raise_ms, o->ext.hold_khz_raised[0], o->ext.hold_khz_raised[1], o->ext.hold_rel_rc, o->ext.hold_release_ms,
		       o->ext.hold_khz_released[0], o->ext.hold_khz_released[1], o->ext.hold_msgs, o->ext.hold_samples, o->ext.hold_lost, o->ext.hold_dfs_min[0], o->ext.hold_dfs_min[1], o->ext.hold_flags);
	return n48scan::kOk;
}

bool modeTrialBusy() { return __atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST) != 0u; }

// ---- 0.0.609: the HELD mode (row 120): the launcher, the runner thread, the release and the session hook -----------------------------------------------------------------------------------------
// The whole trial runs on ONE kernel thread (mt_hold_runner) with a HoldCfg; the selector's caller only starts it and waits for the entry snapshot (or the end, when the trial was denied or failed). Nothing here
// takes a lock but through mt_lock / mt_unlock (the copies of the result buffers); the waits are IOSleep with nothing held.
static n48mt::HoldCfg gMtHoldCfg { 0u, 0u };
static void mt_hold_runner(void *, wait_result_t) {
	const n48mt::HoldCfg cfg = gMtHoldCfg;
	// The runner owns its own admission across all sleeps and restoration.
	// If closure raced launch, finish the launch bookkeeping without any trial.
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) {
		n48mt::detail::zero(&gMt.heldFinal);
		n48mt::detail::deny(kMtHw,gMt,&gMt.heldFinal,N48N_MODE_D_BUSY);
		n48mt::hold_runner_done(gMt);
		__atomic_fetch_sub(&gMtHoldAlive,1u,__ATOMIC_RELEASE);
		return;
	}
	n48mt::run_trial(kMtHw, gMt, mt_timing(), N48N_MODE_ROW_120, cfg.maxMs, 0u, &gMt.heldFinal, &cfg);
	N48LOG("mode-hold: ENDED verdict %u (end %u, flags %#x, hold_flags %#x): held %u ms, %u register(s) still differ, latched %u", gMt.heldFinal.verdict, gMt.heldFinal.hold_end, gMt.heldFinal.flags, gMt.heldFinal.hold_flags,
	       gMt.heldFinal.dwell_done_ms, gMt.heldFinal.mismatch, gMt.heldFinal.latched);
	n48mt::hold_runner_done(gMt);                                   // the result buffer is final; the hold slot is free
	__atomic_fetch_sub(&gMtHoldAlive, 1u, __ATOMIC_RELEASE);        // the thread touches nothing of ours after this
}
static void mt_result_denied(struct n48n_mode_result *o, uint32_t why) {
	n48mt::detail::zero(o);
	o->row = N48N_MODE_ROW_120;
	n48mt::detail::deny(kMtHw, gMt, o, why);
}
static void mt_copy_result(struct n48n_mode_result *o, const struct n48n_mode_result &src) { mt_lock(nullptr); *o = src; mt_unlock(nullptr); }
uint32_t modeHold(uint32_t sess, uint64_t maxMs, uint64_t flags, struct n48n_mode_result *o) {
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { if(o)n48mt::detail::zero(o); return n48scan::kBusy; }
	if (o == nullptr || !mt_ensure_lock()) return n48scan::kNoResources;
	const uint64_t want = maxMs == 0ull ? (uint64_t)N48N_MODE_DEFAULT_HOLD_MS : maxMs;
	const n48mt::HoldCfg cfg { want > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)want, flags > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)flags };
	if (!n48mt::hold_cfg_ok(cfg)) { mt_result_denied(o, N48N_MODE_D_BAD_DWELL); return n48scan::kOk; }
	if (!n48mt::hold_launch_claim(gMt)) { mt_result_denied(o, N48N_MODE_D_BUSY); return n48scan::kOk; }   // one hold at a time, from the claim until its runner is done
	n48mt::hold_launch_prepare(gMt, sess, cfg);
	gMtHoldCfg = cfg;
	__atomic_fetch_add(&gMtHoldAlive, 1u, __ATOMIC_ACQ_REL);
	thread_t th = nullptr;
	const kern_return_t kr = kernel_thread_start(&mt_hold_runner, nullptr, &th);
	if (kr != KERN_SUCCESS) {
		__atomic_fetch_sub(&gMtHoldAlive, 1u, __ATOMIC_ACQ_REL);
		n48mt::hold_runner_done(gMt);
		N48LOG("mode-hold: the hold thread did not start (kr %#x)", kr);
		mt_result_denied(o, N48N_MODE_D_WATCHDOG);
		return n48scan::kOk;
	}
	thread_deallocate(th);
	N48LOG("mode-hold: STARTED by session %u: max %u ms, flags %#x (HANDOFF %d)", sess, cfg.maxMs, cfg.flags, (cfg.flags & N48N_HOLD_F_HANDOFF) != 0u ? 1 : 0);
	// Wait (bounded, ~90 s: the pre-hold phases take ~12 s) for the hold to be UP or for the trial to have ended without one.
	for (uint32_t i = 0; i < 9000u; i++) {
		if (n48mt::ld(gMt.held) != 0u) { mt_copy_result(o, gMt.heldEntry); return n48scan::kOk; }
		if (n48mt::ld(gMt.runnerDone) != 0u) { mt_copy_result(o, gMt.heldFinal); return n48scan::kOk; }
		/*nolock*/ IOSleep(10);
	}
	N48LOG("mode-hold: the hold neither entered nor ended in 90 s (it continues on its own; the watchdog bounds it)");
	return n48scan::kBusy;
}
// ModeRelease: end a running hold (unless QUERY), wait for the whole end sequence, hand back the FINAL result; DENIED (not held) when no hold ever ran this boot.
uint32_t modeRelease(uint64_t flags, struct n48n_mode_result *o) {
	if (o == nullptr || !mt_ensure_lock()) return n48scan::kNoResources;
	if ((flags & ~(uint64_t)N48N_REL_F_MASK) != 0ull) return n48scan::kBadArg;
	const bool query = (flags & N48N_REL_F_QUERY) != 0ull;
	if (n48mt::ld(gMt.held) != 0u && query) { mt_copy_result(o, gMt.heldEntry); return n48scan::kOk; }
	if (n48mt::ld(gMt.launching) == 0u) {                            // no hold is running: the last one's final result, if there was one
		if (gMt.heldFinal.verdict == 0u) { mt_result_denied(o, N48N_MODE_D_NOT_HELD); return n48scan::kOk; }
		mt_copy_result(o, gMt.heldFinal);
		return n48scan::kOk;
	}
	if (query) { mt_result_denied(o, N48N_MODE_D_NOT_HELD); return n48scan::kOk; }   // a hold is starting but is not up yet
	if (n48mt::hold_request_release(gMt)) N48LOG("mode-hold: RELEASE requested");
	for (uint32_t i = 0; i < 4000u; i++) {                           // the end sequence is ~10 s at the worst
		if (n48mt::ld(gMt.runnerDone) != 0u && n48mt::ld(gMt.launching) == 0u) { mt_copy_result(o, gMt.heldFinal); return n48scan::kOk; }
		/*nolock*/ IOSleep(10);
	}
	return n48scan::kBusy;
}
// The native client's close (n1c_close, AFTER its scanout plane was put back, under the client lock): atomic words only.
void modeHoldSessionClosed(uint32_t sess) { n48mt::hold_session_closed(kMtHw, gMt, sess); }
bool modeHoldActive() { return n48mt::ld(gMt.launching) != 0u || n48mt::ld(gMt.held) != 0u; }

// Kext stop: end a running trial (restore + ABORT), put the golden set back, wait (bounded) for the watchdog threads. Called first thing in scanShutdown, before the registers are unmapped.
static void mt_shutdown() {
	if (gMtLock == nullptr) return;
	n48mt::request_abort(kMtHw, gMt);
	n48mt::hold_abort_scan(kMtHw, gMt);    // As in mt_emergency_restore
	const bool idle = n48mt::wait_idle(kMtHw, gMt, 20000u, 50u);
	if (gMt.everWrote) {
		uint32_t restored = 0; bool have = false;
		const uint32_t bad = n48mt::restore_from_golden(kMtHw, gMt, &restored, &have);
		// (P4 caller: the kext stop) after a VERIFIED golden restore (registers equal and the back end healthy) a clock hold still HELD is released; otherwise it stays (STUCK).
		uint32_t prc = 0u;
		const bool healthy = n48mt::health_now(kMtHw, &prc);
		if (have) (void)n48mt::emergency_release(kMtHw, gMt, mt_timing(), idle, bad, healthy, 0u);
	}
	for (uint32_t i = 0; i < 2000u && (__atomic_load_n(&gMtWdAlive, __ATOMIC_ACQUIRE) != 0u || __atomic_load_n(&gMtHoldAlive, __ATOMIC_ACQUIRE) != 0u); i++) /*nolock*/ IOSleep(1);
	if (__atomic_load_n(&gMtWdAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("mode-trial: kext stop: a watchdog thread is still alive after 2 s");
	if (__atomic_load_n(&gMtHoldAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("mode-trial: kext stop: a hold thread is still alive after 2 s");
}

// Kext stop: restore the console (idempotent) and wait, bounded at 2 s, for every watchdog thread to finish before the caller unmaps the registers.
void dp2HotplugStop();   // navi48_dp2_hotplug.inc
void scanShutdown() {
	dp2HotplugStop();        // 866: the watcher thread ends before anything is unmapped
	bool dpHeld = false;
	if (gScan.lock) {
		IOLockLock(gScan.lock); dpHeld = n48dpscan::blocks_stop(gScan.dpHold);
		if (dpHeld) { n48dpscan::fault(gScan.dpHold, n48dpscan::Shutdown); gScan.restoreFailed = true; }
		IOLockUnlock(gScan.lock);
	}
	if (!dpHeld) mt_shutdown();                           // The mode trial ends and the golden set is put back first (before the scan-lock early return: a trial needs no scan lock)
	scanXShutdown();                        // (M6 Stage 1b) instance 2's A is restored (and its watchdog waited for) before the registers go away; inert when the latches are OFF
	if (gScan.lock == nullptr) return;
	uint64_t r[2] = { 1, 0 };
	(void)scan_restore("kext stop", true, 0u, r);
	for (uint32_t i = 0; i < 2000u && __atomic_load_n(&gScan.watchdogAlive, __ATOMIC_ACQUIRE) != 0u; i++) /*nolock*/ IOSleep(1);
	if (__atomic_load_n(&gScan.watchdogAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("n48scan: kext stop: a watchdog thread is still alive after 2 s");
}

}  // namespace n48dcn

// =====================================================================================================================================================================================================
// (multi-monitor track, stage M1) THE THREE READ-ONLY INSTRUMENTS. Decisions: navi48_dispread.h; sequences: navi48_dispread_flow.h; host test:
// tests/native_dispread_test.cpp (with planted breaks in tests/native_dispread_plant.sh).
//   ddcread   <line> <block>  the ONLY one of the three that writes registers: the DC_I2C engine's own (BASE_IDX 2, absolute 0x5358..0x539e, allowlist range "DC..DIG6" 0x5358..0x53d3), each write through
//             dcn41_allow_write, and only after the arbitration read says the engine is free. Needs bind() (the allowlist), like the DCN verbs 74-77.
//   dmubring  [page]          register READS through the read-only device attach() built; ring memory only through amdgpu::RBAR0_32 (the BAR0 aperture) - NEVER MM_INDEX. This card's ring sits at VRAM offset
//             ~15.7 GiB (REGION4, an earlier analysis), outside the 256 MiB aperture, so the verb reports RING_UNREACHABLE and the decode half is exercised by the host test only.
//   dispcensus [page]         register READS through the same read-only device.
// =====================================================================================================================================================================================================
namespace {
struct DdcStore {
	bool     valid { false };
	uint32_t line { 0 }, block { 0 }, status { 0 }, arb { 0 }, arbAfter { 0 }, sw { 0 }, seq { 0 };
	bool     released { false };
	uint8_t  data[N48DR_EDID_BLOCK] { };
};
DdcStore gDdc;
volatile uint32_t gDdcBusy = 0;
uint32_t gDdcSeq = 0;

// The environment navi48_dispread_flow.h's ddc_read runs over: reads through the bound device (counted), writes ONLY through the allowlist.
struct DdcKextEnv {
	bool refusedFlag { false };
	uint32_t rd(uint32_t baseIdx, uint32_t off) {
		const uint32_t a = dcn41_abs_rd(&gDcn.d, off, baseIdx);   // The READ-ONLY twin (BASE_IDX 1 = the prescale register); wr2 below keeps dcn41_abs
		return a == DCN41_BAD_OFFSET ? 0xFFFFFFFFu : dcn_rreg(&gDcn, a);
	}
	void wr2(uint32_t off, uint32_t v) {
		const uint32_t a = dcn41_abs(&gDcn.d, off, 2u);
		if (a == DCN41_BAD_OFFSET || !dcn41_allow_write(&gDcn.allow, a, v, "ddcread")) {
			refusedFlag = true;
			N48LOG("ddcread: REFUSED write offset %#x = %#010x (abs %#010x) by the allowlist", off, v, a);
			return;
		}
		amdgpu::WREG32(*gDcn.dev, a, v);
	}
	bool refused() const { return refusedFlag; }
	void delay_us(uint32_t us) { dcn_udelay(nullptr, us); }   // the file's ONE delay glue (IODelay); tests/native_s2d_test.cpp pins that there is exactly one
};
// Reads only, through the read-only device (no bind needed).
struct RoKextEnv {
	uint32_t rd(uint32_t baseIdx, uint32_t off) {
		const uint32_t a = dcn41_abs_rd(&gLr.d, off, baseIdx);   // (M4a) BASE_IDX 1 / 3 resolve for READS; this environment has no write member
		return a == DCN41_BAD_OFFSET ? 0xFFFFFFFFu : gLr.d.rreg(gLr.d.cookie, a);
	}
};
// The ring memory reader: the BAR0 aperture and nothing else.
struct Bar0Mem {
	amdgpu::DeviceContext *dev;
	uint32_t rd32(uint64_t off) { return amdgpu::RBAR0_32(*dev, off); }
};
}  // namespace

// (stage M1.5) the kext's existing serialised MM_INDEX READER (Navi48Bringup.cpp; gVramMmLock and the MM-priority scope inside it). Declared here, defined there; region4read's ONLY VRAM access.
bool navi48_vram_read_mm(uint64_t vramOffset, uint32_t *dst, uint32_t dwords);

namespace {
// region4read's memory: the sequence (n48dr::region4_read) can only call rd(), which is the read-only reader above. There is no write member to call.
struct R4Mem {
	bool rd(uint64_t vramOff, uint32_t *dst, uint32_t n) { return navi48_vram_read_mm(vramOff, dst, n); }
};
struct R4Store {
	bool     valid { false };
	uint32_t status { 0 }, seq { 0 }, off { 0 }, dwords { 0 };
	uint64_t base { 0 };
	uint32_t d[N48DR_R4_MAX_DWORDS] { };
};
R4Store gR4;
volatile uint32_t gR4Busy = 0;
uint32_t gR4Seq = 0;
}  // namespace

namespace n48dcn {

// HDMI40-BEGIN
#include "navi48_hdmiedid.inc"

// HDMI40-END
uint32_t ddcRead(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { for (unsigned i=0;i<13u;++i) out[i]=0; out[0]=N48DR_BUSY; return N48DR_BUSY; }

	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	if (!n48dr_ddc_arg_ok(arg)) { n48dr_ddc_fill(out, N48DR_BAD_ARG, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, nullptr); return N48DR_BAD_ARG; }
	const uint32_t block = (uint32_t)(arg & 0xFFu), line = (uint32_t)((arg >> 8) & 0xFFu), page = (uint32_t)((arg >> 16) & 0xFFu);
	if (!__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) || !gDcn.dev) { n48dr_ddc_fill(out, N48DR_NO_DEVICE, page, 0u, 0u, 0u, 0u, 0u, 0u, 0u, nullptr); return N48DR_NO_DEVICE; }
	if (__atomic_exchange_n(&gDdcBusy, 1u, __ATOMIC_ACQ_REL) != 0u) { n48dr_ddc_fill(out, N48DR_BUSY, page, 0u, 0u, 0u, 0u, 0u, 0u, 0u, nullptr); return N48DR_BUSY; }
	uint32_t status;
	if (page == 1u) {                                              // the stored bytes 88..127 of the last page-0 read of THIS (line, block): no bus access at all
		if (!gDdc.valid || gDdc.line != line || gDdc.block != block) {
			status = N48DR_NO_DATA;
			n48dr_ddc_fill(out, status, page, 0u, 0u, 0u, 0u, 0u, 0u, 0u, nullptr);
		} else {
			status = gDdc.status;
			n48dr_ddc_fill(out, status, page, n48dr_edid_sum(gDdc.data) == 0u && status == N48DR_OK, block == 0u && n48dr_edid_header_ok(gDdc.data), gDdc.released, gDdc.seq, gDdc.arbAfter, gDdc.arb, gDdc.sw, gDdc.data);
		}
	} else {
		DdcKextEnv env;
		const n48dr::DdcResult r = n48dr::ddc_read(env, line, block);
		gDdc.valid = true; gDdc.line = line; gDdc.block = block; gDdc.status = r.status; gDdc.arb = r.arb; gDdc.arbAfter = r.arbAfter; gDdc.sw = r.swStatus;
		gDdc.released = r.released; gDdc.seq = ++gDdcSeq;
		for (unsigned i = 0; i < N48DR_EDID_BLOCK; i++) gDdc.data[i] = r.status == N48DR_OK ? r.data[i] : 0u;
		status = r.status;
		const bool csum = status == N48DR_OK && n48dr_edid_sum(gDdc.data) == 0u;
		n48dr_ddc_fill(out, status, 0u, csum, block == 0u && status == N48DR_OK && n48dr_edid_header_ok(gDdc.data), r.released, gDdc.seq, r.arbAfter, r.arb, r.swStatus, status == N48DR_OK ? gDdc.data : nullptr);
		N48LOG("ddcread: line %u block %u -> status %u (%s); arb %#010x after release %#010x, sw_status %#010x, polls %u, released %u, checksum %s",
		       line, block, status, n48dr_status_name(status), r.arb, r.arbAfter, r.swStatus, r.polls, r.released ? 1u : 0u, status != N48DR_OK ? "n/a" : csum ? "OK" : "BAD");
		if (status == N48DR_OK)
			for (unsigned row = 0; row < 8u; row++) {
				const uint8_t *d = gDdc.data + row * 16u;
				N48LOG("ddcread: %03x: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x", row * 16u,
				       d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], d[8], d[9], d[10], d[11], d[12], d[13], d[14], d[15]);
			}
	}
	__atomic_store_n(&gDdcBusy, 0u, __ATOMIC_RELEASE);
	return status;
}

// Verb 99 `scdcread <line> <off> [len]` - a READ-ONLY SCDC read from the HDMI sink (slave 0x54) over the SAME DC_I2C engine sequence as ddcread (n48dr::i2c_xfer: arbitration verdict first,
// bounded poll, always released) and the same busy flag (one engine, one transaction at a time). The only bus write is the 1-byte register offset (n48dr_plan_scdc). Needs bind() like ddcread (the engine's registers are
// written through the DCN allowlist). The three-line answer is also in the driver log so an unattended run is readable without the CLI.
uint32_t scdcRead(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { for (unsigned i=0;i<13u;++i) out[i]=0; out[0]=N48DR_BUSY; return N48DR_BUSY; }

	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	if (!n48dr_scdc_arg_ok(arg)) { n48dr_scdc_fill(out, N48DR_BAD_ARG, 0u, 0u, 0u, 0u, 0u, 0u, nullptr); return N48DR_BAD_ARG; }
	const uint32_t line = (uint32_t)(arg & 0xFFu), off = (uint32_t)((arg >> 8) & 0xFFu), len = (uint32_t)((arg >> 16) & 0xFFu);
	if (!__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) || !gDcn.dev) { n48dr_scdc_fill(out, N48DR_NO_DEVICE, len, 0u, 0u, 0u, 0u, 0u, nullptr); return N48DR_NO_DEVICE; }
	if (__atomic_exchange_n(&gDdcBusy, 1u, __ATOMIC_ACQ_REL) != 0u) { n48dr_scdc_fill(out, N48DR_BUSY, len, 0u, 0u, 0u, 0u, 0u, nullptr); return N48DR_BUSY; }
	DdcKextEnv env;
	const n48dr::DdcResult r = n48dr::scdc_read(env, line, off, len);
	const uint32_t seq = ++gDdcSeq;
	n48dr_scdc_fill(out, r.status, len, r.released, seq, r.arbAfter, r.arb, r.swStatus, r.status == N48DR_OK ? r.data : nullptr);
	N48LOG("scdcread: line %u offset %#04x len %u -> status %u (%s); arb %#010x after release %#010x, sw_status %#010x, polls %u, released %u",
	       line, off, len, r.status, n48dr_status_name(r.status), r.arb, r.arbAfter, r.swStatus, r.polls, r.released ? 1u : 0u);
	if (r.status == N48DR_OK) {
		N48LOG("scdcread: %#04x: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x", off,
		       r.data[0], len > 1u ? r.data[1] : 0u, len > 2u ? r.data[2] : 0u, len > 3u ? r.data[3] : 0u, len > 4u ? r.data[4] : 0u, len > 5u ? r.data[5] : 0u, len > 6u ? r.data[6] : 0u, len > 7u ? r.data[7] : 0u,
		       len > 8u ? r.data[8] : 0u, len > 9u ? r.data[9] : 0u, len > 10u ? r.data[10] : 0u, len > 11u ? r.data[11] : 0u, len > 12u ? r.data[12] : 0u, len > 13u ? r.data[13] : 0u, len > 14u ? r.data[14] : 0u, len > 15u ? r.data[15] : 0u);
	}
	__atomic_store_n(&gDdcBusy, 0u, __ATOMIC_RELEASE);
	return r.status;
}

uint32_t dmubRing(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	if (!n48dr_dmub_arg_ok(arg)) { out[0] = N48DR_BAD_ARG; return N48DR_BAD_ARG; }
	if (gLr.state != N48LR_READY) { out[0] = N48DR_NO_DEVICE; return N48DR_NO_DEVICE; }
	RoKextEnv ro;
	if (arg == N48DR_DMUB_PAGE_SCRATCH) {                           // the SCRATCH bank, registers only
		uint32_t vals[N48DR_DMUB_SCRATCH_COUNT];
		for (unsigned i = 0; i < N48DR_DMUB_SCRATCH_COUNT; i++) vals[i] = ro.rd(2u, N48DR_DMUB_SCRATCH_FIRST + i);
		out[0] = (uint64_t)N48DR_OK | ((uint64_t)N48DR_DMUB_SCRATCH_COUNT << 8);
		n48dr_pack_regs(out, 1u, vals, N48DR_DMUB_SCRATCH_COUNT);
		return N48DR_OK;
	}
	struct dcn41_dmub_state st;
	if (dcn41_dmub_probe(&gLr.d, &st) != DCN41_OK) { out[0] = N48DR_NO_DEVICE; return N48DR_NO_DEVICE; }
	amdgpu::DeviceContext *dev = static_cast<amdgpu::DeviceContext *>(gLr.d.cookie);
	const uint64_t bar0Size = dev ? (uint64_t)dev->bar0Size : 0ull;
	const bool known = st.ring_map != DCN41_DMUB_MAP_UNKNOWN && st.ring_addr != 0ull;
	const uint64_t ringOff = (known && st.ring_addr >= st.fb_base_mc) ? st.ring_addr - st.fb_base_mc : ~0ull;
	uint32_t sane = 0u;
	const uint32_t ncmd = n48dr_ring_count(st.inbox1_size, st.inbox1_wptr, &sane);
	if (arg == 0u) {
		struct n48dr_dmub_summary s;
		for (unsigned i = 0; i < sizeof(s); i++) ((uint8_t *)&s)[i] = 0;
		const uint32_t pv = n48dr::ring_page_verdict(1u, known && ringOff != ~0ull, st.inbox1_size, st.inbox1_wptr, ringOff, bar0Size);
		s.status = pv == N48DR_PAGE_RANGE ? (uint32_t)N48DR_OK : pv;
		s.verdict = st.verdict; s.ring_map = st.ring_map; s.enabled = st.enabled; s.soft_reset = st.soft_reset; s.dal_fw = st.dal_fw; s.mailbox_rdy = st.mailbox_rdy;
		s.reachable = (known && ringOff != ~0ull && n48dr_ring_in_bar0(ringOff, ncmd ? (uint64_t)ncmd * N48DR_DMUB_CMD_SIZE : (uint64_t)N48DR_DMUB_CMD_SIZE, bar0Size)) ? 1u : 0u;
		s.ring_sane = sane; s.ncmd = ncmd;
		s.cntl = st.cntl; s.cntl2 = st.cntl2; s.sec_cntl = st.sec_cntl; s.scratch0 = st.scratch0; s.scratch7 = st.scratch7; s.scratch14 = st.scratch14; s.scratch15 = st.scratch15;
		s.fault_addr = st.fault_addr; s.inbox_base = st.inbox1_base; s.inbox_size = st.inbox1_size; s.inbox_wptr = st.inbox1_wptr; s.inbox_rptr = st.inbox1_rptr;
		s.region4_off = st.region4_offset; s.region4_off_hi = st.region4_offset_high; s.ring_addr = st.ring_addr; s.fb_base_mc = st.fb_base_mc; s.ring_vram_off = ringOff; s.bar0_size = bar0Size;
		n48dr_dmub_summary_pack(&s, out);
		N48LOG("dmubring: summary status %u (%s); verdict %u map %u enabled %u reset %u dal_fw %u mailbox_rdy %u; SCRATCH0 %#010x CNTL %#010x; inbox base %#010x size %#x wptr %#x rptr %#x; "
		       "ring GPU %#llx = VRAM offset %#llx, BAR0 aperture %#llx, %u command(s), reachable %u",
		       s.status, n48dr_status_name(s.status), s.verdict, s.ring_map, s.enabled, s.soft_reset, s.dal_fw, s.mailbox_rdy, s.scratch0, s.cntl, s.inbox_base, s.inbox_size, s.inbox_wptr, s.inbox_rptr,
		       (unsigned long long)s.ring_addr, (unsigned long long)s.ring_vram_off, (unsigned long long)s.bar0_size, s.ncmd, s.reachable);
		return s.status;
	}
	// a command page: header + the first 32 payload bytes of command (page - 1), read through the BAR0 aperture ONLY
	const uint32_t page = (uint32_t)arg;
	const uint32_t pv = n48dr::ring_page_verdict(page, known && ringOff != ~0ull, st.inbox1_size, st.inbox1_wptr, ringOff, bar0Size);
	if (pv != N48DR_OK) {
		n48dr_dmub_cmd_pack(out, pv, page - 1u, 0u, ncmd, nullptr);
		return pv;
	}
	Bar0Mem mem { dev };
	uint32_t header = 0u, payload[8] = { 0 };
	n48dr::ring_read_cmd(mem, ringOff, page - 1u, &header, payload);
	n48dr_dmub_cmd_pack(out, N48DR_OK, page - 1u, header, ncmd, payload);
	const struct n48dr_dmub_hdr h = n48dr_dmub_decode(header);
	N48LOG("dmubring: command %u: header %#010x type %u (%s) sub %u (%s) payload_bytes %u ret_status %u multi %u reg_based %u; payload %08x %08x %08x %08x %08x %08x %08x %08x", page - 1u, header,
	       h.type, n48dr_dmub_type_name(h.type), h.sub_type, n48dr_dmub_subtype_name(h.type, h.sub_type), h.payload_bytes, h.ret_status, h.multi_cmd_pending, h.is_reg_based,
	       payload[0], payload[1], payload[2], payload[3], payload[4], payload[5], payload[6], payload[7]);
	return N48DR_OK;
}

// (stage M1.5) verb 94 `region4read <offset> [dwords]`. READ-ONLY. Page 0 probes the DMCUB registers (dcn41_dmub_probe: register READS), computes the REGION4 window base live
// (n48dr_region4_base) and reads the dwords with navi48_vram_read_mm; pages 1 and 2 return the stored rest with no hardware access at all. No register is written, no MM_INDEX path is written here.
uint32_t region4Read(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	if (!n48dr_r4_arg_ok(arg)) { out[0] = N48DR_BAD_ARG; return N48DR_BAD_ARG; }
	const uint32_t off = (uint32_t)(arg & 0xFFFFFFFFull), dwords = (uint32_t)((arg >> 32) & 0xFFu), page = (uint32_t)((arg >> 40) & 0xFFu);
	if (gLr.state != N48LR_READY) { out[0] = N48DR_NO_DEVICE; return N48DR_NO_DEVICE; }
	if (__atomic_exchange_n(&gR4Busy, 1u, __ATOMIC_ACQ_REL) != 0u) { n48dr_r4_fill(out, N48DR_BUSY, page, 0u, off, dwords, ~0ull, nullptr); return N48DR_BUSY; }
	uint32_t status;
	if (page != 0u) {                                              // the stored dwords of the last page-0 read of THIS (offset, dwords): no hardware access
		if (!gR4.valid || gR4.off != off || gR4.dwords != dwords) {
			status = N48DR_NO_DATA;
			n48dr_r4_fill(out, status, page, 0u, off, dwords, ~0ull, nullptr);
		} else {
			status = gR4.status;
			n48dr_r4_fill(out, status, page, gR4.seq, off, dwords, gR4.base, status == N48DR_OK ? gR4.d : nullptr);
		}
	} else {
		struct dcn41_dmub_state st;
		if (dcn41_dmub_probe(&gLr.d, &st) != DCN41_OK) {
			status = N48DR_NO_DEVICE;
			n48dr_r4_fill(out, status, 0u, 0u, off, dwords, ~0ull, nullptr);
		} else {
			amdgpu::DeviceContext *dev = static_cast<amdgpu::DeviceContext *>(gLr.d.cookie);
			const uint64_t vramSize = dev ? dev->vramSizeBytes : 0ull;
			const uint32_t enabled = (st.region4_top & DCN41_DMCUB_REGION4_TOP_ADDRESS__DMCUB_REGION4_ENABLE_MASK) != 0u ? 1u : 0u;
			R4Mem mem;
			uint64_t base = ~0ull;
			uint32_t d[N48DR_R4_MAX_DWORDS] = { 0 };
			status = n48dr::region4_read(mem, st.region4_offset, st.region4_offset_high, enabled, st.fb_base_mc, vramSize, off, dwords, &base, d);
			gR4.valid = true; gR4.status = status; gR4.seq = ++gR4Seq; gR4.off = off; gR4.dwords = dwords; gR4.base = base;
			for (unsigned i = 0; i < N48DR_R4_MAX_DWORDS; i++) gR4.d[i] = (status == N48DR_OK && i < dwords) ? d[i] : 0u;
			n48dr_r4_fill(out, status, 0u, gR4.seq, off, dwords, status == N48DR_REGION4_BAD ? (((uint64_t)st.region4_offset_high << 32) | st.region4_offset) : base, status == N48DR_OK ? gR4.d : nullptr);
			if (status == N48DR_REGION4_BAD) { out[2] = st.fb_base_mc; out[3] = vramSize; out[4] = enabled; }
			N48LOG("region4read: +%#x x%u -> status %u (%s); REGION4 OFFSET %#010x HIGH %#010x enabled %u, FB base %#llx, window base (VRAM offset) %#llx, VRAM %#llx", off, dwords, status, n48dr_status_name(status),
			       st.region4_offset, st.region4_offset_high, enabled, (unsigned long long)st.fb_base_mc, (unsigned long long)base, (unsigned long long)vramSize);
			if (status == N48DR_OK)
				for (uint32_t r = 0; r < dwords; r += 8u) {
					char row[96];
					unsigned len = 0;
					row[0] = 0;
					for (uint32_t k = 0; k < 8u && r + k < dwords && len + 10u < sizeof(row); k++) len += (unsigned)snprintf(row + len, sizeof(row) - len, " %08x", d[r + k]);
					N48LOG("region4read: %05x:%s", off + r * 4u, row);
				}
		}
	}
	__atomic_store_n(&gR4Busy, 0u, __ATOMIC_RELEASE);
	return status;
}

uint32_t dispCensus(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	if (!n48dr_census_arg_ok(arg)) { out[0] = N48DR_BAD_ARG; return N48DR_BAD_ARG; }
	if (gLr.state != N48LR_READY) { out[0] = N48DR_NO_DEVICE; return N48DR_NO_DEVICE; }
	RoKextEnv ro;
	const uint32_t st = n48dr::census_page(ro, (uint32_t)arg, out);
	if (st == N48DR_OK) {
		const uint32_t n = n48dr_census_in_page((uint32_t)arg);
		for (uint32_t i = 0; i < n; i++) {
			const uint64_t w = out[1u + i / 2u];
			const struct n48dr_reg *r = n48dr_census_reg((uint32_t)arg, i);
			N48LOG("dispcensus: %-38s abs %#07x = %#010x", r->name, dcn41_abs_rd(&gLr.d, r->off, r->base_idx), (uint32_t)((i & 1u) ? (w >> 32) : (w & 0xFFFFFFFFull)));   // The absolute BAR5 dword too (0xffffffff = unresolved)
		}
	}
	return st;
}

}  // namespace n48dcn

// =====================================================================================================================================================================================================
// (stages M2 / M3; .5 result" section 4) verbs 95 `dmubsend`, 96 `dmubmode`, 97 `dmubctx` - the FIRST code that sends to the display firmware. All behind boot-arg
// navi48-dmubcmd=1 (OFF: N48DR_CMD_OFF, nothing touched, not even a register read). Decisions: dcn/navi48_dmubcmd.h; sequences: dcn/navi48_dmubcmd_flow.h (host test tests/native_dmubcmd_test.cpp + native_dmubcmd_plant.sh).
// The writes: VRAM only through navi48_vram_write_mm (the existing locked MM_INDEX writer); ONE register, DMCUB_INBOX1_WPTR, through dcn41_allow_write (needs bind(), like ddcread). One verb at a time (gDmBusy).
// =====================================================================================================================================================================================================
bool navi48_vram_write_mm(uint64_t vramOffset, const uint32_t *src, uint32_t dwords);

namespace {
volatile uint32_t gDmBusy = 0;
n48hdmidm::State gHdmiDmState; // boot-lifetime poison, shared with legacy send entry
n48dm_mode_state gDmMode;           // the `dmubmode save` copy, this boot only
struct DmKextEnv {
	bool probe(n48dm::Probe *p) {
		struct dcn41_dmub_state st;
		if (gLr.state != N48LR_READY || dcn41_dmub_probe(&gLr.d, &st) != DCN41_OK) return false;
		amdgpu::DeviceContext *dev = static_cast<amdgpu::DeviceContext *>(gLr.d.cookie);
		p->vramSize = dev ? dev->vramSizeBytes : 0ull;
		p->r4Enabled = (st.region4_top & DCN41_DMCUB_REGION4_TOP_ADDRESS__DMCUB_REGION4_ENABLE_MASK) != 0u ? 1u : 0u;   // the same expression region4Read uses
		p->r4Lo = st.region4_offset; p->r4Hi = st.region4_offset_high; p->fbBaseMc = st.fb_base_mc;
		p->pre.enabled = st.enabled; p->pre.soft_reset = st.soft_reset;
		p->pre.ring_region4 = st.ring_map == DCN41_DMUB_MAP_REGION4 ? 1u : 0u;
		p->pre.ring_at_base = (st.ring_addr != 0ull && st.ring_addr == (((uint64_t)st.region4_offset_high << 32) | st.region4_offset)) ? 1u : 0u;   // ring byte 0 IS the REGION4 window base
		p->pre.size = st.inbox1_size; p->pre.wptr = st.inbox1_wptr; p->pre.rptr = st.inbox1_rptr;
		return true;
	}
	bool rd(uint64_t off, uint32_t *dst, uint32_t n) { return navi48_vram_read_mm(off, dst, n); }
	bool wr(uint64_t off, const uint32_t *src, uint32_t n) { return navi48_vram_write_mm(off, src, n); }
	uint32_t reg(uint32_t off) {
		const uint32_t a = dcn41_abs(&gLr.d, off, N48DM_REG_BASE_IDX);
		return a == DCN41_BAD_OFFSET ? 0xFFFFFFFFu : gLr.d.rreg(gLr.d.cookie, a);
	}
	uint32_t rptr() { return reg(N48DM_REG_INBOX1_RPTR); }
	uint32_t wptr() { return reg(N48DM_REG_INBOX1_WPTR); }
	uint32_t frames() { return reg(N48DM_REG_OTG0_FRAMECOUNT); }
	bool wrWptr(uint32_t v) {      // THE register write of these verbs, through the DCN write allowlist
		const uint32_t a = dcn41_abs(&gDcn.d, N48DM_REG_INBOX1_WPTR, N48DM_REG_BASE_IDX);
		if (a == DCN41_BAD_OFFSET || !dcn41_allow_write(&gDcn.allow, a, v, "dmubsend")) {
			N48LOG("dmubsend: REFUSED write offset %#x = %#010x (abs %#010x) by the allowlist", N48DM_REG_INBOX1_WPTR, v, a);
			return false;
		}
		amdgpu::WREG32(*gDcn.dev, a, v);
		return true;
	}
	void delay_us(uint32_t us) { dcn_udelay(nullptr, us); }
	uint64_t now_us() { return now_ns() / 1000ull; }
};
// Internal mode-worker transport. The complete lifecycle owner is NOT yet
// connected; callers must also exclude main clock/mode writers for the lease.
n48hdmiroute::State gHdmiRoute;
struct HdmiDmKextEnv : DmKextEnv {
 uint32_t token;
 explicit HdmiDmKextEnv(uint32_t t):token(t){}
 bool base_guard() {
  if(!n48dcn::hdmiLeaseReady(token) || !gDcn.dev || !gDcn.armed ||
     __atomic_load_n(&gMt.busy,__ATOMIC_ACQUIRE) ||
     __atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE) ||
     __atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE) || amdgpu::dal_busy())return false;
  const uint32_t ctl=dcn_rreg(&gDcn,N48D2_OTG2_CONTROL);
  const uint32_t hubp=dcn_rreg(&gDcn,N48D2_HUBP2_DCHUBP_CNTL);
  const uint32_t fe=dcn_rreg(&gDcn,N48D2_DIG3_FE_CNTL);
  const uint32_t map=dcn_rreg(&gDcn,N48D2_DIG3_STREAM_MAPPER);
  const uint32_t pll=dcn_rreg(&gDcn,N48D2_OTG2_PHYPLL_PIXEL_RATE_CNTL);
  return ctl!=0xffffffffu && hubp!=0xffffffffu && fe!=0xffffffffu &&
   map!=0xffffffffu && pll!=0xffffffffu &&
   !(ctl&(N48D2_OTG_MASTER_EN_MASK|N48D2_OTG_CUR_MASTER_EN_MASK)) &&
   (hubp&N48D2_HUBP_BLANK_EN_MASK) &&
   (fe&N48D2_DIG_SOURCE_SELECT_MASK)==2u &&
   (pll&N48D2_PHYPLL_SOURCE_MASK)==3u &&
   dcn_rreg(&gDcn,N48D2_OTG0_H_TOTAL)==3999u &&
   dcn_rreg(&gDcn,N48D2_OTG0_V_TOTAL)==2221u;
 }
 bool read(uint32_t reg,uint32_t&v){
  if(!base_guard())return false;
  v=dcn_rreg(&gDcn,reg);return v!=0xffffffffu;
 }
 bool guard(){
  if(!base_guard())return false;
  if(gHdmiRoute.token!=token)
   return (dcn_rreg(&gDcn,N48D2_DIG3_STREAM_MAPPER)&N48D2_MAPPER_LINK_MASK)==3u;
  // Avoid recursion: route matching uses only the invariant base guard.
  struct View {HdmiDmKextEnv&e;bool guard(){return e.base_guard();}
   bool read(uint32_t r,uint32_t&v){return e.read(r,v);}} view{*this};
  return n48hdmiroute::stable(view,gHdmiRoute,token);
 }
};
// the common entry: zero out[], the latch, a bound display layer, single flight. Returns 0 = proceed (busy flag held), else the status (out[0] already filled).
uint32_t dm_enter(uint64_t *out, unsigned outCount, bool needBound) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	if (!dm_latched_on()) { out[0] = N48DR_CMD_OFF; return N48DR_CMD_OFF; }
	if (gLr.state != N48LR_READY || (needBound && (!__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) || !gDcn.dev))) { out[0] = N48DR_NO_DEVICE; return N48DR_NO_DEVICE; }
	if (__atomic_exchange_n(&gDmBusy, 1u, __ATOMIC_ACQ_REL) != 0u) { out[0] = N48DR_BUSY; return N48DR_BUSY; }
	if (gHdmiDmState.poisoned) { __atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE); out[0]=N48DR_DMUB_NOT_READY; return N48DR_DMUB_NOT_READY; }
	// roadmap-4k160 D4: these verbs speak the pre-OS ring protocol only.
	if (n48dcn::dmubMode() != 0u) { __atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE); out[0]=N48DR_DMUB_NOT_READY; return N48DR_DMUB_NOT_READY; }
	return 0u;
}
}  // namespace

namespace n48dcn {

// No selector/exported display hook calls this API. It is the actual bounded
// MMIO/VRAM transport for the future lifecycle owner, not a complete modeset.
uint32_t hdmiFirmwareSend(uint32_t token,const uint32_t *words,unsigned count,uint64_t deadline_us) {
 using R=n48hdmiclock::Result;
 if(!words || count!=16u || !dm_latched_on() || !gHdmiLease.ready(token) || n48dcn::dmubMode()!=0u)return (uint32_t)R::Refused;   // D4: pre-OS protocol only
 n48hdmiclock::Packet packet{};
 for(unsigned i=0;i<16;++i)packet.dw[i]=words[i];
 if(!n48hdmidm::allowed(packet))return (uint32_t)R::Refused;
 if(__atomic_exchange_n(&gDmBusy,1u,__ATOMIC_ACQ_REL))return (uint32_t)R::Refused;
 HdmiDmKextEnv env(token);
 R result=R::Refused;
 if(gHdmiRoute.token==token && gHdmiRoute.phase==n48hdmiroute::Phase::Detached &&
    env.guard() && !gHdmiDmState.poisoned && hdmiLeaseMutating(token))
  result=n48hdmidm::send(env,gHdmiDmState,packet,deadline_us);
 __atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);
 return (uint32_t)result;
}

// Staged private transport for the RX4 sequence. Legacy callers keep the
// stopped-only API above. No display hook/worker calls this entry yet.
uint32_t hdmiFirmwareSendStaged(uint32_t token,const uint32_t *words,unsigned count,uint64_t deadline,bool trial144,bool trial165,uint32_t fromMode,uint32_t targetMode) {
 using R=n48hdmiclock::Result;
 if(!words||count!=16||!dm_latched_on()||n48dcn::dmubMode()!=0u)return (uint32_t)R::Refused;   // D4: pre-OS protocol only
 n48hdmiclock::Packet packet{};for(unsigned i=0;i<16;++i)packet.dw[i]=words[i];
 const bool rates=fromMode||targetMode;
 if(rates&&(trial144||trial165))return (uint32_t)R::Refused;
 const bool permit=rates?(hdmiTrialMode()==5&&n48hdmidm::allowedRates(packet,fromMode,targetMode)):
  (!(trial144&&trial165)&&(trial165?(hdmiTrialMode()==4&&n48hdmidm::allowed165(packet)):trial144?(hdmiTrialMode()==3&&n48hdmidm::allowed144(packet)):n48hdmidm::allowed(packet)));
 if(!permit||n48hdmifwstage::classify(packet)==n48hdmifwstage::Stage::Invalid)return (uint32_t)R::Refused;
 if(__atomic_exchange_n(&gDmBusy,1u,__ATOMIC_ACQ_REL))return (uint32_t)R::Refused;
 struct Env: DmKextEnv {
  uint32_t token;const n48hdmiclock::Packet&packet;
  Env(uint32_t t,const n48hdmiclock::Packet&p):token(t),packet(p){}
  bool base(){return gDcn.dev&&gDcn.armed&&hdmiLeaseReady(token)&&hdmiBuffersValidate(token);}
  bool guard(){
   struct View {Env&e;bool guard(){return e.base();}
    bool read(uint32_t r,uint32_t&v){if(!e.base())return false;v=dcn_rreg(&gDcn,r);return v!=0xffffffffu;}
   } view{*this};
   return n48hdmifwstage::check(view,packet);
  }
 } env(token,packet);
 R result=R::Refused;
 if(!gHdmiDmState.poisoned&&env.guard()&&hdmiLeaseMutating(token))
  result=n48hdmidm::send(env,gHdmiDmState,packet,deadline,trial144,trial165,fromMode,targetMode);
 __atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);
 return (uint32_t)result;
}

namespace {
struct HdmiRouteIO : HdmiDmKextEnv {
 explicit HdmiRouteIO(uint32_t t):HdmiDmKextEnv(t){}
 bool guard(){return base_guard()&&hdmiBuffersValidate(token);}
 bool stopped(){return guard()&&
  !(dcn_rreg(&gDcn,n48hdmififo::kFifo)&1u)&&
  !(dcn_rreg(&gDcn,n48hdmififo::kEnable)&1u)&&
  !(dcn_rreg(&gDcn,n48hdmififo::kClock)&0x10u);}
 bool owns(uint32_t r){for(const auto&f:n48hdmiroute::fields)if(f.reg==r)return true;return false;}
 bool read(uint32_t r,uint32_t&v){return owns(r)&&guard()&&HdmiDmKextEnv::read(r,v);}
 bool write(uint32_t r,uint32_t v){
  if(!owns(r)||!stopped()||!hdmiLeaseMutating(token)||
     !dcn41_allow_write(&gDcn.allow,r,v,"hdmi-route"))return false;
  amdgpu::WREG32(*gDcn.dev,r,v);return true;
 }
};
}
// Dormant: the owner must stop/blank OTG2 and exclude all shared writers first.
bool hdmiRouteCapture(uint32_t token){HdmiRouteIO io(token);return n48hdmiroute::capture(io,gHdmiRoute,token);}
bool hdmiRouteDetach(uint32_t token,uint64_t deadline){HdmiRouteIO io(token);return n48hdmiroute::transition(io,gHdmiRoute,token,false,deadline);}
bool hdmiRouteRestore(uint32_t token,uint64_t deadline){HdmiRouteIO io(token);return n48hdmiroute::transition(io,gHdmiRoute,token,true,deadline);}

namespace {
n48hdmififo::Image gHdmiFifoImage;
uint32_t gHdmiFifoToken=0;
struct HdmiFifoIO : HdmiDmKextEnv {
 bool captureOnly;
 HdmiFifoIO(uint32_t t,bool c):HdmiDmKextEnv(t),captureOnly(c){}
 bool guard(){
  if(!gDcn.dev||!gDcn.armed||!gHdmiLease.ready(token)||!hdmiBuffersValidate(token))return false;
  return captureOnly ? dcn_rreg(&gDcn,N48D2_OTG0_H_TOTAL)==3999u&&dcn_rreg(&gDcn,N48D2_OTG0_V_TOTAL)==2221u : HdmiDmKextEnv::guard();
 }
 bool stopped(){return !captureOnly&&HdmiDmKextEnv::guard();}
 bool read(uint32_t reg,uint32_t&value){
  if((reg!=n48hdmififo::kClock&&reg!=n48hdmififo::kEnable&&reg!=n48hdmififo::kFifo)||!guard())return false;
  value=dcn_rreg(&gDcn,reg);return value!=0xffffffffu;
 }
 bool write(uint32_t reg,uint32_t value){
  if(captureOnly||!guard()||!stopped()||
     (reg!=n48hdmififo::kClock&&reg!=n48hdmififo::kEnable&&reg!=n48hdmififo::kFifo)||
     !dcn41_allow_write(&gDcn.allow,reg,value,"hdmi-fifo")||!hdmiLeaseMutating(token))return false;
  amdgpu::WREG32(*gDcn.dev,reg,value);return true;
 }
};
}
// INTERNAL, dormant. Captured state spans stop/restart under one serialized
// token. No caller enables these before all shared writers are excluded.
bool hdmiFifoCapture(uint32_t token){
 if(gHdmiFifoToken==token&&gHdmiFifoImage.valid)return false; // never overwrite saved state
 HdmiFifoIO io(token,true);if(!io.guard())return false;
 gHdmiFifoToken=token;return n48hdmififo::capture(io,gHdmiFifoImage);
}
bool hdmiFifoStop(uint32_t token,uint64_t deadline){
 if(gHdmiFifoToken!=token||!gHdmiFifoImage.valid)return false;
 HdmiFifoIO io(token,false);return n48hdmififo::disable(io,deadline);
}
bool hdmiFifoRestart(uint32_t token,uint64_t deadline){
 if(gHdmiRoute.token!=token||gHdmiRoute.phase!=n48hdmiroute::Phase::Connected)return false;
 if(gHdmiFifoToken!=token||!gHdmiFifoImage.valid)return false;
 HdmiFifoIO io(token,false);return n48hdmififo::enable(io,gHdmiFifoImage,deadline);
}

namespace {
n48hdmipacket::Image gHdmiPacketImage;
uint32_t gHdmiPacketToken=0;
struct HdmiPacketIO : HdmiDmKextEnv {
 bool captureOnly;
 HdmiPacketIO(uint32_t t,bool c):HdmiDmKextEnv(t),captureOnly(c){}
 bool guard(){return gDcn.dev&&gDcn.armed&&gHdmiLease.ready(token)&&hdmiBuffersValidate(token);}
 bool stopped(){return !captureOnly&&HdmiDmKextEnv::guard()&&!(dcn_rreg(&gDcn,n48hdmififo::kFifo)&1u);}
 bool owns(uint32_t reg){for(const auto&f:n48hdmipacket::fields)if(f.reg==reg)return true;return false;}
 bool read(uint32_t reg,uint32_t&value){if(!owns(reg)||!guard())return false;value=dcn_rreg(&gDcn,reg);return value!=0xffffffffu;}
 bool write(uint32_t reg,uint32_t value){
  if(captureOnly||!owns(reg)||!guard()||!stopped()||!hdmiLeaseMutating(token)||!dcn41_allow_write(&gDcn.allow,reg,value,"hdmi-packet-restore"))return false;
  amdgpu::WREG32(*gDcn.dev,reg,value);return true;
 }
};
}
bool hdmiPacketCapture(uint32_t token){
 if(gHdmiPacketToken==token&&gHdmiPacketImage.valid)return false;
 HdmiPacketIO io(token,true);if(!io.guard())return false;
 gHdmiPacketToken=token;return n48hdmipacket::capture(io,gHdmiPacketImage);
}
bool hdmiPacketRestore(uint32_t token){
 if(gHdmiPacketToken!=token||!gHdmiPacketImage.valid)return false;
 HdmiPacketIO io(token,false);return n48hdmipacket::restore(io,gHdmiPacketImage);
}

namespace {
// Timing-only adapter. Saved images belong to the lifecycle owner and survive
// lease generations; capture does not assert that the image represents60Hz.
struct HdmiTimingIO : HdmiDmKextEnv {
 uint64_t start,deadline;bool captureOnly;
 HdmiTimingIO(uint32_t t,uint64_t d,bool c):HdmiDmKextEnv(t),start(now_us()),deadline(d),captureOnly(c){}
 bool guard(){
  const auto now=now_us();
  return deadline>start&&deadline-start<=200000&&now>=start&&now<deadline&&
   gDcn.dev&&gDcn.armed&&hdmiLeaseReady(token)&&hdmiBuffersValidate(token)&&
   dcn_rreg(&gDcn,N48D2_OTG0_H_TOTAL)==3999u&&dcn_rreg(&gDcn,N48D2_OTG0_V_TOTAL)==2221u;
 }
 bool secondary_stopped(){return !captureOnly&&guard()&&HdmiDmKextEnv::guard();}
 bool owns(uint32_t r){for(const auto&f:n48hdmiregs::kFields)if(f.reg==r)return true;return false;}
 bool read(uint32_t r,uint32_t&v){
  if(!owns(r)||!guard())return false;
  v=dcn_rreg(&gDcn,r);return v!=0xffffffffu&&guard();
 }
 bool write(uint32_t r,uint32_t v){
  if(captureOnly||!owns(r)||!secondary_stopped()||!hdmiLeaseMutating(token)||
     !dcn41_allow_write(&gDcn.allow,r,v,"hdmi-timing"))return false;
  amdgpu::WREG32(*gDcn.dev,r,v);return guard();
 }
};
}
bool hdmiTimingCapture(uint32_t token,n48hdmiregs::Image *image,uint64_t deadline){
 if(!image)return false;
 HdmiTimingIO io(token,deadline,true);return n48hdmiregs::snapshot(io,*image);
}
bool hdmiTimingRestore(uint32_t token,const n48hdmiregs::Image *image,uint64_t deadline){
 if(!image)return false;
 HdmiTimingIO io(token,deadline,false);return n48hdmiregs::restore(io,*image);
}
bool hdmiTimingApply(uint32_t token,uint32_t mode,uint64_t deadline){
 // No standalone programming experiment: whole PHY sequence still unqualified.
 if(!n48hdmiclock::k165ProtocolQualified)return false;
 const auto*p=n48modeplans::find(mode);if(!p)return false;
 HdmiTimingIO io(token,deadline,false);return n48hdmiregs::apply(io,*p);
}

// Read-only measured verification for the future worker backend. Requires its
// already-drained lease; never obtains ownership or clears sticky status itself.
// No live caller yet. Deadline and context lifetime belong to the worker owner.
uint32_t hdmiMeasure(uint32_t token,uint32_t clock,uint32_t ht,uint32_t vt,
                     uint64_t deadline,const uint32_t *abort) {
 struct Reader {
  uint32_t token;const uint32_t *abort;
  bool guard(){return gDcn.dev && __atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE) && gHdmiLease.ready(token);}
  bool aborted(){return !abort || __atomic_load_n(abort,__ATOMIC_ACQUIRE)!=0;}
  uint64_t now_us(){return now_ns()/1000ull;}
  bool read(uint32_t reg,uint32_t &value){if(!guard())return false;value=dcn_rreg(&gDcn,reg);return value!=0xffffffffu;}
  void sleep_ms(unsigned ms){IOSleep(ms);}
 } reader{token,abort};
 const auto result=n48hdmimeasure::collect(reader,clock,ht,vt,deadline);
 if(result!=n48hdmimeasure::Result::Verified && reader.guard()) {
  // Failure-only diagnostic reads. Never acknowledge/clear sticky status.
  N48LOG("HDMI measure refused: result %u clock %u totals %u/%u main %u/%u secondary %u/%u",
   (unsigned)result,clock,ht,vt,dcn_rreg(&gDcn,0x4fea),dcn_rreg(&gDcn,0x4fef),dcn_rreg(&gDcn,0x50ea),dcn_rreg(&gDcn,0x50ef));
  N48LOG("HDMI measure health: ODM0 %#x ODM2 %#x HUBP0 %#x HUBP2 %#x VM %#x",
   dcn_rreg(&gDcn,0x4f8a),dcn_rreg(&gDcn,0x4faa),dcn_rreg(&gDcn,0x3ab4),dcn_rreg(&gDcn,0x3c6c),dcn_rreg(&gDcn,0x3a8c));
 }
 return static_cast<uint32_t>(result);
}

#include "navi48_hdmi_trial144.inc"
#include "navi48_dp_pair_rate.inc"   // A3
// Option 4, stage 2: the 4K engine's own view (navi48_engine_view_pure.h). OFF (the identity) until a later stage turns it on for a boot
// with the 4K as the second display; DpTransport::readAbs / writeAbs pass every engine access through it.
n48view::View gDpView{};
// Option 4, stage 4b: the engine serves the SECOND display (navi48_dp2_engine_rows_pure.h). Only with NVRAM / boot-arg navi48-4k2=1 AND the
// engine view on with the firmware's commands on the view's connector (a later stage sets both up). Then the want tick reads macOS's
// selection of the second display (recorded by the nub's set_mode, gDp2EngSel) instead of RDNA4FB's, and the "foreign main" gate of
// the engine does not apply (the main display is not the engine's).
static uint32_t gDp2EngRoute=0;   // stage 5: set once by the native boot (dp2EngineViewBoot) when its layout decision says On
static uint32_t gDp2EngMaxHz=0;   // the 4K's own top rate (n48e2r::max_hz of its EDID), set by the native boot before the view
void dp2EngineSetMaxHz(uint32_t hz){__atomic_store_n(&gDp2EngMaxHz,hz,__ATOMIC_RELEASE);}
static bool dp2EngineRoute(){return __atomic_load_n(&gDp2EngRoute,__ATOMIC_ACQUIRE)!=0u;}
bool dp2EngineTarget(){return dp2EngineRoute()&&gDpView.on&&!amdgpu::gPortSwap.on&&dcn41_dmub_port()==gDpView.port;}
static n48e2r::Selection gDp2EngSel;
static bool gDp2EngLock=false;   // a leaf spin lock over gDp2EngSel (held for a copy)
static n48e2r::Selection dp2EngSelGet(){
 while(__atomic_test_and_set(&gDp2EngLock,__ATOMIC_ACQUIRE)){}
 const n48e2r::Selection s=gDp2EngSel;__atomic_clear(&gDp2EngLock,__ATOMIC_RELEASE);return s;
}
static bool dp2EngSelect(uint32_t id,uint32_t base60Id){
 while(__atomic_test_and_set(&gDp2EngLock,__ATOMIC_ACQUIRE)){}
 const bool ok=n48e2r::select(gDp2EngSel,id,base60Id,::now_ns());__atomic_clear(&gDp2EngLock,__ATOMIC_RELEASE);return ok;
}
#include "navi48_dp_prod_shim.inc"   // option 4 (4c): the engine's producer / scan / owner boundaries (main = forwarded unchanged)
#include "navi48_dp_transport.inc"
#include "navi48_dp_fb_owner.inc"
#include "navi48_dp_cursor_runtime.inc"
#include "navi48_dp_commit.inc"
#include "navi48_dp_clock_connection.inc"
#include "navi48_dp_return_hardware.inc"
#include "navi48_dp_linktest.inc"
#include "navi48_dp_hdr.inc"   // HDR stage 2
#include "navi48_dp160_trial.inc"
#include "navi48_dp_want_runtime.inc"   // A1b
// Stage 5: the 4K engine owns the second link (n48e2r::link_owned): its own operations and its hot-plug watcher stand back.
static bool dp2EngineOwnsLink(){return n48e2r::link_owned(dp2EngineTarget(),dpWantLink());}
// (HDR stage 3) RDNA4FB's switch for the 10-bit desktop (Navi48DpHdr.h Flag10Bit). Asked when IOPresentment gathers the DP's
// pipeline capabilities (DisplayPipeGuard 0x711): with it ARGB2101010 is listed next to ARGB8888 and CoreDisplay may pick 'l10r'.
bool hdrDeepAdvertise() { n48dphdr::State s{}; return !__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE) && dpHdrQuery(&s) && (s.flags & n48dphdr::Flag10Bit) != 0u; }   // Not after the latch-off

// (F4) the dispatcher asks this BEFORE bind(): with navi48-dmubcmd absent (the default) verb 95 must not even bind the display layer (bind() allocates a lock, reads registers and arms gDcn).
bool dmubCmdLatchedOn() { return dm_latched_on(); }

uint32_t dmubSend(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { for (unsigned i=0;i<13u;++i) out[i]=0; out[0]=N48DR_BUSY; return N48DR_BUSY; }

	const uint32_t early = dm_enter(out, outCount, true);
	if (early != 0u) return early;
	uint32_t h = 0, d1 = 0, d2 = 0, replaySrc = N48DM_NO_REPLAY;
	n48dm_send_out o;
	DmKextEnv env;
	pstateWatch("dmub-pre", arg);        // roadmap-4k160 E5 (read-only)
	if (n48dm_is_replay_arg(arg)) {       // (F8) `dmubsend replay <slot_off>`
		if (disp2Held() || disp2HeldInst(N48D2_INST_MONA)) {                // A HELD monitor B plane (0.0.655: or a HELD monitor A plane): a replay could resend a teardown slot sent earlier in the boot
			for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
			o.status = N48DR_HELD_REFUSED; o.base = ~0ull;
		} else if (n48dm_replay_unarg(arg, &replaySrc) != 0u) {
			for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
			o.status = N48DR_REPLAY_REFUSED; o.base = ~0ull;
		} else o = n48dm::send(env, 0u, 0u, 0u, replaySrc);
	} else if (n48dm_is_tpl_arg(arg)) {   // (M4c) `dmubsend pclk|phyc ...` - a mainline VBIOS template NAMED BY ID (never raw dwords from userland)
		uint32_t tplId = N48DM_TPL_NONE;
		if (n48dm_tpl_unarg(arg, &tplId) != 0u) {
			for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
			o.status = N48DR_PAYLOAD_REFUSED; o.base = ~0ull;
		} else if (n48dm_tpl_held_refuses(tplId) && disp2Held()) {      // EVERY monitor B template (ids 8..15) is REFUSED while the plane is HELD
			for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
			o.status = N48DR_HELD_REFUSED; o.base = ~0ull;
		} else if (n48dm_tpl_mona_held_refuses(tplId) && disp2HeldInst(N48D2_INST_MONA)) {      // EVERY monitor A template (ids 3..7: otg1 / phyc / digc - the teardowns pclk-otg1-off and phyc-disable above all) is REFUSED while the MONA's plane is HELD
			for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
			o.status = N48DR_HELD_REFUSED; o.base = ~0ull;
		} else o = n48dm::send(env, 0u, 0u, 0u, N48DM_NO_REPLAY, tplId);
		if (n48dm_tpl_get(tplId)) N48LOG("dmubsend template %s: slot %08x %08x %08x %08x %08x (11 zero dwords)", n48dm_tpl_get(tplId)->name, n48dm_tpl_get(tplId)->dw[0], n48dm_tpl_get(tplId)->dw[1], n48dm_tpl_get(tplId)->dw[2], n48dm_tpl_get(tplId)->dw[3], n48dm_tpl_get(tplId)->dw[4]);
	} else {
		n48dm_send_unarg(arg, &h, &d1, &d2);
		if (n48dm_slot_held_refuses(h, d1, d2) && disp2Held()) {        // A raw slot aimed at the monitor B's context 0x7800 (detect / setmode / enable / disable): REFUSED while the plane is HELD
			for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
			o.status = N48DR_HELD_REFUSED; o.base = ~0ull;
		} else if (n48dm_slot_mona_held_refuses(h, d1, d2) && disp2HeldInst(N48D2_INST_MONA)) {        // ... and one aimed at the monitor A's context 0x7000 (DFP3, HDMI SINK-B) while the MONA's plane is HELD
			for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
			o.status = N48DR_HELD_REFUSED; o.base = ~0ull;
		} else o = n48dm::send(env, h, d1, d2);
	}
	n48dm_send_pack(out, &o);
	pstateWatch("dmub-post", arg);       // roadmap-4k160 E5 (read-only)
	N48LOG("dmubsend%s: header %#010x d1 %#x d2 %#x -> status %u (%s); sent %u; WPTR %#x -> %#x, RPTR %#x -> %#x after %u polls (%u us); OTG0 frames %u -> %u; VBIOS vars %u; window base %#llx; replay source %#x",
	       replaySrc != N48DM_NO_REPLAY ? " replay" : "", o.hdr, o.d1, o.d2, o.status, n48dr_status_name(o.status), o.sent, o.old_wptr, o.new_wptr, o.rptr_start, o.rptr_end, o.polls, o.elapsed_us, o.frames0, o.frames1, o.vars, (unsigned long long)o.base, replaySrc);
	__atomic_store_n(&gDmBusy, 0u, __ATOMIC_RELEASE);
	return o.status;
}

uint32_t dmubMode(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { for (unsigned i=0;i<13u;++i) out[i]=0; out[0]=N48DR_BUSY; return N48DR_BUSY; }

	const uint32_t early = dm_enter(out, outCount, false);
	if (early != 0u) return early;
	DmKextEnv env;
	const n48dm::ModeResult r = n48dm::mode(env, arg, gDmMode);
	out[0] = (uint64_t)(r.status & 0xFFu) | ((arg & 0xFFFu) << 8) | ((uint64_t)(r.saved & 1u) << 24) | ((uint64_t)(r.dirty & 1u) << 25);
	out[1] = r.base;
	n48dm_dwords_pack(out, 2u, r.block, N48DM_MODE_DWORDS);
	n48dm_dwords_pack(out, 6u, r.before, N48DM_MODE_DWORDS);
	N48LOG("dmubmode: op %#llx -> status %u (%s); saved %u dirty %u; window base %#llx; block %08x %08x %08x %08x %08x %08x %08x %08x", (unsigned long long)arg, r.status, n48dr_status_name(r.status), r.saved, r.dirty,
	       (unsigned long long)r.base, r.block[0], r.block[1], r.block[2], r.block[3], r.block[4], r.block[5], r.block[6], r.block[7]);
	__atomic_store_n(&gDmBusy, 0u, __ATOMIC_RELEASE);
	return r.status;
}

uint32_t dmubCtx(uint64_t arg, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u) return N48DR_BAD_ARG;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { for (unsigned i=0;i<13u;++i) out[i]=0; out[0]=N48DR_BUSY; return N48DR_BUSY; }

	const uint32_t early = dm_enter(out, outCount, false);
	if (early != 0u) return early;
	DmKextEnv env;
	const n48dm::CtxResult r = n48dm::ctx(env, arg);
	out[0] = r.status & 0xFFu;
	out[1] = r.base;
	out[2] = (uint64_t)r.ctx | ((uint64_t)r.value << 32);
	out[3] = (uint64_t)r.before | ((uint64_t)r.after << 32);
	N48LOG("dmubctx: ctx %#x status dword (+0x1a0) <- %#010x -> status %u (%s); before %#010x, read back %#010x; window base %#llx", r.ctx, r.value, r.status, n48dr_status_name(r.status), r.before, r.after, (unsigned long long)r.base);
	__atomic_store_n(&gDmBusy, 0u, __ATOMIC_RELEASE);
	return r.status;
}

}  // namespace n48dcn

// =====================================================================================================================================================================================================
// (multi-monitor stage M4d) verb 98 `disp2 timing|connect|off|status` - OTG1 -> ODM1 -> OPP1 (DPG1 pattern) -> DIG2 -> the
// DMUB-enabled PHY C. Behind boot-arg navi48-disp2=1 (OFF: N48D2_OFF, nothing touched, not even a register read). Decisions, step lists and the instance guard: dcn/navi48_disp2.h; the sequence: dcn/navi48_disp2_flow.h
// (host test tests/native_disp2_test.cpp + native_disp2_plant.sh). Every write: the instance guard (n48d2_guard_write, address AND value) and then the DCN write allowlist, then ONE WREG32. One call at a time (gD2Busy).
// =====================================================================================================================================================================================================
namespace {
volatile uint32_t gD2Busy = 0;
uint32_t gD2Dpx[2][N48D2_DPX_BUF];          // The DP-plane reads before / after the op (single flight under gD2Busy); 0.0.635: 16 dwords (15 watch rows + the HUBP0 primary HIGH)
n48d2_plane gD2Pl[2];                       // (M4c) the plane's state across ops (single flight under gD2Busy, except the glue's stage resets after it released gD2Busy); 0.0.655: PER INSTANCE - [0] the monitor A's (instance 1), [1] the monitor B's (instance 2): d2i()
// roadmap-4k160 871 (S3c step 1): THE geometry of instance 1 (pipe 1: the second DisplayPort display, or the monitor A over HDMI) and the run-time copy of its scanout descriptor.
// Both are constant-initialised to the 1920x1080@60 values the tables carried; d1GeomSet is the ONE writer. Every list, guard verdict, buffer size and scanout check of instance 1 reads these.
n48d1_geom gD1Geom = N48D1_GEOM_1080P60_INIT;
n48scanx::XDesc gSXDescA = n48scanx::kDescMonA;
static inline const n48scanx::XDesc *sx_desc(uint32_t inst) { return inst == 1u ? &gSXDescA : n48scanx::desc_of(inst); }
n48scanx::ScanX gSX[3];                   // 0.0.661 (M6 Stage 1b) + 0.0.662 (Stage 2): the HDMI displays' scanout state, INDEXED BY INSTANCE NUMBER ([1] the monitor A's HUBP1 / OTG1, [2] the monitor B's HUBP2 / OTG2, [0] never used: the DP is instance-0 code); everything in it is inert unless the latches are ON and a native N48N client Acquires; the lock of [i] is gSXLock[i] (dcn/navi48_scanx_flow.h). Never hold two of them.
IOLock *volatile gSXLock[3] = { nullptr, nullptr, nullptr };
uint32_t gD2Gate[N48D2_GATES];              // The op's final gate reads
uint32_t gD2Rec[2][N48D2_REC_N];            // The record page (op 8's recorded reads, the timed-out WAITs' register + last value); single flight under gD2Busy; 0.0.655: one per instance
uint32_t gD2W2[2][N48D2_W2_BUF];            // The monitor B watch of an MONA op (before / after); single flight under gD2Busy
uint64_t gD2Off[2][2];                      // The VRAM (BAR0) byte offsets of A and B; 0.0.655: per instance
static inline uint32_t d2i(uint32_t inst) { return inst == N48D2_INST_MONA ? 0u : 1u; }      // The index of an instance's plane state / record page / offsets
n48d2_step gD2Steps[2][N48D2_MAX_STEPS];    // the op's list and the rollback's: file-scope, single flight under gD2Busy (never on the kernel stack)
const char *d2_note_name(uint32_t w) { return w == n48d2::N48D2_N_WRITE ? "wrote" : w == n48d2::N48D2_N_REFUSED ? "REFUSED" : w == n48d2::N48D2_N_WAIT_OK ? "wait ok" : w == n48d2::N48D2_N_WAIT_TIMEOUT ? "WAIT TIMED OUT" : w == n48d2::N48D2_N_REC ? "recorded (no gate)" : "delay (no symclk)"; }
struct D2KextEnv {
	uint32_t inst { N48D2_INST_MONA };       // Which instance this call is for (its OWN guard judges every write)
	bool dpLink { false };                   // The second DisplayPort link's ops: the 4K's own primary-address flips are not judged (the overlap rule stays)
	const n48d1_geom *geom1() { return &gD1Geom; }      // 871: instance 1's geometry, for the flow's lists and guards (n48d2::geom_of)
	uint32_t rd(uint32_t abs) { return (abs >= gDcn.d.mmio_dwords) ? 0xFFFFFFFFu : gDcn.d.rreg(gDcn.d.cookie, abs); }
	bool wr(uint32_t abs, uint32_t v) {      // THE register write of this verb: the instance guard again, then the DCN write allowlist
		const char *why = nullptr;
		const uint32_t g = n48d2_guard_write_g(geom1(), inst, abs, v, &why);
		if (g != N48D2_G_OK) {
			N48LOG("disp2 (instance %u): instance guard REFUSED write %#010x = %#010x (%s%s)", inst, abs, v, g == N48D2_G_FORBIDDEN ? "forbidden: " : g == N48D2_G_OTHER ? "the other instance: " : g == N48D2_G_VALUE ? "a value this verb never writes there" : "not one of the verb's registers", why ? why : "");
			return false;
		}
		if (!dcn41_allow_write(&gDcn.allow, abs, v, "disp2")) {
			N48LOG("disp2: the DCN allowlist REFUSED write %#010x = %#010x", abs, v);
			return false;
		}
		amdgpu::WREG32(*gDcn.dev, abs, v);
		return true;
	}
	void delay_us(uint32_t us) { dcn_udelay(nullptr, us); }
	void sleep_ms(uint32_t ms) { /*nolock*/ IOSleep(ms); }   // no lock is held anywhere in disp2 (single flight is the atomic gD2Busy)
	void note(uint32_t i, const n48d2_step &s, uint32_t old, uint32_t v, uint32_t what) {
		if (s.kind == N48D2_K_SET || s.kind == N48D2_K_UPD || s.kind == N48D2_K_COPY0)
			N48LOG("disp2 step %u: %s %s %#06x %#010x -> %#010x (mask %#010x) %s", i, d2_note_name(what), s.reg, s.abs, old, v, s.mask, s.fn);
		else
			N48LOG("disp2 step %u: %s %s %#06x (mask %#010x want %#010x) read %#010x after %u polls %s", i, d2_note_name(what), s.reg, s.abs, s.mask, s.val, old, v, s.fn);
	}
	n48d2_step *buf(unsigned k) { return gD2Steps[k & 1u]; }
	uint32_t *dpx_buf(unsigned k) { return gD2Dpx[k & 1u]; }
	// ---- 0.0.635 (M4c / M4d): the plane ops
	n48d2_plane *pl_of(uint32_t i) { return &gD2Pl[d2i(i)]; }      // The plane state of an INSTANCE
	uint32_t *w2_buf(unsigned k) { return gD2W2[k & 1u]; }      // The monitor B watch's two buffers
	bool pin() { return amdgpu::n1c_d2_pin(inst, gD2Pl[d2i(inst)].mc); }      // (M5, op 14) the allocator pins exactly the pair the plane reports (the helper takes the native client lock itself; no display lock is held here: gD2Busy is an atomic flag); 0.0.655: of THIS instance
	uint32_t *gate_buf() { return gD2Gate; }
	uint32_t *rec_buf() { return gD2Rec[d2i(inst)]; }
	// Both as before 856 (856 answered `no window` for the second DisplayPort link and so refused its own buffers in plane_admit);
	// the link's exemption from the 4K's primary-address rule is n48d2::dp_link() in dpx_diff.
	bool window(uint64_t *lo, uint64_t *hi) { *lo = gDcn.d.scanout_lo; *hi = gDcn.d.scanout_hi; return gDcn.d.scanout_hi != 0u; }
	bool desktop_acquired() { return __atomic_load_n(&gScan.active, __ATOMIC_ACQUIRE) != 0u; }
	bool vfill(unsigned k, uint32_t byteOff, uint32_t pattern, uint32_t bytes) {      // bounds-checked HERE (bar0_memset_vram silently returns on an out-of-range request)
		const uint64_t off = k > 1u ? 0u : gD2Off[d2i(inst)][k];
		if (k > 1u || off == 0u || !gDcn.dev || (uint64_t)byteOff + bytes > n48d2_surf_g(&gD1Geom, inst)->buf_bytes || off + byteOff + bytes > gDcn.dev->bar0Size) return false;
		amdgpu::bar0_memset_vram(*gDcn.dev, off + byteOff, pattern, bytes);
		return true;
	}
	void vflush() { amdgpu::amdgpu_hdp_flush(*gDcn.dev); }
	// Boot-arg navi48-d2bars=1 keeps the colour bars in the buffers (the picture that shows link, DSC and ODM are right while a plane is stuck on A).
	bool keep_bars() { static int k = -1; if (k < 0) { uint32_t v = 0; k = PE_parse_boot_argn("navi48-d2bars", &v, sizeof(v)) && v == 1u ? 1 : 0; } return k == 1; }
	bool vread(unsigned k, uint32_t byteOff, uint32_t *dw) { return k <= 1u && gD2Off[d2i(inst)][k] != 0u && navi48_vram_read_mm(gD2Off[d2i(inst)][k] + byteOff, dw, 1u); }
};
}  // namespace

namespace n48dcn {
void scanS3Hold(bool on) {
	if (on) {
		__atomic_store_n(&gScanS3Hold, 1u, __ATOMIC_RELEASE);
		if (IOLock *l = scan_lock()) { IOLockLock(l); IOLockUnlock(l); }      // a poll in flight has left
		for (unsigned i = 1; i <= 2u; i++) if (gSXLock[i]) { IOLockLock(gSXLock[i]); IOLockUnlock(gSXLock[i]); }
	} else {
		const uint64_t now = ::now_ns();
		if (IOLock *l = scan_lock()) { IOLockLock(l); gScan.lastActivityNs = now; IOLockUnlock(l); }
		for (unsigned i = 1; i <= 2u; i++) if (gSXLock[i]) { IOLockLock(gSXLock[i]); gSX[i].lastActivityNs = now; IOLockUnlock(gSXLock[i]); }
		__atomic_store_n(&gScanS3Hold, 0u, __ATOMIC_RELEASE);
	}
	N48LOG("s3resume: scan watchdogs %s", on ? "HELD" : "released (activity clocks stamped)");
}

// =====================================================================================================================================================================================================
// (multi-monitor stage M5; : Navi48Framebuffer for the monitor B") what `fbpublish 2` (Navi48DisplayNub.cpp) needs from the display layer.
// disp2Held: the HELD plane (stage HELD, or the pair pinned): ONE atomic load of each word; no lock, no register. fbView: the software facts (no register read). fbLive: the plane's live gates (READS ONLY), re-judged by
// n48d2_hold_verdict. fbEdid: the monitor B's EDID blocks 0 and 1 over DDC line 3 through the SAME engine sequence as `accel ddcread` (n48dr::ddc_read: arbitration verdict first, bounded poll, always released; its only register
// writes are the DC_I2C engine's, through the DCN allowlist, exactly as ddcread). None of them writes a plane or pipe register.
// =====================================================================================================================================================================================================
// (S3 resume) while the second display is lit again after a system sleep, the HELD monitor-A plane lets the boot's own ops
// through (timing, the link's firmware templates, plane on its SAME pinned pair, show); s3SecondRelight sets it around them only.
volatile uint32_t gD2S3Relight = 0;
bool disp2HeldInst(uint32_t inst) {      // HELD is per instance
	if (inst == N48D2_INST_MONA && __atomic_load_n(&gD2S3Relight, __ATOMIC_ACQUIRE)) return false;
	return __atomic_load_n(&gD2Pl[d2i(inst)].stage, __ATOMIC_ACQUIRE) == N48D2_PL_HELD || amdgpu::n1c_d2_pinned(inst);
}
bool disp2Held() {      // the MONB's (the M5 framebuffer and the monitor B's DMUB templates): unchanged
	return disp2HeldInst(N48D2_INST_MONB);
}
void fbView(n48dcn::FbView *v, uint32_t inst) {      // Of an INSTANCE (2 = the monitor B: exactly the 0.0.657 values; 1 = the monitor A)
	const uint32_t pi = d2i(inst);
	v->held = __atomic_load_n(&gD2Pl[pi].stage, __ATOMIC_ACQUIRE) == N48D2_PL_HELD;
	v->pinned = amdgpu::n1c_d2_pinned(inst);
	v->devOk = gDcn.dev != nullptr && __atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) != 0u;
	v->mc[0] = gD2Pl[pi].mc[0]; v->mc[1] = gD2Pl[pi].mc[1]; v->offA = gD2Off[pi][0];
	v->bar0Phys = gDcn.dev ? gDcn.dev->bar0Phys : 0u; v->bar0Size = gDcn.dev ? gDcn.dev->bar0Size : 0u;
	v->cur = gD2Pl[pi].cur;
	v->bufBytes = n48d2_surf_g(&gD1Geom, inst)->buf_bytes;
}
uint32_t fbLive(uint32_t inst, uint32_t *holdBad, uint32_t *gates) {
	if (!holdBad || !gates) return N48D2_BAD_ARG;
	*holdBad = 0xFFFFFFFFu;
	for (unsigned i=0; i<N48D2_GATES; ++i) gates[i]=0;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) return N48D2_BUSY;

	*holdBad = 0xFFFFFFFFu;
	if (inst != N48D2_INST_MONB && inst != N48D2_INST_MONA) return N48D2_BAD_ARG;      // The two instances only (the caller maps the verb's argument through n48fb::inst_of_arg)
	if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return N48D2_NO_DEVICE;
	if (__atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) != 0u) return N48D2_BUSY;
	D2KextEnv env;
	env.inst = inst;
	n48d2_out o;
	for (unsigned i = 0; i < sizeof(o); i++) ((uint8_t *)&o)[i] = 0;
	uint32_t *const g = gD2Gate;
	n48d2_plane *const pl = &gD2Pl[d2i(inst)];
	n48d2::plane_gates(env, inst, pl, g, o);                   // READS ONLY
	*holdBad = n48scanx::hold_verdict_gpu(n48d2_hold_verdict(g, pl->cur, pl->mc[0]), scanXGpuHeld(inst));      // (M6 Stage 1b) while instance 2 is acquired the plane is GPU-held: EARLIEST != A is not a latch failure; 0.0.662: the same for instance 1 (scanXGpuHeld answers 0 for any other instance and for a latch OFF)
	for (uint32_t i = 0; i < N48D2_GATES; i++) gates[i] = g[i];
	__atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE);
	return N48D2_OK;
}
uint32_t fbEdid(uint32_t ddcLine, uint8_t out[256]) {
// HDMI40-BEGIN
	if (hdmiEdidOn() && ddcLine == 3u) return hdmiEdidSnapshot(out);
// HDMI40-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { for(unsigned i=0;i<256u;++i) out[i]=0; return N48DR_BUSY; }

	for (unsigned i = 0; i < 256u; i++) out[i] = 0u;
	if (ddcLine != N48_DISP_DDC_LINE && ddcLine != N48_DISPA_DDC_LINE) return N48DR_NO_DEVICE;      // The monitor B's line 3 or the monitor A's line 2 (the table, Navi48DisplayOps.h)
	if (!__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) || !gDcn.dev) return N48DR_NO_DEVICE;
	if (__atomic_exchange_n(&gDdcBusy, 1u, __ATOMIC_ACQ_REL) != 0u) return N48DR_BUSY;
	uint32_t status = N48DR_OK;
	DdcKextEnv env;
	for (uint32_t block = 0; block < N48_DISP_EDID_BLOCKS && status == N48DR_OK; block++) {
		const n48dr::DdcResult r = n48dr::ddc_read(env, ddcLine, block);
		status = r.status;
		N48LOG("fbpublish: DDC line %u block %u -> status %u (%s); released %u", ddcLine, block, r.status, n48dr_status_name(r.status), r.released ? 1u : 0u);
		if (r.status == N48DR_OK) for (unsigned i = 0; i < N48DR_EDID_BLOCK; i++) out[block * N48DR_EDID_BLOCK + i] = r.data[i];
	}
	++gDdcSeq;
	__atomic_store_n(&gDdcBusy, 0u, __ATOMIC_RELEASE);
	return status;
}

// The dispatcher asks this BEFORE bind(): with navi48-disp2 absent (the default) verb 98 must not even bind the display layer.
bool disp2LatchedOn() { return d2_latched_on(); }

static uint32_t disp2Body(uint64_t arg, uint64_t *out, unsigned outCount, amdgpu::BringupContext *ctx, bool dpLink);
uint32_t disp2(uint64_t arg, uint64_t *out, unsigned outCount, amdgpu::BringupContext *ctx) {
	if (!out || outCount < 13u) return N48D2_BAD_ARG;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { for(unsigned i=0;i<13u;++i) out[i]=0; out[0]=N48D2_BUSY; return N48D2_BUSY; }
	return disp2Body(arg, out, outCount, ctx, false);
}
// Verb 98's body. dpLink = called for the second DisplayPort link (navi48_dp2.inc) WITHOUT the HDMI lease admission (after the first high-rate
// transition the DisplayPort owner keeps that lease for the whole boot); that caller holds the transitions' single-flight flag instead.
static uint32_t disp2Body(uint64_t arg, uint64_t *out, unsigned outCount, amdgpu::BringupContext *ctx, bool dpLink) {

	if (!out || outCount < 13u) return N48D2_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	if (!d2_latched_on()) { out[0] = N48D2_OFF; return N48D2_OFF; }                                 // OFF: nothing touched, not even a read
	if (!n48d2_arg_ok(arg)) { out[0] = N48D2_BAD_ARG; return N48D2_BAD_ARG; }
	if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) { out[0] = N48D2_NO_DEVICE; return N48D2_NO_DEVICE; }
	if (gDcn.seg[1] != N48D2_SEG1 || gDcn.seg[2] != N48D2_SEG2 || gDcn.seg[3] != N48D2_SEG3) { out[0] = N48D2_BASES; return N48D2_BASES; }   // BASE_IDX 3 too (the DP-plane reads MPC_OUT0 / MPCC0 are absolute 0x9000 + offset)
	pstateWatch("disp2-pre", arg);                                       // roadmap-4k160 E5 (read-only)
	struct PswPost { uint64_t a; ~PswPost() { pstateWatch("disp2-post", a); } } pswPost{arg};
	const uint32_t op = n48d2_arg_op(arg), inst = n48d2_arg_inst(arg);   // Bits 8..15 name the instance (0 / 1 = the monitor A as before, 2 = the monitor B); n48d2_arg_ok already refused anything else (0.0.655: ops 8..13 for either instance, op 14 for the monitor B alone)
	const uint32_t pi = d2i(inst);       // The instance's plane state / record page / buffer offsets
	// (M4c) the plane's two buffers are ALLOCATED BEFORE gD2Busy (lock order: the native client lock, which the helper takes, then the display lock) and FREED only after gD2Busy is released again. Nothing is written yet.
	// A HELD plane (disp2 fbhold 2 ran: stage HELD, the pair pinned) refuses every op that could move, free or re-time it (n48d2_held_refuses; the monitor A's ops, the read-only status pages, crc and planerec are not affected) - BEFORE
	// anything is allocated, read or written: op 8 must not even reach the allocator.
	if (n48d2_held_refuses(op, inst) && disp2HeldInst(inst)) {      // Per instance - the monitor B's HELD plane never refuses the monitor A's ops and the reverse
		out[0] = N48D2_HELD;
		N48LOG("disp2 %s (instance %u): REFUSED, the plane is HELD for this boot (disp2 fbhold): %s", n48d2_op_name(op), inst, n48d2_status_name(N48D2_HELD));
		return N48D2_HELD;
	}
	uint64_t pmc[2] = { 0u, 0u }, poff[2] = { 0u, 0u };
	bool allocated = false, freeNow = false;
	// After a system sleep the monitor-A plane goes onto the pair it already holds (pinned for the boot): no allocation
	const uint32_t s3Stage = __atomic_load_n(&gD2Pl[pi].stage, __ATOMIC_ACQUIRE);
	const bool s3Reuse = op == N48D2_OP_PLANE && inst == N48D2_INST_MONA && __atomic_load_n(&gD2S3Relight, __ATOMIC_ACQUIRE) &&
	                     (s3Stage == N48D2_PL_HELD || s3Stage == N48D2_PL_NONE) && gD2Pl[pi].mc[0] != 0u && gD2Pl[pi].mc[1] != 0u;
	if (op == N48D2_OP_PLANE && !s3Reuse) {
		if (ctx == nullptr || amdgpu::n1c_d2_alloc(*ctx, inst, n48d2_surf_g(&gD1Geom, inst)->buf_bytes, pmc, poff) != kIOReturnSuccess) { out[0] = N48D2_NO_BUFFER; return N48D2_NO_BUFFER; }
		allocated = true;
	}
	if (__atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) != 0u) { if (allocated) amdgpu::n1c_d2_free(inst); out[0] = N48D2_BUSY; return N48D2_BUSY; }
	if (s3Reuse) { gD2Pl[pi].stage = N48D2_PL_ALLOC; gD2Pl[pi].cur = 0u; gD2Pl[pi].odm_sticky = 0u; gD2Pl[pi].dp_bytes = 0u;
		N48LOG("disp2 plane (instance %u): S3 resume: the held pair A %#llx B %#llx is used again (no allocation)", inst, (unsigned long long)gD2Pl[pi].mc[0], (unsigned long long)gD2Pl[pi].mc[1]); }
	if (allocated) {
		if (gD2Pl[pi].stage != N48D2_PL_NONE) { __atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE); amdgpu::n1c_d2_free(inst); out[0] = N48D2_PLANE_STATE; return N48D2_PLANE_STATE; }
		gD2Pl[pi].stage = N48D2_PL_ALLOC; gD2Pl[pi].cur = 0u; gD2Pl[pi].odm_sticky = 0u; gD2Pl[pi].dp_bytes = 0u; gD2Pl[pi].mc[0] = pmc[0]; gD2Pl[pi].mc[1] = pmc[1]; gD2Off[pi][0] = poff[0]; gD2Off[pi][1] = poff[1];
	}
	D2KextEnv env;
	env.inst = inst;
	env.dpLink = dpLink;
	uint32_t st;
	if (op == N48D2_OP_STATUS3) {         // The third status page (reads only): the DIG's TMDS / FIFO / CRC registers, DIG1's two, SYMCLKB and the instance's SYMCLK
		st = n48d2::status3(env, out, inst);
		N48LOG("disp2 status3 (instance %u): CLOCK_PATTERN %#010x TEST_PATTERN %#010x FIFO_CTRL1 %#010x HDMI_STATUS %#010x TMDS_CNTL %#010x TMDS_CONTROL_CHAR %#010x TMDS_CTL_BITS %#010x DCBALANCER %#010x",
		       inst, (uint32_t)out[1], (uint32_t)(out[1] >> 32), (uint32_t)out[2], (uint32_t)(out[2] >> 32), (uint32_t)out[3], (uint32_t)(out[3] >> 32), (uint32_t)out[4], (uint32_t)(out[4] >> 32));
		N48LOG("disp2 status3 (instance %u): OUTPUT_CRC_CNTL %#010x OUTPUT_CRC_RESULT %#010x ; DIG1 FIFO_CTRL0 %#010x TMDS_CTL_BITS %#010x ; SYMCLKB %#010x SYMCLK<inst> %#010x",
		       inst, (uint32_t)out[5], (uint32_t)(out[5] >> 32), (uint32_t)out[6], (uint32_t)(out[6] >> 32), (uint32_t)out[7], (uint32_t)(out[7] >> 32));
	} else if (op == N48D2_OP_STATUS2) {         // The second status page (reads only)
		st = n48d2::status2(env, out, inst);
		N48LOG("disp2 status2 (instance %u): SYMCLK<inst>_CLOCK_ENABLE %#010x ; OTG<inst>_PIXEL_RATE_CNTL %#010x ; OTG<inst>_V_TOTAL_CONTROL %#010x ; FMT CONTROL %#010x BIT_DEPTH %#010x DYN_EXP %#010x CLAMP_CNTL %#010x CLAMP R/G/B %#010x %#010x %#010x ; HUBP DCHUBP_CNTL %#010x HUBP_CLK_CNTL %#010x",
		       inst, (uint32_t)out[1], (uint32_t)(out[1] >> 32), (uint32_t)out[2], (uint32_t)(out[2] >> 32), (uint32_t)out[3], (uint32_t)(out[3] >> 32), (uint32_t)out[4], (uint32_t)(out[4] >> 32),
		       (uint32_t)out[5], (uint32_t)(out[5] >> 32), (uint32_t)out[6], (uint32_t)(out[6] >> 32));
	} else if (op == N48D2_OP_STATUS) {
		st = n48d2::status(env, out, inst);
		if (st == N48D2_OK && (gD2Pl[pi].stage == N48D2_PL_HELD || amdgpu::n1c_d2_pinned(inst))) out[0] |= 1ull << N48D2_STAT_HELD_BIT;      // `disp2 status 2` reports the HELD plane (bit 52 of out[0]); 0.0.655: of either instance
		N48LOG("disp2 status (instance %u): OTG<inst>_CONTROL %#010x frames %u -> %u ; DPG_CONTROL %#010x ; DIG FE_CNTL %#010x FE_CLK %#010x FE_EN %#x FIFO %#010x ; BE_CNTL %#010x BE_CLK %#010x BE_EN %#x ; mapper %#x ; PHYPLL<inst> %#x ; OTG0 frames %u -> %u",
		       inst, (uint32_t)out[1], (uint32_t)out[2], (uint32_t)(out[2] >> 32), (uint32_t)(out[5] >> 32), (uint32_t)(out[6] >> 32), (uint32_t)out[7], (uint32_t)(out[7] >> 32), (uint32_t)out[8], (uint32_t)(out[8] >> 32),
		       (uint32_t)out[9], (uint32_t)(out[9] >> 32), (uint32_t)out[10], (uint32_t)out[11], (uint32_t)(out[11] >> 32), (uint32_t)out[12]);
	} else if (op == N48D2_OP_PLANEREC) {         // The record page of the last plane op (reads NO register); 0.0.655: of the instance
		st = n48d2::planerec(env, out);
		N48LOG("disp2 planerec (instance %u): valid %#x ; sample A (~1 ms after the HUBP clock enable) HUBP<inst>_HUBP_CLK_CNTL %#010x DCCG_GATE_DISABLE_CNTL6 %#010x DCCG_GATE_DISABLE_CNTL %#010x DOMAIN<inst>_PG_STATUS %#010x ; sample B (after the 2-frame wait) %#010x %#010x %#010x %#010x",
		       inst, gD2Rec[pi][N48D2_RC_VALID], gD2Rec[pi][0], gD2Rec[pi][1], gD2Rec[pi][2], gD2Rec[pi][3], gD2Rec[pi][4], gD2Rec[pi][5], gD2Rec[pi][6], gD2Rec[pi][7]);
	} else if ((op >= N48D2_OP_PLANE && op <= N48D2_OP_PLANEOFF) || op == N48D2_OP_FBHOLD) {         // 0.0.635 (M4c / M4d); 0.0.652: op 14 `fbhold` (the monitor B's alone, n48d2_arg_ok); 0.0.655: ops 8..12 for either instance
		const n48d2_out o = n48d2::run_plane(env, op, n48d2_arg_buf(arg), inst);
		n48d2_pack_plane(out, &o, gD2Gate);
		st = o.status;
		freeNow = o.free_bufs != 0u;
		N48LOG("disp2 %s (instance %u): status %u (%s); steps written %u, failing step %u, wait timeouts %u, rolled back %u, buffers %s; plane stage %u (cur %u); DP changed %#x, DP-plane mask %#x%s; precheck %#x = %#010x; OTG0 frames %u -> %u, OTG2 frames %u -> %u",
		       n48d2_op_name(op), inst, st, n48d2_status_name(st), o.done, o.fail, o.timeouts, o.auto_off, o.free_bufs ? "RELEASED to the allocator" : (gD2Pl[pi].stage == N48D2_PL_LEAKED ? "LEAKED (HUBP<inst> may still read them)" : "kept"),
		       gD2Pl[pi].stage, gD2Pl[pi].cur, o.dp_changed, o.dpx_changed, o.dpx_changed != 0u ? " *** DP DISTURBED ***" : "", o.pre_abs, o.pre_val, o.f0a, o.f0b, o.f1a, o.f1b);
		N48LOG("disp2 %s gates: HUBP<inst>_DCHUBP_CNTL %#010x (underflow %#x SEG_ALLOC_ERR %u TIMEOUT %#x) HUBP<inst>_HUBP_CLK_CNTL %#010x ODM<inst>_OPTC_INPUT_GLOBAL_CONTROL %#010x (bits 10/13 %#x, stale before %#x) DCN_VM_FAULT_STATUS %#010x DET<inst>_CTRL %#010x (current %u)",
		       n48d2_op_name(op), gD2Gate[N48D2_GT_HUBP_CNTL], (gD2Gate[N48D2_GT_HUBP_CNTL] & N48D2_HUBP_UNDERFLOW_MASK) >> 28, (gD2Gate[N48D2_GT_HUBP_CNTL] & N48D2_HUBP_SEG_ALLOC_ERR_MASK) ? 1u : 0u, (gD2Gate[N48D2_GT_HUBP_CNTL] & N48D2_HUBP_TIMEOUT_MASK) >> 20,
		       gD2Gate[N48D2_GT_HUBP_CLK], gD2Gate[N48D2_GT_ODM2], gD2Gate[N48D2_GT_ODM2] & N48D2_ODM_UNDERFLOW_MASK, gD2Pl[pi].odm_sticky, gD2Gate[N48D2_GT_VMFAULT], gD2Gate[N48D2_GT_DET2], (gD2Gate[N48D2_GT_DET2] & N48D2_DET_CUR_MASK) >> 8);
		N48LOG("disp2 %s gates: EARLIEST_INUSE %#x:%#010x (A %#llx, B %#llx) FLIP_CONTROL %#010x (pending %u) MPCC<inst>_STATUS %#x MPC_OUT<inst>_MUX %#010x DIG<inst+1>_FIFO_CTRL0 %#010x ; CRC RG %#010x B %#010x ; dp_surface_bytes %llu",
		       n48d2_op_name(op), gD2Gate[N48D2_GT_EARLY_HI] & 0xFFFFu, gD2Gate[N48D2_GT_EARLY_LO], (unsigned long long)gD2Pl[pi].mc[0], (unsigned long long)gD2Pl[pi].mc[1], gD2Gate[N48D2_GT_FLIP_CTL], (gD2Gate[N48D2_GT_FLIP_CTL] & N48D2_FLIP_PENDING_MASK) ? 1u : 0u,
		       gD2Gate[N48D2_GT_MPCC_STATUS], gD2Gate[N48D2_GT_MPC_MUX], gD2Gate[N48D2_GT_FIFO], gD2Gate[N48D2_GT_CRC_RG], gD2Gate[N48D2_GT_CRC_B], (unsigned long long)gD2Pl[pi].dp_bytes);
		N48LOG("disp2 %s recorded reads (no gate; valid %#x): after the HUBP clock enable HUBP<inst>_HUBP_CLK_CNTL %#010x DCCG_GATE_DISABLE_CNTL6 %#010x DCCG_GATE_DISABLE_CNTL %#010x DOMAIN<inst>_PG_STATUS %#010x ; after the 2-frame wait %#010x %#010x %#010x %#010x",
		       n48d2_op_name(op), gD2Rec[pi][N48D2_RC_VALID], gD2Rec[pi][0], gD2Rec[pi][1], gD2Rec[pi][2], gD2Rec[pi][3], gD2Rec[pi][4], gD2Rec[pi][5], gD2Rec[pi][6], gD2Rec[pi][7]);
		N48LOG("disp2 %s first timed-out WAIT %s %#06x last value %#010x ; rollback's first timed-out WAIT %s %#06x last value %#010x",
		       n48d2_op_name(op), n48d2_wait_reg_name(gD2Rec[pi][N48D2_RC_WAIT_ABS]), gD2Rec[pi][N48D2_RC_WAIT_ABS], gD2Rec[pi][N48D2_RC_WAIT_VAL], n48d2_wait_reg_name(gD2Rec[pi][N48D2_RC_RB_ABS]), gD2Rec[pi][N48D2_RC_RB_ABS], gD2Rec[pi][N48D2_RC_RB_VAL]);
		N48LOG("disp2 %s DP plane watch%s (mask %#x): MPC_OUT0_MUX %#010x -> %#010x ; HUBP0_DCHUBP_CNTL %#010x -> %#010x ; HUBP0 primary %#x:%#010x -> %#x:%#010x ; ODM0 %#x -> %#x ; DPP_TOP0 %#010x -> %#010x ; MPCC0_LOCK_SEL %#x -> %#x ; OTG2_GLOBAL_CONTROL2 %#010x -> %#010x",
		       n48d2_op_name(op), o.dpx_changed != 0u ? " *** DP DISTURBED ***" : "", o.dpx_changed, gD2Dpx[0][0], gD2Dpx[1][0], gD2Dpx[0][4], gD2Dpx[1][4], gD2Dpx[0][15], gD2Dpx[0][14], gD2Dpx[1][15], gD2Dpx[1][14],
		       gD2Dpx[0][10], gD2Dpx[1][10], gD2Dpx[0][11], gD2Dpx[1][11], gD2Dpx[0][12], gD2Dpx[1][12], gD2Dpx[0][13], gD2Dpx[1][13]);
		if (inst == N48D2_INST_MONA) N48LOG(N48D2_W2_LINE1_FMT, N48D2_W2_LINE1_ARGS(n48d2_op_name(op), o.w2_changed != 0u ? " *** MONB DISTURBED ***" : "", o.w2_changed, gD2W2[0], gD2W2[1]));
		if (inst == N48D2_INST_MONA) N48LOG(N48D2_W2_LINE2_FMT, N48D2_W2_LINE2_ARGS(n48d2_op_name(op), gD2W2[0], gD2W2[1]));
	} else {
		const n48d2_out o = n48d2::run(env, op, inst, dpLink);
		n48d2_pack(out, &o);
		st = o.status;
		N48LOG("disp2 %s (instance %u): status %u (%s); steps %u/%u, failing step %u, wait timeouts %u, auto-off %u, DP changed %#x; FIFO reset: %s; OTG0 frames %u -> %u, OTG<inst> frames %u -> %u",
		       n48d2_op_name(op), inst, o.status, n48d2_status_name(o.status), o.done, o.total, o.fail, o.timeouts, o.auto_off, o.dp_changed, n48d2_symclk_report(&o), o.f0a, o.f0b, o.f1a, o.f1b);
		N48LOG("disp2 %s (instance %u) after: SYMCLKB %#010x -> %#010x; precheck %#x = %#010x; OTG<inst>_CONTROL %#010x DIG FE_EN %#x BE_CNTL %#010x",
		       n48d2_op_name(op), inst, o.symclkb_a, o.symclkb_b, o.pre_abs, o.pre_val, o.otg1_ctl, o.fe_en, o.be_cntl);
		N48LOG("disp2 %s (instance %u) DP plane watch%s (changed mask %#x): MPC_OUT0_MUX %#010x -> %#010x ; MPCC0 TOP %#x -> %#x BOT %#x -> %#x OPP %#x -> %#x ; HUBP0_DCHUBP_CNTL %#010x -> %#010x (underflow %#x -> %#x)",
		       n48d2_op_name(op), inst, o.dpx_changed != 0u ? " *** DP DISTURBED ***" : "", o.dpx_changed, gD2Dpx[0][0], gD2Dpx[1][0], gD2Dpx[0][1], gD2Dpx[1][1], gD2Dpx[0][2], gD2Dpx[1][2],
		       gD2Dpx[0][3], gD2Dpx[1][3], gD2Dpx[0][4], gD2Dpx[1][4], (gD2Dpx[0][4] & N48D2_HUBP_UNDERFLOW_MASK) >> 28, (gD2Dpx[1][4] & N48D2_HUBP_UNDERFLOW_MASK) >> 28);
		N48LOG("disp2 %s (instance %u) DP plane watch: DPPCLK0_DTO_PARAM %#010x -> %#010x ; DPPCLK_CTRL bit0 %#x -> %#x ; DET0_CTRL %#010x -> %#010x ; COMPBUF_CTRL %#010x -> %#010x",
		       n48d2_op_name(op), inst, gD2Dpx[0][5], gD2Dpx[1][5], gD2Dpx[0][6], gD2Dpx[1][6], gD2Dpx[0][7], gD2Dpx[1][7], gD2Dpx[0][8], gD2Dpx[1][8]);
		N48LOG("disp2 %s (instance %u) DP plane watch (15 rows): HUBP0_DCHUBP_CNTL strict %#010x -> %#010x ; ODM0 underflow %#x -> %#x ; DPP_TOP0 %#010x -> %#010x ; MPCC0_LOCK_SEL %#x -> %#x ; OTG2_GLOBAL_CONTROL2 %#010x -> %#010x ; HUBP0 primary %#x:%#010x -> %#x:%#010x",
		       n48d2_op_name(op), inst, gD2Dpx[0][9], gD2Dpx[1][9], gD2Dpx[0][10], gD2Dpx[1][10], gD2Dpx[0][11], gD2Dpx[1][11], gD2Dpx[0][12], gD2Dpx[1][12], gD2Dpx[0][13], gD2Dpx[1][13], gD2Dpx[0][15], gD2Dpx[0][14], gD2Dpx[1][15], gD2Dpx[1][14]);
		if (inst == N48D2_INST_MONA) N48LOG(N48D2_W2_LINE1_FMT, N48D2_W2_LINE1_ARGS(n48d2_op_name(op), o.w2_changed != 0u ? " *** MONB DISTURBED ***" : "", o.w2_changed, gD2W2[0], gD2W2[1]));
		if (inst == N48D2_INST_MONA) N48LOG(N48D2_W2_LINE2_FMT, N48D2_W2_LINE2_ARGS(n48d2_op_name(op), gD2W2[0], gD2W2[1]));
	}
	if ((op == N48D2_OP_STATUS || op == N48D2_OP_CRC) && (inst == N48D2_INST_MONB || inst == N48D2_INST_MONA)) {      // 0.0.661 (M6 Stage 1b, contract item 11) + 0.0.662 (Stage 2, item 7): GPU-held is reported as such, never as a latch failure
		const uint32_t gh = scanXGpuHeld(inst);
		if (gh != 0u) N48LOG("disp2 %s (instance %u): GPU-HELD (this instance's scanout is acquired): %s - EARLIEST_INUSE differing from A is NOT a latch failure", n48d2_op_name(op), inst, gh <= 3u ? "the hardware fetches a client slot" : "EARLIEST_INUSE is not a registered slot (A, B or unknown)");
	}
	__atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE);
	if (freeNow && amdgpu::n1c_d2_pinned(inst)) {      // Defensive - a pinned pair is never freed and its stage never reset (no op that frees can run on a HELD plane: the refusal above)
		N48LOG("disp2: free requested while instance %u's pair is pinned: IGNORED (stage %u kept)", inst, gD2Pl[pi].stage);
	} else if (freeNow) {      // AFTER gD2Busy is released: the stage first (so no plane op can start on buffers about to be freed), then the allocator, under the native client lock
		gD2Pl[pi].stage = N48D2_PL_NONE; gD2Pl[pi].mc[0] = 0u; gD2Pl[pi].mc[1] = 0u; gD2Off[pi][0] = 0u; gD2Off[pi][1] = 0u;
		amdgpu::n1c_d2_free(inst);
	}
	return st;
}

// roadmap-4k160 853 (C3, M-A): `timing` / `off` of the monitor-A pipe (OTG1 / ODM1 / OPP1 / DPG1) for the SECOND DisplayPort link (navi48_dp2.inc).
// The same list, guard, allow-list and watches as verb 98's ops 1 / 3 for instance 1; two differences, both named in n48d2::run (dpLink):
// the pixel clock is a DisplayPort DTO the caller already started, and the 4K's own primary-address flips are not judged.
// No HDMI lease admission here: after the first high-rate transition the DisplayPort owner keeps that lease for the whole boot, which would refuse
// every call; the caller holds the transition single-flight flag (gDpLtBusy) instead, so no 4K transition or HDMI trial runs beside this.
// roadmap-4k160 871 (S3c step 1): THE writer of instance 1's geometry. Legal only while instance 1 has no plane (stage NONE / FREE), is not pinned by a framebuffer and no disp2 op
// runs (gD2Busy is taken for the two stores); a call that names the geometry already in force is always a success. The scanout descriptor follows in the same step.
static bool d1GeomSet(const n48d1_geom &g) {
	if (memcmp(&gD1Geom, &g, sizeof g) == 0) return true;
	if (__atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) != 0u) return false;
	const uint32_t stg = __atomic_load_n(&gD2Pl[d2i(N48D2_INST_MONA)].stage, __ATOMIC_ACQUIRE);
	const bool ok = (stg == N48D2_PL_NONE || stg == N48D2_PL_FREE) && !amdgpu::n1c_d2_pinned(N48D2_INST_MONA);
	if (ok) { gD1Geom = g; n48scanx::desc_apply(gSXDescA, g); }
	__atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE);
	if (ok) n48disp_xgeom_publish();      // 872: the Metal bundle's copy follows (a registry write: no lock or flag of this file is held here)
	N48LOG("disp2 geometry (instance 1): %ux%u, pitch %u bytes, frame %u bytes in %u, totals %ux%u at %u0 kHz, %u model fields: %s", g.surf.w, g.surf.h, g.surf.pitch_bytes, g.frame_bytes, g.surf.buf_bytes,
	       g.t.h_total, g.t.v_total, g.t.pix_clk_10khz, g.n_ovr, ok ? "set" : "REFUSED (the plane exists)");
	return ok;
}
// roadmap-4k160 919 (resolution change): the geometry of instance 1 while its plane is HELD for macOS. The buffers stay (they were allocated for the boot
// geometry): the new frame must fit them, and the geometry keeps their size (surf.buf_bytes) so every check of the pair and the slots stays what it was.
// Called by the rate engine after the plane was reprogrammed and measured. The scanout descriptor and the Metal bundle's copy follow.
n48d1_geom gD1Resize = N48D1_GEOM_1080P60_INIT;      // the caller's work area (single flight under the second link's flags)
bool d1GeomResize(const n48d1_geom &g) {
	if (g.frame_bytes > gD1Geom.surf.buf_bytes || g.frame_bytes == 0u) { N48LOG("disp2 geometry (instance 1): %ux%u REFUSED: %u bytes do not fit the plane's buffers (%u)", g.surf.w, g.surf.h, g.frame_bytes, gD1Geom.surf.buf_bytes); return false; }
	if (__atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) != 0u) return false;
	const uint32_t buf = gD1Geom.surf.buf_bytes;
	gD1Geom = g; gD1Geom.surf.buf_bytes = buf;
	n48scanx::desc_apply(gSXDescA, gD1Geom);
	__atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE);
	n48disp_xgeom_publish();
	N48LOG("disp2 geometry (instance 1) changed on the held plane: %ux%u, pitch %u bytes, frame %u bytes in %u, totals %ux%u at %u0 kHz", gD1Geom.surf.w, gD1Geom.surf.h, gD1Geom.surf.pitch_bytes,
	       gD1Geom.frame_bytes, gD1Geom.surf.buf_bytes, gD1Geom.t.h_total, gD1Geom.t.v_total, gD1Geom.t.pix_clk_10khz);
	return true;
}
// 0.1.123 (RX 9060 XT report of 5 Dec 2026 on rc7a-test: "a garbled picture right after switching to some resolutions"). A change of size takes
// the bundle's scan-out back, so the plane shows the console buffer (A) until WindowServer acquires again on the new geometry (25 .. 130 frames
// in that report). A still holds the picture of the moment of the first acquire, laid out for the size of THAT moment: read with another pitch
// it is sheared garbage. So A is cleared to black (the first `bytes` of it, through the write-combined BAR0 map) before the plane goes back
// to it: the display is black for that moment instead. Nothing reads A's content. false = not cleared (A is not inside the mapped BAR0).
uint32_t gD1Clears = 0, gD1ClearMiss = 0;
bool d1ClearConsole(uint32_t bytes) {
	const uint64_t off = gD2Off[0][0];
	const uint64_t lim = gDcn.dev ? (uint64_t)gDcn.dev->bar0Size : 0ull;
	if (bytes > gD1Geom.surf.buf_bytes) bytes = gD1Geom.surf.buf_bytes;
	bytes &= ~7u;
	if (!gDcn.dev || !gDcn.dev->bar0 || off == 0u || bytes == 0u || off > lim || lim - off < bytes ||
	    __atomic_load_n(&gD2Pl[0].stage, __ATOMIC_ACQUIRE) != N48D2_PL_HELD) {
		if (++gD1ClearMiss <= 4u) N48LOG("disp2 console clear (instance 1): NOT done (offset 0x%llx, %u bytes, BAR0 map %llu bytes): the plane shows what the buffer held", off, bytes, lim);
		return false;
	}
	volatile uint64_t *p = (volatile uint64_t *)(gDcn.dev->bar0 + off);
	for (uint32_t i = 0; i < bytes / 8u; ++i) p[i] = 0ull;
	if (++gD1Clears <= 4u || (gD1Clears & 63u) == 0u) N48LOG("disp2 console clear (instance 1): %u bytes at VRAM offset 0x%llx are black before the size change (#%u)", bytes, off, gD1Clears);
	return true;
}
// 873: the raster macOS is told for instance 1 (AGDC link configuration / pipeline capabilities) when it is NOT the table's 1920x1080@60: w, h, h blank, v blank, h front, h sync, v front, v sync, kHz.
bool dp2BaseRaster(uint32_t v[9]) {
	const n48d2_timing &t = gD1Geom.t;
	if (n48d1_timing_same(&t, &n48d1_geom_1080p60.t)) return false;
	v[0] = t.h_active; v[1] = t.v_active; v[2] = t.h_blank; v[3] = t.v_blank; v[4] = t.h_fp; v[5] = t.h_sync; v[6] = t.v_fp; v[7] = t.v_sync; v[8] = t.pix_clk_10khz * 10u;
	return true;
}
// what the display nub and the tools read (a copy is not needed: the geometry only changes while instance 1 has no plane)
const n48d1_geom *dp2Geom() { return &gD1Geom; }
// 872 (S3c step 2): the bytes of the Metal nub's "Navi48,XGeom" (instance 1 from the run-time descriptor, instance 2 from its constant one). Returns the length, 0 = the buffer is too small.
uint32_t xgeomBlob(uint8_t *out, uint32_t cap) { return n48scanx::geom_blob(gSXDescA, n48scanx::kDescMonB, out, cap); }
static uint32_t disp2Dp(uint32_t op, uint64_t *out, unsigned outCount) {
	if (!out || outCount < 13u || (op != N48D2_OP_TIMING && op != N48D2_OP_OFF)) return N48D2_BAD_ARG;
	for (unsigned i = 0; i < 13u; i++) out[i] = 0u;
	const uint32_t inst = N48D2_INST_MONA;
	if (!d2_latched_on()) { out[0] = N48D2_OFF; return N48D2_OFF; }
	if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) { out[0] = N48D2_NO_DEVICE; return N48D2_NO_DEVICE; }
	if (gDcn.seg[1] != N48D2_SEG1 || gDcn.seg[2] != N48D2_SEG2 || gDcn.seg[3] != N48D2_SEG3) { out[0] = N48D2_BASES; return N48D2_BASES; }
	if (disp2HeldInst(inst)) { out[0] = N48D2_HELD; return N48D2_HELD; }
	if (__atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) != 0u) { out[0] = N48D2_BUSY; return N48D2_BUSY; }
	D2KextEnv env;
	env.inst = inst;
	const n48d2_out o = n48d2::run(env, op, inst, true);
	n48d2_pack(out, &o);
	N48LOG("disp2 %s (instance %u, DisplayPort link): status %u (%s); steps %u/%u, failing step %u, wait timeouts %u, auto-off %u, DP changed %#x, DP-plane mask %#x, MONB watch %#x; precheck %#x = %#010x; OTG0 frames %u -> %u, OTG1 frames %u -> %u; OTG1_CONTROL %#010x",
	       n48d2_op_name(op), inst, o.status, n48d2_status_name(o.status), o.done, o.total, o.fail, o.timeouts, o.auto_off, o.dp_changed, o.dpx_changed, o.w2_changed, o.pre_abs, o.pre_val, o.f0a, o.f0b, o.f1a, o.f1b, o.otg1_ctl);
	__atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE);
	return o.status;
}

// (M-B1) the plane ops of instance 1 for the second DisplayPort link (plane 8, show 9, planeoff 12): verb 98's own flow, lease-free.
static uint32_t disp2DpPlane(uint32_t op, uint64_t *out, amdgpu::BringupContext *ctx) {
	if (op != N48D2_OP_PLANE && op != N48D2_OP_SHOW && op != N48D2_OP_PLANEOFF) return N48D2_BAD_ARG;
	return disp2Body(n48d2_arg_i(op, N48D2_INST_MONA), out, 13u, ctx, true);
}
bool dp2PlaneActive() { const uint32_t s = gD2Pl[d2i(N48D2_INST_MONA)].stage; return s != N48D2_PL_NONE && s != N48D2_PL_FREE; }
bool vcnHoldsDisplay(); void vcnDisplayYield(bool on);   // hp5: the VCN side (vcnyield: vcn50_dcn.inc / vcn_runtime.cpp)
bool vcnDisplayYieldWanted(); void hpYieldSet(bool on);   // hp5: navi48_vcn_yield.inc (the watcher's record)
#include "navi48_dp2.inc"   // C3, M-A
#include "navi48_dp2_rate.inc"   // C3 S2b
#include "navi48_dp2_engine_rows.inc"   // option 4 (4b): the 4K's high rates as rows of the second display
#include "navi48_dp2_hdmi.inc"   // hp2: the slot's HDMI row (hp3: after the rate engine, whose RateRun / rate_capture60 it uses)
#include "navi48_dp2_live.inc"   // live swap, stage L2
#include "navi48_dp2_hotplug.inc"
// The engine's own connector (the view's when the 4K is the second display, else the main display's) reads "no sink". Only a readable
// register answers yes: an unreadable one never holds a rate operation back. One read; a monitor's millisecond attention pulse delays one tick.
namespace {
bool dpEngineSinkAbsent(){
 if(!gDcn.dev||!__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE))return false;
 const uint32_t real=dp2EngineTarget()?gDpView.port:dp2e::main_real(amdgpu::gPortSwap.on!=0u,amdgpu::gPortSwap.port);
 if(real>=n48port::kDpConnectors)return false;
 const uint32_t v=dp2e::rd(dp2e::abs2(dp2e::regs(dp2e::conn_virt(real)).kHpdStatus));
 return v!=0xffffffffu&&(v&2u)==0u;
}
}
bool mainS3BootTiming(Edid::DetailedTiming &t, uint32_t &linkKhz, uint32_t &lanes);   // Navi48_main_rate.inc (the cold light of a foreign main display)
#include "navi48_coldlight.inc"   // (S3 step 2) pipe 0 + the main link lit from nothing, late start with the cold light only
#include "navi48_mainmove.inc"   // (H-B) the main display's move to another connector
#include "navi48_aux_owner.inc"
#include "navi48_dp2_model.inc"   // S3a
#include "navi48_main_rate.inc"   // The main display's rates beside a foreign monitor (behind navi48-mainrates=1)
#include "navi48_dp2_hdmic.inc"   // The HdmiC display (RX 9060 XT) adopted by the HDMI row (NVRAM navi48-n44hdmirates=1)
#include "navi48_dp2_cursor.inc"   // The second display's hardware cursor (the nub's cursor hook)
#include "navi48_dp2_hdr.inc"   // HDR on the second DisplayPort display (looked at by the VRR tick)
#include "navi48_vrr_tick.inc"   // The VRR decision for every DisplayPort monitor (own tick)

// (S3 resume) the second DisplayPort display lit again after the wake, by the boot's own steps: `up` (pipe 1's timing, the link
// on its connector, training, stream) and then the plane on buffer A (`plane`, `show`). The plane record stays HELD for the boot and
// its two buffers stay pinned (n1c_d2_pin); the held state refuses exactly these ops, so it is lifted to ALLOC for them and set back to
// HELD afterwards whatever they answered (the scan owner of instance 1 then flips WindowServer's slots on HUBP1 again).
// Runs inside the resume, while the scan watchdogs are held and before the session door opens.
void s3RoundCapture() { s3RoundCaptureImpl(); }      // Public names of the trial file's (anonymous namespace) helpers
uint32_t s3RoundPrep(char *note, size_t cap) { return s3RoundPrepImpl(note, cap); }
uint32_t s3PolicyReacquire(char *note, size_t cap) { return s3PolicyReacquireImpl(note, cap); }
uint32_t s3SecondRelight(amdgpu::BringupContext *ctx, char *note, size_t cap) {
	using namespace dp2e;
	if (note && cap) note[0] = 0;
	if (!gUp) { if (note) snprintf(note, cap, "no second display at boot"); return 1u; }
	if (!gLinkLive) { if (note) snprintf(note, cap, "the second display had no DisplayPort link before the sleep"); return 2u; }
	n48d2_plane &pl = gD2Pl[d2i(N48D2_INST_MONA)];
	const uint32_t stage0 = __atomic_load_n(&pl.stage, __ATOMIC_ACQUIRE);
	if (stage0 != N48D2_PL_HELD) { if (note) snprintf(note, cap, "the plane is not held (stage %u)", stage0); return 3u; }
	const uint64_t a0 = pl.mc[0], b0 = pl.mc[1];
	const uint32_t modeBefore = gRateMode;
	Navi48Dp2Report *r = IONew(Navi48Dp2Report, 1);
	if (!r) { if (note) snprintf(note, cap, "no memory"); return 4u; }
	const uint64_t t0 = ::now_ns();
	__atomic_store_n(&gD2S3Relight, 1u, __ATOMIC_RELEASE);
	// The disp2 flow itself refuses timing on a HELD record (0.1.49: status 21 again): the record goes to the boot's state
	// (stage NONE, the pinned pair kept in mc[]) for `up`; the plane op then takes that same pair again (s3Reuse).
	__atomic_store_n(&pl.stage, (uint32_t)N48D2_PL_NONE, __ATOMIC_RELEASE);
	uint32_t upBad = 0, upRc = 99, upStage = 0, upReason = 0, plSt = 99, shSt = 99, rateRc = 99;
	for (unsigned t = 0; t < 10u; t++) {      // "busy" (an op or the display lock) is asked again for a second
		upBad = dp2(N48DP2_OP_UP, N48DP2_MAGIC, r, ctx);
		upRc = upBad ? 99u : r->rc; upStage = r->stage; upReason = r->reason;
		if (upBad || upRc != N48DP2_BUSY) break;
		IOSleep(100);
	}
	if (!upBad && upRc == N48DP2_OK) {
		uint64_t d2[13] = {};
		plSt = disp2DpPlane(N48D2_OP_PLANE, d2, ctx);
		if (plSt == N48D2_OK) { IOSleep(50); shSt = disp2DpPlane(N48D2_OP_SHOW, d2, ctx); }
	}
	const bool same = pl.mc[0] == a0 && pl.mc[1] == b0;
	pl.mc[0] = a0; pl.mc[1] = b0; pl.cur = 0u;
	__atomic_store_n(&pl.stage, (uint32_t)N48D2_PL_HELD, __ATOMIC_RELEASE);
	__atomic_store_n(&gD2S3Relight, 0u, __ATOMIC_RELEASE);
	if (plSt == N48D2_OK && shSt == N48D2_OK && modeBefore > 1u) {      // the rate the display had before the sleep (the boot's own rate step)
		memset(r, 0, sizeof(*r)); r->version = 1; r->connector = gConnReal;
		dp2RateSet(modeBefore, 3000u, r);
		rateRc = r->rc;
	}
	IODelete(r, Navi48Dp2Report, 1);
	const bool ok = !upBad && upRc == N48DP2_OK && plSt == N48D2_OK && shSt == N48D2_OK;
	if (note) snprintf(note, cap, "%s: up rc %u stage %u reason %u, plane %u (%s), show %u (%s), rate mode %u rc %u, buffers %s, %llu ms", ok ? "LIT" : "NOT lit",
	                   upRc, upStage, upReason, plSt, n48d2_status_name(plSt), shSt, n48d2_status_name(shSt), modeBefore, rateRc, same ? "kept" : "CHANGED (put back)",
	                   (unsigned long long)((::now_ns() - t0) / 1000000ull));
	N48LOG("s3resume: second display: %s", note ? note : "");
	return ok ? 0u : 5u;
}

}  // namespace n48dcn

// =====================================================================================================================================================================================================
// build 0.0.661 (M6 Stage 1b, ABI 1.11) + 0.0.662 (M6 Stage 2, ABI 1.12; "Stage 2 build contract (monitor A, instance 1)"): the HDMI displays' scanout - INSTANCE 2 = the
// monitor B (HUBP2 / OTG2) and INSTANCE 1 = the monitor A (HUBP1 / OTG1), poll-only. THE SEQUENCES ARE dcn/navi48_scanx_flow.h (one XDesc per instance); this block is the environment (register read / write, clock, lock, thread) and the entry points.
// Each instance writes exactly two registers, ITS OWN HUBPREQn_DCSURF_PRIMARY_SURFACE_ADDRESS_HIGH then ..._ADDRESS (instance 2: 0x3c83 / 0x3c82; instance 1: 0x3ba7 / 0x3ba6), and only through n48scanx::write_addr (which judges the whole
// 64-bit address); the DCN write allowlist is asked again here. Behind navi48-m6=1 AND navi48-m6flip=1 (instance 2) and additionally navi48-m6flip1=1 (instance 1), all read ONCE: with a latch OFF nothing here touches a register,
// a lock or memory for that instance (the wrappers return before the environment is built).
// LOCK ORDER: the native client lock -> gScan.lock -> gSXLock[i]; each gSXLock[i] is a LEAF (nothing else is locked under it; no sleep under it) and NO CODE EVER HOLDS TWO OF THEM: the other display's ranges are snapshotted before this one's lock
// is taken (sx_excl_snapshot). Instance 0's Register may ask scanXClash under gScan.lock; no flow of an HDMI instance ever takes gScan.lock.
// =====================================================================================================================================================================================================
namespace n48dcn {

namespace {
IOLock *sx_lock(uint32_t inst) {
	if (inst != 1u && inst != 2u) return nullptr;
	if (gSXLock[inst] == nullptr) {
		IOLock *l = IOLockAlloc();
		if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gSXLock[inst])) IOLockFree(l);
	}
	return gSXLock[inst];
}
// the latches of an instance: 2 needs navi48-m6 + navi48-m6flip, 1 additionally navi48-m6flip1; any other number has none
static inline bool sx_latched() { return n48m6_latched_on() && n48m6flip_latched_on(); }
static inline bool sx_latched_inst(uint32_t inst) { return inst == 2u ? sx_latched() : inst == 1u ? (sx_latched() && n48m6flip1_latched_on()) : false; }
void sx_watchdog(void *arg, wait_result_t);
// Option 4 (4c): while the 160 Hz engine changes instance 1's plane (the 4K as the second display) the bundle may not acquire it (gate: busy).
volatile uint32_t gSxEngineHold = 0;
struct SXEnv {
	const n48scanx::XDesc &d;
	explicit SXEnv(const n48scanx::XDesc &dd) : d(dd) {}
    void observe(n48scanx::ScanX&x,n48scanx::Observation event){
        if(event==n48scanx::Observation::Prepared){
            x.observationScope={reinterpret_cast<uintptr_t>(gDcn.dev),__atomic_load_n(&gDcn.dev->smuMetrics.generation,__ATOMIC_ACQUIRE)};
            n48dm::observe_prepare(x.observationScope,d.inst,x.gen,1u<<d.inst);
        }else if(event==n48scanx::Observation::Latched){
            n48dm::observe_latch(x.observationScope,d.inst,x.gen,1u<<d.inst);
        }else n48dm::observe_suspend(x.observationScope,d.inst,x.gen,true);
    }
	uint32_t gate() {
		if (!sx_latched_inst(d.inst)) return n48scan::kUnsupported;
		if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return n48scan::kNotReady;
		if (amdgpu::native_s1b_state().gate != n48native::kGateOn) return n48scan::kNotReady;      // native boots only
		if (amdgpu::n1c_hung()) return n48scan::kNotReady;
		if (__atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST) != 0u) return n48scan::kBusy;             // a mode trial / hold is running
		// Option 4 (4c): the 160 Hz engine's hold is NOT a busy answer here. Third hardware trial (10 Dec 2026): the bundle's Status got kBusy during
		// the hold, which it reads as an error on this instance ("FAIL CLOSED / OFF"), and never drew on the 4K again (the plane stayed on A: the boot's
		// colour bars at 160 Hz). Status and Present answer what the take-back marked (REVOKED: "a size change", the bundle frees its slots and asks
		// again); only Acquire and Register are busy while the engine holds the plane (scanXAcquire / scanXRegister), which the bundle retries.
		if (sx_lock(d.inst) == nullptr) return n48scan::kNoResources;
		return 0u;
	}
	uint32_t rd(uint32_t abs) { return (abs >= gDcn.d.mmio_dwords) ? 0xFFFFFFFFu : gDcn.d.rreg(gDcn.d.cookie, abs); }
	bool wr(uint32_t abs, uint32_t v) {        // THE register write of this instance: only ITS two address registers, and the DCN allowlist again
		if (!n48scanx::write_reg_ok(d, abs)) { N48LOG("scanx: write of %#06x REFUSED (instance %u): not this HUBP's primary address HIGH / LOW", abs, d.inst); return false; }
		if (!dcn41_allow_write(&gDcn.allow, abs, v, "scanx")) { N48LOG("scanx: the DCN allowlist REFUSED write %#010x = %#010x (instance %u)", abs, v, d.inst); return false; }
		amdgpu::WREG32(*gDcn.dev, abs, v);
		return true;
	}
	// Option 4, stage 3: the paired descriptor's group update lock (OTG<otg> over both HUBPs). Only a paired descriptor, only its own OTG.
	bool group_lock(uint32_t otg) { return d.paired && otg == d.otgInst && dcn41_otg_lock(&gDcn.d, otg) == DCN41_OK; }
	bool group_unlock(uint32_t otg) { return d.paired && otg == d.otgInst && dcn41_otg_unlock(&gDcn.d, otg) == DCN41_OK; }
// VCN55-BEGIN
 bool retained_clock(){
  if(d.inst!=1u||!vcn55Pipe1Retained())return true;
  if(!n48vcn50::window())return true; // acquisition/strict-close: no SMU can move DCF
// VCN60-BEGIN
  if(amdgpu::vcn60Active()){
   const uint32_t raw=(__atomic_load_n(&gSX[1].wantRestore,__ATOMIC_ACQUIRE)?1u:0u)|
    (__atomic_load_n(&gSX[1].restoreFailed,__ATOMIC_ACQUIRE)?2u:0u);
   if(raw)amdgpu::vcn60Defer(n48vcn60::Pipe1Restore,raw);
   return amdgpu::vcn50ClockHeld(n48vcn50::token());
  }
// VCN60-END
  const bool ok=!__atomic_load_n(&gSX[1].wantRestore,__ATOMIC_ACQUIRE)&&
   !__atomic_load_n(&gSX[1].restoreFailed,__ATOMIC_ACQUIRE)&&amdgpu::vcn50ClockHeld(n48vcn50::token());
  if(!ok)n48vcn50::requestFault(uint32_t(n48vcnrt::Code::Divider));
  return ok;
 }
// VCN55-END
	uint64_t now_ns() { return ::now_ns(); }
	void sleep_ms(uint32_t ms) { IOSleep(ms); }   // never called with this instance's lock held (the flows drop it first)
	void lock() { IOLockLock(gSXLock[d.inst]); }
	void unlock() { IOLockUnlock(gSXLock[d.inst]); }
	uint32_t d2_stage() { return __atomic_load_n(&gD2Pl[d.d2idx].stage, __ATOMIC_ACQUIRE); }
	uint32_t d2_cur() { return gD2Pl[d.d2idx].cur; }
	uint64_t d2_mc(uint32_t i) { return gD2Pl[d.d2idx].mc[i & 1u]; }
	void d2_set_cur_a() { gD2Pl[d.d2idx].cur = 0u; }
	bool window(uint64_t *lo, uint64_t *hi) { *lo = gDcn.d.scanout_lo; *hi = gDcn.d.scanout_hi; return *hi != 0u; }   // the flip layer's window, unknown when hi is 0
	bool start_watchdog(uint32_t gen) {
		thread_t th = nullptr;
		__atomic_fetch_add(&gSX[d.inst].watchdogAlive, 1u, __ATOMIC_ACQ_REL);
		const kern_return_t kr = kernel_thread_start(&sx_watchdog, (void *)(((uintptr_t)d.inst << 32) | (uintptr_t)gen), &th);     // the thread's argument carries the INSTANCE as well as the generation
		if (kr != KERN_SUCCESS) { __atomic_fetch_sub(&gSX[d.inst].watchdogAlive, 1u, __ATOMIC_ACQ_REL); N48LOG("scanx: Acquire(%s) refused: the watchdog thread did not start (kr %#x)", d.name, kr); return false; }
		thread_deallocate(th);
		return true;
	}
	void note(const char *f) { ::amdgpu::n48_logf("%s", f); }
	template <class T, class... A> void note(const char *f, T t, A... a) { ::amdgpu::n48_logf(f, t, a...); }
};
void sx_watchdog(void *arg, wait_result_t) {
	const uint32_t inst = (uint32_t)((uintptr_t)arg >> 32);
	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr) return;                                    // cannot happen: the thread is only started by SXEnv::start_watchdog with a valid instance
	SXEnv env(*d);
	// Admit each complete poll/restore, never reserve admission while sleeping
	// for the lifetime of the watchdog. Closing admission drains in-flight restores.
	for (;;) {
		env.sleep_ms(n48scanx::kWatchMs);
		if (__atomic_load_n(&gScanS3Hold, __ATOMIC_ACQUIRE)) continue;
		n48topology::Admission topologyAdmission(gDisplayTopology);
		if(!topologyAdmission)continue;
		if(inst==2){ firstFaultSample(n48firstfault::Watch,2,0,0,0); firstFaultDump(); }
// VCN55-BEGIN
        const bool retained55=inst==1u&&vcn55Pipe1Retained();
        n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u&&!retained55);
        if(!vcn55Admission)continue;
        if(retained55){
            env.lock();auto&x=gSX[inst];
// VCN60-BEGIN
            // A watchdog from an older acquisition can wake after the new
            // owner was captured. Retire that stale worker, not the display.
            if(amdgpu::vcn60Active()&&n48vcn50::window()&&x.acquired&&
               x.gen!=(uint32_t)(uintptr_t)arg&&vcn60Pipe1Generation(x.gen)){env.unlock();break;}
            if(amdgpu::vcn60Active()&&n48vcn50::window()&&(!x.acquired||x.gen!=(uint32_t)(uintptr_t)arg)){
                env.unlock();amdgpu::vcn60Defer(n48vcn60::WatchdogIdentity,x.gen);continue;
            }
// VCN60-END
            if(!x.acquired||x.gen!=(uint32_t)(uintptr_t)arg){env.unlock();n48vcn50::requestFault(uint32_t(n48vcnrt::Code::Owner));break;}
            (void)n48scanx::poll_locked(env,*d,x);
            env.unlock();continue;
        }
// VCN55-END
		n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u, true);
		if (!hdmiAdmission) continue;
        if(inst==2u && gHdmiLease.presentation_only()) {
            // Paired LIVE owns clocks/buffers: no legacy HDMI restore, even on
            // idle or geometry failure. Poll only; unknown state retains pins.
            env.lock();auto&x=gSX[inst];
            if(!x.acquired || x.gen!=(uint32_t)(uintptr_t)arg){env.unlock();break;}
            if(x.wantRestore || x.restoreFailed){env.unlock();break;}
            (void)n48scanx::poll_locked(env,*d,x);
            n48scanx::Geom gm{};n48scanx::read_geom(env,*d,&gm);
            const uint32_t vm=env.rd(d->regVmid),fl=env.rd(d->regFlipControl),ct=env.rd(d->regSurfControl),vs=env.rd(d->regViewStart);
            const bool bad=!n48scanx::geom_good(x,gm) || vm==0xffffffffu || fl==0xffffffffu ||
                !n48scan::restore_exact(vm&0xfu,(ct&1u)!=0,(fl&n48scanx::kFlipTypeMask)>>1,vs) ||
                n48scan::idle_expired(env.now_ns(),x.lastActivityNs);
            if(bad){x.wantRestore=true;x.restoreFailed=true;x.wantWhy="DP owner retained HDMI; no automatic restore";}
            env.unlock();if(bad)break;continue;
        }
		if (n48scanx::watchdog_step(env, *d, gSX[inst], (uint32_t)((uintptr_t)arg & 0xFFFFFFFFu))) break;
	}
	__atomic_fetch_sub(&gSX[inst].watchdogAlive, 1u, __ATOMIC_RELEASE);   // the thread touches nothing of ours after this
}
// disp2's per-buffer allocation size of an HDMI instance (the pair's exclusion size): the descriptor's constant is checked against it by the host test
static inline uint64_t sx_pair_bytes(uint32_t inst) { const n48d2_surf *sf = n48d2_surf_g(&gD1Geom, inst); return sf != nullptr ? sf->buf_bytes : 0ull; }
// The ranges instance `inst`'s Register must not overlap: the DP console and its slots (gScan, under its lock, released before this instance's lock is taken), the OTHER HDMI display's pair (disp2's plane buffers, ALLOCATION size) and
// its registered slots (read under THAT instance's leaf lock, taken and released here: never together with this instance's lock - the caller takes its own only afterwards, under the native client lock).
void sx_excl_snapshot(uint32_t inst, n48scanx::Excl *ex) {
	ex->n = 0u;
	auto add = [&](uint64_t lo, uint64_t bytes) { if (lo != 0ull && bytes != 0ull && ex->n < n48scanx::kMaxExcl) { ex->lo[ex->n] = lo; ex->bytes[ex->n] = bytes; ex->n++; } };
	IOLock *l = scan_lock();
	if (l != nullptr) {
		IOLockLock(l);
		if (gScan.haveConsole) add(gScan.consoleMc, gScan.consoleBytes);
		else {
			uint64_t cur = 0;
			if (gDcn.armed && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK) { ScanGeom g {}; scan_read_geom(&g); add(cur, (uint64_t)g.pitchPx * 4ull * g.h); }
		}
		for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) if (gScan.tbl.s[i].used) add(gScan.tbl.s[i].mc, gScan.tbl.s[i].bytes);
		IOLockUnlock(l);
	}
	const uint32_t other = inst == 2u ? 1u : 2u;                     // the other HDMI display (instance 1's other is the monitor B, instance 2's is the monitor A)
	const n48scanx::XDesc *od = sx_desc(other);
	if (od != nullptr && __atomic_load_n(&gD2Pl[od->d2idx].stage, __ATOMIC_ACQUIRE) != N48D2_PL_NONE) { add(gD2Pl[od->d2idx].mc[0], sx_pair_bytes(other)); add(gD2Pl[od->d2idx].mc[1], sx_pair_bytes(other)); }
	IOLock *ol = gSXLock[other];                                     // And the other display's registered scanout slots (nothing when it never acquired: no lock yet)
	if (ol != nullptr) {
		IOLockLock(ol);
		for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) if (gSX[other].tbl.s[i].used) add(gSX[other].tbl.s[i].mc, gSX[other].tbl.s[i].bytes);
		IOLockUnlock(ol);
	}
}
}  // namespace

namespace {
n48hdmibuffers::Snapshot gHdmiBuffers;
uint32_t gHdmiBuffersToken=0;
struct HdmiBufferReader {
 uint32_t token;
 // roadmap-4k160 800: open = the owner's presentation may be open and flipping (live 160 Hz desktop before the manual
 // return pauses it); only pin / metadata facts are meaningful then. Closed (default) = the drained gate, as before.
 bool open=false;
 bool guard(){return (open?gHdmiLease.presentation_owner(token):gHdmiLease.ready(token))&&gDcn.dev&&gDcn.armed&&gSXLock[2];}
 uint64_t now_us(){return ::now_ns()/1000ull;}
 void sleep_ms(unsigned ms){IOSleep(ms);}
 bool read(n48hdmibuffers::View&v){
  if(!guard())return false;
  IOLockLock(gSXLock[2]);
  auto&x=gSX[2];const auto&d=n48scanx::kDescMonB;SXEnv e(d);
  // Advance software latch bookkeeping from hardware status without presenting
  // or restoring anything. Gate is already closed and drained for this owner.
  n48scanx::poll_locked(e,d,x);
  const uint32_t lo=e.rd(d.regAddr),hi=e.rd(d.regAddrHigh),
   el=e.rd(d.regEarlyLo),eh=e.rd(d.regEarlyHi),fc=e.rd(d.regFlipControl);
  bool ok=lo!=0xffffffffu&&hi!=0xffffffffu&&el!=0xffffffffu&&eh!=0xffffffffu&&fc!=0xffffffffu;
  v.primary=(uint64_t(hi&0xffffu)<<32)|lo;v.early=(uint64_t(eh&0xffffu)<<32)|el;
  v.pending=(fc&(n48scanx::kFlipPendingMask|n48scanx::kFlipUpdLockMask))||x.tbl.pendActive;
  v.generation=x.gen;v.pair[0]=x.bufA;v.pair[1]=x.bufB;
  v.acquired=x.acquired&&x.descInst==2;v.restoring=x.restoring;v.failed=x.restoreFailed;v.want_restore=x.wantRestore;
  v.held=gD2Pl[d.d2idx].stage==N48D2_PL_HELD;
  v.pinned=amdgpu::n1c_d2_pinned(2)&&x.bufA==gD2Pl[d.d2idx].mc[0]&&x.bufB==gD2Pl[d.d2idx].mc[1];
  n48scanx::Geom geometry{};n48scanx::read_geom(e,d,&geometry);
  v.geometry=n48scanx::geom_good(x,geometry)&&geometry.w==1920&&geometry.h==1080&&geometry.pitchPx==1920;
  static_assert(n48scan::kMaxSlots==3,"snapshot slot count");
  for(unsigned i=0;i<3;++i){v.used[i]=x.tbl.s[i].used;v.mc[i]=x.tbl.s[i].mc;v.bytes[i]=x.tbl.s[i].bytes;}
  IOLockUnlock(gSXLock[2]);return ok;
 }
};
}
// Owner serialized, no caller yet. Gate refuses client cleanup; existing
// pinLeak/session retention preserves its allocations and VM context.
bool hdmiBuffersCapture(uint32_t token,uint64_t deadline_us){
 if(dpOneDisplay()){if(!gHdmiLease.ready(token))return false;gHdmiBuffersToken=token;return true;}   // 852 (H2): no second display, nothing to snapshot
 HdmiBufferReader reader{token};if(!reader.guard())return false;
 if(gHdmiBuffersToken==token&&gHdmiBuffers.valid)return n48hdmibuffers::validate(reader,gHdmiBuffers);
 gHdmiBuffersToken=token;
 return n48hdmibuffers::capture(reader,gHdmiBuffers,deadline_us);
}
// roadmap-4k160 Option A: the single owner keeps its token for the boot, so a
// reopened presentation must not leave a stale snapshot for the next user.
void hdmiBuffersForget(uint32_t token){if(gHdmiBuffersToken==token)gHdmiBuffers.valid=false;}
bool hdmiBuffersValidate(uint32_t token){
 if(gHdmiBuffersToken!=token)return false;
 if(dpOneDisplay())return true;   // 852 (H2)
 HdmiBufferReader reader{token};return n48hdmibuffers::validate(reader,gHdmiBuffers);
}
// roadmap-4k160 800 (live 799: return readiness facts 0xfdf, "all pins held" false). The preflight snapshot is only valid
// while the gate stays closed: after the forward the same owner reopens its presentation and HDMI flips again, so
// hdmiBuffersValidate can never hold on a live 160 Hz desktop. Before the return pauses presentation, check what can
// be true then: the same owner, both pair buffers pinned and held, sane slot table and geometry (no settle, no
// "same primary"). Reads only (the same latch bookkeeping poll as the closed reader).
bool hdmiBuffersPinnedOpen(uint32_t token){
 if(gHdmiBuffersToken!=token)return false;
 if(dpOneDisplay())return gHdmiLease.presentation_owner(token);   // 852 (H2)
 HdmiBufferReader reader{token};reader.open=true;
 n48hdmibuffers::View v{};return reader.guard()&&reader.read(v)&&reader.guard()&&n48hdmibuffers::metadata(v);
}
// roadmap-4k160 828: the same view as hdmiBuffersPinnedOpen, one bit per field (log only; reads and the latch bookkeeping poll).
// 1 token 2 owner + device 4 read 8 acquired 16 not restoring 32 not failed 64 no want-restore 128 pinned 256 held 512 geometry
// 1024 pair + slot table sane. All good = 0x7ff.
uint32_t hdmiBuffersPinnedOpenBits(uint32_t token){
 uint32_t b=gHdmiBuffersToken==token?1u:0u;
 if(dpOneDisplay())return b?0x7ffu:0u;   // 852 (H2)
 HdmiBufferReader reader{token};reader.open=true;
 if(!reader.guard())return b;
 b|=2u;n48hdmibuffers::View v{};
 if(!reader.read(v))return b;
 b|=4u|(v.acquired?8u:0u)|(!v.restoring?16u:0u)|(!v.failed?32u:0u)|(!v.want_restore?64u:0u)|(v.pinned?128u:0u)|(v.held?256u:0u)|(v.geometry?512u:0u);
 n48hdmibuffers::View w=v;w.acquired=w.pinned=w.held=w.geometry=true;w.restoring=w.failed=w.want_restore=false;
 return b|(n48hdmibuffers::metadata(w)?1024u:0u);
}
// roadmap-4k160 800: once the return has closed and drained the presentation again, take a FRESH settled snapshot for
// the same owner; the rest of the return validates against it exactly as the forward validated against the first one.
bool hdmiBuffersRecapture(uint32_t token,uint64_t deadline_us){
 if(gHdmiBuffersToken!=token)return false;
 if(dpOneDisplay())return gHdmiLease.ready(token);   // 852 (H2)
 HdmiBufferReader reader{token};if(!reader.guard())return false;
 return n48hdmibuffers::capture(reader,gHdmiBuffers,deadline_us);
}

// Internal mode coordinator hooks; no user-client selector exposes these.
// Caller serializes owner/recovery and waits for ready OUTSIDE other locks.
bool hdmiWriterEnter() { return gHdmiLease.enter(); }
void hdmiWriterLeave() { gHdmiLease.leave(); }
// Reserve the SAME token/mailbox without blocking any presentation. Only the
// DP query phase uses this; ordinary HDMI modesets still reserve+close below.
uint32_t hdmiLeaseReserve() {
 const uint32_t token=gHdmiLease.reserve();
 if(!token){N48LOG("HDMI lease refused: admission reservation");return 0;}
 if(!amdgpu::dal_hdmi_acquire(token)){N48LOG("HDMI lease refused: DAL ownership token %u",token);gHdmiLease.cancel_before_mutation(token);return 0;}
 return token;
}
bool hdmiLeaseClose(uint32_t token) {
 return amdgpu::dal_hdmi_owned(token)&&gHdmiLease.close_reserved(token);
}
bool hdmiLeaseKeepOpen(uint32_t token) {
 // Only an unmutated reservation can reach this path. It retains mailbox
 // quarantine; it does not resume a paused producer or restore any mode.
 return amdgpu::dal_hdmi_owned(token)&&gHdmiLease.keep_open_before_mutation(token);
}
uint32_t hdmiLeaseBegin() {
 const uint32_t token=hdmiLeaseReserve();
 if(!token)return 0;
 if(!hdmiLeaseClose(token)){hdmiLeaseCancel(token);return 0;}
 return token;
}
bool hdmiLeaseReady(uint32_t token) {
 return gHdmiLease.ready(token)&&amdgpu::dal_hdmi_owned(token)&&
  !__atomic_load_n(&gMt.busy,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE)&&!n48mt::ld(gMt.launching);
}
bool hdmiLeaseMutating(uint32_t token) { return hdmiLeaseReady(token) && hdmiBuffersValidate(token) && gHdmiLease.mark_mutating(token); }
bool hdmiLeaseCancel(uint32_t token) {
 if(!amdgpu::dal_hdmi_owned(token)||!gHdmiLease.cancel_before_mutation(token))return false;
 return amdgpu::dal_hdmi_release(token);
}
// roadmap-4k160 Option A: single HDMI/DAL owner for the boot. The token is
// published only by the pre-desktop DP160 hold after it retained the owner
// with presentation open; until then every helper below is inactive.
static uint32_t gPreholdToken, gPreholdPublished, gPreholdDead;
static n48preown::View preholdView() {
 n48preown::View v{};
 v.published=__atomic_load_n(&gPreholdPublished,__ATOMIC_ACQUIRE)!=0;
 v.dead=__atomic_load_n(&gPreholdDead,__ATOMIC_ACQUIRE)!=0;
 v.token=__atomic_load_n(&gPreholdToken,__ATOMIC_ACQUIRE);
 v.gateOwner=gHdmiLease.owns(v.token);v.gateOpen=!gHdmiLease.blocked();
 v.dalOwned=amdgpu::dal_hdmi_owned(v.token);
 return v;
}
bool hdmiPreholdPublish(uint32_t token) {
 if(!token||!gHdmiLease.owns(token)||gHdmiLease.blocked()||!amdgpu::dal_hdmi_owned(token))return false;
 uint32_t none=0;
 if(!__atomic_compare_exchange_n(&gPreholdToken,&none,token,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
 __atomic_store_n(&gPreholdPublished,1u,__ATOMIC_RELEASE);
 N48LOG("prehold: owner token %u published; HDMI/DP160 trials adopt it (Option A)",token);
 return true;
}
namespace {
struct PreholdKextEnv {
 n48preown::View view(){return preholdView();}
 uint32_t beginNormal(){return hdmiLeaseBegin();}
 bool close(uint32_t t){return gHdmiLease.close_reserved(t);}
 bool ready(uint32_t t){return hdmiLeaseReady(t);}
 bool buffersOk(uint32_t t){return hdmiBuffersValidate(t);}
 void touch(){if(gSXLock[2]){IOLockLock(gSXLock[2]);gSX[2].lastActivityNs=::now_ns();IOLockUnlock(gSXLock[2]);}}
 bool handoff(uint32_t t){const bool ok=gHdmiLease.handoff_verified(t,true);if(ok)hdmiBuffersForget(t);return ok;}
 bool keepOpen(uint32_t t){const bool ok=gHdmiLease.keep_open_before_mutation(t);if(ok)hdmiBuffersForget(t);return ok;}
 bool dalOwned(uint32_t t){return amdgpu::dal_hdmi_owned(t);}
 uint32_t published(){return __atomic_load_n(&gPreholdPublished,__ATOMIC_ACQUIRE)?__atomic_load_n(&gPreholdToken,__ATOMIC_ACQUIRE):0u;}
 void markDead(){__atomic_store_n(&gPreholdDead,1u,__ATOMIC_RELEASE);N48LOG("prehold: owner retired; barrier retained, no later adoption");}
 void refused(const n48preown::View&v){N48LOG("HDMI lease refused: prehold owner %u published=%u dead=%u gate=%u/%u dal=%u",v.token,v.published,v.dead,v.gateOwner,v.gateOpen,v.dalOwned);}
};
}
uint32_t hdmiPreholdAdoptable() {
 // CPU-only: the published owner token when a trial may adopt it now, else 0.
 const auto v=preholdView();
 return n48preown::begin(v)==n48preown::Mode::Adopt?v.token:0u;
}
void hdmiPreholdRetire() {PreholdKextEnv e;e.markDead();}
uint32_t hdmiLeaseBeginForTrial(bool *adopted) {PreholdKextEnv e;return n48preown::beginForTrial(e,adopted);}
bool hdmiLeaseEndAdopted(uint32_t token, bool verified, bool mutationAttempted) {
 PreholdKextEnv e;return n48preown::endAdopted(e,token,verified,mutationAttempted);
}

bool hdmiLeaseFinish(uint32_t token, bool verified) {
	if (!verified || !hdmiLeaseReady(token) || !hdmiBuffersValidate(token)) return false;
	// Do not let the legacy idle timer immediately undo a verified mode handoff.
	if (gSXLock[2]) { IOLockLock(gSXLock[2]); gSX[2].lastActivityNs=::now_ns(); IOLockUnlock(gSXLock[2]); }
	if(!gHdmiLease.finish(token,true))return false;
	return amdgpu::dal_hdmi_release(token);
}

void dpltHdmiTouch() { if (gSXLock[2]) { IOLockLock(gSXLock[2]); gSX[2].lastActivityNs=::now_ns(); IOLockUnlock(gSXLock[2]); } }

uint32_t scanXGeneration(uint32_t inst) { return (inst == 1u || inst == 2u) ? gSX[inst].gen : 0u; }
uint32_t scanXGpuHeld(uint32_t inst) {
	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || !sx_latched_inst(inst) || gSXLock[inst] == nullptr) return 0u;
	IOLockLock(gSXLock[inst]);
	uint32_t code = 0u;
	if (gSX[inst].acquired) { SXEnv env(*d); uint64_t p = 0, e = 0; bool pend = false; (void)n48scanx::read_plane(env, *d, &p, &e, &pend); code = n48scanx::gpu_held_code(true, gSX[inst].tbl, e); }
	IOLockUnlock(gSXLock[inst]);
	return code;
}

// 881 (amd/n48_xreserve_pure.h): the slot size the bundle's scan-out of `inst` will allocate three times, while that instance's plane is HELD
// for a macOS display (fbhold done) and the instance's scan-out is latched on; 0 otherwise. CPU-only.
uint64_t scanXSlotBytes(uint32_t inst) {
	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst || !sx_latched_inst(inst)) return 0ull;
	return __atomic_load_n(&gD2Pl[d2i(inst)].stage, __ATOMIC_ACQUIRE) == N48D2_PL_HELD ? d->allocBytes : 0ull;
}
// out: [0] A [1] extended OTG frame count [2] the M6 table generation [3] 0 (the native client fills the free visible-VRAM figure) [4] the instance's geometry: w | h << 16 | pitchPx << 32 (the bundle cross-checks it against its own constants)
extern volatile uint32_t gScanXRevokeLate;
uint32_t scanXAcquire(uint32_t inst, uint64_t out[5]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
	if (inst == 1u && __atomic_load_n(&gDp2Resizing, __ATOMIC_ACQUIRE)) return n48scan::kBusy;      // 919: the plane is changing size: the bundle asks again shortly
	if (inst == 1u && __atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) != 0u) return n48scan::kBusy;   // option 4 (4c): the 160 Hz engine holds the plane: asked again shortly, as above
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){return n48scan::kBusy;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) return n48scan::kBusy;
	SXEnv env(*d);
	uint64_t o[2] = { 0, 0 };
	uint32_t rc = n48scanx::acquire(env, *d, gSX[inst], o);
	if (rc == n48scan::kOk && inst == 1u && __atomic_load_n(&gDp2Resizing, __ATOMIC_ACQUIRE) && !__atomic_load_n(&gScanXRevokeLate, __ATOMIC_ACQUIRE)) {
		// This Acquire passed the busy check above just before a size change began and took the plane inside it. It is given back at once (A again,
		// marked as taken back) and answered busy: the bundle asks again after the change, against the new geometry, instead of registering slots on a plane
		// that is being reprogrammed (the Register would fail and the bundle would switch the display OFF for good).
		uint64_t r[2] = { 0, 0 };
		(void)n48scanx::restore(env, *d, gSX[inst], "acquired while the plane changes size", 0u, r);
		if (gSXLock[inst]) { IOLockLock(gSXLock[inst]); if (!gSX[inst].acquired) gSX[inst].revoked = true; IOLockUnlock(gSXLock[inst]); }
		N48LOG("scanx: Acquire(instance 1) fell into a size change: given back (A verified %llu), answered busy", (unsigned long long)r[0]);
		rc = n48scan::kBusy;
	}
	// Option 4, stage 6 (fourth hardware trial, 10 Dec 2026): right after the 160 Hz engine paired the plane, the bundle's Acquire was refused on a
	// half's DCHUBP_CNTL (reason 11) and the bundle switched the 4K OFF for the session (the boot's colour bars stayed). A half that has just been
	// started can still carry its LATCHED underflow status (862), or be a frame away from unblanked: neither is "the plane is lost". The bundle is
	// answered busy (it asks again in 200 ms); a latched underflow is cleared once per ask (the 862 strobe). Bounded: after kSxPairRetries asks the
	// refusal stands.
	if (inst == 1u && d->paired) {
		static uint32_t tries = 0;
		if (rc == n48scan::kOk) tries = 0;
		else if (rc == n48scan::kNotReady && gSX[1].lastAcquireWhy == n48scanx::kWhyHubp && tries < 40u) {
			++tries;
			const uint32_t regs[2] = { d->regHubpCntl, d->pHubpCntl };
			uint32_t was[2] = { 0, 0 }, now[2] = { 0, 0 };
			for (unsigned i = 0; i < 2; ++i) {
				was[i] = now[i] = env.rd(regs[i]);
				if (was[i] == 0xFFFFFFFFu || (was[i] & N48D2_HUBP_UNDERFLOW_MASK) == 0u) continue;
				if (!dcn41_allow_write(&gDcn.allow, regs[i], was[i] | 0x80000000u, "sx-pair-ufclear")) continue;
				amdgpu::WREG32(*gDcn.dev, regs[i], was[i] | 0x80000000u);
				dcn_udelay(nullptr, 50);
				amdgpu::WREG32(*gDcn.dev, regs[i], env.rd(regs[i]) & ~0x80000000u);
				now[i] = env.rd(regs[i]);
			}
			if (tries <= 6u || !(tries & 7u))
				N48LOG("scanx: Acquire(instance 1, paired) not ready on a half's DCHUBP_CNTL (ask %u): HUBP%u %#x -> %#x, HUBP%u %#x -> %#x: answered busy", tries,
				       (unsigned)d->otgInst, was[0], now[0], (unsigned)d->pInst, was[1], now[1]);
			rc = n48scan::kBusy;
		}
	}
	if (rc == n48scan::kOk && inst == 2u) firstFaultArm(0,n48firstfault::FirstAcquire);
	if (rc == n48scan::kOk) { out[0] = o[0]; out[1] = o[1]; out[2] = (uint64_t)n48disp_m6_gen(); out[3] = 0ull; out[4] = (uint64_t)d->w | ((uint64_t)d->h << 16) | ((uint64_t)d->pitchPx << 32); }
	return rc;
}
uint32_t scanXRegister(uint32_t inst, bool boVis, uint64_t boMc, uint64_t boSize, uint64_t offset, uint32_t pitchBytes, uint32_t width, uint32_t height, uint32_t format, uint64_t out[2]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){return n48scan::kBusy;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) return n48scan::kBusy;
	if (inst == 1u && __atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) != 0u) return n48scan::kBusy;   // option 4 (4c): no slot while the engine holds the plane
	SXEnv env(*d);
	n48scanx::Excl ex;
	sx_excl_snapshot(inst, &ex);
	const n48scanx::RegIn in { boVis, boMc, boSize, offset, pitchBytes, width, height, format };
	return n48scanx::register_slot(env, *d, gSX[inst], in, ex, out);
}
uint32_t scanXPresent(uint32_t inst, uint64_t slotId, uint64_t flags, uint64_t out[3]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u, true);
	if (!hdmiAdmission) return n48scan::kBusy;
	SXEnv env(*d);
	firstFaultSample(n48firstfault::BeforePresent,inst,slotId,0,0);
	const uint32_t rc=n48scanx::present(env, *d, gSX[inst], slotId, flags, out);
	if (rc == 0u && d->otgInst == 1u) vrr_frame(1u);   // The second DisplayPort display's variable range
	firstFaultSample(n48firstfault::AfterPresent,inst,slotId,rc==0?out[0]:0,rc);
	return rc;
}
uint32_t scanXStatus(uint32_t inst, struct n48n_scan_status *o, uint64_t out[4]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u, true);
	if (!hdmiAdmission) return n48scan::kBusy;
	SXEnv env(*d);
	n48scanx::StatusOut st;
	if (n48m6_latched_on() && n48m6flip_latched_on()) n48disp_m6_flush();   // (R5) the keep-alive flushes a deferred table publish
	const uint32_t rc = n48scanx::status(env, *d, gSX[inst], &st);
	if (rc != n48scan::kOk) return rc;
	bzero(o, sizeof(*o));
	o->acquired = st.acquired; o->flags = st.flags; o->front_slot = st.frontSlot; o->pending_slot = st.pendingSlot;
	o->frame_count = st.frameCount; o->console_mc = st.consoleMc; o->plane_mc = st.planeMc; o->earliest_mc = st.earliestMc;
	o->presents = st.presents; o->latched = st.latched; o->replaced = st.replaced; o->repeats = st.repeats;
	o->vupdates = 0; o->latch_irq = 0; o->latch_poll = st.latchPoll; o->refused = st.refused;          // the HDMI instances are poll-only: no VUPDATE source, no IRQ latches
	o->first_latch_ns = st.firstLatchNs; o->last_latch_ns = st.lastLatchNs;
	o->idle_ms = st.idleMs; o->watchdog_restores = st.wdRestores; o->storm_trips = 0; o->geom_refused = st.geomRefused;
	for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) {
		n48n_scan_slot &sl = o->slot[i];
		sl.mc = st.slot[i].mc; sl.latched_frame = st.slot[i].latchedFrame; sl.used = st.slot[i].used; sl.flags = st.slot[i].flags; sl.presents = st.slot[i].presents; sl.latches = st.slot[i].latches;
	}
	out[0] = (uint64_t)n48disp_m6_gen(); out[1] = st.reuseInuseRefused; out[2] = st.restores | (st.restoreFailures << 32); out[3] = st.writeRefused | (st.writeFailed << 32);
	return n48scan::kOk;
}
uint32_t scanXRelease(uint32_t inst, const char *why, uint64_t out[2]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || !sx_latched_inst(inst) || gSXLock[inst] == nullptr) { if (out) { out[0] = 1; out[1] = 0; } return 0u; }       // nothing was ever acquired (a latch is OFF, or no Acquire ran): no register, no lock
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){if(out){out[0]=0;out[1]=0;} return n48scan::kBusy;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) { if(out) {out[0]=0;out[1]=0;} return n48scan::kBusy; } // unverified: caller retains/leaks pinned BOs
	SXEnv env(*d);
	return n48scanx::restore(env, *d, gSX[inst], why, 0u, out);
}
// 919 (resolution change): take instance `inst` back from the bundle before its plane changes size: the restore of A, then every later Present answers
// kRevoked until the bundle acquires again. Returns 1 when the plane is on A (or nothing was acquired), 0 when the restore did not verify.
volatile uint32_t gScanXRevokeLate = 0;   // NVRAM navi48-norevokemark=1 = the order before 0.1.124 (the mark after the restore, no give-back in Acquire)
void scanXSetRevokeLate(bool late) { __atomic_store_n(&gScanXRevokeLate, late ? 1u : 0u, __ATOMIC_RELEASE); }
uint32_t scanXRevoke(uint32_t inst) {
// VCN55-BEGIN
 if(inst==1u&&vcn55Pipe1Retained()){n48vcn50::requestFault(uint32_t(n48vcnrt::Code::Owner));return 0;}
// VCN55-END
	uint64_t o[2] = { 0, 0 };
	// The mark is set BEFORE the restore begins (under the instance's lock), so no Status or Present of the bundle can see the restore, or the moment after it,
	// without the mark (navi48_scanx_flow.h: status / present). An Acquire that was already past its busy check and took the plane meanwhile is marked after the release.
	bool was = false; uint64_t acq0 = 0;
	const bool have = inst <= 2u && gSXLock[inst] != nullptr;
	const bool late = __atomic_load_n(&gScanXRevokeLate, __ATOMIC_ACQUIRE) != 0u;
	if (have) { IOLockLock(gSXLock[inst]); was = gSX[inst].acquired; acq0 = gSX[inst].acquires; if (was && !late) gSX[inst].revoked = true; IOLockUnlock(gSXLock[inst]); }
	const uint32_t rc = scanXRelease(inst, "the plane changes size (resolution change)", o);
	if (have) { IOLockLock(gSXLock[inst]); if (!late && !was && gSX[inst].acquires != acq0 && !gSX[inst].acquired) was = true; if (was) gSX[inst].revoked = true; IOLockUnlock(gSXLock[inst]); }
	N48LOG("scanx: instance %u taken back for a size change (was acquired %u): rc %#x, A verified %llu, plane MC %#llx", inst, was ? 1u : 0u, rc, (unsigned long long)o[0], (unsigned long long)o[1]);
	return rc == 0u && o[0] == 1u ? 1u : 0u;
}
// ---- Option 4, stage 4c: instance 1 as the 160 Hz engine's producer (rules: navi48_dp2_engine_producer_pure.h) --------------------------------------
// ---- Stage 6 (10 Dec 2026, the owner: "the screen stays dark too long at a rate change") --------------------------------------------------------------
// While the engine holds the plane the display scans surface A, which is black: about 2.5 s for a round, 3.7 s for a return, both for a change
// between two high rates, and then until WindowServer draws its next frame (the bundle asks for the plane back only with a frame: 5 s more
// were measured on an idle desktop). The main display's engine shows a frozen copy of the desktop instead; the same here: right before a
// take-back the frame the plane shows is copied into A (one SDMA copy of the 3840x2160 slot), so the picture stays (frozen) through the
// round and until the first new frame. Only the link's own retraining is dark then.
// A must not keep that picture: a plane that goes back to A later (WindowServer gone, the login window) would show an old desktop. A watcher
// makes A black again once the bundle presents its own slots. Until then A is what the display shows, and it is the desktop as it was (an
// idle desktop draws no frame: blacking A on a timer would turn an idle screen black).
// Boot-arg navi48-d2freeze=0 turns the copy off (a black A through the round, as before).
static volatile uint32_t gSxFrozen = 0;          // A holds a desktop frame (1) / the watcher thread is running (bit 1)
constexpr uint32_t kFreezeStepMs = 500u;
constexpr uint64_t kSxFreezeBytes = (uint64_t)n48eprod::kW * 4u * n48eprod::kH;      // the copy operator's one image size (navi48_dp2_freeze_copy)
static bool sxFreezeOn() { static int k = -1; if (k < 0) { uint32_t v = 1; k = PE_parse_boot_argn("navi48-d2freeze", &v, sizeof(v)) && v == 0u ? 0 : 1; } return k == 1; }
// 0 = not yet (a round holds the plane, or the bundle does not show a slot of its own), 1 = written, 2 = cannot be written.
// The instance lock is held over the write (a few tens of milliseconds, once per round): the next round's copy into A waits for it.
static uint32_t sxFreezeBlackA() {
	if (!gSXLock[1] || !gDcn.dev) return 2u;
	uint32_t rc = 0u;
	IOLockLock(gSXLock[1]);
	const n48scanx::ScanX &x = gSX[1];
	if (__atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) == 0u && x.acquired && !x.restoring && !x.wantRestore && x.tbl.front != n48scan::kNoSlot) {
		const uint64_t A = x.bufA, base = gDcn.dev->vramMcBase, bytes = kSxFreezeBytes;
		if (A < base || A - base > gDcn.dev->bar0Size || bytes > gDcn.dev->bar0Size - (A - base)) rc = 2u;
		else { amdgpu::bar0_memset_vram(*gDcn.dev, A - base, 0xFF000000u, bytes); amdgpu::amdgpu_hdp_flush(*gDcn.dev); rc = 1u; }
	}
	IOLockUnlock(gSXLock[1]);
	return rc;
}
static void sxFreezeWatch(void *, wait_result_t) {
	uint32_t rc = 0u;
	while (rc == 0u) { IOSleep(kFreezeStepMs); rc = sxFreezeBlackA(); }
	N48LOG("DP2 engine producer: surface A black again (the bundle presents its own frames): %s", rc == 1u ? "done" : "NOT written");
	__atomic_store_n(&gSxFrozen, 0u, __ATOMIC_RELEASE);
	thread_terminate(current_thread());
}
// Right before a take-back: the frame the bundle shows now -> A. Nothing happens when the plane is not the bundle's or does not show one of its slots.
static void sxEngineFreeze(const char *when) {
	if (!sxFreezeOn() || !gSXLock[1]) return;
	const n48scanx::XDesc d = gSXDescA;
	SXEnv env(d);
	uint64_t prog = 0, early = 0, A = 0, src = 0; bool pend = true;
	Navi48DpSnapshotCopyReport r{};
	bool ok = false;
	const uint64_t t0 = ::now_ns();
	IOLockLock(gSXLock[1]);      // held over the copy: no Present changes the shown slot meanwhile (a few milliseconds)
	const n48scanx::ScanX &x = gSX[1];
	A = x.bufA;
	if (x.acquired && !x.restoring && !x.wantRestore && x.width == n48eprod::kW && x.height == n48eprod::kH && x.pitchPx == n48eprod::kW &&
	    n48scanx::read_plane(env, d, &prog, &early, &pend))
		for (uint32_t i = 0; i < n48scan::kMaxSlots; ++i)
			if (x.tbl.s[i].used && x.tbl.s[i].mc == prog && x.tbl.s[i].bytes >= kSxFreezeBytes) src = prog;
	if (src != 0u && A != 0u && A != src) ok = navi48_dp2_freeze_copy(src, A, t0 + 200000000ull, &r);
	IOLockUnlock(gSXLock[1]);
	N48LOG("DP2 engine producer: frame for the %s: plane %#llx (pending %u) -> A %#llx: %s (status %u attempted %u completed %u, %llu us)", when,
	       (unsigned long long)prog, pend ? 1u : 0u, (unsigned long long)A, ok ? "copied" : src ? "NOT copied (A stays as it is)" : "no slot on the plane (nothing copied)",
	       (unsigned)r.status, (unsigned)r.attempted, (unsigned)r.completed, (unsigned long long)((::now_ns() - t0) / 1000ull));
	if (!r.attempted) return;      // nothing was written to A
	if (__atomic_exchange_n(&gSxFrozen, 1u, __ATOMIC_ACQ_REL) == 0u) {      // one watcher at a time; a running one sees the next round's hold
		thread_t th = nullptr;
		if (kernel_thread_start(&sxFreezeWatch, nullptr, &th) == KERN_SUCCESS) thread_deallocate(th);
		else { __atomic_store_n(&gSxFrozen, 0u, __ATOMIC_RELEASE); N48LOG("DP2 engine producer: no watcher thread: surface A keeps the frame until the next round"); }
	}
}
// Take instance 1 back for a round (the 919 take-back, then the hold that keeps the bundle out) and judge the surface the engine will scan:
// buffer A on HUBP1, the single 60 Hz plane. *a / *alloc = A and its allocation. false = no surface (the hold stays: the caller releases it).
bool sxEngineTakeBack(uint64_t *a, uint64_t *alloc, uint32_t *why) {
	if (!a || !alloc || !why) return false;
	*a = 0u; *alloc = 0u; *why = (uint32_t)n48eprod::Why::Dead;
	if (!gSXLock[1]) return false;
	__atomic_store_n(&gSxEngineHold, 1u, __ATOMIC_RELEASE);          // before the take-back: no Acquire slips in between
	sxEngineFreeze("round");
	if (scanXRevoke(1u) != 1u) { N48LOG("DP2 engine producer: instance 1 could not be taken back (A not verified)"); return false; }
	const n48scanx::XDesc &d = gSXDescA;
	IOLockLock(gSXLock[1]);
	const bool held = !d.paired && !gSX[1].acquired && !gSX[1].restoring;
	IOLockUnlock(gSXLock[1]);
	if (!held) { N48LOG("DP2 engine producer: instance 1 still held (paired %u)", d.paired ? 1u : 0u); return false; }
	SXEnv env(d);
	n48scanx::Geom g{}; n48scanx::read_geom(env, d, &g);
	uint64_t prog = 0, early = 0; bool pend = true;
	const bool rd = n48scanx::read_plane(env, d, &prog, &early, &pend);
	const uint32_t vmid = env.rd(d.regVmid), ctl = env.rd(d.regSurfControl), vps = env.rd(d.regViewStart);
	const n48eprod::Plane p{ g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc, vmid & 0xFu, (ctl & 1u) != 0u, vps,
	                         gDcn.d.hubp_power_gated[1] != 0, pend, !rd || vmid == 0xFFFFFFFFu, prog, early };
	const uint64_t A = env.d2_mc(0);
	const n48eprod::Why w = n48eprod::surface(p, A, d.allocBytes);
	*why = (uint32_t)w;
	N48LOG("DP2 engine producer: instance 1 taken back; HUBP1 %ux%u pitch %u fmt %u, plane %#llx earliest %#llx pending %u, A %#llx (%llu bytes): %s",
	       g.w, g.h, g.pitchPx, g.fmt, (unsigned long long)prog, (unsigned long long)early, pend ? 1u : 0u, (unsigned long long)A,
	       (unsigned long long)d.allocBytes, w == n48eprod::Why::Ok ? "the engine's surface" : "REFUSED");
	if (w != n48eprod::Why::Ok) return false;
	*a = A; *alloc = d.allocBytes;
	return true;
}
// Instance 1's descriptor single <-> paired (HUBP1 + HUBP3 under OTG1's lock), only while the bundle does not hold the plane.
bool sxEnginePaired(bool on) {
	if (!gSXLock[1]) return false;
	if (__atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) != 0u) return false;
	IOLockLock(gSXLock[1]);
	const bool ok = n48eprod::desc_change_ok(gSX[1].acquired, gSX[1].restoring);
	if (ok && on != gSXDescA.paired) {
		n48scanx::XDesc single = gSXDescA;
		single.paired = false; single.pInst = 0u;
		single.pSurfConfig = single.pTiling = single.pViewStart = single.pViewDim = single.pHubpCntl = single.pPitch = single.pVmid = 0u;
		single.pAddr = single.pAddrHigh = single.pSurfControl = single.pFlipControl = single.pEarlyLo = single.pEarlyHi = 0u;
		gSXDescA = on ? n48scanx::desc_paired(single, 3u) : single;
	}
	IOLockUnlock(gSXLock[1]);
	__atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE);
	N48LOG("DP2 engine producer: instance 1's descriptor %s: %s", on ? "PAIRED (HUBP1 + HUBP3, OTG1's lock)" : "single (HUBP1)", ok ? "done" : "REFUSED (the bundle holds the plane)");
	return ok;
}
// The bundle may acquire instance 1 again (through the descriptor in force).
void sxEngineRelease() { __atomic_store_n(&gSxEngineHold, 0u, __ATOMIC_RELEASE); }
bool sxEngineHeld() { return __atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) != 0u; }
bool sxEngineAcquired() {
	if (!gSXLock[1]) return true;                                    // unknown = held by someone: never "free"
	IOLockLock(gSXLock[1]); const bool a = gSX[1].acquired || gSX[1].restoring; IOLockUnlock(gSXLock[1]);
	return a;
}
// The return: the hold again and the take-back of the PAIRED plane (the restore writes A into both halves under OTG1's lock).
bool sxEngineRetake() {
	if (!gSXLock[1]) return false;
	__atomic_store_n(&gSxEngineHold, 1u, __ATOMIC_RELEASE);
	sxEngineFreeze("return to 60 Hz");
	const bool ok = scanXRevoke(1u) == 1u && !sxEngineAcquired();
	N48LOG("DP2 engine producer: the paired plane taken back for the return to 60 Hz: %s", ok ? "on A" : "NOT verified (the hold stays)");
	return ok;
}
// After the engine's 60 Hz restore: HUBP1 ALONE scans `a` (read from the hardware, not from the descriptor), nothing pending, fetched.
bool sxEngineSingleOn(uint64_t a) {
	if (a == 0u || gDcn.d.hubp_power_gated[1]) return false;
	gDcn.d.hubp_request_addr[1] = a; gDcn.d.hubp_request_valid[1] = 1;   // the restore wrote HUBP1 with checked IO: associate the expected address (as resume_single does)
	bool pending = true; uint64_t early = 0, cur = 0;
	const bool ok = dcn41_hubp_is_flip_pending(&gDcn.d, 1u, &pending, &early) == DCN41_OK && dcn41_hubp_read_primary_addr(&gDcn.d, 1u, &cur) == DCN41_OK &&
	                !pending && cur == a && early == a;
	const uint32_t dim = gDcn.d.rreg(gDcn.d.cookie, gSXDescA.regViewDim);
	const bool whole = (dim & 0xFFFFu) == n48eprod::kW && ((dim >> 16) & 0xFFFFu) == n48eprod::kH;     // one pipe shows the whole 3840 again
	N48LOG("DP2 engine producer: HUBP1 alone after the return: plane %#llx earliest %#llx pending %u viewport %#x: %s", (unsigned long long)cur,
	       (unsigned long long)early, pending ? 1u : 0u, dim, ok && whole ? "on A" : "NOT the single plane");
	return ok && whole;
}
uint32_t scanXBoGone(uint32_t inst, uint32_t pinMask, uint32_t pinGen, bool alwaysFull, uint64_t *out) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return 2u;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || !sx_latched_inst(inst) || gSXLock[inst] == nullptr) return 0u;
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){if(out){out[0]=0;out[1]=0;} return 2u;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) { if(out) {out[0]=0;out[1]=0;} return 2u; } // unverified: caller retains/leaks pinned BOs
	SXEnv env(*d);
	return n48scanx::bo_gone(env, *d, gSX[inst], pinMask, pinGen, alwaysFull, out);
}
// instance 0's Register asks this under gScan.lock (latches m6 + m6flip ON): does [mc, mc + bytes) overlap an HDMI display's A, B or a registered slot? One display's lock at a time, never together.
bool scanXClash(uint64_t mc, uint64_t bytes) {
	if (!sx_latched() || bytes == 0ull) return false;
	bool clash = false;
	for (uint32_t inst = 1u; inst <= 2u; inst++) {
		const n48scanx::XDesc *d = sx_desc(inst);
		if (d == nullptr || !sx_latched_inst(inst)) continue;        // instance 1 only with navi48-m6flip1: with it OFF this is 0.0.661's check exactly
		if (__atomic_load_n(&gD2Pl[d->d2idx].stage, __ATOMIC_ACQUIRE) != N48D2_PL_NONE) {
			const uint64_t sb = sx_pair_bytes(inst);
			for (uint32_t i = 0; i < 2u; i++) if (gD2Pl[d->d2idx].mc[i] != 0ull && n48scan::ranges_overlap(mc, bytes, gD2Pl[d->d2idx].mc[i], sb)) clash = true;
		}
		IOLock *l = gSXLock[inst];
		if (l != nullptr) {
			IOLockLock(l);
			for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) if (gSX[inst].tbl.s[i].used && n48scan::ranges_overlap(mc, bytes, gSX[inst].tbl.s[i].mc, gSX[inst].tbl.s[i].bytes)) clash = true;
			IOLockUnlock(l);
		}
	}
	return clash;
}
void scanXShutdown() {
	for (uint32_t inst = 1u; inst <= 2u; inst++) {
		if (gSXLock[inst] == nullptr) continue;
		uint64_t r[2] = { 1, 0 };
		(void)scanXRelease(inst, "kext stop", r);
		for (uint32_t i = 0; i < 2000u && __atomic_load_n(&gSX[inst].watchdogAlive, __ATOMIC_ACQUIRE) != 0u; i++) /*nolock*/ IOSleep(1);
		if (__atomic_load_n(&gSX[inst].watchdogAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("scanx: kext stop: the instance-%u watchdog thread is still alive after 2 s", inst);
	}
}

// accel `m6xstat [page]` (action 107): READ-ONLY. The argument is page | instance << 8 (instance 0 = the default, 2 = the monitor B; 1 = the monitor A). Page 0 the state and counters, page 1 the slots, the refusal counters and the writer's record, page 2 the live
// HUBPn / OTGn registers (the run kit's per-minute health read: underflow, ODMn bit 10, the VM fault, FLIP_PENDING, EARLIESTn). With a latch OFF only v[0] bits 0..1 / 11 (the latch words) are filled and NOTHING is read.
// v[0] bit 11: navi48-m6flip1 latched, bits 12..13: the instance reported.
uint32_t scanXReport(uint64_t arg, uint64_t *v, unsigned n) {
	if (!v || n < 13u) return n48scan::kBadArg;
	for (unsigned i = 0; i < 13u; i++) v[i] = 0ull;
	const uint64_t page = arg & 0xFFull;
	uint32_t inst = (uint32_t)((arg >> 8) & 0xFFull);
	if (inst == 0u) inst = 2u;
	const n48scanx::XDesc *d = sx_desc(inst);
	const bool l1 = n48m6_latched_on(), l2 = n48m6flip_latched_on(), l3 = n48m6flip1_latched_on();
	v[0] = (l1 ? 1ull : 0ull) | (l2 ? 2ull : 0ull) | (l3 ? (1ull << 11) : 0ull) | ((uint64_t)(inst & 3u) << 12);
	if (d == nullptr || (arg >> 16) != 0ull || page > 2ull) return n48scan::kBadArg;
	if (!l1 || !l2 || (inst == 1u && !l3)) return n48scan::kOk;
	SXEnv env(*d);
	if (page == 2ull) {
		if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return n48scan::kNotReady;
		v[0] |= 4ull;
		v[1] = (uint64_t)env.rd(d->regHubpCntl) | ((uint64_t)env.rd(d->regVmFault) << 32);
		v[2] = (uint64_t)env.rd(d->regOdmGlobal) | ((uint64_t)env.rd(d->regOtgFrame) << 32);
		v[3] = (uint64_t)env.rd(d->regFlipControl) | ((uint64_t)env.rd(d->regViewDim) << 32);
		v[4] = (uint64_t)env.rd(d->regAddr) | ((uint64_t)env.rd(d->regAddrHigh) << 32);
		v[5] = (uint64_t)env.rd(d->regEarlyLo) | ((uint64_t)env.rd(d->regEarlyHi) << 32);
		v[6] = (uint64_t)env.rd(d->regPitch) | ((uint64_t)env.rd(d->regSurfConfig) << 32);
		v[7] = (uint64_t)env.rd(d->regSurfControl) | ((uint64_t)env.rd(d->regVmid) << 32);
		v[8] = (uint64_t)env.rd(d->regOtgControl);
		v[9] = (uint64_t)gD2Pl[d->d2idx].stage | ((uint64_t)gD2Pl[d->d2idx].cur << 8) | ((uint64_t)(amdgpu::n1c_d2_pinned(inst) ? 1u : 0u) << 16);
		v[10] = gD2Pl[d->d2idx].mc[0]; v[11] = gD2Pl[d->d2idx].mc[1];
		return n48scan::kOk;
	}
	if (gSXLock[inst] == nullptr) return n48scan::kOk;     // nothing was ever acquired
	IOLockLock(gSXLock[inst]);
	const n48scanx::ScanX &x = gSX[inst];
	if (page == 0ull) {
		v[0] |= (x.acquired ? 4ull : 0ull) | (x.restoring ? 8ull : 0ull) | (x.wantRestore ? 16ull : 0ull) | (x.restoreFailed ? 32ull : 0ull) | (x.haveConsole ? 64ull : 0ull);
		if (x.acquired) { uint64_t pp = 0, ee = 0; bool pd = false; (void)n48scanx::read_plane(env, *d, &pp, &ee, &pd); v[0] |= (uint64_t)n48scanx::gpu_held_code(true, x.tbl, ee) << 8; }      // bits 8..10: GPU-held code (0 not, 1..3 slot k+1 is fetched, 4 not a slot)
		v[1] = (uint64_t)x.gen | (x.acquires << 32);
		v[2] = x.bufA; v[3] = x.bufB;
		v[4] = x.tbl.presents | (x.tbl.latched << 32);
		v[5] = x.tbl.replaced | (x.refused << 32);
		v[6] = x.latchPoll | (x.reuseInuseRefused << 32);
		v[7] = x.wdRestores | (x.restores << 32);
		v[8] = x.restoreFailures | (x.acquireRefused << 32);
		v[9] = (uint64_t)x.lastAcquireWhy | ((uint64_t)n48disp_m6_gen() << 32);
		v[10] = x.lastActivityNs ? (::now_ns() - x.lastActivityNs) / 1000000ull : 0ull;
		v[11] = x.lastRestoreUs; v[12] = x.lastWritten;
	} else {
		for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) { v[1 + i] = x.tbl.s[i].used ? x.tbl.s[i].mc : 0ull; v[4 + i] = (uint64_t)x.tbl.s[i].presents | ((uint64_t)x.tbl.s[i].latches << 32); }
		v[7] = x.writeRefused | (x.writeFailed << 32);
		v[8] = x.untaggedRefused | (x.geomRefused << 32);
		v[9] = x.firstLatchNs; v[10] = x.lastLatchNs;
		v[11] = (uint64_t)(x.tbl.front == n48scan::kNoSlot ? 0xFFFFFFFFu : n48scanx::id_of(*d, x.tbl.front)) | ((uint64_t)(x.tbl.pendActive ? n48scanx::id_of(*d, x.tbl.pendSlot) : 0xFFFFFFFFu) << 32);
		v[12] = x.lastWritten;
	}
	IOLockUnlock(gSXLock[inst]);
	return n48scan::kOk;
}

// Verb 109 `ufclear <0|2|both> [dry]` (dcn/navi48_ufclear_pure.h, host test tests/native_ufclear_test.cpp). Clears the sticky OPTC underflow flag of ODM0 / ODM2
// ONCE so a read-only watch can time the next underflow. Single flight under gD2Busy (it excludes disp2, which clears ODM2 itself); refused while a mode trial is
// busy (gMt.busy: the trial owns ODM0's detector). Each write: n48uf::write_allowed (two addresses, bit 12 only) inside run(), then dcn_wreg (the DCN allowlist).
namespace {
struct UfKextEnv {
	bool device() { return __atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) && gDcn.dev; }
	bool d2_try_busy() { return __atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) == 0u; }
	void d2_release() { __atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE); }
	bool trial_busy() { return __atomic_load_n(&gMt.busy, __ATOMIC_ACQUIRE) != 0u; }
	bool dp_busy() { return scanDpHoldBlocksStop() || __atomic_load_n(&gDpLtBusy, __ATOMIC_ACQUIRE) != 0u || gDpTransport.touched; }
	uint32_t rd(uint32_t abs) { return dcn_rreg(&gDcn, abs); }
	void wr(uint32_t abs, uint32_t v) { dcn_wreg(&gDcn, abs, v); }
};
}  // namespace
uint32_t ufClear(uint64_t arg, uint64_t *out, unsigned outCount) {
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { n48uf::Result r={}; r.status=n48uf::kBusy; n48uf::fill(r,out,outCount); return r.status; }

	UfKextEnv env;
	const n48uf::Result r = n48uf::run(env, arg);
	n48uf::fill(r, out, outCount);
	N48LOG("ufclear: arg %#llx -> status %u (%s); main %u/%u", (unsigned long long)arg, r.status, n48uf::status_name(r.status), r.mainH & 0x7FFFu, r.mainV & 0x7FFFu);
	for (unsigned i = 0; i < r.nTargets; i++)
		N48LOG("ufclear: %#06x before %#010x written %#010x after %#010x (wrote %u, strobe written back %u)", r.t[i].abs, r.t[i].before, r.t[i].written, r.t[i].after,
		       r.t[i].wrote ? 1u : 0u, r.t[i].rewrote ? 1u : 0u);
	return r.status;
}

// Login-window HDMI trial only (navi48_hdmi_trial144.inc, stage "boot-latch"). The caller holds the
// drained HDMI lease and a captured buffer snapshot. Clean HUBP0: no write. Exactly the known sticky
// boot underflow: ONE ufclear hubp0 (n48uf::run, its own guards + the DCN allowlist), at most once
// per boot, then HUBP0 must read clean. Anything else: refuse with no write. The strict hdmiMeasure
// health rule runs afterwards unchanged, so a recurring underflow still refuses the trial.
bool hdmiTrialBootLatch(uint32_t token) {
	if (!hdmiLeaseReady(token) || !hdmiBuffersValidate(token)) return false;
	const uint32_t v = dcn_rreg(&gDcn, n48uf::kHubp0);
	const auto verdict = n48hdmilatch::classify(v);
	if (verdict == n48hdmilatch::Verdict::Clean) return true;
	static uint32_t spent = 0;
	if (verdict != n48hdmilatch::Verdict::KnownLatch || __atomic_exchange_n(&spent, 1u, __ATOMIC_ACQ_REL)) {
		N48LOG("HDMI trial boot-latch refused: HUBP0 %#010x verdict %u spent %u", v, (unsigned)verdict, (unsigned)__atomic_load_n(&spent, __ATOMIC_ACQUIRE));
		return false;
	}
	UfKextEnv env;
	const n48uf::Result r = n48uf::run(env, n48uf::kArgHubp0);
	const uint32_t after = dcn_rreg(&gDcn, n48uf::kHubp0);
	N48LOG("HDMI trial boot-latch: HUBP0 before %#010x -> ufclear status %u (%s) after %#010x", v, r.status, n48uf::status_name(r.status), after);
	return r.status == n48uf::kOk && n48hdmilatch::classify(after) == n48hdmilatch::Verdict::Clean &&
	       hdmiLeaseReady(token) && hdmiBuffersValidate(token);
}

// VCN43-BEGIN
#include "../amd/vcn_runtime_dcn.inc"
// VCN50-BEGIN
#include "../amd/vcn50_dcn.inc"
#include "navi48_vcn_yield.inc"   // hp5: the hot-plug watcher asks a VCN bracket for the display lock
// VCN50-END
// VCN43-END
// HDMI47-BEGIN
#include "navi48_hdmiretime.inc"
// HDMI47-END
}  // namespace n48dcn

#include "navi48_display_ownership.inc"

#include "navi48_ownership_diag.inc"

#include "navi48_owned_clock_diag.inc"
