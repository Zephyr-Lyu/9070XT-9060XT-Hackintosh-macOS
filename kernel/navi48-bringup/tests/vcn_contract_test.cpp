// vcn_contract_test.cpp (0.1.179): unified 6-arena 16 KiB accounting, 13 x 2 real VRAMBumpAllocator + wsreserve
// placement matrix (distinguishing reserve rejection -2 from arena failure 0..5), wire negotiation flags,
// openedOutMask output contract, and sysOpen-before-allocate single-owner freeSession resource bounds.
#include "amdgpu_vram.h"
#include "native_reserve_pure.h"
#include "vcn_service_pure.h"
#include "source_text.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace n48vcn48;
static unsigned long gChecks = 0, gFails = 0;
#define CHECK(c) do { ++gChecks; if (!(c)) { ++gFails; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static constexpr uint64_t KiB = 1024ull;
static constexpr uint64_t MiB = 1024ull * 1024ull;
static constexpr uint64_t GiB = 1024ull * MiB;

// Old 00d8251 accounting formula (reproducing the AV1 -16 KiB and H.264 encode -32 KiB discrepancy).
static uint64_t old00d8251Bytes(const Layout &l) {
    if (l.enc) return 32768ull + align(l.context, 16384u) + align(l.dpb, 16384u);
    return 32768ull + N48V_MAX_BITSTREAM + align(l.context, 16384u) + align(l.dpb, 16384u) + align(l.output, 16384u);
}

struct PoolRig {
    static constexpr uint64_t kVisBase = 0x100000000ull;
    static constexpr uint64_t kVisTotal = 968ull * MiB;
    static constexpr uint64_t kHiBase  = 0x200000000ull;
    static constexpr uint64_t kHiTotal = 12ull * GiB;
    static constexpr uint64_t kFloor   = 2ull * GiB;
    static constexpr uint64_t kVisKeep = n48native::reserve::vis_keep(kVisTotal, kFloor); // 30,976 KiB

    amdgpu::VRAMBumpAllocator vis, hi;
    std::vector<amdgpu::VRAMAllocation> pinsVis, pinsHi;

    // Shape visible pool to exact `freeKiB` total free and `maxKiB` largest contiguous free block.
    void initShaped(uint64_t freeKiB, uint64_t maxKiB, bool fragmentHi) {
        pinsVis.clear();
        pinsHi.clear();
        vis.init(kVisBase, kVisTotal);
        hi.init(kHiBase, kHiTotal);

        const uint64_t totalKiB = kVisTotal / KiB;
        if (freeKiB == maxKiB) {
            const uint64_t takeKiB = totalKiB - freeKiB;
            if (takeKiB > 0) {
                amdgpu::VRAMAllocation p{};
                CHECK(vis.alloc(takeKiB * KiB, 16384, &p));
                pinsVis.push_back(p);
            }
        } else {
            // Place the `maxKiB` hole FIRST in offset order (matching 397-A where index-order 0->1->2 spoiled the largest hole!),
            // separated by 16 KiB sentinel pins from subsequent `<= secondMaxKiB` holes summing to `freeKiB`.
            std::vector<uint64_t> holes;
            holes.push_back(maxKiB);
            uint64_t rem = freeKiB - maxKiB;
            // Choose secondary hole cap so 100MiBfrag has secondary holes of 10,240 KiB (< 12,240 KiB arena 4, >= 8,192 KiB arena 1)
            // and 397-A has secondary holes of 24,000 KiB (< 30,736 KiB arena 2, >= 12,240 KiB arena 4).
            const uint64_t secCap = (freeKiB == 102400ull && maxKiB == 30736ull) ? 10240ull :
                                    (maxKiB > 24000ull ? 24000ull : maxKiB);
            while (rem > 0) {
                const uint64_t chunk = rem > secCap ? secCap : rem;
                holes.push_back(chunk);
                rem -= chunk;
            }
            std::vector<amdgpu::VRAMAllocation> holeAllocs;
            for (size_t i = 0; i < holes.size(); ++i) {
                amdgpu::VRAMAllocation h{};
                CHECK(vis.alloc(holes[i] * KiB, 16384, &h));
                holeAllocs.push_back(h);
                amdgpu::VRAMAllocation sep{};
                CHECK(vis.alloc(16 * KiB, 16384, &sep));
                pinsVis.push_back(sep);
            }
            const uint64_t tailFree = vis.bytes_free();
            if (tailFree > 0) {
                amdgpu::VRAMAllocation tail{};
                CHECK(vis.alloc(tailFree, 16384, &tail));
                pinsVis.push_back(tail);
            }
            for (const auto &h : holeAllocs) vis.free(h);
        }
        CHECK(vis.bytes_free() == freeKiB * KiB);
        CHECK(vis.largest_free() == maxKiB * KiB);

        if (fragmentHi) {
            // Chop high pool into 8,192 KiB (< 12,240 KiB) free holes separated by 16 KiB pins, keeping > 4 GiB total free.
            std::vector<amdgpu::VRAMAllocation> hiHoles;
            for (unsigned i = 0; i < 600; ++i) {
                amdgpu::VRAMAllocation h{}, sep{};
                CHECK(hi.alloc(8192ull * KiB, 16384, &h));
                CHECK(hi.alloc(16ull * KiB, 16384, &sep));
                hiHoles.push_back(h);
                pinsHi.push_back(sep);
            }
            const uint64_t hiTail = hi.bytes_free();
            if (hiTail > 0) {
                amdgpu::VRAMAllocation tail{};
                CHECK(hi.alloc(hiTail, 16384, &tail));
                pinsHi.push_back(tail);
            }
            for (const auto &h : hiHoles) hi.free(h);
            CHECK(hi.largest_free() == 8192ull * KiB);
            CHECK(hi.bytes_free() > 4ull * GiB);
        }
    }

    bool reserveVideoOk(uint64_t total, uint64_t minVis) const {
        const uint64_t poolFree = vis.bytes_free() + hi.bytes_free();
        const uint64_t appKeep = n48native::reserve::app_keep_default(kVisTotal + kHiTotal);
        if (!n48native::reserve::vram_ok(true, false, poolFree, total, kFloor, 0ull)) return false;
        if (!n48native::reserve::vis_ok(true, false, vis.bytes_free(), minVis, kVisKeep)) return false;
        return n48native::reserve::share_ok(true, false, poolFree, total, n48native::reserve::need_free(kFloor, 0ull), 0ull, appKeep);
    }

    bool inVis(const amdgpu::VRAMAllocation &m) const {
        return m.size && m.gpu_va >= kVisBase && m.gpu_va - kVisBase + m.size <= kVisTotal;
    }
    bool inHi(const amdgpu::VRAMAllocation &m) const {
        return m.size && m.gpu_va >= kHiBase && m.gpu_va - kHiBase + m.size <= kHiTotal;
    }
    void releaseAll(amdgpu::VRAMAllocation (&a)[6]) {
        for (unsigned i = 0; i < 6; ++i) {
            if (a[i].size) { if (inHi(a[i])) hi.free(a[i]); else vis.free(a[i]); }
            a[i] = {};
        }
    }
};

static void testUnifiedSixArenaSizes() {
    CHECK(PoolRig::kVisKeep == 30976ull * KiB);

    n48v_create av1c{};
    av1c.version = 1; av1c.codec = N48V_CODEC_AV1; av1c.width = 3840; av1c.height = 2160; av1c.profile = 0; av1c.max_dpb = N48V_AV1_SLOTS;
    CHECK(streamConfigValid(av1c) && createValid(av1c));
    const Layout av1L = layout(av1c);
    CHECK(old00d8251Bytes(av1L) == 166592ull * KiB);
    CHECK(bytes(av1L) == 166608ull * KiB);
    CHECK((bytes(av1L) - old00d8251Bytes(av1L)) == 16ull * KiB);
    CHECK(visibleBytes(av1L) == 56448ull * KiB);
    CHECK(minRequiredVis(av1L, false) == 44208ull * KiB);

    n48v_create encc{};
    encc.version = 1; encc.codec = N48V_CODEC_H264_ENC; encc.width = 1920; encc.height = 1080; encc.profile = 100; encc.level = 41; encc.max_dpb = 1;
    CHECK(streamConfigValid(encc) && createValid(encc));
    const Layout encL = layout(encc);
    CHECK(old00d8251Bytes(encL) == 6704ull * KiB);
    CHECK(bytes(encL) == 6736ull * KiB);
    CHECK((bytes(encL) - old00d8251Bytes(encL)) == 32ull * KiB);
    CHECK(minRequiredVis(encL, false) == 176ull * KiB);
    CHECK(minRequiredVis(encL, true) == 176ull * KiB);

    n48v_create h264c{};
    h264c.version = 1; h264c.codec = N48V_CODEC_H264; h264c.width = 3840; h264c.height = 2160; h264c.profile = 100; h264c.level = 51; h264c.max_dpb = 5;
    CHECK(streamConfigValid(h264c) && createValid(h264c));
    const Layout h264L = layout(h264c);
    CHECK(old00d8251Bytes(h264L) == 112400ull * KiB);
    CHECK(bytes(h264L) == 112400ull * KiB);
    CHECK(visibleBytes(h264L) == 51200ull * KiB);
    CHECK(minRequiredVis(h264L, true) == 51200ull * KiB);
    CHECK(minRequiredVis(h264L, false) == 38960ull * KiB);

    std::printf("6-arena 16KiB table: AV1-4K=%llu KiB (+16), H264enc-1080p=%llu KiB (+32), H264-4K=%llu KiB (vis=%llu, mustVis=%llu)\n",
                (unsigned long long)(bytes(av1L) / KiB), (unsigned long long)(bytes(encL) / KiB),
                (unsigned long long)(bytes(h264L) / KiB), (unsigned long long)(visibleBytes(h264L) / KiB),
                (unsigned long long)(minRequiredVis(h264L, false) / KiB));
}

static void testOldCounterexamples() {
    n48v_create c{};
    c.version = 1; c.codec = N48V_CODEC_H264; c.width = 3840; c.height = 2160; c.profile = 100; c.level = 51; c.max_dpb = 5;
    const Layout l = layout(c);
    uint64_t sz[6]; arenaSizes(l, sz);

    // Counterexample 1: 397-A (free=204,688 KiB, max=35,088 KiB). Old index-order 0->1->2 carves 16 + 8,192 = 8,208 KiB out of
    // the 35,088 KiB hole first, leaving 26,880 < 30,736 KiB so arena 2 FAILS; new placeArenas places largest-first and SUCCEEDS.
    PoolRig rig;
    rig.initShaped(204688, 35088, false);
    amdgpu::VRAMAllocation oldA[6]{};
    bool oldOk = true;
    unsigned oldBad = 99;
    for (unsigned i = 0; i < 6; ++i) {
        if (i == 3 && rig.hi.alloc(sz[i], 16384, &oldA[i])) continue;
        if (!rig.vis.alloc(sz[i], 16384, &oldA[i])) { oldOk = false; oldBad = i; break; }
    }
    CHECK(!oldOk && oldBad == 2u); // old 00d8251 fails at arena 2!
    rig.releaseAll(oldA);

    // Counterexample 2: 80 MiB visible pool without system-view negotiation (legacy CPU readback contract).
    // Old 00d8251 checked only total-sz[3]-sz[4] (38,960 KiB), placed arena 4 in HIGH VRAM, and returned CREATE Ok only to fail at frame 1!
    rig.initShaped(81920, 81920, false);
    CHECK(rig.reserveVideoOk(bytes(l), bytes(l) - sz[3] - sz[4])); // old check let unnegotiated 80 MiB pass!
    int newBad = 0;
    amdgpu::VRAMAllocation newA[6]{};
    const bool newCpuOk = placeArenas(
        l, true /* requireVisArena4 */, newA,
        [&](uint64_t tot, uint64_t minV) { return rig.reserveVideoOk(tot, minV); },
        [&](uint64_t extra) { return n48native::reserve::vis_ok(true, false, rig.vis.bytes_free(), extra, PoolRig::kVisKeep); },
        [&](uint64_t b, amdgpu::VRAMAllocation *o) { return rig.vis.alloc(b, 16384, o); },
        [&](const amdgpu::VRAMAllocation &m) { rig.vis.free(m); },
        [&]() { return rig.vis.bytes_free(); },
        [&]() { return rig.hi.is_inited(); },
        [&](uint64_t b, amdgpu::VRAMAllocation *o) { return rig.hi.alloc(b, 16384, o); },
        [&](const amdgpu::VRAMAllocation &m) { return rig.inHi(m); },
        [&](const amdgpu::VRAMAllocation &m) { rig.hi.free(m); },
        &newBad, nullptr);
    CHECK(!newCpuOk && newBad == kArenaReserveRefused); // candidate refuses unnegotiated 80 MiB at CREATE with -2!
}

static void test26LayoutMatrix() {
    struct RowSpec {
        const char *name;
        uint64_t freeKiB, maxKiB;
        bool hiFrag;
        // Expected for mode 0 = CPU (requireVisArena4 = true), mode 1 = view (requireVisArena4 = false)
        int expBad[2];          // -2 reserve, -1 created, >=0 failed arena
        int expA4Vis[2];        // 1 = BAR0, 0 = HIGH, -1 = none
        uint64_t expLeftKiB[2]; // vis free before release
    };
    const RowSpec rows[13] = {
        { "387",         59024,  59024, false, { -2, -2 }, { -1, -1 }, {  59024,  59024 } },
        { "321",         73872,   7696, false, { -2,  2 }, { -1, -1 }, {  73872,  73872 } },
        { "397-A",      204688,  35088, false, { -1, -1 }, {  1,  1 }, { 153488, 153488 } },
        { "397-B",      204688,  26880, false, {  2,  2 }, { -1, -1 }, { 204688, 204688 } },
        { "floor",       69904,  69904, false, { -2, -2 }, { -1, -1 }, {  69904,  69904 } },
        { "100MiB",     102400, 102400, false, { -1, -1 }, {  1,  1 }, {  51200,  51200 } },
        { "hiFrag",      76800,  76800, true,  { -2,  4 }, { -1, -1 }, {  76800,  37840 } },
        { "minCreate",   69936,  69936, false, { -2, -1 }, { -1,  0 }, {  69936,  30976 } },
        { "80MiB",       81920,  81920, false, { -2, -1 }, { -1,  0 }, {  81920,  42960 } },
        { "64MiB",       65536,  65536, false, { -2, -2 }, { -1, -1 }, {  65536,  65536 } },
        { "edge-16",     82160,  82160, false, { -2, -1 }, { -1,  0 }, {  82160,  43200 } },
        { "edge",        82176,  82176, false, { -1, -1 }, {  1,  1 }, {  30976,  30976 } },
        { "100MiBfrag", 102400,  30736, false, {  4, -1 }, { -1,  0 }, {  71664,  63440 } },
    };

    n48v_create base{};
    base.version = 1; base.codec = N48V_CODEC_H264; base.width = 3840; base.height = 2160; base.profile = 100; base.level = 51; base.max_dpb = 5;
    const Layout l = layout(base);
    PoolRig rig;

    for (int mode = 0; mode < 2; ++mode) {
        const bool reqVis4 = (mode == 0);
        n48v_create req = base;
        if (mode == 1) req.reserved |= N48V_CREATE_F_SYS_OUT;
        CHECK(requireVisibleArena4(req, l, mode == 1) == reqVis4);

        for (unsigned r = 0; r < 13; ++r) {
            const auto &sp = rows[r];
            rig.initShaped(sp.freeKiB, sp.maxKiB, sp.hiFrag);
            const uint64_t visFree0 = rig.vis.bytes_free(), visMax0 = rig.vis.largest_free();
            const uint64_t hiFree0  = rig.hi.bytes_free(),  hiMax0  = rig.hi.largest_free();

            amdgpu::VRAMAllocation a[6]{};
            int bad = 99;
            uint64_t leftBytes = 0;
            const bool created = placeArenas(
                l, reqVis4, a,
                [&](uint64_t tot, uint64_t minV) { return rig.reserveVideoOk(tot, minV); },
                [&](uint64_t extra) { return n48native::reserve::vis_ok(true, false, rig.vis.bytes_free(), extra, PoolRig::kVisKeep); },
                [&](uint64_t b, amdgpu::VRAMAllocation *o) { return rig.vis.alloc(b, 16384, o); },
                [&](const amdgpu::VRAMAllocation &m) { rig.vis.free(m); },
                [&]() { return rig.vis.bytes_free(); },
                [&]() { return rig.hi.is_inited(); },
                [&](uint64_t b, amdgpu::VRAMAllocation *o) { return rig.hi.alloc(b, 16384, o); },
                [&](const amdgpu::VRAMAllocation &m) { return rig.inHi(m); },
                [&](const amdgpu::VRAMAllocation &m) { rig.hi.free(m); },
                &bad, &leftBytes);

            const uint64_t leftKiB = leftBytes / KiB;
            const bool keepHeld = leftBytes >= PoolRig::kVisKeep;
            int a4Place = -1;
            bool cpuCopy = false;
            if (created) {
                a4Place = rig.inVis(a[4]) ? 1 : (rig.inHi(a[4]) ? 0 : -1);
                const uint32_t mask = openedOutMask(req, l, a4Place == 1, mode == 1);
                cpuCopy = (mask & N48V_OPENED_OUT_CPU) != 0;
                CHECK(cpuCopy == (a4Place == 1));
                if (mode == 1) CHECK((mask & (N48V_OPENED_OUT_SYS | N48V_OPENED_OUT_DIRECT)) == (N48V_OPENED_OUT_SYS | N48V_OPENED_OUT_DIRECT));
            } else {
                for (unsigned i = 0; i < 6; ++i) CHECK(a[i].size == 0);
            }
            rig.releaseAll(a);
            const bool restored = rig.vis.bytes_free() == visFree0 && rig.vis.largest_free() == visMax0 &&
                                  rig.hi.bytes_free() == hiFree0 && rig.hi.largest_free() == hiMax0;

            const char *resStr = bad == -2 ? "reserve" : (bad == -1 ? "created" : "failed ");
            const char *a4Str  = a4Place == 1 ? "BAR0" : (a4Place == 0 ? "HIGH" : "-   ");
            const char *cpuStr = !created ? "-" : (cpuCopy ? "yes" : "NO");
            std::printf("%-10s %-4s free=%6llu max=%6llu result=%s arena=%2d a4=%s left=%6llu keep=%d CPUcopy=%-3s restored=%d\n",
                        sp.name, mode == 0 ? "CPU" : "view",
                        (unsigned long long)sp.freeKiB, (unsigned long long)sp.maxKiB,
                        resStr, bad, a4Str, (unsigned long long)leftKiB,
                        keepHeld ? 1 : 0, cpuStr, restored ? 1 : 0);

            CHECK(created == (sp.expBad[mode] == -1));
            CHECK(bad == sp.expBad[mode]);
            CHECK(a4Place == sp.expA4Vis[mode]);
            CHECK(leftKiB == sp.expLeftKiB[mode]);
            CHECK(keepHeld);
            CHECK(restored);
        }
    }
}

static void testWireFlagsAndSysOpenCleanupBounds() {
    // 1. Wire flag validation across all codecs: streamConfigValid keeps reserved==0; createValid accepts 0 / KNOWN_FLAGS, rejects unknown bits.
    const n48v_create codecs[] = {
        { 1, N48V_CODEC_H264,     3840, 2160, 100, 51, 5, 0 },
        { 1, N48V_CODEC_HEVC,     3840, 2160,   2,  0, 6, 0 },
        { 1, N48V_CODEC_HEVC,     7680, 4320,   2,  0, 7, 0 },
        { 1, N48V_CODEC_VP9,      3840, 2160,   2,  0, N48V_VP9_SLOTS, 0 },
        { 1, N48V_CODEC_AV1,      3840, 2160,   0,  0, N48V_AV1_SLOTS, 0 },
        { 1, N48V_CODEC_H264_ENC, 1920, 1080, 100, 41, 1, 0 },
    };
    for (const auto &base : codecs) {
        CHECK(streamConfigValid(base) && createValid(base));
        n48v_create neg = base; neg.reserved = N48V_CREATE_F_SYS_OUT;
        CHECK(!streamConfigValid(neg) && createValid(neg));
        for (uint32_t badBit : { 2u, 3u, 4u, 0x80u, 0x80000000u }) {
            n48v_create unk = base; unk.reserved = badBit;
            CHECK(!streamConfigValid(unk) && !createValid(unk));
        }
    }

    // 2. Codec output contract rules (8K huge, AV1, H.264 encode, normal 4K with sysOpen ok/fail).
    const Layout l4k = layout(codecs[0]), l8k = layout(codecs[2]), lAv1 = layout(codecs[4]), lEnc = layout(codecs[5]);
    CHECK((openedOutMask(codecs[2], l8k, false, true) & N48V_OPENED_OUT_MASK) == N48V_OPENED_OUT_DIRECT);
    CHECK((openedOutMask(codecs[2], l8k, false, false) & N48V_OPENED_OUT_MASK) == 0u);
    CHECK((openedOutMask(codecs[4], lAv1, false, true) & N48V_OPENED_OUT_MASK) == (N48V_OPENED_OUT_SYS | N48V_OPENED_OUT_DIRECT));
    CHECK((openedOutMask(codecs[5], lEnc, false, true) & N48V_OPENED_OUT_MASK) == N48V_OPENED_OUT_SYS);
    CHECK((openedOutMask(codecs[0], l4k, true, false) & N48V_OPENED_OUT_MASK) == N48V_OPENED_OUT_CPU);
    CHECK((openedOutMask(codecs[0], l4k, false, true) & N48V_OPENED_OUT_MASK) == (N48V_OPENED_OUT_SYS | N48V_OPENED_OUT_DIRECT));

    // 3. 128x repeated failed CREATE calls with sysOpen-before-allocate: verify zero user-map leak, zero slot leak,
    //    zero accounting underflow/drift, and strictly bounded per-slot resident system pages & GART bump offset!
    struct SimBackend {
        Sessions sessions{};
        PoolRig rig;
        amdgpu::VRAMAllocation arena[kDecodeSlots][6]{};
        uint64_t allocatedBytes = 0, allocatedVisible = 0;
        uint64_t totalOf[kDecodeSlots]{}, visibleOf[kDecodeSlots]{};
        uint32_t sessionOutMask[kDecodeSlots]{};
        bool sysBound[kDecodeSlots]{}, bsBound[kDecodeSlots]{}, sysTried[kDecodeSlots]{}, bsTried[kDecodeSlots]{};
        bool userMapped[kDecodeSlots]{};
        uint64_t residentSysBytes = 0, gartBumpBytes = 0;
        const uint64_t kGartCap = 512ull * MiB;
        bool failSysMap = false;

        void sysUnmap(unsigned idx) { if (idx < kDecodeSlots) userMapped[idx] = false; }
        void sysOpen(unsigned idx, const Layout &l) {
            sysUnmap(idx);
            if (idx >= kSysSlots || (l.output > kViewPictureBytes && l.enc)) return;
            if (!sysBound[idx]) {
                if (sysTried[idx]) return;
                sysTried[idx] = true;
                if (gartBumpBytes + kViewPictureBytes > kGartCap) { sysTried[idx] = false; return; }
                residentSysBytes += kViewPictureBytes + N48V_MAX_BITSTREAM; // 40 MiB once per slot
                gartBumpBytes += kViewPictureBytes;                         // 32 MiB GART once per slot
                sysBound[idx] = true;
            }
            if (!failSysMap) userMapped[idx] = true;
            if (!bsBound[idx] && !bsTried[idx]) {
                bsTried[idx] = true;
                if (gartBumpBytes + N48V_MAX_BITSTREAM <= kGartCap) {
                    residentSysBytes += N48V_MAX_BITSTREAM; // +8 MiB once per slot
                    gartBumpBytes += N48V_MAX_BITSTREAM;    // +8 MiB GART once per slot
                    bsBound[idx] = true;
                } else bsTried[idx] = false;
            }
        }
        void freeSession(unsigned idx) {
            sysUnmap(idx);
            rig.releaseAll(arena[idx]);
            allocatedBytes = allocatedBytes >= totalOf[idx] ? allocatedBytes - totalOf[idx] : 0ull;
            allocatedVisible = allocatedVisible >= visibleOf[idx] ? allocatedVisible - visibleOf[idx] : 0ull;
            totalOf[idx] = 0; visibleOf[idx] = 0; sessionOutMask[idx] = 0;
            sessions.s[idx] = {};
        }
        int create(uint64_t owner, const n48v_create &c, uint32_t *outHandle = nullptr) {
            if (!createValid(c)) return -1;
            const Layout l = layout(c);
            if (!admits(sessions.count(), allocatedBytes, allocatedVisible, l, false)) return -2;
            Session *s = sessions.claim(owner, c);
            if (!s) return -3;
            const unsigned idx = unsigned(s - sessions.s);
            totalOf[idx] = 0; visibleOf[idx] = 0; sessionOutMask[idx] = 0;
            sysOpen(idx, l);
            if (l.enc && (!userMapped[idx] || !sysBound[idx] || !bsBound[idx])) { freeSession(idx); return -4; }
            if (av1(c) && (!userMapped[idx] || !sysBound[idx])) { freeSession(idx); return -4; }
            if (huge(c) && (!userMapped[idx] || !sysBound[idx] || !bsBound[idx])) { freeSession(idx); return -4; }
            const bool sysReady = l.enc ? (userMapped[idx] && sysBound[idx] && bsBound[idx]) :
                                          (userMapped[idx] && sysBound[idx] && (l.output <= kViewPictureBytes || huge(c)));
            const bool reqVis4 = requireVisibleArena4(c, l, sysReady);
            if (!admits(sessions.count() - 1u, allocatedBytes, allocatedVisible, l, reqVis4)) { freeSession(idx); return -5; }
            int bad = 0;
            const bool ok = placeArenas(
                l, reqVis4, arena[idx],
                [&](uint64_t tot, uint64_t minV) { return rig.reserveVideoOk(tot, minV); },
                [&](uint64_t extra) { return n48native::reserve::vis_ok(true, false, rig.vis.bytes_free(), extra, PoolRig::kVisKeep); },
                [&](uint64_t b, amdgpu::VRAMAllocation *o) { return rig.vis.alloc(b, 16384, o); },
                [&](const amdgpu::VRAMAllocation &m) { rig.vis.free(m); },
                [&]() { return rig.vis.bytes_free(); },
                [&]() { return rig.hi.is_inited(); },
                [&](uint64_t b, amdgpu::VRAMAllocation *o) { return rig.hi.alloc(b, 16384, o); },
                [&](const amdgpu::VRAMAllocation &m) { return rig.inHi(m); },
                [&](const amdgpu::VRAMAllocation &m) { rig.hi.free(m); },
                &bad, nullptr);
            if (!ok) { freeSession(idx); return -6; }
            uint64_t vis = 0; bool a4Vis = false;
            for (unsigned a = 0; a < 6; ++a) if (rig.inVis(arena[idx][a])) { vis += arena[idx][a].size; if (a == 4u) a4Vis = true; }
            if (vis > VisibleBudget || allocatedVisible > VisibleBudget - vis) { freeSession(idx); return -7; }
            visibleOf[idx] = vis; allocatedVisible += vis;
            totalOf[idx] = bytes(l); allocatedBytes += totalOf[idx];
            sessionOutMask[idx] = openedOutMask(c, l, a4Vis, sysReady);
            if (outHandle) *outHandle = s->handle;
            return int(idx);
        }
    } sim;

    // Keep one live session in slot 0 at 100 MiB, then leave 64 MiB visible free and hammer 128 failed CREATEs on slot 1+.
    sim.rig.initShaped(115456, 115456, false); // 115,456 - 51,200 = 64,256 KiB left after session 0!
    n48v_create req4k = codecs[0]; req4k.reserved = N48V_CREATE_F_SYS_OUT;
    uint32_t h0 = 0;
    const int idx0 = sim.create(0x100000001ull, req4k, &h0);
    CHECK(idx0 == 0 && h0 == 1u);
    const uint64_t baseAlloc = sim.allocatedBytes, baseVis = sim.allocatedVisible;
    const uint64_t visFreeAfter0 = sim.rig.vis.bytes_free(), hiFreeAfter0 = sim.rig.hi.bytes_free();

    uint64_t sysAfterFirstFail = 0, gartAfterFirstFail = 0;
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        CHECK(sim.create(0x200000001ull + attempt, req4k) == -6); // allocate() fails at 64,256 KiB (< 69,936 KiB)
        if (attempt == 0) {
            sysAfterFirstFail = sim.residentSysBytes;
            gartAfterFirstFail = sim.gartBumpBytes;
        } else {
            // Zero growth across attempts 2..128!
            CHECK(sim.residentSysBytes == sysAfterFirstFail);
            CHECK(sim.gartBumpBytes == gartAfterFirstFail);
        }
        CHECK(!sim.userMapped[1] && sim.sessions.count() == 1u);
        CHECK(sim.allocatedBytes == baseAlloc && sim.allocatedVisible == baseVis);
        CHECK(sim.rig.vis.bytes_free() == visFreeAfter0 && sim.rig.hi.bytes_free() == hiFreeAfter0);
    }
    CHECK(sim.residentSysBytes <= 2ull * 48ull * MiB && sim.gartBumpBytes <= 2ull * 40ull * MiB);

    // Also test AV1, 8K HEVC, and H.264 encode when sysOpen fails to map view: rejected BEFORE touching VRAM!
    sim.freeSession(0);
    CHECK(sim.allocatedBytes == 0 && sim.allocatedVisible == 0 && sim.sessions.count() == 0u);
    sim.failSysMap = true;
    CHECK(sim.create(0x300000001ull, codecs[2]) == -4); // 8K HEVC
    CHECK(sim.create(0x300000002ull, codecs[4]) == -4); // AV1
    CHECK(sim.create(0x300000003ull, codecs[5]) == -4); // H.264 encode
    CHECK(sim.allocatedBytes == 0 && sim.allocatedVisible == 0 && sim.sessions.count() == 0u);

    // 4. Source-text pin on vcn_service_backend.inc: sysOpen runs before allocate() and freeSession deducts totalOf/visibleOf.
    const std::string be = n48test::read_file("src/amd/vcn_service_backend.inc");
    const size_t crAt = be.find("if(op==N48V_CREATE){"),
                 soAt = be.find("sysOpen(ctx,idx,l);", crAt),
                 alAt = be.find("auto rc=allocate(ctx,l,reqVis4,arena[idx],&badArena);", crAt),
                 fsAt = be.find("static void freeSession("),
                 totSub = be.find("allocatedBytes=allocatedBytes>=totalOf[idx]?allocatedBytes-totalOf[idx]:0ull;", fsAt),
                 visSub = be.find("allocatedVisible=allocatedVisible>=visibleOf[idx]?allocatedVisible-visibleOf[idx]:0ull;", fsAt);
    CHECK(crAt != std::string::npos && soAt != std::string::npos && alAt != std::string::npos && soAt < alAt);
    CHECK(fsAt != std::string::npos && totSub != std::string::npos && visSub != std::string::npos);
}

int main() {
    testUnifiedSixArenaSizes();
    testOldCounterexamples();
    test26LayoutMatrix();
    testWireFlagsAndSysOpenCleanupBounds();
    if (gFails) {
        std::printf("vcn_contract_test: %lu of %lu checks FAILED\n", gFails, gChecks);
        return 1;
    }
    std::printf("vcn_contract_test: %lu checks ok\n", gChecks);
    return 0;
}
