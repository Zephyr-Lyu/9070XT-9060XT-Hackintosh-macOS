/* M81: selectors witnessed in ref/runtime/m4classes.txt. No private layouts.
 * Typed declarations only; no link dependency on these private classes. */
#import <mach/mach_time.h>
@protocol N48M81FeedbackRuntime <NSObject>
- (instancetype)initWithQueue:(id)queue commitOptions:(id)options internalCompletionHandler:(void (^)(void))handler;
- (id)commitFeedbackDispatch;
- (void)setCommitFeedbackDispatch:(id)value;
- (void)executeBlocksWithCommitFeedback:(id)feedback;
- (void)commandBufferComplete:(uint64_t)start completionTime:(uint64_t)end error:(NSError *)error executeHandlers:(BOOL)execute;
- (double)timePresentCalled;
- (void)waitOnCommandQueue:(id)queue;
- (void)signalOnCommandQueue:(id)queue;
@end
static BOOL n48_m81_method(id object,SEL selector,const char *types) {
    if(!object || ![object respondsToSelector:selector])return NO;
    Method method=class_getInstanceMethod([object class],selector);
    return method && !strcmp(method_getTypeEncoding(method),types);
}
API_AVAILABLE(macos(26.0))
static id n48_m81_feedback(id queue,MTL4CommitOptions *options) {
    Class cls=NSClassFromString(@"_MTL4CommitFeedback"),dispatchClass=NSClassFromString(@"_MTL4CommitFeedbackDispatch");
    if(!cls || !dispatchClass || ![options isKindOfClass:[MTL4CommitOptions class]] ||
       !n48_m81_method(options,@selector(commitFeedbackDispatch),"@16@0:8") ||
       !n48_m81_method(options,@selector(setCommitFeedbackDispatch:),"v24@0:8@16"))goto refuse;
    {
        id<N48M81FeedbackRuntime> dispatch=[(id<N48M81FeedbackRuntime>)options commitFeedbackDispatch];
        if(dispatch && (![dispatch isKindOfClass:dispatchClass] || !n48_m81_method(dispatch,@selector(executeBlocksWithCommitFeedback:),"v24@0:8@16")))goto refuse;
        id<N48M81FeedbackRuntime> feedback=[cls alloc];
        if(!n48_m81_method(feedback,@selector(initWithQueue:commitOptions:internalCompletionHandler:),"@40@0:8@16@24@?32") ||
           !n48_m81_method(feedback,@selector(commandBufferComplete:completionTime:error:executeHandlers:),"v44@0:8Q16Q24@32c40") ||
           !n48_m81_method(feedback,@selector(error),"@16@0:8") ||
           !n48_m81_method(feedback,@selector(GPUStartTime),"d16@0:8") ||
           !n48_m81_method(feedback,@selector(GPUEndTime),"d16@0:8"))goto refuse;
        // The initializer takes ownership of this commit's handler dispatch and
        // clears it on options. Keep the framework object alive until delivery.
        id initialized=[feedback initWithQueue:queue commitOptions:options internalCompletionHandler:nil];
        if(initialized)return initialized;
    }
refuse:
    N48_ONCE("M81 commit refused: framework feedback classes/selectors/encodings differ from the inspected runtime");return nil;
}
static void n48_m81_deliver(id feedback,double start,double end,NSError *error) {
    if(!feedback)return;
    if(![feedback isKindOfClass:NSClassFromString(@"_MTL4CommitFeedback")] ||
       !n48_m81_method(feedback,@selector(commandBufferComplete:completionTime:error:executeHandlers:),"v44@0:8Q16Q24@32c40")) {
        N48_ONCE("M81 feedback refused: completion selector changed");return;
    }
    mach_timebase_info_data_t timebase; mach_timebase_info(&timebase);
    [(id<N48M81FeedbackRuntime>)feedback commandBufferComplete:n48m81_ticks(start,timebase.numer,timebase.denom)
        completionTime:n48m81_ticks(end,timebase.numer,timebase.denom) error:error executeHandlers:YES];
}
