// What RADV on this card offers for (1) VK_FORMAT_A8_UNORM_KHR (maintenance5) and (2) 3D images rendered through 2D_ARRAY_COMPATIBLE views.
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL); if (!h) { printf("dlopen %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr g = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
    int (*ss)(const char *) = (int (*)(const char *))dlsym(h, "radv_darwin_set_service_class"); ss("Navi48Accelerator");
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance in;
    if (((PFN_vkCreateInstance)g(NULL, "vkCreateInstance"))(&ici, NULL, &in)) return 1;
    uint32_t n = 1; VkPhysicalDevice pd; ((PFN_vkEnumeratePhysicalDevices)g(in, "vkEnumeratePhysicalDevices"))(in, &n, &pd);
    uint32_t nx = 0; PFN_vkEnumerateDeviceExtensionProperties ed = (PFN_vkEnumerateDeviceExtensionProperties)g(in, "vkEnumerateDeviceExtensionProperties");
    ed(pd, NULL, &nx, NULL); VkExtensionProperties xs[512]; if (nx > 512) nx = 512; ed(pd, NULL, &nx, xs);
    for (uint32_t i = 0; i < nx; i++) if (strstr(xs[i].extensionName, "maintenance5") || strstr(xs[i].extensionName, "image_2d_view_of_3d") || strstr(xs[i].extensionName, "sliced_view_of_3d")) printf("ext %s\n", xs[i].extensionName);
    PFN_vkGetPhysicalDeviceFormatProperties fp = (PFN_vkGetPhysicalDeviceFormatProperties)g(in, "vkGetPhysicalDeviceFormatProperties");
    VkFormatProperties p; fp(pd, (VkFormat)1000470001, &p);
    printf("A8_UNORM_KHR optimal 0x%x (sampled %d, color attachment %d, blend %d, storage %d)\n", p.optimalTilingFeatures, !!(p.optimalTilingFeatures & 1), !!(p.optimalTilingFeatures & 0x80), !!(p.optimalTilingFeatures & 0x100), !!(p.optimalTilingFeatures & 2));
    PFN_vkGetPhysicalDeviceImageFormatProperties ip = (PFN_vkGetPhysicalDeviceImageFormatProperties)g(in, "vkGetPhysicalDeviceImageFormatProperties");
    int fs[] = { 9,16,37,43,44,50,64,58,122,76,83,97,100,103,109,70,77,91,10,38,13,74,98,101,107,41,95,99,96,1000470001 };
    for (unsigned i = 0; i < sizeof fs / sizeof fs[0]; i++) {
        VkImageFormatProperties r; VkResult rr = ip(pd, (VkFormat)fs[i], VK_IMAGE_TYPE_3D, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT, &r);
        if (rr) printf("vkformat %d 3D + colour attachment + 2D_ARRAY_COMPATIBLE: %d (max %ux%ux%u, mips %u)\n", fs[i], rr, r.maxExtent.width, r.maxExtent.height, r.maxExtent.depth, r.maxMipLevels);
    }
    return 0;
}
