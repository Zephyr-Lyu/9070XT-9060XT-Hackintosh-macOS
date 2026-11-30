/*
 * SPDX-License-Identifier: MIT
 *
 * Marshaller between the DRM_AMDGPU_* commands RADV issues and the selectors
 * of the kext's Navi48NativeClient.  Contract: NATIVE-S1C-ABI.md (binding).
 */

#include "ac_darwin_kext.h"
#include "Navi48DpPause.h"
#include "Navi48DpFrame.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ---- the mirrored structs must be layout-identical to their drm twins (D2) ---- */
_Static_assert(sizeof(struct n48n_gem_create_in) == 32, "gem_create_in size");
_Static_assert(sizeof(struct n48n_gem_create_in) == sizeof(struct drm_amdgpu_gem_create_in), "gem_create_in twin");
_Static_assert(sizeof(struct n48n_gem_va) == 64, "gem_va size");
_Static_assert(sizeof(struct n48n_gem_va) == sizeof(struct drm_amdgpu_gem_va), "gem_va twin");
_Static_assert(offsetof(struct n48n_gem_va, handle) == offsetof(struct drm_amdgpu_gem_va, handle), "va.handle");
_Static_assert(offsetof(struct n48n_gem_va, operation) == offsetof(struct drm_amdgpu_gem_va, operation), "va.op");
_Static_assert(offsetof(struct n48n_gem_va, flags) == offsetof(struct drm_amdgpu_gem_va, flags), "va.flags");
_Static_assert(offsetof(struct n48n_gem_va, va_address) == offsetof(struct drm_amdgpu_gem_va, va_address), "va.addr");
_Static_assert(offsetof(struct n48n_gem_va, offset_in_bo) == offsetof(struct drm_amdgpu_gem_va, offset_in_bo), "va.off");
_Static_assert(offsetof(struct n48n_gem_va, map_size) == offsetof(struct drm_amdgpu_gem_va, map_size), "va.size");
_Static_assert(offsetof(struct n48n_gem_va, vm_timeline_point) == offsetof(struct drm_amdgpu_gem_va, vm_timeline_point), "va.tp");
_Static_assert(offsetof(struct n48n_gem_va, vm_timeline_syncobj_out) ==
                  offsetof(struct drm_amdgpu_gem_va, vm_timeline_syncobj_out), "va.tso");
_Static_assert(offsetof(struct n48n_gem_va, num_syncobj_handles) ==
                  offsetof(struct drm_amdgpu_gem_va, num_syncobj_handles), "va.nsh");
_Static_assert(offsetof(struct n48n_gem_va, input_fence_syncobj_handles) ==
                  offsetof(struct drm_amdgpu_gem_va, input_fence_syncobj_handles), "va.ifsh");
_Static_assert(sizeof(struct n48n_ctx) == 16, "ctx size");
_Static_assert(sizeof(struct n48n_ctx) == sizeof(union drm_amdgpu_ctx), "ctx twin");
_Static_assert(sizeof(struct n48n_cs_ib) == 32, "cs_ib size");
_Static_assert(sizeof(struct n48n_cs_ib) == sizeof(struct drm_amdgpu_cs_chunk_ib), "cs_ib twin");
_Static_assert(offsetof(struct n48n_cs_ib, flags) == offsetof(struct drm_amdgpu_cs_chunk_ib, flags), "ib.flags");
_Static_assert(offsetof(struct n48n_cs_ib, va_start) == offsetof(struct drm_amdgpu_cs_chunk_ib, va_start), "ib.va");
_Static_assert(offsetof(struct n48n_cs_ib, ib_bytes) == offsetof(struct drm_amdgpu_cs_chunk_ib, ib_bytes), "ib.bytes");
_Static_assert(offsetof(struct n48n_cs_ib, ip_type) == offsetof(struct drm_amdgpu_cs_chunk_ib, ip_type), "ib.ip");
_Static_assert(offsetof(struct n48n_cs_ib, ring) == offsetof(struct drm_amdgpu_cs_chunk_ib, ring), "ib.ring");
_Static_assert(sizeof(struct n48n_cs_in) == 32, "cs_in size");
_Static_assert(sizeof(struct n48n_info) == 192, "info size");
_Static_assert(ACD_SEL_SCAN_QUERY == N48N_SEL_SCAN_QUERY && ACD_SEL_SCAN_ACQUIRE == N48N_SEL_SCAN_ACQUIRE &&
               ACD_SEL_SCAN_REGISTER == N48N_SEL_SCAN_REGISTER && ACD_SEL_SCAN_PRESENT == N48N_SEL_SCAN_PRESENT &&
               ACD_SEL_SCAN_STATUS == N48N_SEL_SCAN_STATUS && ACD_SEL_SCAN_RELEASE == N48N_SEL_SCAN_RELEASE,
               "scanout selector numbers");

/* my selector enum must equal the header's */
_Static_assert(ACD_SEL_HELLO == N48N_SEL_HELLO && ACD_SEL_QUERY_INFO == N48N_SEL_QUERYINFO &&
               ACD_SEL_READ_REGS == N48N_SEL_READREGS && ACD_SEL_BO_CREATE == N48N_SEL_BOCREATE &&
               ACD_SEL_BO_FREE == N48N_SEL_BOFREE && ACD_SEL_GEM_VA == N48N_SEL_GEMVA &&
               ACD_SEL_CTX == N48N_SEL_CTX && ACD_SEL_SUBMIT == N48N_SEL_SUBMIT &&
               ACD_SEL_WAIT_SEQ == N48N_SEL_WAITSEQ, "selector numbers");
/* the drm values the kernel interprets equal amdgpu_drm.h's */
_Static_assert(N48N_VA_OP_MAP == AMDGPU_VA_OP_MAP && N48N_VA_OP_UNMAP == AMDGPU_VA_OP_UNMAP &&
               N48N_VM_PAGE_EXECUTABLE == AMDGPU_VM_PAGE_EXECUTABLE && N48N_VM_MTYPE_UC == AMDGPU_VM_MTYPE_UC &&
               N48N_VM_PAGE_PRT == AMDGPU_VM_PAGE_PRT, "va values");
_Static_assert(N48N_CTX_OP_ALLOC == AMDGPU_CTX_OP_ALLOC_CTX && N48N_CTX_OP_FREE == AMDGPU_CTX_OP_FREE_CTX &&
               N48N_CTX_OP_QUERY_STATE2 == AMDGPU_CTX_OP_QUERY_STATE2, "ctx ops");
_Static_assert(N48N_IB_FLAG_CE == AMDGPU_IB_FLAG_CE && N48N_IB_FLAG_PREAMBLE == AMDGPU_IB_FLAG_PREAMBLE &&
               N48N_IB_FLAG_TC_WB_NOT_INVALIDATE == AMDGPU_IB_FLAG_TC_WB_NOT_INVALIDATE &&
               N48N_IB_FLAG_EMIT_MEM_SYNC == AMDGPU_IB_FLAG_EMIT_MEM_SYNC &&
               N48N_IB_FLAG_SECURE == AMDGPU_IB_FLAGS_SECURE, "ib flags");
_Static_assert(N48N_GEM_DOMAIN_GTT == AMDGPU_GEM_DOMAIN_GTT && N48N_GEM_DOMAIN_VRAM == AMDGPU_GEM_DOMAIN_VRAM &&
               N48N_GEM_NO_CPU_ACCESS == AMDGPU_GEM_CREATE_NO_CPU_ACCESS &&
               N48N_GEM_CP_MQD_GFX9 == AMDGPU_GEM_CREATE_CP_MQD_GFX9 &&
               N48N_GEM_ENCRYPTED == AMDGPU_GEM_CREATE_ENCRYPTED &&
               N48N_GEM_PREEMPTIBLE == AMDGPU_GEM_CREATE_PREEMPTIBLE, "gem values");

struct acd_kext {
   struct acd_kext_ops ops;
   void *ctx;
};

/* G6: the service class of the N48N open. A pointer to one of the two string literals below (never to the caller's buffer). */
static const char *volatile acd_service_class = ACD_SERVICE_BRINGUP;

int
acd_kext_set_service_class(const char *cls)
{
   if (!cls)
      return -EINVAL;
   if (!strcmp(cls, ACD_SERVICE_BRINGUP))
      acd_service_class = ACD_SERVICE_BRINGUP;
   else if (!strcmp(cls, ACD_SERVICE_ACCELERATOR))
      acd_service_class = ACD_SERVICE_ACCELERATOR;
   else
      return -EINVAL;
   return 0;
}

const char *
acd_kext_service_class(void)
{
   return acd_service_class;
}

struct acd_kext *
acd_kext_create(const struct acd_kext_ops *ops, void *ctx)
{
   struct acd_kext *k = calloc(1, sizeof(*k));
   if (!k) {
      if (ops->close)
         ops->close(ctx);
      return NULL;
   }
   k->ops = *ops;
   k->ctx = ctx;
   return k;
}

void
acd_kext_destroy(struct acd_kext *k)
{
   if (!k)
      return;
   if (k->ops.close)
      k->ops.close(k->ctx);
   free(k);
}

int
acd_kext_open(struct acd_kext **out)
{
   const char *mock = getenv("RADV_DARWIN_MOCK");
   if (mock && mock[0] == '1')
      return acd_mock_open(out);
   return acd_kext_open_iokit(out);
}

uint64_t
acd_kext_now_ns(struct acd_kext *k)
{
   if (k->ops.now_ns)
      return k->ops.now_ns(k->ctx);
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* Contract 1.1. */
int
acd_kr_to_errno(uint32_t sel, int kr_signed)
{
   const uint32_t kr = (uint32_t)kr_signed;
   switch (kr) {
   case ACD_KR_SUCCESS:
      return 0;
   case ACD_KR_BAD_ARGUMENT:
      return -EINVAL;
   case ACD_KR_NOT_FOUND:
      return -ENOENT;
   case ACD_KR_UNSUPPORTED:
      return sel == ACD_SEL_HELLO ? -ENODEV : -EINVAL;
   case ACD_KR_NO_MEMORY:
   case ACD_KR_NO_RESOURCES:
      return -ENOMEM;
   case ACD_KR_NOT_READY:
      return -ENODEV;
   case ACD_KR_EXCLUSIVE_ACCESS:
      return -EBUSY;
   case ACD_KR_NOT_PRIVILEGED:
   case ACD_KR_NOT_PERMITTED:
      return -EACCES;
   case ACD_KR_TIMEOUT:
      return -ETIME; /* RADV: DEVICE_LOST (the call that detected the hang) */
   case ACD_KR_ABORTED:
      return -ECANCELED; /* RADV: DEVICE_LOST (every later GPU call) */
   case ACD_KR_BUSY:
      return -EBUSY;
   default:
      break;
   }
   /* any mach/IPC error (kext gone): MACH_SEND_INVALID_DEST 0x10000003 and friends,
    * MACH_SEND_* 0x1000xxxx, MACH_RCV_* 0x1000{4,5}xxx, MIG_SERVER_DIED -300 */
   if ((kr & 0xffff0000u) == 0x10000000u || kr == 0xfffffed4u)
      return -ENODEV;
   fprintf(stderr, "radv-darwin: sel %u -> 0x%08x\n", sel, kr);
   return -EIO;
}

static inline void
acd_sfence(void)
{
#if defined(__x86_64__) || defined(__i386__)
   __builtin_ia32_sfence();
#else
   __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

static bool
trace_enabled(void)
{
   static int t = -1;
   if (t < 0) {
      const char *v = getenv("RADV_DARWIN_TRACE");
      t = v && v[0] == '1';
   }
   return t;
}

static int
kcall(struct acd_kext *k, uint32_t sel, const uint64_t *sin, uint32_t nsin, const void *stin,
      size_t stinsz, uint64_t *sout, uint32_t *nsout, void *stout, size_t *stoutsz)
{
   int kr = k->ops.call(k->ctx, sel, sin, nsin, stin, stinsz, sout, nsout, stout, stoutsz);
   const int r = acd_kr_to_errno(sel, kr);
   if (trace_enabled())
      fprintf(stderr, "radv-darwin: trace sel %u nsin %u stin %zu -> IOReturn 0x%08x errno %d\n", sel, nsin, stinsz,
              (unsigned)kr, r);
   return r;
}

/* ---- pure helpers ---- */

uint32_t
acd_canon_bits_ok(uint64_t va)
{
   uint64_t top = va >> 47; /* bits 63..47, 17 bits */
   return top == 0 || top == 0x1ffffull;
}

bool
acd_wait_expired(uint64_t abs_deadline_ns, uint64_t now_ns)
{
   return abs_deadline_ns != ACD_TIMEOUT_INFINITE && now_ns >= abs_deadline_ns;
}

/* Relative ns for the next WaitSeq call, clamped to [0, 2 s]. */
uint64_t
acd_wait_slice_ns(uint64_t abs_deadline_ns, uint64_t now_ns)
{
   if (abs_deadline_ns == ACD_TIMEOUT_INFINITE)
      return N48N_WAIT_CAP_NS;
   if (now_ns >= abs_deadline_ns)
      return 0;
   uint64_t rem = abs_deadline_ns - now_ns;
   return rem > N48N_WAIT_CAP_NS ? N48N_WAIT_CAP_NS : rem;
}

uint32_t
acd_cs_split_count(uint32_t n_ibs)
{
   return (n_ibs + N48N_MAX_IBS - 1) / N48N_MAX_IBS;
}

/* ---- selectors ---- */

int
acd_kext_hello(struct acd_kext *k, struct acd_hello *out)
{
   /* First ask for the minor (ABI 1.1, flags bit 8); a v1.0 kernel refuses unknown flags with
    * BadArgument, which is the probe: retry plain. */
   for (int with_minor = 1; with_minor >= 0; with_minor--) {
      const uint64_t sin[2] = {N48N_ABI_VERSION, with_minor ? N48N_HELLO_F_MINOR : 0};
      uint64_t sout[4] = {0};
      uint32_t nout = 4;
      int r = kcall(k, ACD_SEL_HELLO, sin, 2, NULL, 0, sout, &nout, NULL, NULL);
      if (r == -EINVAL && with_minor)
         continue;
      if (r)
         return r;
      if (nout != 4)
         return -EIO;
      out->abi = (uint32_t)(sout[0] & 0xffff);
      out->minor = with_minor ? (uint32_t)(sout[0] >> 16) : 0;
      out->build = (uint32_t)sout[1];
      out->max_ibs = (uint32_t)sout[2];
      out->vmid = (uint32_t)sout[3];
      return 0;
   }
   return -EINVAL;
}

int
acd_kext_query_info(struct acd_kext *k, struct n48n_info *info)
{
   size_t sz = sizeof(*info);
   memset(info, 0, sizeof(*info));
   int r = kcall(k, ACD_SEL_QUERY_INFO, NULL, 0, NULL, 0, NULL, NULL, info, &sz);
   if (r)
      return r;
   return sz == sizeof(*info) ? 0 : -EIO;
}

int
acd_kext_read_regs(struct acd_kext *k, uint32_t dword_offset, uint32_t count, uint32_t *vals)
{
   if (count < 1 || count > 16)
      return -EINVAL;
   const uint64_t sin[3] = {dword_offset, count, 0xFFFFFFFFull};
   size_t sz = count * sizeof(uint32_t);
   int r = kcall(k, ACD_SEL_READ_REGS, sin, 3, NULL, 0, NULL, NULL, vals, &sz);
   if (r)
      return r;
   return sz == count * sizeof(uint32_t) ? 0 : -EIO;
}

int
acd_kext_bo_create(struct acd_kext *k, const struct n48n_gem_create_in *in, struct acd_bo_created *out)
{
   uint64_t sout[4] = {0};
   uint32_t nout = 4;
   int r = kcall(k, ACD_SEL_BO_CREATE, NULL, 0, in, sizeof(*in), sout, &nout, NULL, NULL);
   if (r)
      return r;
   if (nout != 4 || sout[0] == 0 || sout[0] >= N48N_MAX_BOS)
      return -EIO;
   out->handle = (uint32_t)sout[0];
   out->size = sout[1];
   out->domain = (uint32_t)sout[2];
   out->bits = (uint32_t)sout[3];
   return 0;
}

int
acd_kext_bo_free(struct acd_kext *k, uint32_t handle)
{
   const uint64_t sin[1] = {handle};
   acd_sfence();
   return kcall(k, ACD_SEL_BO_FREE, sin, 1, NULL, 0, NULL, NULL, NULL, NULL);
}

int
acd_kext_bo_import_host(struct acd_kext *k, void *host, uint64_t size, struct acd_bo_imported *out)
{
   /* [0] host va [1] size [2] flags 0 [3] GPU VA 0: no map at import (GemVa MAP does it, at the VA RADV's manager chose) */
   const uint64_t sin[4] = {(uint64_t)(uintptr_t)host, size, 0, 0};
   uint64_t sout[4] = {0};
   uint32_t nout = 4;
   acd_sfence();
   int r = kcall(k, ACD_SEL_BO_IMPORT_HOST, sin, 4, NULL, 0, sout, &nout, NULL, NULL);
   if (r)
      return r;
   if (nout != 4 || sout[0] == 0 || sout[0] >= N48N_MAX_BOS)
      return -EIO;
   out->handle = (uint32_t)sout[0];
   out->size = sout[1];
   out->gpu_va = sout[2];
   out->bits = (uint32_t)sout[3];
   return 0;
}

int
acd_kext_bo_map(struct acd_kext *k, uint32_t handle, void **addr, size_t *size)
{
   int kr = k->ops.map(k->ctx, handle, addr, size);
   /* the map path is not a selector: use sel 0xffffffff in the unknown-code log line */
   return acd_kr_to_errno(0xffffffffu, kr);
}

int
acd_kext_bo_unmap(struct acd_kext *k, uint32_t handle, void *addr)
{
   int kr = k->ops.unmap(k->ctx, handle, addr);
   return acd_kr_to_errno(0xffffffffu, kr);
}

int
acd_kext_gem_va(struct acd_kext *k, const struct drm_amdgpu_gem_va *va)
{
   struct n48n_gem_va w;
   memset(&w, 0, sizeof(w));
   w.handle = va->handle;
   w.operation = va->operation;
   w.flags = va->flags;
   w.va_address = va->va_address;
   w.offset_in_bo = va->offset_in_bo;
   w.map_size = va->map_size;
   /* vm_timeline_*, num_syncobj_handles and the input-fence pointer stay 0: Mesa
    * consumes them (MAP is synchronous). */
   acd_sfence();
   return kcall(k, ACD_SEL_GEM_VA, NULL, 0, &w, sizeof(w), NULL, NULL, NULL, NULL);
}

int
acd_kext_ctx(struct acd_kext *k, const struct n48n_ctx *in, struct n48n_ctx *out)
{
   size_t sz = sizeof(*out);
   memset(out, 0, sizeof(*out));
   int r = kcall(k, ACD_SEL_CTX, NULL, 0, in, sizeof(*in), NULL, NULL, out, &sz);
   if (r)
      return r;
   return sz == sizeof(*out) ? 0 : -EIO;
}

/* ---- CS ---- */

void
acd_cs_plan_fini(struct acd_cs_plan *plan)
{
   free(plan->ibs);
   free(plan->waits);
   free(plan->signals);
   memset(plan, 0, sizeof(*plan));
}

static int
plan_add_sync(struct acd_cs_sync **arr, uint32_t *n, uint32_t extra, const struct acd_cs_sync *items)
{
   struct acd_cs_sync *t = realloc(*arr, (*n + extra) * sizeof(**arr));
   if (!t)
      return -ENOMEM;
   *arr = t;
   memcpy(t + *n, items, extra * sizeof(*items));
   *n += extra;
   return 0;
}

static int
plan_parse_syncobj(struct acd_cs_sync **arr, uint32_t *n, const struct drm_amdgpu_cs_chunk *c, bool timeline)
{
   const size_t esz = timeline ? sizeof(struct drm_amdgpu_cs_chunk_syncobj) : sizeof(struct drm_amdgpu_cs_chunk_sem);
   const size_t bytes = (size_t)c->length_dw * 4;
   if (bytes % esz)
      return -EINVAL;
   const uint32_t count = (uint32_t)(bytes / esz);
   for (uint32_t i = 0; i < count; i++) {
      struct acd_cs_sync s;
      if (timeline) {
         const struct drm_amdgpu_cs_chunk_syncobj *e =
            (const struct drm_amdgpu_cs_chunk_syncobj *)(uintptr_t)c->chunk_data + i;
         s = (struct acd_cs_sync){.handle = e->handle, .point = e->point, .timeline = true};
      } else {
         const struct drm_amdgpu_cs_chunk_sem *e = (const struct drm_amdgpu_cs_chunk_sem *)(uintptr_t)c->chunk_data + i;
         s = (struct acd_cs_sync){.handle = e->handle, .point = 0, .timeline = false};
      }
      int r = plan_add_sync(arr, n, 1, &s);
      if (r)
         return r;
   }
   return 0;
}

int
acd_cs_plan_init(struct acd_cs_plan *plan, uint32_t ctx_id, uint32_t bo_list_handle, uint32_t num_chunks,
                 const uint64_t *chunks)
{
   memset(plan, 0, sizeof(*plan));
   plan->ctx_id = ctx_id;

   /* bo_list_handle must be 0 (RADV passes 0; the BO_HANDLES chunk is ignored: always-valid) */
   if (bo_list_handle != 0)
      return -EINVAL;

   uint32_t n_ib = 0;
   for (uint32_t i = 0; i < num_chunks; i++) {
      const struct drm_amdgpu_cs_chunk *c = (const struct drm_amdgpu_cs_chunk *)(uintptr_t)chunks[i];
      if (c->chunk_id == AMDGPU_CHUNK_ID_IB)
         n_ib++;
   }
   if (n_ib == 0)
      return -EINVAL;
   plan->ibs = calloc(n_ib, sizeof(*plan->ibs));
   if (!plan->ibs)
      return -ENOMEM;

   int r = 0;
   for (uint32_t i = 0; i < num_chunks && !r; i++) {
      const struct drm_amdgpu_cs_chunk *c = (const struct drm_amdgpu_cs_chunk *)(uintptr_t)chunks[i];
      switch (c->chunk_id) {
      case AMDGPU_CHUNK_ID_IB: {
         if (c->length_dw * 4 != sizeof(struct drm_amdgpu_cs_chunk_ib)) {
            r = -EINVAL;
            break;
         }
         const struct drm_amdgpu_cs_chunk_ib *ib = (const void *)(uintptr_t)c->chunk_data;
         plan->ibs[plan->n_ibs++] = (struct n48n_cs_ib){
            ._pad = 0,
            .flags = ib->flags,
            .va_start = ib->va_start,
            .ib_bytes = ib->ib_bytes,
            .ip_type = ib->ip_type,
            .ip_instance = ib->ip_instance,
            .ring = ib->ring,
         };
         break;
      }
      case AMDGPU_CHUNK_ID_FENCE: {
         if (plan->has_fence || c->length_dw * 4 != sizeof(struct drm_amdgpu_cs_chunk_fence)) {
            r = -EINVAL; /* at most one user fence per CS */
            break;
         }
         const struct drm_amdgpu_cs_chunk_fence *f = (const void *)(uintptr_t)c->chunk_data;
         plan->has_fence = true;
         plan->fence_handle = f->handle;
         plan->fence_offset = f->offset;
         break;
      }
      case AMDGPU_CHUNK_ID_DEPENDENCIES:
      case AMDGPU_CHUNK_ID_SCHEDULED_DEPENDENCIES:
      case AMDGPU_CHUNK_ID_BO_HANDLES:
         break; /* ignored: one ring, always-valid */
      case AMDGPU_CHUNK_ID_SYNCOBJ_IN:
         r = plan_parse_syncobj(&plan->waits, &plan->n_waits, c, false);
         break;
      case AMDGPU_CHUNK_ID_SYNCOBJ_TIMELINE_WAIT:
         r = plan_parse_syncobj(&plan->waits, &plan->n_waits, c, true);
         break;
      case AMDGPU_CHUNK_ID_SYNCOBJ_OUT:
         r = plan_parse_syncobj(&plan->signals, &plan->n_signals, c, false);
         break;
      case AMDGPU_CHUNK_ID_SYNCOBJ_TIMELINE_SIGNAL:
         r = plan_parse_syncobj(&plan->signals, &plan->n_signals, c, true);
         break;
      case AMDGPU_CHUNK_ID_CP_GFX_SHADOW:
      default:
         r = -EINVAL;
         break;
      }
   }
   if (r)
      acd_cs_plan_fini(plan);
   return r;
}

#define ACD_SUBMIT_BUSY_TIMEOUT_NS 5000000000ull

int
acd_kext_submit(struct acd_kext *k, const struct acd_cs_plan *plan, uint64_t *last_seqno)
{
   uint8_t buf[sizeof(struct n48n_cs_in) + N48N_MAX_IBS * sizeof(struct n48n_cs_ib)];
   uint64_t seq = 0;

   if (plan->n_ibs == 0)
      return -EINVAL;

   for (uint32_t off = 0; off < plan->n_ibs; off += N48N_MAX_IBS) {
      uint32_t n = plan->n_ibs - off;
      if (n > N48N_MAX_IBS)
         n = N48N_MAX_IBS;
      const bool last = off + n == plan->n_ibs;

      struct n48n_cs_in hdr;
      memset(&hdr, 0, sizeof(hdr));
      hdr.abi = N48N_ABI_VERSION;
      hdr.ctx_id = plan->ctx_id;
      hdr.num_ibs = n;
      if (last && plan->has_fence) {
         hdr.flags = N48N_CS_HAS_FENCE;
         hdr.fence_handle = plan->fence_handle;
         hdr.fence_offset = plan->fence_offset;
      }
      memcpy(buf, &hdr, sizeof(hdr));
      memcpy(buf + sizeof(hdr), plan->ibs + off, n * sizeof(struct n48n_cs_ib));

      uint64_t sout[1] = {0};
      uint32_t nout = 1;
      acd_sfence();
      const uint64_t busy_deadline = acd_kext_now_ns(k) + ACD_SUBMIT_BUSY_TIMEOUT_NS;
      int r;
      while ((r = kcall(k, ACD_SEL_SUBMIT, NULL, 0, buf, sizeof(hdr) + n * sizeof(struct n48n_cs_ib), sout, &nout,
                        NULL, NULL)) == -EBUSY &&
             acd_kext_now_ns(k) < busy_deadline) {
         usleep(1000);
         sout[0] = 0;
         nout = 1;
      }
      if (r)
         return r;
      if (nout != 1)
         return -EIO;
      seq = sout[0];
   }
   *last_seqno = seq;
   return 0;
}

int
acd_kext_wait_seq(struct acd_kext *k, uint64_t seq, uint64_t rel_ns, bool *busy, struct acd_wait_status *st)
{
   if (rel_ns > N48N_WAIT_CAP_NS)
      rel_ns = N48N_WAIT_CAP_NS;
   const uint64_t sin[3] = {seq, rel_ns, 0};
   uint64_t sout[3] = {0};
   uint32_t nout = 3;
   int r = kcall(k, ACD_SEL_WAIT_SEQ, sin, 3, NULL, 0, sout, &nout, NULL, NULL);
   if (r)
      return r;
   if (nout != 3)
      return -EIO;
   *busy = sout[0] != 0;
   if (st) {
      st->retired = sout[1];
      st->emitted = sout[2];
   }
   return 0;
}

int
acd_kext_wait_deadline(struct acd_kext *k, uint64_t seq, uint64_t abs_deadline_ns, bool *busy)
{
   for (;;) {
      const uint64_t slice = acd_wait_slice_ns(abs_deadline_ns, acd_kext_now_ns(k));
      int r = acd_kext_wait_seq(k, seq, slice, busy, NULL);
      if (r)
         return r;
      if (!*busy)
         return 0;
      if (acd_wait_expired(abs_deadline_ns, acd_kext_now_ns(k))) {
         *busy = true;
         return 0;
      }
   }
}

/* Private DP protocols use the same connection that owns the scanout BOs.
 * These headers are byte-identical to the kernel/Metal ABI. Only the exact
 * message shapes and named operations pass this bridge; the kernel still
 * owns boot opt-in, session identity, epochs, lifetime and hardware admission.
 */
_Static_assert(N48DP_SELECTOR == 27u && sizeof(n48dp_msg) == 64u, "DP pause ABI");
_Static_assert(N48DPF_SELECTOR == 28u && sizeof(struct n48dpf_request) == 64u &&
               sizeof(struct n48dpf_reply) == 336u, "DP frame ABI");

static bool
dp_call_shape(uint32_t sel, const uint64_t *sin, uint32_t nsin,
              const void *stin, size_t stinsz, uint64_t *sout,
              const uint32_t *nsout, const void *stout, const size_t *stoutsz)
{
   if (!sin || nsin != 1u || sout || !nsout || *nsout != 0u ||
       !stin || !stout || !stoutsz)
      return false;

   if (sel == N48DP_SELECTOR) {
      if (stinsz != sizeof(n48dp_msg) || *stoutsz != sizeof(n48dp_msg) || sin[0] > N48DP_RELEASE)
         return false;
      n48dp_msg message;
      memcpy(&message, stin, sizeof(message));
      return message.reserved == 0;
   }
   if (sel == N48DPF_SELECTOR) {
      if (stinsz != sizeof(struct n48dpf_request) || *stoutsz != sizeof(struct n48dpf_reply) ||
          sin[0] > N48DPF_PRESENT)
         return false;
      struct n48dpf_request request;
      memcpy(&request, stin, sizeof(request));
      return request.version == N48DPF_VERSION && request.size == sizeof(request) &&
             !request.reserved0 && !request.reserved1 &&
             (sin[0] != N48DPF_PRESENT || (request.slot < N48DP_SLOTS && request.ticket));
   }
   return false;
}

/* ABI 1.11 HDMI passthrough stays unchanged. The two private DP selectors are
 * admitted separately; this is not a general native-selector escape hatch. */

int
acd_kext_call(struct acd_kext *k, uint32_t sel, const uint64_t *sin, uint32_t nsin, const void *stin, size_t stinsz,
              uint64_t *sout, uint32_t *nsout, void *stout, size_t *stoutsz)
{
   if (sel == N48DP_SELECTOR || sel == N48DPF_SELECTOR) {
      if (!dp_call_shape(sel, sin, nsin, stin, stinsz, sout, nsout, stout, stoutsz))
         return -EINVAL;
      return kcall(k, sel, sin, nsin, stin, stinsz, sout, nsout, stout, stoutsz);
   }
   /* roadmap-4k160 Metal 132 / kernel 0.0.963: the shared VRAM shadows of big IOSurfaces (selector 48 SHADOW_BIND: 7 scalars in, 4 out;
    * 49 SHADOW_SEED: 3 in, 4 out). Only the bundle calls them, on this device's own BOs; the kernel checks ownership. */
   if (sel == 48u || sel == 49u) {
      if (!sin || nsin != (sel == 48u ? 7u : 3u) || !sout || !nsout || *nsout != 4u || stin || stinsz || stout || (stoutsz && *stoutsz))
         return -EINVAL;
      return kcall(k, sel, sin, nsin, NULL, 0, sout, nsout, NULL, NULL);
   }
   if (sel < ACD_SEL_SCANX_ACQUIRE || sel > ACD_SEL_SCANX_RELEASE)
      return -EPERM;
   if (sel == ACD_SEL_SCANX_REGISTER || sel == ACD_SEL_SCANX_PRESENT)
      acd_sfence(); /* CPU-written (WC) scanout pixels must be visible before the flip */
   return kcall(k, sel, sin, nsin, stin, stinsz, sout, nsout, stout, stoutsz);
}

/* ---- ABI 1.1 scanout ---- */

int
acd_kext_scan_query(struct acd_kext *k, struct n48n_scan_query *q)
{
   size_t sz = sizeof(*q);
   memset(q, 0, sizeof(*q));
   int r = kcall(k, ACD_SEL_SCAN_QUERY, NULL, 0, NULL, 0, NULL, NULL, q, &sz);
   return r ? r : (sz == sizeof(*q) ? 0 : -EIO);
}

int
acd_kext_scan_acquire(struct acd_kext *k, uint64_t *console_mc, uint64_t *frame_count)
{
   const uint64_t sin[1] = {0};
   uint64_t sout[2] = {0};
   uint32_t nout = 2;
   int r = kcall(k, ACD_SEL_SCAN_ACQUIRE, sin, 1, NULL, 0, sout, &nout, NULL, NULL);
   if (r)
      return r;
   *console_mc = sout[0];
   *frame_count = sout[1];
   return nout == 2 ? 0 : -EIO;
}

int
acd_kext_scan_register(struct acd_kext *k, const struct n48n_scan_reg *reg, uint32_t *slot, uint64_t *mc)
{
   uint64_t sout[2] = {0};
   uint32_t nout = 2;
   acd_sfence();
   int r = kcall(k, ACD_SEL_SCAN_REGISTER, NULL, 0, reg, sizeof(*reg), sout, &nout, NULL, NULL);
   if (r)
      return r;
   *slot = (uint32_t)sout[0];
   *mc = sout[1];
   return nout == 2 ? 0 : -EIO;
}

int
acd_kext_scan_present(struct acd_kext *k, uint32_t slot, uint64_t out[3])
{
   const uint64_t sin[2] = {slot, 0};
   uint32_t nout = 3;
   acd_sfence(); /* CPU-written (WC) scanout pixels must be visible before the flip */
   int r = kcall(k, ACD_SEL_SCAN_PRESENT, sin, 2, NULL, 0, out, &nout, NULL, NULL);
   return r ? r : (nout == 3 ? 0 : -EIO);
}

int
acd_kext_scan_status(struct acd_kext *k, struct n48n_scan_status *st)
{
   size_t sz = sizeof(*st);
   memset(st, 0, sizeof(*st));
   int r = kcall(k, ACD_SEL_SCAN_STATUS, NULL, 0, NULL, 0, NULL, NULL, st, &sz);
   return r ? r : (sz == sizeof(*st) ? 0 : -EIO);
}

int
acd_kext_scan_release(struct acd_kext *k, uint64_t out[2])
{
   uint32_t nout = 2;
   int r = kcall(k, ACD_SEL_SCAN_RELEASE, NULL, 0, NULL, 0, out, &nout, NULL, NULL);
   return r ? r : (nout == 2 ? 0 : -EIO);
}
