#pragma once

#include <cstdint>
#include <cstddef>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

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

    enum class RetainedUpdate { Unchanged, Changed, Ignore };
    using RetainedTransform = RetainedUpdate (*)(Event&, const Event*, const void*);

    void setRetainedTransform(RetainedTransform transform, const void* context);
    void refreshRetainedEvents();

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
    RetainedTransform _retainedTransform = nullptr;
    const void* _transformContext = nullptr;

    const Event* findRetained(EventId eventId) const;

    void dispatch(const Event& event);

    bool retain(const Event& event);
};

// Startup routing for the scheduler. The caller synchronizes registration and
// publishes the frozen table to its readers. Registered listeners and tasks
// must remain valid while referenced by the scheduler.
class SchedulerEventDispatcher
{
public:
    static constexpr size_t MaxConsumers = 16;
    static constexpr size_t TopicSlots = 64;
    static constexpr uint8_t InvalidConsumer = 0xFF;

    struct ConsumerEntry
    {
        SchedulerEventListener* listener = nullptr;
        TaskHandle_t task = nullptr;
    };

    SchedulerEventDispatcher();
    SchedulerEventDispatcher(const SchedulerEventDispatcher&) = delete;
    SchedulerEventDispatcher& operator=(const SchedulerEventDispatcher&) = delete;

    uint8_t registerConsumer(SchedulerEventListener& listener, TaskHandle_t task);
    bool subscribeNotification(uint8_t topic, uint8_t consumerIndex);
    bool registerRequestConsumer(uint8_t topic, uint8_t consumerIndex);
    void freezeRegistration() { _frozen = true; }
    bool registrationFrozen() const { return _frozen; }

    const ConsumerEntry* consumer(uint8_t index) const;
    uint16_t subscriberBit(uint8_t index) const;
    uint16_t notificationSubscribers(uint8_t topic) const;
    uint8_t requestConsumer(uint8_t topic) const;

private:
    static bool validTopic(uint8_t topic);

    ConsumerEntry _consumers[MaxConsumers]{};
    uint16_t _notificationSubscribers[TopicSlots]{};
    uint8_t _requestConsumers[TopicSlots];
    uint8_t _consumerCount = 0;
    bool _frozen = false;
};
