/* M67 additive optional ABI-2 symbol. Pure C99, no new dependency. */
#ifndef N48X_TESS_H
#define N48X_TESS_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Request: UTF-8 JSON, no terminator required:
 * {ll, entry, partition:0..3, winding:0..1, attributes:[
 *   {location,buffer,offset,format,stride,step,rate}, ...]}
 * Enumerations are the public Metal SDK values. Supported attributes have
 * float/int/uint scalar or vector(2..4) formats, matching the AIR interface.
 * Vertex buffer slots 27..30 and attribute locations >=28 are reserved.
 * Success: concatenated aligned SPIR-V blob + JSON {version:1,stages:{vertex,
 * control,evaluation},meta,interface,control_points,quad,attribute_buffers,
 * components,patch_components,vertex_span,patch_span}. Each stage has byte
 * offset/length. meta is the unchanged trimmed evaluation-resource metadata.
 *
 * Generated set 0 bindings: 27=factors,28=patch indices,29=control-point indices,
 * 30=draw parameters, plus attribute buffers. Bind whole buffers (offset 0),
 * except parameter buffer may have an aligned descriptor offset. All buffers
 * must have >=4 bytes and lengths divisible by four. Host enforces Vulkan
 * storage limits. Read-only shader accesses beyond a buffer return zero.
 * Params u32[43]: patchStart,baseInstance,hasPatchIndices,factorStep,
 * instanceStride,factorOffset,scaleBits,maxFactorBits,controlIndexOffset,
 * patchIndexOffset,controlIndexType, reserved[5],attributeByteOffsets[27].
 * Factor instance index is draw-local. Vertex attributes use Metal instance ID.
 * Issue vkCmdDraw(patchCount*max(control_points,1),instanceCount,0,baseInstance)
 * with PATCH_LIST and patchControlPoints=max(control_points,1). Input VS output
 * location 0 is InstanceIndex; TCS fetches descriptors directly. TES spacing
 * and winding are package variants; Vulkan's default upper-left domain origin.
 *
 * Outputs are cleared on failure. Return 0=success,1=refusal,2=caught panic,
 * 3=invalid arguments. Pointers must be valid, output pointers distinct; no
 * pointers retained. Release both allocations using n48x_free. C ABI remains 2.
 */
int n48x_translate_tess_v1(const uint8_t *request,size_t length,
    uint8_t **blob,size_t *blob_length,uint8_t **meta,size_t *meta_length,
    char *error,size_t error_capacity);
void n48x_free(uint8_t *bytes,size_t length);
#ifdef __cplusplus
}
#endif
#endif
