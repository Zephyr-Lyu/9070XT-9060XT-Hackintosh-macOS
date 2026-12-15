// wsreserve_test.cpp (0.1.165): applications cannot take the card memory WindowServer needs (amd/native_reserve_pure.h).
// Build: c++ -std=c++17 -Isrc -Isrc/amd tests/wsreserve_test.cpp -o /tmp/wsreserve_test   (run from kernel/navi48-bringup)
#include "native_reserve_pure.h"
#include "native_c4c_pure.h"
#include "native_g4_pure.h"
#include "source_text.h"
#include <cstdio>
#include <string>
#include <vector>
using namespace n48native::reserve;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// The card, modelled with the same rules: two pools that only know how much of them is free (what the driver's allocators
// report), sessions that count what they hold (Session::vramBytes, Session::nblk), and the page-table reserve that never
// gives a block back to the pool. There is no "reserved bytes" counter anywhere: that is the point.
struct Card {
    uint64_t visTotal, hiTotal, visFree, hiFree, floor;
    uint64_t keep = 0;   // rule 4's kept part (0.1.167). 0 in the cases about rules 1-3 (written for 0.1.165 / 0.1.166); set by the rule 4 cases.
    struct Sess { bool open, ws; uint64_t vram; uint32_t nblk; std::vector<std::pair<uint64_t, bool>> bos; };   // bos: (bytes, in the visible pool)
    std::vector<Sess> s; uint32_t ptFree = 0;   // blocks on the reuse list
    static constexpr uint64_t kBlock = 16384ull, kSessPtCap = 64ull * kMiB;
    Card(uint64_t vis, uint64_t hi, bool argPresent = false, uint32_t argMiB = 0) : visTotal(vis), hiTotal(hi), visFree(vis), hiFree(hi), floor(floor_bytes(argPresent, argMiB, vis + hi)) {}
    int open(bool ws) { s.push_back(Sess{ true, ws, 0, 0, {} }); if (!pt_block((int)s.size() - 1)) { s.pop_back(); return -1; } return (int)s.size() - 1; }
    uint64_t wsHeld() const { uint64_t h = 0; for (const Sess &x : s) if (x.open && x.ws) h += x.vram; return h; }
    uint64_t othersPt() const { uint64_t b = 0; for (const Sess &x : s) if (!x.ws) b += x.nblk; return b * kBlock; }
    // BoCreate's VRAM placement: 0 = placed in VRAM, 1 = refused for the reserve (the caller spills or returns NoMemory), 2 = the pools are full
    int bo(int i, uint64_t bytes, bool visible) {
        Sess &x = s[i];
        if (!vram_ok(true, x.ws, visFree + hiFree, bytes, floor, wsHeld())) return 1;
        if (!share_ok(true, x.ws, visFree + hiFree, bytes, need_free(floor, wsHeld()), x.vram, keep)) return 3;   // rule 4, asked after rule 1 like the driver
        if (!visible && hiFree >= bytes) hiFree -= bytes;   // a device-only buffer comes from the hi pool while that has room, like the driver's
        else { if (!vis_ok(true, x.ws, visFree, bytes, vis_keep(visTotal, floor))) return 1; if (visFree < bytes) return 2; visFree -= bytes; visible = true; }
        x.vram += bytes; x.bos.push_back({ bytes, visible }); return 0;
    }
    void free_last(int i) { Sess &x = s[i]; auto b = x.bos.back(); x.bos.pop_back(); x.vram -= b.first; (b.second ? visFree : hiFree) += b.first; }
    bool pt_block(int i) {
        Sess &x = s[i];
        if ((uint64_t)(x.nblk + 1) * kBlock > kSessPtCap) return false;
        if (!pt_group_ok(true, x.ws, othersPt(), kBlock, pt_group_cap(visTotal, floor))) return false;
        if (ptFree > 0) ptFree--;
        else { if (!vis_ok(true, x.ws, visFree, kBlock, vis_keep(visTotal, floor)) || visFree < kBlock) return false; visFree -= kBlock; }
        x.nblk++; return true;
    }
    void close(int i) { Sess &x = s[i]; while (!x.bos.empty()) free_last(i); ptFree += x.nblk; x.nblk = 0; x.open = false; }
};

int main() {
    const uint64_t G = 1ull << 30;
    {   // a 16 GiB card (968 MiB visible): an application alone can no longer fill it
        Card c(968 * kMiB, 16 * G - 968 * kMiB);
        CHECK(c.floor == 2 * G && headroom(c.floor) == 512 * kMiB);
        const int ws = c.open(true), app = c.open(false);
        CHECK(ws == 0 && app == 1);
        int placed = 0; while (c.bo(app, 256 * kMiB, false) == 0) placed++;
        CHECK(c.visFree + c.hiFree >= 2 * G && c.visFree + c.hiFree < 2 * G + 256 * kMiB);   // it stops with WindowServer's whole floor still free
        CHECK(placed >= 54 && placed <= 56);                                                 // about 14 of the 16 GiB
        // WindowServer takes its floor; the application gets nothing of it meanwhile
        for (int i = 0; i < 6; i++) CHECK(c.bo(ws, 256 * kMiB, false) == 0);                  // 1.5 GiB: the remaining need shrinks to the headroom
        CHECK(need_free(c.floor, c.wsHeld()) == 512 * kMiB);
        CHECK(c.bo(app, 256 * kMiB, false) == 1);                                            // free is just above 512 MiB: an application cannot have it
        CHECK(c.bo(ws, 256 * kMiB, false) == 0 && c.bo(ws, 256 * kMiB, false) == 0);          // WindowServer can, down to the last byte
        while (c.bo(ws, 16 * kMiB, false) == 0) {}
        CHECK(c.hiFree < 16 * kMiB && c.visFree < 16 * kMiB);
        // nothing is remembered: when the application frees, the room is its own again, minus the headroom
        const uint64_t before = c.visFree + c.hiFree;
        for (int i = 0; i < 8; i++) c.free_last(app);
        CHECK(c.visFree + c.hiFree == before + 8 * 256 * kMiB);
        int again = 0; while (c.bo(app, 256 * kMiB, false) == 0) again++;
        CHECK(again == 6 && c.visFree + c.hiFree >= 512 * kMiB);                              // 2 GiB came back; the headroom (512 MiB) stays free
        // a close gives everything back to the pools at once (no counter of the reserve exists that could lag behind)
        const uint64_t held = c.s[app].vram; const uint64_t f0 = c.visFree + c.hiFree;
        c.close(app);
        CHECK(c.visFree + c.hiFree == f0 + held && c.s[app].vram == 0 && c.s[app].nblk == 0);
        const int app2 = c.open(false);
        CHECK(app2 >= 0 && c.bo(app2, 256 * kMiB, false) == 0);
    }
    {   // an 8 GiB card: a 1 GiB floor; two applications together are held to the same line
        Card c(224 * kMiB, 8 * G - 224 * kMiB);
        CHECK(c.floor == G);
        const int a = c.open(false), b = c.open(false);
        int n = 0; for (;;) { const int r1 = c.bo(a, 128 * kMiB, false), r2 = c.bo(b, 128 * kMiB, false); if (r1 != 0 && r2 != 0) break; n += (r1 == 0) + (r2 == 0); }
        CHECK(c.visFree + c.hiFree >= G && n >= 54);
        const int ws = c.open(true);                                                        // WindowServer arrives late: its floor is there
        CHECK(ws >= 0); for (int i = 0; i < 6; i++) CHECK(c.bo(ws, 128 * kMiB, false) == 0);
    }
    {   // 0.1.166 (card, 11 Dec 2026): a 968 MiB visible pool that is 80 MiB free in ordinary use. A video session whose visible part is 46 MiB
        // is placed (0.1.165 kept 121 MiB and refused it; the video was decoded in software); the last 30 MiB are still not an application's.
        const uint64_t keep = vis_keep(968 * kMiB, 2 * G);
        CHECK(keep == 968 * kMiB / 32 && vis_ok(true, false, 80 * kMiB, 46 * kMiB, keep) && !vis_ok(true, false, 80 * kMiB, 51 * kMiB, keep) && vis_ok(true, true, 0, kMiB, keep));
    }
    {   // the visible pool behind a 256 MiB BAR: applications leave WindowServer the last 8 MiB of it, buffers and page tables alike
        Card c(224 * kMiB, 8 * G - 224 * kMiB);
        const int app = c.open(false), ws = c.open(true);
        while (c.bo(app, kMiB, true) == 0) {}
        CHECK(c.visFree >= 8 * kMiB && c.visFree < 9 * kMiB + 2 * Card::kBlock);
        CHECK(!c.pt_block(app) || c.visFree >= 8 * kMiB);                                  // a new page-table block is held to the same line
        CHECK(c.bo(ws, 8 * kMiB, true) == 0 && c.pt_block(ws));                              // WindowServer still gets both
    }
    {   // page tables: 63 sessions at 64 MiB each could take the whole visible pool for the rest of the boot; together they now stop at the cap
        Card c(968 * kMiB, 16 * G - 968 * kMiB);
        const int ws = c.open(true);
        std::vector<int> apps; for (int i = 0; i < 63; i++) apps.push_back(c.open(false));
        uint64_t blocks = 0;
        for (int round = 0; round < 4096; round++) for (int a : apps) if (a >= 0 && c.pt_block(a)) blocks++;
        CHECK(c.othersPt() <= pt_group_cap(c.visTotal, c.floor) && c.othersPt() + Card::kBlock > pt_group_cap(c.visTotal, c.floor));   // exactly at the cap: 242 MiB
        CHECK(pt_group_cap(c.visTotal, c.floor) == 242 * kMiB && c.visFree >= 968 * kMiB - 242 * kMiB - Card::kBlock);
        CHECK(c.pt_block(ws));                                                              // WindowServer is not counted and not refused
        CHECK(c.open(false) == -1);                                                         // a further application cannot even get its root table
        // the sessions close: their blocks go to the reuse list (never back to the pool), and the cap is free again for the next ones
        const uint64_t poolBefore = c.visFree;
        for (int a : apps) if (a >= 0) c.close(a);
        CHECK(c.othersPt() == 0 && c.visFree == poolBefore && c.ptFree >= blocks);
        const int next = c.open(false); CHECK(next >= 0);
        uint64_t reused = 0; while (c.pt_block(next)) reused++;
        CHECK(reused == 64 * kMiB / Card::kBlock - 1 && c.visFree == poolBefore);           // one session's own 64 MiB cap, served entirely from reused blocks: the pool loses nothing more
    }
    {   // navi48-wsreserve=0: everything as before 0.1.165
        Card c(968 * kMiB, 16 * G - 968 * kMiB, true, 0);
        CHECK(c.floor == 0);
        const int app = c.open(false);
        while (c.bo(app, 256 * kMiB, false) == 0) {}
        CHECK(c.hiFree < 256 * kMiB);
        while (c.bo(app, kMiB, true) == 0) {}
        CHECK(c.visFree < kMiB);
    }
    {   // 0.1.167, rule 4 on the test Mac's card (16304 MiB, 968 MiB visible): one application fills what applications may take
        Card c(968 * kMiB, 16304 * kMiB - 968 * kMiB);
        c.keep = app_keep_bytes(false, 0, 16304 * kMiB, c.floor);
        CHECK(c.keep == 16304 * kMiB / 64 && c.keep > 254 * kMiB && c.keep < 255 * kMiB);
        const int ws = c.open(true), hog = c.open(false);
        for (int i = 0; i < 2; i++) CHECK(c.bo(ws, 256 * kMiB, false) == 0);                 // WindowServer holds 512 MiB, as in ordinary use
        int r = 0, placed = 0; while ((r = c.bo(hog, 64 * kMiB, false)) == 0) placed++;
        const uint64_t need = need_free(c.floor, c.wsHeld()), appFree = c.visFree + c.hiFree - need;
        CHECK(r == 3 && appFree >= c.keep && appFree < c.keep + 64 * kMiB);                   // it is stopped by rule 4, with the kept part still free for others
        CHECK(c.s[hog].vram > 13 * G / 1 - 1 * G && c.s[hog].vram >= (16304 - 512 - 1526 - 255 - 64) * kMiB);   // and still holds about 13.5 GiB
        // a newcomer finds VRAM: up to the kept part in all, although the hog was refused the very same bytes
        const int late = c.open(false);
        CHECK(late >= 0 && c.bo(late, 48 * kMiB, false) == 0 && c.bo(late, 128 * kMiB, false) == 0);   // e.g. a video session's arenas, then its surfaces
        CHECK(c.bo(hog, 64 * kMiB, false) == 3 && c.bo(hog, 4 * kMiB, false) == 3);           // the hog still cannot
        CHECK(c.bo(late, 128 * kMiB, false) == 3);                                           // the newcomer's part is keep in ALL (176 + 128 > 254), and nothing is free above it
        CHECK(c.bo(late, 64 * kMiB, false) == 0 && c.s[late].vram == 240 * kMiB);
        // WindowServer is not held by rule 4 and its floor was never touched
        CHECK(c.bo(ws, 256 * kMiB, false) == 0 && c.visFree + c.hiFree >= need_free(c.floor, c.wsHeld()));
        // when the hog frees, everybody gets VRAM again, and the hog itself may grow back to the same line
        for (int i = 0; i < 16; i++) c.free_last(hog);                                       // 1 GiB back
        CHECK(c.bo(late, 256 * kMiB, false) == 0);                                           // now above the kept part: allowed although it holds more than keep
        int again = 0; while (c.bo(hog, 64 * kMiB, false) == 0) again++;
        CHECK(again >= 6 && again <= 12 && c.visFree + c.hiFree - need_free(c.floor, c.wsHeld()) >= c.keep - 64 * kMiB);
    }
    {   // rule 4 is a courtesy, not a wall (written down in native_reserve_pure.h): many small sessions each get the small-holder's part,
        // until rule 1 stops them all; WindowServer's floor holds whatever they do
        Card c(968 * kMiB, 16304 * kMiB - 968 * kMiB);
        c.keep = app_keep_bytes(false, 0, 16304 * kMiB, c.floor);
        const int ws = c.open(true); (void)ws;
        std::vector<int> apps; for (int i = 0; i < 62; i++) apps.push_back(c.open(false));
        int rounds = 0; bool any = true;
        while (any && rounds < 4096) { any = false; for (int a : apps) if (a >= 0 && c.bo(a, 2 * kMiB, false) == 0) any = true; rounds++; }   // small requests: each session reaches its part
        CHECK(c.visFree + c.hiFree >= need_free(c.floor, c.wsHeld()) && c.visFree + c.hiFree < need_free(c.floor, c.wsHeld()) + 2 * kMiB);    // 62 x 254 MiB is more than applications may take: the part is gone
        uint64_t most = 0; for (int a : apps) if (a >= 0 && c.s[a].vram > most) most = c.s[a].vram;
        CHECK(most <= c.keep + 2 * kMiB || most <= 14266 * kMiB / 62 + c.keep);                 // and no single one of them holds much more than its part
    }
    {   // navi48-appkeep=0, and navi48-wsreserve=0: rule 4 is off; a set value is used; a video session (holds nothing) fits the part
        CHECK(app_keep_bytes(true, 0, 16304 * kMiB, 2 * G) == 0 && app_keep_bytes(false, 0, 16304 * kMiB, 0) == 0 && app_keep_bytes(true, 512, 16304 * kMiB, 2 * G) == 512 * kMiB);
        Card c(968 * kMiB, 16304 * kMiB - 968 * kMiB);   // keep stays 0
        const int hog = c.open(false); int r = 0; while ((r = c.bo(hog, 64 * kMiB, false)) == 0) {}
        CHECK(r == 1 && c.visFree + c.hiFree < c.floor + 64 * kMiB);                           // stopped by rule 1 only, as in 0.1.166
        const uint64_t keep = app_keep_default(16304 * kMiB);
        CHECK(share_ok(true, false, 2 * G + 100 * kMiB, 48 * kMiB, 2 * G, 0, keep) && !share_ok(true, false, 2 * G + 100 * kMiB, 48 * kMiB, 2 * G, 9 * G, keep));
        CHECK(!share_ok(true, false, 2 * G + 100 * kMiB, 300 * kMiB, 2 * G, 0, keep));         // more than the part, with nothing above it: not even a newcomer
        CHECK(share_ok(true, false, 4 * G, 300 * kMiB, 2 * G, 0, keep));                       // with room above it: anyone
    }
    // what an application is told under rule 4: the test Mac's card shows 13290 MiB as the most one application holds (0.1.166: 13545)
    {
        const uint64_t total = 15480 * kMiB, floor = floor_default(16304 * kMiB), keep = app_keep_default(16304 * kMiB);
        CHECK(floor == 2038 * kMiB && report_cap(total, 16304 * kMiB, floor) == 14266 * kMiB);
        CHECK(report_cap_share(13545 * kMiB, keep) == 13545 * kMiB - keep && (13545 * kMiB - keep) >> 20 == 13290);
        CHECK(report_free_share(report_free(3 * G, 2 * G), 9 * G, keep) == G - keep && report_free_share(report_free(3 * G, 2 * G), 0, keep) == G - keep &&
              report_free_share(report_free(2 * G + 100 * kMiB, 2 * G), 0, keep) == 100 * kMiB && report_free_share(report_free(2 * G + 100 * kMiB, 2 * G), 9 * G, keep) == 0);
    }
    // one session (the sessions switch off): no rule applies; WindowServer: never refused
    CHECK(vram_ok(false, false, 0, 1, 2 * G, 0) && vis_ok(false, false, 0, 1, 28 * kMiB) && pt_group_ok(false, false, ~0ull, 1, 0));
    CHECK(vram_ok(true, true, 0, 1, 2 * G, 0) && vis_ok(true, true, 0, 1, 28 * kMiB) && pt_group_ok(true, true, ~0ull, 1, 0));
    CHECK(!vram_ok(true, false, 2 * G, 1, 2 * G, 0) && vram_ok(true, false, 2 * G + 1, 1, 2 * G, 0) && !vram_ok(true, false, 10, 11, 2 * G, 4 * G));   // no wrap when more is asked than is free
    CHECK(!vis_ok(true, false, 10, 11, 1) && !pt_group_ok(true, false, 100, 1, 50) && pt_group_ok(true, false, 49, 1, 50) && !pt_group_ok(true, false, 50, 1, 50));
    // what an application is told (QueryInfo): the available figure and its cap leave the reserve out
    CHECK(report_free(3 * G, 2 * G) == G && report_free(G, 2 * G) == 0 && report_cap(16 * G, 16 * G, 2 * G) == 14 * G && report_cap(6 * G, 16 * G, 2 * G) == 6 * G && report_cap(16 * G, 16 * G, 0) == 16 * G);
    {
        const n48native::g4::BudgetReport r = n48native::g4::budget_report(true, false, true, 0, 0, 16 * G, report_free(16 * G, need_free(2 * G, 0)), 100u);
        CHECK(r.avail == 14 * G && report_cap(r.cap, 16 * G, 2 * G) == 14 * G);
    }
    // a refused request continues in system memory unless it cannot (contiguous / discardable): then NoMemory, RADV's out-of-device-memory
    using namespace n48native::c4c;
    CHECK(spill_ok(true, false, kWhyWsReserve, 0) && !spill_ok(true, false, kWhyWsReserve, N48N_GEM_VRAM_CONTIGUOUS) && !spill_ok(true, false, kWhyWsReserve, N48N_GEM_DISCARDABLE));
    CHECK(std::string(why_name(kWhyWsReserve)) == "the VRAM kept free for WindowServer" && kWhyWsReserve == 6u && kWhyPools == 5u);

    // The driver really uses these rules, at the three places memory is taken, and keeps no counter of its own.
    const std::string s = n48test::source_with_parts("src/amd/native_s1c.cpp"), part = n48test::read_file("src/amd/native_s1c_reserve.inc"), v = n48test::read_file("src/amd/vcn_service_native.inc");
    const size_t bc = s.find("IOReturn n1c_bo_create("), own = s.find("why = n48native::c4c::kWhyOwnShare; break;", bc), r1 = s.find("if (!reserve_vram_ok(s, p.size)) { why = n48native::c4c::kWhyWsReserve; break; }", bc),
                 firstAlloc = s.find("gCtx->gmc.vram_alloc_hi.alloc(p.size, p.align, &a)", bc), vis = s.find("if (!reserve_vis_ok(s, p.size, false)) { why = n48native::c4c::kWhyWsReserve; break; }", bc),
                 visAlloc = s.find("got = gCtx->gmc.vram_alloc.alloc(p.size, p.align, &a);", bc);
    CHECK(bc != std::string::npos && own != std::string::npos && r1 != std::string::npos && firstAlloc != std::string::npos && own < r1 && r1 < firstAlloc);   // rule 1 stands before ANY pool is asked
    CHECK(vis != std::string::npos && visAlloc != std::string::npos && firstAlloc < vis && vis < visAlloc);                                                     // rule 2 right before the visible pool is asked
    const size_t ap = s.find("uint64_t alloc_page() {"), pt = s.find("if (!reserve_pt_ok(s, gPtFreeN == 0)) return 0ull;", ap), take = s.find("if (gPtFreeN > 0) idx = gPtFree[--gPtFreeN];", ap);
    CHECK(ap != std::string::npos && pt != std::string::npos && take != std::string::npos && pt < take);                                                         // rule 3 before a block is taken, reused or new
    CHECK(s.find("n48native::reserve::report_free(o->vram_vis_free + o->vram_hi_free, reserve_need_free())") != std::string::npos && s.find("br.cap = n48native::reserve::report_cap_share(n48native::reserve::report_cap(br.cap, vram_total(), wsreserve_floor()), appKeep);") != std::string::npos);
    // 0.1.167, rule 4: asked right after rule 1 and before any pool; a refusal continues in system memory; a video session is asked too; the report leaves the part out
    const size_t r4 = s.find("if (!reserve_share_ok(s, p.size)) { why = n48native::c4c::kWhyAppKeep; break; }", bc);
    CHECK(r4 != std::string::npos && r1 < r4 && r4 < firstAlloc);
    CHECK(part.find("n48native::reserve::share_ok(multi, false, free_, add, need, s != nullptr ? s->vramBytes : 0ull, keep)") != std::string::npos &&
          part.find("return reserve_share_ok(nullptr, total);") != std::string::npos && part.find("PE_parse_boot_argn(\"navi48-appkeep\"") != std::string::npos);
    CHECK(s.find("n48native::reserve::report_free_share(n48native::reserve::report_free(o->vram_vis_free + o->vram_hi_free, reserve_need_free()), s->vramBytes, appKeep)") != std::string::npos);
    CHECK(spill_ok(true, false, n48native::c4c::kWhyAppKeep, 0) && n48native::c4c::kWhyAppKeep == 7u && std::string(n48native::c4c::why_name(n48native::c4c::kWhyAppKeep)) == "the VRAM kept for the applications that hold little");
    const std::string vp = n48test::read_file("src/amd/vcn_service_pure.h");
    const size_t va = v.find("n48vcnrt::Code allocate(amdgpu::BringupContext&ctx,const Layout&l,bool requireVisArena4,amdgpu::VRAMAllocation*a,int*outBadArena){"),
                 vr = v.find("return reserve_video_ok(tot,minVis);", va),
                 vpFn = vp.find("inline bool placeArenas("),
                 vpRsv = vp.find("if(!reserveOk(total,minVis))", vpFn),
                 vpLoop = vp.find("for(unsigned k=0;k<reqN;++k)", vpFn);
    CHECK(va != std::string::npos && vr != std::string::npos && vpFn != std::string::npos && vpRsv != std::string::npos && vpLoop != std::string::npos && vpRsv < vpLoop);   // a video session's arenas too, before the first one is placed
    CHECK(part.find("n48native::reserve::vram_ok(multi, s->ws, free_, add, wsreserve_floor(), reserve_ws_held())") != std::string::npos &&
          part.find("n48native::reserve::vis_ok(multi, s->ws, free_, add, keep)") != std::string::npos &&
          part.find("n48native::reserve::pt_group_ok(multi, s->ws, held, kArenaBlockBytes, cap)") != std::string::npos);
    CHECK(part.find("gCtx->gmc.vram_alloc.bytes_free() + (gCtx->gmc.vram_alloc_hi.is_inited() ? gCtx->gmc.vram_alloc_hi.bytes_free() : 0ull)") != std::string::npos);   // free bytes come from the allocators
    CHECK(part.find("if (x != nullptr && x->open && x->ws) held += x->vramBytes;") != std::string::npos && part.find("if (x != nullptr && !x->ws) blocks += x->nblk;") != std::string::npos);
    // the only state of the part: the latched floor and the refusal counts (nothing that a free would have to undo)
    size_t statics = 0; for (size_t at = part.find("\nstatic "); at != std::string::npos; at = part.find("\nstatic ", at + 1)) { const std::string line = part.substr(at + 1, part.find('\n', at + 1) - at - 1); if (line.find('(') == std::string::npos || line.find("gReserveRefusals") != std::string::npos || line.find("gWsReserveLatch") != std::string::npos) statics++; }
    CHECK(statics == 3 && part.find("static volatile UInt32 gAppKeepLatch; static uint64_t gAppKeep;") != std::string::npos && part.find("static volatile UInt32 gWsReserveLatch; static uint64_t gWsReserveFloor;") != std::string::npos && part.find("static uint64_t gReserveRefusals[kRsvCount];") != std::string::npos);
    CHECK(part.find("PE_parse_boot_argn(\"navi48-wsreserve\"") != std::string::npos && part.find("n48native::g4::wsvram_log(n)") != std::string::npos);
    // the blocks of a closing session still go to the reuse list only (what the cap bounds), and the per-session cap is as it was
    CHECK(s.find("for (uint32_t i = 0; i < s->nblk; i++) gPtFree[gPtFreeN++] = s->blk[i];\n    s->nblk = 0;") != std::string::npos);
    CHECK(s.find("would_exceed((uint64_t)s->nblk * kArenaBlockBytes, kArenaBlockBytes, kPtCap)") != std::string::npos);

    if (fails) { std::printf("wsreserve_test: %lu of %lu checks FAILED\n", fails, checks); return 1; }
    std::printf("wsreserve_test: %lu checks ok\n", checks); return 0;
}
