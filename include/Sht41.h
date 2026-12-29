#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Sht41 {
constexpr uint8_t measure = 0xFD, reset = 0x94;

inline uint8_t crc(const uint8_t* bytes) {
    uint8_t value = 0xFF;
    for (unsigned i = 0; i < 2; ++i) {
        value ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            value = (value << 1) ^ ((value & 0x80) ? 0x31 : 0);
    }
    return value;
}

inline bool decode(const uint8_t* frame, size_t length, float& t, float& h) {
    if (length != 6 || crc(frame) != frame[2] || crc(frame + 3) != frame[5]) return false;
    const uint16_t rawT = (frame[0] << 8) | frame[1];
    const uint16_t rawH = (frame[3] << 8) | frame[4];
    t = -45.0f + 175.0f * rawT / 65535.0f;
    const float rh = -6.0f + 125.0f * rawH / 65535.0f;
    h = rh < 0 ? 0 : rh > 100 ? 100 : rh;
    return true;
}
}
