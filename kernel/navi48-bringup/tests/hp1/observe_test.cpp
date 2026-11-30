// roadmap-4k160 hp1: the hot-plug observation (dcn/navi48_hpd_observe_pure.h): what is recorded, when, and that the kext's glue only reads.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "navi48_hpd_observe_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static std::string slurp(const std::string &p) { std::ifstream f(p); std::stringstream s; s << f.rdbuf(); return s.str(); }
static size_t count(const std::string &t, const char *n) { size_t c = 0, i = 0; while ((i = t.find(n, i)) != std::string::npos) { ++c; i += std::strlen(n); } return c; }
using namespace n48hpo;
int main(int argc, char **argv) {
    const std::string src = argc > 1 ? argv[1] : "../../src";
    {   // this desk: the 4K on connector 1, the 1080p on connector 2, connector 0 and HDMI empty
        State s{}; bool v[4] = { false, true, true, false };
        CHECK(tick(s, v) == 0u);                                       // the first tick records, reports nothing
        CHECK(s.level[0] == 0u && s.level[1] == 1u && s.level[2] == 1u && s.level[3] == 0u);
        for (unsigned i = 0; i < 100u; ++i) CHECK(tick(s, v) == 0u);
        v[1] = false; CHECK(tick(s, v) == 0u); v[1] = true; CHECK(tick(s, v) == 0u);      // one low sample (an attention pulse): never an unplug
        CHECK(s.changes[1] == 0u && s.level[1] == 1u);
        v[3] = true;                                                   // an HDMI cable goes in
        CHECK(tick(s, v) == 0u); CHECK(tick(s, v) == (1u << 3)); CHECK(s.level[3] == 1u && s.changes[3] == 1u);
        CHECK(tick(s, v) == 0u);
        v[1] = false;                                                  // the 4K's cable is pulled
        CHECK(tick(s, v) == 0u); CHECK(tick(s, v) == (1u << 1)); CHECK(s.level[1] == 0u && s.changes[1] == 1u);
        v[1] = true; v[3] = false;                                     // ... plugged back while the HDMI cable leaves: two lines in one tick
        CHECK(tick(s, v) == 0u); CHECK(tick(s, v) == ((1u << 1) | (1u << 3)));
        CHECK(s.changes[1] == 2u && s.changes[3] == 2u && s.changes[0] == 0u && s.changes[2] == 0u);
    }
    for (unsigned m = 0; m < 16u; ++m) {                               // any start, any single flip: recorded after exactly kStable ticks, once
        for (unsigned f = 0; f < 4u; ++f) {
            State s{}; bool v[4] = { (m & 1u) != 0, (m & 2u) != 0, (m & 4u) != 0, (m & 8u) != 0 };
            CHECK(tick(s, v) == 0u);
            v[f] = !v[f];
            for (unsigned t = 1; t < kStable; ++t) CHECK(tick(s, v) == 0u);
            CHECK(tick(s, v) == (1u << f)); CHECK(s.level[f] == (v[f] ? 1u : 0u));
            for (unsigned t = 0; t < 10u; ++t) CHECK(tick(s, v) == 0u);
            CHECK(s.changes[f] == 1u);
        }
    }
    // roles: main on 1, second up on 2
    CHECK(role(1u, 1u, true, 2u) == 0u && role(2u, 1u, true, 2u) == 1u && role(0u, 1u, true, 2u) == 2u && role(3u, 1u, true, 2u) == 3u);
    CHECK(role(2u, 1u, false, 2u) == 2u);                              // no second display: its parked connector is a free one
    CHECK(!handled(0u) && handled(1u) && handled(2u) && !handled(3u)); // today: the main display's connector and HDMI are observed only
    // the glue: reads only (no write accessor, no op, no notify inside hp_observe)
    const std::string hp = slurp(src + "/dcn/navi48_dp2_hotplug.inc");
    const size_t a = hp.find("void hp_observe(n48hpo::State &os) {"), b = hp.find("void hp_thread(void *, wait_result_t) {");
    CHECK(a != std::string::npos && b != std::string::npos && a < b);
    const std::string body = hp.substr(a, b - a);
    for (const char *w : { "wr(", "upd(", "upd_soft(", "WREG32", "dp2(", "live_notify", "n48fb_dp2_notify", "dcn41_allow_write", "cmd_" }) CHECK(count(body, w) == 0u);
    CHECK(count(body, "rd(abs2(n48port::kHpdY))") == 1u && count(body, "hp_sense(i)") == 1u);
    CHECK(count(hp, "hp_observe(os);") == 1u);
    CHECK(hp.find("hp_observe(os);") < hp.find("if (__atomic_load_n(&gHpPaused, __ATOMIC_ACQUIRE)) { gHpState = 3u;"));
    std::printf("hp1 observe: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
