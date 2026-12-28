//
//  Navi48Texture.m — position-bound ICB arguments, never-written textures, layout transitions, region checks.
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
static BOOL n48_nofreshclear_off(void) {
    static _Atomic int v = -1;
    int x = atomic_load_explicit(&v, memory_order_relaxed);
    if (x < 0) { x = access("/private/tmp/n48m-nofreshclear", F_OK) == 0 ? 1 : 0; atomic_store_explicit(&v, x, memory_order_relaxed); }
    return x == 1;
}
static BOOL n48_fresh_clear_ok(N48Texture *t) {
    static _Atomic int off = -1;
    int o = atomic_load_explicit(&off, memory_order_relaxed);
    if (o < 0) {
        o = n48_nofreshclear_off() || vkCmdClearColorImage == NULL; atomic_store_explicit(&off, o, memory_order_relaxed);
        N48LOG("fresh-texture clear %s", o ? "OFF: /private/tmp/n48m-nofreshclear exists, or RADV does not expose vkCmdClearColorImage" : "ON: a texture that was never written reads as zeros");
    }
    if (o) return NO;
    if ([[(id)[t n48Base] heap] isKindOfClass:[N48MemoryHeap class]]) return NO; // M65: undefined alias contents, never an implicit write
    const VkFormat f = [t vkFormat];
    return [t n48OwnMemory] && ![t n48IsDS] && [[t n48Base] n48Samples] <= 1 && !(f >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && f <= VK_FORMAT_ASTC_12x12_SRGB_BLOCK);
}
// The same rule for a depth / stencil attachment (its own memory, single sample, no heap alias; same kill switch).
BOOL n48_fresh_ds_ok(N48Texture *t) {
    if (n48_nofreshclear_off()) return NO;
    if ([[(id)[t n48Base] heap] isKindOfClass:[N48MemoryHeap class]]) return NO;
    return [t n48OwnMemory] && [t n48IsDS] && [[t n48Base] n48Samples] <= 1;
}
// The first PASS of a never-written colour attachment, multisample included (n48_fresh.h). Switch: /private/tmp/n48m-nofreshmsaa.
static int n48_fresh_why(N48Texture *t, int attachment) {
    static _Atomic int moff = -1;
    int o = atomic_load_explicit(&moff, memory_order_relaxed);
    if (o < 0) { o = access("/private/tmp/n48m-nofreshmsaa", F_OK) == 0; atomic_store_explicit(&moff, o, memory_order_relaxed); }
    const VkFormat f = [t vkFormat];
    return n48fr_why(n48_nofreshclear_off(), [[(id)[t n48Base] heap] isKindOfClass:[N48MemoryHeap class]], [t n48OwnMemory], [t n48IsDS],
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
VkImageLayout n48_m3_sample_layout(N48Texture *t) { return t && N48DO.plainDraw ? [t n48SampleLayout] : n48_m3_sample_layout_of(t); }
VkImageLayout n48_m3_sample_layout_of(N48Texture *t) {
    if (n48_m3_status() != N48M3_ENABLED) return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return (VkImageLayout)n48m3h_sample_layout(1, ([[t n48Base] usage] & MTLTextureUsageShaderWrite) != 0);
}
void n48_tex_to(VkCommandBuffer cmd, N48Texture *t, VkImageLayout nl) {
    if (![t vkImage]) return;   // Metal 295: a texture buffer (useResource: of MoltenVK's texel buffers) has no image and no layout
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
