//
//  Navi48Texture.m — MTLTexture and the IOSurface imports.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

// COMPUTE ICB COMMANDS THAT NAME THEIR ARGUMENTS BY POSITION. An indirect compute command can bind buffers only.
// Geekbench 7's Path Tracer runs its whole frame as one compute ICB and binds the arguments of its 'miss' kernel
// (rays, pixel_indices, ray_counter, hits, throughputs, texture2d sky, result_radiance) by POSITION: kernel buffer 5 is the buffer the sky's
// linear texture lies over, kernel buffer 6 is result_radiance. By Metal's own numbering the kernel has texture(0) and result_radiance
// at buffer(5): the replay bound the sky's bytes as result_radiance and sampled an unbound texture (1x1 dummy): black sky, wrong light,
// validation failed (lol-test/gbvis: path-tracer-Metal.png vs -reference.png). With the positions mapped to the arguments the picture
// equals the reference (mean difference 0.008, lol-test/icbfix probe). Applied only when ALL of this holds: the pipeline has texture
// arguments; the command binds a buffer at the LAST argument position and nothing beyond; every texture position holds a buffer that
// a live linear texture lies over. A command bound by Metal's indices never has a buffer at the last position. Kill file
// /private/tmp/n48m-noicbpos (read once).
static const char n48icbpos_key;
BOOL n48icbpos_off(void) { static int v = -1; if (v < 0) v = access("/private/tmp/n48m-noicbpos", F_OK) == 0 ? 1 : 0; return v == 1; }

@implementation N48Buffer (Textures)
// Linear textures over this buffer (public -newTextureWithDescriptor:offset:bytesPerRow:, SPI -newLinearTexture..., -newTiledTexture...): see N48Texture initWithDevice:descriptor:buffer:
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr {
    NSError *e = nil; id t = [[N48Texture alloc] initWithDevice:_dev descriptor:d buffer:self offset:off bytesPerRow:bpr error:&e];
    if (t) { @synchronized (self) {   // The linear textures over this buffer (weak), for a compute ICB that names a texture argument by this buffer
        NSPointerArray *lt = objc_getAssociatedObject(self, &n48icbpos_key);
        if (!lt) { lt = [NSPointerArray weakObjectsPointerArray]; objc_setAssociatedObject(self, &n48icbpos_key, lt, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
        [lt addPointer:(__bridge void *)t]; } }
    if (!t) N48LOG("buffer newTextureWithDescriptor:offset:bytesPerRow: NIL: %s; pf %lu type %lu usage 0x%lx storage %lu %lux%lu", e.localizedDescription.UTF8String,
                   (unsigned long)d.pixelFormat, (unsigned long)d.textureType, (unsigned long)d.usage, (unsigned long)d.storageMode, (unsigned long)d.width, (unsigned long)d.height);
    return t;
}
- (id)newLinearTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr bytesPerImage:(NSUInteger)bpi { (void)bpi; return [self newTextureWithDescriptor:d offset:off bytesPerRow:bpr]; }
- (id)newTiledTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr { return [self newTextureWithDescriptor:d offset:off bytesPerRow:bpr]; }
@end
// The newest live linear texture over this buffer (nil = none).
N48Texture *n48icbpos_linear(id buf) {
    if (![buf isKindOfClass:[N48Buffer class]]) return nil;
    N48Texture *r = nil;
    @synchronized (buf) { NSPointerArray *lt = objc_getAssociatedObject(buf, &n48icbpos_key); for (NSUInteger q = lt.count; q-- > 0 && !r; ) { void *p_ = [lt pointerAtIndex:q]; if (p_) r = (__bridge N48Texture *)p_; } }
    return r;
}

// A TEXTURE THAT WAS NEVER WRITTEN READS AS ZEROS. Metal leaves the contents of a new texture undefined, but macOS drivers hand out
// zero-filled memory and WindowServer / AppKit / browsers draw into parts of fresh textures and then show all of them. Until now that held by
// accident: the kernel zero-fills a new buffer object in the VISIBLE VRAM pool, where WindowServer's memory used to fit. With a larger drawing
// size (RDNA4FB 0.0.16) the visible pool fills up, large textures land in the upper pool, which nobody clears, and stale VRAM showed as garbage
// tiles, empty sidebars and coloured blocks (11 Nov 11:57, also in applications, whose textures always come from the upper pool).
// Rule: the FIRST use of a texture whose image memory is our own (no IOSurface, no buffer memory), with a colour, uncompressed, single-sample
// format, clears the whole image to zero. First use = the first layout transition out of UNDEFINED (uploads, blits, sampling, multi-level
// attachments all pass through n48_tex_to) or, for a plain attachment, a render pass that loads (freshAtt in the render pass setup). Depth /
// stencil, multisample and compressed images are left alone (the first two are cleared by their pass; M59 initializes BC blocks by buffer copy
// at creation, independently of this clear switch). Kill switch: /private/tmp/n48m-nofreshclear (read once per process).
static _Atomic uint64_t n48_fresh_clears;
static BOOL n48_fresh_clear_ok(N48Texture *t) {
    static _Atomic int off = -1;
    int o = atomic_load(&off);
    if (o < 0) {
        o = access("/private/tmp/n48m-nofreshclear", F_OK) == 0 || vkCmdClearColorImage == NULL; atomic_store(&off, o);
        N48LOG("fresh-texture clear %s", o ? "OFF: /private/tmp/n48m-nofreshclear exists, or RADV does not expose vkCmdClearColorImage" : "ON: a texture that was never written reads as zeros");
    }
    if (o) return NO;
    if ([[(id)[t n48Base] heap] isKindOfClass:[N48MemoryHeap class]]) return NO; // M65: undefined alias contents, never an implicit write
    const VkFormat f = [t vkFormat];
    return [t n48OwnMemory] && ![t n48IsDS] && [[t n48Base] n48Samples] <= 1 && !(f >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && f <= VK_FORMAT_ASTC_12x12_SRGB_BLOCK);
}
// The same rule for a depth / stencil attachment (its own memory, single sample, no heap alias; same kill switch).
BOOL n48_fresh_ds_ok(N48Texture *t) {
    if (access("/private/tmp/n48m-nofreshclear", F_OK) == 0) return NO;
    if ([[(id)[t n48Base] heap] isKindOfClass:[N48MemoryHeap class]]) return NO;
    return [t n48OwnMemory] && [t n48IsDS] && [[t n48Base] n48Samples] <= 1;
}
// The first PASS of a never-written colour attachment, multisample included (n48_fresh.h). Switch: /private/tmp/n48m-nofreshmsaa.
static int n48_fresh_why(N48Texture *t, int attachment) {
    static _Atomic int moff = -1;
    int o = atomic_load(&moff);
    if (o < 0) { o = access("/private/tmp/n48m-nofreshmsaa", F_OK) == 0; atomic_store(&moff, o); }
    const VkFormat f = [t vkFormat];
    return n48fr_why(access("/private/tmp/n48m-nofreshclear", F_OK) == 0, [[(id)[t n48Base] heap] isKindOfClass:[N48MemoryHeap class]], [t n48OwnMemory], [t n48IsDS],
                     (unsigned)[[t n48Base] n48Samples], f >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && f <= VK_FORMAT_ASTC_12x12_SRGB_BLOCK, attachment, o);
}
BOOL n48_fresh_att_ok(N48Texture *t) { return n48_fresh_clear_ok(t) || n48_fresh_why(t, 1) == N48FR_OK; }
// What still starts from old memory at its first use: the first lines of each process, for the next report.
void n48_fresh_missed(N48Texture *t, int attachment, const char *how) {
    static _Atomic int n;
    if (atomic_load(&n) >= 8) return;
    const int why = n48_fresh_why(t, attachment);
    if (!n48fr_log_worthy(why) || atomic_fetch_add(&n, 1) >= 8) return;
    N48LOG("fresh-texture: NOT cleared at its first use (%s; %s): %lux%lu vk format %d, %lu sample(s), usage %#lx", how, n48fr_name(why), (unsigned long)[t width], (unsigned long)[t height],
           [t vkFormat], (unsigned long)[[t n48Base] n48Samples], (unsigned long)[[t n48Base] usage]);
}
void n48_fresh_counted(N48Texture *t, const char *how) {
    uint64_t n = atomic_fetch_add(&n48_fresh_clears, 1) + 1;
    if (n <= 3 || n == 100 || n % 5000 == 0) N48LOG("fresh-texture clear #%llu (%s): %lux%lu vk format %d, %u level(s) %u layer(s)", (unsigned long long)n, how, (unsigned long)[t width], (unsigned long)[t height], [t vkFormat], [t n48Levels], [t n48Layers]);
}
// Layout transition recorded into cmd; the texture object tracks the layout at RECORD time (command buffers execute in order).
_Static_assert(VK_IMAGE_LAYOUT_GENERAL == 1 && VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL == 5, "M58 layout policy values");
_Static_assert(VK_DESCRIPTOR_TYPE_STORAGE_IMAGE == N48M3H_VK_STORAGE_IMAGE, "M58 storage descriptor type");
VkImageLayout n48_m3_sample_layout(N48Texture *t) {
    if (n48_m3_status() != N48M3_ENABLED) return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return (VkImageLayout)n48m3h_sample_layout(1, ([[t n48Base] usage] & MTLTextureUsageShaderWrite) != 0);
}
void n48_tex_to(VkCommandBuffer cmd, N48Texture *t, VkImageLayout nl) {
    if (nl == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) nl = n48_m3_sample_layout(t);
    if ([t layout] == nl) return;
    if ([t layout] == VK_IMAGE_LAYOUT_UNDEFINED && n48_fresh_clear_ok(t)) {   // First use: the whole image is zero before anything else happens to it
        const VkImageSubresourceRange rg = { VK_IMAGE_ASPECT_COLOR_BIT, 0, [t n48Levels], 0, [t n48Layers] };
        VkImageMemoryBarrier fb = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = [t vkImage], .subresourceRange = rg };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &fb);
        const VkClearColorValue zero = { .uint32 = { 0u, 0u, 0u, 0u } };
        vkCmdClearColorImage(cmd, [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &rg);
        [t setLayout:VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL];
        n48_fresh_counted(t, "first transition");
        if (nl == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) return;
    } else if ([t layout] == VK_IMAGE_LAYOUT_UNDEFINED) n48_fresh_missed(t, 0, "first transition");   // Evidence only
    VkImageMemoryBarrier ib = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        .oldLayout = [t layout], .newLayout = nl, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = [t vkImage], .subresourceRange = { n48dp_barrier_aspect([t n48Aspects]), 0, [t n48Levels], 0, [t n48Layers] } };   // bundle 10: a depth/stencil image's barrier names its own aspects
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
    [t setLayout:nl];
}
BOOL n48_region_ok(N48Texture *t, MTLRegion r, NSUInteger level, NSUInteger slice, const char *what) {
    if (level >= [t mipmapLevelCount] || slice >= [t n48SliceCount]) { N48LOG("%s: mip level %lu / slice %lu: the texture has %lu level(s) and %u slice(s); refused", what, (unsigned long)level, (unsigned long)slice, (unsigned long)[t mipmapLevelCount], [t n48Layers]); return NO; }
    NSUInteger lw = MAX((NSUInteger)1, t.width >> level), lh = MAX((NSUInteger)1, t.height >> level), ld = MAX((NSUInteger)1, t.depth >> level);   // depth is 1 for everything but 3D
    if ([t n48IsBC]) {
        const uint64_t l[3]={lw,lh,ld}, o[3]={r.origin.x,r.origin.y,r.origin.z}, z[3]={r.size.width,r.size.height,r.size.depth};
        if (!n48bc_region(l,o,z)) { N48LOG("%s: BC region must be bounded and block-aligned except at the mip edge; refused",what); return NO; }
        return YES;
    }
    if (!r.size.width || !r.size.height || !r.size.depth || r.origin.x + r.size.width > lw || r.origin.y + r.size.height > lh || r.origin.z + r.size.depth > ld) {
        N48LOG("%s: region origin %lu,%lu,%lu size %lux%lux%lu outside the %lux%lux%lu level %lu; refused", what, (unsigned long)r.origin.x, (unsigned long)r.origin.y,
               (unsigned long)r.origin.z, (unsigned long)r.size.width, (unsigned long)r.size.height, (unsigned long)r.size.depth, (unsigned long)lw, (unsigned long)lh, (unsigned long)ld, (unsigned long)level); return NO; }
    return YES;
}

@implementation N48Texture
// ShaderWrite on a pixel format RADV cannot use as a storage image (every sRGB format) is ACCEPTED without storage
// usage instead of refused: the OpenGL-on-Metal renderer creates all its textures with ShaderRead|ShaderWrite|RenderTarget|PixelFormatView
// (0x17), and OBS's sRGB render targets came back nil (card: glClear GL_INVALID_FRAMEBUFFER_OPERATION on every frame). The texture then
// reports its usage without ShaderWrite, so binding it as a writable texture is refused where it was before.
static MTLTextureDescriptor *n48_usage_fit(MTLTextureDescriptor *d, const N48Fmt *fmt) {
    if (!d || !fmt || !(d.usage & MTLTextureUsageShaderWrite) || (n48_fmt_feats(fmt) & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) return d;
    N48_ONCE("texture: ShaderWrite asked on pixel format %lu, which has no storage-image support on RADV: created without storage usage", (unsigned long)d.pixelFormat);
    MTLTextureDescriptor *c = [d copy]; c.usage = d.usage & ~(MTLTextureUsage)MTLTextureUsageShaderWrite;
    return c;
}
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d error:(NSError **)err {
    self = [super init];
    if (!self) return nil;
    _dev = dev; _w = d.width; _h = d.height; _pf = d.pixelFormat; _usage = d.usage; _layout = VK_IMAGE_LAYOUT_UNDEFINED;
    _swz = (MTLTextureSwizzleChannels){ MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue, MTLTextureSwizzleAlpha };
    _opts = ((NSUInteger)d.storageMode << 4) | ((NSUInteger)d.cpuCacheMode) | ((NSUInteger)d.hazardTrackingMode << 8);
    _fmt = n48_fmt(_pf);
    BOOL isDS = NO;
    if (!_fmt && n48dp_is_dsformat((unsigned long)_pf)) {   // bundle 10: depth / stencil formats (own table; D24S8 is refused with its own message)
        n48dp_fmt_t df;
        if (!n48dp_fmt((unsigned long)_pf, &df)) { if (err) *err = n48_err(30, [NSString stringWithFormat:@"pixel format %lu: %s", (unsigned long)_pf, df.why]); return nil; }
        _fmt = n48_fmt_ds(_pf); isDS = _fmt != NULL; _aspects = df.aspects;
    }
    if (!_fmt && n48bc_bytes(_pf)) { if (err) *err=n48_err(159,@"BC unavailable: compression feature disabled or a BC sampled/transfer/linear-filter format feature missing"); return nil; }
    if (!_fmt) { if (err) *err = n48_err(30, [NSString stringWithFormat:@"pixel format %lu not supported", (unsigned long)_pf]); return nil; }
    if (atomic_load_explicit(&n48gl_live, memory_order_relaxed)) {
        if (n48gl92_uint(d,@"writeSwizzleEnabled")) N48_ONCE("GL texture write swizzle needs attachment shader lowering; sample swizzles only");
        NSUInteger usage = n48gl92_usage(d.usage, d.textureType, (_fmt->flags & N48F_BC) != 0, d.pixelFormat);
        if (usage != d.usage) { d = [d copy]; d.usage = usage; _usage = usage; }
    }
    if ((_fmt->flags & N48F_BC) && !n48bc_desc(d.textureType == MTLTextureTypeCubeArray ? MTLTextureType2DArray : d.textureType,d.usage,d.sampleCount,d.storageMode,0)) {
        if (err) *err=n48_err(159,@"BC requires single-sample 2D/array/cube/3D, read/view usage, Shared/Managed/Private; no storage or attachment usage"); return nil;
    }
    // m11h3: 2D, 1D and 1DArray. Mapping chosen: VkImageType 1D + VK_IMAGE_VIEW_TYPE_1D / 1D_ARRAY (not 2D with height 1), because the translated
    // AIR declares a Dim1D arrayed OpTypeImage (Sampled1D) and a descriptor view must have the matching view type; RADV supports 1D images up to 16384.
    // m11h9: mip levels (2D, 3D) and MTLTextureType3D (VkImageType 3D, view type 3D, depth slices in the extent).
    MTLTextureType tt = d.textureType;
    n48td_t ti;   // bundle 9: the descriptor check and the Vulkan mapping live in n48_texdesc.h (cube and 2DArray added; everything accepted before maps as before)
    // Cube arrays for every application, not only the OpenGL renderer (League of Legends creates RGBA32Float and BC1 cube arrays; the
    // refused ones left its uploads without a destination). imageCubeArray is enabled at device creation for every process but WindowServer.
    const BOOL glCube = tt == MTLTextureTypeCubeArray;
    if (glCube && (!n48_radv_open(err) || !n48gl92_features.imageCubeArray)) { if (err) *err=n48_err(31,@"cube arrays require the device feature imageCubeArray (not enabled in this process)"); return nil; }
    if (!(glCube ? n48gl92_cube(_w, _h, d.depth, d.arrayLength, d.sampleCount, d.mipmapLevelCount, d.usage, &ti) :
          n48td_map((unsigned long)tt, _w, _h, d.depth, d.arrayLength, d.sampleCount, d.mipmapLevelCount, (unsigned long)d.usage, &ti))) {
        if (err) { *err = n48_err(31, [NSString stringWithFormat:@"%s (type %lu %lux%lu depth %lu mips %lu array %lu samples %lu usage 0x%lx)", ti.why, (unsigned long)tt, (unsigned long)_w, (unsigned long)_h,
            (unsigned long)d.depth, (unsigned long)d.mipmapLevelCount, (unsigned long)d.arrayLength, (unsigned long)d.sampleCount, (unsigned long)d.usage]); } return nil; }
    if (_fmt->flags & N48F_BC) {
        uint64_t size;
        if (d.width>UINT32_MAX || d.height>UINT32_MAX || d.depth>UINT32_MAX || d.arrayLength>UINT32_MAX ||
            !n48bc_heap(_fmt->bpp,d.width,d.height,d.textureType==MTLTextureType3D?d.depth:1,d.mipmapLevelCount,ti.layers,&size)) {
            if (err) *err=n48_err(159,@"BC dimensions, mip chain or byte size overflow"); return nil;
        }
    }
    BOOL is1D = ti.is1D, is3D = ti.is3D;
    NSUInteger levels = ti.levels, depth = ti.depth;
    { NSUInteger md = MAX(MAX(_w, _h), is3D ? depth : (NSUInteger)1), maxLevels = 1; while (md > 1) { md >>= 1; maxLevels++; }
      if (levels > maxLevels) { if (err) *err = n48_err(42, [NSString stringWithFormat:@"%lu mip levels for a %lux%lux%lu texture (at most %lu)", (unsigned long)levels, (unsigned long)_w, (unsigned long)_h, (unsigned long)depth, (unsigned long)maxLevels]); return nil; } }
    if ((_fmt->flags & N48F_A8) && (d.usage & MTLTextureUsageRenderTarget)) {
        if (n48a8k_dev) _fmt = &n48_fmt_a8k;   // Stored as VK_FORMAT_A8_UNORM_KHR (the fragment's alpha lands in the attachment)
        else { if (err) *err = n48_err(44, @"A8Unorm render targets are not supported (an R8 attachment cannot take the fragment's alpha)"); return nil; } }
    const BOOL rt3d = is3D && (d.usage & MTLTextureUsageRenderTarget) && !isDS && n48rt3d_on();
    if (is3D && (d.usage & MTLTextureUsageRenderTarget) && !rt3d) { if (err) *err = n48_err(45, @"3D render targets are not supported"); return nil; }
    _rt3d = rt3d;
    if (!n48_radv_open(err)) return nil;
    _is1D = is1D; _arr1D = tt == MTLTextureType1DArray; _layers = ti.layersIvar; _tdk = ti.kind; _is3D = is3D; _levels = levels; _depth = depth; _samples = ti.samples > 1 ? ti.samples : 0;
    if (ti.samples > 1 && d.storageMode != MTLStorageModePrivate) { if (err) *err = n48_err(31, [NSString stringWithFormat:@"multisample textures are Private storage only (storage mode %lu)", (unsigned long)d.storageMode]); return nil; }
    if (is1D && (d.height != 1 || _w > N48R.lim.maxImageDimension1D || _layers > N48R.lim.maxImageArrayLayers)) {
        if (err) { *err = n48_err(37, [NSString stringWithFormat:@"1D texture %lux%lu array %lu outside RADV limits (width <= %u, layers <= %u, height 1)", (unsigned long)_w, (unsigned long)_h,
            (unsigned long)_layers, N48R.lim.maxImageDimension1D, N48R.lim.maxImageArrayLayers]); } return nil; }
    if (is3D && (_w > N48R.lim.maxImageDimension3D || _h > N48R.lim.maxImageDimension3D || _depth > N48R.lim.maxImageDimension3D)) {
        if (err) *err = n48_err(46, [NSString stringWithFormat:@"3D texture %lux%lux%lu outside the RADV limit %u", (unsigned long)_w, (unsigned long)_h, (unsigned long)_depth, N48R.lim.maxImageDimension3D]); return nil; }
    // RADV format features decide the usage bits (before this, every format had colour-attachment and input-attachment usage).
    d = n48_usage_fit(d, _fmt); _usage = d.usage;
    VkFormatFeatureFlags ff = n48_fmt_feats(_fmt);
    const VkFormatFeatureFlags need = isDS ? 0 : (VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT);   // bundle 10: a depth format needs what its USAGE needs (n48dp_check)
    if (isDS) {
        const char *why = NULL;
        const BOOL wsLayered = n48_is_ws() && tt != MTLTextureType2D && tt != MTLTextureType2DMultisample;   // WindowServer keeps the answer it had (layered depth textures are for applications)
        if (wsLayered) why = "depth/stencil textures are 2D or 2D multisample only in WindowServer";
        if (wsLayered || !n48dp_check((unsigned long)tt, (unsigned long)d.usage, (unsigned long)d.storageMode, (unsigned)ff, &why)) {
            if (err) *err = n48_err(48, [NSString stringWithFormat:@"%s (pixel format %lu vk %d features 0x%x type %lu storage %lu usage 0x%lx)", why, (unsigned long)_pf, _fmt->vk, ff, (unsigned long)tt, (unsigned long)d.storageMode, (unsigned long)d.usage]); return nil; }
    }
    if ((ff & need) != need) { if (err) *err = n48_err(38, [NSString stringWithFormat:@"pixel format %lu (vk %d): RADV features 0x%x lack sampled/transfer", (unsigned long)_pf, _fmt->vk, ff]); return nil; }
    BOOL canRT = isDS ? ((ff & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) : (!is1D && (!is3D || rt3d) && !(_fmt->flags & N48F_A8) && (ff & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT));   // + 3D render targets
    if ((d.usage & MTLTextureUsageRenderTarget) && !canRT) {
        if (err) *err = n48_err(39, [NSString stringWithFormat:@"pixel format %lu (vk %d) type %lu cannot be a render target on RADV (features 0x%x)", (unsigned long)_pf, _fmt->vk, (unsigned long)tt, ff]); return nil; }
    BOOL wantSt = (d.usage & MTLTextureUsageShaderWrite) != 0 && !ti.noStorage;   // A multisample texture never gets storage usage
    if (wantSt && !(ff & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) {
        if (err) *err = n48_err(40, [NSString stringWithFormat:@"pixel format %lu (vk %d) has no storage-image support on RADV (features 0x%x)", (unsigned long)_pf, _fmt->vk, ff]); return nil; }
    VkImageUsageFlags iu = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
        (canRT ? (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) : 0) |   // 11e-2: framebuffer fetch reads the attachment as an input attachment
        (wantSt ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
    if (isDS) iu = ((ff & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT) ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0) | ((ff & VK_FORMAT_FEATURE_TRANSFER_DST_BIT) ? VK_IMAGE_USAGE_TRANSFER_DST_BIT : 0) |
                   ((ff & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ? VK_IMAGE_USAGE_SAMPLED_BIT : 0) | (canRT ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : 0);   // bundle 10   // 11e: storage images only when the client asks (compute writes)
    VkImageCreateFlags icf = ((d.usage & MTLTextureUsagePixelFormatView) ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0) | ti.flags;   // bundle 9: ti.flags = CUBE_COMPATIBLE for a cube   // gap census: views may reinterpret the format only when the client asked (DCC stays on otherwise)
    if (_fmt->flags & N48F_BC) icf &= ~VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT; // BC reinterpretation explicitly refused below
    if (n48_heap_context) icf |= VK_IMAGE_CREATE_ALIAS_BIT; // M65: query and creation have identical flags
    if (rt3d) icf |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;   // Its depth planes can be 2D (array) attachment views
    NSUInteger psPage = 0;   // A placement sparse texture (MTLTextureDescriptor.placementSparsePageSize): sparse VkImage, no memory of its own
    if (@available(macOS 26.0, *)) {
        if (d.placementSparsePageSize) {
            NSString *why = !n48ps_ok() || !n48ps_img ? @"placement sparse textures need kernel 0.1.126+ and the sparse image features"
                : n48_heap_context ? @"a placement sparse texture is made by the device, not by a heap"
                : d.storageMode != MTLStorageModePrivate ? @"placement sparse textures are Private storage only"
                : n48pst_check(n48ps_page_bytes((NSInteger)d.placementSparsePageSize), (unsigned long)tt, ti.samples, isDS, (_fmt->flags & N48F_BC) != 0);
            if (why) { N48LOG("Metal 261: placement sparse texture refused: %s", why.UTF8String); if (err) *err = n48_err(262, why); return nil; }
            psPage = n48ps_page_bytes((NSInteger)d.placementSparsePageSize);
            icf |= VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT;
        }
    }
    VkImageType vit = (VkImageType)ti.imageType;
    VkImageFormatProperties ifp;
    VkResult qr = vkGetPhysicalDeviceImageFormatProperties ? vkGetPhysicalDeviceImageFormatProperties(N48R.pd, _fmt->vk, vit, VK_IMAGE_TILING_OPTIMAL, iu, icf, &ifp) : VK_SUCCESS;
    if (qr != VK_SUCCESS && canRT && !(d.usage & MTLTextureUsageRenderTarget)) {   // not asked to be a render target: drop the attachment usages rather than refuse
        iu &= ~(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        qr = vkGetPhysicalDeviceImageFormatProperties(N48R.pd, _fmt->vk, vit, VK_IMAGE_TILING_OPTIMAL, iu, icf, &ifp);
    }
    if (qr != VK_SUCCESS) { if (err) *err = n48_err(41, [NSString stringWithFormat:@"RADV refuses image type %s format %d usage 0x%x (vkGetPhysicalDeviceImageFormatProperties = %d)", is1D ? "1D" : is3D ? "3D" : "2D", _fmt->vk, iu, qr]); return nil; }
    if (n48_heap_context && (!vkGetPhysicalDeviceImageFormatProperties || _w > ifp.maxExtent.width || _h > ifp.maxExtent.height || depth > ifp.maxExtent.depth)) return nil; // M65: no truncated/out-of-limit heap image
    if ((_fmt->flags & N48F_BC) && (_w>ifp.maxExtent.width || _h>ifp.maxExtent.height || depth>ifp.maxExtent.depth)) {
        if (err) *err=n48_err(159,@"BC image extent exceeds format/type limits"); return nil;
    }
    if (ti.samples > 1) {   // bundle 10: the count must be offered for THIS format (and usage) and by the device's framebuffer limits (a depth texture is also a framebuffer depth attachment)
        unsigned fc = vkGetPhysicalDeviceImageFormatProperties ? (unsigned)ifp.sampleCounts : 0u;
        if (!n48ms_texture_ok(ti.samples, fc, isDS ? n48_ms_mask() : (unsigned)(N48R.lim.framebufferColorSampleCounts))) {
            if (err) *err = n48_err(49, [NSString stringWithFormat:@"%u samples are not supported for pixel format %lu (vk %d): the format offers 0x%x, the device's framebuffer limits 0x%x", ti.samples, (unsigned long)_pf, _fmt->vk, fc, isDS ? n48_ms_mask() : (unsigned)N48R.lim.framebufferColorSampleCounts]); return nil; }
    }
    if (vkGetPhysicalDeviceImageFormatProperties && ti.layers > ifp.maxArrayLayers) { if (err) *err = n48_err(47, [NSString stringWithFormat:@"%u array layers (%s) > RADV's %u for this format", ti.layers, ti.kind == N48TD_K_CUBE ? "cube: 6 faces" : "array", ifp.maxArrayLayers]); return nil; }
    if (vkGetPhysicalDeviceImageFormatProperties && levels > ifp.maxMipLevels) { if (err) *err = n48_err(42, [NSString stringWithFormat:@"%lu mip levels > RADV's %u for this format", (unsigned long)levels, ifp.maxMipLevels]); return nil; }
    VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = vit, .format = _fmt->vk,
        .extent = { (uint32_t)_w, (uint32_t)_h, is3D ? (uint32_t)_depth : 1 }, .mipLevels = (uint32_t)_levels, .arrayLayers = ti.layers, .samples = (VkSampleCountFlagBits)ti.samples,   // bundle 10: 1 except a 2D multisample texture
        .flags = icf, .tiling = VK_IMAGE_TILING_OPTIMAL, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .usage = iu };
    if (n48_m3_status() == N48M3_ENABLED) _m3ImageUsage = ic.usage;
    VkResult r = vkCreateImage(N48R.dev, &ic, NULL, &_img);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(32, [NSString stringWithFormat:@"vkCreateImage = %d", r]); return nil; }
    _cubeOK = (icf & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) != 0;
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(N48R.dev, _img, &mr);
    int mt = n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (psPage) {   // Memory comes from Placement heaps through MTL4CommandQueue -updateTextureMappings:
        _size = 0;
        if (!n48pst_setup(self, _img, psPage, _w, _h, is3D ? _depth : 1, _levels, ti.layers)) { if (err) *err = n48_err(263, @"placement sparse texture: no sparse memory requirements"); return nil; }
    } else if (n48_heap_context) { // M65: no per-resource memory allocation/accounting
        mt = n48_heap_memory_type((unsigned)d.storageMode); _size = mr.size;
        if (!n48_heap_capture(self, VK_NULL_HANDLE, _img, mr, NULL)) return nil;
    } else {
    if (mt < 0) { if (err) *err = n48_err(33, @"no device-local memory type"); return nil; }
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = (uint32_t)mt };
    if (N48P.on) {   // P1
        r = n48_mem_alloc((uint32_t)mt, mr, NO, NO, VK_NULL_HANDLE, _img, &_pm);
        if (r != VK_SUCCESS) { if (err) *err = n48_err(34, [NSString stringWithFormat:@"vkAllocateMemory = %d (pool)", r]); return nil; }
        _pooled = YES; _size = (NSUInteger)mr.size; _acct = mr.size; atomic_fetch_add(&n48_alloc_total, _acct);
        r = vkBindImageMemory(N48R.dev, _img, _pm.mem, _pm.off);
        if (r != VK_SUCCESS) { if (err) *err = n48_err(35, [NSString stringWithFormat:@"vkBindImageMemory = %d (pool, offset %llu)", r, (unsigned long long)_pm.off]); return nil; }
    } else {
    r = vkAllocateMemory(N48R.dev, &ma, NULL, &_mem);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(34, [NSString stringWithFormat:@"vkAllocateMemory = %d", r]); return nil; }
    _size = (NSUInteger)mr.size; _acct = mr.size; atomic_fetch_add(&n48_alloc_total, _acct);
    r = vkBindImageMemory(N48R.dev, _img, _mem, 0);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(35, [NSString stringWithFormat:@"vkBindImageMemory = %d", r]); return nil; }
    }
    } // M65: end unchanged non-heap allocation
    VkComponentMapping cm = n48_view_map(_fmt, _swz); _viewSwz = !n48_is_identity_map(&cm);
    VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = _img,
        .viewType = (VkImageViewType)ti.viewType,
        .format = _fmt->vk, .components = cm, .subresourceRange = { isDS ? n48dp_view_aspect(_aspects) : VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)_levels, 0, ti.layers } };   // bundle 10: a depth/stencil sampling view has ONE aspect
    r = vkCreateImageView(N48R.dev, &vc, NULL, &_view);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(36, [NSString stringWithFormat:@"vkCreateImageView = %d", r]); return nil; }
    if ((_fmt->flags & N48F_BC) && !psPage && ![_hpHeap isKindOfClass:[N48MemoryHeap class]]) { // M65: no creation-time writes into aliases (Metal 261: nor into a sparse texture)
        n48bc_pitch bp;
        if (!n48bc_pitches(_fmt->bpp,_w,_h,_depth,0,0,0,&bp)) { if (err) *err=n48_err(159,@"BC initialization size overflow"); return nil; }
        N48Buffer *zero=[[N48Buffer alloc] initWithDevice:dev length:bp.tight_size options:MTLResourceStorageModeShared error:err];
        if (!zero) return nil;
        memset([zero contents],0,bp.tight_size);
        // BC7 all-zero bits select a reserved mode. Mode 6, zero endpoints/indices is a valid transparent black block.
        if (_pf==MTLPixelFormatBC7_RGBAUnorm || _pf==MTLPixelFormatBC7_RGBAUnorm_sRGB)
            for (uint64_t i=0;i<bp.tight_size;i+=16) ((uint8_t *)[zero contents])[i]=0x40;
        if (!n48_oneshot(err, ^(VkCommandBuffer cmd) {
            n48_tex_to(cmd,self,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            for (uint32_t level=0;level<self->_levels;level++) for (uint32_t layer=0;layer<[self n48Layers];layer++) {
                VkBufferImageCopy bic={ .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,level,layer,1},
                    .imageExtent={(uint32_t)n48bc_level(self->_w,level),(uint32_t)n48bc_level(self->_h,level),(uint32_t)n48bc_level(self->_depth,level)} };
                vkCmdCopyBufferToImage(cmd,[zero vkBuffer],self->_img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&bic);
            }
            n48_tex_to(cmd,self,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        })) return nil;
    }
    N48LOG("N48Texture %p: %lux%lu%s pf %lu vkformat %d levels %lu (alloc %llu, memtype %d)%s", (__bridge void *)self, (unsigned long)_w, (unsigned long)_h, is3D ? [NSString stringWithFormat:@"x%lu (3D)", (unsigned long)_depth].UTF8String : "",
           (unsigned long)_pf, _fmt->vk, (unsigned long)_levels, (unsigned long long)mr.size, mt, _viewSwz ? " [sampled through a swizzled view]" : "");
    return self;
}
// A single-level, identity-swizzle view for attachments, input attachments and storage images. Level 0 of a one-level, unswizzled texture is the sampling view itself.
// Bundle 9: a cube or 2D-array texture is attached one layer at a time (a plain 2D view of layer ly); every other texture has only layer 0.
// M58: a dedicated identity storage view; never the multi-mip sampling view or a per-layer attachment view.
- (void)n48M3Published:(uint64_t)handle { _m3Published = handle; }
- (VkImageView)n48M3StorageView {
    if (n48_m3_status() != N48M3_ENABLED || !n48_m3_format_properties) return VK_NULL_HANDLE;
    @synchronized (self) {
        if (_m3StorageTried) return _m3StorageView;
        _m3StorageTried = YES; // A failed view stays unsuitable: publication must never silently keep a dummy after a later retry.
        N48Texture *base = [self n48Base];
        VkFormatProperties3 fp3 = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3 };
        VkFormatProperties2 fp2 = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, .pNext = &fp3 };
        n48_m3_format_properties(N48R.pd, _fmt->vk, &fp2);
        VkFormatFeatureFlags2 ff = [base n48IOSLinear] ? fp3.linearTilingFeatures : fp3.optimalTilingFeatures;
        if (!n48m3h_storage_texture((_usage & MTLTextureUsageShaderWrite) != 0, (base->_m3ImageUsage & VK_IMAGE_USAGE_STORAGE_BIT) != 0,
            (ff & VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT) != 0,
            N48R.m3ReadFormatless && (ff & VK_FORMAT_FEATURE_2_STORAGE_READ_WITHOUT_FORMAT_BIT),
            N48R.m3WriteFormatless && (ff & VK_FORMAT_FEATURE_2_STORAGE_WRITE_WITHOUT_FORMAT_BIT),
            [base n48Samples] == 1, ![base n48IsDS])) return VK_NULL_HANDLE;
        VkImageViewType vt = _is1D ? (_arr1D ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_1D) : _is3D ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        const VkImageViewUsageCreateInfo vu = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, .usage = VK_IMAGE_USAGE_STORAGE_BIT };
        VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .pNext = &vu, .image = [self vkImage], .viewType = vt, .format = _fmt->vk,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, _vlevel, 1, _vslice, _arr1D ? [self n48Layers] : 1 } };
        if (vkCreateImageView(N48R.dev, &vc, NULL, &_m3StorageView) != VK_SUCCESS) return VK_NULL_HANDLE;
        return _m3StorageView;
    }
}
- (VkImageView)n48AttViewLevel:(uint32_t)lv { return [self n48AttViewLevel:lv layer:0]; }
- (BOOL)n48Rt3D { return _root ? NO : _rt3d; }
// An attachment view of n consecutive layers (2D array / cube / cube array root) or depth planes (3D render target) of level lv, from layer / plane ly.
// n == 1 is a plain 2D view (only asked for a 3D render target's plane). VK_NULL_HANDLE when the texture cannot be attached that way (the caller keeps the old view).
- (VkImageView)n48AttViewLevel:(uint32_t)lv layer:(uint32_t)ly count:(uint32_t)n {
    if (!n || _samples > 1 || lv >= (_levels ? _levels : 1)) return VK_NULL_HANDLE;
    VkImage img; uint32_t bl, bs, avail; VkImageAspectFlags asp;
    if (_root) {   // a 2D-array / cube view of a root: its own slices
        if (!n48td_is_layered2d(_tdk) || n < 2) return VK_NULL_HANDLE;
        img = [_root vkImage]; bl = _vlevel; bs = _vslice; avail = n48vt_slices(_tdk, (unsigned)_layers);
        asp = _root->_aspects ? n48dp_view_aspect(_root->_aspects) : VK_IMAGE_ASPECT_COLOR_BIT;
    } else if (_rt3d) {
        img = _img; bl = 0; bs = 0; avail = (uint32_t)MAX((NSUInteger)1, _depth >> lv); asp = VK_IMAGE_ASPECT_COLOR_BIT;
    } else {
        if (!n48td_is_layered2d(_tdk) || n < 2) return VK_NULL_HANDLE;
        img = _img; bl = 0; bs = 0; avail = n48td_nlayers((unsigned)_layers); asp = n48dp_barrier_aspect(_aspects);
    }
    if ((uint64_t)ly + n > avail) return VK_NULL_HANDLE;
    @synchronized (self) {
        if (!_lvViews) _lvViews = [NSMutableDictionary dictionary];
        NSNumber *key = @((1ull << 63) | ((unsigned long long)n << 44) | ((unsigned long long)ly << 20) | lv);   // never equal to a (layer << 32 | level) key of n48AttViewLevel:layer:
        NSNumber *have = _lvViews[key]; if (have) return (VkImageView)(uintptr_t)have.unsignedLongLongValue;
        VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = n > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, .format = _fmt->vk,
            .subresourceRange = { asp, bl + lv, 1, bs + ly, n } };   // a 3D image with 2D_ARRAY_COMPATIBLE: the array layers of the view are the level's depth planes
        VkImageView v = VK_NULL_HANDLE; VkResult r = vkCreateImageView(N48R.dev, &vc, NULL, &v);
        if (r != VK_SUCCESS) { N48LOG("Metal 202: attachment view level %u layers %u+%u: vkCreateImageView = %d", lv, ly, n, r); return VK_NULL_HANDLE; }
        _lvViews[key] = @((unsigned long long)(uintptr_t)v); return v;
    }
}
- (VkImageView)n48AttViewLevel:(uint32_t)lv layer:(uint32_t)ly {
    if (_rt3d && !_root) { VkImageView v = [self n48AttViewLevel:lv layer:ly count:1]; if (v) return v; }   // One depth plane of a 3D render target
    if (_root && _root->_aspects && n48dp_view_aspect(_root->_aspects) != _root->_aspects) {
        // A view of a COMBINED depth/stencil texture (ANGLE attaches its Depth32Float_Stencil8 textures through views) is attached with
        // both aspects: one level / slice of the root image in the root's format. Its sampling view (_view) names one aspect only, which Vulkan
        // does not accept as the attachment of a depth+stencil pass. VK_NULL_HANDLE when it cannot be made (the pass is then refused).
        if (lv >= (_levels ? _levels : 1) || ly >= n48vt_slices(_tdk, (unsigned)_layers)) return VK_NULL_HANDLE;
        @synchronized (self) {
            if (!_lvViews) _lvViews = [NSMutableDictionary dictionary];
            NSNumber *key = @((1ull << 62) | ((unsigned long long)ly << 32) | lv);
            NSNumber *have = _lvViews[key]; if (have) return (VkImageView)(uintptr_t)have.unsignedLongLongValue;
            VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = [_root vkImage], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = _root->_fmt->vk,
                .subresourceRange = { _root->_aspects, _vlevel + lv, 1, _vslice + ly, 1 } };
            VkImageView one = VK_NULL_HANDLE;
            if (vkCreateImageView(N48R.dev, &vc, NULL, &one) != VK_SUCCESS) return VK_NULL_HANDLE;
            static _Atomic int told233; if (atomic_fetch_add(&told233, 1) < 4) N48LOG("Metal 233: a view of a combined depth/stencil texture (vk format %d) attached with both aspects (level %u layer %u)", _root->_fmt->vk, _vlevel + lv, _vslice + ly);
            _lvViews[key] = @((unsigned long long)(uintptr_t)one); return one;
        }
    }
    if (_root) {   // A view of several levels is attached one level at a time: a single-level view of the root image in THIS view's format
        // A 2D-array / cube view is attached one of ITS slices at a time (a 2D view of root layer _vslice + ly), like a layered root
        const BOOL lay = n48td_is_layered2d(_tdk);
        if (!lay && (_levels <= 1 || lv >= _levels)) return _view;
        if (lv >= (_levels ? _levels : 1) || ly >= n48vt_slices(_tdk, (unsigned)_layers)) return _view;
        @synchronized (self) {
            if (!_lvViews) _lvViews = [NSMutableDictionary dictionary];
            NSNumber *key = @(((unsigned long long)ly << 32) | lv);
            NSNumber *have = _lvViews[key]; if (have) return (VkImageView)(uintptr_t)have.unsignedLongLongValue;
            VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = [_root vkImage], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = _fmt->vk,
                .subresourceRange = { _root->_aspects ? n48dp_view_aspect(_root->_aspects) : VK_IMAGE_ASPECT_COLOR_BIT, _vlevel + lv, 1, _vslice + ly, 1 } };
            VkImageView one = VK_NULL_HANDLE;
            if (vkCreateImageView(N48R.dev, &vc, NULL, &one) != VK_SUCCESS) return _view;
            _lvViews[key] = @((unsigned long long)(uintptr_t)one); return one;
        }
    }
    BOOL sameAsp = !_aspects || _aspects == n48dp_view_aspect(_aspects);   // bundle 10: the sampling view is the attachment view unless a combined depth/stencil format needs both aspects
    if (lv == 0 && ly == 0 && _levels <= 1 && !_viewSwz && !n48td_is_layered2d(_tdk) && sameAsp) return _view;
    n48td_att_t av; if (!n48td_att_view(_tdk, (unsigned)_layers, ly, &av)) { N48LOG("n48AttViewLevel %u layer %u: the texture has %u layer(s); falling back to the sampling view", lv, ly, n48td_nlayers((unsigned)_layers)); return _view; }
    @synchronized (self) {
        if (!_lvViews) _lvViews = [NSMutableDictionary dictionary];
        NSNumber *key = @(((unsigned long long)ly << 32) | lv);
        NSNumber *have = _lvViews[key]; if (have) return (VkImageView)(uintptr_t)have.unsignedLongLongValue;
        VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = _img,
            .viewType = (VkImageViewType)av.viewType, .format = _fmt->vk,
            .subresourceRange = { n48dp_barrier_aspect(_aspects), lv, 1, av.baseLayer, av.layerCount } };   // bundle 10: colour, or every depth/stencil aspect of the format
        VkImageView v = VK_NULL_HANDLE; VkResult r = vkCreateImageView(N48R.dev, &vc, NULL, &v);
        if (r != VK_SUCCESS) { N48LOG("n48AttViewLevel %u layer %u: vkCreateImageView = %d; falling back to the sampling view", lv, ly, r); return _view; }
        _lvViews[key] = @((unsigned long long)(uintptr_t)v); return v;
    }
}
- (void)n48AdoptHeap:(N48Heap *)h offset:(NSUInteger)o size:(NSUInteger)sz bid:(uint64_t)bid {
    _hpHeap = h; _hpOff = o; _hpSize = sz; _hpId = bid;
    if (_acct) { atomic_fetch_sub(&n48_alloc_total, _acct); _acct = 0; }   // the heap's size is what counts
}
- (void)dealloc {
    N48_HEAP_DEALLOC
    if (_m3Published) n48_m3_heap_retire(_m3Published, 0);
    if (N48R.ok) {
        if (_gl94BufferView) _gl94DestroyView(N48R.dev, _gl94BufferView, NULL);
        if (_m3StorageView) vkDestroyImageView(N48R.dev, _m3StorageView, NULL);
        for (NSNumber *lvv in _lvViews.allValues) vkDestroyImageView(N48R.dev, (VkImageView)(uintptr_t)lvv.unsignedLongLongValue, NULL);
        if (_view) vkDestroyImageView(N48R.dev, _view, NULL);
        if (_img && !_root) vkDestroyImage(N48R.dev, _img, NULL);
        if (_shadow && !_root) { n48sh_put(_shadow); _shadow = NULL; }   // The shadow memory is freed 2 s after its last texture, fence-gated
        if (_pooled) { n48_mem_free(&_pm); atomic_fetch_sub(&n48_alloc_total, _acct); }   // P1
        else if (_mem) { vkFreeMemory(N48R.dev, _mem, NULL); atomic_fetch_sub(&n48_alloc_total, _acct); }
        if (_ibuf) vkDestroyBuffer(N48R.dev, _ibuf, NULL);
        if (_dbuf) vkDestroyBuffer(N48R.dev, _dbuf, NULL);
        if (_imem && _impShared) n48_imp_put(_imem);   // P4: the shared import goes back to the cache (kept 2 s; freed later through the fence)
        else if (_imem) { vkFreeMemory(N48R.dev, _imem, NULL); @synchronized ([Navi48Device class]) { N48R.impTotal -= _ialloc; } }
    }
    if (_led) n48_led_del(self);   // build 16 (P5 Step 0)
    if (_ios) CFRelease(_ios);   // build 16 (F3): no use count is held for the texture's life any more; a command buffer holds it while in flight
}
N48_DNR(N48Texture)
// ---- 11h.6: IOSurface-backed texture ----
// Accepts a 2D, page-aligned (P2: any plane of a 2/3-plane surface, via n48_plane.h), page-multiple 32 bpp surface (BGRA8Unorm / RGBA8Unorm descriptors); anything else returns nil + log.
// The surface is retained for the texture's lifetime (build 16, F3: NOT use-counted for its life; a command buffer use-counts it while in flight, n48_ledger.h); its pages are imported once (whole allocation).
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d iosurface:(IOSurfaceRef)s plane:(NSUInteger)plane error:(NSError **)err {
    self = [super init];
    if (!self) return nil;
    #define IOSFAIL(code, ...) do { NSString *m_ = [NSString stringWithFormat:__VA_ARGS__]; N48LOG("newTexture(iosurface): refused: %s", m_.UTF8String); if (err) *err = n48_err(code, m_); return nil; } while (0)
    if (!s) IOSFAIL(70, @"NULL IOSurface");
    if (n48bc_bytes(d.pixelFormat)) IOSFAIL(159,@"BC IOSurface textures are unsupported (block layout cannot alias surface pixels)");
    _dev = dev; _w = d.width; _h = d.height; _pf = d.pixelFormat; _usage = d.usage; _layout = VK_IMAGE_LAYOUT_UNDEFINED; _iosPlane = plane;
    _swz = (MTLTextureSwizzleChannels){ MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue, MTLTextureSwizzleAlpha };
    _opts = ((NSUInteger)d.storageMode << 4) | ((NSUInteger)d.cpuCacheMode) | ((NSUInteger)d.hazardTrackingMode << 8);
    _fmt = n48_fmt(_pf);
    // m11h9: any pixel format of the table whose bytes per pixel equal the surface's bytes per element (BGR10A2Unorm 'l10r' and RGBA16Float 'RGhA' are what the compositor's
    // display surfaces use); an A8 / render-target mismatch is refused below by the same rules as an ordinary texture.
    if (!_fmt) IOSFAIL(71, @"pixel format %lu is not in the format table", (unsigned long)_pf);
    if ((_fmt->flags & N48F_A8) && (d.usage & MTLTextureUsageRenderTarget)) IOSFAIL(71, @"A8Unorm render targets are not supported");
    if (d.textureType != MTLTextureType2D || d.depth != 1 || d.arrayLength != 1 || d.mipmapLevelCount != 1 || d.sampleCount != 1) IOSFAIL(72, @"only single 2D textures (no mips/array/MSAA)");
    size_t pc = IOSurfaceGetPlaneCount(s);
    // P2: a plane p < planeCount of a 2- or 3-plane surface is accepted (CoreAnimation makes one texture per plane of a bi-planar YUV surface). The kill file
    // /private/tmp/n48m-noplanes (latched once per process) restores the old refusal of every multi-plane surface.
    static int noplanes = -1; if (noplanes < 0) { noplanes = access(N48_NOPLANES_FILE, F_OK) == 0; if (noplanes) N48LOG("P2 planes: multi-plane IOSurfaces REFUSED (kill file " N48_NOPLANES_FILE " exists; latched for the life of this process)"); }
    if (pc > 1 && noplanes) IOSFAIL(73, @"IOSurface has %zu planes; single-plane surfaces only", pc);
    size_t pidx = pc > 1 ? plane : 0;   // pc <= 1: any plane != 0 is refused by n48pl_geom below, exactly as before
    size_t sw = pc ? IOSurfaceGetWidthOfPlane(s, pidx) : IOSurfaceGetWidth(s), sh = pc ? IOSurfaceGetHeightOfPlane(s, pidx) : IOSurfaceGetHeight(s);
    size_t bpe = pc ? IOSurfaceGetBytesPerElementOfPlane(s, pidx) : IOSurfaceGetBytesPerElement(s);
    size_t bpr = pc ? IOSurfaceGetBytesPerRowOfPlane(s, pidx) : IOSurfaceGetBytesPerRow(s);
    n48pl_in pin = { .pc = pc, .plane = plane, .pw = sw, .ph = sh, .pbpe = bpe, .pbpr = bpr, .poff = 0, .alloc = 0, .dw = _w, .dh = _h, .dbpp = _fmt->bpp };
    n48pl_out pout;
    if (!n48pl_geom(&pin, &pout)) IOSFAIL(pout.code, @"%s", pout.why);
    if (!n48_radv_open(err)) return nil;
    d = n48_usage_fit(d, _fmt); _usage = d.usage;
    // The OpenGL renderer looks at its sRGB drawable surface through a UNORM view (and back): in a GL process an
    // IOSurface texture created with PixelFormatView usage gets a format-mutable image (card: OBS, "view ... must keep its Vulkan format").
    // The same for every application when the format has an sRGB twin (RGBA8 / BGRA8, with or without sRGB). Metal lets
    // a view differ from its texture in sRGB-ness without PixelFormatView usage, and Feral's Rise of the Tomb Raider draws into its
    // BGRA8Unorm_sRGB drawable through a BGRA8Unorm view: the view was refused (1711 times: "must keep its Vulkan format (50 -> 44)"), every
    // pass then had no attachment and the picture stayed black. Not in WindowServer (its surface images stay as they were).
    const BOOL iosTwin = !n48_is_ws() && (d.pixelFormat == MTLPixelFormatRGBA8Unorm || d.pixelFormat == MTLPixelFormatRGBA8Unorm_sRGB || d.pixelFormat == MTLPixelFormatBGRA8Unorm || d.pixelFormat == MTLPixelFormatBGRA8Unorm_sRGB);
    const VkImageCreateFlags iosMut = ((atomic_load_explicit(&n48gl_live, memory_order_relaxed) && (d.usage & MTLTextureUsagePixelFormatView)) || iosTwin) ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0;
    if (iosMut) objc_setAssociatedObject(self, &n48ios_mutable_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    {   // the colour-attachment / sampled features of this format (RADV decides; before m11h9 every surface was 32 bpp BGRA8/RGBA8 and this was implied)
        VkFormatFeatureFlags ff = n48_fmt_feats(_fmt), nd = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
            ((d.usage & MTLTextureUsageRenderTarget) ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT : 0) | ((d.usage & MTLTextureUsageShaderWrite) ? VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT : 0);
        if ((ff & nd) != nd) IOSFAIL(92, @"pixel format %lu (vk %d): RADV features 0x%x lack 0x%x", (unsigned long)_pf, _fmt->vk, ff, nd & ~ff);
    }
    if (!N48R.hostExt || !n48_vkGetMHPP) IOSFAIL(78, @"VK_EXT_external_memory_host is not available on this RADV");
    IOSurfaceLock(s, kIOSurfaceLockReadOnly | kIOSurfaceLockAvoidSync, NULL);   // READ-ONLY (a read-write unlock bumps the surface's seed: every new wrapper made every shadow look stale)
    void *base = IOSurfaceGetBaseAddress(s);   // P2: the whole allocation is imported from the surface base; the plane is used at its offset
    void *pbase = pc ? IOSurfaceGetBaseAddressOfPlane(s, pidx) : base;
    IOSurfaceUnlock(s, kIOSurfaceLockReadOnly | kIOSurfaceLockAvoidSync, NULL);
    size_t alloc = IOSurfaceGetAllocSize(s);
    uint32_t spf = IOSurfaceGetPixelFormat(s);
    N48LOGR("newTexture(iosurface): id %u %zux%zu bpr %zu allocSize %zu base %p pixelFormat 0x%08x planes %zu", IOSurfaceGetID(s), sw, sh, bpr, alloc, base, spf, pc);
    // F1 (build 16): when the import of the surface is refused (out of the kernel's import budget, an unimportable range) this init does NOT return nil (SkyLight aborts on a nil texture: AbortWithTextureInfo). It jumps to
    // the "baseless" branch below (same GPU-only image, same classification) with f1 set: the content captured through this wrapper is blank, the process stays up. The import cache is flushed and the import retried
    // first (n48_imp_get). The branch itself is not edited for this except that a size difference between descriptor and plane no longer refuses and no "protected" note is logged.
    BOOL f1 = NO;
    #define N48F1_FALL(...) do { f1 = YES; atomic_fetch_add(&N48LED.f1Fallbacks, 1); static _Atomic int f1log_; if (atomic_fetch_add(&f1log_, 1) < 16) { NSString *w_ = [NSString stringWithFormat:__VA_ARGS__]; N48LOG("F1: the import of IOSurface %u was refused (%s): GPU-only texture instead of nil (the content captured through this wrapper is blank; the process stays up)", IOSurfaceGetID(s), w_.UTF8String); } goto nobase_path; } while (0)
    // Metal 55 BEGIN dispvram: a DISPLAY surface is kept in video memory. Until Metal 54 WindowServer's display surface (81 MB per frame on the
    // 4K in the scaled HiDPI mode) was a linear image over the IOSurface's SYSTEM-memory pages: every draw into it and every scaled copy
    // out of it crossed the bus (13 Nov: 21..28 frames per second reached the 4K while a window was dragged, 28 ms from submit to done per
    // command buffer, unchanged when the GPU clock went from 500 to 3350 MHz). The GPU-only route below (P4 / P6, written for protected
    // surfaces) keeps the surface in a device-local image; its copies into the scanout slot already come from that image. The surface's
    // pages are then never written: whoever reads them through the IOSurface sees nothing (to be watched: screenshots, screen sharing).
    // WindowServer only; /private/var/tmp/n48m-dispvram-off (looked at once, when the process creates its first IOSurface texture) turns it off.
    if (pbase && base && pc <= 1 && _fmt->bpp == 4 && _w == sw && _h == sh && n48_dispvram_on() &&
        n48s_classify(sw, sh, spf, d.usage, bpr, alloc, IOSurfaceGetID(s), base)) {
        const uint64_t n_ = atomic_fetch_add(&n48_dispvram_n, 1) + 1;
        if (n_ <= 16) N48LOG("scanout: display surface %u (%zux%zu, %zu KiB) is kept in VIDEO MEMORY: a device-local image instead of its system-memory pages (surface %llu)", IOSurfaceGetID(s), sw, sh, alloc >> 10, (unsigned long long)n_);
        f1 = YES;   // the branch's "import refused" form: no protected-surface note, no size refusal (the sizes are equal here)
        goto nobase_path;
    }
    // Metal 55 END dispvram
    if (!pbase || !base) {   // P4: a protected IOSurface has no CPU mapping (CoreDisplay's DisplaySurface::GetMTLTexture cannot survive a nil texture). Not refused: a device-local optimal image of the descriptor's
        // size/format that is NOT backed by the surface's memory (the surface's contents are not shared). No import, no _ibuf, no _ibase: n48IsIOS is NO, so no upload/write-back copy and no CPU path touches a NULL base.
        // P6: classified like any other IOSurface texture (below, before return): with only the VkImage as D-copy source (vkCmdCopyImageToBuffer).
      nobase_path:
        if (!f1) n48_baseless_note(IOSurfaceGetID(s));
        if (!f1 && (_w != sw || _h != sh)) IOSFAIL(79, @"IOSurface has no CPU mapping and the descriptor %lux%lu differs from the plane %zux%zu", (unsigned long)_w, (unsigned long)_h, sw, sh);
        VkFormatFeatureFlags nbf = n48_fmt_feats(_fmt);
        BOOL nbAtt = !(_fmt->flags & N48F_A8) && (nbf & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT);
        VkImageUsageFlags nbu = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | (nbAtt ? (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) : 0) |
                                ((d.usage & MTLTextureUsageShaderWrite) ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
        VkImageCreateInfo nic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .flags = iosMut, .imageType = VK_IMAGE_TYPE_2D, .format = _fmt->vk, .extent = { (uint32_t)_w, (uint32_t)_h, 1 },
            .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = nbu, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
        if (n48_m3_status() == N48M3_ENABLED) _m3ImageUsage = nic.usage;
        VkResult nr = vkCreateImage(N48R.dev, &nic, NULL, &_img);
        if (nr != VK_SUCCESS) { _img = VK_NULL_HANDLE; IOSFAIL(85, @"vkCreateImage(optimal, no CPU mapping) = %d", nr); }
        VkMemoryRequirements nmr; vkGetImageMemoryRequirements(N48R.dev, _img, &nmr);
        int nmt = n48_find_mem(nmr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (nmt < 0) IOSFAIL(86, @"no device-local memory type");
        if (N48P.on) {
            nr = n48_mem_alloc((uint32_t)nmt, nmr, NO, NO, VK_NULL_HANDLE, _img, &_pm);
            if (nr != VK_SUCCESS) IOSFAIL(87, @"vkAllocateMemory(image) = %d (pool)", nr);
            _pooled = YES; _acct = nmr.size; atomic_fetch_add(&n48_alloc_total, _acct);
            nr = vkBindImageMemory(N48R.dev, _img, _pm.mem, _pm.off);
            if (nr != VK_SUCCESS) IOSFAIL(88, @"vkBindImageMemory = %d (pool, offset %llu)", nr, (unsigned long long)_pm.off);
        } else {
            VkMemoryAllocateInfo nma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = nmr.size, .memoryTypeIndex = (uint32_t)nmt };
            nr = vkAllocateMemory(N48R.dev, &nma, NULL, &_mem);
            if (nr != VK_SUCCESS) { _mem = VK_NULL_HANDLE; IOSFAIL(87, @"vkAllocateMemory(image) = %d", nr); }
            _acct = nmr.size; atomic_fetch_add(&n48_alloc_total, _acct);
            nr = vkBindImageMemory(N48R.dev, _img, _mem, 0);
            if (nr != VK_SUCCESS) IOSFAIL(88, @"vkBindImageMemory = %d", nr);
        }
        _levels = 1; _depth = 1; _size = nmr.size;
        VkComponentMapping nbm = n48_view_map(_fmt, _swz); _viewSwz = !n48_is_identity_map(&nbm);
        VkImageViewCreateInfo nvc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = _img, .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = _fmt->vk, .components = nbm, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        nr = vkCreateImageView(N48R.dev, &nvc, NULL, &_view);
        if (nr != VK_SUCCESS) IOSFAIL(91, @"vkCreateImageView = %d", nr);
        _iosNoBase = YES; _ios = (IOSurfaceRef)CFRetain(s); n48_led_add(self, s, 0, spf, (uint32_t)pc, YES); _led = YES;   // retained (F3: not use-counted for its life) and entered in the ledger; set last so a failed init above never releases
        N48LOGR("newTexture(iosurface) %p: plane %lu %zux%zu bpr %zu pf %lu -> GPU-ONLY (no CPU mapping): optimal VkImage, not backed by the surface's memory", (__bridge void *)self, (unsigned long)plane, sw, sh, bpr, (unsigned long)_pf);
        // P6: same rule as the mapped surfaces (n48s_classify: geometry/pitch vs the plane + the DisplaySurface::GetMTLTexture backtrace). Inputs: width/height/pixel format/bytesPerRow/allocSize from the IOSurface
        // object (none needs a CPU mapping); alloc 0 -> bpr*height (n48df_nobase_alloc); the cache key's base is 0, which no mapped surface has (a mapped one passed the !base test above).
        // The image is the copy source, so the format must be 4 bytes per texel (the slot's pitch is in 4-byte texels) and the image must be the plane's size.
        if (pc <= 1 && _fmt->bpp == 4 && n48s_classify(sw, sh, spf, d.usage, bpr, (size_t)n48df_nobase_alloc(alloc, bpr, sh), IOSurfaceGetID(s), NULL)) {
            _disp = YES;
            static _Atomic int nblog; if (atomic_fetch_add(&nblog, 1) < 8) N48LOG("scanout: display surface %u has no CPU mapping (protected): its copies into the scanout slot come from the VkImage (vkCmdCopyImageToBuffer, TRANSFER_SRC)", IOSurfaceGetID(s));
        }
        return self;
    }
    uint64_t importSize = 0;
    if (!n48hm_import_range((uintptr_t)base, alloc, N48R.hostAlign, 1, &importSize)) N48F1_FALL(@"base %p / allocSize %zu: invalid range/alignment %llu", base, alloc, (unsigned long long)N48R.hostAlign);
    pin.alloc = alloc; pin.poff = ((uintptr_t)pbase >= (uintptr_t)base) ? (uint64_t)((uintptr_t)pbase - (uintptr_t)base) : UINT64_MAX;
    if (!n48pl_bound(&pin, &pout)) IOSFAIL(pout.code, @"%s", pout.why);
    const NSUInteger poff = (NSUInteger)pout.off;
    if (pc > 1) N48LOGR("newTexture(iosurface): plane %lu of %zu: offset %lu size %zux%zu bpe %zu bpr %zu (bufferRowLength %zu texels)", (unsigned long)plane, pc, (unsigned long)poff, sw, sh, bpe, bpr, pout.rowlen);
    // m11h6: IOSurface allocations are page-granular in the VM map, but IOSurfaceGetAllocSize reports the exact byte size (e.g. 5760, 303360, 1840000).
    // Import the whole pages that hold the surface: round up to the host-pointer alignment. The extra tail bytes are the surface's own page, never another object's.
    const size_t ialloc = (size_t)importSize;
    if (ialloc != alloc) N48LOGR("newTexture(iosurface): allocSize %zu rounded up to %zu for the page-granular import", alloc, ialloc);
    if (ialloc > N48_IMPORT_MAX_BO) N48F1_FALL(@"allocSize %zu > %llu MiB (the N48N per-BO import limit)", ialloc, (unsigned long long)(N48_IMPORT_MAX_BO >> 20));
    // Import (whole allocation). The kernel refuses BAR pages, unaligned ranges and > 256 MiB per client; that arrives as a vkAllocateMemory error.
    VkMemoryHostPointerPropertiesEXT hp = { .sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT };
    uint64_t timp_ = n48_now();
    VkResult r = n48_vkGetMHPP(N48R.dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, base, &hp);
    if (r != VK_SUCCESS || !hp.memoryTypeBits) N48F1_FALL(@"vkGetMemoryHostPointerPropertiesEXT = %d bits 0x%x", r, hp.memoryTypeBits);
    int hmt = n48_find_mem(hp.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (hmt < 0) N48F1_FALL(@"no host-visible coherent import memory type (bits 0x%x)", hp.memoryTypeBits);
    VkImportMemoryHostPointerInfoEXT imp = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = base };
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp, .allocationSize = ialloc, .memoryTypeIndex = (uint32_t)hmt };
    BOOL impHit = NO;
    if (N48IC.on) { r = n48_imp_get(s, base, ialloc, &ma, &_imem, &impHit); _impShared = YES; }   // P4: shared import (a reused one is a hit)
    else r = n48_import_alloc(&ma, &_imem);
    n48t_add(&T1.imp, n48_now() - timp_);
    if (n48f1_action((int)r) == N48F1_FALLBACK) { _imem = VK_NULL_HANDLE; _impShared = NO; N48F1_FALL(@"vkAllocateMemory(import %zu B at %p) = %d, running import total %llu B", ialloc, base, r, (unsigned long long)N48R.impTotal); }
    if (impHit) { static _Atomic int nlog; if (atomic_fetch_add(&nlog, 1) < 8) N48LOG("newTexture(iosurface): id %u import REUSED from the cache (%zu B)", IOSurfaceGetID(s), ialloc); }
    else @synchronized ([Navi48Device class]) { N48R.impTotal += ialloc; N48LOGR("newTexture(iosurface): imported %zu B (host memory type %d, bits 0x%x); running import total %llu B", ialloc, hmt, hp.memoryTypeBits, (unsigned long long)N48R.impTotal); }
    _ialloc = ialloc; _ibase = (uint8_t *)base + poff; _ioff = poff; _ibpr = bpr; _ios = (IOSurfaceRef)CFRetain(s); n48_led_add(self, s, ialloc, spf, (uint32_t)pc, NO); _led = YES; _size = ialloc;   // F3: retained, not use-counted for its life; entered in the ledger
    VkFormatFeatureFlags offs = n48_fmt_feats(_fmt);
    BOOL attOK = !(_fmt->flags & N48F_A8) && (offs & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT);
    VkImageUsageFlags use = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | (attOK ? (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) : 0) |
                            ((d.usage & MTLTextureUsageShaderWrite) ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
    if (n48_m3_status() == N48M3_ENABLED) _m3ImageUsage = use;
    const char *force = getenv("N48M_IOS_PATH");   // test hook: "b" forces the copy path
    BOOL tryA = !(force && force[0] == 'b');
    if (tryA) {   // path (a) needs the LINEAR-tiling features for every usage asked for (RADV does not check at vkCreateImage); otherwise the copy path (b)
        VkFormatProperties lfp = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd, _fmt->vk, &lfp);
        VkFormatFeatureFlags lneed = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
            (attOK ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT : 0) | ((d.usage & MTLTextureUsageShaderWrite) ? VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT : 0);
        if ((lfp.linearTilingFeatures & lneed) != lneed) { N48LOGR("newTexture(iosurface): path (a) unavailable: LINEAR features 0x%x lack 0x%x for vk format %d", lfp.linearTilingFeatures, lneed & ~lfp.linearTilingFeatures, _fmt->vk); tryA = NO; }
        else N48LOGR("newTexture(iosurface): LINEAR features 0x%x cover 0x%x for vk format %d", lfp.linearTilingFeatures, lneed, _fmt->vk);
    }
    if (tryA) {
        VkExternalMemoryImageCreateInfo emi = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
        VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &emi, .flags = iosMut, .imageType = VK_IMAGE_TYPE_2D, .format = _fmt->vk, .extent = { (uint32_t)_w, (uint32_t)_h, 1 },
            .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_LINEAR, .usage = use, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
        VkImage li = VK_NULL_HANDLE; r = vkCreateImage(N48R.dev, &ic, NULL, &li);
        if (r != VK_SUCCESS) N48LOGR("newTexture(iosurface): path (a) unavailable: linear vkCreateImage = %d", r);
        else {
            VkImageSubresource sr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 }; VkSubresourceLayout sl; vkGetImageSubresourceLayout(N48R.dev, li, &sr, &sl);
            VkMemoryRequirements mr; vkGetImageMemoryRequirements(N48R.dev, li, &mr);
            BOOL pitchOK = sl.rowPitch == bpr && sl.offset == 0;
            N48LOGR("newTexture(iosurface): linear layout for %lux%lu (descriptor; surface %zux%zu): rowPitch %llu offset %llu size %llu vs IOSurface bytesPerRow %zu -> %s; image req size %llu align %llu typeBits 0x%x (host bits 0x%x)",
                   (unsigned long)_w, (unsigned long)_h, sw, sh, (unsigned long long)sl.rowPitch, (unsigned long long)sl.offset, (unsigned long long)sl.size, bpr, pitchOK ? "MATCH" : "MISMATCH",
                   (unsigned long long)mr.size, (unsigned long long)mr.alignment, mr.memoryTypeBits, hp.memoryTypeBits);
            BOOL fits = pitchOK && n48pl_bind_ok(poff, mr.size, mr.alignment, ialloc) && (mr.alignment == 0 || ((uintptr_t)base % mr.alignment) == 0) && (mr.memoryTypeBits & (1u << hmt));
            if (pitchOK && !fits && poff) N48LOGR("newTexture(iosurface): plane offset %lu: LINEAR bind at that offset not possible (image align %llu size %llu, import %zu) -> copy path (b)", (unsigned long)poff, (unsigned long long)mr.alignment, (unsigned long long)mr.size, ialloc);
            if (pitchOK && !fits) N48LOGR("newTexture(iosurface): path (a) unavailable: image requirements do not fit the import (size/alignment/memory type)");
            BOOL shadowed = NO;   // An eligible surface's linear image goes into its shared VRAM shadow; _ibuf (over the pages) carries the copies
            // The shadow binds at offset 0 of its OWN memory, so the host-pointer alignment / memory type of `fits` do not apply (the base address differs per process:
            // one process could get the shadow and another not, and then every write of the second bumped the seed and made the first re-upload).
            const BOOL shFits = pitchOK && mr.size <= (VkDeviceSize)ialloc;
            _shWhy = !((uint64_t)ialloc >= n48sh_minb()) ? 7 : !n48sh_bpp_ok(_fmt->bpp) ? 6 : (poff != 0 || pc > 1) ? 5 : (_w != sw || _h != sh) ? 4 : !shFits ? 1 : 0;
            int disp272 = 0;   // A display surface of WindowServer gets its shadow too (from 4 MiB)
            if (_shWhy == 7 && (uint64_t)ialloc >= N48D272_MIN_BYTES && _fmt->bpp == 4 && poff == 0 && pc <= 1 && _w == sw && _h == sh && shFits && n48d272_on() &&
                n48s_classify(sw, sh, spf, d.usage, bpr, alloc, IOSurfaceGetID(s), base)) { _shWhy = 0; disp272 = 1; }
            else if (!_shWhy && n48s_classify(sw, sh, spf, d.usage, bpr, alloc, IOSurfaceGetID(s), base)) { if (n48d272_on()) disp272 = 1; else _shWhy = 2; }
            if (!_shWhy) {
                n48sh_e *se = n48sh_get(s, (uint32_t)sw, (uint32_t)sh, (uint32_t)bpr, spf, (uint64_t)ialloc, mr.memoryTypeBits, mr.size, disp272);
                if (se) {
                    VkResult hb = n48_create_host_buffer(alloc, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, &_ibuf);
                    if (hb == VK_SUCCESS) hb = n48_bind_host_buffer(_ibuf, _imem, ialloc, (uint32_t)hmt);
                    if (hb == VK_SUCCESS) hb = vkBindImageMemory(N48R.dev, li, se->mem, 0);
                    if (hb == VK_SUCCESS) { _shadow = se; shadowed = YES; }
                    else {
                        _shWhy = 9;
                        N48LOG("Metal 132 shadows: IOSurface %u: binding to the shadow failed (%d): the surface's pages as before", IOSurfaceGetID(s), hb);
                        if (_ibuf) { vkDestroyBuffer(N48R.dev, _ibuf, NULL); _ibuf = VK_NULL_HANDLE; }
                        n48sh_put(se);
                    }
                } else _shWhy = 3;
            }
            if (fits && !shadowed && n48b199_prefer_b(d.usage, (uint64_t)ialloc)) {
                fits = NO; static _Atomic int l199; if (atomic_fetch_add(&l199, 1) < 8) N48LOG("Metal 199: IOSurface %u plane %lu %lux%lu pf %lu (written, %zu KiB): path (b) in VRAM instead of the system-memory pages", IOSurfaceGetID(s), (unsigned long)plane, (unsigned long)_w, (unsigned long)_h, (unsigned long)_pf, (size_t)(ialloc >> 10));
            }
            if (fits && !shadowed) { r = vkBindImageMemory(N48R.dev, li, _imem, poff); if (r != VK_SUCCESS) { N48LOGR("newTexture(iosurface): path (a) unavailable: vkBindImageMemory = %d", r); fits = NO; } }
            if (fits || shadowed) { _img = li; _iosLinear = YES; } else vkDestroyImage(N48R.dev, li, NULL);
        }
    }
    if (!_iosLinear && !_shWhy) _shWhy = 8;   // Path (b) (no usable LINEAR image for this descriptor)
    if (!_iosLinear) {   // path (b): optimal device-local image + a VkBuffer over the import
        VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .flags = iosMut, .imageType = VK_IMAGE_TYPE_2D, .format = _fmt->vk, .extent = { (uint32_t)_w, (uint32_t)_h, 1 },
            .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = use, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
        r = vkCreateImage(N48R.dev, &ic, NULL, &_img);
        if (r != VK_SUCCESS) { _img = VK_NULL_HANDLE; IOSFAIL(85, @"vkCreateImage(optimal) = %d", r); }
        VkMemoryRequirements mr; vkGetImageMemoryRequirements(N48R.dev, _img, &mr);
        int mt = n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (mt < 0) IOSFAIL(86, @"no device-local memory type");
        VkMemoryAllocateInfo m2 = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = (uint32_t)mt };
        if (N48P.on) {   // P1 (the optimal device-local image of path (b); the import stays as it was)
            r = n48_mem_alloc((uint32_t)mt, mr, NO, NO, VK_NULL_HANDLE, _img, &_pm);
            if (r != VK_SUCCESS) IOSFAIL(87, @"vkAllocateMemory(image) = %d (pool)", r);
            _pooled = YES; _acct = mr.size; atomic_fetch_add(&n48_alloc_total, _acct);
            r = vkBindImageMemory(N48R.dev, _img, _pm.mem, _pm.off);
            if (r != VK_SUCCESS) IOSFAIL(88, @"vkBindImageMemory = %d (pool, offset %llu)", r, (unsigned long long)_pm.off);
        } else {
        r = vkAllocateMemory(N48R.dev, &m2, NULL, &_mem);
        if (r != VK_SUCCESS) { _mem = VK_NULL_HANDLE; IOSFAIL(87, @"vkAllocateMemory(image) = %d", r); }
        _acct = mr.size; atomic_fetch_add(&n48_alloc_total, _acct);
        r = vkBindImageMemory(N48R.dev, _img, _mem, 0);
        if (r != VK_SUCCESS) IOSFAIL(88, @"vkBindImageMemory = %d", r);
        }
        r = n48_create_host_buffer(alloc, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, &_ibuf);
        if (r != VK_SUCCESS) { _ibuf = VK_NULL_HANDLE; IOSFAIL(89, @"vkCreateBuffer(import) = %d", r); }
        r = n48_bind_host_buffer(_ibuf, _imem, ialloc, (uint32_t)hmt);
        if (r != VK_SUCCESS) IOSFAIL(90, @"vkBindBufferMemory(import) = %d", r);
    }
    _levels = 1; _depth = 1;
    VkComponentMapping icm = n48_view_map(_fmt, _swz); _viewSwz = !n48_is_identity_map(&icm);
    VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = _img, .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = _fmt->vk, .components = icm, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    r = vkCreateImageView(N48R.dev, &vc, NULL, &_view);
    if (r != VK_SUCCESS) IOSFAIL(91, @"vkCreateImageView = %d", r);
    N48LOGR("newTexture(iosurface) %p: plane %lu offset %lu %zux%zu bpr %zu pf %lu -> PATH (%s): %s", (__bridge void *)self, (unsigned long)plane, (unsigned long)poff, sw, sh, bpr, (unsigned long)_pf, _shadow ? "a, VRAM shadow" : _iosLinear ? "a" : "b",
           _shadow ? "LINEAR VkImage in the surface's shared VRAM shadow (Metal 132), copies to / from the imported pages" : _iosLinear ? "LINEAR VkImage bound directly to the imported IOSurface pages" : "optimal VkImage + copies to/from a VkBuffer over the imported pages (bufferRowLength = bytesPerRow/4)");
    // S5.2a: is this one of CoreDisplay's display surfaces (D-copy source)? A buffer over the import is the copy's source (path (b) already has _ibuf).
    if (pc <= 1 && _w == sw && _h == sh && n48s_classify(sw, sh, spf, d.usage, bpr, alloc, IOSurfaceGetID(s), base)) {   // build 7: only an exact-size texture can be a display surface
        if (_ibuf) _disp = YES;
        else {
            VkResult dr = n48_create_host_buffer(alloc, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &_dbuf);
            if (dr == VK_SUCCESS) { dr = n48_bind_host_buffer(_dbuf, _imem, ialloc, (uint32_t)hmt); if (dr == VK_SUCCESS) _disp = YES; }
            if (dr != VK_SUCCESS) { N48LOG("scanout: display surface %u: copy-source buffer = %d; this surface will not be flipped", IOSurfaceGetID(s), dr); if (_dbuf) { vkDestroyBuffer(N48R.dev, _dbuf, NULL); _dbuf = VK_NULL_HANDLE; } }
        }
    }
    #undef IOSFAIL
    return self;
}
// A texture over a buffer (Metal's linear texture; QuartzCore's client-memory backing stores). Single-level 2D, formats of the table, Shared/Managed buffer.
// Path (b) of the IOSurface design: an optimal device-local image plus copies between it and the buffer around each command buffer (upload at the first use,
// write-back at the end), so the buffer memory (the client's memory for a no-copy buffer) is always the CPU-visible truth.
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d buffer:(N48Buffer *)b offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr error:(NSError **)err {
    self = [super init]; if (!self) return nil;
    #define BFAIL(code, ...) do { if (err) *err = n48_err(code, [NSString stringWithFormat:__VA_ARGS__]); return nil; } while (0)
    if (n48bc_bytes(d.pixelFormat)) BFAIL(159,@"BC buffer-backed textures are unsupported (no linear block image alias)");
    _dev = dev; _w = d.width; _h = d.height; _pf = d.pixelFormat; _usage = d.usage; _layout = VK_IMAGE_LAYOUT_UNDEFINED;
    _swz = (MTLTextureSwizzleChannels){ MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue, MTLTextureSwizzleAlpha };
    _opts = ((NSUInteger)d.storageMode << 4) | ((NSUInteger)d.cpuCacheMode) | ((NSUInteger)d.hazardTrackingMode << 8);
    _fmt = n48_fmt(_pf);
    if (!_fmt) BFAIL(120, @"pixel format %lu not supported", (unsigned long)_pf);
    #include "n48_gl94_buffer.inc"
    if (d.textureType != MTLTextureType2D || d.depth != 1 || d.arrayLength != 1 || d.mipmapLevelCount != 1 || d.sampleCount != 1) BFAIL(121, @"only single 2D textures (no mips/array/MSAA)");
    if ((_fmt->flags & N48F_A8) && (d.usage & MTLTextureUsageRenderTarget)) BFAIL(121, @"A8Unorm render targets are not supported");
    if (![b isKindOfClass:[N48Buffer class]] || ![b contents]) BFAIL(122, @"the buffer has no CPU mapping (Private storage)");
    uint32_t bpp = _fmt->bpp;
    if (!n48hm_texture_range(_w, _h, bpp, off, bpr, [b length])) BFAIL(125, @"invalid or overflowing buffer texture: %lux%lu, offset %lu, row %lu, allocation %lu", (unsigned long)_w, (unsigned long)_h, (unsigned long)off, (unsigned long)bpr, (unsigned long)[b length]);
    if (!n48_radv_open(err)) return nil;
    if (_w > N48R.lim.maxImageDimension2D || _h > N48R.lim.maxImageDimension2D) BFAIL(125, @"buffer texture dimensions exceed RADV's 2D limit %u", N48R.lim.maxImageDimension2D);
    BOOL attOK = NO;
    d = n48_usage_fit(d, _fmt); _usage = d.usage;
    {   // m11h3: this path used to ask for colour-attachment + input-attachment usage always; m11h9: only when RADV supports them (A8 never), and a render target needs them
        VkFormatFeatureFlags ff = n48_fmt_feats(_fmt), nd = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
            ((d.usage & MTLTextureUsageRenderTarget) ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT : 0) | ((d.usage & MTLTextureUsageShaderWrite) ? VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT : 0);
        if ((ff & nd) != nd) BFAIL(131, @"pixel format %lu (vk %d): RADV features 0x%x lack 0x%x", (unsigned long)_pf, _fmt->vk, ff, nd & ~ff);
        attOK = !(_fmt->flags & N48F_A8) && (ff & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT);
    }
    // A TEXTURE OVER A BUFFER SHARES THE BUFFER'S MEMORY, as on Apple's drivers. Until 214 it was an optimal-tiled
    // image of its own (copy path b): the buffer's bytes were copied into it at its first use in every command buffer and copied back after
    // every write. Geekbench 7's Photo Filter makes two 87 MB RGBA textures over buffers every iteration: ~12 ms of copies on the GPU per
    // iteration (the 1.4-3 ms "B" passes) and 1.5 ms per texture creation. Now, when Vulkan's linear layout of the image is exactly the
    // requested one (row pitch = bytesPerRow, binding offset aligned, size inside the allocation), the texture is a LINEAR image bound to the
    // buffer's own memory: a twin's video memory, else the buffer's host-visible memory. The existing path (a) handling (no upload, no
    // write-back: barriers only) then applies. Anything else keeps path (b). WindowServer keeps path (b). Kill file /private/tmp/n48m-nolinalias215.
    if (!n48_is_ws() && access("/private/tmp/n48m-nolinalias215", F_OK) != 0) {
        VkDeviceMemory bm = VK_NULL_HANDLE; uint64_t bbase = 0, balloc = 0; uint32_t bmt = 0;
        const BOOL rt = (d.usage & MTLTextureUsageRenderTarget) && attOK;
        const VkImageUsageFlags lu = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
            ((d.usage & MTLTextureUsageShaderWrite) ? VK_IMAGE_USAGE_STORAGE_BIT : 0) | (rt ? (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) : 0);
        VkImageFormatProperties fp;
        if ([b n48LinBacking215:&bm base:&bbase alloc:&balloc type:&bmt] &&
            vkGetPhysicalDeviceImageFormatProperties(N48R.pd, _fmt->vk, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_LINEAR, lu, 0, &fp) == VK_SUCCESS &&
            _w <= fp.maxExtent.width && _h <= fp.maxExtent.height && (fp.sampleCounts & VK_SAMPLE_COUNT_1_BIT)) {
            VkImageCreateInfo lc = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = _fmt->vk, .extent = { (uint32_t)_w, (uint32_t)_h, 1 },
                .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_LINEAR, .initialLayout = VK_IMAGE_LAYOUT_PREINITIALIZED, .usage = lu };
            VkImage li = VK_NULL_HANDLE;
            if (vkCreateImage(N48R.dev, &lc, NULL, &li) == VK_SUCCESS) {
                VkMemoryRequirements lmr; vkGetImageMemoryRequirements(N48R.dev, li, &lmr);
                VkImageSubresource sub = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT }; VkSubresourceLayout lay; vkGetImageSubresourceLayout(N48R.dev, li, &sub, &lay);
                const uint64_t at = bbase + (uint64_t)off;
                const BOOL fits = lay.offset == 0 && lay.rowPitch == (VkDeviceSize)bpr && lmr.alignment && at % lmr.alignment == 0 && (lmr.memoryTypeBits & (1u << bmt)) &&
                                  (uint64_t)off <= balloc && lmr.size <= balloc - (uint64_t)off;
                VkImageView lv = VK_NULL_HANDLE;
                if (fits && vkBindImageMemory(N48R.dev, li, bm, at) == VK_SUCCESS) {
                    VkComponentMapping lcm = n48_view_map(_fmt, _swz); _viewSwz = !n48_is_identity_map(&lcm);
                    VkImageViewCreateInfo lvc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = li, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = _fmt->vk, .components = lcm, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
                    if (vkCreateImageView(N48R.dev, &lvc, NULL, &lv) == VK_SUCCESS) {
                        _img = li; _view = lv; _levels = 1; _depth = 1; _layout = VK_IMAGE_LAYOUT_PREINITIALIZED; _iosLinear = YES;
                        if (n48_m3_status() == N48M3_ENABLED) _m3ImageUsage = lu;
                        _hostBuf = b; _hoff = off; _ibase = (uint8_t *)[b contents] + off; _ibpr = bpr;
                        static _Atomic int told215; if (atomic_fetch_add(&told215, 1) < 3) N48LOG("Metal 215: texture %p %lux%lu pf %lu over buffer %p offset %lu row %lu: LINEAR image in the buffer's own memory (%s), no copies",
                            (__bridge void *)self, (unsigned long)_w, (unsigned long)_h, (unsigned long)_pf, (__bridge void *)b, (unsigned long)off, (unsigned long)bpr, [b n48Twin] ? "twin video memory" : "host-visible memory");
                        return self;
                    }
                }
                static _Atomic int miss215; if (atomic_fetch_add(&miss215, 1) < 3) N48LOG("Metal 215: texture %lux%lu pf %lu over a buffer keeps copy path b (row %lu, linear pitch %llu, offset %llu, alignment %llu, size %llu of %llu, type bits 0x%x / %u)",
                    (unsigned long)_w, (unsigned long)_h, (unsigned long)_pf, (unsigned long)bpr, (unsigned long long)lay.rowPitch, (unsigned long long)at, (unsigned long long)lmr.alignment, (unsigned long long)lmr.size, (unsigned long long)balloc, lmr.memoryTypeBits, bmt);
                if (lv) vkDestroyImageView(N48R.dev, lv, NULL);
                vkDestroyImage(N48R.dev, li, NULL);
            }
        }
    }
    VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = _fmt->vk, .extent = { (uint32_t)_w, (uint32_t)_h, 1 },
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | (attOK ? (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) : 0) |
                 ((d.usage & MTLTextureUsageShaderWrite) ? VK_IMAGE_USAGE_STORAGE_BIT : 0) };
    if (n48_m3_status() == N48M3_ENABLED) _m3ImageUsage = ic.usage;
    VkResult r = vkCreateImage(N48R.dev, &ic, NULL, &_img);
    if (r != VK_SUCCESS) { _img = VK_NULL_HANDLE; BFAIL(126, @"vkCreateImage = %d", r); }
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(N48R.dev, _img, &mr);
    int mt = n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mt < 0) BFAIL(127, @"no device-local memory type");
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = (uint32_t)mt };
    if (N48P.on) {   // P1
        r = n48_mem_alloc((uint32_t)mt, mr, NO, NO, VK_NULL_HANDLE, _img, &_pm);
        if (r != VK_SUCCESS) BFAIL(128, @"vkAllocateMemory = %d (pool)", r);
        _pooled = YES; _size = (NSUInteger)mr.size; _acct = mr.size; atomic_fetch_add(&n48_alloc_total, _acct);
        r = vkBindImageMemory(N48R.dev, _img, _pm.mem, _pm.off);
        if (r != VK_SUCCESS) BFAIL(129, @"vkBindImageMemory = %d (pool, offset %llu)", r, (unsigned long long)_pm.off);
    } else {
    r = vkAllocateMemory(N48R.dev, &ma, NULL, &_mem);
    if (r != VK_SUCCESS) { _mem = VK_NULL_HANDLE; BFAIL(128, @"vkAllocateMemory = %d", r); }
    _size = (NSUInteger)mr.size; _acct = mr.size; atomic_fetch_add(&n48_alloc_total, _acct);
    r = vkBindImageMemory(N48R.dev, _img, _mem, 0);
    if (r != VK_SUCCESS) BFAIL(129, @"vkBindImageMemory = %d", r);
    }
    _levels = 1; _depth = 1;
    VkComponentMapping bcm = n48_view_map(_fmt, _swz); _viewSwz = !n48_is_identity_map(&bcm);
    VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = _img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = _fmt->vk, .components = bcm, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    r = vkCreateImageView(N48R.dev, &vc, NULL, &_view);
    if (r != VK_SUCCESS) BFAIL(130, @"vkCreateImageView = %d", r);
    _hostBuf = b; _hoff = off; _ibase = (uint8_t *)[b contents] + off; _ibpr = bpr;
    N48LOGR("N48Texture %p: %lux%lu pf %lu over buffer %p offset %lu bytesPerRow %lu (%s memory; copy path b)", (__bridge void *)self, (unsigned long)_w, (unsigned long)_h, (unsigned long)_pf,
           (__bridge void *)b, (unsigned long)off, (unsigned long)bpr, [b n48Imported] ? "client" : "bundle");
    #undef BFAIL
    return self;
}
- (BOOL)n48IsDisp { return _disp; }
- (const uint8_t *)n48IBase { return _ibase; }
- (BOOL)n48OwnMemory { return _root ? [_root n48OwnMemory] : (_ios == NULL && _hostBuf == nil); }
- (IOSurfaceRef)n48IOSRef { return _iosNoBase ? NULL : _ios; }   // P4: a base-less texture is not an IOSurface-coherent texture (sid tracking, CRC)
- (VkBuffer)n48DispBuf { struct n48sh_e *e_ = [self n48Shadow]; if (e_ && e_->disp && e_->buf) return e_->buf;   // The frame is in the VRAM shadow
    return _ibuf ? _ibuf : _dbuf; }
- (BOOL)n48DispImgOnly { return _disp && _iosNoBase && !_ibuf && !_dbuf; }
- (unsigned)n48DispSid { return (_disp && _ios) ? (unsigned)IOSurfaceGetID(_ios) : 0; }
- (uint32_t)n48DispPF { return (_disp && _ios) ? (uint32_t)IOSurfaceGetPixelFormat(_ios) : 0u; }
- (BOOL)n48IsIOS { return (_ios != NULL && !_iosNoBase) || _hostBuf != nil; }
- (N48Buffer *)n48HostBuf { return _root ? [_root n48HostBuf] : _hostBuf; }   // host-backed: IOSurface memory or a buffer's memory
- (NSUInteger)n48IOSOffset { return _hostBuf ? _hoff : _ioff; }
- (IOSurfaceRef)n48UCSurface { return _ios; }
- (void)n48AliasKey:(uint32_t *)sid off:(uint64_t *)off {
    if (_hostBuf) { *sid = 0; *off = (uint64_t)(uintptr_t)[_hostBuf contents] + (uint64_t)_hoff; }
    else { *sid = _ios ? (uint32_t)IOSurfaceGetID(_ios) : 0; *off = (uint64_t)_ioff; }
}
- (BOOL)n48IOSLinear { return _iosLinear; }
- (struct n48sh_e *)n48Shadow { return _root ? [_root n48Shadow] : _shadow; }
- (uint8_t)n48ShWhy { return _root ? [_root n48ShWhy] : _shWhy; }
- (N48Texture *)n48Base { return _root ? _root : self; }
- (VkBuffer)n48IOSBuffer { return _hostBuf ? [_hostBuf vkBuffer] : _ibuf; }
- (size_t)n48IOSBytesPerRow { return _ibpr; }
// 11e CPU access. Shared and Managed textures accept replaceRegion:/getBytes: (Managed has no separate CPU copy here: both are the one
// DEVICE_LOCAL image reached through a host-visible staging buffer + a one-shot copy that is WAITED, so the data is in place when the call
// returns). Private textures are REFUSED (Metal does not allow CPU access to them): there is no NSError channel in these selectors, so the
// refusal is an N48LOG line and a no-op. Rows are re-packed tightly into the staging buffer, so any bytesPerRow is accepted.
- (void)n48BCCopy:(MTLRegion)r level:(NSUInteger)lvl slice:(NSUInteger)slice bytes:(void *)bytes row:(NSUInteger)bpr image:(NSUInteger)bpi upload:(BOOL)upload {
    if (!bytes || [self storageMode]==MTLStorageModePrivate || !n48_region_ok(self,r,lvl,slice,"BC CPU copy")) {
        N48LOG("BC CPU copy: requires non-null bytes, CPU-accessible storage and a valid region; refused"); return;
    }
    n48bc_pitch p;
    if (!n48bc_pitches(_fmt->bpp,r.size.width,r.size.height,r.size.depth,bpr,bpi,0,&p) ||
        p.span>UINTPTR_MAX-(uintptr_t)bytes) { N48LOG("BC CPU copy: invalid or overflowing block row/image pitch; refused"); return; }
    NSError *e=nil;
    N48Buffer *stg=[[N48Buffer alloc] initWithDevice:_dev length:p.tight_size options:MTLResourceStorageModeShared error:&e];
    if (!stg) { N48LOG("BC CPU copy: staging allocation failed: %s",e.localizedDescription.UTF8String); return; }
    if (upload) for (uint64_t z=0;z<r.size.depth;z++) for (uint64_t y=0;y<p.rows;y++)
        memcpy((uint8_t *)[stg contents]+(z*p.rows+y)*p.tight_row,(const uint8_t *)bytes+z*p.image+y*p.row,p.tight_row);
    VkImageLayout was=[self layout];
    BOOL ok=n48_oneshot_x(&e,upload?@[stg,self]:nil,upload&&n48os_async(),^(VkCommandBuffer cmd) {   // An upload is not waited for (applications)
        VkImageLayout use=upload?VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        n48_tex_to(cmd,self,use);
        VkBufferImageCopy bic={ .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,(uint32_t)lvl+self->_vlevel,(uint32_t)slice+self->_vslice,1},
            .imageOffset={(int32_t)r.origin.x,(int32_t)r.origin.y,(int32_t)r.origin.z},
            .imageExtent={(uint32_t)r.size.width,(uint32_t)r.size.height,(uint32_t)r.size.depth} };
        if (upload) vkCmdCopyBufferToImage(cmd,[stg vkBuffer],[self vkImage],use,1,&bic);
        else {
            vkCmdCopyImageToBuffer(cmd,[self vkImage],use,[stg vkBuffer],1,&bic);
            VkMemoryBarrier mb={ .sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT };
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,NULL,0,NULL);
        }
        n48_tex_to(cmd,self,was==VK_IMAGE_LAYOUT_UNDEFINED?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:was);
    });
    if (ok && !upload) for (uint64_t z=0;z<r.size.depth;z++) for (uint64_t y=0;y<p.rows;y++)
        memcpy((uint8_t *)bytes+z*p.image+y*p.row,(uint8_t *)[stg contents]+(z*p.rows+y)*p.tight_row,p.tight_row);
    if (!ok) N48LOG("BC CPU copy failed: %s",e.localizedDescription.UTF8String);
}
- (void)replaceRegion:(MTLRegion)r mipmapLevel:(NSUInteger)lvl slice:(NSUInteger)slice withBytes:(const void *)bytes bytesPerRow:(NSUInteger)bpr bytesPerImage:(NSUInteger)bpi {
    if ([self n48IsBC]) { [self n48BCCopy:r level:lvl slice:slice bytes:(void *)bytes row:bpr image:bpi upload:YES]; return; }
    if (!bytes) { N48LOG("replaceRegion: NULL bytes; refused"); return; }
    if ([self n48IsIOS]) {   // 11h.6: the IOSurface (or no-copy buffer) memory IS the CPU copy; the GPU copy (path b) is re-uploaded at the first use in each command buffer
        if (!n48_region_ok(self, r, lvl, slice, "replaceRegion")) return;
        NSUInteger rb = r.size.width * _fmt->bpp; if (bpr < rb) { N48LOG("replaceRegion: bytesPerRow %lu < row size %lu; refused", (unsigned long)bpr, (unsigned long)rb); return; }
        for (NSUInteger y = 0; y < r.size.height; y++) memcpy(_ibase + (r.origin.y + y) * _ibpr + r.origin.x * _fmt->bpp, (const uint8_t *)bytes + y * bpr, rb);
        if (_hostBuf && [_hostBuf n48Twin]) [_hostBuf n48DidModify:NSMakeRange(_hoff + r.origin.y * _ibpr, r.size.height * _ibpr)];   // The rows reach the video-memory copy the next upload reads
        if (_shadow) n48sh_invalidate(_shadow);                                        // The pages changed under the shadow
        else if (_ios && n48sh_bump_size(_ios)) { n48sh_latch(); if (N48SH.on || n48b275_on()) n48sh_bump(_ios); }   // From 4 MiB      // ... and other processes' shadows of this surface must see it
        N48LOGR("replaceRegion: %lux%lu into the IOSurface memory", (unsigned long)r.size.width, (unsigned long)r.size.height); return;
    }
    if ([self storageMode] == MTLStorageModePrivate) { N48LOG("replaceRegion: texture %p is Private: CPU access refused (no NSError channel; no-op)", (__bridge void *)self); return; }
    if (!n48_region_ok(self, r, lvl, slice, "replaceRegion")) return;
    uint32_t bpp = _fmt->bpp; NSUInteger rowBytes = r.size.width * bpp, nz = r.size.depth;
    if (_is1D && bpr < rowBytes) bpr = rowBytes;   // Metal ignores bytesPerRow for 1D textures (the test passes 0)
    if (bpr < rowBytes) { N48LOG("replaceRegion: bytesPerRow %lu < row size %lu; refused", (unsigned long)bpr, (unsigned long)rowBytes); return; }
    if (nz > 1 && bpi < bpr * r.size.height) { N48LOG("replaceRegion: bytesPerImage %lu < bytesPerRow*height %lu; refused", (unsigned long)bpi, (unsigned long)(bpr * r.size.height)); return; }
    NSError *err = nil;
    NSUInteger opts = MTLResourceStorageModeShared;
    N48Buffer *stg = [[N48Buffer alloc] initWithDevice:_dev length:rowBytes * r.size.height * nz options:opts error:&err];
    if (!stg) { N48LOG("replaceRegion: staging buffer failed: %s", err.localizedDescription.UTF8String); return; }
    for (NSUInteger z = 0; z < nz; z++) for (NSUInteger y = 0; y < r.size.height; y++)
        memcpy((uint8_t *)[stg contents] + (z * r.size.height + y) * rowBytes, (const uint8_t *)bytes + z * bpi + y * bpr, rowBytes);
    VkBuffer sb = [stg vkBuffer];
    BOOL ok = n48_oneshot_x(&err, @[ stg, self ], n48os_async(), ^(VkCommandBuffer cmd) {   // Not waited for (applications)
        n48_tex_to(cmd, self, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy bic = { .bufferOffset = 0, .bufferRowLength = 0, .bufferImageHeight = 0,
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)lvl + self->_vlevel, n48td_base_layer(self->_is3D, slice) + self->_vslice, 1 }, .imageOffset = { (int32_t)r.origin.x, (int32_t)r.origin.y, (int32_t)r.origin.z },
            .imageExtent = { (uint32_t)r.size.width, (uint32_t)r.size.height, (uint32_t)nz } };
        vkCmdCopyBufferToImage(cmd, sb, [self vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
        n48_tex_to(cmd, self, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    N48LOGR("replaceRegion: %lux%lux%lu at %lu,%lu,%lu level %lu (%s, storageMode %lu): %s", (unsigned long)r.size.width, (unsigned long)r.size.height, (unsigned long)nz, (unsigned long)r.origin.x,
           (unsigned long)r.origin.y, (unsigned long)r.origin.z, (unsigned long)lvl, ok ? "uploaded" : "FAILED", (unsigned long)[self storageMode], ok ? "ok" : err.localizedDescription.UTF8String);
}
- (void)replaceRegion:(MTLRegion)r mipmapLevel:(NSUInteger)lvl withBytes:(const void *)bytes bytesPerRow:(NSUInteger)bpr {
    [self replaceRegion:r mipmapLevel:lvl slice:0 withBytes:bytes bytesPerRow:bpr bytesPerImage:[self n48IsBC] ? 0 : bpr * r.size.height];
}
- (void)getBytes:(void *)dst bytesPerRow:(NSUInteger)bpr bytesPerImage:(NSUInteger)bpi fromRegion:(MTLRegion)r mipmapLevel:(NSUInteger)lvl slice:(NSUInteger)slice {
    if ([self n48IsBC]) { [self n48BCCopy:r level:lvl slice:slice bytes:dst row:bpr image:bpi upload:NO]; return; }
    if (!dst) { N48LOG("getBytes: NULL destination; refused"); return; }
    if ([self n48IsIOS]) {   // 11h.6: contents are current in the IOSurface / buffer memory once the writing command buffer has completed
        if (!n48_region_ok(self, r, lvl, slice, "getBytes")) return;
        NSUInteger rb = r.size.width * _fmt->bpp; if (bpr < rb) { N48LOG("getBytes: bytesPerRow %lu < row size %lu; refused", (unsigned long)bpr, (unsigned long)rb); return; }
        if (_hostBuf && [_hostBuf n48Twin]) {   // The CPU copy is brought up to date first (waited for), as synchronizeTexture: would
            N48Buffer *hb = _hostBuf; NSError *se = nil;
            if (!n48_oneshot(&se, ^(VkCommandBuffer cmd) { [hb n48TwinToHost:cmd]; })) N48LOG("Metal 200: getBytes synchronize failed: %s", se.localizedDescription.UTF8String);
        }
        for (NSUInteger y = 0; y < r.size.height; y++) memcpy((uint8_t *)dst + y * bpr, _ibase + (r.origin.y + y) * _ibpr + r.origin.x * _fmt->bpp, rb);
        return;
    }
    // A Private COLOUR texture is read back like a Managed one. The system's icon renderer does exactly this:
    // -[RBSurface copyCGImageUsingDevice:] (RenderBox) draws into a Private BGRA8 / RGBA16Float render target and calls getBytes on it
    // (traced in c4/rb/rb.m), which Apple's drivers serve. Our refusal left its destination untouched: every icon iconservicesagent drew
    // through this bundle was blank. The copy below never needed a CPU mapping of the texture (image -> staging buffer on the GPU).
    // Still refused: multisample and depth / stencil textures (the copy below is a single-sample colour copy).
    if ([self storageMode] == MTLStorageModePrivate && ([self n48Samples] > 1 || _aspects != 0)) {
        N48LOG("getBytes: texture %p is Private and %s: CPU access refused (no NSError channel; no-op)", (__bridge void *)self, _aspects ? "depth / stencil" : "multisample"); return; }
    if (!n48_region_ok(self, r, lvl, slice, "getBytes")) return;
    uint32_t bpp = _fmt->bpp; NSUInteger rowBytes = r.size.width * bpp, nz = r.size.depth;
    if (_is1D && bpr < rowBytes) bpr = rowBytes;
    if (bpr < rowBytes) { N48LOG("getBytes: bytesPerRow %lu < row size %lu; refused", (unsigned long)bpr, (unsigned long)rowBytes); return; }
    if (nz > 1 && bpi < bpr * r.size.height) { N48LOG("getBytes: bytesPerImage %lu < bytesPerRow*height %lu; refused", (unsigned long)bpi, (unsigned long)(bpr * r.size.height)); return; }
    NSError *err = nil;
    N48Buffer *stg = [[N48Buffer alloc] initWithDevice:_dev length:rowBytes * r.size.height * nz options:MTLResourceStorageModeShared error:&err];
    if (!stg) { N48LOG("getBytes: staging buffer failed: %s", err.localizedDescription.UTF8String); return; }
    VkBuffer sb = [stg vkBuffer]; VkImageLayout was = [self layout];
    BOOL ok = n48_oneshot(&err, ^(VkCommandBuffer cmd) {
        n48_tex_to(cmd, self, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)lvl + self->_vlevel, n48td_base_layer(self->_is3D, slice) + self->_vslice, 1 }, .imageOffset = { (int32_t)r.origin.x, (int32_t)r.origin.y, (int32_t)r.origin.z },
            .imageExtent = { (uint32_t)r.size.width, (uint32_t)r.size.height, (uint32_t)nz } };
        vkCmdCopyImageToBuffer(cmd, [self vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, sb, 1, &bic);
        VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        if (was != VK_IMAGE_LAYOUT_UNDEFINED) n48_tex_to(cmd, self, was);
    });
    if (ok) for (NSUInteger z = 0; z < nz; z++) for (NSUInteger y = 0; y < r.size.height; y++)
        memcpy((uint8_t *)dst + z * bpi + y * bpr, (const uint8_t *)[stg contents] + (z * r.size.height + y) * rowBytes, rowBytes);
    N48LOG("getBytes: %lux%lux%lu level %lu: %s", (unsigned long)r.size.width, (unsigned long)r.size.height, (unsigned long)nz, (unsigned long)lvl, ok ? "ok" : err.localizedDescription.UTF8String);
}
- (void)getBytes:(void *)dst bytesPerRow:(NSUInteger)bpr fromRegion:(MTLRegion)r mipmapLevel:(NSUInteger)lvl {
    [self getBytes:dst bytesPerRow:bpr bytesPerImage:[self n48IsBC] ? 0 : bpr * r.size.height fromRegion:r mipmapLevel:lvl slice:0];
}
- (VkImage)vkImage { return _root ? [_root vkImage] : _img; }
- (VkImageView)vkView { return _view; }
- (uint32_t)n48Layers { return _root ? [_root n48Layers] : n48td_nlayers((unsigned)_layers); }
- (uint32_t)n48Levels { return _root ? [_root n48Levels] : (uint32_t)(_levels ? _levels : 1); }
- (uint32_t)n48ViewLevel { return _vlevel; }
- (uint32_t)n48ViewSlice { return _vslice; }
- (uint32_t)n48SliceCount { return _root ? (_arr1D ? (uint32_t)_layers : n48vt_slices(_tdk, (unsigned)_layers)) : [self n48Layers]; }   // The slices addressable THROUGH this object (Metal 71: a 2D-array / cube view names several)
- (unsigned)n48Aspects { return n48dp_barrier_aspect(_root ? [_root n48Aspects] : _aspects); }
- (BOOL)n48IsDS { return (_root ? [_root n48Aspects] : _aspects) != 0 && (_root ? [_root n48Aspects] : _aspects) != N48DP_ASP_COLOR; }
- (BOOL)n48IsUInt { return _fmt != NULL && (_fmt->flags & N48F_UINT) != 0; }
- (BOOL)n48IsSInt { return _fmt != NULL && (_fmt->flags & N48F_SINT) != 0; }
- (uint32_t)n48FmtFlags { return _fmt ? _fmt->flags : 0; }
- (BOOL)n48IsView { return _root != nil; }
- (NSUInteger)n48Samples { return _samples ? _samples : 1; } // M107: GL MS views already capture the root's samples; legacy views keep zero (= 1).
- (unsigned)n48CopyAspect { return [self n48IsDS] ? n48dp_copy_aspect([self n48Aspects]) : N48DP_ASP_COLOR; }
- (VkFormat)vkFormat { return _fmt->vk; }
- (BOOL)n48IsBC { return (_fmt->flags & N48F_BC) != 0; }
- (uint32_t)bytesPerPixel { return _fmt->bpp; }
- (VkImageLayout)layout { if (_hpHeap && n48_heap_touch(_hpHeap, _hpId)) _layout = VK_IMAGE_LAYOUT_UNDEFINED; return _root ? [_root layout] : _layout; }
- (void)setLayout:(VkImageLayout)l { if (_hpHeap) n48_heap_touch(_hpHeap, _hpId); if (_root) [_root setLayout:l]; else _layout = l; }
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (MTLTextureType)textureType { return _gl94BufferView ? MTLTextureTypeTextureBuffer : (MTLTextureType)n48td_mtl_type(_tdk); }   // bundle 9: from the kind (0 = 2D for view / IOSurface / buffer-backed textures)
- (MTLPixelFormat)pixelFormat { return _pf; }
- (NSUInteger)width { return _w; }
- (NSUInteger)height { return _h; }
- (NSUInteger)depth { return _is3D ? _depth : 1; }
- (NSUInteger)mipmapLevelCount { return _levels ? _levels : 1; }   // A view answers its own level count (1 until Metal 66)
- (NSUInteger)sampleCount { return [self n48Samples]; }
- (NSUInteger)arrayLength { return n48td_array_length(_tdk, (unsigned)_layers); }
- (NSUInteger)usage { return _usage; }
- (BOOL)isFramebufferOnly { return NO; }
- (NSUInteger)firstMipmapInTail { return n48pst_first_tail([self n48Base]); }   // Placement sparse textures
- (NSUInteger)tailSizeInBytes { return n48pst_tail_size([self n48Base]); }
- (BOOL)isSparse { return n48pst_is([self n48Base]); }
- (MTLTextureSparseTier)sparseTextureTier API_AVAILABLE(macos(26.0)) { return n48pst_is([self n48Base]) && n48ps_res ? MTLTextureSparseTier1 : MTLTextureSparseTierNone; }
- (BOOL)allowGPUOptimizedContents { return YES; }
- (id)parentTexture { return _vparent ? _vparent : _root; }   // A view of a view answers that view
- (NSUInteger)parentRelativeLevel { return _vlevel - (_vparent ? _vparent->_vlevel : 0); }
- (NSUInteger)parentRelativeSlice { return _vslice - (_vparent ? _vparent->_vslice : 0); }
- (VkBufferView)n48GLBufferView { return _gl94BufferView; }
- (id)buffer { return _gl94Buffer ?: _hostBuf; }
- (NSUInteger)bufferOffset { return _hoff; }
- (NSUInteger)bufferBytesPerRow { return _hostBuf ? _ibpr : 0; }
- (IOSurfaceRef)iosurface { return _ios; }
- (NSUInteger)iosurfacePlane { return _iosPlane; }
- (NSUInteger)allocatedSize { return _hpHeap ? _hpSize : (_root ? [_root allocatedSize] : _size); }
- (NSUInteger)resourceOptions { return _opts; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)((_opts >> 4) & 0xF); }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)(_opts & 0xF); }
- (MTLHazardTrackingMode)hazardTrackingMode { return (MTLHazardTrackingMode)((_opts >> 8) & 0x3); }
// ---- gap census: MTLResource / MTLTexture surface sent by QuartzCore, SkyLight and Metal ----
N48_RESOURCE_SPI
- (id)rootResource { return _root ? _root : self; }
- (BOOL)isShareable { return NO; }
- (id)newSharedTextureHandle { N48_ONCE("newSharedTextureHandle: shared texture handles are not implemented; nil"); return nil; }
- (id)remoteStorageTexture { return nil; }
- (id)newRemoteTextureViewForDevice:(id)d { (void)d; return nil; }
- (MTLTextureSwizzleChannels)swizzle { return _swz; }
- (BOOL)isCompressed { return NO; }
- (BOOL)isDrawable { return NO; }
- (void)didModifyData {}
- (BOOL)canGenerateMipmapLevels { return _levels > 1 && !atomic_load_explicit(&n48gl_live, memory_order_relaxed); } // M107: GL must use the implemented GPU blit path, not the CPU-only SPI stub below.
- (void)generateMipmapLevel:(NSUInteger)l slice:(NSUInteger)s { (void)l; (void)s; }
- (uint32_t)swizzleKey { return 0; }
- (NSUInteger)numFaces { return 1; }
- (NSUInteger)resourceIndex { return 0; }
- (void *)virtualAddress { return [self n48IsIOS] ? (void *)_ibase : NULL; }
// Views. A 2D view of ONE mip level of a 2D texture: a level range {L,1}, a slice range {0,1}, an optional swizzle, optionally another pixel format of the same size.
// L may be any level of the root (until Metal 47 only level 0: WindowServer's material / glass effects build their blur pyramid with a compute pass
// per level through such views, got nil, ran with an unbound texture, and the System Information sidebar stayed empty: 2026-11-11 13:11, "levels 3+1").
// The root must have been created with MTLTextureUsagePixelFormatView when the pixel format changes (that sets VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT), and must not be
// IOSurface-backed (the IOSurface upload / write-back machinery tracks the root texture object; a view would bypass it).
- (id)n48View:(MTLPixelFormat)pf type:(MTLTextureType)tt levels:(NSRange)lv slices:(NSRange)sl swizzle:(MTLTextureSwizzleChannels)sw {
    // Besides one level of a 2D texture, a 2D view may name ONE slice of a cube / 2D-array texture and a RANGE of levels.
    // The view's own type may be 2D-array (a slice range) or cube (six slices of a cube root), and the parent may itself be a view:
    // the new view is then a view of the ROOT with the offsets added and the swizzles composed (n48_viewtype.h holds the decision).
    // Still nil: cube-array views, a cube view of a 2D-array root, views of 1D / 3D / multisample textures.
    if (_gl94BufferView) {
        if (tt != MTLTextureTypeTextureBuffer || lv.location || lv.length != 1 || sl.location || sl.length != 1 || sw.red != 2 || sw.green != 3 || sw.blue != 4 || sw.alpha != 5) return nil;
        const N48Fmt *f = n48_fmt(pf);
        if (!f || f->bpp != _fmt->bpp || (pf != _pf && !(_usage & MTLTextureUsagePixelFormatView))) return nil;
        MTLTextureDescriptor *d = [MTLTextureDescriptor new]; d.textureType=tt; d.pixelFormat=pf; d.width=_w; d.usage=_usage; d.storageMode=[_gl94Buffer storageMode];
        N48Texture *v = [[N48Texture alloc] initWithDevice:_dev descriptor:d buffer:_gl94Buffer offset:_hoff bytesPerRow:0 error:NULL];
        if (v) v->_vparent=self; return v;
    }
    N48Texture *root = _root ? _root : self;
    n48vt_t vt; const BOOL gl94 = atomic_load_explicit(&n48gl_live, memory_order_relaxed) || _tdk == N48TD_K_3D;   // 3D views for every client (Edge's Maps)
    const int why = (gl94 ? n48gl94_view : n48vt_map)(_tdk, gl94 ? n48gl94_slices(_tdk, (unsigned)_layers) : n48vt_slices(_tdk, (unsigned)_layers), _levels ? _levels : 1, root->_tdk == N48TD_K_CUBE || root->_tdk == N48TD_K_CUBEARRAY || root->_cubeOK, (unsigned long)tt, lv.location, lv.length, sl.location, sl.length, &vt);
    if (why != N48VT_OK) {
        N48LOG("newTextureView: type %lu levels %lu+%lu slices %lu+%lu of a type-%lu texture with %lu level(s) and %u slice(s)%s: %s; nil", (unsigned long)tt, (unsigned long)lv.location,
               (unsigned long)lv.length, (unsigned long)sl.location, (unsigned long)sl.length, (unsigned long)[self textureType], (unsigned long)(_levels ? _levels : 1), n48vt_slices(_tdk, (unsigned)_layers), _root ? " (itself a view)" : "", n48vt_why(why)); return nil; }
    if (_root && sw.red <= 5 && sw.green <= 5 && sw.blue <= 5 && sw.alpha <= 5)
        sw = (MTLTextureSwizzleChannels){ (MTLTextureSwizzle)n48vt_swz1(_swz.red, _swz.green, _swz.blue, _swz.alpha, sw.red), (MTLTextureSwizzle)n48vt_swz1(_swz.red, _swz.green, _swz.blue, _swz.alpha, sw.green),
                                         (MTLTextureSwizzle)n48vt_swz1(_swz.red, _swz.green, _swz.blue, _swz.alpha, sw.blue), (MTLTextureSwizzle)n48vt_swz1(_swz.red, _swz.green, _swz.blue, _swz.alpha, sw.alpha) };
    NSError *e = nil; N48Texture *v = [[N48Texture alloc] initViewOf:root pixelFormat:pf swizzle:sw level:_vlevel + lv.location levels:lv.length slice:_vslice + sl.location slices:sl.length kind:vt.kind error:&e];
    if (v && _root) v->_vparent = self;
    if (!v) N48LOG("newTextureView: refused: %s (texture pf %lu%s, view pf %lu, swizzle %u%u%u%u)", e.localizedDescription.UTF8String, (unsigned long)_pf,
                   [self n48IsIOS] ? ([self n48IOSLinear] ? " IOSurface path a" : " IOSurface path b") : "", (unsigned long)pf, sw.red, sw.green, sw.blue, sw.alpha);   // What was asked
    return v;
}
- (id)newTextureViewWithPixelFormat:(MTLPixelFormat)pf {
    // Metal's short form keeps the texture's own type, every level and every slice (until Metal 70: a 2D view of level 0 / slice 0,
    // which is still exactly what a one-level 2D texture gets)
    return [self n48View:pf type:(atomic_load_explicit(&n48gl_live, memory_order_relaxed) || n48td_is_layered2d(_tdk) || _tdk == N48TD_K_3D) ? [self textureType] : MTLTextureType2D levels:NSMakeRange(0, _levels ? _levels : 1) slices:NSMakeRange(0, atomic_load_explicit(&n48gl_live, memory_order_relaxed) ? n48gl94_slices(_tdk, (unsigned)_layers) : n48vt_slices(_tdk, (unsigned)_layers))
                 swizzle:(MTLTextureSwizzleChannels){ MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue, MTLTextureSwizzleAlpha }];
}
- (id)newTextureViewWithPixelFormat:(MTLPixelFormat)pf textureType:(MTLTextureType)tt levels:(NSRange)lv slices:(NSRange)sl {
    return [self n48View:pf type:tt levels:lv slices:sl swizzle:(MTLTextureSwizzleChannels){ MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue, MTLTextureSwizzleAlpha }];
}
- (id)newTextureViewWithPixelFormat:(MTLPixelFormat)pf textureType:(MTLTextureType)tt levels:(NSRange)lv slices:(NSRange)sl swizzle:(MTLTextureSwizzleChannels)sw {
    return [self n48View:pf type:tt levels:lv slices:sl swizzle:sw];
}
- (instancetype)initViewOf:(N48Texture *)root pixelFormat:(MTLPixelFormat)pf swizzle:(MTLTextureSwizzleChannels)swz level:(NSUInteger)level levels:(NSUInteger)nlev slice:(NSUInteger)slice slices:(NSUInteger)nsl kind:(unsigned)kind error:(NSError **)err {
    self = [super init]; if (!self) return nil;
    #define VFAIL(code, ...) do { if (err) *err = n48_err(code, [NSString stringWithFormat:__VA_ARGS__]); return nil; } while (0)
    if (!root || root->_root) VFAIL(92, @"a view needs a root texture");
    // roadmap-4k160 Metal 40/41: views of an IOSurface-backed texture exist on BOTH paths. Every upload / write-back / alias decision runs on
    // the root (n48Base in n48_ios_usek, n48CBRead, n48IOWritten and the encoders' need-texture checks), so a view never bypasses the copy
    // machinery of path (b) (an optimal image + copies): it names the same VkImage, whose layout the root tracks. Neither surface image
    // has the MUTABLE_FORMAT bit, so a view must keep the Vulkan format (a swizzle, or a Metal format with the same Vulkan format).
    // Edge's WebGL canvas (a small surface whose rows are padded: path (b)) asks for exactly such identity views (Metal 40 log: 6980).
    n48vt_t gl94vt = {0};
    const BOOL gl94 = atomic_load_explicit(&n48gl_live, memory_order_relaxed);
    const BOOL glv = gl94 || (root->_is3D && root->_tdk == N48TD_K_3D && root->_samples <= 1);   // A 3D root takes the GL view rules (3D -> 3D, slice 0, a level range)
    if (glv) {
        int why = n48gl94_view(root->_tdk, n48gl94_slices(root->_tdk,(unsigned)root->_layers), root->_levels ?: 1,
            root->_tdk == N48TD_K_CUBE || root->_tdk == N48TD_K_CUBEARRAY, n48td_mtl_type(kind), level,nlev,slice,nsl,&gl94vt);
        if (why) VFAIL(98,@"GL view: %s",n48vt_why(why));
    } else {
    if (root->_is1D) VFAIL(99, @"views of 1D / 1DArray textures are not implemented");
    if (slice >= (n48td_is_layered2d(root->_tdk) ? [root n48Layers] : 1)) VFAIL(98, @"slice %lu of a texture with %u slice(s)", (unsigned long)slice, n48td_is_layered2d(root->_tdk) ? [root n48Layers] : 1);   // One slice of a cube / 2D array
    if (nsl < 1 || nsl > (n48td_is_layered2d(root->_tdk) ? [root n48Layers] : 1) - slice || (kind != N48TD_K_2D && kind != N48TD_K_2DARRAY && kind != N48TD_K_CUBE && kind != N48TD_K_CUBEARRAY) || (kind == N48TD_K_2D && nsl != 1) ||
        ((kind == N48TD_K_CUBE && (nsl != N48TD_CUBE_FACES || !(root->_tdk == N48TD_K_CUBE || root->_cubeOK))) && !(root->_tdk == N48TD_K_CUBEARRAY && nsl == 6))) VFAIL(98, @"%lu slice(s) from %lu as a kind-%u view of a texture with %u slice(s)", (unsigned long)nsl, (unsigned long)slice, kind, n48td_is_layered2d(root->_tdk) ? [root n48Layers] : 1);   // The view's own type
    if (kind == N48TD_K_CUBEARRAY && (root->_tdk != N48TD_K_CUBEARRAY || nsl % 6 || slice % 6)) VFAIL(98, @"cube-array view needs whole cubes from a cube-array root");
    if (root->_samples > 1) VFAIL(100, @"views of multisample textures are not implemented");
    }
    const N48Fmt *f = n48_fmt(pf);
    if (root->_fmt && (root->_fmt->flags & N48F_A8K)) {   // VK_FORMAT_A8_UNORM_KHR is alone in its compatibility class
        if (pf != MTLPixelFormatA8Unorm) VFAIL(95, @"views of an A8Unorm render target keep A8Unorm (pixel format %lu asked)", (unsigned long)pf);
        f = root->_fmt; }
    if (root->_aspects) {   // bundle 10: a view of a depth/stencil texture keeps the texture's own format (no reinterpretation) and its single sampling aspect
        if (gl94 && pf==261) { static dispatch_once_t once; dispatch_once(&once,^{ fprintf(stderr,"N48GL109 stencil-view root=%lu view=%lu samples=%lu\n",(unsigned long)root->_pf,(unsigned long)pf,(unsigned long)[root n48Samples]); }); }
        if (pf != root->_pf && !n48gl108_stencil_view(gl94,root->_pf,pf)) VFAIL(101, @"pixel-format views of a depth/stencil texture (%lu -> %lu) are not supported", (unsigned long)root->_pf, (unsigned long)pf);
        f = root->_fmt; }
    // A BC view inside one Vulkan compatibility class (the sRGB twin, BC4 / BC5 unorm <-> snorm, BC6H sfloat <-> ufloat: Metal's
    // enum pairs them as 2k / 2k + 1) is an ordinary mutable-format view; the image has MUTABLE_FORMAT when it was created with PixelFormatView usage.
    if ((n48bc_bytes(pf) || (root->_fmt->flags & N48F_BC)) && pf!=root->_pf && !(n48bc_bytes(pf) && (root->_fmt->flags & N48F_BC) && ((unsigned long)pf >> 1) == ((unsigned long)root->_pf >> 1)))
        VFAIL(159,@"BC pixel-format reinterpretation outside the format's own compatibility class is not supported");
    if (!f) VFAIL(94, @"view pixel format %lu not supported", (unsigned long)pf);
    if ([root n48IsIOS] && f->vk != root->_fmt->vk && !objc_getAssociatedObject(root, &n48ios_mutable_key)) VFAIL(102, @"a view of an IOSurface-backed texture must keep its Vulkan format (%d -> %d): the surface image is not format-mutable", root->_fmt->vk, f->vk);
    if (pf != root->_pf && !n48gl108_stencil_view(gl94,root->_pf,pf)) {
        if (f->bpp != root->_fmt->bpp) VFAIL(95, @"view pixel format %lu has %u bytes per pixel, the texture has %u", (unsigned long)pf, f->bpp, root->_fmt->bpp);
        // A view that differs only in sRGB-ness needs no PixelFormatView usage (Metal's rule); here for an IOSurface texture whose image is format-mutable.
        const BOOL twin142 = [root n48IsIOS] && objc_getAssociatedObject(root, &n48ios_mutable_key) && ((unsigned long)pf ^ 1ul) == (unsigned long)root->_pf &&
                             (pf == MTLPixelFormatRGBA8Unorm || pf == MTLPixelFormatRGBA8Unorm_sRGB || pf == MTLPixelFormatBGRA8Unorm || pf == MTLPixelFormatBGRA8Unorm_sRGB);
        if (!(root->_usage & MTLTextureUsagePixelFormatView) && !twin142) VFAIL(96, @"the texture was not created with MTLTextureUsagePixelFormatView");
    }
    if (level >= (root->_levels ? root->_levels : 1) || nlev < 1 || nlev > (root->_levels ? root->_levels : 1) - level) VFAIL(103, @"levels %lu+%lu of a %lu-level texture", (unsigned long)level, (unsigned long)nlev, (unsigned long)(root->_levels ? root->_levels : 1));
    _root = root; _dev = root->_dev; _pf = pf; _fmt = f; _usage = root->_usage; _opts = root->_opts; _swz = swz;
    _vlevel = (uint32_t)level; _vslice = (uint32_t)slice; _w = MAX((NSUInteger)1, root->_w >> level); _h = MAX((NSUInteger)1, root->_h >> level);   // The level's own size
    if (swz.red > 5 || swz.green > 5 || swz.blue > 5 || swz.alpha > 5) VFAIL(97, @"bad swizzle");
    if (root->_is3D && !glv) VFAIL(99, @"views of 3D textures are not implemented");
    VkComponentMapping vcm = n48_view_map(f, swz);   // composes the client swizzle with the format's own (A8: (0,0,0,R))
    _levels = nlev; _depth = 1; _viewSwz = YES;   // The view's own level count
    _tdk = kind; _layers = kind == N48TD_K_2D ? 0 : nsl;   // textureType / arrayLength / n48SliceCount answer for the view's own type
    if (glv) { _is3D=root->_is3D; _is1D=root->_is1D; _arr1D=kind==N48TD_K_1DARRAY; _depth=MAX((NSUInteger)1,root->_depth >> level); _samples=root->_samples; _aspects=root->_aspects; _layers=gl94vt.layersIvar; }
    VkImageViewCreateInfo vc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = [root vkImage],
        .viewType = glv ? (VkImageViewType)gl94vt.vkViewType : kind == N48TD_K_CUBEARRAY ? VK_IMAGE_VIEW_TYPE_CUBE_ARRAY : kind == N48TD_K_CUBE ? VK_IMAGE_VIEW_TYPE_CUBE : kind == N48TD_K_2DARRAY ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, .format = f->vk,
        .components = vcm, .subresourceRange = { n48gl108_stencil_view(gl94,root->_pf,pf) ? VK_IMAGE_ASPECT_STENCIL_BIT : root->_aspects ? n48dp_view_aspect(root->_aspects) : VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)level, (uint32_t)nlev, (uint32_t)slice, (uint32_t)nsl } };
    VkResult r = vkCreateImageView(N48R.dev, &vc, NULL, &_view);
    if (r != VK_SUCCESS) VFAIL(98, @"vkCreateImageView = %d", r);
    N48LOG("N48Texture view %p of %p: pf %lu -> %lu (vk format %d -> %d), swizzle %u%u%u%u", (__bridge void *)self, (__bridge void *)root, (unsigned long)root->_pf, (unsigned long)pf, root->_fmt->vk, f->vk,
           swz.red, swz.green, swz.blue, swz.alpha);
    #undef VFAIL
    return self;
}
@end
NSUInteger n48_alup(NSUInteger v, NSUInteger a) { return (NSUInteger)n48ha_alup(v, a); }
// Size and alignment of a texture inside a heap: the tight pixel bytes (all slices), 256-aligned. Device-specific (an Apple-silicon Mac says 16512 for 64x64 RGBA8; any
// consistent value is correct for a budget).
BOOL n48_heap_tex_sa(MTLTextureDescriptor *d, NSUInteger *size, NSUInteger *align) {
    const N48Fmt *f = n48_fmt_any(d.pixelFormat); if (!f) return NO;   // bundle 10: depth/stencil sizing too
    if (f->flags & N48F_BC) {
        uint64_t total;
        if (!n48bc_desc(d.textureType,d.usage,d.sampleCount,d.storageMode,0) ||
            !n48bc_heap(f->bpp,d.width,d.height,d.textureType==MTLTextureType3D?d.depth:1,d.mipmapLevelCount,
                n48td_heap_layers(d.textureType,d.arrayLength),&total)) return NO;
        *size=total; *align=N48_HEAP_ALIGN; return YES;
    }
    NSUInteger layers = (NSUInteger)n48td_heap_layers((unsigned long)d.textureType, d.arrayLength), lv = d.mipmapLevelCount ? d.mipmapLevelCount : 1, dp = d.textureType == MTLTextureType3D ? (d.depth ? d.depth : 1) : 1, tot = 0;
    for (NSUInteger L = 0; L < lv; L++) tot += MAX((NSUInteger)1, d.width >> L) * MAX((NSUInteger)1, d.height >> L) * MAX((NSUInteger)1, dp >> L) * layers * f->bpp;   // m11h9: every level, 3D depth
    if (d.textureType == MTLTextureType2DMultisample && d.sampleCount > 1) tot *= d.sampleCount;   // bundle 10: every sample is stored
    *size = n48_alup(tot, N48_HEAP_ALIGN); *align = N48_HEAP_ALIGN; return YES;
}
