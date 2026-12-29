#pragma once
#include "config.h"
#include "ZoneSettings.h"

enum class SoilStatus : uint8_t { Waiting, Uncalibrated, Calibrating, Fault, Valid, Stale };

struct SoilData {
    uint8_t percent = 0;
    SoilStatus status = SoilStatus::Waiting;
    uint64_t sampledAt = 0;
    bool editing = false;
    int raw = -1;

    SoilStatus at(uint64_t now, bool watering = false) const {
        if (status == SoilStatus::Valid && now >= sampledAt &&
            now - sampledAt >= (watering ? Config::SOIL_ACTIVE_AGE_MS : Config::SOIL_MAX_AGE_MS)) return SoilStatus::Stale;
        return status;
    }
};

// Единственный активный клапан. Время работы насоса учитывается отдельно.
class WateringPlan {
public:
    static constexpr uint8_t none = Config::MAX_ZONES;
    enum class Mode { Auto, Manual, Off };
    enum class Command { Status, Auto, Manual, Off, WaterFor, WaterTo, Stop, EmergencyStop, EmergencyReset,
                         ServiceOpen, ServiceClose, ServicePumpOn, ServicePumpOff, ServiceKeepalive };
    enum class Reply { Ok, Duplicate, Rejected, Locked };
    struct Request {
        Command command;
        unsigned zone = none;
        uint32_t value = 0; // секунды, проценты или номер сервисной операции
        uint32_t id = 0;    // 0 — локальная команда без повторной доставки
        uint32_t session = 1; // 1 — локальная консоль, отдельный ключ для каждого подключения
    };
    enum class Phase { Ready, Opening, Watering, Soaking, Disabled, Blocked };
    enum class Action { Idle, Open, Start, Stop, Close, Block, PumpOff };
    enum class Reason { Normal, Wet, Timeout, Sensor, Stale, Calibration, Disabled, NoGain, CycleLimit, NoDemand, Interrupted, Emergency, ManualDone, Switched, ServiceClosed, LinkLost, ServiceLimit, Water, Pump };
    struct Change {
        Action action;
        uint8_t zone;
        Reason reason = Reason::Normal;
        uint64_t duration = 0;
        uint8_t moisture = 0;
        uint32_t cooldownMs = 0;
        bool deferClose = false;
    };

    struct Timing {
        uint32_t openMs = Config::PUMP_START_DELAY_MS;
        uint32_t closeMs = Config::VALVE_CLOSE_DELAY_MS;
        uint32_t switchMs = Config::ZONE_SWITCH_DELAY_MS;
        uint32_t restartMs = Config::PUMP_RESTART_MS;
    };
    // Задержки считаем от подтверждения порта, включая время обмена I²C.
    void valveConfirmed(uint64_t now) {
        if (active != none && !running) openedAt = now;
        else if (outputsIdle() && hasClosed) closedAt = now;
    }
    void setTiming(Timing value) { timing = value; }
    bool demand(uint8_t zone) const { return zone < count && zones[zone].cycle.demand; }

    // Сохраняем запрос остановки даже при быстром восстановлении измерителя.
    void pumpPermit(bool allowed) {
        pumpAllowed = allowed;
        if (!allowed) {
            pending = {};
            if (servicing()) service.end = Reason::Pump;
            if (!outputsIdle()) pumpTrip = true;
        }
    }
    bool pumpReady() const { return pumpAllowed && !pumpTrip; }

    // Абсолютный срок допуска по монотонным часам. Нулевой срок запрещает полив.
    void waterPermit(uint64_t until) {
        waterUntil = until;
        if (!until) {
            pending = {};
            if (servicing()) service.end = Reason::Water;
            if (active != none || closing != none) waterTrip = true;
        }
    }
    bool waterReady(uint64_t now) const { return !waterTrip && now < waterUntil; }

    Mode mode() const { return currentMode; }
    bool emergency() const { return latched; }
    bool manualRunning() const { return running && (manual.zone != none || servicing()); }
    bool servicing() const { return service.zone != none; }
    uint32_t serviceOperation() const { return service.operation; }
    bool serviceValveOpen() const { return servicing() && active != none; }
    void disconnect(uint32_t session) {
        if (servicing() && session == service.session) service.end = Reason::LinkLost;
    }
    bool pendingStart() const { return pending.zone != none; }

    void pauseForCalibration(bool pause) {
        calibrating = pause;
        if (pause) {
            pending = {};
            if (servicing()) service.end = Reason::Calibration;
        }
    }

    Reply command(Request req, uint64_t now, const SoilData* data) {
        if ((req.command == Command::WaterFor || req.command == Command::WaterTo ||
             req.command == Command::ServiceOpen || req.command == Command::ServicePumpOn) &&
            (!waterReady(now) || !pumpReady())) return Reply::Locked;
        switch (req.command) {
            case Command::Status: return Reply::Ok;
            case Command::ServiceOpen:
            case Command::ServiceClose:
            case Command::ServicePumpOn:
            case Command::ServicePumpOff:
            case Command::ServiceKeepalive:
                return serviceCommand(req, now, data);
            case Command::EmergencyStop:
                latched = true;
                if (servicing()) service.end = Reason::Emergency;
                pending = {};
                for (auto& z : zones) {
                    z.cycle.demand = z.cycle.checkGain = false;
                    z.afterStop = now + 1;
                }
                return Reply::Ok;
            case Command::EmergencyReset:
                if (!outputsIdle()) return Reply::Rejected;
                latched = false;
                return Reply::Ok;
            case Command::Stop:
                if (req.zone >= count) return Reply::Rejected;
                if (pending.zone == req.zone) pending = {};
                if (service.zone == req.zone) service.end = Reason::Interrupted;
                else if (active == req.zone) interrupt = true;
                zones[req.zone].afterStop = now + 1;
                return Reply::Ok;
            case Command::Off:
                currentMode = Mode::Off;
                pending = {};
                if (servicing()) service.end = Reason::Interrupted;
                else if (active != none) interrupt = true;
                for (auto& z : zones) z.cycle.demand = false;
                return Reply::Ok;
            case Command::Auto:
            case Command::Manual:
                if (latched) return Reply::Locked;
                currentMode = req.command == Command::Auto ? Mode::Auto : Mode::Manual;
                if (!servicing() && currentMode == Mode::Manual && active != none && manual.zone == none)
                    interrupt = true;
                return Reply::Ok;
            case Command::WaterFor:
            case Command::WaterTo: break;
            default: return Reply::Rejected;
        }
        if (servicing()) return Reply::Locked;
        if (req.id && req.id <= lastId) return Reply::Duplicate;
        if (latched || calibrating || currentMode == Mode::Off || interrupt) return Reply::Locked;
        if (req.zone >= count || !req.value || active == req.zone) return Reply::Rejected;
        const auto& s = zones[req.zone].settings;
        Manual job;
        job.zone = static_cast<uint8_t>(req.zone);
        job.target = s.moistureEnd;
        job.duration = s.deliveryLimit();
        if (req.command == Command::WaterFor) {
            if (req.value > ZoneSettings::MAX_CONTINUOUS_MS / 1000) return Reply::Rejected;
            if (req.value * 1000 < job.duration) job.duration = req.value * 1000;
        } else {
            if (req.value > s.moistureEnd) return Reply::Rejected;
            job.target = static_cast<uint8_t>(req.value);
        }
        if (!eligible(job, now, data)) return Reply::Rejected;
        pending = job;
        if (req.id) lastId = req.id;
        return Reply::Ok;
    }
    bool outputsIdle() const { return active == none && closing == none; }
    // Опрос учащается при открытии, строгий срок действует к моменту пуска.
    bool strictWater(uint64_t now) const {
        return running || closing != none || (active != none && now >= openedAt + timing.openMs);
    }
    void scaleChanged(uint8_t zone) {
        if (zone < count) zones[zone].cycle.checkGain = false;
    }

    bool resize(unsigned requested) {
        if (!Config::validZoneCount(requested) || !outputsIdle()) return false;
        for (unsigned i = requested; i < count; ++i) zones[i] = Zone{};
        if (servicing() && service.zone >= requested) service = {};
        if (pending.zone >= requested) pending = {};
        count = static_cast<uint8_t>(requested);
        if (next >= count) next = 0;
        return true;
    }

    ZoneSettings settings(uint8_t zone) const {
        if (zone >= count) return ZoneSettings{false};
        return zones[zone].settings;
    }

    void beginWrite(uint8_t zone, const ZoneSettings& value) {
        if (zone >= count || !validate(value)) return;
        auto& z = zones[zone];
        z.writing = true;
        if (zone != active) return;
        if (!value.enabled) stopRequested = true;
        auto& s = z.settings;
        s.cooldownMs = value.cooldownMs;
        if (value.moistureEnd < s.moistureEnd) s.moistureEnd = value.moistureEnd;
        if (value.deliveryLimit() < s.deliveryLimit()) {
            s.algorithm = value.algorithm;
            s.pulseMs = value.pulseMs;
            s.maxWateringMs = value.maxWateringMs;
        }
        if (value.maxCycleWateringMs < s.maxCycleWateringMs) s.maxCycleWateringMs = value.maxCycleWateringMs;
        if (value.maxFailedAttempts < s.maxFailedAttempts) s.maxFailedAttempts = value.maxFailedAttempts;
    }

    bool configure(uint8_t zone, const ZoneSettings& value) {
        if (zone >= count || !validate(value)) return false;
        // Быстрое выключение и включение не должно отменить запрос остановки.
        if (zone == service.zone && !value.enabled) service.end = Reason::Disabled;
        if (zone == pending.zone && !value.enabled) pending = {};
        if (zone == active && !value.enabled) stopRequested = true;
        auto& z = zones[zone];
        if (z.available) z.available = z.stoppedAt + value.cooldownMs;
        z.settings = value;
        z.writing = false;
        return true;
    }

    Phase phase(uint8_t zone, uint64_t now) const {
        if (zone >= count) return Phase::Disabled;
        const auto& z = zones[zone];
        if (!z.settings.enabled) return Phase::Disabled;
        if (zone == active) return running ? Phase::Watering : Phase::Opening;
        if (z.cycle.blocked != Reason::Normal) return Phase::Blocked;
        return now < z.available ? Phase::Soaking : Phase::Ready;
    }

    Reason fault(uint8_t zone) const {
        return zone < count ? zones[zone].cycle.blocked : Reason::Normal;
    }

    bool clearFault(uint8_t zone) {
        if (fault(zone) == Reason::Normal) return false;
        zones[zone].cycle = {};
        return true;
    }

    Change step(uint64_t now, const SoilData* data, uint32_t stops) {
        if (now >= waterUntil) waterPermit(0);
        if (outputsIdle()) waterTrip = pumpTrip = false;
        if (servicing()) return serviceStep(now, data, stops);
        if (closing != none) {
            if (pumpReady() && waterReady(now) && !calibrating && !latched && now < pumpStoppedAt + timing.closeMs) return {Action::Idle, none};
            const auto zone = closing;
            closing = none;
            closedAt = now;
            return {Action::Close, zone};
        }
        if (pending.zone != none && ((stops & (1U << pending.zone)) ||
            !eligible(pending, now, data))) pending = {};
        if (active != none) {
            const auto change = updateActive(now, data, stops);
            if (change.action != Action::Idle) return change;
        }
        if (!pumpReady() || !waterReady(now) || calibrating || latched || currentMode == Mode::Off) return {Action::Idle, none};
        if (pending.zone != none) {
            if (now < openAt() || data[pending.zone].at(now + timing.openMs, true) != SoilStatus::Valid)
                return {Action::Idle, none};
            manual = pending;
            pending = {};
            active = manual.zone;
            openedAt = now;
            return {Action::Open, active};
        }
        if (currentMode == Mode::Manual) return {Action::Idle, active};
        return checkZones(now, data, stops);
    }

    uint32_t waitMs(uint64_t now, const SoilData* data) const {
        uint64_t deadline = now + Config::IRRIG_CHECK_INTERVAL_MS;
        if (servicing()) {
            const auto& z = zones[service.zone];
            auto shorten = [&](uint64_t t) { if (t < deadline) deadline = t; };
            shorten(service.started + Config::SERVICE_LIMIT_MS);
            shorten(service.confirmed + Config::SERVICE_LOSS_MS);
            if (active != none) shorten(data[active].sampledAt + Config::SOIL_ACTIVE_AGE_MS);
            if (running) {
                shorten(pumpAt + z.settings.deliveryLimit());
                if (z.cycle.usedMs < z.settings.maxCycleWateringMs)
                    shorten(pumpAt + z.settings.maxCycleWateringMs - z.cycle.usedMs);
            }
        } else if (closing != none) {
            deadline = pumpStoppedAt + timing.closeMs;
            if (deadline > now + Config::IRRIG_CHECK_INTERVAL_MS) deadline = now + Config::IRRIG_CHECK_INTERVAL_MS;
        } else if (active != none) {
            const auto& z = zones[active];
            const auto& s = z.settings;
            uint64_t limit = startAt();
            if (running) {
                const uint64_t left = z.cycle.usedMs < s.maxCycleWateringMs ?
                                      s.maxCycleWateringMs - z.cycle.usedMs : 0;
                const auto maxMs = manual.zone != none && manual.duration < s.deliveryLimit() ?
                                   manual.duration : s.deliveryLimit();
                limit = pumpAt + (left < maxMs ? left : maxMs);
            }
            const auto expiry = data[active].sampledAt + Config::SOIL_ACTIVE_AGE_MS;
            if (limit < deadline) deadline = limit;
            if (expiry < deadline) deadline = expiry;
        } else if (openAt() > now && openAt() < deadline) {
            deadline = openAt();
        }
        if ((!outputsIdle() || servicing() || pendingStart()) && waterUntil < deadline)
            deadline = waterUntil;
        return deadline > now ? static_cast<uint32_t>(deadline - now) : 1;
    }

private:
    struct Cycle {
        uint64_t usedMs = 0;
        uint8_t before = 0;
        uint8_t failed = 0;
        bool demand = false;
        bool checkGain = false;
        Reason blocked = Reason::Normal;
    };
    struct Zone {
        ZoneSettings settings;
        bool writing = false;
        uint64_t available = 0, stoppedAt = 0, afterStop = 0;
        Cycle cycle;
    };
    struct Manual {
        uint8_t zone = none, target = 0;
        uint32_t duration = 0;
    };
    Manual pending, manual;
    uint32_t lastId = 0;
    uint64_t waterUntil = 0;
    bool waterTrip = false, pumpAllowed = false, pumpTrip = false;
    Mode currentMode = Mode::Auto;
    bool latched = false, interrupt = false;
    Zone zones[Config::MAX_ZONES]{};

    bool eligible(const Manual& job, uint64_t now, const SoilData* data) const {
        const auto& z = zones[job.zone];
        const auto& sample = data[job.zone];
        const auto& s = z.settings;
        const auto& c = z.cycle;
        return !z.writing && s.enabled && c.blocked == Reason::Normal &&
               now >= z.available && sample.sampledAt >= z.available && sample.sampledAt >= z.afterStop &&
               sample.at(now) == SoilStatus::Valid && sample.percent < job.target &&
               sample.percent < s.moistureEnd && c.usedMs < s.maxCycleWateringMs &&
               c.failed < s.maxFailedAttempts && !(c.checkGain && sample.percent < c.before + s.minMoistureGain &&
                                                   c.failed + 1 >= s.maxFailedAttempts);
    }
    uint8_t count = Config::DEFAULT_ZONES;
    uint8_t active = none, next = 0;
    bool calibrating = false;
    bool running = false, stopRequested = false;
    Timing timing;
    uint8_t closing = none;
    bool hasClosed = false, hasPumped = false;
    uint64_t openedAt = 0, pumpAt = 0, closedAt = 0, pumpStoppedAt = 0;

    uint64_t openAt() const {
        const auto afterValve = hasClosed ? closedAt + timing.switchMs : 0;
        const auto restart = hasPumped ? pumpStoppedAt + timing.restartMs : 0;
        return restart > afterValve + timing.openMs ? restart - timing.openMs : afterValve;
    }
    uint64_t startAt() const {
        const auto restart = hasPumped ? pumpStoppedAt + timing.restartMs : 0;
        return restart > openedAt + timing.openMs ? restart : openedAt + timing.openMs;
    }

    // Одна операция владеет клапаном. Команда включения не сохраняется до
    // будущего разрешения. Если задержки не прошли, клиент получает отказ.
    struct Service {
        uint8_t zone = none;
        uint32_t session = 0, operation = 0, sequence = 0;
        uint64_t started = 0, confirmed = 0;
        bool start = false, stop = false;
        Reason end = Reason::Normal;
    } service;
    uint32_t lastOperation = 0;

    Reason serviceExpiry(uint64_t now) const {
        if (latched) return Reason::Emergency;
        if (service.end != Reason::Normal) return service.end;
        if (now - service.started >= Config::SERVICE_LIMIT_MS) return Reason::ServiceLimit;
        if (now - service.confirmed >= Config::SERVICE_LOSS_MS) return Reason::LinkLost;
        return Reason::Normal;
    }

    Reply serviceCommand(Request r, uint64_t now, const SoilData* data) {
        if (r.zone >= count || !r.session || !r.value || !r.id) return Reply::Rejected;
        const auto& z = zones[r.zone];
        if (r.command == Command::ServiceOpen) {
            if (r.value <= lastOperation) return Reply::Duplicate;
            if (latched || calibrating || currentMode == Mode::Off || servicing() ||
                !outputsIdle() || pendingStart() || now < openAt()) return Reply::Locked;
            if (!eligible({uint8_t(r.zone), z.settings.moistureEnd, 0}, now, data)) return Reply::Rejected;
            service = {uint8_t(r.zone), r.session, r.value, r.id, now, now};
            lastOperation = r.value;
            return Reply::Ok;
        }
        if (!servicing() || r.zone != service.zone || r.session != service.session ||
            r.value != service.operation || serviceExpiry(now) != Reason::Normal) return Reply::Rejected;
        if (r.id <= service.sequence) return Reply::Duplicate;
        service.sequence = r.id;
        switch (r.command) {
            case Command::ServiceClose:
                service.end = Reason::ServiceClosed;
                break;
            case Command::ServiceKeepalive:
                service.confirmed = now;
                break;
            case Command::ServicePumpOff:
                service.start = false;
                service.stop = running;
                break;
            case Command::ServicePumpOn:
                if (active != r.zone || running || service.stop || service.start ||
                    now < startAt() || data[r.zone].at(now, true) != SoilStatus::Valid ||
                    !eligible({uint8_t(r.zone), z.settings.moistureEnd, 0}, now, data))
                    return Reply::Rejected;
                service.start = true;
                break;
            default: return Reply::Rejected;
        }
        return Reply::Ok;
    }

    Change serviceStep(uint64_t now, const SoilData* data, uint32_t stops) {
        const auto i = service.zone;
        auto& z = zones[i];
        const auto& s = z.settings;
        const auto& sample = data[i];
        auto reason = serviceExpiry(now);
        const uint64_t elapsed = running ? now - pumpAt : 0;
        if (reason == Reason::Normal) {
            if (calibrating || (stops & (1U << i))) reason = Reason::Calibration;
            else if (!s.enabled || stopRequested || currentMode == Mode::Off) reason = Reason::Disabled;
            else if (sample.at(now, active != none) != SoilStatus::Valid) reason = Reason::Sensor;
            else if (sample.percent >= s.moistureEnd) reason = Reason::Wet;
            else if (z.cycle.blocked != Reason::Normal || z.cycle.failed >= s.maxFailedAttempts)
                reason = Reason::NoGain;
            else if (z.cycle.usedMs + elapsed >= s.maxCycleWateringMs) reason = Reason::CycleLimit;
            else if (running && elapsed >= s.deliveryLimit()) reason = Reason::Timeout;
        }
        if (running && (service.stop || reason != Reason::Normal)) {
            running = false;
            hasPumped = true;
            pumpStoppedAt = z.stoppedAt = now;
            z.available = now + s.cooldownMs;
            z.cycle.usedMs += elapsed;
            z.cycle.checkGain = false;
            service.stop = false;
            if (reason == Reason::Normal) return {Action::PumpOff, i, reason, elapsed};
        }
        if (reason != Reason::Normal) {
            service = {};
            stopRequested = false;
            z.afterStop = now + 1;
            if (active == none) return {Action::Idle, i, reason};
            active = none;
            hasClosed = true;
            closedAt = now;
            return {Action::Stop, i, reason, elapsed, sample.percent, s.cooldownMs};
        }
        if (active == none) {
            if (z.writing || sample.at(now + timing.openMs, true) != SoilStatus::Valid ||
                now < openAt() || sample.sampledAt < z.available) return {Action::Idle, none};
            active = i;
            openedAt = now;
            return {Action::Open, i};
        }
        if (service.start) {
            service.start = false;
            if (now >= startAt() && eligible({i, s.moistureEnd, 0}, now, data)) {
                running = true;
                pumpAt = now;
                return {Action::Start, i, Reason::Normal, 0, sample.percent};
            }
        }
        return {Action::Idle, i};
    }

    Change updateActive(uint64_t now, const SoilData* data, uint32_t stops) {
        const uint8_t i = active;
        auto& z = zones[i];
        const auto& s = z.settings;
        const auto status = data[i].at(now, true);
        Reason reason = Reason::Normal;
        if (latched) reason = Reason::Emergency;
        else if (!pumpReady()) reason = Reason::Pump;
        else if (!waterReady(now)) reason = Reason::Water;
        else if (interrupt) reason = Reason::Interrupted;
        else if (calibrating) reason = Reason::Calibration;
        else if (status == SoilStatus::Fault) reason = Reason::Sensor;
        else if (stopRequested || !s.enabled) reason = Reason::Disabled;
        else if ((stops & (1U << i)) || status == SoilStatus::Calibrating ||
            status == SoilStatus::Uncalibrated) reason = Reason::Calibration;
        else if (status == SoilStatus::Stale) reason = Reason::Stale;
        else if (status != SoilStatus::Valid) reason = Reason::Sensor;
        else if (data[i].percent >= s.moistureEnd) reason = Reason::Wet;
        else if (pending.zone != none) reason = Reason::Switched;
        else if (manual.zone != none && (data[i].percent >= manual.target ||
                 (running && now - pumpAt >= manual.duration))) reason = Reason::ManualDone;
        else if (!running && (now < z.available || data[i].sampledAt < z.available))
            reason = Reason::NoDemand;
        else if (z.cycle.failed >= s.maxFailedAttempts) reason = Reason::NoGain;
        else if (z.cycle.usedMs + (running ? now - pumpAt : 0) >= s.maxCycleWateringMs)
            reason = Reason::CycleLimit;
        else if (running && now - pumpAt >= s.deliveryLimit()) reason = Reason::Timeout;

        if (reason != Reason::Normal) {
            const uint64_t duration = running ? now - pumpAt : 0;
            if (running) {
                hasPumped = true;
                pumpStoppedAt = z.stoppedAt = now;
                z.available = now + s.cooldownMs;
                z.cycle.usedMs += duration;
                z.cycle.checkGain = reason == Reason::Timeout || reason == Reason::CycleLimit;
            }
            if (reason == Reason::Wet) z.cycle = {};
            const bool defer = running && timing.closeMs && (reason == Reason::Timeout ||
                               reason == Reason::CycleLimit || reason == Reason::Wet ||
                               reason == Reason::Switched || reason == Reason::ManualDone);
            hasClosed = true;
            if (defer) closing = i;
            else closedAt = now;
            active = none;
            manual = {};
            running = stopRequested = interrupt = false;
            return {Action::Stop, i, reason, duration, data[i].percent, s.cooldownMs, defer};
        }
        if (!running && !z.writing && now >= startAt()) {
            running = true;
            pumpAt = now;
            z.cycle.before = data[i].percent;
            return {Action::Start, i, Reason::Normal, 0, data[i].percent};
        }
        return {Action::Idle, i};
    }

    Change checkZones(uint64_t now, const SoilData* data, uint32_t stops) {
        // Проверяем результат впитывания и пока другая грядка занимает насос.
        uint8_t candidate = none;
        for (uint8_t offset = 0; offset < count; ++offset) {
            const uint8_t i = (next + offset) % count;
            auto& z = zones[i];
            const auto& s = z.settings;
            auto& cycle = z.cycle;
            if (i == active || z.writing || !s.enabled || cycle.blocked != Reason::Normal || (stops & (1U << i)) ||
                now < z.available || data[i].at(now) != SoilStatus::Valid) continue;

            // После дозы ждём первый замер, сделанный уже после впитывания.
            if (data[i].sampledAt < z.available || data[i].sampledAt < z.afterStop) continue;
            if (data[i].percent >= s.moistureEnd) {
                cycle = {};
                continue;
            }
            if (!cycle.demand && data[i].percent < s.moistureStart) cycle.demand = true;
            if (!cycle.demand) continue;
            if (cycle.checkGain) {
                if (data[i].percent >= cycle.before + s.minMoistureGain) cycle.failed = 0;
                else ++cycle.failed;
                cycle.checkGain = false;
            }
            if (cycle.failed >= s.maxFailedAttempts) cycle.blocked = Reason::NoGain;
            else if (cycle.usedMs >= s.maxCycleWateringMs) cycle.blocked = Reason::CycleLimit;
            if (cycle.blocked != Reason::Normal)
                return {Action::Block, i, cycle.blocked, cycle.usedMs, data[i].percent};

            if (candidate == none && data[i].at(now + timing.openMs, true) == SoilStatus::Valid)
                candidate = i;
        }
        if (active != none || now < openAt() || candidate == none) return {Action::Idle, active};
        active = candidate;
        next = (active + 1) % count;
        openedAt = now;
        return {Action::Open, active};
    }
};
