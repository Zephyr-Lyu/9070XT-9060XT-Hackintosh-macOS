// 0.1.217, issue #37: where the doorbells of the kernel's own CP rings (graphics, compute, MES) sit in the aperture.
//
// The command processor's doorbells are 8 bytes wide. The map (DoorbellIndex, Linux AMDGPU_NAVI10_DOORBELL_ASSIGNMENT) numbers them in QWORDS and
// Linux doubles the number to get the dword index: gfx_v12_0.c "gfx_ring0 << 1", "(mec_ring0 + ring_id) << 1", mes_v12_0.c "mes_ring0 << 1". This
// driver used the number itself, so the graphics ring rang at byte 0x22c and the compute queue at 0x0c: 4 bytes off an 8-byte boundary.
// A 64-bit store there covers two doorbells. If the machine sends it as two 32-bit writes, the second one rings the NEIGHBOUR's doorbell, which no
// queue owns: the CP keeps a note for the scheduler and never goes idle (CP_CPF_BUSY_STAT2.MES_UNMAPPED_DOORBELL_BUSY).
// The reporter's card (RX 9070 XT, Intel board) said so: CP_UNMAPPED_QUEUE0 = 0x44, one bit per doorbell of the kernel's page (modulo 32). Bit 6 =
// byte 0x230, the second half of the graphics ring's store; bit 2 = byte 0x10, the second half of the compute queue's. Nothing else was set.
// Measured there on 28 Dec 2026 with the aligned layout (0.1.216 as a one-boot trial; 130000 looks of the idle tick, a 22 minute sleep in between):
// no note, the stuck state 0 times and no poke needed; 47-50 W and 0.65 V at the desktop instead of 108-122 W and 1.18 V.
// Before, that core never went idle. Cards in AMD boards went idle but also showed the stuck fetcher pattern that the idle poke works around.
// So the aligned layout is the default from 0.1.217. NVRAM navi48-dbalign=2 brings the old one back; every other value means aligned
// (the trial build left a 0 behind).
#pragma once
#include <stdint.h>

namespace n48dbal {

constexpr uint32_t kRegUnmappedQueue0 = 0x0840u, kRegUnmappedBank0 = 0x0881u;      // gc_12_0_0_offset.h, BASE_IDX 1: CP_UNMAPPED_QUEUE0, CP_UNMAPPED_QUEUE_BANK0
constexpr bool aligned_by_nvram(uint32_t v) { return v != 2u; }                    // NVRAM navi48-dbalign

constexpr uint32_t cp_dw(bool aligned, uint32_t index) { return aligned ? index << 1 : index; }                 // dword index in BAR2
constexpr bool splits(uint32_t dw) { return (dw & 1u) != 0u; }                                                   // a 64-bit store at dword index dw crosses an 8-byte boundary
constexpr uint32_t second_half_bit(uint32_t dw) { return splits(dw) ? 1u << ((((uint64_t)dw * 4u + 4u) >> 3) & 31u) : 0u; }   // its bit in CP_UNMAPPED_QUEUE0
// Is dword index dw one of the 8-byte doorbells first..last (numbers of the map) in the aligned layout?
constexpr bool owns(uint32_t dw, uint32_t first, uint32_t last) { return (dw >> 1) >= first && (dw >> 1) <= last; }

static_assert(cp_dw(false, 0x8b) * 4u == 0x22c && cp_dw(false, 3) * 4u == 0x0c, "the layout up to 0.1.215");
static_assert((second_half_bit(cp_dw(false, 0x8b)) | second_half_bit(cp_dw(false, 3))) == 0x44u, "CP_UNMAPPED_QUEUE0 as the reporter's card showed it");
static_assert(cp_dw(true, 0x8b) * 4u == 0x458 && cp_dw(true, 3) * 4u == 0x18 && cp_dw(true, 0xb) * 4u == 0x58, "Linux's layout");
static_assert(second_half_bit(cp_dw(true, 0x8b)) == 0u && second_half_bit(cp_dw(true, 3)) == 0u && second_half_bit(cp_dw(true, 0xb)) == 0u, "no store is split");
static_assert(aligned_by_nvram(0u) && aligned_by_nvram(1u) && !aligned_by_nvram(2u), "absent, 0 and 1 are the default");
} // namespace n48dbal
