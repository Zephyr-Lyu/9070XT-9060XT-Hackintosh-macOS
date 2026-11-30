#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/message.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\nstruct U { float4 a; float4x4 m; };\n"
 "fragment float4 fs(float4 p [[position]], constant U& Globals [[buffer(17)]], texture2d<float> Diffuse [[texture(0)]], sampler Smp [[sampler(0)]]) { return Diffuse.sample(Smp, p.xy) + Globals.a; }\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    id lib = [dev newLibraryWithSource:src options:nil error:nil]; id fn = [lib newFunctionWithName:@"fs"];
    id comp = [dev respondsToSelector:NSSelectorFromString(@"compiler")] ? ((id (*)(id, SEL))objc_msgSend)(dev, NSSelectorFromString(@"compiler")) : nil;
    printf("device compiler: %s\n", comp ? object_getClassName(comp) : "NIL");
    for (NSString *k in @[@"pluginData", @"vendorName", @"familyName", @"productName", @"targetDeviceArchitecture", @"compilerConnectionManager"]) {
        @try { id v = [dev respondsToSelector:NSSelectorFromString(k)] ? [(NSObject *)dev valueForKey:k] : @"(no selector)"; printf("  %s = %s\n", k.UTF8String, [[v description] substringToIndex:MIN((NSUInteger)120, [[v description] length])].UTF8String); } @catch (NSException *e) { printf("  %s: exception\n", k.UTF8String); }
    }
    id r = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(fn, NSSelectorFromString(@"reflectionWithOptions:"), (NSUInteger)3);
    printf("reflectionWithOptions: %s\n", r ? object_getClassName(r) : "NIL");
} return 0; }
