#include "TemperatureView.h"
#include "../app/AppEvents.h"
#include "../graphics/Graphics.h"
#include "../graphics/FontSymbols.h"

#include <cmath>
#include <cstdio>

TemperatureView::TemperatureView(
    TemperatureSource source,
    float initialTemperature)
    : _source(source),
      _temperatureCelsius(initialTemperature)
{
    _config.color =
        source == TemperatureSource::Indoor
            ? MatrixColors::IndoorTemperature
            : MatrixColors::OutdoorTemperature;
}

void TemperatureView::configure(
    const TemperatureViewConfig& config)
{
    _config = config;
}

void TemperatureView::onEvent(const Event& event)
{
    if (_source != TemperatureSource::Outdoor || event.id() != AppEvents::WeatherChanged)
        return;
    WeatherData data;
    if (event.getPayload(data))
    {
        _weatherAvailable = data.status == WeatherStatus::Valid;
        if (_weatherAvailable)
            _temperatureCelsius = data.temperatureCelsius;
    }
}

const char* TemperatureView::name() const
{
    return _source == TemperatureSource::Indoor
        ? "Indoor temperature"
        : "Outdoor temperature";
}

void TemperatureView::render(
    Graphics& graphics,
    uint64_t nowMs)
{
    float temperature = _temperatureCelsius;

    if (_config.unit == TemperatureUnit::Fahrenheit)
    {
        temperature =
            temperature * 9.0f / 5.0f + 32.0f;
    }

    const int roundedTemperature =
        static_cast<int>(std::round(temperature));

    char text[16];

    if (_source == TemperatureSource::Outdoor && !_weatherAvailable)
        std::snprintf(text, sizeof(text), "--\xC2\xB0");
    else
        std::snprintf(text, sizeof(text), "%d\xC2\xB0", roundedTemperature);

    if (_config.showIcon)
    {
        const uint32_t symbol =
            _source == TemperatureSource::Indoor
                ? FontSymbols::House
                : FontSymbols::Tree;

        graphics.drawChar(
            0,
            1,
            symbol,
            _config.color
        );

        graphics.drawTextRight(
            1,
            text,
            _config.color
        );
    }
    else
    {
        graphics.drawTextCentered(
            1,
            text,
            _config.color
        );
    }
}