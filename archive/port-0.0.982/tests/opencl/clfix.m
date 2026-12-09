// clfix.dylib - PROTOTYPE of Metal 219 (OpenCL on Metal), injected with DYLD_INSERT_LIBRARIES into a test process on top of the
// installed bundle. Apple's OpenCL (AppleMetalOpenGLRenderer, GLD) needs two things the bundle did not give it:
//  1. -[_MTLFunction reflectionWithOptions:pipelineLibrary:] must list the kernel's arguments (GLDComputeProgramRec::buildComputeProgram
//     classifies each by type/access/isConstantBuffer/bufferDataSize; type 22 = by-value). Without it CL_KERNEL_NUM_ARGS = 0.
//  2. Without a linker-script plist (pluginReturnData nil) GLDQueueRec::executeKernel binds: buffer 0 = 16-byte info (global offset,
//     work_dim), 1 = printf, 2 = image types, then every global/constant pointer and by-value argument at 3, 4, ... in argument order;
//     __local, images and samplers at 0, 1, ... of their own kinds. Our translated kernels use the AIR location indices, which are the same
//     ordinals without the +3, so a pipeline made with openCLModeEnabled shifts the encoder's buffer indices down by 3.
//     The pipeline reflection must have >= 3 arguments; [1] and [2] (printf, image types) are reported inactive.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include "n48_spvcheck.h"
#include "n48_xlate.h"
#include "n48_airrefl.h"

static int verbose(void) { static int v = -1; if (v < 0) v = getenv("CLFIX_VERBOSE") != NULL; return v; }
#define LOG(...) do { if (verbose()) { fprintf(stderr, "CLFIX " __VA_ARGS__); fputc('\n', stderr); } } while (0)

// ---- argument objects for GLD -----------------------------------------------------------------------------------------------------
@interface CLPtr : NSObject { @public BOOL _const; NSUInteger _size, _align; }
@end
@implementation CLPtr
- (BOOL)isConstantBuffer { return _const; }
- (NSUInteger)dataSize { return _size; }
- (NSUInteger)alignment { return _align; }
- (MTLDataType)dataType { return MTLDataTypePointer; }
@end
@interface CLArg : NSObject { @public NSString *_name; NSUInteger _type, _access, _index, _size, _align; BOOL _active; CLPtr *_ptr; }
@end
@implementation CLArg
- (NSString *)name { return _name; }
- (NSUInteger)type { return _type; }
- (NSUInteger)access { return _access; }
- (NSUInteger)index { return _index; }
- (BOOL)isActive { return _active; }
- (BOOL)isUsed { return _active; }
- (NSUInteger)bufferDataSize { return _size; }
- (NSUInteger)bufferAlignment { return _align; }
- (MTLDataType)bufferDataType { return MTLDataTypeNone; }
- (NSUInteger)threadgroupMemoryDataSize { return _size; }
- (NSUInteger)threadgroupMemoryAlignment { return _align; }
- (NSUInteger)arrayLength { return 1; }
- (id)dataTypeDescription { return _ptr; }
- (NSString *)description { return [NSString stringWithFormat:@"<CLArg %@ type %lu index %lu size %lu active %d>", _name, (unsigned long)_type, (unsigned long)_index, (unsigned long)_size, _active]; }
@end
@interface CLFnRefl : NSObject { @public NSArray *_args; }
@end
@implementation CLFnRefl
- (NSArray *)arguments { return _args; }
- (NSArray *)bindings { return _args; }
- (NSArray *)builtInArguments { return @[]; }
@end
@interface CLPsoRefl : NSObject { @public NSArray *_args; id _inner; }
@end
@implementation CLPsoRefl
- (NSArray *)arguments { return _args; }
- (NSArray *)bindings { return [_inner respondsToSelector:@selector(bindings)] ? [_inner bindings] : @[]; }
- (NSArray *)builtInArguments { return @[]; }
- (NSData *)pluginReturnData { return nil; }
@end

// ---- AIR text of a function ----------------------------------------------------------------------------------------------------------
static n48x_real g_real; static n48x_deps g_deps; static int g_ready = -1;
static NSArray *cl_args_of(id fn) {
    if (g_ready < 0) {
        char err[512] = "";
        g_ready = n48x_real_open(&g_real, &g_deps, N48X_GPUC_BASE, NULL, "/Library/GPUBundles/Navi48Metal.bundle/Contents/Resources/libn48xlate.dylib", err, sizeof err) == 0;
        if (!g_ready) fprintf(stderr, "CLFIX reader unavailable: %s\n", err);
    }
    if (!g_ready) return nil;
    NSData *bc = [fn respondsToSelector:@selector(bitcodeData)] ? ((NSData *(*)(id, SEL))objc_msgSend)(fn, @selector(bitcodeData)) : nil;
    if (!bc.length) { LOG("%s: no bitcode", [[fn name] UTF8String]); return nil; }
    char *text = NULL; size_t tl = 0; char err[512] = "";
    if (g_deps.air_to_text(g_deps.ctx, bc.bytes, bc.length, &text, &tl, err, sizeof err) || !text) { LOG("reader: %s", err); return nil; }
    n48air_fn *f = calloc(1, sizeof *f);
    int rc = n48air_parse(text, tl, [[fn name] UTF8String], f);
    if (rc == -2) rc = n48air_parse(text, tl, NULL, f);
    NSMutableArray *out = nil;
    if (rc == 0) {
        out = [NSMutableArray array];
        for (int i = 0; i < f->narg; i++) {
            const n48air_arg *a = &f->arg[i]; CLArg *c = [CLArg new];
            c->_name = @(a->name); c->_index = a->index; c->_active = YES; c->_size = a->size; c->_align = a->align ? a->align : 4;
            c->_access = a->access;   // 0 read, 1 read_write, 2 write (= MTLArgumentAccess)
            if (a->kind == N48AIR_TGMEM) c->_type = MTLArgumentTypeThreadgroupMemory;
            else if (a->kind == N48AIR_TEXTURE) c->_type = MTLArgumentTypeTexture;
            else if (a->kind == N48AIR_SAMPLER) c->_type = MTLArgumentTypeSampler;
            else if (a->byval) c->_type = 22;   // OpenCL by-value argument (GLD: flag 0x100000, size = bufferDataSize)
            else { c->_type = MTLArgumentTypeBuffer; CLPtr *p = [CLPtr new]; p->_const = a->addrspace == 2; p->_size = a->size; p->_align = c->_align; c->_ptr = p; }
            [out addObject:c];
        }
    } else LOG("%s: parse rc %d", [[fn name] UTF8String], rc);
    free(f); g_deps.free_text(g_deps.ctx, text);
    return out;
}

// ---- hook 1: function reflection ----------------------------------------------------------------------------------------------------
typedef id (*refl_fn)(id, SEL, NSUInteger, id);
static refl_fn orig_refl;
static id hook_refl(id fn, SEL cmd, NSUInteger opt, id lib) {
    id r = orig_refl(fn, cmd, opt, lib);
    if (![NSStringFromClass([[fn device] class]) isEqualToString:@"Navi48Device"]) return r;
    if (r && [r respondsToSelector:@selector(arguments)] && [[r arguments] count]) return r;
    NSArray *a = cl_args_of(fn);
    LOG("reflectionWithOptions:%lu %s -> %lu arguments from AIR (framework gave %p)", (unsigned long)opt, [[fn name] UTF8String], (unsigned long)a.count, r);
    if (!a) return r;
    CLFnRefl *o = [CLFnRefl new]; o->_args = a; return o;
}

// ---- hook 2: OpenCL-mode compute pipelines ------------------------------------------------------------------------------------------
static char kCL;
typedef id (*pso_fn)(id, SEL, id, NSUInteger, id __autoreleasing *, NSError **);
static pso_fn orig_pso;
static id hook_pso(id dev, SEL cmd, MTLComputePipelineDescriptor *d, NSUInteger opt, id __autoreleasing *refl, NSError **err) {
    BOOL cl = [d respondsToSelector:@selector(openCLModeEnabled)] && ((BOOL (*)(id, SEL))objc_msgSend)(d, @selector(openCLModeEnabled));
    id p = orig_pso(dev, cmd, d, opt, refl, err);
    if (!cl || !p) return p;
    objc_setAssociatedObject(p, &kCL, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (refl) {
        NSMutableArray *a = [NSMutableArray array];
        for (int k = 0; k < 3; k++) { CLArg *x = [CLArg new]; x->_name = k == 0 ? @"__cl_info" : k == 1 ? @"__cl_printf" : @"__cl_image_types"; x->_index = (NSUInteger)k; x->_active = NO; [a addObject:x]; }
        id inner = *refl; if ([inner respondsToSelector:@selector(arguments)]) [a addObjectsFromArray:[inner arguments] ?: @[]];
        CLPsoRefl *w = [CLPsoRefl new]; w->_args = a; w->_inner = inner; *refl = w;
    }
    LOG("OpenCL-mode pipeline %s: buffer indices shifted by 3", [[d.computeFunction name] UTF8String]);
    return p;
}

// ---- hook 3: the compute encoder shifts buffer indices while an OpenCL-mode pipeline is bound ---------------------------------------
static char kShift;
typedef void (*setpso_fn)(id, SEL, id);
typedef void (*setbuf_fn)(id, SEL, id, NSUInteger, NSUInteger);
typedef void (*setoff_fn)(id, SEL, NSUInteger, NSUInteger);
static setpso_fn orig_setpso; static setbuf_fn orig_setbuf; static setoff_fn orig_setoff;
static int shift_of(id enc) { return [objc_getAssociatedObject(enc, &kShift) boolValue] ? 3 : 0; }
static void hook_setpso(id enc, SEL cmd, id p) {
    objc_setAssociatedObject(enc, &kShift, objc_getAssociatedObject(p, &kCL) ? @YES : nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    orig_setpso(enc, cmd, p);
}
static void hook_setbuf(id enc, SEL cmd, id b, NSUInteger o, NSUInteger i) {
    int s = shift_of(enc);
    if (s && i == 0 && b && getenv("CLFIX_OFFSETS")) {
        const uint32_t *v = (const uint32_t *)((const char *)[b contents] + o);
        if (v[0] || v[1] || v[2]) { static int n; if (n++ < 40) fprintf(stderr, "CLFIX global offset %u %u %u work_dim %u\n", v[0], v[1], v[2], v[3]); }
    }
    if (s) { if (i < (NSUInteger)s) return; i -= (NSUInteger)s; }   // 0 info, 1 printf, 2 image types: not used by our kernels
    orig_setbuf(enc, cmd, b, o, i);
}
static void hook_setoff(id enc, SEL cmd, NSUInteger o, NSUInteger i) {
    int s = shift_of(enc);
    if (s) { if (i < (NSUInteger)s) return; i -= (NSUInteger)s; }
    orig_setoff(enc, cmd, o, i);
}

static IMP swap(Class c, SEL s, IMP n) {
    Method m = class_getInstanceMethod(c, s);
    if (!m) { fprintf(stderr, "CLFIX: %s lacks %s\n", class_getName(c), sel_getName(s)); return NULL; }
    if (class_addMethod(c, s, n, method_getTypeEncoding(m))) return method_getImplementation(m);
    return method_setImplementation(m, n);
}
__attribute__((constructor)) static void clfix_init(void) {
    id dev = MTLCreateSystemDefaultDevice();
    Class D = [dev class], F = NSClassFromString(@"_MTLFunction"), E = NSClassFromString(@"N48ComputeEncoder");
    orig_refl = (refl_fn)swap(F, sel_registerName("reflectionWithOptions:pipelineLibrary:"), (IMP)hook_refl);
    orig_pso = (pso_fn)swap(D, @selector(newComputePipelineStateWithDescriptor:options:reflection:error:), (IMP)hook_pso);
    orig_setpso = (setpso_fn)swap(E, @selector(setComputePipelineState:), (IMP)hook_setpso);
    orig_setbuf = (setbuf_fn)swap(E, @selector(setBuffer:offset:atIndex:), (IMP)hook_setbuf);
    orig_setoff = (setoff_fn)swap(E, @selector(setBufferOffset:atIndex:), (IMP)hook_setoff);
    fprintf(stderr, "CLFIX on (%s): refl %p pso %p enc %p\n", class_getName(D), orig_refl, orig_pso, orig_setbuf);
}
