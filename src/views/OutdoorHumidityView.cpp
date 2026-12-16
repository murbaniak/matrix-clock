#include "OutdoorHumidityView.h"
#include "../app/AppEvents.h"
#include "../services/WeatherData.h"

const char* OutdoorHumidityView::name() const
{
    return "Outdoor humidity";
}

void OutdoorHumidityView::onEvent(const Event& event)
{
    WeatherData sample;
    if (event.id() != AppEvents::WeatherChanged || !event.getPayload(sample))
        return;
    if (sample.status == WeatherStatus::Valid)
        setHumidity(sample.humidityPercent);
    else
        setUnavailable();
}
