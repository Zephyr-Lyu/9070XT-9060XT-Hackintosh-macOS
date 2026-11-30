#include "n48_m4map105.inc"
#include "n48_m4visibility106.inc"
static id n48_m103_specialize(id,MTLRenderPipelineDescriptor *,id,NSError **);
// M103: a dedicated M4 encoder reuses legacy attachment/descriptor/query handling.
// The extra pipeline and draw operations are unreachable from an M3 encoder.
typedef struct { uint32_t count,line,clamp;float lo,hi; VkRenderPass pass105;uint64_t compatibility105;uint32_t viewMask105; } n48m103_raster;
@interface N48RenderPipelineState (M103Raster)
- (VkPipeline)n48M103Pipeline:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front ds:(uint32_t)dk options:(const n48m103_raster *)options;
@end
@implementation N48RenderPipelineState (M103Raster)
- (VkPipeline)n48M103Build:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front ds:(uint32_t)dk options:(const n48m103_raster *)options error:(NSError **)err {
    VkPipelineShaderStageCreateInfo st[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = _vs, .pName = _vep },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = _fs, .pName = _fep } };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = _nvib, .pVertexBindingDescriptions = _vib, .vertexAttributeDescriptionCount = _nvia, .pVertexAttributeDescriptions = _via };
    BOOL strip = topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;   // Metal restarts indexed strips at the max index value
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = topo, .primitiveRestartEnable = strip };
    VkPipelineViewportStateCreateInfo vps = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = options->count, .scissorCount = options->count };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = cull, .frontFace = front, .lineWidth = 1.0f, .depthBiasEnable = _pc.depthBias ? VK_TRUE : VK_FALSE };   // bundle 10: the bias VALUES are dynamic (setDepthBias:), on for depth pipelines only
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = (VkSampleCountFlagBits)_pc.samples, .alphaToCoverageEnable = _pc.alphaToCoverage ? VK_TRUE : VK_FALSE };
    n48ds_vk_t dv; n48ds_decode(dk, &dv);
    VkPipelineDepthStencilStateCreateInfo dss = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = dv.depthTest ? VK_TRUE : VK_FALSE, .depthWriteEnable = dv.depthWrite ? VK_TRUE : VK_FALSE, .depthCompareOp = (VkCompareOp)dv.depthCompareOp, .stencilTestEnable = dv.stencilTest ? VK_TRUE : VK_FALSE,
        .front = { (VkStencilOp)dv.front.failOp, (VkStencilOp)dv.front.passOp, (VkStencilOp)dv.front.depthFailOp, (VkCompareOp)dv.front.compareOp, 0, 0, 0 },
        .back = { (VkStencilOp)dv.back.failOp, (VkStencilOp)dv.back.passOp, (VkStencilOp)dv.back.depthFailOp, (VkCompareOp)dv.back.compareOp, 0, 0, 0 } };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = _na, .pAttachments = _cba };
    VkDynamicState dyn[9]; for (unsigned i = 0; i < _pc.ndyn && i < 8; i++) dyn[i] = (VkDynamicState)_pc.dyn[i];   // bundle 10: viewport, scissor, blend constants (+ stencil masks / reference and depth bias for a depth/stencil pipeline)
    VkPipelineDynamicStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = _pc.ndyn, .pDynamicStates = dyn };
    rs.polygonMode=options->line?VK_POLYGON_MODE_LINE:VK_POLYGON_MODE_FILL;
    rs.depthClampEnable=options->clamp;
    dss.depthBoundsTestEnable=options->lo!=0 || options->hi!=1;
    dss.minDepthBounds=options->lo;dss.maxDepthBounds=options->hi;
    VkGraphicsPipelineCreateInfo gpc = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st, .pVertexInputState = &vi,
        .pInputAssemblyState = &ia, .pViewportState = &vps, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = _pc.hasDS ? &dss : NULL, .pColorBlendState = &cb,
        .pDynamicState = &ds, .layout = _pl, .renderPass = options->pass105 ?: _rp };
    VkPipelineShaderStageCreateInfo ts[4]; VkPipelineTessellationStateCreateInfo tess;
    if (n48_tess_graphics(self,&gpc,ts,&tess)) ia.topology=VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
    VkPipeline p = VK_NULL_HANDLE; uint64_t t_ = n48_now(); VkResult r = vkCreateGraphicsPipelines(N48R.dev, N48R.pc, 1, &gpc, NULL, &p); n48t_add(&T1.gfx, n48_now() - t_); atomic_fetch_add(&n48_pipes_new, 1);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(47, [NSString stringWithFormat:@"vkCreateGraphicsPipelines = %d", r]); return VK_NULL_HANDLE; }
    return p;
}
- (VkPipeline)n48M103Pipeline:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front ds:(uint32_t)dk options:(const n48m103_raster *)options {
    uint32_t key[8]={topo,cull,front,dk,options->count,options->line,options->clamp,0};
    NSMutableData *data=[NSMutableData dataWithBytes:key length:sizeof key];
    [data appendBytes:&options->lo length:sizeof(float)];[data appendBytes:&options->hi length:sizeof(float)];
    [data appendBytes:&options->compatibility105 length:sizeof(options->compatibility105)];
    [data appendBytes:&options->viewMask105 length:sizeof(options->viewMask105)];
    [_lock lock];NSValue *value=_variants[data];
    if(!value) { NSError *error=nil;VkPipeline p=[self n48M103Build:topo cull:cull front:front ds:dk options:options error:&error];if(p){value=[NSValue valueWithPointer:(void *)p];_variants[data]=value;} }
    [_lock unlock];return value?(VkPipeline)value.pointerValue:VK_NULL_HANDLE;
}
@end
@interface N48RenderEncoder (M103ICBState)
- (void)executeCommandsInBuffer:(id)buffer withRange:(NSRange)range;
- (void)n48M100Execute:(N48IndirectCommandBuffer *)icb range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count;
@end
@interface N48M103RenderEncoder : N48RenderEncoder {
    N48M106Visibility *_visibility106;
    MTLViewport _views103[16];MTLScissorRect _scissors103[16];NSUInteger _viewCount103,_scissorCount103;
    uint32_t _line103,_clamp103;float _lo103,_hi103;BOOL _bounds103;
    NSData *_map105;NSMutableDictionary *_mappedPasses105;VkRenderPass _pass105;uint32_t _logical105,_viewMask105,_arrayLayers105;
}
- (void)setDepthTestMinBound:(float)lo maxBound:(float)hi;
- (void)n48M105Map:(NSData *)map logicalCount:(uint32_t)count;
- (void)n48M105Views:(uint32_t)mask;
@end
@interface N48M105AttachmentViews : NSObject { @public VkImageView views[9];NSArray *textures; }
@end
@implementation N48M105AttachmentViews
- (void)dealloc { for(unsigned i=0;i<9;i++)if(views[i])vkDestroyImageView(N48R.dev,views[i],NULL); }
@end
@implementation N48M103RenderEncoder
#include "n48_m4map105_encoder.inc"
#include "n48_m4visibility106_encoder.inc"
- (void)setViewport:(MTLViewport)v { [super setViewport:v];_views103[0]=v;_viewCount103=1; }
- (void)setViewports:(const MTLViewport *)v count:(NSUInteger)n { memcpy(_views103,v,n*sizeof(*v));_viewCount103=n;[super setViewport:v[0]]; }
- (void)setScissorRect:(MTLScissorRect)r { [super setScissorRect:r];_scissors103[0]=r;_scissorCount103=1; }
- (void)setScissorRects:(const MTLScissorRect *)r count:(NSUInteger)n { memcpy(_scissors103,r,n*sizeof(*r));_scissorCount103=n;[super setScissorRect:r[0]]; }
- (void)setTriangleFillMode:(MTLTriangleFillMode)mode { if(!n48m103_mode(mode,n48m103_features.fillModeNonSolid)){[_cb n48Fail:@"M103 unsupported fill mode"];return;}_line103=(uint32_t)mode; }
- (void)setDepthClipMode:(NSUInteger)mode { if(!n48m103_mode(mode,n48m103_features.depthClamp)){[_cb n48Fail:@"M103 unsupported depth clip mode"];return;}_clamp103=(uint32_t)mode; }
- (void)setDepthTestMinBound:(float)lo maxBound:(float)hi { _lo103=lo;_hi103=hi;_bounds103=YES; }
- (void)executeCommandsInBuffer:(id)buffer withRange:(NSRange)range {
    uint32_t line=_line103,clamp=_clamp103;
    [super executeCommandsInBuffer:buffer withRange:range];
    _line103=line;_clamp103=clamp;
}
- (void)n48M100Execute:(N48IndirectCommandBuffer *)icb range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count {
    uint32_t line=_line103,clamp=_clamp103;
    [super n48M100Execute:icb range:range index:index count:count];
    _line103=line;_clamp103=clamp;
}
- (BOOL)n48PrepareDraw:(VkPrimitiveTopology)topo {
    // Disable the parent's last-bound cache: this method binds its own variant.
    _dcOn=NO;
    if(_map105) { const uint32_t *map=_map105.bytes;for(unsigned i=0;i<8;i++)_sf.att[i]=i<_logical105?_tex[map[i]]:nil; }
    else for(unsigned i=0;i<8;i++)_sf.att[i]=i<_na?_tex[i]:nil;
    if(![super n48PrepareDraw:topo])return NO;
    if([_cb n48Error])return NO;
    uint32_t count=(uint32_t)MAX(MAX(_viewCount103,_scissorCount103),1);
    uint64_t compatibility105=0;
    if(_map105 || _viewMask105){NSData *identity=_map105 ?: n48_m105_identity();const uint32_t *map=identity.bytes;compatibility105=(1ull<<40)|((uint64_t)_na<<24)|((uint64_t)_logical105<<28)|((uint64_t)_fetch<<32);for(unsigned i=0;i<8;i++)compatibility105|=(uint64_t)map[i]<<(3*i);}
    n48m103_raster options={count,_line103,_clamp103,_bounds103?_lo103:0,_bounds103?_hi103:1,(_map105 || _viewMask105)?_pass105:VK_NULL_HANDLE,compatibility105,_viewMask105};
    if(count>1 || _line103 || _clamp103 || options.lo!=0 || options.hi!=1 || _map105 || _viewMask105) {
        VkFrontFace front=_wind==MTLWindingCounterClockwise?VK_FRONT_FACE_COUNTER_CLOCKWISE:VK_FRONT_FACE_CLOCKWISE;
        VkPipeline p=[_pso n48M103Pipeline:topo cull:_vkCull front:front ds:[_pso n48DSKey:&_dsi] options:&options];
        if(!p){[_cb n48Fail:@"M103 raster pipeline variant creation failed"];return NO;}
        vkCmdBindPipeline([_cb vk],VK_PIPELINE_BIND_POINT_GRAPHICS,p);
    }
    if(count>1) {
        VkViewport views[16];VkRect2D scissors[16];
        for(uint32_t i=0;i<count;i++) {
            MTLViewport v=i<_viewCount103?_views103[i]:_vp;MTLScissorRect r=i<_scissorCount103?_scissors103[i]:_sr;
            views[i]=(VkViewport){v.originX,v.originY+v.height,v.width,-v.height,v.znear,v.zfar};
            scissors[i]=(VkRect2D){{(int32_t)r.x,(int32_t)r.y},{(uint32_t)r.width,(uint32_t)r.height}};
        }
        vkCmdSetViewport([_cb vk],0,count,views);vkCmdSetScissor([_cb vk],0,count,scissors);_dc.dynValid=0;   // Metal 186: the cached viewport/scissor no longer hold
    }
    return YES;
}
@end
