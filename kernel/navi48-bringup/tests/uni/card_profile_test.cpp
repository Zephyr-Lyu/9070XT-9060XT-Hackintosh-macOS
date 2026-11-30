// Host test: the card table and the per-card firmware selection (src/amd/card_profile.cpp, src/amd/fw_table.cpp).
// Navi 48 must name exactly 0.0.969's blobs; Navi 44 its own; an absent Navi 44 blob is size 0 (fail-closed).
#include "../../src/amd/card_profile.h"
#include "../../src/fw/fw_table.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#define BLOB(n, sz) extern "C" { extern const uint8_t fw_##n[64]; extern const size_t fw_##n##_size; const uint8_t fw_##n[64] = {1}; const size_t fw_##n##_size = sz; }
BLOB(psp_14_0_3_sos, 11) BLOB(psp_14_0_3_ta, 12) BLOB(gc_12_0_1_imu, 13) BLOB(gc_12_0_1_pfp, 14) BLOB(gc_12_0_1_me, 15)
BLOB(gc_12_0_1_mec, 16) BLOB(gc_12_0_1_uni_mes, 17) BLOB(gc_12_0_1_rlc, 18) BLOB(smu_14_0_3, 19) BLOB(sdma_7_0_1, 20)
BLOB(psp_14_0_2_sos, 21) BLOB(psp_14_0_2_ta, 0) BLOB(gc_12_0_0_imu, 23) BLOB(gc_12_0_0_pfp, 24) BLOB(gc_12_0_0_me, 25)
BLOB(gc_12_0_0_mec, 26) BLOB(gc_12_0_0_uni_mes, 27) BLOB(gc_12_0_0_rlc, 28) BLOB(smu_14_0_2, 29) BLOB(sdma_7_0_0, 30)
using namespace amdgpu;
static int fails = 0, checks = 0;
static void ok(bool c, const char *what) { ++checks; if (!c) { ++fails; std::printf("FAIL %s\n", what); } }
static bool row(FwId id, const char *name, size_t sz) { const FwBlob *b = fw_get(id); return b && b->size == sz && !std::strcmp(b->name, name); }
static const uint8_t *g_rom = nullptr; static size_t g_romLen = 0;
int main(int argc, char **argv) {
    static uint8_t romBuf[4 << 20];
    if (argc > 1) if (FILE *f = std::fopen(argv[1], "rb")) {
        const size_t n = std::fread(romBuf, 1, sizeof romBuf, f); std::fclose(f);
        for (size_t o = 0; o + 64 < n; o += 4)
            if (romBuf[o] == 0x07 && romBuf[o+1] == 0x14 && romBuf[o+2] == 0x21 && romBuf[o+3] == 0x28) { g_rom = romBuf + o; g_romLen = n - o; break; }
    }
    ok(card().kind == CardKind::Navi48, "default profile is Navi 48 (0.0.969 behaviour before probe)");
    ok(card_profile_for_device(0x7550) && card_profile_for_device(0x7550)->kind == CardKind::Navi48, "7550 -> Navi 48");
    ok(card_profile_for_device(0x7551) && card_profile_for_device(0x7551)->kind == CardKind::Navi48, "7551 -> Navi 48");
    ok(card_profile_for_device(0x7590) && card_profile_for_device(0x7590)->kind == CardKind::Navi44, "7590 -> Navi 44");
    ok(!card_profile_for_device(0x7480) && !card_profile_for_device(0x73bf), "other AMD ids -> none");
    ok(card_profile_for_device(0x7550)->proven && !card_profile_for_device(0x7590)->proven, "only Navi 48 proven");
    const char *n48[][2] = {{"psp_14_0_3_sos","11"},{"psp_14_0_3_ta","12"},{"gc_12_0_1_imu","13"},{"gc_12_0_1_pfp","14"},{"gc_12_0_1_me","15"},
                            {"gc_12_0_1_mec","16"},{"gc_12_0_1_uni_mes","17"},{"gc_12_0_1_rlc","18"},{"smu_14_0_3","19"},{"sdma_7_0_1","20"}};
    FwId ids[] = {FwId::PSP_SOS, FwId::PSP_TA, FwId::GC_IMU, FwId::GC_PFP, FwId::GC_ME, FwId::GC_MEC, FwId::GC_UNI_MES, FwId::GC_RLC, FwId::SMU, FwId::SDMA};
    for (int i = 0; i < 10; i++) ok(row(ids[i], n48[i][0], (size_t)atoi(n48[i][1])), n48[i][0]);
    ok(row(FwId::GC_MES, "gc_12_0_1_mes", 0) && row(FwId::GC_TOC, "gc_12_0_1_toc", 0), "Navi 48 empty rows as 969");
    ok(fw_find_by_name("smu_14_0_3") && fw_find_by_name("smu_14_0_3")->size == 19, "find by name Navi 48");
    card_profile_select(card_profile_for_device(0x7590));
    const char *n44[] = {"psp_14_0_2_sos","psp_14_0_2_ta","gc_12_0_0_imu","gc_12_0_0_pfp","gc_12_0_0_me","gc_12_0_0_mec","gc_12_0_0_uni_mes","gc_12_0_0_rlc","smu_14_0_2","sdma_7_0_0"};
    size_t n44sz[] = {21, 0, 23, 24, 25, 26, 27, 28, 29, 30};
    for (int i = 0; i < 10; i++) ok(row(ids[i], n44[i], n44sz[i]), n44[i]);
    ok(!fw_find_by_name("smu_14_0_3"), "Navi 44 table has no Navi 48 blob");
    ok(fw_get(FwId::PSP_TA)->size == 0, "absent Navi 44 blob is size 0 (fail-closed)");
    card_profile_select(nullptr);
    ok(card().kind == CardKind::Navi44, "select(nullptr) keeps the profile");
    card_profile_select(card_profile_for_device(0x7550));
    ok(row(FwId::SMU, "smu_14_0_3", 19), "table follows a switch back to Navi 48");
    // GC table parser on a real RX 9070 XT discovery binary (argv[1] = a VBIOS / flash dump holding it, optional)
    if (g_rom) {
        CardGcInfo gi; const bool v = card_parse_gc_info(g_rom, g_romLen, gi);
        ok(v && gi.se == 4 && gi.sa_per_se == 2 && gi.cu_per_sa == 8 && gi.rb_per_se == 4, "9070 XT GC table: 4 SE x 2 SA x 8 CU/SA, 4 RB/SE (= the hard-coded layout)");
        uint8_t bad[2048]; std::memcpy(bad, g_rom, sizeof bad); bad[0] ^= 1;
        ok(!card_parse_gc_info(bad, sizeof bad, gi) && !gi.valid, "bad signature -> invalid");
        ok(!card_parse_gc_info(g_rom, 40, gi), "truncated -> invalid");
    }
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
