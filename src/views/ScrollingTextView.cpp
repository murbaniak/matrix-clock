#include "ScrollingTextView.h"
#include <cstring>
#include "../graphics/Graphics.h"
#include "../graphics/FrameBuffer.h"

void ScrollingTextView::configure(
    const ScrollingTextViewConfig& config, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == config.appearance.presentation) ||
        std::strcmp(_config.text, config.text) != 0)
        _scroller.activate(nowMs, true);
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
