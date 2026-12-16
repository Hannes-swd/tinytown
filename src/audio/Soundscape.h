#pragma once

#include <glm/glm.hpp>

#include <vector>

namespace tt {

class Audio;
struct VehicleView;
struct RailCrossing;

// Stadtgeräusche je nach Kamera: nah Verkehr, Schritte und Wind; fern Wind, Kirchenglocken und Stille.
// Dazu Martinshorn (nächstes Einsatzfahrzeug mit Blaulicht) und Bahnübergangs-Glocke.
class Soundscape {
public:
    struct Input {
        glm::vec3 eye{0.0f};
        glm::vec3 target{0.0f};
        float distance = 100.0f; // Kamera-Abstand zum Ziel (Zoom)
        float hour = 12.0f;
        bool paused = false;     // Spieltempo 0: Glocken schweigen
        bool walking = false;    // Ego-Modus
        float walkSpeed = 0.0f;  // m/s, für eigene Schritte
        int peopleNear = 0;      // Leute im Umkreis des Blickpunkts
        float wind = 0.3f;       // Wetter: Wind 0..1
        const std::vector<VehicleView>* vehicles = nullptr;
        const std::vector<RailCrossing>* crossings = nullptr;
    };

    void update(Audio& audio, const Input& in, float dt);

private:
    int m_lastHour = -1;
    int m_strikesLeft = 0;
    float m_strikeWait = 0.0f;
    float m_farBellWait = 30.0f;
    float m_stepWait = 0.0f;
    uint32_t m_rng = 777u;
};

} // namespace tt
