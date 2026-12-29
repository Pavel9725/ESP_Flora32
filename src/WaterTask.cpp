#include "WaterTask.h"
#include "SystemTime.h"
#include "Logger.h"

namespace {
constexpr int trig = Config::WATER_TRIG_PIN, echo = Config::WATER_ECHO_PIN;
constexpr bool available(int pin) {
    // Свободные выводы ESP32-WROOM-32 в текущей конфигурации.
    return pin == 16 || pin == 17 || pin == 35 || pin == 36 || pin == 39 ||
           (!FLORA_PROTOTYPE && (pin == 19 || pin == 23 || pin == 32 || pin == 33));
}
static_assert((trig == -1 && echo == -1) ||
              (available(trig) && trig <= 33 && available(echo) && trig != echo),
              "Check ultrasonic GPIO assignment");

uint32_t measureMm() {
    if (!WaterTask::connected) return 0;
    if (digitalRead(echo)) return 0;
    digitalWrite(trig, HIGH);
    delayMicroseconds(12);
    digitalWrite(trig, LOW);
    const auto us = pulseIn(echo, HIGH, Config::WATER_ECHO_TIMEOUT_US);
    return (us * 10U + 29U) / 58U;
}
}

void WaterTask::run() {
    pinMode(trig, OUTPUT);
    digitalWrite(trig, LOW);
    pinMode(echo, INPUT);
    bool previousActive = false;
    uint32_t revision = 0;
    uint64_t deadline = 0;
    for (;;) {
        const auto now = SystemTime::uptimeMs();
        const auto tank = state_.tank(now);
        if (now >= deadline || revision != tank.revision || previousActive != tank.active) {
            revision = tank.revision;
            previousActive = tank.active;
            deadline = now + (tank.active ? Config::WATER_ACTIVE_MS : Config::WATER_IDLE_MS);
            const auto mm = measureMm();
            state_.publishDistance(revision, mm, SystemTime::uptimeMs());
            const auto current = state_.tank(SystemTime::uptimeMs());
            Logger::debug("WATER", "distance_mm=%lu valid=%u status=%s", mm,
                          current.reading.valid(), current.reading.name());
        }
        waitMs(50);
    }
}
