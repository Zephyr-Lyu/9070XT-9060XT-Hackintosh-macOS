//
//  Navi48InternalResources.h — MTLBuffer, MTLTexture, MTLHeap, samplers, depth/stencil state, fences.
//  One of the topic headers of Navi48Internal.h: included from there, in the order listed there, never on its own.
//
#pragma once

// ---------------------------------------------------------------------------------------------------------------
// N48Buffer: minimal MTLBuffer (10a: Shared only) = VkBuffer + host-visible coherent VkDeviceMemory, mapped once.
// ---------------------------------------------------------------------------------------------------------------
// MANAGED BUFFERS WITH A COPY IN VIDEO MEMORY ("twin"), for Adobe video / image applications.
// Until now a Managed buffer was ONE host-visible allocation in system memory (the same as Shared). Premiere Pro keeps every video frame in
// a Managed buffer (3840x2160 RGBA32Float = 132.7 MB) with a linear texture over it, and its kernels read / write the frame both ways: as the
// texture and as the raw buffer. Measured during an export (pass timing): PixelFormatConvert_BGRA_4444_32f_To_YUV_420_..._BIPLANAR_8u, a
// kernel with four BUFFER bindings and no texture, took 20.5 ms a frame reading the 132.7 MB frame from system memory over PCIe, and the
// texture's path (b) copies moved the same 132.7 MB to video memory and back around every command buffer (lol-test/managed/mb.m: writing
// the linear texture 11.4 ms, a private one 1.2 ms). A 17 min 4K60 clip took ~38 min to export.
// A twin buffer is what a discrete card's Managed buffer is in Metal: the GPU's copy lives in video memory (_vkbuf, device-local) and the
// CPU's copy (-contents) in a Shared companion buffer (_tw). They are brought together only where Metal's contract says so:
//   * -didModifyRange: copies CPU -> GPU (one copy command on the queue, not waited for: every command buffer committed later sees it);
//   * -[MTLBlitCommandEncoder synchronizeResource:] / synchronizeTexture: copies GPU -> CPU in that command buffer;
//   * newBufferWithBytes and a linear texture's replaceRegion count as a CPU modification; its getBytes synchronizes first.
// Premiere follows the contract (GF::MetalDeviceBufferManager::UnMapData / RegisterBuffer -> didModifyRange:, GF::MetalCommandQueue::
// CopyDeviceToHost -> synchronizeResource:). Only buffers of at least 1 MiB (the small parameter buffers stay one allocation), only in
// Adobe Premiere Pro / Media Encoder / Photoshop / After Effects, never inside a heap. Kill file /private/tmp/n48m-notwin (read once).
#define N48TW_MIN_BYTES (1ull << 20)
// ---- defined in Navi48CoreResources.m
N48_SHARED BOOL n48tw214_rule(void);
N48_SHARED void n48tw214_note(void);
N48_SHARED BOOL n48tw_on(void);
N48_SHARED BOOL n48gld220_caller(void *ra);
N48_SHARED extern _Atomic int n48cl222_seen;
// ---- defined in Navi48RenderEncoder.m
N48_SHARED void n48cl222_mark_seen(void);
// ---- defined in Navi48CoreResources.m
N48_SHARED BOOL n48cl220_process(void);
N48_SHARED extern __thread int n48tw223_force;
// Runs a client's no-copy deallocator once, when the last imported piece of a pieced twin lets go of it (and only if armed).
@interface N48DeallocBox223 : NSObject { @public void (^d)(void *, NSUInteger); void *p; NSUInteger len; BOOL armed; }
@end
// ---- defined in Navi48CoreResources.m
N48_SHARED BOOL n48tw220_want(NSUInteger opts, NSUInteger len, void *caller);
// ---- defined in Navi48EncoderShared.m
N48_SHARED void n48_full_barrier(VkCommandBuffer cb);
@class N48Buffer;
@interface N48Buffer : _MTLResource {
    N48Buffer *_tw;   // The CPU copy of a twin (Managed) buffer; nil = one allocation
    NSArray *_twc;    // The CPU copy in imported pieces of <= 256 MiB (_tw = the first); nil = one piece
    id _dev; NSUInteger _len; void *_ptr; VkBuffer _vkbuf; VkDeviceMemory _vkmem; NSString *_lbl; NSUInteger _opts; NSUInteger _asz;
    N48_RES_IVARS
    BOOL _noacct;   // heap resource: the heap's size is in n48_alloc_total, not this buffer's memory
    N48Mem _pm; BOOL _pooled;   // P1: the memory comes from the pool (slab range / recycled allocation / own allocation made through n48_mem_alloc); _vkmem is then NULL
    void (^_deallocator)(void *, NSUInteger); BOOL _imported;   // no-copy buffer: client memory imported as host memory; the block is called once, at release
    dispatch_group_t _impG; N48Buffer *_impFB;   // The import runs in the background (left when it is done); the stand-in buffer of a failed one
    // Metal 52 BEGIN buffer_ivar: step B. This buffer and its memory were created for a device address.
    BOOL _m3bda;
    // Metal 52 END buffer_ivar
    uint8_t _ptDomain;   // GPU backing after allocation/fallback: 0 unknown, 1 local, 2 host
}
- (unsigned)n48PTDomain;
- (void)n48MarkBusy230:(uint64_t)s;
- (uint64_t)uniqueIdentifier;
// Metal 52 BEGIN buffer_api: step B. The Vulkan device address of the whole buffer, or 0.
- (uint64_t)n48M3Address;
// Metal 52 END buffer_api
- (instancetype)initWithDevice:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err;
- (instancetype)initWithDevice:(id)dev bytesNoCopy:(void *)p length:(NSUInteger)len options:(NSUInteger)opts deallocator:(void (^)(void *, NSUInteger))d error:(NSError **)err;
- (BOOL)n48Imported;
- (BOOL)n48Twin;
- (void)n48DidModify:(NSRange)r;
- (instancetype)initN48TwinOfNoCopy:(N48Buffer *)cpu device:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err;
- (instancetype)initN48TwinOfNoCopyPieces:(NSArray *)pieces pointer:(void *)p device:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err;
- (BOOL)n48LinBacking215:(VkDeviceMemory *)mem base:(uint64_t *)base alloc:(uint64_t *)alloc type:(uint32_t *)mt;
- (void)n48TwinToHost:(VkCommandBuffer)cmd;   // Video memory -> the CPU copy, recorded in cmd
- (void)n48AdoptHeap:(N48Heap *)h offset:(NSUInteger)o size:(NSUInteger)sz bid:(uint64_t)bid;
- (VkBuffer)vkBuffer;
- (uint64_t)n48KeyId;
- (VkBuffer)n48GLStableBuffer;
- (VkBuffer)n48GLStableLength:(NSUInteger *)length;
@end

// Premiere registers every decoded 4K NV12 frame (12.5 MB of its own memory) as a no-copy buffer and releases it after the frame. The
// release (GPU VA unmap + kernel BO free + unwire) ran on Premiere's render thread: 30 % of it (22 Nov 09:10). The GPU no longer uses a buffer
// that is being deallocated (command buffers retain what they use), so the free goes to one serial background queue instead; the client's
// deallocator runs after it, as before. At most N48AF_MAX frees wait (then the caller's thread does it, as before). Adobe media applications
// only; off: /private/tmp/n48m-noasyncfree.
#define N48AF_MAX 64
// The import of a no-copy buffer in the background. With 204 Premiere's render thread spent 66 % of its time (22 Nov 09:21) inside
// newBufferWithBytesNoCopy for each decoded 4K NV12 frame (kernel wire + page list + GPU VA map, ~3 ms); it registers the frame's memory first,
// has the decoder fill it and uses it on the GPU afterwards. So the buffer object is returned at once and the import runs on one serial
// background queue; whoever needs the Vulkan buffer (-vkBuffer: every encoder, the texture upload) waits for it there, normally not at all.
// The buffer is retained until its import is done, so the client's memory cannot be released under it. A background import that fails (none
// seen since the handle race was fixed in 201) is logged and replaced by an ordinary buffer that receives a copy of the client's memory at
// every use (GPU writes to it do not reach the client then). At most N48AI_MAX imports wait; beyond that the import is done in place, as before.
// Adobe media applications only, buffers >= 1 MiB; off: /private/tmp/n48m-noasyncimport.
#define N48AI_MAX 16


// ---------------------------------------------------------------------------------------------------------------
// Common helpers for the 10b-10d classes.
// ---------------------------------------------------------------------------------------------------------------
#define N48_DNR(cls) \
    - (void)doesNotRecognizeSelector:(SEL)sel { \
        N48LOG("UNRECOGNIZED selector %s on " #cls, sel_getName(sel)); \
        [super doesNotRecognizeSelector:sel]; }

// flags: N48F_A8 = Metal A8Unorm stored as VK R8_UNORM; sampling goes through a view with components (0,0,0,R) (Metal returns (0,0,0,a)); a render target of this
// format is refused (a Vulkan attachment view must be identity, so a fragment's alpha cannot be steered into the R8 image).
#define N48F_A8 1u
#define N48F_UINT 4u   // bundle 19: an unsigned-integer colour format (RG16Uint): clears fill .uint32, the magenta fallback is masked off, /private/tmp/n48m-nouint restores the old refusal. (2u is N48F_DS below.)
#include "n48_intfmt2.h"   // N48IF2_SINT, channel widths in the flags, the signed clear conversion (tests/test-m82.c)
#define N48F_SINT N48IF2_SINT
#define N48F_INT (N48F_UINT | N48F_SINT)
// Metal A8Unorm as VK_FORMAT_A8_UNORM_KHR (VK_KHR_maintenance5; RADV on gfx12 offers sampled / colour attachment / blend / storage). Used for
// A8Unorm render-target textures and A8Unorm pipeline attachments only; every other A8Unorm texture stays R8 + the (0,0,0,R) view (N48F_A8), as before.
// The KHR format samples as (0,0,0,a) by itself, so its views are identity. Off: /private/tmp/n48m-noa8k (read at device creation).
#define N48F_A8K 32u
typedef struct { MTLPixelFormat mtl; VkFormat vk; uint32_t bpp; uint32_t flags; } N48Fmt;
// ---- defined in Navi48Buffer.m
N48_SHARED extern const N48Fmt n48_fmt_a8k;
N48_SHARED BOOL n48rt3d_on(void);
#define N48_NOUINT_FILE "/private/tmp/n48m-nouint"   // bundle 19: exists -> the integer formats are refused as before (nil), read ONCE per process
// ---- defined in Navi48Buffer.m
N48_SHARED VkComponentMapping n48_view_map(const N48Fmt *f, MTLTextureSwizzleChannels swz);
N48_SHARED BOOL n48_is_identity_map(const VkComponentMapping *m);
#define N48F_BC 8u
// ---- defined in Navi48Buffer.m
N48_SHARED extern const N48Fmt n48_bcfmts[14];
N48_SHARED BOOL n48_bc_available(void);
N48_SHARED const N48Fmt *n48_fmt(MTLPixelFormat f);
// bundle 10: the depth / stencil formats live in their OWN table, so n48_fmt (colour targets, IOSurface- and buffer-backed textures, views, heaps' colour sizing) answers for them exactly as before: NULL.
// Depth24Unorm_Stencil8 is not in it (AMD has no D24S8 on this path).  The numbers are tied to n48_depth.h by the asserts below.
#define N48F_DS 2u
// ---- defined in Navi48Buffer.m
N48_SHARED const N48Fmt *n48_fmt_ds(MTLPixelFormat f);
N48_SHARED const N48Fmt *n48_fmt_any(MTLPixelFormat f);
N48_SHARED unsigned n48_ms_mask(void);
N48_SHARED VkFormatFeatureFlags n48_fmt_feats(const N48Fmt *f);
N48_SHARED void n48_add_protocols(Class c, const char **names, unsigned n, const char *tag);

@class N48CommandBuffer;
@class N48Texture;
// N48Texture: VkImage (optimal, DEVICE_LOCAL), always TRANSFER_SRC|DST (10c).
// ---------------------------------------------------------------------------------------------------------------
@interface N48Texture : _MTLResource {
    id _dev; NSUInteger _w, _h; MTLPixelFormat _pf; const N48Fmt *_fmt; NSUInteger _usage; NSUInteger _opts;
    VkImageUsageFlags _m3ImageUsage; VkImageView _m3StorageView; BOOL _m3StorageTried; uint64_t _m3Published;
    VkImage _img; VkDeviceMemory _mem; VkImageView _view; VkImageLayout _layout; NSString *_lbl; NSUInteger _size;
    // 11h.6 IOSurface backing: the surface's pages are imported (VK_EXT_external_memory_host) as _imem. Path (a) _iosLinear: the VkImage is LINEAR and bound
    // to _imem itself. Path (b): the VkImage is optimal/device-local and _ibuf (a VkBuffer over _imem) is copied to/from it around each command buffer.
    uint8_t _shWhy;   // Why an IOSurface texture has NO shadow (n48sh_why_name), logged when the GPU writes it
    struct n48sh_e *_shadow;   // The linear image lives in the surface's shared VRAM shadow (NULL = on the surface's pages / path (b)); _ibuf is then the copy buffer over the pages
    IOSurfaceRef _ios; NSUInteger _iosPlane; BOOL _iosLinear; VkDeviceMemory _imem; VkBuffer _ibuf; uint8_t *_ibase; size_t _ialloc, _ibpr; NSUInteger _ioff;   // P2: _ioff = the plane's byte offset inside the imported allocation (0 for plane 0 / single-plane)
    // gap census: texture views (newTextureViewWithPixelFormat:...) share the ROOT texture's VkImage; _root is the image owner (nil for a root texture).
    N48Texture *_root; MTLTextureSwizzleChannels _swz;
    BOOL _storageTexel; N48Buffer *_gl94Buffer; VkBufferView _gl94BufferView; PFN_vkDestroyBufferView _gl94DestroyView;
    unsigned _aspects, _samples;   // bundle 10: _aspects = every VkImageAspect of a depth/stencil format (0 = colour: colour, view, IOSurface- and buffer-backed textures); _samples = the sample count (0 = 1)
    BOOL _cubeOK;   // The image was created CUBE_COMPATIBLE (a cube, or a square 2D array of 6n slices)
    BOOL _arrSt;    // A 2D array whose image has storage usage: -n48StorageView names all its slices
    unsigned _tdk;   // bundle 9: N48TD_K_* (0 = 2D, so IOSurface-, buffer-backed and view textures stay 2D); _layers is also set for cube (6) and 2DArray (arrayLength)
    BOOL _is1D, _arr1D; NSUInteger _layers;   // m11h3: MTLTextureType1D / 1DArray (VkImageType 1D, arrayLayers = _layers); 2D textures keep _is1D NO, _layers 0
    // m11h9: mip levels (2D and 3D), 3D textures (VkImageType 3D, _depth slices) and A8 (the view carries a swizzle, so an identity view per level is made on demand for attachments / storage)
    NSUInteger _levels, _depth; BOOL _is3D, _viewSwz, _rt3d; NSMutableDictionary<NSNumber *, NSNumber *> *_lvViews;
    uint32_t _vlevel;   // A view of ONE mip level of its root: that level (0 for a root and for a level-0 view). Every copy / blit through this object adds it.
    uint32_t _vslice;   // A view of ONE slice of a cube / 2D-array root: that layer (0 otherwise). Added like _vlevel.
    N48Texture *_vparent;   // A view made from a VIEW: that view (parentTexture); _root stays the image owner and _vlevel / _vslice stay relative to the root
    N48Buffer *_hostBuf; NSUInteger _hoff;   // no-copy: the texture is backed by this buffer's memory at _hoff (copy path b, as an IOSurface texture)
    N48_RES_IVARS
    uint64_t _acct;   // bytes added to n48_alloc_total for this texture's image memory
    N48Mem _pm; BOOL _pooled;   // P1: _mem's role is played by _pm (slab range / recycled / own allocation through n48_mem_alloc); _mem is then NULL
    BOOL _impShared, _iosNoBase;   // P4: _imem is a shared import-cache entry (give it back with n48_imp_put, never vkFreeMemory); _iosNoBase = a protected IOSurface with no CPU mapping: a GPU-only texture (no _imem/_ibuf/_ibase, n48IsIOS is NO)
    BOOL _disp; VkBuffer _dbuf;   // S5.2a: CoreDisplay display surface (D-copy source); _dbuf = a VkBuffer over _imem when path (a) has no _ibuf
    unsigned _smpLay;   // n48SampleLayout (0 = not worked out yet; no sampled layout is 0)
    uint64_t _chash;   // Metal 303: hash of the whole contents as the CPU last uploaded them (small sampled-only textures of WindowServer), 0 = not known
    BOOL _led;   // build 16 (P5 Step 0): entered in the live-import ledger (removed in -dealloc)
}
- (void)n48MarkBusy230:(uint64_t)s;
- (uint64_t)uniqueIdentifier;
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d error:(NSError **)err;
- (void)n48AdoptHeap:(N48Heap *)h offset:(NSUInteger)o size:(NSUInteger)sz bid:(uint64_t)bid;
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d iosurface:(IOSurfaceRef)s plane:(NSUInteger)plane error:(NSError **)err;
- (instancetype)initViewOf:(N48Texture *)root pixelFormat:(MTLPixelFormat)pf swizzle:(MTLTextureSwizzleChannels)swz level:(NSUInteger)level levels:(NSUInteger)nlev slice:(NSUInteger)slice slices:(NSUInteger)nsl kind:(unsigned)kind error:(NSError **)err;
- (VkBufferView)n48StorageBufferView;
- (VkImageView)n48StorageView;   // what a shader writes through (a 2D array: all its slices)
- (VkBufferView)n48GLBufferView;
- (VkImageLayout)n48SampleLayout;   // n48_m3_sample_layout, remembered by the texture
- (uint32_t)n48ViewSlice;   // The root's layer this object names as its slice 0
- (uint32_t)n48SliceCount;
- (uint32_t)n48ViewLevel;   // The root's mip level this object names as its level 0
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d buffer:(N48Buffer *)b offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr error:(NSError **)err;
- (NSUInteger)n48IOSOffset;
- (IOSurfaceRef)n48UCSurface;   // build 16 (F3): the retained surface (also for a GPU-only texture), NULL for a buffer-backed one
- (void)n48AliasKey:(uint32_t *)sid off:(uint64_t *)off;   // build 16 (P1): the range this texture covers: (IOSurface id, plane offset), or (0, host address) for a buffer-backed texture
- (BOOL)n48IsIOS;
- (VkImageLayout)n48GLCacheableLayout;
- (const VkImageLayout *)n48PlainSampleLayout:(VkImageLayout *)want;   // Where a plain texture's (or its root's) layout is kept, and the layout a sampled use needs; NULL = not plain
- (N48Buffer *)n48HostBuf;   // The buffer a linear texture lies over (nil = none); a view answers for its root
- (BOOL)n48IsDisp;
- (VkBuffer)n48DispBuf;
- (BOOL)n48DispImgOnly;   // P6: a display surface with no CPU mapping (protected): its copy source is the VkImage, not a buffer
- (unsigned)n48DispSid;   // P6: IOSurfaceGetID of the retained surface for any display texture (n48IOSRef is nil for a base-less one)
- (uint32_t)n48DispPF;    // IOSurfaceGetPixelFormat of the same surface (0 = none)
- (const uint8_t *)n48IBase;
- (IOSurfaceRef)n48IOSRef;
- (BOOL)n48OwnMemory;   // The image's memory is this driver's own allocation (no IOSurface of any kind, no buffer memory)
- (BOOL)n48IOSLinear;
- (struct n48sh_e *)n48Shadow;
- (uint8_t)n48ShWhy;
- (N48Texture *)n48Base;   // A view's root texture (self for a root): IOSurface bookkeeping always runs on the root
- (VkBuffer)n48IOSBuffer;
- (size_t)n48IOSBytesPerRow;
- (VkImage)vkImage;
- (VkImageView)vkView;
- (VkImageView)n48M3StorageView;
- (NSUInteger)usage;
- (void)n48M3Published:(uint64_t)handle;
- (uint32_t)n48Layers;
- (uint32_t)n48Levels;
- (unsigned)n48Aspects;   // bundle 10: VkImageAspectFlags of every barrier / attachment view of this texture (colour for the colour world)
- (BOOL)n48IsDS;
- (BOOL)n48IsUInt;   // bundle 19: an unsigned-integer colour format (RG16Uint)
- (BOOL)n48IsSInt;   // A signed-integer colour format
- (uint32_t)n48FmtFlags;
- (BOOL)n48IsView;
- (NSUInteger)n48Samples;
- (unsigned)n48CopyAspect;   // the aspect of a buffer<->image copy (0 = refuse: a combined depth/stencil format)
- (VkImageView)n48AttViewLevel:(uint32_t)lv;
- (VkImageView)n48StorageView;   // What a shader writes through: level 0 of this texture (or view), every layer of a cube / cube array / 2D array
- (VkImageView)n48AttViewLevel:(uint32_t)lv layer:(uint32_t)ly count:(uint32_t)n;   // N layers (or depth planes of a 3D render target) as one attachment view; NULL = not possible
- (BOOL)n48Rt3D;
- (VkImageView)n48AttViewLevel:(uint32_t)lv layer:(uint32_t)ly;   // bundle 9: cube / 2D array render targets and attachments are per-layer 2D views
- (VkFormat)vkFormat;
- (BOOL)n48IsBC;
- (uint32_t)bytesPerPixel;
- (VkImageLayout)layout;
- (void)setLayout:(VkImageLayout)l;
- (uint64_t)n48CHash;
- (NSUInteger)iosurfacePlane;
- (NSUInteger)width;
- (NSUInteger)height;
- (NSUInteger)depth;
- (NSUInteger)mipmapLevelCount;
- (MTLTextureType)textureType;
- (MTLStorageMode)storageMode;
@end
// ---- defined in Navi48Texture.m
N48_SHARED BOOL n48icbpos_off(void);
@interface N48Buffer (N48Shared)   // methods of the class that other parts call
- (void *)contents;
- (NSUInteger)length;
- (id)device;
- (NSUInteger)resourceOptions;
- (MTLStorageMode)storageMode;
- (MTLCPUCacheMode)cpuCacheMode;
- (MTLHazardTrackingMode)hazardTrackingMode;
- (void)didModifyRange:(NSRange)r;
- (BOOL)isAliasable;
- (NSUInteger)heapOffset;
- (NSUInteger)setPurgeableState:(NSUInteger)st;
- (id)heap;
- (void)makeAliasable;
- (NSUInteger)allocatedSize;
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr;
@end
N48_SHARED N48Texture *n48icbpos_linear(id buf);
N48_SHARED BOOL n48_fresh_ds_ok(N48Texture *t);
N48_SHARED BOOL n48_fresh_att_ok(N48Texture *t);
N48_SHARED void n48_fresh_missed(N48Texture *t, int attachment, const char *how);
N48_SHARED void n48_fresh_counted(N48Texture *t, const char *how);
N48_SHARED VkImageLayout n48_m3_sample_layout(N48Texture *t);
N48_SHARED VkImageLayout n48_m3_sample_layout_of(N48Texture *t);   // worked out anew
// ---- defined in Navi48PipelineStates.m
N48_SHARED void n48_m3_heap_retire(uint64_t handle, int sampler);
// ---- defined in Navi48Texture.m
N48_SHARED void n48_tex_to(VkCommandBuffer cmd, N48Texture *t, VkImageLayout nl);
N48_SHARED BOOL n48_region_ok(N48Texture *t, MTLRegion r, NSUInteger level, NSUInteger slice, const char *what);
@interface N48Texture (N48Shared)   // methods of the class that other parts call
- (void)replaceRegion:(MTLRegion)r mipmapLevel:(NSUInteger)lvl withBytes:(const void *)bytes bytesPerRow:(NSUInteger)bpr;
- (id)device;
- (MTLPixelFormat)pixelFormat;
- (NSUInteger)arrayLength;
- (id)parentTexture;
- (id)buffer;
@end

// ---------------------------------------------------------------------------------------------------------------
// m11 H1: MTLHeap (automatic heaps). SkyLight's MetalCompositor sends -[MTLDevice newHeapWithDescriptor:] through MPSSupportsMTLDevice -> MPSDevice::MPSDevice
// (MPSCore 0x7ff810821b40: setSize: / setStorageMode: / setCpuCacheMode: / setResourceOptions: / setProtectionOptions: / newHeapWithDescriptor:, then
// -setPurgeableState:3 and -size on the heap; CONFIRMED against the carved MPSCore and the WindowServer crash report of an earlier run).
// Design: the heap is a BUDGET OBJECT with a first-fit offset allocator. It holds no memory. Every buffer/texture made from it is an ordinary N48Buffer /
// N48Texture (own VkBuffer / VkImage + VkDeviceMemory) whose -heap, -heapOffset, -allocatedSize and -isAliasable answer for the heap and whose release (or
// -makeAliasable) returns the budget. The heap's size is added to the device's currentAllocatedSize at creation (an Apple-silicon Mac does the same: the whole heap is
// resident) and the heap's resources are not counted again. Aliasing does not exist (placement heaps are refused), so two live resources never share bytes.
// Values below were measured on an Apple-silicon Mac first (mtlprobe heap): size rounds up to 16 KiB; usedSize = sum of the requested sizes (not rounded);
// maxAvailableSizeWithAlignment = largest free gap after aligning its start; automatic heaps return nil for the offset variants; hazardTrackingMode
// Default becomes Untracked; resourceOptions = storage << 4 | cpuCache | hazard << 8; setPurgeableState: returns the previous state (initially NonVolatile).
// Bundle-specific refusals (an Apple-silicon Mac aborts in its validation layer on these, so they are PC-only tests): resource storage/cpu-cache mode different from the
// heap's, a Tracked/Untracked request that differs from the heap's, Memoryless/placement/sparse heaps.
// ---------------------------------------------------------------------------------------------------------------
#define N48_HEAP_PAGE   16384ULL
#define N48_HEAP_ALIGN  256ULL
#define N48_HEAP_MAX    (0x300000000ULL)   /* 12 GiB, the recommended working set */
// ---- defined in Navi48TextureClass.m
N48_SHARED NSUInteger n48_alup(NSUInteger v, NSUInteger a);
N48_SHARED BOOL n48_heap_tex_sa(MTLTextureDescriptor *d, NSUInteger *size, NSUInteger *align);
// ---- defined in Navi48HeapSampler.m
@interface N48Heap (N48Shared)   // methods of the class that other parts call
- (instancetype)initWithDevice:(id)dev descriptor:(MTLHeapDescriptor *)d;
@end
N48_SHARED MTLSizeAndAlign n48_heap_size_align(id dev, NSUInteger length, NSUInteger options, MTLTextureDescriptor *td);
N48_SHARED BOOL n48_heap_note_reference(id cb, id resource);   // YES = the command buffer is marked: it uses a resource of a memory heap
N48_SHARED void n48_heap_keep_uncertain(id cb, VkResult result);
N48_SHARED id<MTLBuffer> n48ps_new_buffer(id dev, NSUInteger length, MTLResourceOptions options, NSInteger ps);
N48_SHARED NSString *n48ps_update_buffer(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLBuffer> buffer, id<MTLHeap> heap, const MTL4UpdateSparseBufferMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
N48_SHARED NSString *n48ps_copy_buffer(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLBuffer> src, id<MTLBuffer> dst, const MTL4CopySparseBufferMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
N48_SHARED NSString *n48pst_update(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLTexture> texture, id<MTLHeap> heap, const MTL4UpdateSparseTextureMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
N48_SHARED NSString *n48pst_copy(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLTexture> src, id<MTLTexture> dst, const MTL4CopySparseTextureMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
// 11e binding model (metal2vulkan docs/REFLECTION.md, "Descriptor ABI (binding map)"; src/reflect/mod.rs constants).
// Every descriptor-backed Metal resource is a descriptor in ONE set; within the set (default ABI):
//   [[buffer(n)]]  -> binding n (0..31), storage buffer        [[texture(n)]] sampled  -> binding 32+n (32..159), sampled image
//   [[sampler(n)]] -> binding 160+n (n 0..15), sampler; a constexpr sampler ("StaticSampler") takes the first free binding in 160..191
//   writable [[texture(n)]] -> binding 480+n (480..607), storage image     synthetic (BufferAddressTable etc.) >= 640
//   compute dispatch grid -> 48-byte push-constant block (12 u32) + spec ids 0,1,2 = local size (KERNEL_LOCAL_SIZE_SPEC_IDS)
//   [[stage_in]] vertex attributes -> Vulkan vertex-input Location (= attribute index), buffer index = binding.
// Each stage is translated independently and both use set 0, so vertex buffer(0) and fragment buffer(0) would collide. Metal
// keeps the two argument tables apart, so the bundle keeps them apart too: the FRAGMENT module's DescriptorSet decorations are
// rewritten 0 -> 1 when the pipeline is built (the equivalent of TransformOptions::with_descriptor_layout(set = 1) that
// REFLECTION.md offers per independently translated stage); binding numbers inside a set are untouched. Vertex = set 0, fragment
// = set 1, compute = set 0. Static samplers and the compute dispatch contract come from spvcache/<sha>.meta.json (add-air.py).
// ---------------------------------------------------------------------------------------------------------------

// ---- samplers ----
typedef struct { int minF, magF, mipF, as, at, ar, border, cmp; BOOL unnorm; float lodMin, lodMax; const VkSamplerCustomBorderColorCreateInfoEXT *custom; BOOL customInteger; float aniso; } N48SampCfg;   // Metal enum values
// ---- defined in Navi48HeapSampler.m
N48_SHARED VkSampler n48_make_sampler(const N48SampCfg *c, NSError **err);

@interface N48SamplerState : NSObject { uint64_t _uid; id _dev; NSString *_lbl; VkSampler _s; MTLSamplerDescriptor *_gl92Desc; NSMutableDictionary *_gl92Lods; }
- (instancetype)initWithDevice:(id)dev descriptor:(MTLSamplerDescriptor *)d error:(NSError **)err;
- (VkSampler)vkSampler;
- (uint64_t)n48KeyId;   // n48_setcache.h
- (id)n48GLMin:(float)lo max:(float)hi;
@end

// ---- gap census: depth/stencil state and fences ----
// MTLDepthStencilState: SkyLight and QuartzCore create one each at start-up (-newDepthStencilStateWithDescriptor:, census rdt1), and the compositor sends
// -setDepthStencilState: on its encoders. The render passes here have colour attachments only (no depth/stencil exist), for which Metal makes the
// state a no-op, so this object records the descriptor and nothing else.
// bundle 10: the state IS used now (a pipeline with a depth/stencil attachment reads it at every draw): compare, depth write, the two stencil faces (compare, ops, masks).
typedef struct { unsigned long cmp; int write; n48ds_face_in_t f, b; uint32_t fRead, fWrite, bRead, bWrite; } N48DSInfo;
// ---- defined in Navi48HeapSampler.m
N48_SHARED N48DSInfo n48_dsinfo_default(void);
@interface N48DepthStencilState : NSObject { id _dev; NSString *_lbl; MTLDepthStencilDescriptor *_d; N48DSInfo _info; }
- (instancetype)initWithDevice:(id)dev descriptor:(MTLDepthStencilDescriptor *)d;
- (MTLDepthStencilDescriptor *)n48Descriptor;
- (N48DSInfo)n48Info;
@end

// MTLFence: encoders update/wait fences (-updateFence:afterStages:, -waitForFence:beforeStages:). Every encoder here ends with a full memory barrier and
// all work goes through ONE VkQueue in submission order, so a fence between encoders of one device is already satisfied by ordering; the object only
// carries identity and label.
@interface N48Fence : NSObject { id _dev; NSString *_lbl; }
- (instancetype)initWithDevice:(id)dev;
@end

// Residency / fence calls that are satisfied by the rules above, shared by all three encoders.
#define N48_ENCODER_NOOPS \
    - (void)n48M3Use:(id)r usage:(NSUInteger)u { \
        if (_ended) { [_cb n48Fail:@"useResource after endEncoding"]; return; } \
        if (n48_rt_use(_cb,r,u)) return; /* M72 */ \
        if ((! [r isKindOfClass:[N48Texture class]] && ![r isKindOfClass:[N48Buffer class]]) || [r device] != [_cb device]) { N48_ONCE("Metal 3 useResource: not a texture / buffer of this device; ignored"); return; } \
        if ([r isKindOfClass:[N48Texture class]] && (u & MTLResourceUsageWrite) && ![(N48Texture *)r n48M3StorageView]) { N48_ONCE("Metal 3 useResource Write: a texture that cannot be a storage image (usage / format / samples) is declared for reading only"); u &= ~(NSUInteger)MTLResourceUsageWrite; } \
        if ([r isKindOfClass:[N48Texture class]] && (u & MTLResourceUsageWrite)) _m3Write = YES; \
        if ([r isKindOfClass:[N48Buffer class]] && [[r heap] isKindOfClass:[N48MemoryHeap class]]) (void)[(N48Buffer *)r vkBuffer]; /* M65: activate a declared address buffer */ \
        _m3Dirty = YES; \
        if (!_m3Uses) _m3Uses = [NSMapTable strongToStrongObjectsMapTable]; \
        [_m3Uses setObject:@([[_m3Uses objectForKey:r] unsignedIntegerValue] | u) forKey:r]; [_cb n48Retain:r]; \
    } \
    - (void)useResource:(id)r usage:(NSUInteger)u { if (n48_m3_status() == N48M3_ENABLED) { [self n48M3Use:r usage:u]; return; } (void)r; (void)u; N48_ONCE("useResource: memory is always resident; ignored"); } \
    - (void)useResource:(id)r usage:(NSUInteger)u stages:(NSUInteger)st { if (n48_m3_status() == N48M3_ENABLED) { [self n48M3Use:r usage:u]; return; } (void)r; (void)u; (void)st; N48_ONCE("useResource:stages: ignored"); } \
    - (void)useResources:(const id __unsafe_unretained *)r count:(NSUInteger)n usage:(NSUInteger)u { if (n48_m3_status() == N48M3_ENABLED) { for (NSUInteger i = 0; i < n; i++) [self n48M3Use:r[i] usage:u]; return; } (void)r; (void)n; (void)u; N48_ONCE("useResources: ignored"); } \
    - (void)useResources:(const id __unsafe_unretained *)r count:(NSUInteger)n usage:(NSUInteger)u stages:(NSUInteger)st { if (n48_m3_status() == N48M3_ENABLED) { for (NSUInteger i = 0; i < n; i++) [self n48M3Use:r[i] usage:u]; return; } (void)r; (void)n; (void)u; (void)st; N48_ONCE("useResources:stages: ignored"); } \
    - (void)useHeap:(id)h { if ([h isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h]; (void)h; N48_ONCE("useHeap: ignored"); } \
    - (void)useHeap:(id)h stages:(NSUInteger)st { if ([h isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h]; (void)h; (void)st; N48_ONCE("useHeap:stages: ignored"); } \
    - (void)useHeaps:(const id __unsafe_unretained *)h count:(NSUInteger)n { for (NSUInteger i = 0; i < n; ++i) if ([h[i] isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h[i]]; (void)h; (void)n; N48_ONCE("useHeaps: ignored"); } \
    - (void)useHeaps:(const id __unsafe_unretained *)h count:(NSUInteger)n stages:(NSUInteger)st { for (NSUInteger i = 0; i < n; ++i) if ([h[i] isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h[i]]; (void)h; (void)n; (void)st; N48_ONCE("useHeaps:stages: ignored"); } \
    - (void)useResourceGroup:(id)g usage:(NSUInteger)u stages:(NSUInteger)st { (void)g; (void)u; (void)st; N48_ONCE("useResourceGroup: ignored"); }
