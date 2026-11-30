/* Metal 51: strict legacy render-pipeline metadata checks, without Metal/Vulkan.
 * Defaults are supplied from a newly initialized SDK descriptor by the adapter.
 * Never guess a framework default, or accept a field the existing backend drops.
 */
#ifndef N48_M4PIPELINE_H
#define N48_M4PIPELINE_H
#include <stdint.h>
#include <stddef.h>

#define N48M4PIPELINE_IGNORED_FIELDS(X) \
    X(alphaToOneEnabled) X(rasterizationEnabled) X(maxVertexAmplificationCount) \
    X(inputPrimitiveTopology) X(tessellationPartitionMode) X(maxTessellationFactor) \
    X(tessellationFactorScaleEnabled) X(tessellationFactorFormat) \
    X(tessellationControlPointIndexType) X(tessellationFactorStepFunction) \
    X(tessellationOutputWindingOrder) X(supportIndirectCommandBuffers) \
    X(supportAddingVertexBinaryFunctions) X(supportAddingFragmentBinaryFunctions) \
    X(maxVertexCallStackDepth) X(maxFragmentCallStackDepth) X(shaderValidation)
typedef struct {
#define N48M4PIPELINE_MEMBER(name) uint64_t name;
    N48M4PIPELINE_IGNORED_FIELDS(N48M4PIPELINE_MEMBER)
#undef N48M4PIPELINE_MEMBER
} n48m4pipeline_ignored;
static inline const char *n48m4pipeline_ignored_error(const n48m4pipeline_ignored *value, const n48m4pipeline_ignored *defaults) {
    if (!value || !defaults) return "descriptor";
#define N48M4PIPELINE_COMPARE(name) if (value->name != defaults->name) return #name;
    N48M4PIPELINE_IGNORED_FIELDS(N48M4PIPELINE_COMPARE)
#undef N48M4PIPELINE_COMPARE
    return NULL;
}
typedef struct {
    uint64_t functions, private_functions, groups, binary_functions;
} n48m4pipeline_links;
static inline const char *n48m4pipeline_links_error(n48m4pipeline_links links) {
    if (links.functions) return "functions";
    if (links.private_functions) return "privateFunctions";
    if (links.groups) return "groups";
    if (links.binary_functions) return "binaryFunctions";
    return NULL;
}
/* Metal 51: unspecialized factor/op/mask values also have no legacy mapping.
 * Check even disabled blend state so a successful adapter never loses a field.
 */
typedef struct {
    uint64_t blendingEnabled, sourceRGBBlendFactor, destinationRGBBlendFactor;
    uint64_t sourceAlphaBlendFactor, destinationAlphaBlendFactor;
    uint64_t rgbBlendOperation, alphaBlendOperation, writeMask;
} n48m4pipeline_color;
static inline const char *n48m4pipeline_color_error(n48m4pipeline_color value) {
    if (value.blendingEnabled > 1) return "blendingEnabled";
    if (value.sourceRGBBlendFactor > 18) return "sourceRGBBlendFactor";
    if (value.destinationRGBBlendFactor > 18) return "destinationRGBBlendFactor";
    if (value.sourceAlphaBlendFactor > 18) return "sourceAlphaBlendFactor";
    if (value.destinationAlphaBlendFactor > 18) return "destinationAlphaBlendFactor";
    if (value.rgbBlendOperation > 4) return "rgbBlendOperation";
    if (value.alphaBlendOperation > 4) return "alphaBlendOperation";
    if (value.writeMask & ~UINT64_C(15)) return "writeMask";
    return NULL;
}
static inline int n48m4pipeline_color_slots(const uint64_t formats[8]) {
    int gap = 0;
    if (!formats) return 0;
    for (unsigned i = 0; i < 8; i++) {
        if (!formats[i]) gap = 1;
        else if (gap) return 0;
    }
    return 1;
}
typedef struct { uint64_t format, offset, bufferIndex; } n48m4pipeline_attribute;
typedef struct { uint64_t stride, stepFunction, stepRate; } n48m4pipeline_layout;
static inline const char *n48m4pipeline_attribute_error(n48m4pipeline_attribute value, n48m4pipeline_attribute defaults, int format_supported) {
    if (!value.format) {
        if (value.offset != defaults.offset) return "offset";
        if (value.bufferIndex != defaults.bufferIndex) return "bufferIndex";
        return NULL;
    }
    if (!format_supported) return "format";
    if (value.bufferIndex >= 31) return "bufferIndex";
    if (value.offset > 2047) return "offset";
    return NULL;
}
static inline const char *n48m4pipeline_layout_error(n48m4pipeline_layout value, n48m4pipeline_layout defaults) {
    if (value.stride > 2048) return "stride";
    if (value.stepFunction > 2) return "stepFunction";
    if (value.stepFunction == 0 ? value.stepRate != defaults.stepRate : value.stepRate != 1) return "stepRate";
    return NULL;
}
static inline int n48m4pipeline_default_value(uint64_t value, uint64_t defaults) { return value == defaults; }
#endif
