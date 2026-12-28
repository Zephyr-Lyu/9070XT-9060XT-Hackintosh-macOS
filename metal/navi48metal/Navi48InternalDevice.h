//
//  Navi48InternalDevice.h — load policy, the RADV device, memory pools, per-draw caches, VRAM shadows, display surfaces in VRAM, the live-import ledger.
//  One of the topic headers of Navi48Internal.h: included from there, in the order listed there, never on its own.
//
#pragma once

// ---------------------------------------------------------------------------------------------------------------
// Load policy (NATIVE-S4-M11 11b, L1-L3). Every Metal-enumerating process loads this bundle; only WindowServer, a root
// tool that opts in with N48M_ALLOW=1, or (GPU-apps G4, kext 0.0.640) a process the KERNEL admits as an allow-listed application (decided by a
// successful N48N open + QueryInfo, never by name; n48_gate.h) may get a device. All test hooks are honoured only with N48M_ALLOW=1 as root.
// Outside WindowServer the safety gates below FAIL CLOSED (a gate that cannot be read declines): see n48_gate.h.
//   /private/tmp/n48m-off              a regular file OWNED BY ROOT (Metal 291; `sudo touch`) -> decline (L1 kill file); outside WindowServer also when the lstat is denied (anything but ENOENT / ENOTDIR)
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
// ---- defined in Navi48Buffer.m
N48_SHARED uint64_t n48_m3_buffer_address(id resource);
// ---- defined in Navi48Core.m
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
// ---- defined in Navi48CoreDevice.m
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
// ---- defined in Navi48CoreDevice.m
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
// ---- defined in Navi48HeapSampler.m
N48_SHARED NSUInteger n48ps_page_bytes(NSInteger p);
N48_SHARED BOOL n48ps_ok(void);
N48_SHARED NSString *n48pst_check(NSUInteger page, unsigned long type, unsigned samples, BOOL isDS, BOOL bc);
N48_SHARED BOOL n48pst_setup(id tex, VkImage img, NSUInteger page, NSUInteger w, NSUInteger h, NSUInteger depth, NSUInteger levels, NSUInteger layers);
N48_SHARED NSUInteger n48pst_first_tail(id tex);
N48_SHARED NSUInteger n48pst_tail_size(id tex);
N48_SHARED BOOL n48pst_is(id tex);
// ---- defined in Navi48CoreDevice.m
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
// ---- defined in Navi48Buffer.m
N48_SHARED uint64_t n48_now(void);
// ---- defined in Navi48CommandBuffer.m
N48_SHARED BOOL n48if_on(void);
// ---- defined in Navi48CoreDevice.m
N48_SHARED BOOL n48_dyncache_on(void);
struct T1_s { n48t_hist spv, shm, gfx, cmp, imp, enc, gpu, wake, qlk, fgap, fgpu; };
N48_SHARED extern struct T1_s T1;
N48_SHARED extern _Atomic uint64_t n48_t1_frames, n48_t1_lastframe, n48_pipes_new;
N48_SHARED void n48_qlock(void);
N48_SHARED BOOL n48_radv_open(NSError **err);
N48_SHARED int n48_find_mem(uint32_t bits, VkMemoryPropertyFlags want);

#include "n48_host_memory.h"
// ---- defined in Navi48CoreDevice.m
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
// ---- defined in Navi48CoreDevice.m
struct N48P_s { BOOL on; pthread_mutex_t mu; n48p_pool p; BOOL reqOK; uint64_t lastTrim, lastSig; unsigned unchanged;
    PFN_vkGetBufferMemoryRequirements2 bmr2; PFN_vkGetImageMemoryRequirements2 imr2; PFN_vkResetDescriptorPool rdp; };
N48_SHARED extern struct N48P_s N48P;
// ---- defined in Navi48CoreImport.m
N48_SHARED BOOL n48_adobe_media_app(void);
// ---- defined in Navi48CoreDevice.m
N48_SHARED VkResult n48_pool_vkalloc(uint32_t mt, uint64_t size, BOOL map, VkDeviceMemory *mem, uint8_t **mp);
N48_SHARED VkResult n48_mem_alloc(uint32_t mt, VkMemoryRequirements mr, BOOL map, BOOL zero, VkBuffer b, VkImage i, N48Mem *m);
N48_SHARED void n48_mem_free(N48Mem *m);
N48_SHARED uint64_t n48_fence_open(void);
N48_SHARED void n48_fence_close(uint64_t s);
N48_SHARED void n48_fence_timeout(uint64_t s);
N48_SHARED VkResult n48_fence_take(VkFence *out);
N48_SHARED void n48_fence_give(VkFence f);
N48_SHARED void n48_pool_fence_snap(uint64_t *submitted, uint64_t *completed);
N48_SHARED VkFramebuffer n48_fb_get(VkRenderPass rp, BOOL rpCached, uint32_t w, uint32_t h, uint32_t layers, uint32_t natt, const VkImageView *views, const uint64_t *uids, BOOL *cached, VkResult *errOut);
N48_SHARED void n48_fb_evict_tex(uint64_t uid);
N48_SHARED void n48_fb_drain(void);
N48_SHARED void n48_fence_timeout(uint64_t s);
N48_SHARED BOOL n48_dp_give(VkDescriptorPool dp);
// n48_setcache.h: descriptor sets kept across command buffers. X-Plane only (n48sc_app); /private/tmp/n48m-nosetcache at device creation switches it off.
struct N48KS_s {
    BOOL on;             // Fixed at device creation: the pipelines are made with moving buffer slots
    _Atomic int dead;    // A command buffer timed out, so no pool of the cache may be handed out again: the cache stays off
    pthread_mutex_t mu; n48sc c;
    _Atomic uint64_t found, built, other, turns, poolsMade, poolsHeld;
};
N48_SHARED extern struct N48KS_s N48KS;
N48_SHARED void n48ks_latch(void);
N48_SHARED VkDescriptorPool n48_set_pool(VkResult *r);   // A pool of the one shape every command buffer and the cache use (they share the free list)
N48_SHARED VkDescriptorSet n48ks_find(const n48sc_key *k);
N48_SHARED VkDescriptorSet n48ks_new(VkDescriptorSetLayout l, uint64_t *gen);
N48_SHARED void n48ks_keep(const n48sc_key *k, uint64_t gen, VkDescriptorSet s);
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
// ---- defined in Navi48CoreDevice.m
struct N48DO_s {
    BOOL layerWrite; _Atomic uint64_t layerViews;   // -[N48Texture n48StorageView]
    BOOL on, glDynamic, glBlit, glCompute, glBindings, glIndexGuard, glIndexFast, glDrawFast;
    BOOL glIndexBatch, glRefs, glRecord;
    BOOL glStage, glPacked, glBorrow, glPreprocess;
    BOOL texMemo; _Atomic uint64_t texSkipped, texVisited;   // n48_texmemo.h
    BOOL plainDraw;   // A draw skips the steps that do nothing for a plain pipeline (N48PsoInfo). X-Plane only; /private/tmp/n48m-noplaindraw at device creation disables
    PFN_vkCmdUpdateBuffer glUpload;
    PFN_vkCmdPushDescriptorSetKHR glPush;
    pthread_mutex_t mu; n48dc_rpcache *rp;
    _Atomic uint64_t draws, setsReused, setsAlloc, offsetRebinds, pipesSkipped, pipesBound, pcHits, rpHits, rpCreated, rpUncached;
    _Atomic uint64_t glBlitHits, glBlitMisses;
    _Atomic uint64_t indexPushed, indexFallback, indexBarriers, indexMerged;
    _Atomic uint64_t indexFast, indexRebindsSkipped;
    _Atomic uint64_t indexBatched, indexSaved;
    _Atomic uint64_t combinedBinds;
    _Atomic uint64_t stageHits, stageClean, packedDraws, packedSlots, prepScans, busyBuffers;
    _Atomic uint64_t uploadWrites, uploadRegions, uploadJoined, uploadAlone, uploadFallback;
    _Atomic uint64_t glResourceWaits, glResourceWaitNS, glSubmitWaits, glSubmitWaitNS;
    uint64_t lastSig;
};
N48_SHARED extern struct N48DO_s N48DO;
N48_SHARED extern _Atomic int n48_dw_logged;
#define N48_IMPCACHE_KILL_FILE "/private/tmp/n48m-noimpcache"   // build 16 (F2): the cache is ON by default; this file switches it OFF (latched once per process). The old presence file n48m-impcache is no longer read.
// ---- defined in Navi48CoreImport.m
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
// ---- defined in Navi48CoreImport.m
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
#define N48SH_MIN_BYTES (4ull << 20)
// (Photoshop lag on the 4K) in WindowServer (1) a surface is opted out only when its pages changed on MOST of its touches (>= 3 uploads
// and uploads * 2 > touches in the 10 s window), for 30 s at most: Photoshop's maximized window (6016x3210, 77 MB) changed 3 times at start-up, was opted out
// for 10 min, and every composite (about 110 a second, macOS 26 redraws the whole window for its glass rim) read 77 MB over PCIe (2 ms a pass); its seed was
// equal on almost every touch. (2) The shadow starts at 4 MiB (kernel 0.1.131 accepts it): a 1080p window (8 MB) is drawn from VRAM too.
// Off: /private/tmp/n48m-nows273 (looked at once a second; the rules of Metal 272 come back for new textures).
#define N48W273_MIN_BYTES (4ull << 20)
// ---- defined in Navi48CoreImport.m
N48_SHARED void n48p274_pace(int inst);
N48_SHARED uint64_t n48sh_minb(void);
#define N48SH_IDLE_NS   2000000000ull
typedef int (*n48sh_call_t)(VkDevice, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
typedef int (*n48sh_boh_t)(VkDevice, VkDeviceMemory, uint32_t *);
typedef struct n48sh_e { struct n48sh_e *next; uint32_t sid, w, h, bpr, pf, bo, rid, ups; _Atomic uint32_t knownSeed, holders, wgen; _Atomic int knownValid; _Atomic uint64_t checkNs; int refs, created; uint64_t alloc, relNs, relStamp; VkDeviceMemory mem; VkBuffer buf; IOSurfaceRef owner; int disp, dirty; uint64_t wbNs; uint64_t token; int split; } n48sh_e;   // Disp / dirty / wbNs
// ---- defined in Navi48CoreImport.m
// Metal 289: tok = the kernel wants a token for every bind (kernel 0.1.164, n48_shadowtoken.h); 0 = an older kernel, the 7-word call as before.
// n48sh_e.token = the token of the record the entry is bound to; split = the surface now carries ANOTHER token (two processes created a record at
// the same moment, or the surface was re-shadowed): new textures of the surface bind again instead of reusing this entry.
struct N48SH_s { int latched, on, test, ws, memType, tok; n48sh_call_t call; n48sh_boh_t boh; pthread_mutex_t mu; n48sh_e *list; uint64_t killAt; int killed;
    _Atomic uint64_t early, created, attached, none, refused, failed, uploads, skips, reuploads, writebacks, partwb, bumps, invalid, live, wbUntracked, wbClear, wbNoEntry, wbDrawFull; };
N48_SHARED extern struct N48SH_s N48SH;
N48_SHARED void n48sh_latch(void);
// Per-surface usefulness (this process): a shadow only pays when the surface is written whole by the GPU and read by the GPU. A surface whose touches keep finding
// the pages changed (CPU-written: every change = a full upload) or whose GPU writes keep loading the old contents (small damaged updates: every buffer = a full
// write-back) is OPTED OUT for 30 s: new textures of it use the pages as before (textures already bound keep their shadow until they die).
// Rule (n48sh_note, per 10 s window): Metal 136: >= 3 uploads from changed pages (any touch count); the load+write rule is unused (partial = 0).
typedef struct { uint32_t sid, touches, uploads, partials, outs; uint64_t alloc, winNs, outUntil; } n48shs_t;
// ---- defined in Navi48CoreImport.m
N48_SHARED void n48sh_note(uint32_t sid, uint64_t alloc, int upload, int partial);
N48_SHARED void n48so305_pages(IOSurfaceRef s, uint8_t why);   // Metal 305: counts the big surfaces WindowServer reads from system memory (log only)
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
#include "n48_hdr302.h"
N48_SHARED void n48lz307_wrote(n48sh_e *e, uint64_t bytes);   // Metal 307: counts WindowServer's copies back to system memory, by surface name
N48_SHARED int n48s_hdr302(IOSurfaceRef s, unsigned bpp);   // Metal 302: 2 / 3 = an HDR working surface of WindowServer (n48sh_get's disp), 0 = not one
// ---- defined in Navi48CoreImport.m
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
// ---- defined in Navi48CoreImport.m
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
// ---- defined in Navi48CoreImport.m
N48_SHARED BOOL n48pw_writer_on(void);
N48_SHARED void n48pw_add(IOSurfaceRef s, int d);
N48_SHARED BOOL n48rw_active(void);
N48_SHARED void n48rw_poll_tick(void);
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
// ---- defined in Navi48CoreImport.m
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
N48_SHARED BOOL n48os_async_tex(NSUInteger bytes);   // Metal 301: WindowServer's small texture uploads too
N48_SHARED BOOL n48_oneshot_x(NSError **err, id keep, BOOL async, void (^rec)(VkCommandBuffer cmd));
N48_SHARED BOOL n48_oneshot(NSError **err, void (^rec)(VkCommandBuffer cmd));
// ---- defined in Navi48Core.m
N48_SHARED extern struct n48dl N48DL;   // under N48S.mu
N48_SHARED int n48_stderr_mute(void);
N48_SHARED void n48_stderr_unmute(int saved);
N48_SHARED kern_return_t n48_nub_entry(io_registry_entry_t port, io_registry_entry_t *nub);
// ---- defined in Navi48CoreImport.m
N48_SHARED void n48_imp_latch(void);
N48_SHARED void n48_imp_tick(void);
N48_SHARED void n48sh_tick(unsigned tick);
N48_SHARED void n48sh_ref(n48sh_e *e);      // one more user of the entry (given back with n48sh_put)
// ---- defined in Navi48ComputeBlit.m
N48_SHARED BOOL n48r303_on(void);           // Metal 303 (n48_tonereuse.h): WindowServer only
N48_SHARED void n48r303_tick(void);         // lets the last tone-mapped picture go when no HDR video plays
N48_SHARED extern _Atomic uint64_t n48r303_upSkipped;
N48_SHARED void n48_imp_report(unsigned tick);
N48_SHARED void n48_led_report(unsigned tick);
