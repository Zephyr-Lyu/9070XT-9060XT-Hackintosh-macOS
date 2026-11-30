/* Included inside the existing M4-only feature branch. Observation only:
 * these are offered features, not enabled features or family claims. */
static dispatch_once_t inventory109;
const VkQueueFamilyProperties *queues109=qf;
dispatch_once(&inventory109,^{
    VkPhysicalDeviceTimelineSemaphoreFeatures timeline={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
    VkPhysicalDeviceFeatures2 query={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&timeline};
    if(vkGetPhysicalDeviceFeatures2)vkGetPhysicalDeviceFeatures2(N48R.pd,&query);
    fprintf(stderr,"N48M109 offered timeline=%u sparseBinding=%u sparseBuffer=%u sparse2D=%u sparse3D=%u sparseAlias=%u sparseSamples=%u,%u,%u,%u strictNonresident=%u\n",
        timeline.timelineSemaphore,pf.sparseBinding,pf.sparseResidencyBuffer,pf.sparseResidencyImage2D,pf.sparseResidencyImage3D,pf.sparseResidencyAliased,
        pf.sparseResidency2Samples,pf.sparseResidency4Samples,pf.sparseResidency8Samples,pf.sparseResidency16Samples,pp.sparseProperties.residencyNonResidentStrict);
    for(uint32_t i=0;i<nq;i++)fprintf(stderr,"N48M109 queue family=%u flags=0x%x count=%u selected=%u\n",i,queues109[i].queueFlags,queues109[i].queueCount,i==qfi);
    PFN_vkGetPhysicalDeviceSparseImageFormatProperties sparse=(PFN_vkGetPhysicalDeviceSparseImageFormatProperties)n48_gipa(N48R.inst,"vkGetPhysicalDeviceSparseImageFormatProperties");
    if(sparse) {
        VkSparseImageFormatProperties properties[16];uint32_t count=16;
        sparse(N48R.pd,VK_FORMAT_R8G8B8A8_UINT,VK_IMAGE_TYPE_2D,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT,VK_IMAGE_TILING_OPTIMAL,&count,properties);
        fprintf(stderr,"N48M109 sparse RGBA8Uint2D sampledStorage count=%u (capacity=16)\n",count);
        for(uint32_t i=0;i<count && i<16;i++)fprintf(stderr,"N48M109 sparse aspect=0x%x granularity=%u,%u,%u flags=0x%x\n",properties[i].aspectMask,
            properties[i].imageGranularity.width,properties[i].imageGranularity.height,properties[i].imageGranularity.depth,properties[i].flags);
    }
});
