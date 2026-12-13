#pragma once

#include "render/RenderTypes.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <functional>

union SDL_Event;

namespace tt {

// Orbit-Kamera wie bei einem Diorama auf dem Tisch:
// Man schaut immer auf einen Punkt am Boden und kreist darum.
//
//   Rechte Maustaste ziehen   drehen und neigen
//   Mittlere Maustaste ziehen verschieben (Boden "greifen")
//   Mausrad                   zoomen
//   W A S D / Pfeiltasten     verschieben
//   Q / E                     drehen
//   R / F                     neigen
//
// Die linke Maustaste bleibt frei für das Bauen (ab Schritt 4).
class CameraController {
public:
    CameraController();

    // Kamera sofort (ohne Nachziehen) auf eine Ansicht setzen.
    void setView(glm::vec3 target, float yaw, float pitch, float distance);

    void handleEvent(const SDL_Event& event);
    void update(float dt);

    // Kollision: liefert für eine Bodenstelle (x, z), wie hoch die Kamera dort mindestens sein muss
    // (über dem Dach eines Hauses, sonst 0). Die Kamera wird dann sanft angehoben, nie herangezogen.
    using Collider = std::function<float(glm::vec2 groundPos)>;
    void setCollider(Collider collider) { m_collider = std::move(collider); }
    // Bodenhöhe (Gelände): der Blickpunkt folgt ihr weich
    void setGround(Collider ground) { m_ground = std::move(ground); }

    Camera camera() const;
    float distance() const { return m_current.distance; }
    // Sichtweite um das Kameraziel bei dieser Entfernung (Fern-Landschaft, Dunst-Rand, Fernebene)
    static float viewRadius(float distance) { return std::max(700.0f, distance * 2.5f + 400.0f); }
    // Ziel-Ansicht (für den Spielstand)
    void view(glm::vec3& target, float& yaw, float& pitch, float& distance) const {
        target = m_goal.target;
        yaw = m_goal.yaw;
        pitch = m_goal.pitch;
        distance = m_goal.distance;
    }

private:
    struct State {
        glm::vec3 target{0.0f};
        float yaw = 0.0f;   // Winkel um die Hochachse
        float pitch = 0.0f; // Neigung über dem Boden
        float distance = 0.0f;
    };

    glm::vec3 groundForward(float yaw) const;
    glm::vec3 groundRight(float yaw) const;
    void clampGoal();

    State m_goal;    // wohin die Kamera will
    State m_current; // wo sie gerade ist (weich nachgezogen)

    glm::vec3 lookPoint() const;     // Punkt, um den die Kamera kreist (etwas über dem Boden)
    glm::vec3 orbitDirection() const; // Richtung vom Blickpunkt zur Kamera

    bool m_rotating = false;
    bool m_panning = false;
    Collider m_collider;
    Collider m_ground;
    float m_lift = 0.0f; // aktuelles Anheben über Häuser
};

} // namespace tt
