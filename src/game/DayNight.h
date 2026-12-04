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
    // Wintersonne: geht um 7:30 auf, steht mittags nur flach am Himmel, geht um 16:30 unter
    const float a = (hour - 7.5f) / 9.0f * glm::pi<float>();
    const float elev = std::sin(a) * 0.62f; // > 0: Sonne über dem Horizont
    const glm::vec3 sunDir = glm::normalize(glm::vec3(-std::cos(a), std::max(elev, 0.12f) * 1.1f, 0.40f));
    // Mond: gegenüber, flacher, kühl
    const glm::vec3 moonDir = glm::normalize(glm::vec3(std::cos(a) * 0.6f, 0.75f, -0.35f));

    const float sunI = smooth01(-0.05f, 0.25f, elev);
    const float moonI = 1.0f - smooth01(-0.30f, -0.02f, elev);
    const float low = 1.0f - smooth01(0.0f, 0.40f, elev); // tief stehende Sonne: warm/rosa

    // Winter: klares, etwas kühleres Sonnenlicht; Schnee wirft viel Licht zurück (Umgebungslicht)
    glm::vec3 sunCol = dream ? glm::vec3(1.00f, 0.92f, 0.80f) * 1.35f : glm::vec3(1.00f, 0.97f, 0.94f) * 1.5f;
    sunCol = glm::mix(sunCol, glm::vec3(1.00f, 0.62f, 0.45f) * 1.2f, low * 0.75f);
    const glm::vec3 moonCol = glm::vec3(0.36f, 0.44f, 0.70f) * 0.30f; // Mondlicht auf Schnee: hell und blau

    if (elev > -0.16f) {
        d.lightDir = sunDir;
        d.lightColor = sunCol * sunI;
    } else {
        d.lightDir = moonDir;
        d.lightColor = moonCol * moonI;
    }

    d.night = 1.0f - smooth01(-0.22f, 0.10f, elev);
    d.lamps = smooth01(0.15f, 0.55f, d.night);

    const glm::vec3 nightAmb(0.11f, 0.14f, 0.28f);
    const glm::vec3 duskAmb(0.95f, 0.74f, 0.78f);
    glm::vec3 amb = glm::mix(duskAmb, glm::vec3(1.02f, 1.06f, 1.14f), smooth01(0.05f, 0.35f, elev));
    d.ambient = glm::mix(amb, nightAmb, d.night);

    // Winterhimmel: hell und dunstig blau-grau, Dämmerung rosa, Nacht tiefblau
    const glm::vec3 daySky = dream ? glm::vec3(0.40f, 0.47f, 0.60f) : glm::vec3(0.52f, 0.60f, 0.70f);
    const glm::vec3 duskSky = dream ? glm::vec3(0.40f, 0.26f, 0.34f) : glm::vec3(0.45f, 0.30f, 0.32f);
    const glm::vec3 nightSky(0.010f, 0.014f, 0.042f);
    d.sky = glm::mix(glm::mix(duskSky, daySky, smooth01(0.0f, 0.4f, elev)), nightSky, d.night);
    return d;
}

} // namespace tt
