#include "HorizontalScroller.h"

void HorizontalScroller::activate(uint64_t nowMs, bool trackCompletion)
{
    _initialized = false;
    _activated = true;
    _startMs = nowMs;
    _trackCompletion = trackCompletion || _completionPolicy == CompletionPolicy::Temporary;
    _complete = false;
    _endpointPresented = false;
    _pingPongReturning = false;
    _presentationStatus = PresentationStatus::Unevaluated;
    beginPresentationFrame();
}

void HorizontalScroller::framePresented(uint64_t nowMs)
{
    _presentationStatus = _frameRequiresScrolling ? PresentationStatus::Scrolling
                                                  : PresentationStatus::Static;
    if (_completionPolicy == CompletionPolicy::Temporary && !_frameRequiresScrolling)
    {
        _complete = false;
        return;
    }
    if (!_trackCompletion || _complete)
        return;
    switch (_frame)
    {
        case Sample::Static:
            _complete = true;
            break;
        case Sample::Waiting:
            break;
        case Sample::Endpoint:
        case Sample::LoopOrigin:
        case Sample::Turnaround:
            if (!_endpointPresented)
            {
                _endpointPresented = true;
                _endpointMs = nowMs;
            }
            if (_frame == Sample::LoopOrigin)
            {
                _complete = nowMs - _endpointMs >= _config.scrollStartDelayMs;
                if (_complete)
                {
                    // The completed dwell is the start delay of the next traversal.
                    _startMs = nowMs - _config.scrollStartDelayMs;
                }
            }
            else if (_frame == Sample::Endpoint)
                _complete = nowMs - _endpointMs >= _config.scrollEndDelayMs;
            else if (nowMs - _endpointMs >= _config.scrollEndDelayMs)
            {
                // The return leg starts immediately after the endpoint dwell.
                _startMs = nowMs - _config.scrollStartDelayMs;
                _endpointPresented = false;
                _pingPongReturning = true;
            }
            break;
    }
}

ContentPosition HorizontalScroller::position(
    int32_t width, int16_t viewportWidth, uint64_t contentKey,
    const ContentPresentationConfig& config, uint64_t nowMs, bool classifyScrolling)
{
    const bool temporary = _completionPolicy == CompletionPolicy::Temporary;
    const int32_t extra = width - viewportWidth;
    const bool scrolling = classifyScrolling && viewportWidth > 0 && extra > 0 &&
        config.overflow == ContentOverflow::Scroll && config.scrollSpeed > 0;
    const bool layoutChanged = !_initialized || _width != width ||
        _viewportWidth != viewportWidth || !(_config == config);
    const bool startScrolling = temporary && scrolling &&
        (layoutChanged || (_presentationStatus != PresentationStatus::Scrolling && !_frameRequiresScrolling));
    if (layoutChanged || (!temporary && _contentKey != contentKey) || startScrolling)
    {
        _endpointPresented = false;
        if (!_activated || startScrolling)
            _startMs = nowMs;
        if (startScrolling)
        {
            _complete = false;
            _pingPongReturning = false;
        }
        _activated = false;
        _initialized = true;
        _contentKey = contentKey;
        _width = width;
        _viewportWidth = viewportWidth;
        _config = config;
    }

    if (scrolling)
        _frameRequiresScrolling = true;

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
        _frame = Sample::Waiting;

    const uint64_t elapsed = nowMs - _startMs;
    const uint16_t speed = config.scrollSpeed;
    const auto traversalMs = [speed](uint64_t pixels) {
        return (pixels * 1000 + speed - 1) / speed;
    };
    if (speed == 0 || elapsed < config.scrollStartDelayMs)
        return {0};

    const uint64_t travel = elapsed - config.scrollStartDelayMs;
    if (config.scrollMode == ScrollMode::Loop)
    {
        if (width > INT32_MAX - config.scrollGapPixels)
            return {0};
        const int32_t period = width + config.scrollGapPixels;
        if (period <= 0)
            return {0};

        const uint64_t loopTravelMs = traversalMs(period);
        if (_trackCompletion && !_complete && travel >= loopTravelMs)
        {
            // Present the origin even if this frame missed the wrap.
            _frame = config.scrollStartDelayMs > 0 ? Sample::LoopOrigin : Sample::Static;
            return {0, period};
        }

        uint64_t loopTravel = travel;
        if (config.scrollStartDelayMs > 0)
        {
            const uint64_t cycleMs = loopTravelMs + config.scrollStartDelayMs;
            const uint64_t phaseMs = elapsed % cycleMs;
            if (phaseMs < config.scrollStartDelayMs)
                return {0, period};

            loopTravel = phaseMs - config.scrollStartDelayMs;
        }
        // Reduce the whole-second term first to avoid overflowing on large timestamps.
        const uint64_t pixels = (loopTravel / 1000 % period) * speed + loopTravel % 1000 * speed / 1000;
        const auto offset = static_cast<int32_t>(pixels % period);
        return {-offset, period};
    }

    const uint64_t travelMs = traversalMs(extra);
    if (config.scrollMode == ScrollMode::Once)
    {
        if (travel < travelMs)
            return {-static_cast<int32_t>(travel * speed / 1000)};
        _frame = Sample::Endpoint;
        return {-extra};
    }

    if (temporary && scrolling)
    {
        if (_complete)
            return {0};
        if (travel < travelMs)
        {
            const auto pixels = static_cast<int32_t>(travel * speed / 1000);
            return {_pingPongReturning ? -extra + pixels : -pixels};
        }
        _frame = _pingPongReturning ? Sample::LoopOrigin : Sample::Turnaround;
        return {_pingPongReturning ? 0 : -extra};
    }

    const uint64_t cycle = static_cast<uint64_t>(config.scrollStartDelayMs) +
                           config.scrollEndDelayMs + 2 * travelMs;
    // The next cycle's starting dwell also closes the first presentation.
    // Keep the movement period unchanged so it appears only once.
    if (_trackCompletion && !_complete && elapsed >= cycle + config.scrollStartDelayMs)
        _frame = Sample::Static;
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
