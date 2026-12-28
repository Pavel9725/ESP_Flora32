#include "ClimateSensor.h"
#include "Config.h"
#include "Logger.h"
#include <Wire.h>

ClimateSensor::ClimateSensor(SystemState& state) : _state(state) {}

bool ClimateSensor::begin() {
    Wire.begin(Config::I2C_SDA, Config::I2C_SCL);
    _initialized = _sht.begin(Config::SHT_ADDR);
    if (_initialized) {
        Logger::debug("CLIMATE", "Датчик SHT31 успешно найден (адрес 0x%02X).", Config::SHT_ADDR);
    } else {
        Logger::debug("CLIMATE", "ОШИБКА: Датчик SHT31 не отвечает!");
    }
    return _initialized;
}

void ClimateSensor::run() {
    Logger::debug("CLIMATE", "Задача климата запущена на ядре %d", xPortGetCoreID());

    while (true) {
        if (!_initialized) {
            _initialized = _sht.begin(Config::SHT_ADDR);
        }
        float t = NAN, h = NAN;
        if (_initialized && _sht.readBoth(&t, &h) && isfinite(t) && isfinite(h)) {
            _state.setClimate(t, h);
            if (_consecutiveErrors >= Config::CLIMATE_MAX_ERRORS) {
                Logger::event("ДАТЧИК КЛИМАТА ВОССТАНОВЛЕН");
            }
            _consecutiveErrors = 0;
            Logger::debug("CLIMATE", "Воздух: T=%.1f C, H=%.1f %%", t, h);
        } else {
            _state.invalidateClimate();
            if (_consecutiveErrors < Config::CLIMATE_MAX_ERRORS &&
                ++_consecutiveErrors == Config::CLIMATE_MAX_ERRORS) {
                Logger::event("ДАТЧИК КЛИМАТА НЕИСПРАВЕН");
            }
            if (_consecutiveErrors >= Config::CLIMATE_MAX_ERRORS) {
                _initialized = false;
            }
        }
        waitMs(Config::CLIMATE_POLL_INTERVAL_MS);
    }
}
