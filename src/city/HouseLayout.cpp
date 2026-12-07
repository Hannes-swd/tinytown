#include "city/HouseLayout.h"

#include "city/RoadNetwork.h"
#include "geometry/Polygon.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace tt {

namespace {

// --- Regeln (Meter) ---------------------------------------------------------
constexpr float kBorder = 1.5f;       // grauer Rand (Gehweg) rund um das Grundstück
constexpr float kAlley = 3.0f;        // Gassen zwischen Teilen
constexpr float kFloorHeight = 3.0f;
constexpr float kShopHeight = 3.6f;   // Erdgeschoss mit Laden ist etwas höher
constexpr float kWingDepth = 8.0f;    // Flügeltiefe beim Innenhof-Block
constexpr float kMinCourt = 6.0f;     // kleinster sinnvoller Innenhof
constexpr float kSplitTarget = 24.0f; // ungefähre Teilgröße bei großen Grundstücken
constexpr float kOwnGarden = 10.0f;   // Gartentiefe hinter einer Häuserzeile
constexpr float kRoadNear = 1.0f;     // so nah muss eine Kante an einem Straßenrand liegen

// Zustände der Rasterzellen
enum Cell : uint8_t { Paved = 0, Free = 1, Building = 2, Garden = 3, Court = 4, Hedge = 5 };

uint32_t hash32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

float segmentDistance(glm::vec2 p, glm::vec2 a, glm::vec2 b) {
    const glm::vec2 ab = b - a;
    const float len2 = glm::dot(ab, ab);
    const float t = len2 > 1e-10f ? std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
    return glm::distance(p, a + ab * t);
}

struct Rect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; // Zellen [x0,x1) x [y0,y1)
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
    bool empty() const { return x1 <= x0 || y1 <= y0; }
};

// Arbeitet im lokalen Rahmen des Grundstücks: x entlang der Vorderkante, y davon weg.
class Layouter {
public:
    struct PlacedHouse {
        Rect rect;
        BuildingType type;
        float height;
        LotLayout::Side shop;
        bool attic;
        int floors;
    };

    // local: Umriss im lokalen Rahmen; edgeRoad[i]: Straßentyp an Kante i (-1 = keine Straße)
    Layouter(const Polyline& local, const std::vector<int>& edgeRoad, uint32_t seed)
        : m_local(local), m_edgeRoad(edgeRoad), m_seed(seed) {
        glm::vec2 lo(1e30f);
        glm::vec2 hi(-1e30f);
        for (glm::vec2 p : local) {
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
        const glm::vec2 size = hi - lo;
        m_cell = std::max(0.5f, std::max(size.x, size.y) / 160.0f);
        m_origin = lo;
        m_cols = std::max(1, static_cast<int>(std::ceil(size.x / m_cell)));
        m_rows = std::max(1, static_cast<int>(std::ceil(size.y / m_cell)));
        m_cells.assign(static_cast<size_t>(m_cols * m_rows), Paved);

        const size_t n = local.size();
        for (int j = 0; j < m_rows; ++j) {
            for (int i = 0; i < m_cols; ++i) {
                const glm::vec2 c = cellCenter(i, j);
                if (!pointInPolygon(local, c)) {
                    continue;
                }
                float d = 1e30f;
                for (size_t k = 0; k < n; ++k) {
                    d = std::min(d, segmentDistance(c, local[k], local[(k + 1) % n]));
                }
                if (d >= kBorder) {
                    at(i, j) = Free;
                }
            }
        }
    }

    void run(LayoutMode mode) {
        if (mode == LayoutMode::Dense) {
            layoutDense({0, 0, m_cols, m_rows});
        } else {
            layoutRegion({0, 0, m_cols, m_rows}, 0);
        }
    }

    // Große freie Rechtecke in Gärten und Höfen (Bauplätze für Gartenanbauten).
    // Mit Abstand zu Häusern, Hecken und zueinander; die größten zuerst.
    std::vector<std::pair<Rect, bool>> gardenSlots(int maxCount, float minSide, float minArea) const {
        std::vector<uint8_t> usable(m_cells.size(), 0);
        for (size_t k = 0; k < m_cells.size(); ++k) {
            usable[k] = (m_cells[k] == Garden || m_cells[k] == Court) ? 1 : 0;
        }
        // Rand um Nicht-Grün (Häuser, Hecken, Gehweg) freihalten
        const int margin = toCells(0.6f);
        std::vector<uint8_t> shrunk = usable;
        for (int j = 0; j < m_rows; ++j) {
            for (int i = 0; i < m_cols; ++i) {
                if (!usable[static_cast<size_t>(j * m_cols + i)]) {
                    continue;
                }
                for (int dj = -margin; dj <= margin && shrunk[static_cast<size_t>(j * m_cols + i)]; ++dj) {
                    for (int di = -margin; di <= margin; ++di) {
                        const int x = i + di;
                        const int y = j + dj;
                        if (x < 0 || y < 0 || x >= m_cols || y >= m_rows || !usable[static_cast<size_t>(y * m_cols + x)]) {
                            shrunk[static_cast<size_t>(j * m_cols + i)] = 0;
                            break;
                        }
                    }
                }
            }
        }
        std::vector<std::pair<Rect, bool>> result;
        for (int n = 0; n < maxCount; ++n) {
            // größtes Rechteck aus nutzbaren Zellen (Histogramm-Verfahren)
            std::vector<int> heights(static_cast<size_t>(m_cols), 0);
            Rect best;
            int bestArea = 0;
            for (int j = 0; j < m_rows; ++j) {
                for (int i = 0; i < m_cols; ++i) {
                    heights[static_cast<size_t>(i)] = shrunk[static_cast<size_t>(j * m_cols + i)] ? heights[static_cast<size_t>(i)] + 1 : 0;
                }
                std::vector<int> stack;
                for (int i = 0; i <= m_cols; ++i) {
                    const int hgt = i < m_cols ? heights[static_cast<size_t>(i)] : 0;
                    while (!stack.empty() && heights[static_cast<size_t>(stack.back())] >= hgt) {
                        const int top = stack.back();
                        stack.pop_back();
                        const int hTop = heights[static_cast<size_t>(top)];
                        const int left = stack.empty() ? 0 : stack.back() + 1;
                        // nicht zu schmal: Seitenverhältnis höchstens 1:3
                        const int wdt = i - left;
                        const int area = hTop * std::min(wdt, hTop * 3);
                        if (area > bestArea) {
                            bestArea = area;
                            const int useW = std::min(wdt, hTop * 3);
                            const int x0 = left + (wdt - useW) / 2;
                            best = {x0, j - hTop + 1, x0 + useW, j + 1};
                        }
                    }
                    stack.push_back(i);
                }
            }
            if (best.empty()) {
                break;
            }
            // Zu lange Rechtecke auf höchstens 3:1 kürzen (auch in der Höhe)
            if (best.height() > best.width() * 3) {
                const int h = best.width() * 3;
                best.y0 += (best.height() - h) / 2;
                best.y1 = best.y0 + h;
            }
            const float w = toMeters(best.width());
            const float d = toMeters(best.height());
            if (std::min(w, d) < minSide || w * d < minArea) {
                break;
            }
            bool court = false;
            for (int j = best.y0; j < best.y1 && !court; ++j) {
                for (int i = best.x0; i < best.x1; ++i) {
                    if (m_cells[static_cast<size_t>(j * m_cols + i)] == Court) {
                        court = true;
                        break;
                    }
                }
            }
            result.push_back({best, court});
            // belegt, mit Abstand zum nächsten Platz
            const int gap = toCells(1.5f);
            for (int j = std::max(0, best.y0 - gap); j < std::min(m_rows, best.y1 + gap); ++j) {
                for (int i = std::max(0, best.x0 - gap); i < std::min(m_cols, best.x1 + gap); ++i) {
                    shrunk[static_cast<size_t>(j * m_cols + i)] = 0;
                }
            }
        }
        return result;
    }

    float cell() const { return m_cell; }
    glm::vec2 cellCorner(int i, int j) const { return m_origin + glm::vec2(i, j) * m_cell; }
    uint8_t state(int i, int j) const { return m_cells[static_cast<size_t>(j * m_cols + i)]; }
    int cols() const { return m_cols; }
    int rows() const { return m_rows; }
    const std::vector<PlacedHouse>& houses() const { return m_houses; }

private:
    uint8_t& at(int i, int j) { return m_cells[static_cast<size_t>(j * m_cols + i)]; }
    glm::vec2 cellCenter(int i, int j) const { return m_origin + (glm::vec2(i, j) + 0.5f) * m_cell; }
    int toCells(float meters) const { return std::max(1, static_cast<int>(std::round(meters / m_cell))); }
    float toMeters(int cells) const { return static_cast<float>(cells) * m_cell; }

    float random() { return static_cast<float>(hash32(m_seed * 7919u + 0x9e37u * m_counter++) & 0xFFFF) / 65535.0f; }
    float random(float lo, float hi) { return lo + (hi - lo) * random(); }
    int randomInt(int lo, int hi) { return lo + static_cast<int>(random() * static_cast<float>(hi - lo + 1) * 0.9999f); }

    int frontRoad() const { return m_edgeRoad.empty() ? -1 : m_edgeRoad[0]; }

    // Liegt das Rechteck vorne an der Straßenseite des Grundstücks?
    bool touchesFront(const Rect& r) const { return cellCorner(0, r.y0).y <= kBorder + 1.0f; }

    // Straßentyp an der Grundstückskante, die direkt neben dieser Hausseite liegt (-1 = keine)
    int roadBeside(const Rect& r, LotLayout::Side side) const {
        const glm::vec2 lo = cellCorner(r.x0, r.y0);
        const glm::vec2 hi = cellCorner(r.x1, r.y1);
        glm::vec2 mid;
        glm::vec2 dir;
        switch (side) {
        case LotLayout::Side::Front: mid = {(lo.x + hi.x) * 0.5f, lo.y}; dir = {0, -1}; break;
        case LotLayout::Side::Back: mid = {(lo.x + hi.x) * 0.5f, hi.y}; dir = {0, 1}; break;
        case LotLayout::Side::Left: mid = {lo.x, (lo.y + hi.y) * 0.5f}; dir = {-1, 0}; break;
        case LotLayout::Side::Right: mid = {hi.x, (lo.y + hi.y) * 0.5f}; dir = {1, 0}; break;
        default: return -1;
        }
        const glm::vec2 probe = mid + dir * (kBorder + 0.3f);
        const size_t n = m_local.size();
        for (size_t k = 0; k < n; ++k) {
            if (segmentDistance(probe, m_local[k], m_local[(k + 1) % n]) < 0.8f) {
                return m_edgeRoad[k];
            }
        }
        return -1;
    }

    Rect freeBounds(Rect r, int& count) const {
        Rect b{r.x1, r.y1, r.x0, r.y0};
        count = 0;
        for (int j = r.y0; j < r.y1; ++j) {
            for (int i = r.x0; i < r.x1; ++i) {
                if (state(i, j) == Free) {
                    ++count;
                    b.x0 = std::min(b.x0, i);
                    b.y0 = std::min(b.y0, j);
                    b.x1 = std::max(b.x1, i + 1);
                    b.y1 = std::max(b.y1, j + 1);
                }
            }
        }
        return b;
    }

    bool allFree(const Rect& r) const {
        if (r.empty() || r.x0 < 0 || r.y0 < 0 || r.x1 > m_cols || r.y1 > m_rows) {
            return false;
        }
        for (int j = r.y0; j < r.y1; ++j) {
            for (int i = r.x0; i < r.x1; ++i) {
                if (state(i, j) != Free) {
                    return false;
                }
            }
        }
        return true;
    }

    void fill(Rect r, uint8_t value, uint8_t onlyIf = Free) {
        r.x0 = std::max(r.x0, 0);
        r.y0 = std::max(r.y0, 0);
        r.x1 = std::min(r.x1, m_cols);
        r.y1 = std::min(r.y1, m_rows);
        for (int j = r.y0; j < r.y1; ++j) {
            for (int i = r.x0; i < r.x1; ++i) {
                if (state(i, j) == onlyIf) {
                    at(i, j) = value;
                }
            }
        }
    }

    void placeHouse(Rect r, BuildingType type, int floors, bool attic) {
        fill(r, Building);

        // Laden: Seite zu einer richtigen Straße (keine Gasse), Vorderseite bevorzugt
        LotLayout::Side shop = LotLayout::Side::None;
        if (type != BuildingType::Hut && type != BuildingType::Villa) {
            const LotLayout::Side sides[] = {LotLayout::Side::Front, LotLayout::Side::Left, LotLayout::Side::Right,
                                             LotLayout::Side::Back};
            for (LotLayout::Side side : sides) {
                const int road = roadBeside(r, side);
                if (road < static_cast<int>(RoadType::Street)) {
                    continue;
                }
                const bool avenue = road == static_cast<int>(RoadType::Avenue);
                const bool likes = type == BuildingType::Apartment || type == BuildingType::Courtyard;
                if (avenue || likes || random() < 0.35f) {
                    shop = side;
                }
                break; // nur die erste Straßenseite zählt
            }
        }
        const bool hasShop = shop != LotLayout::Side::None;
        const float base = hasShop ? kShopHeight + static_cast<float>(floors - 1) * kFloorHeight
                                   : static_cast<float>(floors) * kFloorHeight;
        m_houses.push_back({r, type, base + random(0.2f, 0.9f), shop, attic, floors});
    }

    // --- Regel-Auswahl --------------------------------------------------------
    void layoutRegion(Rect region, int depth) {
        int count = 0;
        const Rect b = freeBounds(region, count);
        if (count == 0 || b.empty()) {
            return;
        }
        const float w = toMeters(b.width());  // entlang der Straße
        const float d = toMeters(b.height()); // Tiefe
        const float area = static_cast<float>(count) * m_cell * m_cell;
        const float shortSide = std::min(w, d);
        const float longSide = std::max(w, d);

        if (area < 160.0f) {
            layoutSingle(b, BuildingType::Hut);
        } else if (area < 520.0f || (shortSide < 24.0f && longSide <= 38.0f) || depth >= 4) {
            BuildingType type = BuildingType::House;
            if (depth > 0) {
                type = BuildingType::Apartment; // Teil eines großen Grundstücks
            } else if (area >= 330.0f && random() < 0.5f) {
                type = BuildingType::Villa;
            }
            layoutSingle(b, type);
        } else if (longSide <= 46.0f && longSide / shortSide <= 1.6f) {
            if (!layoutCourtyard(b)) {
                layoutSingle(b, BuildingType::Apartment);
            }
        } else if (touchesFront(b) && w >= 20.0f) {
            layoutFrontRow(b, depth);
        } else {
            layoutDivided(b, depth);
            return; // Teile kümmern sich selbst um ihren Garten
        }
        fill(region, Garden); // alles Freie, was übrig bleibt, wird Garten
    }

    // Sucht das beste Rechteck (Breite x Tiefe) möglichst nah an der gewünschten Zeile
    Rect findFrontRect(Rect b, int maxWidth, int targetDepth, int minDepth, int preferRow) const {
        const int w = b.width();
        const int h = b.height();
        std::vector<int> down(static_cast<size_t>(w * (h + 1)), 0);
        for (int j = h - 1; j >= 0; --j) {
            for (int i = 0; i < w; ++i) {
                const bool free = state(b.x0 + i, b.y0 + j) == Free;
                down[static_cast<size_t>(j * w + i)] = free ? down[static_cast<size_t>((j + 1) * w + i)] + 1 : 0;
            }
        }
        const int searchRows = std::min(h, preferRow + toCells(8.0f));
        float bestScore = 0.0f;
        Rect best;
        for (int r0 = 0; r0 < searchRows; ++r0) {
            for (int depth = targetDepth; depth >= minDepth; --depth) {
                int runStart = 0;
                int bestRun = 0;
                int bestRunStart = 0;
                for (int i = 0; i <= w; ++i) {
                    const bool ok = i < w && down[static_cast<size_t>(r0 * w + i)] >= depth;
                    if (!ok) {
                        if (i - runStart > bestRun) {
                            bestRun = i - runStart;
                            bestRunStart = runStart;
                        }
                        runStart = i + 1;
                    }
                }
                if (bestRun < toCells(4.0f)) {
                    continue;
                }
                const int width = std::min(bestRun, maxWidth);
                const float score = static_cast<float>(width * depth) -
                                    static_cast<float>(std::abs(r0 - preferRow) * w) * 0.6f;
                if (score > bestScore) {
                    bestScore = score;
                    const int x0 = b.x0 + bestRunStart + (bestRun - width) / 2;
                    best = {x0, b.y0 + r0, x0 + width, b.y0 + r0 + depth};
                }
                break;
            }
        }
        return best;
    }

    // --- Einzelne Gebäude: Hütte, Einzelhaus, Villa, Wohnblock ----------------
    bool layoutSingle(Rect b, BuildingType type) {
        float widthM = 0.0f;
        float depthM = 0.0f;
        float setbackM = 0.0f;
        int floors = 2;
        bool attic = false;
        const float availW = toMeters(b.width());
        const float availD = toMeters(b.height());

        switch (type) {
        case BuildingType::Hut:
            widthM = random(4.5f, 7.0f);
            depthM = random(4.0f, 6.0f);
            setbackM = random(0.0f, 3.0f);
            floors = 1;
            break;
        case BuildingType::Villa:
            widthM = random(12.0f, 17.0f);
            depthM = random(9.0f, 12.0f);
            setbackM = random(2.0f, 5.0f);
            floors = randomInt(2, 3);
            break;
        case BuildingType::Apartment:
            widthM = std::min(availW, random(16.0f, 28.0f));
            depthM = random(10.0f, 14.0f);
            setbackM = 0.0f;
            floors = randomInt(4, 6);
            attic = random() < 0.6f;
            break;
        default: // Einzelhaus
            widthM = random(7.0f, 13.0f);
            depthM = random(7.0f, 11.0f);
            setbackM = random(0.0f, 3.0f);
            floors = random() < 0.25f ? 1 : (random() < 0.3f ? 3 : 2);
            attic = floors >= 2 && random() < 0.3f;
            break;
        }
        depthM = std::min(depthM, std::max(4.0f, availD * 0.7f));

        const Rect house = findFrontRect(b, toCells(widthM), toCells(depthM), std::min(toCells(depthM), toCells(4.0f)),
                                         std::min(toCells(setbackM), std::max(0, b.height() - toCells(depthM))));
        if (house.empty()) {
            return false;
        }
        placeHouse(house, type, floors, attic);

        // Villa: Seitenflügel nach hinten, links oder rechts
        if (type == BuildingType::Villa) {
            const int wingW = std::max(toCells(4.0f), house.width() * 2 / 5);
            const int wingD = toCells(random(5.0f, 8.0f));
            const bool left = random() < 0.5f;
            Rect wing = left ? Rect{house.x0, house.y1, house.x0 + wingW, house.y1 + wingD}
                             : Rect{house.x1 - wingW, house.y1, house.x1, house.y1 + wingD};
            if (allFree(wing)) {
                placeHouse(wing, BuildingType::Villa, std::max(1, floors - 1), false);
            }
        }
        return true;
    }

    // --- Innenhof-Block --------------------------------------------------------
    bool layoutCourtyard(Rect b) {
        const Rect outer = largestFreeRectangle(b);
        const int wing = std::min(toCells(kWingDepth), (std::min(outer.width(), outer.height()) - toCells(kMinCourt)) / 2);
        if (outer.empty() || wing < toCells(5.0f)) {
            return false;
        }
        // Jeder Flügel eigene Höhe, der vordere als höherer Kopfbau
        const int base = randomInt(3, 4);
        placeHouse({outer.x0, outer.y0, outer.x1, outer.y0 + wing}, BuildingType::Courtyard, base + 1, random() < 0.5f);
        placeHouse({outer.x0, outer.y1 - wing, outer.x1, outer.y1}, BuildingType::Courtyard, base, false);
        placeHouse({outer.x0, outer.y0 + wing, outer.x0 + wing, outer.y1 - wing}, BuildingType::Courtyard,
                   base - (random() < 0.4f ? 1 : 0), false);
        placeHouse({outer.x1 - wing, outer.y0 + wing, outer.x1, outer.y1 - wing}, BuildingType::Courtyard,
                   base - (random() < 0.4f ? 1 : 0), false);
        fill({outer.x0 + wing, outer.y0 + wing, outer.x1 - wing, outer.y1 - wing}, Court);
        return true;
    }

    Rect largestFreeRectangle(Rect b) const {
        const int w = b.width();
        std::vector<int> heights(static_cast<size_t>(w), 0);
        Rect best;
        int bestArea = 0;
        for (int j = b.y0; j < b.y1; ++j) {
            for (int i = 0; i < w; ++i) {
                heights[static_cast<size_t>(i)] = state(b.x0 + i, j) == Free ? heights[static_cast<size_t>(i)] + 1 : 0;
            }
            std::vector<int> stack;
            for (int i = 0; i <= w; ++i) {
                const int hgt = i < w ? heights[static_cast<size_t>(i)] : 0;
                while (!stack.empty() && heights[static_cast<size_t>(stack.back())] >= hgt) {
                    const int top = stack.back();
                    stack.pop_back();
                    const int hTop = heights[static_cast<size_t>(top)];
                    const int left = stack.empty() ? 0 : stack.back() + 1;
                    const int area = hTop * (i - left);
                    if (area > bestArea) {
                        bestArea = area;
                        best = {b.x0 + left, j - hTop + 1, b.x0 + i, j + 1};
                    }
                }
                stack.push_back(i);
            }
        }
        return best;
    }

    // --- Häuserzeile an der Straße ----------------------------------------------
    // Reihenhäuser (schmal, oft mit Vorgarten) oder Wohnzeile (breitere, höhere Abschnitte).
    // Jedes Haus bekommt seinen eigenen Garten, Hecken trennen die Gärten.
    // Ist das Grundstück sehr tief, wird hinter den Gärten weitergebaut.
    void layoutFrontRow(Rect b, int depth) {
        const int road = frontRoad();
        bool rowHouses;
        if (road == static_cast<int>(RoadType::Avenue)) {
            rowHouses = false;
        } else if (road == static_cast<int>(RoadType::Street)) {
            rowHouses = random() < 0.5f;
        } else {
            rowHouses = true;
        }
        if (depth > 0) {
            rowHouses = false; // weiter hinten: eher Wohnzeile
        }

        const float available = toMeters(b.height());
        float rowDepth = rowHouses ? random(9.0f, 12.0f) : random(11.0f, 14.0f);
        float setback = rowHouses && random() < 0.6f ? random(3.0f, 5.0f) : 0.0f; // Vorgärten
        if (available < setback + rowDepth + 3.0f) {
            setback = 0.0f;
            rowDepth = std::max(6.0f, std::min(rowDepth, available - 3.0f));
        }
        const int y0 = b.y0 + toCells(setback);
        const int rowCells = toCells(rowDepth);

        // Breiten gemischt: schmale, normale und breite Häuser (nicht alle gleich)
        auto unitWidth = [&]() {
            const float pick = random();
            if (rowHouses) {
                if (pick < 0.30f) return random(4.5f, 6.0f);  // schmal und oft hoch
                if (pick < 0.80f) return random(6.5f, 9.0f);  // normal
                return random(10.0f, 13.0f);                  // breit
            }
            if (pick < 0.25f) return random(8.0f, 11.0f);
            if (pick < 0.75f) return random(12.0f, 18.0f);
            return random(19.0f, 24.0f);
        };

        // Häuser nebeneinander von links nach rechts
        std::vector<int> boundaries; // Spalten zwischen zwei Häusern
        int x = b.x0;
        int unitIndex = 0;
        const float minUnit = rowHouses ? 4.5f : 8.0f;
        while (b.x1 - x >= toCells(minUnit)) {
            // Ab und zu eine schmale Durchfahrt zwischen zwei Häusern
            if (unitIndex > 0 && random() < (rowHouses ? 0.12f : 0.15f)) {
                const int gapCells = toCells(random(2.5f, 3.2f));
                if (b.x1 - (x + gapCells) >= toCells(minUnit)) {
                    fill({x, b.y0, x + gapCells, y0 + rowCells}, Paved);
                    x += gapCells;
                    unitIndex = 0; // nach der Durchfahrt beginnt ein neuer Block (keine Hecke)
                }
            }
            const float unitM = unitWidth();
            int x1 = x + toCells(unitM);
            if (b.x1 - x1 < toCells(minUnit)) {
                x1 = b.x1; // Rest an das letzte Haus
            }
            // Leicht versetzte Tiefe macht die Reihe lebendiger
            const int d = std::max(toCells(6.0f), rowCells - toCells(random(0.0f, rowHouses ? 1.5f : 2.5f)));
            // Manche Reihenhäuser stehen ein Stück zurück
            const int back = rowHouses && random() < 0.35f ? toCells(random(0.3f, 0.9f)) : 0;
            Rect r{x, y0 + back, x1, y0 + back + d};
            // Wo der Platz nicht reicht (schräge Kante), etwas nach hinten rücken
            int shift = 0;
            while (!allFree(r) && r.y1 < b.y1 && shift < toCells(6.0f)) {
                ++r.y0;
                ++r.y1;
                ++shift;
            }
            if (allFree(r)) {
                if (rowHouses) {
                    // Schmale Häuser eher hoch, breite eher niedrig
                    const int floors = unitM < 6.2f ? randomInt(3, 4) : randomInt(2, 3);
                    placeHouse(r, BuildingType::RowHouse, floors, random() < 0.25f);
                } else {
                    placeHouse(r, BuildingType::Apartment, randomInt(3, 5), random() < 0.5f);
                }
                if (unitIndex > 0) {
                    boundaries.push_back(x);
                }
                ++unitIndex;
            }
            x = x1;
        }

        // Sehr tief: hinter den eigenen Gärten weiterbauen (durch eine Gasse getrennt)
        int gardenEnd = b.y1;
        const int behind = b.y1 - (y0 + rowCells);
        if (toMeters(behind) >= kOwnGarden + kAlley + 20.0f) {
            gardenEnd = y0 + rowCells + toCells(kOwnGarden);
            const int alleyEnd = gardenEnd + toCells(kAlley);
            fill({b.x0, gardenEnd, b.x1, alleyEnd}, Paved);
            layoutRegion({b.x0, alleyEnd, b.x1, b.y1}, depth + 1);
        }

        // Hecken zwischen den Gärten (vorne und hinten), schmal auf der Grenzspalte
        for (int col : boundaries) {
            for (int j = b.y0; j < gardenEnd; ++j) {
                if (col >= 0 && col < m_cols && state(col, j) == Free) {
                    at(col, j) = Hedge;
                }
            }
        }
    }

    // --- Dichte Altstadt -------------------------------------------------------
    // Das Grundstück wird zufällig immer weiter geteilt (mal mit schmaler Gasse dazwischen,
    // mal Wand an Wand), bis nur noch kleine Parzellen übrig sind. Auf jede kommt ein
    // kleines Würfelhaus mit eigener Höhe; ab und zu bleibt ein kleiner Platz frei.
    void layoutDense(Rect region) {
        int count = 0;
        const Rect b = freeBounds(region, count);
        if (count == 0 || b.empty()) {
            return;
        }
        splitDense(b, 0);
        fill(region, Garden); // Reste am Rand: verschneite Beete
    }

    void splitDense(Rect r, int level) {
        const float w = toMeters(r.width());
        const float d = toMeters(r.height());
        const float maxUnit = random(5.5f, 8.5f);
        if ((w <= maxUnit && d <= maxUnit) || level > 16) {
            denseLeaf(r);
            return;
        }
        // Meist quer zur längeren Seite teilen, manchmal anders herum (unregelmäßiger)
        bool alongX = w >= d;
        if (w > maxUnit && d > maxUnit && random() < 0.25f) {
            alongX = !alongX;
        }
        if ((alongX ? w : d) <= maxUnit) {
            alongX = !alongX;
        }
        const int len = alongX ? r.width() : r.height();
        // Große Stücke werden öfter von Gassen getrennt, kleine stehen Wand an Wand
        const float sideM = toMeters(len);
        const float laneChance = sideM > 22.0f ? 0.85f : (sideM > 12.0f ? 0.35f : 0.1f);
        const int lane = random() < laneChance ? toCells(random(1.3f, 2.2f)) : 0;
        const int cut = static_cast<int>(std::round(static_cast<float>(len - lane) * random(0.35f, 0.65f)));
        const int minPart = toCells(2.8f);
        if (cut < minPart || len - cut - lane < minPart) {
            denseLeaf(r);
            return;
        }
        Rect a = r;
        Rect c = r;
        if (alongX) {
            a.x1 = r.x0 + cut;
            c.x0 = a.x1 + lane;
            if (lane > 0) {
                fill({a.x1, r.y0, c.x0, r.y1}, Paved);
            }
        } else {
            a.y1 = r.y0 + cut;
            c.y0 = a.y1 + lane;
            if (lane > 0) {
                fill({r.x0, a.y1, r.x1, c.y0}, Paved);
            }
        }
        splitDense(a, level + 1);
        splitDense(c, level + 1);
    }

    void denseLeaf(Rect r) {
        Rect f = largestFreeRectangle(r);
        const int minSide = toCells(2.8f);
        if (f.empty() || f.width() < minSide || f.height() < minSide) {
            return;
        }
        const float roll = random();
        if (roll < 0.06f) {
            fill(f, Paved); // kleiner Platz
            return;
        }
        if (roll < 0.10f) {
            return; // Beet mit Baum
        }
        // Manche Häuser springen an einer Seite etwas zurück (unruhigere Fluchten)
        for (int side = 0; side < 4; ++side) {
            if (random() >= 0.25f) {
                continue;
            }
            const int inset = toCells(random(0.4f, 1.0f));
            if (side < 2 ? f.width() - inset < minSide : f.height() - inset < minSide) {
                continue;
            }
            switch (side) {
            case 0: f.x0 += inset; break;
            case 1: f.x1 -= inset; break;
            case 2: f.y0 += inset; break;
            default: f.y1 -= inset; break;
            }
        }
        const float area = toMeters(f.width()) * toMeters(f.height());
        const BuildingType type = area < 22.0f ? BuildingType::Hut : BuildingType::House;
        const float h = random();
        int floors = h < 0.12f ? 1 : (h < 0.45f ? 2 : (h < 0.82f ? 3 : 4));
        if (type == BuildingType::Hut) {
            floors = std::min(floors, 3);
        }
        placeHouse(f, type, floors, floors >= 2 && random() < 0.2f);
    }

    // --- Großes Grundstück ohne Straßenfront: gleich große Teile mit Gassen ------
    void layoutDivided(Rect b, int depth) {
        const bool alongX = b.width() >= b.height();
        const int length = alongX ? b.width() : b.height();
        const int alley = toCells(kAlley);
        const int parts = std::max(2, static_cast<int>(std::round(toMeters(length) / kSplitTarget)));
        const float partLen = static_cast<float>(length - (parts - 1) * alley) / static_cast<float>(parts);
        if (partLen < static_cast<float>(toCells(6.0f))) {
            layoutSingle(b, BuildingType::Apartment);
            fill(b, Garden);
            return;
        }

        for (int p = 0; p < parts; ++p) {
            const int start = static_cast<int>(std::round(static_cast<float>(p) * (partLen + static_cast<float>(alley))));
            const int end = p == parts - 1 ? length : static_cast<int>(std::round(static_cast<float>(start) + partLen));
            Rect part = b;
            if (alongX) {
                part.x0 = b.x0 + start;
                part.x1 = b.x0 + end;
            } else {
                part.y0 = b.y0 + start;
                part.y1 = b.y0 + end;
            }
            if (p < parts - 1) {
                Rect gap = b;
                if (alongX) {
                    gap.x0 = part.x1;
                    gap.x1 = std::min(b.x1, part.x1 + alley);
                } else {
                    gap.y0 = part.y1;
                    gap.y1 = std::min(b.y1, part.y1 + alley);
                }
                fill(gap, Paved);
            }
            layoutRegion(part, depth + 1);
        }
    }

    Polyline m_local;
    std::vector<int> m_edgeRoad;
    uint32_t m_seed;
    uint32_t m_counter = 0;
    float m_cell = 1.0f;
    glm::vec2 m_origin{0.0f};
    int m_cols = 0;
    int m_rows = 0;
    std::vector<uint8_t> m_cells;
    std::vector<PlacedHouse> m_houses;
};

// Straßentyp an einer Kante: liegt ein Großteil der Kante nah an einem Straßenrand?
int roadAlongEdge(glm::vec2 a, glm::vec2 b, const RoadNetwork& roads) {
    const float len = glm::distance(a, b);
    const int samples = std::max(2, static_cast<int>(len / 1.0f));
    int near = 0;
    int type = -1;
    for (int s = 0; s < samples; ++s) {
        const glm::vec2 p = glm::mix(a, b, (static_cast<float>(s) + 0.5f) / static_cast<float>(samples));
        for (const RoadNetwork::Boundary& boundary : roads.boundaries()) {
            if (closestPointOnPolyline(boundary.line, p).distance < kRoadNear) {
                ++near;
                type = std::max(type, static_cast<int>(boundary.type));
                break;
            }
        }
    }
    return static_cast<float>(near) >= 0.6f * static_cast<float>(samples) ? type : -1;
}

} // namespace


// ===========================================================================
// Blockrand: Häuser als Streifen entlang der Straßen (folgen Kurven, füllen spitze Ecken)
// ===========================================================================
namespace {

uint32_t blockHash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
float blockRand(uint32_t seed, uint32_t salt) { return static_cast<float>(blockHash(seed * 7919u + salt) & 0xffffu) / 65535.0f; }

// Knick an Ecke i (Grad, 0 = gerade weiter), Vieleck gegen den Uhrzeigersinn; > 0 = nach innen (konvexe Ecke)
float turnAt(const Polyline& P, size_t i) {
    const size_t n = P.size();
    const glm::vec2 a = glm::normalize(P[i] - P[(i + n - 1) % n]);
    const glm::vec2 b = glm::normalize(P[(i + 1) % n] - P[i]);
    const float cross = a.x * b.y - a.y * b.x;
    return glm::degrees(std::atan2(cross, glm::dot(a, b)));
}

// Vieleck (gegen den Uhrzeigersinn) um d nach innen versetzen. Kanten, die sich dabei umdrehen würden
// (spitze Ecken, enge Kurven), fallen zu einem Punkt zusammen. Ergebnis hat so viele Punkte wie P:
// Punkt i gehört zu P[i] (zusammengefallene Punkte sind gleich). Leer, wenn nichts übrig bleibt.
Polyline collapseInset(const Polyline& P, float d) {
    const size_t n = P.size();
    std::vector<glm::vec2> base(n);
    std::vector<glm::vec2> dir(n);
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 e = P[(i + 1) % n] - P[i];
        const float len = glm::length(e);
        dir[i] = len > 1e-6f ? e / len : glm::vec2(1.0f, 0.0f);
        base[i] = P[i] + glm::vec2(-dir[i].y, dir[i].x) * d; // links = innen
    }
    std::vector<bool> alive(n, true);
    size_t aliveCount = n;
    auto prevAlive = [&](size_t i) { // letzte lebende Kante vor i
        for (size_t k = 1; k <= n; ++k) {
            const size_t j = (i + n - k) % n;
            if (alive[j]) {
                return j;
            }
        }
        return i;
    };
    auto nextAlive = [&](size_t i) { // erste lebende Kante ab i
        for (size_t k = 0; k < n; ++k) {
            const size_t j = (i + k) % n;
            if (alive[j]) {
                return j;
            }
        }
        return i;
    };
    // Schnitt der versetzten Kanten a und b (fast parallel: Mitte der beiden Ansatzpunkte)
    auto meet = [&](size_t a, size_t b) {
        const float cross = dir[a].x * dir[b].y - dir[a].y * dir[b].x;
        const glm::vec2 fallback = (base[b] + base[a] + dir[a] * glm::distance(P[a], P[(a + 1) % n])) * 0.5f;
        if (std::abs(cross) < 0.02f) {
            return fallback;
        }
        const glm::vec2 w = base[b] - base[a];
        const float t = (w.x * dir[b].y - w.y * dir[b].x) / cross;
        return base[a] + dir[a] * t;
    };
    while (aliveCount >= 3) {
        size_t worst = n;
        float worstLen = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            if (!alive[i]) {
                continue;
            }
            const glm::vec2 s = meet(prevAlive(i), i);
            const glm::vec2 e = meet(i, nextAlive((i + 1) % n));
            const float len = glm::dot(e - s, dir[i]);
            if (len < worstLen) {
                worstLen = len;
                worst = i;
            }
        }
        if (worst == n) {
            break;
        }
        alive[worst] = false;
        --aliveCount;
    }
    if (aliveCount < 3) {
        return {};
    }
    Polyline out(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t a = prevAlive(i);
        const size_t b = nextAlive(i);
        out[i] = meet(a, b);
    }
    return out;
}

} // namespace

// Hat das Grundstück runde Kanten (Kurven) oder spitze Ecken? Dann passt der Blockrand besser als Rechteckhäuser.
bool irregularOutline(const Polyline& outline) {
    Polyline P = removeDuplicatePoints(outline, 0.05f);
    if (P.size() < 3 || std::abs(signedArea(P)) < 250.0f) {
        return false;
    }
    if (signedArea(P) < 0.0f) {
        std::reverse(P.begin(), P.end());
    }
    int curvePoints = 0;
    for (size_t i = 0; i < P.size(); ++i) {
        const float t = turnAt(P, i);
        if (std::abs(t) > 2.0f && std::abs(t) < 25.0f) {
            ++curvePoints;
        }
        if (t > 115.0f) {
            return true; // spitze Ecke (Innenwinkel unter 65°)
        }
    }
    return curvePoints >= 4;
}

LotLayout layoutPerimeter(const Polyline& outline, const RoadNetwork& roads, uint32_t seed, bool paris) {
    LotLayout layout;
    Polyline P = removeDuplicatePoints(outline, 0.05f);
    if (P.size() < 3) {
        return layout;
    }
    if (signedArea(P) < 0.0f) {
        std::reverse(P.begin(), P.end());
    }
    // Spitze Ecken an der Straße abschrägen (wie die Pariser Eckhäuser), sonst wird die Spitze unbewohnbar
    {
        Polyline Q;
        const size_t n = P.size();
        for (size_t i = 0; i < n; ++i) {
            const float t = turnAt(P, i);
            const glm::vec2 prev = P[(i + n - 1) % n];
            const glm::vec2 next = P[(i + 1) % n];
            const float cut = 2.2f;
            if (t > 105.0f && glm::distance(prev, P[i]) > cut * 2.5f && glm::distance(next, P[i]) > cut * 2.5f) {
                Q.push_back(P[i] + glm::normalize(prev - P[i]) * cut);
                Q.push_back(P[i] + glm::normalize(next - P[i]) * cut);
            } else {
                Q.push_back(P[i]);
            }
        }
        P = Q;
    }
    // Kanten unterteilen (höchstens ~3,2 m), Straßenlage je Teilkante, Hausecken merken
    struct V {
        glm::vec2 p;
        bool street = false; // Kante von hier zum nächsten Punkt liegt an einer Straße
        bool corner = false; // deutlicher Knick (Hausecke)
        int roadType = -1;
    };
    std::vector<V> vs;
    for (size_t i = 0; i < P.size(); ++i) {
        const glm::vec2 a = P[i];
        const glm::vec2 b = P[(i + 1) % P.size()];
        const int road = roadAlongEdge(a, b, roads);
        const int k = std::max(1, static_cast<int>(std::ceil(glm::distance(a, b) / 3.2f)));
        for (int s = 0; s < k; ++s) {
            V v;
            v.p = glm::mix(a, b, static_cast<float>(s) / static_cast<float>(k));
            v.street = road >= 0;
            v.roadType = road;
            v.corner = s == 0 && std::abs(turnAt(P, i)) > 25.0f;
            vs.push_back(v);
        }
    }
    const size_t n = vs.size();
    bool anyStreet = false;
    bool allStreet = true;
    for (const V& v : vs) {
        anyStreet = anyStreet || v.street;
        allStreet = allStreet && v.street;
    }
    if (n < 4) {
        return layout;
    }
    if (!anyStreet) { // frei gezeichnet, ohne Straße: Häuser rundum nach außen
        for (V& v : vs) {
            v.street = true;
        }
        allStreet = true;
    }
    Polyline Q(n);
    for (size_t i = 0; i < n; ++i) {
        Q[i] = vs[i].p;
    }
    // Haustiefe: so tief wie gewünscht, aber der Innenhof muss ein sauberes Vieleck bleiben
    const float wantDepth = paris ? 12.0f : 10.0f;
    Polyline inner;
    float depth = 0.0f;
    for (float f : {1.0f, 0.85f, 0.7f, 0.58f}) {
        const float d = wantDepth * f;
        Polyline I = collapseInset(Q, d);
        const Polyline clean = I.empty() ? Polyline{} : removeDuplicatePoints(I, 0.05f);
        bool ok = clean.size() >= 3 && isSimplePolygon(clean) && signedArea(clean) > 25.0f;
        for (size_t i = 0; ok && i < n; ++i) {
            ok = pointInPolygon(Q, I[i]) || glm::distance(I[i], Q[i]) < 0.01f;
        }
        if (ok) {
            inner = std::move(I);
            depth = d;
            break;
        }
    }
    if (inner.empty()) {
        return layout; // zu schmal für einen Blockrand: normale Häuser
    }

    // Läufe entlang der Straße in Häuser schneiden. Start: bei geschlossenem Ring an einer geraden Stelle.
    size_t start = 0;
    if (allStreet) {
        for (size_t i = 0; i < n; ++i) {
            if (!vs[i].corner && !vs[(i + 1) % n].corner && !vs[(i + n - 1) % n].corner) {
                start = i;
                break;
            }
        }
    } else {
        for (size_t i = 0; i < n; ++i) {
            if (vs[i].street && !vs[(i + n - 1) % n].street) {
                start = i;
                break;
            }
        }
    }
    // Abstand (entlang des Rands) von Punkt i zur nächsten Hausecke
    auto nearCorner = [&](size_t i) {
        float best = 1e9f;
        float walked = 0.0f;
        for (size_t k = 0; k < n && walked < 6.0f; ++k) { // vorwärts
            const size_t j = (i + k) % n;
            if (vs[j].corner) {
                best = std::min(best, walked);
                break;
            }
            walked += glm::distance(Q[j], Q[(j + 1) % n]);
        }
        walked = 0.0f;
        for (size_t k = 0; k < n && walked < 6.0f; ++k) { // rückwärts
            const size_t j = (i + n - k) % n;
            if (vs[j].corner) {
                best = std::min(best, walked);
                break;
            }
            walked += glm::distance(Q[j], Q[(j + n - 1) % n]);
        }
        return best;
    };
    std::vector<std::pair<size_t, size_t>> pieces; // Punktindizes (von, bis), entlang des Rands
    {
        uint32_t counter = 0;
        auto target = [&] {
            const float r = blockRand(seed, 31u + counter++);
            return paris ? 11.0f + r * 6.0f : 8.0f + r * 6.0f;
        };
        size_t pieceStart = start;
        float acc = 0.0f;
        float want = target();
        bool inRun = vs[start].street;
        for (size_t k = 0; k < n; ++k) {
            const size_t i = (start + k) % n;
            const size_t j = (i + 1) % n;
            if (!inRun) {
                if (vs[i].street) { // neuer Lauf beginnt
                    inRun = true;
                    pieceStart = i;
                    acc = 0.0f;
                    want = target();
                } else {
                    continue;
                }
            }
            acc += glm::distance(Q[i], Q[j]);
            const bool runEnds = !vs[j].street || (allStreet && j == start);
            if (runEnds) {
                if (acc < 5.0f && !pieces.empty() && pieces.back().second == pieceStart) {
                    pieces.back().second = j; // kurzer Rest: zum vorigen Haus
                } else if (acc >= 3.0f) {
                    pieces.push_back({pieceStart, j});
                }
                inRun = false;
                continue;
            }
            if (acc >= want && nearCorner(j) > 4.0f) {
                pieces.push_back({pieceStart, j});
                pieceStart = j;
                acc = 0.0f;
                want = target();
            }
        }
    }
    // An spitzen Ecken fällt die Hofkante zu einem Punkt zusammen: solche Stücke wären dünne Keile.
    // Sie werden mit dem Nachbarn im selben Lauf zu einem keilförmigen Eckhaus vereint.
    {
        auto innerLength = [&](std::pair<size_t, size_t> pc) {
            float len = 0.0f;
            for (size_t i = pc.first; i != pc.second; i = (i + 1) % n) {
                len += glm::distance(inner[i], inner[(i + 1) % n]);
            }
            return len;
        };
        bool merged = true;
        while (merged && pieces.size() > 1) {
            merged = false;
            for (size_t k = 0; k < pieces.size(); ++k) {
                if (innerLength(pieces[k]) >= 2.5f) {
                    continue;
                }
                const size_t next = (k + 1) % pieces.size();
                const size_t prev = (k + pieces.size() - 1) % pieces.size();
                if (next != k && pieces[next].first == pieces[k].second) {
                    pieces[next].first = pieces[k].first;
                } else if (prev != k && pieces[prev].second == pieces[k].first) {
                    pieces[prev].second = pieces[k].second;
                } else {
                    continue;
                }
                pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(k));
                merged = true;
                break;
            }
        }
    }

    // Häuser aus den Stücken: außen der Straßenrand, innen die Hofkante
    for (size_t pi = 0; pi < pieces.size(); ++pi) {
        const auto [a, b] = pieces[pi];
        Polyline poly;
        glm::vec2 street(0.0f);
        bool corner = false;
        int roadType = -1;
        for (size_t i = a;; i = (i + 1) % n) {
            poly.push_back(Q[i]);
            if (i != a && i != b && vs[i].corner) {
                corner = true;
            }
            if (i == b) {
                break;
            }
            const glm::vec2 d = Q[(i + 1) % n] - Q[i];
            street += glm::vec2(d.y, -d.x); // rechts der Kante = außen
            roadType = std::max(roadType, vs[i].roadType);
        }
        for (size_t i = b;; i = (i + n - 1) % n) {
            poly.push_back(inner[i]);
            if (i == a) {
                break;
            }
        }
        poly = removeDuplicatePoints(poly, 0.05f);
        if (poly.size() < 3 || !isSimplePolygon(poly) || std::abs(signedArea(poly)) < 12.0f) {
            continue;
        }
        LotLayout::Block blk;
        blk.outline = std::move(poly);
        blk.street = glm::length(street) > 1e-4f ? glm::normalize(street) : glm::vec2(0.0f, -1.0f);
        blk.corner = corner;
        blk.seed = blockHash(seed + static_cast<uint32_t>(pi) * 977u);
        const float r = blockRand(blk.seed, 5u);
        blk.type = BuildingType::Apartment;
        blk.floors = paris ? 5 + (r < 0.35f ? 1 : 0) : 3 + static_cast<int>(r * 2.99f);
        if (corner) {
            blk.floors += 1;
        }
        blk.shop = roadType >= static_cast<int>(RoadType::Street) && blockRand(blk.seed, 9u) < (paris ? 0.85f : 0.45f);
        layout.blocks.push_back(std::move(blk));
    }
    if (layout.blocks.empty()) {
        return layout;
    }
    // Ausrichtung (für Vorschau und Bäume): erste Straßenkante
    for (size_t i = 0; i < n; ++i) {
        if (vs[i].street) {
            const glm::vec2 d = glm::normalize(Q[(i + 1) % n] - Q[i]);
            layout.axisX = d;
            layout.axisY = glm::vec2(-d.y, d.x); // von der Straße weg (nach innen)
            break;
        }
    }
    // Innenhof: grün, mit einem Bauplatz in der Mitte
    inner = removeDuplicatePoints(inner, 0.05f); // zusammengefallene Punkte (spitze Ecken) entfernen
    glm::vec2 c(0.0f);
    for (glm::vec2 p : inner) {
        c += p / static_cast<float>(inner.size());
    }
    const float area = std::abs(signedArea(inner));
    LotLayout::Patch court;
    court.outline = inner;
    court.courtyard = true;
    const float h = std::sqrt(area) * 0.22f;
    court.corners = {c + glm::vec2(-h, -h), c + glm::vec2(h, -h), c + glm::vec2(h, h), c + glm::vec2(-h, h)};
    layout.green.push_back(court);
    if (area > 90.0f && pointInPolygon(inner, c)) {
        LotLayout::GardenSlot slot;
        slot.center = c;
        slot.axisX = layout.axisX;
        slot.axisY = layout.axisY;
        slot.courtyard = true;
        for (float s = std::sqrt(area) * 0.3f; s >= 2.3f; s *= 0.85f) {
            bool fits = true;
            for (glm::vec2 o : {glm::vec2(-1, -1), glm::vec2(1, -1), glm::vec2(1, 1), glm::vec2(-1, 1)}) {
                fits = fits && pointInPolygon(inner, c + slot.axisX * (o.x * s) + slot.axisY * (o.y * s));
            }
            if (fits) {
                slot.halfSize = glm::vec2(s);
                layout.gardenSlots.push_back(slot);
                break;
            }
        }
    }
    (void)depth;
    return layout;
}
glm::vec3 buildingTypeColor(BuildingType type) {
    // Eine Farbe pro Gebäudetyp (Reihenfolge wie BuildingType)
    static const glm::vec3 kColors[] = {
        {0.86f, 0.64f, 0.44f}, // Hütte: Holz
        {0.66f, 0.82f, 0.98f}, // Einzelhaus: hellblau
        {0.92f, 0.70f, 0.88f}, // Villa: rosa-lila
        {0.98f, 0.88f, 0.52f}, // Reihenhaus: gelb
        {0.52f, 0.82f, 0.80f}, // Innenhof-Block: türkis
        {0.68f, 0.68f, 0.96f}, // Wohnblock: lavendel
        {0.80f, 0.50f, 0.70f}, // Herrenhaus: beere
        {0.96f, 0.62f, 0.46f}, // Geschäftshaus: apricot
        {0.56f, 0.66f, 0.86f}, // Hochhaus: stahlblau
        {0.46f, 0.52f, 0.78f}, // Wolkenkratzer: dunkleres Blau
    };
    return kColors[std::min(static_cast<size_t>(type), std::size(kColors) - 1)];
}

const StageInfo& stageInfo(BuildingType type) {
    using T = BuildingType;
    static const StageInfo kStages[] = {
        {1, 2, {T::House}, "Klein und gemütlich"},                                  // Hütte
        {1, 3, {T::Villa, T::Apartment}, "Wohnhaus für eine Familie"},              // Einzelhaus
        {2, 3, {T::Mansion}, "Großzügiges Haus mit Garten"},                         // Villa
        {2, 4, {T::Apartment, T::Commercial}, "Schmal, dicht an dicht"},             // Reihenhaus
        {2, 5, {T::Apartment, T::Commercial}, "Flügel um einen grünen Hof"},         // Innenhof-Block
        {3, 7, {T::Tower, T::Commercial}, "Viele Wohnungen übereinander"},           // Wohnblock
        {3, 4, {}, "Prachtbau mit Turm und Erkern"},                                 // Herrenhaus
        {3, 8, {T::Tower}, "Läden unten, Büros darüber"},                            // Geschäftshaus
        {8, 14, {T::Skyscraper}, "Sockelbau mit schlankem Turm"},                    // Hochhaus
        {15, 30, {}, "Sockel, Schaft und Krone – die Spitze der Stadt"},             // Wolkenkratzer
    };
    return kStages[std::min(static_cast<size_t>(type), std::size(kStages) - 1)];
}

glm::vec3 shopColor() { return {0.98f, 0.58f, 0.36f}; }

const char* buildingTypeName(BuildingType type) {
    switch (type) {
    case BuildingType::Hut: return "Hütte";
    case BuildingType::House: return "Einzelhaus";
    case BuildingType::Villa: return "Villa";
    case BuildingType::RowHouse: return "Reihenhaus";
    case BuildingType::Courtyard: return "Innenhof-Block";
    case BuildingType::Apartment: return "Wohnblock";
    case BuildingType::Mansion: return "Herrenhaus";
    case BuildingType::Commercial: return "Geschäftshaus";
    case BuildingType::Tower: return "Hochhaus";
    case BuildingType::Skyscraper: return "Wolkenkratzer";
    default: return "?";
    }
}

LotLayout layoutLot(const Polyline& outline, const RoadNetwork& roads, uint32_t seed, LayoutMode mode) {
    LotLayout layout;
    const size_t n = outline.size();
    if (n < 3 || std::abs(signedArea(outline)) < 4.0f) {
        return layout;
    }
    // Blockrand: im Pariser Stil immer, sonst bei runden Kanten oder spitzen Ecken (Häuser folgen der Form)
    if (mode == LayoutMode::Perimeter || irregularOutline(outline)) {
        LotLayout block = layoutPerimeter(outline, roads, seed, mode == LayoutMode::Perimeter);
        if (!block.blocks.empty()) {
            return block;
        }
    }

    // --- Straßenseiten bestimmen ----------------------------------------------
    std::vector<int> edgeRoad(n);
    for (size_t i = 0; i < n; ++i) {
        edgeRoad[i] = roadAlongEdge(outline[i], outline[(i + 1) % n], roads);
    }

    // Kanten zu "Seiten" zusammenfassen: aufeinanderfolgende Kanten mit gleicher
    // Straßenlage und ähnlicher Richtung (z. B. eine Kurve in vielen kleinen Stücken).
    auto direction = [&](size_t i) { return glm::normalize(outline[(i + 1) % n] - outline[i]); };
    auto continues = [&](size_t i, size_t next, glm::vec2 runDir) {
        return edgeRoad[next] == edgeRoad[i] && glm::dot(direction(next), runDir) > std::cos(glm::radians(35.0f));
    };
    // Startpunkt: eine Kante, vor der eine neue Seite beginnt
    size_t startEdge = 0;
    for (size_t i = 0; i < n; ++i) {
        const size_t prev = (i + n - 1) % n;
        if (!continues(prev, i, direction(prev))) {
            startEdge = i;
            break;
        }
    }

    size_t bestStart = 0;
    size_t bestEnd = 1; // Endecke (Index in outline)
    float bestScore = -1.0f;
    int frontRoad = -1;
    size_t visited = 0;
    size_t i = startEdge;
    while (visited < n) {
        const glm::vec2 runDir = direction(i);
        size_t last = i;
        ++visited;
        while (visited < n && continues(last, (last + 1) % n, runDir)) {
            last = (last + 1) % n;
            ++visited;
        }
        const size_t endCorner = (last + 1) % n;
        const float chord = glm::distance(outline[i], outline[endCorner]);
        const int road = edgeRoad[i];
        const float score = chord * (road >= 0 ? 10.0f + static_cast<float>(road) * 2.0f : 1.0f);
        if (score > bestScore && chord > 0.5f) {
            bestScore = score;
            bestStart = i;
            bestEnd = endCorner;
            frontRoad = road;
        }
        i = (last + 1) % n;
    }

    const glm::vec2 origin = outline[bestStart];
    const glm::vec2 axisX = glm::normalize(outline[bestEnd] - origin);
    glm::vec2 axisY(-axisX.y, axisX.x);
    glm::vec2 centroid(0.0f);
    for (glm::vec2 p : outline) {
        centroid += p;
    }
    centroid /= static_cast<float>(n);
    if (glm::dot(centroid - origin, axisY) < 0.0f) {
        axisY = -axisY;
    }
    layout.axisX = axisX;
    layout.axisY = axisY;

    auto toLocal = [&](glm::vec2 p) { return glm::vec2(glm::dot(p - origin, axisX), glm::dot(p - origin, axisY)); };
    auto toWorldPt = [&](glm::vec2 p) { return origin + axisX * p.x + axisY * p.y; };

    // Lokaler Umriss, beginnend mit der Vorderseite (Kante 0 = erste Kante der Vorderseite)
    Polyline local;
    std::vector<int> localRoad;
    local.reserve(n);
    for (size_t k = 0; k < n; ++k) {
        const size_t idx = (bestStart + k) % n;
        local.push_back(toLocal(outline[idx]));
        localRoad.push_back(edgeRoad[idx]);
    }
    localRoad[0] = frontRoad;

    Layouter layouter(local, localRoad, seed);
    layouter.run(mode);

    const float c = layouter.cell();
    const auto& placed = layouter.houses();
    // Welche Seiten berühren ein anderes Haus? (mind. 80 % der Seite)
    auto overlap = [](int a0, int a1, int b0, int b1) { return std::max(0, std::min(a1, b1) - std::max(a0, b0)); };
    auto attachedSides = [&](size_t self) {
        std::array<bool, 4> sides{};
        const Rect& a = placed[self].rect;
        for (size_t o = 0; o < placed.size(); ++o) {
            if (o == self) {
                continue;
            }
            const Rect& bR = placed[o].rect;
            const int ox = overlap(a.x0, a.x1, bR.x0, bR.x1);
            const int oy = overlap(a.y0, a.y1, bR.y0, bR.y1);
            if (std::abs(a.y0 - bR.y1) <= 1 && ox >= a.width() * 4 / 5) sides[0] = true; // vorne
            if (std::abs(a.y1 - bR.y0) <= 1 && ox >= a.width() * 4 / 5) sides[1] = true; // hinten
            if (std::abs(a.x0 - bR.x1) <= 1 && oy >= a.height() * 4 / 5) sides[2] = true; // links
            if (std::abs(a.x1 - bR.x0) <= 1 && oy >= a.height() * 4 / 5) sides[3] = true; // rechts
        }
        return sides;
    };
    for (size_t hi_ = 0; hi_ < placed.size(); ++hi_) {
        const auto& h = placed[hi_];
        const glm::vec2 lo = layouter.cellCorner(h.rect.x0, h.rect.y0);
        const glm::vec2 hi = layouter.cellCorner(h.rect.x1, h.rect.y1);
        LotLayout::House house;
        house.type = h.type;
        house.center = toWorldPt((lo + hi) * 0.5f);
        house.axisX = axisX;
        house.axisY = axisY;
        house.halfSize = (hi - lo) * 0.5f - glm::vec2(0.05f); // kleine Fuge zwischen Nachbarn
        house.height = h.height;
        house.shop = h.shop;
        house.attic = h.attic;
        house.floors = h.floors;
        house.attached = attachedSides(hi_);
        house.seed = seed * 131u + static_cast<uint32_t>(hi_) * 7u + 1u;
        layout.houses.push_back(house);
    }

    // Bauplätze im Garten (für Spielplatz, Wintergarten ...)
    for (const auto& [rect, court] : layouter.gardenSlots(3, 4.5f, 28.0f)) {
        const glm::vec2 lo = layouter.cellCorner(rect.x0, rect.y0);
        const glm::vec2 hi = layouter.cellCorner(rect.x1, rect.y1);
        LotLayout::GardenSlot slot;
        slot.center = toWorldPt((lo + hi) * 0.5f);
        slot.axisX = axisX;
        slot.axisY = axisY;
        slot.halfSize = (hi - lo) * 0.5f;
        slot.courtyard = court;
        layout.gardenSlots.push_back(slot);
    }

    // Grüne Flächen zeilenweise zu Streifen zusammenfassen.
    // Am Grundstücksrand würde das Raster Treppen bilden: Dort wird der Streifen um eine Zelle
    // nach außen verlängert und dann exakt an der inneren Randlinie (Gehweg-Kante) abgeschnitten.
    const Polyline inset = insetPolygon(local, kBorder);
    const int cols = layouter.cols();
    const int rows = layouter.rows();
    std::vector<uint8_t> outside(static_cast<size_t>(cols * rows), 1);
    if (inset.size() >= 3) {
        for (int j = 0; j < rows; ++j) {
            for (int ci = 0; ci < cols; ++ci) {
                const glm::vec2 center = layouter.cellCorner(ci, j) + glm::vec2(c * 0.5f);
                outside[static_cast<size_t>(j * cols + ci)] = pointInPolygon(inset, center) ? 0 : 1;
            }
        }
    }
    auto isOutside = [&](int i, int j) {
        if (i < 0 || j < 0 || i >= cols || j >= rows) {
            return true;
        }
        return outside[static_cast<size_t>(j * cols + i)] != 0;
    };
    // Sutherland-Hodgman: beliebiges Polygon an einem achsenparallelen Rechteck abschneiden
    auto clipToRect = [](Polyline poly, glm::vec2 lo, glm::vec2 hi) {
        for (int side = 0; side < 4 && poly.size() >= 3; ++side) {
            const int axis = side / 2;
            const bool isMin = side % 2 == 0;
            const float limit = isMin ? lo[axis] : hi[axis];
            auto inside = [&](glm::vec2 p) { return isMin ? p[axis] >= limit : p[axis] <= limit; };
            Polyline out;
            const size_t n = poly.size();
            for (size_t k = 0; k < n; ++k) {
                const glm::vec2 a = poly[k];
                const glm::vec2 b = poly[(k + 1) % n];
                const bool ia = inside(a);
                const bool ib = inside(b);
                if (ia) {
                    out.push_back(a);
                }
                if (ia != ib) {
                    const float t = (limit - a[axis]) / (b[axis] - a[axis]);
                    out.push_back(a + (b - a) * t);
                }
            }
            poly = std::move(out);
        }
        return poly;
    };
    for (int j = 0; j < layouter.rows(); ++j) {
        int x = 0;
        while (x < layouter.cols()) {
            uint8_t s = layouter.state(x, j);
            if (s == Hedge) {
                s = Garden; // unter der Hecke liegt auch Garten
            }
            if (s != Garden && s != Court) {
                ++x;
                continue;
            }
            int end = x + 1;
            while (end < layouter.cols()) {
                uint8_t e = layouter.state(end, j);
                if (e == Hedge) {
                    e = Garden;
                }
                if (e != s) {
                    break;
                }
                ++end;
            }
            const glm::vec2 lo = layouter.cellCorner(x, j);
            const glm::vec2 hi = lo + glm::vec2(static_cast<float>(end - x) * c, c);
            LotLayout::Patch patch;
            patch.corners = {toWorldPt(lo), toWorldPt({hi.x, lo.y}), toWorldPt(hi), toWorldPt({lo.x, hi.y})};
            patch.courtyard = s == Court;

            // Grenzt der Streifen an den Rand? Dann bis zur echten Randlinie ausdehnen.
            glm::vec2 extLo = lo;
            glm::vec2 extHi = hi;
            bool touchesEdge = false;
            if (isOutside(x - 1, j)) {
                extLo.x -= c;
                touchesEdge = true;
            }
            if (isOutside(end, j)) {
                extHi.x += c;
                touchesEdge = true;
            }
            // Nach oben/unten nur, wenn die Nachbarzeile dort nur Rand oder Grün enthält
            // (sonst würde Gras über Gassen oder Häuser wachsen)
            auto rowAllows = [&](int row) {
                bool anyOutside = false;
                for (int k = x - 1; k <= end; ++k) {
                    if (isOutside(k, row)) {
                        anyOutside = true;
                        continue;
                    }
                    const uint8_t st = layouter.state(k, row);
                    if (k >= x && k < end && st != Garden && st != Court && st != Hedge) {
                        return false;
                    }
                }
                return anyOutside;
            };
            if (rowAllows(j - 1)) {
                extLo.y -= c;
                touchesEdge = true;
            }
            if (rowAllows(j + 1)) {
                extHi.y += c;
                touchesEdge = true;
            }
            if (touchesEdge && inset.size() >= 3) {
                const Polyline clipped = removeDuplicatePoints(clipToRect(inset, extLo, extHi), 1e-4f);
                if (clipped.size() >= 3 && std::abs(signedArea(clipped)) > 1e-4f) {
                    for (glm::vec2 p : clipped) {
                        patch.outline.push_back(toWorldPt(p));
                    }
                }
            }
            layout.green.push_back(patch);
            x = end;
        }
    }

    // Straßenbäume auf dem Gehweg vorne: Allee an der Hauptstraße, an Straßen bei manchen Grundstücken
    if (frontRoad == static_cast<int>(RoadType::Avenue) ||
        (frontRoad == static_cast<int>(RoadType::Street) && hash32(seed * 977u + 13u) % 100u < 45u)) {
        const float spacing = frontRoad == static_cast<int>(RoadType::Avenue) ? 9.0f : 13.0f;
        float minX = 1e30f;
        float maxX = -1e30f;
        for (glm::vec2 p : local) {
            if (std::abs(p.y) < 0.3f) {
                minX = std::min(minX, p.x);
                maxX = std::max(maxX, p.x);
            }
        }
        // Laternen stehen auf demselben Gehwegstreifen: Bäume weichen aus, damit die Krone
        // nicht den Laternenkopf verschluckt
        auto nearLamp = [&](glm::vec2 world) {
            for (const RoadNetwork::Lamp& lamp : roads.lamps()) {
                if (glm::distance(lamp.position, world) < 3.6f) {
                    return true;
                }
            }
            return false;
        };
        for (float x = minX + 3.0f; x <= maxX - 3.0f; x += spacing) {
            for (float shift : {0.0f, 3.5f, -3.5f}) {
                const glm::vec2 p(x + shift, 0.75f);
                if (p.x < minX + 1.5f || p.x > maxX - 1.5f || !pointInPolygon(local, p) || nearLamp(toWorldPt(p))) {
                    continue;
                }
                layout.streetTrees.push_back(toWorldPt(p));
                break;
            }
        }
    }

    // Hecken spaltenweise zu langen Quadern zusammenfassen
    for (int x = 0; x < layouter.cols(); ++x) {
        int j = 0;
        while (j < layouter.rows()) {
            if (layouter.state(x, j) != Hedge) {
                ++j;
                continue;
            }
            int end = j + 1;
            while (end < layouter.rows() && layouter.state(x, end) == Hedge) {
                ++end;
            }
            const glm::vec2 lo = layouter.cellCorner(x, j);
            const glm::vec2 hi = layouter.cellCorner(x + 1, end);
            LotLayout::Hedge hedge;
            hedge.center = toWorldPt((lo + hi) * 0.5f);
            hedge.halfSize = glm::vec2(std::min(0.3f, c * 0.5f), (hi.y - lo.y) * 0.5f);
            layout.hedges.push_back(hedge);
            j = end;
        }
    }
    return layout;
}

} // namespace tt
