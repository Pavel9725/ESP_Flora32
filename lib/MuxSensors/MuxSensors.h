#pragma once
#include "TaskBase.h"
#include "SystemState.h"

class MuxSensors : public TaskBase {
public:
    explicit MuxSensors(SystemState& state);
    void begin();

protected:
    void run() override;

private:
    SystemState& _state;
    void selectChannel(uint8_t ch);
    int readFilteredADC(uint8_t ch);
};
