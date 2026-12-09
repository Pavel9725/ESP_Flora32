#pragma once
#include <Adafruit_NeoPixel.h>
#include "TaskBase.h"
#include "SystemState.h"
#include "Config.h"

class StatusLed : public TaskBase {
public:
    explicit StatusLed(SystemState& state);
    void begin();

protected:
    void run() override;

private:
    SystemState& _state;
    Adafruit_NeoPixel _strip;
    bool _blinkState = false;
};
