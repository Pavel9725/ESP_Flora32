#pragma once
#include "SystemState.h"

class NetworkTask : public TaskBase {
public:
    explicit NetworkTask(SystemState& state) : state_(state) {}
private:
    SystemState& state_;
    void run() override;
};
