#include "Calibration.h"
#include "SystemTime.h"
#include <Preferences.h>
#include <nvs.h>
#include <esp_crc.h>
#include "Logger.h"

namespace {
StaticSemaphore_t storage;
SemaphoreHandle_t calibMutex;
using Session = SoilSampling::Session;
Session session;
SoilSampling::Health health[Config::MAX_ZONES];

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
    // Сеансы старой прошивки после перезагрузки не возобновляем.
    return true;
}
}

ZoneCalib Calibration::_calib[Config::MAX_ZONES];

bool Calibration::loadAll(uint8_t count) {
    calibMutex = xSemaphoreCreateMutexStatic(&storage);
    if (!calibMutex) return false;
    Preferences prefs;
    if (!prefs.begin("calib", false)) return false;
    for (uint8_t i = 0; i < count; ++i) {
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
    return zone < Config::MAX_ZONES ? _calib[zone] : ZoneCalib{};
}

// Все операции с сеансом и ревизиями выполняются под CalibrationLock.
void Calibration::finish(SystemState& state) {
    _calib[session.zone].editing = false;
    session = {};
    for (auto& item : _calib) ++item.revision; // Отбросить замеры, начатые до выхода
    state.resumeWatering();
}

void Calibration::tick(SystemState& state, uint64_t now) {
    CalibrationLock lock;
    if (session.expired(now)) {
        finish(state);
        Logger::event("Калибровка отменена по тайм-ауту");
    }
}

bool Calibration::command(SystemState& state, uint8_t zone, Command cmd) {
    CalibrationLock lock;
    if (zone >= state.zoneCount()) return false;
    const auto now = SystemTime::uptimeMs();
    if (session.expired(now)) finish(state);
    auto& current = _calib[zone];
    if (cmd == Command::Begin) {
        if (session.active() || !state.pauseWatering()) return false;
        session.begin(zone, now);
        current.editing = true;
        ++current.revision;
        state.calibrationChanged(zone, SoilStatus::Calibrating);
        return true;
    }
    if (!session.active() || session.zone != zone) return false;
    if (cmd == Command::Cancel) {
        finish(state);
        return true;
    }
    if (!session.collect(cmd == Command::Wet)) return false;
    ++current.revision;
    return true;
}

void Calibration::publish(SystemState& state, uint8_t zone, const ZoneCalib& used,
                          int raw, uint64_t sampledAt) {
    CalibrationLock lock;
    if (zone >= state.zoneCount() || _calib[zone].revision != used.revision) return;
    if (session.expired(sampledAt)) {
        finish(state);
        Logger::event("Калибровка отменена по тайм-ауту");
        return;
    }
    const bool healthy = health[zone].observe(raw);
    SoilData data{0, SoilStatus::Uncalibrated, sampledAt, used.editing, raw};
    if (!healthy) data.status = SoilStatus::Fault;
    else if (used.editing) data.status = SoilStatus::Calibrating;
    else if (used.valid) {
        data.status = SoilStatus::Valid;
        data.percent = SoilSampling::percent(raw, used.dry, used.wet);
    }
    state.setSoil(zone, data);
    if (data.status == SoilStatus::Valid)
        Logger::debug("MUX", "Zone %u RAW=%d moisture=%u%%", zone + 1, raw, data.percent);
    else Logger::debug("MUX", "Zone %u RAW=%d %s", zone + 1, raw,
                       !healthy ? "ADC FAULT" : used.editing ? "CAL" : "UNCALIBRATED");
    if (!used.editing || session.zone != zone) return;
    using Result = Session::Result;
    const bool wet = session.step == Session::Step::Wet;
    const auto result = session.observe(raw, sampledAt);
    if (result == Result::Idle) return;
    Logger::debug("CAL", "Zone %u %s %u/%u RAW=%d spread=%d", zone + 1,
                  wet ? "WET" : "DRY", session.samples, Session::target, raw,
                  session.high - session.low);
    switch (result) {
        case Result::Gap: Logger::event("Пропуск измерения, повторите точку"); break;
        case Result::Range: Logger::event("АЦП вне диапазона, повторите точку"); break;
        case Result::Unstable: Logger::event("Нестабильный АЦП, повторите точку"); break;
        case Result::Span: Logger::event("DRY - WET < 400, повторите WET"); break;
        case Result::DryReady:
            Logger::debug("CAL", "DRY=%d, ожидается WET", session.dry);
            break;
        case Result::PairReady:
            if (commit(state, zone, {session.dry, session.wet, true})) {
                Logger::debug("CAL", "Zone %u saved DRY=%d WET=%d", zone + 1, session.dry, session.wet);
                finish(state);
            } else Logger::event("Ошибка NVS, повторите WET или CANCEL");
            break;
        default: break;
    }
}

bool Calibration::commit(SystemState& state, uint8_t zone, ZoneCalib value) {
    Preferences prefs;
    if (!prefs.begin("calib", false)) return false;
    char key[12];
    snprintf(key, sizeof(key), "zone_%u", zone);
    const bool ok = store(prefs, key, value);
    prefs.end();
    if (!ok) return false;
    value.revision = _calib[zone].revision + 1;
    _calib[zone] = value;
    state.scaleChanged(zone);
    return true;
}

bool Calibration::invalidate(SystemState& state, uint8_t zone) {
    CalibrationLock lock;
    if (zone >= state.zoneCount() || session.active()) return false;
    state.calibrationChanged(zone, SoilStatus::Uncalibrated);
    _calib[zone].valid = false;
    ++_calib[zone].revision;
    return commit(state, zone, {});
}

bool Calibration::eraseTail(SystemState& state, uint8_t count) {
    CalibrationLock lock;
    if (session.active() && session.zone >= count) finish(state);
    nvs_handle_t handle;
    if (nvs_open("calib", NVS_READWRITE, &handle) != ESP_OK) return false;
    bool ok = true;
    for (uint8_t i = count; i < Config::MAX_ZONES; ++i) {
        const auto revision = _calib[i].revision;
        health[i] = {};
        _calib[i] = {};
        _calib[i].revision = revision + 1;
        for (const char* prefix : {"valid", "dry", "wet", "zone"}) {
            char key[12];
            snprintf(key, sizeof(key), "%s_%u", prefix, i);
            const auto err = nvs_erase_key(handle, key);
            if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) ok = false;
        }
    }
    ok = ok && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
}
