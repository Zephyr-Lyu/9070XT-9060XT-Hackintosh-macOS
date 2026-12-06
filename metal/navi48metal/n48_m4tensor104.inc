/* M104 storage-only tensors. Tensor shader and ML bindings remain separate. */
#include "n48_m4tensor104.h"
API_AVAILABLE(macos(26.0))
@interface N48M104Tensor : NSObject {
@public N48Buffer *backing,*record;NSUInteger offset;BOOL view;MTLTensorDescriptor *descriptor;n48m104_tensor_layout layout;NSString *name;
}
@end
// Metal 265: tensors by gpuResourceID (the record's address), weak: the argument table and the machine-learning encoder find the tensor again.
static NSMapTable *n48_ml265_tensors(void) { static NSMapTable *t; static dispatch_once_t once; dispatch_once(&once,^{ t=[NSMapTable strongToWeakObjectsMapTable]; }); return t; }
// Metal 266: tensors in shaders. Kill: /private/tmp/n48m-notensor266 (a tensor slot binds nothing, as in Metal 265).
static BOOL n48t266_on(void) { static BOOL on; static dispatch_once_t once; dispatch_once(&once,^{ on = access("/private/tmp/n48m-notensor266", F_OK) != 0; }); return on; }
static id n48_t266_record(id tensor) { if(@available(macOS 26.0,*)){ if(!n48t266_on() || ![tensor isKindOfClass:[N48M104Tensor class]]) return nil; N48M104Tensor *t=tensor; @synchronized(t){ return t->record; } } return nil; }
// Metal 265: MPSGraph reads an ML tensor as rows x row pitch, so the last row's padding must exist too.
static uint64_t n48_ml265_full(const n48m104_tensor_layout *p, MTLTensorDescriptor *d) API_AVAILABLE(macos(26.0)) {
    if (!(d.usage & MTLTensorUsageMachineLearning) || p->rank < 2) return p->span;
    uint64_t full = p->strides[p->rank - 1] * p->dimensions[p->rank - 1] * p->bytes;
    return full > p->span ? full : p->span;
}
static id n48_ml265_tensor_lookup(uint64_t value, id device) {
    if(!value)return nil; NSMapTable *t=n48_ml265_tensors(); id found; @synchronized(t){ found=[t objectForKey:@(value)]; }
    return found && [(id<MTLResource>)found device]==device ? found : nil;
}
API_AVAILABLE(macos(26.0))
static BOOL n48_m104_extents(MTLTensorExtents *e,unsigned rank,uint64_t values[16]) {
    if(!e || e.rank!=rank)return NO;for(unsigned i=0;i<rank;i++){NSInteger n=[e extentAtDimensionIndex:i];if(n<0)return NO;values[i]=(uint64_t)n;}return YES;
}
// Metal 271: int4 / uint4 tensors (MTLTensorDataTypeInt4 = 143, UInt4 = 144, macOS 26.4): two elements per byte, element 2i in the low
// 4 bits of byte i. The layout counts elements (bytes = 1), span is in bytes; shaders get the element offset (matmul2d's n48q4).
// Not for machine learning (MPSGraph) or tensor-to-tensor copies.
API_AVAILABLE(macos(26.0))
static BOOL n48_m271_q4(MTLTensorDescriptor *d) { const NSInteger t=(NSInteger)d.dataType; return (t==143 || t==144) && access("/private/tmp/n48m-noint4271",F_OK)!=0; }
API_AVAILABLE(macos(26.0))
static BOOL n48_m104_tensor_layout(MTLTensorDescriptor *d,BOOL view,n48m104_tensor_layout *p) {
    if(![d isKindOfClass:[MTLTensorDescriptor class]] || !d.dimensions || d.dimensions.rank>16 || (!view&&d.strides) || (d.usage&~7u))return NO;
    if(n48_m271_q4(d)) {
        uint64_t dims[16]={0},strides[16]={0};unsigned rank=(unsigned)d.dimensions.rank;
        if((d.usage&MTLTensorUsageMachineLearning) || !n48_m104_extents(d.dimensions,rank,dims) || (d.strides&&!n48_m104_extents(d.strides,rank,strides)))return NO;
        if(!n48m104_tensor_layout_make(p,rank,1,dims,d.strides?strides:NULL,0))return NO;
        p->span=(p->span+1)/2;return YES;
    }
    unsigned bytes=0;switch(d.dataType){case MTLTensorDataTypeFloat32:case MTLTensorDataTypeInt32:case MTLTensorDataTypeUInt32:bytes=4;break;case MTLTensorDataTypeFloat16:case MTLTensorDataTypeBFloat16:case MTLTensorDataTypeInt16:case MTLTensorDataTypeUInt16:bytes=2;break;case MTLTensorDataTypeInt8:case MTLTensorDataTypeUInt8:bytes=1;break;default:return NO;}
    uint64_t dims[16]={0},strides[16]={0};unsigned rank=(unsigned)d.dimensions.rank;
    if(!n48_m104_extents(d.dimensions,rank,dims) || (d.strides&&!n48_m104_extents(d.strides,rank,strides)))return NO;
    return n48m104_tensor_layout_make(p,rank,bytes,dims,d.strides?strides:NULL,(d.usage&MTLTensorUsageMachineLearning)!=0);
}
API_AVAILABLE(macos(26.0))
static MTLTensorExtents *n48_m104_tensor_extents(unsigned rank,const uint64_t values[16]) {
    NSInteger v[16];for(unsigned i=0;i<rank;i++){if(values[i]>NSIntegerMax)return nil;v[i]=(NSInteger)values[i];}return [[MTLTensorExtents alloc]initWithRank:rank values:v];
}
API_AVAILABLE(macos(26.0))
static id n48_m104_tensor_create(id device,MTLTensorDescriptor *input,N48Buffer *buffer,NSUInteger offset,NSError **error) {
    if(n48_m4_status()!=N48M4_ENABLED)return nil;
    MTLTensorDescriptor *d=[input copy];n48m104_tensor_layout p;
    if(!n48_m104_tensor_layout(d,buffer!=nil,&p) || p.span>NSUIntegerMax || (buffer && ((d.usage&MTLTensorUsageMachineLearning && offset) || offset%p.bytes || offset>buffer.length || p.span>buffer.length-offset))){if(error)*error=n48_err(104,@"M104 invalid tensor layout/type/stride/buffer extent (sub-byte types remain unsupported)");return nil;}
    N48Buffer *storage=buffer ?: [[N48Buffer alloc]initWithDevice:device length:n48_ml265_full(&p,d) options:d.resourceOptions error:error];if(!storage)return nil;
    N48M104Tensor *t=[N48M104Tensor new];t->backing=storage;t->offset=offset;t->view=buffer!=nil;t->descriptor=d;t->layout=p;if(error)*error=nil;return t;
}
API_AVAILABLE(macos(26.0))
static MTLSizeAndAlign n48_m104_tensor_size(MTLTensorDescriptor *d) {
    n48m104_tensor_layout p;return n48_m104_tensor_layout(d,YES,&p)?(MTLSizeAndAlign){n48_ml265_full(&p,d),p.bytes}:(MTLSizeAndAlign){0,0};
}
@implementation N48M104Tensor
- (BOOL)conformsToProtocol:(Protocol *)p {return p==@protocol(MTLTensor)||p==@protocol(MTLResource)||[super conformsToProtocol:p];}
- (id)device{return backing.device;}
- (NSString *)label{return name;}
- (void)setLabel:(NSString *)label{name=[label copy];}
- (id)buffer{return view?backing:nil;}
- (NSUInteger)bufferOffset{return view?offset:0;}
- (MTLTensorExtents *)strides{return view?n48_m104_tensor_extents(layout.rank,layout.strides):nil;}
- (MTLTensorExtents *)dimensions{return n48_m104_tensor_extents(layout.rank,layout.dimensions);}
- (MTLTensorDataType)dataType{return descriptor.dataType;}
- (MTLTensorUsage)usage{return descriptor.usage;}
- (NSUInteger)allocatedSize{return backing.allocatedSize;}
- (MTLStorageMode)storageMode{return backing.storageMode;}
- (MTLCPUCacheMode)cpuCacheMode{return backing.cpuCacheMode;}
- (MTLHazardTrackingMode)hazardTrackingMode{return backing.hazardTrackingMode;}
- (MTLResourceOptions)resourceOptions{return backing.resourceOptions;}
- (id)heap{return backing.heap;}
- (NSUInteger)heapOffset{return backing.heapOffset+offset;}
- (BOOL)isAliasable{return backing.isAliasable;}
- (void)makeAliasable{[backing makeAliasable];}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)s{return [backing setPurgeableState:s];}
- (MTLResourceID)gpuResourceID {
    @synchronized(self){if(!record){record=[[N48Buffer alloc]initWithDevice:backing.device length:sizeof(layout)+16 options:0 error:NULL];if(!record)return (MTLResourceID){0};uint64_t header[2]={[backing n48M3Address]+offset,(uint64_t)descriptor.dataType};memcpy(record.contents,header,16);memcpy((uint8_t *)record.contents+16,&layout,sizeof layout);NSMapTable *t265=n48_ml265_tensors();@synchronized(t265){[t265 setObject:self forKey:@([record n48M3Address])];}}return (MTLResourceID){[record n48M3Address]};}
}
- (void)n48Transfer:(void *)bytes strides:(MTLTensorExtents *)strides origin:(MTLTensorExtents *)origin dimensions:(MTLTensorExtents *)dimensions write:(BOOL)write {
    uint64_t o[16]={0},d[16]={0},s[16]={0},start=0,count=0;n48m104_tensor_layout host;
    BOOL valid=backing.storageMode!=MTLStorageModePrivate && backing.contents && bytes && n48_m104_extents(origin,layout.rank,o) && n48_m104_extents(dimensions,layout.rank,d) && n48_m104_extents(strides,layout.rank,s) && n48m104_tensor_slice(&layout,o,d,&start,&count);
    if(valid && !count)return;
    valid=valid && n48m104_tensor_layout_make(&host,layout.rank,layout.bytes,d,s,2);
    if(valid)for(unsigned i=1;i<layout.rank;i++)if(s[i]<s[i-1]*d[i-1])valid=NO;
    if(!valid){[NSException raise:NSInvalidArgumentException format:@"M104 invalid tensor CPU slice/strides or private storage"];return;}
    if(n48_m271_q4(descriptor)) {
        // 4-bit elements: start and the element offsets count elements; both sides pack two per byte, low 4 bits first
        uint8_t *g=(uint8_t *)backing.contents+offset,*c=(uint8_t *)bytes;
        for(uint64_t i=0;i<count;i++){const uint64_t a=start+n48m104_tensor_element(&layout,d,i),b=n48m104_tensor_element(&host,d,i);
            uint8_t *to=write?g+a/2:c+b/2;const uint64_t tn=write?a&1:b&1;const uint8_t v=write?(c[b/2]>>((b&1)*4))&15:(g[a/2]>>((a&1)*4))&15;
            *to=(uint8_t)((*to&~(15u<<(tn*4)))|(v<<(tn*4)));}
        return;
    }
    for(uint64_t i=0;i<count;i++){void *gpu=(uint8_t *)backing.contents+offset+start+n48m104_tensor_element(&layout,d,i);void *cpu=(uint8_t *)bytes+n48m104_tensor_element(&host,d,i);if(write)memcpy(gpu,cpu,layout.bytes);else memcpy(cpu,gpu,layout.bytes);}
}
- (void)replaceSliceOrigin:(MTLTensorExtents *)o sliceDimensions:(MTLTensorExtents *)d withBytes:(const void *)bytes strides:(MTLTensorExtents *)s {[self n48Transfer:(void *)bytes strides:s origin:o dimensions:d write:YES];}
- (void)getBytes:(void *)bytes strides:(MTLTensorExtents *)s fromSliceOrigin:(MTLTensorExtents *)o sliceDimensions:(MTLTensorExtents *)d {[self n48Transfer:bytes strides:s origin:o dimensions:d write:NO];}
@end
@implementation N48Buffer (M104Tensor)
- (id<MTLTensor>)newTensorWithDescriptor:(MTLTensorDescriptor *)d offset:(NSUInteger)o error:(NSError **)error API_AVAILABLE(macos(26.0)) {
    N48_M4_GUARD(nil);return n48_m104_tensor_create(self.device,d,self,o,error);
}
@end
