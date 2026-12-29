#pragma once
#include "SystemState.h"

class WaterTask : public TaskBase {
public:
    explicit WaterTask(SystemState& state) : state_(state) {}
    static constexpr bool connected = Config::WATER_TRIG_PIN >= 0 && Config::WATER_ECHO_PIN >= 0;
private:
    SystemState& state_;
    void run() override;
};
