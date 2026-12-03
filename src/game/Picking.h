#pragma once

#include "render/RenderTypes.h"

#include <cmath>
#include <optional>

namespace tt {

struct Ray {
    glm::vec3 origin{0.0f};
    glm::vec3 dir{0.0f, -1.0f, 0.0f};
};

// Mausposition (Fensterkoordinaten) -> Sichtstrahl in die Welt
inline std::optional<Ray> screenRay(const Camera& camera, glm::vec2 mouse, glm::vec2 windowSize) {
    if (windowSize.x <= 0.0f || windowSize.y <= 0.0f) {
        return std::nullopt;
    }
    const float aspect = windowSize.x / windowSize.y;
    const glm::mat4 inv = glm::inverse(cameraProjection(camera, aspect) * cameraView(camera));

    // Vulkan-NDC: y zeigt nach unten (passend zur gespiegelten Projektion), Tiefe 0..1
    const glm::vec2 ndc(mouse.x / windowSize.x * 2.0f - 1.0f, mouse.y / windowSize.y * 2.0f - 1.0f);
    glm::vec4 nearP = inv * glm::vec4(ndc, 0.0f, 1.0f);
    glm::vec4 farP = inv * glm::vec4(ndc, 1.0f, 1.0f);
    nearP /= nearP.w;
    farP /= farP.w;
    return Ray{glm::vec3(nearP), glm::normalize(glm::vec3(farP - nearP))};
}

// Mausposition (Fensterkoordinaten) -> Punkt auf dem Boden (x, z).
inline std::optional<glm::vec2> screenToGround(const Camera& camera, glm::vec2 mouse, glm::vec2 windowSize) {
    const auto ray = screenRay(camera, mouse, windowSize);
    if (!ray || std::abs(ray->dir.y) < 1e-6f) {
        return std::nullopt;
    }
    const float t = -ray->origin.y / ray->dir.y;
    if (t < 0.0f) {
        return std::nullopt; // Blick über den Horizont
    }
    const glm::vec3 hit = ray->origin + ray->dir * t;
    return glm::vec2(hit.x, hit.z);
}

} // namespace tt
