#include "CurrentTask.h"
#include "SystemTime.h"
#include "Logger.h"

void CurrentTask::run() {
    uint32_t generation = 0;
    uint64_t due = 0;
    auto previous = PumpFault::Unconfigured;
    for (;;) {
        const auto now = SystemTime::uptimeMs();
        const auto before = state_.pumpSnapshot(now);
        if (generation != before.generation || now >= due) {
            generation = before.generation;
            const auto period = before.status.running ? Config::CURRENT_RUN_MS : Config::CURRENT_IDLE_MS;
            due = now + period;
            uint32_t ma = 0;
            const bool ok = read_ && read_(ma);
            const auto finished = SystemTime::uptimeMs();
            state_.publishCurrent(generation, ok && finished - now < period, ma, finished);
            const auto after = state_.pumpSnapshot(finished);
            if (previous != after.status.fault) {
                previous = after.status.fault;
                Logger::debug("PUMP", "alarm=%s", pumpFaultName(previous));
            }
        }
        // Прерываем ожидание при смене команды на выходе.
        const auto end = SystemTime::uptimeMs();
        const auto left = due > end ? due - end : 1;
        waitMs(left > 5 ? 5 : uint32_t(left));
    }
}
