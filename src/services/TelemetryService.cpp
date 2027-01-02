#include "TelemetryService.h"

#include "../app/AppTopics.h"
#include "../display/MeasurementFreshness.h"
#include "../events/DeliveryContexts.h"
#include <type_traits>

namespace
{
#if defined(ESP_PLATFORM)
    class SnapshotLock
    {
    public:
        explicit SnapshotLock(portMUX_TYPE& mutex) : _mutex(mutex)
        {
            portENTER_CRITICAL(&_mutex);
        }

        ~SnapshotLock() { portEXIT_CRITICAL(&_mutex); }

        SnapshotLock(const SnapshotLock&) = delete;
        SnapshotLock& operator=(const SnapshotLock&) = delete;

    private:
        portMUX_TYPE& _mutex;
    };
#else
    using SnapshotLock = std::lock_guard<std::mutex>;
#endif
}

template<class T>
void TelemetryService::store(const NotificationContext& context, T TelemetrySnapshot::*field)
{
    const auto* sample = context.get<T>();
    if (sample == nullptr)
        return;

    const SnapshotLock lock(_mutex);
    if constexpr (std::is_same_v<T, WeatherData>)
    {
        const auto& previous = _snapshot.weather;
        const auto epochDelta = static_cast<uint32_t>(sample->configurationEpoch - previous.configurationEpoch);
        const auto policyDelta = static_cast<uint32_t>(sample->configurationEpoch - _weatherEpoch);
        if ((_weatherEpoch && policyDelta > UINT32_MAX / 2) ||
            (previous.configurationEpoch && epochDelta > UINT32_MAX / 2))
            return;
        // Within an epoch, an unavailable publication resets the observation sequence.
        // Equal observations can carry a revised status or remaining lifetime.
        if (epochDelta == 0 && sample->status != WeatherStatus::Unavailable &&
            previous.status != WeatherStatus::Unavailable &&
            ((sample->observedUtc) < previous.observedUtc ||
             sample->receivedMs - previous.receivedMs > UINT64_MAX / 2))
            return;
    }
    else if constexpr (std::is_same_v<T, AmbientLightData>)
    {
        if (!MeasurementFreshness::admitAmbient(*sample, _snapshot.*field))
            return;
    }
    else if constexpr (std::is_same_v<T, PresenceData>)
    {
        if (!MeasurementFreshness::admitPresence(*sample, _snapshot.*field))
            return;
    }
    else if constexpr (std::is_same_v<T, IndoorTemperatureData>)
    {
        if (!MeasurementFreshness::admitIndoor(*sample, _snapshot.*field))
            return;
    }
    _snapshot.*field = *sample;
}

void TelemetryService::onNotification(const NotificationContext& context)
{
    switch (context.topic())
    {
        case AppTopics::WeatherChanged:
            store(context, &TelemetrySnapshot::weather);
            break;
        case AppTopics::AmbientLightChanged:
            store(context, &TelemetrySnapshot::ambientLight);
            break;
        case AppTopics::PresenceChanged:
            store(context, &TelemetrySnapshot::presence);
            break;
        case AppTopics::IndoorTemperatureChanged:
            store(context, &TelemetrySnapshot::indoorTemperature);
            break;
    }
}

void TelemetryService::configureWeather(bool enabled, uint32_t epoch)
{
    const SnapshotLock lock(_mutex);
    _weatherEnabled = enabled;
    _weatherEpoch = epoch;
}

WeatherData TelemetryService::weather(uint64_t now) const
{
    const SnapshotLock lock(_mutex);
    return MeasurementFreshness::evaluateWeather(_snapshot.weather, _weatherEnabled, _weatherEpoch, now);
}

WeatherData TelemetryService::weather() const
{
    const SnapshotLock lock(_mutex);
    return _snapshot.weather;
}

AmbientLightData TelemetryService::ambientLight() const
{
    const SnapshotLock lock(_mutex);
    return _snapshot.ambientLight;
}

PresenceData TelemetryService::presence() const
{
    const SnapshotLock lock(_mutex);
    return _snapshot.presence;
}

IndoorTemperatureData TelemetryService::indoorTemperature() const
{
    const SnapshotLock lock(_mutex);
    return _snapshot.indoorTemperature;
}

TelemetrySnapshot TelemetryService::snapshot() const
{
    const SnapshotLock lock(_mutex);
    return _snapshot;
}
