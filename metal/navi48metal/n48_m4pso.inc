// Metal 51: public pipeline facades expose only inspected protocol selectors.
// They retain one validated real legacy PSO and never duplicate native GPU state.
#include "n48_m4pso.h"
API_AVAILABLE(macos(26.0))
@interface N48M4ComputePipelineState : NSObject <MTLComputePipelineState> {
    N48ComputePipelineState *_legacy; MTLComputePipelineDescriptor *_descriptor;
}
- (instancetype)initWithLegacy:(N48ComputePipelineState *)legacy descriptor:(MTLComputePipelineDescriptor *)descriptor;
- (N48ComputePipelineState *)n48M4LegacyComputePipeline;
@end
API_AVAILABLE(macos(26.0))
@interface N48M4RenderPipelineState : NSObject <MTLRenderPipelineState> {
    N48RenderPipelineState *_legacy; MTLRenderPipelineDescriptor *_descriptor;
}
- (instancetype)initWithLegacy:(N48RenderPipelineState *)legacy descriptor:(MTLRenderPipelineDescriptor *)descriptor;
- (N48RenderPipelineState *)n48M4LegacyRenderPipeline;
@end

@implementation N48M4ComputePipelineState
- (instancetype)initWithLegacy:(N48ComputePipelineState *)legacy descriptor:(MTLComputePipelineDescriptor *)descriptor {
    self=[super init];
    if(!self || n48_m4_status()!=N48M4_ENABLED || ![legacy isKindOfClass:[N48ComputePipelineState class]] || [legacy noop] || [legacy n48Real] || ![descriptor isKindOfClass:[MTLComputePipelineDescriptor class]]) return nil;
    if([(id<MTLComputePipelineState>)legacy device]!=descriptor.computeFunction.device) return nil;
    _legacy=legacy; _descriptor=[descriptor copy]; if(!_descriptor) return nil; return self;
}
- (N48ComputePipelineState *)n48M4LegacyComputePipeline { N48_M4_GUARD(nil); return _legacy; }
- (NSString *)label { N48_M4_GUARD(nil); return _descriptor.label; }
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return [(id<MTLComputePipelineState>)_legacy device]; }
- (MTLComputePipelineReflection *)reflection { N48_M4_GUARD(nil); return nil; } // Metal 51: requested reflection is refused by the compiler.
- (NSUInteger)maxTotalThreadsPerThreadgroup {
    N48_M4_GUARD(0); NSUInteger limit=n48m4pso_max_threads([(id<MTLComputePipelineState>)_legacy maxTotalThreadsPerThreadgroup],N48R.lim.maxComputeWorkGroupInvocations);
    NSArray *config=objc_getAssociatedObject(_legacy,&n48_m101_limits_key);NSUInteger declared=config?[config[3] unsignedIntegerValue]:0;return declared?MIN(limit,declared):limit;
}
- (NSUInteger)threadExecutionWidth { N48_M4_GUARD(0); return [(id<MTLComputePipelineState>)_legacy threadExecutionWidth]; }
- (NSUInteger)staticThreadgroupMemoryLength {
    N48_M4_GUARD(0); N48_M4_REFUSE(NULL,@"static threadgroup memory size is unavailable; zero is not a measured footprint",0);
}
- (NSUInteger)allocatedSize {
    N48_M4_GUARD(0); N48_ONCE("Metal 51: pipeline allocation size unavailable; reporting estimate 0, not zero GPU cost"); return 0;
}
- (BOOL)supportIndirectCommandBuffers { N48_M4_GUARD(NO); return _descriptor.supportIndirectCommandBuffers && [_legacy supportIndirectCommandBuffers]; }
- (MTLShaderValidation)shaderValidation { N48_M4_GUARD(MTLShaderValidationDisabled); return MTLShaderValidationDisabled; }
- (MTLSize)requiredThreadsPerThreadgroup {
    N48_M4_GUARD(((MTLSize){0,0,0}));
    NSArray *config=objc_getAssociatedObject(_legacy,&n48_m101_limits_key);
    if(config)return MTLSizeMake([config[0] unsignedIntegerValue],[config[1] unsignedIntegerValue],[config[2] unsignedIntegerValue]);
    uint64_t dimensions[3]={0};
    if(!n48m4pso_required_threads([_legacy mode],[_legacy nominalLocal],dimensions)) { N48_M4_REFUSE(NULL,@"invalid translated compute local-size metadata",((MTLSize){0,0,0})); }
    return MTLSizeMake(dimensions[0],dimensions[1],dimensions[2]);
}
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)imageblockDimensions {
    (void)imageblockDimensions; N48_M4_GUARD(0); N48_M4_REFUSE(NULL,@"imageblocks have no supported legacy implementation",0);
}
- (MTLResourceID)gpuResourceID { N48_M4_GUARD(((MTLResourceID){0})); N48_M4_REFUSE(NULL,@"pipeline resource IDs in argument buffers are unsupported",((MTLResourceID){0})); }
- (id<MTLFunctionHandle>)functionHandleWithName:(NSString *)name {
    N48_M4_GUARD(nil);
    NSMutableArray *functions=[NSMutableArray arrayWithArray:_descriptor.linkedFunctions.functions ?: @[]];
    for(NSArray *group in _descriptor.linkedFunctions.groups.allValues)[functions addObjectsFromArray:group];
    for(id<MTLFunction> function in functions)if([function.name isEqual:name])return [(id<MTLComputePipelineState>)_legacy functionHandleWithFunction:function];
    return nil;
}
- (id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)function {
    N48_M4_GUARD(nil);id fn=n48_m102_binary_function(function,self.device);return fn?[(id<MTLComputePipelineState>)_legacy functionHandleWithFunction:fn]:nil;
}
- (id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)function {
    N48_M4_GUARD(nil);return [(id<MTLComputePipelineState>)_legacy functionHandleWithFunction:function];
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithBinaryFunctions:(NSArray<id<MTL4BinaryFunction>> *)additionalBinaryFunctions error:(NSError **)error {
    N48_M4_GUARD(nil);MTLComputePipelineDescriptor *d=[_descriptor copy];d.linkedFunctions=[d.linkedFunctions copy] ?: [MTLLinkedFunctions new];
    if(!n48_m102_binary_link(d.linkedFunctions,additionalBinaryFunctions,self.device,error))return nil;
    N48ComputePipelineState *p=(id)[self.device newComputePipelineStateWithDescriptor:d options:0 reflection:nil error:error];p=[p n48Real] ?: p;
    if(!p || [p noop]){if(error && !*error)*error=n48_err(102,@"M102 additional binary pipeline compilation failed");return nil;}
    objc_setAssociatedObject(p,&n48_m101_descriptor_key,d,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(p,&n48_m101_limits_key,objc_getAssociatedObject(_legacy,&n48_m101_limits_key),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return [[N48M4ComputePipelineState alloc]initWithLegacy:p descriptor:d];
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithAdditionalBinaryFunctions:(NSArray<id<MTLFunction>> *)functions error:(NSError *__autoreleasing *)error {
    (void)functions; N48_M4_REFUSE(error,@"adding binary functions is unsupported",nil);
}
- (id<MTLVisibleFunctionTable>)newVisibleFunctionTableWithDescriptor:(MTLVisibleFunctionTableDescriptor *)descriptor {
    N48_M4_GUARD(nil);return (id)[N48M95FunctionTable wrap:[(id<MTLComputePipelineState>)_legacy newVisibleFunctionTableWithDescriptor:descriptor] intersection:NO];
}
- (id<MTLIntersectionFunctionTable>)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor *)descriptor {
    N48_M4_GUARD(nil);return (id)[N48M95FunctionTable wrap:[(id<MTLComputePipelineState>)_legacy newIntersectionFunctionTableWithDescriptor:descriptor] intersection:YES];
}
@end

@implementation N48M4RenderPipelineState
- (instancetype)initWithLegacy:(N48RenderPipelineState *)legacy descriptor:(MTLRenderPipelineDescriptor *)descriptor {
    self=[super init];
    if(!self || n48_m4_status()!=N48M4_ENABLED || ![legacy isKindOfClass:[N48RenderPipelineState class]] || [legacy n48M4Fallback] || [legacy n48Real] || ![descriptor isKindOfClass:[MTLRenderPipelineDescriptor class]]) return nil;
    if([(id<MTLRenderPipelineState>)legacy device]!=descriptor.vertexFunction.device || descriptor.vertexFunction.device!=descriptor.fragmentFunction.device || n48_m4_render_pipeline_error(descriptor)) return nil;
    _legacy=legacy; _descriptor=[descriptor copy]; if(!_descriptor) return nil; return self;
}
- (N48RenderPipelineState *)n48M4LegacyRenderPipeline { N48_M4_GUARD(nil); return _legacy; }
- (NSString *)label { N48_M4_GUARD(nil); return _descriptor.label; }
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return [(id<MTLRenderPipelineState>)_legacy device]; }
- (MTLRenderPipelineReflection *)reflection { N48_M4_GUARD(nil); return nil; }
- (NSUInteger)allocatedSize {
    N48_M4_GUARD(0); N48_ONCE("Metal 51: pipeline allocation size unavailable; reporting estimate 0, not zero GPU cost"); return 0;
}
// Metal 51: these pipelines have only vertex/fragment stages, with no tile,
// object or mesh stage allocations or dispatch requirements.
- (NSUInteger)maxTotalThreadsPerThreadgroup { N48_M4_GUARD(0); return 0; }
- (BOOL)threadgroupSizeMatchesTileSize { N48_M4_GUARD(NO); return NO; }
- (NSUInteger)imageblockSampleLength { N48_M4_GUARD(0); return 0; }
- (BOOL)supportIndirectCommandBuffers { N48_M4_GUARD(NO); return _descriptor.supportIndirectCommandBuffers && [_legacy supportIndirectCommandBuffers]; }
- (NSUInteger)maxTotalThreadsPerObjectThreadgroup { N48_M4_GUARD(0); return 0; }
- (NSUInteger)maxTotalThreadsPerMeshThreadgroup { N48_M4_GUARD(0); return 0; }
- (NSUInteger)objectThreadExecutionWidth { N48_M4_GUARD(0); return 0; }
- (NSUInteger)meshThreadExecutionWidth { N48_M4_GUARD(0); return 0; }
- (NSUInteger)maxTotalThreadgroupsPerMeshGrid { N48_M4_GUARD(0); return 0; }
- (MTLShaderValidation)shaderValidation { N48_M4_GUARD(MTLShaderValidationDisabled); return MTLShaderValidationDisabled; }
- (MTLSize)requiredThreadsPerTileThreadgroup { N48_M4_GUARD(((MTLSize){0,0,0})); return MTLSizeMake(0,0,0); }
- (MTLSize)requiredThreadsPerObjectThreadgroup { N48_M4_GUARD(((MTLSize){0,0,0})); return MTLSizeMake(0,0,0); }
- (MTLSize)requiredThreadsPerMeshThreadgroup { N48_M4_GUARD(((MTLSize){0,0,0})); return MTLSizeMake(0,0,0); }
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)imageblockDimensions {
    (void)imageblockDimensions; N48_M4_GUARD(0); N48_M4_REFUSE(NULL,@"imageblocks have no supported legacy implementation",0);
}
- (MTLResourceID)gpuResourceID { N48_M4_GUARD(((MTLResourceID){0})); N48_M4_REFUSE(NULL,@"pipeline resource IDs in argument buffers are unsupported",((MTLResourceID){0})); }
- (id<MTLFunctionHandle>)functionHandleWithName:(NSString *)name stage:(MTLRenderStages)stage {
    N48_M4_GUARD(nil);if(stage!=MTLRenderStageVertex && stage!=MTLRenderStageFragment)return nil;
    MTLLinkedFunctions *links=stage==MTLRenderStageVertex?_descriptor.vertexLinkedFunctions:_descriptor.fragmentLinkedFunctions;
    NSMutableArray *functions=[NSMutableArray arrayWithArray:links.functions ?: @[]];
    for(NSArray *group in links.groups.allValues)[functions addObjectsFromArray:group];
    for(id<MTLFunction> function in functions)if([function.name isEqual:name])return [(id<MTLRenderPipelineState>)_legacy functionHandleWithFunction:function stage:stage];
    return nil;
}
- (id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)function stage:(MTLRenderStages)stage {
    N48_M4_GUARD(nil);id fn=n48_m102_binary_function(function,self.device);return fn?[(id<MTLRenderPipelineState>)_legacy functionHandleWithFunction:fn stage:stage]:nil;
}
- (id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)function stage:(MTLRenderStages)stage {
    N48_M4_GUARD(nil);return [(id<MTLRenderPipelineState>)_legacy functionHandleWithFunction:function stage:stage];
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithBinaryFunctions:(MTL4RenderPipelineBinaryFunctionsDescriptor *)binaryFunctionsDescriptor error:(NSError **)error {
    N48_M4_GUARD(nil);
    if(![binaryFunctionsDescriptor isKindOfClass:[MTL4RenderPipelineBinaryFunctionsDescriptor class]] || binaryFunctionsDescriptor.tileAdditionalBinaryFunctions.count || binaryFunctionsDescriptor.objectAdditionalBinaryFunctions.count || binaryFunctionsDescriptor.meshAdditionalBinaryFunctions.count){N48_M4_REFUSE(error,@"M102 additional functions require vertex/fragment stages",nil);}
    MTLRenderPipelineDescriptor *d=[_descriptor copy];d.vertexLinkedFunctions=[d.vertexLinkedFunctions copy] ?: [MTLLinkedFunctions new];d.fragmentLinkedFunctions=[d.fragmentLinkedFunctions copy] ?: [MTLLinkedFunctions new];
    if(!n48_m102_binary_link(d.vertexLinkedFunctions,binaryFunctionsDescriptor.vertexAdditionalBinaryFunctions,self.device,error) || !n48_m102_binary_link(d.fragmentLinkedFunctions,binaryFunctionsDescriptor.fragmentAdditionalBinaryFunctions,self.device,error))return nil;
    N48RenderPipelineState *p=(id)[self.device newRenderPipelineStateWithDescriptor:n48_m95_stride_template(d) error:error];p=[p n48Real] ?: p;
    if(p)n48_m4_note_render_pipeline(p,d);
    n48_m105_mapping_copy(_legacy,p);
    if(p)objc_setAssociatedObject(p,&n48_m105_amplification_key,objc_getAssociatedObject(_legacy,&n48_m105_amplification_key),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return p?[[N48M4RenderPipelineState alloc]initWithLegacy:p descriptor:d]:nil;
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithAdditionalBinaryFunctions:(MTLRenderPipelineFunctionsDescriptor *)additionalBinaryFunctions error:(NSError *__autoreleasing *)error {
    (void)additionalBinaryFunctions; N48_M4_REFUSE(error,@"adding binary functions is unsupported",nil);
}
- (MTL4PipelineDescriptor *)newRenderPipelineDescriptorForSpecialization {
    N48_M4_GUARD(nil); N48_M4_REFUSE(NULL,@"pipeline specialization is unsupported",nil);
}
- (id<MTLVisibleFunctionTable>)newVisibleFunctionTableWithDescriptor:(MTLVisibleFunctionTableDescriptor *)descriptor stage:(MTLRenderStages)stage {
    N48_M4_GUARD(nil);return (id)[N48M95FunctionTable wrap:[(id<MTLRenderPipelineState>)_legacy newVisibleFunctionTableWithDescriptor:descriptor stage:stage] intersection:NO];
}
- (id<MTLIntersectionFunctionTable>)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor *)descriptor stage:(MTLRenderStages)stage {
    N48_M4_GUARD(nil);return (id)[N48M95FunctionTable wrap:[(id<MTLRenderPipelineState>)_legacy newIntersectionFunctionTableWithDescriptor:descriptor stage:stage] intersection:YES];
}
@end

// Metal 51: residency retains the facade while deduplicating its real PSO identity.
static id n48_m4_pipeline_allocation(id allocation) {
    if(n48_m4_status()!=N48M4_ENABLED) return nil;
    if(@available(macOS 26.0,*)) {
        if([allocation isKindOfClass:[N48M4ComputePipelineState class]]) return [(N48M4ComputePipelineState *)allocation n48M4LegacyComputePipeline];
        if([allocation isKindOfClass:[N48M4RenderPipelineState class]]) return [(N48M4RenderPipelineState *)allocation n48M4LegacyRenderPipeline];
    }
    return nil;
}
