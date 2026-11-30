// n48_ports_pure.h - 0.1.65 (ports step 1): the card's display ROUTE TABLE from its VBIOS, read only.
//
// RDNA4FB (0.0.41+) publishes "AtomBIOS,ConnectorRoutes" = one entry per VBIOS display path, comma separated:
//   <connector type name>/<connector objid hex>/<encoder objid hex>/<ddc line>/<hpd pin>
//   e.g. RX 9060 XT (Sapphire PULSE): "DisplayPort/3113/211e/0/1,HDMI-A/320c/221e/1/2,HDMI-A/330c/2120/2/3"
//        RX 9070 XT (this reference card): "DisplayPort/3113/211e/0/1,DisplayPort/3213/221e/1/2,DisplayPort/3313/2120/2/3,HDMI-A/340c/2220/3/4"
// From it this file derives, per connector, what the display code needs instead of the RX 9070 XT constants:
//   link  = the UNIPHY transmitter (PHY A..F = 0..5) from the encoder objid: ATOM object id 0x1E INTERNAL_UNIPHY (links A / B),
//           0x20 INTERNAL_UNIPHY1 (C / D), 0x21 INTERNAL_UNIPHY2 (E / F); the enum (objid bits 8..10) 1 / 2 picks the first / second
//           (Linux amdgpu_dm / bios_parser: transmitter = UNIPHY_A + 2 * (id - 0x1E or 0x20 ...) + enum - 1)
//   kind  = DP / HDMI / DVI / eDP / USB-C from the connector object id (low byte: 0x13 DisplayPort, 0x0C HDMI type A, 0x0D HDMI type B,
//           0x02/0x03/0x04 DVI, 0x14 eDP, 0x18 USB-C)
//   hpdByte = hpd pin - 1 (DC_GPIO_HPD_Y carries one byte per HPD pin: bit 8*n = pin n+1 high)
//   DMUB transmitter-control arguments: phyid = link, hpdsel = hpd pin, connobj = connector objid low byte, encobj = encoder id low byte
// Plain C++17, no kernel header: the kext and the host test (tests/ports/ports_test.cpp) share it.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace n48ports {

constexpr unsigned kMaxPorts = 6;
enum class Kind : uint8_t { Unknown = 0, DP, HDMI, DVI, EDP, USBC };
struct Port {
    uint16_t connObj = 0, encObj = 0;
    uint8_t ddc = 0, hpdPin = 0;
    Kind kind = Kind::Unknown;
    int8_t link = -1;            // 0..5 = PHY A..F, -1 = not a UNIPHY encoder we know
    uint8_t hpdByte = 0;         // DC_GPIO_HPD_Y byte of this connector (hpdPin - 1)
};
struct Table { Port port[kMaxPorts]; unsigned count = 0; bool ok = false; };

inline Kind kind_of(uint16_t connObj) {
    switch (connObj & 0xFFu) {
        case 0x13: return Kind::DP;
        case 0x0C: case 0x0D: return Kind::HDMI;
        case 0x02: case 0x03: case 0x04: return Kind::DVI;
        case 0x14: return Kind::EDP;
        case 0x18: return Kind::USBC;
        default: return Kind::Unknown;
    }
}
inline int link_of(uint16_t encObj) {
    if (((encObj >> 12) & 0xFu) != 2u) return -1;           // object type 2 = encoder
    const unsigned id = encObj & 0xFFu, en = (encObj >> 8) & 0x7u;
    if (en < 1u || en > 2u) return -1;
    switch (id) {
        case 0x1E: return (int)(0u + en - 1u);              // INTERNAL_UNIPHY:  A / B
        case 0x20: return (int)(2u + en - 1u);              // INTERNAL_UNIPHY1: C / D
        case 0x21: return (int)(4u + en - 1u);              // INTERNAL_UNIPHY2: E / F
        default: return -1;
    }
}
inline const char *kind_name(Kind k) {
    switch (k) { case Kind::DP: return "DP"; case Kind::HDMI: return "HDMI"; case Kind::DVI: return "DVI";
                 case Kind::EDP: return "eDP"; case Kind::USBC: return "USB-C"; default: return "?"; }
}
inline char link_letter(int link) { return link >= 0 && link < 6 ? (char)('A' + link) : '?'; }

namespace detail {
inline bool hex16(const char *&p, uint16_t &v) {
    unsigned n = 0; uint32_t x = 0;
    for (; n < 4; ++n, ++p) {
        const char c = *p; uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else break;
        x = x * 16u + d;
    }
    if (!n) return false;
    v = (uint16_t)x; return true;
}
inline bool dec8(const char *&p, uint8_t &v) {
    unsigned n = 0; uint32_t x = 0;
    for (; *p >= '0' && *p <= '9' && n < 3; ++n, ++p) x = x * 10u + (uint32_t)(*p - '0');
    if (!n || x > 255u) return false;
    v = (uint8_t)x; return true;
}
}  // namespace detail

// Parses the published string. Every entry must be complete and the pins sane (hpd 1..6, ddc 0..7); else ok = false (the caller
// then keeps the old, card-specific behaviour and only logs).
inline Table parse(const char *s) {
    Table t{};
    if (!s || !*s) return t;
    const char *p = s;
    while (*p) {
        if (t.count >= kMaxPorts) return Table{};
        Port q{};
        while (*p && *p != '/') ++p;                         // the type name (informational; the objid decides)
        if (*p++ != '/') return Table{};
        if (!detail::hex16(p, q.connObj) || *p++ != '/') return Table{};
        if (!detail::hex16(p, q.encObj) || *p++ != '/') return Table{};
        if (!detail::dec8(p, q.ddc) || *p++ != '/') return Table{};
        if (!detail::dec8(p, q.hpdPin)) return Table{};
        if (*p == ',') ++p; else if (*p) return Table{};
        if (q.hpdPin < 1u || q.hpdPin > 6u || q.ddc > 7u) return Table{};
        q.kind = kind_of(q.connObj);
        q.link = (int8_t)link_of(q.encObj);
        q.hpdByte = (uint8_t)(q.hpdPin - 1u);
        t.port[t.count++] = q;
    }
    t.ok = t.count > 0;
    return t;
}
// Connected = the connector's HPD byte in DC_GPIO_HPD_Y has bit 0 set.
inline bool plugged(const Port &q, uint32_t hpdY) { return q.hpdByte < 4u && ((hpdY >> (8u * q.hpdByte)) & 1u) != 0u; }
// The EDID key RDNA4FB publishes for this connector: DP / eDP / USB-C over AUX<ddc>, HDMI / DVI over DDC<ddc>.
inline void edid_key(const Port &q, char *out, size_t cap) {
    if (!out || cap < 10) return;
    const bool aux = q.kind == Kind::DP || q.kind == Kind::EDP || q.kind == Kind::USBC;
    const char *b = aux ? "EDID,AUX" : "EDID,DDC";
    size_t i = 0;
    for (; b[i] && i + 2 < cap; ++i) out[i] = b[i];
    out[i++] = (char)('0' + (q.ddc % 10u));
    out[i] = 0;
}

}  // namespace n48ports
