#include "debug/Diagnostics.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace tt::debug {

std::atomic<unsigned> g_watchBeat{0}; // zählt Bilder; der Test-Wachhund prüft, ob es weitergeht

// Test-Wachhund: hängt das Spiel 10 s lang, meldet er, wo, und beendet es (statt ewig zu warten)
void startWatchdog() {
    std::thread([] {
        unsigned last = g_watchBeat.load();
        int still = 0;
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            const unsigned now = g_watchBeat.load();
            still = (now == last && now > 0) ? still + 1 : 0;
            last = now;
            if (still >= 10) {
                std::fprintf(stderr, "[Haenger] seit 10 s kein Bild: Abschnitt %d, Fahrzeug #%d\n", tt::g_watchStage.load(),
                             tt::g_watchVehicle.load());
                std::fflush(stderr);
                std::_Exit(3);
            }
        }
    }).detach();
}

// Test: Fahrzeuge, deren Grundrisse sich überschneiden (0.25 m Toleranz rundum), nach stderr
int reportOverlaps(const tt::Traffic& traffic, const std::vector<tt::VehicleView>& views, float now) {
    struct Box { glm::vec2 c, f, r; float hl, hw; };
    std::vector<Box> boxes;
    boxes.reserve(views.size());
    for (const tt::VehicleView& v : views) {
        const glm::vec2 c(v.transform[3].x, v.transform[3].z);
        glm::vec2 f(v.transform[2].x, v.transform[2].z);
        f = glm::length(f) > 1e-4f ? glm::normalize(f) : glm::vec2(0.0f, 1.0f);
        const glm::vec2 r(f.y, -f.x);
        boxes.push_back({c, f, r, v.length * 0.5f - 0.25f, v.width * 0.5f - 0.25f});
    }
    auto proj = [](const Box& b, glm::vec2 axis) {
        return b.hl * std::abs(glm::dot(b.f, axis)) + b.hw * std::abs(glm::dot(b.r, axis));
    };
    int count = 0;
    for (size_t i = 0; i < boxes.size(); ++i) {
        for (size_t j = i + 1; j < boxes.size(); ++j) {
            const Box& a = boxes[i];
            const Box& b = boxes[j];
            const glm::vec2 d = b.c - a.c;
            if (glm::dot(d, d) > 100.0f) {
                continue;
            }
            bool sep = false;
            for (glm::vec2 axis : {a.f, a.r, b.f, b.r}) {
                if (std::abs(glm::dot(d, axis)) > proj(a, axis) + proj(b, axis)) {
                    sep = true;
                    break;
                }
            }
            if (!sep) {
                ++count;
                const tt::VehicleView& va = views[i];
                const tt::VehicleView& vb = views[j];
                std::fprintf(stderr, "[Ueberlappung] t=%.0f #%u%s%s %s und #%u%s%s %s bei (%.1f, %.1f)\n", now, va.id,
                             va.parked ? " geparkt" : "", va.siren ? " Blaulicht" : "", traffic.debugDescribe(va.id).c_str(), vb.id, vb.parked ? " geparkt" : "",
                             vb.siren ? " Blaulicht" : "", traffic.debugDescribe(vb.id).c_str(), a.c.x, a.c.y);
            }
        }
    }
    return count;
}

} // namespace tt::debug
