// roadmap-4k160 UNI (18 Nov): fan settings for ANY RDNA4 board, not only the one whose tables were captured (smu_zero_rpm_profile.h).
// Pure: no kernel, no IO. Host test tests/uni/fan_generic_test.cpp.
//
// What it allows (all through the firmware's own OverDrive table, the way Linux smu_v14_0_2 does it):
//   - Zero RPM on / off            (FeatureCtrlMask bit 11, FanZeroRpmEnable)
//   - a 5-point fan curve           (FeatureCtrlMask bit 4, FanMode = manual linear, FanLinearTemp/PwmPoints[0..4])
// What it never does: a fixed fan speed, thermal limits, power limits, throttling, any other OverDrive field.
//
// Limits: the board's OWN OverDriveLimitsBasicMin / Max, read from the combo PPTable (table 1). Their place depends on the firmware's
// interface version (Linux v6.16 = IF 0x2e puts them at 2748 / 2844; the IF 0x33 firmware this driver loads on Navi 48 at 4092 / 4188),
// so they are LOCATED by structure: exactly one pair of 96-byte blocks, 96 bytes apart, with equal feature masks and every fan field
// min <= max inside physical ranges. No pair, or more than one: no fan setting at all.
//
// On top of the board's limits this driver adds its own floor ("sorun yaşamasın"): the curve's last point must be at least 50 % and at
// most 95 C, temperatures strictly rising, speeds never falling.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace n48fan {

constexpr uint32_t OdBytes = 156, LimitsBytes = 96, Points = 5;
constexpr uint32_t BitFanCurve = 4, BitZeroFan = 11, BitCount = 14;
// OverDriveTable_t (smu14_driver_if_v14_0.h): byte offsets
constexpr uint32_t OdMask = 0, OdPwm = 40, OdTemp = 46, OdFanMinPwm = 52, OdTargetT = 58, OdZero = 60, OdZeroStop = 61, OdFanMode = 62, OdMaxOp = 63;
// OverDriveLimits_t: byte offsets
constexpr uint32_t LimMask = 0, LimPwm = 36, LimTemp = 42, LimFanMinPwm = 48, LimTargetT = 54, LimZero = 56, LimMaxOp = 57;
// Fields the firmware rewrites on its own between two reads (GfxclkFmaxVmax / its temperature): never compared, copied verbatim.
constexpr bool dynamicField(uint32_t i) { return i >= 84 && i <= 86; }
constexpr uint8_t ModeAuto = 0, ModeManualLinear = 1;
constexpr uint8_t SafeLastPwm = 50, SafeLastTempC = 95;

inline uint16_t u16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t u32(const uint8_t *p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }

struct Limits {
    bool valid = false;
    uint32_t offset = 0, mask = 0, candidates = 0;
    uint8_t tempMin = 0, tempMax = 0, pwmMin = 0, pwmMax = 0, zeroMax = 0, maxOpMax = 0;
    bool curve() const { return valid && ((mask >> BitFanCurve) & 1u); }
    bool zero() const { return valid && ((mask >> BitZeroFan) & 1u) && zeroMax >= 1; }
};

// One 96-byte OverDriveLimits pair at o (min) / o + 96 (max)?
inline bool limitsPair(const uint8_t *c, uint32_t o) {
    const uint8_t *mn = c + o, *mx = c + o + LimitsBytes;
    const uint32_t m = u32(mn + LimMask);
    if (!m || m != u32(mx + LimMask) || (m >> BitCount)) return false;
    if (!((m >> BitFanCurve) & 1u) && !((m >> BitZeroFan) & 1u)) return false;   // a pair without any fan feature is not what we look for
    for (uint32_t i = 0; i < 6; ++i) {
        if (mn[LimPwm + i] > mx[LimPwm + i] || mx[LimPwm + i] > 100) return false;
        if (mn[LimTemp + i] > mx[LimTemp + i] || mx[LimTemp + i] > 125 || !mx[LimTemp + i]) return false;
    }
    if (u16(mn + LimFanMinPwm) > u16(mx + LimFanMinPwm) || u16(mx + LimFanMinPwm) > 100) return false;
    if (u16(mn + LimTargetT) > u16(mx + LimTargetT) || u16(mx + LimTargetT) > 125) return false;
    if (mn[LimZero] > mx[LimZero] || mx[LimZero] > 1) return false;
    if (mn[LimMaxOp] > mx[LimMaxOp] || mx[LimMaxOp] > 125 || mx[LimMaxOp] < 60) return false;
    return true;
}

inline Limits locateLimits(const uint8_t *combo, uint32_t bytes) {
    Limits l;
    if (!combo || bytes < 2 * LimitsBytes) return l;
    for (uint32_t o = 0; o + 2 * LimitsBytes <= bytes; o += 4) {
        if (!limitsPair(combo, o)) continue;
        if (++l.candidates == 1) l.offset = o;
    }
    if (l.candidates != 1) return Limits{false, 0, 0, l.candidates};
    const uint8_t *mn = combo + l.offset, *mx = mn + LimitsBytes;
    l.valid = true; l.mask = u32(mn);
    l.tempMin = mn[LimTemp]; l.tempMax = mx[LimTemp]; l.pwmMin = mn[LimPwm]; l.pwmMax = mx[LimPwm];
    for (uint32_t i = 1; i < 6; ++i) {   // the tightest range over all points
        if (mn[LimTemp + i] > l.tempMin) l.tempMin = mn[LimTemp + i];
        if (mx[LimTemp + i] < l.tempMax) l.tempMax = mx[LimTemp + i];
        if (mn[LimPwm + i] > l.pwmMin) l.pwmMin = mn[LimPwm + i];
        if (mx[LimPwm + i] < l.pwmMax) l.pwmMax = mx[LimPwm + i];
    }
    l.zeroMax = mx[LimZero]; l.maxOpMax = mx[LimMaxOp];
    if (l.tempMin >= l.tempMax || l.pwmMin > l.pwmMax) return Limits{false, 0, 0, l.candidates};
    return l;
}

// The current OverDrive table as the firmware exported it: possible values only, nothing pending in the mask.
inline bool plausibleOd(const uint8_t *od) {
    if (u32(od + OdMask) != 0) return false;
    if (od[OdZero] > 1 || od[OdFanMode] > 1 || !od[OdMaxOp] || od[OdMaxOp] > 125 || u16(od + OdTargetT) > 125 || u16(od + OdFanMinPwm) > 100) return false;
    for (uint32_t i = 0; i < 6; ++i) if (od[OdPwm + i] > 100 || od[OdTemp + i] > 125) return false;
    return true;
}

enum class Reason : uint32_t { None, NoRequest, Limits, Unsupported, Format, Order, Range, Safety, Od };
inline const char *reasonName(Reason r) {
    switch (r) {
    case Reason::None: return "ok"; case Reason::NoRequest: return "no request"; case Reason::Limits: return "board limits not found";
    case Reason::Unsupported: return "not supported by this board"; case Reason::Format: return "curve text malformed";
    case Reason::Order: return "curve not rising"; case Reason::Range: return "outside the board's limits";
    case Reason::Safety: return "below the driver's safety floor"; case Reason::Od: return "current OverDrive table not plausible";
    }
    return "?";
}

struct Request {
    int zero = -1;                       // -1 leave as is, 0 Zero RPM off (fans always turn), 1 Zero RPM on
    bool curve = false;
    uint8_t temp[Points]{}, pwm[Points]{};
    bool any() const { return zero >= 0 || curve; }
};

// "t:p,t:p,t:p,t:p,t:p" (hotspot C : fan %), exactly five points, decimal only, no spaces. Anything else: Format.
inline Reason parseCurve(const char *s, size_t len, Request &r) {
    r.curve = false;
    if (!s) return Reason::Format;
    size_t i = 0;
    for (uint32_t k = 0; k < Points; ++k) {
        for (int half = 0; half < 2; ++half) {
            uint32_t v = 0, digits = 0;
            while (i < len && s[i] >= '0' && s[i] <= '9') { v = v * 10 + uint32_t(s[i] - '0'); ++i; if (++digits > 3) return Reason::Format; }
            if (!digits || v > 255) return Reason::Format;
            if (half == 0) { r.temp[k] = uint8_t(v); if (i >= len || s[i] != ':') return Reason::Format; ++i; }
            else r.pwm[k] = uint8_t(v);
        }
        if (k + 1 < Points) { if (i >= len || s[i] != ',') return Reason::Format; ++i; }
    }
    while (i < len && s[i] == '\0') ++i;   // NVRAM strings may carry their terminator
    if (i != len) return Reason::Format;
    r.curve = true;
    return Reason::None;
}

inline Reason validate(const Request &r, const Limits &l, const uint8_t *od) {
    if (!r.any()) return Reason::NoRequest;
    if (!l.valid) return Reason::Limits;
    if (!plausibleOd(od)) return Reason::Od;
    if (r.zero >= 0 && (!l.zero() || r.zero > 1)) return Reason::Unsupported;
    if (r.curve) {
        if (!l.curve()) return Reason::Unsupported;
        for (uint32_t k = 0; k < Points; ++k) {
            if (r.temp[k] < l.tempMin || r.temp[k] > l.tempMax || r.pwm[k] < l.pwmMin || r.pwm[k] > l.pwmMax) return Reason::Range;
            if (k && (r.temp[k] <= r.temp[k - 1] || r.pwm[k] < r.pwm[k - 1])) return Reason::Order;
        }
        if (r.pwm[Points - 1] < SafeLastPwm || r.temp[Points - 1] > SafeLastTempC) return Reason::Safety;
        if (r.temp[Points - 1] >= od[OdMaxOp]) return Reason::Safety;   // the last point must be below the board's own operating maximum
    }
    return Reason::None;
}

// The upload: the firmware's own fresh table with only the requested fields changed (Linux od_edit + commit, one table).
inline bool build(const Request &r, const uint8_t *od, uint8_t *out) {
    for (uint32_t i = 0; i < OdBytes; ++i) out[i] = od[i];
    uint32_t mask = 0;
    if (r.zero >= 0) { mask |= 1u << BitZeroFan; out[OdZero] = uint8_t(r.zero); }
    if (r.curve) {
        mask |= 1u << BitFanCurve; out[OdFanMode] = ModeManualLinear;
        for (uint32_t k = 0; k < Points; ++k) { out[OdTemp + k] = r.temp[k]; out[OdPwm + k] = r.pwm[k]; }
    }
    out[0] = uint8_t(mask); out[1] = uint8_t(mask >> 8); out[2] = uint8_t(mask >> 16); out[3] = uint8_t(mask >> 24);
    return mask != 0;
}

// A readback after the upload is the request in force: every byte as uploaded (the mask may read back as 0 or as sent, the dynamic
// fields may move), nothing else changed.
inline bool inForce(const uint8_t *payload, const uint8_t *readback) {
    const uint32_t m = u32(readback);
    if (m != 0 && m != u32(payload)) return false;
    for (uint32_t i = 4; i < OdBytes; ++i) if (!dynamicField(i) && readback[i] != payload[i]) return false;
    return true;
}

} // namespace n48fan
