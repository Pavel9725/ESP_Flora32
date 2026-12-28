#include "Calibration.h"
#include <Preferences.h>
#include <esp_crc.h>
#include "Logger.h"

namespace {
StaticSemaphore_t storage;
SemaphoreHandle_t calibMutex;

struct CalibrationLock {
    CalibrationLock() { xSemaphoreTake(calibMutex, portMAX_DELAY); }
    ~CalibrationLock() { xSemaphoreGive(calibMutex); }
};

bool validRange(int dry, int wet) {
    return dry >= Config::SOIL_RAW_MIN_VALID && dry <= Config::SOIL_RAW_MAX_VALID &&
           wet >= Config::SOIL_RAW_MIN_VALID && wet <= Config::SOIL_RAW_MAX_VALID &&
           dry - wet >= Calibration::MIN_SPAN;
}

struct Record {
    uint16_t version, dry, wet, flags;
    uint32_t crc;
};
static_assert(sizeof(Record) == 12, "NVS format");
constexpr uint16_t validFlag = 1, editFlag = 2;

uint32_t checksum(const Record& record) {
    return esp_crc32_le(0, reinterpret_cast<const uint8_t*>(&record), offsetof(Record, crc));
}

bool store(Preferences& prefs, const char* key, const ZoneCalib& value) {
    Record record{};
    record.version = 1;
    if (value.valid) {
        record.flags = validFlag;
        record.dry = value.dry;
        record.wet = value.wet;
    }
    if (value.editing) record.flags |= editFlag;
    record.crc = checksum(record);
    Record check{};
    return prefs.putBytes(key, &record, sizeof(record)) == sizeof(record) &&
           prefs.getBytes(key, &check, sizeof(check)) == sizeof(check) &&
           memcmp(&check, &record, sizeof(record)) == 0;
}

bool load(Preferences& prefs, const char* key, ZoneCalib& value) {
    Record r{};
    if (prefs.getBytesLength(key) != sizeof(r) ||
        prefs.getBytes(key, &r, sizeof(r)) != sizeof(r) ||
        r.version != 1 || r.crc != checksum(r) || (r.flags & ~(validFlag | editFlag))) return false;
    if (r.flags & validFlag) {
        if (!validRange(r.dry, r.wet)) return false;
        value = {r.dry, r.wet, true};
    }
    value.editing = (r.flags & editFlag) != 0;
    return true;
}
}

ZoneCalib Calibration::_calib[Config::ZONES_COUNT];

bool Calibration::loadAll() {
    calibMutex = xSemaphoreCreateMutexStatic(&storage);
    if (!calibMutex) return false;
    Preferences prefs;
    if (!prefs.begin("calib", false)) return false;
    for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
        auto& value = _calib[i];
        value = {};
        char key[12], dry[12], wet[12], valid[12];
        snprintf(key, sizeof(key), "zone_%u", i);
        snprintf(valid, sizeof(valid), "valid_%u", i);
        if (prefs.isKey(key)) {
            // При повреждении новой записи не возвращаем старую калибровку.
            if (!load(prefs, key, value)) {
                Logger::debug("CALIB", "Зона %u: повреждена запись NVS", i + 1);
                Logger::event("Ошибка проверки калибровки NVS");
            }
        } else if (prefs.getBool(valid, false)) {
            snprintf(dry, sizeof(dry), "dry_%u", i);
            snprintf(wet, sizeof(wet), "wet_%u", i);
            const int d = prefs.getInt(dry, -1), w = prefs.getInt(wet, -1);
            if (validRange(d, w)) {
                const ZoneCalib legacy{d, w, true};
                if (store(prefs, key, legacy)) value = legacy;
                else Logger::event("Не удалось перенести калибровку NVS");
            }
        }
        Logger::debug("CALIB", "Зона %u: DRY=%d WET=%d, настройка=%u",
                      i + 1, value.dry, value.wet, value.editing);
    }
    prefs.end();
    return true;
}

ZoneCalib Calibration::snapshot(uint8_t zone) {
    CalibrationLock lock;
    return zone < Config::ZONES_COUNT ? _calib[zone] : ZoneCalib{};
}

bool Calibration::publish(SystemState& state, uint8_t zone, const ZoneCalib& used,
                          SoilData data) {
    if (zone >= Config::ZONES_COUNT) return false;
    CalibrationLock lock;
    const auto& current = _calib[zone];
    if (current.revision != used.revision) return false;
    // Ошибка АЦП имеет приоритет даже во время калибровки.
    if (data.status != SoilStatus::Fault) {
        if (current.editing) data.status = SoilStatus::Calibrating;
        else if (!current.valid) data.status = SoilStatus::Uncalibrated;
    }
    state.setSoil(zone, data);
    return true;
}

// Все изменения калибровки сейчас вызываются из loop().
bool Calibration::commit(SystemState& state, uint8_t zone, ZoneCalib value) {
    CalibrationLock lock;
    auto& current = _calib[zone];
    // До записи запрещаем запуск насоса. При ошибке оставляем зону заблокированной.
    current.editing = true;
    ++current.revision;
    state.calibrationChanged(zone, SoilStatus::Calibrating);
    Preferences prefs;
    if (!prefs.begin("calib", false)) return false;
    char key[12];
    snprintf(key, sizeof(key), "zone_%u", zone);
    const bool ok = store(prefs, key, value);
    prefs.end();
    if (!ok) {
        Logger::event("Ошибка записи калибровки NVS");
        return false;
    }
    value.revision = current.revision;
    current = value;
    state.setSoil(zone, {0, value.editing ? SoilStatus::Calibrating :
                            value.valid ? SoilStatus::Waiting : SoilStatus::Uncalibrated});
    char msg[128];
    snprintf(msg, sizeof(msg), "Зона %u: %s", zone + 1,
             value.editing ? "режим калибровки" :
             value.valid ? "калибровка сохранена" : "калибровка сброшена");
    Logger::event(msg);
    return true;
}

bool Calibration::edit(SystemState& state, uint8_t zone, bool active) {
    if (zone >= Config::ZONES_COUNT) return false;
    auto value = snapshot(zone);
    if (!active && !value.editing) return true;
    value.editing = active;
    return commit(state, zone, value);
}

bool Calibration::save(SystemState& state, uint8_t zone, int dry, int wet) {
    if (zone >= Config::ZONES_COUNT || !validRange(dry, wet)) {
        Logger::event("Калибровка отклонена: диапазон АЦП или разница DRY и WET");
        return false;
    }
    return commit(state, zone, {dry, wet, true});
}

bool Calibration::invalidate(SystemState& state, uint8_t zone) {
    return zone < Config::ZONES_COUNT && commit(state, zone, {});
}
