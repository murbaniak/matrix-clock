#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../config/PresenceConfig.h"

class EventScheduler;

class PresenceSensorService
{
public:
    explicit PresenceSensorService(EventScheduler& events) : _events(events) {}
    bool begin(const PresenceConfig& config);
    void configure(const PresenceConfig& config);

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    EventScheduler& _events;
    TaskHandle_t _task = nullptr;
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    PresenceConfig _requested;
    bool _resetRequested = false;

    static void taskEntry(void* context);
    void run();
};
