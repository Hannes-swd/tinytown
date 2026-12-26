#include "game/VehicleWheels.h"

#include "assets/Kit.h"
#include "game/VehicleCatalog.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tt {

namespace {
constexpr int kMaxAxles = 3;
constexpr float kJump = 8.0f;     // weiter in einem Bild: Fahrzeug wurde versetzt, nicht gefahren
// Zehn Speichen wiederholen sich alle 0,63 rad: ab der halben Drehung je Bild scheinen sie rückwärts zu laufen
constexpr float kBlurOn = 0.27f;
constexpr float kBlurOff = 0.21f;
} // namespace

std::vector<std::string> vehicleWheelPieces(const std::string& model, bool blurred) {
    std::vector<std::string> out;
    for (int axle = 1; axle <= kMaxAxles; ++axle) {
        for (const char* side : {"_p", "_n"}) {
            out.push_back(model + (blurred ? "_wheelblur" : "_wheel") + std::to_string(axle) + side);
        }
    }
    return out;
}

VehicleWheels::VehicleWheels(const Kit& kit) {
    const auto listFor = [&](int piece) {
        m_pieces.push_back(piece);
        return static_cast<int>(m_pieces.size()) - 1;
    };
    for (const VehicleModel& vm : vehicleModels()) {
        std::vector<Wheel> wheels;
        const auto names = vehicleWheelPieces(vm.piece, false);
        const auto blurs = vehicleWheelPieces(vm.piece, true);
        for (size_t k = 0; k < names.size(); ++k) {
            const int piece = kit.pieceIndex(names[k]);
            const int blur = kit.pieceIndex(blurs[k]);
            if (piece < 0 || blur < 0) {
                continue;
            }
            const KitPiece& kp = kit.pieces()[static_cast<size_t>(piece)];
            Wheel w;
            w.pivot = (kp.boundsMin + kp.boundsMax) * 0.5f;
            w.radius = std::max((kp.boundsMax.z - kp.boundsMin.z) * 0.5f, 0.1f);
            w.front = k < 2;
            w.list = listFor(piece);
            w.blurList = listFor(blur);
            wheels.push_back(w);
        }
        m_models.push_back(std::move(wheels));
    }
    m_lists.resize(m_pieces.size());
}

void VehicleWheels::beginFrame() {
    for (auto& list : m_lists) {
        list.clear();
    }
    ++m_frame;
    if (m_frame % 600 == 0) { // verschwundene Fahrzeuge vergessen
        std::erase_if(m_states, [&](const auto& s) { return m_frame - s.second.frame > 600; });
    }
}

void VehicleWheels::add(uint32_t id, int model, const glm::mat4& car, float steer, int palette, float showRoll) {
    if (model < 0 || model >= static_cast<int>(m_models.size())) {
        return;
    }
    const std::vector<Wheel>& wheels = m_models[static_cast<size_t>(model)];
    if (wheels.empty()) {
        return;
    }
    State show;
    State& st = id != 0 ? m_states[id] : show;
    if (st.model != model) {
        st = {};
        st.model = model;
        st.wheels.resize(wheels.size());
    }
    const bool follow = id != 0 && st.frame + 1 == m_frame; // letztes Bild auch gezeichnet: Weg messen
    st.frame = m_frame;
    float fastest = 0.0f;
    for (size_t k = 0; k < wheels.size(); ++k) {
        const Wheel& w = wheels[k];
        WheelState& ws = st.wheels[k];
        // vorne = +Z, rechts = -X: Einschlag nach rechts ist eine negative Drehung um Y
        const float turn = w.front ? -steer : 0.0f;
        const glm::vec3 heading = glm::normalize(glm::vec3(car * glm::vec4(std::sin(turn), 0.0f, std::cos(turn), 0.0f)));
        const glm::vec3 at = glm::vec3(car * glm::vec4(w.pivot, 1.0f));
        if (follow) {
            const glm::vec3 d = at - ws.at;
            const float len = glm::length(d);
            if (len < kJump) {
                const float along = glm::dot(d, heading);
                const float roll = along / w.radius;
                ws.angle = std::fmod(ws.angle + roll, 6.2831853f);
                fastest = std::max(fastest, std::abs(roll));
                m_check.rolled += std::abs(static_cast<double>(along));
                m_check.moved += len;
                const float side = std::sqrt(std::max(len * len - along * along, 0.0f));
                m_check.sideways += side;
                m_check.worst = std::max(m_check.worst, side);
            } else {
                ++m_check.jumps;
            }
        }
        ws.at = at;
    }
    st.perFrame += (fastest - st.perFrame) * 0.2f; // einzelne lange Bilder schalten nicht um
    st.blurred = st.perFrame > (st.blurred ? kBlurOff : kBlurOn);
    if (id == 0) {
        st.blurred = showRoll > 100.0f;
    }
    ++m_check.shown;
    m_check.blurred += st.blurred ? 1 : 0;
    for (size_t k = 0; k < wheels.size(); ++k) {
        const Wheel& w = wheels[k];
        glm::mat4 m = glm::translate(car, w.pivot);
        if (w.front && steer != 0.0f) {
            m = glm::rotate(m, -steer, glm::vec3(0.0f, 1.0f, 0.0f));
        }
        m = glm::rotate(m, id != 0 ? st.wheels[k].angle : showRoll, glm::vec3(1.0f, 0.0f, 0.0f));
        m_lists[static_cast<size_t>(st.blurred ? w.blurList : w.list)].push_back(
            {glm::translate(m, -w.pivot), glm::vec4(static_cast<float>(palette), 0.0f, 0.0f, 0.0f)});
    }
}

void VehicleWheels::report(float dt) {
    m_check.time += dt;
    if (m_check.time < 10.0f) {
        return;
    }
    std::fprintf(stderr, "[Raeder] gerollt %.1f m, gefahren %.1f m (%.2f %%), seitlich %.1f m, groesster Schritt seitlich %.3f m, versetzt %d, verwischt %.0f %%\n",
                 m_check.rolled, m_check.moved, m_check.moved > 0.0 ? 100.0 * m_check.rolled / m_check.moved : 100.0, m_check.sideways,
                 m_check.worst, m_check.jumps, 100.0 * m_check.blurred / std::max(m_check.shown, 1));
    m_check = {};
}

} // namespace tt
