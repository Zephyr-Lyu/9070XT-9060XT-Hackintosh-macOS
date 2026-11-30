- (BOOL)n48ApplyMesh:(id<MTLRenderCommandEncoder>)encoder object:(BOOL)object commandBuffer:(N48CommandBuffer *)cb {
    @synchronized(self) {
        if([self n48Error] || [(id<MTLCommandBuffer>)cb device]!=_dev) { [cb n48Fail:@"M95 invalid mesh argument table"];return NO; }
        for(NSUInteger i=0;i<N48M4TABLE_BUFFERS;i++)if(_resources[i]) { [cb n48Fail:@"M95 mesh function-table bindings are not adapted"];return NO; }
        for(NSUInteger i=29;i<N48M4TABLE_BUFFERS;i++)if(_buffers[i]) { [cb n48Fail:@"M95 mesh lowering reserves buffers 29 and 30"];return NO; }
        for(NSUInteger i=0;i<29;i++) {
            if(object)[encoder setObjectBuffer:(id)_buffers[i] offset:_bindings.buffers[i].offset atIndex:i];
            else [encoder setMeshBuffer:(id)_buffers[i] offset:_bindings.buffers[i].offset atIndex:i];
        }
        for(NSUInteger i=0;i<N48M4TABLE_TEXTURES;i++) {
            if(object)[encoder setObjectTexture:(id)_textures[i] atIndex:i];else [encoder setMeshTexture:(id)_textures[i] atIndex:i];
        }
        for(NSUInteger i=0;i<N48M4TABLE_SAMPLERS;i++) {
            if(object)[encoder setObjectSamplerState:(id)_samplers[i] atIndex:i];else [encoder setMeshSamplerState:(id)_samplers[i] atIndex:i];
        }
        return ![cb n48Error];
    }
}
