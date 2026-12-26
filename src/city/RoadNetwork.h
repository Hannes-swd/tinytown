#pragma once

#include "geometry/Mesh.h"
#include "geometry/Polyline.h"
#include "city/Terrain.h"

#include <cstdint>
#include <map>
#include <vector>

namespace tt {

enum class RoadType : uint8_t {
    Alley = 0,  // Gasse: schmal, Pflaster
    Street = 1, // Straße
    Avenue = 2, // Hauptstraße: breit, Mittellinie
    Footpath = 3, // Fußweg: nur für Fußgänger; quer über eine Straße wird er zum Zebrastreifen
};

// Fahren hier Autos? (Fußwege bilden ein eigenes Netz, das Straßen nur an Zebrastreifen kreuzt)
inline bool isCarRoad(RoadType type) { return type != RoadType::Footpath; }
// Breite des Gehwegs je Seite bei Straßen "mit Gehweg" und Höhe der Bordsteinkante
constexpr float kSidewalkWidth = 2.2f;
constexpr float kCurbHeight = 0.12f;

// Breite der Fahrbahn (Bordstein bis Bordstein); lanes = Fahrstreifen je Richtung
float roadWidth(RoadType type, int lanes = 1);
const char* roadTypeName(RoadType type);
// Höchste Zahl Fahrstreifen je Richtung (Gasse: 1)
int maxLanes(RoadType type);
// Breite einer Einbahnstraße mit genau n Fahrstreifen (2 = so breit wie die normale Straße)
float oneWayWidth(RoadType type, int lanes);
// Tempo in km/h, wenn für die Straße nichts eingestellt ist (Gasse 20, Straße 40, Hauptstraße 50)
int autoSpeed(RoadType type);
// Breite eines Fahrstreifens bei mehrspurigen Straßen
constexpr float kLaneWidth = 3.2f;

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
        int lanes = 1; // Fahrstreifen je Richtung
        float sidewalk = 0.0f; // Gehweg je Seite (0 = keiner), erhöht mit Bordstein
        bool oneWay = false;   // Einbahnstraße: Autos fahren nur von a nach b (auf allen 2 * lanes Spuren)
        bool exactLanes = false; // Einbahnstraße mit genau lanes Spuren (sonst 2 * lanes, z. B. Kreisverkehr)
        uint8_t speed = 0;     // Tempo in km/h, 0 = automatisch nach Art der Straße
        bool ring = false;     // Teil eines Kreisverkehrs: Einbahn gegen den Uhrzeigersinn, hat Vorfahrt
        uint8_t utilities = 0; // Leitungen entlang der Straße: Bits kUtilityPower / kUtilityWater
    };
    // Leitungen (Edge::utilities)
    static constexpr uint8_t kUtilityPower = 1; // Stromleitung (Masten mit Kabeln)
    static constexpr uint8_t kUtilityWater = 2; // Wasserleitung (unter der Straße: Kanaldeckel, Hydranten)
    static constexpr uint8_t kUtilityTram = 4;  // Straßenbahngleise in der Fahrbahn (Nahverkehr)
    // Leitungen eines Straßenstücks setzen. Ändert nur utilityVersion(), nicht version() (kein Neuaufbau
    // von Grundstücken und Verkehr). false = keine Änderung
    bool setUtilities(uint32_t edge, uint8_t bits);
    // Ändert sich bei jeder Änderung an Leitungen und Straßen
    uint32_t utilityVersion() const { return m_utilityVersion + m_version; }
    // Fahrstreifen einer Richtung: bei Einbahnstraßen alle (2 * lanes), sonst lanes
    static int lanesPerDirection(const Edge& e) { return e.oneWay && !e.exactLanes ? 2 * e.lanes : e.lanes; }
    // Geltendes Tempo in km/h
    static int speedOf(const Edge& e) { return e.speed != 0 ? e.speed : autoSpeed(e.type); }
    // Abstand der Mitte von Fahrstreifen k (0 = innen an der Mittellinie) zur Mittellinie
    // (+ = rechts in Fahrtrichtung). Einbahnstraße: k = 0 ist die linke Spur, Werte auch negativ.
    static float laneOffset(const Edge& e, int k);

    // Straßenrand mit dem Typ der Straße, zu der er gehört
    struct Boundary {
        Polyline line;
        RoadType type = RoadType::Street;
        float sidewalk = 0.0f; // Gehweg zwischen diesem Rand und der Fahrbahn (Rand = Außenkante des Gehwegs)
    };

    // Zebrastreifen: ein Fußweg kreuzt eine Fahrbahn
    struct Zebra {
        uint32_t edge = 0;     // Straße
        uint32_t footEdge = 0; // Fußweg
        float arc = 0.0f;      // Lage entlang der Straße (Bogenlänge von a)
        glm::vec2 pos{0.0f};
        glm::vec2 along{1.0f, 0.0f};  // Richtung der Straße
        glm::vec2 across{0.0f, 1.0f}; // quer über die Straße
        float half = 3.5f;     // halbe Fahrbahnbreite
        float sidewalk = 0.0f; // Gehweg der Straße
        float length = 3.0f;   // Breite des Streifens entlang der Straße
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
                 const std::vector<bool>& sharp = {}, int lanes = 1, bool sidewalk = false, bool oneWay = false,
                 bool exactLanes = false, int speed = 0);
    // Einbahnstraße an/aus (Richtung a -> b). false = keine Änderung
    bool setOneWay(uint32_t edge, bool oneWay);
    // Fahrrichtung umdrehen (tauscht Anfang und Ende der Straße). false = keine Änderung
    bool reverseEdge(uint32_t edge);
    // Kreisverkehr: alle Einbahn-Bögen auf dem Kreis (Mitte, Radius) als Ring markieren
    void markRing(glm::vec2 center, float radius);
    // Fahrstreifen je Richtung einer bestehenden Straße ändern (Breite wächst mit). false = keine Änderung
    // Einbahnstraße: lanes = alle Spuren zusammen
    bool setLanes(uint32_t edge, int lanes);
    // Gehweg an beiden Seiten an/aus, Tempo in km/h (0 = automatisch). false = keine Änderung
    bool setSidewalk(uint32_t edge, bool on);
    bool setSpeed(uint32_t edge, int kmh);

    // Prüft eine geplante Straße: Sie darf bestehende Straßen nur an echten Kreuzungen
    // und an ihren Enden (Einmündung) berühren, und nicht zu spitz kreuzen.
    struct RoadCheck {
        bool ok = true;
        glm::vec2 problem{0.0f}; // Stelle des Problems
        const char* reason = "";
    };
    RoadCheck checkRoad(const std::vector<glm::vec2>& clickPoints, RoadType type,
                        const std::vector<bool>& sharp = {}, int lanes = 1, bool sidewalk = false,
                        bool exactOneWay = false) const;
    // Ganze Breite einer Straße (Fahrbahn + Gehwege)
    static float outerWidth(const Edge& e) { return e.width + 2.0f * e.sidewalk; }

    // Entfernt das Straßenstück unter p. true, wenn etwas entfernt wurde.
    bool removeRoadAt(glm::vec2 p);

    // Straßenstück unter p (oder 0).
    uint32_t edgeAt(glm::vec2 p) const;
    const Edge* edge(uint32_t id) const;

    // footpaths: 0 = nur Straßen, 1 = nur Fußwege, -1 = beides
    Snap snapToRoad(glm::vec2 p, float radius, int footpaths = -1) const;

    // --- Bearbeiten: Punkte verschieben -----------------------------------
    // Knoten (Ende, Kreuzung, Einmündung) in der Nähe, 0 = keiner
    uint32_t nodeAt(glm::vec2 p, float radius) const { return nodeNear(p, radius); }
    glm::vec2 nodePosition(uint32_t node) const { return m_nodes.at(node).position; }
    // Zustand vor dem Ziehen merken und wiederherstellen
    struct EditBackup {
        std::map<uint32_t, Node> nodes;
        std::map<uint32_t, Edge> edges;
    };
    EditBackup backup() const { return {m_nodes, m_edges}; }
    void restore(const EditBackup& b);
    // Spielstand: ganzes Netz ersetzen (Nummern der Knoten und Straßen bleiben wie gespeichert)
    void restoreAll(std::map<uint32_t, Node> nodes, std::map<uint32_t, Edge> edges);
    // Geplante Änderung (noch nicht übernommen): neue Pfade der betroffenen Straßen, ok = keine Überschneidung
    struct EditPlan {
        bool ok = false;
        std::vector<std::pair<uint32_t, Polyline>> paths;
        uint32_t node = 0; // verschobener Knoten (0 = keiner)
        glm::vec2 nodePos{0.0f};
    };
    // Knoten verschieben: angeschlossene Straßen biegen sich linear auslaufend mit (Gerade bleibt Gerade)
    EditPlan planMoveNode(uint32_t node, glm::vec2 to) const;
    // Straße an der Stelle arc (Bogenlänge) um delta ziehen: wird zum Bogen, die Enden bleiben
    EditPlan planBend(uint32_t edge, float arc, glm::vec2 delta) const;
    void applyEdit(const EditPlan& plan);
    // Verschiebung des Straßenpunkts nahe p zwischen zwei Zuständen (für Grundstücksecken am Rand)
    glm::vec2 displacement(const EditBackup& before, glm::vec2 p, float radius) const;

    // --- Abgeleitete Geometrie (nach jeder Änderung neu berechnet) ---------
    // Ränder der Fahrbahn, an denen Grundstücke einrasten.
    const std::vector<Boundary>& boundaries() const { return m_boundaries; }
    // Ecken der Fahrbahn an Kreuzungen und Enden.
    const std::vector<glm::vec2>& corners() const { return m_corners; }
    // Befahrene Flächen (Fahrbahnen und Kreuzungen) als Polygone, minimal verkleinert,
    // damit bündig anliegende Grundstücke nicht als überlappend gelten.
    // Enthält auch Gehwege und Fußwege.
    const std::vector<Polyline>& areas() const { return m_areas; }
    // Nur Fahrbahnen und Kreuzungsflächen (ohne Gehwege und Fußwege)
    const std::vector<Polyline>& carAreas() const { return m_carAreas; }
    const std::vector<Zebra>& zebras() const { return m_zebras; }

    // Straßenlaternen: am Fahrbahnrand, abwechselnd links/rechts (Hauptstraße beidseitig).
    // facing = Richtung zur Fahrbahn.
    struct Lamp {
        glm::vec2 position{0.0f};
        glm::vec2 facing{1.0f, 0.0f};
        uint32_t edge = 0;   // Straße, zu der die Laterne gehört
        float height = 0.0f; // Höhe der Fahrbahn daneben
    };
    const std::vector<Lamp>& lamps() const { return m_lamps; }
    const MeshData& mesh() const { return m_mesh; }

    // --- Höhen ------------------------------------------------------------
    // Straßen folgen dem Gelände: Stufen werden zu Rampen (höchstens ~10 %), über Flüssen
    // entstehen Brücken mit Auffahrten. Gelände setzen bzw. nach Änderungen am Gelände aufrufen.
    void updateHeights(const Terrain* terrain);
    float nodeHeight(uint32_t node) const;
    // Höhe der Fahrbahn auf einem Straßenstück (arc = Abstand vom Anfang entlang des Pfads)
    float heightOnEdge(uint32_t edge, float arc) const;
    // Boden folgt der Fahrbahn (Damm/Einschnitt), außer unter Brücken
    std::vector<Terrain::Corridor> corridors() const;
    // Brücke: Stück einer Straße über einem Fluss (Fahrbahnmitte mit Höhen, inkl. Widerlager)
    struct Bridge {
        uint32_t edge = 0;
        RoadType type = RoadType::Street;
        float width = 7.0f;
        Polyline path;
        std::vector<float> heights;
        float deck = 0.0f;      // Höhe der Fahrbahn an den Enden des Wasserfelds
        float waterStart = 0.0f; // Bogenlänge entlang path, ab der Wasser/Ufer darunter liegt
        float waterEnd = 0.0f;
    };
    const std::vector<Bridge>& bridges() const { return m_bridges; }

    // Wird bei jeder Änderung erhöht.
    uint32_t version() const { return m_version; }
    const std::map<uint32_t, Edge>& edges() const { return m_edges; }
    const std::map<uint32_t, Node>& nodes() const { return m_nodes; }
    // Wie weit die Fahrbahn vor dem Knoten endet (dort beginnt die Kreuzungsfläche), atStart = Knoten a
    float edgeTrim(uint32_t edge, bool atStart) const;

private:
    uint32_t addNode(glm::vec2 position);
    uint32_t addEdge(uint32_t a, uint32_t b, Polyline path, RoadType type, int lanes = 1, float sidewalk = 0.0f,
                     bool oneWay = false, bool exactLanes = false, int speed = 0);
    // Knoten in der Nähe, der zur gleichen Art Weg gehört (Straße bzw. Fußweg)
    uint32_t nodeNearOfClass(glm::vec2 p, float radius, bool footpath) const;
    bool nodeIsFootpath(uint32_t node) const;
    void removeEdge(uint32_t id);
    uint32_t nodeNear(glm::vec2 p, float radius) const;
    // Teilt ein Straßenstück am Punkt und liefert den neuen (oder einen nahen) Knoten.
    uint32_t splitEdge(uint32_t edgeId, size_t segment, glm::vec2 point);
    // Knoten für einen Straßenanfang/-ende: bestehender Knoten, Einmündung oder neues Ende.
    uint32_t resolveEndpoint(glm::vec2 p, bool footpath);
    float trimRadius(uint32_t nodeId) const;
    void rebuild();

    std::map<uint32_t, Node> m_nodes;
    std::map<uint32_t, Edge> m_edges;
    uint32_t m_nextId = 1;
    uint32_t m_version = 0;
    uint32_t m_utilityVersion = 0;

    std::vector<Boundary> m_boundaries;
    std::vector<glm::vec2> m_corners;
    std::vector<Polyline> m_areas;
    std::vector<Polyline> m_carAreas;
    std::vector<Zebra> m_zebras;
    std::map<std::pair<uint32_t, bool>, float> m_trims; // (Straße, am Anfang?) -> Kürzung an der Kreuzung
    std::vector<Lamp> m_lamps;
    void placeLamps();
    void applyHeights();
    MeshData m_mesh;      // mit Höhen
    MeshData m_flatMesh;  // ohne Höhen (aus rebuild)
    std::vector<Lamp> m_flatLamps;
    struct MeshPart {
        size_t vBegin = 0, vEnd = 0, iBegin = 0, iEnd = 0;
        uint32_t edge = 0; // Fahrbahn (Höhe entlang der Straße) ...
        uint32_t node = 0; // ... oder Kreuzungsfläche (Höhe des Knotens)
        Polyline left, right; // Fahrbahnränder (nur Fahrbahnen): dort hängen die Seitenwände
    };
    std::vector<MeshPart> m_parts;
    struct Profile {
        Polyline samples;           // Mittellinie, etwa alle 1 m
        std::vector<float> arcs;
        std::vector<float> heights;
        std::vector<uint8_t> bridge; // je Segment
    };
    std::map<uint32_t, Profile> m_profiles;
    std::map<uint32_t, float> m_nodeHeights;
    std::vector<Bridge> m_bridges;
    const Terrain* m_terrain = nullptr;
};

} // namespace tt
