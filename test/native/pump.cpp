#include <initializer_list>
#include "PumpCommand.h"
#include "WateringPlan.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main() {
    using F = PumpFault;
    using P = WateringPlan;
    using A = P::Action;
    PumpSettings s;
    CHECK(!s.valid());
    CHECK(!parsePumpConfig("50 40 90 5 100 60 40", s));
    CHECK(!parsePumpConfig("10 40 90 10 100 60 40", s));
    CHECK(!parsePumpConfig("10 40 90 5 100 60 40 59 3", s));
    CHECK(!parsePumpConfig("10 40 90 5 100 60 40 60 4", s));
    CHECK(!parsePumpConfig("10 40 4294967296 5 100 60 40", s));
    CHECK(parsePumpConfig("10 40 90 5 100 60 40", s));
    const uint64_t t = (1ULL << 32) - 250;
    PumpGuard g;
    CHECK(!g.output(true, t) && g.status(t).fault == F::Unconfigured);
    g.configure(s);
    CHECK(!g.output(true, t));
    g.observe(true, 5, t);
    CHECK(!g.status(t + Config::CURRENT_IDLE_AGE_MS).allowed);
    CHECK(g.output(true, t));
    g.observe(true, 89, t + 20);
    CHECK(g.status(t + 20).allowed);
    g.observe(true, 90, t + 40);
    CHECK(g.status(t + 40).locked && g.status(t + 40).fault == F::Critical);
    CHECK(!g.reset(t + 40));
    g.output(false, t + 41);
    CHECK(!g.reset(t + 41));
    g.configure(s);
    g.observe(true, 0, t + 50);
    CHECK(!g.status(t + 50).allowed && g.reset(t + 50));
    g.observe(true, 6, t + 60);
    CHECK(g.status(t + 60).fault == F::OffCurrent && !g.reset(t + 60));
    g.observe(true, 0, t + 61000);
    CHECK(!g.output(true, t + 61000));
    CHECK(g.reset(t + 61000) && g.output(true, t + 61000));
    g.observe(false, 0, t + 61020);
    CHECK(g.status(t + 61020).fault == F::Meter && !g.status(t + 61020).allowed);
    g.observe(true, 20, t + 61040);
    CHECK(!g.status(t + 61040).allowed);
    g.output(false, t + 61040);
    CHECK(!g.status(t + 61040).allowed);
    g.observe(true, 0, t + 61050);
    CHECK(g.output(true, t + 61050));
    CHECK(!g.status(t + 61150).allowed);
    g.observe(true, 20, t + 61160);
    CHECK(!g.status(t + 61160).allowed);

    // Исходная попытка и ровно три повтора, на разных грядках.
    for (unsigned kind = 0; kind < 3; ++kind) {
        PumpGuard guard;
        guard.configure(s);
        P plan;
        plan.waterPermit(UINT64_MAX);
        SoilData soil[Config::MAX_ZONES]{};
        for (uint8_t i = 0; i < 4; ++i) CHECK(plan.configure(i, ZoneSettings{true}));
        uint64_t now = t;
        for (uint8_t i = 0; i < 4; ++i) {
            guard.observe(true, 0, now);
            plan.pumpPermit(guard.status(now).allowed);
            for (auto& item : soil) item = {15, SoilStatus::Valid, now};
            auto open = plan.step(now, soil, 0);
            CHECK(open.action == A::Open && open.zone == i);
            now += 300;
            CHECK(plan.step(now, soil, 0).action == A::Start && guard.output(true, now));
            CHECK(guard.status(now).retries == i);
            const unsigned limit = kind == 2 ? 140 : 160;
            for (unsigned dt = 20; dt <= limit; dt += 20) {
                guard.observe(true, kind == 0 ? 0 : kind == 1 ? 8 : 45, now + dt);
                CHECK(guard.status(now + dt).allowed == (dt < limit));
            }
            now += limit;
            const auto alarm = guard.status(now);
            CHECK(alarm.fault == (kind == 0 ? F::NoCurrent : kind == 1 ? F::Underload : F::Overload));
            plan.pumpPermit(alarm.allowed);
            const auto end = plan.step(now, soil, 0);
            CHECK(end.reason == P::Reason::Pump && end.duration == limit && !end.deferClose);
            CHECK(plan.phase(i, now + 60000) == P::Phase::Soaking);
            CHECK(plan.fault(i) == P::Reason::Normal);
            guard.output(false, now);
            guard.observe(true, 0, now + 59999);
            CHECK(!guard.output(true, now + 59999));
            now += 60000;
        }
        CHECK(guard.status(now).locked && !guard.output(true, now));
        CHECK(guard.reset(now));
    }

    PumpGuard recovery;
    recovery.configure(s);
    recovery.observe(true, 0, 0);
    CHECK(recovery.output(true, 0));
    for (unsigned dt = 20; dt <= 160; dt += 20) recovery.observe(true, 0, dt);
    CHECK(!recovery.status(160).allowed);
    recovery.output(false, 160);
    const auto restart = 60160;
    recovery.observe(true, 0, restart);
    CHECK(recovery.output(true, restart));
    for (unsigned dt = 20; dt <= 32020; dt += 20) {
        recovery.observe(true, dt == 2000 ? 8 : 20, restart + dt);
        CHECK(recovery.status(restart + dt).retries == (dt < 32020 ? 1U : 0U));
    }
    CHECK(recovery.status(restart + 32020).fault == F::None);
    recovery.output(false, restart + 32021);
    CHECK(recovery.waitingOffSample(restart + 32022));
    CHECK(!recovery.status(restart + 32022).allowed);
    recovery.observe(true, 0, restart + 32023);
    CHECK(!recovery.waitingOffSample(restart + 32023) && recovery.status(restart + 32023).allowed);

    for (auto cmd : {P::Command::WaterFor, P::Command::ServiceOpen}) {
        P q;
        SoilData sample[Config::MAX_ZONES]{};
        sample[0] = {10, SoilStatus::Valid, 0};
        CHECK(q.configure(0, ZoneSettings{true}));
        q.waterPermit(60000);
        CHECK(q.command({cmd, 0, 10, 1}, 0, sample) == P::Reply::Locked);
        q.pumpPermit(true);
        CHECK(q.command({cmd, 0, 10, 1}, 0, sample) == P::Reply::Ok);
        CHECK(q.step(0, sample, 0).action == A::Open);
        if (cmd == P::Command::ServiceOpen)
            CHECK(q.command({P::Command::ServicePumpOn, 0, 10, 2}, 300, sample) == P::Reply::Ok);
        CHECK(q.step(300, sample, 0).action == A::Start);
        q.pumpPermit(false);
        q.pumpPermit(true);
        CHECK(q.step(350, sample, 0).reason == P::Reason::Pump);
        CHECK(q.outputsIdle() && !q.pendingStart() && !q.servicing());
    }
    return 0;
}
