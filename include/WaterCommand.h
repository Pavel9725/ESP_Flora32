#pragma once
#include "WateringPlan.h"
#include <string.h>

inline bool parseWaterCommand(const char* text, WateringPlan::Request& out) {
    using C = WateringPlan::Command;
    if (!strcmp(text, "MODE")) out = {C::Status};
    else if (!strcmp(text, "SET_MODE AUTO")) out = {C::Auto};
    else if (!strcmp(text, "SET_MODE MANUAL")) out = {C::Manual};
    else if (!strcmp(text, "SET_MODE OFF")) out = {C::Off};
    else if (!strcmp(text, "EMERGENCY_STOP")) out = {C::EmergencyStop};
    else if (!strcmp(text, "EMERGENCY_RESET")) out = {C::EmergencyReset};
    else {
        C cmd;
        const bool service = !strncmp(text, "SERVICE_", 8);
        if (!strncmp(text, "SERVICE_OPEN ", 13)) cmd = C::ServiceOpen;
        else if (!strncmp(text, "SERVICE_CLOSE ", 14)) cmd = C::ServiceClose;
        else if (!strncmp(text, "SERVICE_PUMP_ON ", 16)) cmd = C::ServicePumpOn;
        else if (!strncmp(text, "SERVICE_PUMP_OFF ", 17)) cmd = C::ServicePumpOff;
        else if (!strncmp(text, "SERVICE_KEEPALIVE ", 18)) cmd = C::ServiceKeepalive;
        else if (!strncmp(text, "WATER_FOR ", 10)) cmd = C::WaterFor;
        else if (!strncmp(text, "WATER_TO ", 9)) cmd = C::WaterTo;
        else if (!strncmp(text, "STOP ", 5)) cmd = C::Stop;
        else return false;
        const char* p = strchr(text, ' ') + 1;
        auto number = [&p](uint32_t& n) {
            if (*p < '0' || *p > '9') return false;
            n = 0;
            while (*p >= '0' && *p <= '9') {
                const unsigned digit = *p++ - '0';
                if (n > (UINT32_MAX - digit) / 10) return false;
                n = n * 10 + digit;
            }
            return true;
        };
        uint32_t zone, value = 0, id = 0;
        constexpr unsigned first = FLORA_PROTOTYPE ? 0 : 1;
        if (!number(zone) || zone < first || zone - first >= Config::MAX_ZONES) return false;
        if (cmd != C::Stop) {
            if (*p++ != ' ' || !number(value) || !value) return false;
            if (*p && (*p++ != ' ' || !number(id) || !id)) return false;
        }
        if (*p || (service && !id)) return false;
        out = {cmd, zone - first, value, id};
    }
    return true;
}
