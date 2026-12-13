#pragma once

#include "geometry/Polyline.h"

#include <vector>

namespace tt {

// subject minus clip (beide einfache Polygone, auch konkav).
// Ergebnis: alle Teile von subject, die außerhalb von clip liegen.
// Liegt clip ganz innerhalb von subject (Loch), bleibt subject unverändert.
// ok (optional): false, wenn sich Wege nicht sauber schließen ließen (sich selbst schneidende oder entartete
// Eingabe); solche Teile fehlen dann im Ergebnis.
std::vector<Polyline> polygonDifference(const Polyline& subject, const Polyline& clip, bool* ok = nullptr);

} // namespace tt
