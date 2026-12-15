// Host unit tests for generic 4K DP 1.4 + FEC + DSC 1.2 policy (navi48_dp4k_pure.h)
// and RDNA4FB boot promote helper (dp4k_promote.hpp). Uses synthetic, serial-scrubbed
// EDID and DPCD fixtures only.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include "dcn/navi48_dp4k_pure.h"
#include "dcn/navi48_dp2_engine_rows_pure.h"
#include "amd/n48_portswap_pure.h"
#include "../../../framebuffer/rdna4fb/src/dp4k_promote.hpp"
#include <fstream>
#include <sstream>
#include <string>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

static void *t_alloc(unsigned long n) { return std::calloc(1, n); }
static void t_free(void *p, unsigned long) { std::free(p); }

static void fix_checksum(uint8_t blk[128]) {
    uint8_t sum = 0;
    for (int i = 0; i < 127; ++i) sum = uint8_t(sum + blk[i]);
    blk[127] = uint8_t(0u - sum);
}

static void encode_dtd(uint8_t *d, uint32_t pclkKhz, uint16_t ha, uint16_t hb, uint16_t hfp, uint16_t hsw,
                       uint16_t va, uint16_t vb, uint16_t vfp, uint16_t vsw, bool hpos, bool vpos) {
    std::memset(d, 0, 18);
    const uint16_t p10 = uint16_t(pclkKhz / 10u);
    d[0] = uint8_t(p10 & 0xffu); d[1] = uint8_t(p10 >> 8);
    d[2] = uint8_t(ha & 0xffu);  d[3] = uint8_t(hb & 0xffu);
    d[4] = uint8_t(((ha >> 8) << 4) | ((hb >> 8) & 0x0fu));
    d[5] = uint8_t(va & 0xffu);  d[6] = uint8_t(vb & 0xffu);
    d[7] = uint8_t(((va >> 8) << 4) | ((vb >> 8) & 0x0fu));
    d[8] = uint8_t(hfp & 0xffu); d[9] = uint8_t(hsw & 0xffu);
    d[10] = uint8_t(((vfp & 0x0fu) << 4) | (vsw & 0x0fu));
    d[11] = uint8_t((((hfp >> 8) & 3u) << 6) | (((hsw >> 8) & 3u) << 4) | (((vfp >> 4) & 3u) << 2) | ((vsw >> 4) & 3u));
    d[17] = uint8_t(0x18u | (vpos ? 0x04u : 0u) | (hpos ? 0x02u : 0u));
}

static void encode_did_type1(uint8_t *d, uint32_t pclkKhz, uint16_t ha, uint16_t hb, uint16_t hfp, uint16_t hsw, bool hpos,
                             uint16_t va, uint16_t vb, uint16_t vfp, uint16_t vsw, bool vpos) {
    std::memset(d, 0, 20);
    const uint32_t p = (pclkKhz / 10u) - 1u;
    d[0] = uint8_t(p & 0xffu); d[1] = uint8_t((p >> 8) & 0xffu); d[2] = uint8_t((p >> 16) & 0xffu);
    d[3] = 0x00u;
    auto put16 = [](uint8_t *p, uint16_t v) { p[0] = uint8_t(v & 0xffu); p[1] = uint8_t(v >> 8); };
    put16(d + 4, uint16_t(ha - 1u));
    put16(d + 6, uint16_t(hb - 1u));
    put16(d + 8, uint16_t((hfp - 1u) | (hpos ? 0x8000u : 0u)));
    put16(d + 10, uint16_t(hsw - 1u));
    put16(d + 12, uint16_t(va - 1u));
    put16(d + 14, uint16_t(vb - 1u));
    put16(d + 16, uint16_t((vfp - 1u) | (vpos ? 0x8000u : 0u)));
    put16(d + 18, uint16_t(vsw - 1u));
}

// Synthetic 384-byte EDID matching P275MV MAX timing/capability structure (serial = 0).
static void build_synthetic_p275mv_edid(uint8_t edid[384]) {
    std::memset(edid, 0, 384);
    // Block 0: EDID 1.4 Base Block
    static const uint8_t hdr[8] = { 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00 };
    std::memcpy(edid, hdr, 8);
    edid[8] = 0x31; edid[9] = 0x03;   // LHC
    edid[10] = 0xe2; edid[11] = 0x90; // 0x90E2
    // Serial bytes 12..15 = 0 (scrubbed)
    edid[16] = 21; edid[17] = 35;     // Week 21, 2025
    edid[18] = 1; edid[19] = 4;       // EDID 1.4
    edid[20] = 0xb5;                  // Digital 10 bpc DisplayPort
    edid[21] = 60; edid[22] = 34;     // 60x34 cm
    edid[23] = 120;                   // Gamma 2.20
    edid[24] = 0x3b;                  // Continuous frequency (bit 0)
    // DTD 0: 3840x2160@60 (594 MHz, 4400x2250, H+, V-)
    encode_dtd(edid + 54, 594000u, 3840, 560, 176, 88, 2160, 90, 6, 10, true, false);
    // Range limits descriptor (0xFD): 48..170 Hz
    edid[72 + 3] = 0xfd; edid[72 + 5] = 48; edid[72 + 6] = 170; edid[72 + 7] = 255; edid[72 + 8] = 255; edid[72 + 9] = 152; edid[72 + 10] = 0x01;
    // Monitor name descriptor (0xFC): "SYNTH 4K170"
    edid[90 + 3] = 0xfc; std::memcpy(edid + 90 + 5, "SYNTH 4K170\n ", 13);
    edid[126] = 2; // 2 extension blocks
    fix_checksum(edid);

    // Block 1: CTA-861 Rev 3 with VIC 97 (4K60) & VIC 118 (4K120) + 2560x1440@120 DTD
    uint8_t *b1 = edid + 128;
    b1[0] = 0x02; b1[1] = 0x03; b1[2] = 8; b1[3] = 0x01;
    b1[4] = 0x43; // Video Data Block, len 3
    b1[5] = 16; b1[6] = 97; b1[7] = 118;
    encode_dtd(b1 + 8, 486340u, 2560, 160, 48, 32, 1440, 50, 3, 5, true, false);
    fix_checksum(b1);

    // Block 2: DisplayID 1.2 (tag 0x70) with 144, 160, 165, 170 Hz Type I detailed timings
    uint8_t *b2 = edid + 256;
    b2[0] = 0x70;
    b2[1] = 0x12; // version 1.2
    b2[2] = 83;   // section payload bytes: 3 (DB header) + 4 * 20
    b2[3] = 0x03; // primary use
    b2[4] = 0x00; // ext count
    b2[5] = 0x03; // Type I Detailed Timing DB tag
    b2[6] = 0x01; // rev
    b2[7] = 80;   // 4 * 20 bytes
    encode_did_type1(b2 + 8,  1275830u, 3840, 160, 48, 32, true, 2160, 55, 3, 5, false); // 144 Hz
    encode_did_type1(b2 + 28, 1411200u, 3840, 160, 48, 32, true, 2160, 45, 3, 5, false); // 160 Hz
    encode_did_type1(b2 + 48, 1455300u, 3840, 160, 48, 32, true, 2160, 45, 3, 5, false); // 165 Hz
    encode_did_type1(b2 + 68, 1499400u, 3840, 160, 48, 32, true, 2160, 45, 3, 5, false); // 170 Hz
    // DisplayID section checksum at b2[1 + 4 + b2[2]] = b2[88]
    uint8_t dsum = 0;
    for (int i = 1; i < 88; ++i) dsum = uint8_t(dsum + b2[i]);
    b2[88] = uint8_t(0u - dsum);
    fix_checksum(b2);
}

int main() {
    // 1. Boot switch gating: default OFF, safe boot OFF, 1/2 valid, out-of-range OFF.
    CHECK(n48dp4k::level(false, 0, false) == 0u);
    CHECK(n48dp4k::level(true, 0, false) == 0u);
    CHECK(n48dp4k::level(true, 1, false) == 1u);
    CHECK(n48dp4k::level(true, 2, false) == 2u);
    CHECK(n48dp4k::level(true, 3, false) == 0u);
    CHECK(n48dp4k::level(true, 1, true) == 0u);
    CHECK(n48dp4k::level(true, 2, true) == 0u);

    // 2. DPCD sink qualification on P275MV MAX caps (4 ms EQ wait, DSC 1.2 8-slice, FEC).
    const uint8_t base[16] = { 0x12, 0x14, 0xc4, 0x81, 0x01, 0x00, 0x01, 0xc0, 0x02, 0x02, 0x06, 0x00, 0x00, 0x00, 0x81, 0x00 };
    const uint8_t ext[16]  = { 0x14, 0x1e, 0xc4, 0x81, 0x01, 0x00, 0x01, 0xc0, 0x02, 0x02, 0x06, 0x00, 0x00, 0x00, 0x81, 0x00 };
    const uint8_t dsc[16]  = { 0x01, 0x21, 0x03, 0x7f, 0x3b, 0x07, 0x01, 0x00, 0x00, 0x1f, 0x0e, 0x11, 0x08, 0x00, 0x00, 0x04 };
    const uint8_t fec[1]   = { 0xbf };
    const uint8_t lttpr0[4]= { 0, 0, 0, 0 };
    n48dplt::Waits w{};
    CHECK(n48dp4k::qualify_sink(base, ext, dsc, fec, 0x00, 0x01, lttpr0, 1499400u, w) == n48dp4k::RxCheck::Ok);
    CHECK(w.cr_us == 100u && w.eq_us == 4000u);

    // Negative DPCD checks: no FEC, no DSC, no 8-slice, MST enabled, D3 power, LTTPR present, over-BW pixclk.
    const uint8_t noFec[1] = { 0x00 };
    CHECK(n48dp4k::qualify_sink(base, ext, dsc, noFec, 0x00, 0x01, lttpr0, 1411200u, w) == n48dp4k::RxCheck::DscCaps);
    uint8_t dscNo8[16]; std::memcpy(dscNo8, dsc, 16); dscNo8[4] &= uint8_t(~0x20u);
    CHECK(n48dp4k::qualify_sink(base, ext, dscNo8, fec, 0x00, 0x01, lttpr0, 1411200u, w) == n48dp4k::RxCheck::DscCaps);
    uint8_t dscLowBpp[16]; std::memcpy(dscLowBpp, dsc, 16); dscLowBpp[7] = 192u; dscLowBpp[8] = 0u; // 12 bpp < 16 bpp
    CHECK(n48dp4k::qualify_sink(base, ext, dscLowBpp, fec, 0x00, 0x01, lttpr0, 1411200u, w) == n48dp4k::RxCheck::DscCaps);
    CHECK(n48dp4k::qualify_sink(base, ext, dsc, fec, 0x01, 0x01, lttpr0, 1411200u, w) == n48dp4k::RxCheck::MstUnsupported);
    CHECK(n48dp4k::qualify_sink(base, ext, dsc, fec, 0x00, 0x02, lttpr0, 1411200u, w) == n48dp4k::RxCheck::PowerState);
    const uint8_t lttpr1[4] = { 0x14, 0x1e, 0x80, 0x04 };
    CHECK(n48dp4k::qualify_sink(base, ext, dsc, fec, 0x00, 0x01, lttpr1, 1411200u, w) == n48dp4k::RxCheck::LttprPresent);
    CHECK(n48dp4k::qualify_sink(base, ext, dsc, fec, 0x00, 0x01, lttpr0, 1600000u, w) == n48dp4k::RxCheck::DscCaps);

    // 3. RDNA4FB pure helpers: boot_connector_lit & dpcd_4k_dsc_ok.
    CHECK(rdna4dp4k::boot_connector_lit(2u, 1u, 0x12u));
    CHECK(!rdna4dp4k::boot_connector_lit(2u, 0u, 0x12u));
    CHECK(!rdna4dp4k::boot_connector_lit(2u, 1u, 0x10u));
    CHECK(!rdna4dp4k::boot_connector_lit(3u, 1u, 0x12u));
    CHECK(rdna4dp4k::dpcd_4k_dsc_ok(base, ext, true, dsc, fec));
    CHECK(!rdna4dp4k::dpcd_4k_dsc_ok(base, nullptr, false, dsc, fec));
    CHECK(!rdna4dp4k::dpcd_4k_dsc_ok(base, ext, true, dscNo8, fec));
    CHECK(!rdna4dp4k::dpcd_4k_dsc_ok(base, ext, true, dsc, noFec));

    // 4. Synthetic P275MV MAX EDID harvest with real AMD DML 2.1: Tier 1 vs Tier 2.
    uint8_t edid[384]{};
    build_synthetic_p275mv_edid(edid);
    Edid::DetailedTiming base60{};
    CHECK(n48dp4k::find_4k60_base(edid, sizeof(edid), base60));
    CHECK(base60.hActive == 3840u && base60.vActive == 2160u && base60.pixelClockKHz == 594000u &&
          base60.hTotal() == 4400u && base60.vTotal() == 2250u);

    auto evalDml = [](const Edid::DetailedTiming &t, uint32_t &minDisp, uint32_t &minDpp) -> bool {
        n48dml_stream s{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth,
                         t.pixelClockKHz, 1u, 1u, 1u, 10u, 3u };
        n48dml_clocks c{ 0u, {0u, 0u}, {448u, 0u} };
        n48dml_mem mem{ t_alloc, t_free };
        n48dml_out o{};
        if (n48dml_run(&s, 1u, &c, &mem, &o) != N48DML_OK || !o.supported || !o.programmed) return false;
        minDisp = o.dispclk_khz; minDpp = o.stream[0].dppclk_khz;
        return true;
    };

    // Tier 1: strictly 60 / 120 / 144 / 160 Hz (all <= 720 MHz & pixclk < 1440 MHz); excludes 165 & 170 Hz.
    n48dp4k::ModeTable t1{};
    CHECK(n48dp4k::collect_4k_modes(edid, sizeof(edid), base60, 1u, evalDml, t1));
    CHECK(t1.count == 4u);
    CHECK(t1.rows[0].hz == 60u && t1.rows[1].hz == 120u && t1.rows[2].hz == 144u && t1.rows[3].hz == 160u);
    CHECK(t1.rows[1].floorMhz == 720u && t1.rows[2].floorMhz == 720u && t1.rows[3].floorMhz == 720u);

    // Tier 2: 60 / 120 / 144 / 160 / 165 (750 MHz) / 170 (782 MHz).
    n48dp4k::ModeTable t2{};
    CHECK(n48dp4k::collect_4k_modes(edid, sizeof(edid), base60, 2u, evalDml, t2));
    CHECK(t2.count == 6u);
    CHECK(t2.rows[0].hz == 60u && t2.rows[1].hz == 120u && t2.rows[2].hz == 144u &&
          t2.rows[3].hz == 160u && t2.rows[4].hz == 165u && t2.rows[5].hz == 170u);
    CHECK(t2.rows[4].floorMhz == 750u && t2.rows[5].floorMhz == 782u);

    // Tier 0: refuses cleanly.
    n48dp4k::ModeTable t0{};
    CHECK(!n48dp4k::collect_4k_modes(edid, sizeof(edid), base60, 0u, evalDml, t0));

    // 5. Generic multi-rate Reconciler (170 -> 144 goes through 60; failure rc=3 ends boot).
    {
        n48dp4k::Reconciler rec;
        const uint64_t t0ns = 1000000000ull, settled = t0ns + n48mainrates::SettleNs;
        CHECK(rec.decide(6u, 1u, t0ns, n48dp4k::LinkState::LiveHigh, 6u, settled) == n48dp4k::Act::None);
        // Switching from live 170 (id 6) to 144 (id 3) must Return60 first.
        CHECK(rec.decide(3u, 2u, t0ns, n48dp4k::LinkState::LiveHigh, 6u, t0ns + 1000ull) == n48dp4k::Act::None); // not settled
        CHECK(rec.decide(3u, 2u, t0ns, n48dp4k::LinkState::LiveHigh, 6u, settled) == n48dp4k::Act::Return60);
        rec.result(n48dp4k::Act::Return60, 0u, settled);
        // Once Returned60, RoundHigh starts for id 3.
        CHECK(rec.decide(3u, 2u, t0ns, n48dp4k::LinkState::Returned60, 1u, settled) == n48dp4k::Act::RoundHigh);
        // Transient not-ready refusals up to giveUp are cleared on S3 wake by resetWake().
        for (uint32_t k = 0; k < 30u; ++k) rec.result(n48dp4k::Act::RoundHigh, 4u, settled + k * 1000ull);
        CHECK(rec.dropped() && !rec.ended());
        CHECK(rec.decide(3u, 2u, t0ns, n48dp4k::LinkState::Returned60, 1u, settled + 10000000000ull) == n48dp4k::Act::None);
        rec.resetWake();
        CHECK(!rec.dropped() && rec.refusals() == 0u);
        CHECK(rec.decide(3u, 2u, t0ns, n48dp4k::LinkState::Returned60, 1u, settled) == n48dp4k::Act::RoundHigh);
        // Hard fault (rc=3) latches dead and resetWake() must NOT clear it.
        rec.result(n48dp4k::Act::RoundHigh, 3u, settled);
        CHECK(rec.ended());
        rec.resetWake();
        CHECK(rec.ended());
        CHECK(rec.decide(6u, 3u, settled, n48dp4k::LinkState::Returned60, 1u, settled + n48mainrates::SettleNs) == n48dp4k::Act::None);
    }

    // 6. Pin RDNA4FB DP connector register offsets directly against Navi48Bringup's n48port table,
    //    and test VRAM-base / consoleResized promote gates (real-silicon regression checks).
    {
        for (uint32_t i = 0; i < 3u; ++i) {
            CHECK(rdna4dp4k::kBeEnCntl[i] == n48port::kDigBeEn0 + n48port::kEncStride * i);
            CHECK(rdna4dp4k::kHpdStatus[i] == n48port::kHpdStatus0 + 8u * i);
        }
        CHECK(rdna4dp4k::kBeEnCntl[0] == 0x20bdu && rdna4dp4k::kBeEnCntl[1] == 0x21e1u && rdna4dp4k::kBeEnCntl[2] == 0x2305u);
        CHECK(rdna4dp4k::kHpdStatus[0] == 0x175au && rdna4dp4k::kHpdStatus[1] == 0x1762u && rdna4dp4k::kHpdStatus[2] == 0x176au);

        // boot_connector_lit on all 3 DP instances + refusal cases
        CHECK(rdna4dp4k::boot_connector_lit(2u, 0x00000001u, 0x00000112u));
        CHECK(!rdna4dp4k::boot_connector_lit(2u, 0x00000000u, 0x00000112u));
        CHECK(!rdna4dp4k::boot_connector_lit(2u, 0x00000001u, 0x00000000u));
        CHECK(!rdna4dp4k::boot_connector_lit(2u, 0xffffffffu, 0x00000112u));
        CHECK(!rdna4dp4k::boot_connector_lit(3u, 0x00000001u, 0x00000112u));

        // RDNA4FB vram_base_safe (4K console 0x01FA4000 + 64 KiB cursor 0x10000 = 0x01FB4000, BAR0 >= 512 MiB)
        const uint64_t bar16G = 16ull << 30, bar256M = 256ull << 20;
        CHECK(!rdna4dp4k::vram_base_safe(0ull, bar256M, false, 0ull));            // 256 MiB BAR0 refused
        CHECK(rdna4dp4k::vram_base_safe(0ull, bar16G, false, 0ull));              // RDNA4FB started first
        CHECK(!rdna4dp4k::vram_base_safe(0ull, bar16G, true, 0x00F00000ull));     // old 15 MiB base refused (would corrupt PSP/GART)
        CHECK(!rdna4dp4k::vram_base_safe(0ull, bar16G, true, 0x01FB3FFFull));     // 1 byte shy of cursor end refused
        CHECK(rdna4dp4k::vram_base_safe(0ull, bar16G, true, 0x01FB4000ull));      // exact boundary accepted
        CHECK(rdna4dp4k::vram_base_safe(0ull, bar16G, true, 0x02000000ull));      // 32 MiB reserved base accepted

        // Navi48Bringup effective_console_len (reserves 4K footprint when dp4k>=1 on Navi 48 with BAR0>=512 MiB)
        const uint64_t gop1440 = 2560ull * 1440ull * 4ull; // 0x00E10000
        CHECK(n48dp4k::effective_console_len(0ull, gop1440, 1u, true, bar16G) == n48dp4k::kConsole4kBytes);
        CHECK(n48dp4k::effective_console_len(0ull, gop1440, 2u, true, bar16G) == n48dp4k::kConsole4kBytes);
        CHECK(n48dp4k::effective_console_len(0ull, gop1440, 0u, true, bar16G) == gop1440);  // dp4k off
        CHECK(n48dp4k::effective_console_len(0ull, gop1440, 1u, false, bar16G) == gop1440); // Navi 44
        CHECK(n48dp4k::effective_console_len(0ull, gop1440, 1u, true, bar256M) == gop1440); // BAR0 < 512 MiB
        CHECK(n48dp4k::effective_console_len(~0ull, gop1440, 1u, true, bar16G) == gop1440); // console outside BAR0

        // Navi48Bringup promote_gate_ok: requires BOTH RDNA4,ConsoleResized AND vramBase >= bootFbOff + 4K + 64 KiB
        CHECK(!n48dp4k::promote_gate_ok(false, 0ull, 0x02000000ull)); // RDNA4FB did not resize -> skip promote (no 3x wrap!)
        CHECK(!n48dp4k::promote_gate_ok(true,  0ull, 0x00F00000ull)); // vramBase inside 4K console -> skip promote (no VRAM stripes!)
        CHECK(!n48dp4k::promote_gate_ok(true,  0ull, 0x01FB3FFFull)); // vramBase inside 64 KiB cursor -> skip promote
        CHECK(!n48dp4k::promote_gate_ok(true,  ~0ull, 0x02000000ull));
        CHECK(n48dp4k::promote_gate_ok(true,   0ull, 0x01FB4000ull)); // exact safe boundary
        CHECK(n48dp4k::promote_gate_ok(true,   0ull, 0x02000000ull)); // 32 MiB reserved base
    }

    // 7. Single-display dp4k 170 Hz hotplug recovery (monitor power-off/on -> Out -> Retrain -> op 7 -> op 6 -> 170 Hz;
    //    bounded 30-retry 60 Hz fallback; watch_mode isolation; source pins).
    {
        // high_rate_live: dp4k uses LinkState::LiveHigh (1) even when legacy dpWantLink() returned Lost for 170 Hz!
        const uint32_t kLiveHigh = static_cast<uint32_t>(n48dp4k::LinkState::LiveHigh);
        const uint32_t kBoot60   = static_cast<uint32_t>(n48dp4k::LinkState::Boot60);
        const uint32_t kRet60    = static_cast<uint32_t>(n48dp4k::LinkState::Returned60);
        const uint32_t kBusy     = static_cast<uint32_t>(n48dp4k::LinkState::Busy);
        const uint32_t kLost     = static_cast<uint32_t>(n48dp4k::LinkState::Lost);
        CHECK(n48dpwant::link_of(2u, 6u, 0u, true, 170u) == n48dpwant::Link::Lost); // legacy link_of misses 170 Hz
        CHECK(n48e2r::high_rate_live(true, kLiveHigh, n48dpwant::Link::Lost));      // dp4k catches 170 Hz!
        CHECK(!n48e2r::high_rate_live(true, kBoot60, n48dpwant::Link::Live160));
        CHECK(!n48e2r::high_rate_live(true, kRet60, n48dpwant::Link::Live160));
        CHECK(!n48e2r::high_rate_live(true, kBusy, n48dpwant::Link::Live160));
        CHECK(!n48e2r::high_rate_live(true, kLost, n48dpwant::Link::Live160));
        CHECK(n48e2r::high_rate_live(false, kLost, n48dpwant::Link::Live160));
        CHECK(n48e2r::high_rate_live(false, kLost, n48dpwant::Link::Live144));
        CHECK(n48e2r::high_rate_live(false, kLost, n48dpwant::Link::Live120));
        CHECK(!n48e2r::high_rate_live(false, kLiveHigh, n48dpwant::Link::Boot60));
        CHECK(!n48e2r::high_rate_live(false, kLiveHigh, n48dpwant::Link::Lost));

        // watch_mode routing: single-display (secondUp=false) runs MainOnly; S3 pause pauses; !devReady is Off.
        CHECK(n48e2r::watch_mode(false, false, false) == n48e2r::WatchMode::Off);
        CHECK(n48e2r::watch_mode(false, false, true)  == n48e2r::WatchMode::Off);
        CHECK(n48e2r::watch_mode(true,  true,  false) == n48e2r::WatchMode::Paused);
        CHECK(n48e2r::watch_mode(true,  true,  true)  == n48e2r::WatchMode::Paused);
        CHECK(n48e2r::watch_mode(true,  false, false) == n48e2r::WatchMode::MainOnly);
        CHECK(n48e2r::watch_mode(true,  false, true)  == n48e2r::WatchMode::Full);

        // Full P275MV MAX 4K 170 Hz power-cycle sequence:
        // HPD drops 2 ticks (1 s) -> Out; HPD rises 4 ticks (2 s) -> Retrain -> Return60 (op 7) -> RoundHigh (op 6) -> 170 Hz.
        n48e2r::ReplugState rs{};
        n48dp4k::Reconciler rec;
        const uint64_t t0 = 1000000000ull, settled = t0 + n48mainrates::SettleNs;
        const bool live170 = n48e2r::high_rate_live(true, kLiveHigh, n48dpwant::link_of(2u, 6u, 0u, true, 170u));
        CHECK(live170);
        CHECK(n48e2r::replug_tick(rs, live170, true) == n48e2r::Replug::None);
        CHECK(n48e2r::replug_tick(rs, live170, false) == n48e2r::Replug::None);
        CHECK(n48e2r::replug_tick(rs, live170, false) == n48e2r::Replug::Out);
        CHECK(rs.out);
        CHECK(n48e2r::replug_tick(rs, live170, true) == n48e2r::Replug::None);
        CHECK(n48e2r::replug_tick(rs, live170, true) == n48e2r::Replug::None);
        CHECK(n48e2r::replug_tick(rs, live170, true) == n48e2r::Replug::None);
        CHECK(n48e2r::replug_tick(rs, live170, true) == n48e2r::Replug::Retrain);
        CHECK(!rs.out);

        // Reconciler handles retrain() -> Return60 (retraining()==true) -> Returned60 -> RoundHigh -> LiveHigh 170 Hz.
        CHECK(rec.decide(4u, 1u, t0, n48dp4k::LinkState::LiveHigh, 4u, settled) == n48dp4k::Act::None);
        rec.retrain();
        CHECK(rec.retraining());
        CHECK(rec.decide(4u, 1u, t0, n48dp4k::LinkState::LiveHigh, 4u, settled) == n48dp4k::Act::Return60);
        rec.result(n48dp4k::Act::Return60, 0u, settled);
        CHECK(rec.decide(4u, 1u, t0, n48dp4k::LinkState::Returned60, 1u, settled) == n48dp4k::Act::RoundHigh);
        CHECK(!rec.retraining());
        rec.result(n48dp4k::Act::RoundHigh, 0u, settled);
        CHECK(rec.decide(4u, 1u, t0, n48dp4k::LinkState::LiveHigh, 4u, settled) == n48dp4k::Act::None);

        // Bounded retry + safe 60 Hz fallback if op 6 keeps refusing after retrain:
        rec.retrain();
        CHECK(rec.decide(4u, 1u, t0, n48dp4k::LinkState::LiveHigh, 4u, settled) == n48dp4k::Act::Return60);
        rec.result(n48dp4k::Act::Return60, 0u, settled);
        uint64_t now = settled;
        for (uint32_t k = 0; k < 30u; ++k) {
            CHECK(rec.decide(4u, 1u, t0, n48dp4k::LinkState::Returned60, 1u, now) == n48dp4k::Act::RoundHigh);
            rec.result(n48dp4k::Act::RoundHigh, 2u, now);
            now += n48mainrates::RetryNs;
        }
        CHECK(rec.dropped() && !rec.ended());
        CHECK(rec.decide(4u, 1u, t0, n48dp4k::LinkState::Returned60, 1u, now + n48mainrates::RetryNs) == n48dp4k::Act::None);

        // Source pins for wiring in navi48_dp_want_runtime.inc and navi48_dp2_hotplug.inc.
        auto slurp = [](const char *p) {
            std::ifstream in(p);
            std::ostringstream ss;
            if (in) ss << in.rdbuf();
            return ss.str();
        };
        const std::string wantSrc = slurp("src/dcn/navi48_dp_want_runtime.inc");
        const std::string hpSrc   = slurp("src/dcn/navi48_dp2_hotplug.inc");
        CHECK(!wantSrc.empty() && !hpSrc.empty());
        CHECK(wantSrc.find("dp2HotplugStart();") != std::string::npos);
        CHECK(wantSrc.find("coldSinkWake(wnote,sizeof wnote)") != std::string::npos);
        CHECK(wantSrc.find("dpWantNoSinkWaiting()") != std::string::npos);
        CHECK(hpSrc.find("n48e2r::watch_mode(") != std::string::npos);
        CHECK(hpSrc.find("n48e2r::WatchMode::MainOnly") != std::string::npos);
        CHECK(hpSrc.find("n48e2r::high_rate_live(dp4kActive()") != std::string::npos);
        CHECK(hpSrc.find("dpWantNoSinkWaiting()") != std::string::npos);
    }

    std::printf("dp4k_pure_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
