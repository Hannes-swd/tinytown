#pragma once

#include "geometry/Polyline.h"

#include <glm/glm.hpp>

#include <vector>

namespace tt {

// Gerades Skelett (Straight Skeleton) eines einfachen Vielecks: alle Kanten wandern gleich schnell nach innen.
// Daraus entsteht ein Walmdach, das zu jeder Grundrissform passt (auch schräg und mit Innenecken).
//
// polygon: gegen den Uhrzeigersinn (signedArea > 0), ohne doppelte Punkte.
// faces[i]: Dachfläche über Kante i (polygon[i] -> polygon[i+1]) als Punkte (x, t, y), t = Abstand nach innen.
// false = hat nicht geklappt (sehr verwinkelte Form), dann besser ein Flachdach bauen.
bool straightSkeleton(const Polyline& polygon, std::vector<std::vector<glm::vec3>>& faces);

} // namespace tt
