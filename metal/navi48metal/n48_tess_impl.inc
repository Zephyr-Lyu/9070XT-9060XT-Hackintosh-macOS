/* M67: one implementation file, declarations early and bodies after classes. */
#ifndef N48_TESS_DECLARED
#define N48_TESS_DECLARED
#include "n48_tess.h"
N48_SHARED extern BOOL n48_tess_enabled;
N48_SHARED BOOL n48_tess_hidden_selector(Class cls,SEL sel);
N48_SHARED BOOL n48_tess_configure(id p,id dev,MTLRenderPipelineDescriptor * __strong *d,NSError **error);
N48_SHARED BOOL n48_tess_reflect(id p,N48sRefl *r,NSError **error);
N48_SHARED VkShaderStageFlags n48_tess_flags(id p);
N48_SHARED BOOL n48_tess_graphics(id p,VkGraphicsPipelineCreateInfo *g,VkPipelineShaderStageCreateInfo stages[4],VkPipelineTessellationStateCreateInfo *t);
N48_SHARED BOOL n48_tess_draw_allowed(id p,VkPrimitiveTopology t);
#else
BOOL n48_tess_enabled;
static char n48t_pipeline_key,n48t_encoder_key;
BOOL n48_tess_hidden_selector(Class cls,SEL sel) {
    if(strcmp(class_getName(cls),"N48RenderEncoder"))return NO;
    const char *n=sel_getName(sel);
    BOOL added=!strncmp(n,"drawPatches:",12) || !strncmp(n,"drawIndexedPatches:",19) || !strcmp(n,"setTessellationFactorScale:") || !strcmp(n,"setTessellationFactorBuffer:offset:instanceStride:");
    return added && n48_m3_status()!=N48M3_ENABLED;
}
@interface N48TessPipeline : NSObject {
@public NSData *control,*evaluation; NSDictionary *package; MTLRenderPipelineDescriptor *descriptor;
VkShaderModule tc,te; uint32_t cp; BOOL quad;
}
@end
@implementation N48TessPipeline
- (void)dealloc { if(N48R.ok) {if(tc)vkDestroyShaderModule(N48R.dev,tc,NULL);if(te)vkDestroyShaderModule(N48R.dev,te,NULL);} }
@end
@interface N48TessBindings : NSObject {
@public N48Buffer *factor; NSUInteger offset,stride; float scale;
}
@end
@implementation N48TessBindings
- (instancetype)init { self=[super init];if(self)scale=1;return self; }
@end
static N48TessPipeline *n48_tess_state(id p) { return n48_m3_status()==N48M3_ENABLED?objc_getAssociatedObject(p,&n48t_pipeline_key):nil; }
VkShaderStageFlags n48_tess_flags(id p) { return n48_tess_state(p)?VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT|VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT:VK_SHADER_STAGE_VERTEX_BIT; }
BOOL n48_tess_draw_allowed(id p,VkPrimitiveTopology t) { return n48t_draw_kind(n48_tess_state(p)!=nil,t==VK_PRIMITIVE_TOPOLOGY_PATCH_LIST); }
static n48x_xlib n48t_xlib;
static int (*n48t_translate)(const uint8_t *,size_t,uint8_t **,size_t *,uint8_t **,size_t *,char *,size_t);
static void *n48_tess_worker(void *opaque) {
    N48MeshJob *j=opaque; j->rc=n48t_translate(j->request,j->length,&j->blob,&j->blobLen,&j->meta,&j->metaLen,j->why,sizeof j->why); return NULL;
}
static NSDictionary *n48_tess_package(NSDictionary *request,NSData **blob,NSError **error) {
    static dispatch_once_t once;static char why[512];
    dispatch_once(&once,^{if(!n48x_xlib_load(&n48t_xlib,n48x_xlib_path().fileSystemRepresentation,why,sizeof why))*(void **)&n48t_translate=dlsym(n48t_xlib.h,"n48x_translate_tess_v1");});
    if(!n48t_translate){if(error)*error=n48_err(N48T_ERROR,@"Metal 67: translator lacks n48x_translate_tess_v1");return nil;}
    NSData *req=[NSJSONSerialization dataWithJSONObject:request options:0 error:error];if(!req)return nil;
    N48MeshJob j={.request=req.bytes,.length=req.length};pthread_t thread;pthread_attr_t attr;pthread_attr_init(&attr);
    int rc=pthread_attr_setstacksize(&attr,8u*1024u*1024u);if(!rc)rc=pthread_create(&thread,&attr,n48_tess_worker,&j);pthread_attr_destroy(&attr);
    if(rc){if(error)*error=n48_err(N48T_ERROR,@"Metal 67: translator worker creation failed");return nil;}pthread_join(thread,NULL);
    NSDictionary *meta=nil;if(!j.rc){*blob=[NSData dataWithBytes:j.blob length:j.blobLen];meta=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:j.meta length:j.metaLen] options:0 error:error];}
    else if(error)*error=n48_err(N48T_ERROR,[NSString stringWithUTF8String:j.why]);
    n48t_xlib.freep(j.blob,j.blobLen);n48t_xlib.freep(j.meta,j.metaLen);return meta;
}
static NSData *n48_tess_stage(NSData *blob,NSDictionary *range) {
    uint64_t o=[range[@"offset"] unsignedLongLongValue],n=[range[@"length"] unsignedLongLongValue];char why[128];
    if(!n || (o|n)&3 || !n48t_range(o,n,blob.length))return nil;
    NSData *d=[blob subdataWithRange:NSMakeRange(o,n)];return n48_spv_valid(d.bytes,d.length,why,sizeof why)?d:nil;
}
BOOL n48_tess_configure(id p,id dev,MTLRenderPipelineDescriptor * __strong *desc,NSError **error) {
    if(n48_m3_status()!=N48M3_ENABLED)return YES;
    MTLRenderPipelineDescriptor *d=*desc;id fn=d.vertexFunction;
    if(!fn || [fn patchType]==MTLPatchTypeNone)return YES;
#define N48T_REFUSE(s) do {if(error)*error=n48_err(N48T_ERROR,(s));return NO;}while(0)
    if(!n48_tess_enabled)N48T_REFUSE(@"Metal 67: tessellationShader / shaderInt64 device feature unavailable");
    if(!n48x_active())N48T_REFUSE(@"Metal 67: in-process translation unavailable");
    if(!n48t_descriptor([fn patchControlPointCount],d.maxTessellationFactor,d.tessellationFactorFormat,d.tessellationControlPointIndexType,d.tessellationFactorStepFunction,d.tessellationPartitionMode,d.tessellationOutputWindingOrder,N48R.lim.maxTessellationGenerationLevel,N48R.lim.maxTessellationPatchSize))N48T_REFUSE(@"Metal 67: invalid tessellation descriptor or device limit");
    // Depth-only patch passes use n48_fs_lookup's empty fragment stage.
    BOOL shadowDepth = !d.fragmentFunction && (d.depthAttachmentPixelFormat != MTLPixelFormatInvalid ||
        d.stencilAttachmentPixelFormat != MTLPixelFormatInvalid) &&
        [[NSBundle mainBundle].bundleIdentifier isEqualToString:@"com.feralinteractive.shadowofthetombraider"];
    if([fn device]!=dev || (d.fragmentFunction ? [d.fragmentFunction device]!=dev : !shadowDepth) ||
       !d.rasterizationEnabled || d.maxVertexAmplificationCount>1 || d.supportIndirectCommandBuffers) {
        N48LOG("Metal 67 refused: vertexLocal=%d fragment=%d raster=%d views=%lu ICB=%d depth=%lu",
          [fn device]==dev, d.fragmentFunction!=nil, d.rasterizationEnabled, (unsigned long)d.maxVertexAmplificationCount,
          d.supportIndirectCommandBuffers, (unsigned long)d.depthAttachmentPixelFormat);
        N48T_REFUSE(@"Metal 67: requires local functions, rasterization, one view, no ICB");
    }
    if(d.vertexLinkedFunctions.functions.count || d.vertexLinkedFunctions.privateFunctions.count || d.vertexLinkedFunctions.groups.count)N48T_REFUSE(@"Metal 67: tessellation linked functions unsupported");
    NSString *ll=n48_mesh_air(fn,error);if(!ll)return NO;
    NSMutableArray *attrs=[NSMutableArray array];
    for(NSUInteger i=0;i<31;i++) {MTLVertexAttributeDescriptor *a=d.vertexDescriptor.attributes[i];if(!a || a.format==MTLVertexFormatInvalid)continue;
        if(a.bufferIndex>=27)N48T_REFUSE(@"Metal 67: vertex buffers 27..30 reserved");
        MTLVertexBufferLayoutDescriptor *l=d.vertexDescriptor.layouts[a.bufferIndex];
        [attrs addObject:@{@"location":@(i),@"buffer":@(a.bufferIndex),@"offset":@(a.offset),@"format":@(a.format),@"stride":@(l.stride),@"step":@(l.stepFunction),@"rate":@(l.stepRate)}];
    }
    NSDictionary *req=@{@"ll":ll,@"entry":[fn name],@"partition":@(d.tessellationPartitionMode),@"winding":@(d.tessellationOutputWindingOrder),@"attributes":attrs};
    NSData *blob=nil;NSDictionary *pack=n48_tess_package(req,&blob,error);if(!pack)return NO;
    if([pack[@"version"] intValue]!=1)N48T_REFUSE(@"Metal 67: invalid package version");
    N48TessPipeline *t=[N48TessPipeline new];t->package=pack;t->descriptor=[d copy];t->cp=[pack[@"control_points"] unsignedIntValue];t->quad=[pack[@"quad"] boolValue];
    if(t->cp!=(uint32_t)[fn patchControlPointCount] || t->quad!=([fn patchType]==MTLPatchTypeQuad))N48T_REFUSE(@"Metal 67: function/AIR patch shape mismatch");
    uint32_t c=[pack[@"components"] unsignedIntValue],pc=[pack[@"patch_components"] unsignedIntValue];
    if([pack[@"vertex_span"] unsignedIntValue]>N48R.lim.maxTessellationControlPerVertexOutputComponents || [pack[@"patch_span"] unsignedIntValue]>N48R.lim.maxTessellationControlPerPatchOutputComponents || c>N48R.lim.maxTessellationControlPerVertexOutputComponents || pc>N48R.lim.maxTessellationControlPerPatchOutputComponents || c*MAX(1,t->cp)+pc>N48R.lim.maxTessellationControlTotalOutputComponents || c>N48R.lim.maxTessellationEvaluationInputComponents)N48T_REFUSE(@"Metal 67: tessellation interface exceeds device component limits");
    NSDictionary *st=pack[@"stages"];t->control=n48_tess_stage(blob,st[@"control"]);t->evaluation=n48_tess_stage(blob,st[@"evaluation"]);
    NSData *vs=n48_tess_stage(blob,st[@"vertex"]);if(!vs||!t->control||!t->evaluation)N48T_REFUSE(@"Metal 67: invalid SPIR-V package");
    t->tc=n48_spv_module(t->control.bytes,t->control.length,"tessellation-control",error);if(!t->tc)return NO;
    t->te=n48_spv_module(t->evaluation.bytes,t->evaluation.length,"tessellation-evaluation",error);if(!t->te)return NO;
    NSMutableDictionary *vstage=[st[@"vertex"] mutableCopy];vstage[@"meta"]=pack[@"meta"];
    id vf=n48_mesh_function(dev,@"main",blob,vstage,MTLFunctionTypeVertex);if(!vf)N48T_REFUSE(@"Metal 67: generated vertex stage invalid");
    if(d.fragmentFunction && !n48x_translate_fn(d.fragmentFunction,"fragment",n48_now()+(uint64_t)N48G_SYNC_WAIT_MS*1000000ull))N48T_REFUSE(@"Metal 67: fragment translation refused");
    MTLRenderPipelineDescriptor *copy=[d copy];copy.vertexFunction=vf;copy.vertexDescriptor=nil;*desc=copy;
    if(shadowDepth) N48LOG("Shadow: depth-only patch stages translated");
    objc_setAssociatedObject(p,&n48t_pipeline_key,t,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return YES;
#undef N48T_REFUSE
}
BOOL n48_tess_reflect(id p,N48sRefl *r,NSError **error) {
    N48TessPipeline *t=n48_tess_state(p);if(!t)return YES;
    if(!r){if(error)*error=n48_err(N48T_ERROR,@"Metal 67: no fallback patch pipeline");return NO;}
    for(NSData *d in @[t->control,t->evaluation]) {N48sMod m={0};N48sRefl *extra=calloc(1,sizeof *extra);char why[256]="";
        BOOL bad=n48s_parse(d.bytes,d.length/4,&m,why,sizeof why) || n48s_reflect(&m,2,extra) || extra->pc_size || extra->maxset>0;
        if(!bad)for(unsigned b=0;b<N48S_MAXBIND;b++){N48sBind *a=&r->bind[0][b],*v=&extra->bind[0][b];if(!v->used)continue;if(a->used && (a->type!=v->type || a->count!=v->count)){bad=YES;break;}*a=*v;r->maxset=0;}
        n48s_free(&m);free(extra);if(bad){if(error)*error=n48_err(N48T_ERROR,@"Metal 67: incompatible tessellation descriptors, heap or push constants");return NO;}
    }
    uint64_t storage=0,uniform=0,sampled=0,images=0,samplers=0;
    for(unsigned b=0;b<N48S_MAXBIND;b++){N48sBind *a=&r->bind[0][b];if(!a->used)continue;switch(a->type){
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:storage+=a->count;break;
        case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:uniform+=a->count;break;
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:sampled+=a->count;break;
        case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:images+=a->count;break;
        case VK_DESCRIPTOR_TYPE_SAMPLER:samplers+=a->count;break;
        default:if(error)*error=n48_err(N48T_ERROR,@"Metal 67: unsupported tessellation descriptor kind");return NO;
    }}
    if(storage>N48R.lim.maxPerStageDescriptorStorageBuffers || uniform>N48R.lim.maxPerStageDescriptorUniformBuffers || sampled>N48R.lim.maxPerStageDescriptorSampledImages || images>N48R.lim.maxPerStageDescriptorStorageImages || samplers>N48R.lim.maxPerStageDescriptorSamplers || storage+uniform+sampled+images>N48R.lim.maxPerStageResources){if(error)*error=n48_err(N48T_ERROR,@"Metal 67: tessellation descriptor union exceeds per-stage device limits");return NO;}
    return YES;
}
BOOL n48_tess_graphics(id p,VkGraphicsPipelineCreateInfo *g,VkPipelineShaderStageCreateInfo stages[4],VkPipelineTessellationStateCreateInfo *tess) {
    N48TessPipeline *t=n48_tess_state(p);if(!t)return NO;
    memcpy(stages,g->pStages,2*sizeof *stages);
    stages[2]=(VkPipelineShaderStageCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,.module=t->tc,.pName="main"};
    stages[3]=(VkPipelineShaderStageCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,.module=t->te,.pName="main"};
    *tess=(VkPipelineTessellationStateCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO,.patchControlPoints=MAX(1,t->cp)};
    // Vulkan core's upper-left tessellation domain origin. No maintenance extension required.
    g->pStages=stages;g->stageCount=4;g->pTessellationState=tess;return YES;
}
#define N48T_LEGACY(TYPE,...) do {if(n48_m3_status()!=N48M3_ENABLED){struct objc_super sup={self,class_getSuperclass([N48RenderEncoder class])};((TYPE)objc_msgSendSuper)(&sup,_cmd,__VA_ARGS__);return;}}while(0)
@implementation N48RenderEncoder (Metal67Tessellation)
- (N48TessBindings *)n48TessBindings {N48TessBindings *b=objc_getAssociatedObject(self,&n48t_encoder_key);if(!b){b=[N48TessBindings new];objc_setAssociatedObject(self,&n48t_encoder_key,b,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}return b;}
- (BOOL)n48TessBuffer:(id)b offset:(NSUInteger)o alignment:(NSUInteger)a {
    if(_ended || ![b isKindOfClass:[N48Buffer class]] || [b device]!=[_cb device] || !n48t_buffer([b length],o,a,N48R.lim.maxStorageBufferRange)){[_cb n48Fail:@"Metal 67: invalid tessellation buffer, offset, alignment, range or encoder state"];return NO;}return YES;
}
- (void)setTessellationFactorBuffer:(id)b offset:(NSUInteger)o instanceStride:(NSUInteger)s {
    N48T_LEGACY(void (*)(struct objc_super *,SEL,id,NSUInteger,NSUInteger),b,o,s);
    if(_ended || s>UINT32_MAX || s%4 || (b && ![self n48TessBuffer:b offset:o alignment:4])){[_cb n48Fail:@"Metal 67: invalid factor binding"];return;}
    N48TessBindings *v=[self n48TessBindings];v->factor=b;v->offset=o;v->stride=s;[_cb n48Retain:b];
}
- (void)setTessellationFactorScale:(float)s {
    N48T_LEGACY(void (*)(struct objc_super *,SEL,float),s);
    if(_ended || !n48t_scale_valid(s)){[_cb n48Fail:@"Metal 67: invalid tessellation factor scale"];return;}[self n48TessBindings]->scale=s;
}
- (void)n48TessDraw:(NSUInteger)cp start:(NSUInteger)start count:(NSUInteger)count patches:(id)patches patchOffset:(NSUInteger)po indices:(id)indices indexOffset:(NSUInteger)io indexed:(BOOL)indexed instances:(NSUInteger)instances base:(NSUInteger)base {
    if(_ended || [_cb n48Error]){if(_ended)[_cb n48Fail:@"Metal 67: patch draw after endEncoding"];return;}
    N48TessPipeline *p=n48_tess_state(_pso);uint32_t vertices;
    if(!p || cp!=p->cp || !n48t_draw(cp,start,count,instances,base,&vertices) || !n48t_index_kind(p->descriptor.tessellationControlPointIndexType,indexed,cp)){[_cb n48Fail:@"Metal 67: patch draw/pipeline shape, index type or arithmetic mismatch"];return;}
    if(!count || !instances)return;
    N48TessBindings *b=[self n48TessBindings];
    if(![self n48TessBuffer:b->factor offset:b->offset alignment:4])return;
    if(patches && (![self n48TessBuffer:patches offset:po alignment:4] || !n48t_index_range(po,start,count,4,[patches length]))){[_cb n48Fail:@"Metal 67: patch index range exceeds buffer"];return;}
    unsigned it=(unsigned)p->descriptor.tessellationControlPointIndexType,iw=it==1?2:4;
    if(indexed && (![self n48TessBuffer:indices offset:io alignment:iw] || (!patches && !n48t_index_range(io,start*cp,count*cp,iw,[indices length])))){[_cb n48Fail:@"Metal 67: control-point index range exceeds buffer"];return;}
    uint64_t factorEnd;
    if(!n48t_factor_offset((unsigned)p->descriptor.tessellationFactorStepFunction&2,p->quad,b->offset,b->stride,0,instances-1,[b->factor length],&factorEnd)){[_cb n48Fail:@"Metal 67: factor instance range exceeds buffer"];return;}
    if(!patches && !n48t_factor_offset((unsigned)p->descriptor.tessellationFactorStepFunction,p->quad,b->offset,b->stride,start+count-1,instances-1,[b->factor length],&factorEnd)){[_cb n48Fail:@"Metal 67: factor range exceeds buffer"];return;}
    uint32_t params[N48T_WORDS]={0};params[0]=(uint32_t)start;params[1]=(uint32_t)base;params[2]=patches?1:0;params[3]=(uint32_t)p->descriptor.tessellationFactorStepFunction;
    params[4]=(uint32_t)b->stride;params[5]=(uint32_t)b->offset;float scale=p->descriptor.isTessellationFactorScaleEnabled?b->scale:1,maximum=(float)p->descriptor.maxTessellationFactor;
    memcpy(&params[6],&scale,4);memcpy(&params[7],&maximum,4);params[8]=(uint32_t)io;params[9]=(uint32_t)po;params[10]=indexed?it:0;
    N48StageState saved=_sv;
    for(NSNumber *slot in p->package[@"attribute_buffers"]) {unsigned k=slot.unsignedIntValue;if(k>=27 || ![self n48TessBuffer:_sv.buf[k].b offset:_sv.buf[k].off alignment:4])return;params[16+k]=(uint32_t)_sv.buf[k].off;}
    N48Buffer *upload=nil;NSUInteger offset=0;if(![_cb n48Bytes:params length:sizeof params buffer:&upload offset:&offset])return;
    // Generated stages see whole buffers; the upload ring offset remains aligned.
    for(NSNumber *slot in p->package[@"attribute_buffers"])_sv.buf[slot.unsignedIntValue].off=0;
    _sv.buf[27]=(N48BufSlot){b->factor,0};_sv.buf[28]=(N48BufSlot){patches,0};_sv.buf[29]=(N48BufSlot){indices,0};_sv.buf[30]=(N48BufSlot){upload,offset};
    [_cb n48Retain:patches];[_cb n48Retain:indices];[_cb n48Retain:b->factor];_dvc=vertices;
    if([self n48PrepareDraw:VK_PRIMITIVE_TOPOLOGY_PATCH_LIST])vkCmdDraw([_cb vk],vertices,(uint32_t)instances,0,(uint32_t)base);
    _sv=saved;
}
- (void)drawPatches:(NSUInteger)n patchStart:(NSUInteger)s patchCount:(NSUInteger)c patchIndexBuffer:(id)p patchIndexBufferOffset:(NSUInteger)o instanceCount:(NSUInteger)i baseInstance:(NSUInteger)b {
    N48T_LEGACY(void (*)(struct objc_super *,SEL,NSUInteger,NSUInteger,NSUInteger,id,NSUInteger,NSUInteger,NSUInteger),n,s,c,p,o,i,b);
    [self n48TessDraw:n start:s count:c patches:p patchOffset:o indices:nil indexOffset:0 indexed:NO instances:i base:b];
}
- (void)drawIndexedPatches:(NSUInteger)n patchStart:(NSUInteger)s patchCount:(NSUInteger)c patchIndexBuffer:(id)p patchIndexBufferOffset:(NSUInteger)o controlPointIndexBuffer:(id)x controlPointIndexBufferOffset:(NSUInteger)y instanceCount:(NSUInteger)i baseInstance:(NSUInteger)b {
    N48T_LEGACY(void (*)(struct objc_super *,SEL,NSUInteger,NSUInteger,NSUInteger,id,NSUInteger,id,NSUInteger,NSUInteger,NSUInteger),n,s,c,p,o,x,y,i,b);
    [self n48TessDraw:n start:s count:c patches:p patchOffset:o indices:x indexOffset:y indexed:YES instances:i base:b];
}
- (void)drawPatches:(NSUInteger)n patchIndexBuffer:(id)p patchIndexBufferOffset:(NSUInteger)o indirectBuffer:(id)b indirectBufferOffset:(NSUInteger)bo {
    N48T_LEGACY(void (*)(struct objc_super *,SEL,NSUInteger,id,NSUInteger,id,NSUInteger),n,p,o,b,bo);
    (void)n;(void)p;(void)o;(void)b;(void)bo;if(!n48t_indirect_supported())[_cb n48Fail:@"Metal 67: indirect patch draw requires a GPU patch-count/parameter conversion contract; no CPU snapshot"];
}
- (void)drawIndexedPatches:(NSUInteger)n patchIndexBuffer:(id)p patchIndexBufferOffset:(NSUInteger)o controlPointIndexBuffer:(id)x controlPointIndexBufferOffset:(NSUInteger)y indirectBuffer:(id)b indirectBufferOffset:(NSUInteger)bo {
    N48T_LEGACY(void (*)(struct objc_super *,SEL,NSUInteger,id,NSUInteger,id,NSUInteger,id,NSUInteger),n,p,o,x,y,b,bo);
    (void)n;(void)p;(void)o;(void)x;(void)y;(void)b;(void)bo;if(!n48t_indirect_supported())[_cb n48Fail:@"Metal 67: indirect indexed patch draw requires a GPU conversion contract; no CPU snapshot"];
}
@end
#undef N48T_LEGACY
#endif
