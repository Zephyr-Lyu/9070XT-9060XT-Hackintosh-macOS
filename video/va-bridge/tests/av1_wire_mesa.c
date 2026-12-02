/* Mesa's side of the wire test: offsets / sizes from Mesa's own ac_vcn_dec.h */
#include <stdint.h>
#include <stdbool.h>
#include "ac_vcn_dec.h"
#include "av1_wire_fields.h"
const size_t av1_wire_mesa_fields[] = { WIRE_M(WIRE_OFF) };
const size_t av1_wire_mesa_types[] = { WIRE_T(WIRE_SIZE) };
const size_t av1_wire_mesa_count = sizeof av1_wire_mesa_fields / sizeof av1_wire_mesa_fields[0];
