#include "IrrigationManager.h"
#include "Logger.h"
#include "SystemTime.h"
#if !FLORA_PROTOTYPE
#include <Wire.h>
#include "I2cBus.h"

namespace {
struct PcfBus {
    I2cBus lock;
    bool write(uint8_t mask) {
        if (!lock) return false;
        Wire.beginTransmission(uint8_t(Config::PCF_ADDR));
        const bool queued = Wire.write(mask) == 1;
        return Wire.endTransmission() == 0 && queued;
    }
    bool read(uint8_t& value) {
        if (!lock || Wire.requestFrom(uint8_t(Config::PCF_ADDR), size_t{1}) != 1) return false;
        const int data = Wire.read();
        if (data < 0) return false;
        value = uint8_t(data);
        return true;
    }
};
}

void ValveMonitor::run() {
    for (;;) {
        xSemaphoreTake(state._mutex, portMAX_DELAY);
        const bool running = state._pumpActive;
        const auto generation = state._generation;
        const auto mask = state.valveMask.load();
        xSemaphoreGive(state._mutex);
        if (running) {
            const auto at = SystemTime::uptimeMs();
            uint8_t pins = 0;
            bool ok;
            {
                PcfBus bus;
                ok = bus.read(pins) && pins == mask;
            }
            xSemaphoreTake(state._mutex, portMAX_DELAY);
            if (state._pumpActive && state._generation == generation) {
                if (!ok || SystemTime::uptimeMs() >= state._portDeadline)
                    state.expanderReady = false;
                else state._portDeadline = at + Config::PCF_MAX_AGE_MS;
            }
            xSemaphoreGive(state._mutex);
            if (!state.expanderReady.load())
                xEventGroupSetBits(state._stops, SystemState::settingsChanged);
        }
        waitMs(Config::PCF_POLL_MS);
    }
}

bool IrrigationManager::checkPort(bool recover) {
    PcfBus bus;
    return recover ? port.close(bus) : port.verify(bus);
}
#endif

IrrigationManager::IrrigationManager(SystemState& state) : _state(state) {}

void IrrigationManager::begin() {
    pinMode(Config::PUMP_PIN, OUTPUT);
    digitalWrite(Config::PUMP_PIN, LOW);

#if FLORA_PROTOTYPE
    for (uint8_t i = 0; i < Config::ZONES_COUNT; i++) {
        pinMode(Config::VALVE_PINS[i], OUTPUT);
        digitalWrite(Config::VALVE_PINS[i], LOW);
    }
    _state.expanderReady = true;
#else
    _state.expanderReady = checkPort(true);
#endif
}

// Команды записи на I²C выполняются только при выключенном насосе.
bool IrrigationManager::apply(const WateringPlan::Change& change) {
    using Action = WateringPlan::Action;
    const auto zone = change.zone;
    const auto action = change.action;
    if (action == Action::Start) {
        if (zone >= _state.zoneCount() || !_state._valveActive[zone] ||
            _state.valveMask.load() != (1U << zone)) return false;
#if !FLORA_PROTOTYPE
        _state._portDeadline = SystemTime::uptimeMs() + Config::PCF_MAX_AGE_MS;
#endif
        digitalWrite(Config::PUMP_PIN, HIGH);
        _state._pumpActive = true;
        return true;
    }
    if (action == Action::PumpOff || action == Action::Stop) {
        digitalWrite(Config::PUMP_PIN, LOW);
        if (_state._pumpActive) {
            _state._pumpActive = false;
            _state._guard.output(false, SystemTime::uptimeMs());
            ++_state._generation;
        }
        if (action == Action::PumpOff || change.deferClose) return true;
    } else if (action != Action::Open && action != Action::Close) return true;

    const bool open = action == Action::Open;
    if (_state._pumpActive || zone >= _state.zoneCount()) return false;
#if FLORA_PROTOTYPE
    if (zone >= Config::ZONES_COUNT) return false;
    digitalWrite(Config::VALVE_PINS[zone], open ? HIGH : LOW);
#else
    PcfBus bus;
    if (!(open ? port.open(bus, zone, _state.zoneCount()) : port.close(bus))) return false;
#endif
    _state._valveActive[zone] = open;
    _state.valveMask = open ? uint8_t(1U << zone) : 0;
    _state._plan.valveConfirmed(SystemTime::uptimeMs());
    return true;
}

void IrrigationManager::report(const WateringPlan::Change& change, bool wasRunning) {
    using Action = WateringPlan::Action;
    using Reason = WateringPlan::Reason;
    char msg[168];
    if (change.action == Action::Open) {
        snprintf(msg, sizeof(msg), "Зона %u: подана команда открытия клапана", change.zone + 1);
    } else if (change.action == Action::Start) {
        snprintf(msg, sizeof(msg), "Зона %u: полив начался; влажность %u%%",
                 change.zone + 1, change.moisture);
    } else if (change.action == Action::PumpOff) {
        snprintf(msg, sizeof(msg), "Зона %u: насос выключен, сервисный клапан открыт", change.zone + 1);
    } else if (change.action == Action::Block) {
        snprintf(msg, sizeof(msg), "Зона %u: полив заблокирован, %s",
                 change.zone + 1, change.reason == Reason::NoGain ?
                 "нет прироста влажности" : "исчерпан лимит цикла");
    } else if (change.action == Action::Stop ||
               (change.action == Action::Idle && change.reason != Reason::Normal)) {
        const char* reason = "ошибка датчика";
        switch (change.reason) {
            case Reason::Pump: reason = "защита насоса"; break;
            case Reason::Water: reason = "недостаточный или недостоверный уровень воды"; break;
            case Reason::ServiceClosed: reason = "сервис завершён"; break;
            case Reason::LinkLost: reason = "потеря управляющей связи"; break;
            case Reason::ServiceLimit: reason = "лимит сервиса"; break;
            case Reason::Emergency: reason = "аварийная остановка"; break;
            case Reason::Interrupted: reason = "остановка оператором"; break;
            case Reason::Switched: reason = "переключение зоны"; break;
            case Reason::ManualDone: reason = "ручная подача завершена"; break;
            case Reason::Wet: reason = "цель достигнута"; break;
            case Reason::Timeout: reason = "тайм-аут"; break;
            case Reason::Stale: reason = "замер устарел"; break;
            case Reason::Calibration: reason = "калибровка"; break;
            case Reason::NoGain: reason = "нет прироста"; break;
            case Reason::Disabled: reason = "зона выключена"; break;
            case Reason::CycleLimit: reason = "лимит цикла"; break;
            case Reason::NoDemand: reason = "полив уже не требуется"; break;
            default: break;
        }
        if (wasRunning) {
            snprintf(msg, sizeof(msg), "Зона %u: полив завершён; %llu мс; %s; пауза %lu мс",
                     change.zone + 1, (unsigned long long)change.duration, reason,
                     (unsigned long)change.cooldownMs);
        } else {
            snprintf(msg, sizeof(msg), "Зона %u: подача запрещена, клапан выключен; %s", change.zone + 1, reason);
        }
    } else return;
    Logger::event(msg);
}

#if !FLORA_PROTOTYPE
#if FLORA_DEBUG
void IrrigationManager::scan() {
    unsigned found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        uint8_t err;
        {
            I2cBus bus;
            if (!bus) {
                Logger::event("I2C: шина недоступна");
                return;
            }
            Wire.beginTransmission(addr);
            err = Wire.endTransmission();
        }
        if (err == 0) {
            ++found;
            Logger::debug("I2C", "ACK 0x%02X", addr);
        } else if (err != 2) {
            Logger::debug("I2C", "Scan aborted at 0x%02X, error %u", addr, err);
            return;
        }
        if ((addr & 7) == 7) waitMs(1);
    }
    Logger::debug("I2C", "Found %u, PCF8574 expected at 0x%02X", found, Config::PCF_ADDR);
}
#endif

#endif

void IrrigationManager::run() {
    using Action = WateringPlan::Action;
    uint32_t delayMs = 0;
#if !FLORA_PROTOTYPE
    uint64_t nextCheck = 0;
    bool previous = _state.expanderReady.load();
#endif
    while (true) {
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        const EventBits_t stops = _state.waitForStops(delayMs);
#if !FLORA_PROTOTYPE
        // До пуска проверяем порт заново. При работе опрашиваем без мьютекса
        // состояния, чтобы не задерживать приём команд и измерений.
#if FLORA_DEBUG
        if (!_state._pumpActive && !_state.valveMask.load() && _scan.exchange(false)) scan();
#endif
        const auto before = SystemTime::uptimeMs();
        const bool recover = !_state.expanderReady.load();
        if (!_state._pumpActive && (before >= nextCheck || (!recover && port.mask()))) {
            if (recover) digitalWrite(Config::PUMP_PIN, LOW);
            const bool ok = checkPort(recover);
            if (!ok) digitalWrite(Config::PUMP_PIN, LOW);
            _state.expanderReady = ok;
            nextCheck = before + (ok && port.mask() ? Config::PCF_POLL_MS : Config::PCF_IDLE_MS);
        }
#endif
        xSemaphoreTake(_state._mutex, portMAX_DELAY);
        const bool wasRunning = _state._pumpActive;
        const auto now = SystemTime::uptimeMs();
#if !FLORA_PROTOTYPE
        // После долгого отказа отсчитывать паузу переключения от
        // подтверждённого закрытия, а не от первой неудачной записи.
        if (recover && _state.expanderReady.load()) _state._plan.valveConfirmed(now);
        if (_state._pumpActive && now >= _state._portDeadline) _state.expanderReady = false;
#endif
        const bool active = _state._plan.strictWater(now);
        _state._water.expire(now, active);
        const auto water = _state._water.snapshot(now, active);
        _state._plan.waterPermit(water.allowed() ? water.expiry(active) : 0);
        const bool hardware = _state.expanderReady.load() && !_state.critical && _state._soilCycleComplete;
        if (!hardware || !_state._guard.waitingOffSample(now))
            _state._plan.pumpPermit(hardware && _state._guard.status(now).allowed);
        const auto change = _state._plan.step(now, _state._soil, stops);
        bool ok = _state.expanderReady.load();
        if (change.action == Action::Start) {
#if !FLORA_PROTOTYPE
            ok = ok && port.matches(change.zone);
#endif
            ok = ok && hardware && water.allowed() && _state._guard.output(true, now);
            if (ok) ++_state._generation;
        }
        if (ok) ok = apply(change);
        if (!ok) {
            digitalWrite(Config::PUMP_PIN, LOW);
            if (_state._guard.status(now).running) {
                _state._guard.output(false, SystemTime::uptimeMs());
                ++_state._generation;
            }
            _state._pumpActive = false;
            _state.expanderReady = false;
            _state.valveMask = 0;
            for (auto& valve : _state._valveActive) valve = false;
            _state._plan.pumpPermit(false);
            if (!_state._plan.outputsIdle()) _state._plan.step(now, _state._soil, stops);
        }
        const auto after = SystemTime::uptimeMs();
        delayMs = _state._plan.waitMs(after, _state._soil);
        if (_state._guard.waitingOffSample(after) && delayMs > Config::CURRENT_RUN_MS)
            delayMs = Config::CURRENT_RUN_MS;
        if (_state._pumpActive) {
            const auto expiry = _state._guard.expires();
            if (expiry <= after) delayMs = 0;
            else if (expiry - after < delayMs) delayMs = uint32_t(expiry - after);
        }
#if !FLORA_PROTOTYPE
        const auto portDeadline = _state._portDeadline;
#endif
        xSemaphoreGive(_state._mutex);
#if !FLORA_PROTOTYPE
        if (previous != ok) {
            Logger::event(ok ? "PCF8574: порт 0x00 подтверждён" : "PCF8574: отказ, насос выключен");
            previous = ok;
            if (!ok) nextCheck = 0; // сразу попытаться закрыть все клапаны
        }
        if (ok && change.action == Action::Open) nextCheck = after;
        if (_state._pumpActive) {
            if (portDeadline <= after) delayMs = 0;
            else if (portDeadline - after < delayMs)
                delayMs = uint32_t(portDeadline - after);
        } else if (nextCheck <= after) delayMs = 0;
        else if (nextCheck - after < delayMs) delayMs = uint32_t(nextCheck - after);
#endif
        if (ok) report(change, wasRunning);
    }
}
