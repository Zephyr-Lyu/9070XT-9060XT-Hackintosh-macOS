// fl.c: raw Vulkan submit -> fence latency on the installed RADV (empty command buffer): vkWaitForFences vs polling vkGetFenceStatus.
// Build as "Resolve". usage: Resolve <libvulkan_radeon.dylib> [n]
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach_time.h>
#include <dispatch/dispatch.h>
#include <pthread.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
int main(int argc, char **argv) {
    int N = argc > 2 ? atoi(argv[2]) : 3000;
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL); if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
    int (*setSvc)(const char *) = (int (*)(const char *))dlsym(h, "radv_darwin_set_service_class");
    if (!gipa || !setSvc || setSvc("Navi48Accelerator")) { printf("no entry\n"); return 1; }
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "fencelat", .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance inst;
    if (((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(&ici, NULL, &inst)) return 1;
    uint32_t n = 1; VkPhysicalDevice pd; ((PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices"))(inst, &n, &pd);
    float pr = 1.0f; VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &pr };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi }; VkDevice dev;
    if (((PFN_vkCreateDevice)gipa(inst, "vkCreateDevice"))(pd, &di, NULL, &dev)) return 1;
    PFN_vkGetDeviceProcAddr g = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
#define F(x) PFN_##x x = (PFN_##x)g(dev, #x)
    F(vkGetDeviceQueue); F(vkCreateCommandPool); F(vkAllocateCommandBuffers); F(vkBeginCommandBuffer); F(vkEndCommandBuffer); F(vkQueueSubmit); F(vkCreateFence); F(vkWaitForFences); F(vkResetFences); F(vkGetFenceStatus); F(vkCreateBuffer); F(vkGetBufferMemoryRequirements); F(vkAllocateMemory); F(vkBindBufferMemory); F(vkCmdFillBuffer); F(vkCmdPipelineBarrier); F(vkResetCommandBuffer); F(vkDestroyFence);
    VkQueue q; vkGetDeviceQueue(dev, 0, 0, &q);
    VkCommandPoolCreateInfo pc = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 }; VkCommandPool pool; vkCreateCommandPool(dev, &pc, NULL, &pool);
    VkCommandBufferAllocateInfo ca = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 }; VkCommandBuffer cb; vkAllocateCommandBuffers(dev, &ca, &cb);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 65536, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT }; VkBuffer buf; vkCreateBuffer(dev, &bci, NULL, &buf);
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(dev, buf, &mr);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = __builtin_ctz(mr.memoryTypeBits) }; VkDeviceMemory mem; vkAllocateMemory(dev, &mai, NULL, &mem); vkBindBufferMemory(dev, buf, mem, 0);
    int extra = argc > 4 ? atoi(argv[4]) : 0;   // extra live allocations (residency list size)
    for (int i = 0; i < extra; i++) { VkMemoryAllocateInfo xa = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = 65536, .memoryTypeIndex = __builtin_ctz(mr.memoryTypeBits) }; VkDeviceMemory xm; vkAllocateMemory(dev, &xa, NULL, &xm); }
    int work = argc > 3 ? atoi(argv[3]) : 0;   // 0 empty, 1 fill, 2 fill + full barrier, 3 two fills + 2 full barriers
    vkBeginCommandBuffer(cb, &bi);
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    for (int w = 0; w < (work == 3 ? 2 : work ? 1 : 0); w++) { vkCmdFillBuffer(cb, buf, 0, 65536, 0x3f800000u); if (work >= 2) vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL); }
    vkEndCommandBuffer(cb);
    printf("work %d: ", work);
    VkFenceCreateInfo fc = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }; VkFence f; vkCreateFence(dev, &fc, NULL, &f);
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    for (int mode = 0; mode < 2; mode++) {
        double sub = 0, tot = 0, mn = 1e9;
        for (int i = -20; i < N; i++) {
            static int newf = -1; if (newf < 0) newf = getenv("NEWFENCE") != NULL;
            double tc = now_us(); if (newf) vkCreateFence(dev, &fc, NULL, &f);
            double t0 = now_us(); vkQueueSubmit(q, 1, &si, f); double t1 = now_us();
            static int hop = -1; if (hop < 0) hop = getenv("HOP") ? atoi(getenv("HOP")) : 0;
            if (hop) {   // our bundle's shape: wait on a serial queue's worker (optionally polling first), then wake the submitting thread
                static dispatch_queue_t cq; if (!cq) cq = dispatch_queue_create("cq", DISPATCH_QUEUE_SERIAL);
                static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER; static int done;
                pthread_mutex_lock(&m); done = 0; pthread_mutex_unlock(&m);
                VkFence ff = f; int pollFirst = hop == 2;
                dispatch_async(cq, ^{ if (pollFirst) while (vkGetFenceStatus(dev, ff) == VK_NOT_READY) {} vkWaitForFences(dev, 1, &ff, VK_TRUE, 2000000000ULL); pthread_mutex_lock(&m); done = 1; pthread_cond_signal(&cv); pthread_mutex_unlock(&m); });
                pthread_mutex_lock(&m); while (!done) pthread_cond_wait(&cv, &m); pthread_mutex_unlock(&m);
            } else if (mode == 0) vkWaitForFences(dev, 1, &f, VK_TRUE, 2000000000ULL); else while (vkGetFenceStatus(dev, f) == VK_NOT_READY) {}
            double t2 = now_us(); if (newf) { vkDestroyFence(dev, f, NULL); } else vkResetFences(dev, 1, &f); (void)tc;
            if (i >= 0) { sub += t1 - t0; tot += t2 - t0; if (t2 - t0 < mn) mn = t2 - t0; }
        }
        printf("%s: submit %.1f us, submit->signalled %.1f us avg (min %.1f)\n", mode ? "poll vkGetFenceStatus" : "vkWaitForFences", sub / N, tot / N, mn);
    }
    return 0;
}
