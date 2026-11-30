/* Metal 60: included once, after existing classes. No hardware mesh extension. */
#include "n48_mesh.h"
static char n48mesh_function_key, n48mesh_pipeline_key, n48mesh_encoder_key;
@interface N48MeshFunction : NSObject
@property(nonatomic,strong) NSString *name;
@property(nonatomic,strong) id device;
@property(nonatomic) MTLFunctionType functionType;
@end
@implementation N48MeshFunction
- (MTLPatchType)patchType { return MTLPatchTypeNone; }
- (NSInteger)patchControlPointCount { return 0; }
- (NSArray *)vertexAttributes { return nil; }
- (NSArray *)stageInputAttributes { return nil; }
- (NSDictionary *)functionConstantsDictionary { return @{}; }
@end
@interface N48MeshPipeline : NSObject {
@public n48mesh_layout layout; N48ComputePipelineState *mesh, *object;
NSUInteger maxMesh, maxObject; BOOL meshMultiple, objectMultiple;
}
@end
@implementation N48MeshPipeline @end
@interface N48MeshBindings : NSObject {
@public N48StageState stages[2]; BOOL drawing;
}
@end
@implementation N48MeshBindings @end
static NSData *n48_mesh_spv(id fn, NSString **name, NSDictionary **meta) {
    if (![fn isKindOfClass:[N48MeshFunction class]]) return nil;
    NSDictionary *d=objc_getAssociatedObject(fn,&n48mesh_function_key);
    if(name) *name=[fn name]; if(meta) *meta=d[@"meta"]; return d[@"spv"];
}
static BOOL n48_mesh_draw_allowed(id encoder,id pipeline) {
    if(!objc_getAssociatedObject(pipeline,&n48mesh_pipeline_key)) return YES;
    N48MeshBindings *b=objc_getAssociatedObject(encoder,&n48mesh_encoder_key);
    return b && b->drawing;
}
static id n48_mesh_function(id dev,NSString *name,NSData *blob,NSDictionary *stage,MTLFunctionType type) {
    uint64_t off=[stage[@"offset"] unsignedLongLongValue],len=[stage[@"length"] unsignedLongLongValue];
    if(!n48mesh_range(off,len,blob.length) || !len || (off|len)&3) return nil;
    N48MeshFunction *f=[N48MeshFunction new]; f.name=name; f.device=dev; f.functionType=type;
    NSData *spv=[blob subdataWithRange:NSMakeRange(off,len)]; char why[200];
    if(!n48_spv_valid(spv.bytes,spv.length,why,sizeof why)) return nil;
    objc_setAssociatedObject(f,&n48mesh_function_key,@{@"spv":spv,@"meta":stage[@"meta"]},OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return f;
}
static NSString *n48_mesh_air(id fn,NSError **error) {
    SEL sel=sel_registerName("bitcodeData");
    NSData *bc=[fn respondsToSelector:sel]?((id(*)(id,SEL))objc_msgSend)(fn,sel):nil;
    if(![bc isKindOfClass:[NSData class]] || !n48x_air_size_ok(bc.length)) { if(error)*error=n48_err(N48MESH_ERROR,@"Metal 60: function has no usable AIR"); return nil; }
    static n48x_reader reader; static dispatch_once_t once; static int ready; static char reason[256];
    dispatch_once(&once,^{ ready=n48x_reader_load(&reader,N48X_GPUC_BASE,NULL,reason,sizeof reason)==0; });
    if(!ready) { if(error)*error=n48_err(N48MESH_ERROR,[NSString stringWithUTF8String:reason]); return nil; }
    char *text=NULL,why[256]=""; size_t len=0;
    if(n48x_reader_print(&reader,bc.bytes,bc.length,&text,&len,why,sizeof why) || len>N48X_MAX_LL) {
        free(text); if(error)*error=n48_err(N48MESH_ERROR,[NSString stringWithUTF8String:why]); return nil;
    }
    NSString *s=[[NSString alloc] initWithBytes:text length:len encoding:NSUTF8StringEncoding]; free(text);
    if(!s && error)*error=n48_err(N48MESH_ERROR,@"Metal 60: invalid AIR text"); return s;
}
// Compilation runs on a dedicated 8 MiB pthread; native translation can exceed
// an application caller's stack. The join is deliberate; no timeout leaves work alive.
typedef struct { const void *request; size_t length; uint8_t *blob,*meta; size_t blobLen,metaLen; int rc; char why[512]; } N48MeshJob;
static n48x_xlib n48mesh_xlib;
static int (*n48mesh_translate)(const uint8_t *,size_t,uint8_t **,size_t *,uint8_t **,size_t *,char *,size_t);
static void *n48_mesh_worker(void *opaque) {
    N48MeshJob *j=opaque;
    j->rc=n48mesh_translate(j->request,j->length,&j->blob,&j->blobLen,&j->meta,&j->metaLen,j->why,sizeof j->why);
    return NULL;
}
static NSDictionary *n48_mesh_package(NSDictionary *request,NSData **blob,NSError **error) {
    static dispatch_once_t once; static char why[512];
    dispatch_once(&once,^{
        if(!n48x_xlib_load(&n48mesh_xlib,n48x_xlib_path().fileSystemRepresentation,why,sizeof why))
            *(void **)&n48mesh_translate=dlsym(n48mesh_xlib.h,"n48x_translate_mesh_v1");
    });
    if(!n48mesh_translate) { if(error)*error=n48_err(N48MESH_ERROR,@"Metal 60: translator lacks n48x_translate_mesh_v1"); return nil; }
    NSData *req=[NSJSONSerialization dataWithJSONObject:request options:0 error:error]; if(!req) return nil;
    N48MeshJob job={.request=req.bytes,.length=req.length}; pthread_t thread; pthread_attr_t attr;
    pthread_attr_init(&attr); int rc=pthread_attr_setstacksize(&attr,8u*1024u*1024u);
    if(!rc) rc=pthread_create(&thread,&attr,n48_mesh_worker,&job); pthread_attr_destroy(&attr);
    if(rc) { if(error)*error=n48_err(N48MESH_ERROR,@"Metal 60: translator worker creation failed"); return nil; }
    pthread_join(thread,NULL);
    NSDictionary *meta=nil;
    if(!job.rc) {
        *blob=[NSData dataWithBytes:job.blob length:job.blobLen];
        meta=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:job.meta length:job.metaLen] options:0 error:error];
    } else if(error)*error=n48_err(N48MESH_ERROR,[NSString stringWithUTF8String:job.why]);
    n48mesh_xlib.freep(job.blob,job.blobLen); n48mesh_xlib.freep(job.meta,job.metaLen);
    return meta;
}
typedef id (*N48MeshLegacyFactory)(struct objc_super *, SEL, id, MTLPipelineOption, MTLAutoreleasedRenderPipelineReflection *, NSError **) NS_RETURNS_RETAINED;
static NSUInteger n48_mesh_legacy_limit(id obj,SEL selector) {
    struct objc_super sup={obj,class_getSuperclass([N48RenderPipelineState class])};
    return ((NSUInteger (*)(struct objc_super *,SEL))objc_msgSendSuper)(&sup,selector);
}
@implementation Navi48Device (Metal60Mesh)
- (id)newRenderPipelineStateWithMeshDescriptor:(MTLMeshRenderPipelineDescriptor *)d options:(MTLPipelineOption)options reflection:(MTLAutoreleasedRenderPipelineReflection *)reflection error:(NSError **)error API_AVAILABLE(macos(13.0)) {
    if (error) *error = nil;   // Metal 194: cleared on success, as Metal does

    if(n48_m3_status()!=N48M3_ENABLED) {
        struct objc_super sup={self,class_getSuperclass([Navi48Device class])};
        return ((N48MeshLegacyFactory)objc_msgSendSuper)(&sup,_cmd,d,options,reflection,error);
    }
    if(reflection) *reflection=nil;
#define N48_MESH_REFUSE(reason) do { if(error)*error=n48_err(N48MESH_ERROR,(reason)); return nil; } while(0)
    if(!n48x_active()) N48_MESH_REFUSE(@"Metal 60: in-process translation is unavailable");
    if(![d isKindOfClass:[MTLMeshRenderPipelineDescriptor class]] || !d.meshFunction || !d.fragmentFunction) N48_MESH_REFUSE(@"Metal 60: mesh and fragment functions required");
    if ((options & MTLPipelineOptionFailOnBinaryArchiveMiss) && !n48ar_check(self,d,options,error)) return nil;
    options &= ~MTLPipelineOptionFailOnBinaryArchiveMiss;
    if(options) N48_MESH_REFUSE(@"Metal 60: mesh pipeline reflection/options are not implemented");
    if(!d.rasterizationEnabled || d.maxVertexAmplificationCount>1 || d.rasterSampleCount!=1 || d.alphaToOneEnabled) N48_MESH_REFUSE(@"Metal 60: requires rasterization, one sample, one amplification, no alpha-to-one or ICB");
    // M77: CPU ICB replay calls the same mesh lowering as a direct draw.
    for(id f in @[d.meshFunction,d.fragmentFunction,d.objectFunction ?: d.meshFunction]) if([f device]!=self) N48_MESH_REFUSE(@"Metal 60: foreign function");
    if(!n48_radv_open(error)) return nil;
    N48_RSC_SCOPE(1); // fragment translation and lookup use the same single-sample cache key
    NSString *ml=n48_mesh_air(d.meshFunction,error),*ol=d.objectFunction?n48_mesh_air(d.objectFunction,error):nil;
    NSString *fl=n48_mesh_air(d.fragmentFunction,error);
    if(!ml || !fl || (d.objectFunction && !ol)) return nil;
    if([fl containsString:@"air.primitive_id"] || [fl containsString:@"air.barycentric_coord"]) N48_MESH_REFUSE(@"Metal 60: fragment primitive_id/barycentrics not supported");
    NSUInteger cap=d.maxTotalThreadgroupsPerMeshGrid ?: N48MESH_MAX_GROUPS;
    NSUInteger mm=d.maxTotalThreadsPerMeshThreadgroup ?: MIN(N48MESH_MAX_THREADS,N48R.lim.maxComputeWorkGroupInvocations);
    NSUInteger mo=d.maxTotalThreadsPerObjectThreadgroup ?: MIN(N48MESH_MAX_THREADS,N48R.lim.maxComputeWorkGroupInvocations);
    if(!cap || cap>N48MESH_MAX_GROUPS || mm>N48MESH_MAX_THREADS || mo>N48MESH_MAX_THREADS || mm>N48R.lim.maxComputeWorkGroupInvocations || mo>N48R.lim.maxComputeWorkGroupInvocations) N48_MESH_REFUSE(@"Metal 60: mesh descriptor exceeds compute limits");
    if (@available(macOS 14.0, *)) {
        for(MTLLinkedFunctions *lk in @[d.objectLinkedFunctions,d.meshLinkedFunctions,d.fragmentLinkedFunctions])
            if(lk.functions.count || lk.privateFunctions.count || lk.groups.count) N48_MESH_REFUSE(@"Metal 60: mesh pipeline linked functions unsupported");
    }
    if (@available(macOS 15.0, *)) { if(d.binaryArchives.count) N48_MESH_REFUSE(@"Metal 60: mesh binary archives unsupported"); }
    if (@available(macOS 26.0, *)) {
        MTLSize a=d.requiredThreadsPerMeshThreadgroup,b=d.requiredThreadsPerObjectThreadgroup;
        if(a.width || a.height || a.depth || b.width || b.height || b.depth) N48_MESH_REFUSE(@"Metal 60: requiredThreadsPerThreadgroup unsupported");
    }
    NSMutableDictionary *req=[@{@"mesh_ll":ml,@"mesh_entry":[d.meshFunction name],
        @"max_mesh_groups":@(d.maxTotalThreadgroupsPerMeshGrid),@"max_mesh_threads":@(d.maxTotalThreadsPerMeshThreadgroup),
        @"max_object_threads":@(d.maxTotalThreadsPerObjectThreadgroup),@"payload_length":@(d.payloadMemoryLength)} mutableCopy];
    if(ol) { req[@"object_ll"]=ol; req[@"object_entry"]=[d.objectFunction name]; }
    NSData *blob=nil; NSDictionary *pack=n48_mesh_package(req,&blob,error); if(!pack) return nil;
    NSDictionary *l=pack[@"layout"],*st=pack[@"stages"];
    cap=[l[@"max_mesh_groups"] unsignedIntegerValue]; mm=[l[@"max_mesh_threads"] unsignedIntegerValue]; mo=[l[@"max_object_threads"] unsignedIntegerValue];
    if(mm>N48R.lim.maxComputeWorkGroupInvocations || (ol && mo>N48R.lim.maxComputeWorkGroupInvocations)) N48_MESH_REFUSE(@"Metal 60: authored thread ceiling exceeds device limit");
    for(NSString *stage in @[@"mesh",@"object"]) if(st[stage]) {
        NSNumber *bound=st[stage][@"workgroup_bytes_bound"];
        if(![bound isKindOfClass:[NSNumber class]] || bound.unsignedLongLongValue>N48R.lim.maxComputeSharedMemorySize)
            N48_MESH_REFUSE(@"Metal 60: Workgroup storage bound exceeds device limit");
    }
    N48MeshPipeline *mp=[N48MeshPipeline new];
    mp->layout=(n48mesh_layout){[l[@"nv"] unsignedIntValue],[l[@"np"] unsignedIntValue],[l[@"k"] unsignedIntValue],[l[@"vs"] unsignedIntValue],[l[@"ps"] unsignedIntValue],[l[@"idx_off"] unsignedIntValue],[l[@"block"] unsignedIntValue],[l[@"record_stride"] unsignedIntValue],(uint32_t)cap,ol!=nil};
    if([pack[@"version"] intValue]!=1 || !n48mesh_layout_ok(&mp->layout)) N48_MESH_REFUSE(@"Metal 60: invalid translator mesh layout");
    if((mp->layout.vs+mp->layout.ps)/4>N48R.lim.maxVertexOutputComponents) N48_MESH_REFUSE(@"Metal 60: generated vertex output exceeds device component limit");
    mp->maxMesh=mm; mp->maxObject=ol?mo:0; mp->meshMultiple=d.meshThreadgroupSizeIsMultipleOfThreadExecutionWidth; mp->objectMultiple=d.objectThreadgroupSizeIsMultipleOfThreadExecutionWidth;
    id mf=n48_mesh_function(self,[d.meshFunction name],blob,st[@"mesh"],MTLFunctionTypeKernel);
    id vf=n48_mesh_function(self,@"m2v_mesh_vs",blob,st[@"vertex"],MTLFunctionTypeVertex);
    if(!mf || !vf) N48_MESH_REFUSE(@"Metal 60: malformed translated mesh stages");
    mp->mesh=[[N48ComputePipelineState alloc] initWithDevice:self function:mf error:error]; if(!mp->mesh) return nil;
    if(ol) { id of=n48_mesh_function(self,[d.objectFunction name],blob,st[@"object"],MTLFunctionTypeKernel);
        if(!of) N48_MESH_REFUSE(@"Metal 60: malformed translated object stage");
        mp->object=[[N48ComputePipelineState alloc] initWithDevice:self function:of error:error]; if(!mp->object) return nil; }
    // Translate the application fragment using the ordinary path, preserving heap and embedded metadata.
    if(!n48x_translate_fn(d.fragmentFunction,"fragment",n48_now()+(uint64_t)N48G_SYNC_WAIT_MS*1000000ull)) N48_MESH_REFUSE(@"Metal 60: fragment translation refused");
    MTLRenderPipelineDescriptor *rd=[MTLRenderPipelineDescriptor new]; if(d.label) rd.label=d.label; /* reviewer: Metal asserts on a nil label (card probe, Metal 61) */ rd.vertexFunction=vf; rd.fragmentFunction=d.fragmentFunction;
    rd.rasterSampleCount=1; rd.alphaToCoverageEnabled=d.alphaToCoverageEnabled; rd.alphaToOneEnabled=d.alphaToOneEnabled;
    rd.depthAttachmentPixelFormat=d.depthAttachmentPixelFormat; rd.stencilAttachmentPixelFormat=d.stencilAttachmentPixelFormat;
    for(NSUInteger i=0;i<8;i++) rd.colorAttachments[i]=[d.colorAttachments[i] copy];
    N48RenderPipelineState *p=[[N48RenderPipelineState alloc] initWithDevice:self descriptor:rd noFallback:YES error:error];
    if(p) objc_setAssociatedObject(p,&n48mesh_pipeline_key,mp,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return p;
#undef N48_MESH_REFUSE
}
- (void)newRenderPipelineStateWithMeshDescriptor:(MTLMeshRenderPipelineDescriptor *)d options:(MTLPipelineOption)o completionHandler:(MTLNewRenderPipelineStateWithReflectionCompletionHandler)handler API_AVAILABLE(macos(13.0)) {
    if(n48_m3_status()!=N48M3_ENABLED) {
        struct objc_super sup={self,class_getSuperclass([Navi48Device class])};
        ((void (*)(struct objc_super *,SEL,id,MTLPipelineOption,MTLNewRenderPipelineStateWithReflectionCompletionHandler))objc_msgSendSuper)(&sup,_cmd,d,o,handler); return;
    }
    NSError *e=nil; MTLRenderPipelineReflection *r=nil;
    id p=[self newRenderPipelineStateWithMeshDescriptor:d options:o reflection:&r error:&e]; if(handler)handler(p,r,e);
}
- (BOOL)supportsMeshShaders {
    if(n48_m3_status()==N48M3_ENABLED) return YES;
    struct objc_super sup={self,class_getSuperclass([Navi48Device class])};
    return ((BOOL (*)(struct objc_super *,SEL))objc_msgSendSuper)(&sup,_cmd);
}
- (BOOL)supportsObjectShaders {
    if(n48_m3_status()==N48M3_ENABLED) return YES;
    struct objc_super sup={self,class_getSuperclass([Navi48Device class])};
    return ((BOOL (*)(struct objc_super *,SEL))objc_msgSendSuper)(&sup,_cmd);
}
@end
@implementation N48RenderPipelineState (Metal60Mesh)
- (NSUInteger)maxTotalThreadsPerMeshThreadgroup { if(n48_m3_status()!=N48M3_ENABLED) return n48_mesh_legacy_limit(self,_cmd); N48MeshPipeline *m=objc_getAssociatedObject(self,&n48mesh_pipeline_key); return m?m->maxMesh:0; }
- (NSUInteger)maxTotalThreadsPerObjectThreadgroup { if(n48_m3_status()!=N48M3_ENABLED) return n48_mesh_legacy_limit(self,_cmd); N48MeshPipeline *m=objc_getAssociatedObject(self,&n48mesh_pipeline_key); return m?m->maxObject:0; }
- (NSUInteger)meshThreadExecutionWidth { if(n48_m3_status()!=N48M3_ENABLED) return n48_mesh_legacy_limit(self,_cmd); return objc_getAssociatedObject(self,&n48mesh_pipeline_key)?32:0; }
- (NSUInteger)objectThreadExecutionWidth { if(n48_m3_status()!=N48M3_ENABLED) return n48_mesh_legacy_limit(self,_cmd); N48MeshPipeline *m=objc_getAssociatedObject(self,&n48mesh_pipeline_key); return m && m->object?32:0; }
- (NSUInteger)maxTotalThreadgroupsPerMeshGrid { if(n48_m3_status()!=N48M3_ENABLED) return n48_mesh_legacy_limit(self,_cmd); N48MeshPipeline *m=objc_getAssociatedObject(self,&n48mesh_pipeline_key); return m?m->layout.cap:0; }
@end
// A private adapter reuses the full existing compute resource/heap/dispatch path.
// It never registers a new public encoder with the command buffer.
@implementation N48ComputeEncoder (Metal60Mesh)
- (void)n48MeshRun:(N48ComputePipelineState *)p state:(N48StageState *)s uses:(NSMapTable *)uses grid:(MTLSize)g local:(MTLSize)t exact:(BOOL)exact {
    _pso=p; _st=*s; _m3Uses=uses; _m3Dirty=YES;
    [self n48Dispatch:g tpt:t exactThreads:exact];
}
@end
// Off-path API dispatch is precisely the previous superclass lookup, with the
// original scalar/struct/block ABI. No newly silent setters or draw behavior.
#define N48MESH_LEGACY_VOID(TYPE, ...) do { if(n48_m3_status()!=N48M3_ENABLED) { \
    struct objc_super sup={self,class_getSuperclass([N48RenderEncoder class])}; \
    ((TYPE)objc_msgSendSuper)(&sup,_cmd,__VA_ARGS__); return; } } while(0)
@implementation N48RenderEncoder (Metal60Mesh)
- (N48MeshBindings *)n48MeshBindings {
    if(n48_m3_status()!=N48M3_ENABLED) return nil;
    N48MeshBindings *b=objc_getAssociatedObject(self,&n48mesh_encoder_key);
    if(!b) { b=[N48MeshBindings new]; objc_setAssociatedObject(self,&n48mesh_encoder_key,b,OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
    return b;
}
- (BOOL)n48MeshRange:(NSRange)r limit:(NSUInteger)limit {
    if(n48_m3_status()!=N48M3_ENABLED) return NO;
    if(_ended || !n48mesh_range(r.location,r.length,limit)) { [_cb n48Fail:@"Metal 60: binding range or encoder state invalid"]; return NO; } return YES;
}
- (void)n48MeshBuffer:(id)b offset:(NSUInteger)o index:(NSUInteger)i object:(BOOL)object {
    if(![self n48MeshRange:NSMakeRange(i,1) limit:29]) return;
    if(b && (![b isKindOfClass:[N48Buffer class]] || [b device]!=[_cb device] || o>[b length])) { [_cb n48Fail:@"Metal 60: invalid mesh/object buffer"]; return; }
    [self n48MeshBindings]->stages[object].buf[i]=(N48BufSlot){b,o}; [_cb n48Retain:b];
}
- (void)n48MeshTexture:(id)t index:(NSUInteger)i object:(BOOL)object {
    if(![self n48MeshRange:NSMakeRange(i,1) limit:128]) return;
    if(t && (![t isKindOfClass:[N48Texture class]] || [t device]!=[_cb device])) { [_cb n48Fail:@"Metal 60: invalid mesh/object texture"]; return; }
    [self n48MeshBindings]->stages[object].tex[i]=t; [_cb n48Retain:t];
}
- (void)n48MeshSampler:(id)s index:(NSUInteger)i object:(BOOL)object {
    if(![self n48MeshRange:NSMakeRange(i,1) limit:16]) return;
    if(s && (![s isKindOfClass:[N48SamplerState class]] || [s device]!=[_cb device])) { [_cb n48Fail:@"Metal 60: invalid mesh/object sampler"]; return; }
    [self n48MeshBindings]->stages[object].smp[i]=s; [_cb n48Retain:s];
}

- (void)setMeshBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, NSUInteger, NSUInteger), b, o, i); [self n48MeshBuffer:b offset:o index:i object:NO]; }
- (void)setMeshBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, NSUInteger, NSUInteger), o, i);
    if(![self n48MeshRange:NSMakeRange(i,1) limit:29]) return;
    N48BufSlot slot=[self n48MeshBindings]->stages[NO].buf[i];
    if(!slot.b) { [_cb n48Fail:@"Metal 60: offset without a buffer"]; return; }
    [self n48MeshBuffer:slot.b offset:o index:i object:NO];
}
- (void)setMeshBuffers:(const id __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, const NSUInteger *, NSRange), b, o, r);
    if(![self n48MeshRange:r limit:29]) return;
    if(r.length && (!b || !o)) { [_cb n48Fail:@"Metal 60: null buffer array"]; return; }
    for(NSUInteger k=0;k<r.length;k++) [self n48MeshBuffer:b[k] offset:o[k] index:r.location+k object:NO];
}
- (void)setMeshBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const void *, NSUInteger, NSUInteger), p, n, i);
    if(![self n48MeshRange:NSMakeRange(i,1) limit:29]) return;
    if(!p || !n || n>4096) { [_cb n48Fail:@"Metal 60: setBytes requires 1..4096 bytes"]; return; }
    N48Buffer *b=nil; NSUInteger off=0;
    if([_cb n48Bytes:p length:n buffer:&b offset:&off]) [self n48MeshBuffer:b offset:off index:i object:NO];
}
- (void)setMeshTexture:(id)t atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, NSUInteger), t, i); [self n48MeshTexture:t index:i object:NO]; }
- (void)setMeshTextures:(const id __unsafe_unretained *)t withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, NSRange), t, r);
    if(![self n48MeshRange:r limit:128]) return;
    if(r.length && !t) { [_cb n48Fail:@"Metal 60: null texture array"]; return; }
    for(NSUInteger k=0;k<r.length;k++) [self n48MeshTexture:t[k] index:r.location+k object:NO];
}
- (void)setMeshSamplerState:(id)s atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, NSUInteger), s, i); [self n48MeshSampler:s index:i object:NO]; }
- (void)setMeshSamplerStates:(const id __unsafe_unretained *)s withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, NSRange), s, r);
    if(![self n48MeshRange:r limit:16]) return;
    if(r.length && !s) { [_cb n48Fail:@"Metal 60: null sampler array"]; return; }
    for(NSUInteger k=0;k<r.length;k++) [self n48MeshSampler:s[k] index:r.location+k object:NO];
}
- (void)setMeshSamplerState:(id)s lodMinClamp:(float)a lodMaxClamp:(float)b atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, float, float, NSUInteger), s, a, b, i);
    (void)s; (void)a; (void)b; (void)i;
    if(n48_m3_status()==N48M3_ENABLED) [_cb n48Fail:@"Metal 60: per-binding sampler LOD clamps unsupported; use sampler descriptor"]; 
}
- (void)setMeshSamplerStates:(const id __unsafe_unretained *)s lodMinClamps:(const float *)a lodMaxClamps:(const float *)b withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, const float *, const float *, NSRange), s, a, b, r);
    (void)s; (void)a; (void)b; (void)r;
    if(n48_m3_status()==N48M3_ENABLED) [_cb n48Fail:@"Metal 60: per-binding sampler LOD clamps unsupported; use sampler descriptor"];
}

- (void)setObjectBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, NSUInteger, NSUInteger), b, o, i); [self n48MeshBuffer:b offset:o index:i object:YES]; }
- (void)setObjectBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, NSUInteger, NSUInteger), o, i);
    if(![self n48MeshRange:NSMakeRange(i,1) limit:29]) return;
    N48BufSlot slot=[self n48MeshBindings]->stages[YES].buf[i];
    if(!slot.b) { [_cb n48Fail:@"Metal 60: offset without a buffer"]; return; }
    [self n48MeshBuffer:slot.b offset:o index:i object:YES];
}
- (void)setObjectBuffers:(const id __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, const NSUInteger *, NSRange), b, o, r);
    if(![self n48MeshRange:r limit:29]) return;
    if(r.length && (!b || !o)) { [_cb n48Fail:@"Metal 60: null buffer array"]; return; }
    for(NSUInteger k=0;k<r.length;k++) [self n48MeshBuffer:b[k] offset:o[k] index:r.location+k object:YES];
}
- (void)setObjectBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const void *, NSUInteger, NSUInteger), p, n, i);
    if(![self n48MeshRange:NSMakeRange(i,1) limit:29]) return;
    if(!p || !n || n>4096) { [_cb n48Fail:@"Metal 60: setBytes requires 1..4096 bytes"]; return; }
    N48Buffer *b=nil; NSUInteger off=0;
    if([_cb n48Bytes:p length:n buffer:&b offset:&off]) [self n48MeshBuffer:b offset:off index:i object:YES];
}
- (void)setObjectTexture:(id)t atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, NSUInteger), t, i); [self n48MeshTexture:t index:i object:YES]; }
- (void)setObjectTextures:(const id __unsafe_unretained *)t withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, NSRange), t, r);
    if(![self n48MeshRange:r limit:128]) return;
    if(r.length && !t) { [_cb n48Fail:@"Metal 60: null texture array"]; return; }
    for(NSUInteger k=0;k<r.length;k++) [self n48MeshTexture:t[k] index:r.location+k object:YES];
}
- (void)setObjectSamplerState:(id)s atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, NSUInteger), s, i); [self n48MeshSampler:s index:i object:YES]; }
- (void)setObjectSamplerStates:(const id __unsafe_unretained *)s withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, NSRange), s, r);
    if(![self n48MeshRange:r limit:16]) return;
    if(r.length && !s) { [_cb n48Fail:@"Metal 60: null sampler array"]; return; }
    for(NSUInteger k=0;k<r.length;k++) [self n48MeshSampler:s[k] index:r.location+k object:YES];
}
- (void)setObjectSamplerState:(id)s lodMinClamp:(float)a lodMaxClamp:(float)b atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, float, float, NSUInteger), s, a, b, i);
    (void)s; (void)a; (void)b; (void)i;
    if(n48_m3_status()==N48M3_ENABLED) [_cb n48Fail:@"Metal 60: per-binding sampler LOD clamps unsupported; use sampler descriptor"]; 
}
- (void)setObjectSamplerStates:(const id __unsafe_unretained *)s lodMinClamps:(const float *)a lodMaxClamps:(const float *)b withRange:(NSRange)r { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, const id __unsafe_unretained *, const float *, const float *, NSRange), s, a, b, r);
    (void)s; (void)a; (void)b; (void)r;
    if(n48_m3_status()==N48M3_ENABLED) [_cb n48Fail:@"Metal 60: per-binding sampler LOD clamps unsupported; use sampler descriptor"];
}
- (void)setObjectThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, NSUInteger, NSUInteger), n, i);
    (void)n; (void)i; if(n48_m3_status()==N48M3_ENABLED) [_cb n48Fail:@"Metal 60: dynamic object threadgroup memory unsupported"];
}
- (BOOL)n48MeshCheckTextures:(N48ComputePipelineState *)p state:(N48StageState *)s {
    if(![_cb n48ResolveEmbedded:[p pb] count:[p npb] state:s]) return NO;
    __block BOOL ok=YES;
    void (^check)(N48Texture *)=^(N48Texture *t) {
        for(uint32_t a=0;a<self->_na+self->_nd;a++) if([t n48Base]==[self->_tex[a] n48Base]) ok=NO;
    };
    n48_each_tex([p pb],[p npb],s,[_cb device],^(N48Texture *t,VkImageLayout l){ (void)l; check(t); });
    for(id r in _m3Uses) if([r isKindOfClass:[N48Texture class]]) check(r);
    if(!ok) [_cb n48Fail:@"Metal 60: mesh/object texture aliases render attachment"]; return ok;
}
- (void)n48MeshDraw:(MTLSize)grid objectLocal:(MTLSize)ot meshLocal:(MTLSize)mt exact:(BOOL)exact {
    if(n48_m3_status()!=N48M3_ENABLED) return;
    if(_ended) { [_cb n48Fail:@"Metal 60: mesh draw after endEncoding"]; return; }
    if([_cb n48Error]) return;
    N48MeshPipeline *p=objc_getAssociatedObject(_pso,&n48mesh_pipeline_key);
    if(!p) { [_cb n48Fail:@"Metal 60: mesh draw requires mesh pipeline"]; return; }
    uint64_t m[3]={mt.width,mt.height,mt.depth},o[3]={ot.width,ot.height,ot.depth},g[3]={grid.width,grid.height,grid.depth};
    const VkPhysicalDeviceLimits *lim=&N48R.lim;
    if(!n48mesh_local(m,lim->maxComputeWorkGroupSize,lim->maxComputeWorkGroupInvocations,(uint32_t)p->maxMesh) ||
       (p->object && !n48mesh_local(o,lim->maxComputeWorkGroupSize,lim->maxComputeWorkGroupInvocations,(uint32_t)p->maxObject)) ||
       (p->meshMultiple && (mt.width*mt.height*mt.depth)%32) || (p->object && p->objectMultiple && (ot.width*ot.height*ot.depth)%32)) {
        [_cb n48Fail:@"Metal 60: threads per group outside pipeline/device limits"]; return;
    }
    n48mesh_plan plan;
    if(!n48mesh_plan_draw(&p->layout,g,p->object?o:m,exact,lim->maxComputeWorkGroupCount,lim->maxStorageBufferRange,&plan)) {
        [_cb n48Fail:@"Metal 60: mesh grid/output exceeds dispatch, 32-bit addressing or 128 MiB limits"]; return;
    }
    if(!plan.count) return;
    N48MeshBindings *b=[self n48MeshBindings];
    if(![self n48MeshCheckTextures:p->mesh state:&b->stages[0]] || (p->object && ![self n48MeshCheckTextures:p->object state:&b->stages[1]])) return;
    NSError *error=nil;
    N48Buffer *out=[[N48Buffer alloc] initWithDevice:[_cb device] length:(NSUInteger)plan.bytes options:MTLResourceStorageModeShared error:&error];
    if(!out || ![out contents]) { [_cb n48Fail:error.localizedDescription ?: @"Metal 60: output buffer allocation failed"]; return; }
    [_cb n48Retain:out];
    memset([out contents],0,(size_t)plan.bytes);
    if(p->object) { uint32_t *h=[out contents]; h[1]=plan.count; h[2]=1; h[5]=plan.count; }
    [out didModifyRange:NSMakeRange(0,(NSUInteger)plan.bytes)];
    // All compute and visibility operations occur outside the Vulkan render pass.
    if(_inPass) [self n48EndPass];
    n48_full_barrier([_cb vk]);
    N48ComputeEncoder *compute=[[N48ComputeEncoder alloc] initWithCommandBuffer:_cb compute:0];
    if(!compute) { [_cb n48Fail:@"Metal 60: compute adapter allocation failed"]; return; }
    // Reviewer (card probe, Metal 62): Metal asserts when an encoder object is released without endEncoding, and creating the private
    // adapter made IT the command buffer's current encoder. End it on every path and hand the command buffer back to this render encoder.
#define N48MESH_END_COMPUTE do { [compute endEncoding]; [(_MTLCommandBuffer *)_cb setCurrentCommandEncoder:self]; } while(0)
    N48StageState mesh=b->stages[0],object=b->stages[1];
    mesh.buf[30]=(N48BufSlot){out,0}; mesh.buf[29]=(N48BufSlot){out,0};
    object.buf[30]=(N48BufSlot){out,0}; object.buf[29]=(N48BufSlot){out,0};
    if(p->object) {
        [compute n48MeshRun:p->object state:&object uses:_m3Uses grid:grid local:ot exact:exact];
        if([_cb n48Error]) { N48MESH_END_COMPUTE; return; }
        [compute n48MeshRun:p->mesh state:&mesh uses:_m3Uses grid:MTLSizeMake(p->layout.cap,plan.count,1) local:mt exact:NO];
    } else {
        MTLSize groups=MTLSizeMake(plan.groups[0],plan.groups[1],plan.groups[2]);
        [compute n48MeshRun:p->mesh state:&mesh uses:_m3Uses grid:groups local:mt exact:NO];
    }
    N48MESH_END_COMPUTE;
#undef N48MESH_END_COMPUTE
    if([_cb n48Error]) return;
    n48_full_barrier([_cb vk]);
    N48BufSlot saved=_sv.buf[30]; _sv.buf[30]=(N48BufSlot){out,0};
    b->drawing=YES; _dvc=plan.vertices;
    if([self n48PrepareDraw:VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST]) vkCmdDraw([_cb vk],plan.vertices,plan.instances,0,0);
    b->drawing=NO; _sv.buf[30]=saved;
}
- (void)drawMeshThreadgroups:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, MTLSize, MTLSize, MTLSize), g, o, m); [self n48MeshDraw:g objectLocal:o meshLocal:m exact:NO]; }
- (void)drawMeshThreads:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, MTLSize, MTLSize, MTLSize), g, o, m); [self n48MeshDraw:g objectLocal:o meshLocal:m exact:YES]; }
- (void)drawMeshThreadgroupsWithIndirectBuffer:(id)b indirectBufferOffset:(NSUInteger)off threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m { N48MESH_LEGACY_VOID(void (*)(struct objc_super *, SEL, id, NSUInteger, MTLSize, MTLSize), b, off, o, m);
    (void)b; (void)off; (void)o; (void)m;
    if(n48_m3_status()==N48M3_ENABLED) [_cb n48Fail:@"Metal 60: indirect mesh draw refused; encode-time CPU reads cannot observe preceding GPU writes"];
}
@end

#undef N48MESH_LEGACY_VOID
