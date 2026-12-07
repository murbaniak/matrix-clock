#pragma once

#include <freertos/FreeRTOS.h>
#include "BrightnessSaveState.h"

class BrightnessChanges
{
public:
    bool change(bool manual, uint8_t value, uint64_t nowMs)
    {
        portENTER_CRITICAL(&_lock);
        const bool accepted = !_frozen;
        if (accepted)
            _state.change(manual, value, nowMs);
        portEXIT_CRITICAL(&_lock);
        return accepted;
    }

    BrightnessChange freeze()
    {
        portENTER_CRITICAL(&_lock);
        _frozen = true;
        const auto pending = _state.pending();
        portEXIT_CRITICAL(&_lock);
        return pending;
    }

    void resume()
    {
        portENTER_CRITICAL(&_lock);
        _frozen = false;
        portEXIT_CRITICAL(&_lock);
    }

    void discard()
    {
        portENTER_CRITICAL(&_lock);
        _state.discard();
        portEXIT_CRITICAL(&_lock);
    }

    void discardManual()
    {
        portENTER_CRITICAL(&_lock);
        _state.discardManual();
        portEXIT_CRITICAL(&_lock);
    }

    BrightnessChange ready(uint64_t nowMs)
    {
        portENTER_CRITICAL(&_lock);
        const auto pending = _frozen ? BrightnessChange{} : _state.ready(nowMs);
        portEXIT_CRITICAL(&_lock);
        return pending;
    }

    void finish(uint64_t generation, bool saved, uint64_t nowMs)
    {
        portENTER_CRITICAL(&_lock);
        _state.finish(generation, saved, nowMs);
        portEXIT_CRITICAL(&_lock);
    }

private:
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    BrightnessSaveState _state;
    bool _frozen = false;
};
