#include "render/VulkanContext.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstdio>
#include <stdexcept>
#include <string>

namespace tt {

namespace {

#ifdef NDEBUG
constexpr bool kEnableValidation = false;
#else
constexpr bool kEnableValidation = true;
#endif

template <typename T>
T unwrap(vkb::Result<T> result, const char* what) {
    if (!result) {
        throw std::runtime_error(std::string(what) + ": " + result.error().message());
    }
    return result.value();
}

} // namespace

VulkanContext::VulkanContext(SDL_Window* window) : m_window(window) {
    // --- Instance ---------------------------------------------------------
    vkb::InstanceBuilder instanceBuilder;
    instanceBuilder.set_app_name("TinyTown")
        .set_engine_name("TinyTown")
        .require_api_version(1, 3, 0)
        .request_validation_layers(kEnableValidation)
        .use_default_debug_messenger();

    // Surface-Extensions, die SDL für dieses Fenster braucht
    Uint32 sdlExtCount = 0;
    const char* const* sdlExts = SDL_Vulkan_GetInstanceExtensions(&sdlExtCount);
    for (Uint32 i = 0; i < sdlExtCount; ++i) {
        instanceBuilder.enable_extension(sdlExts[i]);
    }

    m_instance = unwrap(instanceBuilder.build(), "Vulkan-Instance");

    // --- Surface ----------------------------------------------------------
    if (!SDL_Vulkan_CreateSurface(m_window, m_instance.instance, nullptr, &m_surface)) {
        throw std::runtime_error(std::string("SDL_Vulkan_CreateSurface: ") + SDL_GetError());
    }

    // --- GPU auswählen ----------------------------------------------------
    // Vulkan 1.3: Dynamic Rendering (keine RenderPass-Objekte) und Synchronization2.
    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features13.dynamicRendering = VK_TRUE;
    features13.synchronization2 = VK_TRUE;
    features13.shaderDemoteToHelperInvocation = VK_TRUE; // "discard" in Shadern (in 1.3 immer vorhanden)

    VkPhysicalDeviceFeatures features{};
    features.shaderClipDistance = VK_TRUE; // Bauanimation: Schatten wachsender Häuser abschneiden

    vkb::PhysicalDeviceSelector selector{m_instance};
    m_physicalDevice = unwrap(selector.set_minimum_version(1, 3)
                                  .set_required_features(features)
                                  .set_required_features_13(features13)
                                  .set_surface(m_surface)
                                  .prefer_gpu_device_type(vkb::PreferredDeviceType::discrete)
                                  .select(),
                              "GPU-Auswahl");

    std::printf("[TinyTown] GPU: %s\n", m_physicalDevice.properties.deviceName);

    // --- Logical Device ---------------------------------------------------
    vkb::DeviceBuilder deviceBuilder{m_physicalDevice};
    m_device = unwrap(deviceBuilder.build(), "Vulkan-Device");

    m_graphicsQueue = unwrap(m_device.get_queue(vkb::QueueType::graphics), "Grafik-Queue");
    m_graphicsQueueFamily = unwrap(m_device.get_queue_index(vkb::QueueType::graphics), "Grafik-Queue-Index");

    // --- Speicherverwaltung (VMA) -----------------------------------------
    VmaAllocatorCreateInfo allocatorInfo{};
    allocatorInfo.vulkanApiVersion = VK_API_VERSION_1_3;
    allocatorInfo.instance = m_instance.instance;
    allocatorInfo.physicalDevice = m_physicalDevice.physical_device;
    allocatorInfo.device = m_device.device;
    if (vmaCreateAllocator(&allocatorInfo, &m_allocator) != VK_SUCCESS) {
        throw std::runtime_error("VMA-Allocator konnte nicht erstellt werden");
    }

    createSwapchain(VK_NULL_HANDLE);
}

VulkanContext::~VulkanContext() {
    if (m_device.device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_device.device);
    }
    destroySwapchainViews();
    vkb::destroy_swapchain(m_swapchain);
    vmaDestroyAllocator(m_allocator);
    vkb::destroy_device(m_device);
    vkb::destroy_surface(m_instance, m_surface);
    vkb::destroy_instance(m_instance);
}

void VulkanContext::createSwapchain(VkSwapchainKHR oldSwapchain) {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(m_window, &width, &height);

    vkb::SwapchainBuilder builder{m_device, m_surface};
    m_swapchain = unwrap(builder
                             .set_desired_format({VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
                             .set_desired_present_mode(g_presentImmediate ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR) // VSync
                             .add_fallback_present_mode(VK_PRESENT_MODE_FIFO_KHR)
                             .set_desired_extent(static_cast<uint32_t>(width), static_cast<uint32_t>(height))
                             .set_old_swapchain(oldSwapchain)
                             .build(),
                         "Swapchain");

    m_swapchainImages = unwrap(m_swapchain.get_images(), "Swapchain-Images");
    m_swapchainImageViews = unwrap(m_swapchain.get_image_views(), "Swapchain-ImageViews");
}

void VulkanContext::destroySwapchainViews() {
    if (!m_swapchainImageViews.empty()) {
        m_swapchain.destroy_image_views(m_swapchainImageViews);
        m_swapchainImageViews.clear();
    }
    m_swapchainImages.clear();
}

void VulkanContext::recreateSwapchain() {
    vkDeviceWaitIdle(m_device.device);

    vkb::Swapchain old = m_swapchain;
    destroySwapchainViews();
    createSwapchain(old.swapchain);
    vkb::destroy_swapchain(old);
}

} // namespace tt
