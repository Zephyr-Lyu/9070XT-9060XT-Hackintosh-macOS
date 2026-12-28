// Entered only for a buffer-backed type 9 (texture buffer); no image, copies or image barriers. Metal 180: every application but WindowServer
// (MoltenVK makes each uniform texel VkBufferView such a texture), not only Apple's OpenGL renderer.
if (!n48_is_ws() && d.textureType == MTLTextureTypeTextureBuffer) {
    if (!n48gl94_buffer_format((unsigned)_pf) || d.height != 1 || d.depth != 1 || d.arrayLength != 1 || d.mipmapLevelCount != 1 || d.sampleCount != 1 || (d.usage & MTLTextureUsageRenderTarget)) BFAIL(194,@"unsupported GL texture-buffer descriptor");
    if (![b isKindOfClass:[N48Buffer class]] || [b device] != dev || !n48_radv_open(err)) BFAIL(194,@"invalid GL texture-buffer backing");
    if (!n48gl94_buffer_range(_w,_fmt->bpp,off,[b length],N48R.lim.minTexelBufferOffsetAlignment,N48R.lim.maxTexelBufferElements)) BFAIL(194,@"GL texture-buffer offset/range exceeds buffer or Vulkan alignment/element limit");
    VkFormatProperties fp = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd,_fmt->vk,&fp);
    if (!(fp.bufferFeatures & VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT)) BFAIL(194,@"format lacks uniform texel buffer support");
    PFN_vkCreateBufferView create = (PFN_vkCreateBufferView)vkGetDeviceProcAddr(N48R.dev,"vkCreateBufferView");
    _gl94DestroyView = (PFN_vkDestroyBufferView)vkGetDeviceProcAddr(N48R.dev,"vkDestroyBufferView");
    if (!create || !_gl94DestroyView) BFAIL(194,@"buffer-view entry points absent");
    VkBufferViewCreateInfo ci = { .sType=VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, .buffer=[b vkBuffer], .format=_fmt->vk, .offset=off, .range=_w*_fmt->bpp };
    VkResult r = create(N48R.dev,&ci,NULL,&_gl94BufferView);
    if (r != VK_SUCCESS) BFAIL(194,@"vkCreateBufferView = %d",r);
    _gl94Buffer=b; _hoff=off; _levels=1; _depth=1; _storageTexel = (fp.bufferFeatures & VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT) != 0;
    if (!_storageTexel) _usage &= ~MTLTextureUsageShaderWrite;
    N48LOG("GL texture-buffer: pf %lu vk %d texels %lu offset %lu bytes %llu",(unsigned long)_pf,_fmt->vk,(unsigned long)_w,(unsigned long)off,(unsigned long long)ci.range);
    return self;
}
