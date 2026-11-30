/* roadmap-4k160 868 (S3a): the display model behind ONE small C interface, shared by the kernel extension and the host tests.
 * Input: up to two streams (the main display, the second display) as plain timings. Output: for each stream what the pipe needs to be programmed:
 * the timing generator's global sync values and, per pipe, the delivery / prefetch / QoS fields (the same fields navi48_hdmi_register_fields.h writes).
 * No hardware access, no global state: every call allocates its working memory through the caller's allocator and frees it before it returns.
 * The floating-point work happens inside the call: call it from a thread context only. */
#ifndef N48DML_H
#define N48DML_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct n48dml_stream {
    uint32_t width, height, htotal, vtotal, hfront, vfront, hsync, clock_khz;
    uint32_t dp;        /* 1 = DisplayPort, 0 = HDMI */
    uint32_t dsc;       /* 1 = DSC at 16 bpp, 8 slices (the 4K's high rates) */
    uint32_t odm2;      /* 1 = ODM 2:1 */
    uint32_t bpc;       /* 8 or 10 */
    uint32_t hbr;       /* DisplayPort link rate: 2 = HBR2, 3 = HBR3 (ignored for HDMI) */
};
struct n48dml_clocks {  /* 0 = the model's own choice (the minimum it needs); non-zero = the clock the card REALLY runs, which the model then uses */
    uint32_t dispclk_khz;       /* the display clock */
    uint32_t dppclk_khz[2];     /* the pipe clock of each stream */
    uint32_t det_kb[2];         /* roadmap-4k160 875: the detile buffer each stream's pipe REALLY has, in KiB (0 = the model's own split of the pool) */
};
struct n48dml_pipe {
    uint32_t det_size;
    uint32_t refcyc_per_htotal, refcyc_h_blank_end, dlg_vblank_end, min_dst_y_next_start, dst_y_prefetch, vratio_prefetch, ref_freq_to_pix_freq,
             refcyc_per_line_delivery_l, refcyc_per_line_delivery_pre_l, dst_y_after_scaler, refcyc_x_after_scaler, vready_after_vcount0,
             min_ttu_vblank, qos_level_low_wm, qos_level_high_wm, refcyc_per_req_delivery_l, refcyc_per_req_delivery_pre_l, swath_height_l, chunk_size_l;
};
struct n48dml_stream_out {
    uint32_t num_odms, num_dpps, dppclk_khz;
    uint32_t vstartup_lines, vupdate_offset_pixels, vupdate_width_pixels, vready_offset_pixels, pstate_keepout_start_lines;
    struct n48dml_pipe pipe[2];
};
struct n48dml_out {
    uint32_t initialized, supported, programmed;
    uint32_t dispclk_khz, dpprefclk_khz, dcfclk_khz, fclk_khz, deepsleep_dcfclk_khz;
    uint32_t wm_urgent, wm_sr_enter, wm_sr_exit, wm_frac_urg_bw_nom;
    struct n48dml_stream_out stream[2];
};
struct n48dml_mem {     /* zero-filled memory */
    void *(*alloc)(unsigned long bytes);
    void (*release)(void *p, unsigned long bytes);
};
enum { N48DML_OK = 0, N48DML_BAD_ARG = 1, N48DML_NO_MEMORY = 2, N48DML_INIT = 3, N48DML_UNSUPPORTED = 4, N48DML_PROGRAMMING = 5 };
/* streams: 1 or 2. Returns N48DML_*; `out` is always written (zero when nothing was computed). */
int n48dml_run(const struct n48dml_stream *streams, unsigned count, const struct n48dml_clocks *clocks, const struct n48dml_mem *mem, struct n48dml_out *out);
unsigned long n48dml_bytes(void);       /* the working memory one call asks for, in total */
/* a 32-bit digest of every field of `out` (FNV-1a over the words): the kernel's self-test compares it with the host's number */
uint32_t n48dml_digest(const struct n48dml_out *out);
#ifdef __cplusplus
}
#endif
#endif
