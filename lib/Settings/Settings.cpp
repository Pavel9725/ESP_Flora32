#include "Settings.h"
#include "SystemState.h"
#include "Logger.h"
#include "Calibration.h"
#include <esp_crc.h>

namespace {
struct PumpRecord {
    uint32_t schema;
    PumpSettings settings;
    uint32_t crc;
};
static_assert(sizeof(PumpRecord) == 44, "Pump NVS layout");
uint32_t pumpChecksum(const PumpRecord& record) {
    return esp_crc32_le(0, reinterpret_cast<const uint8_t*>(&record), offsetof(PumpRecord, crc));
}

struct TankRecord {
    uint32_t schema;
    WaterSettings settings;
    uint32_t crc;
};
static_assert(sizeof(TankRecord) == 28, "Water NVS layout");
uint32_t tankChecksum(const TankRecord& record) {
    return esp_crc32_le(0, reinterpret_cast<const uint8_t*>(&record), offsetof(TankRecord, crc));
}

// Явный формат NVS без bool и неинициализированных байтов выравнивания.
struct Record {
    uint16_t version;
    uint8_t zone, enabled, start, end, maxFailed, minGain;
    uint32_t wateringMs, cooldownMs, cycleMs, pulseMs, algorithm, crc;
};
static_assert(sizeof(Record) == 32, "Zone settings NVS format");
constexpr uint16_t version = 2;

uint32_t checksum(const Record& record) {
    return esp_crc32_le(0, reinterpret_cast<const uint8_t*>(&record), offsetof(Record, crc));
}

bool decode(const Record& r, size_t size, uint8_t zone, ZoneSettings& value) {
    if (r.zone != zone || r.enabled > 1) return false;
    // В v1 сразу за cycleMs записывался CRC первых 20 байт.
    const bool legacy = r.version == 1 && size == 24;
    if (legacy) {
        if (r.pulseMs != esp_crc32_le(0, reinterpret_cast<const uint8_t*>(&r), 20)) return false;
    } else if (size != sizeof(r) || r.version != version || r.algorithm > 1 || r.crc != checksum(r))
        return false;
    value = {r.enabled != 0, r.start, r.end, r.wateringMs, r.cooldownMs,
             r.maxFailed, r.minGain, r.cycleMs};
    if (!legacy) {
        value.algorithm = static_cast<Algorithm>(r.algorithm);
        value.pulseMs = r.pulseMs;
    }
    return validate(value);
}

bool save(nvs_handle_t handle, uint8_t zone, const ZoneSettings& s) {
    char key[12];
    snprintf(key, sizeof(key), "zone_%u", zone);
    Record record{version, zone, s.enabled, s.moistureStart, s.moistureEnd,
                  s.maxFailedAttempts, s.minMoistureGain, s.maxWateringMs,
                  s.cooldownMs, s.maxCycleWateringMs, s.pulseMs, static_cast<uint32_t>(s.algorithm), 0};
    record.crc = checksum(record);
    Record check{};
    size_t size = sizeof(check);
    return nvs_set_blob(handle, key, &record, sizeof(record)) == ESP_OK &&
           nvs_commit(handle) == ESP_OK &&
           nvs_get_blob(handle, key, &check, &size) == ESP_OK &&
           size == sizeof(record) && memcmp(&record, &check, size) == 0;
}
}

bool Settings::begin() {
    if (nvs_open("watering", NVS_READWRITE, &_handle) != ESP_OK) return false;
    PumpRecord pump{};
    size_t pumpSize = sizeof(pump);
    const auto pumpResult = nvs_get_blob(_handle, "pump", &pump, &pumpSize);
    if (pumpResult == ESP_OK && pumpSize == sizeof(pump) && pump.schema == 1 &&
        pump.crc == pumpChecksum(pump) && pump.settings.valid()) {
        _state.configurePump(pump.settings);
    } else if (pumpResult != ESP_ERR_NVS_NOT_FOUND) {
        Logger::event("Настройки насоса повреждены, полив запрещён");
    }
    TankRecord tank{};
    size_t length = sizeof(tank);
    const auto result = nvs_get_blob(_handle, "tank", &tank, &length);
    if (result == ESP_OK && length == sizeof(tank) && tank.schema == 1 &&
        tank.crc == tankChecksum(tank) && tank.settings.valid()) {
        _state.configureTank(tank.settings);
    } else if (result != ESP_ERR_NVS_NOT_FOUND) {
        Logger::event("Настройки бочки повреждены, полив запрещён");
    }
    uint8_t count = Config::DEFAULT_ZONES;
#if !FLORA_PROTOTYPE
    const auto errCount = nvs_get_u8(_handle, "count", &count);
    if (errCount != ESP_ERR_NVS_NOT_FOUND && errCount != ESP_OK) return false;
    if (!_state._plan.resize(count)) return false;
    _state._count = count;
#endif
    if (!Calibration::loadAll(count)) return false;
#if !FLORA_PROTOTYPE
    // Завершить очистку при обрыве питания после уменьшения числа зон.
    if (!eraseTail(count)) return false;
#endif
    for (uint8_t i = 0; i < count; ++i) {
        char key[12];
        snprintf(key, sizeof(key), "zone_%u", i);
        Record record{};
        size_t size = sizeof(record);
        const auto err = nvs_get_blob(_handle, key, &record, &size);
        if (err == ESP_ERR_NVS_NOT_FOUND) continue; // Первый запуск, настройки из ZoneSettings.
        ZoneSettings value;
        if (err != ESP_OK || !decode(record, size, i, value)) {
            value = ZoneSettings{false};
            char msg[128];
            snprintf(msg, sizeof(msg), "Зона %u: ошибка настроек NVS, полив отключён", i + 1);
            Logger::event(msg);
        }
        _state._plan.configure(i, value);
    }
    return true;
}

ZoneSettings Settings::get(uint8_t zone) const {
    xSemaphoreTake(_state._mutex, portMAX_DELAY);
    const auto value = _state._plan.settings(zone);
    xSemaphoreGive(_state._mutex);
    return value;
}

void Settings::publish(uint8_t zone, const ZoneSettings& value) {
    xSemaphoreTake(_state._mutex, portMAX_DELAY);
    _state._plan.configure(zone, value);
    xSemaphoreGive(_state._mutex);
    xEventGroupSetBits(_state._stops, SystemState::settingsChanged);
}

bool Settings::set(uint8_t zone, const ZoneSettings& value) {
    if (zone >= _state.zoneCount() || !validate(value)) return false;
    // Сериализуем запись из разных задач. Мьютекс полива не держим при работе с Flash.
    std::lock_guard<std::mutex> lock(_writer);
    if (zone >= _state.zoneCount()) return false;
    // До подтверждения Flash разрешены только ограничения действующей подачи.
    xSemaphoreTake(_state._mutex, portMAX_DELAY);
    const auto previous = _state._plan.settings(zone);
    _state._plan.beginWrite(zone, value);
    xSemaphoreGive(_state._mutex);
    xEventGroupSetBits(_state._stops, SystemState::settingsChanged);
    const bool saved = save(_handle, zone, value);
    auto applied = saved ? value : previous;
    if (!saved) {
        applied.enabled = false;
        if (value.cooldownMs > applied.cooldownMs) applied.cooldownMs = value.cooldownMs;
    }
    publish(zone, applied);
    char msg[128];
    snprintf(msg, sizeof(msg), "Зона %u: %s", zone + 1,
             saved ? "настройки полива сохранены" : "ошибка записи настроек полива в NVS");
    Logger::event(msg);
    return saved;
}

bool Settings::eraseTail(uint8_t count) {
    if (count == Config::MAX_ZONES) return true;
    for (uint8_t i = count; i < Config::MAX_ZONES; ++i) {
        char key[12];
        snprintf(key, sizeof(key), "zone_%u", i);
        const auto err = nvs_erase_key(_handle, key);
        if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return false;
    }
    return nvs_commit(_handle) == ESP_OK && Calibration::eraseTail(_state, count);
}

bool Settings::setPump(const PumpSettings& value) {
    if (!value.valid()) return false;
    std::lock_guard<std::mutex> lock(_writer);
    // Не допускать запуска с неподтверждёнными параметрами.
    _state.configurePump({});
    PumpRecord candidate{1, value, 0}, check{};
    candidate.crc = pumpChecksum(candidate);
    size_t length = sizeof(check);
    if (nvs_set_blob(_handle, "pump", &candidate, sizeof(candidate)) != ESP_OK ||
        nvs_commit(_handle) != ESP_OK ||
        nvs_get_blob(_handle, "pump", &check, &length) != ESP_OK ||
        length != sizeof(check) || memcmp(&check, &candidate, length)) return false;
    _state.configurePump(value);
    return true;
}

bool Settings::setWater(const WaterSettings& value) {
    if (!value.valid()) return false;
    std::lock_guard<std::mutex> lock(_writer);
    _state.configureTank({}); // Отзываем допуск до обращения к Flash
    TankRecord candidate{1, value, 0}, check{};
    candidate.crc = tankChecksum(candidate);
    size_t length = sizeof(check);
    if (nvs_set_blob(_handle, "tank", &candidate, sizeof(candidate)) != ESP_OK ||
        nvs_commit(_handle) != ESP_OK ||
        nvs_get_blob(_handle, "tank", &check, &length) != ESP_OK ||
        length != sizeof(check) || memcmp(&check, &candidate, length)) return false;
    _state.configureTank(value);
    return true;
}

bool Settings::resize(unsigned requested) {
#if FLORA_PROTOTYPE
    return false; // Прямые GPIO рассчитаны только на четыре клапана.
#else
    if (!Config::validZoneCount(requested)) return false;
    std::lock_guard<std::mutex> lock(_writer);
    const uint8_t before = _state.zoneCount();
    const uint8_t count = static_cast<uint8_t>(requested);
    if (count == before) return true;
    // Новые каналы очищаем до публикации. При сокращении сначала сохраняем
    // границу, чтобы перезагрузка продолжила удаление оставшихся записей.
    if (count > before && !eraseTail(before)) return false;
    uint8_t check = 0;
    if (nvs_set_u8(_handle, "count", count) != ESP_OK || nvs_commit(_handle) != ESP_OK ||
        nvs_get_u8(_handle, "count", &check) != ESP_OK || check != count) return false;
    xSemaphoreTake(_state._mutex, portMAX_DELAY);
    const bool ok = _state._plan.resize(count);
    if (ok) {
        for (uint8_t i = count; i < before; ++i) _state._soil[i] = {};
        _state._count = count;
    }
    xSemaphoreGive(_state._mutex);
    return ok && (count > before || eraseTail(count));
#endif
}
