#pragma once

#include "geometry/Mesh.h"
#include "geometry/Polyline.h"

#include <cstdint>
#include <map>
#include <vector>

namespace tt {

enum class RoadType : uint8_t {
    Alley = 0,  // Gasse: schmal, Pflaster
    Street = 1, // Straße
    Avenue = 2, // Hauptstraße: breit, Mittellinie
};

float roadWidth(RoadType type);
const char* roadTypeName(RoadType type);

// Straßennetz als Graph: Knoten (Enden, Kreuzungen, Einmündungen) und
// Kanten (Straßenstücke als Linienzug zwischen zwei Knoten).
// Alles Sichtbare (Fahrbahn, Ränder, Kreuzungsflächen) wird daraus berechnet.
class RoadNetwork {
public:
    static constexpr float kRoadHeight = 0.04f; // Fahrbahn liegt leicht über dem Boden

    struct Node {
        glm::vec2 position{0.0f};
        std::vector<uint32_t> edges;
    };

    struct Edge {
        uint32_t a = 0;
        uint32_t b = 0;
        Polyline path; // Mittellinie von a nach b
        RoadType type = RoadType::Street;
        float width = 7.0f;
    };

    // Straßenrand mit dem Typ der Straße, zu der er gehört
    struct Boundary {
        Polyline line;
        RoadType type = RoadType::Street;
    };

    // Einrastpunkt für das Straßenwerkzeug
    struct Snap {
        bool valid = false;
        bool isNode = false;
        glm::vec2 point{0.0f};
    };

    // Fügt eine Straße durch die Klickpunkte hinzu. Anfang und Ende rasten an
    // bestehende Straßen an, Kreuzungen mit bestehenden Straßen entstehen automatisch.
    // sharp[i] = true: an diesem Punkt scharfe Ecke statt Kurve.
    void addRoad(const std::vector<glm::vec2>& clickPoints, RoadType type = RoadType::Street,
                 const std::vector<bool>& sharp = {});

    // Prüft eine geplante Straße: Sie darf bestehende Straßen nur an echten Kreuzungen
    // und an ihren Enden (Einmündung) berühren, und nicht zu spitz kreuzen.
    struct RoadCheck {
        bool ok = true;
        glm::vec2 problem{0.0f}; // Stelle des Problems
        const char* reason = "";
    };
    RoadCheck checkRoad(const std::vector<glm::vec2>& clickPoints, RoadType type,
                        const std::vector<bool>& sharp = {}) const;

    // Entfernt das Straßenstück unter p. true, wenn etwas entfernt wurde.
    bool removeRoadAt(glm::vec2 p);

    // Straßenstück unter p (oder 0).
    uint32_t edgeAt(glm::vec2 p) const;
    const Edge* edge(uint32_t id) const;

    Snap snapToRoad(glm::vec2 p, float radius) const;

    // --- Abgeleitete Geometrie (nach jeder Änderung neu berechnet) ---------
    // Ränder der Fahrbahn, an denen Grundstücke einrasten.
    const std::vector<Boundary>& boundaries() const { return m_boundaries; }
    // Ecken der Fahrbahn an Kreuzungen und Enden.
    const std::vector<glm::vec2>& corners() const { return m_corners; }
    // Befahrene Flächen (Fahrbahnen und Kreuzungen) als Polygone, minimal verkleinert,
    // damit bündig anliegende Grundstücke nicht als überlappend gelten.
    const std::vector<Polyline>& areas() const { return m_areas; }

    // Straßenlaternen: am Fahrbahnrand, abwechselnd links/rechts (Hauptstraße beidseitig).
    // facing = Richtung zur Fahrbahn.
    struct Lamp {
        glm::vec2 position{0.0f};
        glm::vec2 facing{1.0f, 0.0f};
    };
    const std::vector<Lamp>& lamps() const { return m_lamps; }
    const MeshData& mesh() const { return m_mesh; }

    // Wird bei jeder Änderung erhöht.
    uint32_t version() const { return m_version; }

private:
    uint32_t addNode(glm::vec2 position);
    uint32_t addEdge(uint32_t a, uint32_t b, Polyline path, RoadType type);
    void removeEdge(uint32_t id);
    uint32_t nodeNear(glm::vec2 p, float radius) const;
    // Teilt ein Straßenstück am Punkt und liefert den neuen (oder einen nahen) Knoten.
    uint32_t splitEdge(uint32_t edgeId, size_t segment, glm::vec2 point);
    // Knoten für einen Straßenanfang/-ende: bestehender Knoten, Einmündung oder neues Ende.
    uint32_t resolveEndpoint(glm::vec2 p);
    float trimRadius(uint32_t nodeId) const;
    void rebuild();

    std::map<uint32_t, Node> m_nodes;
    std::map<uint32_t, Edge> m_edges;
    uint32_t m_nextId = 1;
    uint32_t m_version = 0;

    std::vector<Boundary> m_boundaries;
    std::vector<glm::vec2> m_corners;
    std::vector<Polyline> m_areas;
    std::vector<Lamp> m_lamps;
    void placeLamps();
    MeshData m_mesh;
};

} // namespace tt
