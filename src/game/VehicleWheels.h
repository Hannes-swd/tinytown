#pragma once

#include "render/RenderTypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace tt {

class Kit;

// Namen der Rad-Bauteile eines Fahrzeugmodells im Kit (vehicle_shapes.py, _axle): Achse 1..3, Seite p (+x) / n (-x)
std::vector<std::string> vehicleWheelPieces(const std::string& model, bool blurred);

// ===========================================================================
// Rollende Räder: Jedes Rad dreht sich genau um den Weg, den seine eigene Radmitte in Rollrichtung
// zurückgelegt hat, geteilt durch den Radradius. Es rutscht also nie, auch nicht in Kurven (außen mehr als
// innen), beim Rückwärtsfahren (andersherum), im Zeitraffer oder im Stand.
// Dreht ein Rad je Bild so weit, dass die Speichen rückwärts zu laufen scheinen, wird das verwischte Rad gezeigt.
// ===========================================================================
class VehicleWheels {
public:
    explicit VehicleWheels(const Kit& kit);
    // Kit-Bauteile, für die es Instanzlisten gibt (gleiche Reihenfolge wie instances)
    const std::vector<int>& pieces() const { return m_pieces; }
    const std::vector<InstanceData>& instances(size_t list) const { return m_lists[list]; }

    void beginFrame();
    // id = Fahrzeug (0 = Ausstellung: steht mit der Drehung showRoll; über 100 = verwischtes Rad)
    void add(uint32_t id, int model, const glm::mat4& car, float steer, int palette, float showRoll = 0.0f);
    void report(float dt); // Test: alle 10 s Rollweg und gefahrenen Weg vergleichen

private:
    struct Wheel {
        int list = 0;
        int blurList = 0;
        glm::vec3 pivot{0.0f}; // Radmitte im Modellraum
        float radius = 0.33f;
        bool front = false;
    };
    struct WheelState {
        glm::vec3 at{0.0f};
        float angle = 0.0f;
    };
    struct State {
        uint32_t frame = 0;
        int model = -1;
        bool blurred = false;
        float perFrame = 0.0f; // geglättete Drehung je Bild (rad)
        std::vector<WheelState> wheels;
    };
    std::vector<std::vector<Wheel>> m_models;
    std::vector<int> m_pieces;
    std::vector<std::vector<InstanceData>> m_lists;
    std::unordered_map<uint32_t, State> m_states;
    uint32_t m_frame = 1;
    struct Check {
        double rolled = 0.0, moved = 0.0, sideways = 0.0;
        float time = 0.0f, worst = 0.0f;
        int jumps = 0, blurred = 0, shown = 0;
    } m_check;
};

} // namespace tt
