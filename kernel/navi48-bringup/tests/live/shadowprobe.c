// shadowprobe.c — LIVE test on the card (not run by `make test`): can a process that does not hold an IOSurface attach to its shared
// VRAM shadow? (kernel 0.1.164, amd/native_shadow_pure.h). Two real processes, each with its own session on the card:
//
//   owner     creates a private IOSurface, makes a shadow record for it through selector 48, stores the record's token on the surface
//             (what the Metal bundle does), writes the surface's number, geometry and the token to a 0600 file, and waits.
//   attacker  knows the number and geometry (argv) but was never given the surface. It tries the bind the way every kernel before
//             0.1.164 accepted it, then with the token flag and no token, then with a wrong token. Each must answer 2 (none).
//             IOSurfaceLookup of the number must fail (so it cannot read the token). Last, as the control, it is handed the real
//             token (standing in for a process that holds the surface): that bind must answer 0 (attached) with the owner's record.
//
// Both load the installed RADV library directly and are built under the name of an application the kernel admits
// (run-shadowprobe.sh). Nothing is written to the card's registers by this program; it allocates VRAM and binds it.
#include <vulkan/vulkan.h>
#include <IOSurface/IOSurface.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>

typedef int (*call_t)(VkDevice, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
typedef int (*boh_t)(VkDevice, VkDeviceMemory, uint32_t *);
static VkDevice dev; static call_t kcallp; static boh_t bohp; static PFN_vkAllocateMemory am; static PFN_vkFreeMemory fm; static uint32_t mt = 99;

static int setup(const char *lib) {
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL); if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
    int (*setSvc)(const char *) = (int (*)(const char *))dlsym(h, "radv_darwin_set_service_class");
    kcallp = (call_t)dlsym(h, "radv_darwin_n48n_call"); bohp = (boh_t)dlsym(h, "radv_darwin_n48n_bo_handle");
    if (!gipa || !setSvc || !kcallp || !bohp) { printf("the library lacks an entry\n"); return 1; }
    if (setSvc("Navi48Accelerator")) { printf("service class refused\n"); return 1; }
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "shadowprobe", .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance inst;
    VkResult r = ((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(&ici, NULL, &inst); if (r) { printf("instance %d\n", r); return 1; }
    uint32_t n = 1; VkPhysicalDevice pd; r = ((PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices"))(inst, &n, &pd);
    if (r < 0 || !n) { printf("no device (%d): the kernel did not admit this process\n", r); return 1; }
    VkPhysicalDeviceMemoryProperties mp; ((PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties"))(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) { const VkMemoryPropertyFlags f = mp.memoryTypes[i].propertyFlags; if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && !(f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { mt = i; break; } }
    if (mt == 99) { printf("no VRAM-only memory type\n"); return 1; }
    float pr = 1.0f; VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &pr };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi };
    r = ((PFN_vkCreateDevice)gipa(inst, "vkCreateDevice"))(pd, &di, NULL, &dev); if (r) { printf("device %d\n", r); return 1; }
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    am = (PFN_vkAllocateMemory)gdpa(dev, "vkAllocateMemory"); fm = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    return 0;
}
static int fresh_bo(uint64_t alloc, VkDeviceMemory *mem, uint32_t *bo) {
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = alloc, .memoryTypeIndex = mt };
    if (am(dev, &ma, NULL, mem) != VK_SUCCESS) { printf("VRAM allocation failed\n"); return 1; }
    if (bohp(dev, *mem, bo) != 0 || !*bo) { printf("no BO handle\n"); return 1; }
    return 0;
}
// one bind; returns the call's errno-style result, *st = out[0] (0 attached, 1 created, 2 none, 3 refused), *rid = out[1]
static int bind(uint32_t bo, uint64_t sid, uint64_t w, uint64_t h, uint64_t bpr, uint64_t pf, uint64_t alloc, uint64_t flags, uint64_t token, uint64_t *st, uint64_t *rid) {
    uint64_t in[7] = { bo, sid, w | (h << 32), bpr, pf, alloc, flags }, o[4] = { 9, 0, 0, 0 }; uint32_t no = 4;
    if (flags & 4ull) { in[3] |= (token & 0xFFFFFFFFull) << 32; in[4] |= (token >> 32) << 32; }
    const int r = kcallp(dev, 48u, in, 7, NULL, 0, o, &no, NULL, NULL);
    *st = o[0]; *rid = o[1]; return r;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 4) { printf("usage: %s <libvulkan_radeon.dylib> owner <info file> | attacker <info file>\n", argv[0]); return 2; }
    if (setup(argv[1])) return 1;
    uint64_t o[4]; uint32_t no = 4; const uint64_t ann[3] = { 2, 0, 0 };
    if (kcallp(dev, 49u, ann, 3, NULL, 0, o, &no, NULL, NULL) != 0 || o[2] != 1) { printf("this kernel does not use tokens (answer %llu): nothing to test\n", (unsigned long long)o[2]); return 1; }
    uint64_t st = 9, rid = 0;

    if (!strcmp(argv[2], "owner")) {
        int w = 2048, h = 1024, bpe = 4; CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFNumberRef nw = CFNumberCreate(NULL, kCFNumberIntType, &w), nh = CFNumberCreate(NULL, kCFNumberIntType, &h), nb = CFNumberCreate(NULL, kCFNumberIntType, &bpe);
        CFDictionarySetValue(d, kIOSurfaceWidth, nw); CFDictionarySetValue(d, kIOSurfaceHeight, nh); CFDictionarySetValue(d, kIOSurfaceBytesPerElement, nb);
        IOSurfaceRef s = IOSurfaceCreate(d); if (!s) { printf("owner: no IOSurface\n"); return 1; }
        const uint64_t sid = IOSurfaceGetID(s), bpr = IOSurfaceGetBytesPerRow(s), alloc = IOSurfaceGetAllocSize(s), pf = 0x42475241ull;
        VkDeviceMemory mem; uint32_t bo;
        if (fresh_bo(alloc, &mem, &bo)) return 1;
        int r = bind(bo, sid, (uint64_t)w, (uint64_t)h, bpr, pf, alloc, 1ull | 4ull, 0ull, &st, &rid);
        if (r != 0 || st != 1) { printf("owner: the record was not created (call %d, status %llu)\n", r, (unsigned long long)st); return 1; }
        const uint64_t tin[3] = { 4, bo, 0 }; no = 4;
        if (kcallp(dev, 49u, tin, 3, NULL, 0, o, &no, NULL, NULL) != 0 || !o[0]) { printf("owner: no token\n"); return 1; }
        int64_t tv = (int64_t)o[0]; CFNumberRef tn = CFNumberCreate(NULL, kCFNumberSInt64Type, &tv); IOSurfaceSetValue(s, CFSTR("N48ShadowToken"), tn);
        const int fd = open(argv[3], O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600); if (fd < 0) { printf("owner: cannot write the info file\n"); return 1; }
        dprintf(fd, "%llu %d %d %llu %llu %llu %llu %llu\n", (unsigned long long)sid, w, h, (unsigned long long)bpr, (unsigned long long)pf, (unsigned long long)alloc, (unsigned long long)rid, (unsigned long long)o[0]); close(fd);
        printf("owner: private IOSurface %llu %dx%d, shadow record %llu created, its token stored on the surface; waiting\n", (unsigned long long)sid, w, h, (unsigned long long)rid);
        char c; while (read(0, &c, 1) > 0) {}       // until the harness closes the pipe
        fm(dev, mem, NULL); printf("owner: done\n"); return 0;
    }

    FILE *f = fopen(argv[3], "r"); if (!f) { printf("attacker: no info file\n"); return 1; }
    unsigned long long sid, w, h, bpr, pf, alloc, orid, tok;
    if (fscanf(f, "%llu %llu %llu %llu %llu %llu %llu %llu", &sid, &w, &h, &bpr, &pf, &alloc, &orid, &tok) != 8) { printf("attacker: bad info file\n"); return 1; }
    fclose(f);
    int fails = 0; VkDeviceMemory mem; uint32_t bo;
    if (fresh_bo(alloc, &mem, &bo)) return 1;
    IOSurfaceRef look = IOSurfaceLookup((IOSurfaceID)sid);
    printf("attacker: IOSurfaceLookup(%llu) %s\n", sid, look ? "OPENED THE SURFACE  <-- FAIL" : "refused by macOS (it cannot read the token)"); if (look) fails++;
    int r = bind(bo, sid, w, h, bpr, pf, alloc, 0ull, 0ull, &st, &rid);
    printf("attacker: the bind every kernel before 0.1.164 accepted (number + geometry, no token flag): call %d status %llu %s\n", r, (unsigned long long)st, r == 0 && st == 2 ? "= none, as it must" : " <-- FAIL"); if (r != 0 || st != 2) fails++;
    r = bind(bo, sid, w, h, bpr, pf, alloc, 4ull, 0ull, &st, &rid);
    printf("attacker: token flag, no token: call %d status %llu %s\n", r, (unsigned long long)st, r == 0 && st == 2 ? "= none, as it must" : " <-- FAIL"); if (r != 0 || st != 2) fails++;
    const uint64_t wrong[] = { 1ull, tok ^ 1ull, tok ^ 0x8000000000000000ull, ~tok, tok >> 1, 0xFFFFFFFFFFFFFFFFull };
    int wrongOk = 0;
    for (unsigned i = 0; i < sizeof wrong / sizeof wrong[0]; i++) { r = bind(bo, sid, w, h, bpr, pf, alloc, 4ull, wrong[i], &st, &rid); if (r == 0 && st == 2) wrongOk++; }
    printf("attacker: six wrong tokens (one bit off, inverted, ...): %d of 6 answered none %s\n", wrongOk, wrongOk == 6 ? "as they must" : " <-- FAIL"); if (wrongOk != 6) fails++;
    r = bind(bo, sid, w, h, bpr, pf, alloc, 4ull, tok, &st, &rid);
    printf("control: the SAME call with the real token (what a process holding the surface reads on it): call %d status %llu record %llu %s\n", r, (unsigned long long)st, (unsigned long long)rid,
           r == 0 && st == 0 && rid == orid ? "= attached to the owner's record, as it must" : " <-- FAIL"); if (r != 0 || st != 0 || rid != orid) fails++;
    fm(dev, mem, NULL);
    printf(fails ? "RESULT: %d check(s) FAILED\n" : "RESULT: all checks passed (%d failed)\n", fails);
    return fails ? 1 : 0;
}
