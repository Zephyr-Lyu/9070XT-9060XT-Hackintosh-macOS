//
//  sdma_kick_log.h — roadmap-4k160 806 (A2b): how often an SDMA kick is logged.
//
//  Every DP private-frame copy at 160 Hz kicks SDMA0, and every kick wrote one ~150-byte line: 10694 lines (1.6 MB) in
//  ~8 minutes on the 804 boot, so the 2 MiB driver log (a head + newest ring since 805) kept only minutes of history.
//  Now a kick is logged: the first 32 of the boot, then every 4096th (with the running count), and ALWAYS when the
//  readback disagrees with what was written (the case the line exists for). The register reads themselves still run on
//  every kick, exactly as before: only the line is skipped. Pure, host-tested.
//
#pragma once
#include <stdint.h>

namespace n48sdma {
constexpr uint64_t kKickLogFirst = 32u, kKickLogEvery = 4096u;
// count: kicks of this queue before this one. wrote / readback: the low 32 bits of the WPTR written and read back.
constexpr bool kick_log(uint64_t count, uint32_t wrote, uint32_t readback) {
    return count < kKickLogFirst || (count % kKickLogEvery) == 0u || readback != wrote;
}
} // namespace n48sdma
