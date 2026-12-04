#include "TemporaryOverlay.h"

#include <algorithm>
#include <cstring>

bool TemporaryOverlay::show(Graphics& graphics, const ContentRun* runs, size_t count,
                            const ViewAppearanceConfig& appearance, uint32_t durationMs,
                            uint64_t nowMs)
{
    if (count == 0 || count > MaxRuns)
        return false;
    for (size_t i = 0; i < count; ++i)
        if (runs[i].text && std::strlen(runs[i].text) >= MaxTextBytes)
            return false;

    for (size_t i = 0; i < count; ++i)
    {
        _runs[i] = runs[i];
        _runs[i].color = runs[i].color.scaled(appearance.foregroundBrightness);
        if (runs[i].text)
        {
            std::strcpy(_text[i], runs[i].text);
            _runs[i].text = _text[i];
        }
    }

    if (!_active)
    {
        _active = true;
        _startedAt = nowMs;
        _scroller.activate(nowMs);
    }
    _count = count;
    _appearance = appearance;
    _firstRenderPending = true;
    _durationMs = durationMs;
    _endpointMs = 0;
    _endpointRendered = false;

    const int32_t overflow = graphics.measureContent(_runs, _count) - FrameBuffer::Width;
    const auto& presentation = _appearance.presentation;
    if (overflow > 0 && presentation.overflow == ContentOverflow::Scroll && presentation.scrollSpeed)
    {
        const uint64_t travelMs = (static_cast<uint64_t>(overflow) * 1000 +
                                   presentation.scrollSpeed - 1) / presentation.scrollSpeed;
        _endpointMs = static_cast<uint64_t>(presentation.scrollStartDelayMs) + travelMs;
        _durationMs = std::max(_durationMs, _endpointMs + presentation.scrollEndDelayMs);
    }
    return true;
}

uint64_t TemporaryOverlay::dismiss(uint64_t nowMs)
{
    if (!_active)
        return 0;

    _active = false;
    return nowMs - _startedAt;
}

void TemporaryOverlay::render(Graphics& graphics, uint64_t nowMs)
{
    if (_firstRenderPending)
    {
        _firstRenderPending = false;
        _updatedAt = nowMs;
    }

    _endpointRendered = nowMs - _updatedAt >= _endpointMs;
    graphics.clear(_appearance.backgroundColor.scaled(_appearance.backgroundBrightness));
    graphics.drawContent(0, FrameBuffer::Width,
                         (FrameBuffer::Height - graphics.getFontHeight()) / 2,
                         _runs, _count, _scroller, _appearance.presentation, nowMs);
}
