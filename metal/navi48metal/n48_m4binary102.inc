/* M102: M4-only eager callable translation; retained AIR is link metadata for
 * the existing finite-candidate specializer. Vulkan driver compilation is late. */
API_AVAILABLE(macos(26.0))
@interface N48M102BinaryFunction : NSObject <MTL4BinaryFunction> {
@public id<MTLFunction> function; NSData *module; NSDictionary *metadata; NSString *binaryName;
}
@end
@implementation N48M102BinaryFunction
- (NSString *)name {return binaryName;}
- (MTLFunctionType)functionType {return function.functionType;}
@end
N48_SHARED NSString *n48_mesh_air(id fn,NSError **error);
typedef struct {const void *request;size_t length;uint8_t *blob,*meta;size_t blobLen,metaLen;int rc;char why[512];} N48M102BinaryJob;
static n48x_xlib n48_m102_binary_lib;
static int (*n48_m102_binary_translate)(const uint8_t *,size_t,uint8_t **,size_t *,uint8_t **,size_t *,char *,size_t);
static void *n48_m102_binary_worker(void *opaque) {
    N48M102BinaryJob *j=opaque;j->rc=n48_m102_binary_translate(j->request,j->length,&j->blob,&j->blobLen,&j->meta,&j->metaLen,j->why,sizeof j->why);return NULL;
}
API_AVAILABLE(macos(26.0))
static id n48_m102_binary_create(MTL4BinaryFunctionDescriptor *descriptor,id device,NSError **error) {
#define M102_BINARY_BAD(s) do{if(error)*error=n48_err(102,(s));return nil;}while(0)
    if(![descriptor isKindOfClass:[MTL4BinaryFunctionDescriptor class]])M102_BINARY_BAD(@"M102 invalid binary descriptor");
    MTL4BinaryFunctionDescriptor *d=[descriptor copy];
    if(d.options!=MTL4BinaryFunctionOptionNone)M102_BINARY_BAD(@"M102 pipeline-independent binary resource IDs are not implemented");
    if(![d.functionDescriptor isKindOfClass:[MTL4LibraryFunctionDescriptor class]])M102_BINARY_BAD(@"M102 binary function requires a library descriptor");
    MTL4LibraryFunctionDescriptor *fd=(id)d.functionDescriptor;
    if(fd.library.device!=device || !fd.name.length)M102_BINARY_BAD(@"M102 missing/foreign binary library");
    id<MTLFunction> fn=[fd.library newFunctionWithName:fd.name];
    if(!fn || (fn.functionType!=MTLFunctionTypeVisible && fn.functionType!=MTLFunctionTypeIntersection))M102_BINARY_BAD(@"M102 binary requires a callable function");
    NSString *ll=n48_mesh_air(fn,error);if(!ll)return nil;
    static dispatch_once_t once;static char why[512];dispatch_once(&once,^{if(!n48x_xlib_load(&n48_m102_binary_lib,n48x_xlib_path().fileSystemRepresentation,why,sizeof why))*(void **)&n48_m102_binary_translate=dlsym(n48_m102_binary_lib.h,"n48x_binary_m103_v1");});
    if(!n48_m102_binary_translate)M102_BINARY_BAD(@"M102 binary translation requires translator v70");
    NSDictionary *link=@{@"version":@1,@"ll":ll,@"symbol":fn.name};
    NSData *request=[NSJSONSerialization dataWithJSONObject:link options:0 error:error];if(!request)return nil;
    N48M102BinaryJob job={.request=request.bytes,.length=request.length};pthread_attr_t attr;pthread_attr_init(&attr);pthread_attr_setstacksize(&attr,N48X_WORKER_STACK);
    pthread_t worker;int rc=pthread_create(&worker,&attr,n48_m102_binary_worker,&job);pthread_attr_destroy(&attr);
    if(rc)M102_BINARY_BAD(@"M102 binary worker creation failed");pthread_join(worker,NULL);
    NSData *spv=job.rc?nil:[NSData dataWithBytes:job.blob length:job.blobLen];
    n48_m102_binary_lib.freep(job.blob,job.blobLen);n48_m102_binary_lib.freep(job.meta,job.metaLen);
    if(job.rc)M102_BINARY_BAD([NSString stringWithUTF8String:job.why]);
    char invalid[256];if(!n48_spv_valid(spv.bytes,spv.length,invalid,sizeof invalid))M102_BINARY_BAD([NSString stringWithUTF8String:invalid]);
    N48M102BinaryFunction *result=[N48M102BinaryFunction new];result->function=fn;result->module=spv;result->metadata=link;result->binaryName=[d.name copy];
    if(error)*error=nil;return result;
#undef M102_BINARY_BAD
}
static const char n48_m102_binary_links_key;
API_AVAILABLE(macos(26.0))
static BOOL n48_m102_binary_link(MTLLinkedFunctions *links,NSArray *binaries,id device,NSError **error) {
    NSMutableArray *functions=[NSMutableArray arrayWithArray:links.functions ?: @[]];
    for(id value in binaries) {
        if(![value isKindOfClass:[N48M102BinaryFunction class]] || ((N48M102BinaryFunction *)value)->function.device!=device) {
            if(error)*error=n48_err(102,@"M102 foreign binary function");return NO;
        }
        N48M102BinaryFunction *binary=value;
        if(!binary->module.length || !binary->metadata){if(error)*error=n48_err(102,@"M102 untranslated binary function");return NO;}
        [functions addObject:binary->function];
    }
    links.functions=functions;
    objc_setAssociatedObject(links,&n48_m102_binary_links_key,[binaries copy],OBJC_ASSOCIATION_RETAIN_NONATOMIC);return YES;
}
API_AVAILABLE(macos(26.0))
static id n48_m102_binary_function(id binary,id device) {
    if(![binary isKindOfClass:[N48M102BinaryFunction class]])return nil;
    N48M102BinaryFunction *b=binary;return b->function.device==device?b->function:nil;
}
