#pragma once

#include "geometry/Mesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace tt {

class RoadNetwork;
class LotCollection;
class Traffic;

// ===========================================================================
// Nahverkehr: Bushaltestellen, Buslinien und die Linienbusse.
//  - Haltestelle: Wartehäuschen am Straßenrand (eine Straßenseite = eine Fahrtrichtung). Gespeichert als
//    Punkt am Bordstein + Fahrtrichtung, damit sie Straßenumbauten übersteht.
//  - Linie: Busbahnhof (Grundstück vom Typ BusDepot) + Haltestellen in Reihenfolge; die Busse fahren sie im
//    Kreis ab. Je größer der Busbahnhof, desto mehr Busse; die Ausbaustufe bringt mehr Fahrgeld (Qualität).
//  - Fahrgäste: an jeder Haltestelle sammeln sich Wartende (je mehr Häuser in Gehweite, desto mehr), der Bus
//    nimmt sie mit und lässt sie an späteren Haltestellen aussteigen. Jeder Einsteiger zahlt eine Fahrkarte.
// ===========================================================================

struct TransitStop {
    uint32_t id = 0;
    glm::vec2 pos{0.0f};        // am Bordstein
    glm::vec2 dir{1.0f, 0.0f};  // Fahrtrichtung der Busse (Haltestelle rechts davon)
    float waiting = 0.0f;       // Wartende
};

struct TransitLine {
    uint32_t id = 0;
    uint32_t depot = 0;              // Grundstück des Busbahnhofs
    std::vector<uint32_t> stops;     // Haltestellen in Reihenfolge (Ring)
    int color = 0;                   // Index in lineColor()
    // Laufzeit (nicht gespeichert)
    std::vector<uint32_t> buses;
    float spawnWait = 0.0f;
    float riders = 0.0f;             // Fahrgäste insgesamt (seit Spielstart)
    std::vector<glm::vec2> sent;     // Haltestellen, wie sie die Busse zuletzt bekommen haben
};

// Farbe einer Linie (für Anzeige und Busse); Busse nutzen eine von drei Lackierungen
glm::vec3 lineColor(int index);
constexpr int kLineColors = 8;

class Transit {
public:
    static inline float testDemand = 1.0f; // Test: so viel mal mehr Fahrgäste (auch Railway)
    // --- Haltestellen ---
    // Haltestelle an der Straße nahe p (Seite nach p). 0 = keine Autostraße in der Nähe / zu nah an einer anderen
    uint32_t addStop(const RoadNetwork& roads, glm::vec2 p);
    // Vorschau: wo eine Haltestelle bei p hinkäme (pos, dir); nullopt = geht nicht
    std::optional<std::pair<glm::vec2, glm::vec2>> stopSpot(const RoadNetwork& roads, glm::vec2 p) const;
    uint32_t stopNear(glm::vec2 p, float radius) const;
    bool removeStop(uint32_t id); // auch aus allen Linien
    const TransitStop* stop(uint32_t id) const;
    const std::map<uint32_t, TransitStop>& stops() const { return m_stops; }

    // --- Linien ---
    uint32_t addLine(uint32_t depot, std::vector<uint32_t> stops);
    bool removeLine(uint32_t id);
    void setLineStops(uint32_t id, std::vector<uint32_t> stops);
    const std::map<uint32_t, TransitLine>& lines() const { return m_lines; }
    // Busse, die ein Busbahnhof stellt (Fläche und Stufe), und Fahrpreis-Faktor (Qualität)
    static int depotBuses(float area, int level);
    static float depotQuality(int level);
    // Busbahnhof in der Nähe von p (Grundstück), 0 = keiner
    static uint32_t depotAt(const LotCollection& lots, glm::vec2 p);

    // Bewohner in Gehweite von p (grob aus Grundfläche x Geschosse, nach außen abnehmend); auch für Railway
    static float residentsNear(const LotCollection& lots, glm::vec2 p, float radius);

    // --- Simulation ---
    void update(float dt, Traffic& traffic, const LotCollection& lots);
    // Einnahmen aus Fahrkarten seit dem letzten Abholen
    double takeIncome() {
        const double v = m_income;
        m_income = 0.0;
        return v;
    }
    // So viele steigen beim aktuellen Halt aus
    float exiting(uint32_t bus) const {
        const auto it = m_exiting.find(bus);
        return it == m_exiting.end() ? 0.0f : it->second;
    }
    // Mitte des Wartehäuschens und Höhe der Wartefläche
    static glm::vec3 shelterSpot(const RoadNetwork& roads, const LotCollection& lots, const TransitStop& s);
    double incomePerMinute() const { return m_incomePerMin; }

    // --- Anzeige ---
    uint32_t version() const { return m_version; } // Haltestellen/Linien geändert
    MeshData buildMesh(const RoadNetwork& roads, const LotCollection& lots) const;

    // --- Spielstand ---
    void restore(std::map<uint32_t, TransitStop> stops, std::map<uint32_t, TransitLine> lines);
    void clear() { restore({}, {}); }

private:
    std::map<uint32_t, TransitStop> m_stops;
    std::map<uint32_t, TransitLine> m_lines;
    std::map<uint32_t, float> m_onboard; // Bus -> Fahrgäste an Bord
    std::map<uint32_t, float> m_exiting; // Bus -> Aussteiger beim letzten Halt
    uint32_t m_nextId = 1;
    uint32_t m_version = 1;
    double m_income = 0.0;
    double m_incomeWindow = 0.0;
    float m_windowTime = 0.0f;
    double m_incomePerMin = 0.0;
    float m_demandTimer = 0.0f;
    std::map<uint32_t, float> m_demand; // Haltestelle -> Fahrgäste je Minute (aus den Häusern in Gehweite)
};

} // namespace tt
