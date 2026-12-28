#include "MuxSensors.h"
#include "Config.h"
#include "Logger.h"
#include "Calibration.h"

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
    vTaskDelay(pdMS_TO_TICKS(Config::MUX_SETTLE_MS));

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
        vTaskDelay(pdMS_TO_TICKS(Config::SENSOR_WARMUP_MS));

        for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
            const auto calib = Calibration::snapshot(i);
            int raw = readFilteredADC(i);

            // Проверка: зона откалибрована?
            if (!calib.valid) {
                Calibration::publish(_state, i, calib, {});
                Logger::debug("MUX", "Зона %d: НЕТ КАЛИБРОВКИ — полив запрещён", i + 1);
                continue;
            }

            // Проверка: датчик не сломан?
            if (raw < Config::SOIL_RAW_MIN_VALID || raw > Config::SOIL_RAW_MAX_VALID) {
                Calibration::publish(_state, i, calib, {});
                Logger::debug("MUX", "Зона %d: RAW=%d вне [%d..%d] — ДАТЧИК НЕИСПРАВЕН",
                            i + 1, raw, Config::SOIL_RAW_MIN_VALID, Config::SOIL_RAW_MAX_VALID);
                continue;
            }

            // Перевод в проценты с ИНДИВИДУАЛЬНОЙ калибровкой зоны
            int percent = map(raw, calib.dry, calib.wet, 0, 100);
            percent = constrain(percent, 0, 100);

            if (!Calibration::publish(_state, i, calib, {static_cast<uint8_t>(percent), false})) continue;
            Logger::debug("MUX", "Канал %d (Зона %d): RAW=%d -> Влажность=%d%%", i, i + 1, raw, percent);
        }
        
        _state.setSoilCycleComplete();

        digitalWrite(Config::MUX_PWR, LOW);
        Logger::debug("MUX", "Питание датчиков ВЫКЛ. Пауза %lu сек.", Config::SOIL_POLL_INTERVAL_MS / 1000);
        waitMs(Config::SOIL_POLL_INTERVAL_MS);
    }
}
