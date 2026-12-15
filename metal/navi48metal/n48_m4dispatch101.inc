/* M101: all dispatch work below is called exclusively by the M4 adapters. */
#include "n48_m4dispatch101.h"
const char n48_m101_descriptor_key,n48_m101_limits_key,n48_m101_shader_key;
@interface N48M101Shader : NSObject {
@public VkShaderModule module; NSMutableDictionary *variants;
}
@end
@implementation N48M101Shader
- (instancetype)init {self=[super init];if(self){variants=[NSMutableDictionary dictionary];}return self;}
- (void)dealloc {if(N48R.ok){for(NSValue *p in variants.allValues)vkDestroyPipeline(N48R.dev,(VkPipeline)p.pointerValue,NULL);if(module)vkDestroyShaderModule(N48R.dev,module,NULL);}}
@end
@interface N48ComputePipelineState (M101)
- (VkPipeline)n48M101Pipeline:(const uint32_t *)local error:(NSError **)error;
@end
@implementation N48ComputePipelineState (M101)
- (VkPipeline)n48M101Pipeline:(const uint32_t *)local error:(NSError **)error {
    @synchronized(self) {
        N48M101Shader *s=objc_getAssociatedObject(self,&n48_m101_shader_key);
        if(!s) {
            MTLComputePipelineDescriptor *d=objc_getAssociatedObject(self,&n48_m101_descriptor_key);
            if(!d || _mode!=1){if(error)*error=n48_err(101,@"M101 exact indirect requires an M4 ThreadsDynamic pipeline");return VK_NULL_HANDLE;}
            N48_LK_SCOPE;n48x_linkage_compute(d);id fn=d.computeFunction;
            if(!n48v_compute(self,_dev,&fn,error))return VK_NULL_HANDLE;
            NSData *original=n48_spv_lookup(fn,"kernel",error,NULL,NULL);if(!original)return VK_NULL_HANDLE;
            static n48x_xlib lib;static int (*lower)(const uint8_t *,size_t,uint32_t,uint8_t **,size_t *,char *,size_t);
            static dispatch_once_t once;static char loadError[512];dispatch_once(&once,^{if(!n48x_xlib_load(&lib,n48x_xlib_path().fileSystemRepresentation,loadError,sizeof loadError))*(void **)&lower=dlsym(lib.h,"n48x_dispatch_record_m101_v1");});
            if(!lower){if(error)*error=n48_err(101,@"M101 requires translator v68 dispatch-record export");return VK_NULL_HANDLE;}
            uint8_t *bytes=NULL;size_t size=0;char why[1024]={0};int rc=lower(original.bytes,original.length,_pcOff,&bytes,&size,why,sizeof why);
            if(rc){if(error)*error=n48_err(101,[NSString stringWithUTF8String:why]);lib.freep(bytes,size);return VK_NULL_HANDLE;}
            s=[N48M101Shader new];s->module=n48_spv_module(bytes,size,"M101 GPU dispatch record",error);lib.freep(bytes,size);if(!s->module)return VK_NULL_HANDLE;
            objc_setAssociatedObject(self,&n48_m101_shader_key,s,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        NSNumber *key=@((uint64_t)local[0]|((uint64_t)local[1]<<20)|((uint64_t)local[2]<<40));NSValue *v=s->variants[key];
        if(!v){VkSpecializationMapEntry me[3]={{0,0,4},{1,4,4},{2,8,4}};VkSpecializationInfo si={3,me,12,local};
            VkComputePipelineCreateInfo ci={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=_pl,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=s->module,.pName=_ep,.pSpecializationInfo=&si}};
            VkPipeline p=VK_NULL_HANDLE;VkResult vr=vkCreateComputePipelines(N48R.dev,N48R.pc,1,&ci,NULL,&p);if(vr!=VK_SUCCESS){if(error)*error=n48_err(101,@"M101 local-size variant creation failed");return VK_NULL_HANDLE;}v=[NSValue valueWithPointer:(void *)p];s->variants[key]=v;
        }return (VkPipeline)v.pointerValue;
    }
}
@end
static const char n48_m101_converter_key;
static id n48_m101_converter(id device,NSError **error) {
    @synchronized(device) {
        id p=objc_getAssociatedObject(device,&n48_m101_converter_key);if(p)return p;
        NSString *src=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void convert101(device const uint *in [[buffer(0)]],device const uint *shape [[buffer(1)]],device uint *out [[buffer(2)]],constant uint *lim [[buffer(3)]],uint t [[thread_position_in_grid]]) {"
        "device uint *o=out+16*t;for(uint j=0;j<16;j++)o[j]=0;o[3]=2;uint product=1;"
        "for(uint d=0;d<3;d++){uint n=in[d+3];if(!n||n>lim[d]||n>lim[6]/product)return;product*=n;}"
        "o[3]=1;uint groups[3];for(uint d=0;d<3;d++){uint n=in[d+3],f=in[d]/n,r=in[d]%n,s=shape[3*t+d];if(f>lim[d+3]){o[3]=2;return;}if(!in[d])return;"
        "if(s==n){if(!f)return;groups[d]=f;}else if(s==r&&r){groups[d]=1;o[7+d]=f*n;o[10+d]=f;}else return;o[4+d]=in[d];o[13+d]=f+uint(r!=0);}"
        "for(uint d=0;d<3;d++)o[d]=groups[d];o[3]=0;}";
        id<MTLLibrary> l=[device newLibraryWithSource:src options:nil error:error];id f=[l newFunctionWithName:@"convert101"];p=f?[device newComputePipelineStateWithFunction:f error:error]:nil;
        if(p)objc_setAssociatedObject(device,&n48_m101_converter_key,p,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return p;
    }
}
@interface N48ComputeEncoder (M101)
- (void)n48M101Groups:(N48Buffer *)buffer offset:(NSUInteger)offset local:(MTLSize)tpt;
- (void)n48M101Threads:(N48Buffer *)buffer offset:(NSUInteger)offset;
@end
@implementation N48ComputeEncoder (M101)
- (void)n48M101Groups:(N48Buffer *)buffer offset:(NSUInteger)offset local:(MTLSize)tpt {

    if (_ended || [_cb n48Error]) { if (_ended) [_cb n48Fail:@"indirect dispatch after endEncoding"]; return; }
    if (!n48_indirect_buffer(_cb,buffer,offset,2)) return;
    if (!_pso) { [_cb n48Fail:@"indirect dispatch without a compute pipeline"]; return; }
    N48ComputePipelineState *real=[_pso n48Real]; if (real) { _pso=real; [_cb n48Retain:real]; }
    if(!n48v_prepare(self,_pso,_cb,&_st,2))return;
    if([_pso noop] || !n48_DispatchIndirect || ([_pso mode]!=0 && [_pso mode]!=1) || ([_pso mode]==0 && [_pso pcSize]!=0)){[_cb n48Fail:@"M101 invalid GPU-indirect pipeline"];return;}
    uint32_t nom[3]={(uint32_t)tpt.width,(uint32_t)tpt.height,(uint32_t)tpt.depth};
    uint64_t local[3]={tpt.width,tpt.height,tpt.depth}, product=1;
    for (unsigned i=0;i<3;i++) {
        if (!local[i] || ([_pso mode]==0 && local[i]!=[_pso nominalLocal][i]) || local[i]>N48R.lim.maxComputeWorkGroupSize[i] || local[i]>N48R.lim.maxComputeWorkGroupInvocations/product) {
            [_cb n48Fail:@"indirect dispatch local size must match Workgroups metadata and device axis/invocation limits"]; return;
        }
        product*=local[i];
    }
    VkPipeline pipeline=[_pso pipelineForLocal:nom];
    if (!pipeline) { [_cb n48Fail:@"indirect dispatch cannot build compute pipeline"]; return; }
    n48_full_barrier([_cb vk]);
    if (!n48_rt_check(_pso,&_st,2,_cb)) return; // M72
    if (![_cb n48ResolveEmbedded:[_pso pb] count:[_pso npb] state:&_st]) return;
    id dev = [_cb device];
    if (n48_m3_status() == N48M3_ENABLED && ([_pso n48Heap] || _m3Uses.count)) {
        n48_full_barrier([_cb vk]);
        const BOOL prep = _m3Dirty; _m3Dirty = NO;   // reviewer: once per change of the declarations, not once per dispatch
        if (prep) for (id r in _m3Uses) if ([r isKindOfClass:[N48Texture class]]) {
            N48Texture *t = r; BOOL write = ([[_m3Uses objectForKey:r] unsignedIntegerValue] & MTLResourceUsageWrite) != 0;
            n48_ios_usek(_cb, t, YES, write, N48DF_W_COMPUTE);
            n48_tex_to([_cb vk], t, write ? VK_IMAGE_LAYOUT_GENERAL : n48_m3_sample_layout(t));
        }
        if ([_cb n48Error]) return;
    }
    n48_each_tex([_pso pb], [_pso npb], &_st, dev, ^(N48Texture *t, VkImageLayout l) { n48_ios_usek(self->_cb, t, YES, l == VK_IMAGE_LAYOUT_GENERAL, N48DF_W_COMPUTE); n48_tex_to([self->_cb vk], t, l); });
    VkCommandBuffer cmd = [_cb vk];
    VkDescriptorSet s = VK_NULL_HANDLE;
    if ([_pso npb]) { s = [_cb n48AllocSet:[_pso dsl]]; if (!s || ![_cb n48FillSet:s bindings:[_pso pb] count:[_pso npb] state:&_st stage:"compute"]) return; }
    // Metal 52 BEGIN dispatch_heap: step E
    if ([_pso n48Heap]) { const VkDescriptorSet hs_ = N48M3H.set; vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], N48M3H_SET, 1, &hs_, 0, NULL); }
    // Metal 52 END dispatch_heap
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    if (s) vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,[_pso layout],0,1,&s,0,NULL);
    if([_pso mode]==1 && [_pso pcSize]) {
        uint32_t words[12]={0x80000000u|nom[0],0x80000000u|nom[1],0x80000000u|nom[2],0,0,0,0,0,0,0x80000000u,0x80000000u,0x80000000u};
        vkCmdPushConstants(cmd,[_pso layout],VK_SHADER_STAGE_COMPUTE_BIT,[_pso pcOffset],sizeof words,words);
    }
    [_cb n48M77DidDispatch];
    n48_DispatchIndirect(cmd,[(N48Buffer *)buffer vkBuffer],offset);
    n48_full_barrier(cmd); n48ch_reset(&_ch);
}
- (void)n48M101Threads:(N48Buffer *)buffer offset:(NSUInteger)offset {
    if(_ended || [_cb n48Error])return;
    if(!_pso || [_pso noop] || [_pso mode]!=1 || !n48_DispatchIndirect){[_cb n48Fail:@"M101 exact indirect requires a real ThreadsDynamic pipeline"];return;}
    NSArray *config=objc_getAssociatedObject(_pso,&n48_m101_limits_key);
    uint32_t limits[7];for(unsigned d=0;d<3;d++){limits[d]=N48R.lim.maxComputeWorkGroupSize[d];limits[d+3]=N48R.lim.maxComputeWorkGroupCount[d];}limits[6]=N48R.lim.maxComputeWorkGroupInvocations;
    uint32_t bounds[3];for(unsigned d=0;d<3;d++)bounds[d]=MIN(limits[d],limits[6]);
    if(config){if([config[3] unsignedIntValue])limits[6]=MIN(limits[6],[config[3] unsignedIntValue]);for(unsigned d=0;d<3;d++)if([config[d] unsignedIntValue])bounds[d]=[config[d] unsignedIntValue];}
    NSMutableData *shapes=[NSMutableData data];
    for(uint32_t x=1;x<=MIN(bounds[0],limits[6]);x++)for(uint32_t y=1;y<=MIN(bounds[1],limits[6]/x);y++)for(uint32_t z=1;z<=MIN(bounds[2],limits[6]/x/y);z++){uint32_t shape[3]={x,y,z};[shapes appendBytes:shape length:12];}
    NSUInteger count=shapes.length/12;if(!count || count>UINT32_MAX/64){[_cb n48Fail:@"M101 invalid variant domain"];return;}
    NSError *error=nil;id converter=n48_m101_converter([_cb device],&error);
    N48Buffer *frozen=[[N48Buffer alloc]initWithDevice:[_cb device] length:24 options:0 error:&error];
    N48Buffer *domain=[[N48Buffer alloc]initWithDevice:[_cb device] length:shapes.length options:0 error:&error];
    N48Buffer *records=[[N48Buffer alloc]initWithDevice:[_cb device] length:count*64 options:0 error:&error];
    if(!converter || !frozen || !domain.contents || !records || ![records n48M3Address]){[_cb n48Fail:error.localizedDescription ?: @"M101 conversion allocation/address failed"];return;}
    memcpy(domain.contents,shapes.bytes,shapes.length);
    n48_full_barrier([_cb vk]);VkBufferCopy copy={.srcOffset=offset,.dstOffset=0,.size=24};vkCmdCopyBuffer([_cb vk],[buffer vkBuffer],[frozen vkBuffer],1,&copy);n48_full_barrier([_cb vk]);
    id<MTLComputeCommandEncoder> conversion=(id)[_cb computeCommandEncoder];[conversion setComputePipelineState:converter];
    [conversion setBuffer:(id)frozen offset:0 atIndex:0];[conversion setBuffer:(id)domain offset:0 atIndex:1];[conversion setBuffer:(id)records offset:0 atIndex:2];[conversion setBytes:limits length:sizeof limits atIndex:3];
    [conversion dispatchThreads:MTLSizeMake(count,1,1) threadsPerThreadgroup:MTLSizeMake(1,1,1)];[conversion endEncoding];
    [_cb n48Retain:buffer];[_cb n48Retain:frozen];[_cb n48Retain:domain];[_cb n48Retain:records];
    if([_cb n48Error] || !n48v_prepare(self,_pso,_cb,&_st,2))return;
    if (!n48_rt_check(_pso,&_st,2,_cb)) return; // M72
    if (![_cb n48ResolveEmbedded:[_pso pb] count:[_pso npb] state:&_st]) return;
    id dev = [_cb device];
    if (n48_m3_status() == N48M3_ENABLED && ([_pso n48Heap] || _m3Uses.count)) {
        n48_full_barrier([_cb vk]);
        const BOOL prep = _m3Dirty; _m3Dirty = NO;   // reviewer: once per change of the declarations, not once per dispatch
        if (prep) for (id r in _m3Uses) if ([r isKindOfClass:[N48Texture class]]) {
            N48Texture *t = r; BOOL write = ([[_m3Uses objectForKey:r] unsignedIntegerValue] & MTLResourceUsageWrite) != 0;
            n48_ios_usek(_cb, t, YES, write, N48DF_W_COMPUTE);
            n48_tex_to([_cb vk], t, write ? VK_IMAGE_LAYOUT_GENERAL : n48_m3_sample_layout(t));
        }
        if ([_cb n48Error]) return;
    }
    n48_each_tex([_pso pb], [_pso npb], &_st, dev, ^(N48Texture *t, VkImageLayout l) { n48_ios_usek(self->_cb, t, YES, l == VK_IMAGE_LAYOUT_GENERAL, N48DF_W_COMPUTE); n48_tex_to([self->_cb vk], t, l); });
    VkCommandBuffer cmd = [_cb vk];
    VkDescriptorSet s = VK_NULL_HANDLE;
    if ([_pso npb]) { s = [_cb n48AllocSet:[_pso dsl]]; if (!s || ![_cb n48FillSet:s bindings:[_pso pb] count:[_pso npb] state:&_st stage:"compute"]) return; }
    // Metal 52 BEGIN dispatch_heap: step E
    if ([_pso n48Heap]) { const VkDescriptorSet hs_ = N48M3H.set; vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], N48M3H_SET, 1, &hs_, 0, NULL); }
    // Metal 52 END dispatch_heap
    const uint32_t *locals=shapes.bytes;
    for(NSUInteger i=0;i<count;i++) {
        VkPipeline pipeline=[_pso n48M101Pipeline:locals+3*i error:&error];if(!pipeline){[_cb n48Fail:error.localizedDescription ?: @"M101 variant failed"];return;}
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        if(s)vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,[_pso layout],0,1,&s,0,NULL);
        if([_pso pcSize]){uint64_t address=[records n48M3Address]+i*64+16;vkCmdPushConstants(cmd,[_pso layout],VK_SHADER_STAGE_COMPUTE_BIT,[_pso pcOffset],8,&address);}
        n48_DispatchIndirect(cmd,[records vkBuffer],i*64);
    }
    [_cb n48M77DidDispatch];n48_full_barrier(cmd);n48ch_reset(&_ch);
}
@end

#include "n48_m4tg104.inc"
#include "n48_m4tensor104.inc"
