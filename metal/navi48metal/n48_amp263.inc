// Metal 263: vertex amplification for the classic render encoder (see -[N48RenderEncoder n48Amp263Replay:]). One pipeline per
// (count, view, layer offset), made from the base pipeline's descriptor with both shaders specialised by the translator entry
// n48x_render_amp263_v1 (n48xlate/src/amp263.rs), cached on the base pipeline. Kill /private/tmp/n48m-noamp263, N48X_NOAMP263=1.
static const char n48amp263_cache_key;
static n48x_xlib n48amp263_lib;
static int (*n48amp263_translate)(const uint8_t *, size_t, uint8_t **, size_t *, uint8_t **, size_t *, char *, size_t);
typedef struct { const void *request; size_t length; uint8_t *blob, *meta; size_t blobLen, metaLen; int rc; char why[512]; } n48amp263_job;
static void *n48amp263_worker(void *opaque) {
    n48amp263_job *job = opaque;
    job->rc = n48amp263_translate(job->request, job->length, &job->blob, &job->blobLen, &job->meta, &job->metaLen, job->why, sizeof job->why);
    return NULL;
}
static N48RenderPipelineState *n48amp263_pipeline(N48RenderPipelineState *base, uint32_t count, uint32_t view, uint32_t layer, NSError **error) {
#define AMP_BAD(msg) do { if (error) *error = n48_err(263, (msg)); return nil; } while (0)
    MTLRenderPipelineDescriptor *d = objc_getAssociatedObject(base, &n48amp263_key);
    if (!d || d.maxVertexAmplificationCount < count) AMP_BAD(@"pipeline maxVertexAmplificationCount below the encoder's count");
    NSString *key = [NSString stringWithFormat:@"%u/%u/%u", count, view, layer];
    @synchronized (base) {
        NSMutableDictionary *cache = objc_getAssociatedObject(base, &n48amp263_cache_key);
        N48RenderPipelineState *found = cache[key]; if (found) return found;
        if ([base fetch] || n48v_has(base) || n48_rt_has_pipeline(base) || n48_tess_flags(base) != VK_SHADER_STAGE_VERTEX_BIT || !d.vertexFunction)
            AMP_BAD(@"amplification needs an ordinary vertex/fragment pipeline (no framebuffer fetch, function tables, ray tracing or tessellation)");
        for (MTLLinkedFunctions *links in @[ d.vertexLinkedFunctions ?: [MTLLinkedFunctions new], d.fragmentLinkedFunctions ?: [MTLLinkedFunctions new] ])
            if (links.functions.count || links.privateFunctions.count || links.binaryFunctions.count) AMP_BAD(@"amplification with linked functions is not carried");
        static dispatch_once_t once; static char why[512];
        dispatch_once(&once, ^{ if (!n48x_xlib_load(&n48amp263_lib, n48x_xlib_path().fileSystemRepresentation, why, sizeof why)) *(void **)&n48amp263_translate = dlsym(n48amp263_lib.h, "n48x_render_amp263_v1"); });
        if (!n48amp263_translate) AMP_BAD(@"translator without n48x_render_amp263_v1");
        MTLRenderPipelineDescriptor *specialized = [d copy];
        specialized.maxVertexAmplificationCount = 1;
        for (unsigned stage = 0; stage < 2; stage++) {
            id<MTLFunction> fn = stage ? d.fragmentFunction : d.vertexFunction;
            if (!fn) continue;
            NSString *ll = n48_mesh_air(fn, error); if (!ll) return nil;
            NSData *request = [NSJSONSerialization dataWithJSONObject:@{ @"version": @1, @"ll": ll, @"entry": fn.name, @"stage": stage ? @"fragment" : @"vertex",
                @"samples": @(MAX(d.rasterSampleCount, (NSUInteger)1)), @"count": @(count), @"id": @(view), @"layer": @(stage ? 0 : layer) } options:0 error:error];
            if (!request) return nil;
            n48amp263_job job = { .request = request.bytes, .length = request.length };
            pthread_attr_t attr; pthread_attr_init(&attr); pthread_attr_setstacksize(&attr, N48X_WORKER_STACK);
            pthread_t worker; const int rc = pthread_create(&worker, &attr, n48amp263_worker, &job); pthread_attr_destroy(&attr);
            if (rc) AMP_BAD(@"translator worker creation failed");
            pthread_join(worker, NULL);
            NSData *spv = job.rc ? nil : [NSData dataWithBytes:job.blob length:job.blobLen];
            NSDictionary *meta = job.rc ? nil : [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:job.meta length:job.metaLen] options:0 error:error];
            n48amp263_lib.freep(job.blob, job.blobLen); n48amp263_lib.freep(job.meta, job.metaLen);
            if (job.rc) AMP_BAD([NSString stringWithUTF8String:job.why]);
            if (!meta) return nil;
            id f = n48_mesh_function(fn.device, fn.name, spv, @{ @"offset": @0, @"length": @(spv.length), @"meta": meta }, stage ? MTLFunctionTypeFragment : MTLFunctionTypeVertex);
            if (!f) AMP_BAD(@"invalid amplified shader package");
            if (stage) specialized.fragmentFunction = f; else specialized.vertexFunction = f;
        }
        N48RenderPipelineState *result = (id)[d.vertexFunction.device newRenderPipelineStateWithDescriptor:specialized error:error];
        if (!result) return nil;
        if ([result n48Amp263Fallback]) AMP_BAD(@"amplified pipeline became a placeholder");
        if (!cache) { cache = [NSMutableDictionary dictionary]; objc_setAssociatedObject(base, &n48amp263_cache_key, cache, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
        cache[key] = result;
        static _Atomic uint64_t made; const uint64_t c = atomic_fetch_add(&made, 1) + 1;
        if (c <= 4 || (c & (c - 1)) == 0) N48LOG("Metal 263: amplified pipeline #%llu: %s view %u of %u, layer offset %u", (unsigned long long)c, [d.vertexFunction.name UTF8String], view, count, layer);
        return result;
    }
#undef AMP_BAD
}
@implementation Navi48Device (Metal263Amp)
- (BOOL)supportsVertexAmplificationCount:(NSUInteger)count { return count == 1 || (count == 2 && n48amp263_on() && !n48_is_ws()); }
@end
