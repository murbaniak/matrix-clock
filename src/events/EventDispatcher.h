#pragma once

#include <cstdint>
#include <cstddef>

#include "Event.h"
#include "EventQueue.h"
#include "EventListener.h"

class EventDispatcher
{
public:
    static constexpr size_t MaxSubscriptions = 64;
    static constexpr size_t MaxRetainedEvents = 32;

    explicit EventDispatcher(EventQueue& queue);

    EventDispatcher(const EventDispatcher&) = delete;

    EventDispatcher& operator=(
        const EventDispatcher&
    ) = delete;

    bool subscribe(
        EventId eventId,
        EventListener& listener
    );

    bool unsubscribe(
        EventId eventId,
        EventListener& listener
    );

    size_t unsubscribeAll(
        EventListener& listener
    );

    bool dispatchNext(
        TickType_t timeout = 0
    );

    size_t dispatchPending(
        size_t maxEvents = EventQueue::Capacity
    );

    bool getRetainedEvent(
        EventId eventId,
        Event& event
    ) const;

    size_t subscriptionCount() const;

    size_t retainedEventCount() const;

private:
    struct Subscription
    {
        EventId eventId = 0;
        EventListener* listener = nullptr;
    };

    EventQueue& _queue;

    Subscription _subscriptions[MaxSubscriptions]{};

    Event _retainedEvents[MaxRetainedEvents]{};

    size_t _subscriptionCount = 0;
    size_t _retainedEventCount = 0;

    bool _dispatching = false;

    void dispatch(const Event& event);

    bool retain(const Event& event);
};