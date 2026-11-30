/* M102 methods, included inside the M4 render encoder implementation. Owned
 * pipelines are specialized at replay, after ordered copies choose commands. */
- (void)n48M102Execute:(N48IndirectCommandBuffer *)snapshot range:(N48Buffer *)range offset:(NSUInteger)offset selector:(SEL)selector {
    NSData *mappingSnapshot105=[_mapping105 copy],*viewsSnapshot105=[_views105 copy];
    N48RenderPipelineState *inherited=_pipeline;MTLRenderPassDescriptor *pass=_descriptor;n48m4render_info info=_info;
    N48M4ArgumentTable *vertex=[(_vertexArguments ?: _emptyArguments) n48Snapshot],*fragment=[(_fragmentArguments ?: _emptyArguments) n48Snapshot];
    N48M4ArgumentTable *object=[(_objectArguments ?: _emptyArguments) n48Snapshot],*mesh=[(_meshArguments ?: _emptyArguments) n48Snapshot];
    if([vertex n48Error] || [fragment n48Error] || [object n48Error] || [mesh n48Error]){[self n48Fail:@"M102 invalid ICB argument table" selector:selector];return;}
    [self n48Append:^(N48CommandBuffer *cb,id<MTLRenderCommandEncoder> render){
        N48IndirectCommandBuffer *resolved=nil;@synchronized(snapshot->_dev){resolved=n48_m102_icb_resolve(snapshot);}
        if(!resolved){[cb n48Fail:@"M102 render ICB resolution failed"];return;}
        N48Buffer *frozenRange=range?[(N48RenderEncoder *)render n48M100Range:range offset:offset]:nil;
        for(NSUInteger i=0;i<resolved->_count && ![cb n48Error];i++) {
            N48ICBCommand *command=[resolved n48Command:i create:NO];if(!command || command->kind==N48ICB_EMPTY)continue;
            N48RenderPipelineState *pipeline=resolved->_inhPso?inherited:command->pso;pipeline=[pipeline n48Real] ?: pipeline;
            NSUInteger maxViews105=[objc_getAssociatedObject(pipeline,&n48_m105_amplification_key) unsignedIntegerValue];
            NSData *mapping105=n48_m105_inherits(pipeline)?mappingSnapshot105:nil;
            MTLRenderPipelineDescriptor *descriptor=[pipeline n48M4Descriptor],*specialized=[descriptor copy];BOOL changed=NO;
            specialized.vertexDescriptor=[descriptor.vertexDescriptor copy];
            for(NSUInteger b=0;b<31;b++)if(descriptor.vertexDescriptor.layouts[b].stride==MTLBufferLayoutStrideDynamic){NSUInteger stride=0;if(![vertex n48Stride:b value:&stride] || stride>N48R.lim.maxVertexInputBindingStride){[cb n48Fail:@"M102 missing ICB dynamic stride"];return;}specialized.vertexDescriptor.layouts[b].stride=stride;changed=YES;}
            MTLPixelFormat depth=pass.depthAttachment.texture.pixelFormat,stencil=pass.stencilAttachment.texture.pixelFormat;
            if(descriptor.depthAttachmentPixelFormat!=depth || descriptor.stencilAttachmentPixelFormat!=stencil){specialized.depthAttachmentPixelFormat=depth;specialized.stencilAttachmentPixelFormat=stencil;changed=YES;}
            if(changed){
                NSError *error=nil;pipeline=n48_m103_specialize(pipeline,specialized,[cb device],&error);descriptor=[pipeline n48M4Descriptor];
                if(!pipeline){[cb n48Fail:error.localizedDescription ?: @"M102 ICB specialization failed"];return;}
            }
            uint32_t viewMask105=0;
            if(viewsSnapshot105){if(maxViews105<2){[cb n48Fail:@"M105 ICB amplification exceeds pipeline maximum"];return;}NSError *error=nil;pipeline=n48_m105_views_pipeline(pipeline,viewsSnapshot105,&error);descriptor=[pipeline n48M4Descriptor];if(!pipeline){[cb n48Fail:error.localizedDescription];return;}const uint32_t *v=viewsSnapshot105.bytes;viewMask105=(1u<<v[0])|(1u<<v[2]);}
            NSString *reason=n48_m4_render_pipeline_error(descriptor);uint64_t formats[8]={0};
            for(NSUInteger k=0;k<8;k++)formats[k]=descriptor.colorAttachments[k].pixelFormat;
            if(pass.renderTargetArrayLength>1 && [pipeline fetch])reason=@"M105 layered framebuffer-fetch descriptors are not implemented";
            if(!pipeline || [pipeline n48M4Fallback] || reason || (mapping105 ? ([pipeline n48SampleCount]!=info.samples || !n48m105_map_formats(formats,info.formats,mapping105.bytes)) : n48m4render_pipeline(formats,n48m4render_color_count(formats),[pipeline n48SampleCount],0,&info)!=N48M4RENDER_OK)){[cb n48Fail:reason ?: @"M102 incompatible ICB pipeline"];return;}
            N48IndirectCommandBuffer *one=n48_m99_icb_snapshot(resolved,NSMakeRange(i,1),[cb device],N48ICB_RENDER,&reason);
            if(!one){[cb n48Fail:reason];return;}one->_inhPso=YES;
            [(N48M103RenderEncoder *)render n48M105Views:viewMask105];
            [(N48M103RenderEncoder *)render n48M105Map:mapping105 logicalCount:(uint32_t)n48m4render_color_count(formats)];
            [render setRenderPipelineState:(id)pipeline];
            if(![vertex n48ApplyRender:(id)render fragment:NO commandBuffer:cb] || ![fragment n48ApplyRender:(id)render fragment:YES commandBuffer:cb])return;
            if(command->m77 && (command->m77->type&(N48M77_MESH_GROUPS|N48M77_MESH_THREADS)))if(![object n48ApplyMesh:render object:YES commandBuffer:cb] || ![mesh n48ApplyMesh:render object:NO commandBuffer:cb])return;
            if(range)[(N48RenderEncoder *)render n48M100Execute:one range:frozenRange index:i count:resolved->_count];
            else [render executeCommandsInBuffer:(id)one withRange:NSMakeRange(0,1)];
        }
    } selector:selector];
}
