#pragma once
#include "TaskBase.h"
#include "SystemState.h"
#include "config.h"

class IrrigationManager : public TaskBase {
public:
    explicit IrrigationManager(SystemState& state);
    void begin();

protected:
    void run() override;

private:
    SystemState& _state;
    WateringPlan plan;
    void apply(const WateringPlan::Change& change);
    void report(const WateringPlan::Change& change, bool wasRunning);
};
