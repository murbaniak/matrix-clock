#pragma once

#include <cmath>
#include "../config/TemperatureSensorConfig.h"
#include "IndoorTemperatureData.h"

class IndoorTemperatureMonitor
{
public:
    enum class Change { None, Started, Disabled, Sample, Invalid, Stale, Unavailable };

    template<typename Provider>
    Change update(const TemperatureSensorConfig& config, uint64_t now, Provider& provider)
    {
        if (!config.enabled)
        {
            if (_phase == Phase::Disabled)
                return Change::None;
            _phase = Phase::Disabled;
            _measurement = {};
            return Change::Disabled;
        }
        if (_phase == Phase::Disabled ||
            (_phase == Phase::Retry && now - _lastAction >= config.retryIntervalMs))
        {
            provider.begin();
            _phase = Phase::Converting;
            _lastAction = now;
            _failures = 0;
            return Change::Started;
        }
        if (_phase == Phase::Retry)
            return Change::None;

        if (_measurement.valid && now - _measurement.monotonicMs >= config.staleTimeoutMs)
        {
            _measurement.valid = false;
            _measurement.stale = true;
            return Change::Stale;
        }
        const auto interval = _phase == Phase::Converting ? TemperatureSensorConfig::ConversionTimeMs
                                                          : config.sampleIntervalMs;
        if (now - _lastAction < interval)
            return Change::None;

        const float celsius = provider.read();
        _lastAction = now;
        _phase = Phase::Sampling;
        if (std::isfinite(celsius) && celsius >= 0 && celsius <= 1023.75f)
        {
            _measurement = {now, celsius, true, true};
            _failures = 0;
            return Change::Sample;
        }
        _measurement.valid = false;
        if (++_failures >= config.failureThreshold)
        {
            _measurement.available = false;
            _phase = Phase::Retry;
            return Change::Unavailable;
        }
        return _failures == 1 ? Change::Invalid : Change::None;
    }

    void reset() { *this = {}; }

    const IndoorTemperatureData& measurement() const { return _measurement; }

private:
    enum class Phase { Disabled, Converting, Sampling, Retry };
    Phase _phase = Phase::Disabled;
    IndoorTemperatureData _measurement;
    uint64_t _lastAction = 0;
    uint8_t _failures = 0;
};
