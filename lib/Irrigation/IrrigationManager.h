#pragma once
#include "TaskBase.h"
#include "SystemState.h"
#include "Config.h"

class IrrigationManager : public TaskBase {
public:
    explicit IrrigationManager(SystemState& state);
    void begin();

protected:
    void run() override;

private:
    SystemState& _state;
    bool _valveOpen[Config::ZONES_COUNT] = {false};
    uint32_t _wateringStart[Config::ZONES_COUNT] = {0};
    uint32_t _lastWatered[Config::ZONES_COUNT] = {0};
    uint32_t _valveOpenedAt[Config::ZONES_COUNT] = {0};

    void setValve(uint8_t zone, bool open, const char* reason);
    void updatePump(bool allowStart);
};
