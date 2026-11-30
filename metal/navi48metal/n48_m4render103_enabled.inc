/* Retry paths may restore ef; never confuse offered features with enabled ones. */
if(n48_m4_status()==N48M4_ENABLED){
    n48m103_features=ef;
    VkBool32 viewport105=VK_FALSE;n48m105_multiview=VK_FALSE;
    for(const VkBaseInStructure *c=dci.pNext;c;c=c->pNext) {
        if(c->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES)n48m105_multiview=((const VkPhysicalDeviceMultiviewFeatures *)c)->multiview;
        if(c->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)viewport105=((const VkPhysicalDeviceVulkan12Features *)c)->shaderOutputViewportIndex;
    }
    n48m105_multiview=n48m105_multiview && viewport105 && ef.multiViewport && ef.shaderInt16;
}
