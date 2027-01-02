#include "../diagnostics/StartupHeapTrace.h"
#include "../diagnostics/OperationHeapTrace.h"
#include "WeatherService.h"
#include "OutdoorTemperatureFixture.h"

#include "DateTimeService.h"
#include "LocationResolver.h"
#include "../config/ConfigurationManager.h"
#include "../app/AppTopics.h"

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

    void increment(uint32_t& count)
    {
        if (count != UINT32_MAX)
            ++count;
    }
}

WeatherService::Diagnostics WeatherService::diagnostics() const
{
    Diagnostics result;
    portENTER_CRITICAL(&_diagnosticsLock);
    auto& weather = result.weather;
    weather.status = _status.load();
    weather.retrievalAttempts = _retrievalAttempts;
    weather.successfulRetrievals = _successfulRetrievals;
    weather.failedRetrievals = _failedRetrievals;
    weather.discardedRetrievals = _discardedRetrievals;
    const auto lastRetrievalUs = _lastRetrievalUs;
    const auto totalRetrievalUs = _totalRetrievalUs;
    const auto maxRetrievalUs = _maxRetrievalUs;
    const auto lastSuccessfulMs = _lastSuccessfulRetrievalMs;
    const auto eligibleMs = _retrievalEligibleMs;
    auto& location = result.location;
    location.resolved = _resolved.load();
    location.status = location.resolved ? LocationStatus::Resolved : _lookup;
    location.resolutionAttempts = _resolutionAttempts;
    location.successfulResolutions = _successfulResolutions;
    location.failedResolutions = _failedResolutions;
    location.discardedResolutions = _discardedResolutions;
    const auto lastResolutionUs = _lastResolutionUs;
    portEXIT_CRITICAL(&_diagnosticsLock);

    const auto now = monotonicMs();
    const auto completed = static_cast<uint64_t>(weather.successfulRetrievals) +
        weather.failedRetrievals + weather.discardedRetrievals;
    if (completed)
    {
        weather.lastRetrievalDurationMs = lastRetrievalUs / 1000;
        weather.averageRetrievalDurationMs = totalRetrievalUs / completed / 1000;
        weather.maxRetrievalDurationMs = maxRetrievalUs / 1000;
    }
    if (weather.successfulRetrievals)
        weather.lastSuccessfulRetrievalAgeMs = now - lastSuccessfulMs;
    if (eligibleMs != UINT64_MAX)
        weather.nextRetrievalInMs = std::max(now, eligibleMs) - now;
    if (location.successfulResolutions || location.failedResolutions || location.discardedResolutions)
        location.lastResolutionDurationMs = lastResolutionUs / 1000;
    return result;
}

void WeatherService::recordRetrieval(RetrievalOutcome outcome, uint64_t durationUs, uint64_t receivedMs)
{
    portENTER_CRITICAL(&_diagnosticsLock);
    _lastRetrievalUs = durationUs;
    _maxRetrievalUs = std::max(_maxRetrievalUs, durationUs);
    _totalRetrievalUs += std::min(durationUs, UINT64_MAX - _totalRetrievalUs);
    switch (outcome)
    {
        case RetrievalOutcome::Accepted:
            increment(_successfulRetrievals);
            _lastSuccessfulRetrievalMs = receivedMs;
            _status.store(WeatherStatus::Valid);
            break;
        case RetrievalOutcome::Failed:
            increment(_failedRetrievals);
            break;
        case RetrievalOutcome::Discarded:
            increment(_discardedRetrievals);
            break;
    }
    portEXIT_CRITICAL(&_diagnosticsLock);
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
    if (!_pendingNotification || !_events.registrationFrozen())
        return;
    const auto result = _events.publish<WeatherData>(AppTopics::WeatherChanged, _latest);
    if (result == EventScheduler::AdmissionResult::Accepted)
        _pendingNotification = false;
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
        portENTER_CRITICAL(&_diagnosticsLock);
        _status.store(_latest.status);
        portEXIT_CRITICAL(&_diagnosticsLock);
        _retrieved.store(_latest.status == WeatherStatus::Valid);
        _state.store(_config.enabled ? State::Ready : State::Disabled);
        _stackFree.store(uxTaskGetStackHighWaterMark(nullptr));
        _pendingNotification = true;
        publishPending();
        vTaskDelay(pdMS_TO_TICKS(250));
    }
#else
    using Scheduler = OperationScheduler;
    uint64_t lookupFinishedMs = 0;
    uint32_t lookupRetryAfterMs = 0;
    uint64_t durableGeneration = 0;
    uint64_t retrievalFinishedMs = 0;
    uint32_t retrievalRetryAfterMs = 0;
    bool retrievalRetrying = false;
    bool refreshPending = false;
    const auto retrievalDelay = [&]
    {
        return retrievalRetrying ? std::max(_config.retryIntervalMs, retrievalRetryAfterMs)
                                 : _config.updateIntervalMs;
    };
    const auto publishRetrievalEligibility = [&](uint32_t delayMs)
    {
        uint64_t eligibleMs = UINT64_MAX;
        if (_config.enabled && durableGeneration)
        {
            if (refreshPending)
                eligibleMs = 0;
            else if (retrievalFinishedMs)
                eligibleMs = retrievalFinishedMs + delayMs;
        }
        portENTER_CRITICAL(&_diagnosticsLock);
        _retrievalEligibleMs = eligibleMs;
        portEXIT_CRITICAL(&_diagnosticsLock);
    };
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

        const bool resetLookup = request.generation != _generation ||
            (_config.enabled && !wasEnabled && _lookup == LocationStatus::Terminal);
        if (resetLookup)
        {
            lookupFinishedMs = 0;
        }
        if (!_config.enabled || request.generation != _generation || _epoch != previousEpoch ||
            durableGeneration != previousDurable)
            cancelIntent();

        const bool resetSample = _epoch != previousEpoch || durableGeneration != previousDurable ||
            wasEnabled != _config.enabled;
        portENTER_CRITICAL(&_diagnosticsLock);
        if (resetLookup)
            _lookup = LocationStatus::Pending;
        if (resetSample)
        {
            _status.store(WeatherStatus::Unavailable);
            _retrievalEligibleMs = _config.enabled && durableGeneration ? 0 : UINT64_MAX;
        }
        _resolved.store(durableGeneration != 0);
        portEXIT_CRITICAL(&_diagnosticsLock);
        if (resetSample)
        {
            _latest = {};
            _latest.configurationEpoch = _epoch;
            _sampleAgeMs = 0;
            _retrieved.store(false);
            _pendingNotification = true;
            retrievalFinishedMs = 0;
            retrievalRetrying = false;
            refreshPending = _config.enabled && durableGeneration;
            setState(_config.enabled ? State::Waiting : State::Disabled);
        }
        _location = request.location;
        _generation = request.generation;
    };
    _pendingNotification = true;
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
                portENTER_CRITICAL(&_diagnosticsLock);
                _status.store(status);
                portEXIT_CRITICAL(&_diagnosticsLock);
                _pendingNotification = true;
            }
        }
        publishPending();
        _stackFree.store(uxTaskGetStackHighWaterMark(nullptr));

        const auto refreshDelayMs = retrievalDelay();
        const bool refreshDue = retrievalFinishedMs && now - retrievalFinishedMs >= refreshDelayMs;
        const bool manualReady = (!retrievalRetrying || refreshDue) &&
                                 _refreshRequest.load() == RefreshRequest::Pending;
        if (_config.enabled && durableGeneration && (refreshDue || manualReady))
            refreshPending = true;
        publishRetrievalEligibility(refreshDelayMs);

        const bool geocode = !_location.resolved && _lookup == LocationStatus::Pending &&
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
                    uint64_t durationUs;
                    const auto result = [&]
                    {
                        OperationHeapTrace heapTrace("location.resolve");
                        portENTER_CRITICAL(&_diagnosticsLock);
                        increment(_resolutionAttempts);
                        portEXIT_CRITICAL(&_diagnosticsLock);
                        const auto startedUs = esp_timer_get_time();
                        const auto fetched = LocationResolver::resolve(_location, _config.requestTimeoutMs, resolved);
                        durationUs = esp_timer_get_time() - startedUs;
                        heapTrace.setResult(fetched.status == FetchStatus::Success ? "success" :
                            fetched.status == FetchStatus::Retry ? "retry" :
                            fetched.status == FetchStatus::InvalidResponse ? "invalid_response" : "failed");
                        return fetched;
                    }();
                    STARTUP_HEAP_ONCE("geocode.first.cleaned");
                    permit.reset();
                    refresh();
                    const bool discarded = !_config.enabled || _generation != lookupGeneration;
                    portENTER_CRITICAL(&_diagnosticsLock);
                    _lastResolutionUs = durationUs;
                    if (discarded)
                        increment(_discardedResolutions);
                    else if (result.status == FetchStatus::Success)
                        increment(_successfulResolutions);
                    else
                    {
                        increment(_failedResolutions);
                        if (result.status != FetchStatus::Retry)
                            _lookup = LocationStatus::Terminal;
                    }
                    portEXIT_CRITICAL(&_diagnosticsLock);
                    if (discarded)
                        continue;
                    if (result.status == FetchStatus::Success)
                    {
                        const Resolution message{resolved, lookupGeneration};
                        if (xQueueOverwrite(_resolutionQueue, &message) == pdPASS)
                        {
                            portENTER_CRITICAL(&_diagnosticsLock);
                            _lookup = LocationStatus::AwaitingSave;
                            portEXIT_CRITICAL(&_diagnosticsLock);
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
                    uint64_t durationUs;
                    auto result = [&]
                    {
                        OperationHeapTrace heapTrace("weather.fetch");
                        portENTER_CRITICAL(&_diagnosticsLock);
                        increment(_retrievalAttempts);
                        _retrievalEligibleMs = UINT64_MAX;
                        portEXIT_CRITICAL(&_diagnosticsLock);
                        const auto startedUs = esp_timer_get_time();
                        const auto fetched = _provider.fetchCurrent(_location, _config.requestTimeoutMs, observation);
                        durationUs = esp_timer_get_time() - startedUs;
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
                    {
                        recordRetrieval(RetrievalOutcome::Discarded, durationUs);
                        continue;
                    }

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
                            recordRetrieval(RetrievalOutcome::Accepted, durationUs, received);
                            if (!_retrieved.exchange(true))
                            {
                                STARTUP_HEAP_ONCE("weather.first.valid");
                                Serial.printf("[WEATHER] First observation: %.1f C, heap: %u bytes, "
                                              "minimum heap: %u bytes\r\n",
                                              static_cast<double>(observation.temperatureCelsius),
                                              static_cast<unsigned>(ESP.getFreeHeap()),
                                              static_cast<unsigned>(ESP.getMinFreeHeap()));
                            }
                            _pendingNotification = true;
                            publishPending();
                            _stackFree.store(uxTaskGetStackHighWaterMark(nullptr));
                            setState(State::Ready);
                        }
                    }
                    retrievalFinishedMs = received;
                    retrievalRetrying = result.status != FetchStatus::Success;
                    retrievalRetryAfterMs = result.retryAfterMs;
                    publishRetrievalEligibility(retrievalDelay());
                    if (retrievalRetrying)
                    {
                        recordRetrieval(RetrievalOutcome::Failed, durationUs);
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
            if (!durableGeneration && (_lookup == LocationStatus::AwaitingSave || _location.resolved))
                setState(State::Persisting);
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
#endif
}
