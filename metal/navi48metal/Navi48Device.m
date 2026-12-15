//
//  Navi48Device.m — the MTLDevice itself (principal class) and argument encoders.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

@implementation N48ArgumentEncoder
- (instancetype)initWithDevice:(id)device text:(NSData *)text function:(NSString *)name buffer:(NSUInteger)index node:(uint32_t)node {
    if (n48_is_ws()) return nil;
    self = [super init]; if (!self) return nil;
    if (node == N48AE_NONE && index > UINT32_MAX) { N48_ONCE("Metal 56 buffer index overflow"); return nil; }
    _dev = device; _airText = text;
    _workspace = calloc(1, sizeof *_workspace);
    if (!_workspace) return nil;
    if (!n48ae_open(_workspace, _airText.bytes, _airText.length) ||
        !(node != N48AE_NONE ? n48ae_layout_node(_workspace, node, &_layout) :
          n48ae_parse(_workspace, name.UTF8String, (uint32_t)index, &_layout))) {
        N48_ONCE("Metal 56 argument layout refused: %s", _workspace->reason); return nil;
    }
    return self;
}
// Metal 295: an encoder of -[MTLDevice newArgumentEncoderWithArguments:] (MoltenVK): the layout is given, no shader text.
- (instancetype)initWithDevice:(id)device layout:(const n48ae_layout *)layout {
    if (n48_is_ws() || !layout || !layout->count) return nil;
    self = [super init]; if (!self) return nil;
    _dev = device; _airText = nil; _workspace = NULL; _layout = *layout;
    return self;
}
- (void)dealloc { free(_workspace); }
- (id<MTLDevice>)device { return _dev; }
- (NSUInteger)encodedLength { return _layout.length; }
- (NSUInteger)alignment { return _layout.alignment; }
- (void)setArgumentBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset {
    _target = nil; _base = 0; // A failed rebind must not keep a previous destination.
    if (!buffer) return;
    if (![buffer isKindOfClass:[N48Buffer class]] || buffer.device != _dev || !buffer.contents ||
        offset % _layout.alignment || offset > buffer.length || _layout.length > buffer.length - offset) {
        N48_ONCE("Metal 56 argument destination refused (device, CPU mapping, alignment or bounds)"); return;
    }
    _target = buffer; _base = offset;
}
- (void)setArgumentBuffer:(id<MTLBuffer>)buffer startOffset:(NSUInteger)offset arrayElement:(NSUInteger)element {
    size_t base;
    if (!n48ae_array_base(&_layout, offset, element, &base)) {
        _target = nil; _base = 0; N48_ONCE("Metal 56 argument array offset overflow"); return;
    }
    [self setArgumentBuffer:buffer offset:base];
}
- (void)n48Write:(uint64_t)value kind:(enum n48ae_kind)kind index:(NSUInteger)index {
    if (!_target || !n48ae_write(&_layout, index, kind, _target.contents, _target.length, _base, value))
        N48_ONCE("Metal 56 argument write refused (kind, index, destination or bounds)");
}
- (void)setBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index {
    uint64_t address = 0;
    if (buffer) {
        if (![buffer isKindOfClass:[N48Buffer class]] || buffer.device != _dev || offset > buffer.length ||
            !(address = n48_m3_buffer_address(buffer)) || offset > UINT64_MAX - address) {
            N48_ONCE("Metal 56 buffer argument refused (foreign/unaddressable buffer or offset)"); return;
        }
        address += offset;
    }
    [self n48Write:address kind:N48AE_BUFFER index:index];
}
- (void)setTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index {
    uint64_t value = 0;
    if (texture) {
        if (![texture isKindOfClass:[N48Texture class]] || texture.device != _dev) {
            N48_ONCE("Metal 56 texture argument refused (foreign texture or unavailable heap ID)"); return;
        }
        if (@available(macOS 13.0, *)) value = texture.gpuResourceID._impl;
        if (!value) { N48_ONCE("Metal 56 texture resource ID unavailable"); return; }
    }
    [self n48Write:value kind:N48AE_TEXTURE index:index];
}
- (void)setSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index {
    uint64_t value = 0;
    if (sampler) {
        if (![sampler isKindOfClass:[N48SamplerState class]] || sampler.device != _dev) {
            N48_ONCE("Metal 56 sampler argument refused (foreign sampler or unavailable heap ID)"); return;
        }
        if (@available(macOS 13.0, *)) value = sampler.gpuResourceID._impl;
        if (!value) { N48_ONCE("Metal 56 sampler resource ID unavailable"); return; }
    }
    [self n48Write:value kind:N48AE_SAMPLER index:index];
}
// Preflight range arithmetic and every destination before touching caller arrays.
- (BOOL)n48Range:(NSRange)range kind:(enum n48ae_kind)kind {
    if (!_target || range.length > UINT32_MAX || range.location > UINT32_MAX || range.length > UINT32_MAX - range.location) {
        N48_ONCE("Metal 56 argument range refused"); return NO;
    }
    for (NSUInteger i = 0; i < range.length; i++) {
        size_t offset, size;
        if (!n48ae_span(&_layout, range.location + i, kind, _target.length, _base, &offset, &size)) {
            N48_ONCE("Metal 56 argument range contains an invalid destination"); return NO;
        }
    }
    return YES;
}
- (void)setBuffers:(const id<MTLBuffer> __unsafe_unretained *)buffers offsets:(const NSUInteger *)offsets withRange:(NSRange)range {
    if (!buffers || !offsets) { N48_ONCE("Metal 56 null buffer array"); return; }
    if (![self n48Range:range kind:N48AE_BUFFER]) return;
    for (NSUInteger i = 0; i < range.length; i++) [self setBuffer:buffers[i] offset:offsets[i] atIndex:range.location + i];
}
- (void)setTextures:(const id<MTLTexture> __unsafe_unretained *)textures withRange:(NSRange)range {
    if (!textures) { N48_ONCE("Metal 56 null texture array"); return; }
    if (![self n48Range:range kind:N48AE_TEXTURE]) return;
    for (NSUInteger i = 0; i < range.length; i++) [self setTexture:textures[i] atIndex:range.location + i];
}
- (void)setSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)samplers withRange:(NSRange)range {
    if (!samplers) { N48_ONCE("Metal 56 null sampler array"); return; }
    if (![self n48Range:range kind:N48AE_SAMPLER]) return;
    for (NSUInteger i = 0; i < range.length; i++) [self setSamplerState:samplers[i] atIndex:range.location + i];
}
- (void *)constantDataAtIndex:(NSUInteger)index {
    size_t offset, size;
    if (!_target || !_target.contents || !n48ae_span(&_layout, index, N48AE_CONSTANT, _target.length, _base, &offset, &size)) {
        N48_ONCE("Metal 56 constant argument refused (kind, index, destination or bounds)"); return NULL;
    }
    return (unsigned char *)_target.contents + offset;
}
- (id<MTLArgumentEncoder>)newArgumentEncoderForBufferAtIndex:(NSUInteger)index {
    n48ae_member member;
    if (!_airText || !n48ae_lookup(&_layout, index, &member) || member.kind != N48AE_BUFFER || member.pointee_node == N48AE_NONE) {
        N48_ONCE("Metal 56 nested encoder refused: no explicit pointee argument-buffer layout"); return nil;
    }
    return [[N48ArgumentEncoder alloc] initWithDevice:_dev text:_airText function:nil buffer:0 node:member.pointee_node];
}
#define N48AE_UNSUPPORTED_ONE(method, protocol) \
- (void)method:(id<protocol>)value atIndex:(NSUInteger)index { \
    (void)value; (void)index; N48_ONCE("Metal 56 " #method " unsupported; no write"); \
}
#define N48AE_UNSUPPORTED_MANY(method, protocol) \
- (void)method:(const id<protocol> __unsafe_unretained *)values withRange:(NSRange)range { \
    (void)values; (void)range; N48_ONCE("Metal 56 " #method " unsupported; no write"); \
}
N48AE_UNSUPPORTED_ONE(setRenderPipelineState, MTLRenderPipelineState)
N48AE_UNSUPPORTED_MANY(setRenderPipelineStates, MTLRenderPipelineState)
N48AE_UNSUPPORTED_ONE(setComputePipelineState, MTLComputePipelineState)
N48AE_UNSUPPORTED_MANY(setComputePipelineStates, MTLComputePipelineState)
N48AE_UNSUPPORTED_ONE(setIndirectCommandBuffer, MTLIndirectCommandBuffer)
N48AE_UNSUPPORTED_MANY(setIndirectCommandBuffers, MTLIndirectCommandBuffer)
N48AE_UNSUPPORTED_ONE(setVisibleFunctionTable, MTLVisibleFunctionTable)
N48AE_UNSUPPORTED_MANY(setVisibleFunctionTables, MTLVisibleFunctionTable)
N48AE_UNSUPPORTED_ONE(setIntersectionFunctionTable, MTLIntersectionFunctionTable)
N48AE_UNSUPPORTED_MANY(setIntersectionFunctionTables, MTLIntersectionFunctionTable)
N48AE_UNSUPPORTED_ONE(setAccelerationStructure, MTLAccelerationStructure)
N48AE_UNSUPPORTED_ONE(setDepthStencilState, MTLDepthStencilState)
N48AE_UNSUPPORTED_MANY(setDepthStencilStates, MTLDepthStencilState)
#undef N48AE_UNSUPPORTED_ONE
#undef N48AE_UNSUPPORTED_MANY
@end

// Reuse n48_xlate.h's reader, including opaque pointers and diagnostic handling.
// No translator/reflection dependency and no shader cache writes for this query.
static id n48ae_new_encoder(id fn, NSUInteger index) NS_RETURNS_RETAINED;
static id n48ae_new_encoder(id fn, NSUInteger index) {
    SEL selector = sel_registerName("bitcodeData");
    NSData *bc = [fn respondsToSelector:selector] ? ((id (*)(id, SEL))objc_msgSend)(fn, selector) : nil;
    if (![bc isKindOfClass:[NSData class]] || !bc.length || bc.length > N48AE_TEXT_MAX) {
        N48_ONCE("Metal 56 function has no usable AIR bitcode"); return nil;
    }
    static n48x_reader reader; static dispatch_once_t once; static int ready;
    dispatch_once(&once, ^{
        char why[256] = "";
        const char *override = n48_allow() ? getenv("N48M_TEST_LLVM_LIB") : NULL;
        ready = n48x_reader_load(&reader, N48X_GPUC_BASE, override, why, sizeof why) == 0;
        if (!ready) N48LOG("Metal 56 AIR reader unavailable: %s", why);
    });
    if (!ready) return nil;
    char *text = NULL, why[256] = ""; size_t length = 0;
    if (n48x_reader_print(&reader, bc.bytes, bc.length, &text, &length, why, sizeof why) != 0 || !text) {
        free(text); N48_ONCE("Metal 56 AIR read refused: %s", why); return nil;
    }
    NSData *data = [NSData dataWithBytesNoCopy:text length:length freeWhenDone:YES];
    return [[N48ArgumentEncoder alloc] initWithDevice:[fn device] text:data function:[fn name] buffer:index node:N48AE_NONE];
}
static n48ae_original_one n48ae_saved_one;
static n48ae_original_reflection n48ae_saved_reflection;
static BOOL n48ae_owns_function(id fn) {
    return !n48_is_ws() && [[fn device] isKindOfClass:[Navi48Device class]];
}
static id n48ae_hook_one(id fn, SEL cmd, NSUInteger index) NS_RETURNS_RETAINED;
static id n48ae_hook_one(id fn, SEL cmd, NSUInteger index) {
    if (!n48ae_owns_function(fn)) return n48ae_saved_one(fn, cmd, index);
    return n48ae_new_encoder(fn, index);
}
static id n48ae_hook_reflection(id fn, SEL cmd, NSUInteger index, MTLArgument *__autoreleasing *reflection) NS_RETURNS_RETAINED;
static id n48ae_hook_reflection(id fn, SEL cmd, NSUInteger index, MTLArgument *__autoreleasing *reflection) {
    if (!n48ae_owns_function(fn)) return n48ae_saved_reflection(fn, cmd, index, reflection);
    // No fabricated framework MTLStructType/MTLArgument objects. Encoder works
    // independently; callers requesting framework reflection receive nil.
    if (reflection) *reflection = nil;
    return n48ae_new_encoder(fn, index);
}
@implementation N48CLFnRefl219
- (NSArray *)arguments { return _a; }
- (NSArray *)bindings { return _a; }
- (NSArray *)builtInArguments { return @[]; }
@end
static n48cl219_refl_fn n48cl219_saved_refl;
static id n48cl219_hook_refl(id fn, SEL cmd, NSUInteger opt, id lib) {
    id r = n48cl219_saved_refl(fn, cmd, opt, lib);
    if (!n48cl219_on() || ![[fn device] isKindOfClass:[Navi48Device class]]) return r;
    if (r && [r respondsToSelector:@selector(arguments)] && [[r arguments] count]) return r;
    NSArray *a = n48air_fn_bindings(fn);
    if (!a) return r;
    N48_ONCE("Metal 219: function reflection from AIR metadata for %s (%lu arguments)", [[fn name] UTF8String] ?: "?", (unsigned long)a.count);
    if ([[fn name] hasPrefix:@"__entry_"]) n48cl222_mark_seen();   // Apple's OpenCL builds a program (its kernels are "__entry_<name>"): an OpenCL process from here, before its buffers are made
    N48CLFnRefl219 *o = [N48CLFnRefl219 new]; o->_a = a; return o;
}
static void n48cl219_install_hook(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        Class cls = NSClassFromString(@"_MTLFunction");
        SEL s = sel_registerName("reflectionWithOptions:pipelineLibrary:");
        Method m = cls ? class_getInstanceMethod(cls, s) : NULL;
        if (!m) { N48_ONCE("Metal 219: _MTLFunction has no reflectionWithOptions:pipelineLibrary:; OpenCL argument hook not installed"); return; }
        n48cl219_saved_refl = (n48cl219_refl_fn)method_getImplementation(m);
        if (!class_addMethod(cls, s, (IMP)n48cl219_hook_refl, method_getTypeEncoding(m))) method_setImplementation(m, (IMP)n48cl219_hook_refl);
    });
}
static void n48ae_install_hooks(void) {
    if (n48_is_ws()) return;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        Class cls = NSClassFromString(@"_MTLFunction");
        SEL one = sel_registerName("newArgumentEncoderWithBufferIndex:");
        SEL reflection = sel_registerName("newArgumentEncoderWithBufferIndex:reflection:");
        Method a = class_getInstanceMethod(cls, one), b = class_getInstanceMethod(cls, reflection);
        if (!a || !b) { N48_ONCE("Metal 56 _MTLFunction encoder methods unavailable; hook not installed"); return; }
        n48ae_saved_one = (n48ae_original_one)method_getImplementation(a);
        n48ae_saved_reflection = (n48ae_original_reflection)method_getImplementation(b);
        // Add on this class if inherited; never replace an ancestor's method.
        if (!class_addMethod(cls, one, (IMP)n48ae_hook_one, method_getTypeEncoding(a))) method_setImplementation(a, (IMP)n48ae_hook_one);
        if (!class_addMethod(cls, reflection, (IMP)n48ae_hook_reflection, method_getTypeEncoding(b))) method_setImplementation(b, (IMP)n48ae_hook_reflection);
    });
}
// Metal 56 END argenc
// Keep the installed WS census despite implementing three previously absent selectors.
#define class_respondsToSelector n48_m59_census_responds
#include "n48_census.h"    // build 18: the unimplemented-selector census (+load compares our classes with the running system's Metal protocols; logged once for a process that gets a device)
#undef class_respondsToSelector
@implementation Navi48Device

// Metal 295: -newArgumentEncoderWithArguments: (MoltenVK builds every descriptor-set encoder this way, Minecraft crashed on it).
// Apple's _MTLDevice turns the list into a layout object and asks -newIndirectArgumentEncoderWithLayout:, which the IOAccel base
// class answers with abort(). The layout here is the plain Tier 2 struct of n48ae_layout_descs. WindowServer and a process with
// Metal 3 off keep the base class's path, exactly as before.
typedef id (*n48ae_super_args_fn)(struct objc_super *, SEL, id, MTLStructType * __autoreleasing *) NS_RETURNS_RETAINED;
- (id)newIndirectArgumentEncoderWithLayout:(id)layout {
    if (layout) N48_ONCE("Metal 56 newIndirectArgumentEncoderWithLayout: unsupported framework layout; returning nil instead of abort");
    return nil;
}
- (id)newArgumentEncoderWithLayout:(id)layout { return [self newIndirectArgumentEncoderWithLayout:layout]; }
- (id<MTLArgumentEncoder>)newArgumentEncoderWithArguments:(NSArray<MTLArgumentDescriptor *> *)arguments {
    if (n48_is_ws()) {
        struct objc_super sup = { self, class_getSuperclass([Navi48Device class]) };
        return ((id (*)(struct objc_super *, SEL, id))objc_msgSendSuper)(&sup, _cmd, arguments);
    }
    if (![arguments isKindOfClass:[NSArray class]] || !arguments.count || arguments.count > N48AE_MEMBERS) {
        N48_ONCE("Metal 295 argument encoder refused: %lu arguments", (unsigned long)arguments.count); return nil;
    }
    n48ae_desc d[N48AE_MEMBERS]; size_t n = 0;
    for (MTLArgumentDescriptor *a in arguments) {
        if (![a isKindOfClass:[MTLArgumentDescriptor class]] || a.index > UINT32_MAX || a.arrayLength > UINT32_MAX || a.constantBlockAlignment > UINT32_MAX) {
            N48_ONCE("Metal 295 argument encoder refused: an argument is not a usable MTLArgumentDescriptor"); return nil;
        }
        static const enum n48ae_texture tt[] = { N48AE_TEX_1D, N48AE_TEX_1D_ARRAY, N48AE_TEX_2D, N48AE_TEX_2D_ARRAY, N48AE_TEX_2D_MS,
                                                N48AE_TEX_CUBE, N48AE_TEX_CUBE_ARRAY, N48AE_TEX_3D, N48AE_TEX_2D_MS, N48AE_TEX_BUFFER };
        const NSUInteger ty = (NSUInteger)a.textureType;
        d[n++] = (n48ae_desc){ .index = (uint32_t)a.index, .count = (uint32_t)a.arrayLength, .data_type = (uint32_t)a.dataType,
            .block_align = (uint32_t)a.constantBlockAlignment,
            .access = a.access == MTLBindingAccessReadWrite ? N48AE_READ_WRITE : a.access == MTLBindingAccessWriteOnly ? N48AE_WRITE : N48AE_READ,
            .texture = ty < sizeof tt / sizeof tt[0] ? tt[ty] : N48AE_TEX_2D };
    }
    n48ae_layout layout; const char *why = "";
    if (!n48ae_layout_descs(d, n, &layout, &why)) {
        N48_ONCE("Metal 295 argument encoder refused: %s (first data type %lu)", why, (unsigned long)arguments[0].dataType); return nil;
    }
    N48_ONCE("Metal 295 argument encoder from %lu descriptors: %u bytes, alignment %u", (unsigned long)n, layout.length, layout.alignment);
    return [[N48ArgumentEncoder alloc] initWithDevice:self layout:&layout];
}
- (id<MTLArgumentEncoder>)newArgumentEncoderWithArguments:(NSArray<MTLArgumentDescriptor *> *)arguments
                                               structType:(MTLStructType * __autoreleasing *)structType {
    if (structType) *structType = nil;
    if (n48_is_ws()) return nil;
    id<MTLArgumentEncoder> enc = [self newArgumentEncoderWithArguments:arguments];
    if (enc && structType) {
        // Populate *structType via Metal.framework; super's final layout->encoder hop hits our safe nil guard above.
        struct objc_super sup = { self, [MTLIOAccelDevice class] };
        SEL s = sel_registerName("newArgumentEncoderWithArguments:structType:");
        (void)((n48ae_super_args_fn)objc_msgSendSuper)(&sup, s, arguments, structType);
    }
    return enc;
}
// S5.2a: scanout stats / release for `mtlprobe dispflip` (root test path; absent on every other Metal device).
- (NSDictionary *)n48ScanoutStats { return n48s_stats(); }
- (NSDictionary *)n48ScanoutRelease { return n48s_release_request(); }

// MTLAddDevice asserts [newDevice conformsToProtocol:@protocol(MTLDevice)] (Metal line 1054; seen on the PC
//. Apple's AppleParavirtDevice declares MTLDeviceSPI + MTLDevice + NSObject in its class
// protocol list (pvm.x86 baseProtocols); MTLIOAccelDevice declares none. Add the same conformance at load.
+ (void)load {
    const char *names[] = { "MTLDeviceSPI", "MTLDevice" };
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        Protocol *p = objc_getProtocol(names[i]);
        BOOL added = p ? class_addProtocol(self, p) : NO;
        os_log(OS_LOG_DEFAULT, "Navi48Metal: +load protocol %{public}s found %d added %d", names[i], p != nil, added);
    }
    const char *bnames[] = { "MTLBuffer", "MTLResource" };   // N48Buffer conformance (no compile-time adoption)
    for (unsigned i = 0; i < sizeof(bnames) / sizeof(bnames[0]); i++) {
        Protocol *p = objc_getProtocol(bnames[i]);
        BOOL added = p ? class_addProtocol([N48Buffer class], p) : NO;
        os_log(OS_LOG_DEFAULT, "Navi48Metal: +load N48Buffer protocol %{public}s found %d added %d", bnames[i], p != nil, added);
    }
    { const char *n[] = { "MTLTexture", "MTLResource" }; n48_add_protocols([N48Texture class], n, 2, "N48Texture"); }
    { const char *n[] = { "MTLRenderPipelineState" }; n48_add_protocols([N48RenderPipelineState class], n, 1, "N48RenderPipelineState"); }
    { const char *n[] = { "MTLCommandQueue" }; n48_add_protocols([N48CommandQueue class], n, 1, "N48CommandQueue"); }
    { const char *n[] = { "MTLCommandBuffer" }; n48_add_protocols([N48CommandBuffer class], n, 1, "N48CommandBuffer"); }
    { const char *n[] = { "MTLRenderCommandEncoder", "MTLCommandEncoder" }; n48_add_protocols([N48RenderEncoder class], n, 2, "N48RenderEncoder"); }
    { const char *n[] = { "MTLBlitCommandEncoder", "MTLCommandEncoder" }; n48_add_protocols([N48BlitEncoder class], n, 2, "N48BlitEncoder"); }
    { const char *n[] = { "MTLComputeCommandEncoder", "MTLCommandEncoder" }; n48_add_protocols([N48ComputeEncoder class], n, 2, "N48ComputeEncoder"); }
    { const char *n[] = { "MTLComputePipelineState" }; n48_add_protocols([N48ComputePipelineState class], n, 1, "N48ComputePipelineState"); }
    { const char *n[] = { "MTLSamplerState" }; n48_add_protocols([N48SamplerState class], n, 1, "N48SamplerState"); }
    { const char *n[] = { "MTLDepthStencilState" }; n48_add_protocols([N48DepthStencilState class], n, 1, "N48DepthStencilState"); }
    { const char *n[] = { "MTLFence" }; n48_add_protocols([N48Fence class], n, 1, "N48Fence"); }
    { const char *n[] = { "MTLHeap" }; n48_add_protocols([N48Heap class], n, 1, "N48Heap"); }
    {   // build 18: the census (n48_census.h): which instance methods of the running system's Metal protocols do our classes lack? Computed here, logged by a process that gets a device (or printed with N48M_CENSUS=1).
        const n48cen_pair pairs[] = { { [N48RenderEncoder class], "N48RenderEncoder", "MTLRenderCommandEncoder" }, { [N48ComputeEncoder class], "N48ComputeEncoder", "MTLComputeCommandEncoder" },
            { [N48BlitEncoder class], "N48BlitEncoder", "MTLBlitCommandEncoder" }, { [N48CommandBuffer class], "N48CommandBuffer", "MTLCommandBuffer" }, { self, "Navi48Device", "MTLDevice" },
            { [N48Texture class], "N48Texture", "MTLTexture" }, { [N48Buffer class], "N48Buffer", "MTLBuffer" },
            { [N48RenderPipelineState class], "N48RenderPipelineState", "MTLRenderPipelineState" }, { [N48ComputePipelineState class], "N48ComputePipelineState", "MTLComputePipelineState" },   // (extra, beyond the contract: where RenderBox's newVisibleFunctionTableWithDescriptor:stage: lives)
            { [N48CommandQueue class], "N48CommandQueue", "MTLCommandQueue" }, { [N48SamplerState class], "N48SamplerState", "MTLSamplerState" }, { [N48DepthStencilState class], "N48DepthStencilState", "MTLDepthStencilState" },
            { [N48Fence class], "N48Fence", "MTLFence" }, { [N48Heap class], "N48Heap", "MTLHeap" }, { Nil, NULL, NULL } };
        unsigned total = n48cen_run(pairs);
        if (getenv("N48M_CENSUS")) { for (NSString *l in n48cen_lines) fprintf(stderr, "%s\n", l.UTF8String); fprintf(stderr, "census: %u selector(s) missing in all\n", total); }
    }
}
// build 18: the census lines saved by +load, logged once by a process that got a device.
static void n48_census_log(void) {
    static _Atomic int done_; if (atomic_exchange(&done_, 1)) return;
    for (NSString *l in n48cen_lines) N48LOG("%s", l.UTF8String);
    N48LOG("census: %lu (class, selector) pair(s) missing in this process", (unsigned long)n48cen_missing_set.count);
}

// lazyInitialize: log, then run the base (only if some superclass implements it).
- (void)lazyInitialize {
    Class sup = class_getSuperclass([Navi48Device class]);
    BOOL has = class_getInstanceMethod(sup, @selector(lazyInitialize)) != NULL;
    N48LOG("lazyInitialize (super implements: %d)", has);
    if (has) [super lazyInitialize];
}

// ---- 10a: buffers ----
- (id)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options {
    N48LOG("newBufferWithLength:%lu options:0x%lx", (unsigned long)length, (unsigned long)options);
    if (length == 0 || length > N48_MAX_BUFFER_LENGTH) { N48LOG("newBuffer: refused length"); return nil; }
    if (((options >> 4) & 0xF) > 2) {   // 11e: Shared, Managed, Private
        N48LOG("newBuffer: storage mode %lu not supported (Memoryless)", (unsigned long)((options >> 4) & 0xF));
        return nil;
    }
    NSError *err = nil;
    const BOOL gld = n48gld220_caller(__builtin_return_address(0));
    if (gld && access("/private/tmp/n48m-nozero220-off", F_OK) != 0) options |= N48_OPT_NOZERO;   // OpenGL / OpenCL promise no initial contents
    const int force = gld && ((options >> 4) & 0xF) == 1 && n48tw214_rule() != 0 && n48cl220_process() && access("/private/tmp/n48m-noglmanaged223", F_OK) != 0;   // OpenCL processes only
    n48tw223_force = force;
    N48Buffer *b = [[N48Buffer alloc] initWithDevice:self length:length options:options error:&err];
    n48tw223_force = 0;
    if (!b) N48LOG("newBuffer: failed: %s", err.localizedDescription.UTF8String);
    return b;
}

- (id)newBufferWithBytes:(const void *)bytes length:(NSUInteger)length options:(MTLResourceOptions)options {
    N48LOG("newBufferWithBytes:length:%lu options:0x%lx", (unsigned long)length, (unsigned long)options);
    N48Buffer *b = [self newBufferWithLength:length options:options];
    if (b && [b contents] && bytes) { memcpy([b contents], bytes, length); [b n48DidModify:NSMakeRange(0, length)]; }   // A twin buffer gets the bytes in video memory too (214: no mark)
    else if (b && bytes) N48LOG("newBufferWithBytes: buffer has no CPU mapping (Private): contents NOT copied");
    return b;
}

// ---- 11e: samplers ----
- (id)newSamplerStateWithDescriptor:(MTLSamplerDescriptor *)d {
    N48LOGR("newSamplerStateWithDescriptor:");
    NSError *err = nil;
    N48SamplerState *s = [[N48SamplerState alloc] initWithDevice:self descriptor:d error:&err];
    if (!s) N48LOG("newSamplerState: failed: %s", err.localizedDescription.UTF8String);
    return s;
}

// ---- 11e R2: compute pipelines from the SPIR-V cache (a miss dumps the AIR; in WindowServer it returns a no-op placeholder (#12 R1), elsewhere an NSError) ----
// A classic pipeline remembers its function (as a one-function descriptor) for the threadgroup specialisation; M4 pipelines already carry theirs.
static void n48tg195_keep(N48ComputePipelineState *p, id fn) {
    if (!p || !fn || n48tg195_off() || objc_getAssociatedObject(p, &n48_m101_descriptor_key)) return;
    MTLComputePipelineDescriptor *d = [MTLComputePipelineDescriptor new]; d.computeFunction = fn;
    objc_setAssociatedObject(p, &n48_m101_descriptor_key, d, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static __thread int n48pc217_desc;   // Set while a descriptor entry point creates its pipeline (those get descriptor-specific associated state: not shared)
- (id)n48NewComputePipeline217d:(id)fn error:(NSError **)error { n48pc217_desc++; id p = [self n48NewComputePipeline:fn error:error]; n48pc217_desc--; return p; }
- (id)n48NewComputePipeline:(id)fn error:(NSError **)error {
    if (error) *error = nil;   // Metal clears the error on success; Premiere (DS::BuildPipelineState) passes an uninitialised NSError* and drops the pipeline when it is not nil
    NSError *e = nil;
    N48_LK_SCOPE;   // build 18 (P3): the descriptor variants install the kernel's link context just before calling this; a plain function-based call must never see an old one
    // A PROCESS-WIDE CACHE OF COMPUTE PIPELINES for plain kernels (no link context). Applications that make the
    // same pipeline again and again (Geekbench 7 Video Filter: ~40 a frame, 882 in a run; Photo Filter ~11 a frame; games compiling on the
    // fly) paid ~0.14 ms each, mostly reading the translated SPIR-V back from the disk cache and parsing its JSON sidecar. A pipeline state
    // is immutable, so the same object is handed out again for a function with the same bitcode (SHA-256, remembered on the function
    // object) and name. Placeholders (no-op pipelines awaiting a translation) are never cached. Not WindowServer. Kill file /private/tmp/n48m-nopsocache217.
    NSString *ck217 = nil;
    if (!n48pc217_desc && n48_lk_for(fn) == nil && !n48_is_ws() && access("/private/tmp/n48m-nopsocache217", F_OK) != 0) {
        SEL bs = NSSelectorFromString(@"bitcodeData"); static const char k217;
        NSString *sha = objc_getAssociatedObject(fn, &k217);
        if (!sha && [fn respondsToSelector:bs]) { NSData *bc = ((NSData *(*)(id, SEL))objc_msgSend)(fn, bs); if (bc.length) { sha = n48_sha256hex(bc); if (sha) objc_setAssociatedObject(fn, &k217, sha, OBJC_ASSOCIATION_RETAIN_NONATOMIC); } }
        if (sha) ck217 = [NSString stringWithFormat:@"%@|%@|%lu", sha, [fn respondsToSelector:@selector(name)] ? [fn name] : @"?", (unsigned long)n48_tl_rsc];
    }
    static NSMutableDictionary *g217; static NSLock *l217; static dispatch_once_t o217; dispatch_once(&o217, ^{ g217 = [NSMutableDictionary dictionary]; l217 = [NSLock new]; });
    if (ck217) { [l217 lock]; N48ComputePipelineState *hit = g217[ck217]; [l217 unlock];
        if (hit && ![hit noop]) { n48tg195_keep(hit, fn); static _Atomic int s217; if (atomic_fetch_add(&s217, 1) == 0) N48LOG("Metal 217: compute pipeline reused from the process-wide cache"); return hit; } }
    if (n48_lk_for(fn) == nil) n48_lk_install(2, nil);
    N48ComputePipelineState *p = [[N48ComputePipelineState alloc] initWithDevice:self function:fn error:&e];
    if (p) { n48tg195_keep(p, fn); if (ck217 && ![p noop]) { [l217 lock]; if (g217.count >= 4096) [g217 removeAllObjects]; g217[ck217] = p; [l217 unlock]; } return p; }
    if(e.code==N48V_ERROR){if(error)*error=e;return nil;}
    const BOOL inproc = (e.code == 41 && n48x_active()) ? YES : NO;
    // build 16 (P4): the first attempt of an application that translates in process is NOT a failure: it is a miss in the bundle's own cache, followed by "inproc OK" and a created pipeline (0 COMPUTE FALLBACK lines in the b14 trial).
    if (inproc) N48LOG("compute pipeline: not in the bundle's spvcache (%s); trying the in-process translation", e.localizedDescription.UTF8String);
    else N48LOG("compute pipeline creation failed: %s", e.localizedDescription.UTF8String);
    if (inproc && n48x_translate_fn(fn, "kernel", n48_now() + (uint64_t)N48G_SYNC_WAIT_MS * 1000000ull)) {   // bundle 14: translate in this process first; the dump + daemon wait below are then skipped
        NSError *e3 = nil;
        N48ComputePipelineState *p3 = [[N48ComputePipelineState alloc] initWithDevice:self function:fn error:&e3];
        if (p3) { n48tg195_keep(p3, fn); return p3; }
        if (n48m3h_hard_error(n48_m3_status() == N48M3_ENABLED, (int)e3.code)) { if (error) *error = e3; return nil; }
        N48LOG("compute pipeline creation failed after the in-process translation: %s", e3.localizedDescription.UTF8String);
    }
    if (atomic_load_explicit(&n48gl_live, memory_order_relaxed) && n48glrefl_is_gl(fn)) {
        if (error) *error=n48_err(194,@"GL compute-stage translation failed; no no-op placeholder");
        N48_ONCE("GL compute stage refused: translation failed (renderer may use software processing)"); return nil;
    }
    if (!inproc && e.code == 41 && n48_fallback_ok() && n48g_syncwait_applies(n48_is_ws(), atomic_load(&n48_app_admitted), n48_force_fallback(), n48_test_fb_as_ws())) {
        // C1 (build 6): an admitted application dumps the kernel's AIR, then waits up to 3 s for the daemon's translation before it settles for the no-op placeholder below.
        NSMutableArray *dp = [NSMutableArray array], *dn = [NSMutableArray array];
        n48_dump_function(fn, "kernel", dp, dn);
        NSString *ksha = n48_fn_sha(fn);
        if (ksha && n48_sync_wait("kernel", @[ ksha ], YES)) {
            NSError *e2 = nil;
            N48ComputePipelineState *p2 = [[N48ComputePipelineState alloc] initWithDevice:self function:fn error:&e2];
            if (p2) { n48tg195_keep(p2, fn); return p2; }
            if (n48m3h_hard_error(n48_m3_status() == N48M3_ENABLED, (int)e2.code)) { if (error) *error = e2; return nil; }
            N48LOG("compute pipeline creation failed after the wait: %s", e2.localizedDescription.UTF8String);
        }
    }
    if (e.code == 41 && n48_fallback_ok()) {
        // #12 R1: WindowServer (or N48M_FORCE_FALLBACK with N48M_ALLOW) gets a VALID pipeline whose dispatches are no-ops: MPS aborts
        // (MTLReportFailure) on a compute pipeline error, a missing desktop effect is survivable. Same rule as the render FALLBACK.
        NSMutableArray *paths = [NSMutableArray array], *notes = [NSMutableArray array];
        if (!inproc) n48_dump_function(fn, "kernel", paths, notes);
        N48LOG("COMPUTE FALLBACK %s (%s); %s: %s", ([fn respondsToSelector:@selector(name)] ? [fn name] : @"?").UTF8String, e.localizedDescription.UTF8String, inproc ? "not dumped (in-process translation did not produce it)" : "AIR dumped", [paths componentsJoinedByString:@"; "].UTF8String);
        N48ComputePipelineState *ph = [[N48ComputePipelineState alloc] initPlaceholderWithDevice:self function:fn]; n48tg195_keep(ph, fn); return ph;
    }
    if (e.code == 41) {
        NSMutableArray *paths = [NSMutableArray array], *notes = [NSMutableArray array];
        if (!inproc) n48_dump_function(fn, "kernel", paths, notes);
        e = n48_err(100, [NSString stringWithFormat:@"Navi48Metal: compute pipeline not in spvcache; AIR dumped for offline translation: %@%@", [paths componentsJoinedByString:@"; "],
                          notes.count ? [@" | problems: " stringByAppendingString:[notes componentsJoinedByString:@"; "]] : @""]);
        N48LOG("%s", e.localizedDescription.UTF8String);
    }
    if (error) *error = e;
    return nil;
}
- (id)newComputePipelineStateWithFunction:(id)fn error:(NSError **)error { N48LOG("newComputePipelineStateWithFunction:error:"); return [self n48NewComputePipeline:fn error:error]; }
- (id)newComputePipelineStateWithFunction:(id)fn options:(NSUInteger)o reflection:(void *)r error:(NSError **)error {
    if ((o & MTLPipelineOptionFailOnBinaryArchiveMiss) && !n48ar_check(self,nil,o,error)) return nil;
    (void)o; N48LOG("newComputePipelineStateWithFunction:options:reflection:error:"); id p140 = [self n48NewComputePipeline:fn error:error];
    if (p140 && r) { MTLComputePipelineReflection *c140 = n48refl_compute(self, fn); if (c140) *(MTLAutoreleasedComputePipelineReflection *)r = c140; }
    return p140; }
- (void)newComputePipelineStateWithFunction:(id)fn completionHandler:(void (^)(id, NSError *))h {
    N48LOG("newComputePipelineStateWithFunction:completionHandler:"); NSError *e = nil; id p = [self n48NewComputePipeline:fn error:&e]; if (h) h(p, e); }
- (void)newComputePipelineStateWithFunction:(id)fn options:(NSUInteger)o completionHandler:(void (^)(id, id, NSError *))h {
    if (o & MTLPipelineOptionFailOnBinaryArchiveMiss) { NSError *miss=nil; if (!n48ar_check(self,nil,o,&miss)) { if(h)h(nil,nil,miss); return; } }
    (void)o; N48LOG("newComputePipelineStateWithFunction:options:completionHandler:"); NSError *e = nil; id p = [self n48NewComputePipeline:fn error:&e]; if (h) h(p, p ? n48refl_compute(self, fn) : nil, e); }
// native #12 luma: QuartzCore's CA::OGL::MetalContext::get_compute_pipeline (compute_average_luma, glass backdrop tint, Reduce Transparency off) sends
// -newComputePipelineStateWithDescriptor:error: (CONFIRMED: selector reference at QuartzCore 0x7ff80d2e6c74 resolves through the cache). That selector was not
// implemented here, the inherited one returned nil although the spvcache has the kernel, and QuartzCore aborts on nil (abort_with_payload, function=compute_average_luma).
#include "n48_prelink210.inc"
- (id)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d error:(NSError **)error {
    d = n48pl_rewrite(self, d); n48x_linkage_compute(d); N48LOG("newComputePipelineStateWithDescriptor:error:"); id p219 = n48sin_keep([self n48NewComputePipeline217d:d.computeFunction error:error], d); n48cl219_mark(self, d, p219, NULL); return p219; }
- (void)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d completionHandler:(void (^)(id, NSError *))h {
    d = n48pl_rewrite(self, d); n48x_linkage_compute(d); N48LOG("newComputePipelineStateWithDescriptor:completionHandler:"); NSError *e = nil; id p = n48sin_keep([self n48NewComputePipeline217d:d.computeFunction error:&e], d); if (h) h(p, e); }
- (id)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d options:(NSUInteger)o reflection:(void *)r error:(NSError **)error {
    if ((o & MTLPipelineOptionFailOnBinaryArchiveMiss) && !n48ar_check(self,d,o,error)) return nil;
    (void)o; d = n48pl_rewrite(self, d); n48x_linkage_compute(d); N48LOG("newComputePipelineStateWithDescriptor:options:reflection:error:"); id p140 = n48sin_keep([self n48NewComputePipeline217d:d.computeFunction error:error], d);
    if (p140 && r) { MTLComputePipelineReflection *c140 = n48refl_compute(self, d.computeFunction); if (c140) *(MTLAutoreleasedComputePipelineReflection *)r = c140; }
    n48cl219_mark(self, d, p140, r);
    return p140; }
- (void)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d options:(NSUInteger)o completionHandler:(void (^)(id, id, NSError *))h {
    if (o & MTLPipelineOptionFailOnBinaryArchiveMiss) { NSError *miss=nil; if (!n48ar_check(self,d,o,&miss)) { if(h)h(nil,nil,miss); return; } }
    (void)o; d = n48pl_rewrite(self, d); n48x_linkage_compute(d); N48LOG("newComputePipelineStateWithDescriptor:options:completionHandler:"); NSError *e = nil; id p = n48sin_keep([self n48NewComputePipeline217d:d.computeFunction error:&e], d); if (h) h(p, p ? n48refl_compute(self, d.computeFunction) : nil, e); }

// ---- 10c: textures ----
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d {
    N48LOGR("newTextureWithDescriptor: %lux%lu pf %lu usage 0x%lx", (unsigned long)d.width, (unsigned long)d.height, (unsigned long)d.pixelFormat, (unsigned long)d.usage);
    NSError *err = nil;
    N48Texture *t = [[N48Texture alloc] initWithDevice:self descriptor:d error:&err];
    if (!t) N48LOG("newTextureWithDescriptor NIL: pf %lu type %lu usage 0x%lx storage %lu %lux%lux%lu mips %lu array %lu samples %lu (%s)", (unsigned long)d.pixelFormat, (unsigned long)d.textureType,
                   (unsigned long)d.usage, (unsigned long)d.storageMode, (unsigned long)d.width, (unsigned long)d.height, (unsigned long)d.depth, (unsigned long)d.mipmapLevelCount,
                   (unsigned long)d.arrayLength, (unsigned long)d.sampleCount, err.localizedDescription.UTF8String);
    return t;
}

// 11h.6: IOSurface-backed texture (plane 0 of a single-plane 32 bpp surface); nil + log when the surface cannot be imported.
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d iosurface:(IOSurfaceRef)s plane:(NSUInteger)plane {
    N48LOGR("newTextureWithDescriptor:iosurface:plane: %lux%lu pf %lu usage 0x%lx plane %lu", (unsigned long)d.width, (unsigned long)d.height, (unsigned long)d.pixelFormat, (unsigned long)d.usage, (unsigned long)plane);
    NSError *err = nil;
    N48Texture *t = [[N48Texture alloc] initWithDevice:self descriptor:d iosurface:s plane:plane error:&err];
    if (!t) N48LOG("newTextureWithDescriptor:iosurface:plane: NIL: pf %lu type %lu usage 0x%lx storage %lu %lux%lu plane %lu (%s)", (unsigned long)d.pixelFormat, (unsigned long)d.textureType,
                   (unsigned long)d.usage, (unsigned long)d.storageMode, (unsigned long)d.width, (unsigned long)d.height, (unsigned long)plane, err.localizedDescription.UTF8String);
    return t;
}

// ---- 12: client-memory buffers and textures (QuartzCore: -newTiledTextureWithBytesNoCopy:length:descriptor:offset:bytesPerRow:, 4 per second at the login screen) ----
- (id)newBufferWithBytesNoCopy:(void *)p length:(NSUInteger)len options:(MTLResourceOptions)o deallocator:(void (^)(void *, NSUInteger))d {
    N48LOGR("newBufferWithBytesNoCopy:length:%lu options:0x%lx", (unsigned long)len, (unsigned long)o);
    // GLD wraps the caller's memory (Shared + its bit 20) for every clEnqueueRead/WriteBuffer; importing it pins the pages each
    // time (1 MiB: 2.9 ms, 0.4 GB/s). Refused below 64 MiB, GLD copies through its own staging buffer (1 MiB: 0.27 ms); larger wraps stay
    // imported (its staging path is slower there). /private/tmp/n48m-wrap220 keeps every wrap.
    if (((o >> 4) & 0xF) == 0 && (o & (1ull << 20)) && len < (64u << 20) && n48gld220_caller(__builtin_return_address(0)) && access("/private/tmp/n48m-wrap220", F_OK) != 0) {
        N48_ONCE("Metal 220: transient no-copy wraps of OpenCL / OpenGL (< 64 MiB) are refused; the renderer copies through its staging buffer");
        return nil;   // a refused buffer never owned the memory: the deallocator is not called
    }
    if (n48tw220_want(o, len) && (uint64_t)len > N48_IMPORT_MAX_BO && access("/private/tmp/n48m-nopieces223", F_OK) != 0 && p
        && !((uintptr_t)p & (N48R.hostAlign ? N48R.hostAlign - 1 : 4095)) && !(len & (N48R.hostAlign ? N48R.hostAlign - 1 : 4095))) {
        // larger than one import (Geekbench OpenCL Feature Matching's 547 MiB scale-space cube was refused, became host memory, and its
        // copy kernel ran over PCIe at ~41 GB/s): import the client's memory in pieces of <= N48_IMPORT_MAX_BO as the twin's CPU copy. The
        // client's deallocator runs once, after the last piece is released; never if the twin is not made (a refused buffer never owns it).
        N48DeallocBox223 *box = [N48DeallocBox223 new]; box->d = [d copy]; box->p = p; box->len = len;
        NSMutableArray *pcs = [NSMutableArray array]; NSError *e3 = nil; BOOL okp = YES;
        for (NSUInteger off = 0; off < len && okp; off += (NSUInteger)N48_IMPORT_MAX_BO) {
            const NSUInteger pl = MIN((NSUInteger)N48_IMPORT_MAX_BO, len - off);
            N48Buffer *pc = [[N48Buffer alloc] initWithDevice:self bytesNoCopy:(char *)p + off length:pl options:o & ~(NSUInteger)0xF0 deallocator:^(void *q, NSUInteger l) { (void)q; (void)l; (void)box; } error:&e3];
            if (pc) [pcs addObject:pc]; else okp = NO;
        }
        N48Buffer *t = okp ? [[N48Buffer alloc] initN48TwinOfNoCopyPieces:pcs pointer:p device:self length:len options:o error:&e3] : nil;
        if (t) {
            box->armed = YES;
            N48LOG("Metal 223: no-copy Managed buffer of %lu bytes (> %llu MiB) got a video-memory twin over %lu imported pieces", (unsigned long)len, (unsigned long long)(N48_IMPORT_MAX_BO >> 20), (unsigned long)pcs.count);
            return t;
        }
        N48LOG("Metal 223: pieced twin of %lu bytes refused (%s): the renderer falls back", (unsigned long)len, e3.localizedDescription.UTF8String ?: "?");
        return nil;
    }
    if (n48tw220_want(o, len)) {
        NSError *e2 = nil; N48Buffer *cpu = [[N48Buffer alloc] initWithDevice:self bytesNoCopy:p length:len options:o & ~(NSUInteger)0xF0 deallocator:d error:&e2];
        if (cpu) {
            N48Buffer *t = [[N48Buffer alloc] initN48TwinOfNoCopy:cpu device:self length:len options:o error:&e2];
            if (t) {
                static _Atomic uint64_t n, by; const uint64_t k = atomic_fetch_add(&n, 1) + 1, b2 = atomic_fetch_add(&by, (uint64_t)len) + (uint64_t)len;
                if (k <= 4 || (k & (k - 1)) == 0) N48LOG("Metal 220: no-copy Managed buffer #%llu (%lu bytes, options 0x%lx) got a video-memory twin (%llu MiB so far)", (unsigned long long)k, (unsigned long)len, (unsigned long)o, (unsigned long long)(b2 >> 20));
                return t;
            }
            N48LOG("Metal 220: video-memory twin refused (%s): the no-copy buffer stays host memory", e2.localizedDescription.UTF8String ?: "?");
            return cpu;   // owns the memory now (its deallocator runs at its release)
        }
    }
    NSError *e = nil; N48Buffer *b = [[N48Buffer alloc] initWithDevice:self bytesNoCopy:p length:len options:o deallocator:d error:&e];
    if (!b) N48LOG("newBufferWithBytesNoCopy: NIL: %s", e.localizedDescription.UTF8String);   // a refused buffer never owned the memory: the deallocator is NOT called
    return b;
}
- (id)n48NoCopyTexture:(void *)p length:(NSUInteger)len deallocator:(void (^)(void *, NSUInteger))dl descriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr what:(const char *)what {
    if (n48bc_bytes(d.pixelFormat)) { N48LOG("%s: BC no-copy textures are unsupported",what); return nil; }
    N48Buffer *b = [self newBufferWithBytesNoCopy:p length:len options:MTLResourceStorageModeShared deallocator:dl];
    if (!b) { N48LOG("%s: NIL (buffer over the client memory refused); pf %lu type %lu usage 0x%lx storage %lu %lux%lu", what, (unsigned long)d.pixelFormat, (unsigned long)d.textureType,
                     (unsigned long)d.usage, (unsigned long)d.storageMode, (unsigned long)d.width, (unsigned long)d.height); return nil; }
    return [b newTextureWithDescriptor:d offset:off bytesPerRow:bpr];   // the texture keeps the buffer, the buffer keeps the memory until the deallocator runs
}
- (id)newTiledTextureWithBytesNoCopy:(void *)p length:(NSUInteger)len descriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr {
    return [self n48NoCopyTexture:p length:len deallocator:nil descriptor:d offset:off bytesPerRow:bpr what:"newTiledTextureWithBytesNoCopy:length:descriptor:offset:bytesPerRow:"];
}
- (id)newTiledTextureWithBytesNoCopy:(void *)p length:(NSUInteger)len deallocator:(void (^)(void *, NSUInteger))dl descriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr {
    return [self n48NoCopyTexture:p length:len deallocator:dl descriptor:d offset:off bytesPerRow:bpr what:"newTiledTextureWithBytesNoCopy:length:deallocator:descriptor:offset:bytesPerRow:"];
}
- (id)newTextureWithBytesNoCopy:(void *)p length:(NSUInteger)len descriptor:(MTLTextureDescriptor *)d deallocator:(void (^)(void *, NSUInteger))dl {
    const N48Fmt *f = n48_fmt(d.pixelFormat);
    return [self n48NoCopyTexture:p length:len deallocator:dl descriptor:d offset:0 bytesPerRow:f ? d.width * f->bpp : 0 what:"newTextureWithBytesNoCopy:length:descriptor:deallocator:"];
}

// ---- m11 H1: heaps (see N48Heap) ----
- (id)newHeapWithDescriptor:(MTLHeapDescriptor *)d {
    N48LOG("newHeapWithDescriptor: size %lu storage %lu cache %lu hazard %lu type %lu", (unsigned long)d.size, (unsigned long)d.storageMode, (unsigned long)d.cpuCacheMode, (unsigned long)d.hazardTrackingMode, (unsigned long)d.type);
    if (!n48_is_ws()) return [[N48MemoryHeap alloc] initWithDevice:self descriptor:d]; // M65
    return [[N48Heap alloc] initWithDevice:self descriptor:d];
}
- (MTLSizeAndAlign)heapBufferSizeAndAlignWithLength:(NSUInteger)len options:(MTLResourceOptions)o { if (!n48_is_ws()) return n48_heap_size_align(self, len, o, nil); (void)o; return (MTLSizeAndAlign){ len, N48_HEAP_ALIGN }; }
- (MTLSizeAndAlign)heapTextureSizeAndAlignWithDescriptor:(MTLTextureDescriptor *)d {
    if (!n48_is_ws()) return d ? n48_heap_size_align(self, 0, 0, d) : (MTLSizeAndAlign){0, 1}; // M65
    NSUInteger sz = 0, al = N48_HEAP_ALIGN; if (!n48_heap_tex_sa(d, &sz, &al)) { N48LOG("heapTextureSizeAndAlignWithDescriptor: pf %lu not supported: size 0", (unsigned long)d.pixelFormat); }
    return (MTLSizeAndAlign){ sz, al };
}

// ---- gap census: depth/stencil state, fences, limits ----
- (id)newDepthStencilStateWithDescriptor:(MTLDepthStencilDescriptor *)d {
    N48LOG("newDepthStencilStateWithDescriptor:");
    return [[N48DepthStencilState alloc] initWithDevice:self descriptor:d];
}
// MTLIOAccelDevice -newFence SEGVs on this device (measured: -[MTLIOAccelDevice newFence] -> _dispatch_sync_f on a NULL queue).
- (id)newFence { N48LOGR("newFence"); return [[N48Fence alloc] initWithDevice:self]; }
// MTLIOAccelDevice -currentAllocatedSize SEGVs on this device (measured: it reads the IOAccel resource pool we do not have).
- (NSUInteger)currentAllocatedSize { return (NSUInteger)atomic_load(&n48_alloc_total); }
- (NSUInteger)maxThreadgroupMemoryLength { return 32768; }   // Metal reports 32 KiB on every Mac GPU; RADV's local-memory limit is larger, so any kernel that fits here fits there
- (MTLSize)maxThreadsPerThreadgroup { return MTLSizeMake(1024, 1024, 1024); }   // maxComputeWorkGroupSize 1024,1024,1024 (RADV gfx1201)
// bundle 10: 1 always; 2 / 4 / 8 when the device's framebuffer colour AND depth/stencil counts include them (RADV open); before RADV is open (asking must not open it) 4 only, which Vulkan requires of every device.
- (BOOL)supportsSampleCount:(NSUInteger)n { unsigned m = n48_ms_mask(); return n48ms_device_supports((unsigned long)n, N48R.ok ? 1 : 0, m, m) ? YES : NO; }
// Preserve the installed inherited answers in WindowServer, including its legacy
// private YES answer. Applications get the actual enabled-format capability.
- (BOOL)supportsBCTextureCompression { return n48_is_ws() ? [super supportsBCTextureCompression] : n48_bc_available(); }
- (BOOL)isBCTextureCompressionSupported { return n48_is_ws() ? [super isBCTextureCompressionSupported] : n48_bc_available(); }
- (BOOL)supports3DBCTextures {
    if (n48_is_ws()) return [super supports3DBCTextures];
    if (!n48_bc_available()) return NO;
    for (unsigned i=0;i<sizeof n48_bcfmts/sizeof *n48_bcfmts;i++) {
        VkImageFormatProperties p;
        if (vkGetPhysicalDeviceImageFormatProperties(N48R.pd,n48_bcfmts[i].vk,VK_IMAGE_TYPE_3D,VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,0,&p)!=VK_SUCCESS) return NO;
    }
    return YES;
}
- (BOOL)supportsTextureSampleCount:(NSUInteger)n { return [self supportsSampleCount:n]; }
- (NSUInteger)minimumTextureBufferAlignmentForPixelFormat:(MTLPixelFormat)pf { (void)pf; return 256; }
- (BOOL)isDepth24Stencil8PixelFormatSupported { return NO; }

// ---- 10b: queues ----
// -[_MTLCommandQueue dealloc] calls [_dev _purgeDevice] -> MTLIOAccelCommandBufferStoragePoolPurge on pools our
// device never created (SEGV in os_unfair_lock_lock, seen. We own no IOAccel pools: nothing to purge.
- (void)_purgeDevice { N48LOG("_purgeDevice (no IOAccel pools; skipped)"); }

- (id)n48NewQueue:(id)desc {
    NSError *err = nil;
    // Refuse before allocation: the superclass cannot safely deallocate an
    // object whose init has not run. Preserve RADV-before-super ordering.
    if (!n48_radv_open(&err)) {
        N48LOG("newCommandQueue: failed: %s", err.localizedDescription.UTF8String);
        return nil;
    }
    N48CommandQueue *q = [[N48CommandQueue alloc] initWithDevice:self descriptor:desc error:&err];
    if (!q) N48LOG("newCommandQueue: failed: %s", err.localizedDescription.UTF8String);
    return q;
}
- (id)newCommandQueue { N48LOG("newCommandQueue"); return [self n48NewQueue:nil]; }
- (id)newCommandQueueWithMaxCommandBufferCount:(NSUInteger)n { (void)n; N48LOG("newCommandQueueWithMaxCommandBufferCount:"); return [self n48NewQueue:nil]; }
- (id)newCommandQueueWithDescriptor:(id)d { N48LOG("newCommandQueueWithDescriptor:"); return [self n48NewQueue:d]; }

// ---- 10d: pipeline creation from the SPIR-V cache; a miss dumps the AIR and returns an NSError (all four forms;
// MTLCompiler is nil on _MTLDevice, F1) ----
- (id)n48NewPipeline:(MTLRenderPipelineDescriptor *)d error:(NSError **)error {
    if (error) *error = nil;   // Metal clears the error on success; Premiere (DS::BuildPipelineState) passes an uninitialised NSError* and drops the pipeline when it is not nil
    NSError *e = nil;
    N48_LK_SCOPE;   // build 18 (P3): the link contexts live for this creation only
    n48x_linkage_render(d);   // bundle 14 (section 3): one LINKAGE IGNORED line per pipeline whose descriptor links functions
    N48RenderPipelineState *p = [[N48RenderPipelineState alloc] initWithDevice:self descriptor:d error:&e];
    if (p) return p;
    if (e.code == 41 && n48x_active()) N48LOG("render pipeline: not in the bundle's spvcache (%s); the in-process translation was already tried for its functions", e.localizedDescription.UTF8String);   // build 16 (P4)
    else N48LOG("pipeline creation failed: %s", e.localizedDescription.UTF8String);
    NSError *dump = n48x_active() ? e : n48_dump_pipeline(d);   // cache miss: leave the AIR for the host Mac to translate (bundle 14: not when this process translates in process - it already tried)
    if (error) *error = [e.code == 41 ? dump : e copy];
    return nil;
}
- (id)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)error {
    N48LOG("newRenderPipelineStateWithDescriptor:error:");
    return [self n48NewPipeline:d error:error];
}
- (id)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d options:(NSUInteger)opts reflection:(void *)refl error:(NSError **)error {
    if ((opts & MTLPipelineOptionFailOnBinaryArchiveMiss) && !n48ar_check(self,d,opts,error)) return nil;
    (void)opts;
    N48LOG("newRenderPipelineStateWithDescriptor:options:reflection:error:");
    id p85 = [self n48NewPipeline:d error:error];
    if (p85 && refl && atomic_load_explicit(&n48gl_live, memory_order_relaxed)) {   // The OpenGL renderer binds uniforms / textures by this reflection
        SEL bc85 = NSSelectorFromString(@"bitcodeData"); id vf85 = d.vertexFunction;
        NSData *vb = [vf85 respondsToSelector:bc85] ? ((NSData *(*)(id, SEL))objc_msgSend)(vf85, bc85) : nil;
        MTLRenderPipelineReflection *r85 = (vb && n48glir_is(vb.bytes, vb.length)) ? n48glrefl_make(objc_getAssociatedObject(p85, &n48glrefl_key)) : nil;
        if (r85) *(MTLAutoreleasedRenderPipelineReflection *)refl = r85;
    } else if (p85 && refl) {   // A native Metal pipeline
        MTLRenderPipelineReflection *r140 = n48refl_render(self, d.vertexFunction, d.fragmentFunction, d.vertexDescriptor);
        if (r140) *(MTLAutoreleasedRenderPipelineReflection *)refl = r140;
    }
    return p85;
}
- (void)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d completionHandler:(void (^)(id, NSError *))h {
    N48LOG("newRenderPipelineStateWithDescriptor:completionHandler:");
    NSError *e = nil; id p = [self n48NewPipeline:d error:&e]; if (h) h(p, e);
}
- (void)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d options:(NSUInteger)opts completionHandler:(void (^)(id, id, NSError *))h {
    if (opts & MTLPipelineOptionFailOnBinaryArchiveMiss) { NSError *miss=nil; if (!n48ar_check(self,d,opts,&miss)) { if(h)h(nil,nil,miss); return; } }
    (void)opts;
    N48LOG("newRenderPipelineStateWithDescriptor:options:completionHandler:");
    NSError *e = nil; id p = [self n48NewPipeline:d error:&e];
    if (h) h(p, (p && !atomic_load_explicit(&n48gl_live, memory_order_relaxed)) ? n48refl_render(self, d.vertexFunction, d.fragmentFunction, d.vertexDescriptor) : nil, e);
}

// Diagnostic: name any selector Metal sends that we (and our superclasses) do not implement, before the
// standard exception. Seen: -[_MTLDevice initLimits] -> doesNotRecognizeSelector.
- (void)doesNotRecognizeSelector:(SEL)sel {
    os_log(OS_LOG_DEFAULT, "Navi48Metal: UNRECOGNIZED selector %{public}s", sel_getName(sel));
    if (n48_stderr_on()) fprintf(stderr, "Navi48Metal: UNRECOGNIZED selector %s\n", sel_getName(sel));
    [super doesNotRecognizeSelector:sel];
}

- (instancetype)initWithAcceleratorPort:(uint32_t)port {
    os_log(OS_LOG_DEFAULT, "Navi48Metal: initWithAcceleratorPort 0x%x", port);
    if (n48_stderr_on()) fprintf(stderr, "Navi48Metal: initWithAcceleratorPort 0x%x\n", port);
    if (port) atomic_store(&n48_name_port, port);
    const char *why = n48_admit(port);   // 11b: process filter, kill file, Ready, crash counter
    self = [super initWithAcceleratorPort:port];
    if (why) {
        // Declining BEFORE the base init crashed (measured: the un-initialised object is released by ARC and
        // -[_MTLDevice dealloc] -> dispatch_release(NULL) SEGVs), so the base init runs first and the object is then
        // dropped: ARC releases the fully initialised self and Metal sees nil.
        os_log(OS_LOG_DEFAULT, "Navi48Metal: initWithAcceleratorPort 0x%x DECLINED in %{public}s (pid %d): %{public}s", port, getprogname(), getpid(), why);
        if (n48_stderr_on()) fprintf(stderr, "Navi48Metal: declined in %s (pid %d): %s\n", getprogname(), getpid(), why);
        return nil;
    }
    os_log(OS_LOG_DEFAULT, "Navi48Metal: initWithAcceleratorPort 0x%x -> %{public}s", port, self ? "ok" : "nil");
    // Metal 56 BEGIN hook_init: never in WindowServer.
    if (self && !n48_is_ws()) n48ae_install_hooks();
    if (self && !n48_is_ws()) n48cl219_install_hook();   // never in WindowServer
    // Metal 56 END hook_init
    if (self) n48_census_log();   // build 18: once per process that got a device
    if (self && n48_is_ws() && !n48_acc_port) n48_acc_port = port;   // bundle 11: WindowServer reads the kernel's surface table through the parent (the nub) of this accelerator
    return self;
}

- (BOOL)supportLazyInitialization { return N48_LAZY ? YES : NO; }

// _MTLDevice -name composes vendorName/familyName/productName, skipping empty parts, joined by " "
// (SUSPECTED from -[_MTLDevice name] at 0x7ff80f49a2f6; fallback string "Unnamed_GPU") -> "AMD Radeon RX 9070 XT" / "... RX 9060 XT".
- (NSString *)vendorName  { n48gl109_early(__builtin_return_address(0)); return @"AMD"; }
- (NSString *)familyName  { return @"Radeon"; }
// (a tester's RX 9060 XT: Geekbench listed the device as "AMD Radeon RX 9070 XT") the product name is the card's own.
// First the kernel's answer: the "model" string of the Navi48MetalNub above this accelerator ("AMD Radeon RX 9060 XT" on a Navi 44; the PCI
// device's own "model" is not asked, a boot loader may have written anything there). A sandbox that hides the property leaves the graphics
// core version the probe read (12.0.0 = Navi 44). Neither = the name until 285. Kill file: /private/tmp/n48m-noname286.
static NSString *n48_product_name(void) {
    static NSString *name; static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *n = nil; int src = 0;
        const io_service_t acc = (io_service_t)atomic_load(&n48_name_port);
        if (access("/private/tmp/n48m-noname286", F_OK) != 0) {
            io_iterator_t it = 0;
            if (acc && IORegistryEntryGetParentIterator(acc, kIOServicePlane, &it) == KERN_SUCCESS && it) {
                io_registry_entry_t p;
                while ((p = IOIteratorNext(it))) {
                    if (!n && IOObjectConformsTo(p, "Navi48MetalNub")) {
                        CFTypeRef m = IORegistryEntryCreateCFProperty(p, CFSTR("model"), kCFAllocatorDefault, 0);
                        if (m && CFGetTypeID(m) == CFStringGetTypeID()) {
                            NSString *s = (__bridge NSString *)m;
                            if ([s hasPrefix:@"AMD Radeon "] && s.length > 11 && s.length <= 48) { n = [s substringFromIndex:11]; src = 1; }
                        }
                        if (m) CFRelease(m);
                    }
                    IOObjectRelease(p);
                }
                IOObjectRelease(it);
            }
            if (!n && atomic_load(&n48_card_gc) == 0x0c0000u) { n = @"RX 9060 XT"; src = 2; }
        }
        name = n ?: @"RX 9070 XT";
        os_log(OS_LOG_DEFAULT, "Navi48Metal: Metal 286 product name \"%{public}s\" (source %d: 1 kernel model, 2 graphics core %#x, 0 default)", name.UTF8String, src, atomic_load(&n48_card_gc));
    });
    return name;
}
- (NSString *)productName { return n48_product_name(); }
// (tests/card/suite compute_textures passes read_write on R32Float; the answer was the base class's 0 = none) storage images are read and
// written without a format qualifier (shaderStorageImageRead/WriteWithoutFormat), which is what tier 2 asks for. WindowServer keeps its answer.
- (NSUInteger)readWriteTextureSupport {
    if (n48_is_ws()) { Class sc = class_getSuperclass([Navi48Device class]);
        if ([sc instancesRespondToSelector:@selector(readWriteTextureSupport)]) { struct objc_super sup = { self, sc }; return ((NSUInteger (*)(struct objc_super *, SEL))objc_msgSendSuper)(&sup, @selector(readWriteTextureSupport)); }
        return 0; }
    return 2; }

// featureProfile: -[AppleParavirtDevice featureProfile] (pvm.x86 0xacc3) is `mov eax,0x2710; ret` = 10000 (CONFIRMED).
- (NSUInteger)featureProfile { return 10000; }
// llvmVersion: pvm.x86 0xb04f `mov eax,0x7d17` = 32023 (CONFIRMED).
- (int)llvmVersion { return 0x7d17; }

#if N48_9D
// The family answer for applications. YES only in a process where the Metal 3 implementation runs and whose Vulkan device was
// created with buffer device addresses and the resource-ID descriptor arrays (argument buffers tier 2 stand on both). Capabilities that are still
// missing answer for themselves (supportsDynamicLibraries NO, supportsPrimitiveMotionBlur NO, gpuResourceID 0 for acceleration structures).
static BOOL n48_m3_family_ready(void) {
    if (n48_m3_status() != N48M3_ENABLED) return NO;
    const BOOL open = n48_radv_open(NULL);
    return n48m3d_family(1, open, open && N48R.m3.addresses, open && N48R.m3.bindless) ? YES : NO;
}
static BOOL n48_mac1_killed(void) {   // (n48_mac1.h) read once per process
    static int v = -1;
    if (v < 0) v = (access(N48_NOMAC1_FILE, F_OK) == 0 || access(N48_NOMAC1_TMP_FILE, F_OK) == 0) ? 1 : 0;
    return v == 1;
}
- (BOOL)supportsFamily:(NSInteger)family {
    #include "n48_gl107_family.inc"
    if ((long)family == 2001 && n48mac1_answer((long)family, n48_is_ws() ? 1 : 0, n48_bc_available() ? 1 : 0, n48_mac1_killed() ? 1 : 0)) {
        N48_ONCE("Metal 192: supportsFamily(Mac1) -> YES for this application (Mac2 subset, BC available; macOS_GPUFamily1 feature sets follow)"); return YES; }
    if ((long)family == 5002) return n48m4d_family(n48_m4_status()==N48M4_ENABLED) ? YES : NO;
    if (family == N48G_FAMILY_METAL3 && n48_m3_family_ready()) { N48_ONCE("supportsFamily(Metal3) -> YES for this application (Metal 79: the Metal 3 implementation runs in this process)"); return YES; }
    // Bundle build 6 (C1 finding B): Metal3 is NOT claimed (it implies argument buffers / gpuAddress, which this bundle does not implement). Mac2 and Common1..3 are kept. Table: n48_gate.h, test-gate.c.
    if (family == N48G_FAMILY_METAL3 && !n48_is_ws()) N48_ONCE("supportsFamily(Metal3) -> NO for this application: argument buffers / gpuAddress are not implemented (build 6; WindowServer keeps YES)");
    return n48g_supports_family((long)family, n48_is_ws() ? 1 : 0) ? YES : NO;   // Apple1..9 (1001..1009), Mac1, MacCatalyst, Metal3, Metal4, unknown -> NO
}
// The lowest tier (MTLArgumentBuffersTier1 == 0); the base class's value is unknown, so it is pinned here (build 6, C1 finding B).
- (NSUInteger)argumentBuffersSupport {   // WindowServer: the base class's answer, exactly as before build 6; applications: Tier1
    if (n48_is_ws()) {   // the base class's answer, as before build 6 (it is not in our private header, so ask the runtime)
        Class sc = [MTLIOAccelDevice class];
        if ([sc instancesRespondToSelector:@selector(argumentBuffersSupport)]) {
            struct objc_super sup = { self, sc };
            return ((NSUInteger (*)(struct objc_super *, SEL))objc_msgSendSuper)(&sup, @selector(argumentBuffersSupport));
        }
    }
    if (n48_m3_family_ready()) { N48_ONCE("argumentBuffersSupport -> Tier2 (1) for this application (Metal 79)"); return (NSUInteger)n48m3d_argbuf_tier(1); }
    N48_ONCE("argumentBuffersSupport -> Tier1 (0) for this application: argument buffers beyond the basics are not implemented"); return (NSUInteger)N48G_ARGBUF_TIER1; }
- (NSUInteger)maxBufferLength                { return (NSUInteger)N48_MAX_BUFFER_LENGTH; }
- (uint64_t)recommendedMaxWorkingSetSize     { return n48l_reported_set(atomic_load(&n48_budget_cap), atomic_load(&n48_card_bytes)); }   // The card's size when the budget is the whole pools
// The inherited -[MTLIOAccelDevice dedicatedMemorySize] answers 1 GiB for this device (measured: 1073741824), and
// macOS's OpenGL-on-Metal renderer reports that number as the renderer's video memory (CGLDescribeRenderer kCGLRPVideoMemoryMegabytes = 1024).
// Feral's "Rise of the Tomb Raider" refuses a card with less than 1500 MB ("graphics card not supported"). An application is told the card's
// size (the registry's VRAM,totalMB, read by the application probe); WindowServer and a process without that number keep the inherited answer.
- (uint64_t)dedicatedMemorySize { const uint64_t c = n48_is_ws() ? 0ull : atomic_load(&n48_card_bytes); return c ? c : [super dedicatedMemorySize]; }
- (BOOL)hasUnifiedMemory { return NO; }
- (BOOL)isHeadless       { return n48_headless(); }   // 11b: YES unless /private/tmp/n48m-headless-no exists (read once per process)
- (BOOL)isLowPower       { return NO; }
- (BOOL)isRemovable      { return NO; }
// Where the card is. MTLIOAccelDevice works this out from registry properties (built-in, IOPCITunnelled, AAPL,slot-name). A sandbox
// that filters those reads (Firefox's decoder process: its profile lists the readable properties and AAPL,slot-name is not one) gets
// "unspecified", and VideoToolbox's decoder selection then finds no hardware decoder for VP9 / HEVC (VTDecompressionSessionCreate = -12906)
// although the decoder is there. This card is a PCIe slot card: when the base class cannot tell, that is the answer.
- (MTLDeviceLocation)location {
    struct objc_super sup = { self, [MTLIOAccelDevice class] };
    const MTLDeviceLocation l = ((MTLDeviceLocation (*)(struct objc_super *, SEL))objc_msgSendSuper)(&sup, _cmd);
    return l == MTLDeviceLocationUnspecified ? MTLDeviceLocationSlot : l;
}
#endif

@end
