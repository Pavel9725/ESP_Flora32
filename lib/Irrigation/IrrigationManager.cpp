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

void IrrigationManager::setValve(uint8_t zone, bool open, const char* reason) {
    if (_valveOpen[zone] != open) {
        // Exclude the closing valve before deciding whether the pump can run.
        _valveOpen[zone] = open;
        if (!open) updatePump(false);
        digitalWrite(Config::VALVE_PINS[zone], open ? HIGH : LOW);
        const uint64_t changedAt = SystemTime::uptimeMs();
        _state.setValveState(zone, open);

        char eventMsg[160];
        if (open) {
            _valveOpenedAt[zone] = changedAt;
            snprintf(eventMsg, sizeof(eventMsg), "Зона %u: полив начался; %s", zone + 1, reason);
        } else {
            _lastWatered[zone] = changedAt;
            const uint64_t seconds = (changedAt - _valveOpenedAt[zone]) / 1000;
            snprintf(eventMsg, sizeof(eventMsg),
                     "Зона %u: полив завершён; %llu с; %s; пауза %lu мин",
                     zone + 1, (unsigned long long)seconds, reason,
                     (unsigned long)(Config::WATERING_COOLDOWN / 60000));
        }
        Logger::event(eventMsg);
    }
}

void IrrigationManager::updatePump(bool allowStart) {
    const uint64_t now = SystemTime::uptimeMs();
    bool ready = false;
    for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
        if (_valveOpen[i] && now - _valveOpenedAt[i] >= Config::PUMP_START_DELAY_MS) {
            ready = true;
            break;
        }
    }
    const bool running = _state.isPumpActive();
    if (ready == running || (ready && !allowStart)) return;
    digitalWrite(Config::PUMP_PIN, ready ? HIGH : LOW);
    _state.setPumpState(ready);
}

void IrrigationManager::run() {
    Logger::debug("IRRIG", "Задача управления поливом запущена на ядре %d", xPortGetCoreID());

    uint32_t delayMs = 0;
    while (true) {
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        const EventBits_t stops = _state.waitForStops(delayMs);
        if (!_state.isSoilReady()) {
            delayMs = 500;
            continue;
        }

        for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
            if (stops & (1U << i)) {
                setValve(i, false, "изменение калибровки");
                continue;
            }
            const auto soil = _state.getSoil(i);
            if (soil.fault) {
                setValve(i, false, "нет достоверных данных");
                continue;
            }

            const uint64_t now = SystemTime::uptimeMs();
            char reason[80];
            if (_valveOpen[i]) {
                const bool wet = soil.percent >= Config::MOISTURE_STOP_PERCENT;
                const bool timeout = now - _valveOpenedAt[i] >= Config::MAX_WATERING_MS;
                if (wet || timeout) {
                    snprintf(reason, sizeof(reason), "%s, влажность %u%%",
                             wet ? "цель достигнута" : "тайм-аут", soil.percent);
                    setValve(i, false, reason);
                }
            } else if (soil.percent < Config::MOISTURE_START_PERCENT &&
                       (!_lastWatered[i] || now - _lastWatered[i] >= Config::WATERING_COOLDOWN)) {
                snprintf(reason, sizeof(reason), "влажность %u%%", soil.percent);
                setValve(i, true, reason);
            }
        }

        updatePump(true);
        delayMs = Config::IRRIG_CHECK_INTERVAL_MS;
        if (!_state.isPumpActive()) {
            const uint64_t checkAt = SystemTime::uptimeMs();
            for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
                if (!_valveOpen[i]) continue;
                const uint64_t age = checkAt - _valveOpenedAt[i];
                const uint64_t left = age < Config::PUMP_START_DELAY_MS
                    ? Config::PUMP_START_DELAY_MS - age : 1;
                if (left < delayMs) delayMs = static_cast<uint32_t>(left);
            }
        }
    }
}
