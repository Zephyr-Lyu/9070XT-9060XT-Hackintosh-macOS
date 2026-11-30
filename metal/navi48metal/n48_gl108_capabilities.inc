@interface MTLIOAccelDevice (N48GL108Capabilities)
- (BOOL)supportsCustomBorderColor;
- (BOOL)supportsBlackOrWhiteSamplerBorderColors;
@end
@implementation Navi48Device (N48GL108Capabilities)
- (BOOL)supportsBlackOrWhiteSamplerBorderColors {
    n48gl109_early(__builtin_return_address(0));
    if (atomic_load_explicit(&n48gl_live,memory_order_relaxed) && !n48_is_ws()) {
        static dispatch_once_t once;
        dispatch_once(&once,^{ fprintf(stderr,"N48GL109 standard-border answer=1\n"); });
        return YES;
    }
    return [super supportsBlackOrWhiteSamplerBorderColors];
}
- (BOOL)supportsCustomBorderColor {
    // Preserve the inherited answer and device creation outside the GL renderer.
    // A private capability query can precede the old singleFPConfig marker.
    BOOL caller=n48gl109_caller(__builtin_return_address(0));
    atomic_fetch_add(&n48gl109_borderQueries,1);
    if (caller) atomic_fetch_add(&n48gl109_borderCallers,1);
    if (!n48_is_ws() && (caller || atomic_load_explicit(&n48gl_live,memory_order_relaxed))) {
        atomic_store_explicit(&n48gl_live,1,memory_order_relaxed);
        n48gl109_watch();
        BOOL wasReady=N48R.ok, wasTried=N48R.tried;
        BOOL answer=n48_radv_open(NULL) && n48gl108_border;
        static dispatch_once_t once;
        dispatch_once(&once,^{ fprintf(stderr,"N48GL109 capability called=1 callerRenderer=%d triedBefore=%d readyBefore=%d answer=%d\n",caller,wasTried,wasReady,answer); });
        return answer;
    }
    return [super supportsCustomBorderColor];
}
@end
