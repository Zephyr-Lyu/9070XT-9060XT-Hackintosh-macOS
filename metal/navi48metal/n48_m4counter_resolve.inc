- (void)resolveCounterHeap:(id<MTL4CounterHeap>)counterHeap withRange:(NSRange)range intoBuffer:(MTL4BufferRange)bufferRange waitFence:(id<MTLFence>)fenceToWait updateFence:(id<MTLFence>)fenceToUpdate {
    N48_M4_GUARD((void)0);
    @synchronized(self) { if(!_record) { N48_M4_COMMAND_REFUSE(@"M95 counter resolve requires a recording"); } @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!_record || !n48m4cmd_can_record(&_record->_state) || _record->_state.encoder_active) { N48_M4_COMMAND_REFUSE(@"M95 counter resolve requires a recording with no active encoder"); }
        if(![counterHeap isKindOfClass:[N48M81CounterHeap class]] || ((N48M81CounterHeap *)counterHeap)->device!=_context->_device || range.location>counterHeap.count || range.length>counterHeap.count-range.location) { N48_M4_COMMAND_REFUSE(@"M95 invalid counter range/device"); }
        uint64_t offset=0,length=0;N48Buffer *buffer=n48_m81_buffer_range(bufferRange,_context->_device,&offset,&length);
        if(!buffer || offset%8 || range.length>length/8) { N48_M4_COMMAND_REFUSE(@"M95 counter output needs aligned sufficient live buffer range"); }
        for(id fence in @[(id)fenceToWait ?: [NSNull null],(id)fenceToUpdate ?: [NSNull null]])if(fence!=[NSNull null] && (![fence isKindOfClass:[N48Fence class]] || [fence device]!=_context->_device)) { N48_M4_COMMAND_REFUSE(@"M95 invalid counter fence"); }
        [_record->_commands addObject:[^(N48CommandBuffer *legacy){
            id<MTLBlitCommandEncoder> blit=(id)[legacy blitCommandEncoder];
            if(fenceToWait)[blit waitForFence:fenceToWait];
            N48M81CounterHeap *heap=(id)counterHeap;
            [blit resolveCounters:heap->samples inRange:range destinationBuffer:(id)buffer destinationOffset:offset];
            // The SDK makes invalidation immediate on the CPU timeline. Clients
            // must exclude GPU use while invalidating; replay sees that state.
            NSIndexSet *valid=[heap n48Valid];
            for(NSUInteger i=0;i<range.length;i++)if(![valid containsIndex:range.location+i])
                [blit fillBuffer:(id)buffer range:NSMakeRange(offset+i*8,8) value:0];
            if(fenceToUpdate)[blit updateFence:fenceToUpdate];
            [blit endEncoding];
        } copy]];
    } } }
}
