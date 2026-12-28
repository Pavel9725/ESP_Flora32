#include <Arduino.h>
#include <esp_system.h>
#include "SystemTime.h"

#include "config.h"
#include "Logger.h"
#include "SystemState.h"
#include "MuxSensors.h"
#include "ClimateSensor.h"
#include "IrrigationManager.h"
#include "StatusLed.h"
#include "Calibration.h"

#if !CONFIG_ESP_TASK_WDT_EN || !CONFIG_ESP_TASK_WDT_INIT || !CONFIG_ESP_TASK_WDT_PANIC || !CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT
#error "Enable task watchdog, panic and reboot in ESP-IDF"
#endif
static_assert(CONFIG_ESP_TASK_WDT_TIMEOUT_S >= 3, "TWDT timeout too short");

SystemState state;
MuxSensors soilTask(state);
ClimateSensor climateTask(state);
IrrigationManager irrigationTask(state);
StatusLed ledTask(state);

static bool ready = false;

static const char* resetName(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON: return "POWERON";
        case ESP_RST_SW: return "SOFTWARE";
        case ESP_RST_PANIC: return "PANIC";
        case ESP_RST_INT_WDT: return "INT_WDT";
        case ESP_RST_TASK_WDT: return "TASK_WDT";
        case ESP_RST_WDT: return "WDT";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
        case ESP_RST_EXT: return "EXTERNAL";
        default: return "OTHER";
    }
}

static void reportFailure(const char* error, bool critical) {
    if (Logger::handle()) Logger::event(error);
    else Serial.printf("[SYS] %s\n", error);
    if (critical) {
        state.critical = true;
        ledTask.showCritical();
    } else state.degraded = true;
}

void setup() {
    irrigationTask.begin();
    Serial.begin(115200);
    delay(1000);
    const auto reason = esp_reset_reason();
    char boot[100];
    snprintf(boot, sizeof(boot), "BOOT;%s (%d); TWDT=%u ms", resetName(reason),
             static_cast<int>(reason), CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000U);
    ledTask.begin();
    if (!state.init()) {
        Serial.println(boot);
        reportFailure("SystemState: ошибка инициализации, полив запрещён", true);
        return;
    }
    if (esp_task_wdt_status(nullptr) == ESP_ERR_INVALID_STATE) {
        Serial.println(boot);
        reportFailure("TWDT не запущен, полив запрещён", true);
        return;
    }
    if (!Logger::begin()) {
        Serial.println(boot);
        reportFailure("LoggerTask недоступна", false);
    } else Logger::event(boot);

    if (!Calibration::loadAll()) {
        reportFailure("Ошибка запуска калибровки или NVS, полив запрещён", true);
        return;
    }
    soilTask.begin();
    climateTask.begin();
    if (!soilTask.start("SoilTask", 4096, 2, 1)) {
        reportFailure("SoilTask не запущена, полив запрещён", true);
        return;
    }
    if (!climateTask.start("ClimateTask", 4096, 1, 1))
        reportFailure("ClimateTask не запущена", false);
    if (!irrigationTask.start("IrrigationTask", 4096, 3, 1)) {
        reportFailure("IrrigationTask не запущена, полив запрещён", true);
        return;
    }
    if (!ledTask.start("LedTask", 3072, 1, 1))
        reportFailure("LedTask не запущена", false);
    ready = true;
}

static void checkStacks() {
    static uint64_t nextCheck = 0;
    const auto now = SystemTime::uptimeMs();
    if (now < nextCheck) return;
    nextCheck = now + Config::STACK_CHECK_MS;
    const TaskHandle_t handles[] = {soilTask.handle(), irrigationTask.handle(),
        climateTask.handle(), ledTask.handle(), Logger::handle(), xTaskGetCurrentTaskHandle()};
    static uint32_t reported = 0;
    for (size_t i = 0; i < sizeof(handles) / sizeof(handles[0]); ++i) {
        if (!handles[i] || (reported & (1U << i))) continue;
        const auto bytes = uxTaskGetStackHighWaterMark(handles[i]);
        if (bytes < Config::STACK_WARN_BYTES) {
            reported |= 1U << i;
            char warning[120];
            snprintf(warning, sizeof(warning), "Мало стека %s: %lu байт",
                     pcTaskGetName(handles[i]), (unsigned long)bytes);
            reportFailure(warning, false);
        }
    }
}

static void resetCalibration(uint8_t zone) {
    if (Calibration::invalidate(state, zone)) {
        Serial.printf("Зона %d: калибровка сброшена, полив запрещён.\n", zone + 1);
    } else {
        Serial.printf("Зона %d: ошибка сброса калибровки в NVS.\n", zone + 1);
    }
}

void loop() {
    if (!ready) {
        vTaskDelay(TaskBase::ticks(500));
        return;
    }
    checkStacks();
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();

        int zone, dry, wet;

        if (cmd.length() >= 5 && cmd.startsWith("C ") && cmd[2] >= '0' &&
            cmd[2] <= '9' && cmd[2] - '0' < Config::ZONES_COUNT &&
            (cmd.substring(3) == " BEGIN" || cmd.substring(3) == " CANCEL")) {
            const bool active = cmd.endsWith(" BEGIN");
            if (!Calibration::edit(state, cmd[2] - '0', active)) {
                Serial.println("Ошибка изменения режима калибровки. Проверьте NVS.");
            } else {
                Serial.printf("Зона %d: %s\n", cmd[2] - '0' + 1,
                              active ? "настройка, полив запрещён" : "настройка отменена");
            }
        } else if (cmd == "R ALL") {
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
            Serial.printf("Команды: C <zone> BEGIN/CANCEL, C <zone> <dry> <wet>, R <zone>, R ALL (zone: 0..%d)\n", Config::ZONES_COUNT - 1);
        }
    }

    vTaskDelay(TaskBase::ticks(20));
}