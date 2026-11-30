// n48_icb_impl.inc — roadmap-4k160 "Metal 61": indirect command buffers. Included once by Navi48Device.m after the three encoders.
// The contract is in n48_icb.h: commands are recorded on the CPU and REPLAYED at encode time through the encoder's own direct
// draw / dispatch methods; nothing here talks to Vulkan. Not behind a switch: the code runs only when an application creates an
// indirect command buffer (WindowServer never does).
#include "n48_icb.h"

// One recorded command. The owner's limits are copied in so that a command object the application keeps needs no back pointer.
@interface N48ICBCommand : NSObject {
@public
    enum n48icb_kind kind; uint64_t types; uint32_t maxBind[4];   // [0] vertex / kernel, [1] fragment
    id pso;                                                        // N48RenderPipelineState or N48ComputePipelineState
    id buf[4][N48ICB_MAX_BUFFERS]; NSUInteger off[4][N48ICB_MAX_BUFFERS]; N48M77ICBDraw *m77;
    MTLPrimitiveType prim; NSUInteger start, count, instances, baseInstance; NSInteger baseVertex;
    MTLIndexType indexType; id indexBuffer; NSUInteger indexOffset;
    MTLSize grid, tpt;
    id dss; BOOL hasDss, hasBias, hasClip, hasCull, hasWind, hasFill; float bias[3]; NSUInteger clip, cull, wind, fill;
    uint32_t tgm[31]; BOOL hasTgm;   // Metal 208: per-command threadgroup memory lengths (compute)
}
- (instancetype)initWithTypes:(uint64_t)t maxVertex:(uint32_t)mv maxFragment:(uint32_t)mf;
- (N48ICBCommand *)n48Copy;
@end
@implementation N48ICBCommand
- (instancetype)initWithTypes:(uint64_t)t maxVertex:(uint32_t)mv maxFragment:(uint32_t)mf { self = [super init]; if (!self) return nil; types = t; maxBind[0] = mv; maxBind[1] = mf; return self; }
N48_DNR(N48ICBCommand)
- (void)reset {
    m77=nil;
    kind = N48ICB_EMPTY; pso = nil; indexBuffer = nil; dss = nil;
    for (unsigned s = 0; s < 4; s++) for (unsigned i = 0; i < N48ICB_MAX_BUFFERS; i++) { buf[s][i] = nil; off[s][i] = 0; }
    hasDss = hasBias = hasClip = hasCull = hasWind = hasFill = NO;
    memset(tgm, 0, sizeof tgm); hasTgm = NO;   // Metal 208
}
- (N48ICBCommand *)n48Copy {
    N48ICBCommand *c = [[N48ICBCommand alloc] initWithTypes:types maxVertex:maxBind[0] maxFragment:maxBind[1]];
    c->m77=[m77 copy];c->maxBind[2]=maxBind[2];c->maxBind[3]=maxBind[3];
    c->kind = kind; c->pso = pso; c->prim = prim; c->start = start; c->count = count; c->instances = instances; c->baseInstance = baseInstance; c->baseVertex = baseVertex;
    c->indexType = indexType; c->indexBuffer = indexBuffer; c->indexOffset = indexOffset; c->grid = grid; c->tpt = tpt;
    for (unsigned s = 0; s < 4; s++) for (unsigned i = 0; i < N48ICB_MAX_BUFFERS; i++) { c->buf[s][i] = buf[s][i]; c->off[s][i] = off[s][i]; }
    c->dss = dss; c->hasDss = hasDss; c->hasBias = hasBias; c->hasClip = hasClip; c->hasCull = hasCull; c->hasWind = hasWind; c->hasFill = hasFill;
    memcpy(c->bias, bias, sizeof bias); c->clip = clip; c->cull = cull; c->wind = wind; c->fill = fill;
    memcpy(c->tgm, tgm, sizeof tgm); c->hasTgm = hasTgm;   // Metal 208
    return c;
}
- (void)n48Bind:(id)b offset:(NSUInteger)o index:(NSUInteger)i stage:(unsigned)s what:(const char *)what {
    if (b && ![b isKindOfClass:[N48Buffer class]]) { N48LOG("indirect command %s: not an N48Buffer; ignored", what); return; }
    if (!n48icb_bind_ok(i, maxBind[s])) { N48LOG("indirect command %s: index %lu is outside the descriptor's bind count %u; ignored", what, (unsigned long)i, maxBind[s]); return; }
    buf[s][i] = b; off[s][i] = o;
}
- (BOOL)n48Kind:(enum n48icb_kind)k what:(const char *)what {
    if (!n48icb_kind_allowed(types, k)) { N48LOG("indirect command %s: the buffer was not created for this command type (types %#llx); ignored", what, (unsigned long long)types); return NO; }
    m77=nil; kind = k; return YES;
}
- (BOOL)n48M77Kind:(uint64_t)t {
    if(!(types&t)){N48LOG("M77 ICB: command type absent from descriptor");return NO;}
    m77=[N48M77ICBDraw new];m77->type=t;kind=(enum n48icb_kind)(1000+t);return YES;
}
// ---- MTLIndirectRenderCommand
- (void)setRenderPipelineState:(id)p { if(p && ![p isKindOfClass:[N48RenderPipelineState class]])p=n48_m99_icb_pipeline(p) ?: p; if (p && ![p isKindOfClass:[N48RenderPipelineState class]]) { N48LOG("indirect command setRenderPipelineState: not an N48RenderPipelineState; ignored"); return; } pso = p; }
- (void)setVertexBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self n48Bind:b offset:o index:i stage:0 what:"setVertexBuffer"]; }
- (void)setFragmentBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self n48Bind:b offset:o index:i stage:1 what:"setFragmentBuffer"]; }
- (void)setVertexBuffer:(id)b offset:(NSUInteger)o attributeStride:(NSUInteger)st atIndex:(NSUInteger)i {
    if (st != NSUIntegerMax) N48_ONCE("indirect command setVertexBuffer:attributeStride: a dynamic stride is not implemented (the pipeline's stride is used)");
    [self n48Bind:b offset:o index:i stage:0 what:"setVertexBuffer"];
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi {
    if (![self n48Kind:N48ICB_DRAW what:"drawPrimitives"]) return;
    prim = t; start = s; count = c; instances = ic; baseInstance = bi;
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)c indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)o instanceCount:(NSUInteger)ic baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi {
    if (![ib isKindOfClass:[N48Buffer class]]) { N48LOG("indirect command drawIndexedPrimitives: the index buffer is not an N48Buffer; ignored"); return; }
    if (![self n48Kind:N48ICB_DRAW_INDEXED what:"drawIndexedPrimitives"]) return;
    prim = t; count = c; indexType = it; indexBuffer = ib; indexOffset = o; instances = ic; baseVertex = bv; baseInstance = bi;
}
- (void)drawPatches:(NSUInteger)n patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id)pib patchIndexBufferOffset:(NSUInteger)po instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi
    tessellationFactorBuffer:(id)tb tessellationFactorBufferOffset:(NSUInteger)to tessellationFactorBufferInstanceStride:(NSUInteger)ts {
    if(![self n48M77Kind:N48M77_PATCH])return;
    m77->cp=n;m77->start=ps;m77->count=pc;m77->patches=pib;m77->patchOffset=po;m77->instances=ic;m77->base=bi;m77->factors=tb;m77->factorOffset=to;m77->factorStride=ts;
}
- (void)drawIndexedPatches:(NSUInteger)n patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id)pib patchIndexBufferOffset:(NSUInteger)po controlPointIndexBuffer:(id)cb controlPointIndexBufferOffset:(NSUInteger)co
    instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi tessellationFactorBuffer:(id)tb tessellationFactorBufferOffset:(NSUInteger)to tessellationFactorBufferInstanceStride:(NSUInteger)ts {
    if(![self n48M77Kind:N48M77_INDEXED_PATCH])return;
    m77->cp=n;m77->start=ps;m77->count=pc;m77->patches=pib;m77->patchOffset=po;m77->indices=cb;m77->indexOffset=co;m77->instances=ic;m77->base=bi;m77->factors=tb;m77->factorOffset=to;m77->factorStride=ts;
}
- (void)setObjectThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i { (void)n; (void)i; [NSException raise:NSInvalidArgumentException format:@"M77 ICB: dynamic object threadgroup memory is unsupported by direct mesh replay"]; }
- (void)setObjectBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self n48Bind:b offset:o index:i stage:2 what:"setObjectBuffer"]; }
- (void)setMeshBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self n48Bind:b offset:o index:i stage:3 what:"setMeshBuffer"]; }
- (void)drawMeshThreadgroups:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)a threadsPerMeshThreadgroup:(MTLSize)b { if([self n48M77Kind:N48M77_MESH_GROUPS]) { m77->grid=g;m77->objectLocal=a;m77->meshLocal=b; } }
- (void)drawMeshThreads:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)a threadsPerMeshThreadgroup:(MTLSize)b { if([self n48M77Kind:N48M77_MESH_THREADS]) { m77->grid=g;m77->objectLocal=a;m77->meshLocal=b; } }
- (void)setBarrier {}      // commands are replayed in order, one after the other: every command already sees the ones before it
- (void)clearBarrier {}
- (void)setDepthStencilState:(id)s { dss = s; hasDss = YES; }
- (void)setDepthBias:(float)a slopeScale:(float)b clamp:(float)c { bias[0] = a; bias[1] = b; bias[2] = c; hasBias = YES; }
- (void)setDepthClipMode:(NSUInteger)m { clip = m; hasClip = YES; }
- (void)setCullMode:(NSUInteger)m { cull = m; hasCull = YES; }
- (void)setFrontFacingWinding:(NSUInteger)w { wind = w; hasWind = YES; }
- (void)setTriangleFillMode:(NSUInteger)m { fill = m; hasFill = YES; }
// ---- MTLIndirectComputeCommand
- (void)setComputePipelineState:(id)p { if(p && ![p isKindOfClass:[N48ComputePipelineState class]])p=n48_m99_icb_pipeline(p) ?: p; if (p && ![p isKindOfClass:[N48ComputePipelineState class]]) { N48LOG("indirect command setComputePipelineState: not an N48ComputePipelineState; ignored"); return; } pso = p; }
- (void)setKernelBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self n48Bind:b offset:o index:i stage:0 what:"setKernelBuffer"]; }
- (void)setKernelBuffer:(id)b offset:(NSUInteger)o attributeStride:(NSUInteger)st atIndex:(NSUInteger)i {
    if (st != NSUIntegerMax) N48_ONCE("indirect command setKernelBuffer:attributeStride: a dynamic stride is not implemented");
    [self n48Bind:b offset:o index:i stage:0 what:"setKernelBuffer"];
}
- (void)concurrentDispatchThreadgroups:(MTLSize)g threadsPerThreadgroup:(MTLSize)t { if ([self n48Kind:N48ICB_DISPATCH_GROUPS what:"concurrentDispatchThreadgroups"]) { grid = g; tpt = t; } }
- (void)concurrentDispatchThreads:(MTLSize)g threadsPerThreadgroup:(MTLSize)t { if ([self n48Kind:N48ICB_DISPATCH_THREADS what:"concurrentDispatchThreads"]) { grid = g; tpt = t; } }
- (void)setImageblockWidth:(NSUInteger)w height:(NSUInteger)h { (void)w; (void)h; N48_ONCE("indirect command setImageblockWidth:height: imageblocks are not implemented; ignored"); }
// Metal 208 (22 Nov 2026): kept per command and applied when the command is replayed (it was ignored: Geekbench 7's ICB kernels then ran
// with no threadgroup memory). Metal rounds to 16 bytes; the encoder checks the device limit when the command is replayed.
- (void)setThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i {
    if (i >= 31) { N48_ONCE("indirect command setThreadgroupMemoryLength: index >= 31 ignored"); return; }
    tgm[i] = (uint32_t)((n + 15u) & ~(NSUInteger)15u); hasTgm = YES;
}
- (void)setStageInRegion:(MTLRegion)r { (void)r; N48_ONCE("indirect command setStageInRegion: not implemented; ignored"); }
@end

@interface N48IndirectCommandBuffer : NSObject {
@public
    id _dev; NSString *_lbl; NSUInteger _count, _opts; uint64_t _types; enum n48icb_class _cls;
    BOOL _inhPso, _inhBuf, _inhDss, _inhBias, _inhClip, _inhCull, _inhWind, _inhFill; uint32_t _maxV, _maxF, _maxO, _maxM;
    NSMutableArray *_cmds; pthread_mutex_t _mu;
}
- (instancetype)initWithDevice:(id)dev descriptor:(MTLIndirectCommandBufferDescriptor *)d count:(NSUInteger)n options:(NSUInteger)o cls:(enum n48icb_class)cls;
- (N48ICBCommand *)n48Command:(NSUInteger)i create:(BOOL)create;
- (void)n48Reset:(NSRange)r;
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0));
@end
@implementation N48IndirectCommandBuffer
+ (void)load { Protocol *p = objc_getProtocol("MTLIndirectCommandBuffer"); if (p) class_addProtocol(self, p); p = objc_getProtocol("MTLResource"); if (p) class_addProtocol(self, p); }
- (instancetype)initWithDevice:(id)dev descriptor:(MTLIndirectCommandBufferDescriptor *)d count:(NSUInteger)n options:(NSUInteger)o cls:(enum n48icb_class)cls {
    self = [super init]; if (!self) return nil;
    _dev = dev; _count = n; _opts = o; _types = d.commandTypes; _cls = cls; _inhPso = d.inheritPipelineState; _inhBuf = d.inheritBuffers;
    _maxV = n48icb_bind_count(cls == N48ICB_COMPUTE ? d.maxKernelBufferBindCount : d.maxVertexBufferBindCount); _maxF = cls == N48ICB_COMPUTE ? 0 : n48icb_bind_count(d.maxFragmentBufferBindCount);
    if (@available(macOS 14.0, *)) { _Static_assert(MTLIndirectCommandTypeDrawMeshThreadgroups==N48M77_MESH_GROUPS && MTLIndirectCommandTypeDrawMeshThreads==N48M77_MESH_THREADS,"M77 mesh ICB bits"); _maxO=n48icb_bind_count(d.maxObjectBufferBindCount); _maxM=n48icb_bind_count(d.maxMeshBufferBindCount); }
    _inhDss = _inhBias = _inhClip = _inhCull = _inhWind = _inhFill = YES;
    if (@available(macOS 26.0, *)) {
        _inhDss = d.inheritDepthStencilState; _inhBias = d.inheritDepthBias; _inhClip = d.inheritDepthClipMode; _inhCull = d.inheritCullMode;
        _inhWind = d.inheritFrontFacingWinding; _inhFill = d.inheritTriangleFillMode;
    }
    _cmds = [NSMutableArray arrayWithCapacity:n]; for (NSUInteger i = 0; i < n; i++) [_cmds addObject:[NSNull null]];
    pthread_mutex_init(&_mu, NULL);
    N48LOG("N48IndirectCommandBuffer %p: %lu %s command(s), types %#llx, inherit pipeline %d buffers %d, binds %u / %u (commands are replayed on the CPU at encode time)",
           (__bridge void *)self, (unsigned long)n, cls == N48ICB_COMPUTE ? "compute" : "render", (unsigned long long)_types, _inhPso, _inhBuf, _maxV, _maxF);
    return self;
}
- (void)dealloc { pthread_mutex_destroy(&_mu); }
N48_DNR(N48IndirectCommandBuffer)
- (N48ICBCommand *)n48Command:(NSUInteger)i create:(BOOL)create {
    if (!n48icb_index_ok(_count, i)) return nil;
    pthread_mutex_lock(&_mu);
    id o = _cmds[i];
    if (o == [NSNull null]) { o = nil; if (create) { o = [[N48ICBCommand alloc] initWithTypes:_types maxVertex:_maxV maxFragment:_maxF]; ((N48ICBCommand *)o)->maxBind[2]=_maxO; ((N48ICBCommand *)o)->maxBind[3]=_maxM; _cmds[i] = o; } }
    pthread_mutex_unlock(&_mu);
    return o;
}
- (void)n48Reset:(NSRange)r {
    if (!n48icb_range_ok(_count, r.location, r.length)) { N48LOG("indirect command buffer reset: range %lu+%lu is outside %lu command(s); ignored", (unsigned long)r.location, (unsigned long)r.length, (unsigned long)_count); return; }
    pthread_mutex_lock(&_mu);
    for (NSUInteger i = r.location; i < r.location + r.length; i++) { id o = _cmds[i]; if (o != [NSNull null]) [(N48ICBCommand *)o reset]; }   // the application may hold the command object: reset it in place
    pthread_mutex_unlock(&_mu);
}
// ---- MTLIndirectCommandBuffer
- (NSUInteger)size { return _count; }
- (MTLResourceID)gpuResourceID { N48_ONCE("indirect command buffer gpuResourceID: commands encoded by a shader are not supported (commands are replayed on the CPU); answering 0"); return (MTLResourceID){ 0 }; }
- (void)resetWithRange:(NSRange)r { [self n48Reset:r]; }
- (id)indirectRenderCommandAtIndex:(NSUInteger)i {
    N48ICBCommand *c = _cls == N48ICB_RENDER ? [self n48Command:i create:YES] : nil;
    if (!c) N48LOG("indirectRenderCommandAtIndex:%lu: %s", (unsigned long)i, _cls == N48ICB_RENDER ? "index outside the buffer" : "this buffer holds compute commands");
    return c;
}
- (id)indirectComputeCommandAtIndex:(NSUInteger)i {
    N48ICBCommand *c = _cls == N48ICB_COMPUTE ? [self n48Command:i create:YES] : nil;
    if (!c) N48LOG("indirectComputeCommandAtIndex:%lu: %s", (unsigned long)i, _cls == N48ICB_COMPUTE ? "index outside the buffer" : "this buffer holds render commands");
    return c;
}
// ---- MTLResource (a CPU object: nothing to purge, no heap)
- (id)device { return _dev; }
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)cpuCacheMode { return MTLCPUCacheModeDefaultCache; }
- (NSUInteger)storageMode { return MTLStorageModeShared; }
- (NSUInteger)hazardTrackingMode { return MTLHazardTrackingModeTracked; }
- (NSUInteger)resourceOptions { return _opts; }
- (NSUInteger)setPurgeableState:(NSUInteger)st { (void)st; return MTLPurgeableStateNonVolatile; }
- (id)heap { return nil; }
- (NSUInteger)heapOffset { return 0; }
- (NSUInteger)allocatedSize { return _count * 256; }
- (void)makeAliasable {}
- (BOOL)isAliasable { return NO; }
- (int)setOwnerWithIdentity:(uint32_t)o { (void)o; return (int)0xE00002C2; }
@end

@interface Navi48Device (N48ICB)
- (id)newIndirectCommandBufferWithDescriptor:(MTLIndirectCommandBufferDescriptor *)d maxCommandCount:(NSUInteger)n options:(MTLResourceOptions)o;
@end
@implementation Navi48Device (N48ICB)
- (id)newIndirectCommandBufferWithDescriptor:(MTLIndirectCommandBufferDescriptor *)d maxCommandCount:(NSUInteger)n options:(MTLResourceOptions)o {
    const char *why = NULL; enum n48icb_class cls = N48ICB_NONE;
    if (!d) why = "nil descriptor"; else if (!n48icb_count_ok(n)) why = "maxCommandCount is outside 1 .. 16384"; else cls = n48icb_classify(n48m77_icb_base_types(d.commandTypes), &why);
    if (!why && (d.commandTypes & (4|8|128|256)) && n48_m3_status()!=N48M3_ENABLED) why="M77 patch/mesh replay requires the Metal 3 implementation";
    if (why) { N48LOG("newIndirectCommandBufferWithDescriptor: refused: %s", why); return nil; }
    if (@available(macOS 13.0, *)) if (d.supportRayTracing) N48_ONCE("newIndirectCommandBufferWithDescriptor: supportRayTracing is asked but ray tracing is not implemented (the buffer is created without it)");
    return [[N48IndirectCommandBuffer alloc] initWithDevice:self descriptor:d count:n options:o cls:cls];
}
@end

// The buffer + range of an execute call, checked. nil = the command buffer has been failed.
static N48IndirectCommandBuffer *n48_icb_checked(N48CommandBuffer *cb, id icb, NSRange r, enum n48icb_class want, BOOL ended) {
    if (ended) { [cb n48Fail:@"executeCommandsInBuffer after endEncoding"]; return nil; }
    if (![icb isKindOfClass:[N48IndirectCommandBuffer class]] || [(N48IndirectCommandBuffer *)icb device] != [cb device]) { [cb n48Fail:@"executeCommandsInBuffer: not an indirect command buffer of this device"]; return nil; }
    N48IndirectCommandBuffer *b = icb;
    if (b->_cls != want) { [cb n48Fail:want == N48ICB_RENDER ? @"executeCommandsInBuffer: a compute command buffer in a render encoder" : @"executeCommandsInBuffer: a render command buffer in a compute encoder"]; return nil; }
    if (!n48icb_range_ok(b->_count, r.location, r.length)) { [cb n48Fail:[NSString stringWithFormat:@"executeCommandsInBuffer: range %lu+%lu is outside %lu command(s)", (unsigned long)r.location, (unsigned long)r.length, (unsigned long)b->_count]]; return nil; }
    [cb n48Retain:b];
    return b;
}
// The execution range stored in a buffer: its CPU contents at encode time (see n48_icb.h).
static BOOL n48_icb_range_from(N48CommandBuffer *cb, id buf, NSUInteger off, NSRange *out) {
    if (![cb n48M77CPUIndirect] || n48m77_external_write(cb,buf)) N48_ONCE("M77 ICB indirect execution range after earlier GPU work in this command buffer: the range is read from the buffer's CPU contents (stale if a GPU pass wrote it)");   // Metal 76 (reviewer): logged, not refused (see the ThreadsDynamic dispatch)
    uint32_t loc = 0, len = 0;
    if (![buf isKindOfClass:[N48Buffer class]] || [buf device]!=[cb device] || !n48m77_range_buffer([(N48Buffer *)buf length],off) || !n48icb_exec_range([(N48Buffer *)buf contents], [(N48Buffer *)buf length], off, &loc, &len)) {
        [cb n48Fail:@"executeCommandsInBuffer:indirectBuffer: the range buffer is not a CPU-readable buffer of this device, or the offset is outside it"]; return NO; }
    N48_ONCE("executeCommandsInBuffer:indirectBuffer: the execution range is read from the buffer's CPU contents at encode time");
    [cb n48Retain:buf]; *out = NSMakeRange(loc, len); return YES;
}

@interface N48RenderEncoder (N48ICB)
- (void)executeCommandsInBuffer:(id)icb withRange:(NSRange)r;
- (void)executeCommandsInBuffer:(id)icb indirectBuffer:(id)buf indirectBufferOffset:(NSUInteger)off;
@end
@implementation N48RenderEncoder (N48ICB)
- (void)executeCommandsInBuffer:(id)icb withRange:(NSRange)r {
    N48IndirectCommandBuffer *b = n48_icb_checked(_cb, icb, r, N48ICB_RENDER, _ended); if (!b) return;
    // The encoder's own state comes back afterwards: what a command set is not handed on to later direct draws.
    id extra0=n48m77_save_extra(self);
    N48RenderPipelineState *pso0 = _pso; N48BufSlot v0[N48ICB_MAX_BUFFERS], f0[N48ICB_MAX_BUFFERS]; memcpy(v0, _sv.buf, sizeof v0); memcpy(f0, _sf.buf, sizeof f0);
    const MTLCullMode cull0 = _cull; const MTLWinding wind0 = _wind; float bias0[3]; memcpy(bias0, _bias, sizeof bias0); const N48DSInfo dsi0 = _dsi;
    NSUInteger ran = 0;
    for (NSUInteger i = r.location; i < r.location + r.length && ![_cb n48Error]; i++) {
        N48ICBCommand *c = [b n48Command:i create:NO]; if (!c || c->kind == N48ICB_EMPTY) continue;
        if (!b->_inhPso) {
            if (!c->pso) { [_cb n48Fail:[NSString stringWithFormat:@"indirect command %lu has no render pipeline state (the buffer does not inherit it)", (unsigned long)i]]; break; }
            [self setRenderPipelineState:c->pso];
        } else if (!_pso) { [_cb n48Fail:@"executeCommandsInBuffer: the buffer inherits the pipeline state but the encoder has none"]; break; }
        if (![_pso supportIndirectCommandBuffers]) { [_cb n48Fail:@"M77 ICB requires a real replay-capable render pipeline"]; break; }
        if (!b->_inhBuf) {
            for (uint32_t k = 0; k < b->_maxV; k++) [self n48SetBuffer:c->buf[0][k] offset:c->off[0][k] index:k frag:NO];
            for (uint32_t k = 0; k < b->_maxF; k++) [self n48SetBuffer:c->buf[1][k] offset:c->off[1][k] index:k frag:YES];
            if (@available(macOS 13.0, *)) if(c->m77 && (c->m77->type&(N48M77_MESH_GROUPS|N48M77_MESH_THREADS))) {
                for(uint32_t k=0;k<b->_maxO;k++)[(id<MTLRenderCommandEncoder>)self setObjectBuffer:c->buf[2][k] offset:c->off[2][k] atIndex:k];
                for(uint32_t k=0;k<b->_maxM;k++)[(id<MTLRenderCommandEncoder>)self setMeshBuffer:c->buf[3][k] offset:c->off[3][k] atIndex:k];
            }
        }
        if (!b->_inhDss && c->hasDss) [self setDepthStencilState:c->dss];
        if (!b->_inhBias && c->hasBias) [self setDepthBias:c->bias[0] slopeScale:c->bias[1] clamp:c->bias[2]];
        if (!b->_inhClip && c->hasClip) [self setDepthClipMode:c->clip];
        if (!b->_inhCull && c->hasCull) [self setCullMode:(MTLCullMode)c->cull];
        if (!b->_inhWind && c->hasWind) [self setFrontFacingWinding:(MTLWinding)c->wind];
        if (!b->_inhFill && c->hasFill) [self setTriangleFillMode:(MTLTriangleFillMode)c->fill];
        if (c->m77) n48m77_replay(self,c->m77);
        else if (c->kind == N48ICB_DRAW) [self drawPrimitives:c->prim vertexStart:c->start vertexCount:c->count instanceCount:c->instances baseInstance:c->baseInstance];
        else if (c->kind == N48ICB_DRAW_INDEXED)
            [self drawIndexedPrimitives:c->prim indexCount:c->count indexType:c->indexType indexBuffer:c->indexBuffer indexBufferOffset:c->indexOffset instanceCount:c->instances baseVertex:c->baseVertex baseInstance:c->baseInstance];
        ran++;
    }
    n48m77_restore_extra(self,extra0);
    _pso = pso0; memcpy(_sv.buf, v0, sizeof v0); memcpy(_sf.buf, f0, sizeof f0); _cull = cull0; _wind = wind0; memcpy(_bias, bias0, sizeof bias0); _dsi = dsi0;
    N48LOGR("executeCommandsInBuffer (render): %lu of %lu command(s) replayed", (unsigned long)ran, (unsigned long)r.length);
}
- (void)executeCommandsInBuffer:(id)icb indirectBuffer:(id)buf indirectBufferOffset:(NSUInteger)off {
    NSRange r; if (_ended) { [_cb n48Fail:@"executeCommandsInBuffer after endEncoding"]; return; }
    if (_begun) { [_cb n48Fail:@"M77 ICB range: earlier render commands may have written the range buffer; CPU snapshot refused"]; return; }
    if (n48_icb_range_from(_cb, buf, off, &r)) [self executeCommandsInBuffer:icb withRange:r];
}
@end

@interface N48ComputeEncoder (N48ICB)
- (void)executeCommandsInBuffer:(id)icb withRange:(NSRange)r;
- (void)executeCommandsInBuffer:(id)icb indirectBuffer:(id)buf indirectBufferOffset:(NSUInteger)off;
@end
@implementation N48ComputeEncoder (N48ICB)
- (void)executeCommandsInBuffer:(id)icb withRange:(NSRange)r {
    N48IndirectCommandBuffer *b = n48_icb_checked(_cb, icb, r, N48ICB_COMPUTE, _ended); if (!b) return;
    N48ComputePipelineState *pso0 = _pso; N48BufSlot k0[N48ICB_MAX_BUFFERS]; memcpy(k0, _st.buf, sizeof k0);
    uint32_t tg0[31]; memcpy(tg0, _tg195, sizeof tg0); const BOOL tgAny0 = _tg195Any; N48ComputePipelineState *tgUser0 = _tg195User;   // Metal 208
    __unsafe_unretained N48Texture *tex0_[128]; BOOL texSaved_ = NO;   // Metal 212: the encoder's textures come back after positional commands
    NSUInteger ran = 0;
    for (NSUInteger i = r.location; i < r.location + r.length && ![_cb n48Error]; i++) {
        N48ICBCommand *c = [b n48Command:i create:NO]; if (!c || c->kind == N48ICB_EMPTY) continue;
        if (!b->_inhPso) {
            if (!c->pso) { [_cb n48Fail:[NSString stringWithFormat:@"indirect command %lu has no compute pipeline state (the buffer does not inherit it)", (unsigned long)i]]; break; }
            [self setComputePipelineState:c->pso];
        } else if (!_pso) { [_cb n48Fail:@"executeCommandsInBuffer: the buffer inherits the pipeline state but the encoder has none"]; break; }
        if (![_pso supportIndirectCommandBuffers]) { [_cb n48Fail:@"M77 ICB requires a real replay-capable compute pipeline"]; break; }
        if (!b->_inhBuf) {
            // Metal 212: a command that names its arguments by position (see n48icbpos_key in Navi48Device.m)
            N48ComputePipelineState *rp_ = [_pso n48Real] ?: _pso; const uint8_t *ak_ = NULL, *ai_ = NULL; uint32_t nt_ = 0; const uint32_t na_ = [rp_ n48ArgKinds:&ak_ idx:&ai_ texArgs:&nt_];
            BOOL pos_ = nt_ && na_ && na_ <= b->_maxV && !n48icbpos_off() && c->buf[0][na_ - 1];
            for (uint32_t q = 0; q < na_ && pos_; q++) if (ak_[q] == 't' && !n48icbpos_linear(c->buf[0][q])) pos_ = NO;
            for (uint32_t k = na_; k < b->_maxV && pos_; k++) if (c->buf[0][k]) pos_ = NO;
            if (pos_) {
                if (!texSaved_) { memcpy(tex0_, _st.tex, sizeof tex0_); texSaved_ = YES; }
                for (uint32_t k = 0; k < b->_maxV; k++) [self setBuffer:nil offset:0 atIndex:k];
                for (uint32_t q = 0; q < na_; q++) {
                    if (ak_[q] == 'b') [self setBuffer:c->buf[0][q] offset:c->off[0][q] atIndex:ai_[q]];
                    else [self setTexture:n48icbpos_linear(c->buf[0][q]) atIndex:ai_[q]];
                }
                static _Atomic int said212; if (atomic_fetch_add(&said212, 1) < 4) N48LOG("Metal 212: indirect compute command %lu ('%s') binds its %u arguments by position: %u texture argument(s) taken from the linear texture over the bound buffer", (unsigned long)i, [rp_ n48fdKernel], na_, nt_);
            } else
            for (uint32_t k = 0; k < b->_maxV; k++) [self setBuffer:c->buf[0][k] offset:c->off[0][k] atIndex:k];
        }
        memset(_tg195, 0, sizeof _tg195); _tg195Any = NO;   // Metal 208: a command's threadgroup lengths are its own (not inherited)
        if (c->hasTgm) for (uint32_t k = 0; k < 31; k++) if (c->tgm[k]) [self setThreadgroupMemoryLength:c->tgm[k] atIndex:k];
        if (c->kind == N48ICB_DISPATCH_GROUPS) [self dispatchThreadgroups:c->grid threadsPerThreadgroup:c->tpt];
        else if (c->kind == N48ICB_DISPATCH_THREADS) [self dispatchThreads:c->grid threadsPerThreadgroup:c->tpt];
        ran++;
    }
    _pso = pso0; memcpy(_st.buf, k0, sizeof k0);
    memcpy(_tg195, tg0, sizeof tg0); _tg195Any = tgAny0; _tg195User = tgUser0;   // Metal 208
    if (texSaved_) memcpy(_st.tex, tex0_, sizeof tex0_);   // Metal 212
    N48LOGR("executeCommandsInBuffer (compute): %lu of %lu command(s) replayed", (unsigned long)ran, (unsigned long)r.length);
}
- (void)executeCommandsInBuffer:(id)icb indirectBuffer:(id)buf indirectBufferOffset:(NSUInteger)off {
    NSRange r; if (_ended) { [_cb n48Fail:@"executeCommandsInBuffer after endEncoding"]; return; }
    if (n48_icb_range_from(_cb, buf, off, &r)) [self executeCommandsInBuffer:icb withRange:r];
}
@end

// Blit encoder: reset / copy / optimise act on the CPU records at encode time, the same moment at which executeCommandsInBuffer
// replays them, so the order the application encodes in is the order that counts.
@interface N48BlitEncoder (N48ICB)
- (void)resetCommandsInBuffer:(id)icb withRange:(NSRange)r;
- (void)copyIndirectCommandBuffer:(id)src sourceRange:(NSRange)r destination:(id)dst destinationIndex:(NSUInteger)di;
- (void)optimizeIndirectCommandBuffer:(id)icb withRange:(NSRange)r;
@end
@implementation N48BlitEncoder (N48ICB)
- (void)resetCommandsInBuffer:(id)icb withRange:(NSRange)r {
    if (_ended || ![icb isKindOfClass:[N48IndirectCommandBuffer class]]) { [_cb n48Fail:@"resetCommandsInBuffer: ended encoder or not an indirect command buffer"]; return; }
    N48IndirectCommandBuffer *b=icb;
    if (b->_dev!=[_cb device] || !n48icb_range_ok(b->_count,r.location,r.length)) { [_cb n48Fail:@"M77 reset ICB: foreign device or invalid range"]; return; }
    [b n48Reset:r];
}
- (void)copyIndirectCommandBuffer:(id)src sourceRange:(NSRange)r destination:(id)dst destinationIndex:(NSUInteger)di {
    if (_ended || ![src isKindOfClass:[N48IndirectCommandBuffer class]] || ![dst isKindOfClass:[N48IndirectCommandBuffer class]]) { [_cb n48Fail:@"copyIndirectCommandBuffer: ended encoder or not an indirect command buffer"]; return; }
    N48IndirectCommandBuffer *s = src, *d = dst;
    if (s->_dev != [_cb device] || d->_dev != [_cb device] || s->_types != d->_types || s->_cls != d->_cls || !n48icb_copy_ok(s->_count, r.location, r.length, d->_count, di)) { [_cb n48Fail:@"copyIndirectCommandBuffer: different command classes or a range outside a buffer"]; return; }
    NSMutableArray *tmp = [NSMutableArray arrayWithCapacity:r.length];   // copy out first: source and destination may be the same buffer
    for (NSUInteger i = 0; i < r.length; i++) { N48ICBCommand *c = [s n48Command:r.location + i create:NO]; [tmp addObject:c ? (id)[c n48Copy] : (id)[NSNull null]]; }
    pthread_mutex_lock(&d->_mu);
    for (NSUInteger i = 0; i < r.length; i++) {
        id c = tmp[i];
        if (c != [NSNull null]) { ((N48ICBCommand *)c)->types = d->_types; ((N48ICBCommand *)c)->maxBind[0] = d->_maxV; ((N48ICBCommand *)c)->maxBind[1] = d->_maxF; ((N48ICBCommand *)c)->maxBind[2]=d->_maxO; ((N48ICBCommand *)c)->maxBind[3]=d->_maxM; }
        d->_cmds[di + i] = c;
    }
    pthread_mutex_unlock(&d->_mu);
}
- (void)optimizeIndirectCommandBuffer:(id)icb withRange:(NSRange)r { if (_ended || ![icb isKindOfClass:[N48IndirectCommandBuffer class]] || [icb device]!=[_cb device] || !n48icb_range_ok(((N48IndirectCommandBuffer *)icb)->_count,r.location,r.length)) [_cb n48Fail:@"M77 optimize ICB: invalid resource/range or ended encoder"]; }   // nothing to optimise: empty commands are skipped at replay
@end
