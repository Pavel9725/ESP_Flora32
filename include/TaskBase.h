#pragma once
#include <Arduino.h>
#include <esp_task_wdt.h>

class TaskBase {
public:
    virtual ~TaskBase() = default;

    bool start(const char* name, uint32_t stackSize, UBaseType_t priority, BaseType_t coreID) {
        return xTaskCreatePinnedToCore(taskWrapper, name, stackSize, this, priority,
                                       &_handle, coreID) == pdPASS;
    }

    TaskHandle_t handle() const { return _handle; }

    static TickType_t ticks(uint32_t ms) {
        const TickType_t value = pdMS_TO_TICKS(ms);
        return ms && !value ? 1 : value;
    }

protected:
    // Keep long scheduled waits below the ESP32 task watchdog timeout.
    static void waitMs(uint32_t ms) {
        while (ms) {
            ESP_ERROR_CHECK(esp_task_wdt_reset());
            const uint32_t part = ms > 1000 ? 1000 : ms;
            vTaskDelay(ticks(part));
            ms -= part;
        }
    }

    virtual void run() = 0;

private:
    TaskHandle_t _handle = nullptr;

    static void taskWrapper(void* param) {
        ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
        static_cast<TaskBase*>(param)->run();
    }
};
