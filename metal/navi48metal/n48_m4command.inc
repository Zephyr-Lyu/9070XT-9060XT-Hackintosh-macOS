// Metal 51: command adapters replay immutable calls into ONE legacy recording in
// commit order. No Vulkan submission or encoder implementation is duplicated.
#include "n48_m4cmd.h"
#include "n48_m4completion.h"
#include "n48_m4blit.h"
#include "n48_m4dispatch.h"
#include "n48_m81_feedback.inc"
#include "n48_m4present.inc"
static const char n48_m4_pool_key;
static NSRecursiveLock *n48_m4_pool_lock(id queue) { return objc_getAssociatedObject(queue, &n48_m4_pool_key); }

API_AVAILABLE(macos(26.0))
@interface N48M4CommandAllocator : NSObject <MTL4CommandAllocator> {
@public n48m4allocator _allocation;
@private id<MTLDevice> _dev; NSString *_lbl;
}
- (instancetype)initWithDevice:(id<MTLDevice>)dev label:(NSString *)label;
@end
@implementation N48M4CommandAllocator
- (instancetype)initWithDevice:(id<MTLDevice>)dev label:(NSString *)label {
    self=[super init]; if(self) { _dev=dev; _lbl=[label copy]; n48m4allocator_init(&_allocation); } return self;
}
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return _dev; }
- (NSString *)label { N48_M4_GUARD(nil); return _lbl; }
- (uint64_t)allocatedSize { N48_M4_GUARD(0); return 0; } // Metal 51: queue owns Vulkan heaps; this allocator owns no command heap bytes.
- (void)reset {
    N48_M4_GUARD((void)0);
    @synchronized(self) { enum n48m4cmd_error e=n48m4allocator_reset(&_allocation); if(e) N48_ONCE("Metal 51 allocator reset refused: %s",n48m4cmd_reason(e)); }
}
@end

@class N48M4Record, N48M4CommandBuffer, N48M4ComputeEncoder;
API_AVAILABLE(macos(26.0))
@interface N48M4Context : NSObject {
@public id<MTLDevice> _device; NSRecursiveLock *_poolLock; dispatch_queue_t _work;
@private N48CommandQueue *_queue; NSMutableArray *_quarantine, *_inflight; NSError *_failure;
}
+ (instancetype)contextForDevice:(id<MTLDevice>)device;
- (N48CommandBuffer *)newLegacyBuffer;
- (void)submitRecords:(NSArray *)records completion:(void (^)(double,double,NSError *))completion;
@end
API_AVAILABLE(macos(26.0))
@interface N48M4Record : NSObject {
@public n48m4cmd _state; N48M4CommandAllocator *_allocator; N48M4Context *_context;
    N48CommandBuffer *_legacy; NSError *_error; NSMutableArray *_commands, *_sets;
}
- (instancetype)initWithContext:(N48M4Context *)context allocator:(N48M4CommandAllocator *)allocator;
- (void)fail:(NSString *)reason selector:(SEL)selector;
- (BOOL)check:(enum n48m4cmd_error)result selector:(SEL)selector;
- (void)complete:(NSError *)error;
@end
API_AVAILABLE(macos(26.0))
static void n48_m81_use_residency(id encoder,N48M4Record *record) {
    if(!record)return;
    for(NSArray *snapshot in record->_sets)for(id allocation in snapshot) {
        if([allocation conformsToProtocol:@protocol(MTLResource)])[(id<MTLComputeCommandEncoder>)encoder useResource:allocation usage:MTLResourceUsageRead|MTLResourceUsageWrite];
        else if([allocation conformsToProtocol:@protocol(MTLHeap)])[(id<MTLComputeCommandEncoder>)encoder useHeap:allocation];
    }
}
@implementation N48M4Context
+ (instancetype)contextForDevice:(id<MTLDevice>)device {
    // Metal 51: weak cache prevents device -> context -> queue -> device cycles.
    // Live queues, buffers and in-flight records retain their shared context.
    static NSMapTable *contexts; static dispatch_once_t once;
    dispatch_once(&once, ^{ contexts=[[NSMapTable alloc] initWithKeyOptions:NSPointerFunctionsWeakMemory|NSPointerFunctionsObjectPointerPersonality valueOptions:NSPointerFunctionsWeakMemory capacity:0]; });
    if(!contexts || !device) return nil;
    @synchronized(contexts) {
        N48M4Context *c=[contexts objectForKey:device];
        if(!c) { c=[N48M4Context new]; if(!c) return nil; c->_device=device; c->_poolLock=[NSRecursiveLock new]; c->_work=dispatch_queue_create("navi48.metal4.record",DISPATCH_QUEUE_SERIAL); c->_quarantine=[NSMutableArray array]; c->_inflight=[NSMutableArray array]; if(!c->_poolLock || !c->_work || !c->_quarantine || !c->_inflight) return nil; [contexts setObject:c forKey:device]; }
        return c;
    }
}
- (N48CommandBuffer *)newLegacyBuffer {
    __block N48CommandBuffer *buffer=nil;
    dispatch_sync(_work, ^{
        [self->_poolLock lock];
        if(!self->_queue) {
            id q=[self->_device newCommandQueue];
            if([q isKindOfClass:[N48CommandQueue class]]) { self->_queue=q; objc_setAssociatedObject(q,&n48_m4_pool_key,self->_poolLock,OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
        }
        if(self->_queue) buffer=[self->_queue commandBuffer];
        [self->_poolLock unlock];
    });
    return buffer;
}
- (void)submitRecords:(NSArray *)records completion:(void (^)(double,double,NSError *))completion {
    // Metal 51: one serial task per batch preserves its array order across app queues.
    dispatch_async(_work, ^{
        dispatch_group_t retired=dispatch_group_create();
        NSObject *aggregate=[NSObject new];
        __block double batchStart=0,batchEnd=0; __block NSError *batchError=nil;
        for(N48M4Record *record in records) {
            @autoreleasepool {
                [self->_poolLock lock];
                N48CommandBuffer *legacy=record->_legacy;
                NSError *contextFailure; @synchronized(self) { contextFailure=self->_failure; }
                NSArray *commands; NSError *failure; NSArray *sets;
                @synchronized(record) { commands=[record->_commands copy]; failure=record->_error ?: contextFailure; sets=[record->_sets copy]; }
                for(NSArray *snapshot in sets) [legacy n48Retain:snapshot];
                if(failure) [legacy n48Fail:failure.localizedDescription];
                else for(id entry265 in commands) {
                    if(![entry265 isKindOfClass:[N48ML265Job class]]) { ((void (^)(N48CommandBuffer *))entry265)(legacy); continue; }
                    // Metal 265: a network run. Everything recorded before it is committed and waited for, the network runs (MPSGraph
                    // commits to its own queue and waits), and what follows goes into a fresh legacy buffer: the record's order holds.
                    if([legacy n48Error]) continue;
                    NSError *splitError=nil; (void)[legacy n48Finish:&splitError];
                    [self->_poolLock unlock];
                    NSString *why=splitError.localizedDescription;
                    if(!why) { [legacy commit]; [legacy waitUntilCompleted]; why=[(id<MTLCommandBuffer>)legacy error].localizedDescription ?: [(N48ML265Job *)entry265 n48Run]; }
                    [self->_poolLock lock];
                    N48CommandBuffer *next=[self->_queue commandBuffer];
                    if(!next) { why=why ?: @"Metal 265: no legacy command buffer after the network run"; }
                    else { legacy=next; @synchronized(record) { record->_legacy=next; } for(NSArray *snapshot in sets) [legacy n48Retain:snapshot]; }
                    if(why) { N48LOG("M265 network run failed: %s",why.UTF8String); if(next)[legacy n48Fail:why]; @synchronized(record) { record->_error=record->_error ?: n48_err(265,why); } if(!next)break; }
                }
                // Finalize on the replay worker: IOSurface writeback changes the
                // shared layout tracker. Next replay starts only after this.
                N48LOG("M95 replay %p BEFORE finalization",(__bridge void *)legacy);
                NSError *finishError=nil; (void)[legacy n48Finish:&finishError];
                N48LOG("M95 replay %p AFTER finalization error=%d",(__bridge void *)legacy,finishError!=nil);
                if(finishError) { [legacy n48Fail:finishError.localizedDescription]; @synchronized(record) { record->_error=record->_error ?: finishError; } }
                @synchronized(self->_inflight) { [self->_inflight addObject:record]; }
                dispatch_group_enter(retired);
                __weak N48M4Record *weakRecord=record;
                [(id<MTLCommandBuffer>)legacy addCompletedHandler:^(id<MTLCommandBuffer> completed) {
                    N48M4Record *finished=weakRecord;
                    NSError *error=completed.error;
                    if(finished) {
                        [finished complete:error];
                        if(error) {
                            @synchronized(self) { self->_failure=self->_failure ?: error; }
                            @synchronized(self->_quarantine) { [self->_quarantine addObject:finished]; }
                        }
                        @synchronized(self->_inflight) { [self->_inflight removeObjectIdenticalTo:finished]; }
                    }
                    @synchronized(aggregate) {
                        double start=completed.GPUStartTime,end=completed.GPUEndTime;
                        if(start>0 && (!batchStart || start<batchStart))batchStart=start;
                        if(end>batchEnd)batchEnd=end;
                        batchError=batchError ?: error ?: (finished ? finished->_error : nil);
                    }
                    dispatch_group_leave(retired);
                }];
                // Pool external synchronization ends before framework commit;
                // callback reclamation never waits on a lock held for a fence.
                [self->_poolLock unlock];
                N48LOG("M95 replay %p BEFORE commit",(__bridge void *)legacy);
                [legacy commit];
                N48LOG("M95 replay %p AFTER commit",(__bridge void *)legacy);
            }
        }
        dispatch_group_notify(retired,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
            if(completion)completion(batchStart,batchEnd,batchError);
        });
    });
}
@end
@implementation N48M4Record
- (instancetype)initWithContext:(N48M4Context *)context allocator:(N48M4CommandAllocator *)allocator {
    self=[super init]; if(!self || !context || !allocator) return nil;
    _context=context; _allocator=allocator; _commands=[NSMutableArray array]; _sets=[NSMutableArray array]; n48m4cmd_init(&_state);
    if(!_commands || !_sets) return nil;
    @synchronized(allocator) { if(n48m4cmd_begin(&allocator->_allocation,&_state)) { _error=n48_m4_error(_cmd,[NSString stringWithUTF8String:n48m4cmd_reason(_state.error)]); return self; } }
    _legacy=[context newLegacyBuffer];
    if(!_legacy) [self fail:@"internal legacy command-buffer creation failed" selector:_cmd];
    return self;
}
- (void)dealloc {
    // Metal 51: unsubmitted recordings release their own pin; submitted records are
    // held by the context's inflight list or conservative failure quarantine.
    @synchronized(_allocator) { if(_state.holds_allocator && !_state.submitted) (void)n48m4cmd_abort(&_state); }
}
- (void)fail:(NSString *)reason selector:(SEL)selector {
    @synchronized(self) { @synchronized(_allocator) { n48m4cmd_fail(&_state,N48M4CMD_UNSUPPORTED); } if(!_error) _error=n48_m4_error(selector,reason); }
}
- (BOOL)check:(enum n48m4cmd_error)result selector:(SEL)selector {
    if(!result) return YES;
    @synchronized(self) { if(!_error) _error=n48_m4_error(selector,[NSString stringWithUTF8String:n48m4cmd_reason(result)]); }
    return NO;
}
- (void)complete:(NSError *)error {
    @synchronized(self) {
        @synchronized(_allocator) { n48m4cmd_complete(&_state,error?N48M4CMD_COMPLETE_UNKNOWN:N48M4CMD_COMPLETE_OK); }
        if(error && !_error) _error=error;
        // Metal 51: success breaks ownership independently of framework handler
        // storage. The context owns inflight tokens and handlers capture them weakly.
        if(!error) _legacy=nil;
    }
}
@end

API_AVAILABLE(macos(26.0))
@interface N48M4CommandBuffer : NSObject <MTL4CommandBuffer> {
@public N48M4Context *_context; N48M4Record *_record;
@private NSString *_label; NSError *_error;
}
- (instancetype)initWithContext:(N48M4Context *)context;
- (void)n48Fail:(NSString *)reason selector:(SEL)selector;
- (N48M4Record *)n48TakeRecord:(N48M4Context *)context snapshots:(NSArray *)snapshots error:(NSError *)error;
@end
API_AVAILABLE(macos(26.0))
@interface N48M4ReplaySlot : NSObject { @public id<MTLBlitCommandEncoder> blit; }
@end
@implementation N48M4ReplaySlot @end
API_AVAILABLE(macos(26.0))
@interface N48M4ComputeEncoder : NSObject <MTL4ComputeCommandEncoder> {
    N48M4CommandBuffer *_owner; N48M4Record *_record; N48M4ReplaySlot *_slot;
    NSString *_label; n48m4encoder _encoder; uint64_t _stages;
    N48ComputePipelineState *_pipeline; N48M4ArgumentTable *_arguments;
    uint32_t _threadgroup104[31];
}
- (instancetype)initWithOwner:(N48M4CommandBuffer *)owner record:(N48M4Record *)record;
- (void)n48Fail:(NSString *)reason selector:(SEL)selector;
- (void)n48Append:(void (^)(N48CommandBuffer *,id<MTLBlitCommandEncoder>))block selector:(SEL)selector;
- (void)n48Append:(void (^)(N48CommandBuffer *,id<MTLBlitCommandEncoder>))block stage:(uint64_t)stage selector:(SEL)selector;
- (void)n48Dispatch:(MTLSize)grid local:(MTLSize)local exact:(BOOL)exact selector:(SEL)selector;
- (BOOL)n48Buffer:(id)buffer;
- (BOOL)n48Texture:(id)texture;
@end

// Metal 51: every unsupported void entry reports once and poisons its recording.
#define N48_M4_COMMAND_REFUSE(reason) do { N48_M4_GUARD((void)0); N48_ONCE("Metal 51 %s refused: %s",sel_getName(_cmd),[(reason) UTF8String]); [self n48Fail:(reason) selector:_cmd]; return; } while(0)
// Metal 51: render implementation is included below after the shared command classes.
API_AVAILABLE(macos(26.0))
static id<MTL4RenderCommandEncoder> n48_m4_new_render(N48M4CommandBuffer *owner,N48M4Record *record,MTL4RenderPassDescriptor *descriptor,NSString **reason);
#include "n48_ml265_encoder.inc"   // Metal 265
@implementation N48M4CommandBuffer
- (instancetype)initWithContext:(N48M4Context *)context { self=[super init]; if(!self || !context) return nil; _context=context; return self; }
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return _context->_device; }
- (NSString *)label { N48_M4_GUARD(nil); @synchronized(self) { return _label; } }
- (void)setLabel:(NSString *)label { N48_M4_GUARD((void)0); @synchronized(self) { _label=[label copy]; } }
- (void)n48Fail:(NSString *)reason selector:(SEL)selector {
    @synchronized(self) { if(_record) [_record fail:reason selector:selector]; else if(!_error) _error=n48_m4_error(selector,reason); }
}
- (void)beginCommandBufferWithAllocator:(id<MTL4CommandAllocator>)allocator {
    N48_M4_GUARD((void)0);
    [self beginCommandBufferWithAllocator:allocator options:[MTL4CommandBufferOptions new]];
}
- (void)beginCommandBufferWithAllocator:(id<MTL4CommandAllocator>)allocator options:(MTL4CommandBufferOptions *)options {
    N48_M4_GUARD((void)0);
    @synchronized(self) {
        if(_error || ![allocator isKindOfClass:[N48M4CommandAllocator class]] || allocator.device!=_context->_device || options.logState) {
            N48_M4_COMMAND_REFUSE(@"invalid allocator/device, previous failure, or unsupported options.logState");
        }
        if(_record) { @synchronized(_record) { @synchronized(_record->_allocator) {
            if(!n48m4cmd_can_rebegin(&_record->_state)) { N48_M4_COMMAND_REFUSE(@"begin requires an idle buffer or a previously committed recording"); }
        } } }
        _record=[[N48M4Record alloc] initWithContext:_context allocator:(N48M4CommandAllocator *)allocator];
        if(!_record) { N48_M4_COMMAND_REFUSE(@"command recording allocation failed"); }
        if(_record->_error) N48_ONCE("Metal 51 begin failed: %s",_record->_error.localizedDescription.UTF8String);
        if(_label) [(id<MTLCommandBuffer>)_record->_legacy setLabel:_label];
    }
}
- (void)endCommandBuffer {
    N48_M4_GUARD((void)0);
    @synchronized(self) {
        if(!_record) { N48_M4_COMMAND_REFUSE(@"end without begin"); }
        @synchronized(_record) { @synchronized(_record->_allocator) {
            if(![_record check:n48m4cmd_end(&_record->_state) selector:_cmd]) N48_ONCE("Metal 51 endCommandBuffer: invalid recording state");
        } }
    }
}
- (id<MTL4ComputeCommandEncoder>)computeCommandEncoder {
    N48_M4_GUARD(nil);
    @synchronized(self) {
        if(!_record) { [self n48Fail:@"encoder creation without begin" selector:_cmd]; N48_ONCE("Metal 51 computeCommandEncoder without begin"); return nil; }
        @synchronized(_record) { @synchronized(_record->_allocator) {
            if(![_record check:n48m4cmd_encoder_begin(&_record->_state) selector:_cmd]) { N48_ONCE("Metal 51 computeCommandEncoder: invalid recording state"); return nil; }
        } }
        N48M4ComputeEncoder *encoder=[[N48M4ComputeEncoder alloc] initWithOwner:self record:_record];
        if(!encoder) {
            @synchronized(_record) { @synchronized(_record->_allocator) { (void)n48m4cmd_encoder_end(&_record->_state); } }
            [_record fail:@"compute encoder allocation failed" selector:_cmd]; N48_ONCE("Metal 51 compute encoder allocation failed");
        }
        return encoder;
    }
}
- (id<MTL4RenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTL4RenderPassDescriptor *)descriptor {
    N48_M4_GUARD(nil); return [self renderCommandEncoderWithDescriptor:descriptor options:MTL4RenderEncoderOptionNone];
}
- (id<MTL4RenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTL4RenderPassDescriptor *)descriptor options:(MTL4RenderEncoderOptions)options {
    N48_M4_GUARD(nil);
    @synchronized(self) {
        if(options || !_record) { [self n48Fail:@"render requires an active recording; suspend/resume is unsupported" selector:_cmd]; N48_M4_REFUSE(NULL,@"render requires an active recording; suspend/resume is unsupported",nil); }
        @synchronized(_record) { @synchronized(_record->_allocator) {
            if(![_record check:n48m4cmd_encoder_begin(&_record->_state) selector:_cmd]) { N48_ONCE("Metal 51 render encoder: invalid recording state"); return nil; }
            NSString *reason=nil;
            id<MTL4RenderCommandEncoder> encoder=n48_m4_new_render(self,_record,descriptor,&reason);
            if(!encoder) { (void)n48m4cmd_encoder_end(&_record->_state); [_record fail:reason ?: @"render encoder allocation failed" selector:_cmd]; N48_ONCE("Metal 51 render encoder refused: %s",reason.UTF8String); }
            return encoder;
        } }
    }
}
- (id<MTL4MachineLearningCommandEncoder>)machineLearningCommandEncoder {
    N48_M4_GUARD(nil);
    if(!n48ml265_on()) { [self n48Fail:@"machine-learning encoding is not implemented" selector:_cmd]; N48_M4_REFUSE(NULL,@"machine-learning encoding is not implemented",nil); }
    @synchronized(self) {   // Metal 265
        if(!_record) { [self n48Fail:@"encoder creation without begin" selector:_cmd]; N48_ONCE("Metal 265 machineLearningCommandEncoder without begin"); return nil; }
        @synchronized(_record) { @synchronized(_record->_allocator) {
            if(![_record check:n48m4cmd_encoder_begin(&_record->_state) selector:_cmd]) { N48_ONCE("Metal 265 machineLearningCommandEncoder: invalid recording state"); return nil; }
        } }
        N48ML265Encoder *encoder=[[N48ML265Encoder alloc] initWithOwner:self record:_record];
        if(!encoder) {
            @synchronized(_record) { @synchronized(_record->_allocator) { (void)n48m4cmd_encoder_end(&_record->_state); } }
            [_record fail:@"machine-learning encoder allocation failed" selector:_cmd];
        }
        return encoder;
    }
}
- (void)useResidencySet:(id<MTLResidencySet>)residencySet {
    N48_M4_GUARD((void)0);
    @synchronized(self) {
        if(!_record || ![residencySet isKindOfClass:[N48M4ResidencySet class]] || residencySet.device!=_context->_device) { N48_M4_COMMAND_REFUSE(@"invalid residency set or no recording"); }
        @synchronized(_record) { @synchronized(_record->_allocator) {
            if(!n48m4cmd_can_record(&_record->_state)) { N48_M4_COMMAND_REFUSE(@"residency set requires active recording"); }
            [_record->_sets addObject:[(N48M4ResidencySet *)residencySet n48CommittedSnapshot]];
        } }
    }
}
- (void)useResidencySets:(const id<MTLResidencySet> [])residencySets count:(NSUInteger)count {
    N48_M4_GUARD((void)0); if(count&&!residencySets) { N48_M4_COMMAND_REFUSE(@"null residency-set array"); }
    for(NSUInteger i=0;i<count;i++) [self useResidencySet:residencySets[i]];
}
- (void)pushDebugGroup:(NSString *)string { N48_M4_GUARD((void)0); (void)string; } // Metal 51: optional diagnostic metadata, no GPU effect.
- (void)popDebugGroup { N48_M4_GUARD((void)0); }
- (void)writeTimestampIntoHeap:(id<MTL4CounterHeap>)counterHeap atIndex:(NSUInteger)index {
    N48_M4_GUARD((void)0);
    @synchronized(self) { if(!_record) { N48_M4_COMMAND_REFUSE(@"M81 timestamp needs an active recording"); }
        @synchronized(_record) { @synchronized(_record->_allocator) {
            if(!n48m4cmd_can_record(&_record->_state) || _record->_state.encoder_active || ![counterHeap isKindOfClass:[N48M81CounterHeap class]] || ![(N48M81CounterHeap *)counterHeap mark:index device:_context->_device]) { N48_M4_COMMAND_REFUSE(@"M81 timestamp needs no active encoder, same-device heap and valid index"); }
            id<MTLCounterSampleBuffer> samples=((N48M81CounterHeap *)counterHeap)->samples;
            [_record->_commands addObject:[^(N48CommandBuffer *legacy){
                id<MTLBlitCommandEncoder> blit=(id)[legacy blitCommandEncoder];
                [(N48M81CounterHeap *)counterHeap n48MarkWritten:index];[blit sampleCountersInBuffer:samples atSampleIndex:index withBarrier:YES];[blit endEncoding];
            } copy]];
        } }
    }
}
#include "n48_m4counter_resolve.inc"
- (N48M4Record *)n48TakeRecord:(N48M4Context *)context snapshots:(NSArray *)snapshots error:(NSError *)error {
    @synchronized(self) {
        if(context!=_context || !_record) { [self n48Fail:@"commit has no recording or a different device" selector:_cmd]; return nil; }
        N48M4Record *record=_record;
        @synchronized(record) { @synchronized(record->_allocator) {
            if(error) [record fail:error.localizedDescription selector:_cmd];
            if(![record check:n48m4cmd_commit(&record->_state) selector:_cmd]) {
                // Metal 51: no submission took place; preserve sticky error in the
                // legacy error path, then release only this unsubmitted pin.
                if(!record->_state.submitted) { [record->_legacy n48Fail:record->_error.localizedDescription]; n48m4cmd_abort(&record->_state); }
                N48_ONCE("Metal 51 commit refused: %s",record->_error.localizedDescription.UTF8String); return nil;
            }
            [record->_sets addObjectsFromArray:snapshots];
            return record;
        } }
    }
}
@end

// Metal 51: translate metadata into pure validation inputs before replaying the
// existing blit selectors. Only object ownership and message dispatch live here.
static n48m4blit_tex n48_m4_texture_info(N48Texture *t) {
    MTLTextureType type=t.textureType;
    int dimension=type==MTLTextureType3D?3:(type==MTLTextureType1D||type==MTLTextureType1DArray?1:2);
    return (n48m4blit_tex){ t.width,t.height,t.depth,t.mipmapLevelCount,[t n48Layers],[t bytesPerPixel],[t n48Samples],t.pixelFormat,(uint64_t)(uintptr_t)(__bridge void *)[t n48Base],dimension };
}
static n48m4blit_xyz n48_m4_origin(MTLOrigin o) { return (n48m4blit_xyz){o.x,o.y,o.z}; }
static n48m4blit_xyz n48_m4_size(MTLSize s) { return (n48m4blit_xyz){s.width,s.height,s.depth}; }
@implementation N48M4ComputeEncoder
- (instancetype)initWithOwner:(N48M4CommandBuffer *)owner record:(N48M4Record *)record {
    self=[super init]; if(!self) return nil;
    _owner=owner; _record=record; _slot=[N48M4ReplaySlot new]; n48m4encoder_init(&_encoder);
    if(!_slot) return nil;
    N48M4ReplaySlot *slot=_slot;
    @synchronized(record) { [record->_commands addObject:[^(N48CommandBuffer *legacy) {
        if([legacy n48Error]) return;
        slot->blit=(id<MTLBlitCommandEncoder>)[legacy blitCommandEncoder];
        if(!slot->blit) [legacy n48Fail:@"Metal 51: legacy blit encoder creation failed"];
    } copy]]; }
    return self;
}
- (NSString *)label { N48_M4_GUARD(nil); @synchronized(self) { return _label; } }
- (void)setLabel:(NSString *)label { N48_M4_GUARD((void)0); @synchronized(self) { _label=[label copy]; } }
- (id<MTL4CommandBuffer>)commandBuffer { N48_M4_GUARD(nil); return _owner; }
- (MTLStages)stages {
    _Static_assert((uint64_t)MTLStageDispatch == N48M4DISPATCH_DISPATCH_STAGE && (uint64_t)MTLStageBlit == N48M4DISPATCH_BLIT_STAGE, "Metal 51: compute stage masks match the SDK");
    _Static_assert(MTL4VisibilityOptionNone == 0 && MTL4VisibilityOptionDevice == 1 && MTL4VisibilityOptionResourceAlias == 2, "Metal 51: visibility masks match the pure barrier validator");
    N48_M4_GUARD(0); @synchronized(_record) { return (MTLStages)_stages; }
}
- (void)n48Fail:(NSString *)reason selector:(SEL)selector { [_record fail:reason selector:selector]; }
- (BOOL)n48Buffer:(id)buffer { return [buffer isKindOfClass:[N48Buffer class]] && [buffer device]==_record->_context->_device; }
- (BOOL)n48Texture:(id)texture {
    // Metal 51: external image aliases and optional DS transfer usage need a
    // stronger proof than object identity. Restrict this adapter to owned colour
    // images in the existing uncompressed format table, with known transfer usage.
    return [texture isKindOfClass:[N48Texture class]] && [texture device]==_record->_context->_device &&
        ([(N48Texture *)texture n48OwnMemory] || [(N48Texture *)texture n48IsIOS]) && ![(N48Texture *)texture n48IsBC] && n48_fmt([texture pixelFormat])!=NULL;
}
- (void)n48Append:(void (^)(N48CommandBuffer *,id<MTLBlitCommandEncoder>))block selector:(SEL)selector {
    [self n48Append:block stage:MTLStageBlit selector:selector];
}
- (void)n48Append:(void (^)(N48CommandBuffer *,id<MTLBlitCommandEncoder>))block stage:(uint64_t)stage selector:(SEL)selector {
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { [_record fail:@"encoder is ended or command recording is invalid" selector:selector]; N48_ONCE("Metal 51: operation on an ended/invalid encoder refused"); return; }
        N48M4ReplaySlot *slot=_slot;
        [_record->_commands addObject:[^(N48CommandBuffer *legacy) { if(![legacy n48Error]) block(legacy,slot->blit); } copy]];
        _stages=stage==MTLStageAccelerationStructure ? _stages|stage : n48m4dispatch_stages_add(_stages,stage);
    } }
}
- (void)n48Dispatch:(MTLSize)grid local:(MTLSize)local exact:(BOOL)exact selector:(SEL)selector {
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) {
            [_record fail:@"dispatch requires an active encoder" selector:selector]; N48_ONCE("Metal 51: dispatch on an ended/invalid encoder refused"); return;
        }
        // Metal 51: freeze the published real pipeline now. A placeholder cannot
        // silently skip work or turn into different metadata before deferred replay.
        N48ComputePipelineState *pipeline=[self n48MemoryPipeline104];
        if(!pipeline || [pipeline noop] || [(id<MTLComputePipelineState>)pipeline device]!=_record->_context->_device) {
            [_record fail:@"dispatch requires a real, same-device compute pipeline; placeholder/no-op pipelines are refused" selector:selector]; N48_ONCE("Metal 51: missing or placeholder compute pipeline refused"); return;
        }
        uint64_t gridSize[3]={grid.width,grid.height,grid.depth},localSize[3]={local.width,local.height,local.depth};
        enum n48m4dispatch_error result=n48m4dispatch_check(gridSize,localSize,[pipeline nominalLocal],N48R.lim.maxComputeWorkGroupSize,N48R.lim.maxComputeWorkGroupCount,N48R.lim.maxComputeWorkGroupInvocations,[pipeline mode],exact);
        if(result!=N48M4DISPATCH_OK) {
            [_record fail:[NSString stringWithUTF8String:n48m4dispatch_reason(result)] selector:selector]; N48_ONCE("Metal 51 compute dispatch refused: %s",n48m4dispatch_reason(result)); return;
        }
        N48M4ArgumentTable *arguments=[_arguments n48Snapshot];
        NSError *bindingError=[arguments n48Error];
        if((_arguments && !arguments) || bindingError) {
            [_record fail:bindingError.localizedDescription ?: @"argument table snapshot allocation failed" selector:selector]; N48_ONCE("Metal 51: invalid compute argument table refused"); return;
        }
        BOOL work=n48m4dispatch_has_work(gridSize);
        N48M4ReplaySlot *slot=_slot; __weak N48M4Record *residentRecord=_record;
        [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) {
            if(!work) return;
            // Metal 51: close each native encoder before changing kind. Each
            // dispatch gets its captured table via the existing state setters.
            [blit endEncoding]; slot->blit=nil;
            if([legacy n48Error]) return;
            id<MTLComputeCommandEncoder> compute=(id<MTLComputeCommandEncoder>)[legacy computeCommandEncoder];
            if(!compute) { [legacy n48Fail:@"Metal 51: legacy compute encoder creation failed"]; return; }
            n48_m81_use_residency(compute,residentRecord);
            [compute setComputePipelineState:(id<MTLComputePipelineState>)pipeline];
            BOOL applied=!arguments || [arguments n48ApplyCompute:(N48ComputeEncoder *)compute commandBuffer:legacy];
            if(applied && ![legacy n48Error]) {
                if(exact) [compute dispatchThreads:grid threadsPerThreadgroup:local];
                else [compute dispatchThreadgroups:grid threadsPerThreadgroup:local];
            }
            [compute endEncoding];
            if(![legacy n48Error]) {
                slot->blit=(id<MTLBlitCommandEncoder>)[legacy blitCommandEncoder];
                if(!slot->blit) [legacy n48Fail:@"Metal 51: legacy blit encoder restart failed"];
            }
        } stage:work?MTLStageDispatch:0 selector:selector];
    } }
}
- (void)endEncoding {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(![_record check:n48m4encoder_close(&_record->_state,&_encoder) selector:_cmd]) { N48_ONCE("Metal 51 endEncoding: invalid encoder state"); }
        N48M4ReplaySlot *slot=_slot;
        [_record->_commands addObject:[^(N48CommandBuffer *legacy) { (void)legacy; [slot->blit endEncoding]; slot->blit=nil; } copy]];
    } }
}
- (void)insertDebugSignpost:(NSString *)string { N48_M4_GUARD((void)0); (void)string; }
- (void)pushDebugGroup:(NSString *)string { N48_M4_GUARD((void)0); (void)string; }
- (void)popDebugGroup { N48_M4_GUARD((void)0); }
- (void)barrierAfterQueueStages:(MTLStages)afterQueueStages beforeStages:(MTLStages)beforeStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions {
    N48_M4_GUARD((void)0); (void)afterQueueStages;(void)beforeStages;
    if(!n48m4blit_barrier(visibilityOptions)) { N48_M4_COMMAND_REFUSE(@"resource-alias visibility is not implemented"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy;(void)blit; } stage:0 selector:_cmd];
    // Metal 51: every forwarded blit and preceding encoder ends with a full barrier.
}
- (void)barrierAfterStages:(MTLStages)afterStages beforeQueueStages:(MTLStages)beforeQueueStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions {
    N48_M4_GUARD((void)0); (void)afterStages;(void)beforeQueueStages;
    if(!n48m4blit_barrier(visibilityOptions)) { N48_M4_COMMAND_REFUSE(@"resource-alias visibility is not implemented"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy;(void)blit; } stage:0 selector:_cmd];
}
- (void)barrierAfterEncoderStages:(MTLStages)afterEncoderStages beforeEncoderStages:(MTLStages)beforeEncoderStages visibilityOptions:(MTL4VisibilityOptions)visibilityOptions {
    N48_M4_GUARD((void)0);
    if(!n48m4blit_encoder_stages(afterEncoderStages,beforeEncoderStages) || !n48m4blit_barrier(visibilityOptions)) { N48_M4_COMMAND_REFUSE(@"unsupported encoder stages or resource-alias visibility"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy;(void)blit; } stage:0 selector:_cmd];
}
- (void)updateFence:(id<MTLFence>)fence afterEncoderStages:(MTLStages)afterEncoderStages {
    N48_M4_GUARD((void)0);
    if(![fence isKindOfClass:[N48Fence class]] || fence.device!=_record->_context->_device || !n48m4blit_encoder_stages(afterEncoderStages,0)) { N48_M4_COMMAND_REFUSE(@"unsupported fence or encoder stages"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { [legacy n48Retain:fence]; [blit updateFence:fence]; } stage:0 selector:_cmd];
}
- (void)waitForFence:(id<MTLFence>)fence beforeEncoderStages:(MTLStages)beforeEncoderStages {
    N48_M4_GUARD((void)0);
    if(![fence isKindOfClass:[N48Fence class]] || fence.device!=_record->_context->_device || !n48m4blit_encoder_stages(0,beforeEncoderStages)) { N48_M4_COMMAND_REFUSE(@"unsupported fence or encoder stages"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { [legacy n48Retain:fence]; [blit waitForFence:fence]; } stage:0 selector:_cmd];
}
- (void)copyFromBuffer:(id<MTLBuffer>)sourceBuffer sourceOffset:(NSUInteger)sourceOffset toBuffer:(id<MTLBuffer>)destinationBuffer destinationOffset:(NSUInteger)destinationOffset size:(NSUInteger)size {
    N48_M4_GUARD((void)0);
    if(![self n48Buffer:sourceBuffer]||![self n48Buffer:destinationBuffer]||!n48m4blit_copy(sourceBuffer.length,sourceOffset,destinationBuffer.length,destinationOffset,size,sourceBuffer==destinationBuffer)) { N48_M4_COMMAND_REFUSE(@"invalid, overlapping, or out-of-range buffer copy"); }
    if(([(N48Buffer *)sourceBuffer n48Imported]||[(N48Buffer *)destinationBuffer n48Imported]) && !n48m4blit_host_disjoint((uint64_t)(uintptr_t)sourceBuffer.contents,sourceOffset,(uint64_t)(uintptr_t)destinationBuffer.contents,destinationOffset,size)) { N48_M4_COMMAND_REFUSE(@"imported buffer backing ranges overlap or cannot be proven disjoint"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy; if(size) [blit copyFromBuffer:sourceBuffer sourceOffset:sourceOffset toBuffer:destinationBuffer destinationOffset:destinationOffset size:size]; } stage:size?MTLStageBlit:0 selector:_cmd];
}
- (void)fillBuffer:(id<MTLBuffer>)buffer range:(NSRange)range value:(uint8_t)value {
    N48_M4_GUARD((void)0);
    if(![self n48Buffer:buffer]||!n48m4blit_fill(buffer.length,range.location,range.length)) { N48_M4_COMMAND_REFUSE(@"fill requires a nonempty in-range 4-byte-aligned range on this backend"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy; [blit fillBuffer:buffer range:range value:value]; } selector:_cmd];
}
- (void)copyFromTexture:(id<MTLTexture>)sourceTexture sourceSlice:(NSUInteger)sourceSlice sourceLevel:(NSUInteger)sourceLevel sourceOrigin:(MTLOrigin)sourceOrigin sourceSize:(MTLSize)sourceSize toTexture:(id<MTLTexture>)destinationTexture destinationSlice:(NSUInteger)destinationSlice destinationLevel:(NSUInteger)destinationLevel destinationOrigin:(MTLOrigin)destinationOrigin {
    N48_M4_GUARD((void)0);
    if(![self n48Texture:sourceTexture]||![self n48Texture:destinationTexture]||!n48m4blit_texture_copy(n48_m4_texture_info((N48Texture *)sourceTexture),sourceLevel,sourceSlice,n48_m4_origin(sourceOrigin),n48_m4_texture_info((N48Texture *)destinationTexture),destinationLevel,destinationSlice,n48_m4_origin(destinationOrigin),n48_m4_size(sourceSize))) { N48_M4_COMMAND_REFUSE(@"texture copy formats, samples, regions, or distinct image owners are invalid"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy; [blit copyFromTexture:sourceTexture sourceSlice:sourceSlice sourceLevel:sourceLevel sourceOrigin:sourceOrigin sourceSize:sourceSize toTexture:destinationTexture destinationSlice:destinationSlice destinationLevel:destinationLevel destinationOrigin:destinationOrigin]; } selector:_cmd];
}
- (void)copyFromTexture:(id<MTLTexture>)sourceTexture sourceSlice:(NSUInteger)sourceSlice sourceLevel:(NSUInteger)sourceLevel toTexture:(id<MTLTexture>)destinationTexture destinationSlice:(NSUInteger)destinationSlice destinationLevel:(NSUInteger)destinationLevel sliceCount:(NSUInteger)sliceCount levelCount:(NSUInteger)levelCount {
    N48_M4_GUARD((void)0);
    if(![self n48Texture:sourceTexture]||![self n48Texture:destinationTexture]) { N48_M4_COMMAND_REFUSE(@"invalid textures or device"); }
    n48m4blit_tex src=n48_m4_texture_info((N48Texture *)sourceTexture),dst=n48_m4_texture_info((N48Texture *)destinationTexture);
    if(!n48m4blit_surfaces(src,sourceLevel,sourceSlice,dst,destinationLevel,destinationSlice,levelCount,sliceCount)) { N48_M4_COMMAND_REFUSE(@"invalid whole-surface copy ranges or formats"); }
    for(NSUInteger l=0;l<levelCount;l++) for(NSUInteger s=0;s<sliceCount;s++) {
        n48m4blit_surface surface;
        if(!n48m4blit_surface_at(sourceLevel,sourceSlice,destinationLevel,destinationSlice,l,s,&surface)) { N48_M4_COMMAND_REFUSE(@"surface index overflow"); }
        n48m4blit_xyz size=n48m4blit_size(src,surface.source_level);
        [self copyFromTexture:sourceTexture sourceSlice:surface.source_slice sourceLevel:surface.source_level sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(size.x,size.y,size.z) toTexture:destinationTexture destinationSlice:surface.destination_slice destinationLevel:surface.destination_level destinationOrigin:MTLOriginMake(0,0,0)];
    }
}
- (void)copyFromTexture:(id<MTLTexture>)sourceTexture toTexture:(id<MTLTexture>)destinationTexture {
    N48_M4_GUARD((void)0); n48m4blit_whole p;
    if(![self n48Texture:sourceTexture]||![self n48Texture:destinationTexture]||!n48m4blit_whole_plan(n48_m4_texture_info((N48Texture *)sourceTexture),n48_m4_texture_info((N48Texture *)destinationTexture),&p)) { N48_M4_COMMAND_REFUSE(@"no compatible whole texture surfaces to copy"); }
    if(sourceTexture.textureType==MTLTextureTypeCube || sourceTexture.textureType==MTLTextureTypeCubeArray || destinationTexture.textureType==MTLTextureTypeCube || destinationTexture.textureType==MTLTextureTypeCubeArray) { N48_M4_COMMAND_REFUSE(@"whole cube-copy slice semantics require explicit sliceCount and levelCount"); }
    [self copyFromTexture:sourceTexture sourceSlice:0 sourceLevel:p.source_level toTexture:destinationTexture destinationSlice:0 destinationLevel:p.destination_level sliceCount:p.slices levelCount:p.levels];
}
- (void)copyFromTexture:(id<MTLTexture>)sourceTexture sourceSlice:(NSUInteger)sourceSlice sourceLevel:(NSUInteger)sourceLevel sourceOrigin:(MTLOrigin)sourceOrigin sourceSize:(MTLSize)sourceSize toBuffer:(id<MTLBuffer>)destinationBuffer destinationOffset:(NSUInteger)destinationOffset destinationBytesPerRow:(NSUInteger)destinationBytesPerRow destinationBytesPerImage:(NSUInteger)destinationBytesPerImage {
    N48_M4_GUARD((void)0);
    if(![self n48Texture:sourceTexture]||![self n48Buffer:destinationBuffer]||![(N48Texture *)sourceTexture n48CopyAspect]||!n48m4blit_buffer_texture(n48_m4_texture_info((N48Texture *)sourceTexture),sourceLevel,sourceSlice,n48_m4_origin(sourceOrigin),n48_m4_size(sourceSize),destinationBuffer.length,destinationOffset,destinationBytesPerRow,destinationBytesPerImage)) { N48_M4_COMMAND_REFUSE(@"invalid texture-to-buffer range, format, pitch, or alignment"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy; [blit copyFromTexture:sourceTexture sourceSlice:sourceSlice sourceLevel:sourceLevel sourceOrigin:sourceOrigin sourceSize:sourceSize toBuffer:destinationBuffer destinationOffset:destinationOffset destinationBytesPerRow:destinationBytesPerRow destinationBytesPerImage:destinationBytesPerImage]; } selector:_cmd];
}
- (void)copyFromTexture:(id<MTLTexture>)sourceTexture sourceSlice:(NSUInteger)sourceSlice sourceLevel:(NSUInteger)sourceLevel sourceOrigin:(MTLOrigin)sourceOrigin sourceSize:(MTLSize)sourceSize toBuffer:(id<MTLBuffer>)destinationBuffer destinationOffset:(NSUInteger)destinationOffset destinationBytesPerRow:(NSUInteger)destinationBytesPerRow destinationBytesPerImage:(NSUInteger)destinationBytesPerImage options:(MTLBlitOption)options {
    N48_M4_GUARD((void)0); if(options) { N48_M4_COMMAND_REFUSE(@"nondefault blit options are not implemented"); }
    [self copyFromTexture:sourceTexture sourceSlice:sourceSlice sourceLevel:sourceLevel sourceOrigin:sourceOrigin sourceSize:sourceSize toBuffer:destinationBuffer destinationOffset:destinationOffset destinationBytesPerRow:destinationBytesPerRow destinationBytesPerImage:destinationBytesPerImage];
}
- (void)copyFromBuffer:(id<MTLBuffer>)sourceBuffer sourceOffset:(NSUInteger)sourceOffset sourceBytesPerRow:(NSUInteger)sourceBytesPerRow sourceBytesPerImage:(NSUInteger)sourceBytesPerImage sourceSize:(MTLSize)sourceSize toTexture:(id<MTLTexture>)destinationTexture destinationSlice:(NSUInteger)destinationSlice destinationLevel:(NSUInteger)destinationLevel destinationOrigin:(MTLOrigin)destinationOrigin {
    N48_M4_GUARD((void)0);
    if(![self n48Buffer:sourceBuffer]||![self n48Texture:destinationTexture]||![(N48Texture *)destinationTexture n48CopyAspect]||!n48m4blit_buffer_texture(n48_m4_texture_info((N48Texture *)destinationTexture),destinationLevel,destinationSlice,n48_m4_origin(destinationOrigin),n48_m4_size(sourceSize),sourceBuffer.length,sourceOffset,sourceBytesPerRow,sourceBytesPerImage)) { N48_M4_COMMAND_REFUSE(@"invalid buffer-to-texture range, format, pitch, or alignment"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy; [blit copyFromBuffer:sourceBuffer sourceOffset:sourceOffset sourceBytesPerRow:sourceBytesPerRow sourceBytesPerImage:sourceBytesPerImage sourceSize:sourceSize toTexture:destinationTexture destinationSlice:destinationSlice destinationLevel:destinationLevel destinationOrigin:destinationOrigin]; } selector:_cmd];
}
- (void)copyFromBuffer:(id<MTLBuffer>)sourceBuffer sourceOffset:(NSUInteger)sourceOffset sourceBytesPerRow:(NSUInteger)sourceBytesPerRow sourceBytesPerImage:(NSUInteger)sourceBytesPerImage sourceSize:(MTLSize)sourceSize toTexture:(id<MTLTexture>)destinationTexture destinationSlice:(NSUInteger)destinationSlice destinationLevel:(NSUInteger)destinationLevel destinationOrigin:(MTLOrigin)destinationOrigin options:(MTLBlitOption)options {
    N48_M4_GUARD((void)0); if(options) { N48_M4_COMMAND_REFUSE(@"nondefault blit options are not implemented"); }
    [self copyFromBuffer:sourceBuffer sourceOffset:sourceOffset sourceBytesPerRow:sourceBytesPerRow sourceBytesPerImage:sourceBytesPerImage sourceSize:sourceSize toTexture:destinationTexture destinationSlice:destinationSlice destinationLevel:destinationLevel destinationOrigin:destinationOrigin];
}
- (void)generateMipmapsForTexture:(id<MTLTexture>)texture {
    N48_M4_GUARD((void)0);
    if(![self n48Texture:texture] || [(N48Texture *)texture n48Base]!=(id)texture || [(N48Texture *)texture n48IsDS] || texture.sampleCount!=1) { N48_M4_COMMAND_REFUSE(@"mip generation requires a root, single-sample colour texture"); }
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit) { (void)legacy; [blit generateMipmapsForTexture:texture]; } stage:texture.mipmapLevelCount>1?MTLStageBlit:0 selector:_cmd];
}
// Metal 51: state setters are local; each consuming dispatch freezes its complete
// state and replays through a temporary legacy encoder, sharing its backend path.
- (void)setComputePipelineState:(id<MTLComputePipelineState>)state {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { N48_M4_COMMAND_REFUSE(@"pipeline setter requires an active encoder"); }
        // Metal 51: unwrap only our inspected facade class; arbitrary objects
        // cannot inject a native pipeline by implementing a look-alike selector.
        N48ComputePipelineState *legacy=[state isKindOfClass:[N48M4ComputePipelineState class]] ? [(N48M4ComputePipelineState *)state n48M4LegacyComputePipeline] : ([state isKindOfClass:[N48ComputePipelineState class]] ? (N48ComputePipelineState *)state : nil);
        if(!legacy || [(id<MTLComputePipelineState>)legacy device]!=_record->_context->_device) { N48_M4_COMMAND_REFUSE(@"invalid compute pipeline class or device"); }
        _pipeline=legacy;
    } }
}
- (N48ComputePipelineState *)n48MemoryPipeline104 {
    NSError *error=nil;N48ComputePipelineState *p=n48_m104_tg_pipeline([_pipeline n48Real] ?: _pipeline,_threadgroup104,&error);
    if(!p && error)[self n48Fail:error.localizedDescription selector:_cmd];return p;
}
- (void)setThreadgroupMemoryLength:(NSUInteger)length atIndex:(NSUInteger)index {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { N48_M4_COMMAND_REFUSE(@"threadgroup memory setter requires an active encoder"); }
        if(!n48m104_threadgroup_set(length,index,N48R.lim.maxComputeSharedMemorySize)) { N48_M4_COMMAND_REFUSE(@"M104 threadgroup length must be a multiple of 16 within device limits at index 0..30"); }
        _threadgroup104[index]=(uint32_t)length;
    } }
}
- (void)setImageblockWidth:(NSUInteger)width height:(NSUInteger)height {
    (void)width; (void)height; N48_M4_COMMAND_REFUSE(@"imageblock tile memory has no legacy implementation");
}
- (void)dispatchThreads:(MTLSize)threadsPerGrid threadsPerThreadgroup:(MTLSize)threadsPerThreadgroup {
    N48_M4_GUARD((void)0); [self n48Dispatch:threadsPerGrid local:threadsPerThreadgroup exact:YES selector:_cmd];
}
- (void)dispatchThreadgroups:(MTLSize)threadgroupsPerGrid threadsPerThreadgroup:(MTLSize)threadsPerThreadgroup {
    N48_M4_GUARD((void)0); [self n48Dispatch:threadgroupsPerGrid local:threadsPerThreadgroup exact:NO selector:_cmd];
}
- (void)dispatchThreadgroupsWithIndirectBuffer:(MTLGPUAddress)indirectBuffer threadsPerThreadgroup:(MTLSize)threadsPerThreadgroup {
    N48_M4_GUARD((void)0);uint64_t offset=0;
    N48Buffer *buffer=[[N48M4Registry shared] bufferAtAddress:indirectBuffer length:sizeof(MTLDispatchThreadgroupsIndirectArguments) device:_record->_context->_device offset:&offset];
    N48ComputePipelineState *pipeline=[self n48MemoryPipeline104];
    uint64_t grid[3]={1,1,1},local[3]={threadsPerThreadgroup.width,threadsPerThreadgroup.height,threadsPerThreadgroup.depth};
    if(!buffer || !n48m81_indirect(offset,buffer.length,sizeof(MTLDispatchThreadgroupsIndirectArguments)) || !pipeline || [pipeline noop] || ([pipeline mode]!=0 && [pipeline mode]!=1) || ([pipeline mode]==0 && [pipeline pcSize]!=0) ||
       n48m4dispatch_check(grid,local,[pipeline nominalLocal],N48R.lim.maxComputeWorkGroupSize,N48R.lim.maxComputeWorkGroupCount,N48R.lim.maxComputeWorkGroupInvocations,[pipeline mode],NO)) { N48_M4_COMMAND_REFUSE(@"M101 GPU indirect threadgroups require valid local dimensions and executable metadata"); }
    N48M4ArgumentTable *arguments=[_arguments n48Snapshot];
    if([arguments n48Error]) { N48_M4_COMMAND_REFUSE(@"M81 indirect dispatch argument table invalid"); }
    N48M4ReplaySlot *slot=_slot; __weak N48M4Record *record=_record;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;
        id<MTLComputeCommandEncoder> compute=(id)[legacy computeCommandEncoder];
        n48_m81_use_residency(compute,record);[compute setComputePipelineState:(id)pipeline];
        if(!arguments || [arguments n48ApplyCompute:(id)compute commandBuffer:legacy])[(N48ComputeEncoder *)compute n48M101Groups:buffer offset:offset local:threadsPerThreadgroup];
        [compute endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageDispatch selector:_cmd];
}
- (void)dispatchThreadsWithIndirectBuffer:(MTLGPUAddress)indirectBuffer {
    N48_M4_GUARD((void)0);uint64_t offset=0;
    N48Buffer *buffer=[[N48M4Registry shared] bufferAtAddress:indirectBuffer length:24 device:_record->_context->_device offset:&offset];
    N48ComputePipelineState *pipeline=[self n48MemoryPipeline104];N48M4ArgumentTable *arguments=[_arguments n48Snapshot];
    if(!buffer || offset%4 || !pipeline || [pipeline noop] || [pipeline mode]!=1 || [arguments n48Error]){N48_M4_COMMAND_REFUSE(@"M101 invalid exact-indirect address, pipeline, or argument table");}
    N48M4ReplaySlot *slot=_slot;__weak N48M4Record *record=_record;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;N48ComputeEncoder *compute=(id)[legacy computeCommandEncoder];
        n48_m81_use_residency((id)compute,record);[compute setComputePipelineState:(id)pipeline];
        if(!arguments || [arguments n48ApplyCompute:(id)compute commandBuffer:legacy])[compute n48M101Threads:buffer offset:offset];
        [compute endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageDispatch selector:_cmd];
}
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)indirectCommandBuffer withRange:(NSRange)executionRange {
    N48_M4_GUARD((void)0);NSString *reason=nil;
    N48IndirectCommandBuffer *snapshot=n48_m102_icb_capture(indirectCommandBuffer,executionRange,_record->_context->_device,N48ICB_COMPUTE,&reason);
    for(unsigned i=0;i<31;i++)if(_threadgroup104[i]){N48_M4_COMMAND_REFUSE(@"M104 inherited ICB threadgroup allocations remain unsupported");}
    N48ComputePipelineState *pipeline=_pipeline;N48M4ArgumentTable *arguments=[_arguments n48Snapshot];
    if(!snapshot || (snapshot->_inhPso && !pipeline) || [arguments n48Error]) { N48_M4_COMMAND_REFUSE(reason ?: @"M99 invalid inherited compute ICB state"); }
    N48M4ReplaySlot *slot=_slot;__weak N48M4Record *record=_record;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;id<MTLComputeCommandEncoder> e=(id)[legacy computeCommandEncoder];n48_m81_use_residency(e,record);
        if(pipeline)[e setComputePipelineState:(id)pipeline];
        N48IndirectCommandBuffer *resolved=nil;@synchronized(snapshot->_dev){resolved=n48_m102_icb_resolve(snapshot);if(resolved)resolved=n48_m99_icb_snapshot(resolved,NSMakeRange(0,resolved->_count),[legacy device],N48ICB_COMPUTE,NULL);}
        if(!resolved)[legacy n48Fail:@"M102 ICB replay resolution failed"];
        else if(!arguments || [arguments n48ApplyCompute:(id)e commandBuffer:legacy])[e executeCommandsInBuffer:(id)resolved withRange:NSMakeRange(0,executionRange.length)];
        [e endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageDispatch selector:_cmd];
}
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)indirectCommandbuffer indirectBuffer:(MTLGPUAddress)indirectRangeBuffer {
    N48_M4_GUARD((void)0);NSString *reason=nil;uint64_t offset=0;
    if(![indirectCommandbuffer isKindOfClass:[N48IndirectCommandBuffer class]]) { N48_M4_COMMAND_REFUSE(@"M100 invalid ICB class"); }
    N48IndirectCommandBuffer *source=(id)indirectCommandbuffer;
    N48IndirectCommandBuffer *snapshot=n48_m102_icb_capture(source,NSMakeRange(0,source->_count),_record->_context->_device,N48ICB_COMPUTE,&reason);
    N48Buffer *range=[[N48M4Registry shared] bufferAtAddress:indirectRangeBuffer length:8 device:_record->_context->_device offset:&offset];
    for(unsigned i=0;i<31;i++)if(_threadgroup104[i]){N48_M4_COMMAND_REFUSE(@"M104 inherited ICB threadgroup allocations remain unsupported");}
    N48ComputePipelineState *pipeline=_pipeline;N48M4ArgumentTable *arguments=[_arguments n48Snapshot];
    if(!snapshot || !range || offset%4 || source->_count>UINT32_MAX || (snapshot->_inhPso && !pipeline) || [arguments n48Error]) { N48_M4_COMMAND_REFUSE(reason ?: @"M100 invalid GPU-range ICB or inherited state"); }
    N48M4ReplaySlot *slot=_slot;__weak N48M4Record *record=_record;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;N48ComputeEncoder *e=(id)[legacy computeCommandEncoder];n48_m81_use_residency(e,record);
        if(pipeline)[e setComputePipelineState:pipeline];
        N48IndirectCommandBuffer *resolved=nil;@synchronized(snapshot->_dev){resolved=n48_m102_icb_resolve(snapshot);if(resolved)resolved=n48_m99_icb_snapshot(resolved,NSMakeRange(0,resolved->_count),[legacy device],N48ICB_COMPUTE,NULL);}
        if(!resolved)[legacy n48Fail:@"M102 ICB replay resolution failed"];
        else if(!arguments || [arguments n48ApplyCompute:e commandBuffer:legacy])[e n48M100Execute:resolved range:range offset:offset];
        [e endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageDispatch selector:_cmd];
}
- (void)copyFromTensor:(id<MTLTensor>)sourceTensor sourceOrigin:(MTLTensorExtents *)sourceOrigin sourceDimensions:(MTLTensorExtents *)sourceDimensions toTensor:(id<MTLTensor>)destinationTensor destinationOrigin:(MTLTensorExtents *)destinationOrigin destinationDimensions:(MTLTensorExtents *)destinationDimensions {
    N48_M4_GUARD((void)0);
    if(![sourceTensor isKindOfClass:[N48M104Tensor class]] || ![destinationTensor isKindOfClass:[N48M104Tensor class]] || sourceTensor.device!=_record->_context->_device || destinationTensor.device!=_record->_context->_device || sourceTensor.dataType!=destinationTensor.dataType){N48_M4_COMMAND_REFUSE(@"M104 tensor copy requires matching local storage tensors");}
    N48M104Tensor *src=(id)sourceTensor,*dst=(id)destinationTensor;
    if(n48_m271_q4(src->descriptor) || n48_m271_q4(dst->descriptor)){N48_M4_COMMAND_REFUSE(@"M271 tensor copy of 4-bit elements is not supported");}
    struct {n48m104_tensor_layout layout;uint64_t dims[16],origin[16],start,count;} a={.layout=src->layout},b={.layout=dst->layout};
    if(!n48_m104_extents(sourceOrigin,a.layout.rank,a.origin) || !n48_m104_extents(sourceDimensions,a.layout.rank,a.dims) || !n48_m104_extents(destinationOrigin,b.layout.rank,b.origin) || !n48_m104_extents(destinationDimensions,b.layout.rank,b.dims) || !n48m104_tensor_slice(&a.layout,a.origin,a.dims,&a.start,&a.count) || !n48m104_tensor_slice(&b.layout,b.origin,b.dims,&b.start,&b.count) || a.count!=b.count || a.count>NSUIntegerMax/a.layout.bytes){N48_M4_COMMAND_REFUSE(@"M104 tensor copy slice/reshape extent invalid");}
    a.start+=src->offset;b.start+=dst->offset;
    if(!n48m104_tensor_copy_aligned(&a.layout,a.dims,a.start,a.count) || !n48m104_tensor_copy_aligned(&b.layout,b.dims,b.start,b.count)){N48_M4_COMMAND_REFUSE(@"M104 tensor copy requires four-byte aligned rows and at most 1048576 rows");}
    if(!a.count)return;
    N48Buffer *scratch=[[N48Buffer alloc]initWithDevice:_record->_context->_device length:a.count*a.layout.bytes options:MTLResourceStorageModePrivate error:NULL];
    if(!scratch){N48_M4_COMMAND_REFUSE(@"M104 tensor copy scratch allocation failed");}
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [legacy n48Retain:src];[legacy n48Retain:dst];
        uint64_t aw=a.layout.rank?a.dims[0]:1,bw=b.layout.rank?b.dims[0]:1;
        for(uint64_t i=0;i<a.count;i+=aw)[blit copyFromBuffer:(id)src->backing sourceOffset:a.start+n48m104_tensor_element(&a.layout,a.dims,i) toBuffer:(id)scratch destinationOffset:i*a.layout.bytes size:aw*a.layout.bytes];
        for(uint64_t i=0;i<b.count;i+=bw)[blit copyFromBuffer:(id)scratch sourceOffset:i*b.layout.bytes toBuffer:(id)dst->backing destinationOffset:b.start+n48m104_tensor_element(&b.layout,b.dims,i) size:bw*b.layout.bytes];
    } selector:_cmd];
}
- (void)optimizeContentsForGPUAccess:(id<MTLTexture>)texture {
    (void)texture; N48_M4_COMMAND_REFUSE(@"M81 selector has no validated Metal 4 state/descriptor adapter; legacy feature availability alone is insufficient");
}
- (void)optimizeContentsForGPUAccess:(id<MTLTexture>)texture slice:(NSUInteger)slice level:(NSUInteger)level {
    (void)texture; (void)slice; (void)level; N48_M4_COMMAND_REFUSE(@"M81 selector has no validated Metal 4 state/descriptor adapter; legacy feature availability alone is insufficient");
}
- (void)optimizeContentsForCPUAccess:(id<MTLTexture>)texture {
    (void)texture; N48_M4_COMMAND_REFUSE(@"M81 selector has no validated Metal 4 state/descriptor adapter; legacy feature availability alone is insufficient");
}
- (void)optimizeContentsForCPUAccess:(id<MTLTexture>)texture slice:(NSUInteger)slice level:(NSUInteger)level {
    (void)texture; (void)slice; (void)level; N48_M4_COMMAND_REFUSE(@"M81 selector has no validated Metal 4 state/descriptor adapter; legacy feature availability alone is insufficient");
}
- (void)resetCommandsInBuffer:(id<MTLIndirectCommandBuffer>)buffer withRange:(NSRange)range {
    N48_M4_GUARD((void)0);NSString *reason=nil;
    if(![buffer isKindOfClass:[N48IndirectCommandBuffer class]]){N48_M4_COMMAND_REFUSE(@"M102 reset requires local ICB");}
    N48IndirectCommandBuffer *b=(id)buffer,*snapshot=n48_m102_icb_capture(b,range,_record->_context->_device,b->_cls,&reason);
    if(!snapshot){N48_M4_COMMAND_REFUSE(reason);}
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){(void)blit;@synchronized(b->_dev){if(!n48_m102_icb_reset(snapshot))[legacy n48Fail:@"M102 reset replay failed"];}} stage:MTLStageBlit selector:_cmd];
}
- (void)copyIndirectCommandBuffer:(id<MTLIndirectCommandBuffer>)source sourceRange:(NSRange)sourceRange destination:(id<MTLIndirectCommandBuffer>)destination destinationIndex:(NSUInteger)destinationIndex {
    N48_M4_GUARD((void)0);NSString *reason=nil;
    if(![source isKindOfClass:[N48IndirectCommandBuffer class]] || ![destination isKindOfClass:[N48IndirectCommandBuffer class]]){N48_M4_COMMAND_REFUSE(@"M102 copy requires local ICBs");}
    N48IndirectCommandBuffer *s=(id)source,*d=(id)destination;
    if(!n48m102_copy_compatible(s->_types,d->_types,s->_cls,d->_cls,s->_inhPso,d->_inhPso,s->_inhBuf,d->_inhBuf) || s->_maxV!=d->_maxV || s->_maxF!=d->_maxF || s->_maxO!=d->_maxO || s->_maxM!=d->_maxM || s->_inhDss!=d->_inhDss || s->_inhBias!=d->_inhBias || s->_inhClip!=d->_inhClip || s->_inhCull!=d->_inhCull || s->_inhWind!=d->_inhWind || s->_inhFill!=d->_inhFill){N48_M4_COMMAND_REFUSE(@"M102 copy requires compatible ICB descriptors");}
    N48IndirectCommandBuffer *read=n48_m102_icb_capture(s,sourceRange,_record->_context->_device,s->_cls,&reason),*write=n48_m102_icb_capture(d,NSMakeRange(destinationIndex,sourceRange.length),_record->_context->_device,d->_cls,&reason);
    if(!read || !write){N48_M4_COMMAND_REFUSE(reason);}
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){(void)blit;@synchronized(s->_dev){if(!n48_m102_icb_copy(read,write))[legacy n48Fail:@"M102 copy replay failed"];}} stage:MTLStageBlit selector:_cmd];
}
- (void)optimizeIndirectCommandBuffer:(id<MTLIndirectCommandBuffer>)indirectCommandBuffer withRange:(NSRange)range {
    N48_M4_GUARD((void)0);
    if(![indirectCommandBuffer isKindOfClass:[N48IndirectCommandBuffer class]] || indirectCommandBuffer.device!=_record->_context->_device ||
       !n48icb_range_ok(((N48IndirectCommandBuffer *)indirectCommandBuffer)->_count,range.location,range.length)) { N48_M4_COMMAND_REFUSE(@"M100 optimize ICB requires a local resource and a valid range"); }
    // CPU-authored records already skip empty commands. Optimization changes
    // no observable command data; retain the resource through ordered replay.
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){(void)blit;[legacy n48Retain:indirectCommandBuffer];} stage:MTLStageBlit selector:_cmd];
}
- (void)setArgumentTable:(id<MTL4ArgumentTable>)argumentTable {
    N48_M4_GUARD((void)0);
    @synchronized(_record) { @synchronized(_record->_allocator) {
        if(!n48m4encoder_usable(&_record->_state,&_encoder)) { N48_M4_COMMAND_REFUSE(@"argument table setter requires an active encoder"); }
        if(argumentTable && (![argumentTable isKindOfClass:[N48M4ArgumentTable class]] || argumentTable.device!=_record->_context->_device)) { N48_M4_COMMAND_REFUSE(@"invalid argument table class or device"); }
        _arguments=(N48M4ArgumentTable *)argumentTable;
    } }
}
- (void)buildAccelerationStructure:(id <MTLAccelerationStructure>)accelerationStructure descriptor:(MTL4AccelerationStructureDescriptor *)descriptor scratchBuffer:(MTL4BufferRange)scratchBuffer {
    N48_M4_GUARD((void)0);NSString *reason=nil;
    MTLAccelerationStructureDescriptor *mapped=n48_m81_acceleration_descriptor(descriptor,_record->_context->_device,&reason);
    uint64_t offset=0,length=0;
    N48Buffer *scratch=n48_m81_buffer_range(scratchBuffer,_record->_context->_device,&offset,&length);
    MTLAccelerationStructureSizes sizes=mapped?[_record->_context->_device accelerationStructureSizesWithDescriptor:mapped]:(MTLAccelerationStructureSizes){0};
    if(!mapped || !scratch || !sizes.accelerationStructureSize || length<sizes.buildScratchBufferSize || !accelerationStructure || accelerationStructure.device!=_record->_context->_device) { N48_M4_COMMAND_REFUSE(reason ?: @"M81 invalid acceleration structure or scratch range"); }
    N48M4ReplaySlot *slot=_slot;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){
        [blit endEncoding];slot->blit=nil;
        id<MTLAccelerationStructureCommandEncoder> acceleration=[(id<MTLCommandBuffer>)legacy accelerationStructureCommandEncoder];
        if(!acceleration){[legacy n48Fail:@"M81 legacy acceleration encoder unavailable"];return;}
        n48_m102_as_build(accelerationStructure,mapped,scratch,acceleration,offset,legacy);
        [acceleration endEncoding];slot->blit=(id)[legacy blitCommandEncoder];
    } stage:MTLStageAccelerationStructure selector:_cmd];
}
#include "n48_m4acceleration_ops.inc"
- (void)writeTimestampWithGranularity:(MTL4TimestampGranularity)granularity intoHeap:(id<MTL4CounterHeap>)counterHeap atIndex:(NSUInteger)index {
    N48_M4_GUARD((void)0);
    if(granularity>MTL4TimestampGranularityPrecise || granularity<0 || ![counterHeap isKindOfClass:[N48M81CounterHeap class]] || ![(N48M81CounterHeap *)counterHeap mark:index device:_record->_context->_device]) { N48_M4_COMMAND_REFUSE(@"M81 timestamp granularity, heap or index is invalid"); }
    id<MTLCounterSampleBuffer> samples=((N48M81CounterHeap *)counterHeap)->samples;
    [self n48Append:^(N48CommandBuffer *legacy,id<MTLBlitCommandEncoder> blit){(void)legacy;[(N48M81CounterHeap *)counterHeap n48MarkWritten:index];[blit sampleCountersInBuffer:samples atSampleIndex:index withBarrier:YES];} selector:_cmd];
}
@end

// Metal 51: render adapters share the immutable recording and replay machinery.
#include "n48_m4render.inc"

API_AVAILABLE(macos(26.0))
@interface N48M95Commit : NSObject {
@public id feedback; NSError *error; double start,end; n48m4completion state;
}
@end
@implementation N48M95Commit @end

API_AVAILABLE(macos(26.0))
@interface N48M4CommandQueue : NSObject <MTL4CommandQueue> {
    N48M4Context *_context; NSString *_label; NSError *_error;
    n48m4res _residency; NSMutableArray *_sets;
    dispatch_queue_t _schedule, _feedback; NSError *_executionFailure;
    NSHashTable *_signaledDrawables;
    dispatch_group_t _pending; NSMutableArray<N48M95Commit *> *_tickets;
}
- (instancetype)initWithContext:(N48M4Context *)context label:(NSString *)label;
- (void)n48Fail:(NSString *)reason selector:(SEL)selector;
- (void)n48Drain;
- (void)n48Timeout:(NSString *)reason;
@end
@implementation N48M4CommandQueue
- (instancetype)initWithContext:(N48M4Context *)context label:(NSString *)label {
    self=[super init]; if(!self || !context) return nil;
    if(n48m4res_init(&_residency,32)!=N48M4RES_OK) return nil;
    _context=context; _label=[label copy]; _sets=[NSMutableArray array];
    _schedule=dispatch_queue_create("navi48.metal4.queue",DISPATCH_QUEUE_SERIAL);
    _feedback=dispatch_queue_create("navi48.metal4.feedback",DISPATCH_QUEUE_SERIAL);
    _signaledDrawables=[NSHashTable weakObjectsHashTable];
    _pending=dispatch_group_create();_tickets=[NSMutableArray array];
    if(!_sets || !_schedule || !_feedback || !_signaledDrawables) return nil; return self;
}
- (void)dealloc { n48m4res_destroy(&_residency); }
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return _context->_device; }
- (NSString *)label { N48_M4_GUARD(nil); return _label; }
- (void)n48Fail:(NSString *)reason selector:(SEL)selector { @synchronized(self) { if(!_error) _error=n48_m4_error(selector,reason); } }
// Caller holds self. Deliver only the contiguous completed prefix.
- (void)n48Drain {
    while(_tickets.count && n48m4completion_take(&_tickets[0]->state)) {
        N48M95Commit *ticket=_tickets[0];[_tickets removeObjectAtIndex:0];
        dispatch_async(_feedback,^{n48_m81_deliver(ticket->feedback,ticket->start,ticket->end,ticket->error);});
    }
}
- (void)n48Timeout:(NSString *)reason {
    @synchronized(self) {
        _executionFailure=_executionFailure ?: n48_m4_error(@selector(waitForDrawable:),reason);
        for(N48M95Commit *ticket in _tickets)if(n48m4completion_finish(&ticket->state,1))ticket->error=_executionFailure;
        [self n48Drain];
    }
}
- (void)commit:(const id<MTL4CommandBuffer> [])commandBuffers count:(NSUInteger)count {
    [self commit:commandBuffers count:count options:[MTL4CommitOptions new]];
}
- (void)commit:(const id<MTL4CommandBuffer> [])commandBuffers count:(NSUInteger)count options:(MTL4CommitOptions *)options {
    N48_M4_GUARD((void)0);
    @synchronized(self) {
        id feedback=options?n48_m81_feedback(self,options):nil;
        if(options && !feedback) { [self n48Fail:@"M81 runtime feedback contract unavailable; commit not submitted" selector:_cmd];return; }
        NSMutableArray *records=[NSMutableArray array],*snapshots=[NSMutableArray array];
        NSError *failure=_error;
        if(!records || !snapshots)failure=n48_m4_error(_cmd,@"M81 commit snapshot allocation failed");
        if(count && !commandBuffers)failure=n48_m4_error(_cmd,@"null command-buffer array");
        for(N48M4ResidencySet *set in _sets)[snapshots addObject:[set n48CommittedSnapshot]];
        NSMutableSet *unique=[NSMutableSet set];
        if(!failure)for(NSUInteger i=0;i<count;i++) {
            id cb=commandBuffers[i];
            if(![cb isKindOfClass:[N48M4CommandBuffer class]] || [cb device]!=_context->_device || [unique containsObject:cb]) {
                failure=n48_m4_error(_cmd,@"invalid, foreign or duplicate command buffer in commit");break;
            }
            [unique addObject:cb];
        }
        if(!failure)for(NSUInteger i=0;i<count;i++) {
            N48M4CommandBuffer *cb=(id)commandBuffers[i];
            N48M4Record *record=[cb n48TakeRecord:_context snapshots:snapshots error:nil];
            if(record)[records addObject:record];
            else failure=failure ?: (cb->_record ? cb->_record->_error : nil) ?: n48_m4_error(_cmd,@"commit requires an ended, unsubmitted recording");
        }
        NSArray *batch=[records copy]; NSError *validation=failure;
        N48M95Commit *ticket=[N48M95Commit new];ticket->feedback=feedback;[_tickets addObject:ticket];
        dispatch_async(_schedule,^{
            dispatch_group_enter(self->_pending);
            NSError *previous; @synchronized(self) { previous=self->_executionFailure; }
            if(previous)for(N48M4Record *record in batch)[record fail:previous.localizedDescription selector:@selector(commit:count:options:)];
            [self->_context submitRecords:batch completion:^(double start,double end,NSError *error){
                @synchronized(self) {
                    NSError *result=validation ?: previous ?: error;
                    if(result)self->_executionFailure=self->_executionFailure ?: result;
                    if(n48m4completion_finish(&ticket->state,0)) { ticket->start=start;ticket->end=end;ticket->error=result; }
                    [self n48Drain];
                }
                dispatch_group_leave(self->_pending);
            }];
        });
    }
}
- (void)addResidencySet:(id<MTLResidencySet>)residencySet {
    N48_M4_GUARD((void)0);
    if(![residencySet isKindOfClass:[N48M4ResidencySet class]] || residencySet.device!=_context->_device) { N48_M4_COMMAND_REFUSE(@"invalid residency set or device"); }
    @synchronized(self) {
        uint64_t identity=(uint64_t)(uintptr_t)(__bridge void *)residencySet;
        if(n48m4res_contains(&_residency,identity)) return;
        if(!n48m4blit_range(32,_residency.count,1) || n48m4res_add(&_residency,(n48m4res_entry){.identity=identity,.backing=identity})!=N48M4RES_OK) { N48_M4_COMMAND_REFUSE(@"queue supports at most 32 unique residency sets or storage allocation failed"); }
        [_sets addObject:residencySet];
    }
}
- (void)addResidencySets:(const id<MTLResidencySet> [])residencySets count:(NSUInteger)count {
    N48_M4_GUARD((void)0); if(count&&!residencySets) { N48_M4_COMMAND_REFUSE(@"null residency-set array"); }
    for(NSUInteger i=0;i<count;i++) [self addResidencySet:residencySets[i]];
}
- (void)removeResidencySet:(id<MTLResidencySet>)residencySet {
    N48_M4_GUARD((void)0);
    @synchronized(self) {
        uint64_t identity=(uint64_t)(uintptr_t)(__bridge void *)residencySet;
        size_t index=n48m4res_find(&_residency,identity);
        if(index!=SIZE_MAX) { n48m4res_remove(&_residency,identity); [_sets removeObjectAtIndex:index]; }
    }
}
- (void)removeResidencySets:(const id<MTLResidencySet> [])residencySets count:(NSUInteger)count {
    N48_M4_GUARD((void)0); if(count&&!residencySets) { N48_M4_COMMAND_REFUSE(@"null residency-set array"); }
    for(NSUInteger i=0;i<count;i++) [self removeResidencySet:residencySets[i]];
}
// M81: use CoreAnimation's own shared-event handshake. These methods never
// present; CAMetalDrawable's public present methods consume the signaled event.
- (void)waitForDrawable:(id<MTLDrawable>)drawable {
    N48_M4_GUARD((void)0);
    Class cls=NSClassFromString(@"CAMetalDrawable");
    if(!cls || ![drawable isKindOfClass:cls] || !n48_m81_method(drawable,@selector(waitOnCommandQueue:),"v24@0:8@16")) {
        N48_M4_COMMAND_REFUSE(@"M81 CAMetalDrawable waitOnCommandQueue: runtime contract unavailable");
    }
    NSError *error=nil;
    NSArray *waits=n48_m95_drawable(drawable,_context->_device,NO,&error);
    if(!waits) { [self n48Timeout:error.localizedDescription];return; }
    for(NSArray *wait in waits)[self waitForEvent:wait[0] value:[wait[1] unsignedLongLongValue]];
}
- (void)signalDrawable:(id<MTLDrawable>)drawable {
    N48_M4_GUARD((void)0);
    Class cls=NSClassFromString(@"CAMetalDrawable");
    if(!cls || ![drawable isKindOfClass:cls] || (!n48_m81_method(drawable,@selector(signalOnCommandQueue:),"v24@0:8@16") || !n48_m81_method(drawable,@selector(timePresentCalled),"d16@0:8"))) {
        N48_M4_COMMAND_REFUSE(@"M81 CAMetalDrawable signalOnCommandQueue: runtime contract unavailable");
    }
    @synchronized(self) {
        if([_signaledDrawables containsObject:drawable] || [(id<N48M81FeedbackRuntime>)drawable timePresentCalled]>0) { N48_M4_COMMAND_REFUSE(@"M81 drawable already signaled or present already called"); }
        [_signaledDrawables addObject:drawable];
    }
    // CA must not append a pending writer event before our import is submitted.
    // A finite queue barrier observes retirement, then the proxy signals inline.
    dispatch_semaphore_t drained=dispatch_semaphore_create(0);
    @synchronized(self) { dispatch_async(_schedule,^{
        if(dispatch_group_wait(self->_pending,dispatch_time(DISPATCH_TIME_NOW,N48M4D_WAIT_MS*NSEC_PER_MSEC)))
            [self n48Timeout:@"M95 drawable retirement exceeded 250 ms"];
        dispatch_semaphore_signal(drained);
    }); }
    if(dispatch_semaphore_wait(drained,dispatch_time(DISPATCH_TIME_NOW,N48M4D_WAIT_MS*NSEC_PER_MSEC))) {
        [self n48Timeout:@"M95 drawable scheduling exceeded 250 ms"];return;
    }
    @synchronized(self) { if(_executionFailure)return; }
    NSError *error=nil;
    if(!n48_m95_drawable(drawable,_context->_device,YES,&error))[self n48Timeout:error.localizedDescription];
}
- (void)waitForEvent:(id<MTLEvent>)event value:(uint64_t)value {
    N48_M4_GUARD((void)0);
    Class cls=NSClassFromString(@"_MTLSharedEvent");
    if(!cls || ![event isKindOfClass:cls] || ![event respondsToSelector:@selector(waitUntilSignaledValue:timeoutMS:)]) {
        N48_M4_COMMAND_REFUSE(@"M81 queue wait requires a framework CPU-waitable shared event");
    }
    @synchronized(self) { dispatch_async(_schedule,^{
        if(!n48_m95_event_wait((id)event,value))
            [self n48Timeout:@"M95 event/drawable wait exceeded 250 ms"];
    }); }
}
- (void)signalEvent:(id<MTLEvent>)event value:(uint64_t)value {
    N48_M4_GUARD((void)0);
    Class cls=NSClassFromString(@"_MTLSharedEvent");
    if(!cls || ![event isKindOfClass:cls] || ![event respondsToSelector:@selector(setSignaledValue:)]) {
        N48_M4_COMMAND_REFUSE(@"M81 queue signal requires a framework CPU-signalable shared event");
    }
    // Metal 270: the signal follows the committed work however long that takes (a first-use pipeline compile at replay can pass
    // 250 ms: the signal was dropped and the queue marked failed); it gives up after 30 s. Kill: /private/tmp/n48m-nosigwait270.
    uint64_t waitMS=access("/private/tmp/n48m-nosigwait270",F_OK)==0 ? N48M4D_WAIT_MS : 30000u;
    @synchronized(self) { dispatch_async(_schedule,^{
        if(dispatch_group_wait(self->_pending,dispatch_time(DISPATCH_TIME_NOW,waitMS*NSEC_PER_MSEC))) {
            N48_ONCE("M95 signal retirement exceeded its wait: event not signalled, queue marked failed");
            [self n48Timeout:@"M95 signal retirement exceeded its wait"];return;
        }
        @synchronized(self) {
            if(!self->_executionFailure)[(id<MTLSharedEvent>)event setSignaledValue:value];
            else N48_ONCE("M95 event/drawable signal withheld after uncertain GPU completion");
        }
    }); }
}
- (void)updateTextureMappings:(id<MTLTexture>)texture heap:(id<MTLHeap>)heap operations:(const MTL4UpdateSparseTextureMappingOperation [])operations count:(NSUInteger)count {
    N48_M4_GUARD((void)0);   // Metal 261: n48_ps260.inc
    if (!n48ps_ok()) N48_M4_COMMAND_REFUSE(@"placement-sparse mappings need kernel 0.1.126+ and the sparse device features");
    NSString *why; @synchronized(self) { why = n48pst_update(_schedule, _pending, texture, heap, operations, count); }
    if (why) N48_M4_COMMAND_REFUSE(why);
}
- (void)copyTextureMappingsFromTexture:(id<MTLTexture>)sourceTexture toTexture:(id<MTLTexture>)destinationTexture operations:(const MTL4CopySparseTextureMappingOperation []) operations count:(NSUInteger)count {
    N48_M4_GUARD((void)0);   // Metal 261
    if (!n48ps_ok()) N48_M4_COMMAND_REFUSE(@"placement-sparse mappings need kernel 0.1.126+ and the sparse device features");
    NSString *why; @synchronized(self) { why = n48pst_copy(_schedule, _pending, sourceTexture, destinationTexture, operations, count); }
    if (why) N48_M4_COMMAND_REFUSE(why);
}
- (void)updateBufferMappings:(id<MTLBuffer>)buffer heap:(id<MTLHeap>)heap operations:(const MTL4UpdateSparseBufferMappingOperation [])operations count:(NSUInteger)count {
    N48_M4_GUARD((void)0);   // Metal 260: n48_ps260.inc
    if (!n48ps_ok()) N48_M4_COMMAND_REFUSE(@"placement-sparse mappings need kernel 0.1.126+ and the sparse device features");
    NSString *why; @synchronized(self) { why = n48ps_update_buffer(_schedule, _pending, buffer, heap, operations, count); }
    if (why) N48_M4_COMMAND_REFUSE(why);
}
- (void)copyBufferMappingsFromBuffer:(id<MTLBuffer>)sourceBuffer toBuffer:(id<MTLBuffer>)destinationBuffer operations:(const MTL4CopySparseBufferMappingOperation [])operations count:(NSUInteger)count {
    N48_M4_GUARD((void)0);   // Metal 260
    if (!n48ps_ok()) N48_M4_COMMAND_REFUSE(@"placement-sparse mappings need kernel 0.1.126+ and the sparse device features");
    NSString *why; @synchronized(self) { why = n48ps_copy_buffer(_schedule, _pending, sourceBuffer, destinationBuffer, operations, count); }
    if (why) N48_M4_COMMAND_REFUSE(why);
}
@end
#undef N48_M4_COMMAND_REFUSE
