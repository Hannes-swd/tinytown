#pragma once

#include "geometry/Polyline.h"

#include <cstdint>
#include <vector>

namespace tt {

// Positiv = gegen den Uhrzeigersinn (in x/y-Mathe-Koordinaten).
float signedArea(const Polyline& polygon);

// Zerlegt ein einfaches (auch konkaves) Polygon in Dreiecke (Ear Clipping).
std::vector<uint32_t> triangulatePolygon(const Polyline& polygon);

Polyline convexHull(Polyline points);

bool pointInPolygon(const Polyline& polygon, glm::vec2 p);

// Verschiebt alle Kanten um d nach innen (d < 0: nach außen). Für kleine d gedacht.
Polyline insetPolygon(const Polyline& polygon, float d);

// Entfernt fast doppelte Nachbarpunkte (auch letzter/erster).
Polyline removeDuplicatePoints(const Polyline& polygon, float epsilon = 0.02f);

} // namespace tt
