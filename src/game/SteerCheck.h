#pragma once

#include "game/Traffic.h"
#include "game/VehicleCatalog.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace tt {

// ===========================================================================
// Messung (Test, --steercheck): fahren die Fahrzeuge wie echte Autos? Verglichen wird die gezeichnete
// Lage zweier aufeinanderfolgender Bilder:
//  - Drehung im Stand: Richtung ändert sich, obwohl die Hinterachse steht
//  - zu eng:           mehr Drehung je Meter, als der größte Lenkeinschlag hergibt
//  - Sprung:           mehr als 4 Grad in einem Bild oder weiter versetzt, als das Tempo erklärt
//  - Rutschen:         Hinterachse bewegt sich seitwärts statt in Fahrtrichtung
// Schienenfahrzeuge zählen nicht.
// ===========================================================================
class SteerCheck {
public:
    void add(const std::vector<VehicleView>& views, float dt) {
        ++m_frame;
        m_time += dt;
        for (const VehicleView& v : views) {
            const VehicleAxles ax = vehicleAxles(v.model);
            if (ax.rail) {
                continue;
            }
            glm::vec2 f(v.transform[2].x, v.transform[2].z);
            f = glm::length(f) > 1e-4f ? glm::normalize(f) : glm::vec2(0.0f, 1.0f);
            Last now;
            now.rear = glm::dvec2(v.transform[3].x, v.transform[3].z) - glm::dvec2(f) * static_cast<double>(ax.rear);
            now.dir = f;
            now.speed = v.speed;
            now.frame = m_frame;
            now.parked = v.parked;
            const auto it = m_last.find(v.id);
            if (it != m_last.end() && it->second.frame + 1 == m_frame) {
                Last& old = it->second;
                now.bad = old.bad;
                compare(v, ax, old, now, dt);
            }
            m_last[v.id] = now;
        }
        if (m_frame % 600 == 0) { // Verschwundene vergessen
            std::erase_if(m_last, [&](const auto& e) { return e.second.frame + 5 < m_frame; });
        }
    }

    void report(const char* title) const {
        const double veh = std::max(m_vehicleSeconds / 60.0, 1e-6);
        std::fprintf(stderr,
                     "[Lenkung] %s: %.0f s, %.1f Fahrzeug-Minuten, %.0f m gefahren\n"
                     "[Lenkung]   Drehung im Stand: %d Vorgaenge, %d Bilder, zusammen %.0f Grad\n"
                     "[Lenkung]   zu eng gedreht:   %d Vorgaenge, %d Bilder, schlimmster %.0f Grad/m\n"
                     "[Lenkung]   Richtungssprung:  %d Bilder ueber 4 Grad, groesster %.1f Grad\n"
                     "[Lenkung]   Ortssprung:       %d Bilder, groesster %.2f m\n"
                     "[Lenkung]   Hinterachse rutscht: %d Vorgaenge, %d Bilder, zusammen %.1f m\n"
                     "[Lenkung]   Vorgaenge je Fahrzeug-Minute: %.2f\n",
                     title, m_time, veh, m_meters, m_events[0], m_frames[0], m_standDeg, m_events[1], m_frames[1], m_worstPerMeter,
                     m_frames[2], m_worstJump, m_frames[3], m_worstMove, m_events[4], m_frames[4], m_slip,
                     static_cast<double>(m_events[0] + m_events[1] + m_frames[2] + m_frames[3] + m_events[4]) / veh);
    }
    bool verbose = false; // jeden Vorgang einzeln melden

private:
    struct Last {
        glm::dvec2 rear{0.0};
        glm::vec2 dir{0.0f, 1.0f};
        float speed = 0.0f;
        uint64_t frame = 0;
        uint8_t bad = 0; // laufende Verstöße (Bits)
        bool parked = false;
    };

    void compare(const VehicleView& v, const VehicleAxles& ax, const Last& old, Last& now, float dt) {
        const glm::vec2 d(now.rear - old.rear);
        const float cr = old.dir.x * now.dir.y - old.dir.y * now.dir.x;
        const float turn = std::atan2(cr, glm::dot(old.dir, now.dir)) * 57.29578f;
        const float aturn = std::abs(turn);
        const glm::vec2 sum = old.dir + now.dir;
        const glm::vec2 mid = glm::length(sum) > 1e-3f ? glm::normalize(sum) : old.dir;
        const float along = std::abs(glm::dot(d, mid));
        const float side = std::abs(d.x * -mid.y + d.y * mid.x);
        const float dist = glm::length(d);
        if (!v.parked) {
            m_vehicleSeconds += dt;
            m_meters += along;
        }
        const float maxPerMeter = 57.29578f * std::tan(0.90f) / ax.wheelbase; // knapp 52 Grad Einschlag
        flag(0, v, now, aturn > 0.02f && dist < 0.0005f, aturn);
        if (aturn > 0.02f && dist < 0.0005f) {
            m_standDeg += aturn;
        }
        const bool tight = dist >= 0.0005f && aturn > 0.05f && aturn > maxPerMeter * along + 0.03f;
        if (tight) {
            m_worstPerMeter = std::max(m_worstPerMeter, aturn / std::max(dist, 0.02f));
        }
        flag(1, v, now, tight, aturn / std::max(dist, 0.004f));
        flag(2, v, now, aturn > 4.0f, aturn);
        m_worstJump = std::max(m_worstJump, aturn);
        const float expected = std::max(old.speed, v.speed) * dt * 1.6f + 0.12f;
        flag(3, v, now, dist > expected, dist);
        if (dist > expected) {
            m_worstMove = std::max(m_worstMove, dist);
        }
        const bool slip = side > 0.004f && side > 0.12f * along;
        if (slip) {
            m_slip += side;
        }
        flag(4, v, now, slip, side);
    }

    void flag(int k, const VehicleView& v, Last& now, bool bad, float value) {
        const uint8_t bit = static_cast<uint8_t>(1u << k);
        if (bad) {
            ++m_frames[k];
            if ((now.bad & bit) == 0) {
                ++m_events[k];
                if (verbose && m_events[k] <= 40) {
                    static const char* names[] = {"Stand", "eng", "Richtungssprung", "Ortssprung", "Rutschen"};
                    std::fprintf(stderr, "[Lenkung] t=%.2f #%u %s%s %.3f bei (%.1f, %.1f) v=%.2f\n", m_time, v.id, names[k],
                                 v.parked ? " (geparkt)" : "", value, v.transform[3].x, v.transform[3].z, v.speed);
                }
            }
            now.bad |= bit;
        } else {
            now.bad &= static_cast<uint8_t>(~bit);
        }
    }

    std::unordered_map<uint32_t, Last> m_last;
    uint64_t m_frame = 0;
    double m_time = 0.0;
    double m_vehicleSeconds = 0.0;
    double m_meters = 0.0;
    double m_standDeg = 0.0;
    double m_slip = 0.0;
    float m_worstPerMeter = 0.0f;
    float m_worstJump = 0.0f;
    float m_worstMove = 0.0f;
    int m_events[5]{};
    int m_frames[5]{};
};

} // namespace tt
