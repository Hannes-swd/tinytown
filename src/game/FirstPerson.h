#pragma once

#include "geometry/Mesh.h"
#include "render/RenderTypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

union SDL_Event;

namespace tt {

class Terrain;
class LotCollection;
class Kit;

// Kollisionswelt für den Ego-Modus: die Dreiecke aller festen Dinge (Häuser, Grundstücke, Straßen,
// Brücken, Bauteile wie Bäume, Laternen, Zäune ...) in einem Umkreis um den Spieler, einsortiert in
// ein 2-m-Raster. Flächen, deren Normale nach oben zeigt, tragen (Böden, Treppenstufen, Bordsteine),
// steile Flächen sind Wände. Das Gelände selbst kommt direkt aus Terrain::heightAt.
class WalkWorld {
public:
    // meshes: feste Meshes in Weltkoordinaten; perPiece: Instanzen je Kit-Bauteil (wie gezeichnet)
    void rebuild(glm::vec2 center, float radius, const Terrain& terrain, const LotCollection& lots,
                 std::span<const MeshData* const> meshes, const Kit& kit,
                 const std::vector<std::vector<InstanceData>>& perPiece);
    // Dasselbe verteilt auf mehrere Bilder: begin() richtet ein, step() arbeitet höchstens budgetMs
    // und liefert true, wenn fertig. Die Daten (Meshes, perPiece) müssen bis dahin leben; ändern sie
    // sich, neu mit begin() anfangen.
    void begin(glm::vec2 center, float radius, const Terrain& terrain, const LotCollection& lots,
               std::span<const MeshData* const> meshes, const Kit& kit,
               const std::vector<std::vector<InstanceData>>& perPiece);
    bool step(double budgetMs);
    bool building() const { return m_building; }
    void cancel() { m_building = false; m_jobMeshes.clear(); }
    bool valid() const { return m_terrain != nullptr && !m_building; }
    glm::vec2 center() const { return m_center; }
    float radius() const { return m_radius; }

    // Höhe, auf der man bei p steht, wenn die Füße auf feetY sind (Böden bis maxStep darüber zählen).
    // water = true: dort ist offenes Wasser (kein Boden darüber)
    float groundAt(glm::vec2 p, float feetY, float maxStep, bool* water = nullptr) const;
    // Spieler (Kreis) aus Wänden schieben, die zwischen Stufenhöhe und Kopf liegen
    void pushOut(glm::vec2& p, float feetY, float maxStep, float bodyHeight, float radius) const;
    // Steckt etwas zwischen Stufenhöhe und Kopf direkt über p (niedrige Decke, Tisch, Dach)?
    bool headBlocked(glm::vec2 p, float feetY, float maxStep, float bodyHeight) const;

    size_t floorCount() const { return m_floors.size(); }
    size_t wallCount() const { return m_walls.size(); }
    double buildMs() const { return m_buildMs; }
    double meshMs() const { return m_meshMs; } // davon die festen Meshes

private:
    struct Floor {
        glm::vec3 a, b, c;
    };
    struct Wall {
        glm::vec2 a, b;
        float y0, y1;
    };
    int binOf(glm::vec2 p) const; // -1 = außerhalb
    void addFloor(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c);
    void addWall(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c);
    void addTriangle(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c);

    const Terrain* m_terrain = nullptr;
    glm::vec2 m_center{0.0f};
    float m_radius = 0.0f;
    glm::vec2 m_origin{0.0f};
    int m_side = 0;
    static constexpr float kBin = 2.0f;
    std::vector<Floor> m_floors;
    std::vector<Wall> m_walls;
    std::vector<std::vector<uint32_t>> m_floorBins;
    std::vector<std::vector<uint32_t>> m_wallBins;
    std::vector<float> m_groundEst; // grobe Bodenhöhe je Zelle (zum Aussortieren hoher Dreiecke)
    double m_buildMs = 0.0;
    double m_meshMs = 0.0;
    // laufender Aufbau
    bool m_building = false;
    std::vector<const MeshData*> m_jobMeshes;
    const Kit* m_jobKit = nullptr;
    const std::vector<std::vector<InstanceData>>* m_jobPieces = nullptr;
    size_t m_mi = 0, m_ti = 0, m_pi = 0, m_ii = 0;
};

// Spieler zu Fuß: Maus schaut, WASD geht, Shift rennt, Leertaste springt, L schaltet die Taschenlampe.
class FirstPerson {
public:
    static constexpr float kEyeHeight = 1.7f;
    static constexpr float kBodyHeight = 1.8f;
    static constexpr float kRadius = 0.3f;
    static constexpr float kMaxStep = 0.45f; // so hoch kommt man ohne Springen hinauf (Bordstein, Stufe)

    // Bewegliche Hindernisse dieses Bildes
    struct Circle {
        glm::vec2 p;
        float r;
        float y0, y1;
    };
    struct Box {
        glm::vec2 c;
        glm::vec2 axis; // Längsachse (Einheitsvektor)
        glm::vec2 half; // halbe Länge, halbe Breite
        float y0, y1;
    };

    bool active() const { return m_active; }
    // Einsteigen bei p (Boden) mit Blickrichtung yaw (wie CameraController); sucht freien Platz in der Nähe
    void enter(glm::vec2 p, float yaw, const WalkWorld& world);
    void exit() { m_active = false; }
    // Fährt gerade Auto: der Spieler ist dort, wo das Auto ist
    void ride(glm::vec3 pos) {
        m_pos = pos;
        m_vel = glm::vec2(0.0f);
        m_velY = 0.0f;
        m_grounded = true;
        m_eyeLag = m_bob = m_bobAmp = 0.0f;
        m_jumpQueued = false;
        m_running = false;
    }

    void handleEvent(const SDL_Event& event);
    // Tasten lesen, bewegen, Kollision
    void update(float dt, const WalkWorld& world, const std::vector<Circle>& circles, const std::vector<Box>& boxes);

    glm::vec3 feet() const { return m_pos; }
    glm::vec2 velocity() const { return m_vel; }
    float yaw() const { return m_yaw; }
    Camera camera() const;
    glm::vec3 eye() const;
    glm::vec3 forward() const;
    // Taschenlampe: an, wenn es dunkel ist (oder per L umgeschaltet)
    bool lampOn(float night) const { return m_lampMode < 0 ? night > 0.3f : m_lampMode == 1; }
    void toggleLamp(float night) { m_lampMode = lampOn(night) ? 0 : 1; }
    bool running() const { return m_running; }
    // Test: Blickneigung setzen
    void setPitch(float pitch) { m_pitch = pitch; }
    // Tests ohne Eingaben (--noinput): Tastatur nicht lesen
    void setInput(bool on) { m_input = on; }

private:
    bool tryMove(glm::vec2& p, glm::vec2 delta, const WalkWorld& world, const std::vector<Circle>& circles,
                 const std::vector<Box>& boxes) const;
    bool m_active = false;
    glm::vec3 m_pos{0.0f}; // Füße
    glm::vec2 m_vel{0.0f}; // waagrecht
    float m_velY = 0.0f;
    bool m_grounded = true;
    float m_yaw = 0.0f;   // wie CameraController: vorwärts = (-cos, -sin)
    float m_pitch = 0.0f; // > 0 = nach oben
    float m_eyeLag = 0.0f; // Stufen hoch: Augen kommen weich nach
    float m_bob = 0.0f;
    float m_bobAmp = 0.0f;
    bool m_running = false;
    bool m_jumpQueued = false;
    int m_lampMode = -1; // -1 automatisch, 0 aus, 1 an
    bool m_input = true;
};

} // namespace tt
