#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h> 
#include "Config.h"

class SystemState {
public:
    void init() {
        _mutex = xSemaphoreCreateMutex();
    }

    // --- Влажность почвы ---
    void setSoilMoisture(uint8_t zone, uint8_t percent) {
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _soilPercent[zone] = percent;
            xSemaphoreGive(_mutex);
        }
    }

    uint8_t getSoilMoisture(uint8_t zone) {
        uint8_t val = 0;
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            val = _soilPercent[zone];
            xSemaphoreGive(_mutex);
        }
        return val;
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
    void setTemperature(float t) {
    if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
        _airTemp = t;
        _tempValid = true;
        xSemaphoreGive(_mutex);
    }
    }

    void setHumidity(float h) {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _airHum = h;
            _humValid = true;
            xSemaphoreGive(_mutex);
        }
    }

    // Вызывается, когда ОБА канала вернули NaN N раз подряд
    void invalidateClimate() {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _tempValid = false;
            _humValid = false;
            _climateValid = false;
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
    void setPumpState(bool active) {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _pumpActive = active;
            xSemaphoreGive(_mutex);
        }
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
    void setValveState(uint8_t zone, bool active) {
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _valveActive[zone] = active;
            xSemaphoreGive(_mutex);
        }
    }

    bool isValveActive(uint8_t zone) {
        bool state = false;
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            state = _valveActive[zone];
            xSemaphoreGive(_mutex);
        }
        return state;
    }
    
    // Установка флага неисправности датчиков влажности почвы
    void setSoilFault(uint8_t zone, bool fault) {
    if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
        _soilFault[zone] = fault;
        xSemaphoreGive(_mutex);
    }
    }

    bool isSoilFault(uint8_t zone) {
        bool f = false;
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            f = _soilFault[zone];
            xSemaphoreGive(_mutex);
        }
        return f;
    }


private:
    SemaphoreHandle_t _mutex = nullptr;
    uint8_t _soilPercent[Config::ZONES_COUNT] = {0};
    bool _valveActive[Config::ZONES_COUNT] = {false};
    bool _soilFault[Config::ZONES_COUNT] = {false};
    bool _soilCycleComplete = false;
    float _airTemp = 0.0f;
    float _airHum = 0.0f;
    bool _tempValid = false;
    bool _humValid = false;
    bool _climateValid = false; 
    bool _pumpActive = false;
};
