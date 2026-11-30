// sync.dylib: makes every command queue commit synchronously (Metal's commitSynchronously), to test the commit-thread hop.
#import <Foundation/Foundation.h>
#import <objc/runtime.h>
static BOOL yes(id s, SEL c) { (void)s; (void)c; return YES; }
__attribute__((constructor)) static void init(void) {
    Class C = NSClassFromString(@"MTLCommandQueueDescriptorInternal");
    Method m = C ? class_getInstanceMethod(C, sel_registerName("commitSynchronously")) : NULL;
    if (m) { method_setImplementation(m, (IMP)yes); fprintf(stderr, "SYNC on\n"); } else fprintf(stderr, "SYNC: no method\n");
}
