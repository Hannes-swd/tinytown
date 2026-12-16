#include "game/FirstPerson.h"

#include "assets/Kit.h"
#include "city/Lots.h"
#include "city/Terrain.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace tt {

// ===========================================================================
// Kollisionswelt
// ===========================================================================

int WalkWorld::binOf(glm::vec2 p) const {
    const int x = static_cast<int>(std::floor((p.x - m_origin.x) / kBin));
    const int z = static_cast<int>(std::floor((p.y - m_origin.y) / kBin));
    if (x < 0 || z < 0 || x >= m_side || z >= m_side) {
        return -1;
    }
    return z * m_side + x;
}

void WalkWorld::addFloor(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
    const auto id = static_cast<uint32_t>(m_floors.size());
    m_floors.push_back({a, b, c});
    const glm::vec2 lo = glm::min(glm::vec2(a.x, a.z), glm::min(glm::vec2(b.x, b.z), glm::vec2(c.x, c.z)));
    const glm::vec2 hi = glm::max(glm::vec2(a.x, a.z), glm::max(glm::vec2(b.x, b.z), glm::vec2(c.x, c.z)));
    const int x0 = std::max(0, static_cast<int>(std::floor((lo.x - m_origin.x) / kBin)));
    const int z0 = std::max(0, static_cast<int>(std::floor((lo.y - m_origin.y) / kBin)));
    const int x1 = std::min(m_side - 1, static_cast<int>(std::floor((hi.x - m_origin.x) / kBin)));
    const int z1 = std::min(m_side - 1, static_cast<int>(std::floor((hi.y - m_origin.y) / kBin)));
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            m_floorBins[static_cast<size_t>(z * m_side + x)].push_back(id);
        }
    }
}

void WalkWorld::addWall(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
    // Steile Fläche -> waagrechte Strecke (die zwei am weitesten auseinanderliegenden Ecken)
    const glm::vec2 p[3] = {{a.x, a.z}, {b.x, b.z}, {c.x, c.z}};
    float best = -1.0f;
    int bi = 0;
    int bj = 1;
    for (int i = 0; i < 3; ++i) {
        for (int j = i + 1; j < 3; ++j) {
            const float d = glm::distance(p[i], p[j]);
            if (d > best) {
                best = d;
                bi = i;
                bj = j;
            }
        }
    }
    Wall w;
    w.a = p[bi];
    w.b = p[bj];
    w.y0 = std::min(a.y, std::min(b.y, c.y));
    w.y1 = std::max(a.y, std::max(b.y, c.y));
    const auto id = static_cast<uint32_t>(m_walls.size());
    m_walls.push_back(w);
    const glm::vec2 lo = glm::min(w.a, w.b) - 0.01f;
    const glm::vec2 hi = glm::max(w.a, w.b) + 0.01f;
    const int x0 = std::max(0, static_cast<int>(std::floor((lo.x - m_origin.x) / kBin)));
    const int z0 = std::max(0, static_cast<int>(std::floor((lo.y - m_origin.y) / kBin)));
    const int x1 = std::min(m_side - 1, static_cast<int>(std::floor((hi.x - m_origin.x) / kBin)));
    const int z1 = std::min(m_side - 1, static_cast<int>(std::floor((hi.y - m_origin.y) / kBin)));
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            m_wallBins[static_cast<size_t>(z * m_side + x)].push_back(id);
        }
    }
}

void WalkWorld::addTriangle(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
    // nur im Umkreis
    const glm::vec2 lo = glm::min(glm::vec2(a.x, a.z), glm::min(glm::vec2(b.x, b.z), glm::vec2(c.x, c.z)));
    const glm::vec2 hi = glm::max(glm::vec2(a.x, a.z), glm::max(glm::vec2(b.x, b.z), glm::vec2(c.x, c.z)));
    const glm::vec2 rlo = m_origin;
    const glm::vec2 rhi = m_origin + glm::vec2(static_cast<float>(m_side) * kBin);
    if (hi.x < rlo.x || hi.y < rlo.y || lo.x > rhi.x || lo.y > rhi.y) {
        return;
    }
    // hoch oben (Dächer, obere Geschosse) spielt keine Rolle
    const float minY = std::min(a.y, std::min(b.y, c.y));
    const glm::vec2 mid = (glm::vec2(a.x, a.z) + glm::vec2(b.x, b.z) + glm::vec2(c.x, c.z)) / 3.0f;
    const int bin = binOf(glm::clamp(mid, rlo, rhi - 0.01f));
    const float est = bin >= 0 ? m_groundEst[static_cast<size_t>(bin)] : 0.0f;
    if (minY > est + 3.0f) { // Kopf beim Springen bleibt darunter
        return;
    }
    glm::vec3 n = glm::cross(b - a, c - a);
    const float len = glm::length(n);
    if (len < 1e-7f) {
        return;
    }
    n /= len;
    if (std::abs(n.y) >= 0.6f) {
        addFloor(a, b, c);
    } else {
        addWall(a, b, c);
    }
}

void WalkWorld::rebuild(glm::vec2 center, float radius, const Terrain& terrain, const LotCollection& lots,
                        std::span<const MeshData* const> meshes, const Kit& kit,
                        const std::vector<std::vector<InstanceData>>& perPiece) {
    begin(center, radius, terrain, lots, meshes, kit, perPiece);
    step(1e9);
}

void WalkWorld::begin(glm::vec2 center, float radius, const Terrain& terrain, const LotCollection& lots,
                      std::span<const MeshData* const> meshes, const Kit& kit,
                      const std::vector<std::vector<InstanceData>>& perPiece) {
    const auto t0 = std::chrono::steady_clock::now();
    m_terrain = &terrain;
    m_center = center;
    m_radius = radius;
    m_side = static_cast<int>(std::ceil(2.0f * radius / kBin));
    m_origin = center - glm::vec2(static_cast<float>(m_side) * kBin * 0.5f);
    m_floors.clear();
    m_walls.clear();
    m_floorBins.assign(static_cast<size_t>(m_side * m_side), {});
    m_wallBins.assign(static_cast<size_t>(m_side * m_side), {});
    m_groundEst.assign(static_cast<size_t>(m_side * m_side), 0.0f);
    for (int z = 0; z < m_side; ++z) {
        for (int x = 0; x < m_side; ++x) {
            const glm::vec2 p = m_origin + (glm::vec2(static_cast<float>(x), static_cast<float>(z)) + 0.5f) * kBin;
            m_groundEst[static_cast<size_t>(z * m_side + x)] =
                std::max(terrain.heightAt(p), lots.surfaceAt(p).value_or(-1e9f));
        }
    }
    m_jobMeshes.assign(meshes.begin(), meshes.end());
    m_jobKit = &kit;
    m_jobPieces = &perPiece;
    m_mi = m_ti = m_pi = m_ii = 0;
    m_building = true;
    m_meshMs = 0.0;
    m_buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

bool WalkWorld::step(double budgetMs) {
    if (!m_building) {
        return true;
    }
    const auto t0 = std::chrono::steady_clock::now();
    auto elapsed = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
    auto finish = [&](bool done) {
        const double ms = elapsed();
        m_buildMs += ms;
        if (done) {
            m_building = false;
            m_jobMeshes.clear();
        }
        return done;
    };
    const glm::vec2 rlo = m_origin;
    const glm::vec2 rhi = m_origin + glm::vec2(static_cast<float>(m_side) * kBin);
    // feste Meshes, in Stücken zu 4096 Dreiecken
    while (m_mi < m_jobMeshes.size()) {
        const MeshData* mesh = m_jobMeshes[m_mi];
        if (mesh == nullptr || m_ti + 2 >= mesh->indices.size()) {
            ++m_mi;
            m_ti = 0;
            continue;
        }
        const auto& v = mesh->vertices;
        const auto& idx = mesh->indices;
        const size_t end = std::min(idx.size(), m_ti + 3 * 4096);
        for (size_t i = m_ti; i + 2 < end; i += 3) {
            if (idx[i] >= v.size() || idx[i + 1] >= v.size() || idx[i + 2] >= v.size()) {
                continue;
            }
            const glm::vec3& a = v[idx[i]].position;
            const glm::vec3& b = v[idx[i + 1]].position;
            const glm::vec3& c = v[idx[i + 2]].position;
            if (std::max(a.y, std::max(b.y, c.y)) < -50.0f) {
                continue;
            }
            const float minX = std::min(a.x, std::min(b.x, c.x));
            const float maxX = std::max(a.x, std::max(b.x, c.x));
            const float minZ = std::min(a.z, std::min(b.z, c.z));
            const float maxZ = std::max(a.z, std::max(b.z, c.z));
            if (maxX < rlo.x || minX > rhi.x || maxZ < rlo.y || minZ > rhi.y) {
                continue;
            }
            addTriangle(a, b, c);
        }
        m_ti = end;
        if (elapsed() > budgetMs) {
            return finish(false);
        }
    }
    if (m_meshMs == 0.0) {
        m_meshMs = m_buildMs + elapsed();
    }
    // Bauteile (Instanzen): nur in der Nähe und nicht hoch oben
    const auto& pieces = m_jobKit->pieces();
    const auto& perPiece = *m_jobPieces;
    int sinceCheck = 0;
    for (; m_pi < perPiece.size() && m_pi < pieces.size(); ++m_pi, m_ii = 0) {
        const KitPiece& kp = pieces[m_pi];
        if (perPiece[m_pi].empty() || kp.parts.empty()) {
            continue;
        }
        const float reach = std::max(glm::length(glm::vec2(kp.boundsMin.x, kp.boundsMin.z)),
                                     glm::length(glm::vec2(kp.boundsMax.x, kp.boundsMax.z)));
        const auto& list = perPiece[m_pi];
        for (; m_ii < list.size(); ++m_ii) {
            if (++sinceCheck >= 32) {
                sinceCheck = 0;
                if (elapsed() > budgetMs) {
                    return finish(false);
                }
            }
            glm::mat4 m = list[m_ii].model;
            m[0][3] = 0.0f; // Zusatzwerte (Raum, Skin) in der 4. Zeile entfernen
            m[1][3] = 0.0f;
            m[2][3] = 0.0f;
            m[3][3] = 1.0f;
            const glm::vec2 t(m[3].x, m[3].z);
            const float scale = glm::length(glm::vec3(m[0]));
            if (t.x + reach * scale < rlo.x || t.x - reach * scale > rhi.x || t.y + reach * scale < rlo.y ||
                t.y - reach * scale > rhi.y) {
                continue;
            }
            const int bin = binOf(glm::clamp(t, rlo, rhi - 0.01f));
            const float est = bin >= 0 ? m_groundEst[static_cast<size_t>(bin)] : 0.0f;
            if (m[3].y + kp.boundsMin.y * scale > est + 3.0f) {
                continue; // ganz oben am Haus
            }
            sinceCheck += 4; // Instanzen mit Dreiecken sind teurer
            for (const KitPiece::Part& part : kp.parts) {
                for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                    const glm::vec3 a = glm::vec3(m * glm::vec4(part.positions[part.indices[i]], 1.0f));
                    const glm::vec3 b = glm::vec3(m * glm::vec4(part.positions[part.indices[i + 1]], 1.0f));
                    const glm::vec3 c = glm::vec3(m * glm::vec4(part.positions[part.indices[i + 2]], 1.0f));
                    addTriangle(a, b, c);
                }
            }
        }
    }
    return finish(true);
}

namespace {

// Höhe des Dreiecks (a, b, c) über dem Punkt p (x/z); false = p liegt nicht darin
bool heightOn(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, glm::vec2 p, float& y) {
    const glm::vec2 v0(b.x - a.x, b.z - a.z);
    const glm::vec2 v1(c.x - a.x, c.z - a.z);
    const glm::vec2 v2(p.x - a.x, p.y - a.z);
    const float den = v0.x * v1.y - v1.x * v0.y;
    if (std::abs(den) < 1e-9f) {
        return false;
    }
    const float u = (v2.x * v1.y - v1.x * v2.y) / den;
    const float w = (v0.x * v2.y - v2.x * v0.y) / den;
    if (u < -1e-4f || w < -1e-4f || u + w > 1.0001f) {
        return false;
    }
    y = a.y + u * (b.y - a.y) + w * (c.y - a.y);
    return true;
}

glm::vec2 closestOnSegment(glm::vec2 a, glm::vec2 b, glm::vec2 p) {
    const glm::vec2 ab = b - a;
    const float l2 = glm::dot(ab, ab);
    const float t = l2 > 1e-10f ? std::clamp(glm::dot(p - a, ab) / l2, 0.0f, 1.0f) : 0.0f;
    return a + ab * t;
}

} // namespace

float WalkWorld::groundAt(glm::vec2 p, float feetY, float maxStep, bool* water) const {
    const float terrainY = m_terrain != nullptr ? m_terrain->heightAt(p) : 0.0f;
    float best = terrainY;
    bool onFloor = false;
    const int bin = binOf(p);
    if (bin >= 0) {
        for (uint32_t id : m_floorBins[static_cast<size_t>(bin)]) {
            const Floor& f = m_floors[id];
            float y = 0.0f;
            if (heightOn(f.a, f.b, f.c, p, y) && y <= feetY + maxStep && y > best) {
                best = y;
                onFloor = onFloor || y > terrainY + 0.03f;
            }
        }
    }
    if (water != nullptr) {
        *water = !onFloor && m_terrain != nullptr && m_terrain->riverEdgeAt(p) < 0.0f;
    }
    return best;
}

void WalkWorld::pushOut(glm::vec2& p, float feetY, float maxStep, float bodyHeight, float radius) const {
    for (int iter = 0; iter < 3; ++iter) {
        bool moved = false;
        const int x0 = static_cast<int>(std::floor((p.x - radius - m_origin.x) / kBin));
        const int z0 = static_cast<int>(std::floor((p.y - radius - m_origin.y) / kBin));
        const int x1 = static_cast<int>(std::floor((p.x + radius - m_origin.x) / kBin));
        const int z1 = static_cast<int>(std::floor((p.y + radius - m_origin.y) / kBin));
        for (int z = std::max(z0, 0); z <= std::min(z1, m_side - 1); ++z) {
            for (int x = std::max(x0, 0); x <= std::min(x1, m_side - 1); ++x) {
                for (uint32_t id : m_wallBins[static_cast<size_t>(z * m_side + x)]) {
                    const Wall& w = m_walls[id];
                    if (w.y1 <= feetY + maxStep || w.y0 >= feetY + bodyHeight) {
                        continue;
                    }
                    const glm::vec2 q = closestOnSegment(w.a, w.b, p);
                    glm::vec2 d = p - q;
                    const float dist = glm::length(d);
                    if (dist >= radius) {
                        continue;
                    }
                    if (dist < 1e-5f) { // genau auf der Wand: senkrecht zur Wand hinaus
                        const glm::vec2 ab = w.b - w.a;
                        d = glm::length(ab) > 1e-6f ? glm::normalize(glm::vec2(-ab.y, ab.x)) : glm::vec2(1.0f, 0.0f);
                    } else {
                        d /= dist;
                    }
                    p = q + d * (radius + 1e-3f);
                    moved = true;
                }
            }
        }
        if (!moved) {
            break;
        }
    }
}

bool WalkWorld::headBlocked(glm::vec2 p, float feetY, float maxStep, float bodyHeight) const {
    const int bin = binOf(p);
    if (bin < 0) {
        return false;
    }
    for (uint32_t id : m_floorBins[static_cast<size_t>(bin)]) {
        const Floor& f = m_floors[id];
        float y = 0.0f;
        if (heightOn(f.a, f.b, f.c, p, y) && y > feetY + maxStep && y < feetY + bodyHeight) {
            return true;
        }
    }
    return false;
}

// ===========================================================================
// Spieler
// ===========================================================================

namespace {

glm::vec2 forwardOf(float yaw) { return {-std::cos(yaw), -std::sin(yaw)}; }
glm::vec2 rightOf(float yaw) {
    const glm::vec2 f = forwardOf(yaw);
    return {-f.y, f.x};
}

} // namespace

void FirstPerson::enter(glm::vec2 p, float yaw, const WalkWorld& world) {
    m_active = true;
    m_yaw = yaw;
    m_pitch = 0.0f;
    m_vel = glm::vec2(0.0f);
    m_velY = 0.0f;
    m_grounded = true;
    m_eyeLag = 0.0f;
    m_bob = 0.0f;
    m_bobAmp = 0.0f;
    // freien Platz suchen: Kreise um den Blickpunkt (nicht in Häusern, nicht im Wasser)
    glm::vec2 found = p;
    float foundY = world.groundAt(p, 1e4f, 0.0f);
    bool ok = false;
    for (float r = 0.0f; r <= 30.0f && !ok; r += 0.75f) {
        const int steps = r < 0.1f ? 1 : static_cast<int>(std::ceil(r * 6.2832f / 0.75f));
        for (int k = 0; k < steps && !ok; ++k) {
            const float a = static_cast<float>(k) / static_cast<float>(steps) * 6.2832f;
            const glm::vec2 q = p + glm::vec2(std::cos(a), std::sin(a)) * r;
            // Fußhöhe: Gelände bzw. Grundstücksplatte (nicht auf ein Dach)
            bool water = false;
            const float base = world.groundAt(q, -1e4f, 0.0f); // nur Gelände
            const float y = world.groundAt(q, base + 0.5f, kMaxStep, &water);
            if (water || world.headBlocked(q, y, kMaxStep, kBodyHeight)) {
                continue;
            }
            glm::vec2 pushed = q;
            world.pushOut(pushed, y, kMaxStep, kBodyHeight, kRadius);
            if (glm::distance(pushed, q) > 0.02f) {
                continue;
            }
            found = q;
            foundY = y;
            ok = true;
        }
    }
    m_pos = glm::vec3(found.x, foundY, found.y);
}

void FirstPerson::handleEvent(const SDL_Event& event) {
    if (!m_active) {
        return;
    }
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION: {
        constexpr float kLook = 0.0024f;
        m_yaw += event.motion.xrel * kLook;
        m_pitch = std::clamp(m_pitch - event.motion.yrel * kLook, glm::radians(-85.0f), glm::radians(85.0f));
        break;
    }
    case SDL_EVENT_KEY_DOWN:
        if (event.key.scancode == SDL_SCANCODE_SPACE && !event.key.repeat) {
            m_jumpQueued = true;
        }
        break;
    default:
        break;
    }
}

bool FirstPerson::tryMove(glm::vec2& p, glm::vec2 delta, const WalkWorld& world, const std::vector<Circle>& circles,
                          const std::vector<Box>& boxes) const {
    glm::vec2 np = p + delta;
    const float feet = m_pos.y;
    const float top = feet + kBodyHeight;
    // bewegliche Hindernisse (Leute, Fahrzeuge): hinausschieben
    for (const Circle& c : circles) {
        if (c.y1 <= feet + kMaxStep || c.y0 >= top) {
            continue;
        }
        glm::vec2 d = np - c.p;
        const float dist = glm::length(d);
        const float need = c.r + kRadius;
        if (dist < need) {
            d = dist > 1e-5f ? d / dist : glm::vec2(1.0f, 0.0f);
            np = c.p + d * need;
        }
    }
    for (const Box& b : boxes) {
        if (b.y1 <= feet + kMaxStep || b.y0 >= top) {
            continue;
        }
        const glm::vec2 side(-b.axis.y, b.axis.x);
        const glm::vec2 d = np - b.c;
        const float lx = glm::dot(d, b.axis);
        const float ly = glm::dot(d, side);
        const float hx = b.half.x + kRadius;
        const float hy = b.half.y + kRadius;
        if (std::abs(lx) < hx && std::abs(ly) < hy) {
            // an der nächsten Seite hinaus
            if (hx - std::abs(lx) < hy - std::abs(ly)) {
                np = b.c + b.axis * (lx >= 0.0f ? hx : -hx) + side * ly;
            } else {
                np = b.c + b.axis * lx + side * (ly >= 0.0f ? hy : -hy);
            }
        }
    }
    world.pushOut(np, feet, kMaxStep, kBodyHeight, kRadius);
    bool water = false;
    const float g = world.groundAt(np, feet, kMaxStep, &water);
    if (water) {
        return false; // nicht ins Wasser
    }
    if (g > feet + kMaxStep + 0.01f) {
        return false; // zu steil (Gelände)
    }
    if (world.headBlocked(np, std::max(feet, g), kMaxStep, kBodyHeight)) {
        return false;
    }
    p = np;
    return true;
}

void FirstPerson::update(float dt, const WalkWorld& world, const std::vector<Circle>& circles,
                         const std::vector<Box>& boxes) {
    if (!m_active) {
        return;
    }
    dt = std::min(dt, 0.05f);
    glm::vec2 move(0.0f);
    m_running = false;
    if (m_input) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP]) move.y += 1.0f;
        if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN]) move.y -= 1.0f;
        if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) move.x += 1.0f;
        if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]) move.x -= 1.0f;
        m_running = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    }
    const float speed = m_running ? 5.2f : 1.9f;
    glm::vec2 wish(0.0f);
    if (move != glm::vec2(0.0f)) {
        move = glm::normalize(move);
        wish = (forwardOf(m_yaw) * move.y + rightOf(m_yaw) * move.x) * speed;
    }
    // Beschleunigen: am Boden zügig, in der Luft kaum lenkbar
    const float rate = m_grounded ? 12.0f : 1.5f;
    m_vel += (wish - m_vel) * (1.0f - std::exp(-rate * dt));

    // Waagrecht in kleinen Schritten (nicht durch dünne Wände), an Wänden entlang gleiten
    glm::vec2 p(m_pos.x, m_pos.z);
    const glm::vec2 total = m_vel * dt;
    const int steps = std::max(1, static_cast<int>(std::ceil(glm::length(total) / 0.1f)));
    const glm::vec2 stepD = total / static_cast<float>(steps);
    for (int s = 0; s < steps; ++s) {
        const glm::vec2 before = p;
        if (!tryMove(p, stepD, world, circles, boxes)) {
            const bool xOk = tryMove(p, glm::vec2(stepD.x, 0.0f), world, circles, boxes);
            const bool zOk = tryMove(p, glm::vec2(0.0f, stepD.y), world, circles, boxes);
            if (!xOk) {
                m_vel.x = 0.0f;
            }
            if (!zOk) {
                m_vel.y = 0.0f;
            }
        }
        // Stufe hinauf: Füße gleich mitnehmen, damit der nächste Schritt von oben prüft
        const float g = world.groundAt(p, m_pos.y, kMaxStep);
        if (m_grounded && g > m_pos.y) {
            m_eyeLag -= g - m_pos.y; // Augen kommen weich nach
            m_pos.y = g;
        }
        (void)before;
    }
    // Stehend von Fahrzeugen/Leuten weggeschoben werden (auch ohne eigene Bewegung)
    if (steps == 1 && glm::length(total) < 1e-5f) {
        tryMove(p, glm::vec2(0.0f), world, circles, boxes);
    }
    m_pos.x = p.x;
    m_pos.z = p.y;

    // Senkrecht: Boden, Springen, Fallen
    const float g = world.groundAt(p, m_pos.y, kMaxStep);
    if (m_grounded) {
        if (m_jumpQueued) {
            m_velY = 4.4f;
            m_grounded = false;
        } else if (g >= m_pos.y - 0.55f) {
            if (g < m_pos.y) {
                m_eyeLag += m_pos.y - g; // Stufe hinunter: Augen sinken weich
            }
            m_pos.y = g;
        } else {
            m_grounded = false; // über eine Kante: fallen
            m_velY = 0.0f;
        }
    }
    m_jumpQueued = false;
    if (!m_grounded) {
        m_velY -= 15.0f * dt;
        float ny = m_pos.y + m_velY * dt;
        if (m_velY > 0.0f && world.headBlocked(p, ny, kMaxStep, kBodyHeight)) {
            m_velY = 0.0f; // Kopf stößt an
            ny = m_pos.y;
        }
        const float land = world.groundAt(p, std::max(ny, m_pos.y), kMaxStep);
        if (ny <= land) {
            m_pos.y = land;
            m_velY = 0.0f;
            m_grounded = true;
        } else {
            m_pos.y = ny;
        }
    }
    m_eyeLag *= std::exp(-14.0f * dt);
    // Schritt-Wackeln
    const float hs = glm::length(m_vel);
    if (m_grounded && hs > 0.2f) {
        m_bob += dt * hs * (6.2832f / (m_running ? 2.6f : 1.5f));
    }
    const float wantAmp = m_grounded ? std::min(hs / 5.2f, 1.0f) * 0.045f + (hs > 0.2f ? 0.012f : 0.0f) : 0.0f;
    m_bobAmp += (wantAmp - m_bobAmp) * (1.0f - std::exp(-6.0f * dt));
}

glm::vec3 FirstPerson::forward() const {
    const glm::vec2 f = forwardOf(m_yaw);
    return {std::cos(m_pitch) * f.x, std::sin(m_pitch), std::cos(m_pitch) * f.y};
}

glm::vec3 FirstPerson::eye() const {
    const glm::vec2 r = rightOf(m_yaw);
    const float up = std::abs(std::sin(m_bob)) * m_bobAmp * 1.6f;     // je Schritt einmal hoch
    const float sway = std::sin(m_bob) * m_bobAmp * 0.5f;             // leicht links/rechts
    return m_pos + glm::vec3(r.x * sway, kEyeHeight + m_eyeLag + up - m_bobAmp, r.y * sway);
}

Camera FirstPerson::camera() const {
    Camera cam;
    cam.eye = eye();
    cam.target = cam.eye + forward() * 8.0f;
    cam.fovY = glm::radians(62.0f);
    cam.nearZ = 0.08f;
    cam.farZ = 2500.0f;
    return cam;
}

} // namespace tt
