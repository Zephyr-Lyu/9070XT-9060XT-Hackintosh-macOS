#include "n48_m4icb100.h"
#include "n48_m4geometry100.h"
/* GPU timeline matrix conversion into native VkTransformMatrixKHR. This does
 * not bake vertices and preserves Vulkan's geometry-transform semantics. */
static const char n48_m100_matrix_key;
static id n48_m100_matrix_pipeline(id device,NSString **reason) {
    @synchronized(device) {
        id p=objc_getAssociatedObject(device,&n48_m100_matrix_key);if(p)return p;
        NSString *src=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void n48_matrix100(device const uint *src [[buffer(0)]],device uint *dst [[buffer(1)]],constant uint *row [[buffer(2)]],uint i [[thread_position_in_grid]]) {if(i<12)dst[i]=src["
        N48M100_STRING(N48M100_MATRIX_WORD(i,row[0])) "];}";
        NSError *error=nil;id<MTLLibrary> lib=[device newLibraryWithSource:src options:nil error:&error];id<MTLFunction> fn=[lib newFunctionWithName:@"n48_matrix100"];
        p=fn?[device newComputePipelineStateWithFunction:fn error:&error]:nil;
        if(!p){if(reason)*reason=error.localizedDescription ?: @"M100 matrix conversion pipeline failed";return nil;}
        objc_setAssociatedObject(device,&n48_m100_matrix_key,p,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return p;
    }
}
static id n48_m100_geometry_plan(id device,id value,BOOL encode,id cb,NSString **reason) {
    if(@available(macOS 26.0,*)) {
        N48M100Geometry *d=value;
        // Size/shape metadata includes transform presence. NO never snapshots a
        // caller's GPU-written matrix; placeholders only describe its layout.
        N48RTPlan *p=n48_rt_plan(device,d->geometryDescriptor,NO,nil,reason);if(!p || !encode)return p;
        id pipeline=n48_m100_matrix_pipeline(device,reason);if(!pipeline)return nil;
        VkAccelerationStructureGeometryKHR *g=p->geometryData.mutableBytes;
        for(NSUInteger i=0;i<d->matrices.count;i++) {
            id item=d->matrices[i];if(item==[NSNull null])continue;
            N48Buffer *source=item[0];NSUInteger offset=[item[1] unsignedIntegerValue];uint32_t row=[item[2] unsignedIntValue];
            N48Buffer *output=[[N48Buffer alloc]initWithDevice:device length:48 options:0 error:NULL];
            if(!output){if(reason)*reason=@"M100 geometry matrix allocation failed";return nil;}
            n48_rt_barrier(cb);id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
            [e setComputePipelineState:pipeline];[e setBuffer:(id)source offset:offset atIndex:0];[e setBuffer:(id)output offset:0 atIndex:1];[e setBytes:&row length:4 atIndex:2];
            [e dispatchThreads:MTLSizeMake(12,1,1) threadsPerThreadgroup:MTLSizeMake(1,1,1)];[e endEncoding];n48_rt_barrier(cb);
            if([cb n48Error]){if(reason)*reason=@"M100 geometry conversion encoding failed";return nil;}
            g[i].geometry.triangles.transformData.deviceAddress=[output n48M3Address];
            [p->refs addObject:source];[p->refs addObject:output];
        }
        [cb n48Retain:d];return p;
    }
    return nil;
}
