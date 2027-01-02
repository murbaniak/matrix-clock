#pragma once

#include "../events/EventSchedulerTypes.h"

namespace AppTopics
{
    using EventSchedulerTypes::NotificationPolicy;
    using EventSchedulerTypes::QueuePriority;
    using EventSchedulerTypes::TopicId;

    constexpr TopicId DateTimeChanged = 1;
    constexpr TopicId WeatherChanged = 4;
    constexpr TopicId ButtonStateChanged = 5;
    constexpr TopicId AmbientLightChanged = 7;
    constexpr TopicId PresenceChanged = 8;
    constexpr TopicId IndoorTemperatureChanged = 9;

    constexpr NotificationPolicy DateTimeChangedPolicy{QueuePriority::Normal, true};
    constexpr NotificationPolicy WeatherChangedPolicy{QueuePriority::Low, true};
    constexpr NotificationPolicy ButtonStateChangedPolicy{QueuePriority::Normal, false};
    constexpr NotificationPolicy AmbientLightChangedPolicy{QueuePriority::Low, true};
    constexpr NotificationPolicy PresenceChangedPolicy{QueuePriority::Normal, true};
    constexpr NotificationPolicy IndoorTemperatureChangedPolicy{QueuePriority::Low, true};

    // Reserved for later policy registration.
    constexpr TopicId NetworkStateChanged = 10;
    constexpr TopicId ConfigurationChanged = 11;
}
