#include "IrrigationManager.h"
#include "Logger.h"
#include "SystemTime.h"

IrrigationManager::IrrigationManager(SystemState& state) : _state(state) {}

void IrrigationManager::begin() {
    pinMode(Config::PUMP_PIN, OUTPUT);
    digitalWrite(Config::PUMP_PIN, LOW);

    for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
        pinMode(Config::VALVE_PINS[i], OUTPUT);
        digitalWrite(Config::VALVE_PINS[i], LOW);
    }
}

// Вызывается только задачей полива под мьютексом состояния. Здесь нет доступа к Flash.
void IrrigationManager::apply(const WateringPlan::Change& change) {
    using Action = WateringPlan::Action;
    const auto zone = change.zone;
    switch (change.action) {
        case Action::Open:
            digitalWrite(Config::VALVE_PINS[zone], HIGH);
            _state._valveActive[zone] = true;
            break;
        case Action::Start:
            digitalWrite(Config::PUMP_PIN, HIGH);
            _state._pumpActive = true;
            break;
        case Action::Stop:
            digitalWrite(Config::PUMP_PIN, LOW);
            digitalWrite(Config::VALVE_PINS[zone], LOW);
            _state._pumpActive = false;
            _state._valveActive[zone] = false;
            break;
        case Action::Idle: break;
    }
}

void IrrigationManager::report(const WateringPlan::Change& change, bool wasRunning) {
    using Action = WateringPlan::Action;
    using Reason = WateringPlan::Reason;
    char msg[168];
    if (change.action == Action::Start) {
        snprintf(msg, sizeof(msg), "Зона %u: полив начался; влажность %u%%",
                 change.zone + 1, change.moisture);
    } else if (change.action == Action::Stop) {
        const char* reason = "ошибка датчика";
        switch (change.reason) {
            case Reason::Wet: reason = "цель достигнута"; break;
            case Reason::Timeout: reason = "тайм-аут"; break;
            case Reason::Stale: reason = "замер устарел"; break;
            case Reason::Calibration: reason = "калибровка"; break;
            default: break;
        }
        if (wasRunning) {
            snprintf(msg, sizeof(msg), "Зона %u: полив завершён; %llu мс; %s; пауза %lu мин",
                     change.zone + 1, (unsigned long long)change.duration, reason,
                     (unsigned long)(Config::WATERING_COOLDOWN / 60000));
        } else {
            snprintf(msg, sizeof(msg), "Зона %u: запуск отменён; %s", change.zone + 1, reason);
        }
    } else return;
    Logger::event(msg);
}

void IrrigationManager::run() {
    uint32_t delayMs = 0;
    while (true) {
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        const EventBits_t stops = _state.waitForStops(delayMs);
        if (!_state.isSoilReady()) {
            delayMs = 500;
            continue;
        }
        xSemaphoreTake(_state._mutex, portMAX_DELAY);
        const bool wasRunning = _state._pumpActive;
        const auto change = _state._plan.step(SystemTime::uptimeMs(), _state._soil, stops);
        apply(change);
        delayMs = _state._plan.waitMs(SystemTime::uptimeMs(), _state._soil);
        xSemaphoreGive(_state._mutex);
        report(change, wasRunning);
    }
}
