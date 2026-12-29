#pragma once
#include "SystemState.h"

// Драйвер возвращает модуль тока в мА. При обрыве, насыщении или ошибке
// обмена возвращает false. Чтение должно завершаться быстрее интервала опроса.
class CurrentTask : public TaskBase {
public:
    using Reader = bool (*)(uint32_t& ma);
    CurrentTask(SystemState& state, Reader read) : state_(state), read_(read) {}
    bool connected() const { return read_ != nullptr; }
private:
    SystemState& state_;
    Reader read_;
    void run() override;
};
