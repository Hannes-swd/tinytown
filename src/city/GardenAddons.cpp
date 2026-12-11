#include "city/GardenAddons.h"

#include "city/HouseStyle.h"
#include "game/VehicleCatalog.h"
#include "render/Materials.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>

// Die Anbauten werden aus detaillierten Bauteilen des Blender-Kits zusammengesetzt
// (tools/blender/garden_kit.py, Namen "ga_..."). Im Code entstehen nur flache Böden
// (Spielfeld, Eis, Kies, Linien). Lichter gibt es nur im Freien (Laternen, Flutlicht,
// Lichterketten) – nie in Glashäusern, sonst scheinen sie durch die Wände.

namespace tt {

namespace {

uint32_t hashU(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

float rand01(uint32_t seed, uint32_t a) {
    return static_cast<float>(hashU(seed * 2654435761u ^ (a * 40503u + 17u)) & 0xFFFF) / 65535.0f;
}

// "#rrggbb" (sRGB) -> linear
glm::vec3 hex(const char* h) {
    const unsigned long v = std::strtoul(h + 1, nullptr, 16);
    auto lin = [](unsigned long c) { return std::pow(static_cast<float>(c & 0xFF) / 255.0f, 2.2f); };
    return {lin(v >> 16), lin(v >> 8), lin(v)};
}

const glm::vec3 kWarm = glm::vec3(1.0f, 0.72f, 0.38f);
const glm::vec3 kCool = glm::vec3(0.85f, 0.92f, 1.0f);
constexpr float kPi = glm::pi<float>();
constexpr float kHalfPi = glm::half_pi<float>();

// Rechteck im Rahmen des Bauplatzes (für das Verteilen der Teile ohne Überlappung)
struct Rect {
    float x0, z0, x1, z1;
    bool overlaps(const Rect& o) const { return x0 < o.x1 && o.x0 < x1 && z0 < o.z1 && o.z0 < z1; }
};

// Baut im Rahmen des Bauplatzes: x entlang der langen Seite (-L..L), z quer (-S..S), y nach oben.
// Bauteile: Vorderseite (in Blender -Y) zeigt bei yaw = 0 nach +z.
class Site {
public:
    Site(MeshData& mesh, std::vector<PiecePlacement>& pieces, const Kit* kit, const LotLayout::GardenSlot& slot,
         float baseY, std::vector<AddonLight>& lights)
        : m_mesh(mesh), m_pieces(pieces), m_kit(kit), m_baseY(baseY), m_lights(lights), m_center(slot.center) {
        if (slot.halfSize.x >= slot.halfSize.y) {
            m_u = slot.axisX;
            L = slot.halfSize.x;
            S = slot.halfSize.y;
        } else {
            m_u = slot.axisY;
            L = slot.halfSize.y;
            S = slot.halfSize.x;
        }
        // rechtshändig wie die Bauteile (x, oben, z): z = x × oben
        m_v = glm::vec2(-m_u.y, m_u.x);
    }

    float L = 1.0f;
    float S = 1.0f;

    glm::vec2 at(float x, float z) const { return m_center + m_u * x + m_v * z; }
    glm::vec3 world(float x, float y, float z) const {
        const glm::vec2 p = at(x, z);
        return {p.x, m_baseY + y, p.y};
    }

    // --- flache Böden im Code ---
    void box(float x, float z, float hx, float hz, float y0, float y1, glm::vec3 color, Material m) {
        const size_t mark = m_mesh.vertices.size();
        appendOrientedBox(m_mesh, at(x, z), m_u, m_v, {hx, hz}, m_baseY + y0, m_baseY + y1, color);
        m_mesh.setMaterial(mark, materialValue(m));
    }
    // Fläche mit abgerundeten Ecken (Eisbahn, Sandfläche), flaches Vieleck mit Kante
    void roundedSlab(float cx, float cz, float hx, float hz, float radius, float y0, float y1, glm::vec3 color,
                     Material m) {
        radius = std::min(radius, std::min(hx, hz) * 0.98f);
        Polyline outline;
        const glm::vec2 c[4] = {{hx - radius, hz - radius}, {-hx + radius, hz - radius}, {-hx + radius, -hz + radius},
                                {hx - radius, -hz + radius}};
        for (int k = 0; k < 4; ++k) {
            for (int i = 0; i <= 6; ++i) {
                const float a = kHalfPi * static_cast<float>(k) + kHalfPi * static_cast<float>(i) / 6.0f;
                outline.push_back(at(cx + c[k].x + std::cos(a) * radius, cz + c[k].y + std::sin(a) * radius));
            }
        }
        const size_t mark = m_mesh.vertices.size();
        appendPolygon(m_mesh, outline, m_baseY + y1, color);
        appendPolygonWalls(m_mesh, outline, m_baseY + y0, m_baseY + y1, color * 0.9f);
        m_mesh.setMaterial(mark, materialValue(m));
    }
    // Linie auf dem Boden (Spielfeld-Markierung)
    void line(float x0, float z0, float x1, float z1, float width, float y, glm::vec3 color) {
        const glm::vec2 a(x0, z0);
        const glm::vec2 b(x1, z1);
        const float len = glm::length(b - a);
        if (len < 1e-3f) {
            return;
        }
        const glm::vec2 d = (b - a) / len;
        const glm::vec2 wu = m_u * d.x + m_v * d.y;
        const glm::vec2 wv(-wu.y, wu.x);
        const glm::vec2 mid = (a + b) * 0.5f;
        const size_t mark = m_mesh.vertices.size();
        appendOrientedBox(m_mesh, at(mid.x, mid.y), wu, wv, {len * 0.5f + width * 0.5f, width * 0.5f}, m_baseY + y,
                          m_baseY + y + 0.012f, color);
        m_mesh.setMaterial(mark, materialValue(Material::Turf)); // Markierung: geräumt wie der Rasen
    }
    void circle(float x, float z, float r, float width, float y, glm::vec3 color, int seg = 24, float a0 = 0.0f,
                float a1 = glm::two_pi<float>()) {
        for (int i = 0; i < seg; ++i) {
            const float t0 = a0 + (a1 - a0) * static_cast<float>(i) / static_cast<float>(seg);
            const float t1 = a0 + (a1 - a0) * static_cast<float>(i + 1) / static_cast<float>(seg);
            line(x + std::cos(t0) * r, z + std::sin(t0) * r, x + std::cos(t1) * r, z + std::sin(t1) * r, width, y, color);
        }
    }

    // --- Bauteile aus dem Kit ---
    glm::mat4 frame(float x, float y, float z, float yaw, glm::vec3 scale) const {
        glm::mat4 basis(1.0f);
        basis[0] = glm::vec4(m_u.x, 0.0f, m_u.y, 0.0f);
        basis[1] = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
        basis[2] = glm::vec4(m_v.x, 0.0f, m_v.y, 0.0f);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), world(x, y, z)) * basis;
        m = glm::rotate(m, yaw, glm::vec3(0, 1, 0));
        return glm::scale(m, scale);
    }
    bool piece(const char* name, float x, float z, float yaw, glm::vec3 scale, int palette, float y = 0.0f) {
        if (!m_kit) {
            return false;
        }
        const int index = m_kit->pieceIndex(name);
        if (index < 0) {
            return false;
        }
        m_last = frame(x, y, z, yaw, scale);
        m_pieces.push_back({index, m_last, palette});
        return true;
    }
    bool piece(const char* name, float x, float z, float yaw, float scale, int palette, float y = 0.0f) {
        return piece(name, x, z, yaw, glm::vec3(scale), palette, y);
    }
    // Punkt im Rahmen des zuletzt gesetzten Bauteils (Kit-Koordinaten: x, oben, vorne = +z)
    glm::vec3 onLast(glm::vec3 local) const { return glm::vec3(m_last * glm::vec4(local, 1.0f)); }

    bool fits(const Rect& rect) const {
        if (rect.x0 < -L - 0.05f || rect.x1 > L + 0.05f || rect.z0 < -S - 0.05f || rect.z1 > S + 0.05f) {
            return false;
        }
        for (const Rect& r : m_used) {
            if (r.overlaps(rect)) {
                return false;
            }
        }
        return true;
    }

    // Teil mit Grundfläche (lokal min/max in x und z, vor der Drehung) an der ersten freien Stelle setzen.
    // Für die Grundfläche zählt yaw in 90°-Schritten.
    bool place(const char* name, glm::vec2 lo, glm::vec2 hi, float yaw, float scale, int palette,
               std::initializer_list<glm::vec2> candidates, glm::vec2* where = nullptr) {
        const int quarter = static_cast<int>(std::lround(yaw / kHalfPi)) & 3;
        for (glm::vec2 c : candidates) {
            const glm::vec2 a = lo * scale;
            const glm::vec2 b = hi * scale;
            glm::vec2 mn(1e9f);
            glm::vec2 mx(-1e9f);
            for (glm::vec2 p : {glm::vec2(a.x, a.y), glm::vec2(b.x, a.y), glm::vec2(a.x, b.y), glm::vec2(b.x, b.y)}) {
                glm::vec2 r = p;
                for (int q = 0; q < quarter; ++q) {
                    r = glm::vec2(r.y, -r.x); // Drehung um +90° um die Hochachse
                }
                mn = glm::min(mn, r);
                mx = glm::max(mx, r);
            }
            const Rect rect{c.x + mn.x, c.y + mn.y, c.x + mx.x, c.y + mx.y};
            if (!fits(rect)) {
                continue;
            }
            m_used.push_back(rect);
            piece(name, c.x, c.y, yaw, scale, palette);
            if (where) {
                *where = c;
            }
            return true;
        }
        return false;
    }
    void reserve(float x0, float z0, float x1, float z1) { m_used.push_back({x0, z0, x1, z1}); }

    void light(glm::vec3 worldPos, glm::vec3 color, float radius, float intensity, float glow) {
        m_lights.push_back({worldPos, color, radius, intensity, glow});
    }
    void lightAt(float x, float y, float z, glm::vec3 color, float radius, float intensity, float glow) {
        light(world(x, y, z), color, radius, intensity, glow);
    }

    // Straßenlaterne (Kit) mit Licht und Leuchtstern, an der ersten freien Stelle
    bool placeLamp(std::initializer_list<glm::vec2> candidates) {
        for (glm::vec2 c : candidates) {
            const Rect rect{c.x - 0.25f, c.y - 0.25f, c.x + 0.25f, c.y + 0.25f};
            if (!fits(rect)) {
                continue;
            }
            m_used.push_back(rect);
            if (piece("street_lamp", c.x, c.y, 0.0f, 0.85f, 0)) {
                light(onLast({0.0f, 3.72f, 0.0f}), kWarm, 9.0f, 14.0f, 2.0f);
            }
            return true;
        }
        return false;
    }

    // Lichterkette zwischen zwei Weltpunkten (kleine bunte Leuchtsterne, jede dritte Birne leuchtet)
    void fairyLights(glm::vec3 a, glm::vec3 b, int count, uint32_t seed, float sagDepth = 0.35f) {
        const glm::vec3 colors[] = {kWarm, glm::vec3(1.0f, 0.35f, 0.3f), glm::vec3(0.45f, 0.75f, 1.0f),
                                    glm::vec3(1.0f, 0.85f, 0.4f)};
        for (int i = 0; i <= count; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(count);
            glm::vec3 p = glm::mix(a, b, t);
            p.y -= sagDepth * std::sin(t * kPi);
            const glm::vec3 c = colors[(hashU(seed + static_cast<uint32_t>(i)) >> 3) % 4u];
            light(p, c, 3.0f, i % 3 == 0 ? 2.5f : 0.0f, 0.45f);
        }
    }

    // Bande aus 2-m-Feldern entlang einer Strecke (Felder passend gestreckt)
    void boards(float x0, float z0, float x1, float z1, float yaw, int palette) {
        const float len = std::hypot(x1 - x0, z1 - z0);
        const int n = std::max(1, static_cast<int>(std::round(len / 2.0f)));
        const float segLen = len / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
            piece("ga_board", x0 + (x1 - x0) * t, z0 + (z1 - z0) * t, yaw, glm::vec3(segLen / 2.0f, 1.0f, 1.0f), palette);
        }
    }

private:
    MeshData& m_mesh;
    std::vector<PiecePlacement>& m_pieces;
    const Kit* m_kit;
    float m_baseY;
    std::vector<AddonLight>& m_lights;
    glm::vec2 m_center;
    glm::vec2 m_u{1.0f, 0.0f};
    glm::vec2 m_v{0.0f, 1.0f};
    glm::mat4 m_last{1.0f};
    std::vector<Rect> m_used;
};

// Drehung, damit die Vorderseite eines Bauteils in Richtung (dx, dz) zeigt
float facing(float dx, float dz) { return std::atan2(dx, dz); }

const glm::vec3 kSand = hex("#cdb68c");
const glm::vec3 kGravel = hex("#a89c8e");
const glm::vec3 kIce = hex("#bfe0ee");
const glm::vec3 kTurf = hex("#4f7a45");
const glm::vec3 kLine = hex("#f4f2ec");

int variant(uint32_t seed, int offset = 0) { return gardenPalette(static_cast<int>(seed % 4u) + offset); }

// Grundflächen der Bauteile (lokal, x und z), passend zu garden_kit.py
const glm::vec2 kBenchLo{-0.9f, -0.35f}, kBenchHi{0.9f, 0.35f};
const glm::vec2 kStallLo{-1.7f, -1.3f}, kStallHi{1.7f, 1.6f};

// ---------------------------------------------------------------------------
// Spielplatz
// ---------------------------------------------------------------------------
void playground(Site& s, int level, uint32_t seed) {
    const int pal = variant(seed);
    const float L = s.L;
    const float S = s.S;
    s.roundedSlab(0.0f, 0.0f, L - 0.1f, S - 0.1f, 1.2f, 0.0f, 0.035f, kSand, Material::Gravel); // Fallschutz
    s.place("ga_swing", {-2.0f, -0.95f}, {2.0f, 0.95f}, 0.0f, 1.0f, pal,
            {{L - 2.05f, -S + 1.0f}, {-L + 2.05f, -S + 1.0f}, {L - 2.05f, S - 1.0f}});
    s.place("ga_sandbox", {-1.2f, -1.2f}, {1.2f, 1.2f}, 0.0f, 1.0f, pal,
            {{-L + 1.3f, S - 1.3f}, {L - 1.3f, S - 1.3f}, {-L + 1.3f, -S + 1.3f}, {0.0f, S - 1.3f}});
    s.place("ga_bench", kBenchLo, kBenchHi, kPi, 1.0f, pal,
            {{0.0f, S - 0.4f}, {L * 0.4f, S - 0.4f}, {-L * 0.4f, S - 0.4f}, {0.0f, -S + 0.4f}});
    if (level >= 2) { // Spielturm mit Rutsche nach +x
        s.place("ga_tower", {-1.3f, -1.15f}, {3.4f, 1.0f}, 0.0f, 1.0f, variant(seed, 1),
                {{-L + 1.35f, 0.0f}, {-L + 1.35f, S - 1.2f}, {-L + 1.35f, -S + 1.05f}, {-1.0f, 0.0f}, {-1.0f, S - 1.2f}});
    }
    if (level >= 3) { // Wippe, Federtiere, zweite Bank, Laterne
        s.place("ga_seesaw", {-1.65f, -0.3f}, {1.65f, 0.3f}, 0.0f, 1.0f, pal,
                {{0.0f, 0.0f}, {L - 1.8f, 0.4f}, {0.0f, -S + 0.6f}, {L - 1.8f, S - 0.5f}});
        s.place("ga_spring_rider", {-0.6f, -0.3f}, {0.6f, 0.3f}, 0.0f, 1.0f, variant(seed, 2),
                {{L - 0.7f, 0.2f}, {L - 0.7f, S - 0.6f}, {0.3f, S - 1.2f}, {-0.6f, -S + 0.5f}});
        s.place("ga_spring_rider", {-0.6f, -0.3f}, {0.6f, 0.3f}, 0.0f, 1.0f, variant(seed, 3),
                {{L - 0.7f, 1.0f}, {L - 0.7f, -0.6f}, {1.6f, S - 1.2f}, {0.8f, -S + 0.5f}});
        s.place("ga_bench", kBenchLo, kBenchHi, kHalfPi, 1.0f, pal,
                {{L - 0.4f, -0.4f}, {-L + 0.4f, 0.0f}, {L - 0.4f, S - 1.0f}});
        s.placeLamp({{-L + 0.35f, -S + 0.35f}, {L - 0.35f, S - 0.35f}, {-L + 0.35f, S - 0.35f}, {L - 0.35f, -S + 0.35f}});
    }
}

// ---------------------------------------------------------------------------
// Fußballplatz
// ---------------------------------------------------------------------------
void football(Site& s, int level, uint32_t seed) {
    const int pal = variant(seed);
    const float L = s.L;
    const float S = s.S;
    const bool stand = level >= 3 && S >= 7.2f; // Tribüne nur, wenn daneben genug Platz bleibt
    const float standDepth = stand ? 3.4f : 0.0f;
    const float margin = level >= 2 ? 1.0f : 0.5f;
    const float fl = L - margin;
    const float fs = S - margin - standDepth * 0.5f;
    const float fz = -standDepth * 0.5f;
    // geräumtes Kunstrasenfeld mit Kiesrand
    s.box(0.0f, fz, fl + 0.4f, fs + 0.4f, 0.0f, 0.03f, kGravel, Material::Gravel);
    s.box(0.0f, fz, fl, fs, 0.0f, 0.05f, kTurf, Material::Turf);
    const float y = 0.05f;
    const bool bigGoals = level >= 2 && fs >= 3.4f && fl >= 8.0f;
    const float lw = 0.08f;
    const float netDepth = bigGoals ? 1.6f : 1.0f; // Netz hinter der Torlinie muss aufs Feld passen
    const float lineX = fl - netDepth - 0.15f;
    if (level >= 2) {
        // Markierungen: Rand, Mittellinie, Mittelkreis, Strafräume, Torräume, Elfmeterpunkte
        const float bx = lineX;
        const float bz = fs - 0.25f;
        s.line(-bx, fz - bz, bx, fz - bz, lw, y, kLine);
        s.line(-bx, fz + bz, bx, fz + bz, lw, y, kLine);
        s.line(-bx, fz - bz, -bx, fz + bz, lw, y, kLine);
        s.line(bx, fz - bz, bx, fz + bz, lw, y, kLine);
        s.line(0.0f, fz - bz, 0.0f, fz + bz, lw, y, kLine);
        const float cr = std::min(1.8f, bz * 0.5f);
        s.circle(0.0f, fz, cr, lw, y, kLine);
        s.circle(0.0f, fz, 0.06f, 0.12f, y, kLine, 6);
        const float pd = std::min(3.2f, bx * 0.35f);
        const float pw = std::min(bz - 0.3f, bigGoals ? 3.6f : 2.6f);
        const float gd = pd * 0.4f;
        const float gw = pw * 0.55f;
        for (float side : {-1.0f, 1.0f}) {
            const float x0 = side * bx;
            const float x1 = side * (bx - pd);
            s.line(x0, fz - pw, x1, fz - pw, lw, y, kLine);
            s.line(x0, fz + pw, x1, fz + pw, lw, y, kLine);
            s.line(x1, fz - pw, x1, fz + pw, lw, y, kLine);
            const float g1 = side * (bx - gd);
            s.line(x0, fz - gw, g1, fz - gw, lw, y, kLine);
            s.line(x0, fz + gw, g1, fz + gw, lw, y, kLine);
            s.line(g1, fz - gw, g1, fz + gw, lw, y, kLine);
            const float spot = side * (bx - pd * 0.7f);
            s.circle(spot, fz, 0.06f, 0.12f, y, kLine, 6);
            // Bogen am Strafraum (nur der Teil außerhalb)
            const float arc = std::min(cr * 0.8f, 1.4f);
            const float c = std::acos(std::clamp((pd * 0.3f) / arc, -1.0f, 1.0f));
            const float mid = side < 0.0f ? 0.0f : kPi;
            s.circle(spot, fz, arc, lw, y, kLine, 10, mid - c, mid + c);
            for (float sz : {-1.0f, 1.0f}) { // Eckfahnen
                s.piece("ga_corner_flag", side * bx, fz + sz * bz, facing(-side, -sz), 1.0f, pal, y);
            }
        }
    }
    for (float side : {-1.0f, 1.0f}) { // Tore, Öffnung zum Feld
        const float gx = side * lineX;
        s.piece(bigGoals ? "ga_goal" : "ga_goal_small", gx, fz, facing(-side, 0.0f), 1.0f, pal, y);
    }
    if (level >= 2) { // Bande rundherum
        const float bx = fl + 0.35f;
        const float bz = fs + 0.35f;
        s.boards(-bx, fz - bz, bx, fz - bz, 0.0f, pal);
        s.boards(-bx, fz + bz, bx, fz + bz, kPi, pal);
        s.boards(-bx, fz - bz, -bx, fz + bz, kHalfPi, pal);
        s.boards(bx, fz - bz, bx, fz + bz, -kHalfPi, pal);
    }
    if (level >= 3) {
        if (stand) {
            s.piece("ga_stand", 0.0f, S - 2.6f, kPi, 1.0f, variant(seed, 1));
        } else { // Spielerbänke an der Längsseite (außerhalb der Bande, falls Platz)
            for (float x : {-2.2f, 2.2f}) {
                s.piece("ga_bench", x, std::min(S - 0.35f, fz + fs + 0.75f), kPi, 1.0f, pal);
            }
        }
        // Flutlicht an den vier Ecken, Strahler zum Feld
        for (float sx : {-1.0f, 1.0f}) {
            for (float sz : {-1.0f, 1.0f}) {
                const float x = sx * (fl + 0.6f);
                const float z = fz + sz * (fs + 0.6f);
                if (s.piece("ga_floodlight", x, z, facing(-sx * 0.7f, -sz), 0.85f, gardenPalette(5))) {
                    s.light(s.onLast({0.0f, 8.9f, 1.2f}), kCool, 24.0f, 30.0f, 3.4f);
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Wintergarten (Orangerie)
// ---------------------------------------------------------------------------
void winterGarden(Site& s, int level, uint32_t seed) {
    const int pal = gardenPalette(5);
    const float L = s.L;
    const float S = s.S;
    // Großer Wintergarten ab Stufe 2, wenn er passt (6.0 x 4.3 mit Stufen)
    const bool large = level >= 2 && L >= 3.1f && S >= 2.2f;
    const float hx = large ? 2.95f : 1.85f;
    const float back = large ? 1.95f : 1.4f;   // Rückseite (+z, weg von der Tür)
    const float front = large ? 2.5f : 2.0f;   // Vorderseite mit Stufen (-z)
    const float z = std::clamp((front - back) * 0.5f, -S + front, S - back);
    // Pflaster ums Haus und Kiesweg zur Tür
    s.box(0.0f, z + (back - front) * 0.5f + 0.15f, hx + 0.25f, (back + front) * 0.5f + 0.1f, 0.0f, 0.03f, kGravel,
          Material::Stone);
    // Bauteil: Tür in Blender vorne (-Y) = lokal +z  ->  um 180° gedreht zeigt sie nach -z
    s.piece(large ? "ga_orangery_l" : "ga_orangery_s", 0.0f, z, kPi, 1.0f, pal);
    s.reserve(-hx - 0.1f, z - front, hx + 0.1f, z + back);
    const float pathTop = z - front;
    if (pathTop > -S + 0.1f) {
        s.box(0.0f, (pathTop - S) * 0.5f, 0.6f, (pathTop + S) * 0.5f, 0.0f, 0.03f, kGravel, Material::Gravel);
    }
    if (level >= 2) {
        s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, variant(seed),
                {{-L + 1.0f, -S + 0.45f}, {-hx - 1.0f, -S + 0.45f}, {-L + 0.45f, z}});
    }
    if (level >= 3) { // Laternen am Weg, Tannen in den Ecken, zweite Bank
        const float zl = std::max(-S + 0.3f, pathTop - 0.3f);
        s.placeLamp({{-1.35f, zl}, {-1.35f, -S + 0.3f}, {-L + 0.3f, -S + 0.3f}});
        s.placeLamp({{1.35f, zl}, {1.35f, -S + 0.3f}, {L - 0.3f, -S + 0.3f}});
        s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, variant(seed),
                {{L - 1.0f, -S + 0.45f}, {hx + 1.0f, -S + 0.45f}, {L - 0.45f, z}});
        for (float x : {-L + 0.6f, L - 0.6f}) {
            s.place("tree_conifer", {-0.55f, -0.55f}, {0.55f, 0.55f}, 0.0f, 0.7f, pickNaturePalette(seed),
                    {{x, S - 0.6f}, {x, z}});
        }
    }
}

// ---------------------------------------------------------------------------
// Eisbahn
// ---------------------------------------------------------------------------
void iceRink(Site& s, int level, uint32_t seed) {
    const int pal = variant(seed);
    const float L = s.L;
    const float S = s.S;
    const float stallSpace = level >= 3 ? 2.8f : 0.0f;
    const float rl = L - 0.9f;
    const float rs = S - 0.9f - stallSpace * 0.5f;
    const float rz = -stallSpace * 0.5f;
    s.roundedSlab(0.0f, rz, rl, rs, 1.4f, 0.0f, 0.06f, kIce, Material::Ice);
    if (level == 1) { // zusammengeschobene Schneewälle am Rand
        uint32_t k = 0;
        auto mound = [&](float x, float z) {
            const float r = 0.45f + 0.2f * rand01(seed, k++);
            s.piece("ga_hill", x, z, rand01(seed, k++) * 6.0f, glm::vec3(r * 1.3f, 0.35f, r), 0);
        };
        for (float x = -rl + 0.6f; x <= rl - 0.6f; x += 0.7f) {
            mound(x, rz - rs - 0.35f);
            mound(x, rz + rs + 0.35f);
        }
        for (float z = rz - rs + 0.6f; z <= rz + rs - 0.6f; z += 0.7f) {
            mound(-rl - 0.35f, z);
            mound(rl + 0.35f, z);
        }
    } else { // Bande, Bänke, Schneemann
        const float bx = rl + 0.05f;
        const float bz = rs + 0.05f;
        const float c = 1.0f;
        s.boards(-bx + c, rz - bz, bx - c, rz - bz, 0.0f, pal);
        s.boards(-bx + c, rz + bz, bx - c, rz + bz, kPi, pal);
        s.boards(-bx, rz - bz + c, -bx, rz + bz - c, kHalfPi, pal);
        s.boards(bx, rz - bz + c, bx, rz + bz - c, -kHalfPi, pal);
        for (float sx : {-1.0f, 1.0f}) { // Ecken als schräge Felder
            for (float sz : {-1.0f, 1.0f}) {
                s.piece("ga_board", sx * (bx - c * 0.5f), rz + sz * (bz - c * 0.5f), facing(-sx, -sz),
                        glm::vec3(0.72f, 1.0f, 1.0f), pal);
            }
        }
        s.reserve(-L, rz - bz - 0.1f, L, rz + bz + 0.1f);
        s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, pal, {{-rl * 0.5f, -S + 0.4f}, {-L + 1.0f, -S + 0.4f}});
        s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, pal, {{rl * 0.5f, -S + 0.4f}, {L - 1.0f, -S + 0.4f}});
        s.piece("ga_snowman", rl - 1.1f, rz + rs - 1.1f, facing(-1.0f, -1.0f), 0.75f, pal, 0.06f);
    }
    if (level >= 3) { // Glühwein-Bude und Lichterketten über der Bahn
        glm::vec2 at;
        if (s.place("ga_stall", kStallLo, kStallHi, kPi, 1.0f, gardenPalette(0),
                    {{-L + 1.8f, S - 1.35f}, {0.0f, S - 1.35f}, {L - 1.8f, S - 1.35f}}, &at)) {
            s.lightAt(at.x, 1.4f, at.y - 2.0f, kWarm, 6.0f, 7.0f, 0.0f); // Schein aus der Bude auf den Schnee
        }
        const float bx = rl + 0.3f;
        const float bz = rs + 0.3f;
        const glm::vec2 corners[] = {{-bx, rz - bz}, {bx, rz - bz}, {bx, rz + bz}, {-bx, rz + bz}};
        glm::vec3 tops[4];
        for (int i = 0; i < 4; ++i) {
            s.piece("ga_pole", corners[i].x, corners[i].y, 0.0f, 1.0f, pal);
            tops[i] = s.world(corners[i].x, 3.05f, corners[i].y);
        }
        for (int i = 0; i < 4; ++i) {
            s.fairyLights(tops[i], tops[(i + 1) % 4], 16, seed + static_cast<uint32_t>(i) * 31u);
        }
        s.fairyLights(tops[0], tops[2], 20, seed + 7u, 0.7f);
        s.fairyLights(tops[1], tops[3], 20, seed + 9u, 0.7f);
    }
}

// ---------------------------------------------------------------------------
// Schneespaß
// ---------------------------------------------------------------------------
void snowFun(Site& s, int level, uint32_t seed) {
    const int pal = variant(seed);
    const float L = s.L;
    const float S = s.S;
    s.place("ga_snowman", {-0.65f, -0.65f}, {0.65f, 0.65f}, 0.0f, 1.0f, pal,
            {{-L + 0.9f, -S + 0.9f}, {L - 0.9f, -S + 0.9f}, {-L + 0.9f, S - 0.9f}});
    s.place("ga_sled", {-0.3f, -0.6f}, {0.3f, 0.95f}, 0.0f, 1.0f, pal,
            {{-L + 2.1f, -S + 1.0f}, {L - 2.0f, -S + 1.0f}, {0.0f, -S + 1.0f}});
    if (level >= 2) { // Rodelhügel mit Schlitten und kleinem Schneemann
        const float hx = std::min(3.2f, L - 0.3f);
        const float hz = std::min(2.4f, S - 0.3f);
        const float cx = L - hx - 0.1f;
        if (s.fits({cx - hx, -hz, cx + hx, hz})) {
            s.reserve(cx - hx, -hz, cx + hx, hz);
            s.piece("ga_hill", cx, 0.0f, 0.0f, glm::vec3(hx, 1.7f, hz), 0);
            s.piece("ga_sled", cx - hx * 0.5f, 0.3f, kHalfPi + 0.25f, 1.0f, variant(seed, 1), 0.85f);
        }
        s.place("ga_snowman", {-0.65f, -0.65f}, {0.65f, 0.65f}, 0.0f, 0.65f, variant(seed, 2),
                {{-L + 0.9f, S - 0.9f}, {0.0f, S - 0.7f}, {-L + 2.3f, -S + 0.7f}});
    }
    if (level >= 3) { // Iglu (Eingang nach -z) und Schneeburg
        glm::vec2 at;
        if (s.place("ga_igloo", {-1.5f, -1.5f}, {1.5f, 2.5f}, kPi, 1.0f, 0,
                    {{-L + 1.6f, 0.2f}, {-L + 1.6f, S - 1.6f}, {0.0f, S - 1.6f}}, &at)) {
            s.lightAt(at.x, 0.3f, at.y - 2.2f, kWarm, 3.0f, 3.0f, 0.0f); // warmer Schein vor dem Eingang
        }
        s.place("ga_snowfort", {-1.6f, -0.3f}, {1.8f, 0.6f}, kPi, 1.0f, pal,
                {{0.0f, S - 0.45f}, {-L + 1.7f, S - 0.45f}, {L - 1.8f, S - 0.45f}, {0.0f, -S + 0.6f}});
    }
}

// ---------------------------------------------------------------------------
// Gemüsegarten
// ---------------------------------------------------------------------------
void vegetable(Site& s, int level, uint32_t seed) {
    const int pal = variant(seed);
    const float L = s.L;
    const float S = s.S;
    const float pathZ = -S + 1.6f;
    s.box(0.0f, pathZ, L - 0.15f, 0.32f, 0.0f, 0.03f, kGravel, Material::Gravel);
    s.reserve(-L, pathZ - 0.3f, L, pathZ + 0.3f);
    const int beds = std::max(1, std::min(4, static_cast<int>((2.0f * L - 0.4f) / 1.9f)));
    for (int i = 0; i < beds; ++i) {
        const float x = -L + 1.0f + static_cast<float>(i) * 1.9f;
        s.place("ga_raised_bed", {-0.85f, -0.5f}, {0.85f, 0.5f}, 0.0f, 1.0f, pal, {{x, -S + 0.65f}});
    }
    s.place("ga_barrel", {-0.33f, -0.33f}, {0.33f, 0.33f}, 0.0f, 1.0f, pal, {{L - 0.4f, pathZ + 0.7f}, {L - 0.4f, S - 0.4f}});
    if (level >= 2) {
        s.place("ga_greenhouse", {-1.3f, -1.05f}, {1.3f, 1.0f}, kPi, 1.0f, gardenPalette(5),
                {{L - 1.4f, S - 1.1f}, {0.0f, S - 1.1f}, {-L + 1.4f, S - 1.1f}});
        for (int i = 0; i < beds; ++i) {
            const float x = -L + 1.0f + static_cast<float>(i) * 1.9f;
            s.place("ga_raised_bed", {-0.85f, -0.5f}, {0.85f, 0.5f}, 0.0f, 1.0f, pal, {{x, pathZ + 0.85f}});
        }
    }
    if (level >= 3) {
        s.place("ga_shed", {-1.25f, -0.95f}, {1.3f, 1.05f}, kPi, 1.0f, variant(seed, 2),
                {{-L + 1.3f, S - 1.0f}, {0.0f, S - 1.0f}, {L - 1.3f, S - 1.0f}});
        s.place("ga_scarecrow", {-0.65f, -0.2f}, {0.65f, 0.2f}, 0.0f, 1.0f, variant(seed, 1),
                {{0.0f, pathZ + 0.85f}, {-0.9f, S - 2.4f}, {0.0f, 0.0f}, {L - 0.8f, 0.0f}});
    }
}

// ---------------------------------------------------------------------------
// Pavillon
// ---------------------------------------------------------------------------
void pavilion(Site& s, int level, uint32_t seed) {
    const int pal = variant(seed);
    const float L = s.L;
    const float S = s.S;
    // Wegekreuz aus Kies, in Stufe 2 mit rundem Platz für den Pavillon
    const float cx = level >= 2 ? 0.0f : -L * 0.3f;
    s.box(0.0f, 0.0f, L, 0.5f, 0.0f, 0.03f, kGravel, Material::Gravel);
    s.box(cx, 0.0f, 0.5f, S, 0.0f, 0.03f, kGravel, Material::Gravel);
    const float scale = std::min(1.0f, (S - 0.15f) / 2.15f);
    if (level >= 2) {
        const float r = 2.15f * scale + 0.3f;
        s.roundedSlab(0.0f, 0.0f, r, r, r, 0.0f, 0.04f, kGravel, Material::Gravel);
        s.piece("ga_gazebo", 0.0f, 0.0f, kPi, scale, gardenPalette(4)); // Eingang nach -z
        s.reserve(-r, -r, r, r);
    }
    s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, pal,
            {{cx - 1.6f, -0.95f}, {-L + 1.0f, -0.95f}, {L - 1.0f, -0.95f}});
    s.place("ga_bench", kBenchLo, kBenchHi, kPi, 1.0f, pal, {{cx + 1.6f, 0.95f}, {L - 1.0f, 0.95f}, {-L + 1.0f, 0.95f}});
    s.placeLamp({{cx + 0.8f, -0.8f}, {-L + 0.35f, -0.8f}, {L - 0.35f, -0.8f}});
    if (level >= 3) { // zugefrorener Brunnen und mehr Laternen
        s.place("ga_fountain", {-1.45f, -1.45f}, {1.45f, 1.45f}, 0.0f, std::min(1.0f, (S - 0.1f) / 1.45f), 0,
                {{-L + 1.55f, 0.0f}, {L - 1.55f, 0.0f}, {-L + 1.55f, S - 1.5f}});
        s.placeLamp({{L - 0.35f, 0.8f}, {L - 0.35f, S - 0.35f}});
        s.placeLamp({{-L + 0.35f, S - 0.35f}, {-L + 0.35f, 0.8f}});
    }
}

// ---------------------------------------------------------------------------
// Weihnachtsmarkt
// ---------------------------------------------------------------------------
void market(Site& s, int level, uint32_t seed) {
    const float L = s.L;
    const float S = s.S;
    s.roundedSlab(0.0f, 0.0f, L - 0.1f, S - 0.1f, 0.8f, 0.0f, 0.03f, kGravel, Material::Slabs);
    // Großer Tannenbaum mit Kugeln, Stern und Lichterspirale
    const float tx = -L + std::min(2.3f, L * 0.5f);
    const float ts = 0.9f;
    s.piece("tree_fir", tx, 0.0f, 0.3f, ts, pickNaturePalette(seed));
    s.piece("ga_baubles", tx, 0.0f, 0.0f, ts, variant(seed));
    s.piece("ga_star", tx, 0.0f, 0.0f, 1.0f, gardenPalette(0), 7.0f * ts - 0.25f);
    s.lightAt(tx, 7.0f * ts + 0.25f, 0.0f, glm::vec3(1.0f, 0.88f, 0.5f), 6.0f, 6.0f, 2.4f);
    s.reserve(tx - 2.1f, -2.1f, tx + 2.1f, 2.1f);
    const glm::vec3 colors[] = {glm::vec3(1.0f, 0.3f, 0.25f), kWarm, glm::vec3(0.4f, 0.7f, 1.0f),
                                glm::vec3(1.0f, 0.85f, 0.3f)};
    for (int i = 0; i < 40; ++i) {
        const float h = 0.9f + static_cast<float>(i) * 0.14f;
        const float r = std::max(0.25f, (1.0f - h / (7.0f * ts)) * 2.05f * ts) + 0.1f;
        const float a = static_cast<float>(i) * 0.7f;
        s.lightAt(tx + std::cos(a) * r, h, std::sin(a) * r, colors[i % 4], 3.0f, i % 5 == 0 ? 3.0f : 0.0f, 0.5f);
    }
    // Buden zu beiden Seiten, Front zum Weg in der Mitte
    auto stall = [&](float x, bool north, int palette) {
        glm::vec2 at;
        const float z = north ? S - 1.35f : -S + 1.35f;
        if (s.place("ga_stall", kStallLo, kStallHi, north ? kPi : 0.0f, 1.0f, palette, {{x, z}}, &at)) {
            s.lightAt(at.x, 1.4f, at.y + (north ? -1.6f : 1.6f), kWarm, 5.0f, 6.0f, 0.0f);
        }
    };
    if (level >= 2) {
        stall(L - 1.8f, false, gardenPalette(0));
        stall(L - 1.8f, true, gardenPalette(2));
    }
    if (level >= 3) {
        stall(L - 5.3f, false, gardenPalette(1));
        stall(L - 5.3f, true, gardenPalette(3));
        // Lichterketten quer über den Weg zwischen Pfählen
        const float x0 = tx + 2.4f;
        const float x1 = L - 0.3f;
        const int poles = std::max(2, static_cast<int>((x1 - x0) / 3.0f) + 1);
        for (int i = 0; i < poles; ++i) {
            const float x = x0 + (x1 - x0) * static_cast<float>(i) / static_cast<float>(poles - 1);
            // Pfähle vor den Buden (am Wegrand), sonst ganz am Rand; nur wo nichts steht
            glm::vec3 top[2];
            bool ok = true;
            for (int k = 0; k < 2 && ok; ++k) {
                const float sign = k == 0 ? -1.0f : 1.0f;
                ok = false;
                for (float inset : {3.1f, 0.15f}) {
                    const float z = sign * (S - inset);
                    if (std::abs(z) > 0.5f && s.fits({x - 0.15f, z - 0.15f, x + 0.15f, z + 0.15f})) {
                        top[k] = s.world(x, 3.05f, z);
                        ok = true;
                        break;
                    }
                }
            }
            if (!ok) {
                continue;
            }
            for (int k = 0; k < 2; ++k) {
                const float sign = k == 0 ? -1.0f : 1.0f;
                for (float inset : {3.1f, 0.15f}) {
                    const float z = sign * (S - inset);
                    if (std::abs(z) > 0.5f && s.fits({x - 0.15f, z - 0.15f, x + 0.15f, z + 0.15f})) {
                        s.reserve(x - 0.15f, z - 0.15f, x + 0.15f, z + 0.15f);
                        s.piece("ga_pole", x, z, 0.0f, 1.0f, 0);
                        break;
                    }
                }
            }
            s.fairyLights(top[0], top[1], 16, seed + static_cast<uint32_t>(i) * 13u, 0.5f);
        }
    }
}


// ===========================================================================
// Höfe der öffentlichen Gebäude
// ===========================================================================
const glm::vec3 kAsphaltYard = hex("#55565b");
const glm::vec3 kRed = hex("#b3261e");
const glm::vec3 kWhite = hex("#ecebe6");
const glm::vec3 kBlue = hex("#1f4fa0");
const glm::vec3 kTyre = hex("#202024");
const glm::vec3 kWindshield = hex("#3b4a5a");
const glm::vec3 kSteel = hex("#9aa0a6");
const glm::vec3 kStoneGrey = hex("#8d8a86");

// Fahrzeug: along = längs zur langen Seite des Platzes; vorne bei +x (bzw. +z)
void vehicle(Site& s, float x, float z, bool along, float len, float wid, float h, glm::vec3 body, float cabinLen,
             float cabinH, glm::vec3 stripe, bool blueLight) {
    auto bx = [&](float lx, float lz, float hl, float hw, float y0, float y1, glm::vec3 c, Material m) {
        if (along) {
            s.box(x + lx, z + lz, hl, hw, y0, y1, c, m);
        } else {
            s.box(x + lz, z + lx, hw, hl, y0, y1, c, m);
        }
    };
    const float hl = len * 0.5f;
    const float hw = wid * 0.5f;
    for (float a : {-1.0f, 1.0f}) { // Räder
        for (float b : {-1.0f, 1.0f}) {
            bx(a * (hl - 0.8f), b * (hw - 0.15f), 0.38f, 0.16f, 0.0f, 0.72f, kTyre, Material::None);
        }
    }
    bx(-cabinLen * 0.5f, 0.0f, hl - cabinLen * 0.5f, hw, 0.35f, h, body, Material::Paint);           // Aufbau
    bx(hl - cabinLen * 0.5f, 0.0f, cabinLen * 0.5f, hw, 0.35f, cabinH, body, Material::Paint);        // Fahrerhaus
    bx(hl + 0.01f, 0.0f, 0.02f, hw - 0.15f, cabinH * 0.55f, cabinH - 0.12f, kWindshield, Material::Glass);
    bx(-cabinLen * 0.5f, 0.0f, hl - cabinLen * 0.5f + 0.01f, hw + 0.01f, h * 0.45f, h * 0.55f, stripe, Material::Paint);
    if (blueLight) {
        bx(hl - cabinLen * 0.5f, 0.0f, 0.15f, hw * 0.7f, cabinH, cabinH + 0.14f, hex("#3a7bff"), Material::Emissive);
    }
}
void fireTruck(Site& s, float x, float z, bool along, bool ladder) {
    // Löschfahrzeug aus dem Fahrzeug-Kit (wie im Straßenverkehr, Leiter ist schon dabei), auf 7,4 m verkleinert
    if (s.piece("truck_fire", x, z, along ? facing(1.0f, 0.0f) : facing(0.0f, -1.0f), 0.9f,
                vehiclePaletteIndex("Feuerwehr"), 0.03f)) {
        return;
    }
    vehicle(s, x, z, along, 7.4f, 2.4f, 2.7f, kRed, 2.0f, 2.9f, kWhite, true);
    if (ladder) { // Drehleiter auf dem Dach
        for (float b : {-0.45f, 0.45f}) {
            if (along) {
                s.box(x - 0.8f, z + b, 2.9f, 0.06f, 2.75f, 2.9f, kSteel, Material::Metal);
            } else {
                s.box(x + b, z - 0.8f, 0.06f, 2.9f, 2.75f, 2.9f, kSteel, Material::Metal);
            }
        }
        for (int i = 0; i < 10; ++i) {
            const float p = -3.5f + 0.6f * static_cast<float>(i);
            if (along) {
                s.box(x + p, z, 0.04f, 0.45f, 2.78f, 2.86f, kSteel, Material::Metal);
            } else {
                s.box(x, z + p, 0.45f, 0.04f, 2.78f, 2.86f, kSteel, Material::Metal);
            }
        }
    }
}
void parkingLines(Site& s, int count, float pitch, float x0, float zEdge, float depth) {
    for (int i = 0; i <= count; ++i) {
        const float x = x0 + pitch * static_cast<float>(i);
        s.line(x, zEdge, x, zEdge + depth, 0.12f, 0.035f, kLine);
    }
}

// --- Feuerwehr: Übungsplatz --------------------------------------------------
void fireTraining(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, kAsphaltYard, Material::Asphalt);
    s.line(-L + 0.4f, -S + 0.4f, L - 0.4f, -S + 0.4f, 0.15f, 0.035f, hex("#f2c230"));
    s.line(-L + 0.4f, S - 0.4f, L - 0.4f, S - 0.4f, 0.15f, 0.035f, hex("#f2c230"));
    // Hydranten und ausgerollte Schläuche
    for (int i = 0; i < 2; ++i) {
        const float x = -L + 1.0f + static_cast<float>(i) * 2.0f;
        s.box(x, -S + 1.0f, 0.18f, 0.18f, 0.0f, 0.75f, kRed, Material::Paint);
        s.box(x, -S + 1.0f, 0.26f, 0.08f, 0.45f, 0.55f, kRed, Material::Paint);
        s.line(x, -S + 1.2f, x + L * 0.8f, -S + 1.6f + static_cast<float>(i) * 0.5f, 0.12f, 0.05f, hex("#d9d4c7"));
    }
    s.reserve(-L, -S, -L + 4.0f, -S + 2.0f);
    // Übungsturm mit Fensteröffnungen und Leiter
    if (level >= 2) {
        const float tx = L - 2.2f;
        const float tz = 0.0f;
        const float h = level >= 3 ? 12.0f : 9.0f;
        s.box(tx, tz, 1.7f, 1.7f, 0.0f, h, hex("#8f8a84"), Material::Stone);
        s.box(tx, tz, 1.8f, 1.8f, h, h + 0.3f, kRed, Material::Paint);
        for (float y = 1.0f; y < h - 1.0f; y += 3.0f) {
            s.box(tx - 1.72f, tz, 0.03f, 0.55f, y, y + 1.4f, hex("#1d1d22"), Material::None);
            s.box(tx, tz - 1.72f, 0.55f, 0.03f, y, y + 1.4f, hex("#1d1d22"), Material::None);
        }
        for (float b : {-0.35f, 0.35f}) { // Steigleiter
            s.box(tx - 1.9f, tz + 1.0f + b, 0.04f, 0.04f, 0.0f, h, kSteel, Material::Metal);
        }
        for (float y = 0.3f; y < h; y += 0.4f) {
            s.box(tx - 1.9f, tz + 1.0f, 0.03f, 0.35f, y, y + 0.05f, kSteel, Material::Metal);
        }
        s.reserve(tx - 2.2f, tz - 2.0f, tx + 2.0f, tz + 2.0f);
    }
    // Übungsauto (ausgebrannt) und Flutlicht
    if (level >= 3) {
        vehicle(s, -L * 0.2f, S * 0.35f, true, 4.2f, 1.8f, 1.3f, hex("#3a3633"), 2.0f, 1.3f, hex("#2a2725"), false);
        s.reserve(-L * 0.2f - 2.3f, S * 0.35f - 1.1f, -L * 0.2f + 2.3f, S * 0.35f + 1.1f);
        if (s.piece("ga_floodlight", -L + 0.6f, S - 0.6f, facing(0.7f, -0.7f), 0.85f, gardenPalette(5))) {
            s.light(s.onLast({0.0f, 8.9f, 1.2f}), kCool, 22.0f, 26.0f, 3.0f);
        }
    }
    (void)seed;
}

// --- Feuerwehr: Fahrzeughof ---------------------------------------------------
void fireYard(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, kAsphaltYard, Material::Asphalt);
    const bool along = S < 4.5f || L > S * 1.4f;
    const int trucks = std::min(level, std::max(1, static_cast<int>((along ? S * 2.0f : L * 2.0f) / 3.4f)));
    for (int i = 0; i < trucks; ++i) {
        const float off = -((along ? S : L) - 1.7f) + 3.4f * static_cast<float>(i);
        fireTruck(s, along ? 0.0f : off, along ? off : 0.0f, along, i == 1 || level >= 3);
    }
    if (level >= 3) {
        s.placeLamp({{-L + 0.4f, S - 0.4f}, {L - 0.4f, S - 0.4f}});
        s.placeLamp({{L - 0.4f, -S + 0.4f}, {-L + 0.4f, -S + 0.4f}});
    }
    (void)seed;
}

// --- Krankenhaus: Hubschrauberlandeplatz ---------------------------------------
void helipad(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, kGravel, Material::Gravel);
    const float r = std::min(S, L) - 0.4f;
    s.roundedSlab(0.0f, 0.0f, r, r, r, 0.0f, 0.06f, hex("#4a4d52"), Material::Asphalt);
    s.circle(0.0f, 0.0f, r * 0.82f, 0.2f, 0.07f, kWhite, 28);
    s.line(-r * 0.3f, -r * 0.4f, -r * 0.3f, r * 0.4f, 0.28f, 0.07f, kWhite);
    s.line(r * 0.3f, -r * 0.4f, r * 0.3f, r * 0.4f, 0.28f, 0.07f, kWhite);
    s.line(-r * 0.3f, 0.0f, r * 0.3f, 0.0f, 0.28f, 0.07f, kWhite);
    if (level >= 2) { // Randbefeuerung und Windsack
        for (int i = 0; i < 12; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / 12.0f;
            s.box(std::cos(a) * r * 0.95f, std::sin(a) * r * 0.95f, 0.1f, 0.1f, 0.05f, 0.22f, hex("#7cff9a"),
                  Material::Emissive);
        }
        s.lightAt(0.0f, 0.8f, 0.0f, hex("#7cff9a"), r * 1.5f, 5.0f, 0.4f);
        const float wx = L - 0.5f, wz = S - 0.5f;
        s.box(wx, wz, 0.05f, 0.05f, 0.0f, 4.0f, kSteel, Material::Metal);
        s.box(wx - 0.5f, wz, 0.5f, 0.18f, 3.6f, 3.95f, hex("#ff7a1a"), Material::Fabric);
    }
    if (level >= 3) { // Rettungshubschrauber
        s.box(0.0f, 0.0f, 1.6f, 0.75f, 0.5f, 2.0f, hex("#f2f2ee"), Material::Paint);
        s.box(0.9f, 0.0f, 0.75f, 0.7f, 0.7f, 1.8f, kWindshield, Material::Glass);
        s.box(-1.6f, 0.0f, 0.06f, 0.78f, 1.0f, 1.5f, hex("#e0262a"), Material::Paint);
        s.box(-3.2f, 0.0f, 1.6f, 0.18f, 1.3f, 1.65f, hex("#f2f2ee"), Material::Paint);
        s.box(-4.6f, 0.0f, 0.3f, 0.05f, 1.3f, 2.4f, hex("#e0262a"), Material::Paint);
        s.box(0.0f, 0.0f, 0.12f, 0.12f, 2.0f, 2.35f, kSteel, Material::Metal);
        s.box(0.0f, 0.0f, 4.2f, 0.12f, 2.35f, 2.42f, kTyre, Material::Metal);
        s.box(0.0f, 0.0f, 0.12f, 4.2f, 2.35f, 2.42f, kTyre, Material::Metal);
        for (float b : {-0.7f, 0.7f}) {
            s.box(0.0f, b, 1.4f, 0.05f, 0.05f, 0.12f, kSteel, Material::Metal);
        }
    }
    (void)seed;
}

// --- Krankenhaus: Klinikpark -------------------------------------------------
void clinicPark(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    const int pal = variant(seed);
    s.box(0.0f, 0.0f, L, 0.7f, 0.0f, 0.03f, kGravel, Material::Gravel);
    s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, pal, {{-L * 0.5f, -1.2f}, {L * 0.5f, -1.2f}});
    s.place("ga_bench", kBenchLo, kBenchHi, kPi, 1.0f, pal, {{L * 0.5f, 1.2f}, {-L * 0.5f, 1.2f}});
    if (level >= 2) {
        s.place("ga_fountain", {-1.45f, -1.45f}, {1.45f, 1.45f}, 0.0f, std::min(1.0f, (S - 0.2f) / 1.45f), 0,
                {{0.0f, 0.0f}});
        s.placeLamp({{-L + 0.4f, -0.9f}, {L - 0.4f, 0.9f}});
        s.placeLamp({{L - 0.4f, -0.9f}, {-L + 0.4f, 0.9f}});
    }
    if (level >= 3) { // Krankenwagen an der Vorfahrt
        s.box(0.0f, -S + 1.4f, L, 1.4f, 0.0f, 0.035f, kAsphaltYard, Material::Asphalt);
        vehicle(s, -L * 0.45f, -S + 1.4f, true, 5.4f, 2.1f, 2.5f, kWhite, 1.8f, 2.2f, hex("#e0262a"), true);
        if (L > 6.5f) {
            vehicle(s, L * 0.45f, -S + 1.4f, true, 5.4f, 2.1f, 2.5f, kWhite, 1.8f, 2.2f, hex("#e0262a"), true);
        }
        for (float x : {-L * 0.75f, L * 0.1f, L * 0.75f}) {
            s.piece("tree_round", x, S - 1.2f, rand01(seed, 3u) * 6.28f, 0.7f, pickNaturePalette(seed + 3u));
        }
    }
}

// --- Schule: Schulhof ----------------------------------------------------------
void schoolyard(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    const int pal = variant(seed);
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, hex("#9b8f84"), Material::Asphalt);
    // Hüpfkästchen und Spielkreise
    const glm::vec3 chalk[3] = {hex("#f2c230"), hex("#6fb3e0"), hex("#e86a8a")};
    for (int i = 0; i < 6; ++i) {
        const float x = -L + 1.0f + static_cast<float>(i) * 0.7f;
        s.line(x, -0.35f, x, 0.35f, 0.06f, 0.035f, chalk[i % 3]);
    }
    s.line(-L + 1.0f, -0.35f, -L + 4.5f, -0.35f, 0.06f, 0.035f, chalk[0]);
    s.line(-L + 1.0f, 0.35f, -L + 4.5f, 0.35f, 0.06f, 0.035f, chalk[0]);
    s.circle(L * 0.4f, 0.0f, std::min(S - 0.6f, 2.0f), 0.08f, 0.035f, chalk[1], 20);
    s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, pal, {{-L + 1.2f, -S + 0.6f}, {0.0f, -S + 0.6f}});
    s.place("ga_bench", kBenchLo, kBenchHi, kPi, 1.0f, pal, {{L - 1.2f, S - 0.6f}, {0.0f, S - 0.6f}});
    if (level >= 2) { // Klettergerüst und Basketballkorb
        s.place("ga_tower", {-1.6f, -1.2f}, {1.6f, 1.2f}, 0.0f, 0.9f, pal, {{-L + 2.0f, S - 1.4f}, {0.0f, S - 1.4f}});
        const float bx = L - 0.4f;
        s.box(bx, 0.0f, 0.06f, 0.06f, 0.0f, 3.2f, kSteel, Material::Metal);
        s.box(bx - 0.1f, 0.0f, 0.04f, 0.55f, 2.8f, 3.6f, kWhite, Material::Paint);
        s.box(bx - 0.4f, 0.0f, 0.22f, 0.22f, 3.0f, 3.04f, hex("#e86a2a"), Material::Metal);
    }
    if (level >= 3) { // Fahrradständer unter einem Dach
        const float z = -S + 1.0f;
        s.box(L * 0.35f, z, 2.2f, 0.9f, 2.3f, 2.4f, hex("#6b7480"), Material::Metal);
        for (float x : {L * 0.35f - 2.1f, L * 0.35f + 2.1f}) {
            s.box(x, z, 0.05f, 0.05f, 0.0f, 2.3f, kSteel, Material::Metal);
        }
        for (int i = 0; i < 6; ++i) {
            s.box(L * 0.35f - 1.8f + 0.7f * static_cast<float>(i), z, 0.03f, 0.6f, 0.0f, 0.8f, chalk[i % 3],
                  Material::Paint);
        }
        s.placeLamp({{-L + 0.4f, 0.0f}, {L - 0.4f, -S + 0.4f}});
    }
}

// --- Schule: Sportplatz mit Laufbahn ------------------------------------------
void sportsTrack(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    const bool track = level >= 2 && S > 5.0f;
    if (track) {
        s.roundedSlab(0.0f, 0.0f, L - 0.1f, S - 0.1f, S - 0.1f, 0.0f, 0.04f, hex("#a5452e"), Material::None);
        for (int i = 1; i <= 2; ++i) {
            const float in = 0.8f * static_cast<float>(i);
            s.line(-L + S, -S + in, L - S, -S + in, 0.06f, 0.045f, kLine);
            s.line(-L + S, S - in, L - S, S - in, 0.06f, 0.045f, kLine);
        }
    }
    const float fl = track ? L - S * 0.9f : L - 0.3f;
    const float fs = track ? S - 1.9f : S - 0.3f;
    s.box(0.0f, 0.0f, fl, fs, 0.0f, 0.05f, kTurf, Material::Turf);
    s.line(0.0f, -fs + 0.2f, 0.0f, fs - 0.2f, 0.1f, 0.055f, kLine);
    s.circle(0.0f, 0.0f, std::min(fs * 0.5f, 2.5f), 0.1f, 0.055f, kLine, 20);
    for (float sx : {-1.0f, 1.0f}) {
        s.piece("ga_goal_small", sx * (fl - 0.4f), 0.0f, facing(-sx, 0.0f), 0.9f, gardenPalette(5));
    }
    if (level >= 3) {
        for (float sx : {-1.0f, 1.0f}) {
            if (s.piece("ga_floodlight", sx * (L - 0.3f), S - 0.3f, facing(-sx * 0.7f, -0.7f), 0.85f, gardenPalette(5))) {
                s.light(s.onLast({0.0f, 8.9f, 1.2f}), kCool, 24.0f, 28.0f, 3.2f);
            }
        }
    }
    (void)seed;
}

// --- Polizei: Parkplatz mit Streifenwagen -------------------------------------
void policeParking(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, kAsphaltYard, Material::Asphalt);
    const int spots = std::max(1, static_cast<int>((2.0f * L - 0.6f) / 2.8f));
    const float x0 = -L + 0.3f;
    parkingLines(s, spots, 2.8f, x0, -S + 0.3f, std::min(5.0f, S * 2.0f - 0.6f));
    const int cars = std::min(spots, level == 1 ? 2 : (level == 2 ? 4 : spots));
    const glm::vec3 livery = (seed % 2 == 0) ? kBlue : hex("#2e8b57");
    const int policePal = vehiclePaletteIndex("Polizei");
    for (int i = 0; i < cars; ++i) {
        const float x = x0 + 2.8f * (static_cast<float>(i) + 0.5f);
        // Modelle aus dem Fahrzeug-Kit (rückwärts eingeparkt, Front zur Fahrgasse), sonst einfache Kästen
        if (level >= 2 && i == 1) { // Mannschaftswagen
            if (!s.piece("van_minibus", x, -S + 2.85f, facing(0.0f, 1.0f), 1.0f, policePal, 0.03f)) {
                vehicle(s, x, -S + 3.0f, false, 5.2f, 2.0f, 2.3f, kWhite, 1.5f, 2.1f, livery, true);
            }
        } else if (!s.piece("car_police", x, -S + 2.75f, facing(0.0f, 1.0f), 1.0f, policePal, 0.03f)) {
            vehicle(s, x, -S + 2.6f, false, 4.4f, 1.8f, 1.25f, kWhite, 2.2f, 1.6f, livery, true);
        }
    }
    if (level >= 3) { // Schranke und Laternen
        s.box(L - 0.4f, S - 0.6f, 0.15f, 0.15f, 0.0f, 1.0f, hex("#e8e4d8"), Material::Paint);
        s.box(L - 2.2f, S - 0.6f, 1.8f, 0.05f, 0.9f, 1.0f, kRed, Material::Paint);
        s.placeLamp({{-L + 0.4f, S - 0.4f}, {0.0f, S - 0.4f}});
    }
}

// --- Polizei: Hundestaffel ----------------------------------------------------
void kennel(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, kSand, Material::Gravel);
    // Zaun rundherum
    const glm::vec3 fence = hex("#6f7378");
    for (float sz : {-1.0f, 1.0f}) {
        s.box(0.0f, sz * (S - 0.1f), L - 0.1f, 0.03f, 1.15f, 1.2f, fence, Material::Metal);
    }
    for (float sx : {-1.0f, 1.0f}) {
        s.box(sx * (L - 0.1f), 0.0f, 0.03f, S - 0.1f, 1.15f, 1.2f, fence, Material::Metal);
    }
    for (float x = -L + 0.1f; x <= L; x += 1.5f) {
        for (float sz : {-1.0f, 1.0f}) {
            s.box(x, sz * (S - 0.1f), 0.04f, 0.04f, 0.0f, 1.2f, fence, Material::Metal);
        }
    }
    // Hundehütten
    const int huts = level + 1;
    for (int i = 0; i < huts; ++i) {
        const float x = -L + 1.2f + 1.6f * static_cast<float>(i);
        if (x > L - 1.0f) {
            break;
        }
        s.box(x, S - 1.1f, 0.5f, 0.55f, 0.0f, 0.8f, hex("#8a5a3a"), Material::Wood);
        s.box(x, S - 1.1f, 0.6f, 0.65f, 0.8f, 0.95f, hex("#4f3a2e"), Material::Wood);
    }
    if (level >= 2) { // Hürden und Wippe für die Ausbildung
        for (int i = 0; i < 3; ++i) {
            const float x = -L * 0.4f + static_cast<float>(i) * 1.8f;
            s.box(x, -S * 0.3f, 0.04f, 0.6f, 0.45f, 0.55f, hex("#f2c230"), Material::Paint);
            s.box(x, -S * 0.3f - 0.6f, 0.04f, 0.04f, 0.0f, 0.6f, kWhite, Material::Paint);
            s.box(x, -S * 0.3f + 0.6f, 0.04f, 0.04f, 0.0f, 0.6f, kWhite, Material::Paint);
        }
    }
    if (level >= 3) {
        s.placeLamp({{L - 0.5f, -S + 0.5f}, {-L + 0.5f, -S + 0.5f}});
    }
    (void)seed;
}

// --- Rathaus: Rathausplatz -----------------------------------------------------
void townSquare(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    const int pal = variant(seed);
    s.roundedSlab(0.0f, 0.0f, L - 0.1f, S - 0.1f, 0.6f, 0.0f, 0.04f, hex("#9a948c"), Material::Cobble);
    s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, pal, {{-L + 1.2f, -S + 0.7f}, {L - 1.2f, -S + 0.7f}});
    s.place("ga_bench", kBenchLo, kBenchHi, kPi, 1.0f, pal, {{L - 1.2f, S - 0.7f}, {-L + 1.2f, S - 0.7f}});
    if (level >= 2) {
        s.place("ga_fountain", {-1.45f, -1.45f}, {1.45f, 1.45f}, 0.0f, std::min(1.2f, (S - 0.3f) / 1.45f), 0,
                {{0.0f, 0.0f}});
        s.placeLamp({{-L + 0.4f, 0.0f}, {-L + 0.4f, S - 0.4f}});
        s.placeLamp({{L - 0.4f, 0.0f}, {L - 0.4f, -S + 0.4f}});
    }
    if (level >= 3) { // Stadtbaum mit Lichtern und Fahnen
        const float tx = -L * 0.6f;
        s.piece("tree_fir", tx, 0.0f, 0.3f, 0.9f, pickNaturePalette(seed));
        s.piece("ga_star", tx, 0.0f, 0.0f, 1.0f, gardenPalette(0), 6.05f);
        s.lightAt(tx, 6.5f, 0.0f, glm::vec3(1.0f, 0.88f, 0.5f), 6.0f, 6.0f, 2.4f);
        const glm::vec3 flags[3] = {hex("#c8102e"), hex("#f2c230"), kBlue};
        for (int i = 0; i < 3; ++i) {
            const float x = L * 0.4f + static_cast<float>(i) * 1.2f;
            s.box(x, S - 0.5f, 0.04f, 0.04f, 0.0f, 5.5f, kSteel, Material::Metal);
            s.box(x + 0.45f, S - 0.5f, 0.42f, 0.02f, 4.5f, 5.4f, flags[i], Material::Fabric);
        }
    }
}

// --- Kirche: Friedhof ----------------------------------------------------------
void cemetery(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, hex("#6f7f5c"), Material::Grass);
    s.box(0.0f, 0.0f, L, 0.45f, 0.0f, 0.045f, kGravel, Material::Gravel); // Mittelweg
    const int rows = std::max(1, static_cast<int>((S - 0.8f) / 1.6f));
    const int cols = std::max(1, static_cast<int>((2.0f * L - 1.0f) / 1.3f));
    const int maxCols = level == 1 ? std::min(cols, 6) : cols;
    for (int r = 0; r < rows; ++r) {
        for (float side : {-1.0f, 1.0f}) {
            const float z = side * (0.9f + 1.6f * static_cast<float>(r));
            if (std::abs(z) > S - 0.4f) {
                continue;
            }
            for (int c = 0; c < maxCols; ++c) {
                const float x = -L + 0.8f + 1.3f * static_cast<float>(c);
                const uint32_t h = static_cast<uint32_t>(r * 131 + c * 17) + seed;
                if (h % 5u == 0u) {
                    // Kreuz
                    s.box(x, z, 0.05f, 0.05f, 0.0f, 1.0f, kStoneGrey, Material::Stone);
                    s.box(x, z, 0.25f, 0.05f, 0.65f, 0.75f, kStoneGrey, Material::Stone);
                } else {
                    s.box(x, z, 0.3f, 0.08f, 0.0f, 0.6f + 0.2f * static_cast<float>(h % 3u), kStoneGrey, Material::Stone);
                }
                s.box(x, z + side * 0.55f, 0.32f, 0.45f, 0.0f, 0.08f, hex("#5d6b4c"), Material::Hedge); // Grabbeet
            }
        }
    }
    if (level >= 2) { // Hecke rundherum
        for (float sz : {-1.0f, 1.0f}) {
            s.box(0.0f, sz * (S - 0.2f), L, 0.2f, 0.0f, 0.9f, hex("#3f5a36"), Material::Hedge);
        }
    }
    if (level >= 3) { // Kapelle und Laternen
        const float cx = L - 1.8f;
        s.box(cx, 0.0f, 1.4f, 1.1f, 0.0f, 2.6f, hex("#d8d1c3"), Material::Plaster);
        s.box(cx, 0.0f, 1.55f, 1.25f, 2.6f, 2.75f, hex("#5a4a44"), Material::RoofTiles);
        s.box(cx, 0.0f, 0.04f, 0.04f, 2.75f, 3.9f, hex("#d9b04a"), Material::Metal);
        s.box(cx, 0.0f, 0.3f, 0.04f, 3.4f, 3.5f, hex("#d9b04a"), Material::Metal);
        s.placeLamp({{-L + 0.4f, 0.7f}, {0.0f, 0.7f}});
    }
}

// --- Bibliothek: Lesegarten ----------------------------------------------------
void readingGarden(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    const int pal = variant(seed);
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, hex("#6f8a5c"), Material::Grass);
    s.box(0.0f, 0.0f, L, 0.55f, 0.0f, 0.045f, kGravel, Material::Gravel);
    s.box(0.0f, 0.0f, 0.55f, S, 0.0f, 0.045f, kGravel, Material::Gravel);
    s.place("ga_bench", kBenchLo, kBenchHi, 0.0f, 1.0f, pal, {{-L * 0.5f, -1.0f}, {L * 0.5f, -1.0f}});
    s.place("ga_bench", kBenchLo, kBenchHi, kPi, 1.0f, pal, {{L * 0.5f, 1.0f}, {-L * 0.5f, 1.0f}});
    if (level >= 2) {
        for (float sx : {-1.0f, 1.0f}) {
            for (float sz : {-1.0f, 1.0f}) {
                s.box(sx * L * 0.55f, sz * S * 0.6f, L * 0.3f, 0.25f, 0.0f, 0.8f, hex("#3f5a36"), Material::Hedge);
            }
        }
        // Bücherschrank (offener Bücherschrank)
        s.box(-L + 0.6f, S - 0.8f, 0.4f, 0.3f, 0.0f, 1.9f, hex("#7a4f32"), Material::Wood);
        s.box(-L + 0.6f, S - 1.11f, 0.32f, 0.02f, 0.3f, 1.7f, hex("#c7d9e6"), Material::Glass);
    }
    if (level >= 3) {
        s.place("ga_gazebo", {-2.2f, -2.2f}, {2.2f, 2.2f}, kPi, std::min(1.0f, (S - 0.3f) / 2.2f), gardenPalette(4),
                {{L * 0.55f, S * 0.45f}, {-L * 0.55f, -S * 0.45f}});
        s.placeLamp({{-0.8f, -0.8f}, {0.8f, 0.8f}});
        s.placeLamp({{L - 0.4f, -S + 0.4f}, {-L + 0.4f, -S + 0.4f}});
    }
}

// --- Museum: Skulpturengarten --------------------------------------------------
void sculptures(Site& s, int level, uint32_t seed) {
    const float L = s.L, S = s.S;
    s.box(0.0f, 0.0f, L, S, 0.0f, 0.03f, hex("#b9b1a5"), Material::Gravel);
    const int count = level == 1 ? 3 : (level == 2 ? 5 : 7);
    const glm::vec3 bronze = hex("#8a6a3a");
    for (int i = 0; i < count; ++i) {
        const float x = -L + (2.0f * L) * (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
        const float z = (i % 2 == 0 ? -1.0f : 1.0f) * S * 0.45f;
        s.box(x, z, 0.45f, 0.45f, 0.0f, 0.9f, hex("#e4ded3"), Material::Stone); // Sockel
        const uint32_t h = hashU(seed + static_cast<uint32_t>(i) * 77u) % 3u;
        if (h == 0u) { // Stele
            s.box(x, z, 0.15f, 0.15f, 0.9f, 2.6f, bronze, Material::Metal);
        } else if (h == 1u) { // Würfel übereinander, verdreht wirkend
            s.box(x, z, 0.3f, 0.3f, 0.9f, 1.5f, bronze, Material::Metal);
            s.box(x + 0.1f, z - 0.05f, 0.2f, 0.25f, 1.5f, 2.0f, bronze * 1.2f, Material::Metal);
        } else { // Bogen
            s.box(x - 0.3f, z, 0.08f, 0.12f, 0.9f, 2.0f, bronze, Material::Metal);
            s.box(x + 0.3f, z, 0.08f, 0.12f, 0.9f, 2.0f, bronze, Material::Metal);
            s.box(x, z, 0.38f, 0.12f, 2.0f, 2.15f, bronze, Material::Metal);
        }
        if (level >= 3) {
            s.lightAt(x, 0.3f, z - 0.9f, kWarm, 3.5f, 4.0f, 0.0f);
        }
    }
    if (level >= 2) {
        s.box(0.0f, 0.0f, L, 0.5f, 0.0f, 0.045f, hex("#d9d3c7"), Material::Slabs);
    }
    if (level >= 3) {
        // große Plastik in der Mitte
        s.box(0.0f, 0.0f, 0.8f, 0.8f, 0.0f, 0.4f, hex("#e4ded3"), Material::Stone);
        s.box(0.0f, 0.0f, 0.25f, 0.25f, 0.4f, 4.0f, hex("#c43c2c"), Material::Paint);
        s.box(0.3f, 0.0f, 0.7f, 0.12f, 3.0f, 3.25f, hex("#c43c2c"), Material::Paint);
        s.placeLamp({{-L + 0.4f, 0.0f}, {L - 0.4f, 0.0f}});
    }
}
} // namespace

uint8_t addonTierFor(BuildingType type) {
    switch (type) {
    case BuildingType::Hut:
    case BuildingType::House:
    case BuildingType::RowHouse: return TierSmall;
    case BuildingType::Villa:
    case BuildingType::Mansion: return TierFine;
    default: return TierBig;
    }
}

const AddonInfo& addonInfo(AddonKind kind) {
    static const AddonInfo kInfos[kAddonKinds] = {
        {"Spielplatz", {"Sandkasten und Schaukel", "Kletterturm mit Rutsche", "Wippe, Federtiere, Bank und Laterne"},
         6.0f, 5.0f, TierSmall | TierFine | TierBig, 8},
        {"Fußballplatz", {"Bolzplatz mit kleinen Toren", "Linien, Eckfahnen, Bande", "Flutlicht und Tribüne"},
         14.0f, 8.0f, TierBig, 8},
        {"Wintergarten", {"Orangerie mit Kübelpflanzen", "Großer Wintergarten mit Palme", "Laternen, Bänke, Tannen"}, 5.0f,
         4.5f, TierSmall | TierFine},
        {"Eisbahn", {"Eisfläche mit Schneewällen", "Bande, Bänke, Schneemann", "Glühwein-Bude und Lichterketten"},
         9.0f, 6.0f, TierFine | TierBig, 40},
        {"Schneespaß", {"Schneemann", "Rodelhügel mit Schlitten", "Iglu und Schneeburg"}, 5.0f, 5.0f,
         TierSmall | TierBig},
        {"Gemüsegarten", {"Hochbeete", "Gewächshaus", "Schuppen, Regentonne, Vogelscheuche"}, 6.0f, 4.5f,
         TierSmall | TierFine},
        {"Pavillon", {"Kieswege, Bänke, Laterne", "Pavillon mit Kupferdach", "Zugefrorener Brunnen"}, 7.0f, 5.0f,
         TierFine | TierBig, 420},
        {"Weihnachtsmarkt", {"Großer Tannenbaum mit Lichtern", "Zwei Marktbuden", "Mehr Buden und Lichterketten"},
         8.0f, 5.5f, TierBig | TierFine, 96},
        // Höfe öffentlicher Gebäude: Bits 2 Feuerwehr, 4 Krankenhaus, 8 Schule, 16 Polizei, 32 Rathaus,
        // 64 Kirche, 128 Bibliothek, 256 Museum
        {"Übungsplatz", {"Hydranten und Schläuche", "Übungsturm mit Leiter", "Übungsauto und Flutlicht"}, 7.0f, 5.0f, 0, 2},
        {"Fahrzeughof", {"Löschfahrzeug", "Zweites Fahrzeug mit Drehleiter", "Drei Fahrzeuge und Laternen"}, 8.0f, 5.0f, 0, 2},
        {"Hubschrauberlandeplatz", {"Landefläche mit H", "Randbefeuerung und Windsack", "Rettungshubschrauber"}, 10.0f, 10.0f, 0, 4},
        {"Klinikpark", {"Wege und Bänke", "Brunnen und Laternen", "Krankenwagen-Vorfahrt und Bäume"}, 8.0f, 6.0f, 0, 4},
        {"Schulhof", {"Hüpfkästchen und Bänke", "Klettergerüst und Basketballkorb", "Fahrradständer mit Dach"}, 8.0f, 5.0f, 0, 8},
        {"Sportplatz", {"Spielfeld mit Toren", "Laufbahn rundherum", "Flutlicht"}, 16.0f, 10.0f, 0, 8},
        {"Polizeiparkplatz", {"Zwei Streifenwagen", "Mannschaftswagen und mehr Autos", "Voll belegt, Schranke, Laternen"}, 7.0f, 5.5f, 0, 16},
        {"Hundestaffel", {"Auslauf mit Hundehütten", "Hürden zum Üben", "Mehr Hütten und Laternen"}, 7.0f, 5.0f, 0, 16},
        {"Rathausplatz", {"Pflaster und Bänke", "Brunnen und Laternen", "Stadtbaum mit Stern und Fahnen"}, 8.0f, 6.0f, 0, 32},
        {"Friedhof", {"Grabreihen", "Hecke rundherum", "Kapelle und Laternen"}, 8.0f, 6.0f, 0, 64},
        {"Lesegarten", {"Kieswege und Bänke", "Hecken und Bücherschrank", "Pavillon und Laternen"}, 7.0f, 5.0f, 0, 128},
        {"Skulpturengarten", {"Drei Skulpturen", "Fünf Skulpturen und Weg", "Große Plastik und Beleuchtung"}, 7.0f, 5.0f, 0, 256},
    };
    return kInfos[std::min(static_cast<int>(kind), kAddonKinds - 1)];
}

std::vector<AddonKind> addonChoices(const LotLayout::GardenSlot& slot, uint8_t tier, uint32_t seed) {
    const float longSide = 2.0f * std::max(slot.halfSize.x, slot.halfSize.y);
    const float shortSide = 2.0f * std::min(slot.halfSize.x, slot.halfSize.y);
    std::vector<AddonKind> fitting;
    for (int k = 0; k < kAddonKinds; ++k) {
        const AddonInfo& info = addonInfo(static_cast<AddonKind>(k));
        if ((info.tiers & tier) != 0 && longSide >= info.minLong && shortSide >= info.minShort) {
            fitting.push_back(static_cast<AddonKind>(k));
        }
    }
    // feste Zufallsreihenfolge je Bauplatz
    for (size_t i = fitting.size(); i > 1; --i) {
        const size_t j = hashU(seed * 977u + static_cast<uint32_t>(i)) % i;
        std::swap(fitting[i - 1], fitting[j]);
    }
    if (fitting.size() > 3) {
        fitting.resize(3);
    }
    return fitting;
}


std::vector<AddonKind> civicAddonChoices(const LotLayout::GardenSlot& slot, CivicType civic) {
    const float longSide = 2.0f * std::max(slot.halfSize.x, slot.halfSize.y);
    const float shortSide = 2.0f * std::min(slot.halfSize.x, slot.halfSize.y);
    const uint16_t bit = static_cast<uint16_t>(1u << static_cast<unsigned>(civic));
    std::vector<AddonKind> fitting;
    // eigene Anbauten des Gebäudetyps zuerst, dann passende allgemeine (Pavillon, Markt ...)
    for (int pass = 0; pass < 2; ++pass) {
        for (int k = 0; k < kAddonKinds; ++k) {
            const AddonInfo& info = addonInfo(static_cast<AddonKind>(k));
            const bool own = info.tiers == 0;
            if ((pass == 0) != own || (info.civic & bit) == 0) {
                continue;
            }
            if (longSide >= info.minLong && shortSide >= info.minShort) {
                fitting.push_back(static_cast<AddonKind>(k));
            }
        }
    }
    if (fitting.size() > 4) {
        fitting.resize(4);
    }
    return fitting;
}
void buildAddon(MeshData& mesh, std::vector<PiecePlacement>& pieces, const Kit* kit,
                const LotLayout::GardenSlot& slot, AddonKind kind, int level, float baseY, uint32_t seed,
                std::vector<AddonLight>& lights) {
    Site site(mesh, pieces, kit, slot, baseY, lights);
    level = std::clamp(level, 1, kAddonMaxLevel);
    switch (kind) {
    case AddonKind::Playground: playground(site, level, seed); break;
    case AddonKind::Football: football(site, level, seed); break;
    case AddonKind::WinterGarden: winterGarden(site, level, seed); break;
    case AddonKind::IceRink: iceRink(site, level, seed); break;
    case AddonKind::SnowFun: snowFun(site, level, seed); break;
    case AddonKind::Vegetable: vegetable(site, level, seed); break;
    case AddonKind::Pavilion: pavilion(site, level, seed); break;
    case AddonKind::Market: market(site, level, seed); break;
    case AddonKind::FireTraining: fireTraining(site, level, seed); break;
    case AddonKind::FireYard: fireYard(site, level, seed); break;
    case AddonKind::Helipad: helipad(site, level, seed); break;
    case AddonKind::ClinicPark: clinicPark(site, level, seed); break;
    case AddonKind::Schoolyard: schoolyard(site, level, seed); break;
    case AddonKind::SportsTrack: sportsTrack(site, level, seed); break;
    case AddonKind::PoliceParking: policeParking(site, level, seed); break;
    case AddonKind::Kennel: kennel(site, level, seed); break;
    case AddonKind::TownSquare: townSquare(site, level, seed); break;
    case AddonKind::Cemetery: cemetery(site, level, seed); break;
    case AddonKind::ReadingGarden: readingGarden(site, level, seed); break;
    case AddonKind::Sculptures: sculptures(site, level, seed); break;
    default: break;
    }
}

} // namespace tt
