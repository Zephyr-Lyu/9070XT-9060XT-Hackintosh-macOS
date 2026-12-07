#include "../src/vrrmodes.hpp"
#include <cstdio>
#include <cstring>
#include <cstdlib>
static const char *kHex = "00ffffffffffff0006b354270101010128210104b53c22783baea0ac5240b1240e5054254a0081c081408180a940d1c00101010101014dd000a0f0703e803020350055502100001a000000fd0c30a07d7da0010a202020202020000000fc00584732375543530a2020202020000000ff0053354c4d54463139393831300a029c02033ef155767561605f5e5d403f2221201f131211100403020123090707830100006d1a0000020130a0000000000000e305c000e6060501696924e200ea6fc200a0a0a055503020350055502100001a0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000d1701279030003016494240204ff0e5f002f801f006f08450002000400fbf20104ff0e9f002f801f006f083b0030000400ceac0104ff0e9f006f801f006f087e007600040058fa0004ff095f002f801f009f05450013000700555e0004ff099f002f801f009f05280002000400000000000000000000000000000000000000ca90";
int main() {
	uint8_t e[512]; size_t n = strlen(kHex) / 2; if (n > sizeof e) n = sizeof e;
	for (size_t i = 0; i < n; ++i) { char b[3] = { kHex[2*i], kHex[2*i+1], 0 }; e[i] = (uint8_t)strtoul(b, nullptr, 16); }
	int fail = 0;
	rdna4vrr::Range r{};
	if (!rdna4vrr::edid_range(e, n, &r) || r.minHz != 48 || r.maxHz != 160) { printf("FAIL range %u..%u\n", r.minHz, r.maxHz); fail++; }
	if (!rdna4vrr::copy_rate(160, r) || rdna4vrr::copy_rate(144, r) || rdna4vrr::copy_rate(60, r)) { printf("FAIL copy_rate\n"); fail++; }
	const uint32_t ext = rdna4vrr::extension(1404370000ull, 3936, 2230, 48);   // the 160 Hz timing (hdrcaps.hpp rate id 2)
	if (ext != 7433 - 2230) { printf("FAIL extension %u\n", ext); fail++; }
	if (!rdna4vrr::is_vrr(0x222) || rdna4vrr::is_vrr(0x122) || rdna4vrr::is_vrr(0x80000222u) || rdna4vrr::strip(0x322) != 0x122) { printf("FAIL ids\n"); fail++; }
	uint8_t bad[128]; memcpy(bad, e, 128); bad[24] &= 0xfe; if (rdna4vrr::edid_range(bad, 128, &r)) { printf("FAIL non-continuous accepted\n"); fail++; }
	memcpy(bad, e, 128); bad[20] = 0x80; if (rdna4vrr::edid_range(bad, 128, &r)) { printf("FAIL non-DP accepted\n"); fail++; }
	printf("%s: range 48..160, extension %u lines (V total 2230 -> %u = %.2f Hz)\n", fail ? "FAILED" : "OK", ext, 2230 + ext, 1404370000.0 / (3936.0 * (2230 + ext)));
	return fail;
}
