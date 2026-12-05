// Metal 51: descriptor/compiler adapters use the existing library frontend and
// pipeline factories. This queue serializes adapter calls, not shader translation.
#include "n48_m4compiler.h"
#include "n48_m4archive.inc"
static const char n48_m4_compiler_queue_key;
#define N48_M4_COMPILER_GUARD(error, result) do { if (n48_m4_status() != N48M4_ENABLED) N48_M4_REFUSE(error, @"Metal 4 is unavailable", result); } while (0)
#define N48_M4_COMPILER_ASYNC_GUARD(handler) do { if (n48_m4_status() != N48M4_ENABLED) { NSError *disabled = n48_m4_error(_cmd, @"Metal 4 is unavailable"); N48_ONCE("%s", disabled.localizedDescription.UTF8String); if (handler) handler(nil, disabled); return nil; } } while (0)

API_AVAILABLE(macos(26.0))
@interface N48M4CompilerTask : NSObject <MTL4CompilerTask> { id<MTL4Compiler> _compiler; NSCondition *_condition; BOOL _finished; }
- (void)n48Finish;
- (instancetype)initWithCompiler:(id<MTL4Compiler>)compiler;
@end
@implementation N48M4CompilerTask
- (instancetype)initWithCompiler:(id<MTL4Compiler>)compiler {
    self = [super init]; if (self) { _compiler = compiler; _condition=[NSCondition new]; } return self;
}
- (id<MTL4Compiler>)compiler { N48_M4_GUARD(nil); return _compiler; }
- (MTL4CompilerTaskStatus)status {
    N48_M4_GUARD(MTL4CompilerTaskStatusNone);
    _Static_assert(MTL4CompilerTaskStatusFinished == 3, "Metal 51: completed compiler task status matches SDK");
    [_condition lock]; BOOL done=_finished; [_condition unlock];
    return done ? MTL4CompilerTaskStatusFinished : MTL4CompilerTaskStatusScheduled;
}
- (void)waitUntilCompleted { N48_M4_GUARD((void)0); [_condition lock]; while(!_finished)[_condition wait]; [_condition unlock]; }
- (void)n48Finish { [_condition lock]; _finished=YES; [_condition broadcast]; [_condition unlock]; }
@end

// Metal 51: helper errors name the public descriptor field that cannot be honored.
static NSString *n48_m4_compiler_task_error(MTL4CompilerTaskOptions *options) API_AVAILABLE(macos(26.0));
static NSString *n48_m4_compiler_task_error(MTL4CompilerTaskOptions *options) {
    if (options && ![options isKindOfClass:[MTL4CompilerTaskOptions class]]) return @"compilerTaskOptions: invalid descriptor class";
    for(id archive in options.lookupArchives)if(![archive isKindOfClass:[N48M95Archive class]])return @"compilerTaskOptions.lookupArchives: foreign archive";
    return nil;
}
static NSString *n48_m4_compiler_pipeline_options_error(MTL4PipelineOptions *options) API_AVAILABLE(macos(26.0));
static NSString *n48_m4_compiler_pipeline_options_error(MTL4PipelineOptions *options) {
    if (!options) return nil;
    if (![options isKindOfClass:[MTL4PipelineOptions class]]) return @"options: invalid descriptor class";
    MTL4PipelineOptions *defaults = [MTL4PipelineOptions new];
    if (!defaults) return @"options: default descriptor allocation failed";
    const char *field = n48m4compiler_options_error(options.shaderValidation, options.shaderReflection, defaults.shaderValidation, defaults.shaderReflection);
    return field ? [NSString stringWithFormat:@"options.%s: nondefault option has no legacy implementation", field] : nil;
}
static NSString *n48_m4_compiler_static_error(MTL4StaticLinkingDescriptor *links, NSString *prefix) API_AVAILABLE(macos(26.0));
static NSString *n48_m4_compiler_static_error(MTL4StaticLinkingDescriptor *links, NSString *prefix) {
    if (!links) return nil;
    if (![links isKindOfClass:[MTL4StaticLinkingDescriptor class]]) return [prefix stringByAppendingString:@": invalid descriptor class"];
    return nil; // M95 maps static candidates/groups through task-17/19 linkage.
}
static NSString *n48_m4_compiler_dynamic_stage_error(MTL4PipelineStageDynamicLinkingDescriptor *links, NSString *prefix) API_AVAILABLE(macos(26.0));
static NSString *n48_m4_compiler_dynamic_stage_error(MTL4PipelineStageDynamicLinkingDescriptor *links, NSString *prefix) {
    if (!links) return nil;
    if (![links isKindOfClass:[MTL4PipelineStageDynamicLinkingDescriptor class]]) return [prefix stringByAppendingString:@": invalid descriptor class"];
    MTL4PipelineStageDynamicLinkingDescriptor *defaults = [MTL4PipelineStageDynamicLinkingDescriptor new];
    if (!defaults) return [prefix stringByAppendingString:@": default descriptor allocation failed"];
    const char *field = n48m4compiler_stage_error(links.maxCallStackDepth, defaults.maxCallStackDepth, 0, links.preloadedLibraries.count);
    return field ? [NSString stringWithFormat:@"%@.%s: dynamic linking is not implemented", prefix, field] : nil;
}
static NSString *n48_m4_compiler_dynamic_render_error(MTL4RenderPipelineDynamicLinkingDescriptor *links) API_AVAILABLE(macos(26.0));
static NSString *n48_m4_compiler_dynamic_render_error(MTL4RenderPipelineDynamicLinkingDescriptor *links) {
    if (!links) return nil;
    if (![links isKindOfClass:[MTL4RenderPipelineDynamicLinkingDescriptor class]]) return @"dynamicLinkingDescriptor: invalid descriptor class";
    NSString *reason = n48_m4_compiler_dynamic_stage_error(links.vertexLinkingDescriptor, @"dynamicLinkingDescriptor.vertexLinkingDescriptor");
    if (!reason) reason = n48_m4_compiler_dynamic_stage_error(links.fragmentLinkingDescriptor, @"dynamicLinkingDescriptor.fragmentLinkingDescriptor");
    if (!reason) reason = n48_m4_compiler_dynamic_stage_error(links.tileLinkingDescriptor, @"dynamicLinkingDescriptor.tileLinkingDescriptor");
    if (!reason) reason = n48_m4_compiler_dynamic_stage_error(links.objectLinkingDescriptor, @"dynamicLinkingDescriptor.objectLinkingDescriptor");
    if (!reason) reason = n48_m4_compiler_dynamic_stage_error(links.meshLinkingDescriptor, @"dynamicLinkingDescriptor.meshLinkingDescriptor");
    return reason;
}
static id<MTLFunction> n48_m4_compiler_function(MTL4FunctionDescriptor *descriptor, id<MTLDevice> device, MTLFunctionType stage, NSString *field, SEL selector, NSError **error) API_AVAILABLE(macos(26.0));
static id<MTLFunction> n48_m4_compiler_function(MTL4FunctionDescriptor *descriptor, id<MTLDevice> device, MTLFunctionType stage, NSString *field, SEL selector, NSError **error) {
    NSString *reason = nil; id<MTLFunction> function = nil;
    if (![descriptor isKindOfClass:[MTL4LibraryFunctionDescriptor class]]) reason = [field stringByAppendingString:@": only MTL4LibraryFunctionDescriptor is supported"];
    else {
        MTL4LibraryFunctionDescriptor *libraryFunction = (MTL4LibraryFunctionDescriptor *)descriptor;
        if (!libraryFunction.library || libraryFunction.library.device != device) reason = [field stringByAppendingString:@".library: missing or foreign-device library"];
        else if (!libraryFunction.name.length) reason = [field stringByAppendingString:@".name: nonempty function name is required"];
        else {
            function = [libraryFunction.library newFunctionWithName:libraryFunction.name];
            if (!function) reason = [field stringByAppendingString:@".name: function was not found in the library"];
            else if (function.device != device) reason = [field stringByAppendingString:@".library: function belongs to another device"];
            else if (function.functionType != stage) reason = [field stringByAppendingString:@".name: function type does not match the pipeline stage"];
        }
    }
    if (reason) { if (error) *error = n48_m4_error(selector, reason); return nil; }
    return function;
}

#include "n48_m4link.inc"
#include "n48_m4mesh.inc"

API_AVAILABLE(macos(26.0))
@interface N48M4Compiler : NSObject <MTL4Compiler> {
    id<MTLDevice> _dev; NSString *_label; dispatch_queue_t _work;
@public N48M95Serializer *_serializer; BOOL _archiveOnly;
}
- (instancetype)initWithDevice:(id<MTLDevice>)device label:(NSString *)label;
- (id)n48Perform:(id (^)(NSError **))operation error:(NSError **)error;
- (id<MTL4CompilerTask>)n48Complete:(id (^)(NSError **))operation handler:(void (^)(id, NSError *))handler selector:(SEL)selector;
- (id<MTLComputePipelineState>)n48Compute:(MTL4ComputePipelineDescriptor *)descriptor dynamic:(MTL4PipelineStageDynamicLinkingDescriptor *)dynamic options:(MTL4CompilerTaskOptions *)options selector:(SEL)selector error:(NSError **)error;
- (id<MTLRenderPipelineState>)n48Render:(MTL4PipelineDescriptor *)descriptor dynamic:(MTL4RenderPipelineDynamicLinkingDescriptor *)dynamic options:(MTL4CompilerTaskOptions *)options selector:(SEL)selector error:(NSError **)error;
@end
@implementation N48M4Compiler
- (instancetype)initWithDevice:(id<MTLDevice>)device label:(NSString *)label {
    self = [super init]; if (!self || !device) return nil;
    _dev = device; _label = [label copy]; _work = dispatch_queue_create("navi48.metal4.compiler", DISPATCH_QUEUE_SERIAL);
    if (!_work) return nil;
    dispatch_queue_set_specific(_work, &n48_m4_compiler_queue_key, (__bridge void *)self, NULL);
    return self;
}
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return _dev; }
- (NSString *)label { N48_M4_GUARD(nil); return _label; }
- (id<MTL4PipelineDataSetSerializer>)pipelineDataSetSerializer { N48_M4_GUARD(nil); return _serializer; }
- (id)n48Perform:(id (^)(NSError **))operation error:(NSError **)error {
    __block id result = nil; __block NSError *failure = nil;
    void (^run)(void) = ^{ @autoreleasepool { NSError *local = nil; result = operation(&local); failure = local; } };
    if (dispatch_get_specific(&n48_m4_compiler_queue_key) == (__bridge void *)self) run();
    else dispatch_sync(_work, run);
    if (error) *error = failure;
    return result;
}
- (id<MTL4CompilerTask>)n48Complete:(id (^)(NSError **))operation handler:(void (^)(id, NSError *))handler selector:(SEL)selector {
    // Metal 51: no callback runs while holding the compiler queue. Reentrant
    // compilation from a completion handler therefore cannot deadlock that queue.
    N48M4CompilerTask *task = [[N48M4CompilerTask alloc] initWithCompiler:self];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSError *error=task ? nil : n48_m4_error(selector,@"compiler task allocation failed");
        id result=task ? operation(&error) : nil;
        if(!result && !error)error=n48_m4_error(selector,@"compilation failed without a backend diagnostic");
        [task n48Finish]; // callback may wait on its own task or reenter compiler
        if(handler)handler(result,error);
    });
    return task;
}
- (id<MTLLibrary>)newLibraryWithDescriptor:(MTL4LibraryDescriptor *)descriptor error:(NSError **)error {
    N48_M4_COMPILER_GUARD(error, nil);
    if (![descriptor isKindOfClass:[MTL4LibraryDescriptor class]]) { N48_M4_REFUSE(error, @"descriptor: expected MTL4LibraryDescriptor", nil); }
    MTL4LibraryDescriptor *snapshot = [descriptor copy];
    SEL selector = _cmd;
    return [self n48Perform:^id(NSError **failure) {
        if (!snapshot || !snapshot.source || snapshot.name) {
            NSString *reason = !snapshot ? @"descriptor: snapshot allocation failed" : !snapshot.source ? @"source: library source is required" : @"name: the legacy source compiler has no library-name parameter";
            *failure = n48_m4_error(selector, reason); N48_ONCE("Metal 51 library descriptor refused: %s", reason.UTF8String); return nil;
        }
        id<MTLLibrary> library = [self->_dev newLibraryWithSource:snapshot.source options:snapshot.options error:failure];
        if (!library && !*failure) *failure = n48_m4_error(selector, @"source: legacy library compilation failed without a diagnostic");
        if (library && library.device != self->_dev) { *failure = n48_m4_error(selector, @"source: legacy compiler returned a foreign-device library"); return nil; }
        if (library) *failure = nil; // Metal 51: recovered success cannot retain a prior backend error.
        return library;
    } error:error];
}
- (id<MTLComputePipelineState>)n48Compute:(MTL4ComputePipelineDescriptor *)descriptor dynamic:(MTL4PipelineStageDynamicLinkingDescriptor *)dynamic options:(MTL4CompilerTaskOptions *)options selector:(SEL)selector error:(NSError **)error {
    if (![descriptor isKindOfClass:[MTL4ComputePipelineDescriptor class]]) { if (error) *error = n48_m4_error(selector, @"descriptor: expected MTL4ComputePipelineDescriptor"); N48_ONCE("Metal 51 compute descriptor class refused"); return nil; }
    // Metal 51: validate object classes before sending NSCopying messages.
    MTL4PipelineOptions *pipelineOptions = descriptor.options;
    NSString *invalid = options && ![options isKindOfClass:[MTL4CompilerTaskOptions class]] ? @"compilerTaskOptions: invalid descriptor class" :
        dynamic && ![dynamic isKindOfClass:[MTL4PipelineStageDynamicLinkingDescriptor class]] ? @"dynamicLinkingDescriptor: invalid descriptor class" :
        pipelineOptions && ![pipelineOptions isKindOfClass:[MTL4PipelineOptions class]] ? @"options: invalid descriptor class" : nil;
    if (invalid) { if (error) *error = n48_m4_error(selector, invalid); N48_ONCE("Metal 51 compute option class refused: %s", invalid.UTF8String); return nil; }
    BOOL hadTask = options != nil, hadDynamic = dynamic != nil, hadOptions = pipelineOptions != nil;
    MTL4ComputePipelineDescriptor *snapshot = [descriptor copy];
    snapshot.options = [pipelineOptions copy];
    MTL4PipelineStageDynamicLinkingDescriptor *linkSnapshot = [dynamic copy];
    MTL4CompilerTaskOptions *taskSnapshot = [options copy];
    return [self n48Perform:^id(NSError **failure) {
        NSString *reason = !snapshot ? @"descriptor: snapshot allocation failed" : n48_m4_compiler_task_error(taskSnapshot);
        if (!reason && hadTask && !taskSnapshot) reason = @"compilerTaskOptions: snapshot allocation failed";
        if (!reason && hadOptions && !snapshot.options) reason = @"options: snapshot allocation failed";
        if (!reason && hadDynamic && !linkSnapshot) reason = @"dynamicLinkingDescriptor: snapshot allocation failed";
        if (!reason) reason = n48_m4_compiler_pipeline_options_error(snapshot.options);
        if (!reason) reason = n48_m4_compiler_dynamic_stage_error(linkSnapshot, @"dynamicLinkingDescriptor");
        if (!reason) reason = n48_m4_compiler_static_error(snapshot.staticLinkingDescriptor, @"staticLinkingDescriptor");
        MTL4ComputePipelineDescriptor *defaults = [MTL4ComputePipelineDescriptor new];
        if (!reason && !defaults) reason = @"descriptor: default descriptor allocation failed";
        if (!reason) {
            MTLSize required = snapshot.requiredThreadsPerThreadgroup, initial = defaults.requiredThreadsPerThreadgroup;
            n48m4compiler_compute value = { snapshot.threadGroupSizeIsMultipleOfThreadExecutionWidth, snapshot.maxTotalThreadsPerThreadgroup, {required.width, required.height, required.depth}, snapshot.supportBinaryLinking, snapshot.supportIndirectCommandBuffers };
            n48m4compiler_compute base = { defaults.threadGroupSizeIsMultipleOfThreadExecutionWidth, defaults.maxTotalThreadsPerThreadgroup, {initial.width, initial.height, initial.depth}, defaults.supportBinaryLinking, defaults.supportIndirectCommandBuffers };
            if(snapshot.supportIndirectCommandBuffers>MTL4IndirectCommandBufferSupportStateEnabled || snapshot.supportIndirectCommandBuffers<0)reason=@"M99 invalid ICB support state";
            value.supportIndirectCommandBuffers=base.supportIndirectCommandBuffers;
            value.supportBinaryLinking=base.supportBinaryLinking;
            uint64_t requiredProduct=1;BOOL anyRequired=required.width||required.height||required.depth;
            for(unsigned d=0;d<3;d++)if(anyRequired){uint64_t n=value.requiredThreadsPerThreadgroup[d];if(!n||n>N48R.lim.maxComputeWorkGroupSize[d]||n>N48R.lim.maxComputeWorkGroupInvocations/requiredProduct){reason=@"requiredThreadsPerThreadgroup exceeds device limits";break;}requiredProduct*=n;}
            if(snapshot.maxTotalThreadsPerThreadgroup>N48R.lim.maxComputeWorkGroupInvocations || (snapshot.maxTotalThreadsPerThreadgroup && anyRequired && requiredProduct>snapshot.maxTotalThreadsPerThreadgroup))reason=@"maxTotalThreadsPerThreadgroup exceeds device limits or required shape";
            memcpy(value.requiredThreadsPerThreadgroup,base.requiredThreadsPerThreadgroup,sizeof value.requiredThreadsPerThreadgroup);value.maxTotalThreadsPerThreadgroup=base.maxTotalThreadsPerThreadgroup;
            const char *field = n48m4compiler_compute_error(&value, &base);
            if (field) reason = [NSString stringWithFormat:@"%s: nondefault value has no legacy implementation", field];
        }
        if (reason) { *failure = n48_m4_error(selector, reason); N48_ONCE("Metal 51 compute descriptor refused: %s", reason.UTF8String); return nil; }
        id<MTLFunction> function = n48_m4_compiler_function(snapshot.computeFunctionDescriptor, self->_dev, MTLFunctionTypeKernel, @"computeFunctionDescriptor", selector, failure);
        if (!function) { N48_ONCE("Metal 51 compute function descriptor refused"); return nil; }
        MTLComputePipelineDescriptor *legacy = [MTLComputePipelineDescriptor new];
        if (!legacy) { *failure = n48_m4_error(selector, @"descriptor: legacy descriptor allocation failed"); return nil; }
        if (snapshot.label) legacy.label = snapshot.label; legacy.computeFunction = function;   // Metal 80 (reviewer): a nil label stops the process in Metal's own setter (first card run of the Metal 4 layer)
        legacy.supportIndirectCommandBuffers=snapshot.supportIndirectCommandBuffers==MTL4IndirectCommandBufferSupportStateEnabled;
        legacy.linkedFunctions=n48_m95_link(snapshot.staticLinkingDescriptor,self->_dev,failure);if(!legacy.linkedFunctions || !n48_m102_binary_link(legacy.linkedFunctions,linkSnapshot.binaryLinkedFunctions,self->_dev,failure))return nil;
        if(!n48_m95_lookup(self->_dev,legacy,taskSnapshot,self->_archiveOnly,failure))return nil;
        id result = [self->_dev newComputePipelineStateWithDescriptor:legacy options:0 reflection:NULL error:failure];
        if (![result isKindOfClass:[N48ComputePipelineState class]]) {
            if (!*failure) *failure = n48_m4_error(selector, @"computeFunctionDescriptor: legacy pipeline creation failed"); return nil;
        }
        N48ComputePipelineState *pipeline = [(N48ComputePipelineState *)result n48Real] ?: result;
        if ([pipeline noop]) { *failure = n48_m4_error(selector, @"computeFunctionDescriptor: legacy placeholder pipeline has no executable shader"); N48_ONCE("Metal 51 compute compiler refuses placeholder pipelines"); return nil; }
        objc_setAssociatedObject(pipeline,&n48_m101_descriptor_key,[legacy copy],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        objc_setAssociatedObject(pipeline,&n48_m101_limits_key,@[@(snapshot.requiredThreadsPerThreadgroup.width),@(snapshot.requiredThreadsPerThreadgroup.height),@(snapshot.requiredThreadsPerThreadgroup.depth),@(snapshot.maxTotalThreadsPerThreadgroup)],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [pipeline setLabel:snapshot.label];
        id wrapped = [[N48M4ComputePipelineState alloc] initWithLegacy:pipeline descriptor:legacy];
        if (!wrapped) *failure = n48_m4_error(selector, @"pipeline facade allocation failed");
        else if(self->_serializer && ![self->_serializer capture:legacy original:snapshot dynamic:linkSnapshot error:failure])return nil;
        else *failure = nil;
        return wrapped;
    } error:error];
}
- (id<MTLRenderPipelineState>)n48Render:(MTL4PipelineDescriptor *)descriptor dynamic:(MTL4RenderPipelineDynamicLinkingDescriptor *)dynamic options:(MTL4CompilerTaskOptions *)options selector:(SEL)selector error:(NSError **)error {
    if ([descriptor isKindOfClass:[MTL4MeshRenderPipelineDescriptor class]]) {
        if((_serializer && (_serializer->configuration&2)) || _archiveOnly || options.lookupArchives.count){if(error)*error=n48_m4_error(selector,@"M100 mesh binary archive capture/lookup not adapted");return nil;}
        MTL4MeshRenderPipelineDescriptor *snapshot=[descriptor copy];
        MTL4RenderPipelineDynamicLinkingDescriptor *links=[dynamic copy];MTL4CompilerTaskOptions *tasks=[options copy];
        return [self n48Perform:^id(NSError **failure){
            id result=n48_m95_mesh(self->_dev,snapshot,links,tasks,selector,failure);
            if(result && self->_serializer && ![self->_serializer capture:nil original:snapshot dynamic:links error:failure])return nil;
            return result;
        } error:error];
    }
    if (![descriptor isKindOfClass:[MTL4RenderPipelineDescriptor class]]) { if (error) *error = n48_m4_error(selector, @"descriptor: only MTL4RenderPipelineDescriptor is supported; tile and mesh pipelines are refused"); N48_ONCE("Metal 51 render descriptor class refused"); return nil; }
    // Metal 51: snapshot only validated descriptors, and do not read originals on the queue.
    MTL4PipelineOptions *pipelineOptions = descriptor.options;
    NSString *invalid = options && ![options isKindOfClass:[MTL4CompilerTaskOptions class]] ? @"compilerTaskOptions: invalid descriptor class" :
        dynamic && ![dynamic isKindOfClass:[MTL4RenderPipelineDynamicLinkingDescriptor class]] ? @"dynamicLinkingDescriptor: invalid descriptor class" :
        pipelineOptions && ![pipelineOptions isKindOfClass:[MTL4PipelineOptions class]] ? @"options: invalid descriptor class" : nil;
    if (invalid) { if (error) *error = n48_m4_error(selector, invalid); N48_ONCE("Metal 51 render option class refused: %s", invalid.UTF8String); return nil; }
    BOOL hadTask = options != nil, hadDynamic = dynamic != nil, hadOptions = pipelineOptions != nil;
    MTL4RenderPipelineDescriptor *snapshot = [(MTL4RenderPipelineDescriptor *)descriptor copy];
    snapshot.options = [pipelineOptions copy];
    MTL4RenderPipelineDynamicLinkingDescriptor *linkSnapshot = [dynamic copy];
    MTL4CompilerTaskOptions *taskSnapshot = [options copy];
    return [self n48Perform:^id(NSError **failure) {
        NSString *reason = !snapshot ? @"descriptor: snapshot allocation failed" : n48_m4_compiler_task_error(taskSnapshot);
        if (!reason && hadTask && !taskSnapshot) reason = @"compilerTaskOptions: snapshot allocation failed";
        if (!reason && hadOptions && !snapshot.options) reason = @"options: snapshot allocation failed";
        if (!reason && hadDynamic && !linkSnapshot) reason = @"dynamicLinkingDescriptor: snapshot allocation failed";
        if (!reason) reason = n48_m4_compiler_pipeline_options_error(snapshot.options);
        if (!reason) reason = n48_m4_compiler_dynamic_render_error(linkSnapshot);
        if (!reason) reason = n48_m4_compiler_static_error(snapshot.vertexStaticLinkingDescriptor, @"vertexStaticLinkingDescriptor");
        if (!reason) reason = n48_m4_compiler_static_error(snapshot.fragmentStaticLinkingDescriptor, @"fragmentStaticLinkingDescriptor");
        MTL4RenderPipelineDescriptor *defaults = [MTL4RenderPipelineDescriptor new];
        if (!reason && !defaults) reason = @"descriptor: default descriptor allocation failed";
        if (!reason) {
            n48m4compiler_render value = { snapshot.alphaToOneState, snapshot.rasterizationEnabled, snapshot.maxVertexAmplificationCount, snapshot.inputPrimitiveTopology, snapshot.supportVertexBinaryLinking, snapshot.supportFragmentBinaryLinking, snapshot.colorAttachmentMappingState, snapshot.supportIndirectCommandBuffers };
            n48m4compiler_render base = { defaults.alphaToOneState, defaults.rasterizationEnabled, defaults.maxVertexAmplificationCount, defaults.inputPrimitiveTopology, defaults.supportVertexBinaryLinking, defaults.supportFragmentBinaryLinking, defaults.colorAttachmentMappingState, defaults.supportIndirectCommandBuffers };
            if(snapshot.supportIndirectCommandBuffers>MTL4IndirectCommandBufferSupportStateEnabled || snapshot.supportIndirectCommandBuffers<0)reason=@"M99 invalid ICB support state";
            value.supportIndirectCommandBuffers=base.supportIndirectCommandBuffers;
            if(snapshot.colorAttachmentMappingState<0 || snapshot.colorAttachmentMappingState>MTL4LogicalToPhysicalColorAttachmentMappingStateInherited)reason=@"M105 invalid attachment mapping state";
            value.colorAttachmentMappingState=base.colorAttachmentMappingState;
            if(snapshot.maxVertexAmplificationCount>1 && !n48_radv_open(failure))return nil;
            if((snapshot.maxVertexAmplificationCount!=defaults.maxVertexAmplificationCount && (snapshot.maxVertexAmplificationCount<1 || snapshot.maxVertexAmplificationCount>2)) || (snapshot.maxVertexAmplificationCount>1 && !n48m105_multiview))reason=@"M105 amplification count exceeds enabled multiview support";
            value.maxVertexAmplificationCount=base.maxVertexAmplificationCount;
            value.supportVertexBinaryLinking=base.supportVertexBinaryLinking;value.supportFragmentBinaryLinking=base.supportFragmentBinaryLinking;
            const char *field = n48m4compiler_render_error(&value, &base);
            if (field) reason = [NSString stringWithFormat:@"%s: nondefault value has no legacy implementation", field];
        }
        if (!reason && !n48m4compiler_alpha_coverage_valid(snapshot.alphaToCoverageState)) reason = @"alphaToCoverageState: unsupported enumeration value";
        if (!reason && !n48m4compiler_samples_valid(snapshot.rasterSampleCount)) reason = @"rasterSampleCount: unsupported sample count";
        if (reason) { *failure = n48_m4_error(selector, reason); N48_ONCE("Metal 51 render descriptor refused: %s", reason.UTF8String); return nil; }
        id<MTLFunction> vertex = n48_m4_compiler_function(snapshot.vertexFunctionDescriptor, self->_dev, MTLFunctionTypeVertex, @"vertexFunctionDescriptor", selector, failure);
        if (!vertex) { N48_ONCE("Metal 51 vertex function descriptor refused"); return nil; }
        id<MTLFunction> fragment = n48_m4_compiler_function(snapshot.fragmentFunctionDescriptor, self->_dev, MTLFunctionTypeFragment, @"fragmentFunctionDescriptor", selector, failure);
        if (!fragment) { N48_ONCE("Metal 51 fragment function descriptor refused"); return nil; }
        MTLRenderPipelineDescriptor *legacy = [MTLRenderPipelineDescriptor new];
        if (!legacy) { *failure = n48_m4_error(selector, @"descriptor: legacy descriptor allocation failed"); return nil; }
        if (snapshot.label) legacy.label = snapshot.label; legacy.vertexFunction = vertex; legacy.fragmentFunction = fragment;   // Metal 80 (reviewer): as above
        legacy.supportIndirectCommandBuffers=snapshot.supportIndirectCommandBuffers==MTL4IndirectCommandBufferSupportStateEnabled;
        legacy.vertexDescriptor = snapshot.vertexDescriptor; legacy.rasterSampleCount = snapshot.rasterSampleCount;
        legacy.alphaToCoverageEnabled = snapshot.alphaToCoverageState == MTL4AlphaToCoverageStateEnabled;
        // Metal 51: MTL4 has no depth/stencil format fields; this compiler produces
        // color-only pipelines. The render adapter checks exact pass compatibility.
        for (NSUInteger i = 0; i < 8; i++) {
            MTL4RenderPipelineColorAttachmentDescriptor *source = snapshot.colorAttachments[i];
            if (!n48m4compiler_blend_valid(source.blendingState)) { *failure = n48_m4_error(selector, [NSString stringWithFormat:@"colorAttachments[%lu].blendingState: unsupported or unspecialized state", (unsigned long)i]); N48_ONCE("Metal 51 render blend state refused"); return nil; }
            MTLRenderPipelineColorAttachmentDescriptor *target = legacy.colorAttachments[i];
            target.pixelFormat = source.pixelFormat; target.blendingEnabled = source.blendingState == MTL4BlendStateEnabled;
            target.sourceRGBBlendFactor = source.sourceRGBBlendFactor; target.destinationRGBBlendFactor = source.destinationRGBBlendFactor;
            target.sourceAlphaBlendFactor = source.sourceAlphaBlendFactor; target.destinationAlphaBlendFactor = source.destinationAlphaBlendFactor;
            target.rgbBlendOperation = source.rgbBlendOperation; target.alphaBlendOperation = source.alphaBlendOperation; target.writeMask = source.writeMask;
        }
        legacy.vertexLinkedFunctions=n48_m95_link(snapshot.vertexStaticLinkingDescriptor,self->_dev,failure);
        legacy.fragmentLinkedFunctions=n48_m95_link(snapshot.fragmentStaticLinkingDescriptor,self->_dev,failure);
        if(!legacy.vertexLinkedFunctions || !legacy.fragmentLinkedFunctions || !n48_m102_binary_link(legacy.vertexLinkedFunctions,linkSnapshot.vertexLinkingDescriptor.binaryLinkedFunctions,self->_dev,failure) || !n48_m102_binary_link(legacy.fragmentLinkedFunctions,linkSnapshot.fragmentLinkingDescriptor.binaryLinkedFunctions,self->_dev,failure))return nil;
        reason = n48_m4_render_pipeline_error(legacy);
        if (reason) { *failure = n48_m4_error(selector, reason); N48_ONCE("Metal 51 render legacy mapping refused: %s", reason.UTF8String); return nil; }
        if(!n48_m95_lookup(self->_dev,legacy,taskSnapshot,self->_archiveOnly,failure))return nil;
        id result = [self->_dev newRenderPipelineStateWithDescriptor:n48_m95_stride_template(legacy) error:failure];
        if (![result isKindOfClass:[N48RenderPipelineState class]]) { if (!*failure) *failure = n48_m4_error(selector, @"descriptor: legacy render pipeline creation failed"); return nil; }
        N48RenderPipelineState *pipeline = [(N48RenderPipelineState *)result n48Real] ?: result;
        objc_setAssociatedObject(pipeline,&n48_m105_mapping_key,@(snapshot.colorAttachmentMappingState==MTL4LogicalToPhysicalColorAttachmentMappingStateInherited),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        objc_setAssociatedObject(pipeline,&n48_m105_amplification_key,@(snapshot.maxVertexAmplificationCount),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        n48_m4_note_render_pipeline(pipeline,legacy); // Preserve the dynamic-stride template for M4 draw specialization.
        if ([pipeline n48M4Fallback]) { *failure = n48_m4_error(selector, @"descriptor: legacy fallback pipeline is a placeholder shader"); N48_ONCE("Metal 51 render compiler refuses fallback pipelines"); return nil; }
        [pipeline setLabel:snapshot.label];
        id wrapped = [[N48M4RenderPipelineState alloc] initWithLegacy:pipeline descriptor:legacy];
        if (!wrapped) *failure = n48_m4_error(selector, @"pipeline facade allocation failed");
        else if(self->_serializer && ![self->_serializer capture:legacy original:snapshot dynamic:linkSnapshot error:failure])return nil;
        else *failure = nil;
        return wrapped;
    } error:error];
}
// Metal 51: all twenty compiler operations use exact SDK selector signatures.
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)descriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions error:(NSError **)error {
    N48_M4_COMPILER_GUARD(error, nil);
    return [self n48Compute:descriptor dynamic:nil options:compilerTaskOptions selector:_cmd error:error];
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)descriptor dynamicLinkingDescriptor:(MTL4PipelineStageDynamicLinkingDescriptor *)dynamicLinkingDescriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions error:(NSError **)error {
    N48_M4_COMPILER_GUARD(error, nil);
    return [self n48Compute:descriptor dynamic:dynamicLinkingDescriptor options:compilerTaskOptions selector:_cmd error:error];
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)descriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions error:(NSError **)error {
    N48_M4_COMPILER_GUARD(error, nil);
    return [self n48Render:descriptor dynamic:nil options:compilerTaskOptions selector:_cmd error:error];
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)descriptor dynamicLinkingDescriptor:(MTL4RenderPipelineDynamicLinkingDescriptor *)dynamicLinkingDescriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions error:(NSError **)error {
    N48_M4_COMPILER_GUARD(error, nil);
    return [self n48Render:descriptor dynamic:dynamicLinkingDescriptor options:compilerTaskOptions selector:_cmd error:error];
}
- (id<MTLDynamicLibrary>)newDynamicLibrary:(id<MTLLibrary>)library error:(NSError **)error {
    (void)library; N48_M4_REFUSE(error, @"library: dynamic library creation is not implemented", nil);
}
- (id<MTLDynamicLibrary>)newDynamicLibraryWithURL:(NSURL *)url error:(NSError **)error {
    (void)url; N48_M4_REFUSE(error, @"url: dynamic library loading is not implemented", nil);
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateBySpecializationWithDescriptor:(MTL4PipelineDescriptor *)descriptor pipeline:(id<MTLRenderPipelineState>)pipeline error:(NSError **)error {
    (void)descriptor; (void)pipeline; N48_M4_REFUSE(error, @"descriptor: render pipeline specialization is not implemented", nil);
}
- (id<MTL4BinaryFunction>)newBinaryFunctionWithDescriptor:(MTL4BinaryFunctionDescriptor *)descriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions error:(NSError **)error {
    N48_M4_COMPILER_GUARD(error,nil);
    NSString *reason=n48_m4_compiler_task_error(compilerTaskOptions);if(reason){if(error)*error=n48_m4_error(_cmd,reason);return nil;}
    if(![descriptor isKindOfClass:[MTL4BinaryFunctionDescriptor class]]){N48_M4_REFUSE(error,@"M102 expected binary function descriptor",nil);}
    MTL4BinaryFunctionDescriptor *snapshot=[descriptor copy];
    return [self n48Perform:^id(NSError **failure){return n48_m102_binary_create(snapshot,self->_dev,failure);} error:error];
}
- (id<MTL4MachineLearningPipelineState>)newMachineLearningPipelineStateWithDescriptor:(MTL4MachineLearningPipelineDescriptor *)descriptor error:(NSError **)error {
    if(![descriptor isKindOfClass:[MTL4MachineLearningPipelineDescriptor class]]){N48_M4_REFUSE(error,@"M265 expected machine-learning pipeline descriptor",nil);}
    MTL4MachineLearningPipelineDescriptor *snapshot=[descriptor copy]; id<MTLDevice> device=_dev;   // Metal 265
    return [self n48Perform:^id(NSError **failure){return n48_ml265_pipeline_create(device,snapshot,failure);} error:error];
}
// Metal 51: async entry points may finish synchronously under GOREV2. The
// operation returns from the serial compile queue before invoking its handler.
- (id<MTL4CompilerTask>)newLibraryWithDescriptor:(MTL4LibraryDescriptor *)descriptor completionHandler:(MTLNewLibraryCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newLibraryWithDescriptor:descriptor error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)descriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions completionHandler:(MTLNewComputePipelineStateCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    compilerTaskOptions = [compilerTaskOptions copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newComputePipelineStateWithDescriptor:descriptor compilerTaskOptions:compilerTaskOptions error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)descriptor dynamicLinkingDescriptor:(MTL4PipelineStageDynamicLinkingDescriptor *)dynamicLinkingDescriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions completionHandler:(MTLNewComputePipelineStateCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    dynamicLinkingDescriptor = [dynamicLinkingDescriptor copy]; // M81 freeze before async return
    compilerTaskOptions = [compilerTaskOptions copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newComputePipelineStateWithDescriptor:descriptor dynamicLinkingDescriptor:dynamicLinkingDescriptor compilerTaskOptions:compilerTaskOptions error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)descriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions completionHandler:(MTLNewRenderPipelineStateCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    compilerTaskOptions = [compilerTaskOptions copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newRenderPipelineStateWithDescriptor:descriptor compilerTaskOptions:compilerTaskOptions error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)descriptor dynamicLinkingDescriptor:(MTL4RenderPipelineDynamicLinkingDescriptor *)dynamicLinkingDescriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions completionHandler:(MTLNewRenderPipelineStateCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    dynamicLinkingDescriptor = [dynamicLinkingDescriptor copy]; // M81 freeze before async return
    compilerTaskOptions = [compilerTaskOptions copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newRenderPipelineStateWithDescriptor:descriptor dynamicLinkingDescriptor:dynamicLinkingDescriptor compilerTaskOptions:compilerTaskOptions error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newDynamicLibrary:(id<MTLLibrary>)library completionHandler:(MTLNewDynamicLibraryCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    return [self n48Complete:^id(NSError **error) { return [self newDynamicLibrary:library error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newDynamicLibraryWithURL:(NSURL *)url completionHandler:(MTLNewDynamicLibraryCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    url = [url copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newDynamicLibraryWithURL:url error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newRenderPipelineStateBySpecializationWithDescriptor:(MTL4PipelineDescriptor *)descriptor pipeline:(id<MTLRenderPipelineState>)pipeline completionHandler:(MTLNewRenderPipelineStateCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newRenderPipelineStateBySpecializationWithDescriptor:descriptor pipeline:pipeline error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newBinaryFunctionWithDescriptor:(MTL4BinaryFunctionDescriptor *)descriptor compilerTaskOptions:(MTL4CompilerTaskOptions *)compilerTaskOptions completionHandler:(MTL4NewBinaryFunctionCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    compilerTaskOptions = [compilerTaskOptions copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newBinaryFunctionWithDescriptor:descriptor compilerTaskOptions:compilerTaskOptions error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
- (id<MTL4CompilerTask>)newMachineLearningPipelineStateWithDescriptor:(MTL4MachineLearningPipelineDescriptor *)descriptor completionHandler:(MTL4NewMachineLearningPipelineStateCompletionHandler)completionHandler {
    N48_M4_COMPILER_ASYNC_GUARD(completionHandler);
    descriptor = [descriptor copy]; // M81 freeze before async return
    return [self n48Complete:^id(NSError **error) { return [self newMachineLearningPipelineStateWithDescriptor:descriptor error:error]; } handler:^(id result, NSError *error) { if (completionHandler) completionHandler(result, error); } selector:_cmd];
}
@end
#undef N48_M4_COMPILER_ASYNC_GUARD
#undef N48_M4_COMPILER_GUARD

API_AVAILABLE(macos(26.0))
static id n48_m95_archive_pipeline(id device,id descriptor,id dynamic,id archive,BOOL compute,NSError **error) {
    N48M4Compiler *compiler=[[N48M4Compiler alloc] initWithDevice:device label:nil];compiler->_archiveOnly=YES;
    MTL4CompilerTaskOptions *options=[MTL4CompilerTaskOptions new];options.lookupArchives=@[archive];
    return compute?(id)[compiler n48Compute:descriptor dynamic:dynamic options:options selector:@selector(newComputePipelineStateWithDescriptor:error:) error:error]:(id)[compiler n48Render:descriptor dynamic:dynamic options:options selector:@selector(newRenderPipelineStateWithDescriptor:error:) error:error];
}
