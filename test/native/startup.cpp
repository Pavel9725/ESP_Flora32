#include "ZoneIndicator.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main() {
    using namespace ZoneIndicator;
    using Phase = WateringPlan::Phase;
    static_assert(Config::validZoneCount(1) && Config::validZoneCount(8));
    static_assert(!Config::validZoneCount(0) && !Config::validZoneCount(257));
    static_assert(Config::LED_COUNT == 12 && Config::ZONE_LED_OFFSET == 4);
    WateringPlan plan;
    plan.pumpPermit(true);
    plan.waterPermit(UINT64_MAX);
    SoilData soil[Config::MAX_ZONES]{};
    for (uint8_t i = 0; i < Config::DEFAULT_ZONES; ++i) {
        soil[i] = {10, SoilStatus::Valid, 1};
        CHECK(!plan.settings(i).enabled);
        CHECK(plan.phase(i, 1) == Phase::Disabled);
    }
    CHECK(plan.step(1, soil, 0).action == WateringPlan::Action::Idle);
    CHECK(!plan.resize(0) && !plan.resize(257));
    CHECK(plan.configure(0, ZoneSettings{true}));
    CHECK(plan.resize(8));
    CHECK(plan.settings(0).enabled && !plan.settings(7).enabled);
    CHECK(plan.configure(7, ZoneSettings{true}));
    CHECK(plan.resize(4) && !plan.configure(7, ZoneSettings{true}));
    CHECK(plan.resize(8) && !plan.settings(7).enabled);
    CHECK(plan.settings(0).enabled);
    CHECK(plan.configure(0, ZoneSettings{}));
    CHECK(plan.configure(7, ZoneSettings{true}));
    soil[7] = {5, SoilStatus::Valid, 2};
    const auto change = plan.step(2, soil, 0);
    CHECK(change.action == WateringPlan::Action::Open && change.zone == 7);
    CHECK(!plan.resize(4));
    const SoilStatus states[] = {SoilStatus::Fault, SoilStatus::Uncalibrated,
        SoilStatus::Waiting, SoilStatus::Stale, SoilStatus::Valid};
    for (auto status : states)
        CHECK(select({0, status}, Phase::Disabled, true, 0) == Light::Off);
    CHECK(select({0, SoilStatus::Fault, 0, true}, Phase::Disabled, true, 0) == Light::Purple);
    CHECK(select({0, SoilStatus::Fault}, Phase::Ready, true, 0) == Light::Red);
    CHECK(select({100, SoilStatus::Valid}, Phase::Ready, false, 0) == Light::Green);
    CHECK(select({100, SoilStatus::Valid}, Phase::Ready, false, Config::SOIL_MAX_AGE_MS) == Light::BlinkRed);
}
