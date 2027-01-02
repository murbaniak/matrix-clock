#pragma once

#include "../config/PresenceConfig.h"
#include "PresenceData.h"

class PresenceMonitor
{
public:
    explicit PresenceMonitor(uint32_t generation = 0) : _generation(generation) {}

    static constexpr uint32_t ReportWindowMs = 500;

    bool configure(const PresenceConfig& config, uint64_t now, bool resetRequested = false)
    {
        const bool reset = resetRequested || !_configured || _config.enabled != config.enabled;
        _config = config;
        if (reset)
        {
            _configured = true;
            _started = false;
            _retrying = false;
            _failures = 0;
            _lastWindow = now;
            _sample = {};
            _sample.transitionGeneration = _generation;
            _hasObservation = false;
        }
        return reset;
    }

    bool readyToStart(uint64_t now) const
    {
        return _config.enabled && !_started &&
               (!_retrying || now - _lastWindow >= _config.retryIntervalMs);
    }

    void started(uint64_t now)
    {
        _started = true;
        _hasObservation = false;
        _lastWindow = now;
        _failures = 0;
    }

    bool tick(uint64_t now)
    {
        if (!_started)
            return false;

        const bool wasValid = _sample.valid;
        const bool wasAvailable = _sample.available;
        if (now - _lastWindow >= ReportWindowMs)
        {
            _lastWindow = now;
            _sample.valid = false;
            if (++_failures >= _config.failureThreshold)
            {
                _sample.available = false;
                _hasObservation = false;
                _started = false;
                _retrying = true;
            }
        }
        if (_hasObservation && now - _sample.monotonicMs >= _config.staleTimeoutMs)
        {
            _sample.valid = false;
            _hasObservation = false;
        }
        return wasValid != _sample.valid || wasAvailable != _sample.available;
    }

    bool observe(uint8_t targets, uint64_t now)
    {
        if (!_started || targets > 3)
            return false;
        _lastWindow = now;
        _failures = 0;
        const bool present = targets != 0;
        const bool newInterval = !_hasObservation || present != _sample.present() ||
                                 now - _sample.monotonicMs >= _config.staleTimeoutMs;
        if (newInterval)
            ++_generation;
        const uint64_t absenceStarted = present ? 0 : newInterval ? now : _sample.absenceStartedMs;
        _sample = {now, (targets & 1) != 0, (targets & 2) != 0, true, true, _generation, absenceStarted};
        _hasObservation = true;
        return true;
    }

    bool running() const { return _started; }
    const PresenceData& measurement() const { return _sample; }

private:
    PresenceConfig _config;
    PresenceData _sample;
    uint64_t _lastWindow = 0;
    uint32_t _generation;
    bool _hasObservation = false;
    uint8_t _failures = 0;
    bool _configured = false;
    bool _started = false;
    bool _retrying = false;
};
