#include "geometry/Clipping.h"

#include "geometry/Polygon.h"

#include <algorithm>

namespace tt {

namespace {

// Greiner-Hormann: beide Polygone als Ringe, Schnittpunkte in beide eingefügt.
struct Node {
    glm::vec2 p{0.0f};
    int next = -1;
    int prev = -1;
    bool intersection = false;
    bool forward = false; // beim Durchlaufen ab hier vorwärts gehen
    int neighbor = -1;    // gleicher Schnittpunkt im anderen Ring
    bool visited = false;
};

struct Hit {
    int node;
    float alpha;
};

// Ring aus Original-Ecken plus nach Lage sortierten Schnittpunkten verketten
void linkRing(std::vector<Node>& nodes, int first, int count, std::vector<std::vector<Hit>>& hits) {
    std::vector<int> order;
    for (int i = 0; i < count; ++i) {
        order.push_back(first + i);
        auto& h = hits[static_cast<size_t>(i)];
        std::sort(h.begin(), h.end(), [](const Hit& a, const Hit& b) { return a.alpha < b.alpha; });
        for (const Hit& hit : h) {
            order.push_back(hit.node);
        }
    }
    const size_t n = order.size();
    for (size_t k = 0; k < n; ++k) {
        nodes[static_cast<size_t>(order[k])].next = order[(k + 1) % n];
        nodes[static_cast<size_t>(order[k])].prev = order[(k + n - 1) % n];
    }
}

// Durchläuft einen Ring ab `start` und setzt die Richtungs-Markierung an jedem Schnittpunkt.
// insideOther: liegt die Startecke im anderen Polygon?
void markRing(std::vector<Node>& nodes, int start, bool insideOther, bool forwardWhenInside) {
    bool inside = insideOther;
    int cur = start;
    do {
        Node& node = nodes[static_cast<size_t>(cur)];
        if (node.intersection) {
            node.forward = forwardWhenInside ? inside : !inside;
            inside = !inside;
        }
        cur = node.next;
    } while (cur != start);
}

} // namespace

std::vector<Polyline> polygonDifference(const Polyline& subjectIn, const Polyline& clipIn, bool* ok) {
    if (ok != nullptr) {
        *ok = true;
    }
    const Polyline subject = removeDuplicatePoints(subjectIn, 1e-4f);
    const Polyline clip = removeDuplicatePoints(clipIn, 1e-4f);
    const int ns = static_cast<int>(subject.size());
    const int nc = static_cast<int>(clip.size());
    if (ns < 3 || nc < 3) {
        return {subject};
    }

    std::vector<Node> nodes;
    nodes.reserve(static_cast<size_t>(ns + nc) * 2);
    for (glm::vec2 p : subject) {
        nodes.push_back({p});
    }
    for (glm::vec2 p : clip) {
        nodes.push_back({p});
    }

    std::vector<std::vector<Hit>> sHits(static_cast<size_t>(ns));
    std::vector<std::vector<Hit>> cHits(static_cast<size_t>(nc));
    constexpr float kEps = 1e-6f;
    int intersections = 0;

    for (int i = 0; i < ns; ++i) {
        const glm::vec2 a = subject[static_cast<size_t>(i)];
        const glm::vec2 b = subject[static_cast<size_t>((i + 1) % ns)];
        for (int j = 0; j < nc; ++j) {
            const glm::vec2 c = clip[static_cast<size_t>(j)];
            const glm::vec2 d = clip[static_cast<size_t>((j + 1) % nc)];
            float t = 0.0f;
            float u = 0.0f;
            if (!segmentIntersection(a, b, c, d, t, u) || t <= kEps || t >= 1.0f - kEps || u <= kEps ||
                u >= 1.0f - kEps) {
                continue;
            }
            const glm::vec2 x = a + (b - a) * t;
            const int sNode = static_cast<int>(nodes.size());
            nodes.push_back({x});
            const int cNode = static_cast<int>(nodes.size());
            nodes.push_back({x});
            nodes[static_cast<size_t>(sNode)].intersection = true;
            nodes[static_cast<size_t>(cNode)].intersection = true;
            nodes[static_cast<size_t>(sNode)].neighbor = cNode;
            nodes[static_cast<size_t>(cNode)].neighbor = sNode;
            sHits[static_cast<size_t>(i)].push_back({sNode, t});
            cHits[static_cast<size_t>(j)].push_back({cNode, u});
            ++intersections;
        }
    }

    if (intersections == 0) {
        // Kein Schnitt: ganz drin (verschwindet) oder ganz draußen / Loch (bleibt)
        glm::vec2 centroid(0.0f);
        for (glm::vec2 p : subject) {
            centroid += p;
        }
        centroid /= static_cast<float>(ns);
        if (pointInPolygon(clip, subject[0]) && pointInPolygon(clip, centroid)) {
            return {};
        }
        return {subject};
    }

    linkRing(nodes, 0, ns, sHits);
    linkRing(nodes, ns, nc, cHits);

    // Differenz: auf subject vorwärts, wo es clip verlässt; auf clip vorwärts, wo es in subject eintritt
    markRing(nodes, 0, pointInPolygon(clip, subject[0]), true);
    markRing(nodes, ns, pointInPolygon(subject, clip[0]), false);

    // Bei sich selbst schneidenden oder entarteten Eingaben (Kanten genau aufeinander) passen die
    // Richtungs-Markierungen nicht zusammen: dann schließt sich ein Weg nicht wieder am Start, sondern läuft
    // in einen schon benutzten Schnittpunkt oder im Kreis. Solche Wege werden verworfen (ok = false),
    // statt endlos zu laufen bzw. riesige Müll-Polygone zu liefern.
    const int total = static_cast<int>(nodes.size());
    const int maxSteps = total * 2 + 8; // ein gültiger Weg besucht jeden Knoten höchstens einmal
    bool clean = true;
    std::vector<Polyline> result;
    for (size_t s = 0; s < nodes.size(); ++s) {
        const Node& startNode = nodes[s];
        // Nur bei Schnittpunkten im subject-Ring beginnen
        // (subject-Knoten wurden jeweils vor ihrem Partner angelegt, Partner hat größeren Index)
        if (!startNode.intersection || startNode.visited || startNode.neighbor < static_cast<int>(s)) {
            continue;
        }

        Polyline poly;
        int cur = static_cast<int>(s);
        int steps = 0;
        bool broken = false;
        for (;;) {
            Node& node = nodes[static_cast<size_t>(cur)];
            node.visited = true;
            nodes[static_cast<size_t>(node.neighbor)].visited = true;
            const bool fwd = node.forward;
            do {
                poly.push_back(nodes[static_cast<size_t>(cur)].p);
                cur = fwd ? nodes[static_cast<size_t>(cur)].next : nodes[static_cast<size_t>(cur)].prev;
            } while (cur >= 0 && !nodes[static_cast<size_t>(cur)].intersection && ++steps < maxSteps);
            if (cur < 0 || steps >= maxSteps || nodes[static_cast<size_t>(cur)].neighbor < 0) {
                broken = true;
                break;
            }
            const int arrived = cur;
            cur = nodes[static_cast<size_t>(cur)].neighbor;
            if (arrived == static_cast<int>(s) || cur == static_cast<int>(s)) {
                break; // geschlossen
            }
            if (nodes[static_cast<size_t>(cur)].visited || ++steps >= maxSteps) {
                broken = true; // läuft in einen schon benutzten Schnittpunkt: Markierungen widersprüchlich
                break;
            }
        }
        if (broken) {
            clean = false;
            continue;
        }

        poly = removeDuplicatePoints(poly, 1e-3f);
        if (poly.size() >= 3) {
            result.push_back(std::move(poly));
        }
    }
    if (ok != nullptr) {
        *ok = clean;
    }
    return result;
}

} // namespace tt
