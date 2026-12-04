#include "ScrollingTextView.h"
#include "../graphics/Graphics.h"
#include "../graphics/FrameBuffer.h"

void ScrollingTextView::configure(
    const ScrollingTextViewConfig& config)
{
    _config = config;
}

const char* ScrollingTextView::name() const
{
    return "Scrolling text";
}

void ScrollingTextView::onEnter(uint64_t nowMs)
{
    _startMs = nowMs;
}

void ScrollingTextView::render(
    Graphics& graphics,
    uint64_t nowMs)
{
    const int32_t textWidth =
        graphics.measureText(_config.text);

    if (textWidth <= 0)
    {
        return;
    }

    const int32_t distance =
        FrameBuffer::Width + textWidth;

    const uint64_t elapsedMs =
        nowMs - _startMs;

    const uint64_t travelled =
        elapsedMs * _config.pixelsPerSecond / 1000ULL;

    const int32_t x =
        FrameBuffer::Width -
        static_cast<int32_t>(travelled % distance);

    graphics.drawText(
        x,
        1,
        _config.text,
        foregroundColor()
    );
}