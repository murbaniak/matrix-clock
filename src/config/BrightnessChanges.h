#pragma once

#include <freertos/FreeRTOS.h>
#include "BrightnessSaveState.h"

class BrightnessChanges
{
public:
    void change(bool manual, uint8_t value, uint64_t nowMs)
    {
        portENTER_CRITICAL(&_lock);
        _state.change(manual, value, nowMs);
        portEXIT_CRITICAL(&_lock);
    }

    BrightnessChange ready(uint64_t nowMs)
    {
        portENTER_CRITICAL(&_lock);
        const auto pending = _state.ready(nowMs);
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
};
