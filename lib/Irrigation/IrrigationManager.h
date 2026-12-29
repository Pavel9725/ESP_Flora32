#pragma once
#include "TaskBase.h"
#include "ValvePort.h"
#include "SystemState.h"
#include "config.h"

#if !FLORA_PROTOTYPE
// Задача только читает порт. Владелец выходов может остановить насос,
// даже когда чтение ещё ждёт освобождения I²C.
class ValveMonitor : public TaskBase {
    SystemState& state;
    void run() override;
public:
    explicit ValveMonitor(SystemState& value) : state(value) {}
};
#endif

class IrrigationManager : public TaskBase {
public:
    explicit IrrigationManager(SystemState& state);
    void begin();
#if FLORA_DEBUG && !FLORA_PROTOTYPE
    void requestScan() { _scan = true; }
#endif

protected:
    void run() override;

private:
    SystemState& _state;
#if !FLORA_PROTOTYPE
    ValvePort port;
    bool checkPort(bool recover);
#if FLORA_DEBUG
    std::atomic<bool> _scan{true};
    void scan();
#endif
#endif
    bool apply(const WateringPlan::Change& change);
    void report(const WateringPlan::Change& change, bool wasRunning);
};
