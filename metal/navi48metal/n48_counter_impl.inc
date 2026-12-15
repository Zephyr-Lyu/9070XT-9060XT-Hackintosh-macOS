/* M77: declarations early; implementation after concrete device/encoder classes. */
#ifndef N48_COUNTER_DECLARED
#define N48_COUNTER_DECLARED
#include "n48_counter.h"
#include <mach/mach_time.h>
#include "n48_counter_spv.h"
#include "n48_m77.h"
N48_SHARED extern _Atomic unsigned n48ctr_live;
N48_SHARED void n48ctr_prepare_device(VkDeviceCreateInfo *,const char **);
N48_SHARED void n48ctr_begin(id,id,id,int);
N48_SHARED void n48ctr_end(id,id);
N48_SHARED void n48ctr_complete(id);
N48_SHARED void n48ctr_keep_uncertain(id,VkResult);
N48_SHARED BOOL n48m77_external_write(id,id);
#else
_Atomic unsigned n48ctr_live;
_Static_assert(sizeof(MTLCounterResultTimestamp)==8 && MTLCounterErrorValue==N48CTR_ERROR && MTLCounterDontSample==UINT64_MAX,"M77 timestamp ABI");
_Static_assert(MTLCounterSamplingPointAtStageBoundary==0 && MTLCounterSamplingPointAtDrawBoundary==1 && MTLCounterSamplingPointAtDispatchBoundary==2 && MTLCounterSamplingPointAtTileDispatchBoundary==3 && MTLCounterSamplingPointAtBlitBoundary==4,"M77 sampling-point table");
static char n48ctr_cb_key,n48ctr_attachments_key;
static BOOL n48ctr_calibrated;
static const char *n48ctr_cal_name;
static NSDictionary *n48ctr_diagnostics;
static PFN_vkCmdWriteTimestamp n48ctr_write;
static PFN_vkCmdCopyQueryPoolResults n48ctr_copy;
static PFN_vkGetCalibratedTimestampsEXT n48ctr_cal;
static uint32_t n48ctr_bits;
static VkDescriptorSetLayout n48ctr_dsl;
static VkPipelineLayout n48ctr_layout;
static VkPipeline n48ctr_pipeline;
void n48ctr_prepare_device(VkDeviceCreateInfo *ci,const char **names) {
    if(n48_is_ws() || n48_m3_status()!=N48M3_ENABLED)return;
    uint32_t n=0;if(vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&n,NULL)!=VK_SUCCESS || n>4096)return;
    VkExtensionProperties *p=calloc(n?n:1,sizeof *p);if(!p)return;
    BOOL ext=NO,khr=NO;
    if(vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&n,p)==VK_SUCCESS)for(uint32_t i=0;i<n;i++) {
        ext|=!strcmp(p[i].extensionName,"VK_EXT_calibrated_timestamps");khr|=!strcmp(p[i].extensionName,"VK_KHR_calibrated_timestamps");
    }
    free(p);n48ctr_cal_name=khr?"VK_KHR_calibrated_timestamps":ext?"VK_EXT_calibrated_timestamps":NULL;
    if(n48ctr_cal_name){names[ci->enabledExtensionCount++]=n48ctr_cal_name;n48ctr_calibrated=YES;}
}
static BOOL n48ctr_ready(void) {
    if(n48_is_ws() || n48_m3_status()!=N48M3_ENABLED || !n48_radv_open(NULL))return NO;
    if(!vkGetDeviceProcAddr)return NO;
    static dispatch_once_t once;static BOOL ok;
    dispatch_once(&once,^{
        n48ctr_write=(PFN_vkCmdWriteTimestamp)vkGetDeviceProcAddr(N48R.dev,"vkCmdWriteTimestamp");
        n48ctr_copy=(PFN_vkCmdCopyQueryPoolResults)vkGetDeviceProcAddr(N48R.dev,"vkCmdCopyQueryPoolResults");
        uint32_t n=0;vkGetPhysicalDeviceQueueFamilyProperties(N48R.pd,&n,NULL);
        if(n && n<=4096){VkQueueFamilyProperties *p=calloc(n,sizeof *p);if(p){vkGetPhysicalDeviceQueueFamilyProperties(N48R.pd,&n,p);if(N48R.qfi<n)n48ctr_bits=p[N48R.qfi].timestampValidBits;free(p);}}
        VkPhysicalDeviceFeatures features;vkGetPhysicalDeviceFeatures(N48R.pd,&features);
        uint32_t m;int sh;
        ok=features.shaderInt64 && n48ctr_write && n48ctr_copy && vkCreateQueryPool && vkDestroyQueryPool && vkCmdResetQueryPool && vkGetQueryPoolResults && n48ctr_bits && n48ctr_bits<=64 && n48ctr_period(N48R.lim.timestampPeriod,&m,&sh);
        NSMutableArray *domainValues=[NSMutableArray array];BOOL domainEntry=NO;VkResult domainResult=VK_ERROR_EXTENSION_NOT_PRESENT;const char *calEntry="none";BOOL calFound=NO;
        if(n48ctr_calibrated) {
            BOOL khr=!strcmp(n48ctr_cal_name,"VK_KHR_calibrated_timestamps");
            PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT domains=(PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT)n48_gipa(N48R.inst,khr?"vkGetPhysicalDeviceCalibrateableTimeDomainsKHR":"vkGetPhysicalDeviceCalibrateableTimeDomainsEXT");
            uint32_t count=0;VkTimeDomainEXT d[16];BOOL device=NO;
            domainEntry=domains!=NULL;
            if(domains && (domainResult=domains(N48R.pd,&count,NULL))==VK_SUCCESS && count<=16 && (domainResult=domains(N48R.pd,&count,d))==VK_SUCCESS)for(uint32_t i=0;i<count;i++){device|=d[i]==VK_TIME_DOMAIN_DEVICE_EXT;[domainValues addObject:@(d[i])];}
            calEntry=khr?"vkGetCalibratedTimestampsKHR":"vkGetCalibratedTimestampsEXT";
            PFN_vkGetCalibratedTimestampsEXT cal=(PFN_vkGetCalibratedTimestampsEXT)vkGetDeviceProcAddr(N48R.dev,calEntry);calFound=cal!=NULL;
            if(device)n48ctr_cal=cal;
        }
        n48ctr_diagnostics=@{@"extension":@(n48ctr_cal_name?:"none"),@"domain_entry":@(domainEntry),@"domain_result":@(domainResult),@"domains":domainValues,@"entry":@(calEntry),@"entry_found":@(calFound),@"usable":@(n48ctr_cal!=NULL)};
        N48LOG("M78 calibration: %s",n48ctr_diagnostics.description.UTF8String);
        N48LOG("M77 timestamps: bits %u period %g sampling %d calibrated-device-clock %d",n48ctr_bits,N48R.lim.timestampPeriod,ok,n48ctr_cal!=NULL);
    });return ok;
}
@interface N48Counter : NSObject<MTLCounter> @end
@implementation N48Counter
- (NSString *)name { return MTLCommonCounterTimestamp; }
@end
@interface N48CounterSet : NSObject<MTLCounterSet> @end
@implementation N48CounterSet
- (NSString *)name { return MTLCommonCounterSetTimestamp; }
- (NSArray *)counters { return @[[N48Counter new]]; }
@end
@interface N48CounterPool : NSObject {
@public VkQueryPool pool; uint32_t used; _Atomic BOOL complete; __weak N48CommandBuffer *owner;
}
@end
// Timestamp query pools are recycled. While any MTLCounterSampleBuffer lives, EVERY command buffer got a new
// 16384-query pool (vkCreateQueryPool maps a new buffer object) and destroyed it at the end: Euro Truck Simulator 2 through MoltenVK
// (vkCmdWriteTimestamp) spent a third of its render thread in radv_CreateQueryPool / radv_DestroyQueryPool. A pool is given back here
// only when nothing references it any more (its command buffer and every sample ticket are gone, i.e. the GPU finished and the results
// were dropped); the next user resets it in its own command buffer as before. Off: /private/tmp/n48m-noqpoolreuse.
#define N48CTR_FREE_MAX 32
static VkQueryPool n48ctr_free[N48CTR_FREE_MAX];
static int n48ctr_nfree;
static pthread_mutex_t n48ctr_fmu=PTHREAD_MUTEX_INITIALIZER;
static BOOL n48ctr_reuse_on(void) { static _Atomic int st; int s=atomic_load(&st); if(!s){s=access("/private/tmp/n48m-noqpoolreuse",F_OK)==0?2:1;atomic_store(&st,s);} return s==1; }
static VkQueryPool n48ctr_take_free(void) { VkQueryPool q=VK_NULL_HANDLE; pthread_mutex_lock(&n48ctr_fmu); if(n48ctr_nfree)q=n48ctr_free[--n48ctr_nfree]; pthread_mutex_unlock(&n48ctr_fmu); return q; }
@implementation N48CounterPool
- (void)dealloc {
    if(!pool || !N48R.ok)return;
    if(n48ctr_reuse_on()){BOOL kept=NO;pthread_mutex_lock(&n48ctr_fmu);if(n48ctr_nfree<N48CTR_FREE_MAX){n48ctr_free[n48ctr_nfree++]=pool;kept=YES;}pthread_mutex_unlock(&n48ctr_fmu);if(kept)return;}
    vkDestroyQueryPool(N48R.dev,pool,NULL);
}
@end
@interface N48CounterTicket : NSObject {
@public N48CounterPool *pool; uint32_t query;
}
@end
@implementation N48CounterTicket @end
@interface N48CounterBuffer : NSObject<MTLCounterSampleBuffer> {
@public id dev; NSString *lbl; NSUInteger count,mode; NSMutableArray *slots; BOOL live;
}
@end
@implementation N48CounterBuffer
- (void)dealloc { if(live)atomic_fetch_sub(&n48ctr_live,1); }
- (id)device { return dev; }
- (NSString *)label { return lbl; }
- (NSUInteger)sampleCount { return count; }
- (NSData *)resolveCounterRange:(NSRange)r {
    if(mode!=MTLStorageModeShared || !n48ctr_range(count,r.location,r.length))return nil;
    NSMutableData *data=[NSMutableData dataWithLength:r.length*8];uint64_t *out=data.mutableBytes;
    @synchronized(self) {for(NSUInteger i=0;i<r.length;i++) {
        id slot=slots[r.location+i];out[i]=MTLCounterErrorValue;if(slot==[NSNull null])continue;
        N48CounterTicket *t=slot;if(!atomic_load(&t->pool->complete))continue;
        uint64_t raw[2]={0,0};VkResult rc=vkGetQueryPoolResults(N48R.dev,t->pool->pool,t->query,1,sizeof raw,raw,sizeof raw,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        out[i]=n48ctr_scale(raw[0],n48ctr_bits,N48R.lim.timestampPeriod,rc==VK_SUCCESS && raw[1]);
    }}return data;
}
@end
static N48CounterPool *n48ctr_pool(N48CommandBuffer *cb,BOOL create) {
    N48CounterPool *p=objc_getAssociatedObject(cb,&n48ctr_cb_key);
    if(!p && create && n48ctr_ready()) {
        p=[N48CounterPool new];p->owner=cb;
        if(n48ctr_reuse_on())p->pool=n48ctr_take_free();   // A recycled pool (reset below like a new one)
        VkQueryPoolCreateInfo ci={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,.queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=N48CTR_QUERY_COUNT};
        if(!p->pool && vkCreateQueryPool(N48R.dev,&ci,NULL,&p->pool)!=VK_SUCCESS){p->pool=VK_NULL_HANDLE;[cb n48Fail:@"M77 timestamp query pool allocation failed"];return nil;}
        vkCmdResetQueryPool([cb vk],p->pool,0,N48CTR_QUERY_COUNT); // caller is OUTSIDE a render pass
        objc_setAssociatedObject(cb,&n48ctr_cb_key,p,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }return p;
}
static void n48ctr_sample(N48CommandBuffer *cb,id buffer,NSUInteger index,BOOL ended,BOOL insideRender) {
    if(index==MTLCounterDontSample)return;
    if(ended || ![buffer isKindOfClass:[N48CounterBuffer class]] || [buffer device]!=[cb device] || n48ctr_index([(N48CounterBuffer *)buffer sampleCount],index)!=1){[cb n48Fail:@"M77 counter sample: ended encoder, foreign buffer or invalid sample index"];return;}
    N48CounterPool *p=n48ctr_pool(cb,!insideRender);uint32_t query;
    if(!p || !n48ctr_query(p->used,&query)){[cb n48Fail:@"M77 timestamp pool absent or exhausted (16384 samples per command buffer); create sample buffers before the render encoder"];return;}
    p->used++;N48CounterTicket *t=[N48CounterTicket new];t->pool=p;t->query=query;
    N48CounterBuffer *b=buffer;@synchronized(b){b->slots[index]=t;}
    [cb n48Retain:b];[cb n48Retain:t];
    /* BOTTOM_OF_PIPE is deliberately stronger than withBarrier:NO. It is legal
     * inside a render pass and adds no barrier command / pass split. */
    n48ctr_write([cb vk],VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,p->pool,query);
}
void n48ctr_begin(id encoder,id commandBuffer,id descriptor,int kind) {
    if(!atomic_load(&n48ctr_live))return;
    N48CommandBuffer *cb=commandBuffer;if(!n48ctr_pool(cb,YES))return;
    if(!descriptor)return;
    NSMutableArray *end=[NSMutableArray array];
    for(NSUInteger i=0;i<4;i++) {
        if(kind==0) {
            MTLRenderPassSampleBufferAttachmentDescriptor *a=[(MTLRenderPassDescriptor *)descriptor sampleBufferAttachments][i];if(!a.sampleBuffer)continue;
            n48ctr_sample(cb,a.sampleBuffer,a.startOfVertexSampleIndex,NO,NO);
            n48ctr_sample(cb,a.sampleBuffer,a.startOfFragmentSampleIndex,NO,NO);
            [end addObject:@[a.sampleBuffer,@(a.endOfVertexSampleIndex),@(a.endOfFragmentSampleIndex)]];
        } else {
            MTLComputePassSampleBufferAttachmentDescriptor *a=kind==1?[(MTLComputePassDescriptor *)descriptor sampleBufferAttachments][i]:(id)[(MTLBlitPassDescriptor *)descriptor sampleBufferAttachments][i];
            if(!a.sampleBuffer)continue;n48ctr_sample(cb,a.sampleBuffer,a.startOfEncoderSampleIndex,NO,NO);
            [end addObject:@[a.sampleBuffer,@(a.endOfEncoderSampleIndex)]];
        }
    }
    if(end.count)objc_setAssociatedObject(encoder,&n48ctr_attachments_key,end,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
void n48ctr_end(id encoder,id cb) {
    if(!atomic_load(&n48ctr_live))return;
    NSArray *end=objc_getAssociatedObject(encoder,&n48ctr_attachments_key);
    for(NSArray *a in end)for(NSUInteger i=1;i<a.count;i++)n48ctr_sample(cb,a[0],[a[i] unsignedIntegerValue],NO,NO);
    objc_setAssociatedObject(encoder,&n48ctr_attachments_key,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
void n48ctr_keep_uncertain(id cb,VkResult result) {
    if(result==VK_SUCCESS || result==VK_ERROR_DEVICE_LOST || !atomic_load(&n48ctr_live) || !objc_getAssociatedObject(cb,&n48ctr_cb_key))return;
    // An exhausted fence wait is not completion. Keep the entire CB (queries,
    // resolver scratch/destinations and VkCommandBuffer) until process teardown.
    static NSMutableArray *holds;
    @synchronized([N48CounterBuffer class]) { if(!holds)holds=[NSMutableArray array];if(![holds containsObject:cb])[holds addObject:cb]; }
    N48LOG("M77 counter command buffer retained: GPU completion uncertain (%d)",result);
}
void n48ctr_complete(id obj) {
    if(!atomic_load(&n48ctr_live))return;
    N48CommandBuffer *cb=obj;N48CounterPool *p=n48ctr_pool(cb,NO);
    if(p && [cb fence] && vkGetFenceStatus(N48R.dev,[cb fence])==VK_SUCCESS)atomic_store(&p->complete,YES);
}
@implementation Navi48Device (Metal77Counters)
- (NSArray *)counterSets { return n48ctr_ready()?@[[N48CounterSet new]]:@[]; }
- (BOOL)supportsCounterSampling:(MTLCounterSamplingPoint)p { return n48ctr_point(n48ctr_ready(),p); }
- (id)newCounterSampleBufferWithDescriptor:(MTLCounterSampleBufferDescriptor *)d error:(NSError **)error {
    if(!d || ![d.counterSet isKindOfClass:[N48CounterSet class]] || !n48ctr_count(d.sampleCount) || (d.storageMode!=MTLStorageModeShared && d.storageMode!=MTLStorageModePrivate) || !n48ctr_ready()) {
        if(error)*error=[NSError errorWithDomain:MTLCounterErrorDomain code:MTLCounterSampleBufferErrorInvalid userInfo:@{NSLocalizedDescriptionKey:@"M77: timestamp set, 1..4096 samples, Shared/Private storage and timestamp-capable queue required"}];return nil;
    }
    N48CounterBuffer *b=[N48CounterBuffer new];b->dev=self;b->lbl=[d.label copy];b->count=d.sampleCount;b->mode=d.storageMode;
    b->slots=[NSMutableArray arrayWithCapacity:b->count];for(NSUInteger i=0;i<b->count;i++)[b->slots addObject:[NSNull null]];
    b->live=YES;atomic_fetch_add(&n48ctr_live,1);return b;
}
- (NSDictionary *)n48CounterDiagnostics { (void)n48ctr_ready();return n48ctr_diagnostics?:@{@"unavailable":@YES}; }
- (void)sampleTimestamps:(MTLTimestamp *)cpu gpuTimestamp:(MTLTimestamp *)gpu {
    if(cpu)*cpu=0;if(gpu)*gpu=0;
    if(!n48ctr_ready() || !n48ctr_cal)return;
    VkCalibratedTimestampInfoEXT info={.sType=VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_EXT,.timeDomain=VK_TIME_DOMAIN_DEVICE_EXT};
    uint64_t raw=0,deviation=0,before=mach_absolute_time();VkResult rc=n48ctr_cal(N48R.dev,1,&info,&raw,&deviation);uint64_t after=mach_absolute_time();
    uint64_t ns=n48ctr_scale(raw,n48ctr_bits,N48R.lim.timestampPeriod,rc==VK_SUCCESS);
    if(!n48ctr_pair(before,after,ns,cpu,gpu))N48_ONCE("M78 correlation unavailable: result %d raw %llu scaled %llu mach %llu..%llu deviation %llu",rc,(unsigned long long)raw,(unsigned long long)ns,(unsigned long long)before,(unsigned long long)after,(unsigned long long)deviation);
    /* Approximate mach correlation: midpoint of the call, uncertainty at least
     * half its CPU duration plus Vulkan's maxDeviation. No fabricated clock. */
}
@end
@implementation N48RenderEncoder (Metal77Counters)
- (void)sampleCountersInBuffer:(id)b atSampleIndex:(NSUInteger)i withBarrier:(BOOL)barrier { (void)barrier;n48ctr_sample(_cb,b,i,_ended,_inPass); }
@end
@implementation N48ComputeEncoder (Metal77Counters)
- (void)sampleCountersInBuffer:(id)b atSampleIndex:(NSUInteger)i withBarrier:(BOOL)barrier { if (barrier) [self n48CHFlush]; n48ctr_sample(_cb,b,i,_ended,NO); }
@end
static BOOL n48ctr_resolver(void) {
    @synchronized([N48CounterBuffer class]) {
        if(n48ctr_pipeline)return YES;
        VkDescriptorSetLayoutBinding bindings[2]={{.binding=0,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.descriptorCount=1,.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT},{.binding=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.descriptorCount=1,.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT}};
        VkDescriptorSetLayoutCreateInfo di={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=2,.pBindings=bindings};
        if(!n48ctr_dsl && vkCreateDescriptorSetLayout(N48R.dev,&di,NULL,&n48ctr_dsl)!=VK_SUCCESS)return NO;
        VkPushConstantRange range={VK_SHADER_STAGE_COMPUTE_BIT,0,4};VkPipelineLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,.pSetLayouts=&n48ctr_dsl,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
        if(!n48ctr_layout && vkCreatePipelineLayout(N48R.dev,&li,NULL,&n48ctr_layout)!=VK_SUCCESS)return NO;
        n48ctr_spv b;if(!n48ctr_shader(&b,N48R.lim.timestampPeriod,n48ctr_bits))return NO;
        VkShaderModule sm=VK_NULL_HANDLE;VkShaderModuleCreateInfo si={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=b.n*4,.pCode=b.w};
        if(vkCreateShaderModule(N48R.dev,&si,NULL,&sm)!=VK_SUCCESS)return NO;
        VkComputePipelineCreateInfo pi={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=sm,.pName="main"},.layout=n48ctr_layout};
        VkResult r=vkCreateComputePipelines(N48R.dev,VK_NULL_HANDLE,1,&pi,NULL,&n48ctr_pipeline);vkDestroyShaderModule(N48R.dev,sm,NULL);return r==VK_SUCCESS;
    }
}
@implementation N48BlitEncoder (Metal77Counters)
- (void)sampleCountersInBuffer:(id)b atSampleIndex:(NSUInteger)i withBarrier:(BOOL)barrier { (void)barrier;n48ctr_sample(_cb,b,i,_ended,NO); }
- (void)resolveCounters:(id)buffer inRange:(NSRange)r destinationBuffer:(id)destination destinationOffset:(NSUInteger)offset {
    if(_ended || ![buffer isKindOfClass:[N48CounterBuffer class]] || ![destination isKindOfClass:[N48Buffer class]] || [buffer device]!=[_cb device] || [destination device]!=[_cb device] || !n48ctr_range([(N48CounterBuffer *)buffer sampleCount],r.location,r.length) || !n48ctr_destination([destination length],offset,r.length)) {[_cb n48Fail:@"M77 GPU counter resolve: invalid buffer, range, offset or encoder state"];return;}
    if(!r.length)return;
    if(!n48ctr_resolver()){[_cb n48Fail:@"M77 GPU timestamp resolver pipeline unavailable"];return;}
    N48CounterBuffer *b=buffer;N48Buffer *dst=destination;
    N48Buffer *raw=[[N48Buffer alloc] initWithDevice:[_cb device] length:r.length*16 options:MTLResourceStorageModeShared error:NULL];
    if(!raw){[_cb n48Fail:@"M77 GPU counter resolve: scratch allocation failed"];return;}
    [_cb n48Retain:raw];[_cb n48Retain:b];[_cb n48Retain:dst];
    vkCmdFillBuffer([_cb vk],[raw vkBuffer],0,r.length*16,0);n48_full_barrier([_cb vk]);
    @synchronized(b){for(NSUInteger i=0;i<r.length;i++) {
        id slot=b->slots[r.location+i];if(slot==[NSNull null])continue;N48CounterTicket *t=slot;
        if(t->pool->owner!=_cb && !atomic_load(&t->pool->complete)){[_cb n48Fail:@"M77 resolve from another incomplete command buffer is unsupported; complete its producer first"];return;}
        [_cb n48Retain:t];n48ctr_copy([_cb vk],t->pool->pool,t->query,1,[raw vkBuffer],i*16,16,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WITH_AVAILABILITY_BIT|VK_QUERY_RESULT_WAIT_BIT);
    }}
    n48_full_barrier([_cb vk]);
    uint64_t align=MAX((uint64_t)8,N48R.lim.minStorageBufferOffsetAlignment),base=offset/align*align,span=(offset-base)+r.length*8;
    if(span>N48R.lim.maxStorageBufferRange){[_cb n48Fail:@"M77 counter resolve exceeds storage-buffer range"];return;}
    VkDescriptorSet set=[_cb n48AllocSet:n48ctr_dsl];if(!set)return;
    VkDescriptorBufferInfo info[2]={{[raw vkBuffer],0,r.length*16},{[dst vkBuffer],base,span}};
    VkWriteDescriptorSet writes[2];for(unsigned i=0;i<2;i++)writes[i]=(VkWriteDescriptorSet){.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.dstBinding=i,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&info[i]};
    vkUpdateDescriptorSets(N48R.dev,2,writes,0,NULL);uint32_t outBase=(uint32_t)((offset-base)/8);
    vkCmdBindPipeline([_cb vk],VK_PIPELINE_BIND_POINT_COMPUTE,n48ctr_pipeline);vkCmdBindDescriptorSets([_cb vk],VK_PIPELINE_BIND_POINT_COMPUTE,n48ctr_layout,0,1,&set,0,NULL);
    vkCmdPushConstants([_cb vk],n48ctr_layout,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&outBase);vkCmdDispatch([_cb vk],(uint32_t)r.length,1,1);n48_full_barrier([_cb vk]);
}
@end
#endif
