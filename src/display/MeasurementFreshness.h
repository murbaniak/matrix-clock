#pragma once

#include "../events/EventDispatcher.h"
#include "../config/AmbientLightConfig.h"
#include "../config/PresenceConfig.h"
#include "../config/TemperatureSensorConfig.h"

class MeasurementFreshness
{
public:
    struct StreamPolicy
    {
        bool enabled;
        uint32_t timeoutMs;
    };

    struct Policy
    {
        StreamPolicy indoor{true, TemperatureSensorConfig{}.staleTimeoutMs};
        StreamPolicy ambient{true, AmbientLightConfig{}.staleTimeoutMs};
        StreamPolicy presence{true, PresenceConfig{}.staleTimeoutMs};
    };

    explicit MeasurementFreshness(uint64_t (*clock)()) : _clock(clock) {}

    void configure(const Policy& policy) { _policy = policy; }

    static EventDispatcher::RetainedUpdate transform(Event& event, const Event* previous, const void* context);

private:
    uint64_t (*_clock)();
    Policy _policy;
};
