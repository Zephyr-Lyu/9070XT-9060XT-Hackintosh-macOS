#ifndef DCN41_DP_TRAINING_H
#define DCN41_DP_TRAINING_H
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Direct SST HBR3 x4 TPS4 only. Call under the DP transaction owner, after
 * verified source rate/lane configuration, sink configuration and FEC_READY.
 * No runtime transport is registered yet. All callbacks must be bounded and
 * confirm completion (not merely enqueue). No callback may affect DIG3/HDMI.
 * Failure is terminal for this state/boot; no cleanup writes or rate fallback.
 * State must not be reset to retry after a partial hardware operation. */
struct dcn41_dp_training_io {
    void *ctx;
    bool (*pattern)(void *, unsigned); /* source TPS1=1, TPS4=4; not video */
    bool (*lanes)(void *, uint8_t, uint8_t); /* common VS/PE, all four lanes */
    bool (*write)(void *, uint32_t, const uint8_t *, unsigned); /* native AUX ACK */
    bool (*read)(void *, uint32_t, uint8_t *, unsigned); /* exact length, ACK */
    bool (*wait)(void *, uint32_t); /* bounded wait; false on cancellation */
    bool (*healthy)(void *); /* owner, deadline, HPD; no non-LT AUX inside LT */
};
struct dcn41_dp_training_config {
    bool qualified; /* same-boot source + sink HBR3/4-lane/TPS4, direct SST,
                      no LTTPR, sink coding/config and FEC_READY verified */
    uint32_t cr_wait_us, eq_wait_us; /* decoded sink interval, not guessed */
    unsigned eq_pattern; /* 844: 0 or 4 = TPS4 (every existing caller); 3 = TPS3 for a sink without TPS4 (DPCD 0x003 bit 7 clear) */
};
enum dcn41_dp_training_error {
    DCN41_DP_TRAIN_OK=0, DCN41_DP_TRAIN_REFUSED, DCN41_DP_TRAIN_BLOCKED,
    DCN41_DP_TRAIN_OWNER, DCN41_DP_TRAIN_SOURCE, DCN41_DP_TRAIN_AUX,
    DCN41_DP_TRAIN_WAIT, DCN41_DP_TRAIN_CR, DCN41_DP_TRAIN_EQ,
    DCN41_DP_TRAIN_CR_LOST
};
struct dcn41_dp_training_state {
    bool attempted, faulted, equalized;
    unsigned stage, iteration;
    enum dcn41_dp_training_error first_error;
    uint8_t status[6], voltage, preemphasis;
};
/* Success leaves TPS4 active. Caller must separately perform verified training
 * exit/video-idle, FEC enable, stream/PPS setup; this is NOT an enabled stream. */
enum dcn41_dp_training_error dcn41_dp_train_hbr3(
    const struct dcn41_dp_training_io *, const struct dcn41_dp_training_config *,
    struct dcn41_dp_training_state *);
#ifdef __cplusplus
}
#endif
#endif
