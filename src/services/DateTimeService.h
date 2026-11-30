#pragma once

#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../events/EventQueue.h"
#include "../app/AppEvents.h"

class DateTimeService
{
public:
    explicit DateTimeService(EventQueue& queue);

    DateTimeService(const DateTimeService&) = delete;

    DateTimeService& operator=(
        const DateTimeService&
    ) = delete;

    bool begin(int64_t initialUtcTimestamp);

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    static constexpr UBaseType_t TaskPriority = 1;
    static constexpr BaseType_t TaskCore = 0;

    static constexpr uint32_t PublishIntervalMs = 1000;

    EventQueue& _queue;

    TaskHandle_t _taskHandle = nullptr;

    int64_t _initialUtcTimestamp = 0;
    uint64_t _startMs = 0;

    static void taskEntry(void* parameter);

    void run();

    void publishDateTime();

    static uint64_t monotonicMs();
};