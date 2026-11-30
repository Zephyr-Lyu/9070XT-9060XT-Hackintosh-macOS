#include "n48_m4script100.inc"
/* M95: the native task-16 archive format and exact n48ar_key are shared. */
API_AVAILABLE(macos(26.0))
@interface N48M95Serializer : NSObject<MTL4PipelineDataSetSerializer> {
@public N48BinaryArchive *archive;
    NSUInteger configuration; N48M100ScriptStore *scripts;
}
- (BOOL)capture:(id)descriptor original:(id)original dynamic:(id)dynamic error:(NSError **)error;
@end
@implementation N48M95Serializer
- (BOOL)capture:(id)descriptor original:(id)original dynamic:(id)dynamic error:(NSError **)error {
    NSData *entry=(configuration&1)?n48_m100_script_capture(original,dynamic,error):nil;
    if((configuration&1) && !entry)return NO;
    NSData *key=(configuration&2)?n48ar_key(descriptor):nil;
    if((configuration&2) && !key){if(error)*error=n48ar_error(3,@"M100 pipeline cannot be fingerprinted");return NO;}
    @synchronized(self) {
        if(key && archive->keys.count>=N48AR_MAX_KEYS && ![archive->keys containsObject:key]){if(error)*error=n48ar_error(4,@"M100 archive full");return NO;}
        if(entry && ![scripts add:entry error:error])return NO;
        if(key)[archive->keys addObject:key];if(error)*error=nil;return YES;
    }
}
- (BOOL)serializeAsArchiveAndFlushToURL:(NSURL *)url error:(NSError **)error {
    @synchronized(self) {
        if(!(configuration&2)){if(error)*error=n48ar_error(3,@"M100 CaptureBinaries was not configured");return NO;}
        if(![archive serializeToURL:url error:error])return NO;
        [scripts flush];
        [archive->keys removeAllObjects];return YES;
    }
}
- (NSData *)serializeAsPipelinesScriptWithError:(NSError **)error {
    @synchronized(self) {
        if(!(configuration&1)){if(error)*error=n48ar_error(3,@"M100 CaptureDescriptors was not configured");return nil;}
        return [scripts serialize:error];
    }
}
@end
API_AVAILABLE(macos(26.0))
static id n48_m95_archive_pipeline(id device,id descriptor,id dynamic,id archive,BOOL compute,NSError **error);
API_AVAILABLE(macos(26.0))
@interface N48M95Archive : NSObject<MTL4Archive> {
@public N48BinaryArchive *archive;
}
@property(atomic,copy) NSString *label;
@end
@implementation N48M95Archive
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)descriptor error:(NSError **)error {
    return n48_m95_archive_pipeline(archive->dev,descriptor,nil,self,YES,error);
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)descriptor dynamicLinkingDescriptor:(MTL4PipelineStageDynamicLinkingDescriptor *)dynamic error:(NSError **)error {
    return n48_m95_archive_pipeline(archive->dev,descriptor,dynamic,self,YES,error);
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)descriptor error:(NSError **)error {
    return n48_m95_archive_pipeline(archive->dev,descriptor,nil,self,NO,error);
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)descriptor dynamicLinkingDescriptor:(MTL4RenderPipelineDynamicLinkingDescriptor *)dynamic error:(NSError **)error {
    return n48_m95_archive_pipeline(archive->dev,descriptor,dynamic,self,NO,error);
}
- (id<MTL4BinaryFunction>)newBinaryFunctionWithDescriptor:(MTL4BinaryFunctionDescriptor *)descriptor error:(NSError **)error {
    (void)descriptor;if(error)*error=n48ar_error(3,@"M95 standalone binary functions are unavailable");return nil;
}
@end
API_AVAILABLE(macos(26.0))
static BOOL n48_m95_lookup(id device,id descriptor,MTL4CompilerTaskOptions *options,BOOL required,NSError **error) {
    NSData *key=n48ar_key(descriptor);BOOL hit=NO;
    for(N48M95Archive *a in options.lookupArchives) {
        if(![a isKindOfClass:[N48M95Archive class]] || a->archive->dev!=device) { if(error)*error=n48ar_error(3,@"M95 foreign lookup archive");return NO; }
        @synchronized(a->archive) { hit|=key && [a->archive->keys containsObject:key]; }
    }
    if(required && !hit){if(error)*error=n48ar_error(3,@"M95 archive miss");return NO;}
    if(options.lookupArchives.count)N48LOG("M95 archive lookup %s (task-16 descriptor key)",hit?"HIT":"MISS");
    return YES;
}
