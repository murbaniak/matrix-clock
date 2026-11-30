
#include "ScrollingTextView.h"

#include "../graphics/FrameBuffer.h"

ScrollingTextView::ScrollingTextView(
    const char* text,
    const MatrixColor& color,
    uint16_t pixelsPerSecond
)
    : _text(text),
      _color(color),
      _pixelsPerSecond(pixelsPerSecond),
      _startMs(0)
{
}

const char* ScrollingTextView::name() const
{
    return "Scrolling text";
}

void ScrollingTextView::onEnter(
    uint64_t nowMs
)
{
    _startMs = nowMs;
}

void ScrollingTextView::render(
    Graphics& graphics,
    uint64_t nowMs
)
{
    const int32_t textWidth =
        graphics.measureText(_text);

    if (textWidth <= 0)
    {
        return;
    }

    const uint64_t elapsedMs =
        nowMs - _startMs;

    const uint32_t distance =
        FrameBuffer::Width + textWidth;

    const uint64_t travelled =
        elapsedMs * _pixelsPerSecond / 1000ULL;

    const int32_t x =
        FrameBuffer::Width -
        static_cast<int32_t>(
            travelled % distance
        );

    if (x < -32768 || x > 32767)
    {
        return;
    }

    graphics.drawText(
        static_cast<int16_t>(x),
        1,
        _text,
        _color
    );
}
