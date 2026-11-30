/* M100 backend descriptor script, version 1. Explicit SDK-derived fields;
 * this is not a claim of Apple's undocumented metal-tt wire compatibility. */
#include "n48_m4script100_schema.inc"
#define N48M100_SCRIPT_MAX_BYTES (64u*1024u*1024u)
static id n48_m100_script_value(id value,unsigned depth) {
    if(!value || value==[NSNull null])return [NSNull null];if(depth>16)return nil;
    if([value isKindOfClass:[NSString class]] || [value isKindOfClass:[NSNumber class]])return [value copy];
    if([value isKindOfClass:[NSArray class]]) {
        NSMutableArray *a=[NSMutableArray array];for(id item in value){id v=n48_m100_script_value(item,depth+1);if(!v)return nil;[a addObject:v];}return a;
    }
    if([value isKindOfClass:[NSDictionary class]]) {
        NSMutableDictionary *d=[NSMutableDictionary dictionary];for(id key in value){if(![key isKindOfClass:[NSString class]])return nil;id v=n48_m100_script_value(value[key],depth+1);if(!v)return nil;d[key]=v;}return d;
    }
    if([value isKindOfClass:[NSValue class]]) {
        if(strcmp([value objCType],@encode(MTLSize)))return nil;
        MTLSize z;[value getValue:&z size:sizeof z];return @[@(z.width),@(z.height),@(z.depth)];
    }
    if([value isKindOfClass:NSClassFromString(@"MTL4LibraryFunctionDescriptor")]) {
        NSString *name=[value valueForKey:@"name"];id library=[value valueForKey:@"library"];
        if(!name.length || !library)return nil;
        id function=((id(*)(id,SEL,id))objc_msgSend)(library,NSSelectorFromString(@"newFunctionWithName:"),name);
        if(!function || ![function respondsToSelector:NSSelectorFromString(@"bitcodeData")])return nil;
        if([function respondsToSelector:NSSelectorFromString(@"functionConstantsDictionary")] && [[function valueForKey:@"functionConstantsDictionary"] count])return nil;
        NSData *air=[function valueForKey:@"bitcodeData"];if(![air isKindOfClass:[NSData class]] || !air.length || air.length>N48M100_SCRIPT_MAX_BYTES/2)return nil;
        return @{@"class":@"MTL4LibraryFunctionDescriptor",@"name":[name copy],@"library":@{@"format":@"air-bitcode",@"data":[air base64EncodedStringWithOptions:0],@"functionType":[function valueForKey:@"functionType"]}};
    }
    NSDictionary *schema=n48_m100_script_schema();
    for(NSString *className in schema)if([value isKindOfClass:NSClassFromString(className)]) {
        NSMutableDictionary *d=[NSMutableDictionary dictionaryWithObject:className forKey:@"class"];
        for(NSString *key in schema[className]) {
            id raw=[value valueForKey:key],v=nil;
            if([key isEqual:@"colorAttachments"] || [key isEqual:@"attributes"] || [key isEqual:@"layouts"]) {
                NSMutableArray *a=[NSMutableArray array];NSUInteger count=[key isEqual:@"colorAttachments"]?8:31;
                for(NSUInteger i=0;i<count;i++){id e=raw?[raw objectAtIndexedSubscript:i]:nil;id item=n48_m100_script_value(e,depth+1);if(!item)return nil;[a addObject:item];}v=a;
            } else v=n48_m100_script_value(raw,depth+1);
            if(!v)return nil;d[key]=v;
        }
        return d;
    }
    return nil;
}
static NSData *n48_m100_script_capture(id descriptor,id dynamic,NSError **error) {
    @try {
        id pipeline=n48_m100_script_value(descriptor,0),link=n48_m100_script_value(dynamic,0);
        if(pipeline && link) {
            NSData *data=[NSJSONSerialization dataWithJSONObject:@{@"pipeline":pipeline,@"dynamicLinkingDescriptor":link} options:NSJSONWritingSortedKeys error:error];
            if(data.length<=N48M100_SCRIPT_MAX_BYTES)return data;
        }
    } @catch(NSException *exception) { (void)exception; }
    if(error)*error=[NSError errorWithDomain:@"N48M100Script" code:1 userInfo:@{NSLocalizedDescriptionKey:@"M100 descriptor script contains unavailable fields, opaque functions, a cycle, or exceeds 64 MiB"}];
    return nil;
}
// Own immutable encoded entries. No descriptors, libraries or pointer identities
// survive capture; subsequent caller mutation cannot change the script.
@interface N48M100ScriptStore : NSObject {
    NSMutableArray<NSData *> *_entries; NSUInteger _bytes;
}
- (BOOL)add:(NSData *)entry error:(NSError **)error;
- (NSData *)serialize:(NSError **)error;
- (void)flush;
@end
@implementation N48M100ScriptStore
- (instancetype)init { if((self=[super init]))_entries=[NSMutableArray array];return self; }
- (BOOL)add:(NSData *)entry error:(NSError **)error {
    @synchronized(self) {
        if(!entry || entry.length>N48M100_SCRIPT_MAX_BYTES-_bytes) {
            if(error)*error=[NSError errorWithDomain:@"N48M100Script" code:2 userInfo:@{NSLocalizedDescriptionKey:@"M100 descriptor capture exceeds 64 MiB"}];return NO;
        }
        [_entries addObject:[entry copy]];_bytes+=entry.length;if(error)*error=nil;return YES;
    }
}
- (NSData *)serialize:(NSError **)error {
    @synchronized(self) {
        NSMutableArray *a=[NSMutableArray array];for(NSData *entry in _entries){id v=[NSJSONSerialization JSONObjectWithData:entry options:0 error:error];if(!v)return nil;[a addObject:v];}
        return [NSJSONSerialization dataWithJSONObject:@{@"format":@"n48.pipeline-script",@"version":@1,@"pipelines":a} options:NSJSONWritingSortedKeys error:error];
    }
}
- (void)flush { @synchronized(self){[_entries removeAllObjects];_bytes=0;} }
@end
