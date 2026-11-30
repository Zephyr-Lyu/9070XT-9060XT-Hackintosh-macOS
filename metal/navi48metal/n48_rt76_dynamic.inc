/* M76 experimental dynamic-library path. Public answers remain NO until the
 * reviewer proves dynamic MTLLibrary exposes complete function AIR. No env bypass. */
#include "n48_rt76_policy.h"
static BOOL n48v_dynamic_ready(void) { return NO; }
@interface N48DynamicLibrary76 : NSObject <MTLDynamicLibrary>
@property(atomic,copy) NSString *label;
@property(nonatomic,strong) id<MTLDevice> device;
@property(nonatomic,strong) NSString *installName;
@property(nonatomic,copy) NSArray *definitions;
@end
static id n48d76_error(NSError **e,NSString *why) {if(e)*e=n48_err(N48V_ERROR,why);return nil;}
static NSArray *n48d76_validate(id value,NSError **e) {
    if(![value isKindOfClass:[NSArray class]] || ![value count] || [value count]>N48D76_MAX_FUNCTIONS)return n48d76_error(e,@"Metal 76: invalid dynamic definition count");
    NSMutableSet *names=[NSMutableSet set];uint64_t total=0;
    for(id row in value) {
        if(![row isKindOfClass:[NSDictionary class]])return n48d76_error(e,@"Metal 76: invalid dynamic definition");
        id symbol=row[@"symbol"],ll=row[@"ll"],sha=row[@"sha256"];
        if(![symbol isKindOfClass:[NSString class]] || ![ll isKindOfClass:[NSString class]] || ![sha isKindOfClass:[NSString class]])return n48d76_error(e,@"Metal 76: invalid dynamic fields");
        NSData *nm=[symbol dataUsingEncoding:NSUTF8StringEncoding],*data=[ll dataUsingEncoding:NSUTF8StringEncoding];
        if(!n48d76_symbol(nm.bytes,nm.length) || [names containsObject:symbol] || !data.length || !n48d76_budget(total,data.length) || ![sha isEqual:n48_sha256hex(data)])return n48d76_error(e,@"Metal 76: duplicate/invalid symbol, size or digest");
        total+=data.length;[names addObject:symbol];
    }
    return [value copy];
}
@implementation N48DynamicLibrary76
- (BOOL)serializeToURL:(NSURL *)url error:(NSError **)error {
    if(!url.isFileURL || !n48d76_validate(self.definitions,error))return NO;
    NSDictionary *record=@{@"format":@"N48-AIR-DYNAMIC",@"version":@1,@"abi":@2,@"installName":self.installName,@"definitions":self.definitions};
    NSData *data=[NSJSONSerialization dataWithJSONObject:record options:0 error:error];
    if(!data || data.length>N48D76_MAX_BYTES){n48d76_error(error,@"Metal 76: serialized dynamic library exceeds limit");return NO;}
    return [data writeToURL:url options:NSDataWritingAtomic error:error];
}
@end
static id n48v_dynamic_from_library(id dev,id<MTLLibrary> library,NSError **error) {
    if(!n48v_dynamic_ready())return n48d76_error(error,@"Metal 76: dynamic libraries refused; dynamic MTLLibrary function AIR extraction unproven");
    if([library device]!=dev || [library type]!=MTLLibraryTypeDynamic)return n48d76_error(error,@"Metal 76: requires local dynamic MTLLibrary");
    // M78: MTLLibraryTypeDynamic cannot vend MTLFunction objects (SDK contract).
    // A verified library-level AIR reader is required before enabling this path.
    return n48d76_error(error,@"Metal 78: dynamic library-level AIR extraction unavailable");
}
static id n48v_dynamic_from_url(id dev,NSURL *url,NSError **error) {
    if(!n48v_dynamic_ready())return n48d76_error(error,@"Metal 76: dynamic library loading disabled pending extraction probe");
    if(!url.isFileURL)return n48d76_error(error,@"Metal 76: dynamic library requires a file URL");
    // Bound the read itself (not just the parsed object). No mapped untrusted file.
    NSFileHandle *file=[NSFileHandle fileHandleForReadingFromURL:url error:error];if(!file)return nil;
    NSData *data=[file readDataUpToLength:N48D76_MAX_BYTES+1 error:error];[file closeFile];
    if(!data || data.length>N48D76_MAX_BYTES)return n48d76_error(error,@"Metal 76: dynamic file too large");
    id record=[NSJSONSerialization JSONObjectWithData:data options:0 error:error];
    if(![record isKindOfClass:[NSDictionary class]] || ![record[@"format"] isEqual:@"N48-AIR-DYNAMIC"] || ![record[@"version"] isEqual:@1] || ![record[@"abi"] isEqual:@2])return n48d76_error(error,@"Metal 76: invalid dynamic format/version/ABI");
    id install=record[@"installName"];if(![install isKindOfClass:[NSString class]] || ![install length] || [install length]>4096)return n48d76_error(error,@"Metal 76: invalid install name");
    NSArray *valid=n48d76_validate(record[@"definitions"],error);if(!valid)return nil;
    N48DynamicLibrary76 *d=[N48DynamicLibrary76 new];d.device=dev;d.installName=install;d.definitions=valid;return d;
}
static id n48v_dynamic_resolve(id pipeline,id dev,id fn,id preload,unsigned stage,NSError **error) {
    if(!n48v_dynamic_ready())return n48d76_error(error,@"Metal 76: preloaded dynamic libraries refused pending extraction probe");
    if(!fn || [fn device]!=dev || [fn patchType]!=MTLPatchTypeNone)return n48d76_error(error,@"Metal 76: invalid dynamic entry/stage");
    NSMutableArray *deps=[NSMutableArray array];NSMutableDictionary *seen=[NSMutableDictionary dictionary];
    for(id value in preload) {
        if(![value isKindOfClass:[N48DynamicLibrary76 class]] || [value device]!=dev)return n48d76_error(error,@"Metal 76: foreign preloaded library");
        for(NSDictionary *row in [value definitions]) {
            NSString *name=row[@"symbol"];
            if(seen[name] && ![seen[name] isEqual:row[@"sha256"]])return n48d76_error(error,@"Metal 76: ambiguous external definition");
            if(!seen[name]){[deps addObject:row];seen[name]=row[@"sha256"];}
        }
    }
    if(!n48d76_validate(deps,error) || !n48v_available())return nil;
    NSString *ll=n48_mesh_air(fn,error);if(!ll)return nil;
    NSData *req=[NSJSONSerialization dataWithJSONObject:@{@"version":@1,@"mode":@"external",@"ll":ll,@"deps":deps,@"raster_samples":@(stage==2?0:n48_tl_rsc)} options:0 error:error];if(!req)return nil;
    N48MeshJob j={.request=req.bytes,.length=req.length};pthread_t thread;pthread_attr_t attr;pthread_attr_init(&attr);int rc=pthread_attr_setstacksize(&attr,8u*1024u*1024u);if(!rc)rc=pthread_create(&thread,&attr,n48v_worker,&j);pthread_attr_destroy(&attr);
    if(rc)return n48d76_error(error,@"Metal 76: dynamic translator worker failed");pthread_join(thread,NULL);
    NSData *blob=nil;NSDictionary *meta=nil;
    if(!j.rc){blob=[NSData dataWithBytes:j.blob length:j.blobLen];meta=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:j.meta length:j.metaLen] options:0 error:error];}
    n48v_xlib.freep(j.blob,j.blobLen);n48v_xlib.freep(j.meta,j.metaLen);
    if(j.rc)return n48d76_error(error,[NSString stringWithUTF8String:j.why]);
    if(!blob || !meta)return nil;
    // Retain the exact definition set for the pipeline's lifetime.
    static char key;objc_setAssociatedObject(pipeline,&key,[preload copy],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return n48_mesh_function(dev,[fn name],blob,@{@"offset":@0,@"length":@(blob.length),@"meta":meta},stage==2?MTLFunctionTypeKernel:stage==0?MTLFunctionTypeVertex:MTLFunctionTypeFragment);
}
