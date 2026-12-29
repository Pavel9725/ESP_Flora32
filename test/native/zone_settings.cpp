// c++ -std=c++17 -Iinclude -Ilib/Settings test/native/zone_settings.cpp -o zones && ./zones
#include "WateringPlan.h"
#include "ZoneCommand.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

using Action = WateringPlan::Action;
using Reason = WateringPlan::Reason;
using Phase = WateringPlan::Phase;

int main() {
    ZoneSettings s;
    CHECK(validate(s));
    CHECK(parseZoneSettings("moistureStart=75 moistureEnd=85 maxWateringMs=1500 "
                            "cooldownMs=5000 maxFailedAttempts=2 minMoistureGain=5 "
                            "maxCycleWateringMs=4000 enabled=1", s));
    CHECK(s.moistureStart == 75 && s.moistureEnd == 85 && s.enabled);
    CHECK(s.maxWateringMs == 1500 && s.cooldownMs == 5000 && s.maxCycleWateringMs == 4000);
    CHECK(s.maxFailedAttempts == 2 && s.minMoistureGain == 5);
    const char* invalid[] = {
        "", "enabled=2", "enabled=-1", "moistureStart=0", "moistureStart=85",
        "moistureEnd=101", "moistureEnd=350", "maxWateringMs=0", "cooldownMs=0",
        "maxWateringMs=300001 maxCycleWateringMs=600000",
        "maxCycleWateringMs=1499", "maxFailedAttempts=256", "maxFailedAttempts=0",
        "minMoistureGain=0", "minMoistureGain=101", "cooldownMs=4294967297",
        "enabled=0 missing=5", "moistureStart=12x", "moistureStart=10 moistureEnd=9"
    };
    for (const char* cmd : invalid) CHECK(!parseZoneSettings(cmd, s));
    CHECK(s.enabled && s.moistureStart == 75 && s.moistureEnd == 85);

    WateringPlan plan;
    plan.pumpPermit(true);
    plan.waterPermit(UINT64_MAX);
    for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) CHECK(plan.configure(i, ZoneSettings{true}));
    CHECK(!plan.configure(Config::ZONES_COUNT, s));
    CHECK(!plan.settings(Config::ZONES_COUNT).enabled);
    CHECK(plan.configure(1, s));
    CHECK(plan.settings(0).moistureStart == 40);
    CHECK(plan.settings(1).moistureStart == 75);
    auto bad = s;
    bad.moistureEnd = 75;
    CHECK(!plan.configure(1, bad) && plan.settings(1).moistureEnd == 85);

    const uint64_t t = (1ULL << 32) - 600;
    SoilData soil[Config::ZONES_COUNT]{};
    soil[0] = soil[1] = {40, SoilStatus::Valid, t};
    auto change = plan.step(t, soil, 0);
    CHECK(change.action == Action::Open && change.zone == 1);
    CHECK(plan.step(t + 300, soil, 0).action == Action::Start);
    CHECK(plan.configure(0, ZoneSettings{false}));
    CHECK(plan.step(t + 400, soil, 0).action == Action::Idle);
    CHECK(plan.waitMs(t + 1000, soil) == 800);
    soil[1].percent = 84;
    CHECK(plan.step(t + 1200, soil, 0).action == Action::Idle);
    soil[1].percent = 85;
    change = plan.step(t + 1500, soil, 0);
    CHECK(change.reason == Reason::Wet && change.cooldownMs == 5000);
    CHECK(plan.step(t + 2000, soil, 0).action == Action::Close);
    CHECK(plan.phase(1, t + 6499) == Phase::Soaking);
    CHECK(plan.phase(1, t + 6500) == Phase::Ready);
    CHECK(plan.phase(0, t + 6500) == Phase::Disabled);

    soil[0] = soil[1] = {10, SoilStatus::Valid, t + 6500};
    CHECK(plan.step(t + 6500, soil, 0).zone == 1);
    CHECK(plan.configure(1, ZoneSettings{false}));
    CHECK(plan.step(t + 6800, soil, 0).reason == Reason::Disabled);
    CHECK(plan.step(t + 8800, soil, 0).action == Action::Idle);
    CHECK(plan.configure(1, s));
    CHECK(plan.step(t + 8900, soil, 0).zone == 1);
    CHECK(plan.step(t + 9200, soil, 0).action == Action::Start);
    CHECK(plan.configure(1, ZoneSettings{false}) && plan.configure(1, s));
    change = plan.step(t + 9300, soil, 0);
    CHECK(change.action == Action::Stop && change.reason == Reason::Disabled);
    CHECK(change.duration == 100 && plan.phase(1, t + 9300) == Phase::Soaking);

    // Прирост оцениваем один раз и только по новому замеру после паузы.
    WateringPlan dry;
    dry.pumpPermit(true);
    dry.waterPermit(UINT64_MAX);
    for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) CHECK(dry.configure(i, ZoneSettings{true}));
    CHECK(dry.configure(0, s));
    soil[1] = {};
    uint64_t now = t;
    for (int attempt = 0; attempt < 2; ++attempt) {
        soil[0] = {15, SoilStatus::Valid, now};
        CHECK(dry.step(now, soil, 0).action == Action::Open);
        CHECK(dry.step(now + 300, soil, 0).action == Action::Start);
        CHECK(dry.step(now + 1800, soil, 0).reason == Reason::Timeout);
        CHECK(dry.step(now + 2300, soil, 0).action == Action::Close);
        now += 6800;
        soil[0] = {60, SoilStatus::Valid, now - 1};
        CHECK(dry.step(now, soil, 0).action == Action::Idle);
    }
    soil[0] = {14, SoilStatus::Valid, now};
    change = dry.step(now, soil, 0);
    CHECK(change.action == Action::Block && change.reason == Reason::NoGain);
    CHECK(dry.phase(0, now) == Phase::Blocked);
    CHECK(dry.configure(0, s) && dry.fault(0) == Reason::NoGain);
    soil[1] = {20, SoilStatus::Valid, now};
    CHECK(dry.step(now, soil, 0).zone == 1);
    CHECK(!dry.clearFault(1) && dry.clearFault(0));
    CHECK(dry.fault(0) == Reason::Normal);

    // Ровно +5 п.п. сбрасывает серию неудач, но не суммарное время насоса.
    WateringPlan budget;
    budget.pumpPermit(true);
    budget.waterPermit(UINT64_MAX);
    for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) CHECK(budget.configure(i, ZoneSettings{true}));
    CHECK(budget.configure(0, s));
    soil[1] = {};
    const uint8_t moisture[] = {15, 16, 21};
    now = t;
    for (int attempt = 0; attempt < 3; ++attempt) {
        soil[0] = {moisture[attempt], SoilStatus::Valid, now};
        CHECK(budget.step(now, soil, 0).action == Action::Open);
        CHECK(budget.step(now + 300, soil, 0).action == Action::Start);
        const uint32_t duration = attempt == 2 ? 1000 : 1500;
        CHECK(budget.waitMs(now + 1000, soil) == duration - 700);
        change = budget.step(now + 300 + duration, soil, 0);
        CHECK(change.duration == duration);
        CHECK(change.reason == (attempt == 2 ? Reason::CycleLimit : Reason::Timeout));
        CHECK(budget.step(now + 800 + duration, soil, 0).action == Action::Close);
        now += 300 + duration + s.cooldownMs;
    }
    soil[0] = {21, SoilStatus::Valid, now};
    change = budget.step(now, soil, 0);
    CHECK(change.action == Action::Block && change.reason == Reason::CycleLimit);
    CHECK(change.duration == 4000);

    // Проверка первой зоны не должна ждать окончания полива второй или прерывать его.
    WateringPlan parallelCheck;
    parallelCheck.pumpPermit(true);
    parallelCheck.waterPermit(UINT64_MAX);
    for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) CHECK(parallelCheck.configure(i, ZoneSettings{true}));
    s.maxFailedAttempts = 1;
    CHECK(parallelCheck.configure(0, s));
    soil[0] = soil[1] = {30, SoilStatus::Valid, t};
    CHECK(parallelCheck.step(t, soil, 0).zone == 0);
    CHECK(parallelCheck.step(t + 300, soil, 0).action == Action::Start);
    CHECK(parallelCheck.step(t + 1800, soil, 0).reason == Reason::Timeout);
    CHECK(parallelCheck.step(t + 2300, soil, 0).action == Action::Close);
    soil[1].sampledAt = t + 6000;
    CHECK(parallelCheck.step(t + 6500, soil, 0).zone == 1);
    CHECK(parallelCheck.step(t + 6800, soil, 0).action == Action::Start);
    soil[0] = {30, SoilStatus::Valid, t + 6800};
    soil[1].sampledAt = t + 6000;
    change = parallelCheck.step(t + 6800, soil, 0);
    CHECK(change.action == Action::Block && change.zone == 0 && change.reason == Reason::NoGain);
    CHECK(parallelCheck.phase(1, t + 6800) == Phase::Watering);
    soil[1].status = SoilStatus::Fault;
    CHECK(parallelCheck.step(t + 6801, soil, 2).reason == Reason::Sensor);

    // Изменение нижнего порога не отменяет начатый цикл.
    WateringPlan live;
    live.pumpPermit(true);
    live.waterPermit(UINT64_MAX);
    soil[0] = {50, SoilStatus::Valid, t};
    CHECK(live.configure(0, s));
    CHECK(live.step(t, soil, 0).action == Action::Open);
    CHECK(live.configure(0, ZoneSettings{true}));
    CHECK(live.step(t + 300, soil, 0).action == Action::Start);
    CHECK(live.configure(0, s));
    CHECK(live.waitMs(t + 1700, soil) == 100);
    CHECK(live.step(t + 1800, soil, 0).reason == Reason::Timeout);
    CHECK(live.step(t + 2300, soil, 0).action == Action::Close);
    soil[0] = {75, SoilStatus::Valid, t + 6800};
    CHECK(live.step(t + 6800, soil, 0).action == Action::Open);
    CHECK(live.fault(0) == Reason::Normal);
    return 0;
}
