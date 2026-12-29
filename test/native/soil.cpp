#include "SoilSampling.h"
#include "WateringPlan.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main() {
    using namespace SoilSampling;
    using Result = Session::Result;
    int samples[] = {4095, 0, 1050, 1050, 1000, 1000, 1000, 0, 4095, 950, 950};
    CHECK(median(samples) == 1000);
    CHECK(percent(3200, 3100, 1300) == 0);
    CHECK(percent(2200, 3100, 1300) == 50);
    CHECK(percent(1100, 3100, 1300) == 100);
    Health a, b;
    CHECK(a.observe(200) && a.observe(4000));
    CHECK(!a.observe(199) && b.observe(2500));
    CHECK(!a.observe(200) && !a.observe(4000));
    CHECK(!a.observe(4001));
    CHECK(!a.observe(200) && !a.observe(3000) && a.observe(4000));

    const uint64_t t = (1ULL << 32) - 100;
    uint64_t sampleTime = t;
    Session s;
    CHECK(!s.collect(true) && s.begin(0, t) && !s.begin(1, t));
    CHECK(!s.expired(t + 599999) && s.expired(t + 600000));
    CHECK(!s.collect(true) && s.collect(false));
    CHECK(s.observe(3000, sampleTime) == Result::Progress);
    CHECK(s.observe(3000, sampleTime += 2000) == Result::Gap);
    CHECK(s.collect(false));
    CHECK(s.observe(199, sampleTime += 1000) == Result::Range);
    CHECK(s.collect(false) && s.observe(3000, sampleTime += 1000) == Result::Progress);
    CHECK(s.observe(3041, sampleTime += 1000) == Result::Unstable && s.dry == -1);
    CHECK(s.collect(false));
    for (int i = 0; i < 9; ++i) CHECK(s.observe(3000, sampleTime += 1000) == Result::Progress);
    CHECK(s.observe(3040, sampleTime += 1000) == Result::DryReady && s.dry == 3004);
    CHECK(s.collect(true) && !s.collect(true));
    for (int i = 0; i < 9; ++i) CHECK(s.observe(2605, sampleTime += 1000) == Result::Progress);
    CHECK(s.observe(2605, sampleTime += 1000) == Result::Span && s.wet == -1);
    CHECK(s.collect(true));
    for (int i = 0; i < 9; ++i) CHECK(s.observe(2604, sampleTime += 1000) == Result::Progress);
    CHECK(s.observe(2604, sampleTime += 1000) == Result::PairReady && s.dry - s.wet == 400);

    SoilData soil[Config::MAX_ZONES]{};
    soil[0] = {10, SoilStatus::Valid, t};
    CHECK(soil[0].at(t + 30000) == SoilStatus::Valid);
    CHECK(soil[0].at(t + 45000) == SoilStatus::Stale);
    CHECK(soil[0].at(t + 4999, true) == SoilStatus::Valid);
    CHECK(soil[0].at(t + 5000, true) == SoilStatus::Stale);
    WateringPlan p;
    p.pumpPermit(true);
    p.waterPermit(UINT64_MAX);
    using Action = WateringPlan::Action;
    ZoneSettings limits{true};
    limits.maxFailedAttempts = 1;
    limits.maxWateringMs = 1000;
    limits.cooldownMs = 5000;
    CHECK(p.configure(0, limits));
    CHECK(p.step(t, soil, 0).action == Action::Open);
    CHECK(p.step(t + 300, soil, 0).action == Action::Start);
    p.pauseForCalibration(true);
    CHECK(p.step(t + 400, soil, 0).reason == WateringPlan::Reason::Calibration);
    CHECK(p.outputsIdle());
    soil[0].sampledAt = t + 6000;
    CHECK(p.step(t + 6000, soil, 0).action == Action::Idle);
    p.pauseForCalibration(false);
    CHECK(p.step(t + 6000, soil, 0).action == Action::Open);
    CHECK(p.step(t + 6300, soil, 0).action == Action::Start);
    CHECK(p.step(t + 7300, soil, 0).reason == WateringPlan::Reason::Timeout);
    CHECK(p.step(t + 7800, soil, 0).action == Action::Close);
    p.scaleChanged(0);
    soil[0].sampledAt = t + 12300;
    CHECK(p.step(t + 12300, soil, 0).action == Action::Open);
    return 0;
}
