#include "city/HouseBuilder.h"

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
    const float hx = spec.halfSize.x;
    const int floors = std::max(1, spec.floors);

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
    r.bay = floors >= 3 && 2.0f * hx >= 7.5f && !spec.attached[0] && roll(s.bayChance);
    if (r.bay) {
        const float side = rand01(seed, k++);
        r.bayX = side < 0.5f ? 0.0f : (side < 0.75f ? -(hx - 2.6f) : (hx - 2.6f));
    }
    r.dormers = roll(s.dormerChance);
    if (floors >= 2 && hx >= 4.0f && roll(s.towerChance)) {
        const bool leftFree = !spec.attached[2];
        const bool rightFree = !spec.attached[3];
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
    return r;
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
    }

    // Oberfläche: aus der Palette, außer ein Teil setzt sie ausdrücklich (z. B. Kies auf dem Flachdach)
    float materialFor(Role role) const {
        return m_override ? materialValue(*m_override) : materialValue(m_palette.material(role));
    }
    void setMaterialOverride(std::optional<Material> m) { m_override = m; }

    void polygon(const std::vector<glm::vec3>& pts, glm::vec3 normal, Role role) {
        if (pts.size() < 3) {
            return;
        }
        const auto base = static_cast<uint32_t>(m_body.vertices.size());
        const glm::vec3 color = m_palette.color(role);
        const float material = materialFor(role);
        const glm::vec3 n = glm::normalize(m_normalMatrix * normal);
        for (glm::vec3 p : pts) {
            m_body.vertices.push_back({glm::vec3(m_toWorld * glm::vec4(p, 1.0f)), n, color, material});
        }
        for (uint32_t i = 1; i + 1 < pts.size(); ++i) {
            m_body.indices.insert(m_body.indices.end(), {base, base + i, base + i + 1});
        }
    }

    void quad(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, glm::vec3 normal, Role role) {
        polygon({a, b, c, d}, normal, role);
    }

    // Fläche mit eigener Normale pro Ecke (für weiche Übergänge)
    void smoothPolygon(const std::vector<glm::vec3>& pts, const std::vector<glm::vec3>& normals, Role role) {
        const auto base = static_cast<uint32_t>(m_body.vertices.size());
        const glm::vec3 color = m_palette.color(role);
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
            slab(top, kRoofSnow * normal.y, Role::Snow);
        }
    }

    static constexpr float kRoofSnow = 0.14f; // Dicke der Schneedecke auf flachen Dächern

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
    std::optional<Material> m_override;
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

} // namespace

float buildHouse(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const HouseStyle& style,
                 int paletteIndex, const HouseSpec& spec) {
    Builder b(body, pieces, kit, paletteIndex, spec);
    const Recipe rc = makeRecipe(style, spec);
    const float hx = spec.halfSize.x;
    const float hz = spec.halfSize.y;
    const int floors = std::max(1, spec.floors);
    const bool shop = spec.shopFacade >= 0;
    const float groundH = shop ? style.shopFloorHeight : rc.floorH;
    const float wallTop = groundH + static_cast<float>(floors - 1) * rc.floorH;
    auto floorBase = [&](int f) { return f == 0 ? 0.0f : groundH + static_cast<float>(f - 1) * rc.floorH; };
    const glm::vec3 up(0, 1, 0);
    std::vector<Blocker> blockers;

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
    auto blocked = [&](glm::vec3 p) {
        for (const Blocker& bl : blockers) {
            if (bl.contains(p, windowHalf)) {
                return true;
            }
        }
        return false;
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

        if (shopHere) {
            const std::vector<float> shops = distribute(fa.length, shopHalf + 0.5f, style.shopfrontSpacing,
                                                        2.0f * shopHalf + 0.3f);
            for (float x : shops) {
                if ((hasDoor && std::abs(x) < shopHalf + 0.8f) || blocked(local(x, 0.5f))) {
                    continue;
                }
                b.piece(style.shopfrontPiece, onFacade(fa.center, tangent, fa.outward, x, 0.0f));
                b.piece(style.awningPiece, onFacade(fa.center, tangent, fa.outward, x, 2.62f));
                openings.push_back({x - shopHalf, x + shopHalf, 0.0f, 3.3f});
            }
        }
        if (hasDoor && !blocked(local(0.0f, 0.5f))) {
            b.piece(style.doorPiece, onFacade(fa.center, tangent, fa.outward, 0.0f, 0.0f));
            openings.push_back({-0.8f, 0.8f, 0.0f, 3.4f});
        }

        for (int f = shopHere ? 1 : 0; f < floors; ++f) {
            const bool ground = f == 0;
            const bool top = f == floors - 1 && f > 0;
            std::string windowName = style.windowPiece;
            if (ground && rc.arched && !style.archWindowPiece.empty()) {
                windowName = style.archWindowPiece;
            } else if (top && rc.smallTop) {
                windowName = "window_small";
            }
            const float y = floorBase(f) + std::max(style.sillHeight, ground ? style.plinthHeight + 0.35f : 0.0f);
            for (size_t i = 0; i < xs.size(); ++i) {
                const float x = xs[i];
                if (hasDoor && ground && std::abs(x) < 0.9f + windowHalf) {
                    continue; // Platz für die Tür
                }
                if (blocked(local(x, y))) {
                    continue; // hinter Erker oder Turm
                }
                b.piece(windowName, onFacade(fa.center, tangent, fa.outward, x, y), roomFor(fi, f, i, x));
                {
                    const KitPiece* wp = kit.piece(windowName);
                    const float wTop = wp ? wp->boundsMax.y : 1.8f;
                    openings.push_back({x - windowHalf - 0.05f, x + windowHalf + 0.05f, y - 0.15f, y + wTop});
                }

                // Balkon (vorne, Obergeschosse, abwechselnd wenn eng)
                const bool balconyHere = rc.balconies && fi == static_cast<int>(Facade::Front) && !ground &&
                                         !top && ((gap >= 2.8f) || ((i + static_cast<size_t>(f)) % 2 == 0)) &&
                                         !pairedHere;
                if (balconyHere) {
                    b.piece(style.balconyPiece, onFacade(fa.center, tangent, fa.outward, x, floorBase(f) + 0.02f));
                    openings.push_back({x - 1.35f, x + 1.35f, floorBase(f) - 0.5f, floorBase(f) + 1.1f});
                    continue; // keine Läden/Blumen am Balkonfenster
                }
                const bool fitsAtCorner = std::abs(x) + shutterHalf <= fa.length * 0.5f - 0.05f;
                if (roomForShutters && fitsAtCorner && windowName == style.windowPiece &&
                    rand01(spec.seed, static_cast<uint32_t>(fi), static_cast<uint32_t>(f), static_cast<uint32_t>(i)) <
                        style.shutterChance) {
                    b.piece(style.shutterPiece, onFacade(fa.center, tangent, fa.outward, x, y));
                }
                if (!style.flowerBoxPiece.empty() && windowName != "window_small" &&
                    rand01(spec.seed + 99u, static_cast<uint32_t>(fi), static_cast<uint32_t>(f),
                           static_cast<uint32_t>(i)) < style.flowerBoxChance) {
                    b.piece(style.flowerBoxPiece, onFacade(fa.center, tangent, fa.outward, x, y - 0.30f));
                }
            }

            // Fachwerk in den Obergeschossen: Riegel, Ständer, Streben
            if (rc.timber && !ground) {
                const float fb = floorBase(f);
                const float ft = (f == floors - 1) ? wallTop - 0.22f : floorBase(f + 1) - 0.05f;
                const float half = fa.length * 0.5f;
                auto beam = [&](float u0, float u1, float v0, float v1) {
                    b.box(local(u0, v0) + fa.outward * 0.0f, local(u1, v1) + fa.outward * 0.05f, Role::Timber);
                };
                beam(-half, half, fb, fb + 0.18f);                 // Schwelle
                beam(-half, half, y - 0.16f, y - 0.04f);           // Brüstungsriegel
                beam(-half, half, ft - 0.16f, ft);                 // Rähm
                std::vector<float> posts = {-half + 0.06f, half - 0.06f};
                for (float x : xs) {
                    posts.push_back(x - windowHalf - 0.12f);
                    posts.push_back(x + windowHalf + 0.12f);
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
        // Darf hier ein Efeu-Büschel sitzen? (nicht über Fenster, Tür, Erker, Turm, Hauskante)
        auto inOpening = [&](float x, float y) {
            if (std::abs(x) > fa.length * 0.5f - 0.3f || blocked(fa.center + tangent * x + up * y)) {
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

    // --- Eiszapfen: hängen in Abschnitten von 1,2 m an einer Kante (a -> b, lokal), nicht überall ---
    auto icicleRow = [&](glm::vec3 a, glm::vec3 c, glm::vec3 outward, float chance, uint32_t salt) {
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
            const glm::mat4 m(glm::vec4(tangent, 0), glm::vec4(up, 0), glm::vec4(outward, 0), glm::vec4(p, 1));
            b.piece(rand01(spec.seed, 950u + salt, iu) < 0.5f ? "icicles" : "icicles_b", m);
        }
    };

    // --- Dach ------------------------------------------------------------------
    if (rc.roof == RoofKind::Flat) {
        b.setMaterialOverride(Material::Gravel); // Flachdach: Kies
        b.box({-hx, wallTop, -hz}, {hx, wallTop + 0.12f, hz}, Role::Plinth);
        b.setMaterialOverride(std::nullopt);
        const float t = 0.3f; // Attika rundherum
        // Schnee auf dem Flachdach, innerhalb der Attika
        b.box({-hx + t, wallTop + 0.12f, -hz + t}, {hx - t, wallTop + 0.30f, hz - t}, Role::Snow);
        // Eiszapfen an der Attika (vorne und hinten, seltener als an Traufen)
        icicleRow({-hx, wallTop + 0.6f, -hz - 0.12f}, {hx, wallTop + 0.6f, -hz - 0.12f}, {0, 0, -1}, 0.35f, 1u);
        icicleRow({-hx, wallTop + 0.6f, hz + 0.12f}, {hx, wallTop + 0.6f, hz + 0.12f}, {0, 0, 1}, 0.35f, 2u);
        b.box({-hx - 0.1f, wallTop, -hz - 0.1f}, {hx + 0.1f, wallTop + 0.6f, -hz + t}, Role::Accent);
        b.box({-hx - 0.1f, wallTop, hz - t}, {hx + 0.1f, wallTop + 0.6f, hz + 0.1f}, Role::Accent);
        b.box({-hx - 0.1f, wallTop, -hz + t}, {-hx + t, wallTop + 0.6f, hz - t}, Role::Accent);
        b.box({hx - t, wallTop, -hz + t}, {hx + 0.1f, wallTop + 0.6f, hz - t}, Role::Accent);
        if (spec.attic && hx > 3.5f && hz > 3.5f) {
            const float s = 1.8f; // Dachgeschoss zurückgesetzt
            b.box({-hx + s, wallTop, -hz + s}, {hx - s, wallTop + 2.7f, hz - s}, Role::Wall);
            b.box({-hx + s - 0.2f, wallTop + 2.7f, -hz + s - 0.2f}, {hx - s + 0.2f, wallTop + 2.9f, hz - s + 0.2f},
                  Role::Plinth);
            for (float x : distribute(2.0f * (hx - s), 1.0f, 2.4f, 1.6f)) {
                b.piece("window_small", onFacade({0, 0, -hz + s}, {-1, 0, 0}, {0, 0, -1}, x, wallTop + 0.9f));
            }
        }
        return wallTop + 0.12f; // Oberkante des Kiesdachs (darauf kann ein weiterer Baukörper stehen)
    }

    const bool alongX = rc.roof == RoofKind::GableFront ? false : (rc.eavesToStreet || hx >= hz);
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

    if (rc.roof == RoofKind::Mansard) {
        const float lowTan = std::tan(glm::radians(70.0f));
        const float hb = std::min(2.6f, halfAcross * lowTan * 0.6f);
        const float d = hb / lowTan;
        const float bA = halfAlong - d;
        const float bC = halfAcross - d;
        const float yb = wallTop + hb;
        const float upTan = std::tan(glm::radians(20.0f));
        const float ridgeH2 = bC * upTan;
        const float r2 = std::max(0.05f, bA - bC);
        const float eo = 0.12f;
        auto E = [&](float a, float c) { return L(a * (halfAlong + eo), c * (halfAcross + eo), wallTop - 0.05f); };
        auto B = [&](float a, float c) { return L(a * bA, c * bC, yb); };
        // steiler unterer Teil
        b.slab({E(-1, -1), E(1, -1), B(1, -1), B(-1, -1)}, th, Role::Roof);
        b.slab({E(1, 1), E(-1, 1), B(-1, 1), B(1, 1)}, th, Role::Roof);
        b.slab({E(-1, 1), E(-1, -1), B(-1, -1), B(-1, 1)}, th, Role::Roof);
        b.slab({E(1, -1), E(1, 1), B(1, 1), B(1, -1)}, th, Role::Roof);
        // flacher oberer Teil als Walm
        const glm::vec3 Rm = L(-r2, 0.0f, yb + ridgeH2);
        const glm::vec3 Rp = L(r2, 0.0f, yb + ridgeH2);
        b.slab({B(-1, -1), B(1, -1), Rp, Rm}, th * 0.7f, Role::Roof);
        b.slab({B(1, 1), B(-1, 1), Rm, Rp}, th * 0.7f, Role::Roof);
        b.slab({B(-1, 1), B(-1, -1), Rm}, th * 0.7f, Role::Roof);
        b.slab({B(1, -1), B(1, 1), Rp}, th * 0.7f, Role::Roof);
        ridgeY = yb + ridgeH2;
        // Eiszapfen an allen vier Traufen
        for (int s = -1; s <= 1; s += 2) {
            const float fs = static_cast<float>(s);
            const float ey = wallTop - 0.07f;
            icicleRow(L(-(halfAlong + eo), fs * (halfAcross + eo - 0.04f), ey), L(halfAlong + eo, fs * (halfAcross + eo - 0.04f), ey),
                      L(0.0f, fs, 0.0f) - L(0.0f, 0.0f, 0.0f), 0.55f, 10u + static_cast<uint32_t>(s + 1));
            icicleRow(L(fs * (halfAlong + eo - 0.04f), -(halfAcross + eo), ey), L(fs * (halfAlong + eo - 0.04f), halfAcross + eo, ey),
                      L(fs, 0.0f, 0.0f) - L(0.0f, 0.0f, 0.0f), 0.55f, 20u + static_cast<uint32_t>(s + 1));
        }
        surfaceY = [=](float across) {
            const float a = std::abs(across);
            return a > bC ? wallTop + (halfAcross - a) * lowTan : yb + (bC - a) * upTan;
        };
    } else {
        const float ridgeH = halfAcross * tanPitch;
        const float eaveY = wallTop - o * tanPitch;
        ridgeY = wallTop + ridgeH;
        if (rc.roof == RoofKind::Hip) {
            const float r = std::max(0.05f, halfAlong - halfAcross);
            auto E = [&](float a, float c) { return L(a * (halfAlong + o), c * (halfAcross + o), eaveY); };
            const glm::vec3 Rm = L(-r, 0.0f, ridgeY);
            const glm::vec3 Rp = L(r, 0.0f, ridgeY);
            b.slab({E(-1, -1), E(1, -1), Rp, Rm}, th, Role::Roof);
            b.slab({E(1, 1), E(-1, 1), Rm, Rp}, th, Role::Roof);
            b.slab({E(-1, 1), E(-1, -1), Rm}, th, Role::Roof);
            b.slab({E(1, -1), E(1, 1), Rp}, th, Role::Roof);
        } else {
            // Beim Treppengiebel endet das Dach vorne hinter der Giebelmauer
            const float startAlong = (!alongX && rc.stepped) ? -halfAlong + 0.3f : -halfAlong - o;
            for (int side = -1; side <= 1; side += 2) {
                const float s = static_cast<float>(side);
                b.slab({L(startAlong, s * (halfAcross + o), eaveY), L(halfAlong + o, s * (halfAcross + o), eaveY),
                        L(halfAlong + o, 0.0f, ridgeY), L(startAlong, 0.0f, ridgeY)},
                       th, Role::Roof);
            }
            // Giebel: Dreiecke in Wandfarbe, vorne evtl. als Treppengiebel
            for (int end = -1; end <= 1; end += 2) {
                const float e = static_cast<float>(end) * halfAlong;
                const bool frontEnd = !alongX && end < 0;
                if (frontEnd && rc.stepped) {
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
                const glm::vec3 n = alongX ? glm::vec3(static_cast<float>(end), 0, 0)
                                           : glm::vec3(0, 0, static_cast<float>(end));
                b.polygon({L(e, -halfAcross, wallTop), L(e, halfAcross, wallTop), L(e, 0.0f, wallTop + ridgeH)}, n,
                          Role::Wall);
            }
            // Giebel zur Straße: kleines Fenster im Giebeldreieck
            if (!alongX && ridgeH > 2.0f && !spec.attached[static_cast<size_t>(Facade::Front)]) {
                b.piece("window_small", onFacade({0, 0, -hz}, {-1, 0, 0}, {0, 0, -1}, 0.0f, wallTop + 0.35f));
            }
        }
        surfaceY = [=](float across) { return wallTop + ridgeH * (1.0f - std::abs(across) / halfAcross); };

        // Eiszapfen an den Traufen (beim Walmdach auch an den Stirnseiten)
        const float ey = eaveY - 0.01f;
        const float along0 = (!alongX && rc.stepped) ? -halfAlong + 0.3f : -halfAlong - o;
        for (int s = -1; s <= 1; s += 2) {
            const float fs = static_cast<float>(s);
            const glm::vec3 outAcross = L(0.0f, fs, 0.0f) - L(0.0f, 0.0f, 0.0f);
            icicleRow(L(along0 + 0.1f, fs * (halfAcross + o - 0.06f), ey), L(halfAlong + o - 0.1f, fs * (halfAcross + o - 0.06f), ey),
                      outAcross, 0.6f, 30u + static_cast<uint32_t>(s + 1));
            if (rc.roof == RoofKind::Hip) {
                const glm::vec3 outAlong = L(fs, 0.0f, 0.0f) - L(0.0f, 0.0f, 0.0f);
                icicleRow(L(fs * (halfAlong + o - 0.06f), -(halfAcross + o) + 0.1f, ey),
                          L(fs * (halfAlong + o - 0.06f), halfAcross + o - 0.1f, ey), outAlong, 0.6f,
                          40u + static_cast<uint32_t>(s + 1));
            }
        }
    }

    // --- Gauben auf der vorderen Dachfläche --------------------------------------
    if (rc.dormers && alongX && halfAcross >= 3.0f) {
        const bool mansard = rc.roof == RoofKind::Mansard;
        const float margin = rc.roof == RoofKind::Hip ? halfAcross + 0.8f : 1.6f;
        for (float x : distribute(2.0f * halfAlong, margin, 3.4f, 99.0f)) {
            if (rc.tower != 0 && x * static_cast<float>(rc.tower) > hx - 3.2f) {
                continue;
            }
            const float front = mansard ? -halfAcross + 0.35f : -halfAcross * 0.62f;
            const float base = surfaceY(front) - 0.05f;
            const float h = mansard ? 1.9f : 1.6f;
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
        b.piece(style.chimneyPiece, glm::translate(glm::mat4(1.0f), L(along, across, surfaceY(across) - 0.35f)));
    }
    (void)ridgeY;
    (void)towerTop;
    return wallTop;
}

} // namespace tt
