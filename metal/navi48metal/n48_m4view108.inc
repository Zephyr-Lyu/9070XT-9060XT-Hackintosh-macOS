/* M108: pool-owned IDs and retained image views. M109 adds exact linear
 * aliases; ordinary staged buffer textures still cannot supply coherent views.
 */
API_AVAILABLE(macos(26.0))
@interface N48M108TextureViewPool : NSObject <MTLTextureViewPool> {
    id<MTLDevice> _device;NSString *_label;NSMutableArray *_views;
    NSUInteger _count;uint64_t _base;void *_identities;
}
- (instancetype)initWithDevice:(id<MTLDevice>)device descriptor:(MTLResourceViewPoolDescriptor *)descriptor error:(NSError **)error;
@end
@implementation N48M108TextureViewPool
- (instancetype)initWithDevice:(id<MTLDevice>)device descriptor:(MTLResourceViewPoolDescriptor *)descriptor error:(NSError **)error {
    self=[super init];if(!self)return nil;
    if(![descriptor isKindOfClass:[MTLResourceViewPoolDescriptor class]] || !descriptor.resourceViewCount || descriptor.resourceViewCount>=N48M3H_TEX_SLOTS) {
        if(error)*error=n48_err(108,@"M108 texture view pool count must be 1..131071");return nil;
    }
    MTLResourceViewPoolDescriptor *d=[descriptor copy];
    if(!n48_m3_heap_ensure(device)){if(error)*error=n48_err(108,@"M108 texture view pool requires the enabled image descriptor heap");return nil;}
    _device=device;_label=[d.label copy];_count=d.resourceViewCount;
    _identities=calloc(_count,sizeof(uint64_t));_views=[NSMutableArray arrayWithCapacity:_count];
    if(!_identities || !_views){if(error)*error=n48_err(108,@"M108 texture view pool allocation failed");return nil;}
    for(NSUInteger i=0;i<_count;i++)[_views addObject:[NSNull null]];
    _base=[[N48M4Registry shared] n48ReserveViews:_count identities:_identities];
    if(!_base){if(error)*error=n48_err(108,@"M108 no contiguous texture ID range remains");return nil;}
    if(error)*error=nil;return self;
}
- (void)dealloc {
    if(_base)[[N48M4Registry shared] n48RetireViews:_base count:_count identities:_identities];
    free(_identities);
}
- (id<MTLDevice>)device {return _device;}
- (NSString *)label {return _label;}
- (NSUInteger)resourceViewCount {return _count;}
- (MTLResourceID)baseResourceID {return (MTLResourceID){_base};}
- (BOOL)n48Accepts:(N48Texture *)view {
    if(!view)return YES;
    if(![view isKindOfClass:[N48Texture class]] || [view device]!=_device || ([[view n48Base] buffer] && ![[view n48Base] isKindOfClass:[N48M109BufferTexture class]]))return NO;
    return [view vkView] && (!([view usage]&MTLTextureUsageShaderWrite) || (N48M3H.storage && [view n48M3StorageView]));
}
- (MTLResourceID)n48Put:(N48Texture *)view atIndex:(NSUInteger)index {
    if(index>=_count || ![self n48Accepts:view]) {N48_ONCE("M109 pool view requires a local image or validated linear alias, valid index and supported storage view");return (MTLResourceID){0};}
    @synchronized(self) {
        uint64_t value=_base+index,identity=(uint64_t)(uintptr_t)_identities+index*sizeof(uint64_t);
        if(![[N48M4Registry shared] n48SetView:view handle:value identity:identity])return (MTLResourceID){0};
        _views[index]=view ?: (id)[NSNull null];return (MTLResourceID){value};
    }
}
- (MTLResourceID)setTextureView:(id<MTLTexture>)texture atIndex:(NSUInteger)index {
    N48_M4_GUARD(((MTLResourceID){0}));return [self n48Put:(id)texture atIndex:index];
}
- (MTLResourceID)setTextureView:(id<MTLTexture>)texture descriptor:(MTLTextureViewDescriptor *)descriptor atIndex:(NSUInteger)index {
    N48_M4_GUARD(((MTLResourceID){0}));
    if(index>=_count || !texture || ![self n48Accepts:(id)texture] || ![descriptor isKindOfClass:[MTLTextureViewDescriptor class]])return (MTLResourceID){0};
    MTLTextureViewDescriptor *d=[descriptor copy];
    N48Texture *view=(id)[texture newTextureViewWithPixelFormat:d.pixelFormat textureType:d.textureType levels:d.levelRange slices:d.sliceRange swizzle:d.swizzle];
    return view?[self n48Put:view atIndex:index]:(MTLResourceID){0};
}
- (MTLResourceID)setTextureViewFromBuffer:(id<MTLBuffer>)buffer descriptor:(MTLTextureDescriptor *)descriptor offset:(NSUInteger)offset bytesPerRow:(NSUInteger)bytesPerRow atIndex:(NSUInteger)index {
    N48_M4_GUARD(((MTLResourceID){0}));
    if(index>=_count || ![buffer isKindOfClass:[N48Buffer class]] || buffer.device!=_device)return (MTLResourceID){0};
    N48Texture *view=[[N48M109BufferTexture alloc]initWithBuffer:(id)buffer descriptor:descriptor offset:offset row:bytesPerRow];
    if(!view){N48_ONCE("M109 pool buffer alias requires Shared RGBA8Uint 2D read/write, exact linear pitch, compatible memory and complete allocation extent");return (MTLResourceID){0};}
    return [self n48Put:view atIndex:index];
}
- (MTLResourceID)copyResourceViewsFromPool:(id<MTLResourceViewPool>)sourcePool sourceRange:(NSRange)range destinationIndex:(NSUInteger)index {
    N48_M4_GUARD(((MTLResourceID){0}));
    if(![sourcePool isKindOfClass:[N48M108TextureViewPool class]] || sourcePool.device!=_device)return (MTLResourceID){0};
    N48M108TextureViewPool *source=(id)sourcePool;
    if(!n48m108_view_range(source->_count,range.location,range.length) || !n48m108_view_range(_count,index,range.length) || index>=_count)return (MTLResourceID){0};
    /* Snapshot before locking destination: memmove semantics for overlap, no
     * opposing pool-lock order, and copied views outlive their source pool. */
    NSArray *snapshot;@synchronized(source){snapshot=[source->_views subarrayWithRange:range];}
    @synchronized(self) {
        for(NSUInteger i=0;i<range.length;i++) {
            id view=snapshot[i];if(![self n48Put:view==[NSNull null]?nil:view atIndex:index+i]._impl)return (MTLResourceID){0};
        }
        return (MTLResourceID){_base+index};
    }
}
@end
