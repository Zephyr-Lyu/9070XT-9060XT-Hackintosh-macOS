/* roadmap-4k160 868: host command line over n48dml.h (tests + calibration). Arguments: [clocks=dispclk,dppclk0,dppclk1] stream [stream] (kHz, 0 = the model's choice);
 * stream = w,h,htotal,vtotal,hfront,vfront,hsync,khz,dp,dsc,odm2,bpc,hbr. Prints JSON. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n48dml.h"
static void *al(unsigned long n) { return calloc(1, n); }
static void rl(void *p, unsigned long n) { (void)n; free(p); }
int main(int argc, char **argv) {
    struct n48dml_stream s[2]; struct n48dml_clocks c = { 0, { 0, 0 }, { 0, 0 } }; int first = 1; unsigned n = 0;
    if (argc > 1 && sscanf(argv[1], "clocks=%u,%u,%u", &c.dispclk_khz, &c.dppclk_khz[0], &c.dppclk_khz[1]) == 3) first = 2;
    if (argc > first && sscanf(argv[first], "det=%u,%u", &c.det_kb[0], &c.det_kb[1]) == 2) first++;      /* 875: the real detile buffers (KiB) */
    for (int i = first; i < argc && n < 2; ++i, ++n)
        if (sscanf(argv[i], "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", &s[n].width, &s[n].height, &s[n].htotal, &s[n].vtotal, &s[n].hfront, &s[n].vfront, &s[n].hsync, &s[n].clock_khz, &s[n].dp, &s[n].dsc, &s[n].odm2, &s[n].bpc, &s[n].hbr) != 13) { fprintf(stderr, "bad stream\n"); return 2; }
    struct n48dml_mem m = { al, rl }; struct n48dml_out o;
    const int rc = n48dml_run(s, n, &c, &m, &o);
    printf("{\"rc\":%d,\"bytes\":%lu,\"digest\":%u,\"initialized\":%u,\"supported\":%u,\"programmed\":%u,\"dispclk_khz\":%u,\"dpprefclk_khz\":%u,\"dcfclk_khz\":%u,\"fclk_khz\":%u,\"deepsleep_dcfclk_khz\":%u,\"wm\":[%u,%u,%u,%u],\"streams\":[",
           rc, n48dml_bytes(), n48dml_digest(&o), o.initialized, o.supported, o.programmed, o.dispclk_khz, o.dpprefclk_khz, o.dcfclk_khz, o.fclk_khz, o.deepsleep_dcfclk_khz, o.wm_urgent, o.wm_sr_enter, o.wm_sr_exit, o.wm_frac_urg_bw_nom);
    for (unsigned i = 0; i < n; ++i) {
        const struct n48dml_stream_out *t = &o.stream[i];
        printf("%s{\"num_odms\":%u,\"num_dpps\":%u,\"dppclk_khz\":%u,\"vstartup_lines\":%u,\"vupdate_offset_pixels\":%u,\"vupdate_width_pixels\":%u,\"vready_offset_pixels\":%u,\"pstate_keepout_start_lines\":%u,\"pipes\":[", i ? "," : "",
               t->num_odms, t->num_dpps, t->dppclk_khz, t->vstartup_lines, t->vupdate_offset_pixels, t->vupdate_width_pixels, t->vready_offset_pixels, t->pstate_keepout_start_lines);
        for (unsigned j = 0; j < t->num_dpps && j < 2; ++j) {
            const struct n48dml_pipe *q = &t->pipe[j];
            printf("%s{\"det_size\":%u,\"refcyc_per_htotal\":%u,\"refcyc_h_blank_end\":%u,\"dlg_vblank_end\":%u,\"min_dst_y_next_start\":%u,\"dst_y_prefetch\":%u,\"vratio_prefetch\":%u,\"ref_freq_to_pix_freq\":%u,\"refcyc_per_line_delivery_l\":%u,\"refcyc_per_line_delivery_pre_l\":%u,\"dst_y_after_scaler\":%u,\"refcyc_x_after_scaler\":%u,\"vready_after_vcount0\":%u,\"min_ttu_vblank\":%u,\"qos_level_low_wm\":%u,\"qos_level_high_wm\":%u,\"refcyc_per_req_delivery_l\":%u,\"refcyc_per_req_delivery_pre_l\":%u,\"swath_height_l\":%u,\"chunk_size_l\":%u}", j ? "," : "",
                   q->det_size, q->refcyc_per_htotal, q->refcyc_h_blank_end, q->dlg_vblank_end, q->min_dst_y_next_start, q->dst_y_prefetch, q->vratio_prefetch, q->ref_freq_to_pix_freq, q->refcyc_per_line_delivery_l, q->refcyc_per_line_delivery_pre_l, q->dst_y_after_scaler, q->refcyc_x_after_scaler, q->vready_after_vcount0, q->min_ttu_vblank, q->qos_level_low_wm, q->qos_level_high_wm, q->refcyc_per_req_delivery_l, q->refcyc_per_req_delivery_pre_l, q->swath_height_l, q->chunk_size_l);
        }
        printf("]}");
    }
    printf("]}\n");
    return rc == 0 ? 0 : 1;
}
