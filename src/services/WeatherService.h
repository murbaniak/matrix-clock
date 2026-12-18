#pragma once

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "IWeatherProvider.h"
#include "../core/OperationScheduler.h"
#include "../config/WeatherConfig.h"
#include "../config/LocationResolutionRequest.h"
#include "../events/EventQueue.h"

class DateTimeService;
class ConfigurationManager;

class WeatherService
{
public:
    struct Resolution
    {
        LocationConfig location;
        uint64_t generation = 0;
    };

    WeatherService(EventQueue& events, const DateTimeService& clock, IWeatherProvider& provider,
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

    static constexpr uint32_t TaskStackBytes = 8192;

    EventQueue& _events;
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
    bool _pendingEvent = false;

    StaticQueue_t _resolutionStorage{};
    uint8_t _resolutionBuffer[sizeof(Resolution)]{};
    QueueHandle_t _resolutionQueue = nullptr;

    std::atomic<State> _state{State::Disabled};
    std::atomic<RefreshRequest> _refreshRequest{RefreshRequest::Disabled};
    std::atomic<WeatherStatus> _status{WeatherStatus::Unavailable};
    std::atomic<bool> _resolved{false};
    std::atomic<bool> _retrieved{false};
    std::atomic<uint32_t> _stackFree{0};

    static void taskEntry(void* context);
    void run();
    void setState(State state);
    void publishPending();
};
