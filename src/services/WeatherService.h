#pragma once

#include <atomic>
#include <optional>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "IWeatherProvider.h"
#include "../core/OperationScheduler.h"
#include "../config/WeatherConfig.h"
#include "../config/LocationResolutionRequest.h"
#include "../events/EventScheduler.h"

class DateTimeService;
class ConfigurationManager;

class WeatherService
{
public:
    enum class LocationStatus : uint8_t { Pending, AwaitingSave, Terminal, Resolved };

    struct WeatherStatistics
    {
        WeatherStatus status = WeatherStatus::Unavailable;
        uint32_t retrievalAttempts = 0;
        uint32_t successfulRetrievals = 0;
        uint32_t failedRetrievals = 0;
        uint32_t discardedRetrievals = 0;
        std::optional<uint64_t> lastRetrievalDurationMs;
        std::optional<uint64_t> averageRetrievalDurationMs;
        std::optional<uint64_t> maxRetrievalDurationMs;
        std::optional<uint64_t> lastSuccessfulRetrievalAgeMs;
        // Scheduling eligibility only. Network readiness and admission still apply.
        std::optional<uint64_t> nextRetrievalInMs;
    };

    struct LocationStatistics
    {
        LocationStatus status = LocationStatus::Pending;
        bool resolved = false;
        uint32_t resolutionAttempts = 0;
        uint32_t successfulResolutions = 0;
        uint32_t failedResolutions = 0;
        uint32_t discardedResolutions = 0;
        std::optional<uint64_t> lastResolutionDurationMs;
    };

    struct Diagnostics
    {
        WeatherStatistics weather;
        LocationStatistics location;
    };

    Diagnostics diagnostics() const;

    struct Resolution
    {
        LocationConfig location;
        uint64_t generation = 0;
    };

    WeatherService(EventScheduler& events, const DateTimeService& clock, IWeatherProvider& provider,
                   const ConfigurationManager& configuration, OperationScheduler& scheduler)
        : _events(events), _clock(clock), _provider(provider), _configuration(configuration),
          _scheduler(scheduler) {}

    bool begin();
    bool requestRefresh();
    bool takeResolution(Resolution& resolution);
    void reportHealth() const;
    uint32_t stackHeadroom() const { return _stackFree.load(); }

private:
    enum class State : uint8_t
    {
        Disabled, Waiting, Resolving, Persisting, Unresolved, Retrieving, Ready, Retrying, Failed
    };
    enum class RefreshRequest : uint32_t { Disabled, Idle, Pending, Retrieving };
    enum class RetrievalOutcome : uint8_t { Accepted, Failed, Discarded };

    static constexpr uint32_t TaskStackBytes = 8192;

    EventScheduler& _events;
    const DateTimeService& _clock;
    IWeatherProvider& _provider;
    const ConfigurationManager& _configuration;
    OperationScheduler& _scheduler;
    WeatherConfig _config{};
    uint32_t _revision = 0;
    uint32_t _epoch = 0;
    LocationConfig _location{};
    uint64_t _generation = 0;
    uint32_t _sampleAgeMs = 0;
    WeatherData _latest{};
    bool _pendingNotification = false;

    StaticQueue_t _resolutionStorage{};
    uint8_t _resolutionBuffer[sizeof(Resolution)]{};
    QueueHandle_t _resolutionQueue = nullptr;

    std::atomic<State> _state{State::Disabled};
    std::atomic<RefreshRequest> _refreshRequest{RefreshRequest::Disabled};
    std::atomic<WeatherStatus> _status{WeatherStatus::Unavailable};
    std::atomic<bool> _resolved{false};
    std::atomic<bool> _retrieved{false};
    std::atomic<uint32_t> _stackFree{0};

    // The weather task writes these values. Other tasks may copy diagnostics.
    mutable portMUX_TYPE _diagnosticsLock = portMUX_INITIALIZER_UNLOCKED;
    LocationStatus _lookup = LocationStatus::Pending;
    uint32_t _retrievalAttempts = 0, _successfulRetrievals = 0;
    uint32_t _failedRetrievals = 0, _discardedRetrievals = 0;
    uint32_t _resolutionAttempts = 0, _successfulResolutions = 0;
    uint32_t _failedResolutions = 0, _discardedResolutions = 0;
    uint64_t _lastRetrievalUs = 0, _totalRetrievalUs = 0, _maxRetrievalUs = 0;
    uint64_t _lastSuccessfulRetrievalMs = 0, _lastResolutionUs = 0;
    uint64_t _retrievalEligibleMs = UINT64_MAX;

    static void taskEntry(void* context);
    void run();
    void setState(State state);
    void publishPending();
    void recordRetrieval(RetrievalOutcome outcome, uint64_t durationUs, uint64_t receivedMs = 0);
};
