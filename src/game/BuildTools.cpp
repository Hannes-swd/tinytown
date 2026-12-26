#include "game/BuildTools.h"
#include "game/Districts.h"
#include "game/Budget.h"

#include "city/RoadNetwork.h"
#include "game/Traffic.h"
#include "geometry/Polygon.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>

namespace tt {

namespace {

const glm::vec3 kPreviewRoad(1.00f, 0.84f, 0.45f);
const glm::vec3 kPreviewLot(1.00f, 0.90f, 0.62f);
const glm::vec3 kPreviewLine(0.98f, 0.62f, 0.35f);
const glm::vec3 kBlockedLot(0.95f, 0.45f, 0.42f); // Grundstücks-Vorschau, die so nicht gesetzt werden kann
const glm::vec3 kMarkerFree(1.00f, 0.98f, 0.92f);
const glm::vec3 kMarkerSnapped(0.45f, 0.90f, 0.55f);
const glm::vec3 kMarkerAligned(0.40f, 0.80f, 1.00f);
const glm::vec3 kMarkerPoint(1.00f, 0.78f, 0.40f);
const glm::vec3 kMarkerCurve(0.72f, 0.52f, 1.00f);  // runder Punkt (Kurve)
const glm::vec3 kDemolish(0.95f, 0.32f, 0.30f);

Polyline closed(Polyline line) {
    if (!line.empty()) {
        line.push_back(line.front());
    }
    return line;
}

// Geschlossener Rahmen aus einzelnen Kantenstücken (an den Ecken um die halbe Breite verlängert);
// appendRibbon auf einem geschlossenen Ring würde bei spitzen Ecken die ganze Fläche überdecken
void appendRing(MeshData& mesh, const Polyline& ring, float width, float y, glm::vec3 color) {
    for (size_t i = 0; i + 1 < ring.size(); ++i) {
        const glm::vec2 a = ring[i];
        const glm::vec2 b = ring[i + 1];
        const float len = glm::distance(a, b);
        if (len < 1e-4f) {
            continue;
        }
        const glm::vec2 d = (b - a) / len * (width * 0.5f);
        appendRibbon(mesh, Polyline{a - d, b + d}, width, y, color);
    }
}

// Gestrichelte Linie entlang eines geschlossenen Rings (Striche dash, Lücken gap)
void appendDashedRing(MeshData& mesh, const Polyline& ring, float width, float y, glm::vec3 color, float dash,
                      float gap) {
    bool on = true;    // gerade Strich (sonst Lücke)
    float left = dash; // Rest des aktuellen Strichs bzw. der Lücke
    for (size_t i = 0; i + 1 < ring.size(); ++i) {
        const glm::vec2 a = ring[i];
        const glm::vec2 b = ring[i + 1];
        const float len = glm::distance(a, b);
        if (len < 1e-4f) {
            continue;
        }
        const glm::vec2 dir = (b - a) / len;
        float t = 0.0f;
        // Jeder Durchlauf beendet entweder die Kante oder den Strich/die Lücke -> endet sicher
        for (int guard = 0; guard < 10000 && len - t > 1e-4f; ++guard) {
            const float step = std::min(left, len - t);
            if (on) {
                appendRibbon(mesh, Polyline{a + dir * t, a + dir * (t + step)}, width, y, color);
            }
            t += step;
            left -= step;
            if (left <= 1e-4f) {
                on = !on;
                left = on ? dash : gap;
            }
        }
    }
}

// Vorschau liegt als Markierung auf dem Schnee: Ecken als "drinnen" markieren (+32), dann fällt kein Schnee darauf
MeshData noSnow(MeshData mesh) {
    for (Vertex& v : mesh.vertices) {
        v.material = std::fmod(v.material, 32.0f) + 32.0f;
    }
    return mesh;
}

// Umriss einer Hausform: Außenkanten um margin nach außen versetzt (Stöße zwischen Flügeln entfallen),
// auf Wunsch mit kleinen Pfosten an den Außenecken
void appendShapeOutline(MeshData& mesh, const HouseShape& shape, float margin, float width, float y, glm::vec3 color,
                        bool posts) {
    const std::vector<WingBox> wings = shapeWings(shape);
    auto inside = [&](glm::vec2 p) {
        for (const WingBox& w : wings) {
            if (p.x > w.lo.x && p.x < w.hi.x && p.y > w.lo.y && p.y < w.hi.y) {
                return true;
            }
        }
        return false;
    };
    constexpr float e = 0.05f;
    for (const auto& [a, b] : shapeOutline(shape)) {
        const float len = glm::distance(a, b);
        if (len < 1e-4f) {
            continue;
        }
        const glm::vec2 d = (b - a) / len;
        glm::vec2 n(-d.y, d.x);
        if (inside((a + b) * 0.5f + n * e)) {
            n = -n; // nach außen
        }
        // Ende in Richtung dir: Außenecke, gerade weiter (nächster Flügel) oder Innenecke?
        auto endKind = [&](glm::vec2 p, glm::vec2 dir) {
            if (!inside(p + dir * e - n * e)) {
                return 1; // Außenecke
            }
            return inside(p + dir * e + n * e) ? -1 : 0;
        };
        const int ka = endKind(a, -d);
        const int kb = endKind(b, d);
        auto extension = [&](int kind) { return kind == 0 ? 0.0f : static_cast<float>(kind) * margin + width * 0.5f; };
        const glm::vec2 pa = a + n * margin - d * extension(ka);
        const glm::vec2 pb = b + n * margin + d * extension(kb);
        appendRibbon(mesh, Polyline{shapeWorld(shape, pa), shapeWorld(shape, pb)}, width, y, color);
        if (posts) {
            if (ka == 1) {
                appendBox(mesh, toWorld(shapeWorld(shape, a + n * margin - d * margin), y + 0.54f), glm::vec3(width, 1.2f, width), color);
            }
            if (kb == 1) {
                appendBox(mesh, toWorld(shapeWorld(shape, b + n * margin + d * margin), y + 0.54f), glm::vec3(width, 1.2f, width), color);
            }
        }
    }
}

// Teil eines geformten Hauses (lokales Vieleck) als Ring in der Welt, um margin nach außen versetzt
Polyline pieceRing(const HouseShape& shape, const std::vector<glm::vec2>& poly, float margin) {
    Polyline out;
    for (glm::vec2 p : insetPolygon(poly, -margin)) {
        out.push_back(shapeWorld(shape, p));
    }
    return out;
}

// Farbe des Blocks: blau = anbauen geht, rot = nur wegschneiden geht, grau = geht so nicht
glm::vec3 blockColor(bool addOk, bool cutOk) {
    if (addOk) {
        return glm::vec3(0.32f, 0.64f, 1.0f);
    }
    return cutOk ? glm::vec3(1.0f, 0.42f, 0.34f) : glm::vec3(0.80f, 0.80f, 0.84f);
}

// Ebene Fläche (Welt, z. B. Dachfläche) über ihren Grundriss in Dreiecke zerlegen
void appendFace(MeshData& mesh, const std::vector<glm::vec3>& face, glm::vec3 color) {
    if (face.size() < 3) {
        return;
    }
    Polyline flat;
    glm::vec3 n(0.0f);
    for (size_t i = 0; i < face.size(); ++i) {
        const glm::vec3 a = face[i];
        const glm::vec3 b = face[(i + 1) % face.size()];
        n += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
        flat.emplace_back(a.x, a.z);
    }
    if (glm::length(n) < 1e-6f) {
        return;
    }
    n = glm::normalize(n);
    if (n.y < 0.0f) {
        n = -n;
    }
    const std::vector<uint32_t> tris = triangulatePolygon(flat);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& p : face) {
        mesh.vertices.push_back({p, n, color});
    }
    for (uint32_t i : tris) {
        mesh.indices.push_back(base + i);
    }
}

// Kleinster Abstand zwischen einem Strahl (origin + t * dir, t >= 0) und der Strecke a-b
float raySegmentDistance(glm::vec3 origin, glm::vec3 dir, glm::vec3 a, glm::vec3 b) {
    const glm::vec3 v = b - a;
    const float dd = glm::dot(dir, dir);
    const float vv = glm::dot(v, v);
    if (dd < 1e-9f) {
        return 1e9f;
    }
    float s = 0.0f;
    float t = 0.0f;
    // abwechselnd den nächsten Punkt auf dem Strahl und auf der Strecke suchen (konvergiert schnell)
    for (int i = 0; i < 4; ++i) {
        t = std::max(0.0f, glm::dot(a + v * s - origin, dir) / dd);
        s = vv > 1e-9f ? std::clamp(glm::dot(origin + dir * t - a, v) / vv, 0.0f, 1.0f) : 0.0f;
    }
    t = std::max(0.0f, glm::dot(a + v * s - origin, dir) / dd);
    return glm::distance(origin + dir * t, a + v * s);
}

// Stelle s auf der Achse a + s * u (u Einheitsvektor), die dem Mausstrahl am nächsten liegt
// (nichts, wenn Strahl und Achse fast parallel sind)
std::optional<float> rayAxisParam(glm::vec3 origin, glm::vec3 dir, glm::vec3 a, glm::vec3 u) {
    const glm::vec3 w = a - origin;
    const float b = glm::dot(u, dir);
    const float c = glm::dot(dir, dir);
    const float d = glm::dot(u, w);
    const float e = glm::dot(dir, w);
    const float denom = c - b * b;
    if (denom < 1e-3f * c) {
        return std::nullopt;
    }
    return (b * e - c * d) / denom;
}

// Waagerechter Balken (Pfeilschaft, Bogenstück) von a nach b in Höhe y, Dicke w
void appendBeam(MeshData& mesh, glm::vec2 a, glm::vec2 b, float y, float w, glm::vec3 color) {
    const float len = glm::distance(a, b);
    if (len < 1e-4f) {
        return;
    }
    const glm::vec2 d = (b - a) / len;
    appendOrientedBox(mesh, (a + b) * 0.5f, d, glm::vec2(-d.y, d.x), glm::vec2(len * 0.5f + w * 0.2f, w * 0.5f),
                      y - w * 0.5f, y + w * 0.5f, color);
}

constexpr float kHeadLength = 3.4f; // Pfeilspitze: Länge in Schaftdicken

// Flache dreieckige Pfeilspitze: Grundseite bei base, Spitze in Richtung dir (Einheitsvektor)
void appendHead(MeshData& mesh, glm::vec2 base, glm::vec2 dir, float y, float w, glm::vec3 color) {
    const glm::vec2 n(-dir.y, dir.x);
    const Polyline head{base + n * (w * 1.7f), base + dir * (w * kHeadLength), base - n * (w * 1.7f)};
    appendPolygon(mesh, head, y + w * 0.5f, color);
    appendPolygon(mesh, head, y - w * 0.5f, color);
    appendPolygonWalls(mesh, head, y - w * 0.5f, y + w * 0.5f, color);
}

// Pfeil von from nach to (Spitze bei to), waagerecht oder senkrecht nach oben
void appendArrow(MeshData& mesh, glm::vec3 from, glm::vec3 to, float w, glm::vec3 color) {
    const float headLen = w * kHeadLength;
    if (to.y - from.y > 1e-3f) {
        const float neck = std::max(from.y, to.y - headLen);
        appendBox(mesh, glm::vec3(from.x, (from.y + neck) * 0.5f, from.z), glm::vec3(w, neck - from.y, w), color);
        appendCone(mesh, glm::vec3(to.x, neck, to.z), glm::vec3(w * 3.4f, to.y - neck, w * 3.4f), color, 12);
        return;
    }
    const glm::vec2 a(from.x, from.z);
    const glm::vec2 b(to.x, to.z);
    const float len = glm::distance(a, b);
    if (len < headLen + 1e-3f) {
        return;
    }
    const glm::vec2 d = (b - a) / len;
    appendBeam(mesh, a, b - d * headLen, from.y, w, color);
    appendHead(mesh, b - d * headLen, d, from.y, w, color);
}

glm::vec2 blockMid(const std::array<glm::vec2, 4>& c) {
    return (c[0] + c[1] + c[2] + c[3]) * 0.25f;
}

glm::vec2 unitOr(glm::vec2 v, glm::vec2 fallback) {
    const float len = glm::length(v);
    return len > 1e-4f ? v / len : fallback;
}

const glm::vec3 kGizmoActive(1.0f, 0.93f, 0.35f); // Pfeil/Griff unter der Maus oder aufgenommen

// --- Fenster-Werkzeug: Geometrie in der Wandebene --------------------------------------

// Entlang der Wand (wie im Haus-Builder: x-Richtung einer Fassade)
glm::vec2 wallTangent(glm::vec2 normal) {
    return glm::vec2(normal.y, -normal.x);
}

// Ecken eines Fensters (Welt): unten links, unten rechts, oben rechts, oben links; out = Abstand vor der Wand.
// size: halbe Breite, Unterkante, Oberkante (relativ zu w.y)
std::array<glm::vec3, 4> windowCorners(const FacadeWindow& w, glm::vec3 size, float baseY, float out) {
    const glm::vec2 t = wallTangent(w.normal);
    const glm::vec2 o = w.pos + w.normal * out;
    auto at = [&](float along, float h) {
        const glm::vec2 p = o + t * along;
        return glm::vec3(p.x, baseY + w.y + h, p.y);
    };
    return {at(-size.x, size.y), at(size.x, size.y), at(size.x, size.z), at(-size.x, size.z)};
}

// Maße eines Fensters, wenn es von start aus auf die Größe von now gebracht wird
glm::vec3 scaledSize(const FacadeOpening& start, const FacadeWindow& now) {
    const glm::vec2 s0 = glm::max(start.window.scale, glm::vec2(0.05f));
    return glm::vec3(start.halfWidth / s0.x * now.scale.x, start.bottom / s0.y * now.scale.y,
                     start.top / s0.y * now.scale.y);
}

// Balken mit quadratischem Querschnitt (Breite w) von a nach b, in beliebiger Richtung
void appendBar(MeshData& mesh, glm::vec3 a, glm::vec3 b, float w, glm::vec3 color) {
    const glm::vec3 d = b - a;
    const float len = glm::length(d);
    if (len < 1e-4f) {
        return;
    }
    const glm::vec3 dir = d / len;
    const glm::vec3 u = glm::normalize(glm::cross(dir, std::abs(dir.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
    const glm::vec3 v = glm::cross(dir, u);
    const float h = w * 0.5f;
    const glm::vec3 c[4] = {u * h + v * h, -u * h + v * h, -u * h - v * h, u * h - v * h};
    auto quad = [&](glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3, glm::vec3 n) {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec3& p : {p0, p1, p2, p3}) {
            mesh.vertices.push_back({p, n, color});
        }
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };
    for (int i = 0; i < 4; ++i) {
        const glm::vec3 c0 = c[i];
        const glm::vec3 c1 = c[(i + 1) % 4];
        quad(a + c0, a + c1, b + c1, b + c0, glm::normalize(c0 + c1));
    }
    quad(b + c[0], b + c[1], b + c[2], b + c[3], dir);
    quad(a + c[3], a + c[2], a + c[1], a + c[0], -dir);
}

// Spitze (achtseitige Pyramide) von der Grundfläche bei base bis zur Spitze tip
void appendSpike(MeshData& mesh, glm::vec3 base, glm::vec3 tip, float radius, glm::vec3 color) {
    const glm::vec3 d = tip - base;
    const float len = glm::length(d);
    if (len < 1e-4f) {
        return;
    }
    const glm::vec3 dir = d / len;
    const glm::vec3 u = glm::normalize(glm::cross(dir, std::abs(dir.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
    const glm::vec3 v = glm::cross(dir, u);
    constexpr int kSides = 8;
    for (int i = 0; i < kSides; ++i) {
        const float a0 = 6.2831853f * static_cast<float>(i) / kSides;
        const float a1 = 6.2831853f * static_cast<float>(i + 1) / kSides;
        const glm::vec3 p0 = base + (u * std::cos(a0) + v * std::sin(a0)) * radius;
        const glm::vec3 p1 = base + (u * std::cos(a1) + v * std::sin(a1)) * radius;
        const glm::vec3 n = glm::normalize(glm::cross(p1 - p0, tip - p0));
        const auto k = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({p0, n, color});
        mesh.vertices.push_back({p1, n, color});
        mesh.vertices.push_back({tip, n, color});
        mesh.indices.insert(mesh.indices.end(), {k, k + 1, k + 2});
    }
    const auto cap = static_cast<uint32_t>(mesh.vertices.size());
    for (int i = 0; i < kSides; ++i) {
        const float a = 6.2831853f * static_cast<float>(i) / kSides;
        mesh.vertices.push_back({base + (u * std::cos(a) + v * std::sin(a)) * radius, -dir, color});
    }
    for (uint32_t i = 1; i + 1 < kSides; ++i) {
        mesh.indices.insert(mesh.indices.end(), {cap, cap + i + 1, cap + i});
    }
}

// Pfeil in beliebiger Richtung: Schaft und Spitze
void appendArrow3(MeshData& mesh, glm::vec3 from, glm::vec3 to, float w, glm::vec3 color) {
    const float len = glm::length(to - from);
    if (len < 1e-3f) {
        return;
    }
    const glm::vec3 dir = (to - from) / len;
    const float head = std::min(len * 0.45f, w * 3.6f);
    appendBar(mesh, from, to - dir * head, w, color);
    appendSpike(mesh, to - dir * head, to, w * 1.8f, color);
}

// Flaches Viereck mit Normale n (Ecken der Reihe nach)
void appendQuad3(MeshData& mesh, const std::array<glm::vec3, 4>& c, glm::vec3 n, glm::vec3 color) {
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& p : c) {
        mesh.vertices.push_back({p, n, color});
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

// Rahmen um ein Rechteck (Ecken der Reihe nach)
void appendFrame(MeshData& mesh, const std::array<glm::vec3, 4>& c, float w, glm::vec3 color) {
    for (size_t i = 0; i < 4; ++i) {
        const glm::vec3 a = c[i];
        const glm::vec3 b = c[(i + 1) % 4];
        const glm::vec3 d = glm::length(b - a) > 1e-4f ? glm::normalize(b - a) * (w * 0.5f) : glm::vec3(0.0f);
        appendBar(mesh, a - d, b + d, w, color);
    }
}

// Mausstrahl auf einer senkrechten Ebene (Punkt p0, Normale n waagerecht). frontOnly: nur von vorne
std::optional<glm::vec3> rayPlane(glm::vec3 origin, glm::vec3 dir, glm::vec3 p0, glm::vec3 n, bool frontOnly,
                                  float* tOut = nullptr) {
    const float dn = glm::dot(dir, n);
    if (std::abs(dn) < 1e-5f || (frontOnly && dn >= 0.0f)) {
        return std::nullopt;
    }
    const float t = glm::dot(p0 - origin, n) / dn;
    if (t <= 0.0f) {
        return std::nullopt;
    }
    if (tOut != nullptr) {
        *tOut = t;
    }
    return origin + dir * t;
}

} // namespace

BuildTools::BuildTools(RoadNetwork& roads, LotCollection& lots, NatureCollection& nature)
    : m_roads(roads), m_lots(lots), m_nature(nature) {}

void BuildTools::plantAt(glm::vec2 p) {
    auto rnd = [&](uint32_t k) {
        uint32_t x = (m_plantCounter * 2654435761u) ^ (k * 2246822519u);
        x ^= x >> 15;
        x *= 0x2c1b3c6dU;
        x ^= x >> 12;
        return static_cast<float>(x & 0xFFFF) / 65535.0f;
    };
    ++m_plantCounter;
    NatureItem item;
    item.piece = m_naturePiece;
    item.position = p;
    item.height = m_lots.lotAt(p) != 0 ? m_lots.surfaceAt(p).value_or(LotCollection::kLotHeight) + 0.02f
                                     : (m_terrain ? m_terrain->heightAt(p) : 0.0f);
    item.yaw = rnd(1) * 6.2831853f;
    item.scale = 0.8f + 0.45f * rnd(2);
    item.palette = pickNaturePalette(static_cast<uint32_t>(rnd(3) * 1000.0f));
    if (item.piece == "street_lamp") { // Laternen: immer gleich groß, aufrecht
        item.scale = 1.0f;
        item.palette = 0;
    }
    if (!afford(naturePrice(item.piece))) {
        return; // nicht genug Geld
    }
    m_nature.add(item);
    m_lastPaint = p;
}

// Punkte-Flags beim Zeichnen (sharp = eckig) -> Kurven-Ecken eines Grundstücks
static std::vector<bool> curvedCorners(const std::vector<bool>& sharp) {
    std::vector<bool> out(sharp.size());
    for (size_t i = 0; i < sharp.size(); ++i) {
        out[i] = !sharp[i];
    }
    return out;
}

bool BuildTools::nextCurved() const {
    const bool ctrl = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
    return m_curveMode != ctrl;
}

void BuildTools::setTool(Tool tool) {
    m_moneyProblem.clear();
    cancel();
    clearTrafficSelection();
    m_tool = tool;
    m_civic = CivicType::None;
    m_wing.reset();
    discardBlock();
    clearWindow();
}

void BuildTools::setSelected(std::optional<HouseRef> ref) {
    if (m_selected != ref) {
        discardBlock();
        m_shapeProblem.clear();
        m_wing.reset();
        clearWindow();
    }
    m_selected = ref;
}

std::optional<size_t> BuildTools::selectedWing() const {
    if (!m_selected || !m_wing) {
        return std::nullopt;
    }
    const HouseShape* shape = m_lots.shapeOf(m_selected->lot, m_selected->house);
    if (shape == nullptr || pieceCount(*shape) < 2 || *m_wing >= pieceCount(*shape)) {
        return std::nullopt;
    }
    return m_wing;
}

void BuildTools::selectWingAt(glm::vec2 world) {
    m_wing.reset();
    if (!m_selected) {
        return;
    }
    if (const HouseShape* shape = m_lots.shapeOf(m_selected->lot, m_selected->house)) {
        const int w = wingAt(*shape, shapeLocal(*shape, world));
        if (w >= 0) {
            m_wing = static_cast<size_t>(w);
        }
    }
}

void BuildTools::cancel() {
    m_points.clear();
    m_districtDrag.reset();
    m_sharp.clear();
    m_drag.reset();
    m_pointGrab.reset();
    m_roadGrab.reset();
    m_grabDragging = false;
    m_roadPlan = {};
    m_lineDepot = 0;
}

// ===========================================================================
// Einrasten
// ===========================================================================

BuildTools::SnapResult BuildTools::snap(glm::vec2 p) const {
    const float r = m_snapRadius;

    if (m_tool == Tool::Road) {
        const RoadNetwork::Snap s = m_roads.snapToRoad(p, r, isCarRoad(m_roadType) ? 0 : 1);
        if (s.valid) {
            return {s.point, s.isNode ? SnapKind::Node : SnapKind::Road};
        }
        // Bündig an Grundstücken entlang (Straßenrand = Grundstückskante)
        if (auto align = m_lots.snapRoadAlong(p, r, roadBuildWidth() * 0.5f)) {
            return {align->point, align->corner ? SnapKind::AlignCorner : SnapKind::AlignEdge};
        }
        return {p, SnapKind::None};
    }

    if (m_tool == Tool::District) {
        if (m_points.size() >= 3 && glm::distance(p, m_points.front()) <= r) {
            return {m_points.front(), SnapKind::Start};
        }
        return {p, SnapKind::None};
    }
    if (m_tool == Tool::Lot) {
        if (m_points.size() >= 3 && glm::distance(p, m_points.front()) <= r) {
            return {m_points.front(), SnapKind::Start};
        }
        if (auto c = m_lots.snapToCorner(p, r, m_drag)) {
            return {*c, SnapKind::LotCorner};
        }
        // Ecken der Fahrbahn (Kreuzungsecken, Straßenenden)
        float best = r;
        std::optional<glm::vec2> corner;
        for (glm::vec2 c : m_roads.corners()) {
            const float d = glm::distance(c, p);
            if (d <= best) {
                best = d;
                corner = c;
            }
        }
        if (corner) {
            return {*corner, SnapKind::RoadCorner};
        }
        // Straßenränder (auch in Kurven)
        best = r;
        std::optional<glm::vec2> edgePoint;
        for (const RoadNetwork::Boundary& boundary : m_roads.boundaries()) {
            const ClosestPoint cp = closestPointOnPolyline(boundary.line, p);
            if (cp.distance <= best) {
                best = cp.distance;
                edgePoint = cp.point;
            }
        }
        if (edgePoint) {
            return {*edgePoint, SnapKind::RoadEdge};
        }
        const std::optional<uint32_t> excludeLot = m_drag ? std::optional<uint32_t>(m_drag->lot) : std::nullopt;
        if (auto e = m_lots.snapToEdge(p, r, excludeLot)) {
            return {*e, SnapKind::LotEdge};
        }
    }
    return {p, SnapKind::None};
}

void BuildTools::setRay(std::optional<glm::vec3> origin, glm::vec3 dir) {
    if ((m_block && m_block->debug) || m_windowDebug || m_decoDebug || m_roofDebug) {
        return; // Screenshot-Test: Block, Fenster bzw. Deko bleiben, wie sie sind
    }
    m_rayOrigin = origin;
    m_rayDir = dir;
    m_hovered.reset();
    m_hoveredPiece = -1;
    if (m_tool == Tool::None && origin) {
        if (auto hit = m_lots.pickHouse(*origin, dir)) {
            m_hovered = HouseRef{hit->lot, hit->house};
            m_hoveredPiece = hit->piece; // geformte Häuser: eine Hitbox je Teil
        }
    }

    // Formen: Mauspunkt auf der Bodenebene des ausgewählten Hauses (auch wenn die Maus über dem Haus steht)
    m_shapeCursor.reset();
    if (m_tool == Tool::None && m_selected && origin && dir.y < -1e-4f) {
        if (const std::optional<glm::vec2> h = selectedHeights()) {
            const float t = (h->x - origin->y) / dir.y;
            if (t > 0.0f) {
                const glm::vec3 p = *origin + dir * t;
                m_shapeCursor = glm::vec2(p.x, p.z);
            }
        }
    }
    if (m_houseMode == HouseMode::Windows && m_tool == Tool::None && m_selected) {
        if (m_windowDrag) {
            moveWindowGrab();
        } else {
            updateWindowHover();
        }
    }
    if (m_houseMode == HouseMode::Deco && m_tool == Tool::None && m_selected) {
        updateDecoHover();
        // Pinsel/Radierer bei gehaltener Taste: ein neuer Tupfer, sobald die Maus ein Stück weiter ist
        if (m_decoStroke && m_decoHit &&
            (!m_lastDab || m_lastDab->wall != m_decoHit->wall ||
             glm::distance(glm::vec2(m_lastDab->along, m_lastDab->y), glm::vec2(m_decoHit->along, m_decoHit->y)) >
                 m_decoBrush * 0.45f)) {
            decoDab(*m_decoHit);
            m_lastDab = m_decoHit;
        }
    }
    if (m_houseMode == HouseMode::Roof && m_tool == Tool::None && m_selected) {
        updateRoofHover();
    }
    flushDeco(false); // Gemaltes und wachsender Efeu nach und nach ins Haus
    if (!m_block) {
        return;
    }
    if (m_block->grab >= 0) {
        moveGrabbed();
    } else {
        m_blockHover = blockHandleAt();
    }
}

std::optional<glm::vec2> BuildTools::selectedHeights() const {
    if (!m_selected) {
        return std::nullopt;
    }
    std::optional<glm::vec2> out;
    for (const LotCollection::HouseHit& h : m_lots.houseHits()) {
        if (h.lot == m_selected->lot && h.house == m_selected->house) {
            out = out ? glm::vec2(std::min(out->x, h.baseY), std::max(out->y, h.topY)) : glm::vec2(h.baseY, h.topY);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Block: vier Ecken, einzeln anklicken (aufnehmen) und wieder anklicken (ablegen)
// ---------------------------------------------------------------------------
void BuildTools::refreshBlock() {
    m_blockAdd = {};
    m_blockCut = {};
    m_blockMass.reset();
    if (!m_block || !m_selected) {
        return;
    }
    m_blockAdd = m_lots.previewBlock(m_selected->lot, m_selected->house, m_block->corners, m_block->floors, false);
    m_blockCut = m_lots.previewBlock(m_selected->lot, m_selected->house, m_block->corners, m_block->floors, true);
    m_blockMass = m_lots.blockMassing(m_selected->lot, m_selected->house, m_block->corners, m_block->floors);
}

void BuildTools::spawnBlock() {
    if (!m_selected || !m_lots.canReshape(m_selected->lot, m_selected->house)) {
        return;
    }
    const std::optional<HouseShape> shape = m_lots.currentShape(m_selected->lot, m_selected->house);
    const std::optional<LotLayout::House> house = m_lots.houseAt(m_selected->lot, m_selected->house);
    if (!shape || !house) {
        return;
    }
    // Grenzen des Grundrisses (lokale Meter)
    glm::vec2 lo(1e9f);
    glm::vec2 hi(-1e9f);
    for (size_t k = 0; k < pieceCount(*shape); ++k) {
        for (const std::vector<glm::vec2>& poly : piecePolygons(*shape, k)) {
            for (glm::vec2 p : poly) {
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
        }
    }
    if (lo.x > hi.x) {
        return;
    }
    const glm::vec2 mid = (lo + hi) * 0.5f;
    // Seiten nach der Kamera sortiert: die zugewandte zuerst
    glm::vec2 cam(0.0f, -1.0f);
    if (m_rayOrigin) {
        const glm::vec2 c = shapeLocal(*shape, glm::vec2(m_rayOrigin->x, m_rayOrigin->z)) - mid;
        if (glm::length(c) > 1e-3f) {
            cam = glm::normalize(c);
        }
    }
    std::array<glm::vec2, 4> sides{glm::vec2(0.0f, -1.0f), glm::vec2(0.0f, 1.0f), glm::vec2(-1.0f, 0.0f),
                                   glm::vec2(1.0f, 0.0f)};
    std::sort(sides.begin(), sides.end(), [&](glm::vec2 a, glm::vec2 b) { return glm::dot(a, cam) > glm::dot(b, cam); });
    constexpr float kHalf = 2.0f;   // 4 x 4 m
    constexpr float kOverlap = 1.0f; // 1 m ins Haus hinein, damit er gleich anliegt
    std::optional<std::array<glm::vec2, 4>> pick;
    for (glm::vec2 s : sides) {
        glm::vec2 c = mid;
        if (s.y != 0.0f) {
            c.y = s.y < 0.0f ? lo.y - kHalf + kOverlap : hi.y + kHalf - kOverlap;
        } else {
            c.x = s.x < 0.0f ? lo.x - kHalf + kOverlap : hi.x + kHalf - kOverlap;
        }
        const std::array<glm::vec2, 4> q{shapeWorld(*shape, c + glm::vec2(-kHalf, -kHalf)),
                                         shapeWorld(*shape, c + glm::vec2(kHalf, -kHalf)),
                                         shapeWorld(*shape, c + glm::vec2(kHalf, kHalf)),
                                         shapeWorld(*shape, c + glm::vec2(-kHalf, kHalf))};
        if (!pick) {
            pick = q;
        }
        if (m_lots.previewBlock(m_selected->lot, m_selected->house, q, house->floors, false).ok) {
            pick = q; // erste Seite, an der Anbauen gleich geht
            break;
        }
    }
    BlockEdit b;
    b.corners = *pick;
    b.before = b.corners;
    b.floors = house->floors;
    m_block = b;
    m_blockHover = -1;
    m_wing.reset();
    m_shapeProblem.clear();
    refreshBlock();
}

void BuildTools::discardBlock() {
    m_block.reset();
    m_blockHover = -1;
    m_blockAdd = {};
    m_blockCut = {};
    m_blockMass.reset();
}

void BuildTools::setBlockFloors(int floors) {
    if (!m_block || !m_selected) {
        return;
    }
    m_block->floors = std::clamp(floors, 1, m_lots.maxWingFloors(m_selected->lot, m_selected->house));
    refreshBlock();
}

bool BuildTools::applyBlock(bool cut) {
    if (!m_block || !m_selected) {
        return false;
    }
    if (m_block->grab >= 0) {
        m_block->grab = -1; // aufgenommene Ecke bleibt, wo sie gerade ist
    }
    const ShapeEdit r = m_lots.applyBlock(m_selected->lot, m_selected->house, m_block->corners, m_block->floors, cut);
    if (!r.ok) {
        m_shapeProblem = r.problem;
        refreshBlock();
        return false;
    }
    discardBlock();
    m_shapeProblem.clear();
    m_wing.reset();
    return true;
}

void BuildTools::debugBlock(const std::array<glm::vec2, 4>& corners, int floors, int sel, int hover) {
    if (!m_selected) {
        return;
    }
    m_tool = Tool::None;
    BlockEdit b;
    b.corners = corners;
    b.before = corners;
    b.floors = floors;
    b.beforeFloors = floors;
    b.sel = std::clamp(sel, 0, 4);
    b.debug = true;
    m_block = b;
    m_blockHover = hover;
    refreshBlock();
}

float BuildTools::gizmoScale() const {
    return std::clamp(m_snapRadius / 1.5f, 1.0f, 3.0f); // von weitem größer
}

std::optional<glm::vec2> BuildTools::cursorAt(float y) const {
    if (!m_rayOrigin || std::abs(m_rayDir.y) < 1e-4f) {
        return std::nullopt;
    }
    const float t = (y - m_rayOrigin->y) / m_rayDir.y;
    if (t <= 0.0f) {
        return std::nullopt;
    }
    const glm::vec3 p = *m_rayOrigin + m_rayDir * t;
    return glm::vec2(p.x, p.z);
}

// Pfeile an der Auswahl: an einer Ecke entlang ihrer beiden Kanten nach außen, am ganzen Block entlang
// seiner Kanten ab der Mitte; dazu einer nach oben und (nur ganzer Block) zwei Bögen zum Drehen
std::vector<BuildTools::Gizmo> BuildTools::blockGizmos() const {
    std::vector<Gizmo> out;
    if (!m_block) {
        return out;
    }
    const BlockEdit& b = *m_block;
    const std::array<glm::vec2, 4>& c = b.corners;
    const float s = gizmoScale();
    const float y = blockHeights().y + 0.4f;
    const glm::vec2 mid = blockMid(c);
    glm::vec2 o = mid;
    glm::vec2 dA = unitOr(c[1] - c[0], glm::vec2(1.0f, 0.0f));
    glm::vec2 dB = unitOr(c[3] - c[0], glm::vec2(0.0f, 1.0f));
    if (b.sel >= 0 && b.sel < 4) {
        const auto i = static_cast<size_t>(b.sel);
        o = c[i];
        dA = unitOr(c[i] - c[(i + 1) % 4], glm::vec2(1.0f, 0.0f));
        dB = unitOr(c[i] - c[(i + 3) % 4], glm::vec2(0.0f, 1.0f));
    }
    out.push_back({kArrowA, {toWorld(o + dA * (0.5f * s), y), toWorld(o + dA * (2.8f * s), y)}, dA,
                   glm::vec3(0.95f, 0.33f, 0.28f)});
    out.push_back({kArrowB, {toWorld(o + dB * (0.5f * s), y), toWorld(o + dB * (2.8f * s), y)}, dB,
                   glm::vec3(0.32f, 0.82f, 0.36f)});
    out.push_back({kArrowUp, {toWorld(o, y + 0.5f * s), toWorld(o, y + 2.7f * s)}, glm::vec2(0.0f),
                   glm::vec3(0.30f, 0.56f, 1.0f)});
    if (b.sel == 4) {
        float r = 0.0f;
        for (glm::vec2 p : c) {
            r = std::max(r, glm::distance(p, mid));
        }
        r += 0.9f * s;
        constexpr float kPi = 3.14159265f;
        const float base = std::atan2(dA.y, dA.x);
        for (float centre : {base + kPi * 0.25f, base + kPi * 1.25f}) {
            Gizmo g;
            g.id = kRotate;
            g.color = glm::vec3(0.78f, 0.48f, 1.0f);
            for (int k = 0; k <= 10; ++k) {
                const float a = centre + (-25.0f + 5.0f * static_cast<float>(k)) * kPi / 180.0f;
                g.path.push_back(toWorld(mid + glm::vec2(std::cos(a), std::sin(a)) * r, y));
            }
            out.push_back(std::move(g));
        }
    }
    return out;
}

void BuildTools::startGrab(int handle) {
    if (!m_block || !m_selected || !m_rayOrigin) {
        return;
    }
    BlockEdit& b = *m_block;
    b.before = b.corners;
    b.beforeFloors = b.floors;
    b.grabPixel = m_leftDownPos;
    const glm::vec2 h = blockHeights();
    if (handle >= 0 && handle <= 4) {
        // frei verschieben, gemessen auf der Bodenebene des Hauses
        if (!m_shapeCursor) {
            return;
        }
        b.grabY = h.x;
        b.grabStart = *m_shapeCursor;
        b.grab = handle;
        return;
    }
    const float y = h.y + 0.4f;
    const glm::vec2 anchor = b.sel >= 0 && b.sel < 4 ? b.corners[static_cast<size_t>(b.sel)] : blockMid(b.corners);
    if (handle == kRotate) {
        const std::optional<glm::vec2> p = cursorAt(y);
        if (!p) {
            return;
        }
        const glm::vec2 v = *p - blockMid(b.corners);
        b.grabY = y;
        b.grabStart = *p;
        b.grabValue = std::atan2(v.y, v.x);
        b.grab = handle;
        return;
    }
    glm::vec3 axis(0.0f, 1.0f, 0.0f);
    if (handle == kArrowA || handle == kArrowB) {
        for (const Gizmo& g : blockGizmos()) {
            if (g.id == handle) {
                b.grabDir = g.dir;
            }
        }
        axis = glm::vec3(b.grabDir.x, 0.0f, b.grabDir.y);
    } else if (handle == kArrowUp) {
        // Höhe eines Geschosses aus der Vorschau (sonst 3 m)
        b.grabStep = 3.0f;
        if (m_blockMass && b.floors > 0 && m_blockMass->wallTop > m_blockMass->baseY + 1.0f) {
            b.grabStep = (m_blockMass->wallTop - m_blockMass->baseY) / static_cast<float>(b.floors);
        }
    } else {
        return;
    }
    const std::optional<float> s = rayAxisParam(*m_rayOrigin, m_rayDir, toWorld(anchor, y), axis);
    if (!s) {
        return;
    }
    b.grabStart = anchor;
    b.grabY = y;
    b.grabValue = *s;
    b.grab = handle;
}

void BuildTools::restoreGrab() {
    if (!m_block || m_block->grab < 0) {
        return;
    }
    m_block->corners = m_block->before;
    m_block->floors = m_block->beforeFloors;
    m_block->grab = -1;
    refreshBlock();
    m_blockHover = blockHandleAt();
}

// ---------------------------------------------------------------------------
// Fenster: anklicken = auswählen; Pfeile, Größen-Griff, nochmal anklicken = frei; Hinzufügen per Klick auf die Wand
// ---------------------------------------------------------------------------
void BuildTools::setHouseMode(HouseMode mode) {
    if (mode == m_houseMode) {
        return;
    }
    discardBlock();
    m_wing.reset();
    m_shapeProblem.clear();
    clearWindow();
    m_houseMode = mode;
}

void BuildTools::clearWindow() {
    endDecoStroke(); // Gemaltes noch ins Haus, bevor Auswahl oder Werkzeug wechseln
    m_decoHit.reset();
    m_decoGhost.reset();
    m_windowSel.reset();
    m_windowHover = -1;
    m_windowHandle = -1;
    m_addKind.reset();
    m_addGhost.reset();
    m_windowDrag.reset();
    m_windowProblem.clear();
    m_roofSel.reset();
    m_roofHover = -1;
    m_roofMoving = false;
    m_roofAdd.reset();
    m_roofGhost.reset();
    m_roofProblem.clear();
}

const FacadeReport* BuildTools::facadeReport() const {
    if (!m_selected || !m_lots.canEditFacade(m_selected->lot, m_selected->house)) {
        return nullptr;
    }
    return m_lots.facadeOf(m_selected->lot, m_selected->house);
}

std::optional<size_t> BuildTools::resolveWindow() const {
    const FacadeReport* r = facadeReport();
    if (r == nullptr || !m_windowSel) {
        return std::nullopt;
    }
    for (size_t i = 0; i < r->openings.size(); ++i) {
        const FacadeOpening& o = r->openings[i];
        if (m_windowSel->edited >= 0) {
            if (o.edited == m_windowSel->edited) {
                return i;
            }
            continue;
        }
        const FacadeWindow& at = m_windowSel->at;
        if (o.edited < 0 && sameWall(o.window.pos, o.window.normal, at.pos, at.normal) &&
            glm::distance(o.window.pos, at.pos) < 0.05f && std::abs(o.window.y - at.y) < 0.05f) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<FacadeOpening> BuildTools::selectedWindow() const {
    const FacadeReport* r = facadeReport();
    const std::optional<size_t> i = resolveWindow();
    if (r == nullptr || !i) {
        return std::nullopt;
    }
    return r->openings[*i];
}

// Pfeile am ausgewählten Fenster (beim Ziehen am Fenster, wie es gerade wird): rot zur Seite (ab der rechten Kante),
// blau nach oben (ab der Oberkante), grüner Würfel an der Ecke oben = Größe
std::vector<BuildTools::Gizmo> BuildTools::windowGizmos() const {
    std::vector<Gizmo> out;
    const FacadeReport* r = facadeReport();
    if (r == nullptr) {
        return out;
    }
    FacadeWindow w;
    glm::vec3 size(0.0f);
    if (m_windowDrag) {
        w = m_windowDrag->now;
        size = scaledSize(m_windowDrag->start, w);
    } else if (const std::optional<FacadeOpening> o = selectedWindow()) {
        w = o->window;
        size = glm::vec3(o->halfWidth, o->bottom, o->top);
    } else {
        return out;
    }
    const float s = gizmoScale() * 0.7f;
    const glm::vec2 t = wallTangent(w.normal);
    const glm::vec3 t3(t.x, 0.0f, t.y);
    const glm::vec3 n3(w.normal.x, 0.0f, w.normal.y);
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::vec3 front = glm::vec3(w.pos.x, r->baseY + w.y, w.pos.y) + n3 * 0.3f;
    const glm::vec3 side = front + t3 * size.x + up * ((size.y + size.z) * 0.5f);
    const glm::vec3 top = front + up * size.z;
    out.push_back({kWinSide, {side + t3 * (0.25f * s), side + t3 * (1.6f * s)}, t, glm::vec3(0.95f, 0.33f, 0.28f)});
    out.push_back({kWinUp, {top + up * (0.25f * s), top + up * (1.6f * s)}, glm::vec2(0.0f), glm::vec3(0.30f, 0.56f, 1.0f)});
    const glm::vec3 corner = front + t3 * size.x + up * size.z;
    out.push_back({kWinSize, {corner, corner}, glm::vec2(0.0f), glm::vec3(0.32f, 0.82f, 0.36f)});
    return out;
}

int BuildTools::windowHandleAt() const {
    if (!m_rayOrigin) {
        return -1;
    }
    const float rg = std::clamp(m_snapRadius * 0.3f, 0.3f, 1.2f);
    int best = -1;
    float bestD = 1e9f;
    for (const Gizmo& g : windowGizmos()) {
        const float r = g.id == kWinSize ? rg * 1.2f : rg;
        for (size_t k = 0; k + 1 < g.path.size(); ++k) {
            const float d = raySegmentDistance(*m_rayOrigin, m_rayDir, g.path[k], g.path[k + 1]);
            if (d < r && d < bestD) {
                bestD = d;
                best = g.id;
            }
        }
    }
    return best;
}

void BuildTools::snapWindow(FacadeWindow& w, const FacadeOpening* skip, bool along, bool height) const {
    const FacadeReport* r = facadeReport();
    if (r == nullptr) {
        return;
    }
    const glm::vec2 t = wallTangent(w.normal);
    float bestA = 0.15f;
    float bestH = 0.12f;
    std::optional<glm::vec2> shift;
    std::optional<float> y;
    for (const FacadeOpening& o : r->openings) {
        if (skip != nullptr && o.edited == skip->edited &&
            (o.edited >= 0 || (glm::distance(o.window.pos, skip->window.pos) < 0.05f &&
                               std::abs(o.window.y - skip->window.y) < 0.05f))) {
            continue; // das Fenster selbst
        }
        if (height && o.window.kind != OpeningKind::Door && w.kind != OpeningKind::Door &&
            std::abs(o.window.y - w.y) < bestH) {
            bestH = std::abs(o.window.y - w.y);
            y = o.window.y; // gleiche Höhe wie andere Fenster
        }
        if (along && sameWall(o.window.pos, o.window.normal, w.pos, w.normal)) {
            const float da = glm::dot(o.window.pos - w.pos, t);
            if (std::abs(da) < bestA) {
                bestA = std::abs(da);
                shift = t * da; // genau über/unter einem anderen Fenster
            }
        }
    }
    if (y) {
        w.y = *y;
    }
    if (shift) {
        w.pos += *shift;
    }
}

void BuildTools::updateWindowHover() {
    m_windowHover = -1;
    m_windowHandle = -1;
    m_addGhost.reset();
    const FacadeReport* r = facadeReport();
    if (r == nullptr || !m_rayOrigin) {
        return;
    }
    if (!m_addKind) {
        m_windowHandle = windowHandleAt();
        if (m_windowHandle >= 0) {
            return;
        }
    }
    // Nächste Wand unter der Maus (nur von außen gesehen)
    float wallT = 1e9f;
    const FacadeWall* wall = nullptr;
    glm::vec3 wallHit(0.0f);
    for (const FacadeWall& w : r->walls) {
        const glm::vec2 d = w.b - w.a;
        const float len = glm::length(d);
        float t = 0.0f;
        const std::optional<glm::vec3> p = len < 0.5f ? std::nullopt
                                                      : rayPlane(*m_rayOrigin, m_rayDir, glm::vec3(w.a.x, r->baseY, w.a.y),
                                                                 glm::vec3(w.normal.x, 0.0f, w.normal.y), true, &t);
        if (!p || t >= wallT) {
            continue;
        }
        const float along = glm::dot(glm::vec2(p->x, p->z) - w.a, d / len);
        const float h = p->y - r->baseY;
        if (along < 0.0f || along > len || h < 0.0f || h > w.top) {
            continue;
        }
        wallT = t;
        wall = &w;
        wallHit = *p;
    }
    // Fenster unter der Maus (knapp vor der Wand)
    float winT = 1e9f;
    for (size_t i = 0; i < r->openings.size(); ++i) {
        const FacadeOpening& o = r->openings[i];
        const glm::vec3 n3(o.window.normal.x, 0.0f, o.window.normal.y);
        float t = 0.0f;
        const std::optional<glm::vec3> p =
            rayPlane(*m_rayOrigin, m_rayDir, glm::vec3(o.window.pos.x, r->baseY, o.window.pos.y) + n3 * 0.08f, n3, true, &t);
        if (!p || t >= winT) {
            continue;
        }
        const float along = glm::dot(glm::vec2(p->x, p->z) - o.window.pos, wallTangent(o.window.normal));
        const float h = p->y - r->baseY - o.window.y;
        if (std::abs(along) > o.halfWidth + 0.08f || h < o.bottom - 0.08f || h > o.top + 0.08f) {
            continue;
        }
        winT = t;
        m_windowHover = static_cast<int>(i);
    }
    if (m_windowHover >= 0 && winT > wallT + 0.3f) {
        m_windowHover = -1; // liegt hinter einer anderen Wand des Hauses
    }
    if (!m_addKind || wall == nullptr) {
        return;
    }
    // Neues Fenster: Mitte an der Maus, ganz auf der Wand
    FacadeWindow w;
    w.normal = wall->normal;
    w.kind = *m_addKind;
    const glm::vec2 d = wall->b - wall->a;
    const float len = glm::length(d);
    const glm::vec2 dir = d / len;
    const float half = m_addSize.x;
    float along = glm::dot(glm::vec2(wallHit.x, wallHit.z) - wall->a, dir);
    along = len < 2.0f * half + 0.1f ? len * 0.5f : std::clamp(along, half + 0.05f, len - half - 0.05f);
    w.pos = wall->a + dir * along;
    if (w.kind == OpeningKind::Door) {
        w.y = 0.0f;
    } else {
        const float h = wallHit.y - r->baseY;
        w.y = std::clamp(h - (m_addSize.y + m_addSize.z) * 0.5f, 0.1f, std::max(0.1f, wall->top - m_addSize.z - 0.15f));
    }
    snapWindow(w, nullptr, true, w.kind != OpeningKind::Door);
    m_addGhost = w;
}

void BuildTools::startWindowGrab(int handle) {
    const FacadeReport* r = facadeReport();
    const std::optional<FacadeOpening> o = selectedWindow();
    if (r == nullptr || !o || !m_rayOrigin) {
        return;
    }
    WindowDrag d;
    d.handle = handle;
    d.start = *o;
    d.now = o->window;
    d.pixel = m_leftDownPos;
    // Wand, auf der das Fenster sitzt
    for (const FacadeWall& w : r->walls) {
        const glm::vec2 dd = w.b - w.a;
        const float len = glm::length(dd);
        if (len < 0.1f || !sameWall(w.a, w.normal, o->window.pos, o->window.normal)) {
            continue;
        }
        const float along = glm::dot(o->window.pos - w.a, dd / len);
        if (along < -0.01f || along > len + 0.01f) {
            continue;
        }
        d.wallA = w.a;
        d.wallDir = dd / len;
        d.wallLen = len;
        d.wallTop = w.top;
        break;
    }
    const glm::vec2 t = wallTangent(o->window.normal);
    const glm::vec3 t3(t.x, 0.0f, t.y);
    const glm::vec3 n3(o->window.normal.x, 0.0f, o->window.normal.y);
    const glm::vec3 anchor(o->window.pos.x, r->baseY + o->window.y + (o->bottom + o->top) * 0.5f, o->window.pos.y);
    if (handle == kWinSide || handle == kWinUp) {
        const std::optional<float> s = rayAxisParam(*m_rayOrigin, m_rayDir, anchor + n3 * 0.3f,
                                                    handle == kWinSide ? t3 : glm::vec3(0.0f, 1.0f, 0.0f));
        if (!s) {
            return;
        }
        d.value0 = *s;
    } else {
        const std::optional<glm::vec3> p = rayPlane(*m_rayOrigin, m_rayDir, anchor, n3, false);
        if (!p) {
            return;
        }
        d.plane0 = glm::vec2(glm::dot(glm::vec2(p->x, p->z) - o->window.pos, t), p->y - r->baseY);
    }
    m_windowDrag = d;
    m_windowProblem.clear();
}

void BuildTools::moveWindowGrab() {
    const FacadeReport* r = facadeReport();
    if (!m_windowDrag || r == nullptr || !m_rayOrigin) {
        return;
    }
    WindowDrag& d = *m_windowDrag;
    const FacadeWindow& s0 = d.start.window;
    const glm::vec2 t = wallTangent(s0.normal);
    const glm::vec3 t3(t.x, 0.0f, t.y);
    const glm::vec3 n3(s0.normal.x, 0.0f, s0.normal.y);
    const glm::vec3 anchor(s0.pos.x, r->baseY + s0.y + (d.start.bottom + d.start.top) * 0.5f, s0.pos.y);
    FacadeWindow w = s0;
    std::optional<glm::vec2> delta; // entlang, Höhe
    if (d.handle == kWinSide || d.handle == kWinUp) {
        const std::optional<float> s = rayAxisParam(*m_rayOrigin, m_rayDir, anchor + n3 * 0.3f,
                                                    d.handle == kWinSide ? t3 : glm::vec3(0.0f, 1.0f, 0.0f));
        if (!s) {
            return;
        }
        const float v = std::clamp(*s - d.value0, -40.0f, 40.0f);
        delta = d.handle == kWinSide ? glm::vec2(v, 0.0f) : glm::vec2(0.0f, v);
    } else {
        const std::optional<glm::vec3> p = rayPlane(*m_rayOrigin, m_rayDir, anchor, n3, false);
        if (!p) {
            return;
        }
        const glm::vec2 q(glm::dot(glm::vec2(p->x, p->z) - s0.pos, t), p->y - r->baseY);
        if (d.handle == kWinSize) {
            // Ecke oben: Breite (zu beiden Seiten) und Höhe (nach oben); rastet bei normaler Größe ein
            const float halfBase = d.start.halfWidth / std::max(s0.scale.x, 0.05f);
            const float topBase = d.start.top / std::max(s0.scale.y, 0.05f);
            float sx = std::clamp((d.start.halfWidth + (q.x - d.plane0.x)) / std::max(halfBase, 0.05f), 0.4f, 3.0f);
            float sy = std::clamp((d.start.top + (q.y - d.plane0.y)) / std::max(topBase, 0.05f), 0.4f, 3.0f);
            sx = std::abs(sx - 1.0f) < 0.06f ? 1.0f : sx;
            sy = std::abs(sy - 1.0f) < 0.06f ? 1.0f : sy;
            w.scale = glm::vec2(sx, sy);
        } else {
            delta = q - d.plane0;
        }
    }
    if (delta) {
        w.pos = s0.pos + t * delta->x;
        w.y = s0.y + delta->y;
        snapWindow(w, &d.start, d.handle != kWinUp, d.handle != kWinSide);
    }
    // ganz auf der Wand halten
    const glm::vec3 size = scaledSize(d.start, w);
    if (d.wallLen < 1e8f) {
        const float half = size.x;
        float along = glm::dot(w.pos - d.wallA, d.wallDir);
        along = d.wallLen < 2.0f * half + 0.1f ? d.wallLen * 0.5f
                                               : std::clamp(along, half + 0.05f, d.wallLen - half - 0.05f);
        w.pos = d.wallA + d.wallDir * along;
        const float lo = w.kind == OpeningKind::Door ? 0.0f : 0.05f - size.y;
        w.y = std::clamp(w.y, lo, std::max(lo, d.wallTop - size.z - 0.1f));
    }
    d.now = w;
}

bool BuildTools::commitWindow(const FacadeOpening& from, const FacadeWindow& to) {
    if (!m_selected) {
        return false;
    }
    const int index = m_lots.setWindow(m_selected->lot, m_selected->house, from, to);
    if (index < 0) {
        m_windowProblem = "Geht so nicht: dort steht ein anderer Teil des Hauses davor";
        return false;
    }
    m_windowSel = WindowSel{index, to};
    m_windowProblem.clear();
    return true;
}

void BuildTools::dropWindowGrab() {
    if (!m_windowDrag) {
        return;
    }
    const WindowDrag d = *m_windowDrag;
    m_windowDrag.reset();
    const FacadeWindow& a = d.start.window;
    const FacadeWindow& b = d.now;
    if (glm::distance(a.pos, b.pos) > 0.01f || std::abs(a.y - b.y) > 0.01f || glm::distance(a.scale, b.scale) > 0.005f) {
        commitWindow(d.start, d.now);
    }
    updateWindowHover();
}

bool BuildTools::changeWindow(const FacadeWindow& w) {
    const std::optional<FacadeOpening> o = selectedWindow();
    return o && commitWindow(*o, w);
}

bool BuildTools::removeSelectedWindow() {
    const std::optional<FacadeOpening> o = selectedWindow();
    if (!o || !m_selected) {
        return false;
    }
    m_lots.removeWindow(m_selected->lot, m_selected->house, *o);
    m_windowSel.reset();
    m_windowDrag.reset();
    m_windowProblem.clear();
    return true;
}

void BuildTools::setAddKind(std::optional<OpeningKind> kind) {
    m_addKind = kind;
    m_addGhost.reset();
    m_windowDrag.reset();
    if (kind && m_selected) {
        m_addSize = m_lots.openingSizeFor(m_selected->lot, m_selected->house, *kind);
    }
    updateWindowHover();
}

void BuildTools::resetFacade() {
    if (m_selected) {
        m_lots.resetFacade(m_selected->lot, m_selected->house);
    }
    clearWindow();
}

void BuildTools::onWindowsLeftDown() {
    if (m_windowDrag) {
        dropWindowGrab(); // aufgenommen: dieser Klick legt ab
        return;
    }
    if (m_addKind) {
        if (m_addGhost && m_selected) {
            if (!afford(kWindowPrice, &m_windowProblem)) {
                return;
            }
            const int index = m_lots.addWindow(m_selected->lot, m_selected->house, *m_addGhost);
            if (index >= 0) {
                m_windowSel = WindowSel{index, *m_addGhost}; // bleibt beim Hinzufügen: weitere Klicks setzen weitere
                m_windowProblem.clear();
            } else {
                m_windowProblem = "Geht so nicht: dort steht ein anderer Teil des Hauses davor";
            }
            updateWindowHover();
        }
        return;
    }
    if (m_windowHandle >= 0) {
        startWindowGrab(m_windowHandle);
        return;
    }
    if (m_windowHover >= 0) {
        const FacadeReport* r = facadeReport();
        const std::optional<size_t> sel = resolveWindow();
        if (sel && *sel == static_cast<size_t>(m_windowHover)) {
            startWindowGrab(kWinBody); // ausgewähltes Fenster nochmal: frei auf der Wand verschieben
        } else if (r != nullptr) {
            const FacadeOpening& o = r->openings[static_cast<size_t>(m_windowHover)];
            m_windowSel = WindowSel{o.edited, o.window};
            m_windowProblem.clear();
        }
        return;
    }
    if (m_windowSel) {
        m_windowSel.reset(); // daneben: Fenster abwählen, das Haus bleibt
        m_windowProblem.clear();
        return;
    }
    setSelected(m_hovered); // anderes Haus (oder nichts)
}

void BuildTools::debugWindow(int opening, int hover) {
    m_tool = Tool::None;
    m_houseMode = HouseMode::Windows;
    m_windowDebug = true;
    const FacadeReport* r = facadeReport();
    if (r == nullptr || opening < 0 || static_cast<size_t>(opening) >= r->openings.size()) {
        return;
    }
    const FacadeOpening& o = r->openings[static_cast<size_t>(opening)];
    m_windowSel = WindowSel{o.edited, o.window};
    m_windowHandle = hover >= kWinSide ? hover : -1;
}

void BuildTools::debugAddGhost(OpeningKind kind, int wall, float along, float height) {
    m_tool = Tool::None;
    m_houseMode = HouseMode::Windows;
    m_windowDebug = true;
    const FacadeReport* r = facadeReport();
    if (r == nullptr || wall < 0 || static_cast<size_t>(wall) >= r->walls.size() || !m_selected) {
        return;
    }
    const FacadeWall& w = r->walls[static_cast<size_t>(wall)];
    m_addKind = kind;
    m_addSize = m_lots.openingSizeFor(m_selected->lot, m_selected->house, kind);
    FacadeWindow g;
    g.normal = w.normal;
    g.kind = kind;
    g.pos = w.a + glm::normalize(w.b - w.a) * along;
    g.y = height;
    m_addGhost = g;
}

// ---------------------------------------------------------------------------
// Deko: Efeu malen / wachsen lassen, Eiszapfen und Blumenkästen setzen, radieren
// ---------------------------------------------------------------------------
namespace {

// Liegt die Stelle (entlang der Wand ab a, Höhe) in einem Fenster, einer Tür oder einem Balkon (samt Rand)?
// Liefert dann dessen Ausdehnung entlang der Wand.
std::optional<glm::vec2> openingSpan(const FacadeReport& r, const FacadeWall& wall, float along, float y, float margin) {
    const glm::vec2 d = wall.b - wall.a;
    const float len = glm::length(d);
    if (len < 1e-3f) {
        return std::nullopt;
    }
    const glm::vec2 dir = d / len;
    for (const FacadeOpening& o : r.openings) {
        if (!sameWall(wall.a, wall.normal, o.window.pos, o.window.normal)) {
            continue;
        }
        const float c = glm::dot(o.window.pos - wall.a, dir);
        float half = o.halfWidth + (o.window.shutters ? 0.45f * o.window.scale.x : 0.0f);
        float lo = o.window.y + o.bottom - 0.25f;
        if (o.window.balcony) {
            half = std::max(half, 1.35f * std::max(1.0f, o.window.scale.x));
            lo = std::min(lo, o.window.y - 1.5f);
        }
        const float hi = o.window.y + o.top + 0.1f;
        if (along > c - half - margin && along < c + half + margin && y > lo - margin && y < hi + margin) {
            return glm::vec2(c - half - margin, c + half + margin);
        }
    }
    return std::nullopt;
}

} // namespace

float BuildTools::decoRandom() {
    m_decoSeed ^= m_decoSeed << 13;
    m_decoSeed ^= m_decoSeed >> 17;
    m_decoSeed ^= m_decoSeed << 5;
    return static_cast<float>(m_decoSeed & 0xFFFFFFu) / 16777216.0f;
}

std::optional<BuildTools::WallHit> BuildTools::wallUnderMouse() const {
    const FacadeReport* r = facadeReport();
    if (r == nullptr || !m_rayOrigin) {
        return std::nullopt;
    }
    float best = 1e9f;
    std::optional<WallHit> out;
    for (size_t i = 0; i < r->walls.size(); ++i) {
        const FacadeWall& w = r->walls[i];
        const glm::vec2 d = w.b - w.a;
        const float len = glm::length(d);
        if (len < 0.5f) {
            continue;
        }
        float t = 0.0f;
        const std::optional<glm::vec3> p = rayPlane(*m_rayOrigin, m_rayDir, glm::vec3(w.a.x, r->baseY, w.a.y),
                                                    glm::vec3(w.normal.x, 0.0f, w.normal.y), true, &t);
        if (!p || t >= best) {
            continue;
        }
        const float along = glm::dot(glm::vec2(p->x, p->z) - w.a, d / len);
        const float h = p->y - r->baseY;
        if (along < 0.0f || along > len || h < 0.0f || h > w.top) {
            continue;
        }
        best = t;
        out = WallHit{i, w.a + d / len * along, w.normal, h, along};
    }
    return out;
}

void BuildTools::setDecoTool(DecoTool tool) {
    endDecoStroke();
    m_decoTool = tool;
    m_decoGhost.reset();
    updateDecoHover();
}

void BuildTools::updateDecoHover() {
    m_decoHit = wallUnderMouse();
    m_decoGhost.reset();
    const FacadeReport* r = facadeReport();
    if (!m_decoHit || r == nullptr || !m_selected ||
        (m_decoTool != DecoTool::Icicles && m_decoTool != DecoTool::Flowerbox)) {
        return;
    }
    const FacadeWall& wall = r->walls[m_decoHit->wall];
    FacadeDeco d;
    d.kind = m_decoTool == DecoTool::Icicles ? DecoKind::Icicles : DecoKind::Flowerbox;
    d.normal = m_decoHit->normal;
    d.pos = m_decoHit->pos;
    d.y = m_decoHit->y;
    d.roll = decoRandom() < 0.5f ? 0.0f : 1.0f; // Eiszapfen: eine der beiden Formen
    // Einrasten: Eiszapfen über Fenstern (am Sturz) und an der Wandoberkante, Blumenkästen unter Fenstern
    const float tallHalf = std::max(0.1f, m_lots.openingSizeFor(m_selected->lot, m_selected->house, OpeningKind::Tall).x);
    const glm::vec2 t = wallTangent(d.normal);
    float best = 0.45f;
    for (const FacadeOpening& o : r->openings) {
        if (!sameWall(o.window.pos, o.window.normal, d.pos, d.normal) ||
            std::abs(glm::dot(m_decoHit->pos - o.window.pos, t)) > o.halfWidth + 0.35f) {
            continue;
        }
        if (d.kind == DecoKind::Icicles) {
            const float top = o.window.y + o.top + 0.06f;
            if (std::abs(m_decoHit->y - top) < best) {
                best = std::abs(m_decoHit->y - top);
                d.y = top;
                d.pos = o.window.pos;
                d.scale = std::clamp((2.0f * o.halfWidth + 0.2f) / 1.2f, 0.5f, 2.5f);
            }
        } else if (o.window.kind != OpeningKind::Door) {
            const float box = o.window.y - 0.30f;
            if (std::abs(m_decoHit->y - box) < best) {
                best = std::abs(m_decoHit->y - box);
                d.y = box;
                d.pos = o.window.pos;
                d.scale = std::max(0.6f, o.halfWidth / tallHalf);
            }
        }
    }
    if (d.kind == DecoKind::Icicles && std::abs(m_decoHit->y - wall.top) < best) {
        d.y = wall.top - 0.02f; // an der Wandoberkante (unter der Traufe)
        d.pos = m_decoHit->pos;
        d.scale = 1.0f;
    }
    m_decoGhost = d;
}

void BuildTools::decoDab(const WallHit& h) {
    if (m_decoTool == DecoTool::Eraser) {
        m_erasePending.push_back({h.pos, h.normal, h.y, m_decoBrush});
        return;
    }
    const FacadeReport* r = facadeReport();
    if (r == nullptr || h.wall >= r->walls.size()) {
        return;
    }
    const FacadeWall& wall = r->walls[h.wall];
    const glm::vec2 d = wall.b - wall.a;
    const float len = glm::length(d);
    const glm::vec2 dir = d / std::max(len, 1e-3f);
    // ein paar Büschel im Pinselkreis, um Fenster und Türen herum
    const int n = 2 + static_cast<int>(m_decoBrush * m_decoBrush * 8.0f);
    for (int k = 0; k < n; ++k) {
        const float angle = decoRandom() * 6.2831853f;
        const float radius = std::sqrt(decoRandom()) * m_decoBrush;
        const float along = h.along + std::cos(angle) * radius;
        const float y = h.y + std::sin(angle) * radius;
        if (along < 0.2f || along > len - 0.2f || y < 0.05f || y > wall.top - 0.15f ||
            openingSpan(*r, wall, along, y, 0.05f)) {
            continue;
        }
        FacadeDeco ivy;
        ivy.kind = DecoKind::Ivy;
        ivy.normal = wall.normal;
        ivy.pos = wall.a + dir * along;
        ivy.y = y;
        ivy.roll = (decoRandom() - 0.5f) * 1.2f;
        ivy.scale = 0.9f + 0.6f * decoRandom();
        m_decoPending.push_back(ivy);
    }
}

void BuildTools::growIvy(const WallHit& h) {
    const FacadeReport* r = facadeReport();
    if (r == nullptr || h.wall >= r->walls.size()) {
        return;
    }
    const FacadeWall& wall = r->walls[h.wall];
    const glm::vec2 d = wall.b - wall.a;
    const float len = glm::length(d);
    if (len < 0.8f) {
        return;
    }
    const glm::vec2 dir = d / len;
    const float y0 = std::max(0.1f, h.y);
    const float maxH = std::max(y0 + 0.6f, wall.top - 0.2f - decoRandom() * 0.15f * wall.top);
    float x = h.along;
    for (int step = 0; step < 80; ++step) {
        const float y = y0 + static_cast<float>(step) * 0.3f;
        if (y > maxH || y > wall.top - 0.15f) {
            break;
        }
        x += (decoRandom() - 0.5f) * 0.35f;
        // Fenster im Weg: der Trieb weicht zur näheren Seite aus
        if (const std::optional<glm::vec2> span = openingSpan(*r, wall, x, y + 0.3f, 0.1f)) {
            x = (x - span->x < span->y - x) ? span->x - 0.05f : span->y + 0.05f;
        }
        x = std::clamp(x, 0.3f, len - 0.3f);
        const float spread = 0.25f + 1.0f * (y - y0) / std::max(maxH - y0, 0.1f);
        for (int k = 0; k < 4; ++k) {
            const float px = k == 0 ? x : x + (decoRandom() - 0.5f) * 2.0f * spread;
            if (k > 0 && decoRandom() < 0.3f) {
                continue;
            }
            if (px < 0.2f || px > len - 0.2f || openingSpan(*r, wall, px, y, 0.05f)) {
                continue;
            }
            FacadeDeco ivy;
            ivy.kind = DecoKind::Ivy;
            ivy.normal = wall.normal;
            ivy.pos = wall.a + dir * px;
            ivy.y = y;
            ivy.roll = (decoRandom() - 0.5f) * 1.2f;
            ivy.scale = 0.9f + 0.6f * decoRandom();
            m_growQueue.push_back(ivy); // von unten nach oben: wächst sichtbar nach oben
        }
    }
}

void BuildTools::flushDeco(bool force) {
    if (!m_selected) {
        m_decoPending.clear();
        m_erasePending.clear();
        m_growQueue.clear();
        return;
    }
    const uint64_t now = SDL_GetTicks();
    if (!force && now - m_decoFlushMs < 90) {
        return;
    }
    if (!m_growQueue.empty()) {
        const size_t n = force ? m_growQueue.size() : std::min<size_t>(8, m_growQueue.size());
        m_decoPending.insert(m_decoPending.end(), m_growQueue.begin(), m_growQueue.begin() + static_cast<std::ptrdiff_t>(n));
        m_growQueue.erase(m_growQueue.begin(), m_growQueue.begin() + static_cast<std::ptrdiff_t>(n));
    }
    if (m_decoPending.empty() && m_erasePending.empty()) {
        return;
    }
    m_decoFlushMs = now;
    if (!m_erasePending.empty()) {
        m_lots.eraseDeco(m_selected->lot, m_selected->house, m_erasePending);
        m_erasePending.clear();
    }
    if (!m_decoPending.empty()) {
        // nicht unbegrenzt: ein Haus trägt höchstens 4000 Teile Deko
        const FacadeEdits* e = m_lots.facadeEdits(m_selected->lot, m_selected->house);
        const size_t have = e != nullptr ? e->deco.size() : 0;
        if (have + m_decoPending.size() > 4000) {
            m_decoPending.resize(have >= 4000 ? 0 : 4000 - have);
        }
        if (afford(kDecoPrice * static_cast<double>(m_decoPending.size()))) {
            m_lots.addDeco(m_selected->lot, m_selected->house, m_decoPending);
        }
        m_decoPending.clear();
    }
}

void BuildTools::endDecoStroke() {
    m_decoStroke = false;
    m_lastDab.reset();
    flushDeco(true);
}

void BuildTools::onDecoLeftDown() {
    if (!m_decoHit) {
        if (m_hovered != m_selected) {
            endDecoStroke();
            setSelected(m_hovered); // anderes Haus (oder nichts)
        }
        return;
    }
    switch (m_decoTool) {
    case DecoTool::IvyBrush:
    case DecoTool::Eraser:
        m_decoStroke = true;
        m_lastDab = m_decoHit;
        decoDab(*m_decoHit);
        flushDeco(true);
        break;
    case DecoTool::IvyGrow: growIvy(*m_decoHit); break;
    case DecoTool::Icicles:
    case DecoTool::Flowerbox:
        if (m_decoGhost) {
            m_decoPending.push_back(*m_decoGhost);
            flushDeco(true);
            updateDecoHover(); // neue Form für den nächsten Eiszapfen
        }
        break;
    }
}

void BuildTools::resetDeco() {
    m_decoPending.clear();
    m_erasePending.clear();
    m_growQueue.clear();
    m_decoStroke = false;
    m_lastDab.reset();
    if (m_selected) {
        m_lots.resetDeco(m_selected->lot, m_selected->house);
    }
}

void BuildTools::debugDeco(DecoTool tool, int wall, float along, float height, bool apply, float height2) {
    m_tool = Tool::None;
    m_houseMode = HouseMode::Deco;
    m_decoTool = tool;
    m_decoDebug = true;
    const FacadeReport* r = facadeReport();
    if (r == nullptr || wall < 0 || static_cast<size_t>(wall) >= r->walls.size()) {
        return;
    }
    const FacadeWall& w = r->walls[static_cast<size_t>(wall)];
    const glm::vec2 dir = glm::normalize(w.b - w.a);
    auto hitAt = [&](float y) {
        return WallHit{static_cast<size_t>(wall), w.a + dir * along, w.normal, y, along};
    };
    // Mauszeiger dorthin (für Ring und Vorschau): Strahl von vorne auf die Stelle
    const glm::vec3 target(w.a.x + dir.x * along, r->baseY + height, w.a.y + dir.y * along);
    m_rayDir = -glm::vec3(w.normal.x, 0.0f, w.normal.y);
    m_rayOrigin = target - m_rayDir * 10.0f;
    if (apply) {
        if (tool == DecoTool::IvyBrush || tool == DecoTool::Eraser) {
            for (float y = height; y <= std::max(height, height2) + 1e-3f; y += m_decoBrush * 0.5f) {
                decoDab(hitAt(y));
            }
        } else {
            updateDecoHover();
            onDecoLeftDown();
        }
        flushDeco(true);
    }
    updateDecoHover();
}

// ---------------------------------------------------------------------------
// Dach: Aufbauten anklicken = auswählen, nochmal = verschieben, Entf = entfernen; neue per Klick aufs Dach
// ---------------------------------------------------------------------------
int BuildTools::roofTarget() const {
    const std::optional<size_t> wing = selectedWing();
    return wing ? static_cast<int>(*wing) : -1;
}

std::optional<BuildTools::RoofHit> BuildTools::roofUnderMouse() const {
    const FacadeReport* r = facadeReport();
    if (r == nullptr || !m_rayOrigin) {
        return std::nullopt;
    }
    const glm::vec3 o = *m_rayOrigin;
    const glm::vec3 d = glm::normalize(m_rayDir);
    std::optional<RoofHit> best;
    float bestT = 1e9f;
    for (const RoofFaceInfo& f : r->roofFaces) {
        if (f.pts.size() < 3) {
            continue;
        }
        const float denom = glm::dot(f.normal, d);
        if (std::abs(denom) < 1e-5f) {
            continue;
        }
        const float t = glm::dot(f.normal, f.pts[0] - o) / denom;
        if (t <= 0.0f || t >= bestT) {
            continue;
        }
        const glm::vec3 p = o + d * t;
        Polyline poly;
        for (const glm::vec3& q : f.pts) {
            poly.emplace_back(q.x, q.z);
        }
        if (pointInPolygon(poly, glm::vec2(p.x, p.z))) {
            bestT = t;
            best = RoofHit{p, f.normal};
        }
    }
    return best;
}

int BuildTools::roofItemUnderMouse() const {
    const FacadeReport* r = facadeReport();
    if (r == nullptr || !m_rayOrigin) {
        return -1;
    }
    const glm::vec3 o = *m_rayOrigin;
    const glm::vec3 d = glm::normalize(m_rayDir);
    int best = -1;
    float bestT = 1e9f;
    for (size_t i = 0; i < r->roofItems.size(); ++i) {
        const RoofItemInfo& it = r->roofItems[i];
        const glm::vec3 v = it.pos - o;
        const float tca = glm::dot(v, d);
        const float d2 = glm::dot(v, v) - tca * tca;
        const float r2 = it.radius * it.radius;
        if (tca <= 0.0f || d2 > r2) {
            continue;
        }
        const float t = tca - std::sqrt(r2 - d2);
        if (t < bestT) {
            bestT = t;
            best = static_cast<int>(i);
        }
    }
    return best;
}

std::optional<size_t> BuildTools::resolveRoofItem() const {
    const FacadeReport* r = facadeReport();
    if (r == nullptr || !m_roofSel) {
        return std::nullopt;
    }
    for (size_t i = 0; i < r->roofItems.size(); ++i) {
        const RoofItemInfo& it = r->roofItems[i];
        if (m_roofSel->edited >= 0 ? it.edited == m_roofSel->edited
                                   : it.edited < 0 && glm::distance(it.pos, m_roofSel->at) < 0.3f) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<RoofItemInfo> BuildTools::selectedRoofItem() const {
    const std::optional<size_t> i = resolveRoofItem();
    if (!i) {
        return std::nullopt;
    }
    return facadeReport()->roofItems[*i];
}

void BuildTools::updateRoofHover() {
    const bool placing = m_roofAdd || m_roofMoving;
    m_roofHover = placing ? -1 : roofItemUnderMouse();
    m_roofGhost = placing ? roofUnderMouse() : std::nullopt;
}

bool BuildTools::removeSelectedRoofItem() {
    const std::optional<RoofItemInfo> it = selectedRoofItem();
    if (!it || !m_selected) {
        return false;
    }
    m_roofMoving = false;
    m_roofSel.reset();
    return m_lots.removeRoofItem(m_selected->lot, m_selected->house, *it);
}

void BuildTools::setRoofAdd(std::optional<RoofItemKind> kind) {
    m_roofAdd = kind;
    m_roofMoving = false;
    m_roofSel.reset();
    m_roofGhost.reset();
    m_roofProblem.clear();
}

void BuildTools::resetRoof() {
    if (m_selected) {
        m_lots.resetRoof(m_selected->lot, m_selected->house);
    }
    m_roofSel.reset();
    m_roofMoving = false;
    m_roofProblem.clear();
}

namespace {
std::string roofItemProblem(RoofItemKind kind) {
    switch (kind) {
    case RoofItemKind::Dormer: return "Gaube passt hier nicht hin: nur auf schrägen Dachflächen, nicht zu nah am Rand oder First";
    case RoofItemKind::Skylight: return "Dachfenster passt hier nicht ganz auf die Dachfläche";
    case RoofItemKind::Chimney: break;
    }
    return "Schornstein: auf eine Dachfläche dieses Hauses klicken";
}
} // namespace

bool BuildTools::onRoofLeftDown() {
    const FacadeReport* r = facadeReport();
    if (r == nullptr || !m_selected) {
        return false;
    }
    const uint32_t lot = m_selected->lot;
    const uint32_t house = m_selected->house;
    m_roofProblem.clear();
    if (m_roofMoving) {
        // Verschieben: ablegen
        m_roofMoving = false;
        const std::optional<size_t> idx = resolveRoofItem();
        if (!idx || !m_roofGhost) {
            return true;
        }
        const RoofItemInfo info = r->roofItems[*idx];
        const glm::vec2 to(m_roofGhost->pos.x, m_roofGhost->pos.z);
        m_roofGhost.reset();
        if (info.edited >= 0) {
            if (!m_lots.moveRoofItem(lot, house, info.edited, to)) {
                m_roofProblem = roofItemProblem(info.kind);
            }
        } else {
            // automatischer Aufbau: wird zu einem eigenen an der neuen Stelle
            const int i = m_lots.addRoofItem(lot, house, RoofItem{to, info.kind});
            if (i < 0) {
                m_roofProblem = roofItemProblem(info.kind);
            } else {
                m_lots.removeRoofItem(lot, house, info);
                m_roofSel = RoofSel{i, {}};
            }
        }
        updateRoofHover();
        return true;
    }
    if (m_roofAdd) {
        if (!m_roofGhost) {
            m_roofProblem = roofItemProblem(*m_roofAdd);
            return true;
        }
        if (!afford(kRoofItemPrice, &m_roofProblem)) {
            return true;
        }
        const int i = m_lots.addRoofItem(lot, house, RoofItem{glm::vec2(m_roofGhost->pos.x, m_roofGhost->pos.z), *m_roofAdd});
        if (i < 0) {
            m_roofProblem = roofItemProblem(*m_roofAdd);
        }
        updateRoofHover();
        return true;
    }
    const int hover = roofItemUnderMouse();
    if (hover >= 0) {
        const RoofItemInfo& it = r->roofItems[static_cast<size_t>(hover)];
        const std::optional<size_t> sel = resolveRoofItem();
        if (sel && *sel == static_cast<size_t>(hover)) {
            m_roofMoving = true; // ausgewählten nochmal angeklickt: hängt jetzt an der Maus
        } else {
            m_roofSel = RoofSel{it.edited, it.pos};
        }
        updateRoofHover();
        return true;
    }
    m_roofSel.reset();
    return false;
}

void BuildTools::debugRoof(int item, std::optional<RoofItemKind> add, glm::vec2 at, bool apply) {
    m_tool = Tool::None;
    m_houseMode = HouseMode::Roof;
    m_roofDebug = true;
    const FacadeReport* r = facadeReport();
    if (r == nullptr) {
        return;
    }
    if (add) {
        setRoofAdd(add);
        m_rayOrigin = glm::vec3(at.x, 500.0f, at.y);
        m_rayDir = glm::vec3(0.0f, -1.0f, 0.0f);
        updateRoofHover();
        if (apply) {
            onRoofLeftDown();
            std::fprintf(stderr, "Dach: %s setzen bei (%.1f, %.1f): %s\n", add == RoofItemKind::Dormer ? "Gaube"
                                                                  : add == RoofItemKind::Chimney ? "Schornstein"
                                                                                                 : "Dachfenster",
                        at.x, at.y, m_roofProblem.empty() ? "ok" : m_roofProblem.c_str());
            m_roofAdd.reset(); // fürs Bild: nur das Ergebnis
            m_roofGhost.reset();
        }
        return;
    }
    if (item >= 0 && static_cast<size_t>(item) < r->roofItems.size()) {
        const RoofItemInfo& it = r->roofItems[static_cast<size_t>(item)];
        m_roofSel = RoofSel{it.edited, it.pos};
    }
}

std::vector<glm::vec2> BuildTools::houseVertices() const {
    std::vector<glm::vec2> out;
    if (!m_selected) {
        return out;
    }
    const std::optional<HouseShape> shape = m_lots.currentShape(m_selected->lot, m_selected->house);
    if (!shape) {
        return out;
    }
    for (size_t k = 0; k < pieceCount(*shape); ++k) {
        for (const std::vector<glm::vec2>& poly : piecePolygons(*shape, k)) {
            out.insert(out.end(), poly.begin(), poly.end());
        }
    }
    return out;
}

void BuildTools::moveGrabbed() {
    if (!m_block || m_block->grab < 0 || !m_selected || !m_rayOrigin) {
        return;
    }
    const std::optional<HouseShape> shape = m_lots.currentShape(m_selected->lot, m_selected->house);
    if (!shape) {
        return;
    }
    BlockEdit& b = *m_block;
    const float snapR = std::clamp(m_snapRadius * 0.35f, 0.35f, 1.2f); // wächst mit dem Zoom
    const float alignR = snapR * 0.75f;
    const std::vector<glm::vec2> verts = houseVertices();
    std::array<glm::vec2, 4> next = b.corners;

    if (b.grab == kArrowUp) {
        // Pfeil nach oben: Maus hoch/runter = Geschosse (ein Geschoss je Geschosshöhe)
        const std::optional<float> s =
            rayAxisParam(*m_rayOrigin, m_rayDir, toWorld(b.grabStart, b.grabY), glm::vec3(0.0f, 1.0f, 0.0f));
        if (!s) {
            return;
        }
        const int steps = static_cast<int>(std::lround((*s - b.grabValue) / std::max(b.grabStep, 1.0f)));
        const int floors =
            std::clamp(b.beforeFloors + steps, 1, m_lots.maxWingFloors(m_selected->lot, m_selected->house));
        if (floors != b.floors) {
            b.floors = floors;
            refreshBlock();
        }
        return;
    }
    if (b.grab == kArrowA || b.grab == kArrowB) {
        // Pfeil entlang einer Kante: nur in dieser Richtung; rastet ein, wenn die Ecke(n) auf Höhe einer Hausecke
        // oder einer anderen Blockecke stehen
        const glm::vec3 axis(b.grabDir.x, 0.0f, b.grabDir.y);
        const std::optional<float> s = rayAxisParam(*m_rayOrigin, m_rayDir, toWorld(b.grabStart, b.grabY), axis);
        if (!s) {
            return;
        }
        float d = std::clamp(*s - b.grabValue, -60.0f, 60.0f);
        std::vector<size_t> moving;
        if (b.sel >= 0 && b.sel < 4) {
            moving.push_back(static_cast<size_t>(b.sel));
        } else {
            moving = {0, 1, 2, 3};
        }
        std::vector<glm::vec2> guides;
        for (glm::vec2 v : verts) {
            guides.push_back(shapeWorld(*shape, v));
        }
        if (moving.size() == 1) {
            for (size_t j = 0; j < 4; ++j) {
                if (j != moving.front()) {
                    guides.push_back(b.before[j]);
                }
            }
        }
        float best = alignR;
        float snapped = d;
        for (size_t i : moving) {
            for (glm::vec2 g : guides) {
                const float dv = glm::dot(g - b.before[i], b.grabDir);
                if (std::abs(dv - d) < best) {
                    best = std::abs(dv - d);
                    snapped = dv;
                }
            }
        }
        d = snapped;
        next = b.before;
        for (size_t i : moving) {
            next[i] = b.before[i] + b.grabDir * d;
        }
    } else if (b.grab == kRotate) {
        // Drehen um die Mitte: rastet alle 5 Grad ein (bezogen auf die Hausachsen), an den Hausachsen stärker
        const std::optional<glm::vec2> p = cursorAt(b.grabY);
        if (!p) {
            return;
        }
        const glm::vec2 mid = blockMid(b.before);
        const glm::vec2 v = *p - mid;
        if (glm::length(v) < 0.2f) {
            return;
        }
        float delta = std::atan2(v.y, v.x) - b.grabValue;
        constexpr float kDeg = 3.14159265f / 180.0f;
        const glm::vec2 edge = b.before[1] - b.before[0];
        const glm::vec2 hx = shapeWorld(*shape, glm::vec2(1.0f, 0.0f)) - shapeWorld(*shape, glm::vec2(0.0f));
        const float rel = std::atan2(edge.y, edge.x) + delta - std::atan2(hx.y, hx.x);
        float target = std::round(rel / (5.0f * kDeg)) * (5.0f * kDeg);
        const float quarter = std::round(rel / (90.0f * kDeg)) * (90.0f * kDeg);
        if (std::abs(rel - quarter) < 4.0f * kDeg) {
            target = quarter;
        }
        delta += target - rel;
        const float cs = std::cos(delta);
        const float sn = std::sin(delta);
        for (size_t i = 0; i < 4; ++i) {
            const glm::vec2 r = b.before[i] - mid;
            next[i] = mid + glm::vec2(r.x * cs - r.y * sn, r.x * sn + r.y * cs);
        }
    } else if (!m_shapeCursor) {
        return;
    } else if (b.grab < 4) {
        const glm::vec2 cur = shapeLocal(*shape, *m_shapeCursor);
        // Ecke: rastet an einer Hausecke ein, sonst in einer Linie mit Nachbarecken und Hauskanten (rechte Winkel)
        glm::vec2 p = cur;
        float best = snapR;
        bool onCorner = false;
        for (glm::vec2 v : verts) {
            const float d = glm::distance(v, cur);
            if (d < best) {
                best = d;
                p = v;
                onCorner = true;
            }
        }
        if (!onCorner) {
            const auto i = static_cast<size_t>(b.grab);
            std::vector<glm::vec2> guides = verts;
            guides.push_back(shapeLocal(*shape, b.corners[(i + 1) % 4]));
            guides.push_back(shapeLocal(*shape, b.corners[(i + 3) % 4]));
            float bx = alignR;
            float by = alignR;
            for (glm::vec2 g : guides) {
                if (std::abs(g.x - cur.x) < bx) {
                    bx = std::abs(g.x - cur.x);
                    p.x = g.x;
                }
                if (std::abs(g.y - cur.y) < by) {
                    by = std::abs(g.y - cur.y);
                    p.y = g.y;
                }
            }
        }
        next[static_cast<size_t>(b.grab)] = shapeWorld(*shape, p);
    } else {
        // Ganzer Block: verschieben; eine Ecke rastet an einer Hausecke ein, sonst Kanten bündig mit dem Haus
        const glm::vec2 delta = shapeLocal(*shape, *m_shapeCursor) - shapeLocal(*shape, b.grabStart);
        std::array<glm::vec2, 4> l{};
        for (size_t i = 0; i < 4; ++i) {
            l[i] = shapeLocal(*shape, b.before[i]) + delta;
        }
        glm::vec2 shift(0.0f);
        float best = snapR;
        bool onCorner = false;
        for (glm::vec2 c : l) {
            for (glm::vec2 v : verts) {
                const float d = glm::distance(v, c);
                if (d < best) {
                    best = d;
                    shift = v - c;
                    onCorner = true;
                }
            }
        }
        if (!onCorner) {
            float bx = alignR;
            float by = alignR;
            for (glm::vec2 c : l) {
                for (glm::vec2 v : verts) {
                    if (std::abs(v.x - c.x) < bx) {
                        bx = std::abs(v.x - c.x);
                        shift.x = v.x - c.x;
                    }
                    if (std::abs(v.y - c.y) < by) {
                        by = std::abs(v.y - c.y);
                        shift.y = v.y - c.y;
                    }
                }
            }
        }
        for (size_t i = 0; i < 4; ++i) {
            next[i] = shapeWorld(*shape, l[i] + shift);
        }
    }
    float moved = 0.0f;
    for (size_t i = 0; i < 4; ++i) {
        moved = std::max(moved, glm::distance(next[i], b.corners[i]));
    }
    if (moved > 0.01f) {
        b.corners = next;
        refreshBlock();
    }
}

void BuildTools::dropBlock() {
    if (!m_block) {
        return;
    }
    m_block->grab = -1;
    m_blockHover = blockHandleAt();
}

glm::vec2 BuildTools::blockHeights() const {
    if (m_blockMass) {
        float top = m_blockMass->wallTop;
        for (const std::vector<glm::vec3>& face : m_blockMass->roof) {
            for (const glm::vec3& p : face) {
                top = std::max(top, p.y);
            }
        }
        return {m_blockMass->baseY, top};
    }
    const float base = selectedHeights().value_or(glm::vec2(0.0f)).x;
    return {base, base + 3.0f * static_cast<float>(m_block ? m_block->floors : 1)};
}

int BuildTools::blockHandleAt() const {
    if (!m_block || !m_rayOrigin || !m_selected) {
        return -1;
    }
    const glm::vec2 h = blockHeights();
    int best = -1;
    float bestD = 1e9f;
    // Pfeile und Bögen an der Auswahl
    const float rg = std::clamp(m_snapRadius * 0.35f, 0.4f, 1.4f);
    for (const Gizmo& g : blockGizmos()) {
        for (size_t k = 0; k + 1 < g.path.size(); ++k) {
            const float d = raySegmentDistance(*m_rayOrigin, m_rayDir, g.path[k], g.path[k + 1]);
            if (d < rg && d < bestD) {
                bestD = d;
                best = g.id;
            }
        }
    }
    // Ecken: senkrechte Pfosten vom Boden bis über den Block (das Nähere gewinnt)
    const float r = std::clamp(m_snapRadius * 0.45f, 0.5f, 2.0f);
    for (size_t i = 0; i < 4; ++i) {
        const glm::vec2 c = m_block->corners[i];
        const float d = raySegmentDistance(*m_rayOrigin, m_rayDir, toWorld(c, h.x), toWorld(c, h.y + 0.4f));
        if (d < r && d < bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    if (best >= 0) {
        return best;
    }
    // Mitte: Maus über der Grundfläche oder über der Oberseite
    const Polyline poly(m_block->corners.begin(), m_block->corners.end());
    if (m_shapeCursor && pointInPolygon(poly, *m_shapeCursor)) {
        return 4;
    }
    if (std::abs(m_rayDir.y) > 1e-4f) {
        const float t = (h.y - m_rayOrigin->y) / m_rayDir.y;
        if (t > 0.0f) {
            const glm::vec3 p = *m_rayOrigin + m_rayDir * t;
            if (pointInPolygon(poly, glm::vec2(p.x, p.z))) {
                return 4;
            }
        }
    }
    return -1;
}

void BuildTools::setCursor(std::optional<glm::vec2> ground, float snapRadius) {
    m_cursor = ground;
    m_snapRadius = snapRadius;
    if (!ground) {
        return;
    }
    m_snap = snap(*ground);

    // Angefassten Punkt ziehen: erst ab 6 Pixeln Mausweg (sonst war es ein Klick)
    if ((m_pointGrab || m_roadGrab) && !m_grabDragging) {
        float mx = 0.0f;
        float my = 0.0f;
        const SDL_MouseButtonFlags buttons = SDL_GetMouseState(&mx, &my);
        if ((buttons & SDL_BUTTON_LMASK) != 0 && glm::distance(glm::vec2(mx, my), m_leftDownPos) > 6.0f) {
            m_grabDragging = true;
        }
    }
    if (m_grabDragging && m_pointGrab && *m_pointGrab < m_points.size()) {
        m_points[*m_pointGrab] = m_snap.point;
    }
    if (m_grabDragging && m_roadGrab) {
        m_roadPlan = m_roadGrab->node ? m_roads.planMoveNode(m_roadGrab->id, *ground)
                                      : m_roads.planBend(m_roadGrab->id, m_roadGrab->arc, *ground - m_roadGrab->start);
    }

    // Kosten der laufenden Planung (Straße, Fluss, Grundstück: bisherige Punkte + Maus)
    m_planCost = 0.0;
    if (drawing() && !m_points.empty() && (m_tool == Tool::Road || m_tool == Tool::River || m_tool == Tool::Lot)) {
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> sharp = m_sharp;
        if (!(m_tool == Tool::Lot && m_snap.kind == SnapKind::Start)) {
            pts.push_back(m_snap.point);
            sharp.push_back(false);
        }
        if (m_tool == Tool::Lot) {
            m_planCost = pts.size() >= 3 ? (m_civic == CivicType::None && m_zone != Zone::None ? estimateZonedLot(pts)
                                                                                      : estimateLot(pts, m_civic))
                                         : 0.0;
        } else if (pts.size() >= 2) {
            const float len = polylineLength(samplePath(pts, sharp, 2.0f));
            m_planCost = m_tool == Tool::Road ? len * roadPlanPrice()
                                              : riverPrice(len, m_riverHalfWidth);
        }
    }

    // Geplante Straße (bisherige Punkte + Maus) laufend prüfen
    m_roadCheck = {};
    if (m_tool == Tool::Road && drawing()) {
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> sharp = m_sharp;
        pts.push_back(m_snap.point);
        sharp.push_back(false);
        m_roadCheck = m_roads.checkRoad(pts, m_roadType, sharp, roadLanes(), roadSidewalk(), roadOneWay());
    }
    m_riverProblem.reset();
    if (m_tool == Tool::River && drawing()) {
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> sharp = m_sharp;
        pts.push_back(m_snap.point);
        sharp.push_back(false);
        m_riverProblem = riverProblem(samplePath(pts, sharp, 2.0f));
    }
    m_lotProblem.reset();
    m_lotBlock.reset();
    if (m_tool == Tool::Lot && drawing() && !m_points.empty() && !m_drag) {
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> curved = curvedCorners(m_sharp);
        if (m_snap.kind != SnapKind::Start) { // Klick auf den Startpunkt schließt, kein neuer Punkt
            pts.push_back(m_snap.point);
            curved.push_back(nextCurved());
        }
        m_lotBlock = lotRoadProblem(pts, curved);
        if (!m_lotBlock && pts.size() >= 3) {
            m_lotProblem = lotProblem(pts, curved);
        }
    }

    if (m_drag) {
        m_lots.moveCorner(*m_drag, m_snap.point, m_roads);
    }
    if (m_districtDrag && m_districts != nullptr) {
        m_districts->moveCorner({static_cast<uint32_t>((*m_districtDrag)[0]), (*m_districtDrag)[1], (*m_districtDrag)[2]}, *ground);
    }

    // Auffüllen: beim Ziehen alle paar Meter
    if (m_tool == Tool::RiverFill && m_painting && m_terrain && glm::distance(*ground, m_lastPaint) > m_brush * 0.4f &&
        afford(fillPrice(m_brush))) {
        m_extraCost += fillPrice(m_brush);
        m_terrain->fillRiver(*ground, m_brush);
        m_lastPaint = *ground;
    }

    // Leitung verlegen: beim Ziehen jede überfahrene Straße
    if (m_tool == Tool::Utility && m_painting && glm::distance(*ground, m_lastPaint) > 1.0f) {
        paintUtility(*ground);
        m_lastPaint = *ground;
    }

    // Natur verteilen: beim Ziehen alle paar Meter ein Baum, leicht gestreut
    if (m_tool == Tool::Nature && m_painting && glm::distance(*ground, m_lastPaint) > (m_naturePiece == "street_lamp" ? 10.0f : 3.0f)) {
        const float a = static_cast<float>(m_plantCounter) * 2.39996f;
        plantAt(*ground + glm::vec2(std::cos(a), std::sin(a)) * 1.2f);
        m_lastPaint = *ground;
    }

    updateJunctionHover();
}

// ===========================================================================
// Eingaben
// ===========================================================================

void BuildTools::handleEvent(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat) {
            break;
        }
        switch (event.key.key) {
        case SDLK_1:
            if (m_tool == Tool::Road) {
                // nochmal 1: Typ wechseln: Gasse, Straße, Hauptstraße, Gehweg
                setRoadType(static_cast<RoadType>((static_cast<int>(m_roadType) + 1) % 4));
            } else {
                setTool(Tool::Road);
            }
            break;
        case SDLK_2: setTool(Tool::Lot); break;
        case SDLK_3: setTool(Tool::Demolish); break;
        case SDLK_K: m_curveMode = !m_curveMode; break; // Kurve <-> Ecke
        case SDLK_RETURN:
        case SDLK_KP_ENTER: finish(); break;
        case SDLK_BACKSPACE:
            if (!m_points.empty()) {
                m_points.pop_back();
                m_sharp.pop_back();
            }
            break;
        case SDLK_DELETE:
            if (m_houseMode == HouseMode::Windows && m_tool == Tool::None && !m_windowDrag) {
                removeSelectedWindow();
            }
            if (m_houseMode == HouseMode::Roof && m_tool == Tool::None && !m_roofMoving) {
                removeSelectedRoofItem();
            }
            break;
        case SDLK_ESCAPE:
            if (m_houseMode == HouseMode::Roof && m_tool == Tool::None && m_selected &&
                (m_roofMoving || m_roofAdd || m_roofSel)) {
                if (m_roofMoving) {
                    m_roofMoving = false; // bleibt, wo er war
                } else if (m_roofAdd) {
                    m_roofAdd.reset();
                } else {
                    m_roofSel.reset();
                }
                m_roofGhost.reset();
                m_roofProblem.clear();
            } else if (m_houseMode == HouseMode::Windows && m_tool == Tool::None && m_selected &&
                (m_windowDrag || m_addKind || m_windowSel)) {
                if (m_windowDrag) {
                    m_windowDrag.reset(); // Fenster bleibt, wo es war
                } else if (m_addKind) {
                    m_addKind.reset(); // Hinzufügen beenden
                    m_addGhost.reset();
                } else {
                    m_windowSel.reset();
                }
                m_windowProblem.clear();
            } else if (m_block && m_block->grab >= 0) {
                restoreGrab(); // Ecke/Block zurück, wie vor dem Aufnehmen
            } else if (m_block && m_block->sel != 4) {
                m_block->sel = 4; // Ecke abwählen: Pfeile wieder am ganzen Block
                m_blockHover = blockHandleAt();
            } else if (m_block) {
                discardBlock(); // Block verwerfen, Haus bleibt ausgewählt
                m_shapeProblem.clear();
            } else if (drawing() || m_drag) {
                cancel();
            } else if (m_districtSel != 0) {
                m_districtSel = 0; // Stadtteil abwählen
            } else if (m_tool == Tool::None && m_laneDrag >= 0) {
                m_laneDrag = -1; // Ziehen abbrechen
            } else if (m_tool == Tool::None && (m_junction != 0 || m_roadSel != 0)) {
                clearTrafficSelection();
            } else if (m_tool == Tool::None && selectedWing()) {
                m_wing.reset(); // erst den Teil abwählen, das Haus bleibt
            } else if (m_tool == Tool::None) {
                setSelected(std::nullopt); // im Auswahl-Modus: Auswahl aufheben
            } else {
                setTool(Tool::None);
            }
            break;
        default: break;
        }
        break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT) {
            m_leftDownPos = glm::vec2(event.button.x, event.button.y);
            onLeftDown(event.button.clicks >= 2, (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
        } else if (event.button.button == SDL_BUTTON_RIGHT) {
            m_rightDownPos = glm::vec2(event.button.x, event.button.y);
        }
        break;

    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT) {
            m_drag.reset();
            m_districtDrag.reset();
            if (m_laneDrag >= 0) {
                finishLaneDrag(); // neuer Fahrweg, wenn über einem Spuranfang losgelassen
            }
            // Angefasster Punkt: gezogen = übernehmen, sonst den Klick nachholen
            if (m_pointGrab || m_roadGrab) {
                const bool dragged = m_grabDragging;
                if (dragged && m_roadGrab) {
                    commitRoadEdit();
                }
                m_pointGrab.reset();
                m_roadGrab.reset();
                m_grabDragging = false;
                m_roadPlan = {};
                if (!dragged) {
                    m_replayClick = true;
                    onLeftDown(false, m_grabShift);
                    m_replayClick = false;
                }
            }
            m_painting = false;
            if (m_decoStroke) {
                endDecoStroke(); // Pinselstrich fertig
            }
            // Ecke mit gedrückter Taste gezogen: beim Loslassen ablegen (ein Klick legt sie erst beim nächsten Klick ab)
            if (m_block && m_block->grab >= 0 && !m_block->debug &&
                glm::distance(glm::vec2(event.button.x, event.button.y), m_block->grabPixel) > 6.0f) {
                dropBlock();
            }
            if (m_windowDrag && !m_windowDebug &&
                glm::distance(glm::vec2(event.button.x, event.button.y), m_windowDrag->pixel) > 6.0f) {
                dropWindowGrab(); // gezogen und losgelassen: ablegen
            }
        } else if (event.button.button == SDL_BUTTON_RIGHT) {
            // Kurzer Rechtsklick (ohne Ziehen) beendet; Ziehen dreht die Kamera
            const glm::vec2 upPos(event.button.x, event.button.y);
            if (glm::distance(upPos, m_rightDownPos) < 5.0f) {
                if (m_roofMoving) {
                    m_roofMoving = false; // Aufbau bleibt, wo er war
                    m_roofGhost.reset();
                } else if (m_roofAdd && m_houseMode == HouseMode::Roof) {
                    m_roofAdd.reset();
                    m_roofGhost.reset();
                } else if (m_windowDrag) {
                    m_windowDrag.reset(); // Fenster bleibt, wo es war
                } else if (m_addKind && m_houseMode == HouseMode::Windows) {
                    m_addKind.reset();
                    m_addGhost.reset();
                } else if (m_block && m_block->grab >= 0) {
                    restoreGrab(); // aufgenommenen Griff zurücklegen
                } else if (m_laneDrag >= 0) {
                    m_laneDrag = -1;
                } else if (drawing()) {
                    finish();
                }
            }
        }
        break;

    default:
        break;
    }
}

void BuildTools::onLeftDown(bool doubleClick, bool shift) {
    if (m_tool == Tool::None) {
        // Fenster-Werkzeug am ausgewählten Haus
        if (m_houseMode == HouseMode::Windows && m_selected && !m_windowDebug) {
            onWindowsLeftDown();
            return;
        }
        // Deko-Werkzeug am ausgewählten Haus
        if (m_houseMode == HouseMode::Deco && m_selected && !m_decoDebug && m_lots.canEditFacade(m_selected->lot, m_selected->house)) {
            onDecoLeftDown();
            return;
        }
        // Dach-Werkzeug: Aufbauten; Klick daneben wählt wie sonst Teil oder Haus
        if (m_houseMode == HouseMode::Roof && m_selected && !m_roofDebug && onRoofLeftDown()) {
            return;
        }
        // Block am Haus: Klick auf eine Ecke (oder die Mitte) wählt sie aus, daran erscheinen Pfeile.
        // Pfeil anklicken = nur in diese Richtung; ausgewählte Ecke/Mitte nochmal = frei; nächster Klick legt ab
        if (m_block && !m_block->debug) {
            if (m_block->grab >= 0) {
                dropBlock();
                return;
            }
            const int handle = blockHandleAt();
            if (handle >= kArrowA || (handle >= 0 && handle == m_block->sel)) {
                startGrab(handle);
            } else if (handle >= 0) {
                m_block->sel = handle;
                m_blockHover = blockHandleAt();
            }
            return; // solange der Block da ist, ändern Klicks daneben die Auswahl nicht
        }
        // Klick auf das ausgewählte geformte Haus: Teil darunter auswählen (für seine Höhe)
        if (m_selected && m_hovered == m_selected && m_hoveredPiece >= 0) {
            const HouseShape* shape = m_lots.shapeOf(m_selected->lot, m_selected->house);
            if (shape != nullptr && pieceCount(*shape) >= 2) {
                m_wing = static_cast<size_t>(m_hoveredPiece);
                return;
            }
        }
        // Verkehr: Fahrwege der ausgewählten Kreuzung, sonst Kreuzung oder Straße auswählen
        if (m_traffic && !m_hovered) {
            if (onJunctionLeftDown()) {
                return;
            }
            if (m_cursor) {
                if (const uint32_t node = m_traffic->junctionAt(*m_cursor, 2.0f)) {
                    setSelected(std::nullopt);
                    selectJunction(node);
                    return;
                }
                if (const uint32_t edge = m_roads.edgeAt(*m_cursor)) {
                    setSelected(std::nullopt);
                    selectRoad(edge);
                    return;
                }
            }
        }
        clearTrafficSelection();
        // Auswählen: Haus unter der Maus (oder nichts -> Auswahl aufheben)
        setSelected(m_hovered);
        return;
    }
    if (!m_cursor) {
        return;
    }
    const glm::vec2 point = m_snap.point;

    // Punkte anfassen: erst Ziehen verschiebt, Loslassen ohne Ziehen wird als normaler Klick nachgeholt
    const bool ctrl = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
    if (!m_replayClick && !doubleClick && (m_tool == Tool::Road || m_tool == Tool::Lot || m_tool == Tool::River)) {
        if (drawing()) {
            // Punkt der laufenden Zeichnung (beim Grundstück schließt der Startpunkt, den nicht anfassen)
            const size_t first = (m_tool == Tool::Lot && m_points.size() >= 3) ? 1 : 0;
            std::optional<size_t> hit;
            float best = std::max(m_snapRadius, 1.0f);
            for (size_t i = first; i < m_points.size(); ++i) {
                const float d = glm::distance(m_points[i], *m_cursor);
                if (d < best) {
                    best = d;
                    hit = i;
                }
            }
            if (hit) {
                if (ctrl) {
                    if (*hit < m_sharp.size()) {
                        m_sharp[*hit] = !m_sharp[*hit]; // Strg+Klick: rund <-> eckig
                    }
                    return;
                }
                m_pointGrab = hit;
                m_grabDragging = false;
                m_grabShift = shift;
                return;
            }
        } else if (m_tool == Tool::Road) {
            // Bestehende Straße: Knoten verschieben oder Straße zum Bogen ziehen
            if (const uint32_t node = m_roads.nodeAt(*m_cursor, std::max(m_snapRadius, 2.5f))) {
                m_roadGrab = RoadGrab{true, node, 0.0f, *m_cursor};
                m_grabDragging = false;
                m_grabShift = shift;
                return;
            }
            if (const uint32_t edgeId = m_roads.edgeAt(*m_cursor)) {
                const RoadNetwork::Edge* e = m_roads.edge(edgeId);
                m_roadGrab = RoadGrab{false, edgeId, closestPointOnPolyline(e->path, *m_cursor).arcLength, *m_cursor};
                m_grabDragging = false;
                m_grabShift = shift;
                return;
            }
        } else if (m_tool == Tool::Lot && ctrl) {
            if (auto corner = m_lots.cornerNear(*m_cursor, m_snapRadius)) {
                m_lots.toggleCurved(*corner, m_roads); // Strg+Klick auf Ecke: rund <-> eckig
                return;
            }
        }
    }

    switch (m_tool) {
    case Tool::District:
        if (m_districts == nullptr) {
            break;
        }
        if (!drawing() && !doubleClick) {
            if (auto c = m_districts->cornerNear(*m_cursor, std::max(m_snapRadius, 1.5f))) {
                m_districtDrag = std::array<size_t, 3>{c->id, c->part, c->index}; // Ecke verschieben
                m_districtSel = c->id;
                return;
            }
        }
        if (m_snap.kind == SnapKind::Start || (doubleClick && m_points.size() >= 3)) {
            finish();
            return;
        }
        if (m_points.empty() || glm::distance(m_points.back(), point) > 0.5f) {
            m_points.push_back(point);
            m_sharp.push_back(true);
        }
        break;

    case Tool::Transit:
        transitClick(*m_cursor, doubleClick);
        break;

    case Tool::Connect:
        m_connectClick = *m_cursor;
        break;

    case Tool::Utility:
        paintUtility(*m_cursor);
        m_painting = true;
        m_lastPaint = *m_cursor;
        break;

    case Tool::Road:
        if (doubleClick && m_points.size() >= 2) {
            finish();
            return;
        }
        if (m_points.empty() || glm::distance(m_points.back(), point) > 0.5f) {
            m_points.push_back(point);
            // Scharfe Ecke: mit Shift, oder an einer Grundstücksecke bzw. -kante entlang
            m_sharp.push_back(!nextCurved() || shift || m_snap.kind == SnapKind::AlignCorner || m_snap.kind == SnapKind::AlignEdge);
        }
        // Auf eine bestehende Straße geklickt: Straße endet dort
        if (m_points.size() >= 2 && (m_snap.kind == SnapKind::Road || m_snap.kind == SnapKind::Node)) {
            if (!finish()) {
                // Ungültig: den Punkt wieder wegnehmen, damit man weiterzeichnen kann
                m_points.pop_back();
                m_sharp.pop_back();
            }
        }
        break;

    case Tool::Lot:
        if (!drawing()) {
            if (auto corner = m_lots.cornerNear(*m_cursor, m_snapRadius)) {
                m_drag = corner; // bestehende Ecke verschieben
                return;
            }
        }
        if (m_snap.kind == SnapKind::Start || (doubleClick && m_points.size() >= 3)) {
            finish();
            return;
        }
        if (m_points.empty() || glm::distance(m_points.back(), point) > 0.3f) {
            m_points.push_back(point);
            m_sharp.push_back(!nextCurved());
        }
        break;

    case Tool::Nature:
        plantAt(*m_cursor);
        m_painting = true;
        break;

    case Tool::Terrain:
        if (m_terrain && afford(terrainPrice(m_brush))) { // Straßen und Grundstücke (mit 3 m Rand) bleiben, wie sie sind
            m_extraCost += terrainPrice(m_brush);
            m_terrain->raise(*m_cursor, m_brush, m_terrainDelta,
                             [&](glm::vec2 p) { return nearBuilt(p, m_roads, m_lots, 3.0f); });
        }
        break;

    case Tool::RiverFill:
        if (m_terrain && afford(fillPrice(m_brush))) {
            m_extraCost += fillPrice(m_brush);
            m_terrain->fillRiver(*m_cursor, m_brush);
            m_lastPaint = *m_cursor;
            m_painting = true;
        }
        break;

    case Tool::River:
        if (doubleClick && m_points.size() >= 2) {
            finish();
            return;
        }
        if (m_points.empty() || glm::distance(m_points.back(), point) > 1.0f) {
            m_points.push_back(point);
            m_sharp.push_back(!nextCurved());
        }
        break;

    case Tool::Demolish:
        if (m_nature.removeNear(*m_cursor, std::max(1.5f, m_snapRadius))) {
            break; // von Hand gesetzte Bäume zuerst
        }
        if (const uint32_t lot = m_lots.lotAt(*m_cursor)) {
            m_lots.remove(lot);
        } else if (m_roads.removeRoadAt(*m_cursor)) {
            m_lots.rebuildOutlines(m_roads);
        }
        break;

    case Tool::Circle:
        if (m_points.empty()) {
            m_points.push_back(*m_cursor); // Mitte
            m_sharp.push_back(true);
        } else if (buildCircle(m_circleKind, m_points[0], glm::distance(m_points[0], *m_cursor))) {
            m_points.clear();
            m_sharp.clear();
        }
        break;

    case Tool::None:
        break;
    }
}

void BuildTools::commitRoadEdit() {
    if (!m_roadPlan.ok || m_roadPlan.paths.empty()) {
        return; // rot: so nicht möglich, Straße bleibt, wie sie war
    }
    // Grundstücksecken, die am Rand einer Straße liegen, wandern mit
    auto onBoundary = [&](glm::vec2 p, float tol) -> std::optional<glm::vec2> {
        std::optional<glm::vec2> best;
        float bestD = tol;
        for (const RoadNetwork::Boundary& b : m_roads.boundaries()) {
            const ClosestPoint cp = closestPointOnPolyline(b.line, p);
            if (cp.distance < bestD) {
                bestD = cp.distance;
                best = cp.point;
            }
        }
        return best;
    };
    std::vector<LotCollection::CornerRef> attached;
    for (const auto& [id, lot] : m_lots.lots()) {
        for (size_t i = 0; i < lot.corners.size(); ++i) {
            if (onBoundary(lot.corners[i], 0.1f)) {
                attached.push_back({id, i});
            }
        }
    }
    const RoadNetwork::EditBackup before = m_roads.backup();
    m_roads.applyEdit(m_roadPlan);
    for (const LotCollection::CornerRef& ref : attached) {
        const glm::vec2 c = m_lots.lot(ref.lot)->corners[ref.index];
        const glm::vec2 moved = c + m_roads.displacement(before, c, 12.0f);
        const std::optional<glm::vec2> snapped = onBoundary(moved, 2.5f);
        m_lots.setCornerQuiet(ref, snapped ? *snapped : moved);
    }
    m_lots.rebuildOutlines(m_roads);
}

bool BuildTools::finish() {
    if (m_tool == Tool::Transit) {
        return finishTransit();
    }
    uint32_t placedLot = 0; // neues Grundstück mit normalen Häusern: danach gleich formen
    if (planTooExpensive()) {
        return false; // nicht genug Geld: Planung bleibt, Hinweis steht in problemText
    }
    if (m_tool == Tool::Road && m_points.size() >= 2) {
        // Nur gültige Straßen bauen (keine Überlagerung ohne Kreuzung)
        const RoadNetwork::RoadCheck check = m_roads.checkRoad(m_points, m_roadType, m_sharp, roadLanes(), roadSidewalk(), roadOneWay());
        if (!check.ok) {
            m_roadCheck = check;
            return false;
        }
        m_roads.addRoad(m_points, m_roadType, m_sharp, roadLanes(), roadSidewalk(), roadOneWay(), true, m_roadSpeed);
        // Grundstücke, durch die die Straße läuft, in Teile schneiden
        m_lots.cutByRoad(samplePath(m_points, m_sharp, 2.0f), roadBuildWidth() * 0.5f, m_roads);
        m_lots.rebuildOutlines(m_roads);
    } else if (m_tool == Tool::Lot && m_points.size() >= 3) {
        const std::vector<bool> curved = curvedCorners(m_sharp);
        if (lotRoadProblem(m_points, curved) || lotProblem(m_points, curved)) {
            return false; // nicht über Straßen und nicht ins Wasser bauen
        }
        const uint32_t id = m_lots.add(m_points, m_roads, -1, m_civic, curved);
        if (m_civic == CivicType::None && m_zone != Zone::None) {
            m_lots.setZone(id, m_zone, m_roads); // Zone: erst leer, Häuser kommen nach Nachfrage
        } else if (m_civic == CivicType::None) {
            placedLot = id;
        }
    } else if (m_tool == Tool::District && m_points.size() >= 3 && m_districts != nullptr) {
        const uint32_t id = m_districts->add(m_points);
        if (id == 0) {
            return false; // zu klein
        }
        m_districtSel = id; // gleich das Stadtteil-Fenster zeigen (Name, Regeln)
    } else if (m_tool == Tool::River && m_points.size() >= 2 && m_terrain) {
        // Fluss: weich durch die Punkte; nicht durch Grundstücke (Straßen werden zu Brücken)
        const Polyline path = samplePath(m_points, m_sharp, 2.0f);
        if (riverProblem(path)) {
            return false;
        }
        m_extraCost += riverPrice(polylineLength(path), m_riverHalfWidth);
        m_terrain->addRiver(path, m_riverHalfWidth);
    }
    m_points.clear();
    m_sharp.clear();
    m_roadCheck = {};

    // Grundstück gesetzt: größtes formbares Haus auswählen, damit man es gleich mit Kästen formen kann
    if (const Lot* lot = placedLot != 0 ? m_lots.lot(placedLot) : nullptr) {
        std::optional<HouseRef> best;
        float bestArea = 0.0f;
        for (uint32_t i = 0; i < lot->layout.houses.size(); ++i) {
            const LotLayout::House& h = lot->layout.houses[i];
            const float area = h.halfSize.x * h.halfSize.y;
            if (m_lots.canReshape(placedLot, i) && area > bestArea) {
                bestArea = area;
                best = HouseRef{placedLot, i};
            }
        }
        if (best) {
            setTool(Tool::None);
            select(*best);
        }
    }
    return true;
}

bool BuildTools::afford(double cost, std::string* problem) {
    if (canAfford(cost)) {
        m_moneyProblem.clear();
        return true;
    }
    m_moneyProblem = "Nicht genug Geld (kostet " + euro(cost * buildPriceFactor()) + ")";
    if (problem) {
        *problem = m_moneyProblem;
    }
    return false;
}

std::string BuildTools::problemText() const {
    if (drawing() && planTooExpensive()) {
        return "Nicht genug Geld (kostet etwa " + euro(m_planCost * buildPriceFactor()) + ")";
    }
    if (m_tool == Tool::Road && drawing() && !m_roadCheck.ok) {
        return m_roadCheck.reason;
    }
    if (m_tool == Tool::River && drawing() && m_riverProblem) {
        return "Der Fluss würde durch ein Grundstück fließen";
    }
    if (m_tool == Tool::Lot && drawing() && m_lotBlock) {
        return m_lotBlock->reason;
    }
    if (m_tool == Tool::Lot && drawing() && m_lotProblem) {
        return "Das Grundstück läge im Fluss: erst auffüllen (Wasser > Auffüllen)";
    }
    if (m_tool == Tool::None && m_selected && !m_shapeProblem.empty()) {
        return m_shapeProblem;
    }
    if (!m_moneyProblem.empty()) {
        return m_moneyProblem;
    }
    return {};
}

// ===========================================================================
// Anzeige
// ===========================================================================

std::string BuildTools::statusText() const {
    std::string text = baseStatusText();
    if (m_tool == Tool::Road || m_tool == Tool::Lot || m_tool == Tool::River) {
        text += m_curveMode ? "  |  Modus: KURVE (K wechselt, Strg = eckiger Punkt)"
                            : "  |  Modus: ECKIG (K wechselt, Strg = runder Punkt)";
    }
    return text;
}

double BuildTools::roadPlanPrice() const {
    return roadPricePerMeter(m_roadType, roadLanes() * (roadOneWay() ? 0.5 : 1.0), roadSidewalk());
}

std::string BuildTools::roadKindName() const {
    std::string n = roadTypeName(m_roadType);
    if (roadSidewalk()) {
        n += " mit Gehweg";
    }
    if (roadOneWay()) {
        n += " (Einbahnstraße, fährt in Zeichenrichtung)";
    }
    return n;
}

std::string BuildTools::baseStatusText() const {
    switch (m_tool) {
    case Tool::Transit: return transitStatus();
    case Tool::Connect: return "Anschluss: Straß" "enende (Sackgasse) oder Gleisende am Rand anklicken  |  Anschluss anklicken = entfernen";
    case Tool::District:
        return drawing() ? "Stadtteil: weiter Ecken klicken  |  Startpunkt / Enter / Rechtsklick = fertig  |  Rücktaste = zurück"
                         : "Stadtteil: Ecken klicken, um ihn zu umranden  |  Ecke ziehen = verschieben  |  Namen anklicken = Regeln";
    case Tool::Utility:
        if (m_utilityBit == RoadNetwork::kUtilityTram) {
            return m_utilityErase ? "Straßenbahngleise: Straße anklicken oder darüber ziehen = Gleise entfernen"
                                  : "Straßenbahngleise: Straße anklicken oder darüber ziehen = Gleise verlegen (25 €/m)  |  Bahnen fahren nur auf Gleisen";
        }
        return std::string(m_utilityBit == RoadNetwork::kUtilityWater ? "Wasserleitung" : "Stromleitung") +
               (m_utilityErase ? ": Straße anklicken oder darüber ziehen = Leitung entfernen"
                               : ": Straße anklicken oder darüber ziehen = Leitung verlegen  |  muss am Werk vorbeiführen");
    case Tool::Road: {
        const std::string type = roadKindName() + " (1 = Typ wechseln)";
        return drawing() ? type + ": weiter klicken, Punkt ziehen = verschieben  |  Enter / Rechtsklick = fertig  |  Rücktaste = zurück"
                         : type + ": Linksklick setzt Punkte  |  Straße oder Kreuzung anfassen und ziehen = verschieben";
    }
    case Tool::Lot:
        if (m_civic != CivicType::None) {
            return std::string(civicInfo(m_civic).name) +
                   (drawing() ? ": weitere Ecken  |  Klick auf Startpunkt / Enter = fertig  |  Rücktaste = Ecke zurück"
                              : ": Fläche markieren (Linksklick setzt Ecken)  |  je größer, desto größer das Gebäude");
        }
        return drawing() ? "Grundstück: weitere Ecken  |  Klick auf Startpunkt / Enter = fertig  |  Rücktaste = Ecke zurück"
                         : "Grundstück: Linksklick setzt Ecken  |  Ecke ziehen = verschieben, Strg+Klick = rund/eckig";
    case Tool::Demolish:
        return "Abreißen: Baum, Grundstück oder Straße anklicken";
    case Tool::Nature:
        return "Natur: Klick setzt einen Baum, Ziehen verteilt viele";
    case Tool::Terrain:
        return m_terrainDelta > 0 ? "Gelände: Klick hebt um eine Stufe (1,5 m)  |  Straßen und Grundstücke bleiben"
                                  : "Gelände: Klick senkt um eine Stufe (1,5 m)  |  Straßen und Grundstücke bleiben";
    case Tool::RiverFill:
        return "Auffüllen: Klicken oder über den Fluss ziehen, dort wird Land";
    case Tool::River:
        return drawing() ? "Fluss: weiter klicken  |  Enter / Rechtsklick = fertig  |  Rücktaste = zurück"
                         : "Fluss: Linksklick setzt Punkte, der Fluss fließt in Zeichenrichtung  |  Straßen werden zu Brücken";
    case Tool::Circle: {
        const char* name = m_circleKind == CircleKind::Roundabout ? "Kreisverkehr"
                           : m_circleKind == CircleKind::Star     ? "Sternplatz"
                                                                  : "Runder Platz";
        if (!drawing()) {
            return std::string(name) + ": Linksklick setzt die Mitte";
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), "%s: Maus = Größe (%.0f m)  |  Klick = bauen  |  Esc = abbrechen", name,
                      m_cursor ? planCircle(m_circleKind, m_points[0], glm::distance(m_points[0], *m_cursor)).radius
                               : 0.0f);
        return buf;
    }
    case Tool::None:
        break;
    }
    if (m_selected && m_houseMode == HouseMode::Windows && m_lots.canEditFacade(m_selected->lot, m_selected->house)) {
        if (m_windowDrag) {
            switch (m_windowDrag->handle) {
            case kWinSide: return "Fenster zur Seite: Klick (oder Loslassen) = ablegen, rastet unter/über anderen Fenstern ein  |  Esc = zurück";
            case kWinUp: return "Fenster hoch/runter: Klick (oder Loslassen) = ablegen, rastet auf Höhe anderer Fenster ein  |  Esc = zurück";
            case kWinSize: return "Größe: Ecke ziehen = breiter/höher, rastet bei normaler Größe ein  |  Klick (oder Loslassen) = fertig  |  Esc = zurück";
            default: return "Fenster frei verschieben: Klick (oder Loslassen) = ablegen  |  Esc = zurück";
            }
        }
        if (m_addKind) {
            return "Neues Fenster: auf die Wand klicken = setzen (auch mehrere nacheinander)  |  Esc / Rechtsklick = fertig";
        }
        if (m_windowSel) {
            return "Fenster: rot = zur Seite, blau = hoch/runter, grüner Würfel = Größe, nochmal anklicken = frei  |  Entf = entfernen  |  Esc = abwählen";
        }
        return "Fenster: anklicken = auswählen  |  \"Neues Fenster\" im Hausfenster  |  Esc = Haus abwählen";
    }
    if (m_selected && m_houseMode == HouseMode::Deco && m_lots.canEditFacade(m_selected->lot, m_selected->house)) {
        switch (m_decoTool) {
        case DecoTool::IvyBrush: return "Efeu malen: Maustaste gedrückt halten und über die Wand ziehen (wächst um Fenster herum)  |  Esc = Haus abwählen";
        case DecoTool::IvyGrow: return "Efeu wachsen lassen: auf die Wand klicken, er rankt von dort nach oben  |  Esc = Haus abwählen";
        case DecoTool::Icicles: return "Eiszapfen: auf die Wand klicken, rasten über Fenstern und an der Oberkante ein  |  Esc = Haus abwählen";
        case DecoTool::Flowerbox: return "Blumenkasten: auf die Wand klicken, rastet unter Fenstern ein  |  Esc = Haus abwählen";
        case DecoTool::Eraser: return "Radierer: gedrückt halten und über Efeu, Eiszapfen, Blumenkästen ziehen  |  Esc = Haus abwählen";
        }
    }
    if (m_selected && m_houseMode == HouseMode::Roof && m_lots.canEditFacade(m_selected->lot, m_selected->house)) {
        if (m_roofMoving) {
            return "Aufbau verschieben: auf die neue Stelle auf dem Dach klicken  |  Esc / Rechtsklick = zurück";
        }
        if (m_roofAdd) {
            return "Neuer Aufbau: aufs Dach klicken = setzen (auch mehrere nacheinander)  |  Esc / Rechtsklick = fertig";
        }
        if (m_roofSel) {
            return "Aufbau ausgewählt: nochmal anklicken = verschieben  |  Entf = entfernen  |  Esc = abwählen";
        }
        return "Dach: Form und Deckung im Hausfenster  |  Gaube/Schornstein/Dachfenster anklicken = auswählen  |  Klick auf einen Teil = nur sein Dach";
    }
    if (m_selected && m_lots.canReshape(m_selected->lot, m_selected->house)) {
        if (m_block) {
            switch (m_block->grab) {
            case kArrowA:
            case kArrowB:
                return "Entlang des Pfeils verschieben: Klick (oder Loslassen) = ablegen, rastet an Hausecken ein  |  Esc = zurück";
            case kArrowUp:
                return "Höhe: Maus hoch / runter = Geschosse  |  Klick (oder Loslassen) = fertig  |  Esc = zurück";
            case kRotate:
                return "Drehen: rastet alle 5° und an der Hausrichtung ein  |  Klick (oder Loslassen) = fertig  |  Esc = zurück";
            case 4:
                return "Block frei verschieben: Klick = ablegen (rastet an Hausecken und -kanten ein)  |  Esc = zurück";
            case -1:
                break;
            default:
                return "Ecke frei verschieben: Klick = ablegen (rastet an Hausecken und rechten Winkeln ein)  |  Esc = zurück";
            }
            if (m_block->sel < 4) {
                return "Ecke gewählt: Pfeil anklicken oder ziehen = nur in diese Richtung  |  Ecke nochmal = frei  |  Esc = zurück zum Block";
            }
            return "Block: rote/grüne Pfeile = verschieben, blauer = Geschosse, Bögen = drehen  |  Ecke anklicken = Ecke bearbeiten  |  Esc = verwerfen";
        }
        const HouseShape* shape = m_lots.shapeOf(m_selected->lot, m_selected->house);
        if (shape != nullptr && pieceCount(*shape) >= 2) {
            if (selectedWing()) {
                return "Teil ausgewählt: Höhe im Hausfenster ändern  |  Klick = anderer Teil  |  Esc = abwählen";
            }
            return "Haus formen: \"Neuer Block\" im Hausfenster  |  Klick auf einen Teil = seine Höhe  |  Esc = abwählen";
        }
        return "Haus formen: \"Neuer Block\" im Hausfenster  |  Klick = anderes Haus  |  Esc = abwählen";
    }
    return "Auswählen: Haus anklicken";
}

MeshData BuildTools::buildPreview() const {
    MeshData mesh;
    m_previewSlots.clear();

    // Rahmen um ausgewähltes (gold) und überfahrenes (hell) Haus
    auto outlineHouse = [&](const HouseRef& ref, float width, glm::vec3 color, float margin) {
        if (LotCollection::isBlock(ref.house)) {
            // Block des Blockrands: Rahmen entlang seines Grundrisses (folgt Kurven und spitzen Ecken)
            const Lot* lot = m_lots.lot(ref.lot);
            const size_t b = LotCollection::blockIndex(ref.house);
            if (lot == nullptr || b >= lot->layout.blocks.size()) {
                return;
            }
            for (const LotCollection::HouseHit& h : m_lots.houseHits()) {
                if (h.lot != ref.lot || h.house != ref.house) {
                    continue;
                }
                const Polyline ring = insetPolygon(lot->layout.blocks[b].outline, -margin);
                if (ring.size() < 3) {
                    return;
                }
                appendRing(mesh, closed(ring), width, h.baseY + 0.06f, color);
                for (size_t i = 0; i < ring.size(); ++i) {
                    const glm::vec2 prev = ring[(i + ring.size() - 1) % ring.size()];
                    const glm::vec2 next = ring[(i + 1) % ring.size()];
                    const glm::vec2 d0 = ring[i] - prev;
                    const glm::vec2 d1 = next - ring[i];
                    // Pfosten nur an echten Ecken (nicht an jedem Kurvenpunkt)
                    if (glm::length(d0) > 1e-3f && glm::length(d1) > 1e-3f &&
                        glm::dot(glm::normalize(d0), glm::normalize(d1)) < 0.8f) {
                        appendBox(mesh, toWorld(ring[i], h.baseY + 0.6f), glm::vec3(width, 1.2f, width), color);
                    }
                }
                return;
            }
            return;
        }
        if (const HouseShape* shape = m_lots.shapeOf(ref.lot, ref.house)) {
            // geformtes Haus: ein Rahmen um den ganzen Grundriss statt je Flügel
            std::optional<float> baseY;
            for (const LotCollection::HouseHit& h : m_lots.houseHits()) {
                if (h.lot == ref.lot && h.house == ref.house) {
                    baseY = baseY ? std::min(*baseY, h.baseY) : h.baseY;
                }
            }
            if (!baseY) {
                return;
            }
            if (shape->blocks.empty() && shape->cuts.empty()) {
                appendShapeOutline(mesh, *shape, margin, width, *baseY + 0.06f, color, true);
                return;
            }
            // mit Blöcken oder schrägen Schnitten: ein Rahmen je Teil
            for (size_t k = 0; k < pieceCount(*shape); ++k) {
                for (const std::vector<glm::vec2>& poly : piecePolygons(*shape, k)) {
                    appendRing(mesh, closed(pieceRing(*shape, poly, margin)), width, *baseY + 0.06f, color);
                }
            }
            return;
        }
        for (const LotCollection::HouseHit& h : m_lots.houseHits()) {
            if (h.lot != ref.lot || h.house != ref.house) {
                continue;
            }
            const glm::vec2 ex = h.axisX * (h.halfSize.x + margin);
            const glm::vec2 ey = h.axisY * (h.halfSize.y + margin);
            const Polyline ring{h.center - ex - ey, h.center + ex - ey, h.center + ex + ey, h.center - ex + ey,
                                h.center - ex - ey};
            appendRibbon(mesh, ring, width, h.baseY + 0.06f, color);
            // kleine Pfosten an den Ecken, damit man die Auswahl auch von weitem sieht
            for (size_t i = 0; i < 4; ++i) {
                appendBox(mesh, toWorld(ring[i], h.baseY + 0.6f), glm::vec3(width, 1.2f, width), color);
            }
        }
    };
    if (m_hovered && m_hovered != m_selected) {
        outlineHouse(*m_hovered, 0.25f, glm::vec3(1.0f, 0.95f, 0.8f), 0.5f);
    }
    if (m_selected) {
        outlineHouse(*m_selected, 0.45f, glm::vec3(1.0f, 0.78f, 0.25f), 0.6f);
    }
    // Ausgewählter Teil: türkiser Rahmen am Boden und über dem Dach, dünne Pfosten an den Ecken
    if (const std::optional<size_t> wing = selectedWing(); wing && !m_block) {
        const HouseShape* shape = m_lots.shapeOf(m_selected->lot, m_selected->house);
        std::optional<glm::vec2> heights;
        for (const LotCollection::HouseHit& h : m_lots.houseHits()) {
            if (h.lot == m_selected->lot && h.house == m_selected->house && h.piece == static_cast<int>(*wing)) {
                heights = heights ? glm::vec2(std::min(heights->x, h.baseY), std::max(heights->y, h.topY))
                                  : glm::vec2(h.baseY, h.topY);
            }
        }
        if (heights) {
            const glm::vec3 col(0.25f, 0.9f, 0.95f);
            const float y0 = heights->x + 0.1f;
            const float y1 = heights->y + 0.4f;
            for (const std::vector<glm::vec2>& poly : piecePolygons(*shape, *wing)) {
                const Polyline ring = pieceRing(*shape, poly, 0.3f);
                appendRing(mesh, closed(ring), 0.3f, y0, col);
                appendRing(mesh, closed(ring), 0.18f, y1, col);
                for (glm::vec2 c : ring) {
                    appendBox(mesh, toWorld(c, (y0 + y1) * 0.5f), glm::vec3(0.12f, y1 - y0, 0.12f), col);
                }
            }
        }
    }

    // Block: Rand unten und oben, Pfosten mit Griffen an den Ecken, Kreuz in der Mitte (ganzer Block);
    // an der Auswahl (Ecke oder Mitte) Pfeile: rot/grün entlang der Kanten, blau nach oben, lila Bögen zum Drehen
    if (m_block && m_selected) {
        const glm::vec2 h = blockHeights();
        const float y0 = h.x + 0.08f;
        const float y1 = h.y + 0.4f;
        const float s = gizmoScale();
        const glm::vec3 line = blockColor(m_blockAdd.ok, m_blockCut.ok);
        const glm::vec3 handle(1.0f, 1.0f, 1.0f);
        const glm::vec3 chosen(1.0f, 0.62f, 0.15f); // ausgewählte Ecke/Mitte (daran hängen die Pfeile)
        const Polyline ring(m_block->corners.begin(), m_block->corners.end());
        appendRing(mesh, closed(ring), 0.16f * s, y0, line);
        appendRing(mesh, closed(ring), 0.12f * s, y1, line);
        const int active = m_block->grab >= 0 ? m_block->grab : m_blockHover;
        auto handleColor = [&](int i) { return i == active ? kGizmoActive : (i == m_block->sel ? chosen : handle); };
        for (size_t i = 0; i < 4; ++i) {
            const glm::vec2 c = m_block->corners[i];
            const int id = static_cast<int>(i);
            const glm::vec3 col = handleColor(id);
            const float w = (id == active || id == m_block->sel ? 0.3f : 0.2f) * s;
            appendBox(mesh, toWorld(c, (y0 + y1) * 0.5f), glm::vec3(w, y1 - y0, w), col);
            appendBox(mesh, toWorld(c, y1), glm::vec3(w * 2.4f), col);
            appendBox(mesh, toWorld(c, y0 + w * 1.2f), glm::vec3(w * 2.4f), col);
        }
        const glm::vec2 mid = blockMid(m_block->corners);
        const glm::vec3 midCol = handleColor(4);
        for (float y : {y0 + 0.05f, y1}) {
            appendBox(mesh, toWorld(mid, y), glm::vec3(1.4f * s, 0.12f, 0.28f * s), midCol);
            appendBox(mesh, toWorld(mid, y), glm::vec3(0.28f * s, 0.12f, 1.4f * s), midCol);
        }

        // Pfeile (beim Ziehen nur der gezogene, dazu eine dünne Führungslinie)
        const float w = 0.2f * s;
        const bool dragging = m_block->grab >= kArrowA;
        if (m_block->grab == kArrowA || m_block->grab == kArrowB) {
            const glm::vec2 d = m_block->grabDir * 40.0f;
            appendRibbon(mesh, Polyline{m_block->grabStart - d, m_block->grabStart + d}, 0.06f * s, m_block->grabY,
                         kGizmoActive);
        }
        for (const Gizmo& g : blockGizmos()) {
            if (dragging && g.id != m_block->grab) {
                continue;
            }
            const glm::vec3 col = g.id == active ? kGizmoActive : g.color;
            if (g.id != kRotate) {
                appendArrow(mesh, g.path.front(), g.path.back(), w, col);
                continue;
            }
            // Bogen mit Spitzen an beiden Enden (drehen geht in beide Richtungen)
            const size_t n = g.path.size();
            const float y = g.path.front().y;
            auto flat = [&](size_t k) { return glm::vec2(g.path[k].x, g.path[k].z); };
            for (size_t k = 0; k + 1 < n; ++k) {
                appendBeam(mesh, flat(k), flat(k + 1), y, w, col);
            }
            appendHead(mesh, flat(n - 1), unitOr(flat(n - 1) - flat(n - 2), glm::vec2(1.0f, 0.0f)), y, w, col);
            appendHead(mesh, flat(0), unitOr(flat(0) - flat(1), glm::vec2(1.0f, 0.0f)), y, w, col);
        }
    }

    // Fenster-Werkzeug: Rahmen um das Fenster unter der Maus (hell) und das ausgewählte (orange),
    // beim Verschieben/Größe ändern gelb an der neuen Stelle, neues Fenster grün; Pfeile am ausgewählten
    if (const FacadeReport* r = m_houseMode == HouseMode::Windows ? facadeReport() : nullptr) {
        const float s = gizmoScale();
        const float fw = 0.07f * s;
        if (m_windowHover >= 0 && static_cast<size_t>(m_windowHover) < r->openings.size() && !m_windowDrag && !m_addKind) {
            const FacadeOpening& o = r->openings[static_cast<size_t>(m_windowHover)];
            appendFrame(mesh, windowCorners(o.window, glm::vec3(o.halfWidth, o.bottom, o.top), r->baseY, 0.1f), fw,
                        glm::vec3(1.0f, 0.97f, 0.85f));
        }
        if (const std::optional<size_t> sel = resolveWindow()) {
            const FacadeOpening& o = r->openings[*sel];
            appendFrame(mesh, windowCorners(o.window, glm::vec3(o.halfWidth, o.bottom, o.top), r->baseY, 0.12f),
                        fw * 1.3f, m_windowDrag ? glm::vec3(0.75f, 0.55f, 0.3f) : glm::vec3(1.0f, 0.62f, 0.15f));
        }
        if (m_windowDrag) {
            appendFrame(mesh, windowCorners(m_windowDrag->now, scaledSize(m_windowDrag->start, m_windowDrag->now), r->baseY, 0.14f),
                        fw * 1.3f, kGizmoActive);
        }
        if (m_addGhost) {
            appendFrame(mesh, windowCorners(*m_addGhost, m_addSize, r->baseY, 0.12f), fw * 1.3f, glm::vec3(0.45f, 0.9f, 0.55f));
        }
        const int active = m_windowDrag ? m_windowDrag->handle : m_windowHandle;
        for (const Gizmo& g : windowGizmos()) {
            if (m_windowDrag && g.id != m_windowDrag->handle) {
                continue; // beim Ziehen nur der gezogene Griff
            }
            const glm::vec3 col = g.id == active ? kGizmoActive : g.color;
            if (g.id == kWinSize) {
                appendBox(mesh, g.path.front(), glm::vec3(0.32f * s), col);
            } else {
                appendArrow3(mesh, g.path.front(), g.path.back(), 0.09f * s, col);
            }
        }
    }

    // Deko-Werkzeug: Pinselkreis (grün Efeu, rot Radierer) bzw. Pfeil (Efeu wächst) an der Wand,
    // Eiszapfen / Blumenkasten an der Stelle, an der sie hinkommen
    if (const FacadeReport* r = m_houseMode == HouseMode::Deco ? facadeReport() : nullptr; r != nullptr && m_decoHit) {
        const float s = gizmoScale();
        const glm::vec2 t2 = wallTangent(m_decoHit->normal);
        const glm::vec3 t3(t2.x, 0.0f, t2.y);
        const glm::vec3 n3(m_decoHit->normal.x, 0.0f, m_decoHit->normal.y);
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::vec3 at = glm::vec3(m_decoHit->pos.x, r->baseY + m_decoHit->y, m_decoHit->pos.y) + n3 * 0.15f;
        if (m_decoTool == DecoTool::IvyBrush || m_decoTool == DecoTool::Eraser) {
            const glm::vec3 col = m_decoTool == DecoTool::Eraser ? glm::vec3(0.95f, 0.35f, 0.3f) : glm::vec3(0.4f, 0.85f, 0.4f);
            const int segments = 24;
            for (int k = 0; k < segments; ++k) {
                const float a0 = 6.2831853f * static_cast<float>(k) / segments;
                const float a1 = 6.2831853f * static_cast<float>(k + 1) / segments;
                appendBar(mesh, at + (t3 * std::cos(a0) + up * std::sin(a0)) * m_decoBrush,
                          at + (t3 * std::cos(a1) + up * std::sin(a1)) * m_decoBrush, 0.04f * s, col);
            }
        } else if (m_decoTool == DecoTool::IvyGrow) {
            appendArrow3(mesh, at, at + up * (1.4f * s), 0.09f * s, glm::vec3(0.4f, 0.85f, 0.4f));
        } else if (m_decoGhost) {
            const FacadeDeco& d = *m_decoGhost;
            const glm::vec3 p = glm::vec3(d.pos.x, r->baseY + d.y, d.pos.y) + n3 * 0.15f;
            if (d.kind == DecoKind::Icicles) {
                const float half = 0.6f * d.scale;
                const glm::vec3 col(0.7f, 0.9f, 1.0f);
                appendBar(mesh, p - t3 * half, p + t3 * half, 0.05f, col);
                const int spikes = std::max(3, static_cast<int>(d.scale * 6.0f));
                for (int k = 0; k < spikes; ++k) {
                    const float u = -half + (2.0f * half) * (static_cast<float>(k) + 0.5f) / static_cast<float>(spikes);
                    const float len = 0.25f + 0.2f * static_cast<float>((k * 7) % 3);
                    appendSpike(mesh, p + t3 * u, p + t3 * u - up * len, 0.05f, col);
                }
            } else {
                const float half = 0.55f * d.scale;
                appendBar(mesh, p - t3 * half + up * 0.1f, p + t3 * half + up * 0.1f, 0.2f, glm::vec3(0.62f, 0.42f, 0.25f));
                appendBar(mesh, p - t3 * half + up * 0.25f, p + t3 * half + up * 0.25f, 0.12f, glm::vec3(0.95f, 0.45f, 0.55f));
            }
        }
    }

    // Dach-Werkzeug: Ring um den Aufbau unter der Maus (hell) und den ausgewählten (orange),
    // beim Verschieben gelb an der neuen Stelle, neuer Aufbau grün (jeweils in der Dachfläche)
    if (const FacadeReport* r = m_houseMode == HouseMode::Roof ? facadeReport() : nullptr) {
        const float s = gizmoScale();
        auto ring = [&](glm::vec3 c, glm::vec3 n, float radius, float width, glm::vec3 col) {
            const glm::vec3 nn = glm::normalize(n);
            const glm::vec3 u = glm::normalize(glm::cross(nn, std::abs(nn.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
            const glm::vec3 v = glm::cross(nn, u);
            const int segments = 28;
            for (int k = 0; k < segments; ++k) {
                const float a0 = 6.2831853f * static_cast<float>(k) / segments;
                const float a1 = 6.2831853f * static_cast<float>(k + 1) / segments;
                appendBar(mesh, c + (u * std::cos(a0) + v * std::sin(a0)) * radius,
                          c + (u * std::cos(a1) + v * std::sin(a1)) * radius, width, col);
            }
        };
        if (m_roofHover >= 0 && static_cast<size_t>(m_roofHover) < r->roofItems.size()) {
            const RoofItemInfo& it = r->roofItems[static_cast<size_t>(m_roofHover)];
            ring(it.pos, {0, 1, 0}, it.radius, 0.06f * s, glm::vec3(1.0f, 0.97f, 0.85f));
        }
        if (const std::optional<size_t> sel = resolveRoofItem()) {
            const RoofItemInfo& it = r->roofItems[*sel];
            const glm::vec3 col = m_roofMoving ? glm::vec3(0.75f, 0.55f, 0.3f) : glm::vec3(1.0f, 0.62f, 0.15f);
            ring(it.pos, {0, 1, 0}, it.radius + 0.1f, 0.09f * s, col);
            appendArrow3(mesh, it.pos + glm::vec3(0.0f, it.radius + 1.4f * s, 0.0f), it.pos + glm::vec3(0.0f, it.radius + 0.2f, 0.0f),
                         0.08f * s, col); // Pfeil von oben zeigt auf die Auswahl
        }
        if (m_roofGhost) {
            const glm::vec3 col = m_roofMoving ? kGizmoActive : glm::vec3(0.45f, 0.9f, 0.55f);
            const glm::vec3 p = m_roofGhost->pos + m_roofGhost->normal * 0.25f;
            ring(p, m_roofGhost->normal, 0.8f, 0.08f * s, col);
            appendArrow3(mesh, p, p + m_roofGhost->normal * (1.2f * s), 0.08f * s, col);
        }
    }

    // Verkehr: ausgewählte Straße umranden, an der ausgewählten Kreuzung die Fahrwege als farbige Pfeile
    if (m_traffic && m_tool == Tool::None && m_roadSel != 0) {
        if (const RoadNetwork::Edge* e = m_roads.edge(m_roadSel)) {
            // in kurzen Stücken, jedes in der Höhe der Fahrbahn an seiner Stelle
            Polyline center;
            for (size_t i = 0; i + 1 < e->path.size(); ++i) {
                const float len = glm::distance(e->path[i], e->path[i + 1]);
                const int n = std::max(1, static_cast<int>(std::ceil(len / 2.0f)));
                for (int k = 0; k < n; ++k) {
                    center.push_back(glm::mix(e->path[i], e->path[i + 1], static_cast<float>(k) / static_cast<float>(n)));
                }
            }
            center.push_back(e->path.back());
            for (float side : {-1.0f, 1.0f}) {
                const Polyline rim = offsetPolyline(center, side * (e->width * 0.5f - 0.45f));
                float arc = 0.0f;
                for (size_t i = 0; i + 1 < rim.size() && i + 1 < center.size(); ++i) {
                    const float y = m_roads.heightOnEdge(m_roadSel, arc) + RoadNetwork::kRoadHeight + 0.12f;
                    appendRibbon(mesh, Polyline{rim[i], rim[i + 1]}, 0.45f, y, glm::vec3(0.95f, 0.50f, 0.36f));
                    arc += glm::distance(center[i], center[i + 1]);
                }
            }
        }
    }
    if (m_traffic && m_tool == Tool::None && m_junction != 0) {
        static const glm::vec3 kApproach[8] = {
            {0.93f, 0.33f, 0.28f}, {0.22f, 0.52f, 0.95f}, {0.28f, 0.78f, 0.38f}, {0.98f, 0.72f, 0.16f},
            {0.66f, 0.38f, 0.90f}, {0.18f, 0.78f, 0.82f}, {0.95f, 0.47f, 0.72f}, {0.58f, 0.72f, 0.22f}};
        const auto arrows = m_traffic->arrows(m_junction, m_phase);
        const auto handles = m_traffic->handles(m_junction);
        const auto lighten = [](glm::vec3 c) { return glm::mix(c, glm::vec3(1.0f), 0.45f); };
        // Pfeil entlang eines Wegs: Band und flache Spitze am Ende
        const auto pathArrow = [&](const Polyline& path, float y, float w, glm::vec3 col) {
            const float len = polylineLength(path);
            const float headLen = w * kHeadLength;
            if (len < headLen + 0.2f) {
                return;
            }
            const Polyline body = trimEnd(path, headLen);
            appendRibbon(mesh, body, w, y, col);
            const glm::vec2 base = body.back();
            const glm::vec2 dir = glm::normalize(path.back() - base);
            appendHead(mesh, base, dir, y, w, col);
        };
        // Gesperrte und rote zuerst (unten), dann die freien, zuletzt der unter der Maus
        for (int pass = 0; pass < 3; ++pass) {
            for (size_t i = 0; i < arrows.size(); ++i) {
                const JunctionArrow& a = arrows[i];
                const bool hover = static_cast<int>(i) == m_arrowHover;
                const bool active = m_phase >= 0 ? (a.enabled && a.green) : a.enabled;
                const int want = hover ? 2 : active ? 1 : 0;
                if (want != pass) {
                    continue;
                }
                glm::vec3 col;
                float w = 0.34f;
                if (m_phase >= 0) {
                    col = !a.enabled ? glm::vec3(0.55f) : a.green ? glm::vec3(0.22f, 0.82f, 0.32f) : glm::vec3(0.86f, 0.22f, 0.2f);
                    w = a.green ? 0.36f : 0.2f;
                } else if (a.enabled) {
                    col = kApproach[a.approach % 8];
                } else {
                    col = glm::vec3(0.55f, 0.55f, 0.58f);
                    w = 0.2f;
                }
                if (hover) {
                    col = lighten(col);
                    w *= 1.45f;
                }
                const float y = a.height + 0.12f + 0.006f * static_cast<float>(pass * 8 + (a.approach % 8));
                pathArrow(a.path, y, w, col);
                if (!a.enabled && m_phase < 0) {
                    // gesperrt: rotes Kreuz in der Mitte
                    const Polyline mid = trimEnd(trimStart(a.path, a.tail), a.head);
                    const glm::vec2 p = mid.empty() ? a.path[a.path.size() / 2] : mid[mid.size() / 2];
                    const float s = hover ? 0.75f : 0.55f;
                    const glm::vec3 red(0.86f, 0.2f, 0.18f);
                    appendRibbon(mesh, Polyline{p + glm::vec2(-s, -s), p + glm::vec2(s, s)}, 0.18f, y + 0.02f, red);
                    appendRibbon(mesh, Polyline{p + glm::vec2(-s, s), p + glm::vec2(s, -s)}, 0.18f, y + 0.02f, red);
                }
            }
        }
        // Anfasser: Spurenden (Farbe der Zufahrt) und beim Ziehen die Spuranfänge
        if (m_phase < 0) {
            for (size_t i = 0; i < handles.size(); ++i) {
                const LaneHandle& h = handles[i];
                const bool hover = static_cast<int>(i) == m_handleHover;
                const bool dragFrom = static_cast<int>(i) == m_laneDrag;
                if (!h.incoming && m_laneDrag < 0) {
                    continue;
                }
                glm::vec3 col = h.incoming ? kApproach[h.approach % 8] : glm::vec3(0.95f);
                float s = h.incoming ? 0.75f : 0.65f;
                if (hover || dragFrom) {
                    col = h.incoming ? lighten(col) : glm::vec3(1.0f, 0.85f, 0.25f);
                    s *= 1.35f;
                }
                appendBox(mesh, toWorld(h.position, h.height + 0.12f + s * 0.5f), glm::vec3(s, s, s), col);
            }
            if (m_laneDrag >= 0 && m_laneDrag < static_cast<int>(handles.size())) {
                const LaneHandle& from = handles[static_cast<size_t>(m_laneDrag)];
                glm::vec2 end = m_cursor ? *m_cursor : from.position;
                if (m_handleHover >= 0 && m_handleHover < static_cast<int>(handles.size())) {
                    end = handles[static_cast<size_t>(m_handleHover)].position;
                }
                pathArrow(Polyline{from.position, end}, from.height + 0.3f, 0.3f, glm::vec3(1.0f, 0.85f, 0.25f));
            }
        }
    }

    if (!m_cursor) {
        return noSnow(std::move(mesh));
    }

    const float markerScale = std::clamp(m_snapRadius / 1.5f, 1.0f, 6.0f);
    auto marker = [&](glm::vec2 p, glm::vec3 color, float size) {
        const float s = size * markerScale;
        appendBox(mesh, toWorld(p, s * 0.5f + 0.2f + (m_terrain ? m_terrain->heightAt(p) : 0.0f)), glm::vec3(s), color);
    };
    const bool aligned = m_snap.kind == SnapKind::AlignEdge || m_snap.kind == SnapKind::AlignCorner;
    const glm::vec3 cursorColor = m_snap.kind == SnapKind::None ? kMarkerFree
                                  : aligned                      ? kMarkerAligned
                                                                 : kMarkerSnapped;

    switch (m_tool) {
    case Tool::District: {
        // Gezeichneter Umriss als Band aus Pflöcken über dem Gelände, Ecken als Würfel
        const glm::vec3 col(0.95f, 0.55f, 0.15f);
        const auto groundY = [&](glm::vec2 p) {
            const std::optional<float> s = m_lots.surfaceAt(p);
            return std::max(s ? *s : 0.0f, m_terrain ? m_terrain->heightAt(p) : 0.0f);
        };
        std::vector<glm::vec2> pts = m_points;
        if (drawing() && m_snap.kind != SnapKind::Start) {
            pts.push_back(m_snap.point);
        }
        const size_t segs = pts.size() >= 3 ? pts.size() : (pts.size() >= 2 ? 1 : 0);
        for (size_t i = 0; i < segs; ++i) {
            const glm::vec2 a = pts[i];
            const glm::vec2 b = pts[(i + 1) % pts.size()];
            const float len = glm::distance(a, b);
            const float dash = 1.2f * markerScale;
            for (float s = 0.0f; s < len; s += dash * 2.0f) {
                const glm::vec2 p = a + (b - a) * ((s + dash * 0.5f) / std::max(len, 1e-3f));
                appendBox(mesh, toWorld(p, groundY(p) + 0.35f), glm::vec3(0.35f * markerScale, 0.3f, 0.35f * markerScale), col);
            }
        }
        for (glm::vec2 p : m_points) {
            marker(p, kMarkerPoint, 0.7f);
        }
        // Ecken der bestehenden Stadtteile (anfassen = verschieben)
        if (!drawing() && m_districts != nullptr) {
            for (const auto& [id, d] : m_districts->all()) {
                for (const Polyline& part : d.parts) {
                    for (glm::vec2 p : part) {
                        marker(p, id == m_districtSel ? kMarkerSnapped : kMarkerCurve, 0.6f);
                    }
                }
            }
        }
        marker(m_snap.point, cursorColor, 0.9f);
        break;
    }

    case Tool::Transit:
        transitPreview(mesh);
        marker(*m_cursor, glm::vec3(0.95f, 0.75f, 0.15f), 0.6f);
        break;

    case Tool::Connect:
        marker(*m_cursor, glm::vec3(0.25f, 0.75f, 0.45f), 0.9f);
        break;

    case Tool::Utility: {
        // Straße unter der Maus hervorheben (gelb = Strom, blau = Wasser, rot = entfernen)
        const glm::vec3 col = m_utilityErase ? kDemolish
                              : m_utilityBit == RoadNetwork::kUtilityTram  ? glm::vec3(0.55f, 0.55f, 0.6f)
                              : m_utilityBit == RoadNetwork::kUtilityWater ? glm::vec3(0.30f, 0.62f, 1.0f)
                                                                          : glm::vec3(1.0f, 0.82f, 0.15f);
        if (const uint32_t edgeId = m_roads.edgeAt(*m_cursor)) {
            const RoadNetwork::Edge* e = m_roads.edge(edgeId);
            appendRibbon(mesh, e->path, RoadNetwork::outerWidth(*e) + 0.4f, RoadNetwork::kRoadHeight + 0.05f, col);
        }
        marker(*m_cursor, col, 0.7f);
        break;
    }

    case Tool::Road: {
        // Straße wird gerade verschoben: neue Lage zeigen (rot = so nicht möglich)
        if (m_roadGrab && m_grabDragging) {
            for (const auto& [id, path] : m_roadPlan.paths) {
                const RoadNetwork::Edge* e = m_roads.edge(id);
                appendRibbon(mesh, path, e ? e->width : 7.0f, 0.12f, m_roadPlan.ok ? kPreviewRoad : kDemolish);
            }
            marker(*m_cursor, m_roadPlan.ok ? kMarkerSnapped : kDemolish, 1.0f);
            break;
        }
        // Nicht am Zeichnen: anfassbaren Knoten unter der Maus zeigen
        if (!drawing()) {
            if (const uint32_t node = m_roads.nodeAt(*m_cursor, std::max(m_snapRadius, 2.5f))) {
                marker(m_roads.nodePosition(node), kMarkerPoint, 1.1f);
            }
        }
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> sharp = m_sharp;
        pts.push_back(m_snap.point);
        sharp.push_back(false);
        if (pts.size() >= 2) {
            // Rot, wenn die Straße so nicht gebaut werden kann
            const Polyline planned = samplePath(pts, sharp, 2.0f);
            appendRibbon(mesh, planned, roadBuildWidth(), 0.09f, m_roadCheck.ok && !planTooExpensive() ? kPreviewRoad : kDemolish);
            if (roadOneWay()) {
                // Einbahnstraße: Pfeile in Fahrtrichtung (= Zeichenrichtung)
                const float total = polylineLength(planned);
                const glm::vec3 arrowCol(0.98f, 0.98f, 0.96f);
                for (float s = 4.0f; s + 3.0f < total; s += 9.0f) {
                    const Polyline piece = trimEnd(trimStart(planned, s), std::max(0.0f, total - s - 2.0f));
                    if (piece.size() < 2) {
                        continue;
                    }
                    appendRibbon(mesh, piece, 0.4f, 0.13f, arrowCol);
                    const glm::vec2 base = piece.back();
                    const glm::vec2 dir = glm::normalize(piece.back() - piece[piece.size() - 2]);
                    appendHead(mesh, base, dir, 0.13f, 0.4f, arrowCol);
                }
            }
        }
        if (!m_roadCheck.ok) {
            marker(m_roadCheck.problem, kDemolish, 1.4f); // Stelle des Problems
        }
        for (size_t i = 0; i < m_points.size(); ++i) { // runde Punkte blau, eckige wie bisher
            const bool round = i < m_sharp.size() && !m_sharp[i];
            marker(m_points[i], round ? kMarkerCurve : kMarkerPoint, round ? 0.75f : 0.6f);
        }
        marker(m_snap.point, cursorColor, 0.9f);
        break;
    }

    case Tool::Lot: {
        if (m_drag) {
            marker(m_snap.point, cursorColor, 0.9f);
            break;
        }
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> curved = curvedCorners(m_sharp);
        if (drawing() && m_snap.kind != SnapKind::Start) {
            pts.push_back(m_snap.point);
            curved.push_back(nextCurved());
        }
        if (pts.size() >= 3 && m_lotBlock) {
            // Gesperrt (über der Straße / Rand überschneidet sich): ganzer gezeichneter Umriss rot, keine Aufteilung
            const Polyline raw = LotCollection::computeOutline(pts, m_roads, curved);
            float lift = 0.0f;
            for (glm::vec2 p : raw) {
                lift = std::max(lift, m_terrain ? m_terrain->heightAt(p) : 0.0f);
            }
            if (raw.size() >= 3 && isSimplePolygon(raw)) {
                appendPolygon(mesh, raw, lift + LotCollection::kLotHeight + 0.06f, kBlockedLot);
            }
            appendRing(mesh, closed(raw), 0.35f * markerScale, lift + LotCollection::kLotHeight + 0.09f, kDemolish);
            marker(m_lotBlock->at, kDemolish, 1.4f);
            m_previewLift = lift;
        } else if (pts.size() >= 3) {
            const Polyline outline = m_lots.previewOutline(pts, m_roads, curved);
            // Vorschau über dem Gelände (am Hang auf der höchsten Stelle)
            float lift = 0.0f;
            for (glm::vec2 p : outline) {
                lift = std::max(lift, m_terrain ? m_terrain->heightAt(p) : 0.0f);
            }
            appendPolygon(mesh, outline, lift + LotCollection::kLotHeight + 0.06f, kPreviewLot);
            m_previewLift = lift;
            // Vorschau der Flächenaufteilung als Bodenmarkierung: Häuser, Gärten, Höfe, Hecken
            if (outline.size() >= 3) {
                glm::vec2 center(0.0f);
                for (glm::vec2 p : pts) {
                    center += p / static_cast<float>(pts.size());
                }
                // Aufteilung passend zur Stadt, zu der das Grundstück gehören wird (dicht oder normal)
                LotLayout layout =
                    layoutLot(outline, m_roads, 1u, layoutModeFor(m_lots.cityStyleFor(center, 1u)));
                if (m_civic != CivicType::None) {
                    layout = layoutCivic(outline, layout, m_civic, 1, 1u); // Grundriss des öffentlichen Gebäudes
                }
                const float y = lift + LotCollection::kLotHeight + 0.075f;
                for (const LotLayout::Patch& p : layout.green) {
                    if (p.outline.size() >= 3) {
                        appendPolygon(mesh, p.outline, y, p.courtyard ? glm::vec3(0.55f, 0.75f, 0.45f)
                                                                       : glm::vec3(0.45f, 0.70f, 0.35f));
                    }
                }
                for (const LotLayout::Hedge& h : layout.hedges) {
                    appendBox(mesh, toWorld(h.center, y + 0.01f), glm::vec3(h.halfSize.x * 2.0f, 0.02f, h.halfSize.y * 2.0f),
                              glm::vec3(0.25f, 0.45f, 0.20f));
                }
                for (const LotLayout::House& h : layout.houses) {
                    const glm::vec2 ex = h.axisX * h.halfSize.x;
                    const glm::vec2 ey = h.axisY * h.halfSize.y;
                    const Polyline rect{h.center - ex - ey, h.center + ex - ey, h.center + ex + ey, h.center - ex + ey};
                    appendPolygon(mesh, rect, y + 0.02f, buildingTypeColor(h.type));
                    // Innerer Rand: hier entstehen die Häuser (kräftige dunkle Linie)
                    appendRing(mesh, closed(rect), 0.28f, y + 0.03f, glm::vec3(0.12f, 0.11f, 0.10f));
                }
                // Blockrand: Häuser folgen der Form des Grundstücks
                for (const LotLayout::Block& b : layout.blocks) {
                    appendPolygon(mesh, b.outline, y + 0.02f, buildingTypeColor(b.type));
                    appendRing(mesh, closed(b.outline), 0.28f, y + 0.03f, glm::vec3(0.12f, 0.11f, 0.10f));
                }
                // Bauplätze im Garten: gestrichelter heller Rand, Symbol zeichnet die Oberfläche (previewSlots)
                for (const LotLayout::GardenSlot& g : layout.gardenSlots) {
                    const glm::vec2 ex = g.axisX * (g.halfSize.x - 0.15f);
                    const glm::vec2 ey = g.axisY * (g.halfSize.y - 0.15f);
                    const Polyline rect{g.center - ex - ey, g.center + ex - ey, g.center + ex + ey,
                                        g.center - ex + ey, g.center - ex - ey};
                    appendPolygon(mesh, Polyline(rect.begin(), rect.end() - 1), y + 0.012f, glm::vec3(0.62f, 0.82f, 0.52f));
                    appendDashedRing(mesh, rect, 0.22f, y + 0.035f, glm::vec3(0.98f, 0.97f, 0.92f), 0.9f, 0.55f);
                    m_previewSlots.push_back(g);
                }
            }
            appendRing(mesh, closed(outline), 0.35f * markerScale, lift + LotCollection::kLotHeight + 0.09f, kPreviewLine);
            if (m_lotProblem) {
                marker(*m_lotProblem, kDemolish, 1.4f);
            }
        } else if (pts.size() == 2) {
            const float lift = m_terrain ? std::max(m_terrain->heightAt(pts[0]), m_terrain->heightAt(pts[1])) : 0.0f;
            appendRibbon(mesh, pts, 0.35f * markerScale, lift + LotCollection::kLotHeight + 0.09f,
                         m_lotBlock || planTooExpensive() ? kDemolish : kPreviewLine);
            if (m_lotBlock) {
                marker(m_lotBlock->at, kDemolish, 1.4f);
            }
        }
        for (size_t i = 0; i < m_points.size(); ++i) { // runde Punkte blau, eckige wie bisher
            const bool round = i < m_sharp.size() && !m_sharp[i];
            marker(m_points[i], round ? kMarkerCurve : kMarkerPoint, round ? 0.75f : 0.6f);
        }
        if (!drawing()) {
            // Ziehbare Ecke unter der Maus hervorheben
            if (auto corner = m_lots.cornerNear(*m_cursor, m_snapRadius)) {
                const Lot* lot = m_lots.lot(corner->lot);
                marker(lot->corners[corner->index], kMarkerPoint, 1.1f);
                break;
            }
        }
        marker(m_snap.point, cursorColor, 0.9f);
        break;
    }

    case Tool::Demolish: {
        if (const uint32_t lotId = m_lots.lotAt(*m_cursor)) {
            const Lot* lot = m_lots.lot(lotId);
            float top = LotCollection::kLotHeight;
            for (glm::vec2 p : lot->outline) {
                top = std::max(top, LotCollection::plateHeight(*lot, p));
            }
            appendRibbon(mesh, closed(lot->outline), 0.5f * markerScale, top + 0.09f, kDemolish);
        } else if (const uint32_t edgeId = m_roads.edgeAt(*m_cursor)) {
            const RoadNetwork::Edge* e = m_roads.edge(edgeId);
            appendRibbon(mesh, e->path, e->width + 0.4f, RoadNetwork::kRoadHeight + 0.05f, kDemolish);
        }
        marker(*m_cursor, kDemolish, 0.7f);
        break;
    }

    case Tool::Nature:
        marker(*m_cursor, glm::vec3(0.45f, 0.75f, 0.35f), 0.8f);
        break;

    case Tool::Terrain:
    case Tool::RiverFill: {
        // Pinselkreis auf dem Gelände (hell = heben, blau = senken, braun = auffüllen)
        const glm::vec3 col = m_tool == Tool::RiverFill ? glm::vec3(0.78f, 0.58f, 0.38f)
                              : m_terrainDelta > 0     ? glm::vec3(1.0f, 0.95f, 0.80f)
                                                       : glm::vec3(0.45f, 0.70f, 1.0f);
        const int segs = 56;
        for (int i = 0; i < segs; ++i) {
            const float a0 = 6.2831853f * static_cast<float>(i) / segs;
            const float a1 = 6.2831853f * static_cast<float>(i + 1) / segs;
            const glm::vec2 p0 = *m_cursor + glm::vec2(std::cos(a0), std::sin(a0)) * m_brush;
            const glm::vec2 p1 = *m_cursor + glm::vec2(std::cos(a1), std::sin(a1)) * m_brush;
            const float y = m_terrain ? std::max(m_terrain->heightAt(p0), m_terrain->heightAt(p1)) : 0.0f;
            appendRibbon(mesh, Polyline{p0, p1}, 0.3f, y + 0.12f, col);
        }
        marker(*m_cursor, col, 0.6f);
        break;
    }

    case Tool::River: {
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> sharp = m_sharp;
        pts.push_back(*m_cursor);
        sharp.push_back(false);
        if (pts.size() >= 2) {
            const Polyline path = samplePath(pts, sharp, 2.0f);
            // Wasserband in Flussbreite über dem Gelände (rot, wenn es ein Grundstück trifft)
            const glm::vec3 col = m_riverProblem || planTooExpensive() ? kDemolish : glm::vec3(0.40f, 0.68f, 0.95f);
            for (size_t i = 0; i + 1 < path.size(); ++i) {
                const float y = m_terrain ? std::max(m_terrain->heightAt(path[i]), m_terrain->heightAt(path[i + 1])) : 0.0f;
                const glm::vec2 d = glm::normalize(path[i + 1] - path[i] + glm::vec2(1e-6f)) * 0.3f;
                appendRibbon(mesh, Polyline{path[i] - d, path[i + 1] + d}, m_riverHalfWidth * 2.0f, std::max(y, 0.0f) + 0.25f, col);
            }
            // Pfeil am Ende: Fließrichtung
            const glm::vec2 e = path.back();
            const glm::vec2 dir = glm::normalize(path.back() - path[path.size() - 2] + glm::vec2(1e-6f));
            const glm::vec2 side(-dir.y, dir.x);
            const float y = (m_terrain ? std::max(m_terrain->heightAt(e), 0.0f) : 0.0f) + 0.3f;
            appendPolygon(mesh, Polyline{e + dir * 2.5f * markerScale, e + side * 1.6f * markerScale, e - side * 1.6f * markerScale}, y,
                          glm::vec3(1.0f, 0.98f, 0.92f));
        }
        if (m_riverProblem) {
            marker(*m_riverProblem, kDemolish, 1.4f);
        }
        for (size_t i = 0; i < m_points.size(); ++i) { // runde Punkte blau, eckige wie bisher
            const bool round = i < m_sharp.size() && !m_sharp[i];
            marker(m_points[i], round ? kMarkerCurve : kMarkerPoint, round ? 0.75f : 0.6f);
        }
        marker(*m_cursor, kMarkerFree, 0.9f);
        break;
    }

    case Tool::Circle: {
        if (!drawing()) {
            marker(*m_cursor, kMarkerFree, 0.9f);
            break;
        }
        const glm::vec2 c = m_points[0];
        const CirclePlan plan = planCircle(m_circleKind, c, glm::distance(c, *m_cursor));
        const float lift = m_terrain ? m_terrain->heightAt(c) : 0.0f;
        if (!plan.plaza.empty()) {
            appendPolygon(mesh, samplePath(plan.plaza, std::vector<bool>(plan.plaza.size(), false), 1.5f),
                          lift + LotCollection::kLotHeight + 0.06f, plan.ok ? kPreviewLot : kDemolish);
        }
        for (const std::vector<glm::vec2>& part : plan.roads) {
            appendRibbon(mesh, part, roadBuildWidth(), lift + 0.09f, plan.ok ? kPreviewRoad : kDemolish);
        }
        if (!plan.ok) {
            marker(plan.problem, kDemolish, 1.4f);
        }
        marker(c, kMarkerPoint, 0.8f);
        marker(*m_cursor, kMarkerFree, 0.9f);
        break;
    }

    case Tool::None:
        break;
    }
    return noSnow(std::move(mesh));
}

MeshData BuildTools::buildGhost() const {
    MeshData mesh;
    // Fenster-Werkzeug: durchsichtige Scheibe, wo das Fenster hinkommt
    if (const FacadeReport* r = m_houseMode == HouseMode::Windows ? facadeReport() : nullptr) {
        auto pane = [&](const FacadeWindow& w, glm::vec3 size, glm::vec3 color) {
            appendQuad3(mesh, windowCorners(w, size, r->baseY, 0.13f), glm::vec3(w.normal.x, 0.0f, w.normal.y), color);
        };
        if (m_windowDrag) {
            pane(m_windowDrag->now, scaledSize(m_windowDrag->start, m_windowDrag->now), glm::vec3(1.0f, 0.9f, 0.4f));
        }
        if (m_addGhost) {
            pane(*m_addGhost, m_addSize, glm::vec3(0.45f, 0.9f, 0.55f));
        }
        return mesh;
    }
    if (!m_block || !m_selected) {
        return mesh;
    }
    // Durchsichtiger Baukörper des Blocks (blau = anbauen geht, rot = nur wegschneiden, grau = geht so nicht)
    const glm::vec2 h = blockHeights();
    const glm::vec3 col = blockColor(m_blockAdd.ok, m_blockCut.ok);
    const Polyline poly(m_block->corners.begin(), m_block->corners.end());
    const float wallTop = m_blockMass ? m_blockMass->wallTop : h.y;
    appendPolygonWalls(mesh, poly, h.x + 0.03f, wallTop, col);
    if (m_blockMass && !m_blockMass->roof.empty()) {
        for (const std::vector<glm::vec3>& face : m_blockMass->roof) {
            appendFace(mesh, face, col);
        }
    } else {
        appendPolygon(mesh, poly, wallTop, col);
    }
    return mesh;
}

// Erste Stelle, an der ein Fluss (Mitte oder Ufer) ein Grundstück berühren würde
std::optional<glm::vec2> BuildTools::riverProblem(const Polyline& path) const {
    for (size_t i = 0; i < path.size(); ++i) {
        const glm::vec2 a = path[i == 0 ? 0 : i - 1];
        const glm::vec2 b = path[std::min(i + 1, path.size() - 1)];
        const glm::vec2 dir = glm::length(b - a) > 1e-6f ? glm::normalize(b - a) : glm::vec2(1.0f, 0.0f);
        const glm::vec2 side(-dir.y, dir.x);
        for (float s : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}) {
            const glm::vec2 q = path[i] + side * (s * (m_riverHalfWidth + 1.0f));
            if (m_lots.lotAt(q) != 0) {
                return q;
            }
        }
    }
    return std::nullopt;
}

// Erste Stelle im Grundstück, die im Fluss oder direkt am Ufer läge
std::optional<glm::vec2> BuildTools::lotProblem(const std::vector<glm::vec2>& corners, const std::vector<bool>& curved) const {
    if (m_terrain == nullptr || corners.size() < 3) {
        return std::nullopt;
    }
    const Polyline outline = m_lots.previewOutline(corners, m_roads, curved);
    if (outline.size() < 3) {
        return std::nullopt;
    }
    glm::vec2 lo(1e9f);
    glm::vec2 hi(-1e9f);
    for (glm::vec2 p : outline) {
        if (m_terrain->riverEdgeAt(p) < 0.5f) {
            return p;
        }
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    for (float z = lo.y; z <= hi.y; z += 1.5f) {
        for (float x = lo.x; x <= hi.x; x += 1.5f) {
            const glm::vec2 q(x, z);
            if (pointInPolygon(outline, q) && m_terrain->riverEdgeAt(q) < 0.5f) {
                return q;
            }
        }
    }
    return std::nullopt;
}

std::optional<BuildTools::LotBlock> BuildTools::lotRoadProblem(const std::vector<glm::vec2>& corners,
                                                               const std::vector<bool>& curved) const {
    // Ecke auf der Fahrbahn (am Rand eingerastete Ecken liegen genau auf der Kante, daher etwas Abstand)
    constexpr float kInside = 0.3f;
    for (glm::vec2 c : corners) {
        for (const Polyline& area : m_roads.areas()) {
            if (area.size() < 3 || !pointInPolygon(area, c)) {
                continue;
            }
            if (closestPointOnPolyline(closed(area), c).distance > kInside) {
                return LotBlock{c, "Das Grundstück läge auf der Straße"};
            }
        }
    }
    if (corners.size() < 3) {
        return std::nullopt;
    }
    LotCollection::ClipReport report;
    (void)m_lots.previewOutline(corners, m_roads, curved, &report);
    if (!report.simple) {
        return LotBlock{corners.back(), "Der Rand des Grundstücks überschneidet sich"};
    }
    if (!report.clipOk || report.roadPieces > 1) {
        return LotBlock{corners.back(), "Das Grundstück läge über einer Straße"};
    }
    return std::nullopt;
}

void BuildTools::debugLotPreview(const std::vector<glm::vec2>& corners, bool curved) {
    if (corners.size() < 2) {
        return;
    }
    setTool(Tool::Lot);
    m_curveMode = curved;
    // wie im Spiel: jede Ecke rastet an Straßenrändern/Grundstücken ein
    m_points.clear();
    for (size_t i = 0; i + 1 < corners.size(); ++i) {
        m_points.push_back(snap(corners[i]).point);
    }
    m_sharp.assign(m_points.size(), !curved);
    m_cursor = corners.back();
    m_snap = snap(corners.back());
    std::vector<glm::vec2> pts = m_points;
    std::vector<bool> round = curvedCorners(m_sharp);
    pts.push_back(m_snap.point);
    round.push_back(curved);
    m_lotBlock = lotRoadProblem(pts, round);
    m_lotProblem = lotProblem(pts, round);
}

void BuildTools::debugLotSweep(float radius, float step) {
    if (m_points.empty()) {
        return;
    }
    glm::vec2 mid(0.0f);
    for (glm::vec2 p : m_points) {
        mid += p / static_cast<float>(m_points.size());
    }
    const std::optional<glm::vec2> keepCursor = m_cursor;
    const SnapResult keepSnap = m_snap;
    double worst = 0.0;
    glm::vec2 worstAt(0.0f);
    int count = 0;
    for (float z = mid.y - radius; z <= mid.y + radius; z += step) {
        for (float x = mid.x - radius; x <= mid.x + radius; x += step) {
            const glm::vec2 c(x, z);
            std::fprintf(stderr, "[lotsweep] %.2f %.2f\n", c.x, c.y);
            std::fflush(stderr);
            const auto t0 = std::chrono::steady_clock::now();
            m_cursor = c;
            m_snap = snap(c);
            std::vector<glm::vec2> pts = m_points;
            std::vector<bool> round = curvedCorners(m_sharp);
            pts.push_back(m_snap.point);
            round.push_back(m_curveMode);
            m_lotBlock = lotRoadProblem(pts, round);
            m_lotProblem = lotProblem(pts, round);
            (void)buildPreview();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (ms > worst) {
                worst = ms;
                worstAt = c;
            }
            if (ms > 50.0) {
                std::fprintf(stderr, "[lotsweep] LANGSAM %.1f ms bei %.2f %.2f (Snap %.2f %.2f)\n", ms, c.x, c.y,
                             m_snap.point.x, m_snap.point.y);
            }
            ++count;
        }
    }
    std::fprintf(stderr, "[lotsweep] fertig: %d Stellen, langsamste %.1f ms bei %.2f %.2f\n", count, worst, worstAt.x,
                 worstAt.y);
    std::fflush(stderr);
    m_cursor = keepCursor;
    m_snap = keepSnap;
}

} // namespace tt

namespace tt {

bool BuildTools::debugRoadDrag(glm::vec2 from, glm::vec2 to) {
    if (const uint32_t node = m_roads.nodeAt(from, 2.5f)) {
        m_roadPlan = m_roads.planMoveNode(node, to);
    } else if (const uint32_t edgeId = m_roads.edgeAt(from)) {
        m_roadPlan = m_roads.planBend(edgeId, closestPointOnPolyline(m_roads.edge(edgeId)->path, from).arcLength, to - from);
    } else {
        return false;
    }
    const bool ok = m_roadPlan.ok;
    commitRoadEdit();
    m_roadPlan = {};
    return ok;
}

} // namespace tt

namespace tt {

// ---------------------------------------------------------------------------
// Kreis-Werkzeug: Kreisverkehr, Sternplatz, runder Platz
// ---------------------------------------------------------------------------
BuildTools::CirclePlan BuildTools::planCircle(CircleKind kind, glm::vec2 center, float radius) const {
    CirclePlan plan;
    const float width = roadBuildWidth();
    const float minR = kind == CircleKind::Plaza ? 6.0f : width + 5.0f;
    plan.radius = std::clamp(radius, minR, 45.0f);
    plan.center = center;
    const float r = plan.radius;
    constexpr float kTau = 6.28318531f;
    auto at = [&](float angle, float rad) { return center + glm::vec2(std::cos(angle), std::sin(angle)) * rad; };
    if (kind != CircleKind::Plaza) {
        // Ring aus Bögen (Knoten an den Armen); dicht gesetzte Punkte, damit der Bogen rund wird
        const int arcs = kind == CircleKind::Star ? 6 : 4;
        const int steps = 96 / arcs; // Punkte je Bogen
        for (int a = 0; a < arcs; ++a) {
            std::vector<glm::vec2> arc;
            for (int s = 0; s <= steps; ++s) {
                arc.push_back(at(kTau * (static_cast<float>(a) + static_cast<float>(s) / static_cast<float>(steps)) /
                                     static_cast<float>(arcs),
                                 r));
            }
            // Rechtsverkehr: gegen den Uhrzeigersinn (von oben), die Insel liegt links
            std::reverse(arc.begin(), arc.end());
            plan.roads.push_back(std::move(arc));
            plan.ringParts = plan.roads.size();
        }
        if (kind == CircleKind::Star) {
            const float len = std::max(18.0f, r * 1.2f);
            for (int a = 0; a < arcs; ++a) {
                const float angle = kTau * static_cast<float>(a) / static_cast<float>(arcs);
                plan.roads.push_back({at(angle, r), at(angle, r + len)});
            }
        }
        // Insel in der Mitte: runder Platz bis an den inneren Fahrbahnrand
        const float island = r - width * 0.5f - 0.05f;
        if (island >= 5.0f) {
            for (int k = 0; k < 8; ++k) {
                plan.plaza.push_back(at(kTau * (static_cast<float>(k) + 0.5f) / 8.0f, island));
            }
        }
        // Prüfen wie beim Straßen-Werkzeug: jeder Teil für sich gegen das bestehende Netz
        for (const std::vector<glm::vec2>& part : plan.roads) {
            const std::vector<bool> sharp(part.size(), false);
            const RoadNetwork::RoadCheck check = m_roads.checkRoad(part, m_roadType, sharp, roadLanes(), roadSidewalk());
            if (!check.ok) {
                plan.ok = false;
                plan.problem = check.problem;
                return plan;
            }
        }
    } else {
        for (int k = 0; k < 10; ++k) {
            plan.plaza.push_back(at(kTau * static_cast<float>(k) / 10.0f, r));
        }
    }
    if (!plan.plaza.empty()) {
        if (const std::optional<glm::vec2> wet = lotProblem(plan.plaza, std::vector<bool>(plan.plaza.size(), true))) {
            plan.ok = false;
            plan.problem = *wet;
        }
    }
    return plan;
}

bool BuildTools::buildCircle(CircleKind kind, glm::vec2 center, float radius) {
    const CirclePlan plan = planCircle(kind, center, radius);
    if (!plan.ok) {
        return false;
    }
    {
        double cost = 0.0;
        for (const std::vector<glm::vec2>& part : plan.roads) {
            cost += polylineLength(samplePath(part, std::vector<bool>(part.size(), false), 2.0f)) *
                    roadPlanPrice();
        }
        if (!plan.plaza.empty()) {
            cost += estimateLot(plan.plaza, CivicType::None);
        }
        if (!afford(cost)) {
            return false;
        }
    }
    for (size_t i = 0; i < plan.roads.size(); ++i) {
        const std::vector<glm::vec2>& part = plan.roads[i];
        const std::vector<bool> sharp(part.size(), false);
        const bool ring = i < plan.ringParts && m_roadType != RoadType::Footpath; // Ring: Einbahn gegen den Uhrzeigersinn
        m_roads.addRoad(part, m_roadType, sharp, roadLanes(), roadSidewalk(), ring, false, m_roadSpeed);
        m_lots.cutByRoad(samplePath(part, sharp, 2.0f), roadBuildWidth() * 0.5f, m_roads);
    }
    if (plan.ringParts > 0) {
        m_roads.markRing(plan.center, plan.radius);
    }
    if (!plan.roads.empty()) {
        m_lots.rebuildOutlines(m_roads);
    }
    if (!plan.plaza.empty()) {
        m_lots.addPlaza(plan.plaza, m_roads);
    }
    return true;
}

// ===========================================================================
// Verkehr: Kreuzungen und Straßen bearbeiten
// ===========================================================================

void BuildTools::selectJunction(uint32_t node) {
    if (node != m_junction) {
        m_phase = -1;
    }
    m_junction = node;
    m_roadSel = 0;
    m_laneDrag = -1;
    m_arrowHover = -1;
    m_handleHover = -1;
}

void BuildTools::selectRoad(uint32_t edge) {
    m_junction = 0;
    m_roadSel = edge;
    m_phase = -1;
    m_laneDrag = -1;
    m_arrowHover = -1;
    m_handleHover = -1;
}

void BuildTools::clearTrafficSelection() {
    m_junction = 0;
    m_roadSel = 0;
    m_phase = -1;
    m_laneDrag = -1;
    m_arrowHover = -1;
    m_handleHover = -1;
    m_junctionDebug = false;
}

void BuildTools::fitLotsToRoad(uint32_t edge) {
    if (const RoadNetwork::Edge* e = m_roads.edge(edge)) {
        const Polyline path = e->path;
        m_lots.cutByRoad(path, RoadNetwork::outerWidth(*e) * 0.5f, m_roads);
        m_lots.rebuildOutlines(m_roads);
    }
}

bool BuildTools::setSelectedRoadOneWay(bool oneWay) {
    if (m_roadSel == 0 || !m_roads.setOneWay(m_roadSel, oneWay)) {
        return false;
    }
    fitLotsToRoad(m_roadSel);
    return true;
}

bool BuildTools::setSelectedRoadSidewalk(bool on) {
    const RoadNetwork::Edge* e = m_roadSel != 0 ? m_roads.edge(m_roadSel) : nullptr;
    if (e == nullptr || (on && !afford(polylineLength(e->path) * (roadPricePerMeter(e->type, 1.0, true) - roadPricePerMeter(e->type, 1.0, false)))) ||
        !m_roads.setSidewalk(m_roadSel, on)) {
        return false;
    }
    fitLotsToRoad(m_roadSel);
    return true;
}

bool BuildTools::setSelectedRoadSpeed(int kmh) { return m_roadSel != 0 && m_roads.setSpeed(m_roadSel, kmh); }

bool BuildTools::setSelectedRoadUtility(uint8_t bit, bool on) {
    const RoadNetwork::Edge* e = m_roadSel != 0 ? m_roads.edge(m_roadSel) : nullptr;
    if (e == nullptr) {
        return false;
    }
    const auto bits = static_cast<uint8_t>(on ? (e->utilities | bit) : (e->utilities & ~bit));
    if (on && !afford(polylineLength(e->path) * utilityPricePerMeter(static_cast<uint8_t>(bits & ~e->utilities)))) {
        return false;
    }
    return m_roads.setUtilities(m_roadSel, bits);
}

bool BuildTools::paintUtility(glm::vec2 p) {
    const uint32_t edgeId = m_roads.edgeAt(p);
    const RoadNetwork::Edge* e = edgeId != 0 ? m_roads.edge(edgeId) : nullptr;
    if (e == nullptr) {
        return false;
    }
    if (m_utilityBit == RoadNetwork::kUtilityTram && !isCarRoad(e->type)) {
        return false; // Gleise nur in Fahrbahnen
    }
    const auto bits = static_cast<uint8_t>(m_utilityErase ? (e->utilities & ~m_utilityBit) : (e->utilities | m_utilityBit));
    if (!m_utilityErase && !afford(polylineLength(e->path) * utilityPricePerMeter(static_cast<uint8_t>(bits & ~e->utilities)))) {
        return false;
    }
    return m_roads.setUtilities(edgeId, bits);
}

bool BuildTools::reverseSelectedRoad() {
    const RoadNetwork::Edge* e = m_roadSel != 0 ? m_roads.edge(m_roadSel) : nullptr;
    return e != nullptr && e->oneWay && m_roads.reverseEdge(m_roadSel);
}

bool BuildTools::setSelectedRoadLanes(int lanes) {
    if (m_roadSel == 0 || !m_roads.setLanes(m_roadSel, lanes)) {
        return false;
    }
    fitLotsToRoad(m_roadSel); // breiter: Grundstücke daneben zurückschneiden
    return true;
}

void BuildTools::debugJunction(int hoverArrow, int drag, int dragTo) {
    m_junctionDebug = true;
    m_arrowHover = hoverArrow;
    m_laneDrag = drag;
    m_handleHover = dragTo;
}

void BuildTools::updateJunctionHover() {
    if (!m_traffic) {
        return;
    }
    // Gibt es die Auswahl noch (Straßen geändert)?
    if (m_junction != 0 && !m_traffic->isJunction(m_junction)) {
        clearTrafficSelection();
    }
    if (m_roadSel != 0 && m_roads.edge(m_roadSel) == nullptr) {
        clearTrafficSelection();
    }
    if (m_junctionDebug) {
        return;
    }
    m_arrowHover = -1;
    m_handleHover = -1;
    if (m_junction == 0 || !m_cursor || m_tool != Tool::None) {
        return;
    }
    const glm::vec2 c = *m_cursor;
    const float pick = std::clamp(m_snapRadius * 0.6f, 0.8f, 2.5f);
    // Anfasser: ohne Ziehen die Spurenden (Start), beim Ziehen die Spuranfänge (Ziel)
    if (m_phase < 0) {
        const auto handles = m_traffic->handles(m_junction);
        float best = m_laneDrag >= 0 ? pick * 1.6f : pick;
        for (size_t i = 0; i < handles.size(); ++i) {
            if (handles[i].incoming == (m_laneDrag >= 0)) {
                continue;
            }
            const float d = glm::distance(handles[i].position, c);
            if (d < best) {
                best = d;
                m_handleHover = static_cast<int>(i);
            }
        }
        if (m_handleHover >= 0 || m_laneDrag >= 0) {
            return;
        }
    }
    // Fahrwege: nur das Stück durch die Kreuzung zählt (die Enden teilen sich viele Pfeile)
    const auto arrows = m_traffic->arrows(m_junction, m_phase);
    float best = pick;
    for (size_t i = 0; i < arrows.size(); ++i) {
        const JunctionArrow& a = arrows[i];
        if (m_phase >= 0 && !a.enabled) {
            continue;
        }
        const Polyline mid = trimEnd(trimStart(a.path, a.tail), a.head);
        if (mid.size() < 2) {
            continue;
        }
        const float d = closestPointOnPolyline(mid, c).distance;
        if (d < best) {
            best = d;
            m_arrowHover = static_cast<int>(i);
        }
    }
}

bool BuildTools::onJunctionLeftDown() {
    if (!m_traffic || m_junction == 0 || !m_cursor) {
        return false;
    }
    m_junctionDebug = false;
    updateJunctionHover();
    if (m_handleHover >= 0) {
        m_laneDrag = m_handleHover; // Ziehen beginnt: zu einem Spuranfang loslassen
        m_laneDragPixel = m_leftDownPos;
        updateJunctionHover();
        return true;
    }
    if (m_arrowHover >= 0) {
        const auto arrows = m_traffic->arrows(m_junction, m_phase);
        if (m_arrowHover < static_cast<int>(arrows.size())) {
            const Movement mv = arrows[static_cast<size_t>(m_arrowHover)].movement;
            if (m_phase >= 0) {
                m_traffic->togglePhaseMovement(m_junction, m_phase, mv);
            } else {
                m_traffic->toggleMovement(m_junction, mv);
            }
        }
        updateJunctionHover();
        return true;
    }
    return false;
}

void BuildTools::finishLaneDrag() {
    const int from = m_laneDrag;
    const int to = m_handleHover;
    m_laneDrag = -1;
    m_handleHover = -1;
    if (!m_traffic || m_junction == 0 || from < 0 || to < 0) {
        return;
    }
    const auto handles = m_traffic->handles(m_junction);
    if (from >= static_cast<int>(handles.size()) || to >= static_cast<int>(handles.size())) {
        return;
    }
    const LaneHandle& a = handles[static_cast<size_t>(from)];
    const LaneHandle& b = handles[static_cast<size_t>(to)];
    if (!a.incoming || b.incoming) {
        return;
    }
    m_traffic->addMovement(m_junction, Movement{a.edge, a.lane, b.edge, b.lane});
    updateJunctionHover();
}

} // namespace tt

namespace tt {

uint32_t BuildTools::debugDistrict(const std::vector<glm::vec2>& corners) {
    if (m_districts == nullptr) {
        return 0;
    }
    const uint32_t id = m_districts->add(corners);
    m_districtSel = id;
    return id;
}

} // namespace tt
