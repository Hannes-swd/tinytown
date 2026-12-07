#include "geometry/Polyline.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

// Zentripetaler Catmull-Rom zwischen p1 und p2 (Barry-Goldman). Keine Schlaufen bei ungleichen Abständen.
glm::vec2 catmullRom(glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, glm::vec2 p3, float t) {
    auto knot = [](float ti, glm::vec2 a, glm::vec2 b) {
        return ti + std::sqrt(std::max(glm::distance(a, b), 1e-4f));
    };
    const float t0 = 0.0f;
    const float t1 = knot(t0, p0, p1);
    const float t2 = knot(t1, p1, p2);
    const float t3 = knot(t2, p2, p3);
    const float tt = t1 + (t2 - t1) * t;

    const glm::vec2 a1 = (t1 - tt) / (t1 - t0) * p0 + (tt - t0) / (t1 - t0) * p1;
    const glm::vec2 a2 = (t2 - tt) / (t2 - t1) * p1 + (tt - t1) / (t2 - t1) * p2;
    const glm::vec2 a3 = (t3 - tt) / (t3 - t2) * p2 + (tt - t2) / (t3 - t2) * p3;
    const glm::vec2 b1 = (t2 - tt) / (t2 - t0) * a1 + (tt - t0) / (t2 - t0) * a2;
    const glm::vec2 b2 = (t3 - tt) / (t3 - t1) * a2 + (tt - t1) / (t3 - t1) * a3;
    return (t2 - tt) / (t2 - t1) * b1 + (tt - t1) / (t2 - t1) * b2;
}

} // namespace

Polyline sampleCatmullRom(const std::vector<glm::vec2>& points, float step) {
    // Doppelte Punkte entfernen
    Polyline pts;
    for (glm::vec2 p : points) {
        if (pts.empty() || glm::distance(pts.back(), p) > 0.05f) {
            pts.push_back(p);
        }
    }
    if (pts.size() < 3) {
        return pts; // Gerade
    }

    Polyline out;
    const size_t n = pts.size();
    for (size_t i = 0; i + 1 < n; ++i) {
        const glm::vec2 p1 = pts[i];
        const glm::vec2 p2 = pts[i + 1];
        const glm::vec2 p0 = i > 0 ? pts[i - 1] : p1 * 2.0f - p2;
        const glm::vec2 p3 = i + 2 < n ? pts[i + 2] : p2 * 2.0f - p1;

        const int samples = std::max(1, static_cast<int>(std::ceil(glm::distance(p1, p2) / step)));
        for (int s = 0; s < samples; ++s) {
            out.push_back(catmullRom(p0, p1, p2, p3, static_cast<float>(s) / static_cast<float>(samples)));
        }
    }
    out.push_back(pts.back());
    return out;
}

Polyline samplePath(const std::vector<glm::vec2>& points, const std::vector<bool>& sharp, float step) {
    Polyline out;
    std::vector<glm::vec2> piece;
    for (size_t i = 0; i < points.size(); ++i) {
        piece.push_back(points[i]);
        const bool split = i + 1 < points.size() && i > 0 && i < sharp.size() && sharp[i];
        if (split || i + 1 == points.size()) {
            Polyline sampled = sampleCatmullRom(piece, step);
            if (!out.empty() && !sampled.empty()) {
                sampled.erase(sampled.begin()); // gemeinsamer Eckpunkt nur einmal
            }
            out.insert(out.end(), sampled.begin(), sampled.end());
            piece = {points[i]};
        }
    }
    return out;
}

Polyline curveInterior(glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, glm::vec2 p3, float step) {
    Polyline out;
    const int samples = std::max(1, static_cast<int>(std::ceil(glm::distance(p1, p2) / step)));
    for (int s = 1; s < samples; ++s) {
        out.push_back(catmullRom(p0, p1, p2, p3, static_cast<float>(s) / static_cast<float>(samples)));
    }
    return out;
}

float polylineLength(const Polyline& line) {
    float len = 0.0f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        len += glm::distance(line[i], line[i + 1]);
    }
    return len;
}

Polyline trimStart(const Polyline& line, float distance) {
    if (distance <= 0.0f || line.size() < 2) {
        return line;
    }
    float walked = 0.0f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float seg = glm::distance(line[i], line[i + 1]);
        if (walked + seg > distance) {
            const float t = (distance - walked) / std::max(seg, 1e-6f);
            Polyline out;
            out.push_back(glm::mix(line[i], line[i + 1], t));
            out.insert(out.end(), line.begin() + static_cast<std::ptrdiff_t>(i + 1), line.end());
            return out;
        }
        walked += seg;
    }
    return {line.back(), line.back()};
}

Polyline trimEnd(const Polyline& line, float distance) {
    Polyline reversed(line.rbegin(), line.rend());
    reversed = trimStart(reversed, distance);
    return Polyline(reversed.rbegin(), reversed.rend());
}

Polyline offsetPolyline(const Polyline& line, float offset) {
    const size_t n = line.size();
    Polyline out(n);
    if (n < 2) {
        return line;
    }
    auto leftNormal = [&](size_t i) {
        glm::vec2 d = line[i + 1] - line[i];
        const float len = glm::length(d);
        d = len > 1e-6f ? d / len : glm::vec2(1, 0);
        return glm::vec2(-d.y, d.x);
    };
    for (size_t i = 0; i < n; ++i) {
        glm::vec2 normal;
        if (i == 0) {
            normal = leftNormal(0);
        } else if (i == n - 1) {
            normal = leftNormal(n - 2);
        } else {
            const glm::vec2 n0 = leftNormal(i - 1);
            const glm::vec2 n1 = leftNormal(i);
            glm::vec2 m = n0 + n1;
            const float len = glm::length(m);
            m = len > 1e-6f ? m / len : n1;
            // Gehrung: in Knicken etwas weiter nach außen, aber begrenzt
            normal = m / std::max(glm::dot(m, n1), 0.4f);
        }
        out[i] = line[i] + normal * offset;
    }
    // Enge Kurven: Auf der Innenseite überschlägt sich die Parallele (Schleife bzw. Zacken).
    // Schleifen werden auf ihren Kreuzungspunkt zusammengezogen; die Punktzahl bleibt
    // gleich, damit Streifen links/rechts weiter paarweise zusammenpassen.
    const size_t window = 60;
    for (size_t i = 0; i + 1 < n; ++i) {
        for (size_t j = std::min(n - 2, i + window); j >= i + 2; --j) {
            float t = 0.0f;
            float u = 0.0f;
            if (segmentIntersection(out[i], out[i + 1], out[j], out[j + 1], t, u) && t > 1e-4f && u < 1.0f - 1e-4f) {
                const glm::vec2 x = out[i] + (out[i + 1] - out[i]) * t;
                for (size_t k = i + 1; k <= j; ++k) {
                    out[k] = x;
                }
                i = j - 1;
                break;
            }
        }
    }
    // Rückwärts laufende Stücke ohne echte Kreuzung (Spitze) ebenfalls glätten
    for (size_t i = 1; i + 1 < n; ++i) {
        const glm::vec2 src = line[i + 1] - line[i];
        const glm::vec2 dst = out[i + 1] - out[i];
        if (glm::dot(src, dst) < 0.0f) {
            out[i + 1] = out[i];
        }
    }
    return out;
}

ClosestPoint closestPointOnPolyline(const Polyline& line, glm::vec2 p) {
    ClosestPoint best;
    if (line.empty()) {
        return best;
    }
    if (line.size() == 1) {
        best.point = line[0];
        best.distance = glm::distance(line[0], p);
        return best;
    }
    float walked = 0.0f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const glm::vec2 a = line[i];
        const glm::vec2 b = line[i + 1];
        const glm::vec2 ab = b - a;
        const float len2 = glm::dot(ab, ab);
        const float t = len2 > 1e-10f ? std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
        const glm::vec2 q = a + ab * t;
        const float d = glm::distance(p, q);
        const float seg = std::sqrt(len2);
        if (d < best.distance) {
            best.point = q;
            best.distance = d;
            best.segment = i;
            best.arcLength = walked + seg * t;
        }
        walked += seg;
    }
    return best;
}

bool segmentIntersection(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d, float& t, float& u) {
    const glm::vec2 r = b - a;
    const glm::vec2 s = d - c;
    const float denom = r.x * s.y - r.y * s.x;
    if (std::abs(denom) < 1e-8f) {
        return false; // parallel
    }
    const glm::vec2 ac = c - a;
    t = (ac.x * s.y - ac.y * s.x) / denom;
    u = (ac.x * r.y - ac.y * r.x) / denom;
    return t >= 0.0f && t <= 1.0f && u >= 0.0f && u <= 1.0f;
}

Polyline interiorPointsBetween(const Polyline& line, float s0, float s1) {
    Polyline out;
    const bool reverse = s0 > s1;
    const float lo = std::min(s0, s1) + 0.01f;
    const float hi = std::max(s0, s1) - 0.01f;
    float walked = 0.0f;
    for (size_t i = 0; i < line.size(); ++i) {
        if (i > 0) {
            walked += glm::distance(line[i - 1], line[i]);
        }
        if (walked > lo && walked < hi) {
            out.push_back(line[i]);
        }
    }
    if (reverse) {
        std::reverse(out.begin(), out.end());
    }
    return out;
}

} // namespace tt
