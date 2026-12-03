#pragma once

#include "city/Lots.h"
#include "city/Nature.h"
#include "city/RoadNetwork.h"
#include "geometry/Mesh.h"

#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

union SDL_Event;

namespace tt {

enum class Tool {
    None,     // Auswählen: Klick auf ein Haus wählt es aus
    Road,     // [1] Straße ziehen
    Lot,      // [2] Grundstück zeichnen / Ecken verschieben
    Demolish, // [3] Abreißen
    Nature,   // Bäume/Büsche setzen (Klick) oder verteilen (ziehen)
};

// Bau-Werkzeuge: Eingaben -> Änderungen an Straßen und Grundstücken.
//
//   1 / 2 / 3     Werkzeug wählen (1 nochmal: Straßentyp wechseln)
//   Linksklick    Punkt setzen (bzw. Ecke ziehen, abreißen)
//   Shift+Klick   Straße: scharfe Ecke statt Kurve
//   Enter, Doppelklick oder kurzer Rechtsklick   fertig
//   Rücktaste     letzten Punkt entfernen
//   Esc           abbrechen, nochmal Esc = kein Werkzeug
class BuildTools {
public:
    BuildTools(RoadNetwork& roads, LotCollection& lots, NatureCollection& nature);

    void handleEvent(const SDL_Event& event);

    // Jeden Frame: Bodenpunkt unter der Maus und Einrastradius (wächst mit dem Zoom).
    void setCursor(std::optional<glm::vec2> ground, float snapRadius);
    // Jeden Frame: Sichtstrahl unter der Maus (für die Auswahl von Häusern)
    void setRay(std::optional<glm::vec3> origin, glm::vec3 dir);

    // Ausgewähltes Haus (Grundstück + Index im Grundstück)
    struct HouseRef {
        uint32_t lot = 0;
        uint32_t house = 0;
        bool operator==(const HouseRef&) const = default;
    };
    const std::optional<HouseRef>& selected() const { return m_selected; }
    void clearSelection() { m_selected.reset(); }
    void select(HouseRef ref) { m_selected = ref; }

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    RoadType roadType() const { return m_roadType; }
    void setRoadType(RoadType type) { m_roadType = type; }
    const std::string& naturePiece() const { return m_naturePiece; }
    void setNaturePiece(const std::string& piece) { m_naturePiece = piece; }
    std::string statusText() const;
    // Warum die geplante Straße nicht gebaut werden kann (leer = alles in Ordnung)
    std::string problemText() const;

    // Vorschau (Linien, Markierungen) für den aktuellen Zustand.
    MeshData buildPreview() const;

private:
    enum class SnapKind {
        None,
        Road,       // auf Straßenmitte (Einmündung)
        Node,       // auf Straßenende / Kreuzung
        Start,      // Startpunkt (Grundstück schließen)
        LotCorner,  // Ecke eines Grundstücks
        RoadCorner, // Ecke der Fahrbahn an Kreuzung/Ende
        RoadEdge,   // Straßenrand
        LotEdge,    // Kante eines Grundstücks
        AlignEdge,  // Straße bündig an Grundstückskante
        AlignCorner // Straße biegt um Grundstücksecke
    };
    struct SnapResult {
        glm::vec2 point{0.0f};
        SnapKind kind = SnapKind::None;
    };

    SnapResult snap(glm::vec2 p) const;
    void onLeftDown(bool doubleClick, bool shift);
    bool finish(); // false = ungültig, nichts gebaut
    void cancel();
    bool drawing() const { return !m_points.empty(); }

    void plantAt(glm::vec2 p);

    RoadNetwork& m_roads;
    LotCollection& m_lots;
    NatureCollection& m_nature;
    std::string m_naturePiece = "tree_round";
    bool m_painting = false;          // linke Maustaste gehalten (Natur verteilen)
    glm::vec2 m_lastPaint{1e9f, 1e9f};
    uint32_t m_plantCounter = 0;

    Tool m_tool = Tool::None;
    std::optional<glm::vec3> m_rayOrigin;
    glm::vec3 m_rayDir{0.0f, -1.0f, 0.0f};
    std::optional<HouseRef> m_selected;
    std::optional<HouseRef> m_hovered;
    std::vector<glm::vec2> m_points;
    std::vector<bool> m_sharp; // pro Punkt: scharfe Ecke statt Kurve
    RoadType m_roadType = RoadType::Street;
    RoadNetwork::RoadCheck m_roadCheck; // Prüfung der geplanten Straße
    std::optional<glm::vec2> m_cursor;
    SnapResult m_snap;
    float m_snapRadius = 1.5f;

    std::optional<LotCollection::CornerRef> m_drag; // Ecke wird gerade verschoben
    glm::vec2 m_rightDownPos{0.0f};
};

} // namespace tt
