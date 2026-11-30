/* M100: generated public property names; see tests/m100-script-schema.py. */
static NSDictionary *n48_m100_script_schema(void) {
    return @{
        @"MTL4ComputePipelineDescriptor": @[@"label",@"options",@"computeFunctionDescriptor",@"threadGroupSizeIsMultipleOfThreadExecutionWidth",@"maxTotalThreadsPerThreadgroup",@"requiredThreadsPerThreadgroup",@"supportBinaryLinking",@"staticLinkingDescriptor",@"supportIndirectCommandBuffers"],
        @"MTL4RenderPipelineDescriptor": @[@"label",@"options",@"vertexFunctionDescriptor",@"fragmentFunctionDescriptor",@"vertexDescriptor",@"rasterSampleCount",@"alphaToCoverageState",@"alphaToOneState",@"rasterizationEnabled",@"maxVertexAmplificationCount",@"colorAttachments",@"inputPrimitiveTopology",@"vertexStaticLinkingDescriptor",@"fragmentStaticLinkingDescriptor",@"supportVertexBinaryLinking",@"supportFragmentBinaryLinking",@"colorAttachmentMappingState",@"supportIndirectCommandBuffers"],
        @"MTL4MeshRenderPipelineDescriptor": @[@"label",@"options",@"objectFunctionDescriptor",@"meshFunctionDescriptor",@"fragmentFunctionDescriptor",@"maxTotalThreadsPerObjectThreadgroup",@"maxTotalThreadsPerMeshThreadgroup",@"requiredThreadsPerObjectThreadgroup",@"requiredThreadsPerMeshThreadgroup",@"objectThreadgroupSizeIsMultipleOfThreadExecutionWidth",@"meshThreadgroupSizeIsMultipleOfThreadExecutionWidth",@"payloadMemoryLength",@"maxTotalThreadgroupsPerMeshGrid",@"rasterSampleCount",@"alphaToCoverageState",@"alphaToOneState",@"rasterizationEnabled",@"maxVertexAmplificationCount",@"colorAttachments",@"objectStaticLinkingDescriptor",@"meshStaticLinkingDescriptor",@"fragmentStaticLinkingDescriptor",@"supportObjectBinaryLinking",@"supportMeshBinaryLinking",@"supportFragmentBinaryLinking",@"colorAttachmentMappingState",@"supportIndirectCommandBuffers"],
        @"MTL4PipelineOptions": @[@"shaderValidation",@"shaderReflection"],
        @"MTL4RenderPipelineColorAttachmentDescriptor": @[@"pixelFormat",@"blendingState",@"sourceRGBBlendFactor",@"destinationRGBBlendFactor",@"rgbBlendOperation",@"sourceAlphaBlendFactor",@"destinationAlphaBlendFactor",@"alphaBlendOperation",@"writeMask"],
        @"MTL4StaticLinkingDescriptor": @[@"functionDescriptors",@"privateFunctionDescriptors",@"groups"],
        @"MTL4PipelineStageDynamicLinkingDescriptor": @[@"maxCallStackDepth",@"binaryLinkedFunctions",@"preloadedLibraries"],
        @"MTL4RenderPipelineDynamicLinkingDescriptor": @[@"vertexLinkingDescriptor",@"fragmentLinkingDescriptor",@"tileLinkingDescriptor",@"objectLinkingDescriptor",@"meshLinkingDescriptor"],
        @"MTLVertexDescriptor": @[@"layouts",@"attributes"],
        @"MTLVertexAttributeDescriptor": @[@"format",@"offset",@"bufferIndex"],
        @"MTLVertexBufferLayoutDescriptor": @[@"stride",@"stepFunction",@"stepRate"],
    };
}
