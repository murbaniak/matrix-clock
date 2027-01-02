#include "../diagnostics/StartupHeapTrace.h"
#include "DateTimeService.h"

#include <WiFi.h>
#include <esp_timer.h>
#include <esp_sntp.h>

#include <time.h>
#include <cstdlib>
#include <cstring>

#include "DateTimeData.h"
#include "../app/AppTopics.h"
#include "../events/EventScheduler.h"
#include "../config/ConfigurationManager.h"

DateTimeService* DateTimeService::_callbackTarget = nullptr;

DateTimeService::DateTimeService(
    EventScheduler& eventScheduler, const ConfigurationManager& configuration)
    : _eventScheduler(eventScheduler), _configuration(configuration)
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
    portENTER_CRITICAL(&_syncLock);
    const bool synchronized = _syncCount != 0;
    portEXIT_CRITICAL(&_syncLock);
    return synchronized;
}

DateTimeService::Synchronization DateTimeService::synchronization() const
{
    portENTER_CRITICAL(&_syncLock);
    Synchronization result{"waiting", _lastUtc, 0, _syncCount, _intervalMs};
    if (result.count)
        result.ageMs = monotonicMs() - _lastSyncMs;
    portEXIT_CRITICAL(&_syncLock);

    if (_runtimeConfig.mode == DateTimeMode::Simulated)
        result.status = "simulated";
    else if (result.count)
        result.status = result.ageMs > 2ULL * result.intervalMs ? "overdue" : "synchronized";
    return result;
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

void DateTimeService::onTimeSynchronized(struct timeval* timeValue)
{
    auto& service = *_callbackTarget;
    portENTER_CRITICAL(&service._syncLock);
    service._lastSyncMs = monotonicMs();
    service._lastUtc = timeValue->tv_sec;
    if (service._syncCount != UINT32_MAX)
        ++service._syncCount;
    portEXIT_CRITICAL(&service._syncLock);
}

void DateTimeService::updateNtp()
{
    bool changed = _intervalMs != _config.syncIntervalMs;
    for (size_t i = 0; i < ConfigurationLimits::MaxNtpServers; ++i)
        changed |= std::strcmp(_activeServers[i], _config.ntpServers[i]) != 0;

    if (changed && WiFi.status() == WL_CONNECTED)
    {
        if (_intervalMs)
            esp_sntp_stop();
        else
        {
            _callbackTarget = this;
            sntp_set_time_sync_notification_cb(onTimeSynchronized);
        }

        std::memcpy(_activeServers, _config.ntpServers, sizeof(_activeServers));
        // The setter does not reschedule a poll that lwIP has already queued.
        sntp_set_sync_interval(_config.syncIntervalMs);
        portENTER_CRITICAL(&_syncLock);
        _intervalMs = _config.syncIntervalMs;
        portEXIT_CRITICAL(&_syncLock);
        STARTUP_HEAP_ONCE("ntp.configure.before");
        configTzTime(_config.timezone, _activeServers[0],
            _activeServers[1][0] ? _activeServers[1] : nullptr,
            _activeServers[2][0] ? _activeServers[2] : nullptr);
        STARTUP_HEAP_ONCE("ntp.configure.after");
        Serial.printf("[DATETIME] NTP polling: %s (%lu ms)\r\n",
            _activeServers[0], static_cast<unsigned long>(_intervalMs));
    }
}

void DateTimeService::publishDateTime()
{
    if (!_eventScheduler.registrationFrozen())
        return;

    const uint64_t nowMs = monotonicMs();

    DateTimeData payload{};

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

    const auto result = _eventScheduler.publish<DateTimeData>(AppTopics::DateTimeChanged, payload);
    if (result != EventScheduler::AdmissionResult::Accepted)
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

    const char* previousStatus = nullptr;
    TickType_t lastWakeTime = xTaskGetTickCount();

    for (;;)
    {
        if (_configuration.copyDateTimeConfig(_config, _revision))
        {
            const char* timezone = std::getenv("TZ");
            if (!timezone || std::strcmp(timezone, _config.timezone))
            {
                setenv("TZ", _config.timezone, 1);
                tzset();
            }
        }

        if (_runtimeConfig.mode == DateTimeMode::Ntp)
        {
            updateNtp();
        }

        const auto sync = synchronization();
        if (sync.count != _loggedCount)
        {
            _loggedCount = sync.count;
            STARTUP_HEAP_ONCE("ntp.first.sync.observed");
            Serial.printf("[DATETIME] NTP synchronized: UTC %lld (%lu responses)\r\n",
                static_cast<long long>(sync.lastUtc), static_cast<unsigned long>(sync.count));
        }
        if (!previousStatus)
            Serial.printf("[DATETIME] NTP status: %s\r\n", sync.status);
        else if (std::strcmp(previousStatus, sync.status))
            Serial.printf("[DATETIME] NTP status: %s -> %s\r\n", previousStatus, sync.status);
        previousStatus = sync.status;

        publishDateTime();

        vTaskDelayUntil(
            &lastWakeTime,
            pdMS_TO_TICKS(PublishIntervalMs)
        );
    }
}
