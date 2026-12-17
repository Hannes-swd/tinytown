#include "game/Railway.h"

#include "city/Civic.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "city/Terrain.h"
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
constexpr float kTrainLen = kLocoLen + kCoaches * (kCoachLen + kGap);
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
    return t.path.size() >= 2 && t.stops.back() > kTrainLen + 5.0f;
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
                float people = 0.0f;
                for (const auto& [id, lot] : lots.lots()) {
                    if (lot.civic != CivicType::None) {
                        continue;
                    }
                    for (const LotLayout::House& h : lot.layout.houses) {
                        const float d = glm::distance(h.center, *stop);
                        if (d < kStationRadius) {
                            const float residents = 4.0f * h.halfSize.x * h.halfSize.y * static_cast<float>(h.floors) / 35.0f;
                            people += residents * (1.0f - d / kStationRadius);
                        }
                    }
                }
                m_demand[sid] = people * 0.025f;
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
        const float len = t.stops.back();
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
        for (int k = 0; k <= kCoaches; ++k) {
            const float l = k == 0 ? kLocoLen : kCoachLen;
            glm::vec2 pf;
            glm::vec2 pb;
            glm::vec2 d;
            pointAt(t.path, s - 1.5f, pf, d);
            pointAt(t.path, s - l + 1.5f, pb, d);
            glm::vec2 fwd = pf - pb;
            fwd = glm::length(fwd) > 1e-3f ? glm::normalize(fwd) : d;
            const glm::vec2 c = (pf + pb) * 0.5f;
            const float y = ground(c) + kRailY;
            VehicleView v;
            v.kind = VehicleKind::Bus;
            v.model = k == 0 ? loco : coach;
            v.palette = pal;
            v.length = l;
            v.width = 2.8f;
            const glm::vec3 f(fwd.x, 0.0f, fwd.y);
            const glm::vec3 r(-fwd.y, 0.0f, fwd.x); // rechts (Blick nach +Z: rechts = -X)
            v.forward = f;
            v.right = -r;
            glm::mat4 m(1.0f);
            m[0] = glm::vec4(glm::cross(glm::vec3(0, 1, 0), f), 0.0f);
            m[1] = glm::vec4(0, 1, 0, 0);
            m[2] = glm::vec4(f, 0.0f);
            m[3] = glm::vec4(c.x, y, c.y, 1.0f);
            v.transform = m;
            v.speed = t.v;
            if (k > 0 && t.dwell > 0.0f) { // Türen zum Bahnsteig hin
                v.doorsOpen = std::clamp(std::min((kDwell - t.dwell) / 1.2f, t.dwell / 1.2f), 0.0f, 1.0f);
                v.doorSide = glm::dot(t.doorTo - c, glm::vec2(m[0].x, m[0].z)) >= 0.0f ? 1.0f : -1.0f;
            }
            v.id = 0x7f000000u + lid * 8u + static_cast<uint32_t>(k);
            out.push_back(v);
            s -= l + kGap;
        }
    }
}

// ---------------------------------------------------------------------------
// Anzeige: Gleise (Schotter, Schwellen, Schienen), Bahnübergänge mit Schranken
// ---------------------------------------------------------------------------
MeshData Railway::buildMesh(const RoadNetwork& roads) const {
    MeshData mesh;
    const glm::vec3 ballast(0.48f, 0.45f, 0.42f);
    const glm::vec3 sleeper(0.32f, 0.24f, 0.18f);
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
    auto onRoad = [&](glm::vec2 p) {
        for (const RailCrossing& c : m_crossings) {
            if (glm::distance(c.pos, p) < c.half + 1.5f) {
                return true;
            }
        }
        return false;
    };
    for (const auto& [id, t] : m_tracks) {
        const Polyline fine = t.path;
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
            const float yTop = road ? roadY(m) : g + kRailY - 0.06f;
            if (!road) {
                addOriented(mesh, m, dir, {d + 0.1f, yTop - g + 0.05f, 3.2f}, g - 0.05f, ballast, Material::CarPaint); // Schotter: ohne Schnee, sonst unsichtbar
                for (float k = 0.3f; k < d; k += 0.65f) { // Schwellen
                    addOriented(mesh, a + dir * k, dir, {0.25f, 0.08f, 2.5f}, yTop - 0.02f, sleeper, Material::CarPaint);
                }
            }
            const glm::vec2 r = rightOf(dir);
            for (float s : {-0.72f, 0.72f}) {
                addOriented(mesh, m + r * s, dir, {d + 0.05f, 0.12f, 0.07f}, yTop, steel, Material::CarPaint);
            }
        }
    }
    // Bahnübergänge: Andreaskreuz + Schranke je Straßenseite (Schranke zu = waagerecht über der Fahrbahn)
    const glm::vec3 red(0.85f, 0.12f, 0.10f);
    const glm::vec3 white(0.95f, 0.95f, 0.93f);
    for (const RailCrossing& c : m_crossings) {
        const float y = roadY(c.pos);
        const glm::vec2 across = rightOf(c.along);
        for (int side : {-1, 1}) {
            // Schranke steht vor dem Gleis, rechts der ankommenden Fahrspur
            const glm::vec2 base = c.pos - c.along * (static_cast<float>(side) * 4.5f) - across * (static_cast<float>(side) * (c.half + 0.8f));
            addOriented(mesh, base, c.along, {0.25f, 1.2f, 0.25f}, y, white, Material::Paint);
            addOriented(mesh, base, c.along, {0.12f, 2.3f, 0.12f}, y, white, Material::Metal);
            // Andreaskreuz
            addOriented(mesh, base + c.along * (static_cast<float>(side) * -0.3f), across, {1.1f, 0.12f, 0.06f}, y + 2.15f, red, Material::Paint);
            const float armLen = c.half + 0.6f;
            if (c.closed) {
                const glm::vec2 mid = base + across * (static_cast<float>(side) * armLen * 0.5f);
                addOriented(mesh, mid, across, {armLen, 0.1f, 0.1f}, y + 1.0f, white, Material::Paint);
                for (float k = -0.35f; k <= 0.36f; k += 0.35f) {
                    addOriented(mesh, mid + across * (static_cast<float>(side) * k * armLen), across, {armLen * 0.12f, 0.11f, 0.11f}, y + 1.0f, red, Material::Paint);
                }
            } else {
                addOriented(mesh, base + across * 0.05f, c.along, {0.1f, armLen, 0.1f}, y + 1.1f, white, Material::Paint);
            }
        }
    }
    return mesh;
}

} // namespace tt
