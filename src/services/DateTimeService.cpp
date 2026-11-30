#include "DateTimeService.h"

#include <WiFi.h>
#include <esp_timer.h>
#include <esp_sntp.h>

#include <time.h>
#include <cstdlib>

#include "../app/AppEvents.h"

std::atomic<bool>
    DateTimeService::_syncReceived{false};

DateTimeService::DateTimeService(
    EventQueue& eventQueue)
    : _eventQueue(eventQueue)
{
}

bool DateTimeService::begin(
    const DateTimeConfig& config)
{
    if (_taskHandle != nullptr)
    {
        return false;
    }

    if (config.timezone == nullptr ||
        config.timezone[0] == '\0')
    {
        Serial.println(
            "[DATETIME] Invalid timezone"
        );

        return false;
    }

    if (config.mode == DateTimeMode::Ntp &&
        (config.ntpServer1 == nullptr ||
         config.ntpServer1[0] == '\0' ||
         config.syncIntervalMs < 15000))
    {
        Serial.println(
            "[DATETIME] Invalid NTP configuration"
        );

        return false;
    }

    _config = config;

    _startMs = monotonicMs();

    const BaseType_t result =
        xTaskCreatePinnedToCore(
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

void DateTimeService::taskEntry(void* parameter)
{
    auto* service =
        static_cast<DateTimeService*>(parameter);

    service->run();
}

uint64_t DateTimeService::monotonicMs()
{
    return static_cast<uint64_t>(
        esp_timer_get_time()
    ) / 1000ULL;
}

void DateTimeService::onTimeSynchronized(
    struct timeval* /* timeValue */)
{
    _syncReceived.store(
        true,
        std::memory_order_relaxed
    );
}

void DateTimeService::updateNtp()
{
    if (!_ntpStarted &&
        WiFi.status() == WL_CONNECTED)
    {
        Serial.println(
            "[DATETIME] Starting NTP synchronization"
        );

        Serial.printf(
            "[DATETIME] NTP server: %s\r\n",
            _config.ntpServer1
        );

        sntp_set_time_sync_notification_cb(
            onTimeSynchronized
        );

        sntp_set_sync_interval(
            _config.syncIntervalMs
        );

        configTzTime(
            _config.timezone,
            _config.ntpServer1,
            _config.ntpServer2,
            _config.ntpServer3
        );

        _ntpStarted = true;
    }

    if (_syncReceived.exchange(
            false,
            std::memory_order_relaxed))
    {
        _hasSynchronized = true;

        const time_t timestamp = time(nullptr);

        struct tm localTime{};

        if (localtime_r(&timestamp, &localTime))
        {
            char text[32];

            strftime(
                text,
                sizeof(text),
                "%Y-%m-%d %H:%M:%S %Z",
                &localTime
            );

            Serial.printf(
                "[DATETIME] NTP synchronized: %s\r\n",
                text
            );
        }
    }
}

void DateTimeService::publishDateTime()
{
    const uint64_t nowMs = monotonicMs();

    AppEvents::DateTimePayload data{};

    data.monotonicMs = nowMs;

    int64_t timestamp = 0;

    if (_config.mode == DateTimeMode::Simulated)
    {
        const uint64_t elapsedSeconds =
            (nowMs - _startMs) / 1000ULL;

        timestamp =
            _config.initialUtcTimestamp +
            static_cast<int64_t>(elapsedSeconds);

        data.valid = true;
        data.synchronized = false;
    }
    else
    {
        timestamp = static_cast<int64_t>(
            time(nullptr)
        );

        data.valid = _hasSynchronized;
        data.synchronized = _hasSynchronized;
    }

    data.utcTimestamp = timestamp;

    if (data.valid)
    {
        const time_t rawTime =
            static_cast<time_t>(timestamp);

        struct tm localTime{};

        if (localtime_r(&rawTime, &localTime))
        {
            data.year = static_cast<uint16_t>(
                localTime.tm_year + 1900
            );

            data.month = static_cast<uint8_t>(
                localTime.tm_mon + 1
            );

            data.day = static_cast<uint8_t>(
                localTime.tm_mday
            );

            data.hour = static_cast<uint8_t>(
                localTime.tm_hour
            );

            data.minute = static_cast<uint8_t>(
                localTime.tm_min
            );

            data.second = static_cast<uint8_t>(
                localTime.tm_sec
            );

            data.dayOfWeek = static_cast<uint8_t>(
                localTime.tm_wday
            );
        }
        else
        {
            data.valid = false;
        }
    }

    const Event event =
        AppEvents::createDateTimeChanged(data);

    const PublishResult result =
        _eventQueue.publish(event);

    if (result != PublishResult::Enqueued &&
        result != PublishResult::Replaced)
    {
        Serial.printf(
            "[DATETIME] Event publication failed: %u\r\n",
            static_cast<unsigned>(result)
        );
    }
}

void DateTimeService::run()
{
    Serial.printf(
        "[DATETIME] Service started on core %d\r\n",
        xPortGetCoreID()
    );

    Serial.printf(
        "[DATETIME] Mode: %s\r\n",
        _config.mode == DateTimeMode::Simulated
            ? "Simulated"
            : "NTP"
    );

    Serial.printf(
        "[DATETIME] Timezone: %s\r\n",
        _config.timezone
    );

    setenv("TZ", _config.timezone, 1);

    tzset();

    TickType_t lastWakeTime =
        xTaskGetTickCount();

    for (;;)
    {
        if (_config.mode == DateTimeMode::Ntp)
        {
            updateNtp();
        }

        publishDateTime();

        vTaskDelayUntil(
            &lastWakeTime,
            pdMS_TO_TICKS(PublishIntervalMs)
        );
    }
}