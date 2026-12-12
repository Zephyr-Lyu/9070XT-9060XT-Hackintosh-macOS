//
//  Navi48Metal4.m — Metal 4 objects: registry, argument tables, residency sets.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

// Metal 51 BEGIN objects: gated residency, registries, tables and legacy command adapters.
enum n48m4_status n48_m4_status(void) {
    static dispatch_once_t once;
    static enum n48m4_status status;
    dispatch_once(&once, ^{
        BOOL available = NO;
        if (@available(macOS 26.0, *)) available = YES;
        struct stat ms; const int defOff=lstat(N48M4D_DEFAULT_OFF_PATH,&ms)==0 && ms.st_uid==0;
        struct stat ks; const int keptOn=lstat(N48M4D_KEEP_ON_PATH,&ks)==0 && S_ISREG(ks.st_mode) && ks.st_uid==0;
        // Metal 291: the /private/tmp switch counts only as root's own file; the kept switch beside the bundle is read directly.
        const int enabled=n48m4d_enabled(defOff,n48m4d_switch(n48rf_on("/private/tmp/n48m-metal4"),keptOn),
            access(N48M4D_KILL_PATH,F_OK)==0,n48_m3_app_listed_in(N48M4D_OFF_LIST_PATH),n48_is_ws(),n48_m3_status()==N48M3_ENABLED);
        status = n48m4_policy(enabled, n48_is_ws(), available);
    });
    return status;
}
// A single error path uses the latched policy and never initializes RADV.
static NSError *n48_m4_error(SEL selector, NSString *reason) {
    enum n48m4_status status = n48_m4_status();
    NSString *why = status == N48M4_ENABLED ? reason : [NSString stringWithUTF8String:n48m4_status_reason(status)];
    return n48_err(1510, [NSString stringWithFormat:@"Metal 51 %s: %@", sel_getName(selector), why]);
}
// Each expansion has its own N48_ONCE, including selectors with no NSError parameter.
#define N48_M4_REFUSE(errp, why, result) do { \
    NSError *e_ = n48_m4_error(_cmd, (why)); \
    N48_ONCE("%s", e_.localizedDescription.UTF8String); \
    NSError *__autoreleasing *ep_ = (errp); if (ep_) *ep_ = e_; \
    return (result); \
} while (0)

// Object methods use the same process-latched gate as device factories.
#define N48_M4_GUARD(result) do { if (n48_m4_status() != N48M4_ENABLED) N48_M4_REFUSE(NULL, @"Metal 4 is unavailable", result); } while (0)

// Registries retain no resources. A per-object associated lease retires
// its token at destruction; weak lookup becomes nil before deallocation begins.
// Address values are never recycled. Resource IDs change generation on reuse.
#include "n48_m81_address.inc"
#include "n48_m4view108.h"
#include "n48_m4view108_vk.h"
@implementation N48M4Lease
- (void)dealloc { [registry retire:self]; }
@end
@implementation N48M4Registry
#include "n48_m4view108_registry.inc"
+ (instancetype)shared {
    static dispatch_once_t once;
    static N48M4Registry *registry;
    dispatch_once(&once, ^{ registry = [[N48M4Registry alloc] init]; });
    return registry;
}
- (instancetype)init {
    self = [super init];
    if (self) {
        n48m4addr_init(&_addresses); n48m4id_init(&_ids);
        _objects = [NSMapTable strongToWeakObjectsMapTable];
    }
    return self;
}
- (void)dealloc { n48m4addr_destroy(&_addresses); n48m4id_destroy(&_ids); }
- (uint64_t)registerObject:(id)object kind:(uint32_t)kind length:(uint64_t)length {
    // Metal 52 BEGIN reg_register: step C. The registry also serves the Metal 3 switch (the guard below applies only when that switch is off).
    if (n48_m3_status() != N48M3_ENABLED)
    // Metal 52 END reg_register
    N48_M4_GUARD(0);
    if (!object) return 0;
    static char leaseKey;
    // One lease per resource, with resource -> registry lock order only.
    @synchronized (object) {
        N48M4Lease *old = objc_getAssociatedObject(object, &leaseKey);
        if (old) return old->value;
        N48M4Lease *lease = [[N48M4Lease alloc] init];
        if (!lease) return 0;
        @synchronized (self) {
            uint64_t identity = (uint64_t)(uintptr_t)(__bridge void *)object, token = 0;
            // Metal 52 BEGIN reg_sampler: step E
            if (kind == N48M4ID_SAMPLER && n48_m3_status() == N48M3_ENABLED) {
                if (n48m4id_add(&_m3smp, identity, kind, &token) != N48M4ID_OK) { N48_ONCE("Metal 3 sampler registration refused: registry memory exhausted"); return 0; }
                lease->registry = self; lease->value = token; lease->identity = identity; lease->address = NO; lease->m3smp = YES;
                [_objects setObject:object forKey:@(identity)];
                objc_setAssociatedObject(object, &leaseKey, lease, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                return token;
            }
            // Metal 52 END reg_sampler
            BOOL ok = kind ? n48m4id_add(&_ids, identity, kind, &token) == N48M4ID_OK
                           : n48m4addr_add(&_addresses, identity, length, &token) == N48M4ADDR_OK;
            if (!ok) { N48_ONCE("Metal 51 registration refused: range, generation or registry memory exhausted"); return 0; }
            lease->registry = self; lease->value = token; lease->identity = identity; lease->address = kind == 0;
            [_objects setObject:object forKey:@(identity)];
            objc_setAssociatedObject(object, &leaseKey, lease, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            return token;
        }
    }
}
- (void)retire:(N48M4Lease *)lease {
    // Cleanup is unconditional, including failed initialization; never
    // calls resource methods or resurrects an object whose weak pointer is cleared.
    @synchronized (self) {
        // Metal 52 BEGIN reg_retire: step E. The heap slot first (the dummy), then the ID.
        if (!lease->address && n48_m3_status() == N48M3_ENABLED) n48_m3_heap_retire(lease->value, lease->m3smp ? 1 : 0);
        if (lease->m3smp) { [_objects removeObjectForKey:@(lease->identity)]; (void)n48m4id_retire(&_m3smp, lease->value); return; }
        // Metal 52 END reg_retire
        [_objects removeObjectForKey:@(lease->identity)];
        if (lease->address) (void)n48m4addr_retire(&_addresses, lease->value);
        else (void)n48m4id_retire(&_ids, lease->value);
    }
}
- (N48Buffer *)bufferAtAddress:(uint64_t)address length:(uint64_t)length device:(id)device offset:(uint64_t *)offset {
    if (n48_m3_status() == N48M3_ENABLED) return n48_m81_lookup_address(address,length,device,offset); // M81 real addresses only
    // Metal 52 BEGIN reg_address: step C. The registry also serves the Metal 3 switch (the guard below applies only when that switch is off).
    if (n48_m3_status() != N48M3_ENABLED)
    // Metal 52 END reg_address
    N48_M4_GUARD(nil);
    @synchronized (self) {
        uint64_t identity, delta;
        if (n48m4addr_lookup(&_addresses, address, length, &identity, &delta) != N48M4ADDR_OK) return nil;
        id object = [_objects objectForKey:@(identity)];
        if (![object isKindOfClass:[N48Buffer class]] || [object device] != device) return nil;
        if (offset) *offset = delta;
        return object; // ARC strong local survives the registry lock and weak-map race.
    }
}
- (id)objectForID:(uint64_t)value kind:(uint32_t)kind device:(id)device {
    // Metal 52 BEGIN reg_lookup: step C. The registry also serves the Metal 3 switch (the guard below applies only when that switch is off).
    if (n48_m3_status() != N48M3_ENABLED)
    // Metal 52 END reg_lookup
    N48_M4_GUARD(nil);
    // Metal 52 BEGIN reg_lookup_sampler: step E
    if (kind == N48M4ID_SAMPLER && n48_m3_status() == N48M3_ENABLED) {
        @synchronized (self) {
            uint64_t identity;
            if (n48m4id_lookup(&_m3smp, value, kind, &identity) != N48M4ID_OK) return nil;
            id object = [_objects objectForKey:@(identity)];
            return (object && [object device] == device) ? object : nil;
        }
    }
    // Metal 52 END reg_lookup_sampler
    @synchronized (self) {
        uint64_t identity;
        if (n48m4id_lookup(&_ids, value, kind, &identity) != N48M4ID_OK) return nil;
        id object = [_objects objectForKey:@(identity)];
        if (!object || [object device] != device) return nil;
        return object;
    }
}
@end
#include "n48_m4alias109.inc"
#include "n48_m4view108.inc"
// M57: full generation-aware registry lookup, never a cast of the handle to a pointer.
id n48eb_lookup(uint64_t handle, uint32_t kind, id device) {
    id object = [[N48M4Registry shared] objectForID:handle kind:kind == N48EB_SAMPLER ? N48M4ID_SAMPLER : N48M4ID_TEXTURE device:device];
    if (kind == N48EB_SAMPLER) return [object isKindOfClass:[N48SamplerState class]] && [object vkSampler] ? object : nil;
    if (![object isKindOfClass:[N48Texture class]] || ![object vkView]) return nil;
    if (kind == N48EB_STORAGE && !([(N48Texture *)object usage] & MTLTextureUsageShaderWrite)) return nil;
    return object;
}
// Only buffers receive addresses; each heap buffer has its own range.
// The shared legacy macro retains its exact old log and zero return when disabled.
uint64_t n48_m4_buffer_address(id resource) {
    if (n48_m3_status() == N48M3_ENABLED) return 0; // M81 never export a synthetic address in a real-address process
    if (![resource isKindOfClass:[N48Buffer class]]) return 0;
    return [[N48M4Registry shared] registerObject:resource kind:0 length:[resource length]];
}
@implementation N48Texture (Metal51ID)
- (MTLResourceID)gpuResourceID {
    // Metal 52 BEGIN texture_id: step C + E. With the Metal 3 switch a texture has a resource ID (generation + slot, resolved by the registry)
    // and its descriptor sits in the heap slot the shader derives from that ID.
    if (n48_m3_status() == N48M3_ENABLED) return (MTLResourceID){ n48_m3_heap_publish(self, [[N48M4Registry shared] registerObject:self kind:N48M4ID_TEXTURE length:0], 0) };
    // Metal 52 END texture_id
    if (n48_m4_status() == N48M4_ENABLED) return (MTLResourceID){ [[N48M4Registry shared] registerObject:self kind:N48M4ID_TEXTURE length:0] };
    N48_ONCE("Metal 51 texture gpuResourceID disabled; returning 0"); return (MTLResourceID){0};
}
@end
@implementation N48SamplerState (Metal51ID)
- (MTLResourceID)gpuResourceID {
    // Metal 52 BEGIN sampler_id: step C + E. The same for a sampler.
    if (n48_m3_status() == N48M3_ENABLED) return (MTLResourceID){ n48_m3_heap_publish(self, [[N48M4Registry shared] registerObject:self kind:N48M4ID_SAMPLER length:0], 1) };
    // Metal 52 END sampler_id
    if (n48_m4_status() == N48M4_ENABLED) return (MTLResourceID){ [[N48M4Registry shared] registerObject:self kind:N48M4ID_SAMPLER length:0] };
    N48_ONCE("Metal 51 sampler gpuResourceID disabled; returning 0"); return (MTLResourceID){0};
}
@end
@implementation N48ComputeEncoder (Metal51Owner)
- (N48CommandBuffer *)n48M4CommandBuffer { N48_M4_GUARD(nil); return _cb; }
@end
@implementation N48RenderEncoder (Metal51Owner)
- (N48CommandBuffer *)n48M4CommandBuffer { N48_M4_GUARD(nil); return _cb; }
@end
#include "n48_m77_icb.inc" // M77 replay payload declarations
static id n48_m99_icb_pipeline(id);
#include "n48_icb_impl.inc" // M61: indirect command buffers (CPU-recorded commands replayed at encode time)
#include "n48_archive_impl.inc" // M68: archive membership and real cache warming

// API-argument tables resolve tokens into strong objects immediately.
// Their private apply bridges feed the SAME legacy N48StageState setters; they do
// not create descriptors, submit work or claim shader-side bindless support.
#include "n48_m4index99.inc"
#include "n48_m4as99.h"
#include "n48_m4function_table.inc"
static id n48_ml265_tensor_lookup(uint64_t value, id device);   // A tensor by its gpuResourceID (n48_m4tensor104.inc)
static id n48_t266_record(id tensor);   // The tensor's record buffer = what a shader's tensor argument reads (nil when switched off)
// Void setters have no NSError parameter; keep the first failure for
// the consuming command buffer. Invalid setters never leave a usable partial table.
// One expansion per setter gives exactly one log site even when a
// later call hits its sticky error through a different validation branch.
#define N48_M4_TABLE_FAILURE_SCOPE \
    void (^tableFail_)(enum n48m4table_error, NSString *) = ^(enum n48m4table_error code_, NSString *why_) { \
        n48m4table_fail(&self->_bindings, code_); \
        if (!self->_bindingError) self->_bindingError = n48_m4_error(_cmd, why_); \
        N48_ONCE("%s", self->_bindingError.localizedDescription.UTF8String); \
    }
#define N48_M4_TABLE_FAIL(code, why) do { tableFail_((code), (why)); return; } while (0)
@implementation N48M4ArgumentTable
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTL4ArgumentTableDescriptor *)desc {
    self = [super init];
    if (!self || !desc || n48_m4_status() != N48M4_ENABLED) return nil;
    if (n48m4table_init(&_bindings, desc.maxBufferBindCount, desc.maxTextureBindCount,
        desc.maxSamplerStateBindCount, desc.initializeBindings, NO) != N48M4TABLE_OK) return nil;
    _dev = dev; _lbl = [desc.label copy]; _attributeStrides=desc.supportAttributeStrides;
    return self;
}
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return _dev; }
- (NSString *)label { N48_M4_GUARD(nil); return _lbl; }
- (void)setAddress:(MTLGPUAddress)gpuAddress atIndex:(NSUInteger)bindingIndex {
    N48_M4_GUARD((void)0); N48_M4_TABLE_FAILURE_SCOPE;
    @synchronized (self) {
        if (n48m4table_check(&_bindings, N48M4TABLE_BUFFER, bindingIndex) != N48M4TABLE_OK)
            N48_M4_TABLE_FAIL(_bindings.error, @"buffer binding index is outside maxBufferBindCount, or table already failed");
        uint64_t offset = 0;
        N48Buffer *buffer = gpuAddress ? [[N48M4Registry shared] bufferAtAddress:gpuAddress length:0 device:_dev offset:&offset] : nil;
        if (gpuAddress && !buffer) N48_M4_TABLE_FAIL(N48M4TABLE_UNKNOWN_ADDRESS, @"unknown, retired or foreign-device buffer address");
        if (n48m4table_set_buffer(&_bindings, bindingIndex, gpuAddress, offset) != N48M4TABLE_OK)
            N48_M4_TABLE_FAIL(_bindings.error, @"invalid buffer binding");
        _buffers[bindingIndex] = buffer; _resources[bindingIndex]=nil; _tensors[bindingIndex]=nil;
    }
}
- (void)setAddress:(MTLGPUAddress)gpuAddress attributeStride:(NSUInteger)stride atIndex:(NSUInteger)bindingIndex {
    N48_M4_GUARD((void)0); N48_M4_TABLE_FAILURE_SCOPE;
    @synchronized(self) {
        if(!_attributeStrides || bindingIndex>=N48M4TABLE_BUFFERS || stride>UINT32_MAX)
            N48_M4_TABLE_FAIL(N48M4TABLE_ATTRIBUTE_STRIDES,@"M95 dynamic stride requires supportAttributeStrides and a valid 32-bit stride/index");
        [self setAddress:gpuAddress atIndex:bindingIndex];
        if(_bindingError)return;
        _strides[bindingIndex]=stride;_strideMask|=UINT32_C(1)<<bindingIndex;
    }
}
- (void)setResource:(MTLResourceID)resourceID atBufferIndex:(NSUInteger)bindingIndex {
    N48_M4_GUARD((void)0); N48_M4_TABLE_FAILURE_SCOPE;
    if (!resourceID._impl) { [self setAddress:0 atIndex:bindingIndex]; return; }
    @synchronized(self) {
        id tensor265=n48_ml265_tensor_lookup(resourceID._impl,_dev);   // A tensor (machine-learning encoder input / output)
        if(tensor265) {
            // A shader's tensor argument is lowered to an argument buffer over the tensor's record (libn48xlate tensor266.rs),
            // so the record is what this buffer slot binds. The machine-learning encoder goes on reading _tensors.
            N48Buffer *record266=n48_t266_record(tensor265);
            if(n48m4table_check(&_bindings,N48M4TABLE_BUFFER,bindingIndex)!=N48M4TABLE_OK || n48m4table_set_buffer(&_bindings,bindingIndex,record266?[record266 n48M3Address]:0,0)!=N48M4TABLE_OK)
                N48_M4_TABLE_FAIL(N48M4TABLE_RESOURCE_BUFFER,@"M265 invalid tensor slot");
            _buffers[bindingIndex]=record266;_resources[bindingIndex]=nil;_tensors[bindingIndex]=tensor265;
            return;
        }
        N48M95FunctionTable *resource=[N48M95FunctionTable lookup:resourceID._impl device:_dev];
        if(!resource) { id as=n48_m99_as_lookup(resourceID._impl,_dev);if(as){resource=[N48M95FunctionTable new];resource->table=as;resource->acceleration=YES;} }
        if(!resource || n48m4table_check(&_bindings,N48M4TABLE_BUFFER,bindingIndex)!=N48M4TABLE_OK)
            N48_M4_TABLE_FAIL(N48M4TABLE_RESOURCE_BUFFER,@"M95 unknown, stale, foreign or unsupported buffer resource ID");
        if(n48m4table_set_buffer(&_bindings,bindingIndex,0,0)!=N48M4TABLE_OK)N48_M4_TABLE_FAIL(_bindings.error,@"M95 invalid resource slot");
        _buffers[bindingIndex]=nil;_resources[bindingIndex]=resource;_tensors[bindingIndex]=nil;
    }
}
- (void)setTexture:(MTLResourceID)resourceID atIndex:(NSUInteger)bindingIndex {
    N48_M4_GUARD((void)0); N48_M4_TABLE_FAILURE_SCOPE;
    @synchronized (self) {
        if (n48m4table_check(&_bindings, N48M4TABLE_TEXTURE, bindingIndex) != N48M4TABLE_OK)
            N48_M4_TABLE_FAIL(_bindings.error, @"texture binding index is outside maxTextureBindCount, or table already failed");
        N48Texture *texture = resourceID._impl ? [[N48M4Registry shared] objectForID:resourceID._impl kind:N48M4ID_TEXTURE device:_dev] : nil;
        if (resourceID._impl && !texture) N48_M4_TABLE_FAIL(N48M4TABLE_STALE_ID, @"unknown, stale, wrong-kind or foreign-device texture ID");
        if (n48m4table_set_texture(&_bindings, bindingIndex, resourceID._impl) != N48M4TABLE_OK)
            N48_M4_TABLE_FAIL(_bindings.error, @"invalid texture binding");
        _textures[bindingIndex] = texture;
    }
}
- (void)setSamplerState:(MTLResourceID)resourceID atIndex:(NSUInteger)bindingIndex {
    N48_M4_GUARD((void)0); N48_M4_TABLE_FAILURE_SCOPE;
    @synchronized (self) {
        if (n48m4table_check(&_bindings, N48M4TABLE_SAMPLER, bindingIndex) != N48M4TABLE_OK)
            N48_M4_TABLE_FAIL(_bindings.error, @"sampler binding index is outside maxSamplerStateBindCount, or table already failed");
        N48SamplerState *sampler = resourceID._impl ? [[N48M4Registry shared] objectForID:resourceID._impl kind:N48M4ID_SAMPLER device:_dev] : nil;
        if (resourceID._impl && !sampler) N48_M4_TABLE_FAIL(N48M4TABLE_STALE_ID, @"unknown, stale, wrong-kind or foreign-device sampler ID");
        if (n48m4table_set_sampler(&_bindings, bindingIndex, resourceID._impl) != N48M4TABLE_OK)
            N48_M4_TABLE_FAIL(_bindings.error, @"invalid sampler binding");
        _samplers[bindingIndex] = sampler;
    }
}
// Deferred dispatch can reject a poisoned snapshot before touching
// legacy texture layouts or command storage. The consuming command records it.
- (NSError *)n48Error {
    N48_M4_GUARD(nil);
    @synchronized (self) {
        if (_bindingError) return _bindingError;
        if (!n48m4table_ready(&_bindings)) return n48_m4_error(_cmd, [NSString stringWithUTF8String:n48m4table_reason(_bindings.error)]);
        return nil;
    }
}
// Snapshot strong references as well as tokens; later application table
// mutations cannot alter deferred draws or release the resources those draws saw.
- (id)n48Tensor:(NSUInteger)index { @synchronized (self) { return index < N48M4TABLE_BUFFERS ? _tensors[index] : nil; } }
- (N48M4ArgumentTable *)n48Snapshot {
    N48_M4_GUARD(nil);
    @synchronized (self) {
        N48M4ArgumentTable *snapshot = [[N48M4ArgumentTable alloc] init];
        if (!snapshot) return nil;
        snapshot->_dev = _dev; snapshot->_lbl = _lbl;
        snapshot->_bindings = _bindings; snapshot->_bindingError = _bindingError;
        snapshot->_attributeStrides=_attributeStrides;snapshot->_strideMask=_strideMask;memcpy(snapshot->_strides,_strides,sizeof _strides);
        for (NSUInteger i = 0; i < N48M4TABLE_BUFFERS; i++) { snapshot->_buffers[i] = _buffers[i]; snapshot->_resources[i]=_resources[i]; snapshot->_tensors[i]=_tensors[i]; }
        for (NSUInteger i = 0; i < N48M4TABLE_TEXTURES; i++) snapshot->_textures[i] = _textures[i];
        for (NSUInteger i = 0; i < N48M4TABLE_SAMPLERS; i++) snapshot->_samplers[i] = _samplers[i];
        return snapshot;
    }
}
- (BOOL)n48ApplyCompute:(N48ComputeEncoder *)encoder commandBuffer:(N48CommandBuffer *)cb {
    N48_M4_GUARD(NO);
    @synchronized (self) {
        if (!cb || !encoder || [encoder n48M4CommandBuffer] != cb || [(id<MTLCommandBuffer>)cb device] != _dev || !n48m4table_ready(&_bindings)) {
            [cb n48Fail:_bindingError.localizedDescription ?: @"Metal 51 argument table: invalid encoder, device or table"];
            return NO;
        }
        if ([cb n48Error]) return NO;
        // Clear every stage slot, including slots outside this table's
        // capacity, so replacing a table cannot leave stale bindings from its predecessor.
        for (NSUInteger i = 0; i < N48M4TABLE_BUFFERS; i++) [encoder setBuffer:_buffers[i] offset:_bindings.buffers[i].offset atIndex:i];
        for(NSUInteger i=0;i<N48M4TABLE_BUFFERS;i++)if(_resources[i]) {
            if(_resources[i]->acceleration)[(id<MTLComputeCommandEncoder>)encoder setAccelerationStructure:_resources[i]->table atBufferIndex:i];
            else if(_resources[i]->intersection)[(id<MTLComputeCommandEncoder>)encoder setIntersectionFunctionTable:_resources[i]->table atBufferIndex:i];
            else [(id<MTLComputeCommandEncoder>)encoder setVisibleFunctionTable:_resources[i]->table atBufferIndex:i];
        }
        for (NSUInteger i = 0; i < N48M4TABLE_TEXTURES; i++) [encoder setTexture:_textures[i] atIndex:i];
        for (NSUInteger i = 0; i < N48M4TABLE_SAMPLERS; i++) [encoder setSamplerState:_samplers[i] atIndex:i];
        return [cb n48Error] == nil;
    }
}
- (BOOL)n48ApplyRender:(N48RenderEncoder *)encoder fragment:(BOOL)fragment commandBuffer:(N48CommandBuffer *)cb {
    N48_M4_GUARD(NO);
    @synchronized (self) {
        if (!cb || !encoder || [encoder n48M4CommandBuffer] != cb || [(id<MTLCommandBuffer>)cb device] != _dev || !n48m4table_ready(&_bindings)) {
            [cb n48Fail:_bindingError.localizedDescription ?: @"Metal 51 argument table: invalid encoder, device or table"];
            return NO;
        }
        if ([cb n48Error]) return NO;
        for (NSUInteger i = 0; i < N48M4TABLE_BUFFERS; i++) [encoder n48SetBuffer:_buffers[i] offset:_bindings.buffers[i].offset index:i frag:fragment];
        for(NSUInteger i=0;i<N48M4TABLE_BUFFERS;i++)if(_resources[i]) {
            id<MTLRenderCommandEncoder> render=(id)encoder;id table=_resources[i]->table;
            if(_resources[i]->acceleration) { if(fragment)[render setFragmentAccelerationStructure:table atBufferIndex:i];else [render setVertexAccelerationStructure:table atBufferIndex:i]; }
            else if(_resources[i]->intersection) { if(fragment)[render setFragmentIntersectionFunctionTable:table atBufferIndex:i];else [render setVertexIntersectionFunctionTable:table atBufferIndex:i]; }
            else { if(fragment)[render setFragmentVisibleFunctionTable:table atBufferIndex:i];else [render setVertexVisibleFunctionTable:table atBufferIndex:i]; }
        }
        for (NSUInteger i = 0; i < N48M4TABLE_TEXTURES; i++) [encoder n48SetTexture:_textures[i] index:i frag:fragment];
        for (NSUInteger i = 0; i < N48M4TABLE_SAMPLERS; i++) [encoder n48SetSampler:_samplers[i] index:i frag:fragment];
        return [cb n48Error] == nil;
    }
}
- (BOOL)n48Stride:(NSUInteger)index value:(NSUInteger *)value {
    @synchronized(self) { if(index>=N48M4TABLE_BUFFERS || !(_strideMask&(UINT32_C(1)<<index)))return NO;*value=_strides[index];return YES; }
}
#include "n48_m4mesh_table.inc"
@end
#undef N48_M4_TABLE_FAIL
#undef N48_M4_TABLE_FAILURE_SCOPE

// Recognized M4 pipeline facades retain native pipelines with unknown (zero-estimate) footprint.
static id n48_m4_pipeline_allocation(id allocation);
@implementation N48M4ResidencySet
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTLResidencySetDescriptor *)desc {
    self = [super init];
    if (!self) return nil;
    if (n48_m4_status() != N48M4_ENABLED || !desc) return nil;
    if (n48m4res_init(&_membership, desc.initialCapacity) != N48M4RES_OK) return nil;
    _dev = dev; _lbl = [desc.label copy];
    _pendingObjects = [NSMutableArray array]; _committedObjects = @[];
    return self;
}
- (void)dealloc { n48m4res_destroy(&_membership); }
- (id<MTLDevice>)device { N48_M4_GUARD(nil); return _dev; }
- (NSString *)label { N48_M4_GUARD(nil); return _lbl; }
- (uint64_t)allocatedSize { N48_M4_GUARD(0); @synchronized (self) { return _membership.allocated_size; } }
- (void)requestResidency { N48_M4_GUARD((void)0); @synchronized (self) { n48m4res_request(&_membership); } }
- (void)endResidency { N48_M4_GUARD((void)0); @synchronized (self) { n48m4res_end(&_membership); } }
- (void)addAllocation:(id<MTLAllocation>)allocation {
    N48_M4_GUARD((void)0);
    id a = allocation;
    BOOL heap = [a isKindOfClass:[N48Heap class]];
    BOOL texture = [a isKindOfClass:[N48Texture class]];
    // Only known facade types can supply pipeline allocation identity.
    id pipeline = n48_m4_pipeline_allocation(a);
    if (!(heap || texture || pipeline || [a isKindOfClass:[N48Buffer class]]) || [a device] != _dev) {
        N48_ONCE("Metal 51 addAllocation: expected a buffer, texture, heap or M4 pipeline from this device"); return;
    }
    id backing = pipeline ?: (texture ? [(N48Texture *)a n48Base] : a);
    id ownerHeap = (heap || pipeline) ? nil : [backing heap];
    if (pipeline) N48_ONCE("Metal 51 residency: pipeline footprint is unavailable; retaining allocation with a zero estimate");
    // Dedup views by their image owner, and heap children by the heap budget
    // only when that heap itself is present. Buffer-backed images remain distinct.
    n48m4res_entry e = { .identity = (uint64_t)(uintptr_t)(__bridge void *)a,
        .backing = (uint64_t)(uintptr_t)(__bridge void *)backing,
        .heap = (uint64_t)(uintptr_t)(__bridge void *)ownerHeap,
        .bytes = pipeline ? 0 : [backing allocatedSize], .is_heap = heap };
    @synchronized (self) {
        BOOL present = n48m4res_contains(&_membership, e.identity);
        if (n48m4res_add(&_membership, e) != N48M4RES_OK) {
            N48_ONCE("Metal 51 addAllocation: residency membership allocation failed"); return;
        }
        if (!present) [_pendingObjects addObject:a];
    }
}
- (void)addAllocations:(const id<MTLAllocation> [])allocations count:(NSUInteger)count {
    N48_M4_GUARD((void)0);
    if (count && !allocations) { N48_ONCE("Metal 51 addAllocations: null array"); return; }
    @synchronized (self) { for (NSUInteger i = 0; i < count; i++) [self addAllocation:allocations[i]]; }
}
- (void)removeAllocation:(id<MTLAllocation>)allocation {
    N48_M4_GUARD((void)0);
    @synchronized (self) {
        uint64_t identity = (uint64_t)(uintptr_t)(__bridge void *)allocation;
        size_t index = n48m4res_find(&_membership, identity);
        if (index == SIZE_MAX) return;
        n48m4res_remove(&_membership, identity);
        [_pendingObjects removeObjectAtIndex:index];
    }
}
- (void)removeAllocations:(const id<MTLAllocation> [])allocations count:(NSUInteger)count {
    N48_M4_GUARD((void)0);
    if (count && !allocations) { N48_ONCE("Metal 51 removeAllocations: null array"); return; }
    @synchronized (self) { for (NSUInteger i = 0; i < count; i++) [self removeAllocation:allocations[i]]; }
}
- (void)removeAllAllocations {
    N48_M4_GUARD((void)0);
    @synchronized (self) { n48m4res_remove_all(&_membership); [_pendingObjects removeAllObjects]; }
}
- (BOOL)containsAllocation:(id<MTLAllocation>)allocation {
    N48_M4_GUARD(NO);
    @synchronized (self) { return n48m4res_contains(&_membership, (uint64_t)(uintptr_t)(__bridge void *)allocation); }
}
- (NSArray<id<MTLAllocation>> *)allAllocations {
    N48_M4_GUARD(@[]);
    @synchronized (self) { return [_pendingObjects copy]; }
}
- (NSUInteger)allocationCount { N48_M4_GUARD(0); @synchronized (self) { return _membership.count; } }
- (void)commit {
    N48_M4_GUARD((void)0);
    @synchronized (self) {
        NSArray *next = [_pendingObjects copy];
        if (n48m4res_commit(&_membership) != N48M4RES_OK) {
            N48_ONCE("Metal 51 commit: residency footprint overflow or snapshot allocation failure; previous commit retained"); return;
        }
        _committedObjects = next;
    }
}
- (NSArray *)n48CommittedSnapshot {
    N48_M4_GUARD(nil);
    @synchronized (self) { return [_committedObjects copy]; }
}
@end

// Immutable pipeline metadata validates the deferred legacy adapters.
#include "n48_m4render103.inc"
#include "n48_m4pipeline.inc"
// Compiler-returned pipeline facades leave legacy public classes unchanged.
#include "n48_m4dispatch101.inc"
#include "n48_m4binary102.inc"
#include "n48_m4pso.inc"
#include "n48_m4icb99.inc"
#include "n48_m4icb102.inc"
#include "n48_m4icb100_gpu.inc"
// Compiler descriptors route through existing library and pipeline factories.
#include "n48_ml265.inc"   // Machine-learning pipeline + job (the encoder is in n48_m4command.inc)
#include "n48_m4compiler.inc"
// Deferred command/allocator/queue and blit adapters share legacy execution.
#include "n48_m81_counter.inc"
#include "n48_m81_acceleration.inc"
#include "n48_m4command.inc"
@implementation Navi48Device (Metal51)
- (BOOL)supportsPlacementSparse API_AVAILABLE(macos(26.4)) { return n48_radv_open(NULL) && n48ps_ok(); } // was M95: NO
// Generation-tracked allocator factories use identical opt-in/availability gates.
- (id<MTL4CommandAllocator>)newCommandAllocator {
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            id<MTL4CommandAllocator> allocator = [[N48M4CommandAllocator alloc] initWithDevice:(id<MTLDevice>)self label:nil];
            if (allocator) return allocator;
        }
    }
    N48_M4_REFUSE(NULL, @"could not allocate an empty command allocator", nil);
}
- (id<MTL4CommandAllocator>)newCommandAllocatorWithDescriptor:(MTL4CommandAllocatorDescriptor *)descriptor error:(NSError **)error {
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            if (descriptor) {
                id<MTL4CommandAllocator> allocator = [[N48M4CommandAllocator alloc] initWithDevice:(id<MTLDevice>)self label:descriptor.label];
                if (allocator) return allocator;
            }
        }
    }
    N48_M4_REFUSE(error, descriptor ? @"could not allocate an empty command allocator" : @"command allocator descriptor is nil", nil);
}
// Only a layout query, not a claim that a timestamp heap can be created.
- (NSUInteger)sizeOfCounterHeapEntry:(MTL4CounterHeapType)type {
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            _Static_assert(sizeof(MTL4TimestampHeapEntry) == sizeof(uint64_t), "Metal 51 timestamp layout changed");
            _Static_assert(MTL4CounterHeapTypeInvalid == 0 && MTL4CounterHeapTypeTimestamp == 1, "Metal 51 counter types changed");
            NSUInteger size = (NSUInteger)n48m4_counter_entry_size((long)type);
            if (size) return size;
        }
    }
    N48_M4_REFUSE(NULL, @"invalid or unsupported counter heap type", 0);
}
// Enable validated wrapper factories; remaining unsupported factories still refuse.
- (id<MTL4CommandQueue>)newMTL4CommandQueue {
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            N48M4Context *context = [N48M4Context contextForDevice:(id<MTLDevice>)self];
            id<MTL4CommandQueue> queue = [[N48M4CommandQueue alloc] initWithContext:context label:nil];
            if (queue) return queue;
        }
    }
    N48_M4_REFUSE(NULL, @"Metal 4 command queue allocation failed", nil);
}
- (id<MTL4CommandQueue>)newMTL4CommandQueueWithDescriptor:(MTL4CommandQueueDescriptor *)descriptor error:(NSError *__autoreleasing *)error {
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            if (descriptor) {
                if (descriptor.feedbackQueue) N48_M4_REFUSE(error, @"M81 only the private ordered non-main feedback queue is supported; custom feedbackQueue is refused", nil);
                N48M4Context *context = [N48M4Context contextForDevice:(id<MTLDevice>)self];
                id<MTL4CommandQueue> queue = [[N48M4CommandQueue alloc] initWithContext:context label:descriptor.label];
                if (queue) return queue;
            }
        }
    }
    N48_M4_REFUSE(error, descriptor ? @"Metal 4 command queue allocation failed" : @"command queue descriptor is nil", nil);
}
- (id<MTL4CommandBuffer>)newCommandBuffer {
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            N48M4Context *context = [N48M4Context contextForDevice:(id<MTLDevice>)self];
            id<MTL4CommandBuffer> buffer = [[N48M4CommandBuffer alloc] initWithContext:context];
            if (buffer) return buffer;
        }
    }
    N48_M4_REFUSE(NULL, @"Metal 4 command buffer allocation failed", nil);
}
- (id<MTL4ArgumentTable>)newArgumentTableWithDescriptor:(MTL4ArgumentTableDescriptor *)descriptor error:(NSError **)error {
    NSString *reason = @"argument table descriptor is nil";
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            if (descriptor) {
                n48m4table model;
                enum n48m4table_error result = n48m4table_init(&model, descriptor.maxBufferBindCount,
                    descriptor.maxTextureBindCount, descriptor.maxSamplerStateBindCount,
                    descriptor.initializeBindings, NO);
                reason = [NSString stringWithUTF8String:n48m4table_reason(result)];
                if (result == N48M4TABLE_OK) {
                    id<MTL4ArgumentTable> table = [[N48M4ArgumentTable alloc] initWithDevice:(id<MTLDevice>)self descriptor:descriptor];
                    if (table) return table;
                    reason = @"argument table allocation failed";
                }
            }
        }
    }
    N48_M4_REFUSE(error, reason, nil);
}
- (id<MTLTextureViewPool>)newTextureViewPoolWithDescriptor:(MTLResourceViewPoolDescriptor *)descriptor error:(NSError **)error {
    if(n48_m4_status()!=N48M4_ENABLED)N48_M4_REFUSE(error,@"texture view pools require Metal 4",nil);
    return [[N48M108TextureViewPool alloc] initWithDevice:(id<MTLDevice>)self descriptor:descriptor error:error];
}
- (id<MTL4Compiler>)newCompilerWithDescriptor:(MTL4CompilerDescriptor *)descriptor error:(NSError **)error {
    // The compiler translates descriptors through existing creation paths.
    NSString *reason = @"descriptor: expected MTL4CompilerDescriptor";
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            if ([descriptor isKindOfClass:[MTL4CompilerDescriptor class]]) {
                if (descriptor.pipelineDataSetSerializer && (![descriptor.pipelineDataSetSerializer isKindOfClass:[N48M95Serializer class]] || ((N48M95Serializer *)descriptor.pipelineDataSetSerializer)->archive->dev!=self)) reason = @"pipelineDataSetSerializer: foreign serializer";
                else {
                    id<MTL4Compiler> compiler = [[N48M4Compiler alloc] initWithDevice:(id<MTLDevice>)self label:descriptor.label];
                    if (compiler) { ((N48M4Compiler *)compiler)->_serializer=(id)descriptor.pipelineDataSetSerializer; return compiler; }
                    reason = @"compiler allocation failed";
                }
            }
        }
    }
    N48_M4_REFUSE(error, reason, nil);
}
- (id<MTL4Archive>)newArchiveWithURL:(NSURL *)url error:(NSError **)error {
    N48_M4_GUARD(nil);
    MTLBinaryArchiveDescriptor *d=[MTLBinaryArchiveDescriptor new];d.url=url;
    N48M95Archive *a=[N48M95Archive new];a->archive=(id)[self newBinaryArchiveWithDescriptor:d error:error];
    return a->archive?a:nil;
}
- (id<MTL4PipelineDataSetSerializer>)newPipelineDataSetSerializerWithDescriptor:(MTL4PipelineDataSetSerializerDescriptor *)descriptor {
    N48_M4_GUARD(nil);
    if(![descriptor isKindOfClass:[MTL4PipelineDataSetSerializerDescriptor class]] || !descriptor.configuration || (descriptor.configuration & ~(MTL4PipelineDataSetSerializerConfigurationCaptureDescriptors|MTL4PipelineDataSetSerializerConfigurationCaptureBinaries))) {
        N48_M4_REFUSE(NULL,@"M100 serializer configuration requires CaptureDescriptors and/or CaptureBinaries",nil);
    }
    N48M95Serializer *s=[N48M95Serializer new];s->configuration=descriptor.configuration;s->scripts=[N48M100ScriptStore new];
    s->archive=(id)[self newBinaryArchiveWithDescriptor:[MTLBinaryArchiveDescriptor new] error:nil];
    return s->archive?s:nil;
}
- (id<MTL4CounterHeap>)newCounterHeapWithDescriptor:(MTL4CounterHeapDescriptor *)descriptor error:(NSError **)error {
    N48_M4_GUARD(nil);
    return [[N48M81CounterHeap alloc] initWithDevice:(id<MTLDevice>)self descriptor:descriptor error:error];
}
// Companion APIs must refuse too, rather than fall into an unverified superclass path.
- (id<MTLResidencySet>)newResidencySetWithDescriptor:(MTLResidencySetDescriptor *)desc error:(NSError **)error {
    if (n48_m4_status() == N48M4_ENABLED) {
        if (@available(macOS 26.0, *)) {
            if (desc) {
                id<MTLResidencySet> set = [[N48M4ResidencySet alloc] initWithDevice:(id<MTLDevice>)self descriptor:desc];
                if (set) return set;
            }
        }
    }
    N48_M4_REFUSE(error, desc ? @"residency initialCapacity allocation failed" : @"residency descriptor is nil", nil);
}
- (MTLSizeAndAlign)tensorSizeAndAlignWithDescriptor:(MTLTensorDescriptor *)descriptor {
    N48_M4_GUARD(((MTLSizeAndAlign){0,0}));return n48_m104_tensor_size(descriptor);
}
- (id<MTLTensor>)newTensorWithDescriptor:(MTLTensorDescriptor *)descriptor error:(NSError *__autoreleasing *)error {
    N48_M4_GUARD(nil);return n48_m104_tensor_create(self,descriptor,nil,0,error);
}
- (id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)function {
    (void)function;
    N48_M4_REFUSE(NULL, @"pipeline-independent binary function handles are not implemented", nil);
}
- (id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)function {
    (void)function;
    N48_M4_REFUSE(NULL, @"binary function linking is not supported by the fixed translator interface", nil);
}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options placementSparsePageSize:(MTLSparsePageSize)placementSparsePageSize {
    // A placement sparse buffer (n48_ps260.inc); nil when the device / kernel cannot.
    if (!n48_radv_open(NULL) || !n48ps_ok()) N48_M4_REFUSE(NULL, @"placement sparse buffers need kernel 0.1.126+ (PRT) and the sparse device features", nil);
    return n48ps_new_buffer(self, length, options, (NSInteger)placementSparsePageSize);
}
- (uint64_t)queryTimestampFrequency {
    N48_M4_GUARD(0);
    return UINT64_C(1000000000); // M81 counter heap entries reuse M77 nanosecond resolution
}
@end
#undef N48_M4_GUARD
#undef N48_M4_REFUSE
