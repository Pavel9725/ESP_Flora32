#pragma once
#include "WaterLevel.h"

inline bool parseWaterConfig(const char* p, WaterSettings& value) {
    WaterSettings candidate;
    uint32_t* fields[] = {&candidate.emptyMm, &candidate.fullMm, &candidate.warning,
                          &candidate.stop, &candidate.resume};
    for (auto field : fields) {
        while (*p == ' ') ++p;
        if (*p < '0' || *p > '9') return false;
        uint32_t number = 0;
        while (*p >= '0' && *p <= '9') {
            const auto digit = unsigned(*p++ - '0');
            if (number > (UINT32_MAX - digit) / 10) return false;
            number = number * 10 + digit;
        }
        if (*p && *p != ' ') return false;
        *field = number;
        if (field == &candidate.fullMm && !*p) break;
    }
    if (*p || !candidate.valid()) return false;
    value = candidate;
    return true;
}
