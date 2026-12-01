// roadmap-4k160 841 (C2, "virtual port"): the DisplayPort engines, their tables, their boot-proof rules and the
// userland health checks were all written for connector 1 (PHY B / DIG1 / DP1 / AUX1 / HPD1, pad 2). The card's
// connector table is regular (connector i = PHY i, DIG i, AUX i, HPD i, DDC pad i+1; measured 11 Nov 2026,
// c0/SONUC-C0.md), and a monitor on another DisplayPort connector changes NOTHING in the pipe (same OTG / HUBP /
// DSC), only which encoder instance the firmware lit.
//
// So instead of rewriting every table, the register accessors exchange instance 1 and instance p (the connector
// that really carries the DisplayPort monitor, p = 0 or 2):
//   * the ADDRESS of a register in a per-port block of instance 1 goes to the same register of instance p and
//     the other way round (an exchange, so the mapping is its own inverse and nothing is lost);
//   * the few VALUES that name an instance (which front end feeds a back end, which hot-plug line, ...) are
//     exchanged the same way.
// The driver therefore keeps seeing "connector 1" while the hardware is driven on connector p. With p == 1 (the
// layout everything was qualified on) the layer is OFF and every access is exactly what it was before.
//
// Verified against hardware dumps: the boot state of connector 0, seen through this exchange, equals the boot
// state of connector 1 on all engine-relevant registers (tests/port_swap_test.cpp carries both dumps).
//
// Pure: no I/O, no globals, constexpr. Offsets are dcn_4_1_0_offset.h values; seg1 / seg2 are the absolute dword
// bases of DCN segments 1 and 2 (0xc0 and 0x34c0 on this card).
#ifndef N48_PORTSWAP_PURE_H
#define N48_PORTSWAP_PURE_H
#include <stdint.h>

namespace n48port {

constexpr uint32_t kHome = 1u;          // the connector the engines were written for
constexpr uint32_t kDpConnectors = 3u;  // connectors 0..2 are DisplayPort, 3 is HDMI (never exchanged)

// ---- per-port blocks: {first offset of instance 0, stride between instances, registers per instance} ----------
struct Block { uint32_t seg, base, stride, span; };
constexpr Block kBlocks[] = {
    {2u, 0x2068u, 0x124u, 0x124u},   // encoder block: VPGi, AFMTi, DMEi, DIGi (front + back end), DPi
    {2u, 0x16b2u, 0x01cu, 0x01cu},   // DP_AUXi
    {2u, 0x175au, 0x008u, 0x008u},   // HPDi
    {2u, 0x2928u, 0x0d8u, 0x0d8u},   // PHY i: DCIO_UNIPHYi / RDPCSTXi / DPCSSYS_CRi
    {2u, 0x179au, 0x003u, 0x003u},   // PHY_MUXi
    {2u, 0x1f0du, 0x001u, 0x001u},   // DIGi_STREAM_MAPPER_CONTROL
    {2u, 0x0052u, 0x001u, 0x001u},   // PHY{A..}SYMCLK_CLOCK_CNTL
    {2u, 0x28d0u, 0x004u, 0x004u},   // DC_GPIO_DDC(i+1)_{MASK,A,EN,Y}: pad i+1 serves connector i
    {1u, 0x00a0u, 0x001u, 0x001u},   // SYMCLK{A..}_CLOCK_ENABLE
};

// Every per-port register and every transformed value lies in [seg1 + kWindowLo1, seg2 + kWindowHi2] (checked by the host test).
constexpr uint32_t kWindowLo1 = 0x00a0u, kWindowHi2 = 0x2bffu;

constexpr bool valid_port(uint32_t p) { return p < kDpConnectors; }
constexpr bool active(uint32_t p) { return valid_port(p) && p != kHome; }

constexpr uint32_t instance_base(const Block &b, uint32_t i) { return b.base + b.stride * i; }

// 0.1.90: boards whose AUX / DDC line is NOT the transmitter's number (XFX RX 9070 XT, VBIOS route table: connector on PHY C / hot-plug 3
// uses DDC line 0, the one on PHY A line 2; the reference board is regular). `x` = the REAL AUX line that serves the monitor: the
// DP_AUXi block and the DDC pad block are exchanged 1 <-> x, every other per-port block 1 <-> p as before. x == p is the regular board:
// exactly the exchange above. Found 1 Dec 2026: the monitor's EDID came over AUX0 while the engines addressed AUX2.
constexpr bool aux_block(const Block &b) { return b.base == 0x16b2u || b.base == 0x28d0u; }
constexpr bool active2(uint32_t p, uint32_t x) { return valid_port(p) && valid_port(x) && (p != kHome || x != kHome); }

// The absolute address `a` as the hardware must be addressed when the monitor is on connector p and its AUX line is x.
constexpr uint32_t addr(uint32_t p, uint32_t x, uint32_t seg1, uint32_t seg2, uint32_t a) {
    if (!active2(p, x)) return a;
    for (const Block &b : kBlocks) {
        const uint32_t inst = aux_block(b) ? x : p;
        if (inst == kHome) continue;
        const uint32_t seg = b.seg == 1u ? seg1 : seg2;
        const uint32_t home = seg + instance_base(b, kHome), other = seg + instance_base(b, inst);
        if (a >= home && a - home < b.span) return other + (a - home);
        if (a >= other && a - other < b.span) return home + (a - other);
    }
    return a;
}
constexpr uint32_t addr(uint32_t p, uint32_t seg1, uint32_t seg2, uint32_t a) { return active(p) ? addr(p, p, seg1, seg2, a) : a; }

// ---- values that name an instance ---------------------------------------------------------------------------
constexpr uint32_t swap_field(uint32_t v, uint32_t shift, uint32_t width, uint32_t p) {   // field value kHome <-> p
    const uint32_t mask = ((1u << width) - 1u) << shift, f = (v & mask) >> shift;
    const uint32_t g = f == kHome ? p : f == p ? kHome : f;
    return (v & ~mask) | (g << shift);
}
constexpr uint32_t swap_bits(uint32_t v, uint32_t bitHome, uint32_t bitP) {                 // two single bits
    const uint32_t a = (v >> bitHome) & 1u, b = (v >> bitP) & 1u;
    return (v & ~((1u << bitHome) | (1u << bitP))) | (b << bitHome) | (a << bitP);
}
constexpr uint32_t swap_bytes(uint32_t v, uint32_t byteHome, uint32_t byteP) {
    const uint32_t a = (v >> (8u * byteHome)) & 0xffu, b = (v >> (8u * byteP)) & 0xffu;
    return (v & ~((0xffu << (8u * byteHome)) | (0xffu << (8u * byteP)))) | (b << (8u * byteHome)) | (a << (8u * byteP));
}

constexpr uint32_t kDigBeCntl0 = 0x20bcu, kEncStride = 0x124u;   // DIGi_DIG_BE_CNTL
constexpr uint32_t kMapper0 = 0x1f0du;                        // DIGi_STREAM_MAPPER_CONTROL
constexpr uint32_t kSymclkA = 0x00a0u;                        // SYMCLK{A..G}_CLOCK_ENABLE (segment 1)
constexpr uint32_t kAuxCtrl5 = 0x291du;                                          // DC_GPIO_AUX_CTRL_5: DDC_PADn_I2CMODE at bit 11 + n, pad n serves connector n - 1, so connector i is bit 12 + i
constexpr uint32_t kHpdY = 0x28f7u;  
constexpr uint32_t kAuxControl0 = 0x16b2u, kAuxStride = 0x1cu;      // DP_AUXi_AUX_CONTROL: AUX_HPD_SEL (bits 20..22) = the hot-plug line the AUX engine watches                                              // DC_GPIO_HPD_Y: hot-plug pin of connector i in byte i

// The value of the register at absolute address `a` (the address the DRIVER uses, i.e. before addr()), exchanged.
// The same function turns a value the driver writes into the value the hardware must get, and a value read from
// the hardware into the value the driver expects: every transform below is its own inverse.
constexpr bool pair(uint32_t i, uint32_t p) { return i == kHome || i == p; }   // only the two exchanged instances carry exchanged values:
                                                                               // the HDMI encoder (instance 3) and its clocks are never touched
// p = the transmitter / hot-plug instance, x = the AUX / DDC line (0.1.90; x == p on a regular board).
constexpr uint32_t value(uint32_t p, uint32_t x, uint32_t seg1, uint32_t seg2, uint32_t a, uint32_t v) {
    if (!active2(p, x) || v == 0xffffffffu) return v;   // all-ones = "no device" from the accessor, never a real value here
    const bool pe = p != kHome, xe = x != kHome;
    if (a >= seg2) {
        const uint32_t o = a - seg2;
        if (o >= kDigBeCntl0 && (o - kDigBeCntl0) % kEncStride == 0u && pair((o - kDigBeCntl0) / kEncStride, p)) {
            if (!pe) return v;
            v = swap_bits(v, 8u + kHome, 8u + p);     // DIG_FE_SOURCE_SELECT: one bit per front end
            return swap_field(v, 28u, 3u, p);         // DIG_HPD_SELECT
        }
        if (o >= kMapper0 && pair(o - kMapper0, p)) return pe ? swap_field(v, 0u, 3u, p) : v;   // which back end this front end feeds
        // the AUX engine instance is an AUX line (x); the field inside names a hot-plug line (p)
        if (o >= kAuxControl0 && (o - kAuxControl0) % kAuxStride == 0u && pair((o - kAuxControl0) / kAuxStride, x)) return pe ? swap_field(v, 20u, 3u, p) : v;
        if (o == kAuxCtrl5) return xe ? swap_bits(v, 12u + kHome, 12u + x) : v;      // one bit per DDC pad = per AUX line
        if (o == kHpdY) return pe ? swap_bytes(v, kHome, p) : v;
    }
    if (pe && a >= seg1 && a - seg1 >= kSymclkA && pair(a - seg1 - kSymclkA, p))
        return (v & 0x10u) ? swap_field(v, 8u, 3u, p) : v;   // SYMCLKx_FE_SRC_SEL, meaningful only while SYMCLKx_FE_EN is set
    return v;
}
constexpr uint32_t value(uint32_t p, uint32_t seg1, uint32_t seg2, uint32_t a, uint32_t v) { return active(p) ? value(p, p, seg1, seg2, a, v) : v; }

// ---- which connector carries the DisplayPort monitor ----------------------------------------------------------
// From the firmware's boot state: the DisplayPort back ends (DIG0..2) that are enabled. Exactly one enabled back
// end whose hot-plug line is asserted names the connector; anything else (none, two, a line that is low) keeps
// kHome, i.e. the layer stays off and the engines refuse on their own boot-proof rules as before.
constexpr uint32_t discover(const uint32_t beEn[kDpConnectors], const uint32_t hpdStatus[kDpConnectors]) {
    uint32_t found = kHome, n = 0u;
    for (uint32_t i = 0; i < kDpConnectors; ++i)
        if (beEn[i] != 0xffffffffu && (beEn[i] & 1u)) { found = i; ++n; }
    if (n != 1u) return kHome;
    if (hpdStatus[found] == 0xffffffffu || !(hpdStatus[found] & 0x2u)) return kHome;   // DC_HPD_SENSE
    return found;
}
constexpr uint32_t kDigBeEn0 = 0x20bdu;      // DIGi_DIG_BE_EN_CNTL, stride kEncStride
constexpr uint32_t kHpdStatus0 = 0x175au;    // HPDi_DC_HPD_INT_STATUS, stride 8

// ---- firmware commands (DMUB transmitter control) carry REAL instance numbers ----------------------------------
constexpr uint8_t dmub_phy(uint32_t p, uint8_t phyid) { return active(p) && phyid == kHome ? (uint8_t)p : active(p) && phyid == p ? (uint8_t)kHome : phyid; }
constexpr uint8_t dmub_hpd(uint32_t p, uint8_t hpdsel) {   // hpdsel is one based (connector i = i + 1), 0 = none
    return active(p) && hpdsel == kHome + 1u ? (uint8_t)(p + 1u) : active(p) && hpdsel == p + 1u ? (uint8_t)(kHome + 1u) : hpdsel;
}

}   // namespace n48port
#endif
