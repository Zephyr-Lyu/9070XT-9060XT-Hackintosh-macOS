// dump.h: prints MTLBinding / MTLArgument objects in one canonical text form (used to compare Apple's reflection with ours).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static void d_type(NSMutableString *o, MTLType *t, int depth);
static void d_struct(NSMutableString *o, MTLStructType *st, int depth) {
    for (MTLStructMember *m in st.members) {
        [o appendFormat:@"%*s.%@ @%lu dt%lu idx%lu", depth * 2, "", m.name, (unsigned long)m.offset, (unsigned long)m.dataType, (unsigned long)m.argumentIndex];
        if (m.dataType == MTLDataTypeArray) { MTLArrayType *a = m.arrayType; [o appendFormat:@" array[%lu] el dt%lu stride %lu argStride %lu", (unsigned long)a.arrayLength, (unsigned long)a.elementType, (unsigned long)a.stride, (unsigned long)a.argumentIndexStride];
            [o appendString:@"\n"]; if (a.elementStructType) d_struct(o, a.elementStructType, depth + 1); if (a.elementArrayType) [o appendFormat:@"%*s(nested array)\n", depth * 2 + 2, ""]; continue; }
        [o appendString:@"\n"];
        if (m.dataType == MTLDataTypeStruct && m.structType) d_struct(o, m.structType, depth + 1);
    }
}
static void d_type(NSMutableString *o, MTLType *t, int depth) { if ([t isKindOfClass:[MTLStructType class]]) d_struct(o, (MTLStructType *)t, depth); }
static NSString *d_bindings(NSArray *bs) {
    NSMutableString *o = [NSMutableString string];
    for (id<MTLBinding> b in [bs sortedArrayUsingComparator:^NSComparisonResult(id<MTLBinding> x, id<MTLBinding> y) { return x.type != y.type ? (x.type < y.type ? -1 : 1) : x.index < y.index ? -1 : x.index > y.index; }]) {
        [o appendFormat:@"%@ type%lu index%lu access%lu used%d arg%d", b.name, (unsigned long)b.type, (unsigned long)b.index, (unsigned long)b.access, (int)b.isUsed, (int)b.isArgument];
        MTLArgument *a = (MTLArgument *)b;
        [o appendFormat:@" | arg: type%lu active%d arrayLength%lu", (unsigned long)a.type, (int)a.isActive, (unsigned long)a.arrayLength];
        if (b.type == MTLBindingTypeBuffer) { id<MTLBufferBinding> bb = (id)b;
            [o appendFormat:@" | buffer size%lu align%lu dt%lu struct%d ptr%d", (unsigned long)bb.bufferDataSize, (unsigned long)bb.bufferAlignment, (unsigned long)bb.bufferDataType, bb.bufferStructType != nil, bb.bufferPointerType != nil];
            if (bb.bufferPointerType) { MTLPointerType *p = bb.bufferPointerType; [o appendFormat:@" (ptr el dt%lu access%lu align%lu size%lu argbuf%d)", (unsigned long)p.elementType, (unsigned long)p.access, (unsigned long)p.alignment, (unsigned long)p.dataSize, (int)p.elementIsArgumentBuffer]; }
            [o appendString:@"\n"]; if (bb.bufferStructType) d_struct(o, bb.bufferStructType, 1);
        } else if (b.type == MTLBindingTypeTexture) { id<MTLTextureBinding> tb = (id)b;
            [o appendFormat:@" | texture type%lu dt%lu depth%d arrayLength%lu\n", (unsigned long)tb.textureType, (unsigned long)tb.textureDataType, (int)tb.isDepthTexture, (unsigned long)tb.arrayLength];
        } else [o appendString:@"\n"];
    }
    return o;
}
