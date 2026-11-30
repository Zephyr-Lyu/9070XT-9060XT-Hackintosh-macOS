#ifndef N48_DPP_DTO_PLAN_HPP
#define N48_DPP_DTO_PLAN_HPP
#include <stdint.h>

// Arithmetic for a future quiesced transition, not a hardware transaction.
// DCN401 uses phase=ceil(255*requested/ref), modulo=255 (dccg401_update_dpp_dto).
// Retain each already-active pipe's old rational frequency as an additional
// minimum, so raising the shared reference cannot lower HDMI's DPP clock.
namespace n48dto {
enum class Status : uint32_t { MissingSnapshot, Invalid, Lowering, AboveReference, Planned };
struct OldPipe {
    bool observed = false;
    bool active = false;
    uint32_t phase = 0, modulo = 0;
};
struct Plan {
    Status status = Status::Invalid;
    uint32_t phase = 0, modulo = 0;
    uint64_t actualNumeratorKHz = 0;
    // Only Planned has a valid denominator; no packed MMIO word is emitted.
    uint32_t actualDenominator = 0;
};
constexpr bool validClock(uint32_t value) { return value >= 1000 && value <= 20000000; }
constexpr uint64_t ceilDiv(uint64_t n, uint64_t d) { return n / d + (n % d != 0); }
inline Plan plan(uint32_t oldRefKHz, uint32_t newRefKHz, uint32_t requiredKHz, OldPipe old) {
    Plan result;
    if (!old.observed) { result.status = Status::MissingSnapshot; return result; }
    if (!validClock(oldRefKHz) || !validClock(newRefKHz) || !validClock(requiredKHz)) return result;
    if (newRefKHz < oldRefKHz) { result.status = Status::Lowering; return result; }
    if (old.active && (old.phase == 0 || old.phase > 255 || old.modulo == 0 ||
                       old.modulo > 255 || old.phase > old.modulo)) return result;
    uint64_t phase = ceilDiv(uint64_t(255) * requiredKHz, newRefKHz);
    if (old.active) {
        const uint64_t preserved = ceilDiv(uint64_t(oldRefKHz) * old.phase * 255,
                                           uint64_t(old.modulo) * newRefKHz);
        if (preserved > phase) phase = preserved;
    }
    if (phase == 0 || phase > 255) { result.status = Status::AboveReference; return result; }
    result.phase = static_cast<uint32_t>(phase); result.modulo = 255;
    result.actualNumeratorKHz = uint64_t(newRefKHz) * phase;
    result.actualDenominator = 255;
    result.status = Status::Planned;
    return result;
}
}
#endif
