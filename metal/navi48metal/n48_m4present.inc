/* M95: CA's signalOnCommandQueue appends a shared-event transaction to the
 * IOSurface immediately. Never publish an unsignaled self-dependency while
 * importing/submitting that surface. This proxy is used only after retirement.
 * Private calls run on an isolated worker; callers have a finite deadline. */
API_AVAILABLE(macos(26.0))
@interface N48M95DrawableBridge : NSObject {
@public id<MTLDevice> device; NSMutableArray *waits; NSError *error; _Atomic BOOL cancelled;
}
- (id<MTLDevice>)device;
- (void)waitForEvent:(id<MTLEvent>)event value:(uint64_t)value;
- (void)signalEvent:(id<MTLEvent>)event value:(uint64_t)value;
@end
@implementation N48M95DrawableBridge
- (id<MTLDevice>)device { return device; }
- (void)waitForEvent:(id<MTLEvent>)event value:(uint64_t)value {
    @synchronized(self) { if(!atomic_load(&cancelled)) [waits addObject:@[event,@(value)]]; }
}
- (void)signalEvent:(id<MTLEvent>)event value:(uint64_t)value {
    @synchronized(self) {
        if(atomic_load(&cancelled))return;
        if(![event isKindOfClass:NSClassFromString(@"_MTLSharedEvent")]) { error=n48_m4_error(_cmd,@"M95 drawable signal requires shared event");return; }
        // Completion was observed before entering QuartzCore. Set the value
        // before QuartzCore appends the corresponding surface transaction.
        [(id<MTLSharedEvent>)event setSignaledValue:value];
    }
}
@end
API_AVAILABLE(macos(26.0))
static NSArray *n48_m95_drawable(id drawable,id<MTLDevice> device,BOOL signal,NSError **error) {
    N48M95DrawableBridge *bridge=[N48M95DrawableBridge new];bridge->device=device;bridge->waits=[NSMutableArray array];
    dispatch_semaphore_t done=dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        if(signal)[(id<N48M81FeedbackRuntime>)drawable signalOnCommandQueue:bridge];
        else [(id<N48M81FeedbackRuntime>)drawable waitOnCommandQueue:bridge];
        dispatch_semaphore_signal(done);
    });
    if(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,N48M4D_WAIT_MS*NSEC_PER_MSEC))) {
        atomic_store(&bridge->cancelled,YES);
        // Do not acquire the bridge lock: a framework call may itself be stuck.
        if(error)*error=n48_m4_error(@selector(waitForDrawable:),@"M95 drawable bridge exceeded 250 ms; queue failed");
        return nil;
    }
    @synchronized(bridge) { if(bridge->error){if(error)*error=bridge->error;return nil;}return [bridge->waits copy]; }
}

static BOOL n48_m95_event_wait(id<MTLSharedEvent> event,uint64_t value) {
    dispatch_semaphore_t done=dispatch_semaphore_create(0);__block BOOL ok=NO;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        ok=[event waitUntilSignaledValue:value timeoutMS:N48M4D_WAIT_MS];dispatch_semaphore_signal(done);
    });
    return !dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,N48M4D_WAIT_MS*NSEC_PER_MSEC)) && ok;
}
