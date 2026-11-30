VkPhysicalDeviceMultiviewFeatures views105;
/* Only feature negotiation; the final enabled bits are captured after retries. */
if(n48_m4_status()==N48M4_ENABLED) {
    #include "n48_m4caps109.inc"
    views105=(VkPhysicalDeviceMultiviewFeatures){.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
    if(N48R.m3.any && vkGetPhysicalDeviceFeatures2) {
        VkPhysicalDeviceVulkan12Features offered={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        VkPhysicalDeviceFeatures2 query={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&offered};
        vkGetPhysicalDeviceFeatures2(N48R.pd,&query);
        want12.shaderOutputViewportIndex=offered.shaderOutputViewportIndex;
        want12.shaderOutputLayer=offered.shaderOutputLayer;
        VkPhysicalDeviceFeatures2 query105={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&views105};vkGetPhysicalDeviceFeatures2(N48R.pd,&query105);
        views105.multiviewGeometryShader=VK_FALSE;views105.multiviewTessellationShader=VK_FALSE;
        VkPhysicalDeviceMultiviewProperties props105={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES};
        VkPhysicalDeviceProperties2 properties105={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,.pNext=&props105};if(vkGetPhysicalDeviceProperties2)vkGetPhysicalDeviceProperties2(N48R.pd,&properties105);n48m105_max_views=MIN(props105.maxMultiviewViewCount,32u);
        if(views105.multiview && n48m105_max_views>=2){views105.pNext=(void *)dci.pNext;dci.pNext=&views105;}
    }
    ef.shaderInt16=pf.shaderInt16;
    ef.multiViewport=pf.multiViewport;ef.depthBounds=pf.depthBounds;
    ef.depthClamp=pf.depthClamp;ef.fillModeNonSolid=pf.fillModeNonSolid;
}
