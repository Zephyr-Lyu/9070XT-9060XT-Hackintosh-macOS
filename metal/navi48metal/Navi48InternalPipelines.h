//
//  Navi48InternalPipelines.h — shader translation, functions, reflection, hot swap, render and compute pipeline states.
//  One of the topic headers of Navi48Internal.h: included from there, in the order listed there, never on its own.
//
#pragma once

// ---------------------------------------------------------------------------------------------------------------
// Bundle 14: in-process shader translation. The policy, the cache, the crash markers, the reader and the engine are in n48_xlate.h (host tests test-xlate.c and
// test-xlate-corpus.sh run that very header); this is the glue. A spvcache miss in an ADMITTED APPLICATION (or an N48M_ALLOW root tool with N48M_TEST_INPROC=1) is translated inside the process by the
// operating system's own LLVM (the bitcode reader, loaded on the first miss only) and Resources/libn48xlate.dylib (the LGPL translator), and installed in the user's cache directory
// <confstr user cache dir>/com.navi48.xlate/<K>/. WindowServer NEVER applies: it keeps the precompiled spvcache plus the daemon and loads neither library.
//   /private/tmp/n48m-noinproc      exists (or cannot be read) -> in-process translation OFF for the process (read once); the dump + daemon path is then exactly bundle 13's
//   METAL2VULKAN_*                  any such variable in the environment -> OFF (several change the translator's output; the cache key does not cover them)
//   N48M_TEST_INPROC=1              (root + N48M_ALLOW=1) -> a root tool translates in process (retires the add-air.py seeding root probes needed)
//   N48M_TEST_LLVM_LIB=<dylib>      (root + N48M_ALLOW=1) -> that library is the bitcode reader (a second LLVM for host comparisons)
//   N48M_TEST_USERCACHE=<dir>       (root + N48M_ALLOW=1) -> replaces confstr(_CS_DARWIN_USER_CACHE_DIR) as the parent of com.navi48.xlate
// ---------------------------------------------------------------------------------------------------------------
extern int sandbox_check(pid_t pid, const char *operation, int type, ...);
extern bool _dyld_get_shared_cache_uuid(uuid_t uuid);   // libdyld (dyld_priv.h): the UUID of the running dyld shared cache; it pins every library in it
// ---- defined in Navi48Pipelines.m
N48_SHARED BOOL n48x_active(void);
N48_SHARED NSString *n48x_xlib_path(void);
// ---- build 18 (P3): linked functions (NATIVE-S8-APPFIX1.md section P3) ----
// A pipeline stage whose descriptor links functions (MTLLinkedFunctions.functions / privateFunctions / groups) is translated TOGETHER with them: n48xlate's n48x_translate_linked resolves the entry's direct
// visible-function references (RenderBox's custom effects, Maps' magenta fragment) to the exact authored dependencies. The cache key is n48x_link_sha (entry + sorted dependencies), never the entry's sha alone.
// The context is per THREAD and per creation call (thread-local, cleared by a cleanup scope): the lookups, the translation request and the hot-swap registration all run on the thread that creates the
// pipeline, keyed by the entry function object, so no signature changed and a function linked differently in another descriptor never sees this one's key.
@interface N48LinkCtx : NSObject { @public id fn; NSString *lsha; NSArray<NSDictionary *> *deps; } @end
// ---- defined in Navi48Pipelines.m
N48_SHARED void n48_lk_install(int slot, N48LinkCtx *c);
typedef struct { char unused; } n48_lkscope;
// ---- defined in Navi48Pipelines.m
N48_SHARED void n48_lk_scope_end(n48_lkscope *sc);
#define N48_LK_SCOPE n48_lkscope lks_ __attribute__((cleanup(n48_lk_scope_end))) = { 0 }
// ---- defined in Navi48Pipelines.m
N48_SHARED N48LinkCtx *n48_lk_for(id fn);
N48_SHARED BOOL n48x_translate_fn(id fn, const char *role, uint64_t deadlineNs);
N48_SHARED id n48x_prop(id obj, const char *prop);
N48_SHARED void n48x_linkage_render(id d);
N48_SHARED void n48x_linkage_compute(id d);
struct N48M3H_s {
    pthread_mutex_t mu; int state;   // 0 = not made yet, 1 = ready, -1 = unavailable on this device
    VkDescriptorSetLayout layout, empty; VkDescriptorPool pool; VkDescriptorSet set;
    BOOL storage; const char *storageReason; VkImageView dummyStorageView;
    BOOL texel; const char *texelReason; VkBufferView dummyTexelView;   // Metal 295: heap binding 3, uniform texel buffers (texture buffers in argument buffers)
    n48m3h_pub tex, smp; VkImageView dummyView; VkSampler dummySampler;
};
N48_SHARED extern struct N48M3H_s N48M3H;
// ---- defined in Navi48PipelineStates.m
N48_SHARED BOOL n48_m3_heap_ensure(id dev);
N48_SHARED N48Texture *n48_dummy_texture(id dev);
N48_SHARED N48SamplerState *n48_dummy_sampler(id dev);
// Metal 52 END heap
// One descriptor binding of a stage, from SPIR-V reflection (+ the meta sidecar for static samplers).
#include "n48_embedded.h"
// ---- defined in Navi48CoreDevice.m
N48_SHARED extern _Atomic int n48gl_live;
// ---- defined in Navi48Pipelines.m
N48_SHARED extern char n48glrefl_key;
N48_SHARED BOOL n48glrefl_is_gl(id fn);
N48_SHARED MTLRenderPipelineReflection *n48glrefl_make(NSArray *metas);
// A reflection for NATIVE Metal pipelines too. Card evidence (League of Legends 16.23, 20 Nov 03:47): the game
// creates its pipelines with -newRenderPipelineStateWithDescriptor:options:reflection:error: (1033 of 1108) and binds its buffers, textures
// and samplers by what the reflection lists. This bundle returned a reflection only to the OpenGL renderer, so the game bound NOTHING
// (every draw: "buffer / texture / sampler is used by the shader but was never bound") and its picture stayed black.
// The reflection is Apple's own: an MTLFunction carries the reflection data of its library (-reflectionData, private), and
// Metal.framework's MTLFunctionReflectionInternal turns it into the MTLBinding / MTLArgument objects (names, indices, struct members and
// offsets) - checked on the card with a harness: identical to -[MTLLibrary reflectionForFunctionWithName:]. Every class and selector is
// checked first; without them, for a GLIR function, in WindowServer, or with the file below present, nothing changes (no reflection).
#define N48_NOREFL_FILE "/Library/GPUBundles/Navi48Metal.norefl"
@interface MTLFunctionReflectionInternal : NSObject
- (instancetype)initWithDevice:(id)dev libReflectionData:(id)data functionType:(NSUInteger)t;
- (NSArray *)bindings;
- (NSArray *)arguments;
@end
@interface N48FnReflection : MTLRenderPipelineReflection { @public NSArray *_va, *_fa, *_vb, *_fb; }
@end
@interface N48FnComputeReflection : MTLComputePipelineReflection { @public NSArray *_a, *_b; }
@end
// ---- defined in Navi48Pipelines.m
N48_SHARED NSArray *n48air_fn_bindings(id fn);
N48_SHARED MTLRenderPipelineReflection *n48refl_render(id dev, id vf, id ff, MTLVertexDescriptor *vd);
N48_SHARED MTLComputePipelineReflection *n48refl_compute(id dev, id fn);
typedef struct {
    uint32_t binding; VkDescriptorType type; uint32_t count;
    uint32_t dynamicRange;  // GL storage buffer, byte range at descriptor base zero
    BOOL moving;   // n48_setcache.h: a dynamic descriptor that may hold the whole buffer, its offset given at the bind
    VkSampler stat; int ms; int wr;   // wr: Metal 280 (the shader may write this binding)
    n48eb_source embedded; uint32_t embedded_head, embedded_next;
} N48PB;   // ms: the shader declares texture2d_ms here
#define N48_GL_SLOTS 8u
// Restricted to ordinary single descriptors; retain Vulkan dynamic offset order.
typedef struct {
    BOOL enabled;
    int sampler;
    uint32_t count, dynamic, slots[N48_GL_SLOTS], ranges[N48_GL_SLOTS];
} N48GLStagePlan;
// One optional interleaved variant per PSO. Published once under the PSO lock.
typedef struct {
    _Atomic int ready;
    VkPipeline original, pipeline;
    uint32_t delta[N48_GL_SLOTS];
} N48GLPacked;
// Immutable view of a plain GL pipeline. All borrowed pointers live with the PSO;
// never cache a bound resource, a dynamic offset or an image layout here.
typedef struct {
    VkPipelineLayout layout;
    VkDescriptorSetLayout dsl[2];
    const N48PB *pb[2];
    uint32_t n[2];
    int sample[2]; // -1: no image, -2: general image walk, otherwise the lone texture slot
    const uint32_t *need;
    uint32_t nneed;
    N48GLStagePlan stage[2];
    uint32_t packStride;
    N48GLPacked *packed;
    BOOL hasDS, hasDepth;
} N48GLDrawInfo;
// ---- defined in Navi48Pipelines.m
N48_SHARED VkFormat n48_vkvfmt(MTLVertexFormat f);

// ---------------------------------------------------------------------------------------------------------------
// Pipeline HOT-SWAP (native #12): a FALLBACK pipeline object (spvcache miss in WindowServer; render = magenta, compute = no-op placeholder) registers
// its spvcache keys here. One watcher per process (a 0.5 s dispatch timer on a private serial queue that exists only while an entry is pending)
// stats <sha>.spv / <sha>.meta.json in the lookup directories; when the state machine (n48_hotswap.h) says the files are complete and stable it
// calls the object's builder on the watcher queue (NEVER the render thread), which builds a NEW pipeline object through the normal init path and
// publishes it with one atomic store into the fallback object (n48hs_install). Encoders resolve the pointer at the start of every draw / dispatch.
// ---------------------------------------------------------------------------------------------------------------
@interface N48HSEntry : NSObject { @public __weak id obj; n48hs_entry st; NSArray<NSString *> *shas; NSString *name; BOOL (^build)(id); } @end
// ---- defined in Navi48Pipelines.m
N48_SHARED NSString *n48_fn_sha(id fn);
N48_SHARED BOOL n48_sync_wait(const char *what, NSArray<NSString *> *shas, BOOL needMeta);

// ---------------------------------------------------------------------------------------------------------------
// N48RenderPipelineState (10d/11e): SPIR-V from Resources/spvcache/<sha256(bitcodeData)>.spv -> VkPipeline variants.
// ---------------------------------------------------------------------------------------------------------------
// What a draw asks a pipeline, read once per pipeline. `plain`: an ordinary vertex + fragment pipeline, for which the mesh, tessellation, ray
// tracing, argument-buffer, resource-heap, framebuffer-fetch, borrowed-layout and hot-swap steps of n48PrepareDraw do nothing.
typedef struct {
    _Atomic int ready; BOOL plain, hasDS, hasDepth;
    const N48PB *pb[2]; uint32_t n[2]; const uint32_t *need; uint32_t nneed;
    VkFormat dsVk; unsigned samples; VkPipelineLayout layout; VkDescriptorSetLayout dsl[2];
    uint64_t stage[2];   // n48_setcache.h: a number for each stage's set layout, never given out twice
} N48PsoInfo;
@interface N48RenderPipelineState : _MTLRenderPipelineState {
    N48PsoInfo _info;
    N48GLDrawInfo _glDrawInfo;
    N48GLPacked _glPacked;
    BOOL _gl92, _gl92LogicOn, _gl92WriteOff, _gl92AlphaOne; NSUInteger _gl92Logic; VkSampleMask _gl92Mask;
    id _dev; NSString *_lbl; VkShaderModule _vs, _fs; VkPipelineLayout _pl; VkRenderPass _rp; VkDescriptorSetLayout _dsl[2];
    N48PB *_pbV, *_pbF; uint32_t _npbV, _npbF; BOOL _fetch; uint32_t _fetchMax;   // 11e-2: fragment reads [[color(n)]] (input attachments 0.._fetchMax)
    // Metal 52 BEGIN rpso_ivar: step E. A stage of this pipeline reads the resource heap (its layout has the heap as set 2).
    uint32_t _m59PushSize; // indirect draws cannot supply a host-built push block
    BOOL _m3Heap;
    // Metal 52 END rpso_ivar
    BOOL _b284;   // The vertex layout was borrowed (Metal 282/283)
    BOOL _noRaster;   // d.isRasterizationEnabled == NO (e.g. WebKit WebGPU vsUintIndexClamp): vertex-only rasterizerDiscardEnable pipeline
    VkVertexInputBindingDescription _vib[32]; VkVertexInputAttributeDescription _via[32]; uint32_t _nvib, _nvia; uint32_t _need[32]; uint32_t _nneed;
    VkPipelineColorBlendAttachmentState _cba[8]; uint32_t _na; char _vep[128], _fep[128];
    NSMutableDictionary *_variants; NSLock *_lock; NSMutableArray *_owned; BOOL _fallback;
    char _vnm[64], _fnm[64];   // native #12 P1: vertex / fragment function names (CoreDisplay's final pass = fragment "GPUPass")
    n48pc_t _pc; MTLPixelFormat _dpf, _spf; VkFormat _dsVk; unsigned _dsAsp;   // bundle 10: fixed config (samples, dynamic states, depth bias), the depth / stencil attachment formats, the attachment's VkFormat (UNDEFINED = none) and aspects
    MTLRenderPipelineDescriptor *_hsDesc; _Atomic(uintptr_t) _realp;   // hot-swap: creation descriptor (fallback only); the published real object (+1, written once)
}
- (instancetype)initWithDevice:(id)dev descriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)err;
- (instancetype)initWithDevice:(id)dev descriptor:(MTLRenderPipelineDescriptor *)d noFallback:(BOOL)nofb error:(NSError **)err;
- (N48RenderPipelineState *)n48Real;   // the hot-swapped real pipeline, or nil
- (BOOL)n48HotRebuild;
- (VkPipeline)vkPipeline;
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)t cull:(VkCullModeFlags)c front:(VkFrontFace)f;
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)t cull:(VkCullModeFlags)c front:(VkFrontFace)f ds:(uint32_t)dk;
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)t cull:(VkCullModeFlags)c front:(VkFrontFace)f ds:(uint32_t)dk sp:(uint64_t)sp n:(uint32_t)n;   // Metal 257   // bundle 10: dk = n48DSKey: (0 for a colour-only pipeline)
- (uint32_t)n48DSKey:(const void *)dsinfo;   // N48DSInfo *, NULL = the default state (Always, no write, no stencil)
- (BOOL)n48GL92;
- (const N48GLDrawInfo *)n48GLDrawInfo;
- (const N48PsoInfo *)n48Info;
- (void)n48Pack:(const uint32_t *)delta original:(VkPipeline)pipe topo:(VkPrimitiveTopology)topo cull:(VkCullModeFlags)cull front:(VkFrontFace)front ds:(uint32_t)dk;
- (BOOL)n48HasDS; - (BOOL)n48HasDepth; - (BOOL)n48HasStencil; - (VkFormat)n48DSVk; - (unsigned)n48SampleCount;
- (BOOL)n48NoRaster;
- (VkPipeline)n48NoRasterPipeline:(VkPrimitiveTopology)t cull:(VkCullModeFlags)c front:(VkFrontFace)f rp:(VkRenderPass)rp ads:(const VkAttachmentDescription *)ads na:(uint32_t)pna nd:(uint32_t)pnd samples:(unsigned)samples sp:(uint64_t)sp n:(uint32_t)spn;
- (VkPipelineLayout)layout;
- (VkDescriptorSetLayout)dsl:(int)i;
- (const N48PB *)pbV; - (uint32_t)npbV; - (const N48PB *)pbF; - (uint32_t)npbF;
// Metal 52 BEGIN rpso_api: step E
- (BOOL)n48IndirectReady;
- (BOOL)n48Heap;
// Metal 52 END rpso_api
- (const uint32_t *)needBindings; - (uint32_t)nNeed; - (BOOL)n48Borrowed284;
- (BOOL)fetch; - (uint32_t)fetchMax;
- (const char *)n48VName; - (const char *)n48FName;
- (NSString *)n48DlBlend;   // the draw list: blend state and write mask per colour attachment
@end
// ---- defined in Navi48EncoderShared.m
N48_SHARED VkRenderPass n48_mk_rp(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch);
// ---- defined in Navi48Features.m
N48_SHARED NSData *n48_mesh_spv(id fn, NSString **name, NSDictionary **meta);
N48_SHARED BOOL n48_mesh_draw_allowed(id encoder, id pipeline);
// ---- defined in Navi48Pipelines.m
N48_SHARED NSData *n48_spv_lookup(id fn, const char *role, NSError **err, NSString **fname, NSDictionary **meta);
N48_SHARED VkShaderModule n48_spv_module(const void *code, size_t bytes, const char *role, NSError **err);
@interface N48RenderPipelineState (N48Shared)   // methods of the class that other parts call
- (id)device;
- (const char *)n48fdFrag;
- (BOOL)n48Amp263Fallback;
- (void)setLabel:(NSString *)l;
- (BOOL)supportIndirectCommandBuffers;
@end

// ---------------------------------------------------------------------------------------------------------------
// Bound-resource state shared by the render and compute encoders, descriptor-set filling, dummy resources (11e).
// ---------------------------------------------------------------------------------------------------------------
typedef struct { __unsafe_unretained N48Buffer *b; NSUInteger off; } N48BufSlot;
typedef struct {
    N48BufSlot buf[31]; __unsafe_unretained N48Texture *tex[128]; __unsafe_unretained N48SamplerState *smp[16]; __unsafe_unretained N48Texture *att[8];   // att: the colour attachments (input attachments, 11e-2)
    __unsafe_unretained NSDictionary *embedded; // one retained snapshot per encoded draw/dispatch
} N48StageState;
// ---- defined in Navi48Metal4.m
N48_SHARED id n48eb_lookup(uint64_t handle, uint32_t kind, id device);
// ---- defined in Navi48PipelineStates.m
N48_SHARED id n48eb_object(const N48StageState *st, const N48PB *p, uint32_t element);
N48_SHARED N48Buffer *n48_dummy_buffer(id dev);
N48_SHARED N48Buffer *n48_zero284(id dev);
N48_SHARED uint64_t n48_m3_heap_publish(id obj, uint64_t handle, int sampler);
N48_SHARED void n48_each_tex(const N48PB *pb, uint32_t n, const N48StageState *st, id dev, void (^fn)(N48Texture *t, VkImageLayout l));

#include "n48_dispatch.h"

typedef struct {
    VkDescriptorSetLayout dsl;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    uint32_t width;
    const N48PB *bindings; // verified slots 0, 1 (only writer), 2; owned by this PSO
} N48IndexBatchPSO;

// ---------------------------------------------------------------------------------------------------------------
// N48ComputePipelineState (11e R2): SPIR-V + meta sidecar from spvcache; ThreadsDynamic modules take the local size as spec ids 0..2.
// ---------------------------------------------------------------------------------------------------------------
@interface N48ComputePipelineState : NSObject {
    id _dev; NSString *_lbl; VkShaderModule _sm; VkPipelineLayout _pl; VkDescriptorSetLayout _dsl; N48PB *_pb; uint32_t _npb; uint32_t _pcSize;
    // Metal 52 BEGIN cpso_ivar: step E. The kernel reads the resource heap.
    BOOL _m3Heap;
    // Metal 52 END cpso_ivar
    uint32_t _local[3]; int _mode; uint32_t _pcOff; char _ep[128]; char _fdn[96]; NSMutableDictionary *_variants; NSLock *_lock; NSMutableArray *_owned; BOOL _noop;
    _Atomic(VkPipeline) *_glLocalX; // GLD index fixup; borrowed handles, owned by _variants.
    VkDescriptorSetLayout _glPushDSL;
    VkPipelineLayout _glPushLayout; // separate from _pl: ordinary and indirect binds remain valid
    VkPipeline _glIndex64; // guarded one-dimensional fixup, push layout only
    N48IndexBatchPSO _glBatch;
    uint32_t _sinMask; char _sinKind[31];   // Kernel stage-in attributes of this kernel (bit = attribute index) and their shader type ('f' float, 'u' unsigned, 'i' signed)
    id _hsFn; _Atomic(uintptr_t) _realp;   // hot-swap (placeholder only): the kernel function to rebuild from; the published real object (+1, written once)
    uint8_t _argKind[48], _argIdx[48]; uint32_t _nargs, _ntexArgs;   // The kernel's arguments in signature order ('b' buffer / 't' texture, Metal index); 0 = unknown
    uint32_t _bufWr; BOOL _bufWrKnown;   // Bit i = the kernel may WRITE [[buffer(i)]] (meta "access" is not ReadOnly / Unused)
    N48LinkCtx *_hsLk;   // build 18 (P3): the kernel's link context at creation (nil = none); the rebuild on the watcher thread installs it
}
- (instancetype)initWithDevice:(id)dev function:(id)fn error:(NSError **)err;
- (instancetype)initPlaceholderWithDevice:(id)dev function:(id)fn;   // #12 R1: valid state whose dispatches encode nothing (hot-swapped when the .spv + .meta.json appear)
- (N48ComputePipelineState *)n48Real;
- (uint32_t)n48ArgKinds:(const uint8_t **)k idx:(const uint8_t **)i texArgs:(uint32_t *)nt;
- (BOOL)n48BufWritable:(uint32_t)i;
- (BOOL)n48HotRebuild;
- (BOOL)noop;
- (uint32_t)n48SinMask; - (char)n48SinKind:(uint32_t)a;
- (VkPipeline)pipelineForLocal:(const uint32_t *)l;
- (VkPipelineLayout)n48IndexPushLayout;
- (VkPipeline)n48Index64;
- (const N48IndexBatchPSO *)n48IndexBatch;
- (VkPipeline)pipelineForLocal:(const uint32_t *)l pushIndex:(BOOL)push;
- (VkPipelineLayout)layout; - (VkDescriptorSetLayout)dsl; - (const N48PB *)pb; - (uint32_t)npb;
// Metal 52 BEGIN cpso_api: step E
- (BOOL)n48Heap;
// Metal 52 END cpso_api
- (const uint32_t *)nominalLocal; - (int)mode; - (uint32_t)pcOffset; - (uint32_t)pcSize;
@end
// ---- defined in Navi48Pipelines.m
@interface N48ComputePipelineState (N48Shared)   // methods of the class that other parts call
- (const char *)n48fdKernel;
- (NSString *)label;
- (void)setLabel:(NSString *)l;
- (BOOL)supportIndirectCommandBuffers;
@end
// ---- defined in Navi48Pipelines.m
N48_SHARED NSData *n48_m3_spv_set(NSData *spv, uint32_t set);
N48_SHARED int n48_m3_heap_stage(const N48sRefl *r, int set, id dev, const char **reason);
N48_SHARED extern char n48glclip_key;   // n48_glrefl_impl.inc
N48_SHARED NSData *n48_spv_set(NSData *spv, uint32_t set);
N48_SHARED BOOL n48_m3_heap_limits(const N48sRefl *a, const N48sRefl *b, NSError **err);
N48_SHARED BOOL n48_stage_dsl(const N48sRefl *r, int set, id dev, VkShaderStageFlags stage, NSDictionary *meta, VkDescriptorSetLayout *dsl, N48PB **pbOut, uint32_t *npb, NSMutableArray *ownedSamplers, NSError **err);
N48_SHARED int n48_vk_is_float(VkFormat f);
N48_SHARED VkFormat n48_vk_scaled233(VkFormat f);
N48_SHARED VkBlendFactor n48_bf(MTLBlendFactor f, BOOL *bad);
N48_SHARED VkBlendOp n48_bo(MTLBlendOperation o, BOOL *bad);
N48_SHARED void n48hs_register(id obj, NSArray<NSString *> *shas, BOOL metaRequired, NSString *name, BOOL (^build)(id));
N48_SHARED NSData *n48_fs_lookup(MTLRenderPipelineDescriptor *d, NSError **err, NSString **fname, NSDictionary **meta);
N48_SHARED NSData *n48m149_link(id vfn, id ffn, NSData *vsd, NSData *fsd, const char *vname, const char *fname);
