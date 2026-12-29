#pragma once
#include "PumpGuard.h"

inline bool parsePumpConfig(const char* p, PumpSettings& out) {
    PumpSettings candidate;
    uint32_t* fields[] = {&candidate.minMa, &candidate.maxMa, &candidate.criticalMa,
        &candidate.offMaxMa, &candidate.startupMs, &candidate.underMs, &candidate.overMs,
        &candidate.retrySec, &candidate.retries};
    for (auto field : fields) {
        while (*p == ' ') ++p;
        if (*p < '0' || *p > '9') return false;
        uint32_t n = 0;
        while (*p >= '0' && *p <= '9') {
            const unsigned digit = *p++ - '0';
            if (n > (UINT32_MAX - digit) / 10) return false;
            n = 10 * n + digit;
        }
        if (*p && *p != ' ') return false;
        *field = n;
        if (!*p && field == &candidate.overMs) break;
    }
    if (*p || !candidate.valid()) return false;
    out = candidate;
    return true;
}
