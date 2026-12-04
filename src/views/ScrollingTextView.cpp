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

void ScrollingTextView::render(Graphics& graphics, uint64_t nowMs)
{
    drawContent(graphics, _config.text, 1, nowMs);
}
