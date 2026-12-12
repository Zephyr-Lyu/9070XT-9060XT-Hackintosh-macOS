- (instancetype)initWithCommandBuffer:(id)cb descriptor:(MTLRenderPassDescriptor *)descriptor {
    self=[super initWithCommandBuffer:cb descriptor:descriptor];if(!self)return nil;_arrayLayers105=(uint32_t)MAX(descriptor.renderTargetArrayLength,1);if(_arrayLayers105<=1)return self;
    N48M105AttachmentViews *owner=[N48M105AttachmentViews new];if(!owner){[_cb n48Fail:@"M105 attachment view owner allocation failed"];[self endEncoding];return nil;}
    for(uint32_t i=0;i<_na;i++) {
        VkImageViewCreateInfo ci={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=[_tex[i] vkImage],.viewType=VK_IMAGE_VIEW_TYPE_2D_ARRAY,.format=[_tex[i] vkFormat],.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,_slvl[i],1,_sslice[i],(uint32_t)descriptor.renderTargetArrayLength}};
        if(vkCreateImageView(N48R.dev,&ci,NULL,&owner->views[i])!=VK_SUCCESS){[_cb n48Fail:@"M105 layered attachment view allocation failed"];[self endEncoding];return nil;}
    }
    VkFramebufferCreateInfo ci={.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,.renderPass=_rp1,.attachmentCount=_na,.pAttachments=owner->views,.width=_w,.height=_h,.layers=(uint32_t)descriptor.renderTargetArrayLength};VkFramebuffer fb=VK_NULL_HANDLE;
    if(vkCreateFramebuffer(N48R.dev,&ci,NULL,&fb)!=VK_SUCCESS){[_cb n48Fail:@"M105 layered framebuffer allocation failed"];[self endEncoding];return nil;}
    NSMutableArray *textures=[NSMutableArray array];for(uint32_t i=0;i<_na;i++)[textures addObject:_tex[i]];owner->textures=textures;
    memcpy(_views,owner->views,_na*sizeof(VkImageView));_fbNoCache=YES;_fb=fb;[_cb n48Retain:owner];[_cb keepRenderPass:VK_NULL_HANDLE framebuffer:fb];return self;
}
- (void)n48M105Views:(uint32_t)mask {
    if(_viewMask105==mask)return;if(_inPass)[self n48EndPass];_viewMask105=mask;_pass105=VK_NULL_HANDLE;
}
- (void)n48M105Map:(NSData *)map logicalCount:(uint32_t)count {
    if((_map105==map || [_map105 isEqual:map]) && _logical105==count)return;
    if(_inPass)[self n48EndPass];
    _map105=[map copy];_logical105=count;_pass105=VK_NULL_HANDLE;
}
- (void)n48BeginPass {
    if(!_map105 && !_viewMask105){[super n48BeginPass];return;}
    if(_inPass)return;
    // Execute every physical attachment's initial load/clear, including those
    // unreferenced by this draw. All mapped passes are LOAD continuations.
    if(!_begun){[super n48BeginPass];if([_cb n48Error])return;[self n48EndPass];}
    VkAttachmentDescription attachments[9];
    for(uint32_t i=0;i<_na+_nd;i++) {
        VkImageLayout layout=i<_na?(_fetch?VK_IMAGE_LAYOUT_GENERAL:VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL):VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        n48_tex_to([_cb vk],_tex[i],layout);_curLay[i]=layout;
        attachments[i]=_ads[i];attachments[i].initialLayout=layout;attachments[i].finalLayout=layout;
        attachments[i].loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
        if(i==_na)attachments[i].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
    }
    if(!_mappedPasses105)_mappedPasses105=[NSMutableDictionary dictionary];
    NSData *mapping=_map105 ?: n48_m105_identity();
    NSMutableData *key=[mapping mutableCopy];uint32_t fields[3]={_logical105,_fetch,_viewMask105};[key appendBytes:fields length:sizeof fields];
    NSArray *cached=_mappedPasses105[key];VkFramebuffer framebuffer=VK_NULL_HANDLE;
    if(cached){_pass105=(VkRenderPass)[cached[0] pointerValue];framebuffer=(VkFramebuffer)[cached[1] pointerValue];}
    else {
        _pass105=n48_m105_map_pass(attachments,_na,_nd,_logical105,mapping.bytes,_fetch,_viewMask105);
        if(!_pass105){[_cb n48Fail:@"M105 mapped render pass allocation failed"];return;}
        VkFramebufferCreateInfo ci={.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,.renderPass=_pass105,.attachmentCount=_na+_nd,.pAttachments=_views,.width=_w,.height=_h,.layers=_viewMask105?1:_arrayLayers105};
        if(vkCreateFramebuffer(N48R.dev,&ci,NULL,&framebuffer)!=VK_SUCCESS){vkDestroyRenderPass(N48R.dev,_pass105,NULL);_pass105=VK_NULL_HANDLE;[_cb n48Fail:@"M105 mapped framebuffer allocation failed"];return;}
        [_cb keepRenderPass:_pass105 framebuffer:framebuffer];
        _mappedPasses105[key]=@[[NSValue valueWithPointer:(void *)_pass105],[NSValue valueWithPointer:(void *)framebuffer]];
    }
    VkRenderPassBeginInfo begin={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,.renderPass=_pass105,.framebuffer=framebuffer,.renderArea={{0,0},{_w,_h}}};
    vkCmdBeginRenderPass([_cb vk],&begin,VK_SUBPASS_CONTENTS_INLINE);_inPass=YES;_begun=YES;
}
