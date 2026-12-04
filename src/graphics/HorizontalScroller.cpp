#include "HorizontalScroller.h"

void HorizontalScroller::activate(uint64_t nowMs)
{
    _initialized = false;
    _activated = true;
    _startMs = nowMs;
}

ContentPosition HorizontalScroller::position(
    int32_t width, int16_t viewportWidth, uint64_t contentKey,
    const ContentPresentationConfig& config, uint64_t nowMs)
{
    if (!_initialized || _contentKey != contentKey || _width != width ||
        _viewportWidth != viewportWidth || !(_config == config))
    {
        if (!_activated)
            _startMs = nowMs;
        _activated = false;
        _initialized = true;
        _contentKey = contentKey;
        _width = width;
        _viewportWidth = viewportWidth;
        _config = config;
    }

    const int32_t extra = width - viewportWidth;
    if (extra <= 0 || config.overflow == ContentOverflow::Clip)
    {
        switch (config.alignment)
        {
            case ContentAlignment::Left: return {0};
            case ContentAlignment::Right: return {-extra};
            case ContentAlignment::Center: return {-extra / 2};
        }
    }

    const uint64_t elapsed = nowMs - _startMs;
    const uint16_t speed = config.scrollSpeed;
    if (speed == 0 || elapsed < config.scrollStartDelayMs)
        return {0};

    const uint64_t travel = elapsed - config.scrollStartDelayMs;
    if (config.scrollMode == ScrollMode::Loop)
    {
        const int32_t period = width + config.scrollGapPixels;
        if (period <= 0)
            return {0};

        // Reduce the whole-second term first to avoid overflowing on large timestamps.
        const uint64_t pixels = (travel / 1000 % period) * speed + travel % 1000 * speed / 1000;
        return {-static_cast<int32_t>(pixels % period), period};
    }

    const uint64_t distance = extra > 0 ? extra : 0;
    const uint64_t travelMs = (distance * 1000 + speed - 1) / speed;
    if (config.scrollMode == ScrollMode::Once)
        return {travel >= travelMs ? -extra : -static_cast<int32_t>(travel * speed / 1000)};

    const uint64_t cycle = static_cast<uint64_t>(config.scrollStartDelayMs) +
                           config.scrollEndDelayMs + 2 * travelMs;
    uint64_t phase = elapsed % cycle;
    if (phase < config.scrollStartDelayMs)
        return {0};
    phase -= config.scrollStartDelayMs;
    if (phase < travelMs)
        return {-static_cast<int32_t>(phase * speed / 1000)};
    phase -= travelMs;
    if (phase < config.scrollEndDelayMs)
        return {-extra};
    return {-extra + static_cast<int32_t>((phase - config.scrollEndDelayMs) * speed / 1000)};
}
