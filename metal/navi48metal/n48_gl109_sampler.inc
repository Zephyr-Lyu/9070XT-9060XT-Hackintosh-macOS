if (_gl92Desc) {
    const N48Fmt *format=n48_fmt_any(n48gl92_uint(d,@"pixelFormat"));
    c.customInteger=format && (format->flags & (N48F_UINT|N48F_SINT));
    static dispatch_once_t first, custom;
    NSUInteger kind=n48gl92_uint(d,@"borderColorSPI");
    dispatch_once(&first,^{ fprintf(stderr,"N48GL109 sampler first kind=%lu address=%d/%d/%d borderEnabled=%d\n",(unsigned long)kind,c.as,c.at,c.ar,n48gl108_border); });
    if (kind==3) dispatch_once(&custom,^{ fprintf(stderr,"N48GL109 sampler custom kind=3 pixelFormat=%lu address=%d/%d/%d borderEnabled=%d\n",(unsigned long)n48gl92_uint(d,@"pixelFormat"),c.as,c.at,c.ar,n48gl108_border); });
}
