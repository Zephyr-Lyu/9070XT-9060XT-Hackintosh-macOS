#pragma once
#include "smu_early_dal.h"

// Private transport allowlist, independent of the collector's decisions.
// There is no caller-selected mailbox message or frequency in selector 24.
namespace n48latedal {
inline bool word_allowed(uint32_t index, uint32_t word, uint32_t reg, uint32_t value) {
    constexpr uint32_t messages[6] = {2u,3u,4u,11u,11u,11u};
    constexpr uint32_t parameters[6] = {0u,0u,0u,0x600ffu,0x60000u,0x60001u};
    if (index >= 6u || word >= 3u) return false;
    return word == 0u ? reg == n48dal::kRegResp && value == 0u :
           word == 1u ? reg == n48dal::kRegArg && value == parameters[index] :
                        reg == n48dal::kRegMsg && value == messages[index];
}
inline bool mailbox_register(uint32_t reg) {
    return reg == n48dal::kRegMsg || reg == n48dal::kRegArg || reg == n48dal::kRegResp ||
           reg == n48dal::kPpsmcMsg || reg == n48dal::kPpsmcArg || reg == n48dal::kPpsmcResp;
}
}
