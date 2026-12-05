/* M71: included for declarations, then implementation after the existing classes. */
#ifndef N48_VFT_DECLARED
#define N48_VFT_DECLARED
#include "n48_vft.h"
static BOOL n48v_compute(id p,id dev,id __strong *fn,NSError **error);
static BOOL n48v_render(id p,id dev,MTLRenderPipelineDescriptor * __strong *desc,NSError **error);
static BOOL n48v_prepare(id encoder,id p,id cb,void *state,unsigned stage);
static void n48v_bind(id encoder,id cb,id table,NSUInteger index,unsigned stage);
static void n48v_unbind(id encoder,NSUInteger index,unsigned stage);
static void n48v_capture(id linked,id preload);
static void n48v_clear(void);
static BOOL n48v_hidden(Class cls,SEL sel);
static BOOL n48v_has(id p);
#else
static char n48v_pipeline_key,n48v_encoder_key;
// Reviewer (Metal 73): nonzero once ANY pipeline with a table stage or any table binding exists in this process. Until then the per-draw / per-setBuffer
// hooks return at once: they would otherwise cost every draw of every Metal 3 application three associated-object lookups and 31 boxed dictionary probes.
static _Atomic unsigned n48v_any;
static __thread void *n48v_link;
static __thread void *n48v_preload;
static void n48v_clear(void) { if(n48v_link)CFRelease(n48v_link);if(n48v_preload)CFRelease(n48v_preload);n48v_link=NULL;n48v_preload=NULL; }
static void n48v_capture(id linked,id preload) { n48v_clear();if(n48_m3_status()!=N48M3_ENABLED)return;if(linked)n48v_link=(void *)CFBridgingRetain([linked copy]);if(preload)n48v_preload=(void *)CFBridgingRetain([preload copy]); }
@interface N48VStage : NSObject
@property(nonatomic,strong) NSDictionary *meta;
@property(nonatomic,strong) NSArray *functions;
@property(nonatomic,strong) NSSet *exported;
@end
@implementation N48VStage @end
@interface N48FunctionHandle : NSObject
@property(nonatomic,strong) id owner;
@property(nonatomic,strong) id device;
@property(nonatomic,strong) NSString *name;
@property(nonatomic) MTLFunctionType functionType;
@property(nonatomic) unsigned stage;
@property(nonatomic) uint32_t functionID;
@end
@implementation N48FunctionHandle
- (BOOL)conformsToProtocol:(Protocol *)p {return p==@protocol(MTLFunctionHandle)||[super conformsToProtocol:p];}
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(26.0)) { N48_ONCE("Metal 71: visible handles have no intersection-function-buffer resource ID");return (MTLResourceID){0}; }
@end
@interface N48VisibleFunctionTable : NSObject {
@public id owner,device; unsigned stage; NSMutableData *words; NSString *failure;
}
@property(nonatomic,copy) NSString *label;
@end
@implementation N48VisibleFunctionTable
- (BOOL)conformsToProtocol:(Protocol *)p {return p==@protocol(MTLVisibleFunctionTable)||p==@protocol(MTLResource)||[super conformsToProtocol:p];}
- (id)device { return device; }
- (NSUInteger)allocatedSize { return words.length; }
- (MTLResourceOptions)resourceOptions { return MTLResourceStorageModeShared; }
- (MTLStorageMode)storageMode { return MTLStorageModeShared; }
- (MTLCPUCacheMode)cpuCacheMode { return MTLCPUCacheModeDefaultCache; }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }
- (id)heap { return nil; }
- (NSUInteger)heapOffset { return 0; }
- (BOOL)isAliasable { return NO; }
- (void)makeAliasable { @synchronized(self){failure=@"Metal 71: visible tables cannot alias";} }
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)s { (void)s;return MTLPurgeableStateNonVolatile; }
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0)) { @synchronized(self){failure=@"Metal 71: visible tables in argument buffers are unsupported (gpuResourceID)";}N48_ONCE("Metal 71: visible-table gpuResourceID refused; use direct stage binding");return (MTLResourceID){0}; }
- (void)setFunction:(id)f atIndex:(NSUInteger)i { id a[1]={f};[self setFunctions:a withRange:NSMakeRange(i,1)]; }
- (void)setFunctions:(const id __unsafe_unretained *)fs withRange:(NSRange)r {
    @synchronized(self) {
        uint32_t *w=words.mutableBytes;uint32_t count=w[0];
        if(!n48v_range(r.location,r.length,count)||(r.length&&!fs)){failure=@"Metal 71: visible-table update range invalid";return;}
        for(NSUInteger k=0;k<r.length;k++) {id f=fs[k];if(!f)continue;
            if(![f isKindOfClass:[N48FunctionHandle class]] || !n48v_handle_ok((uintptr_t)(__bridge void *)[(N48FunctionHandle *)f owner],(uintptr_t)(__bridge void *)owner,[(N48FunctionHandle *)f stage],stage,[(N48FunctionHandle *)f functionID])) {failure=@"Metal 71: function handle belongs to another pipeline/stage";return;}}
        for(NSUInteger k=0;k<r.length;k++)w[2+r.location+k]=fs[k]?[(N48FunctionHandle *)fs[k] functionID]:0;
    }
}
@end
static NSMutableDictionary *n48v_states(id p) { return objc_getAssociatedObject(p,&n48v_pipeline_key); }
static BOOL n48v_has(id p) {return n48v_states(p).count!=0;}
static N48VStage *n48v_stage(id p,unsigned stage) { return n48v_states(p)[@(stage)]; }
static n48x_xlib n48v_xlib;
static int (*n48v_translate)(const uint8_t *,size_t,uint8_t **,size_t *,uint8_t **,size_t *,char *,size_t);
static void *n48v_worker(void *opaque) { N48MeshJob *j=opaque;j->rc=n48v_translate(j->request,j->length,&j->blob,&j->blobLen,&j->meta,&j->metaLen,j->why,sizeof j->why);return NULL; }
static BOOL n48v_available(void) {
    static dispatch_once_t once;static char why[512];dispatch_once(&once,^{if(!n48x_xlib_load(&n48v_xlib,n48x_xlib_path().fileSystemRepresentation,why,sizeof why))*(void **)&n48v_translate=dlsym(n48v_xlib.h,"n48x_translate_vft_v1");});return n48v_translate!=NULL;
}
#include "n48_rt76_dynamic.inc"
static id n48v_function(id p,id dev,id fn,id linked,id preload,unsigned stage,NSError **error) {
#define N48V_REFUSE(s) do{if(error)*error=n48_err(N48V_ERROR,(s));return nil;}while(0)
    if([preload count] || n48v_dynamic_wanted(fn)){ // Metal 255: an entry that imports dynamic libraries links them too
        if([n48x_prop(linked,"functions") count] || [n48x_prop(linked,"privateFunctions") count] || [n48x_prop(linked,"binaryFunctions") count] || [n48x_prop(linked,"groups") count])N48V_REFUSE(@"Metal 76: mixed dynamic preloads and linked-function sets are unsupported");
        return n48v_dynamic_resolve(p,dev,fn,preload,stage,error);
    }
    if(!fn || [fn isKindOfClass:[N48MeshFunction class]])return fn;
    SEL bcsel=sel_registerName("bitcodeData");if(![fn respondsToSelector:bcsel])return fn;
    // Reviewer (Metal 73): a call through a table needs linked candidates, so a pipeline without any never pays for printing its AIR here (every
    // pipeline of a Metal 3 application comes through this function), and AIR this step cannot print is left to the path that worked until Metal 72.
    if(![n48x_prop(linked,"groups") count] && ![n48x_prop(linked,"functions") count] && ![n48x_prop(linked,"privateFunctions") count] && ![n48x_prop(linked,"binaryFunctions") count])return fn;
    NSError *airError=nil;NSString *ll=n48_mesh_air(fn,&airError);if(!ll)return fn;
    if(![ll containsString:@"air.visible_function_table"] && ![ll containsString:@"air.get_function_pointer_visible_function_table"])return fn;
    if([fn patchType]!=MTLPatchTypeNone)N48V_REFUSE(@"Metal 71: visible tables in tessellation functions are unsupported");
    if([fn device]!=dev)N48V_REFUSE(@"Metal 71: foreign entry function");
    // M76: groups are a signature-filtered superset; the table selects the callee.
    NSDictionary *groups=n48x_prop(linked,"groups");
    if(groups && ![groups isKindOfClass:[NSDictionary class]])N48V_REFUSE(@"Metal 76: invalid linked groups");
    NSMutableArray *functions=[NSMutableArray array];
    for(NSString *key in @[@"functions",@"privateFunctions",@"binaryFunctions"]){id a=n48x_prop(linked,key.UTF8String);if([a isKindOfClass:[NSArray class]])[functions addObjectsFromArray:a];}
    for(id key in groups){id a=groups[key];if(![key isKindOfClass:[NSString class]] || ![a isKindOfClass:[NSArray class]])N48V_REFUSE(@"Metal 76: invalid group members");[functions addObjectsFromArray:a];}
    // Stable lexical order, with exact-body duplicates coalesced. No cache keyed only by entry.
    [functions sortUsingComparator:^NSComparisonResult(id a,id b){return [[n48x_prop(a,"name") description] compare:[n48x_prop(b,"name") description]];}];
    NSMutableArray *deps=[NSMutableArray array],*unique=[NSMutableArray array];NSMutableDictionary *seen=[NSMutableDictionary dictionary];
    for(id f in functions){NSString *name=n48x_prop(f,"name");if(![name isKindOfClass:[NSString class]]||!name.length||[f device]!=dev)N48V_REFUSE(@"Metal 71: invalid/foreign candidate");
        NSString *body=n48_mesh_air(f,error);if(!body)return nil;
        if(seen[name]){if(![seen[name] isEqual:body])N48V_REFUSE(@"Metal 71: ambiguous candidate name");continue;}
        seen[name]=body;[unique addObject:f];[deps addObject:@{@"symbol":name,@"ll":body}];}
    if(!deps.count||deps.count>N48V_MAX_CANDIDATES)N48V_REFUSE(@"Metal 71: requires 1..256 linked candidates with accessible AIR");
    if(!n48v_available())N48V_REFUSE(@"Metal 71: translator lacks n48x_translate_vft_v1");
    NSData *req=[NSJSONSerialization dataWithJSONObject:@{@"version":@1,@"ll":ll,@"deps":deps,@"groups_policy":@"signature_superset",@"raster_samples":@(stage==2?0:n48_tl_rsc)} options:0 error:error];if(!req)return nil;
    N48MeshJob j={.request=req.bytes,.length=req.length};pthread_t thread;pthread_attr_t attr;pthread_attr_init(&attr);int rc=pthread_attr_setstacksize(&attr,8u*1024u*1024u);if(!rc)rc=pthread_create(&thread,&attr,n48v_worker,&j);pthread_attr_destroy(&attr);
    if(rc)N48V_REFUSE(@"Metal 71: translator worker creation failed");pthread_join(thread,NULL);
    NSData *blob=nil;NSDictionary *meta=nil;
    if(!j.rc){blob=[NSData dataWithBytes:j.blob length:j.blobLen];meta=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:j.meta length:j.metaLen] options:0 error:error];}
    n48v_xlib.freep(j.blob,j.blobLen);n48v_xlib.freep(j.meta,j.metaLen);
    if(j.rc)N48V_REFUSE([NSString stringWithUTF8String:j.why]);
    if([meta[@"visible_table_version"] intValue]!=1 || [meta[@"visible_candidates"] count]!=unique.count)N48V_REFUSE(@"Metal 71: invalid translator table contract");
    for(NSUInteger i=0;i<unique.count;i++){NSDictionary *c=meta[@"visible_candidates"][i];if([c[@"id"] unsignedIntegerValue]!=i+1||![c[@"symbol"] isEqual:[unique[i] name]])N48V_REFUSE(@"Metal 71: candidate ID mismatch");}
    N48VStage *v=[N48VStage new];v.meta=meta;v.functions=unique;
    NSMutableSet *exported=[NSMutableSet set];for(NSString *key in @[@"functions",@"binaryFunctions"]){for(id f in n48x_prop(linked,key.UTF8String))[exported addObject:f];}for(NSArray *a in groups.allValues)for(id f in a)[exported addObject:f];v.exported=exported;
    NSMutableDictionary *states=n48v_states(p);if(!states){states=[NSMutableDictionary dictionary];objc_setAssociatedObject(p,&n48v_pipeline_key,states,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}states[@(stage)]=v;atomic_store(&n48v_any,1);
    return n48_mesh_function(dev,[fn name],blob,@{@"offset":@0,@"length":@(blob.length),@"meta":meta},stage==2?MTLFunctionTypeKernel:stage==0?MTLFunctionTypeVertex:MTLFunctionTypeFragment);
#undef N48V_REFUSE
}
static BOOL n48v_compute(id p,id dev,id __strong *fn,NSError **error) { if(n48_m3_status()!=N48M3_ENABLED)return YES;id f=n48v_function(p,dev,*fn,(__bridge id)n48v_link,(__bridge id)n48v_preload,2,error);if(!f)return NO;*fn=f;return YES; }
static BOOL n48v_render(id p,id dev,MTLRenderPipelineDescriptor * __strong *desc,NSError **error) {
    if(n48_m3_status()!=N48M3_ENABLED)return YES;MTLRenderPipelineDescriptor *d=*desc;
    id v=n48v_function(p,dev,d.vertexFunction,n48x_prop(d,"vertexLinkedFunctions"),n48x_prop(d,"vertexPreloadedLibraries"),0,error);if(!v)return NO;
    id f=n48v_function(p,dev,d.fragmentFunction,n48x_prop(d,"fragmentLinkedFunctions"),n48x_prop(d,"fragmentPreloadedLibraries"),1,error);if(d.fragmentFunction&&!f)return NO;
    for(NSDictionary *table in n48v_stage(p,0).meta[@"visible_tables"]){NSUInteger index=[table[@"metal_index"] unsignedIntegerValue];for(NSUInteger a=0;a<31;a++){MTLVertexAttributeDescriptor *attribute=d.vertexDescriptor.attributes[a];if(attribute&&attribute.format!=MTLVertexFormatInvalid&&attribute.bufferIndex==index){if(error)*error=n48_err(N48V_ERROR,@"Metal 71: table and vertex attribute buffer share an index");return NO;}}}
    if(v!=d.vertexFunction||f!=d.fragmentFunction){d=[d copy];d.vertexFunction=v;d.fragmentFunction=f;*desc=d;}return YES;
}
static id n48v_handle(id p,id fn,unsigned stage,id dev) {
    if(n48_m3_status()!=N48M3_ENABLED)return nil;N48VStage *s=n48v_stage(p,stage);NSUInteger i=[s.functions indexOfObjectIdenticalTo:fn];if(!s||i==NSNotFound||![s.exported containsObject:fn])return nil;
    N48FunctionHandle *h=[N48FunctionHandle new];h.owner=p;h.device=dev;h.name=[fn name];h.stage=stage;h.functionID=(uint32_t)i+1;h.functionType=MTLFunctionTypeVisible;return h;
}
static id n48v_table(id p,id desc,unsigned stage,id dev) {
    if(n48_m3_status()!=N48M3_ENABLED||!n48v_stage(p,stage)||![desc isKindOfClass:[MTLVisibleFunctionTableDescriptor class]])return nil;
    NSUInteger count=[desc functionCount];size_t size=n48v_bytes(count);if(!size)return nil;
    N48VisibleFunctionTable *t=[N48VisibleFunctionTable new];t->owner=p;t->device=dev;t->stage=stage;t->words=[NSMutableData dataWithLength:size];((uint32_t *)t->words.mutableBytes)[0]=(uint32_t)count;return t;
}
#define N48V_LEGACY(C,T,...) do {if(n48_m3_status()!=N48M3_ENABLED){struct objc_super sup={self,class_getSuperclass([C class])};return ((T)objc_msgSendSuper)(&sup,_cmd,__VA_ARGS__);}}while(0)
@implementation N48ComputePipelineState (Metal71Visible)
- (id)functionHandleWithFunction:(id)f { N48V_LEGACY(N48ComputePipelineState,id(*)(struct objc_super *,SEL,id),f); id h=n48v_handle(self,f,2,_dev); return h?h:n48_rt_handle(self,_dev,2,f); }   // reviewer: one entry point for visible (Metal 71) and intersection (Metal 72) handles
- (id)newVisibleFunctionTableWithDescriptor:(id)d { N48V_LEGACY(N48ComputePipelineState,id NS_RETURNS_RETAINED(*)(struct objc_super *,SEL,id),d); return n48v_table(self,d,2,_dev); }
@end
@implementation N48RenderPipelineState (Metal71Visible)
- (id)functionHandleWithFunction:(id)f stage:(MTLRenderStages)s { N48V_LEGACY(N48RenderPipelineState,id(*)(struct objc_super *,SEL,id,MTLRenderStages),f,s); const unsigned st=s==MTLRenderStageVertex?0:s==MTLRenderStageFragment?1:99; id h=n48v_handle(self,f,st,_dev); return (h||st>1)?h:n48_rt_handle(self,_dev,st,f); }
- (id)newVisibleFunctionTableWithDescriptor:(id)d stage:(MTLRenderStages)s { N48V_LEGACY(N48RenderPipelineState,id NS_RETURNS_RETAINED(*)(struct objc_super *,SEL,id,MTLRenderStages),d,s); return n48v_table(self,d,s==MTLRenderStageVertex?0:s==MTLRenderStageFragment?1:99,_dev); }
@end
static NSMutableDictionary *n48v_bindings(id enc) {return objc_getAssociatedObject(enc,&n48v_encoder_key);}
static void n48v_unbind(id enc,NSUInteger i,unsigned stage) {if(!atomic_load_explicit(&n48v_any,memory_order_relaxed))return;if(n48_m3_status()==N48M3_ENABLED)[n48v_bindings(enc) removeObjectForKey:@(stage*31+i)];}
static void n48v_bind(id enc,id cb,id t,NSUInteger i,unsigned stage) {
    if(n48_m3_status()!=N48M3_ENABLED)return;
    if(i>=31||(t&&(![t isKindOfClass:[N48VisibleFunctionTable class]]||((N48VisibleFunctionTable *)t)->device!=[cb device]||((N48VisibleFunctionTable *)t)->stage!=stage))){[cb n48Fail:@"Metal 71: invalid visible table, stage, device or buffer index"];return;}
    N48StageState *st=((void *(*)(id,SEL,unsigned))objc_msgSend)(enc,sel_registerName("n48VState:"),stage);st->buf[i]=(N48BufSlot){nil,0};
    NSMutableDictionary *d=n48v_bindings(enc);if(!d){d=[NSMutableDictionary dictionary];objc_setAssociatedObject(enc,&n48v_encoder_key,d,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}if(t){d[@(stage*31+i)]=t;atomic_store(&n48v_any,1);}else[d removeObjectForKey:@(stage*31+i)];[cb n48Retain:t];
}
static BOOL n48v_prepare(id enc,id p,id cb,void *state,unsigned stage) {
    if(n48_m3_status()!=N48M3_ENABLED)return YES;if(!atomic_load_explicit(&n48v_any,memory_order_relaxed))return YES;N48StageState *st=state;N48VStage *s=n48v_stage(p,stage);NSMutableDictionary *d=n48v_bindings(enc);uint32_t expected=0;
    if([cb isKindOfClass:[N48ParallelCommandBuffer class]]&&(s||d.count)){[cb n48Fail:@"Metal 71: visible tables on parallel command buffers are refused; deferred replay cannot preserve update timing"];return NO;}
    if(!s&&!d.count)return YES;   // reviewer: nothing expected and nothing bound
    for(NSDictionary *b in s.meta[@"visible_tables"]){NSUInteger i=[b[@"metal_index"] unsignedIntegerValue];if(i>=31){[cb n48Fail:@"Metal 71: invalid table reflection"];return NO;}expected|=1u<<i;}
    for(unsigned i=0;i<31;i++){N48VisibleFunctionTable *t=d[@(stage*31+i)];if(t&&!(expected&(1u<<i))){[cb n48Fail:@"Metal 71: table bound where this pipeline expects none"];return NO;}
        if(!(expected&(1u<<i)))continue;
        if(!t){[cb n48Fail:@"Metal 71: missing visible table"];return NO;}
        NSData *snapshot=nil;@synchronized(t){if(t->owner!=p||t->failure){[cb n48Fail:t->failure?:@"Metal 71: table belongs to another pipeline"];return NO;}snapshot=[t->words copy];}
        N48Buffer *b=nil;NSUInteger offset=0;if(![cb n48Bytes:snapshot.bytes length:snapshot.length buffer:&b offset:&offset])return NO;
        st->buf[i]=(N48BufSlot){b,offset};[cb n48Retain:b];[cb n48Retain:t];[cb n48Retain:p];
    }return YES;
}
@implementation N48ComputeEncoder (Metal71Visible)
- (void *)n48VState:(unsigned)stage { (void)stage;return &_st; }
- (void)setVisibleFunctionTable:(id)t atBufferIndex:(NSUInteger)i {N48V_LEGACY(N48ComputeEncoder,void(*)(struct objc_super *,SEL,id,NSUInteger),t,i);n48v_bind(self,_cb,t,i,2);}
- (void)setVisibleFunctionTables:(const id __unsafe_unretained *)t withBufferRange:(NSRange)r {N48V_LEGACY(N48ComputeEncoder,void(*)(struct objc_super *,SEL,const id __unsafe_unretained *,NSRange),t,r);if(!n48v_range(r.location,r.length,31)||(r.length&&!t)){[_cb n48Fail:@"Metal 71: invalid table binding range"];return;}for(NSUInteger k=0;k<r.length;k++)n48v_bind(self,_cb,t[k],r.location+k,2);}
@end
@implementation N48RenderEncoder (Metal71Visible)
- (void *)n48VState:(unsigned)stage { return stage==0?&_sv:&_sf; }
- (void)setVertexVisibleFunctionTable:(id)t atBufferIndex:(NSUInteger)i {N48V_LEGACY(N48RenderEncoder,void(*)(struct objc_super *,SEL,id,NSUInteger),t,i);n48v_bind(self,_cb,t,i,0);}
- (void)setVertexVisibleFunctionTables:(const id __unsafe_unretained *)t withBufferRange:(NSRange)r {N48V_LEGACY(N48RenderEncoder,void(*)(struct objc_super *,SEL,const id __unsafe_unretained *,NSRange),t,r);if(!n48v_range(r.location,r.length,31)||(r.length&&!t)){[_cb n48Fail:@"Metal 71: invalid table binding range"];return;}for(NSUInteger k=0;k<r.length;k++)n48v_bind(self,_cb,t[k],r.location+k,0);}
- (void)setFragmentVisibleFunctionTables:(const id __unsafe_unretained *)t withBufferRange:(NSRange)r {N48V_LEGACY(N48RenderEncoder,void(*)(struct objc_super *,SEL,const id __unsafe_unretained *,NSRange),t,r);if(!n48v_range(r.location,r.length,31)||(r.length&&!t)){[_cb n48Fail:@"Metal 71: invalid table binding range"];return;}for(NSUInteger k=0;k<r.length;k++)n48v_bind(self,_cb,t[k],r.location+k,1);}
@end
#undef N48V_LEGACY
// Unsupported dynamic-library AIR must never be advertised as working.
#define N48V_SUPER_BOOL() do {struct objc_super s={self,class_getSuperclass([Navi48Device class])};return ((BOOL(*)(struct objc_super *,SEL))objc_msgSendSuper)(&s,_cmd);}while(0)
@implementation Navi48Device (Metal71Visible)
- (BOOL)supportsFunctionPointers {if(n48_m3_status()!=N48M3_ENABLED)N48V_SUPER_BOOL();return n48v_available();}
- (BOOL)supportsFunctionPointersFromRender {if(n48_m3_status()!=N48M3_ENABLED)N48V_SUPER_BOOL();return n48v_available();}
- (BOOL)supportsDynamicLibraries {if(n48_m3_status()!=N48M3_ENABLED)N48V_SUPER_BOOL();return n48v_dynamic_ready();}
- (BOOL)supportsRenderDynamicLibraries {if(n48_m3_status()!=N48M3_ENABLED)N48V_SUPER_BOOL();return n48v_dynamic_ready();}
- (id)newDynamicLibrary:(id)library error:(NSError **)error {if(n48_m3_status()!=N48M3_ENABLED){struct objc_super s={self,class_getSuperclass([Navi48Device class])};return ((id NS_RETURNS_RETAINED(*)(struct objc_super *,SEL,id,NSError **))objc_msgSendSuper)(&s,_cmd,library,error);}return n48v_dynamic_from_library(self,library,error);}
- (id)newDynamicLibraryWithURL:(NSURL *)url error:(NSError **)error {if(n48_m3_status()!=N48M3_ENABLED){struct objc_super s={self,class_getSuperclass([Navi48Device class])};return ((id NS_RETURNS_RETAINED(*)(struct objc_super *,SEL,id,NSError **))objc_msgSendSuper)(&s,_cmd,url,error);}return n48v_dynamic_from_url(self,url,error);}
@end
#undef N48V_SUPER_BOOL
@implementation N48ParallelChild (Metal76Tables)
- (void)n48RefuseDeferredTable {
    N48ParallelEncoder *p=parent;if(!p)return;
    [p->lock lock];[p fail:@"Metal 76: parallel table recording requires draw-time snapshots; unsupported"];[p->lock unlock];
}
#define N48V_PAR_ONE(name) - (void)name:(id)t atBufferIndex:(NSUInteger)i { (void)t;(void)i;[self n48RefuseDeferredTable]; }
#define N48V_PAR_MANY(name) - (void)name:(const id __unsafe_unretained *)t withBufferRange:(NSRange)r { (void)t;(void)r;[self n48RefuseDeferredTable]; }
N48V_PAR_ONE(setVertexVisibleFunctionTable)
N48V_PAR_ONE(setFragmentVisibleFunctionTable)
N48V_PAR_ONE(setVertexIntersectionFunctionTable)
N48V_PAR_ONE(setFragmentIntersectionFunctionTable)
N48V_PAR_MANY(setVertexVisibleFunctionTables)
N48V_PAR_MANY(setFragmentVisibleFunctionTables)
N48V_PAR_MANY(setVertexIntersectionFunctionTables)
N48V_PAR_MANY(setFragmentIntersectionFunctionTables)
#undef N48V_PAR_ONE
#undef N48V_PAR_MANY
@end
static BOOL n48v_hidden(Class cls,SEL sel) {
    if(n48_m3_status()==N48M3_ENABLED)return NO;
    const char *n=sel_getName(sel),*c=class_getName(cls);
    if(strcmp(c,"Navi48Device")&&strcmp(c,"N48ComputePipelineState")&&strcmp(c,"N48RenderPipelineState")&&strcmp(c,"N48ComputeEncoder")&&strcmp(c,"N48RenderEncoder"))return NO;
    if(!strcmp(c,"N48RenderEncoder")&&!strcmp(n,"setFragmentVisibleFunctionTable:atBufferIndex:"))return NO; // existing vetted no-op
    return strstr(n,"VisibleFunctionTable")||!strncmp(n,"functionHandleWithFunction:",26)||!strcmp(n,"supportsFunctionPointers")||!strcmp(n,"supportsFunctionPointersFromRender")||!strcmp(n,"supportsDynamicLibraries")||!strcmp(n,"supportsRenderDynamicLibraries")||!strncmp(n,"newDynamicLibrary",17);
}
#endif
