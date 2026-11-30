// The renderer loads its built-in metallib BEFORE its border capability query.
// That framework load can ask argumentBuffersSupport and open Vulkan. Recognize
// the direct vendorName query which precedes that load (renderer 0x65c9).
static _Atomic unsigned n48gl109_borderQueries, n48gl109_borderCallers;
static void n48gl109_chain(const VkDeviceCreateInfo *info,BOOL final,VkResult result) {
    if(!atomic_load_explicit(&n48gl_live,memory_order_relaxed) || n48_is_ws())return;
    static dispatch_once_t first,last;
    dispatch_once(final?&last:&first,^{
        unsigned borderNode=0,swizzleNode=0,borderExtension=0,swizzleExtension=0;
        for(const VkBaseInStructure *p=info->pNext;p;p=p->pNext) {
            borderNode+=p->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT;
            swizzleNode+=p->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BORDER_COLOR_SWIZZLE_FEATURES_EXT;
        }
        for(uint32_t i=0;i<info->enabledExtensionCount;i++) {
            borderExtension+=!strcmp(info->ppEnabledExtensionNames[i],VK_EXT_CUSTOM_BORDER_COLOR_EXTENSION_NAME);
            swizzleExtension+=!strcmp(info->ppEnabledExtensionNames[i],VK_EXT_BORDER_COLOR_SWIZZLE_EXTENSION_NAME);
        }
        fprintf(stderr,"N48GL109 create-chain final=%d result=%d borderNode=%u swizzleNode=%u borderExtension=%u swizzleExtension=%u enabled=%d\n",
            final,result,borderNode,swizzleNode,borderExtension,swizzleExtension,n48gl108_border);
    });
}
static void n48gl109_summary(void) {
    fprintf(stderr,"N48GL109 exit borderQueries=%u rendererCallers=%u ready=%d borderEnabled=%d\n",
        atomic_load(&n48gl109_borderQueries),atomic_load(&n48gl109_borderCallers),N48R.ok,n48gl108_border);
}
static void n48gl109_watch(void) {
    if(n48_is_ws())return;
    static dispatch_once_t once;dispatch_once(&once,^{atexit(n48gl109_summary);});
}
static void n48gl109_legacy_marker(void) {
    if(n48_is_ws())return;
    n48gl109_watch();static dispatch_once_t once;
    dispatch_once(&once,^{fprintf(stderr,"N48GL109 legacy-marker tried=%d ready=%d borderQueries=%u rendererCallers=%u\n",
        N48R.tried,N48R.ok,atomic_load(&n48gl109_borderQueries),atomic_load(&n48gl109_borderCallers));});
}
static BOOL n48gl109_caller(void *address) {
    Dl_info image={0};
    return dladdr(address,&image) && image.dli_fname &&
        strstr(image.dli_fname,"/AppleMetalOpenGLRenderer.bundle/Contents/MacOS/AppleMetalOpenGLRenderer");
}
static void n48gl109_early(void *address) {
    if (!n48gl109_caller(address) || n48_is_ws()) return;
    atomic_store_explicit(&n48gl_live,1,memory_order_relaxed);
    n48gl109_watch();
    static dispatch_once_t once;
    dispatch_once(&once,^{ fprintf(stderr,"N48GL109 early caller=renderer tried=%d ready=%d border=%d\n",N48R.tried,N48R.ok,n48gl108_border); });
}
