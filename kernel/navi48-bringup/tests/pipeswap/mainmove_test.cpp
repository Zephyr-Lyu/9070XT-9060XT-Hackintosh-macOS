// Host test of dcn/navi48_mainmove_pure.h (877 / 10 Dec 2026): the main display's encoder image moved to another DisplayPort connector,
// over a register file that goes through the real connector exchange (amd/n48_portswap_pure.h). What the card must hold afterwards:
//   * the driver's "connector 1" reads exactly what it read before (the engines find the registers they left, on the new connector);
//   * the old connector's encoder holds the idle image as it WAS on the card (no instance name translated into it);
//   * nothing of a third connector (the second display's) is written;
//   * the firmware's transmitter: old off, then new on, and no hot-plug acknowledge bit is ever written.
#include <cstdio>
#include <vector>
#include "dcn/navi48_mainmove_pure.h"
#include <map>
#include "dcn/navi48_dp_bootproof.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using namespace n48mm;
constexpr uint32_t S1 = 0xc0u, S2 = 0x34c0u, kRegs = S2 + 0x2c00u;

struct Tx { uint32_t real; bool on; uint32_t khz; };
struct Card {
    std::vector<uint32_t> reg = std::vector<uint32_t>(kRegs, 0u);
    uint32_t port = n48port::kHome;      // the real connector the exchange points "connector 1" at (kHome = off)
    std::vector<uint32_t> wrote;         // card addresses written
    std::vector<Tx> txs;
    unsigned flips = 0, sleeps = 0;
    bool refusePut = false;
    uint32_t rd(uint32_t a) { return n48port::value(port, S1, S2, a, reg[n48port::addr(port, S1, S2, a)]); }
    bool put(uint32_t a, uint32_t v) {
        if (refusePut) return false;
        const uint32_t c = n48port::addr(port, S1, S2, a);
        reg[c] = n48port::value(port, S1, S2, a, v); wrote.push_back(c); return true;
    }
    uint32_t symEnAtOn = 0xffffffffu, symCntlAtOn = 0xffffffffu, beClkAtOn = 0u, feEnAtOn = 0u;      // the card's words of the connector whose transmitter goes ON, at that moment
    bool tx(uint32_t real, bool on, uint32_t khz) {
        if (on) { symEnAtOn = reg[S1 + n48port::kSymclkA + real]; symCntlAtOn = reg[S2 + 0x52u + real];
                  beClkAtOn = reg[S2 + kEncBase + kEncStride * real + kBeClk]; feEnAtOn = reg[S2 + kEncBase + kEncStride * real + kFeEn]; }
        txs.push_back(Tx{ real, on, khz }); return true;
    }
    void flip(uint32_t newReal) { port = newReal; ++flips; }
    void sleep_ms(uint32_t) { ++sleeps; }
    uint32_t virt(uint32_t real) const { return !n48port::active(port) ? real : real == port ? n48port::kHome : real == n48port::kHome ? port : real; }
};
// card addresses of instance i
static uint32_t cEnc(uint32_t i, uint32_t off) { return S2 + kEncBase + kEncStride * i + off; }
static uint32_t cMapper(uint32_t i) { return S2 + n48port::kMapper0 + i; }
static uint32_t cSymCntl(uint32_t i) { return S2 + 0x52u + i; }
static uint32_t cSymEn(uint32_t i) { return S1 + n48port::kSymclkA + i; }
static uint32_t cAux(uint32_t i) { return S2 + n48port::kAuxControl0 + n48port::kAuxStride * i; }
static uint32_t cHpd(uint32_t i) { return S2 + 0x175au + 8u * i + 1u; }
static uint32_t cDdc(uint32_t i) { return S2 + 0x28d0u + 4u * i; }
// does card address c belong to instance i of any per-connector block?
static bool of_instance(uint32_t c, uint32_t i) {
    for (const n48port::Block &b : n48port::kBlocks) {
        const uint32_t base = (b.seg == 1u ? S1 : S2) + b.base + b.stride * i;
        if (c >= base && c - base < b.span) return true;
    }
    return false;
}
// A card with the main display lit on real connector `lit`; every other DisplayPort encoder idle.
static void build(Card &k, uint32_t lit) {
    for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) {
        for (uint32_t off = 0; off < kEncSpan; ++off) k.reg[cEnc(i, off)] = 0x01000000u + off * 0x101u;      // the same in every instance: no difference
        k.reg[cEnc(i, 0xcfu)] = 0xffffffffu; k.reg[cEnc(i, 0xffu)] = 0xffffffffu;                            // the two holes
        k.reg[cEnc(i, kFeEn)] = 0u; k.reg[cEnc(i, kBeEn)] = 0u; k.reg[cEnc(i, kVidStream)] = 0u; k.reg[cEnc(i, kFifo0)] = 0u; k.reg[cEnc(i, kSecCntl)] = 0u;
        k.reg[cEnc(i, kFeClk)] = 0u; k.reg[cEnc(i, kBeClk)] = 0u; k.reg[cEnc(i, kBeCntl)] = 0x00000000u;        // idle: reset values, no instance named
        k.reg[cMapper(i)] = 0u; k.reg[cSymCntl(i)] = 0u; k.reg[cSymEn(i)] = 0u;
        k.reg[cAux(i)] = 0x00000000u; k.reg[cHpd(i)] = 0u; k.reg[cDdc(i)] = 0u;
    }
    const uint32_t i = lit;
    k.reg[cEnc(i, kFeEn)] = 1u; k.reg[cEnc(i, kBeEn)] = 1u; k.reg[cEnc(i, kVidStream)] = 0x00010201u; k.reg[cEnc(i, kFifo0)] = 0x1du; k.reg[cEnc(i, kSecCntl)] = 0x11u;
    k.reg[cEnc(i, kFeClk)] = 0x10u | i; k.reg[cEnc(i, kBeClk)] = 0x11u;
    k.reg[cEnc(i, kBeCntl)] = (1u << (8u + i)) | (i << 28) | 0x10000u;      // this front end, this hot-plug line
    for (uint32_t off = 0x60u; off < 0x80u; ++off) k.reg[cEnc(i, off)] ^= 0x00550000u;      // 32 configuration registers of a lit encoder
    k.reg[cMapper(i)] = i; k.reg[cSymCntl(i)] = 0x3u; k.reg[cSymEn(i)] = 0x10u | (i << 8) | 1u;
    k.reg[cAux(i)] = 0x00010001u | (i << 20); k.reg[cHpd(i)] = 0x00110101u;      // with both acknowledge bits set in the image: never written as 1
    k.reg[cDdc(i)] = 0x00010000u;
    k.reg[S2 + n48port::kAuxCtrl5] = 0x00007000u & ~(1u << (12u + i));        // the lit pad in AUX mode, the others in I2C mode
}

static void scenario(uint32_t oldReal, uint32_t newReal) {
    Card k; build(k, oldReal); k.port = oldReal;
    const uint32_t third = 3u - oldReal - newReal;
    const std::vector<uint32_t> before = k.reg;
    std::vector<uint32_t> viewBefore(kEncSpan);
    for (uint32_t off = 0; off < kEncSpan; ++off) viewBefore[off] = k.rd(enc(S2, 1u, off));
    const uint32_t vMapper = k.rd(mapper(S2, 1u)), vSymCntl = k.rd(symcntl(S2, 1u)), vSymEn = k.rd(symen(S1, 1u)), vAux = k.rd(aux_control(S2, 1u)), vDdc = k.rd(ddc_mask(S2, 1u));
    static Scratch sc; Result r{};
    const bool ok = execute(k, S1, S2, oldReal, newReal, k.virt(newReal), 810000u, sc, r);
    CHECK(ok && r.stage == kStDone && r.flipped == 1u && r.mutated == 1u && k.flips == 1u && k.port == newReal);
    CHECK(r.moves >= 30u && r.moves <= kMaxMoves);
    // the driver's connector 1 reads what it read before
    for (uint32_t off = 0; off < kEncSpan; ++off) CHECK(k.rd(enc(S2, 1u, off)) == viewBefore[off]);
    CHECK(k.rd(mapper(S2, 1u)) == vMapper && k.rd(symcntl(S2, 1u)) == vSymCntl && k.rd(symen(S1, 1u)) == vSymEn);
    CHECK(k.rd(aux_control(S2, 1u)) == vAux && k.rd(ddc_mask(S2, 1u)) == vDdc);
    CHECK((k.rd(enc(S2, 1u, kBeEn)) & 1u) && (k.rd(enc(S2, 1u, kVidStream)) & 1u) && r.be == k.rd(enc(S2, 1u, kBeEn)));
    // on the card: the new connector's back end names ITS front end and ITS hot-plug line; the old one is idle as an idle encoder was
    CHECK(k.reg[cEnc(newReal, kBeCntl)] == ((1u << (8u + newReal)) | (newReal << 28) | 0x10000u));
    CHECK(k.reg[cMapper(newReal)] == newReal && k.reg[cSymEn(newReal)] == (0x10u | (newReal << 8) | 1u) && k.reg[cAux(newReal)] == (0x00010001u | (newReal << 20)));
    for (uint32_t off = 0; off < kEncSpan; ++off) CHECK(k.reg[cEnc(oldReal, off)] == before[cEnc(newReal, off)]);
    CHECK(k.reg[cMapper(oldReal)] == before[cMapper(newReal)] && k.reg[cSymCntl(oldReal)] == before[cSymCntl(newReal)] && k.reg[cSymEn(oldReal)] == before[cSymEn(newReal)]);
    // the new pad is in AUX mode; the hot-plug setup carries no acknowledge bit
    CHECK(!(k.reg[S2 + n48port::kAuxCtrl5] & (1u << (12u + newReal))));
    CHECK(k.reg[cHpd(newReal)] == (0x00110101u & ~kHpdAckBits));
    // the firmware's transmitter: old off, new on at the link rate
    CHECK(k.txs.size() == 2u && k.txs[0].real == oldReal && !k.txs[0].on && k.txs[1].real == newReal && k.txs[1].on && k.txs[1].khz == 810000u);
    // 10 Dec 2026 (the card stopped answering): while the new transmitter is still off, its symbol clock has NO root enable and its PHY clock gate
    // is untouched (the idle value); the clocks and the front end are already on, as in the proven bring-up. Both are complete at the end (above).
    CHECK(!(k.symEnAtOn & kSymRoot) && (k.symEnAtOn & 0x10u) && k.symCntlAtOn == before[cSymCntl(newReal)]);
    CHECK(k.beClkAtOn == 0x11u && (k.feEnAtOn & 1u));
    // nothing of the third connector, nothing outside the two connectors' blocks (the shared pad-mode word aside)
    for (uint32_t c = 0; c < kRegs; ++c) if (of_instance(c, third) && !of_instance(c, oldReal) && !of_instance(c, newReal)) CHECK(k.reg[c] == before[c]);
    for (uint32_t c : k.wrote) CHECK(of_instance(c, oldReal) || of_instance(c, newReal) || c == S2 + n48port::kAuxCtrl5);
    CHECK(k.sleeps >= 1u);
}

int main() {
    // 1. every pair of connectors, both directions (also to and from the home connector, where the exchange goes off / on)
    for (uint32_t o = 0; o < n48port::kDpConnectors; ++o) for (uint32_t n = 0; n < n48port::kDpConnectors; ++n) if (o != n) scenario(o, n);
    // 2. refusals change nothing: the new connector's encoder is lit too; the old one is not lit; a register cannot be read
    {
        Card k; build(k, 0u); k.port = 0u; k.reg[cEnc(2u, kBeEn)] = 1u; k.reg[cEnc(2u, kFeEn)] = 1u; k.reg[cEnc(2u, kVidStream)] = 1u;
        static Scratch sc; Result r{};
        CHECK(!execute(k, S1, S2, 0u, 2u, k.virt(2u), 810000u, sc, r) && r.mutated == 0u && k.wrote.empty() && k.txs.empty() && k.flips == 0u);
    }
    {
        Card k; build(k, 0u); k.port = 0u; k.reg[cEnc(0u, kVidStream)] = 0u;
        static Scratch sc; Result r{};
        CHECK(!execute(k, S1, S2, 0u, 2u, k.virt(2u), 810000u, sc, r) && r.mutated == 0u && k.wrote.empty() && k.txs.empty());
    }
    {
        Card k; build(k, 0u); k.port = 0u; k.reg[cMapper(2u)] = 0xffffffffu;
        static Scratch sc; Result r{};
        CHECK(!execute(k, S1, S2, 0u, 2u, k.virt(2u), 810000u, sc, r) && r.mutated == 0u && k.wrote.empty() && k.txs.empty());
    }
    // 3. a refused write stops the sequence where it is (the caller then ends moves for the boot): reported as mutated
    {
        Card k; build(k, 0u); k.port = 0u; k.refusePut = true;
        static Scratch sc; Result r{};
        CHECK(!execute(k, S1, S2, 0u, 2u, k.virt(2u), 810000u, sc, r) && r.mutated == 1u && r.stage == kStOldIdle && k.flips == 0u && k.txs.empty());
    }
    // 4. the verdict: only a live high-rate link whose old connector lost its sink and whose new one has one; never onto the second display's connector
    CHECK(verdict(0u, 2u, true, 1u, true, false, true, true) == Why::Ok);
    CHECK(verdict(0u, 1u, true, 1u, true, false, true, true) == Why::SecondLink);
    CHECK(verdict(0u, 2u, true, 1u, false, false, true, true) == Why::NotLive);
    CHECK(verdict(0u, 2u, true, 1u, true, true, true, true) == Why::OldSense);
    CHECK(verdict(0u, 2u, true, 1u, true, false, false, true) == Why::NewSense);
    CHECK(verdict(0u, 0u, true, 1u, true, false, true, true) == Why::Same && verdict(0u, 3u, true, 1u, true, false, true, true) == Why::Arg);
    CHECK(verdict(0u, 2u, true, 1u, true, false, true, false) == Why::Layout);
    // 5. the watcher: two low ticks of the main line and three high ticks of exactly ONE free connector; then a pause of twenty ticks
    {
        State s{};
        const bool none[3] = { false, false, false }, two[3] = { false, false, true }, both[3] = { false, true, true }, freeAll[3] = { false, true, true }, freeTwo[3] = { false, false, true };
        CHECK(!tick(s, true, two, freeTwo).move);
        CHECK(!tick(s, false, none, freeTwo).move && !tick(s, false, two, freeTwo).move && !tick(s, false, two, freeTwo).move);
        const Decision d = tick(s, false, two, freeTwo);
        CHECK(d.move && d.connector == 2u);
        attempted(s);
        for (int i = 0; i < 19; ++i) CHECK(!tick(s, false, two, freeTwo).move);
        CHECK(tick(s, false, two, freeTwo).move);
        State t{};
        for (int i = 0; i < 8; ++i) CHECK(!tick(t, false, both, freeAll).move);      // two candidates: none is chosen
    }
    // The new connector's AUX words before the return to 60 Hz adopts the link (n48dpboot::close_aux_rules; run_main_move calls it after the
    // exchange flipped). The transport's guard reads the boot-proof rules at every step.
    {
        using Regs = std::map<uint32_t, uint32_t>;
        const auto run = [](Regs &r, unsigned &writes) {
            writes = 0;
            return n48dpboot::close_aux_rules([&](uint32_t o) { return r.count(o) ? r[o] : 0u; }, [&](uint32_t o, uint32_t want, uint32_t) { r[o] = want; ++writes; });
        };
        const auto firstBad = [](Regs &r) { uint32_t off = 0, val = 0; return n48dpboot::first_failing_rule([&](uint32_t o) { return r.count(o) ? r[o] : 0u; }, off, val); };
        // the words of a connector the firmware set up (boot, no sleep since): every rule holds, nothing is written (the moves of 10 Dec 2026 that worked)
        const Regs fw{ {0x21b7, 0x100}, {0x21e0, 0x10000200}, {0x16ce, 0x01140101}, {0x16d7, 0x00021c7a}, {0x16d8, 0x103d1110}, {0x16d9, 0x4500}, {0x28d4, 0x00410000}, {0x291d, 0x000182aa},
                       {0x28f7, 0x100}, {0x1762, 0x12}, {0x1764, 0x10000000}, {0x21b8, 0x10}, {0x21b9, 1}, {0x21df, 0x10}, {0x21e1, 1} };
        unsigned w = 0;
        { Regs r = fw; CHECK(run(r, w) == 0u && w == 0u && r == fw && firstBad(r) < 0); }
        // after a wake: a connector that was not the main one reads the reset word in 0x16d8 (0x103d1010, as the wake's own log names it)
        { Regs r = fw; r[0x16d8] = 0x103d1010; CHECK(firstBad(r) == 4); CHECK(run(r, w) == 1u && w == 1u && r[0x16d8] == 0x103d1110 && firstBad(r) < 0); }
        // only a failing rule's bits change: what the rule does not cover stays as the card has it
        { Regs r = fw; r[0x16d8] = 0x803d1018; r[0x16d9] = 0xabc00000; CHECK(run(r, w) == 2u && r[0x16d8] == 0x903d1118 && r[0x16d9] == 0xabc04500 && firstBad(r) < 0); }
        // an AUX block nobody wrote: all four words
        { Regs r = fw; r[0x16ce] = 0; r[0x16d7] = 0; r[0x16d8] = 0; r[0x16d9] = 0; CHECK(run(r, w) == 4u && firstBad(r) < 0); }
        // a word that cannot be read is left alone, and nothing outside the AUX block is ever written (the encoder's words are the move's own)
        { Regs r = fw; r[0x16d8] = 0xffffffffu; CHECK(run(r, w) == 0u && r[0x16d8] == 0xffffffffu); }
        { Regs r = fw; r[0x21e0] = 0x20000200; r[0x1764] = 0; CHECK(run(r, w) == 0u && r[0x21e0] == 0x20000200 && r[0x1764] == 0u && firstBad(r) == 1); }
    }
    if (fails) { std::printf("mainmove_test: %d FAILED\n", fails); return 1; }
    std::printf("mainmove_test: ok\n");
    return 0;
}
