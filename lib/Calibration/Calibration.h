#pragma once
#include <Arduino.h>
#include "SystemState.h"
#include "config.h"
#include "SoilSampling.h"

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
    static bool loadAll(uint8_t count);
    static bool eraseTail(SystemState& state, uint8_t count);
    enum class Command { Begin, Dry, Wet, Cancel };
    static bool command(SystemState& state, uint8_t zone, Command cmd);
    static void tick(SystemState& state, uint64_t now);
    static ZoneCalib snapshot(uint8_t zone);
    static void publish(SystemState& state, uint8_t zone, const ZoneCalib& used,
                        int raw, uint64_t sampledAt);

    // Сбросить калибровку зоны (например, перед заменой датчика)
    static bool invalidate(SystemState& state, uint8_t zone);

    static constexpr int MIN_SPAN = SoilSampling::Session::minSpan;  // dry - wet должно быть >= 400

private:
    static void finish(SystemState& state);
    static bool commit(SystemState& state, uint8_t zone, ZoneCalib value);
    static ZoneCalib _calib[Config::MAX_ZONES];
};