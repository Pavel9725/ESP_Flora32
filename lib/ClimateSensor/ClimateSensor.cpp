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
        if (_initialized) {
            float t = _sht.readTemperature();
            float h = _sht.readHumidity();

            if (!isnan(t) && !isnan(h)) {
                _state.setClimate(t, h);
                Logger::debug("CLIMATE", "Воздух: Температура = %.1f C, Влажность = %.1f %%", t, h);
            } else {
                Logger::debug("CLIMATE", "ОШИБКА чтения данных с SHT31 (NaN)!");
            }
        }
        vTaskDelay(pdMS_TO_TICKS(Config::CLIMATE_POLL_INTERVAL_MS));
    }
}
