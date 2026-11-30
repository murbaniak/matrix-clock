#pragma once

#include <cstdint>
#include <cstddef>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "Event.h"

enum class PublishResult : uint8_t
{
    Enqueued,
    Replaced,
    QueueFull,
    NotInitialized,
    InvalidEvent
};

class EventQueue
{
public:
    static constexpr size_t Capacity = 32;

    EventQueue() = default;

    EventQueue(const EventQueue&) = delete;

    EventQueue& operator=(const EventQueue&) = delete;

    bool begin();

    PublishResult publish(const Event& event);

    bool receive(
        Event& event,
        TickType_t timeout = portMAX_DELAY
    );

    size_t size() const;

    bool empty() const;

    constexpr size_t capacity() const
    {
        return Capacity;
    }

private:
    Event _buffer[Capacity]{};

    size_t _head = 0;
    size_t _tail = 0;
    size_t _count = 0;

    StaticSemaphore_t _mutexStorage{};
    StaticSemaphore_t _availableStorage{};

    SemaphoreHandle_t _mutex = nullptr;
    SemaphoreHandle_t _available = nullptr;

    size_t nextIndex(size_t index) const;
};