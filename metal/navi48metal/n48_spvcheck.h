// roadmap-4k160 Metal 35 (B2): structural integrity check of a cached SPIR-V module before it reaches the driver.
//
// Until Metal 34 a cache file was accepted when it was >= 20 bytes and a multiple of 4. A truncated, overwritten or foreign
// file in any lookup directory (the bundle's spvcache, the process's own cache, the translator daemon's side directory) went
// straight to vkCreateShaderModule, and a malformed module can crash the compiler in the process that loads it - on every
// launch, WindowServer included. The cache format stays as it is (every existing writer keeps working); the reader now walks
// the whole module: header, every instruction's length, and the instructions a shader cannot lack. Pure C, host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define N48SPV_MAGIC 0x07230203u
#define N48SPV_MAX_BOUND (1u << 22)

// 1 = a complete, well-formed module; 0 = refused, *why says why (may be NULL).
static inline int n48_spv_valid(const void *data, size_t bytes, char *why, size_t whyn) {
#define N48SPV_NO(...) do { if (why && whyn) snprintf(why, whyn, __VA_ARGS__); return 0; } while (0)
    if (!data || bytes < 20 || (bytes & 3u)) N48SPV_NO("size %zu is not a SPIR-V module (>= 20, multiple of 4)", bytes);
    const uint32_t *w = (const uint32_t *)data; const size_t n = bytes / 4;
    if (w[0] != N48SPV_MAGIC) N48SPV_NO("bad magic 0x%08x", w[0]);
    const uint32_t ver = w[1];
    if ((ver & 0xff0000ffu) != 0 || (ver >> 16) != 1u || ((ver >> 8) & 0xffu) > 6u) N48SPV_NO("unsupported version 0x%08x", ver);
    if (w[3] == 0 || w[3] > N48SPV_MAX_BOUND) N48SPV_NO("id bound %u out of range", w[3]);
    if (w[4] != 0) N48SPV_NO("schema word %u is not 0", w[4]);
    size_t i = 5; unsigned entry = 0, memmodel = 0, functions = 0, ends = 0, caps = 0;
    while (i < n) {
        const uint32_t wc = w[i] >> 16, op = w[i] & 0xffffu;
        if (wc == 0) N48SPV_NO("instruction at word %zu has length 0", i);
        if (wc > n - i) N48SPV_NO("instruction at word %zu (op %u) runs past the end (%u words, %zu left): truncated", i, op, wc, n - i);
        if (op == 17u) caps++;                       // OpCapability
        else if (op == 14u) memmodel++;              // OpMemoryModel
        else if (op == 15u) { if (wc < 4) N48SPV_NO("OpEntryPoint too short"); entry++; }
        else if (op == 54u) functions++;             // OpFunction
        else if (op == 56u) ends++;                  // OpFunctionEnd
        i += wc;
    }
    if (!caps) N48SPV_NO("no OpCapability");
    if (memmodel != 1) N48SPV_NO("%u OpMemoryModel (want 1)", memmodel);
    if (!entry) N48SPV_NO("no OpEntryPoint");
    if (!functions || functions != ends) N48SPV_NO("%u OpFunction / %u OpFunctionEnd", functions, ends);
    return 1;
#undef N48SPV_NO
}
