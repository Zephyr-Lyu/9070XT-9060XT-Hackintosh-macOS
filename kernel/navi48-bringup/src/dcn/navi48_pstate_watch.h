#pragma once
#include <stdint.h>
// roadmap-4k160 E5: READ-ONLY p-state / DMUB / mailbox register watch. Pure.
// Question: which startup display step (19-34 s) leaves PMFW unable to finish a
// TABLE5 export (E4)? Hypothesis: the DCHUB/OTG p-state allow handshake that a
// PMFW memory-clock change waits for. The kernel reads these dwords at a few
// points (DCN bind, before/after each dmubsend and disp2 op, op 3 start/end) and
// logs ONLY the dwords that changed since the previous snapshot.
// No register is written; none of these is read-to-clear; no SMU message.
// Addresses are DCN segment-2 relative (seg 2) or absolute MP1 mailbox (seg 0),
// all from dcn_4_1_0_offset.h / the driver's own n48dal mailbox constants.
namespace n48psw {
struct Reg { uint8_t seg; uint32_t off; const char *name; };
constexpr Reg kRegs[] = {
    {2, 0x04f9, "ARB_DF_REQ_OUTSTAND"}, {2, 0x04fa, "ARB_SAT_LEVEL"}, {2, 0x04fb, "ARB_QOS_FORCE"},
    {2, 0x04fc, "ARB_DRAM_STATE_CNTL"}, {2, 0x04fd, "ARB_USR_RETRAINING_CNTL"},
    {2, 0x050a, "ARB_UCLK_PSTATE_WM_A"}, {2, 0x050c, "ARB_FCLK_PSTATE_WM_A"},
    {2, 0x051d, "ARB_UCLK_PSTATE_WM_B"}, {2, 0x051f, "ARB_FCLK_PSTATE_WM_B"},
    {2, 0x0524, "ARB_WATERMARK_CHANGE_CNTL"}, {2, 0x0526, "ARB_TIMEOUT_ENABLE"}, {2, 0x0527, "GLOBAL_TIMER_CNTL"},
    {2, 0x1b43, "OTG0_CONTROL"}, {2, 0x1b9f, "OTG0_PSTATE_REGISTER"},
    {2, 0x1c43, "OTG2_CONTROL"}, {2, 0x1c9f, "OTG2_PSTATE_REGISTER"},
    {2, 0x01e3, "DMCUB_SCRATCH0"}, {2, 0x01e4, "DMCUB_SCRATCH1"}, {2, 0x01e5, "DMCUB_SCRATCH2"},
    {2, 0x01e6, "DMCUB_SCRATCH3"}, {2, 0x01e7, "DMCUB_SCRATCH4"}, {2, 0x01e8, "DMCUB_SCRATCH5"},
    {2, 0x01e9, "DMCUB_SCRATCH6"}, {2, 0x01ea, "DMCUB_SCRATCH7"}, {2, 0x01eb, "DMCUB_SCRATCH8"},
    {2, 0x01ec, "DMCUB_SCRATCH9"}, {2, 0x01ed, "DMCUB_SCRATCH10"}, {2, 0x01ee, "DMCUB_SCRATCH11"},
    {2, 0x01ef, "DMCUB_SCRATCH12"}, {2, 0x01f0, "DMCUB_SCRATCH13"}, {2, 0x01f1, "DMCUB_SCRATCH14"},
    {2, 0x01f2, "DMCUB_SCRATCH15"},
    {0, 0x16282, "PPSMC_MSG"}, {0, 0x16292, "PPSMC_ARG"}, {0, 0x1629a, "PPSMC_RESP"},
    {0, 0x1628a, "DAL_MSG"}, {0, 0x16273, "DAL_ARG"}, {0, 0x16274, "DAL_RESP"},
};
constexpr unsigned N = sizeof(kRegs) / sizeof(kRegs[0]);
static_assert(N <= 64, "change mask is 64 bits");
inline bool address(const Reg &r, uint32_t seg2, uint64_t mmioDwords, uint32_t &abs) {
    const uint64_t a = r.seg == 2 ? uint64_t(seg2) + r.off : r.seg == 0 ? uint64_t(r.off) : ~0ull;
    if (r.seg == 2 && !seg2) return false;
    if (a >= mmioDwords || a > 0xffffffffull) return false;
    abs = uint32_t(a); return true;
}
struct State { bool have = false; uint32_t seq = 0; uint32_t v[N]{}; };
// Reads every dword (Read: bool(uint32_t abs, uint32_t &value)); unreadable -> 0xffffffff.
// Returns the change mask versus the previous snapshot (all bits on the first one) and
// fills `prev` with the old values. State then holds the new values.
template <class Read> uint64_t take(State &s, uint32_t seg2, uint64_t mmioDwords, Read rd,
                                    uint32_t (&now)[N], uint32_t (&prev)[N]) {
    uint64_t mask = 0;
    for (unsigned i = 0; i < N; ++i) {
        uint32_t abs = 0, v = 0xffffffffu;
        if (!address(kRegs[i], seg2, mmioDwords, abs) || !rd(abs, v)) v = 0xffffffffu;
        now[i] = v; prev[i] = s.v[i];
        if (!s.have || v != s.v[i]) mask |= 1ull << i;
    }
    for (unsigned i = 0; i < N; ++i) s.v[i] = now[i];
    s.have = true; ++s.seq;
    return mask;
}
} // namespace n48psw
