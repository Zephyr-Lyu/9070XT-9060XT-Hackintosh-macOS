// bocount.c (26 Nov 2026): how many BOs can one client hold? Loads a given libvulkan_radeon.dylib directly, allocates device-local
// memories of 64 KiB and KEEPS them until one fails or the target is reached, then frees every one and does it a second time (the
// table must be reusable). Built as "Resolve" (allow-listed).   usage: Resolve <libvulkan_radeon.dylib> [target, default 12000]
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    const int target = argc > 2 ? atoi(argv[2]) : 12000;
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL); if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
    int (*setSvc)(const char *) = (int (*)(const char *))dlsym(h, "radv_darwin_set_service_class");
    if (!gipa || !setSvc || setSvc("Navi48Accelerator")) { printf("no entry / setter\n"); return 1; }
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "bocount", .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance inst;
    VkResult r = ((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(&ici, NULL, &inst); if (r) { printf("instance %d\n", r); return 1; }
    uint32_t n = 1; VkPhysicalDevice pd; r = ((PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices"))(inst, &n, &pd); if (r < 0 || !n) { printf("no device %d\n", r); return 1; }
    VkPhysicalDeviceMemoryProperties mp; ((PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties"))(pd, &mp);
    uint32_t mt = 99; for (uint32_t i = 0; i < mp.memoryTypeCount; i++) if (mp.memoryTypes[i].propertyFlags == VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) { mt = i; break; }
    if (mt == 99) { printf("no device-local type\n"); return 1; }
    float pr = 1.0f; VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &pr };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi }; VkDevice dev;
    r = ((PFN_vkCreateDevice)gipa(inst, "vkCreateDevice"))(pd, &di, NULL, &dev); if (r) { printf("device %d\n", r); return 1; }
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkAllocateMemory am = (PFN_vkAllocateMemory)gdpa(dev, "vkAllocateMemory"); PFN_vkFreeMemory fm = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    VkDeviceMemory *m = calloc((size_t)target, sizeof *m);
    for (int round = 1; round <= 2; round++) {
        int got = 0; VkResult last = VK_SUCCESS;
        for (; got < target; got++) {
            VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = 65536, .memoryTypeIndex = mt };
            last = am(dev, &ma, NULL, &m[got]); if (last != VK_SUCCESS) break;
        }
        printf("round %d: held %d of %d memories at once%s (last result %d)\n", round, got, target, got == target ? " = TARGET REACHED" : " = REFUSED there", last); fflush(stdout);
        for (int i = 0; i < got; i++) fm(dev, m[i], NULL);
    }
    ((PFN_vkDestroyDevice)gdpa(dev, "vkDestroyDevice"))(dev, NULL);
    printf("done\n"); return 0;
}
