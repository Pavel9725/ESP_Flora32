#include "Calibration.h"
#include <Preferences.h>
#include "Logger.h"

ZoneCalib Calibration::_calib[Config::ZONES_COUNT];

void Calibration::loadAll() {
    Preferences prefs;
    prefs.begin("calib", true);   // read-only

    for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
        char keyDry[8], keyWet[8], keyValid[10];
        snprintf(keyDry,   sizeof(keyDry),   "dry_%d",   i);
        snprintf(keyWet,   sizeof(keyWet),   "wet_%d",   i);
        snprintf(keyValid, sizeof(keyValid), "valid_%d", i);

        _calib[i].dry   = prefs.getInt(keyDry, -1);
        _calib[i].wet   = prefs.getInt(keyWet, -1);
        _calib[i].valid = prefs.getBool(keyValid, false);

        if (!_calib[i].valid) {
            Logger::debug("CALIB", "Зона %d: НЕТ КАЛИБРОВКИ", i + 1);
        } else {
            Logger::debug("CALIB", "Зона %d: DRY=%d WET=%d",
                          i + 1, _calib[i].dry, _calib[i].wet);
        }
    }
    prefs.end();
}

bool Calibration::isValid(uint8_t zone) {
    return zone < Config::ZONES_COUNT && _calib[zone].valid;
}

int Calibration::getDry(uint8_t zone) {
    return (zone < Config::ZONES_COUNT) ? _calib[zone].dry : Config::SOIL_DRY_ADC;
}

int Calibration::getWet(uint8_t zone) {
    return (zone < Config::ZONES_COUNT) ? _calib[zone].wet : Config::SOIL_WET_ADC;
}

bool Calibration::save(uint8_t zone, int dry, int wet) {
    if (zone >= Config::ZONES_COUNT) return false;

    // Проверка «здравого смысла»: dry должен быть заметно выше wet
    if (dry <= wet || (dry - wet) < MIN_SPAN) {
        Logger::event("Калибровка отклонена: малый разброс");
        return false;
    }

    // Проверка диапазона валидности сырого ADC
    if (dry < Config::SOIL_RAW_MIN_VALID || dry > Config::SOIL_RAW_MAX_VALID ||
        wet < Config::SOIL_RAW_MIN_VALID || wet > Config::SOIL_RAW_MAX_VALID) {
        Logger::event("Калибровка отклонена: значения вне [200..4000]");
        return false;
    }

    Preferences prefs;
    prefs.begin("calib", false);  // read-write

    char keyDry[8], keyWet[8], keyValid[10];
    snprintf(keyDry,   sizeof(keyDry),   "dry_%d",   zone);
    snprintf(keyWet,   sizeof(keyWet),   "wet_%d",   zone);
    snprintf(keyValid, sizeof(keyValid), "valid_%d", zone);

    prefs.putInt(keyDry, dry);
    prefs.putInt(keyWet, wet);
    prefs.putBool(keyValid, true);
    prefs.end();

    _calib[zone].dry   = dry;
    _calib[zone].wet   = wet;
    _calib[zone].valid = true;

    char msg[80];
    snprintf(msg, sizeof(msg), "Зона %d откалибрована: DRY=%d WET=%d", zone + 1, dry, wet);
    Logger::event(msg);
    Logger::debug("CALIB", "%s", msg);
    return true;
}

void Calibration::invalidate(uint8_t zone) {
    if (zone >= Config::ZONES_COUNT) return;
    Preferences prefs;
    prefs.begin("calib", false);
    char keyValid[10];
    snprintf(keyValid, sizeof(keyValid), "valid_%d", zone);
    prefs.putBool(keyValid, false);
    prefs.end();
    _calib[zone].valid = false;
    Logger::event("Калибровка зоны сброшена");
}