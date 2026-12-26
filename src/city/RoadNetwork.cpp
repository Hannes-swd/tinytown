#include "city/RoadNetwork.h"

#include "geometry/Polygon.h"
#include "render/Materials.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

struct RoadStyle {
    float width;
    glm::vec3 surface;
    const char* name;
};

const RoadStyle kStyles[] = {
    {4.5f, {0.62f, 0.57f, 0.52f}, "Gasse"},       // helles Pflaster
    {7.0f, {0.36f, 0.34f, 0.37f}, "Straße"},      // Asphalt
    {11.0f, {0.30f, 0.29f, 0.32f}, "Hauptstraße"}, // dunkler Asphalt
    {2.4f, {0.66f, 0.64f, 0.61f}, "Gehweg"},       // Gehwegplatten
};

const glm::vec3 kSidewalkColor(0.68f, 0.66f, 0.63f);
const glm::vec3 kCurbColor(0.60f, 0.59f, 0.57f);
const glm::vec3 kZebraColor(0.94f, 0.94f, 0.92f);
constexpr float kFootpathY = 0.026f; // Fußwege liegen knapp unter der Fahrbahn (dort Zebrastreifen)

const glm::vec3 kCenterLine(0.95f, 0.93f, 0.86f);

constexpr float kCurveStep = 2.0f;     // Meter zwischen Kurvenpunkten
constexpr float kMinEdgeLength = 0.5f;

const RoadStyle& style(RoadType type) { return kStyles[static_cast<size_t>(type)]; }

// Linienzug so unterteilen, dass kein Segment länger als step ist
Polyline densify(const Polyline& line, float step) {
    Polyline out;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float len = glm::distance(line[i], line[i + 1]);
        const int n = std::max(1, static_cast<int>(std::ceil(len / step)));
        for (int k = 0; k < n; ++k) {
            out.push_back(glm::mix(line[i], line[i + 1], static_cast<float>(k) / static_cast<float>(n)));
        }
    }
    if (!line.empty()) {
        out.push_back(line.back());
    }
    return out;
}

// Gassen sind gepflastert, Straßen asphaltiert
float roadMaterial(RoadType type) {
    if (type == RoadType::Footpath) {
        return materialValue(Material::Slabs);
    }
    return materialValue(type == RoadType::Alley ? Material::Cobble : Material::Asphalt);
}

// Gehweg-Streifen zwischen inner (Bordstein) und outer, erhöht, mit senkrechter Bordsteinkante.
// left/right wie bei appendStrip (links/rechts in Laufrichtung).
void appendSidewalk(MeshData& mesh, const Polyline& left, const Polyline& right, bool innerIsLeft) {
    const float y0 = RoadNetwork::kRoadHeight;
    const float y1 = RoadNetwork::kRoadHeight + kCurbHeight;
    appendStrip(mesh, left, right, y1, kSidewalkColor);
    const Polyline& inner = innerIsLeft ? left : right;
    const Polyline& outer = innerIsLeft ? right : left;
    const size_t n = std::min(inner.size(), outer.size());
    for (size_t i = 0; i + 1 < n; ++i) {
        const glm::vec2 a = inner[i];
        const glm::vec2 b = inner[i + 1];
        if (glm::distance(a, b) < 1e-4f) {
            continue;
        }
        glm::vec2 toRoad = inner[i] - outer[i];
        if (glm::length(toRoad) < 1e-5f) {
            continue;
        }
        toRoad = glm::normalize(toRoad);
        const glm::vec3 nrm(toRoad.x, 0.0f, toRoad.y);
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({glm::vec3(a.x, y0 - 0.02f, a.y), nrm, kCurbColor});
        mesh.vertices.push_back({glm::vec3(b.x, y0 - 0.02f, b.y), nrm, kCurbColor});
        mesh.vertices.push_back({glm::vec3(b.x, y1, b.y), nrm, kCurbColor});
        mesh.vertices.push_back({glm::vec3(a.x, y1, a.y), nrm, kCurbColor});
        const glm::vec3 fn = glm::cross(mesh.vertices[base + 1].position - mesh.vertices[base].position,
                                        mesh.vertices[base + 2].position - mesh.vertices[base].position);
        if (glm::dot(fn, nrm) >= 0.0f) {
            mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        } else {
            mesh.indices.insert(mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
        }
    }
}

Polyline ringOf(const Polyline& left, const Polyline& right) {
    Polyline ring = left;
    ring.insert(ring.end(), right.rbegin(), right.rend());
    return ring;
}

// Gestrichelte Mittellinie entlang eines Linienzugs
glm::vec2 pointAtArc(const Polyline& line, float s) {
    float walked = 0.0f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float seg = glm::distance(line[i], line[i + 1]);
        if (walked + seg >= s) {
            return glm::mix(line[i], line[i + 1], (s - walked) / std::max(seg, 1e-6f));
        }
        walked += seg;
    }
    return line.back();
}

// Pfeil auf der Fahrbahn (Fahrtrichtung entlang der Linie), Mitte bei Bogenlänge s
void appendArrow(MeshData& mesh, const Polyline& line, float s, float y) {
    const float total = polylineLength(line);
    if (total < 3.0f) {
        return;
    }
    s = std::clamp(s, 1.2f, total - 1.2f);
    Polyline shaft{pointAtArc(line, s - 1.1f)};
    const Polyline inner = interiorPointsBetween(line, s - 1.1f, s + 0.1f);
    shaft.insert(shaft.end(), inner.begin(), inner.end());
    shaft.push_back(pointAtArc(line, s + 0.1f));
    appendRibbon(mesh, shaft, 0.2f, y, kCenterLine);
    const glm::vec2 base = pointAtArc(line, s + 0.1f);
    const glm::vec2 tip = pointAtArc(line, s + 1.0f);
    const glm::vec2 dir = glm::length(tip - base) > 1e-4f ? glm::normalize(tip - base) : glm::vec2(1.0f, 0.0f);
    const glm::vec2 side(-dir.y, dir.x);
    // beide Umlaufrichtungen, damit die Spitze von oben sicher sichtbar ist
    appendFlatQuad(mesh, base + side * 0.4f, base - side * 0.4f, tip, tip, y, kCenterLine);
    appendFlatQuad(mesh, base - side * 0.4f, base + side * 0.4f, tip, tip, y, kCenterLine);
}

void appendDashes(MeshData& mesh, const Polyline& line, float y, float width = 0.3f) {
    constexpr float kDash = 2.5f;
    constexpr float kGap = 3.0f;
    const float total = polylineLength(line);
    for (float s = 1.5f; s + 0.5f < total - 1.5f; s += kDash + kGap) {
        const float e = std::min(s + kDash, total - 1.5f);
        Polyline dash{pointAtArc(line, s)};
        const Polyline inner = interiorPointsBetween(line, s, e);
        dash.insert(dash.end(), inner.begin(), inner.end());
        dash.push_back(pointAtArc(line, e));
        appendRibbon(mesh, dash, width, y, kCenterLine);
    }
}

} // namespace

float roadWidth(RoadType type, int lanes) {
    lanes = std::clamp(lanes, 1, maxLanes(type));
    return style(type).width + static_cast<float>(lanes - 1) * 2.0f * kLaneWidth;
}

float oneWayWidth(RoadType type, int lanes) {
    lanes = std::clamp(lanes, 1, maxLanes(type));
    if (maxLanes(type) == 1) {
        return style(type).width; // Gasse
    }
    return std::max(5.2f, style(type).width + static_cast<float>(lanes - 2) * kLaneWidth); // eine Spur: Platz zum Parken
}

int autoSpeed(RoadType type) {
    switch (type) {
    case RoadType::Alley: return 20;
    case RoadType::Avenue: return 50;
    default: return 40;
    }
}

int maxLanes(RoadType type) { return type == RoadType::Alley || type == RoadType::Footpath ? 1 : 3; }

float RoadNetwork::laneOffset(const Edge& e, int k) {
    if (e.oneWay) {
        // alle Spuren in eine Richtung, gleichmäßig über die Fahrbahn verteilt (wie bei Gegenverkehr)
        const int n = lanesPerDirection(e);
        const float w = !e.exactLanes && e.lanes <= 1 ? e.width * 0.5f : kLaneWidth;
        return (static_cast<float>(k) - 0.5f * static_cast<float>(n - 1)) * w;
    }
    if (e.lanes <= 1) {
        return e.width * 0.25f; // eine Spur: Mitte der Fahrbahnhälfte (Rest = Platz am Bordstein)
    }
    return (static_cast<float>(k) + 0.5f) * kLaneWidth;
}
const char* roadTypeName(RoadType type) { return style(type).name; }

// ===========================================================================
// Graph-Grundoperationen
// ===========================================================================

uint32_t RoadNetwork::addNode(glm::vec2 position) {
    const uint32_t id = m_nextId++;
    m_nodes[id].position = position;
    return id;
}

uint32_t RoadNetwork::addEdge(uint32_t a, uint32_t b, Polyline path, RoadType type, int lanes, float sidewalk,
                              bool oneWay, bool exactLanes, int speed) {
    path.front() = m_nodes.at(a).position;
    path.back() = m_nodes.at(b).position;
    if (a == b || polylineLength(path) < kMinEdgeLength) {
        return 0;
    }
    const uint32_t id = m_nextId++;
    Edge& e = m_edges[id];
    e.a = a;
    e.b = b;
    e.path = std::move(path);
    e.type = type;
    e.lanes = std::clamp(lanes, 1, maxLanes(type));
    e.sidewalk = isCarRoad(type) ? sidewalk : 0.0f;
    e.oneWay = oneWay && isCarRoad(type);
    e.exactLanes = e.oneWay && exactLanes;
    e.speed = static_cast<uint8_t>(std::clamp(speed, 0, 250));
    e.width = e.exactLanes ? oneWayWidth(type, e.lanes) : roadWidth(type, e.lanes);
    m_nodes.at(a).edges.push_back(id);
    m_nodes.at(b).edges.push_back(id);
    return id;
}

void RoadNetwork::removeEdge(uint32_t id) {
    auto it = m_edges.find(id);
    if (it == m_edges.end()) {
        return;
    }
    for (uint32_t nodeId : {it->second.a, it->second.b}) {
        auto nodeIt = m_nodes.find(nodeId);
        if (nodeIt != m_nodes.end()) {
            auto& list = nodeIt->second.edges;
            list.erase(std::remove(list.begin(), list.end(), id), list.end());
        }
    }
    m_edges.erase(it);
    // Knoten ohne Straßen werden in rebuild() aufgeräumt
}

uint32_t RoadNetwork::nodeNear(glm::vec2 p, float radius) const {
    uint32_t best = 0;
    float bestDist = radius;
    for (const auto& [id, node] : m_nodes) {
        const float d = glm::distance(node.position, p);
        if (d <= bestDist) {
            bestDist = d;
            best = id;
        }
    }
    return best;
}

uint32_t RoadNetwork::splitEdge(uint32_t edgeId, size_t segment, glm::vec2 point) {
    const Edge e = m_edges.at(edgeId);
    const float mergeRadius = e.width * 0.6f;

    // Zu nah an einem bestehenden Ende: das Ende benutzen statt winziger Stücke
    if (glm::distance(point, m_nodes.at(e.a).position) < mergeRadius) {
        return e.a;
    }
    if (glm::distance(point, m_nodes.at(e.b).position) < mergeRadius) {
        return e.b;
    }

    Polyline first(e.path.begin(), e.path.begin() + static_cast<std::ptrdiff_t>(segment + 1));
    first.push_back(point);
    Polyline second{point};
    second.insert(second.end(), e.path.begin() + static_cast<std::ptrdiff_t>(segment + 1), e.path.end());

    removeEdge(edgeId);
    const uint32_t mid = addNode(point);
    uint32_t ids[2] = {0, 0};
    int k = 0;
    ids[k++] = addEdge(e.a, mid, std::move(first), e.type, e.lanes, e.sidewalk, e.oneWay, e.exactLanes, e.speed);
    ids[k++] = addEdge(mid, e.b, std::move(second), e.type, e.lanes, e.sidewalk, e.oneWay, e.exactLanes, e.speed);
    for (uint32_t id : ids) {
        if (id != 0) {
            m_edges.at(id).ring = e.ring; // Kreisverkehr bleibt Kreisverkehr
            m_edges.at(id).utilities = e.utilities; // Leitungen laufen weiter
        }
    }
    return mid;
}

bool RoadNetwork::nodeIsFootpath(uint32_t node) const {
    const auto it = m_nodes.find(node);
    if (it == m_nodes.end() || it->second.edges.empty()) {
        return false;
    }
    return !isCarRoad(m_edges.at(it->second.edges.front()).type);
}

uint32_t RoadNetwork::nodeNearOfClass(glm::vec2 p, float radius, bool footpath) const {
    uint32_t best = 0;
    float bestDist = radius;
    for (const auto& [id, node] : m_nodes) {
        if (node.edges.empty() || nodeIsFootpath(id) != footpath) {
            continue;
        }
        const float d = glm::distance(node.position, p);
        if (d <= bestDist) {
            bestDist = d;
            best = id;
        }
    }
    return best;
}

uint32_t RoadNetwork::resolveEndpoint(glm::vec2 p, bool footpath) {
    if (const uint32_t n = nodeNearOfClass(p, 0.5f, footpath)) {
        return n;
    }
    // Auf einer bestehenden Straße: Einmündung
    for (const auto& [id, e] : m_edges) {
        if (isCarRoad(e.type) == footpath) {
            continue; // Fußwege schließen nur an Fußwege an, Straßen nur an Straßen
        }
        const ClosestPoint cp = closestPointOnPolyline(e.path, p);
        if (cp.distance < 0.5f) {
            return splitEdge(id, cp.segment, cp.point);
        }
    }
    return addNode(p);
}

// ===========================================================================
// Straßen hinzufügen / entfernen
// ===========================================================================

bool RoadNetwork::setLanes(uint32_t edge, int lanes) {
    auto it = m_edges.find(edge);
    if (it == m_edges.end()) {
        return false;
    }
    Edge& e = it->second;
    lanes = std::clamp(lanes, 1, maxLanes(e.type));
    if (lanes == lanesPerDirection(e) || !isCarRoad(e.type)) {
        return false;
    }
    e.lanes = lanes;
    e.exactLanes = e.oneWay;
    e.width = e.oneWay ? oneWayWidth(e.type, lanes) : roadWidth(e.type, lanes);
    rebuild();
    return true;
}

bool RoadNetwork::setSidewalk(uint32_t edge, bool on) {
    auto it = m_edges.find(edge);
    if (it == m_edges.end() || !isCarRoad(it->second.type) || (it->second.sidewalk > 0.0f) == on) {
        return false;
    }
    it->second.sidewalk = on ? kSidewalkWidth : 0.0f;
    rebuild();
    return true;
}

bool RoadNetwork::setSpeed(uint32_t edge, int kmh) {
    auto it = m_edges.find(edge);
    const auto v = static_cast<uint8_t>(std::clamp(kmh, 0, 250));
    if (it == m_edges.end() || !isCarRoad(it->second.type) || it->second.speed == v) {
        return false;
    }
    it->second.speed = v;
    ++m_version; // Verkehr übernimmt das Tempo; Fahrbahn bleibt
    return true;
}

bool RoadNetwork::setUtilities(uint32_t edge, uint8_t bits) {
    const auto it = m_edges.find(edge);
    if (it == m_edges.end() || it->second.utilities == bits) {
        return false;
    }
    it->second.utilities = bits;
    ++m_utilityVersion;
    return true;
}

bool RoadNetwork::setOneWay(uint32_t edge, bool oneWay) {
    auto it = m_edges.find(edge);
    if (it == m_edges.end() || !isCarRoad(it->second.type) || it->second.oneWay == oneWay) {
        return false;
    }
    Edge& e = it->second;
    if (oneWay) {
        // Breite bleibt: aus einer Spur je Richtung werden zwei in Fahrtrichtung (Gasse: eine)
        e.exactLanes = e.lanes <= 1;
        e.lanes = e.exactLanes ? std::min(2, maxLanes(e.type)) : e.lanes;
    } else {
        if (e.exactLanes) {
            e.lanes = (e.lanes + 1) / 2;
        }
        e.exactLanes = false;
        e.ring = false; // ohne Einbahn kein Kreisverkehr mehr
    }
    e.oneWay = oneWay;
    e.width = e.exactLanes ? oneWayWidth(e.type, e.lanes) : roadWidth(e.type, e.lanes);
    rebuild();
    return true;
}
void RoadNetwork::markRing(glm::vec2 center, float radius) {
    for (auto& [id, e] : m_edges) {
        if (!e.oneWay || e.path.size() < 2) {
            continue;
        }
        bool onCircle = true;
        for (const glm::vec2& p : e.path) {
            onCircle = onCircle && std::abs(glm::distance(p, center) - radius) < 0.6f;
        }
        e.ring = e.ring || onCircle;
    }
    rebuild();
}


bool RoadNetwork::reverseEdge(uint32_t edge) {
    auto it = m_edges.find(edge);
    if (it == m_edges.end() || !isCarRoad(it->second.type)) {
        return false;
    }
    Edge& e = it->second;
    std::swap(e.a, e.b);
    std::reverse(e.path.begin(), e.path.end());
    rebuild();
    return true;
}

void RoadNetwork::addRoad(const std::vector<glm::vec2>& clickPoints, RoadType type, const std::vector<bool>& sharp,
                          int lanes, bool sidewalk, bool oneWay, bool exactLanes, int speed) {
    const bool foot = !isCarRoad(type);
    const float sw = sidewalk && !foot ? kSidewalkWidth : 0.0f;
    if (clickPoints.size() < 2) {
        return;
    }
    Polyline remaining = samplePath(clickPoints, sharp, kCurveStep);
    if (remaining.size() < 2 || polylineLength(remaining) < 1.0f) {
        return;
    }

    uint32_t current = resolveEndpoint(remaining.front(), foot);
    remaining.front() = m_nodes.at(current).position;

    // Entlang der neuen Straße alle Kreuzungen mit bestehenden Straßen einbauen
    for (int guard = 0; guard < 256; ++guard) {
        const float total = polylineLength(remaining);
        float bestS = 1e30f;
        size_t bestI = 0;
        uint32_t bestEdge = 0;
        size_t bestJ = 0;
        glm::vec2 bestX{0.0f};

        float walked = 0.0f;
        for (size_t i = 0; i + 1 < remaining.size(); ++i) {
            const glm::vec2 a = remaining[i];
            const glm::vec2 b = remaining[i + 1];
            const float seg = glm::distance(a, b);
            for (const auto& [edgeId, e] : m_edges) {
                if (isCarRoad(e.type) == foot) {
                    continue; // Fußweg über Straße: keine Kreuzung, sondern Zebrastreifen
                }
                for (size_t j = 0; j + 1 < e.path.size(); ++j) {
                    float t = 0.0f;
                    float u = 0.0f;
                    if (!segmentIntersection(a, b, e.path[j], e.path[j + 1], t, u)) {
                        continue;
                    }
                    const float s = walked + t * seg;
                    // Treffer direkt am aktuellen Knoten oder am Ende ignorieren
                    if (s < 1.0f || s > total - 1.0f || s >= bestS) {
                        continue;
                    }
                    bestS = s;
                    bestI = i;
                    bestEdge = edgeId;
                    bestJ = j;
                    bestX = a + (b - a) * t;
                }
            }
            walked += seg;
        }
        if (bestEdge == 0) {
            break;
        }

        const uint32_t crossing = splitEdge(bestEdge, bestJ, bestX);
        const glm::vec2 crossingPos = m_nodes.at(crossing).position;

        Polyline part(remaining.begin(), remaining.begin() + static_cast<std::ptrdiff_t>(bestI + 1));
        part.push_back(crossingPos);
        Polyline rest{crossingPos};
        rest.insert(rest.end(), remaining.begin() + static_cast<std::ptrdiff_t>(bestI + 1), remaining.end());

        if (crossing != current) {
            addEdge(current, crossing, std::move(part), type, lanes, sw, oneWay, exactLanes, speed);
            current = crossing;
        }
        remaining = std::move(rest);
    }

    const uint32_t end = resolveEndpoint(remaining.back(), foot);
    addEdge(current, end, std::move(remaining), type, lanes, sw, oneWay, exactLanes, speed);

    rebuild();
}

RoadNetwork::RoadCheck RoadNetwork::checkRoad(const std::vector<glm::vec2>& clickPoints, RoadType type,
                                              const std::vector<bool>& sharp, int lanes, bool sidewalk,
                                              bool exactOneWay) const {
    const bool foot = !isCarRoad(type);
    constexpr float kClearance = 0.3f;                                  // Mindestabstand der Ränder
    const float kMinSin = std::sin(glm::radians(25.0f));               // spitzester erlaubter Winkel
    RoadCheck check;
    if (clickPoints.size() < 2) {
        return check;
    }
    const Polyline path = samplePath(clickPoints, sharp, kCurveStep);
    if (path.size() < 2 || polylineLength(path) < 1.0f) {
        return check;
    }
    const float halfNew = (exactOneWay ? oneWayWidth(type, lanes) : roadWidth(type, lanes)) * 0.5f + (sidewalk && !foot ? kSidewalkWidth : 0.0f);
    // Andere Art Weg: Straßen prüfen Fußwege nicht; ein Fußweg darf Straßen nur quer kreuzen (Zebrastreifen)
    auto other = [&](const Edge& e) { return isCarRoad(e.type) == foot; };

    auto fail = [&](glm::vec2 where, const char* why) {
        check.ok = false;
        check.problem = where;
        check.reason = why;
        return check;
    };
    auto sinBetween = [](glm::vec2 a, glm::vec2 b) {
        const float la = glm::length(a);
        const float lb = glm::length(b);
        if (la < 1e-6f || lb < 1e-6f) {
            return 1.0f;
        }
        return std::abs(a.x * b.y - a.y * b.x) / (la * lb);
    };

    // Zonen, in denen die neue Straße eine bestehende berühren darf (Kreuzung, Einmündung).
    // Zwei Bänder, die sich im Winkel θ kreuzen, überlappen auf der Länge L / sin θ.
    struct Zone {
        glm::vec2 center;
        float radius;
    };
    std::vector<Zone> zones;
    auto addZone = [&](glm::vec2 center, float otherWidth, float sinAngle) {
        const float reach = halfNew + otherWidth * 0.5f + kClearance;
        zones.push_back({center, reach / std::max(sinAngle, kMinSin) + 1.0f});
    };

    // 0) Fußweg über eine Straße: nur quer (mind. 40°) und nicht in einer Kreuzung
    if (foot) {
        const float kZebraSin = std::sin(glm::radians(40.0f));
        for (const auto& [id, e] : m_edges) {
            if (!other(e)) {
                continue;
            }
            const float len = polylineLength(e.path);
            float walkE = 0.0f;
            for (size_t j = 0; j + 1 < e.path.size(); ++j) {
                const float segE = glm::distance(e.path[j], e.path[j + 1]);
                for (size_t i = 0; i + 1 < path.size(); ++i) {
                    float t = 0.0f;
                    float u = 0.0f;
                    if (!segmentIntersection(path[i], path[i + 1], e.path[j], e.path[j + 1], t, u)) {
                        continue;
                    }
                    const glm::vec2 x = path[i] + (path[i + 1] - path[i]) * t;
                    const float sn = sinBetween(path[i + 1] - path[i], e.path[j + 1] - e.path[j]);
                    if (sn < kZebraSin) {
                        return fail(x, "Zebrastreifen zu schräg (mind. 40°)");
                    }
                    const float arc = walkE + u * segE;
                    const float t0 = m_nodes.at(e.a).edges.size() >= 2 ? edgeTrim(id, true) + 1.5f : 1.0f;
                    const float t1 = m_nodes.at(e.b).edges.size() >= 2 ? edgeTrim(id, false) + 1.5f : 1.0f;
                    if (arc < t0 || arc > len - t1) {
                        return fail(x, "Zebrastreifen nicht in der Kreuzung");
                    }
                    zones.push_back({x, (halfNew + outerWidth(e) * 0.5f + kClearance) / sn + 0.5f});
                }
                walkE += segE;
            }
        }
    }

    // 1) Echte Kreuzungen
    for (const auto& [id, e] : m_edges) {
        if (other(e)) {
            continue;
        }
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            for (size_t j = 0; j + 1 < e.path.size(); ++j) {
                float t = 0.0f;
                float u = 0.0f;
                if (!segmentIntersection(path[i], path[i + 1], e.path[j], e.path[j + 1], t, u)) {
                    continue;
                }
                const glm::vec2 x = path[i] + (path[i + 1] - path[i]) * t;
                if (glm::distance(x, path.front()) < 0.5f || glm::distance(x, path.back()) < 0.5f) {
                    continue; // Anschluss an den Enden wird unten geprüft
                }
                const float s = sinBetween(path[i + 1] - path[i], e.path[j + 1] - e.path[j]);
                if (s < kMinSin) {
                    return fail(x, "Kreuzung zu spitz (mind. 25°)");
                }
                addZone(x, outerWidth(e), s);
            }
        }
    }

    // 2) Anfang und Ende: an einem Knoten oder auf einer Straße angeschlossen
    auto endpoint = [&](glm::vec2 p, glm::vec2 dir) -> bool {
        if (const uint32_t n = nodeNearOfClass(p, 0.5f, foot)) {
            for (uint32_t edgeId : m_nodes.at(n).edges) {
                const Edge& e = m_edges.at(edgeId);
                const bool atStart = e.a == n;
                const glm::vec2 out = atStart ? e.path[1] - e.path[0]
                                              : e.path[e.path.size() - 2] - e.path.back();
                // Spitzer Winkel zu einer Straße, die vom selben Knoten abgeht?
                const float cosA = glm::dot(glm::normalize(out), glm::normalize(dir));
                if (cosA > std::cos(glm::radians(25.0f))) {
                    return false;
                }
                addZone(p, outerWidth(e), sinBetween(out, dir));
            }
            return true;
        }
        for (const auto& [id, e] : m_edges) {
            if (other(e)) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(e.path, p);
            if (cp.distance < 0.5f) {
                const glm::vec2 tangent = e.path[cp.segment + 1] - e.path[cp.segment];
                const float s = sinBetween(tangent, dir);
                if (s < kMinSin) {
                    return false;
                }
                addZone(p, outerWidth(e), s);
            }
        }
        return true;
    };
    if (!endpoint(path.front(), path[1] - path[0])) {
        return fail(path.front(), "Einmündung zu spitz (mind. 25°)");
    }
    if (!endpoint(path.back(), path[path.size() - 2] - path.back())) {
        return fail(path.back(), "Einmündung zu spitz (mind. 25°)");
    }

    // 3) Überall sonst: genug Abstand zu allen bestehenden Straßen
    const float total = polylineLength(path);
    for (float s = 0.0f; s <= total; s += 1.0f) {
        // Punkt bei Bogenlänge s
        glm::vec2 p = path.back();
        float walked = 0.0f;
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            const float seg = glm::distance(path[i], path[i + 1]);
            if (walked + seg >= s) {
                p = glm::mix(path[i], path[i + 1], (s - walked) / std::max(seg, 1e-6f));
                break;
            }
            walked += seg;
        }
        bool inZone = false;
        for (const Zone& z : zones) {
            if (glm::distance(p, z.center) < z.radius) {
                inZone = true;
                break;
            }
        }
        if (inZone) {
            continue;
        }
        for (const auto& [id, e] : m_edges) {
            if (other(e) && !foot) {
                continue; // Straßen dürfen über Fußwege gebaut werden (Zebrastreifen)
            }
            const float d = closestPointOnPolyline(e.path, p).distance;
            if (other(e)) {
                // Fußweg neben einer Straße: darf direkt anliegen, aber nicht auf der Fahrbahn/dem Gehweg liegen
                if (d < halfNew + outerWidth(e) * 0.5f - 0.05f) {
                    return fail(p, "Gehweg liegt auf der Straße");
                }
                continue;
            }
            if (d < halfNew + outerWidth(e) * 0.5f + kClearance) {
                return fail(p, foot ? "Zu nah an einem anderen Gehweg" : "Zu nah an einer anderen Straße");
            }
        }
    }
    return check;
}

uint32_t RoadNetwork::edgeAt(glm::vec2 p) const {
    uint32_t best = 0;
    float bestDist = 1e30f;
    for (const auto& [id, e] : m_edges) {
        const ClosestPoint cp = closestPointOnPolyline(e.path, p);
        if (cp.distance <= outerWidth(e) * 0.5f && cp.distance < bestDist) {
            bestDist = cp.distance;
            best = id;
        }
    }
    return best;
}

const RoadNetwork::Edge* RoadNetwork::edge(uint32_t id) const {
    auto it = m_edges.find(id);
    return it != m_edges.end() ? &it->second : nullptr;
}

bool RoadNetwork::removeRoadAt(glm::vec2 p) {
    const uint32_t id = edgeAt(p);
    if (id == 0) {
        return false;
    }
    removeEdge(id);
    rebuild();
    return true;
}

RoadNetwork::Snap RoadNetwork::snapToRoad(glm::vec2 p, float radius, int footpaths) const {
    Snap snap;
    auto wanted = [&](RoadType t) { return footpaths < 0 || (footpaths == 1) == !isCarRoad(t); };
    // Knoten (Enden, Kreuzungen): fangen auch, wenn man irgendwo auf die Kreuzungsfläche klickt
    float bestNode = 1e30f;
    for (const auto& [id, node] : m_nodes) {
        if (node.edges.empty() || !wanted(m_edges.at(node.edges.front()).type)) {
            continue;
        }
        float width = 0.0f;
        for (uint32_t e : node.edges) {
            width = std::max(width, m_edges.at(e).width);
        }
        const float d = glm::distance(node.position, p);
        if (d <= std::max(radius, width * 0.6f) && d < bestNode) {
            bestNode = d;
            snap.valid = true;
            snap.isNode = true;
            snap.point = node.position;
        }
    }
    if (snap.valid) {
        return snap;
    }
    // Straße: fängt überall auf der Fahrbahn (nicht nur nahe der Mittellinie)
    float best = 1e30f;
    for (const auto& [id, e] : m_edges) {
        if (!wanted(e.type)) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(e.path, p);
        if (cp.distance <= std::max(radius, e.width * 0.5f + 0.3f) && cp.distance < best) {
            best = cp.distance;
            snap.valid = true;
            snap.point = cp.point;
        }
    }
    return snap;
}

// ===========================================================================
// Bearbeiten: Punkte verschieben
// ===========================================================================

namespace {

// Kreuzen die geänderten Straßen andere Straßen (oder sich gegenseitig) außerhalb gemeinsamer Knoten?
// Zu kurze Stücke gelten ebenfalls als ungültig.
bool editInvalid(const std::map<uint32_t, RoadNetwork::Edge>& edges, const std::vector<uint32_t>& changed) {
    for (uint32_t c : changed) {
        const auto ci = edges.find(c);
        if (ci == edges.end()) {
            continue;
        }
        const RoadNetwork::Edge& ec = ci->second;
        if (polylineLength(ec.path) < 2.0f) {
            return true;
        }
        for (const auto& [oid, eo] : edges) {
            if (oid == c) {
                continue;
            }
            const bool otherChanged = std::find(changed.begin(), changed.end(), oid) != changed.end();
            if (otherChanged && oid < c) {
                continue; // Paar schon geprüft
            }
            const bool shareA = ec.a == eo.a || ec.a == eo.b;
            const bool shareB = ec.b == eo.a || ec.b == eo.b;
            const glm::vec2 nodeA = ec.path.front();
            const glm::vec2 nodeB = ec.path.back();
            for (size_t i = 0; i + 1 < ec.path.size(); ++i) {
                for (size_t j = 0; j + 1 < eo.path.size(); ++j) {
                    float t = 0.0f;
                    float u = 0.0f;
                    if (!segmentIntersection(ec.path[i], ec.path[i + 1], eo.path[j], eo.path[j + 1], t, u)) {
                        continue;
                    }
                    const glm::vec2 x = glm::mix(ec.path[i], ec.path[i + 1], t);
                    if ((shareA && glm::distance(x, nodeA) < 1.5f) || (shareB && glm::distance(x, nodeB) < 1.5f)) {
                        continue; // Treffen am gemeinsamen Knoten
                    }
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace

void RoadNetwork::restore(const EditBackup& b) {
    m_nodes = b.nodes;
    m_edges = b.edges;
    rebuild();
}

void RoadNetwork::restoreAll(std::map<uint32_t, Node> nodes, std::map<uint32_t, Edge> edges) {
    m_nodes = std::move(nodes);
    m_edges = std::move(edges);
    m_nextId = 1;
    for (const auto& [id, n] : m_nodes) {
        m_nextId = std::max(m_nextId, id + 1);
    }
    for (const auto& [id, e] : m_edges) {
        m_nextId = std::max(m_nextId, id + 1);
    }
    rebuild();
}

RoadNetwork::EditPlan RoadNetwork::planMoveNode(uint32_t node, glm::vec2 to) const {
    EditPlan plan;
    const auto nodeIt = m_nodes.find(node);
    if (nodeIt == m_nodes.end()) {
        return plan;
    }
    plan.node = node;
    plan.nodePos = to;
    const glm::vec2 delta = to - nodeIt->second.position;
    std::map<uint32_t, Edge> edges = m_edges;
    std::vector<uint32_t> changed;
    for (uint32_t id : nodeIt->second.edges) {
        Edge& e = edges.at(id);
        if (e.a == e.b) {
            continue;
        }
        // Gewicht 1 am verschobenen Ende, läuft entlang der Straße linear auf 0 aus (Gerade bleibt Gerade)
        const Polyline old = e.path;
        const float total = std::max(polylineLength(old), 1e-3f);
        float walked = 0.0f;
        for (size_t i = 0; i < e.path.size(); ++i) {
            if (i > 0) {
                walked += glm::distance(old[i - 1], old[i]);
            }
            const float s = walked / total;
            e.path[i] += delta * (e.a == node ? 1.0f - s : s);
        }
        if (e.a == node) {
            e.path.front() = to;
        } else {
            e.path.back() = to;
        }
        plan.paths.emplace_back(id, e.path);
        changed.push_back(id);
    }
    plan.ok = !editInvalid(edges, changed);
    return plan;
}

RoadNetwork::EditPlan RoadNetwork::planBend(uint32_t edge, float arc, glm::vec2 delta) const {
    EditPlan plan;
    const auto it = m_edges.find(edge);
    if (it == m_edges.end()) {
        return plan;
    }
    std::map<uint32_t, Edge> edges = m_edges;
    Edge& e = edges.at(edge);
    e.path = densify(e.path, kCurveStep);
    std::vector<float> arcs(e.path.size(), 0.0f);
    for (size_t i = 1; i < e.path.size(); ++i) {
        arcs[i] = arcs[i - 1] + glm::distance(e.path[i - 1], e.path[i]);
    }
    const float total = arcs.back();
    const float g = std::clamp(arc, total * 0.1f, total * 0.9f);
    for (size_t i = 1; i + 1 < e.path.size(); ++i) {
        // Weicher Buckel: 0 an den Enden, 1 an der angefassten Stelle
        const float s = arcs[i];
        const float w = s <= g ? 0.5f - 0.5f * std::cos(3.14159265f * s / std::max(g, 1e-3f))
                               : 0.5f - 0.5f * std::cos(3.14159265f * (total - s) / std::max(total - g, 1e-3f));
        e.path[i] += delta * std::clamp(w, 0.0f, 1.0f);
    }
    plan.paths.emplace_back(edge, e.path);
    plan.ok = !editInvalid(edges, {edge});
    return plan;
}

void RoadNetwork::applyEdit(const EditPlan& plan) {
    if (plan.node != 0 && m_nodes.count(plan.node) != 0) {
        m_nodes.at(plan.node).position = plan.nodePos;
    }
    for (const auto& [id, path] : plan.paths) {
        if (auto it = m_edges.find(id); it != m_edges.end()) {
            it->second.path = path;
        }
    }
    rebuild();
}

glm::vec2 RoadNetwork::displacement(const EditBackup& before, glm::vec2 p, float radius) const {
    uint32_t bestId = 0;
    ClosestPoint best;
    for (const auto& [id, e] : before.edges) {
        const ClosestPoint cp = closestPointOnPolyline(e.path, p);
        if (cp.distance <= radius && cp.distance < best.distance) {
            best = cp;
            bestId = id;
        }
    }
    const auto now = m_edges.find(bestId);
    if (bestId == 0 || now == m_edges.end()) {
        return glm::vec2(0.0f);
    }
    const Polyline& oldPath = before.edges.at(bestId).path;
    const float t = best.arcLength / std::max(polylineLength(oldPath), 1e-3f);
    return pointAtArc(now->second.path, t * polylineLength(now->second.path)) - best.point;
}

// ===========================================================================
// Abgeleitete Geometrie
// ===========================================================================

float RoadNetwork::trimRadius(uint32_t nodeId) const {
    const Node& node = m_nodes.at(nodeId);
    if (node.edges.size() < 2) {
        return 0.0f; // Sackgasse: Straße läuft bis zum Ende
    }
    float width = 0.0f;
    for (uint32_t e : node.edges) {
        width = std::max(width, m_edges.at(e).width);
    }
    return node.edges.size() == 2 ? width * 0.5f : width * 0.9f;
}

void RoadNetwork::rebuild() {
    ++m_version;

    // Knoten ohne Straßen entfernen
    for (auto it = m_nodes.begin(); it != m_nodes.end();) {
        it = it->second.edges.empty() ? m_nodes.erase(it) : std::next(it);
    }

    m_boundaries.clear();
    m_corners.clear();
    m_areas.clear();
    m_carAreas.clear();
    m_zebras.clear();
    m_trims.clear();
    m_flatMesh = {};
    m_parts.clear();
    constexpr float kAreaShrink = 0.02f;

    // ------------------------------------------------------------------------
    // 1) Je Knoten: Straßenenden nach Winkel sortieren und die Bordsteinecken
    //    zwischen benachbarten Straßen berechnen. Daraus ergibt sich, wie weit
    //    jede Fahrbahn vor dem Knoten enden muss.
    // ------------------------------------------------------------------------
    struct End {
        uint32_t edge;
        bool atStart;   // Knoten ist Anfang (a) der Straße
        glm::vec2 dir;  // vom Knoten weg
        float half;     // halbe Breite
        float angle;
        Polyline center;    // Mittellinie vom Knoten weg (ungekürzt)
        Polyline leftFull;  // echter linker Rand (vom Knoten weg)
        Polyline rightFull; // echter rechter Rand (vom Knoten weg)
    };
    // Bordsteinecke zwischen zwei benachbarten Enden (im Gegenuhrzeigersinn)
    struct Corner {
        enum Kind { Rounded, Straight, Cap } kind = Straight;
        Polyline points; // von der Seite der ersten zur Seite der zweiten Straße
        // Bei Rundung am echten Rand: wo die Rundung auf den Rändern beginnt (Bogenlänge)
        bool onRealEdges = false;
        float arcA = 0.0f; // auf leftFull der ersten Straße
        float arcB = 0.0f; // auf rightFull der zweiten Straße
    };
    struct Junction {
        std::vector<End> ends;
        std::vector<Corner> corners; // corners[i] liegt zwischen ends[i] und ends[i+1]
    };
    std::map<uint32_t, Junction> junctions;
    std::map<std::pair<uint32_t, bool>, float> trims; // (Straße, am Anfang?) -> Kürzung

    auto leftOf = [](glm::vec2 d) { return glm::vec2(-d.y, d.x); };
    auto rightOf = [](glm::vec2 d) { return glm::vec2(d.y, -d.x); };
    auto cross2 = [](glm::vec2 a, glm::vec2 b) { return a.x * b.y - a.y * b.x; };

    for (const auto& [nodeId, node] : m_nodes) {
        if (node.edges.size() < 2) {
            continue;
        }
        Junction& j = junctions[nodeId];
        for (uint32_t edgeId : node.edges) {
            const Edge& e = m_edges.at(edgeId);
            for (bool atStart : {true, false}) {
                if ((atStart ? e.a : e.b) != nodeId) {
                    continue;
                }
                // Richtung: Punkt einige Meter entlang der Straße vom Knoten weg
                const Polyline outward = atStart ? e.path : Polyline(e.path.rbegin(), e.path.rend());
                const float look = std::min(4.0f, polylineLength(outward) * 0.3f);
                const glm::vec2 ahead = trimStart(outward, look).front();
                const glm::vec2 dir = glm::normalize(ahead - node.position);
                const float half = e.width * 0.5f;
                j.ends.push_back({edgeId, atStart, dir, half, std::atan2(dir.y, dir.x), outward,
                                  offsetPolyline(outward, half), offsetPolyline(outward, -half)});
            }
        }
        std::sort(j.ends.begin(), j.ends.end(), [](const End& a, const End& b) { return a.angle < b.angle; });

        const size_t n = j.ends.size();
        j.corners.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const End& a = j.ends[i];
            const End& b = j.ends[(i + 1) % n];
            float gap = b.angle - a.angle;
            if (gap <= 0.0f) {
                gap += 2.0f * glm::pi<float>();
            }
            const glm::vec2 o1 = node.position + leftOf(a.dir) * a.half;  // linker Rand von a
            const glm::vec2 o2 = node.position + rightOf(b.dir) * b.half; // rechter Rand von b
            Corner& corner = j.corners[i];

            if (gap < glm::radians(165.0f)) {
                // Ränder schneiden sich: Bordsteinecke, abgerundet.
                // Zuerst den Schnittpunkt der ECHTEN Ränder suchen (auch bei Kurven),
                // sonst Geraden entlang der Anfangsrichtung.
                glm::vec2 c(0.0f);
                glm::vec2 dA = a.dir;
                glm::vec2 dB = b.dir;
                float sa = 0.0f;
                float sb = 0.0f;
                bool real = false;
                {
                    float bestSa = 1e30f;
                    float walkA = 0.0f;
                    for (size_t ia = 0; ia + 1 < a.leftFull.size() && walkA < 30.0f; ++ia) {
                        const glm::vec2 p0 = a.leftFull[ia];
                        const glm::vec2 p1 = a.leftFull[ia + 1];
                        const float lenA = glm::distance(p0, p1);
                        float walkB = 0.0f;
                        for (size_t ib = 0; ib + 1 < b.rightFull.size(); ++ib) {
                            const glm::vec2 q0 = b.rightFull[ib];
                            const glm::vec2 q1 = b.rightFull[ib + 1];
                            const float lenB = glm::distance(q0, q1);
                            float tt = 0.0f;
                            float uu = 0.0f;
                            if (segmentIntersection(p0, p1, q0, q1, tt, uu) && walkA + tt * lenA < bestSa) {
                                bestSa = walkA + tt * lenA;
                                sa = bestSa;
                                sb = walkB + uu * lenB;
                                c = p0 + (p1 - p0) * tt;
                                dA = glm::normalize(p1 - p0);
                                dB = glm::normalize(q1 - q0);
                                real = true;
                            }
                            walkB += lenB;
                        }
                        walkA += lenA;
                    }
                }
                float t = 0.0f;
                float s = 0.0f;
                if (!real) {
                    const float denom = cross2(a.dir, b.dir);
                    t = cross2(o2 - o1, b.dir) / denom;
                    s = cross2(o2 - o1, a.dir) / denom;
                    c = o1 + a.dir * t;
                }
                const float theta = std::acos(std::clamp(glm::dot(dA, dB), -1.0f, 1.0f));
                if (theta < glm::radians(4.0f)) {
                    corner.kind = Corner::Straight; // praktisch parallel: Ränder direkt verbinden
                    corner.points = {o1, o2};
                    continue;
                }
                // Mit Gehweg: Bordstein weiter gerundet, damit die Außenkante des Gehwegs noch eine Rundung hat
                const float radius = std::clamp(std::min(a.half, b.half), 1.5f, 4.0f) +
                                     std::max(m_edges.at(a.edge).sidewalk, m_edges.at(b.edge).sidewalk);
                const float k = radius / std::tan(theta * 0.5f); // Abstand Ecke -> Tangentenpunkt
                glm::vec2 t1 = c + dA * k;
                glm::vec2 t2 = c + dB * k;
                glm::vec2 center = c + glm::normalize(dA + dB) * (radius / std::sin(theta * 0.5f));
                if (real) {
                    // Exakte Rundung an den echten (evtl. gekrümmten) Rändern: Der Mittelpunkt hat
                    // zu beiden Rändern genau den Radius Abstand -> Schnitt der beiden Parallelen.
                    const Polyline offA = offsetPolyline(a.center, a.half + radius);
                    const Polyline offB = offsetPolyline(b.center, -(b.half + radius));
                    bool found = false;
                    float best = 1e30f;
                    float walkA = 0.0f;
                    for (size_t ia = 0; ia + 1 < offA.size() && walkA < 40.0f; ++ia) {
                        const float lenA = glm::distance(offA[ia], offA[ia + 1]);
                        float walkB = 0.0f;
                        for (size_t ib = 0; ib + 1 < offB.size() && walkB < 40.0f; ++ib) {
                            float tt = 0.0f;
                            float uu = 0.0f;
                            if (segmentIntersection(offA[ia], offA[ia + 1], offB[ib], offB[ib + 1], tt, uu) &&
                                walkA + tt * lenA < best) {
                                best = walkA + tt * lenA;
                                center = offA[ia] + (offA[ia + 1] - offA[ia]) * tt;
                                found = true;
                            }
                            walkB += glm::distance(offB[ib], offB[ib + 1]);
                        }
                        walkA += lenA;
                    }
                    if (found) {
                        const ClosestPoint ca = closestPointOnPolyline(a.leftFull, center);
                        const ClosestPoint cb = closestPointOnPolyline(b.rightFull, center);
                        t1 = ca.point;
                        t2 = cb.point;
                        corner.arcA = ca.arcLength;
                        corner.arcB = cb.arcLength;
                    } else {
                        t1 = pointAtArc(a.leftFull, sa + k);
                        t2 = pointAtArc(b.rightFull, sb + k);
                        corner.arcA = sa + k;
                        corner.arcB = sb + k;
                    }
                    corner.onRealEdges = true;
                }
                corner.kind = Corner::Rounded;
                const float a0 = std::atan2(t1.y - center.y, t1.x - center.x);
                float a1 = std::atan2(t2.y - center.y, t2.x - center.x);
                // kürzeren Bogen nehmen
                float sweep = a1 - a0;
                while (sweep > glm::pi<float>()) sweep -= 2.0f * glm::pi<float>();
                while (sweep < -glm::pi<float>()) sweep += 2.0f * glm::pi<float>();
                constexpr int kSteps = 6;
                for (int st = 0; st <= kSteps; ++st) {
                    const float ang = a0 + sweep * static_cast<float>(st) / kSteps;
                    corner.points.push_back(center + glm::vec2(std::cos(ang), std::sin(ang)) * radius);
                }
                // Fahrbahn endet dort, wo die Rundung beginnt
                float& ta = trims[{a.edge, a.atStart}];
                float& tb = trims[{b.edge, b.atStart}];
                if (real) {
                    ta = std::max(ta, closestPointOnPolyline(a.center, t1).arcLength);
                    tb = std::max(tb, closestPointOnPolyline(b.center, t2).arcLength);
                } else {
                    ta = std::max(ta, std::max(t, 0.0f) + k);
                    tb = std::max(tb, std::max(s, 0.0f) + k);
                }
            } else if (gap < glm::radians(195.0f)) {
                // Fast gerade weiter: Ränder direkt verbinden
                corner.kind = Corner::Straight;
                corner.points = {o1, o2};
            } else {
                // Außenseite einer Biegung: runder Abschluss um den Knoten
                corner.kind = Corner::Cap;
                const float startAng = std::atan2(leftOf(a.dir).y, leftOf(a.dir).x);
                float sweep = gap - glm::pi<float>(); // von links(a) bis rechts(b)
                constexpr int kSteps = 6;
                for (int st = 0; st <= kSteps; ++st) {
                    const float f = static_cast<float>(st) / kSteps;
                    const float ang = startAng + sweep * f;
                    const float r = glm::mix(a.half, b.half, f);
                    corner.points.push_back(node.position + glm::vec2(std::cos(ang), std::sin(ang)) * r);
                }
            }
        }
    }

    // ------------------------------------------------------------------------
    // 2) Fahrbahnen zwischen den Knoten (gekürzt bis zu den Ecken)
    // ------------------------------------------------------------------------
    struct Sides {
        Polyline left;  // in Laufrichtung a -> b
        Polyline right;
    };
    std::map<uint32_t, Sides> sides;

    for (const auto& [id, e] : m_edges) {
        const float length = polylineLength(e.path);
        const float maxTrim = length * 0.45f;
        const auto ta = trims.find({id, true});
        const auto tb = trims.find({id, false});
        const float startTrim = std::min(ta != trims.end() ? ta->second : 0.0f, maxTrim);
        const float endTrim = std::min(tb != trims.end() ? tb->second : 0.0f, maxTrim);
        m_trims[{id, true}] = startTrim;
        m_trims[{id, false}] = endTrim;

        // dicht unterteilt, damit die Fahrbahn Rampen und Brückenwölbung folgen kann
        const Polyline center = densify(trimEnd(trimStart(e.path, startTrim), endTrim), 1.5f);
        const Polyline left = offsetPolyline(center, e.width * 0.5f);
        const Polyline right = offsetPolyline(center, -e.width * 0.5f);

        const bool foot = !isCarRoad(e.type);
        const size_t mark = m_flatMesh.vertices.size();
        const size_t markI = m_flatMesh.indices.size();
        if (foot) {
            // Fußweg nur dort zeichnen, wo keine Straße (mit Gehweg) liegt: auf der Fahrbahn ist der Zebrastreifen
            const Polyline fine = densify(center, 0.25f);
            Polyline run;
            auto flush = [&]() {
                if (run.size() >= 2) {
                    appendStrip(m_flatMesh, offsetPolyline(run, e.width * 0.5f), offsetPolyline(run, -e.width * 0.5f),
                                kFootpathY, style(e.type).surface);
                }
                run.clear();
            };
            for (glm::vec2 p : fine) {
                bool inside = false;
                for (const auto& [rid, r] : m_edges) {
                    if (isCarRoad(r.type) && closestPointOnPolyline(r.path, p).distance < outerWidth(r) * 0.5f - 0.05f) {
                        inside = true;
                        break;
                    }
                }
                if (inside) {
                    flush();
                } else {
                    run.push_back(p);
                }
            }
            flush();
        } else {
            appendStrip(m_flatMesh, left, right, kRoadHeight, style(e.type).surface);
        }
        m_flatMesh.setMaterial(mark, roadMaterial(e.type));
        if (e.ring) {
            // Kreisverkehr: Pfeile auf jeder Spur zeigen die Fahrtrichtung
            for (int k = 0; k < lanesPerDirection(e); ++k) {
                const Polyline lane = offsetPolyline(center, laneOffset(e, k));
                const float total = polylineLength(lane);
                const int count = std::max(1, static_cast<int>(total / 9.0f));
                for (int i = 0; i < count; ++i) {
                    appendArrow(m_flatMesh, lane, total * (static_cast<float>(i) + 0.5f) / static_cast<float>(count),
                                kRoadHeight + 0.012f);
                }
            }
        }
        if (e.oneWay && lanesPerDirection(e) > 1 && maxLanes(e.type) > 1) {
            // Einbahnstraße, mehrspurig: nur gestrichelte Linien zwischen den Fahrstreifen (keine Mittellinie)
            const int n = lanesPerDirection(e);
            for (int k = 1; k < n; ++k) {
                const float off = (static_cast<float>(k) - 0.5f * static_cast<float>(n)) * kLaneWidth;
                appendDashes(m_flatMesh, offsetPolyline(center, off), kRoadHeight + 0.01f, 0.16f);
            }
        } else if (e.lanes > 1 && !e.oneWay) {
            // Mehrspurig: doppelte durchgezogene Mittellinie, gestrichelte Linien zwischen den Fahrstreifen
            for (float side : {-1.0f, 1.0f}) {
                appendRibbon(m_flatMesh, offsetPolyline(center, side * 0.14f), 0.13f, kRoadHeight + 0.01f, kCenterLine);
                for (int k = 1; k < e.lanes; ++k) {
                    appendDashes(m_flatMesh, offsetPolyline(center, side * static_cast<float>(k) * kLaneWidth),
                                 kRoadHeight + 0.01f, 0.16f);
                }
            }
        } else if (e.type == RoadType::Avenue && !e.oneWay) {
            appendDashes(m_flatMesh, center, kRoadHeight + 0.01f);
        }
        m_parts.push_back({mark, m_flatMesh.vertices.size(), markI, m_flatMesh.indices.size(), id, 0});
        if (e.sidewalk <= 0.0f && !foot) { // Fußwege ohne Seitenwände (sie queren Fahrbahnen)
            m_parts.back().left = left;
            m_parts.back().right = right;
        }
        sides[id] = {left, right};

        Polyline area = offsetPolyline(center, e.width * 0.5f - kAreaShrink);
        const Polyline areaRight = offsetPolyline(center, -(e.width * 0.5f - kAreaShrink));
        area.insert(area.end(), areaRight.rbegin(), areaRight.rend());
        if (!foot) {
            m_carAreas.push_back(area);
        }
        if (e.sidewalk > 0.0f) {
            // Gehwege beidseitig (erhöht, mit Bordstein); Grundstücke rasten an der Außenkante ein
            const Polyline outL = offsetPolyline(center, e.width * 0.5f + e.sidewalk);
            const Polyline outR = offsetPolyline(center, -(e.width * 0.5f + e.sidewalk));
            const size_t sm = m_flatMesh.vertices.size();
            const size_t si = m_flatMesh.indices.size();
            appendSidewalk(m_flatMesh, outL, left, false);
            appendSidewalk(m_flatMesh, right, outR, true);
            m_flatMesh.setMaterial(sm, materialValue(Material::Slabs));
            m_parts.push_back({sm, m_flatMesh.vertices.size(), si, m_flatMesh.indices.size(), id, 0});
            m_parts.back().left = outL;
            m_parts.back().right = outR;
            m_boundaries.push_back({outL, e.type, e.sidewalk});
            m_boundaries.push_back({outR, e.type, e.sidewalk});
            area = ringOf(offsetPolyline(center, e.width * 0.5f + e.sidewalk - kAreaShrink),
                          offsetPolyline(center, -(e.width * 0.5f + e.sidewalk - kAreaShrink)));
        } else {
            m_boundaries.push_back({left, e.type});
            m_boundaries.push_back({right, e.type});
        }
        m_areas.push_back(std::move(area));

        // Sackgassen: Ecken der Fahrbahn als Einrastpunkte
        if (m_nodes.at(e.a).edges.size() < 2) {
            m_corners.push_back(left.front());
            m_corners.push_back(right.front());
        }
        if (m_nodes.at(e.b).edges.size() < 2) {
            m_corners.push_back(left.back());
            m_corners.push_back(right.back());
        }
    }

    // ------------------------------------------------------------------------
    // 3) Kreuzungsflächen und durchgehende Randlinien um die Ecken
    // ------------------------------------------------------------------------
    for (const auto& [nodeId, j] : junctions) {
        const size_t n = j.ends.size();
        // Ränder eines Straßenendes, jeweils vom Knoten weg laufend
        auto outLeft = [&](const End& end) {
            const Sides& s = sides.at(end.edge);
            return end.atStart ? s.left : Polyline(s.right.rbegin(), s.right.rend());
        };
        auto outRight = [&](const End& end) {
            const Sides& s = sides.at(end.edge);
            return end.atStart ? s.right : Polyline(s.left.rbegin(), s.left.rend());
        };

        RoadType widest = RoadType::Alley;
        for (const End& end : j.ends) {
            widest = std::max(widest, m_edges.at(end.edge).type);
        }

        Polyline polygon;
        for (size_t i = 0; i < n; ++i) {
            const End& a = j.ends[i];
            const End& b = j.ends[(i + 1) % n];
            const Polyline aLeft = outLeft(a);
            const Polyline bRight = outRight(b);
            const Corner& corner = j.corners[i];

            // Bei Rundung am echten Rand: Stücke des echten Randes zwischen Fahrbahnende und
            // Rundung mitnehmen, damit keine Lücke entsteht (gekrümmte Straßen)
            Polyline beforeCorner;
            Polyline afterCorner;
            if (corner.onRealEdges) {
                const float endA = closestPointOnPolyline(a.leftFull, aLeft.front()).arcLength;
                const float endB = closestPointOnPolyline(b.rightFull, bRight.front()).arcLength;
                beforeCorner = interiorPointsBetween(a.leftFull, endA, corner.arcA);
                afterCorner = interiorPointsBetween(b.rightFull, corner.arcB, endB);
            }

            polygon.push_back(outRight(a).front());
            polygon.push_back(aLeft.front());
            polygon.insert(polygon.end(), beforeCorner.begin(), beforeCorner.end());
            polygon.insert(polygon.end(), corner.points.begin(), corner.points.end());
            polygon.insert(polygon.end(), afterCorner.begin(), afterCorner.end());

            // Randlinie: linker Rand von a (von weit weg zum Knoten), Ecke, rechter Rand von b
            Polyline chain(aLeft.rbegin(), aLeft.rend());
            chain.insert(chain.end(), beforeCorner.begin(), beforeCorner.end());
            chain.insert(chain.end(), corner.points.begin(), corner.points.end());
            chain.insert(chain.end(), afterCorner.begin(), afterCorner.end());
            chain.insert(chain.end(), bRight.begin(), bRight.end());
            const float sw = std::max(m_edges.at(a.edge).sidewalk, m_edges.at(b.edge).sidewalk);
            const RoadType chainType = std::max(m_edges.at(a.edge).type, m_edges.at(b.edge).type);
            if (sw > 0.0f) {
                // Gehweg um die Ecke (Außenkante liegt in Richtung -offset der Kette)
                Polyline cornerLine{aLeft.front()};
                cornerLine.insert(cornerLine.end(), beforeCorner.begin(), beforeCorner.end());
                cornerLine.insert(cornerLine.end(), corner.points.begin(), corner.points.end());
                cornerLine.insert(cornerLine.end(), afterCorner.begin(), afterCorner.end());
                cornerLine.push_back(bRight.front());
                cornerLine = removeDuplicatePoints(cornerLine, 0.01f);
                if (cornerLine.size() >= 2) {
                    const Polyline outer = offsetPolyline(cornerLine, -sw);
                    const size_t sm = m_flatMesh.vertices.size();
                    const size_t si = m_flatMesh.indices.size();
                    appendSidewalk(m_flatMesh, cornerLine, outer, true);
                    m_flatMesh.setMaterial(sm, materialValue(Material::Slabs));
                    m_parts.push_back({sm, m_flatMesh.vertices.size(), si, m_flatMesh.indices.size(), 0, nodeId});
                    m_areas.push_back(ringOf(cornerLine, offsetPolyline(cornerLine, -(sw - kAreaShrink))));
                }
                m_boundaries.push_back({offsetPolyline(removeDuplicatePoints(chain, 0.01f), -sw), chainType, sw});
            } else {
                m_boundaries.push_back({removeDuplicatePoints(chain, 0.01f), chainType});
            }

            // Einrastpunkte: Bordsteinecke (Mitte des Bogens) und Anfang/Ende der Rundung
            if (corner.kind == Corner::Rounded) {
                m_corners.push_back(corner.points.front());
                m_corners.push_back(corner.points[corner.points.size() / 2]);
                m_corners.push_back(corner.points.back());
            }
        }
        polygon = removeDuplicatePoints(polygon, 0.01f);
        if (polygon.size() >= 3) {
            const size_t mark = m_flatMesh.vertices.size();
            const size_t markI = m_flatMesh.indices.size();
            // gleiche Farbe wie die Fahrbahn: keine sichtbaren Nahtkanten
            const bool footNode = !isCarRoad(widest);
            appendPolygon(m_flatMesh, polygon, (footNode ? kFootpathY : kRoadHeight) + 0.004f, style(widest).surface);
            m_flatMesh.setMaterial(mark, roadMaterial(widest));
            m_parts.push_back({mark, m_flatMesh.vertices.size(), markI, m_flatMesh.indices.size(), 0, nodeId});
            m_areas.push_back(insetPolygon(polygon, kAreaShrink));
            if (!footNode) {
                m_carAreas.push_back(m_areas.back());
            }
        }
    }

    // ------------------------------------------------------------------------
    // 4) Zebrastreifen: wo ein Fußweg eine Fahrbahn quert
    // ------------------------------------------------------------------------
    for (const auto& [fid, f] : m_edges) {
        if (isCarRoad(f.type)) {
            continue;
        }
        for (const auto& [rid, r] : m_edges) {
            if (!isCarRoad(r.type)) {
                continue;
            }
            const float len = polylineLength(r.path);
            float walkR = 0.0f;
            for (size_t j = 0; j + 1 < r.path.size(); ++j) {
                const float segR = glm::distance(r.path[j], r.path[j + 1]);
                for (size_t i = 0; i + 1 < f.path.size(); ++i) {
                    float t = 0.0f;
                    float u = 0.0f;
                    if (!segmentIntersection(f.path[i], f.path[i + 1], r.path[j], r.path[j + 1], t, u)) {
                        continue;
                    }
                    Zebra z;
                    z.edge = rid;
                    z.footEdge = fid;
                    z.arc = walkR + u * segR;
                    z.pos = f.path[i] + (f.path[i + 1] - f.path[i]) * t;
                    if (z.arc < m_trims[{rid, true}] + 0.5f || z.arc > len - m_trims[{rid, false}] - 0.5f) {
                        continue; // in einer Kreuzungsfläche: kein Zebrastreifen
                    }
                    z.along = glm::normalize(r.path[j + 1] - r.path[j]);
                    z.across = glm::vec2(-z.along.y, z.along.x);
                    z.half = r.width * 0.5f;
                    z.sidewalk = r.sidewalk;
                    z.length = 3.0f;
                    m_zebras.push_back(z);

                    // Balken parallel zur Straße, quer über die ganze Fahrbahn verteilt
                    const size_t zm = m_flatMesh.vertices.size();
                    const size_t zi = m_flatMesh.indices.size();
                    constexpr float kBar = 0.5f;
                    const float usable = r.width - 0.6f;
                    const int bars = std::max(2, static_cast<int>(std::floor((usable + kBar) / (2.0f * kBar))));
                    const float span = static_cast<float>(bars) * 2.0f * kBar - kBar;
                    for (int b = 0; b < bars; ++b) {
                        const float off = -span * 0.5f + kBar * 0.5f + static_cast<float>(b) * 2.0f * kBar;
                        const glm::vec2 c = z.pos + z.across * off;
                        appendRibbon(m_flatMesh, {c - z.along * (z.length * 0.5f), c + z.along * (z.length * 0.5f)}, kBar,
                                     kRoadHeight + 0.012f, kZebraColor);
                    }
                    m_flatMesh.setMaterial(zm, materialValue(Material::Paint));
                    m_parts.push_back({zm, m_flatMesh.vertices.size(), zi, m_flatMesh.indices.size(), rid, 0});
                }
                walkR += segR;
            }
        }
    }
    placeLamps();
    applyHeights();
}

void RoadNetwork::placeLamps() {
    m_flatLamps.clear();
    auto onRoad = [&](glm::vec2 p) {
        for (const Polyline& area : m_carAreas) {
            if (pointInPolygon(area, p)) {
                return true;
            }
        }
        return false;
    };
    auto tooClose = [&](glm::vec2 p) {
        for (const Lamp& l : m_flatLamps) {
            if (glm::distance(l.position, p) < 6.0f) {
                return true;
            }
        }
        return false;
    };
    for (const auto& [id, e] : m_edges) {
        if (!isCarRoad(e.type)) {
            continue; // Fußwege ohne eigene Laternen
        }
        float spacing = 12.0f;
        bool bothSides = false;
        if (e.type == RoadType::Avenue) {
            spacing = 13.0f;
            bothSides = true;
        } else if (e.type == RoadType::Alley) {
            spacing = 15.0f;
        }
        const float length = polylineLength(e.path);
        const float half = e.width * 0.5f;
        const float side = half + (e.sidewalk > 0.0f ? 0.45f : 0.55f); // auf dem Gehweg, knapp neben der Bordsteinkante
        // Nur auf dem Stück zwischen den Kreuzungen verteilen: Kreuzungsflächen (mit Bordsteinrundung)
        // reichen etwa so weit wie die breiteste einmündende Straße plus Rundung.
        auto endMargin = [&](uint32_t nodeId) {
            const Node& node = m_nodes.at(nodeId);
            if (node.edges.size() < 2) {
                return 1.5f; // Sackgasse: bis kurz vor das Ende
            }
            float widest = 0.0f;
            for (uint32_t other : node.edges) {
                widest = std::max(widest, m_edges.at(other).width);
            }
            return widest * 0.5f + 5.0f;
        };
        const float s0 = endMargin(e.a);
        const float s1 = length - endMargin(e.b);
        if (s1 - s0 < 1.0f) {
            continue; // Stück zwischen zwei Kreuzungen zu kurz
        }
        const int count = std::max(1, static_cast<int>(std::floor((s1 - s0) / spacing)) + 1);
        const float step = count > 1 ? (s1 - s0) / static_cast<float>(count - 1) : 0.0f;
        for (int i = 0; i < count; ++i) {
            const float sBase = count > 1 ? s0 + step * static_cast<float>(i) : (s0 + s1) * 0.5f;
            for (int k = 0; k < (bothSides ? 2 : 1); ++k) {
                const float sign = bothSides ? (k == 0 ? 1.0f : -1.0f) : ((i + static_cast<int>(id)) % 2 == 0 ? 1.0f : -1.0f);
                // Liegt der Platz doch auf einer Fahrbahn (z. B. schräge Einmündung), etwas verschieben
                for (float shift : {0.0f, 2.5f, -2.5f, 5.0f, -5.0f}) {
                    const float s = std::clamp(sBase + shift, 0.5f, length - 0.5f);
                    const Polyline rest = trimStart(e.path, s);
                    if (rest.size() < 2) {
                        continue;
                    }
                    const glm::vec2 d = glm::normalize(rest[1] - rest[0]);
                    const glm::vec2 left(-d.y, d.x);
                    const glm::vec2 p = rest[0] + left * (side * sign);
                    if (onRoad(p) || tooClose(p)) {
                        continue;
                    }
                    m_flatLamps.push_back({p, -left * sign, id, 0.0f});
                    break;
                }
            }
        }
    }
}


// ===========================================================================
// Höhen: Rampen über Geländestufen, Brücken über Flüssen
// ===========================================================================

namespace {

// Wie hoch und steil Brücken je Straßentyp werden
struct BridgeStyle {
    float grade;     // Steigung der Auffahrt
    float clearance; // Fahrbahn über dem Wasser (bei kurzem Feld)
    float perMeter;  // zusätzlich je Meter Feldlänge
    float maxClear;
    float hump;      // Wölbung der Fahrbahn je Meter Feldlänge
    float maxHump;
};
BridgeStyle bridgeStyle(RoadType type) {
    switch (type) {
    case RoadType::Alley: return {0.12f, 1.5f, 0.03f, 2.2f, 0.025f, 0.45f};  // Holzsteg
    case RoadType::Street: return {0.09f, 1.9f, 0.08f, 3.4f, 0.04f, 0.70f}; // Steinbogen
    case RoadType::Avenue: return {0.08f, 2.2f, 0.05f, 3.2f, 0.008f, 0.15f}; // breite Brücke
    }
    return {0.1f, 2.0f, 0.05f, 3.0f, 0.02f, 0.3f};
}

constexpr float kRampGrade = 0.10f; // Rampen über Geländestufen

} // namespace

void RoadNetwork::updateHeights(const Terrain* terrain) {
    m_terrain = terrain;
    applyHeights();
}

float RoadNetwork::nodeHeight(uint32_t node) const {
    const auto it = m_nodeHeights.find(node);
    return it != m_nodeHeights.end() ? it->second : 0.0f;
}

float RoadNetwork::heightOnEdge(uint32_t edge, float arc) const {
    const auto it = m_profiles.find(edge);
    if (it == m_profiles.end() || it->second.arcs.size() < 2) {
        return 0.0f;
    }
    const Profile& p = it->second;
    const float len = p.arcs.back();
    const float f = std::clamp(arc / std::max(len, 1e-4f), 0.0f, 1.0f) * static_cast<float>(p.arcs.size() - 1);
    const size_t i = std::min(static_cast<size_t>(f), p.arcs.size() - 2);
    return glm::mix(p.heights[i], p.heights[i + 1], f - static_cast<float>(i));
}

std::vector<Terrain::Corridor> RoadNetwork::corridors() const {
    std::vector<Terrain::Corridor> out;
    for (const auto& [id, p] : m_profiles) {
        const Edge& e = m_edges.at(id);
        if (isCarRoad(e.type)) {
            Terrain::Corridor c;
            c.path = p.samples;
            c.heights = p.heights;
            c.bridge = p.bridge;
            c.halfWidth = outerWidth(e) * 0.5f;
            out.push_back(std::move(c));
            continue;
        }
        // Fußweg: nur die Stücke neben den Straßen (auf der Fahrbahn bestimmt die Straße den Boden)
        Terrain::Corridor c;
        c.halfWidth = e.width * 0.5f;
        auto flush = [&]() {
            if (c.path.size() >= 2) {
                c.bridge.resize(c.path.size() - 1);
                out.push_back(c);
            }
            c.path.clear();
            c.heights.clear();
            c.bridge.clear();
        };
        for (size_t i = 0; i < p.samples.size(); ++i) {
            bool onRoad = false;
            for (const auto& [rid, r] : m_edges) {
                if (isCarRoad(r.type) &&
                    closestPointOnPolyline(r.path, p.samples[i]).distance < outerWidth(r) * 0.5f + e.width * 0.5f) {
                    onRoad = true;
                    break;
                }
            }
            if (onRoad) {
                flush();
                continue;
            }
            if (!c.path.empty() && i > 0 && i - 1 < p.bridge.size()) {
                c.bridge.push_back(p.bridge[i - 1]);
            }
            c.path.push_back(p.samples[i]);
            c.heights.push_back(p.heights[i]);
        }
        flush();
    }
    return out;
}

void RoadNetwork::applyHeights() {
    m_mesh = m_flatMesh;
    m_lamps = m_flatLamps;
    m_profiles.clear();
    m_nodeHeights.clear();
    m_bridges.clear();
    if (!m_terrain) {
        return;
    }
    const Terrain& terrain = *m_terrain;

    // 1) Jede Straße etwa alle Meter abtasten und Brückenfelder (Wasser oder Ufer darunter) finden
    struct Span {
        size_t i0 = 0; // erster/letzter Abtastpunkt des Felds (inkl. 1 m Widerlager)
        size_t i1 = 0;
        float s0 = 0.0f;
        float s1 = 0.0f;
        float deck = 0.0f;
        float hump = 0.0f;
        float grade = 0.1f;
    };
    std::map<uint32_t, std::vector<Span>> spans;
    for (const auto& [id, e] : m_edges) {
        Profile pr;
        const float len = polylineLength(e.path);
        const int n = std::max(2, static_cast<int>(std::ceil(len)) + 1);
        for (int i = 0; i < n; ++i) {
            const float s = len * static_cast<float>(i) / static_cast<float>(n - 1);
            pr.arcs.push_back(s);
            pr.samples.push_back(pointAtArc(e.path, s));
        }
        std::vector<uint8_t> wet(static_cast<size_t>(n), 0);
        for (int i = 0; i < n; ++i) {
            const glm::vec2 a = pr.samples[static_cast<size_t>(std::max(i - 1, 0))];
            const glm::vec2 b = pr.samples[static_cast<size_t>(std::min(i + 1, n - 1))];
            const glm::vec2 d = glm::length(b - a) > 1e-5f ? glm::normalize(b - a) : glm::vec2(1.0f, 0.0f);
            const glm::vec2 side = glm::vec2(-d.y, d.x) * (e.width * 0.5f);
            const glm::vec2 p = pr.samples[static_cast<size_t>(i)];
            const float edgeDist = std::min({terrain.riverEdgeAt(p), terrain.riverEdgeAt(p + side), terrain.riverEdgeAt(p - side)});
            wet[static_cast<size_t>(i)] = edgeDist < 1.2f ? 1 : 0;
        }
        const BridgeStyle bs = bridgeStyle(e.type);
        std::vector<Span> list;
        for (int i = 0; i < n;) {
            if (!wet[static_cast<size_t>(i)]) {
                ++i;
                continue;
            }
            int j = i;
            while (j + 1 < n && wet[static_cast<size_t>(j + 1)]) {
                ++j;
            }
            Span sp;
            sp.i0 = static_cast<size_t>(std::max(i - 1, 0));
            sp.i1 = static_cast<size_t>(std::min(j + 1, n - 1));
            sp.s0 = pr.arcs[sp.i0];
            sp.s1 = pr.arcs[sp.i1];
            const float spanLen = sp.s1 - sp.s0;
            sp.deck = Terrain::kWaterLevel + std::min(bs.clearance + bs.perMeter * spanLen, bs.maxClear);
            sp.hump = std::min(bs.hump * spanLen, bs.maxHump);
            sp.grade = bs.grade;
            list.push_back(sp);
            i = j + 1;
        }
        pr.bridge.assign(static_cast<size_t>(n - 1), 0);
        for (const Span& sp : list) {
            for (size_t k = sp.i0; k < sp.i1; ++k) {
                pr.bridge[k] = 1;
            }
        }
        spans[id] = std::move(list);
        m_profiles[id] = std::move(pr);
    }
    // Mindesthöhe durch Brücken (Feld mit Wölbung, davor/dahinter Auffahrt)
    auto deckRamp = [&](uint32_t id, float s) {
        float h = -1e9f;
        for (const Span& sp : spans[id]) {
            if (s >= sp.s0 && s <= sp.s1) {
                const float u = 2.0f * (s - sp.s0) / std::max(sp.s1 - sp.s0, 1e-3f) - 1.0f;
                h = std::max(h, sp.deck + sp.hump * (1.0f - u * u));
            } else {
                const float dist = s < sp.s0 ? sp.s0 - s : s - sp.s1;
                h = std::max(h, sp.deck - sp.grade * dist);
            }
        }
        return h;
    };

    // 2) Knotenhöhen: Stufe des Geländes, an Kreuzungen ein ebenes Stück
    // Ebenes Stück einer Straße am Knoten: mindestens bis dorthin, wo ihre Fahrbahn an der Kreuzungsfläche
    // beginnt (bei breiten, schräg zusammentreffenden Straßen weit draußen), sonst entsteht dort eine Stufe
    auto flatZone = [&](uint32_t node, uint32_t eid) {
        const Node& nd = m_nodes.at(node);
        if (nd.edges.size() < 2) {
            return 0.0f;
        }
        const Edge& e = m_edges.at(eid);
        return std::max(trimRadius(node), edgeTrim(eid, e.a == node)) + 1.5f;
    };
    for (const auto& [nid, nd] : m_nodes) {
        float h = static_cast<float>(terrain.levelAt(nd.position)) * Terrain::kStep;
        for (uint32_t eid : nd.edges) {
            const Edge& e = m_edges.at(eid);
            const float len = m_profiles[eid].arcs.back();
            const float s = e.a == nid ? std::min(flatZone(nid, eid), len) : std::max(len - flatZone(nid, eid), 0.0f);
            h = std::max(h, deckRamp(eid, s));
        }
        m_nodeHeights[nid] = h;
    }

    // 3) Höhenverlauf je Straße: Stufen des Geländes, gleitend gemittelt -> Rampen mit kRampGrade;
    //    an den Knoten eben auf Knotenhöhe; über Brücken mindestens die Brückenrampe
    for (auto& [id, pr] : m_profiles) {
        const Edge& e = m_edges.at(id);
        const size_t n = pr.samples.size();
        const float len = pr.arcs.back();
        const float ds = len / static_cast<float>(n - 1);
        std::vector<float> level(n);
        for (size_t i = 0; i < n; ++i) {
            level[i] = static_cast<float>(terrain.levelAt(pr.samples[i])) * Terrain::kStep;
        }
        const int r = std::max(1, static_cast<int>(std::round(0.5f * Terrain::kStep / kRampGrade / std::max(ds, 1e-3f))));
        pr.heights.assign(n, 0.0f);
        for (size_t i = 0; i < n; ++i) {
            float sum = 0.0f;
            for (int k = -r; k <= r; ++k) {
                sum += level[static_cast<size_t>(std::clamp(static_cast<int>(i) + k, 0, static_cast<int>(n) - 1))];
            }
            pr.heights[i] = sum / static_cast<float>(2 * r + 1);
        }
        const float ha = m_nodeHeights[e.a];
        const float hb = m_nodeHeights[e.b];
        const float fa = flatZone(e.a, id);
        const float fb = flatZone(e.b, id);
        // Übergang zum Gelände: normal 10 m; ist die Straße zwischen den ebenen Stücken kürzer, teilen sich
        // beide Enden den Rest (sonst würde das eine Ende das andere überschreiben)
        constexpr float kBlend = 10.0f;
        const float gap = len - fa - fb;
        const float blend = std::min(kBlend, gap * 0.5f);
        // Reicht es nicht einmal für beide ebenen Stücke: gleichmäßige Rampe zwischen den Kreuzungskanten
        const float ta = m_nodes.at(e.a).edges.size() >= 2 ? edgeTrim(id, true) : 0.0f;
        const float tb = m_nodes.at(e.b).edges.size() >= 2 ? edgeTrim(id, false) : 0.0f;
        for (size_t i = 0; i < n; ++i) {
            const float s = pr.arcs[i];
            float h = pr.heights[i];
            if (blend <= 0.05f) {
                const float s0 = std::min(ta, len);
                const float s1 = std::max(len - tb, s0);
                const float t = s1 - s0 > 1e-3f ? std::clamp((s - s0) / (s1 - s0), 0.0f, 1.0f) : 0.5f;
                h = glm::mix(ha, hb, t);
            } else {
                const float wa = std::clamp(1.0f - (s - fa) / blend, 0.0f, 1.0f);
                const float wb = std::clamp(1.0f - (len - s - fb) / blend, 0.0f, 1.0f);
                h = glm::mix(h, ha, wa);
                h = glm::mix(h, hb, wb);
            }
            pr.heights[i] = std::max(h, deckRamp(id, s));
        }
        for (const Span& sp : spans[id]) {
            Bridge b;
            b.edge = id;
            b.type = e.type;
            b.width = e.width;
            // Brücke reicht bis dahin, wo die Fahrbahn wieder auf dem Boden liegt (Auffahrt auf dem Damm)
            b.path.assign(pr.samples.begin() + static_cast<std::ptrdiff_t>(sp.i0),
                          pr.samples.begin() + static_cast<std::ptrdiff_t>(sp.i1) + 1);
            b.heights.assign(pr.heights.begin() + static_cast<std::ptrdiff_t>(sp.i0),
                             pr.heights.begin() + static_cast<std::ptrdiff_t>(sp.i1) + 1);
            b.deck = sp.deck;
            b.waterStart = 1.0f * ds; // Widerlager: je 1 Abtastpunkt
            b.waterEnd = sp.s1 - sp.s0 - 1.0f * ds;
            m_bridges.push_back(std::move(b));
        }
    }

    // 3b) Fußwege, die eine Straße queren: auf der Fahrbahn auf Straßenhöhe, davor sanft angeglichen
    for (auto& [id, pr] : m_profiles) {
        if (isCarRoad(m_edges.at(id).type)) {
            continue;
        }
        for (size_t i = 0; i < pr.samples.size(); ++i) {
            const glm::vec2 p = pr.samples[i];
            for (const auto& [rid, r] : m_edges) {
                if (!isCarRoad(r.type)) {
                    continue;
                }
                const ClosestPoint cp = closestPointOnPolyline(r.path, p);
                const float inner = outerWidth(r) * 0.5f;
                if (cp.distance > inner + 6.0f) {
                    continue;
                }
                const float roadH = heightOnEdge(rid, cp.arcLength);
                const float t = std::clamp((cp.distance - inner) / 6.0f, 0.0f, 1.0f);
                pr.heights[i] = glm::mix(roadH, pr.heights[i], t * t * (3.0f - 2.0f * t));
            }
        }
    }

    // 4) Mesh anheben (Fahrbahnen entlang ihres Verlaufs, Kreuzungen auf Knotenhöhe), Normalen neu
    for (const MeshPart& part : m_parts) {
        for (size_t v = part.vBegin; v < part.vEnd; ++v) {
            Vertex& vx = m_mesh.vertices[v];
            if (part.edge != 0) {
                const Edge& e = m_edges.at(part.edge);
                vx.position.y += heightOnEdge(part.edge, closestPointOnPolyline(e.path, glm::vec2(vx.position.x, vx.position.z)).arcLength);
            } else {
                vx.position.y += nodeHeight(part.node);
            }
        }
        if (part.edge == 0) {
            continue; // Kreuzungen bleiben eben
        }
        std::vector<glm::vec3> nrm(part.vEnd - part.vBegin, glm::vec3(0.0f));
        for (size_t k = part.iBegin; k + 2 < part.iEnd; k += 3) {
            const uint32_t i0 = m_mesh.indices[k];
            const uint32_t i1 = m_mesh.indices[k + 1];
            const uint32_t i2 = m_mesh.indices[k + 2];
            const glm::vec3 a = m_mesh.vertices[i0].position;
            glm::vec3 fn = glm::cross(m_mesh.vertices[i1].position - a, m_mesh.vertices[i2].position - a);
            if (fn.y < 0.0f) {
                fn = -fn;
            }
            for (uint32_t i : {i0, i1, i2}) {
                if (i >= part.vBegin && i < part.vEnd) {
                    nrm[i - part.vBegin] += fn;
                }
            }
        }
        for (size_t v = part.vBegin; v < part.vEnd; ++v) {
            const glm::vec3 nn = nrm[v - part.vBegin];
            if (glm::length(nn) > 1e-8f) {
                m_mesh.vertices[v].normal = glm::normalize(nn);
            }
        }
    }


    // 4b) Seitenwände: von der Fahrbahnkante senkrecht hinunter bis unter den Boden. Auf Rampen und
    // Dämmen sieht man so eine Bruchsteinmauer statt eines Spalts unter der Straße; auf Brücken keine
    if (m_terrain != nullptr) {
        const glm::vec3 wallColor(0.56f, 0.53f, 0.49f);
        const size_t wallMark = m_mesh.vertices.size();
        for (const MeshPart& part : m_parts) {
            if (part.edge == 0) {
                continue;
            }
            const Edge& e = m_edges.at(part.edge);
            const auto prof = m_profiles.find(part.edge);
            for (int s = 0; s < 2; ++s) {
                const Polyline& line = s == 0 ? part.left : part.right;
                for (size_t i = 0; i + 1 < line.size(); ++i) {
                    const glm::vec2 a = line[i];
                    const glm::vec2 b = line[i + 1];
                    const glm::vec2 d = b - a;
                    if (glm::length(d) < 1e-4f) {
                        continue;
                    }
                    const glm::vec2 mid = 0.5f * (a + b);
                    if (prof != m_profiles.end() && !prof->second.bridge.empty()) {
                        const ClosestPoint cp = closestPointOnPolyline(prof->second.samples, mid);
                        if (prof->second.bridge[std::min(cp.segment, prof->second.bridge.size() - 1)] != 0) {
                            continue; // Brücke: eigene Widerlager und Geländer
                        }
                    }
                    const float top0 = e.sidewalk > 0.0f ? kRoadHeight + kCurbHeight : kRoadHeight;
                    const float topA = top0 + heightOnEdge(part.edge, closestPointOnPolyline(e.path, a).arcLength);
                    const float topB = top0 + heightOnEdge(part.edge, closestPointOnPolyline(e.path, b).arcLength);
                    const float groundA = m_terrain->heightAt(a);
                    const float groundB = m_terrain->heightAt(b);
                    if (groundA > topA - 0.03f && groundB > topB - 0.03f) {
                        continue; // Boden reicht bis an die Fahrbahn
                    }
                    const float botA = std::min(groundA, topA) - 0.5f;
                    const float botB = std::min(groundB, topB) - 0.5f;
                    // nach außen (weg von der Fahrbahn)
                    glm::vec2 out = glm::normalize(glm::vec2(d.y, -d.x));
                    const glm::vec2 toCenter = closestPointOnPolyline(e.path, mid).point - mid;
                    if (glm::dot(out, toCenter) > 0.0f) {
                        out = -out;
                    }
                    const glm::vec3 n(out.x, 0.0f, out.y);
                    const auto base = static_cast<uint32_t>(m_mesh.vertices.size());
                    m_mesh.vertices.push_back({glm::vec3(a.x, botA, a.y), n, wallColor});
                    m_mesh.vertices.push_back({glm::vec3(b.x, botB, b.y), n, wallColor});
                    m_mesh.vertices.push_back({glm::vec3(b.x, topB, b.y), n, wallColor});
                    m_mesh.vertices.push_back({glm::vec3(a.x, topA, a.y), n, wallColor});
                    // Umlauf so, dass die Vorderseite nach außen zeigt
                    const glm::vec3 fn = glm::cross(m_mesh.vertices[base + 1].position - m_mesh.vertices[base].position,
                                                    m_mesh.vertices[base + 2].position - m_mesh.vertices[base].position);
                    if (glm::dot(fn, n) >= 0.0f) {
                        m_mesh.indices.insert(m_mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
                    } else {
                        m_mesh.indices.insert(m_mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
                    }
                }
            }
        }
        m_mesh.setMaterial(wallMark, materialValue(Material::Stone));
    }
    // 5) Laternen: Höhe der Fahrbahn daneben; auf Brücken keine (die Brücke bringt eigene mit)
    std::vector<Lamp> lamps;
    for (Lamp l : m_lamps) {
        const auto it = m_profiles.find(l.edge);
        if (it != m_profiles.end()) {
            const ClosestPoint cp = closestPointOnPolyline(it->second.samples, l.position);
            // auf der Brücke und bis 6 m davor keine (dort stehen die Brückenlaternen)
            const std::vector<uint8_t>& br = it->second.bridge;
            bool nearBridge = false;
            for (size_t k = cp.segment > 6 ? cp.segment - 6 : 0; k < std::min(cp.segment + 7, br.size()); ++k) {
                nearBridge = nearBridge || br[k] != 0;
            }
            if (nearBridge) {
                continue;
            }
            l.height = heightOnEdge(l.edge, cp.arcLength);
            if (const Edge* le = edge(l.edge); le != nullptr && le->sidewalk > 0.0f) {
                l.height += kCurbHeight; // steht auf dem erhöhten Gehweg
            }
        }
        lamps.push_back(l);
    }
    m_lamps = std::move(lamps);
}
} // namespace tt

namespace tt {

float RoadNetwork::edgeTrim(uint32_t edge, bool atStart) const {
    const auto it = m_trims.find({edge, atStart});
    return it != m_trims.end() ? it->second : 0.0f;
}

} // namespace tt
