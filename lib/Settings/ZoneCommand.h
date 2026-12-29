#pragma once
#include "ZoneSettings.h"
#include <string.h>

// Аргументы Serial после номера зоны. Все поля применяются одной операцией.
inline bool parseZoneSettings(const char* args, ZoneSettings& value) {
    ZoneSettings candidate = value;
    if (!args || !*args) return false;
    while (*args) {
        const char* key = args;
        while (*args && *args != '=' && *args != ' ') ++args;
        const size_t length = args - key;
        if (*args != '=') return false;
        ++args;
        if (length == 9 && strncmp(key, "algorithm", length) == 0) {
            const size_t n = strcspn(args, " ");
            if (n == 5 && !strncmp(args, "PULSE", n)) candidate.algorithm = Algorithm::Pulse;
            else if (n == 10 && !strncmp(args, "CONTINUOUS", n)) candidate.algorithm = Algorithm::Continuous;
            else return false;
            args += n;
            while (*args == ' ') ++args;
            continue;
        }
        if (*args < '0' || *args > '9') return false;
        uint32_t number = 0;
        while (*args >= '0' && *args <= '9') {
            const uint32_t digit = *args++ - '0';
            if (number > (UINT32_MAX - digit) / 10) return false;
            number = number * 10 + digit;
        }
        if (*args && *args != ' ') return false;
        while (*args == ' ') ++args;

        const auto is = [key, length](const char* name) {
            return strlen(name) == length && strncmp(key, name, length) == 0;
        };
        if (is("maxWateringMs")) candidate.maxWateringMs = number;
        else if (is("pulseMs")) candidate.pulseMs = number;
        else if (is("cooldownMs")) candidate.cooldownMs = number;
        else if (is("maxCycleWateringMs")) candidate.maxCycleWateringMs = number;
        else if (number > UINT8_MAX) return false;
        else if (is("enabled") && number <= 1) candidate.enabled = number != 0;
        else if (is("moistureStart")) candidate.moistureStart = static_cast<uint8_t>(number);
        else if (is("moistureEnd")) candidate.moistureEnd = static_cast<uint8_t>(number);
        else if (is("maxFailedAttempts")) candidate.maxFailedAttempts = static_cast<uint8_t>(number);
        else if (is("minMoistureGain")) candidate.minMoistureGain = static_cast<uint8_t>(number);
        else return false;
    }
    if (!validate(candidate)) return false;
    value = candidate;
    return true;
}
