#pragma once
#include "config.h"

struct WaterSettings {
    uint32_t emptyMm = 0, fullMm = 0;
    uint32_t warning = 30, stop = 10, resume = 20;

    bool valid() const {
        return fullMm > 0 && fullMm < emptyMm && emptyMm <= 65535 &&
               stop > 0 && stop < resume && resume < 100 &&
               warning > stop && warning <= 100;
    }
};

enum class WaterStatus { Unconfigured, Waiting, NoEcho, OutOfRange, Stale, Low, Warning, Normal };

struct WaterReading {
    WaterStatus status = WaterStatus::Unconfigured;
    uint32_t distanceMm = 0;
    uint32_t percent = 0;
    uint64_t sampledAt = 0;

    bool allowed() const { return status == WaterStatus::Normal || status == WaterStatus::Warning; }
    bool valid() const { return allowed() || status == WaterStatus::Low; }
    uint64_t expiry(bool active) const {
        return sampledAt + (active ? Config::WATER_ACTIVE_MAX_AGE_MS : Config::WATER_IDLE_MAX_AGE_MS);
    }
    const char* name() const {
        switch (status) {
            case WaterStatus::Unconfigured: return "UNCONFIGURED";
            case WaterStatus::Waiting: return "WAITING";
            case WaterStatus::NoEcho: return "NO_ECHO";
            case WaterStatus::OutOfRange: return "OUT_OF_RANGE";
            case WaterStatus::Stale: return "STALE";
            case WaterStatus::Low: return "LOW";
            case WaterStatus::Warning: return "WARNING";
            case WaterStatus::Normal: return "NORMAL";
        }
        return "ERROR";
    }
};

class WaterLevel {
    WaterSettings cfg;
    WaterReading reading;
public:
    const WaterSettings& settings() const { return cfg; }
    void configure(const WaterSettings& value) {
        cfg = value;
        reading = {};
        if (cfg.valid()) reading.status = WaterStatus::Waiting;
    }

    WaterReading snapshot(uint64_t now, bool active) const {
        auto result = reading;
        if (result.valid() && now >= result.expiry(active)) result.status = WaterStatus::Stale;
        return result;
    }

    bool expire(uint64_t now, bool active) {
        if (reading.valid() && now >= reading.expiry(active)) {
            reading.status = WaterStatus::Stale;
            return true;
        }
        return false;
    }

    // Нулевое расстояние — отсутствие достоверного эха.
    WaterReading observe(uint32_t mm, uint64_t now, bool active) {
        const bool allowed = snapshot(now, active).allowed();
        reading = {WaterStatus::Unconfigured, mm, 0, now};
        if (!cfg.valid() && mm) return reading;
        if (!mm) reading.status = WaterStatus::NoEcho;
        else if (mm < cfg.fullMm || mm > cfg.emptyMm) reading.status = WaterStatus::OutOfRange;
        else {
            const auto span = cfg.emptyMm - cfg.fullMm;
            const auto scaled = (cfg.emptyMm - mm) * 100U;
            reading.percent = (scaled + span / 2) / span;
            // Порог проверяем до округления. После отказа требуется строго больше resume.
            if (scaled <= (allowed ? cfg.stop : cfg.resume) * span) reading.status = WaterStatus::Low;
            else if (scaled <= cfg.warning * span) reading.status = WaterStatus::Warning;
            else reading.status = WaterStatus::Normal;
        }
        return reading;
    }
};
