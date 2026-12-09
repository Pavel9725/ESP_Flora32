#pragma once
#include <Arduino.h>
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
            _soilReady = true;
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

    bool isSoilReady() {
        bool ready = false;
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            ready = _soilReady;
            xSemaphoreGive(_mutex);
        }
        return ready;
    }

    // --- Климат воздуха ---
    void setClimate(float temp, float hum) {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _airTemp = temp;
            _airHum = hum;
            xSemaphoreGive(_mutex);
        }
    }

    void getClimate(float& temp, float& hum) {
        if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
            temp = _airTemp;
            hum = _airHum;
            xSemaphoreGive(_mutex);
        }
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


private:
    SemaphoreHandle_t _mutex = nullptr;
    uint8_t _soilPercent[Config::ZONES_COUNT] = {0};
    bool _valveActive[Config::ZONES_COUNT] = {false};
    bool _soilReady = false;
    float _airTemp = 0.0f;
    float _airHum = 0.0f;
    bool _pumpActive = false;
};
