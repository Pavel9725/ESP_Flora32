#pragma once
#include <Arduino.h>
#include "SystemState.h"
#include "config.h"

struct ZoneCalib {
    int dry = -1;       // -1 = не откалиброван
    int wet = -1;
    bool valid = false;
    bool editing = false;
    uint32_t revision = 0;
};

class Calibration {
public:
    // Загрузить все зоны из NVS при старте
    static bool loadAll();
    static bool edit(SystemState& state, uint8_t zone, bool active);

    static ZoneCalib snapshot(uint8_t zone);
    static bool publish(SystemState& state, uint8_t zone, const ZoneCalib& used,
                        SoilData data);

    // Сохранить новые значения (с проверкой на адекватность)
    static bool save(SystemState& state, uint8_t zone, int dry, int wet);

    // Сбросить калибровку зоны (например, перед заменой датчика)
    static bool invalidate(SystemState& state, uint8_t zone);

    static constexpr int MIN_SPAN = 400;  // dry - wet должно быть >= 400

private:
    static bool commit(SystemState& state, uint8_t zone, ZoneCalib value);
    static ZoneCalib _calib[Config::ZONES_COUNT];
};