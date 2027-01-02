#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../config/AmbientLightConfig.h"

class EventScheduler;

class AmbientLightService
{
public:
    explicit AmbientLightService(EventScheduler& events) : _events(events) {}
    bool begin(const AmbientLightConfig& config);
    void configure(const AmbientLightConfig& config);

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    EventScheduler& _events;
    TaskHandle_t _task = nullptr;
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    AmbientLightConfig _requested;
    bool _resetRequested = false;

    static void taskEntry(void* context);
    void run();
};
