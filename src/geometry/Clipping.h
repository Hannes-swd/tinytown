#pragma once

#include "geometry/Polyline.h"

#include <vector>

namespace tt {

// subject minus clip (beide einfache Polygone, auch konkav).
// Ergebnis: alle Teile von subject, die außerhalb von clip liegen.
// Liegt clip ganz innerhalb von subject (Loch), bleibt subject unverändert.
std::vector<Polyline> polygonDifference(const Polyline& subject, const Polyline& clip);

} // namespace tt
