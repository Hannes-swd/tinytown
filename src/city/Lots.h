#pragma once

#include "city/HouseBuilder.h"
#include "city/HouseLayout.h"
#include "geometry/Mesh.h"
#include "geometry/Polyline.h"

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace tt {

class RoadNetwork;

// Ein Grundstück. Gespeichert werden nur die Eckpunkte (beliebig viele, frei gesetzt).
// Der Umriss wird daraus berechnet: Liegen zwei benachbarte Ecken auf demselben
// Straßenrand, folgt die Kante dem Rand (z. B. Rundung in einer Kurve).
// Ausbau eines Hauses durch den Spieler oder durch Wachsen (überschreibt Typ und Geschosse
// aus dem Haus-Algorithmus; bleibt erhalten, wenn das Grundstück neu berechnet wird).
struct HouseUpgrade {
    BuildingType type = BuildingType::House;
    int floors = 1;
};

struct Lot {
    std::vector<glm::vec2> corners;
    glm::vec3 color{1.0f};
    Polyline outline;  // berechnet
    LotLayout layout;  // berechnet: Häuser, Gärten, Innenhöfe
    std::map<uint32_t, HouseUpgrade> upgrades; // Index in layout.houses -> Ausbau
    // Zusammengewachsene Häuser: aufgenommenes Haus -> Haupthaus (wird nicht mehr einzeln gebaut)
    std::map<uint32_t, uint32_t> absorbed;
};

class LotCollection {
public:
    static constexpr float kLotHeight = 0.16f; // Kartonplatte, etwas höher als die Fahrbahn

    uint32_t add(std::vector<glm::vec2> corners, const RoadNetwork& roads);
    void remove(uint32_t id);
    uint32_t lotAt(glm::vec2 p) const;
    const Lot* lot(uint32_t id) const;

    struct CornerRef {
        uint32_t lot = 0;
        size_t index = 0;
    };
    std::optional<CornerRef> cornerNear(glm::vec2 p, float radius) const;
    void moveCorner(CornerRef ref, glm::vec2 position, const RoadNetwork& roads);

    // Einrasten an bestehenden Grundstücken (eine Ecke kann ausgenommen werden).
    std::optional<glm::vec2> snapToCorner(glm::vec2 p, float radius, std::optional<CornerRef> exclude) const;
    std::optional<glm::vec2> snapToEdge(glm::vec2 p, float radius, std::optional<uint32_t> excludeLot) const;

    // Für das Straßenwerkzeug: Punkt für die Straßenmitte, sodass der Straßenrand
    // bündig an einer Grundstückskante liegt (auch um Außenecken herum).
    struct RoadAlign {
        glm::vec2 point{0.0f};
        bool corner = false; // true = Eckpunkt (Straße biegt hier scharf ab)
    };
    std::optional<RoadAlign> snapRoadAlong(glm::vec2 p, float radius, float halfWidth) const;

    // Neue Straße (Mittellinie, halbe Breite): Grundstücke, die sie durchquert,
    // werden entlang der Straßenränder in Teile geschnitten. Liefert die Anzahl geschnittener Grundstücke.
    int cutByRoad(const Polyline& centerline, float halfWidth, const RoadNetwork& roads);

    // Nach Straßenänderungen aufrufen: Umrisse neu an die Ränder anpassen.
    void rebuildOutlines(const RoadNetwork& roads);

    const MeshData& mesh() const { return m_mesh; }
    // Bauteile (Fenster, Türen ...) aller Häuser, für Instancing
    const std::vector<PiecePlacement>& pieces() const { return m_pieces; }

    // Mit Kit werden echte Häuser gebaut, ohne Kit farbige Boxen
    void setKit(const Kit* kit);

    // --- Ausbauen ---------------------------------------------------------------
    // Haus mit angewendetem Ausbau (Typ, Geschosse); nullopt wenn es das Haus nicht gibt
    std::optional<LotLayout::House> houseAt(uint32_t lot, uint32_t house) const;
    bool isUpgraded(uint32_t lot, uint32_t house) const;
    // Geschosse ändern (+1 aufstocken, -1 abtragen), innerhalb der Grenzen der Stufe
    bool changeFloors(uint32_t lot, uint32_t house, int delta);
    // Zur nächsten Stufe ausbauen (muss in stageInfo(typ).next stehen)
    bool upgradeTo(uint32_t lot, uint32_t house, BuildingType type);
    // Ausbau zurücknehmen: wieder wie vom Haus-Algorithmus gebaut
    void resetHouse(uint32_t lot, uint32_t house);
    // Wachsen von selbst: ein zufälliges Haus, das noch nicht ganz hoch ist, bekommt ein Geschoss;
    // ist es schon ganz hoch, wächst es manchmal mit einem Nachbarn zusammen
    bool growRandom(uint32_t random);

    // --- Zusammenwachsen ---------------------------------------------------------
    struct Neighbor {
        uint32_t house = 0;
        LotLayout::Side side = LotLayout::Side::None; // von diesem Haus aus gesehen
        BuildingType type = BuildingType::House;
    };
    // Häuser auf demselben Grundstück, die direkt an dieses Haus (samt Aufgenommenen) anstoßen
    std::vector<Neighbor> neighbors(uint32_t lot, uint32_t house) const;
    // Nachbarhaus in dieses Haus aufnehmen: ein gemeinsamer Baukörper über beide Grundflächen
    bool mergeWith(uint32_t lot, uint32_t house, uint32_t other);
    // Zusammengewachsene Häuser wieder trennen
    bool splitHouse(uint32_t lot, uint32_t house);
    // Wie viele Häuser in diesem stecken (1 = keins aufgenommen)
    int mergedCount(uint32_t lot, uint32_t house) const;

    // Hitbox eines Hauses (gedrehter Quader vom Boden bis zur Dachspitze), für Kamera und Auswahl
    struct HouseHit {
        uint32_t lot = 0;
        uint32_t house = 0; // Index in lot.layout.houses
        glm::vec2 center{0.0f};
        glm::vec2 axisX{1.0f, 0.0f};
        glm::vec2 axisY{0.0f, 1.0f};
        glm::vec2 halfSize{1.0f};
        float baseY = 0.0f;
        float topY = 1.0f;
        BuildingType type = BuildingType::House;
        int floors = 1;
        int palette = 0;
    };
    const std::vector<HouseHit>& houseHits() const { return m_hits; }

    // Erstes Haus entlang eines Strahls (Weltkoordinaten). t = Abstand entlang dir.
    std::optional<HouseHit> pickHouse(glm::vec3 origin, glm::vec3 dir, float* tOut = nullptr) const;
    // Abstand bis zum ersten Haus entlang des Strahls (oder maxT, wenn keins im Weg ist)
    float firstHit(glm::vec3 origin, glm::vec3 dir, float maxT) const;
    // Mindesthöhe für die Kamera an dieser Bodenstelle: über dem höchsten Haus im Umkreis margin (sonst 0)
    float clearHeightAt(glm::vec2 p, float margin) const;
    uint32_t version() const { return m_version; }

    // Umriss aus Ecken berechnen (folgt Straßenrändern, noch ohne Beschneiden).
    static Polyline computeOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads);

    // Umriss für die Vorschau beim Zeichnen: wie ein neues Grundstück beschnitten.
    Polyline previewOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads) const;

private:
    // Schneidet Straßen-/Kreuzungsflächen und alle Grundstücke mit kleinerer ID heraus.
    // Ergebnis: größtes übrig bleibendes Stück (leer, wenn nichts bleibt).
    Polyline clipOutline(const Polyline& outline, uint32_t olderThan, const RoadNetwork& roads) const;
    void updateLot(uint32_t id, Lot& lot, const RoadNetwork& roads);
    void addNature(uint32_t id, const Lot& lot);
    // Haus mit Zusammenwachsen (gemeinsame Grundfläche) und Ausbau (Typ, Geschosse)
    static LotLayout::House applyUpgrade(const Lot& lot, size_t index);
    static LotLayout::House mergedBase(const Lot& lot, size_t index);
    // Hochhaus/Wolkenkratzer: Sockelbau, schmalerer Schaft, beim Wolkenkratzer noch eine Krone
    void buildHighRise(const LotLayout::House& house, const HouseSpec& base, const HouseStyle& style, int palette);
    void rebuildMesh();

    std::map<uint32_t, Lot> m_lots;
    uint32_t m_nextId = 1;
    uint32_t m_version = 0;
    MeshData m_mesh;
    std::vector<PiecePlacement> m_pieces;
    std::vector<HouseHit> m_hits;
    const Kit* m_kit = nullptr;
};

} // namespace tt
