// 0.1.91 AV1 host test (a): every field of our AV1 wire structs (src/amd/vcn_decode_wire.h, namespace n48vcn46) has the offset and the
// size of the same field in Mesa's own header (ac_vcn_dec.h / ac_vcn_av1_default.h, Mesa 26.2.5); the field lists themselves were
// compared by gen_fields.py. Also the codec / message / buffer-flag constants the kernel writes as numbers.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdbool>
#include "ac_vcn_dec.h"
#include "ac_vcn_av1_default.h"
#include "vcn_decode_wire.h"
static int fails, checked;
#define CHECK(c) do { ++checked; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define F(T, f) do { ++checked; \
  const size_t mo = offsetof(::T, f), oo = offsetof(n48vcn46::T, f); \
  const size_t ms = sizeof(((::T *)nullptr)->f), os = sizeof(((n48vcn46::T *)nullptr)->f); \
  if (mo != oo || ms != os) { std::printf("FAIL %s.%s: Mesa offset %zu size %zu, ours %zu %zu\n", #T, #f, mo, ms, oo, os); fails++; } } while (0)
int main() {
#include "fields.inc"
  // structs as a whole
  CHECK(sizeof(::rvcn_dec_message_av1_t) == sizeof(n48vcn46::rvcn_dec_message_av1_t) && sizeof(n48vcn46::rvcn_dec_message_av1_t) == 3584);
  CHECK(sizeof(::rvcn_dec_av1_segment_fg_t) == sizeof(n48vcn46::rvcn_dec_av1_segment_fg_t) && sizeof(n48vcn46::rvcn_dec_av1_segment_fg_t) == 20736);
  CHECK(sizeof(::rvcn_av1_vcn4_frame_context_t) == sizeof(n48vcn46::rvcn_av1_vcn4_frame_context_t) && sizeof(n48vcn46::rvcn_av1_vcn4_frame_context_t) == 19552);
  CHECK(sizeof(::rvcn_dec_film_grain_params_t) == sizeof(n48vcn46::rvcn_dec_film_grain_params_t));
  CHECK(sizeof(::rvcn_dec_warped_motion_params_t) == sizeof(n48vcn46::rvcn_dec_warped_motion_params_t));
  CHECK(sizeof(::rvcn_dec_av1_fg_init_buf_t) == sizeof(n48vcn46::rvcn_dec_av1_fg_init_buf_t));
  CHECK(sizeof(::rvcn_dec_message_dynamic_dpb_t2_t) == sizeof(n48vcn46::rvcn_dec_message_dynamic_dpb_t2_t));
  CHECK(sizeof(::rvcn_dec_message_decode_t) == sizeof(n48vcn46::rvcn_dec_message_decode_t));
  CHECK(sizeof(rvcn_dec_transformation_type_e) == sizeof(n48vcn46::rvcn_dec_transformation_type_e));
  // the segment / film-grain buffer: Mesa's unions written out flat
  CHECK(offsetof(::rvcn_dec_av1_segment_fg_t, seg.feature_data) == offsetof(n48vcn46::rvcn_dec_av1_segment_fg_t, feature_data));
  CHECK(sizeof(((::rvcn_dec_av1_segment_fg_t *)nullptr)->seg.feature_data) == sizeof(((n48vcn46::rvcn_dec_av1_segment_fg_t *)nullptr)->feature_data));
  CHECK(offsetof(::rvcn_dec_av1_segment_fg_t, seg.feature_mask) == offsetof(n48vcn46::rvcn_dec_av1_segment_fg_t, feature_mask));
  CHECK(sizeof(((::rvcn_dec_av1_segment_fg_t *)nullptr)->seg.feature_mask) == sizeof(((n48vcn46::rvcn_dec_av1_segment_fg_t *)nullptr)->feature_mask));
  CHECK(sizeof(((::rvcn_dec_av1_segment_fg_t *)nullptr)->segment_data) == offsetof(n48vcn46::rvcn_dec_av1_segment_fg_t, fg_buf));
  CHECK(offsetof(::rvcn_dec_av1_segment_fg_t, fg_buf) == offsetof(n48vcn46::rvcn_dec_av1_segment_fg_t, fg_buf));
  // the numbers the kernel writes
  CHECK(RDECODE_CODEC_AV1 == 0x13 && RDECODE_MESSAGE_AV1 == 0x11 && RDECODE_MESSAGE_DYNAMIC_DPB == 0x10 && RDECODE_MESSAGE_DECODE == 2);
  CHECK((RDECODE_CMDBUF_FLAGS_MSG_BUFFER | RDECODE_CMDBUF_FLAGS_BITSTREAM_BUFFER | RDECODE_CMDBUF_FLAGS_DECODING_TARGET_BUFFER |
         RDECODE_CMDBUF_FLAGS_CONTEXT_BUFFER | RDECODE_CMDBUF_FLAGS_PROB_TBL_BUFFER) == 0x180d);
  CHECK((0x180d | RDECODE_CMDBUF_FLAGS_SESSION_CONTEXT_BUFFER) == 0x10180d);
  CHECK(RDECODE_FLAGS_USE_DYNAMIC_DPB_MASK == 1);
  CHECK(RDECODE_MSG_DECODE == 1);
  std::printf("wire_test: %d checks, %d failed\n", checked, fails);
  return fails != 0;
}
