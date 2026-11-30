- (void)n48Acceleration:(void (^)(id<MTLAccelerationStructureCommandEncoder>))operation selector:(SEL)selector {
    N48M4ReplaySlot *slot=_slot;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;
        id<MTLAccelerationStructureCommandEncoder> encoder=[(id<MTLCommandBuffer>)legacy accelerationStructureCommandEncoder];
        if(!encoder){[legacy n48Fail:@"M95 acceleration encoder unavailable"];return;}
        operation(encoder);[encoder endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageAccelerationStructure selector:selector];
}
- (void)refitAccelerationStructure:(id<MTLAccelerationStructure>)sourceAccelerationStructure descriptor:(MTL4AccelerationStructureDescriptor *)descriptor destination:(id<MTLAccelerationStructure>)destinationAccelerationStructure scratchBuffer:(MTL4BufferRange)scratchBuffer {
    [self refitAccelerationStructure:sourceAccelerationStructure descriptor:descriptor destination:destinationAccelerationStructure scratchBuffer:scratchBuffer options:MTLAccelerationStructureRefitOptionVertexData];
}
- (void)refitAccelerationStructure:(id<MTLAccelerationStructure>)sourceAccelerationStructure descriptor:(MTL4AccelerationStructureDescriptor *)descriptor destination:(id<MTLAccelerationStructure>)destinationAccelerationStructure scratchBuffer:(MTL4BufferRange)scratchBuffer options:(MTLAccelerationStructureRefitOptions)options {
    N48_M4_GUARD((void)0);NSString *reason=nil;
    MTLAccelerationStructureDescriptor *mapped=n48_m81_acceleration_descriptor(descriptor,_record->_context->_device,&reason);
    uint64_t offset=0,length=0;N48Buffer *scratch=n48_m81_buffer_range(scratchBuffer,_record->_context->_device,&offset,&length);
    MTLAccelerationStructureSizes sizes=mapped?[_record->_context->_device accelerationStructureSizesWithDescriptor:mapped]:(MTLAccelerationStructureSizes){0};
    if(!mapped || !scratch || !sizes.accelerationStructureSize || length<sizes.refitScratchBufferSize || !sourceAccelerationStructure || sourceAccelerationStructure.device!=_record->_context->_device || (destinationAccelerationStructure && destinationAccelerationStructure.device!=_record->_context->_device)) { N48_M4_COMMAND_REFUSE(reason ?: @"M95 invalid refit resources/range"); }
    N48M4ReplaySlot *slot=_slot;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;id encoder=[(id<MTLCommandBuffer>)legacy accelerationStructureCommandEncoder];
        if(!encoder){[legacy n48Fail:@"M102 refit encoder unavailable"];return;}
        n48_m102_as_refit(sourceAccelerationStructure,mapped,destinationAccelerationStructure,scratch,encoder,offset,options,legacy);
        [encoder endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageAccelerationStructure selector:_cmd];
}
- (void)copyAccelerationStructure:(id<MTLAccelerationStructure>)sourceAccelerationStructure toAccelerationStructure:(id<MTLAccelerationStructure>)destinationAccelerationStructure {
    N48_M4_GUARD((void)0);
    [self n48CopyAcceleration:sourceAccelerationStructure destination:destinationAccelerationStructure compact:NO selector:_cmd];
}
- (void)writeCompactedAccelerationStructureSize:(id<MTLAccelerationStructure>)accelerationStructure toBuffer:(MTL4BufferRange)buffer {
    N48_M4_GUARD((void)0);uint64_t offset=0,length=0;
    N48Buffer *destination=n48_m81_buffer_range(buffer,_record->_context->_device,&offset,&length);
    if(!destination || length<8 || offset%8) { N48_M4_COMMAND_REFUSE(@"M95 compacted-size output requires an aligned 8-byte range"); }
    [self n48Acceleration:^(id<MTLAccelerationStructureCommandEncoder> encoder){[encoder writeCompactedAccelerationStructureSize:accelerationStructure toBuffer:(id)destination offset:offset];} selector:_cmd];
}
- (void)copyAndCompactAccelerationStructure:(id<MTLAccelerationStructure>)sourceAccelerationStructure toAccelerationStructure:(id<MTLAccelerationStructure>)destinationAccelerationStructure {
    N48_M4_GUARD((void)0);
    [self n48CopyAcceleration:sourceAccelerationStructure destination:destinationAccelerationStructure compact:YES selector:_cmd];
}

- (void)n48CopyAcceleration:(id)source destination:(id)destination compact:(BOOL)compact selector:(SEL)selector {
    N48M4ReplaySlot *slot=_slot;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;
        id encoder=[(id<MTLCommandBuffer>)legacy accelerationStructureCommandEncoder];
        if(!encoder){[legacy n48Fail:@"M104 copy encoder unavailable"];return;}
        n48_m104_as_copy(source,destination,compact,encoder,legacy);
        [encoder endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageAccelerationStructure selector:selector];
}
