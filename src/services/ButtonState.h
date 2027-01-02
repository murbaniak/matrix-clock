#pragma once

#include "ButtonStateData.h"

class ButtonState
{
public:
    void reset(bool pressed, uint64_t now)
    {
        _raw = _stable = pressed;
        _rawSince = now;
        _active = _held = false;
    }

    // If the queue missed Pressed, its consumer cannot own this gesture.
    void cancelGesture() { _active = false; }

    bool update(bool pressed, uint64_t now, bool autoRepeat, ButtonAction& action)
    {
        if (pressed != _raw)
        {
            _raw = pressed;
            _rawSince = now;
        }

        if (_raw != _stable)
        {
            if (now - _rawSince < 30)
                return false;

            _stable = _raw;
            if (_stable)
            {
                _active = true;
                _held = false;
                _nextHold = now + (autoRepeat ? 500 : 3000);
                action = ButtonAction::Pressed;
                return true;
            }

            const bool shortPress = _active && !_held;
            _active = false;
            if (shortPress)
                action = ButtonAction::ShortPress;
            return shortPress;
        }

        if (!_active || now - _nextHold >= (uint64_t{1} << 63) || (_held && !autoRepeat))
            return false;

        _held = true;
        _nextHold = now + 150;
        action = autoRepeat ? ButtonAction::Repeat : ButtonAction::LongPress;
        return true;
    }

private:
    bool _raw = false;
    bool _stable = false;
    bool _active = false;
    bool _held = false;
    uint64_t _rawSince = 0;
    uint64_t _nextHold = 0;
};
