#pragma once

#include "../config/BrightnessConfig.h"
#include "../services/AmbientLightMeasurement.h"

// Display-task state. The sensor supplies measurements and has no knowledge of brightness.
class AutomaticBrightness
{
public:
    enum class State { Waiting, Tracking, Hold, Fallback };

    void configure(const BrightnessConfig& config, uint32_t staleTimeoutMs);
    void setCorrection(uint8_t percent);
    void update(uint64_t now);
    void observe(const AmbientLightMeasurement& sample, uint64_t now);
    void acceptCurrentCandidate() { _force = true; }

    static float curvePercent(const BrightnessConfig& config, float lux);
    static uint8_t level(float percent);
    State state() const { return _state; }
    uint8_t target() const { return _target; }
    uint8_t candidate() const { return _candidate; }
    uint8_t correction() const { return _correction; }
    float filteredLux() const { return _filteredLux; }
    float basePercent() const { return _basePercent; }
    bool hasFilteredSample() const { return _hasFilter; }
    const AmbientLightMeasurement& latest() const { return _latest; }

private:
    BrightnessConfig _config;
    AmbientLightMeasurement _latest{};
    uint64_t _lastSampleMs = 0;
    uint32_t _staleTimeoutMs = 3000;
    float _filteredLux = 0;
    float _basePercent = 0;
    State _state = State::Waiting;
    uint8_t _correction = AutomaticCorrection::Default;
    uint8_t _target = 51;
    uint8_t _candidate = 51;
    bool _seen = false;
    bool _hasSample = false;
    bool _hasFilter = false;
    bool _sampleChanged = false;
    bool _force = true;
};
