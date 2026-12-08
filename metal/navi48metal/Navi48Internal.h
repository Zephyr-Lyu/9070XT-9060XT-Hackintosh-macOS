//
//  Navi48Internal.h — what the Navi48Metal translation units share.
//  Internal to the bundle: not an interface for other code. The declarations are in the order the single-file
//  source had them. A name under a "defined in" line is defined once, in that file, and used by others.
//
#pragma once
#define N48_SHARED __attribute__((visibility("hidden")))
#pragma clang diagnostic ignored "-Wnullability-completeness"   // as in a main source file: annotations are used where they matter

// Navi48Metal - Metal driver bundle for the Navi48 native stack (milestone #9, step 9c/9d).
// Spec: an internal design note section 4 and 5 (rows 9c/9d/9e); RE: NATIVE-S3-RE-KERNEL.md sections 1, 3.
//
// Superclass binding: MTLIOAccelDevice is an exported ObjC class of Metal.framework (the SDK's Metal.tbd lists
// it under objc-classes for x86_64-macos, and pvm.x86 - AppleParavirtGPUMetal - links _OBJC_CLASS_$_MTLIOAccelDevice
// the same way).  So the class is declared here WITHOUT ivars (non-fragile ABI: the subclass adds none, the real
// layout comes from Metal at load time) and linked at build time with -framework Metal.  No runtime class pair.
//
// Build-time switches (see build.sh):
//   N48_LAZY=1   supportLazyInitialization -> YES (9c/9d, default).  N48_LAZY=0 for 9e (base returns NO: CONFIRMED,
//                -[MTLIOAccelDevice supportLazyInitialization] at 0x7ff80f5a9cd3 is `xor eax,eax; ret`).
//   N48_9D=1     the 9d feature/limit queries (default).  N48_9D=0 leaves them to the MTLIOAccelDevice base.
#import <Foundation/Foundation.h>
#include <stdatomic.h>
#import <Metal/Metal.h>
#import <os/log.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <dlfcn.h>
#include <execinfo.h>   // backtrace() for n48s_bt_signal
#include <mach-o/loader.h>
#include <os/lock.h>
#include <sys/stat.h>
#include <mach-o/dyld.h>   // _NSGetExecutablePath (late admission)
#include <limits.h>
#include <sys/sysctl.h>
#include <crt_externs.h>
#include <CommonCrypto/CommonDigest.h>
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#import <IOKit/IOKitLib.h>
#include <IOSurface/IOSurfaceRef.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"   // written for one source file: not every part uses every function of it
#include "n48_spvrefl.h"
#pragma clang diagnostic pop
#include "n48_rootflag.h" // recording switches count only when root made the file
#include "n48_tess_impl.inc" // M67 declarations
#include "n48_rt_impl.inc" // M72 declarations
#include "n48_vft_impl.inc" // M71 declarations
#include "n48_heapalloc.h"
#include "n48_plane.h"
#include "n48_fallback_spv.h"
#include "n48_hotswap.h"
#include "n48_dumpacl.h"
#include "n48_scanabi.h"    // S5.2a: scanout ABI structs (verbatim copy of the Mesa header)
#include "Navi48DpPause.h"
#include "Navi48DpFrame.h"
#include "n48_dispflip.h"   // S5.2a: the pure D-copy state machine
#include "n48_m6x.h"        // bundle 13 (M6 Stage 1b): the monitor B's scanout decisions (instance 2: routing, enable, pool budget, keep-alive tick, re-copy)
#include "n48_m6route.h"    // bundle 11 (M6 Stage 1a): which display an IOSurface belongs to (the kernel's IOSurface ID -> instance table; host test: test-m6route.c)
#include "n48_m59.h"
#include "n48_viewtype.h"   // Which texture views exist (2D, 2D-array, cube; views of views); host test: tests/test-m71views.c
#include "n48_texdesc.h"    // bundle 9 (app crash study item 2): descriptor -> Vulkan image mapping incl. cube and 2D array (host tests: test-texdesc.c, test-vkimage.c)
#include "n48_depth.h"      // bundle 10: depth/stencil formats and pipeline state, MSAA, multisample resolve (host tests: test-depth.c, test-vkimage.c)
#include "n48_cienv.h"      // bundle 9 (app crash study item 1): CI_USE_MTL_DAG_FOR_CIKL_SRC=0 unless the process already set it (host test: test-cienv.c)
#include "n48_xlate.h"      // bundle 14: in-process shader translation for admitted applications (NATIVE-S8-INPROC.md; host tests: test-xlate.c, test-xlate-corpus.sh)
#include "n48_gate.h"       // GPU-apps G4 (kext 0.0.640): the pure load policy outside WindowServer - fail-closed gates, the kernel probe, the per-process cache path (host test: test-gate.c)
#include "n48_crc.h"        // native #12: opt-in per-frame CRC diagnostic (row sampling, accounting; host test: test-crc.c)
#include "n48_cblog.h"      // native #12 Stage 0b: pure cross-queue RAW-inversion bookkeeping (host test: test-cblog.c)
#include "n48_t1.h"        // native #12: T1 timing histograms + T2 pipeline-cache file format (host test: test-t1.c)
#include "n48_impcache.h"  // P4 import cache + classify cache decisions; build 16: F2 default-on, F1 fallback decision, failure-injection hook (host test: test-impcache.c)
#include "n48_ledger.h"    // build 16 (P5): live-import ledger (Step 0) + the F3 use-count policy (host test: test-ledger.c)
#include "n48_ioalias.h"   // build 16 (P1): per-command-buffer aliasing of IOSurface wrappers (host test: test-ioalias.c)
#include "n48_occ.h"       // build 18 (P2): occlusion queries - setVisibilityResultMode:offset: over Vulkan occlusion queries, the measured Metal semantics, the fail-safe (host test: test-occ.c)
#include "n48_intfmt.h"    // bundle 19 (missing menus): integer colour-format rules - the integer clear conversion measured on Apple's Metal, the fallback write mask (host test: test-intfmt.c, test-intclear-semantics.m)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"   // written for one source file: not every part uses every function of it
#include "n48_spvcanon.h"   // The Position canonicaliser (same additions in the same order in every vertex function; host test: lol-test/xl/canon-test.c)
#pragma clang diagnostic pop
#include "n48_pool.h"      // P1 memory pooling decisions (fence-gated deferred frees, 4 MiB slabs, recycle cache; host test: test-pool.c)
#include "n48_fresh.h"     // Which never-written textures start from zeros (host test: test-fresh250.c)
#include "n48_drawcache.h" // P5b per-draw redundancy: descriptor-set signatures, last-pipeline caches, render-pass cache (host test: test-drawcache.c)
#include "n48_limits.h"   // (C4b) the working set and buffer limit an application is told (host test: test-limits.c)
// Metal 51 BEGIN include: pure opt-in policy and counter layout.
#include "n48_m4.h"
#include "n48_m4res.h"
#include "n48_m4addr.h"
#include "n48_m4id.h"
#include "n48_m4table.h"
// ---- defined in Navi48Core.m
N48_SHARED enum n48m4_status n48_m4_status(void);
N48_SHARED uint64_t n48_m4_buffer_address(id resource);
N48_SHARED uint64_t n48_m81_export_address(id resource,uint64_t address);
N48_SHARED id n48_m81_acceleration_descriptor(id input,id device,NSString **reason);
N48_SHARED NSRecursiveLock *n48_m4_pool_lock(id queue);
// Preserve immutable pipeline inputs for exact adapter compatibility checks.
@class N48RenderPipelineState;
// ---- defined in Navi48Core.m
N48_SHARED void n48_m4_note_render_pipeline(N48RenderPipelineState *pipeline, MTLRenderPipelineDescriptor *descriptor);
N48_SHARED extern const char n48amp263_key;
N48_SHARED extern VkBool32 n48amp263_layer;
N48_SHARED BOOL n48amp263_on(void);
// Metal 263 END amp_decl
// Metal 51 END include
#include "n48_dplate.h"    // (C2b) DP frames the kernel skipped (late / recovery) are dropped, not fatal (host test: test-dplate.c)

#ifndef N48_LAZY
#define N48_LAZY 1
#endif
#ifndef N48_9D
#define N48_9D 1
#endif

// Forward declaration, deliberately without ivars.
@interface MTLIOAccelDevice : NSObject
- (instancetype)initWithAcceleratorPort:(uint32_t)port;
- (uint64_t)dedicatedMemorySize;   // The inherited answer (1 GiB for this device), see the override
- (void)lazyInitialize;
- (BOOL)supportsBCTextureCompression;
- (BOOL)isBCTextureCompressionSupported;
- (BOOL)supports3DBCTextures;
@end

// Metal's generic resource base (exported, F8). Declared without ivars for the same reason.
@interface _MTLResource : NSObject
@end

// Metal's generic heap base (exported; Apple-silicon chain AGXG16GFamilyHeap <- IOGPUMetalHeap <- _MTLHeap <- _MTLAllocation <- _MTLObjectWithLabel). No ivars declared.
@interface _MTLHeap : NSObject
@end

// Metal's generic queue / command buffer / encoder / pipeline bases (exported, F8). No ivars declared.
@interface _MTLCommandQueue : NSObject
- (instancetype)initWithDevice:(id)dev descriptor:(id)desc;
- (void)commandBufferDidComplete:(id)cb startTime:(uint64_t)st completionTime:(uint64_t)ct error:(NSError *)err;
@end
@interface _MTLCommandBuffer : NSObject
- (instancetype)initWithQueue:(id)q retainedReferences:(BOOL)r;
- (void)didScheduleWithStartTime:(uint64_t)st endTime:(uint64_t)et error:(NSError *)err;
- (void)setCurrentCommandEncoder:(id)e;
- (void)commit;
- (void)commitAndWaitUntilSubmitted;   // Apple's OpenGL layer flushes with this
- (void)waitUntilScheduled;
- (void)waitUntilCompleted;
- (void)addScheduledHandler:(void (^)(id))h;
- (void)presentDrawable:(id)d;   // The base class presents from a scheduled handler
- (void)presentDrawable:(id)d atTime:(CFTimeInterval)t;
- (void)presentDrawable:(id)d afterMinimumDuration:(CFTimeInterval)t;
@end
@interface _MTLCommandEncoder : NSObject
- (instancetype)initWithCommandBuffer:(id)cb;
- (void)endEncoding;
@end
@interface _MTLRenderPipelineState : NSObject
@end

@interface Navi48Device : MTLIOAccelDevice
@end
// ---- defined in Navi48Core.m
N48_SHARED int n48_stderr_on(void);
N48_SHARED void n48_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define N48LOG(fmt, ...) n48_log(fmt, ##__VA_ARGS__)
// #12 R5: per-command-buffer / per-encoder lines are rate limited per call site: the first 8, then every 1024th (errors and WARN lines stay N48LOG).
// The per-texture / per-buffer / per-sampler creation lines use it too: WindowServer wrote ~1000 such lines a second into the
// unified log (344 733 in six minutes, a 2.6 GB log store on an 88 GB disk); the first 8 of each line and every 1024th remain.
#define N48LOGR(fmt, ...) do { static _Atomic uint64_t n_; uint64_t k_ = atomic_fetch_add(&n_, 1); if (k_ < 8 || (k_ & 1023) == 0) n48_log(fmt, ##__VA_ARGS__); } while (0)

// ---------------------------------------------------------------------------------------------------------------
// Load policy (NATIVE-S4-M11 11b, L1-L3). Every Metal-enumerating process loads this bundle; only WindowServer, a root
// tool that opts in with N48M_ALLOW=1, or (GPU-apps G4, kext 0.0.640) a process the KERNEL admits as an allow-listed application (decided by a
// successful N48N open + QueryInfo, never by name; n48_gate.h) may get a device. All test hooks are honoured only with N48M_ALLOW=1 as root.
// Outside WindowServer the safety gates below FAIL CLOSED (a gate that cannot be read declines): see n48_gate.h.
//   /private/tmp/n48m-off              exists -> decline (L1 kill file); outside WindowServer also when the stat is denied (anything but ENOENT / ENOTDIR)
//   /private/tmp/n48m-starts           one epoch-seconds line per WindowServer init; >= 3 within 300 s -> decline (L2)
//   nub property "Navi48,Ready" = 0    -> decline (L3); WindowServer: absent (old kexts) -> proceed; elsewhere it must be present and 1
//   nub property "Navi48,AutoDisarmed" = 1 -> decline (#12); absent -> ignored (the kext does not publish it today)
//   /private/tmp/n48m-headless-no      exists -> isHeadless NO (default YES); read once per process
//   /private/tmp/n48m-noplanes         exists -> P2: multi-plane IOSurfaces refused as before (default: plane p of a 2/3-plane surface is accepted); read once per process
//   /private/tmp/n48m-noflip           exists -> S5.2a D-copy present OFF for the process (the kernel v1 copy continues); read once per process
//   N48M_TEST_IGNORE_KILL=1            (root + N48M_ALLOW=1, NOT WindowServer) -> n48m-off is IGNORED in that process only (S5.2b test bypass)
//   N48M_TEST_FALLBACK_AS_WS=1         (root + N48M_ALLOW=1) -> a spvcache miss gives a FALLBACK pipeline as in WindowServer (hot-swap oracle: mtlprobe hotswap)
//   N48M_TEST_HIDE_BUNDLE_SPV=1        (root + N48M_ALLOW=1) -> the bundle's Resources/spvcache is NOT consulted (only the side directory)
//   N48M_TEST_SIDE_DIR=<dir>           (root + N48M_ALLOW=1) -> replaces the side spvcache directory /private/var/tmp/n48m-spv
//   N48M_TEST_DISPFLIP=1               (root + N48M_ALLOW=1) -> a surface may be accepted as a display surface without the CoreDisplay backtrace signal (mtlprobe dispflip sets it)
// ---------------------------------------------------------------------------------------------------------------
#define N48_KILL_FILE      "/private/tmp/n48m-off"
#define N48_STARTS_FILE    "/private/tmp/n48m-starts"
#define N48_OK_FILE        "/private/tmp/n48m-ok"
#define N48_HEADLESS_NO    "/private/tmp/n48m-headless-no"
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48_is_ws(void);
#include "n48_m3heap.h" // M58: shared heap policy
// Metal 52 BEGIN gate: Metal 3 groundwork, step A. The latched switch of n48_m3.h; WindowServer is excluded whatever the file says.
#include "n48_m3.h"
#include "n48_m3apps.h"
#include "n48_m4default.h"
#include "n48_m3default.h"   // Metal 3 is the default for applications; the kill file, the off-list and the default-off marker
// ---- defined in Navi48Core.m
N48_SHARED int n48_m3_app_listed_in(const char *path);
N48_SHARED enum n48m3_status n48_m3_status(void);
N48_SHARED extern PFN_vkGetBufferDeviceAddress n48_vkGetBDA;
N48_SHARED extern const VkMemoryAllocateFlagsInfo n48_m3_bda_flags;
N48_SHARED uint64_t n48_m3_buffer_address(id resource);
N48_SHARED BOOL n48_allow(void);
N48_SHARED BOOL n48_force_fallback(void);
N48_SHARED BOOL n48_test_fb_as_ws(void);
N48_SHARED extern _Atomic int n48_app_admitted;
N48_SHARED extern BOOL n48a8k_dev;
N48_SHARED uint64_t n48_max_buffer_len(void);
N48_SHARED extern _Atomic uint64_t n48_budget_cap;
N48_SHARED extern _Atomic uint64_t n48_card_bytes;
N48_SHARED BOOL n48_fallback_ok(void);
N48_SHARED void n48_mark_clean(void);

// The kernel probe (GPU-apps G4): for a process that is neither WindowServer nor an N48M_ALLOW root tool the ONLY way in is the kernel's own decision. Open an N48N connection exactly
// as Mesa's winsys does (IOServiceOpen type 'N48N'), say Hello, read QueryInfo (HUNG), and close it again at once; the real, lazy RADV connection is opened later by the same process.
// G6 (bundle 8): the connection is opened on the ACCELERATOR PORT this bundle holds (the Navi48Accelerator the aux kext published), not on a Navi48Bringup looked up by name: a sandboxed application's profile
// admits user clients only on an IOAccelerator service, and the accelerator's newUserClient hands out the same native client. The port is the caller's (Metal's) object: it is NOT released here.
// A successful open IS the allow-list verdict (uid >= 501, navi48-apps=1, navi48-multisession=1, the process on the kernel's list); any failure - including a sandbox that denies the service
// lookup or the open - declines. Returns NULL = admitted.
// Seconds since this process's executable changed (ctime: a copy, an install or an update sets it; Finder keeps the source's mtime); -1 if unknown.
#define N48_LATE_OFF_FILE "/private/tmp/n48m-nolate"
// ---- defined in Navi48Core.m
N48_SHARED extern _Atomic uint32_t n48_card_gc, n48_name_port;
N48_SHARED const char *n48_admit(uint32_t port);
N48_SHARED BOOL n48_headless(void);

// ---------------------------------------------------------------------------------------------------------------
// Lazy in-process RADV (NATIVE-S4-M10 route a', F5). Opened on the first resource/queue request, NEVER in
// initWithAcceleratorPort: (every Metal-enumerating process loads this bundle). N48N is root-only and exclusive:
// a refusal (non-root, second client) becomes nil + NSError, never an abort.
// ---------------------------------------------------------------------------------------------------------------
#define N48_VK_FUNCS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceFeatures) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkCreateDevice) \
    X(vkGetDeviceQueue) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkBindBufferMemory) X(vkMapMemory) X(vkUnmapMemory) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkFreeCommandBuffers) X(vkResetCommandBuffer) \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkQueueSubmit) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateRenderPass) X(vkDestroyRenderPass) \
    X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
    X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdBindPipeline) X(vkCmdSetViewport) X(vkCmdSetScissor) \
    X(vkCmdDraw) X(vkCmdPipelineBarrier) X(vkCmdCopyImageToBuffer) X(vkCmdCopyBuffer) X(vkCmdFillBuffer) \
    X(vkCreateSampler) X(vkDestroySampler) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) \
    X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) X(vkCmdBindIndexBuffer) X(vkCmdDrawIndexed) X(vkCmdCopyBufferToImage) X(vkCmdPushConstants) \
    X(vkCmdDispatch) X(vkCreateComputePipelines) X(vkCmdSetBlendConstants) X(vkCmdCopyImage) X(vkCmdBlitImage) X(vkResetFences) \
    X(vkEnumerateDeviceExtensionProperties) X(vkGetPhysicalDeviceFeatures2) \
    X(vkGetImageSubresourceLayout) X(vkGetPhysicalDeviceProperties2) X(vkGetDeviceProcAddr) \
    X(vkGetPhysicalDeviceFormatProperties) X(vkGetPhysicalDeviceImageFormatProperties) \
    X(vkCreatePipelineCache) X(vkGetPipelineCacheData) \
    X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdResetQueryPool) X(vkCmdBeginQuery) X(vkCmdEndQuery) X(vkGetQueryPoolResults) X(vkGetFenceStatus) /* build 18 (P2) */ \
    X(vkCmdResolveImage) X(vkCmdSetStencilReference) X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) X(vkCmdSetDepthBias) \
    X(vkCmdClearColorImage) /* Metal 45 */
// ---- defined in Navi48Core.m
#define X(n) N48_SHARED extern PFN_##n n;
N48_VK_FUNCS(X)
#undef X
N48_SHARED extern PFN_vkCmdDrawIndirect n48_DrawIndirect;
N48_SHARED extern PFN_vkCmdDrawIndexedIndirect n48_DrawIndexedIndirect;
N48_SHARED extern PFN_vkCmdDispatchIndirect n48_DispatchIndirect;
N48_SHARED extern BOOL n48_m99_robust_indices;
N48_SHARED extern PFN_vkGetPhysicalDeviceFormatProperties2 n48_m3_format_properties;
N48_SHARED extern PFN_vkGetInstanceProcAddr n48_gipa;
N48_SHARED extern PFN_vkGetMemoryHostPointerPropertiesEXT n48_vkGetMHPP;
struct N48R_s {
    BOOL tried; BOOL ok; NSError *err;
    void *lib; VkInstance inst; VkPhysicalDevice pd; VkDevice dev; VkQueue q; uint32_t qfi;
    VkPhysicalDeviceMemoryProperties mp; pthread_mutex_t qlock; VkPhysicalDeviceLimits lim; VkCommandPool opool; VkPipelineCache pc;   // pc: T2 persisted pipeline cache (VK_NULL_HANDLE = none)
    BOOL bcEnabled, indirectFirstInstance; // M59: requested outside WindowServer only
    BOOL occPrecise, occOK;   // build 18 (P2): occlusionQueryPrecise enabled on the device; every query entry point resolved
    BOOL dbClamp;   // bundle 10: depthBiasClamp enabled on the device (a non-zero clamp in setDepthBias is passed on only then)
    BOOL dualSrc;   // roadmap-4k160 Metal 33: dualSrcBlend enabled on the device (Source1* blend factors map to VK_BLEND_FACTOR_SRC1_*)
    BOOL hostExt; uint64_t hostAlign; uint64_t impTotal;   // 11h.6: external_memory_host enabled, minImportedHostPointerAlignment, bytes currently imported
    // Metal 52 BEGIN device_state: the Vulkan 1.2 features this device was created with for Metal 3 (all zero unless the switch is on)
    struct n48m3_plan m3;
    BOOL m3ReadFormatless, m3WriteFormatless, m3VertexStores, m3FragmentStores;
    BOOL m3FormatFlags2;
    VkPhysicalDeviceDescriptorIndexingProperties m3Limits;
    // Metal 52 END device_state
};
N48_SHARED extern struct N48R_s N48R;
#include "n48_counter_impl.inc" // M77 declarations
#include "n48_m4render103.h"
#include "n48_gl92.h"
#include "n48_gl94.h"
#include "n48_gl107.h"
#include "n48_mac1.h"
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"   // written for one source file: not every part uses every function of it
#include "n48_psodiag.h"   // diagnostic
#pragma clang diagnostic pop
#include "n48_gl108_vk.h"
#include "n48_gl94_spv.h"
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48gl94_bool(id object, NSString *name);
N48_SHARED extern VkPhysicalDeviceFeatures n48gl92_features;
N48_SHARED extern BOOL n48m145_aniso;
N48_SHARED extern BOOL n48gl92_provoking;
N48_SHARED extern BOOL n48gl108_border;
N48_SHARED extern PFN_vkCmdSetLineWidth n48gl92_line;
N48_SHARED NSUInteger n48gl92_uint(id object, NSString *name);
N48_SHARED void n48gl108_descriptor(id d, const char *kind);
N48_SHARED extern BOOL n48ps_dev;
N48_SHARED extern BOOL n48ps_img;
N48_SHARED extern BOOL n48ps_res;
N48_SHARED NSUInteger n48ps_page_bytes(NSInteger p);
N48_SHARED BOOL n48ps_ok(void);
N48_SHARED NSString *n48pst_check(NSUInteger page, unsigned long type, unsigned samples, BOOL isDS, BOOL bc);
N48_SHARED BOOL n48pst_setup(id tex, VkImage img, NSUInteger page, NSUInteger w, NSUInteger h, NSUInteger depth, NSUInteger levels, NSUInteger layers);
N48_SHARED NSUInteger n48pst_first_tail(id tex);
N48_SHARED NSUInteger n48pst_tail_size(id tex);
N48_SHARED BOOL n48pst_is(id tex);
N48_SHARED extern BOOL n48sp_on;
N48_SHARED extern __thread uint64_t n48sp_build;
N48_SHARED extern __thread uint32_t n48sp_buildn;
N48_SHARED extern BOOL n48rog_on;
N48_SHARED extern BOOL n48bary_on;
N48_SHARED extern BOOL n48gl_clipctl;
N48_SHARED extern _Atomic int n48gl_live;
N48_SHARED extern _Atomic unsigned n48gl109_borderQueries, n48gl109_borderCallers;
N48_SHARED void n48gl109_watch(void);
N48_SHARED void n48gl109_legacy_marker(void);
N48_SHARED BOOL n48gl109_caller(void *address);
N48_SHARED void n48gl109_early(void *address);
N48_SHARED extern char n48ios_mutable_key;
N48_SHARED NSError *n48_err(NSInteger code, NSString *msg);
N48_SHARED uint64_t n48_now(void);
N48_SHARED BOOL n48if_on(void);
N48_SHARED BOOL n48_dyncache_on(void);
struct T1_s { n48t_hist spv, shm, gfx, cmp, imp, enc, gpu, wake, qlk, fgap, fgpu; };
N48_SHARED extern struct T1_s T1;
N48_SHARED extern _Atomic uint64_t n48_t1_frames, n48_t1_lastframe, n48_pipes_new;
N48_SHARED void n48_qlock(void);
N48_SHARED BOOL n48_radv_open(NSError **err);
N48_SHARED int n48_find_mem(uint32_t bits, VkMemoryPropertyFlags want);

#include "n48_host_memory.h"
// ---- defined in Navi48Core.m
N48_SHARED VkResult n48_create_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *out);
N48_SHARED VkResult n48_bind_host_buffer(VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize allocation, uint32_t memoryType);

// ---------------------------------------------------------------------------------------------------------------
// P1 "memory pooling" (n48_pool.h decides, this block does the Vulkan calls). ON only when /private/tmp/n48m-pool exists, latched ONCE when the device is
// created; OFF = every call site below runs the code that was there before (the `else` branches are the old lines, unchanged).
//  * N48Buffer / N48Texture memory: <= 256 KiB from 4 MiB slabs (bound at the slab offset; host-visible slabs mapped once), 256 KiB..64 MiB from a recycle
//    cache keyed by (memory type, size), the rest (and anything VkMemoryDedicatedRequirements marks dedicated) on its own allocation as before.
//  * Nothing freed is reused until every command buffer that existed at the free has completed (device-wide fence, see N48CommandBuffer: serial taken at creation
//    in -initWithQueue:, closed in the completion block of -submitCommandBuffers:count: or at dealloc if it was never submitted).
//  * Descriptor pools of a command buffer go to a fence-gated free list (cap 32) instead of being destroyed.
// IOSurface / host-pointer imports, the scanout slots (N48S.mem) and heaps' budgets are untouched.
// ---------------------------------------------------------------------------------------------------------------
#define N48_POOL_FILE "/private/tmp/n48m-pool"
// The per-BO host import limit this bundle asks the kernel for. 64 MiB until Metal 45 (kext <= 0.0.838); kext 0.0.839 accepts 128 MiB,
// which lets the display surfaces of the scaled modes (6016 x 3384 = 81.6 MB, 6720 x 3780 = 101.6 MB) be imported as one shared buffer each.
// An older kext still refuses above 64 MiB: the import then fails and the F1 fallback (GPU-only texture) is taken exactly as before.
// 256 MiB with kext 0.0.985 (2x-scaled half-float app windows: Premiere 6016 x 3082 x 8 = 141.5 MiB). With an older kext the kernel
// refuses above its own limit and the F1 fallback is taken exactly as before.
#define N48_IMPORT_MAX_BO (256ULL << 20)
#define N48_OPT_NOZERO (1ULL << 40)   // internal marker in N48Buffer's options: the contents need not be zeroed (the upload ring)
typedef struct { int kind; VkDeviceMemory mem; uint8_t *map; uint64_t slab, off, size; uint32_t key; } N48Mem;   // kind 0 = own allocation, 1 = slab range, 2 = whole (recycled / recyclable)
// ---- defined in Navi48Core.m
struct N48P_s { BOOL on; pthread_mutex_t mu; n48p_pool p; BOOL reqOK; uint64_t lastTrim, lastSig; unsigned unchanged;
    PFN_vkGetBufferMemoryRequirements2 bmr2; PFN_vkGetImageMemoryRequirements2 imr2; PFN_vkResetDescriptorPool rdp; };
N48_SHARED extern struct N48P_s N48P;
N48_SHARED BOOL n48_adobe_media_app(void);
N48_SHARED VkResult n48_pool_vkalloc(uint32_t mt, uint64_t size, BOOL map, VkDeviceMemory *mem, uint8_t **mp);
N48_SHARED VkResult n48_mem_alloc(uint32_t mt, VkMemoryRequirements mr, BOOL map, BOOL zero, VkBuffer b, VkImage i, N48Mem *m);
N48_SHARED void n48_mem_free(N48Mem *m);
N48_SHARED uint64_t n48_fence_open(void);
N48_SHARED void n48_fence_close(uint64_t s);
N48_SHARED BOOL n48_dp_give(VkDescriptorPool dp);
N48_SHARED void n48_dp_created(void);
N48_SHARED VkDescriptorPool n48_dp_take(void);

// ---------------------------------------------------------------------------------------------------------------
// P5b "per-draw redundancy" (n48_drawcache.h decides, this block holds the latch, the device-wide render-pass cache and the counters). ON only when
// /private/tmp/n48m-drawopt exists, latched ONCE at device creation; OFF = every call site runs the code that was there before.
//  * N48RenderEncoder: re-uses a stage's VkDescriptorSet while the exact slot contents its set layout reads are unchanged; skips vkCmdBindPipeline for the pipeline
//    already bound in the current render pass; remembers the last (topology, cull, front, pso) -> VkPipeline answer.
//  * Render passes are cached device-wide by their attachment descriptions (<= 64, never destroyed while the device lives; beyond the cap created / destroyed as before).
// ---------------------------------------------------------------------------------------------------------------
#define N48_DRAWOPT_FILE "/private/tmp/n48m-drawopt"
// ---- defined in Navi48Core.m
struct N48DO_s { BOOL on; pthread_mutex_t mu; n48dc_rpcache *rp; _Atomic uint64_t draws, setsReused, setsAlloc, pipesSkipped, pipesBound, pcHits, rpHits, rpCreated, rpUncached; uint64_t lastSig; };
N48_SHARED extern struct N48DO_s N48DO;
N48_SHARED extern _Atomic int n48_dw_logged;
#define N48_IMPCACHE_KILL_FILE "/private/tmp/n48m-noimpcache"   // build 16 (F2): the cache is ON by default; this file switches it OFF (latched once per process). The old presence file n48m-impcache is no longer read.
// ---- defined in Navi48Core.m
struct N48IC_s { BOOL on; pthread_mutex_t mu; n48ic_cache c; _Atomic uint64_t baseless; uint64_t lastSig; };
N48_SHARED extern struct N48IC_s N48IC;
// At most N48_IMP_DRAIN_BATCH frees per call, on the caller's thread. History of this function today:
//  * up to Metal 115 it freed EVERYTHING released, in one go: with the larger caches dozens to hundreds of imports expire together and the
//    command-buffer completion queue stood still for 360 - 434 ms (T1 completion_wake): mouse and tab hitches;
//  * Metal 116 moved the frees to a background queue: WindowServer ABORTED four minutes into the next boot (CoreDisplay assert after
//    "vkAllocateCommandBuffers = -2"; the crash report shows the free queue inside acd_bo_free and both completion threads waiting on a
//    mutex in -[N48CommandBuffer dealloc]): frees running back to back beside everything else are not safe here.
//  Now the caller frees a couple and leaves the rest for the next calls (texture creation / dealloc happen hundreds of times a second while
//  anything is on screen, so the list drains quickly); nothing runs on another thread. The refused-import path still frees everything.
#define N48_IMP_DRAIN_BATCH 2u
// ---- defined in Navi48Core.m
N48_SHARED VkResult n48_import_alloc(const VkMemoryAllocateInfo *ma, VkDeviceMemory *out);
N48_SHARED VkResult n48_imp_get(IOSurfaceRef s, void *base, size_t ialloc, const VkMemoryAllocateInfo *ma, VkDeviceMemory *out, BOOL *hit);
N48_SHARED void n48_imp_put(VkDeviceMemory mem);

// ---------------------------------------------------------------------------------------------------------------
// SHARED VRAM SHADOWS of big IOSurfaces (kernel 0.0.963 selectors 48 / 49 through RADV's radv_darwin_n48n_call; design
// outputs/roadmap-4k160/IOSURFACE_VRAM_TASARIM.md). Measured before: one OBS 4K60 display-capture frame = 9.5 ms of GPU time with the 6016x3384 capture
// surface in system memory (WindowServer writes 81 MB over PCIe, OBS reads it back), 1.2 ms with the same passes in VRAM.
//  * A path (a) texture of an ELIGIBLE surface (one plane, 4 bytes per pixel, whole-surface descriptor, >= 16 MiB, not a display surface) binds its LINEAR image to a
//    per-process VkDeviceMemory in VRAM whose kernel BO is bound to the surface's shared shadow (every process maps the same VRAM range).
//  * Coherence with the surface's pages (the CPU's and every other user's truth): the end of every command buffer that wrote the shadow copies it back to the pages
//    (as path (b) does), and the shadow is refreshed from the pages before a read whenever the kernel record's seed is not the surface's IOSurfaceGetSeed (a CPU write
//    under IOSurfaceLock bumps it). A GPU write to an eligible surface that does NOT go through a shadow bumps the seed after it completed (lock / unlock read-write).
//  * Applications create shadows only after WindowServer announced (it runs Metal >= 132 = after a restart); N48M_SHADOW_TEST=1 in a test tool named "mtl" may create
//    without it (kernel flag 2). Kill file /private/var/tmp/n48m-noshadow (looked at every second): no NEW shadow textures; textures already bound keep working.
// ---------------------------------------------------------------------------------------------------------------
#define N48_SHADOW_KILL "/private/var/tmp/n48m-noshadow"
#define N48SH_MIN_BYTES (16ull << 20)
// (Photoshop lag on the 4K) in WindowServer (1) a surface is opted out only when its pages changed on MOST of its touches (>= 3 uploads
// and uploads * 2 > touches in the 10 s window), for 30 s at most: Photoshop's maximized window (6016x3210, 77 MB) changed 3 times at start-up, was opted out
// for 10 min, and every composite (about 110 a second, macOS 26 redraws the whole window for its glass rim) read 77 MB over PCIe (2 ms a pass); its seed was
// equal on almost every touch. (2) The shadow starts at 4 MiB (kernel 0.1.131 accepts it): a 1080p window (8 MB) is drawn from VRAM too.
// Off: /private/tmp/n48m-nows273 (looked at once a second; the rules of Metal 272 come back for new textures).
#define N48W273_MIN_BYTES (4ull << 20)
// ---- defined in Navi48Core.m
N48_SHARED void n48p274_pace(int inst);
N48_SHARED uint64_t n48sh_minb(void);
#define N48SH_IDLE_NS   2000000000ull
typedef int (*n48sh_call_t)(VkDevice, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
typedef int (*n48sh_boh_t)(VkDevice, VkDeviceMemory, uint32_t *);
typedef struct n48sh_e { struct n48sh_e *next; uint32_t sid, w, h, bpr, pf, bo, rid, knownSeed, ups; int knownValid, refs, created; uint64_t alloc, relNs, relStamp; VkDeviceMemory mem; VkBuffer buf; IOSurfaceRef owner; int disp, dirty; uint64_t wbNs; } n48sh_e;   // Disp / dirty / wbNs
// ---- defined in Navi48Core.m
struct N48SH_s { int latched, on, test, ws, memType; n48sh_call_t call; n48sh_boh_t boh; pthread_mutex_t mu; n48sh_e *list; uint64_t killAt; int killed;
    _Atomic uint64_t early, created, attached, none, refused, failed, uploads, skips, reuploads, writebacks, partwb, bumps, invalid, live, wbUntracked, wbClear, wbNoEntry, wbDrawFull; };
N48_SHARED extern struct N48SH_s N48SH;
N48_SHARED void n48sh_latch(void);
// Per-surface usefulness (this process): a shadow only pays when the surface is written whole by the GPU and read by the GPU. A surface whose touches keep finding
// the pages changed (CPU-written: every change = a full upload) or whose GPU writes keep loading the old contents (small damaged updates: every buffer = a full
// write-back) is OPTED OUT for 30 s: new textures of it use the pages as before (textures already bound keep their shadow until they die).
// Rule (n48sh_note, per 10 s window): Metal 136: >= 3 uploads from changed pages (any touch count); the load+write rule is unused (partial = 0).
typedef struct { uint32_t sid, touches, uploads, partials, outs; uint64_t alloc, winNs, outUntil; } n48shs_t;
// ---- defined in Navi48Core.m
N48_SHARED void n48sh_note(uint32_t sid, uint64_t alloc, int upload, int partial);
// The entry for this surface (refs + 1), or NULL = use the surface's pages as before. `imgBits` = the linear image's memoryTypeBits, `imgSize` its size.
// ---------------------------------------------------------------------------------------------------------------
// DISPLAY SURFACES IN VRAM (WindowServer). Measured with Photoshop on the 4K main display (HiDPI, 6016x3384 = 81 MB display
// surfaces): every frame was composited into the surface's system-memory pages over PCIe and then copied from those pages into the scanout slot (81 MB over
// PCIe again, ~5-6 ms of the one graphics queue): WindowServer's command buffers waited 7-16 ms (0.2 ms with Photoshop hidden), on the 1080p display 2-3 ms.
// Now a display surface gets a VRAM shadow like any big surface, is never opted out, and its write-back to the pages (which nobody reads in the
// frame path) runs at most once every N48D272_WB_NS instead of after every frame; the slot copy reads the shadow (VRAM -> VRAM). Display surfaces down to
// 4 MiB qualify (the 1080p ones; the kernel's minimum for them is 4 MiB from 0.1.131, an older kernel refuses them and they stay on their pages).
// Off: /private/tmp/n48m-nodisp272 (looked at once a second; textures made before keep their shadow).
// ---------------------------------------------------------------------------------------------------------------
#define N48D272_MIN_BYTES (4ull << 20)
#define N48D272_WB_NS 500000000ull
// ---- defined in Navi48Core.m
N48_SHARED extern _Atomic uint64_t n48d272_wbSkips, n48d272_wbDone, n48d272_made;
N48_SHARED int n48d272_on(void);
N48_SHARED n48sh_e *n48sh_get(IOSurfaceRef s, uint32_t w, uint32_t h, uint32_t bpr, uint32_t pf, uint64_t alloc, uint32_t imgBits, uint64_t imgSize, int disp);
N48_SHARED void n48sh_put(n48sh_e *e);
N48_SHARED BOOL n48sh_current(n48sh_e *e, uint32_t *seedOut);
N48_SHARED void n48sh_set_seed(n48sh_e *e, uint32_t seed);
N48_SHARED void n48sh_invalidate(n48sh_e *e);
N48_SHARED BOOL n48sh_bpp_ok(size_t bpp);
N48_SHARED BOOL n48b199_prefer_b(NSUInteger usage, uint64_t alloc);
N48_SHARED BOOL n48b275_on(void);
N48_SHARED BOOL n48sh_bump_size(IOSurfaceRef s);
N48_SHARED void n48sh_bump(IOSurfaceRef s);
N48_SHARED void n48_baseless_note(uint32_t id);

// ---------------------------------------------------------------------------------------------------------------
// Build 16 (app-fix round 1). n48_ledger.h / n48_ioalias.h decide, this block holds the process-wide state and the IOSurface calls.
//  * Step 0, the LIVE-IMPORT LEDGER: every IOSurface texture is entered when it comes alive and removed in -dealloc; the T1 tick logs "T1 ledger: ..." (live textures, distinct surface ids, bytes, textures with no
//    command buffer in flight, the top 5 by size / format / planes with the age of the oldest). Logging only.
//  * F3, the USE-COUNT POLICY: a texture NO LONGER holds IOSurfaceIncrementUseCount for its life (Apple's Metal does not: measured on the host Mac). A command buffer use-counts a surface from the first touch of a texture of it
//    until the command buffer is finished with the GPU (n48PoolDone / dealloc). Kill file /private/tmp/n48m-nousecount = never (Apple-identical), latched once per process.
//  * P1, the ALIAS GATE: applications act on the per-command-buffer aliasing decisions; WindowServer only counts them (it keeps build 14's behaviour exactly). Kill file /private/tmp/n48m-noioalias.
// ---------------------------------------------------------------------------------------------------------------
#define N48_NOUSECOUNT_FILE "/private/tmp/n48m-nousecount"
#define N48_USECOUNT_FILE   "/private/tmp/n48m-usecount"   // Applications use the in-flight rule again (diagnosis); see n48uc_mode2
#define N48_NOIOALIAS_FILE  "/private/tmp/n48m-noioalias"
// ---- defined in Navi48Core.m
struct N48LED_s { pthread_mutex_t mu; n48l L; int ucMode, iaActs; _Atomic uint64_t iaFlush, iaReup, iaWsFlush, iaWsReup, f1Fallbacks, ucTake, ucRelease; uint64_t lastSig; };
N48_SHARED extern struct N48LED_s N48LED;
N48_SHARED void n48_led_latch(void);
N48_SHARED void n48_led_add(id t, IOSurfaceRef s, uint64_t bytes, uint32_t pf, uint32_t planes, BOOL nobase);
N48_SHARED void n48_led_del(id t);
N48_SHARED void n48_led_touch(id t, int delta);
N48_SHARED void n48_uc_inc(void *s, void *c);
N48_SHARED void n48_uc_dec(void *s, void *c);
// An application does not start WRITING a surface while another process still has GPU work in flight that uses it.
// A big window surface is ONE piece of VRAM shared by the application and WindowServer. CoreAnimation gives a drawable back to the
// application as soon as WindowServer has committed a newer one, but the composite that samples the old one may still be waiting on the GPU:
// with the GPU saturated by a game WindowServer's frame takes up to 35 - 39 ms from submit to done (T1 frame_gpu during Rise of the Tomb
// Raider's benchmark, 9 % of its frames above 25 ms), the game's next frame is written into that surface meanwhile, and the composite shows
// part of the old frame and part of the new one: tearing. On Apple's drivers the kernel orders the two; here every command buffer use-counts
// the surfaces it touches until its fence (rule F3), so "someone else's work is in flight" is IOSurfaceGetUseCount minus this process's own
// counts. The writer waits for that to reach zero, at most 40 ms, polling every 0.2 ms; after 12 waits that all ran out the wait is switched
// off for the process (something holds the surface for good: waiting cannot help). Applications only; off: /private/tmp/n48m-nowritewait.
// "a GPU write to this surface is pending", visible to every process, and WindowServer waits for it.
// An application that hands a surface to WindowServer right after -commit (Apple's OpenGL layer swapping its window surface; nothing in it
// waits for the GPU, on Apple's drivers the kernel orders the reader behind the writer) was composited BEFORE the frame had been drawn into
// it whenever the GPU was busy, and the picture jumped back to what that surface held some frames ago (Unigine Heaven; waiting inside the
// application proved it, Metal 156, but cannot be done without stalling the OpenGL layer).
//  * Writer (applications): -commit of a command buffer that wrote IOSurfaces sets the surface value N48PendingWrite = now (ns, uptime) and
//    the end of the command buffer (completed, failed, dropped) removes it when no other buffer of the process still writes that surface.
//  * Reader (WindowServer): before the first use of a surface's contents in a command buffer it reads that value (0.4 us across processes)
//    and, while it is there and younger than 100 ms (an older one belongs to a writer that died), waits in 0.2 ms steps, at most 10 ms for
//    the whole command buffer. Off: /private/tmp/n48m-noreadwait (looked at once a second in WindowServer, once per process in a writer).
#define N48PW_KEY CFSTR("N48PendingWrite")
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48pw_writer_on(void);
N48_SHARED void n48pw_add(IOSurfaceRef s, int d);
N48_SHARED uint32_t n48rw_wait(IOSurfaceRef s, uint32_t leftUs);
// An application keeps at most N48BK_CAP_NS of its own work waiting on the GPU.
// The GPU runs every process's submissions in turn, without a priority for WindowServer. A game that renders ahead (Rise of the Tomb Raider
// at 3840x2160: 12 command buffers a frame, several frames queued) left WindowServer's composite waiting 25 - 88 ms behind it (T1 frame_gpu
// of WindowServer during the benchmark, a third of its frames above 25 ms): the game rendered 54 frames a second and the display showed a
// new picture 15 - 20 times a second (a 30 fps recording of the screen: every second frame a repeat). Rule: before -commit returns to the
// application, the oldest command buffer of this process still on the GPU must have been submitted less than 8 ms ago; otherwise the
// committing thread waits for completions (at most 50 ms in all). The GPU stays busy (the queue is never empty while the application is
// ahead), so a GPU-bound application loses nothing, and WindowServer's work is at most that far behind. Off: /private/tmp/n48m-nobacklogcap.
#define N48BK_CAP_NS 8000000ull
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48bk_on(void);
N48_SHARED void n48bk_push(void);
N48_SHARED void n48bk_pop(void);
N48_SHARED extern __thread int n48bk_tl_completion;
N48_SHARED void n48bk_tl_clear(int *x);
N48_SHARED void n48bk_wait(void);
struct N48WW_s { _Atomic int state; _Atomic uint64_t waits, timeouts, waitedUs, clean; _Atomic int streak; };
N48_SHARED extern struct N48WW_s N48WW;
N48_SHARED void n48ww_wait(IOSurfaceRef s);
N48_SHARED BOOL n48_ioalias_acts(void);
N48_SHARED BOOL n48os_async(void);
N48_SHARED BOOL n48_oneshot_x(NSError **err, id keep, BOOL async, void (^rec)(VkCommandBuffer cmd));
N48_SHARED BOOL n48_oneshot(NSError **err, void (^rec)(VkCommandBuffer cmd));

// ---------------------------------------------------------------------------------------------------------------
// S5.2a D-copy present. CoreDisplay's GPUPass renders into 3 IOSurfaces; at the end of each command buffer
// that wrote one, n48Finish appends a GPU copy (import -> a visible-VRAM scanout slot) and the completion block presents that slot (VUPDATE-latched flip) through
// the six radv_darwin_scanout_* exports of the loaded RADV (same per-process N48N connection). The state machine is the pure n48_dispflip.h (host test:
// test-dispflip.c). Default OFF where anything is missing; kill switch /private/tmp/n48m-noflip (read once per process); one mutex around every scanout call.
// ---------------------------------------------------------------------------------------------------------------
#define N48_NOFLIP_FILE "/private/tmp/n48m-noflip"
#define N48_NOPLANES_FILE "/private/tmp/n48m-noplanes"
#define N48_PRESENTALL_FILE "/private/tmp/n48m-presentall"   // native #12 P2 kill switch: present EVERY display write (the pre-final-pass-rule behaviour); polled every 1 s
#define N48_DAMAGE_FILE "/private/tmp/n48m-damage"   // native #12 D2: partial-update emulation + SkyLight composite passes count as frames; DEFAULT OFF; polled every 1 s
#define N48_HOLD_FILE "/private/tmp/n48m-hold"   // native #12 P3 present hold: absent = OFF (today's behaviour); present = ON, content "1".."8" = H in ms, else 3; polled every 1 s
#define N48S_FOURCC_BGRA 0x42475241u   // 'BGRA'
#define N48S_FOURCC_L10R 0x6c313072u   // (HDR stage 3) 'l10r' = ARGB2101010 little-endian, CoreDisplay's 10-bit display surface
// ---- defined in Navi48Core.m
N48_SHARED extern _Atomic uint8_t n48s_slotfmt[N48N_SCAN_MAX_SLOTS];
N48_SHARED int n48uc245_off(void);
N48_SHARED int n48s_dropsup238(void);
N48_SHARED extern _Atomic uint64_t n48s_dropsup_n, n48s_dropsup_frames, n48s_hold238_n, n48s_hold238_sup;
N48_SHARED int n48s_head239(void);
N48_SHARED extern _Atomic uint64_t n48s_head239_n;
N48_SHARED int n48s_hdr_wanted(void);

typedef int (*n48s_query_t)(VkDevice, struct n48n_scan_query *);
typedef int (*n48s_acquire_t)(VkDevice, uint64_t *, uint64_t *);
typedef int (*n48s_register_t)(VkDevice, VkDeviceMemory, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t *, uint64_t *);
typedef int (*n48s_present_t)(VkDevice, uint32_t, uint64_t[3]);
typedef int (*n48s_status_t)(VkDevice, struct n48n_scan_status *);
typedef int (*n48s_release_t)(VkDevice, uint64_t[2]);
#include "n48_mode_busy.h"
#include "n48_busy_trace.h"
// ---- defined in Navi48Core.m
struct N48S_s {
    pthread_mutex_t mu; n48df_t sm; int bound;
    n48mb_t mode_busy; // ordinary DP STATUS/PRESENT share one bounded lease wait, under mu
    n48bt_t busy_trace; // CPU-only observation of ordinary DP replies, under the same mu
    n48dp_producer dpPause; int dpFaultSent; int dpFrameCap,dpFrameActive; // negotiated only before the first copy plan
    int dpReturnWait; // The kernel paused the private frames (160 -> 60 return, or one refused present); see n48s_dp_return_wait_locked
    n48s_query_t fq; n48s_acquire_t fa; n48s_register_t fg; n48s_present_t fp; n48s_status_t fs; n48s_release_t fr;
    uint32_t pw, ph, pitch; uint64_t slotBytes; int vtype;
    VkDeviceMemory mem[N48DF_MAX_SLOTS]; VkBuffer buf[N48DF_MAX_SLOTS]; uint32_t sid[N48DF_MAX_SLOTS];
    n48cc cc; int ndisp, ncand; dispatch_source_t timer,dpControlTimer; uint64_t tStart, tLog; int exitSet;
    struct n48n_scan_status st;
    void *map[N48DF_MAX_SLOTS];   // CRC diagnostic: persistent CPU mapping of each (host-visible) slot, made on first use
    dispatch_queue_t pq,dpq; _Atomic uint64_t seq, multi, cbno;   // ONE serial present queue; the frame sequence counter (taken under the submit lock)
    n48m6_t m6;   // bundle 11 (M6 Stage 1a): the kernel latch and its IOSurface ID -> display table; written under mu
    struct { uint32_t sid, w, h, bpr; } sg[64]; unsigned sgi;   // bundle 15: the geometry of every classified display surface (written by the classifier, read by the size gate); under mu
    // (B2 HiDPI, route G) a DP display surface LARGER than the plane is downsized into the slot (n48_m6x.h n48x_dp_scaled_ok). scaleOn: decided once at bind (kill file absent); read without the lock afterwards.
    // simg[]: the plane-size intermediate images (one per source VkFormat, at most 2: UNORM and sRGB), created on first use under smu and never destroyed (a recorded command buffer may still name one).
    int hdrWas;   // HDR mode was on at the last display write of the main monitor (N48S.mu)
    int scaleOn; pthread_mutex_t smu; struct { VkFormat fmt; VkImage img; VkDeviceMemory mem; uint32_t w, h; } simg[6]; int sbad;   // One per (format, plane size): the DP's and the HDMI-class instances'
};
N48_SHARED extern struct N48S_s N48S;
// ---- bundle 13 (M6 Stage 1b) + bundle 15 (M6 Stage 2): the HDMI instances (1 = the monitor A, 2 = the monitor B) beside the DP's N48S, as an ARRAY indexed by the kernel instance number ([0] is never used: the DP is N48S). Same locking (N48S.mu protects everything
// below), same state machine type (n48_dispflip.h, a FULL-COPY machine: damage mode is the DP's alone), each with its own 3 slots in visible VRAM, registered and presented through Mesa's radv_darwin_n48n_call (selectors 22..26). The decisions
// are n48_m6x.h (host-tested). An instance is enabled only when n48x_enabled(); acquired lazily; ANY failure leaves THAT instance OFF with the DP (and the other display) untouched. Slot size, copy rectangle and geometry come from the
// instance's DESCRIPTOR (n48x_desc), never from the DP's plane.
typedef int (*n48x_call_t)(VkDevice, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
typedef int (*n48x_bohandle_t)(VkDevice, VkDeviceMemory, uint32_t *);
typedef struct {
    n48df_t sm;
    int enabled;                                     // decided at bind (n48x_enabled)
    VkDeviceMemory mem[N48DF_MAX_SLOTS]; VkBuffer buf[N48DF_MAX_SLOTS]; uint32_t sid[N48DF_MAX_SLOTS];   // sid = the TAGGED kernel slot id (tag | k)
    struct n48n_scan_status st; uint32_t gen; int gen_known;      // the last Status and its table generation
    n48x_stats_t xs;
    uint64_t plan_count, presents_seen;
    n48mb_t mode_busy;
    // (resolution change, kext 0.0.919) the kernel took this instance back because its plane changes size. revoke_pending: nothing is planned for it
    // (state OFF without a release) until no slot copy is in flight; then the slots are freed, the machine is UNBOUND again and acquires on the new geometry.
    // retry_ns: no acquire before this time (the kernel answers busy while the plane is changing).
    int revoke_pending; uint64_t retry_ns, revokes, revoke_busy;
} n48xi_t;
// ---- defined in Navi48Core.m
struct N48X_s { n48x_call_t call; n48x_bohandle_t bohandle; n48xi_t i[3]; };
N48_SHARED extern struct N48X_s N48X;
#define N48XI(inst) (N48X.i[(inst)])
#ifndef N48N_SCANST_REVOKED
#define N48N_SCANST_REVOKED (1u << 3)   /* Metal 104 / kext 0.0.919 (Navi48NativeABI.h): the kernel released the instance because its plane changes size */
#endif
// ---- defined in Navi48Core.m
N48_SHARED extern uint32_t n48_acc_port;
N48_SHARED int n48s_sdr10_277(void);
N48_SHARED int n48s_k10ok_277(void);
N48_SHARED void n48s_vivid278(void);
N48_SHARED extern uint32_t n48_acc_port;
N48_SHARED void n48s_dp_fault_locked(uint32_t why);
N48_SHARED extern _Atomic uint64_t n48_dispvram_n;
N48_SHARED BOOL n48_dispvram_on(void);

// Caller backtrace test (once per texture creation): any frame resolving (dladdr) to a symbol with both "DisplaySurface" and "GetMTLTexture" (CoreDisplay's
// DisplaySurface::GetMTLTexture). The first few candidates log their frames so a miss can be diagnosed.
// The verdict of each RETURN ADDRESS ("is this frame inside CoreDisplay's DisplaySurface::GetMTLTexture?") is remembered, so dladdr
// (a symbol search through the whole image: ~15 % of a WindowServer thread while Photoshop 2027 opened its windows, 30 Nov) runs once per
// address instead of once per frame of every new display-sized texture. Callers hold N48S.mu, which also guards this table. Open addressing,
// 1024 slots; when it is full the frame is resolved again (old behaviour). Kill file /private/tmp/n48m-nobtcache236 = no cache (checked per call).
#define N48BT_SLOTS 1024u
// Metal 251 (5 Dec 2026, a tester's RX 9060 XT, HDMI second display: after a resolution change the display showed the console buffer - backlight, no desktop - until the next change).
// The kernel takes an HDMI-class instance back at the START of a size change; the bundle learnt it only from its next present or from the 1 s keep-alive. WindowServer makes the
// surfaces of the new size right after the change: when their textures were made BEFORE that tick, the instance was still "acquired" here with the OLD geometry (the row of an
// acquired instance may not move), the surfaces were judged "no display" and stayed ordinary surfaces for good (log of 5 Dec, 07:38:50: the miss 0.5 s before "TAKEN BACK").
// So a surface of no known display size asks the kernel at once: one Status per ACQUIRED HDMI-class instance, N48X_MISS_ASK_NS apart at most. A revoke is noticed there (the slots
// are freed, the table is read again: n48x_revoke_finish_locked) and the caller judges the surface once more. Returns the mask of instances found taken back. N48S.mu held.
#define N48X_MISS_ASK_NS 20000000ull
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48s_classify(size_t w, size_t h, uint32_t spf, NSUInteger usage, size_t bpr, size_t alloc, unsigned sid, const void *base);
N48_SHARED extern _Atomic uint64_t n48s_imgcopies;
N48_SHARED BOOL n48s_crc_on(void);
N48_SHARED BOOL n48s_disp_account(uint32_t mask, uint32_t sid, const char *fns, uint64_t cbno, const n48df_wr_t *wr, int *pinst, int *ptent, uint32_t *pgen);
// Lazy acquire of an HDMI instance at the first frame the table maps to it: n48x_acquire_run (n48_m6x.h, host-tested with failure injection at every step) over the real operations below: SCANX_ACQUIRE (+ the geometry cross-check),
// the pool budget (the kernel's FREE visible-VRAM figure), 3 slots of THE INSTANCE'S slot size in visible VRAM, SCANX_REGISTER each. Mutex held. Instance 0 must be ACTIVE (the kernel requires the session to hold it). ANY failure leaves
// THAT instance OFF and releases what it took; NO operation here touches the DP (instance 0 is only ever ACQUIRED first, through its own n48s_acquire_locked) or the other display. The slots are freed only while nothing was submitted.
typedef struct { int inst; uint64_t ao[5]; uint32_t nout; char why[160]; int rc; } n48x_acq_t;
// ---- defined in Navi48Core.m
N48_SHARED int n48s_damage_on(void);
// Metal 125 BEGIN early_state
#include "n48_early.h"      // pure rules; host test: tests/test-m125-early.c
// ---- defined in Navi48Core.m
N48_SHARED extern __thread uint64_t n48pe_tl_waited;
N48_SHARED int n48s_plan(const n48df_wr_t *wr, int inst, int tent, int forcefull, uint32_t ggen, n48df_plan_t *pl, uint64_t *ticket);
N48_SHARED void n48s_record_copy(VkCommandBuffer cmd, VkBuffer src, const n48df_plan_t *pl);
// ---- opt-in per-frame CRC diagnostic (NATIVE-S5-FLIP.md "Tearing diagnostic (CRC)"). Off unless /private/tmp/n48m-crc exists (polled every 2 s, WindowServer only; the
// file may hold a row step (default 64) and the word "noslot" = skip the slot read, which is the expensive part: the slot is write-combined BAR memory). Per frame that carries a copy: A1 = sampled CRC of the display surface's import memory after the fence, B = the same rows of the
// slot, A2 = the surface again after B, C = the surface again just before scanout_present. Reads only; nothing here changes what is copied or presented.
#define N48_CRC_FILE "/private/tmp/n48m-crc"
typedef struct { IOSurfaceRef ios; const uint8_t *base; size_t pitch, rowbytes; uint32_t h, step, sid; int slot, unst; uint64_t seq; n48crc_samp_t a1; } n48crc_rec_t;
// ---- defined in Navi48Core.m
struct N48C_s { pthread_mutex_t mu; n48crc_stats_t st; _Atomic int on; _Atomic uint32_t step; _Atomic uint64_t next; _Atomic uint64_t logged_p; _Atomic int noslot; int warmed, mapfail; struct { uint32_t sid; uint64_t seq; } surf[8]; };
N48_SHARED extern struct N48C_s N48C;
N48_SHARED void n48s_crc_note(uint32_t sid, uint64_t seq);


// The command buffer that carried the copy into `slot` ended (fence result r) or never ran: present on VK_SUCCESS only. `rec` (nil unless the CRC diagnostic runs) is consumed.

// ---------------------------------------------------------------------------------------------------------------
// native #12 Stage 0b: per-process command-buffer / present log and the cross-queue RAW-inversion counter.
// OFF unless /private/tmp/n48m-cblog exists (polled every 1 s by its own timer; removed -> the file is closed). Output goes to
// /private/var/tmp/n48m-cblog.<pid>.txt (a plain file, written with write(2) line by line: no os_log, so nothing is lost to log throttling), capped at 50 MB.
// Observation only: nothing it logs changes what is submitted or presented. All times are CLOCK_UPTIME_RAW ns (n48_now); "K" lines pair it with CLOCK_REALTIME every second.
// IOSurface ids are IOSurfaceGetID, the same ids the DTrace transaction log (tools/pc/txnlog.d) prints. Line types (key=value, one per line):
//   H header (pid, up, wall)     K clock pair + 10 s counters       C commit      S submit      F fence done      P present      X present skipped
//   I inversion case (first 20 per enable)       E end
// ---------------------------------------------------------------------------------------------------------------
#define N48_CBLOG_FLAG "/private/tmp/n48m-cblog"
#define N48_CBLOG_CAP (50ull << 20)
#define N48_CBLOG_INV_LOGGED 20
// ---- defined in Navi48Core.m
struct N48CB_s { _Atomic int on; int fd; uint64_t bytes; int capped; uint64_t inv_logged; unsigned tick; pthread_mutex_t mu; n48cb_t trk; };
N48_SHARED extern struct N48CB_s N48CB;
N48_SHARED extern _Atomic uint64_t n48cb_ids;
N48_SHARED void n48cbl_line_locked(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
N48_SHARED void n48cbl_sids(char *o, size_t cap, const uint32_t *a, uint32_t k);
N48_SHARED void n48cbl_start(void);
N48_SHARED int n48cbl_on(void);
N48_SHARED void n48lum_record(VkCommandBuffer cmd, int sl);
N48_SHARED void n48cbl_wait(uint64_t cb, uint64_t ns, int slot);
typedef struct { uint64_t slept; } n48h_ctx;
// ---- defined in Navi48Core.m
N48_SHARED void n48s_complete(int inst, int slot, VkResult r, uint64_t seq, uint32_t sid, n48crc_rec_t *rec, int cls, uint64_t tcommit, uint64_t ticket, unsigned proof);
N48_SHARED NSDictionary *n48s_stats(void);
N48_SHARED NSDictionary *n48s_release_request(void);
N48_SHARED NSString *n48_sha256hex(NSData *d);
N48_SHARED extern __thread uint32_t n48_tl_rsc;
typedef struct { uint32_t prev; } n48_rsc_scope;
// ---- defined in Navi48Core.m
N48_SHARED void n48_rsc_scope_end(n48_rsc_scope *sc);
#define N48_RSC_SCOPE(n) n48_rsc_scope rsc_ __attribute__((cleanup(n48_rsc_scope_end))) = { n48_tl_rsc }; n48_tl_rsc = (n)
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48_needs_rsc(NSData *bc);
N48_SHARED NSString *n48_rsc_key(NSString *sha, NSData *bc);

// N48_ONCE: one log line per call site per process (no-op stubs are called thousands of times a second by the compositor; moved up in build 6 for the dump helpers)
#define N48_ONCE(fmt, ...) do { static _Atomic int once_; if (!atomic_exchange(&once_, 1)) N48LOG(fmt, ##__VA_ARGS__); } while (0)
// ---- defined in Navi48Core.m
N48_SHARED void n48_dump_function(id fn, const char *role, NSMutableArray *paths, NSMutableArray *notes);
N48_SHARED NSError *n48_dump_pipeline(MTLRenderPipelineDescriptor *d);
N48_SHARED extern _Atomic uint64_t n48_uid_ctr;
N48_SHARED extern _Atomic uint64_t n48_alloc_total;
// Heap membership (m11 H1): a resource made by -[N48Heap newBuffer.../newTexture...] is a normal VkBuffer/VkImage that carries its heap, the offset the heap
// assigned, the bytes it was charged and the block id; the budget goes back to the heap at -makeAliasable or at dealloc, whichever is first.
@interface N48Heap : _MTLHeap
- (void)n48Free:(uint64_t)bid;
@end
#include "n48_heap_memory.inc" // M65 declarations
#define N48_RES_IVARS uint64_t _busySer230; NSUInteger _prot; int _respPid; BOOL _respSet; uint64_t _uid; N48Heap *_hpHeap; NSUInteger _hpOff, _hpSize; uint64_t _hpId; BOOL _hpAl;
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48_is_gl_client(void);
N48_SHARED void n48b_flush(int why);
N48_SHARED BOOL n48res230_on(void);
N48_SHARED BOOL n48res230_done(uint64_t s);
N48_SHARED void n48res230_wait(uint64_t s);
#define N48_HEAP_DEALLOC if (_hpHeap && !_hpAl) { _hpAl = YES; [_hpHeap n48Free:_hpId]; }
#define N48_RESOURCE_SPI \
    - (id)heap { return _hpHeap; } \
    - (NSUInteger)heapOffset { return [_hpHeap isKindOfClass:[N48MemoryHeap class]] && [(id<MTLHeap>)_hpHeap type] == MTLHeapTypePlacement ? _hpOff : 0; } /* Apple-silicon: 0 for every resource of an automatic heap, although gpuAddress differs by the real offsets (measured) */ \
    - (BOOL)isAliasable { return _hpAl; } \
    - (void)makeAliasable { if (_hpHeap && !_hpAl) { n48_heap_alias(self, _hpHeap); _hpAl = YES; [_hpHeap n48Free:_hpId]; } } \
    - (NSUInteger)setPurgeableState:(NSUInteger)st { (void)st; return 2; } \
    - (BOOL)isPurgeable { return NO; } \
    - (int)setOwnerWithIdentity:(uint32_t)o { (void)o; return (int)0xE00002C2; } \
    - (BOOL)doesAliasResource:(id)o { (void)o; return NO; } \
    - (BOOL)doesAliasAnyResources:(const id __unsafe_unretained *)o count:(NSUInteger)n { (void)o; (void)n; return NO; } \
    - (BOOL)doesAliasAllResources:(const id __unsafe_unretained *)o count:(NSUInteger)n { (void)o; (void)n; return NO; } \
    - (BOOL)isComplete { return n48res230_done(__atomic_load_n(&_busySer230, __ATOMIC_ACQUIRE)); } \
    - (BOOL)isWriteComplete { return n48res230_done(__atomic_load_n(&_busySer230, __ATOMIC_ACQUIRE)); } \
    - (void)waitUntilComplete { n48res230_wait(__atomic_load_n(&_busySer230, __ATOMIC_ACQUIRE)); } \
    - (void)n48MarkBusy230:(uint64_t)s_ { uint64_t o_ = __atomic_load_n(&_busySer230, __ATOMIC_RELAXED); \
        while (s_ > o_ && !__atomic_compare_exchange_n(&_busySer230, &o_, s_, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {} } \
    - (NSUInteger)protectionOptions { return _prot; } \
    - (int)responsibleProcess { return _respSet ? _respPid : (int)getpid(); } \
    - (void)setResponsibleProcess:(int)p { _respPid = p; _respSet = YES; } \
    - (NSUInteger)unfilteredResourceOptions { return [self resourceOptions]; } \
    - (uint64_t)uniqueIdentifier { if (!_uid) _uid = atomic_fetch_add(&n48_uid_ctr, 1) + 1; return _uid; } \
    - (uint64_t)gpuAddress { /* Metal 52: the Vulkan device address when this buffer was created for one (0 = fall through). */ { uint64_t a52_ = n48_m3_buffer_address(self); if (a52_) return n48_m4_status() == N48M4_ENABLED ? n48_m81_export_address(self,a52_) : a52_; } /* Metal 51: opt-in API argument addresses, with the exact old disabled fallback. */ if (n48_m4_status() == N48M4_ENABLED) return n48_m4_buffer_address(self); N48_ONCE("gpuAddress requested: no GPU virtual address is exported (argument buffers / pointers are not implemented); returning 0"); return 0; }

// ---------------------------------------------------------------------------------------------------------------
// N48Buffer: minimal MTLBuffer (10a: Shared only) = VkBuffer + host-visible coherent VkDeviceMemory, mapped once.
// ---------------------------------------------------------------------------------------------------------------
// MANAGED BUFFERS WITH A COPY IN VIDEO MEMORY ("twin"), for Adobe video / image applications.
// Until now a Managed buffer was ONE host-visible allocation in system memory (the same as Shared). Premiere Pro keeps every video frame in
// a Managed buffer (3840x2160 RGBA32Float = 132.7 MB) with a linear texture over it, and its kernels read / write the frame both ways: as the
// texture and as the raw buffer. Measured during an export (pass timing): PixelFormatConvert_BGRA_4444_32f_To_YUV_420_..._BIPLANAR_8u, a
// kernel with four BUFFER bindings and no texture, took 20.5 ms a frame reading the 132.7 MB frame from system memory over PCIe, and the
// texture's path (b) copies moved the same 132.7 MB to video memory and back around every command buffer (lol-test/managed/mb.m: writing
// the linear texture 11.4 ms, a private one 1.2 ms). A 17 min 4K60 clip took ~38 min to export.
// A twin buffer is what a discrete card's Managed buffer is in Metal: the GPU's copy lives in video memory (_vkbuf, device-local) and the
// CPU's copy (-contents) in a Shared companion buffer (_tw). They are brought together only where Metal's contract says so:
//   * -didModifyRange: copies CPU -> GPU (one copy command on the queue, not waited for: every command buffer committed later sees it);
//   * -[MTLBlitCommandEncoder synchronizeResource:] / synchronizeTexture: copies GPU -> CPU in that command buffer;
//   * newBufferWithBytes and a linear texture's replaceRegion count as a CPU modification; its getBytes synchronizes first.
// Premiere follows the contract (GF::MetalDeviceBufferManager::UnMapData / RegisterBuffer -> didModifyRange:, GF::MetalCommandQueue::
// CopyDeviceToHost -> synchronizeResource:). Only buffers of at least 1 MiB (the small parameter buffers stay one allocation), only in
// Adobe Premiere Pro / Media Encoder / Photoshop / After Effects, never inside a heap. Kill file /private/tmp/n48m-notwin (read once).
#define N48TW_MIN_BYTES (1ull << 20)
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48tw214_rule(void);
N48_SHARED void n48tw214_note(void);
N48_SHARED BOOL n48tw_on(void);
N48_SHARED BOOL n48gld220_caller(void *ra);
N48_SHARED extern _Atomic int n48cl222_seen;
N48_SHARED void n48cl222_mark_seen(void);
N48_SHARED BOOL n48cl220_process(void);
N48_SHARED extern __thread int n48tw223_force;
// Runs a client's no-copy deallocator once, when the last imported piece of a pieced twin lets go of it (and only if armed).
@interface N48DeallocBox223 : NSObject { @public void (^d)(void *, NSUInteger); void *p; NSUInteger len; BOOL armed; }
@end
// ---- defined in Navi48Core.m
N48_SHARED BOOL n48tw220_want(NSUInteger opts, NSUInteger len);
N48_SHARED void n48_full_barrier(VkCommandBuffer cb);
@class N48Buffer;
@interface N48Buffer : _MTLResource {
    N48Buffer *_tw;   // The CPU copy of a twin (Managed) buffer; nil = one allocation
    NSArray *_twc;    // The CPU copy in imported pieces of <= 256 MiB (_tw = the first); nil = one piece
    id _dev; NSUInteger _len; void *_ptr; VkBuffer _vkbuf; VkDeviceMemory _vkmem; NSString *_lbl; NSUInteger _opts; NSUInteger _asz;
    N48_RES_IVARS
    BOOL _noacct;   // heap resource: the heap's size is in n48_alloc_total, not this buffer's memory
    N48Mem _pm; BOOL _pooled;   // P1: the memory comes from the pool (slab range / recycled allocation / own allocation made through n48_mem_alloc); _vkmem is then NULL
    void (^_deallocator)(void *, NSUInteger); BOOL _imported;   // no-copy buffer: client memory imported as host memory; the block is called once, at release
    dispatch_group_t _impG; N48Buffer *_impFB;   // The import runs in the background (left when it is done); the stand-in buffer of a failed one
    // Metal 52 BEGIN buffer_ivar: step B. This buffer and its memory were created for a device address.
    BOOL _m3bda;
    // Metal 52 END buffer_ivar
}
- (void)n48MarkBusy230:(uint64_t)s;
// Metal 52 BEGIN buffer_api: step B. The Vulkan device address of the whole buffer, or 0.
- (uint64_t)n48M3Address;
// Metal 52 END buffer_api
- (instancetype)initWithDevice:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err;
- (instancetype)initWithDevice:(id)dev bytesNoCopy:(void *)p length:(NSUInteger)len options:(NSUInteger)opts deallocator:(void (^)(void *, NSUInteger))d error:(NSError **)err;
- (BOOL)n48Imported;
- (BOOL)n48Twin;
- (void)n48DidModify:(NSRange)r;
- (instancetype)initN48TwinOfNoCopy:(N48Buffer *)cpu device:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err;
- (instancetype)initN48TwinOfNoCopyPieces:(NSArray *)pieces pointer:(void *)p device:(id)dev length:(NSUInteger)len options:(NSUInteger)opts error:(NSError **)err;
- (BOOL)n48LinBacking215:(VkDeviceMemory *)mem base:(uint64_t *)base alloc:(uint64_t *)alloc type:(uint32_t *)mt;
- (void)n48TwinToHost:(VkCommandBuffer)cmd;   // Video memory -> the CPU copy, recorded in cmd
- (void)n48AdoptHeap:(N48Heap *)h offset:(NSUInteger)o size:(NSUInteger)sz bid:(uint64_t)bid;
- (VkBuffer)vkBuffer;
@end

// Premiere registers every decoded 4K NV12 frame (12.5 MB of its own memory) as a no-copy buffer and releases it after the frame. The
// release (GPU VA unmap + kernel BO free + unwire) ran on Premiere's render thread: 30 % of it (22 Nov 09:10). The GPU no longer uses a buffer
// that is being deallocated (command buffers retain what they use), so the free goes to one serial background queue instead; the client's
// deallocator runs after it, as before. At most N48AF_MAX frees wait (then the caller's thread does it, as before). Adobe media applications
// only; off: /private/tmp/n48m-noasyncfree.
#define N48AF_MAX 64
// The import of a no-copy buffer in the background. With 204 Premiere's render thread spent 66 % of its time (22 Nov 09:21) inside
// newBufferWithBytesNoCopy for each decoded 4K NV12 frame (kernel wire + page list + GPU VA map, ~3 ms); it registers the frame's memory first,
// has the decoder fill it and uses it on the GPU afterwards. So the buffer object is returned at once and the import runs on one serial
// background queue; whoever needs the Vulkan buffer (-vkBuffer: every encoder, the texture upload) waits for it there, normally not at all.
// The buffer is retained until its import is done, so the client's memory cannot be released under it. A background import that fails (none
// seen since the handle race was fixed in 201) is logged and replaced by an ordinary buffer that receives a copy of the client's memory at
// every use (GPU writes to it do not reach the client then). At most N48AI_MAX imports wait; beyond that the import is done in place, as before.
// Adobe media applications only, buffers >= 1 MiB; off: /private/tmp/n48m-noasyncimport.
#define N48AI_MAX 16


// ---------------------------------------------------------------------------------------------------------------
// Common helpers for the 10b-10d classes.
// ---------------------------------------------------------------------------------------------------------------
#define N48_DNR(cls) \
    - (void)doesNotRecognizeSelector:(SEL)sel { \
        N48LOG("UNRECOGNIZED selector %s on " #cls, sel_getName(sel)); \
        [super doesNotRecognizeSelector:sel]; }

// flags: N48F_A8 = Metal A8Unorm stored as VK R8_UNORM; sampling goes through a view with components (0,0,0,R) (Metal returns (0,0,0,a)); a render target of this
// format is refused (a Vulkan attachment view must be identity, so a fragment's alpha cannot be steered into the R8 image).
#define N48F_A8 1u
#define N48F_UINT 4u   // bundle 19: an unsigned-integer colour format (RG16Uint): clears fill .uint32, the magenta fallback is masked off, /private/tmp/n48m-nouint restores the old refusal. (2u is N48F_DS below.)
#include "n48_intfmt2.h"   // N48IF2_SINT, channel widths in the flags, the signed clear conversion (tests/test-m82.c)
#define N48F_SINT N48IF2_SINT
#define N48F_INT (N48F_UINT | N48F_SINT)
// Metal A8Unorm as VK_FORMAT_A8_UNORM_KHR (VK_KHR_maintenance5; RADV on gfx12 offers sampled / colour attachment / blend / storage). Used for
// A8Unorm render-target textures and A8Unorm pipeline attachments only; every other A8Unorm texture stays R8 + the (0,0,0,R) view (N48F_A8), as before.
// The KHR format samples as (0,0,0,a) by itself, so its views are identity. Off: /private/tmp/n48m-noa8k (read at device creation).
#define N48F_A8K 32u
typedef struct { MTLPixelFormat mtl; VkFormat vk; uint32_t bpp; uint32_t flags; } N48Fmt;
// ---- defined in Navi48Buffer.m
N48_SHARED extern const N48Fmt n48_fmt_a8k;
N48_SHARED BOOL n48rt3d_on(void);
#define N48_NOUINT_FILE "/private/tmp/n48m-nouint"   // bundle 19: exists -> the integer formats are refused as before (nil), read ONCE per process
// ---- defined in Navi48Buffer.m
N48_SHARED VkComponentMapping n48_view_map(const N48Fmt *f, MTLTextureSwizzleChannels swz);
N48_SHARED BOOL n48_is_identity_map(const VkComponentMapping *m);
#define N48F_BC 8u
// ---- defined in Navi48Buffer.m
N48_SHARED extern const N48Fmt n48_bcfmts[14];
N48_SHARED BOOL n48_bc_available(void);
N48_SHARED const N48Fmt *n48_fmt(MTLPixelFormat f);
// bundle 10: the depth / stencil formats live in their OWN table, so n48_fmt (colour targets, IOSurface- and buffer-backed textures, views, heaps' colour sizing) answers for them exactly as before: NULL.
// Depth24Unorm_Stencil8 is not in it (AMD has no D24S8 on this path).  The numbers are tied to n48_depth.h by the asserts below.
#define N48F_DS 2u
// ---- defined in Navi48Buffer.m
N48_SHARED const N48Fmt *n48_fmt_ds(MTLPixelFormat f);
N48_SHARED const N48Fmt *n48_fmt_any(MTLPixelFormat f);
N48_SHARED unsigned n48_ms_mask(void);
N48_SHARED VkFormatFeatureFlags n48_fmt_feats(const N48Fmt *f);
N48_SHARED void n48_add_protocols(Class c, const char **names, unsigned n, const char *tag);

@class N48CommandBuffer;
@class N48Texture;
// N48Texture: VkImage (optimal, DEVICE_LOCAL), always TRANSFER_SRC|DST (10c).
// ---------------------------------------------------------------------------------------------------------------
@interface N48Texture : _MTLResource {
    id _dev; NSUInteger _w, _h; MTLPixelFormat _pf; const N48Fmt *_fmt; NSUInteger _usage; NSUInteger _opts;
    VkImageUsageFlags _m3ImageUsage; VkImageView _m3StorageView; BOOL _m3StorageTried; uint64_t _m3Published;
    VkImage _img; VkDeviceMemory _mem; VkImageView _view; VkImageLayout _layout; NSString *_lbl; NSUInteger _size;
    // 11h.6 IOSurface backing: the surface's pages are imported (VK_EXT_external_memory_host) as _imem. Path (a) _iosLinear: the VkImage is LINEAR and bound
    // to _imem itself. Path (b): the VkImage is optimal/device-local and _ibuf (a VkBuffer over _imem) is copied to/from it around each command buffer.
    uint8_t _shWhy;   // Why an IOSurface texture has NO shadow (n48sh_why_name), logged when the GPU writes it
    struct n48sh_e *_shadow;   // The linear image lives in the surface's shared VRAM shadow (NULL = on the surface's pages / path (b)); _ibuf is then the copy buffer over the pages
    IOSurfaceRef _ios; NSUInteger _iosPlane; BOOL _iosLinear; VkDeviceMemory _imem; VkBuffer _ibuf; uint8_t *_ibase; size_t _ialloc, _ibpr; NSUInteger _ioff;   // P2: _ioff = the plane's byte offset inside the imported allocation (0 for plane 0 / single-plane)
    // gap census: texture views (newTextureViewWithPixelFormat:...) share the ROOT texture's VkImage; _root is the image owner (nil for a root texture).
    N48Texture *_root; MTLTextureSwizzleChannels _swz;
    N48Buffer *_gl94Buffer; VkBufferView _gl94BufferView; PFN_vkDestroyBufferView _gl94DestroyView;
    unsigned _aspects, _samples;   // bundle 10: _aspects = every VkImageAspect of a depth/stencil format (0 = colour: colour, view, IOSurface- and buffer-backed textures); _samples = the sample count (0 = 1)
    BOOL _cubeOK;   // The image was created CUBE_COMPATIBLE (a cube, or a square 2D array of 6n slices)
    unsigned _tdk;   // bundle 9: N48TD_K_* (0 = 2D, so IOSurface-, buffer-backed and view textures stay 2D); _layers is also set for cube (6) and 2DArray (arrayLength)
    BOOL _is1D, _arr1D; NSUInteger _layers;   // m11h3: MTLTextureType1D / 1DArray (VkImageType 1D, arrayLayers = _layers); 2D textures keep _is1D NO, _layers 0
    // m11h9: mip levels (2D and 3D), 3D textures (VkImageType 3D, _depth slices) and A8 (the view carries a swizzle, so an identity view per level is made on demand for attachments / storage)
    NSUInteger _levels, _depth; BOOL _is3D, _viewSwz, _rt3d; NSMutableDictionary<NSNumber *, NSNumber *> *_lvViews;
    uint32_t _vlevel;   // A view of ONE mip level of its root: that level (0 for a root and for a level-0 view). Every copy / blit through this object adds it.
    uint32_t _vslice;   // A view of ONE slice of a cube / 2D-array root: that layer (0 otherwise). Added like _vlevel.
    N48Texture *_vparent;   // A view made from a VIEW: that view (parentTexture); _root stays the image owner and _vlevel / _vslice stay relative to the root
    N48Buffer *_hostBuf; NSUInteger _hoff;   // no-copy: the texture is backed by this buffer's memory at _hoff (copy path b, as an IOSurface texture)
    N48_RES_IVARS
    uint64_t _acct;   // bytes added to n48_alloc_total for this texture's image memory
    N48Mem _pm; BOOL _pooled;   // P1: _mem's role is played by _pm (slab range / recycled / own allocation through n48_mem_alloc); _mem is then NULL
    BOOL _impShared, _iosNoBase;   // P4: _imem is a shared import-cache entry (give it back with n48_imp_put, never vkFreeMemory); _iosNoBase = a protected IOSurface with no CPU mapping: a GPU-only texture (no _imem/_ibuf/_ibase, n48IsIOS is NO)
    BOOL _disp; VkBuffer _dbuf;   // S5.2a: CoreDisplay display surface (D-copy source); _dbuf = a VkBuffer over _imem when path (a) has no _ibuf
    BOOL _led;   // build 16 (P5 Step 0): entered in the live-import ledger (removed in -dealloc)
}
- (void)n48MarkBusy230:(uint64_t)s;
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d error:(NSError **)err;
- (void)n48AdoptHeap:(N48Heap *)h offset:(NSUInteger)o size:(NSUInteger)sz bid:(uint64_t)bid;
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d iosurface:(IOSurfaceRef)s plane:(NSUInteger)plane error:(NSError **)err;
- (instancetype)initViewOf:(N48Texture *)root pixelFormat:(MTLPixelFormat)pf swizzle:(MTLTextureSwizzleChannels)swz level:(NSUInteger)level levels:(NSUInteger)nlev slice:(NSUInteger)slice slices:(NSUInteger)nsl kind:(unsigned)kind error:(NSError **)err;
- (VkBufferView)n48GLBufferView;
- (uint32_t)n48ViewSlice;   // The root's layer this object names as its slice 0
- (uint32_t)n48SliceCount;
- (uint32_t)n48ViewLevel;   // The root's mip level this object names as its level 0
- (instancetype)initWithDevice:(id)dev descriptor:(MTLTextureDescriptor *)d buffer:(N48Buffer *)b offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr error:(NSError **)err;
- (NSUInteger)n48IOSOffset;
- (IOSurfaceRef)n48UCSurface;   // build 16 (F3): the retained surface (also for a GPU-only texture), NULL for a buffer-backed one
- (void)n48AliasKey:(uint32_t *)sid off:(uint64_t *)off;   // build 16 (P1): the range this texture covers: (IOSurface id, plane offset), or (0, host address) for a buffer-backed texture
- (BOOL)n48IsIOS;
- (N48Buffer *)n48HostBuf;   // The buffer a linear texture lies over (nil = none); a view answers for its root
- (BOOL)n48IsDisp;
- (VkBuffer)n48DispBuf;
- (BOOL)n48DispImgOnly;   // P6: a display surface with no CPU mapping (protected): its copy source is the VkImage, not a buffer
- (unsigned)n48DispSid;   // P6: IOSurfaceGetID of the retained surface for any display texture (n48IOSRef is nil for a base-less one)
- (uint32_t)n48DispPF;    // IOSurfaceGetPixelFormat of the same surface (0 = none)
- (const uint8_t *)n48IBase;
- (IOSurfaceRef)n48IOSRef;
- (BOOL)n48OwnMemory;   // The image's memory is this driver's own allocation (no IOSurface of any kind, no buffer memory)
- (BOOL)n48IOSLinear;
- (struct n48sh_e *)n48Shadow;
- (uint8_t)n48ShWhy;
- (N48Texture *)n48Base;   // A view's root texture (self for a root): IOSurface bookkeeping always runs on the root
- (VkBuffer)n48IOSBuffer;
- (size_t)n48IOSBytesPerRow;
- (VkImage)vkImage;
- (VkImageView)vkView;
- (VkImageView)n48M3StorageView;
- (NSUInteger)usage;
- (void)n48M3Published:(uint64_t)handle;
- (uint32_t)n48Layers;
- (uint32_t)n48Levels;
- (unsigned)n48Aspects;   // bundle 10: VkImageAspectFlags of every barrier / attachment view of this texture (colour for the colour world)
- (BOOL)n48IsDS;
- (BOOL)n48IsUInt;   // bundle 19: an unsigned-integer colour format (RG16Uint)
- (BOOL)n48IsSInt;   // A signed-integer colour format
- (uint32_t)n48FmtFlags;
- (BOOL)n48IsView;
- (NSUInteger)n48Samples;
- (unsigned)n48CopyAspect;   // the aspect of a buffer<->image copy (0 = refuse: a combined depth/stencil format)
- (VkImageView)n48AttViewLevel:(uint32_t)lv;
- (VkImageView)n48AttViewLevel:(uint32_t)lv layer:(uint32_t)ly count:(uint32_t)n;   // N layers (or depth planes of a 3D render target) as one attachment view; NULL = not possible
- (BOOL)n48Rt3D;
- (VkImageView)n48AttViewLevel:(uint32_t)lv layer:(uint32_t)ly;   // bundle 9: cube / 2D array render targets and attachments are per-layer 2D views
- (VkFormat)vkFormat;
- (BOOL)n48IsBC;
- (uint32_t)bytesPerPixel;
- (VkImageLayout)layout;
- (void)setLayout:(VkImageLayout)l;
- (NSUInteger)width;
- (NSUInteger)height;
- (NSUInteger)depth;
- (NSUInteger)mipmapLevelCount;
- (MTLTextureType)textureType;
- (MTLStorageMode)storageMode;
@end
// ---- defined in Navi48Texture.m
N48_SHARED BOOL n48icbpos_off(void);
@interface N48Buffer (N48Shared)   // methods of the class that other parts call
- (void *)contents;
- (NSUInteger)length;
- (id)device;
- (NSUInteger)resourceOptions;
- (MTLStorageMode)storageMode;
- (MTLCPUCacheMode)cpuCacheMode;
- (MTLHazardTrackingMode)hazardTrackingMode;
- (void)didModifyRange:(NSRange)r;
- (BOOL)isAliasable;
- (NSUInteger)heapOffset;
- (NSUInteger)setPurgeableState:(NSUInteger)st;
- (id)heap;
- (void)makeAliasable;
- (NSUInteger)allocatedSize;
- (id)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)off bytesPerRow:(NSUInteger)bpr;
@end
N48_SHARED N48Texture *n48icbpos_linear(id buf);
N48_SHARED BOOL n48_fresh_ds_ok(N48Texture *t);
N48_SHARED BOOL n48_fresh_att_ok(N48Texture *t);
N48_SHARED void n48_fresh_missed(N48Texture *t, int attachment, const char *how);
N48_SHARED void n48_fresh_counted(N48Texture *t, const char *how);
N48_SHARED VkImageLayout n48_m3_sample_layout(N48Texture *t);
N48_SHARED void n48_m3_heap_retire(uint64_t handle, int sampler);
N48_SHARED void n48_tex_to(VkCommandBuffer cmd, N48Texture *t, VkImageLayout nl);
N48_SHARED BOOL n48_region_ok(N48Texture *t, MTLRegion r, NSUInteger level, NSUInteger slice, const char *what);
@interface N48Texture (N48Shared)   // methods of the class that other parts call
- (void)replaceRegion:(MTLRegion)r mipmapLevel:(NSUInteger)lvl withBytes:(const void *)bytes bytesPerRow:(NSUInteger)bpr;
- (id)device;
- (MTLPixelFormat)pixelFormat;
- (NSUInteger)arrayLength;
- (id)parentTexture;
- (id)buffer;
@end

// ---------------------------------------------------------------------------------------------------------------
// m11 H1: MTLHeap (automatic heaps). SkyLight's MetalCompositor sends -[MTLDevice newHeapWithDescriptor:] through MPSSupportsMTLDevice -> MPSDevice::MPSDevice
// (MPSCore 0x7ff810821b40: setSize: / setStorageMode: / setCpuCacheMode: / setResourceOptions: / setProtectionOptions: / newHeapWithDescriptor:, then
// -setPurgeableState:3 and -size on the heap; CONFIRMED against the carved MPSCore and the WindowServer crash report of an earlier run).
// Design: the heap is a BUDGET OBJECT with a first-fit offset allocator. It holds no memory. Every buffer/texture made from it is an ordinary N48Buffer /
// N48Texture (own VkBuffer / VkImage + VkDeviceMemory) whose -heap, -heapOffset, -allocatedSize and -isAliasable answer for the heap and whose release (or
// -makeAliasable) returns the budget. The heap's size is added to the device's currentAllocatedSize at creation (an Apple-silicon Mac does the same: the whole heap is
// resident) and the heap's resources are not counted again. Aliasing does not exist (placement heaps are refused), so two live resources never share bytes.
// Values below were measured on an Apple-silicon Mac first (mtlprobe heap): size rounds up to 16 KiB; usedSize = sum of the requested sizes (not rounded);
// maxAvailableSizeWithAlignment = largest free gap after aligning its start; automatic heaps return nil for the offset variants; hazardTrackingMode
// Default becomes Untracked; resourceOptions = storage << 4 | cpuCache | hazard << 8; setPurgeableState: returns the previous state (initially NonVolatile).
// Bundle-specific refusals (an Apple-silicon Mac aborts in its validation layer on these, so they are PC-only tests): resource storage/cpu-cache mode different from the
// heap's, a Tracked/Untracked request that differs from the heap's, Memoryless/placement/sparse heaps.
// ---------------------------------------------------------------------------------------------------------------
#define N48_HEAP_PAGE   16384ULL
#define N48_HEAP_ALIGN  256ULL
#define N48_HEAP_MAX    (0x300000000ULL)   /* 12 GiB, the recommended working set */
// ---- defined in Navi48Texture.m
N48_SHARED NSUInteger n48_alup(NSUInteger v, NSUInteger a);
N48_SHARED BOOL n48_heap_tex_sa(MTLTextureDescriptor *d, NSUInteger *size, NSUInteger *align);
// ---- defined in Navi48HeapSampler.m
@interface N48Heap (N48Shared)   // methods of the class that other parts call
- (instancetype)initWithDevice:(id)dev descriptor:(MTLHeapDescriptor *)d;
@end
N48_SHARED MTLSizeAndAlign n48_heap_size_align(id dev, NSUInteger length, NSUInteger options, MTLTextureDescriptor *td);
N48_SHARED void n48_heap_note_reference(id cb, id resource);
N48_SHARED void n48_heap_keep_uncertain(id cb, VkResult result);
N48_SHARED id<MTLBuffer> n48ps_new_buffer(id dev, NSUInteger length, MTLResourceOptions options, NSInteger ps);
N48_SHARED NSString *n48ps_update_buffer(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLBuffer> buffer, id<MTLHeap> heap, const MTL4UpdateSparseBufferMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
N48_SHARED NSString *n48ps_copy_buffer(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLBuffer> src, id<MTLBuffer> dst, const MTL4CopySparseBufferMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
N48_SHARED NSString *n48pst_update(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLTexture> texture, id<MTLHeap> heap, const MTL4UpdateSparseTextureMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
N48_SHARED NSString *n48pst_copy(dispatch_queue_t schedule, dispatch_group_t pending, id<MTLTexture> src, id<MTLTexture> dst, const MTL4CopySparseTextureMappingOperation *ops, NSUInteger count) API_AVAILABLE(macos(26.0));
// 11e binding model (metal2vulkan docs/REFLECTION.md, "Descriptor ABI (binding map)"; src/reflect/mod.rs constants).
// Every descriptor-backed Metal resource is a descriptor in ONE set; within the set (default ABI):
//   [[buffer(n)]]  -> binding n (0..31), storage buffer        [[texture(n)]] sampled  -> binding 32+n (32..159), sampled image
//   [[sampler(n)]] -> binding 160+n (n 0..15), sampler; a constexpr sampler ("StaticSampler") takes the first free binding in 160..191
//   writable [[texture(n)]] -> binding 480+n (480..607), storage image     synthetic (BufferAddressTable etc.) >= 640
//   compute dispatch grid -> 48-byte push-constant block (12 u32) + spec ids 0,1,2 = local size (KERNEL_LOCAL_SIZE_SPEC_IDS)
//   [[stage_in]] vertex attributes -> Vulkan vertex-input Location (= attribute index), buffer index = binding.
// Each stage is translated independently and both use set 0, so vertex buffer(0) and fragment buffer(0) would collide. Metal
// keeps the two argument tables apart, so the bundle keeps them apart too: the FRAGMENT module's DescriptorSet decorations are
// rewritten 0 -> 1 when the pipeline is built (the equivalent of TransformOptions::with_descriptor_layout(set = 1) that
// REFLECTION.md offers per independently translated stage); binding numbers inside a set are untouched. Vertex = set 0, fragment
// = set 1, compute = set 0. Static samplers and the compute dispatch contract come from spvcache/<sha>.meta.json (add-air.py).
// ---------------------------------------------------------------------------------------------------------------

// ---- samplers ----
typedef struct { int minF, magF, mipF, as, at, ar, border, cmp; BOOL unnorm; float lodMin, lodMax; const VkSamplerCustomBorderColorCreateInfoEXT *custom; BOOL customInteger; float aniso; } N48SampCfg;   // Metal enum values
// ---- defined in Navi48HeapSampler.m
N48_SHARED VkSampler n48_make_sampler(const N48SampCfg *c, NSError **err);

@interface N48SamplerState : NSObject { id _dev; NSString *_lbl; VkSampler _s; MTLSamplerDescriptor *_gl92Desc; NSMutableDictionary *_gl92Lods; }
- (instancetype)initWithDevice:(id)dev descriptor:(MTLSamplerDescriptor *)d error:(NSError **)err;
- (VkSampler)vkSampler;
- (id)n48GLMin:(float)lo max:(float)hi;
@end

// ---- gap census: depth/stencil state and fences ----
// MTLDepthStencilState: SkyLight and QuartzCore create one each at start-up (-newDepthStencilStateWithDescriptor:, census rdt1), and the compositor sends
// -setDepthStencilState: on its encoders. The render passes here have colour attachments only (no depth/stencil exist), for which Metal makes the
// state a no-op, so this object records the descriptor and nothing else.
// bundle 10: the state IS used now (a pipeline with a depth/stencil attachment reads it at every draw): compare, depth write, the two stencil faces (compare, ops, masks).
typedef struct { unsigned long cmp; int write; n48ds_face_in_t f, b; uint32_t fRead, fWrite, bRead, bWrite; } N48DSInfo;
// ---- defined in Navi48HeapSampler.m
N48_SHARED N48DSInfo n48_dsinfo_default(void);
@interface N48DepthStencilState : NSObject { id _dev; NSString *_lbl; MTLDepthStencilDescriptor *_d; N48DSInfo _info; }
- (instancetype)initWithDevice:(id)dev descriptor:(MTLDepthStencilDescriptor *)d;
- (MTLDepthStencilDescriptor *)n48Descriptor;
- (N48DSInfo)n48Info;
@end

// MTLFence: encoders update/wait fences (-updateFence:afterStages:, -waitForFence:beforeStages:). Every encoder here ends with a full memory barrier and
// all work goes through ONE VkQueue in submission order, so a fence between encoders of one device is already satisfied by ordering; the object only
// carries identity and label.
@interface N48Fence : NSObject { id _dev; NSString *_lbl; }
- (instancetype)initWithDevice:(id)dev;
@end

// Residency / fence calls that are satisfied by the rules above, shared by all three encoders.
#define N48_ENCODER_NOOPS \
    - (void)n48M3Use:(id)r usage:(NSUInteger)u { \
        if (_ended) { [_cb n48Fail:@"useResource after endEncoding"]; return; } \
        if (n48_rt_use(_cb,r,u)) return; /* M72 */ \
        if ((! [r isKindOfClass:[N48Texture class]] && ![r isKindOfClass:[N48Buffer class]]) || [r device] != [_cb device]) { N48_ONCE("Metal 3 useResource: not a texture / buffer of this device; ignored"); return; } \
        if ([r isKindOfClass:[N48Texture class]] && (u & MTLResourceUsageWrite) && ![(N48Texture *)r n48M3StorageView]) { N48_ONCE("Metal 3 useResource Write: a texture that cannot be a storage image (usage / format / samples) is declared for reading only"); u &= ~(NSUInteger)MTLResourceUsageWrite; } \
        if ([r isKindOfClass:[N48Texture class]] && (u & MTLResourceUsageWrite)) _m3Write = YES; \
        if ([r isKindOfClass:[N48Buffer class]] && [[r heap] isKindOfClass:[N48MemoryHeap class]]) (void)[(N48Buffer *)r vkBuffer]; /* M65: activate a declared address buffer */ \
        _m3Dirty = YES; \
        if (!_m3Uses) _m3Uses = [NSMapTable strongToStrongObjectsMapTable]; \
        [_m3Uses setObject:@([[_m3Uses objectForKey:r] unsignedIntegerValue] | u) forKey:r]; [_cb n48Retain:r]; \
    } \
    - (void)useResource:(id)r usage:(NSUInteger)u { if (n48_m3_status() == N48M3_ENABLED) { [self n48M3Use:r usage:u]; return; } (void)r; (void)u; N48_ONCE("useResource: memory is always resident; ignored"); } \
    - (void)useResource:(id)r usage:(NSUInteger)u stages:(NSUInteger)st { if (n48_m3_status() == N48M3_ENABLED) { [self n48M3Use:r usage:u]; return; } (void)r; (void)u; (void)st; N48_ONCE("useResource:stages: ignored"); } \
    - (void)useResources:(const id __unsafe_unretained *)r count:(NSUInteger)n usage:(NSUInteger)u { if (n48_m3_status() == N48M3_ENABLED) { for (NSUInteger i = 0; i < n; i++) [self n48M3Use:r[i] usage:u]; return; } (void)r; (void)n; (void)u; N48_ONCE("useResources: ignored"); } \
    - (void)useResources:(const id __unsafe_unretained *)r count:(NSUInteger)n usage:(NSUInteger)u stages:(NSUInteger)st { if (n48_m3_status() == N48M3_ENABLED) { for (NSUInteger i = 0; i < n; i++) [self n48M3Use:r[i] usage:u]; return; } (void)r; (void)n; (void)u; (void)st; N48_ONCE("useResources:stages: ignored"); } \
    - (void)useHeap:(id)h { if ([h isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h]; (void)h; N48_ONCE("useHeap: ignored"); } \
    - (void)useHeap:(id)h stages:(NSUInteger)st { if ([h isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h]; (void)h; (void)st; N48_ONCE("useHeap:stages: ignored"); } \
    - (void)useHeaps:(const id __unsafe_unretained *)h count:(NSUInteger)n { for (NSUInteger i = 0; i < n; ++i) if ([h[i] isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h[i]]; (void)h; (void)n; N48_ONCE("useHeaps: ignored"); } \
    - (void)useHeaps:(const id __unsafe_unretained *)h count:(NSUInteger)n stages:(NSUInteger)st { for (NSUInteger i = 0; i < n; ++i) if ([h[i] isKindOfClass:[N48MemoryHeap class]]) [_cb n48Retain:h[i]]; (void)h; (void)n; (void)st; N48_ONCE("useHeaps:stages: ignored"); } \
    - (void)useResourceGroup:(id)g usage:(NSUInteger)u stages:(NSUInteger)st { (void)g; (void)u; (void)st; N48_ONCE("useResourceGroup: ignored"); }

// ---------------------------------------------------------------------------------------------------------------
// Bundle 14: in-process shader translation. The policy, the cache, the crash markers, the reader and the engine are in n48_xlate.h (host tests test-xlate.c and
// test-xlate-corpus.sh run that very header); this is the glue. A spvcache miss in an ADMITTED APPLICATION (or an N48M_ALLOW root tool with N48M_TEST_INPROC=1) is translated inside the process by the
// operating system's own LLVM (the bitcode reader, loaded on the first miss only) and Resources/libn48xlate.dylib (the LGPL translator), and installed in the user's cache directory
// <confstr user cache dir>/com.navi48.xlate/<K>/. WindowServer NEVER applies: it keeps the precompiled spvcache plus the daemon and loads neither library.
//   /private/tmp/n48m-noinproc      exists (or cannot be read) -> in-process translation OFF for the process (read once); the dump + daemon path is then exactly bundle 13's
//   METAL2VULKAN_*                  any such variable in the environment -> OFF (several change the translator's output; the cache key does not cover them)
//   N48M_TEST_INPROC=1              (root + N48M_ALLOW=1) -> a root tool translates in process (retires the add-air.py seeding root probes needed)
//   N48M_TEST_LLVM_LIB=<dylib>      (root + N48M_ALLOW=1) -> that library is the bitcode reader (a second LLVM for host comparisons)
//   N48M_TEST_USERCACHE=<dir>       (root + N48M_ALLOW=1) -> replaces confstr(_CS_DARWIN_USER_CACHE_DIR) as the parent of com.navi48.xlate
// ---------------------------------------------------------------------------------------------------------------
extern int sandbox_check(pid_t pid, const char *operation, int type, ...);
extern bool _dyld_get_shared_cache_uuid(uuid_t uuid);   // libdyld (dyld_priv.h): the UUID of the running dyld shared cache; it pins every library in it
// ---- defined in Navi48Pipelines.m
N48_SHARED BOOL n48x_active(void);
N48_SHARED NSString *n48x_xlib_path(void);
// ---- build 18 (P3): linked functions (NATIVE-S8-APPFIX1.md section P3) ----
// A pipeline stage whose descriptor links functions (MTLLinkedFunctions.functions / privateFunctions / groups) is translated TOGETHER with them: n48xlate's n48x_translate_linked resolves the entry's direct
// visible-function references (RenderBox's custom effects, Maps' magenta fragment) to the exact authored dependencies. The cache key is n48x_link_sha (entry + sorted dependencies), never the entry's sha alone.
// The context is per THREAD and per creation call (thread-local, cleared by a cleanup scope): the lookups, the translation request and the hot-swap registration all run on the thread that creates the
// pipeline, keyed by the entry function object, so no signature changed and a function linked differently in another descriptor never sees this one's key.
@interface N48LinkCtx : NSObject { @public id fn; NSString *lsha; NSArray<NSDictionary *> *deps; } @end
// ---- defined in Navi48Pipelines.m
N48_SHARED void n48_lk_install(int slot, N48LinkCtx *c);
typedef struct { char unused; } n48_lkscope;
// ---- defined in Navi48Pipelines.m
N48_SHARED void n48_lk_scope_end(n48_lkscope *sc);
#define N48_LK_SCOPE n48_lkscope lks_ __attribute__((cleanup(n48_lk_scope_end))) = { 0 }
// ---- defined in Navi48Pipelines.m
N48_SHARED N48LinkCtx *n48_lk_for(id fn);
N48_SHARED BOOL n48x_translate_fn(id fn, const char *role, uint64_t deadlineNs);
N48_SHARED id n48x_prop(id obj, const char *prop);
N48_SHARED void n48x_linkage_render(id d);
N48_SHARED void n48x_linkage_compute(id d);
struct N48M3H_s {
    pthread_mutex_t mu; int state;   // 0 = not made yet, 1 = ready, -1 = unavailable on this device
    VkDescriptorSetLayout layout, empty; VkDescriptorPool pool; VkDescriptorSet set;
    BOOL storage; const char *storageReason; VkImageView dummyStorageView;
    n48m3h_pub tex, smp; VkImageView dummyView; VkSampler dummySampler;
};
N48_SHARED extern struct N48M3H_s N48M3H;
N48_SHARED BOOL n48_m3_heap_ensure(id dev);
N48_SHARED N48Texture *n48_dummy_texture(id dev);
N48_SHARED N48SamplerState *n48_dummy_sampler(id dev);
// Metal 52 END heap
// One descriptor binding of a stage, from SPIR-V reflection (+ the meta sidecar for static samplers).
#include "n48_embedded.h"
// ---- defined in Navi48Pipelines.m
N48_SHARED extern _Atomic int n48gl_live;
N48_SHARED extern char n48glrefl_key;
N48_SHARED BOOL n48glrefl_is_gl(id fn);
N48_SHARED MTLRenderPipelineReflection *n48glrefl_make(NSArray *metas);
// A reflection for NATIVE Metal pipelines too. Card evidence (League of Legends 16.23, 20 Nov 03:47): the game
// creates its pipelines with -newRenderPipelineStateWithDescriptor:options:reflection:error: (1033 of 1108) and binds its buffers, textures
// and samplers by what the reflection lists. This bundle returned a reflection only to the OpenGL renderer, so the game bound NOTHING
// (every draw: "buffer / texture / sampler is used by the shader but was never bound") and its picture stayed black.
// The reflection is Apple's own: an MTLFunction carries the reflection data of its library (-reflectionData, private), and
// Metal.framework's MTLFunctionReflectionInternal turns it into the MTLBinding / MTLArgument objects (names, indices, struct members and
// offsets) - checked on the card with a harness: identical to -[MTLLibrary reflectionForFunctionWithName:]. Every class and selector is
// checked first; without them, for a GLIR function, in WindowServer, or with the file below present, nothing changes (no reflection).
#define N48_NOREFL_FILE "/Library/GPUBundles/Navi48Metal.norefl"
@interface MTLFunctionReflectionInternal : NSObject
- (instancetype)initWithDevice:(id)dev libReflectionData:(id)data functionType:(NSUInteger)t;
- (NSArray *)bindings;
- (NSArray *)arguments;
@end
@interface N48FnReflection : MTLRenderPipelineReflection { @public NSArray *_va, *_fa, *_vb, *_fb; }
@end
@interface N48FnComputeReflection : MTLComputePipelineReflection { @public NSArray *_a, *_b; }
@end
// ---- defined in Navi48Pipelines.m
N48_SHARED NSArray *n48air_fn_bindings(id fn);
N48_SHARED MTLRenderPipelineReflection *n48refl_render(id dev, id vf, id ff, MTLVertexDescriptor *vd);
N48_SHARED MTLComputePipelineReflection *n48refl_compute(id dev, id fn);
typedef struct { uint32_t binding; VkDescriptorType type; uint32_t count; VkSampler stat; int ms; int wr;   // wr: Metal 280 (the shader may write this binding)
    n48eb_source embedded; uint32_t embedded_head, embedded_next;
} N48PB;   // ms: the shader declares texture2d_ms here
// ---- defined in Navi48Pipelines.m
N48_SHARED VkFormat n48_vkvfmt(MTLVertexFormat f);

// ---------------------------------------------------------------------------------------------------------------
// Pipeline HOT-SWAP (native #12): a FALLBACK pipeline object (spvcache miss in WindowServer; render = magenta, compute = no-op placeholder) registers
// its spvcache keys here. One watcher per process (a 0.5 s dispatch timer on a private serial queue that exists only while an entry is pending)
// stats <sha>.spv / <sha>.meta.json in the lookup directories; when the state machine (n48_hotswap.h) says the files are complete and stable it
// calls the object's builder on the watcher queue (NEVER the render thread), which builds a NEW pipeline object through the normal init path and
// publishes it with one atomic store into the fallback object (n48hs_install). Encoders resolve the pointer at the start of every draw / dispatch.
// ---------------------------------------------------------------------------------------------------------------
@interface N48HSEntry : NSObject { @public __weak id obj; n48hs_entry st; NSArray<NSString *> *shas; NSString *name; BOOL (^build)(id); } @end
// ---- defined in Navi48Pipelines.m
N48_SHARED NSString *n48_fn_sha(id fn);
N48_SHARED BOOL n48_sync_wait(const char *what, NSArray<NSString *> *shas, BOOL needMeta);

// ---------------------------------------------------------------------------------------------------------------
// N48RenderPipelineState (10d/11e): SPIR-V from Resources/spvcache/<sha256(bitcodeData)>.spv -> VkPipeline variants.
// ---------------------------------------------------------------------------------------------------------------
@interface N48RenderPipelineState : _MTLRenderPipelineState {
    BOOL _gl92, _gl92LogicOn, _gl92WriteOff, _gl92AlphaOne; NSUInteger _gl92Logic; VkSampleMask _gl92Mask;
    id _dev; NSString *_lbl; VkShaderModule _vs, _fs; VkPipelineLayout _pl; VkRenderPass _rp; VkDescriptorSetLayout _dsl[2];
    N48PB *_pbV, *_pbF; uint32_t _npbV, _npbF; BOOL _fetch; uint32_t _fetchMax;   // 11e-2: fragment reads [[color(n)]] (input attachments 0.._fetchMax)
    // Metal 52 BEGIN rpso_ivar: step E. A stage of this pipeline reads the resource heap (its layout has the heap as set 2).
    uint32_t _m59PushSize; // indirect draws cannot supply a host-built push block
    BOOL _m3Heap;
    // Metal 52 END rpso_ivar
    BOOL _b284;   // The vertex layout was borrowed (Metal 282/283)
    VkVertexInputBindingDescription _vib[32]; VkVertexInputAttributeDescription _via[32]; uint32_t _nvib, _nvia; uint32_t _need[32]; uint32_t _nneed;
    VkPipelineColorBlendAttachmentState _cba[8]; uint32_t _na; char _vep[128], _fep[128];
    NSMutableDictionary *_variants; NSLock *_lock; NSMutableArray *_owned; BOOL _fallback;
    char _vnm[64], _fnm[64];   // native #12 P1: vertex / fragment function names (CoreDisplay's final pass = fragment "GPUPass")
    n48pc_t _pc; MTLPixelFormat _dpf, _spf; VkFormat _dsVk; unsigned _dsAsp;   // bundle 10: fixed config (samples, dynamic states, depth bias), the depth / stencil attachment formats, the attachment's VkFormat (UNDEFINED = none) and aspects
    MTLRenderPipelineDescriptor *_hsDesc; _Atomic(uintptr_t) _realp;   // hot-swap: creation descriptor (fallback only); the published real object (+1, written once)
}
- (instancetype)initWithDevice:(id)dev descriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)err;
- (instancetype)initWithDevice:(id)dev descriptor:(MTLRenderPipelineDescriptor *)d noFallback:(BOOL)nofb error:(NSError **)err;
- (N48RenderPipelineState *)n48Real;   // the hot-swapped real pipeline, or nil
- (BOOL)n48HotRebuild;
- (VkPipeline)vkPipeline;
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)t cull:(VkCullModeFlags)c front:(VkFrontFace)f;
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)t cull:(VkCullModeFlags)c front:(VkFrontFace)f ds:(uint32_t)dk;
- (VkPipeline)pipelineForTopology:(VkPrimitiveTopology)t cull:(VkCullModeFlags)c front:(VkFrontFace)f ds:(uint32_t)dk sp:(uint64_t)sp n:(uint32_t)n;   // Metal 257   // bundle 10: dk = n48DSKey: (0 for a colour-only pipeline)
- (uint32_t)n48DSKey:(const void *)dsinfo;   // N48DSInfo *, NULL = the default state (Always, no write, no stencil)
- (BOOL)n48GL92;
- (BOOL)n48HasDS; - (BOOL)n48HasDepth; - (BOOL)n48HasStencil; - (VkFormat)n48DSVk; - (unsigned)n48SampleCount;
- (VkPipelineLayout)layout;
- (VkDescriptorSetLayout)dsl:(int)i;
- (const N48PB *)pbV; - (uint32_t)npbV; - (const N48PB *)pbF; - (uint32_t)npbF;
// Metal 52 BEGIN rpso_api: step E
- (BOOL)n48IndirectReady;
- (BOOL)n48Heap;
// Metal 52 END rpso_api
- (const uint32_t *)needBindings; - (uint32_t)nNeed; - (BOOL)n48Borrowed284;
- (BOOL)fetch; - (uint32_t)fetchMax;
- (const char *)n48VName; - (const char *)n48FName;
@end
// ---- defined in Navi48Pipelines.m
N48_SHARED VkRenderPass n48_mk_rp(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch);
N48_SHARED NSData *n48_mesh_spv(id fn, NSString **name, NSDictionary **meta);
N48_SHARED BOOL n48_mesh_draw_allowed(id encoder, id pipeline);
N48_SHARED NSData *n48_spv_lookup(id fn, const char *role, NSError **err, NSString **fname, NSDictionary **meta);
N48_SHARED VkShaderModule n48_spv_module(const void *code, size_t bytes, const char *role, NSError **err);
@interface N48RenderPipelineState (N48Shared)   // methods of the class that other parts call
- (const char *)n48fdFrag;
- (BOOL)n48Amp263Fallback;
- (void)setLabel:(NSString *)l;
- (BOOL)supportIndirectCommandBuffers;
@end

// ---------------------------------------------------------------------------------------------------------------
// Bound-resource state shared by the render and compute encoders, descriptor-set filling, dummy resources (11e).
// ---------------------------------------------------------------------------------------------------------------
typedef struct { __unsafe_unretained N48Buffer *b; NSUInteger off; } N48BufSlot;
typedef struct {
    N48BufSlot buf[31]; __unsafe_unretained N48Texture *tex[128]; __unsafe_unretained N48SamplerState *smp[16]; __unsafe_unretained N48Texture *att[8];   // att: the colour attachments (input attachments, 11e-2)
    __unsafe_unretained NSDictionary *embedded; // one retained snapshot per encoded draw/dispatch
} N48StageState;
// ---- defined in Navi48Pipelines.m
N48_SHARED id n48eb_lookup(uint64_t handle, uint32_t kind, id device);
N48_SHARED id n48eb_object(const N48StageState *st, const N48PB *p, uint32_t element);
N48_SHARED N48Buffer *n48_dummy_buffer(id dev);
N48_SHARED N48Buffer *n48_zero284(id dev);
N48_SHARED uint64_t n48_m3_heap_publish(id obj, uint64_t handle, int sampler);
N48_SHARED void n48_each_tex(const N48PB *pb, uint32_t n, const N48StageState *st, id dev, void (^fn)(N48Texture *t, VkImageLayout l));

typedef struct { uint32_t local[3], groups[3], tbase[3], gbase[3]; } N48Region;
// ---- defined in Navi48Pipelines.m
N48_SHARED int n48_plan(const uint32_t threads[3], const uint32_t nom[3], N48Region *out);

// ---------------------------------------------------------------------------------------------------------------
// N48ComputePipelineState (11e R2): SPIR-V + meta sidecar from spvcache; ThreadsDynamic modules take the local size as spec ids 0..2.
// ---------------------------------------------------------------------------------------------------------------
@interface N48ComputePipelineState : NSObject {
    id _dev; NSString *_lbl; VkShaderModule _sm; VkPipelineLayout _pl; VkDescriptorSetLayout _dsl; N48PB *_pb; uint32_t _npb; uint32_t _pcSize;
    // Metal 52 BEGIN cpso_ivar: step E. The kernel reads the resource heap.
    BOOL _m3Heap;
    // Metal 52 END cpso_ivar
    uint32_t _local[3]; int _mode; uint32_t _pcOff; char _ep[128]; char _fdn[96]; NSMutableDictionary *_variants; NSLock *_lock; NSMutableArray *_owned; BOOL _noop;
    uint32_t _sinMask; char _sinKind[31];   // Kernel stage-in attributes of this kernel (bit = attribute index) and their shader type ('f' float, 'u' unsigned, 'i' signed)
    id _hsFn; _Atomic(uintptr_t) _realp;   // hot-swap (placeholder only): the kernel function to rebuild from; the published real object (+1, written once)
    uint8_t _argKind[48], _argIdx[48]; uint32_t _nargs, _ntexArgs;   // The kernel's arguments in signature order ('b' buffer / 't' texture, Metal index); 0 = unknown
    uint32_t _bufWr; BOOL _bufWrKnown;   // Bit i = the kernel may WRITE [[buffer(i)]] (meta "access" is not ReadOnly / Unused)
    N48LinkCtx *_hsLk;   // build 18 (P3): the kernel's link context at creation (nil = none); the rebuild on the watcher thread installs it
}
- (instancetype)initWithDevice:(id)dev function:(id)fn error:(NSError **)err;
- (instancetype)initPlaceholderWithDevice:(id)dev function:(id)fn;   // #12 R1: valid state whose dispatches encode nothing (hot-swapped when the .spv + .meta.json appear)
- (N48ComputePipelineState *)n48Real;
- (uint32_t)n48ArgKinds:(const uint8_t **)k idx:(const uint8_t **)i texArgs:(uint32_t *)nt;
- (BOOL)n48BufWritable:(uint32_t)i;
- (BOOL)n48HotRebuild;
- (BOOL)noop;
- (uint32_t)n48SinMask; - (char)n48SinKind:(uint32_t)a;
- (VkPipeline)pipelineForLocal:(const uint32_t *)l;
- (VkPipelineLayout)layout; - (VkDescriptorSetLayout)dsl; - (const N48PB *)pb; - (uint32_t)npb;
// Metal 52 BEGIN cpso_api: step E
- (BOOL)n48Heap;
// Metal 52 END cpso_api
- (const uint32_t *)nominalLocal; - (int)mode; - (uint32_t)pcOffset; - (uint32_t)pcSize;
@end
// ---- defined in Navi48Pipelines.m
@interface N48ComputePipelineState (N48Shared)   // methods of the class that other parts call
- (const char *)n48fdKernel;
- (NSString *)label;
- (void)setLabel:(NSString *)l;
- (BOOL)supportIndirectCommandBuffers;
@end

// ---------------------------------------------------------------------------------------------------------------
// N48CommandQueue / N48CommandBuffer (10b). Synchronisation per NATIVE-S4-M10: submitCommandBuffers:count:
// (queue thread) = vkEndCommandBuffer + vkQueueSubmit(fence) + didSchedule; a serial completion queue waits the
// fence in 2 s slices, then calls commandBufferDidComplete:startTime:completionTime:error:.
// 11e: the command buffer also owns the per-command-buffer descriptor pools, the bytes upload ring, the strong references to every
// bound resource (released when the command buffer is, i.e. after the fence) and a sticky NSError from encoding (delivered as the
// completion error instead of submitting).
// ---------------------------------------------------------------------------------------------------------------
@interface N48CommandQueue : _MTLCommandQueue {
    VkCommandPool _pool; dispatch_queue_t _cq; id _ndev;
    NSUInteger _gprio, _bprio; id _compQ;   // gap census: SkyLight's priority / completion-queue setters (recorded only)
    pthread_mutex_t _plk;   // Guards _pool (allocate / free of command buffers) instead of the queue-submit lock
    os_unfair_lock _rcl; VkCommandBuffer _rc[256]; int _nrc;   // Finished Vulkan command buffers kept for the next command buffer (begin resets them)
}
- (instancetype)initWithDevice:(id)dev descriptor:(id)desc error:(NSError **)err;
- (VkCommandPool)pool;
- (pthread_mutex_t *)n48PoolLock;
- (dispatch_queue_t)n48CQ;
- (VkCommandBuffer)n48TakeCB;
- (BOOL)n48GiveCB:(VkCommandBuffer)c;
@end

@interface N48CommandBuffer : _MTLCommandBuffer {
    NSMutableArray *_wb210;   // Aligned copies of misaligned compute buffer bindings, written back after the dispatch
    uint64_t _m77Encoders; BOOL _m77Dispatched; // M77 conservative CPU snapshot provenance
    VkCommandBuffer _vk; VkFence _fence; id _fbox; /* Metal 178: _fbox owns _fence when a batch shares it */ BOOL _gpuDone; /* Metal 179: the GPU finished it (n48PoolDone) */ BOOL _schedH; /* Metal 180: a scheduled handler was added */ BOOL _ended; NSMutableArray *_rps; NSMutableArray *_fbs; N48CommandQueue *_nq;
    __unsafe_unretained id _devU;   // See N48RenderEncoder._devU
    uintptr_t *_rset; uint32_t _rcap, _rn;   // Pointers already in _refs
    NSMutableArray *_refs; N48Buffer *_ring; NSUInteger _ringUsed; NSMutableArray *_pools; VkDescriptorPool _pool; NSError *_encErr;
    NSMutableArray *_iot, *_iow;   // 11h.6: IOSurface textures touched / written by this command buffer
    NSMutableArray *_lb213;   // Linear textures whose image copy is older than their buffer (the buffer was bound writable after the copy was made)
    BOOL _waited214;   // Someone waits on this command buffer (-waitUntilCompleted / -waitUntilScheduled); guarded by N48B.mu
    BOOL _dpAttempted; uint64_t _dpTicket; // exact native DP writer ticket; 0 for old protocol/HDMI
    uint64_t _dseq;   // S5.2a/#12: frame sequence, taken at submission (under the submit lock) = GPU order
    NSMutableArray *_pdr;   // Drawables to present when the GPU has finished this command buffer (applications)
    NSMutableArray *_canon;   // Textures this buffer used as render-pass attachments (returned to the sampled layout at its end)
    BOOL _bkIn;   // This buffer is counted in the process's GPU backlog (from its submission to its end)
    dispatch_semaphore_t _swSem;   // -commitAndWaitUntilSubmitted waits on this until the GPU has finished the buffer
    IOSurfaceRef _pwS[6]; int _nPw; uint32_t _rwUsedUs;   // Surfaces marked "write pending" by this command buffer; microseconds WindowServer waited for other writers while encoding it
    uint32_t _dsid;   // #12: IOSurface id of the display surface this cb writes (0 = unknown)
    int _dcls; uint64_t _dcid, _dbid;   // #12 D2: write class of the presented frame; chain id of this frame and of its base (0 = full copy)
    int _dslot;   // S5.2a: the scanout slot this command buffer's appended copy targets (-1 = none)
    int _dinst;   // bundle 13: the instance that slot belongs to (0 = the DP's, 2 = the monitor B's)
    BOOL _dcrc; N48Texture *_dtex;   // CRC diagnostic: this frame is checked; the display texture whose import memory is sampled
    struct n48dw { __unsafe_unretained N48Texture *t; uint32_t mask; const void *lastpso; char fns[128]; n48df_wr_t wr; } _dw[4]; int _ndw;   // native #12 P1: per display surface written, how it was written
    // Metal 54 BEGIN catchup_ivar: this command buffer is a display catch-up (n48_catchup.h): it only presents a surface an earlier frame wrote.
    BOOL _cuIs, _cuPlanned; int _cuInst; uint64_t _cuSeq, _cuT0; uint32_t _cuMask, _cuTries; N48Texture *_cuTex;
    uint32_t _dropSid, _dropMask; int _dropInst; N48Texture *_dropTex;   // This frame wanted a slot for that surface and got none (n48DispSeq)
    // Metal 54 END catchup_ivar
    uint64_t _tBeg; BOOL _frame;   // native #12 T1: creation time; wrote a display surface (a "frame")
    uint64_t _cbid, _tcommit; uint32_t _cbw[N48CB_MAXW], _cbr[N48CB_MAXR], _ncbw, _ncbr; int _cbcls; uint32_t _cbdsid;   // Stage 0b: log id, commit time, IOSurface ids written / read (sampled or loaded), display write class+1 and sid
    NSMutableArray *_evWait, *_evSig; NSUInteger _prot;   // gap census: encodeWaitForEvent / encodeSignalEvent (CPU emulation), protection options
    uint64_t _pser;   // P1: fence serial taken when this command buffer was created (0 = pool OFF); closed when its fence completed / it failed to submit / it was dropped unsubmitted
    struct n48ojob { n48occ *o; VkQueryPool qp; uint32_t base; } *_oj; uint32_t _noj, _coj; NSMutableArray *_ojb; NSMutableArray *_qpools; uint32_t _qpUsed; VkQueryPool _qpCur;   // build 18 (P2): per-pass occlusion jobs (+ their visibility buffers), the query pools of this command buffer, the chunk cursor of the newest one
    struct { struct n48sh_e *e; int32_t y0, y1; uint32_t why; } _shR[16]; int _nShR; BOOL _shInRP;   // Rows of each shadow written by draws in this buffer (full = 0..height)
    struct n48sh_e *_shSeedE[16]; uint32_t _shSeedV[16]; int _nShSeed; IOSurfaceRef _shBump[64]; int _nShBump;   /* Metal 275: 8 -> 64 */   // Metal 132: seeds to record / surfaces to bump when this command buffer completed
    n48uc_list _uc; BOOL _ucLive; n48ia _ia;   // build 16: F3 the surfaces this command buffer use-counts while in flight (n48UCRelease gives them back, exactly once); P1 the per-range aliasing state
}
- (BOOL)n48Batchable;
- (BOOL)n48Waited214; - (void)n48SetWaited214;   // call with N48B.mu held
- (void)n48SetFenceBox:(id)box fence:(VkFence)f;
- (void)n48M77BeginEncoder;
- (void)n48M77DidDispatch;
- (BOOL)n48M77CPUIndirect;
- (void)n48PdFire;
- (void)n48BkIn;
- (void)n48CanonNote:(id)t;
- (BOOL)n48LateSchedule;
- (uint32_t)n48RwLeft; - (void)n48RwCharge:(uint32_t)us;
- (void)n48PoolDone;
- (void)n48AfterComplete:(VkResult)r;
- (BOOL)n48DpUncertain:(VkResult)r;
- (void)n48DpRetainUnknown:(VkResult)r;
- (n48occ *)n48OccNew:(N48Buffer *)vb accumulate:(int)acc pool:(VkQueryPool *)qp base:(uint32_t *)base;   // build 18 (P2)
- (void)n48OccResolve;   // build 18 (P2): called from n48PoolDone
- (BOOL)n48WaitEvents:(NSError **)err;
- (void)n48IFRegister;
- (uint64_t)n48TBegin;
- (BOOL)n48IsFrame;
- (void)n48SignalEvents;
- (BOOL)n48IOFirstTouch:(N48Texture *)t;
- (n48ia_act)n48IOAlias:(N48Texture *)t need:(BOOL)need write:(BOOL)w;
- (n48ia_act)n48IOAliasShadow:(N48Texture *)t need:(BOOL)need write:(BOOL)w;   // Every texture of one shadow is ONE aliasing object (they share the image memory)
- (BOOL)n48SHFlush:(uintptr_t)key endPass:(void (^)(void))endPass;   // Write a dirty shadow back now (another wrapper of the surface needs the pages)
- (void)n48SHSeed:(struct n48sh_e *)e seed:(uint32_t)seed;
- (void)n48SHBump:(IOSurfaceRef)s;
- (void)n48SHComplete:(BOOL)ok;
- (void)n48SHInRP:(BOOL)v;
- (void)n48SHWrite:(struct n48sh_e *)e need:(BOOL)need;
- (void)n48SHRows:(struct n48sh_e *)e y0:(int32_t)y0 y1:(int32_t)y1;
- (BOOL)n48SHRange:(struct n48sh_e *)e y0:(int32_t *)y0 y1:(int32_t *)y1;
- (uint32_t)n48SHWhy:(struct n48sh_e *)e;   // build 16 (P1): the aliasing decision for this touch
- (N48Texture *)n48IOTex:(uintptr_t)key;
- (void)n48IOUnwrite:(N48Texture *)t;
- (void)n48TwinFlush:(N48Buffer *)b;
- (void)n48UCRelease;
- (void)n48IOWritten:(N48Texture *)t;
- (void)n48LinBufUse:(N48Buffer *)b written:(BOOL)wr;
- (BOOL)n48LinStaleTake:(N48Texture *)t;
- (BOOL)n48LinAny;
- (void)n48CBRead:(N48Texture *)t;   // Stage 0b: t's IOSurface is sampled / loaded by this command buffer
- (void)n48CBSubmit:(uint64_t)tq;    // Stage 0b: call with the submit lock held, right before vkQueueSubmit (after n48DispSeq)
- (void)n48CBDrop;
- (void)n48CBFence:(int)vkr;
- (void)n48DispDraw:(N48Texture *)t bits:(uint32_t)bits rect:(n48df_rect_t)r w:(uint32_t)w h:(uint32_t)h clear:(BOOL)clr src:(N48Texture *)src vp:(MTLViewport)vp sc:(MTLScissorRect)sc;   // native #12 D1: the extent of one draw
- (void)n48DispNote:(N48Texture *)t bits:(uint32_t)bits pso:(N48RenderPipelineState *)p;   // native #12 P1: a write of kind `bits` to t (ignored unless t is a display surface)
- (VkCommandBuffer)vk;
- (void)n48Ser243;   // Takes the fence serial at the first use
- (void)keepRenderPass:(VkRenderPass)rp framebuffer:(VkFramebuffer)fb;
- (BOOL)n48Finish:(NSError **)err;      // vkEndCommandBuffer
- (BOOL)n48DispSeq;
- (void)n48DispDone:(VkResult)r;     // S5.2a: the appended copy ended (r) or never ran; presents on VK_SUCCESS only; idempotent
// Metal 54 BEGIN catchup_api
- (void)n48CatchUp:(N48Texture *)t inst:(int)inst seq:(uint64_t)seq t0:(uint64_t)t0 mask:(uint32_t)mask tries:(uint32_t)tries;
- (N48Texture *)n48CuTex; - (uint64_t)n48CuSeq; - (uint64_t)n48CuT0; - (uint32_t)n48CuMask; - (uint32_t)n48CuTries; - (int)n48CuInst; - (N48CommandQueue *)n48CuQueue;
// Metal 54 END catchup_api
- (VkFence)fence;
- (void)setFence:(VkFence)f;
- (void)n48Retain:(id)o;
- (BOOL)n48ResolveEmbedded:(const N48PB *)pb count:(uint32_t)n state:(N48StageState *)st;
- (void)n48Fail:(NSString *)why;
- (NSError *)n48Error;
- (BOOL)n48Bytes:(const void *)p length:(NSUInteger)n buffer:(N48Buffer * __strong *)ob offset:(NSUInteger *)oo;
- (VkDescriptorSet)n48AllocSet:(VkDescriptorSetLayout)l;
- (BOOL)n48FillSet:(VkDescriptorSet)set bindings:(const N48PB *)pb count:(uint32_t)n state:(const N48StageState *)st stage:(const char *)nm;
- (void)n48WB210Flush;
@end
#define N48B_MAX 32
#define N48B_DELAY_NS 150000ull   // 0.5 ms -> 0.15 ms (Apple's OpenGL layer waits on its own counters, not on -waitUntilCompleted)
@interface N48FenceBox : NSObject { @public VkFence f; }
@end
enum { N48B_FULL, N48B_OTHER, N48B_WAIT, N48B_TIMER, N48B_QUEUE };
// ---- defined in Navi48CommandBuffer.m
@interface N48CommandQueue (N48Shared)   // methods of the class that other parts call
- (id)commandBuffer;
@end
N48_SHARED BOOL n48_ios_touch(N48CommandBuffer *cb, N48Texture *t, BOOL need, BOOL write, void (^endPass)(void));
N48_SHARED void n48_ios_usek(N48CommandBuffer *cb, N48Texture *t, BOOL needContents, BOOL write, uint32_t kind);
N48_SHARED void n48_ios_use(N48CommandBuffer *cb, N48Texture *t, BOOL needContents, BOOL write);

// Metal 54 BEGIN catchup: the display catch-up (n48_catchup.h). A presentable frame that found no free scanout slot was dropped and, when
// it was the last frame drawn, never shown: the screen kept an older frame (window ghosting on the 4K display, 12 Nov 2026). The newest
// dropped frame of each display is remembered and presented by one more command buffer as soon as a slot is free. Metal 55: default
// OFF (13 Nov: the user's complaint was frame RATE, not stale frames, and the attempts only added work to an overloaded present path);
// the file /private/tmp/n48m-catchup turns it on while the process runs (looked at once a second).
#include "n48_catchup.h"
// A presentable frame of display `inst` that wrote surface t got no slot.
#define N48CU_FORCE_NS 100000000ull   /* Metal 238: how long a forced catch-up may keep trying (the switch stays off for everything else) */
// Metal 54 END catchup
// ---- Metal 182 (22 Nov 2026): a SIGNAL-ONLY command buffer may overtake a blocked event wait of its own queue ----
// -encodeWaitForEvent: is emulated on the CPU: the queue's submission thread (Metal's com.Metal.CommandQueueDispatch, one per queue)
// blocks before vkQueueSubmit until the event reaches the value. MoltenVK (Euro Truck Simulator 2 with -rdevice vk) signals a swapchain
// image's acquire semaphore with an ephemeral command buffer that holds nothing but -encodeSignalEvent:, committed on the SAME queue when
// the image becomes available, i.e. possibly AFTER the submission that waits for it. The waiting buffer blocked that queue's thread, the
// signal buffer queued behind it never ran: the game hung on entering the world and died 60 s later (vkWaitForFences -> DEVICE_LOST).
// Rule: when a buffer with no encoder, no wait, no drawable and no surface work is committed, its signals are registered as promises of
// its queue. A blocked wait of that queue that a promise covers (same event, value >= the wanted one) sets the event on the CPU and goes
// on; the signal buffer's own later signal does not move the event back. A wait still blocked after 1 s is logged with the promises seen.
// Off: /private/tmp/n48m-nosigovertake (latched per process).
#define N48SO_MAX 64
// ---- Metal 184 (22 Nov 2026): an event wait whose signal is ALREADY ON THE GPU is left to the GPU ----
// Every command buffer of this process goes to ONE Vulkan queue (N48R.q) in submission order. When the buffer that signals an event to
// a value has been submitted (vkQueueSubmit returned) and a later buffer waits for that value, the wait needs no CPU sleep: the full
// barrier recorded at the wait's place in the waiting buffer orders everything submitted before it (the signalling buffer included)
// before the work that follows. Before this, the queue thread slept until the signalling buffer COMPLETED, so the CPU and the GPU took
// turns: Euro Truck Simulator 2 (MoltenVK semaphores = MTLEvents) spent 69 % of its queue thread in that sleep. Signals of other
// processes are never in this table (their buffers go to their own queue): those waits stay on the CPU. The table holds the signals of
// submitted buffers until the buffer completes. Off: /private/tmp/n48m-nogpuwait (latched per process).
#define N48IF_MAX 256
// ---- defined in Navi48CommandBuffer.m
@interface N48CommandBuffer (N48Shared)   // methods of the class that other parts call
- (id)device;
@end
@interface N48CommandBuffer (Encoders)
- (id)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d;
- (id)blitCommandEncoder;
- (id)computeCommandEncoder;
@end
// ---- defined in Navi48CommandBuffer.m
N48_SHARED BOOL n48_m59_census_responds(Class cls, SEL sel);
N48_SHARED void n48_indirect_entries(void);
N48_SHARED BOOL n48_indirect_buffer(N48CommandBuffer *cb, id buffer, NSUInteger offset, unsigned kind);
N48_SHARED VkPrimitiveTopology n48_topo(MTLPrimitiveType t);
N48_SHARED VkRenderPass n48_mk_rp_c(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch, BOOL *cached);
#define N48_FD_FLAG "/private/tmp/n48m-framedump"
// ---- defined in Navi48CommandBuffer.m
N48_SHARED BOOL n48fd_on(void);
N48_SHARED float n48fd_half(uint16_t h);
N48_SHARED void n48fd_dump_x(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label, const float *crop, BOOL probe);
N48_SHARED void n48fd_dump(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label);
// ---- Metal 167 (21 Nov 2026): pixel probe: which draw paints a region, and from which textures ----
// /private/tmp/n48m-probe holds "x y w h [fragment-prefix|-] [max width]" (fractions of the picture, e.g. "0.42 0.6 0.12 0.3 - 256"). While it
// exists (applications; looked at twice a second; a changed file arms 1600 dumps of at most <max width> pixels, default 256), every draw of a render encoder whose first attachment is at least
// 1280 pixels wide is followed by a dump of that rectangle of attachment 0 (the Vulkan pass is split around it), labelled
// D:<fragment fn>|<vertex fn>:draw=<n>. With a prefix (hex digits of fragment_main_<prefix>...), only draws of matching fragment functions
// are dumped, each with its bound fragment textures (kind t, whole texture, compressed ones decoded). Files as for the frame dump.
#define N48_PB_FLAG "/private/tmp/n48m-probe"
// ---- defined in Navi48CommandBuffer.m
N48_SHARED extern float n48pb_rc[4];
N48_SHARED extern char n48pb_fs[64];
N48_SHARED BOOL n48pb_on(void);
N48_SHARED void n48pb_depthdump(N48CommandBuffer *cb, N48Texture *src, int idx, NSString *label);
N48_SHARED void n48pb_bufdump(N48CommandBuffer *cb, N48Buffer *src, NSUInteger off, char stage, int idx, NSString *label);
// ---- Metal 150 (20 Nov 2026): GPU time of every pass, for finding what makes a frame slow ----
// `touch /private/tmp/n48m-passtime`: the next 7000 passes (render, compute and blit encoders) of every admitted application get a GPU
// timestamp where their commands begin and one where they end (vkCmdWriteTimestamp, written by the GPU when the work before it has left the
// pipeline). When the command buffer has completed, one line per pass goes to /private/var/tmp/n48m-frames/<pid>/passtime.txt:
//   cb=<ptr> ns=<GPU time of the pass> ticks=<raw> start=<raw> <label>
// label: R:<fragment fn>|<vertex fn>:draws=N:WxH, C:<kernel>, B (blit). Touching the file again arms it again. Nothing here runs without
// the file; a device without timestamps logs that once and stays off.
#define N48_PT_FLAG "/private/tmp/n48m-passtime"
enum { N48PT_Q = 16384, N48PT_PASSES = 7000, N48PT_OFF = 0xffffffffu };
// ---- defined in Navi48CommandBuffer.m
N48_SHARED uint32_t n48pt_begin(N48CommandBuffer *cb);
N48_SHARED void n48pt_end(N48CommandBuffer *cb, uint32_t q, NSString *label);
N48_SHARED N48RenderPipelineState *n48amp263_pipeline(N48RenderPipelineState *base, uint32_t count, uint32_t view, uint32_t layer, NSError **error);
@interface N48RenderEncoder : _MTLCommandEncoder {
    NSMapTable *_m3Uses; BOOL _m3Write, _m3Dirty;
    uint8_t _fdLvl[9]; uint16_t _fdSlc[9]; uint32_t _ptq;   // Level and slice of each colour attachment, for the frame dump
    N48CommandBuffer *_cb; BOOL _ended, _inPass, _begun; uint32_t _w, _h, _na; NSString *_lbl;
    BOOL _n48Made;   // The init finished; a refused pass (init returned nil) leaves it NO
    VkRenderPass _rp1; BOOL _rp1c; VkFramebuffer _fb, _fbf; VkClearValue _cvs[9]; VkAttachmentDescription _ads[9];
    VkImageView _views[9]; N48Texture *_tex[9]; VkImageLayout _curLay[9]; BOOL _fetch;   // bundle 10: slot [_na] is the depth/stencil attachment when _nd == 1; 11e-2: _fetch = the current/next pass is the framebuffer-fetch shape
    uint32_t _nd; VkFormat _dsVkFmt; unsigned _encSamples;   // bundle 10: depth/stencil attachment present; its VkFormat (UNDEFINED = none); the pass's sample count (0 until the first attachment, then >= 1)
    id _rtex[8]; uint32_t _slvl[8], _sslice[8], _rlvl[8], _rslice[8]; NSUInteger _sact[8];   // bundle 10: per colour attachment the resolve texture (+ level, slice), its source level / slice and the store action
    N48DSInfo _dsi; uint32_t _sref[2]; float _bias[3];   // bundle 10: the bound MTLDepthStencilState, the stencil reference values (front, back) and depth bias (constant, clamp, slope)
    BOOL _gl92Live, _gl92Draw; unsigned _gl92Raster; VkCullModeFlags _vkCull; float _gl92Width;
    unsigned _m145Raster;   // N48GL_LINE / N48GL_CLAMP of a plain Metal application (see setDepthClipMode:)
    N48RenderPipelineState *_pso; N48StageState _sv, _sf; MTLViewport _vp; MTLScissorRect _sr; float _blend[4]; MTLCullMode _cull; MTLWinding _wind;
    __unsafe_unretained id _devU;   // The device, kept without a reference: -[N48CommandQueue device] + the release at the end of n48PrepareDraw went through the
    // runtime's side table (the device has far more than 255 references: x86_64 keeps only 8 bits inline), ~7 % of Euro Truck Simulator 2's render thread. The device outlives every encoder.
    n48dc_enc _dc; BOOL _dcOn;   // P5b: per-draw redundancy state (_dcOn = the n48m-drawopt switch as latched at device creation)
    n48occ *_occ; VkQueryPool _qp; uint32_t _qbase;   // build 18 (P2): this pass's occlusion bookkeeping (owned by the command buffer), its query pool and the first of its N48OCC_MAXQ reserved query indices
    uint32_t _fbLayers;   // The framebuffer's layer count (renderTargetArrayLength when every attachment could be attached layered, else 1 as before)
    uint64_t _n48sp; uint32_t _n48spn;   // The pass's programmable sample positions (0 = the standard ones)
    NSUInteger _amp263n; BOOL _amp263in; uint32_t _amp263layer[8], _amp263vp[8]; MTLViewport _amp263vps[16]; MTLScissorRect _amp263srs[16]; NSUInteger _amp263nvp, _amp263nsr;   // Amplification count + view mappings, all viewports / scissors
    uint32_t _clrm; NSUInteger _dvc;   // #12 D2: attachments whose load action was Clear and not yet consumed by a presentable draw; vertex/index count of the draw being prepared (diagnostic)
}
- (instancetype)initWithCommandBuffer:(id)cb descriptor:(MTLRenderPassDescriptor *)d;
@end
// ---- defined in Navi48RenderEncoder.m
@interface N48RenderEncoder (N48Shared)   // methods of the class that other parts call
- (void)n48OccEndQuery;
- (void)n48EndPass;
- (void)n48BeginPass;
- (void)setRenderPipelineState:(id)pso;
- (void)setCullMode:(MTLCullMode)m;
- (void)setFrontFacingWinding:(MTLWinding)w;
- (void)setViewport:(MTLViewport)v;
- (void)setScissorRect:(MTLScissorRect)r;
- (void)setTriangleFillMode:(MTLTriangleFillMode)m;
- (void)setDepthClipMode:(NSUInteger)m;
- (void)setDepthBias:(float)a slopeScale:(float)b clamp:(float)c;
- (void)setDepthStencilState:(id)s;
- (void)n48Barrier:(const char *)what;
- (void)setColorStoreAction:(NSUInteger)a atIndex:(NSUInteger)i;
- (void)n48SetBuffer:(id)buf offset:(NSUInteger)off index:(NSUInteger)i frag:(BOOL)f;
- (void)n48SetTexture:(id)t index:(NSUInteger)i frag:(BOOL)f;
- (void)n48SetSampler:(id)s index:(NSUInteger)i frag:(BOOL)f;
- (BOOL)n48PrepareDraw:(VkPrimitiveTopology)topo;
- (void)drawPrimitives:(MTLPrimitiveType)t indirectBuffer:(id)buffer indirectBufferOffset:(NSUInteger)offset;
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off indirectBuffer:(id)buffer indirectBufferOffset:(NSUInteger)offset;
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi;
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)c indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off instanceCount:(NSUInteger)ic baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi;
@end
N48_SHARED extern const void *kN48SinKey;
N48_SHARED extern const void *kN48TG209LinksKey;
N48_SHARED BOOL n48tg209_off(void);
N48_SHARED id n48sin_keep(id pso, MTLComputePipelineDescriptor *d);
N48_SHARED BOOL n48sin_decode(MTLAttributeFormat fmt, const uint8_t *p, char kind, uint32_t out[4]);
N48_SHARED uint32_t n48sin_fmt_bytes(MTLAttributeFormat fmt);
N48_SHARED extern const char n48cl219_key;
N48_SHARED BOOL n48cl219_on(void);
N48_SHARED BOOL n48cl219_mode(MTLComputePipelineDescriptor *d);
@interface N48CLPad219 : NSObject { @public NSString *_n; NSUInteger _i; }
@end
// ---- defined in Navi48ComputeBlit.m
N48_SHARED void n48cl219_mark(id dev, MTLComputePipelineDescriptor *d, id p, void *r);
@interface N48ComputeEncoder : _MTLCommandEncoder { NSMapTable *_m3Uses; BOOL _m3Write, _m3Dirty; N48CommandBuffer *_cb; BOOL _ended; NSString *_lbl; N48ComputePipelineState *_pso; N48StageState _st; uint32_t _ptq;
    MTLStageInputOutputDescriptor *_sin; MTLRegion _sinRegion; BOOL _sinRegionSet, _sinActive;
    uint32_t _tg195[31]; BOOL _tg195Any; N48ComputePipelineState *_tg195User; uint32_t _cl219; }   // Dynamic threadgroup memory; Metal 219: OpenCL buffer shift
- (instancetype)initWithCommandBuffer:(id)cb compute:(int)dummy;
@end
// ---- defined in Navi48ComputeBlit.m
N48_SHARED extern const char n48_m101_descriptor_key;
N48_SHARED N48ComputePipelineState *n48_m104_tg_pipeline(N48ComputePipelineState *base, const uint32_t lengths[31], NSError **error);
N48_SHARED BOOL n48tg195_off(void);

@interface N48BlitEncoder : _MTLCommandEncoder { NSMapTable *_m3Uses; BOOL _m3Write, _m3Dirty; N48CommandBuffer *_cb; BOOL _ended; NSString *_lbl; uint32_t _ptq; }
- (instancetype)initWithCommandBuffer:(id)cb blit:(int)dummy;
@end
// ---- defined in Navi48ComputeBlit.m
N48_SHARED VkBufferImageCopy n48_bic(N48Texture *t, NSUInteger off, NSUInteger bpr, NSUInteger bpi, NSUInteger level, NSUInteger slice, MTLOrigin o, MTLSize sz);

// MTLGPUFamily values: n48_gate.h (N48G_FAMILY_*, n48g_supports_family).

// (C4b) the kernel's real limits (n48_limits.h). Until Metal 42: 4 GiB buffers and a 12 GiB working set, vulkaninfo's heap sizes,
// which the kernel never granted to an application.
#define N48_MAX_BUFFER_LENGTH        n48_max_buffer_len()   /* Metal 264 */
@class N48M4Registry;
@interface N48M4Lease : NSObject {
@public
    N48M4Registry *registry;
    uint64_t value, identity;
    BOOL address;
    // Metal 52 BEGIN lease_sampler: step E. The lease is one of the Metal 3 sampler table.
    BOOL m3smp;
    // Metal 52 END lease_sampler
}
@end
@interface N48M4Registry : NSObject {
    n48m4addr _addresses;
    n48m4id _ids;
    // Metal 52 BEGIN reg_ivar: step E. With the Metal 3 switch samplers are numbered apart from textures: the shader keeps only 11 bits of a
    // sampler's ID and 17 of a texture's.
    n48m4id _m3smp;
    // Metal 52 END reg_ivar
    NSMapTable<NSNumber *, id> *_objects;
}
+ (instancetype)shared;
- (uint64_t)registerObject:(id)object kind:(uint32_t)kind length:(uint64_t)length;
- (void)retire:(N48M4Lease *)lease;
- (N48Buffer *)bufferAtAddress:(uint64_t)address length:(uint64_t)length device:(id)device offset:(uint64_t *)offset;
- (id)objectForID:(uint64_t)value kind:(uint32_t)kind device:(id)device;
- (uint64_t)n48ReserveViews:(NSUInteger)count identities:(void *)identities;
- (BOOL)n48SetView:(N48Texture *)view handle:(uint64_t)handle identity:(uint64_t)identity;
- (void)n48RetireViews:(uint64_t)base count:(NSUInteger)count identities:(void *)identities;
@end
// SDK MTLTexture.h / MTLSampler.h declare this getter. Metal 50 had
// no local gpuResourceID getter/log; the explicit disabled answer here is zero.
@interface N48Texture (Metal51ID)
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0));
@end
@interface N48SamplerState (Metal51ID)
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0));
@end

// Private owner checks protect table bridges from mismatched encoder/CB
// pairs. These inspect only this file's own ivars, never framework-private layout.
@interface N48ComputeEncoder (Metal51Owner)
- (N48CommandBuffer *)n48M4CommandBuffer;
@end
@interface N48RenderEncoder (Metal51Owner)
- (N48CommandBuffer *)n48M4CommandBuffer;
@end
// ---- defined in Navi48Metal4.m
@interface N48M77ICBDraw : NSObject<NSCopying> {
@public uint64_t type; NSUInteger cp,start,count,patchOffset,indexOffset,instances,base,factorOffset,factorStride;
    id patches,indices,factors; MTLSize grid,objectLocal,meshLocal;
}
@end
N48_SHARED id n48m77_save_extra(id);
N48_SHARED void n48m77_restore_extra(id,id);
N48_SHARED void n48m77_replay(id,N48M77ICBDraw *);
N48_SHARED BOOL n48ar_check(id dev,id descriptor,NSUInteger options,NSError **error);
N48_SHARED uint64_t n48_m99_as_id(id);
N48_SHARED id n48_m99_as_lookup(uint64_t,id);
N48_SHARED void n48_m99_as_publish(id,id);
N48_SHARED id n48_m99_instance_descriptor(id,id,NSString **);
N48_SHARED id n48_m99_instance_plan(id,id,BOOL,id,NSString **);
API_AVAILABLE(macos(26.0))
@interface N48M99Instances : MTLInstanceAccelerationStructureDescriptor {
@public id input; N48Buffer *records,*countBuffer; uint64_t recordOffset,countOffset;
    NSUInteger maximum,stride; BOOL indirect,row;
}
@end
N48_SHARED id n48_m100_geometry_plan(id,id,BOOL,id,NSString **);
API_AVAILABLE(macos(26.0))
@interface N48M100Geometry : N48M99Instances {
@public MTLPrimitiveAccelerationStructureDescriptor *geometryDescriptor; NSArray *matrices;
}
@end
N48_SHARED void n48_m102_as_build(id,id,id,id,NSUInteger,id);
N48_SHARED void n48_m102_as_observe(id);
N48_SHARED extern const char n48_m102_plan_key;
API_AVAILABLE(macos(26.0))
@interface N48M102RepairInstances : N48M99Instances {
@public id plan,previous,replacement;
}
@end
N48_SHARED id n48_m102_as_repair_plan(id,id,BOOL,id,NSString **);
N48_SHARED void n48_m102_as_refit(id,id,id,id,id,NSUInteger,NSUInteger,id);
N48_SHARED void n48_m104_as_copy(id,id,BOOL,id,id);
N48_SHARED int n48m99_instance_range(uint64_t offset,uint64_t length,uint64_t count,uint64_t stride);
/* M95: opaque API table IDs. These identify direct M4 table bindings, not BDA
 * pointers that a shader may load from arbitrary argument-buffer memory. */
API_AVAILABLE(macos(26.0))
@interface N48M95FunctionTable : NSObject {
@public id table; BOOL intersection,acceleration; uint64_t token;
}
+ (instancetype)wrap:(id)table intersection:(BOOL)intersection;
+ (instancetype)lookup:(uint64_t)token device:(id)device;
- (MTLResourceID)gpuResourceID;
@end
API_AVAILABLE(macos(26.0))
@interface N48M4ArgumentTable : NSObject <MTL4ArgumentTable> {
    id<MTLDevice> _dev;
    id _tensors[N48M4TABLE_BUFFERS];   // Tensors bound by resource ID (machine-learning encoder)
    NSString *_lbl;
    n48m4table _bindings;
    N48Buffer *_buffers[N48M4TABLE_BUFFERS];
    N48M95FunctionTable *_resources[N48M4TABLE_BUFFERS];
    BOOL _attributeStrides; uint32_t _strideMask; NSUInteger _strides[N48M4TABLE_BUFFERS];
    N48Texture *_textures[N48M4TABLE_TEXTURES];
    N48SamplerState *_samplers[N48M4TABLE_SAMPLERS];
    NSError *_bindingError;
}
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTL4ArgumentTableDescriptor *)desc;
// Deferred encoding freezes bindings at each consuming draw/dispatch.
- (N48M4ArgumentTable *)n48Snapshot;
- (id)n48Tensor:(NSUInteger)index;
- (NSError *)n48Error;
- (BOOL)n48ApplyCompute:(N48ComputeEncoder *)encoder commandBuffer:(N48CommandBuffer *)cb;
- (BOOL)n48ApplyRender:(N48RenderEncoder *)encoder fragment:(BOOL)fragment commandBuffer:(N48CommandBuffer *)cb;
- (BOOL)n48ApplyMesh:(id<MTLRenderCommandEncoder>)encoder object:(BOOL)object commandBuffer:(N48CommandBuffer *)cb;
- (BOOL)n48Stride:(NSUInteger)index value:(NSUInteger *)value;
@end

// The SDK's pending membership and committed ownership are separate.
// RADV allocations already stay resident for their whole lifetime. Residency requests
// therefore change bookkeeping only; endResidency never purges or frees memory.
API_AVAILABLE(macos(26.0))
@interface N48M4ResidencySet : NSObject <MTLResidencySet> {
    id<MTLDevice> _dev;
    NSString *_lbl;
    n48m4res _membership;
    NSMutableArray *_pendingObjects;
    NSArray *_committedObjects;
}
- (instancetype)initWithDevice:(id<MTLDevice>)dev descriptor:(MTLResidencySetDescriptor *)desc;
- (NSArray *)n48CommittedSnapshot;
@end
// ---- defined in Navi48Metal4.m
N48_SHARED id n48_m103_specialize(id,MTLRenderPipelineDescriptor *,id,NSError **);
N48_SHARED NSString *n48_mesh_air(id,NSError **);
N48_SHARED id n48_mesh_function(id,NSString *,NSData *,NSDictionary *,MTLFunctionType);
N48_SHARED extern const char n48_m101_descriptor_key, n48_m101_limits_key, n48_m101_shader_key;
N48_SHARED N48Buffer *n48_m100_select(N48CommandBuffer *cb,N48Buffer *range,NSUInteger index,NSUInteger count,const uint32_t *words,NSUInteger wordCount);
@interface N48ComputeEncoder (N48Shared)   // methods of the class that other parts call
- (void)setComputePipelineState:(id)p;
- (void)setBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i;
- (void)setTexture:(id)t atIndex:(NSUInteger)i;
- (void)setSamplerState:(id)s atIndex:(NSUInteger)i;
- (void)setThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i;
- (void)n48Dispatch:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact;
- (void)dispatchThreadgroups:(MTLSize)g threadsPerThreadgroup:(MTLSize)t;
- (void)dispatchThreads:(MTLSize)g threadsPerThreadgroup:(MTLSize)t;
- (void)n48M100Dispatch:(MTLSize)grid tpt:(MTLSize)tpt exactThreads:(BOOL)exact range:(N48Buffer *)range index:(NSUInteger)index count:(NSUInteger)count;
@end
N48_SHARED N48Buffer *n48_m81_buffer_range(MTL4BufferRange range,id device,uint64_t *offset,uint64_t *length);

// Signatures from this SDK's MTLDevice.h, including non-object queries.
@interface Navi48Device (Metal51)
- (nullable id<MTLResidencySet>) newResidencySetWithDescriptor:(MTLResidencySetDescriptor *)desc error:(NSError *__nullable*)error API_AVAILABLE(macos(15.0), ios(18.0));
- (MTLSizeAndAlign)tensorSizeAndAlignWithDescriptor:(MTLTensorDescriptor *)descriptor API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id <MTLTensor>)newTensorWithDescriptor:(MTLTensorDescriptor *)descriptor error:(__autoreleasing NSError * _Nullable * _Nullable)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)function API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandAllocator>)newCommandAllocator API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandAllocator>)newCommandAllocatorWithDescriptor:(MTL4CommandAllocatorDescriptor *)descriptor error:(NSError**)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandQueue>)newMTL4CommandQueue API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandQueue>)newMTL4CommandQueueWithDescriptor:(MTL4CommandQueueDescriptor *)descriptor error:(__autoreleasing NSError * _Nullable * _Nullable)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CommandBuffer>)newCommandBuffer API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4ArgumentTable>)newArgumentTableWithDescriptor:(MTL4ArgumentTableDescriptor *)descriptor error:(NSError * _Nullable *)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLTextureViewPool>)newTextureViewPoolWithDescriptor:(MTLResourceViewPoolDescriptor *)descriptor error:(NSError * _Nullable *)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4Compiler>)newCompilerWithDescriptor:(MTL4CompilerDescriptor *)descriptor error:(NSError **)error API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4Archive>)newArchiveWithURL:(NSURL *)url error:(NSError **)error API_AVAILABLE(macos(26.0), ios(26.0));
- (id<MTL4PipelineDataSetSerializer>)newPipelineDataSetSerializerWithDescriptor: (MTL4PipelineDataSetSerializerDescriptor *)descriptor API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options placementSparsePageSize:(MTLSparsePageSize)placementSparsePageSize API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTL4CounterHeap>)newCounterHeapWithDescriptor:(MTL4CounterHeapDescriptor *)descriptor error:(NSError *__nullable*)error API_AVAILABLE(macos(26.0), ios(26.0));
- (NSUInteger)sizeOfCounterHeapEntry:(MTL4CounterHeapType)type API_AVAILABLE(macos(26.0), ios(26.0));
- (uint64_t)queryTimestampFrequency API_AVAILABLE(macos(26.0), ios(26.0));
- (nullable id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)function API_AVAILABLE(macos(26.0), ios(26.0));
@end
// Metal 51 END objects

// Metal 56 BEGIN argenc: AIR-backed encoder and narrowly gated framework hook.
#include "n48_argenc.h"
@interface N48ArgumentEncoder : NSObject <MTLArgumentEncoder> {
    id _dev;
    NSData *_airText;
    n48ae_workspace *_workspace;
    n48ae_layout _layout;
    id<MTLBuffer> _target;
    NSUInteger _base;
}
@property (nullable, copy, atomic) NSString *label;
- (instancetype)initWithDevice:(id)device text:(NSData *)text function:(NSString *)name buffer:(NSUInteger)index node:(uint32_t)node;
@end
// The SDK exports _MTLFunction. Functions/libraries are inherited framework
// objects, not local wrappers. Preserve the new-family (+1) ABI on both paths.
typedef id (*n48ae_original_one)(id, SEL, NSUInteger) NS_RETURNS_RETAINED;
typedef id (*n48ae_original_reflection)(id, SEL, NSUInteger, MTLArgument *__autoreleasing *) NS_RETURNS_RETAINED;
// -[_MTLFunction reflectionWithOptions:pipelineLibrary:] asks the device's compiler service, which this device does not have,
// so it answered nil and Apple's OpenCL (GLDComputeProgramRec::buildComputeProgram) saw kernels without arguments
// (CL_KERNEL_NUM_ARGS 0, clSetKernelArg -49, Geekbench OpenCL stopped). For a function of this device the arguments come from the AIR
// metadata (Metal 177 + 218 + 219: by-value = type 22, __local = threadgroup memory, isConstantBuffer).
@interface N48CLFnRefl219 : NSObject { @public NSArray *_a; }
@end
typedef id (*n48cl219_refl_fn)(id, SEL, NSUInteger, id);
