/* SPDX-License-Identifier: MIT
 * roadmap-4k160 868 (S3a): n48dml.h over AMD's DML 2.1 (vendor/). The set-up is the reference runner's (c3/md/model/runner2.c), which reproduces
 * the earlier reference results byte for byte: project dcn4x stage 2, the DCN 4.01 bounding box with this card's clock table and reference clocks
 * (n48dml_card.h), SubVP / DRR / FAMS2 / dynamic ODM off, one 4:4:4 32-bit linear plane per stream, unity scaling. */
#include "os_types.h"
#include "dml_top.h"
#include "dml2_internal_shared_types.h"
#include "bounding_boxes/dcn4_soc_bb.h"
#include "n48dml_card.h"
#include "n48dml.h"

static void plane(struct dml2_plane_parameters *p, unsigned i, unsigned w, unsigned h) {
    p->stream_index = i; p->pixel_format = dml2_444_32; p->surface.tiling = dml2_sw_linear;
    p->surface.plane0.pitch = w; p->surface.plane0.width = w; p->surface.plane0.height = h;
    p->composition.viewport.stationary = true;
    p->composition.viewport.plane0.width = w; p->composition.viewport.plane0.height = h;
    p->composition.scaler_info.plane0.h_ratio = 1; p->composition.scaler_info.plane0.v_ratio = 1;
    p->composition.scaler_info.plane0.h_taps = 1; p->composition.scaler_info.plane0.v_taps = 1;
    /* DC's normal plane mapper initializes both scaler channels to unity, even for an RGB surface without a chroma component */
    p->composition.scaler_info.plane1.h_ratio = 1; p->composition.scaler_info.plane1.v_ratio = 1;
    p->composition.scaler_info.plane1.h_taps = 1; p->composition.scaler_info.plane1.v_taps = 1;
    p->composition.scaler_info.rect_out_width = w; p->composition.rect_out_height_spans_vactive = true;
    p->overrides.gpuvm_min_page_size_kbytes = 256; p->overrides.hostvm_min_page_size_kbytes = 4;
}
static void stream(struct dml2_stream_parameters *s, const struct n48dml_stream *in) {
    s->timing.h_total = in->htotal; s->timing.v_total = in->vtotal;
    s->timing.h_active = in->width; s->timing.v_active = in->height;
    s->timing.h_front_porch = in->hfront; s->timing.v_front_porch = in->vfront;
    s->timing.h_sync_width = in->hsync;
    s->timing.h_blank_end = in->htotal - in->hfront - in->width;
    s->timing.v_blank_end = in->vtotal - in->vfront - in->height;
    s->timing.vblank_nom = in->vtotal - in->height;
    s->timing.pixel_clock_khz = in->clock_khz; s->timing.bpc = in->bpc;
    s->timing.dsc.enable = in->dsc ? dml2_dsc_enable : dml2_dsc_disable;
    s->timing.dsc.dsc_compressed_bpp_x16 = in->dsc ? 256 : 0;
    s->timing.dsc.overrides.num_slices = in->dsc ? 8 : 0;
    s->output.output_format = dml2_444; s->output.output_encoder = in->dp ? dml2_dp : dml2_hdmi;
    s->output.output_dp_lane_count = 4; s->output.output_dp_link_rate = !in->dp ? dml2_dp_rate_na : in->hbr == 3 ? dml2_dp_rate_hbr3 : dml2_dp_rate_hbr2;
    s->output.validate_output = true;
    s->overrides.odm_mode = in->odm2 ? dml2_odm_mode_combine_2to1 : dml2_odm_mode_bypass;
    s->overrides.disable_dynamic_odm = true; s->overrides.disable_subvp = true;
}
/* What the output can carry, judged BEFORE the model runs (the model itself would quietly lower the colour depth, and far outside any real link
 * its arithmetic leaves the range of its own integers): DisplayPort 8b/10b, four lanes, RGB at the stream's depth (or DSC at 16 bits per pixel);
 * HDMI TMDS up to 600 MHz; one pipe up to 1200 MHz of pixel clock, two (ODM 2:1) up to 2400 MHz. */
static bool carried(const struct n48dml_stream *s) {
    const uint64_t kbps = (uint64_t)s->clock_khz * (s->dsc ? 16u : 3u * s->bpc);
    const uint64_t link = (s->hbr == 3 ? 810000ull : 540000ull) * 4ull * 8ull;              /* symbol clock x lanes x 8 payload bits of every 10 */
    if (s->dp ? (s->hbr != 2 && s->hbr != 3) || kbps > link : s->clock_khz > 600000u || s->dsc) return false;
    return s->clock_khz <= (s->odm2 ? 2400000u : 1200000u) && (s->odm2 || s->width <= 4096u);
}
static bool sane(const struct n48dml_stream *s) {
    return carried(s) && s->width >= 640 && s->width <= 7680 && s->height >= 480 && s->height <= 4320 && s->htotal > s->width + s->hfront && s->vtotal > s->height + s->vfront &&
           s->htotal <= 16384 && s->vtotal <= 16384 && s->hsync > 0 && s->hfront + s->hsync < s->htotal - s->width && s->clock_khz >= 20000 && s->clock_khz <= 2400000 &&
           (s->bpc == 8 || s->bpc == 10) && s->dp <= 1 && s->dsc <= 1 && s->odm2 <= 1;
}
unsigned long n48dml_bytes(void) {
    return sizeof(struct dml2_instance) + sizeof(struct dml2_initialize_instance_in_out) + sizeof(struct dml2_display_cfg) + sizeof(struct dml2_display_cfg_programming);
}
uint32_t n48dml_digest(const struct n48dml_out *out) {
    const uint32_t *w = (const uint32_t *)(const void *)out; uint32_t h = 2166136261u;
    for (unsigned i = 0; i < sizeof(*out) / 4; ++i) for (unsigned b = 0; b < 4; ++b) { h ^= (w[i] >> (8 * b)) & 0xffu; h *= 16777619u; }
    return h;
}
int n48dml_run(const struct n48dml_stream *streams, unsigned count, const struct n48dml_clocks *clocks, const struct n48dml_mem *mem, struct n48dml_out *out) {
    if (!out) return N48DML_BAD_ARG;
    memset(out, 0, sizeof(*out));
    if (!streams || !mem || !mem->alloc || !mem->release || count < 1 || count > 2) return N48DML_BAD_ARG;
    for (unsigned i = 0; i < count; ++i) if (!sane(&streams[i])) return N48DML_BAD_ARG;
    struct dml2_instance *instance = mem->alloc(sizeof(*instance));
    struct dml2_initialize_instance_in_out *init = mem->alloc(sizeof(*init));
    struct dml2_display_cfg *cfg = mem->alloc(sizeof(*cfg));
    struct dml2_display_cfg_programming *program = mem->alloc(sizeof(*program));
    int rc = N48DML_NO_MEMORY;
    if (instance && init && cfg && program) {
        init->dml2_instance = instance; init->options.project_id = dml2_project_dcn4x_stage2_auto_drr_svp;
        init->soc_bb = dml2_socbb_dcn401; init->soc_bb.qos_parameters = dml_dcn4_variant_a_soc_qos_params;
        init->ip_caps = dml2_dcn401_max_ip_caps;
        n48_apply_imported(init);
        init->options.pmo_options.disable_svp = true; init->options.pmo_options.disable_drr_var = true;
        init->options.pmo_options.disable_drr_clamped = true; init->options.pmo_options.disable_fams2 = true;
        init->options.pmo_options.disable_dyn_odm = true; init->options.pmo_options.disable_dyn_odm_for_multi_stream = true;
        cfg->num_streams = count; cfg->num_planes = count;
        cfg->overrides.power_management.uclk_pstate_change_disable = true;
        cfg->overrides.power_management.fclk_pstate_change_disable = true;
        cfg->overrides.power_management.g6_temp_read_pstate_disable = true;
        cfg->overrides.power_management.g7_ppt_pstate_disable = true;
        for (unsigned i = 0; i < count; ++i) { stream(&cfg->stream_descriptors[i], &streams[i]); plane(&cfg->plane_descriptors[i], i, streams[i].width, streams[i].height); }
        /* the clocks the card REALLY runs (the model's own "HW specific overrides"): the display clock and each stream's pipe clock */
        if (clocks && clocks->dispclk_khz) cfg->overrides.hw.dispclk_mhz = clocks->dispclk_khz / 1000.0;
        for (unsigned i = 0; i < count; ++i) if (clocks && clocks->dppclk_khz[i]) cfg->plane_descriptors[i].overrides.hw.dppclk_mhz = clocks->dppclk_khz[i] / 1000.0;
        /* 875: and the detile buffer the pipe really has (the model's own "det_size_override_kb"): mode support and the delivery timing are then judged against it */
        for (unsigned i = 0; i < count; ++i) if (clocks && clocks->det_kb[i]) cfg->plane_descriptors[i].overrides.det_size_override_kb = clocks->det_kb[i];
        out->initialized = dml2_initialize_instance(init) ? 1u : 0u;
// VCN46-BEGIN
#if defined(N48VCN46_DML_HOST) && !defined(KERNEL)
        if(out->initialized)vcn46_force(instance);
#endif
// VCN46-END
        rc = N48DML_INIT;
        if (out->initialized) {
            struct dml2_check_mode_supported_in_out check = { instance, cfg, false };
            out->supported = dml2_check_mode_supported(&check) ? 1u : 0u;
            rc = N48DML_UNSUPPORTED;
        }
        if (out->supported) {
            struct dml2_build_mode_programming_in_out build = { instance, cfg, program };
            out->programmed = dml2_build_mode_programming(&build) ? 1u : 0u;
            rc = N48DML_PROGRAMMING;
        }
        if (out->programmed) {
            out->dispclk_khz = (uint32_t)program->min_clocks.dcn4x.dispclk_khz; out->dpprefclk_khz = (uint32_t)program->min_clocks.dcn4x.dpprefclk_khz;
            out->dcfclk_khz = (uint32_t)program->min_clocks.dcn4x.active.dcfclk_khz; out->fclk_khz = (uint32_t)program->min_clocks.dcn4x.active.fclk_khz;
            out->deepsleep_dcfclk_khz = (uint32_t)program->min_clocks.dcn4x.deepsleep_dcfclk_khz;
            if (program->global_regs.num_watermark_sets) {
                const struct dml2_dchub_watermark_regs *w = &program->global_regs.wm_regs[0];
                out->wm_urgent = w->urgent; out->wm_sr_enter = w->sr_enter; out->wm_sr_exit = w->sr_exit; out->wm_frac_urg_bw_nom = w->frac_urg_bw_nom;
            }
            rc = N48DML_OK;
            for (unsigned i = 0; i < count && rc == N48DML_OK; ++i) {
                const struct dml2_per_stream_programming *s = &program->stream_programming[i];
                const struct dml2_per_plane_programming *p = &program->plane_programming[i];
                struct n48dml_stream_out *o = &out->stream[i];
                o->num_odms = s->num_odms_required; o->num_dpps = p->num_dpps_required; o->dppclk_khz = (uint32_t)p->min_clocks.dcn4x.dppclk_khz;
                o->vstartup_lines = s->global_sync.dcn4x.vstartup_lines; o->vupdate_offset_pixels = s->global_sync.dcn4x.vupdate_offset_pixels;
                o->vupdate_width_pixels = s->global_sync.dcn4x.vupdate_vupdate_width_pixels; o->vready_offset_pixels = s->global_sync.dcn4x.vready_offset_pixels;
                o->pstate_keepout_start_lines = s->global_sync.dcn4x.pstate_keepout_start_lines;
                if (o->num_dpps < 1 || o->num_dpps > 2) { rc = N48DML_PROGRAMMING; break; }
                for (unsigned j = 0; j < o->num_dpps; ++j) {
                    const struct dml2_dchub_per_pipe_register_set *r = p->pipe_regs[j];
                    struct n48dml_pipe *q = &o->pipe[j];
                    if (!r) { rc = N48DML_PROGRAMMING; break; }
                    q->det_size = r->det_size;
                    q->refcyc_per_htotal = r->dlg_regs.refcyc_per_htotal; q->refcyc_h_blank_end = r->dlg_regs.refcyc_h_blank_end; q->dlg_vblank_end = r->dlg_regs.dlg_vblank_end;
                    q->min_dst_y_next_start = r->dlg_regs.min_dst_y_next_start; q->dst_y_prefetch = r->dlg_regs.dst_y_prefetch; q->vratio_prefetch = r->dlg_regs.vratio_prefetch;
                    q->ref_freq_to_pix_freq = r->dlg_regs.ref_freq_to_pix_freq; q->refcyc_per_line_delivery_l = r->dlg_regs.refcyc_per_line_delivery_l;
                    q->refcyc_per_line_delivery_pre_l = r->dlg_regs.refcyc_per_line_delivery_pre_l; q->dst_y_after_scaler = r->dlg_regs.dst_y_after_scaler;
                    q->refcyc_x_after_scaler = r->dlg_regs.refcyc_x_after_scaler; q->vready_after_vcount0 = r->dlg_regs.vready_after_vcount0;
                    q->min_ttu_vblank = r->ttu_regs.min_ttu_vblank; q->qos_level_low_wm = r->ttu_regs.qos_level_low_wm; q->qos_level_high_wm = r->ttu_regs.qos_level_high_wm;
                    q->refcyc_per_req_delivery_l = r->ttu_regs.refcyc_per_req_delivery_l; q->refcyc_per_req_delivery_pre_l = r->ttu_regs.refcyc_per_req_delivery_pre_l;
                    q->swath_height_l = r->rq_regs.rq_regs_l.swath_height; q->chunk_size_l = r->rq_regs.rq_regs_l.chunk_size;
                }
            }
            if (rc != N48DML_OK) { const uint32_t i0 = out->initialized, s0 = out->supported; memset(out, 0, sizeof(*out)); out->initialized = i0; out->supported = s0; }
        }
    }
// VCN46-BEGIN
#if defined(N48VCN46_DML_HOST) && !defined(KERNEL)
    if(instance && program && out->initialized)vcn46_capture(instance,program,out);
#endif
// VCN46-END
    if (program) mem->release(program, sizeof(*program));
    if (cfg) mem->release(cfg, sizeof(*cfg));
    if (init) mem->release(init, sizeof(*init));
    if (instance) mem->release(instance, sizeof(*instance));
    return rc;
}
