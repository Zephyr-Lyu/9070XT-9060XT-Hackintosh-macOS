//
//  Navi48EncoderShared.m — what the render, compute and blit encoders share (barriers, render passes, dummies) and the Metal 146 frame dump.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

// ---------------------------------------------------------------------------------------------------------------
// N48RenderEncoder / N48ComputeEncoder / N48BlitEncoder (10c, 10d, 11e)
// ---------------------------------------------------------------------------------------------------------------
void n48_full_barrier(VkCommandBuffer cb) {
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
}
// M59: Metal and Vulkan argument ABI, including signed baseVertex.
_Static_assert(sizeof(MTLDrawPrimitivesIndirectArguments)==sizeof(VkDrawIndirectCommand), "draw indirect ABI");
_Static_assert(sizeof(MTLDrawIndexedPrimitivesIndirectArguments)==sizeof(VkDrawIndexedIndirectCommand), "indexed indirect ABI");
_Static_assert(sizeof(MTLDispatchThreadgroupsIndirectArguments)==sizeof(VkDispatchIndirectCommand), "dispatch indirect ABI");
#define N48I_FIELD(M,V,a,b) _Static_assert(offsetof(M,a)==offsetof(V,b), "indirect field ABI")
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,vertexCount,vertexCount);
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,instanceCount,instanceCount);
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,vertexStart,firstVertex);
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,baseInstance,firstInstance);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,indexCount,indexCount);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,instanceCount,instanceCount);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,indexStart,firstIndex);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,baseVertex,vertexOffset);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,baseInstance,firstInstance);
N48I_FIELD(MTLDispatchThreadgroupsIndirectArguments,VkDispatchIndirectCommand,threadgroupsPerGrid, x);
#undef N48I_FIELD
BOOL n48_m59_census_responds(Class cls, SEL sel) {
    if (n48v_hidden(cls,sel)) return class_respondsToSelector(class_getSuperclass(cls),sel);
    if (n48_rt_hidden_selector(cls,sel)) return class_respondsToSelector(class_getSuperclass(cls),sel);
    if (n48_tess_hidden_selector(cls,sel)) return class_respondsToSelector(class_getSuperclass(cls),sel);
    if (n48_is_ws()) {
        const char *name=sel_getName(sel), *type=class_getName(cls);
        // M68: preserve the installed WindowServer census, including its counts.
        if ((!strcmp(type,"N48CommandBuffer") && !strcmp(name,"parallelRenderCommandEncoderWithDescriptor:")) ||
            (!strcmp(type,"Navi48Device") && (!strcmp(name,"newBinaryArchiveWithDescriptor:error:") ||
             !strcmp(name,"newIOCommandQueueWithDescriptor:error:") || !strcmp(name,"newIOFileHandleWithURL:error:") ||
             !strcmp(name,"newIOHandleWithURL:error:") || !strcmp(name,"newIOFileHandleWithURL:compressionMethod:error:") ||
             !strcmp(name,"newIOHandleWithURL:compressionMethod:error:") ||
             !strcmp(name,"newArgumentEncoderWithArguments:"))))   // Metal 295
            return class_respondsToSelector(class_getSuperclass(cls),sel);
        if ((!strcmp(type,"N48RenderEncoder") &&
            (!strcmp(name,"drawPrimitives:indirectBuffer:indirectBufferOffset:") ||
             !strcmp(name,"drawIndexedPrimitives:indexType:indexBuffer:indexBufferOffset:indirectBuffer:indirectBufferOffset:"))) ||
            (!strcmp(type,"N48ComputeEncoder") && !strcmp(name,"dispatchThreadgroupsWithIndirectBuffer:indirectBufferOffset:threadsPerThreadgroup:")))
            return class_respondsToSelector(class_getSuperclass(cls),sel); // installed M58 had no local implementation
    }
    return class_respondsToSelector(cls,sel);
}
void n48_indirect_entries(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        n48_DrawIndirect=(PFN_vkCmdDrawIndirect)vkGetDeviceProcAddr(N48R.dev,"vkCmdDrawIndirect");
        n48_DrawIndexedIndirect=(PFN_vkCmdDrawIndexedIndirect)vkGetDeviceProcAddr(N48R.dev,"vkCmdDrawIndexedIndirect");
        n48_DispatchIndirect=(PFN_vkCmdDispatchIndirect)vkGetDeviceProcAddr(N48R.dev,"vkCmdDispatchIndirect");
    });
}
BOOL n48_indirect_buffer(N48CommandBuffer *cb, id buffer, NSUInteger offset, unsigned kind) {
    if (![buffer isKindOfClass:[N48Buffer class]] || [buffer device]!=[cb device] ||
        !n48i_bounds([buffer length],offset,kind)) {
        [cb n48Fail:@"indirect arguments require this device's buffer, a 4-byte aligned offset, and a complete bounded structure"]; return NO;
    }
    if (n48_is_ws()) { [cb n48Fail:@"indirect commands unavailable in WindowServer: its buffers retain the installed usage flags"]; return NO; }
    [cb n48Retain:buffer];
    n48_indirect_entries();
    return YES;
}
VkPrimitiveTopology n48_topo(MTLPrimitiveType t) {
    switch (t) { case MTLPrimitiveTypePoint: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST; case MTLPrimitiveTypeLine: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        case MTLPrimitiveTypeLineStrip: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; case MTLPrimitiveTypeTriangleStrip: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; }
}
// fetch = YES (11e-2): framebuffer-fetch shape. Every colour attachment i is also input attachment i (layout GENERAL for both, as Vulkan requires when
// one attachment is read and written in the same subpass), and a framebuffer-local self-dependency lets the encoder put a barrier between draws so a
// draw reads what earlier draws wrote (Metal ordering between draws). Within one draw, overlapping primitives are NOT ordered (no
// rasterization_order_attachment_access on this RADV).
VkRenderPass n48_mk_rp(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch) {
    VkAttachmentReference refs[8], ins[8], dref = { na, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };   // bundle 10: nd = 1: ads[na] is the depth/stencil attachment
    for (uint32_t i = 0; i < na; i++) { refs[i] = (VkAttachmentReference){ i, fetch ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL }; ins[i] = (VkAttachmentReference){ i, VK_IMAGE_LAYOUT_GENERAL }; }
    VkSubpassDescription sp = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = na, .pColorAttachments = refs,
        .inputAttachmentCount = fetch ? na : 0, .pInputAttachments = fetch ? ins : NULL, .pDepthStencilAttachment = nd ? &dref : NULL };
    VkSubpassDependency deps[3] = {
        { .srcSubpass = VK_SUBPASS_EXTERNAL, .dstSubpass = 0, .srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, .dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
          .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT },
        { .srcSubpass = 0, .dstSubpass = VK_SUBPASS_EXTERNAL, .srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, .dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
          .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT },
        { .srcSubpass = 0, .dstSubpass = 0, .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          .dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT } };
    // deps[0] = external in, deps[1] = external out, deps[2] = the fetch self-dependency (only declared for a fetch pass)
    VkRenderPassCreateInfo rpc = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = na + nd, .pAttachments = ads, .subpassCount = 1,
        .pSubpasses = &sp, .dependencyCount = fetch ? 3 : 2, .pDependencies = deps };
    VkRenderPass rp = VK_NULL_HANDLE; VkResult r = vkCreateRenderPass(N48R.dev, &rpc, NULL, &rp);
    if (r != VK_SUCCESS) { N48LOG("render pass: vkCreateRenderPass = %d", r); return VK_NULL_HANDLE; }
    return rp;
}
// P5b: n48_mk_rp through the device-wide render-pass cache. *cached = YES: the pass belongs to the cache for the life of the device (the caller must NOT destroy it and hands VK_NULL_HANDLE
// to keepRenderPass:). OFF, or the cache is full: exactly n48_mk_rp (the caller owns the pass as before).
VkRenderPass n48_mk_rp_c(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch, BOOL *cached) {
    *cached = NO;
    if (!N48DO.on || na + nd > 8) return n48_mk_rp(ads, na, nd, fetch);   // bundle 10: the key counts every attachment; 8 colour + depth is not cached
    n48dc_rpkey k; memset(&k, 0, sizeof k); k.na = na + nd; k.fetch = (fetch ? 1u : 0u) | (nd << 1);   // nd == 0: exactly the old key
    for (uint32_t i = 0; i < na + nd; i++)
        k.a[i] = (n48dc_att){ (uint32_t)ads[i].format, (uint32_t)ads[i].samples, (uint32_t)ads[i].loadOp, (uint32_t)ads[i].storeOp, (uint32_t)ads[i].stencilLoadOp,
                              (uint32_t)ads[i].stencilStoreOp, (uint32_t)ads[i].initialLayout, (uint32_t)ads[i].finalLayout };
    uint64_t h;
    pthread_mutex_lock(&N48DO.mu); h = n48dc_rp_find(N48DO.rp, &k); pthread_mutex_unlock(&N48DO.mu);
    if (h) { atomic_fetch_add(&N48DO.rpHits, 1); *cached = YES; return (VkRenderPass)(uintptr_t)h; }
    VkRenderPass rp = n48_mk_rp(ads, na, nd, fetch); if (!rp) return VK_NULL_HANDLE;
    pthread_mutex_lock(&N48DO.mu);
    h = n48dc_rp_find(N48DO.rp, &k);   // another thread may have entered the same key meanwhile
    if (!h && n48dc_rp_add(N48DO.rp, &k, (uint64_t)(uintptr_t)rp)) { pthread_mutex_unlock(&N48DO.mu); atomic_fetch_add(&N48DO.rpCreated, 1); *cached = YES; return rp; }
    pthread_mutex_unlock(&N48DO.mu);
    if (h) { vkDestroyRenderPass(N48R.dev, rp, NULL); atomic_fetch_add(&N48DO.rpHits, 1); *cached = YES; return (VkRenderPass)(uintptr_t)h; }
    atomic_fetch_add(&N48DO.rpUncached, 1);
    return rp;
}

// ---- Metal 146: frame dump (a debugging aid for "the game is black": see what every render pass produced without seeing the screen) ----
// While /private/tmp/n48m-framedump exists (applications only; looked at twice a second), the colour attachments of the next 400 render
// passes of the process are each scaled to at most 320 pixels wide into an RGBA16Float image, copied to a buffer and written, when the
// command buffer completes, to /private/var/tmp/n48m-frames/<pid>/pNNNNN-aK-<w>x<h>-pf<format>-<dw>x<dh>.raw (half floats, RGBA, top row
// first), with one line per dump in index.txt (command buffer, encoder label, texture, min / max / mean of every channel). Touch the file
// again for another 400. Integer, multisample, 3D and depth attachments are skipped. Nothing here runs without the file.
// Frames folder <root>/<pid> for the frame dump, pixel probe and pass timing (n48_rootflag.h): a sticky root owned by root or the caller,
// a per-process folder 0700 owned by the caller; ours with the wrong mode is repaired without following links. 0 = not usable: nothing is armed.
static int n48_frames_dir(const char *root, char *dir, size_t n) {
    const uint32_t me = (uint32_t)geteuid();
    (void)mkdir(root, N48RF_FRAMES_ROOT_MODE);
    struct stat rs; memset(&rs, 0, sizeof rs); int rrc = lstat(root, &rs);
    if (rrc == 0 && S_ISDIR(rs.st_mode) && (uint32_t)rs.st_uid == me && (rs.st_mode & 07777u) != N48RF_FRAMES_ROOT_MODE) {
        (void)fchmodat(AT_FDCWD, root, N48RF_FRAMES_ROOT_MODE, AT_SYMLINK_NOFOLLOW); rrc = lstat(root, &rs);
    }
    if (!n48rf_frames_root_ok(rrc, S_ISDIR(rs.st_mode), S_ISLNK(rs.st_mode), (uint32_t)rs.st_uid, (uint32_t)rs.st_mode, me)) {
        N48_ONCE("frames: %s is not usable (lstat rc %d, owner %u, mode %o, caller %u): nothing dumped", root, rrc, (unsigned)rs.st_uid, (unsigned)(rs.st_mode & 07777), (unsigned)me);
        return 0;
    }
    const int w = snprintf(dir, n, "%s/%d", root, (int)getpid());
    if (w <= 0 || (size_t)w >= n) return 0;
    (void)mkdir(dir, 0700);
    struct stat st; memset(&st, 0, sizeof st); int rc = lstat(dir, &st);
    if (rc == 0 && S_ISDIR(st.st_mode) && (uint32_t)st.st_uid == me && (st.st_mode & 0077u)) { (void)fchmodat(AT_FDCWD, dir, 0700, AT_SYMLINK_NOFOLLOW); rc = lstat(dir, &st); }
    if (!n48rf_frames_sub_ok(rc, S_ISDIR(st.st_mode), S_ISLNK(st.st_mode), (uint32_t)st.st_uid, (uint32_t)st.st_mode, me)) {
        N48_ONCE("frames: %s is not usable (lstat rc %d, owner %u, mode %o, caller %u): nothing dumped", dir, rc, (unsigned)st.st_uid, (unsigned)(st.st_mode & 07777), (unsigned)me);
        return 0;
    }
    return 1;
}
static _Atomic int n48fd_left;
static _Atomic uint64_t n48fd_next, n48fd_stamp;
static _Atomic uint32_t n48fd_seq;
BOOL n48fd_on(void) {
    if (n48_is_ws()) return NO;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&n48fd_next);
    if (now >= nx && atomic_compare_exchange_strong(&n48fd_next, &nx, now + 500000000ull)) {
        struct stat st;
        if (n48rf_stat(N48_FD_FLAG, &st) == 0) {   // root-made file only (n48_rootflag.h)
            const uint64_t stamp = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ull + (uint64_t)st.st_mtimespec.tv_nsec + 1ull;
            if (atomic_exchange(&n48fd_stamp, stamp) != stamp) {
                char dir[96];
                if (n48_frames_dir("/private/var/tmp/n48m-frames", dir, sizeof dir)) { atomic_store(&n48fd_left, 2400); N48LOG("frame dump: armed for 2400 textures -> %s", dir); }
            }
        } else { atomic_store(&n48fd_stamp, 0); atomic_store(&n48fd_left, 0); }
    }
    return atomic_load(&n48fd_left) > 0;
}
// ---- the draw list (N48_DL_FLAG) ----
_Atomic int n48dl_live;
static pthread_mutex_t n48dl_mu = PTHREAD_MUTEX_INITIALIZER;
static FILE *n48dl_f; static uint64_t n48dl_end, n48dl_stamp, n48dl_bytes; static _Atomic uint64_t n48dl_next;
void n48dl_poll(void) {   // called when an encoder ends
    if (n48_is_ws()) return;
    const uint64_t now = n48_now();
    if (atomic_load(&n48dl_live)) {
        pthread_mutex_lock(&n48dl_mu);
        if (n48dl_f && (now > n48dl_end || n48dl_bytes > 48000000ull)) { atomic_store(&n48dl_live, 0); fprintf(n48dl_f, "== end\n"); fclose(n48dl_f); n48dl_f = NULL; N48LOG("draw list: written (%llu bytes)", (unsigned long long)n48dl_bytes); }
        pthread_mutex_unlock(&n48dl_mu);
        return;
    }
    uint64_t nx = atomic_load(&n48dl_next);
    if (now < nx || !atomic_compare_exchange_strong(&n48dl_next, &nx, now + 500000000ull)) return;
    struct stat st; if (n48rf_stat(N48_DL_FLAG, &st) != 0) return;
    const uint64_t stamp = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ull + (uint64_t)st.st_mtimespec.tv_nsec + 1ull;
    pthread_mutex_lock(&n48dl_mu);
    if (n48dl_stamp != stamp && !n48dl_f) {
        n48dl_stamp = stamp; char dir[96], path[128];
        if (n48_frames_dir("/private/var/tmp/n48m-frames", dir, sizeof dir)) {
            snprintf(path, sizeof path, "%s/drawlog.txt", dir);
            const int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
            n48dl_f = fd >= 0 ? fdopen(fd, "a") : NULL;
            if (n48dl_f) { setvbuf(n48dl_f, NULL, _IOFBF, 4u << 20); n48dl_bytes = 0; n48dl_end = n48_now() + 60000000ull; fprintf(n48dl_f, "== begin %llu\n", (unsigned long long)now); atomic_store(&n48dl_live, 1); N48LOG("draw list: 60 ms -> %s", path); }
            else if (fd >= 0) close(fd);
        }
    }
    pthread_mutex_unlock(&n48dl_mu);
}
void n48dl_put(const char *fmt, ...) {
    pthread_mutex_lock(&n48dl_mu);
    if (n48dl_f) { va_list a; va_start(a, fmt); const int k = vfprintf(n48dl_f, fmt, a); va_end(a); if (k > 0) n48dl_bytes += (uint64_t)k; }
    pthread_mutex_unlock(&n48dl_mu);
}
void n48dl_tex(char *o, size_t n, char k, int i, N48Texture *t) {   // appended to o: kind+slot = image (view level, slice) : format : size
    const size_t u = strlen(o); if (!t || u + 1 >= n) return;
    snprintf(o + u, n - u, " %c%d=%05lx(%u,%u):%lu:%lux%lu%s", k, i, (unsigned long)(((uintptr_t)[t n48Base] >> 4) & 0xfffff), [t n48ViewLevel], [t n48ViewSlice], (unsigned long)[t pixelFormat], (unsigned long)t.width, (unsigned long)t.height,
        [t textureType] == MTLTextureType2D ? "" : [t textureType] == MTLTextureType3D ? "/3D" : [t textureType] == MTLTextureTypeTextureBuffer ? "/B" : [t textureType] == MTLTextureType2DMultisample ? "/MS" : "/A");
}
float n48fd_half(uint16_t h) {   // IEEE half -> float
    const uint32_t s = (uint32_t)(h >> 15) << 31, e = (h >> 10) & 31u, m = h & 1023u; uint32_t u;
    if (e == 0) { if (!m) u = s; else { int k = 0; uint32_t mm = m; while (!(mm & 1024u)) { mm <<= 1; k++; } u = s | ((uint32_t)(113 - k) << 23) | ((mm & 1023u) << 13); } }
    else if (e == 31) u = s | 0x7f800000u | (m << 13); else u = s | ((e + 112u) << 23) | (m << 13);
    float f; memcpy(&f, &u, 4); return f;
}
// The pixel probe (n48pb_on below) uses the same dump with a crop rectangle (fractions of the texture: x, y, w, h) at up to 512
// pixels wide, its own budget, and block-compressed sources (blitted, so decoded) when the format can be a blit source.
static _Atomic int n48pb_left;
static _Atomic uint32_t n48pb_maxw;
void n48fd_dump(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label) { n48fd_dump_x(cb, src, level, slice, kind, att, label, NULL, NO); }
void n48fd_dump_x(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label, const float *crop, BOOL probe) {   // kind: a = colour attachment, f = fragment texture (input), c = texture bound to a compute encoder
    // A 3D texture is dumped one depth slice at a time (`slice` is then the z of the slice; the fog volume of Rise of the Tomb Raider held NaNs nobody could see)
    const BOOL is3 = src && [src textureType] == MTLTextureType3D;
    if (!src || [src n48Aspects] != VK_IMAGE_ASPECT_COLOR_BIT || [src n48Samples] > 1 || ([src n48FmtFlags] & (N48F_INT | (probe ? 0u : N48F_BC))) || level >= [src n48Levels]) return;
    if ([src n48FmtFlags] & N48F_BC) { VkFormatProperties fp = {0}; if (vkGetPhysicalDeviceFormatProperties) vkGetPhysicalDeviceFormatProperties(N48R.pd, [src vkFormat], &fp); if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT)) return; }
    if (is3 && slice >= MAX((NSUInteger)1, src.depth >> level)) return;
    if (probe) { if (atomic_fetch_sub(&n48pb_left, 1) <= 0) { atomic_store(&n48pb_left, 0); return; } }
    else if (atomic_fetch_sub(&n48fd_left, 1) <= 0) { atomic_store(&n48fd_left, 0); return; }
    const uint32_t sw = (uint32_t)MAX((NSUInteger)1, src.width >> level), sh = (uint32_t)MAX((NSUInteger)1, src.height >> level);
    uint32_t cx = 0, cy = 0, cw = sw, chh = sh;   // the source rectangle
    if (crop) { cx = (uint32_t)(crop[0] * (float)sw); cy = (uint32_t)(crop[1] * (float)sh); if (cx >= sw) cx = sw - 1u; if (cy >= sh) cy = sh - 1u;
                cw = (uint32_t)(crop[2] * (float)sw); chh = (uint32_t)(crop[3] * (float)sh); if (cw < 1u) cw = 1u; if (chh < 1u) chh = 1u; if (cx + cw > sw) cw = sw - cx; if (cy + chh > sh) chh = sh - cy; }
    const uint32_t lim = probe ? atomic_load(&n48pb_maxw) : 320u;
    const uint32_t dw = cw < lim ? cw : lim, dh = (uint32_t)MAX(1ull, (unsigned long long)chh * dw / cw);
    id dev = [cb device];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:dw height:dh mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; d.storageMode = MTLStorageModePrivate;
    N48Texture *tmp = (N48Texture *)[dev newTextureWithDescriptor:d]; N48Buffer *buf = (N48Buffer *)[dev newBufferWithLength:(NSUInteger)dw * dh * 8u options:MTLResourceStorageModeShared];
    if (![tmp isKindOfClass:[N48Texture class]] || ![buf isKindOfClass:[N48Buffer class]]) return;
    [cb n48Retain:src]; [cb n48Retain:tmp]; [cb n48Retain:buf];
    VkCommandBuffer cmd = [cb vk]; const VkImageLayout was = [src layout];
    n48_tex_to(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); n48_tex_to(cmd, tmp, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit bl = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, level + [src n48ViewLevel], is3 ? 0u : slice + [src n48ViewSlice], 1 }, .srcOffsets = { { (int32_t)cx, (int32_t)cy, is3 ? (int32_t)slice : 0 }, { (int32_t)(cx + cw), (int32_t)(cy + chh), is3 ? (int32_t)slice + 1 : 1 } },
                       .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstOffsets = { { 0, 0, 0 }, { (int32_t)dw, (int32_t)dh, 1 } } };
    vkCmdBlitImage(cmd, [src vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [tmp vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_NEAREST);
    n48_tex_to(cmd, tmp, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { dw, dh, 1 } };
    vkCmdCopyImageToBuffer(cmd, [tmp vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [buf vkBuffer], 1, &bic);
    if ((is3 || probe) && was != VK_IMAGE_LAYOUT_UNDEFINED) n48_tex_to(cmd, src, was);   // dumped between two dispatches / draws: it goes back to the layout its bindings expect
    n48_full_barrier(cmd);
    const uint32_t seq = atomic_fetch_add(&n48fd_seq, 1); const unsigned long pf = (unsigned long)[src pixelFormat]; const int pid = (int)getpid();
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        (void)done; char path[192];
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/p%05u-%c%d-%ux%u-pf%lu-%ux%u.raw", pid, seq, kind, att, sw, sh, pf, dw, dh);
        const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { (void)write(fd, [buf contents], (size_t)dw * dh * 8u); close(fd); }
        // one line per dump in index.txt: where it came from and what is in it (min / max / mean of every channel, NaN / Inf counts)
        const uint16_t *h = (const uint16_t *)[buf contents]; float mn[4] = { 1e30f, 1e30f, 1e30f, 1e30f }, mx[4] = { -1e30f, -1e30f, -1e30f, -1e30f }; double sm[4] = { 0, 0, 0, 0 }; unsigned bad = 0;
        const size_t np = (size_t)dw * dh;
        for (size_t k = 0; k < np; k++) for (int c = 0; c < 4; c++) { const float v = n48fd_half(h[k * 4 + c]); if (!(v == v) || v > 6.5e4f || v < -6.5e4f) { bad++; continue; } if (v < mn[c]) mn[c] = v; if (v > mx[c]) mx[c] = v; sm[c] += v; }
        char line[512];
        const int ln = snprintf(line, sizeof line, "p%05u cb=%p label=%s att=%c%d tex=%p %ux%u pf=%lu level=%u slice=%u | min %.4g %.4g %.4g %.4g | max %.4g %.4g %.4g %.4g | mean %.4g %.4g %.4g %.4g | nan/inf %u\n",
            seq, (__bridge void *)done, label.UTF8String ?: "-", kind, att, (__bridge void *)src, sw, sh, pf, level, slice, mn[0], mn[1], mn[2], mn[3], mx[0], mx[1], mx[2], mx[3],
            sm[0] / (double)np, sm[1] / (double)np, sm[2] / (double)np, sm[3] / (double)np, bad);
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/index.txt", pid);
        const int fi = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
static _Atomic uint64_t n48pb_next, n48pb_stamp;
float n48pb_rc[4];
char n48pb_fs[64];
BOOL n48pb_on(void) {
    if (n48_is_ws()) return NO;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&n48pb_next);
    if (now >= nx && atomic_compare_exchange_strong(&n48pb_next, &nx, now + 500000000ull)) {
        struct stat st;
        if (n48rf_stat(N48_PB_FLAG, &st) == 0) {   // root-made file only (n48_rootflag.h)
            const uint64_t stamp = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ull + (uint64_t)st.st_mtimespec.tv_nsec + 1ull;
            if (atomic_exchange(&n48pb_stamp, stamp) != stamp) {
                char b[160] = ""; const int fd = open(N48_PB_FLAG, O_RDONLY | O_NOFOLLOW | O_CLOEXEC); if (fd >= 0) { const ssize_t n = read(fd, b, sizeof b - 1); if (n > 0) b[n] = 0; close(fd); }
                float r[4] = { 0, 0, 1, 1 }; char fs[64] = ""; unsigned mw = 256;
                const int got = sscanf(b, "%f %f %f %f %63s %u", &r[0], &r[1], &r[2], &r[3], fs, &mw);
                if (fs[0] == '-') fs[0] = 0;
                atomic_store(&n48pb_maxw, mw < 16u ? 16u : mw > 2048u ? 2048u : mw);
                if (got >= 4 && r[0] >= 0 && r[1] >= 0 && r[2] > 0 && r[3] > 0 && r[0] < 1 && r[1] < 1) {
                    memcpy(n48pb_rc, r, sizeof r); memcpy(n48pb_fs, fs, sizeof fs);
                    char dir[96];
                    if (n48_frames_dir("/private/var/tmp/n48m-frames", dir, sizeof dir)) { atomic_store(&n48pb_left, 1600); N48LOG("pixel probe: armed for 1600 dumps of %.3f,%.3f %.3fx%.3f%s%s -> %s", (double)r[0], (double)r[1], (double)r[2], (double)r[3], fs[0] ? ", fragment prefix " : "", fs, dir); }
                } else N48LOG("pixel probe: %s needs \"x y w h [fragment-prefix]\" (fractions)", N48_PB_FLAG);
            }
        } else { atomic_store(&n48pb_stamp, 0); atomic_store(&n48pb_left, 0); }
    }
    return atomic_load(&n48pb_left) > 0;
}
// The pixel probe also saves DEPTH textures bound to a selected draw (a shadow map cannot be blitted into a colour image): level 0,
// slice 0, copied as it is (at most 4096 x 4096) into p<seq>-t<slot>-<w>x<h>-pf<format>-<w>x<h>.d16 (16-bit unsigned) or .d32 (floats).
void n48pb_depthdump(N48CommandBuffer *cb, N48Texture *src, int idx, NSString *label) {
    if (!src || !([src n48Aspects] & VK_IMAGE_ASPECT_DEPTH_BIT) || [src n48Samples] > 1) return;
    const VkFormat vf = [src vkFormat]; const BOOL d16 = vf == VK_FORMAT_D16_UNORM; const BOOL d32 = vf == VK_FORMAT_D32_SFLOAT || vf == VK_FORMAT_D32_SFLOAT_S8_UINT;
    if (!d16 && !d32) return;
    const uint32_t w = (uint32_t)MIN(src.width, (NSUInteger)4096), h = (uint32_t)MIN(src.height, (NSUInteger)4096); const NSUInteger n = (NSUInteger)w * h * (d16 ? 2u : 4u);
    if (atomic_fetch_sub(&n48pb_left, 1) <= 0) { atomic_store(&n48pb_left, 0); return; }
    N48Buffer *tmp = (N48Buffer *)[[cb device] newBufferWithLength:n options:MTLResourceStorageModeShared];
    if (![tmp isKindOfClass:[N48Buffer class]]) return;
    [cb n48Retain:src]; [cb n48Retain:tmp];
    VkCommandBuffer cmd = [cb vk]; const VkImageLayout was = [src layout];
    n48_tex_to(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, [src n48ViewLevel], [src n48ViewSlice], 1 }, .imageExtent = { w, h, 1 } };
    vkCmdCopyImageToBuffer(cmd, [src vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [tmp vkBuffer], 1, &bic);
    if (was != VK_IMAGE_LAYOUT_UNDEFINED) n48_tex_to(cmd, src, was);
    const uint32_t seq = atomic_fetch_add(&n48fd_seq, 1); const int pid = (int)getpid(); const unsigned long pf = (unsigned long)[src pixelFormat];
    const unsigned long sw = (unsigned long)src.width, sh = (unsigned long)src.height;
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        char path[192]; snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/p%05u-t%d-%lux%lu-pf%lu-%ux%u.%s", pid, seq, idx, sw, sh, pf, w, h, d16 ? "d16" : "d32");
        const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { (void)write(fd, [tmp contents], (size_t)n); close(fd); }
        char line[512];
        const int ln = snprintf(line, sizeof line, "p%05u cb=%p label=%s depth=t%d tex=%p %lux%lu pf=%lu dumped=%ux%u\n", seq, (__bridge void *)done, label.UTF8String ?: "-", idx, (__bridge void *)src, sw, sh, pf, w, h);
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/index.txt", pid);
        const int fi = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
// The pixel probe also saves the buffers bound to a selected draw (what the GPU sees at that point of the command buffer: a
// GPU copy of up to 64 KiB from the bound offset), as p<seq>-<v|f>b<slot>.bin, with one "buf=" line in index.txt (length, bound offset,
// storage mode). Found necessary for Rise of the Tomb Raider's layer weights, which live in a per-bone row of a vertex buffer.
void n48pb_bufdump(N48CommandBuffer *cb, N48Buffer *src, NSUInteger off, char stage, int idx, NSString *label) {
    if (!src || ![src isKindOfClass:[N48Buffer class]]) return;
    const NSUInteger len = [src length]; if (off >= len) return;
    if (atomic_fetch_sub(&n48pb_left, 1) <= 0) { atomic_store(&n48pb_left, 0); return; }
    const NSUInteger n = MIN(len - off, (NSUInteger)65536);
    N48Buffer *tmp = (N48Buffer *)[[cb device] newBufferWithLength:n options:MTLResourceStorageModeShared];
    if (![tmp isKindOfClass:[N48Buffer class]]) return;
    [cb n48Retain:src]; [cb n48Retain:tmp];
    const VkBufferCopy r = { .srcOffset = off, .dstOffset = 0, .size = n };
    vkCmdCopyBuffer([cb vk], [src vkBuffer], [tmp vkBuffer], 1, &r);
    const uint32_t seq = atomic_fetch_add(&n48fd_seq, 1); const int pid = (int)getpid(); const unsigned long sm = (unsigned long)[src storageMode];
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        char path[192]; snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/p%05u-%cb%d.bin", pid, seq, stage, idx);
        const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { (void)write(fd, [tmp contents], (size_t)n); close(fd); }
        char line[512];
        const int ln = snprintf(line, sizeof line, "p%05u cb=%p label=%s buf=%cb%d ptr=%p length=%lu offset=%lu storage=%lu dumped=%lu\n", seq, (__bridge void *)done, label.UTF8String ?: "-", stage, idx,
            (__bridge void *)src, (unsigned long)len, (unsigned long)off, sm, (unsigned long)n);
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/index.txt", pid);
        const int fi = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
static _Atomic int n48pt_left;
static _Atomic uint64_t n48pt_next, n48pt_stamp;
static _Atomic uint32_t n48pt_q;
static VkQueryPool n48pt_pool;
static PFN_vkCmdWriteTimestamp n48pt_wts;
static _Atomic int n48pt_state;   // 0 not tried, 1 ready, -1 unavailable
// WindowServer too, with its OWN switch file /private/tmp/n48m-passtime-ws (arming applications does not arm it).
// A sandboxed process (a Chromium GPU process: Edge, Chrome, Electron) may not see /private/tmp or write /private/var/tmp: it also looks
// for <its temporary folder>/n48m-passtime and writes to <its temporary folder>/n48m-frames/<pid>/passtime.txt when the first folder fails.
static char n48pt_out[512];
static void n48pt_pick_dir(void) {
    char dir[400]; n48pt_out[0] = 0;
    if (n48_frames_dir("/private/var/tmp/n48m-frames", dir, sizeof dir)) {
        snprintf(n48pt_out, sizeof n48pt_out, "%s/passtime.txt", dir);
        int fd = open(n48pt_out, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) { close(fd); return; }
        n48pt_out[0] = 0;
    }
    char td[300]; td[0] = 0;
    if (confstr(_CS_DARWIN_USER_TEMP_DIR, td, sizeof td) == 0 || !td[0]) return;
    char root[340]; snprintf(root, sizeof root, "%sn48m-frames", td);
    if (n48_frames_dir(root, dir, sizeof dir)) snprintf(n48pt_out, sizeof n48pt_out, "%s/passtime.txt", dir);
}
static int n48pt_flag_stat(struct stat *st) {
    if (n48_is_ws()) return n48rf_stat("/private/tmp/n48m-passtime-ws", st);   // root-made file only
    if (n48rf_stat(N48_PT_FLAG, st) == 0) return 0;   // root-made file only; the per-user temporary folder below is the user's own
    char td[300], p[400]; td[0] = 0;
    if (confstr(_CS_DARWIN_USER_TEMP_DIR, td, sizeof td) == 0 || !td[0]) return -1;
    snprintf(p, sizeof p, "%sn48m-passtime", td); return stat(p, st);
}
static BOOL n48pt_on(void) {
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&n48pt_next);
    if (now >= nx && atomic_compare_exchange_strong(&n48pt_next, &nx, now + 500000000ull)) {
        struct stat st;
        if (n48pt_flag_stat(&st) == 0) {
            const uint64_t stamp = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ull + (uint64_t)st.st_mtimespec.tv_nsec + 1ull;
            if (atomic_exchange(&n48pt_stamp, stamp) != stamp) {
                if (atomic_load(&n48pt_state) == 0) {
                    n48pt_wts = vkGetDeviceProcAddr ? (PFN_vkCmdWriteTimestamp)vkGetDeviceProcAddr(N48R.dev, "vkCmdWriteTimestamp") : NULL;
                    VkQueryPoolCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = N48PT_Q };
                    VkResult r = (n48pt_wts && N48R.occOK) ? vkCreateQueryPool(N48R.dev, &qi, NULL, &n48pt_pool) : VK_ERROR_FEATURE_NOT_PRESENT;
                    atomic_store(&n48pt_state, r == VK_SUCCESS ? 1 : -1);
                    N48LOG("pass timing: %s (timestamp period %.3f ns, vkCmdWriteTimestamp %s, pool result %d)", r == VK_SUCCESS ? "ready" : "UNAVAILABLE", (double)N48R.lim.timestampPeriod, n48pt_wts ? "present" : "missing", r);
                }
                if (atomic_load(&n48pt_state) == 1) {
                    n48pt_pick_dir();
                    atomic_store(&n48pt_q, 0); atomic_store(&n48pt_left, N48PT_PASSES); N48LOG("pass timing: armed for %d passes -> %s", N48PT_PASSES, n48pt_out);
                }
            }
        } else { atomic_store(&n48pt_stamp, 0); atomic_store(&n48pt_left, 0); }
    }
    return atomic_load(&n48pt_left) > 0;
}
// The begin mark of a pass: two fresh queries, the first one written here. Returns the first query's index, or N48PT_OFF.
uint32_t n48pt_begin(N48CommandBuffer *cb) {
    if (!n48pt_on() || [cb n48Error]) return N48PT_OFF;
    if (atomic_fetch_sub(&n48pt_left, 1) <= 0) { atomic_store(&n48pt_left, 0); return N48PT_OFF; }
    const uint32_t q = atomic_fetch_add(&n48pt_q, 2) % N48PT_Q; VkCommandBuffer cmd = [cb vk];
    vkCmdResetQueryPool(cmd, n48pt_pool, q, 2);
    n48pt_wts(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, n48pt_pool, q);
    return q;
}
// The end mark, and the line that is written when the command buffer has completed.
void n48pt_end(N48CommandBuffer *cb, uint32_t q, NSString *label) {
    if (q == N48PT_OFF || [cb n48Error]) return;
    n48pt_wts([cb vk], VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, n48pt_pool, q + 1);
    const int pid = (int)getpid(); double period = (double)N48R.lim.timestampPeriod;
    if (!(period > 0.0) || period > 1.0e6) period = 10.0;   // the winsys names no reference clock (period comes out infinite): AMD's GPU counter runs at 100 MHz; "ticks" is the raw value
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        uint64_t raw[4] = { 0, 0, 0, 0 };
        const VkResult r = vkGetQueryPoolResults(N48R.dev, n48pt_pool, q, 2, sizeof raw, raw, 2 * sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        char line[400]; int ln;
        if (r != VK_SUCCESS || !raw[1] || !raw[3]) ln = snprintf(line, sizeof line, "cb=%p UNAVAILABLE result=%d avail=%llu/%llu %s\n", (__bridge void *)done, r, raw[1], raw[3], label.UTF8String ?: "-");
        else ln = snprintf(line, sizeof line, "cb=%p ns=%.0f ticks=%llu start=%llu %s\n", (__bridge void *)done, (double)(raw[2] - raw[0]) * period, raw[2] - raw[0], raw[0], label.UTF8String ?: "-");
        (void)pid; const int fi = open(n48pt_out, O_WRONLY | O_CREAT | O_APPEND, 0644);   // The folder picked when it was armed
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
