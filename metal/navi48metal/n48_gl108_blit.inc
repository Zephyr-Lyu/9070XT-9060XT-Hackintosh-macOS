// GL's shader DS resolve ends with these aspect/packed buffer copies. Vulkan
// core transfers each aspect; no hardware depth/stencil resolve is needed for
// this renderer route. Do not reinterpret packed D32S8 as eight depth bytes.
- (void)n48GL108Copy:(id)texture buffer:(id)buffer offset:(NSUInteger)off row:(NSUInteger)row image:(NSUInteger)image
              slice:(NSUInteger)slice level:(NSUInteger)level origin:(MTLOrigin)origin size:(MTLSize)size
             option:(NSUInteger)option upload:(BOOL)upload {
    if (![texture isKindOfClass:[N48Texture class]] || ![buffer isKindOfClass:[N48Buffer class]]) {
        [_cb n48Fail:@"GL depth/stencil copy: invalid resource class"]; return;
    }
    N48Texture *t=texture; N48Buffer *b=buffer; n48gl108_copy p;
    static dispatch_once_t single, multi;
    dispatch_once([t n48Samples]>1?&multi:&single,^{ fprintf(stderr,"N48GL109 aspect-copy upload=%d pf=%lu samples=%lu option=%lu size=%lux%lux%lu row=%lu image=%lu offset=%lu length=%lu route=%s\n",upload,(unsigned long)t.pixelFormat,(unsigned long)[t n48Samples],(unsigned long)option,(unsigned long)size.width,(unsigned long)size.height,(unsigned long)size.depth,(unsigned long)row,(unsigned long)image,(unsigned long)off,(unsigned long)b.length,[t n48Samples]>1?"multisample-refused":"single-aspect-plan"); });
    if ([t device]!=[_cb device] || [b device]!=[_cb device] || [t n48Samples]!=1 ||
        option>2 || !n48gl108_copy_plan((unsigned)t.pixelFormat,(unsigned)option,size.width,size.height,size.depth,row,image,off,b.length,&p) ||
        !n48_blit_region_ok(t,origin,size,level,slice,"GL depth/stencil copy")) {
        [_cb n48Fail:@"GL depth/stencil copy: invalid aspect, sample count, region or buffer range"]; return;
    }
    [_cb n48Retain:t]; [_cb n48Retain:b];
    VkCommandBuffer cmd=[_cb vk];
    n48_tex_to(cmd,t,upload?VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    // Batch the disjoint packed texels without allocating in proportion to the
    // texture. Padding is not a texel and remains untouched in both directions.
    VkBufferImageCopy regions[128]; uint32_t count=0;
    for (NSUInteger y=0;y<size.height;y++) for (NSUInteger x=0;x<(p.packed?size.width:1);x++)
        for (unsigned aspect=2;aspect<=4;aspect*=2) if (p.aspect & aspect) {
            regions[count++]=n48gl108_region(&p,off,(uint32_t)x,(uint32_t)y,aspect,(uint32_t)size.width,
                (uint32_t)origin.x,(uint32_t)origin.y,(uint32_t)level+[t n48ViewLevel],(uint32_t)slice+[t n48ViewSlice]);
            if (count==128 || (y+1==size.height && x+1==(p.packed?size.width:1) && aspect==(p.aspect&4?4u:2u))) {
                if (upload) vkCmdCopyBufferToImage(cmd,[b vkBuffer],[t vkImage],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,count,regions);
                else vkCmdCopyImageToBuffer(cmd,[t vkImage],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,[b vkBuffer],count,regions);
                count=0;
            }
        }
    n48_full_barrier(cmd);
    if (!upload) {
        VkMemoryBarrier host={ .sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT };
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
    }
}
