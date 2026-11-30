#ifndef RDNA4_CARDFACTS_HPP
#define RDNA4_CARDFACTS_HPP
#include <stdint.h>
#include <stddef.h>

// One startup-only snapshot. This budget bounds additional work between reads;
// it cannot interrupt a stalled PCIe transaction. No writes, polling or retry.
namespace n48facts {
constexpr uint32_t Count = 8;
constexpr uint64_t BudgetUs = 10000;
enum class Status : uint32_t { NotAttempted, Refused, Captured };
enum class Reason : uint32_t { None, Admission, Bounds, Time, Unreadable, Changed };
struct Snapshot {
    uint32_t version = 1, bytes = sizeof(Snapshot);
    Status status = Status::NotAttempted;
    Reason reason = Reason::None;
    uint32_t count = Count, firstCount = 0, secondCount = 0, reserved = 0;
    uint64_t startUs = 0, endUs = 0;
    uint32_t offsets[Count] {}, first[Count] {}, second[Count] {};
};
static_assert(sizeof(Snapshot) == 144, "snapshot wire layout");
inline bool board(uint32_t v, uint32_t d, uint32_t r, uint32_t sv, uint32_t sd) {
    return v == 0x1002 && d == 0x7550 && r == 0xc0 && sv == 0x148c && sd == 0x2435;
}
inline bool romRange(size_t bytes, size_t offset, size_t length) {
    return bytes >= 512 && bytes <= 2 * 1024 * 1024 && !(offset % 512) &&
           length >= 512 && !(length % 512) && offset <= bytes && length <= bytes - offset;
}
template <class Ready, class Now, class Read>
Snapshot capture(bool enabled, const uint32_t (&offsets)[Count], size_t aperture,
                 Ready ready, Now now, Read read) {
    Snapshot s;
    if (!enabled) return s;
    s.status = Status::Refused;
    s.reason = Reason::Admission;
    if (!ready()) return s;
    s.reason = Reason::Bounds;
    for (uint32_t i = 0; i < Count; ++i) {
        s.offsets[i] = offsets[i];
        if ((offsets[i] & 3) || uint64_t(offsets[i]) + 4 > aperture) return s;
    }
    s.reason = Reason::Time;
    s.startUs = s.endUs = now();
    if (s.startUs > UINT64_MAX - BudgetUs) return s;
    const auto check = [&]() {
        s.reason = Reason::Admission;
        if (!ready()) return false;
        s.reason = Reason::Time;
        const uint64_t t = now();
        const bool ok = t >= s.endUs && t >= s.startUs && t - s.startUs < BudgetUs;
        s.endUs = t;
        return ok;
    };
    for (uint32_t pass = 0; pass < 2; ++pass) {
        for (uint32_t i = 0; i < Count; ++i) {
            if (!check()) return s;
            const uint32_t value = read(offsets[i]);
            if (pass == 0) { s.first[i] = value; ++s.firstCount; }
            else { s.second[i] = value; ++s.secondCount; }
            if (!check()) return s;
            s.reason = Reason::Unreadable;
            if (value == UINT32_MAX) return s;
            s.reason = Reason::Changed;
            if (pass && value != s.first[i]) return s;
        }
    }
    if (!check()) return s;
    s.status = Status::Captured;
    s.reason = Reason::None;
    return s;
}
}
#endif
