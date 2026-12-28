#include "Logger.h"
#include "SystemTime.h"
#include "TaskBase.h"
#include <cstdarg>
#include <atomic>
#include <freertos/queue.h>

namespace {
struct Message {
    uint64_t ms;
    char tag[12];
    char text[172];
};
static_assert(sizeof(Message) == 192, "Queue size");
constexpr size_t eventSlots = 8;
static_assert(Config::LOG_QUEUE_SIZE > eventSlots, "No debug slots");
StaticSemaphore_t storage;
QueueHandle_t events, details;
TaskHandle_t worker;
std::atomic<uint32_t> dropped{0};
std::atomic<bool> failed{false};

void enqueue(QueueHandle_t queue, const Message& message) {
    if (!queue || xQueueSend(queue, &message, 0) != pdPASS) {
        ++dropped;
        failed = true;
    }
}
}

SemaphoreHandle_t Logger::_mutex = nullptr;
String Logger::_ramBuffer[Config::RAM_LOG_LINES];
size_t Logger::_ramHead = 0;
bool Logger::_fsReady = false;

bool Logger::begin() {
    _mutex = xSemaphoreCreateMutexStatic(&storage);
    if (!_mutex) return false;
    _fsReady = LittleFS.begin(true);
    if (!_fsReady) Serial.println("[Logger] LittleFS недоступна");
    events = xQueueCreate(eventSlots, sizeof(Message));
    details = xQueueCreate(Config::LOG_QUEUE_SIZE - eventSlots, sizeof(Message));
    if (!events || !details ||
        xTaskCreatePinnedToCore(run, "LoggerTask", 4096, nullptr, 1, &worker, 1) != pdPASS) {
        if (events) vQueueDelete(events);
        if (details) vQueueDelete(details);
        events = details = nullptr;
        worker = nullptr;
        return false;
    }
    return true;
}

TaskHandle_t Logger::handle() { return worker; }
bool Logger::healthy() { return worker && _fsReady && !failed.load(); }

void Logger::debug(const char* tag, const char* format, ...) {
    if (!Config::DEBUG_ENABLED) return;
    Message msg{SystemTime::uptimeMs(), {}, {}};
    strlcpy(msg.tag, tag, sizeof(msg.tag));
    va_list args;
    va_start(args, format);
    vsnprintf(msg.text, sizeof(msg.text), format, args);
    va_end(args);
    enqueue(details, msg);
}

void Logger::reading(const char* text) {
    Message msg{SystemTime::uptimeMs(), "MUX", {}};
    strlcpy(msg.text, text, sizeof(msg.text));
    if (details) enqueue(details, msg);
    else Serial.println(text);
}

void Logger::event(const char* text) {
    Message msg{SystemTime::uptimeMs(), "EVENT", {}};
    strlcpy(msg.text, text, sizeof(msg.text));
    enqueue(events, msg);
}

void Logger::run(void*) {
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
    Message msg{};
    while (true) {
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        const uint32_t lost = dropped.exchange(0);
        if (lost) Serial.printf("[Logger] Потеряно сообщений: %lu\n", (unsigned long)lost);
        const bool event = xQueueReceive(events, &msg, 0) == pdTRUE;
        if (!event && xQueueReceive(details, &msg, TaskBase::ticks(25)) != pdTRUE) continue;
        char line[224];
        snprintf(line, sizeof(line), "[%llu ms][%s] %s", (unsigned long long)msg.ms, msg.tag, msg.text);
        Serial.println(line);
        if (xSemaphoreTake(_mutex, TaskBase::ticks(200))) {
            _ramBuffer[_ramHead] = line;
            _ramHead = (_ramHead + 1) % Config::RAM_LOG_LINES;
            if (event && _fsReady) append(msg.ms, msg.text);
            xSemaphoreGive(_mutex);
        } else {
            ++dropped;
            failed = true;
        }
    }
}

void Logger::append(uint64_t ms, const char* text) {
    char line[208];
    const int length = snprintf(line, sizeof(line), "%llu;%s\r\n",
                                (unsigned long long)(ms / 1000), text);
    rotateHistoryIfNeeded();
    File file = LittleFS.open("/history.csv", FILE_APPEND);
    bool ok = file && length > 0 && static_cast<size_t>(length) < sizeof(line);
    if (ok) {
        const size_t before = file.size();
        const size_t written = file.write(reinterpret_cast<const uint8_t*>(line), length);
        file.flush();
        ok = written == static_cast<size_t>(length) && !file.getWriteError() &&
             file.size() == before + written;
        file.close();
    }
    if (!ok) {
        failed = true;
        Serial.println("[Logger] Ошибка записи history.csv");
    }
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
    if (_mutex && xSemaphoreTake(_mutex, TaskBase::ticks(100))) {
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
    if (_mutex && xSemaphoreTake(_mutex, TaskBase::ticks(200))) {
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
    if (_fsReady && _mutex && xSemaphoreTake(_mutex, TaskBase::ticks(100))) {
        LittleFS.remove("/history.csv");
        LittleFS.remove("/history_old.csv");
        xSemaphoreGive(_mutex);
    }
}
