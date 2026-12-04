#pragma once

#include <Arduino.h>
#include <atomic>
#include <WiFi.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../config/WiFiConfig.h"
#include "../config/WiFiCredentials.h"


class WiFiService
{
public:
    explicit WiFiService(
        const WiFiConfig& config,
        const WiFiCredentials& credentials
    );

    WiFiService(const WiFiService&) = delete;
    WiFiService& operator=(const WiFiService&) = delete;

    WiFiService() = default;

    bool begin(
        const WiFiConfig& config,
        const WiFiCredentials& credentials
);

    uint32_t localAddress() const { return _localAddress.load(std::memory_order_relaxed); }

private:
    enum class State : uint8_t
    {
        Disconnected,
        Connecting,
        Connected,
        WaitingToRetry
    };

    static constexpr uint32_t TaskStackBytes = 4096;
    static constexpr UBaseType_t TaskPriority = 1;
    static constexpr BaseType_t TaskCore = 0;

    std::atomic<uint32_t> _localAddress{0};
    WiFiConfig _config{};
    WiFiCredentials _credentials{};

    State _state = State::Disconnected;

    uint64_t _stateStartMs = 0;

    TaskHandle_t _taskHandle = nullptr;

    static void taskEntry(void* parameter);

    void run();

    void update(uint64_t nowMs);

    void startConnection();

    void changeState(State state);

    static uint64_t monotonicMs();
};