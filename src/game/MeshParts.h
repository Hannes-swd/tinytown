#pragma once

// Kleine Bausteine für im Code erzeugte Straßenmöbel (Wartehäuschen, Gleise, Schranken, Hydranten).

#include "geometry/Mesh.h"
#include "render/Materials.h"

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>
#include <vector>

namespace tt::parts {

// Vieleck mit fester Normalen (konvex), Umlaufsinn wird an der Normalen ausgerichtet
inline void face(MeshData& mesh, const std::vector<glm::vec3>& p, glm::vec3 n, glm::vec3 color, Material m) {
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& v : p) {
        mesh.vertices.push_back({v, n, color, materialValue(m)});
    }
    for (uint32_t i = 1; i + 1 < p.size(); ++i) {
        const bool ok = glm::dot(glm::cross(p[i] - p[0], p[i + 1] - p[0]), n) >= 0.0f;
        mesh.indices.insert(mesh.indices.end(), {base, base + (ok ? i : i + 1), base + (ok ? i + 1 : i)});
    }
}

// Konvexer Querschnitt (seitlich, hoch) von a nach b gezogen; side = Einheitsvektor für "seitlich"
inline void extrude(MeshData& mesh, const std::vector<glm::vec2>& profile, glm::vec3 a, glm::vec3 b, glm::vec3 side,
                    glm::vec3 color, Material m, bool caps = true) {
    const glm::vec3 d = b - a;
    if (glm::length(d) < 1e-4f || profile.size() < 3) {
        return;
    }
    const glm::vec3 f = glm::normalize(d);
    glm::vec3 up = glm::normalize(glm::cross(side, f));
    if (up.y < 0.0f || (std::abs(up.y) < 1e-4f && glm::dot(up, glm::vec3(1, 0, 1)) < 0.0f)) {
        up = -up;
    }
    glm::vec2 mid(0.0f);
    for (glm::vec2 q : profile) {
        mid += q / static_cast<float>(profile.size());
    }
    std::vector<glm::vec3> pa;
    std::vector<glm::vec3> pb;
    for (glm::vec2 q : profile) {
        pa.push_back(a + side * q.x + up * q.y);
        pb.push_back(b + side * q.x + up * q.y);
    }
    for (size_t i = 0; i < profile.size(); ++i) {
        const size_t j = (i + 1) % profile.size();
        const glm::vec2 e = profile[j] - profile[i];
        glm::vec2 n2(e.y, -e.x);
        if (glm::length(n2) < 1e-6f) {
            continue;
        }
        n2 = glm::normalize(n2);
        if (glm::dot(n2, (profile[i] + profile[j]) * 0.5f - mid) < 0.0f) {
            n2 = -n2;
        }
        face(mesh, {pa[i], pa[j], pb[j], pb[i]}, side * n2.x + up * n2.y, color, m);
    }
    if (caps) {
        face(mesh, pa, -f, color, m);
        face(mesh, pb, f, color, m);
    }
}

// Rechteckiger Stab
inline void beam(MeshData& mesh, glm::vec3 a, glm::vec3 b, float w, float h, glm::vec3 color, Material m) {
    const glm::vec3 d = b - a;
    glm::vec3 side = glm::cross(d, glm::vec3(0, 1, 0));
    side = glm::length(side) < 1e-4f ? glm::vec3(1, 0, 0) : glm::normalize(side);
    extrude(mesh, {{-w * 0.5f, -h * 0.5f}, {w * 0.5f, -h * 0.5f}, {w * 0.5f, h * 0.5f}, {-w * 0.5f, h * 0.5f}}, a, b, side, color, m);
}

// Runder Stab bzw. Scheibe (kurz und dick), glatt schattiert, r0 -> r1
inline void rod(MeshData& mesh, glm::vec3 a, glm::vec3 b, float r0, float r1, glm::vec3 color, Material m, int sides = 10) {
    const glm::vec3 d = b - a;
    const float len = glm::length(d);
    if (len < 1e-5f) {
        return;
    }
    const glm::vec3 f = d / len;
    const glm::vec3 u = glm::normalize(glm::cross(f, std::abs(f.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
    const glm::vec3 w = glm::cross(f, u);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    std::vector<glm::vec3> ca;
    std::vector<glm::vec3> cb;
    for (int i = 0; i <= sides; ++i) {
        const float t = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
        const glm::vec3 n = u * std::cos(t) + w * std::sin(t);
        mesh.vertices.push_back({a + n * r0, n, color, materialValue(m)});
        mesh.vertices.push_back({b + n * r1, n, color, materialValue(m)});
        if (i < sides) {
            ca.push_back(a + n * r0);
            cb.push_back(b + n * r1);
        }
    }
    for (uint32_t i = 0; i < static_cast<uint32_t>(sides); ++i) {
        const uint32_t q = base + i * 2;
        // f = u x w: von außen gesehen läuft i gegen den Uhrzeigersinn um f
        mesh.indices.insert(mesh.indices.end(), {q, q + 2, q + 3, q, q + 3, q + 1});
    }
    face(mesh, ca, -f, color, m);
    face(mesh, cb, f, color, m);
}

} // namespace tt::parts
