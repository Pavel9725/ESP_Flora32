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
    bool _valveOpen[Config::ZONES_COUNT] = {false};
    uint64_t _lastWatered[Config::ZONES_COUNT] = {0};
    uint64_t _valveOpenedAt[Config::ZONES_COUNT] = {0};

    void setValve(uint8_t zone, bool open, const char* reason);
    void updatePump(bool allowStart);
};
