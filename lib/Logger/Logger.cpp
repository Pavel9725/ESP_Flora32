#include "Logger.h"
#include "SystemTime.h"
#include "TaskBase.h"
#include <cstdarg>
#include <atomic>
#include <freertos/queue.h>

#if FLORA_DEBUG
namespace {
struct Message {
    uint64_t ms;
    char tag[12];
    char text[172];
};
static_assert(sizeof(Message) == 192, "Queue size");
constexpr size_t eventSlots = 8;
static_assert(Config::LOG_QUEUE_SIZE > eventSlots, "No debug slots");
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

bool Logger::begin() {
    events = xQueueCreate(eventSlots, sizeof(Message));
    details = xQueueCreate(Config::LOG_QUEUE_SIZE - eventSlots, sizeof(Message));
    if (!events || !details ||
        xTaskCreatePinnedToCore(run, "LoggerTask", 4096, nullptr, 1, &worker, Config::Tasks::controlCore) != pdPASS) {
        if (events) vQueueDelete(events);
        if (details) vQueueDelete(details);
        events = details = nullptr;
        worker = nullptr;
        return false;
    }
    return true;
}

TaskHandle_t Logger::handle() { return worker; }
bool Logger::healthy() { return worker && !failed.load(); }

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
    }
}
#endif
