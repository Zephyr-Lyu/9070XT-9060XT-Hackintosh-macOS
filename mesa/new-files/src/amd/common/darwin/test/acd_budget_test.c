/*
 * SPDX-License-Identifier: MIT
 * Host test of acd_apply_budget (ac_darwin_budget.h).  Build and run:
 *   clang -std=gnu11 -I include -I include/darwin -I src/amd/common/darwin \
 *     src/amd/common/darwin/test/acd_budget_test.c -o acd_budget_test && ./acd_budget_test
 */
#include "ac_darwin_budget.h"

#include <stdio.h>
#include <string.h>

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define GiB (1ull << 30)

static void
set64(struct n48n_info *k, uint32_t lo, uint32_t hi, uint64_t v)
{
   k->reserved[lo] = (uint32_t)v;
   k->reserved[hi] = (uint32_t)(v >> 32);
}

int
main(void)
{
   const uint64_t vis = 256ull << 20, total = 16 * GiB;
   struct n48n_info k;
   struct drm_amdgpu_memory_info m, ref;

   /* flag clear: untouched, even with nonzero cap words */
   memset(&k, 0, sizeof(k));
   set64(&k, N48N_INFO_R_BUDGET_CAP_LO, N48N_INFO_R_BUDGET_CAP_HI, 4 * GiB);
   memset(&m, 0x5a, sizeof(m));
   ref = m;
   CHECK(!acd_apply_budget(&m, &k, total, vis));
   CHECK(memcmp(&m, &ref, sizeof(m)) == 0);
   memset(&k, 0, sizeof(k));
   CHECK(!acd_apply_budget(&m, &k, total, vis) && !acd_budget_valid(&k));

   /* flag set: cap 4 GiB (above the 32-bit range), 3 GiB available */
   memset(&k, 0, sizeof(k));
   k.reserved[N48N_INFO_R_BUDGET_FLAGS] = N48N_BUDGET_VALID | N48N_BUDGET_APP;
   set64(&k, N48N_INFO_R_BUDGET_CAP_LO, N48N_INFO_R_BUDGET_CAP_HI, 4 * GiB);
   set64(&k, N48N_INFO_R_BUDGET_AVAIL_LO, N48N_INFO_R_BUDGET_AVAIL_HI, 3 * GiB);
   memset(&m, 0, sizeof(m));
   CHECK(acd_apply_budget(&m, &k, total, vis));
   CHECK(m.vram.total_heap_size == 4 * GiB && m.vram.usable_heap_size == 4 * GiB);
   CHECK(m.vram.heap_usage == 1 * GiB);
   CHECK(m.vram.max_allocation == vis * 3 / 4);
   CHECK(m.cpu_accessible_vram.total_heap_size == vis && m.cpu_accessible_vram.usable_heap_size == vis);
   CHECK(acd_budget_used(&k) == 1 * GiB);

   /* avail smaller than 3/4 vis -> max_allocation = avail */
   set64(&k, N48N_INFO_R_BUDGET_AVAIL_LO, N48N_INFO_R_BUDGET_AVAIL_HI, 1ull << 20);
   acd_apply_budget(&m, &k, total, vis);
   CHECK(m.vram.max_allocation == (1ull << 20));
   CHECK(m.vram.heap_usage == 4 * GiB - (1ull << 20));

   /* avail > cap clamps usage at 0; cap above total -> total; cap below vis caps the visible heap */
   set64(&k, N48N_INFO_R_BUDGET_AVAIL_LO, N48N_INFO_R_BUDGET_AVAIL_HI, 5 * GiB);
   acd_apply_budget(&m, &k, total, vis);
   CHECK(m.vram.heap_usage == 0);
   set64(&k, N48N_INFO_R_BUDGET_CAP_LO, N48N_INFO_R_BUDGET_CAP_HI, 64 * GiB);
   acd_apply_budget(&m, &k, total, vis);
   CHECK(m.vram.total_heap_size == total);
   set64(&k, N48N_INFO_R_BUDGET_CAP_LO, N48N_INFO_R_BUDGET_CAP_HI, 100ull << 20);
   set64(&k, N48N_INFO_R_BUDGET_AVAIL_LO, N48N_INFO_R_BUDGET_AVAIL_HI, 40ull << 20);
   acd_apply_budget(&m, &k, total, vis);
   CHECK(m.cpu_accessible_vram.total_heap_size == (100ull << 20) && m.vram.heap_usage == (60ull << 20));

   printf("acd_budget_test: %d checks, %d failures\n", checks, failures);
   return failures != 0;
}
