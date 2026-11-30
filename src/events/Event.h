#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <type_traits>

#include "EventPolicy.h"

using EventId = uint16_t;

class Event
{
public:
    static constexpr size_t MaxPayloadSize = 64;

    Event() = default;

    template<typename T>
    static Event create(
        EventId id,
        const EventPolicy& policy,
        const T& payload)
    {
        static_assert(
            std::is_trivially_copyable<T>::value,
            "Event payload must be trivially copyable"
        );

        static_assert(
            sizeof(T) <= MaxPayloadSize,
            "Event payload exceeds maximum size"
        );

        Event event;

        event._id = id;
        event._policy = policy;
        event._payloadSize = sizeof(T);

        std::memcpy(
            event._payload,
            &payload,
            sizeof(T)
        );

        return event;
    }

    EventId id() const
    {
        return _id;
    }

    const EventPolicy& policy() const
    {
        return _policy;
    }

    size_t payloadSize() const
    {
        return _payloadSize;
    }

    template<typename T>
    bool getPayload(T& value) const
    {
        static_assert(
            std::is_trivially_copyable<T>::value,
            "Event payload must be trivially copyable"
        );

        if (sizeof(T) != _payloadSize)
        {
            return false;
        }

        std::memcpy(
            &value,
            _payload,
            sizeof(T)
        );

        return true;
    }

private:
    EventId _id = 0;

    EventPolicy _policy
    {
        QueuePolicy::FIFO,
        RetentionPolicy::None
    };

    uint16_t _payloadSize = 0;

    uint8_t _payload[MaxPayloadSize]{};
};