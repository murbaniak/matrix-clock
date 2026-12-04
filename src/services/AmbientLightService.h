#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../config/AmbientLightConfig.h"

class EventQueue;

class AmbientLightService
{
public:
    explicit AmbientLightService(EventQueue& events) : _events(events) {}
    bool begin(const AmbientLightConfig& config);
    void configure(const AmbientLightConfig& config);

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    EventQueue& _events;
    TaskHandle_t _task = nullptr;
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    AmbientLightConfig _requested;

    static void taskEntry(void* context);
    void run();
};
