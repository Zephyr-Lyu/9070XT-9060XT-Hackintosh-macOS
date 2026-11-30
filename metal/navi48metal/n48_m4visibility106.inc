/* M106: M4-only query ownership and GPU reduction. Never installs a hook on
 * legacy encoders and never registers a CPU-completion visibility job. */
#include "n48_m4visibility106.h"
@interface N48M106VisibilityPool : NSObject {
@public VkQueryPool pool; uint32_t used; NSUInteger owners[N48M106_QUERY_CHUNK]; N48Buffer *raw;
}
@end
@implementation N48M106VisibilityPool
- (void)dealloc { if(pool)vkDestroyQueryPool(N48R.dev,pool,NULL); }
@end
@interface N48M106VisibilitySlot : NSObject {
@public NSUInteger offset; BOOL counting;
}
@end
@implementation N48M106VisibilitySlot @end
@interface N48M106Visibility : NSObject {
@public N48Buffer *destination; NSMutableArray<N48M106VisibilityPool *> *pools;
    NSMutableArray<N48M106VisibilitySlot *> *slots; NSMutableDictionary<NSNumber *,NSNumber *> *indices;
    NSUInteger mode,index; BOOL active,accumulate;
}
@end
@implementation N48M106Visibility @end
static const char n48_m106_visibility_pipeline_key;
static id n48_m106_visibility_pipeline(id device,NSError **error) {
    @synchronized(device) {
        id p=objc_getAssociatedObject(device,&n48_m106_visibility_pipeline_key);if(p)return p;
        NSString *src=@"#include <metal_stdlib>\nusing namespace metal;\ntypedef uint uint32_t;\n"
            "kernel void n48_visibility106(device const uint *raw [[buffer(0)]],"
            "device const uint *owners [[buffer(1)]],device uint *out [[buffer(2)]],"
            "device const uint *modes [[buffer(3)]],constant uint *cfg [[buffer(4)]],"
            "uint tid [[thread_position_in_grid]]) {" N48M106_STRING(N48M106_REDUCE_BODY) "}";
        id<MTLLibrary> library=[device newLibraryWithSource:src options:nil error:error];
        id<MTLFunction> function=[library newFunctionWithName:@"n48_visibility106"];
        p=function?[device newComputePipelineStateWithFunction:function error:error]:nil;
        if(p && ![(N48ComputePipelineState *)p noop])objc_setAssociatedObject(device,&n48_m106_visibility_pipeline_key,p,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        else p=nil;
        return p;
    }
}
static N48Buffer *n48_m106_visibility_buffer(N48CommandBuffer *cb,NSUInteger bytes,BOOL shared) {
    NSError *error=nil;N48Buffer *b=[[N48Buffer alloc]initWithDevice:[cb device] length:bytes options:shared?MTLResourceStorageModeShared:MTLResourceStorageModePrivate error:&error];
    if(!b)[cb n48Fail:error.localizedDescription ?: @"M106 visibility scratch allocation failed"];
    else [cb n48Retain:b];
    return b;
}
static void n48_m106_visibility_resolve(N48CommandBuffer *cb,N48M106Visibility *v) {
    if(!v || !v->slots.count || [cb n48Error])return;
    VkCommandBuffer cmd=[cb vk];
    PFN_vkCmdCopyQueryPoolResults copy=(PFN_vkCmdCopyQueryPoolResults)vkGetDeviceProcAddr(N48R.dev,"vkCmdCopyQueryPoolResults");
    NSError *error=nil;id pipeline=v->pools.count?n48_m106_visibility_pipeline([cb device],&error):nil;
    if(v->pools.count && (!copy || !pipeline)){[cb n48Fail:error.localizedDescription ?: @"M106 visibility query copy/reduction unavailable"];return;}
    n48_full_barrier(cmd);
    for(N48M106VisibilityPool *p in v->pools) {
        p->raw=n48_m106_visibility_buffer(cb,p->used*16,NO);if(!p->raw)return;
        // All begun queries are ended before this copy; never wait on unused
        // pool entries. WAIT supplies availability before the compute read.
        copy(cmd,p->pool,0,p->used,[p->raw vkBuffer],0,16,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT|VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
    }
    n48_full_barrier(cmd);
    for(NSUInteger start=0;start<v->slots.count;start+=N48M106_QUERY_CHUNK) {
        NSUInteger count=MIN(N48M106_QUERY_CHUNK,v->slots.count-start);
        N48Buffer *out=n48_m106_visibility_buffer(cb,count*8,NO);
        N48Buffer *modes=n48_m106_visibility_buffer(cb,count*4,YES);if(!out || !modes)return;
        uint32_t *modeBytes=[modes contents];
        for(NSUInteger i=0;i<count;i++) {
            N48M106VisibilitySlot *s=v->slots[start+i];modeBytes[i]=s->counting;
            if(v->accumulate){VkBufferCopy region={s->offset,i*8,8};vkCmdCopyBuffer(cmd,[v->destination vkBuffer],[out vkBuffer],1,&region);}
        }
        if(!v->accumulate)vkCmdFillBuffer(cmd,[out vkBuffer],0,count*8,0);
        n48_full_barrier(cmd);
        for(N48M106VisibilityPool *p in v->pools) {
            uint32_t ownerBytes[N48M106_QUERY_CHUNK];BOOL used=NO;
            for(uint32_t q=0;q<p->used;q++) {
                NSUInteger k=p->owners[q];ownerBytes[q]=(k>=start && k-start<count)?(uint32_t)(k-start):UINT32_MAX;
                used|=ownerBytes[q]!=UINT32_MAX;
            }
            if(!used)continue;
            N48Buffer *owners=n48_m106_visibility_buffer(cb,p->used*4,YES);if(!owners)return;
            memcpy([owners contents],ownerBytes,p->used*4);
            id<MTLComputeCommandEncoder> e=(id)[cb computeCommandEncoder];
            if(!e){[cb n48Fail:@"M106 visibility reduction encoder allocation failed"];return;}
            [e setComputePipelineState:pipeline];[e setBuffer:(id)p->raw offset:0 atIndex:0];[e setBuffer:(id)owners offset:0 atIndex:1];
            [e setBuffer:(id)out offset:0 atIndex:2];[e setBuffer:(id)modes offset:0 atIndex:3];uint32_t cfg[2]={p->used,(uint32_t)count};
            [e setBytes:cfg length:sizeof cfg atIndex:4];
            [e dispatchThreadgroups:MTLSizeMake((count+31)/32,1,1) threadsPerThreadgroup:MTLSizeMake(32,1,1)];[e endEncoding];
            if([cb n48Error])return;
            n48_full_barrier(cmd);
        }
        for(NSUInteger i=0;i<count;i++) {
            VkBufferCopy region={i*8,v->slots[start+i]->offset,8};vkCmdCopyBuffer(cmd,[out vkBuffer],[v->destination vkBuffer],1,&region);
        }
        n48_full_barrier(cmd);
    }
}
