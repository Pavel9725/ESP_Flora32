#include "StatusLed.h"
#include "Logger.h"
#include "SystemTime.h"

StatusLed::StatusLed(SystemState& state)
    : _state(state), _strip(Config::LED_COUNT, Config::LED_PIN, NEO_GRB + NEO_KHZ800) {}

void StatusLed::begin() {
    _strip.begin();
    _strip.setBrightness(Config::LED_BRIGHTNESS);
    _strip.clear();
    _strip.show();
}

void StatusLed::showCritical() {
    _strip.clear();
    _strip.setPixelColor(0, _strip.Color(255, 0, 0));
    _strip.show();
}

void StatusLed::run() {
    static_assert(Config::LED_COUNT >= Config::ZONES_COUNT + 2, "Missing zone LEDs");
    while (true) {
        if (_state.critical) {
            showCritical();
            waitMs(Config::LED_UPDATE_MS);
            continue;
        }
        _blinkState = !_blinkState;
        const uint32_t red = _strip.Color(255, 0, 0);
        const uint32_t blinkingRed = _blinkState ? red : _strip.Color(30, 0, 0);
        const uint32_t blue = _strip.Color(0, 0, 255);
        const uint32_t blinkingBlue = _blinkState ? blue : 0;
        const uint32_t purple = _strip.Color(160, 0, 255);
        const uint32_t yellow = _strip.Color(255, 160, 0);
        const uint32_t green = _strip.Color(0, 255, 0);
        const uint32_t white = _strip.Color(50, 50, 50);
        bool fault = false, missing = false, editing = false;
        const auto now = SystemTime::uptimeMs();
        const auto frame = _state.ledSnapshot(now);
        _strip.setPixelColor(1, frame.pump ? _strip.Color(0, 100, 255) : 0);
        for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
            const auto& soil = frame.soil[i];
            uint32_t color = white;
            switch (soil.at(now)) {
                case SoilStatus::Waiting: break;
                case SoilStatus::Calibrating: editing = true; color = purple; break;
                case SoilStatus::Uncalibrated: missing = true; color = red; break;
                case SoilStatus::Stale: fault = true; color = blinkingRed; break;
                case SoilStatus::Fault: fault = true; color = red; break;
                case SoilStatus::Valid:
                    switch (frame.phase[i]) {
                        case WateringPlan::Phase::Watering: color = blue; break;
                        case WateringPlan::Phase::Soaking:
                            // Пауза запрещает повторный запуск, но влажная грядка уже в норме.
                            color = soil.percent < Config::MOISTURE_START_PERCENT ? blinkingBlue : green;
                            break;
                        case WateringPlan::Phase::Opening: color = yellow; break;
                        case WateringPlan::Phase::Ready:
                            color = soil.percent < Config::MOISTURE_START_PERCENT ? yellow : green;
                            break;
                    }
                    break;
            }
            _strip.setPixelColor(i + 2, color);
        }
        const bool warning = _state.degraded || !Logger::healthy() || !_state.isClimateValid();
        const auto system = !_state.isSoilReady() ? white :
                            fault ? blinkingRed : warning ? _strip.Color(255, 55, 0) :
                            editing ? purple : missing ? yellow : green;
        _strip.setPixelColor(0, system);
        _strip.show();
        waitMs(Config::LED_UPDATE_MS);
    }
}
