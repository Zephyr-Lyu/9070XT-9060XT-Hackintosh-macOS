// issue #27 (PowerColor RX 9070 XT, SANC G6 2560x1440 on DisplayPort = a FOREIGN main display; a Samsung 1080p60 DVI monitor on the HDMI port through an
// HDMI-to-DVI cable, hot-plug HIGH, EDID 1.3 read, never enumerated). Two rules, host-tested:
//   1. n48role::hdmi_stage_allowed: the boot HDMI stage beside a foreign main display (879 had it off) with navi48-foreign2, RX 9070 / 9070 XT;
//   2. n48fb::one_block_clear: a one-block EDID's block 1 is not part of it (fbpublish required its checksum: a DVI monitor's EDID would have been refused).
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "../../src/amd/n48_role_pure.h"
#include "../../src/amd/native_fb_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static std::string slurp(const std::string &p) { std::ifstream f(p); std::stringstream b; b << f.rdbuf(); return b.str(); }
static unsigned count(const std::string &s, const std::string &k) { unsigned n = 0; for (size_t i = s.find(k); i != std::string::npos; i = s.find(k, i + 1)) ++n; return n; }
static void sum(uint8_t *b) { unsigned s = 0; for (int i = 0; i < 127; ++i) s += b[i]; b[127] = (uint8_t)(256u - (s & 0xFFu)); }

int main(int argc, char **argv) {
    using n48role::hdmi_stage_allowed;
    // ---- 1. the HDMI stage
    CHECK(hdmi_stage_allowed(false, false, false, false));          // a qualified main display: as always
    CHECK(hdmi_stage_allowed(false, false, false, true));
    CHECK(hdmi_stage_allowed(true, true, true, false));                    // the issue's boot: foreign, navi48-foreign2=1, RX 9070 XT
    CHECK(!hdmi_stage_allowed(true, false, true, false));           // navi48-foreign2=0: as before 879
    CHECK(!hdmi_stage_allowed(true, true, false, false));           // not the reference card's PHY D (RX 9060 XT: its own PHY B / C paths)
    CHECK(!hdmi_stage_allowed(true, true, true, true));             // NVRAM navi48-noforeignhdmi=1

    // ---- 2. one-block EDIDs
    uint8_t e[256];
    std::memset(e, 0, sizeof e);
    const uint8_t hdr[8] = { 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00 };
    std::memcpy(e, hdr, 8); e[8] = 0x4c; e[9] = 0x2d; e[10] = 0xf8; e[11] = 0x08; e[18] = 1; e[19] = 3;      // SAM 0x08f8, EDID 1.3 (the issue's monitor)
    e[126] = 0; sum(e);
    std::memset(e + 128, 0xff, 128);                                       // what a 128-byte EEPROM gives for block 1
    CHECK(!n48disp_edid_sum_ok(e + 128));                                  // before: block 1 failed, fbpublish refused (kEdidBad)
    CHECK(n48fb::one_block_clear(e, 0u));
    for (int i = 128; i < 256; ++i) CHECK(e[i] == 0u);
    CHECK(n48disp_edid_sum_ok(e) && n48disp_edid_sum_ok(e + 128) && n48disp_edid_header_ok(e));
    n48fb::Data d{}; d.edidStatus = 0; d.block0Sum = true; d.block0Hdr = true; d.block1Sum = n48disp_edid_sum_ok(e + 128); d.propPresent = true; d.block0EqProp = true; d.apertureOk = true;
    CHECK(n48fb::data_verdict(d) == n48fb::kOk);
    // an EDID WITH an extension keeps block 1 and its rule
    uint8_t f[256]; std::memcpy(f, e, 128); f[126] = 1; sum(f); std::memset(f + 128, 0xff, 128);
    CHECK(!n48fb::one_block_clear(f, 0u) && f[128] == 0xff);
    // a failed read, a bad header or a bad checksum: nothing is cleared
    uint8_t g[256]; std::memcpy(g, e, 256); std::memset(g + 128, 0xff, 128);
    CHECK(!n48fb::one_block_clear(g, 7u) && g[200] == 0xff);
    g[0] = 1; CHECK(!n48fb::one_block_clear(g, 0u) && g[200] == 0xff);
    std::memcpy(g, e, 128); g[127] ^= 1; CHECK(!n48fb::one_block_clear(g, 0u));

    // ---- 3. the glue
    if (argc > 1) {
        const std::string src = argv[1], nb = slurp(src + "/Navi48BringupNativeBoot.inc"), nub = slurp(src + "/Navi48DisplayNub.cpp");
        CHECK(count(nb, "n48role::hdmi_stage_allowed(foreign, foreignSecond,") == 1u);
        CHECK(count(nb, "hdmiPlug && (!foreign || foreignHdmi);") == 1u && count(nb, "hdmiPlug && !foreign;") == 0u);
        // 0.1.180 (issue #27): the main rate list runs beside the HDMI stage too, with the pipe-2 monitor in the model; NVRAM navi48-nohdmimainrates=1 = off
        CHECK(count(nb, "!(foreign && hdmi) && pci") == 0u && count(nb, "&& !hdmiMainOff && pci)") == 1u);
        CHECK(count(nb, "const bool hdmiMainOff = dedicatedD || (foreign && hdmi && nb_nvram_u32(\"navi48-nohdmimainrates\") == 1u);") == 1u);
        CHECK(count(nb, "n48dcn::mainRatesSetPipe2Hdmi(foreign && hdmi);") == 1u);
        CHECK(count(nub, "n48fb::one_block_clear(edid, es)") == 1u);
        CHECK(nub.find("n48fb::one_block_clear(edid, es)") > nub.find("es = n48dcn::fbEdid(edidLine, edid);") &&
              nub.find("n48fb::one_block_clear(edid, es)") < nub.find("d.block1Sum = n48disp_edid_sum_ok(edid + 128)"));      // cleared after the read, before the checks
    } else { std::printf("FAIL no source directory argument\n"); ++bad; }
    std::printf("%s: %d checks, %d failed\n", bad ? "FAILED" : "foreign_hdmi_test: all passed", checks, bad);
    return bad ? 1 : 0;
}
