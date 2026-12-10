#pragma once
#include <Arduino.h>

class Time {
public:
    static uint64_t uptimeMs();
    static uint32_t uptimeSec();
};