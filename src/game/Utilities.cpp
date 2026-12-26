#include "game/Utilities.h"

#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "game/Emergency.h"
#include "game/MeshParts.h"
#include "game/Traffic.h"
#include "game/VehicleCatalog.h"
#include "geometry/Polygon.h"
#include "geometry/Polyline.h"
#include "render/Materials.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace tt {

namespace {

bool isParkLot(const LotCollection& lots, uint32_t id) {
    const Lot* l = lots.lot(id);
    return l != nullptr && isPark(l->civic);
}

constexpr uint8_t kBits[2] = {RoadNetwork::kUtilityPower, RoadNetwork::kUtilityWater};
constexpr float kPoleSpacing = 22.0f;
constexpr float kPoleHeight = 8.0f;
constexpr float kArmY = 7.4f;     // Querträger
constexpr float kArmHalf = 0.75f; // Kabel-Abstand
constexpr float kFillTime = 300.0f; // Sekunden, bis eine Tonne voll ist
constexpr float kPickup = 0.6f;     // ab hier holt der Müllwagen
constexpr float kCollectRadius = 35.0f;
constexpr float kPassRadius = 24.0f; // im Vorbeifahren (Hin- und Rückweg) geleerte Tonnen

glm::vec3 hexc(unsigned v) {
    auto lin = [](unsigned c) { return std::pow(static_cast<float>(c & 0xFF) / 255.0f, 2.2f); };
    return {lin(v >> 16), lin(v >> 8), lin(v)};
}

// Punkt und Richtung bei Bogenlänge s
void pointAt(const Polyline& line, float s, glm::vec2& p, glm::vec2& dir) {
    p = line.empty() ? glm::vec2(0.0f) : line.front();
    dir = glm::vec2(1.0f, 0.0f);
    float acc = 0.0f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const glm::vec2 d = line[i + 1] - line[i];
        const float len = glm::length(d);
        if (len < 1e-5f) {
            continue;
        }
        dir = d / len;
        if (acc + len >= s || i + 2 == line.size()) {
            p = line[i] + dir * std::clamp(s - acc, 0.0f, len);
            return;
        }
        acc += len;
    }
}

// Abstand zwischen Linienzug und Polygon-Rand (0 wenn sie sich schneiden oder die Linie innen liegt)
float lineToPolygon(const Polyline& line, const Polyline& poly) {
    float best = 1e9f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        for (size_t k = 0; k < poly.size(); ++k) {
            best = std::min(best, segmentDistance(line[i], line[i + 1], poly[k], poly[(k + 1) % poly.size()]));
        }
    }
    if (!line.empty() && pointInPolygon(poly, line.front())) {
        best = 0.0f;
    }
    return best;
}

// Dünner Quader von a nach b (Welt), Querschnitt w (seitlich) x h (hoch)
void appendBeam(MeshData& mesh, glm::vec3 a, glm::vec3 b, float w, float h, glm::vec3 color, Material m) {
    const glm::vec3 d = b - a;
    const float len = glm::length(d);
    if (len < 1e-4f) {
        return;
    }
    const glm::vec3 f = d / len;
    glm::vec3 side = glm::cross(f, glm::vec3(0, 1, 0));
    if (glm::length(side) < 1e-3f) {
        side = glm::vec3(1, 0, 0);
    }
    side = glm::normalize(side) * (w * 0.5f);
    const glm::vec3 up = glm::normalize(glm::cross(side, f)) * (h * 0.5f);
    const glm::vec3 c[8] = {a - side - up, a + side - up, a + side + up, a - side + up,
                            b - side - up, b + side - up, b + side + up, b - side + up};
    const size_t mark = mesh.vertices.size();
    auto quad = [&](int i0, int i1, int i2, int i3, glm::vec3 n) {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (int i : {i0, i1, i2, i3}) {
            mesh.vertices.push_back({c[i], n, color});
        }
        // Wicklung an der Normalen ausrichten
        const glm::vec3 fn = glm::cross(c[i1] - c[i0], c[i2] - c[i0]);
        if (glm::dot(fn, n) >= 0.0f) {
            mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        } else {
            mesh.indices.insert(mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
        }
    };
    const glm::vec3 ns = glm::normalize(side);
    const glm::vec3 nu = glm::normalize(up);
    quad(0, 1, 2, 3, -f);
    quad(4, 7, 6, 5, f);
    quad(1, 5, 6, 2, ns);
    quad(0, 3, 7, 4, -ns);
    quad(3, 2, 6, 7, nu);
    quad(0, 4, 5, 1, -nu);
    mesh.setMaterial(mark, materialValue(m));
}

void addBox(MeshData& mesh, glm::vec3 center, glm::vec3 size, glm::vec3 color, Material m) {
    const size_t mark = mesh.vertices.size();
    appendBox(mesh, center, size, color);
    mesh.setMaterial(mark, materialValue(m));
}
void addCylinder(MeshData& mesh, glm::vec3 base, float r, float h, glm::vec3 color, Material m, int sides = 8) {
    const size_t mark = mesh.vertices.size();
    appendCylinder(mesh, base, glm::vec3(2.0f * r, h, 2.0f * r), color, sides);
    mesh.setMaterial(mark, materialValue(m));
}

} // namespace

float Utilities::rndf() {
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return static_cast<float>(m_random & 0xFFFFFF) / 16777216.0f;
}

// ---------------------------------------------------------------------------
// Abfragen
// ---------------------------------------------------------------------------
const HouseSupply* Utilities::house(uint32_t lot, uint32_t house) const {
    const auto it = m_index.find(key(lot, house));
    return it != m_index.end() ? &m_houses[it->second] : nullptr;
}
bool Utilities::powered(uint32_t lot, uint32_t h) const {
    const HouseSupply* s = house(lot, h);
    return s == nullptr || s->power;
}
bool Utilities::supplied(uint32_t lot, uint32_t h) const {
    const HouseSupply* s = house(lot, h);
    return s == nullptr || (s->power && s->water);
}
bool Utilities::lotPowered(uint32_t lot) const { return m_poweredLots.count(lot) > 0; }
bool Utilities::edgeSupplied(uint32_t edge, uint8_t bit) const {
    return m_edgeLive[bit == RoadNetwork::kUtilityWater ? 1 : 0].count(edge) > 0;
}
int Utilities::edgeNetwork(uint32_t edge, uint8_t bit) const {
    const auto& m = m_edgeNet[bit == RoadNetwork::kUtilityWater ? 1 : 0];
    const auto it = m.find(edge);
    return it != m.end() ? it->second : -1;
}
const PlantInfo* Utilities::plant(uint32_t lot) const {
    for (const PlantInfo& p : m_plants) {
        if (p.lot == lot) {
            return &p;
        }
    }
    return nullptr;
}

void Utilities::clear(Traffic* traffic) {
    if (traffic) {
        for (const Truck& t : m_trucks) {
            traffic->release(t.vehicle);
        }
    }
    m_trucks.clear();
    m_garbage.clear();
    m_retry.clear();
    m_roadVersion = 0xFFFFFFFFu;
    m_lotVersion = 0xFFFFFFFFu;
}

void Utilities::fillAll(float garbage) {
    for (HouseSupply& h : m_houses) {
        if (!h.plant) {
            h.garbage = garbage;
            m_garbage[key(h.lot, h.house)] = garbage;
        }
    }
    ++m_meshVersion;
}

// ---------------------------------------------------------------------------
// Netze und Versorgung neu berechnen (nach Änderungen an Straßen, Leitungen, Grundstücken)
// ---------------------------------------------------------------------------
void Utilities::recompute(const RoadNetwork& roads, const LotCollection& lots) {
    // --- Werke ---
    std::vector<PlantInfo> plants;
    for (const auto& [id, lot] : lots.lots()) {
        const UtilityService s = utilityOf(lot.civic);
        if (s == UtilityService::None) {
            continue;
        }
        PlantInfo p;
        p.lot = id;
        p.type = lot.civic;
        p.service = s;
        if (!lot.layout.houses.empty()) {
            const LotLayout::House& h = lot.layout.houses[0];
            p.position = h.center - h.axisY * h.halfSize.y;
        } else if (!lot.outline.empty()) {
            for (glm::vec2 q : lot.outline) {
                p.position += q / static_cast<float>(lot.outline.size());
            }
        }
        p.baseY = lots.surfaceAt(p.position).value_or(LotCollection::kLotHeight);
        p.capacity = civicCapacity(lot.civic, lot.civicLevel, lot.layout);
        // Wetter: Solar bei Wolken/Nacht schwach, Wind bei Sturm stark (Speicher puffert etwas)
        if (lot.civic == CivicType::PowerSolar) {
            p.capacity = std::max(1, static_cast<int>(std::lround(static_cast<float>(p.capacity) * m_solarFactor)));
        } else if (lot.civic == CivicType::PowerWind) {
            p.capacity = std::max(1, static_cast<int>(std::lround(static_cast<float>(p.capacity) * m_windFactor)));
        }
        if (s == UtilityService::Waste) {
            const int bonus = static_cast<int>(std::abs(signedArea(lot.outline)) / 900.0f);
            p.capacity = std::clamp(lot.civicLevel + bonus, 1, 6);
            p.radius = Emergency::radiusFor(lot.civicLevel);
        }
        plants.push_back(p);
    }

    // --- Leitungsnetze je Art: zusammenhängende Straßen mit Leitung (über Knoten verbunden) ---
    std::vector<int> netCapacity[2];
    for (int k = 0; k < 2; ++k) {
        m_edgeNet[k].clear();
        m_edgeLive[k].clear();
        std::map<uint32_t, std::vector<uint32_t>> nodeEdges;
        for (const auto& [id, e] : roads.edges()) {
            if (e.utilities & kBits[k]) {
                nodeEdges[e.a].push_back(id);
                nodeEdges[e.b].push_back(id);
            }
        }
        int nets = 0;
        for (const auto& [id, e] : roads.edges()) {
            if (!(e.utilities & kBits[k]) || m_edgeNet[k].count(id)) {
                continue;
            }
            std::vector<uint32_t> stack{id};
            m_edgeNet[k][id] = nets;
            while (!stack.empty()) {
                const uint32_t cur = stack.back();
                stack.pop_back();
                const RoadNetwork::Edge* ce = roads.edge(cur);
                for (uint32_t node : {ce->a, ce->b}) {
                    for (uint32_t other : nodeEdges[node]) {
                        if (!m_edgeNet[k].count(other)) {
                            m_edgeNet[k][other] = nets;
                            stack.push_back(other);
                        }
                    }
                }
            }
            ++nets;
        }
        // Werke anschließen: Straße mit Leitung führt am Grundstück vorbei. Ein Werk an mehreren
        // Netzen verbindet diese (Union-Find).
        std::vector<int> parent(static_cast<size_t>(nets));
        std::iota(parent.begin(), parent.end(), 0);
        auto find = [&](int x) {
            while (parent[static_cast<size_t>(x)] != x) {
                parent[static_cast<size_t>(x)] = parent[static_cast<size_t>(parent[static_cast<size_t>(x)])];
                x = parent[static_cast<size_t>(x)];
            }
            return x;
        };
        const UtilityService want = k == 0 ? UtilityService::Power : UtilityService::Water;
        for (PlantInfo& p : plants) {
            if (p.service != want) {
                continue;
            }
            const Lot* lot = lots.lot(p.lot);
            if (!lot || lot->outline.size() < 3) {
                continue;
            }
            for (const auto& [id, e] : roads.edges()) {
                if (!(e.utilities & kBits[k])) {
                    continue;
                }
                if (lineToPolygon(e.path, lot->outline) <= RoadNetwork::outerWidth(e) * 0.5f + 3.0f) {
                    const int n = m_edgeNet[k][id];
                    if (p.network < 0) {
                        p.network = n;
                    } else {
                        parent[static_cast<size_t>(find(n))] = find(p.network);
                    }
                    p.connected = true;
                }
            }
        }
        for (auto& [id, n] : m_edgeNet[k]) {
            n = find(n);
        }
        netCapacity[k].assign(static_cast<size_t>(nets), 0);
        for (PlantInfo& p : plants) {
            if (p.service == want && p.network >= 0) {
                p.network = find(p.network);
                netCapacity[k][static_cast<size_t>(p.network)] += p.capacity;
            }
        }
        for (const auto& [id, n] : m_edgeNet[k]) {
            if (netCapacity[k][static_cast<size_t>(n)] > 0) {
                m_edgeLive[k].insert(id);
            }
        }
    }

    // --- Häuser ---
    std::vector<HouseSupply> houses;
    std::map<uint64_t, size_t> index;
    for (const LotCollection::HouseHit& hit : lots.houseHits()) {
        if (hit.ruin || isParkLot(lots, hit.lot)) { // Parks und Plätze brauchen keine Versorgung
            continue;
        }
        const uint64_t k = key(hit.lot, hit.house);
        const auto it = index.find(k);
        if (it != index.end()) {
            houses[it->second].topY = std::max(houses[it->second].topY, hit.topY);
            // weitere Flügel/Blöcke desselben Hauses: Bedarf dazurechnen
            HouseSupply& prev = houses[it->second];
            const Lot* plot = lots.lot(hit.lot);
            if (!prev.plant && !(plot && plot->civic != CivicType::None)) {
                const float a = 4.0f * hit.halfSize.x * hit.halfSize.y;
                prev.demand += std::max(1, static_cast<int>(std::lround(a * static_cast<float>(std::max(1, hit.floors)) / 90.0f)));
            }
            continue;
        }
        const Lot* lot = lots.lot(hit.lot);
        HouseSupply h;
        h.lot = hit.lot;
        h.house = hit.house;
        h.center = hit.center;
        h.axisX = hit.axisX;
        h.axisY = hit.axisY;
        h.half = hit.halfSize;
        h.baseY = hit.baseY;
        h.topY = hit.topY;
        h.plant = lot && utilityOf(lot->civic) != UtilityService::None;
        const float area = 4.0f * hit.halfSize.x * hit.halfSize.y;
        h.demand = std::max(1, static_cast<int>(std::lround(area * static_cast<float>(std::max(1, hit.floors)) / 90.0f)));
        if (lot && lot->civic != CivicType::None && !h.plant) {
            h.demand = std::min(h.demand, 60); // öffentliche Gebäude: Hitbox ist großzügig
        }
        const auto g = m_garbage.find(k);
        h.garbage = g != m_garbage.end() ? g->second : rndf() * 0.7f;
        index[k] = houses.size();
        houses.push_back(h);
    }

    // Nächste Leitung je Art und nächste Straße (für die Tonnen)
    struct Reach {
        float dist = 1e9f;
        int net = -1;
    };
    std::vector<Reach> reach[2];
    reach[0].resize(houses.size());
    reach[1].resize(houses.size());
    for (HouseSupply& h : houses) {
        h.toRoad = -h.axisY;
    }
    std::vector<float> roadDist(houses.size(), 1e9f);
    for (const auto& [id, e] : roads.edges()) {
        if (e.path.size() < 2) {
            continue;
        }
        glm::vec2 lo = e.path.front();
        glm::vec2 hi = lo;
        for (glm::vec2 q : e.path) {
            lo = glm::min(lo, q);
            hi = glm::max(hi, q);
        }
        lo -= glm::vec2(kSupplyRadius + 5.0f);
        hi += glm::vec2(kSupplyRadius + 5.0f);
        for (size_t i = 0; i < houses.size(); ++i) {
            HouseSupply& h = houses[i];
            if (h.center.x < lo.x || h.center.y < lo.y || h.center.x > hi.x || h.center.y > hi.y) {
                continue;
            }
            const ClosestPoint cp = closestPointOnPolyline(e.path, h.center);
            if (isCarRoad(e.type) && cp.distance < roadDist[i] && cp.distance > 1e-3f) {
                roadDist[i] = cp.distance;
                h.toRoad = (cp.point - h.center) / cp.distance;
            }
            for (int k = 0; k < 2; ++k) {
                if (m_edgeLive[k].count(id) && cp.distance <= kSupplyRadius && cp.distance < reach[k][i].dist) {
                    reach[k][i].dist = cp.distance;
                    reach[k][i].net = m_edgeNet[k][id];
                }
            }
        }
    }

    // Leistung verteilen: je Netz die Häuser nah am Werk zuerst
    for (int k = 0; k < 2; ++k) {
        const UtilityService want = k == 0 ? UtilityService::Power : UtilityService::Water;
        std::map<int, std::vector<std::pair<float, size_t>>> perNet;
        for (size_t i = 0; i < houses.size(); ++i) {
            HouseSupply& h = houses[i];
            if (h.plant) {
                (k == 0 ? h.power : h.water) = true;
                (k == 0 ? h.powerReach : h.waterReach) = true;
                continue;
            }
            if (reach[k][i].net < 0) {
                continue;
            }
            (k == 0 ? h.powerReach : h.waterReach) = true;
            float best = 1e9f;
            for (const PlantInfo& p : plants) {
                if (p.service == want && p.network == reach[k][i].net) {
                    best = std::min(best, glm::distance(p.position, h.center));
                }
            }
            perNet[reach[k][i].net].push_back({best, i});
        }
        std::map<int, int> netDemand;
        std::map<int, int> netUsed;
        for (auto& [net, list] : perNet) {
            std::sort(list.begin(), list.end());
            int left = netCapacity[k][static_cast<size_t>(net)];
            for (const auto& [d, i] : list) {
                netDemand[net] += houses[i].demand;
                if (houses[i].demand <= left) {
                    left -= houses[i].demand;
                    (k == 0 ? houses[i].power : houses[i].water) = true;
                }
            }
            netUsed[net] = netCapacity[k][static_cast<size_t>(net)] - left;
        }
        for (PlantInfo& p : plants) {
            if (p.service != want || p.network < 0) {
                continue;
            }
            const int cap = netCapacity[k][static_cast<size_t>(p.network)];
            p.networkCapacity = cap;
            p.networkDemand = netDemand[p.network];
            p.used = cap > 0 ? static_cast<int>(std::lround(static_cast<double>(netUsed[p.network]) * p.capacity / cap)) : 0;
        }
    }

    // Müll: Häuser im Umkreis eines Müllhofs
    for (PlantInfo& p : plants) {
        if (p.service != UtilityService::Waste) {
            continue;
        }
        for (HouseSupply& h : houses) {
            if (!h.plant && glm::distance(h.center, p.position) <= p.radius) {
                h.wasteService = true;
                ++p.houses;
            }
        }
    }

    // Hat sich etwas an Strom (Lichter) geändert?
    uint64_t sig = 1469598103934665603ull;
    auto mix = [&](uint64_t v) { sig = (sig ^ v) * 1099511628211ull; };
    for (const HouseSupply& h : houses) {
        mix(key(h.lot, h.house) * 2u + (h.power ? 1u : 0u));
    }
    for (uint32_t e : m_edgeLive[0]) {
        mix(e);
    }
    if (sig != m_lastSig) {
        m_lastSig = sig;
        ++m_statusVersion;
    }
    m_poweredLots.clear();
    for (const HouseSupply& h : houses) {
        if (h.power) {
            m_poweredLots.insert(h.lot);
        }
    }

    // Müllwagen zählen weiter
    for (PlantInfo& p : plants) {
        if (p.service == UtilityService::Waste) {
            p.used = static_cast<int>(std::count_if(m_trucks.begin(), m_trucks.end(), [&](const Truck& t) {
                return t.depot == p.lot;
            }));
        }
    }
    m_plants = std::move(plants);
    m_houses = std::move(houses);
    m_index = std::move(index);
    m_pileLevels.assign(m_houses.size(), 0);
    ++m_meshVersion;
}

// ---------------------------------------------------------------------------
// Müll: Tonnen füllen sich, Müllwagen holen ab
// ---------------------------------------------------------------------------
void Utilities::updateWaste(float dt, Traffic& traffic) {
    // Tonnen füllen sich (größere Häuser schneller)
    for (HouseSupply& h : m_houses) {
        if (h.plant) {
            continue;
        }
        const float rate = (0.7f + 0.05f * static_cast<float>(std::min(h.demand, 10))) / kFillTime * m_garbageRate;
        h.garbage = std::min(3.0f, h.garbage + dt * rate);
        m_garbage[key(h.lot, h.house)] = h.garbage;
    }
    for (auto it = m_retry.begin(); it != m_retry.end();) {
        it->second -= dt;
        it = it->second <= 0.0f ? m_retry.erase(it) : std::next(it);
    }

    // Müllberge: Mesh neu, wenn sich die grobe Stufe ändert
    m_pileTimer -= dt;
    if (m_pileTimer <= 0.0f) {
        m_pileTimer = 2.0f;
        bool changed = false;
        for (size_t i = 0; i < m_houses.size() && i < m_pileLevels.size(); ++i) {
            const float g = m_houses[i].garbage;
            const auto lvl = static_cast<uint8_t>(g < 1.0f ? 0 : std::min(5, 1 + static_cast<int>((g - 1.0f) * 2.5f)));
            if (lvl != m_pileLevels[i]) {
                m_pileLevels[i] = lvl;
                changed = true;
            }
        }
        if (changed) {
            ++m_meshVersion;
        }
    }

    // Fahrende Müllwagen
    const int model = vehicleModelIndex("truck_garbage");
    const int palette = std::max(0, vehiclePaletteIndex("Müllabfuhr"));
    for (Truck& t : m_trucks) {
        t.timer += dt;
        const Traffic::MissionState ms = traffic.missionState(t.vehicle);
        // Unterwegs die vollen Tonnen am Straßenrand mitnehmen (eine Tour versorgt so ganze Straßenzüge)
        glm::vec3 at(0.0f), dir(0.0f);
        if (t.state != 1 && traffic.vehiclePose(t.vehicle, at, dir)) {
            for (HouseSupply& h : m_houses) {
                if (!h.plant && h.wasteService && h.garbage >= kPickup &&
                    glm::distance(h.center, glm::vec2(at.x, at.z)) <= kPassRadius) {
                    h.garbage = 0.0f;
                    m_garbage[key(h.lot, h.house)] = 0.0f;
                }
            }
        }
        if (t.state == 0) {
            if (ms == Traffic::MissionState::Arrived) {
                t.state = 1;
                t.timer = 0.0f;
            } else if (ms == Traffic::MissionState::Gone || t.timer > 300.0f) {
                traffic.release(t.vehicle);
                m_retry[t.target] = 30.0f;
                t.state = 3; // weg
            }
        } else if (t.state == 1) {
            if (ms == Traffic::MissionState::Gone) {
                t.state = 3;
            } else if (t.timer > 5.0f) {
                // Tonnen aller Häuser in der Nähe leeren
                glm::vec3 pos(t.stop.x, 0.0f, t.stop.y);
                glm::vec3 fwd(0.0f);
                traffic.vehiclePose(t.vehicle, pos, fwd);
                const PlantInfo* depot = plant(t.depot);
                for (HouseSupply& h : m_houses) {
                    if (h.plant || !h.wasteService) {
                        continue;
                    }
                    if (glm::distance(h.center, glm::vec2(pos.x, pos.z)) <= kCollectRadius &&
                        (!depot || glm::distance(h.center, depot->position) <= depot->radius)) {
                        h.garbage = 0.0f;
                        m_garbage[key(h.lot, h.house)] = 0.0f;
                    }
                }
                ++m_meshVersion;
                if (!traffic.sendTo(t.vehicle, t.home, false)) {
                    traffic.release(t.vehicle);
                    t.state = 3;
                } else {
                    t.state = 2;
                    t.timer = 0.0f;
                }
            }
        } else if (t.state == 2) {
            if (ms == Traffic::MissionState::Gone || t.timer > 300.0f) {
                if (ms != Traffic::MissionState::Gone) {
                    traffic.release(t.vehicle);
                }
                t.state = 3;
            }
        }
    }
    m_trucks.erase(std::remove_if(m_trucks.begin(), m_trucks.end(), [](const Truck& t) { return t.state == 3; }),
                   m_trucks.end());

    // Neue Touren
    m_dispatchTimer -= dt;
    if (m_dispatchTimer > 0.0f || model < 0) {
        return;
    }
    m_dispatchTimer = 1.5f;
    std::set<uint64_t> targeted;
    for (const Truck& t : m_trucks) {
        targeted.insert(t.target);
    }
    for (PlantInfo& p : m_plants) {
        if (p.service != UtilityService::Waste) {
            continue;
        }
        int busy = 0;
        for (const Truck& t : m_trucks) {
            busy += t.depot == p.lot ? 1 : 0;
        }
        p.used = busy;
        if (busy >= p.capacity) {
            continue;
        }
        // vollste Tonne im Umkreis (bei Gleichstand die nähere)
        int best = -1;
        float bestScore = -1e9f;
        for (size_t i = 0; i < m_houses.size(); ++i) {
            const HouseSupply& h = m_houses[i];
            const uint64_t k = key(h.lot, h.house);
            if (h.plant || h.garbage < kPickup || targeted.count(k) || m_retry.count(k)) {
                continue;
            }
            const float d = glm::distance(h.center, p.position);
            if (d > p.radius) {
                continue;
            }
            // nicht, wenn schon ein Wagen in der Nähe hält
            bool near = false;
            for (const Truck& t : m_trucks) {
                near |= glm::distance(t.stop, h.center) < kCollectRadius * 0.8f;
            }
            if (near) {
                continue;
            }
            const float score = h.garbage * 100.0f - d * 0.05f;
            if (score > bestScore) {
                bestScore = score;
                best = static_cast<int>(i);
            }
        }
        if (best < 0) {
            continue;
        }
        const HouseSupply& h = m_houses[static_cast<size_t>(best)];
        const float ext = std::abs(glm::dot(h.toRoad, h.axisX)) * h.half.x + std::abs(glm::dot(h.toRoad, h.axisY)) * h.half.y;
        const glm::vec2 stop = h.center + h.toRoad * (ext + 2.0f);
        const uint32_t id = traffic.dispatch(model, palette, p.position, stop, false);
        const uint64_t k = key(h.lot, h.house);
        if (id == 0) {
            m_retry[k] = 30.0f;
            continue;
        }
        Truck t;
        t.vehicle = id;
        t.depot = p.lot;
        t.home = p.position;
        t.target = k;
        t.stop = stop;
        m_trucks.push_back(t);
        targeted.insert(k);
        p.used = busy + 1;
    }
}

void Utilities::update(float dt, const RoadNetwork& roads, LotCollection& lots, Traffic& traffic) {
    if (roads.utilityVersion() != m_roadVersion || lots.version() != m_lotVersion || m_weatherDirty) {
        m_weatherDirty = false;
        m_roadVersion = roads.utilityVersion();
        m_lotVersion = lots.version();
        recompute(roads, lots);
    }
    if (dt > 0.0f) {
        updateWaste(dt, traffic);
    }
}

std::string Utilities::report() const {
    int houses = 0, power = 0, water = 0, waste = 0, demand = 0, piles = 0;
    for (const HouseSupply& h : m_houses) {
        if (h.plant) {
            continue;
        }
        ++houses;
        demand += h.demand;
        power += h.power ? 1 : 0;
        water += h.water ? 1 : 0;
        waste += h.wasteService ? 1 : 0;
        piles += h.garbage >= 1.0f ? 1 : 0;
    }
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "Haeuser %d (Bedarf %d), Strom %d, Wasser %d, Muellhof %d, Muellberge %d, Werke %zu, Muellwagen %zu",
                  houses, demand, power, water, waste, piles, m_plants.size(), m_trucks.size());
    std::string out = buf;
    for (const PlantInfo& p : m_plants) {
        std::snprintf(buf, sizeof(buf), "\n  %s #%u: Leistung %d, genutzt %d, angeschlossen %d, Netz %d (Bedarf %d / %d)",
                      civicInfo(p.type).name, p.lot, p.capacity, p.used, p.connected ? 1 : 0, p.network, p.networkDemand,
                      p.networkCapacity);
        out += buf;
    }
    return out;
}

// ---------------------------------------------------------------------------
// Sichtbares: Strommasten mit Kabeln, Kanaldeckel und Hydranten; Müllberge
// ---------------------------------------------------------------------------
MeshData Utilities::buildMesh(const RoadNetwork& roads, const LotCollection& lots, const std::vector<glm::vec2>& keepFree) const {
    MeshData mesh;
    const glm::vec3 wood = hexc(0x5a4330);
    const glm::vec3 cable = hexc(0x1e1e22);
    const glm::vec3 porcelain = hexc(0xe8e2d4);
    const glm::vec3 iron = hexc(0x2e3034);
    const glm::vec3 hydrant = hexc(0xc0221a);

    // Seitenabstand der Masten/Hydranten zur Mittellinie (auf dem Gehweg bzw. knapp neben der Fahrbahn)
    auto sideOffset = [](const RoadNetwork::Edge& e) {
        return e.sidewalk > 0.0f ? e.width * 0.5f + e.sidewalk - 0.45f : e.width * 0.5f + 0.35f;
    };
    auto groundAt = [&](uint32_t edge, float arc, glm::vec2 p, const RoadNetwork::Edge& e) {
        float y = roads.heightOnEdge(edge, arc) + (e.sidewalk > 0.0f ? kCurbHeight : 0.0f);
        if (const auto s = lots.surfaceAt(p)) {
            y = std::max(y, *s);
        }
        return y + RoadNetwork::kRoadHeight;
    };

    // Steht p in einer Haltestelle, entlang der Straße bis zur nächsten freien Stelle rücken (from..to = erlaubte Bogenlänge)
    auto freeArc = [&](const RoadNetwork::Edge& e, float arc, float sideSign, float from, float to) {
        const auto ok = [&](float a) {
            glm::vec2 c, dir;
            pointAt(e.path, a, c, dir);
            const glm::vec2 p = c + glm::vec2(-dir.y, dir.x) * (sideSign * sideOffset(e));
            for (const glm::vec2 k : keepFree) {
                if (glm::distance(k, p) < 5.0f) {
                    return false;
                }
            }
            return true;
        };
        for (float off = 0.0f; off <= 9.0f; off += 0.5f) {
            for (const float a : {arc + off, arc - off}) {
                if (a >= from && a <= to && ok(a)) {
                    return a;
                }
            }
        }
        return arc;
    };

    // Strom: Masten an der rechten Straßenseite, drei Kabel je Feld; an Knoten zum ersten Mast verbunden
    struct PoleTop {
        glm::vec3 pos;
        glm::vec3 across; // Querträger-Richtung
    };
    std::map<uint32_t, std::vector<PoleTop>> nodePoles; // Knoten -> Mast am Straßenende
    auto wire = [&](const PoleTop& a, const PoleTop& b) {
        const float dist = glm::distance(a.pos, b.pos);
        if (dist < 0.5f || dist > 60.0f) {
            return;
        }
        const float sag = 0.15f + 0.012f * dist;
        for (float o : {-kArmHalf, 0.0f, kArmHalf}) {
            // gleiche Seite verbinden: Querträger können verschieden zeigen
            const glm::vec3 pa = a.pos + a.across * o + glm::vec3(0, 0.22f, 0);
            const float sb = glm::dot(a.across, b.across) >= 0.0f ? 1.0f : -1.0f;
            const glm::vec3 pb = b.pos + b.across * (o * sb) + glm::vec3(0, 0.22f, 0);
            constexpr int kSeg = 6;
            glm::vec3 prev = pa;
            for (int s = 1; s <= kSeg; ++s) {
                const float t = static_cast<float>(s) / kSeg;
                glm::vec3 q = glm::mix(pa, pb, t);
                q.y -= sag * 4.0f * t * (1.0f - t);
                appendBeam(mesh, prev, q, 0.035f, 0.035f, cable, Material::Metal);
                prev = q;
            }
        }
    };
    for (const auto& [id, e] : roads.edges()) {
        if (!(e.utilities & RoadNetwork::kUtilityPower) || e.path.size() < 2) {
            continue;
        }
        const float len = polylineLength(e.path);
        const float margin = std::min(len * 0.5f, std::max(3.0f, roads.edgeTrim(id, true) + 1.5f));
        const float margin2 = std::min(len * 0.5f, std::max(3.0f, roads.edgeTrim(id, false) + 1.5f));
        const float usable = std::max(0.0f, len - margin - margin2);
        const int count = std::max(2, static_cast<int>(std::ceil(usable / kPoleSpacing)) + 1);
        std::vector<PoleTop> poles;
        for (int i = 0; i < count; ++i) {
            const float arc = freeArc(e, margin + usable * static_cast<float>(i) / static_cast<float>(count - 1), 1.0f, margin, len - margin2);
            glm::vec2 c, dir;
            pointAt(e.path, arc, c, dir);
            const glm::vec2 right(-dir.y, dir.x);
            const glm::vec2 p = c + right * sideOffset(e);
            const float y = groundAt(id, arc, p, e);
            addCylinder(mesh, glm::vec3(p.x, y - 0.05f, p.y), 0.13f, kPoleHeight, wood, Material::Wood, 8);
            const glm::vec3 across(right.x, 0.0f, right.y);
            const glm::vec3 top(p.x, y + kArmY, p.y);
            appendBeam(mesh, top - across * (kArmHalf + 0.25f), top + across * (kArmHalf + 0.25f), 0.14f, 0.14f, wood,
                       Material::Wood);
            for (float o : {-kArmHalf, 0.0f, kArmHalf}) {
                addCylinder(mesh, top + across * o + glm::vec3(0, 0.07f, 0), 0.06f, 0.16f, porcelain, Material::Paint, 6);
            }
            // Schräge Stütze unter dem Querträger
            appendBeam(mesh, glm::vec3(p.x, y + kArmY - 0.9f, p.y), top + across * 0.55f, 0.06f, 0.06f, wood, Material::Wood);
            appendBeam(mesh, glm::vec3(p.x, y + kArmY - 0.9f, p.y), top - across * 0.55f, 0.06f, 0.06f, wood, Material::Wood);
            // Stahlschellen und verzinkte Kappe
            for (float b : {-0.95f, -0.12f}) {
                addCylinder(mesh, glm::vec3(p.x, y + kArmY + b, p.y), 0.145f, 0.09f, iron, Material::Metal, 10);
            }
            parts::rod(mesh, glm::vec3(p.x, y + kPoleHeight - 0.06f, p.y), glm::vec3(p.x, y + kPoleHeight + 0.04f, p.y), 0.16f, 0.05f, iron * 1.6f, Material::Metal, 10);
            poles.push_back({top, across});
        }
        for (size_t i = 0; i + 1 < poles.size(); ++i) {
            wire(poles[i], poles[i + 1]);
        }
        nodePoles[e.a].push_back(poles.front());
        nodePoles[e.b].push_back(poles.back());
    }
    for (const auto& [node, list] : nodePoles) {
        for (size_t i = 1; i < list.size(); ++i) {
            wire(list[0], list[i]);
        }
    }

    // Wasser: Kanaldeckel auf der Fahrbahnmitte, Hydranten am Rand (gegenüber den Masten)
    for (const auto& [id, e] : roads.edges()) {
        if (!(e.utilities & RoadNetwork::kUtilityWater) || e.path.size() < 2) {
            continue;
        }
        const float len = polylineLength(e.path);
        for (float arc = 7.0f; arc < len - 4.0f; arc += 24.0f) {
            glm::vec2 c, dir;
            pointAt(e.path, arc, c, dir);
            const float y = roads.heightOnEdge(id, arc) + RoadNetwork::kRoadHeight;
            addCylinder(mesh, glm::vec3(c.x, y + 0.005f, c.y), 0.36f, 0.035f, iron, Material::Metal, 14);
            addCylinder(mesh, glm::vec3(c.x, y + 0.01f, c.y), 0.28f, 0.032f, iron * 1.3f, Material::Metal, 14);
        }
        for (float at = 12.0f; at < len - 4.0f; at += 48.0f) {
            const float arc = freeArc(e, at, -1.0f, 4.0f, len - 4.0f);
            glm::vec2 c, dir;
            pointAt(e.path, arc, c, dir);
            const glm::vec2 left(dir.y, -dir.x);
            const glm::vec2 p = c + left * sideOffset(e);
            const float y = groundAt(id, arc, p, e);
            // Überflurhydrant: Flansch, Schaft, Bund, gewölbte Haube, zwei Abgänge mit Kappen und Kettchen
            const glm::vec3 side(dir.x, 0.0f, dir.y);
            const glm::vec3 front(-left.x, 0.0f, -left.y); // zur Straße hin
            const auto h = [&](float up) { return glm::vec3(p.x, y + up, p.y); };
            const auto ring = [&](float h0, float h1, float r0, float r1, glm::vec3 col) {
                parts::rod(mesh, h(h0), h(h1), r0, r1, col, Material::CarPaint, 14);
            };
            ring(-0.03f, 0.05f, 0.21f, 0.21f, hydrant * 0.7f);
            for (int k = 0; k < 6; ++k) {
                const float w = glm::two_pi<float>() * static_cast<float>(k) / 6.0f;
                const glm::vec3 o(std::cos(w) * 0.175f, 0.0f, std::sin(w) * 0.175f);
                parts::rod(mesh, h(0.05f) + o, h(0.075f) + o, 0.02f, 0.02f, iron, Material::CarPaint, 6);
            }
            ring(0.05f, 0.12f, 0.155f, 0.125f, hydrant);
            ring(0.12f, 0.58f, 0.125f, 0.118f, hydrant);
            ring(0.58f, 0.63f, 0.165f, 0.165f, hydrant * 0.8f);
            ring(0.63f, 0.70f, 0.145f, 0.125f, hydrant);
            ring(0.70f, 0.755f, 0.125f, 0.075f, hydrant);
            ring(0.755f, 0.775f, 0.075f, 0.03f, hydrant);
            ring(0.77f, 0.83f, 0.032f, 0.028f, iron);
            for (float s : {-1.0f, 1.0f}) {
                parts::rod(mesh, h(0.47f), h(0.47f) + side * (s * 0.19f), 0.06f, 0.06f, hydrant, Material::CarPaint, 12);
                parts::rod(mesh, h(0.47f) + side * (s * 0.18f), h(0.47f) + side * (s * 0.235f), 0.078f, 0.07f, porcelain, Material::CarPaint, 12);
                parts::rod(mesh, h(0.47f) + side * (s * 0.23f), h(0.47f) + side * (s * 0.26f), 0.025f, 0.025f, iron, Material::CarPaint, 6);
            }
            parts::rod(mesh, h(0.40f), h(0.40f) + front * 0.19f, 0.08f, 0.08f, hydrant, Material::CarPaint, 12);
            parts::rod(mesh, h(0.40f) + front * 0.18f, h(0.40f) + front * 0.23f, 0.10f, 0.09f, porcelain, Material::CarPaint, 12);
        }
    }

    return mesh;
}

// Müllberge vor Häusern, deren Tonnen übervoll sind
MeshData Utilities::buildPiles(const LotCollection& lots) const {
    MeshData mesh;
    const glm::vec3 bagColors[4] = {hexc(0x1b1c1f), hexc(0x2c3a2a), hexc(0x2a3f6e), hexc(0x3b3b3e)};
    for (const HouseSupply& h : m_houses) {
        if (h.plant || h.garbage < 1.0f) {
            continue;
        }
        const float ext = std::abs(glm::dot(h.toRoad, h.axisX)) * h.half.x + std::abs(glm::dot(h.toRoad, h.axisY)) * h.half.y;
        const glm::vec2 c = h.center + h.toRoad * (ext + 1.1f);
        const float y = lots.surfaceAt(c).value_or(h.baseY);
        const glm::vec2 along(-h.toRoad.y, h.toRoad.x);
        // übervolle Tonne mit offenem Deckel
        const glm::vec2 bin = c + along * 1.3f;
        addBox(mesh, glm::vec3(bin.x, y + 0.5f, bin.y), glm::vec3(0.62f, 1.0f, 0.62f), hexc(0x3c4a3c), Material::Metal);
        appendBeam(mesh, glm::vec3(bin.x, y + 1.0f, bin.y) - glm::vec3(h.toRoad.x, 0, h.toRoad.y) * 0.3f,
                   glm::vec3(bin.x, y + 1.5f, bin.y) - glm::vec3(h.toRoad.x, 0, h.toRoad.y) * 0.45f, 0.62f, 0.05f,
                   hexc(0x2c382c), Material::Metal);
        const int bags = std::clamp(static_cast<int>((h.garbage - 1.0f) * 5.0f) + 2, 2, 12);
        uint32_t r = static_cast<uint32_t>(h.lot * 2654435761u + h.house * 40503u);
        for (int i = 0; i < bags; ++i) {
            r = r * 1664525u + 1013904223u;
            const float a = static_cast<float>(i) * 2.39996f;
            const float rad = 0.35f * std::sqrt(static_cast<float>(i));
            const glm::vec2 q = c + along * (std::cos(a) * rad) + h.toRoad * (std::sin(a) * rad * 0.6f);
            const float s = 0.55f + static_cast<float>((r >> 8) % 100) * 0.003f;
            const float lift = i >= 7 ? 0.4f : 0.0f;
            const size_t mark = mesh.vertices.size();
            appendSphere(mesh, glm::vec3(q.x, y - 0.05f + lift, q.y), glm::vec3(s, s * 0.85f, s), bagColors[(r >> 16) % 4],
                         5, 9);
            mesh.setMaterial(mark, materialValue(Material::Fabric));
            addCylinder(mesh, glm::vec3(q.x, y + lift + s * 0.75f, q.y), 0.05f, 0.12f, bagColors[(r >> 16) % 4],
                        Material::Fabric, 5);
        }
    }
    return mesh;
}

} // namespace tt
