// REVIEW 960: power hints to the SMU for the time the VCN is powered (pure part: the two request words and their limits).
//
// WHY (17 Nov 2026, card, Bringup 0.0.959): a 3840x2160 picture takes the encoder 4 - 5 ms when pictures follow one another
// without a pause, and the same picture takes 17 ms (H.264) / 41 ms (HEVC) when one arrives every 16.7 ms: the time grows
// picture by picture over the first half second and then stays (enc1/bin/mtl series, pace=8000). The FCLK soft minimum
// (2400 MHz, 0.0.958), UCLK (held at 1258 MHz), the PCIe link speed and its ASPM L1 (off, 0.0.959) did not resolve
// the slowdown. Linux tells the firmware about the video
// work instead: amdgpu_vcn_ring_begin_use() switches the power profile to PP_SMC_POWER_PROFILE_VIDEO, which reaches the
// firmware as SetWorkloadMask (0x24) with WORKLOAD_PPLIB_VIDEO_BIT, and takes it back when the VCN idles. This driver never
// sent a workload mask, so the firmware governs with its start-up profile throughout.
//
// 0.0.960 on the card (17 Nov 2026): every workload mask is acknowledged and changes nothing. What the encoder's speed follows
// is the VCN's own clock governor: a soft minimum on DCLK0 (PPCLK 4) of 2000 MHz for the time the VCN is powered brings a
// 3840x2160 H.264 picture at 60 pictures a second from ~20 ms to 5.3 ms (max 8.5 ms). HEVC latency still follows
// graphics activity. 0.0.962 can test individual graphics-idle and shared-clock sleep features.
// 0.0.961: a LIST of up to four hints, so that several clocks can be held together.
//
// The hints travel inside the ONE owned VCN power transaction (vcn50Transport), before its PowerUpVcn / PowerDownVcn.
// One entry = one 32-bit word, bits 31:28 its kind:
//   0, 1, 3, 4, 5  a soft minimum on that PPCLK id (GFXCLK, SOCCLK, FCLK, DCLK0, VCLK0): bits 15:0 MHz while the VCN is
//                  powered, bits 27:16 MHz to return to at power-down
//   8              the workload mask: bits 15:0 mask while powered, bits 27:16 mask to return to (0 = DEFAULT only)
//   9              suspend one running PMFW feature. Bits 27:0 select exactly one of the four masks below.
//  10              (0xA0000000 exactly) data-fabric C-states: SetExternalClientDfCstateAllow (0x3B) 0 = disallow while the VCN is
//                  powered, 1 = allow after (Linux smu_v14_0_2_set_df_cstate, enum pp_df_cstate: DISALLOW 0, ALLOW 1; allowed
//                  is the firmware's default, Linux disallows them only around RAS / XGMI work). Claude's addition to Astra's 962.
// An entry that does not pass its check is no request; two entries of the same kind are not accepted (the list is dropped).
#pragma once
#include <stdint.h>
namespace n48vhint {
constexpr unsigned kMaxHints = 4;
// smu14_driver_if_v14_0.h: WORKLOAD_PPLIB_DEFAULT_BIT 0, FULL_SCREEN_3D 1, VIDEO 3, WINDOW_3D 7. COMPUTE (Linux switches the
// deep-sleep features with it) and CUSTOM (needs a coefficient table) are not offered.
constexpr uint32_t kWorkloadBits = 0x8Bu;
constexpr uint32_t kMsgSetWorkloadMask = 0x24u, kMsgSetSoftMinByFreq = 0x19u;
// smu_v14_0_2_ppsmc.h and smu14_driver_if_v14_0.h, feature numbers in the low word.
constexpr uint32_t kGetRunningLow = 0x0cu, kDisableLow = 0x0au, kEnableLow = 0x08u;
constexpr uint32_t feature_mask(uint32_t w) {
    switch (w) {
        case 0x90000400u: return 1u << 10; // DS_GFXCLK
        case 0x90000800u: return 1u << 11; // DS_SOCCLK
        case 0x90001000u: return 1u << 12; // DS_FCLK
        case 0x90040000u: return 1u << 18; // GFXOFF
        default: return 0;
    }
}
constexpr uint32_t kind(uint32_t w) { return w >> 28; }
// PPCLK_GFXCLK 0, PPCLK_SOCCLK 1 (this firmware: 417 .. 1476 MHz), PPCLK_FCLK 3 (313 .. 2400), PPCLK_DCLK_0 4, PPCLK_VCLK_0 5.
// UCLK (2) and the display clocks belong to the display owner and are not offered.
constexpr bool clock_ok(uint32_t c) { return c == 0u || c == 1u || c == 3u || c == 4u || c == 5u; }
constexpr uint32_t clock_max(uint32_t c) { return c == 0u ? 3500u : c == 1u ? 1476u : c == 3u ? 2400u : 2000u; }
constexpr bool min_ok(uint32_t w) {
    const uint32_t mhz = w & 0xffffu, rest = (w >> 16) & 0xfffu;
    return clock_ok(kind(w)) && mhz >= 100u && mhz <= clock_max(kind(w)) && rest >= 100u && rest <= mhz;
}
constexpr bool wl_ok(uint32_t w) {
    return kind(w) == 8u && (w & 0xffffu) && !((w & 0xffffu) & ~kWorkloadBits) && !(((w >> 16) & 0xfffu) & ~kWorkloadBits);
}
constexpr uint32_t kMsgDfCstateAllow = 0x3Bu, kDfCstateEntry = 0xA0000000u;
constexpr bool df_ok(uint32_t w) { return w == kDfCstateEntry; }
constexpr bool entry_ok(uint32_t w) { return min_ok(w) || wl_ok(w) || feature_mask(w) || df_ok(w); }
constexpr uint32_t entry_msg(uint32_t w, bool rest = false) {
    if (feature_mask(w)) return rest ? kEnableLow : kDisableLow;
    if (df_ok(w)) return kMsgDfCstateAllow;
    return wl_ok(w) ? kMsgSetWorkloadMask : min_ok(w) ? kMsgSetSoftMinByFreq : 0u;
}
// The message parameter: the workload mask, or clock id << 16 | MHz. rest = the value a power-down returns to.
constexpr uint32_t entry_param(uint32_t w, bool rest) {
    if (feature_mask(w)) return feature_mask(w);
    if (df_ok(w)) return rest ? 1u : 0u;
    return wl_ok(w) ? (rest ? ((((w >> 16) & 0xfffu) != 0u) ? ((w >> 16) & 0xfffu) : 1u) : (w & 0xffffu))
         : min_ok(w) ? (kind(w) << 16) | (rest ? ((w >> 16) & 0xfffu) : (w & 0xffffu)) : 0u;
}
// A list in its text form: up to four "0x" + 1..8 hexadecimal digits, separated by commas. Returns the number of entries
// written to out (every one passes entry_ok, no kind twice), or -1 for any other text. "0x0" alone = an empty list (0).
inline int parse_list(const char *s, unsigned len, uint32_t out[kMaxHints]) {
    if (!s || !len) return -1;
    unsigned n = 0, i = 0;
    for (;;) {
        if (len - i < 3 || s[i] != '0' || (s[i + 1] != 'x' && s[i + 1] != 'X')) return -1;
        i += 2;
        uint32_t v = 0; unsigned digits = 0;
        for (; i < len && s[i] != ','; i++, digits++) {
            const char c = s[i];
            const unsigned d = c >= '0' && c <= '9' ? unsigned(c - '0') : c >= 'a' && c <= 'f' ? unsigned(c - 'a' + 10) : c >= 'A' && c <= 'F' ? unsigned(c - 'A' + 10) : 16u;
            if (d > 15u || digits >= 8u) return -1;
            v = (v << 4) | d;
        }
        if (!digits) return -1;
        if (!v) return (!n && i == len) ? 0 : -1;
        if (!entry_ok(v) || n >= kMaxHints) return -1;
        for (unsigned k = 0; k < n; k++) if (kind(out[k]) == kind(v)) return -1;
        out[n++] = v;
        if (i == len) break;
        i++;                                   // the comma
        if (i == len) return -1;
    }
    return int(n);
}
static_assert(df_ok(0xA0000000u) && entry_ok(0xA0000000u) && entry_msg(0xA0000000u) == 0x3Bu && entry_msg(0xA0000000u, true) == 0x3Bu &&
              entry_param(0xA0000000u, false) == 0u && entry_param(0xA0000000u, true) == 1u && !entry_ok(0xA0000001u) && !entry_ok(0xA0000002u) &&
              !feature_mask(0xA0000000u), "DF C-state entry");
static_assert(wl_ok(0x80010009u) && entry_param(0x80010009u, false) == 9u && entry_param(0x80010009u, true) == 1u && entry_param(0x80000008u, true) == 1u, "DEFAULT + VIDEO, back to DEFAULT");
static_assert(!wl_ok(0x80000000u) && !wl_ok(0x80000020u) && !wl_ok(0x80000040u) && !wl_ok(0x80200009u) && !entry_ok(0u) && !entry_ok(0x00010009u), "workload limits");
static_assert(min_ok(0x406407d0u) && entry_msg(0x406407d0u) == 0x19u && entry_param(0x406407d0u, false) == 0x407d0u && entry_param(0x406407d0u, true) == 0x40064u, "DCLK0 2000 / 100");
static_assert(min_ok(0x31390960u) && entry_param(0x31390960u, false) == 0x30960u && entry_param(0x31390960u, true) == 0x30139u && !min_ok(0x31390961u), "FCLK 2400 / 313");
static_assert(min_ok(0x11a105c4u) && !min_ok(0x11a105c5u) && !min_ok(0x15c401a1u) && !min_ok(0x100005c4u) && !min_ok(0x206407d0u) && !min_ok(0x606407d0u) && min_ok(0x05dc0bb8u), "minimum limits");
}
