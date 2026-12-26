#include <cstdio>
#include "city/HouseBuilder.h"

#include "geometry/Polygon.h"
#include "geometry/Skeleton.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>

namespace tt {

namespace {

uint32_t hash32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

float rand01(uint32_t seed, uint32_t a, uint32_t b = 0, uint32_t c = 0) {
    return static_cast<float>(hash32(seed * 73856093u ^ a * 19349663u ^ b * 83492791u ^ c * 2654435761u) & 0xFFFF) /
           65535.0f;
}

// ---------------------------------------------------------------------------
// Rezept: was dieses eine Haus aus seinem Stil-Satz "erwürfelt"
// ---------------------------------------------------------------------------
struct Recipe {
    RoofKind roof = RoofKind::GableEaves;
    bool eavesToStreet = false; // First immer parallel zur Straße, auch bei tiefen Häusern
    bool stepped = false;
    float floorH = 3.0f;
    bool arched = false;
    bool smallTop = false;
    bool paired = false;
    bool balconies = false;
    bool bay = false;
    float bayX = 0.0f;
    bool dormers = false;
    int tower = 0; // -1 linke vordere Ecke, +1 rechte, 0 keiner
    bool timber = false;
    bool quoins = false;
};

Recipe makeRecipe(const HouseStyle& s, const HouseSpec& spec) {
    const uint32_t seed = spec.seed;
    uint32_t k = 100;
    auto roll = [&](float chance) { return rand01(seed, k++) < chance; };
    // Flügel eines geformten Hauses würfeln wie das ursprüngliche Haus (gleiche Reihenfolge der Würfe)
    const bool wing = spec.recipeHalf.x > 0.0f;
    const float hx = wing ? spec.recipeHalf.x : spec.halfSize.x;
    const std::array<bool, 4>& attached = wing ? spec.recipeAttached : spec.attached;
    const int floors = std::max(1, wing && spec.recipeFloors > 0 ? spec.recipeFloors : spec.floors);

    Recipe r;
    r.roof = s.roofs.empty() ? RoofKind::GableEaves
                             : s.roofs[hash32(seed * 31u + 7u) % static_cast<uint32_t>(s.roofs.size())];
    // Breite Häuser bekommen meist die Traufe zur Straße statt eines riesigen Giebels
    if (r.roof == RoofKind::GableFront && 2.0f * hx > 9.5f && roll(0.75f)) {
        r.roof = RoofKind::GableEaves;
        r.eavesToStreet = true;
    }
    r.stepped = r.roof == RoofKind::GableFront && roll(s.steppedGableChance);
    r.floorH = s.floorHeight * (1.0f + (rand01(seed, k++) * 2.0f - 1.0f) * s.floorHeightJitter);
    r.arched = roll(s.archedGroundChance);
    r.smallTop = floors >= 3 && roll(s.smallTopFloorChance);
    r.paired = roll(s.pairedWindowsChance);
    r.balconies = floors >= 2 && roll(s.balconyChance);
    r.bay = floors >= 3 && 2.0f * hx >= 7.5f && !attached[0] && roll(s.bayChance);
    if (r.bay) {
        const float side = rand01(seed, k++);
        r.bayX = side < 0.5f ? 0.0f : (side < 0.75f ? -(hx - 2.6f) : (hx - 2.6f));
    }
    r.dormers = roll(s.dormerChance);
    if (floors >= 2 && hx >= 4.0f && roll(s.towerChance)) {
        const bool leftFree = !attached[2];
        const bool rightFree = !attached[3];
        if (leftFree && rightFree) {
            r.tower = rand01(seed, k++) < 0.5f ? -1 : 1;
        } else if (leftFree) {
            r.tower = -1;
        } else if (rightFree) {
            r.tower = 1;
        }
    }
    r.timber = floors >= 2 && roll(s.timberChance);
    r.quoins = !r.timber && roll(s.quoinChance);
    if (wing) {
        // Was am ursprünglichen Haus passte, muss auch an diesen Flügel passen
        const float wx = spec.halfSize.x;
        if (r.bay && (2.0f * wx < 7.5f || spec.attached[0])) {
            r.bay = false;
        }
        if (r.tower != 0 && (wx < 4.0f || spec.attached[r.tower < 0 ? 2 : 3])) {
            r.tower = 0;
        }
        r.eavesToStreet = r.eavesToStreet && 2.0f * wx > 9.5f;
        // Flügel mit eigener Höhe: was viele Geschosse braucht, nur wenn sie da sind
        const int wf = std::max(1, spec.floors);
        r.smallTop = r.smallTop && wf >= 3;
        r.balconies = r.balconies && wf >= 2;
        r.bay = r.bay && wf >= 3;
        if (wf < 2) {
            r.tower = 0;
        }
    }
    // Zusammengesetzte Häuser: Dachform vorgegeben, Turm/Erker nur am Hauptflügel
    if (spec.roofOverride >= 0) {
        r.roof = static_cast<RoofKind>(spec.roofOverride);
        r.stepped = false;
    }
    if (spec.forceStepped) { // Treppengiebel des Spielers
        r.roof = RoofKind::GableFront;
        r.stepped = true;
    }
    if (!spec.extras) {
        r.bay = false;
        r.tower = 0;
    }
    return r;
}

bool roofAlongX(const Recipe& rc, const HouseSpec& spec) {
    if (spec.ridge >= 0) {
        return spec.ridge == 0;
    }
    return rc.roof == RoofKind::GableFront ? false : (rc.eavesToStreet || spec.halfSize.x >= spec.halfSize.y);
}

// Bereich im lokalen Grundriss, in dem keine Fassadenfenster sitzen (Erker, Turm)
struct Blocker {
    float x0, x1, z0, z1, y0, y1;
    bool contains(glm::vec3 p, float margin) const {
        return p.x > x0 - margin && p.x < x1 + margin && p.z > z0 - margin && p.z < z1 + margin && p.y >= y0 - 0.5f &&
               p.y <= y1;
    }
};

// Baut in einem lokalen Rahmen: x entlang der Vorderseite, y oben, z von der Straße weg.
class Builder {
public:
    Builder(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, int paletteIndex,
            const HouseSpec& spec)
        : m_body(body), m_pieces(pieces), m_kit(kit), m_paletteIndex(paletteIndex),
          m_palette(builtinPalettes()[static_cast<size_t>(std::max(paletteIndex, 0))]) {
        m_toWorld = glm::mat4(glm::vec4(spec.axisX.x, 0, spec.axisX.y, 0), glm::vec4(0, 1, 0, 0),
                              glm::vec4(spec.axisY.x, 0, spec.axisY.y, 0),
                              glm::vec4(spec.center.x, spec.baseY, spec.center.y, 1));
        m_normalMatrix = glm::transpose(glm::inverse(glm::mat3(m_toWorld)));
        m_toLocal = glm::inverse(m_toWorld);
        if (spec.roofMaterial != RoofMaterial::Auto) {
            m_roofLook = roofLook(spec.roofMaterial);
        }
    }

    // Dachdeckung des Spielers: Farbe (linear) und Oberfläche
    static std::pair<glm::vec3, Material> roofLook(RoofMaterial m) {
        static const std::array<std::pair<const char*, Material>, static_cast<size_t>(RoofMaterial::Count)> table = {{
            {"#8a4a3c", Material::RoofTiles}, // Auto (nicht benutzt)
            {"#a5482f", Material::RoofTiles}, // rote Ziegel
            {"#5b3d30", Material::RoofTiles}, // braune Ziegel
            {"#4e5a60", Material::RoofTiles}, // Schiefer
            {"#5f9580", Material::Copper},    // Kupfer
            {"#7a5236", Material::Wood},      // Holzschindeln
            {"#6a7076", Material::Metal},     // Blech
        }};
        const auto& e = table[std::min(static_cast<size_t>(m), table.size() - 1)];
        Palette tmp;
        tmp.set(Role::Roof, e.first);
        return {tmp.color(Role::Roof), e.second};
    }

    // Lokal <-> Welt
    glm::vec3 world(glm::vec3 local) const { return glm::vec3(m_toWorld * glm::vec4(local, 1.0f)); }
    glm::vec3 worldDir(glm::vec3 local) const { return glm::mat3(m_toWorld) * local; }
    glm::vec3 local(glm::vec3 world) const { return glm::vec3(m_toLocal * glm::vec4(world, 1.0f)); }

    // Dachflächen mitschreiben (Oberseite der Deckung, lokal), für Dachaufbauten und das Dach-Werkzeug
    struct RoofFace {
        std::vector<glm::vec3> pts;
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
    };
    void recordRoof(std::vector<RoofFace>* faces) { m_record = faces; }
    void addRoofFace(std::vector<glm::vec3> pts, glm::vec3 normal) {
        if (m_record != nullptr) {
            m_record->push_back({std::move(pts), normal});
        }
    }
    glm::vec3 color(Role role) const {
        return role == Role::Roof && m_roofLook ? m_roofLook->first : m_palette.color(role);
    }

    // Oberfläche: aus der Palette, außer ein Teil setzt sie ausdrücklich (z. B. Kies auf dem Flachdach)
    float materialFor(Role role) const {
        if (m_override) {
            return materialValue(*m_override);
        }
        return materialValue(role == Role::Roof && m_roofLook ? m_roofLook->second : m_palette.material(role));
    }
    void setMaterialOverride(std::optional<Material> m) { m_override = m; }

    void polygon(const std::vector<glm::vec3>& pts, glm::vec3 normal, Role role) {
        if (pts.size() < 3) {
            return;
        }
        const auto base = static_cast<uint32_t>(m_body.vertices.size());
        const glm::vec3 color = this->color(role);
        const float material = materialFor(role);
        const glm::vec3 n = glm::normalize(m_normalMatrix * normal);
        for (glm::vec3 p : pts) {
            m_body.vertices.push_back({glm::vec3(m_toWorld * glm::vec4(p, 1.0f)), n, color, material});
        }
        // Nicht konvex (Dachflächen freier Blöcke): in Dreiecke zerlegen statt Fächer
        if (pts.size() > 3 && !convex(pts)) {
            const glm::vec3 nn = glm::normalize(normal);
            const glm::vec3 u = glm::normalize(glm::cross(nn, std::abs(nn.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
            const glm::vec3 v = glm::cross(nn, u);
            Polyline flat;
            for (const glm::vec3& p : pts) {
                flat.emplace_back(glm::dot(p, u), glm::dot(p, v));
            }
            const bool flip = signedArea(flat) < 0.0f; // Drehsinn wie beim Fächer
            const std::vector<uint32_t> tris = triangulatePolygon(flat);
            for (size_t t = 0; t + 2 < tris.size(); t += 3) {
                m_body.indices.insert(m_body.indices.end(), {base + tris[t], base + tris[flip ? t + 2 : t + 1],
                                                             base + tris[flip ? t + 1 : t + 2]});
            }
            return;
        }
        for (uint32_t i = 1; i + 1 < pts.size(); ++i) {
            m_body.indices.insert(m_body.indices.end(), {base, base + i, base + i + 1});
        }
    }

    // Konvex? (alle Knicke in dieselbe Richtung, gemessen an der Flächennormale)
    static bool convex(const std::vector<glm::vec3>& pts) {
        glm::vec3 normal(0.0f);
        const size_t n = pts.size();
        for (size_t i = 0; i < n; ++i) { // Newell-Verfahren
            const glm::vec3 a = pts[i];
            const glm::vec3 b = pts[(i + 1) % n];
            normal += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
        }
        bool pos = false;
        bool neg = false;
        for (size_t i = 0; i < n; ++i) {
            const glm::vec3 e0 = pts[(i + 1) % n] - pts[i];
            const glm::vec3 e1 = pts[(i + 2) % n] - pts[(i + 1) % n];
            const float c = glm::dot(glm::cross(e0, e1), normal);
            pos = pos || c > 1e-6f;
            neg = neg || c < -1e-6f;
        }
        return !(pos && neg);
    }

    void quad(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, glm::vec3 normal, Role role) {
        polygon({a, b, c, d}, normal, role);
    }

    // Fläche mit eigener Normale pro Ecke (für weiche Übergänge)
    void smoothPolygon(const std::vector<glm::vec3>& pts, const std::vector<glm::vec3>& normals, Role role) {
        const auto base = static_cast<uint32_t>(m_body.vertices.size());
        const glm::vec3 color = this->color(role);
        const float material = materialFor(role);
        for (size_t i = 0; i < pts.size(); ++i) {
            m_body.vertices.push_back({glm::vec3(m_toWorld * glm::vec4(pts[i], 1.0f)),
                                       glm::normalize(m_normalMatrix * normals[i]), color, material});
        }
        for (uint32_t i = 1; i + 1 < pts.size(); ++i) {
            m_body.indices.insert(m_body.indices.end(), {base, base + i, base + i + 1});
        }
    }

    // Achsparalleler Quader im lokalen Rahmen, scharfkantig (Ecken in beliebiger Reihenfolge)
    void box(glm::vec3 p0, glm::vec3 p1, Role role) {
        const glm::vec3 lo = glm::min(p0, p1);
        const glm::vec3 hi = glm::max(p0, p1);
        const glm::vec3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z},
                                {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
        quad(c[4], c[5], c[6], c[7], {0, 1, 0}, role);
        quad(c[0], c[3], c[2], c[1], {0, -1, 0}, role);
        quad(c[0], c[1], c[5], c[4], {0, 0, -1}, role);
        quad(c[2], c[3], c[7], c[6], {0, 0, 1}, role);
        quad(c[3], c[0], c[4], c[7], {-1, 0, 0}, role);
        quad(c[1], c[2], c[6], c[5], {1, 0, 0}, role);
    }

    // Dicke Platte (Dachfläche): Oberseite als Vieleck, Dicke nach unten entlang der Normalen
    void slab(std::vector<glm::vec3> top, float thickness, Role role) {
        glm::vec3 normal(0.0f);
        for (size_t i = 0; i < top.size(); ++i) { // Newell-Verfahren
            const glm::vec3 a = top[i];
            const glm::vec3 b = top[(i + 1) % top.size()];
            normal += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
        }
        normal = glm::normalize(normal);
        if (normal.y < 0.0f) {
            std::reverse(top.begin(), top.end());
            normal = -normal;
        }
        std::vector<glm::vec3> bot;
        for (glm::vec3& p : top) {
            p += normal * thickness; // etwas über der Unterkonstruktion
            bot.push_back(p - normal * thickness);
        }
        polygon(top, normal, role);
        if (role == Role::Roof && normal.y > 0.05f) {
            addRoofFace(top, normal);
        }
        std::vector<glm::vec3> botRev(bot.rbegin(), bot.rend());
        polygon(botRev, -normal, role);
        // Kanten: scharf, eigene Normale je Seite
        for (size_t i = 0; i < top.size(); ++i) {
            const size_t j = (i + 1) % top.size();
            const glm::vec3 side = -glm::normalize(glm::cross(top[j] - top[i], normal));
            quad(top[i], bot[i], bot[j], top[j], side, role);
        }
        // Winter: auf nicht zu steilen Dachflächen liegt eine dicke Schneedecke
        if (role == Role::Roof && normal.y > 0.5f) {
            // An der Traufe ist der Schnee abgerutscht bzw. getaut: unten bleibt ein Streifen Deckung frei,
            // damit man die Dachfarbe sieht. Steilere Dächer haben einen breiteren freien Streifen.
            float minY = top[0].y;
            float maxY = top[0].y;
            for (const glm::vec3& p : top) {
                minY = std::min(minY, p.y);
                maxY = std::max(maxY, p.y);
            }
            const glm::vec3 upSlope = glm::vec3(0.0f, 1.0f, 0.0f) - normal * normal.y; // bergauf in der Fläche
            const float upLen = glm::length(upSlope);
            std::vector<glm::vec3> snow = top;
            if (upLen > 0.05f && maxY - minY > 0.3f) {
                const glm::vec3 dir = upSlope / upLen;
                const float slopeLen = (maxY - minY) / dir.y;
                const float steep = 1.0f - normal.y; // 0 flach .. 0.5 steil
                const float clear = std::min(0.45f + steep * 2.6f, slopeLen * 0.4f);
                for (glm::vec3& p : snow) {
                    // je tiefer der Punkt, desto weiter nach oben (Traufe frei, First bleibt)
                    const float t = 1.0f - (p.y - minY) / (maxY - minY);
                    p += dir * clear * t;
                }
            }
            slab(snow, kRoofSnow * normal.y, Role::Snow);
        }
    }

    static constexpr float kRoofSnow = 0.14f; // Dicke der Schneedecke auf flachen Dächern

    // Senkrechter Zylinder (glatte Seiten), Mittelpunkt c am Boden; mit Deckel oben
    void cylinder(glm::vec3 c, float radius, float height, int segments, Role role, bool cap = true) {
        for (int i = 0; i < segments; ++i) {
            const float a0 = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(segments);
            const float a1 = glm::two_pi<float>() * static_cast<float>(i + 1) / static_cast<float>(segments);
            const glm::vec3 n0(std::cos(a0), 0.0f, std::sin(a0));
            const glm::vec3 n1(std::cos(a1), 0.0f, std::sin(a1));
            const glm::vec3 up(0.0f, height, 0.0f);
            // Eckenreihenfolge wie bei box() (gleiche Drehrichtung für alle Flächen)
            smoothPolygon({c + n0 * radius, c + n1 * radius, c + n1 * radius + up, c + n0 * radius + up},
                          {n0, n1, n1, n0}, role);
        }
        if (cap) {
            std::vector<glm::vec3> top;
            for (int i = 0; i < segments; ++i) {
                const float a = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(segments);
                top.push_back(c + glm::vec3(std::cos(a) * radius, height, std::sin(a) * radius));
            }
            polygon(top, {0, 1, 0}, role);
        }
    }

    // Flacher Kegel (Dach eines Wassertanks), Grundfläche bei c
    void cone(glm::vec3 c, float radius, float height, int segments, Role role) {
        const glm::vec3 tip = c + glm::vec3(0.0f, height, 0.0f);
        for (int i = 0; i < segments; ++i) {
            const float a0 = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(segments);
            const float a1 = glm::two_pi<float>() * static_cast<float>(i + 1) / static_cast<float>(segments);
            const glm::vec3 p0 = c + glm::vec3(std::cos(a0) * radius, 0.0f, std::sin(a0) * radius);
            const glm::vec3 p1 = c + glm::vec3(std::cos(a1) * radius, 0.0f, std::sin(a1) * radius);
            const float mid = (a0 + a1) * 0.5f;
            const glm::vec3 n = glm::normalize(glm::vec3(std::cos(mid) * height, radius, std::sin(mid) * height));
            polygon({p0, p1, tip}, n, role);
        }
    }

    bool piece(const std::string& name, const glm::mat4& local, glm::vec4 room = glm::vec4(0.0f)) {
        const int index = m_kit.pieceIndex(name);
        if (index < 0) {
            return false;
        }
        m_pieces.push_back({index, m_toWorld * local, m_paletteIndex, room});
        return true;
    }

private:
    MeshData& m_body;
    std::vector<PiecePlacement>& m_pieces;
    const Kit& m_kit;
    int m_paletteIndex;
    const Palette& m_palette;
    glm::mat4 m_toWorld{1.0f};
    glm::mat3 m_normalMatrix{1.0f};
    glm::mat4 m_toLocal{1.0f};
    std::optional<Material> m_override;
    std::optional<std::pair<glm::vec3, Material>> m_roofLook;
    std::vector<RoofFace>* m_record = nullptr;
};

// Lage eines Bauteils auf einer Fassade: x entlang der Fassade, y Höhe
glm::mat4 onFacade(glm::vec3 facadeCenter, glm::vec3 tangent, glm::vec3 outward, float x, float y) {
    const glm::vec3 up(0, 1, 0);
    const glm::vec3 origin = facadeCenter + tangent * x + up * y;
    return glm::mat4(glm::vec4(tangent, 0), glm::vec4(up, 0), glm::vec4(outward, 0), glm::vec4(origin, 1));
}

// Gleichmäßig verteilte Positionen entlang einer Länge (anteilig nach Wandlänge)
std::vector<float> distribute(float length, float margin, float spacing, float minLength) {
    std::vector<float> xs;
    const float usable = length - 2.0f * margin;
    int count = 0;
    if (usable >= 0.0f) {
        count = static_cast<int>(std::floor(usable / spacing)) + 1;
    } else if (length >= minLength) {
        count = 1;
    }
    for (int i = 0; i < count; ++i) {
        xs.push_back(count == 1 ? 0.0f : -usable * 0.5f + usable * static_cast<float>(i) / (count - 1));
    }
    return xs;
}

float halfWidthOf(const KitPiece* p, float fallback) {
    return p ? std::max(-p->boundsMin.x, p->boundsMax.x) : fallback;
}

// ---------------------------------------------------------------------------
// Fassade des Spielers: eigene Fenster je Wand
// ---------------------------------------------------------------------------
std::string orDefault(const std::string& name, const char* fallback) {
    return name.empty() ? std::string(fallback) : name;
}

// Eigene Fenster, die auf einer Wand sitzen (Wandmitte, außen, entlang: Welt x/z; length: Wandlänge)
struct WallEdits {
    struct Own {
        size_t index = 0;    // in FacadeEdits::windows
        float x = 0.0f;      // entlang der Wand ab Wandmitte
        FacadeWindow w;
        std::string piece;
        glm::vec3 size{0.0f}; // halbe Breite, Unterkante, Oberkante (mit Größe)
    };
    std::vector<Own> own;
    std::vector<glm::vec4> rects; // je eigenem Fenster: x0, x1, y0, y1 (samt Läden; y über dem Hausboden)
};

WallEdits collectWall(const FacadeEdits* edits, const Kit& kit, const HouseStyle& style, glm::vec2 center,
                      glm::vec2 outward, glm::vec2 tangent, float length) {
    WallEdits we;
    if (edits == nullptr) {
        return we;
    }
    const glm::vec3 tall = openingSize(kit, style, OpeningKind::Tall);
    const std::string shutterName = orDefault(style.shutterPiece, "shutters_tall");
    const float shutterHalf = halfWidthOf(kit.piece(shutterName), tall.x);
    for (size_t j = 0; j < edits->windows.size(); ++j) {
        const FacadeWindow& w = edits->windows[j];
        if (!sameWall(center, outward, w.pos, w.normal)) {
            continue;
        }
        const float x = glm::dot(w.pos - center, tangent);
        if (x < -length * 0.5f || x >= length * 0.5f) {
            continue; // halb offen: an der Grenze zweier bündiger Wände gehört das Fenster nur zu einer
        }
        WallEdits::Own o;
        o.index = j;
        o.x = x;
        o.w = w;
        o.piece = openingPiece(style, w.kind);
        const glm::vec3 base = openingSize(kit, style, w.kind);
        o.size = glm::vec3(base.x * w.scale.x, base.y * w.scale.y, base.z * w.scale.y);
        float half = o.size.x;
        if (w.shutters && w.kind != OpeningKind::Door) {
            half = std::max(half, shutterHalf * o.size.x / std::max(tall.x, 0.1f));
        }
        we.own.push_back(o);
        we.rects.push_back({x - half, x + half, w.y + o.size.y, w.y + o.size.z});
    }
    return we;
}

// Automatisches Teil (Fenster, Tür, Laden) bei x/y unterdrücken? Der Spieler hat es entfernt,
// oder ein eigenes Fenster überdeckt es.
bool suppressedAuto(const FacadeEdits* edits, const WallEdits& we, glm::vec2 posW, glm::vec2 normalW, float x,
                    float y, float half, float bottom, float top) {
    if (edits == nullptr) {
        return false;
    }
    for (const FacadeWindow& r : edits->removed) {
        if (sameWall(posW, normalW, r.pos, r.normal) && glm::distance(posW, r.pos) < 0.45f && std::abs(r.y - y) < 0.45f) {
            return true;
        }
    }
    for (const glm::vec4& r : we.rects) {
        if (x + half > r.x + 0.02f && x - half < r.y - 0.02f && y + top > r.z + 0.02f && y + bottom < r.w - 0.02f) {
            return true;
        }
    }
    return false;
}

// Balken von u0 bis u1 (waagerecht) bzw. v0 bis v1 (senkrecht), an eigenen Fenstern unterbrochen.
// rects: x0, x1, y0, y1; draw(u0, u1, v0, v1) zeichnet ein Stück
template <class Draw>
void splitBeam(const std::vector<glm::vec4>& rects, float u0, float u1, float v0, float v1, bool horizontal, Draw&& draw) {
    std::vector<glm::vec2> gaps;
    for (const glm::vec4& r : rects) {
        if (horizontal ? (r.z < v1 && r.w > v0) : (r.x < u1 && r.y > u0)) {
            gaps.push_back(horizontal ? glm::vec2(r.x - 0.06f, r.y + 0.06f) : glm::vec2(r.z - 0.06f, r.w + 0.06f));
        }
    }
    std::sort(gaps.begin(), gaps.end(), [](glm::vec2 a, glm::vec2 c) { return a.x < c.x; });
    float s = horizontal ? u0 : v0;
    const float e = horizontal ? u1 : v1;
    auto piece = [&](float from, float to) {
        if (to - from < 0.05f) {
            return;
        }
        if (horizontal) {
            draw(from, to, v0, v1);
        } else {
            draw(u0, u1, from, to);
        }
    };
    for (glm::vec2 g : gaps) {
        if (g.x > s) {
            piece(s, std::min(g.x, e));
        }
        s = std::max(s, g.y);
    }
    if (e > s) {
        piece(s, e);
    }
}

// Rahmenhöhe eines Bauteils (Unterkante, Oberkante)
glm::vec2 pieceHeight(const KitPiece* p, float fallbackTop) {
    return p ? glm::vec2(p->boundsMin.y, p->boundsMax.y) : glm::vec2(0.0f, fallbackTop);
}

// Eigene Fenster einer Wand setzen. Rahmen der Wand (wie beim Builder): Mitte center, entlang tangent, außen outward.
// hidden(x, half, y): steht dort ein anderer Teil des Hauses davor? openings: Öffnungen für den Efeu
template <class Hidden>
void placeOwn(Builder& b, const Kit& kit, const HouseStyle& style, const WallEdits& we, glm::vec3 center,
              glm::vec3 tangent, glm::vec3 outward, Hidden&& hidden, FacadeReport* report,
              std::vector<glm::vec4>* openings) {
    const glm::vec3 tall = openingSize(kit, style, OpeningKind::Tall);
    for (const WallEdits::Own& o : we.own) {
        const FacadeWindow& w = o.w;
        if (hidden(o.x, o.size.x, w.y)) {
            continue; // liegt in einem anderen Teil des Hauses
        }
        const glm::mat4 at = onFacade(center, tangent, outward, o.x, w.y);
        if (!b.piece(o.piece, at * glm::scale(glm::mat4(1.0f), glm::vec3(w.scale.x, w.scale.y, 1.0f)))) {
            continue;
        }
        const bool door = w.kind == OpeningKind::Door;
        const float sx = o.size.x / std::max(tall.x, 0.1f);
        const float sy = (o.size.z - o.size.y) / std::max(tall.z - tall.y, 0.1f);
        if (w.shutters && !door) {
            b.piece(orDefault(style.shutterPiece, "shutters_tall"), at * glm::scale(glm::mat4(1.0f), glm::vec3(sx, sy, 1.0f)));
        }
        if (w.flowerbox && !door) {
            b.piece(orDefault(style.flowerBoxPiece, "flowerbox"),
                    onFacade(center, tangent, outward, o.x, w.y - 0.30f) *
                        glm::scale(glm::mat4(1.0f), glm::vec3(std::max(0.6f, sx), 1.0f, 1.0f)));
        }
        float low = w.y + o.size.y - 0.15f;
        if (w.balcony) {
            const float by = door ? w.y + 0.02f : w.y - style.sillHeight + 0.02f;
            if (by > 0.5f) {
                b.piece(orDefault(style.balconyPiece, "balcony"),
                        onFacade(center, tangent, outward, o.x, by) *
                            glm::scale(glm::mat4(1.0f), glm::vec3(std::max(1.0f, sx), 1.0f, 1.0f)));
                low = std::min(low, by - 0.5f);
            }
        }
        if (openings != nullptr) {
            const float half = std::max(o.size.x, w.balcony ? 1.35f * std::max(1.0f, sx) : 0.0f);
            openings->push_back({o.x - half - 0.05f, o.x + half + 0.05f, low, w.y + o.size.z});
        }
        if (report != nullptr) {
            report->openings.push_back({w, o.size.x, o.size.y, o.size.z, static_cast<int>(o.index)});
        }
    }
}

// Deko des Spielers an einer Wand (Rahmen wie placeOwn, Wand in der Welt: centerW/outW/tanW, length lang,
// top hoch). hidden(x, y): steht dort ein anderer Teil des Hauses davor?
// openings (x0, x1, y0, y1): Fenster und Türen der Wand; gemalter Efeu darin bleibt weg (Fenster später dazugesetzt)
template <class Hidden>
void placeDeco(Builder& b, const FacadeEdits* edits, const HouseStyle& style, glm::vec2 centerW, glm::vec2 outW,
               glm::vec2 tanW, float length, float top, glm::vec3 center, glm::vec3 tangent, glm::vec3 outward,
               Hidden&& hidden, const std::vector<glm::vec4>* openings = nullptr) {
    if (edits == nullptr) {
        return;
    }
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    for (const FacadeDeco& d : edits->deco) {
        if (!sameWall(centerW, outW, d.pos, d.normal)) {
            continue;
        }
        const float x = glm::dot(d.pos - centerW, tanW);
        if (x < -length * 0.5f || x >= length * 0.5f || d.y < -0.3f || d.y > top + 0.3f) {
            continue; // halb offen wie bei den Fenstern; Wand gibt es so nicht (mehr)
        }
        if (hidden(x, std::clamp(d.y, 0.1f, std::max(0.1f, top - 0.1f)))) {
            continue;
        }
        switch (d.kind) {
        case DecoKind::Ivy: {
            bool inOpening = false;
            if (openings != nullptr) {
                for (const glm::vec4& o : *openings) {
                    inOpening = inOpening || (x > o.x && x < o.y && d.y > o.z && d.y < o.w);
                }
            }
            if (inOpening) {
                break;
            }
            glm::mat4 m = onFacade(center, tangent, outward, x, d.y);
            m = glm::rotate(m, d.roll, glm::vec3(0.0f, 0.0f, 1.0f));
            b.piece("ivy_patch", glm::scale(m, glm::vec3(d.scale)));
            break;
        }
        case DecoKind::Icicles: {
            const glm::vec3 p = center + tangent * x + up * d.y + outward * 0.1f;
            const glm::mat4 m(glm::vec4(tangent * d.scale, 0.0f), glm::vec4(up, 0.0f), glm::vec4(outward, 0.0f),
                              glm::vec4(p, 1.0f));
            b.piece(d.roll > 0.0f ? "icicles_b" : "icicles", m);
            break;
        }
        case DecoKind::Flowerbox:
            b.piece(orDefault(style.flowerBoxPiece, "flowerbox"),
                    glm::scale(onFacade(center, tangent, outward, x, d.y), glm::vec3(d.scale, 1.0f, 1.0f)));
            break;
        }
    }
}

// Dachaufbauten auf einem Flachdach (alles verschneit): Wasserturm auf Stelzen, kleine Tanks,
// Treppenhaus-Aufbau, Lüftungskästen, Oberlichter, Lüftungsrohre.
// y: Höhe der Dachfläche, hx/hz: nutzbare halbe Fläche.
void buildRooftop(Builder& b, const HouseStyle& style, const HouseSpec& spec, float y, float hx, float hz) {
    if (hx < 1.2f || hz < 1.2f) {
        return;
    }
    uint32_t k = 1200;
    auto rnd = [&] { return rand01(spec.seed, k++); };
    struct Rect {
        float x0, z0, x1, z1;
    };
    std::vector<Rect> taken;
    // Freien Platz der Größe w x d suchen (einige Zufallsversuche)
    auto place = [&](float w, float d) -> std::optional<glm::vec2> {
        if (w > 2.0f * hx || d > 2.0f * hz) {
            return std::nullopt;
        }
        for (int attempt = 0; attempt < 12; ++attempt) {
            const float cx = (rnd() * 2.0f - 1.0f) * (hx - w * 0.5f);
            const float cz = (rnd() * 2.0f - 1.0f) * (hz - d * 0.5f);
            const Rect r{cx - w * 0.5f - 0.25f, cz - d * 0.5f - 0.25f, cx + w * 0.5f + 0.25f, cz + d * 0.5f + 0.25f};
            bool free = true;
            for (const Rect& o : taken) {
                if (r.x0 < o.x1 && o.x0 < r.x1 && r.z0 < o.z1 && o.z0 < r.z1) {
                    free = false;
                    break;
                }
            }
            if (free) {
                taken.push_back(r);
                return glm::vec2(cx, cz);
            }
        }
        return std::nullopt;
    };
    // Kasten mit Schneehaube
    auto snowyBox = [&](glm::vec3 lo, glm::vec3 hi, Role role) {
        b.box(lo, hi, role);
        b.box({lo.x + 0.03f, hi.y, lo.z + 0.03f}, {hi.x - 0.03f, hi.y + 0.09f, hi.z - 0.03f}, Role::Snow);
    };

    // Wasserturm (New York): Holzfass auf Stahlstelzen, Kegeldach mit Schnee
    if (rnd() < style.waterTowerChance && hx >= 1.6f && hz >= 1.6f) {
        const float r = std::min(1.25f, std::min(hx, hz) * 0.7f);
        if (const auto p = place(2.0f * r + 0.2f, 2.0f * r + 0.2f)) {
            const glm::vec3 c(p->x, y, p->y);
            const float legH = 1.8f + rnd() * 1.2f;
            const float tankH = 2.0f + rnd() * 0.8f;
            const float l = r * 0.72f;
            for (glm::vec2 o : {glm::vec2(-l, -l), glm::vec2(l, -l), glm::vec2(l, l), glm::vec2(-l, l)}) {
                b.box(c + glm::vec3(o.x - 0.08f, 0.0f, o.y - 0.08f), c + glm::vec3(o.x + 0.08f, legH, o.y + 0.08f),
                      Role::Metal);
            }
            b.box(c + glm::vec3(-l, legH * 0.45f, -0.04f), c + glm::vec3(l, legH * 0.45f + 0.07f, 0.04f), Role::Metal);
            b.box(c + glm::vec3(-0.04f, legH * 0.45f, -l), c + glm::vec3(0.04f, legH * 0.45f + 0.07f, l), Role::Metal);
            b.box(c + glm::vec3(-r - 0.1f, legH - 0.12f, -r - 0.1f), c + glm::vec3(r + 0.1f, legH, r + 0.1f),
                  Role::Metal);
            const glm::vec3 base = c + glm::vec3(0.0f, legH, 0.0f);
            b.cylinder(base, r, tankH, 14, Role::Timber);
            for (float f : {0.15f, 0.5f, 0.85f}) { // Eisenreifen
                b.cylinder(base + glm::vec3(0.0f, tankH * f, 0.0f), r + 0.03f, 0.07f, 14, Role::Metal, false);
            }
            b.cone(base + glm::vec3(0.0f, tankH, 0.0f), r + 0.12f, 0.75f, 14, Role::Metal);
            b.cone(base + glm::vec3(0.0f, tankH + 0.06f, 0.0f), r * 0.95f, 0.75f, 14, Role::Snow);
        }
    }

    // Kleine runde Wassertanks (dichte Altstadt): ein bis drei nebeneinander
    if (rnd() < style.waterTankChance) {
        const int n = 1 + static_cast<int>(rnd() * 2.99f);
        for (int i = 0; i < n; ++i) {
            if (const auto p = place(1.0f, 1.0f)) {
                const glm::vec3 c(p->x, y, p->y);
                const float h = 0.8f + rnd() * 0.3f;
                b.cylinder(c, 0.46f, h, 10, Role::Metal);
                b.cylinder(c + glm::vec3(0.0f, h, 0.0f), 0.42f, 0.08f, 10, Role::Snow);
            }
        }
    }

    if (rnd() >= style.rooftopChance) {
        return;
    }
    // Treppenhaus-Aufbau mit Tür
    if (hx >= 2.5f && hz >= 2.5f && rnd() < 0.7f) {
        if (const auto p = place(2.2f, 2.6f)) {
            const glm::vec3 c(p->x, y, p->y);
            snowyBox(c + glm::vec3(-1.1f, 0.0f, -1.3f), c + glm::vec3(1.1f, 2.4f, 1.3f), Role::Wall);
            b.box(c + glm::vec3(-1.15f, 2.4f, -1.35f), c + glm::vec3(1.15f, 2.5f, 1.35f), Role::Plinth);
            b.box(c + glm::vec3(-0.45f, 0.05f, -1.34f), c + glm::vec3(0.45f, 2.0f, -1.3f), Role::Door);
        }
    }
    // Lüftungs- und Klimakästen
    const int boxes = static_cast<int>(rnd() * 4.0f);
    for (int i = 0; i < boxes; ++i) {
        const float w = 0.6f + rnd() * 0.8f;
        const float d = 0.5f + rnd() * 0.5f;
        if (const auto p = place(w, d)) {
            const glm::vec3 c(p->x, y, p->y);
            const float h = 0.5f + rnd() * 0.6f;
            snowyBox(c - glm::vec3(w * 0.5f, 0.0f, d * 0.5f), c + glm::vec3(w * 0.5f, h, d * 0.5f), Role::Metal);
        }
    }
    // Oberlicht: flacher Glaskasten mit Rahmen, halb zugeschneit
    if (rnd() < 0.6f) {
        const float w = 1.2f + rnd() * 1.2f;
        if (const auto p = place(w, 1.0f)) {
            const glm::vec3 c(p->x, y, p->y);
            b.box(c - glm::vec3(w * 0.5f, 0.0f, 0.5f), c + glm::vec3(w * 0.5f, 0.35f, 0.5f), Role::Frame);
            b.box(c - glm::vec3(w * 0.5f - 0.08f, -0.35f, 0.42f), c + glm::vec3(w * 0.5f - 0.08f, 0.42f, 0.42f),
                  Role::Glass);
            b.box(c - glm::vec3(w * 0.5f - 0.08f, -0.42f, 0.42f), c + glm::vec3(w * 0.1f, 0.47f, 0.42f), Role::Snow);
        }
    }
    // Lüftungsrohre
    const int pipes = static_cast<int>(rnd() * 3.0f);
    for (int i = 0; i < pipes; ++i) {
        if (const auto p = place(0.3f, 0.3f)) {
            const glm::vec3 c(p->x, y, p->y);
            const float h = 0.6f + rnd() * 0.7f;
            b.cylinder(c, 0.1f, h, 8, Role::Metal);
            b.cylinder(c + glm::vec3(0.0f, h, 0.0f), 0.1f, 0.05f, 8, Role::Snow);
        }
    }
}

// --- Dachaufbauten (Gauben, Schornsteine, Dachfenster) ---------------------------------------
using RoofFaces = std::vector<Builder::RoofFace>;

// Höchste Dachfläche über dem Punkt q (lokal x/z): Punkt auf der Deckung und Flächennormale
struct RoofSpot {
    glm::vec3 p{0.0f};
    glm::vec3 n{0.0f, 1.0f, 0.0f};
    int face = -1;
};
float planeY(const Builder::RoofFace& f, glm::vec2 q) {
    const glm::vec3 a = f.pts[0];
    return a.y - (f.normal.x * (q.x - a.x) + f.normal.z * (q.y - a.z)) / f.normal.y;
}
bool inFace(const Builder::RoofFace& f, glm::vec2 q) {
    Polyline poly;
    for (const glm::vec3& p : f.pts) {
        poly.emplace_back(p.x, p.z);
    }
    return pointInPolygon(poly, q);
}
std::optional<RoofSpot> roofSpotAt(const RoofFaces& faces, glm::vec2 q) {
    std::optional<RoofSpot> best;
    for (size_t i = 0; i < faces.size(); ++i) {
        const Builder::RoofFace& f = faces[i];
        if (f.pts.size() < 3 || f.normal.y < 0.05f || !inFace(f, q)) {
            continue;
        }
        const float y = planeY(f, q);
        if (!best || y > best->p.y) {
            best = RoofSpot{{q.x, y, q.y}, f.normal, static_cast<int>(i)};
        }
    }
    return best;
}

// Automatischer Aufbau an dieser Stelle (Welt x/z) vom Spieler entfernt oder von einem eigenen verdrängt?
bool roofAutoSuppressed(const FacadeEdits* edits, glm::vec2 pos) {
    if (edits == nullptr) {
        return false;
    }
    for (const glm::vec2& r : edits->roofRemoved) {
        if (glm::distance(r, pos) < 0.9f) {
            return true;
        }
    }
    for (const RoofItem& it : edits->roofItems) {
        if (glm::distance(it.pos, pos) < 1.4f) {
            return true;
        }
    }
    return false;
}
void reportRoofItem(FacadeReport* report, glm::vec3 pos, glm::vec3 normal, RoofItemKind kind, float radius, int edited) {
    if (report != nullptr) {
        report->roofItems.push_back({pos, normal, kind, radius, edited});
    }
}

// Rahmen eines Aufbaus auf einer Dachfläche (lokal): out = waagerecht aus der Fläche heraus (hangabwärts),
// t = waagerecht entlang der Fläche, k = Anstieg je Meter hangaufwärts
struct SlopeFrame {
    glm::vec3 out{0.0f, 0.0f, -1.0f};
    glm::vec3 t{-1.0f, 0.0f, 0.0f};
    float k = 0.0f;
};
SlopeFrame slopeFrame(glm::vec3 n) {
    SlopeFrame s;
    const glm::vec2 h(n.x, n.z);
    if (glm::length(h) > 1e-3f) {
        const glm::vec2 d = glm::normalize(h);
        s.out = glm::vec3(d.x, 0.0f, d.y);
        s.k = glm::length(h) / std::max(n.y, 1e-3f);
    }
    s.t = glm::cross(glm::vec3(0, 1, 0), s.out);
    return s;
}

// Nach oben zeigende Normale einer ebenen Fläche (Newell)
glm::vec3 upNormal(const std::vector<glm::vec3>& pts) {
    glm::vec3 n(0.0f);
    for (size_t i = 0; i < pts.size(); ++i) {
        n += glm::cross(pts[i], pts[(i + 1) % pts.size()]);
    }
    n = glm::normalize(n);
    return n.y < 0.0f ? -n : n;
}

// Fläche mit Wicklung passend zur gewünschten Außenrichtung
void orientedPolygon(Builder& b, std::vector<glm::vec3> pts, glm::vec3 outward, Role role) {
    glm::vec3 n(0.0f);
    for (size_t i = 0; i < pts.size(); ++i) {
        n += glm::cross(pts[i], pts[(i + 1) % pts.size()]);
    }
    if (glm::dot(n, outward) < 0.0f) {
        std::reverse(pts.begin(), pts.end());
    }
    b.polygon(pts, glm::normalize(outward), role);
}

// Fuge an einer Außenkante zwischen zwei Dachplatten (First, Grat, Mansard-Knick) von p0 nach p1.
// Platten (Dicke thA/thB) und ihre Schneedecke sind entlang der eigenen Normale aufgesetzt und klaffen an
// solchen Kanten V-förmig auseinander: dort sah man dunkle Plattenkanten, die sich fast deckungsgleich
// schnitten (Flackern). Ein flacher Wulst (Schnee, bei steilen Flächen Deckung) schließt die Fuge.
void roofSeam(Builder& b, glm::vec3 p0, glm::vec3 p1, glm::vec3 nA, glm::vec3 nB, float thA, float thB) {
    if (glm::distance(p0, p1) < 0.05f || glm::dot(nA, nB) > 0.9995f) {
        return;
    }
    const bool snowA = nA.y > 0.5f;
    const bool snowB = nB.y > 0.5f;
    const glm::vec3 oA = nA * (thA + (snowA ? Builder::kRoofSnow * nA.y : 0.0f));
    const glm::vec3 oB = nB * (thB + (snowB ? Builder::kRoofSnow * nB.y : 0.0f));
    const glm::vec3 mid = glm::normalize(nA + nB);
    const float lift = std::max(glm::dot(oA, mid), glm::dot(oB, mid)) + 0.05f;
    const glm::vec3 oT = mid * lift;
    const Role role = snowA && snowB ? Role::Snow : Role::Roof;
    const glm::vec3 dir = glm::normalize(p1 - p0);
    orientedPolygon(b, {p0 + oA, p1 + oA, p1 + oT, p0 + oT}, glm::normalize(nA + mid), role);
    orientedPolygon(b, {p0 + oT, p1 + oT, p1 + oB, p0 + oB}, glm::normalize(nB + mid), role);
    orientedPolygon(b, {p0, p0 + oA, p0 + oT, p0 + oB}, -dir, role);
    orientedPolygon(b, {p1, p1 + oA, p1 + oT, p1 + oB}, dir, role);
}

// Gaube: Vorderwand bei p (auf der Deckung), läuft hangaufwärts in die Dachfläche hinein.
// Rückgabe: Mitte (lokal) zum Anklicken
glm::vec3 buildDormer(Builder& b, glm::vec3 p, const SlopeFrame& s, float h, float back) {
    const float y0 = p.y - 0.05f;
    const float w = 0.8f;
    const glm::vec3 base(p.x, 0.0f, p.z);
    auto M = [&](float x, float y, float d) { return base + s.t * x - s.out * d + glm::vec3(0.0f, y, 0.0f); };
    const float yb = y0 - 0.5f;
    const float ry = y0 + h;
    b.quad(M(-w, yb, 0), M(w, yb, 0), M(w, ry, 0), M(-w, ry, 0), s.out, Role::Wall);
    b.quad(M(-w, yb, back), M(-w, yb, 0), M(-w, ry, 0), M(-w, ry, back), -s.t, Role::Wall);
    b.quad(M(w, yb, 0), M(w, yb, back), M(w, ry, back), M(w, ry, 0), s.t, Role::Wall);
    b.slab({M(-w - 0.15f, ry, -0.15f), M(-w - 0.15f, ry, back), M(0, ry + 0.6f, back), M(0, ry + 0.6f, -0.15f)}, 0.08f,
           Role::Roof);
    b.slab({M(0, ry + 0.6f, -0.15f), M(0, ry + 0.6f, back), M(w + 0.15f, ry, back), M(w + 0.15f, ry, -0.15f)}, 0.08f,
           Role::Roof);
    b.polygon({M(-w, ry, 0), M(w, ry, 0), M(0, ry + 0.6f, 0)}, s.out, Role::Wall);
    b.polygon({M(w, ry, back), M(-w, ry, back), M(0, ry + 0.6f, back)}, -s.out, Role::Wall); // hinten zu (flaches Dach)
    b.piece("window_small", onFacade(base, s.t, s.out, 0.0f, y0 + 0.2f));
    return M(0.0f, y0 + h * 0.6f, std::min(back, 1.2f) * 0.5f);
}

// Dachfenster: flach in der Dachfläche, ragt aus dem Schnee
void buildSkylight(Builder& b, glm::vec3 p, glm::vec3 n, const SlopeFrame& s) {
    const glm::vec3 u = s.t;
    const glm::vec3 v = glm::normalize(glm::cross(n, u)); // hangaufwärts in der Fläche
    const float snow = n.y > 0.5f ? Builder::kRoofSnow * n.y : 0.0f;
    auto R = [&](float hu, float hv, float lift) {
        return std::vector<glm::vec3>{p + u * hu + v * hv + n * lift, p - u * hu + v * hv + n * lift,
                                      p - u * hu - v * hv + n * lift, p + u * hu - v * hv + n * lift};
    };
    b.slab(R(0.5f, 0.65f, 0.0f), snow + 0.08f, Role::Frame);
    b.polygon(R(0.38f, 0.52f, snow + 0.085f), n, Role::Glass);
}

// Dachflächen in den Bericht schreiben und die Aufbauten des Spielers bauen.
// dormerH: Höhe der Gauben (Mansarddach etwas höher)
void finishRoof(Builder& b, const HouseStyle& style, const FacadeEdits* edits, FacadeReport* report,
                const RoofFaces& faces, float dormerH = 1.6f) {
    if (report != nullptr) {
        for (const Builder::RoofFace& f : faces) {
            RoofFaceInfo info;
            for (const glm::vec3& p : f.pts) {
                info.pts.push_back(b.world(p));
            }
            info.normal = glm::normalize(b.worldDir(f.normal));
            report->roofFaces.push_back(std::move(info));
        }
    }
    if (edits == nullptr) {
        return;
    }
    for (size_t i = 0; i < edits->roofItems.size(); ++i) {
        const RoofItem& item = edits->roofItems[i];
        const glm::vec3 l = b.local(glm::vec3(item.pos.x, 0.0f, item.pos.y));
        const glm::vec2 q(l.x, l.z);
        const std::optional<RoofSpot> spot = roofSpotAt(faces, q);
        if (!spot) {
            continue; // nicht auf diesem Teil des Hauses
        }
        const Builder::RoofFace& face = faces[static_cast<size_t>(spot->face)];
        const SlopeFrame s = slopeFrame(spot->n);
        // ganz auf der Fläche? (Ecken des Aufbaus)
        auto fits = [&](std::initializer_list<glm::vec2> offsets) {
            for (glm::vec2 o : offsets) {
                const glm::vec3 c = spot->p + s.t * o.x - s.out * o.y;
                if (!inFace(face, glm::vec2(c.x, c.z))) {
                    return false;
                }
            }
            return true;
        };
        glm::vec3 center = spot->p;
        float radius = 0.8f;
        switch (item.kind) {
        case RoofItemKind::Chimney: {
            const std::string name = style.chimneyPiece.empty() ? "chimney" : style.chimneyPiece;
            const float sink = spot->n.y > 0.98f ? 0.05f : 0.55f;
            if (!b.piece(name, glm::translate(glm::mat4(1.0f), spot->p - glm::vec3(0.0f, sink, 0.0f)))) {
                continue;
            }
            center = spot->p + glm::vec3(0.0f, 0.7f, 0.0f);
            radius = 0.7f;
            break;
        }
        case RoofItemKind::Skylight: {
            const float back = std::sqrt(1.0f + s.k * s.k); // waagerechte Tiefe je Meter in der Fläche
            const float d = 0.7f / back;
            if (!fits({{-0.55f, -d}, {0.55f, -d}, {-0.55f, d}, {0.55f, d}})) {
                continue;
            }
            buildSkylight(b, spot->p, spot->n, s);
            radius = 0.7f;
            break;
        }
        case RoofItemKind::Dormer: {
            if (spot->n.y > 0.92f || spot->n.y < 0.2f) {
                continue; // Flachdach oder zu steil: keine Gaube
            }
            // Vorderkante ganz auf dieser Fläche; hinten muss die Gaube im Dach stecken (auch in der
            // nächsten Fläche, z. B. oben am Mansarddach), sonst ragt sie über First oder Rand hinaus
            if (!fits({{-0.95f, 0.0f}, {0.95f, 0.0f}})) {
                continue;
            }
            const float ry = spot->p.y - 0.05f + dormerH; // Traufe der Gaube
            auto roofAt = [&](float x, float d) {
                const glm::vec3 c = spot->p + s.t * x - s.out * d;
                const std::optional<RoofSpot> r = roofSpotAt(faces, glm::vec2(c.x, c.z));
                return r ? r->p.y : -1e9f;
            };
            float back = 0.0f;
            while (back < 5.0f && roofAt(0.0f, back) < ry + 0.05f) {
                back += 0.1f;
            }
            back += 0.2f;
            if (back >= 5.0f || roofAt(-0.95f, back) < ry - 0.1f || roofAt(0.95f, back) < ry - 0.1f) {
                continue;
            }
            center = buildDormer(b, spot->p, s, dormerH, back);
            radius = 1.1f;
            break;
        }
        }
        reportRoofItem(report, b.world(center), glm::normalize(b.worldDir(spot->n)), item.kind, radius, static_cast<int>(i));
    }
}

} // namespace

RoofPlan planRoof(const HouseStyle& style, const HouseSpec& spec) {
    const Recipe rc = makeRecipe(style, spec);
    RoofPlan p;
    p.kind = rc.roof;
    p.alongX = roofAlongX(rc, spec);
    p.halfAcross = p.alongX ? spec.halfSize.y : spec.halfSize.x;
    // Höhen wie in buildHouse
    const float groundH = (spec.shopFacade >= 0 || spec.tallGround) ? style.shopFloorHeight : rc.floorH;
    p.wallTop = groundH + static_cast<float>(std::max(1, spec.floors) - 1) * rc.floorH;
    p.ridgeY = roofHeightAcross(style, p, 0.0f);
    if (rc.stepped && !p.alongX) {
        p.ridgeY += 0.9f; // Treppengiebel ragt über den First
    }
    return p;
}

float roofHeightAcross(const HouseStyle& style, const RoofPlan& plan, float across) {
    const float a = std::min(std::abs(across), plan.halfAcross);
    if (plan.kind == RoofKind::Flat) {
        return plan.wallTop + 0.65f; // Attika mit Schnee
    }
    if (plan.kind == RoofKind::Mansard) {
        const float lowTan = std::tan(glm::radians(70.0f));
        const float hb = std::min(2.6f, plan.halfAcross * lowTan * 0.6f);
        const float bC = plan.halfAcross - hb / lowTan;
        const float yb = plan.wallTop + hb;
        return a > bC ? plan.wallTop + (plan.halfAcross - a) * lowTan : yb + (bC - a) * std::tan(glm::radians(20.0f));
    }
    const float tanPitch = std::tan(glm::radians(style.roofPitchDeg));
    return plan.wallTop + (plan.halfAcross - a) * tanPitch;
}

// Boden vor einem Stück Wand (Mitte c, halbe Breite half): der ungünstigste Wert von drei Stellen in zwei Abständen.
// 1 = Erde liegt davor, -1 = Boden deutlich tiefer (Hang), 0 = eben
static int groundBefore(const HouseSpec& spec, glm::vec2 c, glm::vec2 tan, glm::vec2 out, float half, float y) {
    if (!spec.ground) {
        return 0;
    }
    int low = 0;
    for (const float d : {0.35f, 1.0f}) {
        for (const float s : {-1.0f, 0.0f, 1.0f}) {
            const int g = spec.ground(c + tan * (s * half) + out * d, y);
            if (g > 0) {
                return 1;
            }
            low = std::min(low, g);
        }
    }
    return low;
}

// Liegt die Haustür deutlich über dem Gehweg: Podest und Treppe entlang der Wand, mit Geländer
static void doorStairs(Builder& b, const HouseSpec& spec, glm::vec2 centerW, glm::vec2 tanW, glm::vec2 outW, float length, float doorX,
                       float doorHalf, glm::vec3 center, glm::vec3 tangent, glm::vec3 outward) {
    if (!spec.groundY) {
        return;
    }
    const glm::vec2 doorW = centerW + tanW * doorX;
    const float drop = spec.baseY - spec.groundY(doorW + outW * 0.9f);
    if (drop < 0.6f || drop > 3.4f) {
        return;
    }
    constexpr float kTread = 0.29f;
    constexpr float kDepth = 1.45f; // vor den Stufen, die zur Tür selbst gehören
    const int n = std::max(2, static_cast<int>(std::ceil(drop / 0.19f)));
    const float rise = drop / static_cast<float>(n);
    const float half = doorHalf + 0.45f;
    const float run = static_cast<float>(n - 1) * kTread;
    // Zur Seite mit mehr Platz an der Wand; dort muss der Boden ungefähr gleich hoch sein
    float side = doorX > 0.0f ? -1.0f : 1.0f;
    const auto fits = [&](float s) {
        const float end = doorX + s * (half + run);
        return std::abs(end) < length * 0.5f && std::abs(spec.groundY(centerW + tanW * end + outW * 0.9f) - (spec.baseY - drop)) < 0.3f;
    };
    if (!fits(side) && fits(-side)) {
        side = -side;
    }
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const auto at = [&](float x, float y, float z) { return center + tangent * (doorX + side * x) + up * y + outward * z; };
    // Quader aus unterer und oberer Kante (auch schräg für den Handlauf)
    const auto block = [&](float x0, float x1, float z0, float z1, float a0, float a1, float t0, float t1, Role role) {
        const glm::vec3 c[8] = {at(x0, a0, z0), at(x1, a1, z0), at(x1, a1, z1), at(x0, a0, z1),
                                at(x0, t0, z0), at(x1, t1, z0), at(x1, t1, z1), at(x0, t0, z1)};
        const glm::vec3 mid = (c[0] + c[6]) * 0.5f;
        const auto face = [&](int i, int j, int k, int l) {
            glm::vec3 nrm = glm::normalize(glm::cross(c[k] - c[i], c[l] - c[j]));
            if (glm::dot(nrm, (c[i] + c[k]) * 0.5f - mid) < 0.0f) {
                nrm = -nrm;
            }
            if (side > 0.0f) {
                b.quad(c[i], c[j], c[k], c[l], nrm, role);
            } else {
                b.quad(c[l], c[k], c[j], c[i], nrm, role);
            }
        };
        face(4, 5, 6, 7);
        face(0, 1, 5, 4);
        face(2, 3, 7, 6);
        face(3, 0, 4, 7);
        face(1, 2, 6, 5);
    };
    const float foot = -drop - 0.4f;
    block(-half, half, 0.0f, kDepth, foot, foot, 0.0f, 0.0f, Role::Plinth);
    for (int i = 1; i < n; ++i) {
        const float x = half + static_cast<float>(i - 1) * kTread;
        const float top = -rise * static_cast<float>(i);
        block(x, x + kTread, 0.0f, kDepth, foot, foot, top, top, Role::Plinth);
    }
    // Geländer außen: Handlauf am Podest und die Treppe hinab, dazu Pfosten
    const float z0 = kDepth - 0.1f;
    const float z1 = kDepth - 0.06f;
    block(-half + 0.04f, half, z0, z1, 0.88f, 0.88f, 0.93f, 0.93f, Role::Metal);
    block(half, half + run, z0, z1, 0.88f, 0.88f - drop + rise, 0.93f, 0.93f - drop + rise, Role::Metal);
    block(-half + 0.04f, -half + 0.08f, 0.0f, kDepth - 0.06f, 0.88f, 0.88f, 0.93f, 0.93f, Role::Metal);
    for (float x = -half + 0.04f; x < half; x += 0.16f) {
        block(x, x + 0.025f, z0, z1, 0.0f, 0.0f, 0.9f, 0.9f, Role::Metal);
    }
    for (int i = 1; i < n; ++i) {
        const float x = half + (static_cast<float>(i) - 0.5f) * kTread;
        const float top = -rise * static_cast<float>(i);
        block(x, x + 0.025f, z0, z1, top, top, top + 0.9f + rise * 0.5f, top + 0.9f + rise * 0.5f, Role::Metal);
    }
}

// Platz für die Haustür: Mitte der Wand, am Hang die nächste Stelle, vor der der Boden eben ist
template <typename Free>
static float doorSpot(const HouseSpec& spec, glm::vec2 center, glm::vec2 tan, glm::vec2 out, float length, float half, const Free& free) {
    if (!spec.ground || groundBefore(spec, center, tan, out, half, spec.baseY) == 0) {
        return 0.0f;
    }
    const float limit = length * 0.5f - half - 0.4f;
    for (float d = 0.5f; d <= limit; d += 0.5f) {
        for (const float x : {d, -d}) {
            if (free(x) && groundBefore(spec, center + tan * x, tan, out, half, spec.baseY) == 0) {
                return x;
            }
        }
    }
    return 0.0f;
}

float buildHouse(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const HouseStyle& style,
                 int paletteIndex, const HouseSpec& spec) {
    Builder b(body, pieces, kit, paletteIndex, spec);
    Recipe rc = makeRecipe(style, spec);
    const float hx = spec.halfSize.x;
    const float hz = spec.halfSize.y;
    const int floors = std::max(1, spec.floors);
    const bool shop = spec.shopFacade >= 0;
    // Erdgeschoss in Ladenhöhe: auch an Flügeln ohne Laden, damit alle Flügel gleich hoch sind
    const float groundH = (shop || spec.tallGround) ? style.shopFloorHeight : rc.floorH;
    const float wallTop = groundH + static_cast<float>(floors - 1) * rc.floorH;
    auto floorBase = [&](int f) { return f == 0 ? 0.0f : groundH + static_cast<float>(f - 1) * rc.floorH; };
    const glm::vec3 up(0, 1, 0);
    std::vector<Blocker> blockers;

    // Stößt hier ein anderer Flügel an? along: lokal x (vorne/hinten) bzw. z (links/rechts)
    auto coveredLocal = [&](int fi, float along, float half) {
        for (const glm::vec2& s : spec.covered[static_cast<size_t>(fi)]) {
            if (along + half > s.x + 0.01f && along - half < s.y - 0.01f) {
                return true;
            }
        }
        return false;
    };
    // Steht hier ein niedrigerer Flügel davor, dessen Oberkante über y reicht? (y sehr klein = irgendeiner)
    auto belowLocal = [&](int fi, float along, float half, float y) {
        for (const glm::vec3& s : spec.coveredBelow[static_cast<size_t>(fi)]) {
            if (along + half > s.x + 0.01f && along - half < s.y - 0.01f && s.z > y - 0.2f) {
                return true;
            }
        }
        return false;
    };
    // Irgendein Flügel davor (gleich hoch, höher oder niedriger): kein Erker, Turm, Eckquader
    auto coveredAny = [&](int fi, float along, float half) {
        return coveredLocal(fi, along, half) || belowLocal(fi, along, half, -1e9f);
    };
    // Steht an diesem Punkt (lokal x/z) ein freier Block desselben Hauses, der über die Höhe y reicht?
    auto occludedLocal = [&](glm::vec3 p, float y) {
        if (spec.occluders.empty()) {
            return false;
        }
        const glm::vec2 w = spec.center + spec.axisX * p.x + spec.axisY * p.z;
        for (const Occluder& o : spec.occluders) {
            if (pointInPolygon(o.outline, w) && spec.baseY + y < o.top(w) + 0.25f) {
                return true;
            }
        }
        return false;
    };
    // Ganz zugebaut (z. B. Flügel, der genau an seinem Ende an einem anderen hängt)
    std::array<bool, 4> fullyCovered{};
    for (int fi = 0; fi < 4; ++fi) {
        float sum = 0.0f;
        for (const glm::vec2& s : spec.covered[static_cast<size_t>(fi)]) {
            sum += s.y - s.x;
        }
        fullyCovered[static_cast<size_t>(fi)] = sum >= 2.0f * (fi < 2 ? hx : hz) - 0.05f;
    }
    if (rc.bay && (coveredAny(0, rc.bayX, 1.7f) || occludedLocal({rc.bayX - 1.3f, 0, -hz - 0.5f}, floorBase(1)) ||
                   occludedLocal({rc.bayX + 1.3f, 0, -hz - 0.5f}, floorBase(1)))) {
        rc.bay = false;
    }
    if (rc.tower != 0) {
        const float c = static_cast<float>(rc.tower);
        if (coveredAny(0, c * (hx - 1.2f), 2.0f) || coveredAny(rc.tower < 0 ? 2 : 3, -hz + 1.2f, 2.0f) ||
            occludedLocal({c * (hx - 1.2f), 0, -hz + 1.2f}, 0.0f) || occludedLocal({c * (hx - 0.2f), 0, -hz - 0.2f}, 0.0f)) {
            rc.tower = 0;
        }
    }

    // --- Baukörper -----------------------------------------------------------
    b.box({-hx, 0, -hz}, {hx, wallTop, hz}, Role::Wall);
    b.box({-hx - 0.05f, 0, -hz - 0.05f}, {hx + 0.05f, style.plinthHeight, hz + 0.05f}, Role::Plinth);
    if (style.cornices && !rc.timber) {
        for (int f = 1; f < floors; ++f) {
            const float y = floorBase(f) - 0.05f;
            b.box({-hx - 0.09f, y, -hz - 0.09f}, {hx + 0.09f, y + 0.16f, hz + 0.09f}, Role::Accent);
        }
    }
    b.box({-hx - 0.14f, wallTop - 0.22f, -hz - 0.14f}, {hx + 0.14f, wallTop, hz + 0.14f}, Role::Accent);

    // --- Erker (vorne, über die Obergeschosse) --------------------------------
    if (rc.bay) {
        const float bw = 1.3f;
        const float y0 = floorBase(1) - 0.4f;
        const float y1 = wallTop - 0.45f;
        const float zf = -hz - 0.85f;
        b.box({rc.bayX - bw, y0, zf}, {rc.bayX + bw, y1, -hz}, Role::Wall);
        b.box({rc.bayX - bw + 0.2f, y0 - 0.45f, zf + 0.2f}, {rc.bayX + bw - 0.2f, y0, -hz}, Role::Accent); // Konsole
        b.box({rc.bayX - bw - 0.08f, y1, zf - 0.08f}, {rc.bayX + bw + 0.08f, y1 + 0.14f, -hz}, Role::Accent);
        b.slab({{rc.bayX - bw - 0.15f, y1 + 0.14f, zf - 0.2f}, {rc.bayX + bw + 0.15f, y1 + 0.14f, zf - 0.2f},
                {rc.bayX + bw + 0.15f, y1 + 0.9f, -hz}, {rc.bayX - bw - 0.15f, y1 + 0.9f, -hz}},
               0.1f, Role::Roof);
        const glm::vec3 front(rc.bayX, 0, zf);
        for (int f = 1; f < floors; ++f) {
            const float wy = floorBase(f) + style.sillHeight;
            if (wy + 1.8f > y1) {
                continue;
            }
            b.piece(style.windowPiece, onFacade(front, {-1, 0, 0}, {0, 0, -1}, 0.0f, wy));
            for (int side = -1; side <= 1; side += 2) {
                const glm::vec3 out(static_cast<float>(side), 0, 0);
                b.piece("window_small", onFacade({rc.bayX + side * bw, 0, -hz - 0.42f}, glm::cross(-out, up), out,
                                                 0.0f, wy + 0.2f));
            }
        }
        blockers.push_back({rc.bayX - bw, rc.bayX + bw, zf, -hz + 0.1f, y0, y1});
    }

    // --- Eckturm ------------------------------------------------------------------
    float towerTop = 0.0f;
    if (rc.tower != 0) {
        const float c = static_cast<float>(rc.tower);
        const float th = 1.6f;
        const glm::vec2 tc(c * (hx - 1.2f), -hz + 1.2f);
        towerTop = wallTop + 2.8f;
        b.box({tc.x - th, 0, tc.y - th}, {tc.x + th, towerTop, tc.y + th}, Role::Wall);
        b.box({tc.x - th - 0.05f, 0, tc.y - th - 0.05f}, {tc.x + th + 0.05f, style.plinthHeight, tc.y + th + 0.05f},
              Role::Plinth);
        b.box({tc.x - th - 0.15f, towerTop - 0.25f, tc.y - th - 0.15f},
              {tc.x + th + 0.15f, towerTop, tc.y + th + 0.15f}, Role::Accent);
        // spitzes Pyramidendach
        const float o = 0.25f;
        const glm::vec3 apex(tc.x, towerTop + 4.2f, tc.y);
        const glm::vec3 e[4] = {{tc.x - th - o, towerTop, tc.y - th - o}, {tc.x + th + o, towerTop, tc.y - th - o},
                                {tc.x + th + o, towerTop, tc.y + th + o}, {tc.x - th - o, towerTop, tc.y + th + o}};
        for (int i = 0; i < 4; ++i) {
            b.slab({e[i], e[(i + 1) % 4], apex}, 0.08f, Role::Roof);
        }
        // Fenster auf den beiden Außenseiten
        const glm::vec3 outs[2] = {{0, 0, -1}, {c, 0, 0}};
        for (const glm::vec3& out : outs) {
            const glm::vec3 center(tc.x + out.x * th, 0, tc.y + out.z * th);
            const glm::vec3 tangent = glm::cross(-out, up);
            for (int f = 0; f < floors; ++f) {
                b.piece(f == 0 && rc.arched ? style.archWindowPiece : style.windowPiece,
                        onFacade(center, tangent, out, 0.0f, floorBase(f) + std::max(style.sillHeight, 0.9f)));
            }
            b.piece("window_small", onFacade(center, tangent, out, 0.0f, wallTop + 0.6f));
        }
        blockers.push_back({tc.x - th, tc.x + th, tc.y - th, tc.y + th, 0.0f, towerTop});
    }

    // --- Eckquader ------------------------------------------------------------------
    if (rc.quoins) {
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                const bool xFree = !spec.attached[sx < 0 ? 2 : 3];
                const bool zFree = !spec.attached[sz < 0 ? 0 : 1];
                if (!xFree || !zFree || (rc.tower == sx && sz < 0)) {
                    continue;
                }
                // Ecke, an der ein anderer Flügel anschließt: keine Eckquader
                if (coveredAny(sz < 0 ? 0 : 1, static_cast<float>(sx) * hx, 0.7f) ||
                    coveredAny(sx < 0 ? 2 : 3, static_cast<float>(sz) * hz, 0.7f)) {
                    continue;
                }
                int k = 0;
                for (float y = style.plinthHeight + 0.05f; y + 0.36f < wallTop - 0.25f; y += 0.44f, ++k) {
                    const float lx = (k % 2 == 0) ? 0.55f : 0.32f;
                    const float lz = (k % 2 == 0) ? 0.32f : 0.55f;
                    const float fx = static_cast<float>(sx);
                    const float fz = static_cast<float>(sz);
                    b.box({fx * (hx - lx), y, fz * (hz - lz)}, {fx * (hx + 0.03f), y + 0.36f, fz * (hz + 0.03f)},
                          Role::Quoin);
                }
            }
        }
    }

    // --- Fassaden ----------------------------------------------------------------
    struct FacadeInfo {
        glm::vec3 center;
        glm::vec3 outward;
        float length;
    };
    const FacadeInfo facades[4] = {
        {{0, 0, -hz}, {0, 0, -1}, 2 * hx}, // vorne
        {{0, 0, hz}, {0, 0, 1}, 2 * hx},   // hinten
        {{-hx, 0, 0}, {-1, 0, 0}, 2 * hz}, // links
        {{hx, 0, 0}, {1, 0, 0}, 2 * hz},   // rechts
    };
    const float windowHalf = halfWidthOf(kit.piece(style.windowPiece), 0.6f);
    const KitPiece* shutter = style.shutterPiece.empty() ? nullptr : kit.piece(style.shutterPiece);
    const float shutterHalf = halfWidthOf(shutter, windowHalf);
    const float shopHalf = halfWidthOf(kit.piece(style.shopfrontPiece), 1.3f);
    // Lokal (x/z im Rahmen des Hauses) -> Welt x/z
    auto worldOf = [&](glm::vec3 p) { return spec.center + spec.axisX * p.x + spec.axisY * p.z; };
    auto worldDir = [&](glm::vec3 d) { return spec.axisX * d.x + spec.axisY * d.z; };
    auto blocked = [&](glm::vec3 p) {
        for (const Blocker& bl : blockers) {
            if (bl.contains(p, windowHalf)) {
                return true;
            }
        }
        return false;
    };
    // Stelle x (entlang der Fassade, wie beim Verteilen der Fenster) hinter einem anderen Flügel?
    // y: Unterkante dessen, was hier hin soll; ein niedrigerer Flügel verdeckt nur bis zu seiner Oberkante
    auto coveredAt = [&](int fi, float x, float half, float y = -1e9f) {
        const auto f = static_cast<size_t>(fi);
        const glm::vec3 tangent = glm::cross(-facades[fi].outward, up);
        const glm::vec3 p = facades[fi].center + tangent * x;
        // Freier Block davor (knapp vor der Wand gemessen, Mitte und beide Ränder)
        if (!spec.occluders.empty()) {
            const glm::vec3 front = p + facades[fi].outward * 0.25f;
            for (float s : {-half, 0.0f, half}) {
                if (occludedLocal(front + tangent * s, y < -1e8f ? 0.0f : y)) {
                    return true;
                }
            }
        }
        if (spec.covered[f].empty() && spec.coveredBelow[f].empty()) {
            return false;
        }
        const float along = fi < 2 ? p.x : p.z;
        return coveredLocal(fi, along, half) || belowLocal(fi, along, half, y);
    };

    // Öffnungen je Fassade (x0, x1, y0, y1), um die der Efeu später herumwächst
    std::array<std::vector<glm::vec4>, 4> facadeOpenings;

    // Fensterachsen je Fassade: einzeln oder in Zweiergruppen (leer = angebaute Wand)
    std::array<std::vector<float>, 4> facadeXs;
    std::array<bool, 4> facadePaired{};
    for (int fi = 0; fi < 4; ++fi) {
        const auto fs = static_cast<size_t>(fi);
        if (spec.attached[fs]) {
            continue;
        }
        const FacadeInfo& fa = facades[fi];
        facadePaired[fs] = rc.paired && fa.length >= 6.0f;
        if (facadePaired[fs]) {
            for (float g : distribute(fa.length, style.windowMargin + 0.7f, style.windowSpacing * 1.75f, 4.0f)) {
                facadeXs[fs].push_back(g - 0.72f);
                facadeXs[fs].push_back(g + 0.72f);
            }
        } else {
            facadeXs[fs] = distribute(fa.length, style.windowMargin, style.windowSpacing, 2.0f * windowHalf + 0.4f);
        }
    }

    // --- Räume hinter den Fenstern ----------------------------------------------------
    // Pro Geschoss und Fassade werden nebeneinanderliegende Fenster zu Räumen zusammengefasst
    // (1–3 Fenster je Raum). Die Räume an den Hausecken gehören zu beiden Fassaden: durch die
    // Fenster um die Ecke sieht man in denselben Raum.
    struct RoomPlan {
        std::vector<glm::vec2> intervals; // je Raum: von–bis entlang der Fassade
        std::vector<int> groupOf;         // je Fenster: Raum-Nummer
    };
    auto planRooms = [&](int fi, int f) {
        RoomPlan p;
        const auto fs = static_cast<size_t>(fi);
        const std::vector<float>& xs = facadeXs[fs];
        if (xs.empty()) {
            return p;
        }
        const size_t unit = facadePaired[fs] ? 2 : 1;
        uint32_t k = 0;
        int g = 0;
        for (size_t i = 0; i < xs.size(); ++g) {
            const float r = rand01(spec.seed * 31u + static_cast<uint32_t>(fi) * 7u + static_cast<uint32_t>(f) * 131u, k++);
            const size_t units = r < 0.5f ? 1 : (r < 0.85f ? 2 : 3);
            const size_t n = std::min(units * unit, xs.size() - i);
            for (size_t j = 0; j < n; ++j) {
                p.groupOf.push_back(g);
            }
            i += n;
        }
        const float half = facades[fi].length * 0.5f;
        for (int gi = 0; gi < g; ++gi) {
            size_t first = xs.size();
            size_t last = 0;
            for (size_t i = 0; i < xs.size(); ++i) {
                if (p.groupOf[i] == gi) {
                    first = std::min(first, i);
                    last = std::max(last, i);
                }
            }
            const float lo = first == 0 ? -half : (xs[first - 1] + xs[first]) * 0.5f;
            const float hi = last + 1 == xs.size() ? half : (xs[last] + xs[last + 1]) * 0.5f;
            p.intervals.push_back({lo, hi});
        }
        return p;
    };
    std::vector<std::array<RoomPlan, 4>> roomPlans(static_cast<size_t>(floors));
    for (int f = 0; f < floors; ++f) {
        for (int fi = 0; fi < 4; ++fi) {
            roomPlans[static_cast<size_t>(f)][static_cast<size_t>(fi)] = planRooms(fi, f);
        }
    }
    // Raum für Fenster i der Fassade fi im Geschoss f (siehe PiecePlacement::room)
    auto roomFor = [&](int fi, int f, size_t i, float x) {
        const std::array<RoomPlan, 4>& plans = roomPlans[static_cast<size_t>(f)];
        const RoomPlan& plan = plans[static_cast<size_t>(fi)];
        const int g = plan.groupOf[i];
        const glm::vec2 iv = plan.intervals[static_cast<size_t>(g)];
        const int groups = static_cast<int>(plan.intervals.size());
        const FacadeInfo& fa = facades[fi];
        const glm::vec3 tangent = glm::cross(-fa.outward, up);
        const float perpendicular = (fi < 2 ? hz : hx); // halbe Haustiefe hinter dieser Fassade
        float depth = std::min(3.6f, std::max(2.0f, perpendicular));
        uint32_t mask = 1u << fi;
        uint32_t key = 200u + static_cast<uint32_t>(fi) * 32u + static_cast<uint32_t>(g);
        for (int e = -1; e <= 1; e += 2) {
            if (!((e < 0 && g == 0) || (e > 0 && g == groups - 1))) {
                continue;
            }
            // Ecke: welche Fassade stößt hier an, und welcher ihrer Räume liegt in dieser Ecke?
            const glm::vec3 corner = fa.center + tangent * (static_cast<float>(e) * fa.length * 0.5f);
            const int adj = std::abs(tangent.x) > 0.5f ? (corner.x < 0.0f ? 2 : 3) : (corner.z < 0.0f ? 0 : 1);
            const RoomPlan& other = plans[static_cast<size_t>(adj)];
            if (other.intervals.empty()) {
                continue;
            }
            const glm::vec3 adjTangent = glm::cross(-facades[adj].outward, up);
            const float along = glm::dot(corner - facades[adj].center, adjTangent);
            const glm::vec2 adjIv = along < 0.0f ? other.intervals.front() : other.intervals.back();
            depth = adjIv.y - adjIv.x;
            mask |= 1u << adj;
            key = 100u + (corner.x > 0.0f ? 1u : 0u) + (corner.z > 0.0f ? 2u : 0u);
            break;
        }
        const uint32_t id = hash32(spec.seed * 2246822519u + static_cast<uint32_t>(f) * 977u + key) & 0xFFFFu;
        const float code = 1.0f + static_cast<float>(fi) + 4.0f * static_cast<float>(mask) + 64.0f * static_cast<float>(id);
        return glm::vec4(iv.x - x, iv.y - x, depth, code);
    };

    for (int fi = 0; fi < 4; ++fi) {
        if (spec.attached[static_cast<size_t>(fi)]) {
            continue; // Nachbarhaus: geschlossene Wand
        }
        const FacadeInfo& fa = facades[fi];
        const glm::vec3 tangent = glm::cross(-fa.outward, up);
        auto local = [&](float x, float y) { return fa.center + tangent * x + up * y; };

        const std::vector<float>& xs = facadeXs[static_cast<size_t>(fi)];
        const bool pairedHere = facadePaired[static_cast<size_t>(fi)];
        const float gap = xs.size() > 1 ? xs[1] - xs[0] : fa.length;
        const bool roomForShutters = shutter && !pairedHere && gap >= 2.0f * shutterHalf + 0.15f;
        const bool hasDoor = fi == static_cast<int>(Facade::Front) && spec.door && !style.doorPiece.empty();
        const bool shopHere = fi == spec.shopFacade;
        auto& openings = facadeOpenings[static_cast<size_t>(fi)];

        // Fenster des Spielers an dieser Wand; automatische Teile weichen ihnen (Lage in der Welt)
        const glm::vec2 centerW = worldOf(fa.center);
        const glm::vec2 outW = worldDir(fa.outward);
        const glm::vec2 tanW = worldDir(tangent);
        const WallEdits we = collectWall(spec.edits, kit, style, centerW, outW, tanW, fa.length);
        auto offAuto = [&](float x, float y, float half, glm::vec2 height) {
            return suppressedAuto(spec.edits, we, centerW + tanW * x, outW, x, y, half, height.x, height.y);
        };
        auto reportAuto = [&](float x, float y, OpeningKind kind, const std::string& piece, bool sh, bool fl, bool bal) {
            if (spec.report == nullptr) {
                return;
            }
            const KitPiece* p = kit.piece(piece);
            FacadeOpening o;
            o.window.pos = centerW + tanW * x;
            o.window.normal = outW;
            o.window.y = y;
            o.window.kind = kind;
            o.window.shutters = sh;
            o.window.flowerbox = fl;
            o.window.balcony = bal;
            o.halfWidth = halfWidthOf(p, 0.6f);
            const glm::vec2 h = pieceHeight(p, 1.8f);
            o.bottom = h.x;
            o.top = h.y;
            spec.report->openings.push_back(o);
        };
        if (spec.report != nullptr && !fullyCovered[static_cast<size_t>(fi)]) {
            spec.report->walls.push_back(
                {centerW - tanW * (fa.length * 0.5f), centerW + tanW * (fa.length * 0.5f), outW, wallTop});
        }
        placeOwn(b, kit, style, we, fa.center, tangent, fa.outward,
                 [&](float x, float half, float y) { return blocked(local(x, y + 0.5f)) || coveredAt(fi, x, half + 0.05f, y); },
                 spec.report, &openings);

        const float doorHalf = halfWidthOf(kit.piece(style.doorPiece), 0.7f);
        const float doorX = !hasDoor ? 0.0f : doorSpot(spec, centerW, tanW, outW, fa.length, doorHalf, [&](float x) {
            return !blocked(local(x, 0.5f)) && !coveredAt(fi, x, 1.0f);
        });
        std::vector<float> plain; // Plätze ohne Schaufenster, weil dort der Hang liegt: normales Fenster
        if (shopHere) {
            const std::vector<float> shops = distribute(fa.length, shopHalf + 0.5f, style.shopfrontSpacing,
                                                        2.0f * shopHalf + 0.3f);
            for (float x : shops) {
                if ((hasDoor && std::abs(x - doorX) < shopHalf + 0.8f) || blocked(local(x, 0.5f)) ||
                    coveredAt(fi, x, shopHalf + 0.2f) || offAuto(x, 0.0f, shopHalf, glm::vec2(0.0f, 3.3f))) {
                    continue;
                }
                if (groundBefore(spec, centerW + tanW * x, tanW, outW, shopHalf, spec.baseY) != 0) {
                    plain.push_back(x);
                    continue;
                }
                b.piece(style.shopfrontPiece, onFacade(fa.center, tangent, fa.outward, x, 0.0f));
                b.piece(style.awningPiece, onFacade(fa.center, tangent, fa.outward, x, 2.62f));
                openings.push_back({x - shopHalf, x + shopHalf, 0.0f, 3.3f});
            }
        }
        const glm::vec2 doorH = pieceHeight(kit.piece(style.doorPiece), 2.4f);
        if (hasDoor && !blocked(local(doorX, 0.5f)) && !coveredAt(fi, doorX, 1.0f) &&
            !offAuto(doorX, 0.0f, doorHalf, doorH)) {
            b.piece(style.doorPiece, onFacade(fa.center, tangent, fa.outward, doorX, 0.0f));
            openings.push_back({doorX - 0.8f, doorX + 0.8f, 0.0f, 3.4f});
            doorStairs(b, spec, centerW, tanW, outW, fa.length, doorX, doorHalf, fa.center, tangent, fa.outward);
            reportAuto(doorX, 0.0f, OpeningKind::Door, style.doorPiece, false, false, false);
        }

        for (int f = shopHere && plain.empty() ? 1 : 0; f < floors; ++f) {
            const bool ground = f == 0;
            const bool top = f == floors - 1 && f > 0;
            std::string windowName = style.windowPiece;
            if (ground && rc.arched && !style.archWindowPiece.empty()) {
                windowName = style.archWindowPiece;
            } else if (top && rc.smallTop) {
                windowName = "window_small";
            }
            const float y = floorBase(f) + std::max(style.sillHeight, ground ? style.plinthHeight + 0.35f : 0.0f);
            const std::vector<float>& row = ground && shopHere ? plain : xs;
            for (size_t i = 0; i < row.size(); ++i) {
                const float x = row[i];
                if (ground && groundBefore(spec, centerW + tanW * x, tanW, outW, windowHalf, spec.baseY + y) > 0) {
                    continue; // läge in der Erde
                }
                if (hasDoor && ground && std::abs(x - doorX) < 0.9f + windowHalf) {
                    continue; // Platz für die Tür
                }
                if (blocked(local(x, y))) {
                    continue; // hinter Erker oder Turm
                }
                if (coveredAt(fi, x, std::max(windowHalf, shutterHalf) + 0.15f, y)) {
                    continue; // hier schließt ein anderer Flügel an (bei niedrigeren: nur unter seinem Dach)
                }
                const glm::vec2 wh = pieceHeight(kit.piece(windowName), 1.8f);
                if (offAuto(x, y, windowHalf + 0.1f, wh)) {
                    continue; // vom Spieler entfernt oder von einem eigenen Fenster verdrängt
                }
                b.piece(windowName, onFacade(fa.center, tangent, fa.outward, x, y), roomFor(fi, f, i, x));
                openings.push_back({x - windowHalf - 0.05f, x + windowHalf + 0.05f, y - 0.15f, y + wh.y});

                // Balkon (vorne, Obergeschosse, abwechselnd wenn eng); dann keine Läden/Blumen am Fenster
                const bool balconyHere = rc.balconies && fi == static_cast<int>(Facade::Front) && !ground &&
                                         !top && ((gap >= 2.8f) || ((i + static_cast<size_t>(f)) % 2 == 0)) &&
                                         !pairedHere && !coveredAt(fi, x, 1.4f, floorBase(f) - 0.6f);
                const bool fitsAtCorner = std::abs(x) + shutterHalf <= fa.length * 0.5f - 0.05f;
                const bool shutterHere =
                    !balconyHere && roomForShutters && fitsAtCorner && windowName == style.windowPiece &&
                    rand01(spec.seed, static_cast<uint32_t>(fi), static_cast<uint32_t>(f), static_cast<uint32_t>(i)) <
                        style.shutterChance;
                const bool flowerHere = !balconyHere && !style.flowerBoxPiece.empty() && windowName != "window_small" &&
                                        rand01(spec.seed + 99u, static_cast<uint32_t>(fi), static_cast<uint32_t>(f),
                                               static_cast<uint32_t>(i)) < style.flowerBoxChance;
                const OpeningKind kind = windowName == "window_small"                                    ? OpeningKind::Small
                                         : (windowName == style.archWindowPiece && windowName != style.windowPiece) ? OpeningKind::Arch
                                                                                                         : OpeningKind::Tall;
                reportAuto(x, y, kind, windowName, shutterHere, flowerHere, balconyHere);
                if (balconyHere) {
                    b.piece(style.balconyPiece, onFacade(fa.center, tangent, fa.outward, x, floorBase(f) + 0.02f));
                    openings.push_back({x - 1.35f, x + 1.35f, floorBase(f) - 0.5f, floorBase(f) + 1.1f});
                    continue;
                }
                if (shutterHere) {
                    b.piece(style.shutterPiece, onFacade(fa.center, tangent, fa.outward, x, y));
                }
                if (flowerHere) {
                    b.piece(style.flowerBoxPiece, onFacade(fa.center, tangent, fa.outward, x, y - 0.30f));
                }
            }

            // Fachwerk in den Obergeschossen: Riegel, Ständer, Streben
            if (rc.timber && !ground) {
                const float fb = floorBase(f);
                const float ft = (f == floors - 1) ? wallTop - 0.22f : floorBase(f + 1) - 0.05f;
                const float half = fa.length * 0.5f;
                auto beamPart = [&](float u0, float u1, float v0, float v1) {
                    b.box(local(u0, v0) + fa.outward * 0.0f, local(u1, v1) + fa.outward * 0.05f, Role::Timber);
                };
                // Balken, an eigenen Fenstern des Spielers unterbrochen
                auto beam = [&](float u0, float u1, float v0, float v1) {
                    splitBeam(we.rects, u0, u1, v0, v1, u1 - u0 > v1 - v0, beamPart);
                };
                beam(-half, half, fb, fb + 0.18f);                 // Schwelle
                beam(-half, half, y - 0.16f, y - 0.04f);           // Brüstungsriegel
                beam(-half, half, ft - 0.16f, ft);                 // Rähm
                std::vector<float> posts = {-half + 0.06f, half - 0.06f};
                for (float x : xs) {
                    posts.push_back(x - windowHalf - 0.12f);
                    posts.push_back(x + windowHalf + 0.12f);
                }
                for (const glm::vec4& r : we.rects) {
                    if (r.z < ft && r.w > fb) {
                        posts.push_back(std::max(-half + 0.06f, r.x - 0.1f));
                        posts.push_back(std::min(half - 0.06f, r.y + 0.1f));
                    }
                }
                std::sort(posts.begin(), posts.end());
                for (float p : posts) {
                    if (!blocked(local(p, fb + 1.0f))) {
                        beam(p - 0.07f, p + 0.07f, fb, ft);
                    }
                }
                // Streben in breiten Feldern zwischen den Ständern
                for (size_t i = 0; i + 1 < posts.size(); ++i) {
                    const float u0 = posts[i] + 0.07f;
                    const float u1 = posts[i + 1] - 0.07f;
                    if (u1 - u0 < 0.8f || blocked(local((u0 + u1) * 0.5f, fb + 1.0f))) {
                        continue;
                    }
                    // Keine Strebe über ein Fenster (Feld zwischen den Fensterständern)
                    bool overWindow = false;
                    for (float wx : xs) {
                        if (wx > u0 - windowHalf && wx < u1 + windowHalf) {
                            overWindow = true;
                            break;
                        }
                    }
                    for (const glm::vec4& r : we.rects) {
                        overWindow = overWindow || (r.x < u1 && r.y > u0 && r.z < ft && r.w > fb);
                    }
                    if (overWindow) {
                        continue;
                    }
                    const glm::vec3 o = fa.outward * 0.05f;
                    const bool flip = (i % 2) == 1;
                    const float a0 = flip ? u1 : u0;
                    const float a1 = flip ? u0 : u1;
                    b.slab({local(a0 - 0.08f, fb + 0.18f) + o, local(a0 + 0.08f, fb + 0.18f) + o,
                            local(a1 + 0.08f, ft - 0.16f) + o, local(a1 - 0.08f, ft - 0.16f) + o},
                           0.05f, Role::Timber);
                }
            }
        }
    }

    // --- Efeu: wächst vom Boden an freien Fassaden hoch, um Öffnungen herum -----------
    for (int fi = 0; fi < 4; ++fi) {
        const auto fu = static_cast<uint32_t>(fi);
        if (spec.attached[static_cast<size_t>(fi)] || fi == spec.shopFacade ||
            rand01(spec.seed, 500u + fu) >= style.ivyChance) {
            continue;
        }
        const FacadeInfo& fa = facades[fi];
        if (fa.length < 3.0f) {
            continue;
        }
        const glm::vec3 tangent = glm::cross(-fa.outward, up);
        const auto& openings = facadeOpenings[static_cast<size_t>(fi)];
        const glm::vec2 centerW = worldOf(fa.center);
        const glm::vec2 outW = worldDir(fa.outward);
        const glm::vec2 tanW = worldDir(tangent);
        // Darf hier ein Efeu-Büschel sitzen? (nicht über Fenster, Tür, Erker, Turm, Hauskante, nicht wegradiert)
        auto inOpening = [&](float x, float y) {
            if (std::abs(x) > fa.length * 0.5f - 0.3f || blocked(fa.center + tangent * x + up * y) ||
                coveredAt(fi, x, 0.5f, spec.occluders.empty() ? -1e9f : y) ||
                decoErased(spec.edits, centerW + tanW * x, outW, y)) {
                return true;
            }
            for (const glm::vec4& o : openings) {
                if (x > o.x - 0.2f && x < o.y + 0.2f && y > o.z - 0.25f && y < o.w + 0.1f) {
                    return true;
                }
            }
            return false;
        };

        const int starts = fa.length > 8.0f ? 2 : 1;
        for (int s = 0; s < starts; ++s) {
            const auto su = static_cast<uint32_t>(s);
            float x = (rand01(spec.seed, 600u + fu, su) - 0.5f) * (fa.length - 1.0f);
            const float maxH = wallTop * (0.45f + 0.5f * rand01(spec.seed, 610u + fu, su)) - 0.3f;
            int placed = 0;
            for (int step = 0; step < 60 && placed < 70; ++step) {
                const float y = 0.15f + static_cast<float>(step) * 0.3f;
                if (y > maxH) {
                    break;
                }
                const auto st = static_cast<uint32_t>(step);
                x += (rand01(spec.seed, 620u + fu, su, st) - 0.5f) * 0.35f;
                const float spread = 0.2f + 1.0f * (y / std::max(maxH, 0.1f));
                for (int k = 0; k < 3; ++k) {
                    const float px = k == 0 ? x : x + (rand01(spec.seed, 630u + fu, su * 97u + st, static_cast<uint32_t>(k)) - 0.5f) * 2.0f * spread;
                    if (k > 0 && rand01(spec.seed, 640u + fu, su * 97u + st, static_cast<uint32_t>(k)) < 0.4f) {
                        continue;
                    }
                    if (inOpening(px, y)) {
                        continue;
                    }
                    const float roll = (rand01(spec.seed, 650u + fu, su * 97u + st, static_cast<uint32_t>(k)) - 0.5f) * 1.2f;
                    const float scale = 0.8f + 0.5f * rand01(spec.seed, 660u + fu, su * 97u + st, static_cast<uint32_t>(k));
                    glm::mat4 m = onFacade(fa.center, tangent, fa.outward, px, y);
                    m = glm::rotate(m, roll, glm::vec3(0, 0, 1));
                    m = glm::scale(m, glm::vec3(scale));
                    b.piece("ivy_patch", m);
                    ++placed;
                }
            }
        }
    }

    // --- Deko des Spielers: Efeu, Eiszapfen, Blumenkästen ----------------------------------
    if (spec.edits != nullptr && !spec.edits->deco.empty()) {
        for (int fi = 0; fi < 4; ++fi) {
            if (fullyCovered[static_cast<size_t>(fi)]) {
                continue;
            }
            const FacadeInfo& fa = facades[fi];
            const glm::vec3 tangent = glm::cross(-fa.outward, up);
            placeDeco(
                b, spec.edits, style, worldOf(fa.center), worldDir(fa.outward), worldDir(tangent), fa.length, wallTop,
                fa.center, tangent, fa.outward,
                [&](float x, float y) { return blocked(fa.center + tangent * x + up * y) || coveredAt(fi, x, 0.2f, y); },
                &facadeOpenings[static_cast<size_t>(fi)]);
        }
    }

    // --- Eiszapfen: hängen in Abschnitten von 1,2 m an einer Kante (a -> b, lokal), nicht überall ---
    // fi >= 0: Eiszapfen an dieser Fassade auslassen, wo ein anderer Flügel anstößt
    auto icicleRow = [&](glm::vec3 a, glm::vec3 c, glm::vec3 outward, float chance, uint32_t salt, int fi = -1) {
        const float len = glm::length(c - a);
        const int n = static_cast<int>(std::floor(len / 1.2f));
        if (n <= 0) {
            return;
        }
        const glm::vec3 dir = (c - a) / len;
        const glm::vec3 tangent = glm::cross(up, outward);
        const float start = (len - static_cast<float>(n) * 1.2f) * 0.5f + 0.6f;
        for (int i = 0; i < n; ++i) {
            const auto iu = static_cast<uint32_t>(i);
            if (rand01(spec.seed, 900u + salt, iu) >= chance) {
                continue;
            }
            const glm::vec3 p = a + dir * (start + 1.2f * static_cast<float>(i));
            if (fi >= 0 && coveredLocal(fi, fi < 2 ? p.x : p.z, 0.6f)) {
                continue;
            }
            if (occludedLocal(p + outward * 0.1f, p.y)) {
                continue; // hängt in einem freien Block
            }
            if (decoErased(spec.edits, worldOf(p), worldDir(outward), p.y - 0.25f)) {
                continue; // vom Spieler wegradiert
            }
            const glm::mat4 m(glm::vec4(tangent, 0), glm::vec4(up, 0), glm::vec4(outward, 0), glm::vec4(p, 1));
            b.piece(rand01(spec.seed, 950u + salt, iu) < 0.5f ? "icicles" : "icicles_b", m);
        }
    };
    // Teile von [lo, hi] entlang einer Fassade, an denen kein anderer Flügel anstößt
    auto freeRanges = [&](int fi, float lo, float hi) {
        std::vector<glm::vec2> ranges = {{lo, hi}};
        for (const glm::vec2& s : spec.covered[static_cast<size_t>(fi)]) {
            std::vector<glm::vec2> next;
            for (const glm::vec2& r : ranges) {
                if (s.y <= r.x || s.x >= r.y) {
                    next.push_back(r);
                    continue;
                }
                if (s.x > r.x) next.push_back({r.x, s.x});
                if (s.y < r.y) next.push_back({s.y, r.y});
            }
            ranges = std::move(next);
        }
        std::vector<glm::vec2> out;
        for (const glm::vec2& r : ranges) {
            if (r.y - r.x > 0.15f) {
                out.push_back(r);
            }
        }
        return out;
    };

    // --- Dach ------------------------------------------------------------------
    RoofFaces roofFaces; // Dachflächen für Aufbauten und das Dach-Werkzeug
    b.recordRoof(&roofFaces);
    if (rc.roof == RoofKind::Flat) {
        b.setMaterialOverride(Material::Gravel); // Flachdach: Kies
        b.box({-hx, wallTop, -hz}, {hx, wallTop + 0.12f, hz}, Role::Plinth);
        b.setMaterialOverride(std::nullopt);
        b.addRoofFace({{-hx, wallTop + 0.12f, -hz}, {hx, wallTop + 0.12f, -hz}, {hx, wallTop + 0.12f, hz},
                       {-hx, wallTop + 0.12f, hz}},
                      {0, 1, 0});
        const float t = 0.3f; // Attika rundherum
        // Schnee auf dem Flachdach, innerhalb der Attika (wo ein Flügel ganz anschließt: bis an die Kante)
        auto inset = [&](int fi) { return fullyCovered[static_cast<size_t>(fi)] ? 0.0f : t; };
        b.box({-hx + inset(2), wallTop + 0.12f, -hz + inset(0)}, {hx - inset(3), wallTop + 0.30f, hz - inset(1)}, Role::Snow);
        // Eiszapfen an der Attika (vorne und hinten, seltener als an Traufen)
        icicleRow({-hx, wallTop + 0.6f, -hz - 0.12f}, {hx, wallTop + 0.6f, -hz - 0.12f}, {0, 0, -1}, 0.35f, 1u, 0);
        icicleRow({-hx, wallTop + 0.6f, hz + 0.12f}, {hx, wallTop + 0.6f, hz + 0.12f}, {0, 0, 1}, 0.35f, 2u, 1);
        // Attika: nicht dort, wo ein anderer Flügel anschließt (das Dach geht dort durch)
        for (const glm::vec2& r : freeRanges(0, -hx - 0.1f, hx + 0.1f)) {
            b.box({r.x, wallTop, -hz - 0.1f}, {r.y, wallTop + 0.6f, -hz + t}, Role::Accent);
        }
        for (const glm::vec2& r : freeRanges(1, -hx - 0.1f, hx + 0.1f)) {
            b.box({r.x, wallTop, hz - t}, {r.y, wallTop + 0.6f, hz + 0.1f}, Role::Accent);
        }
        for (const glm::vec2& r : freeRanges(2, -hz + t, hz - t)) {
            b.box({-hx - 0.1f, wallTop, r.x}, {-hx + t, wallTop + 0.6f, r.y}, Role::Accent);
        }
        for (const glm::vec2& r : freeRanges(3, -hz + t, hz - t)) {
            b.box({hx - t, wallTop, r.x}, {hx + 0.1f, wallTop + 0.6f, r.y}, Role::Accent);
        }
        // Fläche für Dachaufbauten (auf dem Dachgeschoss, falls es eins gibt)
        float deckY = wallTop + 0.12f;
        float deckX = hx - t - 0.3f;
        float deckZ = hz - t - 0.3f;
        if (spec.attic && hx > 3.5f && hz > 3.5f) {
            const float s = 1.8f; // Dachgeschoss zurückgesetzt
            b.box({-hx + s, wallTop, -hz + s}, {hx - s, wallTop + 2.7f, hz - s}, Role::Wall);
            b.box({-hx + s - 0.2f, wallTop + 2.7f, -hz + s - 0.2f}, {hx - s + 0.2f, wallTop + 2.9f, hz - s + 0.2f},
                  Role::Plinth);
            b.box({-hx + s, wallTop + 2.9f, -hz + s}, {hx - s, wallTop + 3.02f, hz - s}, Role::Snow);
            for (float x : distribute(2.0f * (hx - s), 1.0f, 2.4f, 1.6f)) {
                b.piece("window_small", onFacade({0, 0, -hz + s}, {-1, 0, 0}, {0, 0, -1}, x, wallTop + 0.9f));
            }
            deckY = wallTop + 2.9f;
            deckX = hx - s - 0.3f;
            deckZ = hz - s - 0.3f;
            b.addRoofFace({{-hx + s, deckY, -hz + s}, {hx - s, deckY, -hz + s}, {hx - s, deckY, hz - s},
                           {-hx + s, deckY, hz - s}},
                          {0, 1, 0});
        }
        if (!spec.noRooftop) {
            buildRooftop(b, style, spec, deckY, deckX, deckZ);
        }
        b.recordRoof(nullptr);
        finishRoof(b, style, spec.edits, spec.report, roofFaces);
        return wallTop + 0.12f; // Oberkante des Kiesdachs (darauf kann ein weiterer Baukörper stehen)
    }

    const bool alongX = roofAlongX(rc, spec);
    const float halfAlong = alongX ? hx : hz;
    const float halfAcross = alongX ? hz : hx;
    // (entlang, quer, Höhe) -> lokal (x, y, z)
    auto L = [&](float along, float across, float y) {
        return alongX ? glm::vec3(along, y, across) : glm::vec3(across, y, along);
    };
    const float tanPitch = std::tan(glm::radians(style.roofPitchDeg));
    const float o = style.roofOverhang;
    const float th = style.roofThickness;
    float ridgeY = wallTop;
    std::function<float(float)> surfaceY; // Dachhöhe über einem Punkt quer zum First

    // Enden des Dachs entlang des Firsts (0 = negative Seite, 1 = positive). Bei zusammengesetzten Häusern
    // läuft ein Ende in den Nachbarflügel hinein (offen: keine Giebelwand, kein Walm) oder quert ihn ganz.
    const float sgn[2] = {-1.0f, 1.0f};
    const int endFacade[2] = {alongX ? 2 : 0, alongX ? 3 : 1};
    const int sideFacade[2] = {alongX ? 0 : 2, alongX ? 1 : 3}; // Traufseiten (quer -/+)
    float aw[2] = {-halfAlong, halfAlong}; // Wand (bzw. Ende der Verlängerung) entlang
    bool open[2] = {false, false};
    bool extended[2] = {false, false};
    for (int e = 0; e < 2; ++e) {
        const auto f = static_cast<size_t>(endFacade[e]);
        if (spec.roofReach[f] > 0.0f) {
            aw[e] += sgn[e] * spec.roofReach[f];
            open[e] = !spec.roofCross[f];
            extended[e] = true;
        }
    }

    if (rc.roof == RoofKind::Mansard) {
        const float lowTan = std::tan(glm::radians(70.0f));
        const float hb = std::min(2.6f, halfAcross * lowTan * 0.6f);
        const float d = hb / lowTan;
        const float bC = halfAcross - d;
        const float yb = wallTop + hb;
        const float upTan = std::tan(glm::radians(20.0f));
        const float ridgeH2 = bC * upTan;
        const float eo = 0.12f;
        float eA[2];  // Traufe entlang
        float bAl[2]; // Knick entlang
        float r[2];   // Firstenden
        for (int e = 0; e < 2; ++e) {
            const bool toNeighbour = !extended[e] && spec.attached[static_cast<size_t>(endFacade[e])];
            eA[e] = open[e] ? aw[e] : aw[e] + sgn[e] * (toNeighbour ? 0.0f : eo); // kein Überstand zum Nachbarn
            bAl[e] = open[e] ? aw[e] : aw[e] - sgn[e] * d;
            r[e] = open[e] ? aw[e] : bAl[e] - sgn[e] * bC;
        }
        if (r[0] > r[1] - 0.1f) {
            const float mid = (r[0] + r[1]) * 0.5f;
            r[0] = mid - 0.05f;
            r[1] = mid + 0.05f;
        }
        auto E = [&](int e, float c) {
            const bool toNeighbour = spec.attached[static_cast<size_t>(sideFacade[c > 0.0f ? 1 : 0])];
            return L(eA[e], c * (halfAcross + (toNeighbour ? 0.0f : eo)), wallTop - 0.05f);
        };
        auto B = [&](int e, float c) { return L(bAl[e], c * bC, yb); };
        // steiler unterer Teil
        b.slab({E(0, -1), E(1, -1), B(1, -1), B(0, -1)}, th, Role::Roof);
        b.slab({E(1, 1), E(0, 1), B(0, 1), B(1, 1)}, th, Role::Roof);
        if (!open[0]) {
            b.slab({E(0, 1), E(0, -1), B(0, -1), B(0, 1)}, th, Role::Roof);
        }
        if (!open[1]) {
            b.slab({E(1, -1), E(1, 1), B(1, 1), B(1, -1)}, th, Role::Roof);
        }
        // flacher oberer Teil als Walm
        const glm::vec3 R0 = L(r[0], 0.0f, yb + ridgeH2);
        const glm::vec3 R1 = L(r[1], 0.0f, yb + ridgeH2);
        b.slab({B(0, -1), B(1, -1), R1, R0}, th * 0.7f, Role::Roof);
        b.slab({B(1, 1), B(0, 1), R0, R1}, th * 0.7f, Role::Roof);
        if (!open[0]) {
            b.slab({B(0, 1), B(0, -1), R0}, th * 0.7f, Role::Roof);
        }
        if (!open[1]) {
            b.slab({B(1, -1), B(1, 1), R1}, th * 0.7f, Role::Roof);
        }
        // Fugen an Knick, Graten und First schließen
        {
            const float tu = th * 0.7f;
            const glm::vec3 nS0 = upNormal({E(0, -1), E(1, -1), B(1, -1), B(0, -1)});
            const glm::vec3 nS1 = upNormal({E(1, 1), E(0, 1), B(0, 1), B(1, 1)});
            const glm::vec3 nU0 = upNormal({B(0, -1), B(1, -1), R1, R0});
            const glm::vec3 nU1 = upNormal({B(1, 1), B(0, 1), R0, R1});
            roofSeam(b, B(0, -1), B(1, -1), nS0, nU0, th, tu);
            roofSeam(b, B(0, 1), B(1, 1), nS1, nU1, th, tu);
            roofSeam(b, R0, R1, nU0, nU1, tu, tu);
            for (int e = 0; e < 2; ++e) {
                if (open[e]) {
                    continue;
                }
                const glm::vec3 R = e == 0 ? R0 : R1;
                const glm::vec3 nE = upNormal({E(e, 1), E(e, -1), B(e, -1), B(e, 1)});
                const glm::vec3 nUE = upNormal({B(e, 1), B(e, -1), R});
                roofSeam(b, E(e, -1), B(e, -1), nS0, nE, th, th);
                roofSeam(b, E(e, 1), B(e, 1), nS1, nE, th, th);
                roofSeam(b, B(e, -1), B(e, 1), nE, nUE, th, tu);
                roofSeam(b, B(e, -1), R, nU0, nUE, tu, tu);
                roofSeam(b, B(e, 1), R, nU1, nUE, tu, tu);
            }
        }
        ridgeY = yb + ridgeH2;
        // Eiszapfen an den Traufen
        const float ey = wallTop - 0.07f;
        for (int s = 0; s < 2; ++s) {
            const float fs = sgn[s];
            icicleRow(L(eA[0], fs * (halfAcross + eo - 0.04f), ey), L(eA[1], fs * (halfAcross + eo - 0.04f), ey),
                      L(0.0f, fs, 0.0f) - L(0.0f, 0.0f, 0.0f), 0.55f, 10u + static_cast<uint32_t>(2 * s), sideFacade[s]);
            if (!open[s]) {
                icicleRow(L(eA[s] - fs * 0.04f, -(halfAcross + eo), ey), L(eA[s] - fs * 0.04f, halfAcross + eo, ey),
                          L(fs, 0.0f, 0.0f) - L(0.0f, 0.0f, 0.0f), 0.55f, 20u + static_cast<uint32_t>(2 * s),
                          extended[s] ? -1 : endFacade[s]);
            }
        }
        surfaceY = [=](float across) {
            const float a = std::abs(across);
            return a > bC ? wallTop + (halfAcross - a) * lowTan : yb + (bC - a) * upTan;
        };
    } else {
        const float ridgeH = halfAcross * tanPitch;
        ridgeY = wallTop + ridgeH;
        // Überstand je Seite: zum angebauten Nachbarn keiner – sonst steckt das Dach in dessen Wand bzw. Dach
        // (flackert) und zwischen den Häusern bleibt eine schneefreie Fuge
        float oSide[2]; // Traufseiten quer -/+
        float eaveYS[2];
        for (int s = 0; s < 2; ++s) {
            oSide[s] = spec.attached[static_cast<size_t>(sideFacade[s])] ? 0.0f : o;
            eaveYS[s] = wallTop - oSide[s] * tanPitch;
        }
        float ea[2]; // Traufe entlang (geschlossene Enden mit Überstand, nicht zum Nachbarn)
        for (int e = 0; e < 2; ++e) {
            const bool toNeighbour = !extended[e] && spec.attached[static_cast<size_t>(endFacade[e])];
            ea[e] = open[e] ? aw[e] : aw[e] + sgn[e] * (toNeighbour ? 0.0f : o);
        }
        // Beim Treppengiebel endet das Dach vorne hinter der Giebelmauer
        const bool stepped = !alongX && rc.stepped && !extended[0] && !coveredLocal(0, 0.0f, halfAcross);
        float a0 = ea[0];
        if (rc.roof == RoofKind::Hip) {
            float r[2];
            for (int e = 0; e < 2; ++e) {
                r[e] = open[e] ? aw[e] : aw[e] - sgn[e] * halfAcross;
            }
            if (r[0] > r[1] - 0.1f) {
                const float mid = (r[0] + r[1]) * 0.5f;
                r[0] = mid - 0.05f;
                r[1] = mid + 0.05f;
            }
            auto E = [&](int e, float c) {
                const int s = c > 0.0f ? 1 : 0;
                return L(ea[e], c * (halfAcross + oSide[s]), eaveYS[s]);
            };
            const glm::vec3 R0 = L(r[0], 0.0f, ridgeY);
            const glm::vec3 R1 = L(r[1], 0.0f, ridgeY);
            b.slab({E(0, -1), E(1, -1), R1, R0}, th, Role::Roof);
            b.slab({E(1, 1), E(0, 1), R0, R1}, th, Role::Roof);
            if (!open[0]) {
                b.slab({E(0, 1), E(0, -1), R0}, th, Role::Roof);
            }
            if (!open[1]) {
                b.slab({E(1, -1), E(1, 1), R1}, th, Role::Roof);
            }
            // Fugen an First und Graten schließen
            const glm::vec3 nS0 = upNormal({E(0, -1), E(1, -1), R1, R0});
            const glm::vec3 nS1 = upNormal({E(1, 1), E(0, 1), R0, R1});
            roofSeam(b, R0, R1, nS0, nS1, th, th);
            for (int e = 0; e < 2; ++e) {
                if (open[e]) {
                    continue;
                }
                const glm::vec3 R = e == 0 ? R0 : R1;
                const glm::vec3 nE = upNormal({E(e, 1), E(e, -1), R});
                roofSeam(b, E(e, -1), R, nS0, nE, th, th);
                roofSeam(b, E(e, 1), R, nS1, nE, th, th);
            }
        } else {
            if (stepped) {
                a0 = -halfAlong + 0.3f;
            }
            const float a1 = ea[1];
            for (int side = -1; side <= 1; side += 2) {
                const float s = static_cast<float>(side);
                const int si = side > 0 ? 1 : 0;
                b.slab({L(a0, s * (halfAcross + oSide[si]), eaveYS[si]), L(a1, s * (halfAcross + oSide[si]), eaveYS[si]),
                        L(a1, 0.0f, ridgeY), L(a0, 0.0f, ridgeY)},
                       th, Role::Roof);
            }
            // Fuge am First schließen
            roofSeam(b, L(a0, 0.0f, ridgeY), L(a1, 0.0f, ridgeY),
                     upNormal({L(a0, -(halfAcross + oSide[0]), eaveYS[0]), L(a1, -(halfAcross + oSide[0]), eaveYS[0]),
                               L(a1, 0.0f, ridgeY)}),
                     upNormal({L(a0, halfAcross + oSide[1], eaveYS[1]), L(a1, halfAcross + oSide[1], eaveYS[1]),
                               L(a1, 0.0f, ridgeY)}),
                     th, th);
            // Giebel: Dreiecke in Wandfarbe (nicht an offenen Enden), vorne evtl. als Treppengiebel
            for (int e = 0; e < 2; ++e) {
                if (open[e]) {
                    continue;
                }
                const float pos = aw[e];
                if (e == 0 && stepped) {
                    const int steps = 5;
                    const float total = ridgeH + 0.9f;
                    for (int k = 0; k < steps; ++k) {
                        const float y0 = wallTop + total * static_cast<float>(k) / steps;
                        const float y1 = wallTop + total * static_cast<float>(k + 1) / steps;
                        const float w = halfAcross * (1.0f - static_cast<float>(k) / steps) + 0.05f;
                        b.box({-w, y0, -hz}, {w, y1, -hz + 0.35f}, Role::Wall);
                        b.box({-w - 0.04f, y1 - 0.02f, -hz - 0.05f}, {w + 0.04f, y1 + 0.1f, -hz + 0.4f}, Role::Accent);
                    }
                    ridgeY = std::max(ridgeY, wallTop + total);
                    continue;
                }
                const glm::vec3 n = alongX ? glm::vec3(sgn[e], 0, 0) : glm::vec3(0, 0, sgn[e]);
                b.polygon({L(pos, -halfAcross, wallTop), L(pos, halfAcross, wallTop), L(pos, 0.0f, wallTop + ridgeH)}, n,
                          Role::Wall);
            }
            // Giebel zur Straße: kleines Fenster im Giebeldreieck
            if (!alongX && ridgeH > 2.0f && !spec.attached[static_cast<size_t>(Facade::Front)] && !extended[0] &&
                !coveredLocal(0, 0.0f, 0.8f)) {
                b.piece("window_small", onFacade({0, 0, -hz}, {-1, 0, 0}, {0, 0, -1}, 0.0f, wallTop + 0.35f));
            }
        }
        surfaceY = [=](float across) { return wallTop + ridgeH * (1.0f - std::abs(across) / halfAcross); };

        // Eiszapfen an den Traufen (beim Walmdach auch an den Stirnseiten), nicht zum angebauten Nachbarn hin
        for (int s = 0; s < 2; ++s) {
            const float fs = sgn[s];
            const glm::vec3 outAcross = L(0.0f, fs, 0.0f) - L(0.0f, 0.0f, 0.0f);
            const float ey = eaveYS[s] - 0.01f;
            if (oSide[s] > 0.0f) {
                icicleRow(L(a0 + 0.1f, fs * (halfAcross + o - 0.06f), ey), L(ea[1] - 0.1f, fs * (halfAcross + o - 0.06f), ey),
                          outAcross, 0.6f, 30u + static_cast<uint32_t>(2 * s), sideFacade[s]);
            }
            const bool endToNeighbour = !extended[s] && spec.attached[static_cast<size_t>(endFacade[s])];
            if (rc.roof == RoofKind::Hip && !open[s] && !endToNeighbour) {
                const float eyEnd = wallTop - o * tanPitch - 0.01f;
                const glm::vec3 outAlong = L(fs, 0.0f, 0.0f) - L(0.0f, 0.0f, 0.0f);
                icicleRow(L(ea[s] - fs * 0.06f, -(halfAcross + o) + 0.1f, eyEnd),
                          L(ea[s] - fs * 0.06f, halfAcross + o - 0.1f, eyEnd), outAlong, 0.6f,
                          40u + static_cast<uint32_t>(2 * s), extended[s] ? -1 : endFacade[s]);
            }
        }
        // Schneewehe an der Traufe zum angebauten Nachbarn: füllt die Fuge zwischen den Dächern
        // (gleich hoch: Schneekehle; Nachbar höher: Wehe an seiner Wand; Nachbar tiefer: Schneewulst)
        const float cosP = std::cos(glm::radians(style.roofPitchDeg));
        if (rc.roof != RoofKind::Hip && cosP > 0.5f) {
            auto snowY = [&](float a) { return wallTop + (halfAcross - a) * tanPitch + th / cosP + Builder::kRoofSnow; };
            auto face = [&](std::vector<glm::vec3> pts, glm::vec3 outward) {
                glm::vec3 n(0.0f);
                for (size_t i = 0; i < pts.size(); ++i) {
                    n += glm::cross(pts[i], pts[(i + 1) % pts.size()]);
                }
                if (glm::dot(n, outward) < 0.0f) {
                    std::reverse(pts.begin(), pts.end());
                }
                b.polygon(pts, glm::normalize(outward), Role::Snow);
            };
            const float depth = std::min(1.0f, halfAcross * 0.4f);
            for (int s = 0; s < 2; ++s) {
                if (oSide[s] > 0.0f) {
                    continue;
                }
                const float fs = sgn[s];
                const float u0 = a0 + 0.02f;
                const float u1 = ea[1] - 0.02f;
                const float yLow = wallTop - 0.05f; // deckt auch die Dachkante ab (wo der Nachbar tiefer liegt)
                const float yHigh = snowY(halfAcross) + 0.35f;
                const float yIn = snowY(halfAcross - depth) - 0.03f;
                const float cIn = fs * (halfAcross - depth);
                // Dachplatte und Schnee sind entlang der Flächennormale aufgesetzt und stehen dadurch etwas über
                // die Wand hinaus: Außenseite der Wehe davor, damit keine Plattenkante herausschaut
                const float sinP = std::sin(glm::radians(style.roofPitchDeg));
                const float cW = fs * (halfAcross + (th + Builder::kRoofSnow * cosP) * sinP + 0.03f);
                const glm::vec3 outAcross = L(0.0f, fs, 0.0f) - L(0.0f, 0.0f, 0.0f);
                const glm::vec3 alongDir = L(1.0f, 0.0f, 0.0f) - L(0.0f, 0.0f, 0.0f);
                // schräge Oberseite (von der Wandkante zur Dachfläche)
                const glm::vec3 slopeN = glm::normalize(glm::cross(alongDir, L(0.0f, cIn, yIn) - L(0.0f, cW, yHigh)));
                face({L(u0, cW, yHigh), L(u1, cW, yHigh), L(u1, cIn, yIn), L(u0, cIn, yIn)},
                     slopeN.y > 0.0f ? slopeN : -slopeN);
                // senkrechte Seite an der Hauswand (sichtbar, wo der Nachbar tiefer liegt)
                face({L(u0, cW, yLow), L(u1, cW, yLow), L(u1, cW, yHigh), L(u0, cW, yHigh)}, outAcross);
                // Stirnseiten
                face({L(u0, cW, yLow), L(u0, cW, yHigh), L(u0, cIn, yIn)}, -alongDir);
                face({L(u1, cW, yLow), L(u1, cW, yHigh), L(u1, cIn, yIn)}, alongDir);
            }
        }
    }

    b.recordRoof(nullptr);
    // --- Gauben auf der vorderen Dachfläche --------------------------------------
    if (rc.dormers && alongX && halfAcross >= 3.0f) {
        const bool mansard = rc.roof == RoofKind::Mansard;
        const float margin = rc.roof == RoofKind::Hip ? halfAcross + 0.8f : 1.6f;
        for (float x : distribute(2.0f * halfAlong, margin, 3.4f, 99.0f)) {
            if (rc.tower != 0 && x * static_cast<float>(rc.tower) > hx - 3.2f) {
                continue;
            }
            if (coveredLocal(0, x, 1.6f)) {
                continue; // vorne schließt hier ein Flügel an, dessen Dach in diese Fläche läuft
            }
            const float front = mansard ? -halfAcross + 0.35f : -halfAcross * 0.62f;
            if (occludedLocal({x, 0, front}, surfaceY(front)) || occludedLocal({x, 0, front}, surfaceY(front) + 1.6f)) {
                continue; // steckt in einem freien Block
            }
            const float base = surfaceY(front) - 0.05f;
            const float h = mansard ? 1.9f : 1.6f;
            const glm::vec3 anchor = b.world({x, base + h * 0.6f, front + 0.5f});
            if (roofAutoSuppressed(spec.edits, glm::vec2(anchor.x, anchor.z))) {
                continue; // vom Spieler entfernt
            }
            reportRoofItem(spec.report, anchor, glm::normalize(b.worldDir({0.0f, 1.0f, -tanPitch})),
                           RoofItemKind::Dormer, 1.1f, -1);
            float back = front;
            while (back < -0.3f && surfaceY(back) < base + h) {
                back += 0.1f;
            }
            back += 0.2f;
            const float w = 0.8f;
            b.box({x - w, base - 0.4f, front}, {x + w, base + h, back}, Role::Wall);
            const float ry = base + h;
            b.slab({{x - w - 0.15f, ry, front - 0.15f}, {x - w - 0.15f, ry, back}, {x, ry + 0.6f, back},
                    {x, ry + 0.6f, front - 0.15f}},
                   0.08f, Role::Roof);
            b.slab({{x, ry + 0.6f, front - 0.15f}, {x, ry + 0.6f, back}, {x + w + 0.15f, ry, back},
                    {x + w + 0.15f, ry, front - 0.15f}},
                   0.08f, Role::Roof);
            b.polygon({{x - w, ry, front}, {x + w, ry, front}, {x, ry + 0.6f, front}}, {0, 0, -1}, Role::Wall);
            b.piece("window_small", onFacade({x, 0, front}, {-1, 0, 0}, {0, 0, -1}, 0.0f, base + 0.2f));
        }
    }

    // --- Schornstein -------------------------------------------------------------
    if (!style.chimneyPiece.empty()) {
        const float along = halfAlong * (rand01(spec.seed, 7) < 0.5f ? -0.45f : 0.45f);
        const float across = halfAcross * 0.4f * (rand01(spec.seed, 8) < 0.5f ? -1.0f : 1.0f);
        const glm::vec3 anchor = b.world(L(along, across, surfaceY(across) + 0.7f));
        if (!roofAutoSuppressed(spec.edits, glm::vec2(anchor.x, anchor.z))) {
            b.piece(style.chimneyPiece, glm::translate(glm::mat4(1.0f), L(along, across, surfaceY(across) - 0.35f)));
            reportRoofItem(spec.report, anchor, {0, 1, 0}, RoofItemKind::Chimney, 0.7f, -1);
        }
    }
    finishRoof(b, style, spec.edits, spec.report, roofFaces, rc.roof == RoofKind::Mansard ? 1.9f : 1.6f);
    (void)ridgeY;
    (void)towerTop;
    return wallTop;
}

// ===========================================================================
// Freie Baukörper (schräge Wände)
// ===========================================================================
namespace {

// Grundriss aufräumen: gegen den Uhrzeigersinn, ohne doppelte und gerade Ecken
Polyline cleanOutline(const std::vector<glm::vec2>& outline) {
    Polyline p = removeCollinearPoints(outline, 0.01f);
    if (signedArea(p) < 0.0f) {
        std::reverse(p.begin(), p.end());
    }
    return p;
}

HouseSpec freeRecipeSpec(const FreeSpec& spec) {
    HouseSpec r = spec.recipe;
    r.floors = std::max(1, spec.floors);
    r.extras = false;
    // Freie Teile kennen nur Walm- und Flachdach
    r.roofOverride = spec.roofKind < 0 ? -1
                     : spec.roofKind == static_cast<int>(RoofKind::Flat)    ? static_cast<int>(RoofKind::Flat)
                     : spec.roofKind == static_cast<int>(RoofKind::Mansard) ? static_cast<int>(RoofKind::Mansard)
                                                                             : static_cast<int>(RoofKind::Hip);
    r.forceStepped = false;
    if (r.recipeHalf.x <= 0.0f) {
        r.recipeHalf = r.halfSize;
        r.recipeAttached = r.attached;
        r.recipeFloors = r.floors;
    }
    return r;
}

} // namespace

bool sameWall(glm::vec2 posA, glm::vec2 normalA, glm::vec2 posB, glm::vec2 normalB) {
    return glm::dot(normalA, normalB) > 0.98f && std::abs(glm::dot(posB - posA, normalA)) < 0.2f;
}

bool decoErased(const FacadeEdits* edits, glm::vec2 pos, glm::vec2 normal, float y) {
    if (edits == nullptr) {
        return false;
    }
    for (const FacadeErase& e : edits->erased) {
        if (glm::dot(e.normal, normal) < 0.9f) {
            continue;
        }
        const glm::vec2 d = pos - e.pos;
        if (std::abs(glm::dot(d, e.normal)) > 1.0f) {
            continue; // andere Wand (Eiszapfen an der Traufe stehen bis gut einen halben Meter vor)
        }
        const float along = glm::dot(d, glm::vec2(e.normal.y, -e.normal.x));
        if (along * along + (y - e.y) * (y - e.y) < e.radius * e.radius) {
            return true;
        }
    }
    return false;
}

std::string openingPiece(const HouseStyle& style, OpeningKind kind) {
    switch (kind) {
    case OpeningKind::Small: return "window_small";
    case OpeningKind::Arch: return orDefault(style.archWindowPiece, "window_arch");
    case OpeningKind::Door: return orDefault(style.doorPiece, "door_main");
    case OpeningKind::Tall: break;
    }
    return orDefault(style.windowPiece, "window_tall");
}

glm::vec3 openingSize(const Kit& kit, const HouseStyle& style, OpeningKind kind) {
    const KitPiece* p = kit.piece(openingPiece(style, kind));
    const glm::vec2 h = pieceHeight(p, kind == OpeningKind::Door ? 2.4f : 1.8f);
    return glm::vec3(halfWidthOf(p, kind == OpeningKind::Door ? 0.7f : 0.6f), h.x, h.y);
}

FreeMassing planFree(const HouseStyle& style, const FreeSpec& spec) {
    FreeMassing m;
    const HouseSpec rs = freeRecipeSpec(spec);
    const Recipe rc = makeRecipe(style, rs);
    const float groundH = (rs.shopFacade >= 0 || rs.tallGround) ? style.shopFloorHeight : rc.floorH;
    m.wallTop = groundH + static_cast<float>(rs.floors - 1) * rc.floorH;
    m.flat = rc.roof == RoofKind::Flat;
    const Polyline outline = cleanOutline(spec.outline);
    if (outline.size() < 3) {
        m.flat = true;
        m.eave = outline;
        return m;
    }
    if (!m.flat) {
        // Walmdach: Traufe um den Überstand nach außen, Dachflächen aus dem geraden Skelett.
        // Mansarddach: dieselben Flächen sehr steil (70°), in 2,6 m Höhe abgeschnitten, darüber ein flacher Deckel.
        m.mansard = rc.roof == RoofKind::Mansard;
        const float tanPitch = std::tan(glm::radians(m.mansard ? 70.0f : style.roofPitchDeg));
        const float o = m.mansard ? 0.12f : style.roofOverhang;
        const Polyline eave = insetPolygon(outline, -o);
        std::vector<std::vector<glm::vec3>> faces;
        if (isSimplePolygon(eave) && straightSkeleton(eave, faces)) {
            const float eaveY = spec.baseY + m.wallTop - o * tanPitch;
            for (std::vector<glm::vec3>& f : faces) {
                for (glm::vec3& p : f) {
                    p = glm::vec3(p.x, eaveY + p.y * tanPitch, p.z);
                }
            }
            if (m.mansard) {
                const float hb = 2.6f;
                const float yCut = eaveY + hb;
                std::vector<std::vector<glm::vec3>> cut;
                for (const std::vector<glm::vec3>& f : faces) {
                    // Fläche unterhalb von yCut (Sutherland-Hodgman an der Ebene y = yCut)
                    std::vector<glm::vec3> out;
                    for (size_t i = 0; i < f.size(); ++i) {
                        const glm::vec3 a = f[i];
                        const glm::vec3 b = f[(i + 1) % f.size()];
                        const bool ina = a.y <= yCut + 1e-4f;
                        const bool inb = b.y <= yCut + 1e-4f;
                        if (ina) {
                            out.push_back(a);
                        }
                        if (ina != inb) {
                            const float t = (yCut - a.y) / (b.y - a.y);
                            out.push_back(glm::mix(a, b, t));
                        }
                    }
                    if (out.size() >= 3) {
                        cut.push_back(std::move(out));
                    }
                }
                const Polyline cap = insetPolygon(eave, hb / tanPitch);
                if (isSimplePolygon(cap) && signedArea(cap) > 0.5f) {
                    std::vector<glm::vec3> top;
                    for (glm::vec2 p : cap) {
                        top.emplace_back(p.x, yCut, p.y);
                    }
                    cut.push_back(std::move(top));
                    faces = std::move(cut);
                }
                // sonst: zu schmal für den Deckel, dann eben ein steiles Walmdach
            }
            m.roof = std::move(faces);
            m.eave = eave;
            m.eaveY = eaveY - spec.baseY;
            return m;
        }
        m.flat = true; // zu verwinkelt für ein Walmdach
        m.mansard = false;
    }
    m.eave = insetPolygon(outline, -0.1f);
    return m;
}

Occluder freeOccluder(const HouseStyle& style, const FreeSpec& spec) {
    const FreeMassing m = planFree(style, spec);
    Occluder o;
    o.outline = m.eave;
    const float wallTop = spec.baseY + m.wallTop;
    if (m.flat) {
        const float top = wallTop + 0.65f; // Attika
        o.top = [top](glm::vec2) { return top; };
        return o;
    }
    struct Plane {
        Polyline poly;
        glm::vec3 p0;
        glm::vec3 n;
    };
    std::vector<Plane> planes;
    for (const std::vector<glm::vec3>& f : m.roof) {
        glm::vec3 n(0.0f);
        Polyline poly;
        for (size_t i = 0; i < f.size(); ++i) {
            const glm::vec3 a = f[i];
            const glm::vec3 b = f[(i + 1) % f.size()];
            n += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
            poly.emplace_back(a.x, a.z);
        }
        if (glm::length(n) < 1e-6f || std::abs(glm::normalize(n).y) < 1e-3f) {
            continue;
        }
        planes.push_back({poly, f[0], glm::normalize(n)});
    }
    o.top = [planes, wallTop](glm::vec2 q) {
        for (const Plane& pl : planes) {
            if (pointInPolygon(pl.poly, q)) {
                return pl.p0.y - (pl.n.x * (q.x - pl.p0.x) + pl.n.z * (q.y - pl.p0.z)) / pl.n.y;
            }
        }
        return wallTop;
    };
    return o;
}

float buildFreeHouse(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const HouseStyle& style,
                     int paletteIndex, const FreeSpec& spec) {
    const Polyline P = cleanOutline(spec.outline);
    const size_t n = P.size();
    if (n < 3) {
        return 0.0f;
    }
    // Lokaler Rahmen = Welt (x/z), Höhe ab baseY
    HouseSpec frame;
    frame.center = glm::vec2(0.0f);
    frame.axisX = glm::vec2(1.0f, 0.0f);
    frame.axisY = glm::vec2(0.0f, 1.0f);
    frame.baseY = spec.baseY;
    frame.roofMaterial = spec.recipe.roofMaterial;
    Builder b(body, pieces, kit, paletteIndex, frame);
    const HouseSpec rs = freeRecipeSpec(spec);
    const Recipe rc = makeRecipe(style, rs);
    const uint32_t seed = rs.seed * 2654435761u + static_cast<uint32_t>(n) * 97u +
                          static_cast<uint32_t>(std::abs(P[0].x * 13.0f + P[0].y * 7.0f));
    const int floors = rs.floors;
    const float groundH = (rs.shopFacade >= 0 || rs.tallGround) ? style.shopFloorHeight : rc.floorH;
    const float wallTop = groundH + static_cast<float>(floors - 1) * rc.floorH;
    auto floorBase = [&](int f) { return f == 0 ? 0.0f : groundH + static_cast<float>(f - 1) * rc.floorH; };
    const glm::vec3 up(0, 1, 0);
    auto P3 = [](glm::vec2 p, float y) { return glm::vec3(p.x, y, p.y); };
    auto outward2 = [&](size_t i) {
        const glm::vec2 d = glm::normalize(P[(i + 1) % n] - P[i]);
        return glm::vec2(d.y, -d.x); // rechts der Kante = außen (gegen den Uhrzeigersinn)
    };
    // Steht hier (Welt x/z) ein anderer Teil des Hauses, der über die Höhe y reicht?
    auto hidden = [&](glm::vec2 p, float y) {
        for (const Occluder& o : spec.occluders) {
            if (pointInPolygon(o.outline, p) && spec.baseY + y < o.top(p) + 0.25f) {
                return true;
            }
        }
        return false;
    };

    // --- Wände, Sockel, Gesimse ------------------------------------------------
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 no = outward2(i);
        b.quad(P3(P[i], 0.0f), P3(P[(i + 1) % n], 0.0f), P3(P[(i + 1) % n], wallTop), P3(P[i], wallTop), {no.x, 0, no.y},
               Role::Wall);
    }
    // Umlaufendes Band (Sockel, Gesims): steht um outset vor der Wand
    auto band = [&](float outset, float y0, float y1, Role role) {
        const Polyline Q = insetPolygon(P, -outset);
        for (size_t i = 0; i < n; ++i) {
            const size_t j = (i + 1) % n;
            const glm::vec2 no = outward2(i);
            b.quad(P3(Q[i], y0), P3(Q[j], y0), P3(Q[j], y1), P3(Q[i], y1), {no.x, 0, no.y}, role);
            b.quad(P3(P[i], y1), P3(P[j], y1), P3(Q[j], y1), P3(Q[i], y1), {0, 1, 0}, role);
            b.quad(P3(P[i], y0), P3(Q[i], y0), P3(Q[j], y0), P3(P[j], y0), {0, -1, 0}, role);
        }
    };
    band(0.05f, 0.0f, style.plinthHeight, Role::Plinth);
    if (style.cornices && !rc.timber) {
        for (int f = 1; f < floors; ++f) {
            const float y = floorBase(f) - 0.05f;
            band(0.09f, y, y + 0.16f, Role::Accent);
        }
    }
    band(0.14f, wallTop - 0.22f, wallTop, Role::Accent);

    // --- Fassaden: je Wand Fenster, Läden, Blumenkästen, Fachwerk ---------------
    const float windowHalf = halfWidthOf(kit.piece(style.windowPiece), 0.6f);
    const KitPiece* shutter = style.shutterPiece.empty() ? nullptr : kit.piece(style.shutterPiece);
    const float shutterHalf = halfWidthOf(shutter, windowHalf);
    const float shopHalf = halfWidthOf(kit.piece(style.shopfrontPiece), 1.3f);
    const glm::vec2 street = glm::length(spec.street) > 1e-4f ? glm::normalize(spec.street) : glm::vec2(0.0f, -1.0f);
    int doorEdge = -1;
    float bestFacing = 0.6f;
    for (size_t i = 0; i < n && spec.door && !style.doorPiece.empty(); ++i) {
        const float facing = glm::dot(outward2(i), street);
        if (glm::distance(P[i], P[(i + 1) % n]) >= 2.8f && facing > bestFacing &&
            !hidden((P[i] + P[(i + 1) % n]) * 0.5f + outward2(i) * 0.25f, 0.3f)) {
            bestFacing = facing;
            doorEdge = static_cast<int>(i);
        }
    }
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 a = P[i];
        const glm::vec2 c = P[(i + 1) % n];
        const float length = glm::distance(a, c);
        if (length < 1.4f) {
            continue;
        }
        const glm::vec2 no = outward2(i);
        const glm::vec3 outward(no.x, 0.0f, no.y);
        const glm::vec3 center = P3((a + c) * 0.5f, 0.0f);
        const glm::vec3 tangent = glm::cross(-outward, up);
        auto local = [&](float x, float y) { return center + tangent * x + up * y; };
        auto front = [&](float x) { // knapp vor der Wand (Welt x/z), für die Verdeckung
            const glm::vec3 p = local(x, 0.0f) + outward * 0.25f;
            return glm::vec2(p.x, p.z);
        };
        auto frontHidden = [&](float x, float half, float y) {
            return hidden(front(x - half), y) || hidden(front(x), y) || hidden(front(x + half), y);
        };
        const auto iu = static_cast<uint32_t>(i);
        const bool paired = rc.paired && length >= 6.0f;
        std::vector<float> xs;
        if (paired) {
            for (float g : distribute(length, style.windowMargin + 0.7f, style.windowSpacing * 1.75f, 4.0f)) {
                xs.push_back(g - 0.72f);
                xs.push_back(g + 0.72f);
            }
        } else {
            xs = distribute(length, style.windowMargin, style.windowSpacing, 2.0f * windowHalf + 0.4f);
        }
        const float gap = xs.size() > 1 ? xs[1] - xs[0] : length;
        const bool roomForShutters = shutter && !paired && gap >= 2.0f * shutterHalf + 0.15f;
        const bool hasDoor = static_cast<int>(i) == doorEdge;
        const float facing = glm::dot(no, street);
        const bool shopHere = spec.shop && facing > 0.6f && length >= 2.0f * shopHalf + 0.6f;

        // Fenster des Spielers an dieser Wand; automatische Teile weichen ihnen
        const glm::vec2 centerW = (a + c) * 0.5f;
        const glm::vec2 tanW(tangent.x, tangent.z);
        const WallEdits we = collectWall(rs.edits, kit, style, centerW, no, tanW, length);
        auto offAuto = [&](float x, float y, float half, glm::vec2 height) {
            return suppressedAuto(rs.edits, we, centerW + tanW * x, no, x, y, half, height.x, height.y);
        };
        auto reportAuto = [&](float x, float y, OpeningKind kind, const std::string& piece, bool sh, bool fl, bool bal) {
            if (rs.report == nullptr) {
                return;
            }
            const KitPiece* p = kit.piece(piece);
            FacadeOpening o;
            o.window.pos = centerW + tanW * x;
            o.window.normal = no;
            o.window.y = y;
            o.window.kind = kind;
            o.window.shutters = sh;
            o.window.flowerbox = fl;
            o.window.balcony = bal;
            o.halfWidth = halfWidthOf(p, 0.6f);
            const glm::vec2 h = pieceHeight(p, 1.8f);
            o.bottom = h.x;
            o.top = h.y;
            rs.report->openings.push_back(o);
        };
        if (rs.report != nullptr) {
            rs.report->walls.push_back({a, c, no, wallTop});
        }
        placeOwn(b, kit, style, we, center, tangent, outward,
                 [&](float x, float half, float y) { return frontHidden(x, half, y - 0.1f); }, rs.report, nullptr);
        placeDeco(b, rs.edits, style, centerW, no, tanW, length, wallTop, center, tangent, outward,
                  [&](float x, float y) { return frontHidden(x, 0.2f, y); });

        const float doorHalf = halfWidthOf(kit.piece(style.doorPiece), 0.7f);
        const float doorX = !hasDoor ? 0.0f : doorSpot(rs, centerW, tanW, no, length, doorHalf, [&](float x) {
            return !frontHidden(x, doorHalf, 0.3f);
        });
        std::vector<float> plain; // hier liegt der Hang: normales Fenster statt Schaufenster
        if (shopHere) {
            for (float x : distribute(length, shopHalf + 0.5f, style.shopfrontSpacing, 2.0f * shopHalf + 0.3f)) {
                if ((hasDoor && std::abs(x - doorX) < shopHalf + 0.8f) || frontHidden(x, shopHalf, 0.3f) ||
                    offAuto(x, 0.0f, shopHalf, glm::vec2(0.0f, 3.3f))) {
                    continue;
                }
                if (groundBefore(rs, centerW + tanW * x, tanW, no, shopHalf, spec.baseY) != 0) {
                    plain.push_back(x);
                    continue;
                }
                b.piece(style.shopfrontPiece, onFacade(center, tangent, outward, x, 0.0f));
                b.piece(style.awningPiece, onFacade(center, tangent, outward, x, 2.62f));
            }
        }
        if (hasDoor && !offAuto(doorX, 0.0f, doorHalf, pieceHeight(kit.piece(style.doorPiece), 2.4f))) {
            b.piece(style.doorPiece, onFacade(center, tangent, outward, doorX, 0.0f));
            doorStairs(b, rs, centerW, tanW, no, length, doorX, doorHalf, center, tangent, outward);
            reportAuto(doorX, 0.0f, OpeningKind::Door, style.doorPiece, false, false, false);
        }
        for (int f = shopHere && plain.empty() ? 1 : 0; f < floors; ++f) {
            const bool ground = f == 0;
            const bool top = f == floors - 1 && f > 0;
            std::string windowName = style.windowPiece;
            if (ground && rc.arched && !style.archWindowPiece.empty()) {
                windowName = style.archWindowPiece;
            } else if (top && rc.smallTop) {
                windowName = "window_small";
            }
            const float y = floorBase(f) + std::max(style.sillHeight, ground ? style.plinthHeight + 0.35f : 0.0f);
            const std::vector<float>& row = ground && shopHere ? plain : xs;
            for (size_t k = 0; k < row.size(); ++k) {
                const float x = row[k];
                if (ground && groundBefore(rs, centerW + tanW * x, tanW, no, windowHalf, spec.baseY + y) > 0) {
                    continue; // läge in der Erde
                }
                const auto ku = static_cast<uint32_t>(k);
                if (hasDoor && ground && std::abs(x - doorX) < 0.9f + windowHalf) {
                    continue;
                }
                if (frontHidden(x, std::max(windowHalf, shutterHalf) + 0.15f, y - 0.1f)) {
                    continue; // hier steht ein anderer Teil des Hauses davor
                }
                if (offAuto(x, y, windowHalf + 0.1f, pieceHeight(kit.piece(windowName), 1.8f))) {
                    continue; // vom Spieler entfernt oder von einem eigenen Fenster verdrängt
                }
                b.piece(windowName, onFacade(center, tangent, outward, x, y));
                const bool balconyHere = rc.balconies && facing > 0.7f && !ground && !top && !paired &&
                                         ((gap >= 2.8f) || ((k + static_cast<size_t>(f)) % 2 == 0)) &&
                                         !frontHidden(x, 1.4f, floorBase(f) - 0.6f);
                const bool fitsAtCorner = std::abs(x) + shutterHalf <= length * 0.5f - 0.05f;
                const bool shutterHere = !balconyHere && roomForShutters && fitsAtCorner &&
                                         windowName == style.windowPiece &&
                                         rand01(seed, iu, static_cast<uint32_t>(f), ku) < style.shutterChance;
                const bool flowerHere = !balconyHere && !style.flowerBoxPiece.empty() && windowName != "window_small" &&
                                        rand01(seed + 99u, iu, static_cast<uint32_t>(f), ku) < style.flowerBoxChance;
                const OpeningKind kind = windowName == "window_small"                                    ? OpeningKind::Small
                                         : (windowName == style.archWindowPiece && windowName != style.windowPiece) ? OpeningKind::Arch
                                                                                                         : OpeningKind::Tall;
                reportAuto(x, y, kind, windowName, shutterHere, flowerHere, balconyHere);
                if (balconyHere) {
                    b.piece(style.balconyPiece, onFacade(center, tangent, outward, x, floorBase(f) + 0.02f));
                    continue;
                }
                if (shutterHere) {
                    b.piece(style.shutterPiece, onFacade(center, tangent, outward, x, y));
                }
                if (flowerHere) {
                    b.piece(style.flowerBoxPiece, onFacade(center, tangent, outward, x, y - 0.30f));
                }
            }

            // Fachwerk in den Obergeschossen (Balken als dünne Platten auf der schrägen Wand)
            if (rc.timber && !ground) {
                const float fb = floorBase(f);
                const float ft = (f == floors - 1) ? wallTop - 0.22f : floorBase(f + 1) - 0.05f;
                const float half = length * 0.5f;
                const glm::vec3 o = outward * 0.05f;
                auto beamPart = [&](float u0, float u1, float v0, float v1) {
                    b.slab({local(u0, v0) + o, local(u1, v0) + o, local(u1, v1) + o, local(u0, v1) + o}, 0.05f, Role::Timber);
                };
                // an eigenen Fenstern des Spielers unterbrochen
                auto beam = [&](float u0, float u1, float v0, float v1) {
                    splitBeam(we.rects, u0, u1, v0, v1, u1 - u0 > v1 - v0, beamPart);
                };
                beam(-half, half, fb, fb + 0.18f);
                beam(-half, half, y - 0.16f, y - 0.04f);
                beam(-half, half, ft - 0.16f, ft);
                std::vector<float> posts = {-half + 0.06f, half - 0.06f};
                for (float x : xs) {
                    posts.push_back(x - windowHalf - 0.12f);
                    posts.push_back(x + windowHalf + 0.12f);
                }
                for (const glm::vec4& r : we.rects) {
                    if (r.z < ft && r.w > fb) {
                        posts.push_back(std::max(-half + 0.06f, r.x - 0.1f));
                        posts.push_back(std::min(half - 0.06f, r.y + 0.1f));
                    }
                }
                std::sort(posts.begin(), posts.end());
                for (float p : posts) {
                    if (std::abs(p) <= half) {
                        beam(p - 0.07f, p + 0.07f, fb, ft);
                    }
                }
                for (size_t k = 0; k + 1 < posts.size(); ++k) {
                    const float u0 = posts[k] + 0.07f;
                    const float u1 = posts[k + 1] - 0.07f;
                    if (u1 - u0 < 0.8f) {
                        continue;
                    }
                    bool overWindow = false;
                    for (float wx : xs) {
                        overWindow = overWindow || (wx > u0 - windowHalf && wx < u1 + windowHalf);
                    }
                    for (const glm::vec4& r : we.rects) {
                        overWindow = overWindow || (r.x < u1 && r.y > u0 && r.z < ft && r.w > fb);
                    }
                    if (overWindow) {
                        continue;
                    }
                    const bool flip = (k % 2) == 1;
                    const float a0 = flip ? u1 : u0;
                    const float a1 = flip ? u0 : u1;
                    b.slab({local(a0 - 0.08f, fb + 0.18f) + o, local(a0 + 0.08f, fb + 0.18f) + o,
                            local(a1 + 0.08f, ft - 0.16f) + o, local(a1 - 0.08f, ft - 0.16f) + o},
                           0.05f, Role::Timber);
                }
            }
        }
    }

    // --- Eiszapfen an einer Kante (a -> c, lokal), in Abschnitten von 1,2 m --------------
    auto icicles = [&](glm::vec3 a, glm::vec3 c, glm::vec3 outward, float chance, uint32_t salt) {
        const float len = glm::length(c - a);
        const int count = static_cast<int>(std::floor(len / 1.2f));
        if (count <= 0) {
            return;
        }
        const glm::vec3 dir = (c - a) / len;
        const glm::vec3 tangent = glm::cross(up, outward);
        const float start = (len - static_cast<float>(count) * 1.2f) * 0.5f + 0.6f;
        for (int k = 0; k < count; ++k) {
            const auto ku = static_cast<uint32_t>(k);
            if (rand01(seed, 900u + salt, ku) >= chance) {
                continue;
            }
            const glm::vec3 p = a + dir * (start + 1.2f * static_cast<float>(k));
            if (hidden(glm::vec2(p.x + outward.x * 0.1f, p.z + outward.z * 0.1f), p.y)) {
                continue;
            }
            if (decoErased(rs.edits, glm::vec2(p.x, p.z), glm::vec2(outward.x, outward.z), p.y - 0.25f)) {
                continue; // vom Spieler wegradiert
            }
            const glm::mat4 m(glm::vec4(tangent, 0), glm::vec4(up, 0), glm::vec4(outward, 0), glm::vec4(p, 1));
            b.piece(rand01(seed, 950u + salt, ku) < 0.5f ? "icicles" : "icicles_b", m);
        }
    };

    // --- Dach --------------------------------------------------------------------
    const FreeMassing massing = planFree(style, spec);
    RoofFaces roofFaces;
    if (massing.flat) {
        b.setMaterialOverride(Material::Gravel);
        std::vector<glm::vec3> deck;
        for (glm::vec2 p : P) {
            deck.push_back(P3(p, wallTop + 0.12f));
        }
        b.polygon(deck, {0, 1, 0}, Role::Plinth);
        b.setMaterialOverride(std::nullopt);
        roofFaces.push_back({deck, {0, 1, 0}});
        const float t = 0.3f; // Attika
        const Polyline inner = insetPolygon(P, t);
        const Polyline outer = insetPolygon(P, -0.1f);
        if (isSimplePolygon(inner)) {
            std::vector<glm::vec3> snow;
            for (glm::vec2 p : inner) {
                snow.push_back(P3(p, wallTop + 0.30f));
            }
            b.polygon(snow, {0, 1, 0}, Role::Snow);
        }
        const float y0 = wallTop;
        const float y1 = wallTop + 0.6f;
        for (size_t i = 0; i < n; ++i) {
            const size_t j = (i + 1) % n;
            const glm::vec2 no = outward2(i);
            b.quad(P3(outer[i], y0), P3(outer[j], y0), P3(outer[j], y1), P3(outer[i], y1), {no.x, 0, no.y}, Role::Accent);
            b.quad(P3(inner[j], y0), P3(inner[i], y0), P3(inner[i], y1), P3(inner[j], y1), {-no.x, 0, -no.y}, Role::Accent);
            b.quad(P3(inner[i], y1), P3(inner[j], y1), P3(outer[j], y1), P3(outer[i], y1), {0, 1, 0}, Role::Accent);
            icicles(P3(outer[i], y1 - 0.0f), P3(outer[j], y1 - 0.0f), {no.x, 0, no.y}, 0.35f, static_cast<uint32_t>(i));
        }
        finishRoof(b, style, rs.edits, rs.report, roofFaces);
        return wallTop + 0.12f;
    }
    b.recordRoof(&roofFaces);
    std::vector<std::vector<glm::vec3>> slabs;
    for (const std::vector<glm::vec3>& face : massing.roof) {
        std::vector<glm::vec3> pts;
        for (const glm::vec3& p : face) {
            pts.emplace_back(p.x, p.y - spec.baseY, p.z);
        }
        b.slab(pts, style.roofThickness, Role::Roof);
        slabs.push_back(std::move(pts));
    }
    b.recordRoof(nullptr);
    // Fugen an Außenkanten (Grate, First, Mansard-Knick) zwischen benachbarten Dachflächen schließen
    for (size_t i = 0; i < slabs.size(); ++i) {
        const std::vector<glm::vec3>& A = slabs[i];
        if (A.size() < 3) {
            continue;
        }
        const glm::vec3 nA = upNormal(A);
        for (size_t j = i + 1; j < slabs.size(); ++j) {
            const std::vector<glm::vec3>& Bf = slabs[j];
            if (Bf.size() < 3) {
                continue;
            }
            glm::vec3 cB(0.0f);
            for (const glm::vec3& p : Bf) {
                cB += p / static_cast<float>(Bf.size());
            }
            if (glm::dot(cB - A[0], nA) > -0.01f) {
                continue; // keine Außenkante (Kehle oder eben): dort überlappen die Platten
            }
            for (size_t ka = 0; ka < A.size(); ++ka) {
                const glm::vec3 a0 = A[ka];
                const glm::vec3 a1 = A[(ka + 1) % A.size()];
                for (size_t kb = 0; kb < Bf.size(); ++kb) {
                    const glm::vec3 b0 = Bf[kb];
                    const glm::vec3 b1 = Bf[(kb + 1) % Bf.size()];
                    const bool same = (glm::distance(a0, b1) < 0.05f && glm::distance(a1, b0) < 0.05f) ||
                                      (glm::distance(a0, b0) < 0.05f && glm::distance(a1, b1) < 0.05f);
                    if (same) {
                        roofSeam(b, a0, a1, nA, upNormal(Bf), style.roofThickness, style.roofThickness);
                    }
                }
            }
        }
    }
    const float eaveY = massing.eaveY - 0.01f;
    const Polyline& eave = massing.eave;
    for (size_t i = 0; i < eave.size(); ++i) {
        const glm::vec2 e0 = eave[i];
        const glm::vec2 e1 = eave[(i + 1) % eave.size()];
        const glm::vec2 d = glm::normalize(e1 - e0);
        const glm::vec3 out(d.y, 0.0f, -d.x);
        icicles(P3(e0 + d * 0.1f - glm::vec2(out.x, out.z) * 0.06f, eaveY), P3(e1 - d * 0.1f - glm::vec2(out.x, out.z) * 0.06f, eaveY),
                out, 0.6f, 40u + static_cast<uint32_t>(i));
    }
    // Mansarddach: Gauben in gleichen Abständen entlang der Traufe (auch über viele kurze Kanten einer Kurve),
    // nicht zu nah an deutlichen Ecken
    if (massing.mansard && style.dormerChance > 0.0f) {
        auto turnDeg = [&](size_t k) { // Knick an Punkt k
            const glm::vec2 d0 = glm::normalize(P[k] - P[(k + n - 1) % n]);
            const glm::vec2 d1 = glm::normalize(P[(k + 1) % n] - P[k]);
            return glm::degrees(std::acos(std::clamp(glm::dot(d0, d1), -1.0f, 1.0f)));
        };
        const float step = style.windowSpacing * 1.25f;
        const float cornerGap = 1.5f;
        float sinceCorner = 0.0f; // Weg seit der letzten Ecke
        float nextAt = step * 0.5f;
        uint32_t counter = 0;
        for (size_t i = 0; i < n; ++i) {
            const glm::vec2 a = P[i];
            const glm::vec2 c = P[(i + 1) % n];
            const float length = glm::distance(a, c);
            if (length < 1e-3f) {
                continue;
            }
            if (turnDeg(i) > 35.0f) { // neue Wand: Abstände neu beginnen
                sinceCorner = 0.0f;
                nextAt = std::max(cornerGap, step * 0.5f);
            }
            const bool cornerAhead = turnDeg((i + 1) % n) > 35.0f;
            const glm::vec2 no = outward2(i);
            const glm::vec2 along = (c - a) / length;
            std::vector<float> spots;
            while (nextAt <= sinceCorner + length) {
                const float x = nextAt - sinceCorner;
                nextAt += step;
                if (cornerAhead && length - x < cornerGap) {
                    continue;
                }
                spots.push_back(x - length * 0.5f); // wie distribute: von der Kantenmitte aus
            }
            sinceCorner += length;
            for (float x : spots) {
                if (rand01(seed, 600u, counter++) >= style.dormerChance) {
                    continue;
                }
                const glm::vec2 w = (a + c) * 0.5f + along * x;
                if (hidden(w + no * 0.25f, wallTop + 0.5f) || hidden(w - no * 0.8f, wallTop + 1.5f)) {
                    continue; // Nachbarhaus steht davor oder darüber
                }
                const std::optional<RoofSpot> spot = roofSpotAt(roofFaces, w - no * 0.05f);
                if (!spot || spot->n.y > 0.92f || spot->n.y < 0.2f) {
                    continue;
                }
                const SlopeFrame s = slopeFrame(spot->n);
                auto roofAt = [&](float dx, float d) {
                    const glm::vec3 q = spot->p + s.t * dx - s.out * d;
                    const std::optional<RoofSpot> r = roofSpotAt(roofFaces, glm::vec2(q.x, q.z));
                    return r ? r->p.y : -1e9f;
                };
                // Gaube bleibt unter dem flachen Deckel des Mansarddachs
                const float height = std::min(1.9f, roofAt(0.0f, 3.0f) - spot->p.y - 0.75f); // Giebelspitze +0,6 m
                if (height < 1.0f) {
                    continue;
                }
                const float ry = spot->p.y - 0.05f + height;
                float back = 0.0f;
                while (back < 5.0f && roofAt(0.0f, back) < ry + 0.05f) {
                    back += 0.1f;
                }
                back += 0.2f;
                if (back >= 5.0f || roofAt(-0.95f, back) < ry - 0.1f || roofAt(0.95f, back) < ry - 0.1f) {
                    continue;
                }
                buildDormer(b, spot->p, s, height, back);
            }
        }
    }
    // Schornstein: nahe der Mitte, auf der Dachfläche
    if (!style.chimneyPiece.empty()) {
        glm::vec2 c(0.0f);
        for (glm::vec2 p : P) {
            c += p;
        }
        c /= static_cast<float>(n);
        const glm::vec2 toward = P[static_cast<size_t>(rand01(seed, 7) * static_cast<float>(n)) % n];
        const glm::vec2 spot = c + (toward - c) * 0.3f;
        if (pointInPolygon(P, spot) && !hidden(spot, wallTop + 3.0f) && !roofAutoSuppressed(rs.edits, spot)) {
            const Occluder self = freeOccluder(style, spec);
            const float y = self.top(spot) - spec.baseY;
            b.piece(style.chimneyPiece, glm::translate(glm::mat4(1.0f), P3(spot, y - 0.35f)));
            reportRoofItem(rs.report, b.world(P3(spot, y + 0.7f)), {0, 1, 0}, RoofItemKind::Chimney, 0.7f, -1);
        }
    }
    finishRoof(b, style, rs.edits, rs.report, roofFaces);
    return wallTop;
}

} // namespace tt
