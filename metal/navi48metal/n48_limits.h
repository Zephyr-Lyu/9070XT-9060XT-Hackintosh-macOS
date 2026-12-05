// n48_limits.h - roadmap-4k160 Metal 43 (C4b): the memory limits an application is told.
//
// Until Metal 42 every process was told -recommendedMaxWorkingSetSize = 12 GiB and -maxBufferLength = 4 GiB (vulkaninfo's heap sizes).
// C4a (2026-11-10 17:34) measured the kernel's real limits: all applications together 3.8 GB of VRAM (kext <= 0.0.817; 0.0.818 gives
// one application 3/8 of the pools, ~5.8 GB), CPU-shared buffers 512 MiB per application, ONE CPU-shared buffer 64 MiB (0.0.818: 1 GiB).
// An application that plans its memory from the advertised numbers was refused and usually crashed.
//
// Now: the working set is the kernel's own figure - QueryInfo's budget cap (reserved[4..5]), read once by the application probe (the
// probe's session is fresh, so the cap is the whole share). Kext 0.0.818 reports the per-application share; an older kext reports the
// group cap (25 %), which is still the true upper bound. No budget (WindowServer, root tools, a single-session boot): WindowServer's own
// VRAM ceiling (8 GiB, kext 0.0.804). The largest buffer is 1 GiB for every storage mode: kext 0.0.818's largest GTT BO (shared /
// managed buffers live in GTT); GPU-private buffers could be larger, but Metal has one limit for all modes.
#ifndef N48_LIMITS_H
#define N48_LIMITS_H
#include <stdint.h>

#define N48L_MAX_BUFFER_LENGTH  (1ull << 30)            /* 1 GiB (Metal 42: 4 GiB) */
#define N48L_WS_WORKING_SET     (8ull << 30)            /* no budget: WindowServer's ceiling (kext 0.0.804 navi48-wsvram default) */
#define N48L_MIN_WORKING_SET    (256ull << 20)          /* a cap below this is not believed (a zeroed or corrupt report) */
#define N48L_INFO_BUDGET_CAP_OFF 176u                   /* n48n_info.reserved[4] (cap low dword), reserved[5] = high dword at 180 */
#define N48L_BUDGET_VALID       1u                      /* N48N_BUDGET_VALID */
#define N48L_INFO_GTT_MAX_BO_OFF 80u                    /* n48n_info.gtt_max_bo (uint64) */
#define N48L_MAX_BUFFER_CEIL    (3584ull << 20)         /* Metal 264: 3.5 GiB, what AMD Macs report; a Vulkan buffer range stays below 4 GiB */

// Metal 264 (5 Dec 2026): -maxBufferLength follows the kernel's largest GTT BO (a CPU-shared buffer is one GTT BO), between the old 1 GiB
// and 3.5 GiB: kernel 0.1.127 reports 3.5 GiB, older kernels 1 GiB (= the Metal 43..263 answer). 0 = not known: 1 GiB.
static inline uint64_t n48l_max_buffer(uint64_t gttMaxBo) {
    if (gttMaxBo <= N48L_MAX_BUFFER_LENGTH) return N48L_MAX_BUFFER_LENGTH;
    return (gttMaxBo > N48L_MAX_BUFFER_CEIL ? N48L_MAX_BUFFER_CEIL : gttMaxBo) & ~((1ull << 20) - 1u);
}

// budgetFlags = reserved[3]; capLo / capHi = reserved[4] / reserved[5] of the probe's QueryInfo. 0 = no budget known.
static inline uint64_t n48l_budget_cap(uint32_t budgetFlags, uint32_t capLo, uint32_t capHi) {
    if ((budgetFlags & N48L_BUDGET_VALID) == 0u) return 0ull;
    const uint64_t cap = ((uint64_t)capHi << 32) | capLo;
    return cap >= N48L_MIN_WORKING_SET ? cap : 0ull;
}
// What -recommendedMaxWorkingSetSize returns.
static inline uint64_t n48l_working_set(uint64_t budgetCap) { return budgetCap ? budgetCap : N48L_WS_WORKING_SET; }
// Metal 139 (20 Nov 2026): what an APPLICATION is told. With kext 0.0.982 an application's budget is the whole of the VRAM pools (15480 MiB
// on a 16304 MiB card); the rest is not a limit set for applications but the card's own reserve (PSP trust memory, the IP discovery table,
// page tables). Linux and System Information show the CARD's size there, and an application that shows "GPU memory" (DaVinci Resolve) shows
// this number. So: when the budget is at least 9/10 of the card, the card's size is reported; a smaller budget (navi48-appvram below 100,
// an older kext) is a real per-application limit and is reported as it is. cardBytes 0 = unknown (the registry property could not be read).
static inline uint64_t n48l_reported_set(uint64_t budgetCap, uint64_t cardBytes) {
    if (budgetCap && cardBytes > budgetCap && budgetCap >= cardBytes / 10u * 9u) return cardBytes;
    return n48l_working_set(budgetCap);
}
#endif
