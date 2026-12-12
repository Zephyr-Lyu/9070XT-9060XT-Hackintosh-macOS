// End-to-end host unit tests for dynamic 4K ODM 2:1 + DSC overlay builder,
// real AMD DML 2.1 integration, and actual dcn41 C executors (modeset, stream,
// profile60, secondary boot totals, cursor). Zero hardware IO.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <map>

extern "C" {
#include "../../../dml/n48dml.h"
#include "../../../dcn41/dcn41_dp_dyn_profile.h"
#include "../../../dcn41/dcn41_dp_secondary.h"
#include "../../../dcn41/dcn41_dp_profile60.h"
#include "../../../dcn41/dcn41_dp160_modeset.h"
#include "../../../dcn41/dcn41_dp160_modeset_profile.h"
#include "../../../dcn41/dcn41_dp_stream.h"
#include "../../../dcn41/dcn41_dp_cursor.h"
}

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

static void *test_alloc(unsigned long bytes) { return std::calloc(1, bytes); }
static void test_release(void *p, unsigned long) { std::free(p); }

static bool run_dml(const dcn41_dp_dyn_timing &t, bool odm2, bool dsc, uint32_t bpc, uint32_t hbr,
                    bool withHdmi, uint32_t dispKhz, uint32_t dppKhz, uint32_t det0Kb, n48dml_out &out) {
    n48dml_stream s[2]{};
    s[0] = n48dml_stream{ t.h_active, t.v_active, t.h_total, t.v_total, t.h_front, t.v_front, t.h_sync, t.pixel_khz,
                          1u, dsc ? 1u : 0u, odm2 ? 1u : 0u, bpc, hbr };
    if (withHdmi) {
        s[1] = n48dml_stream{ 1920u, 1080u, 2080u, 1136u, 48u, 3u, 32u, 389880u, 0u, 0u, 0u, 8u, 0u };
    }
    const n48dml_clocks c{ dispKhz, { dppKhz, withHdmi ? 392470u : 0u }, { det0Kb, withHdmi ? 320u : 0u } };
    const n48dml_mem mem{ test_alloc, test_release };
    std::memset(&out, 0, sizeof(out));
    return n48dml_run(s, withHdmi ? 2u : 1u, &c, &mem, &out) == N48DML_OK && out.supported && out.programmed;
}

// Synthetic register bank for testing dcn41_dp160_modeset_run + dcn41_dp_stream_* directly.
struct RegBank {
    std::map<uint64_t, uint32_t> regs;
    struct WriteRec { unsigned seg; uint32_t off; uint32_t val; };
    std::vector<WriteRec> writes;
    uint64_t t = 1000;
    static uint64_t key(unsigned seg, uint32_t off) { return (uint64_t(seg) << 32) | off; }
    uint32_t get(unsigned seg, uint32_t off) const {
        auto it = regs.find(key(seg, off));
        return it == regs.end() ? 0u : it->second;
    }
    void set(unsigned seg, uint32_t off, uint32_t v) { regs[key(seg, off)] = v; }
};

static bool rb_read(void *ctx, uint32_t seg, uint32_t off, uint32_t *out) {
    auto *b = static_cast<RegBank *>(ctx);
    *out = b->get(seg, off);
    return true;
}
static bool rb_write(void *ctx, uint32_t seg, uint32_t off, uint32_t v) {
    auto *b = static_cast<RegBank *>(ctx);
    if (seg == 2u && off == 0x1b89u) v = (v & ~0x100u) | ((v & 1u) ? 0x100u : 0u); // OTG0 lock status
    if (seg == 2u && (off == 0x4bbu || off == 0x4bdu || off == 0x4beu)) v = (v & ~0x1f00u) | ((v & 0x1fu) << 8);
    b->set(seg, off, v);
    if (seg == 2u && off == 0x1b43u) {
        const uint32_t cur = b->get(2u, 0x1b84u);
        b->set(2u, 0x1b84u, (cur & ~0x10000u) | ((v & 1u) ? 0x10000u : 0u)); // OTG0 clock active
    }
    b->writes.push_back({seg, off, v});
    return true;
}
static bool rb_wait(void *ctx, uint32_t us) { static_cast<RegBank *>(ctx)->t += us; return true; }
static uint64_t rb_now(void *ctx) { return ++static_cast<RegBank *>(ctx)->t; }
static bool rb_guard(void *, enum dcn41_dp_modeset_stage) { return true; }

static bool st_read(void *ctx, uint32_t off, uint32_t *out) {
    auto *b = static_cast<RegBank *>(ctx);
    *out = b->get(2u, off);
    return true;
}
static bool st_write(void *ctx, uint32_t off, uint32_t v) {
    auto *b = static_cast<RegBank *>(ctx);
    // Simulate hardware status bits for stream/FIFO/FEC/VPG polls.
    if (off == 0x2246u) v = (v & ~0x10000u) | ((v & 1u) ? 0x10000u : 0u);     // DP_VID_STREAM_STATUS mirrors enable
    if (off == 0x21bfu) v = (v & ~0x100000u) | ((v & 2u) ? 0x100000u : 0u);   // DIG_FIFO_RESET_DONE mirrors RESET
    if (off == 0x2251u && (v & 0x10u)) v |= 0x40u;                             // DPHY_FEC_ACTIVE_STATUS mirrors DPHY_FEC_EN
    if (off == 0x2191u) v &= ~0x100u;                                          // VPG_GSP_MEM_PWR_STATE clears on wake
    b->set(2u, off, v);
    b->writes.push_back({2u, off, v});
    return true;
}
static bool st_aux_rd(void *, uint32_t addr, uint8_t *out, unsigned n) {
    std::memset(out, 0, n);
    if (addr == 0x202u && n == 3u) { out[0] = 0x77; out[1] = 0x77; out[2] = 0x01; } // 4-lane CR/EQ + interlane align
    if (addr == 0x160u && n == 1u) out[0] = 1u;        // DPCD DSC_ENABLE readback
    if (addr == 0x280u && n == 1u) out[0] = 1u;        // DPCD FEC_STATUS decode enable detected
    return true;
}
static bool st_aux_wr(void *, uint32_t, const uint8_t *, unsigned) { return true; }
static bool st_guard(void *) { return true; }

int main() {
    // 1. P275MV MAX exact timings from EDID/CTA/DisplayID.
    const dcn41_dp_dyn_timing p275_60  { 3840, 2160, 4400, 2250, 176, 88, 6, 10,  594000, false, true };
    const dcn41_dp_dyn_timing p275_120 { 3840, 2160, 4400, 2250, 176, 88, 8, 10, 1188000, false, false };
    const dcn41_dp_dyn_timing p275_144 { 3840, 2160, 4000, 2215,  48, 32, 3,  5, 1275830, false, true };
    const dcn41_dp_dyn_timing p275_160 { 3840, 2160, 4000, 2205,  48, 32, 3,  5, 1411200, false, true };
    const dcn41_dp_dyn_timing p275_165 { 3840, 2160, 4000, 2205,  48, 32, 3,  5, 1455300, false, true };
    const dcn41_dp_dyn_timing p275_170 { 3840, 2160, 4000, 2205,  48, 32, 3,  5, 1499400, false, true };

    // 2. Single-pipe 4K60 promote overlay (solo 620.689 MHz + 750 MHz).
    {
        n48dml_out dml{};
        CHECK(run_dml(p275_60, false, false, 8u, 2u, false, 620689u, 600000u, 192u, dml));
        dcn41_dp_promote60_overlay ov60{};
        CHECK(dcn41_dp_promote60_build(&p275_60, &dml, &ov60));
        CHECK(ov60.valid && ov60.htotal_m1 == 4399u && ov60.vtotal_m1 == 2249u);
        CHECK(ov60.msa[0] == 0x113008cau && ov60.msa[1] == 0x01800054u &&
              ov60.msa[2] == 0x0058800au && ov60.msa[3] == 0x0f000870u);
        uint32_t v = 0;
        CHECK(dcn41_dp_promote60_lookup(&ov60, 1u, 0x0081u, 0xffffffffu, &v) && v == 0x2367b880u);
        CHECK(dcn41_dp_promote60_lookup(&ov60, 1u, 0x006fu, 0x0000001eu, &v) && v == 0x00u);
        CHECK(dcn41_dp_promote60_lookup(&ov60, 2u, 0x1b3au, 0x00000001u, &v) && v == 1u);
        CHECK(!dcn41_dp_promote60_lookup(&ov60, 2u, 0x0530u, 0x80000000u, &v)); // bit 31 never overridden
        CHECK(dcn41_dp_promote60_lookup(&ov60, 2u, 0x0530u, 0x7fff7fffu, &v) && (v >> 16) == 0x08c4u);
    }

    // 3. ODM 2:1 + DSC overlays across all 5 high-refresh modes (solo & paired) + DTO INT + vid_n_interval.
    struct Case {
        const dcn41_dp_dyn_timing *t;
        uint32_t dispKhz, dppKhz;
        uint8_t expectInt, expectInterval;
        uint32_t expectPhase, expectVidM, expectMsa1, expectMsa2, expectMsa3;
    };
    const Case cases[] = {
        { &p275_120, 720000u, 705882u, 1u, 1u, 0x1be51d00u, 48060u, 0x113008cau, 0x01800052u, 0x0058000au },
        { &p275_144, 720000u, 705882u, 1u, 1u, 0x21214af0u, 51613u, 0x0fa008a7u, 0x00700034u, 0x00208005u },
        { &p275_160, 720000u, 708700u, 1u, 1u, 0x2932e000u, 57089u, 0x0fa0089du, 0x0070002au, 0x00208005u },
        { &p275_165, 750000u, 732400u, 2u, 2u, 0x00e975a0u, 58873u, 0x0fa0089du, 0x0070002au, 0x00208005u },
        { &p275_170, 782608u, 755000u, 2u, 2u, 0x038a5f40u, 60657u, 0x0fa0089du, 0x0070002au, 0x00208005u },
    };

    dcn41_dp_dyn_overlay ov170{};
    dcn41_dp_stream_target st170{}, st120{};
    for (unsigned idx = 0; idx < sizeof(cases) / sizeof(cases[0]); ++idx) {
        const auto &c = cases[idx];
        for (int paired = 0; paired <= 1; ++paired) {
            n48dml_out dml{};
            CHECK(run_dml(*c.t, true, true, 10u, 3u, paired != 0, c.dispKhz, c.dppKhz, 448u, dml));
            dcn41_dp_dyn_overlay ov{};
            dcn41_dp_stream_target st{};
            CHECK(dcn41_dp_dyn_build(c.t, &dml, 720000000u, 810000u, &ov, &st));
            CHECK(dcn41_dp_dyn_valid(&ov));
            CHECK(ov.dp_dto_int == c.expectInt);
            CHECK(ov.dp_dto_phase == c.expectPhase);
            CHECK(ov.dp_dto_modulo == 720000000u);
            CHECK(st.valid && st.vid_m == c.expectVidM && st.vid_n == 32768u);
            CHECK(st.vid_n_interval == c.expectInterval);
            CHECK((((uint32_t)st.msa_htotal << 16) | st.msa_vtotal) == c.expectMsa1);
            CHECK((((uint32_t)st.msa_hstart << 16) | st.msa_vstart) == c.expectMsa2);
            const uint32_t msa3 = ((uint32_t)st.msa_hsync << 16) | (st.msa_hsync_neg ? 0x80000000u : 0u) |
                                  st.msa_vsync | (st.msa_vsync_neg ? 0x8000u : 0u);
            CHECK(msa3 == c.expectMsa3);

            // Key collision safety: stage 5 mask 0x100 on 0x1b3a and stage 9 mask 0x80000000 on 0x530 MUST NOT match.
            uint32_t val = 0;
            CHECK(dcn41_dp_dyn_lookup(&ov, 3u, 2u, 0x1b3au, 0x00000001u, &val) && val == (c.t->v_sync_neg ? 1u : 0u));
            CHECK(!dcn41_dp_dyn_lookup(&ov, 5u, 2u, 0x1b3au, 0x00000100u, &val));
            CHECK(dcn41_dp_dyn_lookup(&ov, 9u, 2u, 0x0530u, 0x7fff7fffu, &val));
            CHECK(!dcn41_dp_dyn_lookup(&ov, 9u, 2u, 0x0530u, 0x80000000u, &val));
            CHECK(!dcn41_dp_dyn_lookup(&ov, 1u, 2u, 0x0530u, 0x80000000u, &val));
            CHECK(dcn41_dp_dyn_lookup(&ov, 4u, 1u, 0x006fu, 0x0000001eu, &val) && val == (uint32_t(c.expectInt) << 1));

            if (paired == 0 && idx == 0) st120 = st;
            if (paired == 0 && idx == 4) { ov170 = ov; st170 = st; }
        }
    }

    // 4. Exercise real dcn41_dp160_modeset_run() with ov170 attached (and fail-closed on invalid overlay).
    {
        dcn41_dp_set_no_secondary(true);
        dcn41_dp_set_boot_timing(4399u, 2249u);

        // Fail-closed: non-NULL invalid overlay must refuse before writing anything.
        {
            RegBank rb;
            dcn41_dp_dyn_overlay bad{};
            bad.valid = false;
            dcn41_dp_modeset ms{};
            ms.io = { &rb, rb_read, rb_write, rb_wait, rb_now, rb_guard };
            ms.qualifications = DCN41_DP_MS_Q_PROGRAM;
            ms.earned_qualifications = DCN41_DP_MS_Q_PREFLIGHT;
            ms.preflight_done = true;
            ms.surface_mc = 0x8000000000ull;
            ms.allocation_bytes = 3840ull * 2160ull * 4ull;
            ms.overlay = &bad;
            CHECK(!dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_BLANK));
            CHECK(rb.writes.empty() && !ms.mutation_attempted);
        }

        // Valid ov170 execution through stage 0..10 with P275MV MAX 4399x2249 boot preflight totals,
        // plus precheck/precheck_all verification AND full capture -> ov170 -> restore60 round-trip.
        {
            RegBank rb;
            for (unsigned i = 0; i < DCN41_DP_MS_CHECKS_COUNT; ++i) {
                const auto &c = dcn41_dp_ms_checks[i];
                const uint32_t cur = rb.get(c.segment, c.offset);
                rb.set(c.segment, c.offset, (cur & ~c.mask) | (c.value & c.mask));
            }
            // Seed P275MV MAX 4K60 boot state (4400x2250 @ 594 MHz, INT=0, DET0=3, VTG0 enabled).
            rb.set(1u, 0x006fu, 0x00000000u);        // DPDTO0_INT = 0 (594 MHz < 720 MHz)
            rb.set(1u, 0x0081u, 0x2367b880u);        // 594,000,000 Hz phase
            rb.set(1u, 0x0082u, 720000000u);         // DPREFCLK modulo
            rb.set(2u, 0x1b2au, 4399u);              // H_TOTAL - 1
            rb.set(2u, 0x1b2bu, 0x01801080u);        // H_BLANK_START_END (384, 4224)
            rb.set(2u, 0x1b2cu, 0x00580000u);        // H_SYNC_A (88)
            rb.set(2u, 0x1b2du, 0x00000000u);        // H_SYNC +
            rb.set(2u, 0x1b2fu, 2249u);              // V_TOTAL - 1
            rb.set(2u, 0x1b38u, 0x005408c4u);        // V_BLANK_START_END (84, 2244)
            rb.set(2u, 0x1b39u, 0x000a0000u);        // V_SYNC_A (10)
            rb.set(2u, 0x1b3au, 0x00000001u);        // V_SYNC -
            rb.set(2u, 0x0530u, 0x88c40001u);        // VTG0_CONTROL (enabled + 4K60 v_blank_start/fp2)
            rb.set(2u, 0x04bbu, 0x00000303u);        // DET0 current=3 req=3
            rb.set(2u, 0x5f4u, rb.get(2u, 0x5f4u) | 0x00000002u); // HUBP0 blank status

            // 4a. Real precheck & precheck_all against 4399x2249 vs 3999x2221 register banks.
            {
                dcn41_dp_ms_precheck pc{};
                dcn41_dp_ms_precheck all[8]{};
                dcn41_dp_set_boot_timing(4399u, 2249u);
                CHECK(dcn41_dp160_modeset_precheck(&rb, rb_read, &pc) == -1);
                CHECK(dcn41_dp160_modeset_precheck_all(&rb, rb_read, all, 8u) == 0u);

                // Resetting dynamic boot totals back to 0 must reject 4399x2249 on exactly 0x1b2a and 0x1b2f.
                dcn41_dp_set_boot_timing(0u, 0u);
                CHECK(dcn41_dp160_modeset_precheck(&rb, rb_read, &pc) >= 0);
                CHECK(pc.offset == 0x1b2au && pc.expected == 3999u && pc.observed == 4399u);
                const unsigned nfail = dcn41_dp160_modeset_precheck_all(&rb, rb_read, all, 8u);
                CHECK(nfail == 2u && all[0].offset == 0x1b2au && all[1].offset == 0x1b2fu && all[1].expected == 2221u);

                // ASUS 3999x2221 bank must pass with boot totals = 0 and fail when armed to 4399x2249.
                RegBank asusRb = rb;
                asusRb.set(2u, 0x1b2au, 3999u);
                asusRb.set(2u, 0x1b2fu, 2221u);
                CHECK(dcn41_dp160_modeset_precheck(&asusRb, rb_read, &pc) == -1);
                CHECK(dcn41_dp160_modeset_precheck_all(&asusRb, rb_read, all, 8u) == 0u);
                dcn41_dp_set_boot_timing(4399u, 2249u);
                CHECK(dcn41_dp160_modeset_precheck_all(&asusRb, rb_read, all, 8u) == 2u);
            }

            dcn41_dp_modeset ms{};
            ms.io = { &rb, rb_read, rb_write, rb_wait, rb_now, rb_guard };
            ms.qualifications = DCN41_DP_MS_Q_PROGRAM;
            ms.surface_mc = 0x8000000000ull;
            ms.allocation_bytes = 3840ull * 2160ull * 4ull;
            ms.overlay = &ov170;

            // 4b. Capture pre-mutation 4K60 snapshot before running ov170.
            dcn41_dp_modeset_snapshot snap{};
            CHECK(dcn41_dp160_modeset_capture(&ms, &snap) && snap.valid);

            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_BLANK));
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_STOP));
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_DET));
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_TIMING));
            CHECK(rb.get(2u, 0x1b2au) == 3999u);
            CHECK(rb.get(2u, 0x1b2fu) == 2204u);
            CHECK((rb.get(2u, 0x1b3au) & 1u) == 1u);

            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_ODM));
            CHECK(rb.get(1u, 0x006fu) == 0x04u);        // DPDTO0_INT = 2 (1499.4 MHz > 1440 MHz)
            CHECK(rb.get(1u, 0x0081u) == 0x038a5f40u);  // 1499.4 MHz % 720 MHz
            CHECK(rb.get(1u, 0x0082u) == 720000000u);   // DPREFCLK modulo unchanged
            CHECK((rb.get(1u, 0x0068u) & 7u) == 4u);    // DTBCLK_P0 stays DPREFCLK
            CHECK((rb.get(2u, 0x1b2eu) & 3u) == 1u);    // H_TIMING_DIV_BY2 unchanged

            // Stage 5 must NOT get its 0x1b3a mask 0x100 clobbered by stage 3's 0x1b3a mask 0x1 entry.
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_DSC));
            CHECK((rb.get(2u, 0x1b3au) & 0x101u) == 0x001u);

            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_FRONTEND));
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_SECONDARY_SYNC));
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_DLG));
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_START_TG));
            // Stage 9 must write BOTH VTG0 timing fields AND bit 31 enable (never clobbering bit 31).
            CHECK((rb.get(2u, 0x0530u) & 0x80000000u) == 0x80000000u);
            CHECK((rb.get(2u, 0x0530u) & 0x7fff0000u) == (0x089au << 16));
            CHECK(dcn41_dp160_modeset_run(&ms, DCN41_DP_MS_UNBLANK));

            // 4c. Full restore60 rollback from ov170 (170 Hz, INT=2, 4000x2205) back to P275MV MAX 4K60 (4400x2250, 594 MHz, INT=0).
            rb.set(2u, 0x5f4u, rb.get(2u, 0x5f4u) | 0x00000002u); // HUBP0 blank status for restore60 stage 0 poll
            dcn41_dp_restore60 r60{};
            r60.io = { &rb, rb_read, rb_write, rb_wait, rb_now, rb_guard };
            r60.snap = &snap;
            for (unsigned stg = 0u; stg < DCN41_DP_MS_STAGE_COUNT; ++stg) {
                CHECK(dcn41_dp160_restore60_run(&r60, (enum dcn41_dp_modeset_stage)stg));
            }
            CHECK((rb.get(1u, 0x006fu) & 0x1eu) == 0x00u);
            CHECK(rb.get(1u, 0x0081u) == 0x2367b880u);
            CHECK(rb.get(1u, 0x0082u) == 720000000u);
            CHECK((rb.get(2u, 0x1b2au) & 0x7fffu) == 4399u);
            CHECK((rb.get(2u, 0x1b2bu) & 0x7fff7fffu) == 0x01801080u);
            CHECK((rb.get(2u, 0x1b2cu) & 0x7fff7fffu) == 0x00580000u);
            CHECK((rb.get(2u, 0x1b2du) & 1u) == 0u);
            CHECK((rb.get(2u, 0x1b2fu) & 0x7fffu) == 2249u);
            CHECK((rb.get(2u, 0x1b38u) & 0x7fff7fffu) == 0x005408c4u);
            CHECK((rb.get(2u, 0x1b39u) & 0x7fff7fffu) == 0x000a0000u);
            CHECK((rb.get(2u, 0x1b3au) & 1u) == 1u);
            CHECK(rb.get(2u, 0x0530u) == 0x88c40001u);
            CHECK((rb.get(2u, 0x04bbu) & 0x1f1fu) == 0x0303u);

            dcn41_dp_set_boot_timing(0u, 0u);
            dcn41_dp_set_no_secondary(false);
        }
    }

    // 5. Exercise real dcn41_dp_stream_* with st170 (vid_n_interval == 2 -> 4 px/cyc) vs st120 (== 1 -> 2 px/cyc).
    {
        auto run_stream = [](const dcn41_dp_stream_target &tgt, uint32_t &vidTimingOut, uint32_t &fifo0Out, uint32_t &vidMOut, uint32_t &msa1Out) {
            RegBank rb;
            rb.set(2u, 0x21b7u, 0u);       // DIG1_DIG_FE_CNTL (OTG0)
            rb.set(2u, 0x2251u, 0x20u);    // DPHY_FEC_READY_SHADOW set, FEC_EN clear
            dcn41_dp_stream s{};
            s.io = { &rb, st_read, st_write, st_aux_rd, st_aux_wr, rb_wait, st_guard };
            s.qualified = true;
            s.target_hz = 170u;
            s.custom_target = &tgt;
            CHECK(dcn41_dp_stream_pattern(&s, 1u));
            CHECK(dcn41_dp_stream_finish_training(&s, true));
            CHECK(dcn41_dp_stream_attributes(&s));
            CHECK(dcn41_dp_stream_pps_enable(&s));
            CHECK(dcn41_dp_stream_unblank(&s));
            vidTimingOut = rb.get(2u, 0x224au); // DP1_DP_VID_TIMING
            fifo0Out = rb.get(2u, 0x21bfu);     // DIG1_DIG_FIFO_CTRL0
            vidMOut = rb.get(2u, 0x224cu);      // DP1_DP_VID_M
            msa1Out = rb.get(2u, 0x2286u);      // DP1_DP_MSA_TIMING_PARAM1
        };
        uint32_t vt170 = 0, fifo170 = 0, vm170 = 0, msa1_170 = 0;
        run_stream(st170, vt170, fifo170, vm170, msa1_170);
        CHECK(((vt170 >> 14) & 3u) == 2u);   // DP_VID_N_INTERVAL = 2 (4 px/cyc for 1499.4 MHz > 1440 MHz)
        CHECK(((fifo170 >> 8) & 3u) == 2u);  // DIG_FIFO_OUTPUT_PIXEL_PER_CYCLE = 2
        CHECK(vm170 == 60657u);
        CHECK(msa1_170 == 0x0fa0089du);

        uint32_t vt120 = 0, fifo120 = 0, vm120 = 0, msa1_120 = 0;
        run_stream(st120, vt120, fifo120, vm120, msa1_120);
        CHECK(((vt120 >> 14) & 3u) == 1u);   // DP_VID_N_INTERVAL = 1 (2 px/cyc for 1188 MHz)
        CHECK(((fifo120 >> 8) & 3u) == 1u);  // DIG_FIFO_OUTPUT_PIXEL_PER_CYCLE = 1
        CHECK(vm120 == 48060u);
        CHECK(msa1_120 == 0x113008cau);
    }

    // 6. dcn41_dp_profile60_check: both ASUS 533250 (default 0) and P275MV MAX 594000 (HBR2 & HBR3).
    {
        auto fill_p60 = [](uint32_t pixKhz, uint32_t ht, uint32_t vt, uint32_t linkKhz, bool setExpected) {
            dcn41_dp_profile60 p{};
            if (setExpected) { p.expected_pixel_khz = pixKhz; p.expected_htotal = uint16_t(ht); p.expected_vtotal = uint16_t(vt); }
            p.value[DCN41_DP_P60_FIFO_CTRL0] = 0x07u;
            p.value[DCN41_DP_P60_LINK_CNTL] = 0x10u; // DP_LINK_TRAINING_COMPLETE
            p.value[DCN41_DP_P60_PIXEL_FORMAT] = 0x200u;
            p.value[DCN41_DP_P60_CONFIG] = 3u;
            p.value[DCN41_DP_P60_VID_STREAM_CNTL] = 0x10001u;
            p.value[DCN41_DP_P60_VID_TIMING] = 0x100u; // DP_VID_M_N_GEN_EN
            p.value[DCN41_DP_P60_VID_N] = 32768u;
            p.value[DCN41_DP_P60_VID_M] = (uint32_t)(((uint64_t)pixKhz * 32768ull + linkKhz / 2u) / linkKhz);
            p.value[DCN41_DP_P60_LINK_FRAMING_CNTL] = 0x10002000u; // enhanced frame + idle BS 0x2000
            p.value[DCN41_DP_P60_MSA_TIMING_PARAM1] = (ht << 16) | vt;
            p.value[DCN41_DP_P60_MSA_TIMING_PARAM4] = (3840u << 16) | 2160u;
            p.value[DCN41_DP_P60_DPHY_CNTL] = 0u;
            return p;
        };
        dcn41_dp_profile60 asus = fill_p60(533250u, 4000u, 2222u, 540000u, false);
        CHECK(dcn41_dp_profile60_check(&asus) && asus.link_khz == 540000u);

        dcn41_dp_profile60 p275_hbr2 = fill_p60(594000u, 4400u, 2250u, 540000u, true);
        CHECK(dcn41_dp_profile60_check(&p275_hbr2) && p275_hbr2.link_khz == 540000u);

        dcn41_dp_profile60 p275_hbr3 = fill_p60(594000u, 4400u, 2250u, 810000u, true);
        CHECK(dcn41_dp_profile60_check(&p275_hbr3) && p275_hbr3.link_khz == 810000u);

        // Wrong expected totals must fail.
        dcn41_dp_profile60 bad = fill_p60(594000u, 4400u, 2250u, 540000u, false);
        CHECK(!dcn41_dp_profile60_check(&bad));
    }

    // 7. dcn41_dp_cursor_restore_single accepts 533250 and 594000 kHz, rejects out-of-range clocks.
    {
        auto cur_ok = [](uint32_t pixKhz) {
            RegBank rb;
            // Pre-populate DCCG/DCHUB/HUBP0 cursor registers so restore_single passes pre-check.
            rb.set(1u, 0x7bu, 0x120264u);
            rb.set(1u, 0x70u, 0x1186a0u);
            rb.set(2u, 0x527u, 0x1002u);
            rb.set(2u, 0x5f4u, 0x00000000u); // HUBP0 unblanked
            rb.set(2u, 0x888u, 0x00000008u); // HUBP3 unused/disabled
            rb.set(2u, 0x679u, 0u); rb.set(2u, 0xcf1u, 0x20u);
            dcn41_dp_cursor_single cs{};
            dcn41_dp_cursor_io io{ &rb, rb_read, rb_write, st_guard, [](void *, uint32_t) {} };
            dcn41_dp_cursor_image img{ 0x8000100000ull, 100u, 100u, 64u, 64u, true };
            return dcn41_dp_cursor_restore_single(&cs, &io, &img, 0x20u, pixKhz, 1000000ull);
        };
        CHECK(cur_ok(533250u));
        CHECK(cur_ok(594000u));
        CHECK(!cur_ok(499999u));
        CHECK(!cur_ok(650001u));
    }

    // 8. VCN55 dp4k dynamic overlay timing extraction (htotal_m1, vtotal_m1, OTG0 VSTARTUP 0x1b85) across 120..170 Hz.
    {
        auto extract_vcn_timing = [](const dcn41_dp_dyn_overlay &ov, uint32_t &htM1, uint32_t &vtM1, uint32_t &vs) {
            for (uint8_t i = 0u; i < ov.count; ++i) {
                if (ov.entries[i].segment == 2u && ov.entries[i].offset == 0x1b85u) {
                    htM1 = ov.htotal_m1; vtM1 = ov.vtotal_m1; vs = ov.entries[i].value & 0x3ffu;
                    return ov.valid && vs != 0u;
                }
            }
            return false;
        };
        for (const auto &c : cases) {
            n48dml_out dml{};
            CHECK(run_dml(*c.t, true, true, 10u, 3u, false, c.dispKhz, c.dppKhz, 448u, dml));
            dcn41_dp_dyn_overlay ov{};
            CHECK(dcn41_dp_dyn_build(c.t, &dml, 720000000u, 810000u, &ov, nullptr));
            uint32_t eh = 0, ev = 0, es = 0;
            CHECK(extract_vcn_timing(ov, eh, ev, es));
            CHECK(eh == c.t->h_total - 1u && ev == c.t->v_total - 1u && es == dml.stream[0].vstartup_lines);
        }
        uint32_t eh170 = 0, ev170 = 0, es170 = 0;
        CHECK(extract_vcn_timing(ov170, eh170, ev170, es170) && eh170 == 3999u && ev170 == 2204u && es170 > 0u);
    }

    std::printf("dyn_profile_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
