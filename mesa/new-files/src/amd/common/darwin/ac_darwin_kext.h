/*
 * SPDX-License-Identifier: MIT
 *
 * Mesa side of the Navi48 native kext ABI (NATIVE-S1C-ABI.md): the marshaller
 * from DRM_AMDGPU_* commands to the Navi48NativeClient selectors.
 *
 * The transport (IOKit, the in-process mock, or a test double) is a small
 * ops table, so everything in ac_darwin_kext.c is plain C with no IOKit
 * dependency and can be unit-tested against a fake IOConnectCallMethod.
 */
#ifndef AC_DARWIN_KEXT_H
#define AC_DARWIN_KEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "drm-uapi/amdgpu_drm.h"
#include "navi48_native_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Selector numbers, contract section 2. */
enum acd_sel {
   ACD_SEL_HELLO = 0,
   ACD_SEL_QUERY_INFO = 1,
   ACD_SEL_READ_REGS = 2,
   ACD_SEL_BO_CREATE = 3,
   ACD_SEL_BO_FREE = 4,
   ACD_SEL_GEM_VA = 5,
   ACD_SEL_CTX = 6,
   ACD_SEL_SUBMIT = 7,
   ACD_SEL_WAIT_SEQ = 8,
   /* ABI 1.1 (kext 0.0.603) */
   ACD_SEL_SCAN_QUERY = 9,
   ACD_SEL_SCAN_ACQUIRE = 10,
   ACD_SEL_SCAN_REGISTER = 11,
   ACD_SEL_SCAN_PRESENT = 12,
   ACD_SEL_SCAN_STATUS = 13,
   ACD_SEL_SCAN_RELEASE = 14,
   /* ABI 1.9 (kext 0.0.612) */
   ACD_SEL_BO_IMPORT_HOST = 21,
   /* ABI 1.11 (kext 0.0.661, Navi48 M6 Stage 1b): instance 2's scanout */
   ACD_SEL_SCANX_ACQUIRE = 22,
   ACD_SEL_SCANX_REGISTER = 23,
   ACD_SEL_SCANX_PRESENT = 24,
   ACD_SEL_SCANX_STATUS = 25,
   ACD_SEL_SCANX_RELEASE = 26,
};

/* The first ABI minor with selectors 22..26 (the monitor B's scanout, M6 Stage 1b). */
#define ACD_ABI_MINOR_SCANX 11

/* The first ABI minor with BoImportHost (selector 21): RADV's VK_EXT_external_memory_host needs it. */
#define ACD_ABI_MINOR_IMPORT_HOST 9

/* IOReturn values, contract section 1.1 (numeric, so this file needs no IOKit). */
#define ACD_KR_SUCCESS          0x00000000u
#define ACD_KR_BAD_ARGUMENT     0xe00002c2u
#define ACD_KR_NOT_FOUND        0xe00002f0u
#define ACD_KR_UNSUPPORTED      0xe00002c7u
#define ACD_KR_NO_MEMORY        0xe00002bdu
#define ACD_KR_NO_RESOURCES     0xe00002beu
#define ACD_KR_NOT_READY        0xe00002d8u
#define ACD_KR_EXCLUSIVE_ACCESS 0xe00002c5u
#define ACD_KR_NOT_PRIVILEGED   0xe00002c1u
#define ACD_KR_NOT_PERMITTED    0xe00002e2u
#define ACD_KR_TIMEOUT          0xe00002d6u
#define ACD_KR_ABORTED          0xe00002ebu
#define ACD_KR_BUSY             0xe00002d5u /* second ScanoutAcquire */

#define ACD_TIMEOUT_INFINITE    0xffffffffffffffffull /* == AMDGPU_TIMEOUT_INFINITE */
#define ACD_GB_ADDR_CONFIG_GFX1201 0x08200545u
#define ACD_GB_ADDR_CONFIG_REG     0x263eu

struct acd_kext_ops {
   /* IOConnectCallMethod; returns the kern_return_t / IOReturn. */
   int (*call)(void *ctx, uint32_t sel, const uint64_t *scalar_in, uint32_t n_scalar_in,
               const void *struct_in, size_t struct_in_size, uint64_t *scalar_out,
               uint32_t *n_scalar_out, void *struct_out, size_t *struct_out_size);
   /* IOConnectMapMemory64(conn, handle, ...) / IOConnectUnmapMemory64; kern_return_t. */
   int (*map)(void *ctx, uint32_t handle, void **addr, size_t *size);
   int (*unmap)(void *ctx, uint32_t handle, void *addr);
   /* IOServiceClose. */
   void (*close)(void *ctx);
   /* CLOCK_MONOTONIC in ns; NULL = clock_gettime. */
   uint64_t (*now_ns)(void *ctx);
};

struct acd_kext;

/* Takes ownership of ctx (ops->close is called at destroy). */
struct acd_kext *acd_kext_create(const struct acd_kext_ops *ops, void *ctx);
void acd_kext_destroy(struct acd_kext *k);

/* Backend selection: RADV_DARWIN_MOCK=1 gives the in-process mock, otherwise the
 * IOKit transport (IOServiceOpen of Navi48Bringup, type 'N48N'). Logs one clear
 * stderr line and returns -errno on failure. */
int acd_kext_open(struct acd_kext **out);

/* G6 (sandboxed applications): the IOService class the 'N48N' connection is opened on. The default, "Navi48Bringup", is what WindowServer, root tools and
 * command-line programs use. A sandboxed application's profile admits user clients only on a service that conforms to IOAccelerator, so the Metal bundle sets
 * "Navi48Accelerator" (the aux kext's accelerator) for the APP class, before the Vulkan instance is created. Only these two names are accepted (-EINVAL
 * otherwise, and the previous value stays). Process-wide; the setter is not meant to be called while a connection is being opened. */
#define ACD_SERVICE_BRINGUP     "Navi48Bringup"
#define ACD_SERVICE_ACCELERATOR "Navi48Accelerator"
int acd_kext_set_service_class(const char *cls);
const char *acd_kext_service_class(void);
int acd_kext_open_iokit(struct acd_kext **out);      /* ac_darwin_iokit.c */
int acd_mock_open(struct acd_kext **out);            /* ac_darwin_mock.c */

/* Error mapping, contract section 1.1. Logs the "sel %u -> 0x%08x" line for unknown codes. */
int acd_kr_to_errno(uint32_t sel, int kr);

/* Pure helpers (unit-tested). */
uint64_t acd_wait_slice_ns(uint64_t abs_deadline_ns, uint64_t now_ns);
bool acd_wait_expired(uint64_t abs_deadline_ns, uint64_t now_ns);
uint32_t acd_canon_bits_ok(uint64_t va); /* 1 if bits 63..47 are all equal */

struct acd_hello {
   uint32_t abi, build, max_ibs, vmid;
   uint32_t minor; /* ABI minor the kernel reported (0 on a v1.0 kernel) */
};

int acd_kext_hello(struct acd_kext *k, struct acd_hello *out);
int acd_kext_query_info(struct acd_kext *k, struct n48n_info *info);
int acd_kext_read_regs(struct acd_kext *k, uint32_t dword_offset, uint32_t count, uint32_t *vals);

struct acd_bo_created {
   uint32_t handle;
   uint64_t size;
   uint32_t domain; /* placed: 2 GTT / 4 VRAM */
   uint32_t bits;   /* N48N_PLACED_* */
};
int acd_kext_bo_create(struct acd_kext *k, const struct n48n_gem_create_in *in, struct acd_bo_created *out);
int acd_kext_bo_free(struct acd_kext *k, uint32_t handle);

struct acd_bo_imported {
   uint32_t handle;
   uint64_t size;
   uint64_t gpu_va; /* only when the import mapped (this backend never asks: RADV owns the VA space) */
   uint32_t bits;   /* N48N_PLACED_* */
};
/* ABI 1.9, selector 21: import [host, host + size) of THIS process (4 KiB aligned, at most 64 MiB; 256 MiB per client) as a system-memory
 * BO with no GPU VA yet (GemVa MAP maps it). The BO is freed with acd_kext_bo_free. Needs hello.minor >= ACD_ABI_MINOR_IMPORT_HOST. */
int acd_kext_bo_import_host(struct acd_kext *k, void *host, uint64_t size, struct acd_bo_imported *out);
int acd_kext_bo_map(struct acd_kext *k, uint32_t handle, void **addr, size_t *size);
int acd_kext_bo_unmap(struct acd_kext *k, uint32_t handle, void *addr);

/* Marshals a drm_amdgpu_gem_va (timeline/syncobj fields are zeroed on the wire). */
int acd_kext_gem_va(struct acd_kext *k, const struct drm_amdgpu_gem_va *va);
int acd_kext_ctx(struct acd_kext *k, const struct n48n_ctx *in, struct n48n_ctx *out);

/* ---- CS ---- */
struct acd_cs_sync {
   uint32_t handle;
   uint64_t point;
   bool timeline;
};

struct acd_cs_plan {
   uint32_t ctx_id;
   struct n48n_cs_ib *ibs; /* copied verbatim from the IB chunks, in order */
   uint32_t n_ibs;
   bool has_fence;
   uint32_t fence_handle;
   uint32_t fence_offset; /* bytes */
   struct acd_cs_sync *waits;
   uint32_t n_waits;
   struct acd_cs_sync *signals;
   uint32_t n_signals;
};

/* Classifies the chunks (contract 4.2). chunks is the array of pointers to
 * struct drm_amdgpu_cs_chunk (drm_amdgpu_cs_in.chunks). Returns 0 or -EINVAL /
 * -ENOMEM. The plan must be released with acd_cs_plan_fini(). */
int acd_cs_plan_init(struct acd_cs_plan *plan, uint32_t ctx_id, uint32_t bo_list_handle,
                     uint32_t num_chunks, const uint64_t *chunks);
void acd_cs_plan_fini(struct acd_cs_plan *plan);

/* Splits into Submits of <= N48N_MAX_IBS IBs (fence on the last only). Returns
 * the last seqno. */
int acd_kext_submit(struct acd_kext *k, const struct acd_cs_plan *plan, uint64_t *last_seqno);
/* Number of Submit calls a plan of n IBs needs. */
uint32_t acd_cs_split_count(uint32_t n_ibs);

struct acd_wait_status {
   uint64_t retired, emitted;
};
/* One WaitSeq call, relative ns (capped to 2 s here as in the kernel). *busy 0/1. */
int acd_kext_wait_seq(struct acd_kext *k, uint64_t seq, uint64_t rel_ns, bool *busy,
                      struct acd_wait_status *st);
/* Loops WaitSeq in <= 2 s slices to an absolute CLOCK_MONOTONIC deadline
 * (or ACD_TIMEOUT_INFINITE). *busy = 1 when the deadline passed first. */
int acd_kext_wait_deadline(struct acd_kext *k, uint64_t seq, uint64_t abs_deadline_ns, bool *busy);

/* ---- ABI 1.1 scanout (needs hello.minor >= 1) ---- */
int acd_kext_scan_query(struct acd_kext *k, struct n48n_scan_query *q);
int acd_kext_scan_acquire(struct acd_kext *k, uint64_t *console_mc, uint64_t *frame_count);
int acd_kext_scan_register(struct acd_kext *k, const struct n48n_scan_reg *reg, uint32_t *slot, uint64_t *mc);
/* out[0] present id, [1] target frame, [2] VUPDATE count at program */
int acd_kext_scan_present(struct acd_kext *k, uint32_t slot, uint64_t out[3]);
int acd_kext_scan_status(struct acd_kext *k, struct n48n_scan_status *st);
/* out[0] console restore verified, [1] plane MC after */
int acd_kext_scan_release(struct acd_kext *k, uint64_t out[2]);

/* Same-connection bridge: unchanged HDMI selectors22..26 plus typed private DP
 * pause27/frame28 messages. DP calls require their exact shape and named operation;
 * every other selector is -EPERM. Kernel ownership/boot/session checks still apply. */
int acd_kext_call(struct acd_kext *k, uint32_t sel, const uint64_t *sin, uint32_t nsin, const void *stin, size_t stinsz,
                  uint64_t *sout, uint32_t *nsout, void *stout, size_t *stoutsz);

uint64_t acd_kext_now_ns(struct acd_kext *k);

#ifdef __cplusplus
}
#endif

#endif
