// n48_airrefl_objc.inc - Metal 177: the MTLBinding / MTLArgument objects for a stripped library's function, built from n48_airrefl.h.
// They answer what Apple's own reflection answers (checked field by field against lol-test/truth_*.txt in test-airrefl.m): one object is
// both an MTLArgument (vertexArguments, ...) and an MTLBufferBinding / MTLTextureBinding (vertexBindings, ...), like Apple's.
#import <Metal/Metal.h>
#include "n48_airrefl.h"

@interface N48ARMember : MTLStructMember { @public NSString *_n; NSUInteger _off, _idx; MTLDataType _dt; MTLStructType *_st; MTLArrayType *_at; }
@end
@implementation N48ARMember
- (NSString *)name { return _n; }
- (NSUInteger)offset { return _off; }
- (MTLDataType)dataType { return _dt; }
- (MTLStructType *)structType { return _st; }
- (MTLArrayType *)arrayType { return _at; }
- (MTLTextureReferenceType *)textureReferenceType { return nil; }
- (MTLPointerType *)pointerType { return nil; }
- (NSUInteger)argumentIndex { return _idx; }
@end
@interface N48ARStruct : MTLStructType { @public NSArray<MTLStructMember *> *_m; }
@end
@implementation N48ARStruct
- (MTLDataType)dataType { return MTLDataTypeStruct; }
- (NSArray<MTLStructMember *> *)members { return _m; }
- (MTLStructMember *)memberByName:(NSString *)name { for (MTLStructMember *m in _m) if ([m.name isEqualToString:name]) return m; return nil; }
@end
@interface N48ARArray : MTLArrayType { @public MTLDataType _el; NSUInteger _len, _stride; MTLStructType *_est; }
@end
@implementation N48ARArray
- (MTLDataType)dataType { return MTLDataTypeArray; }
- (MTLDataType)elementType { return _el; }
- (NSUInteger)arrayLength { return _len; }
- (NSUInteger)stride { return _stride; }
- (NSUInteger)argumentIndexStride { return 0; }
- (MTLStructType *)elementStructType { return _est; }
- (MTLArrayType *)elementArrayType { return nil; }
- (MTLTextureReferenceType *)elementTextureReferenceType { return nil; }
- (MTLPointerType *)elementPointerType { return nil; }
@end
@interface N48ARPointer : MTLPointerType { @public MTLDataType _el; MTLBindingAccess _acc; NSUInteger _align, _size; MTLStructType *_est; BOOL _const; }
@end
@implementation N48ARPointer
- (MTLDataType)dataType { return MTLDataTypePointer; }
- (MTLDataType)elementType { return _el; }
- (MTLArgumentAccess)access { return (MTLArgumentAccess)_acc; }
- (NSUInteger)alignment { return _align; }
- (NSUInteger)dataSize { return _size; }
- (BOOL)elementIsArgumentBuffer { return NO; }
- (MTLStructType *)elementStructType { return _est; }
- (MTLArrayType *)elementArrayType { return nil; }
- (BOOL)isConstantBuffer { return _const; }   // Metal 219: Apple's OpenCL tells __constant from __global pointers by this
@end
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-property-implementation"
#pragma clang diagnostic ignored "-Wincompatible-property-type"
#pragma clang diagnostic ignored "-Wprotocol"
@interface N48ARBinding : MTLArgument <MTLBufferBinding, MTLTextureBinding> {
    @public NSString *_n; NSUInteger _type, _acc, _idx, _len, _align, _size, _ttype; MTLDataType _bdt, _tdt; BOOL _depth, _byval;
    MTLStructType *_st; MTLPointerType *_ptr;
}
@end
@implementation N48ARBinding
- (NSString *)name { return _n; }
- (MTLBindingType)type { return _byval ? (MTLBindingType)22 : (MTLBindingType)_type; }   // Metal 219: 22 = OpenCL by-value argument (GLD's classification)
- (id)dataTypeDescription { return _ptr; }   // Metal 219: GLD asks it for isConstantBuffer
- (MTLBindingAccess)access { return (MTLBindingAccess)_acc; }
- (NSUInteger)index { return _idx; }
- (BOOL)isActive { return YES; }
- (BOOL)isUsed { return YES; }
- (BOOL)used { return YES; }
- (BOOL)isArgument { return YES; }
- (BOOL)argument { return YES; }
- (NSUInteger)arrayLength { return _len; }
- (NSUInteger)bufferAlignment { return _align; }
- (NSUInteger)bufferDataSize { return _size; }
- (MTLDataType)bufferDataType { return _bdt; }
- (MTLStructType *)bufferStructType { return _st; }
- (MTLPointerType *)bufferPointerType { return _ptr; }
- (NSUInteger)threadgroupMemoryAlignment { return _type == MTLBindingTypeThreadgroupMemory ? _align : 0; }
- (NSUInteger)threadgroupMemoryDataSize { return _type == MTLBindingTypeThreadgroupMemory ? _size : 0; }
- (MTLTextureType)textureType { return (MTLTextureType)_ttype; }
- (MTLDataType)textureDataType { return _tdt; }
- (BOOL)isDepthTexture { return _depth; }
- (BOOL)depthTexture { return _depth; }
- (NSString *)description { return [NSString stringWithFormat:@"<N48ARBinding %@ type %lu index %lu>", _n, (unsigned long)_type, (unsigned long)_idx]; }
@end
#pragma clang diagnostic pop

static MTLDataType n48air_member_dt(const n48air_member *m) {
    if (m->st >= 0) return MTLDataTypeStruct;
    const uint32_t d = n48air_dtype(m->tname);
    return d ? (MTLDataType)d : MTLDataTypeNone;
}
static MTLStructType *n48air_objc_struct(const n48air_fn *f, int si, NSMutableDictionary *made) {
    if (si < 0 || si >= f->nst) return nil;
    N48ARStruct *hit = made[@(si)]; if (hit) return hit;
    N48ARStruct *s = [[N48ARStruct alloc] init]; made[@(si)] = s;
    NSMutableArray *ms = [NSMutableArray array];
    for (int k = 0; k < f->st[si].n; k++) {
        const n48air_member *m = &f->mem[f->st[si].first + k];
        N48ARMember *o = [[N48ARMember alloc] init];
        o->_n = [NSString stringWithUTF8String:m->name] ?: @""; o->_off = m->off; o->_idx = 0;
        MTLStructType *sub = m->st >= 0 ? n48air_objc_struct(f, m->st, made) : nil;
        if (m->count) {
            N48ARArray *a = [[N48ARArray alloc] init];
            a->_el = n48air_member_dt(m); a->_len = m->count; a->_stride = m->size; a->_est = sub;
            o->_dt = MTLDataTypeArray; o->_at = a;
        } else { o->_dt = n48air_member_dt(m); o->_st = sub; }
        [ms addObject:o];
    }
    s->_m = ms;
    return s;
}
// The function's bindings (buffers, textures, samplers), or nil when nothing could be read.
static NSArray *n48air_objc_bindings(const n48air_fn *f) {
    NSMutableArray *out = [NSMutableArray array]; NSMutableDictionary *made = [NSMutableDictionary dictionary];
    for (int i = 0; i < f->narg; i++) {
        const n48air_arg *a = &f->arg[i];
        N48ARBinding *b = [[N48ARBinding alloc] init];
        b->_n = [NSString stringWithUTF8String:a->name] ?: @""; b->_idx = a->index; b->_len = a->count ? a->count : 1;
        if (a->kind == N48AIR_BUFFER) {
            b->_type = MTLBindingTypeBuffer; b->_acc = a->access;
            b->_size = a->size; b->_align = a->addrspace == 2 ? 256 : (a->align ? a->align : 4);
            b->_st = a->st >= 0 ? n48air_objc_struct(f, a->st, made) : nil;
            const uint32_t d = n48air_dtype(a->tname);
            b->_bdt = b->_st ? MTLDataTypeStruct : (d ? (MTLDataType)d : MTLDataTypeNone);
            N48ARPointer *p = [[N48ARPointer alloc] init];
            p->_el = b->_bdt; p->_acc = (MTLBindingAccess)a->access; p->_align = b->_align; p->_size = b->_size; p->_est = b->_st;
            p->_const = a->addrspace == 2; b->_byval = a->byval != 0;   // Metal 219
            b->_ptr = p;
        } else if (a->kind == N48AIR_TGMEM) {   // Metal 218
            b->_type = MTLBindingTypeThreadgroupMemory; b->_acc = 1; b->_size = a->size; b->_align = a->align ? a->align : 4;
            b->_bdt = (MTLDataType)n48air_dtype(a->tname);
        } else if (a->kind == N48AIR_TEXTURE) {
            uint32_t tt, dt; int depth;
            n48air_texture(a->tname, &tt, &dt, &depth);
            b->_type = MTLBindingTypeTexture; b->_acc = a->access; b->_ttype = tt; b->_tdt = (MTLDataType)dt; b->_depth = depth != 0;
        } else {
            b->_type = MTLBindingTypeSampler; b->_acc = 0;
        }
        [out addObject:b];
    }
    return out;
}
