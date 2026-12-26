#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace tt {

// ===========================================================================
// Test (--hitchlog): Zeitmessung je Abschnitt der Hauptschleife. Langsame Bilder werden mit den teuersten
// Abschnitten gemeldet, alle 30 s eine Zusammenfassung. Ohne den Schalter kostet eine Marke nur eine Abfrage.
//  - stage(n):  neuer Abschnitt (Nummern wie g_watchStage, siehe main.cpp)
//  - Scope:     benannter Teil innerhalb eines Abschnitts (zählt zusätzlich, nicht doppelt zur Summe)
//  - Wait:      Warten auf Grafikkarte/Bildschirm; zählt nicht als CPU-Arbeit
// ===========================================================================
namespace hitch {

using Clock = std::chrono::steady_clock;

inline bool g_on = false;
inline float g_limitMs = 15.0f; // ab dieser CPU-Zeit wird ein Bild einzeln gemeldet

struct Acc {
    double sum = 0.0, worst = 0.0;
    int over5 = 0;
    int count = 0; // Bilder, in denen der Abschnitt vorkam
};

struct State {
    Clock::time_point frameStart{}, stageStart{};
    int stage = 0;
    std::map<int, double> stages;             // dieses Bild (ms)
    std::map<std::string, double> scopes;     // dieses Bild (ms)
    double wait = 0.0;                        // dieses Bild (ms)
    std::map<std::string, Acc> total;
    long frames = 0;
    double time = 0.0, cpuSum = 0.0, cpuWorst = 0.0, frameWorst = 0.0;
    std::array<int, 4> cpuOver{}, frameOver{}; // über 16.7 / 25 / 50 / 100 ms
    double nextReport = 30.0;
    bool started = false;
};
inline State g_state; // nur vom Haupt-Thread benutzt

inline double ms(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }

inline void stage(int n) {
    if (!g_on) {
        return;
    }
    const auto now = Clock::now();
    g_state.stages[g_state.stage] += ms(g_state.stageStart, now);
    g_state.stageStart = now;
    g_state.stage = n;
}

class Scope {
public:
    explicit Scope(const char* name) : m_name(g_on ? name : nullptr) {
        if (m_name) {
            m_start = Clock::now();
        }
    }
    ~Scope() {
        if (m_name) {
            g_state.scopes[m_name] += ms(m_start, Clock::now());
        }
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    const char* m_name;
    Clock::time_point m_start{};
};

class Wait {
public:
    Wait() {
        if (g_on) {
            m_start = Clock::now();
        }
    }
    ~Wait() {
        if (g_on) {
            g_state.wait += ms(m_start, Clock::now());
        }
    }
    Wait(const Wait&) = delete;
    Wait& operator=(const Wait&) = delete;

private:
    Clock::time_point m_start{};
};

inline void report() {
    State& s = g_state;
    if (s.frames == 0) {
        return;
    }
    std::fprintf(stderr,
                 "[Ruckler] %.0f s, %ld Bilder (%.1f/s) | CPU Mittel %.2f, schlechtestes %.1f ms, >16/25/50/100: %d/%d/%d/%d | "
                 "Bild schlechtestes %.1f ms, >16/25/50/100: %d/%d/%d/%d\n",
                 s.time, s.frames, static_cast<double>(s.frames) / s.time, s.cpuSum / static_cast<double>(s.frames), s.cpuWorst,
                 s.cpuOver[0], s.cpuOver[1], s.cpuOver[2], s.cpuOver[3], s.frameWorst, s.frameOver[0], s.frameOver[1],
                 s.frameOver[2], s.frameOver[3]);
    std::vector<std::pair<std::string, Acc>> list(s.total.begin(), s.total.end());
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second.worst > b.second.worst; });
    for (size_t k = 0; k < list.size() && k < 24 && list[k].second.worst > 1.0; ++k) {
        std::fprintf(stderr, "[Ruckler]   %-22s schlechtestes %7.2f ms, Mittel %6.3f ms, >5 ms: %d von %d mal\n", list[k].first.c_str(),
                     list[k].second.worst, list[k].second.sum / static_cast<double>(s.frames), list[k].second.over5, list[k].second.count);
    }
}

// Bildanfang: letztes Bild auswerten. measure = false: noch Ladephase, nicht mitzählen
inline void frame(bool measure, double gameTime) {
    if (!g_on) {
        return;
    }
    State& s = g_state;
    stage(0);
    const auto now = Clock::now();
    if (s.started && measure) {
        const double total = ms(s.frameStart, now);
        const double cpu = total - s.wait;
        ++s.frames;
        s.time += total * 0.001;
        s.cpuSum += cpu;
        s.cpuWorst = std::max(s.cpuWorst, cpu);
        s.frameWorst = std::max(s.frameWorst, total);
        const double limits[4] = {16.7, 25.0, 50.0, 100.0};
        for (size_t k = 0; k < 4; ++k) {
            s.cpuOver[k] += cpu > limits[k] ? 1 : 0;
            s.frameOver[k] += total > limits[k] ? 1 : 0;
        }
        std::vector<std::pair<double, std::string>> parts;
        for (const auto& [n, t] : s.stages) {
            parts.emplace_back(t, "#" + std::to_string(n));
        }
        for (const auto& [n, t] : s.scopes) {
            parts.emplace_back(t, n);
        }
        parts.emplace_back(s.wait, "(warten)");
        for (const auto& [t, n] : parts) {
            Acc& a = s.total[n];
            a.sum += t;
            a.worst = std::max(a.worst, t);
            a.over5 += t > 5.0 ? 1 : 0;
            ++a.count;
        }
        if (cpu > g_limitMs) {
            std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            std::string text;
            char b[96];
            for (size_t k = 0; k < parts.size() && k < 9 && parts[k].first > 0.8; ++k) {
                std::snprintf(b, sizeof(b), " %s %.1f", parts[k].second.c_str(), parts[k].first);
                text += b;
            }
            std::fprintf(stderr, "[Bild] t=%.2f CPU %.1f ms (Bild %.1f):%s\n", gameTime, cpu, total, text.c_str());
        }
        if (s.time >= s.nextReport) {
            s.nextReport += 30.0;
            report();
        }
    }
    s.started = true;
    s.stages.clear();
    s.scopes.clear();
    s.wait = 0.0;
    s.frameStart = Clock::now();
    s.stageStart = s.frameStart;
}

} // namespace hitch

// Marke, wo die Simulation gerade steckt (für den Wachhund); misst nebenbei die Abschnitte
class WatchStage {
public:
    WatchStage& operator=(int n) {
        m_value.store(n, std::memory_order_relaxed);
        hitch::stage(n);
        return *this;
    }
    int load() const { return m_value.load(std::memory_order_relaxed); }

private:
    std::atomic<int> m_value{0};
};

} // namespace tt
