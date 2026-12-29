#pragma once
#include "config.h"

namespace SoilSampling {
inline bool inRange(int value) {
    return value >= Config::SOIL_RAW_MIN_VALID && value <= Config::SOIL_RAW_MAX_VALID;
}

inline int median(int (&values)[Config::MUX_SAMPLES]) {
    static_assert(Config::MUX_SAMPLES % 2 == 1, "Odd sample count required");
    for (unsigned i = 1; i < Config::MUX_SAMPLES; ++i) {
        int key = values[i];
        unsigned j = i;
        while (j && values[j - 1] > key) {
            values[j] = values[j - 1];
            --j;
        }
        values[j] = key;
    }
    return values[Config::MUX_SAMPLES / 2];
}

inline uint8_t percent(int raw, int dry, int wet) {
    if (raw >= dry) return 0;
    if (raw <= wet) return 100;
    return static_cast<uint8_t>((dry - raw) * 100 / (dry - wet));
}

struct Health {
    uint8_t remaining = 0;
    bool observe(int raw) {
        if (!inRange(raw)) remaining = 3;
        else if (remaining) --remaining;
        return !remaining;
    }
};

struct Session {
    enum class Step { Idle, AwaitDry, Dry, AwaitWet, Wet };
    enum class Result { Idle, Progress, Gap, Range, Unstable, DryReady, Span, PairReady };
    Step step = Step::Idle;
    uint8_t zone = Config::MAX_ZONES;
    uint64_t started = 0;
    int dry = -1, wet = -1;
    unsigned samples = 0;
    uint64_t previous = 0;
    int low = 0, high = 0, sum = 0;
    static constexpr unsigned target = 10;
    static constexpr int minSpan = 400;

    bool active() const { return step != Step::Idle; }
    bool expired(uint64_t now) const {
        return active() && now >= started && now - started >= Config::CALIBRATION_TIMEOUT_MS;
    }
    bool begin(uint8_t index, uint64_t now) {
        if (active() || index >= Config::MAX_ZONES) return false;
        *this = Session{};
        zone = index;
        step = Step::AwaitDry;
        started = now;
        return true;
    }
    bool collect(bool isWet) {
        if (step != (isWet ? Step::AwaitWet : Step::AwaitDry)) return false;
        step = isWet ? Step::Wet : Step::Dry;
        samples = 0;
        sum = 0;
        return true;
    }
    Result observe(int raw, uint64_t sampledAt) {
        if (step != Step::Dry && step != Step::Wet) return Result::Idle;
        const bool isWet = step == Step::Wet;
        if (samples && sampledAt - previous >= 2 * Config::SOIL_CALIB_INTERVAL_MS) {
            step = isWet ? Step::AwaitWet : Step::AwaitDry;
            return Result::Gap;
        }
        previous = sampledAt;
        if (!samples || raw < low) low = raw;
        if (!samples || raw > high) high = raw;
        if (!inRange(raw) || high - low > Config::CALIBRATION_SPREAD) {
            step = isWet ? Step::AwaitWet : Step::AwaitDry;
            return !inRange(raw) ? Result::Range : Result::Unstable;
        }
        sum += raw;
        if (++samples < target) return Result::Progress;
        const int point = (sum + int(target / 2)) / int(target);
        step = Step::AwaitWet;
        if (!isWet) {
            dry = point;
            return Result::DryReady;
        }
        if (dry - point < minSpan) return Result::Span;
        wet = point;
        return Result::PairReady;
    }
};
}
