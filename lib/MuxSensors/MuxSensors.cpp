#include "MuxSensors.h"
#include "config.h"
#include "Logger.h"
#include "Calibration.h"
#include "SystemTime.h"

MuxSensors::MuxSensors(SystemState& state) : _state(state) {}

void MuxSensors::begin() {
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

    // Сортировка вставками
    for (uint8_t i = 1; i < Config::MUX_SAMPLES; i++) {
        int key = values[i];
        int j = i - 1;
        while (j >= 0 && values[j] > key) {
            values[j + 1] = values[j];
            j--;
        }
        values[j + 1] = key;
    }

    // Медиана — центральный элемент отсортированного массива
    return values[Config::MUX_SAMPLES / 2];
}

void MuxSensors::run() {
    Logger::debug("MUX", "Задача опроса датчиков почвы запущена на ядре %d", xPortGetCoreID());

    while (true) {
        Logger::debug("MUX", "--- Старт цикла замера почвы ---");
        digitalWrite(Config::MUX_PWR, HIGH);
        vTaskDelay(ticks(Config::SENSOR_WARMUP_MS));

        for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
            const auto calib = Calibration::snapshot(i);
            int raw = readFilteredADC(i);

            const auto sampledAt = SystemTime::uptimeMs();
            char reading[160];
            // Для калибровки нужен код АЦП даже при заблокированном поливе.
            const bool inRange = raw >= Config::SOIL_RAW_MIN_VALID &&
                                 raw <= Config::SOIL_RAW_MAX_VALID;
            if (calib.editing || !calib.valid || !inRange) {
                const auto status = inRange ? SoilStatus::Waiting : SoilStatus::Fault;
                if (!Calibration::publish(_state, i, calib, {0, status})) continue;
                snprintf(reading, sizeof(reading), "Канал %d (Зона %d): RAW=%d | %s%sполив запрещён",
                         i, i + 1, raw, calib.editing ? "калибровка | " : calib.valid ? "" : "нет калибровки | ",
                         inRange ? "" : "АЦП вне диапазона | ");
            } else {
                int percent = map(raw, calib.dry, calib.wet, 0, 100);
                percent = constrain(percent, 0, 100);
                if (!Calibration::publish(_state, i, calib, {static_cast<uint8_t>(percent), SoilStatus::Valid, sampledAt})) continue;
                snprintf(reading, sizeof(reading), "Канал %d (Зона %d): RAW=%d | влажность=%d%%",
                         i, i + 1, raw, percent);
            }

            Logger::reading(reading);
        }

        _state.setSoilCycleComplete();

        digitalWrite(Config::MUX_PWR, LOW);
        Logger::debug("MUX", "Питание датчиков ВЫКЛ. Пауза %lu сек.", Config::SOIL_POLL_INTERVAL_MS / 1000);
        waitMs(Config::SOIL_POLL_INTERVAL_MS);
    }
}
