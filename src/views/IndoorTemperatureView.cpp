#include "IndoorTemperatureView.h"
#include "../graphics/FontSymbols.h"
#include "../app/AppEvents.h"
#include "../services/TelemetryService.h"
#include <esp_timer.h>

IndoorTemperatureView::IndoorTemperatureView(const TelemetryService& telemetry)
    : TemperatureView(FontSymbols::House, MatrixColors::IndoorTemperature), _telemetry(telemetry)
{
}

void IndoorTemperatureView::onEvent(const Event& event)
{
    TemperatureView::onEvent(event);
    SettingsResult result;
    if (event.id() == AppEvents::SettingsUpdated && event.getPayload(result))
        _policy = {result.values.temperatureEnabled, result.values.temperatureStaleTimeoutMs};
}

void IndoorTemperatureView::render(Graphics& graphics, uint64_t nowMs)
{
    const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    const auto sample = MeasurementFreshness::evaluateIndoor(_telemetry.indoorTemperature(), _policy, now);
    if (sample.valid && sample.available)
        setTemperature(sample.celsius);
    else
        setUnavailable();
    TemperatureView::render(graphics, nowMs);
}

const char* IndoorTemperatureView::name() const
{
    return "Indoor temperature";
}
