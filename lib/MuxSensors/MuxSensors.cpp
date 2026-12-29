#include "MuxSensors.h"
#include "config.h"
#include "Logger.h"
#include "Calibration.h"
#include "SystemTime.h"

MuxSensors::MuxSensors(SystemState& state) : _state(state) {}

void MuxSensors::begin() {
    analogReadResolution(12);
    pinMode(Config::MUX_S0, OUTPUT);
    pinMode(Config::MUX_S1, OUTPUT);
    pinMode(Config::MUX_S2, OUTPUT);
    pinMode(Config::MUX_S3, OUTPUT);
    pinMode(Config::MUX_PWR, OUTPUT);
    digitalWrite(Config::MUX_PWR, LOW);
    Logger::debug("MUX", "Пины мультиплексора инициализированы.");
}

void MuxSensors::selectChannel(uint8_t ch) {
    digitalWrite(Config::MUX_S0, ch & 0x01);
    digitalWrite(Config::MUX_S1, (ch >> 1) & 0x01);
    digitalWrite(Config::MUX_S2, (ch >> 2) & 0x01);
    digitalWrite(Config::MUX_S3, (ch >> 3) & 0x01);
}

int MuxSensors::readFilteredADC(uint8_t ch) {
    selectChannel(ch);
    vTaskDelay(ticks(Config::MUX_SETTLE_MS));

    // «Холостое» чтение — сброс sample-and-hold после переключения канала
    analogRead(Config::MUX_SIG);

    // Собираем N замеров без паузы
    int values[Config::MUX_SAMPLES];
    for (uint8_t i = 0; i < Config::MUX_SAMPLES; i++) {
        values[i] = analogRead(Config::MUX_SIG);
    }

    return SoilSampling::median(values);
}

void MuxSensors::run() {
    uint64_t last[Config::MAX_ZONES]{};
    uint32_t revisions[Config::MAX_ZONES]{};
    bool sampled[Config::MAX_ZONES]{};
    for (;;) {
        const auto now = SystemTime::uptimeMs();
        Calibration::tick(_state, now);
        const bool watering = _state.fastSoilPoll();
        const auto count = _state.zoneCount();
        bool powered = false;
        bool fullScan = true;
        for (uint8_t i = 0; i < count; ++i) {
            const auto calib = Calibration::snapshot(i);
            const auto period = calib.editing ? Config::SOIL_CALIB_INTERVAL_MS :
                                watering ? Config::SOIL_ACTIVE_INTERVAL_MS :
                                           Config::SOIL_POLL_INTERVAL_MS;
            if (sampled[i] && revisions[i] == calib.revision && now - last[i] < period) {
                fullScan = false;
                continue;
            }
            if (!powered) {
                digitalWrite(Config::MUX_PWR, HIGH);
                waitMs(Config::SENSOR_WARMUP_MS);
                powered = true;
            }
            if (i >= _state.zoneCount()) break;
            const auto raw = readFilteredADC(i);
            last[i] = now;
            sampled[i] = true;
            revisions[i] = calib.revision;
            Calibration::publish(_state, i, calib, raw, SystemTime::uptimeMs());
        }
        if (powered) digitalWrite(Config::MUX_PWR, LOW);
        if (fullScan) _state.setSoilCycleComplete();
        waitMs(25);
    }
}
