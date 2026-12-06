#pragma once

#include "../events/Event.h"
#include "../services/ButtonEvent.h"
#include "../services/WeatherData.h"
#include "../services/AmbientLightMeasurement.h"
#include "../services/PresenceMeasurement.h"
#include "../services/IndoorTemperatureMeasurement.h"
#include "../config/SettingsTransaction.h"

namespace AppEvents
{
    constexpr EventId DateTimeChanged = 1;

    struct DateTimePayload
    {
        int64_t utcTimestamp;

        uint64_t monotonicMs;

        uint16_t year;

        uint8_t month;
        uint8_t day;

        uint8_t hour;
        uint8_t minute;
        uint8_t second;

        uint8_t dayOfWeek;

        bool valid;
        bool synchronized;
    };

    constexpr EventPolicy DateTimePolicy
    {
        QueuePolicy::ReplacePending,
        RetentionPolicy::RetainLatest
    };

    inline Event createDateTimeChanged(
        const DateTimePayload& payload)
    {
        return Event::create(
            DateTimeChanged,
            DateTimePolicy,
            payload
        );
    }

    constexpr EventId WeatherChanged = 4;
    inline Event createWeatherChanged(const WeatherData& observation)
    {
        return Event::create(WeatherChanged, DateTimePolicy, observation);
    }

    constexpr EventId AmbientLightChanged = 7;
    inline Event createAmbientLightChanged(const AmbientLightMeasurement& sample)
    {
        return Event::create(AmbientLightChanged, DateTimePolicy, sample);
    }

    constexpr EventId SettingsUpdated = 6;

    static_assert(sizeof(PresenceMeasurement) <= Event::MaxPayloadSize);

    constexpr EventId PresenceChanged = 8;
    inline Event createPresenceChanged(const PresenceMeasurement& sample)
    {
        return Event::create(PresenceChanged, DateTimePolicy, sample);
    }

    inline Event createSettingsUpdated(const SettingsResult& result)
    {
        return Event::create(SettingsUpdated, {QueuePolicy::FIFO, RetentionPolicy::None}, result);
    }

    constexpr EventId IndoorTemperatureChanged = 9;
    inline Event createIndoorTemperatureChanged(const IndoorTemperatureMeasurement& sample)
    {
        return Event::create(IndoorTemperatureChanged, DateTimePolicy, sample);
    }

    constexpr EventId ButtonInput = 5;
    constexpr EventPolicy ButtonPolicy{QueuePolicy::FIFO, RetentionPolicy::None};

    inline Event createButtonInput(const ButtonEvent& payload)
    {
        return Event::create(ButtonInput, ButtonPolicy, payload);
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
