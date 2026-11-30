/* M108: one pool-slot publication, including clearing its storage descriptor.
 * The pool/registry locks keep ownership stable; the caller holds the heap lock.
 * No call from the ordinary per-resource publication or descriptor-write path.
 */
#ifndef N48_M4VIEW108_VK_H
#define N48_M4VIEW108_VK_H
#include "n48_m3heap.h"
#include <vulkan/vulkan.h>
static inline void n48m108_view_write(VkDevice device,VkDescriptorSet set,n48m3h_pub *pub,
                                     uint64_t handle,VkImageView sampled,VkImageView storage,
                                     VkImageLayout layout,VkImageView dummy,VkImageView storageDummy,
                                     int hasStorage) {
    VkDescriptorImageInfo images[2]={
        {.imageView=sampled?sampled:dummy,.imageLayout=sampled?layout:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {.imageView=storage?storage:storageDummy,.imageLayout=VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet writes[2]={
        {.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.dstBinding=N48M3H_BIND_TEX,
         .dstArrayElement=n48m3h_slot(handle,0),.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,.pImageInfo=images},
        {.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.dstBinding=N48M3H_BIND_STORAGE,
         .dstArrayElement=n48m3h_slot(handle,0),.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,.pImageInfo=images+1}};
    vkUpdateDescriptorSets(device,hasStorage?2:1,writes,0,NULL);
    n48m3h_pub_set(pub,handle);
}
#endif
