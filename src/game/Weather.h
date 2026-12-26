#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tt {

// Winterwetter: klar, bewölkt mit leichtem Schnee, Nebel, Schneesturm. Wechselt automatisch
// (Dauer in Spielstunden) oder bleibt fest eingestellt. Übergänge werden weich überblendet.
enum class WeatherKind : int { Clear = 0, Snow = 1, Fog = 2, Storm = 3, Count = 4 };

// Alles, was das Wetter beeinflusst (überblendbar)
struct WeatherState {
    float snowfall = 0.0f;  // fallender Schnee 0..1
    float cloud = 0.0f;     // Bewölkung 0..1 (Sonne schwächer, Himmel grau)
    float fog = 0.0f;       // Nebeldichte je Meter
    float wind = 0.0f;      // Wind 0..1 (Schnee schräg, Bäume, Rauch)
    float dark = 0.0f;      // Sturm verdunkelt zusätzlich
    // Folgen
    float trafficSpeed = 1.0f; // Faktor aufs Tempo
    float risk = 1.0f;         // Faktor auf Unfälle / Stürze auf Eis
    float solar = 1.0f;        // Faktor auf Solarstrom
    float windPower = 1.0f;    // Faktor auf Windstrom
    float mood = 0.0f;         // Zuschlag auf die Zufriedenheit
    float outside = 1.0f;      // wie viele Leute draußen sind

    static WeatherState of(WeatherKind k) {
        WeatherState s;
        switch (k) {
        case WeatherKind::Clear:
            s = {0.0f, 0.0f, 0.0f, 0.12f, 0.0f, 1.0f, 1.0f, 1.0f, 0.7f, 0.04f, 1.0f};
            break;
        case WeatherKind::Snow:
            s = {0.55f, 0.75f, 0.0f, 0.3f, 0.0f, 0.88f, 1.4f, 0.4f, 0.9f, 0.0f, 0.85f};
            break;
        case WeatherKind::Fog:
            s = {0.05f, 0.6f, 0.016f, 0.02f, 0.0f, 0.75f, 1.8f, 0.3f, 0.35f, -0.02f, 0.7f};
            break;
        case WeatherKind::Storm:
            s = {1.0f, 1.0f, 0.004f, 1.0f, 1.0f, 0.65f, 2.6f, 0.1f, 1.5f, -0.07f, 0.3f};
            break;
        default: break;
        }
        return s;
    }
    static WeatherState mix(const WeatherState& a, const WeatherState& b, float t) {
        auto m = [t](float x, float y) { return x + (y - x) * t; };
        WeatherState s;
        s.snowfall = m(a.snowfall, b.snowfall);
        s.cloud = m(a.cloud, b.cloud);
        s.fog = m(a.fog, b.fog);
        s.wind = m(a.wind, b.wind);
        s.dark = m(a.dark, b.dark);
        s.trafficSpeed = m(a.trafficSpeed, b.trafficSpeed);
        s.risk = m(a.risk, b.risk);
        s.solar = m(a.solar, b.solar);
        s.windPower = m(a.windPower, b.windPower);
        s.mood = m(a.mood, b.mood);
        s.outside = m(a.outside, b.outside);
        return s;
    }
};

inline const char* weatherName(WeatherKind k) {
    switch (k) {
    case WeatherKind::Clear: return "Klar";
    case WeatherKind::Snow: return "Bewölkt, leichter Schnee";
    case WeatherKind::Fog: return "Nebel";
    case WeatherKind::Storm: return "Schneesturm";
    default: return "?";
    }
}

class Weather {
public:
    // mode: -1 = automatisch, sonst feste Wetterlage (WeatherKind)
    int mode = -1;

    // dtHours: vergangene Spielstunden
    void advance(float dtHours) {
        if (mode >= 0 && static_cast<WeatherKind>(mode) != m_to) {
            startBlend(static_cast<WeatherKind>(mode));
        }
        if (m_blend < 1.0f) {
            m_blend = std::min(1.0f, m_blend + dtHours / kBlendHours);
            if (m_blend >= 1.0f) {
                m_from = m_to;
            }
        }
        if (mode < 0) {
            m_left -= dtHours;
            if (m_left <= 0.0f && m_blend >= 1.0f) {
                startBlend(pickNext(m_to));
            }
        }
    }
    // sofort auf diese Wetterlage (ohne Überblenden), z. B. für Tests
    void setNow(WeatherKind k) {
        m_from = m_to = k;
        m_blend = 1.0f;
        m_left = durationOf(k);
    }

    // Für den Spielstand
    WeatherKind target() const { return m_to; }
    float hoursLeft() const { return m_left; }
    void restore(int savedMode, int kind, float left) {
        mode = std::clamp(savedMode, -1, static_cast<int>(WeatherKind::Count) - 1);
        setNow(static_cast<WeatherKind>(std::clamp(kind, 0, static_cast<int>(WeatherKind::Count) - 1)));
        m_left = std::clamp(left, 0.0f, 24.0f);
    }

    WeatherKind current() const { return m_blend >= 0.5f ? m_to : m_from; }
    WeatherState state() const {
        const float t = m_blend * m_blend * (3.0f - 2.0f * m_blend);
        return WeatherState::mix(WeatherState::of(m_from), WeatherState::of(m_to), t);
    }

private:
    static constexpr float kBlendHours = 0.6f;
    float rnd() {
        m_seed = m_seed * 1664525u + 1013904223u;
        return static_cast<float>(m_seed >> 8) / 16777216.0f;
    }
    float durationOf(WeatherKind k) {
        switch (k) {
        case WeatherKind::Clear: return 3.0f + 5.0f * rnd();
        case WeatherKind::Snow: return 2.0f + 4.0f * rnd();
        case WeatherKind::Fog: return 1.5f + 2.5f * rnd();
        case WeatherKind::Storm: return 1.0f + 2.0f * rnd();
        default: return 3.0f;
        }
    }
    WeatherKind pickNext(WeatherKind k) {
        // Übergänge: Sturm meist über Schneefall, Nebel klart meist auf
        static const float kNext[4][4] = {
            {0.0f, 0.5f, 0.3f, 0.2f},   // klar ->
            {0.45f, 0.0f, 0.25f, 0.3f}, // Schnee ->
            {0.6f, 0.4f, 0.0f, 0.0f},   // Nebel ->
            {0.3f, 0.7f, 0.0f, 0.0f},   // Sturm ->
        };
        float r = rnd();
        const int from = static_cast<int>(k);
        for (int i = 0; i < 4; ++i) {
            r -= kNext[from][i];
            if (r < 0.0f) {
                return static_cast<WeatherKind>(i);
            }
        }
        return WeatherKind::Clear;
    }
    void startBlend(WeatherKind k) {
        m_from = current();
        m_to = k;
        m_blend = m_from == m_to ? 1.0f : 0.0f;
        m_left = durationOf(k);
    }

    WeatherKind m_from = WeatherKind::Snow;
    WeatherKind m_to = WeatherKind::Snow;
    float m_blend = 1.0f;
    float m_left = 3.0f;
    uint32_t m_seed = 12345u;
};

} // namespace tt
