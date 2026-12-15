/* M100: GPU range gating for CPU-authored ICBs only. No legacy hook.
 * The range is copied once on the GPU at execution, then every command's known
 * arguments are selected by a compute pass. Never read range/output on CPU. */
#include "n48_m4dispatch.h"
#include "n48_m4icb100.h"
static const char n48_m100_select_pipeline_key;
static id n48_m100_select_pipeline(id device,NSError **error) {
    @synchronized(device) {
        id pipeline=objc_getAssociatedObject(device,&n48_m100_select_pipeline_key);if(pipeline)return pipeline;
        NSString *source=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void n48_select100(device const uint *r [[buffer(0)]],device const uint *src [[buffer(1)]],device uint *dst [[buffer(2)]],constant uint *cfg [[buffer(3)]],uint tid [[thread_position_in_grid]]) {"
        "if(tid>=cfg[2])return;uint begin=r[0],length=r[1];bool selected="
        N48M100_STRING(N48M100_SELECTED(begin,length,cfg[0],cfg[1])) ";dst[tid]=selected?src[tid]:0u;}";
        id<MTLLibrary> library=[device newLibraryWithSource:source options:nil error:error];
        id<MTLFunction> function=[library newFunctionWithName:@"n48_select100"];
        pipeline=function?[device newComputePipelineStateWithFunction:function error:error]:nil;
        if(pipeline)objc_setAssociatedObject(device,&n48_m100_select_pipeline_key,pipeline,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        return pipeline;
    }
}
static N48Buffer *n48_m100_range_copy(N48CommandBuffer *cb,N48Buffer *source,NSUInteger offset) {
    NSError *error=nil;
    N48Buffer *copy=[[N48Buffer alloc]initWithDevice:[cb device] length:8 options:0 error:&error];
    if(!copy){[cb n48Fail:error.localizedDescription ?: @"M100 range allocation failed"];return nil;}
    n48_full_barrier([cb vk]);VkBufferCopy region={.srcOffset=offset,.dstOffset=0,.size=8};
    vkCmdCopyBuffer([cb vk],[source vkBuffer],[copy vkBuffer],1,&region);n48_full_barrier([cb vk]);
    [cb n48Retain:source];[cb n48Retain:copy];return copy;
}
N48Buffer *n48_m100_select(N48CommandBuffer *cb,N48Buffer *range,NSUInteger index,NSUInteger count,const uint32_t *words,NSUInteger wordCount) {
    if(!range || index>UINT32_MAX || count>UINT32_MAX || !wordCount || wordCount>24){[cb n48Fail:@"M100 invalid range selection parameters"];return nil;}
    NSError *error=nil;id pipeline=n48_m100_select_pipeline([cb device],&error);
    N48Buffer *input=[[N48Buffer alloc]initWithDevice:[cb device] length:wordCount*4 options:0 error:&error];
    N48Buffer *output=[[N48Buffer alloc]initWithDevice:[cb device] length:wordCount*4 options:0 error:&error];
    if(!pipeline || !input || !output || !input.contents){[cb n48Fail:error.localizedDescription ?: @"M100 selection allocation/compile failed"];return nil;}
    // These are command-owned, CPU-authored dimensions, never the indirect range.
    memcpy(input.contents,words,wordCount*4);
    id<MTLComputeCommandEncoder> e=(id)[cb computeCommandEncoder];
    uint32_t cfg[3]={(uint32_t)index,(uint32_t)count,(uint32_t)wordCount};
    [e setComputePipelineState:pipeline];[e setBuffer:(id)range offset:0 atIndex:0];[e setBuffer:(id)input offset:0 atIndex:1];[e setBuffer:(id)output offset:0 atIndex:2];[e setBytes:cfg length:sizeof cfg atIndex:3];
    [e dispatchThreads:MTLSizeMake(wordCount,1,1) threadsPerThreadgroup:MTLSizeMake(1,1,1)];[e endEncoding];
    [cb n48Retain:input];[cb n48Retain:output];return [cb n48Error]?nil:output;
}
@interface N48ComputeEncoder (M100Range)
- (void)n48M100Dispatch:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count;
- (void)n48M100Execute:(N48IndirectCommandBuffer *)icb range:(N48Buffer *)range offset:(NSUInteger)offset;
@end
@implementation N48ComputeEncoder (M100Range)
- (void)n48M100Dispatch:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count {
    if (_ended) { [_cb n48Fail:@"dispatch after endEncoding"]; return; }
    if ([_cb n48Error]) return;
    if (!_pso) { [_cb n48Fail:@"dispatch without a compute pipeline state"]; return; }
    { N48ComputePipelineState *r = [_pso n48Real];   // hot-swap (see the render encoder)
      if (r) { _pso = r; [_cb n48Retain:r]; N48LOGR("HOT-SWAP: compute encoder now uses the real pipeline %p", (__bridge void *)r); } }
    if ([_pso noop]) { N48LOGR("COMPUTE FALLBACK: dispatch %lux%lux%lu (tpt %lux%lux%lu) skipped, placeholder pipeline encodes nothing", (unsigned long)grid.width, (unsigned long)grid.height, (unsigned long)grid.depth, (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth); return; }
    const uint64_t checkedGrid[3]={grid.width,grid.height,grid.depth},checkedLocal[3]={tpt.width,tpt.height,tpt.depth};
    enum n48m4dispatch_error check=n48m4dispatch_check(checkedGrid,checkedLocal,[_pso nominalLocal],N48R.lim.maxComputeWorkGroupSize,N48R.lim.maxComputeWorkGroupCount,N48R.lim.maxComputeWorkGroupInvocations,[_pso mode],exact);
    if(check || !n48_DispatchIndirect){[_cb n48Fail:@"M100 ICB dispatch dimensions or Vulkan indirect entry point invalid"];return;}
    if(!grid.width || !grid.height || !grid.depth)return;
    uint32_t requested[3]={(uint32_t)tpt.width,(uint32_t)tpt.height,(uint32_t)tpt.depth};
    uint32_t known[24]={0};
    if([_pso mode]==0) {
        known[0]=(uint32_t)(exact?grid.width/tpt.width:grid.width);
        known[1]=(uint32_t)(exact?grid.height/tpt.height:grid.height);
        known[2]=(uint32_t)(exact?grid.depth/tpt.depth:grid.depth);
    } else {
        uint32_t threads[3]={(uint32_t)grid.width,(uint32_t)grid.height,(uint32_t)grid.depth};
        if(!exact)for(unsigned d=0;d<3;d++)threads[d]*=requested[d];
        N48Region regions[8];int nr=n48_plan(threads,requested,regions);
        for(int i=0;i<nr;i++)memcpy(known+3*i,regions[i].groups,12);
    }
    N48Buffer *selected=n48_m100_select(_cb,range,index,count,known,24);if(!selected)return;
    [_cb n48M77DidDispatch]; // M77 later CPU indirect grids cannot observe this GPU work
    if(!n48v_prepare(self,_pso,_cb,&_st,2))return;
    uint32_t nom[3] = { [_pso nominalLocal][0], [_pso nominalLocal][1], [_pso nominalLocal][2] };
    if ([_pso mode] == 1) {
        // #12 R2: a ThreadsDynamic module declares its local size through spec ids 0..2 (checked: every kernel in spvcache), so the
        // dispatch's own threadsPerThreadgroup is the nominal local size; a pipeline variant per (x,y,z) is built lazily and cached.
        const VkPhysicalDeviceLimits *lm = &N48R.lim;
        if (!tpt.width || !tpt.height || !tpt.depth || tpt.width > lm->maxComputeWorkGroupSize[0] || tpt.height > lm->maxComputeWorkGroupSize[1] || tpt.depth > lm->maxComputeWorkGroupSize[2]
            || tpt.width * tpt.height * tpt.depth > lm->maxComputeWorkGroupInvocations) {
            [_cb n48Fail:[NSString stringWithFormat:@"threadsPerThreadgroup %lux%lux%lu is zero or outside the RADV limits (per axis %u,%u,%u; invocations %u)", (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth,
                          lm->maxComputeWorkGroupSize[0], lm->maxComputeWorkGroupSize[1], lm->maxComputeWorkGroupSize[2], lm->maxComputeWorkGroupInvocations]]; return; }
        if (tpt.width != nom[0] || tpt.height != nom[1] || tpt.depth != nom[2])
            N48LOGR("compute dispatch: threadsPerThreadgroup %lux%lux%lu overrides the translated local size %ux%ux%u (spec ids 0..2)", (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth, nom[0], nom[1], nom[2]);
        nom[0] = (uint32_t)tpt.width; nom[1] = (uint32_t)tpt.height; nom[2] = (uint32_t)tpt.depth;
    } else if (tpt.width != nom[0] || tpt.height != nom[1] || tpt.depth != nom[2]) {
        [_cb n48Fail:[NSString stringWithFormat:@"threadsPerThreadgroup %lux%lux%lu != the SPIR-V local size %ux%ux%u the kernel was translated with (metal2vulkan --local; this module is Workgroups, local size is not specialisable)",
                      (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth, nom[0], nom[1], nom[2]]]; return; }
    uint32_t g[3] = { (uint32_t)grid.width, (uint32_t)grid.height, (uint32_t)grid.depth };
    if (!g[0] || !g[1] || !g[2]) return;
    if (!n48_rt_check(_pso,&_st,2,_cb)) return; // M72
    if (![_cb n48ResolveEmbedded:[_pso pb] count:[_pso npb] state:&_st]) return;
    [self n48CHFlush];
    id dev = [_cb device];
    if (n48_m3_status() == N48M3_ENABLED && ([_pso n48Heap] || _m3Uses.count)) {
        n48_full_barrier([_cb vk]);
        const BOOL prep = _m3Dirty; _m3Dirty = NO;   // reviewer: once per change of the declarations, not once per dispatch
        if (prep) for (id r in _m3Uses) if ([r isKindOfClass:[N48Texture class]]) {
            N48Texture *t = r; BOOL write = ([[_m3Uses objectForKey:r] unsignedIntegerValue] & MTLResourceUsageWrite) != 0;
            n48_ios_usek(_cb, t, YES, write, N48DF_W_COMPUTE);
            n48_tex_to([_cb vk], t, write ? VK_IMAGE_LAYOUT_GENERAL : n48_m3_sample_layout(t));
        }
        if ([_cb n48Error]) return;
    }
    n48_each_tex([_pso pb], [_pso npb], &_st, dev, ^(N48Texture *t, VkImageLayout l) { n48_ios_usek(self->_cb, t, YES, l == VK_IMAGE_LAYOUT_GENERAL, N48DF_W_COMPUTE); n48_tex_to([self->_cb vk], t, l); });
    VkCommandBuffer cmd = [_cb vk];
    VkDescriptorSet s = VK_NULL_HANDLE;
    if ([_pso npb]) { s = [_cb n48AllocSet:[_pso dsl]]; if (!s || ![_cb n48FillSet:s bindings:[_pso pb] count:[_pso npb] state:&_st stage:"compute"]) return; }
    // Metal 52 BEGIN dispatch_heap: step E
    if ([_pso n48Heap]) { const VkDescriptorSet hs_ = N48M3H.set; vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], N48M3H_SET, 1, &hs_, 0, NULL); }
    // Metal 52 END dispatch_heap
    if ([_pso mode] == 0) {   // Workgroups: one pipeline, whole groups only
        if (exact && (g[0] % nom[0] || g[1] % nom[1] || g[2] % nom[2])) { [_cb n48Fail:@"dispatchThreads with a partial boundary threadgroup needs a ThreadsDynamic translation (this module is Workgroups)"]; return; }
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso pipelineForLocal:nom]);
        if (s) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], 0, 1, &s, 0, NULL);
        n48_DispatchIndirect(cmd,[selected vkBuffer],0);
    } else {                  // ThreadsDynamic: the metal2vulkan region plan, one dispatch per region
        N48Region reg[8]; uint32_t threads[3], tgpg[3];
        for (int d = 0; d < 3; d++) { threads[d] = exact ? g[d] : g[d] * nom[d]; tgpg[d] = (threads[d] + nom[d] - 1) / nom[d]; }
        int nr = n48_plan(threads, nom, reg);
        if (s) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], 0, 1, &s, 0, NULL);
        for (int i = 0; i < nr; i++) {
            VkPipeline p = [_pso pipelineForLocal:reg[i].local]; if (!p) { [_cb n48Fail:@"cannot build a compute pipeline variant"]; return; }
            uint32_t words[12] = { threads[0], threads[1], threads[2], reg[i].tbase[0], reg[i].tbase[1], reg[i].tbase[2], reg[i].gbase[0], reg[i].gbase[1], reg[i].gbase[2], tgpg[0], tgpg[1], tgpg[2] };
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
            vkCmdPushConstants(cmd, [_pso layout], VK_SHADER_STAGE_COMPUTE_BIT, [_pso pcOffset], sizeof words, words);
            n48_DispatchIndirect(cmd,[selected vkBuffer],(VkDeviceSize)i*12);
        }
        N48LOGR("compute dispatch: threads %u,%u,%u local %u,%u,%u -> %d region(s)", threads[0], threads[1], threads[2], nom[0], nom[1], nom[2], nr);
    }
    n48_full_barrier(cmd); n48ch_reset(&_ch);
}
- (void)n48M100Execute:(N48IndirectCommandBuffer *)icb range:(N48Buffer *)input offset:(NSUInteger)offset {
    NSRange r=NSMakeRange(0,icb->_count);
    N48Buffer *range=n48_m100_range_copy(_cb,input,offset);if(!range)return;
    N48IndirectCommandBuffer *b = n48_icb_checked(_cb, icb, r, N48ICB_COMPUTE, _ended); if (!b) return;
    N48ComputePipelineState *pso0 = _pso; N48BufSlot k0[N48ICB_MAX_BUFFERS]; memcpy(k0, _st.buf, sizeof k0);
    NSUInteger ran = 0;
    for (NSUInteger i = r.location; i < r.location + r.length && ![_cb n48Error]; i++) {
        N48ICBCommand *c = [b n48Command:i create:NO]; if (!c || c->kind == N48ICB_EMPTY) continue;
        if (!b->_inhPso) {
            if (!c->pso) { [_cb n48Fail:[NSString stringWithFormat:@"indirect command %lu has no compute pipeline state (the buffer does not inherit it)", (unsigned long)i]]; break; }
            [self setComputePipelineState:c->pso];
        } else if (!_pso) { [_cb n48Fail:@"executeCommandsInBuffer: the buffer inherits the pipeline state but the encoder has none"]; break; }
        if (![_pso supportIndirectCommandBuffers]) { [_cb n48Fail:@"M77 ICB requires a real replay-capable compute pipeline"]; break; }
        if (!b->_inhBuf) for (uint32_t k = 0; k < b->_maxV; k++) [self setBuffer:c->buf[0][k] offset:c->off[0][k] atIndex:k];
        if (c->kind == N48ICB_DISPATCH_GROUPS) [self n48M100Dispatch:c->grid tpt:c->tpt exactThreads:NO range:range index:i count:icb->_count];
        else if (c->kind == N48ICB_DISPATCH_THREADS) [self n48M100Dispatch:c->grid tpt:c->tpt exactThreads:YES range:range index:i count:icb->_count];
        ran++;
    }
    _pso = pso0; memcpy(_st.buf, k0, sizeof k0);
    N48LOGR("executeCommandsInBuffer (compute): %lu of %lu command(s) replayed", (unsigned long)ran, (unsigned long)r.length);
}

@end
@interface N48RenderEncoder (M103Range)
- (void)n48M103Replay:(N48M77ICBDraw *)draw range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count;
@end
@interface N48RenderEncoder (M100Range)
- (N48Buffer *)n48M100Range:(N48Buffer *)input offset:(NSUInteger)offset;
- (void)n48M100Execute:(N48IndirectCommandBuffer *)icb range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count;
@end
@implementation N48RenderEncoder (M100Range)
- (N48Buffer *)n48M100Range:(N48Buffer *)input offset:(NSUInteger)offset {
    [self n48EndPass];return n48_m100_range_copy(_cb,input,offset);
}
- (void)n48M100Execute:(N48IndirectCommandBuffer *)icb range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count {
    NSRange r=NSMakeRange(0,1);
    N48IndirectCommandBuffer *b = n48_icb_checked(_cb, icb, r, N48ICB_RENDER, _ended); if (!b) return;
    // The encoder's own state comes back afterwards: what a command set is not handed on to later direct draws.
    id extra0=n48m77_save_extra(self);
    N48RenderPipelineState *pso0 = _pso; N48BufSlot v0[N48ICB_MAX_BUFFERS], f0[N48ICB_MAX_BUFFERS]; memcpy(v0, _sv.buf, sizeof v0); memcpy(f0, _sf.buf, sizeof f0);
    const MTLCullMode cull0 = _cull; const MTLWinding wind0 = _wind; float bias0[3]; memcpy(bias0, _bias, sizeof bias0); const N48DSInfo dsi0 = _dsi;
    NSUInteger ran = 0;
    for (NSUInteger i = r.location; i < r.location + r.length && ![_cb n48Error]; i++) {
        N48ICBCommand *c = [b n48Command:i create:NO]; if (!c || c->kind == N48ICB_EMPTY) continue;
        if (!b->_inhPso) {
            if (!c->pso) { [_cb n48Fail:[NSString stringWithFormat:@"indirect command %lu has no render pipeline state (the buffer does not inherit it)", (unsigned long)i]]; break; }
            [self setRenderPipelineState:c->pso];
        } else if (!_pso) { [_cb n48Fail:@"executeCommandsInBuffer: the buffer inherits the pipeline state but the encoder has none"]; break; }
        if (![_pso supportIndirectCommandBuffers]) { [_cb n48Fail:@"M77 ICB requires a real replay-capable render pipeline"]; break; }
        if (!b->_inhBuf) {
            for (uint32_t k = 0; k < b->_maxV; k++) [self n48SetBuffer:c->buf[0][k] offset:c->off[0][k] index:k frag:NO];
            for (uint32_t k = 0; k < b->_maxF; k++) [self n48SetBuffer:c->buf[1][k] offset:c->off[1][k] index:k frag:YES];
            if (@available(macOS 13.0, *)) if(c->m77 && (c->m77->type&(N48M77_MESH_GROUPS|N48M77_MESH_THREADS))) {
                for(uint32_t k=0;k<b->_maxO;k++)[(id<MTLRenderCommandEncoder>)self setObjectBuffer:c->buf[2][k] offset:c->off[2][k] atIndex:k];
                for(uint32_t k=0;k<b->_maxM;k++)[(id<MTLRenderCommandEncoder>)self setMeshBuffer:c->buf[3][k] offset:c->off[3][k] atIndex:k];
            }
        }
        if (!b->_inhDss && c->hasDss) [self setDepthStencilState:c->dss];
        if (!b->_inhBias && c->hasBias) [self setDepthBias:c->bias[0] slopeScale:c->bias[1] clamp:c->bias[2]];
        if (!b->_inhClip && c->hasClip) [self setDepthClipMode:c->clip];
        if (!b->_inhCull && c->hasCull) [self setCullMode:(MTLCullMode)c->cull];
        if (!b->_inhWind && c->hasWind) [self setFrontFacingWinding:(MTLWinding)c->wind];
        if (!b->_inhFill && c->hasFill) [self setTriangleFillMode:(MTLTriangleFillMode)c->fill];
        if(c->m77){[self n48M103Replay:c->m77 range:range index:index count:count];ran++;continue;}
        if(c->count>UINT32_MAX || c->instances>UINT32_MAX || (c->kind==N48ICB_DRAW && c->start>UINT32_MAX) || c->baseInstance>UINT32_MAX || (c->kind==N48ICB_DRAW_INDEXED && (c->baseVertex<INT32_MIN || c->baseVertex>INT32_MAX))) { [_cb n48Fail:@"M100 unsupported or oversized indirect render command"];break; }
        uint32_t words[5]={(uint32_t)c->count,(uint32_t)c->instances,(uint32_t)c->start,(uint32_t)c->baseInstance,0};
        if(c->kind==N48ICB_DRAW_INDEXED){words[2]=0;words[3]=(uint32_t)c->baseVertex;words[4]=(uint32_t)c->baseInstance;}
        [self n48EndPass];
        N48Buffer *selected=n48_m100_select(_cb,range,index,count,words,5);if(!selected)break;
        if(c->kind==N48ICB_DRAW)[self drawPrimitives:c->prim indirectBuffer:selected indirectBufferOffset:0];
        else if(c->kind==N48ICB_DRAW_INDEXED)[self drawIndexedPrimitives:c->prim indexType:c->indexType indexBuffer:c->indexBuffer indexBufferOffset:c->indexOffset indirectBuffer:selected indirectBufferOffset:0];
        ran++;
    }
    n48m77_restore_extra(self,extra0);
    _pso = pso0; memcpy(_sv.buf, v0, sizeof v0); memcpy(_sf.buf, f0, sizeof f0); _cull = cull0; _wind = wind0; memcpy(_bias, bias0, sizeof bias0); _dsi = dsi0;
    N48LOGR("executeCommandsInBuffer (render): %lu of %lu command(s) replayed", (unsigned long)ran, (unsigned long)r.length);
}
@end
