
#include "BrightnessController.h"

BrightnessController::BrightnessController(
    uint8_t initialBrightness
)
    : _current(initialBrightness),
      _target(initialBrightness),
      _start(initialBrightness),
      _startMs(0),
      _durationMs(0),
      _transitioning(false)
{
}

void BrightnessController::setImmediate(
    uint8_t brightness
)
{
    _current = brightness;
    _target = brightness;
    _start = brightness;

    _transitioning = false;
}

void BrightnessController::setTarget(
    uint8_t brightness,
    uint64_t nowMs,
    uint32_t durationMs
)
{
    // Repeated requests for the same target
    // must not restart an active transition.
    if (brightness == _target)
    {
        return;
    }

    // Resolve the current transition before
    // starting a new one.
    update(nowMs);

    if (durationMs == 0 ||
        brightness == _current)
    {
        setImmediate(brightness);
        return;
    }

    _start = _current;
    _target = brightness;

    _startMs = nowMs;
    _durationMs = durationMs;

    _transitioning = true;
}

bool BrightnessController::update(
    uint64_t nowMs
)
{
    if (!_transitioning)
    {
        return false;
    }

    const uint8_t previous = _current;

    const uint64_t elapsedMs =
        nowMs - _startMs;

    if (elapsedMs >= _durationMs)
    {
        _current = _target;
        _transitioning = false;
    }
    else
    {
        const int32_t delta =
            static_cast<int32_t>(_target) -
            static_cast<int32_t>(_start);

        const int64_t offset =
            static_cast<int64_t>(delta) *
            static_cast<int64_t>(elapsedMs) /
            _durationMs;

        _current = static_cast<uint8_t>(
            static_cast<int64_t>(_start) +
            offset
        );
    }

    return previous != _current;
}

uint8_t BrightnessController::getCurrent() const
{
    return _current;
}

uint8_t BrightnessController::getTarget() const
{
    return _target;
}

bool BrightnessController::isTransitioning() const
{
    return _transitioning;
}
