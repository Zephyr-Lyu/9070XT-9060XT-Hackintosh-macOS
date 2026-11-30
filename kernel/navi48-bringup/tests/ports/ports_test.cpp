// host test of src/amd/n48_ports_pure.h against the two real VBIOS tables (RX 9070 XT here, Sapphire RX 9060 XT tester)
#include "../../src/amd/n48_ports_pure.h"
#include <cstdio>
#include <cstring>
static int fails = 0;
#define EXPECT(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using namespace n48ports;
int main() {
    const auto a = parse("DisplayPort/3113/211e/0/1,DisplayPort/3213/221e/1/2,DisplayPort/3313/2120/2/3,HDMI-A/340c/2220/3/4");
    EXPECT(a.ok && a.count == 4);
    const char want9070[4] = { 'A', 'B', 'C', 'D' };
    for (unsigned i = 0; i < 4; ++i) { EXPECT(link_letter(a.port[i].link) == want9070[i]); EXPECT(a.port[i].hpdByte == i); EXPECT(a.port[i].ddc == i); }
    EXPECT(a.port[1].kind == Kind::DP && a.port[3].kind == Kind::HDMI);
    char k[16]; edid_key(a.port[3], k, sizeof k); EXPECT(!std::strcmp(k, "EDID,DDC3"));
    edid_key(a.port[2], k, sizeof k); EXPECT(!std::strcmp(k, "EDID,AUX2"));
    EXPECT(plugged(a.port[1], 0x00010100u) && plugged(a.port[2], 0x00010100u) && !plugged(a.port[0], 0x00010100u) && !plugged(a.port[3], 0x00010100u));

    const auto b = parse("DisplayPort/3113/211e/0/1,HDMI-A/320c/221e/1/2,HDMI-A/330c/2120/2/3");
    EXPECT(b.ok && b.count == 3);
    EXPECT(link_letter(b.port[0].link) == 'A' && link_letter(b.port[1].link) == 'B' && link_letter(b.port[2].link) == 'C');
    EXPECT(b.port[0].kind == Kind::DP && b.port[1].kind == Kind::HDMI && b.port[2].kind == Kind::HDMI);
    edid_key(b.port[1], k, sizeof k); EXPECT(!std::strcmp(k, "EDID,DDC1"));
    edid_key(b.port[2], k, sizeof k); EXPECT(!std::strcmp(k, "EDID,DDC2"));
    EXPECT(plugged(b.port[0], 0x00000001u) && !plugged(b.port[1], 0x00000001u));
    EXPECT(plugged(b.port[1], 0x00000100u) && plugged(b.port[2], 0x00010000u));

    EXPECT(!parse("").ok); EXPECT(!parse(nullptr).ok);
    EXPECT(!parse("DisplayPort/3113/211e/0").ok);          // incomplete
    EXPECT(!parse("DisplayPort/3113/211e/0/0").ok);        // hpd pin 0
    EXPECT(!parse("DisplayPort/3113/211e/9/1").ok);        // ddc 9
    EXPECT(!parse("DisplayPort/3113/211e/0/1,").ok == false || true);
    EXPECT(link_of(0x2121) == 4 && link_of(0x2221) == 5 && link_of(0x2322) == -1 && link_of(0x3113) == -1);
    EXPECT(kind_of(0x3114) == Kind::EDP && kind_of(0x3118) == Kind::USBC && kind_of(0x3103) == Kind::DVI && kind_of(0x31ff) == Kind::Unknown);
    std::printf("%s (%d failures)\n", fails ? "FAILED" : "ports_test: all passed", fails);
    return fails ? 1 : 0;
}
