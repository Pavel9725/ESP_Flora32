#pragma once
#include "config.h"

enum class SoilStatus : uint8_t { Waiting, Uncalibrated, Calibrating, Fault, Valid, Stale };

struct SoilData {
    uint8_t percent = 0;
    SoilStatus status = SoilStatus::Waiting;
    uint64_t sampledAt = 0;

    SoilStatus at(uint64_t now) const {
        if (status == SoilStatus::Valid && now >= sampledAt &&
            now - sampledAt >= Config::SOIL_MAX_AGE_MS) return SoilStatus::Stale;
        return status;
    }
};

// Единственный активный клапан. Время работы насоса учитывается отдельно.
class WateringPlan {
public:
    static constexpr uint8_t none = Config::ZONES_COUNT;
    enum class Phase { Ready, Opening, Watering, Soaking };

    Phase phase(uint8_t zone, uint64_t now) const {
        if (zone >= none) return Phase::Ready;
        if (zone == active) return running ? Phase::Watering : Phase::Opening;
        return now < available[zone] ? Phase::Soaking : Phase::Ready;
    }

    enum class Action { Idle, Open, Start, Stop };
    enum class Reason { Normal, Wet, Timeout, Sensor, Stale, Calibration };
    struct Change {
        Action action;
        uint8_t zone;
        Reason reason = Reason::Normal;
        uint64_t duration = 0;
        uint8_t moisture = 0;
    };

    Change step(uint64_t now, const SoilData* data, uint32_t stops) {
        if (active == none) {
            if (now >= switchAfter) {
                for (uint8_t offset = 0; offset < none; ++offset) {
                    const uint8_t i = (next + offset) % none;
                    if ((stops & (1U << i)) || now < available[i] ||
                        data[i].at(now) != SoilStatus::Valid ||
                        data[i].percent >= Config::MOISTURE_START_PERCENT) continue;
                    active = i;
                    next = (i + 1) % none;
                    openedAt = now;
                    return {Action::Open, i};
                }
            }
            return {Action::Idle, none};
        }

        const uint8_t i = active;
        const auto status = data[i].at(now);
        Reason reason = Reason::Normal;
        if (status == SoilStatus::Fault) reason = Reason::Sensor;
        else if ((stops & (1U << i)) || status == SoilStatus::Calibrating ||
            status == SoilStatus::Uncalibrated) reason = Reason::Calibration;
        else if (status == SoilStatus::Stale) reason = Reason::Stale;
        else if (status != SoilStatus::Valid) reason = Reason::Sensor;
        else if (data[i].percent >= Config::MOISTURE_STOP_PERCENT) reason = Reason::Wet;
        else if (running && now - pumpAt >= Config::MAX_WATERING_MS) reason = Reason::Timeout;

        if (reason != Reason::Normal) {
            const uint64_t duration = running ? now - pumpAt : 0;
            if (running) available[i] = now + Config::WATERING_COOLDOWN;
            switchAfter = now + Config::ZONE_SWITCH_DELAY_MS;
            active = none;
            running = false;
            return {Action::Stop, i, reason, duration, data[i].percent};
        }
        if (!running && now - openedAt >= Config::PUMP_START_DELAY_MS) {
            running = true;
            pumpAt = now;
            return {Action::Start, i, Reason::Normal, 0, data[i].percent};
        }
        return {Action::Idle, i};
    }

    uint32_t waitMs(uint64_t now, const SoilData* data) const {
        uint64_t deadline = now + Config::IRRIG_CHECK_INTERVAL_MS;
        if (active != none) {
            const auto limit = running ? pumpAt + Config::MAX_WATERING_MS
                                       : openedAt + Config::PUMP_START_DELAY_MS;
            const auto expiry = data[active].sampledAt + Config::SOIL_MAX_AGE_MS;
            if (limit < deadline) deadline = limit;
            if (expiry < deadline) deadline = expiry;
        } else if (switchAfter > now && switchAfter < deadline) {
            deadline = switchAfter;
        }
        return deadline > now ? static_cast<uint32_t>(deadline - now) : 1;
    }

private:
    uint8_t active = none, next = 0;
    bool running = false;
    uint64_t openedAt = 0, pumpAt = 0, switchAfter = 0;
    uint64_t available[Config::ZONES_COUNT]{};
};
