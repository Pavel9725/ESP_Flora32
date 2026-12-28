// Run on a host: c++ -std=c++17 -Iinclude test/native/watering.cpp -o watering && ./watering
#include "WateringPlan.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main() {
    using Phase = WateringPlan::Phase;
    using Action = WateringPlan::Action;
    using Reason = WateringPlan::Reason;
    SoilData soil[Config::ZONES_COUNT]{};
    WateringPlan p;
    const uint64_t t = (1ULL << 32) - 100;
    CHECK(p.step(t, soil, 0).action == Action::Idle);
    soil[0] = {20, SoilStatus::Valid, t - 15000};
    CHECK(p.step(t, soil, 0).action == Action::Idle);
    soil[0].sampledAt = t;
    CHECK(p.step(t, soil, 0).action == Action::Open);
    CHECK(p.phase(0, t) == Phase::Opening);
    CHECK(p.waitMs(t, soil) == 300);
    CHECK(p.step(t + 299, soil, 0).action == Action::Idle);
    CHECK(p.step(t + 300, soil, 0).action == Action::Start);
    CHECK(p.phase(0, t + 300) == Phase::Watering);
    soil[0].sampledAt += 5000;
    CHECK(p.step(t + 15000, soil, 0).action == Action::Idle);
    CHECK(p.waitMs(t + 19999, soil) == 1);
    auto end = p.step(t + 20000, soil, 0);
    CHECK(end.action == Action::Stop && end.reason == Reason::Stale && end.duration == 19700);

    WateringPlan queue;
    uint64_t now = t;
    for (unsigned i = 0; i < Config::ZONES_COUNT; ++i) {
        for (auto& zone : soil) zone = {0, SoilStatus::Valid, now};
        const auto open = queue.step(now, soil, 0);
        CHECK(open.action == Action::Open && open.zone == i);
        CHECK(queue.step(now + 300, soil, 0).action == Action::Start);
        soil[i] = {70, SoilStatus::Valid, now + 1000};
        end = queue.step(now + 1000, soil, 0);
        CHECK(end.reason == Reason::Wet && end.duration == 700);
        CHECK(queue.step(now + 2999, soil, 0).action == Action::Idle);
        now += 3000;
    }
    for (auto& zone : soil) zone = {0, SoilStatus::Valid, t + 600999};
    CHECK(queue.phase(0, t + 600999) == Phase::Soaking);
    CHECK(queue.phase(0, t + 601000) == Phase::Ready);
    CHECK(queue.phase(1, t + 601000) == Phase::Soaking);
    CHECK(queue.step(t + 600999, soil, 0).action == Action::Idle);
    CHECK(queue.step(t + 601000, soil, 0).zone == 0);
    end = queue.step(t + 601100, soil, 1);
    CHECK(end.action == Action::Stop && end.reason == Reason::Calibration && end.duration == 0);

    WateringPlan limit;
    now = t + 700000;
    for (auto& zone : soil) zone = {10, SoilStatus::Calibrating, now};
    soil[1] = {39, SoilStatus::Valid, now};
    CHECK(limit.step(now, soil, 0).zone == 1);
    CHECK(limit.step(now + 300, soil, 0).action == Action::Start);
    for (unsigned dt = 5000; dt <= 120000; dt += 5000) {
        soil[1].sampledAt = now + dt;
        CHECK(limit.step(now + dt, soil, 0).action == Action::Idle);
    }
    end = limit.step(now + 120300, soil, 0);
    CHECK(end.reason == Reason::Timeout && end.duration == 120000);

    WateringPlan fault;
    CHECK(fault.step(now + 120300, soil, 0).zone == 1);
    soil[1].status = SoilStatus::Fault;
    end = fault.step(now + 120600, soil, 2);
    CHECK(end.reason == Reason::Sensor && end.duration == 0);
    CHECK(fault.phase(1, now + 120600) == Phase::Ready);
    return 0;
}
