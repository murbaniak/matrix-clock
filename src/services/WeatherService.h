#pragma once

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "IWeatherProvider.h"
#include "../config/WeatherConfig.h"
#include "../config/LocationResolutionRequest.h"
#include "../events/EventQueue.h"

class DateTimeService;

class WeatherService
{
public:
    struct Resolution
    {
        LocationConfig location;
        uint64_t generation = 0;
    };

    WeatherService(EventQueue& events, const DateTimeService& clock, IWeatherProvider& provider)
        : _events(events), _clock(clock), _provider(provider) {}

    bool begin(const WeatherConfig& config, const LocationResolutionRequest& request);
    bool submitLocation(const LocationResolutionRequest& request);
    bool takeResolution(Resolution& resolution);
    void reportHealth() const;
    uint32_t stackHeadroom() const { return _stackFree.load(); }

private:
    enum class State : uint8_t
    {
        Disabled, Waiting, Resolving, Unresolved, Retrieving, Ready, Retrying, Failed
    };

    static constexpr uint32_t TaskStackBytes = 8192;

    EventQueue& _events;
    const DateTimeService& _clock;
    IWeatherProvider& _provider;
    WeatherConfig _config{};
    LocationConfig _location{};
    uint64_t _generation = 0;
    uint32_t _resolutionTimeoutMs = 0;
    WeatherData _latest{};
    bool _pendingEvent = false;

    StaticQueue_t _requestStorage{};
    uint8_t _requestBuffer[sizeof(LocationResolutionRequest)]{};
    QueueHandle_t _requestQueue = nullptr;
    StaticQueue_t _resolutionStorage{};
    uint8_t _resolutionBuffer[sizeof(Resolution)]{};
    QueueHandle_t _resolutionQueue = nullptr;

    std::atomic<State> _state{State::Disabled};
    std::atomic<WeatherStatus> _status{WeatherStatus::Unavailable};
    std::atomic<bool> _resolved{false};
    std::atomic<bool> _retrieved{false};
    std::atomic<uint32_t> _stackFree{0};

    static void taskEntry(void* context);
    void run();
    void setState(State state);
    void publishPending();
};
