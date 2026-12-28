#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h> 
#include <freertos/event_groups.h>
#include "config.h"
#include "WateringPlan.h"
#include "TaskBase.h"
#include <atomic>

class SystemState {
public:
    std::atomic<bool> critical{false};
    std::atomic<bool> degraded{false};

    bool init() {
        _mutex = xSemaphoreCreateMutexStatic(&_storage);
        _stops = xEventGroupCreateStatic(&_stopStorage);
        return _mutex && _stops;
    }

    // Измерение может обновиться до следующего обхода. Запрос остановки сохраняем отдельно.
    void calibrationChanged(uint8_t zone, SoilStatus status) {
        if (zone >= Config::ZONES_COUNT) return;
        setSoil(zone, {0, status, 0});
        xEventGroupSetBits(_stops, 1U << zone);
    }

    EventBits_t waitForStops(uint32_t ms) {
        constexpr EventBits_t zones = (1U << Config::ZONES_COUNT) - 1;
        return xEventGroupWaitBits(_stops, zones, pdTRUE, pdFALSE, TaskBase::ticks(ms)) & zones;
    }

    // --- Влажность почвы ---
    void setSoil(uint8_t zone, SoilData data) {
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            const bool failed = data.status == SoilStatus::Fault &&
                                _soil[zone].status != SoilStatus::Fault;
            _soil[zone] = data;
            xSemaphoreGive(_mutex);
            if (failed) xEventGroupSetBits(_stops, 1U << zone);
        }
    }

    SoilData getSoil(uint8_t zone) {
        SoilData data;
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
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
    void setClimate(float t, float h) {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _airTemp = t;
            _airHum = h;
            _tempValid = _humValid = true;
            xSemaphoreGive(_mutex);
        }
    }

    void invalidateClimate() {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _tempValid = false;
            _humValid = false;
            xSemaphoreGive(_mutex);
        }
    }

    // Возвращает true, если оба канала валидны
    bool isClimateValid() {
        bool v = false;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            v = _tempValid && _humValid;
            xSemaphoreGive(_mutex);
        }
        return v;
    }

    bool isTemperatureValid() {
        bool v = false;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            v = _tempValid;
            xSemaphoreGive(_mutex);
        }
        return v;
    }

    bool isHumidityValid() {
        bool v = false;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            v = _humValid;
            xSemaphoreGive(_mutex);
        }
        return v;
    }

    // Возвращает статус: можно ли доверять значениям
    bool getClimate(float& temp, float& hum) {
        bool valid = false;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            temp = _airTemp;
            hum = _airHum;
            valid = _tempValid && _humValid;
            xSemaphoreGive(_mutex);
        }
        return valid;
    }

    // --- Статус насоса ---
    struct LedSnapshot {
        bool pump = false;
        SoilData soil[Config::ZONES_COUNT]{};
        WateringPlan::Phase phase[Config::ZONES_COUNT]{};
    };

    // Состояние всех грядок и насоса на один кадр ленты.
    LedSnapshot ledSnapshot(uint64_t now) {
        LedSnapshot result;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            result.pump = _pumpActive;
            for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
                result.soil[i] = _soil[i];
                result.phase[i] = _plan.phase(i, now);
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
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            state = _valveActive[zone];
            xSemaphoreGive(_mutex);
        }
        return state;
    }
    

private:
    friend class IrrigationManager; // Единая блокировка измерений и переключения выходов.
    StaticSemaphore_t _storage{};
    StaticEventGroup_t _stopStorage{};
    EventGroupHandle_t _stops = nullptr;
    SemaphoreHandle_t _mutex = nullptr;
    WateringPlan _plan;
    SoilData _soil[Config::ZONES_COUNT]{};
    bool _valveActive[Config::ZONES_COUNT] = {false};
    bool _soilCycleComplete = false;
    float _airTemp = 0.0f;
    float _airHum = 0.0f;
    bool _tempValid = false;
    bool _humValid = false;

    bool _pumpActive = false;
};
