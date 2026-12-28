// 0.1.217, issue #37: the doorbell layout of n48_dbalign_pure.h against the map it is used with, and how the driver is wired to it.
#include "../src/amd/n48_dbalign_pure.h"
#include "../src/amd/n48_userq_pure.h"
#include "../src/amd/n48_userq_sess_pure.h"
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
static int fails, checks;
static void ck(bool ok, const std::string &w) { checks++; if (!ok) { fails++; std::cout << "FAIL " << w << "\n"; } }
static std::string slurp(const char *f) { for (const char *d : { "", "../" }) { std::ifstream i(std::string(d) + f); if (i) { std::stringstream s; s << i.rdbuf(); return s.str(); } } return ""; }
static int count(const std::string &t, const std::string &w) { int n = 0; for (size_t p = 0; (p = t.find(w, p)) != std::string::npos; p += w.size()) n++; return n; }
int main() {
    using namespace n48dbal;
    constexpr uint32_t kiq = 0, mec0 = 3, mec7 = 0xa, mes0 = 0xb, mes1 = 0xc, uqEnd = 0x8a, gfx0 = 0x8b, gfx1 = 0x8c, gfxEnd = 0xff;   // DoorbellIndex
    // what the reporter's card showed, and nothing else: 0x44
    uint32_t hit = 0; for (uint32_t i : { gfx0, mec0 }) hit |= second_half_bit(cp_dw(false, i));
    ck(hit == 0x44u, "the two rings that ring 64 bits wide give the two bits of CP_UNMAPPED_QUEUE0");
    ck(second_half_bit(cp_dw(false, mes0)) == 0x40u, "the MES ring sits just as badly (it rings 32 bits wide, so it never showed)");
    for (uint32_t i = 0; i <= gfxEnd; i++) ck(!splits(cp_dw(true, i)) && second_half_bit(cp_dw(true, i)) == 0u && cp_dw(false, i) == i, "aligned: no number of the map can be split; not aligned: the number itself");
    // inside the windows CP_*_DOORBELL_RANGE are given: (number * 2) << 2, byte offsets
    ck(cp_dw(true, gfx0) * 4u == ((gfx0 * 2u) << 2), "the graphics ring is the first doorbell of the graphics window");
    ck(cp_dw(false, gfx0) * 4u < ((gfx0 * 2u) << 2), "before: outside of it, in the compute window");
    for (uint32_t i = mec0; i <= mes1; i++) ck(cp_dw(true, i) * 4u >= ((kiq * 2u) << 2) && cp_dw(true, i) * 4u + 8u <= ((uqEnd * 2u) << 2), "compute and MES rings are inside the compute window");
    // nobody else's doorbell
    std::set<uint32_t> own; for (uint32_t i = mec0; i <= mec7; i++) own.insert(cp_dw(true, i) >> 1);
    own.insert(cp_dw(true, mes0) >> 1); own.insert(cp_dw(true, mes1) >> 1); own.insert(cp_dw(true, gfx0) >> 1); own.insert(cp_dw(true, gfx1) >> 1);
    ck(own.size() == 12u, "twelve rings, twelve doorbells");
    ck(!own.count(n48userq::doorbell_dw(gfx0, gfxEnd) >> 1), "not the probe's queue");
    for (uint32_t s = 1; s < 64; s++) { const uint32_t d = n48uqs::doorbell_dw(gfx0, gfxEnd, s); ck(d != 0u && !own.count(d >> 1), "not a session's queue"); }
    for (uint32_t d = 0x1a0; d <= 0x1a8; d += 2) ck(!own.count(d >> 1), "not an aggregated doorbell of the MES");
    for (uint32_t d = 0x200; d < 0x250; d++) ck(!own.count(d >> 1), "not SDMA's");
    ck(owns(0x116, gfx0, gfx1) && owns(0x117, gfx0, gfx1) && owns(0x119, gfx0, gfx1) && !owns(0x11a, gfx0, gfx1) && !owns(0x115, gfx0, gfx1), "owns: both halves of 0x8b and 0x8c");
    // the wiring
    const std::string cp = slurp("src/amd/cp_v12_0.cpp"), mes = slurp("src/amd/mes_v12_1.cpp"), ip = slurp("src/amd/amdgpu_ip.h"), br = slurp("src/Navi48Bringup.cpp"), vr = slurp("src/Navi48BringupVram.cpp");
    ck(count(cp, "cp.doorbell_index = dev.doorbell.index.cp_dw(dev.doorbell.index.gfx_ring0);") == 1 && count(cp, "cq.doorbell_index = dev.doorbell.index.cp_dw(dev.doorbell.index.mec_ring[queue & 7]);") == 1, "graphics and compute rings take their dword index from cp_dw");
    ck(count(mes, "inst.doorbell_index = dev.doorbell.index.cp_dw(dev.doorbell.index.mes_ring0);") == 1, "the MES ring too");
    ck(count(cp, "(cp.doorbell_index * 2u) << 2") == 0 && count(cp, "(dev.doorbell.index.gfx_ring0 * 2u) << 2") == 1, "the window is made from the number, not from the dword index");
    ck(ip.find("bool     aligned             = false;") != std::string::npos && ip.find("n48dbal::cp_dw(aligned && !legacy_map, number)") != std::string::npos, "set by the driver only, and never with the old test map");
    ck(aligned_by_nvram(0u) && aligned_by_nvram(1u) && aligned_by_nvram(3u) && !aligned_by_nvram(2u), "the default is aligned; only 2 asks for the old layout");
    const size_t ask = br.find("if (gDbAlign == 0u) gDbAlign = n48dbal::aligned_by_nvram(::navi48_nvram_u32(\"navi48-dbalign\")) ? 2u : 1u;"), use = br.find("dev.doorbell.index.aligned = gDbAlign != 1u;");
    ck(ask != std::string::npos && use != std::string::npos && count(br, "gDbAlign = ") == 2 && br.find("navi48_nvram_mark(\"navi48-dbalign\"") == std::string::npos, "read once per boot, never written");
    ck(count(br, "dev.doorbell.index.aligned = gDbAlign != 1u;") == 1, "one place hands it to the map");
    ck(vr.find("(ix.aligned && !ix.legacy_map && n48dbal::owns(index, ix.kiq, ix.mes_ring1))") != std::string::npos && vr.find("owns(index, ix.gfx_ring0") == std::string::npos, "the aligned compute and MES doorbells are not handed out; the graphics ring's still is (gfxmap)");
    ck(!owns(cp_dw(true, gfx0), kiq, mes1), "and that rule does not catch the graphics ring's");
    const size_t say = mes.find("// issue #37, reads only: a doorbell nobody owns was rung"), sayEnd = say == std::string::npos ? say : mes.find("\n        }", say);
    ck(sayEnd != std::string::npos && mes.substr(say, sayEnd - say).find("WREG32") == std::string::npos && mes.substr(say, sayEnd - say).find("if (!gDbNoteSaid || note != gDbNote)") != std::string::npos, "the report only reads, and says a note once");
    ck(mes.find("dbclear") == std::string::npos && br.find("dbclear") == std::string::npos, "the trial that cleared the note is gone: nothing writes that unit");
    std::cout << "dbalign_test: " << checks << " checks, " << fails << " failed\n"; return fails != 0;
}
