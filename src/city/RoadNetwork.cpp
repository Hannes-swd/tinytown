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
};

const glm::vec3 kCenterLine(0.95f, 0.93f, 0.86f);

constexpr float kCurveStep = 2.0f;     // Meter zwischen Kurvenpunkten
constexpr float kMinEdgeLength = 0.5f;

const RoadStyle& style(RoadType type) { return kStyles[static_cast<size_t>(type)]; }

// Gassen sind gepflastert, Straßen asphaltiert
float roadMaterial(RoadType type) {
    return materialValue(type == RoadType::Alley ? Material::Cobble : Material::Asphalt);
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

void appendDashes(MeshData& mesh, const Polyline& line, float y) {
    constexpr float kDash = 2.5f;
    constexpr float kGap = 3.0f;
    const float total = polylineLength(line);
    for (float s = 1.5f; s + 0.5f < total - 1.5f; s += kDash + kGap) {
        const float e = std::min(s + kDash, total - 1.5f);
        Polyline dash{pointAtArc(line, s)};
        const Polyline inner = interiorPointsBetween(line, s, e);
        dash.insert(dash.end(), inner.begin(), inner.end());
        dash.push_back(pointAtArc(line, e));
        appendRibbon(mesh, dash, 0.3f, y, kCenterLine);
    }
}

} // namespace

float roadWidth(RoadType type) { return style(type).width; }
const char* roadTypeName(RoadType type) { return style(type).name; }

// ===========================================================================
// Graph-Grundoperationen
// ===========================================================================

uint32_t RoadNetwork::addNode(glm::vec2 position) {
    const uint32_t id = m_nextId++;
    m_nodes[id].position = position;
    return id;
}

uint32_t RoadNetwork::addEdge(uint32_t a, uint32_t b, Polyline path, RoadType type) {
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
    e.width = roadWidth(type);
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
    addEdge(e.a, mid, std::move(first), e.type);
    addEdge(mid, e.b, std::move(second), e.type);
    return mid;
}

uint32_t RoadNetwork::resolveEndpoint(glm::vec2 p) {
    if (const uint32_t n = nodeNear(p, 0.5f)) {
        return n;
    }
    // Auf einer bestehenden Straße: Einmündung
    for (const auto& [id, e] : m_edges) {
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

void RoadNetwork::addRoad(const std::vector<glm::vec2>& clickPoints, RoadType type, const std::vector<bool>& sharp) {
    if (clickPoints.size() < 2) {
        return;
    }
    Polyline remaining = samplePath(clickPoints, sharp, kCurveStep);
    if (remaining.size() < 2 || polylineLength(remaining) < 1.0f) {
        return;
    }

    uint32_t current = resolveEndpoint(remaining.front());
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
            addEdge(current, crossing, std::move(part), type);
            current = crossing;
        }
        remaining = std::move(rest);
    }

    const uint32_t end = resolveEndpoint(remaining.back());
    addEdge(current, end, std::move(remaining), type);

    rebuild();
}

RoadNetwork::RoadCheck RoadNetwork::checkRoad(const std::vector<glm::vec2>& clickPoints, RoadType type,
                                              const std::vector<bool>& sharp) const {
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
    const float halfNew = roadWidth(type) * 0.5f;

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

    // 1) Echte Kreuzungen
    for (const auto& [id, e] : m_edges) {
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
                addZone(x, e.width, s);
            }
        }
    }

    // 2) Anfang und Ende: an einem Knoten oder auf einer Straße angeschlossen
    auto endpoint = [&](glm::vec2 p, glm::vec2 dir) -> bool {
        if (const uint32_t n = nodeNear(p, 0.5f)) {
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
                addZone(p, e.width, sinBetween(out, dir));
            }
            return true;
        }
        for (const auto& [id, e] : m_edges) {
            const ClosestPoint cp = closestPointOnPolyline(e.path, p);
            if (cp.distance < 0.5f) {
                const glm::vec2 tangent = e.path[cp.segment + 1] - e.path[cp.segment];
                const float s = sinBetween(tangent, dir);
                if (s < kMinSin) {
                    return false;
                }
                addZone(p, e.width, s);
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
            const float d = closestPointOnPolyline(e.path, p).distance;
            if (d < halfNew + e.width * 0.5f + kClearance) {
                return fail(p, "Zu nah an einer anderen Straße");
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
        if (cp.distance <= e.width * 0.5f && cp.distance < bestDist) {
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

RoadNetwork::Snap RoadNetwork::snapToRoad(glm::vec2 p, float radius) const {
    Snap snap;
    // Knoten (Enden, Kreuzungen): fangen auch, wenn man irgendwo auf die Kreuzungsfläche klickt
    float bestNode = 1e30f;
    for (const auto& [id, node] : m_nodes) {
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
    m_mesh = {};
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
                const float radius = std::clamp(std::min(a.half, b.half), 1.5f, 4.0f);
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

        const Polyline center = trimEnd(trimStart(e.path, startTrim), endTrim);
        const Polyline left = offsetPolyline(center, e.width * 0.5f);
        const Polyline right = offsetPolyline(center, -e.width * 0.5f);

        const size_t mark = m_mesh.vertices.size();
        appendStrip(m_mesh, left, right, kRoadHeight, style(e.type).surface);
        m_mesh.setMaterial(mark, roadMaterial(e.type));
        if (e.type == RoadType::Avenue) {
            appendDashes(m_mesh, center, kRoadHeight + 0.01f);
        }
        m_boundaries.push_back({left, e.type});
        m_boundaries.push_back({right, e.type});
        sides[id] = {left, right};

        Polyline area = offsetPolyline(center, e.width * 0.5f - kAreaShrink);
        const Polyline areaRight = offsetPolyline(center, -(e.width * 0.5f - kAreaShrink));
        area.insert(area.end(), areaRight.rbegin(), areaRight.rend());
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
            m_boundaries.push_back({removeDuplicatePoints(chain, 0.01f), std::max(m_edges.at(a.edge).type,
                                                                                   m_edges.at(b.edge).type)});

            // Einrastpunkte: Bordsteinecke (Mitte des Bogens) und Anfang/Ende der Rundung
            if (corner.kind == Corner::Rounded) {
                m_corners.push_back(corner.points.front());
                m_corners.push_back(corner.points[corner.points.size() / 2]);
                m_corners.push_back(corner.points.back());
            }
        }
        polygon = removeDuplicatePoints(polygon, 0.01f);
        if (polygon.size() >= 3) {
            const size_t mark = m_mesh.vertices.size();
            // gleiche Farbe wie die Fahrbahn: keine sichtbaren Nahtkanten
            appendPolygon(m_mesh, polygon, kRoadHeight + 0.004f, style(widest).surface);
            m_mesh.setMaterial(mark, roadMaterial(widest));
            m_areas.push_back(insetPolygon(polygon, kAreaShrink));
        }
    }
    placeLamps();
}

void RoadNetwork::placeLamps() {
    m_lamps.clear();
    auto onRoad = [&](glm::vec2 p) {
        for (const Polyline& area : m_areas) {
            if (pointInPolygon(area, p)) {
                return true;
            }
        }
        return false;
    };
    auto tooClose = [&](glm::vec2 p) {
        for (const Lamp& l : m_lamps) {
            if (glm::distance(l.position, p) < 6.0f) {
                return true;
            }
        }
        return false;
    };
    for (const auto& [id, e] : m_edges) {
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
        const float side = half + 0.55f; // auf dem Gehweg, knapp neben der Bordsteinkante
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
                    m_lamps.push_back({p, -left * sign});
                    break;
                }
            }
        }
    }
}

} // namespace tt
