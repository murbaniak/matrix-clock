#include "TextView.h"
#include <cstring>
#include "../graphics/Graphics.h"
#include "../graphics/FrameBuffer.h"

TextView::TextView() : TextView(TextAccess::ReadWrite)
{
}

TextView::TextView(TextAccess access) : _textAccess(access)
{
}

void TextView::configure(
    const TextViewConfig& config, uint64_t nowMs)
{
    applyConfiguration(_textAccess == TextAccess::ReadWrite ? config.text : _config.text,
                       config.appearance, config.mode, config.duration, nowMs);
}

void TextView::applyConfiguration(const char (&text)[ConfigurationLimits::MaxTextLength + 1],
                                  const NormalViewAppearanceConfig& appearance, ViewMode mode,
                                  const ViewDurationConfig& duration, uint64_t nowMs)
{
    const bool textChanged = std::strcmp(_config.text, text) != 0;
    if (textChanged || !(_config.appearance.presentation == appearance.presentation))
        _scroller.activate(nowMs, true);
    if (textChanged)
        std::memcpy(_config.text, text, sizeof(_config.text));
    _config.appearance = appearance;
    _config.mode = mode;
    _config.duration = duration;
}

const char* TextView::name() const
{
    return "Text";
}

void TextView::render(Graphics& graphics, uint64_t nowMs)
{
    drawContent(graphics, _config.text, 1, nowMs);
}
