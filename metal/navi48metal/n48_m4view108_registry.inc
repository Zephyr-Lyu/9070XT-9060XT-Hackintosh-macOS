/* M108: included inside N48M4Registry's implementation. */
- (uint64_t)n48ReserveViews:(NSUInteger)count identities:(void *)identities {
    N48_M4_GUARD(0);
    @synchronized(self) {
        uint64_t base=0;
        if(n48m108_view_reserve(&_ids,count,N48M3H_TEX_SLOTS-1,(uint64_t)(uintptr_t)identities,sizeof(uint64_t),&base)!=N48M4ID_OK)return 0;
        return base;
    }
}
- (BOOL)n48SetView:(N48Texture *)view handle:(uint64_t)handle identity:(uint64_t)identity {
    N48_M4_GUARD(NO);
    VkImageView sampled=view?[view vkView]:VK_NULL_HANDLE;
    VkImageView storage=view && N48M3H.storage?[view n48M3StorageView]:VK_NULL_HANDLE;
    if(view && (!sampled || (([view usage]&MTLTextureUsageShaderWrite) && !storage)))return NO;
    @synchronized(self) {
        uint64_t actual=0;
        if(n48m4id_lookup(&_ids,handle,N48M4ID_TEXTURE,&actual)!=N48M4ID_OK || actual!=identity)return NO;
        pthread_mutex_lock(&N48M3H.mu);
        n48m108_view_write(N48R.dev,N48M3H.set,&N48M3H.tex,handle,sampled,storage,
            view?n48_m3_sample_layout(view):VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            N48M3H.dummyView,N48M3H.dummyStorageView,N48M3H.storage);
        pthread_mutex_unlock(&N48M3H.mu);
        if(view)[_objects setObject:view forKey:@(identity)];else [_objects removeObjectForKey:@(identity)];
        return YES;
    }
}
- (void)n48RetireViews:(uint64_t)base count:(NSUInteger)count identities:(void *)identities {
    @synchronized(self) {
        for(NSUInteger i=0;i<count;i++) {
            uint64_t identity=(uint64_t)(uintptr_t)identities+i*sizeof(uint64_t),actual=0;
            if(n48m4id_lookup(&_ids,base+i,N48M4ID_TEXTURE,&actual)!=N48M4ID_OK || actual!=identity)continue;
            n48_m3_heap_retire(base+i,0);[_objects removeObjectForKey:@(identity)];
            (void)n48m4id_retire(&_ids,base+i);
        }
    }
}
