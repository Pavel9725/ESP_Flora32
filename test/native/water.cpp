#include <initializer_list>
#include "WaterConfigCommand.h"
#include "WateringPlan.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main() {
    using S = WaterStatus;
    WaterSettings cfg;
    WaterLevel level;
    CHECK(!cfg.valid() && !level.observe(300, 0, false).allowed());
    CHECK(parseWaterConfig("1200 200", cfg));
    CHECK(cfg.warning == 30 && cfg.stop == 10 && cfg.resume == 20);
    CHECK(!parseWaterConfig("200 1200", cfg));
    CHECK(!parseWaterConfig("200 200", cfg));
    CHECK(!parseWaterConfig("1200 200 30 20 20", cfg));
    CHECK(!parseWaterConfig("1200 200 30 10 100", cfg));
    CHECK(!parseWaterConfig("1200 200 30", cfg));
    CHECK(!parseWaterConfig("4294967297 200", cfg));
    CHECK(!parseWaterConfig("1200 200 30 10 20 x", cfg));
    CHECK(parseWaterConfig("1200 200 30 10 20", cfg));
    level.configure(cfg);
    const uint64_t t = (1ULL << 32) - 200;
    CHECK(level.snapshot(t, false).status == S::Waiting);
    CHECK(level.observe(1200, t, false).status == S::Low);
    CHECK(level.observe(1000, t + 1, false).status == S::Low);
    CHECK(level.observe(999, t + 2, false).status == S::Warning);
    CHECK(level.observe(900, t + 3, false).status == S::Warning);
    CHECK(level.observe(899, t + 4, false).status == S::Normal);
    CHECK(level.observe(200, t + 5, false).percent == 100);
    CHECK(level.observe(1099, t + 6, false).allowed());
    CHECK(!level.observe(1100, t + 7, false).allowed());
    CHECK(!level.observe(1050, t + 8, false).allowed());
    CHECK(level.observe(700, t + 9, false).percent == 50);
    CHECK(level.observe(0, t + 10, false).status == S::NoEcho);
    CHECK(!level.observe(1000, t + 11, false).allowed());
    CHECK(level.observe(199, t + 12, false).status == S::OutOfRange);
    CHECK(level.observe(1201, t + 13, false).status == S::OutOfRange);
    CHECK(level.observe(500, t + 14, false).allowed());
    CHECK(level.snapshot(t + 14 + Config::WATER_IDLE_MAX_AGE_MS, false).status == S::Stale);
    CHECK(level.expire(t + 14 + Config::WATER_ACTIVE_MAX_AGE_MS, true));
    CHECK(!level.snapshot(t + 3000, false).allowed());
    CHECK(!level.observe(1050, t + 3000, false).allowed());
    level.configure(cfg);
    CHECK(!level.snapshot(t + 3001, false).valid());

    using P = WateringPlan;
    using A = P::Action;
    using C = P::Command;
    SoilData soil[Config::MAX_ZONES]{};
    soil[0] = {10, SoilStatus::Valid, 0};
    P plan;
    plan.pumpPermit(true);
    ZoneSettings s{true};
    s.maxFailedAttempts = 1;
    CHECK(plan.configure(0, s));
    CHECK(plan.step(0, soil, 0).action == A::Idle);
    CHECK(plan.command({C::WaterFor, 0, 5}, 0, soil) == P::Reply::Locked);
    CHECK(plan.command({C::ServiceOpen, 0, 1, 1}, 0, soil) == P::Reply::Locked);
    plan.waterPermit(1000);
    CHECK(plan.step(0, soil, 0).action == A::Open);
    CHECK(plan.step(300, soil, 0).action == A::Start);
    CHECK(plan.waitMs(999, soil) == 1);
    auto end = plan.step(1000, soil, 0);
    CHECK(end.reason == P::Reason::Water && !end.deferClose && end.duration == 700);
    plan.waterPermit(620000);
    soil[0].sampledAt = 600999;
    CHECK(plan.step(600999, soil, 0).action == A::Idle);
    soil[0].sampledAt = 601000;
    CHECK(plan.step(601000, soil, 0).action == A::Open);
    plan.waterPermit(0);
    plan.waterPermit(620000);
    CHECK(plan.step(601300, soil, 0).reason == P::Reason::Water);
    CHECK(plan.outputsIdle());

    for (auto cmd : {C::WaterFor, C::ServiceOpen}) {
        P q;
        q.pumpPermit(true);
        q.waterPermit(15000);
        CHECK(q.configure(0, s));
        soil[0].sampledAt = 0;
        CHECK(q.command({cmd, 0, 10, 1}, 0, soil) == P::Reply::Ok);
        CHECK(q.step(0, soil, 0).action == A::Open);
        if (cmd == C::ServiceOpen)
            CHECK(q.command({C::ServicePumpOn, 0, 10, 2}, 300, soil) == P::Reply::Ok);
        CHECK(q.step(300, soil, 0).action == A::Start);
        q.waterPermit(0);
        CHECK(q.step(400, soil, 0).reason == P::Reason::Water);
        CHECK(q.outputsIdle() && !q.servicing() && !q.pendingStart());
    }
    return 0;
}
