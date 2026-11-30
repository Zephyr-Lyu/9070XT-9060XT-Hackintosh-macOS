/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Optional extensions to ABI 2. Discover by dlsym; n48x_abi_version() remains 2.
 * Metadata is UTF-8 JSON, NOT NUL terminated:
 * {"schema_version":1,"uses_device_addresses":bool,"reflection":{...}}
 * The full ShaderReflection has its own reflection_version. Version 56 in this tree; see XLATE2_REPORT.md.
 * Return codes: 0 success, 1 refused, 2 caught panic, 3 invalid arguments.
 * On failure output pointers/lengths are zero; err is NUL terminated if capacity > 0.
 * On success release both buffers with n48x_free(pointer, exact_length).
 * local_xyz: NULL for [64,1,1], or three nonzero u32 values.
 * SPIR-V is byte-identical to the corresponding legacy entry, including its storage-format patch.
 * reflection preserves native core format facts and is not rewritten by that patch.
 * Discover these optional symbols; the ABI version alone does not announce their availability.
 */
#ifndef N48X_REFLECTED_H
#define N48X_REFLECTED_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct n48x_reflected_dep {
    const uint8_t *symbol;
    size_t symbol_len;
    const uint8_t *ll;
    size_t ll_len;
} n48x_reflected_dep;

int n48x_translate_reflected_v1(
    const uint8_t *ll, size_t ll_len, const uint32_t *local_xyz,
    uint8_t **spv, size_t *spv_len, uint8_t **meta, size_t *meta_len,
    char *err, size_t err_len);

int n48x_translate_linked_reflected_v1(
    const uint8_t *ll, size_t ll_len, const uint32_t *local_xyz,
    const n48x_reflected_dep *deps, size_t ndeps,
    uint8_t **spv, size_t *spv_len, uint8_t **meta, size_t *meta_len,
    char *err, size_t err_len);

void n48x_free(uint8_t *pointer, size_t length);

#ifdef __cplusplus
}
#endif
#endif
