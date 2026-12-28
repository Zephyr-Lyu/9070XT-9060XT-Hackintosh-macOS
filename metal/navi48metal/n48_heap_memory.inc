// M65. Included twice: declarations before resources, implementation after the
// legacy WindowServer heap. No constructor duplicates and no non-heap allocation edits.
#ifndef N48_HEAP_MEMORY_DECLARED
#define N48_HEAP_MEMORY_DECLARED
#include "n48_heap_memory.h"
@interface N48MemoryHeap : N48Heap
- (instancetype)initWithDevice:(id)dev descriptor:(MTLHeapDescriptor *)d;
- (BOOL)n48Bind:(id)resource buffer:(VkBuffer)b image:(VkImage)i requirements:(VkMemoryRequirements)r map:(void **)map;
- (BOOL)n48Activate:(uint64_t)bid;
- (VkDeviceMemory)n48PSMemory;   // The heap's Vulkan memory (placement sparse binds)
- (BOOL)n48PSPlacement;          // A Placement heap
@end
typedef struct {
    __unsafe_unretained N48MemoryHeap *heap;
    uint64_t offset;
    BOOL query, valid;
    unsigned storage;
    MTLSizeAndAlign answer;
} N48HeapContext;
N48_SHARED extern __thread N48HeapContext *n48_heap_context;
N48_SHARED int n48_heap_memory_type(unsigned storage);
N48_SHARED BOOL n48_heap_capture(id resource, VkBuffer b, VkImage i, VkMemoryRequirements r, void **map);
N48_SHARED BOOL n48_heap_touch(N48Heap *heap, uint64_t bid);
// Counts every change of which placed objects are active, in any heap. An object that was active when the counter had the value in `seen` is
// still active while the counter has not moved, and activating it again would change nothing: the walk over the heap's blocks is skipped.
N48_SHARED extern _Atomic uint64_t n48_heap_epoch;
N48_SHARED BOOL n48_heap_touch_seen(N48Heap *heap, uint64_t bid, uint64_t *seen);
N48_SHARED void n48_heap_alias(id resource, N48Heap *heap);
#else
__thread N48HeapContext *n48_heap_context;
// Monotonic: once a real heap can escape to a caller, keep the full lifetime
// checks even if all heaps subsequently go away.
static _Atomic int n48_heap_seen;
// Query required (not preferred) dedicated allocation independently of the pool
// switch. A dedicated-only resource cannot legally be placed in this heap.
static BOOL n48_heap_requirements(VkBuffer b, VkImage i, VkMemoryRequirements *r) {
    VkMemoryDedicatedRequirements d = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS };
    VkMemoryRequirements2 r2 = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, .pNext = &d };
    if (b) {
        PFN_vkGetBufferMemoryRequirements2 fn = (PFN_vkGetBufferMemoryRequirements2)vkGetDeviceProcAddr(N48R.dev, "vkGetBufferMemoryRequirements2");
        if (!fn) return NO;
        VkBufferMemoryRequirementsInfo2 info = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = b };
        fn(N48R.dev, &info, &r2);
    } else {
        PFN_vkGetImageMemoryRequirements2 fn = (PFN_vkGetImageMemoryRequirements2)vkGetDeviceProcAddr(N48R.dev, "vkGetImageMemoryRequirements2");
        if (!fn) return NO;
        VkImageMemoryRequirementsInfo2 info = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = i };
        fn(N48R.dev, &info, &r2);
    }
    *r = r2.memoryRequirements; return !d.requiresDedicatedAllocation;
}
// Stable type for each storage mode, selected from BOTH a buffer and an optimal
// image. Actual resources must also admit this type; no hidden second block.
int n48_heap_memory_type(unsigned storage) {
    if ((storage != 0 && storage != 2) || !n48_radv_open(NULL)) return -1;
    static int types[3] = {-2, -2, -2};
    @synchronized ([N48MemoryHeap class]) {
        if (types[storage] != -2) return types[storage];
        VkBuffer b = VK_NULL_HANDLE; VkImage i = VK_NULL_HANDLE; int mt = -1;
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096,
            .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | (N48R.m3.addresses ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT : 0) };
        VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .flags = VK_IMAGE_CREATE_ALIAS_BIT,
            .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {1,1,1}, .mipLevels = 1, .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT };
        if (vkCreateBuffer(N48R.dev, &bc, NULL, &b) == VK_SUCCESS && vkCreateImage(N48R.dev, &ic, NULL, &i) == VK_SUCCESS) {
            VkMemoryRequirements br, ir;
            if (n48_heap_requirements(b, VK_NULL_HANDLE, &br) && n48_heap_requirements(VK_NULL_HANDLE, i, &ir))
                mt = n48_find_mem(br.memoryTypeBits & ir.memoryTypeBits, storage == 2 ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT :
                                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        }
        if (i) vkDestroyImage(N48R.dev, i, NULL);
        if (b) vkDestroyBuffer(N48R.dev, b, NULL);
        // Transient object creation failure is retryable, not a permanent feature verdict.
        if (mt >= 0) types[storage] = mt;
        return mt;
    }
}
static BOOL n48_heap_texture_fields(MTLTextureDescriptor *d) {
    return d && n48hm_texture_fields(d.width, d.height, d.depth, d.arrayLength, d.mipmapLevelCount, d.sampleCount);
}
MTLSizeAndAlign n48_heap_size_align(id dev, NSUInteger length, NSUInteger options, MTLTextureDescriptor *td) {
    N48HeapContext c = { .query = YES, .storage = td ? (unsigned)td.storageMode : (unsigned)((options >> 4) & 15) };
    NSUInteger opts = td ? td.resourceOptions : options;
    if ((opts & 15) > 1 || ((opts >> 8) & 3) > 2 || (!td && (!length || length > n48_max_buffer_len())) || (td && !n48_heap_texture_fields(td)) || n48_heap_memory_type(c.storage) < 0) return (MTLSizeAndAlign){0, 1};
    N48HeapContext *saved = n48_heap_context; n48_heap_context = &c;
    @try {
        if (td) { (void)[[N48Texture alloc] initWithDevice:dev descriptor:td error:NULL]; }
        else { (void)[[N48Buffer alloc] initWithDevice:dev length:length options:options error:NULL]; }
    } @finally { n48_heap_context = saved; }
    return c.valid ? c.answer : (MTLSizeAndAlign){0, 1};
}
@implementation N48MemoryHeap {
    id _memoryDevice; NSString *_memoryLabel; unsigned _storage, _cache, _hazard;
    MTLHeapType _heapType; NSUInteger _purgeState;
    VkDeviceMemory _memory; uint8_t *_mapping; uint32_t _memoryType;
    n48hm_heap _placements;
}
- (instancetype)initWithDevice:(id)dev descriptor:(MTLHeapDescriptor *)d {
    self = [super init]; if (!self) return nil;
    uint64_t bytes;
    _Static_assert(MTLHeapTypeAutomatic == 0 && MTLHeapTypePlacement == 1 && MTLHeapTypeSparse == 2, "heap type policy");
    _Static_assert(MTLStorageModePrivate == 2 && MTLCPUCacheModeWriteCombined == 1 && MTLHazardTrackingModeTracked == 2, "heap option policy");
    if (!d || !n48hm_descriptor(d.size, (unsigned)d.storageMode, (unsigned)d.cpuCacheMode, (unsigned)d.hazardTrackingMode, (unsigned)d.type, &bytes)) return nil;
    int mt = n48_heap_memory_type((unsigned)d.storageMode); if (mt < 0) return nil;
    VkDeviceMemory memory = VK_NULL_HANDLE; uint8_t *mapping = NULL;
    VkResult r = n48_pool_vkalloc((uint32_t)mt, bytes, d.storageMode != MTLStorageModePrivate, &memory, &mapping);
    if (r != VK_SUCCESS) { N48LOG("newHeapWithDescriptor: NIL: real memory %llu bytes, vkAllocateMemory/map = %d", (unsigned long long)bytes, r); return nil; }
    _memoryDevice = dev; _storage = (unsigned)d.storageMode; _cache = (unsigned)d.cpuCacheMode;
    _hazard = d.hazardTrackingMode ? (unsigned)d.hazardTrackingMode : 1; _heapType = d.type; _purgeState = 2;
    _memory = memory; _mapping = mapping; _memoryType = (uint32_t)mt; _placements.size = bytes;
    atomic_fetch_add(&n48_alloc_total, bytes);
    atomic_store_explicit(&n48_heap_seen, 1, memory_order_release);
    N48LOG("N48MemoryHeap %p: %llu real bytes, type %lu storage %u memoryType %u", (__bridge void *)self, (unsigned long long)bytes, (unsigned long)_heapType, _storage, _memoryType);
    return self;
}
- (void)dealloc {
    // Resources strongly retain us; command buffers strongly retain resources
    // through fence completion. This allocation never enters the buffer pool.
    if (_memory) { vkFreeMemory(N48R.dev, _memory, NULL); atomic_fetch_sub(&n48_alloc_total, _placements.size); }
    free(_placements.blocks);
}
- (BOOL)n48Bind:(id)resource buffer:(VkBuffer)b image:(VkImage)i requirements:(VkMemoryRequirements)r map:(void **)map {
    uint64_t size, align, off, bid;
    if (!n48hm_type(r.memoryTypeBits, _memoryType) || !n48hm_requirements(r.size, r.alignment, N48R.lim.bufferImageGranularity, &size, &align)) return NO;
    @synchronized (self) {
        if (!n48hm_place(&_placements, size, align, _heapType == MTLHeapTypePlacement, n48_heap_context->offset, &off, &bid)) return NO;
        VkResult vr = b ? vkBindBufferMemory(N48R.dev, b, _memory, off) : vkBindImageMemory(N48R.dev, i, _memory, off);
        if (vr != VK_SUCCESS) { n48hm_release(&_placements, bid); N48LOG("heap bind failed: %d", vr); return NO; }
        [resource n48AdoptHeap:self offset:off size:size bid:bid];
        if (map) *map = _mapping ? _mapping + off : NULL;
        return YES;
    }
}
- (void)n48Free:(uint64_t)bid { @synchronized (self) { n48hm_release(&_placements, bid); } }
- (VkDeviceMemory)n48PSMemory { return _memory; }
- (BOOL)n48PSPlacement { return _heapType == MTLHeapTypePlacement; }
- (BOOL)n48Activate:(uint64_t)bid { @synchronized (self) { int any = 0; const int r = n48hm_activate_any(&_placements, bid, &any); if (any) atomic_fetch_add(&n48_heap_epoch, 1); return r; } }
- (BOOL)n48MemoryOptions:(NSUInteger)o {
    return n48hm_options(_storage, _cache, _hazard, o);
}
- (id)n48NewBuffer:(NSUInteger)length options:(NSUInteger)options offset:(NSUInteger)offset placed:(BOOL)placed {
    if (!length || length > n48_max_buffer_len() || length > _placements.size || placed != (_heapType == MTLHeapTypePlacement) || ![self n48MemoryOptions:options]) return nil;
    N48HeapContext c = { .heap = self, .offset = offset, .storage = _storage };
    N48HeapContext *saved = n48_heap_context; n48_heap_context = &c;
    @try { return [[N48Buffer alloc] initWithDevice:_memoryDevice length:length options:[self resourceOptions] error:NULL]; }
    @finally { n48_heap_context = saved; }
}
- (id)n48NewTexture:(MTLTextureDescriptor *)td offset:(NSUInteger)offset placed:(BOOL)placed {
    if (!n48_heap_texture_fields(td) || placed != (_heapType == MTLHeapTypePlacement) || ![self n48MemoryOptions:td.resourceOptions]) return nil;
    MTLTextureDescriptor *copy = [td copy]; copy.hazardTrackingMode = (MTLHazardTrackingMode)_hazard;
    N48HeapContext c = { .heap = self, .offset = offset, .storage = _storage };
    N48HeapContext *saved = n48_heap_context; n48_heap_context = &c;
    @try { return [[N48Texture alloc] initWithDevice:_memoryDevice descriptor:copy error:NULL]; }
    @finally { n48_heap_context = saved; }
}
- (id)newBufferWithLength:(NSUInteger)l options:(MTLResourceOptions)o { return [self n48NewBuffer:l options:o offset:0 placed:NO]; }
- (id)newBufferWithLength:(NSUInteger)l options:(MTLResourceOptions)o offset:(NSUInteger)off { return [self n48NewBuffer:l options:o offset:off placed:YES]; }
- (id)newBufferWithLength:(NSUInteger)l options:(MTLResourceOptions)o atOffset:(NSUInteger)off { return [self newBufferWithLength:l options:o offset:off]; }
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d { return [self n48NewTexture:d offset:0 placed:NO]; }
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off { return [self n48NewTexture:d offset:off placed:YES]; }
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d atOffset:(NSUInteger)off { return [self newTextureWithDescriptor:d offset:off]; }
- (NSUInteger)maxAvailableSizeWithAlignment:(NSUInteger)al { @synchronized (self) { return n48hm_available(&_placements, al); } }
- (NSUInteger)setPurgeableState:(NSUInteger)state {
    // Vulkan has no purgeable memory here. Keep contents/residency; Empty is only
    // permission to discard. Never claim that the bytes were actually reclaimed.
    @synchronized (self) { NSUInteger previous = _purgeState; if (state >= 2 && state <= 4) _purgeState = state; return previous; }
}
- (id)device { return _memoryDevice; }
- (NSString *)label { return _memoryLabel; }
- (void)setLabel:(NSString *)label { _memoryLabel = [label copy]; }
- (NSUInteger)size { return _placements.size; }
- (NSUInteger)usedSize { @synchronized (self) { return n48hm_used(&_placements); } }
- (NSUInteger)currentAllocatedSize { return _placements.size; }
- (NSUInteger)allocatedSize { return _placements.size; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)_storage; }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)_cache; }
- (MTLHazardTrackingMode)hazardTrackingMode { return (MTLHazardTrackingMode)_hazard; }
- (NSUInteger)resourceOptions { return (_storage << 4) | _cache | (_hazard << 8); }
- (MTLHeapType)type { return _heapType; }
- (NSString *)formattedDescription:(NSUInteger)indent { (void)indent; return [NSString stringWithFormat:@"<N48MemoryHeap %p: size %lu used %lu>", (__bridge void *)self, (unsigned long)[self size], (unsigned long)[self usedSize]]; }
@end
// Keep heap-backed command buffers on an indeterminate wait result. The existing
// completion path stops waiting after 60s; releasing their images/memory then is
// unsafe. Exceptional retention is process-lifetime (no polling or GPU work).
static char n48_heap_cb_key;
BOOL n48_heap_note_reference(id cb, id resource) {
    if (N48DO.glBindings && !atomic_load_explicit(&n48_heap_seen, memory_order_acquire)) return NO;
    id heap = nil;
    if ([resource isKindOfClass:[N48MemoryHeap class]]) heap = resource;
    else if ([resource isKindOfClass:[N48Buffer class]]) heap = [resource heap];
    else if ([resource isKindOfClass:[N48Texture class]]) {
        id base = [(N48Texture *)resource n48Base]; heap = [base heap];
        if (!heap) heap = [[base buffer] heap];
    }
    if (![heap isKindOfClass:[N48MemoryHeap class]]) return NO;
    objc_setAssociatedObject(cb, &n48_heap_cb_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC); return YES;
}
__attribute__((unused)) /* reviewer: its only caller, the per-draw pass split, was removed */ static BOOL n48_heap_commands(id cb) { return objc_getAssociatedObject(cb, &n48_heap_cb_key) != nil; }
void n48_heap_keep_uncertain(id cb, VkResult result) {
    if (result == VK_SUCCESS || result == VK_ERROR_DEVICE_LOST || !objc_getAssociatedObject(cb, &n48_heap_cb_key)) return;
    static NSMutableArray *holds;
    @synchronized ([N48MemoryHeap class]) {
        if (!holds) holds = [NSMutableArray array];
        [holds addObject:cb];
    }
    N48LOG("heap memory retained: GPU completion uncertain (%d)", result);
}
BOOL n48_heap_capture(id resource, VkBuffer b, VkImage i, VkMemoryRequirements r, void **map) {
    N48HeapContext *c = n48_heap_context;
    if (!n48_heap_requirements(b, i, &r)) { n48_heap_context = NULL; return NO; }
    BOOL ok = NO;
    if (c->query) {
        uint64_t size, align; int mt = n48_heap_memory_type(c->storage);
        if (mt >= 0 && n48hm_type(r.memoryTypeBits, (uint32_t)mt) && n48hm_requirements(r.size, r.alignment, N48R.lim.bufferImageGranularity, &size, &align)) {
            c->answer = (MTLSizeAndAlign){size, align}; c->valid = YES;
        }
    } else { ok = [c->heap n48Bind:resource buffer:b image:i requirements:r map:map]; }
    // Nested staging allocations (if any) must never inherit heap placement.
    n48_heap_context = NULL; return ok;
}
BOOL n48_heap_touch(N48Heap *heap, uint64_t bid) {
    return [heap isKindOfClass:[N48MemoryHeap class]] && [(N48MemoryHeap *)heap n48Activate:bid];
}
_Atomic uint64_t n48_heap_epoch = 1;
BOOL n48_heap_touch_seen(N48Heap *heap, uint64_t bid, uint64_t *seen) {
    if (!N48DO.plainDraw) return n48_heap_touch(heap, bid);
    const uint64_t e = atomic_load(&n48_heap_epoch);
    if (__atomic_load_n(seen, __ATOMIC_RELAXED) == e) return NO;
    const BOOL r = n48_heap_touch(heap, bid);
    __atomic_store_n(seen, e, __ATOMIC_RELAXED);   // `e` is from before the call: a change made by it, or by another thread meanwhile, has moved the counter on
    return r;
}
@implementation N48Texture (HeapMemory)
- (void)n48HeapDiscardLayout { _layout = VK_IMAGE_LAYOUT_UNDEFINED; }
@end
void n48_heap_alias(id resource, N48Heap *heap) {
    if ([heap isKindOfClass:[N48MemoryHeap class]] && [resource isKindOfClass:[N48Texture class]])
        [(N48Texture *)resource n48HeapDiscardLayout];
    // Do NOT retire or rewrite published M3 descriptors here: already encoded
    // work still owns them. A successor has its own view/slot. Dealloc retires.
}
#endif
