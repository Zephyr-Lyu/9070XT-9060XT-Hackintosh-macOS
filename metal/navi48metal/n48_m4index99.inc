/* M99 bounded robust index binding; reachable only from the M4 adapter. */
#include "n48_m4index101.h"
static const char n48_m99_index_pipeline_key;
static id n48_m99_index_pipeline(id device,NSError **error) {
    @synchronized(device) {
        id pipeline=objc_getAssociatedObject(device,&n48_m99_index_pipeline_key);if(pipeline)return pipeline;
        NSString *source=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void n48_indices(device const uint *src [[buffer(0)]],device const uint *args [[buffer(1)]],device uint *indices [[buffer(2)]],device uint *output [[buffer(3)]],constant uint *cfg [[buffer(4)]],uint tid [[thread_position_in_grid]]) {"
        "uint i=tid+cfg[4];if(i==0){for(uint k=0;k<5;k++)output[k]=k==3?0:args[cfg[3]+k];if(cfg[2]==0)indices[0]=0;}"
        "if(i>=cfg[2])return;uint byte=cfg[0]+i*cfg[1];uint v=src[byte/4];if(cfg[1]==2)v=(v>>((byte&2)*8))&65535u;indices[i]=v+args[cfg[3]+3];}";
        id<MTLLibrary> library=[device newLibraryWithSource:source options:nil error:error];id<MTLFunction> function=[library newFunctionWithName:@"n48_indices"];
        pipeline=function?[device newComputePipelineStateWithFunction:function error:error]:nil;
        if(pipeline)objc_setAssociatedObject(device,&n48_m99_index_pipeline_key,pipeline,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return pipeline;
    }
}
@interface N48RenderEncoder (M99Indices)
- (void)n48M99Indexed:(MTLPrimitiveType)t type:(MTLIndexType)it buffer:(N48Buffer *)ib offset:(NSUInteger)off length:(NSUInteger)length arguments:(N48Buffer *)args offset:(NSUInteger)argOffset;
@end
@implementation N48RenderEncoder (M99Indices)
- (void)n48M99Indexed:(MTLPrimitiveType)t type:(MTLIndexType)it buffer:(N48Buffer *)ib offset:(NSUInteger)off length:(NSUInteger)length arguments:(N48Buffer *)args offset:(NSUInteger)argOffset {
    _dc.ibValid=0;   // Metal 186: this path binds its own index buffer
    if(_ended || [_cb n48Error])return;
    PFN_vkCmdBindIndexBuffer2KHR bind=(PFN_vkCmdBindIndexBuffer2KHR)vkGetDeviceProcAddr(N48R.dev,"vkCmdBindIndexBuffer2KHR");
    if(!n48_m99_robust_indices || !bind || !n48_indirect_buffer(_cb,args,argOffset,1) || ![_pso n48IndirectReady] || !n48_DrawIndexedIndirect || !N48R.indirectFirstInstance){[_cb n48Fail:@"M99 bounded indexed indirect prerequisites unavailable"];return;}
    NSUInteger width=it==MTLIndexTypeUInt32?4:2,count=length/width;
    if(!n48m101_index_span(length,count,N48R.lim.maxStorageBufferRange)){[_cb n48Fail:@"M99 index conversion span exceeds bounded workspace"];return;}
    NSError *error=nil;id pipeline=n48_m99_index_pipeline([_cb device],&error);
    N48Buffer *converted=[[N48Buffer alloc]initWithDevice:[_cb device] length:MAX(4,count*4) options:0 error:&error];
    N48Buffer *frozenArgs=[[N48Buffer alloc]initWithDevice:[_cb device] length:20 options:0 error:&error];
    N48Buffer *draw=[[N48Buffer alloc]initWithDevice:[_cb device] length:20 options:0 error:&error];
    N48Buffer *padded=[[N48Buffer alloc]initWithDevice:[_cb device] length:MAX(4,(length+3)&~(NSUInteger)3) options:0 error:&error];
    if(!pipeline || !converted || !draw || !padded || !frozenArgs){[_cb n48Fail:error.localizedDescription ?: @"M99 index conversion allocation/compile failed"];return;}
    [self n48EndPass];n48_full_barrier([_cb vk]);
    VkBufferCopy argumentCopy={.srcOffset=argOffset,.dstOffset=0,.size=20};vkCmdCopyBuffer([_cb vk],[args vkBuffer],[frozenArgs vkBuffer],1,&argumentCopy);
    // Pad the last ushort pair before 32-bit shader loads. CopyBuffer copies
    // bytes and does not require a CPU read or word-aligned source offset.
    vkCmdFillBuffer([_cb vk],[padded vkBuffer],0,[padded length],0);n48_full_barrier([_cb vk]);
    if(length){VkBufferCopy copy={.srcOffset=off,.dstOffset=0,.size=length};vkCmdCopyBuffer([_cb vk],[ib vkBuffer],[padded vkBuffer],1,&copy);}
    n48_full_barrier([_cb vk]);
    id<MTLComputeCommandEncoder> e=(id)[_cb computeCommandEncoder];[e setComputePipelineState:pipeline];
    [e setBuffer:(id)padded offset:0 atIndex:0];[e setBuffer:(id)frozenArgs offset:0 atIndex:1];[e setBuffer:(id)converted offset:0 atIndex:2];[e setBuffer:(id)draw offset:0 atIndex:3];
    uint64_t limit=(uint64_t)N48R.lim.maxComputeWorkGroupCount[0]*64;
    if(!limit){[e endEncoding];[_cb n48Fail:@"M99 missing compute group limit"];return;}
    for(uint64_t base=0;base<MAX(1,count);base+=limit) {
        uint32_t cfg[5]={0,(uint32_t)width,(uint32_t)count,0,(uint32_t)base};
        [e setBytes:cfg length:sizeof cfg atIndex:4];
        [e dispatchThreads:MTLSizeMake(MIN(limit,MAX(1,count)-base),1,1) threadsPerThreadgroup:MTLSizeMake(64,1,1)];
    }
    [e endEncoding];if([_cb n48Error])return;
    [_cb n48Retain:args];[_cb n48Retain:frozenArgs];[_cb n48Retain:ib];[_cb n48Retain:padded];[_cb n48Retain:converted];[_cb n48Retain:draw];_dvc=0;
    if(![self n48PrepareDraw:n48_topo(t)])return;
    // The GPU applied baseVertex only to in-range entries. The draw now has
    // baseVertex zero, so robust out-of-range reads give vertex_id zero too.
    bind([_cb vk],[converted vkBuffer],0,MAX(4,count*4),VK_INDEX_TYPE_UINT32);
    n48_DrawIndexedIndirect([_cb vk],[draw vkBuffer],0,1,sizeof(VkDrawIndexedIndirectCommand));
}
@end
