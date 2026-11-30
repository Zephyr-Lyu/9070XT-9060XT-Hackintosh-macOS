/* M104: M4 copy replacement uses immutable generations and repairs the same
 * retained GPU instance records as build/refit. No readback of instance input. */
static void n48_m104_as_copy(id source,id destination,BOOL compact,id encoder,id cb) {
    if(@available(macOS 26.0,*)) {
        if(![source isKindOfClass:[N48AccelerationStructure class]] || ![destination isKindOfClass:[N48AccelerationStructure class]] || source==destination || [source device]!=[cb device] || [destination device]!=[cb device]){[cb n48Fail:@"M104 AS copy needs distinct local source and destination"];return;}
        N48AccelerationStructure *src=source,*dst=destination;
        if(!src->storage){[cb n48Fail:@"M104 AS copy requires a built source"];return;}
        N48RTStorage *old=dst->storage;BOOL replacing=old && old->primitive && old->referencedAsChild;
        NSArray *dependents=@[];
        if(replacing){NSString *reason=nil;dependents=n48_m102_as_dependents([cb device],old,&reason);
            if(!dependents.count){[cb n48Fail:reason ?: @"M104 referenced copy destination lacks tracked dependent TLAS recipes"];return;}}
        N48AccelerationStructure *target=dst;
        if(replacing){target=(id)[[cb device] newAccelerationStructureWithSize:dst->capacity];if(!target){[cb n48Fail:@"M104 copy replacement allocation failed"];return;}}
        if(compact)[(id<MTLAccelerationStructureCommandEncoder>)encoder copyAndCompactAccelerationStructure:(id)src toAccelerationStructure:(id)target];
        else [(id<MTLAccelerationStructureCommandEncoder>)encoder copyAccelerationStructure:(id)src toAccelerationStructure:(id)target];
        if([cb n48Error])return;
        if(replacing){[cb n48Retain:old];dst->storage=target->storage;n48_m99_as_publish(dst,cb);}
        /* A copied TLAS still reads precisely the source plan's native records.
         * Keep the recipe so a later child replacement repairs copies as well. */
        objc_setAssociatedObject(dst,&n48_m102_as_recipe_key,objc_getAssociatedObject(src,&n48_m102_as_recipe_key),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        n48_m102_as_observe(dst);
        for(N48AccelerationStructure *parent in dependents){
            NSArray *recipe=objc_getAssociatedObject(parent,&n48_m102_as_recipe_key);
            N48M102RepairInstances *saved=[N48M102RepairInstances new];saved->plan=recipe[1];saved->previous=old;saved->replacement=dst->storage;
            MTLAccelerationStructureSizes sizes=[[cb device] accelerationStructureSizesWithDescriptor:saved];
            N48Buffer *workspace=[[N48Buffer alloc]initWithDevice:[cb device] length:sizes.buildScratchBufferSize options:0 error:NULL];
            if(!workspace){[cb n48Fail:@"M104 copy repair scratch allocation failed"];return;}
            [(id<MTLAccelerationStructureCommandEncoder>)encoder buildAccelerationStructure:(id)parent descriptor:saved scratchBuffer:(id)workspace scratchBufferOffset:0];
            [cb n48Retain:workspace];if([cb n48Error])return;
            id repaired=objc_getAssociatedObject(saved,&n48_m102_plan_key);
            if(!repaired){[cb n48Fail:@"M104 missing copied TLAS repair plan"];return;}
            objc_setAssociatedObject(parent,&n48_m102_as_recipe_key,@[[NSNull null],repaired],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
    }
}
