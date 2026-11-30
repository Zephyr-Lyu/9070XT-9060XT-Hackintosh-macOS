// twin220.dylib - PROTOTYPE of Metal 220: Apple's OpenCL (GLD) backs every cl_mem with its own page-aligned host memory wrapped by
// -newBufferWithBytesNoCopy:length:options:0x100010 (Managed). The bundle imported that memory as host memory, so every kernel read
// it over PCIe (a 512 MiB copy kernel ran at 43 GB/s). Managed means the GPU may keep its own copy: GLD moves data with blits and
// keeps the contract (didModifyRange / synchronizeResource), as it must on every Mac with a discrete GPU. So the cl_mem becomes a twin:
// a video-memory buffer whose CPU copy is GLD's no-copy memory. Injected with DYLD_INSERT_LIBRARIES on top of the installed bundle.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>

typedef id (*nocopy_fn)(id, SEL, void *, NSUInteger, NSUInteger, id) NS_RETURNS_RETAINED;
static nocopy_fn orig_nocopy;
static int verbose(void) { static int v = -1; if (v < 0) v = getenv("TWIN_VERBOSE") != NULL; return v; }

static id hook_nocopy(id dev, SEL cmd, void *p, NSUInteger len, NSUInteger opts, id d) NS_RETURNS_RETAINED;
static id hook_nocopy(id dev, SEL cmd, void *p, NSUInteger len, NSUInteger opts, id d) {
    const BOOL managed = ((opts >> 4) & 0xF) == 1;
    // transient wrap of a caller's memory (GLD: clEnqueueRead/WriteBuffer, Shared + bit 20): importing it pins the pages every time
    // (~2.7 ms for 1 MiB); refused, GLD copies through its own staging buffer (0.17 ms)
    if (getenv("TWIN_NOWRAP") && !managed && (opts & (1ull << 20)) && len < (64u << 20)) { if (verbose()) fprintf(stderr, "TWIN refuse wrap %lu bytes opts 0x%lx\n", (unsigned long)len, (unsigned long)opts); return nil; }
    if (!managed || len < (1u << 20) || getenv("TWIN_OFF")) return orig_nocopy(dev, cmd, p, len, opts, d);
    id cpu = orig_nocopy(dev, cmd, p, len, opts & ~(NSUInteger)0xF0, d);   // GLD's memory, imported (Shared)
    if (!cpu) return orig_nocopy(dev, cmd, p, len, opts, d);
    Class B = NSClassFromString(@"N48Buffer");
    id gpu = ((id (*)(id, SEL, id, NSUInteger, NSUInteger, NSError **))objc_msgSend)([B alloc], @selector(initWithDevice:length:options:error:), dev, len,
             (opts & ~(NSUInteger)0xF0) | 0x20 | (1ULL << 40), NULL);   // Private + "no zero fill needed"
    if (!gpu) return cpu;
    object_setIvarWithStrongDefault(gpu, class_getInstanceVariable(B, "_tw"), cpu);
    *(void **)((char *)(__bridge void *)gpu + ivar_getOffset(class_getInstanceVariable(B, "_ptr"))) = [cpu contents];
    *(NSUInteger *)((char *)(__bridge void *)gpu + ivar_getOffset(class_getInstanceVariable(B, "_opts"))) = opts;
    ((void (*)(id, SEL, NSRange))objc_msgSend)(gpu, sel_registerName("n48DidModify:"), NSMakeRange(0, len));   // what GLD's memory holds now
    if (verbose()) fprintf(stderr, "TWIN %lu bytes at %p opts 0x%lx -> video memory twin %p\n", (unsigned long)len, p, (unsigned long)opts, (__bridge void *)gpu);
    return gpu;
}
#include <dlfcn.h>
typedef id (*newbuf_fn)(id, SEL, NSUInteger, NSUInteger) NS_RETURNS_RETAINED;
static newbuf_fn orig_newbuf;
static BOOL from_gld(void *ra) { Dl_info i; return dladdr(ra, &i) && i.dli_fname && strstr(i.dli_fname, "AppleMetalOpenGLRenderer"); }
static id hook_newbuf(id dev, SEL cmd, NSUInteger len, NSUInteger opts) NS_RETURNS_RETAINED;
static id hook_newbuf(id dev, SEL cmd, NSUInteger len, NSUInteger opts) {
    if (getenv("TWIN_NOZERO") && from_gld(__builtin_return_address(0))) opts |= (1ULL << 40);   // OpenGL / OpenCL promise no initial contents
    return orig_newbuf(dev, cmd, len, opts);
}
__attribute__((constructor)) static void twin_init(void) {
    id dev = MTLCreateSystemDefaultDevice(); Class D = [dev class];
    Method m = class_getInstanceMethod(D, @selector(newBufferWithBytesNoCopy:length:options:deallocator:));
    orig_nocopy = (nocopy_fn)method_getImplementation(m); method_setImplementation(m, (IMP)hook_nocopy);
    Method m2 = class_getInstanceMethod(D, @selector(newBufferWithLength:options:));
    orig_newbuf = (newbuf_fn)method_getImplementation(m2); method_setImplementation(m2, (IMP)hook_newbuf);
    fprintf(stderr, "TWIN220 on\n");
}
