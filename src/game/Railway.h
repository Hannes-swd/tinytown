#pragma once

#include "game/Traffic.h"
#include "geometry/Mesh.h"
#include "geometry/Polyline.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace tt {

class RoadNetwork;
class LotCollection;
class Terrain;

// ===========================================================================
// Eisenbahn (Nahverkehr): eigene Gleise neben den Straßen, Bahnhöfe, Züge, Bahnübergänge.
//  - Gleis: Linienzug auf dem Gelände (Schotter, Schwellen, Schienen). Gleise hängen an ihren Enden
//    zusammen; ein neues Gleis, das mitten auf einem bestehenden beginnt/endet, teilt es dort (Weiche).
//  - Bahnhof: Grundstück vom Typ TrainStation neben einem Gleis; Halt = nächster Gleispunkt.
//  - Zuglinie: Bahnhöfe in Reihenfolge; der Zug pendelt (hin und zurück, Wendezug: Lok schiebt zurück).
//  - Bahnübergang: wo ein Gleis eine Autostraße quert. Kommt ein Zug, gehen die Schranken zu und Autos halten
//    davor (Traffic::setBarriers).
// Züge fahren nur in der Stadt (zwischen den eigenen Bahnhöfen).
// ===========================================================================

struct RailTrack {
    uint32_t id = 0;
    Polyline path;
};

struct TrainLine {
    uint32_t id = 0;
    std::vector<uint32_t> stations; // Bahnhofs-Grundstücke in Reihenfolge
    int color = 0;
    // Laufzeit
    float riders = 0.0f;
};

struct RailCrossing {
    uint32_t edge = 0;      // Straße
    glm::vec2 pos{0.0f};
    glm::vec2 along{1.0f, 0.0f}; // Richtung der Straße
    glm::vec2 rail{0.0f, 1.0f};  // Richtung des Gleises
    float half = 3.5f;      // halbe Fahrbahnbreite
    bool closed = false;
    float y = 0.0f;         // Höhe der Fahrbahn am Übergang
};

class Railway {
public:
    void setTerrain(const Terrain* terrain) { m_terrain = terrain; }

    // --- Gleise ---
    // Prüfen/Bauen; clickPoints wie beim Straßenbau (Kurven über samplePath)
    struct Check {
        bool ok = false;
        const char* reason = "";
        float length = 0.0f;
    };
    Check checkTrack(const std::vector<glm::vec2>& clickPoints, const std::vector<bool>& sharp,
                     const RoadNetwork& roads) const;
    uint32_t addTrack(const std::vector<glm::vec2>& clickPoints, const std::vector<bool>& sharp);
    uint32_t trackNear(glm::vec2 p, float radius) const;
    bool removeTrack(uint32_t id);
    const std::map<uint32_t, RailTrack>& tracks() const { return m_tracks; }
    // Ende/Punkt eines Gleises zum Fangen beim Bauen
    std::optional<glm::vec2> snap(glm::vec2 p, float radius) const;

    // --- Bahnhöfe und Linien ---
    static uint32_t stationAt(const LotCollection& lots, glm::vec2 p);
    // Haltepunkt eines Bahnhofs auf dem Gleis (nullopt = kein Gleis in der Nähe)
    std::optional<glm::vec2> stationStop(const LotCollection& lots, uint32_t station) const;
    uint32_t addLine(std::vector<uint32_t> stations);
    bool removeLine(uint32_t id);
    const std::map<uint32_t, TrainLine>& lines() const { return m_lines; }
    int trainsOn(uint32_t line) const;

    // --- Simulation ---
    void update(float dt, const LotCollection& lots, const RoadNetwork& roads, Traffic& traffic);
    void appendViews(std::vector<VehicleView>& out) const;
    double takeIncome() {
        const double v = m_income;
        m_income = 0.0;
        return v;
    }
    // Wartende je Bahnhof (nur Bahnhöfe mit Linie) und Aussteiger je Wagen (Kennung aus appendViews)
    std::vector<std::pair<uint32_t, float>> waitingAt() const;
    static constexpr uint32_t kCoachId = 0x7f000000u;
    float exiting(uint32_t viewId) const;
    const std::vector<RailCrossing>& crossings() const { return m_crossings; }

    // --- Anzeige ---
    uint32_t version() const { return m_version; }        // Gleise/Linien geändert
    uint32_t barrierVersion() const { return m_barrierVersion; } // Schranken auf/zu
    MeshData buildMesh() const;                           // Gleise (ändern sich nur beim Bauen)
    MeshData buildBarriers(const RoadNetwork& roads) const; // Andreaskreuze und Schranken (bei jedem Zug)
    // Ändert sich, wenn Bahnübergänge neu bestimmt wurden (Gleis dort mit Platten)
    uint32_t crossingsVersion() const { return m_crossingsVersion; }

    // --- Spielstand ---
    void restore(std::map<uint32_t, RailTrack> tracks, std::map<uint32_t, TrainLine> lines);
    void clear() { restore({}, {}); }

private:
    struct Train {
        uint32_t line = 0;
        Polyline path;              // ganze Strecke (Bahnhof 1 .. letzter Bahnhof)
        std::vector<float> stops;   // Halte (Bogenlänge auf path)
        float s = 0.0f;             // Zugspitze (in Fahrtrichtung) auf path
        int dir = 1;                // +1 hin, -1 zurück
        float v = 0.0f;
        float dwell = 0.0f;
        int nextStop = 1;           // Index in stops
        glm::vec2 doorTo{0.0f};     // Bahnsteig-Seite beim Halt (Mitte des Bahnhofs)
        float onboard = 0.0f;
        float exits = 0.0f;         // Aussteiger beim letzten Halt
        uint32_t pathFor = 0;       // Version, für die path gilt
    };
    const Terrain* m_terrain = nullptr;
    std::map<uint32_t, RailTrack> m_tracks;
    std::map<uint32_t, TrainLine> m_lines;
    std::map<uint32_t, Train> m_trains; // je Linie ein Zug
    std::vector<RailCrossing> m_crossings;
    uint32_t m_crossingsFor = ~0u;
    uint32_t m_nextId = 1;
    uint32_t m_version = 1;
    uint32_t m_barrierVersion = 1;
    uint32_t m_crossingsVersion = 1;
    double m_income = 0.0;
    float m_demandTimer = 0.0f;
    std::map<uint32_t, float> m_waiting; // Bahnhof -> Wartende
    std::map<uint32_t, float> m_demand;  // Bahnhof -> Fahrgäste je Minute

    float ground(glm::vec2 p) const;
    float railTop(glm::vec2 p, glm::vec2 dir) const; // Oberkante des Gleisbetts: Damm mit Rampen an Geländestufen, vor Bahnübergängen sanft auf Straßenhöhe
    void splitAt(glm::vec2 p);
    bool routeBetween(glm::vec2 a, glm::vec2 b, Polyline& out) const;
    Polyline beyond(glm::vec2 from, glm::vec2 dir) const; // Gleisstück ab "from" in Richtung dir, höchstens eine halbe Zuglänge
    bool buildTrainPath(const LotCollection& lots, const TrainLine& line, Train& t) const;
    void rebuildCrossings(const RoadNetwork& roads);
};

} // namespace tt
