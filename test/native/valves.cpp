#include "ValvePort.h"
#include "WateringPlan.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

struct FakeBus {
    uint8_t pins = 255;
    bool ack = true, readable = true, stuck = false;
    unsigned writes = 0;
    bool write(uint8_t mask) {
        ++writes;
        if (ack && !stuck) pins = mask;
        return ack;
    }
    bool read(uint8_t& value) {
        value = pins;
        return readable;
    }
};

int main() {
    FakeBus bus;
    ValvePort port;
    CHECK(!port.ready() && !port.open(bus, 0, 4) && !bus.writes);
    for (unsigned i = 0; i < 8; ++i) {
        CHECK(port.close(bus) && !bus.pins);
        CHECK(port.open(bus, i, 8) && bus.pins == (1U << i));
        CHECK(port.matches(i) && !port.matches(8));
        CHECK(!port.open(bus, (i + 1) % 8, 8));
        CHECK(bus.pins == (1U << i) && !port.ready());
    }
    CHECK(port.close(bus) && !port.open(bus, 4, 4) && !bus.pins);
    CHECK(port.close(bus) && !port.open(bus, 0, 9) && !bus.pins);
    CHECK(port.close(bus));
    bus.ack = false;
    CHECK(!port.open(bus, 1, 4) && !port.ready());
    CHECK(!port.close(bus));
    bus.ack = true;
    bus.readable = false;
    CHECK(!port.close(bus));
    bus.readable = true;
    CHECK(!port.verify(bus)); // чтение нуля без записи не снимает блокировку
    CHECK(port.close(bus));
    bus.stuck = true;
    CHECK(!port.open(bus, 0, 4));
    bus.pins = 255;
    CHECK(!port.close(bus));
    bus.stuck = false;
    CHECK(port.close(bus));
    bus.pins = 2;
    CHECK(!port.open(bus, 0, 4) && bus.pins == 2);
    CHECK(port.close(bus));

    WateringPlan plan;
    using Action = WateringPlan::Action;
    SoilData data[Config::MAX_ZONES]{};
    data[0] = {5, SoilStatus::Valid, 1};
    CHECK(plan.configure(0, ZoneSettings{true}));
    plan.waterPermit(UINT64_MAX);
    plan.pumpPermit(port.ready());
    CHECK(plan.step(1, data, 0).action == Action::Open);
    CHECK(port.open(bus, 0, 4));
    plan.valveConfirmed(25);
    CHECK(!plan.strictWater(324) && plan.strictWater(325));
    CHECK(plan.step(324, data, 0).action == Action::Idle);
    CHECK(port.verify(bus) && port.matches(0));
    CHECK(plan.step(325, data, 0).action == Action::Start);
    bus.pins = 3;
    plan.pumpPermit(port.verify(bus));
    const auto stop = plan.step(375, data, 0);
    CHECK(stop.action == Action::Stop && !stop.deferClose && plan.outputsIdle());
    CHECK(!port.ready() && !port.matches(0));
    CHECK(port.close(bus) && bus.pins == 0);
    plan.pumpPermit(port.ready());
    CHECK(plan.step(376, data, 0).action == Action::Idle);
    CHECK(plan.configure(1, ZoneSettings{true}));
    data[1] = {5, SoilStatus::Valid, 10000};
    plan.valveConfirmed(10000);
    CHECK(plan.step(11999, data, 0).action == Action::Idle);
    CHECK(plan.step(12000, data, 0).action == Action::Open);
    CHECK(plan.strictWater(12300));
    plan.waterPermit(0);
    CHECK(plan.step(12300, data, 0).action == Action::Stop);
    CHECK(plan.outputsIdle());
    return 0;
}
