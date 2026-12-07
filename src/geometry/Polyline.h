#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <vector>

namespace tt {

// 2D-Linienzug auf dem Boden. x = Welt-X, y = Welt-Z.
using Polyline = std::vector<glm::vec2>;

inline glm::vec3 toWorld(glm::vec2 p, float y) { return glm::vec3(p.x, y, p.y); }

// Weiche Kurve (zentripetaler Catmull-Rom) durch alle Punkte, ca. alle `step` Meter ein Punkt.
Polyline sampleCatmullRom(const std::vector<glm::vec2>& points, float step);

// Wie sampleCatmullRom, aber an Punkten mit sharp[i] == true bleibt eine scharfe Ecke
// (die Kurve wird dort in getrennte Stücke geteilt).
Polyline samplePath(const std::vector<glm::vec2>& points, const std::vector<bool>& sharp, float step);

// Punkte strikt zwischen p1 und p2 auf der Catmull-Rom-Kurve p0-p1-p2-p3 (ca. alle `step` Meter).
// Für eine gerade Ecke am Anfang p0 = 2*p1 - p2, am Ende p3 = 2*p2 - p1 übergeben.
Polyline curveInterior(glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, glm::vec2 p3, float step);

float polylineLength(const Polyline& line);

// Kürzt den Linienzug am Anfang bzw. Ende um `distance` Meter.
Polyline trimStart(const Polyline& line, float distance);
Polyline trimEnd(const Polyline& line, float distance);

// Parallele Linie im Abstand `offset` (positiv = links in Laufrichtung).
Polyline offsetPolyline(const Polyline& line, float offset);

struct ClosestPoint {
    glm::vec2 point{0.0f};
    float distance = 1e30f;
    size_t segment = 0;    // Index des Segments (Punkt segment -> segment+1)
    float arcLength = 0.0f; // Abstand vom Anfang entlang der Linie
};
ClosestPoint closestPointOnPolyline(const Polyline& line, glm::vec2 p);

// Schnitt zweier Strecken a-b und c-d. t, u = Anteil entlang der Strecken.
bool segmentIntersection(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d, float& t, float& u);

// Alle Punkte strikt zwischen den Bogenlängen s0 und s1 (auch rückwärts, wenn s0 > s1).
Polyline interiorPointsBetween(const Polyline& line, float s0, float s1);

} // namespace tt
