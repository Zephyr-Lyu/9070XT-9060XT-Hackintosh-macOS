/* M99: freeze CPU-authored ICB commands at M4 encode time, before deferred
 * replay. The M77 executor restores inherited state after each execution. */
static id n48_m99_icb_pipeline(id p) {
    if(@available(macOS 26.0,*)) {
        if([p isKindOfClass:[N48M4ComputePipelineState class]])return [p n48M4LegacyComputePipeline];
        if([p isKindOfClass:[N48M4RenderPipelineState class]])return [p n48M4LegacyRenderPipeline];
    }return nil;
}
static N48IndirectCommandBuffer *n48_m102_icb_snapshot_state(id value,NSRange range,id device,enum n48icb_class cls,BOOL requirePipeline,NSString **reason) {
#define M99_ICB_BAD(s) do{if(reason)*reason=(s);return nil;}while(0)
    if(![value isKindOfClass:[N48IndirectCommandBuffer class]])M99_ICB_BAD(@"M99 foreign ICB class");
    N48IndirectCommandBuffer *src=value;
    if(src->_dev!=device || src->_cls!=cls || !n48icb_range_ok(src->_count,range.location,range.length))M99_ICB_BAD(@"M99 ICB device/type/range mismatch");
    MTLIndirectCommandBufferDescriptor *d=[MTLIndirectCommandBufferDescriptor new];d.commandTypes=src->_types;d.inheritPipelineState=src->_inhPso;d.inheritBuffers=src->_inhBuf;
    if(@available(macOS 14.0,*)){d.maxObjectBufferBindCount=src->_maxO;d.maxMeshBufferBindCount=src->_maxM;}
    d.maxKernelBufferBindCount=src->_maxV;d.maxVertexBufferBindCount=src->_maxV;d.maxFragmentBufferBindCount=src->_maxF;
    N48IndirectCommandBuffer *dst=[[N48IndirectCommandBuffer alloc]initWithDevice:device descriptor:d count:MAX(1,range.length) options:src->_opts cls:cls];
    dst->_inhDss=src->_inhDss;dst->_inhBias=src->_inhBias;dst->_inhClip=src->_inhClip;dst->_inhCull=src->_inhCull;dst->_inhWind=src->_inhWind;dst->_inhFill=src->_inhFill;
    for(NSUInteger i=0;i<range.length;i++) {
        N48ICBCommand *c=[[src n48Command:range.location+i create:NO] n48Copy];if(!c)continue;
        if(c->m77 && cls!=N48ICB_RENDER)M99_ICB_BAD(@"M102 mesh/patch commands require a render ICB");
        if(requirePipeline && !src->_inhPso && c->kind!=N48ICB_EMPTY && (!c->pso || [c->pso device]!=device || ![(id<MTLComputePipelineState>)c->pso supportIndirectCommandBuffers]))M99_ICB_BAD(@"M99 ICB requires a local replay-capable pipeline");
        dst->_cmds[i]=c;
    }
    return dst;
#undef M99_ICB_BAD
}

static N48IndirectCommandBuffer *n48_m99_icb_snapshot(id value,NSRange range,id device,enum n48icb_class cls,NSString **reason) {return n48_m102_icb_snapshot_state(value,range,device,cls,YES,reason);}
