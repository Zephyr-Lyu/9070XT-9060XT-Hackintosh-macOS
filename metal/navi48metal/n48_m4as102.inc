/* M102: repair M4 TLAS dependencies when a referenced BLAS gets a new Vulkan
 * allocation. Recipes retain built native records, never CPU copies of GPU inputs. */
static const char n48_m102_as_recipe_key;
static NSMapTable *n48_m102_built_structures(void) {
    static NSMapTable *map;static dispatch_once_t once;dispatch_once(&once,^{map=[NSMapTable strongToWeakObjectsMapTable];});return map;
}
static void n48_m102_as_observe(id value) {
    NSMapTable *map=n48_m102_built_structures();@synchronized(map){[map setObject:value forKey:@((uintptr_t)(__bridge void *)value)];}
}
static BOOL n48_m102_storage_depends(N48RTStorage *parent,N48RTStorage *child) {
    if(![parent isKindOfClass:[N48RTStorage class]] || !child)return NO;
    if([parent->children containsObject:child])return YES;
    // Copy generations retain their source generation, which owns the actual
    // native child references. Generation edges always point backward in time.
    for(N48RTStorage *generation in parent->children)if(n48_m102_storage_depends(generation,child))return YES;
    return NO;
}
static NSArray *n48_m102_as_dependents(id device,N48RTStorage *old,NSString **reason) {
    NSMutableArray *pending=[NSMutableArray array],*ordered=[NSMutableArray array];
    NSMapTable *map=n48_m102_built_structures();@synchronized(map){for(NSNumber *key in map){N48AccelerationStructure *as=[map objectForKey:key];if(as && as->owner==device && as->storage && !as->storage->primitive)[pending addObject:as];}}
    NSMutableArray *changed=[NSMutableArray arrayWithObject:old];
    BOOL progress=YES;
    while(progress){progress=NO;for(N48AccelerationStructure *as in [pending copy]){
        BOOL depends=NO;for(N48RTStorage *generation in changed)if(n48_m102_storage_depends(as->storage,generation)){depends=YES;break;}
        if(!depends)continue;
        if([objc_getAssociatedObject(as,&n48_m102_as_recipe_key) count]<2){if(reason)*reason=@"M102 dependent TLAS has no M4 rebuild recipe";return nil;}
        [ordered addObject:as];[changed addObject:as->storage];[pending removeObjectIdenticalTo:as];progress=YES;
    }}
    return ordered;
}
static void n48_m102_as_build(id value,id descriptor,id scratch,id encoder,NSUInteger offset,id cb) {
    if(@available(macOS 26.0,*)) {
        if(![value isKindOfClass:[N48AccelerationStructure class]]){[cb n48Fail:@"M102 invalid AS destination"];return;}
        N48AccelerationStructure *as=value;N48RTStorage *old=as->storage;
        NSArray *dependents=@[];BOOL replacing=old && old->primitive && old->referencedAsChild;
        if(replacing){NSString *reason=nil;dependents=n48_m102_as_dependents([cb device],old,&reason);
            if(!dependents.count){[cb n48Fail:reason ?: @"M102 referenced BLAS lacks tracked dependent TLAS recipes"];return;}}
        // Never clear the referenced flag on a live generation: earlier queued
        // queries keep that storage and its children alive through completion.
        N48AccelerationStructure *target=as;
        if(replacing){target=(id)[[cb device] newAccelerationStructureWithSize:as->capacity];if(!target){[cb n48Fail:@"M102 replacement AS allocation failed"];return;}}
        [(id<MTLAccelerationStructureCommandEncoder>)encoder buildAccelerationStructure:(id)target descriptor:descriptor scratchBuffer:scratch scratchBufferOffset:offset];
        if([cb n48Error])return;
        if(replacing){[cb n48Retain:old];as->storage=target->storage;n48_m99_as_publish(as,cb);}
        id plan=objc_getAssociatedObject(descriptor,&n48_m102_plan_key);objc_setAssociatedObject(as,&n48_m102_as_recipe_key,plan?@[[NSNull null],plan]:@[],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        n48_m102_as_observe(as);
        for(N48AccelerationStructure *parent in dependents){
            NSArray *recipe=objc_getAssociatedObject(parent,&n48_m102_as_recipe_key);
            N48M102RepairInstances *saved=[N48M102RepairInstances new];saved->plan=recipe[1];saved->previous=old;saved->replacement=as->storage;
            MTLAccelerationStructureSizes sizes=[[cb device] accelerationStructureSizesWithDescriptor:saved];
            N48Buffer *workspace=[[N48Buffer alloc]initWithDevice:[cb device] length:sizes.buildScratchBufferSize options:0 error:NULL];
            if(!workspace){[cb n48Fail:@"M102 TLAS repair scratch allocation failed"];return;}
            [(id<MTLAccelerationStructureCommandEncoder>)encoder buildAccelerationStructure:(id)parent descriptor:saved scratchBuffer:(id)workspace scratchBufferOffset:0];
            [cb n48Retain:workspace];if([cb n48Error])return;
            id repaired=objc_getAssociatedObject(saved,&n48_m102_plan_key);if(!repaired){[cb n48Fail:@"M102 missing repaired instance plan"];return;}
            objc_setAssociatedObject(parent,&n48_m102_as_recipe_key,@[[NSNull null],repaired],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
    }
}
static const char n48_m102_repair_pipeline_key;
static id n48_m102_as_repair_plan(id device,id value,BOOL encode,id cb,NSString **reason) {
    if(@available(macOS 26.0,*)) {
        N48M102RepairInstances *d=value;N48RTPlan *old=d->plan;
        if(!old || old->primitive || !old->instances){if(reason)*reason=@"M102 repair needs the retained built instance plan";return nil;}
        N48RTPlan *p=[N48RTPlan new];p->geometryData=[old->geometryData mutableCopy];p->rangeData=[old->rangeData mutableCopy];p->countData=[old->countData mutableCopy];p->refs=[old->refs mutableCopy];
        p->primitive=NO;p->canRefit=old->canRefit;p->shape=old->shape;p->count=old->count;p->tableSpan=old->tableSpan;p->bottomSize=old->bottomSize;p->topOffset=old->topOffset;p->topSize=old->topSize;p->scratch=old->scratch;p->total=old->total;p->users=old->users;p->instances=old->instances;
        if(!encode)return p;
        id pipeline=objc_getAssociatedObject(device,&n48_m102_repair_pipeline_key);
        if(!pipeline){
            NSString *source=@"#include <metal_stdlib>\nusing namespace metal;\nkernel void repair102(device const uint *src [[buffer(0)]],device uint *dst [[buffer(1)]],constant uint *cfg [[buffer(2)]],uint i [[thread_position_in_grid]]) {if(i>=cfg[4])return;device const uint *s=src+16*i;device uint *d=dst+16*i;for(uint j=0;j<16;j++)d[j]=s[j];if(s[14]==cfg[0]&&s[15]==cfg[1]){d[14]=cfg[2];d[15]=cfg[3];}}";
            NSError *error=nil;id<MTLLibrary> library=[device newLibraryWithSource:source options:nil error:&error];id function=[library newFunctionWithName:@"repair102"];pipeline=function?[device newComputePipelineStateWithFunction:function error:&error]:nil;
            if(!pipeline){if(reason)*reason=error.localizedDescription ?: @"M102 repair kernel compilation failed";return nil;}
            objc_setAssociatedObject(device,&n48_m102_repair_pipeline_key,pipeline,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        p->instances=[[N48Buffer alloc]initWithDevice:device length:old->instances.length options:0 error:NULL];if(!p->instances){if(reason)*reason=@"M102 repair instance allocation failed";return nil;}
        uint64_t before=n48_rt_address(d->previous,YES),after=n48_rt_address(d->replacement,YES);uint32_t count=0;memcpy(&count,old->countData.bytes,4);
        uint32_t cfg[5]={(uint32_t)before,(uint32_t)(before>>32),(uint32_t)after,(uint32_t)(after>>32),count};
        n48_rt_barrier(cb);id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];[e setComputePipelineState:pipeline];[e setBuffer:(id)old->instances offset:0 atIndex:0];[e setBuffer:(id)p->instances offset:0 atIndex:1];[e setBytes:cfg length:sizeof cfg atIndex:2];if(count)[e dispatchThreads:MTLSizeMake(count,1,1) threadsPerThreadgroup:MTLSizeMake(64,1,1)];[e endEncoding];n48_rt_barrier(cb);
        if([cb n48Error]){if(reason)*reason=@"M102 instance repair encoding failed";return nil;}
        for(NSUInteger i=0;i<p->refs.count;i++)if(p->refs[i]==d->previous)p->refs[i]=d->replacement;
        ((VkAccelerationStructureGeometryKHR *)p->geometryData.mutableBytes)[0].geometry.instances.data.deviceAddress=[p->instances n48M3Address];
        [cb n48Retain:old];objc_setAssociatedObject(d,&n48_m102_plan_key,p,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return p;
    }return nil;
}
static void n48_m102_as_refit(id source,id descriptor,id destination,id scratch,id encoder,NSUInteger offset,NSUInteger options,id cb) {
    if(@available(macOS 26.0,*)) {
        if(![source isKindOfClass:[N48AccelerationStructure class]] || [source device]!=[cb device] || (options&~MTLAccelerationStructureRefitOptionVertexData)){[cb n48Fail:@"M102 invalid refit source/options"];return;}
        N48RTStorage *storage=((N48AccelerationStructure *)source)->storage;NSString *reason=nil;
        N48RTPlan *plan=n48_rt_plan([cb device],descriptor,NO,nil,&reason);
        if(!storage || !storage->canRefit || !plan || plan->primitive!=storage->primitive || ![plan->shape isEqual:storage->shape]){[cb n48Fail:reason ?: @"M102 refit requires original usage and unchanged geometry shape"];return;}
        n48_m102_as_build(destination ?: source,descriptor,scratch,encoder,offset,cb);
    }
}

#include "n48_m4as104.inc"
