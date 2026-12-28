//
//  Navi48HeapSampler.m — MTLHeap, MTLSamplerState, MTLDepthStencilState.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

@implementation N48Heap {
    id _dev; NSString *_lbl; NSUInteger _size, _purge; unsigned _st, _cc, _hz; N48HeapAlloc _ha;
}
- (instancetype)initWithDevice:(id)dev descriptor:(MTLHeapDescriptor *)d {
    self = [super init]; if (!self) return nil;
    NSUInteger sz = d.size; unsigned st = (unsigned)d.storageMode, cc = (unsigned)d.cpuCacheMode, hz = (unsigned)d.hazardTrackingMode;
    #define HFAIL(...) do { N48LOG("newHeapWithDescriptor: NIL: " __VA_ARGS__); return nil; } while (0)
    if (d.type != MTLHeapTypeAutomatic) HFAIL("heap type %lu: only automatic heaps exist here (no aliasing, no placement)", (unsigned long)d.type);
    if (!sz) HFAIL("size 0");
    if (st > 2) HFAIL("storage mode %u (Memoryless) not supported", st);
    if (hz > 2) HFAIL("hazard tracking mode %u", hz);
    sz = n48_alup(sz, N48_HEAP_PAGE);
    if (sz > N48_HEAP_MAX) HFAIL("size %lu > %llu", (unsigned long)sz, N48_HEAP_MAX);
    #undef HFAIL
    _dev = dev; _size = sz; _st = st; _cc = cc; _hz = hz ? hz : 1; _purge = 2; n48ha_init(&_ha, sz);
    atomic_fetch_add(&n48_alloc_total, (uint64_t)_size);
    N48LOG("N48Heap %p: %lu bytes storage %u cache %u hazard %u (budget object, no memory)", (__bridge void *)self, (unsigned long)_size, _st, _cc, _hz);
    return self;
}
- (void)dealloc { if (_size) atomic_fetch_sub(&n48_alloc_total, (uint64_t)_size); n48ha_destroy(&_ha); }
- (void)doesNotRecognizeSelector:(SEL)sel {
    N48LOG("UNRECOGNIZED selector %s on N48Heap", sel_getName(sel));
    [super doesNotRecognizeSelector:sel];
}
// first fit by offset (n48_heapalloc.h); returns NO when no gap holds `sz` at an `al`-aligned offset
- (BOOL)n48AllocSize:(NSUInteger)sz align:(NSUInteger)al offset:(NSUInteger *)off id:(uint64_t *)bid {
    @synchronized (self) { uint64_t o; if (!n48ha_alloc(&_ha, sz, al, &o, bid)) return NO; *off = (NSUInteger)o; return YES; }
}
- (void)n48Free:(uint64_t)bid { @synchronized (self) { n48ha_free(&_ha, bid); } }
- (BOOL)n48OptionsOK:(NSUInteger)o what:(const char *)what {
    unsigned st = (unsigned)((o >> 4) & 0xF), cc = (unsigned)(o & 0xF), hz = (unsigned)((o >> 8) & 3);
    if (st != _st || cc != _cc || (hz && hz != _hz)) {
        N48LOG("heap %s NIL: requested storage %u cache %u hazard %u does not match the heap's %u / %u / %u (Apple's validation layer aborts on this)", what, st, cc, hz, _st, _cc, _hz); return NO; }
    return YES;
}
- (id)newBufferWithLength:(NSUInteger)len options:(MTLResourceOptions)o {
    if (!len || len > _size || ![self n48OptionsOK:o what:"newBufferWithLength:options:"]) { if (!len || len > _size) N48LOG("heap newBufferWithLength: NIL: length %lu (heap %lu)", (unsigned long)len, (unsigned long)_size); return nil; }
    NSUInteger off; uint64_t bid;
    if (![self n48AllocSize:len align:N48_HEAP_ALIGN offset:&off id:&bid]) { N48LOG("heap newBufferWithLength: NIL: no gap for %lu bytes (used %lu of %lu)", (unsigned long)len, (unsigned long)_ha.used, (unsigned long)_size); return nil; }
    NSError *e = nil; NSUInteger ro = ((NSUInteger)_st << 4) | _cc | ((NSUInteger)_hz << 8);
    N48Buffer *b = [[N48Buffer alloc] initWithDevice:_dev length:len options:ro error:&e];
    if (!b) { [self n48Free:bid]; N48LOG("heap newBuffer: failed: %s", e.localizedDescription.UTF8String); return nil; }
    [b n48AdoptHeap:self offset:off size:len bid:bid];
    return b;
}
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)td {
    NSUInteger sz, al;
    if (!n48_heap_tex_sa(td, &sz, &al)) { N48LOG("heap newTextureWithDescriptor NIL: pf %lu not supported", (unsigned long)td.pixelFormat); return nil; }
    if (![self n48OptionsOK:((NSUInteger)td.storageMode << 4) | (NSUInteger)td.cpuCacheMode | ((NSUInteger)td.hazardTrackingMode << 8) what:"newTextureWithDescriptor:"]) return nil;
    NSUInteger off; uint64_t bid;
    if (sz > _size || ![self n48AllocSize:sz align:al offset:&off id:&bid]) { N48LOG("heap newTextureWithDescriptor NIL: no gap for %lu bytes (used %lu of %lu)", (unsigned long)sz, (unsigned long)_ha.used, (unsigned long)_size); return nil; }
    MTLTextureDescriptor *c = [td copy]; c.hazardTrackingMode = (MTLHazardTrackingMode)_hz;
    NSError *e = nil; N48Texture *t = [[N48Texture alloc] initWithDevice:_dev descriptor:c error:&e];
    if (!t) { [self n48Free:bid]; N48LOG("heap newTextureWithDescriptor NIL: pf %lu %lux%lu (%s)", (unsigned long)td.pixelFormat, (unsigned long)td.width, (unsigned long)td.height, e.localizedDescription.UTF8String); return nil; }
    [t n48AdoptHeap:self offset:off size:sz bid:bid];
    return t;
}
// offset (placement) variants: an Apple-silicon Mac returns nil for them on an automatic heap
- (id)newBufferWithLength:(NSUInteger)l options:(MTLResourceOptions)o offset:(NSUInteger)off { (void)l; (void)o; (void)off; N48_ONCE("heap newBufferWithLength:options:offset: on an automatic heap: nil (as an Apple-silicon Mac)"); return nil; }
- (id)newBufferWithLength:(NSUInteger)l options:(MTLResourceOptions)o atOffset:(NSUInteger)off { (void)l; (void)o; (void)off; N48_ONCE("heap newBufferWithLength:options:atOffset: on an automatic heap: nil"); return nil; }
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off { (void)d; (void)off; N48_ONCE("heap newTextureWithDescriptor:offset: on an automatic heap: nil (as an Apple-silicon Mac)"); return nil; }
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d atOffset:(NSUInteger)off { (void)d; (void)off; N48_ONCE("heap newTextureWithDescriptor:atOffset: on an automatic heap: nil"); return nil; }
- (NSUInteger)maxAvailableSizeWithAlignment:(NSUInteger)al { @synchronized (self) { return (NSUInteger)n48ha_maxavail(&_ha, al); } }
- (NSUInteger)setPurgeableState:(NSUInteger)st {
    @synchronized (self) { NSUInteger prev = _purge; if (st >= 2 && st <= 4) _purge = st; N48_ONCE("heap setPurgeableState: tracked as a flag only (no memory is ever reclaimed)"); return prev; }
}
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)size { return _size; }
- (NSUInteger)usedSize { @synchronized (self) { return (NSUInteger)_ha.used; } }
- (NSUInteger)currentAllocatedSize { return _size; }
- (NSUInteger)allocatedSize { return _size; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)_st; }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)_cc; }
- (MTLHazardTrackingMode)hazardTrackingMode { return (MTLHazardTrackingMode)_hz; }
- (NSUInteger)resourceOptions { return ((NSUInteger)_st << 4) | _cc | ((NSUInteger)_hz << 8); }
- (NSUInteger)unfilteredResourceOptions { return [self resourceOptions]; }
- (MTLHeapType)type { return MTLHeapTypeAutomatic; }
- (NSUInteger)protectionOptions { return 0; }
- (uint64_t)gpuAddress { N48_ONCE("heap gpuAddress: no GPU virtual address is exported; 0"); return 0; }
- (uint64_t)memoryPoolId { return 0; }
// -[_MTLHeap description] calls -formattedDescription: (found on an Apple-silicon Mac: it sends -usedSize and more); a plain string here, NOT [self description] (recursion)
- (NSString *)formattedDescription:(NSUInteger)indent { (void)indent; return [NSString stringWithFormat:@"<N48Heap: %p> size %lu used %lu storage %u cache %u hazard %u label %@", (__bridge void *)self, (unsigned long)_size, (unsigned long)[self usedSize], _st, _cc, _hz, _lbl]; }
@end

// ---------------------------------------------------------------------------------------------------------------
#include "n48_heap_memory.inc" // M65 implementation
#include "n48_ps260.inc" // Placement sparse buffers
VkSampler n48_make_sampler(const N48SampCfg *c, NSError **err) {
    if (!n48_radv_open(err)) return VK_NULL_HANDLE;
    VkSamplerAddressMode am[3]; int in[3] = { c->as, c->at, c->ar }; BOOL zero = NO;
    for (int i = 0; i < 3; i++) switch (in[i]) {
        case 0: am[i] = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; break;   // MTLSamplerAddressModeClampToEdge
        case 1: am[i] = VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE; break;   // (tests/card/suite address_modes) MirrorClampToEdge gave a NIL sampler. RADV maps the mode itself (radv_tex_wrap) whatever the device was created with
        case 2: am[i] = VK_SAMPLER_ADDRESS_MODE_REPEAT; break;
        case 3: am[i] = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; break;
        case 4: am[i] = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER; zero = YES; break;   // ClampToZero
        case 5: am[i] = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER; break;                // ClampToBorderColor
        default: if (err) *err = n48_err(70, [NSString stringWithFormat:@"sampler address mode %d (MirrorClampToEdge) not supported", in[i]]); return VK_NULL_HANDLE;
    }
    VkBorderColor bc = zero || c->border == 0 ? VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK : c->border == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    if (c->customInteger) bc=(VkBorderColor)(bc+1); // GL integer samplers need the corresponding INT standard border.
    VkSamplerCreateInfo sc = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = c->magF ? VK_FILTER_LINEAR : VK_FILTER_NEAREST, .minFilter = c->minF ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .mipmapMode = c->mipF == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = am[0], .addressModeV = am[1], .addressModeW = am[2],
        .compareEnable = c->cmp > 0, .compareOp = (VkCompareOp)c->cmp,   // MTLCompareFunction 0..7 == VkCompareOp 0..7 (Never..Always); Never = no compare
        .minLod = c->mipF == 0 || c->unnorm ? 0.0f : c->lodMin, .maxLod = c->mipF == 0 || c->unnorm ? 0.0f : (c->lodMax > 1000.0f ? 1000.0f : c->lodMax),
        .borderColor = bc, .unnormalizedCoordinates = c->unnorm };
    if (n48m145_aniso && c->aniso > 1.0f && !c->unnorm) {   // maxAnisotropy was ignored
        sc.anisotropyEnable = VK_TRUE; sc.maxAnisotropy = c->aniso < N48R.lim.maxSamplerAnisotropy ? c->aniso : N48R.lim.maxSamplerAnisotropy;
    }
    if (c->unnorm && c->magF != c->minF) { if (err) *err = n48_err(71, @"unnormalized-coordinate sampler needs min filter == mag filter"); return VK_NULL_HANDLE; }
    if (c->custom && !zero) { sc.pNext=c->custom; sc.borderColor=c->customInteger?VK_BORDER_COLOR_INT_CUSTOM_EXT:VK_BORDER_COLOR_FLOAT_CUSTOM_EXT; }
    VkSampler s = VK_NULL_HANDLE; VkResult r = vkCreateSampler(N48R.dev, &sc, NULL, &s);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(72, [NSString stringWithFormat:@"vkCreateSampler = %d", r]); return VK_NULL_HANDLE; }
    return s;
}
@implementation N48SamplerState
- (instancetype)initWithDevice:(id)dev descriptor:(MTLSamplerDescriptor *)d error:(NSError **)err {
    self = [super init]; if (!self) return nil;
    _dev = dev; _lbl = [d.label copy];
    if (atomic_load_explicit(&n48gl_live, memory_order_relaxed)) {
        _gl92Desc = [d copy];
        if (n48gl92_uint(d,@"forceSeamsOnCubemapFiltering")) N48_ONCE("GL forced cube seams require VK_EXT_non_seamless_cube_map; sampling remains seamless");
    }
    N48SampCfg c = { .minF = (int)d.minFilter, .magF = (int)d.magFilter, .mipF = (int)d.mipFilter, .as = (int)d.sAddressMode, .at = (int)d.tAddressMode,
        .ar = (int)d.rAddressMode, .border = (int)d.borderColor, .cmp = (int)d.compareFunction, .unnorm = !d.normalizedCoordinates, .lodMin = d.lodMinClamp, .lodMax = d.lodMaxClamp };
    #include "n48_gl109_sampler.inc"
    #include "n48_gl108_sampler.inc"
    c.aniso = (float)d.maxAnisotropy;
    if (d.maxAnisotropy > 1 && !n48m145_aniso) N48_ONCE("sampler: maxAnisotropy %lu ignored (samplerAnisotropy not enabled in this process)", (unsigned long)d.maxAnisotropy);
    _s = n48_make_sampler(&c, err);
    if (!_s) return nil;
    _uid = atomic_fetch_add(&n48_uid_ctr, 1) + 1;
    N48LOGR("N48SamplerState %p: vk %p (min %d mag %d mip %d addr %d/%d/%d cmp %d %s)", (__bridge void *)self, (void *)_s, c.minF, c.magF, c.mipF, c.as, c.at, c.ar, c.cmp, c.unnorm ? "unnormalized" : "normalized");
    return self;
}
- (uint64_t)n48KeyId { return _uid; }
- (void)dealloc { if (N48R.ok && _s) vkDestroySampler(N48R.dev, _s, NULL); }
N48_DNR(N48SamplerState)
- (VkSampler)vkSampler { return _s; }
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
#include "n48_gl92_sampler.inc"
@end
N48DSInfo n48_dsinfo_default(void) { return (N48DSInfo){ N48DS_CMP_ALWAYS, 0, { N48DS_CMP_ALWAYS, 0, 0, 0 }, { N48DS_CMP_ALWAYS, 0, 0, 0 }, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu }; }
@implementation N48DepthStencilState
- (instancetype)initWithDevice:(id)dev descriptor:(MTLDepthStencilDescriptor *)d {
    self = [super init]; if (!self) return nil;
    _dev = dev; _d = [d copy]; _lbl = [d.label copy];
    _info = n48_dsinfo_default();
    _info.cmp = (unsigned long)d.depthCompareFunction; _info.write = d.depthWriteEnabled ? 1 : 0;   // bundle 10
    MTLStencilDescriptor *fs = d.frontFaceStencil, *bs = d.backFaceStencil;   // nil = Always / Keep / masks all ones
    if (fs) { _info.f = (n48ds_face_in_t){ (unsigned long)fs.stencilCompareFunction, (unsigned long)fs.stencilFailureOperation, (unsigned long)fs.depthFailureOperation, (unsigned long)fs.depthStencilPassOperation }; _info.fRead = fs.readMask; _info.fWrite = fs.writeMask; }
    if (bs) { _info.b = (n48ds_face_in_t){ (unsigned long)bs.stencilCompareFunction, (unsigned long)bs.stencilFailureOperation, (unsigned long)bs.depthFailureOperation, (unsigned long)bs.depthStencilPassOperation }; _info.bRead = bs.readMask; _info.bWrite = bs.writeMask; }
    N48LOG("N48DepthStencilState %p: depth compare %lu write %d; stencil front cmp %lu ops %lu/%lu/%lu masks %x/%x, back cmp %lu ops %lu/%lu/%lu masks %x/%x (used by pipelines with a depth/stencil attachment)", (__bridge void *)self,
           _info.cmp, _info.write, _info.f.cmp, _info.f.fail, _info.f.dfail, _info.f.pass, _info.fRead, _info.fWrite, _info.b.cmp, _info.b.fail, _info.b.dfail, _info.b.pass, _info.bRead, _info.bWrite);
    return self;
}
- (uint64_t)gpuResourceID { return 0; }   // Metal 145 (census); MTLResourceID is one 64-bit word
N48_DNR(N48DepthStencilState)
- (MTLDepthStencilDescriptor *)n48Descriptor { return _d; }
- (N48DSInfo)n48Info { return _info; }
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
@end
@implementation N48Fence
- (instancetype)initWithDevice:(id)dev { self = [super init]; if (!self) return nil; _dev = dev; return self; }
N48_DNR(N48Fence)
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
@end
