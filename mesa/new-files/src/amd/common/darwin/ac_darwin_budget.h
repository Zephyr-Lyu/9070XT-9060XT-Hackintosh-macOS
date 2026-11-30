/*
 * SPDX-License-Identifier: MIT
 *
 * Per-session VRAM budget (kext ABI 1.10, n48n_info.reserved[3..7]).  Pure helpers so the
 * host test can drive them without a kext.  All of them are no-ops / "not valid" when
 * N48N_BUDGET_VALID is clear (WindowServer's session and older kexts report zeros).
 */
#ifndef AC_DARWIN_BUDGET_H
#define AC_DARWIN_BUDGET_H

#include <stdbool.h>
#include <stdint.h>

#include "drm-uapi/amdgpu_drm.h"
#include "navi48_native_abi.h"

static inline bool
acd_budget_valid(const struct n48n_info *k)
{
   return (k->reserved[N48N_INFO_R_BUDGET_FLAGS] & N48N_BUDGET_VALID) != 0;
}

static inline uint64_t
acd_budget_cap(const struct n48n_info *k)
{
   return (uint64_t)k->reserved[N48N_INFO_R_BUDGET_CAP_LO] |
          ((uint64_t)k->reserved[N48N_INFO_R_BUDGET_CAP_HI] << 32);
}

static inline uint64_t
acd_budget_avail(const struct n48n_info *k)
{
   return (uint64_t)k->reserved[N48N_INFO_R_BUDGET_AVAIL_LO] |
          ((uint64_t)k->reserved[N48N_INFO_R_BUDGET_AVAIL_HI] << 32);
}

/* cap - avail, clamped at 0 */
static inline uint64_t
acd_budget_used(const struct n48n_info *k)
{
   const uint64_t cap = acd_budget_cap(k), avail = acd_budget_avail(k);
   return cap > avail ? cap - avail : 0;
}

/* Fills the VRAM and CPU-visible heaps of an AMDGPU_INFO_MEMORY answer that was built from
 * the unbudgeted totals; returns false (touching nothing) when no budget applies. */
static inline bool
acd_apply_budget(struct drm_amdgpu_memory_info *m, const struct n48n_info *k, uint64_t vram_total,
                 uint64_t vis_total)
{
   if (!acd_budget_valid(k))
      return false;
   const uint64_t cap = acd_budget_cap(k), avail = acd_budget_avail(k);
   const uint64_t heap = vram_total < cap ? vram_total : cap;
   const uint64_t vis_max = vis_total * 3 / 4;
   m->vram.total_heap_size = heap;
   m->vram.usable_heap_size = heap;
   m->vram.heap_usage = acd_budget_used(k);
   m->vram.max_allocation = vis_max < avail ? vis_max : avail;
   const uint64_t vis_heap = vis_total < cap ? vis_total : cap;
   m->cpu_accessible_vram.total_heap_size = vis_heap;
   m->cpu_accessible_vram.usable_heap_size = vis_heap;
   return true;
}

#endif
