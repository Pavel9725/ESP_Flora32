#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include "config.h"

class Logger {
public:
    static bool begin();
    static bool healthy();
    static TaskHandle_t handle();
    static void reading(const char* text);
    static void debug(const char* tag, const char* format, ...);
    static void event(const char* eventText);

    static String getDebugLogs();
    static String getWateringHistory();
    static void clearHistory();

private:
    static SemaphoreHandle_t _mutex;
    static String _ramBuffer[Config::RAM_LOG_LINES];
    static size_t _ramHead;
    static bool _fsReady;

    static void run(void*);
    static void append(uint64_t ms, const char* text);
    static void rotateHistoryIfNeeded();
};
