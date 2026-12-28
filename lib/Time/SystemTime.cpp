#include "SystemTime.h"
#include <esp_timer.h>

uint64_t SystemTime::uptimeMs() {
    return static_cast<uint64_t>(esp_timer_get_time()) / 1000ULL;
}

uint64_t SystemTime::uptimeSec() {
    return uptimeMs() / 1000ULL;
}
