// hook.dylib: saves the bitcode of every compute function the process turns into a pipeline (OpenCL on Metal), to $HOOK_DIR/<name>.bc,
// and prints the reflection's argument list the pipeline hands back.
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <CommonCrypto/CommonDigest.h>
static IMP orig;
static id hooked(id self, SEL _cmd, MTLComputePipelineDescriptor *d, NSUInteger opt, MTLAutoreleasedComputePipelineReflection *refl, NSError **err) {
    id fn = d.computeFunction; SEL s = NSSelectorFromString(@"bitcodeData");
    if ([fn respondsToSelector:s]) {
        NSData *bc = ((NSData *(*)(id, SEL))objc_msgSend)(fn, s);
        const char *dir = getenv("HOOK_DIR") ?: "/tmp";
        NSString *p = [NSString stringWithFormat:@"%s/%@.bc", dir, [fn name]];
        if (getenv("HOOK_SHA")) { unsigned char h[32]; CC_SHA256(bc.bytes, (CC_LONG)bc.length, h); NSMutableString *x = [NSMutableString string]; for (int i = 0; i < 32; i++) [x appendFormat:@"%02x", h[i]]; p = [NSString stringWithFormat:@"%s/%@.bc", dir, x]; }
        [bc writeToFile:p atomically:NO];
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); fprintf(stderr, "HOOK %ld.%03ld saved %s (%lu bytes) opt=0x%lx\n", (long)ts.tv_sec, ts.tv_nsec/1000000, p.UTF8String, (unsigned long)bc.length, (unsigned long)opt);
    }
    id r = ((id (*)(id, SEL, id, NSUInteger, MTLAutoreleasedComputePipelineReflection *, NSError **))orig)(self, _cmd, d, opt, refl, err);
    if (refl && *refl) {
        NSArray *b = [*refl respondsToSelector:@selector(bindings)] ? [*refl bindings] : nil;
        for (id x in b) fprintf(stderr, "HOOK  binding %s index %lu type %ld\n", [[x name] UTF8String], (unsigned long)[(id<MTLBinding>)x index], (long)[(id<MTLBinding>)x type]);
        NSArray *a = [*refl arguments];
        fprintf(stderr, "HOOK  %lu arguments, %lu bindings\n", (unsigned long)a.count, (unsigned long)b.count);
    }
    return r;
}
__attribute__((constructor)) static void init(void) {
    id dev = MTLCreateSystemDefaultDevice(); Class c = [dev class];
    Method m = class_getInstanceMethod(c, @selector(newComputePipelineStateWithDescriptor:options:reflection:error:));
    if (m) { orig = method_getImplementation(m); method_setImplementation(m, (IMP)hooked); fprintf(stderr, "HOOK on %s\n", class_getName(c)); }
}
