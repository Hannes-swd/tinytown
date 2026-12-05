#include "city/Civic.h"

#include "city/HouseStyle.h"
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

} // namespace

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
    default: break;
    }
}

} // namespace tt
