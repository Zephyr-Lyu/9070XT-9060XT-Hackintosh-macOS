N48_SHARED NSString *n48_mesh_air(id,NSError **);
N48_SHARED id n48_mesh_function(id,NSString *,NSData *,NSDictionary *,MTLFunctionType);
/* Separate ABI and pipeline cache: ordinary shader lookups never inspect views. */
static const char n48_m105_views_cache_key,n48_m105_amplification_key;
static n48x_xlib n48_m105_views_lib;
static int (*n48_m105_views_translate)(const uint8_t *,size_t,uint8_t **,size_t *,uint8_t **,size_t *,char *,size_t);
typedef struct {const void *request;size_t length;uint8_t *blob,*meta;size_t blobLen,metaLen;int rc;char why[512];} N48M105ViewsJob;
static void *n48_m105_views_worker(void *opaque) {
    N48M105ViewsJob *job=opaque;job->rc=n48_m105_views_translate(job->request,job->length,&job->blob,&job->blobLen,&job->meta,&job->metaLen,job->why,sizeof job->why);return NULL;
}
static N48RenderPipelineState *n48_m105_views_pipeline(N48RenderPipelineState *base,NSData *mapping,NSError **error) {
#define M105_VIEWS_BAD(message) do{if(error)*error=n48_err(105,(message));return nil;}while(0)
    if(!mapping)return base;
    if(!base || mapping.length!=4*sizeof(uint32_t))M105_VIEWS_BAD(@"M105 invalid amplification pipeline/mapping");
    @synchronized(base) {
        NSMutableDictionary *cache=objc_getAssociatedObject(base,&n48_m105_views_cache_key);id found=cache[mapping];if(found)return found;
        MTLRenderPipelineDescriptor *descriptor=[base n48M4Descriptor];
        if(!descriptor || [base fetch] || n48v_has(base) || n48_rt_has_pipeline(base) || n48_tess_flags(base)!=VK_SHADER_STAGE_VERTEX_BIT)M105_VIEWS_BAD(@"M105 multiview requires an ordinary vertex/fragment pipeline without framebuffer fetch");
        for(MTLLinkedFunctions *links in @[descriptor.vertexLinkedFunctions ?: [MTLLinkedFunctions new],descriptor.fragmentLinkedFunctions ?: [MTLLinkedFunctions new]])if(links.functions.count || links.privateFunctions.count || links.binaryFunctions.count || links.groups.count)M105_VIEWS_BAD(@"M105 linked multiview requires a callable specialization ABI");
        static dispatch_once_t once;static char why[512];dispatch_once(&once,^{if(!n48x_xlib_load(&n48_m105_views_lib,n48x_xlib_path().fileSystemRepresentation,why,sizeof why))*(void **)&n48_m105_views_translate=dlsym(n48_m105_views_lib.h,"n48x_render_views_m105_v1");});
        if(!n48_m105_views_translate)M105_VIEWS_BAD(@"M105 multiview requires translator v73");
        const uint32_t *values=mapping.bytes;MTLRenderPipelineDescriptor *specialized=[descriptor copy];
        for(unsigned stage=0;stage<2;stage++) {
            id<MTLFunction> fn=stage?descriptor.fragmentFunction:descriptor.vertexFunction;
            NSString *ll=n48_mesh_air(fn,error);if(!ll)return nil;
            NSData *request=[NSJSONSerialization dataWithJSONObject:@{@"version":@1,@"ll":ll,@"entry":fn.name,@"stage":stage?@"fragment":@"vertex",@"layers":@[@(values[0]),@(values[2])],@"viewports":@[@(values[1]),@(values[3])],@"samples":@(descriptor.rasterSampleCount)} options:0 error:error];if(!request)return nil;
            N48M105ViewsJob job={.request=request.bytes,.length=request.length};pthread_attr_t attr;pthread_attr_init(&attr);pthread_attr_setstacksize(&attr,N48X_WORKER_STACK);
            pthread_t worker;int rc=pthread_create(&worker,&attr,n48_m105_views_worker,&job);pthread_attr_destroy(&attr);if(rc)M105_VIEWS_BAD(@"M105 multiview worker creation failed");pthread_join(worker,NULL);
            NSData *spv=job.rc?nil:[NSData dataWithBytes:job.blob length:job.blobLen];NSDictionary *meta=job.rc?nil:[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:job.meta length:job.metaLen] options:0 error:error];
            n48_m105_views_lib.freep(job.blob,job.blobLen);n48_m105_views_lib.freep(job.meta,job.metaLen);if(job.rc)M105_VIEWS_BAD([NSString stringWithUTF8String:job.why]);if(!meta)return nil;
            id f=n48_mesh_function(fn.device,fn.name,spv,@{@"offset":@0,@"length":@(spv.length),@"meta":meta},stage?MTLFunctionTypeFragment:MTLFunctionTypeVertex);
            if(!f)M105_VIEWS_BAD(@"M105 invalid multiview shader package");if(stage)specialized.fragmentFunction=f;else specialized.vertexFunction=f;
        }
        N48RenderPipelineState *result=(id)[descriptor.vertexFunction.device newRenderPipelineStateWithDescriptor:specialized error:error];if(!result)return nil;if([result n48M4Fallback])M105_VIEWS_BAD(@"M105 multiview placeholder pipeline refused");
        n48_m105_mapping_copy(base,result);
        if(!cache){cache=[NSMutableDictionary dictionary];objc_setAssociatedObject(base,&n48_m105_views_cache_key,cache,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}cache[mapping]=result;return result;
    }
#undef M105_VIEWS_BAD
}
