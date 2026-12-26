#pragma once

#include "game/FirstPerson.h"
#include "game/People.h"
#include "game/Traffic.h"

#include <cstdint>
#include <vector>

union SDL_Event;

namespace tt {

// ===========================================================================
// Eigenes Auto im Ego-Modus: hinstellen, einsteigen (Figur geht zur Tür, Kamera fliegt langsam in die
// 3. Person), selbst fahren, wieder aussteigen. Gefahren wird mit einem Einspurmodell um die Hinterachse,
// Kollision mit der WalkWorld (Wände, Pfosten, Wasser), Fahrzeugen und Leuten.
// ===========================================================================
class PlayerCar {
public:
    static constexpr uint32_t kId = 0x7e000001u; // eindeutige Fahrzeug-Nummer (Räder, Türen, Licht)

    enum class Phase : uint8_t { None, Parked, Boarding, Driving, Leaving };
    struct Input {
        float throttle = 0.0f; // + Gas, - Bremse/rückwärts
        float steer = 0.0f;    // + rechts
        bool handbrake = false;
    };

    PlayerCar();
    // Tür-Mitte (Modell-z) je Modell; Modelle ohne Eintrag stehen nicht zur Wahl
    void setDoor(int model, float z);

    Phase phase() const { return m_phase; }
    bool present() const { return m_phase != Phase::None; }
    bool inside() const { return m_phase >= Phase::Boarding; } // Kamera und Tasten gehören dem Auto
    bool driving() const { return m_phase == Phase::Driving; }

    // Auto neben den Spieler stellen; steht es schon dicht bei ihm, kommt an derselben Stelle das nächste Modell
    bool spawn(glm::vec3 feet, float yaw, const WalkWorld& world, const std::vector<FirstPerson::Box>& boxes);
    void remove();
    bool canEnter(glm::vec3 feet) const;
    void enter(glm::vec3 feet, const Camera& from, const WalkWorld& world);
    void requestExit() { m_wantOut = m_phase == Phase::Driving; }

    void handleEvent(const SDL_Event& event); // Maus: Kamera um das Auto drehen
    static Input keyboard();
    // true = gerade fertig ausgestiegen (exitFeet/exitYaw gelten)
    bool update(float dt, const WalkWorld& world, const std::vector<FirstPerson::Circle>& people,
                const std::vector<FirstPerson::Box>& boxes, const Input& input);
    glm::vec3 exitFeet() const { return m_figPos; }
    float exitYaw() const { return m_exitYaw; }

    Camera camera() const;
    VehicleView view() const;
    Traffic::Box box() const;
    FirstPerson::Box solid() const; // für den Spieler zu Fuß
    People::PlayerFigure figure() const;
    glm::vec3 position() const;
    glm::vec2 velocity() const;
    float speed() const { return m_v; }
    const char* name() const;

private:
    glm::vec2 fwd() const { return {std::sin(m_h), std::cos(m_h)}; }
    glm::vec2 left() const { return {std::cos(m_h), -std::sin(m_h)}; }
    float length() const;
    float width() const;
    bool fits(glm::vec2 c, float h, float y, const WalkWorld& world, const std::vector<FirstPerson::Box>& boxes) const;
    void place(glm::vec2 c, float h, const WalkWorld& world, float y);
    void setDoorSide(float side);
    bool doorFree(float side, const WalkWorld& world) const;
    void drive(float dt, const WalkWorld& world, const std::vector<FirstPerson::Circle>& people,
               const std::vector<FirstPerson::Box>& boxes, const Input& in);
    void settle(float dt, const WalkWorld& world);
    Camera chase() const;
    void updateChase(float dt, const WalkWorld& world);

    Phase m_phase = Phase::None;
    std::vector<int> m_models;
    std::vector<float> m_doorZ; // je Katalog-Modell
    size_t m_pick = 0;
    bool m_chosen = false;
    int m_model = 0;
    int m_palette = 0;
    uint32_t m_rng = 0x2545f491u;

    // Lage: Mitte, Richtung (0 = +z), Höhe an Vorder- und Hinterachse, Querneigung
    glm::vec2 m_c{0.0f};
    float m_h = 0.0f;
    float m_yF = 0.0f, m_yR = 0.0f;
    float m_vyF = 0.0f, m_vyR = 0.0f;
    float m_roll = 0.0f;
    float m_v = 0.0f;
    float m_steer = 0.0f;
    bool m_braking = false;
    bool m_wantOut = false;

    // Figur beim Ein-/Aussteigen
    float m_side = 1.0f;   // Tür: +1 links (Fahrer), -1 rechts
    float m_t = 0.0f;      // Zeit in der Phase
    float m_doorT = -1.0f; // Zeit an der Tür (< 0: geht noch hin)
    glm::vec3 m_figPos{0.0f};
    float m_figHeading = 0.0f;
    float m_figSpeed = 0.0f;
    std::vector<glm::vec2> m_walk;
    size_t m_walkI = 0;
    glm::vec2 m_spot{0.0f}, m_sideDir{1.0f, 0.0f};
    float m_exitYaw = 0.0f;

    // Kamera: Flug von m_from zur Verfolgerkamera bzw. zurück zum Kopf
    Camera m_from;
    float m_flyT = 0.0f, m_flyLen = 0.0f;
    float m_camH = 0.0f;
    float m_orbitYaw = 0.0f, m_orbitPitch = 0.0f, m_mouseIdle = 10.0f;
    float m_camDist = 7.0f;
    bool m_camSnap = true; // Abstand beim ersten Bild sofort richtig setzen
};

} // namespace tt
