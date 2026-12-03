#pragma once

#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstdlib>

// Bricht bei einem Vulkan-Fehler mit Datei und Zeile ab.
#define VK_CHECK(expr)                                                                   \
    do {                                                                                 \
        VkResult vkCheckResult_ = (expr);                                                \
        if (vkCheckResult_ != VK_SUCCESS) {                                              \
            std::fprintf(stderr, "[Vulkan] %s fehlgeschlagen (VkResult %d) in %s:%d\n", \
                         #expr, static_cast<int>(vkCheckResult_), __FILE__, __LINE__);   \
            std::abort();                                                                \
        }                                                                                \
    } while (0)
