#include "game/CameraController.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

constexpr float kMinPitch = glm::radians(8.0f);
constexpr float kMaxPitch = glm::radians(89.0f);
constexpr float kMinDistance = 4.0f;
constexpr float kMaxDistance = 12000.0f; // praktisch unbegrenzt (Fern-Landschaft wächst mit)

constexpr float kMouseRotateSpeed = 0.006f; // Radiant pro Pixel
constexpr float kMousePanSpeed = 0.0016f;   // Anteil der Entfernung pro Pixel
constexpr float kKeyPanSpeed = 0.9f;        // Anteil der Entfernung pro Sekunde
constexpr float kKeyRotateSpeed = 1.6f;     // Radiant pro Sekunde
constexpr float kKeyPitchSpeed = 1.0f;      // Radiant pro Sekunde
constexpr float kZoomStep = 0.87f;          // pro Mausrad-Raste
constexpr float kSmoothing = 12.0f;         // höher = schneller am Ziel

float approach(float current, float goal, float t) { return current + (goal - current) * t; }

} // namespace

CameraController::CameraController() {
    m_goal.target = glm::vec3(0.0f, 0.0f, 0.0f);
    m_goal.yaw = 0.6f;
    m_goal.pitch = glm::radians(33.0f);
    m_goal.distance = 30.0f;
    m_current = m_goal;
}

void CameraController::setView(glm::vec3 target, float yaw, float pitch, float distance) {
    m_goal.target = target;
    m_goal.yaw = yaw;
    m_goal.pitch = pitch;
    m_goal.distance = distance;
    clampGoal();
    m_current = m_goal;
    m_lift = 0.0f;
}

glm::vec3 CameraController::groundForward(float yaw) const {
    // Blickrichtung auf den Boden projiziert (von der Kamera zum Ziel)
    return glm::vec3(-std::cos(yaw), 0.0f, -std::sin(yaw));
}

glm::vec3 CameraController::groundRight(float yaw) const {
    const glm::vec3 f = groundForward(yaw);
    return glm::vec3(-f.z, 0.0f, f.x); // cross(f, up)
}

void CameraController::clampGoal() {
    m_goal.pitch = std::clamp(m_goal.pitch, kMinPitch, kMaxPitch);
    m_goal.distance = std::clamp(m_goal.distance, kMinDistance, kMaxDistance);
}

void CameraController::handleEvent(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (event.button.button == SDL_BUTTON_RIGHT) {
            m_rotating = down;
        } else if (event.button.button == SDL_BUTTON_MIDDLE) {
            m_panning = down;
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        const float dx = event.motion.xrel;
        const float dy = event.motion.yrel;
        if (m_rotating) {
            m_goal.yaw += dx * kMouseRotateSpeed;
            m_goal.pitch += dy * kMouseRotateSpeed;
        } else if (m_panning) {
            // Boden "greifen": Welt folgt der Maus
            const float k = m_goal.distance * kMousePanSpeed;
            m_goal.target -= groundRight(m_goal.yaw) * dx * k;
            m_goal.target += groundForward(m_goal.yaw) * dy * k;
        }
        clampGoal();
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        float steps = event.wheel.y;
        if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
            steps = -steps;
        }
        m_goal.distance *= std::pow(kZoomStep, steps);
        clampGoal();
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        m_rotating = false;
        m_panning = false;
        break;
    default:
        break;
    }
}

void CameraController::update(float dt) {
    const bool* keys = SDL_GetKeyboardState(nullptr);

    // --- Tastatur ---
    glm::vec2 move(0.0f);
    if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP]) move.y += 1.0f;
    if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN]) move.y -= 1.0f;
    if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) move.x += 1.0f;
    if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]) move.x -= 1.0f;
    if (move != glm::vec2(0.0f)) {
        move = glm::normalize(move) * (m_goal.distance * kKeyPanSpeed * dt);
        m_goal.target += groundForward(m_goal.yaw) * move.y + groundRight(m_goal.yaw) * move.x;
    }

    if (keys[SDL_SCANCODE_Q]) m_goal.yaw -= kKeyRotateSpeed * dt;
    if (keys[SDL_SCANCODE_E]) m_goal.yaw += kKeyRotateSpeed * dt;
    if (keys[SDL_SCANCODE_R]) m_goal.pitch += kKeyPitchSpeed * dt;
    if (keys[SDL_SCANCODE_F]) m_goal.pitch -= kKeyPitchSpeed * dt;
    clampGoal();

    // --- Weich nachziehen (bildratenunabhängig) ---
    const float t = 1.0f - std::exp(-kSmoothing * dt);
    m_current.target = glm::mix(m_current.target, m_goal.target, t);
    m_current.yaw = approach(m_current.yaw, m_goal.yaw, t);
    m_current.pitch = approach(m_current.pitch, m_goal.pitch, t);
    // Zoom logarithmisch interpolieren, damit nah und fern gleich weich wirkt
    m_current.distance = std::exp(approach(std::log(m_current.distance), std::log(m_goal.distance), t));
    // Blickpunkt auf der Geländehöhe (Hügel)
    if (m_ground) {
        const float gy = m_ground(glm::vec2(m_current.target.x, m_current.target.z));
        m_goal.target.y = gy;
        m_current.target.y = approach(m_current.target.y, gy, 1.0f - std::exp(-6.0f * dt));
    }

    // Nicht in Häuser fliegen: Steht die Kamera tief neben/über einem Haus, wird sie sanft
    // über das Dach gehoben. Häuser zwischen Kamera und Blickpunkt stören nicht (kein Heranziehen).
    float need = 0.0f;
    if (m_collider) {
        const glm::vec3 eye = lookPoint() + orbitDirection() * m_current.distance;
        need = std::max(m_collider(glm::vec2(eye.x, eye.z)) - eye.y, 0.0f);
    }
    // hoch schnell (damit man nicht durch die Wand sieht), runter langsam und weich
    const float rate = need > m_lift ? 14.0f : 3.0f;
    m_lift = approach(m_lift, need, 1.0f - std::exp(-rate * dt));
}

glm::vec3 CameraController::lookPoint() const { return m_current.target + glm::vec3(0.0f, 1.2f, 0.0f); }

glm::vec3 CameraController::orbitDirection() const {
    const State& s = m_current;
    return {std::cos(s.pitch) * std::cos(s.yaw), std::sin(s.pitch), std::cos(s.pitch) * std::sin(s.yaw)};
}

Camera CameraController::camera() const {
    Camera cam;
    cam.target = m_current.target;
    cam.eye = lookPoint() + orbitDirection() * m_current.distance + glm::vec3(0.0f, m_lift, 0.0f);
    cam.fovY = glm::radians(35.0f);
    const float d = m_current.distance;
    cam.nearZ = std::clamp(d * 0.01f, 0.5f, 80.0f);
    cam.farZ = viewRadius(d) + d + 300.0f;
    return cam;
}

} // namespace tt
