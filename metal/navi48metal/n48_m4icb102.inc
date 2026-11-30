/* Activated only when an ICB first enters an M4 command recording. Legacy ICB
 * objects and commands pay no new setter/draw/dispatch cost. No swizzling. */
#include "n48_m4icb102.h"
static const char n48_m102_revision_key,n48_m102_journal_key,n48_m102_capture_key,n48_m102_actions_key,n48_m102_base_key;
static uint64_t n48_m102_revision(id command) {return [objc_getAssociatedObject(command,&n48_m102_revision_key) unsignedLongLongValue];}
static void n48_m102_changed(id command) {
    static _Atomic uint64_t clock=0;uint64_t revision=atomic_fetch_add(&clock,1);
    if(revision==UINT64_MAX)[NSException raise:NSInternalInconsistencyException format:@"M102 ICB revision overflow"];
    objc_setAssociatedObject(command,&n48_m102_revision_key,@(revision+1),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static void n48_m102_mutate(id command,NSString *key,void (^action)(N48ICBCommand *)) {
    n48_m102_changed(command);NSMutableDictionary *actions=objc_getAssociatedObject(command,&n48_m102_actions_key);
    if(!actions){actions=[NSMutableDictionary dictionary];objc_setAssociatedObject(command,&n48_m102_actions_key,actions,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}
    if([key isEqual:@"reset"])[actions removeAllObjects];
    actions[key]=@[@(n48_m102_revision(command)),[action copy]];
}
@interface N48M102ICBCommand : N48ICBCommand @end
@implementation N48M102ICBCommand
- (void)reset { [super reset];n48_m102_mutate(self,@"reset",^(N48ICBCommand *target){[target reset];}); }
- (void)setRenderPipelineState:(id)p { [super setRenderPipelineState:p];n48_m102_mutate(self,@"pipeline",^(N48ICBCommand *target){[target setRenderPipelineState:p];}); }
- (void)setVertexBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [super setVertexBuffer:b offset:o atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setVertexBuffer-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setVertexBuffer:b offset:o atIndex:i];}); }
- (void)setFragmentBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [super setFragmentBuffer:b offset:o atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setFragmentBuffer-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setFragmentBuffer:b offset:o atIndex:i];}); }
- (void)setVertexBuffer:(id)b offset:(NSUInteger)o attributeStride:(NSUInteger)st atIndex:(NSUInteger)i { [super setVertexBuffer:b offset:o attributeStride:st atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setVertexBuffer-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setVertexBuffer:b offset:o attributeStride:st atIndex:i];}); }
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi { [super drawPrimitives:t vertexStart:s vertexCount:c instanceCount:ic baseInstance:bi];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target drawPrimitives:t vertexStart:s vertexCount:c instanceCount:ic baseInstance:bi];}); }
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)c indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)o instanceCount:(NSUInteger)ic baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi { [super drawIndexedPrimitives:t indexCount:c indexType:it indexBuffer:ib indexBufferOffset:o instanceCount:ic baseVertex:bv baseInstance:bi];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target drawIndexedPrimitives:t indexCount:c indexType:it indexBuffer:ib indexBufferOffset:o instanceCount:ic baseVertex:bv baseInstance:bi];}); }
- (void)drawPatches:(NSUInteger)n patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id)pib patchIndexBufferOffset:(NSUInteger)po instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi
    tessellationFactorBuffer:(id)tb tessellationFactorBufferOffset:(NSUInteger)to tessellationFactorBufferInstanceStride:(NSUInteger)ts { [super drawPatches:n patchStart:ps patchCount:pc patchIndexBuffer:pib patchIndexBufferOffset:po instanceCount:ic baseInstance:bi tessellationFactorBuffer:tb tessellationFactorBufferOffset:to tessellationFactorBufferInstanceStride:ts];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target drawPatches:n patchStart:ps patchCount:pc patchIndexBuffer:pib patchIndexBufferOffset:po instanceCount:ic baseInstance:bi tessellationFactorBuffer:tb tessellationFactorBufferOffset:to tessellationFactorBufferInstanceStride:ts];}); }
- (void)drawIndexedPatches:(NSUInteger)n patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id)pib patchIndexBufferOffset:(NSUInteger)po controlPointIndexBuffer:(id)cb controlPointIndexBufferOffset:(NSUInteger)co
    instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi tessellationFactorBuffer:(id)tb tessellationFactorBufferOffset:(NSUInteger)to tessellationFactorBufferInstanceStride:(NSUInteger)ts { [super drawIndexedPatches:n patchStart:ps patchCount:pc patchIndexBuffer:pib patchIndexBufferOffset:po controlPointIndexBuffer:cb controlPointIndexBufferOffset:co instanceCount:ic baseInstance:bi tessellationFactorBuffer:tb tessellationFactorBufferOffset:to tessellationFactorBufferInstanceStride:ts];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target drawIndexedPatches:n patchStart:ps patchCount:pc patchIndexBuffer:pib patchIndexBufferOffset:po controlPointIndexBuffer:cb controlPointIndexBufferOffset:co instanceCount:ic baseInstance:bi tessellationFactorBuffer:tb tessellationFactorBufferOffset:to tessellationFactorBufferInstanceStride:ts];}); }
- (void)setObjectThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i { [super setObjectThreadgroupMemoryLength:n atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setObjectThreadgroupMemoryLength-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setObjectThreadgroupMemoryLength:n atIndex:i];}); }
- (void)setObjectBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [super setObjectBuffer:b offset:o atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setObjectBuffer-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setObjectBuffer:b offset:o atIndex:i];}); }
- (void)setMeshBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [super setMeshBuffer:b offset:o atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setMeshBuffer-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setMeshBuffer:b offset:o atIndex:i];}); }
- (void)drawMeshThreadgroups:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)a threadsPerMeshThreadgroup:(MTLSize)b { [super drawMeshThreadgroups:g threadsPerObjectThreadgroup:a threadsPerMeshThreadgroup:b];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target drawMeshThreadgroups:g threadsPerObjectThreadgroup:a threadsPerMeshThreadgroup:b];}); }
- (void)drawMeshThreads:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)a threadsPerMeshThreadgroup:(MTLSize)b { [super drawMeshThreads:g threadsPerObjectThreadgroup:a threadsPerMeshThreadgroup:b];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target drawMeshThreads:g threadsPerObjectThreadgroup:a threadsPerMeshThreadgroup:b];}); }
- (void)setBarrier { [super setBarrier];n48_m102_mutate(self,@"setBarrier",^(N48ICBCommand *target){[target setBarrier];}); }
- (void)clearBarrier { [super clearBarrier];n48_m102_mutate(self,@"clearBarrier",^(N48ICBCommand *target){[target clearBarrier];}); }
- (void)setDepthStencilState:(id)s { [super setDepthStencilState:s];n48_m102_mutate(self,@"setDepthStencilState",^(N48ICBCommand *target){[target setDepthStencilState:s];}); }
- (void)setDepthBias:(float)a slopeScale:(float)b clamp:(float)c { [super setDepthBias:a slopeScale:b clamp:c];n48_m102_mutate(self,@"setDepthBias",^(N48ICBCommand *target){[target setDepthBias:a slopeScale:b clamp:c];}); }
- (void)setDepthClipMode:(NSUInteger)m { [super setDepthClipMode:m];n48_m102_mutate(self,@"setDepthClipMode",^(N48ICBCommand *target){[target setDepthClipMode:m];}); }
- (void)setCullMode:(NSUInteger)m { [super setCullMode:m];n48_m102_mutate(self,@"setCullMode",^(N48ICBCommand *target){[target setCullMode:m];}); }
- (void)setFrontFacingWinding:(NSUInteger)w { [super setFrontFacingWinding:w];n48_m102_mutate(self,@"setFrontFacingWinding",^(N48ICBCommand *target){[target setFrontFacingWinding:w];}); }
- (void)setTriangleFillMode:(NSUInteger)m { [super setTriangleFillMode:m];n48_m102_mutate(self,@"setTriangleFillMode",^(N48ICBCommand *target){[target setTriangleFillMode:m];}); }
- (void)setComputePipelineState:(id)p { [super setComputePipelineState:p];n48_m102_mutate(self,@"pipeline",^(N48ICBCommand *target){[target setComputePipelineState:p];}); }
- (void)setKernelBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [super setKernelBuffer:b offset:o atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setKernelBuffer-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setKernelBuffer:b offset:o atIndex:i];}); }
- (void)setKernelBuffer:(id)b offset:(NSUInteger)o attributeStride:(NSUInteger)st atIndex:(NSUInteger)i { [super setKernelBuffer:b offset:o attributeStride:st atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setKernelBuffer-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setKernelBuffer:b offset:o attributeStride:st atIndex:i];}); }
- (void)concurrentDispatchThreadgroups:(MTLSize)g threadsPerThreadgroup:(MTLSize)t { [super concurrentDispatchThreadgroups:g threadsPerThreadgroup:t];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target concurrentDispatchThreadgroups:g threadsPerThreadgroup:t];}); }
- (void)concurrentDispatchThreads:(MTLSize)g threadsPerThreadgroup:(MTLSize)t { [super concurrentDispatchThreads:g threadsPerThreadgroup:t];n48_m102_mutate(self,@"draw",^(N48ICBCommand *target){[target concurrentDispatchThreads:g threadsPerThreadgroup:t];}); }
- (void)setImageblockWidth:(NSUInteger)w height:(NSUInteger)h { [super setImageblockWidth:w height:h];n48_m102_mutate(self,@"setImageblockWidth",^(N48ICBCommand *target){[target setImageblockWidth:w height:h];}); }
- (void)setThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i { [super setThreadgroupMemoryLength:n atIndex:i];if(i>=N48ICB_MAX_BUFFERS)return;n48_m102_mutate(self,[NSString stringWithFormat:@"setThreadgroupMemoryLength-%lu",(unsigned long)i],^(N48ICBCommand *target){[target setThreadgroupMemoryLength:n atIndex:i];}); }
- (void)setStageInRegion:(MTLRegion)r { [super setStageInRegion:r];n48_m102_mutate(self,@"setStageInRegion",^(N48ICBCommand *target){[target setStageInRegion:r];}); }
@end
@interface N48M102ICBJournal : NSObject {
@public NSMutableArray *commands,*authored; uint64_t generation;
}
@end
@implementation N48M102ICBJournal @end
static N48IndirectCommandBuffer *n48_m102_icb_capture(id value,NSRange range,id device,enum n48icb_class cls,NSString **reason) {
    N48IndirectCommandBuffer *snapshot=n48_m102_icb_snapshot_state(value,range,device,cls,NO,reason);if(!snapshot)return nil;
    N48IndirectCommandBuffer *source=value;
    @synchronized(source) {
        N48M102ICBJournal *journal=objc_getAssociatedObject(source,&n48_m102_journal_key);
        if(!journal){journal=[N48M102ICBJournal new];journal->commands=[NSMutableArray array];journal->authored=[NSMutableArray array];
            for(NSUInteger i=0;i<source->_count;i++){[journal->commands addObject:[NSNull null]];[journal->authored addObject:@(UINT64_MAX)];}
            objc_setAssociatedObject(source,&n48_m102_journal_key,journal,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        NSMutableArray *revisions=[NSMutableArray array],*bases=[NSMutableArray array],*actions=[NSMutableArray array];
        for(NSUInteger i=0;i<range.length;i++){
            N48ICBCommand *c=[source n48Command:range.location+i create:NO];
            if(c && object_getClass(c)==[N48ICBCommand class]){
                // The subclass adds no ivars; retained public command identities
                // remain valid, including commands obtained before M4 use.
                NSCAssert(class_getInstanceSize([N48M102ICBCommand class])==class_getInstanceSize([N48ICBCommand class]),@"M102 command size");
                object_setClass(c,[N48M102ICBCommand class]);n48_m102_changed(c);objc_setAssociatedObject(c,&n48_m102_base_key,@(n48_m102_revision(c)),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            }
            [revisions addObject:@(n48_m102_revision(c))];[bases addObject:objc_getAssociatedObject(c,&n48_m102_base_key) ?: @0];
            NSDictionary *edits=objc_getAssociatedObject(c,&n48_m102_actions_key);
            NSArray *ordered=[edits.allValues sortedArrayUsingComparator:^NSComparisonResult(NSArray *a,NSArray *b){return [a[0] compare:b[0]];}];
            [actions addObject:ordered ?: @[]];
        }
        objc_setAssociatedObject(snapshot,&n48_m102_capture_key,@[source,revisions,[NSValue valueWithRange:range],bases,actions],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return snapshot;
}
/* Caller serializes with the device. This is the replay command log's compact
 * materialization: each operation advances generation; no history is retained
 * once all its effects have been incorporated into the current commands. */
static N48IndirectCommandBuffer *n48_m102_icb_resolve(N48IndirectCommandBuffer *snapshot) {
    NSArray *capture=objc_getAssociatedObject(snapshot,&n48_m102_capture_key);if(!capture)return snapshot;
    N48IndirectCommandBuffer *source=capture[0];NSArray *revisions=capture[1];NSRange range=[capture[2] rangeValue];
    N48M102ICBJournal *journal=objc_getAssociatedObject(source,&n48_m102_journal_key);
    N48IndirectCommandBuffer *result=n48_m102_icb_snapshot_state(snapshot,NSMakeRange(0,range.length),source->_dev,source->_cls,NO,NULL);if(!result)return nil;
    for(NSUInteger i=0;i<range.length;i++){
        NSUInteger k=range.location+i;uint64_t revision=[revisions[i] unsignedLongLongValue];
        if(n48m102_authored_changed([journal->authored[k] unsignedLongLongValue],revision)){
            uint64_t previous=[journal->authored[k] unsignedLongLongValue],base=[capture[3][i] unsignedLongLongValue];
            N48ICBCommand *c=nil;
            if(n48m102_replace_snapshot(previous,revision,base))c=[[snapshot n48Command:i create:NO] n48Copy];
            else {
                id current=journal->commands[k];c=current==[NSNull null]?[[N48ICBCommand alloc]initWithTypes:source->_types maxVertex:source->_maxV maxFragment:source->_maxF]:[current n48Copy];c->maxBind[2]=source->_maxO;c->maxBind[3]=source->_maxM;
                for(NSArray *edit in capture[4][i]){uint64_t tick=[edit[0] unsignedLongLongValue];if(tick>previous && tick<=revision){void (^apply)(N48ICBCommand *)=edit[1];apply(c);}}
            }
            journal->commands[k]=c ?: (id)[NSNull null];journal->authored[k]=@(revision);
        }
        id c=journal->commands[k];result->_cmds[i]=c==[NSNull null]?c:[c n48Copy];
    }
    journal->generation++;return result;
}
static BOOL n48_m102_icb_reset(N48IndirectCommandBuffer *snapshot) {
    if(!n48_m102_icb_resolve(snapshot))return NO;
    NSArray *capture=objc_getAssociatedObject(snapshot,&n48_m102_capture_key);N48IndirectCommandBuffer *source=capture[0];NSRange range=[capture[2] rangeValue];
    N48M102ICBJournal *journal=objc_getAssociatedObject(source,&n48_m102_journal_key);
    for(NSUInteger i=0;i<range.length;i++)journal->commands[range.location+i]=[NSNull null];journal->generation++;return YES;
}
static BOOL n48_m102_icb_copy(N48IndirectCommandBuffer *src,N48IndirectCommandBuffer *dst) {
    N48IndirectCommandBuffer *read=n48_m102_icb_resolve(src);if(!read || !n48_m102_icb_resolve(dst))return NO;
    NSArray *capture=objc_getAssociatedObject(dst,&n48_m102_capture_key);N48IndirectCommandBuffer *target=capture[0];NSRange range=[capture[2] rangeValue];
    N48M102ICBJournal *journal=objc_getAssociatedObject(target,&n48_m102_journal_key);
    // read is immutable even for overlapping same-buffer copies.
    for(NSUInteger i=0;i<range.length;i++){N48ICBCommand *c=[read n48Command:i create:NO];journal->commands[range.location+i]=c?[c n48Copy]:(id)[NSNull null];}
    journal->generation++;return YES;
}
