// BO handle race probe (22 Nov 2026). Loads a given libvulkan_radeon.dylib directly and has several threads allocate and free device-local memory.
// With the race in acd_bo_free (kernel free BEFORE the handle leaves Mesa's table) a concurrent allocation gets the same handle back, is treated as
// "kext returned BO handle twice", fails and leaves the kernel BO without an owner. Prints failures and the free VRAM before / after.
// Build as "Resolve" (allow-listed).  usage: Resolve <libvulkan_radeon.dylib> [threads] [iterations] [MiB]
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <string.h>
static VkDevice dev; static uint32_t mt; static VkDeviceSize sz; static int IT; static _Atomic long fails, oks;
static PFN_vkAllocateMemory am; static PFN_vkFreeMemory fm;
static int hostType = -1;
static void *workHost(void *a) { (void)a;   // host-pointer imports (newBufferWithBytesNoCopy's path), 12550144 B like a 4K NV12 frame
    const size_t len = 12550144; void *p = NULL; if (posix_memalign(&p, 4096, len)) return NULL; memset(p, 1, len);
    for (int i = 0; i < IT; i++) {
        VkImportMemoryHostPointerInfoEXT imp = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = p };
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp, .allocationSize = len, .memoryTypeIndex = (uint32_t)hostType }; VkDeviceMemory m;
        VkResult r = am(dev, &ma, NULL, &m);
        if (r != VK_SUCCESS) { fails++; continue; }
        oks++; fm(dev, m, NULL);
    }
    free(p); return NULL; }
static void *work(void *a) { (void)a;
    for (int i = 0; i < IT; i++) {
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = sz, .memoryTypeIndex = mt }; VkDeviceMemory m;
        VkResult r = am(dev, &ma, NULL, &m);
        if (r != VK_SUCCESS) { fails++; continue; }
        oks++; fm(dev, m, NULL);
    }
    return NULL; }
static void vram(const char *w) { printf("%-28s ", w); fflush(stdout); system("$HOME/rdna4-build/lol-test/vram/Resolve | sed -E 's/ \\| cap.*//'"); }
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    const int T = argc > 2 ? atoi(argv[2]) : 6; IT = argc > 3 ? atoi(argv[3]) : 2000; sz = (VkDeviceSize)(argc > 4 ? atoi(argv[4]) : 32) << 20;
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL); if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
    int (*setSvc)(const char *) = (int (*)(const char *))dlsym(h, "radv_darwin_set_service_class");
    if (!gipa || !setSvc || setSvc("Navi48Accelerator")) { printf("no entry / setter\n"); return 1; }
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "borace", .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance inst;
    VkResult r = ((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(&ici, NULL, &inst); if (r) { printf("instance %d\n", r); return 1; }
    uint32_t n = 1; VkPhysicalDevice pd; r = ((PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices"))(inst, &n, &pd); if (r < 0 || !n) { printf("no device %d\n", r); return 1; }
    VkPhysicalDeviceMemoryProperties mp; ((PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties"))(pd, &mp);
    mt = 99; for (uint32_t i = 0; i < mp.memoryTypeCount; i++) if (mp.memoryTypes[i].propertyFlags == VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) { mt = i; break; }
    if (mt == 99) { printf("no device-local type\n"); return 1; }
    float pr = 1.0f; VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &pr };
    const char *exts[] = { "VK_EXT_external_memory_host" };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = 1, .ppEnabledExtensionNames = exts };
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) if ((mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) == (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) { hostType = (int)i; break; }
    r = ((PFN_vkCreateDevice)gipa(inst, "vkCreateDevice"))(pd, &di, NULL, &dev); if (r) { printf("device %d\n", r); return 1; }
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    am = (PFN_vkAllocateMemory)gdpa(dev, "vkAllocateMemory"); fm = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    vram("before");
    pthread_t th[32]; for (int i = 0; i < T && i < 32; i++) pthread_create(&th[i], NULL, (i & 1) ? workHost : work, NULL);
    for (int i = 0; i < T && i < 32; i++) pthread_join(th[i], NULL);
    printf("%d threads (odd ones import host memory) x %d x %llu MiB: ok %ld, FAILED %ld\n", T, IT, (unsigned long long)(sz >> 20), (long)oks, (long)fails);
    vram("after (all freed)");
    return 0;
}
