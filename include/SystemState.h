#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h> 
#include <freertos/event_groups.h>
#include "config.h"
#include "WateringPlan.h"
#include "WaterLevel.h"
#include "PumpGuard.h"
#include "ClimateData.h"
#include "TaskBase.h"
#include <atomic>

class SystemState {
public:
    enum class Link : uint8_t { Offline, Connecting, Wifi };
    std::atomic<Link> link{Link::Offline};
    std::atomic<uint32_t> deviceId{0}; // 0 запрещает адресное управление
    std::atomic<bool> expanderReady{false};
    std::atomic<uint8_t> valveMask{0};
    std::atomic<bool> critical{false};
    std::atomic<bool> degraded{false};

    uint8_t zoneCount() const { return _count.load(); }

    bool init() {
        _mutex = xSemaphoreCreateMutexStatic(&_storage);
        _stops = xEventGroupCreateStatic(&_stopStorage);
        return _mutex && _stops;
    }

    struct PumpSnapshot {
        PumpSettings settings;
        PumpStatus status;
        uint32_t generation;
    };

    PumpSnapshot pumpSnapshot(uint64_t now) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const PumpSnapshot result{_guard.settings(), _guard.status(now), _generation};
        xSemaphoreGive(_mutex);
        return result;
    }

    void configurePump(const PumpSettings& value) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        ++_generation;
        _guard.configure(value);
        _plan.pumpPermit(false);
        xSemaphoreGive(_mutex);
        xEventGroupSetBits(_stops, settingsChanged);
    }

    void publishCurrent(uint32_t generation, bool valid, uint32_t ma, uint64_t now) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        if (generation == _generation) {
            _guard.observe(valid, ma, now);
            _plan.pumpPermit(_guard.status(now).allowed);
        }
        xSemaphoreGive(_mutex);
        xEventGroupSetBits(_stops, settingsChanged);
    }

    bool resetPumpFault(uint64_t now) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const bool ok = _plan.outputsIdle() && !_plan.emergency() && _guard.reset(now);
        if (ok) _plan.pumpPermit(_guard.status(now).allowed);
        xSemaphoreGive(_mutex);
        if (ok) xEventGroupSetBits(_stops, settingsChanged);
        return ok;
    }

    struct Tank {
        WaterSettings settings;
        WaterReading reading;
        uint32_t revision;
        bool active;
    };

    Tank tank(uint64_t now) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const bool active = !_plan.outputsIdle();
        const Tank value{_water.settings(), _water.snapshot(now, _plan.strictWater(now)), _waterRevision, active};
        xSemaphoreGive(_mutex);
        return value;
    }

    void configureTank(const WaterSettings& settings) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        ++_waterRevision;
        _water.configure(settings);
        _plan.waterPermit(0);
        xSemaphoreGive(_mutex);
        xEventGroupSetBits(_stops, settingsChanged);
    }

    void publishDistance(uint32_t revision, uint32_t mm, uint64_t now) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        if (revision == _waterRevision) {
            const bool active = _plan.strictWater(now);
            if (_water.snapshot(now, active).status == WaterStatus::Stale) _plan.waterPermit(0);
            const auto reading = _water.observe(mm, now, active);
            _plan.waterPermit(reading.allowed() ? reading.expiry(active) : 0);
        }
        xSemaphoreGive(_mutex);
        xEventGroupSetBits(_stops, settingsChanged);
    }

    struct ControlResult {
        WateringPlan::Reply reply;
        WateringPlan::Mode mode;
        bool emergency;
        uint32_t serviceOperation;
        bool serviceValve, pump, permitted;
    };

    ControlResult control(WateringPlan::Request req, uint64_t now) {
        using C = WateringPlan::Command;
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const bool start = req.command == C::WaterFor || req.command == C::WaterTo ||
                           req.command == C::ServiceOpen || req.command == C::ServicePumpOn;
        const bool blocked = !expanderReady.load() || critical.load() || !_soilCycleComplete ||
                             !_guard.status(now).allowed || !_water.snapshot(now, _plan.strictWater(now)).allowed();
        const auto reply = start && blocked ? WateringPlan::Reply::Locked :
                           _plan.command(req, now, _soil);
        const ControlResult result{reply, _plan.mode(), _plan.emergency(),
                                   _plan.serviceOperation(), _plan.serviceValveOpen() && expanderReady.load(), _pumpActive,
                                   !blocked && !_plan.emergency() && _plan.mode() != WateringPlan::Mode::Off};
        xSemaphoreGive(_mutex);
        if (reply == WateringPlan::Reply::Ok && req.command != C::Status)
            xEventGroupSetBits(_stops, settingsChanged);
        return result;
    }

    void controlDisconnected(uint32_t session) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        _plan.disconnect(session);
        xSemaphoreGive(_mutex);
        xEventGroupSetBits(_stops, settingsChanged);
    }

    bool fastSoilPoll() {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const bool fast = _pumpActive || _plan.pendingStart() || _plan.servicing();
        xSemaphoreGive(_mutex);
        return fast;
    }

    // Только владелец выходов меняет GPIO. Сначала запрещаем пуски и будим его.
    bool pauseWatering() {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        _plan.pauseForCalibration(true);
        xSemaphoreGive(_mutex);
        xEventGroupSetBits(_stops, settingsChanged);
        for (unsigned n = 0; n < 50; ++n) {
            xSemaphoreTake(_mutex, portMAX_DELAY);
            const bool idle = _plan.outputsIdle() && !_pumpActive;
            xSemaphoreGive(_mutex);
            if (idle) return true;
            vTaskDelay(TaskBase::ticks(5));
        }
        resumeWatering();
        return false;
    }

    void resumeWatering() {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        for (auto& data : _soil) data = {};
        _plan.pauseForCalibration(false);
        xSemaphoreGive(_mutex);
        xEventGroupSetBits(_stops, settingsChanged);
    }

    void scaleChanged(uint8_t zone) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        _plan.scaleChanged(zone);
        xSemaphoreGive(_mutex);
    }

    // Измерение может обновиться до следующего обхода. Запрос остановки сохраняем отдельно.
    void calibrationChanged(uint8_t zone, SoilStatus status) {
        if (zone >= zoneCount()) return;
        setSoil(zone, {0, status, 0});
        xEventGroupSetBits(_stops, 1U << zone);
    }

    EventBits_t waitForStops(uint32_t ms) {
        constexpr EventBits_t zones = (1U << Config::MAX_ZONES) - 1;
        // Изменение настроек будит задачу, но не имитирует ошибку датчика.
        return xEventGroupWaitBits(_stops, zones | settingsChanged, pdTRUE, pdFALSE,
                                   TaskBase::ticks(ms)) & zones;
    }

    WateringPlan::Reason wateringFault(uint8_t zone) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const auto reason = _plan.fault(zone);
        xSemaphoreGive(_mutex);
        return reason;
    }

    bool clearWateringFault(uint8_t zone) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const bool cleared = _plan.clearFault(zone);
        xSemaphoreGive(_mutex);
        if (cleared) xEventGroupSetBits(_stops, settingsChanged);
        return cleared;
    }

    // --- Влажность почвы ---
    void setSoil(uint8_t zone, SoilData data) {
        if (zone < zoneCount() && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            const bool failed = data.status == SoilStatus::Fault &&
                                _soil[zone].status != SoilStatus::Fault;
            if (zone < zoneCount()) _soil[zone] = data;
            xSemaphoreGive(_mutex);
            xEventGroupSetBits(_stops, failed ? (1U << zone) : settingsChanged);
        }
    }

    SoilData getSoil(uint8_t zone) {
        SoilData data;
        if (zone < zoneCount() && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            data = _soil[zone];
            xSemaphoreGive(_mutex);
        }
        return data;
    }

    void setSoilCycleComplete() {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _soilCycleComplete = true;
            xSemaphoreGive(_mutex);
        }
    }

    bool isSoilReady() {
        bool ready = false;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            ready = _soilCycleComplete;
            xSemaphoreGive(_mutex);
        }
        return ready;
    }

    // --- Климат воздуха ---
    void publishClimate(const ClimateData& value) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        _climate = value;
        xSemaphoreGive(_mutex);
    }

    ClimateData climateSnapshot() {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        const auto result = _climate;
        xSemaphoreGive(_mutex);
        return result;
    }

    bool isClimateValid() { return climateSnapshot().valid(); }
    bool isTemperatureValid() { return isClimateValid(); }
    bool isHumidityValid() { return isClimateValid(); }

    bool getClimate(float& temp, float& hum) {
        const auto data = climateSnapshot();
        temp = data.temperature;
        hum = data.humidity;
        return data.valid();
    }

    // --- Статус насоса ---
    struct LedSnapshot {
        uint8_t count = 0;
        PumpStatus current{};
        WaterReading water;
        bool pump = false, manual = false, emergency = false;
        SoilData soil[Config::MAX_ZONES]{};
        WateringPlan::Phase phase[Config::MAX_ZONES]{};
        bool dry[Config::MAX_ZONES]{};
    };

    // Состояние всех грядок и насоса на один кадр ленты.
    LedSnapshot ledSnapshot(uint64_t now) {
        LedSnapshot result;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            result.current = _guard.status(now);
            result.water = _water.snapshot(now, _plan.strictWater(now));
            result.pump = _pumpActive;
            result.manual = _plan.manualRunning();
            result.emergency = _plan.emergency();
            result.count = zoneCount();
            for (uint8_t i = 0; i < result.count; ++i) {
                result.soil[i] = _soil[i];
                result.phase[i] = _plan.phase(i, now);
                result.dry[i] = _plan.demand(i) || _soil[i].percent < _plan.settings(i).moistureStart;
            }
            xSemaphoreGive(_mutex);
        }
        return result;
    }

    bool isPumpActive() {
        bool state = false;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            state = _pumpActive;
            xSemaphoreGive(_mutex);
        }
        return state;
    }

    // --- Статус клапанов ---
    bool isValveActive(uint8_t zone) {
        bool state = false;
        if (zone < zoneCount() && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            state = _valveActive[zone];
            xSemaphoreGive(_mutex);
        }
        return state;
    }
    

private:
    friend class IrrigationManager; // Единая блокировка измерений и переключения выходов.
    friend class ValveMonitor;
    uint64_t _portDeadline = 0;
    friend class Settings;
    static constexpr EventBits_t settingsChanged = 1U << Config::MAX_ZONES;
    StaticSemaphore_t _storage{};
    StaticEventGroup_t _stopStorage{};
    EventGroupHandle_t _stops = nullptr;
    SemaphoreHandle_t _mutex = nullptr;
    std::atomic<uint8_t> _count{Config::DEFAULT_ZONES};
    WateringPlan _plan;
    SoilData _soil[Config::MAX_ZONES]{};
    bool _valveActive[Config::MAX_ZONES] = {false};
    bool _soilCycleComplete = false;
    PumpGuard _guard;
    uint32_t _generation = 0;
    WaterLevel _water;
    uint32_t _waterRevision = 0;
    ClimateData _climate;
    bool _pumpActive = false;
};
