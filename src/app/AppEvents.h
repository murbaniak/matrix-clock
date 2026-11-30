#pragma once

#include "../events/Event.h"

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
}