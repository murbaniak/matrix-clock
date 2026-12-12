#pragma once

#include <Arduino.h>
#include <atomic>
#include <mutex>
#include <WiFi.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../config/WiFiConfig.h"
#include "../config/WiFiCredentials.h"

class ConfigurationManager;

class WiFiService
{
public:
    WiFiService(const WiFiService&) = delete;
    WiFiService& operator=(const WiFiService&) = delete;

    WiFiService() = default;

    bool begin(
        const WiFiConfig& config,
        const WiFiCredentials& credentials,
        bool simulateGuest = false
    );

    enum class Provisioning : uint8_t
    {
        Inactive,
        Requested,
        Active,
        Verifying,
        Verified,
        Failed,
        Succeeded
    };

    Provisioning provisioning() const { return _provisioning.load(); }
    bool requestProvisioning();
    bool submitCandidate(const WiFiCredentials& candidate);
    bool cancelProvisioning();
    void commitVerifiedCandidate(ConfigurationManager& manager);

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
    static constexpr uint64_t ProvisioningTimeoutMs = 10 * 60 * 1000;

    std::atomic<uint32_t> _localAddress{0};
    WiFiConfig _config{};
    WiFiCredentials _credentials{};
    WiFiCredentials _candidate{};
    std::mutex _provisioningMutex;
    std::atomic<Provisioning> _provisioning{Provisioning::Inactive};
    uint64_t _lastProvisioningActivityMs = 0;
    bool _candidatePending = false;
    bool _cancelRequested = false;
    bool _disconnectCandidate = false;
#ifdef WOKWI_SIMULATION
    bool _simulateGuest = false;
#endif

    State _state = State::Disconnected;

    uint64_t _stateStartMs = 0;

    TaskHandle_t _taskHandle = nullptr;

    static void taskEntry(void* parameter);

    void run();

    void update(uint64_t nowMs);
    bool updateProvisioning(uint64_t nowMs, wl_status_t status);
    void discardCandidate();

    void startConnection();

    void changeState(State state);

    static uint64_t monotonicMs();
};
