#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace tt {

// Uhrzeit im Spiel. speed = Spielstunden pro echter Minute (0 = angehalten).
struct TimeOfDay {
    float hour = 19.0f;
    float speed = 1.0f;

    void advance(float dtSeconds) {
        hour += speed * dtSeconds / 60.0f;
        hour = std::fmod(hour, 24.0f);
        if (hour < 0.0f) {
            hour += 24.0f;
        }
    }
};

// Licht der Tageszeit: Sonne bzw. Mond, Umgebungslicht, Himmel und wie dunkel es ist.
struct DayLight {
    glm::vec3 lightDir{0.0f, 1.0f, 0.0f}; // zeigt zur Sonne bzw. zum Mond
    glm::vec3 lightColor{1.0f};
    glm::vec3 ambient{1.0f};
    glm::vec3 sky{0.1f};
    float night = 0.0f; // 0 = Tag, 1 = Nacht
    float lamps = 0.0f; // wie hell Laternen und Fenster leuchten (0..1)
};

inline float smooth01(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline DayLight computeDayLight(float hour, bool dream) {
    DayLight d;
    // Sonne: geht um 6 Uhr im Osten auf, steht um 12 Uhr am höchsten, geht um 18 Uhr unter
    const float a = (hour - 6.0f) / 12.0f * glm::pi<float>();
    const float elev = std::sin(a); // > 0: Sonne über dem Horizont
    const glm::vec3 sunDir = glm::normalize(glm::vec3(-std::cos(a), std::max(elev, 0.12f) * 1.1f, 0.40f));
    // Mond: gegenüber, flacher, kühl
    const glm::vec3 moonDir = glm::normalize(glm::vec3(std::cos(a) * 0.6f, 0.75f, -0.35f));

    const float sunI = smooth01(-0.05f, 0.25f, elev);
    const float moonI = 1.0f - smooth01(-0.30f, -0.02f, elev);
    const float low = 1.0f - smooth01(0.0f, 0.45f, elev); // tief stehende Sonne: warm/orange

    glm::vec3 sunCol = dream ? glm::vec3(1.00f, 0.86f, 0.68f) * 1.45f : glm::vec3(1.00f, 0.97f, 0.92f) * 1.6f;
    sunCol = glm::mix(sunCol, glm::vec3(1.00f, 0.55f, 0.32f) * 1.25f, low * 0.8f);
    const glm::vec3 moonCol = glm::vec3(0.30f, 0.38f, 0.62f) * 0.22f;

    if (elev > -0.16f) {
        d.lightDir = sunDir;
        d.lightColor = sunCol * sunI;
    } else {
        d.lightDir = moonDir;
        d.lightColor = moonCol * moonI;
    }

    d.night = 1.0f - smooth01(-0.22f, 0.10f, elev);
    d.lamps = smooth01(0.15f, 0.55f, d.night);

    const glm::vec3 nightAmb(0.09f, 0.12f, 0.24f);
    const glm::vec3 duskAmb(1.00f, 0.72f, 0.62f);
    glm::vec3 amb = glm::mix(duskAmb, glm::vec3(1.0f), smooth01(0.05f, 0.4f, elev));
    d.ambient = glm::mix(amb, nightAmb, d.night);

    const glm::vec3 daySky = dream ? glm::vec3(0.10f, 0.07f, 0.16f) : glm::vec3(0.30f, 0.38f, 0.48f);
    const glm::vec3 duskSky = dream ? glm::vec3(0.16f, 0.06f, 0.10f) : glm::vec3(0.32f, 0.16f, 0.12f);
    const glm::vec3 nightSky(0.008f, 0.010f, 0.030f);
    d.sky = glm::mix(glm::mix(duskSky, daySky, smooth01(0.0f, 0.4f, elev)), nightSky, d.night);
    return d;
}

} // namespace tt
