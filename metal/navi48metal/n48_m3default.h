/* n48_m3default.h — roadmap-4k160 "Metal 79" (reviewer): Metal 3 is the DEFAULT for applications.
 *
 * Until Metal 78 the Metal 3 implementation (argument buffers tier 2, GPU addresses, mesh shaders, tessellation, function tables, ray
 * queries, counters ...) ran only in processes named in /Library/GPUBundles/Navi48Metal.metal3-apps.txt or while /private/tmp/n48m-metal3
 * existed. From Metal 79 every application gets it (WindowServer stays excluded by n48m3_policy), and the ways OUT are:
 *   /private/tmp/n48m-nometal3                              off for every application of this boot (anybody may create it: it only removes a feature)
 *   /Library/GPUBundles/Navi48Metal.metal3-off.txt          root-owned list of process names (same format as the on-list) that keep the old path
 *   /Library/GPUBundles/Navi48Metal.metal3-default-off      root-owned marker: back to the behaviour of Metal 78 (on-list / switch file only)
 * Pure C, tested by tests/test-m79.c. */
#ifndef N48_M3DEFAULT_H
#define N48_M3DEFAULT_H
#define N48M3D_KILL_PATH        "/private/tmp/n48m-nometal3"
#define N48M3D_OFF_LIST_PATH    "/Library/GPUBundles/Navi48Metal.metal3-off.txt"
#define N48M3D_DEFAULT_OFF_PATH "/Library/GPUBundles/Navi48Metal.metal3-default-off"
/* default_off: the marker exists (and is root's); switch_file / on_listed: the two switches of Metal 52 / 65; kill_file, off_listed: the ways out. */
static inline int n48m3d_enabled(int default_off, int switch_file, int on_listed, int kill_file, int off_listed) {
    if (kill_file || off_listed) return 0;
    if (default_off) return switch_file || on_listed;
    return 1;
}
/* The family answer: Metal 3 is claimed only where the implementation runs AND the device was created with what it stands on. */
static inline int n48m3d_family(int m3_enabled, int device_open, int addresses, int bindless) { return m3_enabled && device_open && addresses && bindless; }
/* MTLArgumentBuffersTier: 0 = tier 1, 1 = tier 2. */
static inline unsigned n48m3d_argbuf_tier(int family_ready) { return family_ready ? 1u : 0u; }
#endif
