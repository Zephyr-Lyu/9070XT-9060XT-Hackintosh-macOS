// Host unit test verifying VRR math (vrrmodes.hpp) for P275MV MAX (48..170 Hz, 4000x2205 @ 1499.4 MHz).
#include <cstdio>
#include <cstdint>
#include <cstring>
#include "../../../framebuffer/rdna4fb/src/vrrmodes.hpp"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

int main() {
    uint8_t base[128]{};
    static const uint8_t hdr[8] = { 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00 };
    std::memcpy(base, hdr, 8);
    base[20] = 0xb5; // digital 10 bpc DisplayPort (0x85 mask)
    base[24] = 0x3b; // continuous frequency (bit 0 = 1)
    base[72 + 3] = 0xfd;
    base[72 + 5] = 48u;
    base[72 + 6] = 170u;

    rdna4vrr::Range r{};
    CHECK(rdna4vrr::edid_range(base, sizeof(base), &r));
    CHECK(r.minHz == 48u && r.maxHz == 170u);

    // CoreDisplay rule: only modes within +/- 1 Hz of range top (170 Hz) get a Variable copy.
    CHECK(rdna4vrr::copy_rate(170u, r));
    CHECK(rdna4vrr::copy_rate(169u, r));
    CHECK(!rdna4vrr::copy_rate(165u, r));
    CHECK(!rdna4vrr::copy_rate(160u, r));
    CHECK(!rdna4vrr::copy_rate(120u, r));
    CHECK(!rdna4vrr::copy_rate(60u, r));

    // Exact blanking extension at 4K@170 (1,499,400,000 Hz, 4000x2205) down to 48 Hz:
    // lines = floor(1499400000 / (4000 * 48)) = 7809 -> extension = 7809 - 2205 = 5604; V_TOTAL_MAX = 7809 - 1 = 7808 (0x1E80).
    const uint32_t ext = rdna4vrr::extension(1499400000ull, 4000u, 2205u, 48u);
    CHECK(ext == 5604u);
    CHECK(2205u + ext - 1u == 7808u);

    // Non-continuous frequency base block must be rejected.
    base[24] = 0x3a;
    CHECK(!rdna4vrr::edid_range(base, sizeof(base), &r));

    std::printf("vrr_p275mv_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
