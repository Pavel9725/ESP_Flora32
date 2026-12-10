#include "Time.h"

static uint32_t _lastMillis = 0;
static uint64_t _overflowCount = 0;

uint64_t Time::uptimeMs() {
    uint32_t now = millis();

    // Детект переполнения: millis() пошёл назад
    if (now < _lastMillis) {
        _overflowCount++;
    }
    _lastMillis = now;

    return (_overflowCount << 32) | now;
}

uint32_t Time::uptimeSec() {
    return static_cast<uint32_t>(uptimeMs() / 1000);
}