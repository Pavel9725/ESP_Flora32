#pragma once
#include <math.h>
#include "config.h"

struct ClimateData {
    enum class Status { Starting, Valid, Error, Fault, Recovering };
    Status status = Status::Starting;
    float temperature = NAN, humidity = NAN;
    uint8_t errors = 0;
    uint64_t sampledAt = 0;

    bool valid() const { return status == Status::Valid; }
    bool fault() const { return errors >= Config::CLIMATE_MAX_ERRORS; }
    void accept(float t, float h, uint64_t now) {
        temperature = t;
        humidity = h;
        sampledAt = now;
        errors = 0;
        status = Status::Valid;
    }
    void reject() {
        temperature = humidity = NAN;
        if (!fault()) ++errors;
        status = fault() ? Status::Fault : Status::Error;
    }
};
