/* M99 AS IDs point to a stable GPU record: top address, bottom address, user-ID
 * table address. Rebuilds update it on the GPU timeline, never by CPU overwrites.
 * The weak registry resolves API bindings; recordings retain resources. */
static const char n48_m99_as_key,n48_m99_conversion_key;
static NSMapTable *n48_m99_as_registry(void) {
    static NSMapTable *map;static dispatch_once_t once;dispatch_once(&once,^{map=[NSMapTable strongToWeakObjectsMapTable];});return map;
}
static void n48_m99_as_words(N48AccelerationStructure *as,uint64_t words[3]) {
    N48RTStorage *v=as->storage;words[0]=v?n48_rt_address(v,NO):0;words[1]=v&&v->primitive?n48_rt_address(v,YES):0;words[2]=v?[v->users n48M3Address]:0;
}
static uint64_t n48_m99_as_id(id value) {
    if(n48_m4_status()!=N48M4_ENABLED || ![value isKindOfClass:[N48AccelerationStructure class]])return 0;
    N48AccelerationStructure *as=value;
    @synchronized(as) {
        N48Buffer *record=objc_getAssociatedObject(as,&n48_m99_as_key);
        if(!record) {
            record=[[N48Buffer alloc]initWithDevice:as->owner length:24 options:0 error:NULL];
            if(!record || ![record n48M3Address])return 0;
            uint64_t words[3];n48_m99_as_words(as,words);memcpy(record.contents,words,sizeof words);
            objc_setAssociatedObject(as,&n48_m99_as_key,record,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            NSMapTable *map=n48_m99_as_registry();@synchronized(map){[map setObject:as forKey:@([record n48M3Address])];}
        }
        return [record n48M3Address];
    }
}
static id n48_m99_as_lookup(uint64_t token,id device) {
    NSMapTable *map=n48_m99_as_registry();@synchronized(map){id as=[map objectForKey:@(token)];return [as device]==device?as:nil;}
}
static void n48_m99_as_publish(id value,id cb) {
    N48AccelerationStructure *as=value;n48_m102_as_observe(as);N48Buffer *record=objc_getAssociatedObject(as,&n48_m99_as_key);if(!record)return;
    uint64_t words[3];n48_m99_as_words(as,words);n48_rt_barrier(cb);
    n48rt_vkCmdUpdateBuffer([cb vk],[record vkBuffer],0,sizeof words,words);[cb n48Retain:record];[cb n48Retain:as];n48_rt_barrier(cb);
}
static id n48_m99_instance_descriptor(id value,id device,NSString **reason) {
    if(@available(macOS 26.0,*)) {
#define M99_BAD(s) do{if(reason)*reason=(s);return nil;}while(0)
        _Static_assert(sizeof(MTLIndirectAccelerationStructureInstanceDescriptor)==72 && offsetof(MTLIndirectAccelerationStructureInstanceDescriptor,accelerationStructureID)==64 && offsetof(MTLIndirectAccelerationStructureInstanceDescriptor,userID)==60,"M99 SDK instance wire ABI");
        N48M99Instances *d=[N48M99Instances new];d->input=[value copy];
        d->indirect=[value isKindOfClass:[MTL4IndirectInstanceAccelerationStructureDescriptor class]];
        MTL4InstanceAccelerationStructureDescriptor *input=d->input;MTL4BufferRange range=[input instanceDescriptorBuffer];uint64_t length=0;
        d->maximum=d->indirect?[(MTL4IndirectInstanceAccelerationStructureDescriptor *)input maxInstanceCount]:[(MTL4InstanceAccelerationStructureDescriptor *)input instanceCount];
        d->stride=[input instanceDescriptorStride] ?: sizeof(MTLIndirectAccelerationStructureInstanceDescriptor);
        d->row=[input instanceTransformationMatrixLayout]==MTLMatrixLayoutRowMajor;
        if([input instanceDescriptorType]!=MTLAccelerationStructureInstanceDescriptorTypeIndirect || [input instanceTransformationMatrixLayout]>MTLMatrixLayoutRowMajor || [input instanceTransformationMatrixLayout]<MTLMatrixLayoutColumnMajor || [input motionTransformBuffer].bufferAddress)M99_BAD(@"M99 motion instances are not implemented");
        d->records=n48_m81_buffer_range(range,device,&d->recordOffset,&length);
        if(!d->records || !n48m99_instance_range(d->recordOffset,length,d->maximum,d->stride))M99_BAD(@"M99 invalid instance record span/count/stride");
        if(d->indirect) {
            d->countBuffer=n48_m81_buffer_range([(MTL4IndirectInstanceAccelerationStructureDescriptor *)input instanceCountBuffer],device,&d->countOffset,&length);
            if(!d->countBuffer || d->countOffset%4 || length<4)M99_BAD(@"M99 indirect instance count needs an aligned uint32");
        }
        d.usage=[input usage];return d;
#undef M99_BAD
    }return nil;
}
/* Compiled lazily only for M4 instance conversion. Both count and records are
 * read by the GPU. Inactive records have address zero (Vulkan inactive instance).
 * All fields are words: source records require only the SDK's 4-byte alignment. */
static id n48_m99_converter(id device,NSString **reason) {
    @synchronized(device) {
        id pipeline=objc_getAssociatedObject(device,&n48_m99_conversion_key);if(pipeline)return pipeline;
        NSString *source=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void n48_instances(device const uint *src [[buffer(0)]],device uint *dst [[buffer(1)]],device uint *users [[buffer(2)]],device const uint *count [[buffer(3)]],constant uint4 &cfg [[buffer(4)]],uint i [[thread_position_in_grid]]) {"
        "if(i>=cfg.x)return;uint n=cfg.z?min(count[0],cfg.x):cfg.x;device uint *o=dst+i*16;for(uint k=0;k<16;k++)o[k]=0;users[i]=0;if(i>=n)return;device const uint *s=src+i*cfg.y;"
        "ulong id=ulong(s[16])|(ulong(s[17])<<32);if(!id)return;device const ulong *handle=reinterpret_cast<device const ulong *>(id);ulong a=handle[1];if(!a)return;"
        "for(uint r=0;r<3;r++)for(uint c=0;c<4;c++)o[r*4+c]=s[cfg.w?r*4+c:c*3+r];"
        "o[12]=(s[15]&0xffffffu)|((s[13]&255u)<<24);o[13]=(s[14]&0x7fffffu)|0x800000u|((s[12]&15u)<<24);o[14]=uint(a);o[15]=uint(a>>32);users[i]=s[15];}";
        NSError *error=nil;id<MTLLibrary> lib=[device newLibraryWithSource:source options:nil error:&error];id<MTLFunction> fn=[lib newFunctionWithName:@"n48_instances"];
        pipeline=fn?[device newComputePipelineStateWithFunction:fn error:&error]:nil;
        if(!pipeline){if(reason)*reason=error.localizedDescription ?: @"M99 instance conversion compilation failed";return nil;}
        objc_setAssociatedObject(device,&n48_m99_conversion_key,pipeline,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return pipeline;
    }
}
static id n48_m99_instance_plan(id dev,id descriptor,BOOL encode,id cb,NSString **reason) {
    if(@available(macOS 26.0,*)) {
#define M99_BAD(s) do{if(reason)*reason=(s);return nil;}while(0)
        if([descriptor isKindOfClass:[N48M102RepairInstances class]])return n48_m102_as_repair_plan(dev,descriptor,encode,cb,reason);
        if([descriptor isKindOfClass:[N48M100Geometry class]])return n48_m100_geometry_plan(dev,descriptor,encode,cb,reason);
        N48M99Instances *d=descriptor;
        if(!n48rt_enabled || d->maximum>n48rt_limits.maxInstanceCount || (d.usage&~(MTLAccelerationStructureUsageRefit|MTLAccelerationStructureUsagePreferFastBuild|MTLAccelerationStructureUsageExtendedLimits)))M99_BAD(@"M99 unsupported instance build limits/usage");
        N48RTPlan *p=[N48RTPlan new];p->refs=[NSMutableArray array];p->count=1;p->canRefit=(d.usage&MTLAccelerationStructureUsageRefit)!=0;
        /* GPU offsets are not CPU-readable. The caller must keep actual indices
         * within its bound IFT; only a nonempty table can be checked here. */
        p->tableSpan=1;
        uint32_t count=(uint32_t)d->maximum;
        VkAccelerationStructureGeometryKHR g={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR,.geometry.instances={.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR}};
        VkAccelerationStructureBuildSizesInfoKHR sizes;n48_rt_sizes(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,1,&g,&count,&sizes);
        p->topSize=sizes.accelerationStructureSize;p->total=p->topSize;
        if(!p->total || p->total>N48RT_MAX_BYTES || !n48rt_align(sizes.buildScratchSize,n48rt_limits.minAccelerationStructureScratchOffsetAlignment,&p->scratch) || p->scratch>N48RT_MAX_BYTES-n48rt_limits.minAccelerationStructureScratchOffsetAlignment)M99_BAD(@"M99 instance build size overflow");
        p->scratch+=n48rt_limits.minAccelerationStructureScratchOffsetAlignment;
        if(encode) {
            id pipeline=n48_m99_converter(dev,reason);if(!pipeline)return nil;
            p->instances=[[N48Buffer alloc]initWithDevice:dev length:MAX(64,count*64ull) options:0 error:NULL];p->users=[[N48Buffer alloc]initWithDevice:dev length:MAX(4,count*4ull) options:0 error:NULL];
            if(!p->instances || !p->users)M99_BAD(@"M99 conversion allocation failed");
            NSMapTable *map=n48_m99_as_registry();@synchronized(map){for(NSNumber *key in map){N48AccelerationStructure *child=[map objectForKey:key];if(child && child->owner==dev && child->storage && child->storage->primitive){[p->refs addObject:child->storage];[cb n48Retain:child];[cb n48Retain:objc_getAssociatedObject(child,&n48_m99_as_key)];}}}
            n48_rt_barrier(cb);id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];[e setComputePipelineState:pipeline];
            [e setBuffer:(id)d->records offset:d->recordOffset atIndex:0];[e setBuffer:(id)p->instances offset:0 atIndex:1];[e setBuffer:(id)p->users offset:0 atIndex:2];
            [e setBuffer:(id)(d->countBuffer ?: d->records) offset:d->indirect?d->countOffset:d->recordOffset atIndex:3];
            uint32_t cfg[4]={count,(uint32_t)(d->stride/4),d->indirect,d->row};[e setBytes:cfg length:sizeof cfg atIndex:4];
            if(count)[e dispatchThreads:MTLSizeMake(count,1,1) threadsPerThreadgroup:MTLSizeMake(64,1,1)];[e endEncoding];n48_rt_barrier(cb);
            if([cb n48Error])M99_BAD(@"M99 GPU instance conversion encoding failed");
            [cb n48Retain:d];g.geometry.instances.data.deviceAddress=[p->instances n48M3Address];
        }
        VkAccelerationStructureBuildRangeInfoKHR range={.primitiveCount=count};
        p->geometryData=[NSMutableData dataWithBytes:&g length:sizeof g];p->rangeData=[NSMutableData dataWithBytes:&range length:sizeof range];p->countData=[NSMutableData dataWithBytes:&count length:4];
        uint32_t shape[2]={count,VK_GEOMETRY_TYPE_INSTANCES_KHR};p->shape=[NSData dataWithBytes:shape length:sizeof shape];if(encode)objc_setAssociatedObject(d,&n48_m102_plan_key,p,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return p;
#undef M99_BAD
    }return nil;
}

#include "n48_m4geometry100.inc"
