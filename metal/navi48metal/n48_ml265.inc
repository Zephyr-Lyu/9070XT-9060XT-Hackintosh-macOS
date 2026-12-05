/* Metal 265: Metal 4 machine learning (MTL4MachineLearningPipelineState + MTL4MachineLearningCommandEncoder).
 *
 * A machine-learning function lives in an .mtlpackage (manifest.json + library.mpsgraphpackage). -newLibraryWithURL: of the
 * generic _MTLDevice (our superclass chain) already loads it as _MTLMLLibrary, which hands out the package's MPSGraphExecutable.
 * Apple's own pipeline / encoder are generic too (Metal.framework drives MPSGraph); ours are separate classes because the Metal 4
 * compiler, command buffer, argument table and tensors of this bundle are its own. The flow is the one Metal.framework uses:
 *   pipeline:  executable = [library executableWithDeviceSelection:]; input types = package shapes (or the descriptor's
 *              inputDimensions); entry point; -specializeWithDevice:entryPoints:compilationDescriptor:error:; output types.
 *   dispatch:  the argument table's buffer slots 0..inputs-1 are the input tensors, the next ones the output tensors; the job
 *              wraps each tensor's buffer as MPSGraphTensorData and runs the executable.
 * MPSGraph is not linked: its classes are looked up at run time. Kill: /private/tmp/n48m-noml265 (refusals as before 265).
 * Ordering inside a command buffer: see -[N48M4Context submitRecords:completion:] (the job runs between two legacy buffers). */
static BOOL n48ml265_on(void) { static int on = -1; if (on < 0) on = access("/private/tmp/n48m-noml265", F_OK) != 0; return on; }
static Class n48ml265_class(const char *name) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{ (void)dlopen("/System/Library/Frameworks/MetalPerformanceShadersGraph.framework/MetalPerformanceShadersGraph", RTLD_NOW | RTLD_GLOBAL); });
    return objc_getClass(name);
}
#define N48ML_ID0(o, s)          (((id (*)(id, SEL))objc_msgSend)((o), sel_registerName(s)))
#define N48ML_ID1(o, s, a)       (((id (*)(id, SEL, id))objc_msgSend)((o), sel_registerName(s), (a)))
static inline uint32_t n48ml265_type(id shaped) { return ((uint32_t (*)(id, SEL))objc_msgSend)(shaped, sel_registerName("dataType")); }
static inline NSArray *n48ml265_shape(id shaped) { return N48ML_ID0(shaped, "shape"); }
static inline unsigned n48ml265_bits(uint32_t mpsType) { return mpsType & 0xFFFFu; }   // MPSDataType: low 16 bits = element bits

API_AVAILABLE(macos(26.0))
@interface N48ML265Pipeline : NSObject <MTL4MachineLearningPipelineState> {
@public id<MTLDevice> dev; NSString *lbl, *function; id library, executable, graphDevice; NSArray *inputTypes, *outputTypes;
    MTL4MachineLearningPipelineReflection *refl; NSUInteger size; id<MTLCommandQueue> queue;
}
@end
@implementation N48ML265Pipeline
- (NSString *)label { return lbl; }
- (id<MTLDevice>)device { return dev; }
- (MTL4MachineLearningPipelineReflection *)reflection { return refl; }
// The network's intermediates are MPSGraph's own allocations; the heap the application passes to -dispatchNetwork is not used.
// A small non-zero size keeps the application's heap creation valid.
- (NSUInteger)intermediatesHeapSize { return 65536; }
- (NSUInteger)allocatedSize { return size; }
@end

API_AVAILABLE(macos(26.0))
static id n48ml265_fail(NSError **error, NSString *why) { if (error) *error = n48_err(265, why); N48LOG("M265 %s", why.UTF8String); return nil; }

API_AVAILABLE(macos(26.0))
static id n48_ml265_pipeline_create(id<MTLDevice> device, MTL4MachineLearningPipelineDescriptor *d, NSError **error) {
    if (!n48ml265_on()) return n48ml265_fail(error, @"descriptor: machine-learning pipeline compilation is not implemented");
    MTL4FunctionDescriptor *fd = d.machineLearningFunctionDescriptor;
    if (![fd isKindOfClass:[MTL4LibraryFunctionDescriptor class]]) return n48ml265_fail(error, @"M265 the machine-learning function must be a library function descriptor");
    NSString *name = ((MTL4LibraryFunctionDescriptor *)fd).name; id library = ((MTL4LibraryFunctionDescriptor *)fd).library;
    SEL exSel = sel_registerName("executableWithDeviceSelection:");
    if (!name.length || ![library respondsToSelector:exSel] || [(id<MTLLibrary>)library device] != device || ![[(id<MTLLibrary>)library functionNames] containsObject:name])
        return n48ml265_fail(error, @"M265 the function is not a machine-learning function of a package library of this device");
    Class gdc = n48ml265_class("MPSGraphDevice"), stc = n48ml265_class("MPSGraphShapedType"), epc = n48ml265_class("MPSGraphExecutableEntryPoint"), cdc = n48ml265_class("MPSGraphCompilationDescriptor");
    if (!gdc || !stc || !epc || !cdc) return n48ml265_fail(error, @"M265 MetalPerformanceShadersGraph is not available");
    NSInteger selection = [d respondsToSelector:sel_registerName("deviceSelection")] ? ((NSInteger (*)(id, SEL))objc_msgSend)(d, sel_registerName("deviceSelection")) : 0;
    @try {
        id executable = ((id (*)(id, SEL, NSInteger))objc_msgSend)(library, exSel, selection);
        if (!executable && selection) executable = ((id (*)(id, SEL, NSInteger))objc_msgSend)(library, exSel, (NSInteger)0);
        if (!executable) return n48ml265_fail(error, @"M265 the package holds no executable");
        id gd = N48ML_ID1(gdc, "deviceWithMTLDevice:", device);
        id cd = [cdc new]; ((void (*)(id, SEL, BOOL))objc_msgSend)(cd, sel_registerName("setWaitForCompilationCompletion:"), YES);
        NSArray *shapes = N48ML_ID1(executable, "getInputShapesForFunction:", name);
        if (!gd || !cd || ![shapes isKindOfClass:[NSArray class]] || shapes.count > N48M4TABLE_BUFFERS) return n48ml265_fail(error, @"M265 the function's inputs cannot be read");
        NSMutableArray *types = [NSMutableArray array];
        for (NSUInteger i = 0; i < shapes.count; i++) {
            id shaped = shapes[i]; MTLTensorExtents *e = [d inputDimensionsAtBufferIndex:(NSInteger)i];
            if (e) {   // the descriptor's dimensions: innermost first -> MPS shape (outermost first)
                NSMutableArray *shape = [NSMutableArray array]; NSUInteger rank = e.rank;
                for (NSUInteger k = rank; k-- > 0;) [shape addObject:@([e extentAtDimensionIndex:k])];
                shaped = ((id (*)(id, SEL, id, uint32_t))objc_msgSend)([stc alloc], sel_registerName("initWithShape:dataType:"), shape, n48ml265_type(shapes[i]));
            }
            NSArray *shape = shaped ? n48ml265_shape(shaped) : nil;
            if (!shape.count) return n48ml265_fail(error, @"M265 an input has no shape: set inputDimensions for it");
            for (NSNumber *n in shape) if (n.integerValue <= 0) return n48ml265_fail(error, @"M265 an input has a dynamic dimension: set inputDimensions for it");
            [types addObject:shaped];
        }
        id entry = ((id (*)(id, SEL, id, id))objc_msgSend)([epc alloc], sel_registerName("initWithEntryFunctionName:inputTypes:"), name, types);
        NSError *se = nil;
        (void)((BOOL (*)(id, SEL, id, id, id, NSError **))objc_msgSend)(executable, sel_registerName("specializeWithDevice:entryPoints:compilationDescriptor:error:"), gd, @[ entry ], cd, &se);
        if (se) return n48ml265_fail(error, [NSString stringWithFormat:@"M265 the network could not be specialized: %@", se.localizedDescription]);
        NSArray *outs = ((id (*)(id, SEL, id, id, id))objc_msgSend)(executable, sel_registerName("getOutputTypesWithDevice:entryPoint:compilationDescriptor:"), gd, entry, cd);
        if (![outs isKindOfClass:[NSArray class]] || !outs.count || types.count + outs.count > N48M4TABLE_BUFFERS) return n48ml265_fail(error, @"M265 the function's outputs cannot be read");
        N48ML265Pipeline *p = [N48ML265Pipeline new];
        p->dev = device; p->lbl = [d.label copy]; p->function = [name copy]; p->library = library; p->executable = executable; p->graphDevice = gd; p->inputTypes = [types copy]; p->outputTypes = [outs copy];
        if ([executable respondsToSelector:sel_registerName("executableSize")]) p->size = ((NSUInteger (*)(id, SEL))objc_msgSend)(executable, sel_registerName("executableSize"));
        SEL rsel = sel_registerName("initWithExecutable:functionName:inputShapes:outputShapes:");
        if ([MTL4MachineLearningPipelineReflection instancesRespondToSelector:rsel])
            p->refl = ((id (*)(id, SEL, id, id, id, id))objc_msgSend)([MTL4MachineLearningPipelineReflection alloc], rsel, executable, name, types, outs);
        // One queue of this device for every network run (MPSGraph commits its own command buffers to it).
        static const char queueKey;
        @synchronized (device) {
            p->queue = objc_getAssociatedObject(device, &queueKey);
            if (!p->queue) { p->queue = [device newCommandQueue]; objc_setAssociatedObject(device, &queueKey, p->queue, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
        }
        if (!p->queue) return n48ml265_fail(error, @"M265 no command queue for the network");
        N48LOG("M265 machine-learning pipeline '%s': %lu input(s), %lu output(s)", name.UTF8String, (unsigned long)types.count, (unsigned long)outs.count);
        if (error) *error = nil;
        return p;
    } @catch (NSException *x) {
        return n48ml265_fail(error, [NSString stringWithFormat:@"M265 MPSGraph refused the network: %@", x.reason]);
    }
}

// One -dispatchNetworkWithIntermediatesHeap:, frozen at encode time.
API_AVAILABLE(macos(26.0))
@interface N48ML265Job : NSObject { @public N48ML265Pipeline *pipeline; NSArray *inputs, *outputs; id heap; }
- (NSString *)n48Run;   // nil = done; else why not
@end
API_AVAILABLE(macos(26.0))
static id n48ml265_data(N48M104Tensor *t, id shaped, NSString **why) {
    NSArray *shape = n48ml265_shape(shaped); const n48m104_tensor_layout *l = &t->layout;
    if (shape.count != l->rank || n48ml265_bits(n48ml265_type(shaped)) != l->bytes * 8u) { *why = @"M265 a tensor's rank or element type does not match the network"; return nil; }
    for (unsigned i = 0; i < l->rank; i++) {
        if ([shape[l->rank - 1 - i] unsignedLongLongValue] != l->dimensions[i]) { *why = @"M265 a tensor's dimensions do not match the network"; return nil; }
        if (i > 1 && l->strides[i] != l->strides[i - 1] * l->dimensions[i - 1]) { *why = @"M265 a tensor's strides above the rows are not packed"; return nil; }
    }
    if (t->offset) { *why = @"M265 a tensor view with a buffer offset cannot be a network input or output"; return nil; }
    Class tdc = n48ml265_class("MPSGraphTensorData");
    uint64_t full = l->rank > 1 ? l->strides[l->rank - 1] * l->dimensions[l->rank - 1] * l->bytes : l->span;
    if ([(id<MTLBuffer>)t->backing length] < full) { *why = @"M265 a tensor's buffer ends inside its last row's padding: MPSGraph needs rows x row pitch bytes"; return nil; }
    uint64_t packed = l->rank ? l->dimensions[0] * l->bytes : l->bytes, row = l->rank > 1 ? l->strides[1] * l->bytes : packed;
    id data = row == packed
        ? ((id (*)(id, SEL, id, id, uint32_t))objc_msgSend)([tdc alloc], sel_registerName("initWithMTLBuffer:shape:dataType:"), t->backing, shape, n48ml265_type(shaped))
        : ((id (*)(id, SEL, id, id, uint32_t, NSUInteger))objc_msgSend)([tdc alloc], sel_registerName("initWithMTLBuffer:shape:dataType:rowBytes:"), t->backing, shape, n48ml265_type(shaped), (NSUInteger)row);
    if (!data) *why = @"M265 MPSGraph did not take a tensor's buffer";
    return data;
}
@implementation N48ML265Job
- (NSString *)n48Run {
    NSString *why = nil; NSMutableArray *in = [NSMutableArray array], *out = [NSMutableArray array];
    @try {
        for (NSUInteger i = 0; i < inputs.count; i++) { id data = n48ml265_data(inputs[i], pipeline->inputTypes[i], &why); if (!data) return why; [in addObject:data]; }
        for (NSUInteger i = 0; i < outputs.count; i++) { id data = n48ml265_data(outputs[i], pipeline->outputTypes[i], &why); if (!data) return why; [out addObject:data]; }
        id x = [n48ml265_class("MPSGraphExecutableExecutionDescriptor") new];
        ((void (*)(id, SEL, BOOL))objc_msgSend)(x, sel_registerName("setWaitUntilCompleted:"), YES);
        if ([x respondsToSelector:sel_registerName("setEntryFunctionName:")]) (void)N48ML_ID1(x, "setEntryFunctionName:", pipeline->function);
        NSArray *done = ((id (*)(id, SEL, id, id, id, id))objc_msgSend)(pipeline->executable, sel_registerName("runWithMTLCommandQueue:inputsArray:resultsArray:executionDescriptor:"), pipeline->queue, in, out, x);
        return done.count == outputs.count ? nil : @"M265 the network returned no results";
    } @catch (NSException *x) {
        return [NSString stringWithFormat:@"M265 MPSGraph failed the network run: %@", x.reason];
    }
}
@end
