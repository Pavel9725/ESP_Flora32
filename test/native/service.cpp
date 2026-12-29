#include "WaterCommand.h"
#define CHECK(c) do { if (!(c)) return __LINE__; } while (0)

int main() {
    using P = WateringPlan;
    using C = P::Command;
    using A = P::Action;
    using R = P::Reply;
    using Why = P::Reason;
    P::Request req{};
    CHECK(parseWaterCommand("SERVICE_OPEN 1 42 1", req));
    CHECK(req.zone == 0 && req.value == 42 && req.id == 1);
    CHECK(parseWaterCommand("SERVICE_KEEPALIVE 1 42 2", req));
    CHECK(parseWaterCommand("SERVICE_PUMP_ON 1 42 3", req));
    CHECK(parseWaterCommand("SERVICE_PUMP_OFF 1 42 4", req));
    CHECK(parseWaterCommand("SERVICE_CLOSE 1 42 5", req));
    CHECK(!parseWaterCommand("SERVICE_OPEN 1 42", req));
    CHECK(!parseWaterCommand("SERVICE_OPEN 1 0 1", req));
    CHECK(!parseWaterCommand("SERVICE_OPEN 1 42 4294967296", req));
    const uint64_t t = (1ULL << 32) - 100;
    P p;
    p.pumpPermit(true);
    p.waterPermit(UINT64_MAX);
    SoilData data[Config::MAX_ZONES]{};
    auto send = [&](C cmd, unsigned seq, unsigned ms) {
        return p.command({cmd, 0, 42, seq, 8}, t + ms, data);
    };
    auto step = [&](unsigned ms) {
        data[0].sampledAt = t + ms;
        return p.step(t + ms, data, 0);
    };
    data[0] = {25, SoilStatus::Valid, t};
    CHECK(send(C::ServiceOpen, 1, 0) == R::Rejected);
    CHECK(p.configure(0, ZoneSettings{true}));
    CHECK(send(C::ServicePumpOn, 1, 0) == R::Rejected);
    CHECK(send(C::ServiceOpen, 1, 0) == R::Ok);
    CHECK(p.serviceOperation() == 42 && !p.serviceValveOpen());
    CHECK(step(0).action == A::Open && p.serviceValveOpen());
    CHECK(send(C::ServiceOpen, 1, 50) == R::Duplicate);
    CHECK(send(C::ServicePumpOn, 2, 299) == R::Rejected);
    CHECK(step(300).action == A::Idle);
    CHECK(send(C::ServicePumpOn, 2, 300) == R::Duplicate);
    CHECK(send(C::ServicePumpOn, 3, 300) == R::Ok);
    CHECK(step(300).action == A::Start);
    CHECK(send(C::ServiceKeepalive, 4, 5000) == R::Ok);
    CHECK(send(C::ServiceKeepalive, 4, 10000) == R::Duplicate);
    CHECK(p.command({C::ServiceKeepalive, 0, 42, 5, 9}, t + 11000, data) == R::Rejected);
    CHECK(p.command({C::ServiceKeepalive, 1, 42, 5, 8}, t + 11000, data) == R::Rejected);
    CHECK(p.command({C::ServiceKeepalive, 0, 43, 5, 8}, t + 11000, data) == R::Rejected);
    CHECK(step(19999).action == A::Idle);
    CHECK(p.waitMs(t + 19999, data) == 1);
    CHECK(send(C::ServiceKeepalive, 5, 20000) == R::Rejected);
    auto end = step(20000);
    CHECK(end.action == A::Stop && !end.deferClose && end.reason == Why::LinkLost);
    CHECK(end.duration == 19700 && !p.servicing() && p.outputsIdle());
    CHECK(send(C::ServiceOpen, 1, 20001) == R::Duplicate);

    p = P{};
    p.pumpPermit(true);
    p.waterPermit(UINT64_MAX);
    ZoneSettings s{true};
    s.cooldownMs = 2000;
    CHECK(p.configure(0, s));
    data[0].sampledAt = t;
    CHECK(send(C::ServiceOpen, 1, 0) == R::Ok && step(0).action == A::Open);
    CHECK(send(C::ServicePumpOn, 2, 300) == R::Ok && step(300).action == A::Start);
    CHECK(send(C::ServicePumpOff, 3, 1000) == R::Ok);
    CHECK(step(1000).action == A::PumpOff && !p.outputsIdle() && !p.manualRunning());
    CHECK(send(C::ServicePumpOn, 4, 2000) == R::Rejected);
    CHECK(step(5000).action == A::Idle);
    CHECK(send(C::ServiceKeepalive, 5, 5000) == R::Ok);
    CHECK(send(C::ServicePumpOn, 6, 6000) == R::Ok && step(6000).action == A::Start);
    for (unsigned ms = 10000; ms < 120000; ms += 5000) {
        CHECK(send(C::ServiceKeepalive, ms, ms) == R::Ok);
        CHECK(step(ms).action == A::Idle);
    }
    CHECK(step(119999).action == A::Idle);
    CHECK(step(120000).reason == Why::ServiceLimit && p.outputsIdle());

    for (unsigned k = 0; k < 9; ++k) {
        p = P{};
        p.pumpPermit(true);
        p.waterPermit(UINT64_MAX);
        CHECK(p.configure(0, s));
        data[0] = {25, SoilStatus::Valid, t};
        CHECK(send(C::ServiceOpen, 1, 0) == R::Ok && step(0).action == A::Open);
        CHECK(send(C::ServicePumpOn, 2, 300) == R::Ok && step(300).action == A::Start);
        p.disconnect(9);
        CHECK(step(400).action == A::Idle);
        switch (k) {
            case 0: p.disconnect(8); break;
            case 1: CHECK(send(C::EmergencyStop, 3, 500) == R::Ok); break;
            case 2: CHECK(send(C::Off, 3, 500) == R::Ok); break;
            case 3: CHECK(send(C::Stop, 3, 500) == R::Ok); break;
            case 4: CHECK(send(C::ServiceClose, 3, 500) == R::Ok); break;
            case 5: p.pauseForCalibration(true); break;
            case 6: data[0].status = SoilStatus::Fault; break;
            case 7: CHECK(p.configure(0, ZoneSettings{})); break;
            case 8: data[0].percent = 70; break;
        }
        end = step(500);
        CHECK(end.action == A::Stop && !end.deferClose && end.duration == 200);
        CHECK(p.outputsIdle() && !p.servicing());
        CHECK(send(C::ServiceKeepalive, 4, 600) == R::Rejected);
    }
    p = P{};
    p.pumpPermit(true);
    p.waterPermit(UINT64_MAX);
    CHECK(p.configure(0, s));
    data[0] = {20, SoilStatus::Valid, t};
    CHECK(send(C::ServiceOpen, 1, 0) == R::Ok && step(0).action == A::Open);
    CHECK(p.step(t + 5000, data, 0).reason == Why::Sensor);
    CHECK(!p.serviceValveOpen() && !p.serviceOperation());
    p = P{};
    p.pumpPermit(true);
    p.waterPermit(UINT64_MAX);
    CHECK(p.configure(0, s));
    CHECK(send(C::Manual, 1, 0) == R::Ok);
    CHECK(send(C::ServiceOpen, 1, 0) == R::Ok);
    CHECK(send(C::Stop, 2, 0) == R::Ok);
    CHECK(step(1).action == A::Idle && p.outputsIdle() && !p.servicing());
    CHECK(send(C::ServiceOpen, 1, 2) == R::Duplicate);
    CHECK(send(C::Off, 2, 2) == R::Ok);
    CHECK(p.command({C::ServiceOpen, 0, 43, 1}, t + 3, data) == R::Locked);
    return 0;
}
