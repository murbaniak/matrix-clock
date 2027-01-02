#include "MeasurementFreshness.h"

namespace
{
    template<typename Sample>
    void markStale(Sample& sample) { sample.stale = true; }

    void markStale(PresenceData&) {}

    template<typename Sample>
    bool evaluateSensor(Sample& sample, uint64_t now, const MeasurementFreshness::StreamPolicy& policy)
    {
        if (!policy.enabled && (sample.valid || sample.available))
        {
            sample.valid = false;
            sample.available = false;
            return true;
        }
        else if (sample.valid && now - sample.monotonicMs >= policy.timeoutMs)
        {
            sample.valid = false;
            markStale(sample);
            return true;
        }
        return false;
    }
}

AmbientLightData MeasurementFreshness::evaluateAmbient(AmbientLightData sample, const StreamPolicy& policy,
                                                       uint64_t now)
{
    evaluateSensor(sample, ambientReadTime(sample, now), policy);
    return sample;
}

IndoorTemperatureData MeasurementFreshness::evaluateIndoor(IndoorTemperatureData sample,
                                                            const StreamPolicy& policy, uint64_t now)
{
    evaluateSensor(sample, sampleReadTime(sample.monotonicMs, now), policy);
    return sample;
}

PresenceData MeasurementFreshness::evaluatePresence(PresenceData sample, const StreamPolicy& policy,
                                                    uint64_t now)
{
    evaluateSensor(sample, sampleReadTime(sample.monotonicMs, now), policy);
    return sample;
}

WeatherData MeasurementFreshness::evaluateWeather(WeatherData sample, bool enabled, uint32_t epoch,
                                                    uint64_t now)
{
    if (!enabled || (epoch && sample.configurationEpoch != epoch))
        return {};
    if (sample.status == WeatherStatus::Valid &&
        sampleReadTime(sample.receivedMs, now) - sample.receivedMs >= sample.freshnessMs)
        sample.status = WeatherStatus::Stale;
    return sample;
}
