/* M77 helpers after mesh/tessellation definitions; no translator changes. */
static BOOL n48m77_external_write(id cb,id buffer) { return n48_rt_cpu_unsafe(cb,buffer); }
static id n48m77_save_extra(id encoder) {
    N48TessBindings *t=objc_getAssociatedObject(encoder,&n48t_encoder_key),*tc=nil;
    if(t){tc=[N48TessBindings new];tc->factor=t->factor;tc->offset=t->offset;tc->stride=t->stride;tc->scale=t->scale;}
    N48MeshBindings *m=objc_getAssociatedObject(encoder,&n48mesh_encoder_key),*mc=nil;
    if(m){mc=[N48MeshBindings new];memcpy(mc->stages,m->stages,sizeof m->stages);mc->drawing=m->drawing;}
    return @[tc?:[NSNull null],mc?:[NSNull null]];
}
static void n48m77_restore_extra(id encoder,id snapshot) {
    objc_setAssociatedObject(encoder,&n48t_encoder_key,snapshot[0]==[NSNull null]?nil:snapshot[0],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(encoder,&n48mesh_encoder_key,snapshot[1]==[NSNull null]?nil:snapshot[1],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static void n48m77_replay(id encoder,N48M77ICBDraw *p) {
    id<MTLRenderCommandEncoder> e=encoder;
    if(p->type==N48M77_PATCH || p->type==N48M77_INDEXED_PATCH) {
        [e setTessellationFactorBuffer:p->factors offset:p->factorOffset instanceStride:p->factorStride];
        if(p->type==N48M77_PATCH)[e drawPatches:p->cp patchStart:p->start patchCount:p->count patchIndexBuffer:p->patches patchIndexBufferOffset:p->patchOffset instanceCount:p->instances baseInstance:p->base];
        else [e drawIndexedPatches:p->cp patchStart:p->start patchCount:p->count patchIndexBuffer:p->patches patchIndexBufferOffset:p->patchOffset controlPointIndexBuffer:p->indices controlPointIndexBufferOffset:p->indexOffset instanceCount:p->instances baseInstance:p->base];
    } else if (@available(macOS 13.0, *)) { if(p->type==N48M77_MESH_GROUPS)[e drawMeshThreadgroups:p->grid threadsPerObjectThreadgroup:p->objectLocal threadsPerMeshThreadgroup:p->meshLocal];
    else if(p->type==N48M77_MESH_THREADS)[e drawMeshThreads:p->grid threadsPerObjectThreadgroup:p->objectLocal threadsPerMeshThreadgroup:p->meshLocal]; }
}
