#pragma once

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../config/DateTimeConfig.h"
#include "../config/DateTimeRuntimeConfig.h"

class ConfigurationManager;
class EventScheduler;

class DateTimeService
{
public:
    DateTimeService(EventScheduler& eventScheduler, const ConfigurationManager& configuration);

    DateTimeService(const DateTimeService&) = delete;
    DateTimeService& operator=(const DateTimeService&) = delete;

    bool begin(
        const DateTimeConfig& config,
        const DateTimeRuntimeConfig& runtimeConfig = {}
    );

    struct Synchronization
    {
        const char* status;
        int64_t lastUtc;
        uint64_t ageMs;
        uint32_t count;
        uint32_t intervalMs;
    };

    Synchronization synchronization() const;
    DateTimeMode getMode() const;
    bool hasSynchronized() const;

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    static constexpr UBaseType_t TaskPriority = 1;
    static constexpr BaseType_t TaskCore = 0;

    static constexpr uint32_t PublishIntervalMs = 1000;

    EventScheduler& _eventScheduler;
    const ConfigurationManager& _configuration;
    uint32_t _revision = 0;

    DateTimeConfig _config{};
    DateTimeRuntimeConfig _runtimeConfig{};

    TaskHandle_t _taskHandle = nullptr;

    uint64_t _startMs = 0;

    // lwIP retains pointers to these names until SNTP is stopped.
    decltype(DateTimeConfig::ntpServers) _activeServers{};
    mutable portMUX_TYPE _syncLock = portMUX_INITIALIZER_UNLOCKED;
    uint32_t _intervalMs = 0;
    uint32_t _syncCount = 0;
    uint32_t _loggedCount = 0;
    int64_t _lastUtc = 0;
    uint64_t _lastSyncMs = 0;

    static DateTimeService* _callbackTarget;

    static void taskEntry(void* parameter);
    static void onTimeSynchronized(struct timeval* tv);

    void run();
    void updateNtp();
    void publishDateTime();

    static uint64_t monotonicMs();
};
