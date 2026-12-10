// roadmap-4k160 877 (H-B): the MAIN display's cable is moved to another DisplayPort connector while the machine runs. Pure: no I/O.
//
// What is measured (12 Nov 2026):
//   * pulled and put back into the SAME connector, the 4K comes back by itself at 160 Hz: the source never stopped and the sink locks again.
//     Nothing is needed for that case.
//   * on ANOTHER connector the monitor finds an idle encoder. The lit encoder of the 4K at 160 Hz and an idle one differ in about forty
//     configuration registers of the per-connector blocks (c4/hb/ports-live160.txt); the PHY block itself shows no difference (the firmware owns it).
//
// The move, in the DRIVER'S view (every engine addresses "connector 1"; amd/n48_portswap_pure.h exchanges instance 1 with the real connector):
//   1. read the lit image (connector 1) and the idle image (the new connector, under the number the exchange gives it now);
//   2. the old encoder goes idle: enables off, the firmware's transmitter off, then the idle image over the registers that differ;
//   3. the exchange is flipped to the new connector (and the firmware-command translation, and the second link's own accessor number);
//   4. the new encoder - now "connector 1" - gets the lit image in the proven bring-up's order: the symbol clock's source, clocks, configuration,
//      the firmware's transmitter on, and only THEN the symbol clock's root enable and the PHY's clock gate, then the enables;
//      the values that name an instance (which front end, which hot-plug line, which back end) are translated by the exchange itself;
//   5. the link is NOT trained here. The caller then runs the engines that already retrain the link every day: the return to 60 Hz
//      (dp160Trial op 7) and, from the rate reconciler, the round back to the rate macOS wants (op 6). Seen through the exchange they
//      find exactly the registers they left, now on the connector the monitor sits on.
// The move is refused, with nothing changed, unless the main link is live at a high rate (the return engine needs that state), the old
// connector has lost its sink, the new one has one, the new one is not the second display's, and the two images are what they should be.
#ifndef N48_MAINMOVE_PURE_H
#define N48_MAINMOVE_PURE_H
#include <stdint.h>
#include "../amd/n48_portswap_pure.h"
namespace n48mm {
constexpr uint32_t kEncBase = 0x2068u, kEncStride = 0x124u, kEncSpan = 0x124u;      // n48port::kBlocks[0]
constexpr uint32_t kMaxMoves = 64u;
// encoder-block offsets with a role (dcn_4_1_0_offset.h: DIGn / DPn)
constexpr uint32_t kFeCntl = 0x2bu, kFeClk = 0x2cu, kFeEn = 0x2du, kFifo0 = 0x33u, kBeClk = 0x53u, kBeCntl = 0x54u, kBeEn = 0x55u, kVidStream = 0xbau, kSecCntl = 0xd9u;
enum : uint32_t { kClock = 0u, kConfig = 1u, kEnable = 2u };
constexpr uint32_t role(uint32_t off) {
    return (off == kFeClk || off == kBeClk) ? kClock : (off == kFeEn || off == kBeEn || off == kFifo0 || off == kVidStream || off == kSecCntl) ? kEnable : kConfig;
}
// the enables in the order they go ON (they go off in the reverse order: the video stream first)
constexpr uint32_t kEnableOn[5] = { kFeEn, kBeEn, kFifo0, kSecCntl, kVidStream };
// driver-view absolute addresses of instance i
constexpr uint32_t enc(uint32_t seg2, uint32_t i, uint32_t off) { return seg2 + kEncBase + kEncStride * i + off; }
constexpr uint32_t mapper(uint32_t seg2, uint32_t i) { return seg2 + n48port::kMapper0 + i; }
constexpr uint32_t symcntl(uint32_t seg2, uint32_t i) { return seg2 + 0x0052u + i; }
constexpr uint32_t symen(uint32_t seg1, uint32_t i) { return seg1 + n48port::kSymclkA + i; }
constexpr uint32_t aux_control(uint32_t seg2, uint32_t i) { return seg2 + n48port::kAuxControl0 + n48port::kAuxStride * i; }
constexpr uint32_t hpd_int_control(uint32_t seg2, uint32_t i) { return seg2 + 0x175au + 8u * i + 1u; }
constexpr uint32_t ddc_mask(uint32_t seg2, uint32_t i) { return seg2 + 0x28d0u + 4u * i; }
constexpr uint32_t aux_ctrl5(uint32_t seg2) { return seg2 + n48port::kAuxCtrl5; }
constexpr uint32_t kSymRoot = 1u;      // SYMCLKx_CLOCK_ENABLE bit 0, the symbol clock's ROOT enable: only while the connector's transmitter is on (see step 4)
constexpr uint32_t kHpdAckBits = 0x00100001u;      // DC_HPD_INT_ACK / DC_HPD_RX_INT_ACK: never written as 1
constexpr uint32_t kPadI2cHome = 1u << (12u + n48port::kHome);      // DC_GPIO_AUX_CTRL_5: the main connector's pad I2C-mode bit, in the driver's view

struct Move { uint32_t off, lit, idle; };
struct Plan { Move m[kMaxMoves]; uint32_t n; };
// The two images are a lit DisplayPort encoder and an encoder that is off.
constexpr bool images_ok(const uint32_t *lit, const uint32_t *idle) {
    return (lit[kBeEn] & 1u) && (lit[kFeEn] & 1u) && (lit[kVidStream] & 1u) && !(idle[kBeEn] & 1u) && !(idle[kFeEn] & 1u) && !(idle[kVidStream] & 1u);
}
// The registers of the encoder block that differ. false = a register could not be read in one of the two (all ones) or more differ than a lit / idle
// pair can explain. Two offsets of the block (+0cf, +0ff) are holes that read all ones in EVERY instance (measured): equal in both images, so skipped.
inline bool plan_encoder(const uint32_t *lit, const uint32_t *idle, Plan &p) {
    p.n = 0u;
    for (uint32_t off = 0; off < kEncSpan; ++off) {
        if (lit[off] == idle[off]) continue;
        if (lit[off] == 0xffffffffu || idle[off] == 0xffffffffu) return false;
        if (p.n >= kMaxMoves) return false;
        p.m[p.n++] = Move{ off, lit[off], idle[off] };
    }
    return p.n != 0u;
}
inline const Move *find(const Plan &p, uint32_t off) { for (uint32_t i = 0; i < p.n; ++i) if (p.m[i].off == off) return &p.m[i]; return nullptr; }

enum class Why : uint32_t { Ok = 0, Arg = 1, Same = 2, SecondLink = 3, NotLive = 4, OldSense = 5, NewSense = 6, Layout = 7 };
// oldReal: the connector that carries the main display now. dp2Up / dp2Real: the second link and its connector. live: the main link is live at a high
// rate (what the return engine needs). senseOld / senseNew: the hot-plug lines. movable: the exchange knows the card's segments and was not forced off.
constexpr Why verdict(uint32_t oldReal, uint32_t newReal, bool dp2Up, uint32_t dp2Real, bool live, bool senseOld, bool senseNew, bool movable) {
    return !movable ? Why::Layout : (newReal >= n48port::kDpConnectors || oldReal >= n48port::kDpConnectors) ? Why::Arg : newReal == oldReal ? Why::Same :
           (dp2Up && newReal == dp2Real) ? Why::SecondLink : !live ? Why::NotLive : senseOld ? Why::OldSense : !senseNew ? Why::NewSense : Why::Ok;
}
// The exchange after the move: off when the monitor is back on the connector everything was written for.
constexpr bool exchange_on(uint32_t newReal) { return n48port::active(newReal); }

// ---- THE SEQUENCE, over an environment (the kext's registers and firmware; the host test's register file with the real exchange) ----------------------
//   uint32_t E::rd(a)                 driver-view read (all ones = unreadable)
//   bool     E::put(a, v)             driver-view write of an image value; false = refused (nothing reached the card)
//   bool     E::tx(real, on, khz)     the firmware's transmitter of REAL connector `real` on (at `khz`, four lanes) / off
//   void     E::flip(newReal)         the exchange, the firmware-command translation and the second link's accessor number, in that one step
//   void     E::sleep_ms(ms)
// The scratch holds the two encoder images and the plan (never on a kernel stack). Result: how far it got.
struct Scratch { uint32_t lit[kEncSpan], idle[kEncSpan]; Plan plan; };
// A value read (driver's view) at address aRead, to be written at address aWrite so that the CARD gets what the card had: both under exchange `port`.
constexpr uint32_t idle_for(uint32_t port, uint32_t seg1, uint32_t seg2, uint32_t aRead, uint32_t aWrite, uint32_t v) {
    return n48port::value(port, seg1, seg2, aWrite, n48port::value(port, seg1, seg2, aRead, v));
}
enum : uint32_t { kStRead = 1u, kStOldIdle = 2u, kStFlip = 3u, kStNewLit = 4u, kStDone = 5u };
struct Result { uint32_t stage, moves, mutated, flipped, be, vid; };
template <class E>
inline bool execute(E &e, uint32_t seg1, uint32_t seg2, uint32_t oldReal, uint32_t newReal, uint32_t vNew, uint32_t linkKhz, Scratch &sc, Result &r) {
    r = Result{ kStRead, 0u, 0u, 0u, 0u, 0u };
    // 1. the two images, in the driver's view
    for (uint32_t off = 0; off < kEncSpan; ++off) { sc.lit[off] = e.rd(enc(seg2, 1u, off)); sc.idle[off] = e.rd(enc(seg2, vNew, off)); }
    if (!images_ok(sc.lit, sc.idle) || !plan_encoder(sc.lit, sc.idle, sc.plan)) return false;
    r.moves = sc.plan.n;
    const uint32_t litMapper = e.rd(mapper(seg2, 1u)), idleMapper = e.rd(mapper(seg2, vNew)), litSymCntl = e.rd(symcntl(seg2, 1u)), idleSymCntl = e.rd(symcntl(seg2, vNew)),
                   litSymEn = e.rd(symen(seg1, 1u)), idleSymEn = e.rd(symen(seg1, vNew)), litAux = e.rd(aux_control(seg2, 1u)), litHpd = e.rd(hpd_int_control(seg2, 1u)),
                   litDdc = e.rd(ddc_mask(seg2, 1u)), litPad = e.rd(aux_ctrl5(seg2));
    if (litMapper == 0xffffffffu || idleMapper == 0xffffffffu || litSymCntl == 0xffffffffu || idleSymCntl == 0xffffffffu || litSymEn == 0xffffffffu || idleSymEn == 0xffffffffu ||
        litAux == 0xffffffffu || litHpd == 0xffffffffu || litDdc == 0xffffffffu || litPad == 0xffffffffu) return false;
    // The idle image must reach the old connector as it IS on the card: a field that names an instance holds the reset value in an idle encoder, not a
    // name, and must not be translated on the way (found by the host test: the old encoder was left watching another connector's hot-plug line).
    // The exchange is an involution, so the value is taken back to the card's terms (as read at the new connector) and pre-translated for "connector 1".
    for (uint32_t i = 0; i < sc.plan.n; ++i) sc.plan.m[i].idle = idle_for(oldReal, seg1, seg2, enc(seg2, vNew, sc.plan.m[i].off), enc(seg2, 1u, sc.plan.m[i].off), sc.plan.m[i].idle);
    const uint32_t idleMapperW = idle_for(oldReal, seg1, seg2, mapper(seg2, vNew), mapper(seg2, 1u), idleMapper), idleSymCntlW = idle_for(oldReal, seg1, seg2, symcntl(seg2, vNew), symcntl(seg2, 1u), idleSymCntl),
                   idleSymEnW = idle_for(oldReal, seg1, seg2, symen(seg1, vNew), symen(seg1, 1u), idleSymEn);
    // 2. the old encoder goes idle (still "connector 1"): enables off (the video stream first), the firmware's transmitter off, the rest, the clocks last
    r.stage = kStOldIdle; r.mutated = 1u;
    for (int k = 4; k >= 0; --k) if (const Move *m = find(sc.plan, kEnableOn[k])) if (!e.put(enc(seg2, 1u, m->off), m->idle)) return false;
    e.sleep_ms(20u);                                                       // more than a frame at any rate: the stream is really off before the transmitter goes
    if (!e.tx(oldReal, false, 0u)) return false;
    if (!e.put(mapper(seg2, 1u), idleMapperW)) return false;
    for (uint32_t i = 0; i < sc.plan.n; ++i) if (role(sc.plan.m[i].off) == kConfig && !e.put(enc(seg2, 1u, sc.plan.m[i].off), sc.plan.m[i].idle)) return false;
    for (uint32_t i = 0; i < sc.plan.n; ++i) if (role(sc.plan.m[i].off) == kClock && !e.put(enc(seg2, 1u, sc.plan.m[i].off), sc.plan.m[i].idle)) return false;
    if (!e.put(symcntl(seg2, 1u), idleSymCntlW) || !e.put(symen(seg1, 1u), idleSymEnW)) return false;
    // 3. the exchange: "connector 1" is the new connector from here on
    r.stage = kStFlip;
    e.flip(newReal);
    r.flipped = 1u;
    // 4. the new encoder gets the lit image IN THE ORDER OF THE PROVEN BRING-UP (navi48_dp2.inc stage_route / stage_enable).
    //    10 Dec 2026 07:39, on the card: this step wrote the lit symbol-clock words (root enable set, the PHY's clock gate) and then turned the
    //    back-end clock on while the new connector's transmitter was still OFF. The back end was then fed a clock that did not run, and from the
    //    next read on EVERY register of the card answered all ones after 220 ms (machine lost). The proven order never does that: before the
    //    firmware's transmitter ENABLE it sets only the symbol clock's source and front-end bit; the root enable and the PHY's clock gate are
    //    the firmware's, and are completed after the ENABLE.
    r.stage = kStNewLit;
    if (!e.put(symen(seg1, 1u), litSymEn & ~kSymRoot)) return false;                                   // source + front-end bit, NO root enable
    if (!e.put(mapper(seg2, 1u), litMapper)) return false;
    const uint32_t first[4] = { kFeCntl, kBeCntl, kBeClk, kFeClk };      // the two selects, then the clocks: back end first (no initializer_list in the kernel)
    for (uint32_t k = 0; k < 4u; ++k) if (const Move *m = find(sc.plan, first[k])) if (!e.put(enc(seg2, 1u, m->off), m->lit)) return false;
    if (const Move *m = find(sc.plan, kFeEn)) if (!e.put(enc(seg2, 1u, kFeEn), m->lit)) return false;
    for (uint32_t i = 0; i < sc.plan.n; ++i) {
        const uint32_t off = sc.plan.m[i].off;
        if (role(off) == kConfig && off != kFeCntl && off != kBeCntl && !e.put(enc(seg2, 1u, off), sc.plan.m[i].lit)) return false;
    }
    {   // the pad of the new connector as the old one had it: AUX mode (not I2C), the AUX engine on its own hot-plug line, the hot-plug interrupt setup (never an acknowledge bit)
        const uint32_t pad = e.rd(aux_ctrl5(seg2));
        if (pad == 0xffffffffu || !e.put(ddc_mask(seg2, 1u), litDdc) || !e.put(aux_ctrl5(seg2), (pad & ~kPadI2cHome) | (litPad & kPadI2cHome)) ||
            !e.put(aux_control(seg2, 1u), litAux) || !e.put(hpd_int_control(seg2, 1u), litHpd & ~kHpdAckBits)) return false;
    }
    if (!e.tx(newReal, true, linkKhz)) return false;                        // the PHY runs from here: a symbol clock exists; the return engine stops and retrains the link
    if (!e.put(symcntl(seg2, 1u), litSymCntl) || !e.put(symen(seg1, 1u), litSymEn)) return false;      // now the PHY's clock gate and the root enable
    for (int k = 1; k < 5; ++k) if (const Move *m = find(sc.plan, kEnableOn[k])) if (!e.put(enc(seg2, 1u, m->off), m->lit)) return false;
    r.be = e.rd(enc(seg2, 1u, kBeEn)); r.vid = e.rd(enc(seg2, 1u, kVidStream));
    r.stage = kStDone;
    return true;
}

// ---- the watcher's rule (500 ms ticks): the main connector has lost its sink and exactly ONE free connector has one ----
constexpr uint32_t kLowTicks = 2u, kHighTicks = 3u, kBackoffTicks = 20u;
struct State { uint32_t low, high, cand, backoff; };
struct Decision { bool move; uint32_t connector; };
// senseMain: the main connector's line. sense[i] / free_[i]: connector i's line, and whether it is a DisplayPort connector that carries neither display.
inline Decision tick(State &s, bool senseMain, const bool sense[n48port::kDpConnectors], const bool free_[n48port::kDpConnectors]) {
    if (s.backoff) --s.backoff;
    if (senseMain) { s.low = 0u; s.high = 0u; return Decision{ false, 0u }; }
    if (s.low < 0xffffu) ++s.low;
    uint32_t n = 0u, c = 0u;
    for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) if (free_[i] && sense[i]) { ++n; c = i; }
    if (n != 1u) { s.high = 0u; return Decision{ false, 0u }; }
    if (s.high == 0u || s.cand != c) { s.cand = c; s.high = 1u; } else if (s.high < 0xffffu) ++s.high;
    if (s.low >= kLowTicks && s.high >= kHighTicks && s.backoff == 0u) return Decision{ true, c };
    return Decision{ false, 0u };
}
// after an attempt: no second attempt for kBackoffTicks, whatever happened
inline void attempted(State &s) { s.low = 0u; s.high = 0u; s.backoff = kBackoffTicks; }
}   // namespace n48mm
#endif
