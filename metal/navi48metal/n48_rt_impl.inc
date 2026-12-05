/* M72: declarations precede the existing classes; implementation follows them. */
#ifndef N48_RT_DECLARED
#define N48_RT_DECLARED
#include "n48_rt.h"
static BOOL n48rt_enabled;
/* Reviewer (Metal 75): n48rt_enabled is true in EVERY Metal 3 process on this card (RADV has the extensions), so the hooks on the draw /
 * dispatch / descriptor paths are keyed on n48rt_live instead: set once the process creates its first acceleration structure, asks for its
 * sizes, opens an acceleration encoder or makes a ray pipeline. Until then they cost one load of this flag. (The CPU-snapshot rule's
 * "a GPU encoder came first" mark was missing before the first ray call. M76 rejects CPU snapshots on command buffers created
 * before the activation epoch; this costs nothing on ordinary encoder/draw paths.) */
static _Atomic BOOL n48rt_live;
static uint64_t n48rt_epoch;
static void n48_rt_activate(void);
static void n48_rt_prepare(VkDeviceCreateInfo *,const char **);
static void n48_rt_load(void);
static BOOL n48_rt_hidden_selector(Class,SEL);
static BOOL n48_rt_use(id,id,NSUInteger);
static void n48_rt_gpu_encoder(id);
static BOOL n48_rt_fill(id,VkDescriptorSet,const void *,uint32_t,const void *);
static NSData *n48_rt_spv(id,const char *,NSError **,NSString **,NSDictionary **,BOOL *);
static void n48_rt_pipeline(id,NSDictionary *,unsigned);
static BOOL n48_rt_check(id,const void *,unsigned,id);
static BOOL n48_rt_special(const void *,const void *);
static BOOL n48_rt_is_ray(id);
static BOOL n48_rt_has_pipeline(id);
static BOOL n48_rt_bridge_ready(void);
static void n48_rt_link_clear(int);
static void n48_rt_link_failure(int,id,NSString *);
#else
static void n48_rt_activate(void) { static dispatch_once_t once;dispatch_once(&once,^{n48rt_epoch=n48_now();n48rt_live=YES;}); }
_Static_assert(sizeof(MTLAccelerationStructureInstanceDescriptor)==64 &&
    sizeof(MTLAccelerationStructureUserIDInstanceDescriptor)==68 &&
    offsetof(MTLAccelerationStructureInstanceDescriptor,options)==48 &&
    offsetof(MTLAccelerationStructureInstanceDescriptor,mask)==52 &&
    offsetof(MTLAccelerationStructureInstanceDescriptor,intersectionFunctionTableOffset)==56 &&
    offsetof(MTLAccelerationStructureInstanceDescriptor,accelerationStructureIndex)==60 &&
    offsetof(MTLAccelerationStructureUserIDInstanceDescriptor,userID)==64,"Metal instance records");
_Static_assert(MTLAccelerationStructureInstanceOptionDisableTriangleCulling==1 &&
    MTLAccelerationStructureInstanceOptionTriangleFrontFacingWindingCounterClockwise==2 &&
    MTLAccelerationStructureInstanceOptionOpaque==4 && MTLAccelerationStructureInstanceOptionNonOpaque==8,"Metal instance flags");
_Static_assert(VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR==1 &&
    VK_GEOMETRY_INSTANCE_TRIANGLE_FLIP_FACING_BIT_KHR==2 &&
    VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR==4 && VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR==8,"Vulkan instance flags");
static VkPhysicalDeviceAccelerationStructureFeaturesKHR n48rt_asf;
static VkPhysicalDeviceRayQueryFeaturesKHR n48rt_rqf;
static VkPhysicalDeviceAccelerationStructurePropertiesKHR n48rt_limits;
#define N48RT_FUNCS(X) X(vkCreateAccelerationStructureKHR) X(vkDestroyAccelerationStructureKHR) X(vkGetAccelerationStructureBuildSizesKHR) X(vkGetAccelerationStructureDeviceAddressKHR) X(vkCmdBuildAccelerationStructuresKHR) X(vkCmdCopyAccelerationStructureKHR) X(vkCmdUpdateBuffer)
#define N48RT_DECL(n) static PFN_##n n48rt_##n;
N48RT_FUNCS(N48RT_DECL)
#undef N48RT_DECL
static void n48_rt_prepare(VkDeviceCreateInfo *ci,const char **names) {
    if(n48_m3_status()!=N48M3_ENABLED || !N48R.m3.addresses || !vkGetPhysicalDeviceFeatures2 || !vkGetPhysicalDeviceProperties2)return;
    uint32_t count=0; if(vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&count,NULL)!=VK_SUCCESS || count>4096)return;
    VkExtensionProperties *ext=calloc(count?count:1,sizeof *ext);if(!ext)return;
    BOOL as=NO,rq=NO,deferred=NO,pipeline=NO;
    if(vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&count,ext)==VK_SUCCESS)for(uint32_t i=0;i<count;i++) {
        const char *n=ext[i].extensionName;
        as|=!strcmp(n,VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);rq|=!strcmp(n,VK_KHR_RAY_QUERY_EXTENSION_NAME);
        deferred|=!strcmp(n,VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);pipeline|=!strcmp(n,VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
    }
    free(ext);
    n48rt_rqf=(VkPhysicalDeviceRayQueryFeaturesKHR){.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    n48rt_asf=(VkPhysicalDeviceAccelerationStructureFeaturesKHR){.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,.pNext=&n48rt_rqf};
    VkPhysicalDeviceFeatures2 f={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&n48rt_asf};
    if(as&&rq&&deferred)vkGetPhysicalDeviceFeatures2(N48R.pd,&f);
    n48rt_enabled=n48rt_features(1,as,rq,deferred,N48R.m3.addresses,n48rt_asf.accelerationStructure,n48rt_rqf.rayQuery);
    N48LOG("Metal 72: acceleration_structure=%d ray_query=%d deferred_host_operations=%d ray_tracing_pipeline=%d -> native queries %d",as,rq,deferred,pipeline,n48rt_enabled);
    if(!n48rt_enabled)return;
    n48rt_asf=(VkPhysicalDeviceAccelerationStructureFeaturesKHR){.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,.pNext=&n48rt_rqf,.accelerationStructure=VK_TRUE};
    n48rt_rqf=(VkPhysicalDeviceRayQueryFeaturesKHR){.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR,.pNext=(void *)ci->pNext,.rayQuery=VK_TRUE};
    ci->pNext=&n48rt_asf;
    names[ci->enabledExtensionCount++]=VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME;
    names[ci->enabledExtensionCount++]=VK_KHR_RAY_QUERY_EXTENSION_NAME;
    names[ci->enabledExtensionCount++]=VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME;
    n48rt_limits=(VkPhysicalDeviceAccelerationStructurePropertiesKHR){.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 p={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,.pNext=&n48rt_limits};vkGetPhysicalDeviceProperties2(N48R.pd,&p);
}
static void n48_rt_load(void) {
    if(!n48rt_enabled)return;
    if(!N48R.m3.addresses || !vkGetDeviceProcAddr){n48rt_enabled=NO;return;}
#define N48RT_LOAD(n) n48rt_##n=(PFN_##n)vkGetDeviceProcAddr(N48R.dev,#n);if(!n48rt_##n)n48rt_enabled=NO;
    N48RT_FUNCS(N48RT_LOAD)
#undef N48RT_LOAD
}
static __thread void *n48rt_link_errors[3];
static void n48_rt_link_clear(int slot){if(n48rt_link_errors[slot]){CFRelease(n48rt_link_errors[slot]);n48rt_link_errors[slot]=NULL;}}
static void n48_rt_link_failure(int slot,id fn,NSString *why){if(n48_m3_status()!=N48M3_ENABLED || !fn)return;n48_rt_link_clear(slot);n48rt_link_errors[slot]=(void *)CFBridgingRetain(@{@"fn":fn,@"why":why});}
static char n48rt_gpu_key,n48rt_pipeline_key,n48rt_ray_key,n48rt_writes_key;
static BOOL n48_rt_is_ray(id f){return n48_m3_status()==N48M3_ENABLED && [objc_getAssociatedObject(f,&n48rt_ray_key) boolValue];}
static BOOL n48_rt_has_pipeline(id p){return n48rt_live && objc_getAssociatedObject(p,&n48rt_pipeline_key)!=nil;}
static void n48_rt_write(id cb,id b){NSMutableSet *set=objc_getAssociatedObject(cb,&n48rt_writes_key);if(!set){set=[NSMutableSet set];objc_setAssociatedObject(cb,&n48rt_writes_key,set,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}[set addObject:b];}
static BOOL n48_rt_cpu_unsafe(id cb,id b){return [cb n48TBegin]<=n48rt_epoch || objc_getAssociatedObject(cb,&n48rt_gpu_key)!=nil || [objc_getAssociatedObject(cb,&n48rt_writes_key) containsObject:b];}
static void n48_rt_gpu_encoder(id cb) { if(n48rt_live)objc_setAssociatedObject(cb,&n48rt_gpu_key,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
static BOOL n48_rt_hidden_selector(Class cls,SEL sel) {
    (void)cls;if(n48_m3_status()==N48M3_ENABLED)return NO;
    const char *s=sel_getName(sel);
    return strstr(s,"AccelerationStructure") || strstr(s,"accelerationStructure") || strstr(s,"IntersectionFunctionTable") || !strncmp(s,"functionHandleWithFunction",26) || !strncmp(s,"supportsRaytracing",18) || !strcmp(s,"supportsPrimitiveMotionBlur");
}
/* Each build/copy produces an immutable handle generation. A command buffer
 * retains the generation it binds, including child generations and user IDs. */
@interface N48RTStorage : N48Buffer {
@public VkAccelerationStructureKHR bottom,top; uint64_t bottomSize,topOffset,topSize,scratch;
    BOOL primitive,canRefit,referencedAsChild; uint32_t tableSpan,geometries; N48Buffer *users; NSArray *children; NSData *shape;
    N48Buffer *motionRecord,*motionDir;   // Metal 262: a motion BLAS's keyframe record; the directory bound at buffer index 30
}
@end
@implementation N48RTStorage
- (void)dealloc { if(N48R.ok){if(top)n48rt_vkDestroyAccelerationStructureKHR(N48R.dev,top,NULL);if(bottom)n48rt_vkDestroyAccelerationStructureKHR(N48R.dev,bottom,NULL);} }
@end
@interface N48AccelerationStructure : _MTLResource {
@public id owner; NSUInteger capacity; NSString *name; N48RTStorage *storage;
}
@end
@implementation N48AccelerationStructure
- (id)device{return owner;}
- (NSUInteger)size{return capacity;}
- (NSUInteger)allocatedSize{return storage?[storage allocatedSize]:0;}
- (NSString *)label{return name;}
- (void)setLabel:(NSString *)s{name=[s copy];}
- (MTLStorageMode)storageMode{return MTLStorageModePrivate;}
- (MTLCPUCacheMode)cpuCacheMode{return MTLCPUCacheModeDefaultCache;}
- (MTLHazardTrackingMode)hazardTrackingMode{return MTLHazardTrackingModeTracked;}
- (MTLResourceOptions)resourceOptions{return MTLResourceStorageModePrivate;}
- (id)heap{return nil;}
- (NSUInteger)heapOffset{return 0;}
- (BOOL)isAliasable{return NO;}
- (void)makeAliasable{[NSException raise:NSInvalidArgumentException format:@"Metal 72: acceleration structure aliasing unsupported"];}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)s{(void)s;return MTLPurgeableStateNonVolatile;}
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0)) {
    if(n48_m4_status()==N48M4_ENABLED)return (MTLResourceID){n48_m99_as_id(self)};
    // Generation addresses are not stable Metal resource IDs. Direct bindings
    // are supported; argument-buffer AS resource IDs are explicitly unavailable.
    return (MTLResourceID){0};
}
@end
@interface N48RTPlan : NSObject {
@public NSMutableData *geometryData,*rangeData,*countData; NSMutableArray *refs;
    BOOL primitive,canRefit; NSData *shape; uint32_t count,tableSpan; uint64_t bottomSize,topOffset,topSize,scratch,total;
    N48Buffer *instances,*users,*motionRecord,*motionDir;
}
@end
@implementation N48RTPlan @end
// Metal 262 BEGIN mb: primitive motion blur by emulation. A motion triangle geometry is built as AABBs (each box = the triangle over all
// keyframes) and its keyframe vertices are copied, de-indexed and transformed, into a record the shader reads (layout: n48xlate
// motion262.rs). The copy is a CPU snapshot at build time, so the keyframe / index buffers must be CPU-visible. Kill /private/tmp/n48m-nomotion262.
static BOOL n48mb_on(void) { static int on=-1; if(on<0)on=access("/private/tmp/n48m-nomotion262",F_OK)!=0; return on; }
static BOOL n48_rt_buffer(id b,id dev,uint64_t offset,uint64_t count,uint64_t stride,uint64_t element);
static BOOL n48_rt_cpu_unsafe(id cb,id b);
// Appends geometry `gi`'s vertices to `rec` and fills its header; returns the AABB buffer (24 bytes per triangle) or nil + *why.
static N48Buffer *n48mb_build(id dev,id cb,MTLAccelerationStructureMotionTriangleGeometryDescriptor *t,NSUInteger K,MTLPrimitiveAccelerationStructureDescriptor *d,
                              NSUInteger prims,NSUInteger stride,NSMutableData *rec,NSUInteger gi,NSString **why) API_AVAILABLE(macos(15.0)) {
#define MB_BAD(msg) do{*why=(msg);return nil;}while(0)
    const unsigned is=!t.indexBuffer?0:t.indexType==MTLIndexTypeUInt16?2:t.indexType==MTLIndexTypeUInt32?4:99;
    if(is==99)MB_BAD(@"Metal 262: invalid index type");
    const uint8_t *ix=NULL;
    if(is) {
        if(t.indexBufferOffset%is || !n48_rt_buffer(t.indexBuffer,dev,t.indexBufferOffset,prims*3,is,is) || !t.indexBuffer.contents || n48_rt_cpu_unsafe(cb,t.indexBuffer))MB_BAD(@"Metal 262: motion index buffer must be CPU-visible, in range and not written by the GPU in this command buffer");
        ix=(const uint8_t *)t.indexBuffer.contents+t.indexBufferOffset;
    }
    float m[12];BOOL xf=NO;
    if(t.transformationMatrixBuffer) {
        if(n48_rt_cpu_unsafe(cb,t.transformationMatrixBuffer) || !n48_rt_buffer(t.transformationMatrixBuffer,dev,t.transformationMatrixBufferOffset,1,48,48) || !t.transformationMatrixBuffer.contents ||
           !n48rt_matrix(m,(const char *)t.transformationMatrixBuffer.contents+t.transformationMatrixBufferOffset,(unsigned)t.transformationMatrixLayout))MB_BAD(@"Metal 262: invalid motion geometry transform");
        xf=YES;
    }
    const uint8_t *base[64];uint64_t vcount[64];
    if(K>64)MB_BAD(@"Metal 262: more than 64 motion keyframes");
    for(NSUInteger k=0;k<K;k++) {
        MTLMotionKeyframeData *kd=t.vertexBuffers[k];id<MTLBuffer> b=kd.buffer;const NSUInteger off=kd.offset;
        if(!b || off%4)MB_BAD(@"Metal 262: motion keyframe without a buffer / unaligned offset");
        const uint64_t vc=n48rt_vertex_count(b.length,off,stride,12);
        if(!vc || vc>UINT32_MAX || !n48_rt_buffer(b,dev,off,is?vc:prims*3,stride,12) || !b.contents || n48_rt_cpu_unsafe(cb,b))MB_BAD(@"Metal 262: motion keyframe vertices must be CPU-visible, in range and not written by the GPU in this command buffer");
        base[k]=(const uint8_t *)b.contents+off;vcount[k]=vc;
    }
    const uint64_t D=rec.length/4,words=(uint64_t)prims*K*9;
    if(D+words>UINT32_MAX || (D+words)*4>N48RT_MAX_BYTES)MB_BAD(@"Metal 262: motion keyframe data exceeds the 512 MiB budget");
    [rec increaseLengthBy:(NSUInteger)words*4];
    N48Buffer *boxes=[[N48Buffer alloc]initWithDevice:dev length:MAX((NSUInteger)24,prims*24) options:0 error:NULL];
    if(!boxes || ![boxes contents] || !rec.mutableBytes)MB_BAD(@"Metal 262: motion allocation failed");
    float *out=(float *)rec.mutableBytes+D,*bb=[boxes contents];
    for(NSUInteger p=0;p<prims;p++) {
        uint32_t vi[3];
        for(int c=0;c<3;c++) { if(is==2){uint16_t w;memcpy(&w,ix+(p*3+c)*2,2);vi[c]=w;}else if(is==4)memcpy(&vi[c],ix+(p*3+c)*4,4);else vi[c]=(uint32_t)(p*3+c); }
        float lo[3]={INFINITY,INFINITY,INFINITY},hi[3]={-INFINITY,-INFINITY,-INFINITY};
        for(NSUInteger k=0;k<K;k++) {
            float *o=out+(p*K+k)*9;
            for(int c=0;c<3;c++) {
                if(vi[c]>=vcount[k])MB_BAD(@"Metal 262: motion index outside the keyframe's vertices");
                float v[3];memcpy(v,base[k]+(uint64_t)vi[c]*stride,12);
                if(xf){const float x=v[0],y=v[1],z=v[2];v[0]=m[0]*x+m[1]*y+m[2]*z+m[3];v[1]=m[4]*x+m[5]*y+m[6]*z+m[7];v[2]=m[8]*x+m[9]*y+m[10]*z+m[11];}
                for(int a=0;a<3;a++){o[c*3+a]=v[a];if(v[a]<lo[a])lo[a]=v[a];if(v[a]>hi[a])hi[a]=v[a];}
            }
        }
        // a little slack: an axis-aligned triangle has a box of no thickness
        for(int a=0;a<3;a++){const float e=(fabsf(lo[a])+fabsf(hi[a])+(hi[a]-lo[a]))*1e-6f+1e-30f;bb[p*6+a]=lo[a]-e;bb[p*6+3+a]=hi[a]+e;}
    }
    uint32_t *h=(uint32_t *)rec.mutableBytes+2+6*gi;const float st=d.motionStartTime,en=d.motionEndTime;
    h[0]=(uint32_t)K;memcpy(&h[1],&st,4);memcpy(&h[2],&en,4);
    h[3]=(d.motionStartBorderMode==MTLMotionBorderModeVanish?1u:0u)|(d.motionEndBorderMode==MTLMotionBorderModeVanish?2u:0u);h[4]=(uint32_t)D;h[5]=(uint32_t)prims;
    return boxes;
#undef MB_BAD
}
// The directory the shader reads at buffer index 30: 8-byte slots, [0] = instance count, [1 + i] = address of instance i's record or 0.
static N48Buffer *n48mb_dir(id dev,NSUInteger count,uint64_t (^record)(NSUInteger i)) {
    N48Buffer *b=[[N48Buffer alloc]initWithDevice:dev length:(count+1)*8 options:0 error:NULL];if(!b || ![b contents])return nil;
    uint64_t *w=[b contents];w[0]=count;for(NSUInteger i=0;i<count;i++)w[1+i]=record(i);
    return b;
}
// Metal 262 END mb
static BOOL n48_rt_buffer(id b,id dev,uint64_t offset,uint64_t count,uint64_t stride,uint64_t element) {
    return [b isKindOfClass:[N48Buffer class]] && [b device]==dev && ![b heap] && [b n48M3Address] && n48rt_span(offset,count,stride,element,[b length]);
}
static uint64_t n48_rt_address(N48RTStorage *s,BOOL bottom) {
    VkAccelerationStructureDeviceAddressInfoKHR a={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR,.accelerationStructure=bottom?s->bottom:s->top};
    return n48rt_vkGetAccelerationStructureDeviceAddressKHR(N48R.dev,&a);
}
static void n48_rt_sizes(VkAccelerationStructureTypeKHR type,uint32_t count,VkAccelerationStructureGeometryKHR *g,uint32_t *counts,VkAccelerationStructureBuildSizesInfoKHR *s) {
    VkAccelerationStructureBuildGeometryInfoKHR b={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,.type=type,.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,.geometryCount=count,.pGeometries=g};
    *s=(VkAccelerationStructureBuildSizesInfoKHR){.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    n48rt_vkGetAccelerationStructureBuildSizesKHR(N48R.dev,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&b,counts,s);
}
static N48RTPlan *n48_rt_plan(id dev,MTLAccelerationStructureDescriptor *descriptor,BOOL encode,id cb,NSString **reason) {
    // M81: only descriptor entry points, never a draw/lookup/descriptor-write hook.
    if(@available(macOS 26.0,*))if([descriptor isKindOfClass:[MTL4AccelerationStructureDescriptor class]]) {
        descriptor=n48_m81_acceleration_descriptor(descriptor,dev,reason);if(!descriptor)return nil;
    }
    if(@available(macOS 26.0,*))if([descriptor isKindOfClass:[N48M99Instances class]])return n48_m99_instance_plan(dev,descriptor,encode,cb,reason);
#define RT_BAD(msg) do{if(reason)*reason=(msg);return nil;}while(0)
    if (@available(macOS 15.0,*)) {
    _Static_assert(MTLMatrixLayoutColumnMajor==0 && MTLMatrixLayoutRowMajor==1,"Metal matrix layout");
    if(!n48rt_enabled || ![descriptor isKindOfClass:[MTLAccelerationStructureDescriptor class]])RT_BAD(@"Metal 72: native ray queries unavailable / invalid descriptor");
    if(descriptor.usage & ~(MTLAccelerationStructureUsageRefit|MTLAccelerationStructureUsagePreferFastBuild|MTLAccelerationStructureUsageExtendedLimits))RT_BAD(@"Metal 72: unsupported build usage");
    N48RTPlan *p=[N48RTPlan new];p->refs=[NSMutableArray array];p->canRefit=(descriptor.usage&MTLAccelerationStructureUsageRefit)!=0;
    p->primitive=[descriptor isKindOfClass:[MTLPrimitiveAccelerationStructureDescriptor class]];
    if(!p->primitive && ![descriptor isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]])RT_BAD(@"Metal 72: indirect / motion descriptor unsupported");
    NSUInteger n=p->primitive?[(MTLPrimitiveAccelerationStructureDescriptor *)descriptor geometryDescriptors].count:1;
    if(!n || n>N48RT_MAX_GEOMETRIES || n>n48rt_limits.maxGeometryCount)RT_BAD(@"Metal 72: geometry count outside limits");
    p->count=(uint32_t)n;p->geometryData=[NSMutableData dataWithLength:n*sizeof(VkAccelerationStructureGeometryKHR)];
    p->rangeData=[NSMutableData dataWithLength:n*sizeof(VkAccelerationStructureBuildRangeInfoKHR)];p->countData=[NSMutableData dataWithLength:n*4];
    VkAccelerationStructureGeometryKHR *g=p->geometryData.mutableBytes;VkAccelerationStructureBuildRangeInfoKHR *ranges=p->rangeData.mutableBytes;uint32_t *counts=p->countData.mutableBytes;
    uint64_t totalPrimitives=0;
    VkFormatProperties fp={0};if(vkGetPhysicalDeviceFormatProperties)vkGetPhysicalDeviceFormatProperties(N48R.pd,VK_FORMAT_R32G32B32_SFLOAT,&fp);
    if(p->primitive) {
        MTLPrimitiveAccelerationStructureDescriptor *d=(id)descriptor;
        const NSUInteger K=d.motionKeyframeCount>1?d.motionKeyframeCount:0;   // Metal 262
        if(K && !n48mb_on())RT_BAD(@"Metal 72: motion geometry unsupported (/private/tmp/n48m-nomotion262)");
        NSMutableData *mrec=K&&encode?[NSMutableData dataWithLength:(2+6*n)*4]:nil;
        p->tableSpan=(uint32_t)n;
        for(NSUInteger i=0;i<n;i++) {
            MTLAccelerationStructureGeometryDescriptor *a=d.geometryDescriptors[i];
            if(a.primitiveDataBuffer || a.primitiveDataElementSize || a.primitiveDataStride)RT_BAD(@"Metal 72: per-primitive data unsupported by translator");
            if(a.intersectionFunctionTableOffset!=i)RT_BAD(@"Metal 72: geometry table offsets must equal geometry indices");
            g[i]=(VkAccelerationStructureGeometryKHR){.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,.flags=(a.opaque?VK_GEOMETRY_OPAQUE_BIT_KHR:0)|(!a.allowDuplicateIntersectionFunctionInvocation?VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR:0)};
            NSUInteger primitives=0;
            if(K && [a isKindOfClass:[MTLAccelerationStructureMotionTriangleGeometryDescriptor class]]) {   // Metal 262: boxes + keyframe record
                MTLAccelerationStructureMotionTriangleGeometryDescriptor *t=(id)a;primitives=t.triangleCount;const NSUInteger stride=t.vertexStride?:12;
                if(primitives>N48RT_MAX_PRIMITIVES || t.vertexFormat!=MTLAttributeFormatFloat3 || stride%4 || t.vertexBuffers.count!=K)RT_BAD(@"Metal 262: motion triangles require float3, aligned stride, bounded count and one vertex buffer per keyframe");
                g[i].geometryType=VK_GEOMETRY_TYPE_AABBS_KHR;g[i].geometry.aabbs=(VkAccelerationStructureGeometryAabbsDataKHR){.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR,.stride=24};
                if(encode) {
                    NSString *why=nil;N48Buffer *boxes=n48mb_build(dev,cb,t,K,d,primitives,stride,mrec,i,&why);if(!boxes)RT_BAD(why);
                    g[i].geometry.aabbs.data.deviceAddress=[boxes n48M3Address];[p->refs addObject:boxes];
                }
            } else if(K && [a isKindOfClass:[MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor class]]) { RT_BAD(@"Metal 262: motion bounding boxes are not carried");
            } else if([a isKindOfClass:[MTLAccelerationStructureTriangleGeometryDescriptor class]]) {
                MTLAccelerationStructureTriangleGeometryDescriptor *t=(id)a;primitives=t.triangleCount; NSUInteger stride=t.vertexStride?:12;
                if(!(fp.bufferFeatures&VK_FORMAT_FEATURE_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR) || primitives>N48RT_MAX_PRIMITIVES || t.vertexFormat!=MTLAttributeFormatFloat3 || stride%4 || t.vertexBufferOffset%4)RT_BAD(@"Metal 72: triangles require float3, aligned stride/offset and bounded count");
                uint64_t vc=n48rt_vertex_count(t.vertexBuffer.length,t.vertexBufferOffset,stride,12);
                if(!vc || vc>UINT32_MAX || !n48_rt_buffer(t.vertexBuffer,dev,t.vertexBufferOffset,t.indexBuffer?vc:primitives*3,stride,12))RT_BAD(@"Metal 72: invalid vertex range/device/address");
                VkAccelerationStructureGeometryTrianglesDataKHR tri={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR,.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT,.vertexData.deviceAddress=[(N48Buffer *)t.vertexBuffer n48M3Address]+t.vertexBufferOffset,.vertexStride=stride,.maxVertex=(uint32_t)(vc-1),.indexType=VK_INDEX_TYPE_NONE_KHR};
                [p->refs addObject:t.vertexBuffer];
                if(t.indexBuffer) {
                    unsigned is=t.indexType==MTLIndexTypeUInt16?2:t.indexType==MTLIndexTypeUInt32?4:0;
                    if(!is || t.indexBufferOffset%is || !n48_rt_buffer(t.indexBuffer,dev,t.indexBufferOffset,primitives*3,is,is))RT_BAD(@"Metal 72: invalid index type/range");
                    tri.indexType=is==2?VK_INDEX_TYPE_UINT16:VK_INDEX_TYPE_UINT32;tri.indexData.deviceAddress=[(N48Buffer *)t.indexBuffer n48M3Address]+t.indexBufferOffset;[p->refs addObject:t.indexBuffer];
                }
                if(t.transformationMatrixBuffer) {
                    tri.transformData.deviceAddress=16; // non-null transform presence also matters for the size query
                    /* Matrix conversion is a CPU snapshot, like instance descriptors. */
                    if((encode && n48_rt_cpu_unsafe(cb,t.transformationMatrixBuffer)) || !n48_rt_buffer(t.transformationMatrixBuffer,dev,t.transformationMatrixBufferOffset,1,48,48) || !t.transformationMatrixBuffer.contents)RT_BAD(@"Metal 72: geometry transform requires CPU-visible input before any GPU encoder");
                    if(encode) {float m[12];if(!n48rt_matrix(m,(char *)t.transformationMatrixBuffer.contents+t.transformationMatrixBufferOffset,(unsigned)t.transformationMatrixLayout))RT_BAD(@"Metal 72: invalid geometry transform");
                        N48Buffer *b=[[N48Buffer alloc]initWithDevice:dev length:48 options:0 error:NULL];if(!b)RT_BAD(@"Metal 72: transform allocation failed");memcpy([b contents],m,48);tri.transformData.deviceAddress=[b n48M3Address];[p->refs addObject:b];}
                }
                g[i].geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;g[i].geometry.triangles=tri;
            } else if([a isKindOfClass:[MTLAccelerationStructureBoundingBoxGeometryDescriptor class]]) {
                MTLAccelerationStructureBoundingBoxGeometryDescriptor *b=(id)a;primitives=b.boundingBoxCount;
                if(primitives>N48RT_MAX_PRIMITIVES || b.boundingBoxStride%8 || b.boundingBoxBufferOffset%8 || !n48_rt_buffer(b.boundingBoxBuffer,dev,b.boundingBoxBufferOffset,primitives,b.boundingBoxStride,24))RT_BAD(@"Metal 72: invalid AABB range/stride");
                g[i].geometryType=VK_GEOMETRY_TYPE_AABBS_KHR;g[i].geometry.aabbs=(VkAccelerationStructureGeometryAabbsDataKHR){.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR,.data.deviceAddress=[(N48Buffer *)b.boundingBoxBuffer n48M3Address]+b.boundingBoxBufferOffset,.stride=b.boundingBoxStride};[p->refs addObject:b.boundingBoxBuffer];
            } else RT_BAD(@"Metal 72: curves/motion geometry unsupported");
            totalPrimitives+=primitives;if(totalPrimitives>N48RT_MAX_PRIMITIVES || totalPrimitives>n48rt_limits.maxPrimitiveCount)RT_BAD(@"Metal 72: primitive count outside limits");
            counts[i]=(uint32_t)primitives;ranges[i].primitiveCount=counts[i];
        }
        if(mrec) {   // Metal 262: the record becomes a GPU buffer the directory points at
            ((uint32_t *)mrec.mutableBytes)[0]=(uint32_t)n;
            p->motionRecord=[[N48Buffer alloc]initWithDevice:dev length:mrec.length options:0 error:NULL];
            if(!p->motionRecord || ![p->motionRecord contents] || ![p->motionRecord n48M3Address])RT_BAD(@"Metal 262: motion record allocation failed");
            memcpy([p->motionRecord contents],mrec.bytes,mrec.length);
            static _Atomic uint64_t nm;const uint64_t c=atomic_fetch_add(&nm,1)+1;
            if(c<=4 || (c&(c-1))==0)N48LOG("Metal 262: motion BLAS #%llu: %lu geometries, %lu keyframes, record %lu bytes",(unsigned long long)c,(unsigned long)n,(unsigned long)K,(unsigned long)mrec.length);
        }
        VkAccelerationStructureBuildSizesInfoKHR s;n48_rt_sizes(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,(uint32_t)n,g,counts,&s);p->bottomSize=s.accelerationStructureSize;p->scratch=s.buildScratchSize;
        if(!n48rt_align(p->bottomSize,256,&p->topOffset))RT_BAD(@"Metal 72: size overflow");
    } else {
        MTLInstanceAccelerationStructureDescriptor *d=(id)descriptor;NSUInteger count=d.instanceCount;
        if(count>N48RT_MAX_INSTANCES || count>n48rt_limits.maxInstanceCount || d.instanceDescriptorType>MTLAccelerationStructureInstanceDescriptorTypeUserID || d.motionTransformCount || d.motionTransformBuffer)RT_BAD(@"Metal 72: unsupported instance type/count/motion");
        NSUInteger elem=d.instanceDescriptorType==MTLAccelerationStructureInstanceDescriptorTypeUserID?68:64;
        if(d.instanceDescriptorBufferOffset%64 || d.instanceDescriptorStride%4 || !n48_rt_buffer(d.instanceDescriptorBuffer,dev,d.instanceDescriptorBufferOffset,count,d.instanceDescriptorStride,elem) || !d.instanceDescriptorBuffer.contents)RT_BAD(@"Metal 72: instance records require valid shared/managed CPU contents");
        if(encode && n48_rt_cpu_unsafe(cb,d.instanceDescriptorBuffer))RT_BAD(@"Metal 72: CPU instance snapshot after a GPU encoder refused; wait for GPU producer completion in a prior command buffer");
        if(encode) {
            p->instances=[[N48Buffer alloc]initWithDevice:dev length:MAX(64,count*64) options:0 error:NULL];p->users=[[N48Buffer alloc]initWithDevice:dev length:MAX(4,count*4) options:0 error:NULL];
            if(!p->instances || !p->users)RT_BAD(@"Metal 72: instance allocation failed");
            for(NSUInteger i=0;i<count;i++) {
                const uint8_t *src=(const uint8_t *)d.instanceDescriptorBuffer.contents+d.instanceDescriptorBufferOffset+i*d.instanceDescriptorStride;
                uint32_t fields[5]={0};memcpy(fields,src+48,elem-48);uint32_t ix=fields[3],uid=elem==68?fields[4]:(uint32_t)i;
                if(ix>=d.instancedAccelerationStructures.count)RT_BAD(@"Metal 72: instance child index outside array");
                N48AccelerationStructure *child=(id)d.instancedAccelerationStructures[ix];
                if(![child isKindOfClass:[N48AccelerationStructure class]] || child->owner!=dev || !child->storage || !child->storage->primitive)RT_BAD(@"Metal 72: instance child must be a built local primitive AS");
                N48RTStorage *v=child->storage;uint64_t end=(uint64_t)fields[2]+v->tableSpan;
                if(end>N48RT_MAX_TABLE || !n48rt_pack((n48rt_instance *)[p->instances contents]+i,src,(unsigned)d.instanceTransformationMatrixLayout,fields[0],fields[1],fields[2],uid,n48_rt_address(v,YES)))RT_BAD(@"Metal 72: invalid instance transform/flags/mask/table offset");
                ((uint32_t *)[p->users contents])[i]=uid;p->tableSpan=MAX(p->tableSpan,(uint32_t)end);[p->refs addObject:v];
            }
            // Metal 262: instances of motion structures -> the directory of their records (p->refs[i] is instance i's child)
            BOOL anyMotion=NO;for(N48RTStorage *v in p->refs)anyMotion|=v->motionRecord!=nil;
            if(anyMotion) {
                NSArray *kids=[p->refs copy];
                p->motionDir=n48mb_dir(dev,count,^uint64_t(NSUInteger i){N48RTStorage *v=kids[i];return v->motionRecord?[v->motionRecord n48M3Address]:0;});
                if(!p->motionDir)RT_BAD(@"Metal 262: motion directory allocation failed");
            }
        }
        counts[0]=(uint32_t)count;ranges[0].primitiveCount=(uint32_t)count;
        g[0]=(VkAccelerationStructureGeometryKHR){.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR,.geometry.instances={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,.data.deviceAddress=encode?[p->instances n48M3Address]:0}};
    }
    NSMutableData *shape=[p->countData mutableCopy];for(NSUInteger i=0;i<n;i++){uint32_t kind=g[i].geometryType;[shape appendBytes:&kind length:4];}p->shape=shape;
    uint32_t one=p->primitive?1:counts[0];VkAccelerationStructureGeometryKHR identity={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR,.geometry.instances={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR}};
    VkAccelerationStructureBuildSizesInfoKHR top;n48_rt_sizes(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,1,p->primitive?&identity:g,&one,&top);
    p->topSize=top.accelerationStructureSize;p->scratch=MAX(p->scratch,top.buildScratchSize);
    if(!p->topSize || p->topOffset>N48RT_MAX_BYTES || p->topSize>N48RT_MAX_BYTES-p->topOffset || p->scratch>N48RT_MAX_BYTES)RT_BAD(@"Metal 72: build size exceeds 512 MiB budget");
    p->total=p->topOffset+p->topSize;
    /* Include worst-case scratch alignment padding in the Metal size. */
    uint64_t aligned;if(!n48rt_align(p->scratch,n48rt_limits.minAccelerationStructureScratchOffsetAlignment,&aligned) || aligned>N48RT_MAX_BYTES-n48rt_limits.minAccelerationStructureScratchOffsetAlignment)RT_BAD(@"Metal 72: scratch overflow");
    p->scratch=aligned+n48rt_limits.minAccelerationStructureScratchOffsetAlignment;return p;
    } RT_BAD(@"Metal 72: requires macOS 15 descriptor API");
#undef RT_BAD
}
static void n48_rt_barrier(id cb) {
    VkMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT,.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier([cb vk],VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&b,0,NULL,0,NULL);
}
static N48RTStorage *n48_rt_storage(id dev,NSUInteger capacity,N48RTPlan *p) {
    if(capacity<p->total || capacity>N48RT_MAX_BYTES)return nil;
    N48RTStorage *v=[[N48RTStorage alloc]initWithDevice:dev length:capacity options:MTLResourceStorageModePrivate error:NULL];if(!v)return nil;
    v->primitive=p->primitive;v->bottomSize=p->bottomSize;v->topOffset=p->topOffset;v->topSize=p->topSize;v->scratch=p->scratch;v->tableSpan=p->tableSpan;v->geometries=p->count;v->canRefit=p->canRefit;v->shape=p->shape;
    VkAccelerationStructureCreateInfoKHR c={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR,.buffer=[v vkBuffer],.offset=p->topOffset,.size=p->topSize,.type=VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR};
    if(n48rt_vkCreateAccelerationStructureKHR(N48R.dev,&c,NULL,&v->top)!=VK_SUCCESS)return nil;
    if(p->primitive){c.offset=0;c.size=p->bottomSize;c.type=VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;if(n48rt_vkCreateAccelerationStructureKHR(N48R.dev,&c,NULL,&v->bottom)!=VK_SUCCESS)return nil;}
    return v;
}
@interface N48AccelerationEncoder : _MTLCommandEncoder {
    N48CommandBuffer *_cb; BOOL _ended; NSString *_lbl;
}
@end
@implementation N48AccelerationEncoder
- (instancetype)initWithCommandBuffer:(id)cb {self=[super initWithCommandBuffer:cb];if(self)_cb=cb;return self;}
- (NSString *)label{return _lbl;}
- (void)setLabel:(NSString *)s{_lbl=[s copy];}
- (void)pushDebugGroup:(NSString *)s{(void)s;}
- (void)popDebugGroup{}
- (void)insertDebugSignpost:(NSString *)s{(void)s;}
- (void)endEncoding{if(_ended){[_cb n48Fail:@"Metal 72: encoder already ended"];return;}_ended=YES;[super endEncoding];}
- (BOOL)check:(id)a {
    if(_ended || [_cb n48Error] || !n48rt_enabled || ![a isKindOfClass:[N48AccelerationStructure class]] || [a device]!=[_cb device]){[_cb n48Fail:@"Metal 72: ended encoder / unavailable feature / foreign acceleration structure"];return NO;}return YES;
}
- (void)buildAccelerationStructure:(id)a descriptor:(MTLAccelerationStructureDescriptor *)d scratchBuffer:(id)s scratchBufferOffset:(NSUInteger)o {
    if(![self check:a])return;
    NSString *why=nil;N48RTPlan *p=n48_rt_plan([_cb device],d,YES,_cb,&why);if(!p){[_cb n48Fail:why];return;}
    uint64_t start=[s isKindOfClass:[N48Buffer class]]?[(N48Buffer *)s n48M3Address]:0,aligned=0;
    if([p->refs containsObject:s] || !start || !n48_rt_buffer(s,[_cb device],o,1,p->scratch,p->scratch) || o>UINT64_MAX-start || !n48rt_align(start+o,n48rt_limits.minAccelerationStructureScratchOffsetAlignment,&aligned)) {[_cb n48Fail:@"Metal 72: invalid scratch buffer/range/address"];return;}
    N48AccelerationStructure *as=a;
    if(as->storage && as->storage->primitive && as->storage->referencedAsChild){[_cb n48Fail:@"Metal 72: replacing an instanced BLAS generation requires a fresh AS object and rebuilt TLAS"];return;}
    N48RTStorage *v=n48_rt_storage([_cb device],as->capacity,p);if(!v){[_cb n48Fail:@"Metal 72: AS capacity too small or Vulkan allocation failed"];return;}
    VkAccelerationStructureGeometryKHR *g=p->geometryData.mutableBytes;VkAccelerationStructureBuildRangeInfoKHR *r=p->rangeData.mutableBytes;
    const VkAccelerationStructureBuildRangeInfoKHR *ranges=r;
    VkAccelerationStructureBuildGeometryInfoKHR b={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,.type=p->primitive?VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR:VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,.mode=VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,.dstAccelerationStructure=p->primitive?v->bottom:v->top,.geometryCount=p->count,.pGeometries=g,.scratchData.deviceAddress=aligned};
    if(p->primitive) {
        p->instances=[[N48Buffer alloc]initWithDevice:[_cb device] length:64 options:0 error:NULL];p->users=[[N48Buffer alloc]initWithDevice:[_cb device] length:4 options:0 error:NULL];
        const float identity[12]={1,0,0,0,1,0,0,0,1,0,0,0};
        if(!p->instances || !p->users || !n48rt_pack([p->instances contents],identity,0,0,255,0,0,n48_rt_address(v,YES))){[_cb n48Fail:@"Metal 72: identity instance allocation failed"];return;}
    }
    if(p->primitive)memset([p->users contents],0,4);
    n48_rt_barrier(_cb);n48rt_vkCmdBuildAccelerationStructuresKHR([_cb vk],1,&b,&ranges);
    if(p->primitive) {
        VkAccelerationStructureGeometryKHR t={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR,.geometry.instances={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,.data.deviceAddress=[p->instances n48M3Address]}};
        VkAccelerationStructureBuildRangeInfoKHR tr={.primitiveCount=1};ranges=&tr;b.type=VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;b.dstAccelerationStructure=v->top;b.geometryCount=1;b.pGeometries=&t;
        n48_rt_barrier(_cb);n48rt_vkCmdBuildAccelerationStructuresKHR([_cb vk],1,&b,&ranges);
    }
    n48_rt_barrier(_cb);v->users=p->users;v->children=[p->refs copy];
    if(p->primitive && p->motionRecord) {   // Metal 262: a directly bound motion structure is instance 0 of its identity TLAS
        N48Buffer *rec=p->motionRecord;v->motionRecord=rec;v->motionDir=n48mb_dir([_cb device],1,^uint64_t(NSUInteger i){(void)i;return [rec n48M3Address];});
        if(!v->motionDir){[_cb n48Fail:@"Metal 262: motion directory allocation failed"];return;}
    } else if(!p->primitive)v->motionDir=p->motionDir;
    if(!p->primitive)for(N48RTStorage *child in p->refs)child->referencedAsChild=YES;
    n48_rt_write(_cb,s);[_cb n48Retain:s];[_cb n48Retain:p];[_cb n48Retain:v];[_cb n48Retain:as];as->storage=v;
    if(n48_m4_status()==N48M4_ENABLED)n48_m99_as_publish(as,_cb);
}
- (void)refitAccelerationStructure:(id)a descriptor:(MTLAccelerationStructureDescriptor *)d destination:(id)dst scratchBuffer:(id)s scratchBufferOffset:(NSUInteger)o {
    if(![self check:a] || !((N48AccelerationStructure *)a)->storage){[_cb n48Fail:@"Metal 72: refit requires a built source"];return;}
    N48RTStorage *source=((N48AccelerationStructure *)a)->storage;NSString *why=nil;N48RTPlan *plan=n48_rt_plan([_cb device],d,NO,nil,&why);
    if(!source->canRefit || !plan || plan->primitive!=source->primitive || ![plan->shape isEqual:source->shape]){[_cb n48Fail:why?:@"Metal 72: refit requires original usage and unchanged geometry types/counts"];return;}
    [self buildAccelerationStructure:dst?:a descriptor:d scratchBuffer:s scratchBufferOffset:o];
}
- (void)refitAccelerationStructure:(id)a descriptor:(MTLAccelerationStructureDescriptor *)d destination:(id)dst scratchBuffer:(id)s scratchBufferOffset:(NSUInteger)o options:(MTLAccelerationStructureRefitOptions)options API_AVAILABLE(macos(13.0)) {
    if(options & ~MTLAccelerationStructureRefitOptionVertexData){[_cb n48Fail:@"Metal 72: per-primitive refit unsupported"];return;}
    [self refitAccelerationStructure:a descriptor:d destination:dst scratchBuffer:s scratchBufferOffset:o];
}
- (void)copyAccelerationStructure:(id)a toAccelerationStructure:(id)dst {
    if(![self check:a] || ![self check:dst])return;N48RTStorage *src=((N48AccelerationStructure *)a)->storage;
    if(!src || a==dst){[_cb n48Fail:@"Metal 72: copy needs distinct built source/destination"];return;}
    N48RTStorage *previous=((N48AccelerationStructure *)dst)->storage;
    if(previous && previous->primitive && previous->referencedAsChild){[_cb n48Fail:@"Metal 72: copy cannot replace an instanced BLAS generation"];return;}
    N48RTPlan *p=[N48RTPlan new];p->primitive=src->primitive;p->bottomSize=src->bottomSize;p->topOffset=src->topOffset;p->topSize=src->topSize;p->total=src->topOffset+src->topSize;p->scratch=src->scratch;p->tableSpan=src->tableSpan;p->count=src->geometries;p->shape=src->shape;p->canRefit=src->canRefit;
    N48RTStorage *v=n48_rt_storage([_cb device],((N48AccelerationStructure *)dst)->capacity,p);if(!v){[_cb n48Fail:@"Metal 72: copy capacity/allocation failed"];return;}
    n48_rt_barrier(_cb);
    VkCopyAccelerationStructureInfoKHR c={.sType=VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR,.src=src->top,.dst=v->top,.mode=VK_COPY_ACCELERATION_STRUCTURE_MODE_CLONE_KHR};n48rt_vkCmdCopyAccelerationStructureKHR([_cb vk],&c);
    if(src->primitive){c.src=src->bottom;c.dst=v->bottom;n48rt_vkCmdCopyAccelerationStructureKHR([_cb vk],&c);}
    /* Cloned TLAS keeps its original child addresses, including identity BLAS. */
    v->children=@[src];v->users=src->users;v->motionRecord=src->motionRecord;v->motionDir=src->motionDir;n48_rt_barrier(_cb);[_cb n48Retain:src];[_cb n48Retain:v];((N48AccelerationStructure *)dst)->storage=v;
    if(n48_m4_status()==N48M4_ENABLED)n48_m99_as_publish(dst,_cb);
}
- (void)copyAndCompactAccelerationStructure:(id)a toAccelerationStructure:(id)b{[self copyAccelerationStructure:a toAccelerationStructure:b];}
- (void)writeCompactedAccelerationStructureSize:(id)a toBuffer:(id)b offset:(NSUInteger)o {
    if(![self check:a])return;N48RTStorage *v=((N48AccelerationStructure *)a)->storage;
    if(!v || o%8 || !n48_rt_buffer(b,[_cb device],o,1,8,8)){[_cb n48Fail:@"Metal 72: invalid compacted size output"];return;}
    uint64_t size=v->topOffset+v->topSize;n48_rt_barrier(_cb);n48rt_vkCmdUpdateBuffer([_cb vk],[b vkBuffer],o,8,&size);n48_rt_write(_cb,b);[_cb n48Retain:b];n48_rt_barrier(_cb);
}
- (void)writeCompactedAccelerationStructureSize:(id)a toBuffer:(id)b offset:(NSUInteger)o sizeDataType:(MTLDataType)t {
    if(t==MTLDataTypeULong){[self writeCompactedAccelerationStructureSize:a toBuffer:b offset:o];return;}
    if(![self check:a])return;N48RTStorage *v=((N48AccelerationStructure *)a)->storage;
    if(t!=MTLDataTypeUInt || !v || o%4 || !n48_rt_buffer(b,[_cb device],o,1,4,4)){[_cb n48Fail:@"Metal 72: invalid compacted size output type/range"];return;}
    uint32_t size=(uint32_t)(v->topOffset+v->topSize);n48_rt_barrier(_cb);n48rt_vkCmdUpdateBuffer([_cb vk],[b vkBuffer],o,4,&size);n48_rt_write(_cb,b);[_cb n48Retain:b];n48_rt_barrier(_cb);
}
- (void)useResource:(id)r usage:(MTLResourceUsage)u {if(!n48_rt_use(_cb,r,u))[_cb n48Fail:@"Metal 72: acceleration encoder useResource requires a local AS"];}
@end
@implementation Navi48Device (Metal72)
- (BOOL)supportsRaytracing {if(@available(macOS 15.0,*)){return n48_m3_status()==N48M3_ENABLED && n48x_active() && n48_radv_open(NULL) && n48rt_enabled && n48_rt_bridge_ready();}return NO;}
- (BOOL)supportsRaytracingFromRender {return [self supportsRaytracing];}
- (BOOL)supportsPrimitiveMotionBlur {return [self supportsRaytracing] && n48mb_on();}   // Metal 262
- (MTLAccelerationStructureSizes)accelerationStructureSizesWithDescriptor:(MTLAccelerationStructureDescriptor *)d {
    if(n48_m3_status()!=N48M3_ENABLED || !n48_radv_open(NULL))return (MTLAccelerationStructureSizes){0};
    if(n48rt_enabled)n48_rt_activate();
    NSString *why=nil;N48RTPlan *p=n48_rt_plan(self,d,NO,nil,&why);if(!p){N48LOG("%s",why.UTF8String);return (MTLAccelerationStructureSizes){0};}
    return (MTLAccelerationStructureSizes){p->total,p->scratch,p->scratch};
}
- (id)newAccelerationStructureWithSize:(NSUInteger)size {
    if(n48_m3_status()!=N48M3_ENABLED || !size || size>N48RT_MAX_BYTES || !n48_radv_open(NULL) || !n48rt_enabled)return nil;
    n48_rt_activate();N48AccelerationStructure *a=[N48AccelerationStructure new];a->owner=self;a->capacity=size;return a;
}
- (id)newAccelerationStructureWithDescriptor:(MTLAccelerationStructureDescriptor *)d {return [self newAccelerationStructureWithSize:[self accelerationStructureSizesWithDescriptor:d].accelerationStructureSize];}
@end
@implementation N48CommandBuffer (Metal72)
- (id)accelerationStructureCommandEncoder {
    if(n48_m3_status()!=N48M3_ENABLED || !n48rt_enabled)return nil;
    n48_rt_activate();return [[N48AccelerationEncoder alloc]initWithCommandBuffer:self];
}
- (id)accelerationStructureCommandEncoderWithDescriptor:(MTLAccelerationStructurePassDescriptor *)d API_AVAILABLE(macos(13.0)) {
    for(NSUInteger i=0;i<4;i++)if(d.sampleBufferAttachments[i].sampleBuffer){[self n48Fail:@"Metal 72: acceleration counter sampling unsupported"];return nil;}
    return [self accelerationStructureCommandEncoder];
}
@end
@implementation N48ComputeEncoder (Metal72)
- (void)setAccelerationStructure:(id)a atBufferIndex:(NSUInteger)i {
    if(n48_m3_status()!=N48M3_ENABLED)return;
    if(_ended || !n48rt_enabled || i>=31 || (a && (![a isKindOfClass:[N48AccelerationStructure class]] || [a device]!=[_cb device] || !((N48AccelerationStructure *)a)->storage))){[_cb n48Fail:@"Metal 72: invalid acceleration structure binding"];return;}
    N48RTStorage *v=a?((N48AccelerationStructure *)a)->storage:nil;[self setBuffer:v offset:0 atIndex:i];[_cb n48Retain:a];
}
@end
@implementation N48RenderEncoder (Metal72)
- (void)n48RTSetAS:(id)a index:(NSUInteger)i fragment:(BOOL)fragment {
    if(n48_m3_status()!=N48M3_ENABLED)return;
    if(_ended || !n48rt_enabled || i>=31 || (a && (![a isKindOfClass:[N48AccelerationStructure class]] || [a device]!=[_cb device] || !((N48AccelerationStructure *)a)->storage))){[_cb n48Fail:@"Metal 72: invalid render AS binding"];return;}
    [self n48SetBuffer:a?((N48AccelerationStructure *)a)->storage:nil offset:0 index:i frag:fragment];[_cb n48Retain:a];
}
- (void)setVertexAccelerationStructure:(id)a atBufferIndex:(NSUInteger)i {[self n48RTSetAS:a index:i fragment:NO];}
- (void)setFragmentAccelerationStructure:(id)a atBufferIndex:(NSUInteger)i {[self n48RTSetAS:a index:i fragment:YES];}
@end
/* Pipeline-local candidate IDs. No storage or symbols from the VFT task. */
@interface N48RTHandle : NSObject {
@public NSDictionary *contract; NSString *functionName; uint64_t identifier; id owner;
}
@end
@implementation N48RTHandle
- (NSString *)name{return functionName;}
- (id)device{return owner;}
- (MTLFunctionType)functionType{return MTLFunctionTypeIntersection;}
@end
@class N48IntersectionTable;
@interface N48RTTableBuffer : N48Buffer { @public __weak N48IntersectionTable *table; } @end
@implementation N48RTTableBuffer @end
@interface N48IntersectionTable : _MTLResource {
@public id owner; NSDictionary *contract; NSUInteger count; NSMutableData *words;
    NSMutableDictionary *buffers; N48RTTableBuffer *binding; NSString *name;
}
@end
@implementation N48IntersectionTable
- (NSUInteger)allocatedSize{return [binding allocatedSize];}
- (MTLStorageMode)storageMode{return MTLStorageModeShared;}
- (MTLCPUCacheMode)cpuCacheMode{return MTLCPUCacheModeDefaultCache;}
- (MTLHazardTrackingMode)hazardTrackingMode{return MTLHazardTrackingModeTracked;}
- (MTLResourceOptions)resourceOptions{return MTLResourceStorageModeShared;}
- (id)heap{return nil;}
- (NSUInteger)heapOffset{return 0;}
- (BOOL)isAliasable{return NO;}
- (void)makeAliasable{[NSException raise:NSInvalidArgumentException format:@"Metal 72: table aliasing unsupported"];}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)s{(void)s;return MTLPurgeableStateNonVolatile;}
- (void)setOpaqueCurveIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s atIndex:(NSUInteger)i{(void)s;(void)i;[NSException raise:NSInvalidArgumentException format:@"Metal 72: curve tables unsupported"];}
- (void)setOpaqueCurveIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s withRange:(NSRange)r{(void)s;(void)r;[NSException raise:NSInvalidArgumentException format:@"Metal 72: curve tables unsupported"];}
- (void)setVisibleFunctionTable:(id)t atBufferIndex:(NSUInteger)i{(void)t;(void)i;[NSException raise:NSInvalidArgumentException format:@"Metal 72: nested visible tables unsupported"];}
- (void)setVisibleFunctionTables:(const id __unsafe_unretained *)t withBufferRange:(NSRange)r{(void)t;(void)r;[NSException raise:NSInvalidArgumentException format:@"Metal 72: nested visible tables unsupported"];}
- (id)device{return owner;}
- (NSString *)label{return name;}
- (void)setLabel:(NSString *)s{name=[s copy];}
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0)) {return (MTLResourceID){0};} // Direct binding only: snapshots have dispatch lifetime.
- (void)setFunction:(id)f atIndex:(NSUInteger)i {
    @synchronized(self){if(i>=count || (f && (![f isKindOfClass:[N48RTHandle class]] || ((N48RTHandle *)f)->contract!=contract))){[NSException raise:NSInvalidArgumentException format:@"Metal 72: invalid intersection handle/index or foreign pipeline"];return;}
        ((uint64_t *)words.mutableBytes)[31+i]=f?((N48RTHandle *)f)->identifier:0;}
}
- (void)setFunctions:(const id __unsafe_unretained *)f withRange:(NSRange)r {
    @synchronized(self){
        if((r.length&&!f) || !n48rt_range(r.location,r.length,count)){[NSException raise:NSInvalidArgumentException format:@"Metal 72: invalid table function range"];return;}
        for(NSUInteger i=0;i<r.length;i++)if(f[i] && (![f[i] isKindOfClass:[N48RTHandle class]] || ((N48RTHandle *)f[i])->contract!=contract)){[NSException raise:NSInvalidArgumentException format:@"Metal 76: invalid range handle; no table entries changed"];return;}
        for(NSUInteger i=0;i<r.length;i++)((uint64_t *)words.mutableBytes)[31+r.location+i]=f[i]?((N48RTHandle *)f[i])->identifier:0;
    }
}
- (void)setOpaqueTriangleIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s atIndex:(NSUInteger)i {
    @synchronized(self){if(i>=count || s!=[contract[@"signature"] unsignedIntegerValue]){[NSException raise:NSInvalidArgumentException format:@"Metal 72: opaque signature/index mismatch"];return;}
        ((uint64_t *)words.mutableBytes)[31+i]=N48RT_OPAQUE_ID;}
}
- (void)setOpaqueTriangleIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s withRange:(NSRange)r {
    @synchronized(self){
        if(!n48rt_range(r.location,r.length,count) || s!=[contract[@"signature"] unsignedIntegerValue]){[NSException raise:NSInvalidArgumentException format:@"Metal 72: invalid opaque range/signature"];return;}
        for(NSUInteger i=0;i<r.length;i++)((uint64_t *)words.mutableBytes)[31+r.location+i]=N48RT_OPAQUE_ID;
    }
}
- (void)setBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i {
    @synchronized(self){if(i>=31 || (b && (!n48_rt_buffer(b,owner,o,1,1,1)))){[NSException raise:NSInvalidArgumentException format:@"Metal 72: invalid table buffer/index/offset"];return;}
        ((uint64_t *)words.mutableBytes)[i]=b?[(N48Buffer *)b n48M3Address]+o:0;
        if(b)buffers[@(i)]=b;else[buffers removeObjectForKey:@(i)];}
}
- (void)setBuffers:(const id __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r {
    @synchronized(self){
        if((r.length&&(!b || !o)) || !n48rt_range(r.location,r.length,31)){[NSException raise:NSInvalidArgumentException format:@"Metal 72: invalid table buffer range"];return;}
        for(NSUInteger i=0;i<r.length;i++)if(b[i] && !n48_rt_buffer(b[i],owner,o[i],1,1,1)){[NSException raise:NSInvalidArgumentException format:@"Metal 76: invalid range buffer; no table buffers changed"];return;}
        for(NSUInteger i=0;i<r.length;i++)[self setBuffer:b[i] offset:o[i] atIndex:r.location+i];
    }
}
@end
static BOOL n48_rt_use(id cb,id r,NSUInteger usage) {
    if(!n48rt_live || n48_m3_status()!=N48M3_ENABLED)return NO;
    if([r isKindOfClass:[N48IntersectionTable class]]) {
        N48IntersectionTable *t=r;
        if(!n48rt_enabled || t->owner!=[cb device] || usage!=MTLResourceUsageRead){[cb n48Fail:@"Metal 72: table useResource requires local table and Read usage"];return YES;}
        [cb n48Retain:t];@synchronized(t){for(id b in t->buffers.allValues)[cb n48Retain:b];}return YES;
    }
    if(![r isKindOfClass:[N48AccelerationStructure class]])return NO;
    N48AccelerationStructure *a=r;
    if(!n48rt_enabled || a->owner!=[cb device] || !a->storage || usage!=MTLResourceUsageRead){[cb n48Fail:@"Metal 72: useResource requires built local AS and Read usage"];return YES;}
    [cb n48Retain:a->storage];[cb n48Retain:a];return YES;
}
static void n48_rt_pipeline(id p,NSDictionary *meta,unsigned stage) {
    if(n48_m3_status()!=N48M3_ENABLED || !meta[@"rt72"])return;
    NSMutableDictionary *stages=objc_getAssociatedObject(p,&n48rt_pipeline_key);
    if(!stages){stages=[NSMutableDictionary dictionary];objc_setAssociatedObject(p,&n48rt_pipeline_key,stages,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}
    stages[@(stage)]=meta[@"rt72"];if(n48rt_enabled)n48_rt_activate();
}
static NSDictionary *n48_rt_contract(id p,unsigned stage) {return n48rt_enabled?objc_getAssociatedObject(p,&n48rt_pipeline_key)[@(stage)]:nil;}
static id n48_rt_handle(id p,id dev,unsigned stage,id f) {
    NSDictionary *c=n48_rt_contract(p,stage);if(!c || [f device]!=dev)return nil;
    NSData *bc=n48x_prop(f,"bitcodeData");if(![bc isKindOfClass:[NSData class]] || !bc.length)return nil;
    NSString *sha=n48_sha256hex(bc);
    if(![c[@"function_shas"][[f name]] isEqual:sha])return nil;
    for(NSDictionary *d in c[@"functions"])if([d[@"name"] isEqual:[f name]]) {
        N48RTHandle *h=[N48RTHandle new];h->contract=c;h->functionName=[f name];h->identifier=[d[@"id"] unsignedLongLongValue];h->owner=dev;return h;
    }
    return nil;

}
static id n48_rt_table(id p,id dev,unsigned stage,MTLIntersectionFunctionTableDescriptor *d) {
    NSDictionary *c=n48_rt_contract(p,stage);NSUInteger n=d.functionCount;
    if(!c || ![c[@"tables"] count] || !n || n>N48RT_MAX_TABLE)return nil;
    N48IntersectionTable *t=[N48IntersectionTable new];t->owner=dev;t->contract=c;t->count=n;t->words=[NSMutableData dataWithLength:(31+n)*8];t->buffers=[NSMutableDictionary dictionary];
    t->binding=[[N48RTTableBuffer alloc]initWithDevice:dev length:8 options:0 error:NULL];if(!t->binding)return nil;t->binding->table=t;return t;

}
@implementation N48ComputePipelineState (Metal72)
- (id)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor *)d {return n48_rt_table(self,_dev,2,d);}
@end
@implementation N48RenderPipelineState (Metal72)
- (id)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor *)d stage:(MTLRenderStages)stage {return stage==MTLRenderStageVertex?n48_rt_table(self,_dev,0,d):stage==MTLRenderStageFragment?n48_rt_table(self,_dev,1,d):nil;}
@end
@implementation N48ComputeEncoder (Metal72Tables)
- (void)setIntersectionFunctionTable:(id)t atBufferIndex:(NSUInteger)i {
    if(n48_m3_status()!=N48M3_ENABLED)return;
    if(_ended || !n48rt_enabled || i>=31 || (t && (![t isKindOfClass:[N48IntersectionTable class]] || [t device]!=[_cb device]))){[_cb n48Fail:@"Metal 72: invalid intersection table binding"];return;}
    [self setBuffer:t?((N48IntersectionTable *)t)->binding:nil offset:0 atIndex:i];[_cb n48Retain:t];
}
- (void)setIntersectionFunctionTables:(const id __unsafe_unretained *)t withBufferRange:(NSRange)r {
    if(!t || !n48rt_range(r.location,r.length,31)){[_cb n48Fail:@"Metal 72: invalid intersection table range"];return;}
    for(NSUInteger i=0;i<r.length;i++)[self setIntersectionFunctionTable:t[i] atBufferIndex:r.location+i];
}
@end
@implementation N48RenderEncoder (Metal72Tables)
- (void)n48RTSetTable:(id)t index:(NSUInteger)i fragment:(BOOL)fragment {
    if(n48_m3_status()!=N48M3_ENABLED)return;
    if(_ended || !n48rt_enabled || i>=31 || (t && (![t isKindOfClass:[N48IntersectionTable class]] || [t device]!=[_cb device]))){[_cb n48Fail:@"Metal 72: invalid render intersection table binding"];return;}
    [self n48SetBuffer:t?((N48IntersectionTable *)t)->binding:nil offset:0 index:i frag:fragment];[_cb n48Retain:t];
}
- (void)setVertexIntersectionFunctionTable:(id)t atBufferIndex:(NSUInteger)i {[self n48RTSetTable:t index:i fragment:NO];}
- (void)setFragmentIntersectionFunctionTable:(id)t atBufferIndex:(NSUInteger)i {[self n48RTSetTable:t index:i fragment:YES];}
@end
static BOOL n48_rt_check(id p,const void *opaque,unsigned stage,id cb) {
    if(!n48rt_live)return YES;
    NSDictionary *c=n48_rt_contract(p,stage);const N48StageState *st=opaque;
    if(!c)return YES;
    uint32_t b=[c[@"as_binding"] unsignedIntValue];
    if(b>=31 || ![st->buf[b].b isKindOfClass:[N48RTStorage class]] || st->buf[b].off){[cb n48Fail:@"Metal 72: pipeline requires a built AS at its declared binding"];return NO;}
    N48RTStorage *v=(id)st->buf[b].b;
    for(NSNumber *tb in c[@"tables"]) {
        unsigned i=tb.unsignedIntValue;N48RTTableBuffer *buffer=i<31?(id)st->buf[i].b:nil;
        if(![buffer isKindOfClass:[N48RTTableBuffer class]]){[cb n48Fail:@"Metal 72: pipeline requires its intersection table"];return NO;}
        N48IntersectionTable *t=buffer->table;
        if(!t || t->contract!=c || t->count<v->tableSpan || st->buf[i].off){[cb n48Fail:@"Metal 72: table provenance/size does not cover AS geometry and instance offsets"];return NO;}
        @synchronized(t){if(n48rt_table_calls((const uint64_t *)t->words.bytes+31,t->count))for(NSNumber *slot in c[@"buffers"])if(!t->buffers[slot]){[cb n48Fail:@"Metal 72: required callback buffer is unset"];return NO;}}
    }
    return YES;
}
static BOOL n48_rt_special(const void *binding,const void *state) {
    if(!n48rt_live)return NO;const N48PB *p=binding;const N48StageState *s=state;
    if(p->type==VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR)return YES;
    if(p->binding==31){for(unsigned i=0;i<31;i++)if([s->buf[i].b isKindOfClass:[N48RTStorage class]])return YES;return NO;}
    if(p->binding==30 && !s->buf[30].b && p->type==VK_DESCRIPTOR_TYPE_STORAGE_BUFFER){for(unsigned i=0;i<30;i++)if([s->buf[i].b isKindOfClass:[N48RTStorage class]])return YES;return NO;}   // Metal 262: the motion directory
    return p->binding<31 && [s->buf[p->binding].b isKindOfClass:[N48RTTableBuffer class]];
}
static BOOL n48_rt_fill(id cb,VkDescriptorSet set,const void *bindings,uint32_t n,const void *state) {
    const N48PB *pb=bindings;const N48StageState *st=state;
    if(!n48rt_enabled){for(uint32_t i=0;i<n;i++)if(pb[i].type==VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR){[cb n48Fail:@"Metal 72: ray-query feature disabled"];return NO;}return YES;}
    if(!n48rt_live)return YES;   // reviewer: no acceleration structure exists in this process, so no descriptor of that type can be reached
    N48RTStorage *as=nil;
    for(uint32_t i=0;i<n;i++)if(pb[i].type==VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR) {
        uint32_t b=pb[i].binding;N48RTStorage *v=b<31?(id)st->buf[b].b:nil;
        if(as || pb[i].count!=1 || ![v isKindOfClass:[N48RTStorage class]] || st->buf[b].off || [v device]!=[cb device]){[cb n48Fail:@"Metal 72: one direct local AS per stage required"];return NO;}as=v;
        VkWriteDescriptorSetAccelerationStructureKHR a={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,.accelerationStructureCount=1,.pAccelerationStructures=&v->top};
        VkWriteDescriptorSet w={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.pNext=&a,.dstSet=set,.dstBinding=b,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR};vkUpdateDescriptorSets(N48R.dev,1,&w,0,NULL);[cb n48Retain:v];
    }
    for(uint32_t i=0;i<n;i++) {
        if(!n48_rt_special(&pb[i],st) || pb[i].type==VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR)continue;
        if(pb[i].type!=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || pb[i].count!=1){[cb n48Fail:@"Metal 72: invalid user/table descriptor"];return NO;}
        N48Buffer *b=nil;NSUInteger off=0,length=0;
        if(pb[i].binding==31){if(!as || !as->users){[cb n48Fail:@"Metal 72: missing user-ID table"];return NO;}b=as->users;length=[b length];}
        else if(pb[i].binding==30 && !st->buf[30].b) {   // Metal 262: the bound structure's motion directory, or an empty one (count 0)
            b=as?as->motionDir:nil;
            if(!b){static N48Buffer *empty;static dispatch_once_t once;id dev=[cb device];dispatch_once(&once,^{empty=[[N48Buffer alloc]initWithDevice:dev length:16 options:0 error:NULL];if([empty contents])memset([empty contents],0,16);});b=empty;}
            if(!b){[cb n48Fail:@"Metal 262: missing motion directory"];return NO;}length=[b length];
        }
        else {
            N48IntersectionTable *t=((N48RTTableBuffer *)st->buf[pb[i].binding].b)->table;
            if(!as || !t || t->count<as->tableSpan){[cb n48Fail:@"Metal 72: missing/small intersection table"];return NO;}
            @synchronized(t){if(n48rt_table_calls((const uint64_t *)t->words.bytes+31,t->count))for(NSNumber *slot in t->contract[@"buffers"])if(!t->buffers[slot]){[cb n48Fail:@"Metal 72: callback buffer unset during snapshot"];return NO;}length=t->words.length;if(![cb n48Bytes:t->words.bytes length:length buffer:&b offset:&off])return NO;for(id r in t->buffers.allValues)[cb n48Retain:r];}
        }
        VkDescriptorBufferInfo bi={[b vkBuffer],off,length};VkWriteDescriptorSet w={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.dstBinding=pb[i].binding,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&bi};vkUpdateDescriptorSets(N48R.dev,1,&w,0,NULL);[cb n48Retain:b];
    }
    return YES;
}
@interface N48M72AIR : NSObject
@property(nonatomic,strong) NSData *data;
@end
@implementation N48M72AIR
- (NSData *)bitcodeData{return self.data;}
@end
static n48x_xlib n48rt_xlib;
static int (*n48rt_translate)(const uint8_t *,size_t,uint8_t **,size_t *,uint8_t **,size_t *,char *,size_t);
static BOOL n48_rt_bridge_ready(void) {
    static dispatch_once_t once;static char why[512];dispatch_once(&once,^{if(!n48x_xlib_load(&n48rt_xlib,n48x_xlib_path().fileSystemRepresentation,why,sizeof why))*(void **)&n48rt_translate=dlsym(n48rt_xlib.h,n48_m4_status()==N48M4_ENABLED?"n48x_translate_ray_m99_v1":"n48x_translate_ray_v1");});
    return n48rt_translate!=NULL;
}
static void *n48_rt_worker(void *opaque) {N48MeshJob *j=opaque;j->rc=n48rt_translate(j->request,j->length,&j->blob,&j->blobLen,&j->meta,&j->metaLen,j->why,sizeof j->why);return NULL;}
static NSData *n48_rt_spv(id fn,const char *role,NSError **error,NSString **name,NSDictionary **meta,BOOL *handled) {
    *handled=NO;if(n48_m3_status()!=N48M3_ENABLED || !n48x_active() || !fn)return nil;
    // Reviewer (Metal 75): this runs for EVERY shader lookup of a Metal 3 application, and printing the AIR costs far more than a cache hit.
    // AIR bitcode keeps symbol names as plain bytes (checked on the run-time compiler's output and on MPS's shipped kernels): when the
    // function's own name is found that way and neither intersection intrinsic name is, the function is not a ray function. Bitcode whose
    // names are not plain bytes (the entry name is not found) still takes the exact, slow test below.
    { NSData *bc=n48x_prop(fn,"bitcodeData");const char *nm=[[fn name] UTF8String];const size_t nl=nm?strlen(nm):0;
      if([bc isKindOfClass:[NSData class]] && bc.length && nl && memmem(bc.bytes,bc.length,nm,nl) && !memmem(bc.bytes,bc.length,"air.intersect",13) && !memmem(bc.bytes,bc.length,"intersection_query",18))return nil; }
    NSError *e=nil;NSString *ll=n48_mesh_air(fn,&e);
    if(![ll containsString:@"air.intersect."] && ![ll containsString:@"_intersection_query."])return nil;
    *handled=YES;objc_setAssociatedObject(fn,&n48rt_ray_key,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
#define RT_PIPE_FAIL(s) do{if(error)*error=n48_err(72,(s));return nil;}while(0)
    for(int slot=0;slot<3;slot++){NSDictionary *failed=(__bridge NSDictionary *)n48rt_link_errors[slot];if(failed[@"fn"]==fn)RT_PIPE_FAIL([@"Metal 72: unresolved linked functions: " stringByAppendingString:failed[@"why"]]);}
    if(strcmp(role,"kernel") && strcmp(role,"vertex") && strcmp(role,"fragment"))RT_PIPE_FAIL(@"Metal 72: unsupported ray shader stage");
    if(!n48_radv_open(error) || !n48rt_enabled)RT_PIPE_FAIL(@"Metal 72: RADV ray-query prerequisites unavailable");
    (void)n48_rt_bridge_ready();
    if(!n48rt_translate)RT_PIPE_FAIL(@"Metal 99: selected ray translator entry point unavailable (Metal 4 requires v67)");
    NSMutableArray *deps=[NSMutableArray array];NSMutableDictionary *shas=[NSMutableDictionary dictionary];N48LinkCtx *lk=n48_lk_for(fn);
    for(NSDictionary *d in (lk?lk->deps:@[])) {
        /* Use the existing reader through a tiny function-like carrier. */
        N48M72AIR *carrier=[N48M72AIR new];carrier.data=d[@"bc"];
        NSString *text=n48_mesh_air(carrier,error);if(!text)return nil;
        [deps addObject:@{@"name":d[@"name"],@"ll":text}];shas[d[@"name"]]=d[@"sha"];
    }
    NSData *request=[NSJSONSerialization dataWithJSONObject:@{@"ll":ll,@"entry":[fn name],@"stage":[NSString stringWithUTF8String:role],@"functions":deps,@"samples":@(n48_tl_rsc)} options:0 error:error];if(!request)return nil;
    N48MeshJob j={.request=request.bytes,.length=request.length};pthread_t thread;pthread_attr_t attr;pthread_attr_init(&attr);int rc=pthread_attr_setstacksize(&attr,8u*1024u*1024u);if(!rc)rc=pthread_create(&thread,&attr,n48_rt_worker,&j);pthread_attr_destroy(&attr);if(rc)RT_PIPE_FAIL(@"Metal 72: translator worker creation failed");pthread_join(thread,NULL);
    NSData *spv=nil;NSMutableDictionary *m=nil;
    if(!j.rc){spv=[NSData dataWithBytes:j.blob length:j.blobLen];m=[[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:j.meta length:j.metaLen] options:0 error:error] mutableCopy];}
    else if(error)*error=n48_err(72,[NSString stringWithUTF8String:j.why]);
    n48rt_xlib.freep(j.blob,j.blobLen);n48rt_xlib.freep(j.meta,j.metaLen);
    if(!m || !spv)return nil;NSMutableDictionary *contract=[m[@"rt72"] mutableCopy];contract[@"function_shas"]=shas;m[@"rt72"]=contract;
    if(name)*name=[fn name];if(meta)*meta=m;return spv;
#undef RT_PIPE_FAIL
}
#endif
