// Alle Geräusche von TinyTown werden hier im Code erzeugt (keine Aufnahmen):
// Rauschen, Filter, Oszillatoren und Hüllkurven. 48 kHz, mono.
#include "audio/Audio.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

constexpr float kRate = 48000.0f;
constexpr float kPi = 3.14159265f;

struct Rng {
    uint32_t s;
    float next() { // -1..1
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(s) / 2147483648.0f - 1.0f;
    }
    float uni() { return 0.5f * (next() + 1.0f); }
};

// Biquad (RBJ-Kochbuch)
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void set(int type, float freq, float q) { // 0 Tiefpass, 1 Hochpass, 2 Bandpass
        const float w = 2.0f * kPi * std::clamp(freq, 10.0f, kRate * 0.45f) / kRate;
        const float c = std::cos(w), s = std::sin(w), alpha = s / (2.0f * q);
        float B0, B1, B2;
        if (type == 0) {
            B0 = (1 - c) / 2; B1 = 1 - c; B2 = (1 - c) / 2;
        } else if (type == 1) {
            B0 = (1 + c) / 2; B1 = -(1 + c); B2 = (1 + c) / 2;
        } else {
            B0 = alpha; B1 = 0; B2 = -alpha;
        }
        const float A0 = 1 + alpha;
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0;
        a1 = -2 * c / A0; a2 = (1 - alpha) / A0;
    }
    float run(float x) {
        const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

// Rosa Rauschen (Paul Kellet, sparsame Fassung)
struct Pink {
    float b0 = 0, b1 = 0, b2 = 0;
    float run(float w) {
        b0 = 0.99765f * b0 + w * 0.0990460f;
        b1 = 0.96300f * b1 + w * 0.2965164f;
        b2 = 0.57000f * b2 + w * 1.0526913f;
        return (b0 + b1 + b2 + w * 0.1848f) * 0.25f;
    }
};

std::vector<float> buffer(float seconds) { return std::vector<float>(static_cast<size_t>(seconds * kRate), 0.0f); }

void normalize(std::vector<float>& d, float peak) {
    float m = 1e-6f;
    for (float x : d) {
        m = std::max(m, std::abs(x));
    }
    for (float& x : d) {
        x *= peak / m;
    }
}

// Schleife nahtlos machen: Ende über den Anfang blenden
std::vector<float> makeLoop(std::vector<float> d, float fadeSeconds) {
    const size_t n = static_cast<size_t>(fadeSeconds * kRate);
    if (d.size() <= 2 * n) {
        return d;
    }
    const size_t len = d.size() - n;
    for (size_t i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n);
        const float a = std::sqrt(t), b = std::sqrt(1.0f - t);
        d[i] = d[i] * a + d[len + i] * b;
    }
    d.resize(len);
    return d;
}

// Glockenschlag (unharmonische Teiltöne einer Kirchenglocke)
void addBell(std::vector<float>& d, size_t at, float base, float gain, float decay) {
    static const float ratio[] = {0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f, 4.166f};
    static const float amp[] = {0.55f, 0.8f, 0.45f, 0.35f, 0.6f, 0.25f, 0.2f, 0.18f, 0.12f};
    for (size_t k = 0; k < 9; ++k) {
        const float f = base * ratio[k];
        const float dec = decay / (0.6f + 0.5f * static_cast<float>(k));
        for (size_t i = at; i < d.size(); ++i) {
            const float t = static_cast<float>(i - at) / kRate;
            const float env = std::exp(-t / dec) * std::min(1.0f, t * 400.0f);
            if (env < 1e-4f && t > 0.05f) {
                break;
            }
            d[i] += gain * amp[k] * env * std::sin(2.0f * kPi * f * t + 0.3f * static_cast<float>(k));
        }
    }
}

// Ein Knirschen im Schnee
void addCrunch(std::vector<float>& d, size_t at, float gain, Rng& rng) {
    Biquad hp, bp;
    hp.set(1, 900.0f, 0.7f);
    bp.set(2, 2200.0f + 1500.0f * rng.uni(), 0.9f);
    const size_t len = static_cast<size_t>((0.09f + 0.05f * rng.uni()) * kRate);
    for (size_t i = 0; i < len && at + i < d.size(); ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(len);
        // körniges Knirschen: Rauschen, zufällig zerhackt
        float grain = rng.uni() < 0.35f ? rng.next() : 0.15f * rng.next();
        const float env = std::sin(kPi * std::min(1.0f, t * 1.4f)) * (1.0f - t);
        d[at + i] += gain * env * bp.run(hp.run(grain)) * 2.5f;
    }
}

std::vector<float> sfxClick() {
    auto d = buffer(0.06f);
    for (size_t i = 0; i < d.size(); ++i) {
        const float t = static_cast<float>(i) / kRate;
        d[i] = std::sin(2 * kPi * 1350.0f * t) * std::exp(-t / 0.010f) +
               0.35f * std::sin(2 * kPi * 2700.0f * t) * std::exp(-t / 0.005f);
    }
    normalize(d, 0.30f);
    return d;
}

std::vector<float> sfxOpen() { // weiches "Plopp" nach oben
    auto d = buffer(0.14f);
    float ph = 0.0f;
    for (size_t i = 0; i < d.size(); ++i) {
        const float t = static_cast<float>(i) / kRate;
        ph += 2 * kPi * (520.0f + 900.0f * t / 0.14f) / kRate;
        d[i] = std::sin(ph) * std::exp(-t / 0.035f) * std::min(1.0f, t * 600.0f);
    }
    normalize(d, 0.25f);
    return d;
}

std::vector<float> sfxRoad() { // dumpfer Aufschlag + Kies/Asphalt-Schaben
    auto d = buffer(0.55f);
    Rng rng{91u};
    Biquad lp, lp2;
    lp.set(0, 700.0f, 0.7f);
    lp2.set(0, 2400.0f, 0.6f);
    float ph = 0.0f;
    for (size_t i = 0; i < d.size(); ++i) {
        const float t = static_cast<float>(i) / kRate;
        ph += 2 * kPi * (95.0f - 45.0f * std::min(1.0f, t / 0.12f)) / kRate;
        const float thump = std::sin(ph) * std::exp(-t / 0.09f);
        const float grit = lp2.run(lp.run(rng.next()) + 0.3f * (rng.uni() < 0.05f ? rng.next() : 0.0f));
        const float genv = std::min(1.0f, t * 40.0f) * std::exp(-t / 0.16f);
        d[i] = thump * 0.9f + grit * genv * 1.6f;
    }
    normalize(d, 0.55f);
    return d;
}

std::vector<float> sfxBuild() { // drei Hammerschläge auf Holz
    auto d = buffer(0.75f);
    Rng rng{77u};
    const float hits[] = {0.0f, 0.17f, 0.36f};
    for (int h = 0; h < 3; ++h) {
        Biquad b1, b2;
        b1.set(2, 820.0f + 60.0f * static_cast<float>(h), 6.0f);
        b2.set(2, 1650.0f, 4.0f);
        const size_t at = static_cast<size_t>(hits[h] * kRate);
        const float g = h == 2 ? 1.0f : 0.8f;
        for (size_t i = 0; at + i < d.size() && i < static_cast<size_t>(0.25f * kRate); ++i) {
            const float t = static_cast<float>(i) / kRate;
            const float ex = rng.next() * std::exp(-t / 0.004f);
            const float body = b1.run(ex) * 6.0f + b2.run(ex) * 3.0f;
            const float knock = std::sin(2 * kPi * 140.0f * t) * std::exp(-t / 0.03f);
            d[at + i] += g * (body * std::exp(-t / 0.06f) + knock * 0.6f);
        }
    }
    normalize(d, 0.5f);
    return d;
}

std::vector<float> sfxDemolish() { // Rumms + bröckelnde Steine
    auto d = buffer(1.3f);
    Rng rng{555u};
    Biquad lp;
    lp.set(0, 450.0f, 0.7f);
    float ph = 0.0f;
    for (size_t i = 0; i < d.size(); ++i) {
        const float t = static_cast<float>(i) / kRate;
        ph += 2 * kPi * (70.0f - 30.0f * std::min(1.0f, t / 0.3f)) / kRate;
        const float boom = std::sin(ph) * std::exp(-t / 0.18f);
        const float rumble = lp.run(rng.next()) * std::exp(-t / 0.45f) * std::min(1.0f, t * 30.0f);
        d[i] = boom * 0.8f + rumble * 2.2f;
    }
    // einzelne fallende Brocken
    for (int k = 0; k < 26; ++k) {
        const float when = 0.05f + 1.0f * std::pow(rng.uni(), 1.6f);
        Biquad bp;
        bp.set(2, 600.0f + 2600.0f * rng.uni(), 3.0f);
        const size_t at = static_cast<size_t>(when * kRate);
        const float g = 0.25f + 0.6f * rng.uni() * (1.0f - when);
        for (size_t i = 0; at + i < d.size() && i < 2400; ++i) {
            const float t = static_cast<float>(i) / kRate;
            d[at + i] += g * bp.run(rng.next() * std::exp(-t / 0.006f)) * 5.0f;
        }
    }
    normalize(d, 0.6f);
    return d;
}

std::vector<float> sfxBell() {
    auto d = buffer(6.0f);
    addBell(d, 0, 196.0f, 1.0f, 2.6f); // tiefe Kirchenglocke (G)
    normalize(d, 0.5f);
    return d;
}

std::vector<float> sfxStep() {
    auto d = buffer(0.18f);
    Rng rng{3u};
    addCrunch(d, 0, 1.0f, rng);
    normalize(d, 0.35f);
    return d;
}

// ---------- Schleifen ----------

std::vector<float> loopWind() { // Böen: rosa Rauschen durch langsam wandernden Bandpass
    auto d = buffer(16.0f);
    Rng rng{1234u};
    Pink pink;
    Biquad bp, lp;
    lp.set(0, 1800.0f, 0.5f);
    for (size_t i = 0; i < d.size(); ++i) {
        const float t = static_cast<float>(i) / kRate;
        const float gust = 0.55f + 0.25f * std::sin(2 * kPi * t / 8.0f) + 0.15f * std::sin(2 * kPi * t / 3.2f + 1.0f) +
                           0.05f * std::sin(2 * kPi * t / 1.1f);
        if (i % 64 == 0) {
            bp.set(2, 250.0f + 550.0f * gust, 1.2f);
        }
        const float n = pink.run(rng.next());
        d[i] = lp.run(bp.run(n) * 3.0f + n * 0.15f) * gust;
    }
    d = makeLoop(std::move(d), 2.0f);
    normalize(d, 0.45f);
    return d;
}

std::vector<float> loopEngine() { // Vierzylinder im Leerlauf: Zündungen mit Obertönen, dazu etwas Ansauggeräusch
    auto d = buffer(2.0f);
    Rng rng{777u};
    Biquad lp, body;
    lp.set(0, 700.0f, 0.7f);
    body.set(0, 420.0f, 0.9f);
    for (size_t i = 0; i < d.size(); ++i) { // alle Töne passen ganzzahlig in 2 s: nahtlose Schleife
        const float t = static_cast<float>(i) / kRate;
        float s = 0.0f;
        for (int h = 1; h <= 10; ++h) {
            s += std::sin(2 * kPi * 30.0f * static_cast<float>(h) * t + static_cast<float>(h * h)) / static_cast<float>(h);
        }
        s += 0.45f * std::sin(2 * kPi * 15.0f * t) + 0.25f * std::sin(2 * kPi * 45.0f * t + 1.0f); // ungleiche Zylinder
        d[i] = body.run(s * 0.32f) + lp.run(rng.next()) * 0.10f;
    }
    return d;
}

std::vector<float> loopTraffic() { // Stadtrauschen: tiefes Brummen, Motoren, vorbeirollende Reifen im Schnee
    auto d = buffer(14.0f);
    Rng rng{4321u};
    Biquad lp, lp2;
    lp.set(0, 180.0f, 0.7f);
    lp2.set(0, 900.0f, 0.7f);
    for (size_t i = 0; i < d.size(); ++i) {
        d[i] = lp.run(rng.next()) * 1.6f;
    }
    // Motoren: leicht schwankende Grundtöne mit Obertönen
    for (int m = 0; m < 5; ++m) {
        const float f = 38.0f + 22.0f * rng.uni();
        const float pos = rng.uni() * 14.0f;
        float ph = 0.0f;
        for (size_t i = 0; i < d.size(); ++i) {
            const float t = static_cast<float>(i) / kRate;
            ph += 2 * kPi * f * (1.0f + 0.04f * std::sin(t * 0.9f + static_cast<float>(m))) / kRate;
            const float near = std::exp(-std::pow((t - pos) / 2.5f, 2.0f));
            const float s = std::sin(ph) + 0.5f * std::sin(2 * ph) + 0.3f * std::sin(3 * ph);
            d[i] += s * (0.08f + 0.25f * near);
        }
    }
    // vorbeifahrende Autos: Reifenrauschen schwillt an und ab
    for (int c = 0; c < 6; ++c) {
        const float pos = 1.0f + 12.0f * rng.uni();
        Biquad bp;
        bp.set(2, 500.0f + 400.0f * rng.uni(), 0.8f);
        for (size_t i = 0; i < d.size(); ++i) {
            const float t = static_cast<float>(i) / kRate;
            const float env = std::exp(-std::pow((t - pos) / 0.9f, 2.0f));
            if (env < 1e-3f) {
                continue;
            }
            d[i] += bp.run(rng.next()) * env * 1.4f;
        }
    }
    for (float& x : d) {
        x = lp2.run(x);
    }
    d = makeLoop(std::move(d), 1.5f);
    normalize(d, 0.45f);
    return d;
}

std::vector<float> loopSteps() { // mehrere Leute laufen durch den Schnee
    auto d = buffer(8.0f);
    Rng rng{99u};
    for (int w = 0; w < 4; ++w) {
        const float period = 0.48f + 0.12f * rng.uni();
        float t = rng.uni() * period;
        const float g = 0.4f + 0.6f * rng.uni();
        while (t < 7.6f) {
            addCrunch(d, static_cast<size_t>(t * kRate), g * (0.7f + 0.3f * rng.uni()), rng);
            t += period * (0.95f + 0.1f * rng.uni());
        }
    }
    d = makeLoop(std::move(d), 0.4f);
    normalize(d, 0.4f);
    return d;
}

std::vector<float> loopSiren() { // Martinshorn: zwei Töne (a' und d''), je 0,7 s
    auto d = buffer(2.8f);
    float ph = 0.0f;
    Biquad lp;
    lp.set(0, 2500.0f, 0.7f);
    float f = 440.0f;
    for (size_t i = 0; i < d.size(); ++i) {
        const float t = static_cast<float>(i) / kRate;
        const float target = std::fmod(t, 1.4f) < 0.7f ? 440.0f : 587.0f;
        f += (target - f) * 0.004f; // kurzes Gleiten zwischen den Tönen
        ph += 2 * kPi * f / kRate;
        float s = 0.0f;
        for (int h = 1; h <= 7; ++h) {
            s += std::sin(ph * static_cast<float>(h)) / static_cast<float>(h);
        }
        d[i] = lp.run(s);
    }
    normalize(d, 0.4f);
    return d;
}

std::vector<float> loopBarrier() { // Bahnübergang: helle Glocke, zweimal je Sekunde
    auto d = buffer(1.0f);
    std::vector<float> tmp = buffer(2.0f);
    addBell(tmp, 0, 1250.0f, 1.0f, 0.35f);
    addBell(tmp, static_cast<size_t>(0.5f * kRate), 1250.0f, 1.0f, 0.35f);
    addBell(tmp, static_cast<size_t>(1.0f * kRate), 1250.0f, 1.0f, 0.35f);
    addBell(tmp, static_cast<size_t>(1.5f * kRate), 1250.0f, 1.0f, 0.35f);
    // die zweite Sekunde (mit Ausklang der vorigen Schläge) = nahtlose Schleife
    std::copy(tmp.begin() + static_cast<long>(kRate), tmp.begin() + static_cast<long>(2 * kRate), d.begin());
    normalize(d, 0.35f);
    return d;
}

} // namespace

std::vector<float> synthSfx(Sfx s) {
    switch (s) {
    case Sfx::Click: return sfxClick();
    case Sfx::Open: return sfxOpen();
    case Sfx::Road: return sfxRoad();
    case Sfx::Build: return sfxBuild();
    case Sfx::Demolish: return sfxDemolish();
    case Sfx::Bell: return sfxBell();
    case Sfx::Step: return sfxStep();
    default: return {};
    }
}

std::vector<float> synthLoop(Layer l) {
    switch (l) {
    case Layer::Wind: return loopWind();
    case Layer::Traffic: return loopTraffic();
    case Layer::Steps: return loopSteps();
    case Layer::Siren: return loopSiren();
    case Layer::Barrier: return loopBarrier();
    case Layer::Engine: return loopEngine();
    default: return {};
    }
}

} // namespace tt
