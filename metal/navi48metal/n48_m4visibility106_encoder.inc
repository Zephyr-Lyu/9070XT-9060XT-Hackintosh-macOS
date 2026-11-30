/* Included only in N48M103RenderEncoder's implementation. The parent's init
 * calls this override outside any render pass. _occ stays NULL, so the legacy
 * command buffer never writes these results at completion. */
- (void)n48OccInit:(MTLRenderPassDescriptor *)d {
    if(!d.visibilityResultBuffer)return;
    if(n48_m4_status()!=N48M4_ENABLED || !N48R.occOK){[_cb n48Fail:@"M106 visibility queries unavailable"];return;}
    _visibility106=[N48M106Visibility new];N48M106Visibility *v=_visibility106;
    if(!v){[_cb n48Fail:@"M106 visibility state allocation failed"];return;}
    v->destination=(id)d.visibilityResultBuffer;
    if(@available(macOS 26.0,*))v->accumulate=d.visibilityResultType==MTLVisibilityResultTypeAccumulate;
    v->pools=[NSMutableArray array];v->slots=[NSMutableArray array];v->indices=[NSMutableDictionary dictionary];
    [_cb n48Retain:v];[_cb n48Retain:v->destination];
}
- (void)n48OccEndQuery {
    N48M106Visibility *v=_visibility106;if(!v || !v->active)return;
    N48M106VisibilityPool *p=v->pools.lastObject;vkCmdEndQuery([_cb vk],p->pool,p->used-1);v->active=NO;
}
- (void)setVisibilityResultMode:(NSUInteger)mode offset:(NSUInteger)offset {
    N48M106Visibility *v=_visibility106;
    if(!v || _ended || !n48m103_visibility(mode,offset,v->destination.length,N48R.occPrecise)) {
        if(mode || _ended)[_cb n48Fail:@"M106 visibility setter requires an active pass, valid mode and aligned destination extent"];return;
    }
    if(mode==v->mode && (!mode || v->slots[v->index]->offset==offset))return;
    [self n48OccEndQuery];v->mode=mode;if(!mode)return;
    NSNumber *index=v->indices[@(offset)];
    if(!index) {
        N48M106VisibilitySlot *slot=[N48M106VisibilitySlot new];if(!slot){[_cb n48Fail:@"M106 visibility slot allocation failed"];return;}
        slot->offset=offset;index=@(v->slots.count);v->indices[@(offset)]=index;[v->slots addObject:slot];
    }
    v->index=index.unsignedIntegerValue;if(mode==MTLVisibilityResultModeCounting)v->slots[v->index]->counting=YES;
}
- (void)n48OccDraw {
    N48M106Visibility *v=_visibility106;if(!v || !v->mode || v->active || [_cb n48Error])return;
    N48M106VisibilityPool *p=v->pools.lastObject;
    if(!p || p->used==N48M106_QUERY_CHUNK) {
        // Pool resets are forbidden inside a render pass. Splitting here also
        // preserves load/store continuation and the inherited query boundaries.
        [self n48EndPass];p=[N48M106VisibilityPool new];
        VkQueryPoolCreateInfo ci={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,.queryType=VK_QUERY_TYPE_OCCLUSION,.queryCount=N48M106_QUERY_CHUNK};
        if(!p || vkCreateQueryPool(N48R.dev,&ci,NULL,&p->pool)!=VK_SUCCESS){[_cb n48Fail:@"M106 visibility query pool allocation failed"];return;}
        [v->pools addObject:p];vkCmdResetQueryPool([_cb vk],p->pool,0,N48M106_QUERY_CHUNK);
        [self n48BeginPass];if([_cb n48Error])return;
    }
    p->owners[p->used]=v->index;vkCmdBeginQuery([_cb vk],p->pool,p->used,v->mode==MTLVisibilityResultModeCounting?VK_QUERY_CONTROL_PRECISE_BIT:0);
    p->used++;v->active=YES;
}
- (void)endEncoding {
    if(_ended)return;
    [super endEncoding];
    n48_m106_visibility_resolve(_cb,_visibility106);
}
