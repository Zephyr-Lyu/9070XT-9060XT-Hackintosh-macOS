// roadmap-4k160 hp1 (live hot-plug, stage P1): the second display's slot without a display at boot (dcn/navi48_dp2_idle_pure.h).
// Proven here: which boot gets the slot, the stand-in EDID (valid, parsed back to the raster the pipe scans, what the snapshot carries), what a relink / an adoption
// tells macOS before and after the first display (with a display published: 917's answers, value for value), and whole plug / unplug stories on the watcher's own
// state functions. The kext's glue is pinned by a source scan.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "../source_text.h"
#include "dcn/navi48_dp2_rate_pure.h"
#include "dcn/navi48_dp2_modes_pure.h"
#include "dcn/navi48_dp2_live_pure.h"
#include "dcn/navi48_dp2_idle_pure.h"
#include "dcn/navi48_dp2_hotplug_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static std::string slurp(const std::string &p) { std::ifstream f(p); std::stringstream s; s << f.rdbuf(); return s.str(); }
static size_t count(const std::string &t, const char *n) { size_t c = 0, i = 0; while ((i = t.find(n, i)) != std::string::npos) { ++c; i += std::strlen(n); } return c; }
static bool same(const Edid::DetailedTiming &a, const Edid::DetailedTiming &b) {
    return a.pixelClockKHz == b.pixelClockKHz && a.hActive == b.hActive && a.hBlank == b.hBlank && a.hSyncOffset == b.hSyncOffset && a.hSyncWidth == b.hSyncWidth && a.vActive == b.vActive &&
           a.vBlank == b.vBlank && a.vSyncOffset == b.vSyncOffset && a.vSyncWidth == b.vSyncWidth && a.hSyncPositive == b.hSyncPositive && a.vSyncPositive == b.vSyncPositive && a.interlaced == b.interlaced;
}
// the two monitors of this desk (ioreg EDID,AUX1 / EDID,AUX2, 17 Nov 2026): base blocks only
static const uint8_t kXg27[128] = { 0x00,0xff,0xff,0xff,0xff,0xff,0xff,0x00,0x06,0xb3,0x54,0x27,0x01,0x01,0x01,0x01,0x28,0x21,0x01,0x04,0xb5,0x3c,0x22,0x78,0x3b,0xae,0xa0,0xac,0x52,0x40,0xb1,0x24,
    0x0e,0x50,0x54,0x25,0x4a,0x00,0x81,0xc0,0x81,0x40,0x81,0x80,0xa9,0x40,0xd1,0xc0,0x01,0x01,0x01,0x01,0x01,0x01,0x4d,0xd0,0x00,0xa0,0xf0,0x70,0x3e,0x80,0x30,0x20,
    0x35,0x00,0x55,0x50,0x21,0x00,0x00,0x1a,0x00,0x00,0x00,0xfd,0x0c,0x30,0xa0,0x7d,0x7d,0xa0,0x01,0x0a,0x20,0x20,0x20,0x20,0x20,0x20,0x00,0x00,0x00,0xfc,0x00,0x58,
    0x47,0x32,0x37,0x55,0x43,0x53,0x0a,0x20,0x20,0x20,0x20,0x20,0x00,0x00,0x00,0xff,0x00,0x53,0x35,0x4c,0x4d,0x54,0x46,0x31,0x39,0x39,0x38,0x31,0x30,0x0a,0x02,0x9c };
static const uint8_t kGb27[128] = { 0x00,0xff,0xff,0xff,0xff,0xff,0xff,0x00,0x34,0x81,0x70,0x02,0x01,0x00,0x00,0x00,0x0b,0x21,0x01,0x04,0xb5,0x3c,0x22,0x78,0xbb,0x7a,0x01,0xb3,0x4a,0x35,0xb8,0x25,
    0x0e,0x50,0x54,0xa5,0xcb,0x00,0x81,0x80,0x81,0x8f,0x95,0x00,0xa9,0xc0,0xb3,0x00,0x01,0x01,0x01,0x01,0x01,0x01,0x02,0x3a,0x80,0x18,0x71,0x38,0x2d,0x40,0x58,0x2c,
    0x45,0x00,0x55,0x50,0x21,0x00,0x00,0x1a,0x00,0x00,0x00,0xff,0x00,0x0a,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x00,0x00,0x00,0xfd,0x0c,0x30,
    0xa5,0xf5,0xf5,0x3c,0x01,0x0a,0x20,0x20,0x20,0x20,0x20,0x20,0x00,0x00,0x00,0xfc,0x00,0x47,0x42,0x2d,0x32,0x37,0x31,0x37,0x46,0x46,0x0a,0x20,0x20,0x20,0x01,0x8e };
// The driver's src folder: argv[1] when given; else looked for from the folder the test is run in (the kext's folder, as run_tests.sh runs it, or the test's own).
static std::string src_dir(int argc, char **argv) {
    if (argc > 1) return argv[1];
    for (const char *d : { "src", "../../src" }) if (std::ifstream(std::string(d) + "/Navi48Dp2ABI.h").good()) return d;
    return "src";
}
using namespace n48dp2i;
int main(int argc, char **argv) {
    const std::string src = src_dir(argc, argv);
    // ---- 1. which boot gets the idle slot
    for (unsigned m = 0; m < 64u; ++m) {
        const uint32_t nv = (m & 3u); const bool allowed = m & 4u, foreign = m & 8u, hdmi = m & 16u, sink = m & 32u;
        CHECK(wanted(nv, allowed, foreign, hdmi, sink) == (nv == 1u && allowed && !foreign && !hdmi && !sink));
    }
    CHECK(!wanted(0u, true, false, false, false));            // the switch absent: 954's boot
    CHECK(wanted(1u, true, false, false, false));
    { const bool a[3] = { false, false, false }; CHECK(first_connector(a) == kNone); }
    { const bool a[3] = { true, false, true }; CHECK(first_connector(a) == 0u); }
    { const bool a[3] = { false, false, true }; CHECK(first_connector(a) == 2u); }      // this desk: the 4K on connector 1, connector 0 or 2 free
    { const bool a[3] = { false, true, true }; CHECK(first_connector(a) == 1u); }
    // ---- 2. the stand-in EDID
    uint8_t e[256]; std::memset(e, 0xee, sizeof e);
    idle_edid(n48dp2r::kBootTiming, e);
    CHECK(n48disp_edid_header_ok(e)); CHECK(n48disp_edid_sum_ok(e)); CHECK(e[126] == 0u); CHECK(e[128] == 0xee);      // one block, nothing written beyond it
    Edid::BaseInfo b{};
    CHECK(Edid::parseBaseBlock(e, 128u, b));
    CHECK(b.dtdCount == 1u); CHECK(b.hasPreferred); CHECK(b.extensionCount == 0u);
    CHECK(same(b.dtds[0], n48dp2r::kBootTiming));
    CHECK(b.dtds[0].refreshMilliHz() == 60000u);
    CHECK(std::memcmp(e + 72 + 5, "N48 IDLE\n", 9) == 0);
    { uint8_t snap[256]; CHECK(n48dp2l::snap_edid(e, 128u, snap) == 128u); CHECK(std::memcmp(snap, e, 128u) == 0); for (unsigned i = 128; i < 256; ++i) CHECK(snap[i] == 0u); }
    CHECK(std::memcmp(e, kXg27, 128u) != 0 && std::memcmp(e, kGb27, 128u) != 0);
    // the descriptor writer against real descriptors: both monitors' preferred timings, parsed, written, compared byte for byte (size bytes included)
    for (const uint8_t *mon : { kXg27, kGb27 }) {
        Edid::BaseInfo mb{};
        CHECK(Edid::parseBaseBlock(mon, 128u, mb)); CHECK(mb.dtdCount >= 1u);
        uint8_t d[18];
        const uint32_t wmm = mon[54 + 12] | ((mon[54 + 14] >> 4) << 8), hmm = mon[54 + 13] | ((mon[54 + 14] & 0xfu) << 8);
        dtd_bytes(mb.dtds[0], wmm, hmm, d);
        CHECK(std::memcmp(d, mon + 54, 18u) == 0);
    }
    // any raster the base geometry may carry parses back to itself
    static const Edid::DetailedTiming kT[] = { { 148500u, 1920, 280, 88, 44, 1080, 45, 4, 5, true, true, false }, { 74250u, 1280, 370, 110, 40, 720, 30, 5, 5, true, true, false },
                                               { 389890u, 1920, 160, 48, 32, 1080, 56, 3, 5, true, false, false }, { 533250u, 3840, 160, 48, 32, 2160, 62, 3, 5, true, false, false } };
    for (const auto &t : kT) {
        uint8_t x[128]; idle_edid(t, x);
        Edid::BaseInfo xb{};
        CHECK(n48disp_edid_header_ok(x) && n48disp_edid_sum_ok(x) && Edid::parseBaseBlock(x, 128u, xb) && xb.dtdCount == 1u && same(xb.dtds[0], t));
    }
    // ---- 3. a relink: with a display published the answer is 917's expression, value for value
    for (unsigned m = 0; m < 8u; ++m) {
        const bool read = m & 1u, differs = m & 2u, watcher = m & 4u;
        const bool old917 = read && differs && watcher;                                   // gLiveWant = gEdidPubValid && gEdidLen >= 128 && memcmp != 0 && live_swap_on()
        CHECK((relinked(true, old917, read, watcher) == Relinked::Adopt) == old917);
        CHECK(relinked(true, old917, read, watcher) != Relinked::Hold);                   // a published display is never "held"
        // without a published display (917's rule is false by its first term): adopted when it can be, held otherwise - never "known"
        CHECK(relinked(false, false, read, watcher) == ((read && watcher) ? Relinked::Adopt : Relinked::Hold));
    }
    // ---- 4. the adoption's end: with a display published it IS n48dp2l::live
    for (unsigned m = 0; m < 4u; ++m) for (uint32_t on = 0; on < 2u; ++on) {
        const bool adopted = m & 1u;
        n48dp2l::State a = { 7u, on, 3u, 1u }, c = a;
        const bool ra = settle(a, true, adopted), rc = n48dp2l::live(c, adopted);
        CHECK(ra == rc && a.gen == c.gen && a.online == c.online && a.absent == c.absent && a.slept == c.slept);
    }
    { n48dp2l::State s = kStart; CHECK(!settle(s, false, false)); CHECK(s.gen == 1u && s.online == 0u); }      // a refused first adoption: nothing is told
    // ---- 5. stories on the watcher's own functions
    {   // boot with one display, the slot idle; minutes pass; a monitor is plugged, adopted; unplugged; plugged again; another one replaces it
        n48dp2l::State s = kStart;
        CHECK(s.gen == 1u && s.online == 0u);
        for (unsigned i = 0; i < 1000u; ++i) CHECK(!n48dp2l::tick(s, false, true, true));                        // idle: nothing is ever told (it is offline already)
        CHECK(s.gen == 1u && s.online == 0u);
        n48dp2hp::State hp{}; const bool allowed[3] = { true, false, true }; bool sense[3] = { false, false, false };
        for (unsigned i = 0; i < 20u; ++i) CHECK(n48dp2hp::tick(hp, false, 0u, sense, allowed).act == n48dp2hp::Act::None);
        sense[2] = true;                                                                                          // the cable goes into connector 2
        CHECK(n48dp2hp::tick(hp, false, 0u, sense, allowed).act == n48dp2hp::Act::None);
        CHECK(n48dp2hp::tick(hp, false, 0u, sense, allowed).act == n48dp2hp::Act::None);
        const n48dp2hp::Decision d = n48dp2hp::tick(hp, false, 0u, sense, allowed);
        CHECK(d.act == n48dp2hp::Act::Relink && d.connector == 2u);                                               // 1.5 s after the first contact, on the connector that has the sink
        n48dp2hp::relink_result(hp, 2u, true, false);
        CHECK(relinked(false, false, true, true) == Relinked::Adopt);
        CHECK(settle(s, true, true)); CHECK(s.gen == 2u && s.online == 1u);                                       // adopted: macOS gets the display
        for (unsigned i = 0; i < 100u; ++i) CHECK(!n48dp2l::tick(s, true, true, true));
        for (unsigned i = 0; i + 1u < n48dp2l::kOfflineTicks; ++i) CHECK(!n48dp2l::tick(s, false, true, true));   // unplugged: 3 s of grace
        CHECK(n48dp2l::tick(s, false, true, true)); CHECK(s.gen == 3u && s.online == 0u);
        CHECK(relinked(true, false, true, true) == Relinked::Known);                                              // the same monitor again
        CHECK(n48dp2l::live(s, false)); CHECK(s.gen == 4u && s.online == 1u);
        CHECK(relinked(true, true, true, true) == Relinked::Adopt);                                               // while online: another monitor on the link
        CHECK(settle(s, true, true)); CHECK(s.gen == 5u && s.online == 1u);
    }
    {   // the first display cannot be adopted (it lists no timing of the plane's size): offline stays; it leaves; a good one comes
        n48dp2l::State s = kStart;
        CHECK(relinked(false, false, true, true) == Relinked::Adopt);
        CHECK(!settle(s, false, false)); CHECK(s.gen == 1u && s.online == 0u);
        for (unsigned i = 0; i < 50u; ++i) CHECK(!n48dp2l::tick(s, true, true, true));
        for (unsigned i = 0; i < 50u; ++i) CHECK(!n48dp2l::tick(s, false, true, true));                           // its unplug tells nothing either
        CHECK(settle(s, true, true)); CHECK(s.gen == 2u && s.online == 1u);
    }
    {   // nobody watches (an aux framebuffer before 0.0.13): the idle slot never goes online by itself
        CHECK(relinked(false, false, true, false) == Relinked::Hold);
        CHECK(relinked(false, false, false, true) == Relinked::Hold);                                             // EDID not read
    }
    // ---- 6. the kext's glue (source scan)
    const std::string dp2 = slurp(src + "/dcn/navi48_dp2.inc"), hp = slurp(src + "/dcn/navi48_dp2_hotplug.inc"), live = slurp(src + "/dcn/navi48_dp2_live.inc"),
                      nub = slurp(src + "/Navi48DisplayNub.cpp"), abi = slurp(src + "/Navi48Dp2ABI.h"), dcn = n48test::source_with_parts(src + "/dcn/navi48_dcn.cpp");
    // The bring-up code is one unit kept in several files: a pin on it ("exactly once") counts over all of them.
    std::string br; bool brAll = true;
    for (const char *part : { "/Navi48Bringup.cpp", "/Navi48BringupScanout.cpp", "/Navi48BringupVram.cpp", "/Navi48BringupSdma.cpp", "/Navi48BringupInternal.hpp" }) {
        const std::string text = n48test::source_with_parts(src + part);
        if (text.empty()) { brAll = false; std::printf("FAIL the source file %s%s was not found or is empty\n", src.c_str(), part); }
        br += text;
    }
    CHECK(brAll);
    CHECK(!dp2.empty() && !hp.empty() && !live.empty() && !nub.empty() && !abi.empty() && !dcn.empty());
    CHECK(count(abi, "N48DP2_OP_UPIDLE = 30,") == 1u);
    CHECK(count(dp2, "bool run_up_idle(Ctx &c) {") == 1u);
    CHECK(count(dp2, "return stage_base(c) && stage_clock(c) && stage_timing(c);") == 1u);                        // `up`'s own three stages, nothing of a link
    CHECK(count(dp2, "else if (op == N48DP2_OP_UPIDLE) {") == 1u);
    CHECK(count(dp2, "dp2e::gIdleStart = 1u; dp2e::gLive = n48dp2i::kStart;") == 1u);
    CHECK(count(dp2, "dp2e::gUp = 1; dp2e::gLinkLive = 0; dp2e::gLinkKhz = 0; dp2e::gRateMode = 1u;") == 1u);
    CHECK(count(dp2, "const bool want917 = gEdidPubValid && gEdidLen >= 128u && memcmp(seen, gEdidPub, 128u) != 0 && live_swap_on();") == 1u);      // 917's expression, verbatim
    CHECK(count(dp2, "n48dp2i::relinked(slot_known(), want917, read, live_swap_on())") == 1u);
    CHECK(count(dp2, "bool dp2IdleSlot() { return dp2e::gIdleStart != 0u && dp2e::gEdidPubValid == 0u; }") == 1u);
    CHECK(count(hp, "n48dp2i::settle(gLive, slot_known(), adopted)") == 1u);
    CHECK(count(dp2, "inline bool slot_known() { return gEdidPubValid != 0u || gIdleStart == 0u; }") == 1u);      // a boot WITH a display: always "known" = 917, value for value
    CHECK(count(hp, "done && !gLiveWant && slot_known() && n48dp2l::live(gLive, false)") == 1u);
    CHECK(count(hp, "n48dp2l::live(gLive, adopted)") == 0u);
    CHECK(count(live, "if (gIdleStart && !gEdidBootValid && gEdidLen >= 128u) { memcpy(gEdidBoot, gEdid, 128u); gEdidBootValid = 1u; }") == 1u);
    CHECK(count(nub, "const bool idleSrc = dpSrc && n48dcn::dp2IdleSlot();") == 1u);
    CHECK(count(nub, "n48dp2i::idle_edid(n48dp2r::kBootTiming, edid);") == 1u);
    CHECK(count(nub, "__atomic_store_n(&gConnFlags, 0u, __ATOMIC_RELEASE); __atomic_store_n(&gConnGen, 1u, __ATOMIC_RELEASE);") == 1u);
    {   // the idle slot's connection state is set before the nub is registered; both statements must be there
        const size_t idleAt = nub.find("if (idleSrc) {      // hp1: what conn_state answers"), snapAt = nub.find("gSnap[slot] = snap;");
        CHECK(idleAt != std::string::npos && snapAt != std::string::npos && idleAt < snapAt);
    }
    CHECK(count(br, "n48dcn::dp2IdleWanted(nb_nvram_u32(\"navi48-dp2idle\"), dp2Allowed, foreign, hdmi, dp2)") == 1u);
    CHECK(count(br, "dp2Idle ? n48dcn::dp2(N48DP2_OP_UPIDLE, N48DP2_MAGIC, lr, bringupContext()) : n48dcn::dp2(N48DP2_OP_UP, N48DP2_MAGIC, lr, bringupContext());") == 1u);
    CHECK(count(br, "N48DP2_OP_UP, N48DP2_MAGIC") == 1u);                                                         // the native boot still has ONE `up` call
    {   // the idle header is included after the live header it builds on; both includes must be there
        const size_t idleAt = dcn.find("navi48_dp2_idle_pure.h"), liveAt = dcn.find("navi48_dp2_live_pure.h");
        CHECK(idleAt != std::string::npos && liveAt != std::string::npos && liveAt < idleAt);
    }
    std::printf("hp1 idle slot: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
