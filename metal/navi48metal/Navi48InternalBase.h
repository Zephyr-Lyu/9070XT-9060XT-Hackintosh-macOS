//
//  Navi48InternalBase.h — system and framework headers, the pure decision headers, Metal's private base classes, logging.
//  One of the topic headers of Navi48Internal.h: included from there, in the order listed there, never on its own.
//
#pragma once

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
#import "n48_metacheck.h"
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
#include "n48_tonereuse.h"   // Metal 303
#include "n48_shadow305.h"   // Metal 305
#include "n48_shadow306.h"   // Metal 306
#include "n48_lazy307.h"     // Metal 307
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
#include "n48_texmemo.h"   // Which bound textures a draw need not visit again (host test: test-texmemo.c)
#include "n48_setcache.h"  // Descriptor sets kept across command buffers (host test: test-setcache.c)
#include "n48_drawcache.h" // P5b per-draw redundancy: descriptor-set signatures, last-pipeline caches, render-pass cache (host test: test-drawcache.c)
#include "n48_fbcache.h"   // Lifetime-safe, fence-gated 64-entry VkFramebuffer LRU cache (host test: test-fbcache.c)
#include "n48_computehazard.h" // Write-hazard tracking between the dispatches of a compute encoder (host test: test-computehazard.c)
#include "n48_limits.h"   // (C4b) the working set and buffer limit an application is told (host test: test-limits.c)
// Metal 51 BEGIN include: pure opt-in policy and counter layout.
#include "n48_m4.h"
#include "n48_m4res.h"
#include "n48_m4addr.h"
#include "n48_m4id.h"
#include "n48_m4table.h"
// ---- defined in Navi48Metal4.m
N48_SHARED enum n48m4_status n48_m4_status(void);
N48_SHARED uint64_t n48_m4_buffer_address(id resource);
N48_SHARED uint64_t n48_m81_export_address(id resource,uint64_t address);
N48_SHARED id n48_m81_acceleration_descriptor(id input,id device,NSString **reason);
N48_SHARED NSRecursiveLock *n48_m4_pool_lock(id queue);
// Preserve immutable pipeline inputs for exact adapter compatibility checks.
@class N48RenderPipelineState;
// ---- defined in Navi48Metal4.m
N48_SHARED void n48_m4_note_render_pipeline(N48RenderPipelineState *pipeline, MTLRenderPipelineDescriptor *descriptor);
// ---- defined in Navi48Core.m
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
