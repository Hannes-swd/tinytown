// TinyTown – lebendige Miniatur-Stadt
// Schritt 4: Straßen ziehen (Kurven, Kreuzungen) und freie Grundstücke mit Einrasten.
//
// Tasten:  1 Straße  |  2 Grundstück  |  3 Abreißen  (Details: game/BuildTools.h)
//          T = Stil-Shader an/aus
//          Kamera: siehe game/CameraController.h
//
// Start mit --testscene baut eine kleine Beispielstadt (zum Prüfen ohne Maus).

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "city/Lots.h"
#include "city/Nature.h"
#include "assets/Kit.h"
#include "city/HouseBuilder.h"
#include "city/HouseStyle.h"
#include "city/RoadNetwork.h"
#include "game/BuildTools.h"
#include "game/CameraController.h"
#include "game/DayNight.h"
#include "game/Picking.h"
#include "render/RenderTypes.h"
#include "render/Renderer.h"
#include "render/Materials.h"
#include "render/VulkanContext.h"
#include "ui/Ui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

namespace {

// Feste Kameraansicht von der Kommandozeile (--view)
float g_view[5] = {};
bool g_hasView = false;
bool g_selectDemo = false; // --selectdemo: Haus am Kameraziel auswählen (Screenshots)
bool g_roadTest = false;   // --roadtest: viele Kreuzungsarten zum Prüfen
float g_startHour = 19.0f; // --time h: Uhrzeit beim Start (dann angehalten, für Screenshots)
bool g_fixedTime = false;
bool g_upgradeTest = false; // --upgradetest: Häuser der Testszene in verschiedene Stufen ausbauen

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

// Laterne aus dem Kit: Höhe des Lichtpunkts im Glas (muss zu tools/blender/make_kit.py passen)
constexpr float kLampLightHeight = 3.72f;
const glm::vec3 kLampColor(1.0f, 0.70f, 0.32f); // warmes Natriumdampf-Gelb
// Schornstein aus dem Kit: Höhe, an der der Rauch aufsteigt (Rauchrohre mit Hut, make_kit.py)
constexpr float kChimneySmokeHeight = 2.22f;
constexpr uint32_t kSnowflakes = 9000;   // fallende Flocken (Anteil sichtbar je nach Schneefall-Regler)
constexpr int kSmokePuffs = 8;           // Rauchwolken pro Schornstein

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
void buildTestScene(tt::RoadNetwork& roads, tt::LotCollection& lots) {
    using tt::RoadType;
    roads.addRoad({{-130, 0}, {80, 0}}, RoadType::Street);
    roads.addRoad({{0, -100}, {0, 50}}, RoadType::Avenue);                         // Kreuzung
    roads.addRoad({{25, 0}, {42, 14}, {38, 34}, {0, 38}}, RoadType::Alley);         // Gasse als Kurve

    // Einzelhaus/Villa: an Kreuzungsecke und zwei Straßenrändern eingerastet
    lots.add({onRoadCorner(roads, {-5.5f, 3.5f}), onRoadEdge(roads, {-28, 3.5f}), {-28, 24},
              onRoadEdge(roads, {-5.5f, 24})},
             roads);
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

std::string makeTitle(const tt::BuildTools& tools, bool dream) {
    return std::string("TinyTown  |  [1] Straße  [2] Grundstück  [3] Abreißen  |  ") + tools.statusText() +
           (dream ? "  |  Stil: verträumt (T)" : "  |  Stil: realistisch (T)");
}

int run(bool testScene, bool noInput, bool styleTest) {
    SDL_Window* window = SDL_CreateWindow("TinyTown", 1280, 720,
                                          SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }

    {
        tt::VulkanContext ctx(window);
        tt::Renderer renderer(ctx);
        tt::Ui ui(window, ctx, tt::Renderer::kDepthFormat);

        tt::RoadNetwork roads;
        tt::LotCollection lots;
        tt::NatureCollection nature;
        tt::BuildTools tools(roads, lots, nature);
        tt::CameraController cameraController;
        // Häuser haben eine Hitbox: die Kamera fliegt nicht hinein
        cameraController.setCollider([&lots](glm::vec2 groundPos) {
            return lots.clearHeightAt(groundPos, 1.5f);
        });

        // Bauteil-Kit aus Blender: damit bauen die Grundstücke echte Häuser
        const std::string kitPath = std::string(TT_ASSET_DIR) + "/kit/tt_kit.glb";
        tt::Kit kit;
        std::string kitError;
        if (!kit.load(kitPath, kitError)) {
            std::fprintf(stderr, "[TinyTown] %s\n", kitError.c_str());
        }
        lots.setKit(&kit);

        // Farbtabelle (alle Farbvarianten) auf die Grafikkarte
        {
            std::vector<glm::vec4> table(tt::Renderer::kPaletteTableEntries, glm::vec4(0.6f));
            const auto& palettes = tt::builtinPalettes();
            for (size_t p = 0; p < palettes.size() && p < static_cast<size_t>(tt::kMaxPalettes); ++p) {
                for (int r = 0; r < tt::kRoleCount; ++r) {
                    // rgb = Farbe, a = Oberflächen-Material (für Kit-Bauteile)
                    table[p * tt::kRoleStride + static_cast<size_t>(r)] =
                        glm::vec4(palettes[p].colors[static_cast<size_t>(r)],
                                  tt::materialValue(palettes[p].materials[static_cast<size_t>(r)]));
                }
            }
            renderer.setPaletteTable(table);
        }

        if (testScene) {
            buildTestScene(roads, lots);
            if (g_upgradeTest) {
                applyUpgradeTest(lots);
            }
            // Kleines Wäldchen (von Hand gesetzte Natur)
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
            cameraController.setView(glm::vec3(-20.0f, 0.0f, -10.0f), 1.2f, glm::radians(55.0f), 190.0f);
        }
        if (g_roadTest) {
            buildRoadTest(roads);
        }
        if (styleTest) {
            roads.addRoad({{-40, -11.5f}, {40, -11.5f}}, tt::RoadType::Street);
            cameraController.setView(glm::vec3(-1.0f, 0.0f, -2.0f), -1.75f, glm::radians(22.0f), 46.0f);
        }
        if (g_hasView) {
            cameraController.setView(glm::vec3(g_view[0], 0.0f, g_view[1]), glm::radians(g_view[2]),
                                     glm::radians(g_view[3]), g_view[4]);
        }
        if (g_selectDemo) {
            // Für Screenshots: das Haus, das dem Kameraziel am nächsten ist, auswählen
            const glm::vec2 target(g_view[0], g_view[1]);
            const tt::LotCollection::HouseHit* best = nullptr;
            for (const auto& h : lots.houseHits()) {
                if (!best || glm::distance(h.center, target) < glm::distance(best->center, target)) {
                    best = &h;
                }
            }
            if (best) {
                tools.select({best->lot, best->house});
            }
        }
        // Meshes: Boden fest, Straßen/Grundstücke/Vorschau werden bei Änderungen ersetzt
        tt::MeshData groundData = tt::makeUnitPlane();
        groundData.setMaterial(0, tt::materialValue(tt::Material::Grass)); // Wiese
        const tt::MeshHandle groundMesh = renderer.createMesh(groundData);
        const tt::MeshHandle roadMesh = renderer.createMesh(roads.mesh());
        const tt::MeshHandle lotMesh = renderer.createMesh(lots.mesh());
        const tt::MeshHandle previewMesh = renderer.createMesh({});
        uint32_t roadVersion = roads.version();
        uint32_t lotVersion = lots.version();
        uint32_t natureVersion = 0;

        std::vector<tt::SceneObject> scene(4);
        scene[0].mesh = groundMesh;
        scene[0].model = glm::scale(glm::mat4(1.0f), glm::vec3(300.0f, 1.0f, 300.0f));
        scene[0].color = glm::vec3(0.40f, 0.55f, 0.30f);
        scene[1].mesh = lotMesh;
        scene[2].mesh = roadMesh;
        scene[3].mesh = previewMesh;

        // Stil-Test-Häuser
        tt::MeshData styleBody;
        std::vector<tt::PiecePlacement> stylePieces;
        if (styleTest) {
            buildStyleTest(kit, styleBody, stylePieces);
        }
        const tt::MeshHandle styleMesh = renderer.createMesh(styleBody);
        scene.push_back({});
        scene.back().mesh = styleMesh;

        // Kit-Bauteile: ein Mesh und eine Instanzliste pro Bauteil (ein Zeichenaufruf je Bauteil)
        std::vector<tt::MeshHandle> pieceMeshes;
        std::vector<tt::InstanceHandle> pieceInstances;
        auto syncKitMeshes = [&] {
            const auto& kitPieces = kit.pieces();
            for (size_t i = 0; i < kitPieces.size(); ++i) {
                if (i < pieceMeshes.size()) {
                    renderer.updateMesh(pieceMeshes[i], kit.buildMesh(kitPieces[i]));
                } else {
                    pieceMeshes.push_back(renderer.createMesh(kit.buildMesh(kitPieces[i])));
                    pieceInstances.push_back(renderer.createInstances({}));
                    tt::SceneObject obj;
                    obj.mesh = pieceMeshes.back();
                    obj.instances = pieceInstances.back();
                    scene.push_back(obj);
                }
            }
        };
        // Innenraum hinter dem Glas eines Bauteils (für den Fenster-Shader):
        // x = wie weit der Raumboden unter dem Bauteil-Ursprung liegt, y = halbe Glasbreite
        auto roomParams = [&](size_t pieceIndex) {
            const auto& kitPieces = kit.pieces();
            if (pieceIndex >= kitPieces.size()) {
                return glm::vec2(0.0f);
            }
            const std::string& name = kitPieces[pieceIndex].name;
            if (name == "window_tall" || name == "window_arch") return glm::vec2(0.95f, 0.5f);
            if (name == "window_small") return glm::vec2(0.7f, 0.4f);
            if (name == "shopfront") return glm::vec2(0.0f, 1.2f);
            if (name == "door_main") return glm::vec2(0.0f, 0.55f);
            return glm::vec2(0.0f);
        };
        // Lampen: Lichtquellen (Lichtkegel im Shader) und Leuchtsterne (additive Billboards)
        std::vector<tt::PointLight> lampLights;  // volle Helligkeit; pro Frame mit Tageszeit skaliert
        std::vector<tt::PointLight> frameLights;
        std::vector<tt::InstanceData> glowData;
        tt::MeshData glowQuad;
        {
            const glm::vec3 n(0, 0, 1);
            const glm::vec3 c(1.0f);
            glowQuad.vertices = {{{-1, -1, 0}, n, c, 0.0f}, {{1, -1, 0}, n, c, 0.0f},
                                 {{1, 1, 0}, n, c, 0.0f},   {{-1, 1, 0}, n, c, 0.0f}};
            glowQuad.indices = {0, 1, 2, 0, 2, 3};
        }
        const tt::MeshHandle glowMesh = renderer.createMesh(glowQuad);
        const tt::InstanceHandle glowInstances = renderer.createInstances({});

        // Winter: fallender Schnee (feste Zufallswerte je Flocke, Bewegung rechnet der Shader)
        tt::InstanceHandle snowInstances = tt::kDefaultInstances;
        {
            std::vector<tt::InstanceData> flakes(kSnowflakes);
            uint32_t r = 2463534242u;
            auto next = [&r] {
                r ^= r << 13;
                r ^= r >> 17;
                r ^= r << 5;
                return static_cast<float>(r & 0xFFFFFF) / 16777215.0f;
            };
            for (tt::InstanceData& f : flakes) {
                f.color = glm::vec4(next(), next(), next(), next());
            }
            snowInstances = renderer.createInstances(flakes);
        }
        // Rauch aus den Schornsteinen (wird mit den Bauteilen neu aufgebaut)
        const tt::InstanceHandle smokeInstances = renderer.createInstances({});
        std::vector<tt::InstanceData> smokeData;

        auto uploadPieces = [&] {
            std::vector<std::vector<tt::InstanceData>> perPiece(pieceMeshes.size());
            lampLights.clear();
            glowData.clear();
            smokeData.clear();
            const int chimneyIndex = kit.pieceIndex("chimney");
            auto addSmoke = [&](const glm::mat4& chimney) {
                const glm::vec3 top = glm::vec3(chimney * glm::vec4(0.0f, kChimneySmokeHeight, 0.0f, 1.0f));
                const float h = std::fmod(std::abs(top.x * 12.9898f + top.z * 78.233f), 1.0f);
                if (h > 0.78f) {
                    return; // nicht in jedem Haus wird gerade geheizt
                }
                for (int k = 0; k < kSmokePuffs; ++k) {
                    const float phase = (static_cast<float>(k) + h * 0.7f) / static_cast<float>(kSmokePuffs);
                    const float rnd = std::fmod(h * 37.0f + static_cast<float>(k) * 0.618f, 1.0f);
                    smokeData.push_back({glm::translate(glm::mat4(1.0f), top),
                                         glm::vec4(phase, rnd, 0.7f + 0.3f * h, 0.0f)});
                }
            };
            auto addLamp = [&](glm::vec2 pos, float baseY) {
                const glm::vec3 p(pos.x, baseY + kLampLightHeight, pos.y);
                lampLights.push_back({p, 12.0f, kLampColor, 22.0f});
                const float seed = std::fmod(std::abs(pos.x * 0.731f + pos.y * 1.37f), 1.0f);
                glowData.push_back({glm::scale(glm::translate(glm::mat4(1.0f), p), glm::vec3(2.6f)),
                                    glm::vec4(kLampColor, seed)});
            };
            // Straßenlaternen (automatisch entlang der Straßen)
            const int lampIndex = kit.pieceIndex("street_lamp");
            for (const tt::RoadNetwork::Lamp& lamp : roads.lamps()) {
                const float baseY = lots.lotAt(lamp.position) != 0 ? tt::LotCollection::kLotHeight : 0.0f;
                if (lampIndex >= 0 && static_cast<size_t>(lampIndex) < perPiece.size()) {
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(lamp.position.x, baseY, lamp.position.y));
                    m = glm::rotate(m, std::atan2(lamp.facing.x, lamp.facing.y), glm::vec3(0, 1, 0));
                    perPiece[static_cast<size_t>(lampIndex)].push_back({m, glm::vec4(0.0f)});
                }
                addLamp(lamp.position, baseY);
            }
            auto add = [&](const std::vector<tt::PiecePlacement>& list) {
                for (const tt::PiecePlacement& p : list) {
                    if (p.piece >= 0 && static_cast<size_t>(p.piece) < perPiece.size()) {
                        const glm::vec2 room = roomParams(static_cast<size_t>(p.piece));
                        // Gemeinsamer Raum: in die leere 4. Matrix-Zeile und als negativer Wind (scene.vert)
                        glm::mat4 m = p.transform;
                        float code = 0.0f;
                        if (p.room.w > 0.5f && room.y > 0.0f) {
                            m[0][3] = p.room.x;
                            m[1][3] = p.room.y;
                            m[2][3] = p.room.z;
                            code = -p.room.w;
                        }
                        perPiece[static_cast<size_t>(p.piece)].push_back(
                            {m, glm::vec4(static_cast<float>(p.palette), room.x, room.y, code)});
                        if (p.piece == chimneyIndex) {
                            addSmoke(p.transform);
                        }
                    }
                }
            };
            add(lots.pieces());
            add(stylePieces);
            // Von Hand gesetzte Bäume
            for (const tt::NatureItem& item : nature.items()) {
                const int index = kit.pieceIndex(item.piece);
                if (index < 0 || static_cast<size_t>(index) >= perPiece.size()) {
                    continue;
                }
                glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(item.position.x, item.height, item.position.y));
                m = glm::rotate(m, item.yaw, glm::vec3(0, 1, 0));
                m = glm::scale(m, glm::vec3(item.scale));
                perPiece[static_cast<size_t>(index)].push_back(
                    {m, glm::vec4(static_cast<float>(item.palette), 0.0f, 0.0f, 0.0f)});
                if (item.piece == "street_lamp") {
                    addLamp(item.position, item.height);
                }
            }
            for (size_t i = 0; i < perPiece.size(); ++i) {
                renderer.updateInstances(pieceInstances[i], perPiece[i]);
            }
            renderer.updateInstances(glowInstances, glowData);
            renderer.updateInstances(smokeInstances, smokeData);
        };
        syncKitMeshes();
        uploadPieces();
        {
            tt::SceneObject glowObj;
            glowObj.mesh = glowMesh;
            glowObj.instances = glowInstances;
            glowObj.glow = true;
            scene.push_back(glowObj); // nach allen festen Objekten

            tt::SceneObject smokeObj;
            smokeObj.mesh = glowMesh;
            smokeObj.instances = smokeInstances;
            smokeObj.particles = true;
            smokeObj.surface = tt::SurfaceKind::Smoke;
            scene.push_back(smokeObj);

            tt::SceneObject snowObj;
            snowObj.mesh = glowMesh;
            snowObj.instances = snowInstances;
            snowObj.particles = true;
            snowObj.surface = tt::SurfaceKind::Snowfall;
            scene.push_back(snowObj);
        }

        tt::FrameParams params;
        tt::TimeOfDay timeOfDay;
        timeOfDay.hour = g_startHour;
        timeOfDay.speed = g_fixedTime ? 0.0f : 1.0f;

        bool dream = true;
        bool autoGrow = true;     // Häuser stocken mit der Zeit von selbst auf
        float snowfall = 0.6f;    // Winter: wie stark es schneit (Regler im Ansicht-Tab)
        float growHours = 0.0f;   // Spielzeit seit dem letzten Wachsen
        uint32_t growRandom = 12345u;
        bool roomsReported = false; // Meldung, wenn der Zimmer-Shader im Hintergrund fertig ist
        std::string title;

        Uint64 last = SDL_GetTicksNS();
        const Uint64 start = last;
        bool running = true;

        while (running) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_EVENT_QUIT) {
                    running = false;
                }
                if (noInput) {
                    continue;
                }
                // Klicks und Mausrad über dem Menü gehören dem Menü, nicht der Spielwelt
                if (ui.processEvent(event)) {
                    continue;
                }
                cameraController.handleEvent(event);
                tools.handleEvent(event);
                switch (event.type) {
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_T && !event.key.repeat) {
                        dream = !dream;
                    } else if (event.key.key == SDLK_F5 && !event.key.repeat) {
                        // Kit neu laden (nach Änderungen in Blender)
                        if (kit.load(kitPath, kitError)) {
                            syncKitMeshes();
                            lots.setKit(&kit);
                            styleBody = {};
                            stylePieces.clear();
                            if (styleTest) {
                                buildStyleTest(kit, styleBody, stylePieces);
                            }
                            renderer.updateMesh(styleMesh, styleBody);
                            uploadPieces();
                        }
                    }
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    renderer.notifyResized();
                    break;
                default:
                    break;
                }
            }

            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
                SDL_WaitEvent(nullptr);
                last = SDL_GetTicksNS();
                continue;
            }

            const Uint64 now = SDL_GetTicksNS();
            const float dt = static_cast<float>(now - last) * 1e-9f;
            last = now;

            if (!noInput) {
                cameraController.update(std::min(dt, 0.1f));
            }
            params.camera = cameraController.camera();
            params.shadowRadius = std::clamp(cameraController.distance() * 1.1f, 20.0f, 160.0f);

            // Maus -> Boden, Werkzeuge aktualisieren
            float mx = 0.0f;
            float my = 0.0f;
            SDL_GetMouseState(&mx, &my);
            int ww = 0;
            int wh = 0;
            SDL_GetWindowSize(window, &ww, &wh);
            const glm::vec2 windowSize(static_cast<float>(ww), static_cast<float>(wh));
            const auto ground = tt::screenToGround(params.camera, glm::vec2(mx, my), windowSize);
            const auto ray = tt::screenRay(params.camera, glm::vec2(mx, my), windowSize);
            if (ray && !noInput && !ui.wantsMouse()) {
                tools.setRay(ray->origin, ray->dir);
            } else {
                tools.setRay(std::nullopt, glm::vec3(0, -1, 0));
            }
            const float snapRadius = std::max(1.5f, cameraController.distance() * 0.04f);
            tools.setCursor(noInput || ui.wantsMouse() ? std::nullopt : ground, snapRadius);

            // Geänderte Meshes hochladen
            if (roads.version() != roadVersion) {
                roadVersion = roads.version();
                renderer.updateMesh(roadMesh, roads.mesh());
                uploadPieces(); // Straßenlaternen
            }
            if (lots.version() != lotVersion) {
                lotVersion = lots.version();
                renderer.updateMesh(lotMesh, lots.mesh());
                uploadPieces();
            } else if (nature.version() != natureVersion) {
                uploadPieces();
            }
            if (nature.version() != natureVersion) {
                natureVersion = nature.version();
            }
            renderer.updateMesh(previewMesh, tools.buildPreview());

            // Menü aufbauen (kann Werkzeug und Stil ändern)
            ui.beginFrame();
            ui.buildMenu(tools, lots, dream, timeOfDay, autoGrow, snowfall);

            // Wachsen von selbst: pro halber Spielstunde stockt ein zufälliges Haus auf
            if (autoGrow && !g_fixedTime) {
                growHours += timeOfDay.speed * std::min(dt, 0.1f) / 60.0f;
                if (growHours >= 0.5f) {
                    growHours = 0.0f;
                    lots.growRandom(growRandom = growRandom * 1664525u + 1013904223u);
                }
            }
            ImDrawData* uiDrawData = ui.endFrame();

            const std::string newTitle = makeTitle(tools, dream);
            if (newTitle != title) {
                title = newTitle;
                SDL_SetWindowTitle(window, title.c_str());
            }

            params.dreamStyle = dream;
            params.time = static_cast<float>(now - start) * 1e-9f;
            if (!roomsReported && renderer.roomsReady()) {
                roomsReported = true;
                std::printf("[TinyTown] Zimmer-Shader fertig nach %.1f s\n", params.time);
                std::fflush(stdout);
            }

            // Tageszeit: Sonne/Mond, Himmel, Laternen
            timeOfDay.advance(std::min(dt, 0.1f));
            const tt::DayLight day = tt::computeDayLight(timeOfDay.hour, dream);
            params.sunDirection = day.lightDir;
            params.sunColor = day.lightColor;
            params.ambient = day.ambient;
            params.night = day.lamps;
            params.skyColor = day.sky;
            params.snowfall = snowfall;
            params.haze = 0.55f + 0.6f * snowfall; // bei starkem Schneefall verschwimmt die Ferne mehr
            frameLights.clear();
            if (day.lamps > 0.01f) {
                for (tt::PointLight l : lampLights) {
                    l.intensity *= day.lamps;
                    frameLights.push_back(l);
                }
            }
            params.lights = frameLights;

            renderer.drawFrame(params, scene, uiDrawData);
        }
    } // Renderer und Vulkan-Kontext vor dem Fenster zerstören

    SDL_DestroyWindow(window);
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    bool testScene = false;
    bool noInput = false; // für automatische Screenshots: Maus/Tastatur ignorieren
    bool styleTest = false; // Stil-Test: Häuser aus dem Blender-Kit
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--testscene") == 0) {
            testScene = true;
        } else if (std::strcmp(argv[i], "--noinput") == 0) {
            noInput = true;
        } else if (std::strcmp(argv[i], "--styletest") == 0) {
            styleTest = true;
        } else if (std::strcmp(argv[i], "--selectdemo") == 0) {
            g_selectDemo = true;
        } else if (std::strcmp(argv[i], "--roadtest") == 0) {
            g_roadTest = true;
        } else if (std::strcmp(argv[i], "--upgradetest") == 0) {
            g_upgradeTest = true;
        } else if (std::strcmp(argv[i], "--view") == 0 && i + 5 < argc) {
            // --view x z drehungGrad neigungGrad entfernung (für Screenshots)
            for (int k = 0; k < 5; ++k) {
                g_view[k] = std::strtof(argv[i + 1 + k], nullptr);
            }
            g_hasView = true;
            i += 5;
        } else if (std::strcmp(argv[i], "--time") == 0 && i + 1 < argc) {
            g_startHour = std::strtof(argv[++i], nullptr);
            g_fixedTime = true;
        }
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    int result = 1;
    try {
        result = run(testScene, noInput, styleTest);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[TinyTown] Fehler: %s\n", e.what());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "TinyTown", e.what(), nullptr);
    }

    SDL_Quit();
    return result;
}
