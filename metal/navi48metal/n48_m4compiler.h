/* Metal 51: pure strict descriptor checks for the compiler adapters. Defaults
 * come from fresh SDK objects so no framework default is guessed here. */
#ifndef N48_M4COMPILER_H
#define N48_M4COMPILER_H
#include <stdint.h>
#include <stddef.h>
typedef struct {
    uint64_t threadGroupSizeIsMultipleOfThreadExecutionWidth, maxTotalThreadsPerThreadgroup;
    uint64_t requiredThreadsPerThreadgroup[3];
    uint64_t supportBinaryLinking, supportIndirectCommandBuffers;
} n48m4compiler_compute;
typedef struct {
    uint64_t alphaToOneState, rasterizationEnabled, maxVertexAmplificationCount, inputPrimitiveTopology;
    uint64_t supportVertexBinaryLinking, supportFragmentBinaryLinking;
    uint64_t colorAttachmentMappingState, supportIndirectCommandBuffers;
} n48m4compiler_render;
static inline const char *n48m4compiler_compute_error(const n48m4compiler_compute *value, const n48m4compiler_compute *defaults) {
    if (!value || !defaults) return "descriptor";
#define N48M4COMPILER_CHECK(field) if (value->field != defaults->field) return #field;
    N48M4COMPILER_CHECK(threadGroupSizeIsMultipleOfThreadExecutionWidth)
    N48M4COMPILER_CHECK(maxTotalThreadsPerThreadgroup)
    for (unsigned i = 0; i < 3; i++) if (value->requiredThreadsPerThreadgroup[i] != defaults->requiredThreadsPerThreadgroup[i]) return "requiredThreadsPerThreadgroup";
    N48M4COMPILER_CHECK(supportBinaryLinking)
    N48M4COMPILER_CHECK(supportIndirectCommandBuffers)
#undef N48M4COMPILER_CHECK
    return NULL;
}
static inline const char *n48m4compiler_render_error(const n48m4compiler_render *value, const n48m4compiler_render *defaults) {
    if (!value || !defaults) return "descriptor";
#define N48M4COMPILER_CHECK(field) if (value->field != defaults->field) return #field;
    N48M4COMPILER_CHECK(alphaToOneState)
    N48M4COMPILER_CHECK(rasterizationEnabled)
    N48M4COMPILER_CHECK(maxVertexAmplificationCount)
    N48M4COMPILER_CHECK(inputPrimitiveTopology)
    N48M4COMPILER_CHECK(supportVertexBinaryLinking)
    N48M4COMPILER_CHECK(supportFragmentBinaryLinking)
    N48M4COMPILER_CHECK(colorAttachmentMappingState)
    N48M4COMPILER_CHECK(supportIndirectCommandBuffers)
#undef N48M4COMPILER_CHECK
    return NULL;
}
static inline const char *n48m4compiler_options_error(
    uint64_t shader_validation, uint64_t shader_reflection, uint64_t default_validation, uint64_t default_reflection) {
    if (shader_validation != default_validation) return "shaderValidation";
    if (shader_reflection != default_reflection) return "shaderReflection";
    return NULL;
}
static inline const char *n48m4compiler_stage_error(
    uint64_t max_call_stack_depth, uint64_t default_depth, uint64_t binary_count, uint64_t preloaded_count) {
    if (max_call_stack_depth != default_depth) return "maxCallStackDepth";
    if (binary_count) return "binaryLinkedFunctions";
    if (preloaded_count) return "preloadedLibraries";
    return NULL;
}
/* Metal 51: only fully specialized booleans map to the legacy descriptor.
 * MTL4BlendStateUnspecialized (2) cannot be silently converted to YES. */
static inline int n48m4compiler_alpha_coverage_valid(int64_t value) { return value == 0 || value == 1; }
static inline int n48m4compiler_blend_valid(int64_t value) { return value == 0 || value == 1; }
/* Metal 51: enum-domain check only. The existing pipeline factory checks the
 * actual device/format sample-count support; acceptance here promises neither. */
static inline int n48m4compiler_samples_valid(uint64_t value) { return value && value <= 64 && !(value & (value - 1)); }
#endif
