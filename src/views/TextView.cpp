#include "TextView.h"
#include <cstring>
#include "../graphics/Graphics.h"
#include "../graphics/FrameBuffer.h"

void TextView::configure(
    const TextViewConfig& config, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == config.appearance.presentation) ||
        (!_fixedText && std::strcmp(_config.text, config.text) != 0))
        _scroller.activate(nowMs, true);
    _config = config;
}

void TextView::configureAppearance(const NormalViewAppearanceConfig& appearance, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == appearance.presentation))
        _scroller.activate(nowMs, true);
    _config.appearance = appearance;
}

const char* TextView::name() const
{
    return "Text";
}

void TextView::render(Graphics& graphics, uint64_t nowMs)
{
    drawContent(graphics, _fixedText ? _fixedText : _config.text, 1, nowMs);
}
