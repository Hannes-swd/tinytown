#include "audio/Soundscape.h"

#include "audio/Audio.h"
#include "game/Railway.h"
#include "game/Traffic.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {
float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
} // namespace

void Soundscape::update(Audio& audio, const Input& in, float dt) {
    dt = std::min(dt, 0.25f);
    const glm::vec3 fwd = in.target - in.eye;
    glm::vec3 right = glm::cross(fwd, glm::vec3(0.0f, 1.0f, 0.0f));
    right = glm::length(right) > 1e-4f ? glm::normalize(right) : glm::vec3(1.0f, 0.0f, 0.0f);
    // Ohr: im Ego-Modus am Kopf, sonst zwischen Auge und Blickpunkt (näher am Boden)
    const glm::vec3 ear = in.walking ? in.eye : glm::mix(in.target, in.eye, std::min(1.0f, 40.0f / std::max(in.distance, 1.0f)));
    auto panOf = [&](glm::vec3 p) {
        const glm::vec3 d = p - ear;
        const float len = glm::length(d);
        return len > 1e-3f ? std::clamp(glm::dot(d / len, right), -1.0f, 1.0f) * 0.8f : 0.0f;
    };
    const float d = in.walking ? 3.0f : in.distance;
    const float near = 1.0f - smooth01((d - 20.0f) / 220.0f); // nah: Stadtleben
    const float far = smooth01((d - 250.0f) / 900.0f);        // fern: nur Wind und Glocken
    const float night = (in.hour < 6.0f || in.hour > 21.5f) ? 1.0f : 0.0f;

    // Verkehr: Fahrzeuge in Hörweite des Blickpunkts
    float traffic = 0.0f;
    float sirenGain = 0.0f, sirenPan = 0.0f;
    if (in.vehicles) {
        const float hear = 40.0f + d * 0.6f;
        for (const VehicleView& v : *in.vehicles) {
            const glm::vec3 p(v.transform[3]);
            const float dist = glm::distance(p, ear);
            if (!v.parked && dist < hear) {
                traffic += (0.3f + std::min(v.speed, 14.0f) / 14.0f) * (1.0f - dist / hear);
            }
            if (v.siren) {
                const float g = 1.0f / (1.0f + (dist / 70.0f) * (dist / 70.0f));
                if (g > sirenGain) {
                    sirenGain = g;
                    sirenPan = panOf(p);
                }
            }
        }
    }
    audio.setLayer(Layer::Traffic, near * std::min(1.0f, traffic / 6.0f) * (1.0f - 0.35f * night) * 0.8f);
    audio.setLayer(Layer::Siren, sirenGain * 0.55f, sirenPan);

    // Schritte vieler Leute (nur nah)
    const float stepsNear = 1.0f - smooth01((d - 8.0f) / 80.0f);
    audio.setLayer(Layer::Steps, stepsNear * std::min(1.0f, static_cast<float>(in.peopleNear) / 8.0f) * 0.7f);

    // Wind: immer leise da, oben über der Stadt kräftiger
    const float windK = 0.55f + 0.9f * std::clamp(in.wind, 0.0f, 1.0f); // Wetter: Sturm lauter
    audio.setLayer(Layer::Wind, (0.18f + 0.18f * (1.0f - near) + 0.3f * far) * windK);

    // Bahnübergang: nächster geschlossener Übergang
    float barrier = 0.0f, barrierPan = 0.0f;
    if (in.crossings) {
        for (const RailCrossing& c : *in.crossings) {
            if (!c.closed) {
                continue;
            }
            const glm::vec3 p(c.pos.x, ear.y > 0.0f ? std::min(ear.y, 2.0f) : 0.0f, c.pos.y);
            const float dist = glm::distance(p, ear);
            const float g = 1.0f / (1.0f + (dist / 45.0f) * (dist / 45.0f));
            if (g > barrier) {
                barrier = g;
                barrierPan = panOf(p);
            }
        }
    }
    audio.setLayer(Layer::Barrier, barrier * 0.6f, barrierPan);

    // Kirchenglocken: volle Stunde schlägt (1-12 Schläge), aus der Ferne lauter; fern auch mal zwischendurch
    const int hour = static_cast<int>(std::floor(in.hour)) % 24;
    if (m_lastHour >= 0 && hour != m_lastHour && !in.paused) {
        m_strikesLeft = hour % 12 == 0 ? 12 : hour % 12;
        m_strikeWait = 0.0f;
        if (night > 0.5f) {
            m_strikesLeft = std::min(m_strikesLeft, 3); // nachts zurückhaltend
        }
    }
    m_lastHour = hour;
    const float bellGain = 0.25f + 0.45f * far + 0.2f * (1.0f - near);
    if (m_strikesLeft > 0) {
        m_strikeWait -= dt;
        if (m_strikeWait <= 0.0f) {
            audio.play(Sfx::Bell, bellGain, -0.2f);
            --m_strikesLeft;
            m_strikeWait = 2.4f;
        }
    } else if (far > 0.2f && !in.paused) {
        m_farBellWait -= dt;
        if (m_farBellWait <= 0.0f) {
            m_rng = m_rng * 1664525u + 1013904223u;
            const float r = static_cast<float>(m_rng >> 8) / 16777216.0f;
            audio.play(Sfx::Bell, bellGain * 0.7f, r * 1.2f - 0.6f, 0.9f + 0.25f * r);
            m_farBellWait = 25.0f + 45.0f * r;
        }
    }

    // Eigene Schritte im Ego-Modus
    if (in.walking && in.walkSpeed > 0.5f) {
        m_stepWait -= dt;
        if (m_stepWait <= 0.0f) {
            m_rng = m_rng * 1664525u + 1013904223u;
            const float r = static_cast<float>(m_rng >> 8) / 16777216.0f;
            audio.play(Sfx::Step, 0.8f, 0.0f, 0.85f + 0.3f * r);
            m_stepWait = std::clamp(0.75f / std::max(in.walkSpeed, 0.1f) * 1.6f, 0.28f, 0.6f);
        }
    } else {
        m_stepWait = 0.1f;
    }
}

} // namespace tt
