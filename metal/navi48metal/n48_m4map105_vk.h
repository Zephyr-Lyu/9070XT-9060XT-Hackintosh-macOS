/* M105: pure Vulkan render-pass plan; no device calls. */
#ifndef N48_M4MAP105_VK_H
#define N48_M4MAP105_VK_H
#include "n48_m4map105.h"
#include <string.h>
typedef struct {
    VkAttachmentReference refs[8],inputs[8],depth;
    VkSubpassDescription sub;
    VkSubpassDependency dependencies[3];
    uint32_t mask;
    VkRenderPassMultiviewCreateInfo multiview;
    VkRenderPassCreateInfo create;
} n48m105_vk_plan;
static inline int n48m105_vk_map(n48m105_vk_plan *p,const VkAttachmentDescription *ads,uint32_t physical,uint32_t depth,uint32_t logical,const uint32_t map[8],int fetch,uint32_t viewMask) {
    if(!p || !ads || !physical || physical>8 || depth>1 || !logical || logical>8 || !n48m105_map_valid(map))return 0;
    uint32_t used=0;for(uint32_t i=0;i<logical;i++){if(map[i]>=physical || (used&(1u<<map[i])))return 0;used|=1u<<map[i];}
    memset(p,0,sizeof(*p));p->depth=(VkAttachmentReference){physical,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    for(uint32_t i=0;i<logical;i++) {
        p->refs[i]=(VkAttachmentReference){map[i],fetch?VK_IMAGE_LAYOUT_GENERAL:VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        p->inputs[i]=(VkAttachmentReference){map[i],VK_IMAGE_LAYOUT_GENERAL};
    }
    p->sub=(VkSubpassDescription){.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,.colorAttachmentCount=logical,.pColorAttachments=p->refs,
        .inputAttachmentCount=fetch?logical:0,.pInputAttachments=fetch?p->inputs:NULL,.pDepthStencilAttachment=depth?&p->depth:NULL};
    p->dependencies[0]=(VkSubpassDependency){.srcSubpass=VK_SUBPASS_EXTERNAL,.dstSubpass=0,.srcStageMask=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,.dstStageMask=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,.srcAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT,.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT};
    p->dependencies[1]=p->dependencies[0];p->dependencies[1].srcSubpass=0;p->dependencies[1].dstSubpass=VK_SUBPASS_EXTERNAL;
    p->dependencies[2]=(VkSubpassDependency){.srcSubpass=0,.dstSubpass=0,.srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,.dstStageMask=VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,.dstAccessMask=VK_ACCESS_INPUT_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,.dependencyFlags=VK_DEPENDENCY_BY_REGION_BIT};
    p->mask=viewMask;p->multiview=(VkRenderPassMultiviewCreateInfo){.sType=VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,.subpassCount=1,.pViewMasks=&p->mask};
    p->create=(VkRenderPassCreateInfo){.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,.pNext=viewMask?&p->multiview:NULL,.attachmentCount=physical+depth,.pAttachments=ads,.subpassCount=1,.pSubpasses=&p->sub,.dependencyCount=fetch?3:2,.pDependencies=p->dependencies};
    return 1;
}
#endif
