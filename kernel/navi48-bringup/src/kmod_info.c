//
//  kmod_info.c — hand-written kmod glue for Navi48Bringup (see RDNA4FB for the
//  rationale). Link order: <objects> -lkmodc++ kmod_info.o -lkmod.
//
#include <mach/mach_types.h>
#include <libkern/OSKextLib.h>

extern kern_return_t _start(kmod_info_t *ki, void *data);
extern kern_return_t _stop(kmod_info_t *ki, void *data);

static kern_return_t n48_kmod_start(kmod_info_t *ki, void *data) { (void)ki; (void)data; return KERN_SUCCESS; }
static kern_return_t n48_kmod_stop (kmod_info_t *ki, void *data) { (void)ki; (void)data; return KERN_SUCCESS; }

// VCN43-BEGIN
#if 0 // preserve the supplied stale identity for source-reversion pins
// VCN43-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.909", _start, _stop)
// VCN43-BEGIN
#endif
// HDMI44-BEGIN
#if 0 // retained 922 identity for byte-reversion pins
// HDMI44-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.922", _start, _stop)
// HDMI44-BEGIN
#endif
// VCN46-BEGIN
// VCN48-BEGIN
// VCN49-BEGIN
// VCN50-BEGIN
// DP51-BEGIN
// VCN55-BEGIN
// VCN56-BEGIN
// VCN57-BEGIN
// VCN60-BEGIN
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.935", _start, _stop)
#if 0
// VCN60-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.932", _start, _stop)
// VCN60-BEGIN
#endif
// VCN60-END
#if 0
// VCN57-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.931", _start, _stop)
// VCN57-BEGIN
#endif
// VCN57-END
#if 0
// VCN56-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.930", _start, _stop)
// VCN56-BEGIN
#endif
// VCN56-END
#if 0
// VCN55-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.929", _start, _stop)
// VCN55-BEGIN
#endif
// VCN55-END
#if 0
// DP51-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.928", _start, _stop)
// DP51-BEGIN
#endif
// DP51-END
#if 0
// VCN50-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.928", _start, _stop)
// VCN50-BEGIN
#endif
// VCN50-END
#if 0
// VCN49-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.927", _start, _stop)
// VCN49-BEGIN
#endif
// VCN49-END
#if 0
// VCN48-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.925", _start, _stop)
// VCN48-BEGIN
#endif
// VCN48-END
#if 0
// VCN46-END
KMOD_EXPLICIT_DECL(com.navi48.bringup, "0.0.924", _start, _stop)
// VCN46-BEGIN
#endif
// VCN46-END
// HDMI44-END
// VCN43-END

__private_extern__ kmod_start_func_t *_realmain = n48_kmod_start;
__private_extern__ kmod_stop_func_t  *_antimain = n48_kmod_stop;
