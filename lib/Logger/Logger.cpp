#include "Logger.h"
#include "SystemTime.h"
#include <cstdarg>

SemaphoreHandle_t Logger::_mutex = nullptr;
String Logger::_ramBuffer[Config::RAM_LOG_LINES];
size_t Logger::_ramHead = 0;
bool Logger::_fsReady = false;

void Logger::begin() {
    _mutex = xSemaphoreCreateMutex();
    if (LittleFS.begin(true)) {
        _fsReady = true;
        Serial.println("[Logger] Файловая система LittleFS смонтирована.");
    } else {
        Serial.println("[Logger] ОШИБКА монтирования LittleFS!");
    }
}

void Logger::debug(const char* tag, const char* format, ...) {
    if (!Config::DEBUG_ENABLED) return;

    char msgBuf[160];
    va_list args;
    va_start(args, format);
    vsnprintf(msgBuf, sizeof(msgBuf), format, args);
    va_end(args);

    char fullLine[200];
    snprintf(fullLine, sizeof(fullLine), "[%llu ms][%s] %s", (unsigned long long)SystemTime::uptimeMs(), tag, msgBuf);
    Serial.println(fullLine);

    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(50))) {
        _ramBuffer[_ramHead] = String(fullLine);
        _ramHead = (_ramHead + 1) % Config::RAM_LOG_LINES;
        xSemaphoreGive(_mutex);
    }
}

void Logger::event(const char* eventText) {
    char line[200];
    const int length = snprintf(line, sizeof(line), "%llu;%s\r\n",
                                (unsigned long long)SystemTime::uptimeSec(), eventText);
    debug("EVENT", "%s", eventText);

    if (!_fsReady) return;
    if (length < 0 || static_cast<size_t>(length) >= sizeof(line)) {
        Serial.println("[Logger] Ошибка формирования записи");
        return;
    }
    if (!_mutex || !xSemaphoreTake(_mutex, pdMS_TO_TICKS(100))) {
        Serial.println("[Logger] Журнал занят, событие не записано");
        return;
    }
    rotateHistoryIfNeeded();
    File file = LittleFS.open("/history.csv", FILE_APPEND);
    const char* error = nullptr;
    if (!file) {
        error = "[Logger] Не удалось открыть history.csv";
    } else {
        const size_t before = file.size();
        const size_t written = file.write(reinterpret_cast<const uint8_t*>(line), length);
        file.flush();
        if (written != static_cast<size_t>(length) || file.getWriteError() ||
            file.size() != before + written) {
            error = "[Logger] Ошибка или неполная запись в history.csv";
        }
        file.close();
    }
    xSemaphoreGive(_mutex);
    if (error) Serial.println(error);
}

void Logger::rotateHistoryIfNeeded() {
    File file = LittleFS.open("/history.csv", FILE_READ);
    if (!file) return;
    size_t size = file.size();
    file.close();

    if (size >= Config::MAX_HISTORY_SIZE) {
        LittleFS.remove("/history_old.csv");
        LittleFS.rename("/history.csv", "/history_old.csv");
    }
}

String Logger::getDebugLogs() {
    String result;
    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100))) {
        for (size_t i = 0; i < Config::RAM_LOG_LINES; i++) {
            size_t idx = (_ramHead + i) % Config::RAM_LOG_LINES;
            if (_ramBuffer[idx].length() > 0) {
                result += _ramBuffer[idx] + "\n";
            }
        }
        xSemaphoreGive(_mutex);
    }
    return result;
}

String Logger::getWateringHistory() {
    String result;
    if (!_fsReady) return "FS Error";
    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(200))) {
        File file = LittleFS.open("/history.csv", FILE_READ);
        if (file) {
            result = file.readString();
            file.close();
        }
        xSemaphoreGive(_mutex);
    }
    return result;
}

void Logger::clearHistory() {
    if (_fsReady && _mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100))) {
        LittleFS.remove("/history.csv");
        LittleFS.remove("/history_old.csv");
        xSemaphoreGive(_mutex);
    }
}
