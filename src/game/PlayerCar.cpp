#include "game/PlayerCar.h"

#include "game/VehicleCatalog.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace tt {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kStep = 0.30f;      // so hohe Kanten fährt das Auto hinauf (Bordstein)
constexpr float kBody = 1.5f;       // Höhe für die Kollision
constexpr float kBoardTime = 2.45f; // wie People: Activity::Car hinein / heraus
constexpr float kExitTime = 2.7f;
constexpr float kFlyIn = 3.6f;      // Kamera fliegt langsam nach hinten
constexpr float kFlyOut = 2.4f;

float wrap(float a) {
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

float smoother(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

glm::vec2 dirH(float h) { return {std::sin(h), std::cos(h)}; }
float headingOf(glm::vec2 d) { return std::atan2(d.x, d.y); }

// Kreis aus einem gedrehten Kasten schieben
void pushFromBox(glm::vec2& p, float r, const FirstPerson::Box& b) {
    const glm::vec2 side(-b.axis.y, b.axis.x);
    const glm::vec2 d = p - b.c;
    const glm::vec2 l(glm::dot(d, b.axis), glm::dot(d, side));
    const glm::vec2 q = glm::clamp(l, -b.half, b.half);
    const glm::vec2 e = l - q;
    const float dist = glm::length(e);
    glm::vec2 out = l;
    if (dist > 1e-4f) {
        if (dist >= r) {
            return;
        }
        out = q + e / dist * r;
    } else { // Mitte steckt im Kasten: an der nächsten Seite hinaus
        const float ex = b.half.x - std::abs(l.x);
        const float ey = b.half.y - std::abs(l.y);
        if (ex < ey) {
            out.x = (l.x >= 0.0f ? 1.0f : -1.0f) * (b.half.x + r);
        } else {
            out.y = (l.y >= 0.0f ? 1.0f : -1.0f) * (b.half.y + r);
        }
    }
    p = b.c + b.axis * out.x + side * out.y;
}

} // namespace

PlayerCar::PlayerCar() {
    m_doorZ.assign(vehicleModels().size(), 0.0f);
}

void PlayerCar::setDoor(int model, float z) {
    static const char* kOrder[] = {"car_sports", "car_suv", "car_classic", "car_compact", "car_luxury", "car_pickup",
                                   "car_police", "van_minibus", "car_taxi", "car_wagon", "van_delivery", "car_small"};
    m_doorZ[static_cast<size_t>(model)] = z;
    auto rank = [](int m) {
        const std::string piece = vehicleModels()[static_cast<size_t>(m)].piece;
        int i = 0;
        for (const char* k : kOrder) {
            if (piece == k) {
                return i;
            }
            ++i;
        }
        return -1;
    };
    if (rank(model) < 0) {
        return;
    }
    m_models.push_back(model);
    std::sort(m_models.begin(), m_models.end(), [&](int a, int b) { return rank(a) < rank(b); });
}

float PlayerCar::length() const { return vehicleModels()[static_cast<size_t>(m_model)].length; }
float PlayerCar::width() const { return vehicleModels()[static_cast<size_t>(m_model)].width; }
const char* PlayerCar::name() const { return vehicleModels()[static_cast<size_t>(m_model)].name; }

// ---------------------------------------------------------------------------
// Hinstellen
// ---------------------------------------------------------------------------

bool PlayerCar::fits(glm::vec2 c, float h, float y, const WalkWorld& world, const std::vector<FirstPerson::Box>& boxes) const {
    const glm::vec2 f = dirH(h);
    const glm::vec2 l(f.y, -f.x);
    const float r = width() * 0.5f + 0.08f;
    const float reach = length() * 0.5f - width() * 0.5f;
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i <= 4; ++i) {
        const glm::vec2 q = c + f * (reach * (static_cast<float>(i) * 0.5f - 1.0f));
        glm::vec2 p = q;
        world.pushOut(p, y, kStep, kBody, r);
        for (const FirstPerson::Box& b : boxes) {
            if (b.y1 > y + 0.2f && b.y0 < y + kBody) {
                pushFromBox(p, r, b);
            }
        }
        if (glm::distance(p, q) > 0.02f || world.headBlocked(q, y, kStep, 2.0f)) {
            return false;
        }
        for (float s : {-1.0f, 1.0f}) {
            bool water = false;
            const float g = world.groundAt(q + l * (s * width() * 0.45f), y, kStep, &water);
            if (water) {
                return false;
            }
            lo = std::min(lo, g);
            hi = std::max(hi, g);
        }
    }
    return hi - lo < 0.9f && std::abs(hi - y) < 1.2f;
}

void PlayerCar::place(glm::vec2 c, float h, const WalkWorld& world, float y) {
    m_c = c;
    m_h = wrap(h);
    m_v = 0.0f;
    m_steer = 0.0f;
    m_vyF = m_vyR = 0.0f;
    m_yF = m_yR = y;
    m_roll = 0.0f;
    m_braking = false;
    m_wantOut = false;
    for (int i = 0; i < 30; ++i) {
        settle(0.05f, world);
    }
}

bool PlayerCar::spawn(glm::vec3 feet, float yaw, const WalkWorld& world, const std::vector<FirstPerson::Box>& boxes) {
    if (m_models.empty() || inside()) {
        return false;
    }
    const int oldModel = m_model;
    const int oldPalette = m_palette;
    const size_t oldPick = m_pick;
    const glm::vec2 me(feet.x, feet.z);
    const bool swap = present() && glm::distance(m_c, me) < 8.0f;
    auto choose = [&](size_t pick) {
        m_pick = pick % m_models.size();
        m_model = m_models[m_pick];
        m_rng = m_rng * 1664525u + 1013904223u;
        m_palette = pickVehiclePalette(vehicleModels()[static_cast<size_t>(m_model)], static_cast<float>(m_rng >> 8) / 16777216.0f);
    };
    if (swap) { // nächstes Modell an derselben Stelle (passt es dort nicht, das übernächste)
        const glm::vec2 c = m_c;
        const float h = m_h;
        const float y = std::max(m_yF, m_yR);
        std::vector<FirstPerson::Box> all = boxes;
        all.push_back({me, {1.0f, 0.0f}, {0.3f, 0.3f}, feet.y, feet.y + 1.8f});
        for (size_t k = 1; k < m_models.size(); ++k) {
            choose(m_pick + 1);
            if (fits(c, h, y, world, all)) {
                place(c, h, world, y);
                m_phase = Phase::Parked;
                return true;
            }
        }
        m_model = oldModel;
        m_palette = oldPalette;
        m_pick = oldPick;
        return false;
    }
    if (!m_chosen) { // später kommt immer dasselbe Auto wieder
        m_chosen = true;
        choose(m_pick);
    }
    // Plätze in Blickrichtung: am liebsten rechts neben dem Spieler, Fahrertür zu ihm hin
    const glm::vec2 f(-std::cos(yaw), -std::sin(yaw));
    const glm::vec2 r(-f.y, f.x);
    const float side = width() * 0.5f + 0.9f;
    const float heading = headingOf(f);
    for (float ahead : {2.8f, 5.0f, 7.5f, 10.0f}) {
        for (float lat : {side, -side, 0.0f, 3.2f, -3.2f, 5.5f, -5.5f}) {
            for (float turn : {0.0f, 0.5f, -0.5f, 1.0f}) { // längs, schräg, quer
                const float h = heading + turn * kPi * 0.5f;
                const glm::vec2 c = me + f * (ahead + (lat == 0.0f ? length() * 0.4f : 0.0f)) + r * lat;
                const float y = world.groundAt(c, feet.y + 0.6f, kStep);
                if (std::abs(y - feet.y) > 2.0f || !fits(c, h, y, world, boxes)) {
                    continue;
                }
                // Spieler darf nicht darin stehen
                glm::vec2 p = me;
                pushFromBox(p, 0.35f, {c, dirH(h), {length() * 0.5f, width() * 0.5f}, 0.0f, 1.0f});
                if (glm::distance(p, me) > 0.01f) {
                    continue;
                }
                place(c, h, world, y);
                m_phase = Phase::Parked;
                return true;
            }
        }
    }
    return false;
}

void PlayerCar::remove() {
    m_phase = Phase::None;
    m_v = 0.0f;
    m_flyLen = 0.0f;
    m_wantOut = false;
}

bool PlayerCar::canEnter(glm::vec3 feet) const {
    if (m_phase != Phase::Parked || std::abs(feet.y - position().y) > 1.2f) {
        return false;
    }
    glm::vec2 p(feet.x, feet.z);
    const glm::vec2 old = p;
    pushFromBox(p, 2.2f, solid());
    return glm::distance(p, old) > 1e-3f;
}

// ---------------------------------------------------------------------------
// Ein- und Aussteigen
// ---------------------------------------------------------------------------

void PlayerCar::setDoorSide(float side) {
    m_side = side;
    m_sideDir = left() * side;
    m_spot = m_c + m_sideDir * (width() * 0.5f + 0.45f) + fwd() * m_doorZ[static_cast<size_t>(m_model)];
}

bool PlayerCar::doorFree(float side, const WalkWorld& world) const {
    const glm::vec2 t = m_c + left() * (side * (width() * 0.5f + 0.5f)) + fwd() * m_doorZ[static_cast<size_t>(m_model)];
    glm::vec2 p = t;
    const float y = position().y;
    bool water = false;
    const float g = world.groundAt(t, y, 0.45f, &water);
    world.pushOut(p, g, 0.45f, 1.8f, 0.28f);
    return !water && glm::distance(p, t) < 0.05f && std::abs(g - y) < 0.8f;
}

void PlayerCar::enter(glm::vec3 feet, const Camera& from, const WalkWorld& world) {
    m_phase = Phase::Boarding;
    m_t = 0.0f;
    m_doorT = -1.0f;
    m_v = 0.0f;
    m_wantOut = false;
    setDoorSide(doorFree(1.0f, world) || !doorFree(-1.0f, world) ? 1.0f : -1.0f);
    m_figPos = feet;
    m_figSpeed = 0.0f;
    // Weg zur Tür außen um das Auto herum (lokal: x = Türseite, y = vorwärts)
    const float hw = width() * 0.5f + 0.5f;
    const float hl = length() * 0.5f + 0.5f;
    const glm::vec2 f = fwd();
    const glm::vec2 d = glm::vec2(feet.x, feet.z) - m_c;
    const glm::vec2 l(glm::dot(d, m_sideDir), glm::dot(d, f));
    auto add = [&](float x, float z) { m_walk.push_back(m_c + m_sideDir * x + f * z); };
    m_walk.clear();
    m_walkI = 0;
    if (l.x < hw - 0.35f) {
        const float end = l.y >= 0.0f ? hl : -hl;
        if (std::abs(l.y) < hl - 0.2f) {
            add(-hw, end); // erst auf der falschen Seite bis zur Ecke
        }
        add(hw, end);
    }
    m_walk.push_back(m_spot + m_sideDir * 0.05f);
    const glm::vec2 first = m_walk.front() - glm::vec2(feet.x, feet.z);
    m_figHeading = glm::length(first) > 0.05f ? headingOf(first) : headingOf(-m_sideDir);
    m_from = from;
    m_flyT = 0.0f;
    m_flyLen = kFlyIn;
    m_camH = m_h;
    m_orbitYaw = m_orbitPitch = 0.0f;
    m_mouseIdle = 10.0f;
    m_camSnap = true;
}

People::PlayerFigure PlayerCar::figure() const {
    People::PlayerFigure f;
    if (m_phase != Phase::Boarding && m_phase != Phase::Leaving) {
        return f;
    }
    using Mode = People::PlayerFigure::Mode;
    f.mode = m_phase == Phase::Leaving ? Mode::GetOut : (m_doorT < 0.0f ? Mode::Walk : Mode::GetIn);
    f.pos = glm::vec2(m_figPos.x, m_figPos.z);
    f.y = m_figPos.y;
    f.heading = m_figHeading;
    f.speed = m_figSpeed;
    f.car = kId;
    f.spot = m_spot;
    f.side = m_sideDir;
    f.forward = fwd();
    return f;
}

// ---------------------------------------------------------------------------
// Fahren
// ---------------------------------------------------------------------------

PlayerCar::Input PlayerCar::keyboard() {
    Input in;
    const bool* k = SDL_GetKeyboardState(nullptr);
    if (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP]) in.throttle += 1.0f;
    if (k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN]) in.throttle -= 1.0f;
    if (k[SDL_SCANCODE_D] || k[SDL_SCANCODE_RIGHT]) in.steer += 1.0f;
    if (k[SDL_SCANCODE_A] || k[SDL_SCANCODE_LEFT]) in.steer -= 1.0f;
    in.handbrake = k[SDL_SCANCODE_SPACE];
    return in;
}

void PlayerCar::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_MOUSE_MOTION && inside()) {
        m_orbitYaw = wrap(m_orbitYaw - event.motion.xrel * 0.0028f);
        m_orbitPitch = std::clamp(m_orbitPitch + event.motion.yrel * 0.0022f, -0.22f, 1.0f);
        m_mouseIdle = 0.0f;
    }
}

// Höhe an den Achsen dem Boden nachführen (Federung), über Kanten fallen
void PlayerCar::settle(float dt, const WalkWorld& world) {
    const VehicleAxles& ax = vehicleAxles(m_model);
    const glm::vec2 f = fwd();
    auto axle = [&](glm::vec2 p, float& y, float& vy) {
        const float g = world.groundAt(p, y, kStep + 0.05f);
        if (g > y - 0.12f) {
            y += (g - y) * (1.0f - std::exp(-22.0f * dt));
            vy = 0.0f;
        } else {
            vy -= 9.81f * dt;
            y = std::max(g, y + vy * dt);
        }
    };
    axle(m_c + f * ax.front, m_yF, m_vyF);
    axle(m_c - f * ax.rear, m_yR, m_vyR);
    const glm::vec2 l = left() * (width() * 0.42f);
    const float y = position().y;
    const float gl = world.groundAt(m_c + l, y, kStep + 0.05f);
    const float gr = world.groundAt(m_c - l, y, kStep + 0.05f);
    const bool near = std::abs(gl - y) < 0.6f && std::abs(gr - y) < 0.6f;
    const float want = near ? std::clamp((gl - gr) / (width() * 0.84f), -0.25f, 0.25f) : 0.0f;
    m_roll += (want - m_roll) * (1.0f - std::exp(-10.0f * dt));
}

void PlayerCar::drive(float dt, const WalkWorld& world, const std::vector<FirstPerson::Circle>& people,
                      const std::vector<FirstPerson::Box>& boxes, const Input& in) {
    const VehicleModel& m = vehicleModels()[static_cast<size_t>(m_model)];
    const VehicleAxles& ax = vehicleAxles(m_model);
    // Lenkung: schnell gefahren weniger Einschlag, sonst bricht das Auto unglaubwürdig herum
    const float v2 = std::max(m_v * m_v, 0.1f);
    const float lim = std::min(ax.maxSteer, std::atan(ax.wheelbase * 6.5f / v2));
    const float want = std::clamp(in.steer, -1.0f, 1.0f) * lim;
    const float rate = ax.steerRate * (std::abs(want) < std::abs(m_steer) ? 2.2f : 1.5f) * dt;
    m_steer = std::clamp(m_steer + std::clamp(want - m_steer, -rate, rate), -ax.maxSteer, ax.maxSteer);
    // Antrieb und Bremse
    const float vmax = 29.0f * m.speed;
    float a = 0.0f;
    m_braking = false;
    if (in.throttle > 0.0f) {
        a = m_v < -0.2f ? 8.0f : m.accel * 1.9f * std::max(0.0f, 1.0f - m_v / vmax);
        m_braking = m_v < -0.2f;
    } else if (in.throttle < 0.0f) {
        a = m_v > 0.2f ? -8.5f : -2.6f * std::max(0.0f, 1.0f + m_v / 7.0f);
        m_braking = m_v > 0.2f;
    }
    m_v += a * dt;
    float drag = in.throttle == 0.0f ? 1.1f + 0.05f * std::abs(m_v) : 0.0f;
    if (in.handbrake) {
        drag += 9.0f;
        m_braking = true;
    }
    m_v = m_v > 0.0f ? std::max(0.0f, m_v - drag * dt) : std::min(0.0f, m_v + drag * dt);

    const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(m_v) * dt / 0.15f)));
    const float sdt = dt / static_cast<float>(steps);
    const float r = width() * 0.5f;
    const float reach = length() * 0.5f - r;
    const int n = std::max(3, static_cast<int>(std::ceil(2.0f * reach / (r * 0.9f))) + 1);
    for (int s = 0; s < steps; ++s) {
        const glm::vec2 oldC = m_c;
        const float oldH = m_h;
        // Hinterachse rollt geradeaus, die Vorderräder drehen das Auto
        const glm::vec2 rear = m_c - fwd() * ax.rear + fwd() * (m_v * sdt);
        m_h = wrap(m_h - m_v / ax.wheelbase * std::tan(m_steer) * sdt);
        m_c = rear + fwd() * ax.rear;
        for (int iter = 0; iter < 3; ++iter) {
            glm::vec2 push(0.0f);
            float at = 0.0f;
            const glm::vec2 f = fwd();
            for (int i = 0; i < n; ++i) {
                const float z = -reach + 2.0f * reach * static_cast<float>(i) / static_cast<float>(n - 1);
                const glm::vec2 q = m_c + f * z;
                const float y = m_yR + (m_yF - m_yR) * std::clamp((z + ax.rear) / ax.wheelbase, -0.3f, 1.3f);
                glm::vec2 p = q;
                for (const FirstPerson::Circle& c : people) {
                    if (c.y1 < y + 0.2f || c.y0 > y + kBody) {
                        continue;
                    }
                    const glm::vec2 d = p - c.p;
                    const float dl = glm::length(d);
                    if (dl < r + c.r && dl > 1e-4f) {
                        p = c.p + d / dl * (r + c.r);
                    }
                }
                for (const FirstPerson::Box& b : boxes) {
                    if (b.y1 > y + 0.2f && b.y0 < y + kBody) {
                        pushFromBox(p, r, b);
                    }
                }
                world.pushOut(p, y, kStep, kBody, r);
                if (glm::distance(p, q) > glm::length(push)) {
                    push = p - q;
                    at = z;
                }
            }
            const float pl = glm::length(push);
            if (pl < 1e-3f) {
                break;
            }
            m_c += push;
            const float lat = glm::dot(push, glm::vec2(-f.y, f.x)); // + = nach rechts geschoben
            m_h = wrap(m_h - std::clamp(lat * at / (length() * length() * 0.10f), -0.05f, 0.05f));
            // Aufprall: frontal steht das Auto, im flachen Winkel schrammt es entlang
            const float hit = std::max(0.0f, -glm::dot(push / pl, f) * (m_v >= 0.0f ? 1.0f : -1.0f));
            if (hit > 0.7f && std::abs(m_v) > 3.0f) {
                m_v *= -0.12f;
            } else if (hit > 0.7f) {
                m_v *= 1.0f - hit * hit;
            } else {
                m_v *= std::exp(-hit * hit * 12.0f * sdt); // Schrammen bremst nur
            }
        }
        // Wasser und zu hohe Stufen/steiles Gelände: stehen bleiben
        bool blocked = false;
        for (float z : {length() * 0.5f, -length() * 0.5f}) {
            const glm::vec2 q = m_c + fwd() * z;
            const float y = m_yR + (m_yF - m_yR) * ((z + ax.rear) / ax.wheelbase);
            bool water = false;
            const float g = world.groundAt(q, y, kStep + 0.05f, &water);
            blocked = blocked || ((water || g > y + kStep + 0.12f) && (z > 0.0f) == (m_v > 0.0f));
        }
        if (blocked) {
            m_c = oldC;
            m_h = oldH;
            m_v = 0.0f;
        }
        settle(sdt, world);
    }
}

bool PlayerCar::update(float dt, const WalkWorld& world, const std::vector<FirstPerson::Circle>& people,
                       const std::vector<FirstPerson::Box>& boxes, const Input& input) {
    dt = std::min(dt, 0.05f);
    if (m_phase == Phase::None) {
        return false;
    }
    m_t += dt;
    m_flyT += dt;
    bool done = false;
    switch (m_phase) {
    case Phase::Boarding:
        if (m_doorT < 0.0f) { // zur Tür gehen
            glm::vec2 p(m_figPos.x, m_figPos.z);
            const glm::vec2 to = m_walk[m_walkI] - p;
            const float d = glm::length(to);
            m_figSpeed += (2.1f - m_figSpeed) * std::min(1.0f, dt * 6.0f);
            const float go = m_figSpeed * dt;
            if (d <= go + 0.02f) {
                p = m_walk[m_walkI];
                if (++m_walkI >= m_walk.size()) {
                    m_doorT = 0.0f;
                }
            } else {
                p += to / d * go;
                const float turn = wrap(headingOf(to) - m_figHeading);
                m_figHeading = wrap(m_figHeading + std::clamp(turn, -8.0f * dt, 8.0f * dt));
            }
            m_figPos = glm::vec3(p.x, world.groundAt(p, m_figPos.y, 0.45f), p.y);
        } else {
            m_doorT += dt;
            if (m_doorT >= kBoardTime) {
                m_phase = Phase::Driving;
                m_t = 0.0f;
            }
        }
        settle(dt, world);
        break;
    case Phase::Driving: {
        Input in = input;
        if (m_wantOut) { // erst anhalten, dann aussteigen
            in = {};
            in.handbrake = true;
        }
        drive(dt, world, people, boxes, in);
        if (m_wantOut && std::abs(m_v) < 0.05f) {
            m_from = camera();
            m_wantOut = false;
            m_v = 0.0f;
            m_phase = Phase::Leaving;
            m_t = 0.0f;
            m_flyT = -0.5f; // die Tür geht erst auf, dann kommt die Kamera
            m_flyLen = kFlyOut;
            setDoorSide(doorFree(1.0f, world) || !doorFree(-1.0f, world) ? 1.0f : -1.0f);
            const glm::vec2 out = m_spot + m_sideDir * 0.05f;
            m_figPos = glm::vec3(out.x, world.groundAt(out, position().y, 0.45f), out.y);
            m_figSpeed = 0.0f;
            m_figHeading = headingOf(m_sideDir);
            m_exitYaw = std::atan2(-m_sideDir.y, -m_sideDir.x);
        }
        break;
    }
    case Phase::Leaving:
        if (m_t >= std::max(kExitTime, kFlyOut + 0.5f)) {
            m_phase = Phase::Parked;
            m_flyLen = 0.0f;
            done = true;
        }
        settle(dt, world);
        break;
    default:
        m_braking = false;
        settle(dt, world);
        break;
    }
    if (inside()) {
        updateChase(dt, world);
    }
    return done;
}

// ---------------------------------------------------------------------------
// Kamera
// ---------------------------------------------------------------------------

void PlayerCar::updateChase(float dt, const WalkWorld& world) {
    m_mouseIdle += dt;
    m_camH = wrap(m_camH + wrap(m_h - m_camH) * (1.0f - std::exp(-3.2f * dt)));
    if (m_mouseIdle > 1.5f && std::abs(m_v) > 2.0f) { // beim Fahren wieder hinter das Auto
        const float k = std::exp(-1.8f * dt);
        m_orbitYaw *= k;
        m_orbitPitch *= k;
    }
    // Häuser im Weg: näher heran
    const float full = length() * 0.9f + 3.4f + std::abs(m_v) * 0.05f;
    const float before = m_camDist;
    m_camDist = full;
    const Camera c = chase();
    float freeDist = full;
    for (float s = 0.35f; s <= 1.0f; s += 0.05f) {
        const glm::vec3 q = c.target + (c.eye - c.target) * s;
        const glm::vec2 p0(q.x, q.z);
        glm::vec2 p = p0;
        world.pushOut(p, q.y - 0.3f, 0.05f, 0.6f, 0.25f);
        if (glm::distance(p, p0) > 1e-3f) {
            freeDist = full * std::max(0.35f, s - 0.07f);
            break;
        }
    }
    if (m_camSnap) {
        m_camDist = freeDist;
        m_camSnap = false;
    } else { // nah zügig, wieder weg nur langsam
        m_camDist = before + (freeDist - before) * (1.0f - std::exp((freeDist < before ? -14.0f : -2.0f) * dt));
    }
}

Camera PlayerCar::chase() const {
    Camera cam;
    const float h = m_camH + m_orbitYaw;
    const float pitch = 0.27f + m_orbitPitch;
    const glm::vec2 back = -dirH(h);
    const glm::vec3 pos = position();
    cam.target = pos + glm::vec3(0.0f, 1.25f, 0.0f);
    cam.eye = cam.target + glm::vec3(back.x * std::cos(pitch), std::sin(pitch), back.y * std::cos(pitch)) * m_camDist;
    cam.eye.y = std::max(cam.eye.y, pos.y + 0.5f);
    cam.fovY = glm::radians(56.0f + std::min(std::abs(m_v), 30.0f) * 0.35f);
    cam.nearZ = 0.12f;
    cam.farZ = 2500.0f;
    return cam;
}

Camera PlayerCar::camera() const {
    Camera to = chase();
    const bool leaving = m_phase == Phase::Leaving;
    if (m_flyLen <= 0.0f || (!leaving && m_flyT >= m_flyLen)) {
        return to;
    }
    if (leaving) { // zurück in den Kopf, Blick vom Auto weg
        to.eye = m_figPos + glm::vec3(0.0f, FirstPerson::kEyeHeight, 0.0f);
        to.target = to.eye + glm::vec3(m_sideDir.x, 0.0f, m_sideDir.y) * 8.0f;
        to.fovY = glm::radians(62.0f);
    }
    const float t = std::clamp(m_flyT / m_flyLen, 0.0f, 1.0f);
    const float s = smoother(t);
    Camera c = to;
    c.eye = glm::mix(m_from.eye, to.eye, s);
    c.eye.y += std::sin(s * kPi) * 0.7f; // kleiner Bogen über das Auto
    // Blickrichtung getrennt überblenden: erst dreht der Blick zum Auto
    const glm::vec3 d0 = glm::normalize(m_from.target - m_from.eye);
    glm::vec3 dCar = position() + glm::vec3(0.0f, 1.1f, 0.0f) - c.eye;
    dCar = glm::length(dCar) > 0.3f ? glm::normalize(dCar) : d0;
    const glm::vec3 d1 = glm::normalize(to.target - to.eye);
    auto turn = [](glm::vec3 a, glm::vec3 b, float k) { // Drehung über Winkel, nie durch den Nullpunkt
        const float ya = std::atan2(a.x, a.z), yb = std::atan2(b.x, b.z);
        const float pa = std::asin(std::clamp(a.y, -1.0f, 1.0f)), pb = std::asin(std::clamp(b.y, -1.0f, 1.0f));
        const float y = ya + wrap(yb - ya) * k, p = pa + (pb - pa) * k;
        return glm::vec3(std::sin(y) * std::cos(p), std::sin(p), std::cos(y) * std::cos(p));
    };
    glm::vec3 d;
    if (leaving) {
        d = turn(d0, d1, smoother((t - 0.25f) / 0.75f));
    } else {
        d = turn(turn(d0, dCar, smoother(t / 0.45f)), d1, smoother((t - 0.4f) / 0.6f));
    }
    c.target = c.eye + d * 8.0f;
    c.fovY = m_from.fovY + (to.fovY - m_from.fovY) * s;
    c.nearZ = 0.08f;
    return c;
}

// ---------------------------------------------------------------------------
// Ausgabe
// ---------------------------------------------------------------------------

glm::vec3 PlayerCar::position() const {
    const VehicleAxles& ax = vehicleAxles(m_model);
    return {m_c.x, m_yR + (m_yF - m_yR) * ax.rear / ax.wheelbase, m_c.y};
}

glm::vec2 PlayerCar::velocity() const { return fwd() * m_v; }

VehicleView PlayerCar::view() const {
    const VehicleAxles& ax = vehicleAxles(m_model);
    VehicleView v;
    v.kind = vehicleModels()[static_cast<size_t>(m_model)].kind;
    v.model = m_model;
    v.palette = m_palette;
    v.parked = m_phase != Phase::Driving;
    const glm::vec2 f = fwd();
    const glm::vec2 l = left();
    const glm::vec3 z = glm::normalize(glm::vec3(f.x * ax.wheelbase, m_yF - m_yR, f.y * ax.wheelbase));
    glm::vec3 x = glm::normalize(glm::vec3(l.x, m_roll, l.y));
    const glm::vec3 y = glm::normalize(glm::cross(z, x));
    x = glm::cross(y, z);
    v.transform = glm::mat4(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(z, 0.0f), glm::vec4(position(), 1.0f));
    v.forward = z;
    v.right = -x;
    v.length = length();
    v.width = width();
    v.braking = m_braking;
    v.speed = std::abs(m_v);
    v.steer = m_steer;
    v.id = kId;
    return v;
}

Traffic::Box PlayerCar::box() const { return {m_c, fwd(), length() * 0.5f, width() * 0.5f}; }

FirstPerson::Box PlayerCar::solid() const {
    const float y = position().y;
    return {m_c, fwd(), glm::vec2(length() * 0.5f, width() * 0.5f), y, y + 1.7f};
}

} // namespace tt
