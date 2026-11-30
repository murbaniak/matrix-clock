#include "DateTimeService.h"

#include <Arduino.h>
#include <ctime>
#include <esp_timer.h>

DateTimeService::DateTimeService(EventQueue& queue)
    : _queue(queue)
{
}

// --------------------------------------------------
// Initialization
// --------------------------------------------------

bool DateTimeService::begin(
    int64_t initialUtcTimestamp)
{
    if (_taskHandle != nullptr)
    {
        return false;
    }

    _initialUtcTimestamp = initialUtcTimestamp;
    _startMs = monotonicMs();

    const BaseType_t result = xTaskCreatePinnedToCore(
        taskEntry,
        "DateTimeService",
        TaskStackBytes,
        this,
        TaskPriority,
        &_taskHandle,
        TaskCore
    );

    return result == pdPASS;
}

// --------------------------------------------------
// Monotonic clock
// --------------------------------------------------

uint64_t DateTimeService::monotonicMs()
{
    return static_cast<uint64_t>(
        esp_timer_get_time()
    ) / 1000;
}

// --------------------------------------------------
// Task entry
// --------------------------------------------------

void DateTimeService::taskEntry(void* parameter)
{
    auto* service =
        static_cast<DateTimeService*>(parameter);

    service->run();
}

// --------------------------------------------------
// Publish current date and time
// --------------------------------------------------

void DateTimeService::publishDateTime()
{
    const uint64_t nowMs = monotonicMs();

    const uint64_t elapsedSeconds =
        (nowMs - _startMs) / 1000;

    const int64_t utcTimestamp =
        _initialUtcTimestamp +
        static_cast<int64_t>(elapsedSeconds);

    const time_t timestamp =
        static_cast<time_t>(utcTimestamp);

    struct tm dateTime{};

    AppEvents::DateTimePayload payload{};

    payload.utcTimestamp = utcTimestamp;
    payload.monotonicMs = nowMs;
    payload.synchronized = false;

    if (gmtime_r(&timestamp, &dateTime) != nullptr)
    {
        payload.year = dateTime.tm_year + 1900;
        payload.month = dateTime.tm_mon + 1;
        payload.day = dateTime.tm_mday;

        payload.hour = dateTime.tm_hour;
        payload.minute = dateTime.tm_min;
        payload.second = dateTime.tm_sec;

        payload.dayOfWeek = dateTime.tm_wday;

        payload.valid = true;
    }

    const PublishResult result = _queue.publish(
        AppEvents::createDateTimeChanged(payload)
    );

    if (result != PublishResult::Enqueued &&
        result != PublishResult::Replaced)
    {
        Serial.printf(
            "[DATETIME] Publish failed: %u\r\n",
            static_cast<unsigned>(result)
        );
    }
}

// --------------------------------------------------
// Service task
// --------------------------------------------------

void DateTimeService::run()
{
    Serial.printf(
        "[DATETIME] Service started on core %d\r\n",
        xPortGetCoreID()
    );

    TickType_t lastWakeTime = xTaskGetTickCount();

    const TickType_t interval =
        pdMS_TO_TICKS(PublishIntervalMs);

    for (;;)
    {
        publishDateTime();

        vTaskDelayUntil(
            &lastWakeTime,
            interval
        );
    }
}