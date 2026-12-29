#include "StatusLed.h"
#include "Logger.h"
#include "ZoneIndicator.h"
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
    using Light = ZoneIndicator::Light;
    const auto red = _strip.Color(255, 0, 0);
    const auto blue = _strip.Color(0, 0, 255);
    const auto green = _strip.Color(0, 255, 0);
    const auto yellow = _strip.Color(255, 160, 0);
    const auto purple = _strip.Color(160, 0, 255);
    const auto white = _strip.Color(50, 50, 50);
    while (true) {
        const auto now = SystemTime::uptimeMs();
        const bool blink = (now / 500) % 2;
        const bool fast = (now / 100) % 2;
        _strip.clear();
        if (_state.critical) {
            _strip.setPixelColor(0, blink ? red : 0);
            _strip.show();
            waitMs(Config::LED_UPDATE_MS);
            continue;
        }
        const auto frame = _state.ledSnapshot(now);
        const auto climate = _state.climateSnapshot();
        const auto& pump = frame.current;
        const auto pumpColor = pump.fault == PumpFault::OffCurrent ? (fast ? red : 0) :
            pump.locked ? red :
            pump.fault == PumpFault::Meter || pump.fault == PumpFault::Unconfigured ? purple :
            !frame.water.valid() ? (blink ? purple : 0) :
            !frame.water.allowed() ? (blink ? yellow : 0) :
            now < pump.retryAt ? (blink ? _strip.Color(255, 55, 0) : 0) :
            frame.pump ? blue : frame.water.status == WaterStatus::Warning ? yellow : 0;
        _strip.setPixelColor(FLORA_PROTOTYPE ? 1 : 2, pumpColor);
#if !FLORA_PROTOTYPE
        using Link = SystemState::Link;
        const auto link = _state.link.load();
        _strip.setPixelColor(1, link == Link::Offline ? red :
                                link == Link::Wifi ? yellow : (blink ? blue : 0));
        using Status = ClimateData::Status;
        switch (climate.status) {
            case Status::Starting: _strip.setPixelColor(3, white); break;
            case Status::Valid: _strip.setPixelColor(3, green); break;
            case Status::Error: _strip.setPixelColor(3, yellow); break;
            case Status::Fault: _strip.setPixelColor(3, red); break;
            case Status::Recovering: _strip.setPixelColor(3, blink ? red : 0); break;
        }
#endif
        bool fault = false;
        for (uint8_t i = 0; i < frame.count; ++i) {
            uint32_t color = 0;
            switch (ZoneIndicator::select(frame.soil[i], frame.phase[i], frame.dry[i], now)) {
                case Light::Off: break;
                case Light::Purple: color = purple; break;
                case Light::FastRed: fault = true; color = fast ? red : 0; break;
                case Light::Red: fault = true; color = red; break;
                case Light::BlinkRed: fault = true; color = blink ? red : 0; break;
                case Light::White: color = white; break;
                case Light::Blue: color = frame.manual ? _strip.Color(0, 220, 255) : blue; break;
                case Light::BlinkBlue: color = blink ? blue : 0; break;
                case Light::Yellow: color = yellow; break;
                case Light::Green: color = green; break;
            }
            _strip.setPixelColor(Config::ZONE_LED_OFFSET + i, color);
        }
        const bool warning = _state.degraded || !Logger::healthy() || climate.fault() ||
                             frame.water.status != WaterStatus::Normal;
        _strip.setPixelColor(0, !_state.isSoilReady() ? (blink ? white : 0) :
                             fault ? _strip.Color(255, 55, 0) : warning ? yellow : green);
#if !FLORA_PROTOTYPE
        if (!_state.expanderReady) _strip.setPixelColor(0, blink ? red : 0);
#endif
        if (pump.locked) _strip.setPixelColor(0, blink ? red : 0);
        if (frame.emergency) _strip.setPixelColor(0, red);
        _strip.show();
        waitMs(Config::LED_UPDATE_MS);
    }
}
