#pragma once
#include "config.h"

struct PumpSettings {
    uint32_t minMa = 0, maxMa = 0, criticalMa = 0, offMaxMa = 0;
    uint32_t startupMs = 0, underMs = 0, overMs = 0;
    uint32_t retrySec = 60, retries = 3;

    bool valid() const {
        return offMaxMa < minMa && minMa < maxMa && maxMa < criticalMa &&
               startupMs <= 300000 && underMs <= 300000 && overMs <= 300000 &&
               retries <= 3 && retrySec >= 60 && retrySec <= UINT32_MAX / 1000;
    }
};

enum class PumpFault : uint8_t {
    None, Unconfigured, Meter, NoCurrent, Underload, Overload, Critical, OffCurrent
};

inline const char* pumpFaultName(PumpFault fault) {
    switch (fault) {
        case PumpFault::None: return "OK";
        case PumpFault::Unconfigured: return "UNCONFIGURED";
        case PumpFault::Meter: return "METER";
        case PumpFault::NoCurrent: return "NO_CURRENT";
        case PumpFault::Underload: return "UNDERLOAD";
        case PumpFault::Overload: return "OVERLOAD";
        case PumpFault::Critical: return "CRITICAL";
        case PumpFault::OffCurrent: return "OFF_CURRENT";
    }
    return "UNKNOWN";
}

struct PumpStatus {
    PumpFault fault;
    uint32_t ma, retries;
    uint64_t retryAt;
    bool running, valid, locked, allowed;
};

// Один экземпляр на насос, независимо от выбранной грядки.
class PumpGuard {
    using F = PumpFault;
    PumpSettings cfg;
    F fault = F::None, pending = F::None;
    uint32_t ma = 0, retries = 0;
    uint64_t started = 0, stopped = 0, last = 0, since = 0, stableSince = 0;
    bool on = false, measured = false, locked = false, trip = false;
    bool retry = false, stable = false, meterFailed = false;
    bool awaitingOff = false;

    void fail(F cause) {
        stable = false;
        pending = F::None;
        if (on) trip = true;
        if (cause == F::Meter) meterFailed = true;
        if (cause == F::OffCurrent || cause == F::Critical) {
            if (fault != F::OffCurrent) fault = cause;
            locked = true;
            retry = false;
        } else if (!locked && cause != F::Meter) {
            fault = cause;
            retry = true;
            if (retries >= cfg.retries) locked = true;
        }
    }

public:
    const PumpSettings& settings() const { return cfg; }

    void configure(const PumpSettings& value) {
        cfg = value;
        awaitingOff = measured = stable = false;
        pending = F::None;
        if (on) trip = true;
        if (retry && cfg.valid() && retries >= cfg.retries) locked = true;
    }

    // При штатной остановке клапан может оставаться открытым до первого
    // измерения покоя. Разрешение на новый пуск остаётся снятым.
    bool waitingOffSample(uint64_t now) const {
        return awaitingOff && !locked && now - stopped < Config::CURRENT_RUN_AGE_MS;
    }

    uint64_t expires() const {
        return last + (on ? Config::CURRENT_RUN_AGE_MS : Config::CURRENT_IDLE_AGE_MS);
    }

    PumpStatus status(uint64_t now) const {
        const bool fresh = measured && now >= last && now < expires();
        const uint64_t readyAt = retry && !locked && !on ? stopped + uint64_t(cfg.retrySec) * 1000 : 0;
        const bool starting = on && !measured && !trip && now < expires();
        const bool permit = cfg.valid() && !locked && !trip && now >= readyAt &&
                            (on ? (fresh || starting) : fresh && ma <= cfg.offMaxMa);
        const auto alarm = locked ? fault : !cfg.valid() ? F::Unconfigured :
                           (meterFailed || (!fresh && !starting)) ? F::Meter : fault;
        return {alarm, ma, retries, readyAt, on, fresh, locked, permit};
    }

    // Смена команды обнуляет достоверность замера предыдущей фазы.
    bool output(bool running, uint64_t now) {
        if (on == running) return true;
        if (running) {
            if (!status(now).allowed) return false;
            if (retry) ++retries;
            started = now;
        } else {
            stopped = now;
            if (retry && retries >= cfg.retries) locked = true;
        }
        awaitingOff = !running && !trip;
        on = running;
        last = now;
        trip = measured = stable = false;
        pending = F::None;
        return true;
    }

    void observe(bool valid, uint32_t currentMa, uint64_t now) {
        if (on && now >= expires()) fail(F::Meter);
        last = now;
        awaitingOff = false;
        measured = valid;
        if (!valid) { fail(F::Meter); return; }
        ma = currentMa;
        if (!cfg.valid()) return;
        if (!on) {
            if (ma > cfg.offMaxMa) fail(F::OffCurrent);
            else meterFailed = false;
            return;
        }
        // Критический предел действует с первого измерения, даже в пусковом окне.
        if (ma >= cfg.criticalMa) { fail(F::Critical); return; }
        if (trip || now - started < cfg.startupMs) return;
        if (ma >= cfg.minMa && ma <= cfg.maxMa) {
            pending = F::None;
            if (!stable) { stable = true; stableSince = now; }
            if (now - stableSince >= Config::CURRENT_STABLE_MS) {
                retries = 0;
                retry = false;
                fault = F::None;
            }
            return;
        }
        stable = false;
        const auto kind = ma > cfg.maxMa ? F::Overload : F::Underload;
        if (kind != pending) { since = now; pending = kind; }
        if (now - since >= (kind == F::Overload ? cfg.overMs : cfg.underMs))
            fail(ma <= cfg.offMaxMa ? F::NoCurrent : kind);
    }

    bool reset(uint64_t now) {
        if (!locked || on || !cfg.valid() || !status(now).valid || ma > cfg.offMaxMa) return false;
        locked = retry = false;
        fault = F::None;
        retries = 0;
        return true;
    }
};
