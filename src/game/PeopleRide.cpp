// Fahrgäste: warten an Haltestellen und Bahnsteigen, steigen durch die Türen von Bus, Straßenbahn und Zug
// aus und ein. Wie viele es sind, kommt aus Transit/Railway (Wartende, Aussteiger je Halt).
#include "game/People.h"

#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "game/Railway.h"
#include "game/Traffic.h"
#include "game/Transit.h"
#include "game/VehicleCatalog.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

constexpr float kRideRadius = 150.0f; // wie kActiveRadius: nur in der Nähe des Kameraziels
constexpr float kClimbTime = 0.9f;    // so lange dauert ein Schritt durch die Tür
constexpr int kMaxBusWait = 8;
constexpr int kMaxRailWait = 12;

float smooth(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

float angleTo(float from, float to) {
    float d = std::fmod(to - from, 6.2831853f);
    if (d > 3.14159265f) {
        d -= 6.2831853f;
    } else if (d < -3.14159265f) {
        d += 6.2831853f;
    }
    return d;
}

// Türen je Modell (Lage wie in tools/blender/transit_kit.py, make_slide_doors; +z = vorn)
struct RideDoors {
    int model = -1;
    float x = 1.27f;        // Außenwand
    float sill = 0.4f;      // Türschwelle über dem Boden des Fahrzeugs
    float lastEnter = 7.0f; // danach steigt niemand mehr ein
    bool rail = false;
    std::vector<float> z;
    std::vector<uint8_t> in, out;
};

const RideDoors* doorsOf(int model) {
    static const std::vector<RideDoors> all = {
        // Bus: vorn einsteigen, in der Mitte aussteigen
        {vehicleModelIndex("bus_city"), 1.27f, 0.44f, 6.9f, false, {4.1f, -0.575f}, {1, 0}, {0, 1}},
        {vehicleModelIndex("tram_car"), 1.22f, 0.32f, 6.9f, false, {3.6f, 0.0f, -3.6f}, {1, 1, 1}, {1, 1, 1}},
        {vehicleModelIndex("train_coach"), 1.41f, 1.15f, 15.8f, true, {6.0f, -6.0f}, {1, 1}, {1, 1}},
    };
    for (const RideDoors& d : all) {
        if (d.model == model) {
            return &d;
        }
    }
    return nullptr;
}

} // namespace

const People::Platform* People::platform(uint32_t key) const {
    for (const Platform& pl : m_platforms) {
        if (pl.key == key) {
            return &pl;
        }
    }
    return nullptr;
}

float People::platformY(const Platform& pl, glm::vec2 q) const {
    if (!pl.rail) { // Haltestelle am Gehweg: neben ihr kann schon der Hang beginnen
        const float g = groundY(q);
        return std::abs(g - pl.y) < 0.12f ? std::max(g, pl.y) : g;
    }
    const float b = glm::dot(q - pl.c, pl.out);
    if (b < -pl.edge) { // zwischen Bahnsteig und Gleis
        const float g = groundAt(q, pl.y - pl.rise);
        return glm::mix(pl.y, std::min(g, pl.y), smooth((-pl.edge - b) / 0.35f));
    }
    return pl.y - pl.rise * smooth((b - pl.depth) / 0.35f); // hinten Stufe hinunter zum Bahnhof
}

glm::vec2 People::platformSlot(const Platform& pl, int slot) const {
    if (pl.rail) {
        const float u = (static_cast<float>(slot) + 0.5f) / static_cast<float>(kMaxRailWait) * 2.0f - 1.0f;
        const float b = static_cast<float>((slot * 7) % 5) * 0.22f - 0.25f;
        return pl.c + pl.along * (u * pl.halfLen) + pl.out * b;
    }
    // im und neben dem Wartehäuschen (Bank, Pfosten, Schild und Papierkorb bleiben frei)
    static const glm::vec2 kSpots[kMaxBusWait] = {{-1.15f, -0.35f}, {0.1f, -0.5f},  {1.2f, -0.15f}, {3.3f, -0.45f},
                                                  {-3.4f, -0.1f},  {4.8f, 0.05f}, {-5.0f, -0.45f}, {6.4f, -0.3f}};
    glm::vec2 s = kSpots[static_cast<size_t>(slot % kMaxBusWait)];
    if (std::abs(s.x) > 2.0f) { // draußen: an jeder Haltestelle etwas anders
        s.x += static_cast<float>((pl.key * 7u + static_cast<uint32_t>(slot) * 5u) % 9u) * 0.1f - 0.4f;
    }
    return pl.c + pl.along * s.x + pl.out * s.y;
}

int People::freeSlot(const Platform& pl) {
    const int n = pl.rail ? kMaxRailWait : kMaxBusWait;
    std::vector<uint8_t> used(static_cast<size_t>(n), 0);
    for (const Person& p : m_people) {
        if (p.stopKey == pl.key && p.rideStage <= 1 && p.rideSlot >= 0 && p.rideSlot < n) {
            used[static_cast<size_t>(p.rideSlot)] = 1;
        }
    }
    const int start = irand(n);
    for (int k = 0; k < n; ++k) {
        const int s = (start + k) % n;
        if (!used[static_cast<size_t>(s)]) {
            return s;
        }
    }
    return -1;
}

bool People::addWaiting(const Platform& pl, bool direct) {
    const int slot = freeSlot(pl);
    if (slot < 0) {
        return false;
    }
    const glm::vec2 at = platformSlot(pl, slot);
    const float face = std::atan2(-pl.out.x, -pl.out.y);
    if (direct || pl.rail) { // steht schon da bzw. kommt aus dem Bahnhofsgebäude
        const glm::vec2 from = direct ? at : pl.c + pl.out * pl.back + pl.along * rnd(-3.0f, 3.0f);
        Person p = makePerson(from, platformY(pl, from), face + (direct ? rnd(-0.5f, 0.5f) : 0.0f), 0.12f);
        p.stopKey = pl.key;
        p.rideSlot = slot;
        p.rideStage = 1;
        p.activity = Activity::Ride;
        m_people.push_back(p);
        return true;
    }
    // aus einer Haustür in Gehweite, über den Gehweg zur Haltestelle
    const uint32_t n = nearestNode(at, 7.0f);
    if (n != UINT32_MAX && !m_doors.empty()) {
        for (int tries = 0; tries < 24; ++tries) {
            const Place& d = m_places[m_doors[static_cast<size_t>(irand(static_cast<int>(m_doors.size())))]];
            if (d.node == UINT32_MAX || m_comp[d.node] != m_comp[n] || glm::length(d.p - at) > 95.0f) {
                continue;
            }
            m_people.push_back(makePerson(d.p, d.y, std::atan2(-d.facing.x, -d.facing.y), 0.12f));
            Person& np = m_people.back();
            startWalk(np, at, pl.y, -1, false);
            if (np.activity != Activity::Walk) {
                m_people.pop_back();
                continue;
            }
            np.stopKey = pl.key;
            np.rideSlot = slot;
            np.rideStage = 0;
            return true;
        }
    }
    if (!visible(glm::vec3(at.x, pl.y + 1.0f, at.y), 1.0f)) {
        return addWaiting(pl, true);
    }
    return false;
}

void People::updateRides(float dt, const std::vector<VehicleView>& cars) {
    const glm::vec2 center(m_target.x, m_target.z);
    // --- Wartende ergänzen ---
    for (const Platform& pl : m_platforms) {
        PlatformState& st = m_platformState[pl.key];
        if (glm::length(pl.c - center) > kRideRadius) {
            st.filled = false;
            continue;
        }
        const int want = std::min(pl.rail ? kMaxRailWait : kMaxBusWait, static_cast<int>(pl.waiting + 0.5f));
        int have = 0;
        for (const Person& p : m_people) {
            have += p.stopKey == pl.key && p.rideStage <= 1 && !p.gone ? 1 : 0;
        }
        if (!st.filled) { // gerade erst in der Nähe: wer schon wartet, steht schon da
            st.filled = true;
            while (have < want && addWaiting(pl, true)) {
                ++have;
            }
        }
        st.timer -= dt;
        if (have < want && st.timer <= 0.0f) {
            st.timer = rnd(1.0f, 3.0f);
            addWaiting(pl, false);
        }
    }
    // --- Fahrzeuge mit offenen Türen ---
    for (auto& [id, r] : m_rides) {
        r.seen = false;
    }
    for (const VehicleView& v : cars) {
        const RideDoors* d = v.doorsOpen > 0.0f ? doorsOf(v.model) : nullptr;
        if (!d) {
            continue;
        }
        const glm::vec2 at(v.transform[3].x, v.transform[3].z);
        if (glm::length(at - center) > kRideRadius) {
            continue;
        }
        const glm::vec2 side = glm::vec2(v.transform[0].x, v.transform[0].z) * v.doorSide;
        const Platform* pl = nullptr;
        float best = d->rail ? 40.0f : 16.0f;
        for (const Platform& q : m_platforms) {
            const float dist = glm::length(q.c - at);
            if (q.rail == d->rail && dist < best && glm::dot(q.c - at, side) > 0.0f) {
                best = dist;
                pl = &q;
            }
        }
        if (!pl) {
            continue;
        }
        const size_t n = d->z.size();
        auto doorAt = [&](size_t k, float x) {
            return glm::vec3(v.transform * glm::vec4(v.doorSide * x, d->sill, d->z[k], 1.0f));
        };
        auto place = [&](Person& p, size_t k) {
            const glm::vec3 a = doorAt(k, d->x + (d->rail ? 0.75f : 0.5f));
            const glm::vec3 b = doorAt(k, d->x - 0.55f);
            p.stopKey = pl->key;
            p.rideVeh = v.id;
            p.rideDoor = static_cast<int>(k);
            p.rideOut = glm::vec2(a.x, a.z);
            p.rideIn = glm::vec2(b.x, b.z);
            p.rideInY = b.y;
            p.rideT = 0.0f;
        };
        auto [it, fresh] = m_rides.try_emplace(v.id);
        Ride& r = it->second;
        if (fresh) { // Aussteiger verteilen: einer nach dem anderen durch die Tür
            r.free.assign(n, 1.0f);
            std::vector<size_t> outs;
            for (size_t k = 0; k < n; ++k) {
                if (d->out[k]) {
                    outs.push_back(k);
                }
            }
            const int cap = static_cast<int>(outs.size()) * (d->rail ? 3 : (outs.size() > 1 ? 2 : 4));
            const int count = std::min(cap, m_rideExits ? static_cast<int>(m_rideExits(v.id) + 0.5f) : 0);
            for (int k = 0; k < count; ++k) {
                const size_t door = outs[static_cast<size_t>(k) % outs.size()];
                Person p = makePerson(at, pl->y, 0.0f, 0.12f);
                place(p, door);
                p.activity = Activity::Ride;
                p.rideStage = 4;
                p.rideDelay = r.free[door];
                p.pos = p.rideIn;
                p.y = p.rideInY;
                p.heading = std::atan2(side.x, side.y);
                p.hidden = true;
                p.boarding = true;
                r.free[door] += 1.0f;
                m_people.push_back(p);
            }
        }
        r.seen = true;
        r.t += dt;
        r.closing = r.t > d->lastEnter || (r.t > 2.0f && v.doorsOpen < 0.99f);
        if (r.t < 0.7f || r.closing) {
            continue;
        }
        std::vector<float> queue(n, 0.0f);
        for (const Person& p : m_people) {
            if (p.stopKey == pl->key && p.rideStage == 2 && p.rideVeh == v.id && static_cast<size_t>(p.rideDoor) < n) {
                queue[static_cast<size_t>(p.rideDoor)] += 1.0f;
            }
        }
        for (Person& p : m_people) {
            if (p.stopKey != pl->key || p.rideStage != 1 || p.activity != Activity::Ride || p.gone) {
                continue;
            }
            size_t door = n;
            float cost = d->rail ? 14.0f : 1e9f; // Zug: nicht zum anderen Wagen rennen, wenn dieser weit weg ist
            for (size_t k = 0; k < n; ++k) {
                if (!d->in[k]) {
                    continue;
                }
                const glm::vec3 a = doorAt(k, d->x + 0.5f);
                const float c = glm::length(glm::vec2(a.x, a.z) - p.pos) + queue[k] * 1.3f;
                if (c < cost) {
                    cost = c;
                    door = k;
                }
            }
            if (door < n) {
                place(p, door);
                p.rideStage = 2;
                p.rideQueue = ++m_rideQueue;
                queue[door] += 1.0f;
            }
        }
    }
    std::erase_if(m_rides, [](const auto& e) { return !e.second.seen; });
}

bool People::rideProbe(int stage, bool rail, glm::vec3& pos) const {
    for (const Person& p : m_people) {
        const Platform* pl = platform(p.stopKey);
        if (pl && pl->rail == rail && p.rideStage == stage && p.rideT > 0.4f && p.rideT < 0.65f && m_rideIn + m_rideOut >= 2) {
            pos = {p.pos.x, p.y, p.pos.y};
            return true;
        }
    }
    return false;
}

void People::stepRide(Person& p, float dt) {
    const Platform* pl = platform(p.stopKey);
    if (!pl) { // Haltestelle abgerissen
        if (p.hidden || p.rideStage == 3) {
            p.gone = true;
            return;
        }
        p.boarding = false;
        newErrand(p);
        return;
    }
    auto turn = [&](glm::vec2 to, float rate) {
        if (glm::length(to) > 1e-3f) {
            const float d = angleTo(p.heading, std::atan2(to.x, to.y));
            p.heading += std::clamp(d, -rate * dt, rate * dt);
        }
    };
    // geradeaus zu einem Punkt gehen; true = da
    auto walkTo = [&](glm::vec2 to, float reach) {
        const glm::vec2 d = to - p.pos;
        const float l = glm::length(d);
        if (l <= reach) {
            p.curSpeed *= std::max(0.0f, 1.0f - dt * 6.0f);
            return true;
        }
        turn(d, 6.0f);
        p.curSpeed += (std::min(p.speed, 0.4f + l * 1.5f) - p.curSpeed) * std::min(1.0f, dt * 4.0f);
        p.pos += d / l * std::min(l, p.curSpeed * dt);
        p.y = platformY(*pl, p.pos);
        return false;
    };
    const auto it = m_rides.find(p.rideVeh);
    switch (p.rideStage) {
    case 0:
    case 1: { // wartet auf seinem Platz, schaut ab und zu dem Bus entgegen
        p.rideStage = 1;
        const glm::vec2 slot = platformSlot(*pl, std::max(0, p.rideSlot));
        // steht er schon: erst wieder losgehen, wenn er deutlich weggeschoben wurde
        if (walkTo(slot, p.curSpeed > 0.3f ? 0.12f : 0.4f)) {
            const float a = (static_cast<float>(p.seed % 100u) / 100.0f - 0.5f) * 1.2f;
            turn(-pl->out + pl->along * a, 2.5f);
            p.hasLook = std::fmod(p.gesture + static_cast<float>(p.seed % 13u), 13.0f) < 4.0f;
            const glm::vec2 l = p.pos - pl->along * 15.0f - pl->out * 5.0f;
            p.lookAt = glm::vec3(l.x, p.y + 1.4f, l.y);
        } else {
            p.hasLook = false;
        }
        break;
    }
    case 2: { // zur Tür, dort anstellen
        p.hasLook = false;
        if (it == m_rides.end() || it->second.closing) {
            // nicht mehr geschafft: nächster Bus; ist sein Platz inzwischen vergeben, geht er nach Hause
            p.rideStage = 5;
            p.rideSlot = freeSlot(*pl);
            if (p.rideSlot >= 0) {
                p.rideStage = 1;
            } else {
                p.leaving = true;
                p.rideOut = p.pos;
            }
            break;
        }
        // Schlange: wer später dran ist, stellt sich mit Abstand neben der Tür an (auf der Seite des Häuschens)
        int ahead = 0;
        for (const Person& o : m_people) {
            ahead += o.rideStage == 2 && o.rideVeh == p.rideVeh && o.rideDoor == p.rideDoor && o.stopKey == p.stopKey && !o.gone &&
                             o.rideQueue < p.rideQueue ? 1 : 0;
        }
        const float side = glm::dot(pl->c - p.rideOut, pl->along) < 0.0f ? -1.0f : 1.0f;
        const glm::vec2 away = glm::normalize(p.rideOut - p.rideIn);
        const glm::vec2 spot = p.rideOut + (pl->along * side * 0.75f + away * 0.12f) * static_cast<float>(ahead);
        if (ahead > 0) {
            if (walkTo(spot, 0.3f)) {
                turn(p.rideOut - p.pos, 5.0f);
            }
            break;
        }
        if (walkTo(p.rideOut, 0.75f)) {
            turn(p.rideIn - p.pos, 5.0f);
            float& next = it->second.free[static_cast<size_t>(p.rideDoor)];
            if (it->second.t >= next) {
                next = it->second.t + 1.0f;
                p.rideStage = 3;
                p.rideT = 0.0f;
                p.rideFrom = p.pos;
                p.rideFromY = p.y;
                p.boarding = true;
            }
        }
        break;
    }
    case 3: { // hinein
        p.rideT += dt / kClimbTime;
        const float u = std::min(1.0f, p.rideT);
        const glm::vec2 q = glm::mix(p.rideFrom, p.rideIn, u);
        p.curSpeed = std::min(1.4f, glm::length(q - p.pos) / std::max(dt, 1e-4f));
        p.pos = q;
        p.y = glm::mix(p.rideFromY, p.rideInY, smooth(u * 1.5f - 0.15f));
        turn(p.rideIn - p.rideFrom, 8.0f);
        p.hidden = u > 0.85f;
        if (u >= 1.0f) {
            p.gone = true;
            ++m_rideIn;
        }
        break;
    }
    case 4: { // heraus
        if (p.rideDelay > 0.0f) {
            p.rideDelay -= dt;
            p.curSpeed = 0.0f;
            if (it == m_rides.end()) {
                p.gone = true; // Türen schon wieder zu
            }
            break;
        }
        p.rideT += dt / kClimbTime;
        const float u = std::min(1.0f, p.rideT);
        const glm::vec2 q = glm::mix(p.rideIn, p.rideOut, u);
        p.curSpeed = std::min(1.4f, glm::length(q - p.pos) / std::max(dt, 1e-4f));
        p.pos = q;
        p.y = glm::mix(p.rideInY, platformY(*pl, p.rideOut), smooth(u * 1.5f - 0.35f));
        turn(p.rideOut - p.rideIn, 8.0f);
        p.hidden = u < 0.15f;
        if (u >= 1.0f) {
            ++m_rideOut;
            p.rideStage = 5;
            p.leaving = rnd(0.0f, 1.0f) < 0.75f; // die meisten gehen gleich nach Hause, der Rest bummelt noch
            // Bahnhof: ins Gebäude; Haltestelle: erst von der Tür weg auf den Gehweg
            const float along = glm::dot(p.pos - pl->c, pl->along);
            if (pl->rail) {
                p.rideOut = pl->c + pl->out * pl->back + pl->along * std::clamp(along, -4.0f, 4.0f);
            } else {
                p.rideOut = p.pos + (p.rideOut - p.rideIn) * 0.5f + pl->along * rnd(-2.2f, 2.2f);
            }
        }
        break;
    }
    default: // Ausgestiegene gehen ihrer Wege
        p.boarding = false;
        p.hidden = false;
        if (walkTo(p.rideOut, 0.3f)) {
            if (pl->rail) {
                p.gone = true; // im Bahnhofsgebäude
                return;
            }
            newErrand(p);
        }
        break;
    }
}

std::vector<People::Platform> passengerPlatforms(const RoadNetwork& roads, const LotCollection& lots, const Transit& transit,
                                                 const Railway& railway) {
    std::vector<People::Platform> out;
    std::map<uint32_t, bool> served;
    for (const auto& [lid, line] : transit.lines()) {
        for (uint32_t s : line.stops) {
            served[s] = true;
        }
    }
    for (const auto& [sid, s] : transit.stops()) {
        if (served.count(sid) == 0) {
            continue;
        }
        const glm::vec3 spot = Transit::shelterSpot(roads, lots, s);
        People::Platform p;
        p.key = sid;
        p.c = {spot.x, spot.z};
        p.along = s.dir;
        p.out = {-s.dir.y, s.dir.x}; // rechts der Fahrtrichtung
        if (glm::dot(p.out, p.c - s.pos) < 0.0f) {
            p.out = -p.out;
        }
        p.y = spot.y + 0.05f;
        p.waiting = s.waiting;
        out.push_back(p);
    }
    for (const auto& [sid, waiting] : railway.waitingAt()) {
        const Lot* lot = lots.lot(sid);
        const auto stop = railway.stationStop(lots, sid);
        if (!lot || !stop || lot->layout.houses.empty()) {
            continue;
        }
        // Lage wie trainStation() in Civic.cpp: Bahnsteig am hinteren Rand (+axisY)
        const LotLayout::House& h = lot->layout.houses[0];
        const float hz = h.halfSize.y;
        const float pw = std::clamp(hz * 0.35f, 2.5f, 4.5f);
        People::Platform p;
        p.key = 0x80000000u | sid;
        p.rail = true;
        p.along = h.axisX;
        p.halfLen = std::clamp(h.halfSize.x - 1.5f, 2.0f, 12.0f);
        p.waiting = waiting;
        if (glm::dot(*stop - h.center, h.axisY) > 0.0f) {
            p.out = -h.axisY;
            p.c = h.center + h.axisY * (hz - 1.3f);
            p.edge = 1.3f;
            p.depth = pw - 1.3f;
            p.back = pw + 0.3f;
            p.rise = 0.55f;
        } else { // Gleis auf der Vorderseite: vor dem Gebäude warten
            p.out = h.axisY;
            p.c = h.center - h.axisY * (hz - 0.1f);
            p.edge = 0.6f;
            p.depth = 1.0f;
            p.back = 0.7f;
        }
        p.y = lots.surfaceAt(h.center).value_or(LotCollection::kLotHeight) + p.rise + 0.02f;
        out.push_back(p);
    }
    return out;
}

} // namespace tt
