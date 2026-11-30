// Metal 51: immutable creation metadata lets M4 validate an existing legacy PSO
// without changing its backend, private superclass behavior, or switch-off path.
#include "n48_m4pipeline.h"
#include "n48_m4strides.inc"
static const char n48_m4_render_pipeline_key;
static void n48_m4_note_render_pipeline(N48RenderPipelineState *pipeline, MTLRenderPipelineDescriptor *descriptor) {
    if (n48_m4_status() != N48M4_ENABLED) return;
    if (@available(macOS 26.0, *)) {
        if (pipeline && descriptor) objc_setAssociatedObject(pipeline, &n48_m4_render_pipeline_key, [descriptor copy], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}
@interface N48RenderPipelineState (Metal51Validation)
- (MTLRenderPipelineDescriptor *)n48M4Descriptor;
- (BOOL)n48M4Fallback;
@end
@implementation N48RenderPipelineState (Metal51Validation)
- (MTLRenderPipelineDescriptor *)n48M4Descriptor {
    N48_M4_GUARD(nil);
    return [objc_getAssociatedObject(self, &n48_m4_render_pipeline_key) copy];
}
- (BOOL)n48M4Fallback {
    N48_M4_GUARD(YES);
    return _fallback;
}
@end

// Metal 51: object inspection only; all scalar/enum/default checks are pure.
static NSString *n48_m4_render_pipeline_error(MTLRenderPipelineDescriptor *descriptor) {
    if (n48_m4_status() != N48M4_ENABLED) return @"Metal 4 is unavailable";
    if (@available(macOS 26.0, *)) {
        if (!descriptor || ![descriptor isKindOfClass:[MTLRenderPipelineDescriptor class]]) return @"descriptor: missing legacy render pipeline metadata";
        MTLRenderPipelineDescriptor *defaults = [MTLRenderPipelineDescriptor new];
        if (!defaults) return @"descriptor: default descriptor allocation failed";
        n48m4pipeline_ignored value = {0}, initial = {0};
#define N48M4PIPELINE_READ(name) value.name = (uint64_t)descriptor.name; initial.name = (uint64_t)defaults.name;
        N48M4PIPELINE_IGNORED_FIELDS(N48M4PIPELINE_READ)
#undef N48M4PIPELINE_READ
        value.supportIndirectCommandBuffers=initial.supportIndirectCommandBuffers; // M99 replay implements this creation flag.
        const char *field = n48m4pipeline_ignored_error(&value, &initial);
        if (field) return [NSString stringWithFormat:@"%s: nondefault value has no legacy implementation", field];
        if (!descriptor.vertexFunction || descriptor.vertexFunction.functionType != MTLFunctionTypeVertex) return @"vertexFunction: a vertex function is required";
        if (!descriptor.fragmentFunction || descriptor.fragmentFunction.functionType != MTLFunctionTypeFragment) return @"fragmentFunction: a fragment function is required";
        if (descriptor.vertexFunction.device != descriptor.fragmentFunction.device) return @"fragmentFunction.device: differs from vertexFunction.device";
        if (descriptor.binaryArchives.count) return @"binaryArchives: archives are not implemented";
        if (descriptor.vertexPreloadedLibraries.count) return @"vertexPreloadedLibraries: dynamic libraries are not implemented";
        if (descriptor.fragmentPreloadedLibraries.count) return @"fragmentPreloadedLibraries: dynamic libraries are not implemented";
        // M95: linked candidates are validated by the task-17/19 pipeline factory.
        _Static_assert(MTLBlendFactorOneMinusSource1Alpha == 18 && MTLBlendOperationMax == 4 && MTLColorWriteMaskAll == 15, "Metal 51: blend preflight enum bounds match SDK");
        uint64_t formats[8];
        for (NSUInteger i = 0; i < 8; i++) {
            MTLRenderPipelineColorAttachmentDescriptor *color = descriptor.colorAttachments[i];
            formats[i] = color.pixelFormat;
            field = n48m4pipeline_color_error((n48m4pipeline_color){ color.blendingEnabled, color.sourceRGBBlendFactor, color.destinationRGBBlendFactor, color.sourceAlphaBlendFactor, color.destinationAlphaBlendFactor, color.rgbBlendOperation, color.alphaBlendOperation, color.writeMask });
            if (field) return [NSString stringWithFormat:@"colorAttachments[%lu].%s: unsupported or unspecialized value", (unsigned long)i, field];
            if (color.pixelFormat != MTLPixelFormatInvalid) {
                const N48Fmt *format = n48_fmt(color.pixelFormat);
                if (!format || (format->flags & N48F_A8)) return [NSString stringWithFormat:@"colorAttachments[%lu].pixelFormat: no supported color rendering format", (unsigned long)i];
            }
        }
        if (!n48m4pipeline_color_slots(formats)) return @"colorAttachments: gaps have no legacy attachment mapping";
        MTLVertexDescriptor *vertex = descriptor.vertexDescriptor, *vertexDefaults = [MTLVertexDescriptor vertexDescriptor];
        if (!vertexDefaults) return @"vertexDescriptor: default descriptor allocation failed";
        _Static_assert(MTLVertexStepFunctionConstant == 0 && MTLVertexStepFunctionPerVertex == 1 && MTLVertexStepFunctionPerInstance == 2, "Metal 51: vertex step enums match pure validation");
        for (NSUInteger i = 0; i < 31; i++) {
            if (!n48m4pipeline_default_value(descriptor.vertexBuffers[i].mutability, defaults.vertexBuffers[i].mutability)) return [NSString stringWithFormat:@"vertexBuffers[%lu].mutability: nondefault hint is not implemented", (unsigned long)i];
            if (!n48m4pipeline_default_value(descriptor.fragmentBuffers[i].mutability, defaults.fragmentBuffers[i].mutability)) return [NSString stringWithFormat:@"fragmentBuffers[%lu].mutability: nondefault hint is not implemented", (unsigned long)i];
            if (!vertex) continue;
            MTLVertexAttributeDescriptor *attribute = vertex.attributes[i], *attributeDefault = vertexDefaults.attributes[i];
            field = n48m4pipeline_attribute_error((n48m4pipeline_attribute){ attribute.format, attribute.offset, attribute.bufferIndex }, (n48m4pipeline_attribute){ attributeDefault.format, attributeDefault.offset, attributeDefault.bufferIndex }, n48_vkvfmt(attribute.format) != VK_FORMAT_UNDEFINED);
            if (field) return [NSString stringWithFormat:@"vertexDescriptor.attributes[%lu].%s: unsupported legacy vertex input", (unsigned long)i, field];
            MTLVertexBufferLayoutDescriptor *layout = vertex.layouts[i], *layoutDefault = vertexDefaults.layouts[i];
            field = n48m4pipeline_layout_error((n48m4pipeline_layout){ layout.stride==MTLBufferLayoutStrideDynamic?0:layout.stride, layout.stepFunction, layout.stepRate }, (n48m4pipeline_layout){ layoutDefault.stride, layoutDefault.stepFunction, layoutDefault.stepRate });
            if (field) return [NSString stringWithFormat:@"vertexDescriptor.layouts[%lu].%s: unsupported legacy vertex layout", (unsigned long)i, field];
        }
        return nil;
    }
    return @"Metal 4 requires macOS 26";
}

#include "n48_m4views105.inc"
