#pragma once
#include <stdint.h>

// Optional SMU14 PMSTATUSLOG destination, not the TABLE5 transfer buffer.
// Linux smu_v14_0.h: SMU14_TOOL_SIZE=0x19000; smu_v14_0_2_tables_init:
// PAGE_SIZE alignment, VRAM domain. No IF33 log layout is interpreted here.
namespace n48smutools {
constexpr uint64_t Offset = 0x0e10000ull;
constexpr uint64_t Bytes = 0x19000ull;
constexpr uint64_t Page = 0x1000ull;
constexpr uint64_t FirmwareStagingOffset = 0x01000000ull;
static_assert(!(Offset % Page) && !(Bytes % Page), "SMU tools page alignment");
static_assert(Offset + Bytes <= FirmwareStagingOffset, "tools clear of PSP staging");

struct Plan { uint64_t offset{}, mc{}; };

// Pure arithmetic. Mapping/WC, exact board, firmware, and private-start ticket
// checks belong to the caller. A failed plan grants no address authority.
inline bool plan(uint64_t base, uint64_t mcBase, uint64_t mappedBytes,
                 uint64_t visibleLimit, uint64_t vramBytes, Plan &out) {
    out = {};
    if (!mcBase || base > UINT64_MAX - Offset) return false;
    const uint64_t off = base + Offset;
    if ((off & (Page - 1)) || off > UINT64_MAX - Bytes) return false;
    const uint64_t end = off + Bytes;
    if (end > mappedBytes || end > visibleLimit || end > vramBytes ||
        mcBase > UINT64_MAX - end || ((mcBase + off) & (Page - 1))) return false;
    out = {off, mcBase + off};
    return true;
}
}
