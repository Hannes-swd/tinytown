#include "game/Railway.h"

#include "city/Civic.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "city/Terrain.h"
#include "game/MeshParts.h"
#include "game/Transit.h"
#include "game/VehicleCatalog.h"
#include "geometry/Polygon.h"
#include "render/Materials.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace tt {

namespace {

constexpr float kStep = 2.0f;          // Abtastung der Gleise
constexpr float kJoin = 1.5f;          // Enden so nah = verbunden
constexpr float kLocoLen = 12.0f;
constexpr float kCoachLen = 14.0f;
constexpr int kCoaches = 2;
constexpr float kGap = 0.6f;
// Lok an beiden Enden (Pendelzug): am Endbahnhof fährt einfach die andere Lok voraus
constexpr float kTrainLen = 2.0f * kLocoLen + kGap + kCoaches * (kCoachLen + kGap);
constexpr float kMaxSpeed = 14.0f;     // m/s (~50 km/h in der Stadt)
constexpr float kAccel = 0.7f;
constexpr float kBrake = 0.9f;
constexpr float kDwell = 18.0f;
constexpr float kStationRadius = 450.0f; // Einzugsgebiet eines Bahnhofs
constexpr float kSeats = 220.0f;
constexpr float kFare = 3.5f;
constexpr float kMaxWaiting = 80.0f;
constexpr float kRailY = 0.5f;        // Schienenoberkante über dem Gelände

glm::vec2 rightOf(glm::vec2 d) { return {-d.y, d.x}; }

void addOriented(MeshData& mesh, glm::vec2 c, glm::vec2 along, glm::vec3 size, float y0, glm::vec3 color, Material m) {
    const size_t mark = mesh.vertices.size();
    appendOrientedBox(mesh, c, along, rightOf(along), glm::vec2(size.x, size.z) * 0.5f, y0, y0 + size.y, color);
    mesh.setMaterial(mark, materialValue(m));
}

// Punkt und Richtung bei Bogenlänge s
void pointAt(const Polyline& line, float s, glm::vec2& p, glm::vec2& dir) {
    s = std::max(s, 0.0f);
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float d = glm::distance(line[i], line[i + 1]);
        if (s <= d || i + 2 == line.size()) {
            const float t = d > 1e-4f ? std::clamp(s / d, 0.0f, 1.0f) : 0.0f;
            p = glm::mix(line[i], line[i + 1], t);
            dir = d > 1e-4f ? (line[i + 1] - line[i]) / d : glm::vec2(1.0f, 0.0f);
            return;
        }
        s -= d;
    }
    p = line.empty() ? glm::vec2(0.0f) : line.back();
    dir = glm::vec2(1.0f, 0.0f);
}

// Stück von s0 nach s1 (s1 < s0: rückwärts)
Polyline piece(const Polyline& line, float s0, float s1) {
    const bool rev = s1 < s0;
    const float a = std::min(s0, s1);
    const float b = std::max(s0, s1);
    Polyline out;
    glm::vec2 p;
    glm::vec2 d;
    pointAt(line, a, p, d);
    out.push_back(p);
    float acc = 0.0f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        acc += glm::distance(line[i], line[i + 1]);
        if (acc > a + 1e-3f && acc < b - 1e-3f) {
            out.push_back(line[i + 1]);
        }
    }
    pointAt(line, b, p, d);
    out.push_back(p);
    if (rev) {
        std::reverse(out.begin(), out.end());
    }
    return out;
}

void append(Polyline& out, const Polyline& add) {
    for (glm::vec2 p : add) {
        if (out.empty() || glm::distance(out.back(), p) > 1e-3f) {
            out.push_back(p);
        }
    }
}

} // namespace

float Railway::ground(glm::vec2 p) const { return m_terrain ? m_terrain->heightAt(p) : 0.0f; }

float Railway::railTop(glm::vec2 p, glm::vec2 dir) const {
    const float here = ground(p);
    float top = here;
    for (float s = 1.0f; s <= 32.0f; s += 1.0f) { // vor einer Geländestufe steigt der Damm rechtzeitig an
        top = std::max({top, ground(p + dir * s) - 0.11f * s, ground(p - dir * s) - 0.11f * s});
    }
    float y = top + kRailY - 0.06f;
    for (const RailCrossing& c : m_crossings) {
        constexpr float kRamp = 22.0f; // Länge der Rampe neben der Straße
        const float t = std::clamp((glm::distance(c.pos, p) - c.half - 2.0f) / kRamp, 0.0f, 1.0f);
        y = glm::mix(c.y, y, t * t * (3.0f - 2.0f * t));
        if (t > 0.0f) {
            y = std::max(y, here + 0.05f); // nie im Hang verschwinden
        }
    }
    return y;
}

// ---------------------------------------------------------------------------
// Gleise
// ---------------------------------------------------------------------------
std::optional<glm::vec2> Railway::snap(glm::vec2 p, float radius) const {
    std::optional<glm::vec2> best;
    float bd = radius;
    for (const auto& [id, t] : m_tracks) {
        for (glm::vec2 e : {t.path.front(), t.path.back()}) {
            const float d = glm::distance(e, p);
            if (d < bd) {
                bd = d;
                best = e;
            }
        }
    }
    if (best) {
        return best;
    }
    bd = radius * 0.6f;
    for (const auto& [id, t] : m_tracks) {
        const ClosestPoint cp = closestPointOnPolyline(t.path, p);
        if (cp.distance < bd) {
            bd = cp.distance;
            best = cp.point;
        }
    }
    return best;
}

Railway::Check Railway::checkTrack(const std::vector<glm::vec2>& clickPoints, const std::vector<bool>& sharp,
                                   const RoadNetwork& roads) const {
    Check c;
    if (clickPoints.size() < 2) {
        c.reason = "Mindestens zwei Punkte";
        return c;
    }
    const Polyline path = samplePath(clickPoints, sharp, kStep);
    c.length = polylineLength(path);
    if (path.size() < 2 || c.length < 8.0f) {
        c.reason = "Gleis zu kurz";
        return c;
    }
    // Gleise nicht längs auf Straßen: höchstens quer darüber (Bahnübergang)
    for (const auto& [eid, e] : roads.edges()) {
        if (!isCarRoad(e.type)) {
            continue;
        }
        int inside = 0;
        for (glm::vec2 p : path) {
            if (closestPointOnPolyline(e.path, p).distance < e.width * 0.5f + 1.5f) {
                if (++inside > 6) {
                    c.reason = "Gleis zu lange auf einer Straße (nur quer darüber: Bahnübergang)";
                    return c;
                }
            } else {
                inside = 0;
            }
        }
    }
    c.ok = true;
    return c;
}

void Railway::splitAt(glm::vec2 p) {
    for (auto& [id, t] : m_tracks) {
        if (glm::distance(t.path.front(), p) < kJoin || glm::distance(t.path.back(), p) < kJoin) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(t.path, p);
        if (cp.distance > kJoin) {
            continue;
        }
        const float len = polylineLength(t.path);
        Polyline a = piece(t.path, 0.0f, cp.arcLength);
        Polyline b = piece(t.path, cp.arcLength, len);
        if (polylineLength(a) < 1.0f || polylineLength(b) < 1.0f) {
            continue;
        }
        t.path = std::move(a);
        const uint32_t nid = m_nextId++;
        m_tracks[nid] = RailTrack{nid, std::move(b)};
        return; // nur eins (map wurde verändert)
    }
}

uint32_t Railway::addTrack(const std::vector<glm::vec2>& clickPoints, const std::vector<bool>& sharp) {
    Polyline path = samplePath(clickPoints, sharp, kStep);
    if (path.size() < 2 || polylineLength(path) < 8.0f) {
        return 0;
    }
    splitAt(path.front());
    splitAt(path.back());
    const uint32_t id = m_nextId++;
    m_tracks[id] = RailTrack{id, std::move(path)};
    ++m_version;
    return id;
}

uint32_t Railway::trackNear(glm::vec2 p, float radius) const {
    uint32_t best = 0;
    float bd = radius;
    for (const auto& [id, t] : m_tracks) {
        const ClosestPoint cp = closestPointOnPolyline(t.path, p);
        if (cp.distance < bd) {
            bd = cp.distance;
            best = id;
        }
    }
    return best;
}

bool Railway::removeTrack(uint32_t id) {
    if (m_tracks.erase(id) == 0) {
        return false;
    }
    ++m_version;
    return true;
}

// ---------------------------------------------------------------------------
// Wege durchs Gleisnetz
// ---------------------------------------------------------------------------
bool Railway::routeBetween(glm::vec2 a, glm::vec2 b, Polyline& out) const {
    out.clear();
    // Gleis + Lage von a und b
    uint32_t ta = 0;
    uint32_t tb = 0;
    float sa = 0.0f;
    float sb = 0.0f;
    float da = 3.0f;
    float db = 3.0f;
    for (const auto& [id, t] : m_tracks) {
        const ClosestPoint ca = closestPointOnPolyline(t.path, a);
        if (ca.distance < da) {
            da = ca.distance;
            ta = id;
            sa = ca.arcLength;
        }
        const ClosestPoint cb = closestPointOnPolyline(t.path, b);
        if (cb.distance < db) {
            db = cb.distance;
            tb = id;
            sb = cb.arcLength;
        }
    }
    if (ta == 0 || tb == 0) {
        return false;
    }
    if (ta == tb) {
        out = piece(m_tracks.at(ta).path, sa, sb);
        return out.size() >= 2;
    }
    // Knoten = Gleisenden (zusammengelegt). Dijkstra über Enden.
    std::vector<glm::vec2> nodes;
    auto nodeOf = [&](glm::vec2 p) {
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (glm::distance(nodes[i], p) < kJoin) {
                return static_cast<int>(i);
            }
        }
        nodes.push_back(p);
        return static_cast<int>(nodes.size()) - 1;
    };
    struct Arc {
        int to;
        uint32_t track;
        bool forward;
        float len;
    };
    std::vector<std::vector<Arc>> adj;
    std::map<uint32_t, std::pair<int, int>> ends;
    for (const auto& [id, t] : m_tracks) {
        const int n0 = nodeOf(t.path.front());
        const int n1 = nodeOf(t.path.back());
        ends[id] = {n0, n1};
    }
    adj.resize(nodes.size());
    for (const auto& [id, t] : m_tracks) {
        const auto [n0, n1] = ends[id];
        const float len = polylineLength(t.path);
        adj[static_cast<size_t>(n0)].push_back({n1, id, true, len});
        adj[static_cast<size_t>(n1)].push_back({n0, id, false, len});
    }
    const float lenA = polylineLength(m_tracks.at(ta).path);
    const float lenB = polylineLength(m_tracks.at(tb).path);
    std::vector<float> dist(nodes.size(), 1e30f);
    std::vector<int> prevNode(nodes.size(), -1);
    std::vector<Arc> prevArc(nodes.size(), Arc{-1, 0, true, 0.0f});
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> q;
    const auto [a0, a1] = ends[ta];
    dist[static_cast<size_t>(a0)] = sa;
    dist[static_cast<size_t>(a1)] = std::min(dist[static_cast<size_t>(a1)], lenA - sa);
    q.push({dist[static_cast<size_t>(a0)], a0});
    q.push({dist[static_cast<size_t>(a1)], a1});
    while (!q.empty()) {
        const auto [d, u] = q.top();
        q.pop();
        if (d > dist[static_cast<size_t>(u)]) {
            continue;
        }
        for (const Arc& e : adj[static_cast<size_t>(u)]) {
            if (e.track == ta || e.track == tb) {
                continue;
            }
            const float nd = d + e.len;
            if (nd < dist[static_cast<size_t>(e.to)]) {
                dist[static_cast<size_t>(e.to)] = nd;
                prevNode[static_cast<size_t>(e.to)] = u;
                prevArc[static_cast<size_t>(e.to)] = e;
                q.push({nd, e.to});
            }
        }
    }
    const auto [b0, b1] = ends[tb];
    const float viaB0 = dist[static_cast<size_t>(b0)] + sb;
    const float viaB1 = dist[static_cast<size_t>(b1)] + (lenB - sb);
    const int endNode = viaB0 <= viaB1 ? b0 : b1;
    if (std::min(viaB0, viaB1) > 1e29f) {
        return false;
    }
    // Kette der Knoten zurückverfolgen
    std::vector<int> chain{endNode};
    std::vector<Arc> arcs;
    for (int n = endNode; prevNode[static_cast<size_t>(n)] >= 0; n = prevNode[static_cast<size_t>(n)]) {
        arcs.push_back(prevArc[static_cast<size_t>(n)]);
        chain.push_back(prevNode[static_cast<size_t>(n)]);
    }
    std::reverse(chain.begin(), chain.end());
    std::reverse(arcs.begin(), arcs.end());
    const int startNode = chain.front();
    append(out, piece(m_tracks.at(ta).path, sa, startNode == a0 ? 0.0f : lenA));
    for (const Arc& e : arcs) {
        const Polyline& p = m_tracks.at(e.track).path;
        append(out, e.forward ? p : Polyline(p.rbegin(), p.rend()));
    }
    append(out, piece(m_tracks.at(tb).path, endNode == b0 ? 0.0f : lenB, sb));
    return out.size() >= 2;
}

// ---------------------------------------------------------------------------
// Bahnhöfe und Linien
// ---------------------------------------------------------------------------
uint32_t Railway::stationAt(const LotCollection& lots, glm::vec2 p) {
    for (const auto& [id, lot] : lots.lots()) {
        if (isTrainStation(lot.civic) && pointInPolygon(lot.outline, p)) {
            return id;
        }
    }
    return 0;
}

std::optional<glm::vec2> Railway::stationStop(const LotCollection& lots, uint32_t station) const {
    const Lot* lot = lots.lot(station);
    if (!lot || !isTrainStation(lot->civic) || lot->outline.empty()) {
        return std::nullopt;
    }
    glm::vec2 c(0.0f);
    for (glm::vec2 q : lot->outline) {
        c += q / static_cast<float>(lot->outline.size());
    }
    std::optional<glm::vec2> best;
    float bd = 40.0f;
    for (const auto& [id, t] : m_tracks) {
        const ClosestPoint cp = closestPointOnPolyline(t.path, c);
        if (cp.distance < bd) {
            bd = cp.distance;
            best = cp.point;
        }
    }
    return best;
}

uint32_t Railway::addLine(std::vector<uint32_t> stations) {
    if (stations.size() < 2) {
        return 0;
    }
    std::vector<bool> used(kLineColors, false);
    for (const auto& [id, l] : m_lines) {
        used[static_cast<size_t>(l.color % kLineColors)] = true;
    }
    int color = 0;
    while (color < kLineColors - 1 && used[static_cast<size_t>(color)]) {
        ++color;
    }
    const uint32_t id = m_nextId++;
    m_lines[id] = TrainLine{id, std::move(stations), color};
    ++m_version;
    return id;
}

bool Railway::removeLine(uint32_t id) {
    if (m_lines.erase(id) == 0) {
        return false;
    }
    m_trains.erase(id);
    ++m_version;
    return true;
}

int Railway::trainsOn(uint32_t line) const { return m_trains.count(line) != 0 ? 1 : 0; }

Polyline Railway::beyond(glm::vec2 from, glm::vec2 dir) const {
    const RailTrack* best = nullptr;
    float s = 0.0f;
    float bd = 3.0f;
    for (const auto& [id, t] : m_tracks) {
        const ClosestPoint cp = closestPointOnPolyline(t.path, from);
        if (cp.distance < bd) {
            bd = cp.distance;
            best = &t;
            s = cp.arcLength;
        }
    }
    if (best == nullptr) {
        return {};
    }
    glm::vec2 p;
    glm::vec2 d;
    pointAt(best->path, s, p, d);
    const float len = polylineLength(best->path);
    const float to = glm::dot(d, dir) > 0.0f ? std::min(len, s + kTrainLen * 0.5f) : std::max(0.0f, s - kTrainLen * 0.5f);
    return std::abs(to - s) < 0.5f ? Polyline{} : piece(best->path, s, to);
}

bool Railway::buildTrainPath(const LotCollection& lots, const TrainLine& line, Train& t) const {
    std::vector<glm::vec2> pts;
    for (uint32_t s : line.stations) {
        const auto p = stationStop(lots, s);
        if (!p) {
            return false;
        }
        pts.push_back(*p);
    }
    t.path.clear();
    t.stops.clear();
    t.stops.push_back(0.0f);
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        Polyline leg;
        if (!routeBetween(pts[i], pts[i + 1], leg)) {
            return false;
        }
        append(t.path, leg);
        t.stops.push_back(polylineLength(t.path));
    }
    if (t.path.size() < 2) {
        return false;
    }
    // Gleis geht hinter dem Endbahnhof weiter: bis zur halben Zuglänge mitnehmen, damit der Zug mittig am Bahnsteig hält
    const Polyline before = beyond(t.path[0], t.path[0] - t.path[1]);
    const Polyline after = beyond(t.path.back(), t.path.back() - t.path[t.path.size() - 2]);
    if (before.size() >= 2) {
        const float extra = polylineLength(before);
        Polyline full(before.rbegin(), before.rend());
        append(full, t.path);
        t.path = std::move(full);
        for (float& s : t.stops) {
            s += extra;
        }
    }
    append(t.path, after);
    return polylineLength(t.path) > kTrainLen + 5.0f;
}

void Railway::restore(std::map<uint32_t, RailTrack> tracks, std::map<uint32_t, TrainLine> lines) {
    m_tracks = std::move(tracks);
    m_lines = std::move(lines);
    m_trains.clear();
    m_nextId = 1;
    for (const auto& [id, t] : m_tracks) {
        m_nextId = std::max(m_nextId, id + 1);
    }
    for (const auto& [id, l] : m_lines) {
        m_nextId = std::max(m_nextId, id + 1);
    }
    ++m_version;
}

// ---------------------------------------------------------------------------
// Bahnübergänge
// ---------------------------------------------------------------------------
void Railway::rebuildCrossings(const RoadNetwork& roads) {
    m_crossings.clear();
    for (const auto& [tid, t] : m_tracks) {
        for (size_t i = 0; i + 1 < t.path.size(); ++i) {
            for (const auto& [eid, e] : roads.edges()) {
                if (!isCarRoad(e.type)) {
                    continue;
                }
                for (size_t j = 0; j + 1 < e.path.size(); ++j) {
                    float u = 0.0f;
                    float v = 0.0f;
                    if (!segmentIntersection(t.path[i], t.path[i + 1], e.path[j], e.path[j + 1], u, v)) {
                        continue;
                    }
                    RailCrossing c;
                    c.edge = eid;
                    c.pos = glm::mix(t.path[i], t.path[i + 1], u);
                    c.along = glm::normalize(e.path[j + 1] - e.path[j]);
                    c.rail = glm::normalize(t.path[i + 1] - t.path[i]);
                    c.half = e.width * 0.5f;
                    c.y = roads.heightOnEdge(eid, closestPointOnPolyline(e.path, c.pos).arcLength) + RoadNetwork::kRoadHeight;
                    bool dup = false;
                    for (const RailCrossing& o : m_crossings) {
                        dup = dup || glm::distance(o.pos, c.pos) < 3.0f;
                    }
                    if (!dup) {
                        m_crossings.push_back(c);
                    }
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------
void Railway::update(float dt, const LotCollection& lots, const RoadNetwork& roads, Traffic& traffic) {
    const uint32_t key = m_version * 7919u + roads.version() * 31u;
    if (key != m_crossingsFor) {
        m_crossingsFor = key;
        rebuildCrossings(roads);
        ++m_crossingsVersion;
        std::vector<Traffic::Barrier> bars;
        for (const RailCrossing& c : m_crossings) {
            bars.push_back({c.edge, c.pos, 3.5f});
        }
        traffic.setBarriers(std::move(bars));
        ++m_barrierVersion;
    }

    // Nachfrage je Bahnhof
    m_demandTimer -= dt;
    if (m_demandTimer <= 0.0f) {
        m_demandTimer = 5.0f;
        m_demand.clear();
        for (const auto& [lid, line] : m_lines) {
            for (uint32_t sid : line.stations) {
                const auto stop = stationStop(lots, sid);
                if (!stop || m_demand.count(sid) != 0) {
                    continue;
                }
                const float people = Transit::residentsNear(lots, *stop, kStationRadius);
                m_demand[sid] = people * 0.025f * Transit::testDemand;
            }
        }
    }
    for (auto& [sid, perMin] : m_demand) {
        m_waiting[sid] = std::min(kMaxWaiting, m_waiting[sid] + perMin * dt / 60.0f);
    }

    // Züge: je Linie einer, pendelt zwischen den Endbahnhöfen
    for (auto it = m_trains.begin(); it != m_trains.end();) {
        it = m_lines.count(it->first) == 0 ? m_trains.erase(it) : std::next(it);
    }
    for (auto& [lid, line] : m_lines) {
        Train& t = m_trains[lid];
        if (t.pathFor != m_version) {
            t.line = lid;
            t.pathFor = m_version;
            if (!buildTrainPath(lots, line, t)) {
                t.path.clear();
                continue;
            }
            t.dir = 1;
            t.s = kTrainLen;
            t.v = 0.0f;
            t.dwell = 0.0f;
            t.nextStop = 0;
        }
        if (t.path.size() < 2) {
            continue;
        }
        const float len = polylineLength(t.path);
        const int n = static_cast<int>(t.stops.size());
        // Ziel der Zugspitze: Zug mittig am Bahnsteig, aber ganz auf der Strecke
        float target = t.stops[static_cast<size_t>(t.nextStop)] + static_cast<float>(t.dir) * kTrainLen * 0.5f;
        target = t.dir > 0 ? std::clamp(target, kTrainLen, len) : std::clamp(target, 0.0f, len - kTrainLen);
        const float remain = (target - t.s) * static_cast<float>(t.dir);
        if (t.dwell > 0.0f) {
            t.dwell -= dt;
            if (t.dwell <= 0.0f) { // weiter: nächster Halt, an den Enden wenden
                int next = t.nextStop + t.dir;
                if (next < 0 || next >= n) {
                    t.dir = -t.dir;
                    t.s -= static_cast<float>(-t.dir) * kTrainLen; // Spitze ist jetzt das andere Ende
                    next = t.nextStop + t.dir;
                }
                t.nextStop = std::clamp(next, 0, n - 1);
            }
            continue;
        }
        if (remain < 0.3f) {
            t.v = 0.0f;
            t.s = target;
            t.dwell = kDwell;
            if (const Lot* sl = lots.lot(line.stations[static_cast<size_t>(t.nextStop)]); sl && !sl->outline.empty()) {
                glm::vec2 c(0.0f);
                for (glm::vec2 q : sl->outline) {
                    c += q / static_cast<float>(sl->outline.size());
                }
                t.doorTo = c;
            }
            // Fahrgäste
            const uint32_t sid = line.stations[static_cast<size_t>(t.nextStop)];
            t.exits = t.onboard * 0.5f;
            t.onboard *= 0.5f;
            float& wait = m_waiting[sid];
            const float board = std::floor(std::min(wait, kSeats - t.onboard));
            if (board > 0.0f) {
                wait -= board;
                t.onboard += board;
                line.riders += board;
                const Lot* st = lots.lot(sid);
                m_income += static_cast<double>(board * kFare * Transit::depotQuality(st ? st->civicLevel : 1));
            }
            continue;
        }
        const float vBrake = std::sqrt(2.0f * kBrake * remain);
        t.v = std::min({kMaxSpeed, vBrake, t.v + kAccel * dt});
        t.s += static_cast<float>(t.dir) * std::min(t.v * dt, remain);
    }

    // Schranken: zu, wenn ein Zug in der Nähe ist (vorn 90 m, hinten bis er durch ist)
    std::vector<uint8_t> closed(m_crossings.size(), 0);
    for (size_t c = 0; c < m_crossings.size(); ++c) {
        for (const auto& [lid, t] : m_trains) {
            if (t.path.size() < 2) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(t.path, m_crossings[c].pos);
            if (cp.distance > 3.0f) {
                continue;
            }
            const float rel = (cp.arcLength - t.s) * static_cast<float>(t.dir); // >0: voraus
            if (rel < 90.0f && rel > -kTrainLen - 6.0f) {
                closed[c] = 1;
            }
        }
        if ((closed[c] != 0) != m_crossings[c].closed) {
            m_crossings[c].closed = closed[c] != 0;
            ++m_barrierVersion;
        }
    }
    traffic.setBarrierClosed(std::move(closed));
}

std::vector<std::pair<uint32_t, float>> Railway::waitingAt() const {
    std::vector<std::pair<uint32_t, float>> out;
    for (const auto& [sid, perMin] : m_demand) {
        const auto it = m_waiting.find(sid);
        out.emplace_back(sid, it == m_waiting.end() ? 0.0f : it->second);
    }
    return out;
}

float Railway::exiting(uint32_t viewId) const {
    const auto it = m_trains.find((viewId - kCoachId) / 8u);
    return it == m_trains.end() ? 0.0f : it->second.exits / static_cast<float>(kCoaches);
}

void Railway::appendViews(std::vector<VehicleView>& out) const {
    static const int loco = vehicleModelIndex("train_loco");
    static const int coach = vehicleModelIndex("train_coach");
    for (const auto& [lid, t] : m_trains) {
        if (t.path.size() < 2) {
            continue;
        }
        const auto lit = m_lines.find(lid);
        const int pal = std::max(0, vehiclePaletteIndex(lit != m_lines.end() && lit->second.color % 2 == 1 ? "Bus blau-weiß" : "Bus rot"));
        // Wagen von der Lok (Ende in +Richtung der Strecke = dort, wo dir=+1 hinfährt) aus
        const float head = t.dir > 0 ? t.s : t.s + kTrainLen; // vorderes Ende in Streckenrichtung
        float s = head;
        for (int k = 0; k <= kCoaches + 1; ++k) {
            const bool isLoco = k == 0 || k == kCoaches + 1;
            const float l = isLoco ? kLocoLen : kCoachLen;
            glm::vec2 pf;
            glm::vec2 pb;
            glm::vec2 d;
            pointAt(t.path, s - 1.5f, pf, d);
            pointAt(t.path, s - l + 1.5f, pb, d);
            glm::vec2 fwd = pf - pb;
            fwd = glm::length(fwd) > 1e-3f ? glm::normalize(fwd) : d;
            const glm::vec2 c = (pf + pb) * 0.5f;
            if (k == kCoaches + 1) { // die zweite Lok schaut in die Gegenrichtung
                std::swap(pf, pb);
                fwd = -fwd;
            }
            const float yf = railTop(pf, fwd) + 0.06f; // Wagen neigt sich mit dem Gleis (Rampen am Bahnübergang)
            const float yb = railTop(pb, fwd) + 0.06f;
            const float y = (yf + yb) * 0.5f;
            VehicleView v;
            v.kind = VehicleKind::Bus;
            v.model = isLoco ? loco : coach;
            v.parked = isLoco && (k == 0) != (t.dir > 0); // hintere Lok: Licht aus
            v.palette = pal;
            v.length = l;
            v.width = 2.8f;
            const glm::vec3 f(fwd.x, 0.0f, fwd.y);
            const glm::vec3 r(-fwd.y, 0.0f, fwd.x); // rechts (Blick nach +Z: rechts = -X)
            v.forward = f;
            v.right = -r;
            glm::mat4 m(1.0f);
            m[0] = glm::vec4(glm::cross(glm::vec3(0, 1, 0), f), 0.0f);
            const glm::vec3 slope = glm::normalize(f + glm::vec3(0.0f, (yf - yb) / std::max(1.0f, glm::distance(pf, pb)), 0.0f));
            m[1] = glm::vec4(glm::cross(slope, glm::vec3(m[0])), 0.0f);
            m[2] = glm::vec4(slope, 0.0f);
            m[3] = glm::vec4(c.x, y, c.y, 1.0f);
            v.transform = m;
            v.speed = t.v;
            if (!isLoco && t.dwell > 0.0f) { // Türen zum Bahnsteig hin
                v.doorsOpen = std::clamp(std::min((kDwell - t.dwell) / 1.2f, t.dwell / 1.2f), 0.0f, 1.0f);
                v.doorSide = glm::dot(t.doorTo - c, glm::vec2(m[0].x, m[0].z)) >= 0.0f ? 1.0f : -1.0f;
            }
            v.id = kCoachId + lid * 8u + static_cast<uint32_t>(k);
            out.push_back(v);
            s -= l + kGap;
        }
    }
}

// ---------------------------------------------------------------------------
// Anzeige: Gleise (Schotter, Schwellen, Schienen), Bahnübergänge mit Schranken
// ---------------------------------------------------------------------------
MeshData Railway::buildMesh() const {
    MeshData mesh;
    const glm::vec3 ballast(0.48f, 0.45f, 0.42f);
    const glm::vec3 sleeper(0.32f, 0.24f, 0.18f);
    const glm::vec3 steel(0.45f, 0.46f, 0.48f);
    auto onRoad = [&](glm::vec2 p) {
        for (const RailCrossing& c : m_crossings) {
            if (glm::distance(c.pos, p) < c.half + 1.5f) {
                return true;
            }
        }
        return false;
    };
    for (const auto& [id, t] : m_tracks) {
        // in kurze Stücke teilen: Höhe und Bahnübergang werden je Stück bestimmt
        Polyline fine;
        for (size_t i = 0; i + 1 < t.path.size(); ++i) {
            const int n = std::max(1, static_cast<int>(std::ceil(glm::distance(t.path[i], t.path[i + 1]) / 1.4f)));
            for (int k = 0; k < n; ++k) {
                fine.push_back(glm::mix(t.path[i], t.path[i + 1], static_cast<float>(k) / static_cast<float>(n)));
            }
        }
        if (!t.path.empty()) {
            fine.push_back(t.path.back());
        }
        for (size_t i = 0; i + 1 < fine.size(); ++i) {
            const glm::vec2 a = fine[i];
            const glm::vec2 b = fine[i + 1];
            const float d = glm::distance(a, b);
            if (d < 0.01f) {
                continue;
            }
            const glm::vec2 dir = (b - a) / d;
            const glm::vec2 m = (a + b) * 0.5f;
            const float g = ground(m);
            const bool road = onRoad(m);
            const float yTop = railTop(m, dir);
            const float ya = railTop(a, dir);
            const float yb = railTop(b, dir);
            const glm::vec2 r = rightOf(dir);
            const glm::vec3 side(r.x, 0.0f, r.y);
            const auto at = [&](glm::vec2 p, float h) { // Höhe folgt der Steigung des Stücks
                return glm::vec3(p.x, glm::mix(ya, yb, std::clamp(glm::dot(p - a, dir) / d, 0.0f, 1.0f)) + h, p.y);
            };
            if (!road) {
                // Schotterbett: Damm mit schrägen Flanken, oben Schwellen, die nur halb herausschauen
                const float base = std::min(g - yTop - 0.08f, -0.06f);
                parts::extrude(mesh, {{-1.55f + base * 0.8f, base}, {1.55f - base * 0.8f, base}, {1.55f, -0.02f}, {1.35f, 0.0f}, {-1.35f, 0.0f}, {-1.55f, -0.02f}},
                               at(a - dir * 0.05f, 0.0f), at(b + dir * 0.05f, 0.0f), side, ballast, Material::CarPaint, false);
                const int sleepers = std::max(1, static_cast<int>(std::lround(d / 0.65f)));
                for (int k = 0; k < sleepers; ++k) {
                    const glm::vec2 q = a + dir * (d * (static_cast<float>(k) + 0.5f) / static_cast<float>(sleepers));
                    parts::extrude(mesh, {{-0.13f, -0.06f}, {0.13f, -0.06f}, {0.10f, 0.045f}, {-0.10f, 0.045f}}, at(q - r * 1.28f, 0.0f), at(q + r * 1.28f, 0.0f),
                                   glm::vec3(dir.x, 0.0f, dir.y), sleeper, Material::CarPaint);
                    for (float s : {-0.72f, 0.72f}) { // Schienenbefestigung
                        addOriented(mesh, q + r * s, dir, {0.16f, 0.035f, 0.26f}, yTop + 0.04f, steel * 0.55f, Material::CarPaint);
                    }
                }
            } else {
                // Übergang: Gummiplatten zwischen und neben den Schienen
                addOriented(mesh, m, dir, {d + 0.05f, 0.05f, 1.24f}, yTop + 0.035f, glm::vec3(0.17f, 0.17f, 0.18f), Material::CarPaint);
                for (float s : {-1.18f, 1.18f}) {
                    addOriented(mesh, m + r * s, dir, {d + 0.05f, 0.05f, 0.72f}, yTop + 0.035f, glm::vec3(0.17f, 0.17f, 0.18f), Material::CarPaint);
                }
            }
            // Schiene: breiter Fuß, Steg, blanker Kopf
            for (float s : {-0.72f, 0.72f}) {
                const glm::vec2 e = dir * 0.025f;
                parts::extrude(mesh, {{-0.075f, 0.0f}, {0.075f, 0.0f}, {0.02f, 0.03f}, {-0.02f, 0.03f}}, at(a + r * s - e, 0.045f), at(b + r * s + e, 0.045f), side,
                               steel * 0.6f, Material::CarPaint, false);
                addOriented(mesh, m + r * s, dir, {d + 0.05f, 0.06f, 0.028f}, yTop + 0.06f, steel * 0.6f, Material::CarPaint);
                parts::extrude(mesh, {{-0.036f, -0.025f}, {0.036f, -0.025f}, {0.036f, 0.008f}, {0.022f, 0.02f}, {-0.022f, 0.02f}, {-0.036f, 0.008f}},
                               at(a + r * s - e, 0.10f), at(b + r * s + e, 0.10f), side, steel * 1.45f, Material::CarPaint, false);
            }
        }
    }
    return mesh;
}

// Bahnübergänge: Andreaskreuz + Schranke je Straßenseite (Schranke zu = waagerecht über der Fahrbahn)
MeshData Railway::buildBarriers(const RoadNetwork& roads) const {
    MeshData mesh;
    const glm::vec3 steel(0.45f, 0.46f, 0.48f);
    auto roadY = [&](glm::vec2 p) {
        float best = 1e30f;
        float y = ground(p);
        for (const auto& [eid, e] : roads.edges()) {
            if (!isCarRoad(e.type)) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(e.path, p);
            if (cp.distance < best) {
                best = cp.distance;
                y = roads.heightOnEdge(eid, cp.arcLength) + RoadNetwork::kRoadHeight;
            }
        }
        return y;
    };
    const glm::vec3 red(0.85f, 0.12f, 0.10f);
    const glm::vec3 white(0.95f, 0.95f, 0.93f);
    for (const RailCrossing& c : m_crossings) {
        const float y = roadY(c.pos);
        const glm::vec2 across = rightOf(c.along);
        for (int side : {-1, 1}) {
            // Schranke steht vor dem Gleis, rechts der ankommenden Fahrspur
            const glm::vec2 base = c.pos - c.along * (static_cast<float>(side) * 4.5f) - across * (static_cast<float>(side) * (c.half + 0.8f));
            const float sd = static_cast<float>(side);
            const glm::vec3 black(0.09f, 0.09f, 0.10f);
            // Punkt am Übergang: a = zum ankommenden Auto hin, b = zur Fahrbahnmitte hin
            const auto at = [&](float a, float b, float h) {
                const glm::vec2 q = base - c.along * (sd * a) + across * (sd * b);
                return glm::vec3(q.x, y + h, q.y);
            };
            // Antriebsgehäuse auf Betonsockel
            addOriented(mesh, base, c.along, {0.62f, 0.16f, 0.62f}, y - 0.04f, glm::vec3(0.62f), Material::Stone);
            addOriented(mesh, base, c.along, {0.36f, 0.95f, 0.40f}, y + 0.10f, glm::vec3(0.70f, 0.72f, 0.74f), Material::CarPaint);
            addOriented(mesh, base, c.along, {0.42f, 0.05f, 0.46f}, y + 1.05f, glm::vec3(0.45f, 0.47f, 0.50f), Material::Paint);
            // Mast mit Andreaskreuz (zwei gekreuzte Balken, rote Spitzen) und Blinklichtern auf schwarzer Tafel
            parts::rod(mesh, at(0.42f, -0.10f, -0.05f), at(0.42f, -0.10f, 3.05f), 0.05f, 0.05f, white * 0.85f, Material::CarPaint, 12);
            for (float q : {-1.0f, 1.0f}) {
                const glm::vec3 lo = at(0.50f + 0.012f * q, -0.10f - 0.46f * q, 2.38f);
                const glm::vec3 hi = at(0.50f + 0.012f * q, -0.10f + 0.46f * q, 2.98f);
                const glm::vec3 fwd = at(0.0f, 0.0f, 0.0f) - at(1.0f, 0.0f, 0.0f);
                const std::vector<glm::vec2> board = {{-0.012f, -0.075f}, {0.012f, -0.075f}, {0.012f, 0.075f}, {-0.012f, 0.075f}};
                parts::extrude(mesh, board, glm::mix(lo, hi, 0.24f), glm::mix(lo, hi, 0.76f), fwd, white, Material::CarPaint);
                parts::extrude(mesh, board, lo, glm::mix(lo, hi, 0.24f), fwd, red, Material::CarPaint);
                parts::extrude(mesh, board, glm::mix(lo, hi, 0.76f), hi, fwd, red, Material::CarPaint);
            }
            addOriented(mesh, base - c.along * (sd * 0.50f) - across * (sd * 0.10f), across, {0.62f, 0.30f, 0.05f}, y + 1.86f, black, Material::CarPaint);
            for (float q : {-0.16f, 0.16f}) {
                const bool lit = c.closed;
                parts::rod(mesh, at(0.50f, -0.10f + q, 2.01f), at(0.56f, -0.10f + q, 2.01f), 0.095f, 0.095f, lit ? glm::vec3(1.0f, 0.16f, 0.10f) : red * 0.35f,
                           lit ? Material::Emissive : Material::Glass, 18);
                parts::rod(mesh, at(0.53f, -0.10f + q, 2.115f), at(0.68f, -0.10f + q, 2.095f), 0.05f, 0.035f, black, Material::CarPaint, 8); // Blende
            }
            // Schrankenbaum: rot-weiß geringelt, schlanker werdend, Gegengewicht; offen steht er schräg nach oben
            const float armLen = c.half + 0.6f;
            const float ang = c.closed ? 0.0f : 1.36f;
            const auto arm = [&](float l) { return at(-0.02f, l * std::cos(ang), 0.92f + l * std::sin(ang)); };
            constexpr int kRings = 10;
            for (int k = 0; k < kRings; ++k) {
                const float l0 = armLen * static_cast<float>(k) / kRings;
                const float l1 = armLen * static_cast<float>(k + 1) / kRings;
                parts::rod(mesh, arm(l0), arm(l1), 0.062f - 0.0028f * static_cast<float>(k), 0.062f - 0.0028f * static_cast<float>(k + 1), k % 2 == 0 ? red : white,
                           Material::CarPaint, 10);
            }
            parts::beam(mesh, arm(-0.75f), arm(0.10f), 0.09f, 0.11f, glm::vec3(0.45f, 0.47f, 0.50f), Material::CarPaint);
            parts::beam(mesh, arm(-0.95f), arm(-0.55f), 0.26f, 0.24f, black, Material::CarPaint);
            parts::rod(mesh, at(-0.24f, 0.0f, 0.92f), at(0.20f, 0.0f, 0.92f), 0.10f, 0.10f, black, Material::CarPaint, 14);
            parts::rod(mesh, arm(armLen), arm(armLen + 0.05f), 0.05f, 0.05f, c.closed ? glm::vec3(1.0f, 0.2f, 0.12f) : red, c.closed ? Material::Emissive : Material::CarPaint, 10);
        }
    }
    return mesh;
}

} // namespace tt
