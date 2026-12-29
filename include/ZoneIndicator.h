#pragma once
#include "WateringPlan.h"

namespace ZoneIndicator {
enum class Light { Off, Purple, FastRed, Red, BlinkRed, White, Blue, BlinkBlue, Yellow, Green };

inline Light select(const SoilData& soil, WateringPlan::Phase phase, bool dry, uint64_t now) {
    using Phase = WateringPlan::Phase;
    if (soil.editing || soil.status == SoilStatus::Calibrating) return Light::Purple;
    if (phase == Phase::Disabled) return Light::Off;
    if (phase == Phase::Blocked) return Light::FastRed;
    switch (soil.at(now, phase == Phase::Watering || phase == Phase::Opening)) {
        case SoilStatus::Stale: return Light::BlinkRed;
        case SoilStatus::Waiting: return Light::White;
        case SoilStatus::Valid: break;
        default: return Light::Red;
    }
    if (phase == Phase::Watering) return Light::Blue;
    if (phase == Phase::Soaking) return Light::BlinkBlue;
    return dry || phase == Phase::Opening ? Light::Yellow : Light::Green;
}
}
