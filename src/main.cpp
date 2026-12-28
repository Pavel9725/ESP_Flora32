#include <Arduino.h>
#include "config.h"
#include "Logger.h"
#include "SystemState.h"
#include "MuxSensors.h"
#include "ClimateSensor.h"
#include "IrrigationManager.h"
#include "StatusLed.h"
#include "Calibration.h"

SystemState state;
MuxSensors soilTask(state);
ClimateSensor climateTask(state);
IrrigationManager irrigationTask(state);
StatusLed ledTask(state);

void setup() {
    irrigationTask.begin();
    Serial.begin(115200);
    delay(1000);

    Logger::begin();
    Logger::debug("SYS", "Запуск системы. Активных ядер ESP32: %d", ESP.getChipCores());
    Logger::event("BOOT");
    
    Calibration::loadAll();
    state.init();
    soilTask.begin();
    climateTask.begin();
    ledTask.begin();

    // Запуск всех задач на Ядре 1
    soilTask.start("SoilTask", 4096, 2, 1);
    climateTask.start("ClimateTask", 4096, 1, 1);
    irrigationTask.start("IrrigationTask", 4096, 3, 1);
    ledTask.start("LedTask", 2048, 0, 1);

    Logger::debug("SYS", "Все задачи запущены на Ядре 1.");
    //TaskDelete(NULL);
}

static void resetCalibration(uint8_t zone) {
    if (Calibration::invalidate(state, zone)) {
        Serial.printf("Зона %d: калибровка сброшена, полив запрещён.\n", zone + 1);
    } else {
        Serial.printf("Зона %d: ошибка сброса калибровки в NVS.\n", zone + 1);
    }
}

void loop() {
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();

        int zone, dry, wet;

        if (cmd == "R ALL") {
            for (uint8_t i = 0; i < Config::ZONES_COUNT; ++i) {
                resetCalibration(i);
            }
        } else if (cmd.startsWith("R ")) {
            if (cmd.length() == 3 && cmd[2] >= '0' && cmd[2] <= '9' &&
                cmd[2] - '0' < Config::ZONES_COUNT) {
                resetCalibration(cmd[2] - '0');
            } else {
                Serial.printf("Сброс: R <0..%d> или R ALL\n", Config::ZONES_COUNT - 1);
            }
        } else if (sscanf(cmd.c_str(), "C %d %d %d",
                   &zone, &dry, &wet) == 3) {

            if (zone >= 0 && zone < Config::ZONES_COUNT) {
                if (Calibration::save(state, zone, dry, wet)) {
                    Serial.printf(
                        "Зона %d успешно откалибрована.\n",
                        zone + 1
                    );
                } else {
                    Serial.println("Ошибка калибровки.");
                }
            } else {
                Serial.println("Неверный номер зоны.");
            }

        } else {
            Serial.printf("Команды: C <zone> <dry> <wet>, R <zone>, R ALL (zone: 0..%d)\n", Config::ZONES_COUNT - 1);
        }
    }

    vTaskDelay(pdMS_TO_TICKS(20));
}