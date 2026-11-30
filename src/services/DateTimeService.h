#pragma once

#include <Arduino.h>
#include <atomic>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../events/EventQueue.h"

enum class DateTimeMode : uint8_t
{
    Simulated,
    Ntp
};

struct DateTimeConfig
{
    DateTimeMode mode = DateTimeMode::Ntp;

    int64_t initialUtcTimestamp = 1798761595LL;

    const char* timezone =
        "CET-1CEST,M3.5.0,M10.5.0/3";

    const char* ntpServer1 = "ch.pool.ntp.org";
    const char* ntpServer2 = "pool.ntp.org";
    const char* ntpServer3 = "time.google.com";

    uint32_t syncIntervalMs = 3600000;
};

class DateTimeService
{
public:
    explicit DateTimeService(
        EventQueue& eventQueue
    );

    DateTimeService(const DateTimeService&) = delete;
    DateTimeService& operator=(
        const DateTimeService&) = delete;

    bool begin(const DateTimeConfig& config);

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    static constexpr UBaseType_t TaskPriority = 1;
    static constexpr BaseType_t TaskCore = 0;

    static constexpr uint32_t PublishIntervalMs = 1000;

    EventQueue& _eventQueue;

    DateTimeConfig _config{};

    TaskHandle_t _taskHandle = nullptr;

    uint64_t _startMs = 0;

    bool _ntpStarted = false;
    bool _hasSynchronized = false;

    static std::atomic<bool> _syncReceived;

    static void taskEntry(void* parameter);

    static void onTimeSynchronized(
        struct timeval* timeValue
    );

    void run();

    void updateNtp();

    void publishDateTime();

    static uint64_t monotonicMs();
};