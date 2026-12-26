#include "game/Transit.h"

#include "city/Civic.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "game/MeshParts.h"
#include "game/Traffic.h"
#include "game/VehicleCatalog.h"
#include "geometry/Polygon.h"
#include "render/Materials.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

constexpr float kWalkRadius = 300.0f;  // Gehweite zur Haltestelle
constexpr float kBusSeats = 40.0f;
constexpr float kTramSeats = 110.0f; // Straßenbahn: viel mehr Plätze
constexpr float kFare = 2.0f;          // € je Fahrgast (Stufe 1)
constexpr float kMaxWaiting = 30.0f;

glm::vec2 rightOf(glm::vec2 d) { return {-d.y, d.x}; }


// Quader gedreht: Mitte am Boden (c), Richtung entlang (along), Maße (lang, hoch, tief), Unterkante y0
void addOriented(MeshData& mesh, glm::vec2 c, glm::vec2 along, glm::vec3 size, float y0, glm::vec3 color, Material m) {
    const size_t mark = mesh.vertices.size();
    appendOrientedBox(mesh, c, along, rightOf(along), glm::vec2(size.x, size.z) * 0.5f, y0, y0 + size.y, color);
    mesh.setMaterial(mark, materialValue(m));
}

} // namespace

glm::vec3 lineColor(int index) {
    static const glm::vec3 kColors[kLineColors] = {
        {0.90f, 0.20f, 0.18f}, {0.15f, 0.45f, 0.85f}, {0.15f, 0.62f, 0.30f}, {0.95f, 0.70f, 0.10f},
        {0.60f, 0.30f, 0.75f}, {0.95f, 0.45f, 0.10f}, {0.10f, 0.65f, 0.70f}, {0.85f, 0.35f, 0.60f},
    };
    return kColors[((index % kLineColors) + kLineColors) % kLineColors];
}

// ---------------------------------------------------------------------------
// Haltestellen
// ---------------------------------------------------------------------------
std::optional<std::pair<glm::vec2, glm::vec2>> Transit::stopSpot(const RoadNetwork& roads, glm::vec2 p) const {
    float best = 14.0f;
    std::optional<std::pair<glm::vec2, glm::vec2>> out;
    for (const auto& [id, e] : roads.edges()) {
        if (!isCarRoad(e.type) || e.path.size() < 2) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(e.path, p);
        if (cp.distance >= best) {
            continue;
        }
        // nicht direkt an der Kreuzung: Abstand zu den Enden
        float total = 0.0f;
        for (size_t i = 0; i + 1 < e.path.size(); ++i) {
            total += glm::distance(e.path[i], e.path[i + 1]);
        }
        if (cp.arcLength < 12.0f || cp.arcLength > total - 12.0f) {
            continue;
        }
        const size_t k = std::min(cp.segment, e.path.size() - 2);
        glm::vec2 dir = glm::normalize(e.path[k + 1] - e.path[k]);
        bool right = glm::dot(p - cp.point, rightOf(dir)) >= 0.0f;
        if (e.oneWay) {
            right = true; // Einbahnstraße: Haltestelle rechts in Fahrtrichtung
        }
        if (!right) {
            dir = -dir;
        }
        best = cp.distance;
        out = std::make_pair(cp.point + rightOf(dir) * (e.width * 0.5f - 0.3f), dir);
    }
    if (out) {
        for (const auto& [sid, s] : m_stops) {
            if (glm::distance(s.pos, out->first) < 20.0f && glm::dot(s.dir, out->second) > 0.0f) {
                return std::nullopt; // zu nah an einer anderen Haltestelle derselben Richtung
            }
        }
    }
    return out;
}

uint32_t Transit::addStop(const RoadNetwork& roads, glm::vec2 p) {
    const auto spot = stopSpot(roads, p);
    if (!spot) {
        return 0;
    }
    TransitStop s;
    s.id = m_nextId++;
    s.pos = spot->first;
    s.dir = spot->second;
    m_stops[s.id] = s;
    ++m_version;
    return s.id;
}

uint32_t Transit::stopNear(glm::vec2 p, float radius) const {
    uint32_t found = 0;
    float best = radius;
    for (const auto& [id, s] : m_stops) {
        const float d = glm::distance(s.pos, p);
        if (d < best) {
            best = d;
            found = id;
        }
    }
    return found;
}

bool Transit::removeStop(uint32_t id) {
    if (m_stops.erase(id) == 0) {
        return false;
    }
    for (auto& [lid, line] : m_lines) {
        line.stops.erase(std::remove(line.stops.begin(), line.stops.end(), id), line.stops.end());
    }
    ++m_version;
    return true;
}

const TransitStop* Transit::stop(uint32_t id) const {
    const auto it = m_stops.find(id);
    return it == m_stops.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------------------
// Linien
// ---------------------------------------------------------------------------
uint32_t Transit::addLine(uint32_t depot, std::vector<uint32_t> stops) {
    if (depot == 0 || stops.size() < 2) {
        return 0;
    }
    TransitLine l;
    l.id = m_nextId++;
    l.depot = depot;
    l.stops = std::move(stops);
    std::vector<bool> used(kLineColors, false);
    for (const auto& [id, other] : m_lines) {
        used[static_cast<size_t>(other.color % kLineColors)] = true;
    }
    l.color = static_cast<int>(m_lines.size()) % kLineColors;
    for (int c = 0; c < kLineColors; ++c) {
        if (!used[static_cast<size_t>(c)]) {
            l.color = c;
            break;
        }
    }
    m_lines[l.id] = l;
    ++m_version;
    return l.id;
}

bool Transit::removeLine(uint32_t id) {
    if (m_lines.erase(id) == 0) {
        return false;
    }
    ++m_version; // Busse fahren in update() heim
    return true;
}

void Transit::setLineStops(uint32_t id, std::vector<uint32_t> stops) {
    const auto it = m_lines.find(id);
    if (it != m_lines.end()) {
        it->second.stops = std::move(stops);
        ++m_version;
    }
}

int Transit::depotBuses(float area, int level) {
    // ~1 Bus je 220 m², Stufe 2/3 etwas mehr Platz in der Halle
    const float perBus = level >= 3 ? 170.0f : (level == 2 ? 195.0f : 220.0f);
    return std::clamp(static_cast<int>(area / perBus), 1, 24);
}

float Transit::depotQuality(int level) { return level >= 3 ? 1.6f : (level == 2 ? 1.3f : 1.0f); }

uint32_t Transit::depotAt(const LotCollection& lots, glm::vec2 p) {
    for (const auto& [id, lot] : lots.lots()) {
        if (isTransitDepot(lot.civic) && lot.outline.size() >= 3 && pointInPolygon(lot.outline, p)) {
            return id;
        }
    }
    return 0;
}

void Transit::restore(std::map<uint32_t, TransitStop> stops, std::map<uint32_t, TransitLine> lines) {
    m_stops = std::move(stops);
    m_lines = std::move(lines);
    m_onboard.clear();
    m_demand.clear();
    m_nextId = 1;
    for (const auto& [id, s] : m_stops) {
        m_nextId = std::max(m_nextId, id + 1);
    }
    for (auto& [id, l] : m_lines) {
        m_nextId = std::max(m_nextId, id + 1);
        l.buses.clear();
        l.spawnWait = 0.0f;
    }
    ++m_version;
}

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------
float Transit::residentsNear(const LotCollection& lots, glm::vec2 p, float radius) {
    float people = 0.0f;
    const auto count = [&](glm::vec2 center, float area, int floors) {
        const float d = glm::distance(center, p);
        if (d < radius) {
            people += area * static_cast<float>(floors) / 35.0f * (1.0f - d / radius);
        }
    };
    for (const auto& [lid, lot] : lots.lots()) {
        if (lot.civic != CivicType::None) {
            continue;
        }
        for (uint32_t i = 0; i < lot.layout.houses.size(); ++i) {
            const LotLayout::House& h = lot.layout.houses[i];
            if (lot.unbuilt.count(i) == 0) {
                count(h.center, 4.0f * h.halfSize.x * h.halfSize.y, h.floors);
            }
        }
        for (size_t b = 0; b < lot.layout.blocks.size(); ++b) { // Blockrand
            const LotLayout::Block& blk = lot.layout.blocks[b];
            if (blk.outline.empty() || lot.unbuilt.count(LotCollection::blockId(b)) != 0) {
                continue;
            }
            glm::vec2 c(0.0f);
            for (const glm::vec2 q : blk.outline) {
                c += q / static_cast<float>(blk.outline.size());
            }
            count(c, std::abs(signedArea(blk.outline)), blk.floors);
        }
    }
    return people;
}

void Transit::update(float dt, Traffic& traffic, const LotCollection& lots) {
    // Nachfrage je Haltestelle: Bewohner (grob aus Grundfläche x Geschosse) in Gehweite, alle paar Sekunden
    m_demandTimer -= dt;
    if (m_demandTimer <= 0.0f) {
        m_demandTimer = 5.0f;
        m_demand.clear();
        for (const auto& [sid, s] : m_stops) {
            const float people = residentsNear(lots, s.pos, kWalkRadius);
            m_demand[sid] = people * 0.02f * testDemand; // so viele steigen je Minute an dieser Haltestelle ein
        }
    }
    // Nur Haltestellen, die eine Linie bedient, sammeln Wartende
    std::map<uint32_t, bool> served;
    for (const auto& [lid, line] : m_lines) {
        for (uint32_t s : line.stops) {
            served[s] = true;
        }
    }
    for (auto& [sid, s] : m_stops) {
        if (served.count(sid) != 0) {
            const auto it = m_demand.find(sid);
            const float perMin = it == m_demand.end() ? 0.0f : it->second;
            s.waiting = std::min(kMaxWaiting, s.waiting + perMin * dt / 60.0f);
        } else {
            s.waiting = 0.0f;
        }
    }

    // Busse je Busbahnhof auf seine Linien verteilen
    std::map<uint32_t, int> linesOfDepot;
    for (const auto& [lid, line] : m_lines) {
        ++linesOfDepot[line.depot];
    }
    const int model = vehicleModelIndex("bus_city");
    const int tramModel = vehicleModelIndex("tram_car");
    static const char* kBusPalettes[3] = {"Bus rot", "Bus blau-weiß", "Bus gelb"};
    for (auto& [lid, line] : m_lines) {
        const Lot* depot = lots.lot(line.depot);
        std::vector<glm::vec2> points;
        for (uint32_t sid : line.stops) {
            if (const TransitStop* s = stop(sid)) {
                points.push_back(s->pos + s->dir * 0.0f);
            }
        }
        // abgefahrene/verschwundene Busse austragen
        line.buses.erase(std::remove_if(line.buses.begin(), line.buses.end(),
                                        [&](uint32_t b) { return !traffic.lineBusAlive(b); }),
                         line.buses.end());
        if (!depot || !isTransitDepot(depot->civic) || points.size() < 2) {
            for (uint32_t b : line.buses) {
                traffic.setLineStops(b, {}); // Linie unbrauchbar: Busse verschwinden außer Sicht
            }
            line.buses.clear();
            continue;
        }
        const float area = std::abs(signedArea(depot->outline));
        const bool tram = depot->civic == CivicType::TramDepot;
        // Straßenbahnen sind größer: etwa halb so viele Wagen wie Busse auf gleicher Fläche
        const int total = tram ? std::max(1, depotBuses(area * 0.5f, depot->civicLevel)) : depotBuses(area, depot->civicLevel);
        const int share = std::max(1, total / std::max(1, linesOfDepot[line.depot]));
        // Haltestellen geändert: allen Bussen der Linie mitteilen
        if (points != line.sent) {
            for (uint32_t b : line.buses) {
                traffic.setLineStops(b, points);
            }
            line.sent = points;
        }
        while (static_cast<int>(line.buses.size()) > share) {
            traffic.setLineStops(line.buses.back(), {});
            line.buses.pop_back();
        }
        line.spawnWait -= dt;
        if (static_cast<int>(line.buses.size()) < share && line.spawnWait <= 0.0f) {
            // Abfahrt am Busbahnhof (Vorderseite zur Straße), Busse mit Abstand losschicken
            glm::vec2 from(0.0f);
            if (!depot->layout.houses.empty()) {
                const LotLayout::House& h = depot->layout.houses[0];
                from = h.center - h.axisY * (h.halfSize.y + 2.0f);
            } else {
                for (glm::vec2 q : depot->outline) {
                    from += q / static_cast<float>(depot->outline.size());
                }
            }
            const int pal = std::max(0, vehiclePaletteIndex(kBusPalettes[line.color % 3]));
            const uint32_t bus = traffic.startLineBus(tram ? tramModel : model, pal, from, points, line.id, tram);
            line.spawnWait = bus != 0 ? 25.0f : 4.0f;
            if (bus != 0) {
                line.buses.push_back(bus);
                m_onboard[bus] = 0.0f;
            }
        }
    }

    // Halt an einer Haltestelle: aussteigen, einsteigen, Fahrkarte
    for (const Traffic::StopEvent& ev : traffic.takeStopEvents()) {
        const auto lit = m_lines.find(ev.line);
        if (lit == m_lines.end() || ev.stop < 0 || ev.stop >= static_cast<int>(lit->second.stops.size())) {
            continue;
        }
        TransitLine& line = lit->second;
        const auto sit = m_stops.find(line.stops[static_cast<size_t>(ev.stop)]);
        if (sit == m_stops.end()) {
            continue;
        }
        float& onboard = m_onboard[ev.bus];
        m_exiting[ev.bus] = onboard * 0.45f;
        onboard *= 0.55f; // etwa die Hälfte steigt aus
        const Lot* dl = lots.lot(line.depot);
        const float seats = dl && dl->civic == CivicType::TramDepot ? kTramSeats : kBusSeats;
        const float boarding = std::floor(std::min(sit->second.waiting, seats - onboard));
        if (boarding > 0.0f) {
            sit->second.waiting -= boarding;
            onboard += boarding;
            line.riders += boarding;
            const Lot* depot = lots.lot(line.depot);
            const float quality = depotQuality(depot ? depot->civicLevel : 1);
            const double fare = static_cast<double>(boarding * kFare * quality);
            m_income += fare;
            m_incomeWindow += fare;
        }
    }
    m_windowTime += dt;
    if (m_windowTime >= 60.0f) {
        m_incomePerMin = m_incomeWindow * 60.0 / static_cast<double>(m_windowTime);
        m_incomeWindow = 0.0;
        m_windowTime = 0.0f;
    }
}

// ---------------------------------------------------------------------------
// Anzeige: Wartehäuschen (Glas, Dach, Bank, Haltestellenschild mit Linienfarben)
// ---------------------------------------------------------------------------
glm::vec3 Transit::shelterSpot(const RoadNetwork& roads, const LotCollection& lots, const TransitStop& s) {
    // Straße darunter: Höhe und Gehweg
    float y = RoadNetwork::kRoadHeight;
    float back = 1.4f; // Abstand des Häuschens vom Bordstein
    float bestD = 20.0f;
    for (const auto& [eid, e] : roads.edges()) {
        if (!isCarRoad(e.type)) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(e.path, s.pos);
        if (cp.distance < bestD) {
            bestD = cp.distance;
            y = roads.heightOnEdge(eid, cp.arcLength) + RoadNetwork::kRoadHeight +
                (e.sidewalk > 0.0f ? kCurbHeight : 0.0f);
            back = e.sidewalk > 0.0f ? e.sidewalk * 0.62f + 0.3f : 1.5f;
        }
    }
    const glm::vec2 r = rightOf(s.dir);
    const glm::vec2 c = s.pos + r * back;
    if (const auto ly = lots.surfaceAt(c)) {
        y = std::max(y, *ly);
    }
    return {c.x, y, c.y};
}

MeshData Transit::buildMesh(const RoadNetwork& roads, const LotCollection& lots) const {
    MeshData mesh;
    const glm::vec3 steel(0.30f, 0.32f, 0.35f);
    const glm::vec3 glass(0.75f, 0.88f, 0.92f);
    const glm::vec3 wood(0.55f, 0.38f, 0.22f);
    const glm::vec3 signYellow(0.98f, 0.82f, 0.18f);
    const glm::vec3 signGreen(0.10f, 0.50f, 0.30f);
    for (const auto& [sid, s] : m_stops) {
        const glm::vec2 r = rightOf(s.dir);
        const glm::vec3 spot = shelterSpot(roads, lots, s);
        const glm::vec2 c(spot.x, spot.z);
        const float y = spot.y;
        // Punkt im Häuschen: a entlang der Straße, b von der Straße weg, h über dem Boden
        const auto at = [&](float a, float b, float h) {
            const glm::vec2 q = c + s.dir * a + r * b;
            return glm::vec3(q.x, y + h, q.y);
        };
        const glm::vec3 along3(s.dir.x, 0.0f, s.dir.y);
        const glm::vec3 dark(0.16f, 0.17f, 0.19f);
        // Wartefläche mit Einfassung und taktilem Streifen
        addOriented(mesh, c, s.dir, {4.3f, 0.07f, 2.1f}, y - 0.04f, glm::vec3(0.58f, 0.58f, 0.57f), Material::Stone);
        addOriented(mesh, c, s.dir, {4.1f, 0.03f, 1.9f}, y + 0.02f, glm::vec3(0.72f, 0.72f, 0.70f), Material::Slabs);
        addOriented(mesh, c - r * 0.88f, s.dir, {4.1f, 0.015f, 0.22f}, y + 0.045f, glm::vec3(0.93f, 0.91f, 0.84f), Material::Paint);
        // Runde Pfosten auf Fußplatten; das Dach kragt nach vorne aus
        for (float a : {-1.75f, 0.0f, 1.75f}) {
            parts::rod(mesh, at(a, 0.72f, 0.0f), at(a, 0.72f, 2.42f), 0.045f, 0.045f, steel, Material::Metal, 10);
            addOriented(mesh, c + s.dir * a + r * 0.72f, s.dir, {0.18f, 0.03f, 0.18f}, y + 0.04f, dark, Material::Metal);
            glm::vec3 prev = at(a, 0.72f, 2.12f); // geschwungener Kragarm
            for (int k = 1; k <= 5; ++k) {
                const float t = static_cast<float>(k) / 5.0f;
                const glm::vec3 q = at(a, 0.72f - 1.55f * t, 2.12f + 0.42f * std::sin(t * 1.5708f));
                parts::beam(mesh, prev, q, 0.05f, 0.09f, steel, Material::Metal);
                prev = q;
            }
        }
        // Gewölbtes Dach in Streifen, Regenrinne hinten, Schneedecke mit freiem Rand
        constexpr int kRoof = 8;
        const auto roofAt = [&](float t, float a, float lift) {
            return at(a, 0.95f - 1.95f * t, 2.42f + 0.24f * std::sin(t * 2.6f + 0.15f) + lift);
        };
        for (int k = 0; k < kRoof; ++k) {
            const float t0 = static_cast<float>(k) / kRoof;
            const float t1 = static_cast<float>(k + 1) / kRoof;
            const glm::vec3 a0 = roofAt(t0, -2.1f, 0.0f);
            const glm::vec3 a1 = roofAt(t1, -2.1f, 0.0f);
            const glm::vec3 b0 = roofAt(t0, 2.1f, 0.0f);
            const glm::vec3 b1 = roofAt(t1, 2.1f, 0.0f);
            glm::vec3 n = glm::normalize(glm::cross(b0 - a0, a1 - a0));
            n = n.y < 0.0f ? -n : n;
            const glm::vec3 th = n * 0.06f;
            parts::face(mesh, {a0 + th, b0 + th, b1 + th, a1 + th}, n, steel, Material::CarPaint);
            parts::face(mesh, {a0, b0, b1, a1}, -n, glm::vec3(0.82f, 0.83f, 0.84f), Material::Paint);
            parts::face(mesh, {a0, a1, a1 + th, a0 + th}, -along3, dark, Material::CarPaint);
            parts::face(mesh, {b0, b1, b1 + th, b0 + th}, along3, dark, Material::CarPaint);
            if (k > 0 && k + 1 < kRoof) {
                const glm::vec3 up = n * 0.115f;
                const glm::vec3 in = along3 * 0.14f;
                parts::face(mesh, {a0 + in + up, b0 - in + up, b1 - in + up, a1 + in + up}, n, glm::vec3(0.95f), Material::Snow);
                parts::face(mesh, {a0 + in, a1 + in, a1 + in + up, a0 + in + up}, -along3, glm::vec3(0.95f), Material::Snow);
                parts::face(mesh, {b0 - in, b1 - in, b1 - in + up, b0 - in + up}, along3, glm::vec3(0.95f), Material::Snow);
                if (k == 1 || k + 2 == kRoof) {
                    const glm::vec3 e0 = (k == 1 ? a0 : a1) + in;
                    const glm::vec3 e1 = (k == 1 ? b0 : b1) - in;
                    parts::face(mesh, {e0, e1, e1 + up, e0 + up}, glm::vec3(r.x, 0, r.y) * (k == 1 ? 1.0f : -1.0f), glm::vec3(0.95f), Material::Snow);
                }
            }
        }
        for (float t : {0.0f, 1.0f}) {
            parts::rod(mesh, roofAt(t, -2.14f, 0.03f), roofAt(t, 2.14f, 0.03f), 0.05f, 0.05f, dark, Material::CarPaint, 8);
        }
        // Rückwand und Seiten: Scheiben in schmalen Rahmen
        for (int k = 0; k < 2; ++k) {
            const float mid = k == 0 ? -0.875f : 0.875f;
            addOriented(mesh, c + s.dir * mid + r * 0.72f, s.dir, {1.62f, 1.75f, 0.025f}, y + 0.28f, glass, Material::ClearGlass);
            for (float h : {0.26f, 2.03f}) {
                parts::beam(mesh, at(mid - 0.83f, 0.72f, h), at(mid + 0.83f, 0.72f, h), 0.05f, 0.05f, steel, Material::Metal);
            }
        }
        for (float a : {-1.75f, 1.75f}) {
            addOriented(mesh, c + s.dir * a + r * 0.16f, s.dir, {0.025f, 1.75f, 0.98f}, y + 0.28f, glass, Material::ClearGlass);
            for (float h : {0.26f, 2.03f}) {
                parts::beam(mesh, at(a, 0.70f, h), at(a, -0.35f, h), 0.05f, 0.05f, steel, Material::Metal);
            }
            parts::rod(mesh, at(a, -0.35f, 0.04f), at(a, -0.35f, 2.06f), 0.028f, 0.028f, steel, Material::Metal, 8);
        }
        // Bank: Holzlatten auf Stahlfüßen, mit Lehne
        for (int k = 0; k < 4; ++k) {
            parts::beam(mesh, at(-1.45f, 0.18f + 0.105f * static_cast<float>(k), 0.47f), at(0.75f, 0.18f + 0.105f * static_cast<float>(k), 0.47f), 0.085f, 0.035f, wood, Material::Wood);
        }
        for (int k = 0; k < 2; ++k) {
            parts::beam(mesh, at(-1.45f, 0.60f, 0.68f + 0.13f * static_cast<float>(k)), at(0.75f, 0.60f, 0.68f + 0.13f * static_cast<float>(k)), 0.03f, 0.09f, wood, Material::Wood);
        }
        for (float a : {-1.2f, 0.5f}) {
            parts::beam(mesh, at(a, 0.34f, 0.04f), at(a, 0.34f, 0.45f), 0.06f, 0.06f, dark, Material::Metal);
            parts::beam(mesh, at(a, 0.14f, 0.43f), at(a, 0.62f, 0.43f), 0.05f, 0.04f, dark, Material::Metal);
            parts::beam(mesh, at(a, 0.61f, 0.43f), at(a, 0.63f, 0.88f), 0.05f, 0.03f, dark, Material::Metal);
        }
        // Fahrplankasten an der Rückwand, Papierkorb
        addOriented(mesh, c + s.dir * 1.25f + r * 0.66f, s.dir, {0.62f, 0.86f, 0.05f}, y + 0.98f, dark, Material::Metal);
        addOriented(mesh, c + s.dir * 1.25f + r * 0.628f, s.dir, {0.54f, 0.78f, 0.02f}, y + 1.02f, glm::vec3(0.95f, 0.94f, 0.88f), Material::Paint);
        for (int k = 0; k < 6; ++k) {
            addOriented(mesh, c + s.dir * 1.25f + r * 0.615f, s.dir, {0.44f, 0.018f, 0.01f}, y + 1.10f + 0.09f * static_cast<float>(k), dark, Material::Paint);
        }
        addOriented(mesh, c + s.dir * 1.25f + r * 0.615f, s.dir, {0.44f, 0.07f, 0.01f}, y + 1.68f, signGreen, Material::Paint);
        parts::rod(mesh, at(2.35f, 0.45f, 0.25f), at(2.35f, 0.45f, 0.80f), 0.17f, 0.20f, glm::vec3(0.20f, 0.30f, 0.24f), Material::Paint, 14);
        parts::rod(mesh, at(2.35f, 0.45f, 0.0f), at(2.35f, 0.45f, 0.95f), 0.03f, 0.03f, dark, Material::Metal, 8);
        parts::rod(mesh, at(2.35f, 0.45f, 0.94f), at(2.35f, 0.45f, 1.0f), 0.24f, 0.10f, dark, Material::Paint, 14);
        // Haltestellenschild: runder Mast, runde gelbe Scheibe mit grünem Ring und "H", von beiden Seiten lesbar
        const glm::vec2 signP = c - s.dir * 2.6f - r * 0.6f;
        const auto sg = [&](float a, float b, float h) {
            const glm::vec2 q = signP + s.dir * a + r * b;
            return glm::vec3(q.x, y + h, q.y);
        };
        parts::rod(mesh, sg(0, 0, 0.0f), sg(0, 0, 2.95f), 0.035f, 0.035f, steel, Material::Metal, 10);
        parts::rod(mesh, sg(-0.02f, 0, 2.62f), sg(0.02f, 0, 2.62f), 0.31f, 0.31f, signGreen, Material::CarPaint, 28);
        parts::rod(mesh, sg(-0.03f, 0, 2.62f), sg(0.03f, 0, 2.62f), 0.26f, 0.26f, signYellow, Material::CarPaint, 28);
        for (float f : {-0.036f, 0.036f}) {
            parts::beam(mesh, sg(f, -0.09f, 2.48f), sg(f, -0.09f, 2.76f), 0.016f, 0.055f, signGreen, Material::CarPaint);
            parts::beam(mesh, sg(f, 0.09f, 2.48f), sg(f, 0.09f, 2.76f), 0.016f, 0.055f, signGreen, Material::CarPaint);
            parts::beam(mesh, sg(f, -0.09f, 2.62f), sg(f, 0.09f, 2.62f), 0.016f, 0.055f, signGreen, Material::CarPaint);
        }
        // Linienfarben als kleine Täfelchen unter dem Schild
        int k = 0;
        for (const auto& [lid, line] : m_lines) {
            if (std::find(line.stops.begin(), line.stops.end(), sid) == line.stops.end() || k >= 4) {
                continue;
            }
            addOriented(mesh, signP - s.dir * 0.03f, s.dir, {0.03f, 0.12f, 0.45f}, y + 2.15f - 0.15f * static_cast<float>(k),
                        lineColor(line.color), Material::Paint);
            ++k;
        }
    }
    // Straßenbahngleise: zwei Schienen (Normalspur) in der rechten Fahrspur jeder Richtung
    const glm::vec3 railSteel(0.42f, 0.43f, 0.45f);
    const glm::vec3 railGroove(0.16f, 0.16f, 0.17f);
    constexpr float kGauge = 1.435f;
    for (const auto& [eid, e] : roads.edges()) {
        if ((e.utilities & RoadNetwork::kUtilityTram) == 0 || !isCarRoad(e.type) || e.path.size() < 2) {
            continue;
        }
        const float t0 = std::max(0.0f, roads.edgeTrim(eid, true) - 1.0f);
        const float t1 = std::max(0.0f, roads.edgeTrim(eid, false) - 1.0f);
        const float len = polylineLength(e.path);
        if (len - t0 - t1 < 1.0f) {
            continue;
        }
        const Polyline core = trimEnd(trimStart(e.path, t0), t1);
        const float w = e.width;
        const float laneW = w / static_cast<float>(RoadNetwork::lanesPerDirection(e) * (e.oneWay ? 1 : 2));
        const float off = w * 0.5f - laneW * 0.5f; // Mitte der rechten Spur
        std::vector<float> centers;
        if (e.oneWay) {
            centers.push_back(-off);
        } else {
            centers = {-off, off};
        }
        for (float lc : centers) {
            for (float g : {-kGauge * 0.5f, kGauge * 0.5f}) {
                const Polyline rail = offsetPolyline(core, lc + g);
                float arc = t0;
                for (size_t i = 0; i + 1 < rail.size(); ++i) {
                    const glm::vec2 a = rail[i];
                    const glm::vec2 b = rail[i + 1];
                    const float d = glm::length(b - a);
                    if (d < 0.01f) {
                        continue;
                    }
                    const glm::vec2 dir = (b - a) / d;
                    const float y = roads.heightOnEdge(eid, std::min(arc + d * 0.5f, len)) + RoadNetwork::kRoadHeight;
                    addOriented(mesh, (a + b) * 0.5f, dir, {d + 0.04f, 0.025f, 0.11f}, y - 0.005f, railGroove, Material::Metal);
                    addOriented(mesh, (a + b) * 0.5f, dir, {d + 0.04f, 0.03f, 0.06f}, y, railSteel, Material::Metal);
                    arc += d;
                }
            }
        }
    }
    return mesh;
}

} // namespace tt
