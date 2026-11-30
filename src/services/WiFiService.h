#pragma once

#include <Arduino.h>
#include <WiFi.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

struct WiFiConfig
{
    const char* ssid = "";
    const char* password = "";

    uint8_t channel = 0;

    uint32_t connectionTimeoutMs = 15000;
    uint32_t reconnectDelayMs = 5000;
    uint32_t pollIntervalMs = 250;
};

class WiFiService
{
public:
    explicit WiFiService(const WiFiConfig& config);

    WiFiService(const WiFiService&) = delete;
    WiFiService& operator=(const WiFiService&) = delete;

    bool begin();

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

    WiFiConfig _config;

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