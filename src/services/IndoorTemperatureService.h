#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../config/TemperatureSensorConfig.h"

class EventScheduler;

class IndoorTemperatureService
{
public:
    explicit IndoorTemperatureService(EventScheduler& events) : _events(events) {}
    bool begin(const TemperatureSensorConfig& config);
    void configure(const TemperatureSensorConfig& config);

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    EventScheduler& _events;
    TaskHandle_t _task = nullptr;
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    TemperatureSensorConfig _requested;
    bool _resetRequested = false;

    static void taskEntry(void* context);
    void run();
};
