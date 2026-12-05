#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../config/PresenceConfig.h"

class EventQueue;

class PresenceSensorService
{
public:
    explicit PresenceSensorService(EventQueue& events) : _events(events) {}
    bool begin(const PresenceConfig& config);
    void configure(const PresenceConfig& config);

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    EventQueue& _events;
    TaskHandle_t _task = nullptr;
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    PresenceConfig _requested;

    static void taskEntry(void* context);
    void run();
};
