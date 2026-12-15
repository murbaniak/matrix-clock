#include "TemperatureView.h"
#include "../graphics/Graphics.h"
#include "../app/AppEvents.h"
#include "TemperatureText.h"

#include <cmath>
#include <cstdio>

TemperatureView::TemperatureView(uint32_t icon, const MatrixColor& color)
    : _icon(icon)
{
    _config.appearance.foregroundColor = color;
}

void TemperatureView::configure(
    const TemperatureViewConfig& config, TemperatureUnit unit, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == config.appearance.presentation) ||
        _config.showIcon != config.showIcon || _unit != unit)
        _scroller.activate(nowMs, true);
    _config = config;
    _unit = unit;
}

void TemperatureView::onEvent(const Event& event)
{
    SettingsResult result;
    if (event.id() == AppEvents::SettingsUpdated && event.getPayload(result))
        _unit = result.values.temperatureUnit;
}

void TemperatureView::setTemperature(float celsius)
{
    _temperatureCelsius = celsius;
    _available = std::isfinite(celsius);
}

void TemperatureView::setUnavailable()
{
    _available = false;
}

void TemperatureView::render(
    Graphics& graphics,
    uint64_t nowMs)
{
    char text[16];

    if (!_available)
        std::snprintf(text, sizeof(text), "--\xC2\xB0");
    else
        std::snprintf(text, sizeof(text), "%d\xC2\xB0",
                      static_cast<int>(std::round(temperatureInUnit(_temperatureCelsius, _unit))));

    const MatrixColor color = _available && _config.foreground.temperatureDependent && !usesGlobalForeground()
        ? _config.foreground.colorAt(_temperatureCelsius).scaled(_config.appearance.foregroundBrightness)
        : foregroundColor();
    constexpr int16_t Margin = 1;
    const Font* font = graphics.getFont();
    const auto& presentation = _config.appearance.presentation;
    // Keep the established split icon and value layout for centered, clipped temperatures.
    if (_config.showIcon && font && presentation.alignment == ContentAlignment::Center &&
        presentation.overflow == ContentOverflow::Clip)
    {
        const int32_t textX = FrameBuffer::Width - Margin - graphics.measureText(text);
        const int16_t firstTextX = Margin + font->getGlyph(_icon).width + 1;
        if (textX >= firstTextX)
        {
            graphics.drawChar(Margin, Margin, _icon, color);
            graphics.drawText(static_cast<int16_t>(textX), Margin, text, color);
            return;
        }

        const ContentRun value{text, color};
        graphics.drawContent(Margin, FrameBuffer::Width - 2 * Margin, Margin, &value, 1,
                             _scroller, presentation, nowMs);
        return;
    }

    const ContentRun runs[] = {
        {nullptr, color, _config.showIcon ? _icon : 0U},
        {text, color}
    };
    graphics.drawContent(Margin, FrameBuffer::Width - 2 * Margin, Margin, runs, 2,
                         _scroller, presentation, nowMs);
}
