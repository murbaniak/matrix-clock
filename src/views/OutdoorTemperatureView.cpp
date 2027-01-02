#include "OutdoorTemperatureView.h"
#include "../services/TelemetryService.h"
#include <esp_timer.h>
#include "../graphics/FontSymbols.h"

OutdoorTemperatureView::OutdoorTemperatureView(const TelemetryService& telemetry)
    : TemperatureView(FontSymbols::Tree, MatrixColors::OutdoorTemperature), _telemetry(telemetry)
{
}

const char* OutdoorTemperatureView::name() const
{
    return "Outdoor temperature";
}

void OutdoorTemperatureView::render(Graphics& graphics, uint64_t nowMs)
{
    const auto data = _telemetry.weather(static_cast<uint64_t>(esp_timer_get_time()) / 1000);
    if (data.status == WeatherStatus::Valid)
        setTemperature(data.temperatureCelsius);
    else
        setUnavailable();
    TemperatureView::render(graphics, nowMs);
}
