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

            bool tOk = !isnan(t);
            bool hOk = !isnan(h);

            // Независимое обновление: каждый канал сам за себя
            if (tOk) {
                _state.setTemperature(t);
            }
            if (hOk) {
                _state.setHumidity(h);
            }

            // Логирование
            if (tOk && hOk) {
                Logger::debug("CLIMATE", "Воздух: T=%.1f C, H=%.1f %%", t, h);
            } else if (tOk) {
                Logger::debug("CLIMATE", "T=%.1f C (влажность NaN)", t);
            } else if (hOk) {
                Logger::debug("CLIMATE", "H=%.1f %% (температура NaN)", h);
            } else {
                Logger::debug("CLIMATE", "SHT31: ОБА канала NaN");
            }

            // Счётчик последовательных ошибок
            if (!tOk && !hOk) {
                if (_consecutiveErrors < 255) _consecutiveErrors++;

                if (_consecutiveErrors == Config::CLIMATE_MAX_ERRORS) {
                    // Только при ПЕРЕХОДЕ в аварию — не спамим каждый цикл
                    _state.invalidateClimate();
                    char msg[80];
                    snprintf(msg, sizeof(msg),
                             "ДАТЧИК КЛИМАТА НЕИСПРАВЕН (%d ошибок подряд)",
                             _consecutiveErrors);
                    Logger::event(msg);
                }
            } else {
                // Хоть один канал жив — счётчик сбрасывается
                if (_consecutiveErrors >= Config::CLIMATE_MAX_ERRORS) {
                    // Были в аварии, теперь восстановились
                    Logger::event("ДАТЧИК КЛИМАТА ВОССТАНОВЛЕН");
                }
                _consecutiveErrors = 0;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(Config::CLIMATE_POLL_INTERVAL_MS));
    }
}