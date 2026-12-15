#include "../diagnostics/StartupHeapTrace.h"
#include "WeatherService.h"
#include "OutdoorTemperatureFixture.h"

#include "DateTimeService.h"
#include "LocationResolver.h"
#include "../config/ConfigurationManager.h"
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

bool WeatherService::begin()
{
    _resolutionQueue = xQueueCreateStatic(1, sizeof(Resolution), _resolutionBuffer,
                                          &_resolutionStorage);
    if (!_resolutionQueue ||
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

bool WeatherService::takeResolution(Resolution& resolution)
{
    return _resolutionQueue && xQueueReceive(_resolutionQueue, &resolution, 0) == pdTRUE;
}

bool WeatherService::tryBeginLocationPersistence()
{
    return tryBeginHttps(0);
}

void WeatherService::finishLocationPersistence(uint64_t generation)
{
    portENTER_CRITICAL(&_locationLock);
    _completedLocation = generation;
    _locationOperationActive = false;
    portEXIT_CRITICAL(&_locationLock);
}

bool WeatherService::tryBeginHttps(uint64_t pendingLocation)
{
    portENTER_CRITICAL(&_locationLock);
    const bool ready = !_locationOperationActive &&
        (!pendingLocation || _completedLocation == pendingLocation);
    if (ready)
        _locationOperationActive = true;
    portEXIT_CRITICAL(&_locationLock);
    return ready;
}

void WeatherService::finishHttps()
{
    portENTER_CRITICAL(&_locationLock);
    _locationOperationActive = false;
    portEXIT_CRITICAL(&_locationLock);
}

void WeatherService::reportHealth() const
{
    constexpr const char* states[] =
        {"disabled", "waiting", "resolving", "persisting", "unresolved", "retrieving", "ready", "retrying", "failed"};
    constexpr const char* statuses[] = {"unavailable", "valid", "stale"};
    Serial.printf("[WEATHER] Open-Meteo, enabled: %s, state: %s, location: %s, "
                  "retrieved: %s, data: %s, stack free: %u bytes\r\n",
                  _state.load() == State::Disabled ? "no" : "yes",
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
#if defined(WOKWI_SIMULATION) && defined(MATRIX_TEMP_COLOUR_FIXTURE)
    pinMode(BoardConfig::OUTDOOR_TEMPERATURE_SIM_FAULT, INPUT);
    Serial.println("[WEATHER] Deterministic outdoor GPIO fixture");
    for (;;)
    {
        LocationResolutionRequest request;
        _configuration.copyWeatherConfig(_config, request, _epoch, _revision);
        _latest = OutdoorTemperatureFixture::read(_config.enabled, _epoch, monotonicMs());
        _status.store(_latest.status);
        _retrieved.store(_latest.status == WeatherStatus::Valid);
        _state.store(_config.enabled ? State::Ready : State::Disabled);
        _stackFree.store(uxTaskGetStackHighWaterMark(nullptr));
        _pendingEvent = true;
        publishPending();
        vTaskDelay(pdMS_TO_TICKS(250));
    }
#else
    uint64_t requestFinishedMs = 0;
    uint32_t retryAfterMs = 0;
    bool retrying = false;
    bool terminalLocation = false;
    uint64_t pendingLocation = 0;
    const auto refresh = [&]
    {
        LocationResolutionRequest request;
        const uint32_t previousEpoch = _epoch;
        if (!_configuration.copyWeatherConfig(_config, request, _epoch, _revision))
            return;
        if (request.generation != _generation || (_epoch != previousEpoch && !pendingLocation))
        {
            _location = request.location;
            pendingLocation = 0;
        }
        if (_epoch != previousEpoch)
        {
            _latest = {};
            _sampleAgeMs = 0;
            _status.store(_latest.status);
            _retrieved.store(false);
            _pendingEvent = true;
            requestFinishedMs = 0;
            terminalLocation = false;
            setState(_config.enabled ? State::Waiting : State::Disabled);
        }
        _generation = request.generation;
        _resolved.store(_location.resolved);
    };
    _pendingEvent = true;
    for (;;)
    {
        refresh();
        const auto now = monotonicMs();
        const auto utc = static_cast<int64_t>(time(nullptr));
        if (_latest.status != WeatherStatus::Unavailable)
        {
            const auto freshness = _config.staleTimeoutMs > _sampleAgeMs
                ? _config.staleTimeoutMs - _sampleAgeMs : 0;
            const bool expired = now - _latest.receivedMs >= freshness ||
                utc - _latest.observedUtc >= static_cast<int64_t>(_config.staleTimeoutMs / 1000);
            const auto status = expired ? WeatherStatus::Stale : WeatherStatus::Valid;
            if (_latest.status != status || _latest.freshnessMs != freshness)
            {
                _latest.status = status;
                _latest.freshnessMs = freshness;
                _status.store(status);
                _pendingEvent = true;
            }
        }
        publishPending();
        _stackFree.store(uxTaskGetStackHighWaterMark(nullptr));

        if (_config.enabled && !terminalLocation)
        {
            if (WiFi.status() != WL_CONNECTED || _clock.getMode() != DateTimeMode::Ntp ||
                !_clock.hasSynchronized() || utc < 1704067200)
            {
                setState(State::Waiting);
            }
            else if (!requestFinishedMs || now - requestFinishedMs >= (retrying
                ? std::max(_config.retryIntervalMs, retryAfterMs) : _config.updateIntervalMs))
            {
                if (!tryBeginHttps(pendingLocation))
                {
                    if (pendingLocation)
                        setState(State::Persisting);
                    vTaskDelay(pdMS_TO_TICKS(250));
                    continue;
                }
                const uint32_t startedEpoch = _epoch;
                const uint64_t startedGeneration = _generation;
                FetchResult result{FetchStatus::Success};
                if (!_location.resolved)
                {
                    setState(State::Resolving);
                    LocationConfig resolved;
                    STARTUP_HEAP_ONCE("geocode.first.before");
                    result = LocationResolver::resolve(_location, _config.requestTimeoutMs, resolved);
                    STARTUP_HEAP_ONCE("geocode.first.cleaned");
                    finishHttps();
                    refresh();
                    if (_epoch != startedEpoch || _generation != startedGeneration)
                        continue;
                    if (result.status == FetchStatus::Success)
                    {
                        const Resolution message{resolved, startedGeneration};
                        if (xQueueOverwrite(_resolutionQueue, &message) == pdPASS)
                        {
                            pendingLocation = startedGeneration;
                            requestFinishedMs = 0;
                            _location = resolved;
                            _resolved.store(true);
                            setState(State::Persisting);
                        }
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
                    STARTUP_HEAP_ONCE("weather.first.before");
                    result = _provider.fetchCurrent(_location, _config.requestTimeoutMs, observation);
                    STARTUP_HEAP_ONCE("weather.first.cleaned");
                    finishHttps();
                    const auto received = monotonicMs();
                    refresh();
                    if (_epoch != startedEpoch)
                        continue;
                    if (result.status == FetchStatus::Success)
                    {
                        const auto ageSeconds = std::max<int64_t>(0, time(nullptr) - observation.observedUtc);
                        auto ageMs = static_cast<uint64_t>(ageSeconds) * 1000;
                        if (_latest.status != WeatherStatus::Unavailable && observation.observedUtc == _latest.observedUtc)
                            ageMs = std::max(ageMs, _sampleAgeMs + received - _latest.receivedMs);
                        if (ageMs >= _config.staleTimeoutMs ||
                            observation.observedUtc < _latest.observedUtc)
                        {
                            result.status = FetchStatus::InvalidResponse;
                        }
                        else
                        {
                            _sampleAgeMs = static_cast<uint32_t>(ageMs);
                            observation.freshnessMs = _config.staleTimeoutMs - _sampleAgeMs;
                            observation.configurationEpoch = _epoch;
                            observation.receivedMs = received;
                            observation.status = WeatherStatus::Valid;
                            _latest = observation;
                            _status.store(_latest.status);
                            if (!_retrieved.exchange(true))
                            {
                                STARTUP_HEAP_ONCE("weather.first.valid");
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
                            requestFinishedMs = received;
                            retrying = false;
                        }
                    }
                }
                if (result.status != FetchStatus::Success && !terminalLocation)
                {
                    if (_state.load() != State::Retrying)
                        Serial.printf("[WEATHER] Request failed, result %u, HTTP status %d\r\n",
                                      static_cast<unsigned>(result.status), result.httpStatus);
                    setState(State::Retrying);
                    requestFinishedMs = monotonicMs();
                    retryAfterMs = result.retryAfterMs;
                    retrying = true;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
#endif
}
