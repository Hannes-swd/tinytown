#include "game/Traffic.h"
#include "game/Districts.h"

#include "city/HouseStyle.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <queue>
#include <set>

namespace tt {

namespace {

// Rechtsverkehr: rechts aus Sicht des Fahrers ist in der Bodenebene (x = Welt-X, y = Welt-Z)
// die mathematisch linke Seite (-d.y, d.x), weil Welt-Y nach oben zeigt.
constexpr float kRight = 1.0f;
glm::vec2 rightOf(glm::vec2 d) { return kRight * glm::vec2(-d.y, d.x); }
float cross2(glm::vec2 a, glm::vec2 b) { return a.x * b.y - a.y * b.x; }

// Fahrverhalten (Intelligent Driver Model)
constexpr float kJamGap = 1.6f;      // Mindestabstand im Stand (m)
constexpr float kHeadway = 1.1f;     // Zeitlücke (s)
constexpr float kComfortBrake = 2.0f; // vorausschauendes Bremsen vor Kurven/Kreuzungen
constexpr float kLateralAccel = 2.8f; // Kurvengeschwindigkeit: v² / r

// Spurwechsel
constexpr float kChangeCost = 0.5f;    // Wegsuche: Strafe je Spurwechsel (s)
constexpr float kKeepRightCost = 0.8f; // Wegsuche: geradeaus nicht von einer inneren Spur (Rechtsfahrgebot)
constexpr float kChangeRoom = 25.0f;   // so viel Spur braucht ein Wechsel mindestens (m)
constexpr float kChangeTime = 2.2f;    // Dauer des seitlichen Hinübergleitens (s)

// Ampel
constexpr float kYellow = 3.0f;
constexpr float kAllRed = 2.5f; // Räumzeit: wartende Linksabbieger fahren noch

float speedLimit(const RoadNetwork::Edge& e) { return static_cast<float>(RoadNetwork::speedOf(e)) / 3.6f; }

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

std::vector<float> arcsOf(const Polyline& line) {
    std::vector<float> arcs(line.size(), 0.0f);
    for (size_t i = 1; i < line.size(); ++i) {
        arcs[i] = arcs[i - 1] + glm::distance(line[i - 1], line[i]);
    }
    return arcs;
}

float pointSegmentDistance(glm::vec2 p, glm::vec2 a, glm::vec2 b) {
    const glm::vec2 ab = b - a;
    const float t = std::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1e-8f), 0.0f, 1.0f);
    return glm::distance(p, a + ab * t);
}

// Kleinster Abstand zweier Linienzüge (0 bei Schnitt)
float polylineDistance(const Polyline& a, const Polyline& b) {
    float best = 1e30f;
    for (size_t i = 0; i + 1 < a.size(); ++i) {
        for (size_t j = 0; j + 1 < b.size(); ++j) {
            float t = 0.0f;
            float u = 0.0f;
            if (segmentIntersection(a[i], a[i + 1], b[j], b[j + 1], t, u)) {
                return 0.0f;
            }
        }
    }
    for (const glm::vec2& p : a) {
        for (size_t j = 0; j + 1 < b.size(); ++j) {
            best = std::min(best, pointSegmentDistance(p, b[j], b[j + 1]));
        }
    }
    for (const glm::vec2& p : b) {
        for (size_t i = 0; i + 1 < a.size(); ++i) {
            best = std::min(best, pointSegmentDistance(p, a[i], a[i + 1]));
        }
    }
    return best;
}

// So lange muss ein Fahrzeug ungesehen sein, bevor es verschwinden darf
constexpr float kVanishAfter = 5.0f;

float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

TurnKind classifyTurn(glm::vec2 d0, glm::vec2 d3, bool sameEdge) {
    if (sameEdge) {
        return TurnKind::UTurn;
    }
    if (glm::dot(d3, rightOf(d0)) > 0.5f) {
        return TurnKind::Right;
    }
    if (glm::dot(d3, rightOf(d0)) < -0.5f) {
        return TurnKind::Left;
    }
    if (glm::dot(d0, d3) < -0.5f) {
        return TurnKind::UTurn;
    }
    return TurnKind::Straight;
}

bool containsMovement(const std::vector<Movement>& list, const Movement& m) {
    return std::find(list.begin(), list.end(), m) != list.end();
}

glm::mat4 frameAt(glm::vec3 pos, glm::vec2 facing) {
    const glm::vec3 fwd = glm::normalize(glm::vec3(facing.x, 0.0f, facing.y));
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::vec3 x = glm::normalize(glm::cross(up, fwd));
    return glm::mat4(glm::vec4(x, 0.0f), glm::vec4(up, 0.0f), glm::vec4(fwd, 0.0f), glm::vec4(pos, 1.0f));
}

} // namespace

const char* junctionRuleName(JunctionRule rule) {
    switch (rule) {
    case JunctionRule::RightBeforeLeft: return "Rechts vor links";
    case JunctionRule::PriorityRoad: return "Vorfahrtstraße";
    case JunctionRule::TrafficLight: return "Ampel";
    case JunctionRule::AllWayStop: return "Stop an allen Zufahrten";
    }
    return "?";
}

uint32_t Traffic::rnd() {
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return m_random;
}

size_t Traffic::laneCount() const {
    return static_cast<size_t>(std::count_if(m_segs.begin(), m_segs.end(), [](const Seg& s) { return !s.connector; }));
}

size_t Traffic::connectorCount() const {
    return static_cast<size_t>(
        std::count_if(m_segs.begin(), m_segs.end(), [](const Seg& s) { return s.connector && s.enabled; }));
}

// ===========================================================================
// Spurnetz
// ===========================================================================

void Traffic::buildLanes(const RoadNetwork& roads) {
    const auto& nodes = roads.nodes();
    auto degree = [&](uint32_t n) {
        const auto it = nodes.find(n);
        return it == nodes.end() ? 0 : static_cast<int>(it->second.edges.size());
    };
    // Spuren: je Straße und Richtung, rechts der Mittellinie, ohne Kreuzungsflächen
    for (const auto& [id, e] : roads.edges()) {
        if (e.a == e.b || e.path.size() < 2 || !isCarRoad(e.type)) {
            continue; // Fußwege: keine Spuren
        }
        const float len = polylineLength(e.path);
        if (len < 1.5f) {
            continue;
        }
        const float deadTrim = std::min(e.width * 0.5f, len * 0.3f); // Sackgasse: Platz zum Wenden
        float t0 = degree(e.a) < 2 ? deadTrim : roads.edgeTrim(id, true);
        float t1 = degree(e.b) < 2 ? deadTrim : roads.edgeTrim(id, false);
        if (len - t0 - t1 < 1.0f) {
            const float scale = std::max(0.0f, len - 1.0f) / std::max(t0 + t1, 1e-3f);
            t0 *= scale;
            t1 *= scale;
        }
        const Polyline center = densify(trimEnd(trimStart(e.path, t0), t1), 1.0f);
        if (center.size() < 2) {
            continue;
        }
        const std::vector<float> centerArcs = arcsOf(center);
        std::vector<float> heights(center.size());
        for (size_t i = 0; i < center.size(); ++i) {
            heights[i] = roads.heightOnEdge(id, t0 + centerArcs[i]) + RoadNetwork::kRoadHeight;
        }
        const int lanes = std::max(1, RoadNetwork::lanesPerDirection(e));
        int outer[2] = {-1, -1};
        m_edgeSig[id] = {e.a, e.oneWay};
        for (int dir = 0; dir < (e.oneWay ? 1 : 2); ++dir) { // Einbahnstraße: nur a -> b
            const bool forward = dir == 0;
            Polyline c = center;
            std::vector<float> h = heights;
            if (!forward) {
                std::reverse(c.begin(), c.end());
                std::reverse(h.begin(), h.end());
            }
            const int group = static_cast<int>(m_groups.size());
            m_groups.emplace_back();
            m_groupOf[{id, forward}] = group;
            for (int k = 0; k < lanes; ++k) {
                Seg lane;
                lane.offset = RoadNetwork::laneOffset(e, k);
                lane.pts = offsetPolyline(c, kRight * lane.offset);
                lane.arcs = arcsOf(lane.pts);
                lane.heights = h;
                for (float a : centerArcs) {
                    lane.edgeArcs.push_back(t0 + a);
                }
                if (!forward) {
                    std::reverse(lane.edgeArcs.begin(), lane.edgeArcs.end());
                }
                lane.length = lane.arcs.back();
                lane.limit = speedLimit(e);
                lane.baseLimit = lane.limit;
                lane.edge = id;
                lane.forward = forward;
                lane.laneIndex = k;
                lane.group = group;
                lane.startNode = forward ? e.a : e.b;
                lane.endNode = forward ? e.b : e.a;
                lane.curbRoom = k == lanes - 1 ? std::max(0.0f, e.width * 0.5f - lane.offset - 0.9f - 0.3f) : 0.0f;
                lane.alley = e.type == RoadType::Alley;
                lane.deadStart = degree(lane.startNode) < 2;
                lane.deadEnd = degree(lane.endNode) < 2;
                m_groups[static_cast<size_t>(group)].push_back(static_cast<int>(m_segs.size()));
                if (k == lanes - 1) {
                    outer[dir] = static_cast<int>(m_segs.size()); // äußerste Spur: dort wird geparkt
                }
                m_segs.push_back(std::move(lane));
            }
        }
        m_edgeLanes[id] = {outer[0], outer[1]};
    }
}

void Traffic::buildConnectors(const RoadNetwork& roads) {
    const auto& nodes = roads.nodes();
    auto degree = [&](uint32_t n) {
        const auto it = nodes.find(n);
        return it == nodes.end() ? 0 : static_cast<int>(it->second.edges.size());
    };
    std::map<uint32_t, std::vector<int>> inGroups;
    std::map<uint32_t, std::vector<int>> outGroups;
    for (size_t g = 0; g < m_groups.size(); ++g) {
        const Seg& first = m_segs[static_cast<size_t>(m_groups[g].front())];
        inGroups[first.endNode].push_back(static_cast<int>(g));
        outGroups[first.startNode].push_back(static_cast<int>(g));
    }

    auto makeConnector = [&](uint32_t node, int li, int mi, const Movement& mv, bool enabled, bool custom) {
        const Seg& L = m_segs[static_cast<size_t>(li)];
        const Seg& M = m_segs[static_cast<size_t>(mi)];
        const glm::vec2 p0 = L.pts.back();
        const glm::vec2 d0 = glm::normalize(L.pts.back() - L.pts[L.pts.size() - 2]);
        const glm::vec2 p3 = M.pts.front();
        const glm::vec2 d3 = glm::normalize(M.pts[1] - M.pts[0]);
        Seg c;
        c.connector = true;
        c.turn = classifyTurn(d0, d3, L.edge == M.edge);
        const float dist = glm::distance(p0, p3);
        const float handle = c.turn == TurnKind::UTurn ? std::max(dist, 1.5f) * 0.67f : dist * 0.4f;
        const glm::vec2 p1 = p0 + d0 * handle;
        const glm::vec2 p2 = p3 - d3 * handle;
        const int steps = std::max(4, static_cast<int>(std::ceil((dist + handle) / 0.5f)));
        for (int k = 0; k <= steps; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(steps);
            const float u = 1.0f - t;
            c.pts.push_back(u * u * u * p0 + 3.0f * u * u * t * p1 + 3.0f * u * t * t * p2 + t * t * t * p3);
        }
        c.arcs = arcsOf(c.pts);
        c.length = c.arcs.back();
        if (c.length < 0.05f) {
            c.pts = {p0, p0 + d0 * 0.05f};
            c.arcs = arcsOf(c.pts);
            c.length = c.arcs.back();
        }
        const float h0 = L.heights.back();
        const float h1 = M.heights.front();
        for (float a : c.arcs) {
            c.heights.push_back(glm::mix(h0, h1, a / std::max(c.length, 1e-3f)));
        }
        // Kurvengeschwindigkeit aus dem engsten Radius
        float minRadius = 1e9f;
        for (size_t k = 2; k + 2 < c.pts.size(); ++k) {
            const glm::vec2 a = c.pts[k - 2];
            const glm::vec2 b = c.pts[k];
            const glm::vec2 d = c.pts[k + 2];
            const float area = std::abs(cross2(b - a, d - a)) * 0.5f;
            if (area > 1e-5f) {
                minRadius =
                    std::min(minRadius, glm::distance(a, b) * glm::distance(b, d) * glm::distance(a, d) / (4.0f * area));
            }
        }
        c.limit = std::clamp(std::sqrt(kLateralAccel * minRadius), 1.5f, std::min(L.limit, M.limit));
        c.baseLimit = c.limit;
        c.node = node;
        c.from = li;
        c.to = mi;
        c.inDir = d0;
        c.startNode = c.endNode = node;
        c.out = {mi};
        c.movement = mv;
        c.enabled = enabled;
        c.custom = custom;
        const int ci = static_cast<int>(m_segs.size());
        if (enabled) {
            m_segs[static_cast<size_t>(li)].out.push_back(ci);
        }
        m_segs.push_back(std::move(c));
        m_nodeConnectors[node].push_back(ci);
    };

    for (const auto& [node, ins] : inGroups) {
        const int deg = degree(node);
        const auto sit = m_junctions.find(node);
        const JunctionSettings* settings = sit != m_junctions.end() ? &sit->second : nullptr;
        std::vector<Movement> defaults;
        for (int gi : ins) {
            const std::vector<int>& G = m_groups[static_cast<size_t>(gi)];
            const Seg& L0 = m_segs[static_cast<size_t>(G.front())];
            const glm::vec2 d0 = glm::normalize(L0.pts.back() - L0.pts[L0.pts.size() - 2]);
            for (int go : outGroups[node]) {
                const std::vector<int>& H = m_groups[static_cast<size_t>(go)];
                const Seg& M0 = m_segs[static_cast<size_t>(H.front())];
                const bool sameEdge = L0.edge == M0.edge;
                if (sameEdge && (deg >= 2 || L0.forward == M0.forward)) {
                    continue; // an Kreuzungen nicht wenden
                }
                const glm::vec2 d3 = glm::normalize(M0.pts[1] - M0.pts[0]);
                const TurnKind turn = deg == 2 ? TurnKind::Straight : classifyTurn(d0, d3, sameEdge);
                const int nIn = static_cast<int>(G.size());
                const int nOut = static_cast<int>(H.size());
                // Standard-Spurzuordnung: rechts von außen nach außen, links von innen nach innen,
                // geradeaus Spur für Spur (fehlende Spuren laufen zusammen, neue kommen außen dazu)
                std::vector<std::pair<int, int>> pairs;
                if (turn == TurnKind::Right) {
                    pairs.push_back({nIn - 1, nOut - 1});
                } else if (turn == TurnKind::Left || turn == TurnKind::UTurn) {
                    pairs.push_back({0, 0});
                } else if (nIn == nOut) {
                    for (int i = 0; i < nIn; ++i) {
                        pairs.push_back({i, i});
                    }
                } else if (nIn > nOut) {
                    for (int i = 0; i < nIn; ++i) {
                        pairs.push_back({i, std::max(0, i - (nIn - nOut))});
                    }
                } else {
                    for (int i = 0; i < nIn; ++i) {
                        pairs.push_back({i, i});
                    }
                    for (int j = nIn; j < nOut; ++j) {
                        pairs.push_back({nIn - 1, j});
                    }
                }
                for (const auto& [i, j] : pairs) {
                    const int li = G[static_cast<size_t>(i)];
                    const int mi = H[static_cast<size_t>(j)];
                    const Movement mv{L0.edge, i, M0.edge, j};
                    defaults.push_back(mv);
                    const bool forbidden = settings && containsMovement(settings->forbidden, mv);
                    makeConnector(node, li, mi, mv, !forbidden, false);
                }
            }
        }
        // Von Hand angelegte Fahrwege
        if (settings) {
            for (const Movement& mv : settings->added) {
                if (containsMovement(defaults, mv)) {
                    continue;
                }
                int li = -1;
                int mi = -1;
                for (int gi : ins) {
                    const std::vector<int>& G = m_groups[static_cast<size_t>(gi)];
                    if (m_segs[static_cast<size_t>(G.front())].edge == mv.fromEdge && mv.fromLane >= 0 &&
                        mv.fromLane < static_cast<int>(G.size())) {
                        li = G[static_cast<size_t>(mv.fromLane)];
                    }
                }
                for (int go : outGroups[node]) {
                    const std::vector<int>& H = m_groups[static_cast<size_t>(go)];
                    if (m_segs[static_cast<size_t>(H.front())].edge == mv.toEdge && mv.toLane >= 0 &&
                        mv.toLane < static_cast<int>(H.size())) {
                        mi = H[static_cast<size_t>(mv.toLane)];
                    }
                }
                if (li >= 0 && mi >= 0) {
                    makeConnector(node, li, mi, mv, true, true);
                }
            }
        }
    }
}

void Traffic::buildConflicts() {
    // Konflikte: Verbinder einer Kreuzung, die sich kreuzen, zu nah kommen oder in dieselbe Spur münden
    constexpr float kClearance = 2.0f;
    for (const auto& [node, list] : m_nodeConnectors) {
        for (size_t i = 0; i < list.size(); ++i) {
            Seg& A = m_segs[static_cast<size_t>(list[i])];
            if (!A.enabled) {
                continue;
            }
            for (size_t j = i + 1; j < list.size(); ++j) {
                Seg& B = m_segs[static_cast<size_t>(list[j])];
                if (!B.enabled || A.from == B.from) {
                    continue; // gleiche Spur: hintereinander, regelt der Abstand
                }
                if (A.to == B.to || polylineDistance(A.pts, B.pts) < kClearance) {
                    A.conflicts.push_back(list[j]);
                    B.conflicts.push_back(list[i]);
                }
            }
        }
    }
}

std::vector<std::pair<uint32_t, glm::vec2>> Traffic::arms(uint32_t node) const {
    std::vector<std::pair<uint32_t, glm::vec2>> out;
    if (!m_roads) {
        return out;
    }
    const auto nit = m_roads->nodes().find(node);
    if (nit == m_roads->nodes().end()) {
        return out;
    }
    for (uint32_t eid : nit->second.edges) {
        const RoadNetwork::Edge* e = m_roads->edge(eid);
        if (!e || e->path.size() < 2) {
            continue;
        }
        const Polyline outward = e->a == node ? e->path : Polyline(e->path.rbegin(), e->path.rend());
        const float look = std::min(4.0f, polylineLength(outward) * 0.3f);
        const glm::vec2 ahead = trimStart(outward, look).front();
        const glm::vec2 d = ahead - nit->second.position;
        out.push_back({eid, glm::length(d) > 1e-4f ? glm::normalize(d) : glm::vec2(1.0f, 0.0f)});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return std::atan2(a.second.y, a.second.x) < std::atan2(b.second.y, b.second.x);
    });
    return out;
}

void Traffic::buildAutoPhases() {
    m_autoPhases.clear();
    for (const auto& [node, list] : m_nodeConnectors) {
        if (!isJunction(node)) {
            continue;
        }
        const auto armList = arms(node);
        std::vector<std::vector<uint32_t>> groups;
        std::vector<bool> used(armList.size(), false);
        for (size_t i = 0; i < armList.size(); ++i) {
            if (used[i]) {
                continue;
            }
            used[i] = true;
            std::vector<uint32_t> g{armList[i].first};
            int best = -1;
            float bestDot = -0.7f;
            for (size_t j = 0; j < armList.size(); ++j) {
                if (!used[j]) {
                    const float d = glm::dot(armList[i].second, armList[j].second);
                    if (d < bestDot) {
                        bestDot = d;
                        best = static_cast<int>(j);
                    }
                }
            }
            if (best >= 0) {
                used[static_cast<size_t>(best)] = true;
                g.push_back(armList[static_cast<size_t>(best)].first);
            }
            groups.push_back(std::move(g));
        }
        std::vector<SignalPhase> phases;
        for (const auto& g : groups) {
            SignalPhase p;
            p.duration = g.size() >= 2 ? 14.0f : 10.0f;
            for (int ci : list) {
                const Seg& C = m_segs[static_cast<size_t>(ci)];
                if (C.enabled && std::find(g.begin(), g.end(), C.movement.fromEdge) != g.end()) {
                    p.green.push_back(C.movement);
                }
            }
            if (!p.green.empty()) {
                phases.push_back(std::move(p));
            }
        }
        std::stable_sort(phases.begin(), phases.end(),
                         [](const SignalPhase& a, const SignalPhase& b) { return a.green.size() > b.green.size(); });
        m_autoPhases[node] = std::move(phases);
    }
}

void Traffic::rebuild(const RoadNetwork& roads) {
    m_noPark.clear(); // Spurnummern ändern sich
    m_noParkT = 0.0f;
    m_districtsFor = ~0u; // Spuren neu: Stadtteil-Regeln neu anwenden
    m_barrierSegsFor = ~size_t(0);
    m_roads = &roads;

    // Fahrzeuge merken: Stück und Ziel über Schlüssel, die einen Umbau überleben, dazu die Lage in der Welt
    // (geteilte, verschobene oder neu gebaute Straßen haben neue Schlüssel: dann über die Lage wiederfinden)
    struct Saved {
        Vehicle v;
        bool inConnector = false;
        LaneKey lane;
        uint32_t node = 0;
        Movement mv;
        LaneKey dest;
        LaneKey start;
        bool hasStart = false;
        bool turnedHere = false; // Richtung der Straße unter dem Fahrzeug hat sich geändert
        bool turnedDest = false;
        glm::vec2 pos{0.0f};     // Front
        glm::vec2 dir{1.0f, 0.0f};
        glm::vec2 destPos{0.0f};
        glm::vec2 destDir{1.0f, 0.0f};
    };
    struct SavedParked {
        Parked q;
        LaneKey key;
        bool turned = false;
        glm::vec2 pos{0.0f}; // Mitte, auf der Spur
        glm::vec2 dir{1.0f, 0.0f};
    };
    std::vector<Saved> saved;
    // Straßen, deren Richtung sich geändert hat (umgedreht, Einbahn an/aus): Fahrzeuge darauf passen nicht mehr
    std::set<uint32_t> turned;
    for (const auto& [id, sig] : m_edgeSig) {
        const RoadNetwork::Edge* e = roads.edge(id);
        if (e && (e->a != sig.first || e->oneWay != sig.second)) {
            turned.insert(id);
        }
    }
    m_edgeSig.clear();
    auto onTurned = [&](int seg) {
        return seg >= 0 && seg < static_cast<int>(m_segs.size()) && turned.count(m_segs[static_cast<size_t>(seg)].edge) > 0;
    };
    auto keyOf = [&](int seg) {
        const Seg& S = m_segs[static_cast<size_t>(seg)];
        return LaneKey{S.edge, S.forward, S.laneIndex};
    };
    const size_t before = m_vehicles.size() + m_parked.size();
    std::vector<SavedParked> savedParked;
    for (const Parked& q : m_parked) {
        if (q.lane < 0 || q.lane >= static_cast<int>(m_segs.size())) {
            continue;
        }
        SavedParked sp;
        sp.q = q;
        sp.key = keyOf(q.lane);
        sp.turned = onTurned(q.lane);
        const Seg& L = m_segs[static_cast<size_t>(q.lane)];
        glm::vec2 t;
        const glm::vec3 p = pointOn(L, std::clamp(q.s - q.length * 0.5f, 0.0f, L.length), &t);
        sp.pos = glm::vec2(p.x, p.z);
        sp.dir = t;
        savedParked.push_back(sp);
    }
    m_parked.clear();
    for (const Vehicle& v : m_vehicles) {
        if (v.route.empty() || v.destLane < 0) {
            continue;
        }
        Saved sv;
        sv.v = v;
        const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];
        if (cur.connector) {
            sv.inConnector = true;
            sv.node = cur.node;
            sv.mv = cur.movement;
            sv.turnedHere = onTurned(cur.from) || onTurned(cur.to);
        } else {
            sv.lane = keyOf(v.route[v.ri]);
            sv.turnedHere = onTurned(v.route[v.ri]);
        }
        sv.dest = keyOf(v.destLane);
        sv.turnedDest = onTurned(v.destLane);
        if (v.startLane >= 0) {
            sv.start = keyOf(v.startLane);
            sv.hasStart = !onTurned(v.startLane);
        }
        glm::vec2 t;
        const glm::vec3 p = vehiclePoint(v, 0.0f, &t);
        sv.pos = glm::vec2(p.x, p.z);
        sv.dir = t;
        const Seg& D = m_segs[static_cast<size_t>(v.destLane)];
        const glm::vec3 dp = pointOn(D, std::clamp(v.destS, 0.0f, D.length), &t);
        sv.destPos = glm::vec2(dp.x, dp.z);
        sv.destDir = t;
        saved.push_back(std::move(sv));
    }

    m_segs.clear();
    m_groups.clear();
    m_groupOf.clear();
    m_edgeLanes.clear();
    m_nodeConnectors.clear();
    m_vehicles.clear();
    m_entries.clear();
    m_places.clear();

    buildLanes(roads);
    buildZebraStops(roads);
    buildConnectors(roads);
    buildCurveCaps();
    buildConflicts();
    buildAutoPhases();
    m_entries.assign(m_segs.size(), {});

    // Kreuzungen, die es nicht mehr gibt: Ampelzustand vergessen
    for (auto it = m_signals.begin(); it != m_signals.end();) {
        it = isJunction(it->first) ? std::next(it) : m_signals.erase(it);
    }
    if (m_lots) {
        updatePlaces(*m_lots, roads); // Ziele hängen an Spurnummern (auch für neue Ziele unten)
    }

    // Fahrzeuge zurück auf das neue Netz
    auto findLane = [&](const LaneKey& k) {
        const auto it = m_groupOf.find({k.edge, k.forward});
        if (it == m_groupOf.end()) {
            return -1;
        }
        const auto& G = m_groups[static_cast<size_t>(it->second)];
        return k.lane >= 0 && k.lane < static_cast<int>(G.size()) ? G[static_cast<size_t>(k.lane)] : -1;
    };
    // Spur an einer Stelle der Welt (Fahrtrichtung dir, dir = 0: egal), bevorzugt die Spur mit dem alten Schlüssel
    auto laneAt = [&](glm::vec2 p, glm::vec2 dir, float maxDist, int preferred, float& sOut) {
        int best = -1;
        float bestD = maxDist;
        for (size_t i = 0; i < m_segs.size(); ++i) {
            const Seg& S = m_segs[i];
            if (S.connector || S.pts.size() < 2) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(S.pts, p);
            float d = cp.distance;
            if (d >= maxDist) {
                continue;
            }
            const size_t k = std::min(cp.segment, S.pts.size() - 2);
            const glm::vec2 t = S.pts[k + 1] - S.pts[k];
            if (glm::length(dir) > 0.1f && glm::length(t) > 1e-4f && glm::dot(glm::normalize(t), dir) < 0.6f) {
                continue;
            }
            if (static_cast<int>(i) == preferred) {
                d -= 1.5f; // gleiche Spur wie vorher: bevorzugen
            }
            if (d < bestD) {
                bestD = d;
                best = static_cast<int>(i);
                sOut = cp.arcLength;
            }
        }
        return best;
    };
    int kept = 0;
    int moved = 0;
    int parkedNew = 0;
    int lostSeen = 0; // sichtbar verschwunden (sollte 0 sein)
    int lostHidden = 0;
    // sichtbar und ohne Weg: am nächsten freien Bordstein in der Nähe abstellen (nie sichtbar verschwinden)
    auto parkNear = [&](const Vehicle& v, glm::vec2 p, glm::vec2 dir) {
        // Spuren mit Bordstein in der Nähe, die nächste zuerst (erst in Fahrtrichtung)
        struct Cand {
            float d;
            int lane;
            float s;
        };
        std::vector<Cand> cands;
        for (size_t i = 0; i < m_segs.size(); ++i) {
            const Seg& S = m_segs[i];
            if (S.connector || S.pts.size() < 2 || curbOffset(static_cast<int>(i), v.width) <= 0.0f) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(S.pts, p);
            if (cp.distance > 40.0f) {
                continue;
            }
            const size_t k = std::min(cp.segment, S.pts.size() - 2);
            const glm::vec2 t = S.pts[k + 1] - S.pts[k];
            const bool same = glm::length(t) > 1e-4f && glm::dot(glm::normalize(t), dir) > 0.6f;
            cands.push_back({cp.distance + (same ? 0.0f : 6.0f), static_cast<int>(i), cp.arcLength});
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.d < b.d; });
        for (const Cand& c : cands) {
            const float f = freeCurbSpot(c.lane, c.s + v.length * 0.5f, v.length, v.id);
            if (f < 0.0f) {
                continue;
            }
            Parked q;
            q.id = v.id;
            q.kind = v.kind;
            q.model = v.model;
            q.palette = v.palette;
            q.length = v.length;
            q.width = v.width;
            q.heavy = v.heavy;
            q.lane = c.lane;
            q.s = f;
            q.departAt = 20.0f + 80.0f * rndf();
            q.unseen = v.unseen;
            q.mission = v.mission == 1;
            q.siren = v.siren && q.mission;
            if (q.mission) {
                q.departAt = 1e9f;
            }
            if (boxBlocked(parkedBox(q), 0.4f, v.id)) {
                continue; // nicht neben/auf ein fahrendes oder stehendes Fahrzeug
            }
            m_parked.push_back(q);
            ++parkedNew;
            return true;
        }
        return false;
    };
    // neues Ziel, wenn das alte weg ist: am Bordstein ein Stück voraus parken, sonst irgendein Ziel
    auto newDest = [&](Vehicle& v, int lane, float s, std::vector<int>& route) {
        if (curbOffset(lane, v.width) > 0.0f) {
            const float f = freeCurbSpot(lane, s + v.length + 8.0f, v.length, v.id);
            if (f > s + 3.0f && findRouteV(v, lane, s, lane, f, v.heavy, route)) {
                v.destLane = lane;
                v.destS = f;
                v.inLane = false;
                return true;
            }
        }
        for (int attempt = 0; attempt < 12 && !m_places.empty(); ++attempt) {
            const Place& pl = m_places[rnd() % m_places.size()];
            if (pl.lane >= 0 && findRouteV(v, lane, s, pl.lane, pl.s, v.heavy, route)) {
                v.destLane = pl.lane;
                v.destS = pl.s;
                v.inLane = false;
                return true;
            }
        }
        return false;
    };
    struct Homeless {
        Vehicle v;
        glm::vec2 pos, dir;
    };
    std::vector<Homeless> homeless; // sichtbar, aber ohne Straße: am Ende auf freie Plätze stellen
    for (Saved& sv : saved) {
        Vehicle v = sv.v;
        const bool seen = v.unseen < 1.0f;
        v.granted.clear();
        v.ghostLane = -1;
        v.shift = 0.0f;
        v.ri = 0;
        if (!v.man.empty() || v.parkPlan != 0) { // laufende Züge neu planen, die Lage bleibt
            v.outDone = v.outDone || v.manU > 0.0f;
            v.man.clear();
            v.manKind = ManKind::None;
            v.manU = 0.0f;
            v.parkPlan = 0;
        }
        const bool wasSettled = v.settled;
        v.settled = false;
        const bool bus = v.heavy;
        // Ziel
        float ds = 0.0f;
        int destLane = sv.turnedDest ? -1 : findLane(sv.dest);
        if (destLane >= 0) {
            const Seg& D = m_segs[static_cast<size_t>(destLane)];
            const ClosestPoint cp = closestPointOnPolyline(D.pts, sv.destPos);
            ds = cp.distance < 2.5f ? cp.arcLength : std::min(v.destS, D.length - 0.5f);
        } else {
            destLane = laneAt(sv.destPos, sv.destDir, 4.0f, -1, ds);
        }
        v.destLane = destLane;
        v.destS = destLane >= 0 ? std::clamp(ds, 0.5f, m_segs[static_cast<size_t>(destLane)].length - 0.5f) : 0.0f;
        v.startLane = sv.hasStart ? findLane(sv.start) : -1;
        // aktuelles Stück
        bool placed = false;
        int lane = -1;
        float s = 0.0f;
        if (sv.inConnector && !sv.turnedHere) {
            int conn = -1;
            for (int ci : m_nodeConnectors[sv.node]) {
                const Seg& C = m_segs[static_cast<size_t>(ci)];
                if (C.enabled && C.movement == sv.mv) {
                    conn = ci;
                }
            }
            std::vector<int> rest;
            if (conn >= 0 && v.destLane >= 0 && findRouteV(v, m_segs[static_cast<size_t>(conn)].to, 0.0f, v.destLane, v.destS, bus, rest)) {
                v.route = {conn};
                v.route.insert(v.route.end(), rest.begin(), rest.end());
                v.s = std::min(v.s, m_segs[static_cast<size_t>(conn)].length);
                v.granted = {conn};
                m_segs[static_cast<size_t>(conn)].claims.push_back(v.id);
                placed = true;
            }
        }
        if (!placed && !sv.turnedHere) {
            const int pref = sv.inConnector ? -1 : findLane(sv.lane);
            lane = laneAt(sv.pos, sv.dir, sv.inConnector ? 4.0f : 2.5f, pref, s);
            if (lane < 0) { // z. B. neue Kreuzung genau hier: auf die nächste Spur in Fahrtrichtung
                lane = laneAt(sv.pos, sv.dir, 7.0f, -1, s);
            }
        }
        if (!placed && lane >= 0) {
            v.s = std::clamp(s, 0.0f, m_segs[static_cast<size_t>(lane)].length);
            std::vector<int> route;
            if (v.destLane >= 0 && findRouteV(v, lane, v.s, v.destLane, v.destS, bus, route)) {
                v.route = std::move(route);
                placed = true;
            } else if (newDest(v, lane, v.s, route)) {
                v.route = std::move(route);
                v.mission = v.mission == 1 ? 1 : 0;
                placed = true;
            }
        }
        const bool shifted = placed && lane >= 0 && (sv.inConnector || keyOf(lane).edge != sv.lane.edge);
        if (shifted && boxBlocked(vehicleBox(v), -0.1f, v.id)) {
            placed = false; // versetzt auf ein anderes Fahrzeug: lieber abstellen (bzw. ungesehen weglassen)
        }
        if (placed) {
            if (v.posed && !v.tram) { // Lage behalten, wenn die Spur noch dort liegt
                Vehicle fresh = v;
                fresh.posed = false;
                const bool atCurb = v.startLane >= 0 && v.traveled < 0.05f && !v.startInLane;
                fresh.traveled = atCurb ? 0.0f : 1.0f;
                v.posed = glm::distance(poseOf(fresh).p, v.pose.p) < 2.5f;
                v.settled = wasSettled && v.posed && v.route.size() == 1 && std::abs(v.destS - v.s) < 1.5f;
            }
            ++(shifted ? moved : kept);
            m_vehicles.push_back(std::move(v));
        } else if (seen) {
            homeless.push_back({std::move(v), sv.pos, sv.dir});
        } else {
            ++lostHidden;
        }
        // unsichtbar und ohne Weg: fällt einfach weg (keiner sieht es)
    }
    for (SavedParked& sp : savedParked) {
        Parked q = sp.q;
        float s = 0.0f;
        int lane = -1;
        if (!sp.turned) {
            lane = laneAt(sp.pos, sp.dir, 2.5f, findLane(sp.key), s);
        }
        if (lane < 0 && q.unseen < 1.0f) {
            lane = laneAt(sp.pos, glm::vec2(0.0f), 3.0f, -1, s); // umgedrehte Einbahn: bleibt eben stehen
        }
        if (lane < 0 || (curbOffset(lane, q.width) <= 0.0f && !q.inLane)) {
            if (q.unseen < 1.0f) { // sichtbar: am nächsten freien Bordstein abstellen statt verschwinden
                Vehicle tmp;
                tmp.id = q.id;
                tmp.kind = q.kind;
                tmp.model = q.model;
                tmp.palette = q.palette;
                tmp.length = q.length;
                tmp.width = q.width;
                tmp.heavy = q.heavy;
                tmp.unseen = q.unseen;
                tmp.mission = q.mission ? 1 : 0;
                tmp.siren = q.siren;
                homeless.push_back({std::move(tmp), sp.pos, sp.dir});
            } else {
                ++lostHidden;
            }
            continue; // Straße weg oder umgebaut: der Wagen ist "weggefahren"
        }
        const Seg& L = m_segs[static_cast<size_t>(lane)];
        q.lane = lane;
        q.s = std::clamp(s + q.length * 0.5f, q.length, L.length);
        if (q.posed) { // steht genau so weiter, wenn der Bordstein noch dort ist
            const glm::vec2 was = parkedBox(q).c;
            q.posed = false;
            q.posed = glm::distance(parkedBox(q).c, was) < 0.8f;
        }
        m_parked.push_back(q);
    }
    // Erst jetzt steht fest, welche Plätze belegt sind
    for (Homeless& h : homeless) {
        if (!parkNear(h.v, h.pos, h.dir)) { // Straße darunter ist weg – dann bleibt nichts übrig
            ++lostSeen;
            std::fprintf(stderr, "[Umbau] #%u sichtbar weg bei (%.1f, %.1f)\n", h.v.id, h.pos.x, h.pos.y);
        }
    }

    buildProps();
    buildMarkings();
    std::fprintf(stderr,
                 "[TinyTown] Verkehr: %zu Spuren, %zu Verbinder, vorher %zu Fahrzeuge: %d behalten, %d versetzt, %d neu abgestellt, %zu abgestellt, weg %d sichtbar / %d unsichtbar\n",
                 laneCount(), connectorCount(), before, kept, moved, parkedNew, m_parked.size(), lostSeen, lostHidden);
}

void Traffic::buildZebraStops(const RoadNetwork& roads) {
    m_segZebras.assign(m_segs.size(), {});
    const auto& zebras = roads.zebras();
    for (size_t si = 0; si < m_segs.size(); ++si) {
        const Seg& S = m_segs[si];
        if (S.connector || S.pts.size() < 2) {
            continue;
        }
        for (size_t z = 0; z < zebras.size(); ++z) {
            if (zebras[z].edge != S.edge) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(S.pts, zebras[z].pos);
            if (cp.distance > zebras[z].half + 1.0f) {
                continue;
            }
            m_segZebras[si].push_back({static_cast<int>(z), cp.arcLength, zebras[z].length * 0.5f});
        }
    }
}

void Traffic::rebuildKeepVehicles() {
    if (m_roads) {
        rebuild(*m_roads);
    }
}

void Traffic::refreshHeights(const RoadNetwork& roads) {
    // Spuren: Höhen neu von der Straße; Verbinder: zwischen den Spurenden
    for (Seg& s : m_segs) {
        if (s.connector || s.edgeArcs.size() != s.pts.size()) {
            continue;
        }
        for (size_t i = 0; i < s.pts.size(); ++i) {
            s.heights[i] = roads.heightOnEdge(s.edge, s.edgeArcs[i]) + RoadNetwork::kRoadHeight;
        }
    }
    for (Seg& c : m_segs) {
        if (!c.connector) {
            continue;
        }
        const float h0 = m_segs[static_cast<size_t>(c.from)].heights.back();
        const float h1 = m_segs[static_cast<size_t>(c.to)].heights.front();
        for (size_t i = 0; i < c.arcs.size(); ++i) {
            c.heights[i] = glm::mix(h0, h1, c.arcs[i] / std::max(c.length, 1e-3f));
        }
    }
    buildProps();
    buildMarkings();
}

// ===========================================================================
// Ziele: Häuser, Läden, öffentliche Gebäude
// ===========================================================================

bool Traffic::access(glm::vec2 p, int& lane, float& s) const {
    if (!m_roads) {
        return false;
    }
    // nächste Straße im Umkreis von 30 m, deren Spur zum Halten lang genug ist (kurze Stücke zwischen
    // zwei Kreuzungen überspringen und die nächstbeste nehmen)
    struct Candidate {
        float distance;
        int lane;
        glm::vec2 point;
    };
    std::vector<Candidate> found;
    for (const auto& [id, e] : m_roads->edges()) {
        const auto lanes = m_edgeLanes.find(id);
        if (lanes == m_edgeLanes.end()) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(e.path, p);
        if (cp.distance >= 30.0f) {
            continue;
        }
        const size_t k = std::min(cp.segment, e.path.size() - 2);
        const glm::vec2 dir = glm::normalize(e.path[k + 1] - e.path[k]);
        // Spur auf der Seite des Ziels (rechts aus Sicht des Fahrers)
        int l = glm::dot(p - cp.point, rightOf(dir)) >= 0.0f ? lanes->second.first : lanes->second.second;
        if (l < 0) {
            l = lanes->second.first; // Einbahnstraße: geparkt wird rechts
        }
        if (l >= 0 && m_segs[static_cast<size_t>(l)].length >= 9.0f) {
            found.push_back({cp.distance, l, cp.point});
        }
    }
    if (found.empty()) {
        return false;
    }
    const Candidate& c = *std::min_element(found.begin(), found.end(),
                                           [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });
    lane = c.lane;
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    s = std::clamp(closestPointOnPolyline(L.pts, p).arcLength, 5.5f, L.length - 1.0f);
    return true;
}

void Traffic::updatePlaces(const LotCollection& lots, const RoadNetwork& roads) {
    m_roads = &roads;
    m_lots = &lots;
    m_places.clear();
    for (const auto& [id, lot] : lots.lots()) {
        if (lot.plaza) {
            continue;
        }
        const bool civic = lot.civic != CivicType::None;
        std::vector<Place> list;
        if (!civic) {
            for (const LotLayout::House& h : lot.layout.houses) {
                Place pl;
                pl.pos = h.center - h.axisY * h.halfSize.y;
                pl.kind = h.shop != LotLayout::Side::None ? 1 : 0;
                list.push_back(pl);
            }
        }
        if (list.empty() && !lot.outline.empty()) {
            glm::vec2 c(0.0f);
            for (const glm::vec2& q : lot.outline) {
                c += q;
            }
            Place pl;
            pl.pos = c / static_cast<float>(lot.outline.size());
            pl.kind = civic ? 2 : 0;
            list.push_back(pl);
        }
        for (Place& pl : list) {
            if (access(pl.pos, pl.lane, pl.s)) {
                m_places.push_back(pl);
            }
        }
    }
}

// ===========================================================================
// Spurwechsel-Hilfen
// ===========================================================================

bool Traffic::siblings(int a, int b) const {
    if (a < 0 || b < 0) {
        return false;
    }
    const Seg& A = m_segs[static_cast<size_t>(a)];
    const Seg& B = m_segs[static_cast<size_t>(b)];
    return !A.connector && !B.connector && A.group == B.group;
}

int Traffic::sibling(int lane, int dir) const {
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    if (L.connector || L.group < 0) {
        return -1;
    }
    const auto& G = m_groups[static_cast<size_t>(L.group)];
    const int k = L.laneIndex + dir;
    return k >= 0 && k < static_cast<int>(G.size()) ? G[static_cast<size_t>(k)] : -1;
}

float Traffic::mapS(int from, float s, int to) const {
    if (from == to) {
        return s;
    }
    const Seg& A = m_segs[static_cast<size_t>(from)];
    const Seg& B = m_segs[static_cast<size_t>(to)];
    if (A.arcs.size() != B.arcs.size() || A.arcs.size() < 2) {
        return std::clamp(s / std::max(A.length, 1e-3f) * B.length, 0.0f, B.length);
    }
    if (s <= 0.0f) {
        return s;
    }
    if (s >= A.length) {
        return B.length + (s - A.length);
    }
    const auto it = std::upper_bound(A.arcs.begin(), A.arcs.end(), s);
    size_t i = it == A.arcs.begin() ? 0 : static_cast<size_t>(it - A.arcs.begin()) - 1;
    i = std::min(i, A.arcs.size() - 2);
    const float f = (s - A.arcs[i]) / std::max(A.arcs[i + 1] - A.arcs[i], 1e-5f);
    return B.arcs[i] + f * (B.arcs[i + 1] - B.arcs[i]);
}

int Traffic::requiredLane(const Vehicle& v) const {
    const int cur = v.route[v.ri];
    if (m_segs[static_cast<size_t>(cur)].connector) {
        return -1;
    }
    if (v.ri + 1 < v.route.size()) {
        return m_segs[static_cast<size_t>(v.route[v.ri + 1])].from;
    }
    return siblings(cur, v.destLane) ? v.destLane : cur;
}

// Passt das Fahrzeug auf der Nachbarspur bei sT hinein? (Abstand nach vorn und hinten)
bool Traffic::gapOk(const Vehicle& v, int target, float sT, bool urgent) const {
    const Seg& T = m_segs[static_cast<size_t>(target)];
    if (sT - v.length < 0.5f || sT > T.length - 2.0f) {
        return false;
    }
    const float desired = T.limit * v.speedFactor;
    auto check = [&](const Vehicle& w, float wFront) {
        const float wRear = wFront - w.length;
        if (wRear >= sT) { // vor mir
            const float gap = wRear - sT;
            const float need = (urgent ? 1.0f : 1.5f) + v.v * (urgent ? 0.3f : 0.5f) + std::max(0.0f, v.v - w.v) * 0.8f;
            if (gap < need) {
                return false;
            }
            // Nicht hinter ein langsames Fahrzeug wechseln (sonst Hin und Her beim Überholen)
            if (!urgent && gap < 40.0f && w.v < desired - 1.5f) {
                return false;
            }
            return true;
        }
        if (wFront <= sT - v.length) { // hinter mir
            const float gap = (sT - v.length) - wFront;
            const float need = (urgent ? 1.5f : 2.0f) + w.v * (urgent ? 0.4f : 0.7f) + std::max(0.0f, w.v - v.v) * 1.2f;
            return gap >= need;
        }
        return false; // daneben
    };
    for (const Entry& e : m_entries[static_cast<size_t>(target)]) {
        const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
        if (w.id == v.id) {
            continue;
        }
        if (!check(w, e.front)) {
            return false;
        }
    }
    // Fahrzeuge, die gerade aus der Kreuzung in die Spur einbiegen
    const auto it = m_nodeConnectors.find(T.startNode);
    if (it != m_nodeConnectors.end()) {
        for (int ci : it->second) {
            const Seg& C = m_segs[static_cast<size_t>(ci)];
            if (C.to != target) {
                continue;
            }
            for (const Entry& e : m_entries[static_cast<size_t>(ci)]) {
                const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                if (w.id != v.id && w.route[w.ri] == ci && !check(w, e.front - C.length)) {
                    return false;
                }
            }
        }
    }
    return true;
}

void Traffic::changeLane(Vehicle& v, int target) {
    const int cur = v.route[v.ri];
    const Seg& C = m_segs[static_cast<size_t>(cur)];
    const Seg& T = m_segs[static_cast<size_t>(target)];
    v.ghostLane = cur;
    v.shift += C.offset - T.offset; // erscheint erst noch auf der alten Spur, gleitet dann hinüber
    v.shift0 = v.shift;
    v.shiftGone = 0.0f;
    v.shiftLen = std::clamp(2.6f * v.v, 13.0f, 30.0f) * std::sqrt(vehicleAxles(v.model).wheelbase / 2.8f);
    v.s = mapS(cur, v.s, target);
    v.route[v.ri] = target;
    v.changeDir = T.offset > C.offset ? 1 : -1;
}

// ===========================================================================
// Wege suchen (kürzeste Fahrzeit, Abbiegen und Spurwechsel kosten etwas)
// ===========================================================================

bool Traffic::findRoute(int fromLane, float fromS, int toLane, float toS, bool bus, std::vector<int>& route) const {
    route.clear();
    if (fromLane < 0 || toLane < 0) {
        return false;
    }
    auto laneCost = [&](const Seg& s) { return (s.alley && bus ? 4.0f : 1.0f) / std::max(s.limit, 0.5f); };
    auto idxDiff = [&](int a, int b) {
        return std::abs(m_segs[static_cast<size_t>(a)].laneIndex - m_segs[static_cast<size_t>(b)].laneIndex);
    };
    const Seg& start = m_segs[static_cast<size_t>(fromLane)];
    const Seg& goal = m_segs[static_cast<size_t>(toLane)];

    float bestTotal = 1e30f;
    int bestLast = -1;  // letzter Verbinder vor dem Ziel
    int bestEntry = -1; // Spur, in die er führt
    // Ziel liegt auf derselben Straße voraus
    if (start.group == goal.group) {
        const int steps = idxDiff(fromLane, toLane);
        const float goalS = mapS(toLane, toS, fromLane);
        if (goalS > fromS + 4.0f + kChangeRoom * static_cast<float>(steps)) {
            bestTotal = (goalS - fromS) * laneCost(start) + kChangeCost * static_cast<float>(steps);
            bestEntry = fromLane;
        }
    }

    const size_t n = m_segs.size();
    std::vector<float> dist(n, 1e30f);
    std::vector<int> prev(n, -1);
    std::vector<int> changes(n, 0);
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
    dist[static_cast<size_t>(fromLane)] = (start.length - fromS) * laneCost(start);
    queue.push({dist[static_cast<size_t>(fromLane)], fromLane});
    while (!queue.empty()) {
        const auto [d, u] = queue.top();
        queue.pop();
        if (d > dist[static_cast<size_t>(u)] || d >= bestTotal) {
            continue;
        }
        const Seg& U = m_segs[static_cast<size_t>(u)];
        if (!U.connector) {
            // Spurwechsel zur Nachbarspur (braucht Platz)
            const float room = U.group == start.group ? U.length - mapS(fromLane, fromS, u) : U.length;
            for (int dir : {-1, 1}) {
                const int w = sibling(u, dir);
                if (w < 0 || (m_routeTram && !m_segs[static_cast<size_t>(w)].tram) ||
                    room < kChangeRoom * static_cast<float>(changes[static_cast<size_t>(u)] + 1)) {
                    continue;
                }
                const float nd = d + kChangeCost;
                if (nd < dist[static_cast<size_t>(w)]) {
                    dist[static_cast<size_t>(w)] = nd;
                    prev[static_cast<size_t>(w)] = u;
                    changes[static_cast<size_t>(w)] = changes[static_cast<size_t>(u)] + 1;
                    queue.push({nd, w});
                }
            }
            const int groupSize = static_cast<int>(m_groups[static_cast<size_t>(U.group)].size());
            for (int c : U.out) {
                const Seg& W = m_segs[static_cast<size_t>(c)];
                if (m_routeTram && !W.tram) {
                    continue; // Straßenbahn: nur über Gleise
                }
                float cost = W.length / std::max(W.limit, 0.5f);
                if (W.to >= 0) { // Durchfahrt verboten: nur hinein, wenn Start oder Ziel im Stadtteil liegt
                    const Seg& T = m_segs[static_cast<size_t>(W.to)];
                    if (T.noThrough && T.district != start.district && T.district != goal.district) {
                        cost += 6.0f * T.length / std::max(T.limit, 0.5f) + 30.0f;
                    }
                }
                if (W.turn == TurnKind::Left) cost += 3.0f;
                if (W.turn == TurnKind::Right) cost += 1.5f;
                if (W.turn == TurnKind::UTurn) cost += 12.0f;
                if (W.turn == TurnKind::Straight) {
                    cost += kKeepRightCost * static_cast<float>(groupSize - 1 - U.laneIndex);
                }
                if (d + cost < dist[static_cast<size_t>(c)]) {
                    dist[static_cast<size_t>(c)] = d + cost;
                    prev[static_cast<size_t>(c)] = u;
                    queue.push({d + cost, c});
                }
            }
        } else {
            const int w = U.to;
            const Seg& W = m_segs[static_cast<size_t>(w)];
            if (W.group == goal.group) {
                const int steps = idxDiff(w, toLane);
                if (toS >= 3.0f + kChangeRoom * static_cast<float>(steps)) {
                    const float total = d + toS * laneCost(W) + kChangeCost * static_cast<float>(steps);
                    if (total < bestTotal) {
                        bestTotal = total;
                        bestLast = u;
                        bestEntry = w;
                    }
                }
            }
            const float nd = d + W.length * laneCost(W);
            if (nd < dist[static_cast<size_t>(w)]) {
                dist[static_cast<size_t>(w)] = nd;
                prev[static_cast<size_t>(w)] = u;
                changes[static_cast<size_t>(w)] = 0;
                queue.push({nd, w});
            }
        }
    }
    if (bestEntry < 0) {
        return false;
    }
    std::vector<int> path;
    if (bestLast < 0) {
        path.push_back(fromLane);
    } else {
        path.push_back(bestEntry);
        for (int at = bestLast; at >= 0; at = prev[static_cast<size_t>(at)]) {
            path.push_back(at);
            if (at == fromLane) {
                break;
            }
        }
        std::reverse(path.begin(), path.end());
        if (path.front() != fromLane) {
            return false;
        }
    }
    // Befahrene Stücke: Spurwechsel fallen weg (das Fahrzeug bleibt zuerst auf der Spur, in die es kam)
    for (int x : path) {
        if (!route.empty() && siblings(route.back(), x)) {
            continue;
        }
        route.push_back(x);
    }
    return true;
}

bool Traffic::replan(Vehicle& v) {
    const int cur = v.route[v.ri];
    if (m_segs[static_cast<size_t>(cur)].connector) {
        return false;
    }
    std::vector<int> route;
    if (!findRouteV(v, cur, v.s, v.destLane, v.destS, v.heavy, route)) {
        return false;
    }
    for (int c : v.granted) {
        auto& claims = m_segs[static_cast<size_t>(c)].claims;
        claims.erase(std::remove(claims.begin(), claims.end(), v.id), claims.end());
    }
    v.granted.clear();
    v.route = std::move(route);
    v.ri = 0;
    return true;
}

// ===========================================================================
// Fahrzeuge einsetzen
// ===========================================================================

int Traffic::targetCount(float hour) const {
    if (m_fixedCount >= 0) {
        return m_fixedCount;
    }
    if (m_places.size() < 2) {
        return 0;
    }
    int houses = 0;
    int shops = 0;
    int civic = 0;
    for (const Place& p : m_places) {
        (p.kind == 0 ? houses : p.kind == 1 ? shops : civic)++;
    }
    const float base = std::clamp(static_cast<float>(houses) * 0.3f + static_cast<float>(shops) * 0.8f +
                                      static_cast<float>(civic) * 2.5f,
                                  2.0f, 160.0f);
    // Tagesgang: nachts wenig, Berufsverkehr morgens und abends
    const float h = std::fmod(hour + 24.0f, 24.0f);
    float f = 0.65f;
    if (h < 5.0f) f = 0.15f;
    else if (h < 6.5f) f = glm::mix(0.15f, 1.0f, (h - 5.0f) / 1.5f);
    else if (h < 9.0f) f = 1.0f;
    else if (h < 16.0f) f = 0.65f;
    else if (h < 19.0f) f = 1.0f;
    else if (h < 22.0f) f = glm::mix(1.0f, 0.3f, (h - 19.0f) / 3.0f);
    else f = 0.25f;
    return std::max(1, static_cast<int>(std::round(base * f * (1.0f - m_transitShare))));
}

bool Traffic::trySpawn() {
    if (m_places.size() < 2) {
        return false;
    }
    auto pick = [&](int kind) -> int {
        for (int attempt = 0; attempt < 8; ++attempt) {
            const int i = static_cast<int>(rnd() % m_places.size());
            if (kind < 0 || m_places[static_cast<size_t>(i)].kind == kind) {
                return i;
            }
        }
        return static_cast<int>(rnd() % m_places.size());
    };
    // Start: am Bordstein vor einem Haus, das man gerade nicht sieht (nie im Blickfeld auftauchen)
    int origin = -1;
    for (int attempt = 0; attempt < 12 && origin < 0; ++attempt) {
        const int i = pick(0);
        const Place& p = m_places[static_cast<size_t>(i)];
        const Seg& L = m_segs[static_cast<size_t>(p.lane)];
        if (!isVisible(pointOn(L, std::clamp(p.s, 0.0f, L.length)), 14.0f)) {
            origin = i;
        }
    }
    if (origin < 0) {
        return false;
    }
    const float r = rndf();
    const int destKind = r < 0.4f ? 1 : r < 0.6f ? 2 : 0;
    int dest = pick(destKind);
    for (int attempt = 0; attempt < 6 && (dest == origin || glm::distance(m_places[static_cast<size_t>(dest)].pos,
                                                                         m_places[static_cast<size_t>(origin)].pos) < 20.0f);
         ++attempt) {
        dest = pick(-1);
    }
    if (dest == origin) {
        return false;
    }
    const Place& from = m_places[static_cast<size_t>(origin)];
    const Place& to = m_places[static_cast<size_t>(dest)];

    Vehicle v;
    v.id = m_nextId++;
    const bool heavyOk = !m_segs[static_cast<size_t>(from.lane)].alley && !m_segs[static_cast<size_t>(to.lane)].alley;
    int model = pickModel(to.kind == 1, heavyOk);
    // Nachtruhe: nachts (22-6 Uhr) kein Lieferverkehr in den Stadtteil
    if (m_districts && (m_hour >= 22.0f || m_hour < 6.0f) && (m_districts->rulesAt(to.pos) & kRuleNightQuiet) != 0) {
        for (int tries = 0; tries < 6 && vehicleModels()[static_cast<size_t>(model)].kind != VehicleKind::Car; ++tries) {
            model = pickModel(false, false);
        }
    }
    setupVehicle(v, model);

    const Seg& lane = m_segs[static_cast<size_t>(from.lane)];
    const float frontS = freeCurbSpot(from.lane, from.s + v.length * 0.5f, v.length, 0);
    if (frontS < 0.0f || isVisible(pointOn(lane, frontS - v.length * 0.5f), v.length * 0.5f + 5.0f)) {
        return false;
    }
    // Platz frei? (auch niemand kurz dahinter, der gerade angefahren kommt)
    for (const Entry& e : m_entries[static_cast<size_t>(from.lane)]) {
        const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
        const float rear = e.front - w.length;
        if (e.front > frontS - v.length - 3.0f && rear < frontS + 4.0f) {
            return false;
        }
        if (e.front <= frontS - v.length && e.front > frontS - v.length - 14.0f && w.v > 0.5f) {
            return false;
        }
    }
    const float destS = freeCurbSpot(to.lane, to.s, v.length, v.id);
    if (destS < 0.0f || !findRoute(from.lane, frontS, to.lane, destS, v.heavy, v.route)) {
        return false;
    }
    v.s = frontS;
    v.destLane = to.lane;
    v.destS = destS;
    v.startLane = from.lane;
    if (v.route.size() == 1 && v.destS < v.s + 24.0f) {
        return false;
    }
    m_vehicles.push_back(std::move(v));
    m_entries[static_cast<size_t>(from.lane)].push_back({static_cast<int>(m_vehicles.size()) - 1, frontS});
    return true;
}

int Traffic::pickModel(bool shopDest, bool heavyOk) {
    const auto& models = vehicleModels();
    float total = 0.0f;
    for (const VehicleModel& m : models) {
        if (heavyOk || !m.heavy) {
            total += m.weight * (shopDest ? m.shopBias : 1.0f);
        }
    }
    float x = rndf() * total;
    for (size_t i = 0; i < models.size(); ++i) {
        const VehicleModel& m = models[i];
        if (!heavyOk && m.heavy) {
            continue;
        }
        const float w = m.weight * (shopDest ? m.shopBias : 1.0f);
        if (x < w) {
            return static_cast<int>(i);
        }
        x -= w;
    }
    return 0;
}

void Traffic::setupVehicle(Vehicle& v, int model) {
    const VehicleModel& m = vehicleModels()[static_cast<size_t>(std::clamp(model, 0, static_cast<int>(vehicleModels().size()) - 1))];
    v.model = model;
    v.kind = m.kind;
    v.length = m.length;
    v.width = m.width;
    v.heavy = m.heavy;
    v.speedFactor = m.speed * (0.92f + 0.16f * rndf());
    v.accel = m.accel * (0.85f + 0.3f * rndf());
    v.decel = m.heavy ? 2.5f : 3.0f;
    v.palette = pickVehiclePalette(m, rndf());
}

float Traffic::curbOffset(int lane, float width) const {
    if (lane < 0) {
        return 0.0f;
    }
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    if (L.connector || L.group < 0 ||
        L.laneIndex != static_cast<int>(m_groups[static_cast<size_t>(L.group)].size()) - 1) {
        return 0.0f; // nur auf der äußeren Spur wird geparkt
    }
    // Bordstein liegt curbRoom + 1,2 m neben der Spurmitte; 12 cm Abstand lassen
    return std::max(0.0f, L.curbRoom + 1.2f - width * 0.5f - 0.12f);
}

// Abstand zum Nachbarn am Bordstein, damit man mit einem Zug hinein- und wieder herauskommt
static float curbMargin(float len) { return len < 5.6f ? 1.0f : 1.4f; }

// Haltverbot: an Haltestellen muss der Bus heran und wieder heraus; in engen Straßen darf auch gegenüber
// niemand stehen, sonst ist die Fahrbahn zu, solange der Bus hält
void Traffic::updateNoPark() {
    m_noPark.clear();
    for (const Vehicle& v : m_vehicles) {
        for (const glm::vec2& p : v.lineStops) {
            int lane = -1;
            float s = 0.0f;
            if (v.tram || !access(p, lane, s)) {
                continue;
            }
            const Seg& L = m_segs[static_cast<size_t>(lane)];
            const float front = std::clamp(s + 3.0f, v.length + 1.0f, L.length - 1.0f);
            if (std::any_of(m_noPark.begin(), m_noPark.end(), [&](const NoPark& n) { return n.lane == lane && std::abs(n.b - front - 7.0f) < 0.5f; })) {
                continue; // schon von einem anderen Bus derselben Linie
            }
            m_noPark.push_back({lane, front - v.length - 10.0f, front + 7.0f});
            if (curbOffset(lane, 1.8f) - 2.1f >= 0.0f) {
                continue; // breit genug
            }
            for (size_t li = 0; li < m_segs.size(); ++li) {
                const Seg& O = m_segs[li];
                if (!O.connector && O.edge == L.edge && O.forward != L.forward) {
                    m_noPark.push_back({static_cast<int>(li), O.length - front - 3.0f, O.length - front + v.length + 3.0f});
                }
            }
        }
    }
    const bool anyTram = std::any_of(m_segs.begin(), m_segs.end(), [](const Seg& s) { return s.tram; });
    if (m_noPark.empty() && !anyTram) {
        return;
    }
    // Wer schon stand, als die Linie kam: im Haltverbot oder in der engen Straße versetzt gegenüber von
    // einem anderen (dort kommt kein Bus im Slalom durch) -> der Fahrer holt den Wagen bald weg
    for (Parked& q : m_parked) {
        if (q.mission || q.homePending || q.inLane || q.moveAway) {
            continue;
        }
        const Seg& L = m_segs[static_cast<size_t>(q.lane)];
        bool away = std::any_of(m_noPark.begin(), m_noPark.end(), [&](const NoPark& n) {
            return n.lane == q.lane && q.s > n.a && q.s - q.length < n.b;
        });
        away |= tramNoPark(q.lane);
        if (!away && !m_noPark.empty() && curbOffset(q.lane, 1.8f) - 2.1f < 0.0f) {
            for (const Parked& w : m_parked) {
                const Seg& O = m_segs[static_cast<size_t>(w.lane)];
                if (w.id < q.id && !w.moveAway && O.edge == L.edge && O.forward != L.forward) {
                    const float f = O.length - w.s; // sein Heck-Ende auf meiner Spur gemessen
                    away |= f < q.s + 11.0f && f + w.length > q.s - q.length - 11.0f;
                }
            }
        }
        if (away) {
            q.moveAway = true;
            q.departAt = std::min(q.departAt, q.age);
        }
    }
    // Wer noch zu so einem Platz unterwegs ist, sucht sich einen anderen
    for (Vehicle& v : m_vehicles) {
        if (v.tram || v.mission != 0 || !v.lineStops.empty() || v.settled || !v.man.empty() || v.parkPlan != 0 || v.inLane ||
            v.vanish || v.destLane < 0 || v.route[v.ri] == v.destLane || (!tramNoPark(v.destLane) && (m_noPark.empty() || curbOffset(v.destLane, 1.8f) - 2.1f >= 0.0f))) {
            continue;
        }
        const float f = freeCurbSpot(v.destLane, v.destS, v.length, v.id);
        if (f < 0.0f || std::abs(f - v.destS) > 0.1f) {
            newDestination(v);
        }
    }
}

bool Traffic::tramNoPark(int lane) const {
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    return L.tram && !L.connector && curbOffset(lane, 1.8f) - 0.9f - 1.25f - 0.2f < 0.0f;
}

float Traffic::tramBlock(const Vehicle& v) const {
    float ahead = -v.s;
    for (size_t k = v.ri; k < v.route.size() && ahead < 45.0f; ++k) {
        const Seg& S = m_segs[static_cast<size_t>(v.route[k])];
        if (!S.connector) {
            for (const Parked& q : m_parked) {
                if (q.lane != v.route[k] || q.id == v.id) {
                    continue;
                }
                float rear, front;
                parkedExtent(q, rear, front);
                const float effW = q.width * std::abs(std::cos(q.yaw)) + q.length * std::abs(std::sin(q.yaw));
                if (std::abs(parkedLat(q)) - effW * 0.5f - v.width * 0.5f - 0.15f < 0.0f && ahead + front > 0.0f) {
                    // genug Abstand, damit der Wagen davor noch herausfahren kann
                    return std::max(0.0f, ahead + rear - 3.0f);
                }
            }
        }
        ahead += S.length;
    }
    return 1e9f;
}

float Traffic::freeCurbSpot(int lane, float s, float len, uint32_t ignoreId, bool brief) const {
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    if (!brief && tramNoPark(lane)) {
        return -1.0f; // auf den Schienen parkt niemand
    }
    // In engen Straßen (Vorbeifahren nur über die Gegenspur) mehr Abstand zur Kreuzung lassen, damit man
    // vor dem Ausweichen noch auf Gegenverkehr warten kann
    const bool narrow = curbOffset(lane, 1.8f) - 0.9f - 0.9f - 0.3f < 0.0f;
    // nicht direkt hinter der Kreuzung und nicht direkt davor; an Sackgassen braucht das Wenden Platz
    const float lo = len + (L.deadStart ? 14.0f : (narrow ? 13.0f : 3.0f));
    const float hi = L.length - (narrow || L.deadEnd ? 10.0f : 6.0f);
    if (hi < lo) {
        return -1.0f;
    }
    // Gasse: nicht schräg gegenüber von anderen parken, dazwischen käme keiner mehr im Bogen hindurch.
    // Schmale Straße: Lkw und Busse nicht gegenüber von anderen (ein dritter Breiter passt nicht mehr durch);
    // fahren in der Stadt Linienbusse, gilt das für alle (Begegnung Bus/Bus zwischen versetzt Geparkten geht nie auf).
    std::vector<int> across;
    if (narrow && !brief) {
        for (size_t li = 0; li < m_segs.size(); ++li) {
            if (!m_segs[li].connector && m_segs[li].edge == L.edge && m_segs[li].forward != L.forward) {
                across.push_back(static_cast<int>(li));
            }
        }
    }
    const float slalom = 11.0f;
    auto acrossFree = [&](int other, float front, float length, float f) {
        if (!L.alley && m_noPark.empty() && len < 5.0f && length < 5.0f) {
            return true;
        }
        const float O = m_segs[static_cast<size_t>(other)].length;
        return O - front > f + slalom || O - front + length < f - len - slalom;
    };
    auto isFree = [&](float f) {
        const float a = f - len - (brief ? 0.5f : curbMargin(len)); // Platz zum Ein- und Ausfahren (rückwärts einparken)
        const float b = f + curbMargin(len);
        for (const NoPark& n : m_noPark) {
            if (!brief && n.lane == lane && f > n.a && f - len < n.b) {
                return false;
            }
        }
        for (const Parked& q : m_parked) {
            const float grow = q.yaw != 0.0f ? q.width * std::abs(std::sin(q.yaw)) * 0.5f + 0.3f : 0.0f;
            if (q.lane == lane && q.s + grow > a && q.s - q.length - grow < b) {
                return false;
            }
        }
        for (const Vehicle& w : m_vehicles) {
            if (w.id != ignoreId && w.destLane == lane && w.destS > a && w.destS - w.length < b) {
                return false;
            }
            // steht noch zum Ausparken bereit
            if (w.id != ignoreId && !w.tram && w.startLane == lane && !w.startInLane && w.ri == 0 && w.traveled < 1.0f && w.s > a &&
                w.s - w.length < b) {
                return false;
            }
        }
        for (int other : across) {
            for (const Parked& q : m_parked) {
                if (q.lane == other && !acrossFree(other, q.s, q.length, f)) {
                    return false;
                }
            }
            for (const Vehicle& w : m_vehicles) {
                if (w.id != ignoreId && w.destLane == other && !w.lineStops.size() && !acrossFree(other, w.destS, w.length, f)) {
                    return false;
                }
            }
        }
        return true;
    };
    for (int k = 0; k < 11; ++k) {
        const float off = k == 0 ? 0.0f : static_cast<float>((k + 1) / 2) * 5.5f * (k % 2 ? 1.0f : -1.0f);
        const float f = std::clamp(s + off, lo, hi);
        if (isFree(f)) {
            return f;
        }
    }
    return -1.0f;
}

float Traffic::avoidParked(int lane, float s, float width, uint32_t selfId) const {
    float shift = 0.0f;
    for (const Parked& q : m_parked) {
        if (q.lane != lane || q.id == selfId) {
            continue;
        }
        // Grundriss (schräg stehende Unfallwagen brauchen mehr Platz)
        const float c = std::abs(std::cos(q.yaw));
        const float sn = std::abs(std::sin(q.yaw));
        const float effW = q.width * c + q.length * sn;
        const float effL = q.length * c + q.width * sn;
        const float mid = q.s - q.length * 0.5f;
        // so weit darf man höchstens nach rechts, um mit 30 cm Abstand vorbeizukommen
        const float room = parkedLat(q) - effW * 0.5f - width * 0.5f - 0.3f;
        if (room >= 0.0f) {
            continue;
        }
        const float front = mid + effL * 0.5f;
        const float rear = mid - effL * 0.5f;
        const float d = s > front ? s - front : (s < rear ? rear - s : 0.0f);
        const float w = 1.0f - smooth01((d - 1.0f) / 7.0f);
        shift = std::min(shift, room * w);
    }
    return shift;
}

// Wie weit darf ein Punkt bei s höchstens zum Bordstein (Abstand von der Spurmitte), ohne einen
// Abgestellten vor oder neben sich zu streifen? Abgestellte hinter dem Punkt und hinter dem eigenen
// Parkplatz (ab ignoreFrom) zählen nicht.
float Traffic::curbLimit(int lane, float s, float width, uint32_t selfId, float ignoreFrom) const {
    float limit = 1e9f;
    for (const Parked& q : m_parked) {
        if (q.lane != lane || q.id == selfId) {
            continue;
        }
        float rear, front;
        parkedExtent(q, rear, front);
        if (s > front + 0.3f || rear >= ignoreFrom) {
            continue;
        }
        const float c = std::abs(std::cos(q.yaw));
        const float sn = std::abs(std::sin(q.yaw));
        const float effW = q.width * c + q.length * sn;
        const float room = parkedLat(q) - effW * 0.5f - width * 0.5f - 0.3f;
        const float d = s < rear ? rear - s : 0.0f;
        const float w = 1.0f - smooth01((d - 1.0f) / 7.0f);
        limit = std::min(limit, room + (1.0f - w) * 20.0f);
    }
    return limit;
}

void Traffic::parkedExtent(const Parked& q, float& rear, float& front) {
    const float c = std::abs(std::cos(q.yaw));
    const float sn = std::abs(std::sin(q.yaw));
    const float effL = q.length * c + q.width * sn;
    const float mid = q.s - q.length * 0.5f;
    rear = mid - effL * 0.5f;
    front = mid + effL * 0.5f;
}

float Traffic::parkedLat(const Parked& q) const {
    if (q.ownLat) {
        return (q.lat + q.latRear) * 0.5f;
    }
    return q.inLane ? 0.0f : curbOffset(q.lane, q.width);
}

float Traffic::clearAhead(int lane, float s, uint32_t selfId) const {
    float best = 1e9f;
    for (const Parked& q : m_parked) {
        if (q.lane != lane || q.id == selfId) {
            continue;
        }
        float rear, front;
        parkedExtent(q, rear, front);
        if (rear >= s - 0.5f) {
            best = std::min(best, std::max(0.0f, rear - s));
        }
    }
    return best;
}

float Traffic::clearBehind(int lane, float s, uint32_t selfId) const {
    float best = 1e9f;
    for (const Parked& q : m_parked) {
        if (q.lane != lane || q.id == selfId) {
            continue;
        }
        float rear, front;
        parkedExtent(q, rear, front);
        if (front <= s + 0.5f) {
            best = std::min(best, std::max(0.0f, s - front));
        }
    }
    return best;
}

bool Traffic::curbFree(int lane, float from, float to, uint32_t selfId) const {
    for (const Parked& q : m_parked) {
        if (q.lane != lane || q.id == selfId) {
            continue;
        }
        float rear, front;
        parkedExtent(q, rear, front);
        if (front > from && rear < to) {
            return false;
        }
    }
    // Fahrzeuge, die gerade am Bordstein stehen (beim Losfahren oder gerade angekommen)
    for (const Vehicle& w : m_vehicles) {
        if (w.id == selfId || w.route[w.ri] != lane) {
            continue;
        }
        const bool leaving = w.startLane == lane && !w.startInLane && w.traveled < w.length + 2.0f;
        const bool arrived = w.destLane == lane && !w.inLane && w.ri + 1 == w.route.size() &&
                             (w.destS - w.s < 1.0f || w.manKind == ManKind::PullIn);
        if ((leaving || arrived) && w.s > from && w.s - w.length < to) {
            return false;
        }
    }
    return true;
}

float Traffic::freeCurbAnywhere(int lane, float target, float len, uint32_t selfId) const {
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    if (curbOffset(lane, 1.8f) <= 0.0f) {
        return -1.0f;
    }
    const bool narrow = curbOffset(lane, 1.8f) - 0.9f - 0.9f - 0.3f < 0.0f;
    const float lo = len + (L.deadStart ? 14.0f : (narrow ? 13.0f : 3.0f));
    const float hi = L.length - (narrow || L.deadEnd ? 10.0f : 4.0f);
    float best = -1.0f;
    float bestD = 1e9f;
    for (float f = lo; f <= hi; f += 0.5f) {
        const float d = std::abs(f - target);
        if (d >= bestD || !curbFree(lane, f - len - curbMargin(len), f + curbMargin(len), selfId)) {
            continue;
        }
        bool reserved = false;
        for (const Vehicle& w : m_vehicles) {
            reserved |= w.id != selfId && !w.inLane && w.destLane == lane && w.destS > f - len - 0.7f &&
                        w.destS - w.length < f + 0.7f;
        }
        if (!reserved) {
            best = f;
            bestD = d;
        }
    }
    return best;
}

// Kommt im Bereich [zoneA, zoneB] (meine Spur, meine Richtung) Gegenverkehr, neben dem ich mit
// seitlichem Abstand need (negativ = nach links) nicht vorbeipasse?
bool Traffic::oncomingBlocks(const Vehicle& v, int lane, float zoneA, float zoneB, float need) const {
    const Seg& here = m_segs[static_cast<size_t>(lane)];
    for (size_t li = 0; li < m_segs.size(); ++li) {
        const Seg& O = m_segs[li];
        if (O.connector || O.edge != here.edge || O.forward == here.forward) {
            continue;
        }
        for (const Entry& e : m_entries[li]) {
            const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
            if (w.route[w.ri] != static_cast<int>(li)) {
                continue;
            }
            if (w.holdFor == v.id || (w.waitPass && w.v < 0.3f && w.id < v.id) ||
                (w.guardWait > 0.3f && (v.guardWait <= 0.3f || v.id < w.id))) { // wird von der Sicherung gehalten: wartet auf mich
                continue; // wartet selbst auf mich
            }
            const float pos = O.length - e.front; // Front des Gegenverkehrs in meiner Richtung
            const float reach = w.v * 4.0f + 3.0f;  // kommt in der Zeit noch näher
            if (pos + w.length < zoneA || pos - reach > zoneB) {
                continue;
            }
            float own = actualLat(w, w.length * 0.5f);
            if (w.siren && w.id < v.id) {
                own += std::min(0.0f, sirenPassTarget(w) - w.passLat); // hat Vorrang: sein Ausscheren mitrechnen
            }
            const float wLat = -(here.offset + O.offset + own);
            const float minLat = wLat + w.width * 0.5f + v.width * 0.5f + 0.3f;
            if (need < minLat) {
                m_passWho = w.id;
                return true;
            }
        }
    }
    // Abgestellte (z. B. schräge Unfallwagen) auf der Gegenspur: dort ist kein Platz zum Ausweichen
    for (const Parked& q : m_parked) {
        const Seg& O = m_segs[static_cast<size_t>(q.lane)];
        if (O.connector || O.edge != here.edge || O.forward == here.forward) {
            continue;
        }
        float rear = 0.0f;
        float front = 0.0f;
        parkedExtent(q, rear, front);
        const float a = O.length - front; // in meiner Richtung
        const float b = O.length - rear;
        if (b < zoneA || a > zoneB) {
            continue;
        }
        const float sn = std::abs(std::sin(q.yaw));
        const float halfW = (q.width * std::abs(std::cos(q.yaw)) + q.length * sn) * 0.5f;
        const float wLat = -(here.offset + O.offset + parkedLat(q));
        if (need < wLat + halfW + v.width * 0.5f + 0.1f) { // steht still: knapp vorbei genügt
            m_passWho = q.id;
            return true;
        }
    }
    return false;
}

namespace {
using FootBox = Traffic::Box;
bool boxesOverlap(const FootBox& a, const FootBox& b, float shrink) {
    const glm::vec2 d = b.c - a.c;
    if (glm::dot(d, d) > 144.0f) {
        return false;
    }
    const glm::vec2 ar(a.f.y, -a.f.x);
    const glm::vec2 br(b.f.y, -b.f.x);
    auto proj = [&](const FootBox& x, glm::vec2 xr, glm::vec2 axis) {
        return (x.hl - shrink) * std::abs(glm::dot(x.f, axis)) + (x.hw - shrink) * std::abs(glm::dot(xr, axis));
    };
    for (glm::vec2 axis : {a.f, ar, b.f, br}) {
        if (std::abs(glm::dot(d, axis)) > proj(a, ar, axis) + proj(b, br, axis)) {
            return false;
        }
    }
    return true;
}
} // namespace

bool Traffic::overlap(const Box& a, const Box& b) { return boxesOverlap(a, b, 0.0f); }

Traffic::Box Traffic::vehicleBox(const Vehicle& v) const {
    if (!v.tram) {
        return poseBox(poseOf(v), v.model, v.length, v.width);
    }
    glm::vec2 tf;
    glm::vec2 tr;
    const glm::vec3 f3 = vehiclePoint(v, 0.3f, &tf);
    const glm::vec3 r3 = vehiclePoint(v, v.length - 0.3f, &tr);
    float shiftFront = 0.0f;
    float shiftRear = 0.0f;
    if (v.shift != 0.0f && v.shift0 != 0.0f) { // wie in views()
        const float p = v.shift / v.shift0;
        shiftRear = v.shift0 * smooth01(p);
        shiftFront = v.shift0 * smooth01(p - 0.2f);
    }
    const glm::vec2 f = glm::vec2(f3.x, f3.z) + rightOf(tf) * (lateralOffset(v, 0.3f) + shiftFront);
    const glm::vec2 r = glm::vec2(r3.x, r3.z) + rightOf(tr) * (lateralOffset(v, v.length - 0.3f) + shiftRear);
    Box b;
    b.c = (f + r) * 0.5f;
    const glm::vec2 dir = f - r;
    b.f = glm::length(dir) > 1e-4f ? glm::normalize(dir) : glm::vec2(0.0f, 1.0f);
    b.hl = v.length * 0.5f;
    b.hw = v.width * 0.5f;
    return b;
}

Traffic::Box Traffic::parkedBox(const Parked& q) const {
    if (q.posed) {
        return poseBox(q.pose, q.model, q.length, q.width);
    }
    const Seg& L = m_segs[static_cast<size_t>(q.lane)];
    glm::vec2 tf, tr;
    glm::vec3 f = pointOn(L, std::clamp(q.s - 0.3f, 0.0f, L.length), &tf);
    glm::vec3 r = pointOn(L, std::clamp(q.s - q.length + 0.3f, 0.0f, L.length), &tr);
    const float off = parkedLat(q);
    const glm::vec2 rf = rightOf(tf) * (q.ownLat ? q.lat : off);
    const glm::vec2 rr = rightOf(tr) * (q.ownLat ? q.latRear : off);
    Box b;
    b.c = (glm::vec2(f.x, f.z) + rf + glm::vec2(r.x, r.z) + rr) * 0.5f;
    glm::vec2 dir = (glm::vec2(f.x, f.z) + rf) - (glm::vec2(r.x, r.z) + rr);
    dir = glm::length(dir) > 1e-4f ? glm::normalize(dir) : glm::vec2(0.0f, 1.0f);
    if (q.yaw != 0.0f) { // Unfallwagen: gedreht wie in views()
        const float c = std::cos(q.yaw);
        const float s = std::sin(q.yaw);
        dir = glm::vec2(dir.x * c + dir.y * s, -dir.x * s + dir.y * c);
    }
    b.f = dir;
    b.hl = q.length * 0.5f;
    b.hw = q.width * 0.5f;
    return b;
}

bool Traffic::boxBlocked(const Box& box, float margin, uint32_t ignore, bool parkedToo) const {
    Box grown = box;
    grown.hl += margin;
    grown.hw += margin;
    if (m_playerBox && boxesOverlap(grown, *m_playerBox, 0.0f)) {
        return true;
    }
    for (const Vehicle& w : m_vehicles) {
        if (w.id != ignore && glm::distance(vehicleBox(w).c, box.c) < 16.0f && boxesOverlap(grown, vehicleBox(w), 0.0f)) {
            return true;
        }
    }
    for (const Parked& q : m_parked) {
        if (parkedToo && q.id != ignore && boxesOverlap(grown, parkedBox(q), 0.0f)) {
            return true;
        }
    }
    return false;
}

bool Traffic::wouldHit(int index, float ds, float passLat, float pull, float avoidK, uint32_t* hitId) const {
    const Vehicle& me = m_vehicles[static_cast<size_t>(index)];
    if (!me.tram && ds == 0.0f) {
        return false; // im Stand bewegt sich nichts (Ausweichen usw. ist nur eine Absicht)
    }
    const FootBox now = vehicleBox(me);
    FootBox next = now;
    if (me.tram) { // neue Lage probehalber
        Vehicle moved = me;
        moved.s += ds;
        moved.traveled += ds;
        moved.passLat = passLat;
        moved.pull = pull;
        moved.avoidK = avoidK < 0.0f ? me.avoidK : avoidK;
        while (moved.ri + 1 < moved.route.size() && moved.s > m_segs[static_cast<size_t>(moved.route[moved.ri])].length) {
            moved.s -= m_segs[static_cast<size_t>(moved.route[moved.ri])].length;
            ++moved.ri;
        }
        next = vehicleBox(moved);
    } else {
        next = poseBox(nextPose(me, ds, m_dt), me.model, me.length, me.width);
    }
    auto blocks = [&](const FootBox& other) {
        // nur wenn meine Bewegung eine neue Überschneidung erzeugt (nicht schon drin)
        if (!boxesOverlap(next, other, 0.2f)) {
            return false;
        }
        // schon überschnitten: nur Bewegungen erlauben, die wieder herausführen
        return !boxesOverlap(now, other, 0.2f) || glm::distance(next.c, other.c) < glm::distance(now.c, other.c) - 1e-4f;
    };
    for (const Vehicle& w : m_vehicles) {
        if (w.id == me.id) {
            continue;
        }
        const FootBox wb = vehicleBox(w);
        if (glm::distance(wb.c, now.c) > 16.0f) {
            continue;
        }
        if (blocks(wb)) {
            if (hitId) {
                *hitId = w.id;
            }
            return true;
        }
    }
    for (const Parked& q : m_parked) {
        const FootBox b = parkedBox(q);
        if (glm::distance(b.c, now.c) > 14.0f) {
            continue;
        }
        if (blocks(b)) {
            if (hitId) {
                *hitId = q.id;
            }
            return true;
        }
    }
    return false;
}

float Traffic::sirenPassTarget(const Vehicle& v) const {
    const int lane = v.route[v.ri];
    if (!v.siren || m_segs[static_cast<size_t>(lane)].connector) {
        return 0.0f;
    }
    float shift = 0.0f;
    for (const Vehicle& w : m_vehicles) {
        if (w.id == v.id || w.siren || w.pull <= 0.0f || w.route[w.ri] != lane) {
            continue;
        }
        const float room = actualLat(w, w.length * 0.5f) - w.width * 0.5f - v.width * 0.5f - 0.3f;
        if (room >= 0.0f) {
            continue;
        }
        // Abstand meines Fahrzeugs (Front bis Heck) zum Rand-Auto; der Bogen beginnt 8 m davor
        const float myFront = v.s;
        const float myRear = v.s - v.length;
        float d = 0.0f;
        if (myFront < w.s - w.length) {
            d = (w.s - w.length) - myFront;
        } else if (myRear > w.s) {
            d = myRear - w.s;
        }
        if (v.waitPass && d > 0.0f) {
            continue; // wartet auf Gegenverkehr: noch nicht ausscheren (wer schon daneben ist, bleibt draußen)
        }
        const float k = 1.0f - smooth01((d - 1.0f) / 7.0f);
        shift = std::min(shift, room * k);
    }
    return shift;
}

float Traffic::passBlock(const Vehicle& v) const {
    // noch am Bordstein: erst losfahren, wenn auf der eigenen Spur niemand dicht von hinten kommt
    // (wer schon im Zug ist, führt ihn zu Ende)
    if (v.ri == 0 && v.traveled < 0.5f && v.manU < 0.3f && !v.startInLane && v.route[0] == v.startLane) {
        for (const Vehicle& w : m_vehicles) { // jemand rangiert gleich nebenan rückwärts in eine Lücke: abwarten
            if (w.id != v.id && w.destLane == v.startLane && w.parkPlan == 2 && !w.settled && w.stuck < 8.0f && w.route[w.ri] == v.startLane &&
                w.ri + 1 == w.route.size() && std::abs(w.destS - v.s) < 16.0f && w.destS - w.s < 10.0f) {
                return 0.0f;
            }
        }
        for (const Entry& e : m_entries[static_cast<size_t>(v.startLane)]) {
            const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
            // Lücke abwarten: je schneller der andere kommt, desto größer (nach langem Warten etwas mutiger)
            const float reach = v.outWait < 25.0f ? std::max(12.0f, 7.0f + 2.5f * w.v) : 9.0f;
            if (w.id != v.id && w.route[w.ri] == v.startLane && e.front < v.s + 1.0f &&
                e.front > v.s - v.length - reach && w.traveled > 1.0f && !w.settled &&
                (w.v > 0.5f || e.front > v.s - v.length - 1.0f)) {
                return 0.0f;
            }
        }
    }
    if (m_parked.empty()) {
        return 1e9f;
    }
    float best = 1e9f;
    float ahead = -v.s;          // Anfang des betrachteten Stücks, gemessen von meiner Front
    float beforeJunction = 1e9f; // Abstand bis zur nächsten Kreuzung (dort nicht anhalten)
    bool committed = m_segs[static_cast<size_t>(v.route[v.ri])].connector; // schon in der Kreuzung
    for (size_t k = v.ri; k < v.route.size() && ahead < 40.0f; ++k) {
        const int lane = v.route[k];
        const Seg& here = m_segs[static_cast<size_t>(lane)];
        if (here.connector) {
            if (k > v.ri) {
                if (beforeJunction > 1e8f) {
                    // schon freigegeben: man ist auf dem Weg hindurch, nicht davor anhalten
                    committed = std::find(v.granted.begin(), v.granted.end(), lane) != v.granted.end();
                }
                beforeJunction = std::min(beforeJunction, ahead);
            }
            ahead += here.length;
            continue;
        }
        const bool toDest = k + 1 == v.route.size() && lane == v.destLane;
        for (const Parked& q : m_parked) {
            if (q.lane != lane || q.id == v.id) {
                continue;
            }
            float rear, front;
            parkedExtent(q, rear, front);
            const float dist = ahead + rear; // bis zum Heck des Abgestellten
            // noch am Bordstein und der Vordermann steht dicht davor: Ausparken nur ohne Gegenverkehr
            const bool departing = k == v.ri && lane == v.startLane && v.traveled < 0.5f && !v.startInLane &&
                                   dist > -1.0f && dist < 9.0f;
            if ((dist < -0.5f && !departing) || dist > 30.0f || (toDest && rear >= v.destS - 0.3f)) {
                continue; // schon daneben (dann durch), zu weit weg oder hinter dem eigenen Ziel
            }
            const float c = std::abs(std::cos(q.yaw));
            const float sn = std::abs(std::sin(q.yaw));
            const float need = parkedLat(q) - (q.width * c + q.length * sn) * 0.5f - v.width * 0.5f - 0.3f;
            if (need >= 0.0f) {
                continue; // passt ohne Ausweichen
            }
            // in zweiter Reihe direkt vor der Kreuzung: nicht daneben quetschen, dahinter warten
            bool block = q.inLane && here.length - q.s < 10.0f;
            // Gegenverkehr im Überholbereich, der seitlich nicht genug Platz lässt?
            const float zoneA = rear - 2.0f;
            const float zoneB = front + v.length + 2.0f;
            block = block || oncomingBlocks(v, lane, zoneA, zoneB, need);
            // Dahinter staut es sich: nicht daneben stehen bleiben (sonst ist die Gegenspur auch zu)
            if (!block && need < -0.6f && !v.siren) {
                for (const Entry& e : m_entries[static_cast<size_t>(lane)]) {
                    const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                    if (w.id != v.id && w.v < 1.0f && !w.settled && e.front > rear && e.front - w.length < front + v.length + 1.5f) {
                        m_passWho = w.id;
                        block = true;
                        break;
                    }
                }
            }
            if (block && committed && (beforeJunction > 1e8f || dist > beforeJunction)) {
                block = false; // durch die Kreuzung hindurch: dort nicht stehen bleiben
            }
            if (block) {
                // vor dem Ausweichbogen warten (der beginnt 8 m vorher), aber nicht in der Kreuzung;
                // wer schon im Bogen ist, fährt durch
                float stopAt = departing ? 0.0f : dist - 8.5f;
                if (!departing && k == v.ri && v.ri > 0 && v.s < v.length + 1.5f) {
                    stopAt = std::max(stopAt, std::min(dist - 6.0f, v.length + 1.5f - v.s)); // Kreuzung hinter mir räumen
                }
                if (k > v.ri && !departing) { // hinter der Kreuzung ist genug Platz zum Warten: erst hindurch
                    const float clear = ahead + v.length + 1.5f;
                    const bool turned = m_segs[static_cast<size_t>(v.route[k - 1])].turn == TurnKind::UTurn;
                    if (clear <= dist - (turned ? 4.8f : 6.0f)) {
                        best = std::min(best, std::max(dist - 8.5f, clear));
                        continue;
                    }
                }
                if (stopAt > beforeJunction - 0.3f && beforeJunction < 1e8f) {
                    stopAt = beforeJunction - 0.3f;
                }
                if (stopAt > -0.5f) {
                    best = std::min(best, std::max(0.0f, stopAt));
                }
            }
        }
        ahead += here.length;
    }
    return best;
}

void Traffic::park(const Vehicle& v) {
    Parked q;
    q.id = v.id;
    q.kind = v.kind;
    q.model = v.model;
    q.palette = v.palette;
    q.length = v.length;
    q.width = v.width;
    q.heavy = v.heavy;
    q.lane = v.destLane;
    q.s = v.destS;
    q.departAt = 20.0f + 80.0f * rndf();
    q.unseen = v.unseen;
    q.inLane = v.inLane;
    if (v.mission == 1) { // Einsatzort: bleibt mit Blaulicht stehen, bis der Einsatz vorbei ist
        q.mission = true;
        q.siren = v.siren;
        q.departAt = 1e9f;
    }
    if (!v.tram) { // bleibt genau so stehen, wie er eingeparkt hat
        q.posed = true;
        q.pose = poseOf(v);
        if (!v.settled) {
            ++(v.inLane ? m_steer.laneStop : m_steer.flatIn);
            q.lane = v.route[v.ri];
            q.s = v.s;
            q.lat = actualLat(v, 0.3f);
            q.latRear = actualLat(v, v.length - 0.3f);
            const float curb = curbOffset(q.lane, q.width);
            q.ownLat = v.inLane || curb <= 0.0f || std::abs((q.lat + q.latRear) * 0.5f - curb) > 0.25f;
            q.inLane = q.ownLat;
        }
    }
    // Nicht auf ein anderes Fahrzeug springen: sonst dort abstellen, wo der Wagen gerade steht (Spur oder Bordstein)
    if (v.tram && boxBlocked(parkedBox(q), -0.1f, v.id)) {
        const float here = lateralOffset(v, v.length * 0.5f);
        const float curb = curbOffset(q.lane, q.width);
        const bool nearer = curb <= 0.0f || std::abs(here) < std::abs(here - curb);
        const Parked base = q;
        bool found = false;
        for (int k = 0; k < 4 && !found; ++k) {
            q = base;
            q.s = k < 2 ? v.destS : std::min(v.s, v.destS);
            q.inLane = (k % 2 == 0) == nearer;
            found = !(curb <= 0.0f && !q.inLane) && !boxBlocked(parkedBox(q), -0.1f, v.id);
        }
        if (!found) {
            q = base;
            q.s = std::min(v.s, v.destS);
            q.inLane = true; // bleibt seitlich genau so stehen, wie er angehalten hat
            q.ownLat = true;
            q.s = v.s;
            q.lat = lateralOffset(v, 0.3f);
            q.latRear = lateralOffset(v, v.length - 0.3f);
        }
    }
    m_parked.push_back(q);
    // Pkw am Bordstein: jemand steigt aus (die Leute entscheiden, ob sie das zeigen)
    if (!q.mission && !q.inLane && q.kind != VehicleKind::Bus) {
        DoorEvent e;
        e.car = q.id;
        e.arrive = true;
        if (parkedDoor(q, e.door, e.forward)) {
            m_doorEvents.push_back(e);
        }
    }
}

bool Traffic::parkedDoor(const Parked& q, glm::vec3& door, glm::vec3& forward) const {
    if (q.lane < 0) {
        return false;
    }
    const Seg& L = m_segs[static_cast<size_t>(q.lane)];
    glm::vec2 tf;
    glm::vec2 tr;
    glm::vec3 f = pointOn(L, std::clamp(q.s - 0.3f, 0.0f, L.length), &tf);
    glm::vec3 r = pointOn(L, std::clamp(q.s - q.length + 0.3f, 0.0f, L.length), &tr);
    glm::vec3 fwd = f - r;
    fwd.y = 0.0f;
    if (glm::length(fwd) < 1e-4f) {
        fwd = glm::vec3(tf.x, 0.0f, tf.y);
    }
    forward = glm::normalize(fwd);
    glm::vec3 c = (f + r) * 0.5f;
    float off = parkedLat(q) + q.width * 0.5f + 0.45f;
    if (q.posed) {
        const Box b = parkedBox(q);
        forward = glm::vec3(b.f.x, 0.0f, b.f.y);
        c = glm::vec3(b.c.x, c.y, b.c.y);
        off = q.width * 0.5f + 0.45f;
    }
    const glm::vec2 side = rightOf(glm::vec2(forward.x, forward.z));
    door = c + glm::vec3(side.x, 0.0f, side.y) * off + forward * (q.length * 0.08f);
    return true;
}

void Traffic::driverBoarded(uint32_t car) {
    for (Parked& q : m_parked) {
        if (q.id == car && q.driver == 1) {
            q.driver = 2;
        }
    }
}

// ===========================================================================
// Einsätze
// ===========================================================================

std::vector<std::pair<int, float>> Traffic::bothSides(glm::vec2 p) const {
    std::vector<std::pair<int, float>> out;
    int lane = -1;
    float s = 0.0f;
    if (!access(p, lane, s)) {
        return out;
    }
    out.push_back({lane, s});
    // Gegenspur derselben Straße (Einsatzfahrzeuge halten auch auf der anderen Seite)
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    const auto it = m_edgeLanes.find(L.edge);
    if (it != m_edgeLanes.end()) {
        const int other = it->second.first == lane ? it->second.second : it->second.first;
        if (other >= 0 && other != lane && m_segs[static_cast<size_t>(other)].length >= 9.0f) {
            const Seg& O = m_segs[static_cast<size_t>(other)];
            out.push_back({other, std::clamp(closestPointOnPolyline(O.pts, p).arcLength, 5.5f, O.length - 1.0f)});
        }
    }
    return out;
}

bool Traffic::shortestMission(const std::vector<std::pair<int, float>>& starts,
                              const std::vector<std::pair<int, float>>& dests, Vehicle& v, bool startOnCurb) {
    float bestLen = 1e9f;
    bool ok = false;
    for (const auto& [sl, s0] : starts) {
        float frontS = s0;
        if (startOnCurb) {
            frontS = freeCurbSpot(sl, s0 + v.length * 0.5f, v.length, 0, true);
            if (frontS < 0.0f) {
                frontS = std::clamp(s0 + v.length * 0.5f, v.length + 1.0f, m_segs[static_cast<size_t>(sl)].length - 1.0f);
            }
            // nicht in ein anderes Fahrzeug hinein starten
            bool blocked = false;
            for (const Vehicle& w : m_vehicles) {
                blocked |= w.route[w.ri] == sl && w.s > frontS - v.length - 2.0f && w.s - w.length < frontS + 3.0f;
            }
            if (blocked) {
                continue;
            }
        }
        for (const auto& [dl, d0] : dests) {
            float destS = freeCurbSpot(dl, d0 + v.length * 0.5f, v.length, v.id);
            if (destS < 0.0f) {
                destS = freeCurbAnywhere(dl, d0 + v.length * 0.5f, v.length, v.id); // weiter weg, aber frei
            }
            if (destS < 0.0f) {
                destS = std::clamp(d0 + v.length * 0.5f, v.length + 1.0f, m_segs[static_cast<size_t>(dl)].length - 1.0f);
            }
            // Ziel nur ein paar Meter vor (oder hinter) dem Start: ein Stück vorfahren statt einmal um den Block
            if (dl == sl && destS > frontS - 15.0f && destS < frontS + 4.5f &&
                frontS + 4.5f < m_segs[static_cast<size_t>(dl)].length - 0.5f) {
                destS = frontS + 4.5f;
            }
            std::vector<int> route;
            if (!findRoute(sl, frontS, dl, destS, v.heavy, route)) {
                continue;
            }
            if (route.size() == 1 && destS < frontS + 3.0f) {
                destS = std::min(frontS + 3.0f, m_segs[static_cast<size_t>(dl)].length - 0.5f);
            }
            // Bordstein dort belegt (oder keiner da): in zweiter Reihe halten, die anderen fahren vorbei
            bool taken = !curbFree(dl, destS - v.length - 0.6f, destS + 0.6f, v.id);
            for (const Vehicle& w : m_vehicles) { // schon von einem anderen zum Parken vorgemerkt
                taken |= w.id != v.id && !w.inLane && w.destLane == dl && w.destS > destS - v.length - 0.6f &&
                         w.destS - w.length < destS + 0.6f;
            }
            const bool inLane = curbOffset(dl, v.width) <= 0.0f || taken;
            if (inLane) { // zweite Reihe nicht direkt vor oder hinter der Kreuzung
                const float L = m_segs[static_cast<size_t>(dl)].length;
                if (L - 12.0f > v.length + 8.0f) {
                    destS = std::clamp(destS, v.length + 8.0f, L - 12.0f);
                }
            }
            // nicht dorthin, wo schon ein anderer Einsatzwagen oder Unfallwagen steht (oder hin will) und
            // seitlich kein Platz daneben bleibt; dann ein Stück weiter vor oder zurück
            {
                const float myLat = inLane ? 0.0f : curbOffset(dl, v.width);
                auto clashAt = [&](float ds0) {
                    // in zweiter Reihe nicht gegenüber von einem, der auf der Gegenspur ebenfalls in zweiter Reihe steht
                    // (sonst kommt keiner mehr durch)
                    if (inLane) {
                        const Seg& here = m_segs[static_cast<size_t>(dl)];
                        const float myA = ds0 - v.length - 6.0f;
                        const float myB = ds0 + 6.0f;
                        for (size_t li = 0; li < m_segs.size(); ++li) {
                            const Seg& O = m_segs[li];
                            if (O.connector || O.edge != here.edge || O.forward == here.forward) {
                                continue;
                            }
                            for (const Vehicle& w : m_vehicles) {
                                if (w.id != v.id && w.mission == 1 && !w.done && w.inLane && w.destLane == static_cast<int>(li) &&
                                    O.length - w.destS < myB && O.length - w.destS + w.length > myA) {
                                    return true;
                                }
                            }
                            for (const Parked& q : m_parked) {
                                if (q.lane != static_cast<int>(li)) { // auch am Bordstein gegenüber wird es zu eng
                                    continue;
                                }
                                float rear = 0.0f;
                                float front = 0.0f;
                                parkedExtent(q, rear, front);
                                if (O.length - front < myB && O.length - rear > myA) {
                                    return true;
                                }
                            }
                        }
                    }
                    for (const Vehicle& w : m_vehicles) {
                        if (w.id == v.id || w.mission == 0 || w.destLane != dl || w.done) {
                            continue;
                        }
                        if (w.destS > ds0 - v.length - 0.6f && w.destS - w.length < ds0 + 0.6f) {
                            const float wl = w.inLane ? 0.0f : curbOffset(dl, w.width);
                            if (std::abs(wl - myLat) < (v.width + w.width) * 0.5f + 0.2f) {
                                return true;
                            }
                        }
                    }
                    for (const Parked& q : m_parked) {
                        if (q.id == v.id || q.lane != dl) {
                            continue;
                        }
                        float rear = 0.0f;
                        float front = 0.0f;
                        parkedExtent(q, rear, front);
                        if (front > ds0 - v.length - 0.6f && rear < ds0 + 0.6f) {
                            const float hw = (q.width * std::abs(std::cos(q.yaw)) + q.length * std::abs(std::sin(q.yaw))) * 0.5f;
                            if (std::abs(parkedLat(q) - myLat) < v.width * 0.5f + hw + 0.2f) {
                                return true;
                            }
                        }
                    }
                    return false;
                };
                if (clashAt(destS)) {
                    const float L = m_segs[static_cast<size_t>(dl)].length;
                    float found = -1.0f;
                    for (float d = 0.5f; d <= 40.0f && found < 0.0f; d += 0.5f) {
                        for (const float c : {destS + d, destS - d}) {
                            if (c >= v.length + 1.0f && c <= L - 1.0f && !clashAt(c)) {
                                found = c;
                                break;
                            }
                        }
                    }
                    if (found < 0.0f) {
                        continue; // auf dieser Spur kein Platz
                    }
                    destS = found;
                    if (route.size() == 1 && destS < frontS + 3.0f) {
                        continue;
                    }
                }
            }
            float len = destS - frontS;
            for (size_t k = 0; k + 1 < route.size(); ++k) {
                len += m_segs[static_cast<size_t>(route[k])].length;
            }
            // lieber dicht am Einsatzort halten als ein paar Meter Weg sparen
            float penalty = 0.0f;
            if (inLane) {
                // zweite Reihe nur, wenn seitlich genug Platz neben den Parkern bleibt; sonst nur als letzter Ausweg
                bool tight = taken && curbOffset(dl, 1.9f) < (v.width + 1.9f) * 0.5f + 0.2f;
                // gegenüber steht schon etwas: dann wäre die Straße ganz zu
                const Seg& D = m_segs[static_cast<size_t>(dl)];
                const glm::vec3 me3 = pointOn(D, std::max(0.0f, destS - v.length * 0.5f));
                for (const Parked& q : m_parked) {
                    if (q.lane == dl || q.id == v.id) {
                        continue;
                    }
                    const Seg& Q = m_segs[static_cast<size_t>(q.lane)];
                    glm::vec2 t;
                    const glm::vec3 c3 = pointOn(Q, std::max(0.0f, q.s - q.length * 0.5f), &t);
                    const glm::vec2 c = glm::vec2(c3.x, c3.z) + rightOf(t) * parkedLat(q);
                    tight |= glm::distance(c, glm::vec2(me3.x, me3.z)) < (v.length + q.length) * 0.5f + 1.0f;
                }
                penalty = tight ? 400.0f : 25.0f;
            }
            len += 5.0f * std::abs(destS - (d0 + v.length * 0.5f)) + penalty;
            if (len < bestLen) {
                bestLen = len;
                v.route = std::move(route);
                v.s = frontS;
                v.startLane = sl;
                v.destLane = dl;
                v.destS = destS;
                v.inLane = inLane;
                ok = true;
            }
        }
    }
    return ok;
}

uint32_t Traffic::dispatch(int model, int palette, glm::vec2 from, glm::vec2 to, bool siren) {
    const auto starts = bothSides(from);
    const auto dests = bothSides(to);
    if (starts.empty() || dests.empty()) {
        return 0;
    }
    Vehicle v;
    v.id = m_nextId++;
    setupVehicle(v, model);
    v.palette = palette;
    v.mission = 1;
    v.siren = siren;
    v.speedFactor *= siren ? 1.25f : 1.0f;
    // kürzester Weg: aus der Wache in beide Richtungen, am Ziel auf beiden Straßenseiten halten
    if (!shortestMission(starts, dests, v, true)) {
        return 0;
    }
    const int startLane = v.startLane;
    const float frontS = v.s;
    const uint32_t id = v.id;
    m_vehicles.push_back(std::move(v));
    if (!m_entries.empty()) {
        m_entries[static_cast<size_t>(startLane)].push_back({static_cast<int>(m_vehicles.size()) - 1, frontS});
    }
    return id;
}

int Traffic::departMission(size_t k, glm::vec2 to, bool siren) {
    const Parked q = m_parked[k];
    Vehicle v;
    setupVehicle(v, q.model);
    v.id = q.id;
    v.palette = q.palette;
    v.mission = 2;
    v.startInLane = q.inLane;
    v.pose = q.posed ? q.pose : poseFromBox(parkedBox(q), q.model);
    v.posed = true;
    v.siren = siren;
    v.speedFactor *= siren ? 1.25f : 1.0f;
    const auto dests = bothSides(to);
    if (dests.empty() || !shortestMission({{q.lane, q.s}}, dests, v, false)) {
        return 0;
    }
    // beim Ausparken nicht seitlich in ein anderes Fahrzeug springen: dann später noch einmal versuchen
    if (boxBlocked(vehicleBox(v), -0.1f, v.id)) {
        return 2;
    }
    m_parked[k] = m_parked.back();
    m_parked.pop_back();
    m_vehicles.push_back(std::move(v));
    if (!m_entries.empty()) {
        m_entries[static_cast<size_t>(q.lane)].push_back({static_cast<int>(m_vehicles.size()) - 1, q.s});
    }
    return 1;
}

bool Traffic::sendTo(uint32_t id, glm::vec2 to, bool siren) {
    for (size_t k = 0; k < m_parked.size(); ++k) {
        if (m_parked[k].id != id) {
            continue;
        }
        const int r = departMission(k, to, siren);
        if (r == 2) {
            m_parked[k].homePending = true;
            m_parked[k].homeTo = to;
            m_parked[k].homeSiren = siren;
        }
        return r != 0;
    }
    return false;
}

Traffic::MissionState Traffic::missionState(uint32_t id) const {
    for (const Vehicle& v : m_vehicles) {
        if (v.id == id && !v.done) {
            return MissionState::Driving;
        }
    }
    for (const Parked& q : m_parked) {
        if (q.id == id) {
            return MissionState::Arrived;
        }
    }
    return MissionState::Gone;
}

bool Traffic::vehiclePose(uint32_t id, glm::vec3& pos, glm::vec3& forward) const {
    for (const VehicleView& v : views()) {
        if (v.id == id) {
            pos = glm::vec3(v.transform[3]);
            forward = v.forward;
            return true;
        }
    }
    return false;
}

void Traffic::setSiren(uint32_t id, bool on) {
    for (Parked& q : m_parked) {
        if (q.id == id) {
            q.siren = on;
        }
    }
    for (Vehicle& v : m_vehicles) {
        if (v.id == id) {
            v.siren = on;
        }
    }
}

uint32_t Traffic::placeWreck(int model, int palette, glm::vec2 near, float yaw) {
    int lane = -1;
    float s = 0.0f;
    if (!access(near, lane, s)) {
        return 0;
    }
    const VehicleModel& m = vehicleModels()[static_cast<size_t>(std::clamp(model, 0, static_cast<int>(vehicleModels().size()) - 1))];
    // nicht in die Gegenspur ragen: so wenig schräg, dass die innere Ecke diesseits der Mittellinie bleibt
    {
        const Seg& L = m_segs[static_cast<size_t>(lane)];
        const RoadNetwork::Edge* road = m_roads ? m_roads->edge(L.edge) : nullptr;
        if (!(road && road->oneWay)) {
            const float c = curbOffset(lane, m.width);
            for (int k = 0; k < 20; ++k) {
                const float hw = (m.length * std::abs(std::sin(yaw)) + m.width * std::abs(std::cos(yaw))) * 0.5f;
                if (c - hw >= -std::abs(L.offset) + 0.15f) {
                    break;
                }
                yaw *= 0.85f;
            }
        }
    }
    // schräg gedreht braucht der Wagen mehr Länge am Bordstein
    const float effL = m.length * std::abs(std::cos(yaw)) + m.width * std::abs(std::sin(yaw));
    const float f = freeCurbSpot(lane, s + m.length * 0.5f, effL + 1.2f, 0);
    if (f < 0.0f || curbOffset(lane, m.width) <= 0.0f) {
        return 0;
    }
    Parked q;
    q.id = m_nextId++;
    q.kind = m.kind;
    q.model = model;
    q.palette = palette;
    q.length = m.length;
    q.width = m.width;
    q.heavy = m.heavy;
    q.lane = lane;
    q.s = f - (effL - m.length) * 0.5f; // gedrehter Grundriss liegt ganz im geprüften Stück
    q.departAt = 1e9f;
    q.mission = true;
    q.yaw = yaw;
    if (boxBlocked(parkedBox(q), 0.4f, 0, false)) {
        return 0; // dort steht oder fährt gerade jemand: kein Unfall direkt auf einem anderen Auto
    }
    m_parked.push_back(q);
    return q.id;
}

void Traffic::release(uint32_t id) {
    for (Parked& q : m_parked) {
        if (q.id == id) {
            q.mission = false; // verschwindet, sobald es länger keiner sieht (fährt nie mehr los)
            q.homePending = false;
            q.siren = false;
        }
    }
    for (Vehicle& v : m_vehicles) {
        if (v.id == id) {
            v.mission = 0;
            v.siren = false;
            v.vanish = true;
        }
    }
}

bool Traffic::routeToStop(Vehicle& v, int fromLane, float fromS) {
    if (v.lineStops.empty()) {
        return false;
    }
    v.nextStop = std::clamp(v.nextStop, 0, static_cast<int>(v.lineStops.size()) - 1);
    int dl = -1;
    float ds = 0.0f;
    if (!access(v.lineStops[static_cast<size_t>(v.nextStop)], dl, ds)) {
        return false;
    }
    const Seg& D = m_segs[static_cast<size_t>(dl)];
    // Front ein Stück hinter dem Häuschen: die vordere Tür steht am Wartehäuschen
    const float destS = std::clamp(ds + 3.0f, v.length + 1.0f, D.length - 1.0f);
    std::vector<int> route;
    if (!findRouteV(v, fromLane, fromS, dl, destS, true, route)) {
        return false;
    }
    v.route = std::move(route);
    v.ri = 0;
    v.s = fromS;
    v.destLane = dl;
    v.destS = destS;
    v.inLane = curbOffset(dl, v.width) <= 0.0f;
    v.done = false;
    v.parked = 0.0f;
    v.parkPlan = 0;
    v.settled = false;
    v.outDone = false;
    v.outWait = 0.0f;
    v.dwell = 0.0f;
    v.lineStop = 0.0f;
    v.arrival = -1.0f;
    return true;
}

uint32_t Traffic::startLineBus(int model, int palette, glm::vec2 depot, std::vector<glm::vec2> stops, uint32_t line, bool tram) {
    if (stops.empty()) {
        return 0;
    }
    // vom Bordstein vor dem Busbahnhof: die Straßenseite mit dem kürzeren Weg zur ersten Haltestelle
    // (sonst fährt der Bus erst bis zur nächsten Wendestelle in die falsche Richtung)
    Vehicle best;
    float bestLen = 1e9f;
    for (const auto& [lane, s0] : bothSides(depot)) {
        Vehicle v;
        v.id = m_nextId;
        setupVehicle(v, model);
        v.palette = palette;
        v.line = line;
        v.lineStops = stops;
        v.tram = tram;
        v.nextStop = 0;
        const float frontS = freeCurbSpot(lane, s0 + v.length * 0.5f, v.length, 0, true);
        if (frontS < 0.0f) {
            continue;
        }
        v.startLane = lane;
        if (!routeToStop(v, lane, frontS) || boxBlocked(vehicleBox(v), 0.2f, v.id)) {
            continue;
        }
        float len = v.destS - v.s;
        for (size_t k = 0; k + 1 < v.route.size(); ++k) {
            len += m_segs[static_cast<size_t>(v.route[k])].length;
        }
        if (len < bestLen) {
            bestLen = len;
            best = std::move(v);
        }
    }
    if (bestLen > 1e8f) {
        return 0; // kein Weg oder Platz belegt: später noch einmal
    }
    ++m_nextId;
    const uint32_t id = best.id;
    const int lane = best.startLane;
    const float frontS = best.s;
    m_vehicles.push_back(std::move(best));
    if (!m_entries.empty()) {
        m_entries[static_cast<size_t>(lane)].push_back({static_cast<int>(m_vehicles.size()) - 1, frontS});
    }
    return id;
}

void Traffic::setLineStops(uint32_t bus, std::vector<glm::vec2> stops) {
    for (Vehicle& v : m_vehicles) {
        if (v.id != bus) {
            continue;
        }
        if (stops.empty()) {
            v.lineStops.clear();
            v.vanish = true;
            return;
        }
        v.lineStops = std::move(stops);
        v.nextStop = std::min(v.nextStop, static_cast<int>(v.lineStops.size()) - 1);
        if (!replan(v)) { // Weg zum (evtl. neuen) Ziel neu suchen
            const int lane = v.route[v.ri];
            if (!m_segs[static_cast<size_t>(lane)].connector) {
                routeToStop(v, lane, v.s);
            }
        }
        return;
    }
}

bool Traffic::lineBusAlive(uint32_t bus) const {
    for (const Vehicle& v : m_vehicles) {
        if (v.id == bus) {
            return !v.lineStops.empty() && !v.vanish;
        }
    }
    return false;
}

bool Traffic::randomRoadSpot(glm::vec2& pos, bool unseenOnly) {
    std::vector<int> lanes;
    for (size_t i = 0; i < m_segs.size(); ++i) {
        const Seg& L = m_segs[i];
        if (!L.connector && L.length > 24.0f && curbOffset(static_cast<int>(i), 1.8f) > 0.0f) {
            lanes.push_back(static_cast<int>(i));
        }
    }
    if (lanes.empty()) {
        return false;
    }
    for (int attempt = 0; attempt < 20; ++attempt) {
        const int lane = lanes[rnd() % lanes.size()];
        const Seg& L = m_segs[static_cast<size_t>(lane)];
        const float s = 10.0f + rndf() * (L.length - 20.0f);
        glm::vec2 t;
        const glm::vec3 p = pointOn(L, s, &t);
        if (unseenOnly && isVisible(p, 12.0f)) {
            continue;
        }
        const glm::vec2 r = rightOf(t) * (curbOffset(lane, 1.8f) + 1.0f);
        pos = glm::vec2(p.x, p.z) + r;
        return true;
    }
    return false;
}

bool Traffic::curbPoint(glm::vec2 p, glm::vec3& out) const {
    int lane = -1;
    float s = 0.0f;
    if (!access(p, lane, s)) {
        return false;
    }
    glm::vec2 t;
    const glm::vec3 q = pointOn(m_segs[static_cast<size_t>(lane)], s, &t);
    const glm::vec2 r = rightOf(t) * (curbOffset(lane, 1.8f) + 0.9f);
    out = q + glm::vec3(r.x, 0.0f, r.y);
    return true;
}

bool Traffic::tryDepart(bool boardedOnly) {
    std::vector<size_t> ready;
    std::vector<size_t> boarded;
    for (size_t i = 0; i < m_parked.size(); ++i) {
        if (m_parked[i].age >= m_parked[i].departAt) {
            ready.push_back(i);
            const Parked& q = m_parked[i];
            if (q.driver == 2 || (q.moveAway && (q.driver == 0 || q.driverWait >= 90.0f))) {
                boarded.push_back(i);
            }
        }
    }
    if (boardedOnly) {
        if (boarded.empty()) {
            return false;
        }
        ready = boarded;
        buildEntries();
    }
    if (ready.empty() || m_places.size() < 2) {
        return false;
    }
    // wer schon eingestiegen ist, fährt zuerst
    const size_t k = boarded.empty() ? ready[rnd() % ready.size()] : boarded[rnd() % boarded.size()];
    {
        Parked& w = m_parked[k];
        // Im Blickfeld: erst kommt der Fahrer aus dem Haus und steigt ein (höchstens 90 s warten)
        if (w.driver == 0 && !w.mission && !w.inLane && w.unseen <= 0.0f &&
            w.kind != VehicleKind::Bus) {
            DoorEvent e;
            e.car = w.id;
            e.arrive = false;
            if (parkedDoor(w, e.door, e.forward)) {
                w.driver = 1;
                w.driverWait = 0.0f;
                m_doorEvents.push_back(e);
                return false;
            }
        }
        if (w.driver == 1 && w.driverWait < 90.0f) {
            return false;
        }
    }
    const Parked q = m_parked[k];
    const Seg& lane = m_segs[static_cast<size_t>(q.lane)];
    // niemand darf gerade dicht dahinter angefahren kommen
    for (const Entry& e : m_entries[static_cast<size_t>(q.lane)]) {
        const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
        if (e.front > q.s - q.length - 3.0f && e.front - w.length < q.s + 4.0f) {
            return false;
        }
        if (e.front <= q.s - q.length && e.front > q.s - q.length - std::max(16.0f, 8.0f + 3.0f * w.v) && w.v > 0.5f) {
            return false;
        }
    }
    const glm::vec3 here = pointOn(lane, q.s);
    for (int attempt = 0; attempt < 6; ++attempt) {
        const Place& to = m_places[rnd() % m_places.size()];
        if (glm::distance(to.pos, glm::vec2(here.x, here.z)) < 20.0f ||
            (q.heavy && m_segs[static_cast<size_t>(to.lane)].alley)) {
            continue;
        }
        Vehicle v;
        setupVehicle(v, q.model);
        v.id = q.id;
        v.palette = q.palette;
        const float destS = freeCurbSpot(to.lane, to.s, v.length, v.id);
        if (destS < 0.0f || !findRoute(q.lane, q.s, to.lane, destS, v.heavy, v.route)) {
            continue;
        }
        if (v.route.size() == 1 && destS < q.s + 24.0f) {
            continue;
        }
        v.s = q.s;
        v.destLane = to.lane;
        v.destS = destS;
        v.startLane = q.lane;
        v.startInLane = q.inLane;
        v.pose = q.posed ? q.pose : poseFromBox(parkedBox(q), q.model);
        v.posed = true;
        v.unseen = q.unseen;
        m_parked[k] = m_parked.back();
        m_parked.pop_back();
        m_vehicles.push_back(std::move(v));
        m_entries[static_cast<size_t>(q.lane)].push_back({static_cast<int>(m_vehicles.size()) - 1, q.s});
        return true;
    }
    return false;
}

void Traffic::setViewer(const glm::mat4& vp, glm::vec3 eye) {
    auto row = [&](int i) { return glm::vec4(vp[0][i], vp[1][i], vp[2][i], vp[3][i]); };
    const glm::vec4 r0 = row(0);
    const glm::vec4 r1 = row(1);
    const glm::vec4 r2 = row(2);
    const glm::vec4 r3 = row(3);
    m_frustum[0] = r3 + r0; // links
    m_frustum[1] = r3 - r0; // rechts
    m_frustum[2] = r3 + r1; // unten
    m_frustum[3] = r3 - r1; // oben
    m_frustum[4] = r3 + r2; // nah (großzügig, auch bei Tiefe 0..1)
    m_frustum[5] = r3 - r2; // fern
    for (glm::vec4& p : m_frustum) {
        const float len = glm::length(glm::vec3(p));
        if (len > 1e-6f) {
            p /= len;
        }
    }
    m_eye = eye;
    m_hasViewer = true;
}

bool Traffic::isVisible(glm::vec3 p, float radius) const {
    if (!m_hasViewer) {
        return false;
    }
    // Im Dunst weit draußen erkennt man nichts mehr
    if (glm::distance(p, m_eye) > 320.0f + radius) {
        return false;
    }
    for (int i = 0; i < 5; ++i) {
        if (glm::dot(glm::vec3(m_frustum[i]), p) + m_frustum[i].w < -radius) {
            return false;
        }
    }
    return true;
}

void Traffic::updateVisibility(float dt) {
    for (Vehicle& v : m_vehicles) {
        glm::vec2 t;
        const glm::vec3 c = vehiclePoint(v, v.length * 0.5f, &t);
        v.unseen = isVisible(c, v.length * 0.5f + 1.5f) ? 0.0f : v.unseen + dt;
    }
    for (Parked& q : m_parked) {
        q.age += dt;
        q.driverWait += dt;
        const glm::vec3 c = pointOn(m_segs[static_cast<size_t>(q.lane)], std::max(0.0f, q.s - q.length * 0.5f));
        q.unseen = isVisible(c, q.length * 0.5f + 1.5f) ? 0.0f : q.unseen + dt;
    }
    // Abgestellte verschwinden erst, wenn die Kamera über 5 s woanders war (als wären sie weggefahren)
    for (size_t i = 0; i < m_parked.size();) {
        if (!m_parked[i].mission && m_parked[i].unseen > kVanishAfter) {
            m_parked[i] = m_parked.back();
            m_parked.pop_back();
        } else {
            ++i;
        }
    }
}

// ===========================================================================
// Kreuzungen: Regeln, Ampeln
// ===========================================================================

bool Traffic::isJunction(uint32_t node) const {
    if (!m_roads) {
        return false;
    }
    const auto it = m_roads->nodes().find(node);
    if (it == m_roads->nodes().end() || it->second.edges.size() < 3) {
        return false;
    }
    const RoadNetwork::Edge* e = m_roads->edge(it->second.edges.front());
    return e != nullptr && isCarRoad(e->type); // Kreuzungen von Fußwegen zählen nicht
}

uint32_t Traffic::junctionAt(glm::vec2 p, float radius) const {
    if (!m_roads) {
        return 0;
    }
    uint32_t best = 0;
    float bestD = 1e30f;
    for (const auto& [id, node] : m_roads->nodes()) {
        if (!isJunction(id)) {
            continue;
        }
        float widest = 0.0f;
        for (uint32_t e : node.edges) {
            if (const RoadNetwork::Edge* edge = m_roads->edge(e)) {
                widest = std::max(widest, edge->width);
            }
        }
        const float d = glm::distance(node.position, p);
        if (d < std::max(radius, widest * 0.75f) && d < bestD) {
            bestD = d;
            best = id;
        }
    }
    return best;
}

const JunctionSettings& Traffic::junction(uint32_t node) const {
    static const JunctionSettings kDefault;
    static const JunctionSettings kRing = [] {
        JunctionSettings s;
        s.rule = JunctionRule::PriorityRoad; // Kreisverkehr: wer im Kreis fährt, hat Vorfahrt
        return s;
    }();
    const auto it = m_junctions.find(node);
    if (it != m_junctions.end()) {
        return it->second;
    }
    return ringEdges(node).empty() ? kDefault : kRing;
}

std::vector<uint32_t> Traffic::ringEdges(uint32_t node) const {
    std::vector<uint32_t> out;
    if (!m_roads) {
        return out;
    }
    const auto nit = m_roads->nodes().find(node);
    if (nit == m_roads->nodes().end()) {
        return out;
    }
    for (uint32_t eid : nit->second.edges) {
        const RoadNetwork::Edge* e = m_roads->edge(eid);
        if (e && e->ring) {
            out.push_back(eid);
        }
    }
    return out;
}

void Traffic::applyJunction(uint32_t /*node*/) {
    rebuildKeepVehicles();
    m_districtsFor = ~0u; // Verbinder neu: Tempo der Stadtteile neu anwenden
}

const std::vector<SignalPhase>& Traffic::phases(uint32_t node) const {
    static const std::vector<SignalPhase> kNone;
    const auto it = m_junctions.find(node);
    if (it != m_junctions.end() && !it->second.phases.empty()) {
        return it->second.phases;
    }
    const auto at = m_autoPhases.find(node);
    return at != m_autoPhases.end() ? at->second : kNone;
}

std::vector<SignalPhase>& Traffic::editPhases(uint32_t node) {
    JunctionSettings& s = m_junctions[node];
    if (s.phases.empty()) {
        const auto at = m_autoPhases.find(node);
        if (at != m_autoPhases.end()) {
            s.phases = at->second;
        }
    }
    return s.phases;
}

int Traffic::currentPhase(uint32_t node) const {
    const auto it = m_signals.find(node);
    return it != m_signals.end() ? it->second.phase : 0;
}

std::vector<uint32_t> Traffic::priorityEdges(uint32_t node) const {
    const auto armList = arms(node);
    const JunctionSettings& s = junction(node);
    std::vector<uint32_t> out;
    for (uint32_t e : s.priority) {
        for (const auto& a : armList) {
            if (a.first == e) {
                out.push_back(e);
            }
        }
    }
    if (!out.empty() || !m_roads) {
        return out;
    }
    // Kreisverkehr: der Ring hat Vorfahrt
    if (s.priority.empty()) {
        const std::vector<uint32_t> ring = ringEdges(node);
        if (ring.size() >= 2) {
            return ring;
        }
    }
    // Automatisch: die breitesten Straßen, möglichst gerade durch die Kreuzung
    float best = -1e30f;
    for (size_t i = 0; i < armList.size(); ++i) {
        for (size_t j = i + 1; j < armList.size(); ++j) {
            const RoadNetwork::Edge* a = m_roads->edge(armList[i].first);
            const RoadNetwork::Edge* b = m_roads->edge(armList[j].first);
            if (!a || !b) {
                continue;
            }
            const float score = (a->width + b->width) * 0.5f - glm::dot(armList[i].second, armList[j].second) * 3.0f;
            if (score > best) {
                best = score;
                out = {armList[i].first, armList[j].first};
            }
        }
    }
    return out;
}

bool Traffic::isPriority(uint32_t node, uint32_t edge) const {
    const auto list = priorityEdges(node);
    return std::find(list.begin(), list.end(), edge) != list.end();
}

void Traffic::updateSignals(float dt) {
    for (const auto& [node, settings] : m_junctions) {
        if (settings.rule != JunctionRule::TrafficLight) {
            continue;
        }
        const auto& list = phases(node);
        if (list.empty()) {
            continue;
        }
        SignalState& st = m_signals[node];
        st.phase = std::min(st.phase, static_cast<int>(list.size()) - 1);
        st.t += dt;
        if (st.stage == 0 && st.t >= list[static_cast<size_t>(st.phase)].duration) {
            st.stage = 1;
            st.t = 0.0f;
        } else if (st.stage == 1 && st.t >= kYellow) {
            st.stage = 2;
            st.t = 0.0f;
        } else if (st.stage == 2 && st.t >= kAllRed) {
            st.stage = 0;
            st.t = 0.0f;
            st.phase = (st.phase + 1) % static_cast<int>(list.size());
        }
    }
}

int Traffic::signalState(const Seg& C) const {
    if (junction(C.node).rule != JunctionRule::TrafficLight) {
        return 0;
    }
    const auto& list = phases(C.node);
    if (list.empty()) {
        return 0;
    }
    const auto it = m_signals.find(C.node);
    const SignalState st = it != m_signals.end() ? it->second : SignalState{};
    const int phase = std::min(st.phase, static_cast<int>(list.size()) - 1);
    if (!containsMovement(list[static_cast<size_t>(phase)].green, C.movement)) {
        return 2;
    }
    return st.stage == 0 ? 0 : st.stage == 1 ? 1 : 3; // 3 = Räumen (alles rot, eigene Phase gerade zu Ende)
}

int Traffic::laneSignal(int lane) const {
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    if (junction(L.endNode).rule != JunctionRule::TrafficLight || !isJunction(L.endNode)) {
        return -1;
    }
    int best = 2;
    for (int c : L.out) {
        const int s = signalState(m_segs[static_cast<size_t>(c)]);
        best = std::min(best, s == 3 ? 2 : s);
    }
    return best;
}

// ===========================================================================
// Simulation
// ===========================================================================

void Traffic::buildEntries() {
    for (auto& list : m_entries) {
        list.clear();
    }
    for (size_t i = 0; i < m_vehicles.size(); ++i) {
        const Vehicle& v = m_vehicles[i];
        size_t k = v.ri;
        float front = v.s;
        m_entries[static_cast<size_t>(v.route[k])].push_back({static_cast<int>(i), front});
        float rear = v.s - v.length;
        while (rear < 0.0f && k > 0) {
            --k;
            const float len = m_segs[static_cast<size_t>(v.route[k])].length;
            front += len;
            rear += len;
            m_entries[static_cast<size_t>(v.route[k])].push_back({static_cast<int>(i), front});
        }
        // Während des Spurwechsels ragt das Fahrzeug noch in die alte Spur
        if (v.ghostLane >= 0 && siblings(v.ghostLane, v.route[v.ri])) {
            m_entries[static_cast<size_t>(v.ghostLane)].push_back(
                {static_cast<int>(i), mapS(v.route[v.ri], v.s, v.ghostLane)});
        }
    }
}

bool Traffic::firstInLane(int vehicle) const {
    const Vehicle& v = m_vehicles[static_cast<size_t>(vehicle)];
    const int lane = v.route[v.ri];
    for (const Entry& e : m_entries[static_cast<size_t>(lane)]) {
        const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
        if (e.vehicle != vehicle && e.front > v.s && w.route[w.ri] == lane && !(v.siren && !w.siren && w.pull > 0.5f)) {
            return false;
        }
    }
    return true;
}

bool Traffic::yieldsTo(const Seg& mine, const Seg& other) const {
    const glm::vec2 dM = mine.inDir;
    const glm::vec2 dO = other.inDir;
    // Gleiche Zufahrt (mehrspurig): die innere Spur lässt die äußere zuerst
    if (glm::dot(dM, dO) > 0.8f) {
        return mine.movement.fromLane < other.movement.fromLane;
    }
    const JunctionRule rule = junction(mine.node).rule;
    if (rule == JunctionRule::PriorityRoad) {
        const bool mm = isPriority(mine.node, mine.movement.fromEdge);
        const bool om = isPriority(mine.node, other.movement.fromEdge);
        if (mm != om) {
            return !mm; // Nebenstraße wartet
        }
    }
    // Gegenverkehr: Linksabbieger (und Wender) lassen geradeaus/rechts Fahrende durch
    if (glm::dot(dO, dM) < -0.6f) {
        return (mine.turn == TurnKind::Left || mine.turn == TurnKind::UTurn) &&
               (other.turn == TurnKind::Straight || other.turn == TurnKind::Right);
    }
    // Sonst (auch bei gleichzeitig grünen Wegen einer Ampel): der andere kommt von rechts: Richtung, aus der er kommt (-dO), zeigt nach rechts
    return glm::dot(-dO, rightOf(dM)) > 0.35f;
}

bool Traffic::mayEnter(const Vehicle& v, int connector, int* reason, uint32_t* blocker) const {
    int dummy = 0;
    int& why = reason ? *reason : dummy;
    why = 0;
    const Seg& C = m_segs[static_cast<size_t>(connector)];
    const JunctionSettings& settings = junction(C.node);
    const JunctionRule rule = isJunction(C.node) ? settings.rule : JunctionRule::RightBeforeLeft;
    const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];
    const float toEnd = cur.connector ? 0.0f : cur.length - v.s;

    // 0) Ampel und Stopschild
    if (rule == JunctionRule::TrafficLight && !v.siren) {
        const int st = signalState(C);
        const bool clearing = st == 3 && (C.turn == TurnKind::Left || C.turn == TurnKind::UTurn) && v.lineStop > 0.3f;
        if (st == 2 || (st == 3 && !clearing) || (st == 1 && toEnd > v.v * v.v / (2.0f * 3.5f) + 1.0f)) {
            why = 5;
            return false;
        }
    }
    const bool mustStop = rule == JunctionRule::AllWayStop ||
                          (rule == JunctionRule::PriorityRoad && settings.stopSigns &&
                           !isPriority(C.node, C.movement.fromEdge));
    if (mustStop && !v.siren && v.lineStop < 0.8f) {
        why = 6;
        return false;
    }
    // Wenden in der Sackgasse braucht die ganze Breite: immer nur einer
    if (C.turn == TurnKind::UTurn && !v.tram) {
        for (uint32_t w : C.claims) {
            if (w != v.id) {
                why = 1;
                if (blocker) {
                    *blocker = w;
                }
                return false;
            }
        }
    }
    // 1) Niemand auf einem kreuzenden Weg in der Kreuzung
    for (int k : C.conflicts) {
        for (uint32_t w : m_segs[static_cast<size_t>(k)].claims) {
            if (w != v.id) {
                why = 1;
                if (blocker) {
                    *blocker = w;
                }
                return false;
            }
        }
    }
    // 2) Platz hinter der Kreuzung (Kreuzung nicht blockieren)
    const Seg& M = m_segs[static_cast<size_t>(C.to)];
    float lastRear = M.length;
    for (const Entry& e : m_entries[static_cast<size_t>(C.to)]) {
        const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
        if (v.siren && !w.siren && w.pull > 0.5f) {
            continue; // steht für mich am Rand: daneben ist Platz
        }
        lastRear = std::min(lastRear, e.front - w.length);
    }
    float pending = 0.0f;
    auto countPending = [&](const Seg& k) {
        for (uint32_t id : k.claims) {
            if (id == v.id) {
                continue;
            }
            for (const Vehicle& w : m_vehicles) {
                if (w.id == id && w.route[w.ri] != C.to) {
                    pending += w.length + kJamGap;
                }
            }
        }
    };
    countPending(C);
    for (int k : C.conflicts) {
        if (m_segs[static_cast<size_t>(k)].to == C.to) {
            countPending(m_segs[static_cast<size_t>(k)]);
        }
    }
    const float need = v.length + 2.0f * kJamGap + 2.0f; // mit Reserve: Rückstau wächst, während man durchfährt
    const bool endsHere = v.route.back() == C.to && v.destS < need;
    if (!endsHere) {
        if (M.length >= need) {
            if (lastRear - pending < need) {
                why = 2;
                return false;
            }
        } else if (lastRear < M.length - 0.01f || pending > 0.0f) {
            why = 2;
            return false;
        }
    }
    // Blaulicht: Vorrang vor allen anderen (nur freie Kreuzung und Platz dahinter zählen)
    if (v.siren) {
        return true;
    }
    // Vorfahrt der anderen: wartende Fahrzeuge vorn in ihrer Spur auf kreuzenden Wegen
    auto forEachRival = [&](auto&& fn) {
        for (int k : C.conflicts) {
            const Seg& K = m_segs[static_cast<size_t>(k)];
            if (K.from == C.from) {
                continue;
            }
            for (const Entry& e : m_entries[static_cast<size_t>(K.from)]) {
                const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                if (w.id == v.id || w.ri + 1 >= w.route.size() || w.route[w.ri] != K.from || w.route[w.ri + 1] != k) {
                    continue;
                }
                if (fn(K, w, e.vehicle)) {
                    return true;
                }
            }
        }
        return false;
    };
    // 3) Stop an allen Zufahrten: wer zuerst an seiner Haltelinie stand, fährt zuerst
    if (rule == JunctionRule::AllWayStop) {
        const bool yield = forEachRival([&](const Seg&, const Vehicle& w, int idx) {
            if (w.arrival < 0.0f || !firstInLane(idx)) {
                return false;
            }
            if (w.arrival < v.arrival - 0.05f || (std::abs(w.arrival - v.arrival) <= 0.05f && w.id < v.id)) {
                why = 3;
                if (blocker) {
                    *blocker = w.id;
                }
                return true;
            }
            return false;
        });
        return !yield;
    }
    // 3) Vorfahrt: wer Vorrang hat und gleich da ist, fährt zuerst
    const bool yield = forEachRival([&](const Seg& K, const Vehicle& w, int idx) {
        if (!yieldsTo(C, K)) {
            return false;
        }
        if (rule == JunctionRule::TrafficLight && signalState(K) >= 2) {
            return false; // der andere hat Rot
        }
        const float dist = m_segs[static_cast<size_t>(K.from)].length - w.s;
        const bool near = dist < 7.0f || (w.v > 0.5f && dist / w.v < 4.5f);
        if (!near || !firstInLane(idx)) { // wer hinten in der Schlange steht, kommt noch nicht
            return false;
        }
        // Verklemmung (z. B. vier Autos gleichzeitig bei rechts vor links): wer am längsten
        // wartet, fährt – wie im echten Verkehr per Handzeichen.
        if (v.wait > 2.0f && w.v < 0.3f && w.wait > 0.5f && v.wait >= w.wait) {
            return false;
        }
        why = 3;
        if (blocker) {
            *blocker = w.id;
        }
        return true;
    });
    if (yield) {
        return false;
    }
    // 4) Rücksicht: Wer schon lange wartet, wird durchgelassen – sonst kommt eine Richtung im dichten
    //    Verkehr nie dran. An der Vorfahrtstraße erst nach längerer Zeit (wie ein freundlicher Fahrer).
    if (rule == JunctionRule::RightBeforeLeft || rule == JunctionRule::PriorityRoad) {
        const float patience = rule == JunctionRule::RightBeforeLeft ? 6.0f : 12.0f;
        const bool courtesy = forEachRival([&](const Seg&, const Vehicle& w, int idx) {
            if (w.wait > patience && w.wait > v.wait + 2.0f && (w.blockedBy == 1 || w.blockedBy == 3) &&
                firstInLane(idx)) {
                why = 4;
                if (blocker) {
                    *blocker = w.id;
                }
                return true;
            }
            return false;
        });
        if (courtesy) {
            return false;
        }
    }
    return true;
}

// Wie weit müsste v zurücksetzen, damit der entgegenkommende w an den Abgestellten auf seiner Seite ganz
// vorbeikommt und wieder einscheren kann? < 0 = geht nicht (Kreuzung oder Schlange dahinter)
float Traffic::yieldDistance(const Vehicle& v, const Vehicle& w) const {
    const int mine = v.route[v.ri];
    const int his = w.route[w.ri];
    const Seg& L = m_segs[static_cast<size_t>(mine)];
    const Seg& O = m_segs[static_cast<size_t>(his)];
    if (L.connector || O.connector || L.edge != O.edge || L.forward == O.forward || v.tram || v.siren || !v.man.empty() || v.settled) {
        return -1.0f;
    }
    // Reihe der Abgestellten, an der er vorbei muss (Lücken, in die er nicht hineinpasst, zählen mit)
    float end = w.s;
    for (bool grown = true; grown;) {
        grown = false;
        for (const Parked& q : m_parked) {
            float rear, front;
            parkedExtent(q, rear, front);
            if (q.lane == his && front > end && rear < end + w.length + 13.0f) {
                end = front;
                grown = true;
            }
        }
    }
    const float target = O.length - (end + w.length + 3.0f); // bis hierher darf meine Front höchstens stehen
    float need = v.length + 0.5f;                           // so viel Platz braucht die Schlange hinter mir
    for (const Vehicle& b : m_vehicles) {
        if (b.id != v.id && b.route[b.ri] == mine && b.s < v.s) {
            if (b.tram || !b.man.empty()) {
                return -1.0f;
            }
            need += b.length + 1.5f;
        }
    }
    return target < need ? -1.0f : std::max(3.0f, v.s - target);
}

// Bittet den Hintermann, ein Stück zurückzusetzen; false = er kann nicht
bool Traffic::askBack(uint32_t id) {
    for (Vehicle& w : m_vehicles) {
        if (w.id == id && !w.tram && w.man.empty() && !w.settled && (w.backOff > 0.0f || w.backOffCool <= 0.0f)) {
            if (w.backOff <= 0.0f) {
                w.backOff = 5.0f;
                w.backOffTime = 0.0f;
                w.backOffCool = 15.0f;
            }
            return true;
        }
    }
    return false;
}

void Traffic::step(float dt) {
    g_watchStage = 100; // Rettungsgasse, Vorbereitung
    m_dt = dt;
    buildEntries();

    auto isGranted = [](const Vehicle& v, int c) {
        return std::find(v.granted.begin(), v.granted.end(), c) != v.granted.end();
    };

    // 0) Rettungsgasse: wer ein Blaulicht dicht hinter sich hat, fährt an den Bordstein und hält an
    for (Vehicle& w : m_vehicles) {
        w.yielding = false;
    }
    for (const Vehicle& v : m_vehicles) {
        if (!v.siren) {
            continue;
        }
        float ahead = -v.s;
        for (size_t k = v.ri; k < v.route.size() && ahead < 45.0f; ++k) {
            const int si = v.route[k];
            const Seg& S = m_segs[static_cast<size_t>(si)];
            if (k > v.ri && S.connector && std::find(v.granted.begin(), v.granted.end(), si) == v.granted.end() &&
                v.v < 1.5f) {
                break; // Blaulicht steht noch vor der Kreuzung: dahinter muss (noch) keiner Platz machen
            }
            for (const Entry& e : m_entries[static_cast<size_t>(si)]) {
                Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                const float d = ahead + e.front;
                if (w.siren || w.mission != 0 || w.route[w.ri] != si || S.connector || d <= -v.length || d > 45.0f ||
                    (S.length - e.front < 12.0f && w.pull <= 0.0f)) { // dicht vor der Kreuzung: bleibt in der Spur (Blaulicht wartet dahinter)
                    continue;
                }
                if (curbOffset(si, w.width) > 0.6f) {
                    w.yielding = true;
                }
            }
            ahead += S.length;
        }
        // Gegenverkehr auf derselben Straße macht ebenfalls Platz (Blaulicht nutzt notfalls die Gegenspur)
        const Seg& here = m_segs[static_cast<size_t>(v.route[v.ri])];
        if (!here.connector && !v.waitPass) { // wartet das Blaulicht selbst, fährt der Gegenverkehr weiter
            for (size_t li = 0; li < m_segs.size(); ++li) {
                const Seg& O = m_segs[li];
                if (O.connector || O.edge != here.edge || O.forward == here.forward) {
                    continue;
                }
                for (const Entry& e : m_entries[li]) {
                    Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                    const float pos = O.length - e.front; // Front des Gegenverkehrs, in meiner Richtung gemessen
                    if (w.siren || w.mission != 0 || w.route[w.ri] != static_cast<int>(li) || pos < v.s - 4.0f ||
                        pos > v.s + 40.0f) {
                        continue;
                    }
                    if (curbOffset(static_cast<int>(li), w.width) > 0.6f) {
                        w.yielding = true;
                    }
                }
            }
        }
    }

    // 1) Spurwechsel, Freigaben an Kreuzungen und Beschleunigung
    for (size_t i = 0; i < m_vehicles.size(); ++i) {
        g_watchStage = 120;
        g_watchVehicle = static_cast<int>(m_vehicles[i].id);
        Vehicle& v = m_vehicles[i];
        // --- Lenkung: Ausparken, Wenden, Einparken als geplante Züge ---
        bool atCurb = false; // steht noch am Bordstein und wartet aufs Ausparken
        if (!v.tram) {
            if (!v.posed) {
                v.pose = poseOf(v);
                v.posed = true;
            }
            atCurb = v.startLane >= 0 && !v.startInLane && !v.outDone && v.traveled < 0.02f && v.manU <= 0.0f && v.ri == 0 &&
                     v.route[0] == v.startLane;
            if (atCurb) {
                const bool first = v.outWait <= 0.0f;
                const int tick = static_cast<int>(v.outWait * 0.5f);
                v.outWait += dt;
                if (first || static_cast<int>(v.outWait * 0.5f) != tick) { // Nachbarn können weggefahren oder dazugekommen sein
                    std::vector<ManPoint> man;
                    if (planPullOut(v, man)) {
                        startMan(v, std::move(man), ManKind::PullOut, first ? 0.9f : std::max(v.manWait, 0.0f));
                    } else {
                        v.man.clear();
                        v.manKind = ManKind::None;
                        if (v.outWait > 20.0f) {
                            steerNote(v, "Ausparken ohne Plan");
                        }
                        m_steer.outFree += v.outWait > 20.0f ? 1 : 0;
                        v.outDone = v.outWait > 20.0f; // kein Zug möglich: einfach vorsichtig losfahren
                    }
                }
            } else if (v.man.empty() && m_segs[static_cast<size_t>(v.route[v.ri])].connector &&
                       m_segs[static_cast<size_t>(v.route[v.ri])].turn == TurnKind::UTurn && v.s < 0.8f) {
                std::vector<ManPoint> man;
                if (planTurnAround(v, man)) {
                    startMan(v, std::move(man), ManKind::Turn, 0.1f);
                }
            }
            updateParking(v, dt);
        }
        {
            const float np = v.yielding ? std::min(1.0f, v.pull + dt / 1.4f) : std::max(0.0f, v.pull - dt / 2.0f);
            if (np == v.pull || !wouldHit(static_cast<int>(i), 0.0f, v.passLat, np)) {
                v.pull = np; // nicht seitlich in Abgestellte oder Nachbarn hineinziehen
            }
        }
        v.overtakeCool = std::max(0.0f, v.overtakeCool - dt);
        // seitliches Hinübergleiten
        if (v.shift != 0.0f && !v.tram) { // Straßenfahrzeuge: über den gefahrenen Weg (im Stand rutscht nichts)
            if (v.shiftGone - v.length > 0.55f * v.shiftLen) {
                v.ghostLane = -1;
            }
            if (v.shiftGone > v.shiftLen + v.length) {
                v.shift = 0.0f;
                v.ghostLane = -1;
            }
        } else if (v.shift != 0.0f) {
            const float rate = std::abs(v.shift0) / kChangeTime;
            const float step = std::min(std::abs(v.shift), rate * dt);
            v.shift -= (v.shift > 0.0f ? 1.0f : -1.0f) * step;
            if (std::abs(v.shift) < 1e-3f) {
                v.shift = 0.0f;
            }
            if (std::abs(v.shift) < std::abs(v.shift0) * 0.35f) {
                v.ghostLane = -1;
            }
        }

        // --- Spurwahl ---
        {
            const int curIdx = v.route[v.ri];
            const Seg& cur = m_segs[static_cast<size_t>(curIdx)];
            const bool holdsNext = v.ri + 1 < v.route.size() && isGranted(v, v.route[v.ri + 1]);
            if (!cur.connector && !holdsNext && v.man.empty() && !atCurb) {
                const bool last = v.ri + 1 == v.route.size();
                const float toEnd = last ? v.destS - v.s : cur.length - v.s;
                const int need = requiredLane(v);
                v.changeDir = 0;
                if (need >= 0 && need != curIdx && siblings(need, curIdx)) {
                    const int dir = m_segs[static_cast<size_t>(need)].laneIndex > cur.laneIndex ? 1 : -1;
                    const int target = sibling(curIdx, dir);
                    const int steps = std::abs(m_segs[static_cast<size_t>(need)].laneIndex - cur.laneIndex);
                    const bool urgent = toEnd < 45.0f * static_cast<float>(steps);
                    if (urgent) {
                        v.changeDir = m_segs[static_cast<size_t>(target)].offset > cur.offset ? 1 : -1;
                    }
                    if (target >= 0 && v.shift == 0.0f && toEnd > 3.0f &&
                        gapOk(v, target, mapS(curIdx, v.s, target), urgent)) {
                        changeLane(v, target);
                    } else if (toEnd < 2.0f && v.v < 0.3f) {
                        // Keine Lücke bis zum Ende: anderen Weg nehmen (ohne Wechsel)
                        v.changeWait += dt;
                        if (v.changeWait > 6.0f) {
                            v.changeWait = 0.0f;
                            if (!replan(v) && (v.tram || !newDestination(v))) {
                                v.vanish = true; // kein Weg mehr: verschwinden, sobald es keiner sieht
                            }
                        }
                    }
                } else if (m_groups[static_cast<size_t>(cur.group)].size() > 1 && v.overtakeCool <= 0.0f &&
                           v.shift == 0.0f && toEnd > 60.0f && cur.laneIndex > 0) {
                    // Überholen: langsames Fahrzeug vor mir, links ist frei
                    const float desired = cur.limit * v.speedFactor;
                    float leadGap = 1e9f;
                    float leadV = 0.0f;
                    for (const Entry& e : m_entries[static_cast<size_t>(curIdx)]) {
                        const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                        const float g = e.front - w.length - v.s;
                        if (e.vehicle != static_cast<int>(i) && g > 0.0f && g < leadGap) {
                            leadGap = g;
                            leadV = w.v;
                        }
                    }
                    if (leadGap < 30.0f && leadV > 1.5f && leadV < desired - 2.0f) {
                        const int target = sibling(curIdx, -1);
                        const float sT = mapS(curIdx, v.s, target);
                        std::vector<int> route;
                        if (target >= 0 && gapOk(v, target, sT, false) &&
                            findRoute(target, sT, v.destLane, v.destS, v.heavy, route)) {
                            changeLane(v, target);
                            v.route = std::move(route);
                            v.ri = 0;
                            v.overtakeCool = 8.0f;
                        }
                    }
                }
            }
        }

        const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];

        // Vor der Kreuzung: darf ich hinein?
        if (v.ri + 1 < v.route.size()) {
            const int next = v.route[v.ri + 1];
            const Seg& N = m_segs[static_cast<size_t>(next)];
            if (N.connector && !isGranted(v, next)) {
                const float toEnd = cur.length - v.s;
                const float decide = std::max(6.0f, v.v * v.v / (2.0f * kComfortBrake) + 5.0f);
                // Nur das vorderste Fahrzeug der Spur meldet sich an der Kreuzung an (sonst blockiert
                // eine Reservierung von hinten den Vordermann, der in eine kreuzende Richtung will)
                const bool first = firstInLane(static_cast<int>(i));
                const bool rightLane = N.from == v.route[v.ri];
                if (first && toEnd < 2.5f && v.v < 0.2f) {
                    if (v.lineStop <= 0.0f) {
                        v.arrival = m_time;
                    }
                    v.lineStop += dt;
                }
                int why = 0;
                if (first && rightLane && toEnd < decide && mayEnter(v, next, &why) &&
                    passBlock(v) > toEnd + 0.5f) { // hinter der Kreuzung erst Gegenverkehr abwarten: dann gar nicht hinein
                    v.granted.push_back(next);
                    m_segs[static_cast<size_t>(next)].claims.push_back(v.id);
                    v.wait = 0.0f;
                    v.blockedBy = 0;
                } else if (toEnd < 6.0f && v.v < 0.3f) {
                    v.blockedBy = first ? why : 0;
                    v.wait += dt;
                }
            }
        }

        // Hindernis voraus: Fahrzeug, Haltelinie oder Ziel
        float vLimit = cur.limit * v.speedFactor * m_weatherSpeed;
        if (v.yielding || v.pull > 0.3f) {
            // Rettungsgasse: am Rand anhalten (bis dahin langsam hinüberrollen)
            const bool rolling = !v.tram && v.pull > 0.1f && v.yielding &&
                                 std::abs(guideLat(v, v.ri, v.s, 0.0f) - actualLat(v, v.length * 0.6f)) > 0.3f;
            vLimit = std::min(vLimit, std::max(6.0f * (1.0f - v.pull) + 0.05f, rolling ? 1.8f : 0.0f));
        }
        bool manReverse = false;
        float manStop = 1e9f;
        if (!v.tram) {
            vLimit = std::min(vLimit, curveLimit(v));
            if (!v.man.empty()) {
                vLimit = std::min(vLimit, manSpeed(v, manReverse, manStop));
            } else if (v.parkPlan == 1 || v.parkPlan == 2) { // zum Einparken rechtzeitig langsamer
                const float rest = toDestination(v) - (v.parkPlan == 1 ? v.planDist : 0.0f);
                vLimit = std::min(vLimit, std::sqrt(2.6f * 2.6f + 2.0f * 1.5f * std::max(rest, 0.0f)));
            }
        }
        v.waitFor = 0;
        float gap = 1e9f;     // für das Fahrmodell
        float physGap = 1e9f; // echter freier Weg
        bool sirenWaits = false; // Blaulicht wartet neben einem Rand-Auto auf Gegenverkehr
        float leadV = 0.0f;
        float ahead = -v.s;
        for (size_t k = v.ri; k < v.route.size(); ++k) {
            const int si = v.route[k];
            const Seg& S = m_segs[static_cast<size_t>(si)];
            if (k > v.ri) {
                vLimit = std::min(vLimit, std::sqrt(S.limit * S.limit * v.speedFactor * v.speedFactor * m_weatherSpeed * m_weatherSpeed +
                                                    2.0f * kComfortBrake * std::max(ahead, 0.0f)));
                if (S.connector && !isGranted(v, si)) {
                    const float g = ahead - 0.3f;
                    if (g < physGap) {
                        physGap = g;
                        gap = g + kJamGap;
                        leadV = 0.0f;
                    }
                    break;
                }
            }
            float best = 1e9f;
            float bestV = 0.0f;
            uint32_t bestId = 0;
            for (const Entry& e : m_entries[static_cast<size_t>(si)]) {
                if (e.vehicle == static_cast<int>(i)) {
                    continue;
                }
                if (k == v.ri && e.front <= v.s + 1e-3f) {
                    continue; // hinter mir
                }
                const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                if (v.siren && !w.siren && w.pull > 0.5f) {
                    // steht am Rand: Blaulicht fährt vorbei, wenn der Gegenverkehr es zulässt
                    const float need = actualLat(w, w.length * 0.5f) - w.width * 0.5f - v.width * 0.5f - 0.3f;
                    if (need >= 0.0f) {
                        continue;
                    }
                    if (e.front - w.length < v.s - 0.3f && k == v.ri) {
                        continue; // schon daneben: durchfahren
                    }
                    if (oncomingBlocks(v, si, e.front - w.length - 2.0f, e.front + v.length + 2.0f, need)) {
                        sirenWaits = true; // Gegenverkehr: dahinter warten
                    } else if (v.passLat <= need + 0.15f) {
                        continue; // weit genug ausgeschert: vorbei
                    }
                }
                float g = ahead + e.front - w.length;
                float wv = w.v;
                if (w.parkPlan == 2 && !w.settled && v.man.empty() && w.ri + 1 == w.route.size() && w.route[w.ri] == si) {
                    // parkt gleich rückwärts ein: hinter der Lücke warten (wer schon daneben ist, fährt normal auf)
                    const float hold = ahead + w.destS - w.length - 2.0f;
                    if (hold < g && hold > -0.5f) {
                        g = hold;
                        wv = 0.0f;
                    }
                }
                if (v.siren && !w.siren && w.pull > 0.5f && !v.tram) {
                    g -= 4.0f; // Platz lassen, um links herauszulenken
                }
                if (v.manKind == ManKind::PullIn) {
                    g += kJamGap; // zieht schon an den Bordstein: darf dichter auffahren (die Sicherung passt auf)
                }
                if (g < best) {
                    best = g;
                    bestV = wv;
                    bestId = w.id;
                }
            }
            // Zebrastreifen: wenn jemand darüber will, vor der Haltelinie stehen bleiben
            if (!S.connector && si < static_cast<int>(m_segZebras.size())) {
                for (const ZebraStop& zs : m_segZebras[static_cast<size_t>(si)]) {
                    if (zs.zebra >= static_cast<int>(m_zebraBusy.size()) || m_zebraBusy[static_cast<size_t>(zs.zebra)] == 0) {
                        continue;
                    }
                    const float line = zs.s - zs.half - 1.2f;
                    if (k == v.ri && v.s > line + 0.3f) {
                        continue; // schon an der Linie vorbei: weiterfahren (nicht auf dem Streifen stehen bleiben)
                    }
                    const float g = ahead + line;
                    const bool canStop = v.v * v.v <= 2.0f * 4.5f * std::max(g, 0.01f) || v.v < 1.0f;
                    if (g < best && canStop) {
                        best = g;
                        bestV = 0.0f;
                    }
                }
            }
            // Bahnübergang: Schranke zu -> vor der Haltelinie stehen bleiben
            if (!S.connector && si < static_cast<int>(m_segBarriers.size())) {
                for (const ZebraStop& bs : m_segBarriers[static_cast<size_t>(si)]) {
                    if (bs.zebra >= static_cast<int>(m_barrierClosed.size()) || m_barrierClosed[static_cast<size_t>(bs.zebra)] == 0) {
                        continue;
                    }
                    const float line = bs.s - bs.half - 1.0f;
                    if (k == v.ri && v.s > line + 0.3f) {
                        continue; // schon drüber/drauf: weiterfahren und räumen
                    }
                    const float g = ahead + line;
                    const bool canStop = v.v * v.v <= 2.0f * 6.0f * std::max(g, 0.01f) || v.v < 1.0f;
                    if (g < best && canStop) {
                        best = g;
                        bestV = 0.0f;
                    }
                }
            }
            // Spieler zu Fuß auf der Spur: davor anhalten (wie vor einem stehenden Hindernis)
            for (const auto& [ws, wsS, wsRoom, wsV] : m_walkerOn) {
                if (ws != si || wsRoom > v.width * 0.5f + 0.22f) {
                    continue;
                }
                if (k == v.ri && v.s > wsS + 0.4f) {
                    continue; // Spieler steht schon hinter der Front (daneben/dahinter)
                }
                const float g = ahead + wsS - 0.8f;
                if (g < best) {
                    best = g;
                    bestV = wsV;
                }
            }
            if (k + 1 == v.route.size() && v.manKind != ManKind::PullIn && v.manKind != ManKind::PullOut) {
                // rückwärts einparken: erst daran vorbeifahren
                const float g = ahead + v.destS + (v.parkPlan == 2 && !v.tram ? v.planDist : 0.0f);
                if (g < best) {
                    if (g < physGap) {
                        physGap = g + 0.05f;
                        gap = g + kJamGap;
                        leadV = 0.0f;
                    }
                }
            }
            if (best < 1e8f) {
                if (best < physGap) {
                    physGap = best;
                    gap = best;
                    leadV = bestV;
                    v.waitFor = bestId;
                }
                break;
            }
            ahead += S.length;
            if (ahead > 80.0f) {
                break;
            }
        }

        g_watchStage = 122;
        // Abgestellte, an denen man nur über die Gegenspur vorbeikommt: Gegenverkehr abwarten
        {
            m_passWho = 0;
            float pb = v.tram ? tramBlock(v) : passBlock(v);
            // Notausgang: eine Dreiviertelminute beidseitig verkeilt und keiner kann zurück -> einer schiebt sich durch
            if (pb < 3.0f && m_passWho != 0 && v.stuck > 45.0f && v.holdFor == 0 && !v.tram) {
                v.forceUntil = m_time + 12.0f;
                steerNote(v, "Notausgang");
            }
            if (v.forceUntil > m_time) {
                pb = 1e9f;
            }
            // Beidseitig zugeparkt und jeder wartet auf den anderen: wer es kürzer hat, setzt zurück
            if (pb < 3.0f && m_passWho != 0 && v.stuck > 12.0f && v.holdFor == 0 && v.passAsk <= m_time) {
                Vehicle* w = nullptr; // der nächste Entgegenkommende, der ebenfalls feststeckt
                float nearest = 45.0f;
                for (Vehicle& o : m_vehicles) {
                    const glm::vec2 d = vehicleBox(o).c - vehicleBox(v).c;
                    if (o.id != v.id && !o.tram && !o.siren && o.man.empty() && !o.settled && o.stuck > 4.0f && o.traveled > 0.5f &&
                        glm::dot(vehicleBox(v).f, vehicleBox(o).f) < -0.3f && glm::dot(d, vehicleBox(v).f) > 0.0f && glm::length(d) < nearest) {
                        nearest = glm::length(d);
                        w = &o;
                    }
                }
                if (w != nullptr && w->holdFor == 0) {
                    const float his = yieldDistance(*w, v);
                    const float own = yieldDistance(v, *w);
                    const bool me = own > 0.0f && (his < 0.0f || own < his);
                    Vehicle& y = me ? v : *w;
                    const Vehicle& other = me ? *w : v;
                    v.passAsk = m_time + 15.0f;
                    if (me || his > 0.0f) {
                        const float back = me ? own : his;
                        y.holdFor = other.id;
                        y.holdTime = 0.0f;
                        y.holdMax = 40.0f + back / 1.5f;
                        y.reverseLeft = back;
                        y.guardWait = 0.0f;
                        steerNote(y, "macht Gegenverkehr Platz");
                    }
                }
            }
            // Ausweichen um Abgestellte sanft einblenden; wer am Start auf Gegenverkehr wartet, bleibt gerade
            if (!(v.traveled < 0.5f && v.waitPass && v.v < 0.3f) && v.avoidK < 1.0f) {
                const float nk = std::min(1.0f, v.avoidK + dt * 1.2f);
                if (!wouldHit(static_cast<int>(i), 0.0f, v.passLat, v.pull, nk)) {
                    v.avoidK = nk;
                }
            }
            v.waitPass = pb < 3.0f || (sirenWaits && v.v < 0.5f);
            // Blaulicht schert sanft aus (oder wieder ein); beim Warten bleibt es in der Spur
            const float target = sirenPassTarget(v);
            const float np = v.passLat + std::clamp(target - v.passLat, -2.0f * dt, 2.0f * dt);
            if (np == v.passLat || !wouldHit(static_cast<int>(i), 0.0f, np, v.pull)) {
                v.passLat = np; // nicht seitlich in jemanden hineinscheren
            }
            if (pb < physGap) {
                physGap = pb;
                gap = pb + kJamGap;
                leadV = 0.0f;
            }
        }
        const float v0 = std::max(vLimit, 0.1f);
        float acc = v.accel * (1.0f - std::pow(std::min(v.v / v0, 2.0f), 4.0f));
        if (gap < 1e8f) {
            const float sStar = kJamGap + std::max(0.0f, v.v * kHeadway + v.v * (v.v - leadV) /
                                                                       (2.0f * std::sqrt(v.accel * v.decel)));
            const float r = sStar / std::max(gap, 0.05f);
            acc -= v.accel * r * r;
        }
        v.acc = std::clamp(acc, -9.0f, v.accel);
        const float newV = std::max(0.0f, v.v + v.acc * dt);
        float ds = newV * dt;
        if (physGap < 1e8f) {
            ds = std::min(ds, std::max(0.0f, physGap - 0.1f));
        }
        v.v = ds < newV * dt ? ds / std::max(dt, 1e-4f) : newV;
        if (!v.man.empty()) {
            if (v.manWait > 0.0f) { // Blinker, Gangwechsel: steht und dreht nur die Räder
                v.manWait -= dt;
                const float target = manPose(v, v.manU).steer;
                const float step = vehicleAxles(v.model).steerRate * dt;
                v.pose.steer += std::clamp(target - v.pose.steer, -step, step);
                ds = 0.0f;
                v.v = 0.0f;
            } else if (manReverse) { // rückwärts: der Verkehr voraus zählt nicht
                const float was = v.acc < 0.0f ? 0.0f : v.v;
                v.v = std::min(std::max(was, 0.0f) + 0.9f * dt, vLimit);
                v.acc = 0.0f;
                ds = v.v * dt;
            }
            ds = std::min(ds, manStop);
        } else if (v.settled || (atCurb && !v.outDone)) {
            ds = 0.0f;
            v.v = 0.0f;
        }
        g_watchStage = 125;
        // Engstelle: für einen Entgegenkommenden zurücksetzen und warten, bis er vorbei ist
        if (v.holdFor != 0) {
            const Vehicle* other = nullptr;
            for (const Vehicle& w : m_vehicles) {
                if (w.id == v.holdFor) {
                    other = &w;
                    break;
                }
            }
            v.holdTime += dt;
            bool release = other == nullptr || v.holdTime > v.holdMax;
            if (!release) {
                const Box mb = vehicleBox(v);
                const Box ob = vehicleBox(*other);
                const glm::vec2 d = ob.c - mb.c;
                // vorbei: der andere ist hinter mir oder weit weg
                release = glm::dot(d, mb.f) < -(mb.hl + ob.hl) || (v.holdMax <= 25.0f && glm::length(d) > mb.hl + ob.hl + 14.0f);
            }
            if (release) {
                v.holdFor = 0;
                v.holdTime = 0.0f;
                v.holdMax = 25.0f;
                v.reverseLeft = 0.0f;
            } else {
                ds = 0.0f;
                v.v = 0.0f;
                if (v.reverseLeft > 0.0f) {
                    const float back = std::min(v.reverseLeft, 1.5f * dt);
                    const float minS = v.ri == 0 ? v.length : 0.3f; // nicht rückwärts in die Kreuzung
                    uint32_t behind = 0;
                    if (v.s - back > minS && wouldHit(static_cast<int>(i), -back, v.passLat, v.pull, -1.0f, &behind)) {
                        askBack(behind); // Hintermann rückt mit zurück (bis dahin hier warten)
                    } else if (v.s - back > minS) {
                        if (!v.tram) {
                            v.pose = nextPose(v, -back, dt);
                        }
                        v.s -= back;
                        v.reverseLeft -= back;
                    } else {
                        v.reverseLeft = 0.0f;
                    }
                }
            }
        }
        // Festgefahren (Bogen zu knapp): ein Stück zurück und mit mehr Anlauf noch einmal
        v.backOffCool = std::max(0.0f, v.backOffCool - dt);
        if (!v.tram && physGap < -0.2f && v.waitFor != 0 && v.stuck > 10.0f && v.man.empty() && v.backOffCool <= 0.0f && !atCurb &&
            !v.settled) { // stehe schon neben einem, der heraus will: zurück, damit er kann
            v.backOff = 4.5f;
            v.backOffTime = 0.0f;
            v.backOffCool = 20.0f;
        }
        if (v.backOff > 0.0f) {
            const float back = std::min(v.backOff, 1.2f * dt);
            const float minS = v.ri == 0 ? v.length : 0.3f;
            uint32_t behind = 0;
            ds = 0.0f;
            v.v = 0.0f;
            v.backOffTime += dt;
            if (!v.man.empty() || v.s - back <= minS || v.backOffTime > 12.0f) {
                v.backOff = 0.0f;
            } else if (!wouldHit(static_cast<int>(i), -back, v.passLat, v.pull, -1.0f, &behind)) {
                v.pose = nextPose(v, -back, dt);
                v.s -= back;
                v.backOff -= back;
            } else { // der Hintermann steht dicht auf: er setzt auch ein Stück zurück
                if (!askBack(behind)) {
                    v.backOff = 0.0f;
                }
            }
        }
        // Letzte Sicherung: nicht in ein anderes Fahrzeug hineinfahren. Gegen Verklemmen nach 8 s Blockade doch –
        // aber nur, wo es keiner sieht (sichtbar erst nach 45 s als Notausgang, wenn sich nichts mehr auflöst)
        uint32_t hitId = 0;
        if (ds > 0.0f && (v.guardWait < 8.0f || (v.unseen < 1.0f && v.guardWait < 45.0f)) &&
            wouldHit(static_cast<int>(i), ds, v.passLat, v.pull, -1.0f, &hitId) &&
            (v.forceUntil <= m_time ||
             std::any_of(m_parked.begin(), m_parked.end(), [&](const Parked& q) { return q.id == hitId; }))) {
            ds = 0.0f;
            v.v = 0.0f;
            v.guardWait = std::min(v.guardWait + dt, 60.0f);
            v.waitFor = hitId;
            const bool byParked = std::any_of(m_parked.begin(), m_parked.end(), [&](const Parked& q) { return q.id == hitId; });
            const float patience = v.manKind == ManKind::PullOut && !byParked ? 25.0f : 6.0f; // vor fahrenden Wagen länger warten
            if (byParked && v.manKind == ManKind::PullOut && v.guardWait > 1.0f && v.guardWait - dt <= 1.0f) {
                std::vector<ManPoint> again; // inzwischen steht dort einer: von hier aus neu planen
                if (planPullOut(v, again)) {
                    startMan(v, std::move(again), ManKind::PullOut, 0.3f);
                }
            }
            if (!v.tram && v.guardWait > patience && !v.man.empty() && v.manKind != ManKind::Turn) {
                // Zug verstellt: abbrechen, normal weiterfahren (Einparken: woanders)
                const bool in = v.manKind == ManKind::PullIn;
                ++m_steer.aborted;
                steerNote(v, "abgebrochen");
                v.man.clear();
                v.manKind = ManKind::None;
                v.manU = 0.0f;
                v.outDone = true;
                v.guardWait = 0.0f;
                if (in) {
                    v.parkPlan = 0;
                    if (!newDestination(v)) {
                        v.parkPlan = 3;
                    }
                }
            } else if (!v.tram && v.man.empty() && v.guardWait > 3.0f && v.backOffCool <= 0.0f && v.holdFor == 0) {
                bool moving = false;
                for (const Vehicle& w : m_vehicles) {
                    moving |= w.id == hitId && (w.v > 0.3f || w.backOff > 0.0f);
                }
                std::vector<ManPoint> out;
                if (!moving && byParked && !m_segs[static_cast<size_t>(v.route[v.ri])].connector && planPullOut(v, out)) {
                    startMan(v, std::move(out), ManKind::PullOut, 0.2f); // sauber herausrangieren
                    v.guardWait = 0.0f;
                    v.backOffCool = 15.0f;
                } else if (!moving) {
                    ++m_steer.backOff;
                    steerNote(v, "festgefahren");
                    v.backOffTime = 0.0f;
                    v.backOff = std::min(3.5f + 2.0f * static_cast<float>(v.backOffs), 9.5f);
                    if (++v.backOffs > 1 && v.mission == 0 && v.lineStops.empty()) {
                        newDestination(v); // hier komme ich nicht hin
                    }
                    v.backOffCool = 15.0f;
                }
            }
            // Zwei stehen sich gegenüber und keiner kommt vorbei: einer setzt zurück (wer weiter auf der
            // Gegenspur steht; sonst der normale Wagen vor dem Einsatzwagen; sonst der jüngere)
            if (v.guardWait > 2.0f && v.holdFor == 0 && hitId != 0 && v.man.empty()) {
                for (const Vehicle& w : m_vehicles) {
                    if (w.id != hitId || w.v > 0.3f || w.holdFor == v.id) {
                        continue;
                    }
                    if (glm::dot(vehicleBox(v).f, vehicleBox(w).f) > -0.3f) {
                        break; // nicht entgegenkommend
                    }
                    const float myOut = -actualLat(v, 0.3f);
                    const float hisOut = -actualLat(w, 0.3f);
                    bool yield;
                    if (std::abs(myOut - hisOut) > 0.4f) {
                        yield = myOut > hisOut;
                    } else if ((v.mission != 0) != (w.mission != 0)) {
                        yield = v.mission == 0;
                    } else {
                        yield = v.id > w.id;
                    }
                    // Kann einer weit genug zurück, der andere aber nicht: danach entscheiden
                    const float own = yieldDistance(v, w);
                    const float his = yieldDistance(w, v);
                    if (own > 0.0f || his > 0.0f) {
                        yield = own > 0.0f && (his < 0.0f || own < his || (own == his && yield));
                    }
                    if (yield) {
                        v.holdFor = w.id;
                        v.holdTime = 0.0f;
                        v.reverseLeft = own > 0.0f ? own : 8.0f;
                        v.holdMax = own > 0.0f ? 40.0f + own / 1.5f : 25.0f;
                        std::fprintf(stderr, "[Zuruecksetzen] #%u fuer #%u\n", v.id, w.id);
                        v.guardWait = 0.0f;
                    }
                    break;
                }
            }
            // Einsatzwagen kurz vor dem Ziel: gleich hier halten statt sich hineinzuschieben
            if (v.mission != 0 && v.ri + 1 == v.route.size() && v.route[v.ri] == v.destLane &&
                v.destS - v.s < 20.0f && v.guardWait > 0.5f && v.man.empty() &&
                actualLat(v, 0.3f) > -0.8f && actualLat(v, v.length - 0.3f) > -0.8f) { // nicht mitten beim Überholen (Gegenspur)
                if (!v.tram || lateralOffset(v, 0.0f) < 0.3f) {
                    v.inLane = true;
                }
                v.destS = v.s;
                v.guardWait = 0.0f;
            }
        } else {
            v.guardWait = std::max(0.0f, v.guardWait - dt);
        }
        g_watchStage = 130;
        // 2) Bewegen
        v.shiftGone += ds;
        if (!v.man.empty()) {
            v.traveled += manReverse && v.manKind == ManKind::PullOut ? 0.0f : ds;
            if (ds > 0.0f) {
                advanceMan(v, ds);
            }
        } else {
            if (!v.tram && ds > 0.0f) {
                v.pose = nextPose(v, ds, dt);
            }
            v.s += ds;
            v.traveled += ds;
        }
        while (v.ri + 1 < v.route.size() && v.s > m_segs[static_cast<size_t>(v.route[v.ri])].length) {
            const int next = v.route[v.ri + 1];
            if (m_segs[static_cast<size_t>(next)].connector && !isGranted(v, next)) {
                v.s = m_segs[static_cast<size_t>(v.route[v.ri])].length;
                v.v = 0.0f;
                break;
            }
            v.s -= m_segs[static_cast<size_t>(v.route[v.ri])].length;
            ++v.ri;
            v.lineStop = 0.0f;
            v.arrival = -1.0f;
            v.ghostLane = -1;
            v.changeWait = 0.0f;
            v.backOffs = 0;
        }
        // Ankunft: am Bordstein halten, kurz stehen, dann abstellen (bleibt sichtbar stehen)
        // Straßenfahrzeuge: am Bordstein erst fertig, wenn der letzte Zug beendet ist
        const bool atDest = v.tram || v.inLane || v.parkPlan == 3 ? v.s >= v.destS - 0.4f
                                                                    : v.settled || (v.route.back() != v.destLane && v.mission != 0 &&
                                                                                    v.s >= v.destS - 0.4f);
        if (v.ri + 1 == v.route.size() && atDest) {
            v.s = std::min(v.s, v.destS);
            if (v.v < 0.4f && !v.lineStops.empty()) {
                // Linienbus an der Haltestelle: Türen auf, Fahrgäste, dann weiter zur nächsten
                if (v.dwell == 0.0f) {
                    m_stopEvents.push_back({v.id, v.line, v.nextStop});
                    if (g_steerLog) {
                        std::fprintf(stderr, "[Halt] t=%.0f Halt #%u Haltestelle %d%s\n", m_time, v.id, v.nextStop, v.inLane ? " auf der Fahrbahn" : "");
                    }
                }
                v.dwell += dt;
                if (v.dwell > 9.0f) {
                    const int lane = v.route[v.ri];
                    const int was = v.nextStop;
                    const bool wasInLane = v.inLane;
                    const float wasTraveled = v.traveled;
                    const int wasStart = v.startLane;
                    v.nextStop = (v.nextStop + 1) % static_cast<int>(v.lineStops.size());
                    if (routeToStop(v, lane, v.s)) {
                        v.startLane = lane;
                        v.startInLane = wasInLane;
                        v.traveled = 0.0f;
                    } else { // kein Weg: in ein paar Sekunden noch einmal (feststeckend -> verschwindet)
                        v.nextStop = was;
                        v.traveled = wasTraveled;
                        v.startLane = wasStart;
                        v.dwell = 5.0f;
                    }
                }
            } else if (v.v < 0.4f) {
                v.parked += dt;
                if (v.parked > 1.0f && !v.done) {
                    if (v.mission != 2) {
                        park(v); // Heimfahrt: fährt in die Halle (verschwindet)
                    }
                    v.done = true;
                }
            }
        }
        g_watchStage = 140;
        // Freigaben zurückgeben, sobald das Heck den Verbinder verlassen hat
        for (auto it = v.granted.begin(); it != v.granted.end();) {
            size_t kc = v.route.size();
            for (size_t k = 0; k < v.route.size(); ++k) {
                if (v.route[k] == *it) {
                    kc = k;
                    break;
                }
            }
            bool release = kc >= v.route.size();
            if (!release && kc < v.ri) {
                float past = v.s;
                for (size_t k = kc + 1; k < v.ri; ++k) {
                    past += m_segs[static_cast<size_t>(v.route[k])].length;
                }
                release = past >= v.length;
            }
            if (release) {
                auto& claims = m_segs[static_cast<size_t>(*it)].claims;
                claims.erase(std::remove(claims.begin(), claims.end(), v.id), claims.end());
                it = v.granted.erase(it);
            } else {
                ++it;
            }
        }
        // Schutz gegen ewiges Feststecken: nach anderthalb Minuten Stillstand verschwinden – aber nur,
        // wenn es gerade niemand sieht (an einer Ampel mit langen Phasen kann man schon eine Weile stehen)
        v.stuck = v.v < 0.05f || ds < 0.05f * dt ? v.stuck + dt : 0.0f;
        if (v.stuck > 90.0f) {
            v.vanish = true;
        }
    }

    // 3) Abgestellte und unbemerkt verschwundene entfernen
    for (size_t i = 0; i < m_vehicles.size();) {
        if (m_vehicles[i].done || (m_vehicles[i].vanish && m_vehicles[i].unseen > kVanishAfter)) {
            for (int c : m_vehicles[i].granted) {
                auto& claims = m_segs[static_cast<size_t>(c)].claims;
                claims.erase(std::remove(claims.begin(), claims.end(), m_vehicles[i].id), claims.end());
            }
            m_vehicles[i] = std::move(m_vehicles.back());
            m_vehicles.pop_back();
        } else {
            ++i;
        }
    }
    // Einträge passend zum neuen Stand (Indizes verschieben sich beim Entfernen; Abfragen nach step() lesen sie)
    if (!m_entries.empty()) {
        buildEntries();
    }
}

void Traffic::setWalker(std::optional<glm::vec2> p) {
    m_walker = p;
    m_walkerOn.clear();
    if (!p) {
        return;
    }
    // Spuren (auch Verbinder in Kreuzungen), deren Fahrzeuge den Spieler streifen würden
    constexpr float kReach = 1.75f; // halbe Fahrzeugbreite + Spieler + Abstand
    for (size_t i = 0; i < m_segs.size(); ++i) {
        const Seg& S = m_segs[i];
        if (S.pts.size() < 2 || S.length <= 0.0f) {
            continue;
        }
        // grobe Vorprüfung: Abstand zu den Endpunkten höchstens Länge + Reichweite
        if (glm::distance(S.pts.front(), *p) > S.length + kReach && glm::distance(S.pts.back(), *p) > S.length + kReach) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(S.pts, *p);
        if (cp.distance <= kReach) {
            m_walkerOn.push_back({static_cast<int>(i), cp.arcLength, 0.0f, 0.0f});
        }
    }
}

void Traffic::setPlayerCar(std::optional<Box> box, float speed) { // nach setWalker aufrufen
    m_playerBox = box;
    if (!box) {
        return;
    }
    const Box& b = *box;
    const glm::vec2 r = rightOf(b.f);
    const glm::vec2 vel = b.f * speed;
    for (size_t i = 0; i < m_segs.size(); ++i) {
        const Seg& S = m_segs[i];
        if (S.pts.size() < 2 || S.length <= 0.0f) {
            continue;
        }
        const float far = S.length + b.hl + 2.5f;
        if (glm::distance(S.pts.front(), b.c) > far && glm::distance(S.pts.back(), b.c) > far) {
            continue;
        }
        for (float z = -1.0f; z <= 1.01f; z += 0.25f) {
            for (float x = -1.0f; x <= 1.01f; x += 1.0f) {
                const ClosestPoint cp = closestPointOnPolyline(S.pts, b.c + b.f * (z * b.hl) + r * (x * b.hw));
                if (cp.distance > 1.6f) {
                    continue;
                }
                glm::vec2 t(0.0f);
                pointOn(S, cp.arcLength, &t);
                t = glm::length(t) > 1e-3f ? glm::normalize(t) : b.f;
                m_walkerOn.push_back({static_cast<int>(i), cp.arcLength, cp.distance, std::max(0.0f, glm::dot(vel, t))});
            }
        }
    }
}

void Traffic::update(float dt, float hour) {
    m_noParkT -= dt;
    if (m_noParkT <= 0.0f) {
        m_noParkT = 3.0f;
        updateNoPark();
    }
    updateJam(dt);
    if (m_barrierSegsFor != m_segs.size()) {
        buildBarrierStops();
    }
    if (m_roads && (m_roads->utilityVersion() != m_tramFor || m_segs.size() != m_tramSegs)) {
        refreshTramTracks();
    }
    if (m_districts && (m_districts->version() != m_districtsFor || m_segs.size() != m_districtSegs)) {
        applyDistrictRules();
    }
    if (m_segs.empty()) {
        return;
    }
    m_hour = hour;
    dt = std::min(dt, 0.1f);
    updateVisibility(dt);
    const int steps = std::max(1, static_cast<int>(std::ceil(dt / 0.04f)));
    const float sub = dt / static_cast<float>(steps);
    for (int k = 0; k < steps; ++k) {
        m_time += sub;
        g_watchStage = 200; // Ampeln
        updateSignals(sub);
        g_watchStage = 210; // Nachschub
        for (size_t pk = 0; pk < m_parked.size(); ++pk) { // Einsatzwagen, die auf freien Platz zum Ausparken warten
            if (m_parked[pk].homePending && departMission(pk, m_parked[pk].homeTo, m_parked[pk].homeSiren) == 0) {
                m_parked[pk].homePending = false; // kein Weg mehr: verschwindet, sobald es keiner sieht
                m_parked[pk].mission = false;
            }
        }
        m_spawnTimer += sub;
        if (m_spawnTimer > 0.3f) {
            m_spawnTimer = 0.0f;
            tryDepart(true); // eingestiegene Fahrer warten nicht auf freie Plätze im Verkehr
            if (static_cast<int>(m_vehicles.size()) < targetCount(m_hour)) {
                buildEntries();
                // lieber ein abgestelltes Fahrzeug wieder losfahren lassen, sonst ein neues außer Sicht
                // viele Startplätze scheiden aus (im Blickfeld, belegt), daher mehrere Versuche
                if (!(rndf() < 0.6f && tryDepart())) {
                    for (int attempt = 0; attempt < 8 && !trySpawn(); ++attempt) {
                    }
                }
            }
        }
        step(sub);
    }
}

void Traffic::prefill(int steps) {
    for (int k = 0; k < steps; ++k) {
        update(0.1f, m_hour);
    }
}

// ===========================================================================
// Kreuzungs-Editor
// ===========================================================================

std::vector<JunctionArrow> Traffic::arrows(uint32_t node, int phase) const {
    std::vector<JunctionArrow> out;
    const auto it = m_nodeConnectors.find(node);
    if (it == m_nodeConnectors.end()) {
        return out;
    }
    // Farbe je ankommender Spur: feste Reihenfolge nach Winkel und Spur
    const auto handleList = handles(node);
    const auto& phaseList = phases(node);
    for (int ci : it->second) {
        const Seg& C = m_segs[static_cast<size_t>(ci)];
        const Seg& L = m_segs[static_cast<size_t>(C.from)];
        const Seg& M = m_segs[static_cast<size_t>(C.to)];
        JunctionArrow a;
        // Stück der ankommenden Spur, der Weg durch die Kreuzung, ein Stück der abgehenden Spur
        const float tail = std::min(5.0f, L.length * 0.4f);
        const float head = std::min(3.0f, M.length * 0.4f);
        a.path = trimStart(L.pts, L.length - tail);
        a.path.insert(a.path.end(), C.pts.begin() + 1, C.pts.end());
        const Polyline inM = trimEnd(M.pts, std::max(0.0f, M.length - head));
        a.path.insert(a.path.end(), inM.begin() + 1, inM.end());
        a.height = C.heights.empty() ? 0.0f : C.heights.front();
        a.tail = tail;
        a.head = head;
        a.movement = C.movement;
        a.turn = C.turn;
        a.enabled = C.enabled;
        a.custom = C.custom;
        for (const LaneHandle& h : handleList) {
            if (h.incoming && h.edge == C.movement.fromEdge && h.lane == C.movement.fromLane) {
                a.approach = h.approach;
            }
        }
        if (phase >= 0 && phase < static_cast<int>(phaseList.size())) {
            a.green = containsMovement(phaseList[static_cast<size_t>(phase)].green, C.movement);
        }
        out.push_back(std::move(a));
    }
    return out;
}

std::vector<LaneHandle> Traffic::handles(uint32_t node) const {
    std::vector<LaneHandle> out;
    const auto armList = arms(node);
    int approach = 0;
    for (const auto& [edge, dir] : armList) {
        (void)dir;
        for (bool incoming : {true, false}) {
            // ankommend: Spur endet am Knoten
            for (const auto& G : m_groups) {
                const Seg& first = m_segs[static_cast<size_t>(G.front())];
                if (first.edge != edge || (incoming ? first.endNode : first.startNode) != node) {
                    continue;
                }
                for (int li : G) {
                    const Seg& L = m_segs[static_cast<size_t>(li)];
                    LaneHandle h;
                    h.position = incoming ? L.pts.back() : L.pts.front();
                    h.height = incoming ? L.heights.back() : L.heights.front();
                    h.edge = edge;
                    h.lane = L.laneIndex;
                    h.incoming = incoming;
                    h.approach = incoming ? approach++ : -1;
                    out.push_back(h);
                }
            }
        }
    }
    return out;
}

bool Traffic::toggleMovement(uint32_t node, const Movement& m) {
    const auto it = m_nodeConnectors.find(node);
    if (it == m_nodeConnectors.end()) {
        return false;
    }
    for (int ci : it->second) {
        const Seg& C = m_segs[static_cast<size_t>(ci)];
        if (!(C.movement == m)) {
            continue;
        }
        JunctionSettings& s = m_junctions[node];
        if (C.custom) {
            s.added.erase(std::remove(s.added.begin(), s.added.end(), m), s.added.end());
        } else if (C.enabled) {
            s.forbidden.push_back(m);
        } else {
            s.forbidden.erase(std::remove(s.forbidden.begin(), s.forbidden.end(), m), s.forbidden.end());
        }
        applyJunction(node);
        return true;
    }
    return false;
}

bool Traffic::addMovement(uint32_t node, const Movement& m) {
    const auto it = m_nodeConnectors.find(node);
    if (it != m_nodeConnectors.end()) {
        for (int ci : it->second) {
            const Seg& C = m_segs[static_cast<size_t>(ci)];
            if (C.movement == m) {
                if (C.enabled) {
                    return false;
                }
                return toggleMovement(node, m); // gesperrten Standard-Weg wieder freigeben
            }
        }
    }
    if (m.fromEdge == m.toEdge) {
        return false; // an Kreuzungen nicht wenden
    }
    // Gibt es beide Spuren an diesem Knoten?
    bool fromOk = false;
    bool toOk = false;
    for (const LaneHandle& h : handles(node)) {
        if (h.incoming && h.edge == m.fromEdge && h.lane == m.fromLane) fromOk = true;
        if (!h.incoming && h.edge == m.toEdge && h.lane == m.toLane) toOk = true;
    }
    if (!fromOk || !toOk) {
        return false;
    }
    JunctionSettings& s = m_junctions[node];
    s.added.push_back(m);
    applyJunction(node);
    return true;
}

bool Traffic::togglePhaseMovement(uint32_t node, int phase, const Movement& m) {
    std::vector<SignalPhase>& list = editPhases(node);
    if (phase < 0 || phase >= static_cast<int>(list.size())) {
        return false;
    }
    auto& green = list[static_cast<size_t>(phase)].green;
    const auto it = std::find(green.begin(), green.end(), m);
    if (it != green.end()) {
        green.erase(it);
    } else {
        green.push_back(m);
    }
    return true;
}

void Traffic::resetMovements(uint32_t node) {
    JunctionSettings& s = m_junctions[node];
    s.forbidden.clear();
    s.added.clear();
    applyJunction(node);
}

// ===========================================================================
// Schilder, Ampeln, Fahrbahnpfeile
// ===========================================================================

void Traffic::buildProps() {
    m_props.clear();
    ++m_propsVersion;
    if (!m_roads) {
        return;
    }
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    for (const auto& [node, conns] : m_nodeConnectors) {
        if (!isJunction(node)) {
            continue;
        }
        const JunctionSettings& settings = junction(node);
        // ankommende Gruppen an diesem Knoten
        for (size_t g = 0; g < m_groups.size(); ++g) {
            const auto& G = m_groups[g];
            const Seg& outer = m_segs[static_cast<size_t>(G.back())];
            if (outer.endNode != node || outer.pts.size() < 2) {
                continue;
            }
            const RoadNetwork::Edge* e = m_roads->edge(outer.edge);
            if (!e) {
                continue;
            }
            const glm::vec2 end = outer.pts.back();
            const glm::vec2 d = glm::normalize(outer.pts.back() - outer.pts[outer.pts.size() - 2]);
            const glm::vec2 r = rightOf(d);
            const float curb = e->width * 0.5f - outer.offset; // von der äußeren Spur bis zum Bordstein
            const glm::vec2 side = end + r * (curb + 0.75f);  // auf dem Gehweg
            const float h = outer.heights.back() - RoadNetwork::kRoadHeight;
            auto place = [&](PropKind kind, glm::vec2 p, float y, int lane = -1) {
                TrafficProp prop;
                prop.kind = kind;
                prop.transform = frameAt(glm::vec3(p.x, y, p.y), -d);
                prop.node = node;
                prop.lane = lane;
                m_props.push_back(prop);
            };
            float back = 0.6f; // Schilder stehen hintereinander vor der Kreuzung
            switch (settings.rule) {
            case JunctionRule::TrafficLight: {
                const glm::vec2 pole = side - d * 0.4f;
                const int lanes = static_cast<int>(G.size());
                if (lanes <= 1) {
                    TrafficProp p;
                    p.kind = PropKind::LightPole;
                    p.transform = frameAt(glm::vec3(pole.x, h, pole.y), -d) *
                                  glm::mat4(glm::vec4(1, 0, 0, 0), glm::vec4(0, 3.3f, 0, 0), glm::vec4(0, 0, 1, 0),
                                            glm::vec4(0, 0, 0, 1));
                    p.node = node;
                    m_props.push_back(p);
                    place(PropKind::LightHead, pole - r * 0.0f + (-d) * 0.18f, h + 2.75f, G.back());
                } else {
                    // hoher Mast mit Ausleger über die Fahrstreifen, je Spur ein Signalgeber
                    const float armY = h + 5.6f;
                    TrafficProp p;
                    p.kind = PropKind::LightPole;
                    p.transform = frameAt(glm::vec3(pole.x, h, pole.y), -d) *
                                  glm::mat4(glm::vec4(1, 0, 0, 0), glm::vec4(0, 5.75f, 0, 0), glm::vec4(0, 0, 1, 0),
                                            glm::vec4(0, 0, 0, 1));
                    p.node = node;
                    m_props.push_back(p);
                    const Seg& inner = m_segs[static_cast<size_t>(G.front())];
                    const glm::vec2 innerEnd = inner.pts.back();
                    const float armLen = glm::dot(pole - innerEnd, r) + 0.6f;
                    // Ausleger: lokale x-Achse zeigt über die Straße (nach links aus Sicht des Fahrers)
                    TrafficProp arm;
                    arm.kind = PropKind::LightArm;
                    const glm::vec3 ax = glm::vec3(-r.x, 0.0f, -r.y) * armLen;
                    const glm::vec3 az(-d.x, 0.0f, -d.y);
                    arm.transform = glm::mat4(glm::vec4(ax, 0.0f), glm::vec4(up, 0.0f), glm::vec4(az, 0.0f),
                                              glm::vec4(pole.x, armY, pole.y, 1.0f));
                    arm.node = node;
                    m_props.push_back(arm);
                    for (int li : G) {
                        const Seg& L = m_segs[static_cast<size_t>(li)];
                        const glm::vec2 over = pole + (-r) * glm::dot(pole - L.pts.back(), r);
                        place(PropKind::LightHead, over, armY - 0.62f, li);
                    }
                    // zusätzlich ein Signalgeber am Mast (für die äußere Spur)
                    place(PropKind::LightHead, pole + (-d) * 0.18f, h + 2.75f, G.back());
                }
                back = 1.8f;
                break;
            }
            case JunctionRule::PriorityRoad: {
                const bool main = isPriority(node, outer.edge);
                place(main ? PropKind::SignPriority : settings.stopSigns ? PropKind::SignStop : PropKind::SignYield,
                      side - d * back, h);
                back += 1.6f;
                break;
            }
            case JunctionRule::AllWayStop:
                place(PropKind::SignStop, side - d * back, h);
                back += 1.6f;
                break;
            case JunctionRule::RightBeforeLeft:
                break;
            }
            // Abbiegeverbote: Richtung, die es normalerweise gäbe, ist ganz gesperrt
            bool hasDefault[3] = {false, false, false}; // geradeaus, rechts, links
            bool hasEnabled[3] = {false, false, false};
            for (int ci : conns) {
                const Seg& C = m_segs[static_cast<size_t>(ci)];
                if (C.movement.fromEdge != outer.edge || m_segs[static_cast<size_t>(C.from)].group != static_cast<int>(g)) {
                    continue;
                }
                const int t = C.turn == TurnKind::Straight ? 0 : C.turn == TurnKind::Right ? 1 : C.turn == TurnKind::Left ? 2 : -1;
                if (t < 0) {
                    continue;
                }
                if (!C.custom) {
                    hasDefault[t] = true;
                }
                if (C.enabled) {
                    hasEnabled[t] = true;
                }
            }
            const PropKind noSign[3] = {PropKind::SignNoStraight, PropKind::SignNoRight, PropKind::SignNoLeft};
            for (int t = 0; t < 3; ++t) {
                if (hasDefault[t] && !hasEnabled[t]) {
                    place(noSign[t], side - d * back, h);
                    back += 1.4f;
                }
            }
        }
    }
}

std::vector<SignalLamp> Traffic::signalLamps() const {
    std::vector<SignalLamp> out;
    for (const TrafficProp& p : m_props) {
        if (p.kind != PropKind::LightHead || p.lane < 0 || p.lane >= static_cast<int>(m_segs.size())) {
            continue;
        }
        const int st = laneSignal(p.lane);
        if (st < 0) {
            continue;
        }
        // Lampen: oben Rot, Mitte Gelb, unten Grün; Lichtseite +Z
        const float y = st == 2 ? 0.3f : st == 1 ? 0.0f : -0.3f;
        const glm::vec3 color = st == 2   ? glm::vec3(1.0f, 0.08f, 0.04f)
                                : st == 1 ? glm::vec3(1.0f, 0.62f, 0.05f)
                                          : glm::vec3(0.15f, 1.0f, 0.45f);
        out.push_back({glm::vec3(p.transform * glm::vec4(0.0f, y, 0.16f, 1.0f)), color});
    }
    return out;
}

void Traffic::buildMarkings() {
    m_markings = {};
    const glm::vec3 white(0.95f, 0.93f, 0.86f);
    for (size_t li = 0; li < m_segs.size(); ++li) {
        const Seg& L = m_segs[li];
        if (L.connector || !isJunction(L.endNode) || L.length < 14.0f) {
            continue;
        }
        bool turns[3] = {false, false, false}; // links, geradeaus, rechts
        for (int ci : L.out) {
            const Seg& C = m_segs[static_cast<size_t>(ci)];
            if (C.turn == TurnKind::Left || C.turn == TurnKind::UTurn) turns[0] = true;
            if (C.turn == TurnKind::Straight) turns[1] = true;
            if (C.turn == TurnKind::Right) turns[2] = true;
        }
        if (!turns[0] && !turns[1] && !turns[2]) {
            continue;
        }
        const float s0 = L.length - 9.0f; // Pfeil beginnt hier und zeigt zur Kreuzung
        // Punkt im Pfeil-Rahmen (u entlang der Spur, w nach rechts) in die Welt
        auto toWorld = [&](float u, float w) {
            glm::vec2 t;
            const glm::vec3 p = pointOn(L, s0 + u, &t);
            const glm::vec2 q = glm::vec2(p.x, p.z) + rightOf(t) * w;
            return glm::vec3(q.x, p.y + 0.012f, q.y);
        };
        auto tri = [&](glm::vec2 a, glm::vec2 b, glm::vec2 c) {
            const uint32_t base = static_cast<uint32_t>(m_markings.vertices.size());
            for (glm::vec2 q : {a, b, c}) {
                m_markings.vertices.push_back({toWorld(q.x, q.y), glm::vec3(0, 1, 0), white, 0.0f});
            }
            // Dreiecke beidseitig, damit die Wickelung egal ist
            m_markings.indices.insert(m_markings.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 1});
        };
        auto quad = [&](glm::vec2 a, glm::vec2 b, float width) {
            const glm::vec2 d = glm::normalize(b - a);
            const glm::vec2 n(-d.y * width * 0.5f, d.x * width * 0.5f);
            tri(a - n, b - n, b + n);
            tri(a - n, b + n, a + n);
        };
        auto headAt = [&](glm::vec2 tip, glm::vec2 dir) {
            dir = glm::normalize(dir);
            const glm::vec2 n(-dir.y, dir.x);
            tri(tip, tip - dir * 1.1f + n * 0.42f, tip - dir * 1.1f - n * 0.42f);
        };
        const float shaft = 0.2f;
        const float lat = 0.0f;
        quad({0.0f, lat}, {turns[1] ? 3.0f : 1.8f, lat}, shaft);
        if (turns[1]) {
            headAt({4.1f, lat}, {1.0f, 0.0f});
        }
        if (turns[0]) {
            const glm::vec2 a(1.6f, lat);
            const glm::vec2 b(2.6f, lat - 0.75f);
            quad(a - glm::vec2(0.1f, 0.0f), b, shaft);
            headAt(b + glm::normalize(b - a) * 1.0f, b - a);
        }
        if (turns[2]) {
            const glm::vec2 a(1.6f, lat);
            const glm::vec2 b(2.6f, lat + 0.75f);
            quad(a - glm::vec2(0.1f, 0.0f), b, shaft);
            headAt(b + glm::normalize(b - a) * 1.0f, b - a);
        }
    }

    // ---- Einbahnstraßen: Pfeile auf jeder Spur, Schilder an Einfahrt und Ausfahrt ----------------
    if (!m_roads) {
        return;
    }
    for (size_t li = 0; li < m_segs.size(); ++li) {
        const Seg& L = m_segs[li];
        const RoadNetwork::Edge* e = L.connector ? nullptr : m_roads->edge(L.edge);
        if (!e || !e->oneWay) {
            continue;
        }
        // vor Kreuzungen stehen schon die Abbiegepfeile
        const float stop = isJunction(L.endNode) && L.length >= 14.0f ? L.length - 11.0f : L.length - 6.0f;
        for (float s0 = 3.0f; s0 + 4.2f <= stop; s0 += 18.0f) {
            bool onZebra = false;
            for (const ZebraStop& z : m_segZebras[li]) {
                onZebra = onZebra || (z.s + z.half + 0.6f > s0 && z.s - z.half - 0.6f < s0 + 4.2f);
            }
            if (onZebra) {
                continue;
            }
            auto toWorld = [&](float u, float w) {
                glm::vec2 t;
                const glm::vec3 p = pointOn(L, s0 + u, &t);
                const glm::vec2 q = glm::vec2(p.x, p.z) + rightOf(t) * w;
                return glm::vec3(q.x, p.y + 0.012f, q.y);
            };
            auto tri = [&](glm::vec2 a, glm::vec2 b, glm::vec2 c) {
                const uint32_t base = static_cast<uint32_t>(m_markings.vertices.size());
                for (glm::vec2 q : {a, b, c}) {
                    m_markings.vertices.push_back({toWorld(q.x, q.y), glm::vec3(0, 1, 0), white, 0.0f});
                }
                m_markings.indices.insert(m_markings.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 1});
            };
            tri({0.0f, -0.1f}, {3.0f, -0.1f}, {3.0f, 0.1f});
            tri({0.0f, -0.1f}, {3.0f, 0.1f}, {0.0f, 0.1f});
            tri({4.1f, 0.0f}, {3.0f, 0.42f}, {3.0f, -0.42f});
        }
    }

    // Schilder aus einfachen Formen (lokal: x quer, y hoch, z = Schildseite), in die Welt gesetzt
    const glm::vec3 kBlue(0.06f, 0.24f, 0.62f);
    const glm::vec3 kRed(0.78f, 0.08f, 0.07f);
    const glm::vec3 kWhite(0.95f, 0.95f, 0.93f);
    const glm::vec3 kPost(0.52f, 0.53f, 0.55f);
    auto xform = [](MeshData& dst, const MeshData& src, const glm::mat4& m) {
        const uint32_t base = static_cast<uint32_t>(dst.vertices.size());
        for (Vertex v : src.vertices) {
            v.position = glm::vec3(m * glm::vec4(v.position, 1.0f));
            v.normal = glm::normalize(glm::vec3(m * glm::vec4(v.normal, 0.0f)));
            dst.vertices.push_back(v);
        }
        for (uint32_t i : src.indices) {
            dst.indices.push_back(base + i);
        }
    };
    auto put = [&](const MeshData& local, const glm::mat4& m) { xform(m_markings, local, m); };
    // flaches Dreieck in der Schildebene bei z, Normale nach +z (side = 1) oder -z (side = -1)
    auto flatTri = [](MeshData& m, glm::vec2 a, glm::vec2 b, glm::vec2 c, float z, float side, glm::vec3 col) {
        const uint32_t base = static_cast<uint32_t>(m.vertices.size());
        for (glm::vec2 q : {a, b, c}) {
            m.vertices.push_back({glm::vec3(q, z), glm::vec3(0.0f, 0.0f, side), col, 0.0f});
        }
        m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 1});
    };
    // Einbahnstraße (blau, weißer Pfeil nach +x), beidseitig lesbar
    MeshData oneWaySign;
    {
        const float y = 2.15f;
        appendCylinder(oneWaySign, glm::vec3(0.0f), glm::vec3(0.07f, y + 0.2f, 0.07f), kPost, 8);
        appendBox(oneWaySign, glm::vec3(0.0f, y, 0.0f), glm::vec3(0.92f, 0.32f, 0.03f), kWhite);
        appendBox(oneWaySign, glm::vec3(0.0f, y, 0.0f), glm::vec3(0.86f, 0.26f, 0.036f), kBlue);
        for (float side : {1.0f, -1.0f}) {
            const float z = side * 0.0195f;
            const glm::vec2 s0(-0.36f, y - 0.035f), s1(0.17f, y - 0.035f), s2(0.17f, y + 0.035f), s3(-0.36f, y + 0.035f);
            flatTri(oneWaySign, s0, s1, s2, z, side, kWhite);
            flatTri(oneWaySign, s0, s2, s3, z, side, kWhite);
            flatTri(oneWaySign, {0.37f, y}, {0.15f, y + 0.09f}, {0.15f, y - 0.09f}, z, side, kWhite);
        }
    }
    // Verbot der Einfahrt (rote Scheibe, weißer Balken), Schildseite +z
    MeshData noEntrySign;
    {
        const float y = 2.1f;
        appendCylinder(noEntrySign, glm::vec3(0.0f, 0.0f, -0.03f), glm::vec3(0.07f, y + 0.06f, 0.07f), kPost, 8);
        MeshData disc;
        appendCylinder(disc, glm::vec3(0.0f, -0.012f, 0.0f), glm::vec3(0.62f, 0.024f, 0.62f), kRed, 24);
        const glm::mat4 front = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, y, 0.0f)) *
                                glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::mat4 back = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, y, -0.001f)) *
                               glm::rotate(glm::mat4(1.0f), -glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
        MeshData backDisc;
        appendCylinder(backDisc, glm::vec3(0.0f, -0.012f, 0.0f), glm::vec3(0.62f, 0.024f, 0.62f), kPost, 24);
        xform(noEntrySign, disc, front);
        xform(noEntrySign, backDisc, back);
        const glm::vec2 b0(-0.22f, y - 0.05f), b1(0.22f, y - 0.05f), b2(0.22f, y + 0.05f), b3(-0.22f, y + 0.05f);
        flatTri(noEntrySign, b0, b1, b2, 0.0135f, 1.0f, kWhite);
        flatTri(noEntrySign, b0, b2, b3, 0.0135f, 1.0f, kWhite);
    }
    // Rahmen: Ursprung p (Boden), lokale z-Achse = facing
    auto frame = [](glm::vec3 p, glm::vec2 facing) {
        const glm::vec3 fwd = glm::normalize(glm::vec3(facing.x, 0.0f, facing.y));
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::vec3 x = glm::normalize(glm::cross(up, fwd));
        return glm::mat4(glm::vec4(x, 0.0f), glm::vec4(up, 0.0f), glm::vec4(fwd, 0.0f), glm::vec4(p, 1.0f));
    };
    const auto& nodes = m_roads->nodes();
    auto carDegree = [&](uint32_t n) {
        const auto it = nodes.find(n);
        int deg = 0;
        if (it != nodes.end()) {
            for (uint32_t eid : it->second.edges) {
                const RoadNetwork::Edge* x = m_roads->edge(eid);
                deg += x && isCarRoad(x->type) ? 1 : 0;
            }
        }
        return deg;
    };
    for (const auto& [id, e] : m_roads->edges()) {
        if (!e.oneWay) {
            continue;
        }
        const auto git = m_groupOf.find({id, true});
        if (git == m_groupOf.end()) {
            continue;
        }
        const auto& G = m_groups[static_cast<size_t>(git->second)];
        const Seg& outer = m_segs[static_cast<size_t>(G.back())];
        const Seg& inner = m_segs[static_cast<size_t>(G.front())];
        if (outer.pts.size() < 2 || outer.length < 6.0f) {
            continue;
        }
        const float lift = e.sidewalk > 0.0f ? kCurbHeight : 0.0f;
        // Mit Gehweg: auf dem Gehweg; ohne: knapp innen am Fahrbahnrand (oft stehen dort gleich die Häuser)
        const float beside = e.sidewalk > 0.0f ? std::min(0.75f, e.sidewalk * 0.4f) : -0.3f;
        const float curbR = e.width * 0.5f - outer.offset + beside; // von der Spur bis zum Schild
        const float curbL = e.width * 0.5f + inner.offset + beside;
        // Einfahrt (Anfang a): blaues Schild an beiden Ecken, Fläche quer zur Straße, Pfeil in Fahrtrichtung
        if (carDegree(e.a) >= 2) {
            glm::vec2 t;
            const glm::vec3 po = pointOn(outer, std::min(1.5f, outer.length * 0.3f), &t);
            const glm::vec3 pi = pointOn(inner, std::min(1.5f, inner.length * 0.3f));
            const glm::vec2 r = rightOf(t);
            const float h = po.y - RoadNetwork::kRoadHeight + lift;
            const glm::vec2 right = glm::vec2(po.x, po.z) + r * curbR;
            const glm::vec2 left = glm::vec2(pi.x, pi.z) - r * curbL;
            // Schildfläche längs der Straße (beidseitig), lokale x-Achse = Fahrtrichtung
            put(oneWaySign, frame(glm::vec3(right.x, h, right.y), r));
            put(oneWaySign, frame(glm::vec3(left.x, h, left.y), r));
        }
        // Ausfahrt (Ende b): Verbot der Einfahrt für alle, die von b hereinwollen (beide Seiten)
        if (carDegree(e.b) >= 2) {
            glm::vec2 t;
            const glm::vec3 po = pointOn(outer, std::max(0.0f, outer.length - 2.8f), &t);
            const glm::vec3 pi = pointOn(inner, std::max(0.0f, inner.length - 1.2f));
            const glm::vec2 r = rightOf(t);
            const float h = po.y - RoadNetwork::kRoadHeight + lift;
            const glm::vec2 right = glm::vec2(po.x, po.z) + r * curbR;
            const glm::vec2 left = glm::vec2(pi.x, pi.z) - r * curbL;
            put(noEntrySign, frame(glm::vec3(right.x, h, right.y), t));
            put(noEntrySign, frame(glm::vec3(left.x, h, left.y), t));
        }
    }
}

// ===========================================================================
// Zeichnen
// ===========================================================================

glm::vec3 Traffic::pointOn(const Seg& seg, float s, glm::vec2* tangent) const {
    const auto it = std::upper_bound(seg.arcs.begin(), seg.arcs.end(), s);
    size_t i = it == seg.arcs.begin() ? 0 : static_cast<size_t>(it - seg.arcs.begin()) - 1;
    i = std::min(i, seg.pts.size() - 2);
    const float len = std::max(seg.arcs[i + 1] - seg.arcs[i], 1e-5f);
    const float f = std::clamp((s - seg.arcs[i]) / len, 0.0f, 1.0f);
    const glm::vec2 p = glm::mix(seg.pts[i], seg.pts[i + 1], f);
    if (tangent) {
        const glm::vec2 d = seg.pts[i + 1] - seg.pts[i];
        *tangent = glm::length(d) > 1e-6f ? glm::normalize(d) : glm::vec2(1.0f, 0.0f);
    }
    return glm::vec3(p.x, glm::mix(seg.heights[i], seg.heights[i + 1], f), p.y);
}

glm::vec3 Traffic::vehiclePoint(const Vehicle& v, float back, glm::vec2* tangent) const {
    float s = v.s - back;
    size_t k = v.ri;
    while (s < 0.0f && k > 0) {
        --k;
        s += m_segs[static_cast<size_t>(v.route[k])].length;
    }
    const Seg& seg = m_segs[static_cast<size_t>(v.route[k])];
    if (s < 0.0f) {
        glm::vec2 t;
        glm::vec3 p = pointOn(seg, 0.0f, &t);
        if (tangent) {
            *tangent = t;
        }
        return p + glm::vec3(t.x, 0.0f, t.y) * s;
    }
    return pointOn(seg, std::min(s, seg.length), tangent);
}

float Traffic::lateralOffset(const Vehicle& v, float back) const {
    if (v.tram) {
        return 0.0f; // bleibt auf den Schienen, weicht niemandem aus
    }
    // Ausparken am Anfang, Einparken am Ende: seitlich zum Bordstein. Im Stand steht das Fahrzeug
    // parallel (alle Punkte voll am Bordstein), dazwischen folgt jeder Punkt derselben Kurve.
    // Steht direkt davor/dahinter jemand am Bordstein, wird die Kurve kürzer (nicht schräg in ihn hinein)
    const float startRoom = v.startInLane ? 0.0f : curbOffset(v.startLane, v.width);
    float lat = 0.0f;
    if (startRoom > 0.0f) {
        const float startFront = v.s - v.traveled; // Front beim Losfahren (gleiche Spur, solange es zählt)
        // die Front ist ganz auf der Spur, bevor sie das Heck des Vordermanns erreicht
        const float ramp = std::clamp(clearAhead(v.startLane, startFront, v.id) - 0.3f, 1.0f, 9.0f);
        lat = startRoom * (1.0f - smooth01((v.traveled - back) / ramp));
    }
    if (v.ri + 1 == v.route.size() && v.destLane >= 0) {
        const Seg& dest = m_segs[static_cast<size_t>(v.destLane)];
        const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];
        float endRoom = v.inLane ? 0.0f : curbOffset(v.destLane, v.width);
        if (endRoom > 0.0f && v.route[v.ri] != v.destLane && siblings(v.route[v.ri], v.destLane)) {
            endRoom += dest.offset - cur.offset; // nicht mehr eingeordnet: über die äußere Spur zum Bordstein
        }
        if (endRoom > 0.0f) {
            // erst einlenken, wenn das Heck am Hintermann (am Bordstein) vorbei ist
            const float gapBehind = clearBehind(v.destLane, v.destS - v.length, v.id);
            const float ramp = std::clamp(gapBehind - 0.3f, 1.0f, 9.0f);
            const bool rearClear = gapBehind >= 9.0f || v.route[v.ri] != v.destLane ||
                                   v.s - v.length >= (v.destS - v.length - gapBehind) + 0.3f;
            const float remaining = v.destS - (v.s - back);
            if (rearClear) {
                lat = std::max(lat, endRoom * (1.0f - smooth01((remaining - v.length) / ramp)));
            }
        }
    }
    const int lane = v.route[v.ri];
    const bool onLane = !m_segs[static_cast<size_t>(lane)].connector;
    // Rettungsgasse: an den Bordstein, aber nur wo dort niemand steht
    if (v.pull > 0.0f && onLane && curbFree(lane, v.s - v.length - 1.0f, v.s + 1.0f, v.id)) {
        lat = std::max(lat, smooth01(v.pull) * curbOffset(lane, v.width));
    }
    // An abgestellten Fahrzeugen vorbei: nach links ausweichen
    if (lat < 0.05f && v.s - back >= 0.0f && !m_parked.empty() && onLane) {
        lat += avoidParked(lane, v.s - back, v.width, v.id) * smooth01(v.avoidK);
    } else if (lat >= 0.05f && !m_parked.empty() && onLane) {
        // beim Ein-/Ausparken: nicht schräg in Abgestellte davor hinein (hinter dem eigenen Platz zählt nicht)
        const bool toDest = v.ri + 1 == v.route.size() && lane == v.destLane;
        const float ignoreFrom = toDest ? v.destS - 0.3f : 1e9f;
        lat = std::min(lat, curbLimit(lane, v.s - back, v.width, v.id, ignoreFrom));
    }
    // Blaulicht: an Autos, die Platz gemacht haben, links vorbei (notfalls über die Gegenspur);
    // sanft geführt in step(), damit ein wartendes Blaulicht nicht schon ausgeschert dasteht
    if (v.siren) {
        lat += v.passLat;
    }
    return lat;
}

std::vector<VehicleView> Traffic::views() const {
    std::vector<VehicleView> out;
    out.reserve(m_vehicles.size());
    for (const Vehicle& v : m_vehicles) {
        g_watchVehicle = static_cast<int>(v.id);
        glm::vec2 tf;
        glm::vec2 tr;
        glm::vec3 f = vehiclePoint(v, 0.3f, &tf);
        glm::vec3 r = vehiclePoint(v, v.length - 0.3f, &tr);
        if (!v.tram) { // eigene Lage (Lenkung); nur die Höhe kommt von der Straße
            const Box b = vehicleBox(v);
            const glm::vec2 ends = b.f * (b.hl - 0.3f);
            f = glm::vec3(b.c.x + ends.x, f.y, b.c.y + ends.y);
            r = glm::vec3(b.c.x - ends.x, r.y, b.c.y - ends.y);
        } else {
            // Spurwechsel: sanft von der alten Spur hinüber, die Front ist schon weiter drüben als das Heck
            float shiftFront = 0.0f;
            float shiftRear = 0.0f;
            if (v.shift != 0.0f && v.shift0 != 0.0f) {
                const float p = v.shift / v.shift0; // 1 = noch auf der alten Spur, 0 = angekommen
                shiftRear = v.shift0 * smooth01(p);
                shiftFront = v.shift0 * smooth01(p - 0.2f);
            }
            const glm::vec2 rf = rightOf(tf) * (lateralOffset(v, 0.3f) + shiftFront);
            const glm::vec2 rr = rightOf(tr) * (lateralOffset(v, v.length - 0.3f) + shiftRear);
            f += glm::vec3(rf.x, 0.0f, rf.y);
            r += glm::vec3(rr.x, 0.0f, rr.y);
        }
        glm::vec3 fwd = f - r;
        if (glm::length(fwd) < 1e-4f) {
            fwd = glm::vec3(tf.x, 0.0f, tf.y);
        }
        fwd = glm::normalize(fwd);
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::vec3 x = glm::normalize(glm::cross(up, fwd));
        const glm::vec3 y = glm::cross(fwd, x);
        const glm::vec3 center = (f + r) * 0.5f;

        VehicleView view;
        view.kind = v.kind;
        view.model = v.model;
        view.palette = v.palette;
        view.transform = glm::mat4(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(fwd, 0.0f), glm::vec4(center, 1.0f));
        view.forward = fwd;
        view.right = -x;
        view.length = v.length;
        view.width = v.width;
        view.braking = v.acc < -0.8f || v.v < 0.1f;
        view.speed = v.v;
        view.siren = v.siren;
        view.steer = v.posed ? v.pose.steer : 0.0f;
        if (!v.lineStops.empty() && v.dwell > 0.0f) { // Türen: auf nach dem Halten, zu vor der Abfahrt (9 s)
            view.doorsOpen = std::min(1.0f, std::min(v.dwell / 0.9f, (9.0f - v.dwell) / 0.9f));
            view.doorsOpen = view.doorsOpen < 0.0f ? 0.0f : view.doorsOpen;
        }
        view.id = v.id;

        // Blinker: beim Ausparken links, beim Einparken rechts, beim Spurwechsel, vor und in Kurven
        auto turnSign = [](TurnKind t) { return t == TurnKind::Right ? 1 : (t == TurnKind::Left || t == TurnKind::UTurn) ? -1 : 0; };
        const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];
        const float startRoom = curbOffset(v.startLane, v.width);
        if (v.manKind == ManKind::PullOut || (v.traveled < 8.0f && startRoom > 0.05f && !v.settled)) {
            view.indicator = -1;
        } else if (v.shift != 0.0f) {
            view.indicator = v.shift0 > 0.0f ? -1 : 1; // alte Spur liegt rechts: nach links gewechselt
        } else if (v.changeDir != 0) {
            view.indicator = v.changeDir;
        } else if (v.ri + 1 == v.route.size() && v.destS - v.s < 16.0f) {
            view.indicator = 1;
        } else if (cur.connector) {
            view.indicator = turnSign(cur.turn);
        } else if (v.ri + 1 < v.route.size() && cur.length - v.s < 25.0f) {
            view.indicator = turnSign(m_segs[static_cast<size_t>(v.route[v.ri + 1])].turn);
        }
        out.push_back(view);
    }
    // Abgestellte: parallel am Bordstein, Motor aus
    for (const Parked& q : m_parked) {
        const Seg& L = m_segs[static_cast<size_t>(q.lane)];
        glm::vec2 tf;
        glm::vec2 tr;
        glm::vec3 f = pointOn(L, std::clamp(q.s - 0.3f, 0.0f, L.length), &tf);
        glm::vec3 r = pointOn(L, std::clamp(q.s - q.length + 0.3f, 0.0f, L.length), &tr);
        const float off = parkedLat(q);
        const glm::vec2 rf = rightOf(tf) * (q.ownLat ? q.lat : off);
        const glm::vec2 rr = rightOf(tr) * (q.ownLat ? q.latRear : off);
        f += glm::vec3(rf.x, 0.0f, rf.y);
        r += glm::vec3(rr.x, 0.0f, rr.y);
        if (q.posed) { // steht genau so, wie er eingeparkt hat
            const Box b = parkedBox(q);
            const glm::vec2 ends = b.f * (b.hl - 0.3f);
            f = glm::vec3(b.c.x + ends.x, f.y, b.c.y + ends.y);
            r = glm::vec3(b.c.x - ends.x, r.y, b.c.y - ends.y);
        }
        glm::vec3 fwd = f - r;
        if (glm::length(fwd) < 1e-4f) {
            fwd = glm::vec3(tf.x, 0.0f, tf.y);
        }
        fwd = glm::normalize(fwd);
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::vec3 x = glm::normalize(glm::cross(up, fwd));
        const glm::vec3 y = glm::cross(fwd, x);
        VehicleView view;
        view.kind = q.kind;
        view.model = q.model;
        view.palette = q.palette;
        view.parked = true;
        view.siren = q.siren;
        view.steer = q.posed ? q.pose.steer : 0.0f;
        view.id = q.id;
        view.transform = glm::mat4(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(fwd, 0.0f), glm::vec4((f + r) * 0.5f, 1.0f));
        if (q.yaw != 0.0f) { // Unfallwagen: schräg zur Straße
            view.transform = view.transform * glm::rotate(glm::mat4(1.0f), q.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            fwd = glm::normalize(glm::vec3(view.transform[2]));
        }
        view.forward = fwd;
        view.right = -x;
        view.length = q.length;
        view.width = q.width;
        out.push_back(view);
    }
    return out;
}

std::vector<Polyline> Traffic::debugLines() const {
    std::vector<Polyline> out;
    for (const Seg& s : m_segs) {
        if (s.enabled) {
            out.push_back(s.pts);
        }
    }
    return out;
}

std::string Traffic::stats() const {
    int waiting = 0;
    int stuck = 0;
    int inJunction = 0;
    int changing = 0;
    for (const Vehicle& v : m_vehicles) {
        waiting += v.wait > 0.5f ? 1 : 0;
        stuck += v.stuck > 10.0f ? 1 : 0;
        inJunction += m_segs[static_cast<size_t>(v.route[v.ri])].connector ? 1 : 0;
        changing += v.shift != 0.0f ? 1 : 0;
    }
    char buf[240];
    std::snprintf(buf, sizeof(buf),
                  "%zu Fahrzeuge (Ziel %d), %zu abgestellt, %d an Kreuzungen, %d warten, %d stehen >10 s, %d wechseln Spur, %zu Ziele",
                  m_vehicles.size(), targetCount(m_hour), m_parked.size(), inJunction, waiting, stuck, changing, m_places.size());
    std::string out = buf;
    for (const Vehicle& v : m_vehicles) {
        const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];
        if (v.stuck <= 20.0f && v.wait <= 20.0f && !(!v.granted.empty() && v.stuck > 4.0f)) {
            continue;
        }
        int why = -1;
        int next = -1;
        uint32_t blockerId = 0;
        if (v.ri + 1 < v.route.size()) {
            next = v.route[v.ri + 1];
            if (m_segs[static_cast<size_t>(next)].connector) {
                mayEnter(v, next, &why, &blockerId);
            }
        }
        const glm::vec3 p = pointOn(cur, v.s);
        std::snprintf(buf, sizeof(buf),
                      "\n    #%u %s bei (%.1f, %.1f) s=%.1f/%.1f Stück %zu/%zu wait=%.1f v=%.2f grund=%d wegen=#%u "
                      "spur=%d braucht=%d stuck=%.1f frei=%zu",
                      v.id, cur.connector ? "Verbinder" : "Spur", p.x, p.z, v.s, cur.length, v.ri + 1, v.route.size(),
                      v.wait, v.v, why, blockerId, cur.laneIndex,
                      requiredLane(v) >= 0 ? m_segs[static_cast<size_t>(requiredLane(v))].laneIndex : -1, v.stuck, v.granted.size());
        out += buf;
    }
    return out;
}

std::string Traffic::debugStuck(float minStuck) const {
    std::string out;
    for (const Vehicle& v : m_vehicles) {
        if (v.stuck > minStuck || v.waitPass || v.v < 0.3f) {
            char head[64];
            std::snprintf(head, sizeof(head), "  #%u%s steht %.0f s ", v.id, v.siren ? " Blaulicht" : "", v.stuck);
            out += head + debugDescribe(v.id) + "\n";
        }
    }
    return out;
}

} // namespace tt

std::string tt::Traffic::debugDescribe(uint32_t id) const {
    char buf[320];
    for (const Parked& q : m_parked) {
        if (q.id == id) {
            std::snprintf(buf, sizeof(buf), "[P lane %d s %.1f len %.1f m%d yaw %.2f]", q.lane, q.s, q.length,
                          q.mission ? 1 : 0, q.yaw);
            return buf;
        }
    }
    for (const Vehicle& v : m_vehicles) {
        if (v.id == id) {
            m_passWho = 0;
            const float pb = passBlock(v);
            std::snprintf(buf, sizeof(buf), "[F lane %d s %.1f v %.1f dest %d/%.1f ri %zu/%zu m%d pull %.2f]",
                          v.route[v.ri], v.s, v.v, v.destLane, v.destS, v.ri, v.route.size(), v.mission, v.pull);
            std::string out = buf;
            std::snprintf(buf, sizeof(buf), " wegen #%u v0 %.1f plan %d zug %d %.1f/%.1f guard %.1f zurueck %.1f latF %.2f latR %.2f pb %.1f (#%u) start %d trav %.1f wait %d parker:",
                          v.waitFor, curveLimit(v), v.parkPlan, static_cast<int>(v.manKind), v.manU, v.man.empty() ? 0.0f : v.man.back().arc, v.guardWait, v.backOff, actualLat(v, 0.3f),
                          actualLat(v, v.length - 0.3f), pb, m_passWho, v.startLane, v.traveled, v.waitPass ? 1 : 0);
            out += buf;
            for (const Parked& q : m_parked) {
                if (q.lane == v.route[v.ri]) {
                    std::snprintf(buf, sizeof(buf), " (%.1f L%.1f %s)", q.s, parkedLat(q), q.inLane ? "2R" : "");
                    out += buf;
                }
            }
            if (v.ri + 1 < v.route.size() && m_segs[static_cast<size_t>(v.route[v.ri + 1])].connector) {
                const Seg& C = m_segs[static_cast<size_t>(v.route[v.ri + 1])];
                const Seg& M = m_segs[static_cast<size_t>(C.to)];
                std::snprintf(buf, sizeof(buf), " | dahinter Spur %d (%.1f m):", C.to, M.length);
                out += buf;
                for (const Entry& e : m_entries[static_cast<size_t>(C.to)]) {
                    const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                    std::snprintf(buf, sizeof(buf), " #%u@%.1f(v%.1f auf %d)", w.id, e.front, w.v, w.route[w.ri]);
                    out += buf;
                }
                for (int k : C.conflicts) {
                    for (uint32_t id : m_segs[static_cast<size_t>(k)].claims) {
                        std::snprintf(buf, sizeof(buf), " claim#%u", id);
                        out += buf;
                    }
                }
                for (uint32_t id : C.claims) {
                    std::snprintf(buf, sizeof(buf), " eigen#%u", id);
                    out += buf;
                }
            }
            return out;
        }
    }
    return "[?]";
}

namespace tt {
// Stadtteil-Regeln auf die Spuren: Tempo 30 senkt das Tempo, "Durchfahrt verboten" macht Routen hindurch teuer
void Traffic::applyDistrictRules() {
    m_districtsFor = m_districts ? m_districts->version() : 0u;
    m_districtSegs = m_segs.size();
    constexpr float k30 = 30.0f / 3.6f;
    for (Seg& s : m_segs) {
        s.limit = s.baseLimit;
        s.noThrough = false;
        s.district = 0;
        if (!m_districts || s.connector || s.pts.empty()) {
            continue;
        }
        const glm::vec2 mid = s.pts[s.pts.size() / 2];
        const uint8_t rules = m_districts->rulesAt(mid);
        if ((rules & kRuleSpeed30) != 0) {
            s.limit = std::min(s.limit, k30);
        }
        s.noThrough = (rules & kRuleNoThrough) != 0;
        s.district = m_districts->at(mid);
    }
    for (Seg& c : m_segs) { // Verbinder nicht schneller als die Spuren daran
        if (c.connector && c.from >= 0 && c.to >= 0) {
            c.limit = std::min({c.baseLimit, m_segs[static_cast<size_t>(c.from)].limit, m_segs[static_cast<size_t>(c.to)].limit});
        }
    }
}
} // namespace tt

namespace tt {
// Gleise aus den Straßen übernehmen (Leitungs-Bit kUtilityTram)
void Traffic::refreshTramTracks() {
    m_tramFor = m_roads ? m_roads->utilityVersion() : 0u;
    m_tramSegs = m_segs.size();
    for (Seg& s : m_segs) {
        if (!s.connector) {
            const RoadNetwork::Edge* e = m_roads ? m_roads->edge(s.edge) : nullptr;
            s.tram = e != nullptr && (e->utilities & RoadNetwork::kUtilityTram) != 0;
        }
    }
    for (Seg& c : m_segs) {
        if (c.connector) {
            c.tram = c.from >= 0 && c.to >= 0 && m_segs[static_cast<size_t>(c.from)].tram && m_segs[static_cast<size_t>(c.to)].tram &&
                     c.turn != TurnKind::UTurn;
        }
    }
}
} // namespace tt

namespace tt {
// Haltelinien der Bahnübergänge auf die Spuren der Straße legen
void Traffic::buildBarrierStops() {
    m_barrierSegsFor = m_segs.size();
    m_segBarriers.assign(m_segs.size(), {});
    for (size_t si = 0; si < m_segs.size(); ++si) {
        const Seg& S = m_segs[si];
        if (S.connector || S.pts.size() < 2) {
            continue;
        }
        for (size_t b = 0; b < m_barriers.size(); ++b) {
            if (m_barriers[b].edge != S.edge) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(S.pts, m_barriers[b].pos);
            if (cp.distance > 8.0f) {
                continue;
            }
            m_segBarriers[si].push_back({static_cast<int>(b), cp.arcLength, m_barriers[b].half});
        }
    }
}
} // namespace tt

namespace tt {
// Stau je Spur: wie viel langsamer als erlaubt die Fahrzeuge darauf sind, geglättet über ~2 Minuten
void Traffic::updateJam(float dt) {
    if (m_jam.size() != m_segs.size()) {
        m_jam.assign(m_segs.size(), 0.0f);
    }
    std::vector<float> slow(m_segs.size(), 0.0f);
    std::vector<int> count(m_segs.size(), 0);
    for (const Vehicle& v : m_vehicles) {
        if (v.route.empty() || v.ri >= v.route.size() || v.dwell > 0.0f) {
            continue;
        }
        int lane = v.route[v.ri];
        if (lane < 0 || lane >= static_cast<int>(m_segs.size())) {
            continue;
        }
        if (m_segs[static_cast<size_t>(lane)].connector) {
            lane = m_segs[static_cast<size_t>(lane)].from; // an der Kreuzung: zählt zur ankommenden Spur
        }
        if (lane < 0) {
            continue;
        }
        const float lim = std::max(m_segs[static_cast<size_t>(lane)].limit, 1.0f);
        slow[static_cast<size_t>(lane)] += std::clamp(1.0f - v.v / lim, 0.0f, 1.0f);
        ++count[static_cast<size_t>(lane)];
    }
    const float a = std::clamp(dt / 120.0f, 0.0f, 1.0f);
    for (size_t i = 0; i < m_segs.size(); ++i) {
        // leere Spur: fließt (Ziel 0); sonst Anteil langsamer Fahrzeuge, viele Fahrzeuge zählen mehr
        const float target = count[i] == 0 ? 0.0f
                                           : std::clamp(slow[i] / static_cast<float>(count[i]) *
                                                            std::min(1.0f, 0.4f + 0.15f * static_cast<float>(count[i])),
                                                        0.0f, 1.0f);
        m_jam[i] += (target - m_jam[i]) * a;
    }
}

std::vector<std::pair<glm::vec2, float>> Traffic::jamSamples() const {
    std::vector<std::pair<glm::vec2, float>> out;
    for (size_t i = 0; i < m_segs.size() && i < m_jam.size(); ++i) {
        const Seg& s = m_segs[i];
        if (s.connector) {
            continue;
        }
        for (size_t k = 0; k < s.pts.size(); ++k) {
            out.emplace_back(s.pts[k], m_jam[i]);
        }
    }
    return out;
}
} // namespace tt

namespace tt {
std::vector<Traffic::JamLane> Traffic::jamLanes() const {
    std::vector<JamLane> out;
    for (size_t i = 0; i < m_segs.size() && i < m_jam.size(); ++i) {
        const Seg& s = m_segs[i];
        if (s.pts.size() < 2 || s.heights.empty()) {
            continue;
        }
        JamLane l;
        l.jam = s.connector ? (s.from >= 0 && static_cast<size_t>(s.from) < m_jam.size() ? m_jam[static_cast<size_t>(s.from)] : 0.0f)
                            : m_jam[i];
        for (size_t k = 0; k < s.pts.size(); ++k) {
            const size_t hk = s.heights.size() == s.pts.size() ? k : k * (s.heights.size() - 1) / (s.pts.size() - 1);
            l.pts.emplace_back(s.pts[k].x, s.heights[hk], s.pts[k].y);
        }
        out.push_back(std::move(l));
    }
    return out;
}
} // namespace tt
