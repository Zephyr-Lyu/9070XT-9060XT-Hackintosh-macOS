if (r != VK_SUCCESS && n48gl108_border) {
    n48gl108_border=NO;
    uint32_t n=0;
    for (uint32_t i=0;i<dci.enabledExtensionCount;i++)
        if (strcmp(devExts[i],VK_EXT_CUSTOM_BORDER_COLOR_EXTENSION_NAME) &&
            strcmp(devExts[i],VK_EXT_BORDER_COLOR_SWIZZLE_EXTENSION_NAME)) devExts[n++]=devExts[i];
    dci.enabledExtensionCount=n;
    if (dci.pNext==&gl108Border) dci.pNext=gl108Swizzle.pNext;
    else for (VkBaseOutStructure *p=(VkBaseOutStructure *)dci.pNext;p;p=p->pNext)
        if ((void *)p->pNext==&gl108Border) { p->pNext=gl108Swizzle.pNext; break; }
    r=vkCreateDevice(N48R.pd,&dci,NULL,&N48R.dev);
}
