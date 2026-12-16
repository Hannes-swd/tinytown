#include "game/Emergency.h"

#include "city/Lots.h"
#include "game/Traffic.h"
#include "game/VehicleCatalog.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tt {

namespace {

// Wahrscheinlichkeit je Haus und Sekunde: bei 100 Häusern etwa alle 5 Minuten ein Ereignis
constexpr float kPerHouseRate = 1.0f / 30000.0f;
constexpr float kRebuildAfter = 240.0f; // Ruine wird nach 4 Minuten wieder aufgebaut
constexpr float kBurnDownAfter = 40.0f; // so lange darf ein Haus in vollem Brand stehen

float frac(float x) { return x - std::floor(x); }
float hash1(float x) { return frac(std::sin(x * 12.9898f) * 43758.5453f); }

Service serviceOf(CivicType t) {
    return t == CivicType::FireStation ? Service::Fire : t == CivicType::Hospital ? Service::Medic : Service::Police;
}

float polygonArea(const Polyline& p) {
    float a = 0.0f;
    for (size_t i = 0; i < p.size(); ++i) {
        const glm::vec2 u = p[i];
        const glm::vec2 v = p[(i + 1) % p.size()];
        a += u.x * v.y - v.x * u.y;
    }
    return std::abs(a) * 0.5f;
}

struct ServiceVehicle {
    const char* piece;
    const char* palette;
};
ServiceVehicle vehicleOf(Service s) {
    switch (s) {
    case Service::Fire: return {"truck_fire", "Feuerwehr"};
    case Service::Medic: return {"van_ambulance", "Rettungswagen"};
    default: return {"car_police", "Polizei"};
    }
}

const char* vehicleWord(Service s) {
    return s == Service::Fire ? "Feuerwehr" : s == Service::Medic ? "Rettungswagen" : "Polizei";
}
const char* stationWord(Service s) {
    return s == Service::Fire ? "Feuerwache" : s == Service::Medic ? "Krankenhaus" : "Polizeiwache";
}

} // namespace

const char* eventName(EventKind kind) {
    switch (kind) {
    case EventKind::HouseFire: return "Hausbrand";
    case EventKind::ChimneyFire: return "Schornsteinbrand";
    case EventKind::Medical: return "Notfall";
    case EventKind::IceFall: return "Sturz auf Glatteis";
    case EventKind::Burglary: return "Einbruch";
    case EventKind::Shoplifting: return "Ladendiebstahl";
    case EventKind::CarCrash: return "Verkehrsunfall";
    default: return "?";
    }
}

const char* serviceName(Service s) { return stationWord(s); }

float Emergency::radiusFor(int level) {
    static const float r[] = {0.0f, 140.0f, 200.0f, 270.0f};
    return r[std::clamp(level, 1, 3)];
}

uint32_t Emergency::rnd() {
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return m_random;
}

void Emergency::clear() {
    m_events.clear();
    m_returning.clear();
    m_ruins.clear();
    m_lotsVersion = 0xFFFFFFFFu;
}

const StationInfo* Emergency::station(uint32_t lot) const {
    for (const StationInfo& s : m_stations) {
        if (s.lot == lot) {
            return &s;
        }
    }
    return nullptr;
}

float Emergency::rebuildIn(uint32_t lot, uint32_t house) const {
    const auto it = m_ruins.find({lot, house});
    return it == m_ruins.end() ? -1.0f : it->second;
}

// ---------------------------------------------------------------------------
// Wachen und Ruinen aus den Grundstücken
// ---------------------------------------------------------------------------
void Emergency::refreshStations(const LotCollection& lots) {
    m_stations.clear();
    for (const auto& [id, lot] : lots.lots()) {
        if (lot.civic != CivicType::FireStation && lot.civic != CivicType::Hospital && lot.civic != CivicType::Police) {
            continue;
        }
        StationInfo s;
        s.lot = id;
        s.service = serviceOf(lot.civic);
        if (!lot.layout.houses.empty()) {
            const LotLayout::House& h = lot.layout.houses[0];
            s.position = h.center - h.axisY * h.halfSize.y; // Vorderseite (Tore zur Straße)
        } else if (!lot.outline.empty()) {
            glm::vec2 c(0.0f);
            for (const glm::vec2& p : lot.outline) {
                c += p;
            }
            s.position = c / static_cast<float>(lot.outline.size());
        }
        s.baseY = lots.surfaceAt(s.position).value_or(LotCollection::kLotHeight);
        s.radius = radiusFor(lot.civicLevel);
        // mehr Fläche = mehr Platz in der Halle: je 900 m² ein Fahrzeug mehr
        const int bonus = static_cast<int>(polygonArea(lot.outline) / 900.0f);
        s.vehicles = std::clamp(lot.civicLevel + bonus, 1, 6);
        m_stations.push_back(s);
    }
    // Ruinen: neue (z. B. aus einem Spielstand) bekommen einen Zeitpunkt zum Wiederaufbau, alte fallen weg
    std::map<std::pair<uint32_t, uint32_t>, float> keep;
    for (const auto& [id, lot] : lots.lots()) {
        for (uint32_t h : lot.ruins) {
            const auto it = m_ruins.find({id, h});
            keep[{id, h}] = it != m_ruins.end() ? it->second : kRebuildAfter;
        }
    }
    m_ruins = std::move(keep);
    m_houses = 0;
    for (const LotCollection::HouseHit& hit : lots.houseHits()) {
        const Lot* lot = lots.lot(hit.lot);
        if (lot && lot->civic == CivicType::None && !hit.ruin) {
            ++m_houses;
        }
    }
}

// ---------------------------------------------------------------------------
// Ereignis anlegen
// ---------------------------------------------------------------------------
bool Emergency::startEvent(EventKind kind, int hitIndex, glm::vec2 roadSpot, LotCollection& lots, Traffic& traffic) {
    Event e;
    e.id = m_nextId++;
    e.kind = kind;
    if (kind == EventKind::CarCrash) {
        // zwei Autos stoßen am Straßenrand zusammen, schräg zueinander, aus dem Motor qualmt es
        static const char* cars[] = {"car_small", "car_compact", "car_sedan", "car_wagon", "car_suv"};
        for (int k = 0; k < 2; ++k) {
            const int model = vehicleModelIndex(cars[rnd() % 5]);
            const int pal = pickVehiclePalette(vehicleModels()[static_cast<size_t>(model)], rndf());
            const float yaw = k == 0 ? 0.32f + 0.2f * rndf() : -(0.45f + 0.25f * rndf());
            const uint32_t w = traffic.placeWreck(model, pal, roadSpot, yaw);
            if (w == 0) {
                break;
            }
            e.wrecks.push_back(w);
        }
        if (e.wrecks.size() < 2) {
            for (uint32_t w : e.wrecks) {
                traffic.release(w);
            }
            return false;
        }
        glm::vec3 a(0.0f);
        glm::vec3 b(0.0f);
        glm::vec3 fa(0.0f);
        glm::vec3 fb(0.0f);
        traffic.vehiclePose(e.wrecks[0], a, fa);
        traffic.vehiclePose(e.wrecks[1], b, fb);
        e.focus = (a + b) * 0.5f + glm::vec3(0.0f, 0.9f, 0.0f);
        e.pos = glm::vec2(e.focus.x, e.focus.z);
        e.baseY = e.focus.y - 0.9f;
        e.topY = e.baseY + 1.6f;
        e.fire = 0.45f;
        e.need[0] = e.need[1] = e.need[2] = 1;
        m_events.push_back(std::move(e));
        return true;
    }
    const auto& hits = lots.houseHits();
    if (hitIndex < 0 || static_cast<size_t>(hitIndex) >= hits.size()) {
        return false;
    }
    const LotCollection::HouseHit& h = hits[static_cast<size_t>(hitIndex)];
    e.lot = h.lot;
    e.house = h.house;
    e.pos = h.center;
    e.axisX = h.axisX;
    e.axisY = h.axisY;
    e.half = h.halfSize;
    e.baseY = h.baseY;
    e.topY = h.topY;
    const glm::vec2 front = h.center - h.axisY * h.halfSize.y;
    e.front = front;
    switch (kind) {
    case EventKind::HouseFire:
        e.fire = 0.3f;
        e.need[0] = 2;
        e.focus = glm::vec3(h.center.x, glm::mix(h.baseY, h.topY, 0.55f), h.center.y);
        break;
    case EventKind::ChimneyFire: {
        e.fire = 0.25f;
        e.need[0] = 1;
        const glm::vec2 c = h.center + h.axisX * (h.halfSize.x * 0.35f);
        e.focus = glm::vec3(c.x, h.topY - 0.4f, c.y);
        break;
    }
    case EventKind::Medical:
    case EventKind::IceFall:
        e.need[1] = 1;
        e.focus = glm::vec3(front.x, h.baseY + 1.0f, front.y);
        break;
    default: // Einbruch, Ladendiebstahl
        e.need[2] = 1;
        e.focus = glm::vec3(front.x, h.baseY + 1.0f, front.y);
        break;
    }
    if (kind == EventKind::IceFall) {
        // auf dem Gehweg vor dem Haus
        e.pos = front - h.axisY * 2.5f;
        e.focus = glm::vec3(e.pos.x, h.baseY + 0.5f, e.pos.y);
    }
    m_events.push_back(std::move(e));
    return true;
}

bool Emergency::trigger(EventKind kind, glm::vec2 p, LotCollection& lots, Traffic& traffic) {
    refreshStations(lots);
    m_lotsVersion = lots.version();
    if (kind == EventKind::CarCrash) {
        return startEvent(kind, -1, p, lots, traffic);
    }
    int best = -1;
    float bestD = 1e9f;
    const auto& hits = lots.houseHits();
    for (size_t i = 0; i < hits.size(); ++i) {
        const Lot* lot = lots.lot(hits[i].lot);
        if (!lot || lot->civic != CivicType::None || hits[i].ruin) {
            continue;
        }
        if (kind == EventKind::Shoplifting &&
            !lots.isShop(hits[i].lot, hits[i].house)) { // auch Blöcke des Blockrands
            continue;
        }
        const float d = glm::distance(hits[i].center, p);
        if (d < bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return startEvent(kind, best, p, lots, traffic);
}

// ---------------------------------------------------------------------------
// Fahrzeuge schicken
// ---------------------------------------------------------------------------
int Emergency::onScene(const Event& e, Service s) const {
    int n = 0;
    for (const Unit& u : e.units) {
        if (u.service == s && u.state == 1 && u.onScene > 2.5f) {
            ++n;
        }
    }
    return n;
}

void Emergency::dispatchMissing(Event& e, Traffic& traffic) {
    for (int si = 0; si < kServices; ++si) {
        const Service s = static_cast<Service>(si);
        if (e.need[si] == 0 || e.done[si]) {
            continue;
        }
        int active = 0;
        for (const Unit& u : e.units) {
            active += (u.service == s && u.state < 2) ? 1 : 0;
        }
        bool inRange = false;
        while (active < e.need[si]) {
            StationInfo* best = nullptr;
            float bestD = 1e9f;
            for (StationInfo& st : m_stations) {
                if (st.service != s) {
                    continue;
                }
                const float d = glm::distance(st.position, e.pos);
                if (d > st.radius) {
                    continue;
                }
                inRange = true;
                if (st.busy < st.vehicles && d < bestD) {
                    bestD = d;
                    best = &st;
                }
            }
            if (!best) {
                break; // alle unterwegs: später nochmal
            }
            const ServiceVehicle sv = vehicleOf(s);
            const uint32_t id = traffic.dispatch(vehicleModelIndex(sv.piece), vehiclePaletteIndex(sv.palette),
                                                 best->position, e.pos, true);
            if (id == 0) {
                break; // kein Weg / Ausfahrt gerade zugestellt
            }
            Unit u;
            u.vehicle = id;
            u.service = s;
            u.station = best->lot;
            u.home = best->position;
            e.units.push_back(u);
            ++best->busy;
            ++active;
        }
        if (active == 0) {
            bool any = false;
            for (const StationInfo& st : m_stations) {
                any |= st.service == s && glm::distance(st.position, e.pos) <= st.radius;
            }
            e.unreachable[si] = !any;
        } else {
            e.unreachable[si] = false;
        }
        (void)inRange;
    }
}

void Emergency::sendHome(Unit& u, Traffic& traffic, bool siren, glm::vec2 to) {
    if (u.state == 1) {
        traffic.setSiren(u.vehicle, false);
        if (!traffic.sendTo(u.vehicle, to, siren)) {
            traffic.release(u.vehicle);
        }
    } else {
        traffic.release(u.vehicle); // noch auf der Anfahrt: dreht ab (verschwindet ungesehen)
    }
    u.state = 2;
    m_returning.push_back(u);
}

void Emergency::finish(Event& e, Traffic& traffic) {
    for (Unit& u : e.units) {
        if (u.state < 2) {
            sendHome(u, traffic, false, u.home);
        }
    }
    for (uint32_t w : e.wrecks) {
        traffic.release(w);
    }
    e.wrecks.clear();
    e.over = true;
}

// ---------------------------------------------------------------------------
// Ablauf eines Einsatzes
// ---------------------------------------------------------------------------
void Emergency::updateEvent(Event& e, float dt, LotCollection& lots, Traffic& traffic) {
    e.age += dt;
    // Haus abgerissen oder umgebaut? Dann ist der Einsatz vorbei
    if (e.kind != EventKind::CarCrash) {
        const Lot* lot = lots.lot(e.lot);
        if (!lot || !lots.hasHouse(e.lot, e.house) || lot->ruins.count(e.house) > 0) { // Häuser und Blöcke
            finish(e, traffic);
            return;
        }
    }
    // Fahrzeuge: angekommen? verschwunden?
    for (size_t i = 0; i < e.units.size();) {
        Unit& u = e.units[i];
        if (u.state < 2) {
            const Traffic::MissionState ms = traffic.missionState(u.vehicle);
            if (ms == Traffic::MissionState::Gone) {
                e.units.erase(e.units.begin() + static_cast<long long>(i));
                continue;
            }
            if (ms == Traffic::MissionState::Arrived) {
                if (u.state == 0) {
                    u.state = 1;
                    traffic.vehiclePose(u.vehicle, u.pose, u.forward);
                }
                u.onScene += dt;
            }
        }
        ++i;
    }
    e.retry -= dt;
    if (e.retry <= 0.0f) {
        e.retry = 2.0f;
        dispatchMissing(e, traffic);
    }

    const bool fireKind = e.kind == EventKind::HouseFire || e.kind == EventKind::ChimneyFire || e.kind == EventKind::CarCrash;
    // --- Feuer ---------------------------------------------------------------
    if (fireKind && !e.done[0]) {
        const int crews = onScene(e, Service::Fire);
        if (crews > 0) {
            const float rate = e.kind == EventKind::HouseFire ? 0.028f : e.kind == EventKind::ChimneyFire ? 0.045f : 0.07f;
            e.fire -= dt * rate * static_cast<float>(crews);
            e.fullFor = 0.0f;
        } else if (e.kind == EventKind::CarCrash) {
            if (e.unreachable[0]) {
                e.fire -= dt * 0.006f; // qualmt aus
            }
        } else {
            e.fire += dt * (e.kind == EventKind::HouseFire ? 0.011f : 0.007f);
            if (e.fire >= 1.0f) {
                e.fire = 1.0f;
                e.fullFor += dt;
            }
        }
        if (e.kind == EventKind::ChimneyFire && e.fire >= 1.0f) {
            // greift auf das Haus über
            e.kind = EventKind::HouseFire;
            e.fire = 0.55f;
            e.fullFor = 0.0f;
            e.need[0] = 2;
            e.focus = glm::vec3(e.pos.x, glm::mix(e.baseY, e.topY, 0.55f), e.pos.y);
        }
        if (e.kind == EventKind::HouseFire && e.fullFor > kBurnDownAfter) {
            // niemand kam rechtzeitig: das Haus brennt nieder
            lots.setRuin(e.lot, e.house, true);
            m_ruins[{e.lot, e.house}] = kRebuildAfter;
            finish(e, traffic);
            return;
        }
        if (e.fire <= 0.0f) {
            e.fire = 0.0f;
            e.done[0] = true;
        }
    }
    if (e.done[0]) {
        e.afterFire += dt;
        if (e.afterFire > 6.0f) { // Schläuche einrollen, dann zurück zur Wache
            for (Unit& u : e.units) {
                if (u.service == Service::Fire && u.state < 2) {
                    sendHome(u, traffic, false, u.home);
                }
            }
        }
    }
    // --- Rettung ---------------------------------------------------------------
    if (e.need[1] > 0 && !e.done[1]) {
        const bool fireClear = e.need[0] == 0 || e.done[0] || e.unreachable[0];
        for (Unit& u : e.units) {
            if (u.service != Service::Medic || u.state != 1 || u.onScene < 2.5f || !fireClear) {
                continue;
            }
            if (e.workLeft <= 0.0f) {
                e.workLeft = e.kind == EventKind::Medical ? 14.0f : 10.0f;
            }
            e.workLeft -= dt;
            if (e.workLeft <= 0.0f) {
                // Patient an Bord: mit Blaulicht ins eigene Krankenhaus
                e.done[1] = true;
                sendHome(u, traffic, true, u.home);
            }
            break;
        }
    }
    // --- Polizei ---------------------------------------------------------------
    if (e.need[2] > 0 && !e.done[2]) {
        const int cops = onScene(e, Service::Police);
        if (cops > 0) {
            if (e.kind == EventKind::CarCrash) {
                // nimmt den Unfall auf, solange gerettet wird, und bleibt danach noch eine Weile
                const bool rescued = e.done[1] || e.unreachable[1];
                if (rescued) {
                    if (e.policeAfter < 0.0f) {
                        e.policeAfter = 15.0f;
                    }
                    e.policeAfter -= dt;
                    if (e.policeAfter <= 0.0f) {
                        e.done[2] = true;
                    }
                }
            } else {
                if (e.policeAfter < 0.0f) {
                    e.policeAfter = e.kind == EventKind::Burglary ? 18.0f : 12.0f;
                }
                e.policeAfter -= dt;
                if (e.policeAfter <= 0.0f) {
                    e.done[2] = true;
                }
            }
            if (e.done[2]) {
                for (Unit& u : e.units) {
                    if (u.service == Service::Police && u.state < 2) {
                        sendHome(u, traffic, false, u.home);
                    }
                }
            }
        }
    }
    // --- Ende ------------------------------------------------------------------
    bool allDone = true;
    bool anyUnit = false;
    for (int si = 0; si < kServices; ++si) {
        if (e.need[si] > 0 && !e.done[si]) {
            allDone = false;
        }
    }
    for (const Unit& u : e.units) {
        anyUnit |= u.state < 2;
    }
    if (allDone && !anyUnit) {
        finish(e, traffic);
        return;
    }
    // Ohne Hilfe: Notfälle und Polizeieinsätze verlaufen sich, der Unfall wird irgendwann abgeschleppt
    if (!fireKind && !anyUnit && e.age > 150.0f) {
        finish(e, traffic);
    } else if (e.kind == EventKind::CarCrash && !anyUnit && e.age > 180.0f) {
        finish(e, traffic);
    } else if (e.age > 900.0f) {
        finish(e, traffic);
    }
}

void Emergency::update(float dt, float now, LotCollection& lots, Traffic& traffic) {
    (void)now;
    if (lots.version() != m_lotsVersion) {
        m_lotsVersion = lots.version();
        refreshStations(lots);
    }
    // unterwegs zählen: Einsätze und Heimfahrten
    for (StationInfo& st : m_stations) {
        st.busy = 0;
    }
    auto countBusy = [&](const Unit& u) {
        for (StationInfo& st : m_stations) {
            if (st.lot == u.station) {
                ++st.busy;
            }
        }
    };
    for (size_t i = 0; i < m_returning.size();) {
        if (traffic.missionState(m_returning[i].vehicle) == Traffic::MissionState::Gone) {
            m_returning[i] = m_returning.back();
            m_returning.pop_back();
        } else {
            countBusy(m_returning[i]);
            ++i;
        }
    }
    for (const Event& e : m_events) {
        for (const Unit& u : e.units) {
            if (u.state < 2) {
                countBusy(u);
            }
        }
    }

    for (Event& e : m_events) {
        if (!e.over) {
            updateEvent(e, dt, lots, traffic);
        }
    }
    m_events.erase(std::remove_if(m_events.begin(), m_events.end(), [](const Event& e) { return e.over; }),
                   m_events.end());

    // Ruinen nach einer Weile wieder aufbauen (Bauanimation)
    for (auto it = m_ruins.begin(); it != m_ruins.end();) {
        it->second -= dt;
        if (it->second <= 0.0f) {
            const auto key = it->first;
            it = m_ruins.erase(it);
            lots.setRuin(key.first, key.second, false);
        } else {
            ++it;
        }
    }

    // Neue Ereignisse: jedes Haus mit derselben kleinen Wahrscheinlichkeit
    // Wetter: Glatteis und schlechte Sicht machen Stürze und Unfälle häufiger (Anteil 0,28 der Ereignisse)
    const float rate = static_cast<float>(m_houses) * kPerHouseRate * m_rateFactor * (0.72f + 0.28f * m_weatherRisk);
    const int maxEvents = 2 + m_houses / 50;
    if (rate > 0.0f && static_cast<int>(m_events.size()) < maxEvents && rndf() < rate * dt) {
        float weights[] = {0.15f, 0.15f, 0.2f, 0.14f, 0.12f, 0.1f, 0.14f};
        weights[static_cast<int>(EventKind::IceFall)] *= m_weatherRisk;
        weights[static_cast<int>(EventKind::CarCrash)] *= m_weatherRisk;
        float sum = 0.0f;
        for (float w : weights) {
            sum += w;
        }
        float r = rndf() * sum;
        int k = 0;
        for (; k < static_cast<int>(EventKind::Count) - 1; ++k) {
            r -= weights[k];
            if (r < 0.0f) {
                break;
            }
        }
        EventKind kind = static_cast<EventKind>(k);
        if (kind == EventKind::CarCrash) {
            glm::vec2 spot;
            if (traffic.randomRoadSpot(spot, true)) {
                startEvent(kind, -1, spot, lots, traffic);
            }
        } else {
            // zufälliges Haus (keine Ruine, kein öffentliches Gebäude, nicht schon im Einsatz)
            const auto& hits = lots.houseHits();
            for (int attempt = 0; attempt < 10 && !hits.empty(); ++attempt) {
                const int i = static_cast<int>(rnd() % hits.size());
                const LotCollection::HouseHit& h = hits[static_cast<size_t>(i)];
                const Lot* lot = lots.lot(h.lot);
                if (!lot || lot->civic != CivicType::None || h.ruin) {
                    continue;
                }
                const bool shop = lots.isShop(h.lot, h.house); // Häuser und Blöcke des Blockrands
                if (kind == EventKind::Shoplifting && !shop) {
                    kind = EventKind::Burglary;
                }
                bool busy = false;
                for (const Event& e : m_events) {
                    busy |= e.lot == h.lot && e.house == h.house;
                }
                if (!busy) {
                    startEvent(kind, i, {}, lots, traffic);
                    break;
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Anzeige
// ---------------------------------------------------------------------------
std::vector<EventMarker> Emergency::markers() const {
    std::vector<EventMarker> out;
    for (const Event& e : m_events) {
        EventMarker m;
        m.id = e.id;
        m.kind = e.kind;
        m.fire = e.fire;
        m.position = e.kind == EventKind::CarCrash || e.kind == EventKind::IceFall
                         ? e.focus + glm::vec3(0.0f, 3.2f, 0.0f)
                         : glm::vec3(e.pos.x, e.topY + 2.5f, e.pos.y);
        std::string status;
        for (int si = 0; si < kServices; ++si) {
            if (e.need[si] == 0 || e.done[si]) {
                continue;
            }
            const Service s = static_cast<Service>(si);
            int driving = 0;
            int there = 0;
            for (const Unit& u : e.units) {
                if (u.service == s && u.state == 0) {
                    ++driving;
                } else if (u.service == s && u.state == 1) {
                    ++there;
                }
            }
            std::string line;
            if (there > 0) {
                line = std::string(vehicleWord(s)) + " vor Ort";
            } else if (driving > 0) {
                line = std::string(vehicleWord(s)) + " unterwegs";
            } else if (e.unreachable[si]) {
                line = std::string(s == Service::Medic ? "kein " : "keine ") + stationWord(s) + " in Reichweite";
                m.unreachable = true;
            } else {
                line = std::string(vehicleWord(s)) + ": alle Fahrzeuge im Einsatz";
            }
            status += (status.empty() ? "" : "\n") + line;
        }
        m.status = status;
        if (e.kind == EventKind::CarCrash || e.kind == EventKind::IceFall) {
            m.ground = glm::vec3(e.focus.x, e.baseY, e.focus.z);
            if (e.kind == EventKind::IceFall) {
                m.ground.y = e.focus.y - 0.5f;
            }
        } else {
            m.ground = glm::vec3(e.front.x, e.baseY, e.front.y);
        }
        m.outward = -e.axisY;
        m.medicHere = onScene(e, Service::Medic) > 0;
        m.policeHere = onScene(e, Service::Police) > 0;
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<InstanceData> Emergency::particles(float now) const {
    std::vector<InstanceData> out;
    auto add = [&](glm::vec3 p, float alpha, float seed, float size, float tint) {
        if (alpha > 0.003f) {
            out.push_back({glm::translate(glm::mat4(1.0f), p), glm::vec4(alpha, seed, size, tint)});
        }
    };
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::vec3 wind(0.85f, 0.0f, 0.35f);
    for (const Event& e : m_events) {
        const float sid = static_cast<float>(e.id) * 7.13f;
        const float steam = e.done[0] ? std::max(0.0f, 1.0f - e.afterFire / 14.0f) : 0.0f;
        if (e.fire <= 0.0f && steam <= 0.0f) {
            continue;
        }
        // --- Flammen ---
        std::vector<glm::vec3> emitters;
        float flameScale = 1.0f;
        if (e.kind == EventKind::HouseFire && e.fire > 0.0f) {
            const int n = 4 + static_cast<int>(10.0f * e.fire);
            for (int k = 0; k < n; ++k) {
                const float a = hash1(sid + static_cast<float>(k) * 3.1f);
                const float b = hash1(sid + static_cast<float>(k) * 5.7f + 1.0f);
                const float c = hash1(sid + static_cast<float>(k) * 1.9f + 2.0f);
                glm::vec2 q;
                float y;
                if (k % 3 == 0) { // Dach
                    q = e.pos + e.axisX * ((a - 0.5f) * 1.6f * e.half.x) + e.axisY * ((b - 0.5f) * 1.6f * e.half.y);
                    y = e.topY - 1.2f - c * 1.5f;
                } else { // aus den Fenstern
                    const int side = static_cast<int>(b * 4.0f);
                    const float t = (a - 0.5f) * 1.7f;
                    const glm::vec2 ax = side < 2 ? e.axisX : e.axisY;
                    const glm::vec2 an = side < 2 ? e.axisY : e.axisX;
                    const float hl = side < 2 ? e.half.x : e.half.y;
                    const float hn = (side < 2 ? e.half.y : e.half.x) + 0.15f;
                    q = e.pos + ax * (t * hl) + an * ((side % 2 == 0 ? -1.0f : 1.0f) * hn);
                    y = glm::mix(e.baseY + 1.2f, e.topY - 2.0f, c);
                }
                emitters.push_back(glm::vec3(q.x, y, q.y));
            }
            flameScale = 0.6f + 0.9f * e.fire;
        } else if (e.kind == EventKind::ChimneyFire && e.fire > 0.0f) {
            emitters.push_back(e.focus);
            emitters.push_back(e.focus + glm::vec3(0.3f, -0.2f, 0.2f));
            flameScale = 0.45f + 0.4f * e.fire;
        } else if (e.kind == EventKind::CarCrash && e.fire > 0.35f) {
            emitters.push_back(e.focus);
            flameScale = (e.fire - 0.3f) * 1.4f;
        }
        for (size_t k = 0; k < emitters.size(); ++k) {
            const float ks = static_cast<float>(k) * 0.731f + sid;
            for (int j = 0; j < 6; ++j) {
                const float seed = hash1(ks + static_cast<float>(j) * 0.37f);
                const float phase = frac(now * (1.3f + 0.5f * seed) + seed + static_cast<float>(j) / 6.0f);
                const glm::vec3 sway(std::sin(now * 5.0f + seed * 20.0f) * 0.18f, 0.0f, std::cos(now * 4.3f + seed * 13.0f) * 0.18f);
                const glm::vec3 p = emitters[k] + up * (phase * (1.0f + 2.0f * flameScale)) + sway * phase +
                                    wind * (phase * phase * 0.6f);
                const float size = (0.45f + 0.75f * flameScale) * (1.0f - phase * 0.65f);
                const float alpha = std::pow(1.0f - phase, 0.7f) * 0.95f;
                add(p, alpha, seed, size, 2.0f + (1.0f - phase)); // 3 = heißer Kern (gelb), 2 = Spitze (rot)
            }
        }
        // --- Rauch (dunkel beim Brand, hell als Dampf nach dem Löschen) ---
        glm::vec3 source = e.kind == EventKind::HouseFire ? glm::vec3(e.pos.x, e.topY - 0.5f, e.pos.y) : e.focus;
        const float strength = std::max(e.fire, steam * 0.6f);
        const float big = e.kind == EventKind::HouseFire ? 1.0f : e.kind == EventKind::ChimneyFire ? 0.55f : 0.45f;
        const int puffs = 8 + static_cast<int>(36.0f * strength * big);
        const float dark = e.fire > 0.0f ? (e.kind == EventKind::CarCrash ? 0.75f : 0.9f) * std::min(1.0f, 0.4f + e.fire) : 0.15f;
        for (int j = 0; j < puffs; ++j) {
            const float seed = hash1(sid + static_cast<float>(j) * 1.37f + 9.0f);
            const float phase = frac(now / (7.0f + 3.0f * seed) + static_cast<float>(j) / static_cast<float>(puffs) + seed * 0.3f);
            const glm::vec3 drift(std::sin(seed * 31.0f + phase * 4.0f), 0.0f, std::cos(seed * 17.0f + phase * 3.0f));
            const glm::vec3 p = source + up * (phase * 20.0f * (0.35f + 0.65f * big)) + wind * (phase * phase * 12.0f) +
                                drift * (0.4f + phase * 2.5f);
            const float size = (0.9f + phase * 5.5f) * (0.45f + 0.55f * big) * (0.6f + 0.4f * strength);
            const float alpha = std::min(phase / 0.06f, 1.0f) * std::pow(1.0f - phase, 1.4f) * 0.85f * std::min(1.0f, strength * 1.6f);
            add(p, alpha, seed, size, dark);
        }
        // --- Wasserstrahl aus jedem Löschfahrzeug vor Ort ---
        if (e.fire > 0.0f) {
            for (const Unit& u : e.units) {
                if (u.service != Service::Fire || u.state != 1 || u.onScene < 1.5f) {
                    continue;
                }
                const glm::vec3 a = u.pose + up * 3.2f + u.forward * 1.2f;
                glm::vec3 target = e.focus;
                if (e.kind == EventKind::HouseFire) {
                    // auf die Hauswand zum Fahrzeug hin, etwa auf halber Höhe
                    const glm::vec2 d = glm::vec2(a.x, a.z) - e.pos;
                    const float dx = std::clamp(glm::dot(d, e.axisX), -e.half.x, e.half.x);
                    const float dy = std::clamp(glm::dot(d, e.axisY), -e.half.y, e.half.y);
                    const glm::vec2 w = e.pos + e.axisX * dx + e.axisY * dy;
                    target = glm::vec3(w.x, glm::mix(e.baseY, e.topY, 0.6f), w.y);
                }
                const float dist = glm::distance(a, target);
                const float arc = 1.5f + dist * 0.18f;
                for (int j = 0; j < 30; ++j) {
                    const float t = frac(now * 0.9f + static_cast<float>(j) / 30.0f);
                    const float seed = hash1(static_cast<float>(u.vehicle) + static_cast<float>(j) * 0.71f);
                    const glm::vec3 p = glm::mix(a, target, t) + up * (std::sin(t * glm::pi<float>()) * arc) +
                                        glm::vec3(seed - 0.5f, 0.0f, hash1(seed) - 0.5f) * (0.25f * t);
                    add(p, 0.7f, seed, 0.16f + 0.3f * t, -1.0f);
                }
                for (int j = 0; j < 8; ++j) { // Sprühnebel an der Wand
                    const float seed = hash1(static_cast<float>(u.vehicle) * 3.0f + static_cast<float>(j));
                    const float ph = frac(now * 0.7f + seed);
                    const glm::vec3 p = target + glm::vec3(seed - 0.5f, ph * 1.2f - 0.6f, hash1(seed * 2.0f) - 0.5f) * 1.6f;
                    add(p, (1.0f - ph) * 0.55f, seed, 0.6f + ph * 0.9f, -1.0f);
                }
            }
        }
    }
    return out;
}

std::vector<PointLight> Emergency::lights(float now) const {
    std::vector<PointLight> out;
    for (const Event& e : m_events) {
        if (e.fire <= 0.0f) {
            continue;
        }
        const float sid = static_cast<float>(e.id);
        const float flicker = 0.72f + 0.18f * std::sin(now * 17.0f + sid) * std::sin(now * 7.3f + sid * 2.0f) +
                              0.1f * std::sin(now * 31.0f + sid * 5.0f);
        PointLight l;
        const bool house = e.kind == EventKind::HouseFire;
        l.position = house ? glm::vec3(e.pos.x, e.topY + 0.5f, e.pos.y) : e.focus + glm::vec3(0.0f, 1.0f, 0.0f);
        l.radius = house ? 16.0f + 12.0f * e.fire : 8.0f;
        l.color = glm::vec3(1.0f, 0.42f, 0.1f);
        l.intensity = (house ? 30.0f + 40.0f * e.fire : 14.0f * e.fire) * flicker;
        out.push_back(l);
        if (house) { // zweites Licht unten an der Fassade
            l.position = glm::vec3(e.pos.x, e.baseY + 2.5f, e.pos.y) - glm::vec3(e.axisY.x, 0.0f, e.axisY.y) * (e.half.y + 1.5f);
            l.radius = 12.0f;
            l.intensity *= 0.6f;
            out.push_back(l);
        }
    }
    return out;
}

} // namespace tt
