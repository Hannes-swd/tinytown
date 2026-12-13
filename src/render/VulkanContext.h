#pragma once

#include <VkBootstrap.h>
#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

struct SDL_Window;

namespace tt {

// Test (--novsync): Bilder sofort zeigen statt auf den Bildschirm zu warten (Bildrate messen)
inline bool g_presentImmediate = false;

// Besitzt Instance, Surface, Device und Swapchain.
// Alles, was nur einmal pro Programm (oder pro Fenstergröße) existiert.
class VulkanContext {
public:
    explicit VulkanContext(SDL_Window* window);
    ~VulkanContext();

    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    // Neu erzeugen nach Größenänderung oder VK_ERROR_OUT_OF_DATE_KHR.
    void recreateSwapchain();

    VkInstance instance() const { return m_instance.instance; }
    VkDevice device() const { return m_device.device; }
    VkPhysicalDevice physicalDevice() const { return m_physicalDevice.physical_device; }
    VkQueue graphicsQueue() const { return m_graphicsQueue; }
    uint32_t graphicsQueueFamily() const { return m_graphicsQueueFamily; }
    VmaAllocator allocator() const { return m_allocator; }

    VkSwapchainKHR swapchain() const { return m_swapchain.swapchain; }
    VkFormat swapchainFormat() const { return m_swapchain.image_format; }
    VkExtent2D swapchainExtent() const { return m_swapchain.extent; }
    const std::vector<VkImage>& swapchainImages() const { return m_swapchainImages; }
    const std::vector<VkImageView>& swapchainImageViews() const { return m_swapchainImageViews; }

private:
    void createSwapchain(VkSwapchainKHR oldSwapchain);
    void destroySwapchainViews();

    SDL_Window* m_window = nullptr;

    vkb::Instance m_instance;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    vkb::PhysicalDevice m_physicalDevice;
    vkb::Device m_device;

    VkQueue m_graphicsQueue = VK_NULL_HANDLE;
    uint32_t m_graphicsQueueFamily = 0;
    VmaAllocator m_allocator = VK_NULL_HANDLE;

    vkb::Swapchain m_swapchain;
    std::vector<VkImage> m_swapchainImages;
    std::vector<VkImageView> m_swapchainImageViews;
};

} // namespace tt
