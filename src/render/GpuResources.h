#pragma once

#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

namespace tt {

// Buffer im CPU-sichtbaren Speicher, dauerhaft gemappt.
// Für den Anfang reicht das auch für Vertex-/Index-Daten (wenige, kleine Meshes).
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0;
};

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;
};

Buffer createHostBuffer(VmaAllocator allocator, VkDeviceSize size, VkBufferUsageFlags usage);
void destroyBuffer(VmaAllocator allocator, Buffer& buffer);

Image createDepthImage(VmaAllocator allocator, VkDevice device, VkExtent2D extent, VkFormat format,
                       VkImageUsageFlags usage);
void destroyImage(VmaAllocator allocator, VkDevice device, Image& image);

// Layout-Übergang eines Bildes mit Synchronization2.
void transitionImage(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, VkImageLayout from,
                     VkImageLayout to, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                     VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess);

} // namespace tt
