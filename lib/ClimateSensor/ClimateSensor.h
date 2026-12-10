#pragma once
#include <Adafruit_SHT31.h>
#include "TaskBase.h"
#include "SystemState.h"

class ClimateSensor : public TaskBase {
public:
    explicit ClimateSensor(SystemState& state);
    bool begin();

protected:
    void run() override;

private:
    SystemState& _state;
    Adafruit_SHT31 _sht;
    bool _initialized = false;
    uint8_t _consecutiveErrors = 0;
};
