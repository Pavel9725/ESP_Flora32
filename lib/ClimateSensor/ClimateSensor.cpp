#include "ClimateSensor.h"
#include "config.h"
#include "Logger.h"
#include <Wire.h>
#include "SystemTime.h"
#if !FLORA_PROTOTYPE
#include "Sht41.h"
#include "I2cBus.h"
#endif

ClimateSensor::ClimateSensor(SystemState& state) : _state(state) {}

#if FLORA_PROTOTYPE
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

bool ClimateSensor::readSample(float& t, float& h, bool recover) {
    if (!_initialized || recover) _initialized = _sht.begin(Config::SHT_ADDR);
    return _initialized && _sht.readBoth(&t, &h) && isfinite(t) && isfinite(h);
}
#else
static bool command(uint8_t code) {
    uint8_t result;
    {
        I2cBus bus;
        if (!bus) return false;
        Wire.beginTransmission(Config::SHT_ADDR);
        const bool queued = Wire.write(code) == 1;
        result = Wire.endTransmission();
        if (!queued) return false;
    }
    if (result) Logger::debug("SHT41", "CMD 0x%02X, I2C error %u", code, result);
    return result == 0;
}

static size_t readFrame(uint8_t (&frame)[6]) {
    I2cBus bus;
    if (!bus) return 0;
    const auto length = Wire.requestFrom(Config::SHT_ADDR, sizeof(frame));
    if (length != sizeof(frame)) return length;
    for (size_t i = 0; i < length; ++i) {
        const int value = Wire.read();
        if (value < 0) return i;
        frame[i] = static_cast<uint8_t>(value);
    }
    return length;
}

bool ClimateSensor::readSample(float& t, float& h, bool recover) {
    if (recover) {
        if (!command(Sht41::reset)) return false;
        waitMs(2 + portTICK_PERIOD_MS);
    }
    if (!command(Sht41::measure)) return false;
    waitMs(10 + portTICK_PERIOD_MS);
    uint8_t frame[6];
    const auto length = readFrame(frame);
    if (Sht41::decode(frame, length, t, h)) return true;
    if (length != sizeof(frame)) Logger::debug("SHT41", "I2C: %u/6 bytes", unsigned(length));
    else Logger::debug("SHT41", "CRC error: %s", Sht41::crc(frame) != frame[2] ? "T" : "RH");
    return false;
}
#endif

void ClimateSensor::run() {
    ClimateData data;
    for (;;) {
        const auto started = SystemTime::uptimeMs();
        const bool recover = data.fault();
        float t = NAN, h = NAN;
        if (readSample(t, h, recover)) {
            data.accept(t, h, SystemTime::uptimeMs());
            if (recover) Logger::event("Датчик климата восстановлен");
            Logger::debug("CLIMATE", "T=%.2f C, RH=%.2f %%", t, h);
        } else {
            data.reject();
            if (data.fault() && !recover) Logger::event("Три ошибки датчика климата подряд");
            Logger::debug("CLIMATE", "Ошибка измерения, адрес 0x%02X", Config::SHT_ADDR);
        }
        _state.publishClimate(data);
        // Последняя секунда перед повторной инициализацией видна на ленте.
        const uint32_t retryWindow = data.fault() ? 1000 : 0;
        const auto elapsed = SystemTime::uptimeMs() - started;
        const auto delay = Config::CLIMATE_POLL_INTERVAL_MS - retryWindow;
        waitMs(elapsed < delay ? delay - elapsed : 1);
        if (retryWindow) {
            data.status = ClimateData::Status::Recovering;
            _state.publishClimate(data);
            waitMs(retryWindow);
        }
    }
}
