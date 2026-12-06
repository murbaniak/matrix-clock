#include "WeatherService.h"

#include "DateTimeService.h"
#include "LocationResolver.h"
#include "../app/AppEvents.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <algorithm>
#include <ctime>
#include <cstring>

namespace
{
    uint64_t monotonicMs()
    {
        return esp_timer_get_time() / 1000ULL;
    }
}

bool WeatherService::begin(const WeatherConfig& config, const LocationResolutionRequest& request)
{
    _config = config;
    _location = request.location;
    _generation = request.generation;
    _resolutionTimeoutMs = request.timeoutMs;
    _resolved.store(_location.resolved);
    if (!config.enabled)
        return true;

    _requestQueue = xQueueCreateStatic(1, sizeof(LocationResolutionRequest), _requestBuffer, &_requestStorage);
    _resolutionQueue = xQueueCreateStatic(1, sizeof(Resolution), _resolutionBuffer,
                                          &_resolutionStorage);
    _state.store(State::Waiting);
    if (!_requestQueue || !_resolutionQueue ||
        // Certificate chain verification can occupy CPU 0 for several
        // seconds in Wokwi. Share its time slice with the watched idle task.
        xTaskCreatePinnedToCore(taskEntry, "WeatherService", TaskStackBytes,
                                this, tskIDLE_PRIORITY, nullptr, 0) != pdPASS)
    {
        _state.store(State::Failed);
        return false;
    }
    return true;
}

bool WeatherService::submitLocation(const LocationResolutionRequest& request)
{
    return _requestQueue && xQueueOverwrite(_requestQueue, &request) == pdPASS;
}

bool WeatherService::takeResolution(Resolution& resolution)
{
    return _resolutionQueue && xQueueReceive(_resolutionQueue, &resolution, 0) == pdTRUE;
}

void WeatherService::reportHealth() const
{
    constexpr const char* states[] =
        {"disabled", "waiting", "resolving", "unresolved", "retrieving", "ready", "retrying", "failed"};
    constexpr const char* statuses[] = {"unavailable", "valid", "stale"};
    Serial.printf("[WEATHER] Open-Meteo, enabled: %s, state: %s, location: %s, "
                  "retrieved: %s, data: %s, stack free: %u bytes\r\n",
                  _config.enabled ? "yes" : "no",
                  states[static_cast<unsigned>(_state.load())],
                  _resolved.load() ? "resolved" : "unresolved",
                  _retrieved.load() ? "yes" : "no",
                  statuses[static_cast<unsigned>(_status.load())],
                  static_cast<unsigned>(_stackFree.load()));
}

void WeatherService::taskEntry(void* context)
{
    static_cast<WeatherService*>(context)->run();
}

void WeatherService::setState(State state)
{
    if (_state.exchange(state) != state)
        reportHealth();
}

void WeatherService::publishPending()
{
    if (!_pendingEvent)
        return;
    const auto result = _events.publish(AppEvents::createWeatherChanged(_latest));
    if (result == PublishResult::Enqueued || result == PublishResult::Replaced)
        _pendingEvent = false;
}

void WeatherService::run()
{
    uint64_t nextRequestMs = 0;
    bool terminalLocation = false;
    bool resolutionPending = false;
    _pendingEvent = true;
    for (;;)
    {
        LocationResolutionRequest request;
        if (xQueueReceive(_requestQueue, &request, 0) == pdTRUE)
        {
            const bool sameResolved = _location.resolved && request.location.resolved &&
                _location.latitude == request.location.latitude && _location.longitude == request.location.longitude;
            _location = request.location;
            _generation = request.generation;
            _resolutionTimeoutMs = request.timeoutMs;
            _resolved.store(_location.resolved);
            resolutionPending = false;
            terminalLocation = false;
            if (!sameResolved)
            {
                nextRequestMs = 0;
                _latest = {};
                _status.store(_latest.status);
                _pendingEvent = true;
            }
        }

        if (resolutionPending)
        {
            const Resolution message{_location, _generation};
            resolutionPending = xQueueOverwrite(_resolutionQueue, &message) != pdPASS;
        }

        const auto now = monotonicMs();
        const auto utc = static_cast<int64_t>(time(nullptr));
        if (_latest.status == WeatherStatus::Valid &&
            (now - _latest.receivedMs >= _latest.freshnessMs ||
             utc - _latest.observedUtc >= static_cast<int64_t>(_config.staleTimeoutMs / 1000)))
        {
            _latest.status = WeatherStatus::Stale;
            _status.store(_latest.status);
            _pendingEvent = true;
            Serial.println("[WEATHER] Observation expired");
        }
        publishPending();
        _stackFree.store(uxTaskGetStackHighWaterMark(nullptr));

        if (!terminalLocation)
        {
            if (WiFi.status() != WL_CONNECTED || _clock.getMode() != DateTimeMode::Ntp ||
                !_clock.hasSynchronized() || utc < 1704067200)
            {
                setState(State::Waiting);
            }
            else if (now >= nextRequestMs)
            {
                FetchResult result{FetchStatus::Success};
                if (!_location.resolved)
                {
                    setState(State::Resolving);
                    LocationConfig resolved;
                    result = LocationResolver::resolve(_location, _resolutionTimeoutMs, resolved);
                    if (result.status == FetchStatus::Success)
                    {
                        resolutionPending = true;
                        _location = resolved;
                        _resolved.store(true);
                    }
                    else if (result.status != FetchStatus::Retry)
                    {
                        terminalLocation = true;
                        setState(State::Unresolved);
                        Serial.printf("[LOCATION] Lookup stopped, result %u\r\n",
                                      static_cast<unsigned>(result.status));
                    }
                }
                else
                {
                    // Stay in Ready/Retrying between follow-up requests to
                    // keep serial output focused on service transitions.
                    if (!_retrieved.load() && _state.load() != State::Retrying)
                        setState(State::Retrieving);
                    WeatherData observation;
                    result = _provider.fetchCurrent(_location, _config.requestTimeoutMs, observation);
                    const auto received = monotonicMs();
                    if (result.status == FetchStatus::Success)
                    {
                        const auto ageSeconds = std::max<int64_t>(0, time(nullptr) - observation.observedUtc);
                        const auto ageMs = static_cast<uint64_t>(ageSeconds) * 1000;
                        if (ageMs >= _config.staleTimeoutMs ||
                            observation.observedUtc < _latest.observedUtc ||
                            (observation.observedUtc == _latest.observedUtc && received - _latest.receivedMs >= _latest.freshnessMs))
                        {
                            result.status = FetchStatus::InvalidResponse;
                        }
                        else
                        {
                            observation.freshnessMs = _config.staleTimeoutMs - static_cast<uint32_t>(ageMs);
                            if (observation.observedUtc == _latest.observedUtc)
                            {
                                const auto elapsed = static_cast<uint32_t>(received - _latest.receivedMs);
                                observation.freshnessMs = std::min(observation.freshnessMs,
                                                                  _latest.freshnessMs - elapsed);
                            }
                            observation.receivedMs = received;
                            observation.status = WeatherStatus::Valid;
                            _latest = observation;
                            _status.store(_latest.status);
                            if (!_retrieved.exchange(true))
                            {
                                Serial.printf("[WEATHER] First observation: %.1f C, heap: %u bytes, "
                                              "minimum heap: %u bytes\r\n",
                                              static_cast<double>(observation.temperatureCelsius),
                                              static_cast<unsigned>(ESP.getFreeHeap()),
                                              static_cast<unsigned>(ESP.getMinFreeHeap()));
                            }
                            _pendingEvent = true;
                            publishPending();
                            _stackFree.store(uxTaskGetStackHighWaterMark(nullptr));
                            setState(State::Ready);
                            nextRequestMs = received + _config.updateIntervalMs;
                        }
                    }
                }
                if (result.status != FetchStatus::Success && !terminalLocation)
                {
                    if (_state.load() != State::Retrying)
                        Serial.printf("[WEATHER] Request failed, result %u, HTTP status %d\r\n",
                                      static_cast<unsigned>(result.status), result.httpStatus);
                    setState(State::Retrying);
                    nextRequestMs = monotonicMs() + std::max(_config.retryIntervalMs, result.retryAfterMs);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}
