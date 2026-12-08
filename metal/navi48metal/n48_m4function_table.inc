static NSMapTable *n48_m95_tables;
@implementation N48M95FunctionTable
+ (instancetype)wrap:(id)value intersection:(BOOL)isIntersection {
    if(!value)return nil;
    static dispatch_once_t once;dispatch_once(&once,^{n48_m95_tables=[NSMapTable strongToWeakObjectsMapTable];});
    N48M95FunctionTable *wrapper=[self new];wrapper->table=value;wrapper->intersection=isIntersection;
    @synchronized(n48_m95_tables) {
        static uint64_t next=UINT64_C(0x9540000000000000);
        if(next==UINT64_MAX)return nil;
        wrapper->token=++next;[n48_m95_tables setObject:wrapper forKey:@(wrapper->token)];
    }
    return wrapper;
}
+ (instancetype)lookup:(uint64_t)value device:(id)device {
    @synchronized(n48_m95_tables) {
        N48M95FunctionTable *wrapper=[n48_m95_tables objectForKey:@(value)];
        return wrapper && [wrapper->table device]==device?wrapper:nil;
    }
}
- (BOOL)conformsToProtocol:(Protocol *)p {
    return p==@protocol(MTLResource) || p==(intersection?@protocol(MTLIntersectionFunctionTable):@protocol(MTLVisibleFunctionTable)) || [super conformsToProtocol:p];
}
- (MTLResourceID)gpuResourceID { return (MTLResourceID){token}; }
- (id)forwardingTargetForSelector:(SEL)selector { return [table respondsToSelector:selector]?table:[super forwardingTargetForSelector:selector]; }
- (BOOL)respondsToSelector:(SEL)selector { return [super respondsToSelector:selector] || [table respondsToSelector:selector]; }
@end
