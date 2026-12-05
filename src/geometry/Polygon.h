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

// Kürzester Abstand zweier Strecken a-b und c-d
float segmentDistance(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d);
// Einfaches Vieleck: keine Kante schneidet oder berührt eine nicht benachbarte Kante
bool isSimplePolygon(const Polyline& polygon);
// Haben zwei Vielecke eine gemeinsame Fläche (Kanten kreuzen sich oder eins steckt im anderen)?
bool polygonsOverlap(const Polyline& a, const Polyline& b);
// Überschneiden oder berühren sich zwei Vielecke (Abstand höchstens tol)?
bool polygonsTouch(const Polyline& a, const Polyline& b, float tol);
// Entfernt Ecken, an denen die Kante fast gerade weiterläuft (und doppelte Punkte)
Polyline removeCollinearPoints(const Polyline& polygon, float epsilon = 0.02f);

} // namespace tt
