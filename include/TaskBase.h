#pragma once
#include <Arduino.h>

class TaskBase {
public:
    virtual ~TaskBase() = default;

    void start(const char* name, uint32_t stackSize, UBaseType_t priority, BaseType_t coreID) {
        xTaskCreatePinnedToCore(taskWrapper, name, stackSize, this, priority, &_handle, coreID);
    }

protected:
    virtual void run() = 0;

private:
    TaskHandle_t _handle = nullptr;

    static void taskWrapper(void* param) {
        static_cast<TaskBase*>(param)->run();
    }
};
