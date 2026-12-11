#ifndef N48_DCN41_DP_CURSOR_H
#define N48_DCN41_DP_CURSOR_H
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Only HUBP/CM0+3 and OTG0. Offsets are segment-relative DWORDs. Caller
 * serializes with paired plane flips and keeps the owner/storage pinned. */
struct dcn41_dp_cursor_io {
 void *ctx;
 bool (*read)(void *,uint32_t,uint32_t,uint32_t *);
 bool (*write)(void *,uint32_t,uint32_t,uint32_t);
 bool (*guard)(void *);
 void (*delay_us)(void *,uint32_t);
};
struct dcn41_dp_cursor_image {uint64_t mc;uint32_t x,y,width,height;bool visible;uint32_t hot_x,hot_y;};
struct dcn41_dp_cursor {
 struct dcn41_dp_cursor_io io;
 uint64_t mc[4],sequence,deadline_us,last_us;
 uint32_t cm_control,fp_gy,fp_rb,frame,active_set,pending_set,pixel_khz; /* pixel_khz 0 = fallback DCN41_DP_TARGET_PIXEL_KHZ */
 unsigned state,first_error; /* 0 empty,1 captured,2 old-disable pending,3 idle,4 image pending,5 fault,6 private-disable pending,7 retired */
 bool mutation_attempted,old_retired,position_only,captured_disabled;
 struct dcn41_dp_cursor_image submitted[2];
};
/* Reads the original cursor under the drained provider lease, before main
 * modeset. Current old image/color are the conversion contract, not defaults. */
bool dcn41_dp_cursor_capture(struct dcn41_dp_cursor *,const struct dcn41_dp_cursor_io *,
 const uint64_t mc[4],uint64_t old_mc,uint32_t old_mode,uint32_t width,uint32_t height);
/* Software ingress: genuinely disabled HUBP/CM0+3, no old GPU image exists.
 * The explicit target format is the same-card, user-validated FB3 converted
 * premultiplied ARGB profile, not inferred GOP state. Caller owns all four
 * private slots and keeps every other cursor writer drained. Capture reads
 * only; disable_old then observes two frames without any register write. */
bool dcn41_dp_cursor_capture_disabled(struct dcn41_dp_cursor *,const struct dcn41_dp_cursor_io *,
 const uint64_t mc[4]);
bool dcn41_dp_cursor_disable_old(struct dcn41_dp_cursor *,uint64_t now_us);
/* Internal return only. Caller has closed new cursor updates and drained the
 * pending image. Disable BOTH private engines and observe two full frames;
 * never pretend the private cursor is the original captured cursor. */
bool dcn41_dp_cursor_disable_private(struct dcn41_dp_cursor *,uint64_t now_us);
/* false with state unchanged=pending; state5=sticky uncertainty, no rollback. */
bool dcn41_dp_cursor_poll(struct dcn41_dp_cursor *,uint64_t now_us);
bool dcn41_dp_cursor_submit(struct dcn41_dp_cursor *,unsigned set,
 const struct dcn41_dp_cursor_image image[2],uint64_t sequence,uint64_t now_us);
bool dcn41_dp_cursor_move(struct dcn41_dp_cursor *,const struct dcn41_dp_cursor_image image[2],uint64_t sequence,uint64_t now_us);
uint32_t dcn41_dp_cursor_status_mask(uint32_t segment,uint32_t offset);
uint32_t dcn41_dp_cursor_mask(uint32_t segment,uint32_t offset,bool writing);
/* Return the original provider's cursor after the real single-pipe 60 Hz
 * restore. Caller has frozen CPU ingress, uploaded the immutable image to its
 * retained original MC allocation and retired both private engines. Only
 * HUBP/CM0 and OTG0 are accessed: HUBP3 is already disabled at this point. */
struct dcn41_dp_cursor_single {
 struct dcn41_dp_cursor hw;
 struct dcn41_dp_cursor_image image;
 uint32_t control;
 unsigned state; /* 0 fresh, 1 pending, 2 completed, 3 fault (no retry) */
};
bool dcn41_dp_cursor_restore_single(struct dcn41_dp_cursor_single *,
 const struct dcn41_dp_cursor_io *,const struct dcn41_dp_cursor_image *,
 uint32_t original_cm_control,uint32_t pixel_khz,uint64_t now_us);
bool dcn41_dp_cursor_poll_single(struct dcn41_dp_cursor_single *,uint64_t now_us);
#ifdef __cplusplus
}
#endif
#endif
