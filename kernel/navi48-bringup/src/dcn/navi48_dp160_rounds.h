#pragma once
#include <stdint.h>
// roadmap-4k160 824 (D1b-1): the facts a SECOND 60 -> 160 round in one boot would adopt after a completed return, as bits of the
// read-only round status (dp160Trial op 8). Pure (host-tested: d1_rounds_test.cpp). The status reports; it permits nothing.
namespace n48rounds {
enum Bit : unsigned {
 kLastReturnComplete = 0,    // the last operation is op 7 and it reported Complete with the desktop handed back
 kReturnEngineComplete = 1,  // the return engine's own report: Complete, 60 Hz measured, pins and memory policy retained, clock not held
 kClockRestored = 2,         // the DISP / DPP raise was released (shared clock Restored, DAL says not held)
 kLeaseOwner = 3,            // the HDMI lease is still ours (presentation owner, DAL owner)
 kPinsOpen = 4,              // every presentation buffer is still pinned and the presentation gate is open
 kPolicyHeld = 5,            // the memory hold and the DCF policy are still held (no SMU message needed again)
 kScanGeneration = 6,        // the scanout generation of round 1 is still the live one
 kScanTableKept = 7,         // the scan table is still protected (returned, not released)
 kFramebufferHealthy = 8,
 kProducerResumed = 9,       // WindowServer's producer is running again (RESUMED, no fault)
 kSourcePrecheck = 10,       // the forward path's own source pre-check passes now (60 Hz main timing, HDMI mode, DIG1, profile)
 kBootProofRules = 11,       // every boot-proof register rule holds and AUX pad 2 is usable
 kFrontendPrecheck = 12,     // the 160 Hz modeset's frontend pre-check words match
 kRegistersAsSaved = 13,     // every saved 60 Hz word of round 1 equals the register now
 kCursorReady = 14,
 kTransportsClean = 15,      // neither the forward nor the return transport is faulted
 kDriverHealthy = 16,        // not HUNG, not closing
 kDmubDal = 17,              // the DAL DMUB (D2 / D3) is still the running firmware
 // informational (never part of the wanted mask)
 kInfoScanHoldHealthy = 20, kInfoPadNeedsWrite = 21, kInfoArmed = 22
};
constexpr uint32_t kWanted = (1u << 18) - 1u;
constexpr uint32_t missing(uint32_t facts) { return kWanted & ~facts; }
constexpr bool ready(uint32_t facts) { return missing(facts) == 0u; }
// modeStep of the report: how many saved words differ (capped) and the index of the first.
constexpr uint32_t pack_differ(uint32_t count, uint32_t first) { return (count > 0xffffu ? 0xffffu : count) | ((first & 0xffffu) << 16); }
constexpr uint32_t differ_count(uint32_t packed) { return packed & 0xffffu; }
constexpr uint32_t differ_first(uint32_t packed) { return packed >> 16; }
static_assert(ready(kWanted) && !ready(kWanted & ~(1u << kPolicyHeld)) && ready(kWanted | (1u << kInfoArmed)) && missing(0) == kWanted, "wanted mask");
static_assert(differ_count(pack_differ(3, 7)) == 3 && differ_first(pack_differ(3, 7)) == 7 && differ_count(pack_differ(1u << 20, 0)) == 0xffffu, "packing");
// ---- roadmap-4k160 826: the DRY ROUND (op 9) ----
// What must hold BEFORE the dry steps run: every wanted fact except the four that are expected to differ after a return: the
// framebuffer owner is released (checked separately as "released and healthy"), the plain source pre-check sees our own DMUB hold
// as busy, the frontend pre-check has the two pipe-3 rows, and "registers as saved" is informational.
constexpr uint32_t kDryExpectedMissing = (1u << kFramebufferHealthy) | (1u << kSourcePrecheck) | (1u << kFrontendPrecheck) | (1u << kRegistersAsSaved);
constexpr uint32_t kDryWanted = kWanted & ~kDryExpectedMissing;
constexpr bool dry_facts_ok(uint32_t facts) { return (kDryWanted & ~facts) == 0u; }
enum DryStep : uint32_t {
 kDryNone = 0,
 kDryFacts = 1,         // the facts above + the framebuffer owner released and healthy
 kDrySource = 2,        // the forward path's source pre-check; "busy" is accepted only when the ONLY busy thing is our retained DMUB hold
 kDryFrontend = 3,      // every frontend pre-check row; only the two rows the return leaves on pipe 3 may fail
 kDryReceiver = 4,      // the sink answers its DPCD (five AUX reads, as the forward preflight does)
 kDryProducer = 5,      // WindowServer's producer of the same generation can be found
 kDryHdmiGate = 6,      // HDMI presentation closed, drained, recaptured and REOPENED
 kDryComplete = 7
};
// The source pre-check verdict for a round. `pre` = n48dplt::Pre as a number (0 = ok, 12 = busy).
constexpr bool dry_source_ok(uint32_t pre, bool otherBusy, bool dmubHeld, bool heldByOurTransport) {
 return pre == 0u || (pre == 12u && !otherBusy && dmubHeld && heldByOurTransport);
}
// The two rows a completed return leaves different from an untouched boot (825 measurement): MPCC3_MPCC_STATUS (expected idle +
// disabled) and DCHUBBUB_DET3_CTRL's CURRENT size (expected 0). Pipe 3 is the second half of the 160 Hz picture: the transaction
// itself used it. Nothing else is tolerated.
constexpr bool tolerated_row(uint32_t segment, uint32_t offset, uint32_t mask, uint32_t expected) {
 return (segment == 3u && offset == 0x4du && mask == 0x00000007u && expected == 0x00000005u) ||
        (segment == 2u && offset == 0x4beu && mask == 0x00001f00u && expected == 0x00000000u);
}
static_assert(dry_facts_ok(kDryWanted) && dry_facts_ok(kWanted) && !dry_facts_ok(kDryWanted & ~(1u << kLeaseOwner)) && !dry_facts_ok(kDryExpectedMissing), "dry facts");
static_assert(dry_source_ok(0, true, false, false) && dry_source_ok(12, false, true, true) && !dry_source_ok(12, true, true, true) && !dry_source_ok(12, false, true, false) &&
              !dry_source_ok(12, false, false, true) && !dry_source_ok(6, false, true, true), "source verdict");
static_assert(tolerated_row(3, 0x4d, 7, 5) && tolerated_row(2, 0x4be, 0x1f00, 0) && !tolerated_row(2, 0x4be, 0x1f, 7) && !tolerated_row(3, 0x4d, 7, 2) && !tolerated_row(2, 0x4d, 7, 5), "exactly two rows");
// roadmap-4k160 829: the executor's preflight has three rows that the pre-pause checks skip because they are transient on a
// presenting pipe (OTG0 master update lock, HUBPREQ0 / HUBPREQ3 flip control: update lock + flip pending). On pipe 3 they are NOT
// transient at 60 Hz: the pipe is off. After a round, a lock or a pending flip left behind there would fail the executor's
// preflight AFTER the mark (a frozen desktop). A round therefore reads HUBPREQ3_DCSURF_FLIP_CONTROL before anything is changed.
constexpr uint32_t kPipe3FlipControl = 0x8a7u, kPipe3FlipBusyMask = 0x00000201u;   // segment 2
constexpr bool pipe3_flip_idle(uint32_t value) { return value != 0xffffffffu && (value & kPipe3FlipBusyMask) == 0u; }
static_assert(pipe3_flip_idle(0) && pipe3_flip_idle(0x00013000u) && !pipe3_flip_idle(1) && !pipe3_flip_idle(0x200) && !pipe3_flip_idle(0xffffffffu), "pipe 3 flip control");
// ---- roadmap-4k160 827: re-arming the kernel's own state for another round ----
// The native session side (n1c_dp_round_rearm). snapshotState 4 = active, framesState 6 = returned.
constexpr bool native_rearm_ok(bool returnedHealthy, uint32_t snapshotState, uint32_t framesState, bool buffer0, bool buffer1, bool buffer2,
                               uint32_t abortState, uint32_t spareCount, bool busy) {
 return returnedHealthy && snapshotState == 4u && framesState == 6u && buffer0 && buffer1 && buffer2 && abortState == 0u && spareCount == 0u && !busy;
}
// A retained buffer serves a new request when it is 64 KiB aligned and large enough.
constexpr bool spare_fits(uint64_t mc, uint64_t size, uint64_t wanted) { return mc != 0ull && (mc & 65535ull) == 0ull && wanted != 0ull && size >= wanted; }
// The scan side takes its hold again (scanDpHoldBegin with round = true) only from the completed return of the same owner.
constexpr bool scan_rehold_ok(bool originalMatches, bool originalRestored, bool privateTable, bool pairLive, bool pairPrepared, bool sameLease) {
 return originalMatches && originalRestored && !privateTable && !pairLive && !pairPrepared && sameLease;
}
static_assert(native_rearm_ok(true, 4, 6, true, true, true, 0, 0, false) && !native_rearm_ok(false, 4, 6, true, true, true, 0, 0, false) &&
              !native_rearm_ok(true, 3, 6, true, true, true, 0, 0, false) && !native_rearm_ok(true, 4, 5, true, true, true, 0, 0, false) &&
              !native_rearm_ok(true, 4, 6, true, false, true, 0, 0, false) && !native_rearm_ok(true, 4, 6, true, true, true, 2, 0, false) &&
              !native_rearm_ok(true, 4, 6, true, true, true, 0, 3, false) && !native_rearm_ok(true, 4, 6, true, true, true, 0, 0, true), "native re-arm");
static_assert(spare_fits(0x10000, 33177600, 33177600) && !spare_fits(0x10001, 33177600, 33177600) && !spare_fits(0x10000, 100, 33177600) && !spare_fits(0, 33177600, 1), "spare");
static_assert(scan_rehold_ok(true, true, false, false, false, true) && !scan_rehold_ok(true, false, false, false, false, true) && !scan_rehold_ok(true, true, true, false, false, true) &&
              !scan_rehold_ok(true, true, false, true, false, true) && !scan_rehold_ok(true, true, false, false, false, false) && !scan_rehold_ok(false, true, false, false, false, true), "scan re-hold");
}
