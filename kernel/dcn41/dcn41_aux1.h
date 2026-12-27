#ifndef DCN41_AUX1_H
#define DCN41_AUX1_H
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Native DP AUX1 only; register offsets relative to discovered DMU segment2.
 * Caller qualifies live routing/pinmux/power/calibration/timeout configuration,
 * holds exclusive DP ownership, and supplies checked, bounded MMIO callbacks.
 * No GPIO changes, block reset or firmware traffic here.
 * Do not bind these callbacks until the register allowlist is qualified. */
struct dcn41_aux1_io {
 void *ctx;
 bool (*read)(void *,uint32_t,uint32_t *);
 bool (*write)(void *,uint32_t,uint32_t);
 bool (*guard)(void *);
 void (*delay_us)(void *,uint32_t);
};
/* DCN41_AUX_REPLY..: terminal classes. The retryable classes (DEFER, TIMEOUT,
 * INVALID, PARTIAL) become first_error only once their Linux budget is spent. */
enum dcn41_aux1_result { DCN41_AUX_OK,DCN41_AUX_REFUSED,DCN41_AUX_FAULT,
 DCN41_AUX_IO,DCN41_AUX_TIMEOUT,DCN41_AUX_REPLY,
 DCN41_AUX_DEFER,DCN41_AUX_NACK,DCN41_AUX_HPD,DCN41_AUX_INVALID,
 DCN41_AUX_PARTIAL,DCN41_AUX_MODE,DCN41_AUX_BUSY };
/* Linux v6.16 dce_aux_transfer_with_retries budget (AUX_MAX_RETRIES and friends). */
enum { DCN41_AUX_MAX_ATTEMPTS=7,DCN41_AUX_MAX_TIMEOUT=3,DCN41_AUX_MAX_INVALID=2,
       DCN41_AUX_DONE_POLLS=250 };
struct dcn41_aux1_state {
 bool poisoned,mutation_attempted;unsigned stage;
 enum dcn41_aux1_result first_error;
 uint32_t status;uint8_t reply;
 /* 786 diagnostics; never consulted by the protocol except engine_held. */
 bool engine_held;            /* SW_USE_AUX_REG_REQ set and not yet released */
 bool last_write;
 uint8_t first_m;             /* the count of the first write ACK that carried one (have_m) */
 unsigned last_attempts;      /* attempts of the latest transfer */
 uint32_t last_address,last_size;
 enum dcn41_aux1_result last_class; /* class of the latest attempt */
 unsigned transfers,retried,retries,defers,timeouts,invalids,partials;
 uint32_t fail_status;uint8_t fail_reply;bool have_m;unsigned fail_stage;
};
/* 1..16 bytes, 20-bit DPCD address. Reads copy into data ONLY on an exact ACK
 * and a completed release. Every attempt that acquired the engine releases it
 * (Linux release_engine). Retries follow Linux dce_aux_transfer_with_retries:
 * DEFER (not consumed, writes included), reply timeout x3 at 400 us, invalid
 * reply x2 at 400 us, short read ACK at 300 us, 7 attempts normally. A native write with
 * a mismatching M count may retry up to 32 total attempts. NACK,
 * HPD disconnect, non-AUX pad mode, malformed reply length and every MMIO/guard failure are
 * terminal and poison this state, as does a spent budget. */
enum dcn41_aux1_result dcn41_aux1_transfer(const struct dcn41_aux1_io *,
 struct dcn41_aux1_state *,bool qualified,bool write,uint32_t address,
 uint8_t *data,unsigned size);
/* roadmap-4k160 863 (C3 S2): ONE raw AUX transaction with a caller-encoded request (3 header bytes [+ length byte [+ payload]], 3..20 bytes),
 * for I2C-over-AUX (E-DDC: the display's EDID extension blocks). The same acquire / submit / status / reply / release steps as the native
 * transfer above; no retry here (the E-DDC session retries AUX and I2C DEFER itself). Returns the reply code nibble (0 ACK, 1 NACK, 2 DEFER,
 * 4 I2C NACK, 8 I2C DEFER) with *reply_bytes = the payload bytes that followed it (the first `capacity` are copied), or -1 for a transport
 * failure (not idle, timeout, hot-plug low, invalid reply, MMIO / guard). The engine is always released; only a failed RELEASE poisons the state. */
int dcn41_aux1_raw(const struct dcn41_aux1_io *,struct dcn41_aux1_state *,const uint8_t *wire,unsigned wire_len,
                   uint8_t *reply,unsigned capacity,unsigned *reply_bytes);
#ifdef __cplusplus
}
#endif
#endif
