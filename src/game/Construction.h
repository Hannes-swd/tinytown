#pragma once

#include "city/Lots.h"
#include "geometry/Mesh.h"
#include "render/RenderTypes.h"

#include <glm/glm.hpp>

#include <vector>

namespace tt {

// Bauanimation (etwa 4 Sekunden) für neu gebaute Häuser:
//   1. ein Holzgerüst wächst um das Haus hoch, unten wirbelt Staub,
//   2. das Haus wächst hinter dem Gerüst von unten nach oben (Arbeitsboden an der Baukante),
//   3. eine dicke Staubwolke, darin wird das Gerüst abgebaut, das fertige Haus steht da.
// Das Haus selbst wird im Shader oberhalb der Baukante abgeschnitten (FrameParams::buildSites).
class Construction {
public:
    static constexpr float kDuration = 4.0f; // bis das Gerüst weg ist (Staub verzieht sich danach noch)

    // Baustelle für diese Hitbox (gedrehter Quader) starten; now = Zeit in Sekunden
    void start(const LotCollection::HouseHit& hit, float now);
    // Fertige Baustellen entfernen
    void update(float now);
    bool active() const { return !m_sites.empty(); }
    void clear() { m_sites.clear(); } // neue Stadt geladen
    // Nur für Screenshots: alle Baustellen auf diesem Alter festhalten (< 0 = laufen lassen)
    void setFreeze(float age) { m_freeze = age; }

    // Für den Shader: je Baustelle zwei vec4 (siehe FrameParams::buildSites)
    std::vector<glm::vec4> shaderSites(float now) const;
    // Gerüst, Arbeitsboden, Planen (Welt)
    MeshData scaffold(float now) const;
    // Staubwolken als Partikel (Lage, Deckkraft, Zufall, Größe)
    std::vector<InstanceData> dust(float now) const;

private:
    struct Site {
        glm::vec2 center{0.0f};
        glm::vec2 axisX{1.0f, 0.0f};
        glm::vec2 axisY{0.0f, 1.0f};
        glm::vec2 half{1.0f};
        float baseY = 0.0f;
        float topY = 1.0f;
        float start = 0.0f;
        uint32_t seed = 1;
    };
    std::vector<Site> m_sites;
    float m_freeze = -1.0f;

    float age(const Site& s, float now) const;
    static float scaffoldTop(const Site& s, float age); // Oberkante des Gerüsts (Welt y)
    static float buildEdge(const Site& s, float age);   // Baukante: darüber ist das Haus noch nicht da
    void appendSite(MeshData& mesh, const Site& s, float age) const;
};

} // namespace tt
