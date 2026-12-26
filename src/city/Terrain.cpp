#include "city/Terrain.h"

#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "geometry/Polygon.h"
#include "render/Materials.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <thread>

namespace tt {

namespace {

// Breite der Böschung im geglätteten Stufenfeld (kleiner = steiler)
constexpr float kBankWidth = 0.13f;
// Ufer: so weit (m) steigt das Ufer vom Wasser bis auf Bodenhöhe
constexpr float kShore = 1.6f;

const glm::vec3 kGrassColor(0.40f, 0.55f, 0.30f);
const glm::vec3 kRockColor(0.56f, 0.53f, 0.50f);
const glm::vec3 kMudColor(0.36f, 0.32f, 0.28f); // Flussbett, Ufer

uint32_t hash2(int x, int z, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(z) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

float valueNoise(glm::vec2 p, uint32_t seed) {
    const glm::vec2 i = glm::floor(p);
    const glm::vec2 f = p - i;
    const glm::vec2 u = f * f * (3.0f - 2.0f * f);
    auto v = [&](int dx, int dz) {
        return static_cast<float>(hash2(static_cast<int>(i.x) + dx, static_cast<int>(i.y) + dz, seed) & 0xFFFF) / 65535.0f;
    };
    return glm::mix(glm::mix(v(0, 0), v(1, 0), u.x), glm::mix(v(0, 1), v(1, 1), u.x), u.y);
}

float fbm(glm::vec2 p, uint32_t seed, int octaves) {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    for (int o = 0; o < octaves; ++o) {
        sum += valueNoise(p, seed + static_cast<uint32_t>(o) * 101u) * amp;
        norm += amp;
        p = p * 2.03f + glm::vec2(17.1f, 9.3f);
        amp *= 0.5f;
    }
    return sum / norm;
}

// Catmull-Rom
float cr(float a, float b, float c, float d, float t) {
    return b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
}

float terrace(float s) {
    const float base = std::floor(s);
    const float t = std::clamp((s - base - (0.5f - kBankWidth)) / (2.0f * kBankWidth), 0.0f, 1.0f);
    return Terrain::kStep * (base + t * t * (3.0f - 2.0f * t));
}

// Flussbett nach Abstand zum Ufer (negativ = im Wasser)
float riverBed(float e) {
    if (e <= 0.0f) {
        return glm::mix(-1.8f, -0.75f, glm::smoothstep(-4.0f, 0.0f, e));
    }
    return glm::mix(-0.75f, 0.0f, glm::smoothstep(0.0f, kShore, e));
}

} // namespace

Terrain::Terrain(uint32_t seed) : m_seed(seed) {}

Terrain::ChunkKey Terrain::chunkOf(glm::vec2 p) {
    return {static_cast<int>(std::floor(p.x / kChunkSize)), static_cast<int>(std::floor(p.y / kChunkSize))};
}

// ---------------------------------------------------------------------------
// Erzeugen
// ---------------------------------------------------------------------------

float Terrain::riverNoise(glm::vec2 q) const {
    // Rund um den Start (Teststadt) wird der Wert von null weggeschoben: die Nulllinien biegen
    // um die Stadt herum, statt dort zu enden
    const float side = (fbm(glm::vec2(0.0f), m_seed + 911u, 2) >= 0.5f) ? 1.0f : -1.0f;
    const float away = 0.6f * (1.0f - glm::smoothstep(150.0f, 380.0f, glm::length(q)));
    return fbm(q / 650.0f, m_seed + 911u, 2) - 0.5f + side * away;
}

float Terrain::generatedRiverEdge(glm::vec2 p) const {
    // Flüsse = Nulllinien eines sehr weiten Rauschens; Abstand ~ |r| / |Steigung|
    auto rf = [&](glm::vec2 q) { return riverNoise(q); };
    const float r = rf(p);
    const float e = 3.0f;
    const glm::vec2 grad((rf(p + glm::vec2(e, 0.0f)) - rf(p - glm::vec2(e, 0.0f))) / (2.0f * e),
                         (rf(p + glm::vec2(0.0f, e)) - rf(p - glm::vec2(0.0f, e))) / (2.0f * e));
    // Untergrenze der Steigung: an Sattelpunkten des Rauschens (Steigung fast 0) würde der
    // Abstand riesig und der Fluss risse ab
    const float g = std::max(glm::length(grad), 0.0007f);
    const float d = std::abs(r) / g;
    const float halfWidth = 4.0f + 3.5f * valueNoise(p / 260.0f, m_seed + 5u);
    return std::min(d - halfWidth, 400.0f);
}

int Terrain::generatedLevel(glm::vec2 p, float riverEdge) const {
    const float h = fbm(p / 90.0f, m_seed, 3);
    const int l = std::clamp(static_cast<int>(std::floor(h * 11.0f - 4.7f)), 0, 6);
    // Tal zum Fluss: 6 m ebener Uferstreifen, dann alle 7 m eine Stufe höher
    const int valley = std::max(0, static_cast<int>(std::floor((riverEdge - 6.0f) / 7.0f)));
    return std::min(l, valley);
}

void Terrain::computeRivers(Chunk& ch, int cx, int cz) const {
    const glm::vec2 lo = glm::vec2(static_cast<float>(cx), static_cast<float>(cz)) * kChunkSize;
    const glm::vec2 hi = lo + glm::vec2(kChunkSize);
    for (int j = 0; j < kChunkCells; ++j) {
        for (int i = 0; i < kChunkCells; ++i) {
            const glm::vec2 p = cellCenter(glm::ivec2(cx * kChunkCells + i, cz * kChunkCells + j));
            ch.riverEdge[static_cast<size_t>(j * kChunkCells + i)] = generatedRiverEdge(p);
        }
    }
    for (const River& r : m_rivers) {
        const float reach = r.halfWidth + 120.0f;
        if (hi.x < r.lo.x - reach || lo.x > r.hi.x + reach || hi.y < r.lo.y - reach || lo.y > r.hi.y + reach) {
            continue;
        }
        for (int j = 0; j < kChunkCells; ++j) {
            for (int i = 0; i < kChunkCells; ++i) {
                const glm::vec2 p = cellCenter(glm::ivec2(cx * kChunkCells + i, cz * kChunkCells + j));
                float& e = ch.riverEdge[static_cast<size_t>(j * kChunkCells + i)];
                e = std::min(e, closestPointOnPolyline(r.path, p).distance - r.halfWidth);
            }
        }
    }
    // Aufgefüllte Stellen: dort ist Land, das Ufer läuft rund um den Kreis
    for (const glm::vec3& f : m_fills) {
        const float reach = f.z + 4.0f;
        if (hi.x < f.x - reach || lo.x > f.x + reach || hi.y < f.y - reach || lo.y > f.y + reach) {
            continue;
        }
        for (int j = 0; j < kChunkCells; ++j) {
            for (int i = 0; i < kChunkCells; ++i) {
                const glm::vec2 p = cellCenter(glm::ivec2(cx * kChunkCells + i, cz * kChunkCells + j));
                float& e = ch.riverEdge[static_cast<size_t>(j * kChunkCells + i)];
                e = std::max(e, f.z - glm::distance(p, glm::vec2(f.x, f.y)));
            }
        }
    }
}

Terrain::Chunk& Terrain::chunk(int cx, int cz) const {
    const int64_t k = key64(cx, cz);
    auto it = m_chunks.find(k);
    if (it != m_chunks.end()) {
        return *it->second;
    }
    auto ch = std::make_unique<Chunk>();
    computeRivers(*ch, cx, cz);
    for (int j = 0; j < kChunkCells; ++j) {
        for (int i = 0; i < kChunkCells; ++i) {
            const size_t idx = static_cast<size_t>(j * kChunkCells + i);
            const glm::vec2 p = cellCenter(glm::ivec2(cx * kChunkCells + i, cz * kChunkCells + j));
            ch->levels[idx] = static_cast<int8_t>(generatedLevel(p, ch->riverEdge[idx]));
        }
    }
    Chunk& ref = *ch;
    m_chunks.emplace(k, std::move(ch));
    return ref;
}

Terrain::Chunk& Terrain::chunkOfCell(glm::ivec2 c, int& index) const {
    const int cx = floorDiv(c.x, kChunkCells);
    const int cz = floorDiv(c.y, kChunkCells);
    index = (c.y - cz * kChunkCells) * kChunkCells + (c.x - cx * kChunkCells);
    return chunk(cx, cz);
}

int Terrain::level(glm::ivec2 c) const {
    int idx = 0;
    return chunkOfCell(c, idx).levels[static_cast<size_t>(idx)];
}

void Terrain::setLevel(glm::ivec2 c, int l) {
    int idx = 0;
    int8_t& cell = chunkOfCell(c, idx).levels[static_cast<size_t>(idx)];
    m_before.try_emplace(key64(c.x, c.y), cell);
    cell = static_cast<int8_t>(l);
}

bool Terrain::hasPendingChange() const {
    if (m_dirty.z >= m_dirty.x) {
        return true;
    }
    return std::any_of(m_before.begin(), m_before.end(), [&](const auto& b) {
        return level({static_cast<int>(b.first >> 32), static_cast<int>(static_cast<uint32_t>(b.first))}) != b.second;
    });
}

float Terrain::riverEdge(glm::ivec2 c) const {
    int idx = 0;
    return chunkOfCell(c, idx).riverEdge[static_cast<size_t>(idx)];
}

void Terrain::computeField(Chunk& ch, int cx, int cz) const {
    // Zweimal Binomialfilter [1 4 6 4 1] je Achse über die Stufen (4 Zellen Rand aus den Nachbarn)
    constexpr int B = kChunkCells + 8;
    std::vector<float> a(static_cast<size_t>(B * B));
    std::vector<float> b(a.size());
    const int ox = cx * kChunkCells - 4;
    const int oz = cz * kChunkCells - 4;
    for (int j = 0; j < B; ++j) {
        for (int i = 0; i < B; ++i) {
            a[static_cast<size_t>(j * B + i)] = static_cast<float>(level(glm::ivec2(ox + i, oz + j)));
        }
    }
    const float w[5] = {1.0f / 16.0f, 4.0f / 16.0f, 6.0f / 16.0f, 4.0f / 16.0f, 1.0f / 16.0f};
    auto pass = [&](const std::vector<float>& src, std::vector<float>& dst, int x0, int x1, int z0, int z1, bool horizontal) {
        for (int j = z0; j < z1; ++j) {
            for (int i = x0; i < x1; ++i) {
                float s = 0.0f;
                for (int k = -2; k <= 2; ++k) {
                    s += w[k + 2] * (horizontal ? src[static_cast<size_t>(j * B + i + k)] : src[static_cast<size_t>((j + k) * B + i)]);
                }
                dst[static_cast<size_t>(j * B + i)] = s;
            }
        }
    };
    pass(a, b, 2, B - 2, 0, B, true);
    pass(b, a, 2, B - 2, 2, B - 2, false);
    pass(a, b, 4, B - 4, 2, B - 2, true);
    pass(b, a, 4, B - 4, 4, B - 4, false);
    for (int j = 0; j < kChunkCells; ++j) {
        for (int i = 0; i < kChunkCells; ++i) {
            ch.field[static_cast<size_t>(j * kChunkCells + i)] = a[static_cast<size_t>((j + 4) * B + i + 4)];
        }
    }
    ch.fieldValid = true;
}

float Terrain::field(glm::ivec2 c) const {
    const int cx = floorDiv(c.x, kChunkCells);
    const int cz = floorDiv(c.y, kChunkCells);
    Chunk& ch = chunk(cx, cz);
    if (!ch.fieldValid) {
        computeField(ch, cx, cz);
    }
    return ch.field[static_cast<size_t>((c.y - cz * kChunkCells) * kChunkCells + (c.x - cx * kChunkCells))];
}

// ---------------------------------------------------------------------------
// Abfragen
// ---------------------------------------------------------------------------

float Terrain::fieldAt(glm::vec2 p) const {
    const float gx = p.x / kCell - 0.5f;
    const float gz = p.y / kCell - 0.5f;
    const int ix = static_cast<int>(std::floor(gx));
    const int iz = static_cast<int>(std::floor(gz));
    const float tx = gx - static_cast<float>(ix);
    const float tz = gz - static_cast<float>(iz);
    float v[4][4];
    const int cx = floorDiv(ix - 1, kChunkCells);
    const int cz = floorDiv(iz - 1, kChunkCells);
    if (cx == floorDiv(ix + 2, kChunkCells) && cz == floorDiv(iz + 2, kChunkCells)) {
        // schneller Weg: alle 16 Werte im selben Chunk
        Chunk& ch = chunk(cx, cz);
        if (!ch.fieldValid) {
            computeField(ch, cx, cz);
        }
        for (int j = 0; j < 4; ++j) {
            for (int i = 0; i < 4; ++i) {
                v[j][i] = ch.field[static_cast<size_t>((iz - 1 + j - cz * kChunkCells) * kChunkCells + (ix - 1 + i - cx * kChunkCells))];
            }
        }
    } else {
        for (int j = 0; j < 4; ++j) {
            for (int i = 0; i < 4; ++i) {
                v[j][i] = field(glm::ivec2(ix - 1 + i, iz - 1 + j));
            }
        }
    }
    float rows[4];
    for (int j = 0; j < 4; ++j) {
        rows[j] = cr(v[j][0], v[j][1], v[j][2], v[j][3], tx);
    }
    return cr(rows[0], rows[1], rows[2], rows[3], tz);
}

float Terrain::riverEdgeAt(glm::vec2 p) const {
    const float gx = p.x / kCell - 0.5f;
    const float gz = p.y / kCell - 0.5f;
    const int ix = static_cast<int>(std::floor(gx));
    const int iz = static_cast<int>(std::floor(gz));
    const float tx = gx - static_cast<float>(ix);
    const float tz = gz - static_cast<float>(iz);
    return glm::mix(glm::mix(riverEdge({ix, iz}), riverEdge({ix + 1, iz}), tx),
                    glm::mix(riverEdge({ix, iz + 1}), riverEdge({ix + 1, iz + 1}), tx), tz);
}

glm::vec2 Terrain::riverFlowAt(glm::vec2 p) const {
    // erzeugte Flüsse: entlang der Nulllinie des Rauschens
    auto rf = [&](glm::vec2 q) { return riverNoise(q); };
    const float e = 3.0f;
    const glm::vec2 grad((rf(p + glm::vec2(e, 0.0f)) - rf(p - glm::vec2(e, 0.0f))),
                         (rf(p + glm::vec2(0.0f, e)) - rf(p - glm::vec2(0.0f, e))));
    glm::vec2 flow = glm::length(grad) > 1e-9f ? glm::normalize(glm::vec2(-grad.y, grad.x)) : glm::vec2(1.0f, 0.0f);
    float best = generatedRiverEdge(p);
    for (const River& r : m_rivers) {
        const ClosestPoint cp = closestPointOnPolyline(r.path, p);
        if (cp.distance - r.halfWidth < best && cp.segment + 1 < r.path.size()) {
            best = cp.distance - r.halfWidth;
            const glm::vec2 d = r.path[cp.segment + 1] - r.path[cp.segment];
            if (glm::length(d) > 1e-6f) {
                flow = glm::normalize(d);
            }
        }
    }
    return flow;
}

float Terrain::heightAt(glm::vec2 p) const {
    float h = terrace(fieldAt(p));
    const float e = riverEdgeAt(p);
    if (e < kShore) {
        h = std::min(h, riverBed(e));
    }
    // Im Grundstück: keine Straßenböschung, und nie über der Platte
    if (const std::optional<float> cap = coverCap(p)) {
        return std::min(h, *cap);
    }
    float road = 0.0f;
    const float w = corridorBlend(p, road);
    if (w > 0.0f) {
        h = glm::mix(h, road, w);
    }
    return h;
}

glm::vec3 Terrain::normalAt(glm::vec2 p) const {
    const float e = 0.2f;
    const float dx = heightAt(p + glm::vec2(e, 0.0f)) - heightAt(p - glm::vec2(e, 0.0f));
    const float dz = heightAt(p + glm::vec2(0.0f, e)) - heightAt(p - glm::vec2(0.0f, e));
    return glm::normalize(glm::vec3(-dx, 2.0f * e, -dz));
}

int Terrain::levelAt(glm::vec2 p) const { return level(cellOf(p)); }

std::optional<glm::vec3> Terrain::raycast(glm::vec3 origin, glm::vec3 dir, float maxT) const {
    auto above = [&](float tt) {
        const glm::vec3 q = origin + dir * tt;
        // Wasser zählt als Boden (man klickt auf die Wasseroberfläche)
        return q.y - std::max(heightAt(glm::vec2(q.x, q.z)), kWaterLevel);
    };
    float t = 0.0f;
    float gap = above(0.0f);
    if (gap < 0.0f) {
        return std::nullopt;
    }
    for (int i = 0; i < 4000 && t < maxT; ++i) {
        const float prevT = t;
        t += std::clamp(gap * 0.6f, 0.15f, 8.0f);
        gap = above(t);
        if (gap < 0.0f) {
            float lo = prevT;
            float hi = t;
            for (int k = 0; k < 20; ++k) {
                const float mid = 0.5f * (lo + hi);
                (above(mid) < 0.0f ? hi : lo) = mid;
            }
            return origin + dir * hi;
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Ändern
// ---------------------------------------------------------------------------

void Terrain::markDirty(glm::ivec2 lo, glm::ivec2 hi) {
    if (m_dirty.z < m_dirty.x) {
        m_dirty = glm::ivec4(lo, hi);
    } else {
        m_dirty = glm::ivec4(glm::min(glm::ivec2(m_dirty.x, m_dirty.y), lo), glm::max(glm::ivec2(m_dirty.z, m_dirty.w), hi));
    }
}

int Terrain::raise(glm::vec2 center, float radius, int delta, const std::function<bool(glm::vec2)>& locked) {
    const glm::ivec2 lo = cellOf(center - glm::vec2(radius));
    const glm::ivec2 hi = cellOf(center + glm::vec2(radius));
    int changed = 0;
    for (int z = lo.y; z <= hi.y; ++z) {
        for (int x = lo.x; x <= hi.x; ++x) {
            const glm::ivec2 c(x, z);
            const glm::vec2 p = cellCenter(c);
            if (glm::distance(p, center) > radius || (locked && locked(p))) {
                continue;
            }
            const int l = level(c);
            const int nl = std::clamp(l + delta, kMinLevel, kMaxLevel);
            if (nl != l) {
                setLevel(c, nl);
                ++changed;
            }
        }
    }
    if (changed > 0) {
        commit();
    }
    return changed;
}

int Terrain::flattenArea(glm::vec2 lo, glm::vec2 hi, const std::function<bool(glm::vec2, int&, int&)>& rule) {
    const glm::ivec2 a = cellOf(lo);
    const glm::ivec2 b = cellOf(hi);
    int changed = 0;
    for (int z = a.y; z <= b.y; ++z) {
        for (int x = a.x; x <= b.x; ++x) {
            const glm::ivec2 c(x, z);
            int target = 0;
            int cap = 0;
            if (!rule(cellCenter(c), target, cap)) {
                continue;
            }
            const auto key = key64(x, z);
            const auto found = m_anchors.find(key);
            m_anchors[key] = found == m_anchors.end() ? cap : std::min(found->second, cap);
            if (level(c) != target) {
                setLevel(c, target);
                ++changed;
            }
        }
    }
    return changed;
}

void Terrain::limitSlopes(float metersPerLevel) {
    if (m_anchors.empty()) {
        return;
    }
    glm::ivec2 lo(INT_MAX);
    glm::ivec2 hi(INT_MIN);
    for (const auto& [k, capLevel] : m_anchors) {
        const glm::ivec2 c(static_cast<int>(k >> 32), static_cast<int>(static_cast<uint32_t>(k)));
        lo = glm::min(lo, c);
        hi = glm::max(hi, c);
    }
    // Wirkungsbereich: so weit, wie die höchste Stufe reichen kann
    const int reach = static_cast<int>(std::ceil(static_cast<float>(kMaxLevel) * metersPerLevel / kCell)) + 1;
    lo -= reach;
    hi += reach;
    const int w = hi.x - lo.x + 1;
    const int h = hi.y - lo.y + 1;
    std::vector<float> cap(static_cast<size_t>(w * h), 1e9f);
    for (const auto& [k, capLevel] : m_anchors) {
        const glm::ivec2 c(static_cast<int>(k >> 32), static_cast<int>(static_cast<uint32_t>(k)));
        cap[static_cast<size_t>((c.y - lo.y) * w + (c.x - lo.x))] = static_cast<float>(capLevel);
    }
    const float perCell = kCell / metersPerLevel;
    const float diag = perCell * 1.41421356f;
    auto relax = [&](int x, int z, int dx, int dz) {
        const int nx = x + dx;
        const int nz = z + dz;
        if (nx < 0 || nz < 0 || nx >= w || nz >= h) {
            return;
        }
        float& c = cap[static_cast<size_t>(z * w + x)];
        c = std::min(c, cap[static_cast<size_t>(nz * w + nx)] + ((dx != 0 && dz != 0) ? diag : perCell));
    };
    for (int round = 0; round < 2; ++round) {
        for (int z = 0; z < h; ++z) {
            for (int x = 0; x < w; ++x) {
                relax(x, z, -1, 0);
                relax(x, z, 0, -1);
                relax(x, z, -1, -1);
                relax(x, z, 1, -1);
            }
        }
        for (int z = h - 1; z >= 0; --z) {
            for (int x = w - 1; x >= 0; --x) {
                relax(x, z, 1, 0);
                relax(x, z, 0, 1);
                relax(x, z, 1, 1);
                relax(x, z, -1, 1);
            }
        }
    }
    for (int z = 0; z < h; ++z) {
        for (int x = 0; x < w; ++x) {
            const float limit = cap[static_cast<size_t>(z * w + x)];
            if (limit > 100.0f) {
                continue;
            }
            const glm::ivec2 c(lo.x + x, lo.y + z);
            const int l = level(c);
            const int nl = std::min(l, static_cast<int>(std::floor(limit + 1e-4f)));
            if (nl != l) {
                setLevel(c, nl);
            }
        }
    }
}

void Terrain::addRiver(const Polyline& path, float halfWidth) {
    if (path.size() < 2) {
        return;
    }
    River r;
    r.path = path;
    r.halfWidth = halfWidth;
    r.lo = glm::vec2(1e9f);
    r.hi = glm::vec2(-1e9f);
    for (glm::vec2 p : path) {
        r.lo = glm::min(r.lo, p);
        r.hi = glm::max(r.hi, p);
    }
    m_rivers.push_back(r);
    // Bestehende Chunks in Reichweite: Uferabstand neu, Tal zum Fluss absenken
    const float reach = halfWidth + 120.0f;
    const ChunkKey a = chunkOf(r.lo - reach);
    const ChunkKey b = chunkOf(r.hi + reach);
    for (int cz = a.z; cz <= b.z; ++cz) {
        for (int cx = a.x; cx <= b.x; ++cx) {
            auto it = m_chunks.find(key64(cx, cz));
            if (it == m_chunks.end()) {
                continue; // wird beim Erzeugen berücksichtigt
            }
            Chunk& ch = *it->second;
            computeRivers(ch, cx, cz);
            for (int j = 0; j < kChunkCells; ++j) {
                for (int i = 0; i < kChunkCells; ++i) {
                    const size_t idx = static_cast<size_t>(j * kChunkCells + i);
                    const int valley = std::max(0, static_cast<int>(std::floor((ch.riverEdge[idx] - 6.0f) / 7.0f)));
                    if (ch.levels[idx] > valley) {
                        ch.levels[idx] = static_cast<int8_t>(valley);
                    }
                }
            }
            const glm::ivec2 c0(cx * kChunkCells, cz * kChunkCells);
            markDirty(c0, c0 + kChunkCells - 1);
        }
    }
    commit();
}

bool Terrain::fillRiver(glm::vec2 center, float radius) {
    if (riverEdgeAt(center) > radius + kShore) {
        return false; // kein Wasser in der Nähe
    }
    m_fills.emplace_back(center.x, center.y, radius);
    const ChunkKey a = chunkOf(center - (radius + 4.0f));
    const ChunkKey b = chunkOf(center + (radius + 4.0f));
    for (int cz = a.z; cz <= b.z; ++cz) {
        for (int cx = a.x; cx <= b.x; ++cx) {
            auto it = m_chunks.find(key64(cx, cz));
            if (it == m_chunks.end()) {
                continue; // wird beim Erzeugen berücksichtigt
            }
            computeRivers(*it->second, cx, cz);
        }
    }
    const glm::ivec2 c0 = cellOf(center - (radius + 4.0f));
    const glm::ivec2 c1 = cellOf(center + (radius + 4.0f));
    markDirty(c0, c1);
    commit();
    return true;
}

void Terrain::commit() {
    m_anchors.clear();
    // Glätten wirkt 4 Zellen, die Interpolation 2 weitere über die geänderten Zellen hinaus
    const auto invalidate = [&](glm::ivec2 lo, glm::ivec2 hi) {
        for (int cz = floorDiv(lo.y - 4, kChunkCells); cz <= floorDiv(hi.y + 4, kChunkCells); ++cz) {
            for (int cx = floorDiv(lo.x - 4, kChunkCells); cx <= floorDiv(hi.x + 4, kChunkCells); ++cx) {
                auto it = m_chunks.find(key64(cx, cz));
                if (it != m_chunks.end()) {
                    it->second->fieldValid = false;
                }
            }
        }
        for (int cz = floorDiv(lo.y - 6, kChunkCells); cz <= floorDiv(hi.y + 6, kChunkCells); ++cz) {
            for (int cx = floorDiv(lo.x - 6, kChunkCells); cx <= floorDiv(hi.x + 6, kChunkCells); ++cx) {
                m_meshDirty.insert(key64(cx, cz));
            }
        }
    };
    if (m_dirty.z >= m_dirty.x) {
        invalidate({m_dirty.x, m_dirty.y}, {m_dirty.z, m_dirty.w});
        m_dirty = glm::ivec4(0, 0, -1, -1);
    }
    // Einzelne Zellen: nur die Chunks darum, nicht alles zwischen zwei weit entfernten Änderungen
    for (const auto& [k, before] : m_before) {
        const glm::ivec2 c(static_cast<int>(k >> 32), static_cast<int>(static_cast<uint32_t>(k)));
        if (level(c) != before) {
            invalidate(c, c);
        }
    }
    m_before.clear();
    ++m_version;
}

std::vector<Terrain::ChunkKey> Terrain::takeDirtyChunks() {
    std::vector<ChunkKey> out;
    out.reserve(m_meshDirty.size());
    for (int64_t k : m_meshDirty) {
        out.push_back({static_cast<int>(k >> 32), static_cast<int>(static_cast<uint32_t>(k))});
    }
    m_meshDirty.clear();
    return out;
}

// ---------------------------------------------------------------------------
// Straßen-Korridore
// ---------------------------------------------------------------------------

float Terrain::corridorBlend(glm::vec2 p, float& height) const {
    float best = 0.0f;
    float bestDist = 1e30f;
    for (const uint32_t i : itemsAt(m_corridorsAt, p)) {
        const CorridorData& cd = m_corridors[i];
        if (p.x < cd.lo.x || p.y < cd.lo.y || p.x > cd.hi.x || p.y > cd.hi.y) {
            continue;
        }
        const Corridor& c = cd.c;
        const ClosestPoint cp = closestPointOnPolyline(c.path, p);
        if (cp.segment + 1 >= c.path.size() || (cp.segment < c.bridge.size() && c.bridge[cp.segment] != 0)) {
            continue; // unter einem Brückenfeld bleibt der Boden
        }
        const float inner = c.halfWidth + 0.4f;
        const float w = 1.0f - glm::smoothstep(inner, inner + kShoulder, cp.distance);
        // stärkster Einfluss gewinnt; bei Gleichstand (unter der Fahrbahn überall 1) das nächste Stück
        if (w < best - 1e-6f || (w <= best + 1e-6f && cp.distance >= bestDist)) {
            continue;
        }
        bestDist = cp.distance;
        const glm::vec2 a = c.path[cp.segment];
        const glm::vec2 b = c.path[cp.segment + 1];
        const float len2 = glm::dot(b - a, b - a);
        const float t = len2 > 1e-8f ? std::clamp(glm::dot(cp.point - a, b - a) / len2, 0.0f, 1.0f) : 0.0f;
        best = w;
        height = glm::mix(c.heights[cp.segment], c.heights[cp.segment + 1], t);
    }
    return best;
}

std::optional<float> Terrain::coverCap(glm::vec2 p) const {
    for (const uint32_t n : itemsAt(m_coversAt, p)) {
        const CoverData& cd = m_covers[n];
        if (p.x < cd.lo.x || p.y < cd.lo.y || p.x > cd.hi.x || p.y > cd.hi.y || !pointInPolygon(cd.c.outline, p)) {
            continue;
        }
        const Cover& c = cd.c;
        if (c.levels.empty()) {
            return c.plateOffset - 0.08f;
        }
        const float u = glm::dot(p, c.axis);
        size_t i = 0;
        while (i < c.cuts.size() && u > c.cuts[i]) {
            ++i;
        }
        return static_cast<float>(c.levels[std::min(i, c.levels.size() - 1)]) * kStep + c.plateOffset - 0.08f;
    }
    return std::nullopt;
}

void Terrain::setCovers(std::vector<Cover> covers) {
    std::vector<CoverData> next;
    next.reserve(covers.size());
    for (Cover& c : covers) {
        if (c.outline.size() < 3) {
            continue;
        }
        CoverData cd;
        cd.lo = glm::vec2(1e9f);
        cd.hi = glm::vec2(-1e9f);
        for (glm::vec2 p : c.outline) {
            cd.lo = glm::min(cd.lo, p);
            cd.hi = glm::max(cd.hi, p);
        }
        cd.c = std::move(c);
        next.push_back(std::move(cd));
    }
    auto same = [](const CoverData& x, const CoverData& y) {
        return x.c.outline == y.c.outline && x.c.levels == y.c.levels && x.c.cuts == y.c.cuts && x.c.axis == y.c.axis;
    };
    // Nur Chunks unter geänderten Grundstücken neu bauen
    for (const CoverData& old : m_covers) {
        if (std::none_of(next.begin(), next.end(), [&](const CoverData& n) { return same(old, n); })) {
            markChunksDirty(old.lo - kCell, old.hi + kCell);
        }
    }
    for (const CoverData& n : next) {
        if (std::none_of(m_covers.begin(), m_covers.end(), [&](const CoverData& o) { return same(o, n); })) {
            markChunksDirty(n.lo - kCell, n.hi + kCell);
        }
    }
    m_covers = std::move(next);
    indexByChunk(m_covers, m_coversAt);
}

void Terrain::markChunksDirty(glm::vec2 lo, glm::vec2 hi) {
    const ChunkKey a = chunkOf(lo);
    const ChunkKey b = chunkOf(hi);
    for (int cz = a.z; cz <= b.z; ++cz) {
        for (int cx = a.x; cx <= b.x; ++cx) {
            m_meshDirty.insert(key64(cx, cz));
        }
    }
}

void Terrain::setCorridors(std::vector<Corridor> corridors) {
    // Chunks unter alten und neuen Korridoren neu bauen (vereinfacht: alle, die sich geändert haben)
    // Lange Straßen in kurze Stücke teilen (je eigener Rahmen): heightAt prüft dann nur wenige Punkte
    std::vector<Corridor> pieces;
    for (const Corridor& c : corridors) {
        if (c.path.size() < 2 || c.heights.size() != c.path.size()) {
            continue;
        }
        constexpr size_t kPiece = 12; // Segmente je Stück
        for (size_t s = 0; s + 1 < c.path.size(); s += kPiece) {
            const size_t e = std::min(s + kPiece, c.path.size() - 1);
            Corridor p;
            p.halfWidth = c.halfWidth;
            p.path.assign(c.path.begin() + static_cast<std::ptrdiff_t>(s), c.path.begin() + static_cast<std::ptrdiff_t>(e) + 1);
            p.heights.assign(c.heights.begin() + static_cast<std::ptrdiff_t>(s),
                             c.heights.begin() + static_cast<std::ptrdiff_t>(e) + 1);
            for (size_t k = s; k < e; ++k) {
                p.bridge.push_back(k < c.bridge.size() ? c.bridge[k] : 0);
            }
            pieces.push_back(std::move(p));
        }
    }
    std::vector<CorridorData> next;
    next.reserve(pieces.size());
    for (Corridor& c : pieces) {
        CorridorData cd;
        cd.lo = glm::vec2(1e9f);
        cd.hi = glm::vec2(-1e9f);
        for (glm::vec2 p : c.path) {
            cd.lo = glm::min(cd.lo, p);
            cd.hi = glm::max(cd.hi, p);
        }
        const float reach = c.halfWidth + 0.4f + kShoulder + 0.1f;
        cd.lo -= reach;
        cd.hi += reach;
        cd.c = std::move(c);
        next.push_back(std::move(cd));
    }
    auto same = [](const CorridorData& x, const CorridorData& y) {
        return x.c.path == y.c.path && x.c.heights == y.c.heights && x.c.bridge == y.c.bridge && x.c.halfWidth == y.c.halfWidth;
    };
    for (const CorridorData& old : m_corridors) {
        const bool kept = std::any_of(next.begin(), next.end(), [&](const CorridorData& n) { return same(old, n); });
        if (!kept) {
            markChunksDirty(old.lo - kCell, old.hi + kCell);
        }
    }
    for (const CorridorData& n : next) {
        const bool existed = std::any_of(m_corridors.begin(), m_corridors.end(), [&](const CorridorData& o) { return same(o, n); });
        if (!existed) {
            markChunksDirty(n.lo - kCell, n.hi + kCell);
        }
    }
    m_corridors = std::move(next);
    indexByChunk(m_corridors, m_corridorsAt);
}

std::vector<Polyline> Terrain::riverPaths() const {
    std::vector<Polyline> out;
    for (const River& r : m_rivers) {
        out.push_back(r.path);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Mesh
// ---------------------------------------------------------------------------

std::vector<Terrain::ChunkMesh> Terrain::buildChunks(const std::vector<ChunkKey>& keys) const {
    std::vector<ChunkMesh> out(keys.size());
    const size_t workers = std::min<size_t>({keys.size(), 6, std::max(1u, std::thread::hardware_concurrency() / 2)});
    if (workers < 2) {
        for (size_t i = 0; i < keys.size(); ++i) {
            out[i] = buildChunk(keys[i]);
        }
        return out;
    }
    // Stufenfelder entstehen erst bei Bedarf: hier vorab (auch die der Nachbarn), danach lesen die Threads nur noch
    for (const ChunkKey& k : keys) {
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                Chunk& ch = chunk(k.x + dx, k.z + dz);
                if (!ch.fieldValid) {
                    computeField(ch, k.x + dx, k.z + dz);
                }
            }
        }
    }
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i = next++; i < keys.size(); i = next++) {
            out[i] = buildChunk(keys[i]);
        }
    };
    std::vector<std::jthread> threads;
    for (size_t t = 1; t < workers; ++t) {
        threads.emplace_back(work);
    }
    work();
    threads.clear(); // wartet auf alle
    return out;
}

Terrain::ChunkMesh Terrain::buildChunk(ChunkKey key) const {
    ChunkMesh out;
    MeshData& mesh = out.ground;
    const float grass = materialValue(Material::Grass);
    const float rock = materialValue(Material::Stone);
    const float water = materialValue(Material::Water);
    constexpr int kSub = 6; // Böschungs- und Uferzellen: 6 x 6 Teilquadrate (33 cm)
    const float sub = kCell / static_cast<float>(kSub);
    const int cx0 = key.x * kChunkCells;
    const int cz0 = key.z * kChunkCells;

    auto flatQuad = [&](glm::vec2 p0, glm::vec2 p1, float y) {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        const glm::vec3 n(0.0f, 1.0f, 0.0f);
        mesh.vertices.push_back({glm::vec3(p0.x, y, p0.y), n, kGrassColor, grass});
        mesh.vertices.push_back({glm::vec3(p0.x, y, p1.y), n, kGrassColor, grass});
        mesh.vertices.push_back({glm::vec3(p1.x, y, p1.y), n, kGrassColor, grass});
        mesh.vertices.push_back({glm::vec3(p1.x, y, p0.y), n, kGrassColor, grass});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };

    for (int z = cz0; z < cz0 + kChunkCells; ++z) {
        const float z0 = static_cast<float>(z) * kCell;
        int runStart = 0;
        bool inRun = false;
        float runHeight = 0.0f;
        auto flushRun = [&](int endX) {
            if (inRun) {
                flatQuad({static_cast<float>(runStart) * kCell, z0}, {static_cast<float>(endX) * kCell, z0 + kCell}, runHeight);
                inRun = false;
            }
        };
        for (int x = cx0; x < cx0 + kChunkCells; ++x) {
            const float x0 = static_cast<float>(x) * kCell;
            // Ebene Zelle? Geglättetes Feld an 3 x 3 Punkten sicher innerhalb eines Plateaus
            // und weit genug weg vom Fluss -> Höhe überall gleich
            float fmin = 1e9f;
            float fmax = -1e9f;
            float emin = 1e9f;
            float roadMin = 1e9f; // Straßenhöhen in der Nähe (Damm/Einschnitt)
            float roadMax = -1e9f;
            for (int j = 0; j <= 2; ++j) {
                for (int i = 0; i <= 2; ++i) {
                    const glm::vec2 q(x0 + static_cast<float>(i) * kCell * 0.5f, z0 + static_cast<float>(j) * kCell * 0.5f);
                    const float v = fieldAt(q);
                    fmin = std::min(fmin, v);
                    fmax = std::max(fmax, v);
                    emin = std::min(emin, riverEdgeAt(q));
                    float road = 0.0f;
                    if (corridorBlend(q, road) > 0.0f) {
                        roadMin = std::min(roadMin, road);
                        roadMax = std::max(roadMax, road);
                    }
                }
            }
            const float plateau = std::round(fmin);
            const float margin = 0.5f - kBankWidth - 0.08f;
            const bool flat = fmin > plateau - margin && fmax < plateau + margin && emin > kShore + 0.5f;
            const float h0 = plateau * kStep;
            const bool roadFits = roadMin > roadMax || (std::abs(roadMin - h0) < 0.01f && std::abs(roadMax - h0) < 0.01f);

            // Wasser über der ganzen Zelle (das Ufer verdeckt den Rest)
            if (emin < 0.6f) {
                MeshData& wm = out.water;
                const auto base = static_cast<uint32_t>(wm.vertices.size());
                for (int j = 0; j <= 1; ++j) {
                    for (int i = 0; i <= 1; ++i) {
                        const glm::vec2 q(x0 + static_cast<float>(i) * kCell, z0 + static_cast<float>(j) * kCell);
                        const float shore = std::clamp(-riverEdgeAt(q) / 8.0f, 0.0f, 1.0f); // 0 = Ufer, 1 = Flussmitte
                        const glm::vec2 flow = riverFlowAt(q);
                        wm.vertices.push_back({glm::vec3(q.x, kWaterLevel, q.y), glm::vec3(0.0f, 1.0f, 0.0f),
                                               glm::vec3(shore, flow.x * 0.5f + 0.5f, flow.y * 0.5f + 0.5f), water});
                    }
                }
                wm.indices.insert(wm.indices.end(), {base, base + 2, base + 3, base, base + 3, base + 1});
            }

            if (flat && roadFits) {
                if (inRun && std::abs(runHeight - h0) > 1e-3f) {
                    flushRun(x);
                }
                if (!inRun) {
                    runStart = x;
                    runHeight = h0;
                    inRun = true;
                }
                continue;
            }
            flushRun(x);
            // Böschung/Ufer: feines Gitter; Höhen einmal mit einem Ring drumherum, Normalen daraus
            constexpr int kG = kSub + 3;
            float hs[kG * kG];
            for (int j = 0; j < kG; ++j) {
                for (int i = 0; i < kG; ++i) {
                    hs[j * kG + i] = heightAt({x0 + static_cast<float>(i - 1) * sub, z0 + static_cast<float>(j - 1) * sub});
                }
            }
            const auto base = static_cast<uint32_t>(mesh.vertices.size());
            for (int j = 0; j <= kSub; ++j) {
                for (int i = 0; i <= kSub; ++i) {
                    const int g = (j + 1) * kG + (i + 1);
                    const glm::vec2 q(x0 + static_cast<float>(i) * sub, z0 + static_cast<float>(j) * sub);
                    const glm::vec3 n = glm::normalize(glm::vec3(hs[g - 1] - hs[g + 1], 2.0f * sub, hs[g - kG] - hs[g + kG]));
                    glm::vec3 color = glm::mix(kRockColor, kGrassColor, glm::smoothstep(0.80f, 0.97f, n.y));
                    if (hs[g] < -0.05f) { // Ufer und Flussbett: dunkle Erde
                        color = glm::mix(color, kMudColor, glm::smoothstep(-0.05f, -0.5f, hs[g]));
                    }
                    mesh.vertices.push_back({glm::vec3(q.x, hs[g], q.y), n, color, rock});
                }
            }
            for (int j = 0; j < kSub; ++j) {
                for (int i = 0; i < kSub; ++i) {
                    const uint32_t v = base + static_cast<uint32_t>(j * (kSub + 1) + i);
                    const uint32_t r = static_cast<uint32_t>(kSub + 1);
                    mesh.indices.insert(mesh.indices.end(), {v, v + r, v + r + 1, v, v + r + 1, v + 1});
                }
            }
        }
        flushRun(cx0 + kChunkCells);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Ferne Landschaft
// ---------------------------------------------------------------------------

float Terrain::farHeightAt(glm::vec2 p) const { return farHeightAt(p, std::nanf("")); }

float Terrain::farHeightAt(glm::vec2 p, float knownEdge) const {
    // Fein berechnet nur, wenn der Chunk und alle Nachbarn ihr geglättetes Feld schon haben:
    // sonst würde jede Abfrage am Rand weitere Chunks nach außen erzeugen
    const ChunkKey k = chunkOf(p);
    bool fine = true;
    for (int dz = -1; dz <= 1 && fine; ++dz) {
        for (int dx = -1; dx <= 1 && fine; ++dx) {
            auto it = m_chunks.find(key64(k.x + dx, k.z + dz));
            fine = it != m_chunks.end() && it->second->fieldValid;
        }
    }
    if (fine) {
        return heightAt(p);
    }
    const float e = std::isnan(knownEdge) ? generatedRiverEdge(p) : knownEdge;
    float h = static_cast<float>(generatedLevel(p, e)) * kStep;
    if (e < kShore) {
        h = std::min(h, riverBed(e));
    }
    return h;
}

Terrain::FarJob Terrain::startFar(glm::vec2 origin, float cell, int n, const std::function<bool(ChunkKey)>& loaded) const {
    FarJob job;
    job.origin = origin;
    job.cell = cell;
    job.n = n;
    job.version = m_version;
    // Zellen: bedeckt von Detail-Chunks?
    job.covered.assign(static_cast<size_t>(n * n), 0);
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            const glm::vec2 lo = origin + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * cell + 0.01f;
            const glm::vec2 hi = lo + glm::vec2(cell - 0.02f);
            const ChunkKey a = chunkOf(lo);
            const ChunkKey b = chunkOf(hi);
            bool all = true;
            for (int z = a.z; z <= b.z && all; ++z) {
                for (int x = a.x; x <= b.x && all; ++x) {
                    all = loaded({x, z});
                }
            }
            job.covered[static_cast<size_t>(j * n + i)] = all ? 1 : 0;
        }
    }
    // gezeichnet: nicht bedeckt, oder bedeckt mit einem nicht bedeckten Nachbarn (Ring gegen Ritzen)
    job.drawn.assign(job.covered.size(), 0);
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            bool d = !job.isCovered(i, j);
            for (int dz = -1; dz <= 1 && !d; ++dz) {
                for (int dx = -1; dx <= 1 && !d; ++dx) {
                    const int x = i + dx;
                    const int z = j + dz;
                    d = x >= 0 && z >= 0 && x < n && z < n && !job.isCovered(x, z);
                }
            }
            job.drawn[static_cast<size_t>(j * n + i)] = d ? 1 : 0;
        }
    }
    const int nv = n + 1;
    job.rn.assign(static_cast<size_t>((nv + 2) * (nv + 2)), 0.0f);
    job.hs.assign(static_cast<size_t>(nv * nv), 0.0f);
    job.es.assign(job.hs.size(), 400.0f);
    return job;
}

bool Terrain::stepFar(FarJob& job, double budgetMs) const {
    const auto t0 = std::chrono::steady_clock::now();
    auto over = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() >= budgetMs; };
    const int n = job.n;
    const int nv = n + 1;
    const int nr = nv + 2;
    const float cell = job.cell;
    const glm::vec2 origin = job.origin;
    // Phase 0: Fluss-Rauschen einmal je Punkt (mit Rand); die Steigung kommt aus den Nachbarpunkten
    while (job.phase == 0) {
        const int j = job.row;
        for (int i = 0; i < nr; ++i) {
            job.rn[static_cast<size_t>(j * nr + i)] =
                riverNoise(origin + glm::vec2(static_cast<float>(i - 1), static_cast<float>(j - 1)) * cell);
        }
        if (++job.row == nr) {
            job.phase = 1;
            job.row = 0;
        }
        if (over()) {
            return false;
        }
    }
    // Phase 1: Höhen und Flussabstand an den Gitterpunkten
    const float wet = cell * 0.2f; // Flüsse schmaler als eine Zelle bleiben sichtbar
    const float drop = 0.05f + cell * 0.001f; // knapp unter dem Detail-Gelände (Ring darunter fällt steil ab)
    while (job.phase == 1) {
        const int j = job.row;
        for (int i = 0; i < nv; ++i) {
            const glm::vec2 p = origin + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * cell;
            const size_t idx = static_cast<size_t>(j * nv + i);
            bool used = false; // nur Punkte an gezeichneten Zellen brauchen eine Höhe
            for (int dz = -1; dz <= 0 && !used; ++dz) {
                for (int dx = -1; dx <= 0 && !used; ++dx) {
                    const int x = i + dx;
                    const int z = j + dz;
                    used = x >= 0 && z >= 0 && x < n && z < n && job.drawn[static_cast<size_t>(z * n + x)] != 0;
                }
            }
            if (!used) {
                continue;
            }
            auto r = [&](int x, int z) { return job.rn[static_cast<size_t>((z + 1) * nr + x + 1)]; };
            const glm::vec2 grad((r(i + 1, j) - r(i - 1, j)) / (2.0f * cell), (r(i, j + 1) - r(i, j - 1)) / (2.0f * cell));
            const float halfWidth = 4.0f + 3.5f * valueNoise(p / 260.0f, m_seed + 5u);
            float e = std::min(std::abs(r(i, j)) / std::max(glm::length(grad), 0.0007f) - halfWidth, 400.0f);
            if (e < wet + cell * 0.5f) {
                e = generatedRiverEdge(p); // nahe am Fluss: genau (Gitter-Steigung ist zu grob)
            }
            float h = farHeightAt(p, e);
            if (e < wet) {
                h = std::min(h, riverBed(e - wet));
            }
            // Punkte mitten im bedeckten Bereich (alle Nachbarzellen bedeckt) tief absenken
            const bool inner = job.isCovered(i - 1, j - 1) && job.isCovered(i, j - 1) && job.isCovered(i - 1, j) &&
                               job.isCovered(i, j);
            job.hs[idx] = h - drop - (inner ? 3.0f : 0.0f);
            job.es[idx] = e;
        }
        if (++job.row == nv) {
            job.phase = 2;
            job.row = 0;
        }
        if (over()) {
            return false;
        }
    }
    return true;
}

Terrain::ChunkMesh Terrain::finishFar(const FarJob& job) const {
    ChunkMesh out;
    const float grass = materialValue(Material::Grass);
    const float water = materialValue(Material::Water);
    const int n = job.n;
    const int nv = n + 1;
    const float cell = job.cell;
    const glm::vec2 origin = job.origin;
    const float wet = cell * 0.2f;
    const float drop = 0.05f + cell * 0.001f;
    const std::vector<float>& hs = job.hs;
    const std::vector<float>& es = job.es;
    MeshData& mesh = out.ground;
    std::vector<uint32_t> vid(hs.size(), UINT32_MAX);
    auto vertex = [&](int i, int j) {
        const size_t idx = static_cast<size_t>(j * nv + i);
        if (vid[idx] != UINT32_MAX) {
            return vid[idx];
        }
        auto h = [&](int x, int z) {
            x = std::clamp(x, 0, nv - 1);
            z = std::clamp(z, 0, nv - 1);
            return hs[static_cast<size_t>(z * nv + x)];
        };
        const glm::vec3 nrm = glm::normalize(glm::vec3(h(i - 1, j) - h(i + 1, j), 2.0f * cell, h(i, j - 1) - h(i, j + 1)));
        glm::vec3 color = glm::mix(kRockColor, kGrassColor, glm::smoothstep(0.80f, 0.97f, nrm.y));
        if (hs[idx] < -0.05f - drop) {
            color = glm::mix(color, kMudColor, 0.8f);
        }
        const glm::vec2 p = origin + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * cell;
        vid[idx] = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({glm::vec3(p.x, hs[idx], p.y), nrm, color, grass});
        return vid[idx];
    };
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            if (!job.drawn[static_cast<size_t>(j * n + i)]) {
                continue;
            }
            const uint32_t a = vertex(i, j);
            const uint32_t b = vertex(i, j + 1);
            const uint32_t c = vertex(i + 1, j + 1);
            const uint32_t d = vertex(i + 1, j);
            mesh.indices.insert(mesh.indices.end(), {a, b, c, a, c, d});
            // Wasser über Zellen mit Fluss (nur außerhalb der Detail-Chunks, die haben eigenes Wasser)
            if (job.isCovered(i, j)) {
                continue;
            }
            float emin = 1e9f;
            for (int dz = 0; dz <= 1; ++dz) {
                for (int dx = 0; dx <= 1; ++dx) {
                    emin = std::min(emin, es[static_cast<size_t>((j + dz) * nv + i + dx)]);
                }
            }
            if (emin < wet) {
                MeshData& wm = out.water;
                const auto base = static_cast<uint32_t>(wm.vertices.size());
                for (int dz = 0; dz <= 1; ++dz) {
                    for (int dx = 0; dx <= 1; ++dx) {
                        const glm::vec2 q = origin + glm::vec2(static_cast<float>(i + dx), static_cast<float>(j + dz)) * cell;
                        const float e = es[static_cast<size_t>((j + dz) * nv + i + dx)] - wet;
                        const float shore = std::clamp(-e / 8.0f, 0.0f, 1.0f);
                        wm.vertices.push_back({glm::vec3(q.x, kWaterLevel - drop, q.y), glm::vec3(0.0f, 1.0f, 0.0f),
                                               glm::vec3(shore, 1.0f, 0.5f), water});
                    }
                }
                wm.indices.insert(wm.indices.end(), {base, base + 2, base + 3, base, base + 3, base + 1});
            }
        }
    }
    return out;
}

Terrain::ChunkMesh Terrain::buildFar(glm::vec2 origin, float cell, int n,
                                      const std::function<bool(ChunkKey)>& loaded) const {
    FarJob job = startFar(origin, cell, n, loaded);
    stepFar(job, 1e9);
    return finishFar(job);
}

// ---------------------------------------------------------------------------
// Bauten
// ---------------------------------------------------------------------------

bool nearBuilt(glm::vec2 p, const RoadNetwork& roads, const LotCollection& lots, float margin) {
    for (const auto& [id, e] : roads.edges()) {
        if (closestPointOnPolyline(e.path, p).distance <= e.width * 0.5f + margin) {
            return true;
        }
    }
    for (const auto& [id, lot] : lots.lots()) {
        if (lot.outline.size() < 3) {
            continue;
        }
        if (pointInPolygon(lot.outline, p)) {
            return true;
        }
        Polyline ring = lot.outline;
        ring.push_back(ring.front());
        if (closestPointOnPolyline(ring, p).distance <= margin) {
            return true;
        }
    }
    return false;
}

bool levelUnderBuildings(Terrain& terrain, const RoadNetwork& roads, const LotCollection& lots, float margin) {
    // Straßen folgen dem Gelände mit Rampen (Korridore); eingeebnet werden nur Grundstücke
    (void)roads;
    int changed = 0;
    for (const auto& [id, lot] : lots.lots()) {
        if (lot.outline.size() < 3) {
            continue;
        }
        glm::vec2 lo(1e9f);
        glm::vec2 hi(-1e9f);
        for (glm::vec2 p : lot.outline) {
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
        Polyline ring = lot.outline;
        ring.push_back(ring.front());
        // Im Grundstück: Gelände genau auf die Stufe der Terrasse darüber. Am Rand: nicht höher als
        // die angrenzende Terrasse (sonst ragt der Hang über die Platte), tiefer bleibt es
        changed += terrain.flattenArea(lo - margin, hi + margin, [&](glm::vec2 c, int& target, int& cap) {
            if (pointInPolygon(lot.outline, c)) {
                target = LotCollection::stripLevel(lot, c);
                cap = target;
                return true;
            }
            const ClosestPoint edgePt = closestPointOnPolyline(ring, c);
            if (edgePt.distance > margin) {
                return false;
            }
            const int edge = LotCollection::stripLevel(lot, edgePt.point);
            target = std::min(terrain.levelAt(c), edge);
            cap = edge;
            return true;
        });
    }
    if (changed == 0) {
        terrain.discardPending();
        return false;
    }
    terrain.limitSlopes(3.5f); // Hänge um die Bauten zu breiten Terrassen abflachen
    if (!terrain.hasPendingChange()) { // Einebnen und Abflachen haben sich aufgehoben: nichts neu bauen
        terrain.discardPending();
        return false;
    }
    terrain.commit();
    return true;
}

} // namespace tt

namespace tt {

// ---------------------------------------------------------------------------
// Spielstand
// ---------------------------------------------------------------------------

Terrain::SavedState Terrain::saveState() const {
    SavedState s;
    s.seed = m_seed;
    for (const River& r : m_rivers) {
        s.rivers.push_back({r.path, r.halfWidth});
    }
    s.fills = m_fills;
    // Nur Zellen, die anders sind, als sie beim Erzeugen (mit denselben Flüssen) entstehen würden
    std::vector<int64_t> keys;
    for (const auto& [k, ch] : m_chunks) {
        keys.push_back(k);
    }
    std::sort(keys.begin(), keys.end());
    for (int64_t k : keys) {
        const Chunk& ch = *m_chunks.at(k);
        const int cx = static_cast<int>(k >> 32);
        const int cz = static_cast<int>(static_cast<uint32_t>(k));
        for (int j = 0; j < kChunkCells; ++j) {
            for (int i = 0; i < kChunkCells; ++i) {
                const size_t idx = static_cast<size_t>(j * kChunkCells + i);
                const glm::ivec2 c(cx * kChunkCells + i, cz * kChunkCells + j);
                const int generated = generatedLevel(cellCenter(c), ch.riverEdge[idx]);
                if (ch.levels[idx] != generated) {
                    s.cells.push_back({c, ch.levels[idx]});
                }
            }
        }
    }
    return s;
}

void Terrain::loadState(const SavedState& state) {
    // Alles, was schon gezeichnet ist, muss neu gebaut werden
    for (const auto& [k, ch] : m_chunks) {
        m_meshDirty.insert(k);
    }
    m_chunks.clear();
    m_rivers.clear();
    m_anchors.clear();
    m_before.clear();
    m_dirty = glm::ivec4(0, 0, -1, -1);
    m_seed = state.seed;
    for (const SavedRiver& sr : state.rivers) {
        if (sr.path.size() < 2) {
            continue;
        }
        River r;
        r.path = sr.path;
        r.halfWidth = sr.halfWidth;
        r.lo = glm::vec2(1e9f);
        r.hi = glm::vec2(-1e9f);
        for (glm::vec2 p : r.path) {
            r.lo = glm::min(r.lo, p);
            r.hi = glm::max(r.hi, p);
        }
        m_rivers.push_back(std::move(r));
    }
    m_fills = state.fills;
    for (const SavedCell& c : state.cells) {
        setLevel(c.cell, c.level); // erzeugt den Chunk (mit allen Flüssen) und überschreibt die Zelle
    }
    commit();
}

} // namespace tt
