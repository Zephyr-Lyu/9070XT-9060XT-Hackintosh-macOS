// navi48_bootcap.h - the boot capture store (kernel 0.1.20, S3 step 2, increment 1).
// What the display code needs from the state the firmware left at a cold boot and what is gone after a wake from S3 (the card
// loses its power). One instance for the whole kext (defined once in Navi48Bringup.cpp: external linkage, so every translation
// unit sees the same store). Filled by the S3 witness in the identify-only boot (the driver is not attached then) and, for the
// VBIOS, by the driver's own DMUB boot op at a normal cold boot.
#ifndef NAVI48_BOOTCAP_H
#define NAVI48_BOOTCAP_H
#include <stdint.h>
#include "navi48_s3census_table.h"
namespace n48bootcap {
// DMU segment bases. Equal on the RX 9070 XT and on the RX 9060 XT testers' cards (driver log "display layer ARMED - segs 00000012
// 000000c0 000034c0 00009000 ..."). Census rows are RAW addresses: no connector exchange is applied to them.
constexpr uint32_t kSegBase[4] = { 0x12u, 0xc0u, 0x34c0u, 0x9000u };
inline uint32_t census_dword(uint32_t i) { return kSegBase[kCensus[i].seg & 3u] + kCensus[i].off; }
// firmware-lit at boot / reset after S3 / after our DAL firmware started / after our ladder, right before our DAL firmware start
enum Column : uint32_t { ColArm = 0, ColWake = 1, ColDal = 2, ColPre = 3, kColumns = 4 };
// DMCUB_REGION3_CW3_*: rows the boot op writes itself (not the firmware's doing)
inline bool census_bootop_row(uint32_t i) { const uint32_t d = census_dword(i); return d == 0x3668u || d == 0x3670u || d == 0x367bu || d == 0x367cu; }
constexpr uint32_t kVbiosMax = 1u << 20;
struct Store {
    uint8_t *vbios;                 // the window the firmware's DMUB served (CW3), kept for the kext's life; nullptr = none
    uint32_t vbiosSize;             // window size in bytes (131072 on the reference card; read, never assumed)
    uint32_t vbiosLen;              // image length from the ROM header
    uint32_t vbiosFnv;              // FNV-1a of the whole window
    uint32_t vbiosSrc;              // 0 none, 1 = read by the witness at arm, 2 = kept from the driver's own boot op
    uint32_t colValid;              // bit c = column c holds a census
    uint32_t col[kColumns][kCensusRows];
};
extern Store gStore;
inline uint32_t fnv1a(const uint8_t *p, uint32_t n) { uint32_t h = 2166136261u; for (uint32_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; } return h; }
// 0x55 0xAA, an image length inside the window and the AtomBIOS ROM header signature "ATOM": the same test as the boot op's.
inline bool vbios_valid(const uint8_t *b, uint32_t size, uint32_t *lenOut) {
    if (!b || size < 0x1000u || size > kVbiosMax || (size & 3u)) return false;
    const uint32_t len = (uint32_t)b[2] * 512u, atom = (uint32_t)b[0x48] | ((uint32_t)b[0x49] << 8);
    if (lenOut) *lenOut = len;
    return b[0] == 0x55u && b[1] == 0xAAu && len && len <= size && atom + 8u <= size && b[atom + 4u] == 'A' && b[atom + 5u] == 'T' && b[atom + 6u] == 'O' && b[atom + 7u] == 'M';
}
inline uint32_t census_differ(const Store &s, Column a, Column b) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < kCensusRows; i++) if (s.col[a][i] != s.col[b][i]) n++;
    return n;
}
}  // namespace n48bootcap
#endif
