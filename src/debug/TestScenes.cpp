#include "debug/TestScenes.h"
#include "city/Terrain.h"
#include "city/Bridges.h"
#include "geometry/Polygon.h"

#include <algorithm>
#include <cmath>

namespace tt::debug {

// Kann man von 'from' über Ausbaustufen 'to' erreichen?
bool reachable(tt::BuildingType from, tt::BuildingType to) {
    if (from == to) {
        return true;
    }
    for (tt::BuildingType n : tt::stageInfo(from).next) {
        if (reachable(n, to)) {
            return true;
        }
    }
    return false;
}

// Haus Stufe für Stufe bis 'target' ausbauen (wie ein Spieler, der mehrmals klickt), dann aufstocken
void climbTo(tt::LotCollection& lots, uint32_t lot, uint32_t house, tt::BuildingType target, int extraFloors) {
    for (int step = 0; step < 6; ++step) {
        const auto h = lots.houseAt(lot, house);
        if (!h || h->type == target) {
            break;
        }
        bool moved = false;
        for (tt::BuildingType n : tt::stageInfo(h->type).next) {
            if (reachable(n, target)) {
                moved = lots.upgradeTo(lot, house, n);
                break;
            }
        }
        if (!moved) {
            return;
        }
    }
    for (int i = 0; i < extraFloors; ++i) {
        lots.changeFloors(lot, house, 1);
    }
}

void applyUpgradeTest(tt::LotCollection& lots) {
    const std::vector<tt::LotCollection::HouseHit> hits = lots.houseHits();
    const tt::BuildingType targets[] = {tt::BuildingType::Skyscraper, tt::BuildingType::Tower,
                                        tt::BuildingType::Mansion, tt::BuildingType::Commercial};
    for (size_t i = 0; i < hits.size(); i += 3) {
        // erst mit einem Nachbarn zusammenwachsen (falls einer da ist), dann ausbauen
        if ((i / 3) % 2 == 1) {
            for (const auto& n : lots.neighbors(hits[i].lot, hits[i].house)) {
                if (lots.mergeWith(hits[i].lot, hits[i].house, n.house)) {
                    break;
                }
            }
        }
        climbTo(lots, hits[i].lot, hits[i].house, targets[(i / 3) % 4], static_cast<int>(i % 7));
    }
}

// Nächster Punkt auf einem Straßenrand (wie beim Einrasten mit der Maus)
glm::vec2 onRoadEdge(const tt::RoadNetwork& roads, glm::vec2 p) {
    tt::ClosestPoint best;
    for (const tt::RoadNetwork::Boundary& b : roads.boundaries()) {
        const tt::ClosestPoint cp = tt::closestPointOnPolyline(b.line, p);
        if (cp.distance < best.distance) {
            best = cp;
        }
    }
    return best.point;
}

glm::vec2 onRoadCorner(const tt::RoadNetwork& roads, glm::vec2 p) {
    glm::vec2 best = p;
    float bestDist = 1e30f;
    for (glm::vec2 c : roads.corners()) {
        if (glm::distance(c, p) < bestDist) {
            bestDist = glm::distance(c, p);
            best = c;
        }
    }
    return best;
}

// Kleine Beispielstadt mit allen Straßen- und Gebäudetypen.
// Kleines Wäldchen der Teststadt (von Hand gesetzte Natur)
void plantTestForest(tt::NatureCollection& nature) {
    const char* forest[] = {"tree_conifer", "tree_fir", "tree_round", "tree_poplar",
                            "bush",         "tree_conifer", "tree_round_b", "bush_berry"};
    for (uint32_t i = 0; i < 40; ++i) {
        const float a = static_cast<float>(i) * 2.39996f;
        const float r = 2.2f * std::sqrt(static_cast<float>(i));
        tt::NatureItem item;
        item.piece = forest[(i * 7u + i / 3u) % 8u];
        item.position = glm::vec2(-62.0f, 58.0f) + glm::vec2(std::cos(a), std::sin(a)) * r;
        item.yaw = a * 3.0f;
        item.scale = 0.8f + 0.4f * static_cast<float>((i * 37u) % 10u) / 10.0f;
        item.palette = tt::pickNaturePalette(i * 13u);
        nature.add(item);
    }
}

void buildTestScene(tt::RoadNetwork& roads, tt::LotCollection& lots) {
    using tt::RoadType;
    roads.addRoad({{-130, 0}, {80, 0}}, RoadType::Street);
    roads.addRoad({{0, -100}, {0, 50}}, RoadType::Avenue);                         // Kreuzung
    roads.addRoad({{25, 0}, {42, 14}, {38, 34}, {0, 38}}, RoadType::Alley);         // Gasse als Kurve

    // Einzelhaus/Villa: an Kreuzungsecke und zwei Straßenrändern eingerastet
    lots.add({onRoadCorner(roads, {-5.5f, 3.5f}), onRoadEdge(roads, {-28, 3.5f}), {-28, 24},
              onRoadEdge(roads, {-5.5f, 24})},
             roads, 0); // Hansestadt; die übrigen Grundstücke übernehmen den Stil
    // Absichtlich schlampig: über die Hauptstraße und über das Einzelhaus-Grundstück gezeichnet
    lots.add({{-2, 10}, {-45, 10}, {-45, 36}, {-2, 36}}, roads);
    // Langes Eck-Grundstück an Straße und Hauptstraße: Häuserzeile, Eckladen zur Hauptstraße
    lots.add({onRoadCorner(roads, {5.5f, -3.5f}), onRoadEdge(roads, {72, -3.5f}), {72, -24},
              onRoadEdge(roads, {5.5f, -24})},
             roads);
    // Tief an der Hauptstraße: Wohnzeile vorne, Gärten, Gasse, dahinter weiter bebaut
    lots.add({onRoadEdge(roads, {5.5f, -30}), {62, -30}, {62, -92}, onRoadEdge(roads, {5.5f, -92})}, roads);
    // Groß: Teile mit Gassen -> Wohnblöcke
    lots.add({onRoadCorner(roads, {-5.5f, -3.5f}), onRoadEdge(roads, {-75, -3.5f}), {-75, -42},
              onRoadEdge(roads, {-5.5f, -42})},
             roads);
    // Lang und flach an der Straße: Reihenhäuser
    lots.add({onRoadEdge(roads, {-80, -3.5f}), onRoadEdge(roads, {-128, -3.5f}), {-128, -21}, {-80, -21}}, roads);
    // Außen an der Kurve
    lots.add({onRoadEdge(roads, {48, 10}), onRoadEdge(roads, {44, 36}), {58, 44}, {62, 6}}, roads);
    // Innen in der Kurve, fünf Ecken
    lots.add({onRoadEdge(roads, {29, 4}), onRoadEdge(roads, {35, 15}), onRoadEdge(roads, {31, 30}),
              onRoadEdge(roads, {7, 34}), onRoadCorner(roads, {5.5f, 3.5f})},
             roads);
    // Winzig, ohne Straße: Hütte
    lots.add({{-90, 20}, {-80, 20}, {-80, 31}, {-90, 31}}, roads);
    // Frei, L-Form
    lots.add({{-125, 40}, {-100, 40}, {-100, 52}, {-90, 52}, {-90, 72}, {-125, 72}}, roads);

    // Gasse bündig an der Unterkante der L-Form (Einrasten an Grundstücksecken)
    const float hw = tt::roadWidth(RoadType::Alley) * 0.5f;
    const auto a = lots.snapRoadAlong({-125.5f, 39.5f}, 2.0f, hw);
    const auto b = lots.snapRoadAlong({-99.5f, 39.5f}, 2.0f, hw);
    if (a && b) {
        roads.addRoad({a->point, b->point}, RoadType::Alley, {true, true});
        lots.rebuildOutlines(roads);
    }

    // Straßen quer durch Grundstücke: Grundstücke werden zerschnitten
    auto cutRoad = [&](std::vector<glm::vec2> pts, RoadType type) {
        roads.addRoad(pts, type);
        lots.cutByRoad(tt::samplePath(pts, {}, 2.0f), tt::roadWidth(type) * 0.5f, roads);
        lots.rebuildOutlines(roads);
    };
    cutRoad({{-40, 0}, {-40, -55}}, RoadType::Alley);                    // gerade durch den großen Block
    cutRoad({{-132, 56}, {-108, 62}, {-84, 57}}, RoadType::Street);       // Kurve durch die L-Form

    // Selbsttest der Straßenprüfung (nur Ausgabe, nichts wird gebaut)
    struct Case {
        const char* name;
        std::vector<glm::vec2> pts;
        bool expectOk;
    };
    const Case cases[] = {
        {"parallel zu nah", {{-100, 6}, {-60, 6}}, false},
        {"saubere Kreuzung", {{-100, -30}, {-100, 30}}, true},
        {"spitze Kreuzung", {{-120, -10}, {-60, 10}}, false},
        {"Einmündung (T)", {{-110, 0}, {-110, -30}}, true},
        {"spitz vom Knoten", {{0, 0}, {40, 8}}, false},
    };
    for (const Case& c : cases) {
        const auto check = roads.checkRoad(c.pts, RoadType::Street);
        std::printf("[Pruefung] %-18s -> %s %s %s\n", c.name, check.ok ? "ok    " : "NICHT ok",
                    check.ok == c.expectOk ? "(wie erwartet)" : "(FALSCH!)", check.reason);
    }
    std::fflush(stdout);
}

// Gehwege, Fußwege und Zebrastreifen (--walktest)
void buildWalkTest(tt::RoadNetwork& roads, tt::LotCollection& lots) {
    using tt::RoadType;
    auto check = [&](const char* name, std::vector<glm::vec2> pts, RoadType type, bool walk) {
        const auto c = roads.checkRoad(pts, type, {}, 1, walk);
        std::fprintf(stderr, "[Gehwegtest] %-28s %s %s\n", name, c.ok ? "ok" : "NICHT ok", c.reason);
        if (c.ok) {
            roads.addRoad(pts, type, {}, 1, walk);
        }
    };
    check("Straße mit Gehweg", {{-70, 0}, {70, 0}}, RoadType::Street, true);
    check("Hauptstraße mit Gehweg", {{0, -60}, {0, 40}}, RoadType::Avenue, true);
    check("Straße ohne Gehweg", {{-70, 40}, {70, 40}}, RoadType::Street, false);
    check("Gehweg neben Straße", {{-65, 35.2f}, {-9, 35.2f}}, RoadType::Footpath, false);
    check("Gehweg über Straße (Zebra)", {{-30, -25}, {-30, 35.2f}}, RoadType::Footpath, false);
    check("Gehweg über Hauptstraße", {{-25, -30}, {25, -30}}, RoadType::Footpath, false);
    check("Gehweg auf der Straße (falsch)", {{-60, 1}, {-40, 1}}, RoadType::Footpath, false);
    check("Gehweg schräg (falsch)", {{20, -10}, {50, 6}}, RoadType::Footpath, false);
    std::fprintf(stderr, "[Gehwegtest] %zu Zebrastreifen\n", roads.zebras().size());
    for (const auto& z : roads.zebras()) {
        std::fprintf(stderr, "[Gehwegtest]   Zebra bei (%.1f %.1f) Straße %u, halbe Breite %.1f\n", z.pos.x, z.pos.y, z.edge, z.half);
    }
    auto edgeAt = [&](glm::vec2 p) { return onRoadEdge(roads, p); };
    lots.add({onRoadCorner(roads, {-8, 8}), edgeAt({-28, 8}), {-28, 30}, edgeAt({-8, 30})}, roads, 0);
    lots.add({edgeAt({-33, 8}), edgeAt({-66, 8}), {-66, 32}, {-33, 32}}, roads);
    lots.add({onRoadCorner(roads, {8, -8}), edgeAt({60, -8}), {60, -26}, edgeAt({8, -26})}, roads);
    lots.add({onRoadCorner(roads, {-8, -8}), edgeAt({-60, -8}), {-60, -24}, edgeAt({-8, -24})}, roads);
    lots.add({onRoadCorner(roads, {8, 8}), edgeAt({60, 8}), {60, 30}, edgeAt({8, 30})}, roads);
    lots.add({edgeAt({-60, 46}), edgeAt({60, 46}), {60, 66}, {-60, 66}}, roads);
}

// Vier Städte mit eigenem Stil, die zur Mitte hin zusammenwachsen (--cities).
// Zuerst je ein Grundstück außen (gründet die Stadt), dann wächst jede Stadt nach innen;
// in der Mitte treffen sie sich und die Stile mischen sich.
void buildCityTest(tt::RoadNetwork& roads, tt::LotCollection& lots) {
    using tt::RoadType;
    roads.addRoad({{-120, 0}, {120, 0}}, RoadType::Avenue);
    roads.addRoad({{0, -120}, {0, 120}}, RoadType::Street);
    const glm::vec2 signs[4] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
    // Stile der Gründer: London, New York, Moderne Stadt, Bunte Altstadt (Index in builtinCityStyles)
    const int founders[4] = {1, 2, 4, 5};
    for (glm::vec2 s : signs) {
        roads.addRoad({glm::vec2(8, 45) * s, glm::vec2(120, 45) * s}, RoadType::Street);
        roads.addRoad({glm::vec2(60, 8) * s, glm::vec2(60, 120) * s}, RoadType::Street);
    }
    // Rechteck in Quadrant-Koordinaten (|x|, |z|) -> Weltkoordinaten
    auto block = [&](glm::vec2 s, float x0, float z0, float x1, float z1, int style) {
        lots.add({glm::vec2(x0, z0) * s, glm::vec2(x1, z0) * s, glm::vec2(x1, z1) * s, glm::vec2(x0, z1) * s}, roads,
                 style);
    };
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 60, 45, 118, 118, founders[q]); // Gründer außen
    }
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 60, 0, 118, 45, -1); // wächst an der Hauptstraße entlang
        block(signs[q], 0, 45, 60, 118, -1);
    }
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 30, 0, 60, 45, -1); // zur Mitte hin: hier treffen sich die Städte
    }
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 0, 0, 30, 45, -1);
    }
}

// Stil-Test: drei Häuser aus demselben Blender-Kit, mit verschiedenen Stil-Sätzen und Farbvarianten
void buildStyleTest(const tt::Kit& kit, tt::MeshData& mesh, std::vector<tt::PiecePlacement>& pieces) {
    const tt::Polyline plate{{-25, -8}, {23, -8}, {23, 9}, {-25, 9}};
    tt::appendPolygon(mesh, plate, 0.16f, glm::vec3(0.62f, 0.62f, 0.64f));
    tt::appendPolygonWalls(mesh, plate, 0.0f, 0.16f, glm::vec3(0.57f));

    struct Example {
        const char* style;
        const char* palette;
        glm::vec2 center;
        glm::vec2 half;
        int floors;
    };
    const Example examples[] = {
        {"Stadthaus", "Backstein rot", {-15.5f, 0.0f}, {6.0f, 4.5f}, 3},
        {"Chalet", "Alpen", {0.0f, 0.5f}, {5.0f, 4.5f}, 2},
        {"Stadthaus", "Putz pfirsich", {13.5f, 0.0f}, {4.5f, 4.0f}, 2},
    };
    uint32_t seed = 1;
    for (const Example& e : examples) {
        tt::HouseSpec spec;
        spec.center = e.center;
        spec.halfSize = e.half;
        spec.floors = e.floors;
        spec.baseY = 0.16f;
        spec.seed = seed++;
        tt::buildHouse(mesh, pieces, kit, *tt::findStyle(e.style), std::max(0, tt::findPaletteIndex(e.palette)), spec);
    }
}

// Straßen-Test: viele Kreuzungsarten nebeneinander (je Feld 90 m Abstand)
void buildRoadTest(tt::RoadNetwork& realRoads) {
    using tt::RoadType;
    auto at = [](float cx, float cz, float a, float d) {
        return glm::vec2(cx + std::cos(glm::radians(a)) * d, cz + std::sin(glm::radians(a)) * d);
    };
    // Alles um (-90, -90) verschieben, damit es in den Kamerabereich (±120 m) passt
    struct Shifted {
        tt::RoadNetwork& r;
        void addRoad(std::vector<glm::vec2> pts, RoadType t) {
            for (glm::vec2& p : pts) p -= glm::vec2(90.0f, 90.0f);
            r.addRoad(pts, t);
        }
    } roads{realRoads};
    // 1: T im rechten Winkel
    roads.addRoad({{-30, 0}, {30, 0}}, RoadType::Street);
    roads.addRoad({{0, 0}, {0, 30}}, RoadType::Street);
    // 2: T unter 30°
    roads.addRoad({{60, 0}, {120, 0}}, RoadType::Street);
    roads.addRoad({{90, 0}, at(90, 0, 30, 32)}, RoadType::Street);
    // 3: Kreuzung unter 45°
    roads.addRoad({{150, 0}, {210, 0}}, RoadType::Street);
    roads.addRoad({at(180, 0, 225, 25), at(180, 0, 45, 25)}, RoadType::Street);
    // 4: Y-Kreuzung (drei Straßen vom Mittelpunkt)
    roads.addRoad({{0, 90}, at(0, 90, 0, 30)}, RoadType::Street);
    roads.addRoad({{0, 90}, at(0, 90, 140, 30)}, RoadType::Street);
    roads.addRoad({{0, 90}, at(0, 90, 220, 30)}, RoadType::Street);
    // 5: Kurve mündet in eine Gerade
    roads.addRoad({{60, 90}, {120, 90}}, RoadType::Street);
    roads.addRoad({{90, 90}, {104, 104}, {92, 120}}, RoadType::Street);
    // 6: Gasse an Hauptstraße, rechtwinklig und schräg
    roads.addRoad({{150, 90}, {210, 90}}, RoadType::Avenue);
    roads.addRoad({{165, 90}, {165, 118}}, RoadType::Alley);
    roads.addRoad({{190, 90}, at(190, 90, 60, 28)}, RoadType::Alley);
    // 7: enge Kurve (Gasse)
    roads.addRoad({{-20, 170}, {10, 170}, {18, 180}, {10, 190}, {-20, 190}}, RoadType::Alley);
    // 8: zwei Kreuzungen dicht hintereinander
    roads.addRoad({{60, 180}, {120, 180}}, RoadType::Street);
    roads.addRoad({{84, 160}, {84, 200}}, RoadType::Street);
    roads.addRoad({{94, 160}, {94, 200}}, RoadType::Street);
    // 9: Straße endet an einer Straßenecke / Knoten mit vier Ästen, verschiedene Breiten
    roads.addRoad({{150, 180}, {210, 180}}, RoadType::Avenue);
    roads.addRoad({{180, 150}, {180, 210}}, RoadType::Alley);
}

} // namespace tt::debug
