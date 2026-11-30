#pragma once
#include <stdint.h>
/* Verbatim values and BO layout from ref/kernel/Navi48NativeABI.h. The supplied
 * full header includes Navi48DpPause.h, which is absent from ref/. Do not invent
 * that display ABI. tools/check_sources.py verifies this small extraction. */
#define N48N_UC_TYPE 0x4E34384Eu
#define N48N_ABI_VERSION 1u
#define N48N_SEL_HELLO 0
#define N48N_SEL_BOCREATE 3
#define N48N_SEL_BOFREE 4
#define N48N_GEM_DOMAIN_VRAM 0x4u
#define N48N_GEM_CPU_ACCESS_REQUIRED (1ull << 0)
#define N48N_GEM_UNCACHED (1ull << 14)
struct n48n_gem_create_in { uint64_t bo_size, alignment, domains, domain_flags; };
_Static_assert(sizeof(struct n48n_gem_create_in) == 32, "native BO ABI");
