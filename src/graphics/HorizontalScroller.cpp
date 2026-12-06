#include "HorizontalScroller.h"

#include <algorithm>

void LoopCoverage::reset(int32_t width)
{
    _columns.fill(0);
    _remaining = static_cast<uint16_t>(width);
}

void LoopCoverage::cover(int32_t begin, int32_t end, int32_t width)
{
    const auto limit = std::min(end, width);
    for (auto column = std::max<int32_t>(begin, 0); column < limit; ++column)
    {
        auto& byte = _columns[column / 8];
        const auto mask = static_cast<uint8_t>(1U << (column % 8));
        if (!(byte & mask))
        {
            byte |= mask;
            --_remaining;
        }
    }
}

void HorizontalScroller::activate(uint64_t nowMs, bool trackCompletion)
{
    _initialized = false;
    _activated = true;
    _startMs = nowMs;
    _trackCompletion = trackCompletion;
    _complete = false;
    _endpointPresented = false;
    _resetLoopCoverage = true;
    _frame = {};
}

void HorizontalScroller::setVisibleColumns(int32_t left, int32_t right)
{
    _frame.left = left;
    _frame.right = right;
}

void HorizontalScroller::framePresented(uint64_t nowMs, LoopCoverage* coverage)
{
    if (!_trackCompletion || _complete)
        return;
    switch (_frame.sample)
    {
        case Sample::Static:
            _complete = true;
            break;
        case Sample::Waiting:
            break;
        case Sample::Endpoint:
            if (!_endpointPresented)
            {
                _endpointPresented = true;
                _endpointMs = nowMs;
            }
            _complete = nowMs - _endpointMs >= _config.scrollEndDelayMs;
            break;
        case Sample::Loop:
        {
            if (!coverage || _width <= 0 || _width > LoopCoverage::MaxColumns ||
                _frame.left >= _frame.right)
                break;
            if (_resetLoopCoverage)
            {
                coverage->reset(_width);
                _resetLoopCoverage = false;
            }
            const auto first = _frame.offset + _frame.left;
            const auto last = _frame.offset + _frame.right;
            coverage->cover(first, last, _width);
            if (_frame.repeatDistance)
                coverage->cover(first - _frame.repeatDistance, last - _frame.repeatDistance, _width);
            _complete = coverage->_remaining == 0;
            break;
        }
    }
}

ContentPosition HorizontalScroller::position(
    int32_t width, int16_t viewportWidth, uint64_t contentKey,
    const ContentPresentationConfig& config, uint64_t nowMs)
{
    if (!_initialized || _contentKey != contentKey || _width != width ||
        _viewportWidth != viewportWidth || !(_config == config))
    {
        _endpointPresented = false;
        _resetLoopCoverage = true;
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

    if (_trackCompletion && !_complete)
        _frame.sample = Sample::Waiting;

    const uint64_t elapsed = nowMs - _startMs;
    const uint16_t speed = config.scrollSpeed;
    if (speed == 0 || elapsed < config.scrollStartDelayMs)
    {
        if (_trackCompletion && !_complete && config.scrollMode == ScrollMode::Loop)
            _frame = {Sample::Loop, 0, 0, viewportWidth};
        return {0};
    }

    const uint64_t travel = elapsed - config.scrollStartDelayMs;
    if (config.scrollMode == ScrollMode::Loop)
    {
        if (width > INT32_MAX - config.scrollGapPixels)
            return {0};
        const int32_t period = width + config.scrollGapPixels;
        if (period <= 0)
            return {0};

        // Reduce the whole-second term first to avoid overflowing on large timestamps.
        const uint64_t pixels = (travel / 1000 % period) * speed + travel % 1000 * speed / 1000;
        const auto offset = static_cast<int32_t>(pixels % period);
        if (_trackCompletion && !_complete)
            _frame = {Sample::Loop, offset, 0, viewportWidth, period};
        return {-offset, period};
    }

    const uint64_t distance = extra > 0 ? extra : 0;
    const uint64_t travelMs = (distance * 1000 + speed - 1) / speed;
    // Ensure a delayed frame also presents the endpoint, even if a bounce
    // would already have advanced into its return phase.
    if (_trackCompletion && !_complete && travel >= travelMs)
    {
        _frame.sample = Sample::Endpoint;
        return {-extra};
    }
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
