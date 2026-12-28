#include "StatusLed.h"
#include "Logger.h"

StatusLed::StatusLed(SystemState& state)
    : _state(state), _strip(Config::LED_COUNT, Config::LED_PIN, NEO_GRB + NEO_KHZ800) {}

void StatusLed::begin() {
    _strip.begin();
    _strip.setBrightness(Config::LED_BRIGHTNESS);
    _strip.clear();
    _strip.show();
    Logger::debug("LED", "Адресная лента инициализирована (пин %d, диодов: %d).", Config::LED_PIN, Config::LED_COUNT);
}

void StatusLed::run() {
    Logger::debug("LED", "Задача индикации запущена на ядре %d", xPortGetCoreID());

    while (true) {
        _blinkState = !_blinkState; // Переключаем фазу мигания каждые 250 мс

        // 0-й светодиод: Статус системы (ровный зелёный — система работает штатно)
        _strip.setPixelColor(0, _strip.Color(0, 255, 0));

        // 1-й светодиод: Статус насоса (синий — качает, выкл — стоит)
        if (_state.isPumpActive()) {
            _strip.setPixelColor(1, _strip.Color(0, 100, 255));
        } else {
            _strip.setPixelColor(1, _strip.Color(0, 0, 0));
        }

        // Светодиоды 2..5: Состояние грядок 1..4
        for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
            uint8_t ledIndex = i + 2;

            if (!_state.isSoilReady()) {
                // Пока нет первого замера — тусклый белый
                _strip.setPixelColor(ledIndex, _strip.Color(50, 50, 50));
                continue;
            }
            
            //датчик неисправен — красный мигающий
            const auto soil = _state.getSoil(i);
            if (soil.fault) {
                _strip.setPixelColor(ledIndex, _blinkState ? _strip.Color(255, 0, 0) : _strip.Color(40, 0, 0));
                continue;
            }   

            if (_state.isValveActive(i)) {
                // Идёт полив: мигающий ярко-синий
                _strip.setPixelColor(ledIndex, _blinkState ? _strip.Color(0, 120, 255) : _strip.Color(0, 10, 40));
            } else {
                uint8_t moisture = soil.percent;
                if (moisture < Config::MOISTURE_START_PERCENT) {
                    // Сухо, но полив ещё не начался (пауза впитывания): жёлтый
                    _strip.setPixelColor(ledIndex, _strip.Color(255, 160, 0));
                } else {
                    // Влажность в норме: зелёный
                    _strip.setPixelColor(ledIndex, _strip.Color(0, 255, 0));
                }
            }
        }

        _strip.show();
        waitMs(Config::LED_UPDATE_MS);
    }
}
