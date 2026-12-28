#include "Calibration.h"
#include <Preferences.h>
#include "Logger.h"

namespace {
bool validRange(int dry, int wet) {
    return dry >= Config::SOIL_RAW_MIN_VALID && dry <= Config::SOIL_RAW_MAX_VALID &&
           wet >= Config::SOIL_RAW_MIN_VALID && wet <= Config::SOIL_RAW_MAX_VALID &&
           dry - wet >= Calibration::MIN_SPAN;
}

StaticSemaphore_t storage;
SemaphoreHandle_t calibMutex;

struct CalibrationLock {
    CalibrationLock() { xSemaphoreTake(calibMutex, portMAX_DELAY); }
    ~CalibrationLock() { xSemaphoreGive(calibMutex); }
};
}
ZoneCalib Calibration::_calib[Config::ZONES_COUNT];

void Calibration::loadAll() {
    calibMutex = xSemaphoreCreateMutexStatic(&storage);
    Preferences prefs;
    if (!prefs.begin("calib", true)) {
        for (auto& zone : _calib) zone = {};
        Logger::debug("CALIB", "Нет доступа к калибровкам NVS. Полив запрещён");
        return;
    }

    for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
        char keyDry[8], keyWet[8], keyValid[10];
        snprintf(keyDry,   sizeof(keyDry),   "dry_%d",   i);
        snprintf(keyWet,   sizeof(keyWet),   "wet_%d",   i);
        snprintf(keyValid, sizeof(keyValid), "valid_%d", i);

        _calib[i].dry   = prefs.getInt(keyDry, -1);
        _calib[i].wet   = prefs.getInt(keyWet, -1);
        _calib[i].valid = prefs.getBool(keyValid, false);

        if (!_calib[i].valid || !validRange(_calib[i].dry, _calib[i].wet)) {
            _calib[i] = {};
            Logger::debug("CALIB", "Зона %d: НЕТ КАЛИБРОВКИ", i + 1);
        } else {
            Logger::debug("CALIB", "Зона %d: DRY=%d WET=%d",
                          i + 1, _calib[i].dry, _calib[i].wet);
        }
    }
    prefs.end();
}

ZoneCalib Calibration::snapshot(uint8_t zone) {
    CalibrationLock lock;
    return zone < Config::ZONES_COUNT ? _calib[zone] : ZoneCalib{};
}

bool Calibration::publish(SystemState& state, uint8_t zone, const ZoneCalib& used,
                          SystemState::SoilData data) {
    if (zone >= Config::ZONES_COUNT) return false;
    CalibrationLock lock;
    const auto& current = _calib[zone];
    if (current.valid != used.valid || current.dry != used.dry || current.wet != used.wet)
        return false;
    state.setSoil(zone, data);
    return true;
}

bool Calibration::save(SystemState& state, uint8_t zone, int dry, int wet) {
    if (zone >= Config::ZONES_COUNT) return false;

    if (!validRange(dry, wet)) {
        Logger::event("Калибровка отклонена: диапазон АЦП или разница DRY и WET");
        return false;
    }

    Preferences prefs;
    if (!prefs.begin("calib", false)) return false;

    char keyDry[8], keyWet[8], keyValid[10];
    snprintf(keyDry,   sizeof(keyDry),   "dry_%d",   zone);
    snprintf(keyWet,   sizeof(keyWet),   "wet_%d",   zone);
    snprintf(keyValid, sizeof(keyValid), "valid_%d", zone);

    const bool ok = prefs.putInt(keyDry, dry) == sizeof(int32_t) &&
                    prefs.putInt(keyWet, wet) == sizeof(int32_t) &&
                    prefs.putBool(keyValid, true) == 1 &&
                    prefs.getInt(keyDry, -1) == dry &&
                    prefs.getInt(keyWet, -1) == wet &&
                    prefs.getBool(keyValid, false);
    prefs.end();
    if (!ok) {
        Logger::event("Ошибка записи калибровки NVS");
        return false;
    }
    {
        CalibrationLock lock;
        _calib[zone] = {dry, wet, true};
        state.calibrationChanged(zone);
    }

    char msg[80];
    snprintf(msg, sizeof(msg), "Зона %d откалибрована: DRY=%d WET=%d", zone + 1, dry, wet);
    Logger::event(msg);
    Logger::debug("CALIB", "%s", msg);
    return true;
}

bool Calibration::invalidate(SystemState& state, uint8_t zone) {
    if (zone >= Config::ZONES_COUNT) return false;

    Preferences prefs;
    if (!prefs.begin("calib", false)) return false;
    char keyValid[10];
    snprintf(keyValid, sizeof(keyValid), "valid_%d", zone);
    const bool ok = prefs.putBool(keyValid, false) == 1 &&
                    !prefs.getBool(keyValid, true);
    prefs.end();
    if (!ok) return false;

    {
        CalibrationLock lock;
        _calib[zone] = {};
        state.calibrationChanged(zone);
    }
    char msg[80];
    snprintf(msg, sizeof(msg), "Зона %d: калибровка сброшена", zone + 1);
    Logger::event(msg);
    return true;
}
