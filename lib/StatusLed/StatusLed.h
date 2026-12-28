#pragma once
#include <Adafruit_NeoPixel.h>
#include "TaskBase.h"
#include "SystemState.h"
#include "config.h"

class StatusLed : public TaskBase {
public:
    explicit StatusLed(SystemState& state);
    void begin();
    void showCritical();

protected:
    void run() override;

private:
    SystemState& _state;
    Adafruit_NeoPixel _strip;
    bool _blinkState = false;
};
