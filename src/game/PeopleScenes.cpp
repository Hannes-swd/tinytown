// Kleine Ereignisse mit Leuten: Ausrutschen, Tüte fällt, Begrüßung, Hund reißt sich los,
// Schneeballschlacht, Schneemann bauen, Schlitten-Wettrennen, Weihnachtssänger, Menschentraube vor einem Laden.
// Dazu die Leute bei Einsätzen (Gestürzte liegt bis der Rettungswagen kommt, Dieb rennt weg, Bewohner fliehen
// aus dem brennenden Haus, Nachbar winkt den Rettungswagen heran, Unfallbeteiligte stehen daneben).
// Es gibt keine Anzeige: man entdeckt es beim Zuschauen.

#include "game/People.h"

#include "city/Terrain.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace tt {

namespace {

constexpr float kPi = 3.14159265f;
glm::vec2 dirOf(float heading) { return glm::vec2(std::sin(heading), std::cos(heading)); }
float headingOf(glm::vec2 d) { return std::atan2(d.x, d.y); }
glm::vec2 perp(glm::vec2 d) { return glm::vec2(-d.y, d.x); }
float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
float wrapAngle(float a) {
    while (a > kPi) {
        a -= 2.0f * kPi;
    }
    while (a < -kPi) {
        a += 2.0f * kPi;
    }
    return a;
}

} // namespace

const char* sceneName(SceneKind k) {
    switch (k) {
    case SceneKind::Slip: return "Ausrutschen";
    case SceneKind::DropBag: return "Tuete faellt";
    case SceneKind::Greet: return "Begruessung";
    case SceneKind::DogLoose: return "Hund los";
    case SceneKind::SnowFight: return "Schneeballschlacht";
    case SceneKind::Snowman: return "Schneemann";
    case SceneKind::SledRace: return "Schlittenrennen";
    case SceneKind::Carol: return "Saenger";
    case SceneKind::Crowd: return "Menschentraube";
    case SceneKind::Sledding: return "Rodeln";
    case SceneKind::Count: break;
    }
    return "?";
}

People::Person* People::findPerson(uint32_t id) {
    for (Person& p : m_people) {
        if (p.id == id && !p.gone) {
            return &p;
        }
    }
    return nullptr;
}

bool People::eligible(const Person& p) const {
    return !p.gone && p.stopKey == 0 && p.scene == 0 && p.marker == 0 && p.boardCar == 0 && !p.boarding && !p.riding &&
           (p.activity == Activity::Walk || p.activity == Activity::Idle) && p.lying < 0.01f && p.unseen <= 0.0f &&
           !(p.pathIndex < p.pathCross.size() && p.pathCross[p.pathIndex]);
}

void People::release(Person& p) {
    p.scene = 0;
    p.marker = 0;
    p.run = false;
    p.shock = false;
    p.wave = false;
    p.point = false;
    p.hasTarget = false;
    p.hasLook = false;
    p.group = -1;
    p.comp.loose = false;
    if (p.activity == Activity::Fallen) {
        p.activity = Activity::Idle;
    }
    newErrand(p);
}

void People::goTo(Person& p, glm::vec2 to, float y) {
    startWalk(p, to, y, -1, false);
    p.target = to;
    p.hasTarget = true;
}

bool People::arrived(const Person& p) const {
    return p.hasTarget && p.activity != Activity::Walk && glm::length(p.pos - p.target) < 1.2f;
}

bool People::shortWalk(glm::vec2 a, glm::vec2 b) const {
    const uint32_t na = nearestNode(a, 8.0f);
    const uint32_t nb = nearestNode(b, 8.0f);
    if (na == UINT32_MAX || nb == UINT32_MAX || m_comp[na] != m_comp[nb]) {
        return false;
    }
    const std::vector<uint32_t> path = findPath(na, nb);
    if (path.empty() && na != nb) {
        return false;
    }
    float len = 0.0f;
    for (size_t i = 1; i < path.size(); ++i) {
        len += glm::length(m_nodes[path[i]].p - m_nodes[path[i - 1]].p);
    }
    return len < glm::length(a - b) * 1.4f + 6.0f;
}

int People::spawnFromDoor(glm::vec2 near, float radius, float childChance, bool visibleOk) {
    const uint32_t n = nearestNode(near, 10.0f);
    if (n == UINT32_MAX || m_doors.empty() || m_outfits.empty()) {
        return -1;
    }
    std::vector<uint32_t> cand;
    for (uint32_t di : m_doors) {
        const Place& d = m_places[di];
        if (glm::length(d.p - near) < radius && d.node != UINT32_MAX && m_comp[d.node] == m_comp[n] &&
            (visibleOk || !visible(glm::vec3(d.p.x, d.y + 1.0f, d.p.y), 1.0f)) && shortWalk(d.p, near)) {
            cand.push_back(di);
        }
    }
    if (cand.empty()) {
        return -1;
    }
    const Place& d = m_places[cand[static_cast<size_t>(irand(static_cast<int>(cand.size())))]];
    m_people.push_back(makePerson(d.p, d.y, headingOf(-d.facing), childChance));
    return static_cast<int>(m_people.size()) - 1;
}

glm::vec2 People::throwHand(const Person& p) const { return p.pos + dirOf(p.heading) * (0.3f * p.scale); }

float People::groundAt(glm::vec2 p, float fallback) const {
    return m_terrain ? m_terrain->heightAt(p) : fallback;
}

// Rodelhang suchen: Gelände fällt auf 3..18 m um mindestens 1 m, nicht zu steil, danach ein ebener Auslauf;
// alles abseits von Straßen, Grundstücken und Wasser, Platz für drei Bahnen nebeneinander, unten ein Gehweg.
bool People::findHill(glm::vec2 center, float radius, bool test, glm::vec2& top, glm::vec2& bottom, glm::vec2& runOut,
                      uint32_t& node) const {
    if (!m_terrain || !m_built) {
        return false;
    }
    const Terrain& T = *m_terrain;
    std::mt19937 rng(static_cast<uint32_t>(center.x * 13.0f + center.y * 7.0f) + static_cast<uint32_t>(m_sceneCount[0] * 31));
    std::uniform_real_distribution<float> U01(0.0f, 1.0f);
    auto clear = [&](glm::vec2 q) { return !m_built(q, 1.5f) && T.riverEdgeAt(q) > 1.5f; };
    float best = -1e9f;
    const int tries = test ? 400 : 160;
    for (int i = 0; i < tries; ++i) {
        const float a = U01(rng) * 6.2832f;
        const float r = std::sqrt(U01(rng)) * radius;
        const glm::vec2 p = center + glm::vec2(std::cos(a), std::sin(a)) * r;
        const glm::vec2 g((T.heightAt(p + glm::vec2(0.8f, 0.0f)) - T.heightAt(p - glm::vec2(0.8f, 0.0f))) / 1.6f,
                          (T.heightAt(p + glm::vec2(0.0f, 0.8f)) - T.heightAt(p - glm::vec2(0.0f, 0.8f))) / 1.6f);
        if (glm::length(g) < 0.22f || !clear(p)) {
            continue;
        }
        const glm::vec2 d = -glm::normalize(g); // bergab
        const glm::vec2 side(-d.y, d.x);
        bool ok = true;
        float steep = 0.0f;
        // hinauf bzw. hinunter, auch über schmale Terrassen (Geländestufen) hinweg, bis es 4 m eben bleibt
        auto march = [&](glm::vec2 from, float sign, int maxSteps) {
            glm::vec2 cur = from;
            glm::vec2 last = from;
            int flat = 0;
            for (int k = 0; k < maxSteps; ++k) {
                const glm::vec2 q = cur + d * (0.5f * sign);
                const float dh = (T.heightAt(cur) - T.heightAt(q)) * sign; // + = in Fahrtrichtung bergab
                if (!clear(q)) {
                    if (flat == 0) {
                        ok = false;
                    }
                    break;
                }
                cur = q;
                if (dh > 0.03f) {
                    steep = std::max(steep, dh / 0.5f);
                    last = cur;
                    flat = 0;
                } else if (dh < -0.05f || ++flat > 8) {
                    break; // geht wieder bergauf bzw. bleibt eben
                }
            }
            return last;
        };
        const glm::vec2 t = march(p, -1.0f, 40);
        const glm::vec2 b = ok ? march(p, 1.0f, 50) : p;
        const float drop = T.heightAt(t) - T.heightAt(b);
        const float len = glm::length(b - t);
        if (!ok || drop < 1.0f || len < 1.5f || len > 24.0f || steep > 1.9f) {
            continue;
        }
        // Auslauf: mindestens 3 m eben und frei
        glm::vec2 o = b;
        for (int k = 0; k < 10; ++k) {
            const glm::vec2 q = o + d * 0.5f;
            if (!clear(q) || std::abs(T.heightAt(q) - T.heightAt(o)) > 0.12f) {
                break;
            }
            o = q;
        }
        if (glm::length(o - b) < 3.0f) {
            continue;
        }
        // Bahnen links und rechts auch frei und abschüssig
        for (float off : {-1.8f, 1.8f}) {
            for (float u = 0.0f; u <= 1.0f && ok; u += 0.1f) {
                ok = clear(t + (o - t) * u + side * off);
            }
            ok = ok && T.heightAt(t + side * off) - T.heightAt(b + side * off) > 0.6f;
        }
        if (!ok) {
            continue;
        }
        // Zugang vom Gehweg: gerader Weg ohne Grundstück/Straße (die ersten Meter liegen am Gehweg)
        const uint32_t n = nearestNode(o, 22.0f);
        if (n == UINT32_MAX || m_nodes[n].crossing) {
            continue;
        }
        const glm::vec2 np = m_nodes[n].p;
        const float al = glm::length(b - np);
        for (float u = 0.0f; u <= al && ok; u += 0.6f) {
            const glm::vec2 q = np + (b - np) * (u / std::max(al, 1e-3f));
            if (u > 2.5f && (m_built(q, 0.3f) || T.riverEdgeAt(q) < 0.5f)) {
                ok = false;
            }
        }
        if (!ok) {
            continue;
        }
        const float score = drop * 2.0f + std::min(len, 10.0f) * 0.3f - glm::length(p - center) * (test ? 0.3f : 0.04f) - al * 0.08f;
        if (score > best) {
            best = score;
            top = t;
            bottom = b;
            runOut = o;
            node = n;
        }
    }
    return best > -1e8f;
}

// ---------------------------------------------------------------------------
// Ereignis starten
// ---------------------------------------------------------------------------
bool People::startScene(SceneKind kind, bool test) {
    const glm::vec2 center(m_target.x, m_target.z);
    const float range = test ? 30.0f : 70.0f;
    const float spotR = test ? 22.0f : 50.0f;
    std::vector<size_t> cand;
    for (size_t i = 0; i < m_people.size(); ++i) {
        if (eligible(m_people[i]) && glm::length(m_people[i].pos - center) < range) {
            cand.push_back(i);
        }
    }
    auto pick = [&](auto pred) -> int {
        std::vector<size_t> ok;
        for (size_t i : cand) {
            if (pred(m_people[i])) {
                ok.push_back(i);
            }
        }
        if (ok.empty()) {
            return -1;
        }
        if (test) { // Test: die Person nahe der Bildmitte
            std::sort(ok.begin(), ok.end(), [&](size_t a, size_t b) {
                return glm::length(m_people[a].pos - center) < glm::length(m_people[b].pos - center);
            });
            return static_cast<int>(ok[0]);
        }
        return static_cast<int>(ok[static_cast<size_t>(irand(static_cast<int>(ok.size())))]);
    };
    // Helfer/Mitspieler in der Nähe (ohne die schon gewählten)
    auto nearby = [&](glm::vec2 at, float r, int count, auto pred, const std::vector<uint32_t>& skip) {
        std::vector<std::pair<float, size_t>> ok;
        for (size_t i : cand) {
            const Person& o = m_people[i];
            if (std::find(skip.begin(), skip.end(), o.id) != skip.end() || !pred(o)) {
                continue;
            }
            const float d = glm::length(o.pos - at);
            if (d < r) {
                ok.push_back({d, i});
            }
        }
        std::sort(ok.begin(), ok.end());
        std::vector<size_t> out;
        for (size_t k = 0; k < ok.size() && static_cast<int>(out.size()) < count; ++k) {
            out.push_back(ok[k].second);
        }
        return out;
    };
    // sichtbarer Gehweg-Punkt nahe der Bildmitte (mit Richtung des Gehwegs)
    auto spotNode = [&](float r, uint32_t& node, glm::vec2& dir) {
        for (int tries = 0; tries < (test ? 400 : 40) && !m_nodes.empty(); ++tries) {
            const uint32_t n = static_cast<uint32_t>(irand(static_cast<int>(m_nodes.size())));
            if (test && glm::length(m_nodes[n].p - center) > 8.0f) {
                continue;
            }
            const WalkNode& w = m_nodes[n];
            if (w.crossing || w.next.empty() || glm::length(w.p - center) > r ||
                !visible(glm::vec3(w.p.x, w.y + 1.0f, w.p.y), 1.0f)) {
                continue;
            }
            const glm::vec2 d = m_nodes[w.next[0]].p - w.p;
            if (glm::length(d) < 0.3f) {
                continue;
            }
            node = n;
            dir = glm::normalize(d);
            return true;
        }
        return false;
    };
    auto spotPlace = [&](const std::vector<uint32_t>& list, float r) -> int {
        if (test) { // Test: der Platz nahe der Bildmitte
            int best = -1;
            float bd = r;
            for (uint32_t i : list) {
                const float d = glm::length(m_places[i].p - center);
                if (d < bd) {
                    bd = d;
                    best = static_cast<int>(i);
                }
            }
            return best;
        }
        for (int tries = 0; tries < 30 && !list.empty(); ++tries) {
            const uint32_t i = list[static_cast<size_t>(irand(static_cast<int>(list.size())))];
            const Place& pl = m_places[i];
            if (glm::length(pl.p - center) < r && visible(glm::vec3(pl.p.x, pl.y + 1.0f, pl.p.y), 1.0f)) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };

    Scene s;
    s.id = m_nextScene++;
    s.kind = kind;
    auto join = [&](Person& p, int team = 0) {
        p.scene = s.id;
        p.group = -1;
        s.members.push_back(p.id);
        s.team.push_back(team);
        s.until.push_back(1e9f);
    };
    // Mitspieler sammeln: erst Leute in der Nähe, sonst aus Haustüren (Kinder bzw. Erwachsene)
    auto gather = [&](glm::vec2 at, int want, bool kids) {
        std::vector<int> idx;
        std::vector<uint32_t> none;
        for (size_t i : nearby(at, 35.0f, want, [&](const Person& o) { return o.child == kids && o.companion == 0 && shortWalk(o.pos, at); }, none)) {
            idx.push_back(static_cast<int>(i));
        }
        std::vector<uint32_t> ids;
        for (int i : idx) {
            ids.push_back(m_people[static_cast<size_t>(i)].id);
        }
        for (int k = static_cast<int>(ids.size()); k < want; ++k) {
            const int i = spawnFromDoor(at, 45.0f, kids ? 1.0f : 0.0f, true);
            if (i < 0) {
                break;
            }
            ids.push_back(m_people[static_cast<size_t>(i)].id);
        }
        return ids;
    };

    switch (kind) {
    case SceneKind::Slip: {
        const int i = pick([](const Person& p) { return !p.child && p.activity == Activity::Walk && p.curSpeed > 0.5f && p.companion == 0; });
        if (i < 0) {
            return false;
        }
        Person& p = m_people[static_cast<size_t>(i)];
        join(p);
        p.activity = Activity::Fallen;
        p.timer = 1e6f;
        p.curSpeed = 0.0f;
        p.path.clear();
        const glm::vec2 side = perp(dirOf(p.heading));
        const glm::vec2 at = p.pos;
        const float y = p.y;
        const uint32_t pid = p.id;
        const std::vector<uint32_t> skip{pid};
        const auto helpers = nearby(at, 18.0f, 1 + irand(2), [&](const Person& o) { return !o.child && shortWalk(o.pos, at); }, skip);
        for (size_t k = 0; k < helpers.size(); ++k) {
            Person& h = m_people[helpers[k]];
            join(h, 1);
            goTo(h, at + side * (k == 0 ? 0.8f : -0.8f) - dirOf(m_people[static_cast<size_t>(i)].heading) * 0.6f, y);
        }
        s.dur = helpers.empty() ? rnd(4.0f, 6.0f) : rnd(9.0f, 13.0f);
        s.at = at;
        break;
    }
    case SceneKind::DropBag: {
        const int i = pick([](const Person& p) { return p.carry && p.activity == Activity::Walk && p.companion == 0; });
        if (i < 0) {
            return false;
        }
        Person& p = m_people[static_cast<size_t>(i)];
        join(p);
        p.activity = Activity::Kneel;
        p.kneelMode = 0;
        p.timer = 1e6f;
        p.path.clear();
        s.at = p.pos;
        s.dir = dirOf(p.heading);
        s.dur = rnd(3.5f, 5.5f);
        if (rnd(0.0f, 1.0f) < 0.6f) {
            const std::vector<uint32_t> skip{p.id};
            const glm::vec2 at = p.pos + dirOf(p.heading) * 0.85f;
            const float y = p.y;
            const auto helpers = nearby(at, 12.0f, 1, [&](const Person& o) { return !o.child && shortWalk(o.pos, at); }, skip);
            for (size_t k : helpers) {
                join(m_people[k], 1);
                goTo(m_people[k], at, y);
                s.dur += 4.0f;
            }
        }
        break;
    }
    case SceneKind::Greet: {
        const int a = pick([](const Person& p) { return !p.child && p.companion == 0; });
        if (a < 0) {
            return false;
        }
        const glm::vec2 pa = m_people[static_cast<size_t>(a)].pos;
        const std::vector<uint32_t> skip{m_people[static_cast<size_t>(a)].id};
        std::vector<size_t> bs;
        for (size_t i : nearby(pa, 25.0f, 6, [&](const Person& o) { return !o.child && o.companion == 0 && shortWalk(o.pos, pa); }, skip)) {
            if (glm::length(m_people[i].pos - pa) > 4.0f) {
                bs.push_back(i);
            }
        }
        if (bs.empty()) {
            return false;
        }
        Person& A = m_people[static_cast<size_t>(a)];
        Person& B = m_people[bs[0]];
        const uint32_t n = nearestNode((A.pos + B.pos) * 0.5f, 10.0f);
        if (n == UINT32_MAX) {
            return false;
        }
        const glm::vec2 m = m_nodes[n].p;
        glm::vec2 d = B.pos - A.pos;
        d = glm::length(d) > 1e-3f ? glm::normalize(d) : glm::vec2(1.0f, 0.0f);
        join(A);
        join(B);
        goTo(A, m - d * 0.3f, m_nodes[n].y);
        goTo(B, m + d * 0.3f, m_nodes[n].y);
        s.at = m;
        s.dur = 30.0f;
        break;
    }
    case SceneKind::DogLoose: {
        const int i = pick([&](const Person& p) {
            if (p.companion != 1 || p.activity != Activity::Walk) {
                return false;
            }
            float len = 0.0f;
            glm::vec2 c = p.pos;
            for (size_t k = p.pathIndex; k < p.path.size(); ++k) {
                len += glm::length(p.path[k] - c);
                c = p.path[k];
            }
            return len > 22.0f;
        });
        if (i < 0) {
            return false;
        }
        Person& p = m_people[static_cast<size_t>(i)];
        join(p);
        p.comp.loose = true;
        p.comp.runTo = pointAhead(p, rnd(15.0f, 20.0f));
        p.run = true;
        s.dur = 30.0f;
        break;
    }
    case SceneKind::SnowFight: {
        uint32_t n = 0;
        glm::vec2 dir;
        if (!spotNode(spotR, n, dir)) {
            return false;
        }
        const glm::vec2 at = m_nodes[n].p;
        const std::vector<uint32_t> kids = gather(at, 4 + irand(3), true);
        if (kids.size() < 3) {
            for (uint32_t id : kids) {
                if (Person* k = findPerson(id)) {
                    k->scene = 0;
                }
            }
            return false;
        }
        for (size_t k = 0; k < kids.size(); ++k) {
            Person* p = findPerson(kids[k]);
            if (!p) {
                continue;
            }
            const int team = static_cast<int>(k % 2);
            join(*p, team);
            const float along = (3.0f + static_cast<float>(k / 2) * 1.0f) * (team == 0 ? -1.0f : 1.0f);
            const glm::vec2 to = at + dir * along + perp(dir) * rnd(-0.4f, 0.4f);
            goTo(*p, to, m_nodes[n].y);
        }
        s.at = at;
        s.dir = dir;
        s.dur = rnd(35.0f, 50.0f);
        break;
    }
    case SceneKind::Snowman: {
        if (m_snowmen.size() >= 12 || m_snowmanMesh.mesh < 0) {
            return false;
        }
        const int pi = spotPlace(m_doors, spotR);
        if (pi < 0) {
            return false;
        }
        const Place& pl = m_places[static_cast<size_t>(pi)];
        const glm::vec2 t(pl.facing.y, -pl.facing.x);
        const glm::vec2 spot = pl.p + t * 2.0f + pl.facing * 0.4f;
        const std::vector<uint32_t> kids = gather(spot, 2 + irand(2), true);
        if (kids.empty()) {
            return false;
        }
        Snowman sm;
        sm.pos = spot;
        sm.y = pl.y;
        sm.heading = headingOf(-pl.facing);
        sm.grow = 0.08f;
        sm.scale = rnd(0.72f, 0.92f);
        m_snowmen.push_back(sm);
        s.snowman = static_cast<int>(m_snowmen.size()) - 1;
        for (size_t k = 0; k < kids.size(); ++k) {
            Person* p = findPerson(kids[k]);
            if (!p) {
                continue;
            }
            join(*p);
            const float a = headingOf(-pl.facing) + (static_cast<float>(k) - 0.5f * static_cast<float>(kids.size() - 1)) * 1.3f;
            goTo(*p, spot + dirOf(a) * 0.8f, pl.y);
        }
        s.at = spot;
        s.y = pl.y;
        s.dur = rnd(28.0f, 40.0f);
        break;
    }
    case SceneKind::SledRace: {
        if (m_sled.mesh < 0) {
            return false;
        }
        uint32_t n = 0;
        glm::vec2 dir;
        if (!spotNode(spotR, n, dir)) {
            return false;
        }
        // Ziel: ein Gehweg-Punkt 30..50 m entfernt im selben Netzteil
        int goal = -1;
        for (int tries = 0; tries < 60; ++tries) {
            const uint32_t g = static_cast<uint32_t>(irand(static_cast<int>(m_nodes.size())));
            const float d = glm::length(m_nodes[g].p - m_nodes[n].p);
            if (!m_nodes[g].crossing && m_comp[g] == m_comp[n] && d > 28.0f && d < 50.0f) {
                goal = static_cast<int>(g);
                break;
            }
        }
        if (goal < 0) {
            return false;
        }
        const std::vector<uint32_t> kids = gather(m_nodes[n].p, 2, true);
        if (kids.size() < 2) {
            return false;
        }
        for (size_t k = 0; k < kids.size(); ++k) {
            Person* p = findPerson(kids[k]);
            if (!p) {
                continue;
            }
            join(*p);
            p->companion = 2;
            p->carry = false;
            p->comp = Person::Companion{};
            p->comp.pos = p->pos - dirOf(p->heading) * 1.5f;
            p->comp.y = p->y;
            p->comp.heading = p->heading;
            p->comp.scale = 0.85f;
            p->comp.palette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(irand(static_cast<int>(m_palettes.size())))];
            p->run = true;
            const WalkNode& g = m_nodes[static_cast<size_t>(goal)];
            goTo(*p, g.p + perp(dir) * (k == 0 ? 0.5f : -0.5f), g.y);
        }
        s.dur = 40.0f;
        break;
    }
    case SceneKind::Sledding: {
        if (m_sled.mesh < 0) {
            return false;
        }
        glm::vec2 top, bottom, runOut;
        uint32_t n = 0;
        if (!findHill(center, test ? 45.0f : 70.0f, test, top, bottom, runOut, n)) {
            if (test) {
                std::fprintf(stderr, "[Leute] Rodeln: kein Hang gefunden\n");
            }
            return false;
        }
        if (!test && !visible(glm::vec3(bottom.x, groundAt(bottom, 0.0f) + 1.0f, bottom.y), 2.0f)) {
            return false;
        }
        const std::vector<uint32_t> kids = gather(m_nodes[n].p, 2 + irand(2), true);
        if (kids.size() < 2) {
            return false;
        }
        s.top = top;
        s.at = bottom;
        s.runOut = runOut;
        s.dir = glm::normalize(runOut - top);
        s.access = m_nodes[n].p;
        s.accessY = m_nodes[n].y;
        s.y = groundAt(bottom, m_nodes[n].y);
        for (size_t k = 0; k < kids.size(); ++k) {
            Person* p = findPerson(kids[k]);
            if (!p) {
                continue;
            }
            join(*p);
            s.runs.push_back(0);
            s.maxRuns.push_back(2 + irand(3));
            p->companion = 2;
            p->carry = false;
            p->comp = Person::Companion{};
            p->comp.pos = p->pos - dirOf(p->heading) * 1.5f;
            p->comp.y = p->y;
            p->comp.heading = p->heading;
            p->comp.scale = 0.85f;
            p->comp.palette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(irand(static_cast<int>(m_palettes.size())))];
            goTo(*p, s.access, s.accessY);
        }
        s.dur = 260.0f;
        std::fprintf(stderr, "[Leute] Rodelhang oben %.1f,%.1f unten %.1f,%.1f Gefaelle %.1f m, %zu Kinder\n", top.x, top.y,
                     bottom.x, bottom.y, groundAt(top, 0.0f) - groundAt(bottom, 0.0f), s.members.size());
        break;
    }
    case SceneKind::Carol:
    case SceneKind::Crowd: {
        int pi = spotPlace(m_shops, spotR + 10.0f);
        if (pi < 0 && kind == SceneKind::Carol) {
            pi = spotPlace(m_doors, spotR);
        }
        if (pi < 0) {
            return false;
        }
        const Place& pl = m_places[static_cast<size_t>(pi)];
        const glm::vec2 t(pl.facing.y, -pl.facing.x);
        const int want = kind == SceneKind::Carol ? 3 + irand(2) : 5 + irand(4);
        const std::vector<uint32_t> ids = gather(pl.p, want, false);
        if (static_cast<int>(ids.size()) < (kind == SceneKind::Carol ? 3 : 4)) {
            return false;
        }
        for (size_t k = 0; k < ids.size(); ++k) {
            Person* p = findPerson(ids[k]);
            if (!p) {
                continue;
            }
            join(*p);
            glm::vec2 to;
            if (kind == SceneKind::Carol) { // Halbkreis, Rücken zur Fassade
                const float x = static_cast<float>(k) - 0.5f * static_cast<float>(ids.size() - 1);
                to = pl.p + pl.facing * (0.5f - 0.18f * x * x) + t * (x * 0.75f);
            } else { // Traube vor dem Schaufenster
                const float x = static_cast<float>(k % 4) - 1.5f;
                to = pl.p + t * (x * 0.7f + rnd(-0.15f, 0.15f)) - pl.facing * (static_cast<float>(k / 4) * 0.75f + rnd(0.0f, 0.2f));
            }
            goTo(*p, to, pl.y);
        }
        s.place = pi;
        s.at = pl.p;
        s.y = pl.y;
        s.dir = pl.facing;
        s.dur = kind == SceneKind::Carol ? rnd(60.0f, 90.0f) : rnd(30.0f, 50.0f);
        break;
    }
    case SceneKind::Count:
        return false;
    }
    if (s.members.empty()) {
        return false;
    }
    ++m_sceneCount[static_cast<int>(kind)];
    if (test) {
        std::fprintf(stderr, "[Leute] Ereignis %s bei (%.1f %.1f), %zu Leute\n", sceneName(kind), s.at.x, s.at.y, s.members.size());
    }
    m_scenes.push_back(std::move(s));
    return true;
}

// ---------------------------------------------------------------------------
// Ereignis fortführen (false = vorbei, alle werden freigegeben)
// ---------------------------------------------------------------------------
bool People::sceneStep(Scene& s, float dt) {
    s.t += dt;
    std::vector<Person*> m(s.members.size(), nullptr);
    for (size_t k = 0; k < s.members.size(); ++k) {
        m[k] = findPerson(s.members[k]);
    }
    Person* main = m.empty() ? nullptr : m[0];
    auto face = [](Person& p, glm::vec2 at) {
        const glm::vec2 d = at - p.pos;
        if (glm::length(d) > 0.05f) {
            p.heading = headingOf(d);
        }
    };
    if (m_sceneTest >= 0 && std::fmod(s.t, 5.0f) < dt) { // Test: Stand der Beteiligten
        std::string line;
        for (size_t k = 0; k < m.size(); ++k) {
            char b[200];
            if (m[k]) {
                std::snprintf(b, sizeof(b), " [%s %.1fm%s @%.1f,%.1f ->%.1f,%.1f path %zu/%zu end %.1f,%.1f]", activityName(m[k]->activity),
                              glm::length(m[k]->pos - m[k]->target), m[k]->hasTarget ? "" : " frei", m[k]->pos.x, m[k]->pos.y,
                              m[k]->target.x, m[k]->target.y, m[k]->pathIndex, m[k]->path.size(),
                              m[k]->path.empty() ? 0.0f : m[k]->path.back().x, m[k]->path.empty() ? 0.0f : m[k]->path.back().y);
            } else {
                std::snprintf(b, sizeof(b), " [weg]");
            }
            line += b;
        }
        std::fprintf(stderr, "[Leute] %s t=%.0f Stufe %d:%s%s\n", sceneName(s.kind), s.t, s.stage, line.c_str(),
                     s.snowman >= 0 && s.snowman < static_cast<int>(m_snowmen.size())
                         ? (" Schneemann " + std::to_string(m_snowmen[static_cast<size_t>(s.snowman)].grow)).c_str()
                         : "");
    }
    const float timeout = s.dur + 30.0f;
    if (s.t > timeout) {
        return false;
    }
    switch (s.kind) {
    case SceneKind::Slip: {
        if (!main) {
            return false;
        }
        for (size_t k = 1; k < m.size(); ++k) {
            if (m[k] && arrived(*m[k]) && m[k]->activity != Activity::Kneel && s.stage == 0) {
                m[k]->activity = Activity::Kneel;
                m[k]->kneelMode = 1;
                m[k]->timer = 1e6f;
                face(*m[k], main->pos - dirOf(main->heading) * 0.8f);
            }
        }
        if (s.stage == 0 && s.t > s.dur) {
            s.stage = 1; // aufstehen (Liegen klingt in stepPerson ab)
            main->activity = Activity::Idle;
            main->timer = 1e6f;
            for (size_t k = 1; k < m.size(); ++k) {
                if (m[k] && m[k]->activity == Activity::Kneel) {
                    m[k]->activity = Activity::Idle;
                    m[k]->timer = 1e6f;
                }
            }
        }
        if (s.stage == 1 && main->lying < 0.02f) {
            return s.t < s.dur + 3.5f;
        }
        return true;
    }
    case SceneKind::DropBag: {
        if (!main) {
            return false;
        }
        for (size_t k = 1; k < m.size(); ++k) {
            if (m[k] && arrived(*m[k]) && m[k]->activity != Activity::Kneel) {
                m[k]->activity = Activity::Kneel;
                m[k]->kneelMode = 0;
                m[k]->timer = 1e6f;
                face(*m[k], main->pos);
            }
        }
        return s.t < s.dur;
    }
    case SceneKind::Greet: {
        if (m.size() < 2 || !m[0] || !m[1]) {
            return false;
        }
        Person& a = *m[0];
        Person& b = *m[1];
        if (s.stage == 0) {
            if (glm::length(a.pos - b.pos) < 1.0f || (arrived(a) && arrived(b))) {
                s.stage = 1;
                s.dur = s.t;
                for (Person* p : {&a, &b}) {
                    p->activity = Activity::Hug;
                    p->timer = 1e6f;
                    p->path.clear();
                    p->curSpeed = 0.0f;
                }
                // dicht voreinander
                const glm::vec2 mid = (a.pos + b.pos) * 0.5f;
                glm::vec2 d = b.pos - a.pos;
                d = glm::length(d) > 1e-3f ? glm::normalize(d) : dirOf(a.heading);
                a.pos = mid - d * 0.22f;
                b.pos = mid + d * 0.22f;
                face(a, b.pos);
                face(b, a.pos);
            } else if (s.t > 25.0f) {
                return false;
            }
        } else if (s.stage == 1 && s.t > s.dur + 2.6f) {
            s.stage = 2;
            const int g = m_nextGroup++;
            for (Person* p : {&a, &b}) {
                p->activity = Activity::Chat;
                p->group = g;
                p->timer = 1e6f;
            }
            // einen Schritt zurück
            glm::vec2 d = glm::normalize(b.pos - a.pos + glm::vec2(1e-4f, 0.0f));
            a.pos -= d * 0.3f;
            b.pos += d * 0.3f;
            a.lookAt = glm::vec3(b.pos.x, b.y + 1.6f * b.scale, b.pos.y);
            b.lookAt = glm::vec3(a.pos.x, a.y + 1.6f * a.scale, a.pos.y);
            a.hasLook = b.hasLook = true;
            s.dur = s.t + rnd(6.0f, 12.0f);
        } else if (s.stage == 2 && s.t > s.dur) {
            return false;
        }
        return true;
    }
    case SceneKind::DogLoose: {
        if (!main || main->companion != 1) {
            return false;
        }
        const glm::vec2 collar = main->comp.pos + dirOf(main->comp.heading) * (m_dog.start.z * main->comp.scale);
        if (glm::length(collar - main->pos) < 1.4f && s.t > 2.0f) {
            main->comp.loose = false;
            main->run = false;
            return false;
        }
        if (main->activity != Activity::Walk && glm::length(collar - main->pos) > 1.4f) {
            goTo(*main, collar, main->y); // Weg zu Ende: direkt zum Hund
        }
        if (s.t > 25.0f) {
            main->comp.loose = false;
            return false;
        }
        return true;
    }
    case SceneKind::SnowFight: {
        int playing = 0;
        for (size_t k = 0; k < m.size(); ++k) {
            Person* p = m[k];
            if (!p) {
                continue;
            }
            if (p->activity != Activity::Snowball && arrived(*p)) {
                p->activity = Activity::Snowball;
                p->timer = 1e6f;
                p->gesture = rnd(0.0f, 4.0f);
            }
            if (p->activity == Activity::Snowball) {
                ++playing;
                // zur anderen Mannschaft schauen
                const glm::vec2 other = s.at + s.dir * (s.team[k] == 0 ? 3.5f : -3.5f);
                const glm::vec2 d = other - p->pos;
                const float want = headingOf(d);
                float dh = want - p->heading;
                while (dh > kPi) dh -= 2.0f * kPi;
                while (dh < -kPi) dh += 2.0f * kPi;
                p->heading += std::clamp(dh, -3.0f * dt, 3.0f * dt);
            }
        }
        // Würfe: Ziel ist ein Kind der anderen Mannschaft
        for (uint32_t id : m_throws) {
            auto it = std::find(s.members.begin(), s.members.end(), id);
            if (it == s.members.end()) {
                continue;
            }
            const size_t k = static_cast<size_t>(it - s.members.begin());
            Person* p = m[k];
            if (!p) {
                continue;
            }
            std::vector<Person*> targets;
            for (size_t j = 0; j < m.size(); ++j) {
                if (m[j] && s.team[j] != s.team[k] && m[j]->activity == Activity::Snowball) {
                    targets.push_back(m[j]);
                }
            }
            if (targets.empty()) {
                continue;
            }
            const Person& to = *targets[static_cast<size_t>(irand(static_cast<int>(targets.size())))];
            const glm::vec2 h = throwHand(*p);
            const glm::vec3 from(h.x, p->y + 1.35f * p->scale, h.y);
            const glm::vec3 aim(to.pos.x + rnd(-0.4f, 0.4f), to.y + 0.9f * to.scale, to.pos.y + rnd(-0.4f, 0.4f));
            const float T = glm::length(aim - from) / 9.0f + 0.15f;
            Snowball b;
            b.p = from;
            b.v = (aim - from) / T + glm::vec3(0.0f, 0.5f * 9.8f * T, 0.0f);
            b.life = T + 0.05f;
            m_snowballs.push_back(b);
        }
        return s.t < s.dur && (playing > 0 || s.t < 25.0f);
    }
    case SceneKind::Snowman: {
        if (s.snowman < 0 || s.snowman >= static_cast<int>(m_snowmen.size())) {
            return false;
        }
        Snowman& sm = m_snowmen[static_cast<size_t>(s.snowman)];
        int building = 0;
        for (Person* p : m) {
            if (!p) {
                continue;
            }
            if (s.stage == 0 && p->activity != Activity::Kneel && arrived(*p)) {
                p->activity = Activity::Kneel;
                p->kneelMode = 2;
                p->timer = 1e6f;
                face(*p, sm.pos);
            }
            building += p->activity == Activity::Kneel ? 1 : 0;
        }
        if (s.stage == 0) {
            sm.grow = std::min(1.0f, sm.grow + dt * static_cast<float>(std::min(building, 2)) * 0.6f / s.dur);
            if (sm.grow >= 1.0f) {
                s.stage = 1;
                s.dur = s.t + 5.0f;
                for (Person* p : m) {
                    if (p) { // stolz anschauen
                        p->activity = Activity::Watch;
                        p->timer = 1e6f;
                        p->lookAt = glm::vec3(sm.pos.x, sm.y + 1.2f * sm.scale, sm.pos.y);
                        p->hasLook = true;
                        p->point = (p->seed & 1u) != 0u;
                    }
                }
            } else if (s.t > 25.0f && building == 0) {
                return false; // niemand ist angekommen: halb fertiger Schneemann bleibt
            }
            return true;
        }
        return s.t < s.dur;
    }
    case SceneKind::SledRace: {
        int done = 0;
        int alive = 0;
        for (Person* p : m) {
            if (!p) {
                continue;
            }
            ++alive;
            done += p->activity != Activity::Walk ? 1 : 0;
        }
        return alive > 0 && done < alive;
    }
    case SceneKind::Sledding: {
        // je Kind: 0 zum Gehweg-Punkt, 1 querfeldein zum Hangfuß, 2 Schlitten hochziehen, 3 oben umdrehen und
        // hinsetzen, 4 hinunterfahren, 5 aufstehen, 6 zurück zum Gehweg, 7 fertig
        const glm::vec2 side(-s.dir.y, s.dir.x);
        const bool late = s.t > s.dur;
        int active = 0;
        for (size_t k = 0; k < m.size(); ++k) {
            Person* p = m[k];
            if (!p || p->scene != s.id) {
                continue;
            }
            int& st = s.team[k];
            const float off = (static_cast<float>(k) - 0.5f * static_cast<float>(m.size() - 1)) * 1.7f;
            const glm::vec2 lTop = s.top + side * off;
            const glm::vec2 lBot = s.at + side * off;
            auto walkTo = [&](glm::vec2 to, float speed) { // querfeldein, Höhe vom Gelände
                const glm::vec2 d = to - p->pos;
                const float l = glm::length(d);
                p->activity = Activity::Sled;
                p->path.clear();
                if (l > 0.05f) {
                    const float stepLen = std::min(l, speed * dt);
                    p->pos += d / l * stepLen;
                    const float dh = wrapAngle(headingOf(d) - p->heading);
                    p->heading = wrapAngle(p->heading + std::clamp(dh, -4.0f * dt, 4.0f * dt));
                    p->curSpeed = speed;
                } else {
                    p->curSpeed = 0.0f;
                }
                const float fromAccess = glm::length(p->pos - s.access);
                p->y = glm::mix(s.accessY, groundAt(p->pos, p->y), smooth01(fromAccess / 2.5f));
                return l < 0.25f;
            };
            if (late && st >= 1 && st <= 3) {
                st = 6;
            }
            switch (st) {
            case 0:
                if (arrived(*p) || (p->activity != Activity::Walk && glm::length(p->pos - s.access) < 2.0f)) {
                    p->hasTarget = false;
                    st = 1;
                }
                break;
            case 1:
                if (walkTo(lBot, 1.1f)) {
                    st = 2;
                }
                break;
            case 2:
                if (walkTo(lTop, 0.75f)) { // bergauf langsamer
                    st = 3;
                    s.until[k] = s.t + rnd(0.8f, 1.8f);
                }
                break;
            case 3: { // oben: umdrehen, Schlitten vor sich legen, hinsetzen
                p->curSpeed = 0.0f;
                const float want = headingOf(s.dir);
                const float dh = wrapAngle(want - p->heading);
                p->heading = wrapAngle(p->heading + std::clamp(dh, -3.0f * dt, 3.0f * dt));
                if (s.t > s.until[k] && std::abs(dh) < 0.15f) {
                    p->heading = want;
                    p->riding = true;
                    p->sledV = 0.0f;
                    p->comp.heading = want;
                    p->comp.pos = p->pos + s.dir * (0.1f * p->comp.scale);
                    st = 4;
                }
                break;
            }
            case 4: { // hinunter: Hangabtrieb minus Reibung, im Auslauf bremsen
                const glm::vec2 c0 = p->comp.pos;
                const float h0 = groundAt(c0, p->y);
                const float h1 = groundAt(c0 + s.dir * 0.6f, h0);
                const float slope = (h0 - h1) / 0.6f; // + = bergab
                const float sinA = slope / std::sqrt(1.0f + slope * slope);
                const float cosA = 1.0f / std::sqrt(1.0f + slope * slope);
                float a = 9.8f * (sinA - 0.09f * cosA) - 0.04f * p->sledV * p->sledV;
                if (slope < 0.05f && glm::dot(c0 - s.at, s.dir) > 0.0f) {
                    a -= 1.2f; // im Auslauf mit den Füßen bremsen
                }
                p->sledV = std::clamp(p->sledV + a * dt, 0.0f, 7.5f);
                glm::vec2 next = c0 + s.dir * (p->sledV * dt);
                const bool stop = glm::dot(next - s.runOut, s.dir) > 0.0f || m_built(next, 0.6f);
                if (stop) {
                    next = c0;
                    p->sledV = 0.0f;
                }
                p->comp.pos = next;
                p->comp.y = groundAt(next, h0);
                p->comp.pitch = std::clamp(std::atan(slope), -0.6f, 0.6f);
                p->pos = next - s.dir * (0.1f * p->comp.scale);
                p->y = p->comp.y + 0.205f * p->comp.scale;
                p->pitch = p->comp.pitch;
                p->curSpeed = 0.0f;
                const bool pastSlope = glm::dot(next - s.at, s.dir) > -0.5f;
                if (stop || (pastSlope && p->sledV < 0.05f)) {
                    st = 5;
                    s.until[k] = s.t + rnd(0.8f, 1.5f);
                }
                break;
            }
            case 5: // aufstehen, Schnur nehmen
                p->riding = false;
                p->pitch = 0.0f;
                p->comp.pitch = 0.0f;
                p->pos = p->comp.pos + side * (0.45f * (off >= 0.0f ? 1.0f : -1.0f)) + s.dir * 0.3f;
                p->y = groundAt(p->pos, p->y);
                p->curSpeed = 0.0f;
                if (s.t > s.until[k]) {
                    ++s.runs[k];
                    st = (s.runs[k] >= s.maxRuns[k] || late) ? 6 : 2;
                }
                break;
            case 6:
                p->riding = false;
                p->pitch = 0.0f;
                if (walkTo(s.access, 1.1f)) {
                    p->activity = Activity::Idle;
                    p->timer = 0.5f;
                    p->y = s.accessY;
                    st = 7;
                    release(*p);
                    continue;
                }
                break;
            default:
                break;
            }
            ++active;
        }
        return active > 0;
    }
    case SceneKind::Carol:
    case SceneKind::Crowd: {
        if (s.place < 0 || s.place >= static_cast<int>(m_places.size())) {
            return false;
        }
        const Place& pl = m_places[static_cast<size_t>(s.place)];
        int active = 0;
        for (size_t k = 0; k < m.size(); ++k) {
            Person* p = m[k];
            if (!p || s.team[k] != 0) {
                continue;
            }
            if (arrived(*p) && p->activity != Activity::Sing && p->activity != Activity::Window) {
                if (s.kind == SceneKind::Carol) {
                    p->activity = Activity::Sing;
                    p->heading = headingOf(-pl.facing);
                    p->gesture = s.t; // alle im selben Takt
                } else {
                    p->activity = Activity::Window;
                    p->goalPlace = s.place;
                    p->heading = headingOf(pl.facing);
                    p->lookAt = pl.look;
                    p->hasLook = true;
                }
                p->timer = 1e6f;
            }
            active += (p->activity == Activity::Sing || p->activity == Activity::Window) ? 1 : 0;
        }
        if (s.kind == SceneKind::Carol) {
            // Takt angleichen und Zuhörer anlocken
            for (size_t k = 0; k < m.size(); ++k) {
                if (m[k] && s.team[k] == 0 && m[k]->activity == Activity::Sing) {
                    m[k]->gesture = s.t;
                }
            }
            if (active > 0 && std::fmod(s.t, 3.0f) < dt) {
                const glm::vec2 c = pl.p;
                for (Person& o : m_people) {
                    if (!eligible(o) || o.companion == 2 || glm::length(o.pos - c) > 14.0f || glm::length(o.pos - c) < 2.0f ||
                        rnd(0.0f, 1.0f) > 0.35f) {
                        continue;
                    }
                    o.scene = s.id;
                    o.activity = Activity::Watch;
                    o.timer = 1e6f;
                    o.path.clear();
                    o.lookAt = glm::vec3(c.x, pl.y + 1.6f, c.y);
                    o.hasLook = true;
                    o.heading = headingOf(c - o.pos);
                    s.members.push_back(o.id);
                    s.team.push_back(1);
                    s.until.push_back(s.t + rnd(8.0f, 22.0f));
                    break;
                }
            }
            for (size_t k = 0; k < m.size(); ++k) {
                if (m[k] && s.team[k] == 1 && s.t > s.until[k]) {
                    release(*m[k]);
                }
            }
        }
        if (s.t > s.dur) {
            // Traube: manche gehen in den Laden
            if (s.kind == SceneKind::Crowd) {
                for (Person* p : m) {
                    if (p && p->activity == Activity::Window && rnd(0.0f, 1.0f) < 0.4f) {
                        p->gone = true;
                    }
                }
            }
            return false;
        }
        return active > 0 || s.t < 30.0f;
    }
    case SceneKind::Count:
        break;
    }
    return false;
}

void People::updateScenes(float dt) {
    // Schneebälle fliegen
    for (Snowball& b : m_snowballs) {
        b.p += b.v * dt;
        b.v.y -= 9.8f * dt;
        b.life -= dt;
    }
    std::erase_if(m_snowballs, [](const Snowball& b) { return b.life <= 0.0f; });

    // neue Ereignisse: im Blickfeld etwa alle 1-2 Minuten (mehr Leute in der Nähe = etwas öfter)
    m_sceneTimer -= dt;
    if (m_sceneTimer <= 0.0f && m_hasViewer) {
        const bool day = m_hour > 8.5f && m_hour < 17.0f;
        const bool evening = m_hour > 15.0f && m_hour < 21.5f;
        const bool night = m_hour < 6.5f || m_hour > 22.0f;
        bool started = false;
        if (m_sceneTest >= 0) {
            started = startScene(static_cast<SceneKind>(m_sceneTest), true);
            m_sceneTimer = started ? 1e9f : 2.0f; // Test: einmal
        } else {
            // Gewichte je nach Tageszeit
            float w[static_cast<int>(SceneKind::Count)] = {};
            w[static_cast<int>(SceneKind::Slip)] = 1.2f;
            w[static_cast<int>(SceneKind::DropBag)] = night ? 0.2f : 1.0f;
            w[static_cast<int>(SceneKind::Greet)] = night ? 0.3f : 1.2f;
            w[static_cast<int>(SceneKind::DogLoose)] = 0.8f;
            w[static_cast<int>(SceneKind::SnowFight)] = day ? 1.0f : 0.0f;
            w[static_cast<int>(SceneKind::Snowman)] = day ? 0.8f : 0.0f;
            w[static_cast<int>(SceneKind::SledRace)] = day ? 0.5f : 0.0f;
            w[static_cast<int>(SceneKind::Sledding)] = day ? 1.0f : 0.0f;
            w[static_cast<int>(SceneKind::Carol)] = evening ? 1.2f : (night ? 0.0f : 0.15f);
            w[static_cast<int>(SceneKind::Crowd)] = (m_hour > 9.0f && m_hour < 19.0f) ? 0.7f : 0.0f;
            for (int attempt = 0; attempt < 4 && !started; ++attempt) {
                float total = 0.0f;
                for (float x : w) {
                    total += x;
                }
                if (total <= 0.0f) {
                    break;
                }
                float r = rnd(0.0f, total);
                int k = 0;
                for (; k < static_cast<int>(SceneKind::Count) - 1 && r > w[k]; ++k) {
                    r -= w[k];
                }
                started = startScene(static_cast<SceneKind>(k), false);
                w[k] = 0.0f;
            }
            int nearby = 0;
            for (const Person& p : m_people) {
                nearby += p.unseen <= 0.0f ? 1 : 0;
            }
            const float busy = std::clamp(static_cast<float>(nearby) / 40.0f, 0.6f, 1.6f);
            m_sceneTimer = started ? rnd(60.0f, 120.0f) / busy : 10.0f;
        }
    }

    for (Scene& s : m_scenes) {
        if (!s.over && !sceneStep(s, dt)) {
            s.over = true;
            for (uint32_t id : s.members) {
                if (Person* p = findPerson(id)) {
                    if (p->scene == s.id) {
                        release(*p);
                    }
                }
            }
        }
    }
    m_throws.clear();
    std::erase_if(m_scenes, [](const Scene& s) { return s.over; });
}

// ---------------------------------------------------------------------------
// Leute bei Einsätzen
// ---------------------------------------------------------------------------
void People::emergencies(const std::vector<EmergencyInfo>& list, float dt) {
    if (m_outfits.empty() || m_showcase) {
        return;
    }
    const glm::vec2 center(m_target.x, m_target.z);
    auto findInfo = [&](uint32_t id) -> const EmergencyInfo* {
        for (const EmergencyInfo& e : list) {
            if (e.id == id) {
                return &e;
            }
        }
        return nullptr;
    };
    // vergessene Einsätze aufräumen
    std::erase_if(m_crewsDone, [&](uint32_t id) { return findInfo(id) == nullptr; });

    for (const EmergencyInfo& e : list) {
        if (std::find(m_crewsDone.begin(), m_crewsDone.end(), e.id) != m_crewsDone.end()) {
            continue;
        }
        const glm::vec2 g(e.ground.x, e.ground.z);
        if (glm::length(g - center) > 150.0f) {
            continue; // weit weg: erst wenn die Kamera hinkommt (dann ist es schon im Gange)
        }
        m_crewsDone.push_back(e.id);
        MarkerCrew crew;
        crew.marker = e.id;
        crew.kind = e.kind;
        const uint32_t n = nearestNode(g, 12.0f);
        if (n == UINT32_MAX) {
            continue;
        }
        const glm::vec2 node = m_nodes[n].p;
        const float ny = m_nodes[n].y;
        auto add = [&](Person p) -> Person& {
            p.marker = e.id;
            m_people.push_back(p);
            crew.members.push_back(m_people.back().id);
            return m_people.back();
        };
        // Punkt im Netz in passender Entfernung (Flucht, Abstand halten)
        auto awayNode = [&](float minD, float maxD) -> int {
            for (int tries = 0; tries < 60; ++tries) {
                const uint32_t k = static_cast<uint32_t>(irand(static_cast<int>(m_nodes.size())));
                const float d = glm::length(m_nodes[k].p - g);
                if (!m_nodes[k].crossing && m_comp[k] == m_comp[n] && d > minD && d < maxD) {
                    return static_cast<int>(k);
                }
            }
            return -1;
        };
        const glm::vec2 out = glm::length(e.outward) > 1e-3f ? glm::normalize(e.outward) : glm::vec2(0.0f, 1.0f);
        const glm::vec2 doorStep = glm::length(node - g) < 6.0f ? g + out * 0.6f : node;
        switch (e.kind) {
        case 3: { // Sturz auf Glatteis: liegt, Passanten helfen, bis der Rettungswagen da ist
            Person& f = add(makePerson(node, ny, rnd(-kPi, kPi), 0.0f));
            f.activity = Activity::Fallen;
            f.lying = 1.0f;
            f.timer = 1e6f;
            const glm::vec2 fp = f.pos;
            const float fh = f.heading;
            for (int k = 0; k < 1 + irand(2); ++k) {
                const int i = spawnFromDoor(fp, 40.0f, 0.0f, true);
                if (i < 0) {
                    break;
                }
                Person& h = m_people[static_cast<size_t>(i)];
                h.marker = e.id;
                crew.members.push_back(h.id);
                goTo(h, fp + perp(dirOf(fh)) * (k == 0 ? 0.8f : -0.8f) - dirOf(fh) * 0.6f, ny);
            }
            break;
        }
        case 4:   // Einbruch
        case 5: { // Ladendiebstahl: Dieb rennt weg, beim Laden zeigt jemand hinterher
            const int k = awayNode(45.0f, 90.0f);
            if (k >= 0) {
                Person t = makePerson(doorStep, ny, headingOf(out), 0.0f);
                t.run = true;
                t.vanishAtEnd = true;
                t.carry = e.kind == 5;
                m_people.push_back(t);
                goTo(m_people.back(), m_nodes[static_cast<size_t>(k)].p, m_nodes[static_cast<size_t>(k)].y);
                if (e.kind == 5) {
                    Person& o = add(makePerson(doorStep, ny, 0.0f, 0.0f));
                    o.activity = Activity::Watch;
                    o.timer = 1e6f;
                    o.point = true;
                    o.lookAt = glm::vec3(m_nodes[static_cast<size_t>(k)].p.x, ny + 1.2f, m_nodes[static_cast<size_t>(k)].p.y);
                    o.hasLook = true;
                    o.heading = headingOf(m_nodes[static_cast<size_t>(k)].p - o.pos);
                }
            }
            break;
        }
        case 0:   // Hausbrand: Bewohner fliehen und schauen aus sicherer Entfernung zu
        case 1: { // Kaminbrand: einer steht draußen und schaut aufs Dach
            const int count = e.kind == 0 ? 2 + irand(3) : 1;
            for (int c = 0; c < count; ++c) {
                const int k = awayNode(e.kind == 0 ? 10.0f : 5.0f, e.kind == 0 ? 18.0f : 9.0f);
                Person& r = add(makePerson(doorStep + perp(out) * (static_cast<float>(c) * 0.5f), ny, headingOf(out),
                                           c == 2 ? 1.0f : 0.1f));
                r.run = e.kind == 0;
                if (k >= 0) {
                    goTo(r, m_nodes[static_cast<size_t>(k)].p + glm::vec2(rnd(-0.6f, 0.6f), rnd(-0.6f, 0.6f)),
                         m_nodes[static_cast<size_t>(k)].y);
                } else {
                    r.hasTarget = true;
                    r.target = r.pos;
                    r.activity = Activity::Idle;
                    r.timer = 1e6f;
                }
                r.shock = e.kind == 0 && c % 2 == 0;
                r.point = !r.shock;
            }
            break;
        }
        case 2: { // Notfall im Haus: jemand wartet vor der Tür und winkt den Rettungswagen heran
            Person& w = add(makePerson(doorStep, ny, headingOf(out), 0.0f));
            w.activity = Activity::Idle;
            w.timer = 1e6f;
            w.wave = true;
            break;
        }
        case 6: { // Unfall: Beteiligte stehen am Gehweg daneben
            for (int c = 0; c < 1 + irand(2); ++c) {
                Person& d = add(makePerson(node + glm::vec2(rnd(-1.0f, 1.0f), rnd(-1.0f, 1.0f)), ny, 0.0f, 0.0f));
                d.activity = Activity::Watch;
                d.timer = 1e6f;
                d.lookAt = e.focus;
                d.hasLook = true;
                d.heading = headingOf(g - d.pos);
                d.shock = c == 0;
            }
            break;
        }
        default:
            break;
        }
        if (!crew.members.empty()) {
            m_crews.push_back(std::move(crew));
        }
    }

    // laufende Einsätze fortführen
    for (MarkerCrew& c : m_crews) {
        const EmergencyInfo* e = findInfo(c.marker);
        std::vector<Person*> m;
        for (uint32_t id : c.members) {
            if (Person* p = findPerson(id)) {
                m.push_back(p);
            }
        }
        if (!e) { // vorbei: Gestürzter ist im Rettungswagen, Winkender ist drin, die anderen gehen weiter
            for (Person* p : m) {
                if (p->activity == Activity::Fallen || (c.kind == 2 && p->wave)) {
                    p->gone = true;
                } else {
                    release(*p);
                }
            }
            c.marker = 0;
            continue;
        }
        c.medicFor = e->medicHere ? c.medicFor + dt : 0.0f;
        c.policeFor = e->policeHere ? c.policeFor + dt : 0.0f;
        const glm::vec3 look = e->focus;
        for (Person* p : m) {
            if (p->activity == Activity::Fallen) {
                continue;
            }
            if (c.kind == 3) {
                Person* f = nullptr;
                for (Person* q : m) {
                    if (q->activity == Activity::Fallen) {
                        f = q;
                    }
                }
                if (f && arrived(*p) && p->activity != Activity::Kneel && p->activity != Activity::Watch && !e->medicHere) {
                    p->activity = Activity::Kneel;
                    p->kneelMode = 1;
                    p->timer = 1e6f;
                    p->heading = headingOf(f->pos - dirOf(f->heading) * 0.8f - p->pos);
                }
                if (e->medicHere && p->activity == Activity::Kneel) { // Platz machen für den Rettungsdienst
                    p->activity = Activity::Watch;
                    p->timer = 1e6f;
                    p->lookAt = glm::vec3(f ? f->pos.x : look.x, look.y, f ? f->pos.y : look.z);
                    p->hasLook = true;
                    p->pos -= dirOf(p->heading) * 0.8f;
                }
            } else if (c.kind == 0 || c.kind == 1 || c.kind == 6) {
                if (arrived(*p) && p->activity != Activity::Watch) {
                    p->activity = Activity::Watch;
                    p->timer = 1e6f;
                    p->run = false;
                    p->lookAt = look;
                    p->hasLook = true;
                    p->heading = headingOf(glm::vec2(look.x, look.z) - p->pos);
                }
            } else if (c.kind == 2 && p->wave && c.medicFor > 4.0f) {
                p->gone = true; // zeigt den Sanitätern den Weg hinein
            } else if (c.kind == 5 && c.policeFor > 8.0f) {
                p->gone = true; // zurück in den Laden
            }
        }
    }
    std::erase_if(m_crews, [](const MarkerCrew& c) { return c.marker == 0; });
}

} // namespace tt
