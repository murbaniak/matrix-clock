#pragma once

#include "../config/AmbientLightConfig.h"
#include "../config/PresenceConfig.h"
#include "../config/TemperatureSensorConfig.h"
#include "../services/AmbientLightData.h"
#include "../services/IndoorTemperatureData.h"
#include "../services/PresenceData.h"
#include "../services/WeatherData.h"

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

    explicit MeasurementFreshness(uint64_t (*)()) {}

    void configure(const Policy& policy) { _policy = policy; }

    const Policy& policy() const { return _policy; }
    static uint64_t ambientReadTime(const AmbientLightData& sample, uint64_t now)
    {
        return sampleReadTime(sample.monotonicMs, now);
    }
    static uint64_t sampleReadTime(uint64_t monotonicMs, uint64_t now)
    {
        // A live snapshot can contain a sample published after the caller captured now.
        return now - monotonicMs > UINT64_MAX / 2 ? monotonicMs : now;
    }
    static AmbientLightData evaluateAmbient(AmbientLightData sample, const StreamPolicy& policy, uint64_t now);
    static bool admitAmbient(const AmbientLightData& sample, const AmbientLightData& previous)
    {
        return admitTimedSensor(sample, previous);
    }
    static IndoorTemperatureData evaluateIndoor(IndoorTemperatureData sample, const StreamPolicy& policy, uint64_t now);
    static bool admitIndoor(const IndoorTemperatureData& sample, const IndoorTemperatureData& previous)
    {
        return admitTimedSensor(sample, previous);
    }

    static PresenceData evaluatePresence(PresenceData sample, const StreamPolicy& policy, uint64_t now);
    static bool admitPresence(const PresenceData& sample, const PresenceData& previous)
    {
        if (!sample.available || sample.valid)
            return true;
        const auto elapsed = sample.monotonicMs - previous.monotonicMs;
        return !(previous.valid && elapsed > UINT64_MAX / 2) &&
               !(previous.available && !previous.valid && elapsed == 0);
    }
    static WeatherData evaluateWeather(WeatherData sample, bool enabled, uint32_t epoch, uint64_t now);

private:
    template<typename Sample>
    static bool admitTimedSensor(const Sample& sample, const Sample& previous)
    {
        // A producer reset carries no observation time and starts a new sample sequence.
        if ((!sample.available && sample.monotonicMs == 0) ||
            (!previous.available && previous.monotonicMs == 0))
            return true;
        const auto elapsed = sample.monotonicMs - previous.monotonicMs;
        if (elapsed != 0)
            return elapsed <= UINT64_MAX / 2;
        return !(sample.available && sample.stale && previous.stale) &&
               !(sample.valid && !previous.valid);
    }

    Policy _policy;
};
