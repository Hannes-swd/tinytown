#include "geometry/Polygon.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace tt {

namespace {

float cross2(glm::vec2 a, glm::vec2 b) { return a.x * b.y - a.y * b.x; }

bool pointInTriangle(glm::vec2 p, glm::vec2 a, glm::vec2 b, glm::vec2 c) {
    const float d1 = cross2(b - a, p - a);
    const float d2 = cross2(c - b, p - b);
    const float d3 = cross2(a - c, p - c);
    return d1 >= 0.0f && d2 >= 0.0f && d3 >= 0.0f;
}

} // namespace

float signedArea(const Polyline& polygon) {
    float area = 0.0f;
    const size_t n = polygon.size();
    for (size_t i = 0; i < n; ++i) {
        area += cross2(polygon[i], polygon[(i + 1) % n]);
    }
    return area * 0.5f;
}

std::vector<uint32_t> triangulatePolygon(const Polyline& polygon) {
    std::vector<uint32_t> result;
    const size_t n = polygon.size();
    if (n < 3) {
        return result;
    }

    std::vector<uint32_t> idx(n);
    std::iota(idx.begin(), idx.end(), 0u);
    if (signedArea(polygon) < 0.0f) {
        std::reverse(idx.begin(), idx.end());
    }

    int guard = 0;
    while (idx.size() > 3 && guard++ < 100000) {
        const size_t m = idx.size();
        bool clipped = false;
        for (size_t i = 0; i < m; ++i) {
            const uint32_t ip = idx[(i + m - 1) % m];
            const uint32_t ic = idx[i];
            const uint32_t in = idx[(i + 1) % m];
            const glm::vec2 a = polygon[ip];
            const glm::vec2 b = polygon[ic];
            const glm::vec2 c = polygon[in];
            if (cross2(b - a, c - b) <= 1e-7f) {
                continue; // nach innen geknickt oder flach
            }
            bool blocked = false;
            for (uint32_t k : idx) {
                if (k == ip || k == ic || k == in) {
                    continue;
                }
                if (pointInTriangle(polygon[k], a, b, c)) {
                    blocked = true;
                    break;
                }
            }
            if (blocked) {
                continue;
            }
            result.insert(result.end(), {ip, ic, in});
            idx.erase(idx.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped) {
            // Selbstüberschneidendes Polygon: trotzdem weitermachen statt hängen
            result.insert(result.end(), {idx[0], idx[1], idx[2]});
            idx.erase(idx.begin() + 1);
        }
    }
    if (idx.size() == 3) {
        result.insert(result.end(), {idx[0], idx[1], idx[2]});
    }
    return result;
}

Polyline convexHull(Polyline points) {
    if (points.size() < 3) {
        return points;
    }
    std::sort(points.begin(), points.end(),
              [](glm::vec2 a, glm::vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });

    Polyline hull(points.size() * 2);
    size_t k = 0;
    for (size_t i = 0; i < points.size(); ++i) {
        while (k >= 2 && cross2(hull[k - 1] - hull[k - 2], points[i] - hull[k - 2]) <= 0.0f) {
            --k;
        }
        hull[k++] = points[i];
    }
    for (size_t i = points.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross2(hull[k - 1] - hull[k - 2], points[i - 1] - hull[k - 2]) <= 0.0f) {
            --k;
        }
        hull[k++] = points[i - 1];
    }
    hull.resize(k - 1);
    return hull;
}

bool pointInPolygon(const Polyline& polygon, glm::vec2 p) {
    bool inside = false;
    const size_t n = polygon.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const glm::vec2 a = polygon[i];
        const glm::vec2 b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

Polyline insetPolygon(const Polyline& polygon, float d) {
    const size_t n = polygon.size();
    if (n < 3) {
        return polygon;
    }
    const float orientation = signedArea(polygon) >= 0.0f ? 1.0f : -1.0f;
    auto inwardNormal = [&](size_t i) {
        glm::vec2 e = polygon[(i + 1) % n] - polygon[i];
        const float len = glm::length(e);
        e = len > 1e-6f ? e / len : glm::vec2(1, 0);
        return glm::vec2(-e.y, e.x) * orientation; // links = innen bei Gegenuhrzeigersinn
    };
    Polyline out(n);
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 n0 = inwardNormal((i + n - 1) % n);
        const glm::vec2 n1 = inwardNormal(i);
        glm::vec2 m = n0 + n1;
        const float len = glm::length(m);
        m = len > 1e-6f ? m / len : n1;
        out[i] = polygon[i] + m * (d / std::max(glm::dot(m, n1), 0.3f));
    }
    return out;
}

Polyline removeDuplicatePoints(const Polyline& polygon, float epsilon) {
    Polyline out;
    for (glm::vec2 p : polygon) {
        if (out.empty() || glm::distance(out.back(), p) > epsilon) {
            out.push_back(p);
        }
    }
    while (out.size() > 1 && glm::distance(out.front(), out.back()) <= epsilon) {
        out.pop_back();
    }
    return out;
}

namespace {

float pointSegmentDistance(glm::vec2 p, glm::vec2 a, glm::vec2 b) {
    const glm::vec2 ab = b - a;
    const float len2 = glm::dot(ab, ab);
    const float t = len2 > 1e-12f ? std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
    return glm::distance(p, a + ab * t);
}

// Kreuzen sich die Strecken echt (nicht nur an den Enden)?
bool segmentsCross(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d) {
    const float d1 = cross2(b - a, c - a);
    const float d2 = cross2(b - a, d - a);
    const float d3 = cross2(d - c, a - c);
    const float d4 = cross2(d - c, b - c);
    return ((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f)) && ((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f));
}

} // namespace

float segmentDistance(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d) {
    if (segmentsCross(a, b, c, d)) {
        return 0.0f;
    }
    return std::min({pointSegmentDistance(a, c, d), pointSegmentDistance(b, c, d), pointSegmentDistance(c, a, b),
                     pointSegmentDistance(d, a, b)});
}

bool isSimplePolygon(const Polyline& polygon) {
    const size_t n = polygon.size();
    if (n < 3) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            const bool adjacent = j == i + 1 || (i == 0 && j == n - 1);
            if (adjacent) {
                continue;
            }
            if (segmentDistance(polygon[i], polygon[(i + 1) % n], polygon[j], polygon[(j + 1) % n]) < 1e-3f) {
                return false;
            }
        }
    }
    return true;
}

bool polygonsOverlap(const Polyline& a, const Polyline& b) {
    if (a.size() < 3 || b.size() < 3) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        for (size_t j = 0; j < b.size(); ++j) {
            if (segmentsCross(a[i], a[(i + 1) % a.size()], b[j], b[(j + 1) % b.size()])) {
                return true;
            }
        }
    }
    // Keine Kreuzung: eins liegt ganz im anderen (Mitte einer Kante prüfen, Ecken können auf dem Rand liegen)
    auto anyInside = [](const Polyline& p, const Polyline& q) {
        for (size_t i = 0; i < p.size(); ++i) {
            if (pointInPolygon(q, (p[i] + p[(i + 1) % p.size()]) * 0.5f) || pointInPolygon(q, p[i])) {
                return true;
            }
        }
        return false;
    };
    return anyInside(a, b) || anyInside(b, a);
}

bool polygonsTouch(const Polyline& a, const Polyline& b, float tol) {
    if (polygonsOverlap(a, b)) {
        return true;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        for (size_t j = 0; j < b.size(); ++j) {
            if (segmentDistance(a[i], a[(i + 1) % a.size()], b[j], b[(j + 1) % b.size()]) <= tol) {
                return true;
            }
        }
    }
    return false;
}

Polyline removeCollinearPoints(const Polyline& polygon, float epsilon) {
    Polyline p = removeDuplicatePoints(polygon, epsilon);
    bool changed = true;
    while (changed && p.size() > 3) {
        changed = false;
        for (size_t i = 0; i < p.size(); ++i) {
            const glm::vec2 a = p[(i + p.size() - 1) % p.size()];
            const glm::vec2 b = p[i];
            const glm::vec2 c = p[(i + 1) % p.size()];
            // Abstand von b zur Geraden a-c
            const float len = glm::distance(a, c);
            if (len > 1e-6f && std::abs(cross2(c - a, b - a)) / len < epsilon && glm::dot(b - a, c - b) > 0.0f) {
                p.erase(p.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
                break;
            }
        }
    }
    return p;
}

} // namespace tt
