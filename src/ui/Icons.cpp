#include "ui/Icons.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace tt {

namespace {

constexpr float kPi = 3.14159265f;

// Zeichenstift in Symbol-Koordinaten: x, y in -1..1 (y nach unten), runde Linienenden
struct Pen {
    ImDrawList* d;
    ImVec2 c;
    float h;   // halbe Kantenlänge in Pixeln
    ImU32 col;
    float w;   // Linienstärke in Pixeln

    ImVec2 P(float x, float y) const { return ImVec2(c.x + x * h, c.y + y * h); }
    void dot(float x, float y, float r) const { d->AddCircleFilled(P(x, y), r, col, 12); }
    void cap(float x, float y) const { d->AddCircleFilled(P(x, y), w * 0.5f, col, 8); }

    void line(float x0, float y0, float x1, float y1, float scale = 1.0f) const {
        d->AddLine(P(x0, y0), P(x1, y1), col, w * scale);
        if (scale == 1.0f) {
            cap(x0, y0);
            cap(x1, y1);
        }
    }
    void poly(std::initializer_list<ImVec2> pts, bool closed) const {
        for (const ImVec2& p : pts) {
            d->PathLineTo(P(p.x, p.y));
        }
        d->PathStroke(col, closed ? ImDrawFlags_Closed : ImDrawFlags_None, w);
        if (!closed) {
            cap(pts.begin()->x, pts.begin()->y);
            cap((pts.end() - 1)->x, (pts.end() - 1)->y);
        }
    }
    void fillPoly(std::initializer_list<ImVec2> pts) const {
        for (const ImVec2& p : pts) {
            d->PathLineTo(P(p.x, p.y));
        }
        d->PathFillConvex(col);
    }
    void circle(float x, float y, float r) const { d->AddCircle(P(x, y), r * h, col, 0, w); }
    void fillCircle(float x, float y, float r) const { d->AddCircleFilled(P(x, y), r * h, col, 0); }
    void rect(float x0, float y0, float x1, float y1, float round = 0.0f) const {
        d->AddRect(P(x0, y0), P(x1, y1), col, round * h, 0, w);
    }
    void fillRect(float x0, float y0, float x1, float y1, float round = 0.0f) const {
        d->AddRectFilled(P(x0, y0), P(x1, y1), col, round * h);
    }
    // Bogen um (x, y), Winkel in Grad (0 = rechts, 90 = unten)
    void arc(float x, float y, float r, float a0, float a1, bool closed = false) const {
        d->PathArcTo(P(x, y), r * h, a0 * kPi / 180.0f, a1 * kPi / 180.0f);
        d->PathStroke(col, closed ? ImDrawFlags_Closed : ImDrawFlags_None, w);
    }
    void ellipse(float x, float y, float rx, float ry) const {
        d->AddEllipse(P(x, y), ImVec2(rx * h, ry * h), col, 0.0f, 0, w);
    }
    // Welle über die Breite (Wasser)
    void wave(float y, float amp, float x0 = -0.8f, float x1 = 0.8f) const {
        const int n = 18;
        for (int i = 0; i <= n; ++i) {
            const float t = static_cast<float>(i) / n;
            const float x = x0 + (x1 - x0) * t;
            d->PathLineTo(P(x, y + std::sin(t * 2.0f * kPi * 1.5f) * amp));
        }
        d->PathStroke(col, ImDrawFlags_None, w);
        cap(x0, y);
        cap(x1, y + std::sin(2.0f * kPi * 1.5f) * amp);
    }
    // Stern mit n Zacken (gefüllt)
    void star(float x, float y, float r, int n, float inner) const {
        for (int i = 0; i < n * 2; ++i) {
            const float a = -kPi * 0.5f + static_cast<float>(i) * kPi / n;
            const float rr = (i % 2 == 0) ? r : r * inner;
            d->PathLineTo(P(x + std::cos(a) * rr, y + std::sin(a) * rr));
        }
        d->PathFillConcave(col);
    }
    void arrowUp(float x, float y0, float y1) const { // Spitze bei y0 (oben)
        line(x, y1, x, y0);
        poly({{x - 0.25f, y0 + 0.25f}, {x, y0}, {x + 0.25f, y0 + 0.25f}}, false);
    }
    void arrowDown(float x, float y0, float y1) const { // Spitze bei y1 (unten)
        line(x, y0, x, y1);
        poly({{x - 0.25f, y1 - 0.25f}, {x, y1}, {x + 0.25f, y1 - 0.25f}}, false);
    }
    void tree(float crownY, float crownR) const {
        circle(0.0f, crownY, crownR);
        line(0.0f, crownY + crownR, 0.0f, 0.85f);
    }
    void bushShape() const {
        arc(0.0f, 0.55f, 0.78f, 180.0f, 360.0f);
        line(-0.78f, 0.55f, 0.78f, 0.55f);
        line(0.0f, 0.55f, 0.0f, 0.85f);
    }
    void mountain() const {
        poly({{-0.85f, 0.75f}, {-0.3f, 0.0f}, {0.05f, 0.4f}, {0.35f, 0.05f}, {0.85f, 0.75f}}, true);
    }
};

} // namespace

void drawIcon(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color) {
    const Pen p{draw, center, size * 0.5f, color, std::max(1.6f, size * 0.085f)};
    switch (icon) {
    // ---- Kategorien ----------------------------------------------------------
    case Icon::Select:
        p.poly({{-0.45f, -0.8f}, {-0.45f, 0.5f}, {-0.13f, 0.22f}, {0.1f, 0.72f}, {0.3f, 0.63f}, {0.08f, 0.15f},
                {0.48f, 0.12f}},
               true);
        break;
    case Icon::Road:
        p.line(-0.3f, -0.8f, -0.8f, 0.8f);
        p.line(0.3f, -0.8f, 0.8f, 0.8f);
        p.line(0.0f, -0.7f, 0.0f, -0.45f);
        p.line(0.0f, -0.12f, 0.0f, 0.15f);
        p.line(0.0f, 0.5f, 0.0f, 0.8f);
        break;
    case Icon::House:
        p.poly({{-0.8f, -0.02f}, {0.0f, -0.75f}, {0.8f, -0.02f}}, false);
        p.poly({{-0.55f, -0.25f}, {-0.55f, 0.75f}, {0.55f, 0.75f}, {0.55f, -0.25f}}, false);
        p.poly({{-0.15f, 0.75f}, {-0.15f, 0.3f}, {0.15f, 0.3f}, {0.15f, 0.75f}}, false);
        break;
    case Icon::Civic:
        p.poly({{-0.82f, -0.32f}, {0.0f, -0.82f}, {0.82f, -0.32f}}, true);
        for (float x : {-0.55f, -0.18f, 0.18f, 0.55f}) {
            p.line(x, -0.12f, x, 0.52f);
        }
        p.line(-0.82f, 0.78f, 0.82f, 0.78f);
        break;
    case Icon::Tree:
    case Icon::TreeRound:
        p.tree(-0.28f, 0.52f);
        break;
    case Icon::Mountain:
        p.mountain();
        p.poly({{-0.48f, 0.25f}, {-0.3f, 0.0f}, {-0.12f, 0.25f}}, false);
        break;
    case Icon::Water: {
        // Tropfen
        p.d->PathLineTo(p.P(0.0f, -0.85f));
        p.d->PathArcTo(p.P(0.0f, 0.25f), 0.55f * p.h, -55.0f * kPi / 180.0f, 235.0f * kPi / 180.0f);
        p.d->PathStroke(color, ImDrawFlags_Closed, p.w);
        p.arc(0.0f, 0.25f, 0.3f, 100.0f, 160.0f);
        break;
    }
    case Icon::Demolish:
    case Icon::Trash:
        // Mülltonne: Deckel mit Griff, Tonne nach unten schmaler, drei Rillen
        p.line(-0.72f, -0.5f, 0.72f, -0.5f);
        p.poly({{-0.22f, -0.5f}, {-0.22f, -0.78f}, {0.22f, -0.78f}, {0.22f, -0.5f}}, false);
        p.poly({{-0.55f, -0.32f}, {-0.45f, 0.82f}, {0.45f, 0.82f}, {0.55f, -0.32f}}, false);
        p.line(-0.18f, -0.1f, -0.15f, 0.55f);
        p.line(0.18f, -0.1f, 0.15f, 0.55f);
        break;
    case Icon::View: {
        const int n = 16;
        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 0; i <= n; ++i) {
                const float t = -0.88f + 1.76f * static_cast<float>(i) / n;
                const float y = 0.52f * (1.0f - (t / 0.88f) * (t / 0.88f));
                p.d->PathLineTo(p.P(t, pass == 0 ? -y : y));
            }
            p.d->PathStroke(color, ImDrawFlags_None, p.w);
        }
        p.fillCircle(0.0f, 0.0f, 0.24f);
        break;
    }
    // ---- Transport -----------------------------------------------------------
    case Icon::Alley:
        p.line(-0.28f, -0.85f, -0.28f, 0.85f);
        p.line(0.28f, -0.85f, 0.28f, 0.85f);
        break;
    case Icon::Street:
        p.line(-0.6f, -0.85f, -0.6f, 0.85f);
        p.line(0.6f, -0.85f, 0.6f, 0.85f);
        p.line(0.0f, -0.75f, 0.0f, -0.45f);
        p.line(0.0f, -0.15f, 0.0f, 0.15f);
        p.line(0.0f, 0.45f, 0.0f, 0.75f);
        break;
    case Icon::Avenue:
        p.line(-0.85f, -0.85f, -0.85f, 0.85f);
        p.line(0.85f, -0.85f, 0.85f, 0.85f);
        p.fillRect(-0.09f, -0.85f, 0.09f, 0.85f, 0.05f);
        for (float x : {-0.47f, 0.47f}) {
            p.line(x, -0.7f, x, -0.4f);
            p.line(x, -0.15f, x, 0.15f);
            p.line(x, 0.4f, x, 0.7f);
        }
        break;
    case Icon::StreetWalk: // Straße mit Gehwegkanten außen
        p.line(-0.45f, -0.85f, -0.45f, 0.85f);
        p.line(0.45f, -0.85f, 0.45f, 0.85f);
        p.line(0.0f, -0.6f, 0.0f, -0.3f);
        p.line(0.0f, 0.3f, 0.0f, 0.6f);
        p.fillRect(-0.92f, -0.85f, -0.7f, 0.85f, 0.03f);
        p.fillRect(0.7f, -0.85f, 0.92f, 0.85f, 0.03f);
        break;
    case Icon::AvenueWalk:
        p.line(-0.6f, -0.85f, -0.6f, 0.85f);
        p.line(0.6f, -0.85f, 0.6f, 0.85f);
        p.fillRect(-0.07f, -0.85f, 0.07f, 0.85f, 0.03f);
        p.fillRect(-0.95f, -0.85f, -0.78f, 0.85f, 0.03f);
        p.fillRect(0.78f, -0.85f, 0.95f, 0.85f, 0.03f);
        break;
    case Icon::Footpath: // Gehwegplatten
        p.line(-0.35f, -0.85f, -0.35f, 0.85f);
        p.line(0.35f, -0.85f, 0.35f, 0.85f);
        for (float y : {-0.5f, 0.0f, 0.5f}) {
            p.line(-0.35f, y, 0.35f, y);
        }
        break;
    case Icon::CurveMode: // geschwungene Linie mit runden Punkten
        p.arc(-0.35f, 0.15f, 0.45f, 180.0f, 360.0f);
        p.arc(0.55f, 0.15f, 0.45f, 0.0f, 180.0f);
        p.dot(-0.8f, 0.15f, p.w * 1.1f);
        p.dot(0.1f, 0.15f, p.w * 1.1f);
        break;
    case Icon::CornerMode: // Zickzack mit Ecken
        p.poly({ImVec2(-0.8f, 0.6f), ImVec2(-0.25f, -0.55f), ImVec2(0.25f, 0.55f), ImVec2(0.8f, -0.6f)}, false);
        p.dot(-0.25f, -0.55f, p.w * 1.1f);
        p.dot(0.25f, 0.55f, p.w * 1.1f);
        break;
    case Icon::Plaza: // runder Platz
        p.circle(0.0f, 0.0f, 0.78f);
        p.fillCircle(0.0f, 0.0f, 0.38f);
        break;
    case Icon::Roundabout: // Kreisverkehr mit vier Armen
        p.circle(0.0f, 0.0f, 0.42f);
        p.line(0.0f, -0.42f, 0.0f, -0.9f);
        p.line(0.0f, 0.42f, 0.0f, 0.9f);
        p.line(-0.42f, 0.0f, -0.9f, 0.0f);
        p.line(0.42f, 0.0f, 0.9f, 0.0f);
        p.fillCircle(0.0f, 0.0f, 0.15f);
        break;
    case Icon::StarPlaza: // Sternplatz: Ring mit sechs Strahlen
        p.circle(0.0f, 0.0f, 0.36f);
        for (int k = 0; k < 6; ++k) {
            const float a = 6.2831853f * static_cast<float>(k) / 6.0f;
            p.line(std::cos(a) * 0.36f, std::sin(a) * 0.36f, std::cos(a) * 0.92f, std::sin(a) * 0.92f);
        }
        p.fillCircle(0.0f, 0.0f, 0.13f);
        break;
    // ---- Gebäude -------------------------------------------------------------
    case Icon::Lot: {
        // gestrichelte Fläche mit kleinem Haus
        const float e = 0.82f;
        const float corners[4][2] = {{-e, -e}, {e, -e}, {e, e}, {-e, e}};
        for (int i = 0; i < 4; ++i) {
            const float* a = corners[i];
            const float* b = corners[(i + 1) % 4];
            for (int k = 0; k < 3; ++k) {
                const float t0 = (static_cast<float>(k) * 2.0f + 0.0f) / 5.0f + 0.04f;
                const float t1 = t0 + 0.12f;
                p.line(a[0] + (b[0] - a[0]) * t0, a[1] + (b[1] - a[1]) * t0, a[0] + (b[0] - a[0]) * t1,
                       a[1] + (b[1] - a[1]) * t1);
            }
        }
        p.poly({{-0.42f, 0.0f}, {0.0f, -0.4f}, {0.42f, 0.0f}}, false);
        p.poly({{-0.28f, -0.12f}, {-0.28f, 0.42f}, {0.28f, 0.42f}, {0.28f, -0.12f}}, false);
        break;
    }
    case Icon::Grow:
        p.line(0.0f, 0.82f, 0.0f, -0.15f);
        p.poly({{0.0f, 0.15f}, {-0.3f, 0.1f}, {-0.55f, -0.15f}, {-0.6f, -0.35f}, {-0.3f, -0.3f}, {-0.08f, -0.08f}},
               true);
        p.poly({{0.0f, -0.12f}, {0.3f, -0.17f}, {0.55f, -0.45f}, {0.6f, -0.68f}, {0.3f, -0.62f}, {0.08f, -0.38f}},
               true);
        p.line(-0.5f, 0.82f, 0.5f, 0.82f);
        break;
    case Icon::Palette:
        p.circle(0.0f, 0.0f, 0.8f);
        p.fillCircle(-0.35f, -0.25f, 0.14f);
        p.fillCircle(0.08f, -0.42f, 0.14f);
        p.fillCircle(0.42f, -0.12f, 0.14f);
        p.fillCircle(0.3f, 0.35f, 0.14f);
        p.fillCircle(-0.25f, 0.35f, 0.14f);
        break;
    // ---- Öffentlich ----------------------------------------------------------
    case Icon::Fire:
        p.poly({{0.05f, -0.85f}, {0.32f, -0.45f}, {0.55f, -0.05f}, {0.58f, 0.35f}, {0.4f, 0.65f}, {0.12f, 0.8f},
                {-0.12f, 0.8f}, {-0.4f, 0.65f}, {-0.58f, 0.35f}, {-0.52f, -0.02f}, {-0.32f, -0.28f}, {-0.2f, 0.02f},
                {-0.06f, -0.35f}},
               true);
        p.poly({{0.0f, 0.78f}, {-0.2f, 0.55f}, {-0.12f, 0.25f}, {0.02f, 0.05f}, {0.18f, 0.32f}, {0.2f, 0.58f}}, false);
        break;
    case Icon::Hospital:
        p.rect(-0.78f, -0.78f, 0.78f, 0.78f, 0.25f);
        p.fillRect(-0.11f, -0.42f, 0.11f, 0.42f);
        p.fillRect(-0.42f, -0.11f, 0.42f, 0.11f);
        break;
    case Icon::School:
        p.poly({{-0.88f, -0.22f}, {0.0f, -0.62f}, {0.88f, -0.22f}, {0.0f, 0.18f}}, true);
        p.poly({{-0.48f, -0.02f}, {-0.48f, 0.42f}, {0.0f, 0.62f}, {0.48f, 0.42f}, {0.48f, -0.02f}}, false);
        p.line(0.88f, -0.22f, 0.88f, 0.42f);
        break;
    case Icon::Police:
        p.poly({{0.0f, -0.88f}, {0.72f, -0.58f}, {0.66f, 0.15f}, {0.0f, 0.88f}, {-0.66f, 0.15f}, {-0.72f, -0.58f}},
               true);
        p.star(0.0f, -0.02f, 0.34f, 5, 0.45f);
        break;
    case Icon::TownHall:
        p.poly({{-0.82f, -0.05f}, {-0.82f, 0.8f}, {0.82f, 0.8f}, {0.82f, -0.05f}}, true);
        p.poly({{-0.25f, -0.05f}, {-0.25f, -0.55f}, {0.25f, -0.55f}, {0.25f, -0.05f}}, false);
        p.poly({{-0.34f, -0.55f}, {0.0f, -0.88f}, {0.34f, -0.55f}}, false);
        p.circle(0.0f, -0.3f, 0.11f);
        p.poly({{-0.15f, 0.8f}, {-0.15f, 0.45f}, {0.15f, 0.45f}, {0.15f, 0.8f}}, false);
        p.line(-0.55f, 0.2f, -0.55f, 0.45f);
        p.line(0.55f, 0.2f, 0.55f, 0.45f);
        break;
    case Icon::Church:
        p.poly({{-0.6f, 0.82f}, {-0.6f, 0.0f}, {0.0f, -0.45f}, {0.6f, 0.0f}, {0.6f, 0.82f}}, true);
        p.line(0.0f, -0.45f, 0.0f, -0.9f);
        p.line(-0.17f, -0.72f, 0.17f, -0.72f);
        p.poly({{-0.17f, 0.82f}, {-0.17f, 0.45f}, {0.0f, 0.3f}, {0.17f, 0.45f}, {0.17f, 0.82f}}, false);
        break;
    case Icon::Library:
        p.rect(-0.75f, -0.55f, -0.38f, 0.78f, 0.06f);
        p.rect(-0.3f, -0.78f, 0.07f, 0.78f, 0.06f);
        p.line(-0.75f, -0.3f, -0.38f, -0.3f);
        p.line(-0.3f, -0.5f, 0.07f, -0.5f);
        p.poly({{0.2f, -0.52f}, {0.52f, -0.62f}, {0.85f, 0.68f}, {0.53f, 0.78f}}, true);
        break;
    case Icon::Museum:
        p.arc(0.0f, -0.18f, 0.48f, 180.0f, 360.0f);
        p.line(-0.8f, -0.18f, 0.8f, -0.18f);
        p.line(0.0f, -0.66f, 0.0f, -0.85f);
        for (float x : {-0.52f, -0.17f, 0.17f, 0.52f}) {
            p.line(x, 0.0f, x, 0.55f);
        }
        p.line(-0.82f, 0.78f, 0.82f, 0.78f);
        break;
    // ---- Natur ---------------------------------------------------------------
    case Icon::TreeOak:
        p.ellipse(0.0f, -0.25f, 0.75f, 0.5f);
        p.line(0.0f, 0.25f, 0.0f, 0.85f);
        p.line(0.0f, 0.45f, 0.28f, 0.2f);
        break;
    case Icon::Poplar:
        p.ellipse(0.0f, -0.18f, 0.32f, 0.7f);
        p.line(0.0f, 0.52f, 0.0f, 0.88f);
        break;
    case Icon::Conifer:
        p.poly({{0.0f, -0.88f}, {0.35f, -0.38f}, {0.2f, -0.38f}, {0.55f, 0.12f}, {0.35f, 0.12f}, {0.7f, 0.6f},
                {-0.7f, 0.6f}, {-0.35f, 0.12f}, {-0.55f, 0.12f}, {-0.2f, -0.38f}, {-0.35f, -0.38f}},
               true);
        p.line(0.0f, 0.6f, 0.0f, 0.88f);
        break;
    case Icon::Fir:
        p.poly({{0.0f, -0.9f}, {0.42f, 0.6f}, {-0.42f, 0.6f}}, true);
        p.line(0.0f, 0.6f, 0.0f, 0.88f);
        break;
    case Icon::Bush:
        p.bushShape();
        break;
    case Icon::BerryBush:
        p.bushShape();
        {
            const ImU32 red = IM_COL32(224, 72, 66, 255);
            for (const ImVec2 b : {ImVec2(-0.35f, 0.15f), ImVec2(0.12f, -0.05f), ImVec2(0.4f, 0.28f)}) {
                draw->AddCircleFilled(p.P(b.x, b.y), 0.12f * p.h, red, 12);
            }
        }
        break;
    case Icon::Lamp:
        p.line(0.0f, 0.85f, 0.0f, -0.32f);
        p.poly({{-0.25f, -0.32f}, {0.25f, -0.32f}, {0.18f, -0.72f}, {-0.18f, -0.72f}}, true);
        p.line(-0.3f, -0.78f, 0.3f, -0.78f);
        p.line(-0.32f, 0.85f, 0.32f, 0.85f);
        break;
    // ---- Gelände -------------------------------------------------------------
    case Icon::Raise:
        p.mountain();
        p.arrowUp(0.6f, -0.85f, -0.2f);
        break;
    case Icon::Lower:
        p.mountain();
        p.arrowDown(0.6f, -0.85f, -0.2f);
        break;
    case Icon::BrushSmall:
        p.fillCircle(0.0f, 0.0f, 0.24f);
        break;
    case Icon::BrushMedium:
        p.fillCircle(0.0f, 0.0f, 0.46f);
        break;
    case Icon::BrushLarge:
        p.fillCircle(0.0f, 0.0f, 0.72f);
        break;
    // ---- Wasser --------------------------------------------------------------
    case Icon::Creek:
        p.wave(0.0f, 0.16f, -0.6f, 0.6f);
        break;
    case Icon::River:
        p.wave(-0.22f, 0.16f);
        p.wave(0.22f, 0.16f);
        break;
    case Icon::Stream:
        p.wave(-0.45f, 0.15f);
        p.wave(0.0f, 0.15f);
        p.wave(0.45f, 0.15f);
        break;
    case Icon::Fill:
        // Schaufel
        p.line(0.78f, -0.78f, 0.02f, -0.02f);
        p.line(0.6f, -0.95f, 0.95f, -0.6f);
        p.poly({{0.13f, 0.23f}, {-0.23f, -0.13f}, {-0.62f, 0.26f}, {-0.68f, 0.68f}, {-0.26f, 0.62f}}, true);
        break;
    // ---- Ansicht -------------------------------------------------------------
    case Icon::Dream:
        p.star(-0.15f, 0.12f, 0.68f, 4, 0.3f);
        p.star(0.58f, -0.55f, 0.3f, 4, 0.3f);
        break;
    case Icon::Realistic:
        p.rect(-0.85f, -0.45f, 0.85f, 0.65f, 0.15f);
        p.poly({{-0.35f, -0.45f}, {-0.2f, -0.7f}, {0.2f, -0.7f}, {0.35f, -0.45f}}, false);
        p.circle(0.0f, 0.1f, 0.32f);
        break;
    case Icon::Sun:
        p.circle(0.0f, 0.0f, 0.36f);
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * kPi / 4.0f;
            p.line(std::cos(a) * 0.6f, std::sin(a) * 0.6f, std::cos(a) * 0.85f, std::sin(a) * 0.85f);
        }
        break;
    case Icon::Moon:
        p.d->PathArcTo(p.P(0.0f, 0.0f), 0.72f * p.h, 50.0f * kPi / 180.0f, 310.0f * kPi / 180.0f);
        p.d->PathArcTo(p.P(0.82f, 0.0f), 0.66f * p.h, 237.0f * kPi / 180.0f, 123.0f * kPi / 180.0f);
        p.d->PathStroke(color, ImDrawFlags_Closed, p.w);
        break;
    case Icon::Play:
        p.fillPoly({{-0.38f, -0.62f}, {0.62f, 0.0f}, {-0.38f, 0.62f}});
        break;
    case Icon::Pause:
        p.fillRect(-0.48f, -0.6f, -0.14f, 0.6f, 0.08f);
        p.fillRect(0.14f, -0.6f, 0.48f, 0.6f, 0.08f);
        break;
    case Icon::Fast:
        p.fillPoly({{-0.85f, -0.55f}, {0.0f, 0.0f}, {-0.85f, 0.55f}});
        p.fillPoly({{0.0f, -0.55f}, {0.85f, 0.0f}, {0.0f, 0.55f}});
        break;
    case Icon::Snow:
        for (int i = 0; i < 3; ++i) {
            const float a = static_cast<float>(i) * kPi / 3.0f + kPi * 0.5f;
            const float cx = std::cos(a);
            const float sy = std::sin(a);
            p.line(-cx * 0.85f, -sy * 0.85f, cx * 0.85f, sy * 0.85f);
            for (float s : {-1.0f, 1.0f}) {
                const float bx = cx * 0.55f * s;
                const float by = sy * 0.55f * s;
                const float b1 = a + kPi * (s > 0 ? 0.0f : 1.0f);
                p.line(bx, by, bx + std::cos(b1 + 0.7f) * 0.25f, by + std::sin(b1 + 0.7f) * 0.25f);
                p.line(bx, by, bx + std::cos(b1 - 0.7f) * 0.25f, by + std::sin(b1 - 0.7f) * 0.25f);
            }
        }
        break;
    case Icon::Help:
        p.circle(0.0f, 0.0f, 0.82f);
        p.arc(0.0f, -0.2f, 0.26f, 190.0f, 400.0f);
        p.line(0.2f, -0.03f, 0.0f, 0.15f);
        p.line(0.0f, 0.15f, 0.0f, 0.25f);
        p.fillCircle(0.0f, 0.48f, 0.09f);
        break;
    // ---- Hausfenster ---------------------------------------------------------
    case Icon::Close:
        p.line(-0.5f, -0.5f, 0.5f, 0.5f);
        p.line(0.5f, -0.5f, -0.5f, 0.5f);
        break;
    case Icon::Form:
        p.poly({{0.0f, -0.82f}, {0.72f, -0.42f}, {0.72f, 0.42f}, {0.0f, 0.82f}, {-0.72f, 0.42f}, {-0.72f, -0.42f}},
               true);
        p.poly({{-0.72f, -0.42f}, {0.0f, 0.0f}, {0.72f, -0.42f}}, false);
        p.line(0.0f, 0.0f, 0.0f, 0.82f);
        break;
    case Icon::Window:
        p.rect(-0.62f, -0.78f, 0.62f, 0.68f, 0.06f);
        p.line(0.0f, -0.78f, 0.0f, 0.68f);
        p.line(-0.62f, -0.08f, 0.62f, -0.08f);
        p.line(-0.82f, 0.82f, 0.82f, 0.82f);
        break;
    case Icon::Deco:
        for (int i = 0; i < 5; ++i) {
            const float a = -kPi * 0.5f + static_cast<float>(i) * 2.0f * kPi / 5.0f;
            p.circle(std::cos(a) * 0.36f, -0.32f + std::sin(a) * 0.36f, 0.2f);
        }
        p.fillCircle(0.0f, -0.32f, 0.12f);
        p.line(0.0f, 0.12f, 0.0f, 0.88f);
        p.poly({{0.0f, 0.62f}, {0.22f, 0.38f}, {0.48f, 0.34f}}, false);
        break;
    case Icon::Roof:
        p.poly({{-0.88f, 0.45f}, {0.0f, -0.45f}, {0.88f, 0.45f}}, true);
        p.poly({{0.38f, -0.06f}, {0.38f, -0.62f}, {0.6f, -0.62f}, {0.6f, 0.17f}}, false);
        p.poly({{-0.6f, 0.45f}, {-0.6f, 0.82f}, {0.6f, 0.82f}, {0.6f, 0.45f}}, false);
        break;
    case Icon::Upgrade:
        p.rect(-0.78f, 0.22f, 0.22f, 0.8f, 0.06f);
        p.rect(-0.78f, -0.36f, 0.22f, 0.22f, 0.06f);
        p.arrowUp(0.62f, -0.82f, 0.8f);
        break;
    case Icon::Floors:
        p.rect(-0.72f, -0.8f, 0.72f, 0.8f, 0.08f);
        p.line(-0.72f, -0.27f, 0.72f, -0.27f);
        p.line(-0.72f, 0.27f, 0.72f, 0.27f);
        break;
    case Icon::Height:
        p.line(0.0f, -0.78f, 0.0f, 0.78f);
        p.poly({{-0.26f, -0.52f}, {0.0f, -0.78f}, {0.26f, -0.52f}}, false);
        p.poly({{-0.26f, 0.52f}, {0.0f, 0.78f}, {0.26f, 0.52f}}, false);
        p.line(-0.5f, -0.92f, 0.5f, -0.92f);
        p.line(-0.5f, 0.92f, 0.5f, 0.92f);
        break;
    case Icon::Area:
        p.rect(-0.75f, -0.75f, 0.75f, 0.75f, 0.1f);
        p.line(-0.75f, 0.0f, 0.75f, 0.0f, 0.6f);
        p.line(0.0f, -0.75f, 0.0f, 0.75f, 0.6f);
        break;
    case Icon::Up:
        p.poly({{-0.55f, 0.28f}, {0.0f, -0.28f}, {0.55f, 0.28f}}, false);
        break;
    case Icon::Down:
        p.poly({{-0.55f, -0.28f}, {0.0f, 0.28f}, {0.55f, -0.28f}}, false);
        break;
    // ---- Hausfenster-Seiten --------------------------------------------------
    case Icon::Plus:
        p.line(0.0f, -0.6f, 0.0f, 0.6f);
        p.line(-0.6f, 0.0f, 0.6f, 0.0f);
        break;
    case Icon::Minus:
        p.line(-0.6f, 0.0f, 0.6f, 0.0f);
        break;
    case Icon::NewBlock:
        p.poly({{-0.18f, -0.35f}, {0.29f, -0.09f}, {0.29f, 0.45f}, {-0.18f, 0.71f}, {-0.65f, 0.45f}, {-0.65f, -0.09f}},
               true);
        p.poly({{-0.65f, -0.09f}, {-0.18f, 0.18f}, {0.29f, -0.09f}}, false);
        p.line(-0.18f, 0.18f, -0.18f, 0.71f);
        p.line(0.58f, -0.88f, 0.58f, -0.28f);
        p.line(0.28f, -0.58f, 0.88f, -0.58f);
        break;
    case Icon::Attach:
        p.rect(-0.82f, -0.45f, 0.05f, 0.8f, 0.06f);
        p.fillRect(0.18f, 0.0f, 0.82f, 0.8f, 0.06f);
        p.line(0.5f, -0.75f, 0.5f, -0.25f);
        p.line(0.25f, -0.5f, 0.75f, -0.5f);
        break;
    case Icon::Cut:
        p.line(-0.3f, 0.3f, 0.55f, -0.8f);
        p.line(0.3f, 0.3f, -0.55f, -0.8f);
        p.circle(-0.45f, 0.52f, 0.24f);
        p.circle(0.45f, 0.52f, 0.24f);
        break;
    case Icon::Save:
        // Diskette: Gehäuse mit abgeschrägter Ecke, Schieber oben, Etikett unten
        p.poly({{-0.75f, -0.75f}, {0.5f, -0.75f}, {0.75f, -0.5f}, {0.75f, 0.75f}, {-0.75f, 0.75f}}, true);
        p.poly({{-0.4f, -0.75f}, {-0.4f, -0.32f}, {0.32f, -0.32f}, {0.32f, -0.75f}}, false);
        p.rect(-0.45f, 0.12f, 0.45f, 0.75f, 0.04f);
        break;
    case Icon::Load:
        // offener Ordner
        p.poly({{-0.85f, 0.7f}, {-0.85f, -0.62f}, {-0.35f, -0.62f}, {-0.2f, -0.42f}, {0.55f, -0.42f}, {0.55f, -0.12f}},
               false);
        p.poly({{-0.85f, 0.7f}, {-0.55f, -0.12f}, {0.88f, -0.12f}, {0.58f, 0.7f}}, true);
        break;
    case Icon::NewCity:
        // leere Landschaft mit Funkeln
        p.line(-0.85f, 0.7f, 0.85f, 0.7f);
        p.poly({{-0.85f, 0.7f}, {-0.35f, 0.25f}, {0.0f, 0.5f}, {0.4f, 0.15f}, {0.85f, 0.7f}}, false);
        p.star(0.35f, -0.45f, 0.42f, 4, 0.32f);
        break;
    case Icon::Check:
        p.poly({{-0.62f, 0.02f}, {-0.2f, 0.45f}, {0.65f, -0.45f}}, false);
        break;
    case Icon::Lanes1:
    case Icon::Lanes2:
    case Icon::Lanes3: {
        // Fahrbahn mit Pfeilen: so viele Spuren je Richtung
        const int n = icon == Icon::Lanes1 ? 1 : icon == Icon::Lanes2 ? 2 : 3;
        p.line(-0.82f, -0.85f, -0.82f, 0.85f);
        p.line(0.82f, -0.85f, 0.82f, 0.85f);
        for (int i = 0; i < n; ++i) {
            const float x = n == 1 ? 0.0f : -0.42f + 0.84f * static_cast<float>(i) / static_cast<float>(n - 1);
            p.line(x, 0.6f, x, -0.45f);
            p.fillPoly({{x - 0.2f, -0.35f}, {x, -0.7f}, {x + 0.2f, -0.35f}});
        }
        break;
    }
    case Icon::OneWay:
        // blaues Einbahn-Schild: Rechteck mit Pfeil
        p.rect(-0.88f, -0.48f, 0.88f, 0.48f, 0.12f);
        p.line(-0.58f, 0.0f, 0.3f, 0.0f);
        p.fillPoly({{0.18f, -0.28f}, {0.62f, 0.0f}, {0.18f, 0.28f}});
        break;
    case Icon::Reverse:
        p.line(-0.7f, -0.35f, 0.45f, -0.35f);
        p.fillPoly({{0.35f, -0.6f}, {0.8f, -0.35f}, {0.35f, -0.1f}});
        p.line(0.7f, 0.35f, -0.45f, 0.35f);
        p.fillPoly({{-0.35f, 0.1f}, {-0.8f, 0.35f}, {-0.35f, 0.6f}});
        break;
    case Icon::RuleRight:
        // Kreuzung, von rechts kommt der mit Vorfahrt
        p.line(-0.85f, 0.0f, 0.85f, 0.0f);
        p.line(0.0f, -0.85f, 0.0f, 0.85f);
        p.fillCircle(0.0f, 0.0f, 0.16f);
        p.fillPoly({{0.85f, -0.32f}, {0.85f, 0.32f}, {0.38f, 0.0f}});
        break;
    case Icon::RulePriority:
        // Vorfahrtstraße: Raute in der Raute
        p.poly({{0.0f, -0.88f}, {0.88f, 0.0f}, {0.0f, 0.88f}, {-0.88f, 0.0f}}, true);
        p.fillPoly({{0.0f, -0.45f}, {0.45f, 0.0f}, {0.0f, 0.45f}, {-0.45f, 0.0f}});
        break;
    case Icon::RuleLight:
        p.rect(-0.36f, -0.88f, 0.36f, 0.88f, 0.28f);
        p.fillCircle(0.0f, -0.48f, 0.17f);
        p.circle(0.0f, 0.0f, 0.17f);
        p.circle(0.0f, 0.48f, 0.17f);
        break;
    case Icon::RuleStop: {
        // Achteck mit Querbalken
        ImVec2 pts[8];
        for (int i = 0; i < 8; ++i) {
            const float a = kPi / 8.0f + static_cast<float>(i) * kPi / 4.0f;
            pts[i] = ImVec2(std::cos(a) * 0.86f, std::sin(a) * 0.86f);
        }
        p.poly({pts[0], pts[1], pts[2], pts[3], pts[4], pts[5], pts[6], pts[7]}, true);
        p.fillRect(-0.5f, -0.14f, 0.5f, 0.14f, 0.05f);
        break;
    }
    case Icon::Movements:
        // Fahrwege: Pfeil gabelt sich (links, geradeaus, rechts)
        p.line(0.0f, 0.85f, 0.0f, 0.05f);
        p.line(0.0f, 0.05f, 0.0f, -0.55f);
        p.line(0.0f, 0.05f, -0.55f, -0.45f);
        p.line(0.0f, 0.05f, 0.55f, -0.45f);
        p.fillPoly({{-0.18f, -0.5f}, {0.0f, -0.85f}, {0.18f, -0.5f}});
        p.fillPoly({{-0.42f, -0.68f}, {-0.78f, -0.7f}, {-0.66f, -0.36f}});
        p.fillPoly({{0.42f, -0.68f}, {0.78f, -0.7f}, {0.66f, -0.36f}});
        break;
    case Icon::Reset:
        p.arc(0.0f, 0.0f, 0.6f, 30.0f, 300.0f);
        p.poly({{0.2f, -0.8f}, {0.3f, -0.52f}, {0.0f, -0.47f}}, false);
        break;
    case Icon::Split:
        p.rect(-0.85f, -0.5f, -0.2f, 0.5f, 0.06f);
        p.rect(0.2f, -0.5f, 0.85f, 0.5f, 0.06f);
        p.line(0.0f, -0.85f, 0.0f, -0.62f);
        p.line(0.0f, 0.62f, 0.0f, 0.85f);
        break;
    case Icon::WinTall:
        p.rect(-0.38f, -0.82f, 0.38f, 0.82f, 0.06f);
        p.line(0.0f, -0.82f, 0.0f, 0.82f);
        p.line(-0.38f, -0.2f, 0.38f, -0.2f);
        break;
    case Icon::WinSmall:
        p.rect(-0.45f, -0.45f, 0.45f, 0.45f, 0.06f);
        p.line(0.0f, -0.45f, 0.0f, 0.45f);
        p.line(-0.45f, 0.0f, 0.45f, 0.0f);
        break;
    case Icon::WinArch:
        p.d->PathLineTo(p.P(-0.42f, 0.82f));
        p.d->PathArcTo(p.P(0.0f, -0.3f), 0.42f * p.h, kPi, 2.0f * kPi);
        p.d->PathLineTo(p.P(0.42f, 0.82f));
        p.d->PathStroke(color, ImDrawFlags_Closed, p.w);
        p.line(0.0f, -0.72f, 0.0f, 0.82f);
        p.line(-0.42f, 0.0f, 0.42f, 0.0f);
        break;
    case Icon::Door:
        p.rect(-0.42f, -0.85f, 0.42f, 0.82f, 0.06f);
        p.fillCircle(0.2f, 0.08f, 0.08f);
        p.line(-0.65f, 0.85f, 0.65f, 0.85f);
        break;
    case Icon::Shutters:
        p.rect(-0.28f, -0.62f, 0.28f, 0.62f, 0.04f);
        for (float s : {-1.0f, 1.0f}) {
            p.rect(s * 0.42f - (s > 0 ? 0.0f : 0.35f), -0.62f, s * 0.42f + (s > 0 ? 0.35f : 0.0f), 0.62f, 0.04f);
            for (float y : {-0.3f, 0.0f, 0.3f}) {
                p.line(s * 0.5f, y, s * 0.69f, y, 0.6f);
            }
        }
        break;
    case Icon::Flowerbox:
        p.poly({{-0.78f, 0.2f}, {0.78f, 0.2f}, {0.6f, 0.78f}, {-0.6f, 0.78f}}, true);
        for (const ImVec2 f : {ImVec2(-0.42f, -0.25f), ImVec2(0.0f, -0.5f), ImVec2(0.42f, -0.25f)}) {
            p.line(f.x, f.y + 0.15f, f.x, 0.2f);
            p.circle(f.x, f.y, 0.15f);
        }
        break;
    case Icon::Balcony:
        p.line(-0.88f, 0.3f, 0.88f, 0.3f);
        p.line(-0.88f, -0.3f, 0.88f, -0.3f);
        for (float x : {-0.88f, -0.44f, 0.0f, 0.44f, 0.88f}) {
            p.line(x, -0.3f, x, 0.3f);
        }
        p.line(-0.5f, 0.3f, -0.3f, 0.7f);
        p.line(0.5f, 0.3f, 0.3f, 0.7f);
        break;
    case Icon::Brush:
        p.line(0.8f, -0.8f, 0.12f, -0.12f);
        p.d->AddLine(p.P(0.12f, -0.12f), p.P(-0.08f, 0.08f), color, p.w * 2.2f);
        p.fillPoly({{-0.16f, -0.02f}, {0.02f, 0.16f}, {-0.35f, 0.62f}, {-0.7f, 0.7f}, {-0.62f, 0.35f}});
        break;
    case Icon::IvyGrow: {
        const int n = 16;
        for (int i = 0; i <= n; ++i) {
            const float t = static_cast<float>(i) / n;
            p.d->PathLineTo(p.P(std::sin(t * kPi * 2.0f) * 0.22f, 0.85f - t * 1.7f));
        }
        p.d->PathStroke(color, ImDrawFlags_None, p.w);
        p.fillCircle(-0.45f, 0.45f, 0.2f);
        p.fillCircle(0.45f, 0.0f, 0.2f);
        p.fillCircle(-0.42f, -0.45f, 0.18f);
        break;
    }
    case Icon::Icicles:
        p.line(-0.88f, -0.65f, 0.88f, -0.65f);
        p.poly({{-0.72f, -0.65f}, {-0.55f, 0.3f}, {-0.38f, -0.65f}}, false);
        p.poly({{-0.22f, -0.65f}, {-0.02f, 0.82f}, {0.18f, -0.65f}}, false);
        p.poly({{0.32f, -0.65f}, {0.48f, 0.1f}, {0.64f, -0.65f}}, false);
        break;
    case Icon::Eraser:
        p.poly({{-0.25f, -0.6f}, {0.6f, 0.25f}, {0.15f, 0.7f}, {-0.7f, -0.15f}}, true);
        p.line(0.09f, -0.26f, -0.36f, 0.19f);
        p.line(0.0f, 0.88f, 0.85f, 0.88f);
        break;
    case Icon::Auto:
        p.line(-0.75f, 0.75f, 0.22f, -0.22f);
        p.star(0.45f, -0.45f, 0.42f, 4, 0.32f);
        p.star(-0.5f, -0.45f, 0.18f, 4, 0.32f);
        break;
    case Icon::RoofGable:
        p.poly({{-0.88f, 0.15f}, {0.0f, -0.72f}, {0.88f, 0.15f}}, true);
        p.poly({{-0.6f, 0.15f}, {-0.6f, 0.82f}, {0.6f, 0.82f}, {0.6f, 0.15f}}, false);
        break;
    case Icon::RoofHip:
        p.poly({{-0.88f, 0.15f}, {-0.35f, -0.55f}, {0.35f, -0.55f}, {0.88f, 0.15f}}, true);
        p.poly({{-0.6f, 0.15f}, {-0.6f, 0.82f}, {0.6f, 0.82f}, {0.6f, 0.15f}}, false);
        break;
    case Icon::RoofMansard:
        p.poly({{-0.88f, 0.15f}, {-0.7f, -0.32f}, {-0.32f, -0.65f}, {0.32f, -0.65f}, {0.7f, -0.32f}, {0.88f, 0.15f}}, true);
        p.poly({{-0.6f, 0.15f}, {-0.6f, 0.82f}, {0.6f, 0.82f}, {0.6f, 0.15f}}, false);
        break;
    case Icon::RoofFlat:
        p.rect(-0.65f, -0.25f, 0.65f, 0.82f, 0.04f);
        p.line(-0.82f, -0.4f, 0.82f, -0.4f);
        break;
    case Icon::RoofStepped:
        p.poly({{-0.6f, 0.82f}, {-0.6f, -0.1f}, {-0.4f, -0.1f}, {-0.4f, -0.35f}, {-0.2f, -0.35f}, {-0.2f, -0.62f},
                {0.2f, -0.62f}, {0.2f, -0.35f}, {0.4f, -0.35f}, {0.4f, -0.1f}, {0.6f, -0.1f}, {0.6f, 0.82f}},
               true);
        break;
    case Icon::RidgeAlong:
        p.rect(-0.85f, -0.55f, 0.85f, 0.55f, 0.06f);
        p.d->AddLine(p.P(-0.85f, 0.0f), p.P(0.85f, 0.0f), color, p.w * 1.8f);
        break;
    case Icon::RidgeAcross:
        p.rect(-0.85f, -0.55f, 0.85f, 0.55f, 0.06f);
        p.d->AddLine(p.P(0.0f, -0.55f), p.P(0.0f, 0.55f), color, p.w * 1.8f);
        break;
    case Icon::Dormer:
        p.poly({{-0.45f, 0.78f}, {-0.45f, 0.0f}, {0.0f, -0.45f}, {0.45f, 0.0f}, {0.45f, 0.78f}}, true);
        p.rect(-0.2f, 0.15f, 0.2f, 0.55f, 0.03f);
        p.line(-0.88f, 0.78f, 0.88f, 0.78f);
        break;
    case Icon::Chimney:
        p.line(-0.85f, 0.75f, 0.85f, 0.0f);
        p.poly({{0.05f, 0.36f}, {0.05f, -0.55f}, {0.45f, -0.55f}, {0.45f, 0.19f}}, false);
        p.line(-0.02f, -0.55f, 0.52f, -0.55f);
        p.circle(0.3f, -0.82f, 0.1f);
        break;
    case Icon::Skylight:
        p.poly({{-0.62f, 0.2f}, {0.38f, -0.52f}, {0.62f, -0.1f}, {-0.38f, 0.62f}}, true);
        p.line(-0.12f, -0.16f, 0.12f, 0.26f);
        p.line(-0.5f, 0.41f, 0.5f, -0.31f);
        break;
    // ---- Versorgung ----------------------------------------------------------
    case Icon::Utility:
    case Icon::Bolt:
        // Blitz
        p.poly({{0.18f, -0.88f}, {-0.48f, 0.12f}, {-0.02f, 0.12f}, {-0.2f, 0.88f}, {0.48f, -0.16f}, {0.02f, -0.16f}}, true);
        break;
    case Icon::Drop:
        p.d->PathLineTo(p.P(0.0f, -0.85f));
        p.d->PathArcTo(p.P(0.0f, 0.25f), 0.55f * p.h, -55.0f * kPi / 180.0f, 235.0f * kPi / 180.0f);
        p.d->PathFillConvex(p.col);
        break;
    case Icon::PowerCoal:
        // Halle mit Sheddach und zwei Schornsteinen, Rauch
        p.poly({{-0.85f, 0.8f}, {-0.85f, 0.05f}, {-0.45f, 0.3f}, {-0.45f, 0.05f}, {-0.05f, 0.3f}, {-0.05f, 0.05f},
                {0.3f, 0.3f}, {0.3f, 0.8f}},
               true);
        p.poly({{0.42f, 0.8f}, {0.42f, -0.45f}, {0.62f, -0.45f}, {0.62f, 0.8f}}, false);
        p.line(0.3f, 0.8f, 0.85f, 0.8f);
        p.circle(0.62f, -0.7f, 0.12f);
        p.circle(0.85f, -0.85f, 0.08f);
        break;
    case Icon::PowerWind:
        p.line(0.0f, -0.25f, 0.0f, 0.85f);
        p.line(-0.35f, 0.85f, 0.35f, 0.85f);
        p.circle(0.0f, -0.3f, 0.09f);
        p.line(0.0f, -0.39f, 0.08f, -0.9f);
        p.line(0.08f, -0.25f, 0.55f, 0.0f);
        p.line(-0.08f, -0.25f, -0.52f, 0.02f);
        break;
    case Icon::PowerSolar:
        p.poly({{-0.85f, 0.25f}, {-0.45f, -0.55f}, {0.85f, -0.55f}, {0.45f, 0.25f}}, true);
        p.line(-0.65f, -0.15f, 0.65f, -0.15f);
        p.line(-0.05f, -0.55f, -0.25f, 0.25f);
        p.line(0.4f, -0.55f, 0.2f, 0.25f);
        p.line(0.0f, 0.25f, 0.0f, 0.8f);
        p.line(-0.4f, 0.8f, 0.4f, 0.8f);
        break;
    case Icon::WaterTower:
        p.poly({{-0.55f, -0.55f}, {0.0f, -0.88f}, {0.55f, -0.55f}}, true);
        p.rect(-0.55f, -0.55f, 0.55f, 0.0f, 0.1f);
        p.line(-0.25f, 0.0f, -0.35f, 0.85f);
        p.line(0.25f, 0.0f, 0.35f, 0.85f);
        p.line(-0.3f, 0.42f, 0.3f, 0.42f);
        break;
    case Icon::Recycle: {
        // drei Pfeile im Kreis
        for (int i = 0; i < 3; ++i) {
            const float a0 = -90.0f + 120.0f * static_cast<float>(i) + 18.0f;
            const float a1 = a0 + 84.0f;
            p.arc(0.0f, 0.0f, 0.68f, a0, a1);
            const float a = a1 * kPi / 180.0f;
            const float x = std::cos(a) * 0.68f;
            const float y = std::sin(a) * 0.68f;
            const float tx = -std::sin(a);
            const float ty = std::cos(a);
            p.fillPoly({{x + tx * 0.22f, y + ty * 0.22f}, {x - ty * 0.2f, y + tx * 0.2f}, {x + ty * 0.2f, y - tx * 0.2f}});
        }
        break;
    }
    case Icon::PowerLine:
        // Mast mit Querträger und durchhängenden Kabeln
        p.line(-0.45f, -0.6f, -0.45f, 0.85f);
        p.line(-0.8f, -0.5f, -0.1f, -0.5f);
        p.arc(0.2f, -1.15f, 0.8f, 62.0f, 118.0f);
        p.line(0.48f, -0.62f, 0.48f, 0.85f);
        p.line(0.2f, -0.5f, 0.82f, -0.5f);
        break;
    case Icon::WaterPipe:
        p.line(-0.88f, -0.1f, 0.35f, -0.1f);
        p.line(-0.88f, 0.25f, 0.1f, 0.25f);
        p.arc(0.35f, 0.25f, 0.35f, 270.0f, 360.0f);
        p.line(0.1f, 0.25f, 0.1f, 0.4f);
        p.line(0.7f, 0.25f, 0.7f, 0.4f);
        p.line(-0.05f, 0.4f, 0.85f, 0.4f);
        p.fillCircle(0.4f, 0.72f, 0.1f);
        break;
    case Icon::Overlay:
        // zwei übereinanderliegende Ebenen
        p.poly({{0.0f, -0.8f}, {0.85f, -0.35f}, {0.0f, 0.1f}, {-0.85f, -0.35f}}, true);
        p.poly({{-0.85f, 0.05f}, {0.0f, 0.5f}, {0.85f, 0.05f}}, false);
        p.poly({{-0.85f, 0.4f}, {0.0f, 0.85f}, {0.85f, 0.4f}}, false);
        break;
    case Icon::Smile:
        p.circle(0.0f, 0.0f, 0.82f);
        p.dot(-0.3f, -0.22f, p.w * 0.9f);
        p.dot(0.3f, -0.22f, p.w * 0.9f);
        p.arc(0.0f, 0.02f, 0.45f, 25.0f, 155.0f);
        break;
    case Icon::Frown:
        p.circle(0.0f, 0.0f, 0.82f);
        p.dot(-0.3f, -0.22f, p.w * 0.9f);
        p.dot(0.3f, -0.22f, p.w * 0.9f);
        p.arc(0.0f, 0.62f, 0.4f, 215.0f, 325.0f);
        break;
    case Icon::People:
        // zwei Personen (Kopf + Schultern)
        p.circle(-0.32f, -0.38f, 0.22f);
        p.arc(-0.32f, 0.55f, 0.48f, 180.0f, 360.0f);
        p.circle(0.38f, -0.2f, 0.18f);
        p.arc(0.38f, 0.62f, 0.38f, 200.0f, 360.0f);
        break;
    case Icon::Coin:
        p.circle(0.0f, 0.0f, 0.8f);
        p.circle(0.0f, 0.0f, 0.58f);
        // Euro-Zeichen
        p.arc(0.08f, 0.0f, 0.32f, 45.0f, 315.0f);
        p.line(-0.38f, -0.08f, 0.08f, -0.08f);
        p.line(-0.38f, 0.1f, 0.04f, 0.1f);
        break;
    case Icon::Chart:
        // Liniendiagramm mit Achsen
        p.line(-0.8f, -0.8f, -0.8f, 0.8f);
        p.line(-0.8f, 0.8f, 0.85f, 0.8f);
        p.poly({{-0.6f, 0.45f}, {-0.2f, 0.05f}, {0.15f, 0.25f}, {0.7f, -0.55f}}, false);
        break;
    case Icon::Work:
        // Aktentasche
        p.rect(-0.82f, -0.35f, 0.82f, 0.7f, 0.12f);
        p.rect(-0.3f, -0.68f, 0.3f, -0.35f, 0.08f);
        p.line(-0.82f, 0.08f, 0.82f, 0.08f);
        break;
    case Icon::NursingHome:
        // Haus mit Herz
        p.poly({{-0.8f, -0.05f}, {0.0f, -0.78f}, {0.8f, -0.05f}}, false);
        p.poly({{-0.58f, -0.25f}, {-0.58f, 0.78f}, {0.58f, 0.78f}, {0.58f, -0.25f}}, false);
        p.d->PathArcTo(p.P(-0.14f, 0.12f), 0.15f * p.h, kPi, 2.0f * kPi);
        p.d->PathArcTo(p.P(0.14f, 0.12f), 0.15f * p.h, kPi, 2.0f * kPi);
        p.d->PathLineTo(p.P(0.0f, 0.52f));
        p.d->PathFillConvex(color);
        break;
    case Icon::Cemetery:
        // Grabstein mit Kreuz auf einem Hügel
        p.d->PathLineTo(p.P(-0.42f, 0.62f));
        p.d->PathLineTo(p.P(-0.42f, -0.3f));
        p.d->PathArcTo(p.P(0.0f, -0.3f), 0.42f * p.h, kPi, 2.0f * kPi);
        p.d->PathLineTo(p.P(0.42f, 0.62f));
        p.d->PathStroke(color, ImDrawFlags_None, p.w);
        p.line(0.0f, -0.42f, 0.0f, 0.2f);
        p.line(-0.2f, -0.18f, 0.2f, -0.18f);
        p.line(-0.85f, 0.72f, 0.85f, 0.72f);
        break;
    case Icon::GroupTransport:
        // Auto von vorn: Dach, Karosserie, Scheinwerfer, Räder
        p.poly({{-0.52f, -0.08f}, {-0.36f, -0.55f}, {0.36f, -0.55f}, {0.52f, -0.08f}}, false);
        p.rect(-0.8f, -0.08f, 0.8f, 0.45f, 0.14f);
        p.dot(-0.5f, 0.18f, p.w * 0.9f);
        p.dot(0.5f, 0.18f, p.w * 0.9f);
        p.line(-0.55f, 0.45f, -0.55f, 0.72f);
        p.line(0.55f, 0.45f, 0.55f, 0.72f);
        break;
    case Icon::GroupBuild:
        // Baukran: Mast, Ausleger mit Abspannung, Haken mit Last
        p.line(-0.4f, 0.85f, -0.4f, -0.75f);
        p.line(-0.8f, -0.55f, 0.82f, -0.55f);
        p.line(-0.4f, -0.75f, 0.55f, -0.55f);
        p.line(-0.4f, -0.75f, -0.8f, -0.55f);
        p.line(0.5f, -0.55f, 0.5f, 0.05f);
        p.rect(0.28f, 0.05f, 0.72f, 0.4f, 0.06f);
        p.line(-0.72f, 0.85f, -0.08f, 0.85f);
        break;
    case Icon::GroupLand:
        // Berg mit Baum davor
        p.poly({{-0.85f, 0.7f}, {-0.3f, -0.45f}, {0.15f, 0.3f}}, false);
        p.circle(0.48f, -0.08f, 0.3f);
        p.line(0.48f, 0.22f, 0.48f, 0.7f);
        p.line(-0.85f, 0.7f, 0.85f, 0.7f);
        break;
    case Icon::GroupPlan:
        // Klemmbrett mit Planzeilen
        p.rect(-0.62f, -0.65f, 0.62f, 0.85f, 0.14f);
        p.fillRect(-0.26f, -0.85f, 0.26f, -0.55f, 0.08f);
        p.line(-0.32f, -0.2f, 0.32f, -0.2f);
        p.line(-0.32f, 0.15f, 0.32f, 0.15f);
        p.line(-0.32f, 0.5f, 0.08f, 0.5f);
        break;
    case Icon::Walk:
        // gehende Figur (Kopf, Körper, Arme und Beine im Schritt)
        p.fillCircle(0.08f, -0.72f, 0.17f);
        p.line(0.02f, -0.45f, -0.1f, 0.15f);
        p.poly({{-0.1f, 0.15f}, {-0.45f, 0.5f}, {-0.6f, 0.9f}}, false);
        p.poly({{-0.1f, 0.15f}, {0.25f, 0.5f}, {0.45f, 0.9f}}, false);
        p.poly({{0.0f, -0.32f}, {-0.38f, -0.05f}, {-0.5f, 0.25f}}, false);
        p.poly({{0.0f, -0.32f}, {0.32f, -0.08f}, {0.55f, -0.18f}}, false);
        break;
    case Icon::Bus:
        // Bus von vorn: Kasten, große Frontscheibe, Räder
        p.rect(-0.7f, -0.85f, 0.7f, 0.6f, 0.18f);
        p.rect(-0.52f, -0.6f, 0.52f, -0.05f, 0.06f);
        p.dot(-0.42f, 0.32f, p.w * 0.9f);
        p.dot(0.42f, 0.32f, p.w * 0.9f);
        p.fillRect(-0.62f, 0.6f, -0.32f, 0.88f, 0.05f);
        p.fillRect(0.32f, 0.6f, 0.62f, 0.88f, 0.05f);
        break;
    case Icon::BusStop:
        // Haltestellen-Schild: Mast mit rundem Schild "H"
        p.line(0.0f, 0.1f, 0.0f, 0.9f);
        p.circle(0.0f, -0.4f, 0.48f);
        p.line(-0.18f, -0.62f, -0.18f, -0.18f);
        p.line(0.18f, -0.62f, 0.18f, -0.18f);
        p.line(-0.18f, -0.4f, 0.18f, -0.4f);
        p.line(-0.35f, 0.9f, 0.35f, 0.9f);
        break;
    case Icon::BusLine:
        // Ringlinie mit drei Haltepunkten
        p.circle(0.0f, 0.0f, 0.68f);
        p.fillCircle(0.0f, -0.68f, 0.2f);
        p.fillCircle(0.59f, 0.34f, 0.2f);
        p.fillCircle(-0.59f, 0.34f, 0.2f);
        break;
    case Icon::BusDepot:
        // Halle mit Toren
        p.poly({{-0.88f, 0.8f}, {-0.88f, -0.3f}, {0.0f, -0.85f}, {0.88f, -0.3f}, {0.88f, 0.8f}}, true);
        p.rect(-0.62f, 0.05f, -0.1f, 0.8f, 0.04f);
        p.rect(0.1f, 0.05f, 0.62f, 0.8f, 0.04f);
        break;
    case Icon::Tram:
        // Straßenbahn von vorn mit Stromabnehmer
        p.line(-0.3f, -0.95f, 0.3f, -0.95f);
        p.line(0.0f, -0.95f, -0.2f, -0.68f);
        p.line(-0.2f, -0.68f, 0.0f, -0.62f);
        p.rect(-0.62f, -0.62f, 0.62f, 0.72f, 0.2f);
        p.rect(-0.45f, -0.4f, 0.45f, 0.08f, 0.06f);
        p.dot(-0.35f, 0.4f, p.w * 0.9f);
        p.dot(0.35f, 0.4f, p.w * 0.9f);
        p.line(-0.8f, 0.92f, 0.8f, 0.92f);
        break;
    case Icon::Train:
        // Lok von vorn mit Puffern und Stromabnehmer
        p.line(-0.35f, -0.95f, 0.35f, -0.95f);
        p.line(0.0f, -0.95f, 0.0f, -0.7f);
        p.rect(-0.7f, -0.7f, 0.7f, 0.62f, 0.12f);
        p.rect(-0.5f, -0.5f, 0.5f, -0.05f, 0.04f);
        p.fillCircle(-0.42f, 0.3f, 0.1f);
        p.fillCircle(0.42f, 0.3f, 0.1f);
        p.fillRect(-0.7f, 0.68f, -0.4f, 0.82f, 0.03f);
        p.fillRect(0.4f, 0.68f, 0.7f, 0.82f, 0.03f);
        break;
    case Icon::Rails:
        // Gleis von oben: zwei Schienen, Schwellen
        p.line(-0.42f, -0.92f, -0.42f, 0.92f);
        p.line(0.42f, -0.92f, 0.42f, 0.92f);
        for (float y : {-0.65f, -0.22f, 0.22f, 0.65f}) {
            p.line(-0.72f, y, 0.72f, y);
        }
        break;
    case Icon::Van:
        // Umzugswagen
        p.rect(-0.88f, -0.55f, 0.3f, 0.45f, 0.06f);
        p.poly({{0.3f, -0.2f}, {0.62f, -0.2f}, {0.88f, 0.12f}, {0.88f, 0.45f}, {0.3f, 0.45f}}, false);
        p.fillCircle(-0.5f, 0.6f, 0.18f);
        p.fillCircle(0.55f, 0.6f, 0.18f);
        break;
    case Icon::Car:
        // Pkw von der Seite
        p.poly({{-0.92f, 0.38f}, {-0.92f, 0.0f}, {-0.56f, -0.1f}, {-0.28f, -0.48f}, {0.3f, -0.48f}, {0.58f, -0.08f}, {0.92f, 0.04f}, {0.92f, 0.38f}}, true);
        p.line(-0.5f, -0.08f, 0.56f, -0.08f);
        p.line(0.02f, -0.48f, 0.02f, -0.08f);
        p.fillCircle(-0.5f, 0.42f, 0.21f);
        p.fillCircle(0.5f, 0.42f, 0.21f);
        break;
    case Icon::SteeringWheel:
        p.circle(0.0f, 0.0f, 0.82f);
        p.fillCircle(0.0f, 0.0f, 0.2f);
        p.line(-0.8f, -0.08f, -0.18f, -0.02f);
        p.line(0.8f, -0.08f, 0.18f, -0.02f);
        p.line(0.0f, 0.18f, 0.0f, 0.8f);
        break;
    case Icon::CarDoor:
        // Autotür mit Pfeil
        p.poly({{-0.75f, 0.75f}, {-0.75f, -0.1f}, {-0.3f, -0.75f}, {0.35f, -0.75f}, {0.35f, 0.75f}}, true);
        p.line(-0.75f, -0.05f, 0.35f, -0.05f);
        p.line(0.0f, 0.2f, 0.2f, 0.2f);
        p.fillPoly({{0.55f, -0.25f}, {0.95f, 0.1f}, {0.55f, 0.45f}});
        break;
    case Icon::Mouse:
        p.rect(-0.45f, -0.8f, 0.45f, 0.8f, 0.42f);
        p.line(0.0f, -0.5f, 0.0f, -0.15f);
        break;
    case Icon::Noise:
        // Lautsprecher mit Schallbögen
        p.fillPoly({{-0.82f, -0.25f}, {-0.5f, -0.25f}, {-0.5f, 0.25f}, {-0.82f, 0.25f}});
        p.fillPoly({{-0.5f, -0.25f}, {-0.1f, -0.62f}, {-0.1f, 0.62f}, {-0.5f, 0.25f}});
        p.arc(-0.1f, 0.0f, 0.38f, -45.0f, 45.0f);
        p.arc(-0.1f, 0.0f, 0.68f, -45.0f, 45.0f);
        p.arc(-0.1f, 0.0f, 0.95f, -40.0f, 40.0f);
        break;
    case Icon::Leisure:
        // Schaukel
        p.poly({{-0.85f, 0.85f}, {-0.55f, -0.75f}, {0.55f, -0.75f}, {0.85f, 0.85f}}, false);
        p.line(-0.2f, -0.75f, -0.2f, 0.3f);
        p.line(0.2f, -0.75f, 0.2f, 0.3f);
        p.line(-0.32f, 0.3f, 0.32f, 0.3f);
        break;
    case Icon::Clean:
        // Funkeln
        p.star(-0.15f, 0.1f, 0.7f, 4, 0.28f);
        p.star(0.58f, -0.55f, 0.3f, 4, 0.3f);
        p.star(0.55f, 0.6f, 0.2f, 4, 0.3f);
        break;
    case Icon::Map:
        // gefaltete Karte mit Stecknadel
        p.poly({{-0.85f, -0.55f}, {-0.3f, -0.75f}, {0.3f, -0.55f}, {0.85f, -0.75f}, {0.85f, 0.6f}, {0.3f, 0.8f},
                {-0.3f, 0.6f}, {-0.85f, 0.8f}},
               true);
        p.line(-0.3f, -0.75f, -0.3f, 0.6f, 0.8f);
        p.line(0.3f, -0.55f, 0.3f, 0.8f, 0.8f);
        break;
    // ---- Parks und Stadtteile --------------------------------------------------
    case Icon::Park:
        // Baum, Bank und Weg
        p.ellipse(-0.35f, -0.35f, 0.42f, 0.42f);
        p.line(-0.35f, 0.07f, -0.35f, 0.45f);
        p.line(0.15f, 0.2f, 0.85f, 0.2f);
        p.line(0.2f, 0.2f, 0.2f, 0.45f);
        p.line(0.8f, 0.2f, 0.8f, 0.45f);
        p.line(0.15f, -0.05f, 0.85f, -0.05f, 0.8f);
        p.poly({{-0.85f, 0.85f}, {-0.2f, 0.62f}, {0.4f, 0.75f}, {0.9f, 0.62f}}, false);
        break;
    case Icon::Square:
        // Pflaster-Raster mit Laterne
        p.rect(-0.85f, -0.1f, 0.85f, 0.85f, 0.05f);
        p.line(-0.85f, 0.37f, 0.85f, 0.37f, 0.7f);
        p.line(-0.28f, -0.1f, -0.28f, 0.85f, 0.7f);
        p.line(0.28f, -0.1f, 0.28f, 0.85f, 0.7f);
        p.line(0.0f, -0.1f, 0.0f, -0.75f);
        p.fillCircle(0.0f, -0.8f, 0.14f);
        break;
    case Icon::Fountain:
        // Becken, Säule, Schale, Fontäne
        p.poly({{-0.85f, 0.35f}, {-0.75f, 0.8f}, {0.75f, 0.8f}, {0.85f, 0.35f}}, true);
        p.line(0.0f, 0.35f, 0.0f, -0.15f);
        p.arc(0.0f, -0.3f, 0.42f, 0.0f, 180.0f);
        p.poly({{0.0f, -0.3f}, {0.0f, -0.6f}, {-0.3f, -0.85f}}, false);
        p.poly({{0.0f, -0.6f}, {0.3f, -0.85f}}, false);
        break;
    case Icon::Monument:
        // Figur auf Sockel
        p.rect(-0.55f, 0.15f, 0.55f, 0.85f, 0.03f);
        p.line(-0.75f, 0.85f, 0.75f, 0.85f);
        p.fillCircle(0.0f, -0.65f, 0.16f);
        p.line(0.0f, -0.45f, 0.0f, 0.15f);
        p.poly({{0.0f, -0.3f}, {0.35f, -0.5f}, {0.45f, -0.8f}}, false);
        p.line(0.0f, -0.3f, -0.3f, -0.05f);
        break;
    case Icon::District:
        // gestrichelter Umriss mit Fahne
        for (int i = 0; i < 6; ++i) {
            const float a0 = static_cast<float>(i) * 60.0f;
            const float x0 = std::cos(a0 * kPi / 180.0f) * 0.8f, y0 = std::sin(a0 * kPi / 180.0f) * 0.62f + 0.15f;
            const float a1 = a0 + 38.0f;
            const float x1 = std::cos(a1 * kPi / 180.0f) * 0.8f, y1 = std::sin(a1 * kPi / 180.0f) * 0.62f + 0.15f;
            p.line(x0, y0, x1, y1);
        }
        p.line(0.0f, 0.15f, 0.0f, -0.85f);
        p.fillPoly({{0.0f, -0.85f}, {0.5f, -0.68f}, {0.0f, -0.5f}});
        break;
    case Icon::Speed30:
        // Tempo-30-Schild: Kreis mit "30" aus Strichen
        p.circle(0.0f, 0.0f, 0.85f);
        p.poly({{-0.5f, -0.35f}, {-0.15f, -0.35f}, {-0.3f, -0.02f}, {-0.12f, 0.15f}, {-0.2f, 0.35f}, {-0.5f, 0.35f}}, false);
        p.ellipse(0.3f, 0.0f, 0.18f, 0.35f);
        break;
    case Icon::NoThrough:
        // Durchfahrt verboten: leerer Kreis mit dickem Rand
        p.circle(0.0f, 0.0f, 0.85f);
        p.circle(0.0f, 0.0f, 0.62f);
        p.fillRect(-0.12f, 0.62f, 0.12f, 0.62f);
        break;
    case Icon::NoSmoking:
        // Zigarette mit Rauch, durchgestrichen
        p.rect(-0.6f, 0.05f, 0.45f, 0.3f);
        p.line(0.25f, 0.05f, 0.25f, 0.3f, 0.7f);
        p.poly({{0.6f, 0.0f}, {0.5f, -0.3f}, {0.65f, -0.55f}}, false);
        p.circle(0.0f, 0.0f, 0.88f);
        p.line(-0.62f, -0.62f, 0.62f, 0.62f);
        break;
    case Icon::NightQuiet:
        // Mond mit "z z"
        p.arc(-0.15f, 0.1f, 0.6f, 60.0f, 300.0f);
        p.arc(0.1f, -0.1f, 0.45f, 80.0f, 280.0f);
        p.poly({{0.4f, -0.8f}, {0.75f, -0.8f}, {0.4f, -0.45f}, {0.75f, -0.45f}}, false);
        break;
    case Icon::WeatherCloud:
        // Wolke mit Flocken
        p.arc(-0.35f, -0.1f, 0.32f, 90.0f, 270.0f);
        p.arc(0.05f, -0.3f, 0.42f, 190.0f, 350.0f);
        p.arc(0.45f, -0.05f, 0.3f, 270.0f, 450.0f);
        p.line(-0.35f, 0.22f, 0.45f, 0.25f);
        p.fillCircle(-0.35f, 0.55f, 0.08f);
        p.fillCircle(0.05f, 0.75f, 0.08f);
        p.fillCircle(0.45f, 0.55f, 0.08f);
        break;
    case Icon::WeatherFog:
        // Nebelschwaden
        p.line(-0.8f, -0.5f, 0.5f, -0.5f);
        p.line(-0.5f, -0.15f, 0.8f, -0.15f);
        p.line(-0.8f, 0.2f, 0.6f, 0.2f);
        p.line(-0.6f, 0.55f, 0.8f, 0.55f);
        break;
    case Icon::WeatherStorm:
        // Wind-Schnörkel mit schrägen Flocken
        p.line(-0.85f, -0.35f, 0.3f, -0.35f);
        p.arc(0.3f, -0.6f, 0.25f, 90.0f, 360.0f);
        p.line(-0.85f, 0.05f, 0.55f, 0.05f);
        p.arc(0.55f, 0.3f, 0.25f, -90.0f, 180.0f);
        p.line(-0.6f, 0.45f, -0.35f, 0.75f);
        p.line(-0.15f, 0.45f, 0.1f, 0.75f);
        break;
    case Icon::Claim:
        // zwei überlappende Flächen, Pfeil in die eine
        p.rect(-0.85f, -0.6f, 0.25f, 0.5f, 0.08f);
        p.rect(-0.25f, -0.2f, 0.85f, 0.85f, 0.08f);
        p.fillRect(-0.25f, -0.2f, 0.25f, 0.5f);
        break;
    case Icon::Gear:
        // Zahnrad: Ring mit acht Zähnen
        p.circle(0.0f, 0.0f, 0.52f);
        p.circle(0.0f, 0.0f, 0.2f);
        for (int i = 0; i < 8; ++i) { // Zähne als kleine Rechtecke
            const float a = static_cast<float>(i) * kPi / 4.0f;
            const float c = std::cos(a), s = std::sin(a);
            const float t = 0.13f; // halbe Zahnbreite
            p.fillPoly({{c * 0.5f - s * t, s * 0.5f + c * t}, {c * 0.84f - s * t, s * 0.84f + c * t},
                        {c * 0.84f + s * t, s * 0.84f - c * t}, {c * 0.5f + s * t, s * 0.5f - c * t}});
        }
        break;
    case Icon::Power:
        // Ein/Aus: offener Ring mit Strich
        p.arc(0.0f, 0.08f, 0.7f, -50.0f, 230.0f);
        p.line(0.0f, -0.85f, 0.0f, -0.05f);
        break;
    case Icon::Home:
        // Haus mit Tür (zurück zum Hauptmenü)
        p.poly({{-0.8f, -0.05f}, {0.0f, -0.8f}, {0.8f, -0.05f}}, false);
        p.poly({{-0.6f, -0.2f}, {-0.6f, 0.8f}, {0.6f, 0.8f}, {0.6f, -0.2f}}, false);
        p.rect(-0.18f, 0.3f, 0.18f, 0.8f, 0.04f);
        break;
    case Icon::Music:
        // zwei Achtelnoten mit Balken
        p.fillCircle(-0.45f, 0.55f, 0.2f);
        p.fillCircle(0.45f, 0.4f, 0.2f);
        p.line(-0.28f, 0.55f, -0.28f, -0.6f);
        p.line(0.62f, 0.4f, 0.62f, -0.75f);
        p.d->AddQuadFilled(p.P(-0.32f, -0.6f), p.P(0.66f, -0.75f), p.P(0.66f, -0.5f), p.P(-0.32f, -0.35f), p.col);
        break;
    case Icon::Speaker:
        // Lautsprecher mit Schallbögen (Geräusche)
        p.fillPoly({{-0.85f, -0.25f}, {-0.45f, -0.25f}, {-0.45f, 0.25f}, {-0.85f, 0.25f}});
        p.fillPoly({{-0.45f, -0.25f}, {0.05f, -0.7f}, {0.05f, 0.7f}, {-0.45f, 0.25f}});
        p.arc(0.05f, 0.0f, 0.38f, -45.0f, 45.0f);
        p.arc(0.05f, 0.0f, 0.7f, -45.0f, 45.0f);
        break;
    case Icon::Ambience:
        // Umgebung: Baum mit Windlinien
        p.circle(-0.35f, -0.25f, 0.4f);
        p.line(-0.35f, 0.15f, -0.35f, 0.85f);
        p.line(0.2f, -0.35f, 0.85f, -0.35f);
        p.arc(0.85f, -0.55f, 0.2f, 90.0f, 300.0f);
        p.line(0.3f, 0.1f, 0.75f, 0.1f);
        p.line(0.15f, 0.5f, 0.85f, 0.5f);
        break;
    case Icon::Shadow:
        // Kugel mit Schatten am Boden
        p.circle(-0.1f, -0.25f, 0.42f);
        p.d->AddEllipseFilled(p.P(0.25f, 0.62f), ImVec2(0.6f * p.h, 0.18f * p.h), p.col);
        break;
    case Icon::Eye:
        // Auge (Sichtweite)
        p.arc(0.0f, 0.55f, 0.95f, 215.0f, 325.0f);
        p.arc(0.0f, -0.55f, 0.95f, 35.0f, 145.0f);
        p.fillCircle(0.0f, 0.0f, 0.24f);
        break;
    case Icon::Monitor:
        // Bildschirm auf Fuß (Auflösung)
        p.rect(-0.85f, -0.7f, 0.85f, 0.4f, 0.1f);
        p.line(0.0f, 0.4f, 0.0f, 0.7f);
        p.line(-0.4f, 0.75f, 0.4f, 0.75f);
        break;
    case Icon::Fullscreen:
        // vier Ecken nach außen
        p.poly({{-0.8f, -0.35f}, {-0.8f, -0.8f}, {-0.35f, -0.8f}}, false);
        p.poly({{0.35f, -0.8f}, {0.8f, -0.8f}, {0.8f, -0.35f}}, false);
        p.poly({{0.8f, 0.35f}, {0.8f, 0.8f}, {0.35f, 0.8f}}, false);
        p.poly({{-0.35f, 0.8f}, {-0.8f, 0.8f}, {-0.8f, 0.35f}}, false);
        break;
    case Icon::VSync:
        // Bildschirm mit Taktwelle
        p.rect(-0.85f, -0.7f, 0.85f, 0.55f, 0.1f);
        p.poly({{-0.6f, 0.1f}, {-0.35f, 0.1f}, {-0.35f, -0.35f}, {0.0f, -0.35f}, {0.0f, 0.1f}, {0.35f, 0.1f},
                {0.35f, -0.35f}, {0.6f, -0.35f}},
               false);
        break;
    case Icon::TextSize:
        // großes und kleines A
        p.poly({{-0.85f, 0.7f}, {-0.4f, -0.7f}, {0.05f, 0.7f}}, false);
        p.line(-0.65f, 0.15f, -0.15f, 0.15f);
        p.poly({{0.25f, 0.7f}, {0.53f, -0.1f}, {0.81f, 0.7f}}, false);
        p.line(0.37f, 0.4f, 0.69f, 0.4f);
        break;
    case Icon::Keyboard:
        // Tastatur
        p.rect(-0.9f, -0.5f, 0.9f, 0.55f, 0.12f);
        for (int r = 0; r < 2; ++r) {
            for (int k = 0; k < 5; ++k) {
                p.dot(-0.6f + 0.3f * static_cast<float>(k), -0.22f + 0.28f * static_cast<float>(r), p.w * 0.75f);
            }
        }
        p.line(-0.4f, 0.32f, 0.4f, 0.32f);
        break;
    case Icon::Back:
        // Pfeil nach links
        p.line(-0.7f, 0.0f, 0.75f, 0.0f);
        p.poly({{-0.2f, -0.5f}, {-0.7f, 0.0f}, {-0.2f, 0.5f}}, false);
        break;
    case Icon::SkipSong:
        // Note mit Pfeil nach rechts (nächstes Stück)
        p.fillCircle(-0.55f, 0.5f, 0.2f);
        p.line(-0.38f, 0.5f, -0.38f, -0.7f);
        p.line(-0.38f, -0.7f, -0.05f, -0.5f);
        p.fillPoly({{0.2f, -0.35f}, {0.65f, 0.0f}, {0.2f, 0.35f}});
        p.line(0.7f, -0.35f, 0.7f, 0.35f);
        break;
    case Icon::Speech:
        // Sprechblase mit Spitze unten links und drei Punkten
        p.rect(-0.85f, -0.7f, 0.85f, 0.45f, 0.3f);
        p.poly({{-0.45f, 0.45f}, {-0.55f, 0.85f}, {-0.1f, 0.45f}}, false);
        p.fillCircle(-0.4f, -0.12f, 0.1f);
        p.fillCircle(0.0f, -0.12f, 0.1f);
        p.fillCircle(0.4f, -0.12f, 0.1f);
        break;
    case Icon::Warning:
        // Warndreieck mit Ausrufezeichen
        p.poly({{0.0f, -0.82f}, {0.88f, 0.72f}, {-0.88f, 0.72f}}, true);
        p.line(0.0f, -0.3f, 0.0f, 0.2f);
        p.fillCircle(0.0f, 0.45f, 0.08f);
        break;
    case Icon::Signpost:
        // Wegweiser: Pfosten mit zwei Pfeilschildern
        p.line(0.0f, -0.85f, 0.0f, 0.88f);
        p.poly({{-0.55f, -0.65f}, {0.55f, -0.65f}, {0.8f, -0.42f}, {0.55f, -0.2f}, {-0.55f, -0.2f}}, true);
        p.poly({{0.55f, 0.02f}, {-0.55f, 0.02f}, {-0.8f, 0.25f}, {-0.55f, 0.48f}, {0.55f, 0.48f}}, true);
        break;
    case Icon::Trade:
        // zwei Pfeile gegeneinander (Ein- und Ausfuhr)
        p.line(-0.8f, -0.3f, 0.75f, -0.3f);
        p.poly({{0.4f, -0.62f}, {0.8f, -0.3f}, {0.4f, 0.02f}}, false);
        p.line(0.8f, 0.35f, -0.75f, 0.35f);
        p.poly({{-0.4f, 0.03f}, {-0.8f, 0.35f}, {-0.4f, 0.67f}}, false);
        break;
    }
}

} // namespace tt
