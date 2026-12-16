#include "city/Civic.h"

#include "city/HouseStyle.h"
#include "game/VehicleCatalog.h"
#include "geometry/Polygon.h"
#include "render/Materials.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace tt {

namespace {

constexpr float kPi = glm::pi<float>();

// "#rrggbb" (sRGB) -> linear
glm::vec3 hex(const char* h) {
    const unsigned long v = std::strtoul(h + 1, nullptr, 16);
    auto lin = [](unsigned long c) { return std::pow(static_cast<float>(c & 0xFF) / 255.0f, 2.2f); };
    return {lin(v >> 16), lin(v >> 8), lin(v)};
}

uint32_t hashU(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// Wunschmaße des Hauptgebäudes je Stufe (Breite an der Straße, Tiefe) – wächst mit der Fläche mit
glm::vec2 baseSize(CivicType type, int level) {
    static const glm::vec2 kSizes[kCivicTypes][kCivicMaxLevel] = {
        {{16, 12}, {24, 14}, {34, 18}}, // Feuerwehr
        {{18, 14}, {30, 18}, {44, 24}}, // Krankenhaus
        {{22, 12}, {34, 16}, {46, 22}}, // Schule
        {{14, 11}, {20, 13}, {28, 16}}, // Polizei
        {{18, 13}, {26, 16}, {36, 20}}, // Rathaus
        {{10, 20}, {14, 26}, {18, 34}}, // Kirche (Schiff von der Straße weg)
        {{14, 12}, {20, 15}, {28, 18}}, // Bibliothek
        {{18, 14}, {28, 18}, {40, 24}}, // Museum
        {{40, 30}, {50, 40}, {60, 46}}, // Heizkraftwerk (Versorgung: füllt ohnehin die Fläche)
        {{40, 40}, {50, 50}, {60, 60}}, // Windpark
        {{30, 24}, {40, 30}, {50, 36}}, // Solarpark
        {{30, 24}, {40, 30}, {50, 36}}, // Wasserwerk
        {{30, 24}, {40, 30}, {50, 36}}, // Müllhof
        {{20, 16}, {30, 24}, {40, 32}}, // Park (füllt die Fläche)
        {{16, 12}, {24, 18}, {32, 24}}, // Stadtplatz
        {{10, 10}, {14, 14}, {18, 18}}, // Brunnen
        {{10, 10}, {14, 14}, {18, 18}}, // Denkmal
        {{30, 24}, {40, 30}, {50, 36}}, // Busbahnhof (füllt die Fläche)
        {{30, 24}, {40, 30}, {50, 36}}, // Fabrik (füllt die Fläche)
        {{30, 24}, {40, 30}, {50, 36}}, // Lager (füllt die Fläche)
        {{20, 12}, {28, 14}, {38, 16}}, // Pflegeheim
        {{24, 20}, {34, 28}, {44, 36}}, // Friedhof (füllt die Fläche)
        {{30, 24}, {40, 30}, {50, 36}}, // Straßenbahn-Betriebshof (füllt die Fläche)
        {{40, 16}, {50, 20}, {60, 24}}, // Bahnhof (füllt die Fläche)
        {{30, 24}, {40, 30}, {50, 36}}, // Tanklager
        {{30, 24}, {40, 30}, {50, 36}}, // Sägewerk
        {{30, 24}, {40, 30}, {50, 36}}, // Ziegelei
        {{20, 12}, {30, 16}, {40, 20}}, // Ladenzeile
        {{24, 20}, {34, 26}, {44, 32}}, // Supermarkt
        {{16, 14}, {22, 18}, {28, 22}}, // Bürohaus
        {{18, 14}, {24, 18}, {30, 22}}, // Hotel
        {{30, 24}, {40, 30}, {56, 40}}, // Autohaus / Einkaufszentrum
    };
    const int t = std::clamp(static_cast<int>(type) - 1, 0, kCivicTypes - 1);
    return kSizes[t][std::clamp(level, 1, kCivicMaxLevel) - 1];
}

// Größtes achsparalleles Rechteck (im Rahmen ax/ay) innerhalb des Umrisses, auf einem 1-m-Raster
struct LocalRect {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    float w() const { return u1 - u0; }
    float d() const { return v1 - v0; }
};

LocalRect largestRect(const Polyline& outline, glm::vec2 origin, glm::vec2 ax, glm::vec2 ay) {
    const Polyline inner = insetPolygon(outline, 0.6f);
    const Polyline& test = inner.size() >= 3 ? inner : outline;
    float uMin = 1e9f, uMax = -1e9f, vMin = 1e9f, vMax = -1e9f;
    for (glm::vec2 p : outline) {
        const glm::vec2 d = p - origin;
        uMin = std::min(uMin, glm::dot(d, ax));
        uMax = std::max(uMax, glm::dot(d, ax));
        vMin = std::min(vMin, glm::dot(d, ay));
        vMax = std::max(vMax, glm::dot(d, ay));
    }
    const float cell = std::max(1.0f, std::max(uMax - uMin, vMax - vMin) / 160.0f);
    const int nu = std::max(1, static_cast<int>((uMax - uMin) / cell));
    const int nv = std::max(1, static_cast<int>((vMax - vMin) / cell));
    auto inside = [&](int i, int j) {
        const glm::vec2 p = origin + ax * (uMin + (static_cast<float>(i) + 0.5f) * cell) +
                            ay * (vMin + (static_cast<float>(j) + 0.5f) * cell);
        return pointInPolygon(test, p);
    };
    // Histogramm-Verfahren: Zeile für Zeile (entlang v) Säulenhöhen, darin größtes Rechteck
    std::vector<int> height(static_cast<size_t>(nu), 0);
    LocalRect best;
    float bestArea = 0.0f;
    for (int j = 0; j < nv; ++j) {
        for (int i = 0; i < nu; ++i) {
            height[static_cast<size_t>(i)] = inside(i, j) ? height[static_cast<size_t>(i)] + 1 : 0;
        }
        std::vector<int> stack;
        for (int i = 0; i <= nu; ++i) {
            const int h = i < nu ? height[static_cast<size_t>(i)] : 0;
            while (!stack.empty() && height[static_cast<size_t>(stack.back())] >= h) {
                const int top = stack.back();
                stack.pop_back();
                const int hh = height[static_cast<size_t>(top)];
                const int left = stack.empty() ? 0 : stack.back() + 1;
                const float area = static_cast<float>(hh * (i - left));
                if (hh > 0 && area > bestArea) {
                    bestArea = area;
                    best.u0 = uMin + static_cast<float>(left) * cell;
                    best.u1 = uMin + static_cast<float>(i) * cell;
                    best.v1 = vMin + static_cast<float>(j + 1) * cell;
                    best.v0 = best.v1 - static_cast<float>(hh) * cell;
                }
            }
            if (i < nu) {
                stack.push_back(i);
            }
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
// Bauen im Rahmen des Hauptgebäudes: x entlang der Straße, z von der Straße weg (vorne = -z), y hoch
// ---------------------------------------------------------------------------
class Frame {
public:
    Frame(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const LotLayout::House& main,
          float baseY, std::vector<AddonLight>& lights)
        : m_body(body), m_pieces(pieces), m_kit(kit), m_c(main.center), m_ax(main.axisX), m_ay(main.axisY),
          m_base(baseY), m_lights(lights) {
        hx = main.halfSize.x;
        hz = main.halfSize.y;
    }
    float hx = 1.0f;
    float hz = 1.0f;

    glm::vec2 at(float x, float z) const { return m_c + m_ax * x + m_ay * z; }
    glm::vec3 world(float x, float y, float z) const {
        const glm::vec2 p = at(x, z);
        return {p.x, m_base + y, p.y};
    }
    glm::mat4 basis(float x, float y, float z, float yaw = 0.0f) const {
        glm::mat4 b(1.0f);
        b[0] = glm::vec4(m_ax.x, 0.0f, m_ax.y, 0.0f);
        b[1] = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
        b[2] = glm::vec4(m_ay.x, 0.0f, m_ay.y, 0.0f);
        b[3] = glm::vec4(world(x, y, z), 1.0f);
        return glm::rotate(b, yaw, glm::vec3(0, 1, 0));
    }

    void box(float cx, float cz, float bx, float bz, float y0, float y1, glm::vec3 color, Material m) {
        const size_t mark = m_body.vertices.size();
        appendOrientedBox(m_body, at(cx, cz), m_ax, m_ay, {bx, bz}, m_base + y0, m_base + y1, color);
        m_body.setMaterial(mark, materialValue(m));
    }
    // Form aus dem Ursprung (achsparallel gebaut) in den Rahmen setzen
    void shape(const MeshData& src, const glm::mat4& m, Material mat) {
        const glm::mat3 n = glm::mat3(m);
        const bool mirrored = glm::determinant(n) < 0.0f;
        const auto first = static_cast<uint32_t>(m_body.vertices.size());
        for (Vertex v : src.vertices) {
            v.position = glm::vec3(m * glm::vec4(v.position, 1.0f));
            const glm::vec3 nn = n * v.normal;
            v.normal = glm::length(nn) > 1e-6f ? glm::normalize(nn) : glm::vec3(0, 1, 0);
            v.material = materialValue(mat);
            m_body.vertices.push_back(v);
        }
        for (size_t i = 0; i + 2 < src.indices.size(); i += 3) {
            const uint32_t a = first + src.indices[i];
            const uint32_t b = first + src.indices[i + 1];
            const uint32_t c = first + src.indices[i + 2];
            if (mirrored) {
                m_body.indices.insert(m_body.indices.end(), {a, c, b});
            } else {
                m_body.indices.insert(m_body.indices.end(), {a, b, c});
            }
        }
    }
    void cylinder(float x, float y, float z, float r, float h, glm::vec3 color, Material m, int sides = 12) {
        MeshData s;
        appendCylinder(s, glm::vec3(0.0f), glm::vec3(2.0f * r, h, 2.0f * r), color, sides);
        shape(s, basis(x, y, z), m);
    }
    // Pyramide (4 Seiten, an den Wänden ausgerichtet) oder Kegel
    void spire(float x, float y, float z, float halfW, float h, glm::vec3 color, Material m, int sides = 4) {
        MeshData s;
        const float w = sides == 4 ? halfW * 2.0f * 1.4142f : halfW * 2.0f;
        appendCone(s, glm::vec3(0.0f), glm::vec3(w, h, w), color, sides);
        shape(s, basis(x, y, z, sides == 4 ? kPi * 0.25f : 0.0f), m);
    }
    void dome(float x, float y, float z, float r, glm::vec3 color, Material m) {
        MeshData s;
        appendSphere(s, glm::vec3(0.0f, -r, 0.0f), glm::vec3(2.0f * r), color, 8, 16);
        shape(s, basis(x, y, z), m);
    }
    // Giebeldreieck (Dreiecksprisma) an der Vorderseite: Breite bx*2, Höhe h, Tiefe d
    void pediment(float x, float y, float z, float bx, float h, float d, glm::vec3 color, Material m) {
        MeshData s;
        appendGableRoof(s, glm::vec3(0.0f), glm::vec3(d, h, bx * 2.0f), color); // First entlang x -> drehen
        shape(s, basis(x, y, z, kPi * 0.5f), m);
    }
    // Uhr an einer Wand: Scheibe mit Zeigern, normal zeigt nach (nx, nz)
    void clock(float x, float y, float z, float r, float yaw, glm::vec3 face, glm::vec3 hands) {
        MeshData s;
        appendCylinder(s, glm::vec3(0.0f), glm::vec3(2.0f * r, 0.12f, 2.0f * r), face, 16);
        glm::mat4 m = basis(x, y, z, yaw);
        shape(s, glm::rotate(m, -kPi * 0.5f, glm::vec3(1, 0, 0)), Material::Paint);
        MeshData hs;
        appendBox(hs, glm::vec3(0.0f, r * 0.3f, 0.0f), glm::vec3(0.08f, r * 0.6f, 0.04f), hands);
        appendBox(hs, glm::vec3(r * 0.22f, 0.0f, 0.0f), glm::vec3(r * 0.45f, 0.08f, 0.04f), hands);
        shape(hs, glm::translate(m, glm::vec3(0.0f, 0.0f, -0.14f)), Material::Metal);
    }
    void column(float x, float z, float y0, float h, float r, glm::vec3 color) {
        cylinder(x, y0, z, r, h, color, Material::Stone, 12);
        box(x, z, r * 1.25f, r * 1.25f, y0, y0 + 0.25f, color * 0.95f, Material::Stone);       // Basis
        box(x, z, r * 1.3f, r * 1.3f, y0 + h - 0.3f, y0 + h, color * 0.95f, Material::Stone); // Kapitell
    }
    // Haus aus dem Baukasten im Rahmen (Mitte cx/cz, halbe Maße)
    float house(const HouseStyle& style, int palette, float cx, float cz, float bx, float bz, int floors, uint32_t seed,
                bool door, std::array<bool, 4> attached = {}, float y0 = 0.0f, bool attic = false) {
        HouseSpec spec;
        spec.center = at(cx, cz);
        spec.axisX = m_ax;
        spec.axisY = m_ay;
        spec.halfSize = {bx, bz};
        spec.floors = std::max(1, floors);
        spec.baseY = m_base + y0;
        spec.seed = seed;
        spec.attached = attached;
        spec.door = door;
        spec.attic = attic;
        spec.noRooftop = true;
        return buildHouse(m_body, m_pieces, m_kit, style, palette, spec);
    }
    // Bauteil aus dem Kit (z. B. Schornstein-Aufsatz mit Rauch, Fahrzeug); vorne = +z des Bauteils
    bool piece(const char* name, float x, float y, float z, float yaw, float scale, int palette) {
        const int index = m_kit.pieceIndex(name);
        if (index < 0) {
            return false;
        }
        m_pieces.push_back({index, glm::scale(basis(x, y, z, yaw), glm::vec3(scale)), palette});
        return true;
    }
    // Drehkörper um die senkrechte Achse bei (x, z): Profil (Radius, Höhe ab y0) von unten nach oben.
    // inside = Innenwand (Normalen nach innen), z. B. im Kühlturm
    void lathe(float x, float y0, float z, const std::vector<glm::vec2>& prof, glm::vec3 color, Material m,
               int sides = 24, bool inside = false) {
        MeshData s;
        for (size_t i = 0; i + 1 < prof.size(); ++i) {
            const glm::vec2 a = prof[i];
            const glm::vec2 b = prof[i + 1];
            const float dr = b.x - a.x;
            const float dh = b.y - a.y;
            const auto first = static_cast<uint32_t>(s.vertices.size());
            for (int j = 0; j <= sides; ++j) {
                const float ang = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(sides);
                const float c = std::cos(ang);
                const float sn = std::sin(ang);
                glm::vec3 n(c * dh, -dr, sn * dh);
                n = glm::length(n) > 1e-6f ? glm::normalize(n) : glm::vec3(0, 1, 0);
                if (inside) {
                    n = -n;
                }
                s.vertices.push_back({glm::vec3(c * a.x, a.y, sn * a.x), n, color});
                s.vertices.push_back({glm::vec3(c * b.x, b.y, sn * b.x), n, color});
            }
            for (uint32_t j = 0; j < static_cast<uint32_t>(sides); ++j) {
                const uint32_t b0 = first + j * 2;
                if (inside) {
                    s.indices.insert(s.indices.end(), {b0, b0 + 3, b0 + 2, b0, b0 + 1, b0 + 3});
                } else {
                    s.indices.insert(s.indices.end(), {b0, b0 + 2, b0 + 3, b0, b0 + 3, b0 + 1});
                }
            }
        }
        shape(s, basis(x, y0, z), m);
    }
    // Schräger Balken von a nach b (Rahmen-Koordinaten x, y, z), Querschnitt w x h
    void beam(glm::vec3 a, glm::vec3 b, float w, float h, glm::vec3 color, Material m) {
        const glm::vec3 d = b - a;
        const float len = glm::length(d);
        if (len < 1e-3f) {
            return;
        }
        MeshData s;
        appendBox(s, glm::vec3(0.0f), glm::vec3(len, h, w), color);
        const glm::vec3 mid = (a + b) * 0.5f;
        glm::mat4 t = basis(mid.x, mid.y, mid.z, -std::atan2(d.z, d.x));
        t = glm::rotate(t, std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z)), glm::vec3(0, 0, 1));
        shape(s, t, m);
    }
    void lamp(float x, float z, float scale = 0.85f) {
        const int index = m_kit.pieceIndex("street_lamp");
        if (index < 0) {
            return;
        }
        m_pieces.push_back({index, glm::scale(basis(x, 0.0f, z), glm::vec3(scale)), 0});
        light(world(x, 3.72f * scale, z), glm::vec3(1.0f, 0.72f, 0.38f), 9.0f, 14.0f, 2.0f);
    }
    void light(glm::vec3 p, glm::vec3 color, float radius, float intensity, float glow) {
        m_lights.push_back({p, color, radius, intensity, glow});
    }
    // Leuchte an der Fassade (Glas leuchtet nachts) mit Licht davor
    void wallLight(float x, float y, float z, glm::vec3 color, float radius = 6.0f) {
        box(x, z, 0.18f, 0.12f, y - 0.18f, y + 0.18f, color, Material::Emissive);
        light(world(x, y, z - 0.4f), color, radius, 8.0f, 1.0f);
    }
    // Treppe vor dem Eingang (zur Straße hin): Stufen bis Höhe h
    void steps(float x, float zFront, float bx, float h, int count, glm::vec3 color) {
        for (int i = 0; i < count; ++i) {
            const float depth = static_cast<float>(count - i) * 0.35f;
            box(x, zFront - depth * 0.5f, bx, depth * 0.5f, -0.05f, h * static_cast<float>(i + 1) / static_cast<float>(count),
                color, Material::Stone);
        }
    }

private:
    MeshData& m_body;
    std::vector<PiecePlacement>& m_pieces;
    const Kit& m_kit;
    glm::vec2 m_c, m_ax, m_ay;
    float m_base;
    std::vector<AddonLight>& m_lights;
};

// Stil des Stadtteils für einen Baukörper: Fassade aus dem Look eines normalen Gebäudetyps,
// angepasst für öffentliche Bauten (keine Läden, keine Balkone, eigene Dachform)
struct Look {
    HouseStyle style;
    int palette = 0;
};
Look lookOf(BuildingType like, int cityStyle, uint32_t seed, std::vector<RoofKind> roofs, float floorHeight = 0.0f) {
    const TypeLook& t = lookFor(like, cityStyle);
    const HouseStyle* s = findStyle(t.style);
    Look l;
    l.style = s != nullptr ? *s : builtinStyles().front();
    l.style.roofs = std::move(roofs);
    l.style.balconyChance = 0.0f;
    l.style.towerChance = 0.0f;
    l.style.bayChance = 0.0f;
    l.style.waterTowerChance = 0.0f;
    l.style.waterTankChance = 0.0f;
    l.style.rooftopChance = 0.0f;
    if (floorHeight > 0.0f) {
        l.style.floorHeight = floorHeight;
    }
    l.palette = std::max(0, pickPalette(t.families, seed));
    return l;
}
const Palette& pal(const Look& l) { return builtinPalettes()[static_cast<size_t>(l.palette)]; }

const glm::vec3 kWhiteStone = hex("#e9e4da");
const glm::vec3 kFireRed = hex("#b3261e");
const glm::vec3 kPoliceBlue = hex("#1f4fa0");
const glm::vec3 kCopper = hex("#5f9e86");
const glm::vec3 kGold = hex("#d9b04a");
const glm::vec3 kDark = hex("#2b2b30");

// --- Feuerwehr ------------------------------------------------------------
void fireStation(Frame& f, int level, int city, uint32_t seed) {
    Look hallLook = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 5.4f);
    hallLook.style.plinthHeight = 0.3f;
    Look office = lookOf(BuildingType::Apartment, city, seed + 1, {level >= 3 ? RoofKind::Flat : RoofKind::Hip});
    office.palette = hallLook.palette;
    const float W = f.hx * 2.0f;
    const float hallW = W * 0.6f;
    const float offW = W - hallW;
    const float hallX = -f.hx + hallW * 0.5f;
    const float offX = f.hx - offW * 0.5f;
    // Fahrzeughalle: vorne keine Fenster (dort sind die Tore)
    const float hallTop = f.house(hallLook.style, hallLook.palette, hallX, 0.0f, hallW * 0.5f, f.hz, 1, seed, false,
                                  {true, false, false, true});
    const int doors = std::max(1, static_cast<int>(hallW / 4.6f));
    const float pitch = hallW / static_cast<float>(doors);
    for (int i = 0; i < doors; ++i) {
        const float x = -f.hx + pitch * (static_cast<float>(i) + 0.5f);
        f.box(x, -f.hz - 0.03f, 1.75f, 0.06f, 0.05f, 4.35f, kWhiteStone, Material::Stone);  // Rahmen
        f.box(x, -f.hz - 0.07f, 1.55f, 0.06f, 0.1f, 4.2f, kFireRed, Material::Paint);      // Tor
        for (int k = 1; k < 5; ++k) {                                                     // Lamellen
            const float y = 0.1f + 4.1f * static_cast<float>(k) / 5.0f;
            f.box(x, -f.hz - 0.13f, 1.5f, 0.02f, y - 0.03f, y + 0.03f, kFireRed * 0.7f, Material::Paint);
        }
        f.box(x, -f.hz - 0.13f, 1.2f, 0.02f, 2.6f, 3.3f, hex("#cfe3ef"), Material::Glass); // Fensterband im Tor
        f.wallLight(x, 4.7f, -f.hz - 0.12f, glm::vec3(1.0f, 0.8f, 0.55f), 5.0f);
    }
    // rotes Band mit Schriftfeld über den Toren
    f.box(hallX, -f.hz - 0.06f, hallW * 0.5f, 0.06f, hallTop - 0.95f, hallTop - 0.45f, kFireRed, Material::Paint);
    f.box(hallX, -f.hz - 0.1f, hallW * 0.22f, 0.04f, hallTop - 0.88f, hallTop - 0.52f, kWhiteStone, Material::Paint);
    // Wache mit Büros und Mannschaftsräumen
    const int floors = level >= 3 ? 3 : 2;
    const float offDepth = f.hz * 2.0f * (level >= 2 ? 0.7f : 1.0f);
    f.house(office.style, office.palette, offX, -f.hz + offDepth * 0.5f, offW * 0.5f, offDepth * 0.5f, floors, seed + 3,
            true, {false, false, true, false}, 0.0f, level >= 3);
    // Schlauchturm (zum Trocknen der Schläuche)
    if (level >= 2) {
        const float t = level >= 3 ? 2.0f : 1.6f;
        const float tx = f.hx - t - 0.2f;
        const float tz = f.hz - t - 0.2f;
        const float top = f.house(office.style, office.palette, tx, tz, t, t, level >= 3 ? 6 : 5, seed + 5, false);
        f.box(tx, tz, t + 0.08f, t + 0.08f, top - 0.9f, top - 0.5f, kFireRed, Material::Paint);
        f.spire(tx, top, tz, t + 0.25f, 1.8f, pal(office).color(Role::Roof), Material::RoofTiles);
    }
    // Sirene auf dem Dach der Halle
    f.cylinder(hallX, hallTop, f.hz * 0.4f, 0.08f, 1.6f, kDark, Material::Metal, 6);
    f.cylinder(hallX, hallTop + 1.6f, f.hz * 0.4f, 0.35f, 0.4f, hex("#c9c9c9"), Material::Metal, 10);
    f.lamp(offX, -f.hz - 1.6f);
}

// --- Krankenhaus ------------------------------------------------------------
void hospital(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::Apartment, city, seed, {RoofKind::Flat});
    const float W = f.hx * 2.0f;
    const float mainW = level == 1 ? W : W * (level == 2 ? 0.5f : 0.42f);
    const int floors = level == 1 ? 3 : (level == 2 ? 5 : 7);
    const float top = f.house(l.style, l.palette, 0.0f, 0.0f, mainW * 0.5f, f.hz, floors, seed, true,
                              {false, false, level >= 2, level >= 2}, 0.0f, level >= 3);
    if (level >= 2) {
        const float wingW = (W - mainW) * 0.5f;
        const float wingD = f.hz * 2.0f * 0.8f;
        for (float s : {-1.0f, 1.0f}) {
            f.house(l.style, l.palette, s * (mainW * 0.5f + wingW * 0.5f), -f.hz + wingD * 0.5f, wingW * 0.5f, wingD * 0.5f,
                    level == 2 ? 3 : 4, seed + (s > 0 ? 7u : 11u), false, {false, false, s > 0, s < 0});
        }
    }
    // Vordach am Eingang
    const float cz = -f.hz - 2.2f;
    f.box(0.0f, cz, 3.4f, 2.2f, 3.05f, 3.3f, kWhiteStone, Material::Metal);
    for (float s : {-1.0f, 1.0f}) {
        f.cylinder(s * 3.0f, 0.0f, cz - 1.8f, 0.12f, 3.05f, hex("#bfc4c8"), Material::Metal, 8);
    }
    f.wallLight(0.0f, 2.9f, cz, glm::vec3(1.0f, 0.95f, 0.85f), 7.0f);
    // rotes Kreuz an der Front (leuchtet nachts)
    const float cy = top - 1.6f;
    const glm::vec3 red = hex("#e0262a");
    f.box(mainW * 0.25f, -f.hz - 0.1f, 0.25f, 0.06f, cy - 0.8f, cy + 0.8f, red, Material::Emissive);
    f.box(mainW * 0.25f, -f.hz - 0.1f, 0.8f, 0.06f, cy - 0.25f, cy + 0.25f, red, Material::Emissive);
    f.light(f.world(mainW * 0.25f, cy, -f.hz - 0.6f), red, 5.0f, 5.0f, 0.8f);
    // Landeplatz auf dem Dach
    if (level >= 3) {
        const float r = std::min(mainW * 0.5f, f.hz) * 0.62f;
        f.cylinder(0.0f, top + 0.05f, 0.0f, r, 0.12f, hex("#4a4d52"), Material::Asphalt, 20);
        f.box(-r * 0.32f, 0.0f, 0.18f, r * 0.45f, top + 0.17f, top + 0.19f, kWhiteStone, Material::Paint);
        f.box(r * 0.32f, 0.0f, 0.18f, r * 0.45f, top + 0.17f, top + 0.19f, kWhiteStone, Material::Paint);
        f.box(0.0f, 0.0f, r * 0.32f, 0.16f, top + 0.17f, top + 0.19f, kWhiteStone, Material::Paint);
        for (int i = 0; i < 8; ++i) {
            const float a = kPi * 0.25f * static_cast<float>(i);
            const float x = std::cos(a) * r * 0.95f;
            const float z = std::sin(a) * r * 0.95f;
            f.box(x, z, 0.1f, 0.1f, top + 0.17f, top + 0.32f, hex("#ffd27a"), Material::Emissive);
        }
        f.light(f.world(0.0f, top + 1.0f, 0.0f), hex("#ffd27a"), r * 1.6f, 6.0f, 0.5f);
    }
    f.lamp(-mainW * 0.5f - 1.0f, -f.hz - 1.5f);
}

// --- Schule ----------------------------------------------------------------
void school(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::Apartment, city, seed, {RoofKind::GableEaves, RoofKind::Hip});
    l.style.roofs = {hashU(seed) % 2 == 0 ? RoofKind::GableEaves : RoofKind::Hip};
    const float D = f.hz * 2.0f;
    const float mainD = std::min(D * (level == 1 ? 1.0f : 0.5f), 12.0f);
    const int floors = level >= 3 ? 3 : 2;
    const float top = f.house(l.style, l.palette, 0.0f, -f.hz + mainD * 0.5f, f.hx, mainD * 0.5f, floors, seed, true);
    // Seitenflügel nach hinten: Stufe 2 einer (L), Stufe 3 beide (U)
    if (level >= 2 && D - mainD > 4.0f) {
        const float wingW = std::min(f.hx * 0.5f, 7.0f);
        const float wingD = D - mainD;
        for (float s : level >= 3 ? std::vector<float>{-1.0f, 1.0f} : std::vector<float>{1.0f}) {
            f.house(l.style, l.palette, s * (f.hx - wingW * 0.5f), f.hz - wingD * 0.5f, wingW * 0.5f, wingD * 0.5f, floors,
                    seed + (s > 0 ? 3u : 5u), false, {true, false, false, false});
        }
    }
    // Uhrtürmchen mitten auf dem Dach und Uhr über dem Eingang
    if (level >= 2) {
        const float zc = -f.hz + mainD * 0.5f;
        const float ridge = top + mainD * 0.5f * 0.75f; // ungefähr Firsthöhe
        f.box(0.0f, zc, 1.1f, 1.1f, top - 0.5f, ridge + 1.6f, pal(l).color(Role::Wall), Material::Plaster);
        f.box(0.0f, zc, 1.25f, 1.25f, ridge + 1.6f, ridge + 1.8f, kWhiteStone, Material::Stone);
        f.spire(0.0f, ridge + 1.8f, zc, 1.35f, 2.2f, kCopper, Material::Copper);
        f.clock(0.0f, ridge + 0.6f, zc - 1.12f, 0.65f, 0.0f, kWhiteStone, kDark);
        f.box(0.0f, zc, 0.03f, 0.03f, ridge + 4.0f, ridge + 4.8f, kGold, Material::Metal);
    }
    // Vordach über dem Eingang
    f.box(0.0f, -f.hz - 1.0f, 2.2f, 1.0f, 3.0f, 3.2f, pal(l).color(Role::Frame), Material::Metal);
    f.wallLight(0.0f, 2.8f, -f.hz - 1.0f, glm::vec3(1.0f, 0.85f, 0.6f));
    f.lamp(-f.hx + 1.0f, -f.hz - 1.5f);
    f.lamp(f.hx - 1.0f, -f.hz - 1.5f);
}

// --- Polizei ---------------------------------------------------------------
void police(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::Commercial, city, seed, {level >= 3 ? RoofKind::Flat : RoofKind::Hip});
    const float W = f.hx * 2.0f;
    const float mainW = level == 1 ? W : W * 0.68f;
    const float mainX = -f.hx + mainW * 0.5f;
    const int floors = level + 1;
    f.house(l.style, l.palette, mainX, 0.0f, mainW * 0.5f, f.hz, floors, seed, true, {false, false, false, level >= 2},
            0.0f, level >= 3);
    // blaues Band mit weißem Streifen über dem Erdgeschoss
    const float by = l.style.plinthHeight + l.style.floorHeight - 0.05f;
    f.box(mainX, -f.hz - 0.05f, mainW * 0.5f, 0.06f, by, by + 0.45f, kPoliceBlue, Material::Paint);
    f.box(mainX, -f.hz - 0.09f, mainW * 0.5f, 0.03f, by + 0.18f, by + 0.27f, kWhiteStone, Material::Paint);
    // Schild und Blaulicht am Eingang
    f.box(mainX, -f.hz - 0.12f, 1.4f, 0.05f, by + 0.6f, by + 1.2f, kPoliceBlue, Material::Paint);
    f.box(mainX, -f.hz - 0.16f, 1.1f, 0.02f, by + 0.78f, by + 1.02f, kWhiteStone, Material::Paint);
    f.wallLight(mainX + 1.9f, by - 0.6f, -f.hz - 0.15f, hex("#3a7bff"), 6.0f);
    // Garagen für die Streifenwagen
    if (level >= 2) {
        Look g = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 4.0f);
        g.palette = l.palette;
        const float gW = W - mainW;
        const float gX = f.hx - gW * 0.5f;
        f.house(g.style, g.palette, gX, 0.0f, gW * 0.5f, f.hz, 1, seed + 9, false, {true, false, true, false});
        const int doors = std::max(1, static_cast<int>(gW / 3.8f));
        for (int i = 0; i < doors; ++i) {
            const float x = f.hx - gW + gW / static_cast<float>(doors) * (static_cast<float>(i) + 0.5f);
            f.box(x, -f.hz - 0.04f, 1.45f, 0.06f, 0.05f, 3.0f, hex("#5b6b7c"), Material::Paint);
            for (int k = 1; k < 4; ++k) {
                const float y = 0.05f + 2.95f * static_cast<float>(k) / 4.0f;
                f.box(x, -f.hz - 0.1f, 1.4f, 0.02f, y - 0.025f, y + 0.025f, hex("#465564"), Material::Paint);
            }
        }
    }
    f.lamp(mainX - 2.5f, -f.hz - 1.5f);
}

// --- Rathaus ---------------------------------------------------------------
void townHall(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::Mansion, city, seed, {RoofKind::Hip});
    const float W = f.hx * 2.0f;
    const float D = f.hz * 2.0f;
    const float mainW = level == 3 ? W * 0.62f : W;
    const int floors = level == 1 ? 2 : 3;
    const float mainD = D * 0.85f;
    const float mz = -f.hz + mainD * 0.5f;
    const float top = f.house(l.style, l.palette, 0.0f, mz, mainW * 0.5f, mainD * 0.5f, floors, seed, false,
                              {false, false, level == 3, level == 3});
    if (level == 3) {
        const float wingW = (W - mainW) * 0.5f;
        for (float s : {-1.0f, 1.0f}) {
            f.house(l.style, l.palette, s * (mainW * 0.5f + wingW * 0.5f), -f.hz + mainD * 0.4f, wingW * 0.5f, mainD * 0.4f, 2,
                    seed + (s > 0 ? 5u : 9u), false, {false, false, s > 0, s < 0});
        }
    }
    // Uhrturm in der Mitte der Front
    const float t = 1.8f + 0.4f * static_cast<float>(level);
    const float tz = -f.hz + t - 0.6f;
    const float towerTop = f.house(l.style, l.palette, 0.0f, tz, t, t, floors + level + 1, seed + 2, true);
    for (int side = 0; side < 4; ++side) {
        const float yaw = kPi * 0.5f * static_cast<float>(side);
        const glm::vec2 n(std::sin(yaw), -std::cos(yaw)); // Front, rechts, hinten, links
        f.clock(n.x * (t + 0.02f), towerTop - 1.4f, tz + n.y * (t + 0.02f), std::min(1.1f, t * 0.45f), yaw, kWhiteStone,
                kDark);
    }
    f.box(0.0f, tz, t + 0.15f, t + 0.15f, towerTop, towerTop + 0.25f, kWhiteStone, Material::Stone);
    f.spire(0.0f, towerTop + 0.25f, tz, t + 0.1f, 2.5f + 1.5f * static_cast<float>(level), kCopper, Material::Copper);
    f.box(0.0f, tz, 0.04f, 0.04f, towerTop + 2.5f + 1.5f * level, towerTop + 3.6f + 1.5f * level, kGold, Material::Metal);
    // Säulenvorbau mit Giebeldreieck (ab Stufe 2), Treppe
    if (level >= 2) {
        const int cols = level == 2 ? 4 : 6;
        const float span = std::min(mainW * 0.5f - 1.0f, static_cast<float>(cols) * 1.4f);
        const float pz = -f.hz - 2.0f;
        const float h = top * 0.62f;
        for (int i = 0; i < cols; ++i) {
            const float x = -span + 2.0f * span * static_cast<float>(i) / static_cast<float>(cols - 1);
            f.column(x, pz - 0.4f, 0.4f, h - 0.4f, 0.32f, kWhiteStone);
        }
        f.box(0.0f, pz + 0.6f, span + 0.7f, 1.6f, h, h + 0.7f, kWhiteStone, Material::Stone);
        f.pediment(0.0f, h + 0.7f, pz + 0.6f, span + 0.7f, 1.4f, 3.2f, kWhiteStone, Material::Stone);
        f.steps(0.0f, pz - 0.9f, span + 0.5f, 0.4f, 3, kWhiteStone);
    }
    // Fahnenmasten
    const int flags = level + 1;
    const glm::vec3 flagColors[4] = {hex("#c8102e"), hex("#f2c230"), hex("#1f4fa0"), hex("#2e8b57")};
    for (int i = 0; i < flags; ++i) {
        const float x = (static_cast<float>(i) - static_cast<float>(flags - 1) * 0.5f) * 2.4f + (level >= 2 ? 0.0f : 0.0f);
        const float z = -f.hz - (level >= 2 ? 5.0f : 2.5f);
        f.cylinder(x, 0.0f, z, 0.06f, 7.0f, hex("#d8d8d8"), Material::Metal, 6);
        f.box(x + 0.75f, z, 0.7f, 0.02f, 5.6f, 6.8f, flagColors[i % 4], Material::Fabric);
    }
    f.lamp(-mainW * 0.5f + 0.8f, -f.hz - 1.4f);
    f.lamp(mainW * 0.5f - 0.8f, -f.hz - 1.4f);
}

// --- Kirche ----------------------------------------------------------------
void church(Frame& f, int level, int city, uint32_t seed) {
    Look nave = lookOf(BuildingType::Villa, city, seed, {RoofKind::GableFront}, 3.8f);
    nave.style.roofPitchDeg = 52.0f;
    nave.style.archedGroundChance = 1.0f;
    nave.style.cornices = false;
    nave.style.shutterChance = 0.0f;
    nave.style.flowerBoxChance = 0.0f;
    nave.style.dormerChance = 0.0f;
    nave.style.ivyChance = 0.35f;
    const int stone = findPaletteIndex("Kalkstein");
    if (stone >= 0 && hashU(seed) % 3 != 0) {
        nave.palette = stone;
    }
    Look tower = nave;
    tower.style.roofs = {RoofKind::Flat};
    tower.style.floorHeight = 3.4f;
    const float D = f.hz * 2.0f;
    const float naveW = f.hx * (level == 1 ? 0.8f : 0.62f);
    const float t = std::max(2.0f, f.hx * 0.32f);
    const float naveFront = -f.hz + 2.0f * t - 0.4f;
    const float naveD = f.hz - naveFront;
    f.house(nave.style, nave.palette, 0.0f, naveFront + naveD * 0.5f, naveW, naveD * 0.5f, 2, seed, false,
            {true, false, false, false});
    // Querschiff
    if (level >= 2) {
        const float qz = f.hz - D * 0.3f;
        f.house(nave.style, nave.palette, 0.0f, qz, f.hx, std::min(naveW, D * 0.14f), 2, seed + 3, false);
    }
    // Apsis (halbrunder Chor hinten)
    if (level >= 3) {
        const float r = naveW * 0.85f;
        f.cylinder(0.0f, 0.0f, f.hz - r * 0.3f, r, 6.0f, pal(nave).color(Role::Wall), Material::Stone, 16);
        f.spire(0.0f, 6.0f, f.hz - r * 0.3f, r, 2.8f, pal(nave).color(Role::Roof), Material::RoofTiles, 16);
    }
    // Turm mit Spitze, Uhr und Kreuz
    const int towerFloors = 4 + level;
    const float tz = -f.hz + t;
    const float towerTop = f.house(tower.style, tower.palette, 0.0f, tz, t, t, towerFloors, seed + 1, true);
    f.box(0.0f, tz, t + 0.15f, t + 0.15f, towerTop, towerTop + 0.3f, pal(tower).color(Role::Plinth), Material::Stone);
    const float spireH = 5.0f + 3.0f * static_cast<float>(level);
    f.spire(0.0f, towerTop + 0.3f, tz, t, spireH, level >= 3 ? kCopper : pal(nave).color(Role::Roof),
            level >= 3 ? Material::Copper : Material::RoofTiles, 8);
    const float crossY = towerTop + 0.3f + spireH;
    f.box(0.0f, tz, 0.06f, 0.06f, crossY - 0.1f, crossY + 1.3f, kGold, Material::Metal);
    f.box(0.0f, tz, 0.45f, 0.06f, crossY + 0.75f, crossY + 0.87f, kGold, Material::Metal);
    f.clock(0.0f, towerTop - 1.5f, tz - t - 0.02f, std::min(1.0f, t * 0.42f), 0.0f, kWhiteStone, kDark);
    // Rosette über dem Portal
    f.clock(0.0f, 5.2f, tz - t - 0.02f, 0.9f, 0.0f, hex("#6f8fb8"), pal(tower).color(Role::Frame));
    // Seitentürme an der Front (Stufe 3)
    if (level >= 3) {
        for (float s : {-1.0f, 1.0f}) {
            const float x = s * (naveW - 1.0f);
            const float y = f.house(tower.style, tower.palette, x, naveFront + 1.0f, 1.0f, 1.0f, 3, seed + 7, false);
            f.spire(x, y, naveFront + 1.0f, 1.1f, 3.5f, pal(nave).color(Role::Roof), Material::RoofTiles, 8);
        }
    }
    f.lamp(-t - 1.5f, -f.hz - 1.2f);
    f.lamp(t + 1.5f, -f.hz - 1.2f);
}

// --- Bibliothek / Museum ---------------------------------------------------
void classical(Frame& f, int level, int city, uint32_t seed, bool museum) {
    Look l = lookOf(BuildingType::Mansion, city, seed, {level == 1 && !museum ? RoofKind::Hip : RoofKind::Flat},
                    museum ? 4.4f : 0.0f);
    l.style.shutterChance = 0.0f;
    l.style.flowerBoxChance = 0.0f;
    l.style.archedGroundChance = 1.0f;
    const int stone = findPaletteIndex("Kalkstein");
    if (stone >= 0 && museum) {
        l.palette = stone;
    }
    const float W = f.hx * 2.0f;
    const float mainW = (museum && level >= 2) ? W * (level == 2 ? 0.66f : 0.52f) : W;
    const int floors = level >= 3 ? 3 : 2;
    const float top = f.house(l.style, l.palette, 0.0f, 0.0f, mainW * 0.5f, f.hz, floors, seed, true,
                              {false, false, mainW < W, mainW < W}, 0.0f, false);
    if (mainW < W) {
        const float wingW = (W - mainW) * 0.5f;
        const glm::vec3 banner[2] = {hex("#9e1b32"), hex("#1f3f7a")};
        for (float s : {-1.0f, 1.0f}) {
            const float wx = s * (mainW * 0.5f + wingW * 0.5f);
            const float wd = f.hz * 0.8f;
            const float wTop = f.house(l.style, l.palette, wx, -f.hz + wd, wingW * 0.5f, wd, 2, seed + (s > 0 ? 3u : 5u), false,
                                       {false, false, s > 0, s < 0});
            // Ausstellungsfahnen an den Flügeln
            f.box(wx, -f.hz - 0.15f, 0.55f, 0.04f, wTop - 4.5f, wTop - 0.6f, banner[s > 0 ? 1 : 0], Material::Fabric);
        }
    }
    // Säulenfront mit Gebälk und Giebeldreieck
    const int cols = level == 1 ? 4 : (level == 2 ? 6 : 8);
    const float span = std::min(mainW * 0.5f - 0.8f, static_cast<float>(cols - 1) * 0.9f + 0.6f);
    const float h = level == 1 ? std::min(top, 4.2f) : top - 0.4f;
    const float pz = -f.hz - 1.6f;
    f.box(0.0f, pz + 0.2f, span + 0.8f, 1.8f, -0.05f, 0.45f, kWhiteStone, Material::Stone); // Podest
    f.steps(0.0f, pz - 1.6f, span * 0.7f, 0.45f, 3, kWhiteStone);
    for (int i = 0; i < cols; ++i) {
        const float x = -span + 2.0f * span * static_cast<float>(i) / static_cast<float>(cols - 1);
        f.column(x, pz - 0.6f, 0.45f, h - 0.45f, museum ? 0.38f : 0.3f, kWhiteStone);
    }
    f.box(0.0f, pz + 0.2f, span + 0.6f, 1.6f, h, h + 0.75f, kWhiteStone, Material::Stone);
    if (level >= 2 || museum) {
        f.pediment(0.0f, h + 0.75f, pz + 0.2f, span + 0.6f, 1.2f + 0.3f * static_cast<float>(level), 3.2f, kWhiteStone,
                   Material::Stone);
    }
    // Kuppel (Museum ab Stufe 3, Bibliothek: Lesesaal-Laterne)
    if (museum && level >= 3) {
        const float r = std::min(mainW * 0.5f, f.hz) * 0.42f;
        f.cylinder(0.0f, top, 0.0f, r * 1.02f, 2.2f, kWhiteStone, Material::Stone, 20);
        f.dome(0.0f, top + 2.2f, 0.0f, r, kCopper, Material::Copper);
        f.cylinder(0.0f, top + 2.2f + r * 0.95f, 0.0f, 0.5f, 1.0f, kWhiteStone, Material::Stone, 10);
        f.dome(0.0f, top + 3.2f + r * 0.95f, 0.0f, 0.55f, kCopper, Material::Copper);
    } else if (!museum && level >= 3) {
        f.box(0.0f, 0.0f, 2.4f, 2.4f, top, top + 1.8f, hex("#cfe3ef"), Material::Glass);
        f.spire(0.0f, top + 1.8f, 0.0f, 2.6f, 1.4f, kCopper, Material::Copper);
    }
    f.lamp(-span - 1.4f, pz - 1.2f);
    f.lamp(span + 1.4f, pz - 1.2f);
}

// ===========================================================================
// Versorgung: Strom, Wasser, Müll. Das "Hauptgebäude" ist hier die ganze nutzbare Fläche (hx, hz),
// alles wird darin verteilt. Vorne (-z) liegt die Straße.
// ===========================================================================
const glm::vec3 kConcrete = hex("#bdbab3");
const glm::vec3 kBrickRed = hex("#8e4a36");
const glm::vec3 kSteelGrey = hex("#8f969c");
const glm::vec3 kYardGrey = hex("#6c6d70");

// Windräder im Raster: Abstand ~24 m (kleine Fläche: eins)
struct WindGrid {
    int nx = 1;
    int nz = 1;
};
WindGrid windGrid(glm::vec2 half) {
    WindGrid g;
    g.nx = std::clamp(static_cast<int>(half.x * 2.0f / 24.0f), 1, 8);
    g.nz = std::clamp(static_cast<int>((half.y * 2.0f - 4.0f) / 24.0f), 1, 8);
    return g;
}
// Solarmodule: Reihen alle 5 m, Tische à 3,6 m
struct SolarGrid {
    int rows = 1;
    int tables = 1; // je Reihe
};
SolarGrid solarGrid(glm::vec2 half) {
    SolarGrid g;
    g.rows = std::clamp(static_cast<int>((half.y * 2.0f - 7.0f) / 5.0f), 1, 40);
    g.tables = std::clamp(static_cast<int>((half.x * 2.0f - 2.0f) / 3.6f), 1, 60);
    return g;
}

// Kleines Umspannwerk (Trafos, Portal, Zaun) mit Mitte (x, z), halbe Größe s
void substation(Frame& f, float x, float z, float s) {
    f.box(x, z, s, s, -0.05f, 0.08f, hex("#8a857c"), Material::Gravel);
    for (float k : {-0.45f, 0.45f}) {
        f.box(x + k * s, z + 0.15f * s, 0.9f, 0.7f, 0.0f, 1.9f, hex("#4b5157"), Material::Metal); // Trafo
        for (int r = -2; r <= 2; ++r) { // Kühlrippen
            f.box(x + k * s + static_cast<float>(r) * 0.32f, z + 0.15f * s - 0.78f, 0.06f, 0.1f, 0.2f, 1.7f,
                  hex("#3c4146"), Material::Metal);
        }
        for (int r = -1; r <= 1; ++r) { // Isolatoren
            f.cylinder(x + k * s + static_cast<float>(r) * 0.45f, 1.9f, z + 0.15f * s, 0.09f, 0.7f, hex("#c9b9a3"),
                       Material::Paint, 6);
        }
    }
    // Portal: zwei Masten und Querträger
    for (float k : {-0.85f, 0.85f}) {
        f.box(x + k * s, z - 0.5f * s, 0.12f, 0.12f, 0.0f, 5.2f, kSteelGrey, Material::Metal);
    }
    f.box(x, z - 0.5f * s, s * 0.95f, 0.1f, 4.9f, 5.15f, kSteelGrey, Material::Metal);
    // Zaun: Pfosten und Gitter (dünn)
    const float e = s + 0.3f;
    for (int side = 0; side < 4; ++side) {
        const bool alongX = side < 2;
        const float c = side % 2 == 0 ? -e : e;
        if (alongX) {
            f.box(x, z + c, e, 0.03f, 0.0f, 1.8f, hex("#9aa0a6"), Material::Metal);
        } else {
            f.box(x + c, z, 0.03f, e, 0.0f, 1.8f, hex("#9aa0a6"), Material::Metal);
        }
    }
    f.light(f.world(x, 4.0f, z), glm::vec3(1.0f, 0.9f, 0.7f), 8.0f, 6.0f, 0.6f);
}

// Industrie-Schornstein aus Ziegeln mit rot-weißen Ringen; Kit-Schornstein oben = Rauch
void stack(Frame& f, float x, float z, float h, float r) {
    f.box(x, z, r * 1.5f, r * 1.5f, -0.05f, 1.2f, kConcrete, Material::Stone); // Sockel
    f.cylinder(x, 1.2f, z, r, h * 0.6f, kBrickRed, Material::Brick, 16);
    f.cylinder(x, 1.2f + h * 0.6f, z, r * 0.82f, h * 0.4f - 1.2f, kBrickRed, Material::Brick, 16);
    for (int i = 0; i < 2; ++i) {
        const float y = h - 2.6f + static_cast<float>(i) * 1.3f;
        f.cylinder(x, y, z, r * 0.84f, 0.65f, kFireRed, Material::Paint, 16);
        f.cylinder(x, y + 0.65f, z, r * 0.84f, 0.65f, kWhiteStone, Material::Paint, 16);
    }
    f.box(x, z, r * 0.25f, r * 0.25f, h, h + 0.05f, kDark, Material::Metal);
    f.piece("chimney", x, h - 0.6f, z, 0.0f, r * 1.1f, 0);
    // Flugwarnlicht
    f.box(x, z - r * 0.84f, 0.15f, 0.1f, h - 0.4f, h - 0.1f, hex("#ff3020"), Material::Emissive);
    f.light(f.world(x, h, z), hex("#ff3020"), 5.0f, 3.0f, 0.9f);
}

// --- Heizkraftwerk ----------------------------------------------------------
void coalPlant(Frame& f, int level, uint32_t seed) {
    const float W = f.hx * 2.0f;
    const float D = f.hz * 2.0f;
    const float hallW = std::clamp(W * 0.46f, 10.0f, 30.0f);
    const float hallD = std::clamp(D * 0.42f, 8.0f, 20.0f);
    const float hallH = 9.0f + 2.0f * static_cast<float>(level);
    const float hallX = -f.hx + hallW * 0.5f + 1.0f;
    const float hallZ = -f.hz + hallD * 0.5f + 1.5f;
    // Hof
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, kYardGrey, Material::Asphalt);
    // Kesselhaus aus Ziegeln mit hohen Fenstern
    f.box(hallX, hallZ, hallW * 0.5f, hallD * 0.5f, 0.0f, hallH, kBrickRed, Material::Brick);
    f.box(hallX, hallZ, hallW * 0.5f + 0.25f, hallD * 0.5f + 0.25f, hallH, hallH + 0.6f, kConcrete, Material::Stone);
    f.box(hallX, hallZ, hallW * 0.5f, hallD * 0.5f, hallH + 0.6f, hallH + 0.7f, hex("#77736c"), Material::Gravel);
    const int windows = std::max(2, static_cast<int>(hallW / 3.4f));
    for (int i = 0; i < windows; ++i) {
        const float x = hallX - hallW * 0.5f + hallW * (static_cast<float>(i) + 0.5f) / static_cast<float>(windows);
        f.box(x, hallZ - hallD * 0.5f - 0.04f, 0.75f, 0.06f, 2.2f, hallH - 1.8f, hex("#e9d9a8"), Material::Emissive);
        f.box(x, hallZ - hallD * 0.5f - 0.1f, 0.85f, 0.04f, hallH - 1.8f, hallH - 1.5f, kConcrete, Material::Stone);
        for (int k = 1; k < 4; ++k) { // Sprossen
            const float y = 2.2f + (hallH - 4.0f) * static_cast<float>(k) / 4.0f;
            f.box(x, hallZ - hallD * 0.5f - 0.1f, 0.75f, 0.03f, y - 0.05f, y + 0.05f, kDark, Material::Metal);
        }
    }
    // Maschinenhaus (niedriger Anbau) und Tor
    const float annexW = std::min(8.0f, hallW * 0.4f);
    f.box(hallX + hallW * 0.5f + annexW * 0.5f, hallZ + hallD * 0.15f, annexW * 0.5f, hallD * 0.35f, 0.0f, 6.0f,
          kBrickRed * 0.92f, Material::Brick);
    f.box(hallX + hallW * 0.5f + annexW * 0.5f, hallZ + hallD * 0.15f, annexW * 0.5f + 0.15f, hallD * 0.35f + 0.15f, 6.0f,
          6.4f, kConcrete, Material::Stone);
    f.box(hallX - hallW * 0.25f, hallZ - hallD * 0.5f - 0.08f, 1.8f, 0.06f, 0.0f, 4.2f, hex("#3d4a52"), Material::Metal);
    // Schornsteine hinter dem Kesselhaus (je Stufe einer)
    const float stackH = 24.0f + 6.0f * static_cast<float>(level);
    const float stackZ = std::min(hallZ + hallD * 0.5f + 3.0f, f.hz - 2.5f);
    for (int i = 0; i < level; ++i) {
        const float x = hallX - hallW * 0.3f + hallW * 0.3f * static_cast<float>(i);
        stack(f, x, stackZ, stackH, 1.5f);
    }
    // Kühlturm(e) hinten rechts (ab Stufe 2)
    const float R = std::clamp(std::min(f.hx, f.hz) * 0.32f, 5.0f, 10.0f);
    const int towers = level >= 3 && W > 4.0f * R + 30.0f ? 2 : (level >= 2 ? 1 : 0);
    for (int t = 0; t < towers; ++t) {
        const float x = f.hx - R - 1.5f - static_cast<float>(t) * (2.0f * R + 2.0f);
        const float z = f.hz - R - 1.5f;
        const float H = 2.3f * R;
        const std::vector<glm::vec2> prof = {{R, 0.0f},          {R * 0.86f, H * 0.3f}, {R * 0.74f, H * 0.62f},
                                             {R * 0.71f, H * 0.78f}, {R * 0.75f, H},       {R * 0.69f, H}};
        // Stützen-Ring unten (Luft-Einlass): dunkler Streifen
        f.cylinder(x, 0.0f, z, R * 1.01f, 1.4f, hex("#4a4a4c"), Material::Metal, 28);
        f.lathe(x, 1.4f, z, prof, kConcrete, Material::Plaster, 28);
        std::vector<glm::vec2> in;
        for (const glm::vec2& p : prof) {
            in.push_back({p.x - 0.25f, p.y});
        }
        in.pop_back();
        f.lathe(x, 1.4f, z, in, kConcrete * 0.6f, Material::Plaster, 28, true);
        f.cylinder(x, H * 0.55f, z, R * 0.7f, 0.1f, hex("#3a3d40"), Material::None, 24); // dunkler Grund innen
    }
    // Kohlenhalden vorne rechts mit Förderband zum Kesselhaus
    const float pileX0 = hallX + hallW * 0.5f + annexW + 3.0f;
    const float pileX1 = f.hx - 2.0f;
    const float pileZ = -f.hz + std::min(D * 0.25f, 9.0f);
    if (pileX1 - pileX0 > 6.0f) {
        const int piles = std::clamp(static_cast<int>((pileX1 - pileX0) / 10.0f), 1, 1 + level);
        for (int i = 0; i < piles; ++i) {
            const float x = pileX0 + (pileX1 - pileX0) * (static_cast<float>(i) + 0.5f) / static_cast<float>(piles);
            const float r = std::min(4.5f, (pileX1 - pileX0) / static_cast<float>(piles) * 0.45f);
            MeshData cone;
            appendCone(cone, glm::vec3(0.0f), glm::vec3(2.0f * r, r * 0.7f, 2.0f * r * 0.8f), hex("#26262a"), 12);
            f.shape(cone, f.basis(x, 0.0f, pileZ, static_cast<float>(hashU(seed + i) % 100) * 0.03f), Material::Gravel);
        }
        f.beam(glm::vec3(pileX0 + 1.0f, 1.0f, pileZ), glm::vec3(hallX + hallW * 0.5f, hallH * 0.8f, hallZ),
               1.1f, 0.5f, kSteelGrey, Material::Metal);
        f.beam(glm::vec3(pileX0 + 1.0f, 0.0f, pileZ), glm::vec3(pileX0 + 1.0f, 1.0f, pileZ), 0.4f, 0.4f, kSteelGrey,
               Material::Metal);
    }
    // Umspannwerk vorne links neben dem Tor (oder hinten links)
    const float subS = 4.0f + static_cast<float>(level);
    if (f.hz * 2.0f > hallD + 2.0f * subS + 6.0f) {
        substation(f, -f.hx + subS + 1.2f, f.hz - subS - 1.2f, subS);
    }
    f.lamp(hallX + hallW * 0.5f + 1.5f, -f.hz + 0.8f);
    f.lamp(-f.hx + 1.0f, -f.hz + 0.8f);
}

// --- Windpark ---------------------------------------------------------------
void windTurbine(Frame& f, float x, float z, int level, float spin) {
    const float h = 20.0f + 6.0f * static_cast<float>(level);
    const float R = 7.0f + 2.0f * static_cast<float>(level);
    const glm::vec3 white = hex("#eef0f1");
    f.box(x, z, 2.0f, 2.0f, -0.05f, 0.4f, kConcrete, Material::Stone); // Fundament
    f.cylinder(x, 0.4f, z, 0.95f, h * 0.5f, white, Material::Paint, 14);
    f.cylinder(x, 0.4f + h * 0.5f, z, 0.7f, h * 0.5f - 0.4f, white, Material::Paint, 14);
    f.box(x, z, 0.98f, 0.98f, 0.4f, 3.0f, hex("#5f8f6a"), Material::Paint); // grüner Fuß (Ringe)
    f.box(x, z - 0.97f, 0.45f, 0.05f, 0.5f, 2.6f, kSteelGrey, Material::Metal); // Tür
    // Gondel und Nabe (Rotor zeigt zur Straße)
    f.box(x, z + 0.5f, 0.85f, 2.0f, h - 0.1f, h + 1.6f, white, Material::Paint);
    const float hubZ = z - 1.75f;
    const float hubY = h + 0.75f;
    f.dome(x, hubY, hubZ - 0.3f, 0.9f, white, Material::Paint);
    for (int b = 0; b < 3; ++b) {
        const float a = spin + 2.0f * kPi * static_cast<float>(b) / 3.0f;
        MeshData blade;
        appendBox(blade, glm::vec3(0.0f, R * 0.18f + 0.6f, 0.0f), glm::vec3(1.0f, R * 0.36f, 0.22f), white);
        appendBox(blade, glm::vec3(0.12f, R * 0.68f + 0.6f, 0.0f), glm::vec3(0.62f, R * 0.64f, 0.14f), white);
        appendBox(blade, glm::vec3(0.12f, R + 0.45f, 0.0f), glm::vec3(0.5f, 0.6f, 0.13f), hex("#d33a2c"));
        glm::mat4 t = f.basis(x, hubY, hubZ - 0.6f);
        t = glm::rotate(t, a, glm::vec3(0, 0, 1));
        f.shape(blade, t, Material::Paint);
    }
    // Flugwarnlicht auf der Gondel
    f.box(x, z + 1.8f, 0.14f, 0.14f, h + 1.6f, h + 1.85f, hex("#ff3020"), Material::Emissive);
    f.light(f.world(x, h + 2.0f, z + 1.8f), hex("#ff3020"), 6.0f, 3.0f, 1.0f);
}

void windPark(Frame& f, int level, uint32_t seed) {
    const WindGrid g = windGrid({f.hx, f.hz});
    const float px = f.hx * 2.0f / static_cast<float>(g.nx);
    const float pz = (f.hz * 2.0f - 4.0f) / static_cast<float>(g.nz);
    for (int i = 0; i < g.nx; ++i) {
        for (int k = 0; k < g.nz; ++k) {
            const float x = -f.hx + px * (static_cast<float>(i) + 0.5f);
            const float z = -f.hz + 4.0f + pz * (static_cast<float>(k) + 0.5f);
            windTurbine(f, x, z, level, static_cast<float>(hashU(seed + static_cast<uint32_t>(i * 31 + k)) % 628) * 0.01f);
        }
    }
    // Schotterweg und Übergabestation vorne
    f.box(0.0f, -f.hz + 1.6f, f.hx - 0.5f, 1.4f, -0.05f, 0.07f, hex("#8a857c"), Material::Gravel);
    f.box(-f.hx + 3.0f, -f.hz + 2.0f, 1.8f, 1.3f, 0.0f, 2.6f, hex("#cfd2cc"), Material::Plaster);
    f.box(-f.hx + 3.0f, -f.hz + 2.0f, 2.0f, 1.5f, 2.6f, 2.8f, kSteelGrey, Material::Metal);
    f.box(-f.hx + 3.0f, -f.hz + 0.68f, 0.5f, 0.04f, 0.1f, 2.1f, kSteelGrey, Material::Metal);
}

// --- Solarpark --------------------------------------------------------------
void solarPark(Frame& f, int level) {
    const SolarGrid g = solarGrid({f.hx, f.hz});
    const float tilt = 0.5f; // ~29° zur Straße (Süden) geneigt
    const float tableW = 3.2f;
    const float tableD = level >= 2 ? 2.6f : 1.9f;
    const float lift = level >= 3 ? 1.4f : 0.7f;
    const glm::vec3 cell = hex("#1d2b4a");
    const float pitchX = (f.hx * 2.0f - 2.0f) / static_cast<float>(g.tables);
    for (int r = 0; r < g.rows; ++r) {
        const float z = -f.hz + 6.0f + 5.0f * static_cast<float>(r);
        for (int t = 0; t < g.tables; ++t) {
            const float x = -f.hx + 1.0f + pitchX * (static_cast<float>(t) + 0.5f);
            // Gestell
            for (float k : {-1.0f, 1.0f}) {
                f.box(x + k * tableW * 0.4f, z - tableD * 0.3f, 0.05f, 0.05f, 0.0f, lift, kSteelGrey, Material::Metal);
                f.box(x + k * tableW * 0.4f, z + tableD * 0.3f, 0.05f, 0.05f, 0.0f,
                      lift + tableD * 0.6f * std::sin(tilt), kSteelGrey, Material::Metal);
            }
            // Modulfläche (zur Straße geneigt) mit Rahmen
            MeshData panel;
            appendBox(panel, glm::vec3(0.0f), glm::vec3(tableW, 0.06f, tableD), cell);
            glm::mat4 m = f.basis(x, lift + tableD * 0.5f * std::sin(tilt) + 0.05f, z);
            m = glm::rotate(m, tilt, glm::vec3(1, 0, 0));
            f.shape(panel, m, Material::Glass);
            MeshData frame;
            appendBox(frame, glm::vec3(0.0f, -0.04f, 0.0f), glm::vec3(tableW + 0.08f, 0.06f, tableD + 0.08f),
                      hex("#c8ccd0"));
            f.shape(frame, m, Material::Metal);
        }
    }
    // Wechselrichter-Häuschen vorne
    const int houses = level;
    for (int i = 0; i < houses; ++i) {
        const float x = -f.hx + 2.5f + 5.0f * static_cast<float>(i);
        f.box(x, -f.hz + 2.2f, 1.6f, 1.1f, 0.0f, 2.4f, hex("#d6d4cc"), Material::Plaster);
        f.box(x, -f.hz + 2.2f, 1.75f, 1.25f, 2.4f, 2.6f, kSteelGrey, Material::Metal);
    }
    // Zaun rundum
    for (int side = 0; side < 4; ++side) {
        if (side < 2) {
            f.box(0.0f, side == 0 ? -f.hz + 0.4f : f.hz - 0.3f, f.hx - 0.3f, 0.03f, 0.0f, 1.6f, hex("#9aa0a6"),
                  Material::Metal);
        } else {
            f.box(side == 2 ? -f.hx + 0.3f : f.hx - 0.3f, 0.0f, 0.03f, f.hz - 0.3f, 0.0f, 1.6f, hex("#9aa0a6"),
                  Material::Metal);
        }
    }
    f.lamp(f.hx - 1.5f, -f.hz + 1.0f);
}

// --- Wasserwerk -------------------------------------------------------------
void waterWorks(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::Villa, city, seed, {RoofKind::Hip});
    l.style.shutterChance = 0.0f;
    l.style.flowerBoxChance = 0.0f;
    const int brick = findPaletteIndex("Backstein rot");
    if (brick >= 0) {
        l.palette = brick;
    }
    const float W = f.hx * 2.0f;
    const float D = f.hz * 2.0f;
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, hex("#7d7e80"), Material::Cobble);
    // Pumpenhaus vorne
    const float pw = std::clamp(W * 0.42f, 9.0f, 18.0f);
    const float pd = std::clamp(D * 0.3f, 7.0f, 11.0f);
    const float px = -f.hx + pw * 0.5f + 1.0f;
    const float pz = -f.hz + pd * 0.5f + 1.5f;
    f.house(l.style, l.palette, px, pz, pw * 0.5f, pd * 0.5f, level >= 3 ? 3 : 2, seed, true);
    // Filterbecken hinten: runde Becken, zugefroren
    const int basins = 1 + level;
    const float br = std::clamp(std::min((W - 4.0f) / static_cast<float>(basins) * 0.42f, (D - pd - 6.0f) * 0.3f), 2.5f, 6.0f);
    const float bz = pz + pd * 0.5f + 2.5f + br;
    for (int i = 0; i < basins; ++i) {
        const float x = -f.hx + 2.0f + (W - 4.0f) * (static_cast<float>(i) + 0.5f) / static_cast<float>(basins);
        if (bz + br > f.hz - 0.5f) {
            break;
        }
        f.cylinder(x, 0.0f, bz, br, 0.9f, kConcrete, Material::Stone, 28);
        f.cylinder(x, 0.0f, bz, br - 0.35f, 0.92f, hex("#9fc3d6"), Material::Ice, 28);
        f.box(x, bz, br - 0.3f, 0.15f, 0.95f, 1.1f, kSteelGrey, Material::Metal); // Räumerbrücke
        f.cylinder(x, 0.9f, bz, 0.35f, 0.8f, kSteelGrey, Material::Metal, 10);
    }
    // Rohre vom Pumpenhaus zu den Becken
    f.beam(glm::vec3(px, 0.6f, pz + pd * 0.5f), glm::vec3(px, 0.6f, bz - br), 0.45f, 0.45f, hex("#3d6b8a"),
           Material::Metal);
    // Wasserturm (ab Stufe 2): Schaft aus Ziegeln, runder Kessel, Kupferhaube
    if (level >= 2) {
        const float tx = f.hx - 4.5f;
        const float tz = -f.hz + 5.0f;
        const float shaft = level >= 3 ? 20.0f : 15.0f;
        f.cylinder(tx, 0.0f, tz, 2.2f, shaft, kBrickRed, Material::Brick, 16);
        for (int k = 1; k <= 3; ++k) {
            f.box(tx, tz - 2.15f, 0.35f, 0.1f, shaft * static_cast<float>(k) / 4.0f - 0.8f,
                  shaft * static_cast<float>(k) / 4.0f + 0.4f, hex("#e9d9a8"), Material::Emissive);
        }
        const float tr = level >= 3 ? 5.0f : 4.0f;
        f.lathe(tx, shaft, tz, {{2.2f, 0.0f}, {tr, 1.6f}, {tr, 5.0f}, {tr * 0.9f, 5.4f}}, hex("#c9c2b2"), Material::Plaster,
                24);
        f.cylinder(tx, shaft + 5.4f, tz, tr * 0.92f, 0.3f, kWhiteStone, Material::Stone, 24);
        f.spire(tx, shaft + 5.7f, tz, tr * 0.95f, 3.2f, kCopper, Material::Copper, 16);
        for (int k = 0; k < 6; ++k) { // kleine Fenster im Kessel
            const float a = kPi * 2.0f * static_cast<float>(k) / 6.0f;
            f.box(tx + std::cos(a) * (tr + 0.02f), tz + std::sin(a) * (tr + 0.02f), 0.3f, 0.3f, shaft + 2.8f, shaft + 3.6f,
                  hex("#e9d9a8"), Material::Emissive);
        }
    }
    f.lamp(px + pw * 0.5f + 1.2f, -f.hz + 0.9f);
}

// --- Müllhof ----------------------------------------------------------------
void wasteDepot(Frame& f, int level, int city, uint32_t seed) {
    Look hall = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 5.6f);
    hall.style.plinthHeight = 0.3f;
    const float W = f.hx * 2.0f;
    const float D = f.hz * 2.0f;
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, kYardGrey, Material::Asphalt);
    // Fahrzeughalle vorne links: orange Rolltore
    const float hw = std::clamp(W * 0.5f, 10.0f, 26.0f);
    const float hd = std::clamp(D * 0.4f, 8.0f, 16.0f);
    const float hxp = -f.hx + hw * 0.5f + 1.0f;
    const float hzp = -f.hz + hd * 0.5f + 1.5f;
    const float top = f.house(hall.style, hall.palette, hxp, hzp, hw * 0.5f, hd * 0.5f, 1, seed, false);
    const int doors = std::max(1, static_cast<int>(hw / 4.8f));
    for (int i = 0; i < doors; ++i) {
        const float x = hxp - hw * 0.5f + hw * (static_cast<float>(i) + 0.5f) / static_cast<float>(doors);
        f.box(x, hzp - hd * 0.5f - 0.04f, 1.8f, 0.06f, 0.05f, 4.4f, kWhiteStone, Material::Stone);
        f.box(x, hzp - hd * 0.5f - 0.08f, 1.6f, 0.06f, 0.1f, 4.25f, hex("#e07a1f"), Material::Paint);
        for (int k = 1; k < 6; ++k) {
            const float y = 0.1f + 4.15f * static_cast<float>(k) / 6.0f;
            f.box(x, hzp - hd * 0.5f - 0.13f, 1.55f, 0.02f, y - 0.03f, y + 0.03f, hex("#b85f12"), Material::Paint);
        }
        f.wallLight(x, 4.8f, hzp - hd * 0.5f - 0.12f, glm::vec3(1.0f, 0.85f, 0.6f), 5.0f);
    }
    f.box(hxp, hzp - hd * 0.5f - 0.06f, hw * 0.5f, 0.06f, top - 0.9f, top - 0.4f, hex("#e07a1f"), Material::Paint);
    // Müllwagen in der Einfahrt (Kit-Modell)
    f.piece("truck_garbage", hxp - hw * 0.5f + hw * 0.5f / static_cast<float>(doors), 0.03f, hzp - hd * 0.5f - 4.2f, kPi,
            0.9f, std::max(0, vehiclePaletteIndex("Müllabfuhr")));
    // Wertstoff-Container in einer Reihe rechts
    const glm::vec3 binColors[4] = {hex("#1f5fbf"), hex("#e8c21c"), hex("#2f8f3a"), hex("#6b6f74")};
    const float cx0 = hxp + hw * 0.5f + 3.0f;
    const int bins = std::clamp(static_cast<int>((f.hx - 1.0f - cx0) / 2.8f), 0, 4 + 2 * level);
    for (int i = 0; i < bins; ++i) {
        const float x = cx0 + 1.2f + 2.8f * static_cast<float>(i);
        const float z = -f.hz + 3.0f;
        const glm::vec3 c = binColors[i % 4];
        f.box(x, z, 1.1f, 1.6f, 0.0f, 1.7f, c, Material::Metal);
        f.box(x, z, 1.15f, 1.65f, 1.7f, 1.85f, c * 0.75f, Material::Metal);
        f.box(x, z - 1.62f, 0.5f, 0.03f, 1.1f, 1.4f, kWhiteStone, Material::Paint); // Schild
    }
    // Müllberg aus Säcken hinten (ab Stufe 2) und Presse
    const float heapZ = std::min(hzp + hd * 0.5f + 5.0f, f.hz - 4.0f);
    if (level >= 2 && heapZ > hzp + hd * 0.5f + 2.0f) {
        for (int i = 0; i < 18 + 10 * level; ++i) {
            const uint32_t h = hashU(seed * 7u + static_cast<uint32_t>(i));
            const float a = static_cast<float>(h % 628) * 0.01f;
            const float rr = static_cast<float>((h >> 10) % 100) * 0.035f;
            const float x = hxp + std::cos(a) * rr;
            const float z = heapZ + std::sin(a) * rr * 0.7f;
            const float y = std::max(0.0f, 1.6f - rr * 0.5f) * static_cast<float>((h >> 4) % 3) * 0.5f;
            const glm::vec3 c = (h >> 20) % 4 == 0 ? hex("#3a5a9a") : ((h >> 20) % 4 == 1 ? hex("#4a4a4c") : hex("#1d1d20"));
            f.dome(x, y + 0.45f, z, 0.55f + static_cast<float>((h >> 14) % 10) * 0.03f, c, Material::Fabric);
        }
        f.box(hxp + hw * 0.35f, heapZ, 2.0f, 1.4f, 0.0f, 2.6f, hex("#2f6b3a"), Material::Metal); // Presse
        f.box(hxp + hw * 0.35f, heapZ - 1.4f, 1.8f, 0.05f, 0.4f, 2.3f, kDark, Material::Metal);
    }
    // Müllverbrennung (Stufe 3): Kesselbau mit Schornstein hinten rechts
    if (level >= 3) {
        const float bw = std::min(10.0f, W * 0.3f);
        const float bx = f.hx - bw * 0.5f - 1.0f;
        const float bz = f.hz - 6.0f;
        f.box(bx, bz, bw * 0.5f, 4.5f, 0.0f, 12.0f, hex("#b7b3aa"), Material::Plaster);
        f.box(bx, bz, bw * 0.5f + 0.2f, 4.7f, 12.0f, 12.5f, kSteelGrey, Material::Metal);
        for (int k = 0; k < 3; ++k) {
            f.box(bx - bw * 0.3f + bw * 0.3f * static_cast<float>(k), bz - 4.55f, 0.8f, 0.05f, 7.0f, 10.5f,
                  hex("#e9d9a8"), Material::Emissive);
        }
        stack(f, bx - bw * 0.5f - 2.2f, bz + 2.0f, 32.0f, 1.3f);
    }
    f.lamp(-f.hx + 1.0f, -f.hz + 0.8f);
    f.lamp(f.hx - 1.0f, -f.hz + 0.8f);
}


// ===========================================================================
// Parks und Plätze: füllen die ganze Fläche (Rahmen = größtes Rechteck darin). Kein Gebäude.
// ===========================================================================
float rand01(uint32_t seed, uint32_t k) { return static_cast<float>(hashU(seed * 747796405u + k * 2891336453u) % 10000) / 10000.0f; }

// Bänke entlang eines Wegs (zu beiden Seiten)
void parkBench(Frame& f, float x, float z, float yaw) { f.piece("ga_bench", x, 0.0f, z, yaw, 1.0f, 0); }

const char* kParkTrees[] = {"tree_round", "tree_round_b", "tree_fir", "tree_conifer", "tree_poplar"};

void parkTree(Frame& f, float x, float z, uint32_t seed, uint32_t k, float scale) {
    const char* name = kParkTrees[hashU(seed + k * 13u) % 5u];
    f.piece(name, x, 0.0f, z, rand01(seed, k) * 6.28f, scale * (0.8f + 0.4f * rand01(seed, k + 99u)),
            pickNaturePalette(seed + k));
}

// --- Park ---------------------------------------------------------------------
void park(Frame& f, int level, uint32_t seed) {
    const glm::vec3 path = hex("#b9b2a6");
    const float w = 1.2f + 0.3f * static_cast<float>(level); // halbe Wegbreite... (ganze Breite)
    // Wegkreuz durch den Park und Rundweg
    f.box(0.0f, 0.0f, w * 0.5f, f.hz - 0.4f, -0.04f, 0.05f, path, Material::Gravel);
    f.box(0.0f, 0.0f, f.hx - 0.4f, w * 0.5f, -0.04f, 0.05f, path, Material::Gravel);
    if (level >= 2 && f.hx > 8.0f && f.hz > 8.0f) {
        const float rx = f.hx - 2.2f, rz = f.hz - 2.2f;
        f.box(0.0f, -rz, rx, w * 0.4f, -0.04f, 0.05f, path, Material::Gravel);
        f.box(0.0f, rz, rx, w * 0.4f, -0.04f, 0.05f, path, Material::Gravel);
        f.box(-rx, 0.0f, w * 0.4f, rz, -0.04f, 0.05f, path, Material::Gravel);
        f.box(rx, 0.0f, w * 0.4f, rz, -0.04f, 0.05f, path, Material::Gravel);
    }
    // Teich (zugefroren) in einem Viertel, ab Stufe 2 größer
    const float qx = f.hx * 0.5f, qz = f.hz * 0.5f;
    const float pondR = std::min(qx, qz) * (level >= 2 ? 0.62f : 0.45f);
    const bool pond = pondR > 1.6f;
    if (pond) {
        f.cylinder(qx, -0.03f, qz, pondR + 0.35f, 0.12f, hex("#8c8a84"), Material::Stone, 24);
        f.cylinder(qx, -0.02f, qz, pondR, 0.15f, hex("#bcd6e4"), Material::Ice, 24);
        if (level >= 3) { // Steg und Schlittschuhläufer-Schneemann
            f.box(qx - pondR * 0.6f, qz, pondR * 0.45f, 0.5f, 0.12f, 0.22f, hex("#7a5a3c"), Material::Wood);
            f.piece("ga_snowman", qx + pondR + 1.0f, 0.0f, qz - 1.0f, 0.4f, 0.8f, 0);
        }
    }
    // Bäume im Raster der übrigen Viertel (nicht auf Wegen / Teich)
    const float step = 5.5f - 0.7f * static_cast<float>(level);
    uint32_t k = 0;
    for (float x = -f.hx + 1.8f; x <= f.hx - 1.8f; x += step) {
        for (float z = -f.hz + 1.8f; z <= f.hz - 1.8f; z += step) {
            ++k;
            const float jx = x + (rand01(seed, k) - 0.5f) * step * 0.5f;
            const float jz = z + (rand01(seed, k + 500u) - 0.5f) * step * 0.5f;
            if (std::abs(jx) < w + 1.0f || std::abs(jz) < w + 1.0f) {
                continue; // Wegkreuz
            }
            if (level >= 2 && (std::abs(std::abs(jx) - (f.hx - 2.2f)) < 1.3f || std::abs(std::abs(jz) - (f.hz - 2.2f)) < 1.3f)) {
                continue; // Rundweg
            }
            if (pond && glm::distance(glm::vec2(jx, jz), glm::vec2(qx, qz)) < pondR + 1.6f) {
                continue;
            }
            if (rand01(seed, k + 77u) < 0.25f) {
                f.piece(rand01(seed, k + 3u) < 0.5f ? "bush" : "bush_berry", jx, 0.0f, jz, rand01(seed, k) * 6.0f, 0.9f,
                        pickNaturePalette(seed + k));
            } else {
                parkTree(f, jx, jz, seed, k, 0.9f + 0.15f * static_cast<float>(level));
            }
        }
    }
    // Bänke und Laternen am Wegkreuz
    const float along = std::min(f.hz - 2.0f, 4.0f);
    parkBench(f, w + 0.6f, -along, -kPi * 0.5f);
    parkBench(f, -w - 0.6f, along, kPi * 0.5f);
    if (level >= 2) {
        parkBench(f, std::min(f.hx - 2.0f, 4.0f), -w - 0.6f, 0.0f);
        parkBench(f, -std::min(f.hx - 2.0f, 4.0f), w + 0.6f, kPi);
    }
    f.lamp(w + 0.5f, w + 0.5f);
    f.lamp(-w - 0.5f, -w - 0.5f);
    if (level >= 3) {
        f.lamp(w + 0.5f, -f.hz + 2.5f);
        f.lamp(-w - 0.5f, f.hz - 2.5f);
        // Pavillon in der Mitte
        f.piece("ga_gazebo", 0.0f, 0.0f, 0.0f, kPi, std::min(1.0f, w * 1.2f), gardenPalette(4));
    } else if (level >= 2) {
        f.piece("ga_sled", w + 1.2f, 0.0f, w + 2.0f, 0.6f, 1.0f, 0);
    }
}

// --- Stadtplatz ---------------------------------------------------------------
void square(Frame& f, int level, uint32_t seed) {
    // Plattenband als Rahmen, Laternen im Raster am Rand
    const glm::vec3 border = hex("#c9c3b8");
    f.box(0.0f, -f.hz + 0.6f, f.hx - 0.3f, 0.35f, -0.03f, 0.05f, border, Material::Slabs);
    f.box(0.0f, f.hz - 0.6f, f.hx - 0.3f, 0.35f, -0.03f, 0.05f, border, Material::Slabs);
    f.box(-f.hx + 0.6f, 0.0f, 0.35f, f.hz - 0.3f, -0.03f, 0.05f, border, Material::Slabs);
    f.box(f.hx - 0.6f, 0.0f, 0.35f, f.hz - 0.3f, -0.03f, 0.05f, border, Material::Slabs);
    const int nx = std::max(1, static_cast<int>(f.hx * 2.0f / 9.0f));
    const int nz = std::max(1, static_cast<int>(f.hz * 2.0f / 9.0f));
    for (int i = 0; i <= nx; ++i) {
        const float x = -f.hx + 1.2f + (f.hx * 2.0f - 2.4f) * static_cast<float>(i) / static_cast<float>(nx);
        f.lamp(x, -f.hz + 1.2f);
        f.lamp(x, f.hz - 1.2f);
    }
    for (int j = 1; j < nz; ++j) {
        const float z = -f.hz + 1.2f + (f.hz * 2.0f - 2.4f) * static_cast<float>(j) / static_cast<float>(nz);
        f.lamp(-f.hx + 1.2f, z);
        f.lamp(f.hx - 1.2f, z);
    }
    // Bäume in Kübeln/Scheiben an den Ecken
    uint32_t k = 0;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            const float x = sx * (f.hx - 3.0f), z = sz * (f.hz - 3.0f);
            if (f.hx > 5.0f && f.hz > 5.0f) {
                f.cylinder(x, 0.0f, z, 1.0f, 0.35f, hex("#8c877e"), Material::Stone, 16);
                parkTree(f, x, z, seed, ++k, 0.75f);
            }
        }
    }
    // Marktstände (Stufe 2+), Mitte: Brunnen (Stufe 3) oder Litfaßsäule
    if (level >= 2) {
        const int stalls = std::clamp(static_cast<int>(f.hx * 2.0f / 5.0f) - 1, 1, 2 + 2 * level);
        const float span = f.hx * 2.0f - 8.0f;
        for (int i = 0; i < stalls; ++i) {
            const float x = stalls == 1 ? 0.0f : -span * 0.5f + span * static_cast<float>(i) / static_cast<float>(stalls - 1);
            const float z = -std::min(f.hz - 4.5f, 5.0f);
            f.piece("ga_stall", x, 0.0f, z, kPi, 1.0f, gardenPalette(static_cast<int>(i % 4)));
            if (level >= 3 && f.hz > 9.0f) {
                f.piece("ga_stall", x, 0.0f, -z, 0.0f, 1.0f, gardenPalette(static_cast<int>((i + 2) % 4)));
            }
        }
    }
    if (level >= 3 && f.hx > 4.0f && f.hz > 4.0f) {
        f.piece("ga_fountain", 0.0f, 0.0f, 0.0f, 0.0f, std::min(1.4f, std::min(f.hx, f.hz) * 0.3f), 0);
    } else {
        f.cylinder(0.0f, 0.0f, 0.0f, 0.45f, 2.6f, hex("#3d5a45"), Material::Paint, 16); // Litfaßsäule
        f.cylinder(0.0f, 2.6f, 0.0f, 0.55f, 0.25f, hex("#2e4434"), Material::Metal, 16);
    }
    // Bänke um die Mitte
    for (int i = 0; i < 2 + level; ++i) {
        const float a = kPi * 2.0f * static_cast<float>(i) / static_cast<float>(2 + level);
        const float r = std::min(std::min(f.hx, f.hz) - 1.5f, 3.5f);
        parkBench(f, std::sin(a) * r, std::cos(a) * r, a + kPi);
    }
}

// --- Brunnenplatz ---------------------------------------------------------------
void fountainSquare(Frame& f, int level, uint32_t seed) {
    const float room = std::min(f.hx, f.hz);
    const float r = std::clamp(room * 0.45f, 1.5f, 1.8f + 1.2f * static_cast<float>(level));
    const glm::vec3 stone = hex("#d9d2c4");
    // Becken: Rand, gefrorenes Wasser, Mittelsäule mit Schalen (Stufe 2/3 mehr Schalen)
    f.lathe(0.0f, 0.0f, 0.0f, {{r, 0.0f}, {r, 0.7f}, {r - 0.35f, 0.7f}, {r - 0.35f, 0.5f}}, stone, Material::Stone, 32);
    f.cylinder(0.0f, 0.0f, 0.0f, r - 0.3f, 0.5f, hex("#c4dceb"), Material::Ice, 32);
    float y = 0.5f;
    float bowl = r * 0.55f;
    for (int i = 0; i < level; ++i) {
        f.cylinder(0.0f, y, 0.0f, 0.22f - 0.03f * static_cast<float>(i), 1.1f, stone, Material::Stone, 12);
        y += 1.1f;
        f.lathe(0.0f, y, 0.0f, {{0.2f, 0.0f}, {bowl, 0.25f}, {bowl, 0.38f}, {bowl - 0.15f, 0.38f}}, stone, Material::Stone, 24);
        f.cylinder(0.0f, y + 0.12f, 0.0f, bowl - 0.15f, 0.24f, hex("#d4e7f2"), Material::Ice, 24);
        y += 0.38f;
        bowl *= 0.62f;
    }
    // Eiszapfen-Krone obenauf
    f.spire(0.0f, y, 0.0f, 0.15f, 0.8f, hex("#e2f0f8"), Material::Ice, 8);
    // Bänke und Laternen im Kreis, Bäume außen
    const int n = 4 + 2 * level;
    for (int i = 0; i < n; ++i) {
        const float a = kPi * 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
        const float br = r + 1.8f;
        if (br + 0.8f < room) {
            if (i % 2 == 0) {
                parkBench(f, std::sin(a) * br, std::cos(a) * br, a + kPi);
            } else {
                f.lamp(std::sin(a) * br, std::cos(a) * br);
            }
        }
        const float tr = r + 4.5f;
        if (level >= 2 && tr + 1.0f < room) {
            parkTree(f, std::sin(a) * tr, std::cos(a) * tr, seed, static_cast<uint32_t>(i), 0.7f);
        }
    }
}

// --- Denkmal ---------------------------------------------------------------------
// Busbahnhof: Wagenhalle hinten, davor Bussteige (Stufe 2+: mit Dach, Stufe 3: Glasdach + Anzeigetafeln),
// Linienbusse auf dem Hof. Mehr Fläche = mehr Stellplätze.
void busDepot(Frame& f, int level, int city, uint32_t seed) {
    Look hall = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 6.0f);
    hall.style.plinthHeight = 0.3f;
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, kYardGrey, Material::Asphalt);
    const int busPal = std::max(0, vehiclePaletteIndex("Bus gelb"));
    // Wagenhalle hinten über die ganze Breite
    const float hd = std::clamp(f.hz * 0.7f, 7.0f, 16.0f);
    const float hzp = f.hz - hd * 0.5f - 0.5f;
    const float hw = f.hx - 0.5f;
    f.house(hall.style, hall.palette, 0.0f, hzp, hw, hd * 0.5f, 1, seed, false);
    const int doors = std::max(1, static_cast<int>(hw * 2.0f / 4.6f));
    for (int i = 0; i < doors; ++i) {
        const float x = -hw + hw * 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(doors);
        f.box(x, hzp - hd * 0.5f - 0.04f, 1.75f, 0.06f, 0.05f, 4.6f, kWhiteStone, Material::Stone);
        f.box(x, hzp - hd * 0.5f - 0.08f, 1.6f, 0.06f, 0.1f, 4.45f, hex("#d9a514"), Material::Paint);
        f.wallLight(x, 5.0f, hzp - hd * 0.5f - 0.12f, glm::vec3(1.0f, 0.86f, 0.6f), 5.0f);
    }
    // Bussteige quer zur Straße: Inseln mit Bordstein, Bus daneben
    const float yardZ0 = -f.hz + 1.0f;
    const float yardZ1 = hzp - hd * 0.5f - 2.0f;
    const float yardD = yardZ1 - yardZ0;
    if (yardD > 6.0f) {
        const float busLen = std::min(10.0f, yardD - 1.0f);
        const float zc = 0.5f * (yardZ0 + yardZ1);
        const int bays = std::max(1, static_cast<int>(f.hx * 2.0f / 7.0f));
        for (int i = 0; i < bays; ++i) {
            const float x = -f.hx + f.hx * 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(bays);
            // Insel (Bussteig)
            f.box(x - 2.4f, zc, 0.8f, busLen * 0.5f, 0.0f, 0.16f, kWhiteStone, Material::Stone);
            if (level >= 2) {
                // Dach auf zwei Stützen, Stufe 3 aus Glas
                f.box(x - 2.4f, zc - busLen * 0.35f, 0.07f, 0.07f, 0.16f, 3.2f, kSteelGrey, Material::Metal);
                f.box(x - 2.4f, zc + busLen * 0.35f, 0.07f, 0.07f, 0.16f, 3.2f, kSteelGrey, Material::Metal);
                f.box(x - 2.4f, zc, 1.3f, busLen * 0.5f, 3.2f, 3.3f, level >= 3 ? hex("#bfe0ea") : kSteelGrey,
                      level >= 3 ? Material::ClearGlass : Material::Metal);
                f.piece("ga_bench", x - 2.4f, 0.16f, zc, kPi * 0.5f, 1.0f, 0);
            }
            if (level >= 3) { // Anzeigetafel
                f.box(x - 2.4f, zc - busLen * 0.5f + 0.4f, 0.05f, 0.5f, 2.2f, 2.8f, hex("#20262c"), Material::Metal);
                f.box(x - 2.36f, zc - busLen * 0.5f + 0.4f, 0.02f, 0.42f, 2.3f, 2.7f, hex("#f5b52a"), Material::Emissive);
            }
            // abgestellter Linienbus (jeder zweite Platz)
            if ((hashU(seed + static_cast<uint32_t>(i) * 31u) & 1u) == 0u && busLen >= 9.0f) {
                f.piece("bus_city", x, 0.03f, zc + busLen * 0.5f - 0.5f, kPi, 1.0f, busPal);
            }
        }
    }
    f.lamp(-f.hx + 1.0f, -f.hz + 0.8f);
    f.lamp(f.hx - 1.0f, -f.hz + 0.8f);
}

// Straßenbahn-Betriebshof: lange Wagenhalle hinten, davor Gleise auf Schotter mit abgestellten Bahnen
// Bahnhof: Empfangsgebäude zur Straße, dahinter Bahnsteig an der hinteren Kante (dort liegt das Gleis)
void trainStation(Frame& f, int level, int city, uint32_t seed) {
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.05f, kYardGrey, Material::Asphalt);
    // Bahnsteig: erhöhte Kante hinten, weiße Sicherheitslinie
    const float pw = std::clamp(f.hz * 0.35f, 2.5f, 4.5f);
    const float pz = f.hz - pw * 0.5f;
    f.box(0.0f, pz, f.hx, pw * 0.5f, 0.0f, 0.55f, hex("#b8b2a6"), Material::Stone);
    f.box(0.0f, f.hz - 0.45f, f.hx, 0.08f, 0.55f, 0.57f, hex("#f2f0e8"), Material::Paint);
    if (level >= 2) { // Bahnsteigdach auf Stützen
        const float roofHx = f.hx * (level >= 3 ? 0.95f : 0.7f);
        for (float x = -roofHx + 1.0f; x <= roofHx - 0.9f; x += 6.0f) {
            f.box(x, pz - pw * 0.15f, 0.1f, 0.1f, 0.55f, 3.6f, kSteelGrey, Material::Metal);
        }
        f.box(0.0f, pz, roofHx, pw * 0.5f + 0.3f, 3.6f, 3.75f, level >= 3 ? hex("#9fb8c4") : hex("#5a4b42"),
              level >= 3 ? Material::ClearGlass : Material::Paint);
    } else { // Wartehaus
        f.box(0.0f, pz - pw * 0.2f, 2.0f, 0.7f, 0.55f, 2.8f, hex("#5a4b42"), Material::Wood);
    }
    // Empfangsgebäude
    const float bd = std::max(4.0f, f.hz * 2.0f - pw - 2.0f);
    const float bz = -f.hz + bd * 0.5f + 0.5f;
    Look hall = lookOf(BuildingType::Villa, city, seed, {RoofKind::Hip}, level >= 2 ? 7.0f : 4.5f);
    f.house(hall.style, hall.palette, 0.0f, bz, std::min(f.hx - 1.0f, 4.0f + 3.0f * static_cast<float>(level)),
            bd * 0.5f - 0.3f, level >= 2 ? 2 : 1, seed, false);
    if (level >= 3) { // Uhrturm
        const float tx = std::min(f.hx - 1.5f, 4.0f + 3.0f * static_cast<float>(level)) + 1.2f;
        f.box(tx, bz, 1.2f, 1.2f, 0.0f, 13.0f, hex("#8a5a44"), Material::Brick);
        f.box(tx, bz - 1.22f, 0.7f, 0.02f, 10.3f, 11.7f, hex("#f4f0e4"), Material::Paint);
    }
    f.lamp(-f.hx + 1.0f, -f.hz + 0.8f);
    f.lamp(f.hx - 1.0f, -f.hz + 0.8f);
    for (float x = -f.hx + 4.0f; x < f.hx - 3.0f; x += 12.0f) {
        f.lamp(x, pz);
    }
}

void tramDepot(Frame& f, int level, int city, uint32_t seed) {
    Look hall = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 7.0f);
    hall.style.plinthHeight = 0.3f;
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.05f, kYardGrey, Material::Asphalt);
    const int tramPal = std::max(0, vehiclePaletteIndex("Bus rot"));
    const float hd = std::clamp(f.hz * 0.8f, 8.0f, 18.0f);
    const float hzp = f.hz - hd * 0.5f - 0.5f;
    f.house(hall.style, hall.palette, 0.0f, hzp, f.hx - 0.5f, hd * 0.5f, 1, seed, false);
    // Gleise quer zur Straße, je 4,2 m
    const int tracks = std::clamp(static_cast<int>(f.hx * 2.0f / 4.2f), 1, 4 + 2 * level);
    const float z0 = -f.hz + 1.0f;
    const float z1 = hzp + hd * 0.5f;
    for (int i = 0; i < tracks; ++i) {
        const float x = -f.hx + f.hx * 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(tracks);
        f.box(x, 0.5f * (z0 + z1), 1.4f, 0.5f * (z1 - z0), 0.0f, 0.08f, hex("#7d766c"), Material::Gravel);
        for (float side : {-0.72f, 0.72f}) {
            f.box(x + side, 0.5f * (z0 + z1), 0.04f, 0.5f * (z1 - z0), 0.08f, 0.2f, kSteelGrey, Material::Metal);
        }
        // Tor in der Halle
        f.box(x, hzp - hd * 0.5f - 0.06f, 1.7f, 0.06f, 0.1f, 5.0f, hex("#7a1f18"), Material::Paint);
        if ((hashU(seed + static_cast<uint32_t>(i) * 17u) % 3u) != 0u && hzp - hd * 0.5f - z0 > 12.0f) {
            f.piece("tram_car", x, 0.2f, hzp - hd * 0.5f - 1.0f, kPi, 1.0f, tramPal);
        }
    }
    if (level >= 2) { // Fahrleitungsmasten vorn
        for (float x : {-f.hx + 0.6f, f.hx - 0.6f}) {
            f.box(x, z0 + 2.0f, 0.12f, 0.12f, 0.0f, 6.2f, kSteelGrey, Material::Metal);
        }
        f.box(0.0f, z0 + 2.0f, f.hx - 0.6f, 0.05f, 6.0f, 6.1f, kSteelGrey, Material::Metal);
    }
    f.lamp(-f.hx + 1.0f, -f.hz + 0.8f);
    f.lamp(f.hx - 1.0f, -f.hz + 0.8f);
}

void monument(Frame& f, int level, uint32_t seed) {
    const glm::vec3 stone = hex("#bdb6aa");
    const glm::vec3 bronze = hex("#4f8a74"); // Grünspan
    const float s = 0.8f + 0.35f * static_cast<float>(level);
    // Stufen und Sockel
    f.box(0.0f, 0.0f, 1.6f * s, 1.6f * s, 0.0f, 0.25f, stone * 0.9f, Material::Stone);
    f.box(0.0f, 0.0f, 1.25f * s, 1.25f * s, 0.25f, 0.5f, stone * 0.95f, Material::Stone);
    f.box(0.0f, 0.0f, 0.8f * s, 0.8f * s, 0.5f, 0.5f + 1.6f * s, stone, Material::Stone);
    f.box(0.0f, 0.0f, 0.9f * s, 0.9f * s, 0.5f + 1.6f * s, 0.7f + 1.6f * s, stone * 0.92f, Material::Stone);
    const float top = 0.7f + 1.6f * s;
    // Tafel vorne
    f.box(0.0f, -0.8f * s - 0.03f, 0.45f * s, 0.03f, 0.9f, 0.9f + 0.5f * s, hex("#a88a3c"), Material::Metal);
    if (level >= 3) {
        // Reiterstandbild: Pferd (Rumpf, Beine, Hals, Kopf) und Reiter
        const float h = 0.55f * s;
        f.box(0.0f, 0.0f, 0.22f * s, 0.6f * s, top + h, top + h + 0.45f * s, bronze, Material::Copper);
        for (float lx : {-0.15f, 0.15f}) {
            for (float lz : {-0.45f, 0.45f}) {
                f.box(lx * s, lz * s, 0.06f * s, 0.06f * s, top, top + h + 0.05f, bronze, Material::Copper);
            }
        }
        f.beam({0.0f, top + h + 0.4f * s, -0.5f * s}, {0.0f, top + h + 0.85f * s, -0.8f * s}, 0.2f * s, 0.22f * s, bronze,
               Material::Copper);
        f.box(0.0f, -0.92f * s, 0.09f * s, 0.2f * s, top + h + 0.7f * s, top + h + 0.95f * s, bronze, Material::Copper);
        f.box(0.0f, 0.0f, 0.16f * s, 0.14f * s, top + h + 0.45f * s, top + h + 1.05f * s, bronze, Material::Copper);
        f.dome(0.0f, top + h + 1.25f * s, 0.0f, 0.14f * s, bronze, Material::Copper);
    } else {
        // Standfigur: Beine, Mantel, Kopf, erhobener Arm (Stufe 2)
        f.cylinder(0.0f, top, 0.0f, 0.22f * s, 0.75f * s, bronze, Material::Copper, 10);
        f.cylinder(0.0f, top + 0.75f * s, 0.0f, 0.26f * s, 0.6f * s, bronze, Material::Copper, 10);
        f.dome(0.0f, top + 1.58f * s, 0.0f, 0.17f * s, bronze, Material::Copper);
        if (level >= 2) {
            f.beam({0.2f * s, top + 1.25f * s, 0.0f}, {0.45f * s, top + 1.85f * s, -0.1f * s}, 0.09f * s, 0.09f * s, bronze,
                   Material::Copper);
        }
    }
    // Schnee auf dem Sockel
    f.box(0.0f, 0.0f, 0.88f * s, 0.88f * s, top, top + 0.06f, hex("#f4f6f8"), Material::Snow);
    // Beete (Hecken) an den Seiten, Laternen und Bänke
    const float room = std::min(f.hx, f.hz);
    const float ring = 1.6f * s + 1.6f;
    if (ring + 1.0f < room) {
        for (int i = 0; i < 4; ++i) {
            const float a = kPi * 0.5f * static_cast<float>(i) + kPi * 0.25f;
            const float x = std::sin(a) * ring, z = std::cos(a) * ring;
            f.box(x, z, 0.9f, 0.9f, 0.0f, 0.5f, hex("#3f6b3a"), Material::Hedge);
            if (level >= 2) {
                f.lamp(std::sin(a) * (ring + 1.6f), std::cos(a) * (ring + 1.6f));
            }
        }
        parkBench(f, ring + 0.4f, 0.0f, -kPi * 0.5f);
        parkBench(f, -ring - 0.4f, 0.0f, kPi * 0.5f);
    }
    if (level >= 2 && room > ring + 5.0f) {
        for (int i = 0; i < 6; ++i) {
            const float a = kPi * 2.0f * static_cast<float>(i) / 6.0f;
            parkTree(f, std::sin(a) * (ring + 3.5f), std::cos(a) * (ring + 3.5f), seed, static_cast<uint32_t>(i), 0.65f);
        }
    }
}

} // namespace

void yardFence(Frame& f, uint32_t seed);
void glowSign(Frame& f, float x, float y, float z, float w, float h, glm::vec3 color);

// --- Fabrik -------------------------------------------------------------------
void factory(Frame& f, int level, int city, uint32_t seed) {

    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, kYardGrey, Material::Asphalt);
    yardFence(f, seed);
    const float W = f.hx * 2.0f, D = f.hz * 2.0f;
    const float hw = std::clamp(W * 0.72f, 8.0f, 44.0f);
    const float hd = std::clamp(D * 0.62f, 7.0f, 32.0f);
    const float hx = -f.hx + hw * 0.5f + 1.0f;
    const float hz = -f.hz + hd * 0.5f + 3.0f;
    const float wallH = 5.5f + static_cast<float>(level);
    // Backsteinhalle mit Fensterband
    f.box(hx, hz, hw * 0.5f, hd * 0.5f, 0.0f, wallH, kBrickRed, Material::Brick);
    f.box(hx, hz - hd * 0.5f - 0.05f, hw * 0.5f - 0.6f, 0.06f, wallH * 0.45f, wallH * 0.8f, hex("#e8d9a8"), Material::Emissive);
    // Sheddach: Sägezähne quer, Glas zur Nordseite
    const int teeth = std::max(2, static_cast<int>(hd / 4.0f));
    const float tooth = hd / static_cast<float>(teeth);
    for (int i = 0; i < teeth; ++i) {
        const float z0 = hz - hd * 0.5f + tooth * static_cast<float>(i);
        f.beam(glm::vec3(hx, wallH, z0), glm::vec3(hx, wallH + 2.0f, z0 + tooth), hw, 0.25f, kSteelGrey, Material::Metal);
        f.box(hx, z0 + tooth - 0.08f, hw * 0.5f - 0.2f, 0.08f, wallH, wallH + 1.9f, hex("#bcd2dc"), Material::Glass);
    }
    // Laderampe mit Rolltoren an der Front
    const int doors = std::max(1, static_cast<int>(hw / 9.0f));
    for (int i = 0; i < doors; ++i) {
        const float x = hx - hw * 0.5f + hw * (static_cast<float>(i) + 0.5f) / static_cast<float>(doors);
        f.box(x, hz - hd * 0.5f - 0.08f, 1.8f, 0.06f, 0.0f, 3.8f, hex("#5a6770"), Material::Metal);
        f.wallLight(x, 4.2f, hz - hd * 0.5f - 0.12f, glm::vec3(1.0f, 0.85f, 0.6f), 5.0f);
    }
    f.piece("truck_box", hx - hw * 0.3f, 0.03f, hz - hd * 0.5f - 4.6f, kPi, 0.9f, 0);
    // Schornsteine
    stack(f, std::min(hx + hw * 0.5f + 2.5f, f.hx - 2.0f), hz + hd * 0.25f, 16.0f + 4.0f * level, 1.1f);
    if (level >= 2) {
        stack(f, std::min(hx + hw * 0.5f + 2.5f, f.hx - 2.0f), hz - hd * 0.25f, 12.0f + 3.0f * level, 0.9f);
    }
    // Silos hinten (Stufe 3)
    if (level >= 3) {
        const float sz = std::min(f.hz - 3.0f, hz + hd * 0.5f + 4.0f);
        for (int i = 0; i < 3; ++i) {
            const float sx = hx - hw * 0.3f + 5.0f * static_cast<float>(i);
            f.cylinder(sx, 0.0f, sz, 2.0f, 11.0f, hex("#c9ccce"), Material::Metal, 16);
            f.dome(sx, 11.0f, sz, 2.0f, hex("#b5b9bc"), Material::Metal);
        }
    }
    // Bürotrakt an der Halle (Stufe 2+)
    if (level >= 2 && hx + hw * 0.5f + 7.0f < f.hx) {
        Look o = lookOf(BuildingType::Commercial, city, seed + 3u, {RoofKind::Flat});
        f.house(o.style, o.palette, hx + hw * 0.5f + 3.5f, hz - hd * 0.5f + 3.0f, 3.0f, 3.0f, level, seed + 3u, true);
        glowSign(f, hx + hw * 0.5f + 3.5f, 3.0f * level + 0.4f, hz - hd * 0.5f - 0.1f, 4.0f, 0.7f, hex("#e8f2ff"));
    }
    // Paletten und Kisten auf dem Hof
    for (int i = 0; i < 4 + 2 * level; ++i) {
        const float x = -f.hx + 2.0f + rand01(seed, static_cast<uint32_t>(i)) * (W - 4.0f);
        const float z = f.hz - 2.0f - rand01(seed, static_cast<uint32_t>(i) + 40u) * 3.0f;
        f.box(x, z, 0.6f, 0.5f, 0.0f, 0.15f, hex("#a27c52"), Material::Wood);
        f.box(x, z, 0.5f, 0.45f, 0.15f, 0.9f, hex("#b48a5a"), Material::Wood);
    }
    f.lamp(-f.hx + 1.0f, -f.hz + 0.8f);
    f.lamp(f.hx - 1.0f, -f.hz + 0.8f);
}

// --- Lager --------------------------------------------------------------------
void warehouse(Frame& f, int level, int city, uint32_t seed) {
    Look hall = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 6.5f + static_cast<float>(level));
    hall.style.plinthHeight = 0.3f;
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, kYardGrey, Material::Asphalt);
    yardFence(f, seed);
    const float W = f.hx * 2.0f, D = f.hz * 2.0f;
    const float hw = std::clamp(W - 4.0f, 8.0f, 60.0f);
    const float hd = std::clamp(D * 0.55f, 7.0f, 34.0f);
    const float hz = f.hz - hd * 0.5f - 1.0f; // Halle hinten, Hof mit Rampe vorne
    f.house(hall.style, hall.palette, 0.0f, hz, hw * 0.5f, hd * 0.5f, 1, seed, false);
    // Rampe und Tore zur Hofseite
    f.box(0.0f, hz - hd * 0.5f - 1.0f, hw * 0.5f, 1.0f, 0.0f, 1.2f, kConcrete, Material::Stone);
    const int doors = std::max(2, static_cast<int>(hw / (6.0f - level)));
    for (int i = 0; i < doors; ++i) {
        const float x = -hw * 0.5f + hw * (static_cast<float>(i) + 0.5f) / static_cast<float>(doors);
        f.box(x, hz - hd * 0.5f - 0.06f, 1.5f, 0.06f, 1.2f, 4.6f, i % 2 ? hex("#2f6fa8") : hex("#3a7bb5"), Material::Metal);
        f.wallLight(x, 5.0f, hz - hd * 0.5f - 0.1f, glm::vec3(1.0f, 0.9f, 0.7f), 5.0f);
        if (i % 3 == static_cast<int>(seed % 3u) && i < 2 + 2 * level) {
            f.piece("truck_box", x, 0.03f, hz - hd * 0.5f - 5.6f, kPi, 0.9f, static_cast<int>(i % 3));
        }
    }
    // Lagerstapel draußen
    for (int i = 0; i < 3 + 2 * level; ++i) {
        const float x = -f.hx + 2.5f + rand01(seed, static_cast<uint32_t>(i) + 9u) * (W - 5.0f);
        const float z = -f.hz + 1.5f + rand01(seed, static_cast<uint32_t>(i) + 19u) * 2.0f;
        f.box(x, z, 0.9f, 0.6f, 0.0f, 0.9f + 0.6f * static_cast<float>(i % 3), hex("#8b6b45"), Material::Wood);
    }
    f.lamp(-f.hx + 1.0f, -f.hz + 0.8f);
    f.lamp(f.hx - 1.0f, -f.hz + 0.8f);
}

// --- Pflegeheim ---------------------------------------------------------------
void nursingHome(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::Apartment, city, seed, {RoofKind::Hip, RoofKind::GableEaves});
    const float W = f.hx * 2.0f;
    const float mainW = level == 1 ? W * 0.8f : W * 0.5f;
    const float depth = std::min(f.hz * 2.0f * 0.55f, 14.0f);
    const float mz = -f.hz + depth * 0.5f;
    const int floors = 1 + level;
    f.house(l.style, l.palette, 0.0f, mz, mainW * 0.5f, depth * 0.5f, floors, seed, true,
            {false, false, level >= 2, level >= 2});
    if (level >= 2) {
        const float wingW = (W - mainW) * 0.5f;
        const float wingD = std::min(f.hz * 2.0f * 0.75f, 22.0f);
        for (float s : {-1.0f, 1.0f}) {
            f.house(l.style, l.palette, s * (mainW * 0.5f + wingW * 0.5f), -f.hz + wingD * 0.5f, wingW * 0.5f, wingD * 0.5f,
                    floors - 1, seed + (s > 0 ? 5u : 9u), false, {false, false, s > 0, s < 0});
        }
    }
    // Garten hinten: Wege, Bänke, Bäume
    const float gz = mz + depth * 0.5f;
    const float gd = f.hz - gz;
    if (gd > 3.0f) {
        f.box(0.0f, gz + gd * 0.5f, 0.7f, gd * 0.5f - 0.5f, -0.04f, 0.05f, hex("#b9b2a6"), Material::Gravel);
        parkBench(f, 1.5f, gz + gd * 0.5f, -kPi * 0.5f);
        parkBench(f, -1.5f, gz + gd * 0.5f, kPi * 0.5f);
        for (int i = 0; i < 2 + 2 * level; ++i) {
            const float x = (i % 2 ? 1.0f : -1.0f) * (3.0f + rand01(seed, static_cast<uint32_t>(i)) * (f.hx - 4.0f));
            const float z = gz + 1.5f + rand01(seed, static_cast<uint32_t>(i) + 30u) * (gd - 2.5f);
            parkTree(f, x, z, seed, static_cast<uint32_t>(i), 0.9f);
        }
    }
    // Vordach am Eingang
    f.box(0.0f, -f.hz - 1.4f, 2.6f, 1.4f, 2.8f, 3.0f, kWhiteStone, Material::Metal);
    f.wallLight(0.0f, 2.7f, -f.hz - 1.4f, glm::vec3(1.0f, 0.92f, 0.8f), 6.0f);
}

// --- Friedhof -----------------------------------------------------------------
// Ein Grab: Einfassung aus schmalen Steinkanten, Beet, Grabzeichen (Stein, Kreuz, Obelisk, Platte), manchmal Licht und Buchs
void grave(Frame& f, float x, float z, uint32_t seed, uint32_t k) {
    const float r = rand01(seed, k);
    const float v = rand01(seed, k + 77u);
    const glm::vec3 kerb = hex("#a39d92");
    const float hw = 0.36f, hl = 0.82f, zc = z + 0.45f;
    // Einfassung (vier Kanten) und dunkles Beet
    f.box(x - hw, zc, 0.04f, hl, 0.0f, 0.14f, kerb, Material::Stone);
    f.box(x + hw, zc, 0.04f, hl, 0.0f, 0.14f, kerb, Material::Stone);
    f.box(x, zc - hl, hw, 0.04f, 0.0f, 0.14f, kerb, Material::Stone);
    f.box(x, zc + hl, hw, 0.04f, 0.0f, 0.14f, kerb, Material::Stone);
    f.box(x, zc, hw - 0.04f, hl - 0.04f, 0.0f, 0.08f, hex("#4a4236"), Material::Gravel);
    const glm::vec3 stone = v < 0.4f ? hex("#8e8a84") : (v < 0.7f ? hex("#4f4d4b") : hex("#cfc9bd"));
    const float zs = z - 0.45f; // Kopfende
    const int kind = static_cast<int>(r * 100.0f) % 5;
    if (kind == 0 || kind == 1) {
        // Stein mit runder Oberkante auf kleinem Sockel
        const float h = 0.55f + v * 0.35f;
        f.box(x, zs, 0.32f, 0.1f, 0.0f, 0.1f, kerb, Material::Stone);
        f.box(x, zs, 0.26f, 0.06f, 0.1f, h, stone, Material::Stone);
        f.beam(glm::vec3(x - 0.24f, h, zs), glm::vec3(x + 0.24f, h, zs), 0.12f, 0.12f, stone, Material::Stone);
        f.box(x, zs - 0.065f, 0.14f, 0.01f, h * 0.45f, h * 0.75f, hex("#b8a46a"), Material::Metal); // Inschrift
    } else if (kind == 2) {
        // Kreuz (Holz oder Stein)
        const bool wood = v < 0.5f;
        const glm::vec3 c = wood ? hex("#5e4330") : stone;
        const Material m = wood ? Material::Wood : Material::Stone;
        f.box(x, zs, 0.05f, 0.05f, 0.0f, 1.05f, c, m);
        f.box(x, zs, 0.24f, 0.05f, 0.68f, 0.78f, c, m);
    } else if (kind == 3) {
        // Kleiner Obelisk
        f.box(x, zs, 0.16f, 0.16f, 0.0f, 0.12f, kerb, Material::Stone);
        f.spire(x, 0.12f, zs, 0.11f, 1.1f + v * 0.4f, stone, Material::Stone, 4);
    } else {
        // Liegende Platte, schräg
        f.box(x, zs + 0.15f, 0.28f, 0.22f, 0.08f, 0.2f, stone, Material::Stone);
    }
    // Grablicht (nachts rot) oder Buchs
    if (rand01(seed, k + 13u) < 0.35f) {
        f.box(x + 0.18f, zc - 0.25f, 0.05f, 0.05f, 0.08f, 0.22f, hex("#d8382c"), Material::Emissive);
        if (rand01(seed, k + 19u) < 0.3f) {
            f.light(f.world(x + 0.18f, 0.4f, zc - 0.25f), hex("#ff6a3a"), 1.6f, 1.0f, 1.0f);
        }
    } else if (rand01(seed, k + 17u) < 0.5f) {
        f.dome(x - 0.15f, 0.06f, zc + 0.2f, 0.17f, hex("#2f4a2c"), Material::Needle);
    }
}

// Gruft: Sockel, zwei Säulen, Giebeldach, dunkle Tür, Kreuz
void graveCrypt(Frame& f, float x, float z, uint32_t seed) {
    const glm::vec3 c = rand01(seed, 3u) < 0.5f ? hex("#bdb6a9") : hex("#8f8a82");
    f.box(x, z, 0.75f, 0.95f, 0.0f, 0.18f, hex("#a39d92"), Material::Stone);
    f.box(x, z + 0.15f, 0.62f, 0.75f, 0.18f, 1.75f, c, Material::Stone);
    for (float s : {-1.0f, 1.0f}) {
        f.cylinder(x + s * 0.5f, 0.18f, z - 0.66f, 0.08f, 1.57f, c * 1.05f, Material::Stone, 8);
    }
    f.box(x, z - 0.62f, 0.62f, 0.1f, 1.75f, 1.87f, c, Material::Stone);
    f.beam(glm::vec3(x - 0.7f, 1.87f, z + 0.1f), glm::vec3(x, 2.25f, z + 0.1f), 1.85f, 0.08f, hex("#6d6f72"), Material::Copper);
    f.beam(glm::vec3(x + 0.7f, 1.87f, z + 0.1f), glm::vec3(x, 2.25f, z + 0.1f), 1.85f, 0.08f, hex("#6d6f72"), Material::Copper);
    f.box(x, z - 0.61f, 0.26f, 0.02f, 0.18f, 1.25f, hex("#2a2622"), Material::Metal);
    f.box(x, z - 0.8f, 0.03f, 0.03f, 2.2f, 2.65f, c, Material::Stone);
    f.box(x, z - 0.8f, 0.13f, 0.03f, 2.46f, 2.53f, c, Material::Stone);
}

void cemetery(Frame& f, int level, uint32_t seed) {
    const glm::vec3 wall = hex("#a8a196");
    // Mauer rundum mit Tor vorne
    f.box(0.0f, f.hz - 0.2f, f.hx, 0.2f, 0.0f, 1.6f, wall, Material::Stone);
    f.box(-f.hx + 0.2f, 0.0f, 0.2f, f.hz, 0.0f, 1.6f, wall, Material::Stone);
    f.box(f.hx - 0.2f, 0.0f, 0.2f, f.hz, 0.0f, 1.6f, wall, Material::Stone);
    const float gate = 2.0f;
    f.box(-(f.hx + gate) * 0.5f, -f.hz + 0.2f, (f.hx - gate) * 0.5f, 0.2f, 0.0f, 1.6f, wall, Material::Stone);
    f.box((f.hx + gate) * 0.5f, -f.hz + 0.2f, (f.hx - gate) * 0.5f, 0.2f, 0.0f, 1.6f, wall, Material::Stone);
    // Hauptweg
    f.box(0.0f, 0.0f, 1.0f, f.hz - 0.5f, -0.04f, 0.05f, hex("#b9b2a6"), Material::Gravel);
    // Kapelle (ab Stufe 2) hinten in der Mitte
    float chapelZ = f.hz + 10.0f;
    if (level >= 2 && f.hz > 9.0f) {
        chapelZ = f.hz - 5.0f;
        f.box(0.0f, chapelZ, 2.6f, 3.5f, 0.0f, 4.5f, hex("#d8d0c2"), Material::Plaster);
        f.beam(glm::vec3(-2.8f, 4.5f, chapelZ), glm::vec3(0.0f, 7.0f, chapelZ), 7.2f, 0.3f, hex("#5a5f66"), Material::RoofTiles);
        f.beam(glm::vec3(2.8f, 4.5f, chapelZ), glm::vec3(0.0f, 7.0f, chapelZ), 7.2f, 0.3f, hex("#5a5f66"), Material::RoofTiles);
        f.spire(0.0f, 7.0f, chapelZ - 3.0f, 0.7f, 4.0f, hex("#5a5f66"), Material::Copper);
        f.box(0.0f, chapelZ - 3.55f, 0.6f, 0.05f, 0.0f, 2.4f, hex("#6b4a2e"), Material::Wood);
        f.wallLight(0.0f, 3.0f, chapelZ - 3.6f, glm::vec3(1.0f, 0.85f, 0.6f), 5.0f);
    }
    // Gräberreihen links und rechts des Weges
    uint32_t k = 0;
    for (float z = -f.hz + 2.5f; z < f.hz - 1.5f; z += 2.6f) {
        for (float x = 2.2f; x < f.hx - 1.0f; x += 1.8f) {
            for (float s : {-1.0f, 1.0f}) {
                ++k;
                if (std::abs(z - chapelZ) < 4.5f && x < 4.5f) {
                    continue;
                }
                const float gx = s * x;
                const float r = rand01(seed, k);
                if (r < 0.08f) {
                    parkTree(f, gx, z, seed, k, 0.8f);
                    continue;
                }
                if (r > 0.93f && level >= 3) {
                    graveCrypt(f, gx, z + 0.3f, seed + k);
                    continue;
                }
                grave(f, gx, z, seed, k);
            }
        }
    }
    f.lamp(1.6f, -f.hz + 1.2f);
    f.lamp(-1.6f, -f.hz + 1.2f);
}

// --- Gemeinsame Teile für Industrie und Gewerbe ----------------------------------
// Zaun ums Gelände mit Tor vorne (Mitte), Schranke und Pförtnerhaus
void yardFence(Frame& f, uint32_t seed) {
    const glm::vec3 post = hex("#5d6166");
    const glm::vec3 mesh = hex("#9aa0a4");
    const float gate = 7.0f;
    const auto run = [&](float x0, float z0, float x1, float z1) {
        const float len = glm::distance(glm::vec2(x0, z0), glm::vec2(x1, z1));
        if (len < 0.5f) {
            return;
        }
        const int posts = std::max(1, static_cast<int>(len / 3.0f));
        for (int i = 0; i <= posts; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(posts);
            f.box(x0 + (x1 - x0) * t, z0 + (z1 - z0) * t, 0.06f, 0.06f, 0.0f, 2.0f, post, Material::Metal);
        }
        f.beam(glm::vec3(x0, 1.95f, z0), glm::vec3(x1, 1.95f, z1), 0.05f, 0.05f, post, Material::Metal);
        f.beam(glm::vec3(x0, 1.0f, z0), glm::vec3(x1, 1.0f, z1), 0.03f, 1.8f, mesh, Material::Metal);
    };
    const float hx = f.hx - 0.2f, hz = f.hz - 0.2f;
    run(-hx, hz, hx, hz);
    run(-hx, -hz, -hx, hz);
    run(hx, -hz, hx, hz);
    run(-hx, -hz, -gate * 0.5f, -hz);
    run(gate * 0.5f, -hz, hx, -hz);
    // Schranke und Pförtnerhaus rechts vom Tor
    f.box(gate * 0.5f + 1.6f, -hz + 1.4f, 1.3f, 1.1f, 0.0f, 2.6f, hex("#e4e0d6"), Material::Plaster);
    f.box(gate * 0.5f + 1.6f, -hz + 1.4f, 1.45f, 1.25f, 2.6f, 2.8f, kDark, Material::Metal);
    f.box(gate * 0.5f + 1.6f, -hz + 0.28f, 1.0f, 0.04f, 1.1f, 2.1f, hex("#f1dfa6"), Material::Emissive);
    f.beam(glm::vec3(gate * 0.5f, 1.0f, -hz), glm::vec3(-gate * 0.5f + 0.5f, 1.0f, -hz), 0.08f, 0.08f, hex("#d8302a"), Material::Paint);
    f.wallLight(gate * 0.5f + 1.6f, 2.5f, -hz + 0.2f, glm::vec3(1.0f, 0.88f, 0.65f), 6.0f);
    (void)seed;
}

// Leuchtschild (nachts hell): farbige Tafel mit hellem Rand
void glowSign(Frame& f, float x, float y, float z, float w, float h, glm::vec3 color) {
    f.box(x, z, w * 0.5f + 0.08f, 0.05f, y - 0.08f, y + h + 0.08f, kDark, Material::Metal);
    f.box(x, z - 0.06f, w * 0.5f, 0.03f, y, y + h, color, Material::Emissive);
    f.light(f.world(x, y + h * 0.5f, z - 0.6f), color, 7.0f, 4.0f, 1.2f);
}

// Parkplatz mit Markierung und ein paar Autos
void carPark(Frame& f, float x0, float x1, float z0, float z1, uint32_t seed, float fill) {
    f.box((x0 + x1) * 0.5f, (z0 + z1) * 0.5f, (x1 - x0) * 0.5f, (z1 - z0) * 0.5f, -0.04f, 0.07f, hex("#55575b"), Material::Asphalt);
    static const char* kCars[] = {"car_small", "car_compact", "car_sedan", "car_wagon", "car_suv", "car_pickup"};
    uint32_t k = 0;
    for (float z = z0 + 2.7f; z + 2.5f <= z1; z += 6.0f) {
        for (float x = x0 + 1.4f; x + 1.2f <= x1; x += 2.8f) {
            ++k;
            f.box(x - 1.4f, z, 0.06f, 2.4f, 0.07f, 0.09f, hex("#e8e6df"), Material::Paint);
            if (rand01(seed, k) < fill) {
                f.piece(kCars[hashU(seed + k) % 6u], x, 0.07f, z, rand01(seed, k + 9u) < 0.5f ? 0.0f : kPi, 1.0f,
                        static_cast<int>(hashU(seed * 3u + k) % 6u));
            }
        }
    }
    f.lamp(x0 + 0.6f, z0 + 0.6f);
    f.lamp(x1 - 0.6f, z1 - 0.6f);
}

// Werkhalle als Kasten (Wände + flaches Dach + Fensterband), gibt die Dachhöhe zurück
float hall(Frame& f, float x, float z, float hw, float hd, float h, glm::vec3 wall, Material m) {
    f.box(x, z, hw, hd, 0.0f, h, wall, m);
    f.box(x, z, hw + 0.15f, hd + 0.15f, h, h + 0.3f, kSteelGrey, Material::Metal);
    f.box(x, z - hd - 0.03f, hw - 0.5f, 0.04f, h * 0.55f, h * 0.8f, hex("#ecdca8"), Material::Emissive);
    return h + 0.3f;
}

// --- Tanklager: Silos (1), Tanks + Pumpenhaus (2), Kühlhaus (3) --------------------
void tankFarm(Frame& f, int level, uint32_t seed) {
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, kYardGrey, Material::Asphalt);
    yardFence(f, seed);
    // Silos in einer Reihe hinten, Förderband schräg hinauf
    const int silos = 2 + level;
    const float sz = f.hz - 4.0f;
    float sx0 = -f.hx + 4.0f;
    for (int i = 0; i < silos && sx0 < f.hx - 3.0f; ++i, sx0 += 5.0f) {
        f.cylinder(sx0, 0.0f, sz, 2.1f, 10.0f + 2.0f * level, hex("#d7d9da"), Material::Metal, 16);
        f.dome(sx0, 10.0f + 2.0f * level, sz, 2.1f, hex("#c3c7ca"), Material::Metal);
        f.box(sx0, sz - 2.1f, 0.05f, 0.05f, 0.0f, 10.0f + 2.0f * level, kDark, Material::Metal); // Leiter
    }
    f.beam(glm::vec3(-f.hx + 4.0f, 1.0f, sz - 8.0f), glm::vec3(-f.hx + 4.0f, 12.0f + 2.0f * level, sz - 1.5f), 1.0f, 0.5f,
           kSteelGrey, Material::Metal);
    // Liegende/stehende Tanks vorne rechts (ab Stufe 2) mit Pumpenhaus
    if (level >= 2) {
        for (int i = 0; i < level; ++i) {
            const float tx = f.hx - 5.0f - 7.0f * static_cast<float>(i);
            f.cylinder(tx, 0.0f, -f.hz + 7.0f, 3.0f, 6.0f, hex("#eef0ef"), Material::Metal, 20);
            f.cylinder(tx, 6.0f, -f.hz + 7.0f, 3.05f, 0.4f, hex("#2f7d4f"), Material::Paint, 20);
        }
        f.box(0.0f, -f.hz + 6.0f, 2.0f, 1.8f, 0.0f, 3.0f, hex("#c8c1b4"), Material::Plaster);
        f.light(f.world(0.0f, 3.5f, -f.hz + 4.0f), glm::vec3(1.0f, 0.85f, 0.6f), 7.0f, 5.0f, 1.0f);
    }
    // Kühlhaus (Stufe 3): weißer Kasten mit Kühlaggregaten auf dem Dach
    if (level >= 3) {
        const float cx = -f.hx * 0.35f, cz = -f.hz * 0.2f;
        const float top = hall(f, cx, cz, std::min(8.0f, f.hx * 0.35f), 5.0f, 7.0f, hex("#f2f2ef"), Material::Metal);
        for (int i = 0; i < 3; ++i) {
            f.box(cx - 4.0f + 4.0f * static_cast<float>(i), cz, 1.2f, 1.2f, top, top + 1.2f, kSteelGrey, Material::Metal);
            f.cylinder(cx - 4.0f + 4.0f * static_cast<float>(i), top + 1.2f, cz, 0.9f, 0.1f, kDark, Material::Metal, 12);
        }
        glowSign(f, cx, 4.5f, cz - 5.05f, 6.0f, 1.0f, hex("#5fb7ff"));
    }
    f.piece("truck_box", 3.0f, 0.03f, -f.hz + 13.0f, kPi * 0.5f, 0.9f, 1);
}

// --- Sägewerk: Schuppen (1), Halle + Kran (2), Trockenhalle (3) ------------------
void sawmill(Frame& f, int level, uint32_t seed) {
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, hex("#7a6f62"), Material::Gravel);
    yardFence(f, seed);
    const glm::vec3 wood = hex("#7c5537");
    // Sägehalle: Holz, offene Seite mit Dach
    const float hw = std::min(f.hx * 0.55f, 6.0f + 3.0f * level);
    const float hz = f.hz * 0.25f;
    f.box(-f.hx + hw + 1.0f, hz, hw, 4.0f, 0.0f, 4.5f + level, wood, Material::Wood);
    f.beam(glm::vec3(-f.hx + 1.0f, 4.5f + level, hz - 4.3f), glm::vec3(-f.hx + 1.0f + 2.0f * hw, 4.5f + level, hz - 4.3f), 2.0f,
           0.25f, hex("#4b4f55"), Material::Metal);
    f.box(-f.hx + hw + 1.0f, hz - 4.05f, hw - 0.6f, 0.04f, 1.0f, 3.2f, hex("#f0d39b"), Material::Emissive);
    // Stämme und Bretterstapel auf dem Hof
    uint32_t k = 0;
    for (float x = -f.hx + 3.0f; x < f.hx - 3.0f; x += 4.0f) {
        ++k;
        const float z = -f.hz + 4.0f + rand01(seed, k) * 2.0f;
        const int logs = 3 + static_cast<int>(hashU(seed + k) % 3u);
        for (int i = 0; i < logs; ++i) {
            for (int j = 0; j < logs - i; ++j) {
                const float lx = x - 0.5f * static_cast<float>(logs - i - 1) * 0.55f + 0.55f * static_cast<float>(j);
                f.beam(glm::vec3(lx, 0.3f + 0.48f * static_cast<float>(i), z - 2.5f), glm::vec3(lx, 0.3f + 0.48f * static_cast<float>(i), z + 2.5f),
                       0.5f, 0.5f, hex("#6d4a2c"), Material::Bark);
            }
        }
    }
    for (int i = 0; i < 2 + 2 * level; ++i) {
        const float x = f.hx - 3.0f - 3.5f * static_cast<float>(i % 3);
        const float z = hz + 6.0f + 3.5f * static_cast<float>(i / 3);
        if (z < f.hz - 1.5f) {
            f.box(x, z, 1.2f, 1.6f, 0.0f, 1.0f + 0.4f * static_cast<float>(i % 2), hex("#c39a6a"), Material::Wood);
        }
    }
    // Portalkran (Stufe 2)
    if (level >= 2) {
        const float cx = f.hx * 0.3f;
        for (float s : {-1.0f, 1.0f}) {
            f.box(cx + s * 5.0f, -f.hz + 5.0f, 0.25f, 0.25f, 0.0f, 7.0f, hex("#e2a51a"), Material::Paint);
        }
        f.box(cx, -f.hz + 5.0f, 5.3f, 0.35f, 7.0f, 7.6f, hex("#e2a51a"), Material::Paint);
    }
    // Trockenhalle mit Schornstein (Stufe 3)
    if (level >= 3) {
        hall(f, f.hx * 0.35f, f.hz - 5.0f, std::min(9.0f, f.hx * 0.5f), 3.5f, 5.5f, hex("#8e7a62"), Material::Wood);
        stack(f, f.hx - 2.5f, f.hz - 3.0f, 14.0f, 0.7f);
    }
}

// --- Ziegelei: Brennofen (1), Ringofen + hoher Schornstein (2), zwei Schornsteine (3)
void brickworks(Frame& f, int level, uint32_t seed) {
    f.box(0.0f, 0.0f, f.hx, f.hz, -0.05f, 0.06f, hex("#8a6a5a"), Material::Gravel);
    yardFence(f, seed);
    const float kx = -f.hx * 0.25f, kz = f.hz * 0.2f;
    const float kw = std::min(f.hx * 0.6f, 6.0f + 3.0f * level);
    // Ofenbau: Ziegel mit Rundbögen (dunkle Öffnungen, glühen nachts)
    f.box(kx, kz, kw, 4.0f, 0.0f, 4.0f + level, kBrickRed, Material::Brick);
    f.beam(glm::vec3(kx - kw, 4.0f + level, kz), glm::vec3(kx + kw, 4.0f + level, kz), 8.4f, 0.4f, hex("#5a5f66"), Material::Metal);
    const int arches = std::max(2, static_cast<int>(kw / 2.5f));
    for (int i = 0; i < arches; ++i) {
        const float x = kx - kw + (static_cast<float>(i) + 0.5f) * 2.0f * kw / static_cast<float>(arches);
        f.box(x, kz - 4.03f, 0.55f, 0.04f, 0.0f, 1.8f, hex("#ff8a3a"), Material::Emissive);
    }
    f.light(f.world(kx, 1.0f, kz - 5.0f), hex("#ff8a3a"), 9.0f, 6.0f, 1.5f);
    stack(f, kx + kw + 2.0f, kz, level >= 2 ? 26.0f : 14.0f, level >= 2 ? 1.3f : 0.9f);
    if (level >= 3) {
        stack(f, kx - kw - 2.0f, kz, 22.0f, 1.1f);
    }
    // Ziegelstapel auf Paletten vorne
    for (int i = 0; i < 4 + 3 * level; ++i) {
        const float x = -f.hx + 2.5f + 2.6f * static_cast<float>(i % 8);
        const float z = -f.hz + 3.0f + 3.0f * static_cast<float>(i / 8);
        if (x < f.hx - 2.0f) {
            f.box(x, z, 0.8f, 0.6f, 0.0f, 0.12f, hex("#a27c52"), Material::Wood);
            f.box(x, z, 0.75f, 0.55f, 0.12f, 1.0f + 0.3f * static_cast<float>(i % 3), hex("#b5553a"), Material::Brick);
        }
    }
    // Lehmhalde hinten
    f.dome(f.hx - 5.0f, -1.5f, f.hz - 5.0f, 4.5f, hex("#9a6a48"), Material::Gravel);
    f.piece("truck_box", f.hx - 4.0f, 0.03f, -f.hz + 9.0f, kPi, 0.9f, 2);
}

// --- Ladenzeile: kleine Läden mit Markisen, Café ----------------------------------
void shopRow(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::RowHouse, city, seed, {level >= 3 ? RoofKind::GableEaves : RoofKind::Flat});
    const int shops = std::max(2, std::min(static_cast<int>(f.hx * 2.0f / 6.0f), 2 + level * 2));
    const float sw = (f.hx * 2.0f - 1.0f) / static_cast<float>(shops);
    const float depth = std::min(f.hz * 2.0f - 5.0f, 10.0f);
    const float z = -f.hz + 4.0f + depth * 0.5f;
    // Gehweg vorne
    f.box(0.0f, -f.hz + 2.0f, f.hx, 2.0f, -0.04f, 0.1f, hex("#c9c3b8"), Material::Slabs);
    static const glm::vec3 kAwning[] = {hex("#c0392b"), hex("#2e86c1"), hex("#27ae60"), hex("#d68910"), hex("#8e44ad")};
    for (int i = 0; i < shops; ++i) {
        const float x = -f.hx + 0.5f + sw * (static_cast<float>(i) + 0.5f);
        f.house(l.style, (l.palette + i) % 8, x, z, sw * 0.5f - 0.05f, depth * 0.5f, level >= 3 ? 2 : 1, seed + static_cast<uint32_t>(i),
                true, {i > 0, i < shops - 1, false, false});
        const glm::vec3 c = kAwning[(hashU(seed + i) + i) % 5u];
        // Schaufenster (nachts hell), Markise, Leuchtschild
        f.box(x, z - depth * 0.5f - 0.04f, sw * 0.32f, 0.04f, 0.4f, 2.4f, hex("#ffe2a8"), Material::Emissive);
        f.beam(glm::vec3(x - sw * 0.42f, 2.9f, z - depth * 0.5f), glm::vec3(x - sw * 0.42f, 2.3f, z - depth * 0.5f - 1.4f), 0.0f, 0.0f, c,
               Material::Fabric);
        f.box(x, z - depth * 0.5f - 0.7f, sw * 0.42f, 0.7f, 2.55f, 2.7f, c, Material::Fabric);
        glowSign(f, x, 3.0f, z - depth * 0.5f - 0.05f, sw * 0.6f, 0.55f, c * 1.2f);
    }
    // Café (ab Stufe 2): Tische mit Schirmen vor dem ersten Laden
    if (level >= 2) {
        const float x = -f.hx + 0.5f + sw * 0.5f;
        for (int i = 0; i < 3; ++i) {
            const float tx = x - sw * 0.3f + sw * 0.3f * static_cast<float>(i);
            f.cylinder(tx, 0.1f, -f.hz + 1.6f, 0.45f, 0.75f, hex("#3a3a3a"), Material::Metal, 10);
            f.cylinder(tx, 0.1f, -f.hz + 1.6f, 0.04f, 2.2f, hex("#3a3a3a"), Material::Metal, 6);
            f.spire(tx, 2.0f, -f.hz + 1.6f, 1.0f, 0.5f, hex("#efe7d4"), Material::Fabric, 8);
        }
        f.light(f.world(x, 2.4f, -f.hz + 1.6f), glm::vec3(1.0f, 0.8f, 0.5f), 6.0f, 4.0f, 1.0f);
    }
    f.lamp(-f.hx + 0.6f, -f.hz + 0.6f);
    f.lamp(f.hx - 0.6f, -f.hz + 0.6f);
}

// Tankstelle: Dach auf Stützen, Zapfsäulen, Kasse, Preistafel
void gasStation(Frame& f, float x, float z, uint32_t seed) {
    const glm::vec3 brand = hashU(seed) % 2u ? hex("#d62f2f") : hex("#1f6fcf");
    for (float sx : {-4.0f, 4.0f}) {
        for (float sz : {-2.5f, 2.5f}) {
            f.box(x + sx, z + sz, 0.2f, 0.2f, 0.0f, 4.5f, hex("#e8e8e8"), Material::Metal);
        }
    }
    f.box(x, z, 5.5f, 3.8f, 4.5f, 5.2f, hex("#f2f2f2"), Material::Metal);
    f.box(x, z - 3.82f, 5.5f, 0.04f, 4.55f, 5.15f, brand, Material::Emissive);
    f.box(x, z, 5.0f, 3.4f, 4.45f, 4.5f, hex("#fff6dd"), Material::Emissive); // Licht unter dem Dach
    f.light(f.world(x, 4.0f, z), glm::vec3(1.0f, 0.97f, 0.9f), 10.0f, 10.0f, 1.0f);
    for (float sx : {-2.0f, 2.0f}) {
        f.box(x + sx, z, 0.4f, 0.3f, 0.0f, 1.6f, brand, Material::Paint);
        f.box(x + sx, z - 0.31f, 0.3f, 0.02f, 1.0f, 1.4f, hex("#bfe3ff"), Material::Emissive);
    }
    f.box(x + 7.5f, z + 1.0f, 1.2f, 0.1f, 0.0f, 4.0f, kDark, Material::Metal); // Preismast
    glowSign(f, x + 7.5f, 2.5f, z + 0.9f, 2.0f, 1.4f, brand);
}

// --- Supermarkt: Markt + Parkplatz, ab Stufe 2 Tankstelle -------------------------
void supermarket(Frame& f, int level, int city, uint32_t seed) {
    Look hallLook = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 5.0f);
    const float mw = std::min(f.hx - 1.0f, 8.0f + 4.0f * level);
    const float md = std::min(f.hz * 0.55f, 6.0f + 2.0f * level);
    const float mz = f.hz - md - 1.0f;
    f.house(hallLook.style, hallLook.palette, 0.0f, mz, mw, md, 1, seed, true);
    // Glasfront mit Eingang, Vordach, großes Leuchtschild
    f.box(0.0f, mz - md - 0.05f, mw * 0.5f, 0.05f, 0.2f, 3.2f, hex("#d9f0ff"), Material::Emissive);
    f.box(0.0f, mz - md - 1.2f, mw * 0.55f, 1.2f, 3.4f, 3.6f, hex("#f2f2f2"), Material::Metal);
    const glm::vec3 brand = hashU(seed) % 2u ? hex("#2fae4f") : hex("#f0a21c");
    glowSign(f, 0.0f, 5.8f, mz - md - 0.1f, std::min(mw, 10.0f), 1.4f, brand);
    // Einkaufswagen-Häuschen
    f.box(mw * 0.6f, mz - md - 2.0f, 1.4f, 0.8f, 0.0f, 2.0f, hex("#b9bec2"), Material::Glass);
    // Parkplatz vorne
    carPark(f, -f.hx + 0.5f, level >= 2 ? f.hx * 0.25f : f.hx - 0.5f, -f.hz + 0.5f, mz - md - 2.6f, seed, 0.3f + 0.15f * level);
    if (level >= 2) {
        gasStation(f, f.hx * 0.62f, -f.hz + 5.0f, seed);
    }
}

// --- Bürohaus: Glasfront, 3 / 6 / 10 Geschosse ------------------------------------
void office(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(level >= 3 ? BuildingType::Tower : BuildingType::Commercial, city, seed, {RoofKind::Flat});
    const int floors = level == 1 ? 3 : (level == 2 ? 6 : 10);
    const float bw = std::min(f.hx - 1.5f, 7.0f + 2.0f * level);
    const float bd = std::min(f.hz - 3.0f, 6.0f + 1.5f * level);
    const float top = f.house(l.style, l.palette, 0.0f, 0.0f, bw, bd, floors, seed, true);
    // Glasbänder über die Front (nachts teils hell)
    for (int i = 1; i < floors; ++i) {
        const float y = 3.4f * static_cast<float>(i) + 0.6f;
        f.box(0.0f, -bd - 0.22f, bw - 0.4f, 0.03f, y, y + 1.6f,
              rand01(seed, static_cast<uint32_t>(i)) < 0.5f ? hex("#ffe8b0") : hex("#9fc6dc"),
              rand01(seed, static_cast<uint32_t>(i)) < 0.5f ? Material::Emissive : Material::Glass);
    }
    glowSign(f, 0.0f, top - 1.6f, -bd - 0.05f, std::min(bw, 8.0f), 1.0f, hex("#e8f2ff"));
    // Vordach am Eingang und Fahnen
    f.box(0.0f, -bd - 1.5f, 3.0f, 1.5f, 3.2f, 3.4f, hex("#c8ccd0"), Material::Metal);
    for (float s : {-1.0f, 1.0f}) {
        f.cylinder(s * (bw * 0.6f), 0.0f, -f.hz + 1.0f, 0.06f, 7.0f, hex("#d0d0d0"), Material::Metal, 8);
        f.box(s * (bw * 0.6f) + 0.7f, -f.hz + 1.0f, 0.7f, 0.02f, 5.6f, 6.8f, hex("#2b5fa8"), Material::Fabric);
    }
    if (f.hz - bd > 6.0f) {
        carPark(f, -f.hx + 0.5f, f.hx - 0.5f, bd + 1.0f, f.hz - 0.5f, seed, 0.6f);
    }
}

// --- Hotel: Vordach mit Lichtern, Leuchtschrift, ab Stufe 3 Dachschild -------------
void hotel(Frame& f, int level, int city, uint32_t seed) {
    Look l = lookOf(BuildingType::Apartment, city, seed, {level >= 2 ? RoofKind::Flat : RoofKind::Hip});
    const int floors = 2 + 2 * level;
    const float bw = std::min(f.hx - 1.5f, 7.0f + 2.5f * level);
    const float bd = std::min(f.hz - 3.0f, 5.5f + 1.5f * level);
    const float top = f.house(l.style, l.palette, 0.0f, 0.0f, bw, bd, floors, seed, true);
    // Vordach mit Lichterkante, roter Teppich
    f.box(0.0f, -bd - 2.2f, 3.6f, 2.2f, 3.5f, 3.8f, hex("#3a2a2a"), Material::Metal);
    f.box(0.0f, -bd - 4.38f, 3.6f, 0.04f, 3.5f, 3.8f, hex("#ffd27a"), Material::Emissive);
    for (float s : {-1.0f, 1.0f}) {
        f.cylinder(s * 3.3f, 0.0f, -bd - 4.1f, 0.1f, 3.5f, hex("#c9a54a"), Material::Metal, 8);
    }
    f.box(0.0f, -bd - 2.2f, 1.0f, 2.2f, 0.0f, 0.08f, hex("#8e1b25"), Material::Fabric);
    f.light(f.world(0.0f, 3.2f, -bd - 2.2f), glm::vec3(1.0f, 0.82f, 0.5f), 8.0f, 8.0f, 1.2f);
    // Senkrechte Leuchtschrift an der Ecke (ab Stufe 2)
    if (level >= 2) {
        f.box(bw + 0.5f, -bd + 0.3f, 0.12f, 0.5f, 4.0f, 4.0f + 2.6f * static_cast<float>(floors) * 0.6f, hex("#ff5fa2"), Material::Emissive);
        f.light(f.world(bw + 1.0f, 8.0f, -bd), hex("#ff5fa2"), 9.0f, 5.0f, 1.2f);
    }
    if (level >= 3) {
        glowSign(f, 0.0f, top + 0.2f, 0.0f, std::min(bw * 1.4f, 12.0f), 2.0f, hex("#ffd27a"));
    } else {
        glowSign(f, 0.0f, 4.4f, -bd - 0.05f, 5.0f, 0.8f, hex("#ffd27a"));
    }
    f.lamp(-f.hx + 0.8f, -f.hz + 0.8f);
    f.lamp(f.hx - 0.8f, -f.hz + 0.8f);
}

// --- Autohaus (1), Autohaus + Läden (2), Einkaufszentrum (3) ----------------------
void mall(Frame& f, int level, int city, uint32_t seed) {
    if (level <= 2) {
        // Glas-Ausstellungshalle mit Autos drin, Hof mit Autos davor
        const float sw = std::min(f.hx * 0.6f, 9.0f), sd = std::min(f.hz * 0.4f, 6.0f);
        const float sz = f.hz - sd - 1.0f;
        const float sx = -f.hx + sw + 1.0f;
        f.box(sx, sz, sw, sd, 0.0f, 0.15f, hex("#d8d8d4"), Material::Slabs);
        f.box(sx, sz, sw, sd, 0.15f, 5.0f, hex("#cfe6f2"), Material::ClearGlass);
        f.box(sx, sz, sw + 0.2f, sd + 0.2f, 5.0f, 5.5f, hex("#e9e9e9"), Material::Metal);
        static const char* kShow[] = {"car_sports", "car_luxury", "car_suv", "car_classic"};
        for (int i = 0; i < 3; ++i) {
            f.piece(kShow[(hashU(seed) + i) % 4u], sx - sw * 0.6f + sw * 0.6f * static_cast<float>(i), 0.15f, sz, 0.6f, 1.0f, i);
        }
        f.light(f.world(sx, 4.5f, sz), glm::vec3(1.0f, 0.97f, 0.9f), 12.0f, 8.0f, 1.0f);
        glowSign(f, sx, 5.6f, sz - sd - 0.1f, std::min(sw * 1.4f, 10.0f), 1.0f, hex("#2f6fd6"));
        carPark(f, -f.hx + 0.5f, f.hx - 0.5f, -f.hz + 0.5f, sz - sd - 1.0f, seed + 3u, 0.7f);
        // Wimpelketten
        f.beam(glm::vec3(-f.hx + 1.0f, 4.0f, -f.hz + 1.0f), glm::vec3(f.hx - 1.0f, 4.0f, -f.hz + 1.0f), 0.03f, 0.03f, hex("#e74c3c"), Material::Fabric);
        if (level == 2 && f.hx > 12.0f) {
            Look l = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat});
            const float lw = f.hx - 2.0f * sw - 3.0f;
            if (lw > 3.0f) {
                f.house(l.style, l.palette, f.hx - lw * 0.5f - 0.5f, sz, lw * 0.5f, sd, 2, seed + 7u, true);
                glowSign(f, f.hx - lw * 0.5f - 0.5f, 3.2f, sz - sd - 0.1f, lw * 0.6f, 0.6f, hex("#f0a21c"));
            }
        }
        return;
    }
    // Einkaufszentrum: großer Kasten mit Glas-Eingangshalle, Leuchtschild, großer Parkplatz
    Look l = lookOf(BuildingType::Commercial, city, seed, {RoofKind::Flat}, 5.5f);
    const float mw = f.hx - 1.5f, md = std::min(f.hz * 0.5f, 16.0f);
    const float mz = f.hz - md - 1.0f;
    f.house(l.style, l.palette, 0.0f, mz, mw, md, 2, seed, false);
    f.box(0.0f, mz - md - 1.5f, 6.0f, 1.5f, 0.0f, 9.0f, hex("#cfe6f2"), Material::ClearGlass);
    f.box(0.0f, mz - md - 1.5f, 6.3f, 1.8f, 9.0f, 9.5f, hex("#e9e9e9"), Material::Metal);
    f.light(f.world(0.0f, 6.0f, mz - md - 1.5f), glm::vec3(1.0f, 0.95f, 0.85f), 14.0f, 10.0f, 1.2f);
    glowSign(f, 0.0f, 11.6f - 1.5f, mz - md - 0.1f, std::min(mw, 18.0f), 1.8f, hex("#ff7a30"));
    for (float s : {-1.0f, 1.0f}) {
        glowSign(f, s * mw * 0.65f, 4.0f, mz - md - 0.1f, 4.0f, 0.8f, s > 0 ? hex("#2fae4f") : hex("#2f6fd6"));
    }
    carPark(f, -f.hx + 0.5f, f.hx - 0.5f, -f.hz + 0.5f, mz - md - 3.2f, seed + 5u, 0.75f);
}

UtilityService utilityOf(CivicType type) {
    switch (type) {
    case CivicType::PowerCoal:
    case CivicType::PowerWind:
    case CivicType::PowerSolar: return UtilityService::Power;
    case CivicType::WaterWorks: return UtilityService::Water;
    case CivicType::WasteDepot: return UtilityService::Waste;
    default: return UtilityService::None;
    }
}

int civicCapacity(CivicType type, int level, const LotLayout& layout) {
    level = std::clamp(level, 1, kCivicMaxLevel);
    const glm::vec2 half = layout.houses.empty() ? glm::vec2(10.0f) : layout.houses[0].halfSize;
    switch (type) {
    case CivicType::PowerCoal: {
        static const int kCap[3] = {400, 1000, 2200};
        return kCap[level - 1];
    }
    case CivicType::PowerWind: {
        const WindGrid g = windGrid(half);
        static const int kPer[3] = {60, 90, 130}; // je Windrad (größere Rotoren)
        return g.nx * g.nz * kPer[level - 1];
    }
    case CivicType::PowerSolar: {
        const SolarGrid g = solarGrid(half);
        static const int kPer[3] = {2, 3, 4}; // je Modultisch (im Winter wenig Sonne)
        return g.rows * g.tables * kPer[level - 1];
    }
    case CivicType::WaterWorks: {
        static const int kCap[3] = {300, 800, 1800};
        return kCap[level - 1];
    }
    case CivicType::WasteDepot: return level; // Müllwagen (Fläche kommt in Utilities dazu)
    default: return 0;
    }
}

const CivicInfo& civicInfo(CivicType type) {
    static const CivicInfo kInfos[kCivicTypes] = {
        {"Feuerwehr", {"Wache mit Fahrzeughalle", "Größere Halle und Schlauchturm", "Hauptwache mit vielen Toren"},
         {0.78f, 0.16f, 0.12f}},
        {"Krankenhaus", {"Klinik mit Vordach", "Seitenflügel, 5 Geschosse", "Großklinikum mit Dach-Landeplatz"},
         {0.92f, 0.92f, 0.95f}},
        {"Schule", {"Schulhaus", "Seitenflügel und Uhrtürmchen", "Großer Schulkomplex mit Innenhof"},
         {0.95f, 0.72f, 0.25f}},
        {"Polizei", {"Polizeiposten", "Revier mit Garagen", "Präsidium"}, {0.12f, 0.31f, 0.63f}},
        {"Rathaus", {"Rathaus mit Uhrturm", "Säulenvorbau und höherer Turm", "Großes Rathaus mit Flügeln"},
         {0.60f, 0.45f, 0.30f}},
        {"Kirche", {"Kapelle mit Turm", "Kirche mit Querschiff", "Dom mit Apsis und Kupferhelm"}, {0.55f, 0.55f, 0.62f}},
        {"Bibliothek", {"Stadtbibliothek mit Säulen", "Säulenhalle mit Giebel", "Zentralbibliothek mit Glaslaterne"},
         {0.45f, 0.30f, 0.20f}},
        {"Museum", {"Museum mit Säulenfront", "Ausstellungsflügel", "Großes Museum mit Kuppel"}, {0.70f, 0.62f, 0.45f}},
        {"Heizkraftwerk", {"Kesselhaus mit Schornstein und Kohlenhalde", "Zweiter Schornstein und Kühlturm",
                           "Großkraftwerk mit drei Schornsteinen"},
         {0.35f, 0.33f, 0.32f}},
        {"Windpark", {"Windräder (mehr Fläche = mehr Windräder)", "Höhere Türme, größere Rotoren",
                      "Große Windräder mit viel Leistung"},
         {0.85f, 0.88f, 0.90f}},
        {"Solarpark", {"Solarmodule (mehr Fläche = mehr Module)", "Größere Module", "Aufgeständerte Hochleistungsmodule"},
         {0.15f, 0.22f, 0.40f}},
        {"Wasserwerk", {"Pumpenhaus mit Filterbecken", "Wasserturm und mehr Becken", "Großes Wasserwerk, hoher Wasserturm"},
         {0.25f, 0.55f, 0.85f}},
        {"Müllhof", {"Wertstoffhof mit Halle und Containern", "Mehr Müllwagen, Presse", "Müllverbrennung mit Schornstein"},
         {0.88f, 0.48f, 0.12f}},
        {"Park", {"Wiese mit Wegkreuz, Bäumen und Bänken", "Rundweg, großer Teich zum Schlittschuhlaufen", "Pavillon, Steg und viele Laternen"},
         {0.42f, 0.66f, 0.32f}},
        {"Stadtplatz", {"Pflaster, Laternen und Bänke", "Marktstände", "Großer Markt mit Brunnen"}, {0.62f, 0.56f, 0.50f}},
        {"Brunnen", {"Zierbrunnen mit einer Schale", "Zwei Schalen, Baumring", "Prachtbrunnen mit drei Schalen"},
         {0.55f, 0.75f, 0.90f}},
        {"Denkmal", {"Standbild auf Sockel", "Größeres Standbild, Laternen und Bäume", "Reiterstandbild"},
         {0.31f, 0.54f, 0.45f}},
        {"Busbahnhof", {"Wagenhalle und Bussteig", "Überdachte Bussteige, Wartehalle", "Großer Busbahnhof mit Glasdach und Anzeigetafeln"},
         {0.95f, 0.78f, 0.15f}},
        {"Fabrik", {"Werkhalle mit Schornstein", "Größere Halle, zweiter Schornstein", "Großes Werk mit Kran und Silos"},
         {0.62f, 0.42f, 0.25f}},
        {"Lager", {"Lagerhalle mit Rampe", "Größere Halle, mehr Tore", "Logistikzentrum mit vielen Lkw"},
         {0.55f, 0.50f, 0.42f}},
        {"Pflegeheim", {"Haus mit Garten", "Zwei Flügel, Wintergarten", "Großes Seniorenzentrum"},
         {0.86f, 0.70f, 0.78f}},
        {"Friedhof", {"Gräber und Mauer", "Kapelle und Allee", "Großer Friedhof mit Kapelle und Gruften"},
         {0.40f, 0.45f, 0.40f}},
        {"Straßenbahn-Betriebshof", {"Wagenhalle mit zwei Gleisen", "Größere Halle, Werkstatt", "Großer Betriebshof mit Glasdach"},
         {0.85f, 0.25f, 0.20f}},
        {"Bahnhof", {"Haltepunkt mit Wartehaus", "Bahnhof mit Empfangsgebäude", "Großer Bahnhof mit Uhrturm und Bahnsteigdach"},
         {0.55f, 0.35f, 0.25f}},
        {"Tanklager", {"Silos mit Förderband", "Tanks und Silos, Pumpenhaus", "Tanklager mit Kühlhaus"}, {0.70f, 0.72f, 0.74f}},
        {"Sägewerk", {"Sägeschuppen und Holzstapel", "Sägehalle mit Kran", "Großes Sägewerk mit Trockenhalle"}, {0.55f, 0.38f, 0.22f}},
        {"Ziegelei", {"Brennofen und Ziegelstapel", "Ringofen mit hohem Schornstein", "Große Ziegelei mit zwei Schornsteinen"}, {0.70f, 0.32f, 0.22f}},
        {"Ladenzeile", {"Zwei, drei kleine Läden", "Längere Zeile mit Café", "Zweigeschossig mit Wohnungen darüber"}, {0.85f, 0.55f, 0.30f}},
        {"Supermarkt", {"Markt mit Parkplatz", "Größerer Markt mit Tankstelle", "Großmarkt mit Tankstelle"}, {0.30f, 0.60f, 0.35f}},
        {"Bürohaus", {"Bürohaus, 3 Geschosse", "Glasbau, 6 Geschosse", "Büroturm, 10 Geschosse"}, {0.35f, 0.55f, 0.75f}},
        {"Hotel", {"Kleines Hotel", "Hotel mit Vordach und Leuchtschrift", "Großes Hotel mit Dachschild"}, {0.65f, 0.35f, 0.55f}},
        {"Autohaus / Einkaufszentrum", {"Autohaus mit Glas-Ausstellung", "Autohaus und Läden", "Einkaufszentrum mit Parkplatz"}, {0.80f, 0.70f, 0.30f}},
    };
    const int t = std::clamp(static_cast<int>(type) - 1, 0, kCivicTypes - 1);
    return kInfos[t];
}

LotLayout layoutCivic(const Polyline& outline, const LotLayout& base, CivicType type, int level, uint32_t seed) {
    LotLayout out;
    out.axisX = base.axisX;
    out.axisY = base.axisY;
    out.streetTrees = base.streetTrees;
    if (outline.size() < 3) {
        return out;
    }
    const glm::vec2 ax = base.axisX;
    const glm::vec2 ay = base.axisY;
    glm::vec2 origin(0.0f);
    for (glm::vec2 p : outline) {
        origin += p / static_cast<float>(outline.size());
    }
    const LocalRect r = largestRect(outline, origin, ax, ay);
    if (r.w() < 4.0f || r.d() < 4.0f) {
        return out;
    }
    // Versorgung: das Werk nimmt die ganze Fläche ein (Windräder/Module/Halden verteilen sich darin)
    if (utilityOf(type) != UtilityService::None || fillsLot(type)) {
        LotLayout::House main;
        main.type = BuildingType::Commercial;
        main.center = origin + ax * (0.5f * (r.u0 + r.u1)) + ay * (0.5f * (r.v0 + r.v1) + 0.25f);
        main.axisX = ax;
        main.axisY = ay;
        main.halfSize = glm::vec2(r.w() - 1.0f, r.d() - 1.5f) * 0.5f;
        main.floors = level + 1;
        main.seed = seed;
        out.houses.push_back(main);
        return out;
    }
    // Hauptgebäude: Wunschmaße der Stufe, mit der Fläche skaliert (große Fläche -> größeres Gebäude)
    const glm::vec2 want = baseSize(type, level);
    constexpr float kSetback = 2.5f; // Vorplatz zur Straße
    const float usableD = r.d() - kSetback - 1.0f;
    float s = std::min(r.w() * 0.85f / want.x, usableD * 0.62f / want.y);
    if (usableD - want.y * s < 8.0f) {
        s = std::min(r.w() * 0.85f / want.x, usableD * 0.95f / want.y); // kein Platz für einen Hof dahinter
    }
    s = std::clamp(s, 0.3f, 1.8f);
    const glm::vec2 size = glm::min(want * s, glm::vec2(r.w() - 1.0f, usableD));
    const float uc = 0.5f * (r.u0 + r.u1);
    const float v0 = r.v0 + kSetback;
    LotLayout::House main;
    main.type = BuildingType::Commercial;
    main.center = origin + ax * uc + ay * (v0 + size.y * 0.5f);
    main.axisX = ax;
    main.axisY = ay;
    main.halfSize = size * 0.5f;
    main.floors = level + 1;
    main.seed = seed;
    out.houses.push_back(main);

    // Hof-Bauplätze: hinter dem Gebäude und an den Seiten
    auto addSlot = [&](float u0, float u1, float w0, float w1) {
        if (u1 - u0 < 6.0f || w1 - w0 < 5.0f) {
            return;
        }
        LotLayout::GardenSlot g;
        g.center = origin + ax * (0.5f * (u0 + u1)) + ay * (0.5f * (w0 + w1));
        g.axisX = ax;
        g.axisY = ay;
        g.halfSize = {0.5f * (u1 - u0), 0.5f * (w1 - w0)};
        for (float a : {-1.0f, 1.0f}) {
            for (float b : {-1.0f, 1.0f}) {
                if (!pointInPolygon(outline, g.center + ax * (a * g.halfSize.x) + ay * (b * g.halfSize.y))) {
                    return;
                }
            }
        }
        out.gardenSlots.push_back(g);
    };
    const float backStart = v0 + size.y + 2.0f;
    const float backDepth = std::min(r.v1 - 0.5f - backStart, 26.0f);
    if (backDepth >= 5.0f) {
        const float width = r.w() - 1.0f;
        const int n = std::clamp(static_cast<int>(std::round(width / 18.0f)), 1, 3);
        const float each = width / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            const float u = r.u0 + 0.5f + each * static_cast<float>(i);
            addSlot(u + 0.5f, u + each - 0.5f, backStart, backStart + backDepth);
        }
    }
    const float side = (r.w() - size.x) * 0.5f - 1.5f;
    if (side >= 6.0f) {
        const float sideW = std::min(side, 22.0f);
        addSlot(r.u0 + 0.5f, r.u0 + 0.5f + sideW, v0, v0 + size.y);
        addSlot(r.u1 - 0.5f - sideW, r.u1 - 0.5f, v0, v0 + size.y);
    }
    return out;
}

void buildCivic(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const LotLayout::House& main,
                CivicType type, int level, int cityStyle, float baseY, uint32_t seed, std::vector<AddonLight>& lights) {
    Frame f(body, pieces, kit, main, baseY, lights);
    level = std::clamp(level, 1, kCivicMaxLevel);
    switch (type) {
    case CivicType::FireStation: fireStation(f, level, cityStyle, seed); break;
    case CivicType::Hospital: hospital(f, level, cityStyle, seed); break;
    case CivicType::School: school(f, level, cityStyle, seed); break;
    case CivicType::Police: police(f, level, cityStyle, seed); break;
    case CivicType::TownHall: townHall(f, level, cityStyle, seed); break;
    case CivicType::Church: church(f, level, cityStyle, seed); break;
    case CivicType::Library: classical(f, level, cityStyle, seed, false); break;
    case CivicType::Museum: classical(f, level, cityStyle, seed, true); break;
    case CivicType::PowerCoal: coalPlant(f, level, seed); break;
    case CivicType::PowerWind: windPark(f, level, seed); break;
    case CivicType::PowerSolar: solarPark(f, level); break;
    case CivicType::WaterWorks: waterWorks(f, level, cityStyle, seed); break;
    case CivicType::WasteDepot: wasteDepot(f, level, cityStyle, seed); break;
    case CivicType::Park: park(f, level, seed); break;
    case CivicType::Square: square(f, level, seed); break;
    case CivicType::Fountain: fountainSquare(f, level, seed); break;
    case CivicType::Monument: monument(f, level, seed); break;
    case CivicType::BusDepot: busDepot(f, level, cityStyle, seed); break;
    case CivicType::TramDepot: tramDepot(f, level, cityStyle, seed); break;
    case CivicType::TrainStation: trainStation(f, level, cityStyle, seed); break;
    case CivicType::TankFarm: tankFarm(f, level, seed); break;
    case CivicType::Sawmill: sawmill(f, level, seed); break;
    case CivicType::Brickworks: brickworks(f, level, seed); break;
    case CivicType::ShopRow: shopRow(f, level, cityStyle, seed); break;
    case CivicType::Supermarket: supermarket(f, level, cityStyle, seed); break;
    case CivicType::Office: office(f, level, cityStyle, seed); break;
    case CivicType::Hotel: hotel(f, level, cityStyle, seed); break;
    case CivicType::Mall: mall(f, level, cityStyle, seed); break;
    case CivicType::Factory: factory(f, level, cityStyle, seed); break;
    case CivicType::Warehouse: warehouse(f, level, cityStyle, seed); break;
    case CivicType::NursingHome: nursingHome(f, level, cityStyle, seed); break;
    case CivicType::Cemetery: cemetery(f, level, seed); break;
    default: break;
    }
}

} // namespace tt
