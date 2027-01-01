#include "EventDispatcher.h"

EventDispatcher::EventDispatcher(EventQueue& queue)
    : _queue(queue)
{
}

void EventDispatcher::setRetainedTransform(RetainedTransform transform, const void* context)
{
    _retainedTransform = transform;
    _transformContext = context;
}

void EventDispatcher::refreshRetainedEvents()
{
    if (_dispatching || !_retainedTransform)
        return;

    for (size_t i = 0; i < _retainedEventCount; ++i)
    {
        Event event = _retainedEvents[i];
        if (_retainedTransform(event, nullptr, _transformContext) == RetainedUpdate::Changed)
            dispatch(event);
    }
}

// --------------------------------------------------
// Subscribe
// --------------------------------------------------

bool EventDispatcher::subscribe(
    EventId eventId,
    EventListener& listener)
{
    if (eventId == 0 || _dispatching)
    {
        return false;
    }

    // Prevent duplicate subscriptions.

    for (size_t i = 0; i < _subscriptionCount; ++i)
    {
        const Subscription& subscription =
            _subscriptions[i];

        if (subscription.eventId == eventId &&
            subscription.listener == &listener)
        {
            return true;
        }
    }

    if (_subscriptionCount == MaxSubscriptions)
    {
        return false;
    }

    refreshRetainedEvents();

    _subscriptions[_subscriptionCount].eventId =
        eventId;

    _subscriptions[_subscriptionCount].listener =
        &listener;

    ++_subscriptionCount;

    // Immediately deliver the latest retained event,
    // if one exists.

    Event retainedEvent;

    if (getRetainedEvent(eventId, retainedEvent))
    {
        _dispatching = true;

        listener.onEvent(retainedEvent);

        _dispatching = false;
    }

    return true;
}

// --------------------------------------------------
// Unsubscribe
// --------------------------------------------------

bool EventDispatcher::unsubscribe(
    EventId eventId,
    EventListener& listener)
{
    if (_dispatching)
    {
        return false;
    }

    for (size_t i = 0; i < _subscriptionCount; ++i)
    {
        const Subscription& subscription =
            _subscriptions[i];

        if (subscription.eventId == eventId &&
            subscription.listener == &listener)
        {
            // Preserve registration order.

            for (size_t j = i + 1;
                 j < _subscriptionCount;
                 ++j)
            {
                _subscriptions[j - 1] =
                    _subscriptions[j];
            }

            --_subscriptionCount;

            _subscriptions[_subscriptionCount] =
                Subscription{};

            return true;
        }
    }

    return false;
}

// --------------------------------------------------
// Remove all subscriptions belonging to a listener
// --------------------------------------------------

size_t EventDispatcher::unsubscribeAll(
    EventListener& listener)
{
    if (_dispatching)
    {
        return 0;
    }

    size_t removed = 0;
    size_t writeIndex = 0;

    for (size_t i = 0; i < _subscriptionCount; ++i)
    {
        if (_subscriptions[i].listener == &listener)
        {
            ++removed;
        }
        else
        {
            _subscriptions[writeIndex++] =
                _subscriptions[i];
        }
    }

    for (size_t i = writeIndex;
         i < _subscriptionCount;
         ++i)
    {
        _subscriptions[i] = Subscription{};
    }

    _subscriptionCount = writeIndex;

    return removed;
}

// --------------------------------------------------
// Retain latest event
// --------------------------------------------------

bool EventDispatcher::retain(const Event& event)
{
    // Replace an existing retained event.

    for (size_t i = 0; i < _retainedEventCount; ++i)
    {
        if (_retainedEvents[i].id() == event.id())
        {
            _retainedEvents[i] = event;

            return true;
        }
    }

    // Store a new retained event type.

    if (_retainedEventCount == MaxRetainedEvents)
    {
        return false;
    }

    _retainedEvents[_retainedEventCount++] = event;

    return true;
}

// --------------------------------------------------
// Retrieve retained event
// --------------------------------------------------

const Event* EventDispatcher::findRetained(EventId eventId) const
{
    for (size_t i = 0; i < _retainedEventCount; ++i)
        if (_retainedEvents[i].id() == eventId)
            return &_retainedEvents[i];
    return nullptr;
}

bool EventDispatcher::getRetainedEvent(EventId eventId, Event& event) const
{
    const auto* retained = findRetained(eventId);
    if (!retained)
        return false;
    event = *retained;
    if (_retainedTransform)
        _retainedTransform(event, nullptr, _transformContext);
    return true;
}

// --------------------------------------------------
// Dispatch an event to all subscribed listeners
// --------------------------------------------------

void EventDispatcher::dispatch(const Event& event)
{
    if (event.policy().retention ==
        RetentionPolicy::RetainLatest)
    {
        retain(event);
    }

    _dispatching = true;

    for (size_t i = 0; i < _subscriptionCount; ++i)
    {
        const Subscription& subscription =
            _subscriptions[i];

        if (subscription.eventId == event.id())
        {
            subscription.listener->onEvent(event);
        }
    }

    _dispatching = false;
}

// --------------------------------------------------
// Receive and dispatch one event
// --------------------------------------------------

bool EventDispatcher::dispatchNext(
    TickType_t timeout)
{
    if (_dispatching)
    {
        return false;
    }

    Event event;

    if (!_queue.receive(event, timeout))
    {
        return false;
    }

    if (!_retainedTransform || event.policy().retention != RetentionPolicy::RetainLatest ||
        _retainedTransform(event, findRetained(event.id()), _transformContext) != RetainedUpdate::Ignore)
        dispatch(event);

    return true;
}

// --------------------------------------------------
// Dispatch pending events
// --------------------------------------------------

size_t EventDispatcher::dispatchPending(
    size_t maxEvents)
{
    size_t dispatched = 0;

    while (dispatched < maxEvents)
    {
        if (!dispatchNext(0))
        {
            break;
        }

        ++dispatched;
    }

    return dispatched;
}

// --------------------------------------------------
// Diagnostics
// --------------------------------------------------

size_t EventDispatcher::subscriptionCount() const
{
    return _subscriptionCount;
}

size_t EventDispatcher::retainedEventCount() const
{
    return _retainedEventCount;
}

// --------------------------------------------------
// Scheduler routing
// --------------------------------------------------

SchedulerEventDispatcher::SchedulerEventDispatcher()
{
    for (auto& index : _requestConsumers)
    {
        index = InvalidConsumer;
    }
}

bool SchedulerEventDispatcher::validTopic(uint8_t topic)
{
    return topic != 0 && topic < TopicSlots;
}

uint8_t SchedulerEventDispatcher::registerConsumer(SchedulerEventListener& listener, TaskHandle_t task)
{
    if (_frozen || task == nullptr)
    {
        return InvalidConsumer;
    }
    for (uint8_t index = 0; index < _consumerCount; ++index)
    {
        const auto& entry = _consumers[index];
        if (entry.listener == &listener)
        {
            return entry.task == task ? index : InvalidConsumer;
        }
    }
    if (_consumerCount == MaxConsumers)
    {
        return InvalidConsumer;
    }

    const uint8_t index = _consumerCount++;
    _consumers[index].listener = &listener;
    _consumers[index].task = task;
    return index;
}

bool SchedulerEventDispatcher::subscribeNotification(uint8_t topic, uint8_t consumerIndex)
{
    if (_frozen || !validTopic(topic))
    {
        return false;
    }
    const uint16_t bit = subscriberBit(consumerIndex);
    if (bit == 0)
    {
        return false;
    }
    _notificationSubscribers[topic] |= bit;
    return true;
}

bool SchedulerEventDispatcher::registerRequestConsumer(uint8_t topic, uint8_t consumerIndex)
{
    if (_frozen || !validTopic(topic) || consumer(consumerIndex) == nullptr)
    {
        return false;
    }
    auto& registered = _requestConsumers[topic];
    if (registered != InvalidConsumer && registered != consumerIndex)
    {
        return false;
    }
    registered = consumerIndex;
    return true;
}

const SchedulerEventDispatcher::ConsumerEntry* SchedulerEventDispatcher::consumer(uint8_t index) const
{
    return index < _consumerCount ? &_consumers[index] : nullptr;
}

uint16_t SchedulerEventDispatcher::subscriberBit(uint8_t index) const
{
    return consumer(index) ? static_cast<uint16_t>(uint16_t{1} << index) : 0;
}

uint16_t SchedulerEventDispatcher::notificationSubscribers(uint8_t topic) const
{
    return validTopic(topic) ? _notificationSubscribers[topic] : 0;
}

uint8_t SchedulerEventDispatcher::requestConsumer(uint8_t topic) const
{
    return validTopic(topic) ? _requestConsumers[topic] : InvalidConsumer;
}
