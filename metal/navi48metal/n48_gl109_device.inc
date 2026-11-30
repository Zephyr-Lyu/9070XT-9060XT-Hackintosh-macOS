// Runs only at the GL device-create decision. The surrounding M108 negotiation
// remains the single source of truth; do not infer enablement from extension names.
if (atomic_load_explicit(&n48gl_live,memory_order_relaxed) && !n48_is_ws()) {
    static dispatch_once_t once;
    dispatch_once(&once,^{ fprintf(stderr,"N48GL109 device borderChain=%d custom=%u withoutFormat=%u swizzle=%u fromImage=%u extensions=%u\n",
        n48gl108_border,gl108Border.customBorderColors,gl108Border.customBorderColorWithoutFormat,
        gl108Swizzle.borderColorSwizzle,gl108Swizzle.borderColorSwizzleFromImage,dci.enabledExtensionCount); });
}
