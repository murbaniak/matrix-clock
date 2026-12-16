#include "HumidityView.h"
#include "../graphics/Graphics.h"

#include <cstdio>

namespace
{
    constexpr uint8_t Droplet[] = {4, 14, 14, 27, 23, 31, 14};
    constexpr int16_t Margin = 1;
    constexpr int16_t DropletWidth = 5;
}

void HumidityView::configure(const WeatherViewConfig& config, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == config.appearance.presentation))
        _scroller.activate(nowMs, true);
    _config = config;
}

void HumidityView::render(Graphics& graphics, uint64_t nowMs)
{
    char text[12];
    if (std::isfinite(_percent))
        std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(std::round(_percent)));
    else
        std::snprintf(text, sizeof(text), "--%%");

    const auto color = foregroundColor();
    const ContentRun runs[] = {{nullptr, color, 0, true, Droplet}, {text, color}};
    const auto& presentation = _config.appearance.presentation;
    constexpr int16_t innerWidth = FrameBuffer::Width - 2 * Margin;
    if (graphics.getFont() && presentation.alignment == ContentAlignment::Center)
    {
        const auto textX = FrameBuffer::Width - Margin - graphics.measureText(text);
        if (textX >= Margin + DropletWidth + 1)
        {
            auto iconPresentation = presentation;
            iconPresentation.alignment = ContentAlignment::Left;
            graphics.drawContent(Margin, innerWidth, Margin, runs, 1, _scroller, iconPresentation, nowMs);
            graphics.drawText(static_cast<int16_t>(textX), Margin, text, color);
            return;
        }
        if (presentation.overflow == ContentOverflow::Clip)
        {
            graphics.drawContent(Margin, innerWidth, Margin, &runs[1], 1, _scroller, presentation, nowMs);
            return;
        }
    }

    const int16_t margin = graphics.measureContent(runs, 2) <= innerWidth ? Margin : 0;
    graphics.drawContent(margin, FrameBuffer::Width - 2 * margin, Margin, runs, 2,
                         _scroller, presentation, nowMs);
}
