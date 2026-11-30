/* M95: dynamic vertex strides are specialized into an ordinary legacy PSO.
 * Only M4 encoders inspect these values; cache the most recent stride tuple. */
API_AVAILABLE(macos(26.0))
static MTLRenderPipelineDescriptor *n48_m95_stride_template(MTLRenderPipelineDescriptor *descriptor) {
    MTLRenderPipelineDescriptor *copy=[descriptor copy];copy.vertexDescriptor=[descriptor.vertexDescriptor copy];
    for(NSUInteger i=0;i<31;i++)if(copy.vertexDescriptor.layouts[i].stride==MTLBufferLayoutStrideDynamic)copy.vertexDescriptor.layouts[i].stride=0;
    return copy;
}
