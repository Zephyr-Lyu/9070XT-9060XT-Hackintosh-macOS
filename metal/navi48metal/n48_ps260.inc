// Metal 260 (5 Dec 2026): Metal 4 placement sparse BUFFERS.
// A placement sparse buffer is a Vulkan buffer created SPARSE_BINDING | SPARSE_RESIDENCY: RADV reserves its GPU range as PRT (kernel
// 0.1.126: unmapped pages read 0 and drop writes). MTL4CommandQueue -updateBufferMappings:heap:operations:count: binds tiles of a
// Placement heap's Vulkan memory into it with vkQueueBindSparse (tiles in buffer-offset order, heap tiles increasing from heapOffset),
// -copyBufferMappingsFromBuffer:... repeats a source buffer's current tile -> heap mapping in the destination. Both run on the queue's
// schedule after every earlier commit has completed (Metal orders mapping updates with the queue's work), so later commits see them.
// Page sizes 16 / 64 / 256 KiB (the kernel maps 4 KiB pages; RADV binds any range). Textures are not covered here.
// Off: /private/tmp/n48m-nops260 (the device is then created without the sparse features and supportsPlacementSparse answers NO).

static NSUInteger n48ps_page_bytes(NSInteger p) {
    switch (p) { case 101: return 16384; case 102: return 65536; case 103: return 262144; default: return 0; }
}
// The device has the features and the kernel maps PRT ranges: a 64 KiB sparse buffer can be created. Asked once.
static BOOL n48ps_ok(void) {
    static _Atomic int v = -1;
    int cur = atomic_load(&v);
    if (cur >= 0) return cur == 1;
    @synchronized ([Navi48Device class]) {
        cur = atomic_load(&v);
        if (cur < 0) {
            int ok = 0; VkResult r = VK_ERROR_FEATURE_NOT_PRESENT;
            if (N48R.ok && n48ps_dev && !n48_is_ws() && n48_m4_status() == N48M4_ENABLED && access("/private/tmp/n48m-nops260", F_OK) != 0) {
                VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT,
                                          .size = 65536, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
                VkBuffer b = VK_NULL_HANDLE; r = vkCreateBuffer(N48R.dev, &bc, NULL, &b);
                if (r == VK_SUCCESS) { vkDestroyBuffer(N48R.dev, b, NULL); ok = 1; }
            }
            N48LOG("Metal 260: placement sparse %s (device features %d, probe sparse buffer = %d)", ok ? "ON" : "off", n48ps_dev, r);
            atomic_store(&v, ok); cur = ok;
        }
    }
    return cur == 1;
}

// Per sparse buffer: the page size and, per tile, the heap memory + offset it is bound to (NULL = unbound). The heaps used are retained
// so their Vulkan memory outlives every binding that points at it.
@interface N48PSState : NSObject { @public NSUInteger page, tiles; VkDeviceSize vkSize; VkDeviceMemory *mem; uint64_t *off; NSMutableSet *heaps; }
@end
@implementation N48PSState
- (void)dealloc { free(mem); free(off); }
@end
static const char n48ps_key = 0;
static N48PSState *n48ps_state(id buf) { return [buf isKindOfClass:[N48Buffer class]] ? objc_getAssociatedObject(buf, &n48ps_key) : nil; }

@implementation N48Buffer (PlacementSparse260)
- (instancetype)initN48PS260:(id)dev length:(NSUInteger)len options:(NSUInteger)opts page:(NSUInteger)page error:(NSError **)err {
    self = [super init];
    if (!self) return nil;
    _dev = dev; _len = len; _opts = opts; _noacct = YES; _asz = 0;
    N48PSState *st = [N48PSState new];
    st->page = page; st->tiles = (len + page - 1) / page;
    st->vkSize = ((VkDeviceSize)st->tiles * page + 65535u) & ~(VkDeviceSize)65535u;   // RADV's sparse alignment
    st->mem = calloc(st->tiles, sizeof *st->mem); st->off = calloc(st->tiles, sizeof *st->off); st->heaps = [NSMutableSet set];
    if (!st->mem || !st->off) { if (err) *err = n48_err(260, @"placement sparse: out of memory"); return nil; }
    VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT,
        .size = st->vkSize,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                 VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT };
    if (n48rt_enabled) bc.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    if (N48R.m3.addresses) { bc.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT; _m3bda = YES; }
    VkResult r = vkCreateBuffer(N48R.dev, &bc, NULL, &_vkbuf);
    if (r != VK_SUCCESS) { _vkbuf = VK_NULL_HANDLE; if (err) *err = n48_err(261, [NSString stringWithFormat:@"placement sparse: vkCreateBuffer = %d", r]); return nil; }
    objc_setAssociatedObject(self, &n48ps_key, st, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return self;
}
@end

static id<MTLBuffer> n48ps_new_buffer(id dev, NSUInteger length, MTLResourceOptions options, NSInteger ps) {
    const NSUInteger page = n48ps_page_bytes(ps);
    const unsigned sm = (unsigned)((options >> 4) & 0xF);
    if (!length || !page || sm != 2 || length > ((NSUInteger)1 << 38)) {
        N48LOG("Metal 260: placement sparse buffer refused: length %lu, page size %ld, storage %u (Private only)", (unsigned long)length, (long)ps, sm);
        return nil;
    }
    NSError *e = nil;
    N48Buffer *b = [[N48Buffer alloc] initN48PS260:dev length:length options:options page:page error:&e];
    static _Atomic uint64_t n; const uint64_t k = atomic_fetch_add(&n, 1) + 1;
    if (!b) N48LOG("Metal 260: placement sparse buffer of %lu bytes failed: %s", (unsigned long)length, e.localizedDescription.UTF8String);
    else if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 260: placement sparse buffer #%llu %p: %lu bytes, %lu-byte tiles", (unsigned long long)k, (__bridge void *)b, (unsigned long)length, (unsigned long)page);
    return (id<MTLBuffer>)b;
}

static PFN_vkQueueBindSparse n48ps_bindfn(void) {
    static PFN_vkQueueBindSparse f; static dispatch_once_t once;
    dispatch_once(&once, ^{ f = vkGetDeviceProcAddr ? (PFN_vkQueueBindSparse)vkGetDeviceProcAddr(N48R.dev, "vkQueueBindSparse") : NULL; });
    return f;
}
// One vkQueueBindSparse on the process queue, waited for. Returns a reason on failure, nil on success.
static NSString *n48ps_bind_info(const VkBindSparseInfo *si) {
    PFN_vkQueueBindSparse bind = n48ps_bindfn();
    if (!bind) return @"vkQueueBindSparse is not available";
    VkFence f = VK_NULL_HANDLE; VkFenceCreateInfo fc = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkResult r = vkCreateFence(N48R.dev, &fc, NULL, &f);
    if (r != VK_SUCCESS) return [NSString stringWithFormat:@"vkCreateFence = %d", r];
    n48_qlock();
    r = bind(N48R.q, 1, si, f);
    pthread_mutex_unlock(&N48R.qlock);
    if (r == VK_SUCCESS) r = vkWaitForFences(N48R.dev, 1, &f, VK_TRUE, 5000000000ull);
    vkDestroyFence(N48R.dev, f, NULL);
    return r == VK_SUCCESS ? nil : [NSString stringWithFormat:@"vkQueueBindSparse / wait = %d", r];
}
static NSString *n48ps_bind(VkBuffer buf, const VkSparseMemoryBind *binds, uint32_t n) {
    if (!n) return nil;
    VkSparseBufferMemoryBindInfo bi = { .buffer = buf, .bindCount = n, .pBinds = binds };
    VkBindSparseInfo si = { .sType = VK_STRUCTURE_TYPE_BIND_SPARSE_INFO, .bufferBindCount = 1, .pBufferBinds = &bi };
    return n48ps_bind_info(&si);
}
// Runs `work` on the queue's schedule once every earlier commit has completed (10 s at most), so the mapping change sits in queue order.
static void n48ps_on_schedule(dispatch_queue_t schedule, dispatch_group_t pending, void (^work)(void)) {
    dispatch_async(schedule, ^{
        if (dispatch_group_wait(pending, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC))) N48LOG("Metal 260: earlier commits still running after 10 s; mapping update applied anyway");
        work();
    });
}
// Validation on the caller's thread (a refusal returns the reason); the binding itself on the schedule.
static NSString *n48ps_update_buffer(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLBuffer> buffer, id<MTLHeap> heap,
                                     const MTL4UpdateSparseBufferMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0)) {
    N48PSState *st = n48ps_state(buffer);
    if (!st) return @"updateBufferMappings: not a placement sparse buffer of this device";
    if (count && !ops) return @"updateBufferMappings: NULL operations";
    BOOL anyMap = NO;
    for (NSUInteger i = 0; i < count; i++) {
        const NSRange rg = ops[i].bufferRange;
        if (ops[i].mode != MTLSparseTextureMappingModeMap && ops[i].mode != MTLSparseTextureMappingModeUnmap) return @"updateBufferMappings: unknown mode";
        if (rg.location > st->tiles || rg.length > st->tiles - rg.location) return [NSString stringWithFormat:@"updateBufferMappings: tiles %lu+%lu outside the buffer's %lu", (unsigned long)rg.location, (unsigned long)rg.length, (unsigned long)st->tiles];
        anyMap |= ops[i].mode == MTLSparseTextureMappingModeMap;
    }
    VkDeviceMemory hm = VK_NULL_HANDLE;
    if (anyMap) {
        if (![(id)heap isKindOfClass:[N48MemoryHeap class]] || ![(N48MemoryHeap *)heap n48PSPlacement]) return @"updateBufferMappings: the heap is not a Placement heap of this device";
        hm = [(N48MemoryHeap *)heap n48PSMemory];
        const NSUInteger heapTiles = [heap size] / st->page;
        for (NSUInteger i = 0; i < count; i++)
            if (ops[i].mode == MTLSparseTextureMappingModeMap && (ops[i].heapOffset > heapTiles || ops[i].bufferRange.length > heapTiles - ops[i].heapOffset))
                return [NSString stringWithFormat:@"updateBufferMappings: heap tiles %lu+%lu outside the heap's %lu", (unsigned long)ops[i].heapOffset, (unsigned long)ops[i].bufferRange.length, (unsigned long)heapTiles];
        if (!hm) return @"updateBufferMappings: the heap has no Vulkan memory";
    }
    NSData *copy = [NSData dataWithBytes:ops length:count * sizeof *ops];
    id buf = buffer; id hp = anyMap ? heap : nil; const VkBuffer vb = [(N48Buffer *)buffer vkBuffer];
    n48ps_on_schedule(schedule, pending, ^{
        const MTL4UpdateSparseBufferMappingOperation *o = copy.bytes;
        VkSparseMemoryBind *binds = calloc(count ? count : 1, sizeof *binds); uint32_t nb = 0;
        if (!binds) { N48LOG("Metal 260: updateBufferMappings: out of memory"); return; }
        @synchronized (st) {
            for (NSUInteger i = 0; i < count; i++) {
                const NSRange rg = o[i].bufferRange; if (!rg.length) continue;
                const BOOL map = o[i].mode == MTLSparseTextureMappingModeMap;
                VkDeviceSize start = (VkDeviceSize)rg.location * st->page, size = (VkDeviceSize)rg.length * st->page;
                if (start + size > st->vkSize) size = st->vkSize - start;
                binds[nb++] = (VkSparseMemoryBind){ .resourceOffset = start, .size = size, .memory = map ? hm : VK_NULL_HANDLE, .memoryOffset = map ? (VkDeviceSize)o[i].heapOffset * st->page : 0 };
                for (NSUInteger t = 0; t < rg.length; t++) { st->mem[rg.location + t] = map ? hm : VK_NULL_HANDLE; st->off[rg.location + t] = map ? (uint64_t)(o[i].heapOffset + t) * st->page : 0; }
            }
            if (hp) [st->heaps addObject:hp];
        }
        NSString *why = n48ps_bind(vb, binds, nb);
        free(binds);
        static _Atomic uint64_t nu; const uint64_t k = atomic_fetch_add(&nu, 1) + 1;
        if (why) N48LOG("Metal 260: updateBufferMappings on %p failed: %s", (__bridge void *)buf, why.UTF8String);
        else if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 260: updateBufferMappings #%llu: %u range(s) on %p", (unsigned long long)k, nb, (__bridge void *)buf);
        (void)buf;
    });
    return nil;
}
static NSString *n48ps_copy_buffer(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLBuffer> src, id<MTLBuffer> dst,
                                   const MTL4CopySparseBufferMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0)) {
    N48PSState *ss = n48ps_state(src), *ds = n48ps_state(dst);
    if (!ss || !ds) return @"copyBufferMappings: not placement sparse buffers of this device";
    if (ss->page != ds->page) return @"copyBufferMappings: different page sizes";
    if (count && !ops) return @"copyBufferMappings: NULL operations";
    for (NSUInteger i = 0; i < count; i++) {
        const NSRange rg = ops[i].sourceRange;
        if (rg.location > ss->tiles || rg.length > ss->tiles - rg.location || ops[i].destinationOffset > ds->tiles || rg.length > ds->tiles - ops[i].destinationOffset)
            return @"copyBufferMappings: a range is outside a buffer";
    }
    NSData *copy = [NSData dataWithBytes:ops length:count * sizeof *ops];
    id sb = src, db = dst; const VkBuffer vb = [(N48Buffer *)dst vkBuffer];
    n48ps_on_schedule(schedule, pending, ^{
        const MTL4CopySparseBufferMappingOperation *o = copy.bytes;
        NSUInteger total = 0; for (NSUInteger i = 0; i < count; i++) total += o[i].sourceRange.length;
        VkSparseMemoryBind *binds = calloc(total ? total : 1, sizeof *binds); uint32_t nb = 0;
        if (!binds) { N48LOG("Metal 260: copyBufferMappings: out of memory"); return; }
        @synchronized (ss) { @synchronized (ds) {
            for (NSUInteger i = 0; i < count; i++)
                for (NSUInteger t = 0; t < o[i].sourceRange.length; t++) {
                    const NSUInteger s = o[i].sourceRange.location + t, d = o[i].destinationOffset + t;
                    VkDeviceSize start = (VkDeviceSize)d * ds->page, size = ds->page;
                    if (start + size > ds->vkSize) size = ds->vkSize - start;
                    binds[nb++] = (VkSparseMemoryBind){ .resourceOffset = start, .size = size, .memory = ss->mem[s], .memoryOffset = ss->mem[s] ? ss->off[s] : 0 };
                    ds->mem[d] = ss->mem[s]; ds->off[d] = ss->off[s];
                }
            [ds->heaps unionSet:ss->heaps];
        } }
        NSString *why = n48ps_bind(vb, binds, nb);
        free(binds);
        if (why) N48LOG("Metal 260: copyBufferMappings %p -> %p failed: %s", (__bridge void *)sb, (__bridge void *)db, why.UTF8String);
        (void)sb; (void)db;
    });
    return nil;
}

// ---- Metal 261: placement sparse TEXTURES -------------------------------------------------------------------------------------------
// A sparse VkImage (SPARSE_BINDING | SPARSE_RESIDENCY). A Metal tile is one Vulkan sparse block (64 KiB pages: the standard block shape,
// e.g. 128x128 RGBA8, 32x32x16 3D) or 2x2 blocks (256 KiB pages); 16 KiB pages are refused (no 16 KiB Vulkan block). Heap tiles are
// assigned in X, Y, Z order; inside a 256 KiB tile the blocks take the tile's memory in X then Y order (RADV binds a region row by row).
// The mip tail (levels >= firstMipmapInTail, one slice at a time) is an opaque bind at imageMipTailOffset + slice * imageMipTailStride.
// Colour formats only, 2D / 2D array / 3D, single sample. Off: /private/tmp/n48m-nopst261.
@interface N48PSTex : NSObject { @public NSUInteger page, levels, layers, w, h, depth, tailFirst; VkImage img; VkExtent3D gran, tile;
    VkDeviceSize tailSize, tailOff, tailStride; NSMutableDictionary<NSNumber *, NSValue *> *map; NSMutableSet *heaps; }
@end
@implementation N48PSTex @end
typedef struct { VkDeviceMemory mem; uint64_t off; } n48pst_ent;
static const char n48pst_key = 0;
static N48PSTex *n48pst_state(id t) { return t ? objc_getAssociatedObject(t, &n48pst_key) : nil; }
static NSUInteger n48pst_first_tail(id t) { N48PSTex *s = n48pst_state(t); return s ? MIN(s->tailFirst, s->levels) : 0; }
static NSUInteger n48pst_tail_size(id t) { N48PSTex *s = n48pst_state(t); return s && s->tailFirst < s->levels ? (NSUInteger)s->tailSize : 0; }
static BOOL n48pst_is(id t) { return n48pst_state(t) != nil; }
static NSString *n48pst_check(NSUInteger page, unsigned long type, unsigned samples, BOOL isDS, BOOL bc) {
    (void)bc;
    if (access("/private/tmp/n48m-nopst261", F_OK) == 0) return @"placement sparse textures are off (/private/tmp/n48m-nopst261)";
    if (page != 65536 && page != 262144) return @"placement sparse textures take 64 KiB or 256 KiB pages here (the GPU's sparse block is 64 KiB)";
    if (type != MTLTextureType2D && type != MTLTextureType2DArray && type != MTLTextureType3D) return @"placement sparse textures are 2D, 2D array or 3D here";
    if (samples > 1) return @"placement sparse textures are single-sample here";
    if (isDS) return @"placement sparse depth / stencil textures are not supported";
    return nil;
}
static uint64_t n48pst_key_of(NSUInteger level, NSUInteger slice, NSUInteger x, NSUInteger y, NSUInteger z) {
    return ((uint64_t)level << 58) | ((uint64_t)(slice & 0x3FFF) << 44) | ((uint64_t)(x & 0x3FFF) << 30) | ((uint64_t)(y & 0x7FFF) << 15) | (uint64_t)(z & 0x7FFF);
}
static BOOL n48pst_setup(id tex, VkImage img, NSUInteger page, NSUInteger w, NSUInteger h, NSUInteger depth, NSUInteger levels, NSUInteger layers) {
    PFN_vkGetImageSparseMemoryRequirements req = vkGetDeviceProcAddr ? (PFN_vkGetImageSparseMemoryRequirements)vkGetDeviceProcAddr(N48R.dev, "vkGetImageSparseMemoryRequirements") : NULL;
    if (!req) return NO;
    uint32_t n = 4; VkSparseImageMemoryRequirements r[4]; req(N48R.dev, img, &n, r);
    int k = -1; for (uint32_t i = 0; i < n && i < 4; i++) if (r[i].formatProperties.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) { k = (int)i; break; }
    if (k < 0) return NO;
    N48PSTex *s = [N48PSTex new];
    s->page = page; s->levels = levels; s->layers = layers; s->w = w; s->h = h; s->depth = depth; s->img = img;
    s->gran = r[k].formatProperties.imageGranularity; s->tile = s->gran;
    if (page == 262144) { s->tile.width *= 2; s->tile.height *= 2; }
    s->tailFirst = r[k].imageMipTailFirstLod; s->tailSize = r[k].imageMipTailSize; s->tailOff = r[k].imageMipTailOffset; s->tailStride = r[k].imageMipTailStride;
    s->map = [NSMutableDictionary dictionary]; s->heaps = [NSMutableSet set];
    objc_setAssociatedObject(tex, &n48pst_key, s, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    static _Atomic uint64_t nt; const uint64_t c = atomic_fetch_add(&nt, 1) + 1;
    if (c <= 4 || (c & (c - 1)) == 0) N48LOG("Metal 261: placement sparse texture #%llu %p: %lux%lux%lu, %lu levels, %lu slices, tile %ux%ux%u (%lu-byte pages), mip tail from level %lu (%llu bytes)",
        (unsigned long long)c, (__bridge void *)tex, (unsigned long)w, (unsigned long)h, (unsigned long)depth, (unsigned long)levels, (unsigned long)layers, s->tile.width, s->tile.height, s->tile.depth,
        (unsigned long)page, (unsigned long)s->tailFirst, (unsigned long long)s->tailSize);
    return YES;
}
// The level's size in tiles.
static MTLSize n48pst_grid(N48PSTex *s, NSUInteger level) {
    const NSUInteger lw = MAX((NSUInteger)1, s->w >> level), lh = MAX((NSUInteger)1, s->h >> level), ld = MAX((NSUInteger)1, s->depth >> level);
    return MTLSizeMake((lw + s->tile.width - 1) / s->tile.width, (lh + s->tile.height - 1) / s->tile.height, (ld + s->tile.depth - 1) / s->tile.depth);
}
// One Metal tile -> its Vulkan image bind (edge tiles clamped to the level), or the mip tail's opaque bind.
static void n48pst_tile_bind(N48PSTex *s, NSUInteger level, NSUInteger slice, NSUInteger x, NSUInteger y, NSUInteger z, VkDeviceMemory mem, uint64_t off,
                             NSMutableData *img, NSMutableData *opq) {
    if (level >= s->tailFirst) {
        VkSparseMemoryBind b = { .resourceOffset = s->tailOff + (VkDeviceSize)slice * s->tailStride, .size = s->tailSize, .memory = mem, .memoryOffset = mem ? off : 0 };
        [opq appendBytes:&b length:sizeof b]; return;
    }
    const uint32_t lw = (uint32_t)MAX((NSUInteger)1, s->w >> level), lh = (uint32_t)MAX((NSUInteger)1, s->h >> level), ld = (uint32_t)MAX((NSUInteger)1, s->depth >> level);
    const uint32_t ox = (uint32_t)x * s->tile.width, oy = (uint32_t)y * s->tile.height, oz = (uint32_t)z * s->tile.depth;
    VkSparseImageMemoryBind b = { .subresource = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)level, (uint32_t)slice }, .offset = { (int32_t)ox, (int32_t)oy, (int32_t)oz },
        .extent = { MIN(s->tile.width, lw - ox), MIN(s->tile.height, lh - oy), MIN(s->tile.depth, ld - oz) }, .memory = mem, .memoryOffset = mem ? off : 0 };
    [img appendBytes:&b length:sizeof b];
}
static NSString *n48pst_submit(N48PSTex *s, NSMutableData *img, NSMutableData *opq) {
    VkSparseImageMemoryBindInfo ib = { .image = s->img, .bindCount = (uint32_t)(img.length / sizeof(VkSparseImageMemoryBind)), .pBinds = img.bytes };
    VkSparseImageOpaqueMemoryBindInfo ob = { .image = s->img, .bindCount = (uint32_t)(opq.length / sizeof(VkSparseMemoryBind)), .pBinds = opq.bytes };
    VkBindSparseInfo si = { .sType = VK_STRUCTURE_TYPE_BIND_SPARSE_INFO, .imageBindCount = ib.bindCount ? 1 : 0, .pImageBinds = &ib,
                            .imageOpaqueBindCount = ob.bindCount ? 1 : 0, .pImageOpaqueBinds = &ob };
    if (!ib.bindCount && !ob.bindCount) return nil;
    return n48ps_bind_info(&si);
}
// Region check shared by update / copy: in tiles, inside the level (the tail level = one tile per slice).
static NSString *n48pst_region_ok(N48PSTex *s, MTLRegion rg, NSUInteger level, NSUInteger slice) {
    if (level >= s->levels || slice >= s->layers) return [NSString stringWithFormat:@"level %lu / slice %lu outside the texture", (unsigned long)level, (unsigned long)slice];
    if (level >= s->tailFirst) {
        if (level != s->tailFirst || rg.origin.x || rg.origin.y || rg.origin.z || rg.size.width != 1 || rg.size.height != 1 || rg.size.depth != 1)
            return @"the mip tail is mapped as one tile at level firstMipmapInTail, origin 0, size 1x1x1";
        return nil;
    }
    const MTLSize g = n48pst_grid(s, level);
    if (rg.origin.x > g.width || rg.size.width > g.width - rg.origin.x || rg.origin.y > g.height || rg.size.height > g.height - rg.origin.y ||
        rg.origin.z > g.depth || rg.size.depth > g.depth - rg.origin.z)
        return [NSString stringWithFormat:@"tile region outside level %lu's %lux%lux%lu tiles", (unsigned long)level, (unsigned long)g.width, (unsigned long)g.height, (unsigned long)g.depth];
    return nil;
}
static NSString *n48pst_update(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLTexture> texture, id<MTLHeap> heap,
                               const MTL4UpdateSparseTextureMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0)) {
    N48PSTex *s = n48pst_state(texture);
    if (!s) return @"updateTextureMappings: not a placement sparse texture of this device (views are refused)";
    if (count && !ops) return @"updateTextureMappings: NULL operations";
    BOOL anyMap = NO;
    for (NSUInteger i = 0; i < count; i++) {
        if (ops[i].mode != MTLSparseTextureMappingModeMap && ops[i].mode != MTLSparseTextureMappingModeUnmap) return @"updateTextureMappings: unknown mode";
        NSString *why = n48pst_region_ok(s, ops[i].textureRegion, ops[i].textureLevel, ops[i].textureSlice);
        if (why) return [@"updateTextureMappings: " stringByAppendingString:why];
        anyMap |= ops[i].mode == MTLSparseTextureMappingModeMap;
    }
    VkDeviceMemory hm = VK_NULL_HANDLE;
    if (anyMap) {
        if (![(id)heap isKindOfClass:[N48MemoryHeap class]] || ![(N48MemoryHeap *)heap n48PSPlacement]) return @"updateTextureMappings: the heap is not a Placement heap of this device";
        hm = [(N48MemoryHeap *)heap n48PSMemory]; if (!hm) return @"updateTextureMappings: the heap has no Vulkan memory";
        const NSUInteger heapTiles = [heap size] / s->page;
        for (NSUInteger i = 0; i < count; i++) {
            const MTLSize z = ops[i].textureRegion.size; const NSUInteger n = z.width * z.height * z.depth;
            if (ops[i].mode == MTLSparseTextureMappingModeMap && (ops[i].heapOffset > heapTiles || n > heapTiles - ops[i].heapOffset)) return @"updateTextureMappings: heap tiles outside the heap";
        }
    }
    NSData *copy = [NSData dataWithBytes:ops length:count * sizeof *ops]; id tex = texture, hp = anyMap ? heap : nil;
    n48ps_on_schedule(schedule, pending, ^{
        const MTL4UpdateSparseTextureMappingOperation *o = copy.bytes;
        NSMutableData *img = [NSMutableData data], *opq = [NSMutableData data];
        @synchronized (s) {
            for (NSUInteger i = 0; i < count; i++) {
                const BOOL map = o[i].mode == MTLSparseTextureMappingModeMap; const MTLRegion rg = o[i].textureRegion; NSUInteger next = o[i].heapOffset;
                for (NSUInteger z = rg.origin.z; z < rg.origin.z + rg.size.depth; z++)
                    for (NSUInteger y = rg.origin.y; y < rg.origin.y + rg.size.height; y++)
                        for (NSUInteger x = rg.origin.x; x < rg.origin.x + rg.size.width; x++, next++) {
                            const uint64_t off = (uint64_t)next * s->page;
                            n48pst_tile_bind(s, o[i].textureLevel, o[i].textureSlice, x, y, z, map ? hm : VK_NULL_HANDLE, off, img, opq);
                            NSNumber *key = @(n48pst_key_of(o[i].textureLevel, o[i].textureSlice, x, y, z));
                            if (map) { n48pst_ent e = { hm, off }; s->map[key] = [NSValue valueWithBytes:&e objCType:@encode(n48pst_ent)]; } else [s->map removeObjectForKey:key];
                        }
            }
            if (hp) [s->heaps addObject:hp];
        }
        NSString *why = n48pst_submit(s, img, opq);
        static _Atomic uint64_t nu; const uint64_t k = atomic_fetch_add(&nu, 1) + 1;
        if (why) N48LOG("Metal 261: updateTextureMappings on %p failed: %s", (__bridge void *)tex, why.UTF8String);
        else if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 261: updateTextureMappings #%llu: %lu tile bind(s) + %lu tail bind(s) on %p", (unsigned long long)k,
            (unsigned long)(img.length / sizeof(VkSparseImageMemoryBind)), (unsigned long)(opq.length / sizeof(VkSparseMemoryBind)), (__bridge void *)tex);
        (void)tex;
    });
    return nil;
}
static NSString *n48pst_copy(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLTexture> src, id<MTLTexture> dst,
                             const MTL4CopySparseTextureMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0)) {
    N48PSTex *ss = n48pst_state(src), *ds = n48pst_state(dst);
    if (!ss || !ds) return @"copyTextureMappings: not placement sparse textures of this device";
    if (ss->page != ds->page || ss->tile.width != ds->tile.width || ss->tile.height != ds->tile.height || ss->tile.depth != ds->tile.depth) return @"copyTextureMappings: different page / tile sizes";
    if (count && !ops) return @"copyTextureMappings: NULL operations";
    for (NSUInteger i = 0; i < count; i++) {
        NSString *why = n48pst_region_ok(ss, ops[i].sourceRegion, ops[i].sourceLevel, ops[i].sourceSlice);
        if (!why) why = n48pst_region_ok(ds, MTLRegionMake3D(ops[i].destinationOrigin.x, ops[i].destinationOrigin.y, ops[i].destinationOrigin.z,
                                                             ops[i].sourceRegion.size.width, ops[i].sourceRegion.size.height, ops[i].sourceRegion.size.depth), ops[i].destinationLevel, ops[i].destinationSlice);
        if (why) return [@"copyTextureMappings: " stringByAppendingString:why];
    }
    NSData *copy = [NSData dataWithBytes:ops length:count * sizeof *ops];
    n48ps_on_schedule(schedule, pending, ^{
        const MTL4CopySparseTextureMappingOperation *o = copy.bytes;
        NSMutableData *img = [NSMutableData data], *opq = [NSMutableData data];
        @synchronized (ss) { @synchronized (ds) {
            for (NSUInteger i = 0; i < count; i++) {
                const MTLRegion rg = o[i].sourceRegion;
                for (NSUInteger z = 0; z < rg.size.depth; z++) for (NSUInteger y = 0; y < rg.size.height; y++) for (NSUInteger x = 0; x < rg.size.width; x++) {
                    NSValue *v = ss->map[@(n48pst_key_of(o[i].sourceLevel, o[i].sourceSlice, rg.origin.x + x, rg.origin.y + y, rg.origin.z + z))];
                    n48pst_ent e = { VK_NULL_HANDLE, 0 }; if (v) [v getValue:&e];
                    const NSUInteger dx = o[i].destinationOrigin.x + x, dy = o[i].destinationOrigin.y + y, dz = o[i].destinationOrigin.z + z;
                    n48pst_tile_bind(ds, o[i].destinationLevel, o[i].destinationSlice, dx, dy, dz, e.mem, e.off, img, opq);
                    NSNumber *key = @(n48pst_key_of(o[i].destinationLevel, o[i].destinationSlice, dx, dy, dz));
                    if (v) ds->map[key] = v; else [ds->map removeObjectForKey:key];
                }
            }
            [ds->heaps unionSet:ss->heaps];
        } }
        NSString *why = n48pst_submit(ds, img, opq);
        if (why) N48LOG("Metal 261: copyTextureMappings failed: %s", why.UTF8String);
    });
    return nil;
}

// Device answers: the tile of a format / type at a page size (0x0x0 = no placement sparse texture of that kind here).
static MTLSize n48pst_tile_size(MTLTextureType type, MTLPixelFormat pf, NSUInteger samples, NSUInteger page) {
    const MTLSize none = MTLSizeMake(0, 0, 0);
    const N48Fmt *f = n48_fmt(pf);
    if (!f || !n48ps_img || n48pst_check(page, (unsigned long)type, (unsigned)samples, NO, NO)) return none;
    PFN_vkGetPhysicalDeviceSparseImageFormatProperties q = (PFN_vkGetPhysicalDeviceSparseImageFormatProperties)n48_gipa(N48R.inst, "vkGetPhysicalDeviceSparseImageFormatProperties");
    if (!q) return none;
    VkSparseImageFormatProperties p[4]; uint32_t n = 4;
    q(N48R.pd, f->vk, type == MTLTextureType3D ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
      VK_IMAGE_TILING_OPTIMAL, &n, p);
    for (uint32_t i = 0; i < n && i < 4; i++) if (p[i].aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) {
        VkExtent3D g = p[i].imageGranularity; if (page == 262144) { g.width *= 2; g.height *= 2; }
        return MTLSizeMake(g.width, g.height, g.depth);
    }
    return none;
}
@implementation Navi48Device (PlacementSparse261)
- (NSUInteger)sparseTileSizeInBytes { return 65536; }
- (NSUInteger)sparseTileSizeInBytesForSparsePageSize:(MTLSparsePageSize)ps API_AVAILABLE(macos(13.0)) { return n48ps_page_bytes((NSInteger)ps); }
- (MTLSize)sparseTileSizeWithTextureType:(MTLTextureType)t pixelFormat:(MTLPixelFormat)pf sampleCount:(NSUInteger)n {
    return n48_radv_open(NULL) && n48ps_ok() ? n48pst_tile_size(t, pf, n, 65536) : MTLSizeMake(0, 0, 0); }
- (MTLSize)sparseTileSizeWithTextureType:(MTLTextureType)t pixelFormat:(MTLPixelFormat)pf sampleCount:(NSUInteger)n sparsePageSize:(MTLSparsePageSize)ps API_AVAILABLE(macos(13.0)) {
    return n48_radv_open(NULL) && n48ps_ok() ? n48pst_tile_size(t, pf, n, n48ps_page_bytes((NSInteger)ps)) : MTLSizeMake(0, 0, 0); }
@end
