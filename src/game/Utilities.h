#pragma once

#include "city/Civic.h"
#include "geometry/Mesh.h"

#include <glm/glm.hpp>

#include <cmath>

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace tt {

class RoadNetwork;
class LotCollection;
class Traffic;

// ===========================================================================
// Versorgung: Strom, Wasser, Müll.
//  - Kraftwerke (Kohle, Wind, Sonne) und Wasserwerke speisen Leitungen, die entlang von Straßen laufen
//    (RoadNetwork::Edge::utilities). Ein Werk ist angeschlossen, wenn eine Straße mit der passenden
//    Leitung direkt an seinem Grundstück vorbeiführt. Leitungen sind über Kreuzungen verbunden.
//  - Häuser bis 40 m von einer versorgten Leitung bekommen Strom bzw. Wasser, solange die Werke im
//    selben Netz genug Leistung haben (näher am Werk = zuerst).
//  - Müll: Häuser füllen ihre Tonnen; der Müllhof schickt Müllwagen zu Häusern in seinem Umkreis
//    (140/200/270 m je Stufe). Ohne Abholung wachsen Müllberge vor dem Haus.
//  - Ohne Strom: Fenster und Laternen bleiben nachts dunkel. Ohne Strom oder Wasser wächst ein Haus nicht.
// ===========================================================================

constexpr float kSupplyRadius = 40.0f; // Reichweite einer Leitung zu den Häusern

// Werk (Kraftwerk, Wasserwerk, Müllhof) für Anzeige und Infofeld
struct PlantInfo {
    uint32_t lot = 0;
    CivicType type = CivicType::None;
    UtilityService service = UtilityService::None;
    glm::vec2 position{0.0f}; // vor dem Werk (Einfahrt)
    float baseY = 0.0f;
    int capacity = 0;      // Strom/Wasser: Haushalte; Müll: Müllwagen
    int used = 0;          // Strom/Wasser: davon versorgt (Anteil am Netz); Müll: Wagen unterwegs
    bool connected = false; // Strom/Wasser: Leitung an der Straße vor dem Werk
    int network = -1;       // Nummer des Leitungsnetzes (-1 = keins)
    int networkDemand = 0;  // Bedarf aller erreichbaren Häuser im Netz
    int networkCapacity = 0;
    float radius = 0.0f;    // Müll: Umkreis
    int houses = 0;         // Müll: Häuser im Umkreis
};

// Zustand eines Hauses (für Symbole, Lichter, Wachsen)
struct HouseSupply {
    uint32_t lot = 0;
    uint32_t house = 0;
    glm::vec2 center{0.0f};
    glm::vec2 axisX{1.0f, 0.0f};
    glm::vec2 axisY{0.0f, 1.0f};
    glm::vec2 half{1.0f};
    float baseY = 0.0f;
    float topY = 1.0f;
    int demand = 1;            // Haushalte (Bedarfseinheiten)
    bool power = false;
    bool water = false;
    bool powerReach = false;   // Leitung in Reichweite (aber evtl. zu wenig Leistung)
    bool waterReach = false;
    bool wasteService = false; // Müllhof in Reichweite
    float garbage = 0.0f;      // 0..1 Tonne voll, darüber Müllberg (bis 3)
    glm::vec2 toRoad{0.0f, -1.0f}; // Richtung zur nächsten Straße (dort stehen die Tonnen)
    bool plant = false;        // ist selbst ein Werk (braucht nichts)
};

class Utilities {
public:
    // dt = Spielzeit seit dem letzten Bild
    void update(float dt, const RoadNetwork& roads, LotCollection& lots, Traffic& traffic);
    // Neue Stadt geladen: Müllwagen und Müllstände vergessen
    void clear(Traffic* traffic = nullptr);

    const HouseSupply* house(uint32_t lot, uint32_t house) const;
    bool powered(uint32_t lot, uint32_t house) const;
    // Strom und Wasser (Bedingung fürs Wachsen); unbekannte Häuser: ja
    bool supplied(uint32_t lot, uint32_t house) const;
    // Hat irgendein Haus des Grundstücks Strom? (Lichter von Anbauten)
    bool lotPowered(uint32_t lot) const;
    bool edgeSupplied(uint32_t edge, uint8_t bit) const;
    // Leitungsnetz-Nummer einer Straße (-1 = keine Leitung dieser Art)
    int edgeNetwork(uint32_t edge, uint8_t bit) const;

    const std::vector<PlantInfo>& plants() const { return m_plants; }
    const PlantInfo* plant(uint32_t lot) const;
    const std::vector<HouseSupply>& houses() const { return m_houses; }

    // Ändert sich, wenn sich Versorgung (Strom an/aus) ändert: Lichter neu hochladen
    uint32_t statusVersion() const { return m_statusVersion; }
    // Ändert sich, wenn die Müllberge neu gebaut werden müssen
    uint32_t meshVersion() const { return m_meshVersion; }
    // Müllberge vor den Häusern (klein, ändert sich oft: eigenes Mesh)
    MeshData buildPiles(const LotCollection& lots) const;
    // Masten mit Kabeln, Kanaldeckel, Hydranten: hängt nur an Straßen, Leitungen, Bodenhöhe und Haltestellen
    // keepFree: Wartehäuschen, denen Masten und Hydranten ausweichen
    MeshData buildMesh(const RoadNetwork& roads, const LotCollection& lots, const std::vector<glm::vec2>& keepFree = {}) const;

    // Test: Müll füllt sich f-mal so schnell
    void setGarbageRate(float f) { m_garbageRate = f; }
    // Wetter: Faktoren auf Solar- und Windstrom (auf 0,1 gerundet; ändert sich das, wird neu verteilt)
    void setWeather(float solar, float wind) {
        const float s = std::round(solar * 10.0f) / 10.0f;
        const float w = std::round(wind * 10.0f) / 10.0f;
        if (s != m_solarFactor || w != m_windFactor) {
            m_solarFactor = s;
            m_windFactor = w;
            m_weatherDirty = true;
        }
    }
    // Test: alle Tonnen auf diesen Stand
    void fillAll(float garbage);
    std::string report() const;

private:
    struct Truck {
        uint32_t vehicle = 0;
        uint32_t depot = 0;      // Grundstück des Müllhofs
        glm::vec2 home{0.0f};
        uint64_t target = 0;     // Haus (Schlüssel)
        glm::vec2 stop{0.0f};
        int state = 0;           // 0 Anfahrt, 1 lädt ein, 2 fährt heim
        float timer = 0.0f;
    };

    static uint64_t key(uint32_t lot, uint32_t house) { return (static_cast<uint64_t>(lot) << 32) | house; }
    void recompute(const RoadNetwork& roads, const LotCollection& lots);
    void updateWaste(float dt, Traffic& traffic);

    std::vector<PlantInfo> m_plants;
    std::vector<HouseSupply> m_houses;
    std::map<uint64_t, size_t> m_index;         // Haus -> Index in m_houses
    std::map<uint64_t, float> m_garbage;        // bleibt über Neuberechnungen erhalten
    std::map<uint64_t, float> m_retry;          // Haus -> Sperrzeit nach erfolgloser Anfahrt
    std::map<uint32_t, int> m_edgeNet[2];       // Straße -> Netz (Strom, Wasser)
    std::set<uint32_t> m_edgeLive[2];           // Straßen mit Leitung, die an einem Werk hängen
    std::set<uint32_t> m_poweredLots;
    std::vector<Truck> m_trucks;
    uint32_t m_roadVersion = 0xFFFFFFFFu;
    uint32_t m_lotVersion = 0xFFFFFFFFu;
    uint32_t m_statusVersion = 1;
    uint32_t m_meshVersion = 1;
    std::vector<uint8_t> m_pileLevels;          // grobe Müllberg-Stufe je Haus (Mesh neu bei Änderung)
    float m_garbageRate = 1.0f;
    float m_solarFactor = 1.0f;
    float m_windFactor = 1.0f;
    bool m_weatherDirty = false;
    float m_dispatchTimer = 0.0f;
    float m_pileTimer = 0.0f;
    uint32_t m_random = 0x9E3779B9u;
    uint64_t m_lastSig = 0;
    float rndf();
};

} // namespace tt
