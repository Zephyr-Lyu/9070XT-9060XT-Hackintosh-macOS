// Metal 51: deferred colour-render adapter; all GPU work stays in N48RenderEncoder.
#include "n48_m4render.h"
static n48m4render_texture n48_m4_render_texture(N48Texture *texture) {
    if(!texture) return (n48m4render_texture){0};
    MTLTextureType type=texture.textureType;
    int dimension=(type==MTLTextureType1D||type==MTLTextureType1DArray)?1:(type==MTLTextureType3D?3:2);
    return (n48m4render_texture){(uint64_t)(uintptr_t)(__bridge void *)[texture n48Base],texture.width,texture.height,texture.mipmapLevelCount,[texture n48Layers],[texture n48Samples],texture.pixelFormat,dimension,[texture n48IsView]};
}
static BOOL n48_m4_render_texture_valid(id texture,id device) {
    return !texture || ([texture isKindOfClass:[N48Texture class]] && [texture device]==device && ([(N48Texture *)texture n48OwnMemory] || [(N48Texture *)texture n48IsIOS]) && n48_fmt([texture pixelFormat])!=NULL);
}
API_AVAILABLE(macos(26.0))
static MTLRenderPassDescriptor *n48_m4_render_pass(MTL4RenderPassDescriptor *input,id device,n48m4render_info *info,NSString **reason) {
    if(![input isKindOfClass:[MTL4RenderPassDescriptor class]]) { *reason=@"render pass descriptor is nil or has the wrong class"; return nil; }
    MTL4RenderPassDescriptor *descriptor=[input copy],*defaults=[MTL4RenderPassDescriptor new];
    MTLRenderPassDescriptor *legacy=[MTLRenderPassDescriptor renderPassDescriptor];
    if(!descriptor || !defaults || !legacy) { *reason=@"render pass descriptor allocation failed"; return nil; }
    // Metal 51: defaults come from the SDK object; no guessed numeric defaults.
    #define N48_M4_PASS_DEFAULT(field) if(descriptor.field!=defaults.field) { *reason=@"render pass field " #field " is unsupported at a nondefault value"; return nil; }
    if(descriptor.renderTargetArrayLength>MIN(32u,N48R.lim.maxFramebufferLayers) || (descriptor.renderTargetArrayLength>1 && (!n48m105_multiview || descriptor.depthAttachment.texture || descriptor.stencilAttachment.texture || descriptor.visibilityResultBuffer))) { *reason=@"M105 layered pass requires enabled multiview, color attachments only and no visibility queries";return nil; }
    legacy.renderTargetArrayLength=descriptor.renderTargetArrayLength;
    N48_M4_PASS_DEFAULT(imageblockSampleLength)
    N48_M4_PASS_DEFAULT(threadgroupMemoryLength)
    N48_M4_PASS_DEFAULT(tileWidth)
    N48_M4_PASS_DEFAULT(tileHeight)
    N48_M4_PASS_DEFAULT(defaultRasterSampleCount)
    N48_M4_PASS_DEFAULT(renderTargetWidth)
    N48_M4_PASS_DEFAULT(renderTargetHeight)
    N48_M4_PASS_DEFAULT(rasterizationRateMap)
    if(descriptor.visibilityResultBuffer && (![descriptor.visibilityResultBuffer isKindOfClass:[N48Buffer class]] || descriptor.visibilityResultBuffer.device!=device)) { *reason=@"M106 visibility destination requires a same-device buffer"; return nil; }
    if(descriptor.visibilityResultType!=MTLVisibilityResultTypeReset && descriptor.visibilityResultType!=MTLVisibilityResultTypeAccumulate) { *reason=@"M103 invalid visibility result type"; return nil; }
    legacy.visibilityResultBuffer=descriptor.visibilityResultBuffer;legacy.visibilityResultType=descriptor.visibilityResultType;
    #undef N48_M4_PASS_DEFAULT
    if([descriptor getSamplePositions:NULL count:0]) { *reason=@"render pass custom sample positions are unsupported"; return nil; }
    // M81: the legacy backend owns DS attachment/layout/coherency operations.
    if(descriptor.depthAttachment.resolveTexture || descriptor.stencilAttachment.resolveTexture) { *reason=@"M81 depth/stencil resolve modes are not adapted"; return nil; }
    legacy.depthAttachment=[descriptor.depthAttachment copy];legacy.stencilAttachment=[descriptor.stencilAttachment copy];
    n48m4render_attachment attachments[8]={0};
    for(NSUInteger i=0;i<8;i++) {
        MTLRenderPassColorAttachmentDescriptor *a=descriptor.colorAttachments[i];
        if(!n48_m4_render_texture_valid(a.texture,device) || !n48_m4_render_texture_valid(a.resolveTexture,device)) { *reason=@"render attachments require same-device driver-owned uncompressed colour textures"; return nil; }
        if(a.texture && ((!(a.texture.usage&MTLTextureUsageRenderTarget) && !a.texture.iosurface) || a.texture.pixelFormat==MTLPixelFormatA8Unorm))   /* Metal 82 (reviewer): a CAMetalLayer drawable's texture comes with usage 0 (card: "drawable render target refused"); an IOSurface texture is a render target by construction, as on the legacy path */ { *reason=@"color attachment requires render-target usage and a renderable colour format"; return nil; }
        if(a.texture && descriptor.renderTargetArrayLength>1 && (a.resolveTexture || a.texture.textureType!=MTLTextureType2DArray || descriptor.renderTargetArrayLength>[((N48Texture *)a.texture) n48Layers]-MIN(a.slice,[((N48Texture *)a.texture) n48Layers]))) { *reason=@"M105 layered color extent or resolve unsupported";return nil; }
        MTLClearColor c=a.clearColor;
        attachments[i]=(n48m4render_attachment){n48_m4_render_texture((N48Texture *)a.texture),n48_m4_render_texture((N48Texture *)a.resolveTexture),a.level,a.slice,a.depthPlane,a.resolveLevel,a.resolveSlice,a.resolveDepthPlane,a.loadAction,a.storeAction,a.storeActionOptions,{c.red,c.green,c.blue,c.alpha}};
        legacy.colorAttachments[i]=[a copy];
    }
    enum n48m4render_error result=n48m4render_pass(attachments,descriptor.renderTargetWidth,descriptor.renderTargetHeight,N48R.lim.maxFramebufferWidth,N48R.lim.maxFramebufferHeight,info);
    if(result!=N48M4RENDER_OK) { *reason=[NSString stringWithUTF8String:n48m4render_reason(result)]; return nil; }
    for(MTLRenderPassAttachmentDescriptor *a in @[descriptor.depthAttachment,descriptor.stencilAttachment]) {
        if(!a.texture)continue;
        N48Texture *t=(id)a.texture;uint32_t dimensions[2];
        if(![t isKindOfClass:[N48Texture class]] || t.device!=device || ![t n48IsDS] || (t.textureType!=MTLTextureType2D && t.textureType!=MTLTextureType2DMultisample) || [t n48IsView] || !(t.usage&MTLTextureUsageRenderTarget) ||
           n48m4render_surface(&(n48m4render_texture){(uint64_t)(uintptr_t)(__bridge void *)t,t.width,t.height,t.mipmapLevelCount,[t n48Layers],[t n48Samples],t.pixelFormat,2,0},a.level,a.slice,a.depthPlane,dimensions) ||
           dimensions[0]!=info->width || dimensions[1]!=info->height || [t n48Samples]!=info->samples || a.loadAction>MTLLoadActionClear || a.storeAction>MTLStoreActionStore || a.storeActionOptions) {
            *reason=@"M81 depth/stencil attachment requires matching size/samples, root DS texture, load/store and render-target usage";return nil;
        }
    }
    if(!isfinite(descriptor.depthAttachment.clearDepth) || descriptor.depthAttachment.clearDepth<0 || descriptor.depthAttachment.clearDepth>1) { *reason=@"M81 clearDepth outside [0,1]";return nil; }
    double viewport[6]={0,0,info->width,info->height,0,1};
    result=n48m4render_viewport(viewport,N48R.lim.maxViewportDimensions,N48R.lim.viewportBoundsRange);
    if(result==N48M4RENDER_OK) result=n48m4render_scissor(0,0,info->width,info->height,info->width,info->height);
    if(result!=N48M4RENDER_OK) { *reason=[NSString stringWithUTF8String:n48m4render_reason(result)]; return nil; }
    return legacy;
}

API_AVAILABLE(macos(26.0))
@interface N48M4RenderSlot : NSObject { @public id<MTLRenderCommandEncoder> render; }
@end
@implementation N48M4RenderSlot @end
API_AVAILABLE(macos(26.0))
@interface N48M4RenderEncoder : NSObject <MTL4RenderCommandEncoder> {
    N48M4CommandBuffer *_owner; N48M4Record *_record; N48M4RenderSlot *_slot;
    MTLRenderPassDescriptor *_descriptor; n48m4render_info _info; n48m4encoder _encoder;
    N48RenderPipelineState *_dsSource,*_dsPipeline;
    BOOL _mappingAllowed105;NSData *_mapping105,*_views105;
    N48RenderPipelineState *_strideSource,*_stridePipeline; NSData *_strideKey;
    N48RenderPipelineState *_pipeline; N48M4ArgumentTable *_vertexArguments,*_fragmentArguments,*_emptyArguments,*_objectArguments,*_meshArguments; NSString *_label;
}
- (instancetype)initWithOwner:(N48M4CommandBuffer *)owner record:(N48M4Record *)record descriptor:(MTL4RenderPassDescriptor *)descriptor reason:(NSString **)reason;
- (void)n48Fail:(NSString *)reason selector:(SEL)selector;
- (void)n48Append:(void (^)(N48CommandBuffer *,id<MTLRenderCommandEncoder>))block selector:(SEL)selector;
- (void)n48Draw:(void (^)(id<MTLRenderCommandEncoder>))draw work:(BOOL)work selector:(SEL)selector;
@end
@implementation N48M4RenderEncoder
- (instancetype)initWithOwner:(N48M4CommandBuffer *)owner record:(N48M4Record *)record descriptor:(MTL4RenderPassDescriptor *)descriptor reason:(NSString **)reason {
    self=[super init]; if(!self) { *reason=@"render encoder allocation failed"; return nil; }
    _owner=owner; _record=record; n48m4encoder_init(&_encoder);
    _descriptor=n48_m4_render_pass(descriptor,record->_context->_device,&_info,reason); if(!_descriptor) return nil;
    _mappingAllowed105=descriptor.supportColorAttachmentMapping;_mapping105=n48_m105_identity();
    _slot=[N48M4RenderSlot new];
    MTL4ArgumentTableDescriptor *empty=[MTL4ArgumentTableDescriptor new];
    empty.maxBufferBindCount=0; empty.maxTextureBindCount=0; empty.maxSamplerStateBindCount=0; empty.initializeBindings=YES;
    _emptyArguments=[[N48M4ArgumentTable alloc] initWithDevice:record->_context->_device descriptor:empty];
    if(!_slot || !_emptyArguments) { *reason=@"render state allocation failed"; return nil; }
    N48M4RenderSlot *slot=_slot; MTLRenderPassDescriptor *pass=_descriptor; NSUInteger count=_info.count; __weak N48M4Record *residentRecord=record;
    @synchronized(record) { [record->_commands addObject:[^(N48CommandBuffer *legacy) {
        if([legacy n48Error]) return;
        // Metal 51: metadata alone cannot prove view allocation succeeded. The
        // legacy getter falls back to its sampling view on failure, which is not
        // an exact attachment view for multi-level or layered images.
        for(NSUInteger i=0;i<count;i++) {
            MTLRenderPassColorAttachmentDescriptor *attachment=pass.colorAttachments[i];
            N48Texture *texture=(N48Texture *)attachment.texture;
            BOOL layered=texture.textureType!=MTLTextureType2D && texture.textureType!=MTLTextureType2DMultisample;
            VkImageView view=[texture n48AttViewLevel:(uint32_t)attachment.level layer:(uint32_t)attachment.slice];
            if(!view || (n48m4render_dedicated_view(texture.mipmapLevelCount,[texture n48Layers],layered) && view==[texture vkView])) {
                [legacy n48Fail:@"Metal 51: attachment view allocation failed; sampling-view fallback refused"]; return;
            }
        }
        slot->render=(id<MTLRenderCommandEncoder>)[[N48M103RenderEncoder alloc] initWithCommandBuffer:legacy descriptor:pass];
        if(!slot->render) [legacy n48Fail:@"Metal 51: legacy render encoder creation failed"];
        else n48_m81_use_residency(slot->render,residentRecord);
    } copy]]; }
    return self;
}
- (NSString *)label { N48_M4_GUARD(nil); @synchronized(_record) { return _label; } }
- (void)setLabel:(NSString *)label { N48_M4_GUARD((void)0); @synchronized(_record) { _label=[label copy]; } }
- (id<MTL4CommandBuffer>)commandBuffer { N48_M4_GUARD(nil); return _owner; }
- (NSUInteger)tileWidth { N48_M4_GUARD(0); return 0; }
- (NSUInteger)tileHeight { N48_M4_GUARD(0); return 0; }
- (void)n48Fail:(NSString *)reason selector:(SEL)selector { [_record fail:reason selector:selector]; }
- (void)n48Append:(void (^)(N48CommandBuffer *,id<MTLRenderCommandEncoder>))block selector:(SEL)selector {
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { [_record fail:@"render encoder is ended or its recording is invalid" selector:selector]; N48_ONCE("Metal 51: operation on ended/invalid render encoder refused"); return; }
        N48M4RenderSlot *slot=_slot;
        [_record->_commands addObject:[^(N48CommandBuffer *legacy) { if(![legacy n48Error]) block(legacy,slot->render); } copy]];
    } }
}
- (void)endEncoding {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(![_record check:n48m4encoder_close(&_record->_state,&_encoder) selector:_cmd]) N48_ONCE("Metal 51 render endEncoding: invalid encoder state");
        N48M4RenderSlot *slot=_slot;
        [_record->_commands addObject:[^(N48CommandBuffer *legacy) { (void)legacy; [slot->render endEncoding]; slot->render=nil; } copy]];
    } }
}
- (void)insertDebugSignpost:(NSString *)string { N48_M4_GUARD((void)0); (void)string; }
- (void)pushDebugGroup:(NSString *)string { N48_M4_GUARD((void)0); (void)string; }
- (void)popDebugGroup { N48_M4_GUARD((void)0); }
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipelineState {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { N48_M4_COMMAND_REFUSE(@"pipeline setter requires an active render encoder"); }
        // Metal 51: the compiler returns a protocol facade around this same PSO.
        N48RenderPipelineState *legacy=[pipelineState isKindOfClass:[N48M4RenderPipelineState class]] ? [(N48M4RenderPipelineState *)pipelineState n48M4LegacyRenderPipeline] : ([pipelineState isKindOfClass:[N48RenderPipelineState class]] ? (N48RenderPipelineState *)pipelineState : nil);
        if(!legacy || [(id<MTLRenderPipelineState>)legacy device]!=_record->_context->_device) { N48_M4_COMMAND_REFUSE(@"render pipeline class or device is invalid"); }
        _pipeline=legacy;
    } }
}
- (void)setArgumentTable:(id<MTL4ArgumentTable>)argumentTable atStages:(MTLRenderStages)stages {
    N48_M4_GUARD((void)0);
    _Static_assert(MTLRenderStageVertex==1 && MTLRenderStageFragment==2 && MTLStageVertex==1 && MTLStageFragment==2,"Metal 51: render stage masks match the pure validator");
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { N48_M4_COMMAND_REFUSE(@"argument table setter requires an active render encoder"); }
        if(!stages || (stages & ~(MTLRenderStageVertex|MTLRenderStageFragment|MTLRenderStageObject|MTLRenderStageMesh)) || (argumentTable && (![argumentTable isKindOfClass:[N48M4ArgumentTable class]] || argumentTable.device!=_record->_context->_device))) { N48_M4_COMMAND_REFUSE(@"argument table device/class or render stages are unsupported"); }
        if(stages&MTLRenderStageVertex) _vertexArguments=(N48M4ArgumentTable *)argumentTable;
        if(stages&MTLRenderStageFragment) _fragmentArguments=(N48M4ArgumentTable *)argumentTable;
        if(stages&MTLRenderStageObject) _objectArguments=(N48M4ArgumentTable *)argumentTable;
        if(stages&MTLRenderStageMesh) _meshArguments=(N48M4ArgumentTable *)argumentTable;
    } }
}
- (void)n48Draw:(void (^)(id<MTLRenderCommandEncoder>))draw work:(BOOL)work selector:(SEL)selector {
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { [_record fail:@"draw requires an active render encoder" selector:selector]; N48_ONCE("Metal 51: draw on invalid render encoder refused"); return; }
        N48M4ArgumentTable *vertexSnapshot=[(_vertexArguments ?: _emptyArguments) n48Snapshot],*fragmentSnapshot=[(_fragmentArguments ?: _emptyArguments) n48Snapshot];
        NSError *bindingError=[vertexSnapshot n48Error] ?: [fragmentSnapshot n48Error];
        if(!vertexSnapshot || !fragmentSnapshot || bindingError) { [_record fail:bindingError.localizedDescription ?: @"render table snapshot allocation failed" selector:selector]; N48_ONCE("Metal 51 render argument table refused"); return; }
        N48RenderPipelineState *pipeline=[_pipeline n48Real] ?: _pipeline;
        NSData *mapping105=n48_m105_inherits(pipeline)?_mapping105:nil;
        MTLRenderPipelineDescriptor *descriptor=[pipeline n48M4Descriptor];
        NSString *specializationError=nil;
        NSUInteger strides[31]={0};BOOL dynamicStride=NO;
        for(NSUInteger i=0;i<31;i++)if(descriptor.vertexDescriptor.layouts[i].stride==MTLBufferLayoutStrideDynamic) {
            dynamicStride=YES;
            if(![vertexSnapshot n48Stride:i value:&strides[i]] || strides[i]>N48R.lim.maxVertexInputBindingStride) {
                [self n48Fail:@"M95 missing/out-of-range dynamic attribute stride" selector:selector];return;
            }
        }
        if(dynamicStride) {
            NSData *key=[NSData dataWithBytes:strides length:sizeof strides];
            if(_strideSource!=pipeline || ![_strideKey isEqual:key]) {
                MTLRenderPipelineDescriptor *specialized=[descriptor copy];specialized.vertexDescriptor=[descriptor.vertexDescriptor copy];
                for(NSUInteger i=0;i<31;i++)if(specialized.vertexDescriptor.layouts[i].stride==MTLBufferLayoutStrideDynamic)specialized.vertexDescriptor.layouts[i].stride=strides[i];
                NSError *error=nil;_strideSource=pipeline;_strideKey=key;
                _stridePipeline=(id)[_record->_context->_device newRenderPipelineStateWithDescriptor:specialized error:&error];
                if(error)specializationError=error.localizedDescription;
            }
            pipeline=_stridePipeline;descriptor=[pipeline n48M4Descriptor];
        }
        if(pipeline && (_descriptor.depthAttachment.texture || _descriptor.stencilAttachment.texture)) {
            MTLPixelFormat depth=_descriptor.depthAttachment.texture.pixelFormat,stencil=_descriptor.stencilAttachment.texture.pixelFormat;
            if(descriptor.depthAttachmentPixelFormat!=depth || descriptor.stencilAttachmentPixelFormat!=stencil) {
                if(_dsSource!=pipeline) {
                    MTLRenderPipelineDescriptor *specialized=[descriptor copy];specialized.depthAttachmentPixelFormat=depth;specialized.stencilAttachmentPixelFormat=stencil;
                    NSError *error=nil;_dsSource=pipeline;_dsPipeline=(id)[_record->_context->_device newRenderPipelineStateWithDescriptor:specialized error:&error];
                    if(error)specializationError=error.localizedDescription;
                }
                pipeline=_dsPipeline;descriptor=[pipeline n48M4Descriptor];
            }
        }
        NSData *views105=[_views105 copy];uint32_t viewMask105=0;
        if(views105){
            if([objc_getAssociatedObject(_pipeline,&n48_m105_amplification_key) unsignedIntegerValue]<2){[self n48Fail:@"M105 amplification exceeds pipeline maximum" selector:selector];return;}
            NSError *error=nil;pipeline=n48_m105_views_pipeline(pipeline,views105,&error);descriptor=[pipeline n48M4Descriptor];if(error)specializationError=error.localizedDescription;
            const uint32_t *v=views105.bytes;viewMask105=(1u<<v[0])|(1u<<v[2]);
        }
        NSString *reason=specializationError ?: n48_m4_render_pipeline_error(descriptor);
        if(_descriptor.renderTargetArrayLength>1 && [pipeline fetch])reason=@"M105 layered framebuffer-fetch descriptors are not implemented";
        if(descriptor && (descriptor.depthAttachmentPixelFormat!=_descriptor.depthAttachment.texture.pixelFormat || descriptor.stencilAttachmentPixelFormat!=_descriptor.stencilAttachment.texture.pixelFormat))reason=@"M81 depth/stencil pipeline formats do not match attachments";
        if(!pipeline || [pipeline n48M4Fallback]) reason=specializationError ?: @"draw requires a real render pipeline; placeholder/fallback pipelines are refused";
        uint64_t formats[8]={0};
        if(!reason) {
            for(NSUInteger i=0;i<8;i++) formats[i]=descriptor.colorAttachments[i].pixelFormat;
            enum n48m4render_error result=mapping105 ? (([pipeline n48SampleCount]==_info.samples && n48m105_map_formats(formats,_info.formats,mapping105.bytes))?N48M4RENDER_OK:N48M4RENDER_PIPELINE) : n48m4render_pipeline(formats,n48m4render_color_count(formats),[pipeline n48SampleCount],0,&_info);
            if(result!=N48M4RENDER_OK) reason=[NSString stringWithUTF8String:n48m4render_reason(result)];
            if(!reason && [pipeline fetch]) for(NSUInteger i=0;i<_info.count;i++) {
                MTLRenderPassColorAttachmentDescriptor *attachment=_descriptor.colorAttachments[i];
                if(!n48m4render_fetch_subresource(attachment.level,attachment.slice)) { reason=@"framebuffer fetch supports only level zero and slice zero attachments"; break; }
            }
        }
        if(reason) { [_record fail:reason selector:selector]; N48_ONCE("Metal 51 render pipeline refused: %s",reason.UTF8String); return; }
        uint32_t logical105=(uint32_t)n48m4render_color_count(formats);
        [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) {
            if(!work) return;
            [(N48M103RenderEncoder *)render n48M105Views:viewMask105];
            [(N48M103RenderEncoder *)render n48M105Map:mapping105 logicalCount:logical105];
            [render setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline];
            if([vertexSnapshot n48ApplyRender:(N48RenderEncoder *)render fragment:NO commandBuffer:legacy] && [fragmentSnapshot n48ApplyRender:(N48RenderEncoder *)render fragment:YES commandBuffer:legacy] && ![legacy n48Error]) draw(render);
        } selector:selector];
    } }
}
// Metal 51: direct draw arguments are checked before any legacy uint32 narrowing.
- (void)drawPrimitives:(MTLPrimitiveType)primitiveType vertexStart:(NSUInteger)vertexStart vertexCount:(NSUInteger)vertexCount {
    N48_M4_GUARD((void)0); [self drawPrimitives:primitiveType vertexStart:vertexStart vertexCount:vertexCount instanceCount:1 baseInstance:0];
}
- (void)drawPrimitives:(MTLPrimitiveType)primitiveType vertexStart:(NSUInteger)vertexStart vertexCount:(NSUInteger)vertexCount instanceCount:(NSUInteger)instanceCount {
    N48_M4_GUARD((void)0); [self drawPrimitives:primitiveType vertexStart:vertexStart vertexCount:vertexCount instanceCount:instanceCount baseInstance:0];
}
- (void)drawPrimitives:(MTLPrimitiveType)primitiveType vertexStart:(NSUInteger)vertexStart vertexCount:(NSUInteger)vertexCount instanceCount:(NSUInteger)instanceCount baseInstance:(NSUInteger)baseInstance {
    N48_M4_GUARD((void)0); enum n48m4render_error result=n48m4render_draw(primitiveType,vertexStart,vertexCount,instanceCount,baseInstance);
    if(result!=N48M4RENDER_OK) { N48_M4_COMMAND_REFUSE([NSString stringWithUTF8String:n48m4render_reason(result)]); }
    [self n48Draw:^(id<MTLRenderCommandEncoder> render) { [render drawPrimitives:primitiveType vertexStart:vertexStart vertexCount:vertexCount instanceCount:instanceCount baseInstance:baseInstance]; } work:n48m4render_has_work(vertexCount,instanceCount) selector:_cmd];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)primitiveType indexCount:(NSUInteger)indexCount indexType:(MTLIndexType)indexType indexBuffer:(MTLGPUAddress)indexBuffer indexBufferLength:(NSUInteger)indexBufferLength {
    N48_M4_GUARD((void)0); [self drawIndexedPrimitives:primitiveType indexCount:indexCount indexType:indexType indexBuffer:indexBuffer indexBufferLength:indexBufferLength instanceCount:1 baseVertex:0 baseInstance:0];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)primitiveType indexCount:(NSUInteger)indexCount indexType:(MTLIndexType)indexType indexBuffer:(MTLGPUAddress)indexBuffer indexBufferLength:(NSUInteger)indexBufferLength instanceCount:(NSUInteger)instanceCount {
    N48_M4_GUARD((void)0); [self drawIndexedPrimitives:primitiveType indexCount:indexCount indexType:indexType indexBuffer:indexBuffer indexBufferLength:indexBufferLength instanceCount:instanceCount baseVertex:0 baseInstance:0];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)primitiveType indexCount:(NSUInteger)indexCount indexType:(MTLIndexType)indexType indexBuffer:(MTLGPUAddress)indexBuffer indexBufferLength:(NSUInteger)indexBufferLength instanceCount:(NSUInteger)instanceCount baseVertex:(NSInteger)baseVertex baseInstance:(NSUInteger)baseInstance {
    N48_M4_GUARD((void)0);
    uint64_t offset=0;
    N48Buffer *buffer=[[N48M4Registry shared] bufferAtAddress:indexBuffer length:indexBufferLength device:_record->_context->_device offset:&offset];
    if(!buffer) { N48_M4_COMMAND_REFUSE(@"unknown, stale, foreign, or out-of-range index-buffer address"); }
    enum n48m4render_error result=n48m4render_indexed(primitiveType,indexCount,indexType,indexBuffer,indexBufferLength,offset,[(id<MTLBuffer>)buffer length],instanceCount,baseVertex,baseInstance);
    if(result!=N48M4RENDER_OK) { N48_M4_COMMAND_REFUSE([NSString stringWithUTF8String:n48m4render_reason(result)]); }
    [self n48Draw:^(id<MTLRenderCommandEncoder> render) { [render drawIndexedPrimitives:primitiveType indexCount:indexCount indexType:indexType indexBuffer:(id<MTLBuffer>)buffer indexBufferOffset:offset instanceCount:instanceCount baseVertex:baseVertex baseInstance:baseInstance]; } work:n48m4render_has_work(indexCount,instanceCount) selector:_cmd];
}
- (void)setViewport:(MTLViewport)viewport {
    N48_M4_GUARD((void)0); double values[6]={viewport.originX,viewport.originY,viewport.width,viewport.height,viewport.znear,viewport.zfar};
    enum n48m4render_error result=n48m4render_viewport(values,N48R.lim.maxViewportDimensions,N48R.lim.viewportBoundsRange);
    if(result!=N48M4RENDER_OK) { N48_M4_COMMAND_REFUSE([NSString stringWithUTF8String:n48m4render_reason(result)]); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setViewport:viewport]; } selector:_cmd];
}
- (void)setViewports:(const MTLViewport *)viewports count:(NSUInteger)count {
    N48_M4_GUARD((void)0); if(!viewports || !n48m103_count(count,N48R.lim.maxViewports,n48m103_features.multiViewport)) { N48_M4_COMMAND_REFUSE(@"M103 viewport count exceeds enabled device limit"); }
    for(NSUInteger i=0;i<count;i++) { const MTLViewport v=viewports[i];double values[6]={v.originX,v.originY,v.width,v.height,v.znear,v.zfar};if(n48m4render_viewport(values,N48R.lim.maxViewportDimensions,N48R.lim.viewportBoundsRange)!=N48M4RENDER_OK) { N48_M4_COMMAND_REFUSE(@"M103 invalid viewport"); } }
    NSData *snapshot=[NSData dataWithBytes:viewports length:count*sizeof(*viewports)];
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy;[render setViewports:snapshot.bytes count:count]; } selector:_cmd];
}
- (void)setScissorRect:(MTLScissorRect)rect {
    N48_M4_GUARD((void)0); enum n48m4render_error result=n48m4render_scissor(rect.x,rect.y,rect.width,rect.height,_info.width,_info.height);
    if(result!=N48M4RENDER_OK) { N48_M4_COMMAND_REFUSE([NSString stringWithUTF8String:n48m4render_reason(result)]); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setScissorRect:rect]; } selector:_cmd];
}
- (void)setScissorRects:(const MTLScissorRect *)scissorRects count:(NSUInteger)count {
    N48_M4_GUARD((void)0); if(!scissorRects || !n48m103_count(count,N48R.lim.maxViewports,n48m103_features.multiViewport)) { N48_M4_COMMAND_REFUSE(@"M103 scissor count exceeds enabled device limit"); }
    for(NSUInteger i=0;i<count;i++) { const MTLScissorRect r=scissorRects[i];if(n48m4render_scissor(r.x,r.y,r.width,r.height,_info.width,_info.height)!=N48M4RENDER_OK) { N48_M4_COMMAND_REFUSE(@"M103 invalid scissor"); } }
    NSData *snapshot=[NSData dataWithBytes:scissorRects length:count*sizeof(*scissorRects)];
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy;[render setScissorRects:snapshot.bytes count:count]; } selector:_cmd];
}
- (void)setCullMode:(MTLCullMode)cullMode {
    N48_M4_GUARD((void)0); if(!n48m4render_state(N48M4RENDER_CULL,cullMode)) { N48_M4_COMMAND_REFUSE(@"invalid cull mode"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setCullMode:cullMode]; } selector:_cmd];
}
- (void)setFrontFacingWinding:(MTLWinding)frontFacingWinding {
    N48_M4_GUARD((void)0); if(!n48m4render_state(N48M4RENDER_WINDING,frontFacingWinding)) { N48_M4_COMMAND_REFUSE(@"invalid front-facing winding"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setFrontFacingWinding:frontFacingWinding]; } selector:_cmd];
}
- (void)setTriangleFillMode:(MTLTriangleFillMode)fillMode {
    N48_M4_GUARD((void)0); if(!n48m103_mode(fillMode,n48m103_features.fillModeNonSolid)) { N48_M4_COMMAND_REFUSE(@"M103 line fill requires enabled fillModeNonSolid"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setTriangleFillMode:fillMode]; } selector:_cmd];
}
- (void)setDepthClipMode:(MTLDepthClipMode)depthClipMode {
    N48_M4_GUARD((void)0); if(!n48m103_mode(depthClipMode,n48m103_features.depthClamp)) { N48_M4_COMMAND_REFUSE(@"M103 depth clamp requires enabled depthClamp"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setDepthClipMode:depthClipMode]; } selector:_cmd];
}
- (void)setDepthBias:(float)depthBias slopeScale:(float)slopeScale clamp:(float)clamp {
    N48_M4_GUARD((void)0); if(!n48m4render_bias(depthBias,slopeScale,clamp,N48R.dbClamp)) { N48_M4_COMMAND_REFUSE(@"depth bias is nonfinite or requires unavailable depthBiasClamp"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setDepthBias:depthBias slopeScale:slopeScale clamp:clamp]; } selector:_cmd];
}
- (void)setBlendColorRed:(float)red green:(float)green blue:(float)blue alpha:(float)alpha {
    N48_M4_GUARD((void)0); float values[4]={red,green,blue,alpha}; if(!n48m4render_finite(values,4)) { N48_M4_COMMAND_REFUSE(@"blend constants must be finite"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setBlendColorRed:red green:green blue:blue alpha:alpha]; } selector:_cmd];
}
- (void)setDepthStencilState:(id<MTLDepthStencilState>)depthStencilState {
    N48_M4_GUARD((void)0); if(depthStencilState && (![depthStencilState isKindOfClass:[N48DepthStencilState class]] || depthStencilState.device!=_record->_context->_device)) { N48_M4_COMMAND_REFUSE(@"invalid depth/stencil state class or device"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setDepthStencilState:depthStencilState]; } selector:_cmd];
}
- (void)setStencilReferenceValue:(uint32_t)referenceValue {
    N48_M4_GUARD((void)0); [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setStencilReferenceValue:referenceValue]; } selector:_cmd];
}
- (void)setStencilFrontReferenceValue:(uint32_t)frontReferenceValue backReferenceValue:(uint32_t)backReferenceValue {
    N48_M4_GUARD((void)0); [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setStencilFrontReferenceValue:frontReferenceValue backReferenceValue:backReferenceValue]; } selector:_cmd];
}
- (void)setDepthTestMinBound:(float)minBound maxBound:(float)maxBound {
    N48_M4_GUARD((void)0); if(!n48m103_bounds(minBound,maxBound,n48m103_features.depthBounds)) { N48_M4_COMMAND_REFUSE(@"M103 invalid or unavailable depth bounds"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [(N48M103RenderEncoder *)render setDepthTestMinBound:minBound maxBound:maxBound]; } selector:_cmd];
}
- (void)setColorAttachmentMap:(MTLLogicalToPhysicalColorAttachmentMap *)mapping {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder) || !_mappingAllowed105) { N48_M4_COMMAND_REFUSE(@"M105 color map requires an active pass with supportColorAttachmentMapping"); }
        if(mapping && ![mapping isKindOfClass:[MTLLogicalToPhysicalColorAttachmentMap class]]) { N48_M4_COMMAND_REFUSE(@"M105 invalid color map object"); }
        uint32_t slots[8];
        for(NSUInteger i=0;i<8;i++){NSUInteger physical=mapping?[mapping getPhysicalIndexForLogicalIndex:i]:i;if(physical>=8){N48_M4_COMMAND_REFUSE(@"M105 physical color index outside 0..7");}slots[i]=(uint32_t)physical;}
        _mapping105=[NSData dataWithBytes:slots length:sizeof slots];
    } }
}
- (void)setVertexAmplificationCount:(NSUInteger)count viewMappings:(const MTLVertexAmplificationViewMapping *)viewMappings {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)){N48_M4_COMMAND_REFUSE(@"M105 amplification setter requires an active encoder");}
        if(count==1 && (!viewMappings || (!viewMappings[0].renderTargetArrayIndexOffset && !viewMappings[0].viewportArrayIndexOffset))){_views105=nil;return;}
        if(count!=2 || !viewMappings || !n48m105_multiview){N48_M4_COMMAND_REFUSE(@"M105 two-view amplification requires explicit distinct-layer mappings and enabled multiview");}
        uint32_t v[4];for(unsigned i=0;i<2;i++) {
            uint32_t layer=viewMappings[i].renderTargetArrayIndexOffset,viewport=viewMappings[i].viewportArrayIndexOffset;
            if(layer>=n48m105_max_views || layer>=_descriptor.renderTargetArrayLength || viewport>=MIN(16u,N48R.lim.maxViewports)){N48_M4_COMMAND_REFUSE(@"M105 amplification view mapping exceeds target or device limits");}
            v[2*i]=layer;v[2*i+1]=viewport;
        }
        if(v[0]==v[2]){N48_M4_COMMAND_REFUSE(@"M105 duplicate target layers require separate amplification passes");}
        _views105=[NSData dataWithBytes:v length:sizeof v];
    } }
}
- (void)setVisibilityResultMode:(MTLVisibilityResultMode)mode offset:(NSUInteger)offset {
    N48_M4_GUARD((void)0); if(!n48m103_visibility(mode,offset,_descriptor.visibilityResultBuffer.length,N48R.occPrecise)) { N48_M4_COMMAND_REFUSE(@"M103 visibility mode, alignment, extent or precise counting unsupported"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setVisibilityResultMode:mode offset:offset]; } selector:_cmd];
}
- (void)setColorStoreAction:(MTLStoreAction)storeAction atIndex:(NSUInteger)colorAttachmentIndex {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { N48_M4_COMMAND_REFUSE(@"store-action setter requires an active render encoder"); }
        BOOL resolve=colorAttachmentIndex<_info.count && _descriptor.colorAttachments[colorAttachmentIndex].resolveTexture!=nil;
        enum n48m4render_error result=n48m4render_store_at(&_info,colorAttachmentIndex,storeAction,resolve);
        if(result!=N48M4RENDER_OK) { N48_M4_COMMAND_REFUSE([NSString stringWithUTF8String:n48m4render_reason(result)]); }
        [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [render setColorStoreAction:storeAction atIndex:colorAttachmentIndex]; } selector:_cmd];
    } }
}
- (void)barrierAfterQueueStages:(MTLStages)afterQueueStages beforeStages:(MTLStages)beforeStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions {
    N48_M4_GUARD((void)0); (void)afterQueueStages; (void)beforeStages;
    if(!n48m4blit_barrier(visibilityOptions)) { N48_M4_COMMAND_REFUSE(@"resource-alias visibility is not implemented"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [(N48RenderEncoder *)render n48Barrier:"Metal 4 queue-before-render"]; } selector:_cmd];
}
- (void)barrierAfterStages:(MTLStages)afterStages beforeQueueStages:(MTLStages)beforeQueueStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions {
    N48_M4_GUARD((void)0); (void)afterStages; (void)beforeQueueStages;
    if(!n48m4blit_barrier(visibilityOptions)) { N48_M4_COMMAND_REFUSE(@"resource-alias visibility is not implemented"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [(N48RenderEncoder *)render n48Barrier:"Metal 4 render-before-queue"]; } selector:_cmd];
}
- (void)barrierAfterEncoderStages:(MTLStages)afterEncoderStages beforeEncoderStages:(MTLStages)beforeEncoderStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions {
    N48_M4_GUARD((void)0);
    if(!n48m4render_stages(afterEncoderStages,0) || !n48m4render_stages(beforeEncoderStages,0) || !n48m4blit_barrier(visibilityOptions)) { N48_M4_COMMAND_REFUSE(@"unsupported render stages or resource-alias visibility"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { (void)legacy; [(N48RenderEncoder *)render n48Barrier:"Metal 4 render stages"]; } selector:_cmd];
}
- (void)updateFence:(id<MTLFence>)fence afterEncoderStages:(MTLStages)afterEncoderStages {
    N48_M4_GUARD((void)0); if(![fence isKindOfClass:[N48Fence class]] || fence.device!=_record->_context->_device || !n48m4render_stages(afterEncoderStages,0)) { N48_M4_COMMAND_REFUSE(@"invalid render fence or stages"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { [legacy n48Retain:fence]; [(N48RenderEncoder *)render n48Barrier:"Metal 4 fence update"]; [render updateFence:fence afterStages:(MTLRenderStages)afterEncoderStages]; } selector:_cmd];
}
- (void)waitForFence:(id<MTLFence>)fence beforeEncoderStages:(MTLStages)beforeEncoderStages {
    N48_M4_GUARD((void)0); if(![fence isKindOfClass:[N48Fence class]] || fence.device!=_record->_context->_device || !n48m4render_stages(beforeEncoderStages,0)) { N48_M4_COMMAND_REFUSE(@"invalid render fence or stages"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render) { [legacy n48Retain:fence]; [(N48RenderEncoder *)render n48Barrier:"Metal 4 fence wait"]; [render waitForFence:fence beforeStages:(MTLRenderStages)beforeEncoderStages]; } selector:_cmd];
}

// Metal 51: unsupported SDK operations always poison the recording.
- (void)setDepthStoreAction:(MTLStoreAction)storeAction {
    (void)storeAction; N48_M4_COMMAND_REFUSE(@"depth/stencil pass adaptation is not implemented");
}
- (void)setStencilStoreAction:(MTLStoreAction)storeAction {
    (void)storeAction; N48_M4_COMMAND_REFUSE(@"depth/stencil pass adaptation is not implemented");
}
- (void)drawPrimitives:(MTLPrimitiveType)primitiveType indirectBuffer:(MTLGPUAddress)indirectBuffer {
    N48_M4_GUARD((void)0);uint64_t offset=0;
    N48Buffer *buffer=[[N48M4Registry shared] bufferAtAddress:indirectBuffer length:sizeof(MTLDrawPrimitivesIndirectArguments) device:_record->_context->_device offset:&offset];
    if(!buffer || primitiveType>MTLPrimitiveTypeTriangleStrip || !n48m81_indirect(offset,buffer.length,sizeof(MTLDrawPrimitivesIndirectArguments))) { N48_M4_COMMAND_REFUSE(@"M81 indirect draw requires aligned live address and supported primitive type"); }
    [self n48Draw:^(id<MTLRenderCommandEncoder> render){[render drawPrimitives:primitiveType indirectBuffer:(id)buffer indirectBufferOffset:offset];} work:YES selector:_cmd];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)primitiveType indexType:(MTLIndexType)indexType indexBuffer:(MTLGPUAddress)indexBuffer indexBufferLength:(NSUInteger)indexBufferLength indirectBuffer:(MTLGPUAddress)indirectBuffer {
    N48_M4_GUARD((void)0);uint64_t indexOffset=0,argOffset=0;
    NSUInteger width=indexType==MTLIndexTypeUInt16?2:indexType==MTLIndexTypeUInt32?4:0;
    N48Buffer *indices=[[N48M4Registry shared] bufferAtAddress:indexBuffer length:indexBufferLength device:_record->_context->_device offset:&indexOffset];
    N48Buffer *args=[[N48M4Registry shared] bufferAtAddress:indirectBuffer length:20 device:_record->_context->_device offset:&argOffset];
    if(!n48_m99_robust_indices || !indices || !args || !n48m99_index_range(indexOffset,indexBufferLength,indices.length,(unsigned)width) || argOffset%4 || primitiveType>MTLPrimitiveTypeTriangleStrip) { N48_M4_COMMAND_REFUSE(@"M99 indexed indirect requires bounded aligned ranges and robustBufferAccess2/maintenance5"); }
    [self n48Draw:^(id<MTLRenderCommandEncoder> render){[(N48RenderEncoder *)render n48M99Indexed:primitiveType type:indexType buffer:indices offset:indexOffset length:indexBufferLength arguments:args offset:argOffset];} work:YES selector:_cmd];
}
#include "n48_m4icbrender102.inc"
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)indirectCommandBuffer withRange:(NSRange)executionRange {
    N48_M4_GUARD((void)0);NSString *reason=nil;
    N48IndirectCommandBuffer *snapshot=n48_m102_icb_capture(indirectCommandBuffer,executionRange,_record->_context->_device,N48ICB_RENDER,&reason);
    if(!snapshot){N48_M4_COMMAND_REFUSE(reason);}
    if(executionRange.length)[self n48M102Execute:snapshot range:nil offset:0 selector:_cmd];
}
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)indirectCommandBuffer indirectBuffer:(MTLGPUAddress)indirectRangeBuffer {
    N48_M4_GUARD((void)0);NSString *reason=nil;uint64_t offset=0;
    if(![indirectCommandBuffer isKindOfClass:[N48IndirectCommandBuffer class]]){N48_M4_COMMAND_REFUSE(@"M102 invalid render ICB class");}
    N48IndirectCommandBuffer *source=(id)indirectCommandBuffer,*snapshot=n48_m102_icb_capture(source,NSMakeRange(0,source->_count),_record->_context->_device,N48ICB_RENDER,&reason);
    N48Buffer *range=[[N48M4Registry shared] bufferAtAddress:indirectRangeBuffer length:8 device:_record->_context->_device offset:&offset];
    if(!snapshot || !range || offset%4){N48_M4_COMMAND_REFUSE(reason ?: @"M102 invalid render ICB range");}
    [self n48M102Execute:snapshot range:range offset:offset selector:_cmd];
}
- (void)setObjectThreadgroupMemoryLength:(NSUInteger)length atIndex:(NSUInteger)index {
    (void)length; (void)index; N48_M4_COMMAND_REFUSE(@"M81 selector has no validated Metal 4 state/descriptor adapter; legacy feature availability alone is insufficient");
}
- (void)n48MeshDraw:(void (^)(id<MTLRenderCommandEncoder>))draw selector:(SEL)selector {
    @synchronized(_record) {
        if(![(id<MTLRenderPipelineState>)_pipeline maxTotalThreadsPerMeshThreadgroup]) { [self n48Fail:@"M95 mesh draw requires a mesh pipeline" selector:selector];return; }
        if(_descriptor.depthAttachment.texture || _descriptor.stencilAttachment.texture) { [self n48Fail:@"M95 mesh depth/stencil specialization is not adapted" selector:selector];return; }
        N48M4ArgumentTable *object=[(_objectArguments ?: _emptyArguments) n48Snapshot],*mesh=[(_meshArguments ?: _emptyArguments) n48Snapshot];
        if(!object || !mesh || [object n48Error] || [mesh n48Error]) { [self n48Fail:@"M95 invalid mesh table snapshot" selector:selector];return; }
        N48M4RenderSlot *slot=_slot;
        [self n48Draw:^(id<MTLRenderCommandEncoder> render){
            N48CommandBuffer *cb=[(N48RenderEncoder *)slot->render n48M4CommandBuffer];
            if([object n48ApplyMesh:render object:YES commandBuffer:cb] && [mesh n48ApplyMesh:render object:NO commandBuffer:cb])draw(render);
        } work:YES selector:selector];
    }
}
- (void)drawMeshThreadgroups:(MTLSize)threadgroupsPerGrid threadsPerObjectThreadgroup:(MTLSize)threadsPerObjectThreadgroup threadsPerMeshThreadgroup:(MTLSize)threadsPerMeshThreadgroup {
    N48_M4_GUARD((void)0);
    [self n48MeshDraw:^(id<MTLRenderCommandEncoder> render){[render drawMeshThreadgroups:threadgroupsPerGrid threadsPerObjectThreadgroup:threadsPerObjectThreadgroup threadsPerMeshThreadgroup:threadsPerMeshThreadgroup];} selector:_cmd];
}
- (void)drawMeshThreads:(MTLSize)threadsPerGrid threadsPerObjectThreadgroup:(MTLSize)threadsPerObjectThreadgroup threadsPerMeshThreadgroup:(MTLSize)threadsPerMeshThreadgroup {
    N48_M4_GUARD((void)0);
    [self n48MeshDraw:^(id<MTLRenderCommandEncoder> render){[render drawMeshThreads:threadsPerGrid threadsPerObjectThreadgroup:threadsPerObjectThreadgroup threadsPerMeshThreadgroup:threadsPerMeshThreadgroup];} selector:_cmd];
}
- (void)drawMeshThreadgroupsWithIndirectBuffer:(MTLGPUAddress)indirectBuffer threadsPerObjectThreadgroup:(MTLSize)threadsPerObjectThreadgroup threadsPerMeshThreadgroup:(MTLSize)threadsPerMeshThreadgroup {
    N48_M4_GUARD((void)0);uint64_t offset=0;
    N48Buffer *buffer=[[N48M4Registry shared] bufferAtAddress:indirectBuffer length:12 device:_record->_context->_device offset:&offset];
    if(!buffer || (offset&3)) { N48_M4_COMMAND_REFUSE(@"M95 invalid indirect mesh arguments"); }
    [self n48MeshDraw:^(id<MTLRenderCommandEncoder> render){[render drawMeshThreadgroupsWithIndirectBuffer:(id)buffer indirectBufferOffset:offset threadsPerObjectThreadgroup:threadsPerObjectThreadgroup threadsPerMeshThreadgroup:threadsPerMeshThreadgroup];} selector:_cmd];
}
- (void)dispatchThreadsPerTile:(MTLSize)threadsPerTile {
    (void)threadsPerTile; N48_M4_COMMAND_REFUSE(@"M81 selector has no validated Metal 4 state/descriptor adapter; legacy feature availability alone is insufficient");
}
- (void)setThreadgroupMemoryLength:(NSUInteger)length offset:(NSUInteger)offset atIndex:(NSUInteger)index {
    (void)length; (void)offset; (void)index; N48_M4_COMMAND_REFUSE(@"M81 selector has no validated Metal 4 state/descriptor adapter; legacy feature availability alone is insufficient");
}
- (void)writeTimestampWithGranularity:(MTL4TimestampGranularity)granularity afterStage:(MTLRenderStages)stage intoHeap:(id<MTL4CounterHeap>)counterHeap atIndex:(NSUInteger)index {
    N48_M4_GUARD((void)0);
    if(granularity<0 || granularity>MTL4TimestampGranularityPrecise || !stage || (stage & ~(MTLRenderStageVertex|MTLRenderStageFragment|MTLRenderStageObject|MTLRenderStageMesh)) || ![counterHeap isKindOfClass:[N48M81CounterHeap class]] || ![(N48M81CounterHeap *)counterHeap mark:index device:_record->_context->_device]) { N48_M4_COMMAND_REFUSE(@"M95 invalid render timestamp stage/heap/index"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLRenderCommandEncoder> render){
        (void)legacy;N48M81CounterHeap *heap=(id)counterHeap;
        [heap n48MarkWritten:index];[render sampleCountersInBuffer:heap->samples atSampleIndex:index withBarrier:YES];
    } selector:_cmd];
}
@end

API_AVAILABLE(macos(26.0))
static id<MTL4RenderCommandEncoder> n48_m4_new_render(N48M4CommandBuffer *owner,N48M4Record *record,MTL4RenderPassDescriptor *descriptor,NSString **reason) {
    return [[N48M4RenderEncoder alloc] initWithOwner:owner record:record descriptor:descriptor reason:reason];
}
