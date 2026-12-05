#include "geometry/Skeleton.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tt {

namespace {

using V2 = glm::dvec2;
using V3 = glm::dvec3;

double cross2(V2 a, V2 b) { return a.x * b.y - a.y * b.x; }

struct Edge {
    V2 a{0.0};
    V2 d{0.0}; // Richtung (Länge 1)
    V2 n{0.0}; // Normale nach innen (links bei Gegenuhrzeigersinn)
};

// Ecke der wandernden Front zwischen zwei Kanten
struct Vtx {
    V2 p0{0.0};   // Lage zur Zeit t0
    double t0 = 0.0;
    V2 vel{0.0};  // Geschwindigkeit (Kanten wandern mit 1 nach innen)
    int eL = 0;   // Kante vor der Ecke
    int eR = 0;   // Kante nach der Ecke
    int prev = 0;
    int next = 0;
    bool alive = true;
    V2 at(double t) const { return p0 + vel * (t - t0); }
};

// Weg einer Ecke (oder ein First) zwischen zwei Dachflächen
struct Arc {
    V3 a{0.0};
    V3 b{0.0};
    int f0 = 0;
    int f1 = 0;
};

} // namespace

bool straightSkeleton(const Polyline& polygon, std::vector<std::vector<glm::vec3>>& faces) {
    faces.clear();
    const size_t n = polygon.size();
    if (n < 3) {
        return false;
    }
    std::vector<Edge> E(n);
    V2 lo(1e30);
    V2 hi(-1e30);
    for (size_t i = 0; i < n; ++i) {
        const V2 a(polygon[i]);
        const V2 b(polygon[(i + 1) % n]);
        const double len = glm::length(b - a);
        if (len < 1e-6) {
            return false;
        }
        E[i].a = a;
        E[i].d = (b - a) / len;
        E[i].n = V2(-E[i].d.y, E[i].d.x);
        lo = glm::min(lo, a);
        hi = glm::max(hi, a);
    }
    const double scale = std::max(glm::length(hi - lo), 1e-3);
    const double epsT = 1e-7 * scale;
    const double epsP = 1e-6 * scale;

    auto velocity = [&](int eL, int eR) {
        const V2 nL = E[static_cast<size_t>(eL)].n;
        const V2 nR = E[static_cast<size_t>(eR)].n;
        const double c = cross2(nL, nR);
        if (std::abs(c) < 1e-9) {
            // gleich gerichtet: Ecke mitten auf einer Geraden; gegenläufig: Front ist hier schon zusammengefallen
            return glm::dot(nL, nR) > 0.0 ? nL : V2(0.0);
        }
        return V2(nR.y - nL.y, nL.x - nR.x) / c;
    };
    auto reflex = [&](const Vtx& v) {
        return cross2(E[static_cast<size_t>(v.eL)].d, E[static_cast<size_t>(v.eR)].d) < -1e-9;
    };

    std::vector<Vtx> V;
    V.reserve(n * 4 + 8);
    for (size_t i = 0; i < n; ++i) {
        Vtx v;
        v.p0 = V2(polygon[i]);
        v.eL = static_cast<int>((i + n - 1) % n);
        v.eR = static_cast<int>(i);
        v.prev = static_cast<int>((i + n - 1) % n);
        v.next = static_cast<int>((i + 1) % n);
        v.vel = velocity(v.eL, v.eR);
        V.push_back(v);
    }

    std::vector<Arc> arcs;
    auto addArc = [&](V2 a, double ta, V2 b, double tb, int f0, int f1) {
        arcs.push_back({V3(a.x, ta, a.y), V3(b.x, tb, b.y), f0, f1});
    };
    auto finish = [&](int i, V2 p, double t) {
        const Vtx& v = V[static_cast<size_t>(i)];
        addArc(v.p0, v.t0, p, t, v.eL, v.eR);
        V[static_cast<size_t>(i)].alive = false;
    };
    // Ring mit höchstens zwei Ecken fällt sofort zusammen (zwei Ecken: First-Linie dazwischen)
    auto collapseSmall = [&](int start, double t) {
        const int other = V[static_cast<size_t>(start)].next;
        if (other == start) {
            finish(start, V[static_cast<size_t>(start)].at(t), t);
            return;
        }
        if (V[static_cast<size_t>(other)].next != start) {
            return; // drei oder mehr Ecken: läuft normal weiter
        }
        const V2 a = V[static_cast<size_t>(start)].at(t);
        const V2 b = V[static_cast<size_t>(other)].at(t);
        const int eL = V[static_cast<size_t>(start)].eL;
        const int eR = V[static_cast<size_t>(start)].eR;
        finish(start, a, t);
        finish(other, b, t);
        addArc(a, t, b, t, eL, eR);
    };

    double now = 0.0;
    const int maxIter = static_cast<int>(30 * n + 50);
    for (int iter = 0; iter < maxIter; ++iter) {
        double bestT = std::numeric_limits<double>::infinity();
        int type = 0; // 1 = Kante schrumpft auf null, 2 = Innenecke trifft eine Kante (teilt die Front)
        int ea = -1;
        int eb = -1;
        for (size_t i = 0; i < V.size(); ++i) {
            const Vtx& v = V[i];
            if (!v.alive) {
                continue;
            }
            const Vtx& w = V[static_cast<size_t>(v.next)];
            const V2 d = E[static_cast<size_t>(v.eR)].d;
            const double sNow = glm::dot(w.at(now) - v.at(now), d);
            const double ds = glm::dot(w.vel - v.vel, d);
            double t = std::numeric_limits<double>::infinity();
            if (sNow <= epsP) {
                t = now;
            } else if (ds < -1e-12) {
                t = now - sNow / ds;
            }
            if (t < bestT - epsT) {
                bestT = t;
                type = 1;
                ea = static_cast<int>(i);
                eb = v.next;
            }
        }
        for (size_t ri = 0; ri < V.size(); ++ri) {
            const Vtx& R = V[ri];
            if (!R.alive || !reflex(R)) {
                continue;
            }
            const int r = static_cast<int>(ri);
            int guard = 0;
            for (int x = R.next; x != r && guard < 4 * static_cast<int>(V.size()); x = V[static_cast<size_t>(x)].next, ++guard) {
                const int y = V[static_cast<size_t>(x)].next;
                if (y == r) {
                    continue;
                }
                const int e = V[static_cast<size_t>(x)].eR;
                if (e == R.eL || e == R.eR) {
                    continue;
                }
                const Edge& edge = E[static_cast<size_t>(e)];
                const double denom = 1.0 - glm::dot(R.vel, edge.n);
                if (denom <= 1e-9) {
                    continue;
                }
                const double t = glm::dot(R.p0 - R.vel * R.t0 - edge.a, edge.n) / denom;
                if (t < now - epsT || t >= bestT - epsT) {
                    continue;
                }
                const V2 q = R.at(t);
                const double sx = glm::dot(V[static_cast<size_t>(x)].at(t) - q, edge.d);
                const double sy = glm::dot(V[static_cast<size_t>(y)].at(t) - q, edge.d);
                if (sx < -epsP && sy > epsP) {
                    bestT = t;
                    type = 2;
                    ea = r;
                    eb = x;
                }
            }
        }
        if (type == 0) {
            break;
        }
        now = std::max(now, bestT);

        if (type == 1) {
            const int v = ea;
            const int w = eb;
            const V2 q = (V[static_cast<size_t>(v)].at(now) + V[static_cast<size_t>(w)].at(now)) * 0.5;
            const int p = V[static_cast<size_t>(v)].prev;
            const int m = V[static_cast<size_t>(w)].next;
            const int eL = V[static_cast<size_t>(v)].eL;
            const int eR = V[static_cast<size_t>(w)].eR;
            finish(v, q, now);
            finish(w, q, now);
            if (p == w) {
                continue; // nur noch diese beiden Ecken
            }
            if (p == m) { // Dreieck: die dritte Ecke kommt hier auch an
                const V2 r = V[static_cast<size_t>(p)].at(now);
                finish(p, r, now);
                addArc(q, now, r, now, eL, eR);
                continue;
            }
            Vtx nv;
            nv.p0 = q;
            nv.t0 = now;
            nv.eL = eL;
            nv.eR = eR;
            nv.prev = p;
            nv.next = m;
            nv.vel = velocity(eL, eR);
            const int id = static_cast<int>(V.size());
            V.push_back(nv);
            V[static_cast<size_t>(p)].next = id;
            V[static_cast<size_t>(m)].prev = id;
            continue;
        }

        // Innenecke r trifft die Kante zwischen x und y: Front teilt sich in zwei Ringe
        const int r = ea;
        const int x = eb;
        const int y = V[static_cast<size_t>(x)].next;
        const int e = V[static_cast<size_t>(x)].eR;
        const V2 q = V[static_cast<size_t>(r)].at(now);
        const int rp = V[static_cast<size_t>(r)].prev;
        const int rn = V[static_cast<size_t>(r)].next;
        const int reL = V[static_cast<size_t>(r)].eL;
        const int reR = V[static_cast<size_t>(r)].eR;
        finish(r, q, now);
        Vtx a;
        a.p0 = q;
        a.t0 = now;
        a.eL = reL;
        a.eR = e;
        a.prev = rp;
        a.next = y;
        a.vel = velocity(a.eL, a.eR);
        Vtx b;
        b.p0 = q;
        b.t0 = now;
        b.eL = e;
        b.eR = reR;
        b.prev = x;
        b.next = rn;
        b.vel = velocity(b.eL, b.eR);
        const int ia = static_cast<int>(V.size());
        V.push_back(a);
        const int ib = static_cast<int>(V.size());
        V.push_back(b);
        V[static_cast<size_t>(rp)].next = ia;
        V[static_cast<size_t>(y)].prev = ia;
        V[static_cast<size_t>(x)].next = ib;
        V[static_cast<size_t>(rn)].prev = ib;
        collapseSmall(ia, now);
        collapseSmall(ib, now);
    }
    for (const Vtx& v : V) {
        if (v.alive) {
            return false; // nicht aufgegangen
        }
    }

    // Dachflächen: je Kante die Wege der Ecken zu einem Vieleck verketten
    faces.assign(n, {});
    const double tol = 1e-4 * scale;
    auto same = [&](const V3& a, const V3& b) { return glm::length(a - b) < tol; };
    for (size_t i = 0; i < n; ++i) {
        std::vector<const Arc*> mine;
        for (const Arc& arc : arcs) {
            if ((arc.f0 == static_cast<int>(i) || arc.f1 == static_cast<int>(i)) && !same(arc.a, arc.b)) {
                mine.push_back(&arc);
            }
        }
        const V3 start(polygon[i].x, 0.0, polygon[i].y);
        const V3 end(polygon[(i + 1) % n].x, 0.0, polygon[(i + 1) % n].y);
        std::vector<V3> pts = {start, end};
        V3 cur = end;
        std::vector<bool> used(mine.size(), false);
        bool closed = false;
        for (size_t step = 0; step <= mine.size(); ++step) {
            int found = -1;
            bool flip = false;
            for (size_t k = 0; k < mine.size(); ++k) {
                if (used[k]) {
                    continue;
                }
                if (same(mine[k]->a, cur)) {
                    found = static_cast<int>(k);
                    break;
                }
                if (same(mine[k]->b, cur)) {
                    found = static_cast<int>(k);
                    flip = true;
                    break;
                }
            }
            if (found < 0) {
                break;
            }
            used[static_cast<size_t>(found)] = true;
            cur = flip ? mine[static_cast<size_t>(found)]->a : mine[static_cast<size_t>(found)]->b;
            if (same(cur, start)) {
                closed = true;
                break;
            }
            pts.push_back(cur);
        }
        if (!closed) {
            faces.clear();
            return false;
        }
        for (const V3& p : pts) {
            faces[i].push_back(glm::vec3(p));
        }
    }
    return true;
}

} // namespace tt
