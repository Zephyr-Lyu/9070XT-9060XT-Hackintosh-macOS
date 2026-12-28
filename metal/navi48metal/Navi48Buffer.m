//
//  Navi48Buffer.m — MTLBuffer.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

static _Atomic int n48af_pending;
static BOOL n48_asyncfree_on(void) {
    static int v = -1; if (v < 0) v = (n48_adobe_media_app() && access("/private/tmp/n48m-noasyncfree", F_OK) != 0) ? 1 : 0;
    return v == 1 && atomic_load(&n48af_pending) < N48AF_MAX;
}
static void n48_asyncfree(dispatch_block_t work) {
    static dispatch_queue_t q; static dispatch_once_t once;
    dispatch_once(&once, ^{ q = dispatch_queue_create("com.navi48.metal.asyncfree", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0)); });
    atomic_fetch_add(&n48af_pending, 1);
    dispatch_async(q, ^{ work(); atomic_fetch_sub(&n48af_pending, 1); });
}
static _Atomic int n48ai_pending;
static _Atomic uint64_t n48ai_n, n48ai_waits, n48ai_wait_ns, n48ai_failed;
static BOOL n48_asyncimp_on(void) {
    static int v = -1; if (v < 0) v = (n48_adobe_media_app() && access("/private/tmp/n48m-noasyncimport", F_OK) != 0) ? 1 : 0;
    return v == 1 && atomic_load(&n48ai_pending) < N48AI_MAX;
}
static dispatch_queue_t n48_asyncimp_queue(void) {
    static dispatch_queue_t q; static dispatch_once_t once;
    dispatch_once(&once, ^{ q = dispatch_queue_create("com.navi48.metal.asyncimport", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0)); });
    return q;
}
@implementation N48Buffer
// Metal 52 BEGIN buffer_impl: step B. No-copy (imported) buffers are not created for addresses yet: they answer 0 and gpuAddress falls
// through to what it answered before.
- (uint64_t)n48M3Address {
    if (!_m3bda || !n48_vkGetBDA || !_vkbuf) return 0;
    VkBufferDeviceAddressInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = _vkbuf };
    return (uint64_t)n48_vkGetBDA(N48R.dev, &bi);
}
uint64_t n48_m3_buffer_address(id resource) {
    return [resource isKindOfClass:[N48Buffer class]] ? [(N48Buffer *)resource n48M3Address] : 0;
}
// Metal 52 END buffer_impl
- (instancetype)initWithDevice:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err {
    self = [super init];
    if (!self) return nil;
    _dev = dev; _len = len; BOOL nozero = (opts & N48_OPT_NOZERO) != 0; _opts = opts & ~N48_OPT_NOZERO;   // P1: the marker never leaves this init
    opts = _opts;
    const BOOL twin = (n48tw_on() || n48tw223_force) && !n48_heap_context && ((opts >> 4) & 0xF) == 1 && (uint64_t)len >= N48TW_MIN_BYTES;   // Metal 223: + a Managed buffer of the OpenGL / OpenCL renderer
    if (!n48_radv_open(err)) return nil;
    VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = len,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT };
    if (!n48_is_ws()) bc.usage |= (VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT);   // Any buffer may back a texture buffer (was: OpenGL processes only)
    if (!n48_is_ws()) bc.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT; // M59
    if (n48rt_enabled) bc.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR; // M72
    // Metal 52 BEGIN buffer_usage: step B. The usage a buffer needs before vkGetBufferDeviceAddress may be asked.
    if (N48R.m3.addresses) { bc.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT; _m3bda = YES; }
    // Metal 52 END buffer_usage
    VkResult r = vkCreateBuffer(N48R.dev, &bc, NULL, &_vkbuf);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(20, [NSString stringWithFormat:@"vkCreateBuffer = %d", r]); return nil; }
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(N48R.dev, _vkbuf, &mr);
    if (n48_heap_context) { // M65: unbound requirements query or bind inside the owning heap
        _noacct = YES; _asz = mr.size;
        if (!n48_heap_capture(self, _vkbuf, VK_NULL_HANDLE, mr, &_ptr)) return nil;
        return self;
    }
    // 11e: Shared (0) and Managed (1) are host-visible coherent memory (the CPU and GPU copies are one, so didModifyRange: is a no-op);
    // Private (2) is DEVICE_LOCAL with no CPU mapping (contents = NULL). Memoryless (3) is refused.
    unsigned sm = twin ? 2u : (unsigned)((opts >> 4) & 0xF);   // A twin's own memory is device-local, like a Private buffer's
    if (sm > 2) { if (err) *err = n48_err(25, @"buffer storage mode Memoryless is not supported"); return nil; }
    int mt = sm == 2 ? n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
                     : n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt < 0) { if (err) *err = n48_err(21, sm == 2 ? @"no device-local memory type" : @"no host-visible coherent memory type"); return nil; }
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = (uint32_t)mt };
    // Metal 52 BEGIN buffer_memory: step B. The buffer's own allocation (the path without the pool) carries the flag too.
    if (_m3bda) ma.pNext = &n48_m3_bda_flags;
    // Metal 52 END buffer_memory
    _asz = (NSUInteger)mr.size;
    // A Shared / Managed buffer lives in the CPU-visible part of video memory (the BAR window, ~2 GiB). When that is
    // full, vkAllocateMemory answers OUT_OF_DEVICE_MEMORY and the application gets nil, although Metal on a real Mac keeps Shared buffers in
    // system memory with no such limit (Chrome WebGPU: "Buffer allocation failed ... OutOfMemory" with a 4K upscaler; a test page here
    // stopped at 1792 MiB of MAP_WRITE buffers). On that answer the allocation is tried once more in a host-memory type (host visible +
    // coherent, NOT device local). The GPU reads such a buffer over PCIe, which is still better than no buffer. Kill file: /private/tmp/n48m-nohostfb242.
    int mtHost = -1;
    if (sm != 2) {
        for (uint32_t i = 0; i < N48R.mp.memoryTypeCount; i++) {
            const VkMemoryPropertyFlags f = N48R.mp.memoryTypes[i].propertyFlags;
            if ((mr.memoryTypeBits & (1u << i)) && (f & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) == (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
                && !(f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && (int)i != mt) { mtHost = (int)i; break; }
        }
        if (mtHost >= 0 && access("/private/tmp/n48m-nohostfb242", F_OK) == 0) mtHost = -1;
    }
    if (N48P.on) {   // P1: slab range / recycled allocation; the host-visible memory is mapped once by the pool (zeroed here unless the caller said it will overwrite it)
        r = n48_mem_alloc((uint32_t)mt, mr, sm != 2, sm != 2 && !nozero, _vkbuf, VK_NULL_HANDLE, &_pm);
        if ((r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY) && mtHost >= 0) {
            const VkResult r1 = r; r = n48_mem_alloc((uint32_t)mtHost, mr, YES, !nozero, _vkbuf, VK_NULL_HANDLE, &_pm);
            static _Atomic uint64_t nfb; const uint64_t k = atomic_fetch_add(&nfb, 1) + 1;
            if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 242: CPU-visible video memory full (%d) for a %lu-byte buffer: system-memory type %d -> %d (fallback #%llu)", r1, (unsigned long)len, mtHost, r, (unsigned long long)k);
            if (r == VK_SUCCESS) mt = mtHost;
        }
        if (r != VK_SUCCESS) { if (err) *err = n48_err(22, [NSString stringWithFormat:@"vkAllocateMemory = %d (pool)", r]); return nil; }
        _pooled = YES; atomic_fetch_add(&n48_alloc_total, (uint64_t)_asz);
        r = vkBindBufferMemory(N48R.dev, _vkbuf, _pm.mem, _pm.off);
        if (r != VK_SUCCESS) { if (err) *err = n48_err(23, [NSString stringWithFormat:@"vkBindBufferMemory = %d (pool, offset %llu)", r, (unsigned long long)_pm.off]); return nil; }
        if (sm != 2) _ptr = _pm.map;
    } else {
    r = vkAllocateMemory(N48R.dev, &ma, NULL, &_vkmem);
    if ((r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY) && mtHost >= 0) {   // As above, without the pool
        const VkResult r1 = r; ma.memoryTypeIndex = (uint32_t)mtHost; r = vkAllocateMemory(N48R.dev, &ma, NULL, &_vkmem);
        N48LOG("Metal 242: CPU-visible video memory full (%d) for a %lu-byte buffer (no pool): system-memory type %d -> %d", r1, (unsigned long)len, mtHost, r);
        if (r == VK_SUCCESS) mt = mtHost;
    }
    if (r != VK_SUCCESS) { if (err) *err = n48_err(22, [NSString stringWithFormat:@"vkAllocateMemory = %d", r]); return nil; }
    atomic_fetch_add(&n48_alloc_total, (uint64_t)_asz);
    r = vkBindBufferMemory(N48R.dev, _vkbuf, _vkmem, 0);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(23, [NSString stringWithFormat:@"vkBindBufferMemory = %d", r]); return nil; }
    if (sm != 2) {
        r = vkMapMemory(N48R.dev, _vkmem, 0, VK_WHOLE_SIZE, 0, &_ptr);
        if (r != VK_SUCCESS) { if (err) *err = n48_err(24, [NSString stringWithFormat:@"vkMapMemory = %d", r]); return nil; }
    }
    }
    _ptDomain = (N48R.mp.memoryTypes[mt].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ? 1 : 2;
    N48LOGR("N48Buffer %p: %lu bytes (alloc %llu, memtype %d) mapped at %p", (__bridge void *)self, (unsigned long)len,
           (unsigned long long)mr.size, mt, _ptr);
    // A new PRIVATE buffer reads as zeros too. Metal zero-fills every new buffer; here only the mapped storage modes
    // were cleared (by the CPU), a private buffer kept whatever its recycled / never-cleared video memory held. Rise of the Tomb Raider leaves
    // parts of GPU-only buffers unwritten and counts on the zeros: stale values there became the mud / snow layer weights of Lara's trousers
    // (the "leopard" spots) and the state of the snow particles. One fill on the queue at creation (not waited for in applications, like the
    // texture uploads of Metal 151): every command buffer submitted later sees zeros. Applications only (WindowServer keeps what it had);
    // /private/tmp/n48m-nobufzero turns it off.
    if (sm == 2 && !nozero && !n48_is_ws() && vkCmdFillBuffer) {
        static _Atomic int off = -1; int o = atomic_load(&off);
        if (o < 0) { o = access("/private/tmp/n48m-nobufzero", F_OK) == 0; atomic_store(&off, o); N48LOG("Metal 169: new private buffers are %s", o ? "NOT zeroed (/private/tmp/n48m-nobufzero)" : "zeroed by a fill on the queue (/private/tmp/n48m-nobufzero turns it off)"); }
        if (!o) {
            NSError *ze = nil; const VkBuffer vb = _vkbuf; static _Atomic uint64_t nfill, bytes;
            if (!n48_oneshot_x(&ze, self, n48os_async(), ^(VkCommandBuffer cmd) { vkCmdFillBuffer(cmd, vb, 0, VK_WHOLE_SIZE, 0u); })) N48LOG("Metal 169: zero fill of a new private buffer failed: %s", ze.localizedDescription.UTF8String ?: "?");
            const uint64_t k = atomic_fetch_add(&nfill, 1) + 1, by = atomic_fetch_add(&bytes, (uint64_t)len) + (uint64_t)len;
            if (k <= 3 || (k & (k - 1)) == 0) N48LOG("Metal 169: zero fill #%llu of a new private buffer (%lu bytes; %llu KiB so far)", (unsigned long long)k, (unsigned long)len, (unsigned long long)(by >> 10));
        }
    }
    if (twin) {   // The CPU copy (zeroed by the CPU like every Shared buffer; the video-memory copy by the fill above)
        _tw = [[N48Buffer alloc] initWithDevice:dev length:len options:(_opts & ~(NSUInteger)0xF0) | (nozero ? N48_OPT_NOZERO : 0) error:err];
        if (!_tw) return nil;
        _ptr = [_tw contents];
        static _Atomic uint64_t ntw, btw; const uint64_t k = atomic_fetch_add(&ntw, 1) + 1, by = atomic_fetch_add(&btw, (uint64_t)len) + (uint64_t)len;
        if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 200: twin Managed buffer #%llu %p: %lu bytes in video memory + a CPU copy at %p (%llu KiB of twins so far)", (unsigned long long)k, (__bridge void *)self, (unsigned long)len, _ptr, (unsigned long long)(by >> 10));
    }
    return self;
}
// 12 (no-copy): client memory, page-aligned and a page multiple, imported with VK_EXT_external_memory_host (the IOSurface texture path, 11h.6). The CPU pointer
// IS the client's (contents == p); GPU writes are visible to the CPU after the writing command buffer completed, CPU writes before commit are seen by the GPU
// (host-visible import: the memory type is host coherent). Anything else (unaligned pointer, length not a page multiple, Private storage, > 64 MiB) returns nil.
- (instancetype)initWithDevice:(id)dev bytesNoCopy:(void *)p length:(NSUInteger)len options:(NSUInteger)opts deallocator:(void (^)(void *, NSUInteger))d error:(NSError **)err {
    self = [super init]; if (!self) return nil;
    #define NCFAIL(code, ...) do { NSString *m_ = [NSString stringWithFormat:__VA_ARGS__]; N48LOG("newBufferWithBytesNoCopy: refused: %s", m_.UTF8String); if (err) *err = n48_err(code, m_); return nil; } while (0)
    _dev = dev; _len = len; _opts = opts;
    if (!p || !len) NCFAIL(110, @"NULL pointer or zero length");
    if (((opts >> 4) & 0xF) > 1) NCFAIL(111, @"storage mode %lu: only Shared and Managed client memory can be wrapped", (unsigned long)((opts >> 4) & 0xF));
    if (!n48_radv_open(err)) return nil;
    if (!N48R.hostExt || !n48_vkGetMHPP) NCFAIL(112, @"VK_EXT_external_memory_host is not available on this RADV");
    if (!n48hm_import_range((uintptr_t)p, len, N48R.hostAlign, 0, NULL)) NCFAIL(113, @"pointer %p / length %lu invalid or not aligned to %llu (page-aligned page-multiple memory only)", p, (unsigned long)len, (unsigned long long)N48R.hostAlign);
    if (len > N48_IMPORT_MAX_BO) NCFAIL(114, @"length %lu > %llu MiB (the N48N per-BO import limit)", (unsigned long)len, (unsigned long long)(N48_IMPORT_MAX_BO >> 20));
    VkResult r = n48_create_host_buffer(len, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | (n48_is_ws() ? 0 : VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT) | (!n48_is_ws() ? (VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT) : 0), &_vkbuf);
    if (r != VK_SUCCESS) { _vkbuf = VK_NULL_HANDLE; NCFAIL(115, @"vkCreateBuffer = %d", r); }
    VkMemoryHostPointerPropertiesEXT hp = { .sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT };
    uint64_t timp_ = n48_now();
    r = n48_vkGetMHPP(N48R.dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p, &hp);
    if (r != VK_SUCCESS || !hp.memoryTypeBits) NCFAIL(116, @"vkGetMemoryHostPointerPropertiesEXT = %d bits 0x%x", r, hp.memoryTypeBits);
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(N48R.dev, _vkbuf, &mr);
    int mt = n48_find_mem(hp.memoryTypeBits & mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt < 0) NCFAIL(117, @"no host-visible coherent memory type common to the import (0x%x) and the buffer (0x%x)", hp.memoryTypeBits, mr.memoryTypeBits);
    _ptDomain = (N48R.mp.memoryTypes[mt].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ? 1 : 2;
    if (!n48hm_binding_fits(mr.size, len, mr.memoryTypeBits, (uint32_t)mt)) NCFAIL(117, @"buffer requirements %llu exceed the caller's %lu-byte allocation", (unsigned long long)mr.size, (unsigned long)len);
    if (len >= (1u << 20) && n48_asyncimp_on()) {   // The import itself goes to the background queue; -vkBuffer waits for it
        _ptr = p; _imported = YES; _asz = 0; _deallocator = [d copy];
        _impG = dispatch_group_create(); dispatch_group_enter(_impG); atomic_fetch_add(&n48ai_pending, 1);
        const VkBuffer vb = _vkbuf; const dispatch_group_t g = _impG; const uint32_t mti = (uint32_t)mt; id devRef = dev;
        dispatch_async(n48_asyncimp_queue(), ^{   // retains self until the import is done
            const uint64_t t0 = n48_now();
            VkImportMemoryHostPointerInfoEXT ai = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = p };
            VkMemoryAllocateInfo am = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &ai, .allocationSize = len, .memoryTypeIndex = mti };
            VkDeviceMemory vm = VK_NULL_HANDLE; VkResult ar = vkAllocateMemory(N48R.dev, &am, NULL, &vm); n48t_add(&T1.imp, n48_now() - t0);
            if (ar == VK_SUCCESS) { ar = vkBindBufferMemory(N48R.dev, vb, vm, 0); if (ar != VK_SUCCESS) { vkFreeMemory(N48R.dev, vm, NULL); vm = VK_NULL_HANDLE; } }
            if (ar == VK_SUCCESS) { self->_vkmem = vm; @synchronized ([Navi48Device class]) { N48R.impTotal += len; } }
            else {
                atomic_fetch_add(&n48ai_failed, 1);
                N48LOG("Metal 206: background import of %lu B at %p FAILED (%d): this buffer becomes a copy of the client's memory at every use", (unsigned long)len, p, ar);
                self->_impFB = [[N48Buffer alloc] initWithDevice:devRef length:len options:N48_OPT_NOZERO error:NULL];
            }
            const uint64_t k = atomic_fetch_add(&n48ai_n, 1) + 1;
            if (k <= 3 || (k & 2047) == 0) N48LOG("Metal 206: background imports %llu (failed %llu); uses that had to wait %llu, %.2f ms on average", (unsigned long long)k,
                (unsigned long long)atomic_load(&n48ai_failed), (unsigned long long)atomic_load(&n48ai_waits), atomic_load(&n48ai_waits) ? (double)atomic_load(&n48ai_wait_ns) / 1e6 / (double)atomic_load(&n48ai_waits) : 0.0);
            atomic_fetch_sub(&n48ai_pending, 1);
            dispatch_group_leave(g);
        });
        return self;
    }
    VkImportMemoryHostPointerInfoEXT imp = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = p };
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp, .allocationSize = len, .memoryTypeIndex = (uint32_t)mt };
    r = vkAllocateMemory(N48R.dev, &ma, NULL, &_vkmem); n48t_add(&T1.imp, n48_now() - timp_);
    if (r != VK_SUCCESS) { _vkmem = VK_NULL_HANDLE; NCFAIL(118, @"vkAllocateMemory(import %lu B at %p) = %d", (unsigned long)len, p, r); }
    r = vkBindBufferMemory(N48R.dev, _vkbuf, _vkmem, 0);
    if (r != VK_SUCCESS) NCFAIL(119, @"vkBindBufferMemory = %d", r);
    @synchronized ([Navi48Device class]) { N48R.impTotal += len; }
    _ptr = p; _imported = YES; _asz = 0; _deallocator = [d copy];
    N48LOGR("N48Buffer %p: NO-COPY %lu bytes at %p imported (host memory type %d)", (__bridge void *)self, (unsigned long)len, p, mt);
    #undef NCFAIL
    return self;
}
- (unsigned)n48PTDomain { return _impFB ? [_impFB n48PTDomain] : _ptDomain; }   // after -vkBuffer
- (BOOL)n48Imported { return _imported; }
// A video-memory buffer whose CPU copy is a client's no-copy memory (see n48tw220_want).
- (instancetype)initN48TwinOfNoCopy:(N48Buffer *)cpu device:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err {
    self = [self initWithDevice:dev length:len options:(opts & ~(NSUInteger)0xF0) | (NSUInteger)MTLResourceStorageModePrivate | N48_OPT_NOZERO error:err];
    if (!self) return nil;
    _tw = cpu; _ptr = [cpu contents]; _opts = opts;
    [self n48DidModify:NSMakeRange(0, len)];   // what the client's memory holds now
    return self;
}
// The same twin when the client's memory is larger than one import may be (N48_IMPORT_MAX_BO): the CPU copy is several imports.
- (instancetype)initN48TwinOfNoCopyPieces:(NSArray *)pieces pointer:(void *)p device:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err {
    self = [self initWithDevice:dev length:len options:(opts & ~(NSUInteger)0xF0) | (NSUInteger)MTLResourceStorageModePrivate | N48_OPT_NOZERO error:err];
    if (!self) return nil;
    _tw = pieces.firstObject; _twc = pieces; _ptr = p; _opts = opts;
    [self n48DidModify:NSMakeRange(0, len)];
    return self;
}
- (void)n48AdoptHeap:(N48Heap *)h offset:(NSUInteger)o size:(NSUInteger)sz bid:(uint64_t)bid {
    _hpHeap = h; _hpOff = o; _hpSize = sz; _hpId = bid;
    if (!_noacct && !_imported) { atomic_fetch_sub(&n48_alloc_total, (uint64_t)_asz); _noacct = YES; }
}
- (void)dealloc {
    N48_HEAP_DEALLOC
    if (N48R.ok && _imported && _vkmem && !_pooled && n48_asyncfree_on()) {   // Unmap + free of a no-copy import off the caller's thread
        const VkBuffer vb = _vkbuf; const VkDeviceMemory vm = _vkmem; const NSUInteger len = _len; void (^d)(void *, NSUInteger) = _deallocator; void *ptr = _ptr;
        _vkbuf = VK_NULL_HANDLE; _vkmem = VK_NULL_HANDLE; _deallocator = nil;
        n48_asyncfree(^{ if (vb) vkDestroyBuffer(N48R.dev, vb, NULL); vkFreeMemory(N48R.dev, vm, NULL); @synchronized ([Navi48Device class]) { N48R.impTotal -= len; } if (d) d(ptr, len); });
        return;
    }
    if (N48R.ok) {
        if (_vkbuf) vkDestroyBuffer(N48R.dev, _vkbuf, NULL);
        if (_pooled) { n48_mem_free(&_pm); if (!_noacct) atomic_fetch_sub(&n48_alloc_total, (uint64_t)_asz); }   // P1
        else if (_vkmem) { vkFreeMemory(N48R.dev, _vkmem, NULL); if (_imported) { @synchronized ([Navi48Device class]) { N48R.impTotal -= _len; } } else if (!_noacct) atomic_fetch_sub(&n48_alloc_total, (uint64_t)_asz); }
    }
    if (_deallocator) { void (^d)(void *, NSUInteger) = _deallocator; _deallocator = nil; d(_ptr, _len); }
}
- (void)doesNotRecognizeSelector:(SEL)sel {
    N48LOG("UNRECOGNIZED selector %s on N48Buffer", sel_getName(sel));
    [super doesNotRecognizeSelector:sel];
}
// Heap activation and a pending import (including its copy-on-use fallback)
// must still run on every access. Other buffers keep one immutable handle.
- (VkBuffer)n48GLStableBuffer { return _hpHeap || _impG ? VK_NULL_HANDLE : _vkbuf; }
- (VkBuffer)n48GLStableLength:(NSUInteger *)length {
    *length = _len;
    return _hpHeap || _impG ? VK_NULL_HANDLE : _vkbuf;
}
- (VkBuffer)vkBuffer {
    if (_impG) {   // The background import must be done before the GPU is given this buffer
        if (dispatch_group_wait(_impG, DISPATCH_TIME_NOW) != 0) {
            const uint64_t t0 = n48_now(); dispatch_group_wait(_impG, DISPATCH_TIME_FOREVER);
            atomic_fetch_add(&n48ai_waits, 1); atomic_fetch_add(&n48ai_wait_ns, n48_now() - t0);
        }
        if (_impFB) { memcpy([_impFB contents], _ptr, _len); return [_impFB vkBuffer]; }   // the failed import's stand-in: the client's bytes as of now
    }
    if (_hpHeap) n48_heap_touch_seen(_hpHeap, _hpId, &_hpSeen); return _vkbuf; }
- (uint64_t)n48KeyId { return _impG ? 0 : [self uniqueIdentifier]; }   // n48_setcache.h: 0 = its Vulkan buffer can change (a background import)
- (void *)contents { if (_hpHeap) n48_heap_touch(_hpHeap, _hpId); return _ptr; }
- (NSUInteger)length { return _len; }
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)resourceOptions { return _opts; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)((_opts >> 4) & 0xF); }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)(_opts & 0xF); }
- (MTLHazardTrackingMode)hazardTrackingMode { return (MTLHazardTrackingMode)((_opts >> 8) & 0x3); }
// The memory a linear texture over this buffer can be bound to: this buffer's own allocation (a twin's video memory; else the
// host-visible memory the CPU writes). NO for imported (no-copy) and heap buffers.
- (BOOL)n48LinBacking215:(VkDeviceMemory *)mem base:(uint64_t *)base alloc:(uint64_t *)alloc type:(uint32_t *)mt {
    if (_imported || _noacct || _hpHeap || !_ptr || !_vkbuf || _impG) return NO;
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(N48R.dev, _vkbuf, &mr);
    const unsigned sm = _tw ? 2u : (unsigned)((_opts >> 4) & 0xF);
    const int t = _pooled ? (int)(_pm.key / 2) : (sm == 2 ? n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
                                                         : n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT));
    if (t < 0) return NO;
    *mem = _pooled ? _pm.mem : _vkmem; *base = _pooled ? _pm.off : 0; *alloc = _pooled ? _pm.size : _asz; *mt = (uint32_t)t;
    return *mem != VK_NULL_HANDLE;
}
- (void)didModifyRange:(NSRange)r {   // the application's call (Metal 214: it marks the process as one that keeps the Managed contract)
    if (((_opts >> 4) & 0xF) == 1) n48tw214_note();
    // Only GLD's Managed imports, never construction, OpenCL, pieced or heap buffers.
    if (_tw && !_twc && _ptr && _vkbuf && !_hpHeap && (_opts & (1ull << 20)) &&
        r.length && r.length <= (32u << 10) && r.location < _len && r.length <= _len-r.location &&
        atomic_load_explicit(&n48gl_live, memory_order_relaxed) && !n48cl220_process() &&
        n48gld220_caller(__builtin_return_address(0)) && n48os_async()) {
        if (N48DO.glUpload && !((r.location | r.length) & 3) &&
            n48gl_upload_add(self, _vkbuf, r, (const uint8_t *)_ptr + r.location)) return;
        atomic_fetch_add(&N48DO.uploadFallback, 1);
    }
    [self n48DidModify:r];
}
- (void)n48DidModify:(NSRange)r {   // The bundle's own calls (no mark)
    if (!_tw) return;   // one allocation: Shared memory is coherent
    if (r.location >= _len) return;
    if (r.length > _len - r.location) r.length = _len - r.location;
    if (!r.length) return;
    // CPU -> video memory, on the queue now: command buffers committed after this call see the new contents.
    NSError *e = nil;
    if (_twc) {   // One copy per imported piece the range touches
        NSArray *pcs = _twc; const VkBuffer dst = _vkbuf; const NSRange rr = r;
        if (!n48_oneshot_x(&e, self, n48os_async(), ^(VkCommandBuffer cmd) {
            NSUInteger off = 0;
            for (N48Buffer *pc in pcs) {
                const NSUInteger pl = [pc length], lo = MAX(off, rr.location), hi = MIN(off + pl, rr.location + rr.length);
                if (lo < hi) { const VkBufferCopy bc = { lo - off, lo, hi - lo }; vkCmdCopyBuffer(cmd, [pc vkBuffer], dst, 1, &bc); }
                off += pl;
            }
        })) N48LOG("Metal 223: didModifyRange copy of a pieced twin buffer failed: %s", e.localizedDescription.UTF8String);
    } else {
    const VkBuffer src = [_tw vkBuffer], dst = _vkbuf; const VkBufferCopy bc = { r.location, r.location, r.length };
    if (!n48_oneshot_x(&e, self, n48os_async(), ^(VkCommandBuffer cmd) { vkCmdCopyBuffer(cmd, src, dst, 1, &bc); }))
        N48LOG("Metal 200: didModifyRange copy of a twin buffer failed: %s", e.localizedDescription.UTF8String);
    }
    static _Atomic uint64_t n, by; const uint64_t k = atomic_fetch_add(&n, 1) + 1, b = atomic_fetch_add(&by, (uint64_t)r.length) + (uint64_t)r.length;
    if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 200: didModifyRange #%llu: %lu bytes at %lu CPU -> video memory (%llu KiB so far)", (unsigned long long)k, (unsigned long)r.length, (unsigned long)r.location, (unsigned long long)(b >> 10));
}
- (BOOL)n48Twin { return _tw != nil; }
- (void)n48TwinToHost:(VkCommandBuffer)cmd {
    if (!_tw) return;
    n48_full_barrier(cmd);   // what the GPU wrote before this point is in the video-memory copy
    if (_twc) {   // Piece by piece
        NSUInteger off = 0;
        for (N48Buffer *pc in _twc) { const VkBufferCopy pbc = { off, 0, [pc length] }; vkCmdCopyBuffer(cmd, _vkbuf, [pc vkBuffer], 1, &pbc); off += [pc length]; }
    } else {
    const VkBufferCopy bc = { 0, 0, _len };
    vkCmdCopyBuffer(cmd, _vkbuf, [_tw vkBuffer], 1, &bc);
    }
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_HOST_WRITE_BIT };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    static _Atomic uint64_t n, by; const uint64_t k = atomic_fetch_add(&n, 1) + 1, b = atomic_fetch_add(&by, (uint64_t)_len) + (uint64_t)_len;
    if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 200: synchronize #%llu: %lu bytes video memory -> CPU (%llu KiB so far)", (unsigned long long)k, (unsigned long)_len, (unsigned long long)(b >> 10));
}
// ---- gap census: MTLResource / MTLBuffer surface sent by QuartzCore, SkyLight and Metal ----
N48_RESOURCE_SPI
- (NSUInteger)allocatedSize { return _hpHeap ? _hpSize : (_asz ? _asz : _len); }
- (void *)virtualAddress { return _ptr; }   // MTLIOAccelResource -virtualAddress is ^v (CPU pointer); QuartzCore sends it next to -contents and -didModifyRange: (SUSPECTED use)
- (void)addDebugMarker:(NSString *)m range:(NSRange)r { (void)m; (void)r; }
- (void)removeAllDebugMarkers {}
- (IOSurfaceRef)iosurface { return NULL; }
@end

uint64_t n48_now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
const N48Fmt n48_fmt_a8k = { MTLPixelFormatA8Unorm, (VkFormat)1000470001 /* VK_FORMAT_A8_UNORM_KHR */, 1, N48F_A8K };   // Metal 202
// 3D render targets (applications only): a 3D texture with RenderTarget usage gets VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT and is attached
// one depth plane at a time (a 2D view of that plane), or several planes as a 2D-array view in a layered pass. Off: /private/tmp/n48m-nort3d.
BOOL n48rt3d_on(void) { static int v = -1; if (v < 0) v = (!n48_is_ws() && access("/private/tmp/n48m-nort3d", F_OK) != 0) ? 1 : 0; return v == 1; }
static const N48Fmt n48_fmts[] = {
    { MTLPixelFormatBGRA8Unorm,      VK_FORMAT_B8G8R8A8_UNORM, 4, 0 },
    { MTLPixelFormatBGRA8Unorm_sRGB, VK_FORMAT_B8G8R8A8_SRGB,  4, 0 },
    { MTLPixelFormatRGBA8Unorm,      VK_FORMAT_R8G8B8A8_UNORM, 4, 0 },
    { MTLPixelFormatRGBA8Unorm_sRGB, VK_FORMAT_R8G8B8A8_SRGB,  4, 0 },
    { MTLPixelFormatR8Unorm,         VK_FORMAT_R8_UNORM,       1, 0 },
    { MTLPixelFormatRG8Unorm,        VK_FORMAT_R8G8_UNORM,     2, 0 },
    { MTLPixelFormatRGBA16Float,     VK_FORMAT_R16G16B16A16_SFLOAT, 8, 0 },
    { MTLPixelFormatRGBA32Float,     VK_FORMAT_R32G32B32A32_SFLOAT, 16, 0 },
    // m11h3 format coverage (CoreDisplay's display pipe and the usual WindowServer set). Every entry is checked against RADV's format features
    // at texture / pipeline creation (n48_fmt_feats); an entry RADV cannot sample or copy is refused with a nil log, never faked.
    { MTLPixelFormatR32Float,        VK_FORMAT_R32_SFLOAT,          4, 0 },   // 55: the 16384x1 gamma/LUT array of RunFullDisplayPipe
    { MTLPixelFormatRG32Float,       VK_FORMAT_R32G32_SFLOAT,       8, 0 },
    { MTLPixelFormatR16Float,        VK_FORMAT_R16_SFLOAT,          2, 0 },
    { MTLPixelFormatRG16Float,       VK_FORMAT_R16G16_SFLOAT,       4, 0 },
    { MTLPixelFormatR16Unorm,        VK_FORMAT_R16_UNORM,           2, 0 },
    { MTLPixelFormatRG16Unorm,       VK_FORMAT_R16G16_UNORM,        4, 0 },
    { MTLPixelFormatRGBA16Unorm,     VK_FORMAT_R16G16B16A16_UNORM,  8, 0 },
    // Metal packs RGB10A2 as A2 B10 G10 R10 (red in the LOW bits) and BGR10A2 as A2 R10 G10 B10 (blue low); the Vulkan PACK32 names list the top bits first.
    { MTLPixelFormatRGB10A2Unorm,    VK_FORMAT_A2B10G10R10_UNORM_PACK32, 4, 0 },
    { MTLPixelFormatBGR10A2Unorm,    VK_FORMAT_A2R10G10B10_UNORM_PACK32, 4, 0 },
    { MTLPixelFormatRG11B10Float,    VK_FORMAT_B10G11R11_UFLOAT_PACK32,  4, 0 },
    { MTLPixelFormatRGB9E5Float,     VK_FORMAT_E5B9G9R9_UFLOAT_PACK32,   4, 0 },   // (tests/card/suite formats_create) HDR textures; sampled only (the format-feature checks refuse it as a target)
    // m11h9: A8Unorm (178 NIL lines in the first Metal-compositor run: glyph / mask textures, also buffer-backed)
    { MTLPixelFormatA8Unorm,         VK_FORMAT_R8_UNORM,                 1, N48F_A8 },
    // bundle 19 (NATIVE-S8-MENUS.md): pixel format 63. Core Animation's large-shadow distance-field pass (brim_init / brim_jump / brim_outline) ping-pongs two of these; the refusal made
    // emit_large_brim return without drawing, so the whole menu / Spotlight layer vanished. The RADV feature check at texture / pipeline creation stays the fail-closed gate.
    { MTLPixelFormatRG16Uint,        VK_FORMAT_R16G16_UINT,              4, N48F_UINT },
    // The rest of Metal's ordinary colour formats (the table had one integer format; "pixel format 53 not supported" stopped the
    // Metal 4 feature probe, and OpenGL-on-Metal needs integer textures). Signed-normalized formats are ordinary filterable formats; the integer ones
    // carry their channel width for clears. As for every row: RADV's format features decide at texture / pipeline creation, a format it cannot sample
    // or render is refused there.
    { MTLPixelFormatR8Snorm,         VK_FORMAT_R8_SNORM,                 1, 0 },
    { MTLPixelFormatRG8Snorm,        VK_FORMAT_R8G8_SNORM,               2, 0 },
    { MTLPixelFormatRGBA8Snorm,      VK_FORMAT_R8G8B8A8_SNORM,           4, 0 },
    { MTLPixelFormatR16Snorm,        VK_FORMAT_R16_SNORM,                2, 0 },
    { MTLPixelFormatRG16Snorm,       VK_FORMAT_R16G16_SNORM,             4, 0 },
    { MTLPixelFormatRGBA16Snorm,     VK_FORMAT_R16G16B16A16_SNORM,       8, 0 },
    { MTLPixelFormatR8Uint,          VK_FORMAT_R8_UINT,                  1, N48F_UINT | N48IF2_BITS(8) },
    { MTLPixelFormatR8Sint,          VK_FORMAT_R8_SINT,                  1, N48F_SINT | N48IF2_BITS(8) },
    { MTLPixelFormatRG8Uint,         VK_FORMAT_R8G8_UINT,                2, N48F_UINT | N48IF2_BITS(8) },
    { MTLPixelFormatRG8Sint,         VK_FORMAT_R8G8_SINT,                2, N48F_SINT | N48IF2_BITS(8) },
    { MTLPixelFormatRGBA8Uint,       VK_FORMAT_R8G8B8A8_UINT,            4, N48F_UINT | N48IF2_BITS(8) },
    { MTLPixelFormatRGBA8Sint,       VK_FORMAT_R8G8B8A8_SINT,            4, N48F_SINT | N48IF2_BITS(8) },
    { MTLPixelFormatR16Uint,         VK_FORMAT_R16_UINT,                 2, N48F_UINT | N48IF2_BITS(16) },
    { MTLPixelFormatR16Sint,         VK_FORMAT_R16_SINT,                 2, N48F_SINT | N48IF2_BITS(16) },
    { MTLPixelFormatRG16Sint,        VK_FORMAT_R16G16_SINT,              4, N48F_SINT | N48IF2_BITS(16) },
    { MTLPixelFormatRGBA16Uint,      VK_FORMAT_R16G16B16A16_UINT,        8, N48F_UINT | N48IF2_BITS(16) },
    { MTLPixelFormatRGBA16Sint,      VK_FORMAT_R16G16B16A16_SINT,        8, N48F_SINT | N48IF2_BITS(16) },
    { MTLPixelFormatR32Uint,         VK_FORMAT_R32_UINT,                 4, N48F_UINT | N48IF2_BITS(32) },
    { MTLPixelFormatR32Sint,         VK_FORMAT_R32_SINT,                 4, N48F_SINT | N48IF2_BITS(32) },
    { MTLPixelFormatRG32Uint,        VK_FORMAT_R32G32_UINT,              8, N48F_UINT | N48IF2_BITS(32) },
    { MTLPixelFormatRG32Sint,        VK_FORMAT_R32G32_SINT,              8, N48F_SINT | N48IF2_BITS(32) },
    { MTLPixelFormatRGBA32Uint,      VK_FORMAT_R32G32B32A32_UINT,       16, N48F_UINT | N48IF2_BITS(32) },
    { MTLPixelFormatRGBA32Sint,      VK_FORMAT_R32G32B32A32_SINT,       16, N48F_SINT | N48IF2_BITS(32) },
    { MTLPixelFormatRGB10A2Uint,     VK_FORMAT_A2B10G10R10_UINT_PACK32,  4, N48F_UINT | N48IF2_BITS(10) | N48IF2_ABITS(2) },   // red in the low bits, as RGB10A2Unorm above
};
static BOOL n48_nouint(void) {
    static BOOL v; static dispatch_once_t once;
    dispatch_once(&once, ^{ struct stat st; v = stat(N48_NOUINT_FILE, &st) == 0; if (v) N48LOG("integer colour formats (RG16Uint) OFF: kill file " N48_NOUINT_FILE " exists (read once per process)"); });
    return v;
}
// The component mapping of a view of format f whose client swizzle is swz: client channel -> (format's own mapping of that channel). Identity for every format but A8.
VkComponentMapping n48_view_map(const N48Fmt *f, MTLTextureSwizzleChannels swz) {
    static const VkComponentSwizzle base[6] = { VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A };
    static const VkComponentSwizzle a8[6] = { VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_R };
    const VkComponentSwizzle *m = (f && (f->flags & N48F_A8)) ? a8 : base;
    unsigned c[4] = { swz.red, swz.green, swz.blue, swz.alpha };
    VkComponentSwizzle o[4]; for (int i = 0; i < 4; i++) o[i] = c[i] < 6 ? m[c[i]] : VK_COMPONENT_SWIZZLE_IDENTITY;
    return (VkComponentMapping){ o[0], o[1], o[2], o[3] };
}
BOOL n48_is_identity_map(const VkComponentMapping *m) {
    return (m->r == VK_COMPONENT_SWIZZLE_R || m->r == VK_COMPONENT_SWIZZLE_IDENTITY) && (m->g == VK_COMPONENT_SWIZZLE_G || m->g == VK_COMPONENT_SWIZZLE_IDENTITY) &&
           (m->b == VK_COMPONENT_SWIZZLE_B || m->b == VK_COMPONENT_SWIZZLE_IDENTITY) && (m->a == VK_COMPONENT_SWIZZLE_A || m->a == VK_COMPONENT_SWIZZLE_IDENTITY);
}
_Static_assert(MTLPixelFormatBC1_RGBA==130, "BC format ABI");
_Static_assert(MTLPixelFormatBC1_RGBA_sRGB==131, "BC format ABI");
_Static_assert(MTLPixelFormatBC2_RGBA==132, "BC format ABI");
_Static_assert(MTLPixelFormatBC2_RGBA_sRGB==133, "BC format ABI");
_Static_assert(MTLPixelFormatBC3_RGBA==134, "BC format ABI");
_Static_assert(MTLPixelFormatBC3_RGBA_sRGB==135, "BC format ABI");
_Static_assert(MTLPixelFormatBC4_RUnorm==140, "BC format ABI");
_Static_assert(MTLPixelFormatBC4_RSnorm==141, "BC format ABI");
_Static_assert(MTLPixelFormatBC5_RGUnorm==142, "BC format ABI");
_Static_assert(MTLPixelFormatBC5_RGSnorm==143, "BC format ABI");
_Static_assert(MTLPixelFormatBC6H_RGBFloat==150, "BC format ABI");
_Static_assert(MTLPixelFormatBC6H_RGBUfloat==151, "BC format ABI");
_Static_assert(MTLPixelFormatBC7_RGBAUnorm==152, "BC format ABI");
_Static_assert(MTLPixelFormatBC7_RGBAUnorm_sRGB==153, "BC format ABI");
_Static_assert(MTLTextureUsageShaderRead==1 && MTLTextureUsagePixelFormatView==16, "BC usage ABI");
_Static_assert(MTLPrimitiveTypePoint==0 && MTLPrimitiveTypeLine==1 && MTLPrimitiveTypeLineStrip==2 && MTLPrimitiveTypeTriangle==3 && MTLPrimitiveTypeTriangleStrip==4, "indirect topology ABI");
_Static_assert(MTLIndexTypeUInt16==0 && MTLIndexTypeUInt32==1, "indirect index ABI");
// bpp is bytes per BLOCK only in this separate table; every BC consumer branches.
const N48Fmt n48_bcfmts[] = {
    { MTLPixelFormatBC1_RGBA, VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 8, N48F_BC },
    { MTLPixelFormatBC1_RGBA_sRGB, VK_FORMAT_BC1_RGBA_SRGB_BLOCK, 8, N48F_BC },
    { MTLPixelFormatBC2_RGBA, VK_FORMAT_BC2_UNORM_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC2_RGBA_sRGB, VK_FORMAT_BC2_SRGB_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC3_RGBA, VK_FORMAT_BC3_UNORM_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC3_RGBA_sRGB, VK_FORMAT_BC3_SRGB_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC4_RUnorm, VK_FORMAT_BC4_UNORM_BLOCK, 8, N48F_BC },
    { MTLPixelFormatBC4_RSnorm, VK_FORMAT_BC4_SNORM_BLOCK, 8, N48F_BC },
    { MTLPixelFormatBC5_RGUnorm, VK_FORMAT_BC5_UNORM_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC5_RGSnorm, VK_FORMAT_BC5_SNORM_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC6H_RGBFloat, VK_FORMAT_BC6H_SFLOAT_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC6H_RGBUfloat, VK_FORMAT_BC6H_UFLOAT_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC7_RGBAUnorm, VK_FORMAT_BC7_UNORM_BLOCK, 16, N48F_BC },
    { MTLPixelFormatBC7_RGBAUnorm_sRGB, VK_FORMAT_BC7_SRGB_BLOCK, 16, N48F_BC },
};
BOOL n48_bc_available(void) {
    if (n48_is_ws() || !n48_radv_open(NULL) || !N48R.bcEnabled || !vkGetPhysicalDeviceFormatProperties || !vkGetPhysicalDeviceImageFormatProperties) return NO;
    // All or none: the public capability and every BC lookup have one answer.
    static BOOL available; static dispatch_once_t once;
    dispatch_once(&once, ^{
        available = YES;
        const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
            VK_FORMAT_FEATURE_TRANSFER_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        for (unsigned i=0; i<sizeof n48_bcfmts/sizeof *n48_bcfmts; i++) {
            VkFormatProperties fp = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd,n48_bcfmts[i].vk,&fp);
            if ((fp.optimalTilingFeatures & need) != need) available = NO;
        }
    });
    return available;
}
const N48Fmt *n48_fmt(MTLPixelFormat f) {
    if (f == MTLPixelFormatRGB9E5Float && n48_is_ws()) return NULL;   // New for applications only; WindowServer keeps the answer it had
    for (size_t i = 0; i < sizeof n48_fmts / sizeof *n48_fmts; i++) if (n48_fmts[i].mtl == f) return ((n48_fmts[i].flags & N48F_INT) && n48_nouint()) ? NULL : &n48_fmts[i];
    if (atomic_load_explicit(&n48gl_live, memory_order_relaxed)) {
        static const N48Fmt glFormats[] = {
            { (MTLPixelFormat)40, VK_FORMAT_R5G6B5_UNORM_PACK16, 2, 0 },
            { (MTLPixelFormat)41, VK_FORMAT_R5G5B5A1_UNORM_PACK16, 2, 0 },
            { (MTLPixelFormat)42, VK_FORMAT_R4G4B4A4_UNORM_PACK16, 2, 0 },
            { MTLPixelFormatRGB9E5Float, VK_FORMAT_E5B9G9R9_UFLOAT_PACK32, 4, 0 },
        };
        for (unsigned i=0; i<sizeof glFormats/sizeof *glFormats; i++) if (glFormats[i].mtl==f) return &glFormats[i];
    }
    if (n48bc_bytes(f) && n48_bc_available())
        for (unsigned i=0; i<sizeof n48_bcfmts/sizeof *n48_bcfmts; i++) if (n48_bcfmts[i].mtl==f) return &n48_bcfmts[i];
    return NULL;
}
static const N48Fmt n48_dsfmts[] = {
    { MTLPixelFormatDepth16Unorm,          VK_FORMAT_D16_UNORM,          2, N48F_DS },
    { MTLPixelFormatDepth32Float,          VK_FORMAT_D32_SFLOAT,         4, N48F_DS },
    { MTLPixelFormatStencil8,              VK_FORMAT_S8_UINT,            1, N48F_DS },
    { MTLPixelFormatDepth32Float_Stencil8, VK_FORMAT_D32_SFLOAT_S8_UINT, 8, N48F_DS },
};
const N48Fmt *n48_fmt_ds(MTLPixelFormat f) {
    for (size_t i = 0; i < sizeof n48_dsfmts / sizeof *n48_dsfmts; i++) if (n48_dsfmts[i].mtl == f) return &n48_dsfmts[i];
    return NULL;
}
const N48Fmt *n48_fmt_any(MTLPixelFormat f) { const N48Fmt *c = n48_fmt(f); return c ? c : n48_fmt_ds(f); }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // the macOS 27 SDK deprecates Depth24Unorm_Stencil8, X24_Stencil8 and Managed: the asserts still name them (this bundle refuses the first two and never creates Managed depth textures)
_Static_assert((int)MTLPixelFormatDepth16Unorm == N48DP_MTL_DEPTH16 && (int)MTLPixelFormatDepth32Float == N48DP_MTL_DEPTH32 && (int)MTLPixelFormatStencil8 == N48DP_MTL_STENCIL8 &&
               (int)MTLPixelFormatDepth24Unorm_Stencil8 == N48DP_MTL_D24S8 && (int)MTLPixelFormatDepth32Float_Stencil8 == N48DP_MTL_D32S8 && (int)MTLPixelFormatX32_Stencil8 == N48DP_MTL_X32S8 &&
               (int)MTLPixelFormatX24_Stencil8 == N48DP_MTL_X24S8, "MTLPixelFormat depth/stencil values");
_Static_assert((int)VK_FORMAT_D16_UNORM == N48DP_VK_D16 && (int)VK_FORMAT_D32_SFLOAT == N48DP_VK_D32 && (int)VK_FORMAT_S8_UINT == N48DP_VK_S8 && (int)VK_FORMAT_D32_SFLOAT_S8_UINT == N48DP_VK_D32S8, "VkFormat depth/stencil values");
_Static_assert((int)VK_IMAGE_ASPECT_COLOR_BIT == N48DP_ASP_COLOR && (int)VK_IMAGE_ASPECT_DEPTH_BIT == N48DP_ASP_DEPTH && (int)VK_IMAGE_ASPECT_STENCIL_BIT == N48DP_ASP_STENCIL, "VkImageAspectFlagBits");
_Static_assert((int)VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT == N48DP_FEAT_SAMPLED && (int)VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT == N48DP_FEAT_DS_ATT, "VkFormatFeatureFlagBits");
_Static_assert((int)MTLTextureUsageShaderRead == N48DP_USE_READ && (int)MTLTextureUsageShaderWrite == N48DP_USE_WRITE && (int)MTLTextureUsageRenderTarget == N48DP_USE_RT && (int)MTLTextureUsagePixelFormatView == N48DP_USE_PFV, "MTLTextureUsage values (depth)");
_Static_assert((int)MTLStorageModeShared == N48DP_ST_SHARED && (int)MTLStorageModeManaged == N48DP_ST_MANAGED && (int)MTLStorageModePrivate == N48DP_ST_PRIVATE && (int)MTLStorageModeMemoryless == N48DP_ST_MEMORYLESS, "MTLStorageMode values");
#pragma clang diagnostic pop
_Static_assert((int)MTLTextureType2D == N48DP_T_2D && (int)MTLTextureType2DMultisample == N48DP_T_2DMS, "MTLTextureType values (depth)");
_Static_assert((int)MTLBlitOptionNone == N48DP_BLIT_NONE && (int)MTLBlitOptionDepthFromDepthStencil == N48DP_BLIT_DEPTH &&
               (int)MTLBlitOptionStencilFromDepthStencil == N48DP_BLIT_STENCIL, "MTLBlitOption depth/stencil values");
_Static_assert((int)MTLStoreActionDontCare == N48SA_DONTCARE && (int)MTLStoreActionStore == N48SA_STORE && (int)MTLStoreActionMultisampleResolve == N48SA_RESOLVE &&
               (int)MTLStoreActionStoreAndMultisampleResolve == N48SA_STORE_RESOLVE && (int)MTLStoreActionUnknown == N48SA_UNKNOWN && (int)MTLStoreActionCustomSampleDepthStore == N48SA_CUSTOM, "MTLStoreAction values");
_Static_assert((int)MTLLoadActionDontCare == N48LA_DONTCARE && (int)MTLLoadActionLoad == N48LA_LOAD && (int)MTLLoadActionClear == N48LA_CLEAR, "MTLLoadAction values");
_Static_assert((int)VK_ATTACHMENT_LOAD_OP_LOAD == N48VK_LOAD && (int)VK_ATTACHMENT_LOAD_OP_CLEAR == N48VK_CLEAR && (int)VK_ATTACHMENT_LOAD_OP_DONT_CARE == N48VK_LOAD_DONT_CARE &&
               (int)VK_ATTACHMENT_STORE_OP_STORE == N48VK_STORE && (int)VK_ATTACHMENT_STORE_OP_DONT_CARE == N48VK_STORE_DONT_CARE, "VkAttachmentLoadOp / StoreOp values");
_Static_assert((int)MTLCompareFunctionNever == N48DS_CMP_NEVER && (int)MTLCompareFunctionLess == N48DS_CMP_LESS && (int)MTLCompareFunctionEqual == N48DS_CMP_EQUAL && (int)MTLCompareFunctionLessEqual == N48DS_CMP_LE &&
               (int)MTLCompareFunctionGreater == N48DS_CMP_GREATER && (int)MTLCompareFunctionNotEqual == N48DS_CMP_NE && (int)MTLCompareFunctionGreaterEqual == N48DS_CMP_GE && (int)MTLCompareFunctionAlways == N48DS_CMP_ALWAYS, "MTLCompareFunction values");
_Static_assert((int)VK_COMPARE_OP_NEVER == N48DS_CMP_NEVER && (int)VK_COMPARE_OP_LESS == N48DS_CMP_LESS && (int)VK_COMPARE_OP_EQUAL == N48DS_CMP_EQUAL && (int)VK_COMPARE_OP_LESS_OR_EQUAL == N48DS_CMP_LE &&
               (int)VK_COMPARE_OP_GREATER == N48DS_CMP_GREATER && (int)VK_COMPARE_OP_NOT_EQUAL == N48DS_CMP_NE && (int)VK_COMPARE_OP_GREATER_OR_EQUAL == N48DS_CMP_GE && (int)VK_COMPARE_OP_ALWAYS == N48DS_CMP_ALWAYS, "VkCompareOp values");
_Static_assert((int)MTLStencilOperationKeep == N48DS_OP_KEEP && (int)MTLStencilOperationZero == N48DS_OP_ZERO && (int)MTLStencilOperationReplace == N48DS_OP_REPLACE && (int)MTLStencilOperationIncrementClamp == N48DS_OP_INC_CLAMP &&
               (int)MTLStencilOperationDecrementClamp == N48DS_OP_DEC_CLAMP && (int)MTLStencilOperationInvert == N48DS_OP_INVERT && (int)MTLStencilOperationIncrementWrap == N48DS_OP_INC_WRAP && (int)MTLStencilOperationDecrementWrap == N48DS_OP_DEC_WRAP, "MTLStencilOperation values");
_Static_assert((int)VK_STENCIL_OP_KEEP == N48DS_OP_KEEP && (int)VK_STENCIL_OP_ZERO == N48DS_OP_ZERO && (int)VK_STENCIL_OP_REPLACE == N48DS_OP_REPLACE && (int)VK_STENCIL_OP_INCREMENT_AND_CLAMP == N48DS_OP_INC_CLAMP &&
               (int)VK_STENCIL_OP_DECREMENT_AND_CLAMP == N48DS_OP_DEC_CLAMP && (int)VK_STENCIL_OP_INVERT == N48DS_OP_INVERT && (int)VK_STENCIL_OP_INCREMENT_AND_WRAP == N48DS_OP_INC_WRAP && (int)VK_STENCIL_OP_DECREMENT_AND_WRAP == N48DS_OP_DEC_WRAP, "VkStencilOp values");
_Static_assert((int)VK_DYNAMIC_STATE_VIEWPORT == N48VK_DYN_VIEWPORT && (int)VK_DYNAMIC_STATE_SCISSOR == N48VK_DYN_SCISSOR && (int)VK_DYNAMIC_STATE_DEPTH_BIAS == N48VK_DYN_DEPTH_BIAS && (int)VK_DYNAMIC_STATE_BLEND_CONSTANTS == N48VK_DYN_BLEND_CONSTANTS &&
               (int)VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK == N48VK_DYN_STENCIL_COMPARE_MASK && (int)VK_DYNAMIC_STATE_STENCIL_WRITE_MASK == N48VK_DYN_STENCIL_WRITE_MASK && (int)VK_DYNAMIC_STATE_STENCIL_REFERENCE == N48VK_DYN_STENCIL_REFERENCE, "VkDynamicState values");
_Static_assert((int)VK_SAMPLE_COUNT_2_BIT == 2 && (int)VK_SAMPLE_COUNT_4_BIT == 4 && (int)VK_SAMPLE_COUNT_8_BIT == 8, "VkSampleCountFlagBits are the counts");
// The device's sample counts that are usable for BOTH colour and depth/stencil framebuffer attachments.  0 until RADV is open.
unsigned n48_ms_mask(void) {
    if (!N48R.ok) return 0;
    return N48R.lim.framebufferColorSampleCounts & N48R.lim.framebufferDepthSampleCounts & N48R.lim.framebufferStencilSampleCounts;
}
// RADV's optimal-tiling features of a format (RADV must be open). 0 when the entry point is missing.
VkFormatFeatureFlags n48_fmt_feats(const N48Fmt *f) {
    VkFormatProperties fp = {0};
    if (vkGetPhysicalDeviceFormatProperties && f) vkGetPhysicalDeviceFormatProperties(N48R.pd, f->vk, &fp);
    return fp.optimalTilingFeatures;
}

void n48_add_protocols(Class c, const char **names, unsigned n, const char *tag) {
    for (unsigned i = 0; i < n; i++) {
        Protocol *p = objc_getProtocol(names[i]);
        BOOL added = p ? class_addProtocol(c, p) : NO;
        os_log(OS_LOG_DEFAULT, "Navi48Metal: +load %{public}s protocol %{public}s found %d added %d", tag, names[i], p != nil, added);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// bundle 9: n48_texdesc.h carries the numeric Metal / Vulkan values (it includes neither header); these asserts tie them to the real enums.
_Static_assert((int)MTLTextureType1D == N48TD_MTL_1D && (int)MTLTextureType1DArray == N48TD_MTL_1DARRAY && (int)MTLTextureType2D == N48TD_MTL_2D && (int)MTLTextureType2DArray == N48TD_MTL_2DARRAY &&
               (int)MTLTextureType2DMultisample == N48TD_MTL_2DMS && (int)MTLTextureTypeCube == N48TD_MTL_CUBE && (int)MTLTextureTypeCubeArray == N48TD_MTL_CUBEARRAY && (int)MTLTextureType3D == N48TD_MTL_3D, "MTLTextureType values");
_Static_assert((int)MTLTextureUsageShaderWrite == N48TD_USE_SHADERWRITE && (int)MTLTextureUsageRenderTarget == N48TD_USE_RENDERTARGET, "MTLTextureUsage values");
_Static_assert((int)VK_IMAGE_TYPE_1D == N48TD_VK_IMAGE_1D && (int)VK_IMAGE_TYPE_2D == N48TD_VK_IMAGE_2D && (int)VK_IMAGE_TYPE_3D == N48TD_VK_IMAGE_3D, "VkImageType values");
_Static_assert((int)VK_IMAGE_VIEW_TYPE_1D == N48TD_VK_VIEW_1D && (int)VK_IMAGE_VIEW_TYPE_2D == N48TD_VK_VIEW_2D && (int)VK_IMAGE_VIEW_TYPE_3D == N48TD_VK_VIEW_3D && (int)VK_IMAGE_VIEW_TYPE_CUBE == N48TD_VK_VIEW_CUBE &&
               (int)VK_IMAGE_VIEW_TYPE_1D_ARRAY == N48TD_VK_VIEW_1D_ARRAY && (int)VK_IMAGE_VIEW_TYPE_2D_ARRAY == N48TD_VK_VIEW_2D_ARRAY && (int)VK_IMAGE_VIEW_TYPE_CUBE_ARRAY == N48TD_VK_VIEW_CUBE_ARRAY, "VkImageViewType values");
_Static_assert((unsigned)VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT == N48TD_VK_CREATE_CUBE_COMPATIBLE, "VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT");
