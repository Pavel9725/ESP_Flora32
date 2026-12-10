#include <Arduino.h>
#include "Config.h"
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
    Serial.begin(115200);
    delay(1000);

    Logger::begin();
    Logger::debug("SYS", "Запуск системы. Активных ядер ESP32: %d", ESP.getChipCores());
    Logger::event("BOOT");
    
    Calibration::loadAll();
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
}

void loop() {
    // ВРЕМЕННО: простой интерфейс калибровки через Serial
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        
        // Формат команды: C <зона> <dry> <wet>
        // Пример: C 0 3050 1250 (калибрует зону 1)
        if (cmd.startsWith("C")) {
            int zone, dry, wet;
            if (sscanf(cmd.c_str(), "C %d %d %d", &zone, &dry, &wet) == 3) {
                if (zone >= 0 && zone < Config::ZONES_COUNT) {
                    if (Calibration::save(zone, dry, wet)) {
                        Serial.printf("Зона %d успешно откалибрована.\n", zone + 1);
                    } else {
                        Serial.println("Ошибка калибровки (см. лог).");
                    }
                }
            }
        }
    }
}
