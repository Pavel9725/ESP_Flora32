#pragma once
#include <Wire.h>
#include "TaskBase.h"
#include "config.h"

// Общая блокировка только на время обмена. Не удерживать во время преобразования.
class I2cBus {
    static SemaphoreHandle_t mutex() {
        static StaticSemaphore_t storage;
        static auto handle = xSemaphoreCreateMutexStatic(&storage);
        return handle;
    }
    bool locked = false;
public:
    I2cBus() {
        locked = xSemaphoreTake(mutex(), TaskBase::ticks(Config::I2C_TIMEOUT_MS)) == pdTRUE;
        static bool ready = false;
        if (locked && !ready) {
            ready = Wire.begin(Config::I2C_SDA, Config::I2C_SCL, Config::I2C_HZ);
            if (ready) Wire.setTimeOut(Config::I2C_TIMEOUT_MS);
            else {
                xSemaphoreGive(mutex());
                locked = false;
            }
        }
    }
    ~I2cBus() { if (locked) xSemaphoreGive(mutex()); }
    I2cBus(const I2cBus&) = delete;
    I2cBus& operator=(const I2cBus&) = delete;
    explicit operator bool() const { return locked; }
};
