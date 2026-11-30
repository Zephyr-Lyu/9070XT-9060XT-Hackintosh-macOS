/* Only M4 dispatch snapshots reach this specialization/cache. */
#include "n48_m4tg104.h"
static NSString *n48_mesh_air(id,NSError **);
static id n48_mesh_function(id,NSString *,NSData *,NSDictionary *,MTLFunctionType);
typedef struct {const void *request;size_t length;uint8_t *blob,*meta;size_t blobLen,metaLen;int rc;char why[512];} N48M104TGJob;
static const char n48_m104_tg_cache_key;
static n48x_xlib n48_m104_tg_lib;
static int (*n48_m104_tg_translate)(const uint8_t *,size_t,uint8_t **,size_t *,uint8_t **,size_t *,char *,size_t);
static void *n48_m104_tg_worker(void *opaque) {
    N48M104TGJob *j=opaque;j->rc=n48_m104_tg_translate(j->request,j->length,&j->blob,&j->blobLen,&j->meta,&j->metaLen,j->why,sizeof j->why);return NULL;
}
// Metal 215 (23 Nov 2026): a PROCESS-WIDE cache of the threadgroup specialisations. The cache below hangs on the base pipeline object, but
// MetalPerformanceShaders (MPSGraph: Geekbench 7 Background Blur / Super Resolution / Face Tracking) makes NEW pipeline objects for the same
// kernels on every graph run, so every dispatch with threadgroup memory missed it and ran the translator again on a worker thread that the
// application's thread waited for (pthread_join): half of Background Blur's CPU time. Key: SHA-256 of the function's bitcode, its name,
// the 31 lengths and the descriptor's thread limits; functions with linked functions are not cached here. Kill file /private/tmp/n48m-notgcache215.
static NSString *n48tg215_key(MTLComputePipelineDescriptor *d,N48ComputePipelineState *base,const uint32_t lengths[31]) {
    static int off=-1;if(off<0)off=access("/private/tmp/n48m-notgcache215",F_OK)==0;if(off)return nil;
    id fn=d.computeFunction;if(!fn)return nil;
    MTLLinkedFunctions *l=d.linkedFunctions;if(l.functions.count||l.privateFunctions.count||l.binaryFunctions.count||l.groups.count)return nil;
    MTLLinkedFunctions *l2=objc_getAssociatedObject(base,kN48TG209LinksKey);if(l2.functions.count||l2.privateFunctions.count||l2.binaryFunctions.count||l2.groups.count)return nil;
    SEL sel=NSSelectorFromString(@"bitcodeData");NSData *bc=[fn respondsToSelector:sel]?((NSData *(*)(id,SEL))objc_msgSend)(fn,sel):nil;if(!bc.length)return nil;
    static const char k215;NSString *sha=objc_getAssociatedObject(fn,&k215);
    if(!sha){sha=n48_sha256hex(bc);if(!sha)return nil;objc_setAssociatedObject(fn,&k215,sha,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}
    NSMutableString *k=[NSMutableString stringWithFormat:@"%@|%@|%lu|%d|%d|",sha,[fn name],(unsigned long)d.maxTotalThreadsPerThreadgroup,(int)d.threadGroupSizeIsMultipleOfThreadExecutionWidth,(int)d.supportIndirectCommandBuffers];
    for(unsigned i=0;i<31;i++)[k appendFormat:@"%x,",lengths[i]];
    return k;
}
static NSMutableDictionary *n48tg215_g;
static N48ComputePipelineState *n48_m104_tg_pipeline(N48ComputePipelineState *base,const uint32_t lengths[31],NSError **error) {
#define M104_TG_BAD(s) do{if(error)*error=n48_err(104,(s));return nil;}while(0)
    if(!base)return nil;
    if(!n48m104_threadgroup_total(lengths,0,N48R.lim.maxComputeSharedMemorySize))M104_TG_BAD(@"M104 threadgroup allocations exceed device memory limit");
    BOOL any=NO;for(unsigned i=0;i<31;i++)if(lengths[i])any=YES;
    NSData *key=[NSData dataWithBytes:lengths length:31*sizeof(uint32_t)];
    @synchronized(base) {
        NSMutableDictionary *cache=objc_getAssociatedObject(base,&n48_m104_tg_cache_key);
        N48ComputePipelineState *found=cache[key];if(found)return found;
        MTLComputePipelineDescriptor *descriptor=objc_getAssociatedObject(base,&n48_m101_descriptor_key);
        if(!descriptor && !any)return base;
        if(!descriptor)M104_TG_BAD(@"M104 dynamic threadgroup memory requires an M4 compiler descriptor");
        NSString *gk=n48tg215_key(descriptor,base,lengths);   // Metal 215
        if(gk){N48ComputePipelineState *g=nil;@synchronized([N48ComputePipelineState class]){g=n48tg215_g[gk];}
            if(g){if(!cache){cache=[NSMutableDictionary dictionary];objc_setAssociatedObject(base,&n48_m104_tg_cache_key,cache,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}cache[key]=g;
                static _Atomic int hit215;if(atomic_fetch_add(&hit215,1)==0)N48LOG("Metal 215: threadgroup specialisation found in the process-wide cache ('%s')",descriptor.computeFunction.name.UTF8String);
                return g;}}
        NSString *ll=cache[@"air"];
        if(!ll){ll=n48_mesh_air(descriptor.computeFunction,error);if(!ll)return any?nil:base;
            if(!cache){cache=[NSMutableDictionary dictionary];objc_setAssociatedObject(base,&n48_m104_tg_cache_key,cache,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}cache[@"air"]=ll;}
        if(!any && ![ll containsString:@"!\"air.address_space\", i32 3"])return base;
        MTLLinkedFunctions *links=descriptor.linkedFunctions;
        // Metal 209: the linked functions of the application's descriptor (kept by n48sin_keep) are sent along as LLVM text and linked by
        // the translator like the ordinary in-process translation links them. Binary functions have no AIR: still refused.
        if(!(links.functions.count || links.privateFunctions.count || links.binaryFunctions.count || links.groups.count) && !n48tg209_off())links=objc_getAssociatedObject(base,kN48TG209LinksKey);
        if(links.binaryFunctions.count)M104_TG_BAD(@"M104 dynamic threadgroup memory with linked binary functions remains unsupported");
        if((links.functions.count || links.privateFunctions.count || links.groups.count) && n48tg209_off())M104_TG_BAD(@"M104 dynamic threadgroup memory with linked callables remains unsupported");
        NSArray *deps=cache[@"deps"];
        if(!deps && (links.functions.count || links.privateFunctions.count || links.groups.count)){
            NSMutableArray *fns=[NSMutableArray array];if(links.functions)[fns addObjectsFromArray:links.functions];if(links.privateFunctions)[fns addObjectsFromArray:links.privateFunctions];
            for(id k in links.groups)[fns addObjectsFromArray:links.groups[k]];
            NSMutableDictionary<NSString *,NSString *> *byName=[NSMutableDictionary dictionary];NSMutableArray *out=[NSMutableArray array];NSUInteger total=0;
            for(id f in fns){
                NSString *nm=[f respondsToSelector:@selector(name)]?[f name]:nil;if(!nm.length)M104_TG_BAD(@"M209 a linked function has no name");
                NSString *dll=n48_mesh_air(f,error);if(!dll)return nil;
                NSString *prev=byName[nm];if(prev){if([prev isEqualToString:dll])continue;M104_TG_BAD(([NSString stringWithFormat:@"M209 the name '%@' is linked to two different functions",nm]));}
                byName[nm]=dll;total+=dll.length;
                if(out.count>=256 || total>(64u<<20))M104_TG_BAD(@"M209 too many linked functions or too much linked IR");
                [out addObject:@{@"symbol":nm,@"ll":dll}];
            }
            deps=out;cache[@"deps"]=deps;
            static _Atomic int said209;if(atomic_fetch_add(&said209,1)<16)N48LOG("Metal 209: threadgroup specialisation of '%s' links %lu function(s) of its descriptor",descriptor.computeFunction.name.UTF8String,(unsigned long)deps.count);
        }
        static dispatch_once_t once;static char why[512];dispatch_once(&once,^{if(!n48x_xlib_load(&n48_m104_tg_lib,n48x_xlib_path().fileSystemRepresentation,why,sizeof why))*(void **)&n48_m104_tg_translate=dlsym(n48_m104_tg_lib.h,"n48x_threadgroup_m104_v1");});
        if(!n48_m104_tg_translate)M104_TG_BAD(@"M104 dynamic threadgroup memory requires translator v71");
        NSMutableArray *values=[NSMutableArray arrayWithCapacity:31];for(unsigned i=0;i<31;i++)[values addObject:@(lengths[i])];
        NSMutableDictionary *rq=[@{@"version":@1,@"ll":ll,@"entry":descriptor.computeFunction.name,@"lengths":values,@"limit":@(N48R.lim.maxComputeSharedMemorySize)} mutableCopy];if(deps.count)rq[@"deps"]=deps;   // Metal 209
        NSData *request=[NSJSONSerialization dataWithJSONObject:rq options:0 error:error];if(!request)return nil;
        N48M104TGJob job={.request=request.bytes,.length=request.length};pthread_attr_t attr;pthread_attr_init(&attr);pthread_attr_setstacksize(&attr,N48X_WORKER_STACK);
        pthread_t worker;int rc=pthread_create(&worker,&attr,n48_m104_tg_worker,&job);pthread_attr_destroy(&attr);
        if(rc)M104_TG_BAD(@"M104 threadgroup worker creation failed");pthread_join(worker,NULL);
        NSData *spv=job.rc?nil:[NSData dataWithBytes:job.blob length:job.blobLen];
        NSDictionary *meta=job.rc?nil:[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:job.meta length:job.metaLen] options:0 error:error];
        n48_m104_tg_lib.freep(job.blob,job.blobLen);n48_m104_tg_lib.freep(job.meta,job.metaLen);
        if(job.rc)M104_TG_BAD([NSString stringWithUTF8String:job.why]);
        if(!meta || !meta[@"m104_workgroup_bytes"] || [meta[@"m104_workgroup_bytes"] unsignedLongLongValue]>N48R.lim.maxComputeSharedMemorySize)M104_TG_BAD(@"M104 missing/invalid workgroup footprint");
        id function=n48_mesh_function([(id<MTLComputePipelineState>)base device],descriptor.computeFunction.name,spv,@{@"offset":@0,@"length":@(spv.length),@"meta":meta},MTLFunctionTypeKernel);
        N48_LK_SCOPE;n48v_clear();
        N48ComputePipelineState *result=[[N48ComputePipelineState alloc]initWithDevice:[(id<MTLComputePipelineState>)base device] function:function error:error];if(!result)return nil;
        MTLComputePipelineDescriptor *specialized=[descriptor copy];specialized.computeFunction=function;
        objc_setAssociatedObject(result,&n48_m101_descriptor_key,specialized,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        objc_setAssociatedObject(result,&n48_m101_limits_key,objc_getAssociatedObject(base,&n48_m101_limits_key),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        if(!cache){cache=[NSMutableDictionary dictionary];objc_setAssociatedObject(base,&n48_m104_tg_cache_key,cache,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}cache[key]=result;
        if(gk){@synchronized([N48ComputePipelineState class]){if(!n48tg215_g)n48tg215_g=[NSMutableDictionary dictionary];if(n48tg215_g.count>=4096)[n48tg215_g removeAllObjects];n48tg215_g[gk]=result;}}   // Metal 215
        return result;
    }
#undef M104_TG_BAD
}
