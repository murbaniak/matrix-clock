#pragma once

#include <Arduino.h>
#include <atomic>
#include <mutex>
#include <optional>
#include <WiFi.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../config/WiFiConfig.h"
#include "../config/WiFiCredentials.h"
#include "ProvisioningPortal.h"

class ConfigurationManager;
class FlashWriteCoordinator;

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
    bool provisioningVisible() const
    {
        const auto phase = provisioning();
        if (_stationMode.load())
            return _stationFeedback.load();
        return phase != Provisioning::Inactive && (phase != Provisioning::Succeeded || _portalOpen.load());
    }
    enum class StationResult : uint8_t { None, Pending, Connected, Failed, SaveFailed };
    bool reserveStation(const WiFiCredentials& candidate, uint32_t id);
    void acknowledgeStation(bool sent);
    bool requestStationScan();
    bool stationMode() const { return _stationMode.load(); }
    bool stationBusy() const { return _stationBusy.load(); }
    void stationStatus(JsonObject root) const;
    enum class CandidateFailure : uint8_t { None, Connection, Persistence };
    CandidateFailure candidateFailure() const { return _candidateFailure.load(); }
    bool candidateQueued() const;
    bool requestProvisioning();
    bool submitCandidate(const WiFiCredentials& candidate);
    bool cancelProvisioning();
    bool touchProvisioning();
    bool copyProvisioningAccess(ProvisioningAccess& access) const { return _portal.copyAccess(access); }
    uint32_t provisionedAddress() const { return _verifiedAddress.load(); }
    uint32_t provisioningSuccessId() const { return _provisioningSuccessId.load(); }
    void commitVerifiedCandidate(ConfigurationManager& manager, FlashWriteCoordinator& flashWriteCoordinator);

    uint32_t localAddress() const { return _localAddress.load(std::memory_order_relaxed); }

    struct AssociationStatistics
    {
        bool active = false;
        uint64_t successfulAssociations = 0;
        uint64_t disconnections = 0;
        uint64_t reconnects = 0;
        std::optional<uint64_t> durationMs;
        std::optional<uint8_t> lastDisconnectionReason;
        std::optional<uint8_t> channel;
    };

    AssociationStatistics associationStatistics() const;

private:
    friend struct ProvisioningPresentationTest;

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
    static constexpr uint64_t CompletionGraceMs = 8000;

    std::atomic<uint32_t> _localAddress{0};
    mutable portMUX_TYPE _associationLock = portMUX_INITIALIZER_UNLOCKED;
    uint64_t _associationStartMs = 0;
    uint64_t _successfulAssociations = 0;
    uint64_t _associationDisconnections = 0;
    std::optional<uint8_t> _lastAssociationDisconnectionReason;
    bool _associationActive = false;
    WiFiConfig _config{};
    WiFiCredentials _credentials{};
    WiFiCredentials _candidate{};
    mutable std::mutex _provisioningMutex;
    std::atomic<Provisioning> _provisioning{Provisioning::Inactive};
    std::atomic<CandidateFailure> _candidateFailure{CandidateFailure::None};
    uint64_t _lastProvisioningActivityMs = 0;
    bool _candidatePending = false;
    bool _cancelRequested = false;
    bool _disconnectCandidate = false;
    ProvisioningPortal _portal;
    std::atomic<bool> _portalOpen{false};
    std::atomic<uint32_t> _verifiedAddress{0};
    std::atomic<uint32_t> _provisioningSuccessId{0};
    uint64_t _completionStartMs = 0;
    bool _headlessSession = false;
    std::atomic<bool> _stationMode{false}, _stationBusy{false}, _stationFeedback{false};
    StationResult _stationResult = StationResult::None;
    uint32_t _stationId = 0;
    uint64_t _stationStartMs = 0, _stationFeedbackUntil = 0;
    bool _stationScan = false;
    bool _stationReserved = false;
#ifdef WOKWI_SIMULATION
    bool _simulateGuest = false;
#endif

    State _state = State::Disconnected;

    uint64_t _stateStartMs = 0;
    wl_status_t _candidateLastStatus = WL_IDLE_STATUS;

    TaskHandle_t _taskHandle = nullptr;

    static void taskEntry(void* parameter);

    void run();

    void recordAssociationEvent(WiFiEvent_t event, const WiFiEventInfo_t& info);
    void update(uint64_t nowMs);
    bool updateProvisioning(uint64_t nowMs, wl_status_t status, bool scanReady);
    void discardCandidate();

    void startConnection();

    void changeState(State state);

    static uint64_t monotonicMs();
};
