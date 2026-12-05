#include "game/Construction.h"

#include "render/Materials.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

// Ablauf (Sekunden ab Baubeginn)
constexpr float kUp = 0.8f;      // Gerüst steht
constexpr float kGrow0 = 0.7f;   // Haus beginnt zu wachsen
constexpr float kGrow1 = 3.0f;   // Haus fertig
constexpr float kDown0 = 3.25f;  // Gerüst wird abgebaut (in der Staubwolke) ...
constexpr float kDown1 = 3.9f;   // ... und ist weg
constexpr float kEnd = 5.3f;     // letzter Staub verzogen
constexpr float kLevel = 2.0f;   // Abstand der Gerüstlagen
constexpr float kPoleOut = 0.6f; // Gerüst steht so weit vor der Hitbox (die schon den Dachüberstand enthält)
constexpr float kDeckIn = 0.2f;  // Laufbretter beginnen so weit vor der Hitbox

const glm::vec3 kPoleColor(0.30f, 0.18f, 0.09f);
const glm::vec3 kPlankColor(0.52f, 0.36f, 0.20f);
const glm::vec3 kTarpColors[2] = {{0.70f, 0.74f, 0.66f}, {0.52f, 0.60f, 0.70f}};

float hash01(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFF) / 16777215.0f;
}

float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

// Quader mit halben Achsen ex/ey/ez um c
void box(MeshData& m, glm::vec3 c, glm::vec3 ex, glm::vec3 ey, glm::vec3 ez, glm::vec3 color, Material mat) {
    const glm::vec3 axes[3] = {ex, ey, ez};
    const float material = materialValue(mat);
    for (int a = 0; a < 3; ++a) {
        const glm::vec3 u = axes[(a + 1) % 3];
        const glm::vec3 v = axes[(a + 2) % 3];
        if (glm::length(axes[a]) < 1e-6f) {
            continue;
        }
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            const glm::vec3 n = axes[a] * static_cast<float>(sgn);
            const glm::vec3 fc = c + n;
            const glm::vec3 nn = glm::normalize(n);
            const auto base = static_cast<uint32_t>(m.vertices.size());
            m.vertices.push_back({fc - u - v, nn, color, material});
            m.vertices.push_back({fc + u - v, nn, color, material});
            m.vertices.push_back({fc + u + v, nn, color, material});
            m.vertices.push_back({fc - u + v, nn, color, material});
            m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
    }
}

// Balken von a nach b mit quadratischem Querschnitt
void beam(MeshData& m, glm::vec3 a, glm::vec3 b, float thickness, glm::vec3 color) {
    const glm::vec3 d = b - a;
    const float len = glm::length(d);
    if (len < 1e-3f) {
        return;
    }
    const glm::vec3 dir = d / len;
    const glm::vec3 up = std::abs(dir.y) < 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
    const glm::vec3 u = glm::normalize(glm::cross(dir, up)) * (thickness * 0.5f);
    const glm::vec3 v = glm::normalize(glm::cross(dir, u)) * (thickness * 0.5f);
    box(m, (a + b) * 0.5f, d * 0.5f, u, v, color, Material::Wood);
}

} // namespace

void Construction::start(const LotCollection::HouseHit& hit, float now) {
    // Dasselbe Haus nochmal (z. B. gleich wieder aufgestockt): neu anfangen
    std::erase_if(m_sites, [&](const Site& s) { return glm::distance(s.center, hit.center) < 0.5f; });
    Site s;
    s.center = hit.center;
    s.axisX = hit.axisX;
    s.axisY = hit.axisY;
    s.half = hit.halfSize;
    s.baseY = hit.baseY;
    s.topY = hit.topY;
    s.start = now;
    s.seed = static_cast<uint32_t>(std::abs(hit.center.x * 73.0f) + std::abs(hit.center.y * 151.0f)) * 2654435761u + 17u;
    m_sites.push_back(s);
}

void Construction::update(float now) {
    if (m_freeze >= 0.0f) {
        return;
    }
    std::erase_if(m_sites, [&](const Site& s) { return now - s.start > kEnd; });
}

float Construction::age(const Site& s, float now) const {
    return m_freeze >= 0.0f ? m_freeze : now - s.start;
}

float Construction::scaffoldTop(const Site& s, float a) {
    const float full = s.topY + 1.0f; // Geländer über der obersten Lage
    if (a < kUp) {
        const float k = a / kUp;
        return s.baseY + (full - s.baseY) * (1.0f - (1.0f - k) * (1.0f - k));
    }
    if (a < kDown0) {
        return full;
    }
    const float k = std::clamp((a - kDown0) / (kDown1 - kDown0), 0.0f, 1.0f);
    return s.baseY + (full - s.baseY) * (1.0f - k * k);
}

float Construction::buildEdge(const Site& s, float a) {
    if (a >= kGrow1) {
        return s.topY + 100.0f;
    }
    const float k = smooth01((a - kGrow0) / (kGrow1 - kGrow0));
    return s.baseY + 0.02f + (s.topY - s.baseY + 0.3f) * k;
}

std::vector<glm::vec4> Construction::shaderSites(float now) const {
    std::vector<glm::vec4> out;
    for (const Site& s : m_sites) {
        const float a = age(s, now);
        if (a >= kGrow1 || static_cast<int>(out.size()) >= 2 * kMaxBuildSites) {
            continue;
        }
        out.emplace_back(s.center.x, s.center.y, s.axisX.x, s.axisX.y);
        out.emplace_back(s.half.x + 0.15f, s.half.y + 0.15f, buildEdge(s, a), s.baseY);
    }
    return out;
}

MeshData Construction::scaffold(float now) const {
    MeshData mesh;
    for (const Site& s : m_sites) {
        appendSite(mesh, s, age(s, now));
    }
    return mesh;
}

void Construction::appendSite(MeshData& mesh, const Site& s, float a) const {
    const float top = scaffoldTop(s, a);
    if (top <= s.baseY + 0.05f) {
        return;
    }
    const glm::vec3 ax(s.axisX.x, 0.0f, s.axisX.y);
    const glm::vec3 az(s.axisY.x, 0.0f, s.axisY.y);
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    auto W = [&](float x, float y, float z) { return glm::vec3(s.center.x, y, s.center.y) + ax * x + az * z; };
    const float X = s.half.x + kPoleOut;
    const float Z = s.half.y + kPoleOut;
    const float Xi = s.half.x + kDeckIn;
    const float Zi = s.half.y + kDeckIn;
    const glm::vec2 corner[4] = {{-X, -Z}, {X, -Z}, {X, Z}, {-X, Z}};
    const glm::vec2 outward[4] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};

    for (int side = 0; side < 4; ++side) {
        const glm::vec2 p0 = corner[side];
        const glm::vec2 p1 = corner[(side + 1) % 4];
        const float len = glm::distance(p0, p1);
        const int bays = std::max(1, static_cast<int>(std::ceil(len / 2.4f)));
        auto at = [&](float t) { return p0 + (p1 - p0) * t; };
        // Stangen (die letzte steht an der nächsten Ecke und gehört zur nächsten Seite)
        for (int k = 0; k < bays; ++k) {
            const glm::vec2 p = at(static_cast<float>(k) / static_cast<float>(bays));
            beam(mesh, W(p.x, s.baseY, p.y), W(p.x, top, p.y), 0.1f, kPoleColor);
        }
        // Lagen: Riegel, Laufbretter, Geländer, Schrägstreben, Planen
        int level = 0;
        for (float y = s.baseY + kLevel; y <= s.topY + 0.3f; y += kLevel, ++level) {
            if (y > top) {
                break;
            }
            beam(mesh, W(p0.x, y, p0.y), W(p1.x, y, p1.y), 0.07f, kPoleColor);
            if (y + 1.0f <= top) {
                beam(mesh, W(p0.x, y + 1.0f, p0.y), W(p1.x, y + 1.0f, p1.y), 0.05f, kPoleColor);
            }
            // Laufbretter zwischen Haus und Stangen (an den Seiten links/rechts ohne die Ecken)
            const glm::vec2 o = outward[side];
            glm::vec2 c(0.0f);
            glm::vec2 h(0.0f);
            if (side % 2 == 0) {
                c = glm::vec2(0.0f, o.y * (Z + Zi) * 0.5f);
                h = glm::vec2(X, (Z - Zi) * 0.5f);
            } else {
                c = glm::vec2(o.x * (X + Xi) * 0.5f, 0.0f);
                h = glm::vec2((X - Xi) * 0.5f, Zi);
            }
            box(mesh, W(c.x, y - 0.03f, c.y), ax * h.x, up * 0.03f, az * h.y, kPlankColor, Material::Wood);
            for (int k = 0; k < bays; ++k) {
                const glm::vec2 q0 = at(static_cast<float>(k) / static_cast<float>(bays));
                const glm::vec2 q1 = at(static_cast<float>(k + 1) / static_cast<float>(bays));
                // Schrägstrebe, abwechselnd steigend/fallend
                if ((k + level) % 2 == 0) {
                    beam(mesh, W(q0.x, y - kLevel, q0.y), W(q1.x, y, q1.y), 0.05f, kPoleColor);
                } else {
                    beam(mesh, W(q1.x, y - kLevel, q1.y), W(q0.x, y, q0.y), 0.05f, kPoleColor);
                }
                // Plane vor manchen Feldern
                const float r = hash01(s.seed, static_cast<uint32_t>(side * 1000 + level * 50 + k));
                if (r < 0.28f) {
                    const glm::vec2 m = (q0 + q1) * 0.5f + o * 0.12f;
                    const glm::vec2 along = (q1 - q0) * 0.5f * 0.96f;
                    const glm::vec3 alongW = ax * along.x + az * along.y;
                    const glm::vec3 outW = glm::normalize(ax * o.x + az * o.y) * 0.015f;
                    box(mesh, W(m.x, y - kLevel * 0.5f, m.y), alongW, up * (kLevel * 0.48f), outW,
                        kTarpColors[r < 0.14f ? 0 : 1], Material::Fabric);
                }
            }
        }
    }

    // Arbeitsboden an der Baukante: das Haus wächst darunter hervor
    const float edge = buildEdge(s, a);
    if (a > kGrow0 && edge < s.topY - 0.05f) {
        box(mesh, W(0.0f, edge - 0.06f, 0.0f), ax * (s.half.x + 0.12f), up * 0.05f, az * (s.half.y + 0.12f), kPlankColor,
            Material::Wood);
    }
}

std::vector<InstanceData> Construction::dust(float now) const {
    std::vector<InstanceData> out;
    auto puff = [&](glm::vec3 p, float alpha, float seed, float size) {
        if (alpha > 0.003f) {
            out.push_back({glm::translate(glm::mat4(1.0f), p), glm::vec4(alpha, seed, size, 0.0f)});
        }
    };
    for (const Site& s : m_sites) {
        const float a = age(s, now);
        auto R = [&](uint32_t k) { return hash01(s.seed, 7000u + k); };
        const glm::vec3 ax(s.axisX.x, 0.0f, s.axisX.y);
        const glm::vec3 az(s.axisY.x, 0.0f, s.axisY.y);
        const glm::vec3 c3(s.center.x, 0.0f, s.center.y);
        // Punkt auf dem Rand eines Rechtecks (halbe Maße hx/hz), u = 0..1 rundherum; dazu Richtung nach außen
        auto rim = [&](float u, float hx, float hz, glm::vec3& out3) {
            const float per = 4.0f * (hx + hz);
            float d = u * per;
            glm::vec2 l;
            glm::vec2 o;
            if (d < 2.0f * hx) {
                l = {-hx + d, -hz};
                o = {0, -1};
            } else if ((d -= 2.0f * hx) < 2.0f * hz) {
                l = {hx, -hz + d};
                o = {1, 0};
            } else if ((d -= 2.0f * hz) < 2.0f * hx) {
                l = {hx - d, hz};
                o = {0, 1};
            } else {
                d -= 2.0f * hx;
                l = {-hx, hz - d};
                o = {-1, 0};
            }
            out3 = ax * o.x + az * o.y;
            return c3 + ax * l.x + az * l.y;
        };
        const float X = s.half.x + kPoleOut;
        const float Z = s.half.y + kPoleOut;
        const float height = s.topY - s.baseY;

        // 1. Staub am Boden, solange gebaut wird
        const float env = smooth01(a / 0.3f) * (1.0f - smooth01((a - 2.8f) / 0.4f));
        for (uint32_t i = 0; i < 16 && env > 0.0f; ++i) {
            const float t = std::fmod(a / 1.4f + R(i), 1.0f);
            glm::vec3 o;
            const glm::vec3 p = rim(R(100 + i), X, Z, o);
            puff(p + o * (0.4f * t) + glm::vec3(0.0f, s.baseY + 0.3f + t * 1.2f, 0.0f), env * std::sin(3.14159f * t) * 0.5f,
                 R(200 + i), 0.7f + 1.3f * t);
        }
        // 2. Staub an der Baukante, wo das Haus gerade wächst
        if (a > kGrow0 && a < kGrow1) {
            const float env2 = smooth01((a - kGrow0) / 0.3f) * (1.0f - smooth01((a - kGrow1 + 0.3f) / 0.3f));
            const float edge = buildEdge(s, a);
            for (uint32_t i = 0; i < 12; ++i) {
                const float t = std::fmod(a / 1.0f + R(300 + i), 1.0f);
                glm::vec3 o;
                const glm::vec3 p = rim(R(400 + i), s.half.x, s.half.y, o);
                puff(p + o * (0.5f + 0.5f * t) + glm::vec3(0.0f, edge + t * 0.8f, 0.0f),
                     env2 * std::sin(3.14159f * t) * 0.45f, R(500 + i), 0.5f + 0.9f * t);
            }
        }
        // 3. Große Wolke: darin verschwindet das Gerüst
        const float life = 1.9f;
        for (uint32_t i = 0; i < 52; ++i) {
            const float b0 = 2.85f + R(600 + i) * 0.45f;
            const float b = a - b0;
            if (b <= 0.0f || b >= life) {
                continue;
            }
            glm::vec3 o;
            glm::vec3 p;
            if (i < 44) {
                p = rim(R(700 + i), X, Z, o) + glm::vec3(0.0f, s.baseY + R(800 + i) * (height + 1.0f), 0.0f);
            } else { // ein paar über dem Dach
                o = glm::normalize(ax * (R(900 + i) - 0.5f) + az * (R(950 + i) - 0.5f) + glm::vec3(0.0f, 0.001f, 0.0f));
                p = c3 + ax * ((R(1000 + i) - 0.5f) * s.half.x) + az * ((R(1050 + i) - 0.5f) * s.half.y) +
                    glm::vec3(0.0f, s.topY - 0.5f + R(1100 + i) * 1.5f, 0.0f);
            }
            const float k = b / life;
            const float size = (1.6f + 2.4f * std::sqrt(k)) * (0.8f + 0.4f * R(1200 + i));
            const float alpha = smooth01(b / 0.2f) * std::pow(1.0f - k, 1.3f) * 0.9f;
            puff(p + o * (0.9f * b) + glm::vec3(0.0f, 0.5f * b, 0.0f), alpha, R(1300 + i), size);
        }
    }
    return out;
}

} // namespace tt
