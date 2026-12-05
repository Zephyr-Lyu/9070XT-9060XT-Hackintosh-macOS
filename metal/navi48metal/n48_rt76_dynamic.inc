/* Metal 255: dynamic libraries (supportsDynamicLibraries / supportsRenderDynamicLibraries).
 * A dynamic library is Metal's own _MTLDynamicLibrary made from the library's AIR (no GPU binary: this card's code is made
 * at pipeline time). Metal's library builder reads -airData from it when an application compiles against it
 * (MTLCompileOptions.libraries), and that AIR is a complete dynamic metallib, so it is also what -serializeToURL: writes
 * and what -newDynamicLibraryWithURL: reads back. At pipeline time the entry function's AIR declares the imported
 * symbols; every library it needs (preloadedLibraries, the libraries made in this process, or the file its install name
 * names) is printed to LLVM text and linked by the translator's external-definition path (mode "external").
 * Kill file: /private/tmp/n48m-nodylib255 (answers NO again, refuses as before). */
#include "n48_rt76_policy.h"
#define N48D255_MAX_LIBS 64u
static Class n48d255_class(void);
static BOOL n48v_dynamic_ready(void) {
    static dispatch_once_t once; static BOOL killed;
    dispatch_once(&once,^{ killed=access("/private/tmp/n48m-nodylib255",F_OK)==0; if(killed)N48LOG("Metal 255: dynamic libraries off (kill file)"); });
    return !killed && n48d255_class()!=Nil && n48v_available();
}
static id n48d76_error(NSError **e,NSString *why) {if(e)*e=n48_err(N48V_ERROR,why);return nil;}
// Writes the library's AIR, a dynamic metallib that -newLibraryWithURL: / -newDynamicLibraryWithURL: load again. Metal's own
// writer asks the device for a GPU architecture slice, which this device does not have (assertion).
static BOOL n48d255_serialize(id self,SEL _cmd,NSURL *url,NSError **error) {
    (void)_cmd;
    if(![url isKindOfClass:[NSURL class]] || !url.isFileURL){n48d76_error(error,@"Metal 255: dynamic library requires a file URL");return NO;}
    NSData *air=((id(*)(id,SEL))objc_msgSend)(self,sel_registerName("airData"));
    if(![air isKindOfClass:[NSData class]] || air.length<4 || air.length>N48D76_MAX_BYTES){n48d76_error(error,@"Metal 255: dynamic library has no AIR to write");return NO;}
    return [air writeToURL:url options:NSDataWritingAtomic error:error];
}
static BOOL n48d255_serialize_opt(id self,SEL _cmd,NSURL *url,NSUInteger options,NSError **error) { (void)options; return n48d255_serialize(self,_cmd,url,error); }
static Class n48d255_class(void) {
    static Class cls; static dispatch_once_t once;
    dispatch_once(&once,^{
        Class base=objc_getClass("_MTLDynamicLibrary");
        if(!base || !class_getInstanceMethod(base,sel_registerName("initWithLibrary:binaryData:device:error:")) || !class_getInstanceMethod(base,sel_registerName("airData"))){N48LOG("Metal 255: _MTLDynamicLibrary missing; dynamic libraries off");return;}
        Class c=objc_allocateClassPair(base,"N48DynamicLibrary255",0);if(!c){cls=objc_getClass("N48DynamicLibrary255");return;}
        class_addMethod(c,sel_registerName("serializeToURL:error:"),(IMP)n48d255_serialize,"c32@0:8@16^@24");
        class_addMethod(c,sel_registerName("serializeToURL:options:error:"),(IMP)n48d255_serialize_opt,"c40@0:8@16Q24^@32");
        objc_registerClassPair(c);cls=c;
    });
    return cls;
}
// Libraries made in this process, by install name (weak: the application owns them).
static NSMapTable *n48d255_registry; static NSLock *n48d255_lock;
static void n48d255_register(id lib) {
    static dispatch_once_t once; dispatch_once(&once,^{ n48d255_registry=[NSMapTable strongToWeakObjectsMapTable]; n48d255_lock=[NSLock new]; });
    NSString *name=[lib installName];if(![name isKindOfClass:[NSString class]] || !name.length)return;
    [n48d255_lock lock];[n48d255_registry setObject:lib forKey:name];[n48d255_lock unlock];
}
static id n48d255_registered(NSString *name) {
    if(!n48d255_lock)return nil;[n48d255_lock lock];id lib=[n48d255_registry objectForKey:name];[n48d255_lock unlock];return lib;
}
static id n48v_dynamic_from_library(id dev,id<MTLLibrary> library,NSError **error) {
    if(!n48v_dynamic_ready())return n48d76_error(error,@"Metal 255: dynamic libraries unavailable (translator or kill file)");
    if(!library || [library device]!=dev || [library type]!=MTLLibraryTypeDynamic)return n48d76_error(error,@"Metal 255: requires a dynamic MTLLibrary of this device");
    if(![[library installName] length])return n48d76_error(error,@"Metal 255: dynamic library without install name");
    NSError *e=nil;
    id lib=((id(*)(id,SEL,id,id,id,NSError **))objc_msgSend)([n48d255_class() alloc],sel_registerName("initWithLibrary:binaryData:device:error:"),library,dispatch_data_empty,dev,&e);
    if(!lib)return n48d76_error(error,e?[NSString stringWithFormat:@"Metal 255: %@",e.localizedDescription]:@"Metal 255: dynamic library creation failed");
    n48d255_register(lib);
    N48LOG("Metal 255: dynamic library '%s' (%lu exported)",[[lib installName] UTF8String],(unsigned long)[(NSArray *)((id(*)(id,SEL))objc_msgSend)(lib,sel_registerName("exportedFunctions")) count]);
    return lib;
}
static id n48v_dynamic_from_url(id dev,NSURL *url,NSError **error) {
    if(!n48v_dynamic_ready())return n48d76_error(error,@"Metal 255: dynamic libraries unavailable (translator or kill file)");
    if(![url isKindOfClass:[NSURL class]] || !url.isFileURL)return n48d76_error(error,@"Metal 255: dynamic library requires a file URL");
    NSError *e=nil;id<MTLLibrary> library=[dev newLibraryWithURL:url error:&e];
    if(!library)return n48d76_error(error,e?[NSString stringWithFormat:@"Metal 255: %@",e.localizedDescription]:@"Metal 255: cannot load dynamic library file");
    return n48v_dynamic_from_library(dev,library,error);
}
// @executable_path / @loader_path = the main executable's folder (Metal resolves both against the application).
static NSString *n48d255_path(NSString *installName) {
    NSString *exe=[[[NSBundle mainBundle] executablePath] stringByDeletingLastPathComponent];
    for(NSString *prefix in @[@"@executable_path/",@"@loader_path/"])if([installName hasPrefix:prefix])return exe?[exe stringByAppendingPathComponent:[installName substringFromIndex:prefix.length]]:nil;
    return [installName isAbsolutePath]?installName:nil;
}
static id n48d255_find(id dev,NSString *name,NSArray *preload) {
    for(id lib in preload)if([[lib installName] isEqual:name])return lib;
    id lib=n48d255_registered(name);if(lib && [lib device]==dev)return lib;
    NSString *path=n48d255_path(name);if(!path || access(path.fileSystemRepresentation,R_OK)!=0)return nil;
    return n48v_dynamic_from_url(dev,[NSURL fileURLWithPath:path],NULL);
}
// LLVM text of a dynamic library: the first bitcode wrapper inside its metallib, printed once and kept with the library.
static NSString *n48d255_text(id lib,NSError **error) {
    static char key;NSString *have=objc_getAssociatedObject(lib,&key);if(have)return have;
    NSData *air=((id(*)(id,SEL))objc_msgSend)(lib,sel_registerName("airData"));
    if(![air isKindOfClass:[NSData class]] || air.length<16 || air.length>N48D76_MAX_BYTES)return n48d76_error(error,@"Metal 255: dynamic library has no AIR");
    const uint8_t *b=air.bytes;size_t n=air.length,at=SIZE_MAX;
    for(size_t i=0;i+16<=n;i++)if(b[i]==0xde&&b[i+1]==0xc0&&b[i+2]==0x17&&b[i+3]==0x0b){at=i;break;}
    if(at==SIZE_MAX)return n48d76_error(error,@"Metal 255: no bitcode in dynamic library");
    uint32_t off,size;memcpy(&off,b+at+8,4);memcpy(&size,b+at+12,4);
    if((uint64_t)off+size>n-at || !n48x_air_size_ok((size_t)off+size))return n48d76_error(error,@"Metal 255: dynamic library bitcode out of range");
    static n48x_reader reader;static dispatch_once_t once;static int ready;static char reason[256];
    dispatch_once(&once,^{ ready=n48x_reader_load(&reader,N48X_GPUC_BASE,NULL,reason,sizeof reason)==0; });
    if(!ready)return n48d76_error(error,[NSString stringWithUTF8String:reason]);
    char *text=NULL,why[256]="";size_t len=0;
    if(n48x_reader_print(&reader,b+at,(size_t)off+size,&text,&len,why,sizeof why) || len>N48X_MAX_LL){free(text);return n48d76_error(error,[NSString stringWithUTF8String:why]);}
    NSString *s=[[NSString alloc] initWithBytes:text length:len encoding:NSUTF8StringEncoding];free(text);
    if(!s)return n48d76_error(error,@"Metal 255: invalid dynamic library text");
    objc_setAssociatedObject(lib,&key,s,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return s;
}
static NSArray *n48d255_imports(id obj) {
    SEL s=sel_registerName("importedLibraries");if(![obj respondsToSelector:s])return nil;
    id a=((id(*)(id,SEL))objc_msgSend)(obj,s);return [a isKindOfClass:[NSArray class]]?a:nil;
}
static BOOL n48v_dynamic_wanted(id fn) { return fn && [n48d255_imports(fn) count]>0; }
static id n48v_dynamic_resolve(id pipeline,id dev,id fn,id preload,unsigned stage,NSError **error) {
    if(!n48v_dynamic_ready())return n48d76_error(error,@"Metal 255: dynamic libraries unavailable (translator or kill file)");
    if(!fn || [fn device]!=dev || [fn patchType]!=MTLPatchTypeNone)return n48d76_error(error,@"Metal 255: invalid dynamic entry/stage");
    Class cls=objc_getClass("_MTLDynamicLibrary");
    if(preload && ![preload isKindOfClass:[NSArray class]])return n48d76_error(error,@"Metal 255: invalid preloaded libraries");
    for(id lib in preload)if(![lib isKindOfClass:cls] || [lib device]!=dev)return n48d76_error(error,@"Metal 255: foreign preloaded library");
    // Preloaded libraries first (in order), then what the entry imports, then what those import; each library once.
    NSMutableArray *libs=[NSMutableArray array],*names=[NSMutableArray array];NSMutableSet *have=[NSMutableSet set];
    for(id lib in preload)if(![libs containsObject:lib]){[libs addObject:lib];if([lib installName])[have addObject:[lib installName]];}
    [names addObjectsFromArray:n48d255_imports(fn)];for(id lib in libs)[names addObjectsFromArray:n48d255_imports(lib)];
    while(names.count){
        NSString *name=names.firstObject;[names removeObjectAtIndex:0];
        if(![name isKindOfClass:[NSString class]] || [have containsObject:name])continue;
        id lib=n48d255_find(dev,name,preload);
        if(!lib)return n48d76_error(error,[NSString stringWithFormat:@"Metal 255: dynamic library '%@' not found (preload it or keep it alive)",name]);
        if(libs.count>=N48D255_MAX_LIBS)return n48d76_error(error,@"Metal 255: too many dynamic libraries");
        [libs addObject:lib];[have addObject:name];[names addObjectsFromArray:n48d255_imports(lib)];
    }
    if(!libs.count)return n48d76_error(error,@"Metal 255: no dynamic library to link");
    NSMutableArray *deps=[NSMutableArray array];uint64_t total=0;
    for(id lib in libs){
        NSString *t=n48d255_text(lib,error);if(!t)return nil;
        NSUInteger bytes=[t lengthOfBytesUsingEncoding:NSUTF8StringEncoding];if(!n48d76_budget(total,bytes))return n48d76_error(error,@"Metal 255: dynamic libraries too large");total+=bytes;
        [deps addObject:@{@"symbol":[NSString stringWithFormat:@"dylib_%lu",(unsigned long)deps.count],@"ll":t}];
    }
    NSString *ll=n48_mesh_air(fn,error);if(!ll)return nil;
    NSData *req=[NSJSONSerialization dataWithJSONObject:@{@"version":@1,@"mode":@"external",@"ll":ll,@"deps":deps,@"raster_samples":@(stage==2?0:n48_tl_rsc)} options:0 error:error];if(!req)return nil;
    N48MeshJob j={.request=req.bytes,.length=req.length};pthread_t thread;pthread_attr_t attr;pthread_attr_init(&attr);int rc=pthread_attr_setstacksize(&attr,8u*1024u*1024u);if(!rc)rc=pthread_create(&thread,&attr,n48v_worker,&j);pthread_attr_destroy(&attr);
    if(rc)return n48d76_error(error,@"Metal 255: dynamic translator worker failed");pthread_join(thread,NULL);
    NSData *blob=nil;NSDictionary *meta=nil;
    if(!j.rc){blob=[NSData dataWithBytes:j.blob length:j.blobLen];meta=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:j.meta length:j.metaLen] options:0 error:error];}
    n48v_xlib.freep(j.blob,j.blobLen);n48v_xlib.freep(j.meta,j.metaLen);
    if(j.rc){N48LOG("Metal 255: link of '%s' failed: %s",[[fn name] UTF8String],j.why);return n48d76_error(error,[NSString stringWithFormat:@"Metal 255: %s",j.why]);}
    if(!blob || !meta)return nil;
    // The pipeline keeps the libraries it was linked with.
    static char key;objc_setAssociatedObject(pipeline,&key,[libs copy],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    N48LOG("Metal 255: '%s' linked with %lu dynamic librar%s",[[fn name] UTF8String],(unsigned long)libs.count,libs.count==1?"y":"ies");
    return n48_mesh_function(dev,[fn name],blob,@{@"offset":@0,@"length":@(blob.length),@"meta":meta},stage==2?MTLFunctionTypeKernel:stage==0?MTLFunctionTypeVertex:MTLFunctionTypeFragment);
}
