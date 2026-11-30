/* Additive optional ABI-2 symbol. This header requires only C99. */
#ifndef N48X_MESH_H
#define N48X_MESH_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* UTF-8 JSON request (no NUL required):
 * mesh_ll, mesh_entry: strings; optional object_ll, object_entry: strings;
 * max_mesh_threads, max_object_threads, max_mesh_groups: 0/default or 1..1024;
 * payload_length: 0/authored or authored..16384.
 * Success returns a concatenated SPIR-V byte blob and JSON:
 * {version:1, stages:{mesh,vertex,object?}, layout:{...}}.
 * Each stage: {offset,length,meta:<unchanged trimmed metadata shape>}.
 * Layout is documented in M60_REPORT.md. Byte ranges are aligned to 4 bytes.
 * Outputs are zeroed on failure. Return: 0 success, 1 refusal, 2 caught panic,
 * 3 invalid pointers/length. err is UTF-8, NUL-terminated if capacity > 0.
 * Every pointer must be valid for its stated extent. Outputs must be distinct.
 * Release both successful allocations once using n48x_free(pointer,length).
 * No input pointers are retained. ABI version remains 2; resolve this optional
 * symbol by name, since older ABI-2 libraries do not export it.
 */
int n48x_translate_mesh_v1(const uint8_t *request, size_t request_len,
    uint8_t **blob, size_t *blob_len, uint8_t **metadata, size_t *metadata_len,
    char *error, size_t error_capacity);
void n48x_free(uint8_t *bytes, size_t length);
#ifdef __cplusplus
}
#endif
#endif
