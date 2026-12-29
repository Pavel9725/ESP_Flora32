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
#include "Settings.h"
#include "ZoneCommand.h"
#include "WaterCommand.h"
#include "WaterConfigCommand.h"
#include "WaterTask.h"
#include "CurrentTask.h"
#include "PumpCommand.h"

#if !CONFIG_ESP_TASK_WDT_EN || !CONFIG_ESP_TASK_WDT_INIT || !CONFIG_ESP_TASK_WDT_PANIC || !CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT
#error "Enable task watchdog, panic and reboot in ESP-IDF"
#endif
static_assert(CONFIG_ESP_TASK_WDT_TIMEOUT_S >= 3, "TWDT timeout too short");

SystemState state;
Settings settings(state);
MuxSensors soilTask(state);
WaterTask waterTask(state);
CurrentTask currentTask(state, nullptr); // Драйвер подключается после выбора измерителя
ClimateSensor climateTask(state);
#if !FLORA_PROTOTYPE
#include "NetworkTask.h"
NetworkTask networkTask(state);
ValveMonitor valveMonitor(state);
#endif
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
    else if (Config::DEBUG_ENABLED) Serial.printf("[SYS] %s\n", error);
    if (critical) {
        state.critical = true;
        ledTask.showCritical();
    } else state.degraded = true;
}

void setup() {
    irrigationTask.begin();
#if FLORA_DEBUG
    Serial.begin(115200);
#endif
    using namespace Config::Tasks;
    const auto reason = esp_reset_reason();
    char boot[100];
    snprintf(boot, sizeof(boot), "BOOT;%s (%d); TWDT=%u ms", resetName(reason),
             static_cast<int>(reason), CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000U);
    ledTask.begin();
    if (!state.init()) {
        if (Config::DEBUG_ENABLED) Serial.println(boot);
        reportFailure("SystemState: ошибка инициализации, полив запрещён", true);
        return;
    }
    if (esp_task_wdt_status(nullptr) == ESP_ERR_INVALID_STATE) {
        if (Config::DEBUG_ENABLED) Serial.println(boot);
        reportFailure("TWDT не запущен, полив запрещён", true);
        return;
    }
    if (!Logger::begin()) {
        if (Config::DEBUG_ENABLED) Serial.println(boot);
        reportFailure("LoggerTask недоступна", false);
    } else Logger::event(boot);

    if (!settings.begin()) {
        reportFailure("Ошибка загрузки настроек зон из NVS, полив запрещён", true);
        return;
    }
    if (!currentTask.connected())
        reportFailure("Нет драйвера измерителя тока, полив запрещён", false);
    else if (!currentTask.start("CurrentTask", 4096, current, controlCore))
        reportFailure("CurrentTask не запущена, полив запрещён", false);
    if (!WaterTask::connected)
        reportFailure("Датчик уровня не настроен, полив запрещён", false);
    else if (!waterTask.start("WaterTask", 4096, water, controlCore))
        reportFailure("WaterTask не запущена, полив запрещён", false);
    soilTask.begin();
#if FLORA_PROTOTYPE
    climateTask.begin();
#endif
    if (!soilTask.start("SoilTask", 4096, soil, controlCore)) {
        reportFailure("SoilTask не запущена, полив запрещён", true);
        return;
    }
    if (!climateTask.start("ClimateTask", 4096, climate, controlCore))
    {
        ClimateData missing;
        missing.errors = Config::CLIMATE_MAX_ERRORS;
        missing.reject();
        state.publishClimate(missing);
        reportFailure("ClimateTask не запущена", false);
    }
#if !FLORA_PROTOTYPE
    if (!valveMonitor.start("ValveMonitor", 3072, irrigation - 1, controlCore)) {
        reportFailure("ValveMonitor не запущен, полив запрещён", true);
        return;
    }
#endif
    if (!irrigationTask.start("IrrigationTask", 4096, irrigation, controlCore)) {
        reportFailure("IrrigationTask не запущена, полив запрещён", true);
        return;
    }
#if !FLORA_PROTOTYPE
    Logger::debug("I2C", "PCF8574 0x%02X: %s", Config::PCF_ADDR,
                  state.expanderReady.load() ? "OK" : "ERROR");
    if (!networkTask.start("NetworkTask", 6144, network, networkCore))
        reportFailure("NetworkTask не запущена", false);
#endif
    if (!ledTask.start("LedTask", 3072, led, controlCore))
        reportFailure("LedTask не запущена", false);
    ready = true;
}

static void checkStacks() {
    static uint64_t nextCheck = 0;
    const auto now = SystemTime::uptimeMs();
    if (now < nextCheck) return;
    nextCheck = now + Config::STACK_CHECK_MS;
    const TaskHandle_t handles[] = {soilTask.handle(), irrigationTask.handle(),
        climateTask.handle(), waterTask.handle(), currentTask.handle(),
#if !FLORA_PROTOTYPE
        networkTask.handle(), valveMonitor.handle(),
#endif
        ledTask.handle(), Logger::handle(), xTaskGetCurrentTaskHandle()};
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

#if FLORA_DEBUG
constexpr int firstZone = FLORA_PROTOTYPE ? 0 : 1;

static bool validZoneDigit(char digit) {
    return digit >= '0' + firstZone && digit < '0' + firstZone + state.zoneCount();
}

static void resetCalibration(uint8_t zone) {
    if (Calibration::invalidate(state, zone)) {
        Serial.printf("Зона %d: калибровка сброшена, полив запрещён.\n", zone + 1);
    } else {
        Serial.printf("Зона %d: сброс отклонён. Проверьте активный сеанс и NVS.\n", zone + 1);
    }
}

static void showZone(uint8_t zone) {
    const auto s = settings.get(zone);
    const auto fault = state.wateringFault(zone);
    Serial.printf("Z %u enabled=%u moistureStart=%u moistureEnd=%u maxWateringMs=%lu "
                  "cooldownMs=%lu maxFailedAttempts=%u minMoistureGain=%u maxCycleWateringMs=%lu algorithm=%s pulseMs=%lu\n",
                  zone + firstZone, s.enabled, s.moistureStart, s.moistureEnd, (unsigned long)s.maxWateringMs,
                  (unsigned long)s.cooldownMs, s.maxFailedAttempts, s.minMoistureGain,
                  (unsigned long)s.maxCycleWateringMs, s.algorithm == Algorithm::Pulse ? "PULSE" : "CONTINUOUS",
                  (unsigned long)s.pulseMs);
    if (fault != WateringPlan::Reason::Normal) {
        Serial.printf("Зона %u заблокирована (%s). После проверки: Z %u CLEAR\n", zone + 1,
                      fault == WateringPlan::Reason::NoGain ? "нет прироста" : "лимит цикла", zone + firstZone);
    }
}

static void zoneCommand(const String& cmd) {
    if (cmd == "Z ALL") {
        for (uint8_t i = 0; i < state.zoneCount(); ++i) showZone(i);
        return;
    }
    if (cmd.length() < 3 || !validZoneDigit(cmd[2]) || (cmd.length() > 3 && cmd[3] != ' ')) {
        Serial.printf("Z ALL, Z <%d..%d>, Z <zone> поле=значение ..., Z <zone> CLEAR\n",
                      firstZone, firstZone + state.zoneCount() - 1);
        return;
    }
    const uint8_t zone = cmd[2] - '0' - firstZone;
    if (cmd.length() == 3) {
        showZone(zone);
        return;
    }
    const char* args = cmd.c_str() + 4;
    if (strcmp(args, "CLEAR") == 0) {
        if (state.clearWateringFault(zone)) {
            char msg[96];
            snprintf(msg, sizeof(msg), "Зона %u: снята блокировка полива", zone + 1);
            Logger::event(msg);
        }
    } else {
        auto value = settings.get(zone);
        if (!parseZoneSettings(args, value)) {
            Serial.println("Настройки отклонены. Пример: Z 1 moistureStart=35 moistureEnd=65");
            return;
        }
        if (!settings.set(zone, value)) Serial.println("Не удалось подтвердить запись NVS. Зона отключена до повторной настройки или перезапуска.");
    }
    showZone(zone);
}

#endif

void loop() {
    if (!ready) {
        vTaskDelay(TaskBase::ticks(500));
        return;
    }
    checkStacks();
#if FLORA_DEBUG
    if (Serial.available()) {
        static char line[320];
        static size_t length = 0;
        static bool overflow = false;
        const int ch = Serial.read();
        if (ch != '\n') {
            if (ch != '\r') {
                if (length < sizeof(line) - 1 && ch > 0) line[length++] = char(ch);
                else overflow = true;
            }
            return;
        }
        line[length] = 0;
        length = 0;
        if (overflow) {
            overflow = false;
            Serial.println("ERROR: invalid line");
            return;
        }
        String cmd(line);
        cmd.trim();
        if (cmd == "PUMP" || cmd == "RESET_PUMP_FAULT" || cmd.startsWith("PUMP SET ")) {
            if (cmd == "RESET_PUMP_FAULT")
                Serial.println(state.resetPumpFault(SystemTime::uptimeMs()) ? "OK" : "REJECTED");
            if (cmd.startsWith("PUMP SET ")) {
                PumpSettings next;
                if (!parsePumpConfig(cmd.c_str() + 9, next))
                    Serial.println("ERROR: PUMP SET min_mA max_mA critical_mA off_mA startup_ms under_ms over_ms [retry_s retries]");
                else Serial.println(settings.setPump(next) ? "OK" : "ERROR: pump NVS");
            }
            const auto now = SystemTime::uptimeMs();
            const auto snapshot = state.pumpSnapshot(now);
            const auto& p = snapshot.status;
            const auto& s = snapshot.settings;
            Serial.printf("PUMP driver=%s running=%u valid=%u alarm=%s locked=%u retries=%lu wait_ms=%lu",
                currentTask.connected() ? "ON" : "NONE", p.running, p.valid, pumpFaultName(p.fault),
                p.locked, p.retries, static_cast<unsigned long>(p.retryAt > now ? p.retryAt - now : 0));
            if (p.valid) Serial.printf(" current_mA=%lu", p.ma);
            Serial.printf("\nmin_mA=%lu max_mA=%lu critical_mA=%lu off_mA=%lu startup_ms=%lu under_ms=%lu over_ms=%lu retry_s=%lu retries=%lu\n",
                s.minMa, s.maxMa, s.criticalMa, s.offMaxMa, s.startupMs, s.underMs, s.overMs, s.retrySec, s.retries);
            return;
        }
        if (cmd == "WATER" || cmd.startsWith("WATER SET ")) {
            if (cmd != "WATER") {
                WaterSettings candidate;
                if (!parseWaterConfig(cmd.c_str() + 10, candidate))
                    Serial.println("ERROR: WATER SET <empty_mm> <full_mm> [warning stop resume]");
                else Serial.println(settings.setWater(candidate) ? "OK" : "ERROR: water NVS");
            }
            const auto tank = state.tank(SystemTime::uptimeMs());
            const auto& s = tank.settings;
            const auto& r = tank.reading;
            Serial.printf("WATER empty_mm=%lu full_mm=%lu warning=%lu stop=%lu resume=%lu status=%s valid=%u water_ok=%u",
                          s.emptyMm, s.fullMm, s.warning, s.stop, s.resume, r.name(), r.valid(), r.allowed());
            Serial.printf(" driver=%s", WaterTask::connected ? "TRIG_ECHO" : "NONE");
            if (r.distanceMm) Serial.printf(" last_distance_mm=%lu", r.distanceMm);
            if (r.valid()) Serial.printf(" level_percent=%lu", r.percent);
            Serial.println();
            return;
        }
        if (cmd == "DIAG") {
            const auto now = SystemTime::uptimeMs();
            const auto d = state.ledSnapshot(now);
            Serial.printf("DIAG climate_ok=%u critical=%u soil_cycle=%u port=%s mask=", state.isClimateValid(),
                state.critical.load(), state.isSoilReady(), state.expanderReady.load() ? "OK" : "FAULT");
            if (state.expanderReady.load()) Serial.printf("0x%02X", state.valveMask.load());
            else Serial.print("UNKNOWN");
            Serial.printf(" pump=%u water=%s current=%s current_ok=%u emergency=%u\n",
                d.pump, d.water.name(), pumpFaultName(d.current.fault), d.current.allowed, d.emergency);
            for (unsigned i = 0; i < d.count; ++i)
                Serial.printf("zone=%u enabled=%u soil_ok=%u blocked=%u\n", i + firstZone,
                    d.phase[i] != WateringPlan::Phase::Disabled,
                    d.soil[i].at(now, d.phase[i] == WateringPlan::Phase::Watering ||
                                      d.phase[i] == WateringPlan::Phase::Opening) == SoilStatus::Valid,
                    d.phase[i] == WateringPlan::Phase::Blocked);
            return;
        }
        WateringPlan::Request request{};
        if (parseWaterCommand(cmd.c_str(), request)) {
            const auto status = state.control(request, SystemTime::uptimeMs());
            using Mode = WateringPlan::Mode;
            using Reply = WateringPlan::Reply;
            Serial.printf("%s mode=%s emergency=%u outputs=%s service=%lu serviceValve=%u pump=%u\n",
                status.reply == Reply::Ok ? "OK" : status.reply == Reply::Duplicate ? "DUPLICATE" :
                status.reply == Reply::Locked ? "LOCKED" : "REJECTED",
                status.mode == Mode::Auto ? "AUTO" : status.mode == Mode::Manual ? "MANUAL" : "OFF",
                status.emergency, status.permitted ? (FLORA_PROTOTYPE ? "PROTOTYPE" : "PCF8574") : "LOCKED",
                (unsigned long)status.serviceOperation, status.serviceValve, status.pump);
            return;
        }


#if !FLORA_PROTOTYPE
        if (cmd == "I2C") {
            irrigationTask.requestScan();
            return;
        }
#endif
        if (cmd == "ZONES") {
            Serial.printf("ZONES %u\n", state.zoneCount());
        } else if (cmd.startsWith("ZONES ")) {
            if (cmd.length() != 7 || cmd[6] < '1' || cmd[6] > '8' ||
                !settings.resize(cmd[6] - '0'))
                Serial.println("Ошибка изменения числа зон. Проверьте ZONES и NVS.");
            else Serial.printf("ZONES %u\n", state.zoneCount());
        } else if (cmd == "Z" || cmd.startsWith("Z ")) {
            zoneCommand(cmd);
        } else if (cmd.startsWith("C ") && cmd.length() >= 5 && validZoneDigit(cmd[2]) && cmd[3] == ' ') {
            using Cmd = Calibration::Command;
            const auto op = cmd.substring(4);
            Cmd action;
            if (op == "BEGIN") action = Cmd::Begin;
            else if (op == "DRY") action = Cmd::Dry;
            else if (op == "WET") action = Cmd::Wet;
            else if (op == "CANCEL") action = Cmd::Cancel;
            else {
                Serial.println("C <zone> BEGIN/DRY/WET/CANCEL");
                return;
            }
            if (Calibration::command(state, cmd[2] - '0' - firstZone, action))
                Serial.printf("C %c %s OK\n", cmd[2], op.c_str());
            else Serial.println("Команда отклонена. Проверьте зону и этап калибровки.");
        } else if (cmd == "R ALL") {
            for (uint8_t i = 0; i < state.zoneCount(); ++i) {
                resetCalibration(i);
            }
        } else if (cmd.startsWith("R ")) {
            if (cmd.length() == 3 && validZoneDigit(cmd[2])) {
                resetCalibration(cmd[2] - '0' - firstZone);
            } else {
                Serial.printf("Сброс: R <%d..%d> или R ALL\n", firstZone, firstZone + state.zoneCount() - 1);
            }
        } else {
            Serial.printf("Команды: Z, Z ALL, C <zone> BEGIN/DRY/WET/CANCEL, R <zone>, R ALL (zone: %d..%d)\n", firstZone, firstZone + state.zoneCount() - 1);
        }
    }

#endif
    vTaskDelay(TaskBase::ticks(Config::DEBUG_ENABLED ? 20 : 500));
}
