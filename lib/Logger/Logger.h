#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include "Config.h"

class Logger {
public:
    static void begin();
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

    static void rotateHistoryIfNeeded();
};
