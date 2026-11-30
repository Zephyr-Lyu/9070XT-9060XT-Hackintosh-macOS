// The renderer supplies raw uint32 words, including FLOAT bit patterns. A
// pixelFormat accompanies them and determines FLOAT versus INT custom border.
VkSamplerCustomBorderColorCreateInfoEXT gl108Custom={ .sType=VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT };
if (_gl92Desc && n48gl92_uint(d,@"borderColorSPI")==3) {
    if (!n48gl108_border) { if (err) *err=n48_err(72,@"GL custom border feature was not enabled"); return nil; }
    NSUInteger pf=n48gl92_uint(d,@"pixelFormat");
    const N48Fmt *fmt=n48_fmt_any(pf);
    if (!fmt) { if (err) *err=n48_err(72,@"GL custom border pixel format is unsupported"); return nil; }
    for (unsigned i=0;i<4;i++) {
        SEL s=NSSelectorFromString([NSString stringWithFormat:@"customBorderColorValue_%u",i]);
        if (![d respondsToSelector:s]) { if (err) *err=n48_err(72,@"GL custom border descriptor has no component getter"); return nil; }
        gl108Custom.customBorderColor.uint32[i]=((uint32_t(*)(id,SEL))objc_msgSend)(d,s);
    }
    gl108Custom.format=VK_FORMAT_UNDEFINED;
    c.custom=&gl108Custom; c.customInteger=(fmt->flags & (N48F_UINT|N48F_SINT)) != 0;
}
