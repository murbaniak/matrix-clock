#pragma once

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "IWeatherProvider.h"
#include "../config/WeatherConfig.h"
#include "../events/EventQueue.h"

class DateTimeService;

class WeatherService
{
public:
    struct Resolution
    {
        LocationConfig location;
        uint32_t revision;
    };

    WeatherService(EventQueue& events, const DateTimeService& clock, IWeatherProvider& provider)
        : _events(events), _clock(clock), _provider(provider) {}

    bool begin(const WeatherConfig& config, const LocationConfig& location, uint32_t revision);
    bool takeResolution(Resolution& resolution);
    void reportHealth() const;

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
    uint32_t _revision = 0;
    WeatherData _latest{};
    uint64_t _expiresMs = 0;
    bool _pendingEvent = false;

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
