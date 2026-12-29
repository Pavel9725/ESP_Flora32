#pragma once

#include <mutex>
#include <nvs.h>
#include "config.h"
#include "ZoneSettings.h"
#include "WaterLevel.h"
#include "PumpGuard.h"

class SystemState;

class Settings {
public:
    explicit Settings(SystemState& state) : _state(state) {}

    // До запуска задач. Отдельная запись NVS для каждой грядки.
    bool begin();
    bool resize(unsigned requested);
    bool setPump(const PumpSettings& settings);
    bool setWater(const WaterSettings& settings);
    ZoneSettings get(uint8_t zone) const;
    bool set(uint8_t zone, const ZoneSettings& value);

private:
    bool eraseTail(uint8_t count);
    void publish(uint8_t zone, const ZoneSettings& value);

    SystemState& _state;
    std::mutex _writer;
    nvs_handle_t _handle = 0;
};
