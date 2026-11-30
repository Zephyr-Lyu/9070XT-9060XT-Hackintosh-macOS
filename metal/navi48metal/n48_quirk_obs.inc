// n48_quirk_obs.inc (Metal 92, reviewer): an APPLICATION QUIRK, OBS only.
// OBS 33's mac-capture plugin asks ScreenCaptureKit for 'RGhA' (64-bit half-float) display streams on macOS 15+ (plugin disassembly:
// __isPlatformVersionAtLeast(macOS 15) ? 'RGhA' : 'BGRA'). WindowServer's SLDisplayStreamSupportsPixelFormat answers yes for 'RGhA'
// only when SLSServerIsAppleSilicon, so on this x86 machine every such stream is refused ("Start stream failed: The stream is nil",
// SLContentStreamCreate 0x3e8): OBS's "macOS Screen Capture" source stays black. Proven both ways on the card (13 Nov): OBS with the
// format forced to 'BGRA' starts, a probe with 'RGhA' is refused. This is Apple's rule on Intel, not something the GPU driver can
// satisfy; the bundle is loaded in OBS anyway (its OpenGL goes through our Metal device), so it turns that one request into 'BGRA',
// which OBS's frame path handles (it reads the IOSurface's own format). Nothing else is touched, and only in a process whose main
// bundle is com.obsproject.obs-studio. Kill file: /private/tmp/n48m-noobsquirk.
#ifndef N48_QUIRK_OBS
#define N48_QUIRK_OBS
#define N48Q_OBS_KILL "/private/tmp/n48m-noobsquirk"
static IMP n48q_scInit;
static _Atomic int n48q_done;
static id n48q_sc_init(id self, SEL _cmd, id filter, id config, id delegate) {
    SEL get = sel_registerName("pixelFormat"), set = sel_registerName("setPixelFormat:");
    if (config && [config respondsToSelector:get] && [config respondsToSelector:set] &&
        ((uint32_t (*)(id, SEL))objc_msgSend)(config, get) == (uint32_t)'RGhA') {
        ((void (*)(id, SEL, uint32_t))objc_msgSend)(config, set, (uint32_t)'BGRA');
        N48_ONCE("quirk (OBS): ScreenCaptureKit stream asked for 'RGhA', which WindowServer supports only on Apple Silicon: changed to 'BGRA'");
    }
    return ((id (*)(id, SEL, id, id, id))n48q_scInit)(self, _cmd, filter, config, delegate);
}
// YES when there is nothing more to wait for (hooked, or the class has no such method).
static BOOL n48q_obs_try(void) {
    if (atomic_load_explicit(&n48q_done, memory_order_relaxed)) return YES;
    Class c = objc_lookUpClass("SCStream");
    if (!c) return NO;                                   // ScreenCaptureKit is not loaded yet (OBS loads its plug-ins after OpenGL)
    Method m = class_getInstanceMethod(c, sel_registerName("initWithFilter:configuration:delegate:"));
    if (atomic_exchange(&n48q_done, 1)) return YES;
    if (!m) { N48LOG("quirk (OBS): SCStream has no -initWithFilter:configuration:delegate:; nothing hooked"); return YES; }
    n48q_scInit = method_getImplementation(m);           // set BEFORE the swap: a call racing with it must find the original
    method_setImplementation(m, (IMP)n48q_sc_init);
    N48LOG("quirk (OBS): ScreenCaptureKit 'RGhA' -> 'BGRA' installed");
    return YES;
}
__attribute__((constructor)) static void n48q_obs_ctor(void) {
    const char *pn = getprogname();
    if (!pn || strcmp(pn, "OBS")) return;                // one string compare in every other process
    CFStringRef bid = CFBundleGetMainBundle() ? CFBundleGetIdentifier(CFBundleGetMainBundle()) : NULL;
    if (!bid || !CFEqual(bid, CFSTR("com.obsproject.obs-studio")) || access(N48Q_OBS_KILL, F_OK) == 0) return;
    if (n48q_obs_try()) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{   // until the plug-in has loaded ScreenCaptureKit (at most 30 s)
        for (int i = 0; i < 30000 && !n48q_obs_try(); i++) usleep(1000);
    });
}
#endif
