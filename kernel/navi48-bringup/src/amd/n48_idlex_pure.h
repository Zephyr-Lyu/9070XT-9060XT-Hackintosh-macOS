// roadmap-4k160 893: why the firmware sees a GFX core that never idles (pure: no kernel, no IO; host test tests/idlex_test.cpp).
//
// Measured 13 Nov 2026 on 892 (c4/power/n48regs, 8000 samples): with the ring empty and every pipeline unit idle the card still reports
//   GRBM_STATUS  0xa800382c  GUI_ACTIVE | CP_BUSY | ANY_ACTIVE
//   GRBM_STATUS2 0x10000000  CPF_BUSY
//   CP_CPF_STATUS 0x88000001 CPF_BUSY | CPF_CMP_BUSY | POST_WPTR_GFX_BUSY       (CP_STAT 0, CP_CPC_STATUS 0, CP_CPF_BUSY_STAT 0)
// in EVERY sample, while the real work (CPG_BUSY, the pipeline units) is there 30..40 % of the time. The firmware's "GFX activity" reads
// 100 % at all times, so with no clock maximum it runs the core at its top clock (3349 MHz, about 140 W at the desktop); Linux on this
// machine reads 0..3 % and runs 0..248 MHz (29..47 W). The busy bits are already set when the firmware autoload ends (boot log:
// GRBM_STATUS 0x382c -> 0xa800382c before this driver's CP setup) and nothing this driver does afterwards clears them.
//
// One visible difference to Linux (mes_v12_0.c, enable_uni_mes): Linux starts BOTH scheduler pipes (mes_v12_0_enable loops over pipe 0 and
// pipe 1) and names the pipe-1 ring in RLC_CP_SCHEDULERS; this driver starts pipe 0 only, yet names me 3 / pipe 1 / queue 0 there: a
// scheduler that never runs. The fetcher's compute side (CPF_CMP_BUSY) is where the scheduler pipes live.
//
// 893 adds (a) a read-only trace of the busy state after every bring-up step and (b) two experiments, each one boot per arming
// (NVRAM navi48-idlex, cleared by the guard like the other one-boot switches):
//   bit 0: RLC_CP_SCHEDULERS names the scheduler queue that exists (me 3 / pipe 0 / queue 0)
//   bit 1: scheduler pipe 1 is started exactly as Linux's mes_v12_0_enable does (reset, program counter, ACTIVE), without a queue
//
// 894: the 893 trace showed WHERE the busy state starts: idle after RLCInit (GRBM_STATUS 0x382c, CP_CPF_STATUS 0), stuck after CPInit
// (CP_CPF_STATUS 0x90000001 = CPF_BUSY | GRBM_CPF_STAT_BUSY | POST_WPTR_GFX_BUSY, GRBM_STATUS2 CPF_BUSY | UTCL2_BUSY) while the
// scheduler is still halted, i.e. before any of the 893 experiments could act. In that window this driver turns on the GC hub's address
// translation (gmc_gfxhub_gart_enable) and its first TLB flush times out ("flush_gpu_tlb: ack timeout ... eng=17"; Linux logs no such
// timeout and no "failed to unhalt cp gfx" on this machine). Linux's gfx_v12_0_gfxhub_enable does one thing between the GART enable and
// that flush which this driver never did for the GC hub: gfxhub_v12_0_set_fault_enable_default, whose first write is
//     CP_DEBUG.CPG_UTCL1_ERROR_HALT_DISABLE = 1        ("NO halt CP when page fault")
// Read on the running 893: CP_DEBUG 0x20400400 (the bit is 0), CP_RB_WPTR_POLL_ADDR was 0 when the hub came up. So the fetcher's
// write-pointer poll took a translation error at that moment and has been halted, and "busy", ever since.
//   bit 2: Linux's gfxhub_v12_0_set_fault_enable_default for the GC hub (CP_DEBUG bit, then the fault-enable defaults), between the
//          GART enable and the first flush, as in gfx_v12_0_gfxhub_enable
//
// 895: the 894 boot with bit 2 narrowed it to ONE call: idle before the GART enable, idle after it, idle after the fault defaults; the
// FIRST TLB flush of the GC hub (engine 17, VMID 0) times out and leaves GRBM_STATUS 0xa800382c, GRBM_STATUS2 0x50008000, CP_STAT
// 0x80004000, CP_CPF_STATUS 0xb0000001 behind (bit 2 itself changed nothing in that). At that moment the CP's cores are still as the
// firmware autoload left them: CP_ME_CNTL 0x1514a000 (ME pipe 0 in reset), CP_MEC_RS64_CNTL 0x40030000 (MEC pipes 0 / 1 in reset). A core
// held in reset cannot take part in the invalidation. Linux's gfx_v12_0_hw_init runs gfx_v12_0_config_gfx_rs64 (program counters, every
// pipe reset pulsed and RELEASED) BEFORE gfx_v12_0_gfxhub_enable; this driver enables the hub first and configures the cores afterwards.
//   bit 3: the first GC-hub flush is not sent by the hub enable; it is sent right after cp_config_gfx_rs64 released the pipe resets
//          (Linux's order of the two steps), before the CP is unhalted
//
// 896: bit 3 WORKS (13 Nov 2026, 09:25 boot; the 08:50 "failure" was a kext that never loaded): the deferred flush is acknowledged and
// the core reports IDLE after CPInit, MESInit, GFXInit, SDMAInit and PM4Test (GRBM_STATUS 0x382c, CP_CPF_STATUS 0). It is stuck again
// (0xa800382c / CP_CPF_STATUS 0x88000001 = CPF_BUSY | CPF_CMP_BUSY | POST_WPTR_GFX_BUSY, the pattern seen at run time) after stage 17,
// ComputeDispatch: this driver's own self-test, which sends (a) CONTEXT_CONTROL + INDIRECT_BUFFER and (b) a compute DISPATCH_DIRECT +
// CS_PARTIAL_FLUSH on the graphics queue. The native self-test afterwards sends the same kinds of packets under VMID 8.
// 896 traces after each of those steps and adds
//   bit 4: no compute dispatch at boot (stage 17 keeps its IB test and reports the dispatch as skipped; the self-test's compute leg is skipped)
//          NEVER ARM IT: the native session (n1c_open) requires the self-test's compute leg to PASS; the boot that had it ended in
//          "failed:native-open" (13 Nov 2026 09:35). The bit is refused by bits_from_nvram() since 897.
//
// 897: with bit 3 alone (09:47 boot) the core is IDLE up to and including PM4Test and stuck right after stage 17's IB TEST
// (CONTEXT_CONTROL + INDIRECT_BUFFER + fence on the kernel's graphics queue): CP_CPF_STATUS 0x88000001, before the dispatch is sent.
// Linux emits the same packets (gfx_v12_0_ring_emit_cntxcntl / _emit_ib_gfx). The queue differs: Linux's gfx_v12_0_gfx_mqd_init has
//     tmp = REG_SET_FIELD(tmp, CP_GFX_HQD_CNTL, KMD_QUEUE, prop->kernel_queue);          (bit 29, gc_12_0_0_sh_mask.h)
// and this driver's kernel queue is built without it (cp_gfx_hqd_cntl 0x00f0090b; the port predates that line), so the firmware treats
// the kernel's queue as a user queue whose shadow / work-area items are all zero.
//   bit 5: CP_GFX_HQD_CNTL.KMD_QUEUE = 1 in the kernel graphics queue's descriptor (Linux's value for a kernel queue)
//
// 898: bit 5 was applied on the 10:01 boot (cp_gfx_hqd_cntl 0x20f0090b) and changed nothing: still IDLE after PM4Test (SET_UCONFIG_REG,
// RELEASE_MEM fences and a WRITE_DATA in the ring itself) and stuck after the IB test (CONTEXT_CONTROL + INDIRECT_BUFFER + fence).
//   bit 6: before the IB test, the same packets are sent ONE AT A TIME, each followed by its own fence and a trace line: a fence alone,
//          CONTEXT_CONTROL alone, INDIRECT_BUFFER alone, a fence alone again, CONTEXT_CONTROL again. Measurement only: the IB test and
//          everything after it run unchanged.
//
// 899: the split (10:09 boot) showed that the PACKETS do not matter: "a fence alone" is enough; and naming the scheduler on pipe 0
// (bit 0, 10:20 boot) changed nothing. PM4Test rings the same doorbell with the same fence and ends idle; its last steps map the compute
// queue and run one packet on it. 899 traces after every step of PM4Test and, behind bit 6, probes after stage 17 what releases the
// stuck state: time, a status query to the scheduler, a compute-queue packet, another graphics fence.
//
// 900: the 10:32 boot answered it: the state appears with the FIRST graphics doorbell (the ring fetch probe), nothing but a command to
// the scheduler releases it (MES ADD_QUEUE and MES QUERY_STATUS both do, at once; 20 ms of waiting does not), and the next graphics
// doorbell sets it again. Starting scheduler pipe 1 without a queue (bit 1) changes nothing. So every graphics doorbell leaves a
// notification that the scheduler firmware only takes when it is woken through its own ring. RX4Darwin's driver (same card, no MES at
// all) measures what follows from it: GRBM_STATUS 0x382c -> 3 % activity, ~20 W; 0xa800382c -> 100 %, top clock, 75..82 W.
//   bit 7: the idle poke. A 2 ms kernel tick reads three status registers; when the core shows exactly the stuck pattern (nothing is
//          working, only the fetcher's "posted graphics write pointer" / compute-side busy is left) it sends the scheduler one
//          QUERY_SCHEDULER_STATUS, which makes it take the notification. Three failed pokes in a row stop the tick for the boot.
#pragma once
#include <stdint.h>
namespace n48idlex {
constexpr uint32_t kBitSchedPipe0 = 1u, kBitPipe1 = 2u, kBitFaultDefault = 4u, kBitFlushAfterRs64 = 8u, kBitNoBootDispatch = 16u, kBitKmdQueue = 32u, kBitSplitIb = 64u, kBitIdlePoke = 128u, kBitPokeCpf80 = 256u, kBitPokeKick = 512u,
                   kBitsAll = kBitSchedPipe0 | kBitPipe1 | kBitFaultDefault | kBitFlushAfterRs64 | kBitKmdQueue | kBitSplitIb | kBitIdlePoke | kBitPokeCpf80 | kBitPokeKick;      // bit 4 is refused (see above)
// 906: NVRAM navi48-gfxmin = a soft MINIMUM for the GFX clock in MHz (one boot per arming, only on an unclamped boot). 13 Nov 2026: with
// the idle fixes the clock rests near its lowest level and window animations (open / close / minimise) start with slow frames until the
// firmware has ramped it; until that day it sat at ~3350 MHz all the time. Deep sleep still divides the clock while the core is idle.
constexpr uint32_t kGfxMinLoMHz = 300u, kGfxMinHiMHz = 2000u;
constexpr uint32_t gfx_min_mhz(uint32_t nvram) { return nvram >= kGfxMinLoMHz && nvram <= kGfxMinHiMHz ? nvram : 0u; }
// REVIEW 958: NVRAM navi48-fclkmin = a soft MINIMUM for FCLK in MHz (this firmware's FCLK table: 313 .. 2400 MHz, fine-grained).
constexpr uint32_t kFclkMinLoMHz = 300u, kFclkMinHiMHz = 2400u;
constexpr uint32_t fclk_min_mhz(uint32_t nvram) { return nvram >= kFclkMinLoMHz && nvram <= kFclkMinHiMHz ? nvram : 0u; }
// NVRAM value -> experiment bits (anything with an unknown bit, or with the refused bit 4, is no experiment at all).
constexpr uint32_t bits_from_nvram(uint32_t v) { return (v & ~kBitsAll) == 0u ? v : 0u; }
constexpr bool sched_pipe0(uint32_t bits) { return (bits & kBitSchedPipe0) != 0u; }
constexpr bool pipe1(uint32_t bits) { return (bits & kBitPipe1) != 0u; }
constexpr bool fault_default(uint32_t bits) { return (bits & kBitFaultDefault) != 0u; }
constexpr bool flush_after_rs64(uint32_t bits) { return (bits & kBitFlushAfterRs64) != 0u; }
constexpr bool no_boot_dispatch(uint32_t bits) { return (bits & kBitNoBootDispatch) != 0u; }
constexpr bool kmd_queue(uint32_t bits) { return (bits & kBitKmdQueue) != 0u; }
constexpr bool split_ib(uint32_t bits) { return (bits & kBitSplitIb) != 0u; }
constexpr bool idle_poke(uint32_t bits) { return (bits & kBitIdlePoke) != 0u; }
constexpr bool poke_cpf80(uint32_t bits) { return (bits & kBitPokeCpf80) != 0u; }
// 902 (bit 9, value 512; only together with bit 7): the kick. With the 1 ms tick alone the core sat in the stuck pattern in 13..25 %
// of the samples of an active desktop (901, 13 Nov 2026: 61..70 W, activity 42..58 %): every frame waits up to a tick for its poke.
// The kick looks at the core right after an end-of-pipe interrupt (a frame has just finished) instead, a few times a few
// microseconds apart, and sends the same poke as the tick as soon as the stuck pattern shows. The tick stays as the net.
constexpr bool poke_kick(uint32_t bits) { return (bits & (kBitIdlePoke | kBitPokeKick)) == (kBitIdlePoke | kBitPokeKick); }
constexpr uint32_t kGfxHqdCntlKmdQueue = 1u << 29;      // CP_GFX_HQD_CNTL__KMD_QUEUE_MASK 0x20000000
constexpr uint32_t gfx_hqd_cntl_kernel(uint32_t cntl, uint32_t bits) { return kmd_queue(bits) ? (cntl | kGfxHqdCntlKmdQueue) : cntl; }
// regCP_DEBUG 0x1e1f (BASE_IDX 0); CP_DEBUG__CPG_UTCL1_ERROR_HALT_DISABLE__SHIFT 0xf (gc_12_0_0_offset.h / sh_mask.h)
constexpr uint32_t kRegCpDebug = 0x1e1fu, kCpDebugUtcl1ErrorHaltDisable = 1u << 15;
constexpr uint32_t cp_debug_word(uint32_t before) { return before | kCpDebugUtcl1ErrorHaltDisable; }
// mes_v12_0_kiq_setting: low byte = me << 5 | pipe << 3 | queue, 0x80 = valid; the upper bytes are the RLC's own.
constexpr uint32_t sched_word(uint32_t before, uint32_t me, uint32_t pipe, uint32_t queue) {
    return (before & 0xffffff00u) | ((me & 0x7u) << 5) | ((pipe & 0x3u) << 3) | (queue & 0x7u) | 0x80u;
}
constexpr uint32_t sched_pipe_of(uint32_t bits) { return sched_pipe0(bits) ? 0u : 1u; }
// CP_MES_CNTL (gc_12_0_0_sh_mask.h): PIPE0_RESET 16, PIPE1_RESET 17, PIPE0_ACTIVE 26, PIPE1_ACTIVE 27, HALT 30.
constexpr uint32_t kMesPipe0Reset = 1u << 16, kMesPipe1Reset = 1u << 17, kMesPipe0Active = 1u << 26, kMesPipe1Active = 1u << 27, kMesHalt = 1u << 30;
// Linux's loop, second iteration (pipe 1): read CNTL, OR PIPE1_RESET, write; program counter; then write PIPE0_ACTIVE | PIPE1_ACTIVE.
constexpr uint32_t pipe1_reset_word(uint32_t cntl) { return cntl | kMesPipe1Reset; }
constexpr uint32_t pipe1_active_word() { return kMesPipe0Active | kMesPipe1Active; }
// The step is only taken on top of a running pipe 0 (and never twice).
constexpr bool pipe1_step_ok(uint32_t cntl) { return (cntl & kMesPipe0Active) != 0u && (cntl & (kMesPipe1Active | kMesHalt)) == 0u; }

// The trace: registers (gc_12_0_0_offset.h, BASE_IDX 0 unless said) and the bits that matter.
constexpr uint32_t kRegGrbmStatus2 = 0x0da2u, kRegGrbmStatus = 0x0da4u, kRegCpCpcStatus = 0x0e24u, kRegCpCpfStatus = 0x0e27u, kRegCpCpfBusyStat = 0x0e28u,
                   kRegCpBusyStat = 0x0f3fu, kRegCpStat = 0x0f40u;
constexpr uint32_t kGuiActive = 1u << 31, kGrbmCpBusy = 1u << 29, kAnyActive = 1u << 27;                       // GRBM_STATUS
constexpr uint32_t kS2CpfBusy = 1u << 28, kS2CpcBusy = 1u << 29, kS2CpgBusy = 1u << 30;                          // GRBM_STATUS2
constexpr uint32_t kCpfPostWptrGfx = 1u << 0, kCpfGfxBusy = 1u << 26, kCpfCmpBusy = 1u << 27, kCpfBusy = 1u << 31; // CP_CPF_STATUS
struct Snap { uint32_t grbm, grbm2, cpStat, cpBusyStat, cpc, cpf, cpfBusyStat; };
// 1 = the core reports idle (what the firmware has to see between frames).
constexpr bool idle(const Snap &s) { return (s.grbm & (kGuiActive | kGrbmCpBusy | kAnyActive)) == 0u; }
// The stuck pattern of 892: only the fetcher is busy, with the compute side and the posted GFX write pointer.
constexpr bool stuck_fetcher(const Snap &s) {
    return (s.grbm & kGuiActive) != 0u && s.cpStat == 0u && s.cpc == 0u && (s.grbm2 & (kS2CpgBusy | kS2CpcBusy)) == 0u && (s.grbm2 & kS2CpfBusy) != 0u;
}
// The idle poke (bit 7): exactly the stuck pattern and nothing else. The command processor proper is idle (CP_STAT 0, CPG / CPC not busy),
// yet GUI_ACTIVE is held by the fetcher with ONLY these bits: CPF_BUSY, CPF_CMP_BUSY, POST_WPTR_GFX_BUSY. Anything else (real work, an
// IB being fetched, a hung queue) is left alone.
constexpr uint32_t kCpfStuckPattern = kCpfBusy | kCpfCmpBusy | kCpfPostWptrGfx;      // 0x88000001
constexpr bool poke_wanted(const Snap &s) {
    return (s.grbm & kGuiActive) != 0u && s.cpStat == 0u && s.cpf == kCpfStuckPattern && (s.grbm2 & (kS2CpgBusy | kS2CpcBusy)) == 0u;
}
constexpr uint32_t kPokeTickMs = 1u, kPokeTickBackoffMs = 8u, kPokeTickBoostMs = 8u, kPokeQuietAfterTicks = 4u, kPokeTimeoutUs = 20000u, kPokeMaxFailures = 3u;
constexpr uint64_t kKickCoalesceNs = 1000000ull;   // 1 ms trailing coalesce window for non-WS EOP bursts
// 901: with the poke (900, 10:53 boot) the firmware's activity fell from 100 to 85 % once, but GUI_ACTIVE was still set in every
// sample: after a poke the core does not go to idle at run time, it sits in a third state, CP_STAT 0 with CP_CPF_STATUS 0x80000000
// (CPF_BUSY alone), while the RLC is busy with its idle / clock-gating entry; then the next frame arrives. The tick therefore counts
// what it sees (logged every few seconds) and, behind bit 8, also pokes that third state.
enum class St : uint32_t { Idle, Stuck88, Cpf80, Work, Other, Count };
constexpr St classify(const Snap &s) {
    if ((s.grbm & kGuiActive) == 0u) return St::Idle;
    if (s.cpStat != 0u || (s.grbm2 & (kS2CpgBusy | kS2CpcBusy)) != 0u) return St::Work;
    if (s.cpf == kCpfStuckPattern) return St::Stuck88;
    if (s.cpf == kCpfBusy) return St::Cpf80;
    return St::Other;
}
inline const char *st_name(St s) { return s == St::Idle ? "idle" : s == St::Stuck88 ? "stuck" : s == St::Cpf80 ? "cpf80" : s == St::Work ? "work" : "other"; }
constexpr uint32_t kCpf80PokeAfterTicks = 2u, kCpf80PokesPerEpisode = 2u, kPokeStatsEveryTicks = 5000u;
// The third state is poked only behind bit 8, only once it has lasted kCpf80PokeAfterTicks ticks, and at most kCpf80PokesPerEpisode
// times until the state changes.
// With bit 8 the two behaviours ALTERNATE, one statistics interval each, so one boot shows both: even intervals leave the third state
// alone (does it end by itself?), odd intervals poke it.
constexpr bool cpf80_interval(uint64_t ticks) { return ((ticks / kPokeStatsEveryTicks) & 1ull) != 0ull; }
constexpr bool cpf80_poke_now(uint32_t bits, uint64_t ticks, uint32_t runTicks, uint32_t pokesThisEpisode) {
    return poke_cpf80(bits) && cpf80_interval(ticks) && runTicks >= kCpf80PokeAfterTicks && pokesThisEpisode < kCpf80PokesPerEpisode;
}
// 902: one look of the kick: idle = nothing to do, the stuck pattern = poke, anything else (still working) = look again.
enum class KickDo : uint32_t { Done, Poke, Again };
constexpr KickDo kick_step(St st) { return st == St::Idle ? KickDo::Done : st == St::Stuck88 ? KickDo::Poke : KickDo::Again; }
constexpr uint32_t kKickLooks = 4u, kKickAgainUs = 25u;      // at most 4 looks, 75 us of waiting, per kick
// Adaptive tick interval (ms): when bit 9 (EOP kick) handles immediate post-frame recovery, back off the polling net to 8 ms (125 Hz)
// once the GPU is stably Idle/Cpf80 for >= kPokeQuietAfterTicks ticks or while busy boost is active without WindowServer waiting.
constexpr uint32_t next_tick_ms(uint32_t bits, St st, uint32_t quietRun, uint32_t cpf80Pokes, uint64_t ticks, bool boost, bool wsWaiting) {
    if (!poke_kick(bits)) return kPokeTickMs;
    if (boost) return wsWaiting ? kPokeTickMs : kPokeTickBoostMs;
    if (st == St::Idle && quietRun >= kPokeQuietAfterTicks) return kPokeTickBackoffMs;
    if (st == St::Cpf80 && quietRun >= kPokeQuietAfterTicks) {
        if (poke_cpf80(bits) && cpf80_interval(ticks) && cpf80Pokes < kCpf80PokesPerEpisode) return kPokeTickMs;
        return kPokeTickBackoffMs;
    }
    return kPokeTickMs;
}
// Coalescing delay (us) for EOP kick bursts: 0 us (immediate) for WindowServer frames or after >= 1 ms quiet;
// otherwise coalesce trailing EOPs into one wake at lastRunNs + kKickCoalesceNs.
constexpr uint32_t kick_delay_us(uint64_t nowNs, uint64_t lastRunNs, bool wsWaiting) {
    if (wsWaiting || lastRunNs == 0u || nowNs <= lastRunNs) return 0u;
    const uint64_t elapsed = nowNs - lastRunNs;
    if (elapsed >= kKickCoalesceNs) return 0u;
    return static_cast<uint32_t>((kKickCoalesceNs - elapsed + 999ull) / 1000ull);
}
// After a poke: failures in a row -> keep ticking?
constexpr bool poke_keep_going(uint32_t failuresInARow) { return failuresInARow < kPokeMaxFailures; }
inline const char *verdict(const Snap &s) {
    return idle(s) ? "IDLE" : stuck_fetcher(s) ? "busy: fetcher only (the stuck pattern)" : "busy";
}
} // namespace n48idlex
