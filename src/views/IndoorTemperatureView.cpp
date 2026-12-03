#include "IndoorTemperatureView.h"
#include "../graphics/FontSymbols.h"

IndoorTemperatureView::IndoorTemperatureView(float simulatedCelsius)
    : TemperatureView(FontSymbols::House, MatrixColors::IndoorTemperature)
{
    setTemperature(simulatedCelsius);
}

const char* IndoorTemperatureView::name() const
{
    return "Indoor temperature";
}
