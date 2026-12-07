//
//  Navi48UserClientABI.h — the kernel/userspace contract for Navi48Bringup.
//
//  Included by BOTH the kext (src/Navi48UserClient.cpp) and the userspace
//  harness (tools/pc/navi48test.c), so there is exactly one definition of
//  every selector and struct. Plain C, no IOKit types.
//
//  Stability: none. This is a bring-up interface for our own test tool; the
//  selector numbers change whenever it is convenient. The real accelerator
//  interface (Phase 4) is a different, Apple-shaped thing entirely.
//
#ifndef Navi48UserClientABI_h
#define Navi48UserClientABI_h

#include <stdint.h>
#include "Navi48LiveTelemetryABI.h"
#include "Navi48Dp160TrialABI.h"
#include "Navi48OwnershipABI.h"
#include "Navi48OwnedClockABI.h"

#define NAVI48_UC_SERVICE_NAME "Navi48Bringup"
#define NAVI48_UC_ABI_VERSION  6u

enum Navi48Selector {
    kNavi48SelGetInfo     = 0,   // out struct Navi48Info
    kNavi48SelAllocVRAM   = 1,   // in: size, align[, flags]  out: gpu_va, handle
    kNavi48SelFreeVRAM    = 2,   // in: handle
    kNavi48SelWriteVRAM   = 3,   // in: gpu_va + struct bytes
    kNavi48SelReadVRAM    = 4,   // in: gpu_va, len        out struct bytes
    kNavi48SelSubmitIB    = 5,   // in: gpu_va, len_dw, vmid  out: fence
    kNavi48SelWaitFence   = 6,   // in: fence, timeout_us  out: observed, elapsed_us
    kNavi48SelRegRead     = 7,   // in: absolute dword     out: value
    kNavi48SelSelfTest    = 8,   // in struct Navi48SelfTestIn, out struct …Out
    kNavi48SelGetCounters = 9,   // out struct Navi48Counters
    kNavi48SelReadLog     = 10,  // in: offset  out struct bytes; out scalar: total
    kNavi48SelMetrics     = 11,  // out struct Navi48Metrics (live PMFW telemetry)
    kNavi48SelPowerState  = 12,  // in: state (0 auto, 1 low, 2 nominal, 3 high, 4 peak)
    // in: action (0 = status only, 1 = fire)
    // out: installed, ttl_total_calls, ttl_first_unsupported_slot
    //
    // Fires the Phase 4 accelerator experiment ON DEMAND rather than at boot.
    // This is a safety property, not a convenience: if Apple's accelerator
    // panics while driving our TTL, an experiment that ran automatically at
    // boot would panic again on the next boot, and again, with nobody at the
    // keyboard to pick a different OpenCore entry. Fired from userspace, a
    // panic costs one reboot and the machine comes back up clean.
    kNavi48SelAccelExperiment = 13,
    //: drop the driver log so a measurement stands alone. n48_log_reset()
    // has existed since the log was written but was never reachable from
    // userspace, so a full buffer silently discarded every NEW line while
    // still reading back complete. That cost fifteen void captures.
    kNavi48SelLogReset        = 14,  // no args
    // 0.0.276: drop the FIRST `upTo` bytes of the driver log - bytes a reader has already copied out -
    // keeping everything appended since. `navi48test logstream` reads, appends to a file, F_FULLFSYNCs, then consumes,
    // so the ring never fills and a panic cannot take the log with it (rule 92).
    // in: upTo   out scalars: bytes still held, total consumed since boot, total bytes dropped while full, overflow flag
    kNavi48SelLogConsume      = 15,
    // 0.0.282: the binary CAPTURE ring (amd/n48cap.h), streamed exactly like the log. ReadCap: in offset, out struct
    // bytes (at most NAVI48_UC_MAX_XFER), out scalar held bytes. CapConsume: in upTo; out held, consumed total, dropped total,
    // records appended total.
    kNavi48SelReadCap         = 16,
    kNavi48SelCapConsume      = 17,
    // build 0.0.542 (apple/scanout_full.h): the capture `accel scanout 9` (`scanout full`) published - its 256-byte header then
    // the whole scanned-out surface. in: offset; out struct bytes (at most NAVI48_UC_MAX_XFER); out scalars: the capture's total
    // bytes (0 = none published), its number this boot. Read-only; `accel scanout 10` frees it. An older kext answers unsupported.
    kNavi48SelReadScanFull    = 18,
    kNavi48SelClockDiag = 19, // no input; fixed raw driver-info capture, once per boot
    kNavi48SelDpmDiag = 20, // fixed query-only DAL diagnostics; no inputs
    // 0.0.673: the one-shot DP 4K120 LINK TEST (dcn/navi48_dp_linktest.inc). in: op (0 status, 1 plan = read-only preconditions,
    // 2 go), magic (go only: n48dplt::kGoMagic); out struct Navi48Dp120Report. Needs boot-arg navi48-dp120-linktest=1. Go writes the
    // display: main 4K120 frozen, HDMI 165 kept, NO 4K60 return in this build - a reboot ends it.
    // 0.0.699 appends op3 + kClockOnlyMagic: clock-only, main60/HDMI165, no display transition.
    kNavi48SelDp120LinkTest = 21,
    // 0.0.681: independent, opt-in PPSMC UCLK descriptor investigation.
    // op0 = cached CPU status, op1 + magic = one fixed four-query sequence.
    // No modeset/policy/clock setter; never called by startup or DP GO.
    kNavi48SelPpsmcUclkProbe = 22,
    // Separate fresh-boot, explicit opt-in COMBO_PPTABLE readback.
    // Scalars: op, magic, offset. op0 CPU report; op1 fixed transfer;
    // op2 CPU cached 4096-byte chunk (offset 0/4096/8192/12288).
    kNavi48SelPpsmcTableProbe = 23,
    // 700: independent late DAL information queries, never a clock/mode setter.
    // op0 cached CPU report; op1 + magic one six-query attempt per boot.
    kNavi48SelLateDalProbe = 24,
    // 716: explicit, root-only fixed TABLE5 sample; no inputs or policy setters.
    kNavi48SelLiveTelemetry = 25,
    kNavi48SelDp160Trial = 26, // separate bounded160->60, explicit opt-in only
    kNavi48SelOwnershipDiagnostic = 27, // op 0 cached; op 1 + magic, once/boot, no SMU
    kNavi48SelOwnedClockDiagnostic = 28, // owned NumOfDisplays ACK -> capability queries; manual once/boot
    kNavi48SelDpCopySelfTest = 29, // roadmap-4k160 E12b: op 0 cached, op 1 + magic: one SDMA copy between two private VRAM buffers, once/boot
    kNavi48SelDpTransportReadiness = 30, // roadmap-4k160 E13: read-only DP transport readiness (identity, rules, DMUB probe); no writes
    kNavi48SelDmubPspLoad = 31, // roadmap-4k160 D2: op 0 cached, op 1 + magic: one PSP LOAD_IP_FW(DMUB) of the DAL DMCUB image; DMCUB untouched
    kNavi48SelDmubBoot = 32, // roadmap-4k160 D3: op 2 plan (read-only), op 1 + magic: start the DAL DMCUB after D2 + one QUERY_FEATURE_CAPS
    kNavi48SelDpTimingKeys = 33, // roadmap-4k160 795: op 0 report, op 1 + magic set, op 2 + magic remove IOFBCurrentPixelClock/Count on RDNA4FB (registry only)
    kNavi48SelDp2 = 34, // roadmap-4k160 853 (C3, M-A): the second DisplayPort link on connector 2 (Navi48Dp2ABI.h): op 0 status, 1 probe, 2 up, 3 down (+ magic)
    kNavi48SelVrr = 37, // 0.1.145: variable refresh experiment on OTG0: op 0 status, op 1 on (minHz, modeHz, seconds 1..120), op 2 off; out 8 scalars
    kNavi48SelCursorTest = 36, // 0.1.134: op 0 = cursor traces in the log; op 1 = a test square on both displays for 1..10 s (hardware cursor planes), then back
    kNavi48SelThermalRead = 35, // roadmap-4k160 885: one temperature / fan reading (Navi48ThermalABI.h); read-only, three firmware messages under the kept DisplayPort owner, at most one a second
    kNavi48SelCount
};

#define NAVI48_LATE_DAL_PROBE_MAGIC UINT64_C(0x4e34384c44414c31)
enum Navi48LateDalReason {
    kN48LateNone=0, kN48LateGate=1, kN48LateDevice=2, kN48LateOwner=3,
    kN48LateModeBusy=4, kN48LateNoLock=5, kN48LateLifetime=6,
    kN48LateEarlyProof=7, kN48LateBootTables=8, kN48LateMailbox=9,
    kN48LateTransport=10, kN48LateFreshBoot=11, kN48LateCleanup=12
};
struct Navi48LateDalMessage {
    uint32_t index, message, param, response, value, writes, sent, fault;
    uint64_t start_us, end_us, serial_before, serial_after;
    uint32_t dal_before[3], dal_after[3], ppsmc_before[3], ppsmc_after[3];
};
struct Navi48LateDalProbe {
    // status:0 idle,1 unsent refusal,2 valid information,3 failed/uncertain.
    // Neither valid information nor an OK response grants clock/modeset authority.
    uint32_t version, size, status, reason, attempted, retained, issued, completed;
    uint32_t collector_fault, cleanup_fault, firmware, interface_version, header;
    uint32_t descriptor, min_mhz, max_mhz;
    uint32_t early_firmware, early_interface, early_header, early_descriptor;
    uint32_t early_min_mhz, early_max_mhz;
    uint64_t start_us, end_us, serial_before, serial_after, boot_epoch;
    struct Navi48LateDalMessage messages[6];
};

#define NAVI48_PPSMC_UCLK_PROBE_MAGIC UINT64_C(0x4e343855434c4b31)
struct Navi48PpsmcProbeMessage {
    uint32_t message, param, sent, rc, response, reply, elapsed_us;
    uint32_t ppsmc_before[3], ppsmc_after[3]; // MSG, ARG, RESP
    uint32_t dal_before[3], dal_after[3];
};
struct Navi48PpsmcUclkProbe {
    // status: 0 idle, 1 refused before any send, 2 complete, 3 failed.
    // A complete descriptor does NOT qualify a clock table or memory policy.
    uint32_t version, size, status, reason, attempted, retained, completed_queries;
    uint32_t firmware, interface_version, features_low, descriptor, count, fine_grained, reserved;
    uint64_t serial_before, serial_after;
    struct Navi48PpsmcProbeMessage messages[4];
};

#define NAVI48_PPSMC_TABLE_PROBE_MAGIC UINT64_C(0x4e343854424c5231)
#define NAVI48_PPSMC_TABLE_BYTES 16384u
#define NAVI48_PPSMC_TABLE_CHUNK_BYTES 4096u
enum Navi48PpsmcTableReason {
    kN48TableNone=0, kN48TableOptIn=1, kN48TableGate=2,
    kN48TableDevice=3, kN48TableOwner=4, kN48TableModeBusy=5,
    kN48TableNoLock=6, kN48TableMailbox=7, kN48TableDeadline=8,
    kN48TableTransport=9, kN48TableIdentity=10,
    kN48TableAddress=11, kN48TableMapping=12,
    kN48TableInterference=13, kN48TableCopyChanged=14
};
struct Navi48PpsmcTableProbe {
    // status: 0 idle, 1 refused unsent, 2 raw capture complete, 3 failed.
    // Complete/ACK/copy stability do NOT prove table readiness or IF33 ABI.
    uint32_t version, size, status, reason, attempted, retained, completed_queries;
    uint32_t firmware, interface_version, table_id, transfer_bytes;
    uint32_t transfer_acked, cpu_copy_completed, raw_bytes, layout_verified;
    uint32_t address_acknowledged, mapping_write_combined, copies_equal;
    uint64_t serial_before, serial_after, driver_table_mc, vram_offset;
    uint64_t driver_address_serial, vram_limit, bar0_bytes;
    struct Navi48PpsmcProbeMessage messages[3];
    uint32_t reserved;
};

struct Navi48Dp120Report {
    uint32_t version, size, op, rc;            // rc: 0 ok, 1 refused (nothing changed), 2 busy, 3 failed (held until reboot)
    uint32_t pre, armed, ran, state;           // pre: n48dplt::Pre; state: n48dpco::State, or 5 clock-only held (699)
    // faultStage: n48dplt::QuiesceStep for faultPhase28 (0 = old/unknown),
    // otherwise the existing n48dpco::Stage. Layout and report version unchanged.
    uint32_t phase, faultPhase, faultStage, displayWritten, clockAttempted, touched, cleanup;
    uint32_t otg0H, otg0V, otg2H, otg2V, hdmiMode, dig1, profileKhz;
    uint32_t sink, sinkRev, sinkRate, sinkLanes, sinkCaps3, interval, ext, crUs, eqUs, dsc;
    uint32_t msErr, msStage, msStep, stopErr, stopStage, srcErr, srcStage, pipeErr, pipeStage;
    uint32_t trainErr, trainStage, trainIter, streamErr, streamStage, auxPoisoned, phyPoisoned;
    uint32_t clockResult, clockKhz, clockMessages;
    uint32_t mainBefore, mainAfter, hdmiBefore, hdmiAfter, windowUs, measured;
    uint64_t surfaceMc, surfaceBytes;
    // clock policy, boot proof, frontend reason/segment/offset/mask/expected/observed.
    uint32_t reserved[8]; // diagnostic meanings only; size and offsets unchanged
};

// Versioned diagnostic only: raw layout is NOT verified for interface 0x33.
struct Navi48ClockDiag {
    uint32_t version, size, firmware, interface_version;
    uint32_t layout_verified, raw_bytes, topology_known, status; // v2: 0 ready, 1 pending (observe only), 2 failed
    uint64_t usable_vram_bytes, mapped_aperture_bytes;
    uint32_t raw_driver_info[93];
    uint32_t padding;
};

struct Navi48DpmRow { uint32_t clock, descriptor, count, mhz[16]; };
struct Navi48DpmDiag {
    uint32_t version, size, status, channels;
    uint32_t rc, fail_message, fail_param, response;
    struct Navi48DpmRow rows[7];
};

// Largest payload a single Read/WriteVRAM call moves. Keeps the IOKit
// structure transfer inside the "small" path and bounds the kernel copy.
#define NAVI48_UC_MAX_XFER 4096u

// 0.0.263 — the driver log ring's capacity, in ONE place.
//
// It lived as two independent literals: kN48LogBytes in amd/n48log.h sized the ring, and
// navi48test.c re-hardcoded `512u*1024u - 1024u` to decide when to print "AT CAPACITY".
// Raising one without the other would have made the warning lie - and in the alarming
// direction, claiming a 2 MiB ring was full at 511 KiB. Both now derive from this.
//
// Raised 512 KiB -> 2 MiB because r96 AND r97 both hit the cap mid-run (~524,266 bytes) and
// dropped their late-boot lines, so neither run's log could be claimed complete - twice
// flagged, and the next question may live in exactly those dropped lines. A run is ~1300
// lines averaging well under 200 bytes; the instruments added in 0.0.261-0.0.263 (the
// unfiltered packet dump and its raw-dword lines) are what pushed it over. This is a static
// array in the kext, so the cost is 1.5 MiB of wired memory on a bring-up driver.
#define NAVI48_LOG_BYTES (2048u * 1024u)

struct Navi48Info {
    uint32_t abi_version;
    uint32_t stage_reached;      // BringupStage the ladder got to
    uint32_t stage_result;       // kern_return_t of the last stage
    uint32_t gc_version;         // (major << 16) | (minor << 8) | rev
    uint64_t vram_total_bytes;
    uint64_t vram_free_bytes;
    uint64_t vram_start_mc;      // MC address of VRAM byte 0
    uint32_t flags;              // see kNavi48Flag*
    uint32_t doorbell_gfx_ring0;
    uint32_t cp_ring_size_dwords;
    // Device-only pool above the BAR0 aperture (ABI 2). The CPU reaches it
    // only through the MM_INDEX window, so staging into it is slow; the GPU
    // sees no difference.
    uint64_t vram_hi_total_bytes;
    uint64_t vram_hi_free_bytes;
    uint32_t reserved[1];
};

// AllocVRAM flags (third scalar input; absent means 0).
#define kNavi48AllocDeviceOnly (1u << 0)   // take it from the pool above BAR0

#define kNavi48FlagCPReady      (1u << 0)   // GFX ring mapped and proven
#define kNavi48FlagMESReady     (1u << 1)
#define kNavi48FlagSDMAReady    (1u << 2)
#define kNavi48FlagIRQArmed     (1u << 3)
#define kNavi48FlagComputeOK    (1u << 4)   // stage 17 passed this boot

enum Navi48SelfTestID {
    kNavi48TestNopSubmit   = 0,  // N × (NOP + EOP fence + doorbell + wait)
    kNavi48TestWriteData   = 1,  // N × (WRITE_DATA magic to VRAM, verify)
    kNavi48TestFenceBurst  = 2,  // N fences in flight before waiting
    kNavi48TestCompute     = 3,  // N × the full stage-17 compute dispatch
    kNavi48TestIDCount
};

struct Navi48SelfTestIn {
    uint32_t test_id;
    uint32_t iterations;
    uint32_t timeout_us;         // per iteration
    uint32_t reserved;
};

struct Navi48SelfTestOut {
    uint32_t test_id;
    uint32_t iterations_run;
    uint32_t failures;
    uint32_t first_failure_iter;
    uint64_t elapsed_us;         // whole run, loop-step estimate
    uint64_t last_fence;
    uint32_t last_observed;      // test-specific witness value
    uint32_t kr;                 // first non-success kern_return_t
};

// A readable slice of PMFW's metrics table. Clocks in MHz, temperatures in
// degrees C, power in watts, activity in percent — the raw table's units.
struct Navi48Metrics {
    uint32_t gfxclk_mhz, socclk_mhz, uclk_mhz, fclk_mhz;
    uint32_t temp_edge_c, temp_hotspot_c, temp_mem_c;
    uint32_t socket_power_w, board_power_w;
    uint32_t gfx_activity_pct, mem_activity_pct;
    uint32_t fan_rpm, fan_pwm_pct;
    uint32_t pcie_gen, pcie_width;
    uint32_t metrics_counter;
    // The card's PMFW is newer than any published header (it reports interface
    // version 0x33; upstream pins 0x2E), so the decode above is best-effort.
    uint32_t if_version;        // what the firmware reported
    uint32_t layout_verified;   // 1 only if if_version matches the layout
    uint32_t values_plausible;  // 1 if the decoded values pass range checks
    uint32_t reserved[1];
};

struct Navi48Counters {
    uint64_t irq_count;
    uint64_t irq_entries;
    uint64_t irq_eop;
    uint64_t irq_faults;
    uint64_t irq_cp_errors;
    uint64_t irq_other;
    uint64_t submits;
    uint64_t fences_completed;
    uint64_t fence_timeouts;
};

#endif /* Navi48UserClientABI_h */
