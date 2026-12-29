#include "NetworkTask.h"
#if !FLORA_PROTOTYPE
#include <WiFi.h>
#include <nvs_flash.h>
#include "Logger.h"

namespace {
struct NetworkConfig {
    char ssid[33]{}, password[65]{}, ntp[128]{}, timezone[64]{};
};

template<size_t N>
bool readString(nvs_handle_t h, const char* key, char (&buffer)[N]) {
    size_t length = N;
    return nvs_get_str(h, key, buffer, &length) == ESP_OK;
}

bool load(SystemState& state, NetworkConfig& cfg) {
    nvs_handle_t h;
    if (nvs_flash_init_partition("identity") != ESP_OK ||
        nvs_open_from_partition("identity", "factory", NVS_READONLY, &h) != ESP_OK)
        return false;
    uint32_t id = 0;
    if (nvs_get_u32(h, "device_id", &id) == ESP_OK && id != 0) state.deviceId = id;
    const bool ok = readString(h, "ssid", cfg.ssid) && cfg.ssid[0] &&
                    readString(h, "password", cfg.password);
    if (!readString(h, "ntp", cfg.ntp)) cfg.ntp[0] = 0;
    if (!readString(h, "timezone", cfg.timezone)) cfg.timezone[0] = 0;
    nvs_close(h);
    return ok;
}
}

void NetworkTask::run() {
    using Link = SystemState::Link;
    NetworkConfig cfg;
    if (!load(state_, cfg)) {
        Logger::event("Wi-Fi: нет настроек identity, автономная работа");
        for (;;) waitMs(1000);
    }
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    bool ntpStarted = false;
    for (;;) {
        state_.link = Link::Connecting;
        WiFi.begin(cfg.ssid, cfg.password);
        for (int i = 0; i < 30 && !WiFi.isConnected(); ++i) waitMs(500);
        if (WiFi.isConnected()) {
            state_.link = Link::Wifi;
            if (!ntpStarted && cfg.ntp[0]) {
                configTzTime(cfg.timezone[0] ? cfg.timezone : "UTC0", cfg.ntp);
                ntpStarted = true;
            }
            while (WiFi.isConnected()) waitMs(500);
        }
        state_.link = Link::Offline;
        WiFi.disconnect();
        waitMs(15000);
    }
}
#endif
