#pragma once
#include <Arduino.h>
#include "Config.h"

struct ZoneCalib {
    int dry = -1;       // -1 = не откалиброван
    int wet = -1;
    bool valid = false;
};

class Calibration {
public:
    // Загрузить все зоны из NVS при старте
    static void loadAll();

    // Получить значения для зоны
    static bool isValid(uint8_t zone);
    static int getDry(uint8_t zone);
    static int getWet(uint8_t zone);

    // Сохранить новые значения (с проверкой на адекватность)
    static bool save(uint8_t zone, int dry, int wet);

    // Сбросить калибровку зоны (например, перед заменой датчика)
    static void invalidate(uint8_t zone);

    static constexpr int MIN_SPAN = 400;  // dry - wet должно быть >= 400

private:
    static ZoneCalib _calib[Config::ZONES_COUNT];
};