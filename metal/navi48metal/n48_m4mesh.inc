/* M95: M4 descriptor mapping. The existing lowering computes object/mesh output
 * outside the render pass, then resumes with LOAD and an indirect vertex draw.
 * This split is inherent to that lowering (compute cannot run in a render pass),
 * not to Metal 4. Ordinary M4 draws do not enter this path. */
API_AVAILABLE(macos(26.0))
static id<MTLRenderPipelineState> n48_m95_mesh(id<MTLDevice> device,MTL4MeshRenderPipelineDescriptor *input,MTL4RenderPipelineDynamicLinkingDescriptor *dynamic,MTL4CompilerTaskOptions *options,SEL selector,NSError **error) {
    MTL4MeshRenderPipelineDescriptor *d=[input copy],*base=[MTL4MeshRenderPipelineDescriptor new];
    NSString *reason=n48_m4_compiler_task_error(options) ?: n48_m4_compiler_pipeline_options_error(d.options) ?: n48_m4_compiler_dynamic_render_error(dynamic);
    if(!reason)reason=n48_m4_compiler_static_error(d.objectStaticLinkingDescriptor,@"objectStaticLinkingDescriptor");
    if(!reason)reason=n48_m4_compiler_static_error(d.meshStaticLinkingDescriptor,@"meshStaticLinkingDescriptor");
    if(!reason)reason=n48_m4_compiler_static_error(d.fragmentStaticLinkingDescriptor,@"fragmentStaticLinkingDescriptor");
#define M95_MESH_DEFAULT(field) if(!reason && d.field!=base.field)reason=@"mesh " #field " is not adapted";
    M95_MESH_DEFAULT(supportObjectBinaryLinking)
    M95_MESH_DEFAULT(supportMeshBinaryLinking)
    M95_MESH_DEFAULT(supportFragmentBinaryLinking)
    if(d.supportIndirectCommandBuffers>MTL4IndirectCommandBufferSupportStateEnabled)reason=@"M102 invalid mesh ICB support state";
    M95_MESH_DEFAULT(alphaToOneState)
    M95_MESH_DEFAULT(colorAttachmentMappingState)
#undef M95_MESH_DEFAULT
    if(!n48m4compiler_alpha_coverage_valid(d.alphaToCoverageState))reason=@"mesh alphaToCoverageState must be specialized";
    for(MTL4StaticLinkingDescriptor *links in @[d.objectStaticLinkingDescriptor,d.meshStaticLinkingDescriptor,d.fragmentStaticLinkingDescriptor])if(links.functionDescriptors.count || links.privateFunctionDescriptors.count || links.groups.count)reason=@"M95 mesh linked functions are not supported by the legacy lowering";
    if(reason){if(error)*error=n48_m4_error(selector,reason);return nil;}
    MTLMeshRenderPipelineDescriptor *legacy=[MTLMeshRenderPipelineDescriptor new];
    legacy.meshFunction=n48_m4_compiler_function(d.meshFunctionDescriptor,device,MTLFunctionTypeMesh,@"meshFunctionDescriptor",selector,error);
    if(!legacy.meshFunction)return nil;
    legacy.fragmentFunction=n48_m4_compiler_function(d.fragmentFunctionDescriptor,device,MTLFunctionTypeFragment,@"fragmentFunctionDescriptor",selector,error);
    if(!legacy.fragmentFunction)return nil;
    if(d.objectFunctionDescriptor) {
        legacy.objectFunction=n48_m4_compiler_function(d.objectFunctionDescriptor,device,MTLFunctionTypeObject,@"objectFunctionDescriptor",selector,error);
        if(!legacy.objectFunction)return nil;
    }
    if(d.label)legacy.label=d.label;
#define M95_MESH_COPY(field) legacy.field=d.field;
    M95_MESH_COPY(maxTotalThreadsPerObjectThreadgroup)
    M95_MESH_COPY(maxTotalThreadsPerMeshThreadgroup)
    M95_MESH_COPY(requiredThreadsPerObjectThreadgroup)
    M95_MESH_COPY(requiredThreadsPerMeshThreadgroup)
    M95_MESH_COPY(objectThreadgroupSizeIsMultipleOfThreadExecutionWidth)
    M95_MESH_COPY(meshThreadgroupSizeIsMultipleOfThreadExecutionWidth)
    M95_MESH_COPY(payloadMemoryLength)
    M95_MESH_COPY(maxTotalThreadgroupsPerMeshGrid)
    M95_MESH_COPY(rasterSampleCount)
    M95_MESH_COPY(rasterizationEnabled)
    M95_MESH_COPY(maxVertexAmplificationCount)
#undef M95_MESH_COPY
    legacy.alphaToCoverageEnabled=d.alphaToCoverageState==MTL4AlphaToCoverageStateEnabled;
    for(NSUInteger i=0;i<8;i++) {
        MTL4RenderPipelineColorAttachmentDescriptor *a=d.colorAttachments[i];
        if(!n48m4compiler_blend_valid(a.blendingState)){if(error)*error=n48_m4_error(selector,@"mesh blend state must be specialized");return nil;}
        MTLRenderPipelineColorAttachmentDescriptor *b=legacy.colorAttachments[i];
        b.pixelFormat=a.pixelFormat;b.blendingEnabled=a.blendingState==MTL4BlendStateEnabled;
        b.sourceRGBBlendFactor=a.sourceRGBBlendFactor;b.destinationRGBBlendFactor=a.destinationRGBBlendFactor;
        b.sourceAlphaBlendFactor=a.sourceAlphaBlendFactor;b.destinationAlphaBlendFactor=a.destinationAlphaBlendFactor;
        b.rgbBlendOperation=a.rgbBlendOperation;b.alphaBlendOperation=a.alphaBlendOperation;b.writeMask=a.writeMask;
    }
    return [device newRenderPipelineStateWithMeshDescriptor:legacy options:0 reflection:nil error:error];
}
