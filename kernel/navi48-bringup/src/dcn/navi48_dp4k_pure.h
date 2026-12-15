#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../Navi48MainRates.h"
#include "../vendor/rx4darwin/edid.hpp"
#include "navi48_edid_wide_pure.h"
#include "navi48_dp_linktest_pure.h"
#include "navi48_dp_dsc_preflight.h"
#include "../../../dcn41/dcn41_dp160_stream_target.h"
#include "../../../dcn41/dcn41_dp_dyn_profile.h"
#include "n48dml.h"

// Generalized non-reference 4K high-refresh DisplayPort 1.4 + FEC + DSC 1.2 + ODM 2:1 policy and helpers.
// Pure C++17, zero hardware IO, host-tested.
//
// Boot switch `navi48-dp4k` (OFF by default):
//   0 = off (reference monitor path and legacy foreign main-rates path unchanged)
//   1 = Tier 1: proven 720 MHz DISP/DPP floor & DPDTO0_INT <= 1 (< 1440 MHz pixclk)
//   2 = Tier 2: explicit elevated SMU floors up to 782 MHz (DID 23, 782.608 MHz) & pixclk <= 1580.831 MHz
namespace n48dp4k {

constexpr uint32_t kMaxHbr3Fec16bppKhz = 1580831u; // floor(810000 * 4 * 8 * 0.975822 / 16)
constexpr uint32_t kTier1MaxClockKhz   = 720000u;  // proven 720 MHz SMU floor (no SMU policy relaxation)
constexpr uint32_t kTier1MaxPixelKhz   = 1439999u; // strictly < 2 * 720 MHz so DPDTO0_INT <= 1
constexpr uint32_t kTier2MaxClockKhz   = 783000u;  // DID 23 = 782.608 MHz (explicit 750 / 782 MHz SMU floor)
constexpr uint32_t kMaxModes           = n48mainrates::kMaxRows;
constexpr uint64_t kConsole4kBytes     = 3840ull * 2160ull * 4ull;
constexpr uint64_t kCursorBytes        = 64ull * 1024ull;
constexpr uint64_t kMinBar0Bytes       = 512ull * 1024ull * 1024ull;

// Reserve 4K console footprint in chooseVramBase / finishVramPlan / apertureCheckWindow when
// Navi48Bringup starts before RDNA4FB while GOP's PE_Video is still < 4K. Zero hazard on any monitor.
constexpr uint64_t effective_console_len(uint64_t bootFbOff, uint64_t bootFbLen, uint32_t dp4kTier, bool isNavi48, uint64_t bar0Size) {
    if (bootFbOff != ~0ull && dp4kTier >= 1u && isNavi48 && bar0Size >= kMinBar0Bytes && bootFbLen < kConsole4kBytes)
        return kConsole4kBytes;
    return bootFbLen;
}

// Both console resize (RDNA4,ConsoleResized) AND clear VRAM base above 4K console + 64 KiB cursor
// must hold before promoting OTG0 to 3840x2160, preventing pitch wrap and PSP/GART VRAM scanout.
constexpr bool promote_gate_ok(bool consoleResized, uint64_t bootFbOff, uint64_t vramBase) {
    if (!consoleResized || bootFbOff == ~0ull) return false;
    const uint64_t need = kConsole4kBytes + kCursorBytes;
    return bootFbOff <= ~0ull - need && vramBase >= bootFbOff + need;
}

inline uint32_t level(bool argPresent, uint32_t argValue, bool safeBoot) {
    if (safeBoot || !argPresent) return 0u;
    return argValue == 1u ? 1u : argValue == 2u ? 2u : 0u;
}

inline dcn41_dp_dyn_timing to_dyn_timing(const Edid::DetailedTiming &t) {
    dcn41_dp_dyn_timing out{};
    out.h_active = t.hActive;
    out.v_active = t.vActive;
    out.h_total = t.hTotal();
    out.v_total = t.vTotal();
    out.h_front = t.hSyncOffset;
    out.h_sync = t.hSyncWidth;
    out.v_front = t.vSyncOffset;
    out.v_sync = t.vSyncWidth;
    out.pixel_khz = t.pixelClockKHz;
    out.h_sync_neg = !t.hSyncPositive;
    out.v_sync_neg = !t.vSyncPositive;
    return out;
}

// CTA-861-G 4K VIC timings not in the base rx4darwin VIC table (VIC 117 = 4K100, VIC 118 = 4K120).
inline bool vic_4k_timing(uint8_t vic, Edid::DetailedTiming &out) {
    if (vic == 117u) {
        out = Edid::DetailedTiming{ 1188000u, 3840u, 1440u, 1056u, 88u, 2160u, 90u, 8u, 10u, true, true, false };
        return true;
    }
    if (vic == 118u) {
        out = Edid::DetailedTiming{ 1188000u, 3840u, 560u, 176u, 88u, 2160u, 90u, 8u, 10u, true, true, false };
        return true;
    }
    return Edid::vicTiming(vic, out);
}

enum class RxCheck : uint32_t {
    Ok = 0, SinkCaps, MstUnsupported, PowerState, LttprPresent, DscCaps, PpsRejected
};

// Generic DP 1.4 HBR3 + FEC + DSC 1.2 sink qualification (no ASUS byte-exact check).
inline RxCheck qualify_sink(const uint8_t base[16], const uint8_t ext[16],
                            const uint8_t dsc[16], const uint8_t fec[1],
                            uint8_t mst, uint8_t power, const uint8_t lttpr[4],
                            uint32_t pixel_khz,
                            n48dplt::Waits &waits,
                            n48dp120::Caps *capsOut = nullptr) {
    waits = n48dplt::Waits{0u, 0u};
    if (!base || !dsc || !fec || !lttpr) return RxCheck::SinkCaps;
    const uint8_t *useExt = (base[0x0e] & 0x80u) ? ext : nullptr;
    if (n48dplt::sink_check(base, useExt, waits) != n48dplt::SinkOk) return RxCheck::SinkCaps;
    if ((mst & 0x01u) != 0u) return RxCheck::MstUnsupported;
    if ((power & 0x07u) != 0x01u) return RxCheck::PowerState;
    if (lttpr[0] != 0u || lttpr[1] != 0u || lttpr[2] != 0u || lttpr[3] != 0u) return RxCheck::LttprPresent;
    n48dp120::Caps caps{};
    if (n48dp120::parse_caps_for_rate(dsc, 16u, fec, 1u, caps, pixel_khz) != n48dp120::Check::Ok) return RxCheck::DscCaps;
    n48dp120::PpsInfo pps{};
    if (n48dp120::inspect_pps(dcn41_dp160_stream_pps, sizeof(dcn41_dp160_stream_pps), caps, pps) != n48dp120::Check::Ok)
        return RxCheck::PpsRejected;
    if (capsOut) *capsOut = caps;
    return RxCheck::Ok;
}

// Compute required SMU floor (MHz) for a DML clock pair, or 0 if outside the requested tier.
inline uint32_t required_floor_mhz(uint32_t tier, uint32_t pixel_khz, uint32_t disp_khz, uint32_t dpp_khz) {
    if (tier == 0u || pixel_khz == 0u || pixel_khz > kMaxHbr3Fec16bppKhz) return 0u;
    const uint32_t peak = disp_khz > dpp_khz ? disp_khz : dpp_khz;
    if (peak == 0u) return 0u;
    if (peak <= kTier1MaxClockKhz && pixel_khz <= kTier1MaxPixelKhz) return 720u;
    if (tier < 2u) return 0u;
    if (peak <= 750000u) return 750u;
    if (peak <= kTier2MaxClockKhz) return 782u;
    return 0u;
}

inline uint32_t floor_dml_clock_khz(uint32_t floorMhz) {
    return floorMhz == 782u ? 782608u : floorMhz == 750u ? 750000u : 720000u;
}

// Find the preferred 4K@60 (or lowest valid 4K <= 65 Hz) base timing in an EDID.
inline bool find_4k60_base(const uint8_t *edid, uint32_t len, Edid::DetailedTiming &out) {
    if (!edid || len < Edid::BlockSize || !Edid::baseBlockValid(edid, len)) return false;
    Edid::BaseInfo base{};
    if (!Edid::parseBaseBlock(edid, len, base)) return false;
    auto is_4k60 = [](const Edid::DetailedTiming &t) {
        if (t.interlaced || t.hActive != 3840u || t.vActive != 2160u || t.pixelClockKHz < 500000u || t.pixelClockKHz > 650000u) return false;
        const uint32_t mhz = t.refreshMilliHz();
        return mhz >= 58000u && mhz <= 62000u && t.hBlank > t.hSyncOffset + t.hSyncWidth && t.vBlank > t.vSyncOffset + t.vSyncWidth;
    };
    for (size_t i = 0; i < base.dtdCount; ++i) {
        if (is_4k60(base.dtds[i])) { out = base.dtds[i]; return true; }
    }
    if (len >= 2u * Edid::BlockSize && Edid::blockChecksumOk(edid + Edid::BlockSize)) {
        Edid::CtaCaps cta{};
        if (Edid::parseCtaBlock(edid + Edid::BlockSize, cta)) {
            for (size_t i = 0; i < cta.dtdCount && i < Edid::MaxCtaDtds; ++i)
                if (is_4k60(cta.dtds[i])) { out = cta.dtds[i]; return true; }
            for (size_t i = 0; i < cta.vicCount && i < 32u; ++i) {
                Edid::DetailedTiming t{};
                if (vic_4k_timing(cta.vics[i], t) && is_4k60(t)) { out = t; return true; }
            }
        }
    }
    return false;
}

struct ModeCandidate {
    uint32_t id;          // 1 = 4K60 boot/rest mode, 2..kMaxModes = high-refresh DSC+ODM modes
    uint32_t hz;          // rounded integer refresh rate (60, 120, 144, 160, 165, 170, ...)
    uint32_t milliHz;     // exact refresh in mHz
    uint32_t floorMhz;    // 0 for id 1, else 720 / 750 / 782
    uint32_t minDispKhz;  // DML minimum DISPCLK kHz
    uint32_t minDppKhz;   // DML minimum DPPCLK kHz
    Edid::DetailedTiming timing;
};

struct ModeTable {
    uint32_t count;
    ModeCandidate rows[kMaxModes];
};

// Harvest progressive 3840x2160 modes from Base DTDs + CTA DTDs/VICs (incl. VIC 117/118) + DisplayID.
// `evalDml(timing, minDispKhz, minDppKhz)` runs DML 2.1 with clocks=0 to discover minimum required clocks;
// returns false if DML rejects the timing.
template <class EvalDmlFn>
inline bool collect_4k_modes(const uint8_t *edid, uint32_t len,
                             const Edid::DetailedTiming &base60,
                             uint32_t tier,
                             EvalDmlFn evalDml,
                             ModeTable &out) {
    out = ModeTable{};
    if (!edid || len < Edid::BlockSize || tier == 0u) return false;
    if (base60.hActive != 3840u || base60.vActive != 2160u || base60.interlaced || !base60.pixelClockKHz) return false;

    out.rows[0] = ModeCandidate{ 1u, (base60.refreshMilliHz() + 500u) / 1000u, base60.refreshMilliHz(), 0u, 0u, 0u, base60 };
    out.count = 1u;

    Edid::DetailedTiming raw[32]{};
    uint32_t rawCount = 0u;
    auto push_raw = [&](const Edid::DetailedTiming &t) {
        if (rawCount >= 32u || t.interlaced || t.hActive != 3840u || t.vActive != 2160u) return;
        if (t.pixelClockKHz == 0u || t.pixelClockKHz > kMaxHbr3Fec16bppKhz) return;
        if (t.hBlank <= t.hSyncOffset + t.hSyncWidth || t.vBlank <= t.vSyncOffset + t.vSyncWidth) return;
        const uint32_t mhz = t.refreshMilliHz();
        const uint32_t hz = (mhz + 500u) / 1000u;
        if (hz < 100u || hz > 240u) return;
        for (uint32_t i = 0; i < rawCount; ++i) {
            const uint32_t rhz = (raw[i].refreshMilliHz() + 500u) / 1000u;
            if (rhz == hz) return; // deduplicate by integer refresh rate (keeps first EDID source)
        }
        raw[rawCount++] = t;
    };

    Edid::BaseInfo base{};
    if (Edid::parseBaseBlock(edid, len, base)) {
        for (size_t i = 0; i < base.dtdCount; ++i) push_raw(base.dtds[i]);
    }
    uint32_t blocks = len / (uint32_t)Edid::BlockSize;
    if (blocks > (uint32_t)edid[126] + 1u) blocks = (uint32_t)edid[126] + 1u;
    if (blocks > n48edidw::kMaxBlocks) blocks = n48edidw::kMaxBlocks;
    for (uint32_t bi = 1u; bi < blocks; ++bi) {
        const uint8_t *b = edid + (size_t)bi * Edid::BlockSize;
        if (!Edid::blockChecksumOk(b)) continue;
        if (b[0] == n48edidw::kTagCta) {
            Edid::CtaCaps cta{};
            if (!Edid::parseCtaBlock(b, cta)) continue;
            for (size_t k = 0; k < cta.dtdCount && k < Edid::MaxCtaDtds; ++k) push_raw(cta.dtds[k]);
            for (size_t k = 0; k < cta.vicCount && k < 32u; ++k) {
                Edid::DetailedTiming vt{};
                if (vic_4k_timing(cta.vics[k], vt)) push_raw(vt);
            }
        } else if (b[0] == n48edidw::kTagDisplayId) {
            n48edidw::did_block(b, [&](const Edid::DetailedTiming &dt, uint32_t, uint32_t) { push_raw(dt); });
        }
    }

    // Sort candidates ascending by refresh rate so macOS displays an ordered menu.
    for (uint32_t i = 1u; i < rawCount; ++i) {
        const Edid::DetailedTiming key = raw[i];
        uint32_t j = i;
        while (j > 0u && raw[j - 1u].refreshMilliHz() > key.refreshMilliHz()) {
            raw[j] = raw[j - 1u];
            --j;
        }
        raw[j] = key;
    }

    for (uint32_t i = 0; i < rawCount && out.count < kMaxModes; ++i) {
        uint32_t minDisp = 0u, minDpp = 0u;
        if (!evalDml(raw[i], minDisp, minDpp)) continue;
        const uint32_t floorMhz = required_floor_mhz(tier, raw[i].pixelClockKHz, minDisp, minDpp);
        if (!floorMhz) continue;
        const uint32_t mhz = raw[i].refreshMilliHz();
        const uint32_t id = out.count + 1u;
        out.rows[out.count++] = ModeCandidate{ id, (mhz + 500u) / 1000u, mhz, floorMhz, minDisp, minDpp, raw[i] };
    }
    return out.count >= 2u;
}

inline bool rate_matches(uint32_t before, uint32_t after, uint64_t elapsed_us, uint32_t hz) {
    if (before == UINT32_MAX || after == UINT32_MAX) return false;
    if (elapsed_us < 1000000ull || elapsed_us > 1100000ull) return false;
    if (!(hz == 60u || (hz >= 100u && hz <= 240u))) return false;
    const uint64_t frames = (after - before) & 0xffffffu;
    const uint64_t want = elapsed_us * (uint64_t)hz;
    return frames * 1000000ull + 2000000ull >= want && frames * 1000000ull <= want + 2000000ull;
}

// Generic multi-rate reconciler (rateId 1 = 4K60 rest, rateId >= 2 = DSC+ODM high refresh).
// Switching between two distinct high-refresh rates always returns to 4K60 first.
enum class Act : uint32_t { None = 0, Return60 = 1, RoundHigh = 2 };
enum class LinkState : uint32_t { Boot60 = 0, LiveHigh = 1, Returned60 = 2, Busy = 3, Lost = 4 };

class Reconciler {
    uint32_t seen = 0, notReady = 0, runs = 0;
    bool have = false, gaveUp = false, dead = false, redo = false;
    uint64_t nextAt = 0;
public:
    void retrain() {
        if (dead) return;
        redo = true; notReady = 0; gaveUp = false; nextAt = 0;
    }
    void resetWake() {
        if (dead) return;
        notReady = 0; gaveUp = false; nextAt = 0;
    }
    Act decide(uint32_t wantId, uint32_t changes, uint64_t changedAtNs,
               LinkState link, uint32_t liveId, uint64_t now) {
        if (dead || wantId == 0u || wantId > kMaxModes) return Act::None;
        if (!have || changes != seen) { have = true; seen = changes; notReady = 0; gaveUp = false; nextAt = 0; }
        if (link != LinkState::LiveHigh) redo = false;
        Act a = Act::None;
        if (link == LinkState::LiveHigh && (wantId != liveId || redo)) a = Act::Return60;
        else if (link == LinkState::Returned60 && wantId >= 2u) a = Act::RoundHigh;
        if (a == Act::None || gaveUp) return Act::None;
        if (now < changedAtNs || now - changedAtNs < n48mainrates::SettleNs || now < nextAt) return Act::None;
        return a;
    }
    void result(Act a, uint32_t rc, uint64_t now) {
        if (a == Act::None) return;
        ++runs;
        if (rc == 0u) { notReady = 0; return; }
        if (rc == 2u || rc == 4u) {
            if (++notReady >= 30u) { gaveUp = true; redo = false; }
            else nextAt = now > UINT64_MAX - n48mainrates::RetryNs ? UINT64_MAX : now + n48mainrates::RetryNs;
            return;
        }
        if (rc == 3u) { dead = true; redo = false; return; }
        gaveUp = true; redo = false;
    }
    bool ended() const { return dead; }
    bool dropped() const { return gaveUp; }
    uint32_t attempts() const { return runs; }
    uint32_t refusals() const { return notReady; }
    bool pending(uint32_t wantId, LinkState link, uint32_t liveId) const {
        if (dead || gaveUp || wantId == 0u || wantId > kMaxModes) return false;
        if (link == LinkState::Busy) return true;
        if (link == LinkState::LiveHigh && (wantId != liveId || redo)) return true;
        if (link == LinkState::Returned60 && wantId >= 2u) return true;
        return false;
    }
};

} // namespace n48dp4k
