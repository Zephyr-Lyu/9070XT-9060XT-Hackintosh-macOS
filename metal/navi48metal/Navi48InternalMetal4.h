//
//  Navi48InternalMetal4.h — buffer limits, Metal 4 objects, device categories, argument encoders, OpenCL reflection.
//  One of the topic headers of Navi48Internal.h: included from there, in the order listed there, never on its own.
//
#pragma once

// MTLGPUFamily values: n48_gate.h (N48G_FAMILY_*, n48g_supports_family).

// (C4b) the kernel's real limits (n48_limits.h). Until Metal 42: 4 GiB buffers and a 12 GiB working set, vulkaninfo's heap sizes,
// which the kernel never granted to an application.
#define N48_MAX_BUFFER_LENGTH        n48_max_buffer_len()   /* Metal 264 */
@class N48M4Registry;
@interface N48M4Lease : NSObject {
@public
    N48M4Registry *registry;
    uint64_t value, identity;
    BOOL address;
    // Metal 52 BEGIN lease_sampler: step E. The lease is one of the Metal 3 sampler table.
    BOOL m3smp;
    // Metal 52 END lease_sampler
}
@end
@interface N48M4Registry : NSObject {
    n48m4addr _addresses;
    n48m4id _ids;
    // Metal 52 BEGIN reg_ivar: step E. With the Metal 3 switch samplers are numbered apart from textures: the shader keeps only 11 bits of a
    // sampler's ID and 17 of a texture's.
    n48m4id _m3smp;
    // Metal 52 END reg_ivar
    NSMapTable<NSNumber *, id> *_objects;
}
+ (instancetype)shared;
- (uint64_t)registerObject:(id)object kind:(uint32_t)kind length:(uint64_t)length;
- (void)retire:(N48M4Lease *)lease;
- (N48Buffer *)bufferAtAddress:(uint64_t)address length:(uint64_t)length device:(id)device offset:(uint64_t *)offset;
- (id)objectForID:(uint64_t)value kind:(uint32_t)kind device:(id)device;
- (uint64_t)n48ReserveViews:(NSUInteger)count identities:(void *)identities;
- (BOOL)n48SetView:(N48Texture *)view handle:(uint64_t)handle identity:(uint64_t)identity;
- (void)n48RetireViews:(uint64_t)base count:(NSUInteger)count identities:(void *)identities;
@end
// SDK MTLTexture.h / MTLSampler.h declare this getter. Metal 50 had
// no local gpuResourceID getter/log; the explicit disabled answer here is zero.
@interface N48Texture (Metal51ID)
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0));
@end
@interface N48SamplerState (Metal51ID)
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0));
@end

// Private owner checks protect table bridges from mismatched encoder/CB
// pairs. These inspect only this file's own ivars, never framework-private layout.
@interface N48ComputeEncoder (Metal51Owner)
- (N48CommandBuffer *)n48M4CommandBuffer;
@end
@interface N48RenderEncoder (Metal51Owner)
- (N48CommandBuffer *)n48M4CommandBuffer;
@end
// ---- defined in Navi48Metal4.m
@interface N48M77ICBDraw : NSObject<NSCopying> {
@public uint64_t type; NSUInteger cp,start,count,patchOffset,indexOffset,instances,base,factorOffset,factorStride;
    id patches,indices,factors; MTLSize grid,objectLocal,meshLocal;
}
@end
N48_SHARED id n48m77_save_extra(id);
N48_SHARED void n48m77_restore_extra(id,id);
N48_SHARED void n48m77_replay(id,N48M77ICBDraw *);
N48_SHARED BOOL n48ar_check(id dev,id descriptor,NSUInteger options,NSError **error);
N48_SHARED uint64_t n48_m99_as_id(id);
N48_SHARED id n48_m99_as_lookup(uint64_t,id);
N48_SHARED void n48_m99_as_publish(id,id);
N48_SHARED id n48_m99_instance_descriptor(id,id,NSString **);
N48_SHARED id n48_m99_instance_plan(id,id,BOOL,id,NSString **);
API_AVAILABLE(macos(26.0))
@interface N48M99Instances : MTLInstanceAccelerationStructureDescriptor {
@public id input; N48Buffer *records,*countBuffer; uint64_t recordOffset,countOffset;
    NSUInteger maximum,stride; BOOL indirect,row;
}
@end
N48_SHARED id n48_m100_geometry_plan(id,id,BOOL,id,NSString **);
API_AVAILABLE(macos(26.0))
@interface N48M100Geometry : N48M99Instances {
@public MTLPrimitiveAccelerationStructureDescriptor *geometryDescriptor; NSArray *matrices;
}
@end
N48_SHARED void n48_m102_as_build(id,id,id,id,NSUInteger,id);
N48_SHARED void n48_m102_as_observe(id);
N48_SHARED extern const char n48_m102_plan_key;
API_AVAILABLE(macos(26.0))
@interface N48M102RepairInstances : N48M99Instances {
@public id plan,previous,replacement;
}
@end
N48_SHARED id n48_m102_as_repair_plan(id,id,BOOL,id,NSString **);
N48_SHARED void n48_m102_as_refit(id,id,id,id,id,NSUInteger,NSUInteger,id);
N48_SHARED void n48_m104_as_copy(id,id,BOOL,id,id);
N48_SHARED int n48m99_instance_range(uint64_t offset,uint64_t length,uint64_t count,uint64_t stride);
/* M95: opaque API table IDs. These identify direct M4 table bindings, not BDA
 * pointers that a shader may load from arbitrary argument-buffer memory. */
API_AVAILABLE(macos(26.0))
@interface N48M95FunctionTable : NSObject {
@public id table; BOOL intersection,acceleration; uint64_t token;
}
+ (instancetype)wrap:(id)table intersection:(BOOL)intersection;
+ (instancetype)lookup:(uint64_t)token device:(id)device;
- (MTLResourceID)gpuResourceID;
@end
API_AVAILABLE(macos(26.0))
@interface N48M4ArgumentTable : NSObject <MTL4ArgumentTable> {
    id<MTLDevice> _dev;
    id _tensors[N48M4TABLE_BUFFERS];   // Tensors bound by resource ID (machine-learning encoder)
    NSString *_lbl;
    n48m4table _bindings;
    N48Buffer *_buffers[N48M4TABLE_BUFFERS];
    N48M95FunctionTable *_resources[N48M4TABLE_BUFFERS];
    BOOL _attributeStrides; uint32_t _strideMask; NSUInteger _strides[N48M4TABLE_BUFFERS];
    N48Texture *_textures[N48M4TABLE_TEXTURES];
    N48SamplerState *_samplers[N48M4TABLE_SAMPLERS];
    NSError *_bindingError;
}
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTL4ArgumentTableDescriptor *)desc;
// Deferred encoding freezes bindings at each consuming draw/dispatch.
- (N48M4ArgumentTable *)n48Snapshot;
- (id)n48Tensor:(NSUInteger)index;
- (NSError *)n48Error;
- (BOOL)n48ApplyCompute:(N48ComputeEncoder *)encoder commandBuffer:(N48CommandBuffer *)cb;
- (BOOL)n48ApplyRender:(N48RenderEncoder *)encoder fragment:(BOOL)fragment commandBuffer:(N48CommandBuffer *)cb;
- (BOOL)n48ApplyMesh:(id<MTLRenderCommandEncoder>)encoder object:(BOOL)object commandBuffer:(N48CommandBuffer *)cb;
- (BOOL)n48Stride:(NSUInteger)index value:(NSUInteger *)value;
@end

// The SDK's pending membership and committed ownership are separate.
// RADV allocations already stay resident for their whole lifetime. Residency requests
// therefore change bookkeeping only; endResidency never purges or frees memory.
API_AVAILABLE(macos(26.0))
@interface N48M4ResidencySet : NSObject <MTLResidencySet> {
    id<MTLDevice> _dev;
    NSString *_lbl;
    n48m4res _membership;
    NSMutableArray *_pendingObjects;
    NSArray *_committedObjects;
}
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTLResidencySetDescriptor *)desc;
- (NSArray *)n48CommittedSnapshot;
@end
// ---- defined in Navi48Metal4.m
N48_SHARED id n48_m103_specialize(id,MTLRenderPipelineDescriptor *,id,NSError **);
N48_SHARED NSString *n48_mesh_air(id,NSError **);
N48_SHARED id n48_mesh_function(id,NSString *,NSData *,NSDictionary *,MTLFunctionType);
N48_SHARED extern const char n48_m101_descriptor_key, n48_m101_limits_key, n48_m101_shader_key;
N48_SHARED N48Buffer *n48_m100_select(N48CommandBuffer *cb,N48Buffer *range,NSUInteger index,NSUInteger count,const uint32_t *words,NSUInteger wordCount);
@interface N48ComputeEncoder (N48Shared)   // methods of the class that other parts call
- (void)setComputePipelineState:(id)p;
- (void)setBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i;
- (void)setTexture:(id)t atIndex:(NSUInteger)i;
- (void)setSamplerState:(id)s atIndex:(NSUInteger)i;
- (void)setThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i;
- (void)n48Dispatch:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact;
- (void)dispatchThreadgroups:(MTLSize)g threadsPerThreadgroup:(MTLSize)t;
- (void)dispatchThreads:(MTLSize)g threadsPerThreadgroup:(MTLSize)t;
- (void)n48M100Dispatch:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count;
@end
N48_SHARED N48Buffer *n48_m81_buffer_range(MTL4BufferRange range,id device,uint64_t *offset,uint64_t *length);

// Signatures from this SDK's MTLDevice.h, including non-object queries.
@interface Navi48Device (Metal51)
- (nullable id<MTLResidencySet>) newResidencySetWithDescriptor:(MTLResidencySetDescriptor *)desc error:(NSError *__nullable*)error API_AVAILABLE(macos(15.0), ios(18.0));
- (MTLSizeAndAlign)tensorSizeAndAlignWithDescriptor:(MTLTensorDescriptor *)descriptor API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id <MTLTensor>)newTensorWithDescriptor:(MTLTensorDescriptor *)descriptor error:(__autoreleasing NSError * _Nullable * _Nullable)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)function API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandAllocator>)newCommandAllocator API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandAllocator>)newCommandAllocatorWithDescriptor:(MTL4CommandAllocatorDescriptor *)descriptor error:(NSError**)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandQueue>)newMTL4CommandQueue API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandQueue>)newMTL4CommandQueueWithDescriptor:(MTL4CommandQueueDescriptor *)descriptor error:(__autoreleasing NSError * _Nullable * _Nullable)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandBuffer>)newCommandBuffer API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4ArgumentTable>)newArgumentTableWithDescriptor:(MTL4ArgumentTableDescriptor *)descriptor error:(NSError * _Nullable *)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLTextureViewPool>)newTextureViewPoolWithDescriptor:(MTLResourceViewPoolDescriptor *)descriptor error:(NSError * _Nullable *)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4Compiler>)newCompilerWithDescriptor:(MTL4CompilerDescriptor *)descriptor error:(NSError **)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4Archive>)newArchiveWithURL:(NSURL *)url error:(NSError **)error API_AVAILABLE(macos(26.0), ios(26.0));
- (id<MTL4PipelineDataSetSerializer>)newPipelineDataSetSerializerWithDescriptor: (MTL4PipelineDataSetSerializerDescriptor *)descriptor API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options placementSparsePageSize:(MTLSparsePageSize)placementSparsePageSize API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CounterHeap>)newCounterHeapWithDescriptor:(MTL4CounterHeapDescriptor *)descriptor error:(NSError *__nullable*)error API_AVAILABLE(macos(26.0), ios(26.0));
- (NSUInteger)sizeOfCounterHeapEntry:(MTL4CounterHeapType)type API_AVAILABLE(macos(26.0), ios(26.0));
- (uint64_t)queryTimestampFrequency API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)function API_AVAILABLE(macos(26.0), ios(26.0));
@end
// Metal 51 END objects

// Metal 56 BEGIN argenc: AIR-backed encoder and narrowly gated framework hook.
#include "n48_argenc.h"
@interface N48ArgumentEncoder : NSObject <MTLArgumentEncoder> {
    id _dev;
    NSData *_airText;
    n48ae_workspace *_workspace;
    n48ae_layout _layout;
    id<MTLBuffer> _target;
    NSUInteger _base;
}
@property (nullable, copy, atomic) NSString *label;
- (instancetype)initWithDevice:(id)device text:(NSData *)text function:(NSString *)name buffer:(NSUInteger)index node:(uint32_t)node;
- (instancetype)initWithDevice:(id)device layout:(const n48ae_layout *)layout;   // Metal 295: from an MTLArgumentDescriptor list
@end
// The SDK exports _MTLFunction. Functions/libraries are inherited framework
// objects, not local wrappers. Preserve the new-family (+1) ABI on both paths.
typedef id (*n48ae_original_one)(id, SEL, NSUInteger) NS_RETURNS_RETAINED;
typedef id (*n48ae_original_reflection)(id, SEL, NSUInteger, MTLArgument *__autoreleasing *) NS_RETURNS_RETAINED;
// -[_MTLFunction reflectionWithOptions:pipelineLibrary:] asks the device's compiler service, which this device does not have,
// so it answered nil and Apple's OpenCL (GLDComputeProgramRec::buildComputeProgram) saw kernels without arguments
// (CL_KERNEL_NUM_ARGS 0, clSetKernelArg -49, Geekbench OpenCL stopped). For a function of this device the arguments come from the AIR
// metadata (Metal 177 + 218 + 219: by-value = type 22, __local = threadgroup memory, isConstantBuffer).
@interface N48CLFnRefl219 : NSObject { @public NSArray *_a; }
@end
typedef id (*n48cl219_refl_fn)(id, SEL, NSUInteger, id);
