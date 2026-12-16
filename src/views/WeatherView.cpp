#include "WeatherView.h"
#include "../app/AppEvents.h"
#include "../graphics/Graphics.h"
#include <cstdio>

namespace
{
    constexpr uint8_t Droplet[] = {4, 14, 14, 27, 23, 31, 14};
    constexpr uint8_t Rising[] = {4, 14, 21, 4, 4, 4, 4};
    constexpr uint8_t Falling[] = {4, 4, 4, 4, 21, 14, 4};
    constexpr uint8_t Stable[] = {0, 4, 2, 31, 2, 4, 0};
    constexpr uint8_t Unknown[] = {14, 17, 1, 2, 4, 0, 4};
}

const char* WeatherView::name() const
{
    return _kind == Kind::Humidity ? "Outdoor humidity" : "Atmospheric pressure";
}

void WeatherView::configure(const DisplayConfig& display, uint64_t nowMs)
{
    const auto& config = _kind == Kind::Humidity ? display.views.humidity : display.views.pressure;
    if (!(_config.appearance.presentation == config.appearance.presentation) ||
        (_kind == Kind::Pressure && _unit != display.pressureUnit))
        _scroller.activate(nowMs, true);
    _config = config;
    _unit = display.pressureUnit;
}

void WeatherView::onEvent(const Event& event)
{
    WeatherData sample;
    if (event.id() != AppEvents::WeatherChanged || !event.getPayload(sample))
        return;
    _value = _kind == Kind::Humidity ? sample.humidityPercent : sample.pressureHpa;
    if (sample.status != WeatherStatus::Valid)
        _value = NAN;
    _trend = std::isfinite(_value) ? sample.trend : PressureTrend::Unknown;
}

void WeatherView::render(Graphics& graphics, uint64_t nowMs)
{
    const bool humidity = _kind == Kind::Humidity;
    const bool inches = _unit == PressureUnit::InHg;
    const auto* icon = humidity ? Droplet : _trend == PressureTrend::Rising ? Rising :
        _trend == PressureTrend::Falling ? Falling : _trend == PressureTrend::Stable ? Stable : Unknown;
    char text[12];
    if (!std::isfinite(_value))
        std::snprintf(text, sizeof(text), "%s", humidity ? "--%" : inches ? "--.-" : "----");
    else if (!humidity && inches)
        std::snprintf(text, sizeof(text), "%.1f", _value * 0.029529983);
    else
        std::snprintf(text, sizeof(text), humidity ? "%d%%" : "%d", static_cast<int>(std::round(_value)));

    const auto color = foregroundColor();
    const ContentRun runs[] = {{nullptr, color, 0, true, icon}, {text, color}};
    const int16_t margin = graphics.measureContent(runs, 2) <= FrameBuffer::Width - 2 ? 1 : 0;
    graphics.drawContent(margin, FrameBuffer::Width - 2 * margin, 1, runs, 2,
                         _scroller, _config.appearance.presentation, nowMs);
}
