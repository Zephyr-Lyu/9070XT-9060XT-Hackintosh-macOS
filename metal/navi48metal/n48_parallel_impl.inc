/* M68: one direct encoder, deferred invocation lists; no Vulkan on recording threads. */
#include "n48_parallel.h"
static char n48pr_parents;
@interface N48ParallelEncoder : NSObject <MTLParallelRenderCommandEncoder> {
@public NSRecursiveLock *lock; n48pr_order order; NSMutableArray *children;
    __weak N48CommandBuffer *cb; id dev; MTLRenderPassDescriptor *pass; NSString *failure;
}
- (void)fail:(NSString *)why;
@end
@interface N48ParallelChild : NSObject {
@public __weak N48ParallelEncoder *parent; NSMutableArray<NSInvocation *> *calls;
    NSMutableArray *owned; int ended;
}
@property(copy) NSString *label;
@end
/* Used only on a command buffer that requested this new API. No global swizzle,
   device changes, commit hook, or additional branch on legacy command buffers. */
@interface N48ParallelCommandBuffer : N48CommandBuffer @end
@implementation N48ParallelCommandBuffer
- (BOOL)n48ParallelCanEncode {
    for(N48ParallelEncoder *p in objc_getAssociatedObject(self,&n48pr_parents)) {
        [p->lock lock]; BOOL active=!p->order.closed;
        if(active) [p fail:@"another encoder requested before parallel endEncoding"];
        [p->lock unlock];
        if(active) { [self n48Fail:@"another encoder requested before parallel endEncoding"]; return NO; }
    }
    return YES;
}
- (id)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d { return [self n48ParallelCanEncode]?[super renderCommandEncoderWithDescriptor:d]:nil; }
- (id)computeCommandEncoder { return [self n48ParallelCanEncode]?[super computeCommandEncoder]:nil; }
- (id)blitCommandEncoder { return [self n48ParallelCanEncode]?[super blitCommandEncoder]:nil; }
- (void)commit {
    for (N48ParallelEncoder *p in objc_getAssociatedObject(self,&n48pr_parents)) {
        [p->lock lock];
        if (!p->order.closed) { [p fail:@"parallel encoder must end before commit"]; p->order.closed=1; }
        if (p->failure) [self n48Fail:p->failure];
        [p->lock unlock];
    }
    [super commit];
}
@end
@implementation N48ParallelChild
- (id)device { return parent ? parent->dev : nil; }
- (NSUInteger)getType { return 1; }
- (BOOL)conformsToProtocol:(Protocol *)p { return p==@protocol(MTLRenderCommandEncoder) || [super conformsToProtocol:p]; }
- (NSMethodSignature *)methodSignatureForSelector:(SEL)s {
    return [N48RenderEncoder instanceMethodSignatureForSelector:s] ?: [super methodSignatureForSelector:s];
}
- (BOOL)respondsToSelector:(SEL)s { return [super respondsToSelector:s] || [N48RenderEncoder instancesRespondToSelector:s]; }
- (void)endEncoding {
    if (!parent) return;
    [parent->lock lock];
    if (!n48pr_end_child(&parent->order,&ended)) [parent fail:@"parallel child endEncoding order violation"];
    [parent->lock unlock];
}
- (void)forwardInvocation:(NSInvocation *)inv {
    /* This lock also publishes completed lists to endEncoding. It deliberately
       serializes list appends; expensive rendering/translation happens only on replay. */
    if (!parent) return;
    [parent->lock lock];
    @try {
        if (ended || parent->order.closed) { [parent fail:@"call on ended parallel child"]; return; }
        NSMethodSignature *sig=inv.methodSignature;
        NSString *name=NSStringFromSelector(inv.selector);
        if (strcmp(sig.methodReturnType,@encode(void)) || [name hasPrefix:@"n48"] || [name hasPrefix:@"init"]) {
            [parent fail:@"unsupported private parallel child method"]; return;
        }
        NSArray *parts=[name componentsSeparatedByString:@":"];
        NSUInteger count=0; BOOL hasCount=NO;
        for (NSUInteger a=2;a<sig.numberOfArguments;a++) {
            NSString *part=parts[a-2];
            if ([part isEqual:@"count"] || [part isEqual:@"length"]) { [inv getArgument:&count atIndex:a]; hasCount=YES; }
            if ([part isEqual:@"withRange"]) { NSRange r; [inv getArgument:&r atIndex:a]; count=r.length; hasCount=YES; }
        }
        for (NSUInteger a=2;a<sig.numberOfArguments;a++) {
            const char *t=[sig getArgumentTypeAtIndex:a]; while (*t && strchr("rnNoORV",*t)) ++t;
            if (*t!='^' && *t!='*') continue;
            if (!hasCount) { [parent fail:@"parallel pointer argument has no bounded count"]; return; }
            NSUInteger stride=1;
            const char *element=t+1;
            if (*t=='^' && *element!='v') NSGetSizeAndAlignment(element,&stride,NULL);
            size_t bytes;
            if (!n48pr_bytes(count,stride,&bytes)) { [parent fail:@"parallel pointer payload exceeds 64 MiB or overflows"]; return; }
            const void *ptr=NULL; [inv getArgument:&ptr atIndex:a];
            if (bytes && !ptr) { [parent fail:@"null parallel pointer payload"]; return; }
            NSData *copy=bytes?[NSData dataWithBytes:ptr length:bytes]:[NSData dataWithBytes:"" length:1]; [owned addObject:copy];
            if (*element=='@') {
                id const __unsafe_unretained *objects=(id const __unsafe_unretained *)ptr;
                for (NSUInteger k=0;k<count;k++) if(objects[k]) [owned addObject:objects[k]];
            }
            const void *saved=ptr?copy.bytes:NULL; [inv setArgument:&saved atIndex:a];
        }
        [inv retainArguments]; [calls addObject:inv];
    } @finally { [parent->lock unlock]; }
}
@end
@interface N48RenderEncoder (N48ParallelReplay)
- (void)n48ParallelReset;
@end
@implementation N48RenderEncoder (N48ParallelReplay)
- (void)n48ParallelReset {
    [self n48OccEndQuery]; if (_occ) { int endq=0; (void)n48occ_set(_occ,0,0,&endq); }
    _pso=nil; memset(&_sv,0,sizeof _sv); memset(&_sf,0,sizeof _sf);
    for (unsigned i=0;i<_na;i++) _sf.att[i]=_tex[i];
    _m3Uses=nil; _m3Write=NO; _m3Dirty=YES;
    _dsi=n48_dsinfo_default(); memset(_sref,0,sizeof _sref); memset(_bias,0,sizeof _bias);
    memset(_blend,0,sizeof _blend); _cull=MTLCullModeNone; _wind=MTLWindingClockwise;
    _vp=(MTLViewport){0,0,_w,_h,0,1}; _sr=(MTLScissorRect){0,0,_w,_h};
    /* Reset redundancy state so a previous child's descriptor sets cannot leak. */
    if (_dcOn) n48dc_enc_reset_bound(&_dc);
    objc_setAssociatedObject(self,&n48mesh_encoder_key,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
@end
@implementation N48ParallelEncoder
@synthesize label=_label;
- (void)barrierAfterQueueStages:(MTLStages)a beforeStages:(MTLStages)b API_AVAILABLE(macos(26.0)) { (void)a; (void)b; [lock lock]; [self fail:@"Metal 4 queue-stage barriers are unsupported on a parallel encoder"]; [lock unlock]; }
- (id<MTLDevice>)device { return dev; }
- (void)fail:(NSString *)why {
    order.failed=1; if (!failure) failure=why;
    /* Recording failures are published by parent end / commit, never touch cb
       arrays, logging or Vulkan on concurrent recording threads. */
}
- (id<MTLRenderCommandEncoder>)renderCommandEncoder {
    [lock lock]; size_t index;
    if (!n48pr_create(&order,&index)) { [self fail:@"child created after parallel endEncoding"]; [lock unlock]; return nil; }
    N48ParallelChild *c=[N48ParallelChild new]; c->parent=self;
    c->calls=[NSMutableArray array]; c->owned=[NSMutableArray array];
    [children addObject:c]; (void)index; [lock unlock]; return (id)c;
}
- (void)endEncoding {
    [lock lock];
    if (!n48pr_close(&order)) [self fail:@"all children must end before parallel endEncoding (exactly once)"];
    N48CommandBuffer *buffer=cb;
    if (failure) [buffer n48Fail:failure];
    else {
        N48RenderEncoder *direct=[[N48RenderEncoder alloc] initWithCommandBuffer:buffer descriptor:pass];
        if (!direct) [buffer n48Fail:@"parallel render pass creation failed"];
        else {
            for (N48ParallelChild *c in children) {
                [direct n48ParallelReset];
                [buffer n48Retain:c->owned]; [buffer n48Retain:c->calls];
                for (NSInvocation *inv in c->calls) {
                    [inv invokeWithTarget:direct]; inv.target=nil;
                    if ([buffer n48Error]) break;
                }
                if ([buffer n48Error]) break;
            }
            for(NSUInteger i=0;i<8;i++) if(pass.colorAttachments[i].texture) [direct setColorStoreAction:pass.colorAttachments[i].storeAction atIndex:i];
            [direct endEncoding];
        }
    }
    [lock unlock];
}
#define N48PR_STORE(method, expr) - (void)method { [lock lock]; if(order.closed) [self fail:@"store action after parallel endEncoding"]; else { expr; } [lock unlock]; }
N48PR_STORE(setColorStoreAction:(MTLStoreAction)a atIndex:(NSUInteger)i, if(i<8) pass.colorAttachments[i].storeAction=a; else [self fail:@"color store index out of range"])
N48PR_STORE(setColorStoreActionOptions:(MTLStoreActionOptions)a atIndex:(NSUInteger)i, if(i<8) pass.colorAttachments[i].storeActionOptions=a; else [self fail:@"color store index out of range"])
N48PR_STORE(setDepthStoreAction:(MTLStoreAction)a, pass.depthAttachment.storeAction=a)
N48PR_STORE(setDepthStoreActionOptions:(MTLStoreActionOptions)a, pass.depthAttachment.storeActionOptions=a)
N48PR_STORE(setStencilStoreAction:(MTLStoreAction)a, pass.stencilAttachment.storeAction=a)
N48PR_STORE(setStencilStoreActionOptions:(MTLStoreActionOptions)a, pass.stencilAttachment.storeActionOptions=a)
#undef N48PR_STORE
- (void)insertDebugSignpost:(NSString *)s { (void)s; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
@end
@implementation N48CommandBuffer (N48Parallel)
- (id)parallelRenderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d {
    if (!d || (object_getClass(self)!=[N48CommandBuffer class] && object_getClass(self)!=[N48ParallelCommandBuffer class])) {
        [self n48Fail:@"parallel encoder needs an ordinary command buffer and descriptor"]; return nil;
    }
    NSMutableArray *parents=objc_getAssociatedObject(self,&n48pr_parents);
    if (!parents) { parents=[NSMutableArray array]; objc_setAssociatedObject(self,&n48pr_parents,parents,OBJC_ASSOCIATION_RETAIN_NONATOMIC); object_setClass(self,[N48ParallelCommandBuffer class]); }
    for(N48ParallelEncoder *p in parents) { [p->lock lock]; BOOL active=!p->order.closed; [p->lock unlock]; if(active) { [self n48Fail:@"another parallel encoder is still active"]; return nil; } }
    N48ParallelEncoder *p=[N48ParallelEncoder new]; p->cb=self; p->dev=[self device];
    p->lock=[NSRecursiveLock new]; p->children=[NSMutableArray array]; p->pass=[d copy];
    [parents addObject:p]; return p;
}
@end
