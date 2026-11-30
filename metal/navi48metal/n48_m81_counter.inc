/* M81: MTL4 timestamps reuse M77 query storage and resolution (nanoseconds). */
API_AVAILABLE(macos(26.0))
@interface N48M81CounterHeap : NSObject<MTL4CounterHeap> {
@public id<MTLDevice> device; id<MTLCounterSampleBuffer> samples;
@private NSString *_label; NSMutableIndexSet *_valid;
}
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTL4CounterHeapDescriptor *)desc error:(NSError **)error;
- (BOOL)mark:(NSUInteger)index device:(id)dev;
- (void)n48MarkWritten:(NSUInteger)index;
- (NSIndexSet *)n48Valid;
@end
@implementation N48M81CounterHeap
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTL4CounterHeapDescriptor *)desc error:(NSError **)error {
    self=[super init];if(!self)return nil;
    if(![desc isKindOfClass:[MTL4CounterHeapDescriptor class]] || desc.type!=MTL4CounterHeapTypeTimestamp || !desc.count || desc.count>16384) {
        if(error)*error=n48_m4_error(_cmd,@"M81 counter heap requires timestamp type and 1..16384 entries");return nil;
    }
    MTLCounterSampleBufferDescriptor *d=[MTLCounterSampleBufferDescriptor new];
    for(id<MTLCounterSet> set in dev.counterSets)if([set.name isEqual:MTLCommonCounterSetTimestamp]){d.counterSet=set;break;}
    d.sampleCount=desc.count;d.storageMode=MTLStorageModeShared;
    samples=[dev newCounterSampleBufferWithDescriptor:d error:error];if(!samples)return nil;
    device=dev;_valid=[NSMutableIndexSet indexSet];return self;
}
- (NSString *)label { @synchronized(self){return _label;} }
- (void)setLabel:(NSString *)label { @synchronized(self){_label=[label copy];} }
- (NSUInteger)count { return samples.sampleCount; }
- (MTL4CounterHeapType)type { return MTL4CounterHeapTypeTimestamp; }
- (BOOL)mark:(NSUInteger)index device:(id)dev {
    if(dev!=device || index>=self.count)return NO;
    return YES;
}
- (void)n48MarkWritten:(NSUInteger)index { @synchronized(self){[_valid addIndex:index];} }
- (NSIndexSet *)n48Valid { @synchronized(self){return [_valid copy];} }
- (NSData *)resolveCounterRange:(NSRange)range {
    if(range.location>self.count || range.length>self.count-range.location)return nil;
    NSMutableData *data=[[samples resolveCounterRange:range] mutableCopy];if(!data)return nil;
    uint64_t *values=data.mutableBytes;
    @synchronized(self){for(NSUInteger i=0;i<range.length;i++)if(![_valid containsIndex:range.location+i])values[i]=0;}
    return data;
}
- (void)invalidateCounterRange:(NSRange)range {
    if(range.location>self.count || range.length>self.count-range.location){N48_ONCE("M81 counter invalidation range refused");return;}
    @synchronized(self){[_valid removeIndexesInRange:range];}
}
@end
