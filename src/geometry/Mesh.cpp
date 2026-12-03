#include "geometry/Mesh.h"

#include "geometry/Polygon.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

// Fügt ein Rechteck mit Mittelpunkt c und Halbachsen u, v hinzu.
// Gegen den Uhrzeigersinn, von außen (Richtung n = u x v) gesehen.
void addQuad(MeshData& mesh, glm::vec3 c, glm::vec3 u, glm::vec3 v, glm::vec3 color) {
    const glm::vec3 n = glm::normalize(glm::cross(u, v));
    const auto base = static_cast<uint32_t>(mesh.vertices.size());

    mesh.vertices.push_back({c - u - v, n, color});
    mesh.vertices.push_back({c + u - v, n, color});
    mesh.vertices.push_back({c + u + v, n, color});
    mesh.vertices.push_back({c - u + v, n, color});

    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

} // namespace

MeshData makeUnitBox() {
    MeshData mesh;
    appendBox(mesh, glm::vec3(0.0f), glm::vec3(1.0f), glm::vec3(1.0f));
    return mesh;
}

MeshData makeUnitPlane() {
    MeshData mesh;
    addQuad(mesh, glm::vec3(0.0f), glm::vec3(0, 0, 0.5f), glm::vec3(0.5f, 0, 0), glm::vec3(1.0f));
    return mesh;
}

void appendBox(MeshData& mesh, glm::vec3 center, glm::vec3 size, glm::vec3 color) {
    const glm::vec3 X{size.x * 0.5f, 0, 0};
    const glm::vec3 Y{0, size.y * 0.5f, 0};
    const glm::vec3 Z{0, 0, size.z * 0.5f};

    addQuad(mesh, center + X, -Z, Y, color);  // +X
    addQuad(mesh, center - X, Z, Y, color);   // -X
    addQuad(mesh, center + Y, Z, X, color);   // +Y
    addQuad(mesh, center - Y, X, Z, color);   // -Y
    addQuad(mesh, center + Z, X, Y, color);   // +Z
    addQuad(mesh, center - Z, -X, Y, color);  // -Z
}

namespace {

void addQuadWithNormal(MeshData& mesh, glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3, glm::vec3 normal,
                       glm::vec3 color) {
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({p0, normal, color});
    mesh.vertices.push_back({p1, normal, color});
    mesh.vertices.push_back({p2, normal, color});
    mesh.vertices.push_back({p3, normal, color});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

} // namespace

void appendOrientedBox(MeshData& mesh, glm::vec2 center, glm::vec2 axisX, glm::vec2 axisY, glm::vec2 halfSize,
                       float y0, float y1, glm::vec3 color) {
    const glm::vec2 ex = axisX * halfSize.x;
    const glm::vec2 ey = axisY * halfSize.y;
    const glm::vec2 c[4] = {center - ex - ey, center + ex - ey, center + ex + ey, center - ex + ey};

    // Dach und Boden
    addQuadWithNormal(mesh, toWorld(c[0], y1), toWorld(c[1], y1), toWorld(c[2], y1), toWorld(c[3], y1),
                      glm::vec3(0, 1, 0), color);
    addQuadWithNormal(mesh, toWorld(c[0], y0), toWorld(c[1], y0), toWorld(c[2], y0), toWorld(c[3], y0),
                      glm::vec3(0, -1, 0), color);

    // Wände: Normale zeigt jeweils von der Mitte weg
    for (int i = 0; i < 4; ++i) {
        const glm::vec2 a = c[i];
        const glm::vec2 b = c[(i + 1) % 4];
        const glm::vec2 out = glm::normalize((a + b) * 0.5f - center);
        addQuadWithNormal(mesh, toWorld(a, y0), toWorld(b, y0), toWorld(b, y1), toWorld(a, y1),
                          glm::vec3(out.x, 0.0f, out.y), color);
    }
}

void appendCylinder(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color, int sides) {
    const float rx = size.x * 0.5f;
    const float rz = size.z * 0.5f;
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= sides; ++i) {
        const float a = 2.0f * glm::pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
        const glm::vec3 dir(std::cos(a), 0.0f, std::sin(a));
        const glm::vec3 offset(dir.x * rx, 0.0f, dir.z * rz);
        const glm::vec3 normal = glm::normalize(glm::vec3(dir.x / std::max(rx, 1e-3f), 0.0f, dir.z / std::max(rz, 1e-3f)));
        mesh.vertices.push_back({base + offset, normal, color});
        mesh.vertices.push_back({base + offset + glm::vec3(0, size.y, 0), normal, color});
    }
    for (uint32_t i = 0; i < static_cast<uint32_t>(sides); ++i) {
        const uint32_t b0 = first + i * 2;
        mesh.indices.insert(mesh.indices.end(), {b0, b0 + 2, b0 + 3, b0, b0 + 3, b0 + 1});
    }
    // Deckel oben
    const auto center = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({base + glm::vec3(0, size.y, 0), glm::vec3(0, 1, 0), color});
    for (int i = 0; i <= sides; ++i) {
        const float a = 2.0f * glm::pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
        mesh.vertices.push_back({base + glm::vec3(std::cos(a) * rx, size.y, std::sin(a) * rz), glm::vec3(0, 1, 0), color});
    }
    for (uint32_t i = 0; i < static_cast<uint32_t>(sides); ++i) {
        mesh.indices.insert(mesh.indices.end(), {center, center + 1 + i, center + 2 + i});
    }
}

void appendCone(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color, int sides) {
    const float rx = size.x * 0.5f;
    const float rz = size.z * 0.5f;
    const glm::vec3 tip = base + glm::vec3(0, size.y, 0);
    const float slope = std::max(rx, rz) / std::max(size.y, 1e-3f);
    for (int i = 0; i < sides; ++i) {
        const float a0 = 2.0f * glm::pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
        const float a1 = 2.0f * glm::pi<float>() * static_cast<float>(i + 1) / static_cast<float>(sides);
        const float am = (a0 + a1) * 0.5f;
        auto normalAt = [&](float a) { return glm::normalize(glm::vec3(std::cos(a), slope, std::sin(a))); };
        const auto b = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({base + glm::vec3(std::cos(a0) * rx, 0, std::sin(a0) * rz), normalAt(a0), color});
        mesh.vertices.push_back({base + glm::vec3(std::cos(a1) * rx, 0, std::sin(a1) * rz), normalAt(a1), color});
        mesh.vertices.push_back({tip, normalAt(am), color});
        mesh.indices.insert(mesh.indices.end(), {b, b + 2, b + 1});
    }
    // Boden
    const auto center = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({base, glm::vec3(0, -1, 0), color});
    for (int i = 0; i <= sides; ++i) {
        const float a = 2.0f * glm::pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
        mesh.vertices.push_back({base + glm::vec3(std::cos(a) * rx, 0, std::sin(a) * rz), glm::vec3(0, -1, 0), color});
    }
    for (uint32_t i = 0; i < static_cast<uint32_t>(sides); ++i) {
        mesh.indices.insert(mesh.indices.end(), {center, center + 2 + i, center + 1 + i});
    }
}

void appendSphere(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color, int rings, int segments) {
    const glm::vec3 radius = size * 0.5f;
    const glm::vec3 center = base + glm::vec3(0, radius.y, 0);
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (int r = 0; r <= rings; ++r) {
        const float phi = glm::pi<float>() * static_cast<float>(r) / static_cast<float>(rings);
        for (int s = 0; s <= segments; ++s) {
            const float theta = 2.0f * glm::pi<float>() * static_cast<float>(s) / static_cast<float>(segments);
            const glm::vec3 unit(std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta));
            const glm::vec3 normal = glm::normalize(unit / glm::max(radius, glm::vec3(1e-3f)));
            mesh.vertices.push_back({center + unit * radius, normal, color});
        }
    }
    const auto stride = static_cast<uint32_t>(segments + 1);
    for (uint32_t r = 0; r < static_cast<uint32_t>(rings); ++r) {
        for (uint32_t s = 0; s < static_cast<uint32_t>(segments); ++s) {
            const uint32_t a = first + r * stride + s;
            const uint32_t b = a + stride;
            mesh.indices.insert(mesh.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
}

void appendGableRoof(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color) {
    const float hx = size.x * 0.5f;
    const float hz = size.z * 0.5f;
    const glm::vec3 ridgeA = base + glm::vec3(-hx, size.y, 0);
    const glm::vec3 ridgeB = base + glm::vec3(hx, size.y, 0);
    const glm::vec3 p0 = base + glm::vec3(-hx, 0, -hz);
    const glm::vec3 p1 = base + glm::vec3(hx, 0, -hz);
    const glm::vec3 p2 = base + glm::vec3(hx, 0, hz);
    const glm::vec3 p3 = base + glm::vec3(-hx, 0, hz);
    const glm::vec3 nMinus = glm::normalize(glm::vec3(0, hz, -size.y));
    const glm::vec3 nPlus = glm::normalize(glm::vec3(0, hz, size.y));
    addQuadWithNormal(mesh, p0, p1, ridgeB, ridgeA, nMinus, color); // Dachfläche -z
    addQuadWithNormal(mesh, p2, p3, ridgeA, ridgeB, nPlus, color);  // Dachfläche +z
    // Giebeldreiecke
    for (int side = 0; side < 2; ++side) {
        const auto b = static_cast<uint32_t>(mesh.vertices.size());
        const glm::vec3 n(side == 0 ? -1.0f : 1.0f, 0.0f, 0.0f);
        if (side == 0) {
            mesh.vertices.push_back({p3, n, color});
            mesh.vertices.push_back({p0, n, color});
            mesh.vertices.push_back({ridgeA, n, color});
        } else {
            mesh.vertices.push_back({p1, n, color});
            mesh.vertices.push_back({p2, n, color});
            mesh.vertices.push_back({ridgeB, n, color});
        }
        mesh.indices.insert(mesh.indices.end(), {b, b + 1, b + 2});
    }
}

void appendFlatQuad(MeshData& mesh, glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d, float y, glm::vec3 color) {
    addQuadWithNormal(mesh, toWorld(a, y), toWorld(b, y), toWorld(c, y), toWorld(d, y), glm::vec3(0, 1, 0), color);
}

void appendStrip(MeshData& mesh, const Polyline& left, const Polyline& right, float y, glm::vec3 color) {
    const size_t n = std::min(left.size(), right.size());
    if (n < 2) {
        return;
    }
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 up(0, 1, 0);
    for (size_t i = 0; i < n; ++i) {
        mesh.vertices.push_back({toWorld(left[i], y), up, color});
        mesh.vertices.push_back({toWorld(right[i], y), up, color});
    }
    for (uint32_t i = 0; i + 1 < n; ++i) {
        const uint32_t l0 = base + i * 2;
        const uint32_t r0 = l0 + 1;
        const uint32_t l1 = l0 + 2;
        const uint32_t r1 = l0 + 3;
        mesh.indices.insert(mesh.indices.end(), {l0, r0, r1, l0, r1, l1});
    }
}

void appendRibbon(MeshData& mesh, const Polyline& line, float width, float y, glm::vec3 color) {
    if (line.size() < 2) {
        return;
    }
    appendStrip(mesh, offsetPolyline(line, width * 0.5f), offsetPolyline(line, -width * 0.5f), y, color);
}

void appendPolygon(MeshData& mesh, const Polyline& outline, float y, glm::vec3 color) {
    const std::vector<uint32_t> tris = triangulatePolygon(outline);
    if (tris.empty()) {
        return;
    }
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (glm::vec2 p : outline) {
        mesh.vertices.push_back({toWorld(p, y), glm::vec3(0, 1, 0), color});
    }
    for (uint32_t i : tris) {
        mesh.indices.push_back(base + i);
    }
}

void appendPolygonWalls(MeshData& mesh, const Polyline& outline, float y0, float y1, glm::vec3 color) {
    const size_t n = outline.size();
    if (n < 3) {
        return;
    }
    const float orientation = signedArea(outline) >= 0.0f ? 1.0f : -1.0f;
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 a = outline[i];
        const glm::vec2 b = outline[(i + 1) % n];
        const glm::vec2 d = b - a;
        if (glm::length(d) < 1e-4f) {
            continue;
        }
        const glm::vec2 out2 = glm::normalize(glm::vec2(d.y, -d.x)) * orientation;
        const glm::vec3 normal(out2.x, 0.0f, out2.y);

        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({toWorld(a, y0), normal, color});
        mesh.vertices.push_back({toWorld(b, y0), normal, color});
        mesh.vertices.push_back({toWorld(b, y1), normal, color});
        mesh.vertices.push_back({toWorld(a, y1), normal, color});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
}

} // namespace tt
