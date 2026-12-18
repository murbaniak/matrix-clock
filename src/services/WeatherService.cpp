#include "../diagnostics/StartupHeapTrace.h"
#include "../diagnostics/OperationHeapTrace.h"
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

bool WeatherService::requestRefresh()
{
    auto expected = RefreshRequest::Idle;
    if (_refreshRequest.compare_exchange_strong(expected, RefreshRequest::Pending))
        return true;

    return expected == RefreshRequest::Pending || expected == RefreshRequest::Retrieving;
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
    using Scheduler = OperationScheduler;
    enum class LookupState : uint8_t { Pending, AwaitingSave, Terminal };
    LookupState lookup = LookupState::Pending;
    uint64_t lookupFinishedMs = 0;
    uint32_t lookupRetryAfterMs = 0;
    uint64_t durableGeneration = 0;
    uint64_t retrievalFinishedMs = 0;
    uint32_t retrievalRetryAfterMs = 0;
    bool retrievalRetrying = false;
    bool refreshPending = false;
    Scheduler::IntentToken intent;
    const auto cancelIntent = [&]
    {
        if (intent.generation)
        {
            _scheduler.cancel(intent);
            intent = {};
        }
    };
    const auto refresh = [&]
    {
        LocationResolutionRequest request{};
        const uint32_t previousEpoch = _epoch;
        const uint64_t previousDurable = durableGeneration;
        const bool wasEnabled = _config.enabled;
        if (!_configuration.copyWeatherConfig(_config, request, _epoch, _revision, &durableGeneration))
            return;

        if (wasEnabled != _config.enabled || _epoch != previousEpoch ||
            (_config.enabled && _refreshRequest.load() == RefreshRequest::Disabled))
            _refreshRequest.store(_config.enabled ? RefreshRequest::Idle : RefreshRequest::Disabled);

        if (request.generation != _generation || (_config.enabled && !wasEnabled && lookup == LookupState::Terminal))
        {
            lookup = LookupState::Pending;
            lookupFinishedMs = 0;
        }
        if (!_config.enabled || request.generation != _generation || _epoch != previousEpoch ||
            durableGeneration != previousDurable)
            cancelIntent();

        if (_epoch != previousEpoch || durableGeneration != previousDurable || wasEnabled != _config.enabled)
        {
            _latest = {};
            _sampleAgeMs = 0;
            _status.store(_latest.status);
            _retrieved.store(false);
            _pendingEvent = true;
            retrievalFinishedMs = 0;
            retrievalRetrying = false;
            refreshPending = _config.enabled && durableGeneration;
            setState(_config.enabled ? State::Waiting : State::Disabled);
        }
        _location = request.location;
        _generation = request.generation;
        _resolved.store(durableGeneration != 0);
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

        const auto refreshDelayMs = retrievalRetrying ? std::max(_config.retryIntervalMs, retrievalRetryAfterMs)
                                                      : _config.updateIntervalMs;
        const bool refreshDue = retrievalFinishedMs && now - retrievalFinishedMs >= refreshDelayMs;
        const bool manualReady = (!retrievalRetrying || refreshDue) &&
                                 _refreshRequest.load() == RefreshRequest::Pending;
        if (_config.enabled && durableGeneration && (refreshDue || manualReady))
            refreshPending = true;

        const bool geocode = !_location.resolved && lookup == LookupState::Pending &&
            (!lookupFinishedMs || now - lookupFinishedMs >= std::max(_config.retryIntervalMs, lookupRetryAfterMs));
        const bool retrieve = durableGeneration && refreshPending;
        if (!_config.enabled || WiFi.status() != WL_CONNECTED || _clock.getMode() != DateTimeMode::Ntp ||
            !_clock.hasSynchronized() || utc < 1704067200)
        {
            cancelIntent();
            setState(_config.enabled ? State::Waiting : State::Disabled);
        }
        else if (geocode || retrieve)
        {
            if (!intent.generation)
                intent = _scheduler.request(Scheduler::Producer::Weather,
                    geocode ? Scheduler::Operation::WeatherGeocoding : Scheduler::Operation::WeatherRetrieval,
                    Scheduler::Priority::Low, Scheduler::nowMs());
            Scheduler::Lease permit(_scheduler, _scheduler.tryAcquire(intent, Scheduler::nowMs()));
            if (permit)
            {
                intent = {};
                const auto startedEpoch = _epoch;
                const auto lookupGeneration = _generation;
                const auto committedGeneration = durableGeneration;
                if (geocode)
                {
                    setState(State::Resolving);
                    LocationConfig resolved;
                    STARTUP_HEAP_ONCE("geocode.first.before");
                    const auto result = [&]
                    {
                        OperationHeapTrace heapTrace("location.resolve");
                        const auto fetched = LocationResolver::resolve(_location, _config.requestTimeoutMs, resolved);
                        heapTrace.setResult(fetched.status == FetchStatus::Success ? "success" :
                            fetched.status == FetchStatus::Retry ? "retry" :
                            fetched.status == FetchStatus::InvalidResponse ? "invalid_response" : "failed");
                        return fetched;
                    }();
                    STARTUP_HEAP_ONCE("geocode.first.cleaned");
                    permit.reset();
                    refresh();
                    if (!_config.enabled || _generation != lookupGeneration)
                        continue;
                    if (result.status == FetchStatus::Success)
                    {
                        const Resolution message{resolved, lookupGeneration};
                        if (xQueueOverwrite(_resolutionQueue, &message) == pdPASS)
                        {
                            lookup = LookupState::AwaitingSave;
                            if (_config.enabled)
                                setState(State::Persisting);
                        }
                    }
                    else if (result.status == FetchStatus::Retry)
                    {
                        lookupFinishedMs = monotonicMs();
                        lookupRetryAfterMs = result.retryAfterMs;
                        if (_config.enabled)
                            setState(State::Retrying);
                    }
                    else
                    {
                        lookup = LookupState::Terminal;
                        if (_config.enabled)
                            setState(State::Unresolved);
                        Serial.printf("[LOCATION] Lookup stopped, result %u\r\n",
                                      static_cast<unsigned>(result.status));
                    }
                }
                else
                {
                    // The same retrieval consumes a pending request and covers requests made in flight.
                    _refreshRequest.store(RefreshRequest::Retrieving);
                    refreshPending = false;
                    if (!_retrieved.load() && _state.load() != State::Retrying)
                        setState(State::Retrieving);
                    WeatherData observation;
                    STARTUP_HEAP_ONCE("weather.first.before");
                    auto result = [&]
                    {
                        OperationHeapTrace heapTrace("weather.fetch");
                        const auto fetched = _provider.fetchCurrent(_location, _config.requestTimeoutMs, observation);
                        _refreshRequest.store(RefreshRequest::Idle);
                        heapTrace.setResult(fetched.status == FetchStatus::Success ? "success" :
                            fetched.status == FetchStatus::Retry ? "retry" :
                            fetched.status == FetchStatus::InvalidResponse ? "invalid_response" : "failed");
                        return fetched;
                    }();
                    STARTUP_HEAP_ONCE("weather.first.cleaned");
                    permit.reset();
                    const auto received = monotonicMs();
                    refresh();
                    if (!_config.enabled || _epoch != startedEpoch || durableGeneration != committedGeneration)
                        continue;

                    if (result.status == FetchStatus::Success)
                    {
                        const auto ageSeconds = std::max<int64_t>(0, time(nullptr) - observation.observedUtc);
                        auto ageMs = static_cast<uint64_t>(ageSeconds) * 1000;
                        if (_latest.status != WeatherStatus::Unavailable && observation.observedUtc == _latest.observedUtc)
                            ageMs = std::max(ageMs, _sampleAgeMs + received - _latest.receivedMs);
                        if (ageMs >= _config.staleTimeoutMs || observation.observedUtc < _latest.observedUtc)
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
                        }
                    }
                    retrievalFinishedMs = received;
                    retrievalRetrying = result.status != FetchStatus::Success;
                    retrievalRetryAfterMs = result.retryAfterMs;
                    if (retrievalRetrying)
                    {
                        if (_state.load() != State::Retrying)
                            Serial.printf("[WEATHER] Request failed, result %u, HTTP status %d\r\n",
                                          static_cast<unsigned>(result.status), result.httpStatus);
                        setState(State::Retrying);
                    }
                }
            }
        }
        else
        {
            cancelIntent();
            if (!durableGeneration && (lookup == LookupState::AwaitingSave || _location.resolved))
                setState(State::Persisting);
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
#endif
}
