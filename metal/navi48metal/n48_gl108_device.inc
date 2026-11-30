// The renderer asks supportsCustomBorderColor before singleFPConfig and before
// its argumentBuffersSupport query opens Vulkan. This is a GL-only request.
VkPhysicalDeviceCustomBorderColorFeaturesEXT gl108Border = {
    .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT };
VkPhysicalDeviceBorderColorSwizzleFeaturesEXT gl108Swizzle = {
    .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BORDER_COLOR_SWIZZLE_FEATURES_EXT };
if (atomic_load_explicit(&n48gl_live, memory_order_relaxed) && !n48_is_ws() &&
    vkGetPhysicalDeviceFeatures2 && vkEnumerateDeviceExtensionProperties) {
    uint32_t n = 0; BOOL offered = NO, swizzle = NO;
    if (vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&n,NULL) == VK_SUCCESS && n && n <= 4096) {
        VkExtensionProperties *e = calloc(n,sizeof *e);
        if (e && vkEnumerateDeviceExtensionProperties(N48R.pd,NULL,&n,e) == VK_SUCCESS)
            for (uint32_t i=0;i<n;i++) {
                offered |= !strcmp(e[i].extensionName,VK_EXT_CUSTOM_BORDER_COLOR_EXTENSION_NAME);
                swizzle |= !strcmp(e[i].extensionName,VK_EXT_BORDER_COLOR_SWIZZLE_EXTENSION_NAME);
            }
        free(e);
    }
    if (offered && swizzle) {
        gl108Border.pNext=&gl108Swizzle;
        VkPhysicalDeviceFeatures2 q = { .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&gl108Border };
        vkGetPhysicalDeviceFeatures2(N48R.pd,&q);
        if (gl108Border.customBorderColors && gl108Border.customBorderColorWithoutFormat &&
            gl108Swizzle.borderColorSwizzle && gl108Swizzle.borderColorSwizzleFromImage) {
            gl108Swizzle.pNext=(void *)dci.pNext; dci.pNext=&gl108Border;
            devExts[dci.enabledExtensionCount++]=VK_EXT_CUSTOM_BORDER_COLOR_EXTENSION_NAME;
            devExts[dci.enabledExtensionCount++]=VK_EXT_BORDER_COLOR_SWIZZLE_EXTENSION_NAME;
            n48gl108_border=YES;
        }
    }
}
