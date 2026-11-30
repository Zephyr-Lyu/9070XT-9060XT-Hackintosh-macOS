// roadmap-4k160 0.0.948: force-included into every C++ file of the driver (Makefile: -include src/n48_bootarg_cache.h).
// Every PE_parse_boot_argn of the driver becomes the cached reader (amd/n48_bootarg_cache_pure.h, amd/n48_bootarg_cache.cpp).
#ifndef N48_BOOTARG_CACHE_H
#define N48_BOOTARG_CACHE_H
#include <pexpert/pexpert.h>
bool n48_boot_argn_cached(const char *name, void *value, int size);
#define PE_parse_boot_argn(name, value, size) n48_boot_argn_cached((name), (value), (int)(size))
#endif
