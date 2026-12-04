// roadmap-4k160 868 (S3a): the display model (../dml, n48dml.h) inside the driver. This file only RUNS it for the four inputs the host test pins
// (tests/dml_digests.json) and reports what came out: nothing is programmed from it yet, no register is read or written.
// Purpose: the model is double-precision arithmetic, and this is the first floating-point code of the kext; the digest of the kernel's output
// must equal the host's for every mode, every time, before any plan is taken from it.
namespace dp2e {
void *dml_alloc(unsigned long n) { void *p = IOMalloc((vm_size_t)n); if (p) bzero(p, (size_t)n); return p; }
void dml_release(void *p, unsigned long n) { IOFree(p, (vm_size_t)n); }
// The inputs of the pinned digests: the 4K at its 60 Hz base timing, the second display's mode on DisplayPort, the clocks pipe 1 really runs.
void model_streams(const Edid::DetailedTiming &t, n48dml_stream s[2], n48dml_clocks &c);
bool model_inputs(uint32_t mode, n48dml_stream s[2], n48dml_clocks &c) {
    Edid::DetailedTiming t{};
    n48dp2r::Table *fx = (n48dp2r::Table *)IOMalloc(sizeof(n48dp2r::Table));      // the FIXED table: what the pinned digests were computed for
    if (!fx) return false;
    n48dp2r::fixed_table(*fx);
    const bool have = n48dp2r::timing(*fx, mode, t);
    IOFree(fx, sizeof(n48dp2r::Table));
    if (!have) return false;
    model_streams(t, s, c);
    return true;
}
void model_streams(const Edid::DetailedTiming &t, n48dml_stream s[2], n48dml_clocks &c) {
    s[0] = n48dml_stream{ 3840u, 2160u, 4000u, 2222u, 48u, 3u, 32u, 533250u, 1u, 0u, 0u, 10u, 2u };
    s[1] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    c = n48dml_clocks{ 600000u, { 600000u, 600000u } };
}
// The model's image for a timing as the second stream (the plan callback of n48dp2m::build_modes and of the base timing). Thread context only.
// 875 (S3c step 4): THREE runs. (1) beside the 4K at its 60 Hz base timing with the clocks pipe 1 really runs: THE IMAGE, exactly the run of 869 .. 874 (so no image of an
// existing mode changes). (2) the same streams with the detile buffers the card REALLY has at that moment (192 KiB each: DET0_CTRL / DET1_CTRL 0x303): support only.
// (3) beside the 4K at its highest rate (160 Hz: DSC, two pipes of 448 KiB; display clock 750 MHz; pipe 1 still 192 KiB): support only - a timing that fits at boot but
// not once the 4K goes to 160 Hz is no mode. (Measured on the host: handing the real buffer sizes to run 1 moves only the TTU / p-state fields of some modes, never the
// delivery or prefetch timing; the images therefore stay the ones the hardware has been running.)
void model_top_streams(const Edid::DetailedTiming &t, n48dml_stream s[2], n48dml_clocks &c) {
    s[0] = n48dml_stream{ 3840u, 2160u, 3936u, 2230u, 48u, 3u, 32u, 1404370u, 1u, 1u, 1u, 10u, 3u };
    s[1] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    c = n48dml_clocks{ 750000u, { 750000u, 600000u }, { 448u, n48dp2r::kPipe1DetKb } };
}
bool model_plan(const Edid::DetailedTiming &t, n48dp2r::Image &img) {
    n48dml_stream s[2]; n48dml_clocks c{};
    model_streams(t, s, c);
    n48dml_out *o = (n48dml_out *)IOMalloc(sizeof(n48dml_out));
    if (!o) return false;
    const n48dml_mem mem = { dml_alloc, dml_release };
    int rc = n48dml_run(s, 2u, &c, &mem, o);
    ++gModelRuns;
    bool ok = rc == N48DML_OK && n48dp2r::image_from_model(o->stream[1], t, img);
    if (ok) {
        c.det_kb[0] = n48dp2r::kPipe1DetKb; c.det_kb[1] = n48dp2r::kPipe1DetKb;      // the boot state: both pipes on 192 KiB
        rc = n48dml_run(s, 2u, &c, &mem, o);
        ++gModelRuns;
        ok = rc == N48DML_OK && n48dp2r::top_ok(o->stream[1]);
    }
    if (ok) {
        model_top_streams(t, s, c);
        rc = n48dml_run(s, 2u, &c, &mem, o);
        ++gModelRuns;
        ok = rc == N48DML_OK && n48dp2r::top_ok(o->stream[1]);
    }
    if (!ok) ++gModelFails;
    IOFree(o, sizeof(n48dml_out));
    return ok;
}
}   // namespace dp2e

// 869 (S3b): the second display's mode table from the EDID `up` read. Called once per `up`, under the engine's flags.
void dp2ModesBuild() {
    using namespace dp2e;
    const uint64_t t0 = us_now();
    gModelRuns = 0; gModelFails = 0;
    if (gBaseOnly) { n48dp2r::fixed_table(gModes, gBase); N48LOG("DP2 modes: base mode only (the main display is not the qualified one): %u mode", gModes.n); return; }      // 879
    n48dp2r::Table *tb = (n48dp2r::Table *)IOMalloc(sizeof(n48dp2r::Table));
    if (!tb) { n48dp2r::fixed_table(gModes, gBase); N48LOG("DP2 modes: no memory for the table: the fixed table stays"); return; }
    n48dp2m::build_modes_base(gEdidLen >= 128u ? gEdid : nullptr, gEdidLen, gBase, gLinkKhz, model_plan, *tb, gSizes ? (uint64_t)gD1Geom.frame_bytes : 0ull);      // 919: other sizes within the plane's frame      // 873: id 1 = the base timing the pipe came up with; the display's other timings of that size follow
    gModes = *tb;
    IOFree(tb, sizeof(n48dp2r::Table));
    N48LOG("DP2 modes: %u mode(s) from the display's EDID (%u bytes), %u model run(s), %u without a plan, %llu us", gModes.n, gEdidLen, gModelRuns, gModelFails, (unsigned long long)(us_now() - t0));
    for (uint32_t i = 0; i < gModes.n; ++i) {
        const n48dp2r::Mode &m = gModes.m[i];
        N48LOG("DP2 mode %u: %ux%u %u.%03u Hz, %u kHz, total %ux%u; %s%s; image %s", m.id, m.t.hActive, m.t.vActive, m.t.refreshMilliHz() / 1000u, m.t.refreshMilliHz() % 1000u, m.t.pixelClockKHz, m.t.hTotal(), m.t.vTotal(),
               m.source == n48dp2r::kSrcBoot ? "boot mode" : m.source == n48dp2r::kSrcDetailed ? "EDID detailed timing" : m.source == n48dp2r::kSrcStandard ? "EDID standard / established timing" : "CTA video code", m.source == n48dp2r::kSrcVideoCode ? "" : "",
               m.id == 1u ? "captured at the first change" : m.proven ? (m.agrees ? "proven row (the model agrees)" : "proven row (the model DISAGREES or has no plan)") : "from the model");
    }
}

void dp2ModelRun(uint32_t mode, struct ::Navi48Dp2Report *out) {
    using namespace dp2e;
    n48dml_stream s[2]; n48dml_clocks c{};
    out->stage = 80; out->model_bytes = (uint32_t)n48dml_bytes();
    if (!model_inputs(mode, s, c)) { out->rc = N48DP2_BAD_ARG; out->reason = 80; return; }
    n48dml_out *o = (n48dml_out *)IOMalloc(sizeof(n48dml_out));
    if (!o) { out->rc = N48DP2_STATE; out->reason = 81; return; }
    const n48dml_mem mem = { dml_alloc, dml_release };
    const uint64_t t0 = us_now();
    const int rc = n48dml_run(s, 2u, &c, &mem, o);
    out->model_us = (uint32_t)(us_now() - t0);
    out->model_rc = (uint32_t)rc; out->model_digest = n48dml_digest(o);
    const n48dml_stream_out &q = o->stream[1]; const n48dml_pipe &p = q.pipe[0];
    const uint32_t v[16] = { q.vstartup_lines, q.vupdate_offset_pixels, q.vupdate_width_pixels, q.vready_offset_pixels, q.pstate_keepout_start_lines, p.det_size, p.refcyc_per_htotal, p.refcyc_x_after_scaler,
                             p.min_ttu_vblank, p.dst_y_prefetch, p.qos_level_high_wm, p.refcyc_per_req_delivery_l, o->dispclk_khz, o->dcfclk_khz, o->deepsleep_dcfclk_khz, o->wm_urgent };
    for (unsigned i = 0; i < 16; ++i) out->model_vals[i] = v[i];
    IOFree(o, sizeof(n48dml_out));
    out->rc = rc == N48DML_OK ? (uint32_t)N48DP2_OK : (uint32_t)N48DP2_RATE; out->reason = rc == N48DML_OK ? 0u : 82u; out->value = (uint32_t)rc;
    out->us = out->model_us;
    N48LOG("DP2 model: mode %u -> rc %d, digest %u, %u us, %u bytes; VSTARTUP %u VUPDATE %u + %u VREADY %u, refcyc_per_htotal %u, x_after_scaler %u, min_ttu_vblank %u", mode, rc, out->model_digest, out->model_us, out->model_bytes,
           v[0], v[1], v[2], v[3], v[6], v[7], v[8]);
}
