#pragma once

#include <cstdint>
#include "DeferredSave.h"

// A value of zero in either field means that field has no pending change.
struct BrightnessChange
{
    uint8_t manualPercent = 0;
    uint8_t automaticCorrectionPercent = 0;
    uint64_t generation = 0;
};

class BrightnessSaveState
{
public:
    void change(bool manual, uint8_t value, uint64_t nowMs)
    {
        (manual ? _pending.manualPercent : _pending.automaticCorrectionPercent) = value;
        ++_pending.generation;
        _waitSince = nowMs;
    }

    BrightnessChange pending() const { return _pending; }
    void discard()
    {
        ++_pending.generation;
        _pending.manualPercent = 0;
        _pending.automaticCorrectionPercent = 0;
    }

    void discardManual()
    {
        if (_pending.manualPercent)
        {
            ++_pending.generation;
            _pending.manualPercent = 0;
        }
    }

    BrightnessChange ready(uint64_t nowMs) const
    {
        const uint64_t elapsed = nowMs - _waitSince;
        // A display update can publish after the loop sampled nowMs.
        return elapsed >= ConfigurationSaveDelayMs && elapsed < (uint64_t{1} << 63) ? _pending : BrightnessChange{};
    }

    void finish(uint64_t generation, bool saved, uint64_t nowMs)
    {
        if (_pending.generation != generation)
            return;
        if (saved)
        {
            _pending.manualPercent = 0;
            _pending.automaticCorrectionPercent = 0;
        }
        else
            _waitSince = nowMs;
    }

private:
    BrightnessChange _pending;
    uint64_t _waitSince = 0;
};
