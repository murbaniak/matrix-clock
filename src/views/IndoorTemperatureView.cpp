#include "IndoorTemperatureView.h"
#include "../graphics/FontSymbols.h"
#include "../app/AppEvents.h"

IndoorTemperatureView::IndoorTemperatureView()
    : TemperatureView(FontSymbols::House, MatrixColors::IndoorTemperature)
{

}

void IndoorTemperatureView::onEvent(const Event& event)
{
    IndoorTemperatureMeasurement sample;
    if (event.id() != AppEvents::IndoorTemperatureChanged || !event.getPayload(sample))
        return;
    if (sample.valid && sample.available)
        setTemperature(sample.celsius);
    else
        setUnavailable();
}

const char* IndoorTemperatureView::name() const
{
    return "Indoor temperature";
}
