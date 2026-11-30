#include "EventQueue.h"

// --------------------------------------------------
// Initialization
// --------------------------------------------------

bool EventQueue::begin()
{
    if (_mutex != nullptr &&
        _available != nullptr)
    {
        return true;
    }

    _mutex = xSemaphoreCreateMutexStatic(
        &_mutexStorage
    );

    if (_mutex == nullptr)
    {
        return false;
    }

    _available = xSemaphoreCreateCountingStatic(
        Capacity,
        0,
        &_availableStorage
    );

    if (_available == nullptr)
    {
        vSemaphoreDelete(_mutex);
        _mutex = nullptr;

        return false;
    }

    return true;
}

// --------------------------------------------------
// Circular buffer indexing
// --------------------------------------------------

size_t EventQueue::nextIndex(size_t index) const
{
    return (index + 1) % Capacity;
}

// --------------------------------------------------
// Publish
// --------------------------------------------------

PublishResult EventQueue::publish(
    const Event& event)
{
    if (_mutex == nullptr ||
        _available == nullptr)
    {
        return PublishResult::NotInitialized;
    }

    if (event.id() == 0)
    {
        return PublishResult::InvalidEvent;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);

    // Replace an existing pending event.

    if (event.policy().queue ==
        QueuePolicy::ReplacePending)
    {
        size_t index = _head;

        for (size_t i = 0; i < _count; ++i)
        {
            if (_buffer[index].id() == event.id())
            {
                _buffer[index] = event;

                xSemaphoreGive(_mutex);

                return PublishResult::Replaced;
            }

            index = nextIndex(index);
        }
    }

    // No replacement was possible.

    if (_count == Capacity)
    {
        xSemaphoreGive(_mutex);

        return PublishResult::QueueFull;
    }

    // Append the new event.

    _buffer[_tail] = event;

    _tail = nextIndex(_tail);

    ++_count;

    // Signal that another event is available.

    xSemaphoreGive(_available);

    xSemaphoreGive(_mutex);

    return PublishResult::Enqueued;
}

// --------------------------------------------------
// Receive
// --------------------------------------------------

bool EventQueue::receive(
    Event& event,
    TickType_t timeout)
{
    if (_mutex == nullptr ||
        _available == nullptr)
    {
        return false;
    }

    // Wait until an event becomes available.

    if (xSemaphoreTake(
            _available,
            timeout
        ) != pdTRUE)
    {
        return false;
    }

    // Obtain exclusive access to the buffer.

    xSemaphoreTake(_mutex, portMAX_DELAY);

    event = _buffer[_head];

    _head = nextIndex(_head);

    --_count;

    xSemaphoreGive(_mutex);

    return true;
}

// --------------------------------------------------
// Queue status
// --------------------------------------------------

size_t EventQueue::size() const
{
    if (_mutex == nullptr)
    {
        return 0;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);

    const size_t count = _count;

    xSemaphoreGive(_mutex);

    return count;
}

bool EventQueue::empty() const
{
    return size() == 0;
}