#pragma once

#include <cmath>
#include "../config/AmbientLightConfig.h"
#include "AmbientLightData.h"

class AmbientLightMonitor
{
public:
    enum class Change : uint8_t
    {
        None, Disabled, Enabled, Initialized, InitFailed, Sample, Invalid, Unavailable, Stale
    };

    Change configure(const AmbientLightConfig& config, uint64_t now, bool reset = false)
    {
        const bool restart = reset || !_configured || _config.enabled != config.enabled;
        _config = config;
        _configured = true;
        if (!restart)
            return Change::None;

        _measurement = {};
        _failures = 0;
        _phase = config.enabled ? Phase::Initialize : Phase::Disabled;
        _lastActionMs = now;
        return config.enabled ? Change::Enabled : Change::Disabled;
    }

    // The provider operations are bounded and run only on the sensor task.
    template<typename Provider>
    Change update(uint64_t now, Provider& provider)
    {
        if (_phase == Phase::Disabled)
            return Change::None;
        if (_phase == Phase::Initialize || _phase == Phase::Retry)
        {
            if (_phase == Phase::Retry && now - _lastActionMs < _config.retryIntervalMs)
                return Change::None;
            _lastActionMs = now;
            if (provider.begin())
            {
                _phase = Phase::Warming;
                _failures = 0;
                return Change::Initialized;
            }
            _phase = Phase::Retry;
            return Change::InitFailed;
        }

        if (_measurement.valid && now - _measurement.monotonicMs >= _config.staleTimeoutMs)
        {
            _measurement.valid = false;
            _measurement.stale = true;
            return Change::Stale;
        }

        const auto interval = _phase == Phase::Warming ? AmbientLightConfig::ConversionTimeMs
                                                       : _config.sampleIntervalMs;
        if (now - _lastActionMs < interval || !provider.ready())
            return Change::None;

        _phase = Phase::Sampling;
        _lastActionMs = now;
        const float lux = provider.read();
        if (std::isfinite(lux) && lux >= 0)
        {
            _failures = 0;
            _measurement = {now, lux, true, true};
            return Change::Sample;
        }

        const bool wasValid = _measurement.valid;
        _measurement.valid = false;
        if (++_failures >= _config.failureThreshold)
        {
            _measurement.available = false;
            _phase = Phase::Retry;
            return Change::Unavailable;
        }
        return wasValid ? Change::Invalid : Change::None;
    }

    const AmbientLightData& measurement() const { return _measurement; }
    uint8_t consecutiveFailures() const { return _failures; }

private:
    enum class Phase : uint8_t { Disabled, Initialize, Retry, Warming, Sampling };
    AmbientLightConfig _config;
    AmbientLightData _measurement;
    uint64_t _lastActionMs = 0;
    Phase _phase = Phase::Disabled;
    uint8_t _failures = 0;
    bool _configured = false;
};
