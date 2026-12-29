#pragma once
#include "config.h"
#if FLORA_PROTOTYPE
#include <Adafruit_SHT31.h>
#endif
#include "TaskBase.h"
#include "SystemState.h"

class ClimateSensor : public TaskBase {
public:
    explicit ClimateSensor(SystemState& state);
#if FLORA_PROTOTYPE
    bool begin();
#endif

protected:
    void run() override;

private:
    SystemState& _state;
    bool readSample(float& t, float& h, bool recover);
#if FLORA_PROTOTYPE
    Adafruit_SHT31 _sht;
    bool _initialized = false;
#endif
};
