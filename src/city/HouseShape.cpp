#include "city/HouseShape.h"

#include "geometry/Clipping.h"
#include "geometry/Polygon.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <set>

namespace tt {

namespace {

constexpr int kReach = 40;    // so weit (Zellen) darf über das ursprüngliche Haus hinaus gebaut werden
constexpr int kMaxWings = 12; // mehr Flügel werden unübersichtlich
constexpr float kSnapCells = 1.5f; // Kastenkanten rasten an Hauskanten ein, wenn sie so nah sind

// Zellraster mit Versatz (Zellen können links/vor dem Ursprung liegen)
struct Grid {
    int i0 = 0;
    int j0 = 0;
    int w = 0;
    int h = 0;
    std::vector<uint8_t> c;
    uint8_t& at(int i, int j) { return c[static_cast<size_t>((j - j0) * w + (i - i0))]; }
    uint8_t get(int i, int j) const {
        if (i < i0 || j < j0 || i >= i0 + w || j >= j0 + h) {
            return 0;
        }
        return c[static_cast<size_t>((j - j0) * w + (i - i0))];
    }
    int count() const {
        int n = 0;
        for (uint8_t v : c) {
            n += v ? 1 : 0;
        }
        return n;
    }
};

Grid emptyLike(const Grid& g) {
    Grid r = g;
    std::fill(r.c.begin(), r.c.end(), uint8_t{0});
    return r;
}

// Öffnen mit einem k x k Quadrat: es bleibt nur, was in ein k x k Quadrat innerhalb der Form passt
// (schmale Stege und Zipfel unter k Zellen fallen weg)
Grid opening(const Grid& g, int k) {
    Grid r = emptyLike(g);
    // Summen-Tabelle für schnelle Quadrat-Tests
    std::vector<int> sum(static_cast<size_t>((g.w + 1) * (g.h + 1)), 0);
    auto S = [&](int x, int y) -> int& { return sum[static_cast<size_t>(y * (g.w + 1) + x)]; };
    for (int y = 0; y < g.h; ++y) {
        for (int x = 0; x < g.w; ++x) {
            S(x + 1, y + 1) = S(x, y + 1) + S(x + 1, y) - S(x, y) + (g.c[static_cast<size_t>(y * g.w + x)] ? 1 : 0);
        }
    }
    for (int y = 0; y + k <= g.h; ++y) {
        for (int x = 0; x + k <= g.w; ++x) {
            if (S(x + k, y + k) - S(x, y + k) - S(x + k, y) + S(x, y) == k * k) {
                for (int yy = y; yy < y + k; ++yy) {
                    for (int xx = x; xx < x + k; ++xx) {
                        r.c[static_cast<size_t>(yy * g.w + xx)] = 1;
                    }
                }
            }
        }
    }
    return r;
}

// Nur das größte zusammenhängende Stück (Nachbarn über Kanten) behalten
Grid largestPart(const Grid& g) {
    std::vector<int> label(g.c.size(), -1);
    int best = -1;
    int bestSize = 0;
    int next = 0;
    for (size_t s = 0; s < g.c.size(); ++s) {
        if (!g.c[s] || label[s] >= 0) {
            continue;
        }
        int size = 0;
        std::deque<size_t> queue{s};
        label[s] = next;
        while (!queue.empty()) {
            const size_t cur = queue.front();
            queue.pop_front();
            ++size;
            const int x = static_cast<int>(cur) % g.w;
            const int y = static_cast<int>(cur) / g.w;
            const int nx[4] = {x - 1, x + 1, x, x};
            const int ny[4] = {y, y, y - 1, y + 1};
            for (int n = 0; n < 4; ++n) {
                if (nx[n] < 0 || ny[n] < 0 || nx[n] >= g.w || ny[n] >= g.h) {
                    continue;
                }
                const auto ni = static_cast<size_t>(ny[n] * g.w + nx[n]);
                if (g.c[ni] && label[ni] < 0) {
                    label[ni] = next;
                    queue.push_back(ni);
                }
            }
        }
        if (size > bestSize) {
            bestSize = size;
            best = next;
        }
        ++next;
    }
    Grid r = emptyLike(g);
    for (size_t s = 0; s < g.c.size(); ++s) {
        r.c[s] = (label[s] == best && best >= 0) ? 1 : 0;
    }
    return r;
}

// Zerlegung in Rechtecke (ohne Überlappung): immer das nach `score` beste Rechteck aus den noch
// freien Zellen nehmen. Rechtecke schmaler als minSide werden nicht genommen (die Zellen fallen weg).
enum class Prefer { Area, Tall, Wide };

std::vector<glm::ivec4> decompose(Grid g, int minSide, Prefer prefer) {
    std::vector<glm::ivec4> rects;
    std::vector<int> height(static_cast<size_t>(g.w), 0);
    for (int guard = 0; guard < 64; ++guard) {
        bool found = false;
        glm::ivec4 best{0};
        long long bestScore = -1;
        std::fill(height.begin(), height.end(), 0);
        for (int y = 0; y < g.h; ++y) {
            for (int x = 0; x < g.w; ++x) {
                height[static_cast<size_t>(x)] = g.c[static_cast<size_t>(y * g.w + x)] ? height[static_cast<size_t>(x)] + 1 : 0;
            }
            // Größte Rechtecke im Histogramm dieser Zeile (Stapel-Verfahren)
            std::vector<int> stack;
            for (int x = 0; x <= g.w; ++x) {
                const int cur = x < g.w ? height[static_cast<size_t>(x)] : 0;
                while (!stack.empty() && height[static_cast<size_t>(stack.back())] >= cur) {
                    const int hh = height[static_cast<size_t>(stack.back())];
                    stack.pop_back();
                    const int left = stack.empty() ? 0 : stack.back() + 1;
                    const int ww = x - left;
                    if (hh <= 0 || ww <= 0 || std::min(hh, ww) < minSide) {
                        continue;
                    }
                    long long score = 0;
                    switch (prefer) {
                    case Prefer::Area: score = static_cast<long long>(ww) * hh; break;
                    case Prefer::Tall: score = static_cast<long long>(hh) * 100000 + ww; break;
                    case Prefer::Wide: score = static_cast<long long>(ww) * 100000 + hh; break;
                    }
                    // gleich gut: weiter vorne, dann weiter links (immer dasselbe Ergebnis)
                    score = score * 4096 + (4095 - std::min(4095, (y - hh + 1) * 64 + left));
                    if (score > bestScore) {
                        bestScore = score;
                        best = {left, y - hh + 1, x, y + 1};
                        found = true;
                    }
                }
                stack.push_back(x);
            }
        }
        if (!found) {
            break;
        }
        for (int yy = best.y; yy < best.w; ++yy) {
            for (int xx = best.x; xx < best.z; ++xx) {
                g.c[static_cast<size_t>(yy * g.w + xx)] = 0;
            }
        }
        rects.push_back({best.x + g.i0, best.y + g.j0, best.z + g.i0, best.w + g.j0});
    }
    return rects;
}

int rectCells(const glm::ivec4& r) { return (r.z - r.x) * (r.w - r.y); }

// Berühren sich zwei Rechtecke an einer Kante (mit mindestens einer Zelle Länge)?
bool touching(const glm::ivec4& a, const glm::ivec4& b) {
    const int ox = std::min(a.z, b.z) - std::max(a.x, b.x);
    const int oy = std::min(a.w, b.w) - std::max(a.y, b.y);
    return ((a.z == b.x || b.z == a.x) && oy > 0) || ((a.w == b.y || b.w == a.y) && ox > 0);
}

// Flügel-Rechteck mit Höhe (Geschosse relativ zum Haus)
struct LRect {
    glm::ivec4 r{0};
    int level = 0;
};

// Nur Flügel behalten, die über Kanten mit dem größten Flügel verbunden sind (größter zuerst)
std::vector<LRect> connectedToFirst(std::vector<LRect> rects) {
    if (rects.empty()) {
        return rects;
    }
    std::sort(rects.begin(), rects.end(), [](const LRect& a, const LRect& b) {
        if (rectCells(a.r) != rectCells(b.r)) return rectCells(a.r) > rectCells(b.r);
        if (a.r.y != b.r.y) return a.r.y < b.r.y;
        return a.r.x < b.r.x;
    });
    std::vector<bool> keep(rects.size(), false);
    keep[0] = true;
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < rects.size(); ++i) {
            if (keep[i]) {
                continue;
            }
            for (size_t j = 0; j < rects.size(); ++j) {
                if (keep[j] && touching(rects[i].r, rects[j].r)) {
                    keep[i] = true;
                    changed = true;
                    break;
                }
            }
        }
    }
    std::vector<LRect> out;
    for (size_t i = 0; i < rects.size(); ++i) {
        if (keep[i]) {
            out.push_back(rects[i]);
        }
    }
    return out;
}

// Intervalle [a, b) abziehen
std::vector<glm::ivec2> subtract(std::vector<glm::ivec2> ranges, glm::ivec2 cut) {
    std::vector<glm::ivec2> out;
    for (const glm::ivec2& r : ranges) {
        if (cut.y <= r.x || cut.x >= r.y) {
            out.push_back(r);
            continue;
        }
        if (cut.x > r.x) out.push_back({r.x, cut.x});
        if (cut.y < r.y) out.push_back({cut.y, r.y});
    }
    return out;
}

} // namespace

HouseShape initialShape(const LotLayout::House& house) {
    HouseShape s;
    s.center = house.center;
    s.axisX = house.axisX;
    s.axisY = house.axisY;
    s.halfSize = house.halfSize;
    const int nx = std::max(1, static_cast<int>(std::lround(house.halfSize.x * 2.0f)));
    const int ny = std::max(1, static_cast<int>(std::lround(house.halfSize.y * 2.0f)));
    s.cell = glm::vec2(house.halfSize.x * 2.0f / static_cast<float>(nx), house.halfSize.y * 2.0f / static_cast<float>(ny));
    s.wings = {{0, 0, nx, ny}};
    return s;
}

bool sameFrame(const HouseShape& shape, const LotLayout::House& house) {
    return glm::distance(shape.center, house.center) < 0.05f && glm::dot(shape.axisX, house.axisX) > 0.999f &&
           glm::dot(shape.axisY, house.axisY) > 0.999f && std::abs(shape.halfSize.x - house.halfSize.x) < 0.05f &&
           std::abs(shape.halfSize.y - house.halfSize.y) < 0.05f;
}

glm::vec2 shapeLocal(const HouseShape& shape, glm::vec2 world) {
    const glm::vec2 d = world - shape.center;
    return {glm::dot(d, shape.axisX), glm::dot(d, shape.axisY)};
}

glm::vec2 shapeWorld(const HouseShape& shape, glm::vec2 local) {
    return shape.center + shape.axisX * local.x + shape.axisY * local.y;
}

WingBox cellBox(const HouseShape& shape, const glm::ivec4& c) {
    WingBox b;
    b.lo = -shape.halfSize + glm::vec2(static_cast<float>(c.x), static_cast<float>(c.y)) * shape.cell;
    b.hi = -shape.halfSize + glm::vec2(static_cast<float>(c.z), static_cast<float>(c.w)) * shape.cell;
    return b;
}

std::vector<WingBox> shapeWings(const HouseShape& shape) {
    std::vector<WingBox> out;
    for (const glm::ivec4& w : shape.wings) {
        out.push_back(cellBox(shape, w));
    }
    return out;
}

float shapeArea(const HouseShape& shape) {
    if (shape.blocks.empty() && shape.cuts.empty()) {
        int cells = 0;
        for (const glm::ivec4& w : shape.wings) {
            cells += rectCells(w);
        }
        return static_cast<float>(cells) * shape.cell.x * shape.cell.y;
    }
    // Mit freien Blöcken: Summe der Teile (Überlappungen zählen doppelt, reicht als Angabe)
    float area = 0.0f;
    for (size_t i = 0; i < pieceCount(shape); ++i) {
        for (const std::vector<glm::vec2>& p : piecePolygons(shape, i)) {
            area += std::abs(signedArea(p));
        }
    }
    return area;
}

std::vector<std::pair<glm::vec2, glm::vec2>> shapeOutline(const HouseShape& shape) {
    std::vector<std::pair<glm::vec2, glm::vec2>> out;
    auto P = [&](int i, int j) {
        return -shape.halfSize + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * shape.cell;
    };
    for (size_t a = 0; a < shape.wings.size(); ++a) {
        const glm::ivec4& w = shape.wings[a];
        // vorne (j = w.y), hinten (j = w.w): Bereiche in i; links (i = w.x), rechts (i = w.z): Bereiche in j
        std::array<std::vector<glm::ivec2>, 4> sides = {std::vector<glm::ivec2>{{w.x, w.z}}, std::vector<glm::ivec2>{{w.x, w.z}},
                                                        std::vector<glm::ivec2>{{w.y, w.w}}, std::vector<glm::ivec2>{{w.y, w.w}}};
        for (size_t b = 0; b < shape.wings.size(); ++b) {
            if (a == b) {
                continue;
            }
            const glm::ivec4& o = shape.wings[b];
            if (o.w == w.y) sides[0] = subtract(sides[0], {o.x, o.z});
            if (o.y == w.w) sides[1] = subtract(sides[1], {o.x, o.z});
            if (o.z == w.x) sides[2] = subtract(sides[2], {o.y, o.w});
            if (o.x == w.z) sides[3] = subtract(sides[3], {o.y, o.w});
        }
        for (const glm::ivec2& r : sides[0]) out.emplace_back(P(r.x, w.y), P(r.y, w.y));
        for (const glm::ivec2& r : sides[1]) out.emplace_back(P(r.x, w.w), P(r.y, w.w));
        for (const glm::ivec2& r : sides[2]) out.emplace_back(P(w.x, r.x), P(w.x, r.y));
        for (const glm::ivec2& r : sides[3]) out.emplace_back(P(w.z, r.x), P(w.z, r.y));
    }
    return out;
}

ShapeEdit editShape(const HouseShape& shape, glm::vec2 aLocal, glm::vec2 bLocal, bool cut,
                    const std::function<bool(glm::vec2, glm::vec2)>& allowed, std::optional<int> forceLevel) {
    ShapeEdit result;
    const int nx0 = std::max(1, static_cast<int>(std::lround(shape.halfSize.x * 2.0f / shape.cell.x)));
    const int ny0 = std::max(1, static_cast<int>(std::lround(shape.halfSize.y * 2.0f / shape.cell.y)));
    const int minSide = std::clamp(std::min(nx0, ny0), 2, 3); // Flügel mindestens 3 m (sehr kleine Häuser: 2 m)

    // --- Kasten auf das Raster legen; Kanten rasten an vorhandenen Hauskanten ein ---
    std::vector<int> edgesI;
    std::vector<int> edgesJ;
    for (const glm::ivec4& w : shape.wings) {
        edgesI.push_back(w.x);
        edgesI.push_back(w.z);
        edgesJ.push_back(w.y);
        edgesJ.push_back(w.w);
    }
    auto snapEdge = [&](float v, const std::vector<int>& edges) {
        int best = static_cast<int>(std::lround(v));
        float bestD = kSnapCells;
        for (int e : edges) {
            const float d = std::abs(v - static_cast<float>(e));
            if (d < bestD) {
                bestD = d;
                best = e;
            }
        }
        return best;
    };
    const glm::vec2 fa = (aLocal + shape.halfSize) / shape.cell;
    const glm::vec2 fb = (bLocal + shape.halfSize) / shape.cell;
    glm::ivec4 box;
    box.x = snapEdge(std::min(fa.x, fb.x), edgesI);
    box.z = snapEdge(std::max(fa.x, fb.x), edgesI);
    box.y = snapEdge(std::min(fa.y, fb.y), edgesJ);
    box.w = snapEdge(std::max(fa.y, fb.y), edgesJ);
    box.x = std::clamp(box.x, -kReach, nx0 + kReach);
    box.z = std::clamp(box.z, -kReach, nx0 + kReach);
    box.y = std::clamp(box.y, -kReach, ny0 + kReach);
    box.w = std::clamp(box.w, -kReach, ny0 + kReach);
    result.box = box;
    result.boxValid = box.z > box.x && box.w > box.y;
    if (box.z - box.x < 2 || box.w - box.y < 2) {
        result.problem = "Kasten zu klein (mindestens 2 m)";
        return result;
    }

    // --- Raster mit dem alten Grundriss ---
    Grid g;
    g.i0 = box.x;
    g.j0 = box.y;
    int i1 = box.z;
    int j1 = box.w;
    for (const glm::ivec4& w : shape.wings) {
        g.i0 = std::min(g.i0, w.x);
        g.j0 = std::min(g.j0, w.y);
        i1 = std::max(i1, w.z);
        j1 = std::max(j1, w.w);
    }
    g.i0 -= 1;
    g.j0 -= 1;
    g.w = i1 + 1 - g.i0;
    g.h = j1 + 1 - g.j0;
    g.c.assign(static_cast<size_t>(g.w * g.h), 0);
    // Höhe je Zelle (Geschosse relativ zum Haus), gleich indiziert wie g.c
    std::vector<int> lv(g.c.size(), 0);
    auto cellIndex = [&](int i, int j) { return static_cast<size_t>((j - g.j0) * g.w + (i - g.i0)); };
    for (size_t k = 0; k < shape.wings.size(); ++k) {
        const glm::ivec4& w = shape.wings[k];
        for (int j = w.y; j < w.w; ++j) {
            for (int i = w.x; i < w.z; ++i) {
                g.at(i, j) = 1;
                lv[cellIndex(i, j)] = wingLevel(shape, k);
            }
        }
    }
    const Grid before = g;
    const std::vector<int> lvBefore = lv;

    // Höhe neuer Zellen: wie der Flügel, an dem der Kasten am längsten anliegt (sonst wie das Haus)
    int newLevel = 0;
    if (!cut) {
        std::map<int, int> contact;
        for (int j = box.y; j < box.w; ++j) {
            for (int i = box.x; i < box.z; ++i) {
                if (before.get(i, j)) {
                    continue;
                }
                const int ni[4] = {i - 1, i + 1, i, i};
                const int nj[4] = {j, j, j - 1, j + 1};
                for (int n = 0; n < 4; ++n) {
                    if (before.get(ni[n], nj[n])) {
                        ++contact[lvBefore[cellIndex(ni[n], nj[n])]];
                    }
                }
            }
        }
        int best = 0;
        for (const auto& [level, count] : contact) {
            if (count > best || (count == best && std::abs(level) < std::abs(newLevel))) {
                best = count;
                newLevel = level;
            }
        }
    }
    if (!cut && forceLevel) {
        newLevel = *forceLevel; // Block mit eigener Höhe
    }

    // --- Kasten anwenden ---
    int placed = 0;
    for (int j = box.y; j < box.w; ++j) {
        for (int i = box.x; i < box.z; ++i) {
            if (cut) {
                g.at(i, j) = 0;
            } else if (g.get(i, j) && forceLevel && lv[cellIndex(i, j)] < newLevel) {
                lv[cellIndex(i, j)] = newLevel; // höherer Block über dem Haus: dort wird es so hoch
                ++placed;
            } else if (!g.get(i, j)) {
                const WingBox cb = cellBox(shape, {i, j, i + 1, j + 1});
                if (allowed(cb.lo, cb.hi)) {
                    g.at(i, j) = 1;
                    lv[cellIndex(i, j)] = newLevel;
                    ++placed;
                }
            }
        }
    }
    if (!cut && placed == 0) {
        bool inside = true;
        for (int j = box.y; j < box.w && inside; ++j) {
            for (int i = box.x; i < box.z && inside; ++i) {
                inside = before.get(i, j) != 0;
            }
        }
        result.problem = inside ? "Hier steht schon Haus" : "Kein Platz: Grundstücksrand, Nachbarhaus oder Anbau im Weg";
        return result;
    }

    // --- Aufräumen: schmale Reste weg, ein zusammenhängender Baukörper ---
    const Grid clean = largestPart(opening(g, minSide));
    auto levelsIn = [&]() {
        std::set<int> out;
        for (size_t s = 0; s < clean.c.size(); ++s) {
            if (clean.c[s]) {
                out.insert(lv[s]);
            }
        }
        return out;
    };
    auto levelGrid = [&](int level) {
        Grid r = emptyLike(clean);
        for (size_t s = 0; s < clean.c.size(); ++s) {
            r.c[s] = (clean.c[s] && lv[s] == level) ? 1 : 0;
        }
        return r;
    };
    // Schmale Stücke einer Höhe (unter einem Flügel Breite) bekommen die Höhe ihrer Nachbarzellen
    for (int pass = 0; pass < 3; ++pass) {
        const std::set<int> levels = levelsIn();
        if (levels.size() < 2) {
            break;
        }
        std::vector<uint8_t> orphan(clean.c.size(), 0);
        bool any = false;
        for (int level : levels) {
            const Grid gl = levelGrid(level);
            const Grid kept = opening(gl, minSide);
            for (size_t s = 0; s < gl.c.size(); ++s) {
                if (gl.c[s] && !kept.c[s]) {
                    orphan[s] = 1;
                    any = true;
                }
            }
        }
        if (!any) {
            break;
        }
        for (bool changed = true; changed;) {
            changed = false;
            for (size_t s = 0; s < clean.c.size(); ++s) {
                if (!orphan[s]) {
                    continue;
                }
                const int x = static_cast<int>(s) % clean.w;
                const int y = static_cast<int>(s) / clean.w;
                std::map<int, int> around;
                const int nx[4] = {x - 1, x + 1, x, x};
                const int ny[4] = {y, y, y - 1, y + 1};
                for (int n = 0; n < 4; ++n) {
                    if (nx[n] < 0 || ny[n] < 0 || nx[n] >= clean.w || ny[n] >= clean.h) {
                        continue;
                    }
                    const auto ns = static_cast<size_t>(ny[n] * clean.w + nx[n]);
                    if (clean.c[ns] && !orphan[ns]) {
                        ++around[lv[ns]];
                    }
                }
                if (around.empty()) {
                    continue;
                }
                int best = 0;
                int bestLevel = 0;
                for (const auto& [level, count] : around) {
                    if (count > best) {
                        best = count;
                        bestLevel = level;
                    }
                }
                lv[s] = bestLevel;
                orphan[s] = 0;
                changed = true;
            }
        }
    }

    // --- In Flügel zerlegen: je Höhe für sich, dann der beste von drei Versuchen ---
    const std::set<int> levels = levelsIn();
    std::vector<LRect> bestRects;
    int bestCells = -1;
    for (Prefer p : {Prefer::Area, Prefer::Tall, Prefer::Wide}) {
        std::vector<LRect> rects;
        for (int level : levels) {
            for (const glm::ivec4& r : decompose(levelGrid(level), minSide, p)) {
                rects.push_back({r, level});
            }
        }
        rects = connectedToFirst(std::move(rects));
        int cells = 0;
        for (const LRect& r : rects) {
            cells += rectCells(r.r);
        }
        // mehr behaltene Fläche zuerst, dann weniger Flügel
        if (cells > bestCells || (cells == bestCells && rects.size() < bestRects.size())) {
            bestCells = cells;
            bestRects = std::move(rects);
        }
    }
    if (bestRects.empty() || static_cast<float>(bestCells) * shape.cell.x * shape.cell.y < 9.0f) {
        result.problem = "Vom Haus bliebe zu wenig übrig";
        return result;
    }
    if (bestRects.size() > static_cast<size_t>(kMaxWings)) {
        result.problem = "Zu verwinkelt (höchstens 12 Flügel)";
        return result;
    }
    // Hat sich etwas geändert? (Grundriss oder Höhen)
    Grid after = emptyLike(before);
    std::vector<int> lvAfter(after.c.size(), 0);
    for (const LRect& r : bestRects) {
        for (int j = r.r.y; j < r.r.w; ++j) {
            for (int i = r.r.x; i < r.r.z; ++i) {
                if (i >= after.i0 && j >= after.j0 && i < after.i0 + after.w && j < after.j0 + after.h) {
                    after.at(i, j) = 1;
                    lvAfter[cellIndex(i, j)] = r.level;
                }
            }
        }
    }
    bool same = after.c == before.c;
    for (size_t s = 0; same && s < after.c.size(); ++s) {
        same = !after.c[s] || lvAfter[s] == lvBefore[s];
    }
    if (same) {
        result.problem = cut ? "Der Kasten muss das Haus treffen (Reste unter 3 m fallen weg)"
                             : "Der Anbau muss am Haus liegen und mindestens 3 m breit sein";
        return result;
    }
    result.ok = true;
    result.shape = shape;
    result.shape.wings.clear();
    result.shape.levels.clear();
    for (const LRect& r : bestRects) {
        result.shape.wings.push_back(r.r);
        result.shape.levels.push_back(r.level);
    }
    return result;
}

int wingAt(const HouseShape& shape, glm::vec2 local) {
    for (size_t b = shape.blocks.size(); b-- > 0;) {
        if (pointInPolygon(shape.blocks[b].poly, local)) {
            return static_cast<int>(shape.wings.size() + b);
        }
    }
    for (size_t k = 0; k < shape.wings.size(); ++k) {
        const WingBox b = cellBox(shape, shape.wings[k]);
        if (local.x >= b.lo.x && local.x <= b.hi.x && local.y >= b.lo.y && local.y <= b.hi.y) {
            bool cutAway = false;
            for (const std::vector<glm::vec2>& c : shape.cuts) {
                cutAway = cutAway || pointInPolygon(c, local);
            }
            if (!cutAway) {
                return static_cast<int>(k);
            }
        }
    }
    return -1;
}

namespace {

Polyline rectPolygon(const WingBox& b) { return {b.lo, {b.hi.x, b.lo.y}, b.hi, {b.lo.x, b.hi.y}}; }

Polyline counterClockwise(Polyline p) {
    if (signedArea(p) < 0.0f) {
        std::reverse(p.begin(), p.end());
    }
    return p;
}

// Rest, der sich lohnt (nicht nur ein schmaler Splitter)
bool usablePiece(const Polyline& p) {
    const float area = std::abs(signedArea(p));
    float perimeter = 0.0f;
    for (size_t i = 0; i < p.size(); ++i) {
        perimeter += glm::distance(p[i], p[(i + 1) % p.size()]);
    }
    return area >= 1.5f && perimeter > 0.0f && 2.0f * area / perimeter >= 0.4f;
}

} // namespace

std::vector<std::vector<glm::vec2>> piecePolygons(const HouseShape& shape, size_t piece) {
    if (piece >= shape.wings.size()) {
        const size_t b = piece - shape.wings.size();
        if (b < shape.blocks.size()) {
            return {counterClockwise(shape.blocks[b].poly)};
        }
        return {};
    }
    std::vector<Polyline> parts = {rectPolygon(cellBox(shape, shape.wings[piece]))};
    for (const std::vector<glm::vec2>& c : shape.cuts) {
        std::vector<Polyline> next;
        for (const Polyline& p : parts) {
            if (!polygonsOverlap(p, c)) {
                next.push_back(p);
                continue;
            }
            for (const Polyline& q : polygonDifference(p, c)) {
                const Polyline r = removeCollinearPoints(q, 0.01f);
                if (r.size() >= 3 && usablePiece(r)) {
                    next.push_back(counterClockwise(r));
                }
            }
        }
        parts = std::move(next);
    }
    return parts;
}

bool wingIsCut(const HouseShape& shape, size_t wing) {
    if (wing >= shape.wings.size() || shape.cuts.empty()) {
        return false;
    }
    const std::vector<std::vector<glm::vec2>> parts = piecePolygons(shape, wing);
    if (parts.size() != 1) {
        return true;
    }
    const WingBox b = cellBox(shape, shape.wings[wing]);
    const float full = (b.hi.x - b.lo.x) * (b.hi.y - b.lo.y);
    return std::abs(std::abs(signedArea(parts[0])) - full) > 0.05f;
}

std::string checkPieces(const HouseShape& shape) {
    std::vector<Polyline> parts;
    for (size_t i = 0; i < pieceCount(shape); ++i) {
        for (const std::vector<glm::vec2>& p : piecePolygons(shape, i)) {
            parts.push_back(p);
        }
    }
    if (parts.empty()) {
        return "Vom Haus bliebe nichts übrig";
    }
    std::vector<bool> seen(parts.size(), false);
    std::vector<size_t> open = {0};
    seen[0] = true;
    size_t reached = 1;
    while (!open.empty()) {
        const size_t k = open.back();
        open.pop_back();
        for (size_t j = 0; j < parts.size(); ++j) {
            if (!seen[j] && polygonsTouch(parts[k], parts[j], 0.05f)) {
                seen[j] = true;
                ++reached;
                open.push_back(j);
            }
        }
    }
    return reached < parts.size() ? "Das Haus würde in getrennte Stücke zerfallen" : std::string();
}

} // namespace tt
