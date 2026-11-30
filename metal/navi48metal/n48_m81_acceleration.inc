/* M81: only triangle geometry has a direct address-range -> M72 mapping here.
 * No AS IDs are invented: M72 deliberately exports gpuResourceID == 0. */
API_AVAILABLE(macos(26.0))
static N48Buffer *n48_m81_buffer_range(MTL4BufferRange range,id device,uint64_t *offset,uint64_t *length) {
    uint64_t off=0;
    N48Buffer *buffer=[[N48M4Registry shared] bufferAtAddress:range.bufferAddress length:range.length==UINT64_MAX?0:range.length device:device offset:&off];
    if(!buffer)return nil;
    if(offset)*offset=off;if(length)*length=range.length==UINT64_MAX?buffer.length-off:range.length;
    return buffer;
}
static id n48_m81_acceleration_descriptor(id input,id device,NSString **reason) {
    if(@available(macOS 26.0,*)) {
#define M81_AS_BAD(why) do{if(reason)*reason=(why);return nil;}while(0)
        if(n48_m4_status()!=N48M4_ENABLED || n48_m3_status()!=N48M3_ENABLED)M81_AS_BAD(@"M81 acceleration adaptation requires both Metal 4 and real Metal 3");
        if([input isKindOfClass:[MTL4InstanceAccelerationStructureDescriptor class]] || [input isKindOfClass:[MTL4IndirectInstanceAccelerationStructureDescriptor class]])return n48_m99_instance_descriptor(input,device,reason);
        if(![input isKindOfClass:[MTL4PrimitiveAccelerationStructureDescriptor class]])M81_AS_BAD(@"M81 only MTL4 primitive triangle AS descriptors are adapted; instance ID records, AABBs, curves and motion are refused");
        MTL4PrimitiveAccelerationStructureDescriptor *d=[input copy];
        if(d.motionKeyframeCount>1)M81_AS_BAD(@"M81 motion geometry is not adapted");
        MTLPrimitiveAccelerationStructureDescriptor *legacy=[MTLPrimitiveAccelerationStructureDescriptor descriptor];
        legacy.usage=d.usage;legacy.motionKeyframeCount=d.motionKeyframeCount;
        legacy.motionStartBorderMode=d.motionStartBorderMode;legacy.motionEndBorderMode=d.motionEndBorderMode;
        legacy.motionStartTime=d.motionStartTime;legacy.motionEndTime=d.motionEndTime;
        NSMutableArray *geometries=[NSMutableArray array],*matrices=[NSMutableArray array];BOOL hasTransforms=NO;
        for(id geometry in d.geometryDescriptors) {
            if([geometry isKindOfClass:[MTL4AccelerationStructureBoundingBoxGeometryDescriptor class]]) {
                MTL4AccelerationStructureBoundingBoxGeometryDescriptor *g=[geometry copy];
                if(g.primitiveDataBuffer.bufferAddress || g.primitiveDataElementSize || g.primitiveDataStride)M81_AS_BAD(@"M95 AABB primitive data is not adapted");
                MTLAccelerationStructureBoundingBoxGeometryDescriptor *b=[MTLAccelerationStructureBoundingBoxGeometryDescriptor descriptor];
                uint64_t offset=0,length=0;
                b.boundingBoxBuffer=(id)n48_m81_buffer_range(g.boundingBoxBuffer,device,&offset,&length);b.boundingBoxBufferOffset=offset;
                if(!b.boundingBoxBuffer || g.boundingBoxStride<24 || g.boundingBoxStride%4 || !n48rt_span(0,g.boundingBoxCount,g.boundingBoxStride,24,length))M81_AS_BAD(@"M95 AABB range/stride invalid");
                b.boundingBoxStride=g.boundingBoxStride;b.boundingBoxCount=g.boundingBoxCount;
                b.intersectionFunctionTableOffset=g.intersectionFunctionTableOffset;b.opaque=g.opaque;
                b.allowDuplicateIntersectionFunctionInvocation=g.allowDuplicateIntersectionFunctionInvocation;if(g.label)b.label=g.label;
                [geometries addObject:b];[matrices addObject:[NSNull null]];continue;
            }
            if(![geometry isKindOfClass:[MTL4AccelerationStructureTriangleGeometryDescriptor class]])M81_AS_BAD(@"M81 only triangle geometry is adapted");
            MTL4AccelerationStructureTriangleGeometryDescriptor *g=[geometry copy];
            if(g.primitiveDataBuffer.bufferAddress || g.primitiveDataElementSize || g.primitiveDataStride)M81_AS_BAD(@"M100 primitive data requires translator support and remains refused");
            MTLAccelerationStructureTriangleGeometryDescriptor *t=[MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
            uint64_t offset=0,length=0;
            t.vertexBuffer=(id)n48_m81_buffer_range(g.vertexBuffer,device,&offset,&length);t.vertexBufferOffset=offset;
            uint64_t stride=g.vertexStride?:12;
            if(!t.vertexBuffer || g.triangleCount>UINT64_MAX/3 || !n48rt_span(0,g.indexBuffer.bufferAddress?1:g.triangleCount*3,stride,12,length))M81_AS_BAD(@"M81 triangle vertex range invalid");
            if(g.indexBuffer.bufferAddress) {
                t.indexBuffer=(id)n48_m81_buffer_range(g.indexBuffer,device,&offset,&length);t.indexBufferOffset=offset;
                uint64_t width=g.indexType==MTLIndexTypeUInt16?2:g.indexType==MTLIndexTypeUInt32?4:0;
                if(!t.indexBuffer || !width || !n48rt_span(0,g.triangleCount*3,width,width,length))M81_AS_BAD(@"M81 triangle index range invalid");
            }
            t.indexType=g.indexType;t.vertexFormat=g.vertexFormat;t.vertexStride=g.vertexStride;t.triangleCount=g.triangleCount;
            t.intersectionFunctionTableOffset=g.intersectionFunctionTableOffset;t.opaque=g.opaque;t.allowDuplicateIntersectionFunctionInvocation=g.allowDuplicateIntersectionFunctionInvocation;
            if(g.label)t.label=g.label;
            if(g.transformationMatrixBuffer.bufferAddress) {
                N48Buffer *matrix=n48_m81_buffer_range(g.transformationMatrixBuffer,device,&offset,&length);
                if(!matrix || offset%4 || length<48 || (g.transformationMatrixLayout!=MTLMatrixLayoutColumnMajor && g.transformationMatrixLayout!=MTLMatrixLayoutRowMajor))M81_AS_BAD(@"M100 transform requires an aligned 48-byte matrix and known layout");
                // Placeholder for native size queries only; never contains the
                // caller's matrix and is never used as encoded transform data.
                N48Buffer *presence=[[N48Buffer alloc]initWithDevice:device length:48 options:0 error:NULL];
                if(!presence)M81_AS_BAD(@"M100 transform presence allocation failed");
                t.transformationMatrixBuffer=(id)presence;t.transformationMatrixBufferOffset=0;t.transformationMatrixLayout=MTLMatrixLayoutRowMajor;
                [matrices addObject:@[matrix,@(offset),@(g.transformationMatrixLayout==MTLMatrixLayoutRowMajor)]];hasTransforms=YES;
            } else [matrices addObject:[NSNull null]];
            [geometries addObject:t];
        }
        legacy.geometryDescriptors=geometries;
        if(hasTransforms){N48M100Geometry *carrier=[N48M100Geometry new];carrier->geometryDescriptor=legacy;carrier->matrices=[matrices copy];carrier.usage=legacy.usage;return carrier;}
        return legacy;
#undef M81_AS_BAD
    }
    if(reason)*reason=@"M81 acceleration descriptors require macOS 26";return nil;
}
