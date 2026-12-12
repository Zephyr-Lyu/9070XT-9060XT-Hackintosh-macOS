// vramfill.c - LIVE test on the card (not run by `make test`): can one application take the card memory WindowServer needs?
// (kernel 0.1.165, amd/native_reserve_pure.h). It asks for card memory in 256 MiB pieces until it has asked for <limit> GiB or a
// request fails, holds it for <hold> seconds, then exits. Expected: the kernel places the pieces in VRAM until only what is kept
// for WindowServer is free (log: "memory kept for WindowServer: VRAM kept free for WindowServer"), the later pieces are built in
// system memory (log: "-> built in SYSTEM memory"), WindowServer goes on opening windows, and at exit the kernel log shows the
// session's memory freed. Keep <limit> a few GiB above the card's size at most: the part past the card is system memory.
//
// The kernel admits an application by what it is, not by its name, so the program has to be one the allow-list service knows:
//   A=~/Applications/N48VramFill.app; mkdir -p "$A/Contents/MacOS"
//   cc -O1 -I<Vulkan headers>/include -o "$A/Contents/MacOS/N48VramFill" vramfill.c
//   an Info.plist in "$A/Contents" with CFBundleExecutable = N48VramFill; wait for "added_later" in /var/log/navi48-apps.log
//   "$A/Contents/MacOS/N48VramFill" /Library/GPUBundles/Navi48Metal.bundle/Contents/Resources/libvulkan_radeon.dylib 15 75
//   rm -rf "$A" afterwards (the service takes the pin away at its next pass)
// Run on an RX 9070 XT (16 GB) on 11 Dec 2026: 52 pieces in VRAM, 8 in system memory, no refusal for WindowServer.
// Kernel 0.1.167 (rule 4, the part kept for sessions that hold little): start it once as above and, while it holds, a second time
// with small pieces: `... N48VramFill <lib> 1 10 32`. Expected: the first is stopped one part earlier (log: "memory kept for small
// applications"), the second gets VRAM for its first pieces (up to the kept part in all) and system memory for the rest.
// Run on 11 Dec 2026 (0.1.167, kept part 241 MiB): first 11520 MiB VRAM + 3840 MiB system memory; second 96 MiB VRAM + 928 MiB
// system memory (WindowServer had taken most of the part meanwhile). The kernel logs the first 8 refusals of each kind only:
// read the "client closed" lines for what each session held.
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static VkDevice dev; static VkPhysicalDevice pd; static PFN_vkAllocateMemory am; static uint32_t mt = 99, heap = 0;
static PFN_vkGetPhysicalDeviceMemoryProperties2 mp2;
static void budget(const char *when) {
    VkPhysicalDeviceMemoryBudgetPropertiesEXT b = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &b };
    if (!mp2) return;
    mp2(pd, &p);
    printf("%s: heap %u size %llu MiB, budget %llu MiB, this process uses %llu MiB\n", when, heap, (unsigned long long)(p.memoryProperties.memoryHeaps[heap].size >> 20),
           (unsigned long long)(b.heapBudget[heap] >> 20), (unsigned long long)(b.heapUsage[heap] >> 20));
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 4) { printf("usage: %s <libvulkan_radeon.dylib> <limit GiB> <hold seconds> [piece MiB, default 256]\n", argv[0]); return 2; }
    const unsigned long long limit = strtoull(argv[2], NULL, 10) << 30; const unsigned hold = (unsigned)atoi(argv[3]);
    if (limit > (24ull << 30)) { printf("limit too large\n"); return 2; }
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL); if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
    int (*setSvc)(const char *) = (int (*)(const char *))dlsym(h, "radv_darwin_set_service_class");
    if (!gipa || !setSvc || setSvc("Navi48Accelerator")) { printf("the library lacks an entry\n"); return 1; }
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "vramfill", .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance inst;
    VkResult r = ((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(&ici, NULL, &inst); if (r) { printf("instance %d\n", r); return 1; }
    uint32_t n = 1; r = ((PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices"))(inst, &n, &pd);
    if (r < 0 || !n) { printf("no device (%d): the kernel did not admit this process\n", r); return 1; }
    VkPhysicalDeviceMemoryProperties mp; ((PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties"))(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) { const VkMemoryPropertyFlags f = mp.memoryTypes[i].propertyFlags;
        if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && !(f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { mt = i; heap = mp.memoryTypes[i].heapIndex; break; } }
    if (mt == 99) { printf("no VRAM-only memory type\n"); return 1; }
    mp2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)gipa(inst, "vkGetPhysicalDeviceMemoryProperties2");
    float pr = 1.0f; VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &pr };
    const char *ext[] = { "VK_EXT_memory_budget" };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = 1, .ppEnabledExtensionNames = ext };
    r = ((PFN_vkCreateDevice)gipa(inst, "vkCreateDevice"))(pd, &di, NULL, &dev);
    if (r) { di.enabledExtensionCount = 0; mp2 = NULL; r = ((PFN_vkCreateDevice)gipa(inst, "vkCreateDevice"))(pd, &di, NULL, &dev); }
    if (r) { printf("device %d\n", r); return 1; }
    am = (PFN_vkAllocateMemory)((PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr"))(dev, "vkAllocateMemory");
    budget("before");
    unsigned long long got = 0; const unsigned long long piece = argc > 4 ? strtoull(argv[4], NULL, 10) : 256ull; unsigned k = 0;
    if (piece < 1ull || piece > 1024ull) { printf("piece size out of range 1..1024 MiB\n"); return 2; }
    const unsigned long long step = piece << 20;
    while (got + step <= limit) {
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = step, .memoryTypeIndex = mt }; VkDeviceMemory m;
        r = am(dev, &ma, NULL, &m);
        if (r != VK_SUCCESS) { printf("request %u (after %llu MiB) failed: %d\n", k + 1, got >> 20, r); break; }
        got += step; k++;
        if (k % 8 == 0 || step < (256ull << 20)) { char w[48]; snprintf(w, sizeof w, "holding %llu MiB", got >> 20); budget(w); }
    }
    char w[64]; snprintf(w, sizeof w, "FULL: holding %llu MiB in %u pieces", got >> 20, k); budget(w);
    for (unsigned s = 0; s < hold; s += 5) { sleep(5); }
    printf("done, exiting (the kernel takes the memory back)\n");
    return 0;
}
