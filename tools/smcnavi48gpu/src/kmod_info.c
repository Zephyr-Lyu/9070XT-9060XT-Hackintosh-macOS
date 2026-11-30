// kmod glue for SMCNavi48GPU: _start/_stop from libkmod call the plugin's kern_start / kern_stop (never unloaded).
#include <mach/mach_types.h>
#include <libkern/OSKextLib.h>
extern kern_return_t _start(kmod_info_t *ki, void *data);
extern kern_return_t _stop(kmod_info_t *ki, void *data);
extern kern_return_t SMCNavi48GPU_kern_start(kmod_info_t *ki, void *data);
extern kern_return_t SMCNavi48GPU_kern_stop(kmod_info_t *ki, void *data);
KMOD_EXPLICIT_DECL(local.smcnavi48gpu, "1.1.2", _start, _stop)
__private_extern__ kmod_start_func_t *_realmain = SMCNavi48GPU_kern_start;
__private_extern__ kmod_stop_func_t  *_antimain = SMCNavi48GPU_kern_stop;
