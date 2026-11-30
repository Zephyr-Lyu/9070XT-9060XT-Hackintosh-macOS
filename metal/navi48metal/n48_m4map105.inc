/* M4-only render-pass reference remapping. Shader locations, blend entries and
 * input-attachment bindings remain logical; VkAttachmentReference supplies the
 * physical index. No shader lookup or descriptor-write hook is introduced. */
#include "n48_m4map105.h"
static const char n48_m105_mapping_key;
static BOOL n48_m105_inherits(id pipeline) {
    return [objc_getAssociatedObject(pipeline,&n48_m105_mapping_key) boolValue];
}
static void n48_m105_mapping_copy(id source,id destination) {
    if(destination)objc_setAssociatedObject(destination,&n48_m105_mapping_key,objc_getAssociatedObject(source,&n48_m105_mapping_key),OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static NSData *n48_m105_identity(void) {
    const uint32_t map[8]={0,1,2,3,4,5,6,7};return [NSData dataWithBytes:map length:sizeof map];
}
#include "n48_m4map105_vk.h"
static VkRenderPass n48_m105_map_pass(const VkAttachmentDescription *ads,uint32_t physical,uint32_t depth,uint32_t logical,const uint32_t map[8],BOOL fetch,uint32_t viewMask) {
    n48m105_vk_plan plan;if(!n48m105_vk_map(&plan,ads,physical,depth,logical,map,fetch,viewMask))return VK_NULL_HANDLE;
    VkRenderPass pass=VK_NULL_HANDLE;
    return vkCreateRenderPass(N48R.dev,&plan.create,NULL,&pass)==VK_SUCCESS?pass:VK_NULL_HANDLE;
}
