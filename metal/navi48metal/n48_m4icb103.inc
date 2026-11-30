/* M103: GPU range selection for CPU-authored mesh/patch commands. This is
 * called only from the M4 journal executor; no legacy method is replaced. */
static id n48_m103_specialize(id value,MTLRenderPipelineDescriptor *descriptor,id device,NSError **error) {
    N48TessPipeline *t=n48_tess_state(value);
    MTLRenderPipelineDescriptor *d=t?[t->descriptor copy]:[descriptor copy];
    d.depthAttachmentPixelFormat=descriptor.depthAttachmentPixelFormat;d.stencilAttachmentPixelFormat=descriptor.stencilAttachmentPixelFormat;
    if(!t)d.vertexDescriptor=descriptor.vertexDescriptor;
    id result=[device newRenderPipelineStateWithDescriptor:d error:error];
    id mesh=objc_getAssociatedObject(value,&n48mesh_pipeline_key);
    if(result && mesh)objc_setAssociatedObject(result,&n48mesh_pipeline_key,mesh,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return result;
}
@interface N48ComputeEncoder (M103MeshRange)
- (void)n48M103MeshRun:(N48ComputePipelineState *)p state:(N48StageState *)s uses:(NSMapTable *)uses grid:(MTLSize)g local:(MTLSize)t exact:(BOOL)exact range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count;
@end
@implementation N48ComputeEncoder (M103MeshRange)
- (void)n48M103MeshRun:(N48ComputePipelineState *)p state:(N48StageState *)s uses:(NSMapTable *)uses grid:(MTLSize)g local:(MTLSize)t exact:(BOOL)exact range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count {
    _pso=p;_st=*s;_m3Uses=uses;_m3Dirty=YES;
    [self n48M100Dispatch:g tpt:t exactThreads:exact range:range index:index count:count];
}
@end
@implementation N48RenderEncoder (M103Range)
- (void)n48M103Mesh:(MTLSize)grid objectLocal:(MTLSize)ot meshLocal:(MTLSize)mt exact:(BOOL)exact range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count {
    if(n48_m3_status()!=N48M3_ENABLED) return;
    if(_ended) { [_cb n48Fail:@"Metal 60: mesh draw after endEncoding"]; return; }
    if([_cb n48Error]) return;
    N48MeshPipeline *p=objc_getAssociatedObject(_pso,&n48mesh_pipeline_key);
    if(!p) { [_cb n48Fail:@"Metal 60: mesh draw requires mesh pipeline"]; return; }
    uint64_t m[3]={mt.width,mt.height,mt.depth},o[3]={ot.width,ot.height,ot.depth},g[3]={grid.width,grid.height,grid.depth};
    const VkPhysicalDeviceLimits *lim=&N48R.lim;
    if(!n48mesh_local(m,lim->maxComputeWorkGroupSize,lim->maxComputeWorkGroupInvocations,(uint32_t)p->maxMesh) ||
       (p->object && !n48mesh_local(o,lim->maxComputeWorkGroupSize,lim->maxComputeWorkGroupInvocations,(uint32_t)p->maxObject)) ||
       (p->meshMultiple && (mt.width*mt.height*mt.depth)%32) || (p->object && p->objectMultiple && (ot.width*ot.height*ot.depth)%32)) {
        [_cb n48Fail:@"Metal 60: threads per group outside pipeline/device limits"]; return;
    }
    n48mesh_plan plan;
    if(!n48mesh_plan_draw(&p->layout,g,p->object?o:m,exact,lim->maxComputeWorkGroupCount,lim->maxStorageBufferRange,&plan)) {
        [_cb n48Fail:@"Metal 60: mesh grid/output exceeds dispatch, 32-bit addressing or 128 MiB limits"]; return;
    }
    if(!plan.count) return;
    N48MeshBindings *b=[self n48MeshBindings];
    if(![self n48MeshCheckTextures:p->mesh state:&b->stages[0]] || (p->object && ![self n48MeshCheckTextures:p->object state:&b->stages[1]])) return;
    NSError *error=nil;
    N48Buffer *out=[[N48Buffer alloc] initWithDevice:[_cb device] length:(NSUInteger)plan.bytes options:MTLResourceStorageModeShared error:&error];
    if(!out || ![out contents]) { [_cb n48Fail:error.localizedDescription ?: @"Metal 60: output buffer allocation failed"]; return; }
    [_cb n48Retain:out];
    memset([out contents],0,(size_t)plan.bytes);
    if(p->object) { uint32_t *h=[out contents]; h[1]=plan.count; h[2]=1; h[5]=plan.count; }
    [out didModifyRange:NSMakeRange(0,(NSUInteger)plan.bytes)];
    // All compute and visibility operations occur outside the Vulkan render pass.
    if(_inPass) [self n48EndPass];
    n48_full_barrier([_cb vk]);
    uint32_t drawWords[4]={plan.vertices,plan.instances,0,0};
    N48Buffer *drawArguments=n48_m100_select(_cb,range,index,count,drawWords,4);
    if(!drawArguments)return;
    N48ComputeEncoder *compute=[[N48ComputeEncoder alloc] initWithCommandBuffer:_cb compute:0];
    if(!compute) { [_cb n48Fail:@"Metal 60: compute adapter allocation failed"]; return; }
    // Reviewer (card probe, Metal 62): Metal asserts when an encoder object is released without endEncoding, and creating the private
    // adapter made IT the command buffer's current encoder. End it on every path and hand the command buffer back to this render encoder.
#define N48MESH_END_COMPUTE do { [compute endEncoding]; [(_MTLCommandBuffer *)_cb setCurrentCommandEncoder:self]; } while(0)
    N48StageState mesh=b->stages[0],object=b->stages[1];
    mesh.buf[30]=(N48BufSlot){out,0}; mesh.buf[29]=(N48BufSlot){out,0};
    object.buf[30]=(N48BufSlot){out,0}; object.buf[29]=(N48BufSlot){out,0};
    if(p->object) {
        [compute n48M103MeshRun:p->object state:&object uses:_m3Uses grid:grid local:ot exact:exact range:range index:index count:count];
        if([_cb n48Error]) { N48MESH_END_COMPUTE; return; }
        [compute n48M103MeshRun:p->mesh state:&mesh uses:_m3Uses grid:MTLSizeMake(p->layout.cap,plan.count,1) local:mt exact:NO range:range index:index count:count];
    } else {
        MTLSize groups=MTLSizeMake(plan.groups[0],plan.groups[1],plan.groups[2]);
        [compute n48M103MeshRun:p->mesh state:&mesh uses:_m3Uses grid:groups local:mt exact:NO range:range index:index count:count];
    }
    N48MESH_END_COMPUTE;
#undef N48MESH_END_COMPUTE
    if([_cb n48Error]) return;
    n48_full_barrier([_cb vk]);
    N48BufSlot saved=_sv.buf[30]; _sv.buf[30]=(N48BufSlot){out,0};
    b->drawing=YES; _dvc=plan.vertices;
    if([self n48PrepareDraw:VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST]) n48_DrawIndirect([_cb vk],[drawArguments vkBuffer],0,1,sizeof(VkDrawIndirectCommand));
    b->drawing=NO; _sv.buf[30]=saved;
}
- (void)n48M103Tess:(NSUInteger)cp start:(NSUInteger)start count:(NSUInteger)count patches:(id)patches patchOffset:(NSUInteger)po indices:(id)indices indexOffset:(NSUInteger)io indexed:(BOOL)indexed instances:(NSUInteger)instances base:(NSUInteger)base range:(N48Buffer *)range index:(NSUInteger)index countLimit:(NSUInteger)countLimit {
    if(_ended || [_cb n48Error]){if(_ended)[_cb n48Fail:@"Metal 67: patch draw after endEncoding"];return;}
    N48TessPipeline *p=n48_tess_state(_pso);uint32_t vertices;
    if(!p || cp!=p->cp || !n48t_draw(cp,start,count,instances,base,&vertices) || !n48t_index_kind(p->descriptor.tessellationControlPointIndexType,indexed,cp)){[_cb n48Fail:@"Metal 67: patch draw/pipeline shape, index type or arithmetic mismatch"];return;}
    if(!count || !instances)return;
    N48TessBindings *b=[self n48TessBindings];
    if(![self n48TessBuffer:b->factor offset:b->offset alignment:4])return;
    if(patches && (![self n48TessBuffer:patches offset:po alignment:4] || !n48t_index_range(po,start,count,4,[patches length]))){[_cb n48Fail:@"Metal 67: patch index range exceeds buffer"];return;}
    unsigned it=(unsigned)p->descriptor.tessellationControlPointIndexType,iw=it==1?2:4;
    if(indexed && (![self n48TessBuffer:indices offset:io alignment:iw] || (!patches && !n48t_index_range(io,start*cp,count*cp,iw,[indices length])))){[_cb n48Fail:@"Metal 67: control-point index range exceeds buffer"];return;}
    uint64_t factorEnd;
    if(!n48t_factor_offset((unsigned)p->descriptor.tessellationFactorStepFunction&2,p->quad,b->offset,b->stride,0,instances-1,[b->factor length],&factorEnd)){[_cb n48Fail:@"Metal 67: factor instance range exceeds buffer"];return;}
    if(!patches && !n48t_factor_offset((unsigned)p->descriptor.tessellationFactorStepFunction,p->quad,b->offset,b->stride,start+count-1,instances-1,[b->factor length],&factorEnd)){[_cb n48Fail:@"Metal 67: factor range exceeds buffer"];return;}
    uint32_t params[N48T_WORDS]={0};params[0]=(uint32_t)start;params[1]=(uint32_t)base;params[2]=patches?1:0;params[3]=(uint32_t)p->descriptor.tessellationFactorStepFunction;
    params[4]=(uint32_t)b->stride;params[5]=(uint32_t)b->offset;float scale=p->descriptor.isTessellationFactorScaleEnabled?b->scale:1,maximum=(float)p->descriptor.maxTessellationFactor;
    memcpy(&params[6],&scale,4);memcpy(&params[7],&maximum,4);params[8]=(uint32_t)io;params[9]=(uint32_t)po;params[10]=indexed?it:0;
    [self n48EndPass];uint32_t words[4]={vertices,(uint32_t)instances,0,(uint32_t)base};
    N48Buffer *drawArguments=n48_m100_select(_cb,range,index,countLimit,words,4);if(!drawArguments)return;
    [(_MTLCommandBuffer *)_cb setCurrentCommandEncoder:self];
    N48StageState saved=_sv;
    for(NSNumber *slot in p->package[@"attribute_buffers"]) {unsigned k=slot.unsignedIntValue;if(k>=27 || ![self n48TessBuffer:_sv.buf[k].b offset:_sv.buf[k].off alignment:4])return;params[16+k]=(uint32_t)_sv.buf[k].off;}
    N48Buffer *upload=nil;NSUInteger offset=0;if(![_cb n48Bytes:params length:sizeof params buffer:&upload offset:&offset])return;
    // Generated stages see whole buffers; the upload ring offset remains aligned.
    for(NSNumber *slot in p->package[@"attribute_buffers"])_sv.buf[slot.unsignedIntValue].off=0;
    _sv.buf[27]=(N48BufSlot){b->factor,0};_sv.buf[28]=(N48BufSlot){patches,0};_sv.buf[29]=(N48BufSlot){indices,0};_sv.buf[30]=(N48BufSlot){upload,offset};
    [_cb n48Retain:patches];[_cb n48Retain:indices];[_cb n48Retain:b->factor];_dvc=vertices;
    if([self n48PrepareDraw:VK_PRIMITIVE_TOPOLOGY_PATCH_LIST])n48_DrawIndirect([_cb vk],[drawArguments vkBuffer],0,1,sizeof(VkDrawIndirectCommand));
    _sv=saved;
}
- (void)n48M103Replay:(N48M77ICBDraw *)p range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count {
    n48_indirect_entries();
    if(!n48_DrawIndirect || !N48R.indirectFirstInstance){[_cb n48Fail:@"M103 indirect draw entry point unavailable"];return;}
    if(p->type==N48M77_PATCH || p->type==N48M77_INDEXED_PATCH) {
        [self setTessellationFactorBuffer:p->factors offset:p->factorOffset instanceStride:p->factorStride];
        [self n48M103Tess:p->cp start:p->start count:p->count patches:p->patches patchOffset:p->patchOffset indices:p->indices indexOffset:p->indexOffset indexed:p->type==N48M77_INDEXED_PATCH instances:p->instances base:p->base range:range index:index countLimit:count];
    } else if(p->type==N48M77_MESH_GROUPS || p->type==N48M77_MESH_THREADS) {
        [self n48M103Mesh:p->grid objectLocal:p->objectLocal meshLocal:p->meshLocal exact:p->type==N48M77_MESH_THREADS range:range index:index count:count];
    } else [_cb n48Fail:@"M103 unknown mesh/patch ICB command type"];
    [(_MTLCommandBuffer *)_cb setCurrentCommandEncoder:self];
}
@end
