// Applications only. Device creation predates singleFPConfig, so enable offered
// features here; pipeline/encoder use is restricted to GL. One independent retry.
VkPhysicalDeviceFeatures gl92Before = ef;
VkPhysicalDeviceProvokingVertexFeaturesEXT gl92Prov = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT };
BOOL gl92Attempt = !n48_is_ws();
if (gl92Attempt) {
    ef.alphaToOne = pf.alphaToOne; ef.imageCubeArray = pf.imageCubeArray;
    ef.wideLines = pf.wideLines; ef.largePoints = pf.largePoints;
    ef.fillModeNonSolid = pf.fillModeNonSolid; ef.depthClamp = pf.depthClamp; ef.logicOp = pf.logicOp;
    n48gl92_features = ef;
    uint32_t count = 0; BOOL offered = NO;
    if (vkGetPhysicalDeviceFeatures2 && vkEnumerateDeviceExtensionProperties &&
        vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &count, NULL) == VK_SUCCESS && count && count <= 4096) {
        VkExtensionProperties *ext = calloc(count, sizeof *ext);
        if (ext && vkEnumerateDeviceExtensionProperties(N48R.pd, NULL, &count, ext) == VK_SUCCESS)
            for (uint32_t i=0; i<count; i++) offered |= !strcmp(ext[i].extensionName, VK_EXT_PROVOKING_VERTEX_EXTENSION_NAME);
        free(ext);
    }
    if (offered) {
        VkPhysicalDeviceFeatures2 query = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &gl92Prov };
        vkGetPhysicalDeviceFeatures2(N48R.pd, &query);
        VkPhysicalDeviceProvokingVertexPropertiesEXT prop = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_PROPERTIES_EXT };
        VkPhysicalDeviceProperties2 props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &prop };
        if (vkGetPhysicalDeviceProperties2) vkGetPhysicalDeviceProperties2(N48R.pd, &props);
        if (gl92Prov.provokingVertexLast && prop.provokingVertexModePerPipeline) {
            gl92Prov.transformFeedbackPreservesProvokingVertex = VK_FALSE;
            gl92Prov.pNext = (void *)dci.pNext; dci.pNext = &gl92Prov;
            devExts[dci.enabledExtensionCount++] = VK_EXT_PROVOKING_VERTEX_EXTENSION_NAME;
            n48gl92_provoking = YES;
        }
    }
}
