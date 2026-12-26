#include "game/Traffic.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

// ===========================================================================
// Lenkung der Straßenfahrzeuge (nicht Straßenbahn).
//
// Die Verkehrsregeln rechnen weiter eindimensional (Spur, Front bei s, Tempo). Jedes Fahrzeug hat dazu eine
// eigene Lage: Hinterachse, Richtung, Lenkeinschlag. Sie ändert sich NUR durch Fahren (Fahrradmodell):
//   Drehung je Meter = tan(Einschlag) / Radstand.
// Damit kann sich nichts im Stand drehen, seitwärts rutschen oder springen.
//  - Normale Fahrt: die Vorderachse zielt auf einen Punkt ein Stück voraus auf der Leitlinie (Spur +
//    Ausweichen/Spurwechsel/Ausholen), Einschlag und Einschlagtempo sind begrenzt; die Hinterachse läuft nach.
//  - Ein-/Ausparken und Wenden: vorher geplante Züge der Hinterachse (weiche Kurven 5. Grades bzw. Kreisbögen,
//    auch rückwärts), geprüft gegen Abgestellte; die Richtung ist immer die Tangente der Bahn.
// ===========================================================================

namespace tt {

namespace {

glm::vec2 rightOf(glm::vec2 d) { return glm::vec2(-d.y, d.x); }
float cross2(glm::vec2 a, glm::vec2 b) { return a.x * b.y - a.y * b.x; }
glm::vec2 dirOf(float psi) { return glm::vec2(std::cos(psi), std::sin(psi)); }
float angleOf(glm::vec2 d) { return std::atan2(d.y, d.x); }
float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
float wrapAngle(float a) {
    while (a > glm::pi<float>()) {
        a -= glm::two_pi<float>();
    }
    while (a < -glm::pi<float>()) {
        a += glm::two_pi<float>();
    }
    return a;
}

constexpr float kCurveAccel = 2.8f;  // Querbeschleunigung in Kurven (m/s²)
constexpr float kCurveBrake = 2.0f;  // vorausschauendes Bremsen
constexpr float kForwardPark = 2.6f; // Tempo beim Einscheren / Ausfahren (m/s)
constexpr float kReversePark = 1.3f; // rückwärts
constexpr float kPathStep = 0.15f;   // Punktabstand geplanter Züge (m)

} // namespace

// ---------------------------------------------------------------------------
// Leitlinie: Punkte auf der Route, auch vor der Front (back < 0)
// ---------------------------------------------------------------------------

void Traffic::routeAt(const Vehicle& v, float back, size_t& k, float& s) const {
    k = v.ri;
    s = v.s - back;
    while (s < 0.0f && k > 0) {
        --k;
        s += m_segs[static_cast<size_t>(v.route[k])].length;
    }
    while (k + 1 < v.route.size() && s > m_segs[static_cast<size_t>(v.route[k])].length) {
        s -= m_segs[static_cast<size_t>(v.route[k])].length;
        ++k;
    }
}

// Punkt und weiche Richtung auf einem Stück; vor dem Anfang und hinter dem Ende geradeaus verlängert
glm::vec2 Traffic::segPoint(const Seg& seg, float s, glm::vec2& tangent) const {
    glm::vec2 t;
    const glm::vec3 p = pointOn(seg, std::clamp(s, 0.0f, seg.length), &t);
    const glm::vec3 pa = pointOn(seg, std::clamp(s - 0.6f, 0.0f, seg.length));
    const glm::vec3 pb = pointOn(seg, std::clamp(s + 0.6f, 0.0f, seg.length));
    const glm::vec2 d(pb.x - pa.x, pb.z - pa.z);
    tangent = glm::length(d) > 0.05f ? glm::normalize(d) : t;
    glm::vec2 out(p.x, p.z);
    if (s < 0.0f) {
        out += t * s;
    } else if (s > seg.length) {
        out += t * (s - seg.length);
    }
    return out;
}

// Gewünschter seitlicher Abstand zur Spurmitte (m, + = rechts) auf Stück k der Route bei s
float Traffic::guideLat(const Vehicle& v, size_t k, float s, float back) const {
    const int si = v.route[k];
    const Seg& S = m_segs[static_cast<size_t>(si)];
    float lat = 0.0f;
    // An Abgestellten vorbei (auch solche kurz hinter oder vor einer Kreuzung: der Bogen reicht hinein)
    if (!m_parked.empty() && v.avoidK > 0.0f) {
        float base = 0.0f; // Anfang des Stücks j, gemessen vom Anfang des Stücks k
        for (size_t j = k; j < v.route.size() && j < k + 4 && base - s < 9.0f; ++j) {
            const Seg& T = m_segs[static_cast<size_t>(v.route[j])];
            if (!T.connector) {
                lat = std::min(lat, avoidParked(v.route[j], s - base, v.width, v.id));
            }
            base += T.length;
        }
        base = 0.0f;
        for (size_t j = k; j > 0 && k - j < 3 && s - base < 9.0f;) {
            --j;
            const Seg& T = m_segs[static_cast<size_t>(v.route[j])];
            base -= T.length;
            if (!T.connector) {
                lat = std::min(lat, avoidParked(v.route[j], s - base, v.width, v.id));
            }
        }
        lat *= smooth01(v.avoidK);
    }
    // Rettungsgasse: an den Bordstein, soweit dort niemand steht
    if (v.pull > 0.0f && k == v.ri && !S.connector) {
        lat = std::min(smooth01(v.pull) * curbOffset(si, v.width), curbLimit(si, s, v.width, v.id, 1e9f));
    }
    // Letzter Ausweg beim Einparken (kein Zug möglich): in flachem Bogen so weit wie möglich an den Bordstein
    if (v.parkPlan == 3 && k + 1 == v.route.size() && si == v.destLane && !v.inLane) {
        const float ramp = 9.0f * vehicleAxles(v.model).wheelbase / 2.8f;
        const float want = curbOffset(si, v.width) * (1.0f - smooth01((v.destS - v.length - s) / ramp));
        if (want > 0.02f) {
            lat = std::min(want, curbLimit(si, s, v.width, v.id, v.destS - 0.3f));
        }
    }
    // Spurwechsel: Stellen hinter dem Fahrzeug liegen noch auf der alten Spur
    if (v.shift != 0.0f && v.shiftLen > 0.0f) {
        lat += v.shift0 * smooth01(1.0f - (v.shiftGone - back) / v.shiftLen);
    }
    // Blaulicht: links an denen vorbei, die Platz gemacht haben
    if (v.siren) {
        lat += v.passLat;
    }
    // Abbiegen: vorn etwas ausholen, damit die nachlaufende Hinterachse nicht über den Bordstein schneidet
    if (S.connector && std::abs(S.turnAngle) > 0.35f && S.turn != TurnKind::UTurn && S.length > 1.0f) {
        const float wb = vehicleAxles(v.model).wheelbase;
        const float amount = std::min(0.9f, 0.35f * wb * wb * std::abs(S.turnAngle) / S.length);
        const float ramp = 0.35f * S.length;
        lat -= (S.turnAngle > 0.0f ? 1.0f : -1.0f) * amount * smooth01(s / ramp) * smooth01((S.length - s) / ramp);
    }
    return lat;
}

glm::vec2 Traffic::guidePoint(const Vehicle& v, float back, glm::vec2* tangent) const {
    size_t k = 0;
    float s = 0.0f;
    routeAt(v, back, k, s);
    glm::vec2 t;
    const glm::vec2 p = segPoint(m_segs[static_cast<size_t>(v.route[k])], s, t);
    if (tangent) {
        *tangent = t;
    }
    return p + rightOf(t) * guideLat(v, k, s, back);
}

// Lage, wenn das Fahrzeug der Leitlinie genau folgt; back = Hinterachse hinter der Front
Traffic::Pose Traffic::guidePose(const Vehicle& v, float back) const {
    glm::vec2 t;
    Pose q;
    q.p = guidePoint(v, back, &t);
    const glm::vec2 d = guidePoint(v, back - vehicleAxles(v.model).wheelbase) - q.p;
    q.psi = angleOf(glm::length(d) > 0.1f ? d : t);
    return q;
}

// Lage parallel zur Spur: Front bei s, seitlich lat
Traffic::Pose Traffic::curbPose(int lane, float s, float lat, float length, int model) const {
    const Seg& L = m_segs[static_cast<size_t>(lane)];
    const VehicleAxles& ax = vehicleAxles(model);
    glm::vec2 tr;
    glm::vec2 tf;
    const glm::vec2 r = segPoint(L, s - length * 0.5f - ax.rear, tr);
    const glm::vec2 f = segPoint(L, s - length * 0.5f + ax.front, tf);
    Pose q;
    q.p = r + rightOf(tr) * lat;
    const glm::vec2 d = f + rightOf(tf) * lat - q.p;
    q.psi = angleOf(glm::length(d) > 0.1f ? d : tr);
    return q;
}

Traffic::Pose Traffic::poseOf(const Vehicle& v) const {
    if (v.posed) {
        return v.pose;
    }
    if (v.startLane >= 0 && v.traveled <= 0.0f && !v.startInLane && v.route[v.ri] == v.startLane) {
        return curbPose(v.startLane, v.s, curbOffset(v.startLane, v.width), v.length, v.model);
    }
    return guidePose(v, v.length * 0.5f + vehicleAxles(v.model).rear);
}

Traffic::Box Traffic::poseBox(const Pose& q, int model, float length, float width) {
    Box b;
    b.f = dirOf(q.psi);
    b.c = q.p + b.f * vehicleAxles(model).rear;
    b.hl = length * 0.5f;
    b.hw = width * 0.5f;
    return b;
}

// Umkehrung: Lage aus einem Grundriss (abgestellte Fahrzeuge ohne eigene Lage)
Traffic::Pose Traffic::poseFromBox(const Box& b, int model) {
    Pose q;
    q.psi = angleOf(b.f);
    q.p = b.c - b.f * vehicleAxles(model).rear;
    return q;
}

// Wo steht das Fahrzeug wirklich? Seitlicher Abstand zur Spurmitte, back Meter hinter der Front
float Traffic::actualLat(const Vehicle& v, float back) const {
    if (v.tram) {
        return lateralOffset(v, back);
    }
    const Box b = poseBox(poseOf(v), v.model, v.length, v.width);
    const glm::vec2 p = b.c + b.f * (b.hl - back);
    size_t k = 0;
    float s = 0.0f;
    routeAt(v, back, k, s);
    glm::vec2 t;
    const glm::vec2 c = segPoint(m_segs[static_cast<size_t>(v.route[k])], s, t);
    return glm::dot(p - c, rightOf(t));
}

// ---------------------------------------------------------------------------
// Fahren
// ---------------------------------------------------------------------------

// Lage nach ds Metern (negativ = rückwärts) in dt Sekunden
Traffic::Pose Traffic::nextPose(const Vehicle& v, float ds, float dt) const {
    if (!v.man.empty()) {
        return manPose(v, v.manU + std::abs(ds));
    }
    const VehicleAxles& ax = vehicleAxles(v.model);
    Pose q = poseOf(v);
    if (std::abs(ds) < 1e-6f) {
        return q;
    }
    const glm::vec2 h = dirOf(q.psi);
    float want = 0.0f;
    if (ds > 0.0f) {
        const glm::vec2 F = q.p + h * ax.wheelbase;
        const float backF = v.length * 0.5f - ax.front;
        glm::vec2 t;
        const glm::vec2 R = guidePoint(v, backF, &t);
        const float side = std::abs(glm::dot(F - R, rightOf(t)));
        // weit daneben (z. B. nach dem Ausparken): flach zurück statt quer
        float look = std::clamp(0.8f + 0.28f * v.v, 1.1f, 4.0f) * std::sqrt(ax.wheelbase / 2.8f);
        look = std::max(look, std::min(2.2f * side, 7.0f));
        const glm::vec2 T = guidePoint(v, backF - look - ds);
        want = glm::distance(T, F) > 0.05f ? wrapAngle(angleOf(T - F) - q.psi) : 0.0f;
        // Vorderachse und Lage auf der Spur zusammenhalten (Innen- und Außenbahn sind verschieden lang)
        ds *= 1.0f + std::clamp(0.4f * glm::dot(R - F, h), -0.35f, 0.35f);
    } else {
        const glm::vec2 T = guidePoint(v, v.length * 0.5f + ax.rear + 1.4f * ax.wheelbase);
        const glm::vec2 d = T - q.p;
        want = std::atan(ax.wheelbase * 2.0f * glm::dot(d, rightOf(h)) / std::max(glm::dot(d, d), 1.0f));
    }
    want = std::clamp(want, -ax.maxSteer, ax.maxSteer);
    q.steer += std::clamp(want - q.steer, -ax.steerRate * dt, ax.steerRate * dt);
    if (ds > 0.0f) { // ds = Weg der Vorderachse
        const float turn = ds * std::sin(q.steer) / ax.wheelbase;
        q.p += dirOf(q.psi + turn * 0.5f) * (ds * std::cos(q.steer));
        q.psi = wrapAngle(q.psi + turn);
    } else {
        const float turn = ds * std::tan(q.steer) / ax.wheelbase;
        q.p += dirOf(q.psi + turn * 0.5f) * ds;
        q.psi = wrapAngle(q.psi + turn);
    }
    return q;
}

Traffic::Pose Traffic::manPose(const Vehicle& v, float u) const {
    const auto& pts = v.man;
    u = std::clamp(u, 0.0f, pts.back().arc);
    const auto it = std::upper_bound(pts.begin(), pts.end(), u, [](float a, const ManPoint& p) { return a < p.arc; });
    size_t i = it == pts.begin() ? 0 : static_cast<size_t>(it - pts.begin()) - 1;
    i = std::min(i, pts.size() - 2);
    const ManPoint& a = pts[i];
    const ManPoint& b = pts[i + 1];
    const float f = b.arc - a.arc > 1e-6f ? std::clamp((u - a.arc) / (b.arc - a.arc), 0.0f, 1.0f) : 1.0f;
    Pose q;
    q.p = glm::mix(a.q.p, b.q.p, f);
    q.psi = wrapAngle(a.q.psi + wrapAngle(b.q.psi - a.q.psi) * f);
    q.steer = glm::mix(a.q.steer, b.q.steer, f);
    return q;
}

// Erlaubtes Tempo im laufenden Zug, Fahrtrichtung und Weg bis zum nächsten Gangwechsel (oder Ende)
float Traffic::manSpeed(const Vehicle& v, bool& reverse, float& toStop) const {
    const auto it =
        std::upper_bound(v.man.begin(), v.man.end(), v.manU + 1e-4f, [](float a, const ManPoint& p) { return a < p.arc; });
    const size_t i = it == v.man.begin() ? 0 : static_cast<size_t>(it - v.man.begin()) - 1;
    size_t j = std::min(i + 1, v.man.size() - 1);
    reverse = v.man[j].reverse;
    while (j + 1 < v.man.size() && v.man[j + 1].reverse == reverse) {
        ++j;
    }
    toStop = v.man[j].arc - v.manU;
    return std::max(v.man[i].vmax, 0.25f);
}

// Tempo in Kurven: enge Stellen voraus (vorgerechnet je Stück) und der jetzige Einschlag
float Traffic::curveLimit(const Vehicle& v) const {
    float limit = 1e9f;
    float ahead = -v.s;
    for (size_t k = v.ri; k < v.route.size() && ahead < 40.0f; ++k) {
        const Seg& S = m_segs[static_cast<size_t>(v.route[k])];
        if (!S.curveCap.empty()) {
            const float s = k == v.ri ? v.s : 0.0f;
            const auto it = std::upper_bound(S.arcs.begin(), S.arcs.end(), s);
            const size_t i = it == S.arcs.begin() ? 0 : static_cast<size_t>(it - S.arcs.begin()) - 1;
            const float cap = S.curveCap[std::min(i, S.curveCap.size() - 1)];
            limit = std::min(limit, std::sqrt(cap * cap + 2.0f * kCurveBrake * std::max(ahead, 0.0f)));
        }
        ahead += S.length;
    }
    if (v.posed && v.man.empty()) {
        const float t = std::abs(std::tan(v.pose.steer));
        if (t > 0.03f) { // erst mit gerade werdenden Rädern wieder beschleunigen
            limit = std::min(limit, std::max(1.8f, std::sqrt(kCurveAccel * vehicleAxles(v.model).wheelbase / t)));
        }
        // Ausweichbogen voraus: Versatz auf den nächsten Metern
        size_t k = 0;
        float s = 0.0f;
        routeAt(v, -7.0f, k, s);
        const float shift = std::abs(guideLat(v, k, s, -7.0f) - actualLat(v, 0.5f));
        if (shift > 0.3f) {
            limit = std::min(limit, std::max(3.0f, std::sqrt(kCurveAccel * 60.0f / (5.8f * shift))));
        }
    }
    return limit;
}

void Traffic::buildCurveCaps() {
    for (Seg& S : m_segs) {
        S.curveCap.assign(S.pts.size(), 1e3f);
        S.turnAngle = 0.0f;
        if (S.pts.size() < 2) {
            continue;
        }
        const glm::vec2 d0 = S.pts[1] - S.pts[0];
        const glm::vec2 d1 = S.pts.back() - S.pts[S.pts.size() - 2];
        S.turnAngle = std::atan2(cross2(d0, d1), glm::dot(d0, d1));
        for (size_t i = 0; i < S.pts.size(); ++i) {
            const float s = S.arcs[i];
            if (s < 0.8f || s > S.length - 0.8f) {
                continue;
            }
            const float w = std::min({1.5f, s, S.length - s});
            const glm::vec3 a = pointOn(S, s - w);
            const glm::vec3 b = pointOn(S, s);
            const glm::vec3 c = pointOn(S, s + w);
            const glm::vec2 u(b.x - a.x, b.z - a.z);
            const glm::vec2 t(c.x - b.x, c.z - b.z);
            const float bend = std::abs(std::atan2(cross2(u, t), glm::dot(u, t))) / w;
            if (bend > 0.01f) {
                S.curveCap[i] = std::max(2.4f, std::sqrt(kCurveAccel / bend));
            }
        }
        for (size_t i = S.pts.size() - 1; i-- > 0;) { // rechtzeitig vorher bremsen
            const float next = S.curveCap[i + 1];
            S.curveCap[i] = std::min(S.curveCap[i], std::sqrt(next * next + 2.0f * kCurveBrake * (S.arcs[i + 1] - S.arcs[i])));
        }
    }
}

// ---------------------------------------------------------------------------
// Geplante Züge
// ---------------------------------------------------------------------------

// Weiche Kurve (5. Grades) für die Hinterachse von a nach b anhängen; steer in a und b = Einschlag am Rand.
// false = zu eng für die Lenkung.
bool Traffic::addLeg(std::vector<ManPoint>& out, const Pose& a, const Pose& b, bool reverse, int model) const {
    const VehicleAxles& ax = vehicleAxles(model);
    const float sign = reverse ? -1.0f : 1.0f;
    const float len = glm::distance(a.p, b.p);
    if (len < 0.3f) {
        return false;
    }
    const float lambda = len * 1.02f;
    const glm::vec2 d0 = dirOf(a.psi) * sign;
    const glm::vec2 d1 = dirOf(b.psi) * sign;
    const glm::vec2 v0 = d0 * lambda;
    const glm::vec2 v1 = d1 * lambda;
    const glm::vec2 a0 = rightOf(d0) * (sign * std::tan(a.steer) / ax.wheelbase * lambda * lambda);
    const glm::vec2 a1 = rightOf(d1) * (sign * std::tan(b.steer) / ax.wheelbase * lambda * lambda);
    const glm::vec2 A = b.p - a.p - v0 - a0 * 0.5f;
    const glm::vec2 B = v1 - v0 - a0;
    const glm::vec2 C = a1 - a0;
    const glm::vec2 c3 = 10.0f * A - 4.0f * B + 0.5f * C;
    const glm::vec2 c4 = -15.0f * A + 7.0f * B - C;
    const glm::vec2 c5 = 6.0f * A - 3.0f * B + 0.5f * C;
    const int n = std::max(16, static_cast<int>(std::ceil(len / kPathStep)));
    float arc = out.empty() ? 0.0f : out.back().arc;
    glm::vec2 last = a.p;
    for (int i = 0; i <= n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n);
        const glm::vec2 p = a.p + t * (v0 + t * (0.5f * a0 + t * (c3 + t * (c4 + t * c5))));
        const glm::vec2 dp = v0 + t * (a0 + t * (3.0f * c3 + t * (4.0f * c4 + t * 5.0f * c5)));
        const glm::vec2 dd = a0 + t * (6.0f * c3 + t * (12.0f * c4 + t * 20.0f * c5));
        const float l = glm::length(dp);
        if (l < 0.25f * lambda) {
            return false;
        }
        ManPoint m;
        m.q.p = p;
        m.q.psi = angleOf(dp * sign);
        m.q.steer = std::atan(ax.wheelbase * cross2(dp, dd) / (l * l * l) * sign);
        if (std::abs(m.q.steer) > ax.maxSteer * 1.005f) {
            return false;
        }
        arc += glm::distance(p, last);
        last = p;
        m.arc = arc;
        m.reverse = reverse;
        out.push_back(m);
    }
    return true;
}

// Kreisbogen mit festem Einschlag (gerade bei steer = 0) über dist Meter anhängen
void Traffic::addArc(std::vector<ManPoint>& out, Pose from, float dist, bool reverse, int model) const {
    const VehicleAxles& ax = vehicleAxles(model);
    const int n = std::max(2, static_cast<int>(std::ceil(dist / kPathStep)));
    const float step = dist / static_cast<float>(n);
    const float sign = reverse ? -1.0f : 1.0f;
    float arc = out.empty() ? 0.0f : out.back().arc;
    for (int i = 0; i <= n; ++i) {
        ManPoint m;
        m.q = from;
        m.arc = arc;
        m.reverse = reverse;
        out.push_back(m);
        const float turn = sign * step * std::tan(from.steer) / ax.wheelbase;
        from.p += dirOf(from.psi + turn * 0.5f) * (sign * step);
        from.psi = wrapAngle(from.psi + turn);
        arc += step;
    }
}

// Tempo je Punkt: Einschlag nur so schnell ändern, wie das Lenkrad mitkommt; vor Gangwechsel und Ende bremsen
void Traffic::finishMan(std::vector<ManPoint>& man, int model, float endSpeed) const {
    const VehicleAxles& ax = vehicleAxles(model);
    const float slow = ax.wheelbase > 3.8f ? 0.8f : 1.0f;
    for (size_t i = 0; i < man.size(); ++i) {
        man[i].vmax = (man[i].reverse ? kReversePark : kForwardPark) * slow;
        if (i + 1 < man.size() && man[i + 1].arc - man[i].arc > 1e-4f) {
            const float rate = std::abs(man[i + 1].q.steer - man[i].q.steer) / (man[i + 1].arc - man[i].arc);
            if (rate > 1e-3f) {
                man[i].vmax = std::max(0.5f, std::min(man[i].vmax, ax.steerRate / rate));
            }
        }
    }
    man.back().vmax = endSpeed;
    for (size_t i = man.size() - 1; i-- > 0;) {
        if (man[i].reverse != man[i + 1].reverse) {
            man[i].vmax = 0.0f;
        }
        const float next = man[i + 1].vmax;
        man[i].vmax = std::min(man[i].vmax, std::sqrt(next * next + 2.0f * 1.4f * (man[i + 1].arc - man[i].arc)));
    }
}

// Grundrisse der Abgestellten (und stehender Fahrzeuge am Bordstein) in der Nähe
std::vector<Traffic::Box> Traffic::obstaclesNear(glm::vec2 p, float radius, uint32_t selfId) const {
    std::vector<Box> out;
    if (m_playerBox && glm::distance(m_playerBox->c, p) < radius + 3.0f) {
        out.push_back(*m_playerBox);
    }
    for (const Parked& q : m_parked) {
        if (q.id == selfId) {
            continue;
        }
        const glm::vec3 c = pointOn(m_segs[static_cast<size_t>(q.lane)], std::max(0.0f, q.s - q.length * 0.5f));
        if (glm::distance(glm::vec2(c.x, c.z), p) < radius + 3.0f) {
            out.push_back(parkedBox(q));
        }
    }
    for (const Vehicle& w : m_vehicles) {
        if (w.id == selfId || w.tram) {
            continue;
        }
        const bool atCurb = w.settled || (w.startLane >= 0 && !w.startInLane && w.traveled < 0.05f);
        if (atCurb && glm::distance(poseOf(w).p, p) < radius) {
            out.push_back(vehicleBox(w));
        } else if (w.parkPlan != 0 && !w.inLane && w.ri + 1 == w.route.size() && w.route[w.ri] == w.destLane && toDestination(w) < 25.0f) {
            // parkt gleich hier ein: der Platz gilt schon als belegt
            const Pose goal = curbPose(w.destLane, w.destS, curbOffset(w.destLane, w.width), w.length, w.model);
            if (glm::distance(goal.p, p) < radius) {
                out.push_back(poseBox(goal, w.model, w.length, w.width));
            }
        }
    }
    return out;
}

bool Traffic::manFree(const std::vector<ManPoint>& man, const std::vector<Box>& obstacles, const Vehicle& v, float margin) const {
    if (obstacles.empty()) {
        return true;
    }
    const auto hits = [&](const Pose& q, float grow) {
        Box b = poseBox(q, v.model, v.length, v.width);
        b.hl += grow;
        b.hw += grow;
        for (const Box& o : obstacles) {
            if (overlap(b, o)) {
                return true;
            }
        }
        return false;
    };
    // wer schon sehr dicht steht, darf trotzdem losfahren
    if (hits(man.front().q, margin)) {
        margin = -0.05f;
    }
    float last = -1.0f;
    for (size_t i = 0; i < man.size(); ++i) {
        if (i + 1 < man.size() && man[i].arc - last < 0.28f) {
            continue;
        }
        last = man[i].arc;
        if (hits(man[i].q, margin)) {
            return false;
        }
    }
    return true;
}

// Einparken von der Lage `from` zum Platz am Bordstein: vorwärts (flaches S) oder rückwärts
bool Traffic::planPullIn(const Vehicle& v, const Pose& from, bool reverse, std::vector<ManPoint>& man) const {
    const Pose goal = curbPose(v.destLane, v.destS, curbOffset(v.destLane, v.width), v.length, v.model);
    const std::vector<Box> obstacles = obstaclesNear(goal.p, 26.0f, v.id);
    const float full = vehicleAxles(v.model).maxSteer * 0.97f;
    std::vector<ManPoint> tmp;
    for (float e : {0.0f, 0.5f, 1.0f}) {
        for (float b : {0.0f, 0.5f, 1.0f}) {
            Pose a = from;
            Pose z = goal;
            z.steer = -e * full; // endet notfalls mit nach links gestellten Rädern
            if (reverse) {
                a.steer = b * full; // Räder vor dem Zurücksetzen im Stand nach rechts
            } else if (b > 0.0f) {
                break; // rollt heran: Einschlag bleibt stetig
            }
            tmp.clear();
            if (addLeg(tmp, a, z, reverse, v.model) && manFree(tmp, obstacles, v, 0.12f)) {
                finishMan(tmp, v.model, 0.0f);
                man = std::move(tmp);
                return true;
            }
        }
    }
    return false;
}

// Ausparken: wenn nötig erst zurücksetzen, dann links heraus auf die Leitlinie
bool Traffic::planPullOut(const Vehicle& v, std::vector<ManPoint>& man) const {
    const VehicleAxles& ax = vehicleAxles(v.model);
    const Pose start = poseOf(v);
    const Seg& L = m_segs[static_cast<size_t>(v.route[v.ri])];
    const std::vector<Box> obstacles = obstaclesNear(start.p, 28.0f, v.id);
    const float full = ax.maxSteer * 0.97f;
    const float scale = std::pow(ax.wheelbase / 2.8f, 0.85f);
    const float toRear = v.length * 0.5f + ax.rear;
    Vehicle ghost = v;
    ghost.avoidK = 1.0f;
    ghost.pull = 0.0f;
    ghost.parkPlan = 0;
    std::vector<ManPoint> tmp;
    for (float back : {0.0f, 0.5f, 0.9f, 1.3f, 1.8f, 2.4f}) {
        std::vector<ManPoint> lead;
        Pose from = start;
        if (back > 0.0f) {
            Pose r = start;
            r.steer = 0.0f;
            addArc(lead, r, back, true, v.model);
            if (!manFree(lead, obstacles, v, 0.12f)) {
                break; // hinten kein Platz
            }
            from = lead.back().q;
        }
        for (float b : {0.0f, 0.5f, 1.0f}) {
            for (float X : {11.0f, 9.5f, 8.2f, 7.2f, 6.4f, 5.6f, 5.0f}) {
                const float dist = X * scale;
                if (v.s - back + dist > L.length - 0.2f) {
                    continue; // nicht bis in die Kreuzung
                }
                Pose a = from;
                a.steer = -b * full;
                const Pose z = guidePose(ghost, toRear + back - dist);
                tmp = lead;
                if (addLeg(tmp, a, z, false, v.model) && manFree(tmp, obstacles, v, 0.12f)) {
                    finishMan(tmp, v.model, kForwardPark);
                    man = std::move(tmp);
                    return true;
                }
            }
        }
    }
    return false;
}

// Wenden in der Sackgasse in mehreren Zügen (vor, zurück, vor ...), so wenig wie möglich über den Rand
bool Traffic::planTurnAround(const Vehicle& v, std::vector<ManPoint>& man) const {
    const VehicleAxles& ax = vehicleAxles(v.model);
    if (v.ri + 1 >= v.route.size()) {
        return false;
    }
    const Seg& C = m_segs[static_cast<size_t>(v.route[v.ri])];
    const Seg& O = m_segs[static_cast<size_t>(v.route[v.ri + 1])];
    const Pose start = poseOf(v);
    const glm::vec2 left = -rightOf(dirOf(start.psi));
    const float R = ax.wheelbase / std::tan(ax.maxSteer * 0.97f);
    const float D = std::max(0.5f, glm::dot(O.pts.front() - start.p, left)); // Gegenspur links von mir
    const float mid = D - std::abs(O.offset);                                // Straßenmitte links von mir
    const float roadHalf = std::abs(O.offset) + 1.2f + O.curbRoom;
    const float frontX = v.length * 0.5f + ax.rear;
    const float tailX = v.length * 0.5f - ax.rear;
    const float hw = v.width * 0.5f;
    const float need = 1.0f - D / (2.0f * R); // so viel muss das Zurücksetzen beitragen (Summe der cos-Unterschiede)
    (void)C;
    struct Move {
        float angle;
        bool reverse;
    };
    for (float over = 0.3f; over < 6.0f; over += 0.4f) {
        // y = nach links, th = Drehung nach links; beides beginnt bei 0
        std::vector<Move> moves;
        float y = 0.0f;
        float th = 0.0f;
        float done = 0.0f;
        const float yMax = mid + roadHalf + over;
        const float yMin = mid - roadHalf - over;
        constexpr float kStep = 0.02f;
        bool ok = need <= 0.0f;
        for (int turn = 0; turn < 4 && !ok; ++turn) {
            float fwd = 0.0f;
            while (th < 2.6f) { // vorwärts links, bis die Nase an den Rand kommt
                const float t2 = th + kStep;
                const float y2 = y + R * (std::cos(th) - std::cos(t2));
                if (t2 > 0.3f && y2 + frontX * std::sin(t2) + hw * std::abs(std::cos(t2)) > yMax) {
                    break;
                }
                if (turn == 0 && 2.0f * std::cos(t2) < need) {
                    break; // weiter drehen hilft nicht: ein Zug zurück genügt von hier
                }
                th = t2;
                y = y2;
                fwd += kStep;
            }
            float rev = 0.0f;
            while (th < 3.0f) { // rückwärts rechts, bis das Heck an den Rand kommt oder es reicht
                const float t2 = th + kStep;
                const float dc = std::cos(th) - std::cos(t2);
                const float y2 = y - R * dc;
                if (t2 > 0.3f && y2 - tailX * std::sin(t2) - hw * std::abs(std::cos(t2)) < yMin) {
                    break;
                }
                done += dc;
                th = t2;
                y = y2;
                rev += kStep;
                if (done >= need) {
                    ok = true;
                    break;
                }
            }
            if (fwd + rev < 0.1f) {
                break;
            }
            moves.push_back({fwd, false});
            moves.push_back({rev, true});
        }
        if (!ok) {
            continue;
        }
        moves.push_back({glm::pi<float>() - th, false});
        std::vector<ManPoint> tmp;
        Pose q = start;
        for (const Move& m : moves) {
            if (m.angle < 0.03f) {
                continue;
            }
            q.steer = (m.reverse ? 1.0f : -1.0f) * ax.maxSteer * 0.97f; // negativ = links
            addArc(tmp, q, m.angle * R, m.reverse, v.model);
            q = tmp.back().q;
        }
        if (tmp.size() < 2) {
            return false;
        }
        finishMan(tmp, v.model, 1.6f);
        man = std::move(tmp);
        return true;
    }
    return false;
}

void Traffic::startMan(Vehicle& v, std::vector<ManPoint>&& man, ManKind kind, float pause) {
    v.pose = poseOf(v);
    v.posed = true;
    v.man = std::move(man);
    v.manU = 0.0f;
    v.manKind = kind;
    v.manWait = pause + std::abs(v.man.front().q.steer - v.pose.steer) / vehicleAxles(v.model).steerRate;
}

// Front auf der Spur nach der wirklichen Lage neu bestimmen
void Traffic::syncToPose(Vehicle& v) {
    const Box b = poseBox(v.pose, v.model, v.length, v.width);
    const Seg& S = m_segs[static_cast<size_t>(v.route[v.ri])];
    v.s = std::clamp(closestPointOnPolyline(S.pts, b.c + b.f * b.hl).arcLength, 0.0f, S.length);
}

// ds Meter im laufenden Zug weiter; am Gangwechsel kurz anhalten und umlenken, am Ende normal weiterfahren
void Traffic::advanceMan(Vehicle& v, float ds) {
    bool reverse = false;
    float toStop = 0.0f;
    manSpeed(v, reverse, toStop);
    ds = std::min(ds, toStop);
    v.manU += ds;
    v.pose = manPose(v, v.manU);
    const float total = v.man.back().arc;
    if (v.manU < total - 1e-3f) {
        if (ds >= toStop - 1e-4f) { // Gangwechsel
            v.v = 0.0f;
            v.manU = v.manU + 2e-4f;
            const float steer = v.pose.steer;
            v.manWait = 0.3f + std::abs(manPose(v, v.manU).steer - steer) / vehicleAxles(v.model).steerRate;
        }
        if (v.manKind == ManKind::Turn) {
            v.s = m_segs[static_cast<size_t>(v.route[v.ri])].length * std::min(v.manU / total, 0.98f);
        } else {
            syncToPose(v);
            // Einparken gleich hinter der Kreuzung: der Zug reicht noch aus dem Verbinder heraus
            if (v.manKind == ManKind::PullIn && v.ri + 1 < v.route.size() &&
                v.s >= m_segs[static_cast<size_t>(v.route[v.ri])].length - 0.05f) {
                ++v.ri;
                syncToPose(v);
            }
        }
        return;
    }
    const ManKind kind = v.manKind;
    if (kind == ManKind::PullIn) {
        ++(v.man.back().reverse ? m_steer.reverseIn : m_steer.forwardIn);
    } else if (kind == ManKind::PullOut) {
        ++m_steer.out;
        m_steer.outBack += v.man.front().reverse ? 1 : 0;
    } else {
        ++m_steer.turns;
    }
    v.man.clear();
    v.manKind = ManKind::None;
    if (kind == ManKind::Turn) {
        ++v.ri;
        v.lineStop = 0.0f;
        v.arrival = -1.0f;
        v.ghostLane = -1;
    }
    syncToPose(v);
    if (kind == ManKind::PullIn) {
        v.ri = v.route.size() - 1;
        v.settled = true;
        v.v = 0.0f;
        v.s = v.destS;
    } else if (kind == ManKind::PullOut) {
        v.avoidK = 1.0f;
    }
}

void Traffic::steerNote(const Vehicle& v, const char* what) const {
    if (g_steerLog) {
        std::fprintf(stderr, "[Zug] t=%.1f #%u %s: %s %s\n", m_time, v.id, vehicleModels()[static_cast<size_t>(v.model)].piece, what,
                     debugDescribe(v.id).c_str());
    }
}

uint32_t Traffic::findManoeuvre(int kind, glm::vec3& pos) const {
    for (const Vehicle& v : m_vehicles) {
        const Seg& S = m_segs[static_cast<size_t>(v.route[v.ri])];
        bool hit = false;
        switch (kind) {
        case 1: hit = v.manKind == ManKind::PullIn && v.manU < 1.0f && !v.man.empty() && !v.man.back().reverse; break;
        case 2: hit = v.manKind == ManKind::PullIn && v.manU < 0.5f && !v.man.empty() && v.man.back().reverse; break;
        case 3: hit = v.manKind == ManKind::PullOut && v.manU > 0.02f && v.manU < 1.0f; break;
        case 4: hit = v.manKind == ManKind::Turn && v.manU < 1.0f; break;
        case 5: hit = !v.tram && S.connector && std::abs(S.turnAngle) > 1.0f && S.turn != TurnKind::UTurn && v.s < 2.0f && v.v > 0.5f; break;
        default: break;
        }
        if (hit) {
            const Pose q = poseOf(v);
            const glm::vec3 g = pointOn(S, std::min(v.s, S.length));
            pos = glm::vec3(q.p.x, g.y, q.p.y);
            return v.id;
        }
    }
    return 0;
}

// Neues Ziel, wenn das Einparken nicht geht (Platz weg oder zu eng)
bool Traffic::newDestination(Vehicle& v) {
    const int cur = v.route[v.ri];
    if (m_segs[static_cast<size_t>(cur)].connector || !v.granted.empty()) {
        return false;
    }
    for (int attempt = 0; attempt < 16 && !m_places.empty(); ++attempt) {
        const Place& pl = m_places[rnd() % m_places.size()];
        if (pl.lane < 0 || pl.lane == cur || (v.heavy && m_segs[static_cast<size_t>(pl.lane)].alley)) {
            continue;
        }
        const float f = freeCurbSpot(pl.lane, pl.s, v.length, v.id);
        std::vector<int> route;
        if (f < 0.0f || !findRouteV(v, cur, v.s, pl.lane, f, v.heavy, route)) {
            continue;
        }
        v.route = std::move(route);
        v.ri = 0;
        v.destLane = pl.lane;
        v.destS = f;
        v.inLane = false;
        v.parkPlan = 0;
        ++m_steer.moved;
        return true;
    }
    return false;
}

// Restweg der Front bis destS entlang der Route
float Traffic::toDestination(const Vehicle& v) const {
    float d = -v.s;
    for (size_t k = v.ri; k + 1 < v.route.size() && d < 200.0f; ++k) {
        d += m_segs[static_cast<size_t>(v.route[k])].length;
    }
    return d + v.destS;
}

// Einparken entscheiden (vorwärts / rückwärts) und an der richtigen Stelle beginnen
void Traffic::updateParking(Vehicle& v, float dt) {
    if (v.tram || v.inLane || v.settled || !v.man.empty() || v.destLane < 0 || v.route.back() != v.destLane) {
        return;
    }
    const float g = toDestination(v);
    if (g > 34.0f || (v.startLane >= 0 && !v.startInLane && v.traveled < 0.05f)) {
        return;
    }
    if (curbOffset(v.destLane, v.width) <= 0.0f) {
        v.parkPlan = 3;
        return;
    }
    const Seg& D = m_segs[static_cast<size_t>(v.destLane)];
    const float scale = std::pow(vehicleAxles(v.model).wheelbase / 2.8f, 0.85f);
    const float toRear = v.length * 0.5f + vehicleAxles(v.model).rear;
    std::vector<ManPoint> man;
    if (v.parkPlan == 0) {
        for (float X : {12.0f, 10.5f, 9.0f, 8.0f, 7.0f, 6.2f}) {
            if (X * scale <= g + 0.5f && planPullIn(v, guidePose(v, toRear - g + X * scale), false, man)) {
                v.parkPlan = 1;
                v.planDist = X * scale;
                return;
            }
        }
        if (v.lineStops.empty() && !v.siren) {
            for (float X : {6.4f, 5.8f, 5.2f, 7.2f, 8.2f, 4.7f}) {
                if (v.destS + X * scale < D.length - 0.6f && g + X * scale > 1.0f &&
                    planPullIn(v, guidePose(v, toRear - g - X * scale), true, man)) {
                    v.parkPlan = 2;
                    v.planDist = X * scale;
                    return;
                }
            }
        }
        if (v.mission == 0 && v.lineStops.empty() && v.replans < 3 && g > 6.0f && v.ri + 1 == v.route.size()) {
            if (newDestination(v)) {
                steerNote(v, "Platz geht nicht");
                ++v.replans;
                return;
            }
        }
        if (g < 9.0f) {
            // Bus, Einsatzwagen: steht jemand im Weg, auf der Fahrbahn halten statt sich hineinzuzwängen
            for (const Parked& q : m_parked) {
                float rear, front;
                parkedExtent(q, rear, front);
                v.inLane |= q.lane == v.destLane && q.id != v.id && rear < v.destS + 0.5f && front > v.destS - v.length - 10.0f;
            }
            steerNote(v, v.inLane ? "haelt auf der Fahrbahn" : "flach heran");
            v.parkPlan = 3;
        }
        return;
    }
    if (v.parkPlan == 1 && g <= v.planDist) {
        if (planPullIn(v, poseOf(v), false, man)) {
            startMan(v, std::move(man), ManKind::PullIn, 0.0f);
            v.manWait = 0.0f; // rollt weiter
            return;
        }
        v.planDist = g - 0.3f;
        if (v.planDist < 5.0f * scale) {
            v.planDist = 6.0f * scale;
            v.parkPlan = v.lineStops.empty() && !v.siren && v.destS + v.planDist < D.length - 0.6f ? 2 : 3;
            steerNote(v, "vorwaerts misslungen");
        }
        return;
    }
    // Rückwärts: am vorgesehenen Punkt; steht davor schon jemand, auch von etwas weiter hinten
    const bool early = v.stuck > 3.0f && g < 0.0f;
    if (v.parkPlan == 2 && v.stuck > 14.0f && g > -v.planDist + 0.45f && v.mission == 0 && v.lineStops.empty()) {
        if (newDestination(v)) { // kommt nicht weit genug vor: Platz freigeben, nicht alle aufhalten
            steerNote(v, "Rueckwaertsparken aufgegeben");
            return;
        }
    }
    if (v.parkPlan == 2 && (early || g <= -v.planDist + 0.45f) && v.v < 0.15f) {
        for (const Vehicle& w : m_vehicles) { // daneben schert gerade jemand aus: den erst fahren lassen
            if (w.id != v.id && w.manKind == ManKind::PullOut && w.manU > 0.1f && w.route[w.ri] == v.destLane &&
                std::abs(w.s - v.destS) < 16.0f) {
                return;
            }
        }
        if (planPullIn(v, poseOf(v), true, man)) {
            startMan(v, std::move(man), ManKind::PullIn, 0.5f);
            return;
        }
        v.parkTry += dt;
        if (v.parkTry > 2.0f) { // geht von hier nicht: weiter, woanders parken
            v.parkTry = 0.0f;
            steerNote(v, "rueckwaerts misslungen");
            if (!newDestination(v)) {
                v.parkPlan = 3;
                v.destS = std::min(v.s + 1.0f, D.length - 0.3f);
            }
        }
    }
}

} // namespace tt
