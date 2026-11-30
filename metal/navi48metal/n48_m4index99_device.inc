/* M99: device-creation-only capability negotiation. No legacy draw hooks. */
const void *m99Next=dci.pNext;uint32_t m99Ext=dci.enabledExtensionCount;VkBool32 m99Robust=ef.robustBufferAccess;
VkPhysicalDeviceRobustness2FeaturesEXT m99R={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
VkPhysicalDeviceMaintenance5FeaturesKHR m99M={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR};
VkPhysicalDeviceDynamicRenderingFeaturesKHR m99D={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR};
BOOL m99Attempt=NO;
if(n48_m4_status()==N48M4_ENABLED && vkGetPhysicalDeviceFeatures2) {
    uint32_t count=0;BOOL robust=NO,maintenance=NO,dynamic=NO,depth=NO;
    if(vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&count,NULL)==VK_SUCCESS && count<=4096) {
        VkExtensionProperties *ext=calloc(count?:1,sizeof *ext);
        if(ext && vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&count,ext)==VK_SUCCESS)for(uint32_t i=0;i<count;i++) {
            robust|=!strcmp(ext[i].extensionName,VK_EXT_ROBUSTNESS_2_EXTENSION_NAME);
            maintenance|=!strcmp(ext[i].extensionName,VK_KHR_MAINTENANCE_5_EXTENSION_NAME);
            dynamic|=!strcmp(ext[i].extensionName,VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
            depth|=!strcmp(ext[i].extensionName,VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME);
        }
        free(ext);
    }
    if(robust && maintenance && dynamic && depth) {
        m99R.pNext=&m99M;m99M.pNext=&m99D;
        VkPhysicalDeviceFeatures2 q={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&m99R};vkGetPhysicalDeviceFeatures2(N48R.pd,&q);
        if(q.features.robustBufferAccess && m99R.robustBufferAccess2 && m99M.maintenance5 && m99D.dynamicRendering) {
            m99R.robustImageAccess2=VK_FALSE;m99R.nullDescriptor=VK_FALSE;
            ef.robustBufferAccess=VK_TRUE;m99D.pNext=(void *)dci.pNext;dci.pNext=&m99R;
            devExts[dci.enabledExtensionCount++]=VK_EXT_ROBUSTNESS_2_EXTENSION_NAME;
            devExts[dci.enabledExtensionCount++]=VK_KHR_MAINTENANCE_5_EXTENSION_NAME;
            devExts[dci.enabledExtensionCount++]=VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME;
            devExts[dci.enabledExtensionCount++]=VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME;
            m99Attempt=YES;
        }
    }
}
