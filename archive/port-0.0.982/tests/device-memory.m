#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    for (Class c = object_getClass(dev); c && c != [NSObject class]; c = class_getSuperclass(c)) {
        unsigned n = 0; Method *m = class_copyMethodList(c, &n);
        for (unsigned i = 0; i < n; i++) { SEL s = method_getName(m[i]); const char *nm = sel_getName(s);
            if ((strcasestr(nm, "emory") || strcasestr(nm, "vram")) && !strchr(nm, ':')) {
                const char *te = method_getTypeEncoding(m[i]);
                if (te[0] == 'Q' || te[0] == 'q' || te[0] == 'I' || te[0] == 'i') { unsigned long long v = ((unsigned long long (*)(id, SEL))objc_msgSend)(dev, s); printf("%-22s %-44s = %llu (%llu MiB)\n", class_getName(c), nm, v, v >> 20); }
                else printf("%-22s %-44s [%s]\n", class_getName(c), nm, te);
            } }
        free(m);
    }
} return 0; }
