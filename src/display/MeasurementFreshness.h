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
        bool weatherEnabled = true;
        uint32_t weatherEpoch = 0;
    };

    explicit MeasurementFreshness(uint64_t (*clock)()) : _clock(clock) {}

    void configure(const Policy& policy) { _policy = policy; }

    const Policy& policy() const { return _policy; }
    static EventDispatcher::RetainedUpdate transformAt(Event& event, const Event* previous,
                                                        const Policy& policy, uint64_t now);
    static EventDispatcher::RetainedUpdate transform(Event& event, const Event* previous, const void* context);

private:
    uint64_t (*_clock)();
    Policy _policy;
};
