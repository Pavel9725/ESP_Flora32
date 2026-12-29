#pragma once
#include <Arduino.h>
#include "config.h"

class Logger {
public:
#if FLORA_DEBUG
    static bool begin();
    static bool healthy();
    static TaskHandle_t handle();
    static void reading(const char* text);
    static void debug(const char* tag, const char* format, ...);
    static void event(const char* eventText);

private:
    static void run(void*);
#else
    static bool begin() { return true; }
    static bool healthy() { return true; }
    static TaskHandle_t handle() { return nullptr; }
    static void reading(const char*) {}
    static void debug(const char*, const char*, ...) {}
    static void event(const char*) {}
#endif
};
