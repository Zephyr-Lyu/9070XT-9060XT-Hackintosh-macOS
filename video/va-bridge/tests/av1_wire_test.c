/* sizeof / offsetof of every AV1 wire field: include/av1_wire.h against Mesa's ac_vcn_dec.h (av1_wire_mesa.c), plus the
 * kernel ABI struct n48v_av1 against the contract in vcn_service_abi.h. */
#include <stdio.h>
#include <string.h>
#include "av1_wire.h"
#include "vcn_service_abi.h"
#include "av1_wire_fields.h"
extern const size_t av1_wire_mesa_fields[], av1_wire_mesa_types[], av1_wire_mesa_count;
static const size_t ours[] = { WIRE_M(WIRE_OFF) };
static const size_t types[] = { WIRE_T(WIRE_SIZE) };
static const char *names[] = { WIRE_M(WIRE_NAME) };
static const char *tnames[] = { WIRE_T(WIRE_TNAME) };
int main(void) {
    int bad = 0;
    const size_t n = sizeof ours / sizeof ours[0];
    if (n != av1_wire_mesa_count) { printf("FAIL field count %zu vs %zu\n", n, av1_wire_mesa_count); return 1; }
    for (size_t i = 0; i < n; i += 2)
        if (ours[i] != av1_wire_mesa_fields[i] || ours[i + 1] != av1_wire_mesa_fields[i + 1]) {
            printf("FAIL %s: offset %zu size %zu, Mesa %zu / %zu\n", names[i / 2], ours[i], ours[i + 1], av1_wire_mesa_fields[i], av1_wire_mesa_fields[i + 1]);
            bad++;
        }
    for (size_t i = 0; i < sizeof types / sizeof types[0]; i += 2)
        if (types[i] != av1_wire_mesa_types[i] || types[i + 1] != av1_wire_mesa_types[i + 1]) {
            printf("FAIL sizeof/alignof %s: %zu/%zu, Mesa %zu/%zu\n", tnames[i / 2], types[i], types[i + 1], av1_wire_mesa_types[i], av1_wire_mesa_types[i + 1]);
            bad++;
        }
    if (sizeof(struct n48v_av1) != 120 || offsetof(struct n48v_av1, ref_slot) != 8 || offsetof(struct n48v_av1, ref_fence) != 40 ||
        offsetof(struct n48v_av1, frame_refs) != 104 || N48V_AV1_MSG_BYTES != sizeof(rvcn_dec_message_av1_t) ||
        N48V_AV1_FG_BYTES != sizeof(rvcn_dec_av1_segment_fg_t) || N48V_AV1_FG_OFFSET < N48V_AV1_MSG_BYTES ||
        N48V_AV1_FG_OFFSET + N48V_AV1_FG_BYTES > 32768u || sizeof(struct n48v_av1) > sizeof(struct n48v_picture)) {
        printf("FAIL n48v_av1 / side area constants\n");
        bad++;
    }
    printf("%s: %zu wire fields, %zu types (rvcn_dec_message_av1_t %zu, rvcn_dec_av1_segment_fg_t %zu)\n", bad ? "FAIL" : "PASS",
           n / 2, sizeof types / sizeof types[0] / 2, sizeof(rvcn_dec_message_av1_t), sizeof(rvcn_dec_av1_segment_fg_t));
    return bad != 0;
}
