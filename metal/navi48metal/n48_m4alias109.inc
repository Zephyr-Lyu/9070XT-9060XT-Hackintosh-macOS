/* M4 pool views only: real shared allocation, exact linear layout, persistent
 * GENERAL layout. The ordinary staged buffer-texture API is unchanged. */
#include "n48_m4alias109.h"
@interface N48Buffer (M109Backing)
- (BOOL)n48M109Backing:(VkDeviceMemory *)memory plan:(n48m109_alias *)plan;
@end
@implementation N48Buffer (M109Backing)
- (BOOL)n48M109Backing:(VkDeviceMemory *)memory plan:(n48m109_alias *)plan {
    if(_imported || _noacct || _hpHeap || !_ptr || ((_opts>>4)&15)!=MTLStorageModeShared || !_vkbuf)return NO;
    VkMemoryRequirements mr;vkGetBufferMemoryRequirements(N48R.dev,_vkbuf,&mr);
    int mt=_pooled?(int)(_pm.key/2):n48_find_mem(mr.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if(mt<0)return NO;
    *memory=_pooled?_pm.mem:_vkmem;
    plan->length=_len;plan->allocation=_pooled?_pm.size:_asz;plan->base=_pooled?_pm.off:0;plan->memoryType=(uint32_t)mt;
    return *memory!=VK_NULL_HANDLE;
}
@end
@interface N48M109BufferTexture : N48Texture
- (instancetype)initWithBuffer:(N48Buffer *)buffer descriptor:(MTLTextureDescriptor *)descriptor offset:(NSUInteger)offset row:(NSUInteger)row;
@end
@implementation N48M109BufferTexture
- (instancetype)initWithBuffer:(N48Buffer *)buffer descriptor:(MTLTextureDescriptor *)descriptor offset:(NSUInteger)offset row:(NSUInteger)row {
    self=[super init];if(!self)return nil;
    MTLTextureDescriptor *d=[descriptor copy];
    if(![buffer isKindOfClass:[N48Buffer class]] || ![d isKindOfClass:[MTLTextureDescriptor class]] ||
       d.textureType!=MTLTextureType2D || d.pixelFormat!=MTLPixelFormatRGBA8Uint || d.depth!=1 ||
       d.mipmapLevelCount!=1 || d.arrayLength!=1 || d.sampleCount!=1 || d.storageMode!=MTLStorageModeShared ||
       d.usage!=(MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite) || !d.width || !d.height ||
       d.width>UINT32_MAX || d.height>UINT32_MAX)return nil;
    n48m109_alias p={.offset=offset,.width=d.width,.height=d.height,.row=row};VkDeviceMemory memory=VK_NULL_HANDLE;
    if(![buffer n48M109Backing:&memory plan:&p])return nil;
    PFN_vkGetImageMemoryRequirements2 requirements=(PFN_vkGetImageMemoryRequirements2)vkGetDeviceProcAddr(N48R.dev,"vkGetImageMemoryRequirements2");
    if(!requirements || !vkGetPhysicalDeviceImageFormatProperties || !vkGetImageSubresourceLayout)return nil;
    _dev=buffer.device;_w=d.width;_h=d.height;_pf=d.pixelFormat;_fmt=n48_fmt(_pf);_usage=d.usage;
    _opts=buffer.resourceOptions;_levels=1;_depth=1;_layout=VK_IMAGE_LAYOUT_PREINITIALIZED;
    _swz=(MTLTextureSwizzleChannels){MTLTextureSwizzleRed,MTLTextureSwizzleGreen,MTLTextureSwizzleBlue,MTLTextureSwizzleAlpha};
    VkImageCreateInfo ci={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.flags=VK_IMAGE_CREATE_ALIAS_BIT,
        .imageType=VK_IMAGE_TYPE_2D,.format=_fmt->vk,.extent={(uint32_t)_w,(uint32_t)_h,1},.mipLevels=1,.arrayLayers=1,
        .samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_LINEAR,
        .usage=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT,.initialLayout=_layout};
    VkImageFormatProperties fp;
    if(vkGetPhysicalDeviceImageFormatProperties(N48R.pd,ci.format,ci.imageType,ci.tiling,ci.usage,ci.flags,&fp)!=VK_SUCCESS ||
       _w>fp.maxExtent.width || _h>fp.maxExtent.height || !(fp.sampleCounts&VK_SAMPLE_COUNT_1_BIT))return nil;
    if(vkCreateImage(N48R.dev,&ci,NULL,&_img)!=VK_SUCCESS)return nil;
    VkMemoryDedicatedRequirements dedicated={.sType=VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 mr={.sType=VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,.pNext=&dedicated};
    VkImageMemoryRequirementsInfo2 ri={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,.image=_img};requirements(N48R.dev,&ri,&mr);
    VkImageSubresource sub={.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT};VkSubresourceLayout layout;vkGetImageSubresourceLayout(N48R.dev,_img,&sub,&layout);
    p.imageSize=mr.memoryRequirements.size;p.alignment=mr.memoryRequirements.alignment;p.memoryBits=mr.memoryRequirements.memoryTypeBits;
    p.dedicated=dedicated.requiresDedicatedAllocation;p.layoutOffset=layout.offset;p.layoutSize=layout.size;p.rowPitch=layout.rowPitch;
    uint64_t binding=0;
    if(!n48m109_alias_plan(p,&binding)) {
        static dispatch_once_t once;dispatch_once(&once,^{fprintf(stderr,"N48M109 alias refused row=%llu actual=%llu size=%llu buffer=%llu alignment=%llu offset=%llu dedicated=%u\n",
            (unsigned long long)p.row,(unsigned long long)p.rowPitch,(unsigned long long)p.imageSize,(unsigned long long)p.length,
            (unsigned long long)p.alignment,(unsigned long long)p.offset,(unsigned)dedicated.requiresDedicatedAllocation);});return nil;
    }
    if(vkBindImageMemory(N48R.dev,_img,memory,binding)!=VK_SUCCESS)return nil;
    _hostBuf=buffer;_hoff=offset;_ibpr=row;_ibase=(uint8_t *)buffer.contents+offset;_iosLinear=YES;_m3ImageUsage=ci.usage;
    VkImageViewCreateInfo vi={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=_img,.viewType=VK_IMAGE_VIEW_TYPE_2D,
        .format=_fmt->vk,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    if(vkCreateImageView(N48R.dev,&vi,NULL,&_view)!=VK_SUCCESS)return nil;
    /* ID-only shaders need no CPU texture lookup. Establish GENERAL once,
     * preserving bytes; subsequent buffer/image writes use existing barriers. */
    if(!n48_oneshot(NULL,^(VkCommandBuffer cmd){
        VkImageMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask=VK_ACCESS_HOST_WRITE_BIT|VK_ACCESS_MEMORY_WRITE_BIT,.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT,
            .oldLayout=VK_IMAGE_LAYOUT_PREINITIALIZED,.newLayout=VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
            .image=self->_img,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT|VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,NULL,0,NULL,1,&barrier);
        self->_layout=VK_IMAGE_LAYOUT_GENERAL;
    })) {
        /* A failed wait may still own the image. Keep image AND buffer alive. */
        static NSMutableArray *quarantine;static dispatch_once_t once;dispatch_once(&once,^{quarantine=[NSMutableArray array];});
        @synchronized(quarantine){[quarantine addObject:self];}return nil;
    }
    return self;
}
@end
