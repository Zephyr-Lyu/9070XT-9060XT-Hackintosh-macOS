/* Metal 52 (Metal 3 groundwork, step A): which Vulkan 1.2 features the device is created with for the Metal 3 work. Pure: no GPU, no OS.
 *
 * The translator already lowers argument buffers (docs/REFLECTION.md of the fork): a buffer embedded in an argument buffer is read as a
 * VULKAN DEVICE ADDRESS, an embedded texture is an index into a descriptor array. The bundle created its device with neither capability
 * (API 1.2, a handful of core features, VK_EXT_external_memory_host), so gpuAddress was 0 and Metal3 was answered NO.
 *
 * One switch decides: the file /private/tmp/n48m-metal3 (latched once per process, like the other /private/tmp/n48m-* switches).
 * WindowServer never gets it, with or without the file: its device is created exactly as Metal 50 creates it.
 * A feature is requested only when the physical device offers it (a requested feature the device lacks fails vkCreateDevice). */
#ifndef N48_M3_H
#define N48_M3_H
#include <stdint.h>

enum n48m3_status { N48M3_ENABLED = 0, N48M3_WINDOWSERVER, N48M3_DISABLED };
static inline enum n48m3_status n48m3_policy(int file_present, int windowserver) {
    if (windowserver) return N48M3_WINDOWSERVER;
    return file_present ? N48M3_ENABLED : N48M3_DISABLED;
}
static inline const char *n48m3_status_reason(enum n48m3_status s) {
    switch (s) {
        case N48M3_ENABLED: return "enabled";
        case N48M3_WINDOWSERVER: return "excluded in WindowServer";
        case N48M3_DISABLED: return "disabled (/private/tmp/n48m-metal3 absent)";
        default: return "invalid";
    }
}
/* The VkPhysicalDeviceVulkan12Features members this work uses (0 / 1 each), as the device offers them or as the device is created. */
struct n48m3_features {
    unsigned bufferDeviceAddress;                           /* gpuAddress; buffers embedded in argument buffers */
    unsigned runtimeDescriptorArray;                        /* texture / sampler arrays indexed by a resource ID */
    unsigned shaderSampledImageArrayNonUniformIndexing;
    unsigned shaderStorageImageArrayNonUniformIndexing;
    unsigned descriptorBindingPartiallyBound;               /* array slots without a resource */
    unsigned descriptorBindingVariableDescriptorCount;
    unsigned descriptorBindingSampledImageUpdateAfterBind;  /* new resource IDs while a set is in use */
    unsigned descriptorBindingStorageImageUpdateAfterBind;
    unsigned descriptorBindingUpdateUnusedWhilePending;
    unsigned scalarBlockLayout;                             /* argument-buffer structs use Metal's packing */
    unsigned shaderUniformTexelBufferArrayNonUniformIndexing;   /* Metal 295: texture buffers in argument buffers (heap binding 3) */
    unsigned descriptorBindingUniformTexelBufferUpdateAfterBind;
};
struct n48m3_plan {
    struct n48m3_features enable;   /* what goes into the device's feature chain */
    int any;                        /* a chain is attached at all (0 = the device is created exactly as before) */
    int addresses;                  /* real GPU addresses can be handed out */
    int bindless;                   /* resource-ID arrays can be bound */
};
static inline struct n48m3_plan n48m3_plan_make(enum n48m3_status status, const struct n48m3_features *offer) {
    struct n48m3_plan p = { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 0, 0, 0 };
    if (status != N48M3_ENABLED || !offer) return p;
    p.enable.bufferDeviceAddress = offer->bufferDeviceAddress ? 1u : 0u;
    p.addresses = (int)p.enable.bufferDeviceAddress;
    /* The array features are only useful together: a runtime array that cannot be indexed non-uniformly or left partly empty
     * cannot hold resource IDs. All three or none. */
    if (offer->runtimeDescriptorArray && offer->shaderSampledImageArrayNonUniformIndexing && offer->descriptorBindingPartiallyBound) {
        p.enable.runtimeDescriptorArray = p.enable.shaderSampledImageArrayNonUniformIndexing = p.enable.descriptorBindingPartiallyBound = 1u;
        p.bindless = 1;
        p.enable.shaderStorageImageArrayNonUniformIndexing = offer->shaderStorageImageArrayNonUniformIndexing ? 1u : 0u;
        p.enable.descriptorBindingVariableDescriptorCount = offer->descriptorBindingVariableDescriptorCount ? 1u : 0u;
        p.enable.descriptorBindingSampledImageUpdateAfterBind = offer->descriptorBindingSampledImageUpdateAfterBind ? 1u : 0u;
        p.enable.descriptorBindingStorageImageUpdateAfterBind = offer->descriptorBindingStorageImageUpdateAfterBind ? 1u : 0u;
        p.enable.descriptorBindingUpdateUnusedWhilePending = offer->descriptorBindingUpdateUnusedWhilePending ? 1u : 0u;
        /* Metal 295: both or neither (a texel-buffer heap that cannot take new views while in use, or cannot be indexed per thread, is not one). */
        if (offer->shaderUniformTexelBufferArrayNonUniformIndexing && offer->descriptorBindingUniformTexelBufferUpdateAfterBind)
            p.enable.shaderUniformTexelBufferArrayNonUniformIndexing = p.enable.descriptorBindingUniformTexelBufferUpdateAfterBind = 1u;
    }
    p.enable.scalarBlockLayout = offer->scalarBlockLayout ? 1u : 0u;
    p.any = p.addresses || p.bindless || p.enable.scalarBlockLayout;
    return p;
}
/* Metal's argument buffers tier 2 needs both halves; one alone is not a claim. */
static inline int n48m3_argument_buffers_backed(const struct n48m3_plan *p) { return p && p->addresses && p->bindless; }
#endif
