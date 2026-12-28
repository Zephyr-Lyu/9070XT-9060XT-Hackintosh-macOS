//
//  Navi48ComputeBlit.m — MTLComputeCommandEncoder and MTLBlitCommandEncoder.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"
#include "n48_switchfile.h"

@implementation N48CLPad219
- (NSString *)name { return _n; }
- (NSUInteger)index { return _i; }
- (NSUInteger)type { return 0; }
- (NSUInteger)access { return 0; }
- (BOOL)isActive { return NO; }
- (BOOL)isUsed { return NO; }
- (NSUInteger)bufferDataSize { return 0; }
- (NSUInteger)arrayLength { return 1; }
- (id)dataTypeDescription { return nil; }
@end
// Marks the pipeline and puts the three placeholders in front of the reflection's arguments.
void n48cl219_mark(id dev, MTLComputePipelineDescriptor *d, id p, void *r) {
    if (!p || !n48cl219_mode(d)) return;
    objc_setAssociatedObject(p, &n48cl219_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    n48cl222_mark_seen();
    N48_ONCE("Metal 219: OpenCL-mode compute pipeline (%s): buffer indices 3.. map to 0..", [[d.computeFunction name] UTF8String] ?: "?");
    if (!r) return;
    MTLAutoreleasedComputePipelineReflection *rp = (MTLAutoreleasedComputePipelineReflection *)r;
    N48FnComputeReflection *c = [*rp isKindOfClass:[N48FnComputeReflection class]] ? (N48FnComputeReflection *)*rp : nil;
    if (!c) { c = [[N48FnComputeReflection alloc] init]; c->_a = @[]; c->_b = @[]; (void)dev; }
    NSMutableArray *a = [NSMutableArray arrayWithCapacity:c->_a.count + 3];
    static NSString *const names[3] = { @"__cl_info", @"__cl_printf", @"__cl_image_types" };
    for (NSUInteger k = 0; k < 3; k++) { N48CLPad219 *x = [N48CLPad219 new]; x->_n = names[k]; x->_i = k; [a addObject:x]; }
    [a addObjectsFromArray:c->_a ?: @[]];
    c->_a = a; *rp = c;
}

const char n48_m101_descriptor_key;   // Defined (tentatively) again in n48_m4dispatch101.inc

// ---- Write-hazard-tracked compute barriers + the 8-set descriptor ring (n48_computehazard.h, n48_drawcache.h (D)) ----
_Static_assert(N48CH_STAGE_COMPUTE_SHADER == VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT && N48CH_STAGE_DRAW_INDIRECT == VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, "n48_computehazard.h stage values");
_Static_assert(N48CH_ACCESS_SHADER_READ == VK_ACCESS_SHADER_READ_BIT && N48CH_ACCESS_SHADER_WRITE == VK_ACCESS_SHADER_WRITE_BIT && N48CH_ACCESS_INDIRECT_COMMAND_READ == VK_ACCESS_INDIRECT_COMMAND_READ_BIT, "n48_computehazard.h access values");
N48_SHARED BOOL n48_rt_special(const void *, const void *);   // n48_rt_impl.inc (Metal 72): a binding n48_rt_fill writes itself
// /private/tmp/n48m-fullcbarrier: every dispatch is followed by n48_full_barrier again and no descriptor set is re-used (the behaviour up to
// Metal 292). Counts only when root made it (n48_switch_open_root: a regular file owned by root); read once per process.
static BOOL n48ch_full_switch(void) {
    static _Atomic int v = -1;
    int x = atomic_load_explicit(&v, memory_order_relaxed);
    if (x < 0) {
        int fd = n48_switch_open_root("/private/tmp/n48m-fullcbarrier");
        x = fd >= 0 ? 1 : 0;
        if (fd >= 0) close(fd);
        else if ((fd = n48_switch_open("/private/tmp/n48m-fullcbarrier")) >= 0) { close(fd); N48LOG("Metal 293: /private/tmp/n48m-fullcbarrier is not owned by root: ignored (sudo touch it)"); }
        atomic_store_explicit(&v, x, memory_order_relaxed);
        N48LOG("Metal 293: compute barriers %s", x ? "FULL after every dispatch (/private/tmp/n48m-fullcbarrier)" : "tracked: a compute barrier only before a dispatch with a RAW / WAR / WAW hazard");
    }
    return x == 1;
}
// Why a dispatch takes the old path (full barrier before and after): bits of n48ch_scan.fallback.
enum { N48CH_FB_SWITCH = 1u, N48CH_FB_HEAP = 2u, N48CH_FB_M3USES = 4u, N48CH_FB_FD = 8u, N48CH_FB_SIN = 16u, N48CH_FB_MISALIGNED = 32u, N48CH_FB_UNTRACKED = 64u };
typedef struct {
    n48ch_access acc; uint64_t sig[N48CDC_MAXW]; uint32_t nsig; BOOL sigOver; unsigned fallback;
    VkDescriptorBufferInfo indexBuffers[3]; uint32_t indexCount;
    NSUInteger indexLengths[3];
} n48ch_scan;
// Only after n48MakeIndexPushLayout verified a contiguous storage-only layout.
// A miss must be side-effect free: an import or heap activation belongs to the
// normal scan, which may also need a real set and a signature for the ring.
static BOOL n48ch_index_scan(N48ComputePipelineState *pso, const N48StageState *st, n48ch_scan *sc, const N48IndexBatchPSO *plan) {
    const N48PB *pb = plan ? plan->bindings : [pso pb];
    sc->indexCount = plan ? 3 : [pso npb];
    n48ch_acc_begin(&sc->acc, false);
    for (uint32_t i = 0; i < sc->indexCount; ++i) {
        const uint32_t slot = pb[i].binding;
        const N48BufSlot sl = st->buf[slot];
        if (!sl.b || n48_rt_special(&pb[i], st)) return NO;
        VkBuffer b = plan ? [sl.b n48GLStableLength:&sc->indexLengths[i]] : [sl.b n48GLStableBuffer];
        if (!plan) sc->indexLengths[i] = [sl.b length];
        if (!b || !n48_index_span(sl.off, sc->indexLengths[i], N48R.lim.minStorageBufferOffsetAlignment,
                                  N48R.lim.maxStorageBufferRange)) return NO;
        sc->indexBuffers[i] = (VkDescriptorBufferInfo){ b, sl.off, VK_WHOLE_SIZE };
        n48ch_acc_add(&sc->acc, (uint64_t)(uintptr_t)b, plan ? slot == 1 : [pso n48BufWritable:slot]);
    }
    return YES;
}
static inline void n48_push_index(VkCommandBuffer cmd, VkPipelineLayout layout, const n48ch_scan *sc) {
    const VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstBinding = 3 - sc->indexCount, .descriptorCount = sc->indexCount,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = sc->indexBuffers };
    N48DO.glPush(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &w);
}
static inline void n48ch_sig(n48ch_scan *sc, uint64_t v) { if (sc->nsig >= N48CDC_MAXW) { sc->sigOver = YES; return; } sc->sig[sc->nsig++] = v; }
// The resource a texture's memory belongs to: every wrapper of one IOSurface is that surface, a texture over a buffer is that buffer
// (so a dispatch that writes the buffer and one that reads the texture are ordered), any other texture (and its views) its VkImage.
static uint64_t n48ch_tex_key(N48Texture *t) {
    if (!t) return 0;
    IOSurfaceRef s = [[t n48Base] n48UCSurface]; if (s) return (uint64_t)(uintptr_t)s;
    N48Buffer *hb = [t n48HostBuf]; if (hb) return (uint64_t)(uintptr_t)[hb vkBuffer];
    return (uint64_t)(uintptr_t)[t vkImage];
}
// One pass over exactly the slots n48FillSet / n48_each_tex read for this pipeline: the dispatch's accesses (hazard tracker), the
// descriptor-set signature (ring key), and the reasons it cannot be tracked. `indirect` (may be nil): the buffer the grid is read from.
static void n48ch_scan_dispatch(N48ComputePipelineState *pso, const N48StageState *st, N48Buffer *indirect, n48ch_scan *sc) {
    const N48PB *pb = [pso pb]; const uint32_t n = [pso npb];
    n48ch_acc_begin(&sc->acc, indirect != nil); sc->nsig = 0; sc->sigOver = NO; sc->fallback = 0;
    sc->indexCount = 0;
    const BOOL indexPush = !indirect && [pso n48IndexPushLayout] != VK_NULL_HANDLE;
    if (indirect) n48ch_acc_add(&sc->acc, (uint64_t)(uintptr_t)[indirect vkBuffer], false);   // read at DRAW_INDIRECT by vkCmdDispatchIndirect
    n48ch_sig(sc, (uint64_t)(uintptr_t)[pso layout]); n48ch_sig(sc, (uint64_t)(uintptr_t)[pso dsl]);
    if (n && pb[0].embedded_head) { sc->fallback |= N48CH_FB_UNTRACKED; sc->sigOver = YES; }   // argument-buffer resources (Metal 57)
    for (uint32_t i = 0; i < n; i++) {
        const N48PB *p = &pb[i];
        if (n48_rt_special(p, st)) { sc->fallback |= N48CH_FB_UNTRACKED; sc->sigOver = YES; continue; }   // acceleration structures / intersection tables
        if (p->embedded.kind) { sc->fallback |= N48CH_FB_UNTRACKED; sc->sigOver = YES; }
        n48ch_sig(sc, ((uint64_t)p->binding << 32) | ((uint64_t)(uint32_t)p->type << 8) | (p->count & 0xffu));
        switch (p->type) {
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER: case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER: {
            if (p->binding >= 31) { sc->fallback |= N48CH_FB_UNTRACKED; sc->sigOver = YES; break; }   // the Metal 52 address table (every bound buffer) or worse
            const NSUInteger align = p->type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ? N48R.lim.minUniformBufferOffsetAlignment : N48R.lim.minStorageBufferOffsetAlignment;
            for (uint32_t k = 0; k < p->count; k++) {
                const uint32_t slot = p->binding + k;
                if (slot >= 31 || !st->buf[slot].b) { n48ch_sig(sc, 0); n48ch_sig(sc, 0); n48ch_sig(sc, 0); continue; }   // the (never written) dummy buffer
                const N48BufSlot sl = st->buf[slot];
                const uint64_t vb = (uint64_t)(uintptr_t)[sl.b vkBuffer];
                if (align && sl.off % align) { sc->fallback |= N48CH_FB_MISALIGNED; sc->sigOver = YES; }   // n48FillSet records a GPU copy (+ write-back)
                n48ch_acc_add(&sc->acc, vb, [pso n48BufWritable:slot]);
                const NSUInteger len = [sl.b length];
                n48ch_sig(sc, vb); n48ch_sig(sc, (uint64_t)sl.off); n48ch_sig(sc, (uint64_t)len);
                // Use the very same handles as the hazard tracker. No dummy buffers,
                // aligned copies or partial binding lists may reach the push path.
                if (indexPush && vb && sl.off < len && len - sl.off <= N48R.lim.maxStorageBufferRange && sc->indexCount < 3)
                    sc->indexBuffers[sc->indexCount++] = (VkDescriptorBufferInfo){ (VkBuffer)(uintptr_t)vb, sl.off, VK_WHOLE_SIZE };
            }
            break; }
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            for (uint32_t k = 0; k < p->count; k++) {
                const uint32_t ix = p->binding - 32 + k;
                N48Texture *t = p->embedded.kind ? n48eb_object(st, p, k) : ((p->binding >= 32 && ix < 128) ? st->tex[ix] : nil);
                n48ch_sig(sc, (uint64_t)(uintptr_t)(__bridge void *)t);
                n48ch_sig(sc, t ? (uint64_t)(uintptr_t)[t vkView] : 0); n48ch_sig(sc, t ? (uint64_t)n48_m3_sample_layout(t) : 0);
                if (t) n48ch_acc_add(&sc->acc, n48ch_tex_key(t), false);
            }
            break;
        case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
            for (uint32_t k = 0; k < p->count; k++) {
                const uint32_t ix = p->binding - 480 + k;
                N48Texture *t = p->embedded.kind ? n48eb_object(st, p, k) : ((p->binding >= 480 && ix < 128) ? st->tex[ix] : nil);
                if (!t) sc->sigOver = YES;   // Metal 232 stand-in picks another bound storage texture dynamically
                n48ch_sig(sc, (uint64_t)(uintptr_t)(__bridge void *)t);
                n48ch_sig(sc, t ? (uint64_t)(uintptr_t)[t n48StorageView] : 0); n48ch_sig(sc, (uint64_t)VK_IMAGE_LAYOUT_GENERAL);
                if (t) n48ch_acc_add(&sc->acc, n48ch_tex_key(t), true);   // n48_each_tex: GENERAL = the shader may write it
            }
            break;
        case VK_DESCRIPTOR_TYPE_SAMPLER:
            n48ch_sig(sc, (uint64_t)(uintptr_t)p->stat);
            for (uint32_t k = 0; k < p->count; k++) {
                const uint32_t ix = p->binding - 160 + k;
                N48SamplerState *sm = p->embedded.kind ? n48eb_object(st, p, k) : ((p->binding >= 160 && ix < 16) ? st->smp[ix] : nil);
                n48ch_sig(sc, (!p->stat && sm) ? (uint64_t)(uintptr_t)[sm vkSampler] : 0);
            }
            break;
        default:   // texel buffers (the GL layer), input attachments, anything new: not tracked, never cached
            sc->fallback |= N48CH_FB_UNTRACKED; sc->sigOver = YES; break;
        }
    }
    if (sc->acc.over) sc->fallback |= N48CH_FB_UNTRACKED;
}
@interface N48ComputeEncoder ()
- (NSDictionary *)n48ComputeHazardStats;
- (unsigned)n48CHFallback;
- (VkDescriptorSet)n48CHSet:(const n48ch_scan *)sc;
- (void)n48CHPre:(const n48ch_scan *)sc cmd:(VkCommandBuffer)cmd;
- (void)n48CHPost:(BOOL)tracked cmd:(VkCommandBuffer)cmd;
@end
@implementation N48ComputeEncoder
- (instancetype)initWithCommandBuffer:(id)cb compute:(int)dummy {
    (void)dummy;
    self = [super initWithCommandBuffer:cb]; if (!self) return nil;
    _cb = cb; n48_rt_gpu_encoder(cb); [_cb n48M77BeginEncoder]; n48ctr_begin(self,cb,nil,1); N48LOGR("N48ComputeEncoder %p", (__bridge void *)self);
    _glBindings = N48DO.glBindings && atomic_load_explicit(&n48gl_live, memory_order_relaxed);
    _ptq = n48pt_begin(_cb) + 1u;
    n48ch_init(&_ch);   // every earlier encoder ended with n48_full_barrier: nothing is outstanding
    return self;
}
N48_DNR(N48ComputeEncoder)
// ---- Metal 293: write-hazard-tracked compute barriers (n48_computehazard.h) ----
- (NSDictionary *)n48ComputeHazardStats {
    return @{
        @"dispatches": @(_ch.dispatches),
        @"computeBarriers": @(_ch.computeBarriers),
        @"fullBarriers": @(_ch.fullBarriers),
        @"skipped": @(_ch.skipped),
        @"indexPushed": @(_indexPushed), @"indexFallback": @(_indexFallback),
    };
}
- (void)n48CHFlush {
    if (_batchN) [self n48FlushIndices];
    if (!n48ch_flush_needed(&_ch)) return;
    n48_full_barrier([_cb vk]); n48ch_reset(&_ch); _ch.fullBarriers++;
}
// Non-zero = this dispatch takes the old path (n48_full_barrier before and after it).
- (unsigned)n48CHFallback {
    unsigned f = 0;
    if (n48ch_full_switch()) f |= N48CH_FB_SWITCH;
    if ([_pso n48Heap]) f |= N48CH_FB_HEAP;          // Metal 52 bindless heap: any resource of the heap
    if (_m3Uses.count) f |= N48CH_FB_M3USES;         // useResource: resources reached through argument buffers / addresses
    if (n48fd_on()) f |= N48CH_FB_FD;                // frame dump: copies after every dispatch
    if (_sinGpu) f |= N48CH_FB_SIN;                  // a stage-in attribute was gathered by a GPU copy for this dispatch
    return f;
}
// The descriptor set for this dispatch: one of the 8 this encoder filled last when the signature is the same, else a fresh one.
- (VkDescriptorSet)n48CHSet:(const n48ch_scan *)sc {
    const BOOL cacheable = !sc->sigOver && !(sc->fallback & (N48CH_FB_SWITCH | N48CH_FB_MISALIGNED | N48CH_FB_UNTRACKED));
    if (cacheable) { const uint64_t hit = n48cdc_find(&_cdc, sc->sig, sc->nsig); if (hit) return (VkDescriptorSet)(uintptr_t)hit; }
    else _cdc.uncached++;
    VkDescriptorSet s = [_cb n48AllocSet:[_pso dsl]];
    if (!s || ![_cb n48FillSet:s bindings:[_pso pb] count:[_pso npb] state:&_st stage:"compute"]) return VK_NULL_HANDLE;
    if (cacheable) n48cdc_put(&_cdc, sc->sig, sc->nsig, (uint64_t)(uintptr_t)s);
    return s;
}
// A tracked dispatch, right before its vkCmdDispatch*: the compute barrier when it has a hazard with the work since the last barrier.
- (void)n48CHPre:(const n48ch_scan *)sc cmd:(VkCommandBuffer)cmd {
    if (!n48ch_pre_dispatch(&_ch, &sc->acc)) return;
    if (_batchN) [self n48FlushIndices]; // finish preceding writes BEFORE the dependency
    const n48ch_masks m = n48ch_barrier_masks(sc->acc.indirect);
    const VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = m.srcAccess, .dstAccessMask = m.dstAccess };
    vkCmdPipelineBarrier(cmd, m.srcStage, m.dstStage, 0, 1, &mb, 0, NULL, 0, NULL);
}
// After the dispatch. Old path: n48_full_barrier and the Metal 210 write-backs, as before. Tracked: nothing, unless misaligned bindings
// queued write-backs (never for a tracked dispatch today: misaligned bindings take the old path), which then get the old barrier first.
- (void)n48CHPost:(BOOL)tracked cmd:(VkCommandBuffer)cmd {
    if (tracked && ![_cb n48WB210Count]) return;
    n48_full_barrier(cmd); [_cb n48WB210Flush]; n48ch_reset(&_ch); _ch.fullBarriers++;
}
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)getType { return 2; }
- (NSUInteger)dispatchType { return 0; }
- (void)setComputePipelineState:(id)p {
    if (_batchN && _pso != p) [self n48FlushIndices];
    if (_indexBound && _pso == p && _tg195User == p && !_tg195Any && !_cl219 && !_sin) return;
    if (![p isKindOfClass:[N48ComputePipelineState class]]) { [_cb n48Fail:@"setComputePipelineState: not an N48ComputePipelineState"]; return; }
    _pso = p; [_cb n48Retain:p]; _tg195User = p;
    _sin = objc_getAssociatedObject(p, kN48SinKey);   // The stage input descriptor this pipeline was made with (nil = none)
    _cl219 = objc_getAssociatedObject(p, &n48cl219_key) ? 3u : 0u;
}
- (void)setBuffer:(__unsafe_unretained id)b offset:(NSUInteger)o atIndex:(NSUInteger)i {
    __attribute__((objc_precise_lifetime)) id hold = _glBindings && N48DO.glBorrow && !_cl219 && !n48v_active() ? nil : b;
    (void)hold;
    if (_cl219) { if (i < _cl219) return; i -= _cl219; }   // OpenCL-mode pipeline (setBytes comes through here too)
    if (i < 31 && n48v_active()) n48v_unbind(self,i,2);
    if (_glBindings && i < 31 && _st.buf[i].b == b) { _st.buf[i].off = o; return; }
    if (i >= 31 || (b && ![b isKindOfClass:[N48Buffer class]])) { [_cb n48Fail:@"compute setBuffer: bad index or class"]; return; }
    _st.buf[i].b = b; _st.buf[i].off = o; [_cb n48Retain:b];
}
- (void)setBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { if (_cl219) { if (i < _cl219) return; i -= _cl219; } if (i < 31) _st.buf[i].off = o; }
- (void)setBuffers:(const id __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self setBuffer:b[k] offset:o[k] atIndex:r.location + k]; }
- (void)setBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i {
    if (i >= 31 || !p) { [_cb n48Fail:@"compute setBytes: bad index/bytes"]; return; }
    if (_glBindings && N48DO.glBorrow && !_cl219 && !n48v_active()) {
        if ([_cb n48RingBytes:p length:n slot:&_st.buf[i]] && N48DO.glIndexBatch && i == 2 && n >= sizeof _indexElements) {
            _indexParam = _st.buf[2];
            memcpy(&_indexElements, p, sizeof _indexElements);
        }
        return;
    }
    N48Buffer *b = nil; NSUInteger off = 0;
    if ([_cb n48Bytes:p length:n buffer:&b offset:&off]) {
        [self setBuffer:b offset:off atIndex:i];
        if (N48DO.glIndexBatch && i == 2 && !_cl219 && n >= sizeof _indexElements) {
            _indexParam = (N48BufSlot){b, off};
            memcpy(&_indexElements, p, sizeof _indexElements);
        }
    }
}
- (void)setTexture:(id)t atIndex:(NSUInteger)i {
    if (i >= 128 || (t && ![t isKindOfClass:[N48Texture class]])) { [_cb n48Fail:@"compute setTexture: bad index or class"]; return; }
    _st.tex[i] = t; [_cb n48Retain:t];
}
- (void)setTextures:(const id __unsafe_unretained *)t withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self setTexture:t[k] atIndex:r.location + k]; }
- (void)setSamplerState:(id)s atIndex:(NSUInteger)i {
    if (i >= 16 || (s && ![s isKindOfClass:[N48SamplerState class]])) { [_cb n48Fail:@"compute setSamplerState: bad index or class"]; return; }
    _st.smp[i] = s; [_cb n48Retain:s];
}
- (void)setSamplerStates:(const id __unsafe_unretained *)s lodMinClamps:(const float *)a lodMaxClamps:(const float *)b withRange:(NSRange)r {   // census
    (void)a; (void)b; for (NSUInteger k = 0; s && k < r.length; k++) [self setSamplerState:s[k] atIndex:r.location + k]; }
- (void)setStageInRegion:(MTLRegion)r { _sinRegion = r; _sinRegionSet = YES; }
- (void)setSamplerState:(id)s lodMinClamp:(float)a lodMaxClamp:(float)b atIndex:(NSUInteger)i { (void)a; (void)b; [self setSamplerState:s atIndex:i]; }
- (void)setSamplerStates:(const id __unsafe_unretained *)s withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self setSamplerState:s[k] atIndex:r.location + k]; }
// Dynamic threadgroup memory ([[threadgroup(n)]] kernel arguments sized by the encoder). Until Metal 194 the lengths were ignored and
// such kernels ran with the translator's default allocation (lol-test/tgmem: 4096 of 8704 values wrong; Premiere's MotionRenderQuadKernel /
// MotionKernel gave a black or flat picture). The lengths are kept here and, at dispatch, the pipeline is swapped for its M104 threadgroup
// specialisation (n48_m4tg104.inc: the kernel's AIR translated again with these allocations, cached per pipeline and length set).
// Kill file: /Library/GPUBundles/Navi48Metal.notg195 or /private/tmp/n48m-notg195 (read once per process).
BOOL n48tg195_off(void) {
    static int v = -1;
    if (v < 0) v = (n48_is_ws() || access("/Library/GPUBundles/Navi48Metal.notg195", F_OK) == 0 || access("/private/tmp/n48m-notg195", F_OK) == 0) ? 1 : 0;
    return v == 1;
}
- (void)setThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i {
    if (i >= 31 || n48tg195_off()) { N48LOGR("compute setThreadgroupMemoryLength %lu at %lu: ignored", (unsigned long)n, (unsigned long)i); return; }
    const NSUInteger r = (n + 15u) & ~(NSUInteger)15u;   // Metal requires a multiple of 16
    if (r > N48R.lim.maxComputeSharedMemorySize) { [_cb n48Fail:[NSString stringWithFormat:@"setThreadgroupMemoryLength %lu at %lu exceeds the device limit %u", (unsigned long)n, (unsigned long)i, N48R.lim.maxComputeSharedMemorySize]]; return; }
    _tg195[i] = (uint32_t)r; if (r) _tg195Any = YES;
}
// Before a dispatch: the pipeline specialised for the current threadgroup lengths (no-op when none was set).
- (void)n48TG195Prepare {
    if (!_tg195Any || !_tg195User || n48tg195_off()) return;
    N48ComputePipelineState *base = [_tg195User n48Real] ?: _tg195User;
    if ([base noop]) return;   // placeholder: nothing to specialise until the hot-swap installs the real pipeline
    if (!objc_getAssociatedObject(base, &n48_m101_descriptor_key)) {   // a hot-swapped real pipeline: take the descriptor of the pipeline the application set
        id d = objc_getAssociatedObject(_tg195User, &n48_m101_descriptor_key);
        if (d) objc_setAssociatedObject(base, &n48_m101_descriptor_key, d, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (!objc_getAssociatedObject(base, kN48TG209LinksKey)) {   // And its linked functions
        id lf = objc_getAssociatedObject(_tg195User, kN48TG209LinksKey);
        if (lf) objc_setAssociatedObject(base, kN48TG209LinksKey, lf, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    NSError *e = nil; N48ComputePipelineState *p = n48_m104_tg_pipeline(base, _tg195, &e);
    if (!p) { static _Atomic int told; if (atomic_fetch_add(&told, 1) < 16) N48LOG("Metal 195: threadgroup specialisation of '%s' failed: %s (the dispatch uses the unspecialised pipeline)", [base label].UTF8String ?: [base n48fdKernel], e.localizedDescription.UTF8String ?: "?"); return; }
    if (p != _pso) {
        static _Atomic int said; if (p != base && atomic_fetch_add(&said, 1) < 16) N48LOG("Metal 195: dispatch uses the threadgroup specialisation %p of %p (lengths[0..2] = %u %u %u)", (__bridge void *)p, (__bridge void *)base, _tg195[0], _tg195[1], _tg195[2]);
        _pso = p; [_cb n48Retain:p];
    }
}
- (void)memoryBarrierWithScope:(NSUInteger)s { (void)s; if (_batchN) [self n48FlushIndices]; n48_full_barrier([_cb vk]); n48ch_reset(&_ch); _ch.fullBarriers++; }
- (void)memoryBarrierWithResources:(const id __unsafe_unretained *)r count:(NSUInteger)n { (void)r; (void)n; if (_batchN) [self n48FlushIndices]; n48_full_barrier([_cb vk]); n48ch_reset(&_ch); _ch.fullBarriers++; }
- (void)updateFence:(id)f { (void)f; N48_ONCE("compute updateFence: ordered by submission order; ignored"); }
- (void)waitForFence:(id)f { (void)f; N48_ONCE("compute waitForFence: ordered by submission order; ignored"); }
N48_ENCODER_NOOPS
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)insertDebugSignpost:(NSString *)s { (void)s; }

// grid: threads (dispatchThreads) or groups*tpt (dispatchThreadgroups). The Metal call's threadsPerThreadgroup must equal the local size the
// module was translated with (meta local_size); otherwise the command buffer completes with an NSError instead of dispatching.
// Binds the kernel's stage-in attributes for one dispatch (see the comment above n48sin_keep). The encoder's buffer slots of
// the attribute numbers are replaced for the length of the dispatch and put back afterwards.
- (void)n48Dispatch:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact {
    [self n48TG195Prepare];
    const uint32_t mask = (_sin && !_sinActive && _pso && !n48_is_ws()) ? [([_pso n48Real] ?: _pso) n48SinMask] : 0;
    if (!mask) { [self n48DispatchInner:grid tpt:tpt exactThreads:exact]; return; }
    N48BufSlot saved[31]; memcpy(saved, _st.buf, sizeof saved);
    N48ComputePipelineState *ps = [_pso n48Real] ?: _pso;
    const NSUInteger threadsX = exact ? grid.width : grid.width * tpt.width;
    const NSUInteger count = _sinRegionSet && _sinRegion.size.width ? MAX(threadsX, (NSUInteger)_sinRegion.size.width) : threadsX;
    const NSUInteger origin = _sinRegionSet ? _sinRegion.origin.x : 0;
    static _Atomic int told, toldBad;
    for (uint32_t a = 0; a < 31; a++) {
        if (!(mask & (1u << a))) continue;
        MTLAttributeDescriptor *ad = _sin.attributes[a];
        const MTLAttributeFormat fmt = ad.format; const NSUInteger bi = ad.bufferIndex;
        if (fmt == MTLAttributeFormatInvalid || bi >= 31) continue;
        MTLBufferLayoutDescriptor *ld = _sin.layouts[bi];
        const NSUInteger stride = ld.stride, step = ld.stepFunction; const uint32_t fb = n48sin_fmt_bytes(fmt);
        N48Buffer *src = saved[bi].b; const NSUInteger base = saved[bi].off + ad.offset;
        const BOOL indexed = step == MTLStepFunctionThreadPositionInGridXIndexed;
        if (!src || !stride || !fb || !count || count > (4u << 20) || (step != MTLStepFunctionThreadPositionInGridX && !indexed)) {
            if (atomic_fetch_add(&toldBad, 1) < 6) N48LOG("Metal 163: stage-in attribute %u NOT handled (format %lu, buffer %lu %s, stride %lu, step function %lu, %lu elements): bound as before", a, (unsigned long)fmt, (unsigned long)bi, src ? "bound" : "UNBOUND", (unsigned long)stride, (unsigned long)step, (unsigned long)count);
            continue;
        }
        const char kind = [ps n48SinKind:a];
        const BOOL direct = !indexed && stride == 16 && (fmt == MTLAttributeFormatFloat4 || fmt == MTLAttributeFormatInt4 || fmt == MTLAttributeFormatUInt4);
        if (atomic_fetch_add(&told, 1) < 8) N48LOG("Metal 163: stage-in attribute %u: format %lu, buffer %lu offset %lu + %lu, stride %lu, step %lu, origin %lu, %lu elements, shader type '%c' -> %s", a, (unsigned long)fmt, (unsigned long)bi,
            (unsigned long)saved[bi].off, (unsigned long)ad.offset, (unsigned long)stride, (unsigned long)step, (unsigned long)origin, (unsigned long)count, kind,
            direct ? "bound in place" : (!indexed && (fmt == MTLAttributeFormatFloat4 || fmt == MTLAttributeFormatInt4 || fmt == MTLAttributeFormatUInt4) && count <= 262144u) ? "gathered on the GPU" : "converted copy (CPU)");
        if (direct) { _st.buf[a].b = src; _st.buf[a].off = base + origin * 16; continue; }
        const NSUInteger sl = [src length];
        // An attribute that needs no conversion (16 raw bytes: float4 / int4 / uint4) but sits in a wider element is gathered ON THE
        // GPU: one copy region per element into a temporary buffer of 16-byte elements. Exact at execution time, and it works for a buffer
        // without CPU contents (Rise of the Tomb Raider: two float4 attributes at offsets 0 and 16 of 32-byte elements in buffer 30, which
        // is usually GPU-only: Metal 163 said "no CPU contents: bound as before" for those and nothing changed on the screen).
        if (!indexed && (fmt == MTLAttributeFormatFloat4 || fmt == MTLAttributeFormatInt4 || fmt == MTLAttributeFormatUInt4) && count <= 262144u) {
            NSUInteger avail = 0;
            if (base + origin * stride + 16 <= sl) avail = (sl - (base + origin * stride) - 16) / stride + 1;
            const NSUInteger n_ = MIN(count, avail);
            NSError *ae = nil;
            N48Buffer *tb = [[N48Buffer alloc] initWithDevice:[_cb device] length:count * 16 options:MTLResourceStorageModeShared error:&ae];   // zero-filled: elements outside the source stay zero
            VkBufferCopy *rg = n_ ? (VkBufferCopy *)malloc(n_ * sizeof *rg) : NULL;
            if (tb && (rg || !n_)) {
                for (NSUInteger i = 0; i < n_; i++) rg[i] = (VkBufferCopy){ .srcOffset = base + (origin + i) * stride, .dstOffset = i * 16, .size = 16 };
                [_cb n48Retain:src]; [_cb n48Retain:tb];
                if (n_) { [self n48CHFlush]; vkCmdCopyBuffer([_cb vk], [src vkBuffer], [tb vkBuffer], (uint32_t)n_, rg); n48_full_barrier([_cb vk]); _sinGpu = YES; }   // the source may be written by the dispatches before
                free(rg);
                _st.buf[a].b = tb; _st.buf[a].off = 0;
                continue;
            }
            free(rg);
        }
        const uint8_t *sp = [src contents];
        const uint8_t *ip = NULL; NSUInteger il = 0, isz = 0;
        if (indexed) {
            const NSUInteger ib = _sin.indexBufferIndex; isz = _sin.indexType == MTLIndexTypeUInt16 ? 2 : 4;
            if (ib < 31 && saved[ib].b) { const uint8_t *c_ = [saved[ib].b contents]; if (c_ && saved[ib].off < [saved[ib].b length]) { ip = c_ + saved[ib].off; il = [saved[ib].b length] - saved[ib].off; } }
        }
        if (!sp || (indexed && !ip)) {
            if (atomic_fetch_add(&toldBad, 1) < 6) N48LOG("Metal 163: stage-in attribute %u needs a converted copy but its %s buffer has no CPU contents: bound as before", a, sp ? "index" : "source");
            continue;
        }
        uint32_t *tmp = (uint32_t *)calloc(count, 16);
        if (!tmp) continue;
        for (NSUInteger i = 0; i < count; i++) {
            NSUInteger e = origin + i;
            if (indexed) { if ((e + 1) * isz > il) continue; if (isz == 2) { uint16_t h; memcpy(&h, ip + e * 2, 2); e = h; } else { uint32_t u; memcpy(&u, ip + e * 4, 4); e = u; } }
            const NSUInteger at = base + e * stride;
            if (at + fb > sl) continue;   // outside the buffer: the element stays zero
            (void)n48sin_decode(fmt, sp + at, kind, tmp + i * 4);
        }
        N48Buffer *nb = nil; NSUInteger no = 0;
        const BOOL okc = [_cb n48Bytes:tmp length:count * 16 buffer:&nb offset:&no];
        free(tmp);
        if (!okc) { memcpy(_st.buf, saved, sizeof saved); _sinGpu = NO; return; }
        _st.buf[a].b = nb; _st.buf[a].off = no;
    }
    _sinActive = YES;
    [self n48DispatchInner:grid tpt:tpt exactThreads:exact];
    _sinActive = NO; _sinGpu = NO;
    memcpy(_st.buf, saved, sizeof saved);
}
// ---------------------------------------------------------------------------------------------------------------
// Metal 303 (n48_tonereuse.h): an HDR video picture is tone-mapped once, not once per composite. Only WindowServer, only macOS's own tone-mapping kernels ("Mac_..."),
// only when they write exactly one texture, a "CA Forward DM" surface that lives in VRAM (Metal 302), read one decoded (planar) surface, and everything else they read
// is known by its contents. The copy is recorded in the place of the dispatch, so its order with the work around it does not change. Off: /private/tmp/n48m-noreuse303.
// ---------------------------------------------------------------------------------------------------------------
_Atomic uint64_t n48r303_upSkipped;
static pthread_mutex_t n48r303_mu = PTHREAD_MUTEX_INITIALIZER;
static struct { n48tr_key key; n48sh_e *e; uint32_t wgen; int run; uint64_t usedNs; } n48r303_last;
static id n48r303_cb;      // the command buffer that made the last picture
static struct { uint64_t calls, copies, newPicture, forced, why[8], part[N48TR_PARTS + 1], keyNs, logNs; } n48r303_st;
enum { N48R3_OUT = 0, N48R3_SRC, N48R3_TEX, N48R3_BUF, N48R3_BUFW, N48R3_KIND, N48R3_GONE, N48R3_FULL };
BOOL n48r303_on(void) {
    if (!n48_is_ws()) return NO;
    static _Atomic uint64_t next; static _Atomic int val = 1;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&next);
    if (now >= nx && atomic_compare_exchange_strong(&next, &nx, now + 1000000000ull)) {
        const int v = access("/private/tmp/n48m-noreuse303", F_OK) != 0;
        if (atomic_exchange(&val, v) != v || nx == 0) N48LOG("Metal 303: an HDR video picture is tone-mapped once, repeats are copied in VRAM: %s", v ? "ON" : "OFF (/private/tmp/n48m-noreuse303)");
    }
    return atomic_load(&val) ? YES : NO;
}
static void n48r303_drop_locked(n48sh_e **put, id *cb) { *put = n48r303_last.e; *cb = n48r303_cb; memset(&n48r303_last, 0, sizeof n48r303_last); n48r303_cb = nil; }
void n48r303_tick(void) {
    n48sh_e *put = NULL; id cb = nil;
    pthread_mutex_lock(&n48r303_mu);
    if (n48r303_last.e && n48_now() - n48r303_last.usedNs > 5000000000ull) n48r303_drop_locked(&put, &cb);
    pthread_mutex_unlock(&n48r303_mu);
    cb = nil; if (put) n48sh_put(put);
}
static void n48r303_log_locked(uint64_t now) {
    if (now - n48r303_st.logNs < 10000000000ull) return;
    if (n48r303_st.logNs) {
        char parts[256]; int n = 0; parts[0] = 0;
        for (int i = 0; i <= N48TR_PARTS && n < (int)sizeof parts - 24; i++) if (n48r303_st.part[i]) n += snprintf(parts + n, sizeof parts - (size_t)n, " %d:%llu", i, (unsigned long long)n48r303_st.part[i]);
        N48LOG("Metal 303 (10 s): tone mapping asked for %llu times: %llu copied, %llu new pictures, %llu computed again after %d copies; same picture with another parameter [part:times]%s; not eligible: output %llu source %llu texture %llu buffer %llu written-buffer %llu binding %llu source-gone %llu full %llu; comparing took %.1f us each; table uploads skipped so far %llu",
            (unsigned long long)n48r303_st.calls, (unsigned long long)n48r303_st.copies, (unsigned long long)n48r303_st.newPicture, (unsigned long long)n48r303_st.forced, N48TR_MAX_RUN, n ? parts : " none",
            (unsigned long long)n48r303_st.why[0], (unsigned long long)n48r303_st.why[1], (unsigned long long)n48r303_st.why[2], (unsigned long long)n48r303_st.why[3], (unsigned long long)n48r303_st.why[4], (unsigned long long)n48r303_st.why[5],
            (unsigned long long)n48r303_st.why[6], (unsigned long long)n48r303_st.why[7], n48r303_st.calls ? (double)n48r303_st.keyNs / 1000.0 / (double)n48r303_st.calls : 0.0, (unsigned long long)atomic_load(&n48r303_upSkipped));
    }
    memset(&n48r303_st, 0, sizeof n48r303_st); n48r303_st.logNs = now;
}
// Fills the key of this dispatch. Returns the output texture, or nil (with the reason) when the dispatch is not one of those above.
- (N48Texture *)n48Key303:(n48tr_key *)k groups:(const uint32_t *)g local:(const uint32_t *)loc exact:(BOOL)exact why:(int *)why {
    memset(k, 0, sizeof *k);
    N48Texture *out = nil; const N48PB *pb = [_pso pb]; const uint32_t npb = [_pso npb];
    const uint64_t head[8] = { (uint64_t)(uintptr_t)(__bridge void *)_pso, g[0], g[1], g[2], loc[0], loc[1], loc[2], exact ? 1u : 0u };
    *why = N48R3_FULL; if (!n48tr_add(k, n48tr_hash(head, sizeof head))) return nil;      // part 0
    uint64_t smp = 1; for (int i = 0; i < 16; i++) smp = n48tr_mix(smp, (uint64_t)(uintptr_t)(__bridge void *)_st.smp[i]);
    if (!n48tr_add(k, smp)) return nil;                                                   // part 1
    if ([_pso n48Heap] || _m3Uses.count) { *why = N48R3_KIND; return nil; }
    for (uint32_t i = 0; i < npb; i++) {
        if (pb[i].embedded.kind) { *why = N48R3_KIND; return nil; }
        for (uint32_t j = 0; j < pb[i].count; j++) {
            uint64_t h = 0;
            if (pb[i].type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                const uint32_t ix = pb[i].binding - 480u + j; N48Texture *t = pb[i].binding >= 480u && ix < 128u ? _st.tex[ix] : nil;
                if (!t || out || [t n48Base] != t) { *why = N48R3_OUT; return nil; }
                n48sh_e *e = [t n48Shadow]; if (!e || e->disp != N48HDR302_VIDEO) { *why = N48R3_OUT; return nil; }
                out = t; const uint64_t v[4] = { e->w, e->h, e->bpr, e->pf }; h = n48tr_hash(v, sizeof v);
            } else if (pb[i].type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
                const uint32_t ix = pb[i].binding - 32u + j; N48Texture *t = pb[i].binding >= 32u && ix < 128u ? _st.tex[ix] : nil;
                if (!t) h = 2;      // never bound: the black dummy
                else if ([t n48IsIOS]) {
                    IOSurfaceRef s = [t n48IOSRef]; if (!s || IOSurfaceGetPlaneCount(s) < 2) { *why = N48R3_SRC; return nil; }
                    const uint64_t v[2] = { IOSurfaceGetID(s), IOSurfaceGetSeed(s) }; const uint64_t sh = n48tr_hash(v, sizeof v);
                    if (k->source && k->source != sh) { *why = N48R3_SRC; return nil; }
                    k->source = sh; const uint64_t p[2] = { [t iosurfacePlane], (uint64_t)t.pixelFormat }; h = n48tr_hash(p, sizeof p);
                } else { h = [t n48CHash]; if (!h) { *why = N48R3_TEX; return nil; } }
            } else if ((pb[i].type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || pb[i].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) && pb[i].binding + j < 31u) {
                const uint32_t b = pb[i].binding + j; N48Buffer *bf = _st.buf[b].b; const NSUInteger off = _st.buf[b].off;
                if ([_pso n48BufWritable:b]) { *why = N48R3_BUFW; return nil; }
                if (!bf) h = 3;
                else {
                    const uint8_t *c = (const uint8_t *)[bf contents]; const NSUInteger len = [bf length];
                    if (!c || off > len || len - off > N48TR_MAX_BUF) { *why = N48R3_BUF; return nil; }
                    h = n48tr_hash_vram(c + off, len - off);
                }
            } else if (pb[i].type == VK_DESCRIPTOR_TYPE_SAMPLER) continue;      // part 1
            else { *why = N48R3_KIND; return nil; }
            if (!n48tr_add(k, n48tr_mix(h, pb[i].binding + j))) { *why = N48R3_FULL; return nil; }
        }
    }
    if (!out) { *why = N48R3_OUT; return nil; }
    if (!k->source) { *why = N48R3_SRC; return nil; }
    return out;
}
// 0 = nothing to do with it, 1 = compute it and call n48Store303, 2 = done (the last picture was copied).
- (int)n48Reuse303:(n48tr_key *)k out:(N48Texture *__strong *)outp groups:(const uint32_t *)g local:(const uint32_t *)loc exact:(BOOL)exact {
    const char *kn = [_pso n48fdKernel];
    if (!kn || strncmp(kn, "Mac_", 4) != 0 || !n48r303_on()) return 0;
    const uint64_t t0 = n48_now(); int why = 0; N48Texture *out = [self n48Key303:k groups:g local:loc exact:exact why:&why];
    const uint64_t now = n48_now(); int res = 1; n48sh_e *put = NULL; id oldcb = nil;
    pthread_mutex_lock(&n48r303_mu);
    n48r303_log_locked(now); n48r303_st.calls++; n48r303_st.keyNs += now - t0;
    if (!out) { n48r303_st.why[why & 7]++; res = 0; }
    else {
        n48sh_e *src = n48r303_last.e, *dst = [out n48Shadow];
        const int d = src ? n48tr_diff(&n48r303_last.key, k) : -2;
        if (d == -2) n48r303_st.newPicture++;
        else if (d >= 0) n48r303_st.part[d]++;
        else {
            const NSUInteger st = [(id<MTLCommandBuffer>)n48r303_cb status];
            if (atomic_load(&src->wgen) != n48r303_last.wgen || (n48r303_cb != (id)_cb && (st < MTLCommandBufferStatusCommitted || st == MTLCommandBufferStatusError || [(N48CommandBuffer *)n48r303_cb n48Error]))) n48r303_st.why[N48R3_GONE]++;
            else if (n48r303_last.run >= N48TR_MAX_RUN) n48r303_st.forced++;
            else {
                n48_ios_usek(_cb, out, NO, YES, N48DF_W_COMPUTE); n48_tex_to([_cb vk], out, VK_IMAGE_LAYOUT_GENERAL);
                [self n48CHFlush]; n48_full_barrier([_cb vk]);
                VkDeviceSize n = (VkDeviceSize)dst->bpr * dst->h; if (n > dst->alloc) n = dst->alloc; if (n > src->alloc) n = src->alloc;
                const VkBufferCopy bc = { .srcOffset = 0, .dstOffset = 0, .size = n };
                if (src != dst) vkCmdCopyBuffer([_cb vk], src->buf, dst->buf, 1, &bc);
                [self n48CHPost:NO cmd:[_cb vk]];
                // the newest copy is the one macOS recycles last: it becomes the source of the next one
                if (src != dst) { n48sh_ref(dst); put = src; n48r303_last.e = dst; }
                n48r303_last.wgen = atomic_load(&dst->wgen); n48r303_last.run++; n48r303_last.usedNs = now; oldcb = n48r303_cb; n48r303_cb = _cb;
                n48r303_st.copies++; res = 2;
            }
        }
    }
    pthread_mutex_unlock(&n48r303_mu);
    (void)oldcb; oldcb = nil; if (put) n48sh_put(put);
    *outp = out; return res;
}
- (void)n48Store303:(const n48tr_key *)k out:(N48Texture *)out {
    n48sh_e *e = [out n48Shadow], *put = NULL; id oldcb = nil; if (!e) return;
    n48sh_ref(e);
    pthread_mutex_lock(&n48r303_mu);
    n48r303_drop_locked(&put, &oldcb);
    n48r303_last.key = *k; n48r303_last.e = e; n48r303_last.wgen = atomic_load(&e->wgen); n48r303_last.usedNs = n48_now(); n48r303_cb = _cb;
    pthread_mutex_unlock(&n48r303_mu);
    oldcb = nil; if (put) n48sh_put(put);
}
// Keep the actual GLD output buffers: no aliases survive into a later encoder.
// Hazards are still recorded for every logical dispatch, including repeated
// destinations. A conflict drains the pending writes before emitting the barrier.
- (void)n48FlushIndices {
    if (!_batchN) return;
    VkCommandBuffer cmd = [_cb vk];
    const N48IndexBatchPSO *plan = _indexPlan;
    uint32_t pc[10] = {0};
    memcpy(pc, _batchUnits, _batchN * sizeof(uint32_t));
    pc[8] = _batchLongest; pc[9] = plan->width;
    // No partially-bound requirement. Zero units ensure the padding is never accessed.
    for (uint32_t i = _batchN + 1; i <= 8; ++i) _batchInfo[i] = _batchInfo[1];
    VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .descriptorCount = 9, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = _batchInfo };
    if (_indexBound != plan->pipeline) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, plan->pipeline);
    else _indexRebindsSkipped++;
    _indexBound = plan->pipeline;
    N48DO.glPush(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, plan->layout, 0, 1, &w);
    vkCmdPushConstants(cmd, plan->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, pc);
    vkCmdDispatch(cmd, (_batchLongest + 63) / 64, 1, 1);
    _indexBatched += _batchN; _indexSaved += _batchN - 1;
    _batchN = _batchLongest = 0;
}
- (void)n48DispatchInner:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact {
    if (_ended) { [_cb n48Fail:@"dispatch after endEncoding"]; return; }
    if ([_cb n48Error]) return;
    if (!_pso) { [_cb n48Fail:@"dispatch without a compute pipeline state"]; return; }
    { N48ComputePipelineState *r = [_pso n48Real];   // hot-swap (see the render encoder)
      if (r) { _pso = r; [_cb n48Retain:r]; N48LOGR("HOT-SWAP: compute encoder now uses the real pipeline %p", (__bridge void *)r); } }
    if ([_pso noop]) { N48LOGR("COMPUTE FALLBACK: dispatch %lux%lux%lu (tpt %lux%lux%lu) skipped, placeholder pipeline encodes nothing", (unsigned long)grid.width, (unsigned long)grid.height, (unsigned long)grid.depth, (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth); return; }
    [_cb n48M77DidDispatch]; // M77 later CPU indirect grids cannot observe this GPU work
    if (n48v_active() && !n48v_prepare(self,_pso,_cb,&_st,2)) return;
    uint32_t nom[3] = { [_pso nominalLocal][0], [_pso nominalLocal][1], [_pso nominalLocal][2] };
    if ([_pso mode] == 1) {
        // #12 R2: a ThreadsDynamic module declares its local size through spec ids 0..2 (checked: every kernel in spvcache), so the
        // dispatch's own threadsPerThreadgroup is the nominal local size; a pipeline variant per (x,y,z) is built lazily and cached.
        const VkPhysicalDeviceLimits *lm = &N48R.lim;
        if (!tpt.width || !tpt.height || !tpt.depth || tpt.width > lm->maxComputeWorkGroupSize[0] || tpt.height > lm->maxComputeWorkGroupSize[1] || tpt.depth > lm->maxComputeWorkGroupSize[2]
            || tpt.width * tpt.height * tpt.depth > lm->maxComputeWorkGroupInvocations) {
            [_cb n48Fail:[NSString stringWithFormat:@"threadsPerThreadgroup %lux%lux%lu is zero or outside the RADV limits (per axis %u,%u,%u; invocations %u)", (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth,
                          lm->maxComputeWorkGroupSize[0], lm->maxComputeWorkGroupSize[1], lm->maxComputeWorkGroupSize[2], lm->maxComputeWorkGroupInvocations]]; return; }
        if (tpt.width != nom[0] || tpt.height != nom[1] || tpt.depth != nom[2])
            N48LOGR("compute dispatch: threadsPerThreadgroup %lux%lux%lu overrides the translated local size %ux%ux%u (spec ids 0..2)", (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth, nom[0], nom[1], nom[2]);
        nom[0] = (uint32_t)tpt.width; nom[1] = (uint32_t)tpt.height; nom[2] = (uint32_t)tpt.depth;
    } else if (tpt.width != nom[0] || tpt.height != nom[1] || tpt.depth != nom[2]) {
        [_cb n48Fail:[NSString stringWithFormat:@"threadsPerThreadgroup %lux%lux%lu != the SPIR-V local size %ux%ux%u the kernel was translated with (metal2vulkan --local; this module is Workgroups, local size is not specialisable)",
                      (unsigned long)tpt.width, (unsigned long)tpt.height, (unsigned long)tpt.depth, nom[0], nom[1], nom[2]]]; return; }
    uint32_t g[3] = { (uint32_t)grid.width, (uint32_t)grid.height, (uint32_t)grid.depth };
    if (!g[0] || !g[1] || !g[2]) return;
    if (!n48_rt_check(_pso,&_st,2,_cb)) return; // M72
    // The two batch kernels have exactly three ordinary, contiguous storage
    // bindings and _bufWr == 2. Still track each access and every dependency.
    const N48IndexBatchPSO *prep = N48DO.glPreprocess && _glBindings && exact ? [_pso n48IndexBatch] : NULL;
    if (prep) _st.embedded = nil;
    else if (![_cb n48ResolveEmbedded:[_pso pb] count:[_pso npb] state:&_st]) return;
    n48tr_key k303; N48Texture *out303 = nil;
    const int r303 = n48_is_ws() ? [self n48Reuse303:&k303 out:&out303 groups:g local:nom exact:exact] : 0;   // Metal 303
    if (r303 == 2) return;
    n48ch_scan sc_;
    const unsigned fallback = [self n48CHFallback];
    // Only this kernel has an independently validated, bounds-checked 64x1x1
    // variant and a zero-based 48-byte constants block. Empty, indirect and
    // non-1D grids keep the regular plan, as do any linear texture aliases.
    if (N48DO.glIndexFast && exact && !fallback && tpt.width <= 64 && tpt.height == 1 && tpt.depth == 1 &&
        grid.height == 1 && grid.depth == 1) {
        VkPipeline p = [_pso n48Index64];
        const uint32_t groups = n48_index_groups(grid.width, N48R.lim.maxComputeWorkGroupCount[0]);
        const N48IndexBatchPSO *batch = N48DO.glIndexBatch && _indexParam.b && _indexParam.b == _st.buf[2].b &&
            _indexParam.off == _st.buf[2].off ? (prep ?: [_pso n48IndexBatch]) : NULL;
        if (p && (tpt.width == 64 || batch) && groups && ![_cb n48LinAny] && n48ch_index_scan(_pso, &_st, &sc_, prep)) {
            if (prep) _prepScans++;
            VkCommandBuffer cmd = [_cb vk];
            if (batch && sc_.acc.n == 3 && ![_cb n48WB210Count] && !((_st.buf[0].off | _st.buf[1].off) & 3)) {
                uint32_t units = n48_index_units(_indexElements, g[0], batch->width,
                    sc_.indexLengths[0] - _st.buf[0].off, sc_.indexLengths[1] - _st.buf[1].off);
                if (units) {
                    const VkDescriptorBufferInfo src = sc_.indexBuffers[0];
                    if (_batchN && (_indexPlan != batch || _batchInfo[0].buffer != src.buffer || _batchInfo[0].offset != src.offset))
                        [self n48FlushIndices];
                    const uint64_t before = _ch.computeBarriers;
                    [self n48CHPre:&sc_ cmd:cmd];
                    if (!_batchN) { _indexPlan = batch; _batchInfo[0] = src; }
                    _batchUnits[_batchN++] = units;
                    _batchInfo[_batchN] = sc_.indexBuffers[1];
                    if (units > _batchLongest) _batchLongest = units;
                    _indexFast++; _indexPushed++; _indexBarriers += _ch.computeBarriers - before;
                    _indexMerged += g[0] > tpt.width && g[0] % tpt.width != 0;
                    if (_batchN == 8) [self n48FlushIndices];
                    return;
                }
            }
            if (_batchN) [self n48FlushIndices];
            if (tpt.width == 64) {
                VkPipelineLayout layout = [_pso n48IndexPushLayout];
                // Other encoders start empty; a full flush (including Metal 4 work)
                // resets dirty. Test it before n48CHPre records the new dispatch.
                const BOOL same = _ch.dirty && _indexBound == p;
                const uint64_t before = _ch.computeBarriers;
                [self n48CHPre:&sc_ cmd:cmd];
                n48_push_index(cmd, layout, &sc_);
                if (!same) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
                else _indexRebindsSkipped++;
                _indexBound = p;
                const uint32_t words[12] = { g[0], 1, 1, 0, 0, 0, 0, 0, 0, groups, 1, 1 };
                vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof words, words);
                vkCmdDispatch(cmd, groups, 1, 1);
                _indexFast++; _indexPushed++;
                _indexMerged += groups > 1 && (g[0] & 63u);
                _indexBarriers += _ch.computeBarriers - before;
                [self n48CHPost:YES cmd:cmd];
                return;
            }
        }
    }
    if (_batchN) [self n48FlushIndices];
    _indexBound = VK_NULL_HANDLE;
    n48ch_scan_dispatch(_pso, &_st, nil, &sc_); sc_.fallback |= fallback;
    const BOOL tracked = sc_.fallback == 0;
    if (!tracked) [self n48CHFlush];   // the old path: the work before this dispatch is finished first (its trailing barrier, as before)
    if (n48_m3_status() == N48M3_ENABLED && ([_pso n48Heap] || _m3Uses.count)) {
        n48_full_barrier([_cb vk]);
        const BOOL prep = _m3Dirty; _m3Dirty = NO;   // reviewer: once per change of the declarations, not once per dispatch
        if (prep) for (id r in _m3Uses) if ([r isKindOfClass:[N48Texture class]]) {
            N48Texture *t = r; BOOL write = ([[_m3Uses objectForKey:r] unsignedIntegerValue] & MTLResourceUsageWrite) != 0;
            n48_ios_usek(_cb, t, YES, write, N48DF_W_COMPUTE);
            n48_tex_to([_cb vk], t, write ? VK_IMAGE_LAYOUT_GENERAL : n48_m3_sample_layout(t));
        }
        if ([_cb n48Error]) return;
    }
    // A validated index push layout contains only plain storage buffers.
    VkPipelineLayout push = [_pso n48IndexPushLayout];
    if (!push) n48_each_tex([_pso pb], [_pso npb], &_st, [_cb device], ^(N48Texture *t, VkImageLayout l) { n48_ios_usek(self->_cb, t, YES, l == VK_IMAGE_LAYOUT_GENERAL, N48DF_W_COMPUTE); n48_tex_to([self->_cb vk], t, l); });
    VkCommandBuffer cmd = [_cb vk];
    VkDescriptorSet s = VK_NULL_HANDLE;
    if ([_cb n48LinAny]) { const N48PB *pb213 = [_pso pb];   // Buffers of this kernel that have a linear texture used in this command buffer
        for (uint32_t i213 = 0; i213 < [_pso npb]; i213++) if ((pb213[i213].type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || pb213[i213].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) && pb213[i213].binding < 31)
            for (uint32_t k213 = 0; k213 < pb213[i213].count && pb213[i213].binding + k213 < 31; k213++) [_cb n48LinBufUse:_st.buf[pb213[i213].binding + k213].b written:[_pso n48BufWritable:pb213[i213].binding + k213]]; }
    // GLD allocates a different output buffer for every index fixup. Offsets alone
    // cannot reuse the set. Preflight *all* variants, including a partial last group,
    // before recording any push commands, so a failed compile can use the regular PSO.
    N48Region reg[8]; uint32_t threads[3], tgpg[3]; int nr = 0;
    if ([_pso mode] != 0) {
        for (int d = 0; d < 3; d++) { threads[d] = exact ? g[d] : g[d] * nom[d]; tgpg[d] = (uint32_t)(((uint64_t)threads[d] + nom[d] - 1) / nom[d]); }
        nr = n48_plan(threads, nom, reg);
    }
    VkPipeline pushed[2];
    if (push) {
        if (!tracked || !exact || !sc_.indexCount || sc_.indexCount != [_pso npb] ||
            nr < 1 || nr > 2 || nom[0] > 64 || nom[1] != 1 || nom[2] != 1 || g[1] != 1 || g[2] != 1)
            push = VK_NULL_HANDLE;
        // The extra lanes in the last group must exit BEFORE the first buffer
        // access. Never round a grid for an unmodified or non-1D kernel.
        VkPipeline guarded = push && nr == 2 && nom[0] == 64 ? [_pso n48Index64] : VK_NULL_HANDLE;
        if (guarded && tgpg[0] <= N48R.lim.maxComputeWorkGroupCount[0]) {
            reg[0].groups[0] = tgpg[0]; // region 0 already has zero thread/group bases
            pushed[0] = guarded;
            nr = 1;
            _indexMerged++;
        } else {
            for (int i = 0; push && i < nr; ++i) {
                pushed[i] = [_pso pipelineForLocal:reg[i].local pushIndex:YES];
                if (!pushed[i]) push = VK_NULL_HANDLE;
            }
        }
        if (!push) _indexFallback++;
    }
    if (!push && [_pso npb]) { s = [self n48CHSet:&sc_]; if (!s) return; }
    // Metal 52 BEGIN dispatch_heap: step E
    if ([_pso n48Heap]) { const VkDescriptorSet hs_ = N48M3H.set; vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], N48M3H_SET, 1, &hs_, 0, NULL); }
    // Metal 52 END dispatch_heap
    if ([_pso mode] == 0) {   // Workgroups: one pipeline, whole groups only
        if (exact && (g[0] % nom[0] || g[1] % nom[1] || g[2] % nom[2])) { [_cb n48Fail:@"dispatchThreads with a partial boundary threadgroup needs a ThreadsDynamic translation (this module is Workgroups)"]; return; }
        if (tracked) [self n48CHPre:&sc_ cmd:cmd];   // Metal 293: a compute barrier only for a RAW / WAR / WAW hazard
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso pipelineForLocal:nom]);
        if (s) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], 0, 1, &s, 0, NULL);
        vkCmdDispatch(cmd, exact ? g[0] / nom[0] : g[0], exact ? g[1] / nom[1] : g[1], exact ? g[2] / nom[2] : g[2]);
    } else {                  // ThreadsDynamic: the metal2vulkan region plan, one dispatch per region
        const uint64_t before = _ch.computeBarriers;
        if (tracked) [self n48CHPre:&sc_ cmd:cmd];   // Metal 293: once for the whole region plan (one logical dispatch)
        const VkPipelineLayout layout = push ? push : [_pso layout];
        if (push) {
            // Contiguous bindings of identical type and stage (checked at layout creation).
            // setBuffer: already retains these resources through command-buffer completion.
            n48_push_index(cmd, layout, &sc_);
            _indexPushed++;
            _indexBarriers += _ch.computeBarriers - before;
        } else if (s) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &s, 0, NULL);
        for (int i = 0; i < nr; i++) {
            VkPipeline p = push ? pushed[i] : [_pso pipelineForLocal:reg[i].local]; if (!p) { [_cb n48Fail:@"cannot build a compute pipeline variant"]; return; }
            uint32_t words[12] = { threads[0], threads[1], threads[2], reg[i].tbase[0], reg[i].tbase[1], reg[i].tbase[2], reg[i].gbase[0], reg[i].gbase[1], reg[i].gbase[2], tgpg[0], tgpg[1], tgpg[2] };
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
            vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, [_pso pcOffset], sizeof words, words);
            vkCmdDispatch(cmd, reg[i].groups[0], reg[i].groups[1], reg[i].groups[2]);
        }
        N48LOGR("compute dispatch: threads %u,%u,%u local %u,%u,%u -> %d region(s)", threads[0], threads[1], threads[2], nom[0], nom[1], nom[2], nr);
    }
    [self n48CHPost:tracked cmd:cmd];   // was: n48_full_barrier(cmd); [_cb n48WB210Flush];
    if (r303 == 1) [self n48Store303:&k303 out:out303];
}
- (void)dispatchThreadgroupsWithIndirectBuffer:(id)buffer indirectBufferOffset:(NSUInteger)offset threadsPerThreadgroup:(MTLSize)tpt {
    if (_batchN) [self n48FlushIndices];
    _indexBound = VK_NULL_HANDLE;
    if (_ended || [_cb n48Error]) { if (_ended) [_cb n48Fail:@"indirect dispatch after endEncoding"]; return; }
    if (!n48_indirect_buffer(_cb,buffer,offset,2)) return;
    if (!_pso) { [_cb n48Fail:@"indirect dispatch without a compute pipeline"]; return; }
    [self n48TG195Prepare];
    N48ComputePipelineState *real=[_pso n48Real]; if (real) { _pso=real; [_cb n48Retain:real]; }
    if(!n48v_prepare(self,_pso,_cb,&_st,2))return;
    // kernel_grid.rs uses NumWorkgroups for GPU-written indirect arguments.
    const BOOL gpuGrid = [_pso mode] == 1 && ![_pso noop] && n48_DispatchIndirect &&
        [_pso pcOffset] == 0 && [_pso pcSize] == 48 &&
        [[NSBundle mainBundle].bundleIdentifier isEqualToString:@"com.feralinteractive.shadowofthetombraider"];
    if (!gpuGrid && n48i_dispatch([_pso mode],[_pso pcSize],[_pso noop],n48_DispatchIndirect!=NULL,1)!=N48I_GPU) {
        // Reviewer: every kernel the translator produces today is ThreadsDynamic (the grid reaches the shader in push constants), so a
        // refusal would make this call useless. Until the translator has a GPU-grid contract the threadgroup counts are read from the
        // buffer's CPU contents at encode time: right when the application wrote them on the CPU, STALE when a GPU pass writes them.
        // M77 failed the WHOLE command buffer here whenever any encoder or dispatch came first, even one that never touched
        // the grid buffer: an application that writes the counts on the CPU (what worked until Metal 75) would lose its frame. The hazard is
        // real only for counts written by the GPU in this command buffer, which this bundle cannot tell apart; it is logged once and the
        // CPU snapshot is used as before. (A GPU-grid contract in the translator is the real fix.)
        if (![_cb n48M77CPUIndirect] || n48m77_external_write(_cb,buffer)) N48_ONCE("M77 ThreadsDynamic indirect dispatch after earlier GPU work in this command buffer: the grid is read from the buffer's CPU contents (stale if a GPU pass wrote it)");
        const char *ic = ([_pso mode] == 1 || [_pso noop]) ? (const char *)[(N48Buffer *)buffer contents] : NULL;
        if (ic) {
            N48_ONCE("dispatchThreadgroupsWithIndirectBuffer: ThreadsDynamic kernel: the threadgroup counts are read from the buffer's CPU contents at encode time (arguments written by the GPU are not seen)");
            uint32_t g3[3]; memcpy(g3, ic + offset, sizeof g3);   // n48_indirect_buffer has checked that the structure lies inside the buffer
            const uint64_t local[3]={tpt.width,tpt.height,tpt.depth};
            if (!n48m77_grid(g3,local,N48R.lim.maxComputeWorkGroupCount)) { [_cb n48Fail:@"M77 indirect grid exceeds group limits or uint32 thread/ceil arithmetic"]; return; }
            [self n48Dispatch:MTLSizeMake(g3[0], g3[1], g3[2]) tpt:tpt exactThreads:NO]; return;
        }
        [_cb n48Fail:@"indirect dispatch requires Workgroups metadata with no push constants; ThreadsDynamic needs a translator GPU-grid contract (no CPU argument snapshot)"]; return;
    }
    uint32_t requested[3] = { (uint32_t)tpt.width, (uint32_t)tpt.height, (uint32_t)tpt.depth };
    const uint32_t *nom=gpuGrid ? requested : [_pso nominalLocal];
    uint64_t local[3]={tpt.width,tpt.height,tpt.depth}, product=1;
    for (unsigned i=0;i<3;i++) {
        if (!local[i] || local[i]!=nom[i] || local[i]>N48R.lim.maxComputeWorkGroupSize[i] || local[i]>N48R.lim.maxComputeWorkGroupInvocations/product) {
            [_cb n48Fail:@"indirect dispatch local size must match Workgroups metadata and device axis/invocation limits"]; return;
        }
        product*=local[i];
    }
    VkPipeline pipeline=[_pso pipelineForLocal:nom];
    if (!pipeline) { [_cb n48Fail:@"indirect dispatch cannot build compute pipeline"]; return; }
    if (!n48_rt_check(_pso,&_st,2,_cb)) return; // M72
    if (![_cb n48ResolveEmbedded:[_pso pb] count:[_pso npb] state:&_st]) return;
    id dev = [_cb device];
    n48ch_scan sc_; n48ch_scan_dispatch(_pso, &_st, (N48Buffer *)buffer, &sc_); sc_.fallback |= [self n48CHFallback];
    const BOOL tracked = sc_.fallback == 0;
    if (!tracked) { n48_full_barrier([_cb vk]); n48ch_reset(&_ch); _ch.fullBarriers++; }
    if (n48_m3_status() == N48M3_ENABLED && ([_pso n48Heap] || _m3Uses.count)) {
        n48_full_barrier([_cb vk]);
        const BOOL prep = _m3Dirty; _m3Dirty = NO;   // reviewer: once per change of the declarations, not once per dispatch
        if (prep) for (id r in _m3Uses) if ([r isKindOfClass:[N48Texture class]]) {
            N48Texture *t = r; BOOL write = ([[_m3Uses objectForKey:r] unsignedIntegerValue] & MTLResourceUsageWrite) != 0;
            n48_ios_usek(_cb, t, YES, write, N48DF_W_COMPUTE);
            n48_tex_to([_cb vk], t, write ? VK_IMAGE_LAYOUT_GENERAL : n48_m3_sample_layout(t));
        }
        if ([_cb n48Error]) return;
    }
    n48_each_tex([_pso pb], [_pso npb], &_st, dev, ^(N48Texture *t, VkImageLayout l) { n48_ios_usek(self->_cb, t, YES, l == VK_IMAGE_LAYOUT_GENERAL, N48DF_W_COMPUTE); n48_tex_to([self->_cb vk], t, l); });
    VkCommandBuffer cmd = [_cb vk];
    VkDescriptorSet s = VK_NULL_HANDLE;
    if ([_cb n48LinAny]) { const N48PB *pb213 = [_pso pb];   // Buffers of this kernel that have a linear texture used in this command buffer
        for (uint32_t i213 = 0; i213 < [_pso npb]; i213++) if ((pb213[i213].type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || pb213[i213].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) && pb213[i213].binding < 31)
            for (uint32_t k213 = 0; k213 < pb213[i213].count && pb213[i213].binding + k213 < 31; k213++) [_cb n48LinBufUse:_st.buf[pb213[i213].binding + k213].b written:[_pso n48BufWritable:pb213[i213].binding + k213]]; }
    if ([_pso npb]) { s = [self n48CHSet:&sc_]; if (!s) return; }
    // Metal 52 BEGIN dispatch_heap: step E
    if ([_pso n48Heap]) { const VkDescriptorSet hs_ = N48M3H.set; vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, [_pso layout], N48M3H_SET, 1, &hs_, 0, NULL); }
    // Metal 52 END dispatch_heap
    if (tracked) [self n48CHPre:&sc_ cmd:cmd];
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    if (s) vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,[_pso layout],0,1,&s,0,NULL);
    [_cb n48M77DidDispatch];
    if (gpuGrid) {
        uint32_t words[12];
        n48i_grid_words(words, nom);
        vkCmdPushConstants(cmd, [_pso layout], VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof words, words);
    }
    n48_DispatchIndirect(cmd,[(N48Buffer *)buffer vkBuffer],offset);
    [self n48CHPost:tracked cmd:cmd];
}
// (frame dump) after every dispatch, three depth slices (1/8, 1/2, 7/8) of every 3D texture bound to the encoder, labelled with the kernel that just ran
- (void)n48Fd3D {
    if (n48dl_on()) { char t[5000] = ""; for (int i = 0; i < 128; i++) n48dl_tex(t, sizeof t, 't', i, _st.tex[i]); n48dl_put("C %05lx %s%s\n", (unsigned long)(((uintptr_t)self >> 4) & 0xfffff), _pso ? [_pso n48fdKernel] : "-", t); }
    if (!n48fd_on() || [_cb n48Error] || _ended) return;
    NSString *lb = [NSString stringWithFormat:@"C:%s", _pso ? [_pso n48fdKernel] : "-"];
    n48_full_barrier([_cb vk]);
    for (int i = 0; i < 128; i++) { N48Texture *t = _st.tex[i]; if (!t || [t textureType] != MTLTextureType3D) continue;
        const uint32_t dz = (uint32_t)MAX((NSUInteger)1, t.depth);
        n48fd_dump(_cb, t, 0, dz / 8u, 'c', i, lb); if (dz > 2u) { n48fd_dump(_cb, t, 0, dz / 2u, 'c', i, lb); n48fd_dump(_cb, t, 0, dz - 1u - dz / 8u, 'c', i, lb); } }
}
- (void)dispatchThreadgroups:(MTLSize)g threadsPerThreadgroup:(MTLSize)t { [self n48Dispatch:g tpt:t exactThreads:NO]; [self n48Fd3D]; }
- (void)dispatchThreads:(MTLSize)g threadsPerThreadgroup:(MTLSize)t { [self n48Dispatch:g tpt:t exactThreads:YES]; [self n48Fd3D]; }
- (void)endEncoding {
    if (_ended) return;
    _ended = YES;
    [self n48CHFlush];
    if (_indexPushed || _indexFallback) {
        atomic_fetch_add_explicit(&N48DO.indexPushed, _indexPushed, memory_order_relaxed);
        atomic_fetch_add_explicit(&N48DO.indexFallback, _indexFallback, memory_order_relaxed);
        atomic_fetch_add_explicit(&N48DO.indexBarriers, _indexBarriers, memory_order_relaxed);
        atomic_fetch_add_explicit(&N48DO.indexMerged, _indexMerged, memory_order_relaxed);
        atomic_fetch_add_explicit(&N48DO.indexFast, _indexFast, memory_order_relaxed);
        atomic_fetch_add_explicit(&N48DO.indexRebindsSkipped, _indexRebindsSkipped, memory_order_relaxed);
        atomic_fetch_add_explicit(&N48DO.indexBatched, _indexBatched, memory_order_relaxed);
        atomic_fetch_add_explicit(&N48DO.indexSaved, _indexSaved, memory_order_relaxed);
        if (_prepScans) atomic_fetch_add_explicit(&N48DO.prepScans, _prepScans, memory_order_relaxed);
    }
    if (n48fd_on() && ![_cb n48Error]) {   // no-op unless the flag file exists
        NSString *lb = [NSString stringWithFormat:@"C:%s", _pso ? [_pso n48fdKernel] : "-"];
        for (int i = 0; i < 128; i++) if (_st.tex[i] && [_st.tex[i] textureType] != MTLTextureType3D) n48fd_dump(_cb, _st.tex[i], 0, 0, 'c', i, lb);   // 3D textures: after every dispatch (n48Fd3D)
    }
    if (_ptq) n48pt_end(_cb, _ptq - 1u, [NSString stringWithFormat:@"C:%s", _pso ? [_pso n48fdKernel] : "-"]);
    n48ctr_end(self,_cb); // M77 descriptor end samples, outside render pass
    N48LOGR("N48ComputeEncoder endEncoding");
    [super endEncoding];
}
@end

// m11h9: one buffer<->image copy region for a level / slice (2D, 1D arrays) or a box (3D: baseArrayLayer 0, depth in the extent, bufferImageHeight from bytesPerImage).
VkBufferImageCopy n48_bic(N48Texture *t, NSUInteger off, NSUInteger bpr, NSUInteger bpi, NSUInteger level, NSUInteger slice, MTLOrigin o, MTLSize sz) {
    BOOL is3 = [t textureType] == MTLTextureType3D; uint32_t bpp = [t bytesPerPixel];
    if ([t n48IsBC]) {
        n48bc_pitch p; if (!n48bc_pitches(bpp,sz.width,sz.height,sz.depth,bpr,bpi,1,&p)) return (VkBufferImageCopy){0};
        return (VkBufferImageCopy){ .bufferOffset=off,.bufferRowLength=p.vk_row,.bufferImageHeight=p.vk_height,
            .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,(uint32_t)level+[t n48ViewLevel],is3?0:(uint32_t)slice+[t n48ViewSlice],1},
            .imageOffset={(int32_t)o.x,(int32_t)o.y,is3?(int32_t)o.z:0},.imageExtent={(uint32_t)sz.width,(uint32_t)sz.height,is3?(uint32_t)sz.depth:1} };
    }
    return (VkBufferImageCopy){ .bufferOffset = off, .bufferRowLength = (uint32_t)(bpr / bpp), .bufferImageHeight = (is3 && sz.depth > 1 && bpr) ? (uint32_t)(bpi / bpr) : 0,
        .imageSubresource = { [t n48CopyAspect], (uint32_t)level + [t n48ViewLevel], n48td_base_layer(is3, slice) + [t n48ViewSlice], 1 },   // bundle 10: colour, or the one depth / stencil aspect; Metal 48: a level view
        .imageOffset = { (int32_t)o.x, (int32_t)o.y, is3 ? (int32_t)o.z : 0 }, .imageExtent = { (uint32_t)sz.width, (uint32_t)sz.height, is3 ? (uint32_t)sz.depth : 1 } };
}
static BOOL n48_blit_region_ok(N48Texture *t, MTLOrigin o, MTLSize sz, NSUInteger level, NSUInteger slice, const char *what) {
    return n48_region_ok(t, (MTLRegion){ o, sz }, level, slice, what);
}
@implementation N48BlitEncoder
#include "n48_gl108_blit.inc"
- (instancetype)initWithCommandBuffer:(id)cb blit:(int)dummy {
    (void)dummy;
    self = [super initWithCommandBuffer:cb];
    if (!self) return nil;
    _cb = cb; n48_rt_gpu_encoder(cb); [_cb n48M77BeginEncoder]; n48ctr_begin(self,cb,nil,2); // M72, M77
    _ptq = n48pt_begin(_cb) + 1u;
    N48LOGR("N48BlitEncoder %p", (__bridge void *)self);
    return self;
}
N48_DNR(N48BlitEncoder)
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)getType { return 3; }
- (void)copyFromTexture:(id)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)sz
               toBuffer:(id)dst destinationOffset:(NSUInteger)doff destinationBytesPerRow:(NSUInteger)bpr destinationBytesPerImage:(NSUInteger)bpi {
    N48LOGR("blit copyFromTexture toBuffer: slice %lu level %lu origin %lu,%lu,%lu size %lux%lux%lu offset %lu bpr %lu bpi %lu", (unsigned long)ss, (unsigned long)sl,
           (unsigned long)so.x, (unsigned long)so.y, (unsigned long)so.z, (unsigned long)sz.width, (unsigned long)sz.height, (unsigned long)sz.depth, (unsigned long)doff, (unsigned long)bpr, (unsigned long)bpi);
    if (!src || !dst) { N48_ONCE("blit copyFromTexture:toBuffer: nil source or destination: this copy is skipped (Metal 140; a resource this bundle refused to create?)"); return; }
    if (![src isKindOfClass:[N48Texture class]] || ![dst isKindOfClass:[N48Buffer class]]) { [_cb n48Fail:@"blit copyFromTexture:toBuffer: bad classes"]; return; }
    N48Texture *t = src; N48Buffer *b = dst;
    [_cb n48Retain:t]; [_cb n48Retain:b];
    if ((t.pixelFormat==260 || t.pixelFormat==261) && atomic_load_explicit(&n48gl_live,memory_order_relaxed)) { [self n48GL108Copy:t buffer:b offset:doff row:bpr image:bpi slice:ss level:sl origin:so size:sz option:0 upload:NO]; return; }
    if ([t n48IsDS]) { [self n48DepthStencilOptionCopy:t buffer:b offset:doff row:bpr image:bpi slice:ss level:sl origin:so size:sz option:0 upload:NO]; return; }
    if (![t n48CopyAspect] || [t n48Samples] > 1) { [_cb n48Fail:@"blit copyFromTexture:toBuffer: a combined depth/stencil texture or a multisample texture cannot be copied to a buffer here"]; return; }   // bundle 10
    if (!n48_blit_region_ok(t, so, sz, sl, ss, "blit copyFromTexture:toBuffer:")) { [_cb n48Fail:@"blit copyFromTexture:toBuffer: region outside the texture level"]; return; }
    if ([t n48IsBC]) {
        n48bc_pitch p;
        if ([t device]!=[_cb device] || [b device]!=[_cb device] ||
            !n48bc_pitches([t bytesPerPixel],sz.width,sz.height,sz.depth,bpr,bpi,1,&p) ||
            !n48bc_range([b length],doff,p.span,[t bytesPerPixel])) {
            [_cb n48Fail:@"BC buffer copy requires valid block pitches, block-aligned bounded buffer range and same-device resources"]; return;
        }
    }
    n48_ios_use(_cb, t, YES, NO);
    VkCommandBuffer cmd = [_cb vk];
    n48_tex_to(cmd, t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy bic = n48_bic(t, doff, bpr, bpi, sl, ss, so, sz);
    vkCmdCopyImageToBuffer(cmd, [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [b vkBuffer], 1, &bic);
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                           .dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
}
- (void)copyFromBuffer:(id)src sourceOffset:(NSUInteger)so sourceBytesPerRow:(NSUInteger)bpr sourceBytesPerImage:(NSUInteger)bpi sourceSize:(MTLSize)sz
             toTexture:(id)dst destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl destinationOrigin:(MTLOrigin)dorg {
    if (!src || !dst) { N48_ONCE("blit copyFromBuffer:toTexture: nil source or destination: this copy is skipped (Metal 140; a resource this bundle refused to create?)"); return; }
    if (![src isKindOfClass:[N48Buffer class]] || ![dst isKindOfClass:[N48Texture class]]) { [_cb n48Fail:@"blit copyFromBuffer:toTexture: bad classes"]; return; }
    N48Texture *t = dst; [_cb n48Retain:src]; [_cb n48Retain:t];
    if ((t.pixelFormat==260 || t.pixelFormat==261) && atomic_load_explicit(&n48gl_live,memory_order_relaxed)) { [self n48GL108Copy:t buffer:src offset:so row:bpr image:bpi slice:ds level:dl origin:dorg size:sz option:0 upload:YES]; return; }
    if ([t n48IsDS]) { [self n48DepthStencilOptionCopy:t buffer:src offset:so row:bpr image:bpi slice:ds level:dl origin:dorg size:sz option:0 upload:YES]; return; }
    if (![t n48CopyAspect] || [t n48Samples] > 1) { [_cb n48Fail:@"blit copyFromBuffer:toTexture: a combined depth/stencil texture or a multisample texture cannot be filled from a buffer here"]; return; }   // bundle 10
    if (bpr % [t bytesPerPixel]) { [_cb n48Fail:@"blit copyFromBuffer:toTexture: bytesPerRow is not a multiple of the pixel size"]; return; }
    if (!n48_blit_region_ok(t, dorg, sz, dl, ds, "blit copyFromBuffer:toTexture:")) { [_cb n48Fail:@"blit copyFromBuffer:toTexture: region outside the texture level"]; return; }
    if ([t n48IsBC]) {
        n48bc_pitch p;
        if ([t device]!=[_cb device] || [src device]!=[_cb device] ||
            !n48bc_pitches([t bytesPerPixel],sz.width,sz.height,sz.depth,bpr,bpi,1,&p) ||
            !n48bc_range([src length],so,p.span,[t bytesPerPixel])) {
            [_cb n48Fail:@"BC buffer copy requires valid block pitches, block-aligned bounded buffer range and same-device resources"]; return;
        }
    }
    n48_ios_usek(_cb, t, YES, YES, N48DF_W_BLIT);
    VkCommandBuffer cmd = [_cb vk];
    n48_tex_to(cmd, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy bic = n48_bic(t, so, bpr, bpi, dl, ds, dorg, sz);
    vkCmdCopyBufferToImage(cmd, [(N48Buffer *)src vkBuffer], [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    n48_full_barrier(cmd);
}
- (void)copyFromTexture:(id)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)sz
              toTexture:(id)dst destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl destinationOrigin:(MTLOrigin)dorg {
    if (!src || !dst) { N48_ONCE("blit copyFromTexture:toTexture: nil source or destination: this copy is skipped (Metal 140; a resource this bundle refused to create?)"); return; }
    if (![src isKindOfClass:[N48Texture class]] || ![dst isKindOfClass:[N48Texture class]]) { [_cb n48Fail:@"blit copyFromTexture:toTexture: bad classes"]; return; }
    N48Texture *a = src, *b = dst; [_cb n48Retain:a]; [_cb n48Retain:b];
    if ([a n48IsBC] || [b n48IsBC]) {
        // Rise of the Tomb Raider streams its BC textures with texture-to-texture copies; 336 of them were refused in
        // one start and each refusal failed the whole command buffer (never submitted), so everything encoded with it was lost.
        // Accepted now, as Metal and vkCmdCopyImage do: the two formats of one compatibility class (the sRGB twin, BC4 / BC5 unorm <-> snorm,
        // BC6H float <-> ufloat: Metal's enum pairs them as 2k / 2k + 1), and different texture types as long as both are 2D-layered or both
        // are 3D (a 2D texture copied into a slice of an array or a face of a cube). What is still not possible is SKIPPED with a line that
        // says why, instead of failing the command buffer.
        const BOOL sameClass = [a vkFormat] == [b vkFormat] || ((unsigned long)[a pixelFormat] >> 1) == ((unsigned long)[b pixelFormat] >> 1);
        const BOOL a3d = [a textureType] == MTLTextureType3D, b3d = [b textureType] == MTLTextureType3D;
        if (![a n48IsBC] || ![b n48IsBC] || !sameClass || [a vkImage]==[b vkImage] || a3d != b3d || [a device]!=[_cb device] || [b device]!=[_cb device]) {
            N48LOGR("blit copyFromTexture:toTexture: BC copy SKIPPED: source pf %lu type %lu (BC %d), destination pf %lu type %lu (BC %d), same image %d, same device %d",
                    (unsigned long)[a pixelFormat], (unsigned long)[a textureType], (int)[a n48IsBC], (unsigned long)[b pixelFormat], (unsigned long)[b textureType], (int)[b n48IsBC],
                    (int)([a vkImage]==[b vkImage]), (int)([a device]==[_cb device] && [b device]==[_cb device]));
            return;
        }
    }
    if (n48dl_on()) { char t[400] = ""; n48dl_tex(t, sizeof t, 's', (int)sl, a); n48dl_tex(t, sizeof t, 'd', (int)dl, b); n48dl_put("B%s\n", t); }
    if ([a n48Aspects] != [b n48Aspects] || [a n48Samples] != [b n48Samples]) { [_cb n48Fail:@"blit copyFromTexture:toTexture: the textures differ in aspects (colour / depth / stencil) or sample count"]; return; }   // bundle 10
    // (tests/card/suite bc_copy_rounded_small_levels) a Direct3D-style engine copies the small levels of a BC texture with
    // a BLOCK-ROUNDED size (4x4 from a 2x2 or 1x1 level; Rise of the Tomb Raider: 84 such copies per start). The size is clamped to the
    // edge of both levels, which is what the copy means and what vkCmdCopyImage accepts. A region that is still not possible is SKIPPED with
    // its numbers; it no longer fails the command buffer (a failed command buffer is never submitted: everything encoded with it was lost).
    if ([a n48IsBC] && [b n48IsBC] && sl < [a mipmapLevelCount] && dl < [b mipmapLevelCount]) {
        const NSUInteger aw = MAX((NSUInteger)1, a.width >> sl), ah = MAX((NSUInteger)1, a.height >> sl), bw = MAX((NSUInteger)1, b.width >> dl), bh = MAX((NSUInteger)1, b.height >> dl);
        MTLSize c = sz;
        if (so.x < aw && c.width > aw - so.x) c.width = aw - so.x;
        if (so.y < ah && c.height > ah - so.y) c.height = ah - so.y;
        if (dorg.x < bw && c.width > bw - dorg.x) c.width = bw - dorg.x;
        if (dorg.y < bh && c.height > bh - dorg.y) c.height = bh - dorg.y;
        if (c.width != sz.width || c.height != sz.height) {
            N48LOGR("blit copyFromTexture:toTexture: BC size %lux%lu clamped to %lux%lu (source level %lu is %lux%lu, destination level %lu is %lux%lu)", (unsigned long)sz.width, (unsigned long)sz.height,
                    (unsigned long)c.width, (unsigned long)c.height, (unsigned long)sl, (unsigned long)aw, (unsigned long)ah, (unsigned long)dl, (unsigned long)bw, (unsigned long)bh);
            sz = c;
        }
    }
    if (!n48_blit_region_ok(a, so, sz, sl, ss, "blit copyFromTexture:toTexture: (source)") || !n48_blit_region_ok(b, dorg, sz, dl, ds, "blit copyFromTexture:toTexture: (destination)")) {
        N48LOGR("blit copyFromTexture:toTexture: copy SKIPPED (region outside a level): source %lux%lu level %lu slice %lu origin %lu,%lu,%lu, destination %lux%lu level %lu slice %lu origin %lu,%lu,%lu, size %lux%lux%lu",
                (unsigned long)a.width, (unsigned long)a.height, (unsigned long)sl, (unsigned long)ss, (unsigned long)so.x, (unsigned long)so.y, (unsigned long)so.z,
                (unsigned long)b.width, (unsigned long)b.height, (unsigned long)dl, (unsigned long)ds, (unsigned long)dorg.x, (unsigned long)dorg.y, (unsigned long)dorg.z,
                (unsigned long)sz.width, (unsigned long)sz.height, (unsigned long)sz.depth);
        return; }
    n48_ios_use(_cb, a, YES, NO); [_cb n48SHInRP:YES]; n48_ios_usek(_cb, b, YES, YES, N48DF_W_BLIT); [_cb n48SHInRP:NO];   // Rows of the region (see copyFromBuffer)
    { struct n48sh_e *se_ = [b n48Shadow]; if (se_) { if (dl == 0) [_cb n48SHRows:se_ y0:(int32_t)dorg.y y1:(int32_t)(dorg.y + sz.height)]; else [_cb n48SHWrite:se_ need:NO]; } }
    VkCommandBuffer cmd = [_cb vk];
    BOOL a3 = [a textureType] == MTLTextureType3D, b3 = [b textureType] == MTLTextureType3D;
    n48_tex_to(cmd, a, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    n48_tex_to(cmd, b, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy ic = { .srcSubresource = { [a n48Aspects], (uint32_t)sl + [a n48ViewLevel], a3 ? 0 : (uint32_t)ss + [a n48ViewSlice], 1 }, .srcOffset = { (int32_t)so.x, (int32_t)so.y, a3 ? (int32_t)so.z : 0 },
        .dstSubresource = { [b n48Aspects], (uint32_t)dl + [b n48ViewLevel], b3 ? 0 : (uint32_t)ds + [b n48ViewSlice], 1 }, .dstOffset = { (int32_t)dorg.x, (int32_t)dorg.y, b3 ? (int32_t)dorg.z : 0 },
        .extent = { (uint32_t)sz.width, (uint32_t)sz.height, (a3 || b3) ? (uint32_t)sz.depth : 1 } };
    vkCmdCopyImage(cmd, [a vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [b vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ic);
    n48_full_barrier(cmd);
}
- (void)copyFromBuffer:(id)src sourceOffset:(NSUInteger)so toBuffer:(id)dst destinationOffset:(NSUInteger)doff size:(NSUInteger)size {
    if (!src || !dst) { N48_ONCE("blit copyFromBuffer:toBuffer: nil source or destination: this copy is skipped (Metal 140; a resource this bundle refused to create?)"); return; }
    if (![src isKindOfClass:[N48Buffer class]] || ![dst isKindOfClass:[N48Buffer class]]) { [_cb n48Fail:@"blit copyFromBuffer:toBuffer: bad classes"]; return; }
    [_cb n48Retain:src]; [_cb n48Retain:dst];
    if ([_cb n48LinAny]) { [_cb n48LinBufUse:src written:NO]; [_cb n48LinBufUse:dst written:YES]; }
    VkBufferCopy bc = { so, doff, size };
    vkCmdCopyBuffer([_cb vk], [(N48Buffer *)src vkBuffer], [(N48Buffer *)dst vkBuffer], 1, &bc);
    n48_full_barrier([_cb vk]);
}
- (void)fillBuffer:(id)buf range:(NSRange)r value:(uint8_t)v {
    if (![buf isKindOfClass:[N48Buffer class]]) { [_cb n48Fail:@"blit fillBuffer: bad class"]; return; }
    [_cb n48Retain:buf];
    if ([_cb n48LinAny]) [_cb n48LinBufUse:buf written:YES];
    uint32_t w = v * 0x01010101u;
    vkCmdFillBuffer([_cb vk], [(N48Buffer *)buf vkBuffer], r.location, r.length, w);
    n48_full_barrier([_cb vk]);
}
- (void)updateFence:(id)f { (void)f; N48_ONCE("blit updateFence: ordered by submission order; ignored"); }
- (void)waitForFence:(id)f { (void)f; N48_ONCE("blit waitForFence: ordered by submission order; ignored"); }
N48_ENCODER_NOOPS
// m11h9: a box-filtered chain, level L-1 -> L with vkCmdBlitImage (linear filter when RADV can filter the format, else nearest) inside one GENERAL-layout image (source and
// destination are different levels, so the regions never overlap); each blit is ordered after the previous by a full memory barrier.
- (void)generateMipmapsForTexture:(id)tex {
    if (![tex isKindOfClass:[N48Texture class]]) { [_cb n48Fail:@"blit generateMipmapsForTexture: bad class"]; return; }
    N48Texture *t = tex; uint32_t nl = (uint32_t)[t mipmapLevelCount];   // A view's own levels and slices (a root: all of them, as before)
    const uint32_t gl0 = [t n48ViewLevel], gs0 = [t n48ViewSlice], gsn = [t n48IsView] ? [t n48SliceCount] : [t n48Layers];
    if ([t n48IsBC]) { [_cb n48Fail:@"generateMipmapsForTexture: compressed BC mipmaps must be supplied by the application"]; return; }
    if ([t n48IsDS] || [t n48Samples] > 1) { [_cb n48Fail:@"blit generateMipmapsForTexture: depth/stencil and multisample textures cannot be mip-mapped here"]; return; }   // bundle 10
    if (nl <= 1) { N48_ONCE("generateMipmapsForTexture: the texture has a single level; nothing to generate"); return; }
    VkFormatProperties fp = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd, [t vkFormat], &fp);
    if ((fp.optimalTilingFeatures & (VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT)) != (VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
        [_cb n48Fail:[NSString stringWithFormat:@"generateMipmapsForTexture: vk format %d cannot be blitted on RADV (features 0x%x)", [t vkFormat], fp.optimalTilingFeatures]]; return; }
    VkFilter fl = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    [_cb n48Retain:t];
    VkCommandBuffer cmd = [_cb vk];
    n48_tex_to(cmd, t, VK_IMAGE_LAYOUT_GENERAL);
    for (uint32_t L = 1; L < nl; L++) {
        n48_full_barrier(cmd);
        int32_t sw = (int32_t)MAX((NSUInteger)1, [t width] >> (L - 1)), sh = (int32_t)MAX((NSUInteger)1, [t height] >> (L - 1)), sd = (int32_t)MAX((NSUInteger)1, [t depth] >> (L - 1));
        int32_t dw = (int32_t)MAX((NSUInteger)1, [t width] >> L), dh = (int32_t)MAX((NSUInteger)1, [t height] >> L), dd = (int32_t)MAX((NSUInteger)1, [t depth] >> L);
        VkImageBlit bl = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, gl0 + L - 1, gs0, gsn }, .srcOffsets = { { 0, 0, 0 }, { sw, sh, sd } },
                           .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, gl0 + L, gs0, gsn }, .dstOffsets = { { 0, 0, 0 }, { dw, dh, dd } } };
        vkCmdBlitImage(cmd, [t vkImage], VK_IMAGE_LAYOUT_GENERAL, [t vkImage], VK_IMAGE_LAYOUT_GENERAL, 1, &bl, fl);
    }
    n48_full_barrier(cmd);
    N48LOG("blit generateMipmapsForTexture: %u levels of %lux%lux%lu (vk format %d, %s filter)", nl, (unsigned long)[t width], (unsigned long)[t height], (unsigned long)[t depth], [t vkFormat], fl == VK_FILTER_LINEAR ? "linear" : "nearest");
}
- (void)copyFromTexture:(id)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl toTexture:(id)dst destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl sliceCount:(NSUInteger)nsl levelCount:(NSUInteger)nlv {   // census
    if (!src || !dst) { N48_ONCE("blit copyFromTexture (slices / levels): nil source or destination: skipped"); return; }
    if (![src isKindOfClass:[N48Texture class]] || ![dst isKindOfClass:[N48Texture class]]) { N48_ONCE("blit copyFromTexture (slices / levels): bad classes: skipped"); return; }
    N48Texture *a = src, *b = dst;
    for (NSUInteger lv = 0; lv < nlv; lv++) {
        if (sl + lv >= [a mipmapLevelCount] || dl + lv >= [b mipmapLevelCount]) break;
        const NSUInteger w = MAX((NSUInteger)1, a.width >> (sl + lv)), h = MAX((NSUInteger)1, a.height >> (sl + lv)), d = MAX((NSUInteger)1, a.depth >> (sl + lv));
        for (NSUInteger k = 0; k < nsl; k++)
            [self copyFromTexture:a sourceSlice:ss + k sourceLevel:sl + lv sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, d) toTexture:b destinationSlice:ds + k destinationLevel:dl + lv destinationOrigin:MTLOriginMake(0, 0, 0)];
    }
}
- (void)copyFromTexture:(id)src toTexture:(id)dst {
    // The whole-texture copy is every slice and every mip level the two textures have in common (Metal's rule), BC textures
    // included. It was level 0 of slice 0 only, and for a BC texture it failed the whole command buffer.
    if (!src || !dst) { N48_ONCE("blit copyFromTexture:toTexture: (whole texture) nil source or destination: skipped"); return; }
    if (![src isKindOfClass:[N48Texture class]] || ![dst isKindOfClass:[N48Texture class]]) { [_cb n48Fail:@"blit copyFromTexture:toTexture: bad source class"]; return; }
    N48Texture *a = src, *b = dst;
    const NSUInteger la = MAX((NSUInteger)1, [a mipmapLevelCount]), lb = MAX((NSUInteger)1, [b mipmapLevelCount]), levels = MIN(la, lb);
    const BOOL cubeA = [a textureType] == MTLTextureTypeCube || [a textureType] == MTLTextureTypeCubeArray, cubeB = [b textureType] == MTLTextureTypeCube || [b textureType] == MTLTextureTypeCubeArray;
    const BOOL is3D = [a textureType] == MTLTextureType3D;
    const NSUInteger sa = is3D ? 1 : MAX((NSUInteger)1, [a arrayLength]) * (cubeA ? 6 : 1), sb = [b textureType] == MTLTextureType3D ? 1 : MAX((NSUInteger)1, [b arrayLength]) * (cubeB ? 6 : 1), slices = MIN(sa, sb);
    for (NSUInteger l = 0; l < levels; l++) {
        const MTLSize sz = MTLSizeMake(MAX((NSUInteger)1, [a width] >> l), MAX((NSUInteger)1, [a height] >> l), is3D ? MAX((NSUInteger)1, [a depth] >> l) : 1);
        for (NSUInteger sl = 0; sl < slices; sl++)
            [self copyFromTexture:a sourceSlice:sl sourceLevel:l sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:sz toTexture:b destinationSlice:sl destinationLevel:l destinationOrigin:MTLOriginMake(0, 0, 0)];
    }
}
static void *(*n48dp_test_region_calloc)(size_t count, size_t size);
N48_SHARED void n48dp_set_test_region_calloc(void *(*fn)(size_t, size_t));
void n48dp_set_test_region_calloc(void *(*fn)(size_t, size_t)) { n48dp_test_region_calloc = fn; }

// the MTLBlitOption variants: option 0 (none) = the plain call; DepthFromDepthStencil (1) and StencilFromDepthStencil (2) select the aspect of a depth/stencil texture; PVRTC row-linear options are not supported
- (void)n48DepthStencilOptionCopy:(id)tex buffer:(id)buf offset:(NSUInteger)off row:(NSUInteger)bpr image:(NSUInteger)bpi
                            slice:(NSUInteger)slc level:(NSUInteger)lvl origin:(MTLOrigin)org size:(MTLSize)sz
                           option:(NSUInteger)opt upload:(BOOL)upload {
    (void)bpi;
    const char *op = upload ? "blit copyFromBuffer:toTexture:options:" : "blit copyFromTexture:toBuffer:options:";
    if (!tex || !buf) { N48_ONCE("blit depth/stencil options copy: nil source or destination: skipped (Metal 140)"); return; }
    if (![tex isKindOfClass:[N48Texture class]] || ![buf isKindOfClass:[N48Buffer class]]) {
        [_cb n48Fail:[NSString stringWithFormat:@"%s bad classes", op]]; return;
    }
    N48Texture *t = tex; N48Buffer *b = buf;
    unsigned asp = 0, bpp = 0; uint32_t rowTexels = 0;
    if (!n48dp_blit_option_aspect((unsigned long)t.pixelFormat, (unsigned)[t n48Aspects], (unsigned long)opt, &asp, &bpp)) {
        [_cb n48Fail:[NSString stringWithFormat:@"%s blit options are not supported", op]]; return;
    }
    if ([t device] != [_cb device] || [b device] != [_cb device] || [t n48Samples] > 1 ||
        [t textureType] == MTLTextureType3D ||
        !n48_blit_region_ok(t, org, sz, lvl, slc, op)) {
        [_cb n48Fail:[NSString stringWithFormat:@"%s invalid depth/stencil sample count, region or buffer layout", op]]; return;
    }
    if ((off & 3u) == 0) {
        if (!n48dp_blit_buffer_ok(sz.width, sz.height, sz.depth, bpp, bpr, off, [b length], &rowTexels)) {
            [_cb n48Fail:[NSString stringWithFormat:@"%s invalid depth/stencil sample count, region or buffer layout", op]]; return;
        }
        [_cb n48Retain:t]; [_cb n48Retain:b];
        if (upload) n48_ios_usek(_cb, t, YES, YES, N48DF_W_BLIT);
        else n48_ios_use(_cb, t, YES, NO);
        VkCommandBuffer cmd = [_cb vk];
        VkImageLayout lay = upload ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        n48_tex_to(cmd, t, lay);
        VkBufferImageCopy bic = {
            .bufferOffset = off,
            .bufferRowLength = rowTexels,
            .bufferImageHeight = 0,
            .imageSubresource = { asp, (uint32_t)lvl + [t n48ViewLevel], n48td_base_layer(NO, slc) + [t n48ViewSlice], 1 },
            .imageOffset = { (int32_t)org.x, (int32_t)org.y, 0 },
            .imageExtent = { (uint32_t)sz.width, (uint32_t)sz.height, 1 },
        };
        if (upload) {
            vkCmdCopyBufferToImage(cmd, [b vkBuffer], [t vkImage], lay, 1, &bic);
            n48_full_barrier(cmd);
        } else {
            vkCmdCopyImageToBuffer(cmd, [t vkImage], lay, [b vkBuffer], 1, &bic);
            VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                   .dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        }
        return;
    }
    uint64_t effRow = 0, rowBytes = 0, tightBytes = 0;
    if (!n48dp_blit_metal_layout_ok(sz.width, sz.height, sz.depth, bpp, bpr, off, [b length], &rowTexels, &effRow, &rowBytes, &tightBytes)) {
        [_cb n48Fail:[NSString stringWithFormat:@"%s invalid depth/stencil sample count, region or buffer layout", op]]; return;
    }
    uint64_t stageBytes = 0; uint32_t regionCount = 0; int needHeap = 0;
    if (!n48dp_blit_stage_plan(sz.height, effRow, rowBytes, tightBytes, sizeof(VkBufferCopy), &stageBytes, &regionCount, &needHeap) ||
        stageBytes > N48_MAX_BUFFER_LENGTH) {
        [_cb n48Fail:[NSString stringWithFormat:@"%s depth/stencil staging size overflow", op]]; return;
    }
    VkBufferCopy stackRegion = {
        .srcOffset = upload ? (VkDeviceSize)off : 0,
        .dstOffset = upload ? 0 : (VkDeviceSize)off,
        .size = (VkDeviceSize)tightBytes,
    };
    VkBufferCopy *heapRegions = NULL;
    const VkBufferCopy *regions = &stackRegion;
    if (needHeap) {
        void *(*allocFn)(size_t, size_t) = n48dp_test_region_calloc ? n48dp_test_region_calloc : calloc;
        heapRegions = (VkBufferCopy *)allocFn((size_t)regionCount, sizeof(VkBufferCopy));
        if (!heapRegions) {
            [_cb n48Fail:[NSString stringWithFormat:@"%s depth/stencil staging region allocation failed", op]]; return;
        }
        for (uint32_t y = 0; y < regionCount; y++) {
            const VkDeviceSize userRowOff = (VkDeviceSize)off + (VkDeviceSize)y * (VkDeviceSize)effRow;
            const VkDeviceSize stageRowOff = (VkDeviceSize)y * (VkDeviceSize)rowBytes;
            heapRegions[y] = (VkBufferCopy){
                .srcOffset = upload ? userRowOff : stageRowOff,
                .dstOffset = upload ? stageRowOff : userRowOff,
                .size = (VkDeviceSize)rowBytes,
            };
        }
        regions = heapRegions;
    }
    NSError *stageErr = nil;
    id dev = [_cb device];
    N48Buffer *stage = [dev isKindOfClass:[Navi48Device class]]
        ? [[N48Buffer alloc] initWithDevice:dev length:(NSUInteger)stageBytes options:MTLResourceStorageModePrivate | N48_OPT_NOZERO error:&stageErr]
        : [(id)dev newBufferWithLength:(NSUInteger)stageBytes options:MTLResourceStorageModePrivate];
    if (!stage || ![stage isKindOfClass:[N48Buffer class]]) {
        free(heapRegions);
        [_cb n48Fail:[NSString stringWithFormat:@"%s depth/stencil staging buffer allocation failed", op]]; return;
    }
    [_cb n48Retain:t]; [_cb n48Retain:b]; [_cb n48Retain:stage];
    if (upload) n48_ios_usek(_cb, t, YES, YES, N48DF_W_BLIT);
    else n48_ios_use(_cb, t, YES, NO);
    VkCommandBuffer cmd = [_cb vk];
    VkImageLayout lay = upload ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    n48_tex_to(cmd, t, lay);
    VkBufferImageCopy bic = {
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = { asp, (uint32_t)lvl + [t n48ViewLevel], n48td_base_layer(NO, slc) + [t n48ViewSlice], 1 },
        .imageOffset = { (int32_t)org.x, (int32_t)org.y, 0 },
        .imageExtent = { (uint32_t)sz.width, (uint32_t)sz.height, 1 },
    };
    const VkMemoryBarrier xferMb = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
    };
    if (upload) {
        vkCmdCopyBuffer(cmd, [b vkBuffer], [stage vkBuffer], regionCount, regions);
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &xferMb, 0, NULL, 0, NULL);
        vkCmdCopyBufferToImage(cmd, [stage vkBuffer], [t vkImage], lay, 1, &bic);
        n48_full_barrier(cmd);
    } else {
        vkCmdCopyImageToBuffer(cmd, [t vkImage], lay, [stage vkBuffer], 1, &bic);
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &xferMb, 0, NULL, 0, NULL);
        vkCmdCopyBuffer(cmd, [stage vkBuffer], [b vkBuffer], regionCount, regions);
        VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                               .dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    }
    free(heapRegions);
}
- (void)copyFromTexture:(id)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)sz
               toBuffer:(id)dst destinationOffset:(NSUInteger)doff destinationBytesPerRow:(NSUInteger)bpr destinationBytesPerImage:(NSUInteger)bpi options:(NSUInteger)o {
    if (o && atomic_load_explicit(&n48gl_live,memory_order_relaxed)) { [self n48GL108Copy:src buffer:dst offset:doff row:bpr image:bpi slice:ss level:sl origin:so size:sz option:o upload:NO]; return; }
    if (o) { [self n48DepthStencilOptionCopy:src buffer:dst offset:doff row:bpr image:bpi slice:ss level:sl origin:so size:sz option:o upload:NO]; return; }
    [self copyFromTexture:src sourceSlice:ss sourceLevel:sl sourceOrigin:so sourceSize:sz toBuffer:dst destinationOffset:doff destinationBytesPerRow:bpr destinationBytesPerImage:bpi];
}
- (void)copyFromBuffer:(id)src sourceOffset:(NSUInteger)so sourceBytesPerRow:(NSUInteger)bpr sourceBytesPerImage:(NSUInteger)bpi sourceSize:(MTLSize)sz
             toTexture:(id)dst destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl destinationOrigin:(MTLOrigin)dorg options:(NSUInteger)o {
    if (o && atomic_load_explicit(&n48gl_live,memory_order_relaxed)) { [self n48GL108Copy:dst buffer:src offset:so row:bpr image:bpi slice:ds level:dl origin:dorg size:sz option:o upload:YES]; return; }
    if (o) { [self n48DepthStencilOptionCopy:dst buffer:src offset:so row:bpr image:bpi slice:ds level:dl origin:dorg size:sz option:o upload:YES]; return; }
    [self copyFromBuffer:src sourceOffset:so sourceBytesPerRow:bpr sourceBytesPerImage:bpi sourceSize:sz toTexture:dst destinationSlice:ds destinationLevel:dl destinationOrigin:dorg];
}
- (void)copyFromTexture:(id)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)sz
              toTexture:(id)dst destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl destinationOrigin:(MTLOrigin)dorg options:(NSUInteger)o {
    if (o) { [_cb n48Fail:@"blit copyFromTexture:toTexture:options: blit options are not supported"]; return; }
    [self copyFromTexture:src sourceSlice:ss sourceLevel:sl sourceOrigin:so sourceSize:sz toTexture:dst destinationSlice:ds destinationLevel:dl destinationOrigin:dorg];
}
// Managed resources are host-visible coherent memory (nothing to flush), except a Metal 200 twin buffer and the linear textures over one.
- (void)synchronizeResource:(id)r {
    N48Buffer *b = [r isKindOfClass:[N48Buffer class]] ? (N48Buffer *)r : [r isKindOfClass:[N48Texture class]] ? [(N48Texture *)r n48HostBuf] : nil;
    if (!b || ![b n48Twin] || _ended || [_cb n48Error]) return;
    [_cb n48Retain:b]; [_cb n48TwinFlush:b]; [b n48TwinToHost:[_cb vk]];
}
- (void)synchronizeTexture:(id)t slice:(NSUInteger)s level:(NSUInteger)l { (void)s; (void)l; [self synchronizeResource:t]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding {
    if (_ended) return;
    _ended = YES;
    n48_full_barrier([_cb vk]);
    [_cb n48MarkHeadBarrier];
    if (_ptq) n48pt_end(_cb, _ptq - 1u, @"B");
    n48ctr_end(self,_cb); // M77 descriptor end samples, outside render pass
    N48LOGR("N48BlitEncoder endEncoding");   // Rate-limited (ETS2: ~600 a second)
    [super endEncoding];
}
@end

@implementation N48CommandBuffer (Encoders)
- (id)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d {
    N48LOGR("cb renderCommandEncoderWithDescriptor:"); [self n48Ser243];
    return [[N48RenderEncoder alloc] initWithCommandBuffer:self descriptor:d];
}
- (id)blitCommandEncoder {
    N48LOGR("cb blitCommandEncoder"); [self n48Ser243];
    return [[N48BlitEncoder alloc] initWithCommandBuffer:self blit:0];
}
- (id)blitCommandEncoderWithDescriptor:(id)d { id e=[self blitCommandEncoder]; n48ctr_begin(e,self,d,2); return e; }
- (id)computeCommandEncoder { N48LOGR("cb computeCommandEncoder"); [self n48Ser243]; return [[N48ComputeEncoder alloc] initWithCommandBuffer:self compute:0]; }
- (id)computeCommandEncoderWithDescriptor:(id)d { id e=[self computeCommandEncoder]; n48ctr_begin(e,self,d,1); return e; }
- (id)computeCommandEncoderWithDispatchType:(NSUInteger)t { (void)t; return [self computeCommandEncoder]; }
@end
