
#include "TemperatureView.h"

#include <cstdio>

#include "../graphics/FontSymbols.h"

TemperatureView::TemperatureView(
    TemperatureSource source,
    int initialTemperature
)
    : _source(source),
      _temperature(initialTemperature)
{
}

const char* TemperatureView::name() const
{
    return _source == TemperatureSource::Indoor
        ? "Indoor temperature"
        : "Outdoor temperature";
}

void TemperatureView::render(
    Graphics& graphics,
    uint64_t nowMs
)
{
    const bool indoor =
        _source == TemperatureSource::Indoor;

    const MatrixColor& color = indoor
        ? MatrixColors::IndoorTemperature
        : MatrixColors::OutdoorTemperature;

    const uint32_t symbol = indoor
        ? FontSymbols::House
        : FontSymbols::Tree;

    char text[16];

    snprintf(
        text,
        sizeof(text),
        "%d\xC2\xB0",
        _temperature
    );

    graphics.drawChar(
        0,
        1,
        symbol,
        color
    );

    graphics.drawTextRight(
        1,
        text,
        color
    );
}
