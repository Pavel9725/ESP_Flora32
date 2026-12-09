#include <Arduino.h>
#include "Config.h"
#include "Logger.h"
#include "SystemState.h"
#include "MuxSensors.h"
#include "ClimateSensor.h"
#include "IrrigationManager.h"
#include "StatusLed.h"

SystemState state;
MuxSensors soilTask(state);
ClimateSensor climateTask(state);
IrrigationManager irrigationTask(state);
StatusLed ledTask(state);

void setup() {
    Serial.begin(115200);
    delay(1000);

    Logger::begin();
    Logger::debug("SYS", "Запуск системы. Активных ядер ESP32: %d", ESP.getChipCores());

    state.init();
    soilTask.begin();
    irrigationTask.begin();
    climateTask.begin();
    ledTask.begin();

    // Запуск всех задач на Ядре 1
    soilTask.start("SoilTask", 4096, 2, 1);
    climateTask.start("ClimateTask", 4096, 1, 1);
    irrigationTask.start("IrrigationTask", 4096, 3, 1);
    ledTask.start("LedTask", 2048, 0, 1);

    Logger::debug("SYS", "Все задачи запущены на Ядре 1.");
    vTaskDelete(NULL);

    Logger::debug("SYS", "Все задачи запущены на Ядре 1.");
    vTaskDelete(NULL);
}

void loop() {}
