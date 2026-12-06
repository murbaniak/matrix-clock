#include "OutdoorTemperatureView.h"
#include "../app/AppEvents.h"
#include "../graphics/FontSymbols.h"

OutdoorTemperatureView::OutdoorTemperatureView()
    : TemperatureView(FontSymbols::Tree, MatrixColors::OutdoorTemperature)
{
}

const char* OutdoorTemperatureView::name() const
{
    return "Outdoor temperature";
}

void OutdoorTemperatureView::onEvent(const Event& event)
{
    if (event.id() == AppEvents::SettingsUpdated)
    {
        TemperatureView::onEvent(event);
        return;
    }

    WeatherData data;
    if (event.id() != AppEvents::WeatherChanged || !event.getPayload(data))
        return;

    if (data.status == WeatherStatus::Valid)
        setTemperature(data.temperatureCelsius);
    else
        setUnavailable();
}
