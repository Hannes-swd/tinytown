#pragma once

#include "game/Traffic.h"

#include <atomic>
#include <vector>

namespace tt::debug {

extern std::atomic<unsigned> g_watchBeat;
void startWatchdog();
int reportOverlaps(const tt::Traffic& traffic, const std::vector<tt::VehicleView>& views, float now);

} // namespace tt::debug
