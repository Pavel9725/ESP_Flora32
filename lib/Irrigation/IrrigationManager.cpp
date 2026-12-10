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
        _valveOpen[zone] = open;
        
         if (open) {
            _valveOpenedAt[zone] = millis();   // ← запомнили момент открытия
        }

        digitalWrite(Config::VALVE_PINS[zone], open ? HIGH : LOW);
        _state.setValveState(zone, open);

        char eventMsg[120];
        snprintf(eventMsg, sizeof(eventMsg), "Зона %d;Клапан %s;%s",
                 zone + 1, open ? "ОТКРЫТ" : "ЗАКРЫТ", reason);
        Logger::event(eventMsg);
    }
}

void IrrigationManager::updatePump() {
    uint32_t now = millis();
    bool anyOpen = false;
    bool anyReadyToStart = false;   // есть клапан, открытый достаточно давно

    for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
        if (_valveOpen[i]) {
            anyOpen = true;
            if (now - _valveOpenedAt[i] >= Config::PUMP_START_DELAY_MS) {
                anyReadyToStart = true;
            }
        }
    }

    bool currentlyOn = _state.isPumpActive();
    bool shouldRun;

    if (currentlyOn) {
        // Насос уже качает — держим, пока есть хоть один открытый клапан
        shouldRun = anyOpen;
    } else {
        // Насос выключен — запускаем только когда клапан успел открыться
        shouldRun = anyReadyToStart;
    }

    if (shouldRun != currentlyOn) {
        digitalWrite(Config::PUMP_PIN, shouldRun ? HIGH : LOW);
        _state.setPumpState(shouldRun);
        Logger::debug("IRRIG", "Насос: %s (открыто клапанов: %d)",
                      shouldRun ? "ВКЛЮЧЕН" : "ВЫКЛЮЧЕН",
                      (int)anyOpen);
    }
}

void IrrigationManager::run() {
    Logger::debug("IRRIG", "Задача управления поливом запущена на ядре %d", xPortGetCoreID());

    while (true) {
        // Ждём первого реального замера датчиков почвы, чтобы не сработать по стартовым нулям
        if (!_state.isSoilReady()) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        uint32_t now = millis();

        for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
            uint8_t moisture = _state.getSoilMoisture(i);

            if (_valveOpen[i]) {
                uint32_t elapsed = now - _wateringStart[i];

            // БЕЗОПАСНОСТЬ: неисправный датчик — не поливаем, клапан закрываем
            if (_state.isSoilFault(i)) {
                if (_valveOpen[i]) {
                    setValve(i, false, "Датчик неисправен — аварийное закрытие");
                    _lastWatered[i] = millis();  // пауза перед следующей попыткой
                }
                continue;  // пропускаем принятие решений по этой зоне
            }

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

        updatePump();
        vTaskDelay(pdMS_TO_TICKS(Config::IRRIG_CHECK_INTERVAL_MS));
    }
}
