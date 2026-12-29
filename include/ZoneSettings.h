#pragma once

#include <stdint.h>

enum class Algorithm : uint8_t { Continuous, Pulse };

struct ZoneSettings {
    static constexpr uint32_t MAX_CONTINUOUS_MS = 300000; // Верхний предел одной подачи, 5 минут

    bool enabled = false;

    uint8_t moistureStart = 40; // Начать при влажности ниже порога, %
    uint8_t moistureEnd   = 70; // Остановить при достижении порога, %

    uint32_t maxWateringMs = 120000; // Максимальная продолжительность полива в миллисекундах
    uint32_t cooldownMs    = 600000; // Время впитывания воды в миллисекундах после полива

    uint8_t maxFailedAttempts = 3; // Максимальное количество неудачных попыток полива подряд
    uint8_t minMoistureGain = 5; // Минимальный прирост после впитывания, в процентных пунктах

    uint32_t maxCycleWateringMs = 600000; // Суммарное время полива за цикл восстановления влажности
    Algorithm algorithm = Algorithm::Continuous;
    uint32_t pulseMs = 30000;

    uint32_t deliveryLimit() const {
        return algorithm == Algorithm::Pulse ? pulseMs : maxWateringMs;
    }
};

inline bool validate(const ZoneSettings& settings) {
    if (settings.moistureStart == 0 || settings.moistureStart >= settings.moistureEnd) return false;
    if (settings.moistureEnd > 100) return false;
    if (settings.maxWateringMs == 0 || settings.maxWateringMs > ZoneSettings::MAX_CONTINUOUS_MS)
        return false;
    if (settings.algorithm != Algorithm::Pulse && settings.algorithm != Algorithm::Continuous) return false;
    if (!settings.pulseMs || settings.pulseMs > ZoneSettings::MAX_CONTINUOUS_MS ||
        (settings.algorithm == Algorithm::Pulse && settings.pulseMs > settings.maxWateringMs)) return false;
    if (settings.cooldownMs == 0) return false;
    if (settings.maxFailedAttempts == 0) return false;
    if (settings.minMoistureGain == 0 || settings.minMoistureGain > 100) return false;
    if (settings.maxCycleWateringMs < settings.maxWateringMs) return false;
    return true;
}
