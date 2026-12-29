#include "WateringPlan.h"
#include "ZoneCommand.h"
#define CHECK(c) do { if (!(c)) return __LINE__; } while (0)

int main() {
    using A = WateringPlan::Action;
    using R = WateringPlan::Reason;
    SoilData soil[Config::MAX_ZONES]{};
    ZoneSettings s{true};
    CHECK(parseZoneSettings("algorithm=PULSE pulseMs=30000 maxWateringMs=30000 maxCycleWateringMs=75000", s));
    CHECK(!parseZoneSettings("pulseMs=30001", s));
    CHECK(!parseZoneSettings("algorithm=PULSES", s));
    CHECK(!parseZoneSettings("pulseMs=0", s));
    CHECK(s.algorithm == Algorithm::Pulse && s.deliveryLimit() == 30000);
    WateringPlan p;
    p.pumpPermit(true);
    p.waterPermit(UINT64_MAX);
    CHECK(p.configure(0, s));
    uint64_t now = (1ULL << 32) - 10;
    soil[0] = {40, SoilStatus::Valid, now};
    CHECK(p.step(now, soil, 0).action == A::Idle);
    for (unsigned n = 0; n < 3; ++n) {
        soil[0] = {static_cast<uint8_t>(39 + 13 * n), SoilStatus::Valid, now};
        CHECK(p.step(now, soil, 0).action == A::Open);
        now += 300;
        CHECK(p.step(now, soil, 0).action == A::Start);
        const unsigned duration = n == 2 ? 15000 : 30000;
        soil[0].sampledAt = now + duration - 1;
        CHECK(p.waitMs(now + duration - 1, soil) == 1);
        now += duration;
        const auto end = p.step(now, soil, 0);
        CHECK(end.action == A::Stop && end.duration == duration && end.deferClose);
        CHECK(p.fault(0) == R::Normal);
        CHECK(p.step(now + 500, soil, 0).action == A::Close);
        now += s.cooldownMs;
    }
    soil[0] = {66, SoilStatus::Valid, now};
    CHECK(p.step(now, soil, 0).reason == R::CycleLimit);
    CHECK(p.clearFault(0));
    CHECK(p.step(now, soil, 0).action == A::Idle);
    CHECK(parseZoneSettings("algorithm=CONTINUOUS maxWateringMs=120000 maxCycleWateringMs=600000", s));
    for (int mode = 0; mode < 5; ++mode) {
        WateringPlan live;
        live.pumpPermit(true);
        live.waterPermit(UINT64_MAX);
        CHECK(live.configure(0, s));
        soil[0] = {39, SoilStatus::Valid, 0};
        CHECK(live.step(0, soil, 0).action == A::Open);
        CHECK(live.step(300, soil, 0).action == A::Start);
        soil[0] = {52, SoilStatus::Valid, 80300};
        auto next = s;
        if (mode == 0) next.maxWateringMs = 180000;
        if (mode == 1) next.maxWateringMs = 60000;
        if (mode == 2) next.algorithm = Algorithm::Pulse;
        if (mode == 3) next.moistureEnd = 52;
        if (mode == 4) { next.enabled = false; next.cooldownMs = 1800000; }
        live.beginWrite(0, next);
        auto change = live.step(80300, soil, 0);
        CHECK(live.configure(0, next));
        if (mode == 0) {
            CHECK(change.action == A::Idle);
            soil[0].sampledAt = 180299;
            CHECK(live.step(180299, soil, 0).action == A::Idle);
            CHECK(live.step(180300, soil, 0).duration == 180000);
            continue;
        }
        CHECK(change.action == A::Stop && change.duration == 80000);
        if (mode == 3) CHECK(change.reason == R::Wet && !live.demand(0));
        if (mode == 4) {
            CHECK(change.cooldownMs == 1800000);
            next.enabled = true;
            CHECK(live.configure(0, next));
            CHECK(live.phase(0, 680300) == WateringPlan::Phase::Soaking);
        }
        if (mode == 2) {
            CHECK(live.step(80800, soil, 0).action == A::Close);
            next.cooldownMs = 300000;
            CHECK(live.configure(0, next));
            CHECK(live.phase(0, 280300) == WateringPlan::Phase::Soaking);
            next.cooldownMs = 150000;
            CHECK(live.configure(0, next));
            CHECK(live.step(280300, soil, 0).action == A::Idle);
            soil[0].sampledAt = 280300;
            CHECK(live.step(280300, soil, 0).action == A::Open);
        }
    }
    WateringPlan oscillation;
    oscillation.pumpPermit(true);
    oscillation.waterPermit(UINT64_MAX);
    s.maxWateringMs = 1000;
    s.cooldownMs = 6000;
    CHECK(oscillation.configure(0, s));
    now = 0;
    for (unsigned n = 0; n < 3; ++n) {
        soil[0] = {static_cast<uint8_t>(39 + n % 2), SoilStatus::Valid, now};
        CHECK(oscillation.step(now, soil, 0).action == A::Open);
        CHECK(oscillation.step(now + 300, soil, 0).action == A::Start);
        CHECK(oscillation.step(now + 1300, soil, 0).reason == R::Timeout);
        CHECK(oscillation.step(now + 1800, soil, 0).action == A::Close);
        now += 7300;
    }
    soil[0] = {40, SoilStatus::Valid, now};
    CHECK(oscillation.step(now, soil, 0).reason == R::NoGain);

    WateringPlan target;
    target.pumpPermit(true);
    target.waterPermit(UINT64_MAX);
    CHECK(target.configure(0, s));
    soil[0] = {39, SoilStatus::Valid, 0};
    CHECK(target.step(0, soil, 0).action == A::Open);
    WateringPlan::Timing timing;
    timing.openMs = 600;
    target.setTiming(timing);
    CHECK(target.step(300, soil, 0).action == A::Idle);
    CHECK(target.step(600, soil, 0).action == A::Start);
    CHECK(target.step(1600, soil, 0).action == A::Stop);
    CHECK(target.step(2100, soil, 0).action == A::Close);
    soil[0] = {52, SoilStatus::Valid, 7600};
    CHECK(target.step(7600, soil, 0).action == A::Open);
    CHECK(target.step(8200, soil, 0).action == A::Start);
    soil[0] = {70, SoilStatus::Valid, 8400};
    CHECK(target.step(8400, soil, 0).reason == R::Wet);
    CHECK(!target.demand(0));
    CHECK(target.step(8900, soil, 0).action == A::Close);
    soil[0] = {52, SoilStatus::Valid, 14400};
    CHECK(target.step(14400, soil, 0).action == A::Idle);
    return 0;
}
