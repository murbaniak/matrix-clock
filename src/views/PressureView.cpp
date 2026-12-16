#include "PressureView.h"
#include "../app/AppEvents.h"
#include "../graphics/Graphics.h"

#include <cstdio>

namespace
{
    constexpr uint8_t Rising[] = {4, 14, 21, 4, 4, 4, 4};
    constexpr uint8_t Falling[] = {4, 4, 4, 4, 21, 14, 4};
    constexpr uint8_t Stable[] = {0, 4, 2, 31, 2, 4, 0};
    constexpr uint8_t Unknown[] = {14, 17, 1, 2, 4, 0, 4};
}

const char* PressureView::name() const
{
    return "Atmospheric pressure";
}

void PressureView::configure(const WeatherViewConfig& config, PressureUnit unit, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == config.appearance.presentation) || _unit != unit)
        _scroller.activate(nowMs, true);
    _config = config;
    _unit = unit;
}

void PressureView::onEvent(const Event& event)
{
    WeatherData sample;
    if (event.id() != AppEvents::WeatherChanged || !event.getPayload(sample))
        return;
    _value = sample.status == WeatherStatus::Valid ? sample.pressureHpa : NAN;
    _trend = std::isfinite(_value) ? sample.trend : PressureTrend::Unknown;
}

void PressureView::render(Graphics& graphics, uint64_t nowMs)
{
    const bool inches = _unit == PressureUnit::InHg;
    const auto* icon = _trend == PressureTrend::Rising ? Rising :
        _trend == PressureTrend::Falling ? Falling : _trend == PressureTrend::Stable ? Stable : Unknown;
    char text[12];
    if (!std::isfinite(_value))
        std::snprintf(text, sizeof(text), "%s", inches ? "--.-" : "----");
    else if (inches)
        std::snprintf(text, sizeof(text), "%.1f", _value * 0.029529983);
    else
        std::snprintf(text, sizeof(text), "%d", static_cast<int>(std::round(_value)));

    const auto color = foregroundColor();
    const ContentRun runs[] = {{nullptr, color, 0, true, icon}, {text, color}};
    const auto& presentation = _config.appearance.presentation;
    constexpr int16_t Margin = 1;
    constexpr int16_t IconWidth = 5;
    constexpr int16_t InnerWidth = FrameBuffer::Width - 2 * Margin;
    if (graphics.getFont() && presentation.alignment == ContentAlignment::Center)
    {
        const auto textX = FrameBuffer::Width - Margin - graphics.measureText(text);
        if (textX >= Margin + IconWidth + 1)
        {
            auto iconPresentation = presentation;
            iconPresentation.alignment = ContentAlignment::Left;
            graphics.drawContent(Margin, InnerWidth, Margin, runs, 1, _scroller, iconPresentation, nowMs);
            graphics.drawText(static_cast<int16_t>(textX), Margin, text, color);
            return;
        }
        if (presentation.overflow == ContentOverflow::Clip)
        {
            graphics.drawContent(Margin, InnerWidth, Margin, &runs[1], 1, _scroller, presentation, nowMs);
            return;
        }
    }

    const int16_t margin = graphics.measureContent(runs, 2) <= InnerWidth ? Margin : 0;
    graphics.drawContent(margin, FrameBuffer::Width - 2 * margin, Margin, runs, 2,
                         _scroller, presentation, nowMs);
}
