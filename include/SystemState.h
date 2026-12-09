#pragma once
#include <Arduino.h>
#include "Config.h"

class SystemState {
public:
    void init() {
        _mutex = xSemaphoreCreateMutex();
    }

    // --- Влажность почвы (в процентах 0..100) ---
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

    // --- Климат воздуха (температура и влажность) ---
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

    // --- Задел для ручного полива (с телефона или Serial) ---
    void setManualWatering(uint8_t zone, uint32_t durationMs) {
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            _manualEndTime[zone] = (durationMs > 0) ? (millis() + durationMs) : 0;
            xSemaphoreGive(_mutex);
        }
    }

    uint32_t getManualEndTime(uint8_t zone) {
        uint32_t endTime = 0;
        if (zone < Config::ZONES_COUNT && xSemaphoreTake(_mutex, portMAX_DELAY)) {
            endTime = _manualEndTime[zone];
            xSemaphoreGive(_mutex);
        }
        return endTime;
    }

private:
    SemaphoreHandle_t _mutex = nullptr;
    uint8_t _soilPercent[Config::ZONES_COUNT] = {0};
    float _airTemp = 0.0f;
    float _airHum = 0.0f;
    bool _pumpActive = false;
    uint32_t _manualEndTime[Config::ZONES_COUNT] = {0};
};
