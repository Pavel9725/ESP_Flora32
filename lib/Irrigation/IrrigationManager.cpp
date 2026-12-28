#include "IrrigationManager.h"
#include "Logger.h"

IrrigationManager::IrrigationManager(SystemState& state) : _state(state) {}

void IrrigationManager::begin() {
    pinMode(Config::PUMP_PIN, OUTPUT);
    digitalWrite(Config::PUMP_PIN, LOW);

    for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
        pinMode(Config::VALVE_PINS[i], OUTPUT);
        digitalWrite(Config::VALVE_PINS[i], LOW);
    }
    Logger::debug("IRRIG", "Насос и %d клапан-а/ов инициализированы (состояние: ВЫКЛ).", Config::ZONES_COUNT);
}

void IrrigationManager::setValve(uint8_t zone, bool open, const char* reason) {
    if (_valveOpen[zone] != open) {
        // Exclude the closing valve before deciding whether the pump can run.
        _valveOpen[zone] = open;
        if (!open) updatePump(false);
        digitalWrite(Config::VALVE_PINS[zone], open ? HIGH : LOW);
        if (open) _valveOpenedAt[zone] = millis();
        _state.setValveState(zone, open);

        char eventMsg[120];
        snprintf(eventMsg, sizeof(eventMsg), "Зона %d;Клапан %s;%s",
                 zone + 1, open ? "ОТКРЫТ" : "ЗАКРЫТ", reason);
        Logger::event(eventMsg);
    }
}

void IrrigationManager::updatePump(bool allowStart) {
    const uint32_t now = millis();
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

    while (true) {
        // Ждём первого реального замера датчиков почвы
        if (!_state.isSoilReady()) {
            waitMs(500);
            continue;
        }

        uint32_t now = millis();

        for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
            
            // БЕЗОПАСНОСТЬ: проверяем датчик ДО любых действий с клапаном
            const auto soil = _state.getSoil(i);
            if (soil.fault) {
                if (_valveOpen[i]) {
                    setValve(i, false, "Датчик неисправен — аварийное закрытие");
                    _lastWatered[i] = millis();
                }
                continue;  // пропускаем зону полностью
            }

            uint8_t moisture = soil.percent;

            if (_valveOpen[i]) {
                uint32_t elapsed = now - _wateringStart[i];
                bool wetEnough = moisture >= Config::MOISTURE_STOP_PERCENT;
                bool timeout   = elapsed >= Config::MAX_WATERING_MS;

                if (wetEnough) {
                    char reason[128];
                    snprintf(reason, sizeof(reason), "Достигнута влажность %d%% (за %lu сек)", moisture, elapsed / 1000);
                    setValve(i, false, reason);
                    _lastWatered[i] = now;
                } else if (timeout) {
                    char reason[128];
                    snprintf(reason, sizeof(reason), "АВАРИЙНЫЙ ТАЙМАУТ (%lu сек), влажность %d%%", elapsed / 1000, moisture);
                    setValve(i, false, reason);
                    _lastWatered[i] = now;
                } else {
                    Logger::debug("IRRIG", "Зона %d поливается (%lu/%lu сек), влажность: %d%%",
                                  i + 1, elapsed / 1000, Config::MAX_WATERING_MS / 1000, moisture);
                }
            } else {
                bool tooDry = moisture < Config::MOISTURE_START_PERCENT;
                bool cooled = (_lastWatered[i] == 0) || ((now - _lastWatered[i]) >= Config::WATERING_COOLDOWN);

                if (tooDry && cooled) {
                    char reason[128];
                    snprintf(reason, sizeof(reason), "Низкая влажность: %d%% (порог %d%%)", moisture, Config::MOISTURE_START_PERCENT);
                    setValve(i, true, reason);
                    _wateringStart[i] = now;
                } else if (tooDry && !cooled) {
                    uint32_t waitLeft = (Config::WATERING_COOLDOWN - (now - _lastWatered[i])) / 1000;
                    Logger::debug("IRRIG", "Зона %d сухая (%d%%), пауза впитывания (осталось %lu сек)",
                                  i + 1, moisture, waitLeft);
                }
            }
        }

        updatePump(true);
        uint32_t delayMs = Config::IRRIG_CHECK_INTERVAL_MS;
        if (!_state.isPumpActive()) {
            const uint32_t checkAt = millis();
            for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
                if (!_valveOpen[i]) continue;
                const uint32_t age = checkAt - _valveOpenedAt[i];
                const uint32_t left = age < Config::PUMP_START_DELAY_MS
                    ? Config::PUMP_START_DELAY_MS - age : 1;
                if (left < delayMs) delayMs = left;
            }
        }
        waitMs(delayMs);
    }
}
