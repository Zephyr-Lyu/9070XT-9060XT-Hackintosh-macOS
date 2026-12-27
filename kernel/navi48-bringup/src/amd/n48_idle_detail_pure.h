// 0.1.214, issue #37 (diagnosis only): what keeps the graphics core "busy" when CP_CPF_STATUS shows CPF_BUSY alone (0x80000000)?
//
// One RX 9070 XT (on an Intel board) goes into that state with the first scheduler command after the first graphics doorbells and never
// leaves it: 0 of 65000 ticks idle, so the firmware holds the top clock, about 110 W at the desktop. Every other card in our logs is idle
// at the same step. CPF_BUSY is a summary bit. CP_CPF_BUSY_STAT, the only detail word the driver has read so far, was 0 there; the
// scheduler's (MES) side has its own word, CP_CPF_BUSY_STAT2, and the compute side has CP_CPC_BUSY_STAT / _STAT2.
//
// READS ONLY. The list is a part of what Linux prints after a hang (gfx_v12_0.c, gc_reg_list_12_0), so each of them may be read while the
// core runs. CP_MES_HEADER_DUMP of that list is left out on purpose: every read of it moves to the next word. No register is written, no
// command is sent and nothing decides on these values.
//   - idle_trace(): more lines per step of the start-up test, only when the core is not idle there
//   - the idle tick: a sample at the first and then every kSampleEvery-th tick in the CPF_BUSY-alone state; per statistics interval one
//     record of the bits that were set in EVERY sample ("all") and in ANY sample ("any"), at most kMaxReports times per boot. A core that
//     never shows the state never gets here.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace n48idledet {

struct Reg { uint16_t off; uint8_t bidx; const char *name; };      // gc_12_0_0_offset.h: regNAME, regNAME_BASE_IDX
constexpr Reg kBits[] = {
    { 0x0e28, 0, "CPF_BUSY_STAT" },       // CP_CPF_BUSY_STAT
    { 0x0e33, 0, "CPF_BUSY_STAT2" },      // CP_CPF_BUSY_STAT2
    { 0x0e29, 0, "CPF_STALLED" },         // CP_CPF_STALLED_STAT1
    { 0x0e25, 0, "CPC_BUSY_STAT" },       // CP_CPC_BUSY_STAT
    { 0x0e2a, 0, "CPC_BUSY_STAT2" },      // CP_CPC_BUSY_STAT2
    { 0x0e26, 0, "CPC_STALLED" },         // CP_CPC_STALLED_STAT1
    { 0x0f3d, 0, "CP_STALLED1" },         // CP_STALLED_STAT1
    { 0x0f3e, 0, "CP_STALLED2" },         // CP_STALLED_STAT2
    { 0x0f3c, 0, "CP_STALLED3" },         // CP_STALLED_STAT3
    { 0x0da7, 0, "GRBM_STATUS3" },        // GRBM_STATUS3
    { 0x1f56, 0, "CPF_UTCL1" },           // CPF_UTCL1_STATUS
    { 0x1f55, 0, "CPC_UTCL1" },           // CPC_UTCL1_STATUS
    { 0x1f54, 0, "CPG_UTCL1" },           // CPG_UTCL1_STATUS
    { 0x15d0, 0, "VM_FAULT" },            // GCVM_L2_PROTECTION_FAULT_STATUS_LO32
    { 0x1ddb, 0, "GFX_ERROR" },           // CP_GFX_ERROR
    { 0x1e72, 0, "GFX_HPD" },             // CP_GFX_HPD_STATUS0
    { 0x2807, 1, "MES_CNTL" },            // CP_MES_CNTL
};
// Program counters: "all" and "any" mean nothing for them; the last value, and how often it differed from the sample before.
constexpr Reg kPcs[] = {
    { 0x2813, 1, "MES_PC" },              // CP_MES_INSTR_PNTR
    { 0x2908, 1, "MEC_PC" },              // CP_MEC_RS64_INSTR_PNTR
    { 0x2a44, 1, "GFX_PC0" },             // CP_GFX_RS64_INSTR_PNTR0
    { 0x2a45, 1, "GFX_PC1" },             // CP_GFX_RS64_INSTR_PNTR1
};
constexpr uint32_t kNumBits = sizeof(kBits) / sizeof(kBits[0]), kNumPcs = sizeof(kPcs) / sizeof(kPcs[0]);
constexpr uint32_t kSampleEvery = 64u, kMinSamples = 4u, kMaxReports = 12u;

struct Sample { uint32_t bits[kNumBits]; uint32_t pcs[kNumPcs]; };
template <class Read> inline void take(Sample &s, Read rd) {      // rd(offset, base index)
    for (uint32_t i = 0; i < kNumBits; i++) s.bits[i] = rd(kBits[i].off, kBits[i].bidx);
    for (uint32_t i = 0; i < kNumPcs; i++) s.pcs[i] = rd(kPcs[i].off, kPcs[i].bidx);
}

struct Record {
    uint32_t n, ticks;
    uint32_t all[kNumBits], any[kNumBits], pc[kNumPcs], moved[kNumPcs];
};
inline void clear(Record &r) {
    r.n = r.ticks = 0u;
    for (uint32_t i = 0; i < kNumBits; i++) r.all[i] = r.any[i] = 0u;
    for (uint32_t i = 0; i < kNumPcs; i++) r.pc[i] = r.moved[i] = 0u;
}
// A tick that saw the state: take a sample now? The first one of an interval at once, then every kSampleEvery-th.
inline bool due(Record &r) { return r.ticks++ % kSampleEvery == 0u; }
inline void add(Record &r, const Sample &s) {
    for (uint32_t i = 0; i < kNumBits; i++) { r.all[i] = r.n == 0u ? s.bits[i] : (r.all[i] & s.bits[i]); r.any[i] |= s.bits[i]; }
    for (uint32_t i = 0; i < kNumPcs; i++) { if (r.n != 0u && r.pc[i] != s.pcs[i]) r.moved[i]++; r.pc[i] = s.pcs[i]; }
    r.n++;
}
constexpr bool report_now(const Record &r, uint32_t reported) { return r.n >= kMinSamples && reported < kMaxReports; }

// The text, in pieces that fit one log line (n48_logf cuts at 511 characters). `format` is snprintf (the kernel's or the host's), `emit` gets
// each finished piece. Words that are 0 are left out, except CPF_BUSY_STAT2: that one is the question, so its 0 is an answer too.
constexpr size_t kPiece = 360, kItem = 64;
template <class Format, class Emit> struct Out {
    Format format; Emit emit; char line[kPiece]; size_t n;
    void flush() { if (n != 0u) { line[n] = '\0'; emit(static_cast<const char *>(line)); n = 0u; } }
    void item(const char *t, int len) {
        const size_t k = len < 0 ? 0u : (size_t)len >= kItem ? kItem - 1u : (size_t)len;
        if (n + k + 1u > kPiece) flush();
        for (size_t i = 0; i < k; i++) line[n + i] = t[i];
        n += k;
    }
};
constexpr bool shown(uint32_t i, uint32_t v) { return v != 0u || i == 1u; }
template <class Format, class Emit> inline void print(const Sample &s, Format format, Emit emit) {
    Out<Format, Emit> o { format, emit, {}, 0u }; char t[kItem];
    for (uint32_t i = 0; i < kNumBits; i++) if (shown(i, s.bits[i])) o.item(t, format(t, sizeof(t), " %s=%#x", kBits[i].name, s.bits[i]));
    for (uint32_t i = 0; i < kNumPcs; i++) o.item(t, format(t, sizeof(t), " %s=%#x", kPcs[i].name, s.pcs[i]));
    o.flush();
}
template <class Format, class Emit> inline void print(const Record &r, Format format, Emit emit) {      // all/any, and value(times it moved)
    Out<Format, Emit> o { format, emit, {}, 0u }; char t[kItem];
    for (uint32_t i = 0; i < kNumBits; i++) if (shown(i, r.any[i])) o.item(t, format(t, sizeof(t), " %s=%#x/%#x", kBits[i].name, r.all[i], r.any[i]));
    for (uint32_t i = 0; i < kNumPcs; i++) o.item(t, format(t, sizeof(t), " %s=%#x(%u)", kPcs[i].name, r.pc[i], r.moved[i]));
    o.flush();
}
} // namespace n48idledet
