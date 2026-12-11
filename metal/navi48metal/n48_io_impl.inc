/* M68: CPU pread workers, synchronous existing one-shot upload path. */
#include "n48_io.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

API_AVAILABLE(macos(13.0)) static NSError *n48io_error(NSInteger code,NSString *why) {
    _Static_assert(MTLIOStatusComplete==N48IO_COMPLETE && MTLIOStatusError==N48IO_ERROR && MTLIOStatusCancelled==N48IO_CANCELLED && MTLIOStatusPending==N48IO_PENDING,"IO status ABI"); return [NSError errorWithDomain:MTLIOErrorDomain code:code userInfo:@{NSLocalizedDescriptionKey:why}]; }
API_AVAILABLE(macos(13.0))
@interface N48IOFile : NSObject <MTLIOFileHandle> { @public int fd; uint64_t length; id dev; }
@property(atomic,copy) NSString *label;
@end
@implementation N48IOFile
- (instancetype)init { if((self=[super init]))fd=-1; return self; }
- (void)dealloc { if(fd>=0)close(fd); }
@end
API_AVAILABLE(macos(13.0))
@interface N48IOScratch : NSObject <MTLIOScratchBuffer>
@property(nonatomic,strong) id<MTLBuffer> buffer;
@end
@implementation N48IOScratch @end
API_AVAILABLE(macos(13.0))
@interface N48IOScratchAllocator : NSObject <MTLIOScratchBufferAllocator> { @public id dev; } @end
@implementation N48IOScratchAllocator
- (id<MTLIOScratchBuffer>)newScratchBufferWithMinimumSize:(NSUInteger)n {
    NSError *e=nil; N48Buffer *b=[[N48Buffer alloc] initWithDevice:dev length:MAX(n,4) options:MTLResourceStorageModeShared error:&e];
    if(!b)return nil; N48IOScratch *s=[N48IOScratch new]; s.buffer=(id)b; return s;
}
@end
@class N48IOBuffer;
API_AVAILABLE(macos(13.0))
@interface N48IOQueue : NSObject <MTLIOCommandQueue> {
@public id dev; id<MTLIOScratchBufferAllocator> allocator; dispatch_queue_t worker;
    NSRecursiveLock *lock; NSMutableArray *pending; NSUInteger active,limit;
}
@property(atomic,copy) NSString *label;
- (void)reserve:(N48IOBuffer *)b;
- (void)drain;
@end
API_AVAILABLE(macos(13.0))
@interface N48IOBuffer : NSObject <MTLIOCommandBuffer> {
@public N48IOQueue *queue; NSCondition *condition; n48io_state state;
    BOOL enqueued; NSError *problem; NSMutableArray *ops,*handlers,*statuses;
}
@property(atomic,copy) NSString *label;
- (BOOL)ready;
- (void)run;
- (BOOL)cancelled;
- (void)fail:(NSString *)why;
- (void)record:(NSError *(^)(void))op;
@end
/* Serialize image layout tracking between IO uploads. Other GPU recording must
   start AFTER IO completion; encodeSignalEvent only orders submission, not CPU
   layout bookkeeping. Within the GPU queue copies carry full memory barriers. */
API_AVAILABLE(macos(13.0)) static NSLock *n48io_upload_lock(void) { static NSLock *l; static dispatch_once_t once; dispatch_once(&once,^{l=[NSLock new];}); return l; }
API_AVAILABLE(macos(13.0)) static void n48io_keep_uncertain(id a,id b) {
    static NSMutableArray *lost; static dispatch_once_t once; dispatch_once(&once,^{lost=[NSMutableArray array];});
    @synchronized(lost) { if(a)[lost addObject:a]; if(b)[lost addObject:b]; }
}
API_AVAILABLE(macos(13.0)) static NSError *n48io_read(N48IOFile *f,void *p,NSUInteger size,NSUInteger offset,N48IOBuffer *command) {
    if(![f isKindOfClass:[N48IOFile class]] || f->dev!=command->queue->dev || !n48io_file_range(f->length,offset,size) || (size && !p)) return n48io_error(2,@"invalid IO handle, destination or file range");
    size_t done=0;
    while(done<size) {
        if([command cancelled])return nil;
        size_t chunk=MIN(size-done,1024u*1024u);
        ssize_t n=pread(f->fd,(uint8_t *)p+done,chunk,(off_t)(offset+done));
        if(n<0 && errno==EINTR)continue;
        if(n<=0)return n48io_error(2,n==0?@"unexpected EOF (file changed after open)":[NSString stringWithFormat:@"pread: %s",strerror(errno)]);
        done+=(size_t)n;
    }
    return nil;
}
@implementation N48IOQueue
- (id<MTLIOCommandBuffer>)commandBuffer {
    N48IOBuffer *b=[N48IOBuffer new]; b->queue=self; b->condition=[NSCondition new];
    b->ops=[NSMutableArray array]; b->handlers=[NSMutableArray array]; b->statuses=[NSMutableArray array]; return b;
}
- (id<MTLIOCommandBuffer>)commandBufferWithUnretainedReferences { return [self commandBuffer]; }
- (void)reserve:(N48IOBuffer *)b { [lock lock]; [pending addObject:b]; [self drain]; [lock unlock]; }
- (void)enqueueBarrier { [lock lock]; [pending addObject:[NSNull null]]; [self drain]; [lock unlock]; }
- (void)drain {
    [lock lock];
    while(pending.count) {
        id first=pending[0];
        if(first==[NSNull null]) { if(active)break; [pending removeObjectAtIndex:0]; continue; }
        N48IOBuffer *b=first;
        if(active>=limit || ![b ready])break;
        [pending removeObjectAtIndex:0]; active++;
        dispatch_async(worker,^{ @autoreleasepool {
            [b run]; [self->lock lock]; self->active--; [self drain]; [self->lock unlock];
        }});
    }
    [lock unlock];
}
@end
static VkResult n48io_wait_gpu(void) {
    PFN_vkQueueWaitIdle wait=(PFN_vkQueueWaitIdle)vkGetDeviceProcAddr(N48R.dev,"vkQueueWaitIdle");
    return wait?wait(N48R.q):VK_ERROR_INITIALIZATION_FAILED;
}
@implementation N48IOBuffer
- (BOOL)ready { [condition lock]; BOOL yes=state.committed; [condition unlock]; return yes; }
- (BOOL)cancelled { [condition lock]; BOOL yes=state.cancelled; [condition unlock]; return yes; }
- (MTLIOStatus)status { [condition lock]; MTLIOStatus s=(MTLIOStatus)state.status; [condition unlock]; return s; }
- (NSError *)error { [condition lock]; NSError *e=problem; [condition unlock]; return e; }
- (void)fail:(NSString *)why { [condition lock]; if(!state.done && !problem)problem=n48io_error(2,why); [condition unlock]; }
- (void)record:(NSError *(^)(void))op {
    [condition lock];
    if(state.committed) { if(!state.done && !problem)problem=n48io_error(2,@"IO encoding after commit"); }
    else [ops addObject:[op copy]];
    [condition unlock];
}
- (void)enqueue {
    [condition lock]; BOOL add=!enqueued; enqueued=YES; [condition unlock];
    if(add)[queue reserve:self];
}
- (void)commit {
    [self enqueue]; [condition lock];
    if(!n48io_commit(&state) && !state.done && !problem)problem=n48io_error(2,@"IO command buffer committed twice");
    [condition unlock]; [queue drain];
}
- (void)waitUntilCompleted { [condition lock]; while(!state.done)[condition wait]; [condition unlock]; }
- (void)tryCancel { [condition lock]; n48io_cancel(&state); [condition unlock]; }
- (void)addBarrier { [self record:^NSError *{ return nil; }]; } // commands within a buffer run serially
- (void)addCompletedHandler:(MTLIOCommandBufferHandler)h {
    if(!h)return; [condition lock]; BOOL done=state.done;
    if(!done)[handlers addObject:[h copy]]; [condition unlock];
    if(done)dispatch_async(queue->worker,^{ h(self); });
}
- (void)run {
    NSArray *commands; [condition lock]; commands=[ops copy]; [condition unlock];
    for(NSError *(^op)(void) in commands) {
        if([self cancelled] || self.error)break;
        NSError *e=op(); if(e) { [condition lock]; if(!problem)problem=e; [condition unlock]; break; }
    }
    [condition lock];
    /* Status copies are finalizers, including error/cancellation paths. Use the
       SDK's NSInteger-sized MTLIOStatus, never a guessed 32-bit enum. */
    if(statuses.count) {
        n48_submit_drain();
        n48_qlock(); VkResult r=n48io_wait_gpu();
        if(r!=VK_SUCCESS && !problem)problem=n48io_error(2,@"GPU wait for IO status copy failed");
        MTLIOStatus final=problem?MTLIOStatusError:state.cancelled?MTLIOStatusCancelled:MTLIOStatusComplete;
        if(r==VK_SUCCESS) for(NSArray *copy in statuses) {
            N48Buffer *b=copy[0]; NSUInteger off=[copy[1] unsignedIntegerValue];
            memcpy((uint8_t *)[b contents]+off,&final,sizeof final);
        }
        pthread_mutex_unlock(&N48R.qlock);
    }
    n48io_finish(&state,problem!=nil);
    NSArray *callbacks=[handlers copy]; [handlers removeAllObjects]; [ops removeAllObjects]; [statuses removeAllObjects];
    [condition broadcast]; [condition unlock];
    for(MTLIOCommandBufferHandler h in callbacks)h(self);
}
- (void)loadBytes:(void *)p size:(NSUInteger)n sourceHandle:(id<MTLIOFileHandle>)h sourceHandleOffset:(NSUInteger)o {
    __weak N48IOBuffer *weak=self;
    [self record:^NSError *{ N48IOBuffer *b=weak; return n48io_read((id)h,p,n,o,b); }];
}
- (void)loadBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset size:(NSUInteger)n sourceHandle:(id<MTLIOFileHandle>)h sourceHandleOffset:(NSUInteger)o {
    if(![(id)buffer isKindOfClass:[N48Buffer class]] || buffer.device!=queue->dev || !n48io_range(buffer.length,offset,n)) { [self fail:@"invalid destination buffer range/device"]; return; }
    __weak N48IOBuffer *weak=self;
    [self record:^NSError *{
        N48IOBuffer *b=weak; if(!n)return n48io_read((id)h,NULL,0,o,b);
        /* Buffer CPU writes support arbitrary byte ranges (Vulkan copies require
           4-byte alignment). Drain prior submitted work while excluding submits. */
        N48Buffer *dst=(id)buffer;
        if(![(id)h isKindOfClass:[N48IOFile class]] || ((N48IOFile *)h)->dev!=b->queue->dev || !n48io_file_range(((N48IOFile *)h)->length,o,n))return n48io_error(2,@"invalid IO source range/device");
        if(n>256u*1024u*1024u)return n48io_error(2,@"IO upload exceeds 256 MiB; split the load");
        if(![dst contents]) {
            if((offset|n)&3)return n48io_error(2,@"Private buffer IO requires 4-byte aligned destination offset and size");
            id<MTLIOScratchBuffer> scratch=[b->queue->allocator newScratchBufferWithMinimumSize:n];
            if(!scratch) { [b tryCancel]; return nil; }
            N48Buffer *staging=(id)scratch.buffer;
            if(![staging isKindOfClass:[N48Buffer class]] || [staging device]!=b->queue->dev || ![staging contents] || [staging length]<n)return n48io_error(2,@"invalid scratch buffer");
            NSError *e=n48io_read((id)h,[staging contents],n,o,b); if(e || [b cancelled])return e;
            BOOL ok=n48_oneshot(&e,^(VkCommandBuffer cmd) {
                n48_full_barrier(cmd); VkBufferCopy copy={0,offset,n};
                vkCmdCopyBuffer(cmd,[staging vkBuffer],[dst vkBuffer],1,&copy); n48_full_barrier(cmd);
            });
            if(!ok) { n48io_keep_uncertain(scratch,dst); return n48io_error(2,e.localizedDescription ?: @"Private IO buffer upload failed"); }
            return nil;
        }
        NSMutableData *data=[NSMutableData dataWithLength:n];
        NSError *e=n48io_read((id)h,data.mutableBytes,n,o,b); if(e || [b cancelled])return e;
        n48_submit_drain();
        n48_qlock(); VkResult r=n48io_wait_gpu();
        if(r==VK_SUCCESS)memcpy((uint8_t *)[dst contents]+offset,data.bytes,n);
        pthread_mutex_unlock(&N48R.qlock);
        return r==VK_SUCCESS?nil:n48io_error(2,@"GPU wait before IO buffer write failed");
    }];
}
- (void)loadTexture:(id<MTLTexture>)texture slice:(NSUInteger)slice level:(NSUInteger)level size:(MTLSize)z sourceBytesPerRow:(NSUInteger)row sourceBytesPerImage:(NSUInteger)image destinationOrigin:(MTLOrigin)origin sourceHandle:(id<MTLIOFileHandle>)h sourceHandleOffset:(NSUInteger)o {
    N48Texture *t=(id)texture; uint64_t span=0; BOOL valid=[(id)t isKindOfClass:[N48Texture class]] && [t device]==queue->dev;
    if(valid) {
        valid=level<[t mipmapLevelCount] && level<64 && slice<[t n48Layers] && [t n48Samples]==1 && [t n48CopyAspect] && ![t n48IsIOS];
        if(valid)valid=n48io_range(MAX((NSUInteger)1,t.width>>level),origin.x,z.width) && n48io_range(MAX((NSUInteger)1,t.height>>level),origin.y,z.height) && n48io_range(MAX((NSUInteger)1,t.depth>>level),origin.z,z.depth);
        if(valid && [t n48IsBC]) {
            n48bc_pitch p; const uint64_t dims[3]={MAX((NSUInteger)1,t.width>>level),MAX((NSUInteger)1,t.height>>level),MAX((NSUInteger)1,t.depth>>level)}, org[3]={origin.x,origin.y,origin.z}, sz[3]={z.width,z.height,z.depth};
            valid=n48bc_region(dims,org,sz) && n48bc_pitches([t bytesPerPixel],z.width,z.height,z.depth,row,image,1,&p); if(valid)span=p.span;
        } else if(valid) valid=n48io_pitch(z.width,z.height,z.depth,[t bytesPerPixel],row,image,&span);
    }
    if(!valid || span>256u*1024u*1024u) { [self fail:@"invalid IO texture region/pitches, host-backed texture, or upload over 256 MiB"]; return; }
    __weak N48IOBuffer *weak=self;
    [self record:^NSError *{
        N48IOBuffer *b=weak;
        if(![(id)h isKindOfClass:[N48IOFile class]] || ((N48IOFile *)h)->dev!=b->queue->dev || !n48io_file_range(((N48IOFile *)h)->length,o,span))return n48io_error(2,@"invalid texture IO source range/device");
        id<MTLIOScratchBuffer> scratch=[b->queue->allocator newScratchBufferWithMinimumSize:(NSUInteger)span];
        if(!scratch) { [b tryCancel]; return nil; }
        N48Buffer *staging=(id)scratch.buffer;
        if(![staging isKindOfClass:[N48Buffer class]] || [staging device]!=b->queue->dev || ![staging contents] || [staging length]<span) return n48io_error(2,@"scratch allocator returned an invalid buffer");
        NSError *e=n48io_read((id)h,[staging contents],(NSUInteger)span,o,b); if(e || [b cancelled])return e;
        NSLock *upload=n48io_upload_lock(); [upload lock];
        BOOL ok=n48_oneshot(&e,^(VkCommandBuffer cmd) {
            n48_full_barrier(cmd); n48_tex_to(cmd,t,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy region=n48_bic(t,0,row,image,level,slice,origin,z);
            vkCmdCopyBufferToImage(cmd,[staging vkBuffer],[t vkImage],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
            n48_full_barrier(cmd);
        });
        [upload unlock];
        if(!ok) { n48io_keep_uncertain(scratch,t); return n48io_error(2,e.localizedDescription ?: @"texture upload failed"); }
        return nil;
    }];
}
- (void)copyStatusToBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)o {
    [condition lock];
    if(state.committed || ![(id)buffer isKindOfClass:[N48Buffer class]] || buffer.device!=queue->dev || !buffer.contents || o%sizeof(MTLIOStatus) || !n48io_range(buffer.length,o,sizeof(MTLIOStatus))) {
        if(!state.done && !problem)problem=n48io_error(2,@"invalid IO status copy (mapped buffer, aligned MTLIOStatus required)");
    } else [statuses addObject:@[buffer,@(o)]];
    [condition unlock];
}
- (void)waitForEvent:(id<MTLSharedEvent>)e value:(uint64_t)v {
    __weak N48IOBuffer *weak=self;
    [self record:^NSError *{
        N48IOBuffer *b=weak; if(![e respondsToSelector:@selector(signaledValue)])return n48io_error(2,@"invalid shared event");
        while(e.signaledValue<v) { if([b cancelled])break; usleep(1000); } return nil;
    }];
}
- (void)signalEvent:(id<MTLSharedEvent>)e value:(uint64_t)v {
    [self record:^NSError *{ if(![e respondsToSelector:@selector(setSignaledValue:)])return n48io_error(2,@"invalid shared event"); if(e.signaledValue<v)e.signaledValue=v; return nil; }];
}
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
@end
@implementation Navi48Device (N48IO)
- (id)newIOCommandQueueWithDescriptor:(MTLIOCommandQueueDescriptor *)d error:(NSError **)error API_AVAILABLE(macos(13.0)) {
    if(!d || d.type>MTLIOCommandQueueTypeSerial || d.type<0 || d.priority<0 || d.priority>MTLIOPriorityLow) { if(error)*error=n48io_error(2,@"invalid IO queue descriptor"); return nil; }
    N48IOQueue *q=[N48IOQueue new]; q->dev=self; q->lock=[NSRecursiveLock new]; q->pending=[NSMutableArray array];
    q->limit=d.type==MTLIOCommandQueueTypeSerial?1:MIN(d.maxCommandBufferCount ?: 8,64);
    if(d.maxCommandsInFlight)q->limit=MIN(q->limit,d.maxCommandsInFlight);
    qos_class_t qos=d.priority==MTLIOPriorityHigh?QOS_CLASS_USER_INITIATED:d.priority==MTLIOPriorityLow?QOS_CLASS_UTILITY:QOS_CLASS_DEFAULT;
    q->worker=dispatch_queue_create("N48.MTLIO",dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_CONCURRENT,qos,0));
    q->allocator=d.scratchBufferAllocator;
    if(!q->allocator) { N48IOScratchAllocator *a=[N48IOScratchAllocator new]; a->dev=self; q->allocator=a; }
    return q;
}
- (id)newIOFileHandleWithURL:(NSURL *)url error:(NSError **)error API_AVAILABLE(macos(13.0)) {
    if(!url.isFileURL) { if(error)*error=n48io_error(1,@"IO handle requires a local regular file URL"); return nil; }
    int fd=open(url.fileSystemRepresentation,O_RDONLY|O_CLOEXEC|O_NONBLOCK); struct stat st;
    if(fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<0) { if(fd>=0)close(fd); if(error)*error=n48io_error(1,@"cannot open regular IO source file"); return nil; }
    N48IOFile *f=[N48IOFile new]; f->fd=fd; f->length=(uint64_t)st.st_size; f->dev=self; return f;
}
- (id)newIOHandleWithURL:(NSURL *)url error:(NSError **)e API_AVAILABLE(macos(13.0)) { return [self newIOFileHandleWithURL:url error:e]; }
- (id)newIOFileHandleWithURL:(NSURL *)url compressionMethod:(MTLIOCompressionMethod)m error:(NSError **)e API_AVAILABLE(macos(13.0)) {
    (void)url; (void)m; if(e)*e=n48io_error(2,@"Apple MTLIO chunked compression container is not specified by the SDK; compressed handles are unsupported"); return nil;
}
- (id)newIOHandleWithURL:(NSURL *)url compressionMethod:(MTLIOCompressionMethod)m error:(NSError **)e API_AVAILABLE(macos(13.0)) { return [self newIOFileHandleWithURL:url compressionMethod:m error:e]; }
@end
