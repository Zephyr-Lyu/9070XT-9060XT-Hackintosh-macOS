/* Metal 265: MTL4MachineLearningCommandEncoder. It encodes nothing into the legacy command buffer: every
 * -dispatchNetworkWithIntermediatesHeap: freezes the pipeline and the argument table's tensors into one N48ML265Job in the
 * record's command list; -[N48M4Context submitRecords:completion:] runs it in the record's order (see n48_ml265.inc). */
API_AVAILABLE(macos(26.0))
@interface N48ML265Encoder : NSObject <MTL4MachineLearningCommandEncoder> {
    N48M4CommandBuffer *_owner; N48M4Record *_record; NSString *_label; n48m4encoder _encoder;
    N48ML265Pipeline *_pipeline; N48M4ArgumentTable *_arguments;
}
- (instancetype)initWithOwner:(N48M4CommandBuffer *)owner record:(N48M4Record *)record;
- (void)n48Fail:(NSString *)reason selector:(SEL)selector;
@end
@implementation N48ML265Encoder
- (instancetype)initWithOwner:(N48M4CommandBuffer *)owner record:(N48M4Record *)record {
    self=[super init]; if(!self) return nil;
    _owner=owner; _record=record; n48m4encoder_init(&_encoder); return self;
}
- (NSString *)label { N48_M4_GUARD(nil); @synchronized(self) { return _label; } }
- (void)setLabel:(NSString *)label { N48_M4_GUARD((void)0); @synchronized(self) { _label=[label copy]; } }
- (id<MTL4CommandBuffer>)commandBuffer { N48_M4_GUARD(nil); return _owner; }
- (void)n48Fail:(NSString *)reason selector:(SEL)selector { [_record fail:reason selector:selector]; }
- (void)setPipelineState:(id<MTL4MachineLearningPipelineState>)pipelineState {
    N48_M4_GUARD((void)0);
    if(pipelineState && (![(id)pipelineState isKindOfClass:[N48ML265Pipeline class]] || pipelineState.device!=_record->_context->_device)) { N48_M4_COMMAND_REFUSE(@"M265 foreign machine-learning pipeline state"); }
    @synchronized(self) { _pipeline=(N48ML265Pipeline *)pipelineState; }
}
- (void)setArgumentTable:(id<MTL4ArgumentTable>)argumentTable {
    N48_M4_GUARD((void)0);
    if(argumentTable && (![(id)argumentTable isKindOfClass:[N48M4ArgumentTable class]] || argumentTable.device!=_record->_context->_device)) { N48_M4_COMMAND_REFUSE(@"M265 foreign argument table"); }
    @synchronized(self) { _arguments=(N48M4ArgumentTable *)argumentTable; }
}
- (void)dispatchNetworkWithIntermediatesHeap:(id<MTLHeap>)heap {
    N48_M4_GUARD((void)0);
    N48ML265Pipeline *pipeline; N48M4ArgumentTable *table;
    @synchronized(self) { pipeline=_pipeline; table=[_arguments n48Snapshot]; }
    if(!pipeline || !table) { N48_M4_COMMAND_REFUSE(@"M265 dispatchNetwork needs a pipeline state and an argument table"); }
    if([table n48Error]) { N48_M4_COMMAND_REFUSE(@"M265 the argument table has a binding error"); }
    NSUInteger nin=pipeline->inputTypes.count,nout=pipeline->outputTypes.count;
    NSMutableArray *inputs=[NSMutableArray array],*outputs=[NSMutableArray array];
    for(NSUInteger i=0;i<nin+nout;i++) {
        id tensor=[table n48Tensor:i];
        if(![tensor isKindOfClass:[N48M104Tensor class]]) { N48_M4_COMMAND_REFUSE(@"M265 an input or output buffer index of the network holds no tensor"); }
        [i<nin?inputs:outputs addObject:tensor];
    }
    N48ML265Job *job=[N48ML265Job new]; job->pipeline=pipeline; job->inputs=inputs; job->outputs=outputs; job->heap=heap;
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { [_record fail:@"M265 dispatchNetwork on an ended encoder" selector:_cmd]; return; }
        [_record->_commands addObject:job];
    } }
}
- (void)endEncoding {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(![_record check:n48m4encoder_close(&_record->_state,&_encoder) selector:_cmd]) { N48_ONCE("Metal 265 endEncoding: invalid encoder state"); }
    } }
}
- (void)insertDebugSignpost:(NSString *)string { N48_M4_GUARD((void)0); (void)string; }
- (void)pushDebugGroup:(NSString *)string { N48_M4_GUARD((void)0); (void)string; }
- (void)popDebugGroup { N48_M4_GUARD((void)0); }
// Barriers and fences: every network run is a full barrier (the job waits for the work before it and is waited for).
- (void)barrierAfterQueueStages:(MTLStages)afterQueueStages beforeStages:(MTLStages)beforeStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions { N48_M4_GUARD((void)0); (void)afterQueueStages;(void)beforeStages;(void)visibilityOptions; }
- (void)barrierAfterStages:(MTLStages)afterStages beforeQueueStages:(MTLStages)beforeQueueStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions { N48_M4_GUARD((void)0); (void)afterStages;(void)beforeQueueStages;(void)visibilityOptions; }
- (void)barrierAfterEncoderStages:(MTLStages)afterEncoderStages beforeEncoderStages:(MTLStages)beforeEncoderStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions { N48_M4_GUARD((void)0); (void)afterEncoderStages;(void)beforeEncoderStages;(void)visibilityOptions; }
- (void)updateFence:(id<MTLFence>)fence afterEncoderStages:(MTLStages)afterEncoderStages { N48_M4_GUARD((void)0); (void)fence;(void)afterEncoderStages; N48_M4_COMMAND_REFUSE(@"M265 fences on a machine-learning encoder are not implemented"); }
- (void)waitForFence:(id<MTLFence>)fence beforeEncoderStages:(MTLStages)beforeEncoderStages { N48_M4_GUARD((void)0); (void)fence;(void)beforeEncoderStages; N48_M4_COMMAND_REFUSE(@"M265 fences on a machine-learning encoder are not implemented"); }
@end
