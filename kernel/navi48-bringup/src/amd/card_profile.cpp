//
//  card_profile.cpp — see card_profile.h.
//
#include "card_profile.h"

namespace amdgpu {
namespace {

// Versions as Linux amdgpu maps them (amdgpu_discovery.c); Navi 48 values are the ones this card's own
// discovery table reports (GC 12.0.1, MP0 / MP1 14.0.3, SDMA 7.0.1).
const CardProfile kNavi48 = { CardKind::Navi48, "Navi 48", "gfx1201", {12, 0, 1}, {14, 0, 3}, {14, 0, 3}, {7, 0, 1}, true };
const CardProfile kNavi44 = { CardKind::Navi44, "Navi 44", "gfx1200", {12, 0, 0}, {14, 0, 2}, {14, 0, 2}, {7, 0, 0}, false };

const CardProfile *g_card = &kNavi48;
CardGcInfo g_gc = {};

uint16_t rd16(const uint8_t *b, size_t o) { return static_cast<uint16_t>(b[o] | (b[o + 1] << 8)); }
uint32_t rd32(const uint8_t *b, size_t o) { return static_cast<uint32_t>(b[o]) | (static_cast<uint32_t>(b[o + 1]) << 8) | (static_cast<uint32_t>(b[o + 2]) << 16) | (static_cast<uint32_t>(b[o + 3]) << 24); }

} // namespace

const CardProfile *card_profile_for_device(uint16_t device) {
    switch (device) {
    case 0x7550: case 0x7551: return &kNavi48;
    case 0x7590:              return &kNavi44;
    default:                  return nullptr;
    }
}

const CardProfile &card() { return *g_card; }

void card_profile_select(const CardProfile *p) { if (p) g_card = p; }

bool card_parse_gc_info(const uint8_t *b, size_t size, CardGcInfo &out) {
    out = CardGcInfo{};
    if (!b || size < 32 || rd32(b, 0) != 0x28211407u) return false;
    const uint16_t vmaj = rd16(b, 4);
    const size_t tl = vmaj >= 2 ? 16 : 12;                  // table_list position (binary_header v1 / v2)
    const size_t gcEntry = tl + 8 * 1;                       // table 1 = GC
    if (gcEntry + 8 > size) return false;
    const size_t g = rd16(b, gcEntry);
    if (!g || g + 12 + 4 * 17 > size) return false;
    if (rd32(b, g) != 0x4347u || rd16(b, g + 4) != 1) return false;   // "GC", gc_info v1.x (v1.0 .. v1.3 share these fields)
    const uint32_t se = rd32(b, g + 12), wgp0 = rd32(b, g + 16), wgp1 = rd32(b, g + 20), rb = rd32(b, g + 24), sa = rd32(b, g + 12 + 4 * 16);
    if (se < 1 || se > 8 || sa < 1 || sa > 4 || rb < 1 || rb > 8 || wgp0 + wgp1 < 1 || wgp0 + wgp1 > 16) return false;
    out = CardGcInfo{ true, se, sa, rb, 2u * (wgp0 + wgp1) };
    return true;
}

void card_set_gc_info(const CardGcInfo &gi) { g_gc = gi; }
const CardGcInfo &card_gc_info() { return g_gc; }

} // namespace amdgpu
