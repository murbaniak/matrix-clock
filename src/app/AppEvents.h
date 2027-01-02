#pragma once

#include "../events/Event.h"
#include "../services/WeatherData.h"
#include "../services/AmbientLightMeasurement.h"
#include "../services/PresenceMeasurement.h"
#include "../services/IndoorTemperatureMeasurement.h"
#include "../config/SettingsTransaction.h"

namespace AppEvents
{
    constexpr EventPolicy RetainedMeasurementPolicy
    {
        QueuePolicy::ReplacePending,
        RetentionPolicy::RetainLatest
    };

    constexpr EventId WeatherChanged = 4;
    inline Event createWeatherChanged(const WeatherData& observation)
    {
        return Event::create(WeatherChanged, RetainedMeasurementPolicy, observation);
    }

    constexpr EventId AmbientLightChanged = 7;
    inline Event createAmbientLightChanged(const AmbientLightMeasurement& sample)
    {
        return Event::create(AmbientLightChanged, RetainedMeasurementPolicy, sample);
    }

    constexpr EventId SettingsUpdated = 6;

    static_assert(sizeof(PresenceMeasurement) <= Event::MaxPayloadSize);

    constexpr EventId PresenceChanged = 8;
    inline Event createPresenceChanged(const PresenceMeasurement& sample)
    {
        return Event::create(PresenceChanged, RetainedMeasurementPolicy, sample);
    }

    inline Event createSettingsUpdated(const SettingsResult& result)
    {
        return Event::create(SettingsUpdated, {QueuePolicy::FIFO, RetentionPolicy::None}, result);
    }

    constexpr EventId IndoorTemperatureChanged = 9;
    inline Event createIndoorTemperatureChanged(const IndoorTemperatureMeasurement& sample)
    {
        return Event::create(IndoorTemperatureChanged, RetainedMeasurementPolicy, sample);
    }

    constexpr EventId ModalActivationRequested = 2;
    constexpr EventId ModalDismissalRequested = 3;

    struct ModalActivationPayload
    {
        char viewId[32]{};
    };

    struct ModalDismissalPayload
    {
        uint8_t reserved = 0;
    };

    constexpr EventPolicy ModalRequestPolicy
    {
        QueuePolicy::FIFO,
        RetentionPolicy::None
    };

    inline Event createModalActivationRequested(
        const ModalActivationPayload& payload)
    {
        return Event::create(
            ModalActivationRequested,
            ModalRequestPolicy,
            payload
        );
    }

    inline Event createModalDismissalRequested()
    {
        return Event::create(
            ModalDismissalRequested,
            ModalRequestPolicy,
            ModalDismissalPayload{}
        );
    }    
}
