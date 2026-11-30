API_AVAILABLE(macos(26.0))
static NSArray *n48_m95_functions(NSArray *descriptors,id<MTLDevice> device,NSError **error) {
    if(descriptors && ![descriptors isKindOfClass:[NSArray class]]) { if(error)*error=n48_m4_error(@selector(newCompilerWithDescriptor:error:),@"M95 static candidates must be an array");return nil; }
    NSMutableArray *result=[NSMutableArray array];
    for(MTL4FunctionDescriptor *descriptor in descriptors) {
        if(![descriptor isKindOfClass:[MTL4LibraryFunctionDescriptor class]]) { if(error)*error=n48_m4_error(@selector(newCompilerWithDescriptor:error:),@"M95 static link requires library function descriptors");return nil; }
        MTL4LibraryFunctionDescriptor *d=(id)descriptor;
        id<MTLFunction> function=d.name.length && d.library.device==device?[d.library newFunctionWithName:d.name]:nil;
        if(!function || (function.functionType!=MTLFunctionTypeVisible && function.functionType!=MTLFunctionTypeIntersection)) { if(error)*error=n48_m4_error(@selector(newCompilerWithDescriptor:error:),@"M95 missing/foreign/non-callable linked function");return nil; }
        [result addObject:function];
    }
    return result;
}
API_AVAILABLE(macos(26.0))
static MTLLinkedFunctions *n48_m95_link(MTL4StaticLinkingDescriptor *descriptor,id<MTLDevice> device,NSError **error) {
    MTLLinkedFunctions *links=[MTLLinkedFunctions new];
    links.functions=n48_m95_functions(descriptor.functionDescriptors,device,error);if(!links.functions)return nil;
    links.privateFunctions=n48_m95_functions(descriptor.privateFunctionDescriptors,device,error);if(!links.privateFunctions)return nil;
    NSMutableDictionary *groups=[NSMutableDictionary dictionary];
    for(NSString *key in descriptor.groups) { NSArray *group=n48_m95_functions(descriptor.groups[key],device,error);if(!group)return nil;groups[key]=group; }
    links.groups=groups;return links;
}
