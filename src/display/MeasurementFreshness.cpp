#include "MeasurementFreshness.h"
#include "../app/AppEvents.h"

namespace
{
    using Update = EventDispatcher::RetainedUpdate;

    template<typename Sample>
    bool stale(const Sample& sample) { return sample.stale; }

    bool stale(const PresenceMeasurement& sample) { return sample.available && !sample.valid; }

    template<typename Sample>
    void markStale(Sample& sample) { sample.stale = true; }

    void markStale(PresenceMeasurement&) {}

    template<typename Sample>
    Update sensor(Event& event, const Event* previous, uint64_t now,
                  const MeasurementFreshness::StreamPolicy& policy)
    {
        Sample sample;
        if (!event.getPayload(sample))
            return Update::Unchanged;

        bool changed = false;
        if (!policy.enabled && (sample.valid || sample.available))
        {
            sample.valid = false;
            sample.available = false;
            changed = true;
        }
        else if (sample.valid && now - sample.monotonicMs >= policy.timeoutMs)
        {
            sample.valid = false;
            markStale(sample);
            changed = true;
        }

        Sample retained;
        if (previous && previous->getPayload(retained) && sample.available && stale(sample) &&
            ((retained.valid && now - retained.monotonicMs < now - sample.monotonicMs) ||
             (stale(retained) && retained.monotonicMs == sample.monotonicMs)))
            return Update::Ignore;

        if (!changed)
            return Update::Unchanged;
        event = Event::create(event.id(), event.policy(), sample);
        return Update::Changed;
    }

    Update weather(Event& event, const Event* previous, uint64_t now,
                   const MeasurementFreshness::Policy& policy)
    {
        WeatherData sample;
        if (!event.getPayload(sample))
            return Update::Unchanged;
        if ((!policy.weatherEnabled || (policy.weatherEpoch && sample.configurationEpoch != policy.weatherEpoch)) &&
            sample.status != WeatherStatus::Unavailable)
        {
            event = AppEvents::createWeatherChanged({});
            return Update::Changed;
        }
        const bool expired = sample.status == WeatherStatus::Valid &&
                             now - sample.receivedMs >= sample.freshnessMs;
        WeatherData retained;
        if ((expired || sample.status == WeatherStatus::Stale) &&
            previous && previous->getPayload(retained) &&
            ((retained.status == WeatherStatus::Valid && now - retained.receivedMs < now - sample.receivedMs) ||
             (retained.status == WeatherStatus::Stale && retained.receivedMs == sample.receivedMs)))
            return Update::Ignore;
        if (!expired)
            return Update::Unchanged;
        sample.status = WeatherStatus::Stale;
        event = AppEvents::createWeatherChanged(sample);
        return Update::Changed;
    }
}

EventDispatcher::RetainedUpdate MeasurementFreshness::transform(Event& event, const Event* previous,
                                                                const void* context)
{
    const auto& freshness = *static_cast<const MeasurementFreshness*>(context);
    return transformAt(event, previous, freshness._policy, freshness._clock());
}

EventDispatcher::RetainedUpdate MeasurementFreshness::transformAt(Event& event, const Event* previous,
                                                                  const Policy& policy, uint64_t now)
{
    switch (event.id())
    {
        case AppEvents::IndoorTemperatureChanged:
            return sensor<IndoorTemperatureMeasurement>(event, previous, now, policy.indoor);
        case AppEvents::AmbientLightChanged:
            return sensor<AmbientLightMeasurement>(event, previous, now, policy.ambient);
        case AppEvents::PresenceChanged:
            return sensor<PresenceMeasurement>(event, previous, now, policy.presence);
        case AppEvents::WeatherChanged:
            return weather(event, previous, now, policy);
        default:
            return Update::Unchanged;
    }
}
