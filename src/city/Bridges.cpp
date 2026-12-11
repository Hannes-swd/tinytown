#include "city/Bridges.h"

#include "render/Materials.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

const glm::vec3 kStone(0.60f, 0.57f, 0.52f);
const glm::vec3 kStoneLight(0.74f, 0.71f, 0.65f);
const glm::vec3 kStoneDark(0.47f, 0.45f, 0.42f);
const glm::vec3 kWood(0.52f, 0.38f, 0.25f);
const glm::vec3 kWoodDark(0.36f, 0.26f, 0.17f);
const glm::vec3 kSteel(0.20f, 0.27f, 0.26f);
const glm::vec3 kSlab(0.66f, 0.64f, 0.60f);
constexpr float kBed = -2.1f; // Fundamente reichen bis unter das Flussbett

float mat(Material m) { return materialValue(m); }

// Viereck mit gemeinsamer Normale; zeigt sie von `out` weg, wird sie umgedreht
void quad(MeshData& m, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, glm::vec3 color, float material,
          glm::vec3 out = glm::vec3(0.0f)) {
    glm::vec3 n = glm::cross(b - a, d - a);
    if (glm::dot(n, n) < 1e-12f) {
        n = glm::cross(c - b, a - b);
    }
    if (glm::dot(n, n) < 1e-12f) {
        return;
    }
    n = glm::normalize(n);
    if (glm::dot(out, out) > 0.0f && glm::dot(n, out) < 0.0f) {
        n = -n;
    }
    const auto base = static_cast<uint32_t>(m.vertices.size());
    for (const glm::vec3& p : {a, b, c, d}) {
        m.vertices.push_back({p, n, color, material});
    }
    m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

// Quader mit beliebigen Achsen (Einheitsvektoren), h = halbe Maße
void box(MeshData& m, glm::vec3 c, glm::vec3 ax, glm::vec3 ay, glm::vec3 az, glm::vec3 h, glm::vec3 color, float material) {
    const glm::vec3 x = ax * h.x;
    const glm::vec3 y = ay * h.y;
    const glm::vec3 z = az * h.z;
    auto p = [&](float sx, float sy, float sz) { return c + x * sx + y * sy + z * sz; };
    quad(m, p(1, -1, -1), p(1, 1, -1), p(1, 1, 1), p(1, -1, 1), color, material, ax);
    quad(m, p(-1, -1, -1), p(-1, -1, 1), p(-1, 1, 1), p(-1, 1, -1), color, material, -ax);
    quad(m, p(-1, 1, -1), p(-1, 1, 1), p(1, 1, 1), p(1, 1, -1), color, material, ay);
    quad(m, p(-1, -1, -1), p(1, -1, -1), p(1, -1, 1), p(-1, -1, 1), color, material, -ay);
    quad(m, p(-1, -1, 1), p(1, -1, 1), p(1, 1, 1), p(-1, 1, 1), color, material, az);
    quad(m, p(-1, -1, -1), p(-1, 1, -1), p(1, 1, -1), p(1, -1, -1), color, material, -az);
}

// Balken von a nach b, Querschnitt w (quer) x h (hoch)
void beam(MeshData& m, glm::vec3 a, glm::vec3 b, float w, float h, glm::vec3 color, float material) {
    glm::vec3 ax = b - a;
    const float len = glm::length(ax);
    if (len < 1e-4f) {
        return;
    }
    ax /= len;
    glm::vec3 up(0.0f, 1.0f, 0.0f);
    if (std::abs(glm::dot(ax, up)) > 0.95f) {
        up = glm::vec3(1.0f, 0.0f, 0.0f);
    }
    const glm::vec3 az = glm::normalize(glm::cross(ax, up));
    const glm::vec3 ay = glm::cross(az, ax);
    box(m, (a + b) * 0.5f, ax, ay, az, glm::vec3(len * 0.5f, h * 0.5f, w * 0.5f), color, material);
}

// Senkrechtes Prisma über einem Grundriss
void prism(MeshData& m, const Polyline& outline, float y0, float y1, glm::vec3 color, float material) {
    const size_t mark = m.vertices.size();
    appendPolygonWalls(m, outline, y0, y1, color);
    appendPolygon(m, outline, y1, color);
    m.setMaterial(mark, material);
}

// Verlauf der Brücke: Lage, Richtung und Fahrbahnhöhe an jeder Bogenlänge
struct Track {
    const RoadNetwork::Bridge& b;
    std::vector<float> arcs;
    explicit Track(const RoadNetwork::Bridge& br) : b(br) {
        arcs.push_back(0.0f);
        for (size_t i = 0; i + 1 < b.path.size(); ++i) {
            arcs.push_back(arcs.back() + glm::distance(b.path[i], b.path[i + 1]));
        }
    }
    float length() const { return arcs.back(); }
    size_t seg(float s) const {
        const auto it = std::upper_bound(arcs.begin(), arcs.end(), s);
        const size_t i = it == arcs.begin() ? 0 : static_cast<size_t>(it - arcs.begin()) - 1;
        return std::min(i, arcs.size() - 2);
    }
    float frac(float s, size_t i) const {
        return std::clamp((s - arcs[i]) / std::max(arcs[i + 1] - arcs[i], 1e-5f), 0.0f, 1.0f);
    }
    glm::vec2 pos(float s) const {
        const size_t i = seg(s);
        return glm::mix(b.path[i], b.path[i + 1], frac(s, i));
    }
    float height(float s) const {
        const size_t i = seg(s);
        return glm::mix(b.heights[i], b.heights[i + 1], frac(s, i));
    }
    glm::vec2 dir(float s) const {
        const glm::vec2 d = pos(std::min(s + 0.75f, length())) - pos(std::max(s - 0.75f, 0.0f));
        return glm::length(d) > 1e-6f ? glm::normalize(d) : glm::vec2(1.0f, 0.0f);
    }
    glm::vec2 side(float s) const {
        const glm::vec2 d = dir(s);
        return glm::vec2(-d.y, d.x);
    }
    glm::vec3 at(float s, float offset, float y) const {
        const glm::vec2 p = pos(s) + side(s) * offset;
        return glm::vec3(p.x, y, p.y);
    }
    glm::vec3 dir3(float s) const {
        const glm::vec2 d = dir(s);
        return glm::vec3(d.x, 0.0f, d.y);
    }
    glm::vec3 side3(float s) const {
        const glm::vec2 d = side(s);
        return glm::vec3(d.x, 0.0f, d.y);
    }
};

// Senkrechte Fläche längs der Brücke im Abstand offset (Unter-/Oberkante abhängig von der Bogenlänge)
template <class Lo, class Hi>
void face(MeshData& m, const Track& t, float s0, float s1, float offset, Lo lo, Hi hi, glm::vec3 color, float material,
          float step = 0.5f) {
    const int n = std::max(1, static_cast<int>(std::ceil((s1 - s0) / step)));
    const float sign = offset >= 0.0f ? 1.0f : -1.0f;
    for (int k = 0; k < n; ++k) {
        const float sa = s0 + (s1 - s0) * static_cast<float>(k) / static_cast<float>(n);
        const float sb = s0 + (s1 - s0) * static_cast<float>(k + 1) / static_cast<float>(n);
        quad(m, t.at(sa, offset, lo(sa)), t.at(sb, offset, lo(sb)), t.at(sb, offset, hi(sb)), t.at(sa, offset, hi(sa)),
             color, material, t.side3(0.5f * (sa + sb)) * sign);
    }
}

// Fläche quer über die Brücke zwischen offA und offB, Höhe y(s); nach oben oder unten gerichtet
template <class Y>
void deck(MeshData& m, const Track& t, float s0, float s1, float offA, float offB, Y y, glm::vec3 color, float material,
          bool up, float step = 0.5f) {
    const int n = std::max(1, static_cast<int>(std::ceil((s1 - s0) / step)));
    const glm::vec3 out(0.0f, up ? 1.0f : -1.0f, 0.0f);
    for (int k = 0; k < n; ++k) {
        const float sa = s0 + (s1 - s0) * static_cast<float>(k) / static_cast<float>(n);
        const float sb = s0 + (s1 - s0) * static_cast<float>(k + 1) / static_cast<float>(n);
        quad(m, t.at(sa, offA, y(sa)), t.at(sb, offA, y(sb)), t.at(sb, offB, y(sb)), t.at(sa, offB, y(sa)), color, material, out);
    }
}

// Abschluss quer zur Brücke bei s (z. B. Brüstungsende)
void endCap(MeshData& m, const Track& t, float s, float offA, float offB, float y0, float y1, glm::vec3 color, float material,
            float outward) {
    quad(m, t.at(s, offA, y0), t.at(s, offB, y0), t.at(s, offB, y1), t.at(s, offA, y1), color, material, t.dir3(s) * outward);
}

// Widerlager: Steinblock am Ende der Brücke, reicht in den Damm hinein
void abutment(MeshData& m, const Track& t, bool atStart, float halfWidth, glm::vec3 color) {
    const float s = atStart ? 0.0f : t.length();
    const float outward = atStart ? -1.0f : 1.0f;
    const glm::vec2 d = t.dir(s);
    const glm::vec2 c = t.pos(s) + d * (outward * 0.9f);
    const float top = t.height(s) - 0.03f;
    box(m, glm::vec3(c.x, 0.5f * (top + kBed), c.y), t.dir3(s), glm::vec3(0.0f, 1.0f, 0.0f), t.side3(s),
        glm::vec3(1.4f, 0.5f * (top - kBed), halfWidth), color, mat(Material::Stone));
}

// Pfeiler mit spitzen Wellenbrechern zu beiden Seiten (Fluss läuft quer zur Brücke)
Polyline cutwater(const Track& t, float s, float halfAlong, float halfAcross, float point) {
    const glm::vec2 p = t.pos(s);
    const glm::vec2 d = t.dir(s);
    const glm::vec2 sd = t.side(s);
    return {p - d * halfAlong + sd * halfAcross, p + sd * (halfAcross + point), p + d * halfAlong + sd * halfAcross,
            p + d * halfAlong - sd * halfAcross, p - sd * (halfAcross + point), p - d * halfAlong - sd * halfAcross};
}

// Laterne auf der Brücke
void addLamp(std::vector<RoadNetwork::Lamp>& lamps, const Track& t, uint32_t edge, float s, float offset, float baseY) {
    RoadNetwork::Lamp l;
    l.position = t.pos(s) + t.side(s) * offset;
    l.facing = -t.side(s) * (offset >= 0.0f ? 1.0f : -1.0f);
    l.edge = edge;
    l.height = baseY;
    lamps.push_back(l);
}

// ---------------------------------------------------------------------------
// Gasse: Holzsteg
// ---------------------------------------------------------------------------
void woodenBridge(BridgeGeometry& out, const Track& t) {
    MeshData& m = out.mesh;
    const float wood = mat(Material::Wood);
    const float half = t.b.width * 0.5f;
    const float len = t.length();
    auto top = [&](float s) { return t.height(s) + 0.08f; };   // Bohlen liegen auf der Fahrbahn
    auto under = [&](float s) { return t.height(s) - 0.24f; };
    deck(m, t, 0.0f, len, -half - 0.05f, half + 0.05f, top, kWood, wood, true);
    deck(m, t, 0.0f, len, -half - 0.05f, half + 0.05f, under, kWoodDark, wood, false);
    for (float sign : {-1.0f, 1.0f}) {
        face(m, t, 0.0f, len, sign * (half + 0.05f), under, top, kWoodDark, wood);
    }
    endCap(m, t, 0.0f, -half - 0.05f, half + 0.05f, under(0.0f), top(0.0f), kWoodDark, wood, -1.0f);
    endCap(m, t, len, -half - 0.05f, half + 0.05f, under(len), top(len), kWoodDark, wood, 1.0f);

    // Längsträger unter den Bohlen
    for (float o : {-half + 0.45f, 0.0f, half - 0.45f}) {
        for (float s = 0.0f; s < len - 1e-3f; s += 2.0f) {
            const float e = std::min(s + 2.0f, len);
            beam(m, t.at(s, o, under(s) - 0.09f), t.at(e, o, under(e) - 0.09f), 0.2f, 0.18f, kWoodDark, wood);
        }
    }
    // Geländer: Pfosten, Handlauf, Mittellatte
    const int posts = std::max(2, static_cast<int>(std::ceil(len / 1.6f)) + 1);
    for (float sign : {-1.0f, 1.0f}) {
        const float o = sign * (half - 0.07f);
        for (int k = 0; k < posts; ++k) {
            const float s = len * static_cast<float>(k) / static_cast<float>(posts - 1);
            box(m, t.at(s, o, top(s) + 0.52f), t.dir3(s), glm::vec3(0.0f, 1.0f, 0.0f), t.side3(s),
                glm::vec3(0.06f, 0.52f, 0.06f), kWood, wood);
            if (k + 1 < posts) {
                const float e = len * static_cast<float>(k + 1) / static_cast<float>(posts - 1);
                beam(m, t.at(s, o, top(s) + 1.02f), t.at(e, o, top(e) + 1.02f), 0.1f, 0.07f, kWood, wood);
                beam(m, t.at(s, o, top(s) + 0.52f), t.at(e, o, top(e) + 0.52f), 0.05f, 0.06f, kWood, wood);
            }
        }
    }
    // Pfahljoche im Wasser: zwei Pfähle, Holm, Kreuzstreben
    const float ws = t.b.waterStart;
    const float we = t.b.waterEnd;
    const int spans = std::max(1, static_cast<int>(std::ceil((we - ws) / 3.8f)));
    for (int j = 1; j < spans; ++j) {
        const float s = ws + (we - ws) * static_cast<float>(j) / static_cast<float>(spans);
        const float cap = under(s) - 0.18f;
        const float o = half - 0.35f;
        beam(m, t.at(s, -o, kBed), t.at(s, -o, cap), 0.22f, 0.22f, kWoodDark, wood);
        beam(m, t.at(s, o, kBed), t.at(s, o, cap), 0.22f, 0.22f, kWoodDark, wood);
        beam(m, t.at(s, -half - 0.2f, cap + 0.09f), t.at(s, half + 0.2f, cap + 0.09f), 0.26f, 0.2f, kWoodDark, wood);
        beam(m, t.at(s, -o, -0.9f), t.at(s, o, cap - 0.25f), 0.1f, 0.07f, kWoodDark, wood);
        beam(m, t.at(s, o, -0.9f), t.at(s, -o, cap - 0.25f), 0.1f, 0.07f, kWoodDark, wood);
    }
    abutment(m, t, true, half + 0.3f, kStone);
    abutment(m, t, false, half + 0.3f, kStone);
}

// ---------------------------------------------------------------------------
// Straße: Steinbogenbrücke
// ---------------------------------------------------------------------------
void stoneArchBridge(BridgeGeometry& out, const Track& t) {
    MeshData& m = out.mesh;
    const float stone = mat(Material::Stone);
    const float half = t.b.width * 0.5f;
    const float len = t.length();
    const float wallOff = half + 0.3f;   // Außenseite der Stirnmauer
    const float parInner = half - 0.15f; // Innenseite der Brüstung (steht auf dem Fahrbahnrand)
    const float parTop = 1.0f;           // Brüstung über der Fahrbahn

    // Bögen: Anzahl nach Flussbreite, Stichbogen bis knapp unter die Fahrbahn
    const float ws = std::max(t.b.waterStart - 0.3f, 0.6f);
    const float we = std::min(t.b.waterEnd + 0.3f, len - 0.6f);
    const float width = std::max(we - ws, 1.0f);
    const int arches = std::max(1, static_cast<int>(std::round(width / 13.0f)));
    const float pier = arches > 1 ? 1.6f : 0.0f;
    const float clear = (width - pier * static_cast<float>(arches - 1)) / static_cast<float>(arches);
    const float spring = Terrain::kWaterLevel + 0.15f;
    struct Arch {
        float x0, x1, xm, r, yc;
    };
    std::vector<Arch> list;
    for (int k = 0; k < arches; ++k) {
        Arch a;
        a.x0 = ws + static_cast<float>(k) * (clear + pier);
        a.x1 = a.x0 + clear;
        a.xm = 0.5f * (a.x0 + a.x1);
        const float rise = std::clamp(std::min(clear * 0.5f, t.height(a.xm) - 0.75f - spring), 0.4f, clear * 0.5f);
        a.r = (clear * clear * 0.25f + rise * rise) / (2.0f * rise);
        a.yc = spring + rise - a.r;
        list.push_back(a);
    }
    auto archAt = [&](float s) -> const Arch* {
        for (const Arch& a : list) {
            if (s > a.x0 && s < a.x1) {
                return &a;
            }
        }
        return nullptr;
    };
    auto intrados = [&](const Arch& a, float s) {
        const float dx = s - a.xm;
        return a.yc + std::sqrt(std::max(a.r * a.r - dx * dx, 0.0f));
    };
    auto bottom = [&](float s) {
        const Arch* a = archAt(s);
        return a ? std::max(intrados(*a, s), spring) : kBed;
    };
    auto road = [&](float s) { return t.height(s) + 0.02f; };
    auto parapet = [&](float s) { return t.height(s) + parTop; };

    for (float sign : {-1.0f, 1.0f}) {
        // Stirnmauer mit Brüstung (eine Fläche bis zur Brüstungsoberkante)
        face(m, t, 0.0f, len, sign * wallOff, bottom, parapet, kStone, stone, 0.35f);
        face(m, t, 0.0f, len, sign * parInner, road, parapet, kStone, stone);
        // Abdeckplatten auf der Brüstung
        auto copeTop = [&](float s) { return parapet(s) + 0.1f; };
        auto copeLow = [&](float s) { return parapet(s) - 0.02f; };
        deck(m, t, 0.0f, len, sign * (parInner - 0.07f), sign * (wallOff + 0.08f), copeTop, kStoneLight, stone, true);
        face(m, t, 0.0f, len, sign * (wallOff + 0.08f), copeLow, copeTop, kStoneLight, stone);
        face(m, t, 0.0f, len, sign * (parInner - 0.07f), copeLow, copeTop, kStoneLight, stone);
        for (float s : {0.0f, len}) {
            endCap(m, t, s, sign * (parInner - 0.07f), sign * (wallOff + 0.08f), road(s), copeTop(s), kStoneLight, stone,
                   s == 0.0f ? -1.0f : 1.0f);
        }
        // Gesims unter der Fahrbahn
        auto corniceLo = [&](float s) { return t.height(s) - 0.38f; };
        auto corniceHi = [&](float s) { return t.height(s) - 0.14f; };
        face(m, t, 0.0f, len, sign * (wallOff + 0.07f), corniceLo, corniceHi, kStoneLight, stone);
        deck(m, t, 0.0f, len, sign * wallOff, sign * (wallOff + 0.07f), corniceHi, kStoneLight, stone, true);
        // Bogenring aus hellen Keilsteinen
        for (const Arch& a : list) {
            auto ringLo = [&](float s) { return intrados(a, s); };
            auto ringHi = [&](float s) { return std::min(intrados(a, s) + 0.55f, t.height(s) - 0.4f); };
            face(m, t, a.x0, a.x1, sign * (wallOff + 0.06f), ringLo, ringHi, kStoneLight, stone, 0.3f);
        }
    }
    // Gewölbe unter den Bögen
    for (const Arch& a : list) {
        auto soffit = [&](float s) { return intrados(a, s); };
        deck(m, t, a.x0, a.x1, -wallOff - 0.06f, wallOff + 0.06f, soffit, kStoneDark, stone, false, 0.3f);
    }
    // Pfeiler mit Wellenbrechern
    for (int k = 0; k + 1 < arches; ++k) {
        const float s = list[static_cast<size_t>(k)].x1 + pier * 0.5f;
        prism(m, cutwater(t, s, pier * 0.5f, wallOff + 0.1f, 1.4f), kBed, spring + 0.35f, kStone, stone);
        prism(m, cutwater(t, s, pier * 0.5f + 0.08f, wallOff + 0.18f, 1.5f), spring + 0.35f, spring + 0.5f, kStoneLight, stone);
    }
    abutment(m, t, true, wallOff + 0.2f, kStone);
    abutment(m, t, false, wallOff + 0.2f, kStone);
    // Laternen auf den Brüstungsenden
    if (len > 8.0f) {
        for (float sign : {-1.0f, 1.0f}) {
            addLamp(out.lamps, t, t.b.edge, 0.5f, sign * (half + 0.08f), parapet(0.5f) + 0.1f);
            addLamp(out.lamps, t, t.b.edge, len - 0.5f, sign * (half + 0.08f), parapet(len - 0.5f) + 0.1f);
        }
    }
}

// ---------------------------------------------------------------------------
// Hauptstraße: Stahlträger auf Steinpfeilern, Gehwege, Laternen
// ---------------------------------------------------------------------------
void avenueBridge(BridgeGeometry& out, const Track& t) {
    MeshData& m = out.mesh;
    const float stone = mat(Material::Stone);
    const float metal = mat(Material::Metal);
    const float half = t.b.width * 0.5f;
    const float len = t.length();
    const float edge = half + 0.35f;
    const float walkIn = half - 1.6f; // Bordstein: Gehweg 1,6 m + Rand
    auto walk = [&](float s) { return t.height(s) + 0.17f; };
    auto road = [&](float s) { return t.height(s) + 0.02f; };
    auto slabLow = [&](float s) { return t.height(s) - 0.55f; };
    auto girderLow = [&](float s) { return t.height(s) - 1.55f; };

    // Platte mit Gehwegen und Bordsteinen
    deck(m, t, 0.0f, len, -edge, edge, slabLow, kStoneDark, stone, false);
    for (float sign : {-1.0f, 1.0f}) {
        const size_t mark = m.vertices.size();
        deck(m, t, 0.0f, len, sign * walkIn, sign * edge, walk, kSlab, stone, true);
        m.setMaterial(mark, mat(Material::Slabs));
        face(m, t, 0.0f, len, sign * walkIn, road, walk, kStoneLight, stone);
        face(m, t, 0.0f, len, sign * edge, slabLow, walk, kStoneLight, stone);
        for (float s : {0.0f, len}) {
            endCap(m, t, s, sign * walkIn, sign * edge, road(s), walk(s), kStoneLight, stone, s == 0.0f ? -1.0f : 1.0f);
        }
    }
    // Stahlträger (Steg + Untergurt) und Querverbände
    for (float o : {-half + 1.0f, -half / 3.0f, half / 3.0f, half - 1.0f}) {
        for (float s = 0.0f; s < len - 1e-3f; s += 2.0f) {
            const float e = std::min(s + 2.0f, len);
            beam(m, t.at(s, o, t.height(s) - 1.05f), t.at(e, o, t.height(e) - 1.05f), 0.08f, 1.0f, kSteel, metal);
            beam(m, t.at(s, o, girderLow(s) + 0.03f), t.at(e, o, girderLow(e) + 0.03f), 0.45f, 0.06f, kSteel, metal);
        }
    }
    for (float s = 1.0f; s < len - 0.5f; s += 3.0f) {
        beam(m, t.at(s, -half + 1.0f, t.height(s) - 0.95f), t.at(s, half - 1.0f, t.height(s) - 0.95f), 0.06f, 0.45f, kSteel, metal);
    }
    // Steinpfeiler im Fluss
    const float ws = t.b.waterStart;
    const float we = t.b.waterEnd;
    const int spans = std::max(1, static_cast<int>(std::ceil((we - ws) / 16.0f)));
    for (int j = 1; j < spans; ++j) {
        const float s = ws + (we - ws) * static_cast<float>(j) / static_cast<float>(spans);
        const float topY = girderLow(s);
        prism(m, cutwater(t, s, 0.8f, half - 0.4f, 1.6f), kBed, topY - 0.3f, kStone, stone);
        prism(m, cutwater(t, s, 0.95f, half - 0.25f, 1.7f), topY - 0.3f, topY, kStoneLight, stone);
    }
    // Stahlgeländer: Pfosten, Handlauf, Fußholm, Stäbe
    for (float sign : {-1.0f, 1.0f}) {
        const float o = sign * (edge - 0.06f);
        const int posts = std::max(2, static_cast<int>(std::ceil(len / 2.0f)) + 1);
        for (int k = 0; k < posts; ++k) {
            const float s = len * static_cast<float>(k) / static_cast<float>(posts - 1);
            box(m, t.at(s, o, walk(s) + 0.5f), t.dir3(s), glm::vec3(0.0f, 1.0f, 0.0f), t.side3(s), glm::vec3(0.05f, 0.5f, 0.05f),
                kSteel, metal);
            if (k + 1 < posts) {
                const float e = len * static_cast<float>(k + 1) / static_cast<float>(posts - 1);
                beam(m, t.at(s, o, walk(s) + 1.0f), t.at(e, o, walk(e) + 1.0f), 0.08f, 0.06f, kSteel, metal);
                beam(m, t.at(s, o, walk(s) + 0.12f), t.at(e, o, walk(e) + 0.12f), 0.05f, 0.05f, kSteel, metal);
            }
        }
        for (float s = 0.3f; s < len - 0.2f; s += 0.3f) {
            box(m, t.at(s, o, walk(s) + 0.56f), t.dir3(s), glm::vec3(0.0f, 1.0f, 0.0f), t.side3(s),
                glm::vec3(0.012f, 0.42f, 0.012f), kSteel, metal);
        }
        // Laternen auf dem Gehweg, über dem Wasser verteilt
        const int count = std::max(2, static_cast<int>(std::round((we - ws) / 9.0f)) + 1);
        for (int k = 0; k < count; ++k) {
            const float s = ws + (we - ws) * static_cast<float>(k) / static_cast<float>(count - 1);
            addLamp(out.lamps, t, t.b.edge, s, sign * (edge - 0.4f), walk(s));
        }
    }
    abutment(m, t, true, edge + 0.2f, kStone);
    abutment(m, t, false, edge + 0.2f, kStone);
}

} // namespace

BridgeGeometry buildBridges(const RoadNetwork& roads, const Terrain& terrain) {
    (void)terrain;
    BridgeGeometry out;
    for (const RoadNetwork::Bridge& b : roads.bridges()) {
        if (b.path.size() < 2) {
            continue;
        }
        const Track t(b);
        switch (b.type) {
        case RoadType::Alley:
        case RoadType::Footpath: woodenBridge(out, t); break;
        case RoadType::Street: stoneArchBridge(out, t); break;
        case RoadType::Avenue: avenueBridge(out, t); break;
        }
    }
    return out;
}

} // namespace tt
