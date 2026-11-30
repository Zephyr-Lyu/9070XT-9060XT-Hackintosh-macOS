if (r != VK_SUCCESS && gl92Attempt) {
    N48LOG("Metal 92: vkCreateDevice = %d; retry without GL raster features", r);
    ef = gl92Before; memset(&n48gl92_features, 0, sizeof n48gl92_features); n48gl92_provoking = NO;
    uint32_t count = 0;
    for (uint32_t i=0; i<dci.enabledExtensionCount; i++)
        if (strcmp(devExts[i], VK_EXT_PROVOKING_VERTEX_EXTENSION_NAME)) devExts[count++] = devExts[i];
    dci.enabledExtensionCount = count;
    if (dci.pNext == &gl92Prov) dci.pNext = gl92Prov.pNext;
    else for (VkBaseOutStructure *p=(VkBaseOutStructure *)dci.pNext; p; p=p->pNext)
        if ((void *)p->pNext == &gl92Prov) { p->pNext = gl92Prov.pNext; break; }
    r = vkCreateDevice(N48R.pd, &dci, NULL, &N48R.dev);
}
