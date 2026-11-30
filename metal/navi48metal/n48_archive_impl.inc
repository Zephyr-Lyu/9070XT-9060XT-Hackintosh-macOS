/* M68 membership manifest, not an Apple/GPU binary archive. */
#include "n48_archive.h"
static NSError *n48ar_error(NSInteger code,NSString *why) {
    return [NSError errorWithDomain:MTLBinaryArchiveDomain code:code userInfo:@{NSLocalizedDescriptionKey:why}];
}
static NSDictionary *n48ar_schema(void) {
    return @{
        @"MTLRenderPipelineDescriptor": @[@"vertexFunction",@"fragmentFunction",@"vertexDescriptor",@"rasterSampleCount",@"alphaToCoverageEnabled",@"alphaToOneEnabled",@"rasterizationEnabled",@"maxVertexAmplificationCount",@"colorAttachments",@"depthAttachmentPixelFormat",@"stencilAttachmentPixelFormat",@"inputPrimitiveTopology",@"tessellationPartitionMode",@"maxTessellationFactor",@"tessellationFactorScaleEnabled",@"tessellationFactorFormat",@"tessellationControlPointIndexType",@"tessellationFactorStepFunction",@"tessellationOutputWindingOrder",@"vertexBuffers",@"fragmentBuffers",@"supportIndirectCommandBuffers",@"vertexPreloadedLibraries",@"fragmentPreloadedLibraries",@"vertexLinkedFunctions",@"fragmentLinkedFunctions",@"supportAddingVertexBinaryFunctions",@"supportAddingFragmentBinaryFunctions",@"maxVertexCallStackDepth",@"maxFragmentCallStackDepth",@"shaderValidation"],
        @"MTLComputePipelineDescriptor": @[@"computeFunction",@"threadGroupSizeIsMultipleOfThreadExecutionWidth",@"maxTotalThreadsPerThreadgroup",@"stageInputDescriptor",@"buffers",@"supportIndirectCommandBuffers",@"preloadedLibraries",@"linkedFunctions",@"supportAddingBinaryFunctions",@"maxCallStackDepth",@"shaderValidation",@"requiredThreadsPerThreadgroup"],
        @"MTLMeshRenderPipelineDescriptor": @[@"objectFunction",@"meshFunction",@"fragmentFunction",@"maxTotalThreadsPerObjectThreadgroup",@"maxTotalThreadsPerMeshThreadgroup",@"objectThreadgroupSizeIsMultipleOfThreadExecutionWidth",@"meshThreadgroupSizeIsMultipleOfThreadExecutionWidth",@"payloadMemoryLength",@"maxTotalThreadgroupsPerMeshGrid",@"objectBuffers",@"meshBuffers",@"fragmentBuffers",@"rasterSampleCount",@"alphaToCoverageEnabled",@"alphaToOneEnabled",@"rasterizationEnabled",@"maxVertexAmplificationCount",@"colorAttachments",@"depthAttachmentPixelFormat",@"stencilAttachmentPixelFormat",@"supportIndirectCommandBuffers",@"objectLinkedFunctions",@"meshLinkedFunctions",@"fragmentLinkedFunctions",@"shaderValidation",@"requiredThreadsPerObjectThreadgroup",@"requiredThreadsPerMeshThreadgroup"],
        @"MTLRenderPipelineColorAttachmentDescriptor": @[@"pixelFormat",@"blendingEnabled",@"sourceRGBBlendFactor",@"destinationRGBBlendFactor",@"rgbBlendOperation",@"sourceAlphaBlendFactor",@"destinationAlphaBlendFactor",@"alphaBlendOperation",@"writeMask"],
        @"MTLVertexDescriptor": @[@"layouts",@"attributes"],
        @"MTLVertexAttributeDescriptor": @[@"format",@"offset",@"bufferIndex"],
        @"MTLVertexBufferLayoutDescriptor": @[@"stride",@"stepFunction",@"stepRate"],
        @"MTLPipelineBufferDescriptor": @[@"mutability"],
        @"MTLLinkedFunctions": @[@"functions",@"binaryFunctions",@"groups",@"privateFunctions"],
        @"MTLStageInputOutputDescriptor": @[@"layouts",@"attributes",@"indexType",@"indexBufferIndex"],
        @"MTLAttributeDescriptor": @[@"format",@"offset",@"bufferIndex"],
        @"MTLBufferLayoutDescriptor": @[@"stride",@"stepFunction",@"stepRate"],    };
}
/* Explicit public descriptor schema. Unsupported objects make a conservative miss;
   never hash pointer identity, debug descriptions, labels, or archive references. */
static id n48ar_value(id value,unsigned depth) {
    if (!value) return [NSNull null]; if(depth>16) return nil;
    if ([value isKindOfClass:[NSString class]] || [value isKindOfClass:[NSNumber class]]) return value;
    if ([value isKindOfClass:[NSData class]]) return [value base64EncodedStringWithOptions:0];
    if ([value isKindOfClass:[NSArray class]]) {
        NSMutableArray *a=[NSMutableArray array]; for(id x in value) { id v=n48ar_value(x,depth+1); if(!v)return nil; [a addObject:v]; } return a;
    }
    if ([value isKindOfClass:[NSDictionary class]]) {
        NSMutableDictionary *d=[NSMutableDictionary dictionary]; for(id k in value) { if(![k isKindOfClass:[NSString class]])return nil; id v=n48ar_value(value[k],depth+1); if(!v)return nil; d[k]=v; } return d;
    }
    if ([value isKindOfClass:[NSValue class]]) {
        /* The only struct-valued descriptor properties are required thread sizes.
           Avoid padding / opaque NSValue encodings in persisted fingerprints. */
        if(strcmp([value objCType],@encode(MTLSize)))return nil;
        MTLSize z; [value getValue:&z size:sizeof z]; return @[@(z.width),@(z.height),@(z.depth)];
    }
    if ([value respondsToSelector:@selector(bitcodeData)]) {
        // Public constant metadata does not expose specialization values.
        if([value respondsToSelector:@selector(functionConstantsDictionary)] && [[value functionConstantsDictionary] count])return nil;
        NSData *bc=((id(*)(id,SEL))objc_msgSend)(value,@selector(bitcodeData));
        if(![bc isKindOfClass:[NSData class]] || !bc.length)return nil;
        return @{@"air":n48_sha256hex(bc),@"name":[value name] ?: @"",@"type":@([value functionType])};
    }
    NSDictionary *schema=n48ar_schema();
    for(NSString *className in schema) if([value isKindOfClass:NSClassFromString(className)]) {
        NSMutableDictionary *d=[NSMutableDictionary dictionaryWithObject:className forKey:@"class"];
        for(NSString *k in schema[className]) {
            NSString *booleanGetter=[@"is" stringByAppendingString:[k stringByReplacingCharactersInRange:NSMakeRange(0,1) withString:[[k substringToIndex:1] uppercaseString]]];
            if(![value respondsToSelector:NSSelectorFromString(k)] && ![value respondsToSelector:NSSelectorFromString(booleanGetter)])continue; // older system's absent property
            id raw=[value valueForKey:k],v=nil;
            /* reviewer (card probe, Metal 69): "supportIndirectCommandBuffers" also ends in "Buffers" but is a BOOL: indexing it threw, and every descriptor failed to fingerprint */
            if([k isEqual:@"colorAttachments"] || [k isEqual:@"attributes"] || [k isEqual:@"layouts"] || [k isEqual:@"buffers"] || ([k hasSuffix:@"Buffers"] && ![raw isKindOfClass:[NSNumber class]])) {
                NSUInteger count=[k isEqual:@"colorAttachments"]?8:31;
                NSMutableArray *a=[NSMutableArray array];
                for(NSUInteger j=0;j<count;j++) { id element=[raw objectAtIndexedSubscript:j]; id item=n48ar_value(element,depth+1); if(!item)return nil; [a addObject:item]; } v=a;
            } else v=n48ar_value(raw,depth+1);
            if(!v)return nil; d[k]=v;
        }
        return d;
    }
    return nil;
}
static NSData *n48ar_key(id descriptor) {
    @try {
        id tree=n48ar_value(descriptor,0); if(!tree)return nil;
        NSData *json=[NSJSONSerialization dataWithJSONObject:tree options:NSJSONWritingSortedKeys error:NULL];
        if(!json)return nil;
        unsigned char digest[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(json.bytes,(CC_LONG)json.length,digest);
        return [NSData dataWithBytes:digest length:sizeof digest];
    } @catch(NSException *e) { (void)e; return nil; }
}
@interface N48BinaryArchive : NSObject <MTLBinaryArchive> {
@public id dev; NSMutableSet<NSData *> *keys;
}
@property(atomic,copy) NSString *label;
@end
static BOOL n48ar_check(id dev,id descriptor,NSUInteger options,NSError **error) {
    if (!(options & MTLPipelineOptionFailOnBinaryArchiveMiss)) return YES;
    NSData *key=n48ar_key(descriptor);
    NSArray *archives=descriptor && [descriptor respondsToSelector:@selector(binaryArchives)] ? [descriptor binaryArchives] : nil;
    for(id a in archives) if([a isKindOfClass:[N48BinaryArchive class]]) {
        N48BinaryArchive *archive=a;
        @synchronized(archive) { if(archive->dev==dev && key && [archive->keys containsObject:key])return YES; }
    }
    if(error)*error=n48ar_error(MTLBinaryArchiveErrorCompilationFailure,@"binary archive miss: this descriptor was not added to a supplied N48 archive");
    return NO;
}
@implementation N48BinaryArchive
- (id<MTLDevice>)device { return dev; }
- (BOOL)add:(id)d kind:(unsigned)kind error:(NSError **)error {
    id descriptor=[d copy]; NSData *key=n48ar_key(descriptor);
    if(!key) { if(error)*error=n48ar_error(3,@"descriptor/function cannot be fingerprinted (AIR and supported public descriptors required)"); return NO; }
    NSError *e=nil; id pipeline=nil;
    N48_LK_SCOPE;
    if(kind==0) {
        MTLRenderPipelineDescriptor *r=descriptor;
        N48_RSC_SCOPE((uint32_t)(r.rasterSampleCount ?: 1)); n48x_linkage_render(r);
        for(unsigned i=0;i<2;i++) {
            id fn=i?r.fragmentFunction:r.vertexFunction; const char *stage=i?"fragment":"vertex";
            if(!n48_spv_lookup(fn,stage,NULL,NULL,NULL) && n48x_active()) (void)n48x_translate_fn(fn,stage,n48_now()+(uint64_t)N48G_SYNC_WAIT_MS*1000000ull);
        }
        pipeline=[[N48RenderPipelineState alloc] initWithDevice:dev descriptor:r noFallback:YES error:&e];
    } else if(kind==1) {
        MTLComputePipelineDescriptor *c=descriptor; n48x_linkage_compute(c);
        if(!n48_spv_lookup(c.computeFunction,"kernel",NULL,NULL,NULL) && n48x_active()) (void)n48x_translate_fn(c.computeFunction,"kernel",n48_now()+(uint64_t)N48G_SYNC_WAIT_MS*1000000ull);
        pipeline=[[N48ComputePipelineState alloc] initWithDevice:dev function:c.computeFunction error:&e];
    } else {
        if(n48_m3_status()!=N48M3_ENABLED) { if(error)*error=n48ar_error(3,@"mesh compilation requires the existing Metal 3 capability"); return NO; }
        if (@available(macOS 13.0, *)) pipeline=[dev newRenderPipelineStateWithMeshDescriptor:descriptor options:0 reflection:NULL error:&e];
    }
    if(!pipeline) { if(error)*error=n48ar_error(3,e.localizedDescription ?: @"archive pipeline compilation failed"); return NO; }
    @synchronized(self) {
        if(keys.count>=N48AR_MAX_KEYS && ![keys containsObject:key]) { if(error)*error=n48ar_error(4,@"archive membership limit reached"); return NO; }
        [keys addObject:key];
    }
    return YES;
}
- (BOOL)addRenderPipelineFunctionsWithDescriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)e { return [self add:d kind:0 error:e]; }
- (BOOL)addComputePipelineFunctionsWithDescriptor:(MTLComputePipelineDescriptor *)d error:(NSError **)e { return [self add:d kind:1 error:e]; }
- (BOOL)addMeshRenderPipelineFunctionsWithDescriptor:(MTLMeshRenderPipelineDescriptor *)d error:(NSError **)e API_AVAILABLE(macos(15.0)) { return [self add:d kind:2 error:e]; }
- (BOOL)addTileRenderPipelineFunctionsWithDescriptor:(MTLTileRenderPipelineDescriptor *)d error:(NSError **)e { (void)d; if(e)*e=n48ar_error(3,@"tile pipelines are not supported by this bundle"); return NO; }
- (BOOL)addLibraryWithDescriptor:(MTLStitchedLibraryDescriptor *)d error:(NSError **)e { (void)d; if(e)*e=n48ar_error(3,@"standalone stitched library compilation is not supported; add a supported linked pipeline"); return NO; }
- (BOOL)addFunctionWithDescriptor:(MTLFunctionDescriptor *)d library:(id<MTLLibrary>)l error:(NSError **)e { (void)d; (void)l; if(e)*e=n48ar_error(3,@"standalone visible/intersection binary functions are not supported; add a supported linked pipeline"); return NO; }
/* Metal 224: Metal's own function cache (MultiLevelFunctionCache: specialized functions, e.g. the VectorKit shaders of Maps) asks every
   binary archive of a function descriptor for a ready-made function, with private selectors of Apple's archive class. An N48 archive keeps
   fingerprints, not compiled functions: it answers "not here" and Metal compiles the function as it would without the archive. Any other
   private selector of Apple's archive gets a zero answer instead of an "unrecognized selector" exception that ends the application. */
- (id)newSpecializedFunctionWithHash:(const void *)hash libraryPath:(NSString *)path { (void)hash; (void)path; return nil; }
- (id)newStitchedLibraryWithKey:(const void *)key descriptors:(const void *)d { (void)key; (void)d; return nil; }
- (void *)findProgramObjectForFunction:(const void *)h { (void)h; return NULL; }
- (void *)programObjectForFunction:(const void *)h { (void)h; return NULL; }
- (NSMethodSignature *)methodSignatureForSelector:(SEL)sel {
    NSMethodSignature *m=[super methodSignatureForSelector:sel]; if(m)return m;
    Method am=class_getInstanceMethod(NSClassFromString(@"_MTLBinaryArchive"),sel);
    if(!am || !method_getTypeEncoding(am))return nil;
    @try { m=[NSMethodSignature signatureWithObjCTypes:method_getTypeEncoding(am)]; } @catch(NSException *e) { (void)e; m=nil; }
    if(m) N48LOG("Metal 224: N48BinaryArchive: Apple archive selector %s answered with zeros", sel_getName(sel));
    return m;
}
- (void)forwardInvocation:(NSInvocation *)inv {
    NSUInteger n=inv.methodSignature.methodReturnLength;
    if(n) { void *z=calloc(1,n); if(z) { [inv setReturnValue:z]; free(z); } }
}
- (BOOL)serializeToURL:(NSURL *)url error:(NSError **)error {
    if(!url.isFileURL) { if(error)*error=n48ar_error(1,@"archive requires a file URL"); return NO; }
    NSMutableData *file;
    @synchronized(self) {
        NSArray *sorted=[[keys allObjects] sortedArrayUsingComparator:^NSComparisonResult(NSData *a,NSData *b) { int c=memcmp(a.bytes,b.bytes,N48AR_KEY); return c<0?NSOrderedAscending:c>0?NSOrderedDescending:NSOrderedSame; }];
        file=[NSMutableData dataWithLength:N48AR_HEADER+sorted.count*N48AR_KEY];
        uint8_t *p=file.mutableBytes; NSUInteger i=0;
        for(NSData *key in sorted) { memcpy(p+N48AR_HEADER+i*N48AR_KEY,key.bytes,N48AR_KEY); i++; }
        n48ar_seal(p,(uint32_t)sorted.count);
    }
    NSError *e=nil; BOOL ok=[file writeToURL:url options:NSDataWritingAtomic error:&e];
    if(!ok && error)*error=n48ar_error(4,e.localizedDescription ?: @"archive write failed"); return ok;
}
@end
@implementation Navi48Device (N48Archive)
- (id)newBinaryArchiveWithDescriptor:(MTLBinaryArchiveDescriptor *)d error:(NSError **)error {
    N48BinaryArchive *a=[N48BinaryArchive new]; a->dev=self; a->keys=[NSMutableSet set];
    if(!d) { if(error)*error=n48ar_error(1,@"missing archive descriptor"); return nil; }
    if(d.url) {
        /* Bounded copied read: no mmap SIGBUS if another process truncates the
           file, and no allocation based on an attacker-controlled length. */
        int fd=d.url.isFileURL?open(d.url.fileSystemRepresentation,O_RDONLY|O_CLOEXEC|O_NONBLOCK):-1;
        struct stat st; const NSUInteger cap=N48AR_HEADER+N48AR_MAX_KEYS*N48AR_KEY;
        if(fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<0 || (uint64_t)st.st_size>cap) {
            if(fd>=0)close(fd); if(error)*error=n48ar_error(1,@"archive URL missing, not a regular local file, or oversized"); return nil;
        }
        NSMutableData *data=[NSMutableData dataWithLength:cap+1]; size_t done=0; BOOL readOK=YES;
        while(done<cap+1) {
            ssize_t n=read(fd,(uint8_t *)data.mutableBytes+done,cap+1-done);
            if(n<0 && errno==EINTR)continue;
            if(n<0) { readOK=NO; break; } if(!n)break; done+=(size_t)n;
        }
        close(fd); data.length=done;
        if(!readOK) { if(error)*error=n48ar_error(1,@"archive read failed"); return nil; }
        uint32_t count=0; int rc=n48ar_parse(data.bytes,data.length,&count);
        if(rc) { if(error)*error=n48ar_error(rc,rc==2?@"unsupported archive version or elements":@"invalid N48 archive (foreign, truncated or corrupt)"); return nil; }
        const uint8_t *p=data.bytes;
        for(uint32_t i=0;i<count;i++) [a->keys addObject:[NSData dataWithBytes:p+N48AR_HEADER+i*N48AR_KEY length:N48AR_KEY]];
    }
    return a;
}
@end
