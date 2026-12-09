#include "game/Traffic.h"

#include "city/HouseStyle.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"

#include <glm/gtc/constants.hpp>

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
constexpr float kLateralAccel = 2.0f; // Kurvengeschwindigkeit: v² / r

// Spurwechsel
constexpr float kChangeCost = 0.5f;    // Wegsuche: Strafe je Spurwechsel (s)
constexpr float kKeepRightCost = 0.8f; // Wegsuche: geradeaus nicht von einer inneren Spur (Rechtsfahrgebot)
constexpr float kChangeRoom = 25.0f;   // so viel Spur braucht ein Wechsel mindestens (m)
constexpr float kChangeTime = 2.2f;    // Dauer des seitlichen Hinübergleitens (s)

// Ampel
constexpr float kYellow = 3.0f;
constexpr float kAllRed = 2.5f; // Räumzeit: wartende Linksabbieger fahren noch

float speedLimit(RoadType type) {
    switch (type) {
    case RoadType::Alley: return 4.5f;
    case RoadType::Street: return 7.5f;
    case RoadType::Avenue: return 10.0f;
    }
    return 7.0f;
}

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
        if (e.a == e.b || e.path.size() < 2) {
            continue;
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
        const int lanes = std::max(1, e.lanes);
        int outer[2] = {-1, -1};
        for (int dir = 0; dir < 2; ++dir) {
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
                lane.limit = speedLimit(e.type);
                lane.edge = id;
                lane.forward = forward;
                lane.laneIndex = k;
                lane.group = group;
                lane.startNode = forward ? e.a : e.b;
                lane.endNode = forward ? e.b : e.a;
                lane.curbRoom = k == lanes - 1 ? std::max(0.0f, e.width * 0.5f - lane.offset - 0.9f - 0.3f) : 0.0f;
                lane.alley = e.type == RoadType::Alley;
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
    m_roads = &roads;

    // Fahrzeuge merken: Stück und Ziel über Schlüssel, die einen Umbau überleben
    struct Saved {
        Vehicle v;
        bool inConnector = false;
        LaneKey lane;
        uint32_t node = 0;
        Movement mv;
        LaneKey dest;
        LaneKey start;
        bool hasStart = false;
    };
    std::vector<Saved> saved;
    auto keyOf = [&](int seg) {
        const Seg& S = m_segs[static_cast<size_t>(seg)];
        return LaneKey{S.edge, S.forward, S.laneIndex};
    };
    // Abgestellte merken (Spur über Schlüssel)
    std::vector<std::pair<Parked, LaneKey>> savedParked;
    for (const Parked& q : m_parked) {
        if (q.lane >= 0 && q.lane < static_cast<int>(m_segs.size())) {
            savedParked.emplace_back(q, keyOf(q.lane));
        }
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
        } else {
            sv.lane = keyOf(v.route[v.ri]);
        }
        sv.dest = keyOf(v.destLane);
        if (v.startLane >= 0) {
            sv.start = keyOf(v.startLane);
            sv.hasStart = true;
        }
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
    buildConnectors(roads);
    buildConflicts();
    buildAutoPhases();
    m_entries.assign(m_segs.size(), {});

    // Kreuzungen, die es nicht mehr gibt: Ampelzustand vergessen
    for (auto it = m_signals.begin(); it != m_signals.end();) {
        it = isJunction(it->first) ? std::next(it) : m_signals.erase(it);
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
    for (Saved& sv : saved) {
        Vehicle v = sv.v;
        v.destLane = findLane(sv.dest);
        v.startLane = sv.hasStart ? findLane(sv.start) : -1;
        if (v.destLane < 0) {
            continue;
        }
        v.destS = std::min(v.destS, m_segs[static_cast<size_t>(v.destLane)].length - 0.5f);
        v.granted.clear();
        v.ghostLane = -1;
        v.ri = 0;
        const bool bus = v.heavy;
        if (sv.inConnector) {
            int conn = -1;
            for (int ci : m_nodeConnectors[sv.node]) {
                const Seg& C = m_segs[static_cast<size_t>(ci)];
                if (C.enabled && C.movement == sv.mv) {
                    conn = ci;
                }
            }
            if (conn < 0) {
                continue;
            }
            std::vector<int> rest;
            if (!findRoute(m_segs[static_cast<size_t>(conn)].to, 0.0f, v.destLane, v.destS, bus, rest)) {
                continue;
            }
            v.route = {conn};
            v.route.insert(v.route.end(), rest.begin(), rest.end());
            v.s = std::min(v.s, m_segs[static_cast<size_t>(conn)].length);
            v.granted = {conn};
            m_segs[static_cast<size_t>(conn)].claims.push_back(v.id);
        } else {
            const int lane = findLane(sv.lane);
            if (lane < 0) {
                continue;
            }
            v.s = std::min(v.s, m_segs[static_cast<size_t>(lane)].length);
            std::vector<int> route;
            if (!findRoute(lane, v.s, v.destLane, v.destS, bus, route)) {
                continue;
            }
            v.route = std::move(route);
        }
        m_vehicles.push_back(std::move(v));
    }
    for (auto& [q, key] : savedParked) {
        const int lane = findLane(key);
        if (lane < 0 || curbOffset(lane, q.width) <= 0.0f) {
            continue; // Straße weg oder umgebaut: der Wagen ist "weggefahren"
        }
        q.lane = lane;
        q.s = std::clamp(q.s, q.length, m_segs[static_cast<size_t>(lane)].length);
        m_parked.push_back(q);
    }

    if (m_lots) {
        updatePlaces(*m_lots, roads); // Ziele hängen an Spurnummern
    }
    buildProps();
    buildMarkings();
    std::fprintf(stderr, "[TinyTown] Verkehr: %zu Spuren, %zu Verbinder, %zu Fahrzeuge behalten\n", laneCount(),
                 connectorCount(), m_vehicles.size());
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
    float best = 30.0f;
    uint32_t bestEdge = 0;
    glm::vec2 bestPoint(0.0f);
    glm::vec2 bestDir(1.0f, 0.0f);
    for (const auto& [id, e] : m_roads->edges()) {
        if (!m_edgeLanes.count(id)) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(e.path, p);
        if (cp.distance < best) {
            best = cp.distance;
            bestEdge = id;
            bestPoint = cp.point;
            const size_t k = std::min(cp.segment, e.path.size() - 2);
            bestDir = glm::normalize(e.path[k + 1] - e.path[k]);
        }
    }
    if (bestEdge == 0) {
        return false;
    }
    const auto [fwd, bwd] = m_edgeLanes.at(bestEdge);
    // Spur auf der Seite des Ziels (rechts aus Sicht des Fahrers)
    lane = glm::dot(p - bestPoint, rightOf(bestDir)) >= 0.0f ? fwd : bwd;
    if (lane < 0) {
        return false;
    }
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    if (L.length < 9.0f) {
        return false;
    }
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
                if (w < 0 || room < kChangeRoom * static_cast<float>(changes[static_cast<size_t>(u)] + 1)) {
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
                float cost = W.length / std::max(W.limit, 0.5f);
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
    if (!findRoute(cur, v.s, v.destLane, v.destS, v.heavy, route)) {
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
    return std::max(1, static_cast<int>(std::round(base * f)));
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
    setupVehicle(v, pickModel(to.kind == 1, heavyOk));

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
    if (v.route.size() == 1 && v.destS < v.s + 3.0f) {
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

float Traffic::freeCurbSpot(int lane, float s, float len, uint32_t ignoreId) const {
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    const float lo = len + 3.0f;      // nicht direkt hinter der Kreuzung
    const float hi = L.length - 6.0f; // und nicht direkt davor
    if (hi < lo) {
        return -1.0f;
    }
    auto isFree = [&](float f) {
        const float a = f - len - 0.8f;
        const float b = f + 0.8f;
        for (const Parked& q : m_parked) {
            if (q.lane == lane && q.s > a && q.s - q.length < b) {
                return false;
            }
        }
        for (const Vehicle& w : m_vehicles) {
            if (w.id != ignoreId && w.destLane == lane && w.destS > a && w.destS - w.length < b) {
                return false;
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
        // so weit darf man höchstens nach rechts, um mit 30 cm Abstand vorbeizukommen
        const float room = curbOffset(lane, q.width) - q.width * 0.5f - width * 0.5f - 0.3f;
        if (room >= 0.0f) {
            continue;
        }
        const float d = s > q.s ? s - q.s : (s < q.s - q.length ? (q.s - q.length) - s : 0.0f);
        const float w = 1.0f - smooth01((d - 1.0f) / 7.0f);
        shift = std::min(shift, room * w);
    }
    return shift;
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
    m_parked.push_back(q);
}

bool Traffic::tryDepart() {
    std::vector<size_t> ready;
    for (size_t i = 0; i < m_parked.size(); ++i) {
        if (m_parked[i].age >= m_parked[i].departAt) {
            ready.push_back(i);
        }
    }
    if (ready.empty() || m_places.size() < 2) {
        return false;
    }
    const size_t k = ready[rnd() % ready.size()];
    const Parked q = m_parked[k];
    const Seg& lane = m_segs[static_cast<size_t>(q.lane)];
    // niemand darf gerade dicht dahinter angefahren kommen
    for (const Entry& e : m_entries[static_cast<size_t>(q.lane)]) {
        const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
        if (e.front > q.s - q.length - 3.0f && e.front - w.length < q.s + 4.0f) {
            return false;
        }
        if (e.front <= q.s - q.length && e.front > q.s - q.length - 16.0f && w.v > 0.5f) {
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
        if (v.route.size() == 1 && destS < q.s + 3.0f) {
            continue;
        }
        v.s = q.s;
        v.destLane = to.lane;
        v.destS = destS;
        v.startLane = q.lane;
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
        const glm::vec3 c = pointOn(m_segs[static_cast<size_t>(q.lane)], std::max(0.0f, q.s - q.length * 0.5f));
        q.unseen = isVisible(c, q.length * 0.5f + 1.5f) ? 0.0f : q.unseen + dt;
    }
    // Abgestellte verschwinden erst, wenn die Kamera über 5 s woanders war (als wären sie weggefahren)
    for (size_t i = 0; i < m_parked.size();) {
        if (m_parked[i].unseen > kVanishAfter) {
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
    return it != m_roads->nodes().end() && it->second.edges.size() >= 3;
}

uint32_t Traffic::junctionAt(glm::vec2 p, float radius) const {
    if (!m_roads) {
        return 0;
    }
    uint32_t best = 0;
    float bestD = 1e30f;
    for (const auto& [id, node] : m_roads->nodes()) {
        if (node.edges.size() < 3) {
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
    const auto it = m_junctions.find(node);
    return it != m_junctions.end() ? it->second : kDefault;
}

void Traffic::applyJunction(uint32_t /*node*/) { rebuildKeepVehicles(); }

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
        if (e.vehicle != vehicle && e.front > v.s && w.route[w.ri] == lane) {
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
    if (rule == JunctionRule::TrafficLight) {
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
    if (mustStop && v.lineStop < 0.8f) {
        why = 6;
        return false;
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

void Traffic::step(float dt) {
    buildEntries();

    auto isGranted = [](const Vehicle& v, int c) {
        return std::find(v.granted.begin(), v.granted.end(), c) != v.granted.end();
    };

    // 1) Spurwechsel, Freigaben an Kreuzungen und Beschleunigung
    for (size_t i = 0; i < m_vehicles.size(); ++i) {
        Vehicle& v = m_vehicles[i];
        v.overtakeCool = std::max(0.0f, v.overtakeCool - dt);
        // seitliches Hinübergleiten
        if (v.shift != 0.0f) {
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
            if (!cur.connector && !holdsNext) {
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
                            if (!replan(v)) {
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
                if (first && rightLane && toEnd < decide && mayEnter(v, next, &why)) {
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
        float vLimit = cur.limit * v.speedFactor;
        float gap = 1e9f;     // für das Fahrmodell
        float physGap = 1e9f; // echter freier Weg
        float leadV = 0.0f;
        float ahead = -v.s;
        for (size_t k = v.ri; k < v.route.size(); ++k) {
            const int si = v.route[k];
            const Seg& S = m_segs[static_cast<size_t>(si)];
            if (k > v.ri) {
                vLimit = std::min(vLimit, std::sqrt(S.limit * S.limit * v.speedFactor * v.speedFactor +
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
            for (const Entry& e : m_entries[static_cast<size_t>(si)]) {
                if (e.vehicle == static_cast<int>(i)) {
                    continue;
                }
                if (k == v.ri && e.front <= v.s + 1e-3f) {
                    continue; // hinter mir
                }
                const Vehicle& w = m_vehicles[static_cast<size_t>(e.vehicle)];
                const float g = ahead + e.front - w.length;
                if (g < best) {
                    best = g;
                    bestV = w.v;
                }
            }
            if (k + 1 == v.route.size()) {
                const float g = ahead + v.destS;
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
                }
                break;
            }
            ahead += S.length;
            if (ahead > 80.0f) {
                break;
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
        // 2) Bewegen
        v.s += ds;
        v.traveled += ds;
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
        }
        // Ankunft: am Bordstein halten, kurz stehen, dann abstellen (bleibt sichtbar stehen)
        if (v.ri + 1 == v.route.size() && v.s >= v.destS - 0.4f) {
            v.s = std::min(v.s, v.destS);
            if (v.v < 0.4f) {
                v.parked += dt;
                if (v.parked > 1.0f && !v.done) {
                    park(v);
                    v.done = true;
                }
            }
        }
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
        v.stuck = v.v < 0.05f ? v.stuck + dt : 0.0f;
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
}

void Traffic::update(float dt, float hour) {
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
        updateSignals(sub);
        m_spawnTimer += sub;
        if (m_spawnTimer > 0.3f) {
            m_spawnTimer = 0.0f;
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
    // Ausparken am Anfang, Einparken am Ende: seitlich zum Bordstein. Im Stand steht das Fahrzeug
    // parallel (alle Punkte voll am Bordstein), dazwischen folgt jeder Punkt derselben Kurve.
    const float startRoom = curbOffset(v.startLane, v.width);
    float lat = startRoom * (1.0f - smooth01((v.traveled - back) / 9.0f));
    if (v.ri + 1 == v.route.size() && v.destLane >= 0) {
        const Seg& dest = m_segs[static_cast<size_t>(v.destLane)];
        const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];
        float endRoom = curbOffset(v.destLane, v.width);
        if (v.route[v.ri] != v.destLane && siblings(v.route[v.ri], v.destLane)) {
            endRoom += dest.offset - cur.offset; // nicht mehr eingeordnet: über die äußere Spur zum Bordstein
        }
        const float remaining = v.destS - (v.s - back);
        lat = std::max(lat, endRoom * (1.0f - smooth01((remaining - v.length) / 9.0f)));
    }
    // An abgestellten Fahrzeugen vorbei: nach links ausweichen
    if (lat < 0.05f && v.s - back >= 0.0f && !m_parked.empty()) {
        const int lane = v.route[v.ri];
        if (!m_segs[static_cast<size_t>(lane)].connector) {
            lat += avoidParked(lane, v.s - back, v.width, v.id);
        }
    }
    return lat;
}

std::vector<VehicleView> Traffic::views() const {
    std::vector<VehicleView> out;
    out.reserve(m_vehicles.size());
    for (const Vehicle& v : m_vehicles) {
        glm::vec2 tf;
        glm::vec2 tr;
        glm::vec3 f = vehiclePoint(v, 0.3f, &tf);
        glm::vec3 r = vehiclePoint(v, v.length - 0.3f, &tr);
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

        // Blinker: beim Ausparken links, beim Einparken rechts, beim Spurwechsel, vor und in Kurven
        auto turnSign = [](TurnKind t) { return t == TurnKind::Right ? 1 : (t == TurnKind::Left || t == TurnKind::UTurn) ? -1 : 0; };
        const Seg& cur = m_segs[static_cast<size_t>(v.route[v.ri])];
        const float startRoom = curbOffset(v.startLane, v.width);
        if (v.traveled < 8.0f && startRoom > 0.05f) {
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
        const float off = curbOffset(q.lane, q.width);
        const glm::vec2 rf = rightOf(tf) * off;
        const glm::vec2 rr = rightOf(tr) * off;
        f += glm::vec3(rf.x, 0.0f, rf.y);
        r += glm::vec3(rr.x, 0.0f, rr.y);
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
        view.transform = glm::mat4(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(fwd, 0.0f), glm::vec4((f + r) * 0.5f, 1.0f));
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

} // namespace tt
