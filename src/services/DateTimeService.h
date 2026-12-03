#pragma once

#include <Arduino.h>
#include <atomic>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../events/EventQueue.h"
#include "../config/DateTimeConfig.h"
#include "../config/DateTimeRuntimeConfig.h"

class DateTimeService
{
public:
    explicit DateTimeService(EventQueue& eventQueue);

    DateTimeService(const DateTimeService&) = delete;
    DateTimeService& operator=(const DateTimeService&) = delete;

    bool begin(
        const DateTimeConfig& config,
        const DateTimeRuntimeConfig& runtimeConfig = {}
    );

    DateTimeMode getMode() const;
    bool hasSynchronized() const;

private:
    static constexpr uint32_t TaskStackBytes = 4096;
    static constexpr UBaseType_t TaskPriority = 1;
    static constexpr BaseType_t TaskCore = 0;

    static constexpr uint32_t PublishIntervalMs = 1000;

    EventQueue& _eventQueue;

    DateTimeConfig _config{};
    DateTimeRuntimeConfig _runtimeConfig{};

    TaskHandle_t _taskHandle = nullptr;

    uint64_t _startMs = 0;

    bool _ntpStarted = false;
    std::atomic<bool> _hasSynchronized{false};

    static std::atomic<bool> _syncReceived;

    static void taskEntry(void* parameter);
    static void onTimeSynchronized(struct timeval* tv);

    void run();
    void updateNtp();
    void publishDateTime();

    static uint64_t monotonicMs();
};