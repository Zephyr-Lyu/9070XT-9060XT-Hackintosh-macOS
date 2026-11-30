// n48_glrefl_impl.inc (Metal 85, reviewer): a MTLRenderPipelineReflection for pipelines of the OpenGL-on-Metal renderer.
// Card evidence (13 Nov, c4/gl/trace/): AppleMetalOpenGLRenderer creates its pipelines with
// -newRenderPipelineStateWithDescriptor:options:reflection:error: (options 0x40003) and learns from the returned reflection which
// buffers / textures / samplers each stage uses (createMapping / processReflection: isActive, type, name, index, bufferDataType,
// bufferStructType, members, textureDataType, isDepthTexture per MTLArgument). This bundle never returned a reflection, so the renderer
// bound only the vertex array and every uniform read zero (draw-readback 0 0 0 0 with Metal 84).
// The arguments are built from the translator's per-stage metadata (the "bindings" of <sha>.meta.json: kind, metal_index, access,
// texture_shape) with Metal.framework's own binding classes (runtime dump c4/gl/refl/reflclasses.txt); every class and initialiser is
// checked first, and without them no reflection is returned (today's behaviour). Only processes in which the GL renderer created its
// device (-singleFPConfig sets n48gl_live) keep the metadata on a pipeline, and only GLIR functions get a reflection.
#ifndef N48_GLREFL_IMPL
#define N48_GLREFL_IMPL
static _Atomic int n48gl_live;      // set once by -[Navi48Device singleFPConfig] (n48_gl_impl.inc): only gldCreateDevice sends it
static char n48glrefl_key;          // associated object of a pipeline state: @[vertex meta, fragment meta]
static char n48glclip_key;          // Metal 88: associated @YES on a pipeline whose vertex function is GLIR (OpenGL clip space)
// Is this MTLFunction one of the OpenGL renderer's (its "bitcode" is GLIR)?
static BOOL n48glrefl_is_gl(id fn) {
    SEL bc = NSSelectorFromString(@"bitcodeData");
    NSData *b = [fn respondsToSelector:bc] ? ((NSData *(*)(id, SEL))objc_msgSend)(fn, bc) : nil;
    return b && n48glir_is(b.bytes, b.length);
}

@interface MTLBindingInternal : MTLArgument
- (instancetype)initWithName:(NSString *)name type:(NSUInteger)type access:(NSUInteger)access index:(NSUInteger)index active:(BOOL)active arrayLength:(NSUInteger)n;
@end
@interface MTLBufferBindingInternal : MTLBindingInternal
- (instancetype)initWithName:(NSString *)name type:(NSUInteger)type access:(NSUInteger)access isActive:(BOOL)active locationIndex:(NSUInteger)index arraySize:(NSUInteger)n
                    dataType:(NSUInteger)dt pixelFormat:(NSUInteger)pf aluType:(NSUInteger)alu isConstantBuffer:(BOOL)cb dataSize:(NSUInteger)size alignment:(NSUInteger)align;
@end
@interface MTLTextureBindingInternal : MTLBindingInternal
- (instancetype)initWithName:(NSString *)name access:(NSUInteger)access isActive:(BOOL)active locationIndex:(NSUInteger)index arraySize:(NSUInteger)n
                    dataType:(NSUInteger)dt textureType:(NSUInteger)tt isDepthTexture:(bool)depth;
@end

@interface N48GLReflection : MTLRenderPipelineReflection { @public NSArray *_va, *_fa; }
@end
@implementation N48GLReflection
- (NSArray *)vertexArguments { return _va; }
- (NSArray *)fragmentArguments { return _fa; }
- (NSArray *)vertexBindings { return _va; }
- (NSArray *)fragmentBindings { return _fa; }
- (NSArray *)tileArguments { return nil; }
- (NSArray *)tileBindings { return nil; }
- (NSArray *)objectBindings { return nil; }
- (NSArray *)meshBindings { return nil; }
- (NSArray *)vertexBuiltInArguments { return @[]; }
- (NSData *)fragmentPluginReturnData { return nil; }
- (NSData *)pluginReturnData { return nil; }
- (NSDictionary *)performanceStatistics { return nil; }
- (uint64_t)usageFlags { return 0; }
- (NSString *)description { return [NSString stringWithFormat:@"<N48GLReflection %p: vertex %@ fragment %@>", self, _va, _fa]; }
// Anything else the framework's concrete class answers and nobody was seen to ask: nil / 0, logged once.
- (NSMethodSignature *)methodSignatureForSelector:(SEL)s { return [super methodSignatureForSelector:s] ?: [NSMethodSignature signatureWithObjCTypes:"@@:"]; }
- (void)forwardInvocation:(NSInvocation *)inv { N48_ONCE("GL reflection: unanswered selector %s (nil returned)", sel_getName(inv.selector)); id none = nil; [inv setReturnValue:&none]; }
@end

// MTLDataType / MTLTextureType numbers of the SDK, from a meta "texture_shape".
static NSUInteger n48glrefl_textype(NSDictionary *shape) {
    NSString *d = [shape[@"dimension"] isKindOfClass:[NSString class]] ? shape[@"dimension"] : @"D2";
    const BOOL arr = [shape[@"arrayed"] respondsToSelector:@selector(boolValue)] && [shape[@"arrayed"] boolValue];
    const BOOL ms = [shape[@"multisampled"] respondsToSelector:@selector(boolValue)] && [shape[@"multisampled"] boolValue];
    if ([d isEqual:@"D1"]) return arr ? MTLTextureType1DArray : MTLTextureType1D;
    if ([d isEqual:@"D3"]) return MTLTextureType3D;
    if ([d isEqual:@"Cube"]) return arr ? MTLTextureTypeCubeArray : MTLTextureTypeCube;
    if ([d isEqual:@"Buffer"]) return MTLTextureTypeTextureBuffer;
    if (ms) return arr ? MTLTextureType2DMultisampleArray : MTLTextureType2DMultisample;
    return arr ? MTLTextureType2DArray : MTLTextureType2D;
}
// Names: the renderer's processReflection finds its resources BY NAME (disassembly, c4/gl/glr.asm: shaderPrefix[] = "vs_" "tcs_" "tes_"
// "gs_" "fs_"; strcmp with <prefix>"uniform_buffer" for GL's default uniform storage; <prefix>"tex_"N / "smp_"N / "ubo_"N parsed with
// std::stoul, N = the GL-side slot) and takes the Metal binding from -index. GL-generated AIR carries no argument names: texture/sampler
// N is the AIR location index (card-verified); UBOs use the stage-local offset below.
// M92 CPU corpus: vertex UBO locations start at 18 (0 uniforms, 1 currents, 2..17 attributes); fragment at 2.
// N is the stage-local block ordinal, not glUniformBlockBinding's mutable binding point.
static NSArray *n48glrefl_args(NSDictionary *meta, const char *prefix) {
    Class bufC = NSClassFromString(@"MTLBufferBindingInternal"), texC = NSClassFromString(@"MTLTextureBindingInternal"), anyC = NSClassFromString(@"MTLBindingInternal");
    if (!bufC || !texC || !anyC ||
        ![bufC instancesRespondToSelector:@selector(initWithName:type:access:isActive:locationIndex:arraySize:dataType:pixelFormat:aluType:isConstantBuffer:dataSize:alignment:)] ||
        ![texC instancesRespondToSelector:@selector(initWithName:access:isActive:locationIndex:arraySize:dataType:textureType:isDepthTexture:)] ||
        ![anyC instancesRespondToSelector:@selector(initWithName:type:access:index:active:arrayLength:)]) {
        N48_ONCE("GL reflection: Metal.framework's binding classes are not as dumped; no reflection is returned");
        return nil;
    }
    NSMutableArray *out = [NSMutableArray array];
    NSArray *bs = [meta[@"bindings"] isKindOfClass:[NSArray class]] ? meta[@"bindings"] : @[];
    for (NSDictionary *b in bs) {
        if (![b isKindOfClass:[NSDictionary class]] || ![b[@"metal_index"] respondsToSelector:@selector(unsignedIntegerValue)]) continue;
        NSString *kind = b[@"kind"], *acc = [b[@"access"] isKindOfClass:[NSString class]] ? b[@"access"] : nil;
        const NSUInteger idx = [b[@"metal_index"] unsignedIntegerValue];
        const BOOL active = !(acc && [acc isEqual:@"Unused"]);
        const NSUInteger access = [acc isEqual:@"ReadWrite"] ? MTLArgumentAccessReadWrite : [acc isEqual:@"WriteOnly"] ? MTLArgumentAccessWriteOnly : MTLArgumentAccessReadOnly;
        id a = nil;
        NSDictionary *descriptor = [b[@"descriptor"] isKindOfClass:[NSDictionary class]] ? b[@"descriptor"] : @{};
        const NSUInteger count = MAX((NSUInteger)1, [descriptor[@"count"] unsignedIntegerValue]);
        if ([kind isEqual:@"Buffer"]) {
            if (idx && idx < (!strcmp(prefix, "vs_") ? 18u : 2u)) {
                N48_ONCE("GL reflection: reserved buffer location requires a special-buffer contract; omitted");
                continue;
            }
            const NSUInteger size = [b[@"declared_size"] respondsToSelector:@selector(unsignedIntegerValue)] ? [b[@"declared_size"] unsignedIntegerValue] : 0;
            a = [(MTLBufferBindingInternal *)[bufC alloc] initWithName:(idx == 0 ? [NSString stringWithFormat:@"%suniform_buffer", prefix] : [NSString stringWithFormat:@"%subo_%lu", prefix, (unsigned long)(idx - (!strcmp(prefix, "vs_") ? 18 : 2))]) type:MTLArgumentTypeBuffer access:access isActive:active
                    locationIndex:idx arraySize:count dataType:MTLDataTypeStruct pixelFormat:0 aluType:0 isConstantBuffer:(access == MTLArgumentAccessReadOnly) dataSize:size alignment:16];
        } else if ([kind isEqual:@"Texture"]) {
            NSDictionary *shape = [b[@"texture_shape"] isKindOfClass:[NSDictionary class]] ? b[@"texture_shape"] : @{};
            NSString *comp = [[shape[@"component"] description] lowercaseString] ?: @"float";
            const BOOL depth = [b[@"type_name"] isKindOfClass:[NSString class]] && [b[@"type_name"] containsString:@"depth"];
            const NSUInteger dt = [comp containsString:@"uint"] ? MTLDataTypeUInt : [comp containsString:@"int"] ? MTLDataTypeInt : MTLDataTypeFloat;
            const BOOL wr = [shape[@"writable"] respondsToSelector:@selector(boolValue)] && [shape[@"writable"] boolValue];
            a = [(MTLTextureBindingInternal *)[texC alloc] initWithName:[NSString stringWithFormat:@"%stex_%lu", prefix, (unsigned long)idx] access:(wr ? MTLArgumentAccessReadWrite : MTLArgumentAccessReadOnly)
                    isActive:active locationIndex:idx arraySize:count dataType:dt textureType:n48glrefl_textype(shape) isDepthTexture:depth];
        } else if ([kind isEqual:@"Sampler"]) {
            a = [(MTLBindingInternal *)[anyC alloc] initWithName:[NSString stringWithFormat:@"%ssmp_%lu", prefix, (unsigned long)idx] type:MTLArgumentTypeSampler access:MTLArgumentAccessReadOnly
                    index:idx active:active arrayLength:count];
        }
        if (a) [out addObject:a];
    }
    return out;
}
// metas = @[vertex meta, fragment meta] kept on the pipeline state; nil when nothing can be said.
static MTLRenderPipelineReflection *n48glrefl_make(NSArray *metas) {
    if (metas.count != 2) return nil;
    NSArray *va = n48glrefl_args(metas[0], "vs_"), *fa = n48glrefl_args(metas[1], "fs_");
    if (!va || !fa) return nil;
    N48GLReflection *r = [[N48GLReflection alloc] init];
    if (!r) return nil;
    r->_va = va; r->_fa = fa;
    return r;
}
#endif
