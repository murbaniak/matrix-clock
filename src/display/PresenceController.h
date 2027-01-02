#pragma once

#include "../config/PresenceConfig.h"
#include "../services/PresenceData.h"

class PresenceController
{
public:
    enum class State : uint8_t { Active, Dimmed, Off };
    enum class Reason : uint8_t { Initialising, Disabled, Unavailable, Stale, Present, Absent };

    void configure(const PresenceConfig& config)
    {
        if (config.enabled != _config.enabled)
        {
            _received = false;
            _known = false;
            _available = false;
            _hasLocalRenewal = false;
            _hasAbsenceInterval = false;
        }
        _config = config;
    }

    void observe(const PresenceData& sample, uint64_t now)
    {
        if (!_config.enabled)
            return;
        if (sample.available && !sample.valid && _known &&
            sample.monotonicMs - _lastValidMs > UINT64_MAX / 2)
            return;
        _received = true;
        _available = sample.available;
        if (!_available)
        {
            _known = false;
            return;
        }
        if (!sample.valid || now - sample.monotonicMs >= _config.staleTimeoutMs)
            return;

        const bool present = sample.present();
        if (!present)
        {
            const bool newInterval = !_hasAbsenceInterval ||
                sample.transitionGeneration != _transitionGeneration ||
                sample.absenceStartedMs != _sensorAbsenceStartedMs;
            if (newInterval)
            {
                _absentSinceMs = sample.absenceStartedMs;
                if (_hasLocalRenewal && now - _localRenewalMs < now - _absentSinceMs)
                    _absentSinceMs = _localRenewalMs;
            }
            _sensorAbsenceStartedMs = sample.absenceStartedMs;
        }
        _hasAbsenceInterval = !present;
        _transitionGeneration = sample.transitionGeneration;
        _lastValidMs = sample.monotonicMs;
        _present = present;
        _known = true;
    }

    void update(uint64_t now)
    {
        _state = State::Active;
        if (!_config.enabled)
            _reason = Reason::Disabled;
        else if (!_received)
            _reason = Reason::Initialising;
        else if (!_available)
            _reason = Reason::Unavailable;
        else if (!_known || now - _lastValidMs >= _config.staleTimeoutMs)
        {
            _known = false;
            _reason = Reason::Stale;
        }
        else
        {
            _reason = _present ? Reason::Present : Reason::Absent;
            if (!_present && now - _absentSinceMs >= _config.inactivityTimeoutMs)
                _state = _config.inactiveMode == PresenceInactiveMode::Off ? State::Off : State::Dimmed;
        }
    }

    State state() const { return _state; }
    Reason reason() const { return _reason; }
    State outputState() const { return _interactionOverride ? State::Active : _state; }

    bool noteActivity(uint64_t now)
    {
        update(now);
        const bool wasOff = outputState() == State::Off;
        _hasLocalRenewal = _config.enabled;
        _localRenewalMs = now;
        if (_known && !_present && now - _lastValidMs < _config.staleTimeoutMs)
            _absentSinceMs = now;
        update(now);
        return wasOff;
    }

    void setInteractionOverride(bool active, uint64_t now)
    {
        const bool ended = _interactionOverride && !active;
        _interactionOverride = active;
        if (ended)
            noteActivity(now);
    }
    uint8_t restrictBrightness(uint8_t normal, State output) const
    {
        if (output == State::Off)
            return 0;
        if (output == State::Dimmed)
        {
            const int dimmed = (normal * _config.dimBrightnessPercent + 50) / 100;
            return static_cast<uint8_t>(dimmed > 0 ? dimmed : 1);
        }
        return normal;
    }

private:
    PresenceConfig _config;
    uint64_t _lastValidMs = 0;
    uint64_t _absentSinceMs = 0;
    uint64_t _sensorAbsenceStartedMs = 0;
    uint64_t _localRenewalMs = 0;
    uint32_t _transitionGeneration = 0;
    bool _hasLocalRenewal = false;
    bool _hasAbsenceInterval = false;
    State _state = State::Active;
    Reason _reason = Reason::Initialising;
    bool _received = false;
    bool _available = false;
    bool _known = false;
    bool _present = false;
    bool _interactionOverride = false;
};
