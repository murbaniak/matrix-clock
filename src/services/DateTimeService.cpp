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
    const DateTimeConfig& config,
    const DateTimeRuntimeConfig& runtimeConfig
)
{
    if (_taskHandle != nullptr)
    {
        return false;
    }

    if (config.timezone[0] == '\0')
    {
        Serial.println("[DATETIME] Invalid timezone");
        return false;
    }

    if (runtimeConfig.mode != DateTimeMode::Ntp &&
        runtimeConfig.mode != DateTimeMode::Simulated)
    {
        Serial.println("[DATETIME] Invalid operating mode");
        return false;
    }

    if (runtimeConfig.mode == DateTimeMode::Ntp)
    {
        if (config.ntpServers[0][0] == '\0' ||
            config.syncIntervalMs < 15000)
        {
            Serial.println("[DATETIME] Invalid NTP configuration");
            return false;
        }
    }

    _config = config;
    _runtimeConfig = runtimeConfig;

    _startMs = monotonicMs();

    return xTaskCreatePinnedToCore(
        taskEntry,
        "DateTimeService",
        TaskStackBytes,
        this,
        TaskPriority,
        &_taskHandle,
        TaskCore
    ) == pdPASS;
}

DateTimeMode DateTimeService::getMode() const
{
    return _runtimeConfig.mode;
}

bool DateTimeService::hasSynchronized() const
{
    return _hasSynchronized.load(std::memory_order_relaxed);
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
    if (!_ntpStarted && WiFi.status() == WL_CONNECTED)
    {
        Serial.println("[DATETIME] Starting NTP synchronization");

        Serial.printf(
            "[DATETIME] Primary NTP server: %s\r\n",
            _config.ntpServers[0]
        );

        sntp_set_time_sync_notification_cb(
            onTimeSynchronized
        );

        sntp_set_sync_interval(
            _config.syncIntervalMs
        );

        configTzTime(
            _config.timezone,
            _config.ntpServers[0],
            _config.ntpServers[1][0] != '\0'
                ? _config.ntpServers[1] : nullptr,
            _config.ntpServers[2][0] != '\0'
                ? _config.ntpServers[2] : nullptr
        );

        _ntpStarted = true;
    }

    if (_syncReceived.exchange(
            false,
            std::memory_order_relaxed))
    {
        _hasSynchronized.store(true, std::memory_order_relaxed);

        const time_t now = time(nullptr);

        struct tm localTime{};

        if (localtime_r(&now, &localTime) != nullptr)
        {
            char text[64]{};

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

    AppEvents::DateTimePayload payload{};

    payload.monotonicMs = nowMs;

    int64_t utcTimestamp = 0;

    if (_runtimeConfig.mode == DateTimeMode::Simulated)
    {
        const uint64_t elapsedSeconds =
            (nowMs - _startMs) / 1000ULL;

        utcTimestamp =
            _runtimeConfig.initialUtcTimestamp +
            static_cast<int64_t>(elapsedSeconds);

        payload.valid = true;
        payload.synchronized = false;
    }
    else
    {
        utcTimestamp = static_cast<int64_t>(
            time(nullptr)
        );

        payload.valid = hasSynchronized();
        payload.synchronized = payload.valid;
    }

    payload.utcTimestamp = utcTimestamp;

    if (payload.valid)
    {
        const time_t timestamp =
            static_cast<time_t>(utcTimestamp);

        struct tm localTime{};

        if (localtime_r(&timestamp, &localTime) != nullptr)
        {
            payload.year = static_cast<uint16_t>(
                localTime.tm_year + 1900
            );

            payload.month = static_cast<uint8_t>(
                localTime.tm_mon + 1
            );

            payload.day = static_cast<uint8_t>(
                localTime.tm_mday
            );

            payload.hour = static_cast<uint8_t>(
                localTime.tm_hour
            );

            payload.minute = static_cast<uint8_t>(
                localTime.tm_min
            );

            payload.second = static_cast<uint8_t>(
                localTime.tm_sec
            );

            payload.dayOfWeek = static_cast<uint8_t>(
                localTime.tm_wday
            );
        }
        else
        {
            payload.valid = false;
        }
    }

    const PublishResult result = _eventQueue.publish(
        AppEvents::createDateTimeChanged(payload)
    );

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
        "[DATETIME] Task started on core %d\r\n",
        xPortGetCoreID()
    );

    Serial.printf(
        "[DATETIME] Mode: %s\r\n",
        _runtimeConfig.mode == DateTimeMode::Ntp
            ? "NTP"
            : "Simulated"
    );

    Serial.printf(
        "[DATETIME] Timezone: %s\r\n",
        _config.timezone
    );

    setenv("TZ", _config.timezone, 1);
    tzset();

    TickType_t lastWakeTime = xTaskGetTickCount();

    for (;;)
    {
        if (_runtimeConfig.mode == DateTimeMode::Ntp)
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