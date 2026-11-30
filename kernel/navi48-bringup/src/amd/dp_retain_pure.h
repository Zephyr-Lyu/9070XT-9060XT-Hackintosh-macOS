//
//  dp_retain_pure.h - roadmap-4k160 0.0.813 (M2): a stopped DP producer no longer freezes the whole WindowServer session.
//
//  Until 0.0.812 a retained / faulted DP pause (dp_pause_retain: "the DP producer stops here") made the kernel refuse EVERY
//  Submit of that session, LEAK every BoFree, refuse every GemVa and leak every BO at close ("a fence-unknown fault retains
//  every source/IB allocation, not only the scanout slots"). WindowServer's Metal bundle keeps rendering for the HDMI
//  displays (it expects "HDMI keeps its own status/present path"), so each frame created textures that could neither be
//  used nor freed: 448 -> 4095 BOs and 288 MiB -> 6.8 GB in five seconds (15:48, c2test/hang2-154828), the desktop frozen;
//  the same tail as every reset of 2026-11-10 (08:31, 10:31, 11:25) and of the 15:20 / 15:35 / 15:43 tests.
//  The reason for retaining holds for the buffers of the DP hand-off: the registered scan slots / staging buffers
//  (pinMask) that the kernel's SDMA copies read outside the session's own fence accounting, and whatever a retain marked
//  (pinLeak). Every other BO is protected by the general rule that already exists: BoFree and UNMAP wait for the
//  session's own work to retire (own_wait), keep the BO on a timeout and leak under HUNG.
//  0.0.813: only those DP buffers stay frozen; a dead producer no longer blocks Submit. The DP output stays where it
//  stopped (no automatic restore), the session lives on for the other displays.
//  Pure: no kernel header. tests/m2_retain_test.cpp drives these very functions.
//
#pragma once
#include <stdint.h>

namespace n48retain {

// The DP producer of this session is finished for the boot.
constexpr bool producer_dead(bool retained, bool fault) { return retained || fault; }
// Submit. phaseBlocks: the pause phase is not IDLE / REQUESTED / RESUMED (the producer promised to be quiet).
// continuation: ACKED with the private frames or the snapshot active (the live 160 Hz state).
// 0.0.812: refused = dead || (phaseBlocks && !continuation). 0.0.813: a dead producer admits (nothing is handed off any more).
constexpr bool submit_refused(bool dead, bool phaseBlocks, bool continuation) { return !dead && phaseBlocks && !continuation; }
// The submit lock's wait for the snapshot (ACKED, snapshot not yet active): 0.0.812 answered Busy when dead; 0.0.813 goes on.
constexpr bool submit_lock_passes(bool acked, bool snapshotActive, bool dead) { return !acked || snapshotActive || dead; }
// A BO of the DP hand-off: its memory, its GPU mappings and its handle stay (BoFree leaks it, GemVa is Busy, close leaks it).
// 0.0.812: attached && (retained || pinned). 0.0.813: the retained state alone no longer freezes an ordinary BO.
constexpr bool bo_frozen(bool attached, bool pinned, bool pinLeak) { return attached && (pinned || pinLeak); }

// Test hook (root, legacy client, accel 103 `sessstat` with this page): retain WindowServer's live DP producer once, exactly as a
// kernel-side fault would, so the behaviour above can be seen live. 'DPFT'.
constexpr uint64_t kStatDpFaultTest = 0x44504654ull;

} // namespace n48retain
