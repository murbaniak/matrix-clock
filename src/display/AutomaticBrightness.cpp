#include "AutomaticBrightness.h"

#include <algorithm>
#include <cmath>

void AutomaticBrightness::configure(const BrightnessConfig& config, uint32_t staleTimeoutMs)
{
    _config = config;
    _staleTimeoutMs = staleTimeoutMs;
    _force = true;
}

void AutomaticBrightness::setCorrection(uint8_t percent)
{
    if (_correction != percent)
    {
        _correction = percent;
        _force = true;
    }
}

float AutomaticBrightness::curvePercent(const BrightnessConfig& config, float lux)
{
    const auto* points = config.curve;
    if (lux <= points[0].lux)
        return points[0].brightnessPercent;

    for (uint8_t i = 1; i < config.curvePointCount; ++i)
    {
        const auto& high = points[i];
        if (lux <= high.lux)
        {
            const auto& low = points[i - 1];
            // Difference of log1p values, expressed as a ratio to retain
            // precision for adjacent floating-point calibration points.
            const float t = std::log1p((lux - low.lux) / (1.0f + low.lux)) /
                            std::log1p((high.lux - low.lux) / (1.0f + low.lux));
            return low.brightnessPercent + t * (high.brightnessPercent - low.brightnessPercent);
        }
    }
    return points[config.curvePointCount - 1].brightnessPercent;
}

uint8_t AutomaticBrightness::level(float percent)
{
    return static_cast<uint8_t>(std::lround(percent * (255.0f / 100.0f)));
}

void AutomaticBrightness::observe(const AmbientLightMeasurement& sample, uint64_t now)
{
    const bool valid = sample.valid && std::isfinite(sample.lux) && sample.lux >= 0;
    const uint64_t elapsed = sample.monotonicMs - _lastSampleMs;
    if (sample.available && valid && _hasSample && (elapsed == 0 || elapsed > UINT64_MAX / 2))
        return;

    _seen = true;
    _latest = sample;
    _latest.valid = valid;
    if (!sample.available)
        _hasFilter = false;
    if (!sample.available || !_latest.valid || now - sample.monotonicMs >= _staleTimeoutMs)
        return;

    if (!_hasFilter || elapsed >= _staleTimeoutMs)
    {
        _filteredLux = sample.lux;
        _force = true;
    }
    else
    {
        const auto timeConstant = sample.lux > _filteredLux ? _config.filter.riseTimeConstantMs
                                                            : _config.filter.fallTimeConstantMs;
        const float alpha = -std::expm1(-static_cast<float>(elapsed) / timeConstant);
        _filteredLux += alpha * (sample.lux - _filteredLux);
    }
    _lastSampleMs = sample.monotonicMs;
    _hasSample = true;
    _hasFilter = true;
    _sampleChanged = true;
}

void AutomaticBrightness::update(uint64_t now)
{
    if (_hasFilter && now - _lastSampleMs >= _staleTimeoutMs)
        _hasFilter = false;

    const auto state = !_seen ? State::Waiting : !_hasFilter ? State::Fallback :
                       _latest.valid ? State::Tracking : State::Hold;
    if (state == _state && !_sampleChanged && !_force)
        return;

    const bool fallback = state == State::Waiting || state == State::Fallback;
    const bool wasFallback = _state == State::Waiting || _state == State::Fallback;
    const bool recovered = _state == State::Hold && state == State::Tracking;
    _state = state;
    _basePercent = fallback ? 0.0f : curvePercent(_config, _filteredLux);
    const float corrected = fallback ? _config.fallbackBrightnessPercent
                                    : _basePercent * _correction / 100.0f;
    _candidate = level(std::clamp(corrected, static_cast<float>(_config.minBrightnessPercent),
                                            static_cast<float>(_config.maxBrightnessPercent)));
    const float threshold = std::max(static_cast<float>(_config.hysteresis.absoluteLevels),
                                     _target * _config.hysteresis.relativePercent / 100.0f);
    const bool endpoint = _candidate == level(_config.minBrightnessPercent) ||
                          _candidate == level(_config.maxBrightnessPercent);
    if (_force || recovered || fallback != wasFallback || (state != State::Hold &&
        (endpoint || std::abs(static_cast<int>(_candidate) - _target) >= threshold)))
        _target = _candidate;

    _force = false;
    _sampleChanged = false;
}
